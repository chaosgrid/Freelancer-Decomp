// The turret camera: ctor, ini loader, attach, activate, per-frame update and the view solver.
//
// The class is declared in TurretCamera.h.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the turret camera, ctor 0x0051a210).

#include "TurretCamera.h"
#include "Space/SceneObjDraw.h"

#include "FirstPersonCamera.h"   // g_FirstPersonMathEngine (DAT_00675220)

#include "Common/Object.h"
#include "Common/Csys.h"          // Acquire3DMathEngine (FUN_005b73e0)
#include "Common/IObjInspectImpl.h"         // IObjRW
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "Core/RenderMgr.h"            // G_RenderSurface*
#include "Core/FrameTimer.h"           // GetClientFrameTimeCapped (FUN_0042d680)
#include "Interface/EventHandler.h" // HUDCommandRecord (FUN_00576240)
#include "Space/HUD/HUDTarget.h"           // HUDIsMousePickBlocked (FUN_0045a740)
#include "Common/Mouse.h"        // GetClientMouseButtons, GetClientSoftwareCursor
#include "Space/PlayerBehavior.h"      // IsMouseFlightLocked (FUN_004c7c80)
#include "X86Math/X86Math.h"

#include <cstddef>
#include <math.h>
#include <string.h>

// Retail in-flight controller + 0x3c8, vtable .rdata 0x005dbcc4.

namespace
{
    const char g_CockpitCpp[] = "E:\\FL\\Scratch\\Source\\Client\\space\\Cockpit.cpp";

    // Event::Handler face table .rdata 0x005dbcb8: one slot, FUN_0051ac20.

    // FUN_0051a7d0's constants.
    const float TURRET_YAW_WRAP = 6.2831854820251465f;        // .rdata 0x005da774 (2*pi)
    const float TURRET_PITCH_LIMIT = 1.0471975803375244f;     // .rdata 0x005dbe10 (pi/3)
    const float TURRET_PITCH_LIMIT_NEG = -1.0471975803375244f; // .rdata 0x005dbe0c
    const float TURRET_MOUSE_AIM_DELAY = 0.25f;                // .rdata 0x005c94f8

    // The identity 3x4 both callers of FUN_0051a7d0 build on the stack first.
    void MakeIdentityView(Transform* view)
    {
        float* const view12 = &view->rotation.e[0][0];
        for (int index = 0; index < 12; ++index)
            view12[index] = 0.0f;
        view->rotation.e[0][0] = 1.0f;
        view->rotation.e[1][1] = 1.0f;
        view->rotation.e[2][2] = 1.0f;
    }

    // {orientation, position} -- twelve dwords -- into the camera's world transform (+0x04).
    void StoreWorldView(CTurretCamera* cam, const Transform* view)
    {
        CSpaceCamera* const space = SpaceCameraOf(cam);
        space->m_World = view->rotation;
        space->m_WorldPos = view->translation;
    }
}

void CTurretCamera::Construct()
{
    // FUN_0051a210, in retail's own order: Z of the tether goes in first, then X and Y.
    CHUDCamera::Construct();

    m_Tether.z = 25.0f;      // 0x41c80000
    m_Tether.x = 0.0f;
    m_Tether.y = 5.0f;       // 0x40a00000

    m_Yaw = 0.0f;
    m_TargetYaw = 0.0f;
    m_Pitch = 0.0f;
    m_TargetPitch = 0.0f;
    m_YawKeyRate = 0.0f;
    m_PitchKeyRate = 0.0f;

    m_KeyRotateRate = 0.75f;       // 0x3f400000 -- nothing in the ini can move this
    m_YawRotateSpeed = 2.0f;  // 0x40000000
    m_PitchRotateSpeed = 1.5f;// 0x3fc00000
    m_AccelSpeed = 5.0f;      // retail reuses the register still holding Tether[1]'s 5.0f

    // retail +0x134 (m_MouseAimTime) is not written by the retail ctor: the controller lives in zeroed
    // static storage (g_SpaceApp), as the port's camera does.
}

bool CTurretCamera::Activate(int const* viewRect4)
{
    // FUN_0051a640: the five turret ids registered on the face at retail +0xf8, then HUDCamera's
    // activate.
    static const unsigned TURRET_EVENTS[5] = {USER_LOOK_ROTATE_CAMERA_LEFT, USER_LOOK_ROTATE_CAMERA_RIGHT,
                                              USER_LOOK_ROTATE_CAMERA_UP, USER_LOOK_ROTATE_CAMERA_DOWN,
                                              USER_LOOK_ROTATE_CAMERA_RESET};
    CHUDCmdHandler* const face = AsHUDCmdHandler();
    for (unsigned index = 0; index < 5; ++index)
        face->RegisterEvent(TURRET_EVENTS[index]);
    return CHUDCamera::Activate(viewRect4);
}

bool CTurretCamera::ComputeView(Transform* outView, float deltaSeconds, bool)
{
    // FUN_0051a7d0. The third argument (1 from the attach, 0 from the update) is never read.
    CHUDCamera* const hud = this;

    // Not a watched ship (CObject mask 0x503) -> true.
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
        // Yaw target (retail +0x110), wrapped into [0, 2*pi] by moving the current yaw (retail +0x10c) along.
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

        // Pitch target (retail +0x118), clamped to +/- pi/3.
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

    // FUN_00516fe0 with the ship's up column into a stack block that is overwritten before
    // anything reads it -- dead in retail too.
    {
        const Vector up = {shipRot->e[0][1], shipRot->e[1][1], shipRot->e[2][1]};
        Matrix discarded;
        CameraOrientFromForwardAndUp(&discarded, &m, &up);
    }

    hud->ApplyShake(&m);

    // The tether (retail +0x100) through the orientation, using DAT_00675220.
    if (g_FirstPersonMathEngine == nullptr)
        g_FirstPersonMathEngine = Acquire3DMathEngine();
    Vector offset;
    g_FirstPersonMathEngine->TransformMatrix(offset, m,
                                             m_Tether);

    // Retail re-reads the watcher.
    IObjRW* const again = GameCameraGetTarget(hud);
    Vector const& shipPos = again->GetPosition();

    outView->rotation = m;
    outView->translation.x = offset.x + shipPos.x;
    outView->translation.y = offset.y + shipPos.y;
    outView->translation.z = offset.z + shipPos.z;
    return false;
}

void CTurretCamera::Attach(IObjRW* object)
{
    // FUN_0051a6a0 (slot 0x58). The view solve's answer is ignored.
    m_Yaw = 0.0f;
    m_Pitch = 0.0f;
    m_TargetYaw = 0.0f;
    m_TargetPitch = 0.0f;
    CHUDCamera::Attach(object);

    Transform view;
    MakeIdentityView(&view);
    ComputeView(&view, 0.0f, true);
    SpaceCameraOf(this)->m_ViewDirty = 1;
    StoreWorldView(this, &view);
}

void CTurretCamera::Update(float deltaSeconds)
{
    // FUN_0051a730 (slot 0x6c).
    Transform view;
    MakeIdentityView(&view);
    ComputeView(&view, deltaSeconds, false);
    StoreWorldView(this, &view);
    SpaceCameraOf(this)->m_ViewDirty = 1;
    CHUDCamera::Update(deltaSeconds);
}

bool CTurretCamera::OnEvent(unsigned msgID)
{
    // FUN_0051ac20 (slot 0 of the Event::Handler face).
    if (HUDIsMousePickBlocked())
        return false;
    if (CHUDCamera::OnEvent(msgID))
        return true;

    // The record's key-down byte decides between +/-m_KeyRotateRate and 0.
    const bool down = HUDCommandRecord()->keyDown != 0;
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

const char* TurretCameraGetName()
{
    return "Turret";             // 0x0051a2a0 -> .rdata 0x005dbd44
}

bool CTurretCamera::Load(const char* cockpitINIPath)
{
    // FUN_0051a2b0. Same shape as the rear-view loader, four keys instead of one.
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
        // [Turret] is recognised only to warn, like [m_ThirdPerson] and [m_RearView].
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
                // Retail pulls the components 1, 0, 2 (FPU stack juggling) and stores 0, 1, 2.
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
    SpaceCameraRenderSlot78(this, layerFlags, param2);
}
