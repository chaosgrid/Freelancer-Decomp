// The turret camera: ctor, ini loader, attach, activate, per-frame update and the view solver.
//
// The class is declared in TurretCamera.h.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the turret camera).

#include "TurretCamera.h"

#include "FirstPersonCamera.h"

#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/HUDTarget.h"
#include "Common/Mouse.h"
#include "Space/PlayerBehavior.h"
#include "X86Math/X86Math.h"

#include <cstddef>
#include <math.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    const char g_CockpitCpp[] = "E:\\FL\\Scratch\\Source\\Client\\space\\Cockpit.cpp";

    // ComputeView()'s constants.
    const float TURRET_YAW_WRAP = 6.2831854820251465f;        // 2*pi
    const float TURRET_PITCH_LIMIT = 1.0471975803375244f;     // pi/3
    const float TURRET_PITCH_LIMIT_NEG = -1.0471975803375244f;
    const float TURRET_MOUSE_AIM_DELAY = 0.25f;

    // The identity 3x4 both callers of ComputeView() build first.
    void MakeIdentityView(Transform* view)
    {
        float* const view12 = &view->rotation.e[0][0];
        for (int index = 0; index < 12; ++index)
            view12[index] = 0.0f;
        view->rotation.e[0][0] = 1.0f;
        view->rotation.e[1][1] = 1.0f;
        view->rotation.e[2][2] = 1.0f;
    }

    // {orientation, position} into the camera's world transform.
    void StoreWorldView(CTurretCamera* cam, const Transform* view)
    {
        CSpaceCamera* const space = SpaceCameraOf(cam);
        space->WorldXform.rotation = view->rotation;
        space->WorldXform.translation = view->translation;
    }
} // namespace

// Retail: 0x0051a210
void CTurretCamera::Construct()
{
    // In the original's order: Z of the tether goes in first, then X and Y.
    CHUDCamera::Construct();

    m_Tether.z = 25.0f;
    m_Tether.x = 0.0f;
    m_Tether.y = 5.0f;

    m_Yaw = 0.0f;
    m_TargetYaw = 0.0f;
    m_Pitch = 0.0f;
    m_TargetPitch = 0.0f;
    m_YawKeyRate = 0.0f;
    m_PitchKeyRate = 0.0f;

    m_KeyRotateRate = 0.75f;       // nothing in the ini can move this
    m_YawRotateSpeed = 2.0f;
    m_PitchRotateSpeed = 1.5f;
    m_AccelSpeed = 5.0f;

    // m_MouseAimTime is not written here: the controller lives in zeroed static storage
    // (g_SpaceApp), as in the original.
}

// Retail: 0x0051a640
bool CTurretCamera::Activate(int const* viewRect4)
{
    // The five turret ids registered on the event handler, then CHUDCamera's activate.
    static const unsigned TURRET_EVENTS[5] = {USER_LOOK_ROTATE_CAMERA_LEFT, USER_LOOK_ROTATE_CAMERA_RIGHT,
                                              USER_LOOK_ROTATE_CAMERA_UP, USER_LOOK_ROTATE_CAMERA_DOWN,
                                              USER_LOOK_ROTATE_CAMERA_RESET};
    for (unsigned index = 0; index < 5; ++index)
        RegisterEvent(TURRET_EVENTS[index]);
    return CHUDCamera::Activate(viewRect4);
}

// Retail: 0x0051a7d0
bool CTurretCamera::ComputeView(Transform* outView, float deltaSeconds, bool)
{
    // The third argument (true from the attach, false from the update) is never read.
    CHUDCamera* const hud = this;

    // Not a watched ship (CObject::CLASS_SHIP) -> true.
    if (GameCameraWatchedShip(hud) == nullptr)
        return true;

    IObjRW* const object = GameCameraGetTarget(hud);
    Matrix const* const shipRot = &object->GetTransform().rotation;

    // This frame's yaw (a float) and pitch (kept double).
    float yaw = 0.0f;
    double pitch = 0.0;
    bool steer = true;
    if ((GetClientMouseButtons() & 1) != 1 && !IsMouseFlightLocked())
    {
        // Keys: the clock resets; each non-zero key rate (only an ordered zero skips) times its
        // speed and dt.
        m_MouseAimTime = 0.0f;
        if (m_YawKeyRate != 0.0f)
            yaw = (float)((double)m_YawRotateSpeed * m_YawKeyRate *
                                     deltaSeconds);
        if (m_PitchKeyRate != 0.0f)
            pitch = (double)m_PitchRotateSpeed * m_PitchKeyRate * deltaSeconds;
    }
    else
    {
        // Left button held or mouse flight locked: the clock runs (compared unrounded); under
        // 0.25s (or unordered) nothing steers yet.
        const double clock = GetClientFrameTimeCapped() + m_MouseAimTime;
        m_MouseAimTime = (float)clock;
        if (!(clock >= TURRET_MOUSE_AIM_DELAY))
        {
            steer = false;
        }
        else
        {
            // The cursor's offset from the surface centre, normalised, times speed and dt.
            const double halfW = (double)(int)g_RenderSurfaceWidth * 0.5f;
            const double halfH = (double)(int)g_RenderSurfaceHeight * 0.5f;
            int cursorX = 0;
            int cursorY = 0;
            int cursorZ = 0;
            GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
            yaw = (float)(((double)cursorX - halfW) / halfW *
                                     m_YawRotateSpeed * deltaSeconds);
            pitch = ((double)cursorY - halfH) / halfH * m_PitchRotateSpeed *
                    deltaSeconds;
        }
    }

    // Unless both are an ordered zero, move the targets.
    if (steer && (yaw != 0.0f || pitch != 0.0))
    {
        // Yaw target, wrapped into [0, 2*pi] by moving the current yaw along.
        const double yawTarget = (double)yaw + m_TargetYaw;
        m_TargetYaw = (float)yawTarget;
        if (yawTarget > TURRET_YAW_WRAP)
        {
            m_TargetYaw = (float)(yawTarget - TURRET_YAW_WRAP);
            this->m_Yaw = (float)((double)this->m_Yaw - TURRET_YAW_WRAP);
        }
        else if (yawTarget < 0.0)
        {
            m_TargetYaw = (float)(yawTarget + TURRET_YAW_WRAP);
            this->m_Yaw = (float)((double)this->m_Yaw + TURRET_YAW_WRAP);
        }

        // Pitch target, clamped to +/- pi/3.
        const double pitchTarget = pitch + m_TargetPitch;
        m_TargetPitch = (float)pitchTarget;
        if (pitchTarget > TURRET_PITCH_LIMIT)
            m_TargetPitch = TURRET_PITCH_LIMIT;
        else if (pitchTarget < TURRET_PITCH_LIMIT_NEG)
            m_TargetPitch = TURRET_PITCH_LIMIT_NEG;
    }

    // Ease the current angles towards the targets by dt * accel_speed; over 1.0f they snap.
    {
        const double ease = (double)deltaSeconds * m_AccelSpeed;
        if (ease > 1.0f)
        {
            this->m_Yaw = m_TargetYaw;
            this->m_Pitch = m_TargetPitch;
        }
        else
        {
            this->m_Yaw = (float)(
                ((double)m_TargetYaw - this->m_Yaw) * ease + this->m_Yaw);
            this->m_Pitch = (float)(
                ((double)m_TargetPitch - this->m_Pitch) * ease + this->m_Pitch);
        }
    }

    // The ship's rotation turned by -yaw (columns 0 and 2; cos rounded to float, sin kept double).
    Matrix m;
    m = *shipRot;
    {
        const double angle = -(double)this->m_Yaw;
        const float cosA = (float)cos(angle);
        const double sinA = sin(angle);
        for (int row = 0; row < 3; ++row)
        {
            const double a = m.e[row][0];
            const double c = m.e[row][2];
            m.e[row][0] = (float)((double)cosA * a - sinA * c);
            m.e[row][2] = (float)(a * sinA + (double)cosA * c);
        }
    }
    // Then by -pitch (columns 1 and 2).
    {
        const double angle = -(double)this->m_Pitch;
        const float cosB = (float)cos(angle);
        const double sinB = sin(angle);
        for (int row = 0; row < 3; ++row)
        {
            const double b = m.e[row][1];
            const double c = m.e[row][2];
            m.e[row][1] = (float)((double)cosB * b + sinB * c);
            m.e[row][2] = (float)((double)cosB * c - b * sinB);
        }
    }

    // CameraOrientFromForwardAndUp() with the ship's up column into a matrix nothing reads; the
    // call is dead, as in the original.
    {
        const Vector up = {shipRot->e[0][1], shipRot->e[1][1], shipRot->e[2][1]};
        Matrix discarded;
        CameraOrientFromForwardAndUp(&discarded, &m, &up);
    }

    hud->ApplyShake(&m);

    // The tether through the orientation, using the math engine the cockpit cameras share.
    if (g_FirstPersonMathEngine == nullptr)
        g_FirstPersonMathEngine = Acquire3DMathEngine();
    Vector offset;
    g_FirstPersonMathEngine->TransformMatrix(offset, m,
                                             m_Tether);

    // The watcher is read again, as in the original.
    IObjRW* const again = GameCameraGetTarget(hud);
    Vector const& shipPos = again->GetPosition();

    outView->rotation = m;
    outView->translation.x = offset.x + shipPos.x;
    outView->translation.y = offset.y + shipPos.y;
    outView->translation.z = offset.z + shipPos.z;
    return false;
}

// Retail: 0x0051a6a0
void CTurretCamera::Attach(IObjRW* object)
{
    // The view solve's answer is ignored.
    m_Yaw = 0.0f;
    m_Pitch = 0.0f;
    m_TargetYaw = 0.0f;
    m_TargetPitch = 0.0f;
    CHUDCamera::Attach(object);

    Transform view;
    MakeIdentityView(&view);
    ComputeView(&view, 0.0f, true);
    SpaceCameraOf(this)->MarkViewDirty();
    StoreWorldView(this, &view);
}

// Retail: 0x0051a730
void CTurretCamera::Update(float deltaSeconds)
{
    Transform view;
    MakeIdentityView(&view);
    ComputeView(&view, deltaSeconds, false);
    StoreWorldView(this, &view);
    SpaceCameraOf(this)->MarkViewDirty();
    CHUDCamera::Update(deltaSeconds);
}

// Retail: 0x0051ac20
bool CTurretCamera::OnEvent(unsigned msgID)
{
    if (HUDIsMousePickBlocked())
        return false;
    if (CHUDCamera::OnEvent(msgID))
        return true;

    // The record's key-down byte decides between +/-m_KeyRotateRate and 0.
    const bool down = HUDCommandRecord()->KeyDown != 0;
    switch (msgID)
    {
    case USER_LOOK_ROTATE_CAMERA_LEFT:
        m_YawKeyRate = down ? -m_KeyRotateRate : 0.0f;
        return true;
    case USER_LOOK_ROTATE_CAMERA_RIGHT:
        m_YawKeyRate = down ? m_KeyRotateRate : 0.0f;
        return true;
    case USER_LOOK_ROTATE_CAMERA_UP:
        m_PitchKeyRate = down ? -m_KeyRotateRate : 0.0f;
        return true;
    case USER_LOOK_ROTATE_CAMERA_DOWN:
        m_PitchKeyRate = down ? m_KeyRotateRate : 0.0f;
        return true;
    case USER_LOOK_ROTATE_CAMERA_RESET:
        // Recentre.
        m_Yaw = 0.0f;
        m_Pitch = 0.0f;
        m_TargetYaw = 0.0f;
        m_TargetPitch = 0.0f;
        return true;
    default:
        return false;
    }
}

// Retail: 0x0051a2a0
const char* TurretCameraGetName()
{
    return "Turret";
}

// Retail: 0x0051a2b0
bool CTurretCamera::Load(const char* cockpitINIPath)
{
    // Same shape as the rear-view loader, four keys instead of one.
    bool ok = true;

    INIReader reader;
    if (!reader.Open(cockpitINIPath, false))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: turret camera file not found '%s'\n",
              g_CockpitCpp, 0x5a0, cockpitINIPath);
        ok = false;
    }

    while (reader.ReadHeader())
    {
        // [Turret] is recognised only to warn, like [ThirdPerson] and [RearView].
        if (reader.IsHeader("Turret"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: [Turret] is obsolete in file %s\n",
                  g_CockpitCpp, 0x5a7, cockpitINIPath);
            continue;
        }

        if (!reader.IsHeader("TurretCamera"))
            continue;

        while (reader.ReadValue())
        {
            if (reader.IsValue("tether"))
            {
                // The original reads the components 1, 0, 2 and stores 0, 1, 2.
                const float x = reader.GetValueFloat(0);
                const float y = reader.GetValueFloat(1);
                const float z = reader.GetValueFloat(2);
                m_Tether = {x, y, z};
            }
            else if (reader.IsValue("yaw_rotate_speed"))
            {
                m_YawRotateSpeed = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("pitch_rotate_speed"))
            {
                m_PitchRotateSpeed = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("accel_speed"))
            {
                m_AccelSpeed = reader.GetValueFloat(0);
            }
        }
    }

    return ok;
}

char const* CTurretCamera::GetName()
{
    return TurretCameraGetName();
}

void CTurretCamera::Deactivate()
{
    DerivedDeactivate();
}

void CTurretCamera::DrawScene(unsigned layerFlags, unsigned param2)
{
    DrawSceneAndHUD(layerFlags, param2);
}
