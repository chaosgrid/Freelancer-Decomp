// The third-person (chase) camera: ctor, cockpit-ini loader, activate, attach, per-frame update
// and the chase solver.
//
// The ini loader is almost entirely validation: [m_ThirdPerson] is obsolete and no key is read
// from it. The class is declared in space_camera_third.h.
//
// Retail: freelancer.exe, the third-person camera (ctor 0x00518600).

#include "Space/Cameras/space_camera_third.h"
#include "Space/space_scene_obj_draw.h"

#include "Space/client_gameobj.h"          // CClientShipGameobj::m_JumpState
#include "Interface/event_handler.h"    // CEventHandler::RegisterEvent (FUN_005760d0)
#include "Space/HUD/hud_target.h"              // HUDIsMousePickBlocked (FUN_0045a740)
#include "Common/client_cliobj.h"                  // Archetype::CCliShipArchetype (ship companion camera block)
#include "Space/Cameras/space_camera_first.h"      // g_FirstPersonMathEngine (DAT_00675220)
#include "Interface/win3d.h"                   // Win3DTransformByMatrix (FUN_00423b90)

#include "Common/Archetype.h"        // Archetype::Root::Companion (+0x04)
#include "Common/Object.h"          // CObject::get_archetype
#include "Common/Csys.h"             // Acquire3DMathEngine (FUN_005b73e0)
#include "Common/Goods.h"            // FindHardpoint_PS, HardpointInfo
#include "Common/IObjInspectImpl.h"            // GetBehaviorManager, IBehaviorManager
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <string.h>

// Retail in-flight controller + 0x1b0, vtable .rdata 0x005dbb14.

namespace
{
    // .rdata 0x005c77f4, the float the loader multiplies both angles by.
    const float DEGREES_TO_RADIANS = 0.01745329238474369f;
    // .rdata 0x005dba18 and 0x005d5b58, both doubles.
    const double EXPECTED_ASPECT = 1.333;
    const double ASPECT_TOLERANCE = 0.05;

    const char g_CockpitCpp[] = "E:\\FL\\Scratch\\Source\\Client\\space\\Cockpit.cpp";

    // A BaseWatcher holds the Watchable eight bytes into the client object.
    const int WATCHABLE_OFFSET = 8;

    // FUN_00518f20's constants.
    const float  MIN_DELTA_TIME = 9.999999747378752e-06f;   // .rdata 0x005d7e84
    const float  SLACK_ACCEL_SCALE = 0.019999999552965164f; // .rdata 0x005d1fe4
    const double SLACK_THRESHOLD = 0.01;                   // .rdata 0x005d5138 (double)
    const float  SLACK_CAP_SCALE = 0.03999999910593033f;    // .rdata 0x005d845c
    const float  LEVEL_TURN_MIN_DOT = -0.9900000095367432f;  // .rdata 0x005dbcb0 (float)
    const double LEVEL_TURN_MAX_DOT = 0.9998999834060669;    // .rdata 0x005dbca8 (double)
    const double LEVEL_UP_AGREE_DOT = 0.995;                 // .rdata 0x005dbca0 (double)
    const double LEVEL_AXIS_MAX_DOT = 0.9999;                // .rdata 0x005dafa8 (double)
    const double MIN_TURN_ANGLE = 0.0001;                   // .rdata 0x005dbc98 (double)
    const float  DOWN_TURN_YAW_SCALE = 0.800000011920929f;   // .data  0x006135c4 (read only)

    // Event::Handler face table .rdata 0x005dbb0c: one slot, FUN_0051a190.

    // DAT_00675220 (shared with Cockpit.cpp), acquired on first use -- retail repeats the test
    // before every engine call in FUN_00518f20.
    CI3DMathEngine* CockpitMathEngine()
    {
        if (g_FirstPersonMathEngine == nullptr)
            g_FirstPersonMathEngine = Acquire3DMathEngine();
        return g_FirstPersonMathEngine;
    }


    Vector const& AsVector(const Vector* v3)
    {
        return *reinterpret_cast<Vector const*>(v3);
    }

    // FUN_00423b30: Out = A + B, z summed first, each sum rounded to float.
    void Vec3AddStored(Vector* out, const float* a, const float* b)
    {
        const float z = static_cast<float>(static_cast<double>(a[2]) + b[2]);
        const float y = static_cast<float>(static_cast<double>(a[1]) + b[1]);
        const float x = static_cast<float>(static_cast<double>(a[0]) + b[0]);
        out->x = x;
        out->y = y;
        out->z = z;
    }

    // FUN_0051a0c0: Out = A x B, terms in double, rounded to float.
    void Vec3CrossStored(Vector* out, const Vector* a, const Vector* b)
    {
        const double z = static_cast<double>(a->x) * b->y - static_cast<double>(a->y) * b->x;
        const double y = static_cast<double>(a->z) * b->x - static_cast<double>(b->z) * a->x;
        const double x = static_cast<double>(a->y) * b->z - static_cast<double>(a->z) * b->y;
        out->x = static_cast<float>(x);
        out->y = static_cast<float>(y);
        out->z = static_cast<float>(z);
    }

    // FUN_00410190: sqrt((x*x + y*y) + z*z), unrounded.
    double Vec3Length(const Vector* v)
    {
        double sumSq = static_cast<double>(v->x) * v->x + static_cast<double>(v->y) * v->y;
        sumSq = sumSq + static_cast<double>(v->z) * v->z;
        return sqrt(sumSq);
    }

    // FUN_0041a390: scale by 1.0f / length (unrounded), each product rounded.
    void Vec3NormaliseInPlace(Vector* v)
    {
        const double inv = 1.0f / Vec3Length(v);
        v->x = static_cast<float>(inv * v->x);
        v->y = static_cast<float>(inv * v->y);
        v->z = static_cast<float>(inv * v->z);
    }

    // FUN_004cbf40: (a.z*b.z + a.y*b.y) + a.x*b.x, unrounded.
    double Vec3DotZyx(const Vector* a, const Vector* b)
    {
        double sum = static_cast<double>(a->z) * b->z + static_cast<double>(a->y) * b->y;
        return sum + static_cast<double>(a->x) * b->x;
    }

    // Column C of a row-major 3x3.
    void GetColumn(Vector* out, const Matrix& m9, int column)
    {
        out->x = m9.e[0][column];
        out->y = m9.e[1][column];
        out->z = m9.e[2][column];
    }

    // FUN_0051a100 / FUN_0051a120 / FUN_00411f70: write column 0 / 1 / 2.
    void SetColumn(Matrix& m9, int column, const Vector* v)
    {
        m9.e[0][column] = v->x;
        m9.e[1][column] = v->y;
        m9.e[2][column] = v->z;
    }

    // The two rotation loops FUN_00518f20 runs over a 3x3 in place: cos rounded to float, sin
    // kept double. Pitch works columns 1 and 2, yaw columns 0 and 2.
    void RotatePitchRows(Matrix& m9, double angle)
    {
        const float cosA = (float)cos(angle);
        const double sinA = sin(angle);
        for (int row = 0; row < 3; ++row)
        {
            const double b = m9.e[row][1];
            const double c = m9.e[row][2];
            m9.e[row][1] = (float)(sinA * c + b * cosA);
            m9.e[row][2] = (float)((double)cosA * c - b * sinA);
        }
    }

    void RotateYawRows(Matrix& m9, double angle)
    {
        const float cosA = (float)cos(angle);
        const double sinA = sin(angle);
        for (int row = 0; row < 3; ++row)
        {
            const double a = m9.e[row][0];
            const double c = m9.e[row][2];
            m9.e[row][0] = (float)((double)cosA * a - sinA * c);
            m9.e[row][2] = (float)((double)cosA * c + a * sinA);
        }
    }

    void MakeIdentityView(Transform* view12)
    {
        TransformSetIdentity(*view12);
    }

    // Retail re-reads +0xc0 each time it needs the object.
    IObjRW* WatchedObject(CThirdPersonCamera* cam)
    {
        return GameCameraGetTarget(cam);
    }

    CEqObj* WatchedShip(CThirdPersonCamera* cam)
    {
        return GameCameraWatchedShip(cam);
    }
}

Matrix* CockpitMulMatrix(Matrix* out9, const Matrix* a9, const Matrix* b9)
{
    // FUN_0051a140.
    Matrix product;
    CockpitMathEngine()->MulMatrix(product, *a9, *b9);
    *out9 = product;
    return out9;
}

bool CThirdPersonCamera::OnEvent(unsigned msgID)
{
    // FUN_0051a190 (slot 0 of the Event::Handler face).
    if (HUDIsMousePickBlocked())
        return false;
    if (CHUDCamera::OnEvent(msgID))
        return true;

    // Only 0x3f is this class's own: toggles auto-level.
    if (msgID != USER_TOGGLE_LEVEL_CAMERA)
        return false;

    m_CameraLevelEnabled = (m_CameraLevelEnabled == 0) ? 1 : 0;

    const unsigned char* const held =
        reinterpret_cast<const unsigned char*>(m_Watched.Target());
    IObjRW* const target =
        (held != nullptr)
            ? reinterpret_cast<IObjRW*>(const_cast<unsigned char*>(held - WATCHABLE_OFFSET))
            : nullptr;
    IBehaviorManager* const manager = GetBehaviorManager(target);
    if (manager != nullptr)
        manager->UpdateLevelCamera(m_CameraLevelEnabled != 0);
    return true;
}

const char* ThirdPersonCameraGetName()
{
    // 0x005187c0.
    return "ThirdPerson";
}

void CThirdPersonCamera::Construct()
{
    // FUN_00518600: HUDCamera's ctor, then the two vptrs, then the fields in retail's order.
    CHUDCamera::Construct();

    m_HardpointPos.x = 0.0f;
    m_HardpointPos.y = 0.0f;
    m_HardpointPos.z = 0.0f;

    m_HardpointOrient.e[2][1] = 0.0f;   // retail +0x128
    m_HardpointOrient.e[2][0] = 0.0f;   // retail +0x124
    m_HardpointOrient.e[1][2] = 0.0f;   // retail +0x120
    m_HardpointOrient.e[1][0] = 0.0f;   // retail +0x118
    m_HardpointOrient.e[0][2] = 0.0f;   // retail +0x114
    m_HardpointOrient.e[0][1] = 0.0f;   // retail +0x110
    m_HardpointOrient.e[2][2] = 1.0f;   // retail +0x12c
    m_HardpointOrient.e[1][1] = 1.0f;   // retail +0x11c
    m_HardpointOrient.e[0][0] = 1.0f;   // retail +0x10c

    // The look offset {0, 7, 60}.
    m_LookOffsetX = 0.0f;
    m_LookOffsetY = 7.0f;
    m_LookOffsetZ = 60.0f;

    // The second offset vector.
    m_ExtraOffsetX = 0.0f;
    m_ExtraOffsetY = 0.0f;
    m_ExtraOffsetZ = 0.0f;

    // HUDCamera's bytes retail +0xfc and retail +0xfd.
    m_FlagFC = 0;
    m_FlagFD = 0;

    // The speed tracker, auto-level on.
    m_SpeedSlack = 0.0f;
    m_SmoothedSpeed = 0.0f;
    m_PrevSpeed = 0.0f;
    m_CameraLevelEnabled = 1;
    m_LookAheadMultiplier = 0.05f;      // 0x3d4ccccd
    m_AccelerationLimit = 40.0f;        // 0x42200000

    // The orientation history, identity.
    m_ResetOrient.e[2][2] = 1.0f;   // retail +0x178
    m_ResetOrient.e[1][1] = 1.0f;   // retail +0x168
    m_ResetOrient.e[0][0] = 1.0f;   // retail +0x158
    m_ResetOrient.e[2][1] = 0.0f;   // retail +0x174
    m_ResetOrient.e[2][0] = 0.0f;   // retail +0x170
    m_ResetOrient.e[1][2] = 0.0f;   // retail +0x16c
    m_ResetOrient.e[1][0] = 0.0f;   // retail +0x164
    m_ResetOrient.e[0][2] = 0.0f;   // retail +0x160
    m_ResetOrient.e[0][1] = 0.0f;   // retail +0x15c

    // The turn angles (radians) and the look-ahead slerp.
    m_VerticalTurnUpAngle = 0.1f;          // 0x3dcccccd
    m_TurnLookAheadSlerpAmount = 0.5f;     // 0x3f000000
    m_HorizontalTurnAngle = 0.2f;          // 0x3e4ccccd
    m_VerticalTurnDownAngle = 0.2f;        // 0x3e4ccccd

    m_UpAxis.y = 1.0f;
    m_UpAxis.x = 0.0f;
    m_UpAxis.z = 0.0f;
    m_Unused210 = 0.0f;

    m_TurnRateScale = 2.0f;                // 0x40000000
    m_LevelAxis.x = 0.0f;
    m_LevelAxis.y = 0.0f;
    m_LevelAxis.z = -1.0f;                // 0xbf800000
    m_PrevAngularRate = 0.0f;
    m_Initialised = 0;

    m_AngularSlerpMultiplier = 2.0f;       // 0x40000000
    m_AngularAcceleration = 0.049087385f;  // 0x3d490fdb (pi / 64)

    // Not written by the retail ctor (the controller is zeroed static storage):
    // m_TranslationCache (retail +0x130), m_TargetOrientB (retail +0x17c), m_TargetOrientA (retail +0x1b0) and the pad bytes.
}

bool CThirdPersonCamera::Activate(int const* viewRect4)
{
    // FUN_00518ad0: event 0x3f registered on the face at retail +0xf8, then HUDCamera's activate.
    CHUDCmdHandler* const face = AsHUDCmdHandler();
    face->RegisterEvent(USER_TOGGLE_LEVEL_CAMERA);
    return CHUDCamera::Activate(viewRect4);
}

void CThirdPersonCamera::Attach(IObjRW* object)
{
    // LAB_00518af0 (slot 0x58).
    CHUDCamera::Attach(object);

    // The second offset vector, on every attach.
    m_ExtraOffsetX = 0.0f;
    m_ExtraOffsetY = 0.0f;
    m_ExtraOffsetZ = 0.0f;

    const unsigned char* const held =
        reinterpret_cast<const unsigned char*>(m_Watched.Target());
    if (held != nullptr && held - WATCHABLE_OFFSET != nullptr)
    {
        // With a client ship, the camera block (+0x64, retail +0x68) of its archetype's companion (Root +
        // 0x04).
        CEqObj* const ship = WatchedShip(this);
        if (ship != nullptr)
        {
            const Archetype::CCliShipArchetype* const companion = static_cast<const Archetype::CCliShipArchetype*>(
                ship->GetArchetype()->m_Companion);
            if (companion != nullptr)
            {
                m_AngularSlerpMultiplier = companion->m_CamAngularSlerp;               // +0x70 (retail +0x74)
                m_AngularAcceleration = companion->m_CamAngularAccel;                  // +0x6c (retail +0x70)
                m_HorizontalTurnAngle = companion->m_CamHorizontalTurnAngle;           // +0x74 (retail +0x78)
                m_VerticalTurnUpAngle = companion->m_CamVerticalTurnUpAngle;           // +0x78 (retail +0x7c)
                m_VerticalTurnDownAngle = companion->m_CamVerticalTurnDownAngle;       // +0x7c (retail +0x80)
                m_TurnLookAheadSlerpAmount = companion->m_CamTurnLookAhead;            // +0x80 (retail +0x84)
                m_LookOffsetX = 0.0f;
                m_LookOffsetY = companion->m_CameraOffsetX;                            // +0x64 (retail +0x68)
                m_LookOffsetZ = companion->m_CameraOffsetY;                            // +0x68 (retail +0x6c)
            }
        }

        // Two copies of the object's orientation; the up axis is the first one's column 1.
        IObjRW* const target = WatchedObject(this);
        m_TargetOrientA = target->GetTransform().rotation;
        m_TargetOrientB = WatchedObject(this)->GetTransform().rotation;
        m_UpAxis.x = m_TargetOrientA.e[0][1];
        m_UpAxis.y = m_TargetOrientA.e[1][1];
        m_UpAxis.z = m_TargetOrientA.e[2][1];

        // Slot 0x10's transform (twelve dwords) to the world transform, view dirty first.
        CSpaceCamera* const space = SpaceCameraOf(this);
        const float* const xform =
            reinterpret_cast<const float*>(&WatchedObject(this)->GetOrientation());
        space->m_ViewDirty = 1;
        memcpy(&space->m_World, xform, 9 * sizeof(float));
        space->m_WorldPos.x = xform[9];
        space->m_WorldPos.y = xform[10];
        space->m_WorldPos.z = xform[11];

        // The "HpCockpit" hardpoint in parent space; the fallback is (0, 0, -4) and identity.
        long hardpointHandle = 0;
        HardpointInfo info;
        if (FindHardpointPS(WatchedObject(this)->GetIndex(), "HpCockpit", hardpointHandle, info))
        {
            m_HardpointPos.x = info.position.x;
            m_HardpointPos.y = info.position.y;
            m_HardpointPos.z = info.position.z;
            m_HardpointOrient = info.orient;
        }
        else
        {
            m_HardpointPos.x = 0.0f;
            m_HardpointPos.y = 0.0f;
            m_HardpointPos.z = -4.0f;   // 0xc0800000
            m_HardpointOrient.e[2][2] = 1.0f;
            m_HardpointOrient.e[1][1] = 1.0f;
            m_HardpointOrient.e[0][0] = 1.0f;
            m_HardpointOrient.e[2][1] = 0.0f;
            m_HardpointOrient.e[2][0] = 0.0f;
            m_HardpointOrient.e[1][2] = 0.0f;
            m_HardpointOrient.e[1][0] = 0.0f;
            m_HardpointOrient.e[0][2] = 0.0f;
            m_HardpointOrient.e[0][1] = 0.0f;
        }
    }

    // Retail tests the watcher again.
    const unsigned char* const heldAgain =
        reinterpret_cast<const unsigned char*>(m_Watched.Target());
    if (heldAgain == nullptr || heldAgain - WATCHABLE_OFFSET == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_CockpitCpp, 0x3c9,
              "no object linked to third person camera");
        m_Initialised = 1;
        return;
    }

    // A reset solve (dt 0) from an identity view, whatever it answers; its translation is also
    // cached in retail +0x130.
    Transform view;
    MakeIdentityView(&view);
    Solve(&view, 0.0f, true);
    CSpaceCamera* const space = SpaceCameraOf(this);
    space->m_World = view.rotation;
    space->m_WorldPos.x = view.translation.x;
    space->m_WorldPos.y = view.translation.y;
    space->m_WorldPos.z = view.translation.z;
    m_TranslationCache.x = view.translation.x;
    m_TranslationCache.y = view.translation.y;
    m_TranslationCache.z = view.translation.z;
    space->m_ViewDirty = 1;
    m_Initialised = 1;
}

void CThirdPersonCamera::Update(float deltaSeconds)
{
    // LAB_00518e40 (slot 0x6c). The identity view is built on every call.
    Transform view;
    MakeIdentityView(&view);

    // Skipped for the frame right after an attach.
    if (m_Initialised == 0)
    {
        if (Solve(&view, deltaSeconds, false))
        {
            CSpaceCamera* const space = SpaceCameraOf(this);
            space->m_World = view.rotation;
            space->m_WorldPos.x = view.translation.x;
            space->m_WorldPos.y = view.translation.y;
            space->m_WorldPos.z = view.translation.z;
            space->m_ViewDirty = 1;
        }
        else
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CockpitCpp, 0x3e9,
                  "third person camera unable to calculate viewer transform, missin linked Ship*");
        }
    }

    // HUDCamera's update, then the attach latch cleared.
    CHUDCamera::Update(deltaSeconds);
    m_Initialised = 0;
}

bool CThirdPersonCamera::Solve(Transform* out12, float deltaSeconds, bool reset)
{
    // FUN_00518f20.
    if (WatchedShip(this) == nullptr)
        return false;

    // The rotation pointer is kept and read again further down; M is a working copy.
    const Matrix* const shipRot = &WatchedObject(this)->GetTransform().rotation;
    Matrix m = *shipRot;

    const Vector shipPosRef = WatchedObject(this)->GetPosition();
    Vector pos = {shipPosRef.x, shipPosRef.y, shipPosRef.z};

    // The speed, rounded to float.
    const Vector velocity = WatchedObject(this)->GetVelocity();
    Vector heading = {velocity.x, velocity.y, velocity.z};
    const double speedExact = Vec3Length(&heading);
    const float speed = static_cast<float>(speedExact);

    // Over 1.0f (not for a NaN): the velocity again, normalised, and the heading replaced by
    // minus the rotation's column 2. Neither the direction nor Heading is read afterwards (in
    // retail the direction's frame slot is overwritten on every later path before a read).
    if (speedExact > 1.0f)
    {
        const Vector again = WatchedObject(this)->GetVelocity();
        Vector velocityDir;
        velocityDir.x = again.x;
        velocityDir.y = again.y;
        velocityDir.z = again.z;
        const double inv = 1.0f / Vec3Length(&velocityDir);
        velocityDir.x = static_cast<float>(velocityDir.x * inv);
        velocityDir.y = static_cast<float>(velocityDir.y * inv);
        velocityDir.z = static_cast<float>(velocityDir.z * inv);
        const float* const rot = &WatchedObject(this)->GetTransform().rotation.e[0][0];
        heading.x = -rot[2];
        heading.y = -rot[5];
        heading.z = -rot[8];
    }

    // Null allowed.
    IBehaviorManager* const manager = GetBehaviorManager(WatchedObject(this));

    // The reset: tracker seeded with this speed, level axis (0,0,-1), the orientation history
    // from the object's rotation, up = its column 1, and the manager put in level mode.
    if (reset)
    {
        m_SmoothedSpeed = speed;
        m_PrevSpeed = speed;
        m_SpeedSlack = 0.0f;
        m_LevelAxis.x = 0.0f;
        m_LevelAxis.y = 0.0f;
        m_LevelAxis.z = -1.0f;
        m_ResetOrient = WatchedObject(this)->GetTransform().rotation;
        Vector resetUp;
        GetColumn(&resetUp, m_ResetOrient, 1);
        m_UpAxis.x = resetUp.x;
        m_UpAxis.y = resetUp.y;
        m_UpAxis.z = resetUp.z;
        if (manager != nullptr)
        {
            manager->SetCameraMode(IBehaviorManager::CAMERA_MODE_LEVEL);
            Vector up;
            up.x = m_ResetOrient.e[0][1];
            up.y = m_ResetOrient.e[1][1];
            up.z = m_ResetOrient.e[2][1];
            manager->SubmitCameraUp(up);
        }
    }

    // The speed tracker. Speed * look-ahead stays unrounded until the (updated) slack is added
    // at the end.
    const double lookAheadBase = static_cast<double>(speed) * m_LookAheadMultiplier;
    // dt not above 1e-5 (or NaN) gives 0.0.
    double accel = 0.0;
    if (deltaSeconds > MIN_DELTA_TIME)
        accel = (static_cast<double>(speed) - m_PrevSpeed) / deltaSeconds;
    // The slack, zeroed when the unrounded sum is below zero.
    const double slackSum =
        (static_cast<double>(speed) - m_SmoothedSpeed) * deltaSeconds + m_SpeedSlack;
    m_SpeedSlack = static_cast<float>(slackSum);
    if (slackSum < 0.0f)
        m_SpeedSlack = 0.0f;
    // The catch-up limit, rounded to float.
    const double slack = m_SpeedSlack;
    const float limit = static_cast<float>(
        (slack * slack * SLACK_ACCEL_SCALE + 1.0f) * m_AccelerationLimit);
    // Ramp when the slack is over 0.01 or the acceleration strictly above the limit; otherwise
    // snap.
    bool ramp = true;
    if (!(static_cast<double>(m_SpeedSlack) > SLACK_THRESHOLD))
        ramp = accel > limit;
    if (ramp)
    {
        // limit * dt onto the smoothed speed, capped by k*k*speed + speed with k = slack * 0.04f
        // -- the cap rounded, the ramp compared unrounded.
        const double ramped = static_cast<double>(limit) * deltaSeconds + m_SmoothedSpeed;
        m_SmoothedSpeed = static_cast<float>(ramped);
        const double k = static_cast<double>(m_SpeedSlack) * SLACK_CAP_SCALE;
        const float cap = static_cast<float>(k * k * speed + speed);
        if (ramped > cap)
            m_SmoothedSpeed = cap;
    }
    else
    {
        m_SmoothedSpeed = speed;
    }
    const float lookAhead = static_cast<float>(lookAheadBase + m_SpeedSlack);

    // The camera offset = hardpoint + ((look offset + extra offset) + (0, 0, look-ahead)), each
    // sum rounded to float.
    Vector cameraOffset = {m_HardpointPos.x, m_HardpointPos.y, m_HardpointPos.z};
    Vector lookAheadOffset;
    lookAheadOffset.x = 0.0f;
    lookAheadOffset.y = 0.0f;
    lookAheadOffset.z = lookAhead;
    Vector lookOffsetSum;
    Vec3AddStored(&lookOffsetSum, &m_LookOffsetX, &m_ExtraOffsetX);
    Vector offsetPlusLookAhead;
    Vec3AddStored(&offsetPlusLookAhead, &lookOffsetSum.x, &lookAheadOffset.x);
    cameraOffset.x = static_cast<float>(static_cast<double>(offsetPlusLookAhead.x) + cameraOffset.x);
    cameraOffset.y = static_cast<float>(static_cast<double>(cameraOffset.y) + offsetPlusLookAhead.y);
    cameraOffset.z = static_cast<float>(static_cast<double>(cameraOffset.z) + offsetPlusLookAhead.z);

    // Every slerp below writes QSlerp and converts back from the copy QSlerpCopy, as retail does.
    Quaternion qSlerp;
    Quaternion qSlerpCopy;

    // Auto-level only with retail +0x13c set, a manager, and the manager's camera-level status.
    if (m_CameraLevelEnabled != 0 && manager != nullptr && manager->GetCameraLevelStatus())
    {
        if (manager->GetUserTurningInputState())
        {
            // The player is steering: tell the manager the reset orientation's up (column 1).
            Vector up;
            up.x = m_ResetOrient.e[0][1];
            up.y = m_ResetOrient.e[1][1];
            up.z = m_ResetOrient.e[2][1];
            manager->SubmitCameraUp(up);

            // q(M levelled to retail +0x204).
            Matrix levelled;
            CameraOrientFromForwardAndUp(&levelled, &m, &m_UpAxis);
            Quaternion qFromUpAxis;
            CockpitMathEngine()->MatrixToQuaternion(qFromUpAxis, levelled);

            // q(M levelled to the reset up).
            Vector historyUp;
            GetColumn(&historyUp, m_ResetOrient, 1);
            CameraOrientFromForwardAndUp(&levelled, &m, &historyUp);
            Quaternion qFromHistory;
            CockpitMathEngine()->MatrixToQuaternion(qFromHistory, levelled);

            const float t = static_cast<float>(static_cast<double>(deltaSeconds) * m_TurnRateScale);
            CockpitMathEngine()->QuatSlerp(qSlerp, qFromUpAxis, qFromHistory, t);

            // Back to a matrix; up = its column 1; M = it.
            qSlerpCopy = qSlerp;
            Matrix slerped;
            CockpitMathEngine()->QuaternionToMatrix(slerped, qSlerpCopy);
            Vector slerpedUp;
            GetColumn(&slerpedUp, slerped, 1);
            m = slerped;
            m_UpAxis.x = slerpedUp.x;
            m_UpAxis.y = slerpedUp.y;
            m_UpAxis.z = slerpedUp.z;
        }
        else
        {
            const Vector shipUp = manager->GetShipUpDirection();
            Vector levelUp;
            levelUp.x = shipUp.x;
            levelUp.y = shipUp.y;
            levelUp.z = shipUp.z;

            // In jump states 2 or 3 (+0x158; the object is tested but not its class), an up
            // other than exactly (0, 1, 0) -- NaN included -- is replaced by it and pushed to the
            // manager.
            const unsigned char* const held =
                reinterpret_cast<const unsigned char*>(m_Watched.Target());
            if (held != nullptr && held - WATCHABLE_OFFSET != nullptr)
            {
                CClientShipGameobj* const shipGo = static_cast<CClientShipGameobj*>(
                    dynamic_cast<CClientGameobj*>(reinterpret_cast<IObjInspect*>(
                        const_cast<unsigned char*>(held - WATCHABLE_OFFSET))));
                const int state = shipGo->m_JumpState;
                if ((state == JUMP_STATE_JUMP_OUT_TUNNEL || state == JUMP_STATE_JUMP_IN_TUNNEL) &&
                    (levelUp.x != 0.0f || levelUp.y != 1.0f || levelUp.z != 0.0f))
                {
                    levelUp.x = 0.0f;
                    levelUp.y = 1.0f;
                    levelUp.z = 0.0f;
                    Vector up;
                    up.x = 0.0f;
                    up.y = 1.0f;
                    up.z = 0.0f;
                    manager->SetShipUpDirection(up);
                }
            }

            // M levelled to that up; how far it is from retail +0x204, and how far the levelled up is
            // from the ship's own (both rounded).
            Matrix levelled;
            CameraOrientFromForwardAndUp(&levelled, &m, &levelUp);
            float dot = static_cast<float>(
                (static_cast<double>(levelUp.z) * m_UpAxis.z +
                 static_cast<double>(levelUp.y) * m_UpAxis.y) +
                static_cast<double>(levelUp.x) * m_UpAxis.x);
            const float upAgree = static_cast<float>(
                (static_cast<double>(levelled.e[2][1]) * shipRot->e[2][1] +
                 static_cast<double>(levelled.e[1][1]) * shipRot->e[1][1]) +
                static_cast<double>(levelled.e[0][1]) * shipRot->e[0][1]);

            if (dot > LEVEL_TURN_MIN_DOT)
            {
                // Unless the two ups already agree (|dot| not under 0.9999f), turn from M
                // levelled to retail +0x204 towards Levelled at (max(dot, 0) + 1) * retail +0x200 * dt * 0.5f.
                if (fabs(static_cast<double>(dot)) < LEVEL_TURN_MAX_DOT)
                {
                    Matrix fromUpAxis;
                    CameraOrientFromForwardAndUp(&fromUpAxis, &m, &m_UpAxis);
                    Quaternion qTowards;
                    CockpitMathEngine()->MatrixToQuaternion(qTowards, levelled);
                    Quaternion qFrom;
                    CockpitMathEngine()->MatrixToQuaternion(qFrom, fromUpAxis);
                    if (dot < 0.0f)
                        dot = 0.0f;
                    const float t = static_cast<float>(
                        (static_cast<double>(dot) + 1.0f) * m_TurnRateScale * deltaSeconds * 0.5f);
                    CockpitMathEngine()->QuatSlerp(qSlerp, qFrom, qTowards, t);
                    qSlerpCopy = qSlerp;
                    Matrix turned;
                    CockpitMathEngine()->QuaternionToMatrix(turned, qSlerpCopy);
                    Vector turnedUp;
                    GetColumn(&turnedUp, turned, 1);
                    levelled = turned;
                    levelUp.x = turnedUp.x;
                    levelUp.y = turnedUp.y;
                    levelUp.z = turnedUp.z;
                }

                m_UpAxis.x = levelUp.x;
                m_UpAxis.y = levelUp.y;
                m_UpAxis.z = levelUp.z;
                Vector up;
                up.x = levelled.e[0][1];
                up.y = levelled.e[1][1];
                up.z = levelled.e[2][1];
                m = levelled;
                manager->SubmitCameraUp(up);
            }
            else if (static_cast<double>(upAgree) > LEVEL_UP_AGREE_DOT)
            {
                // Almost opposite, but the ship's own up agrees: adopt it without turning.
                m_UpAxis.x = levelUp.x;
                m_UpAxis.y = levelUp.y;
                m_UpAxis.z = levelUp.z;
            }
        }
    }

    if (reset)
    {
        m_ResetOrient = m;
        Vector offset;
        CockpitMathEngine()->TransformMatrix(offset, m, AsVector(&cameraOffset));
        pos.x = static_cast<float>(static_cast<double>(offset.x) + pos.x);
        pos.y = static_cast<float>(static_cast<double>(offset.y) + pos.y);
        pos.z = static_cast<float>(static_cast<double>(offset.z) + pos.z);
    }
    else
    {
        // q(M) before the turn.
        Quaternion qBeforeTurn;
        CockpitMathEngine()->MatrixToQuaternion(qBeforeTurn, m);

        // The object's axis throttle (answer ignored), into M's frame. Retail's out buffer is
        // the stack slot that still holds OffsetPlusLookAhead, so a getter that writes nothing
        // leaves that there.
        Vector throttle;
        throttle.x = offsetPlusLookAhead.x;
        throttle.y = offsetPlusLookAhead.y;
        throttle.z = offsetPlusLookAhead.z;
        WatchedObject(this)->GetAxisThrottle(throttle);
        Vector local;
        CockpitMathEngine()->TransposeTransform(local, m,
                                                throttle);
        Vector localThrottle;
        localThrottle.x = local.x;
        localThrottle.y = local.y;
        localThrottle.z = local.z;

        // ThrottleTurn = identity, turned by the throttle.
        Matrix throttleTurn;
        MatrixSetIdentity(throttleTurn);
        if (localThrottle.x > 0.0f)
        {
            RotatePitchRows(throttleTurn,
                            -(static_cast<double>(localThrottle.x) * m_VerticalTurnUpAngle));
            RotateYawRows(throttleTurn,
                          -(static_cast<double>(localThrottle.y) * m_HorizontalTurnAngle));
        }
        else
        {
            // Not above zero, or NaN: the down angle, and yaw scaled by |x| * 0.8f + 1.0.
            RotatePitchRows(throttleTurn,
                            -(static_cast<double>(localThrottle.x) * m_VerticalTurnDownAngle));
            const double scale = fabs(static_cast<double>(localThrottle.x)) * DOWN_TURN_YAW_SCALE + 1.0;
            RotateYawRows(throttleTurn,
                          scale * -(static_cast<double>(localThrottle.y) * m_HorizontalTurnAngle));
        }

        Matrix product;
        CockpitMulMatrix(&product, &m, &throttleTurn);
        m = product;

        // The level axis through the ship's live rotation, against M's column 1.
        Vector levelWorld;
        CockpitMathEngine()->TransformMatrix(levelWorld, *shipRot, AsVector(&m_LevelAxis));
        Vector camUp;
        GetColumn(&camUp, m, 1);
        Vector levelDir;
        levelDir.x = levelWorld.x;
        levelDir.y = levelWorld.y;
        levelDir.z = levelWorld.z;
        const double axisDot = Vec3DotZyx(&camUp, &levelDir);

        // Unless the two are (anti)parallel, the target frame is {normalise(LevelDir x CamUp),
        // normalise(that x LevelDir), -LevelDir} by columns; otherwise M itself.
        Matrix targetFrame;
        if (fabs(axisDot) < LEVEL_AXIS_MAX_DOT)
        {
            Vector right;
            Vec3CrossStored(&right, &levelDir, &camUp);
            Vec3NormaliseInPlace(&right);
            Vector up;
            Vec3CrossStored(&up, &right, &levelDir);
            Vec3NormaliseInPlace(&up);
            SetColumn(targetFrame, 0, &right);
            SetColumn(targetFrame, 1, &up);
            Vector back = {-levelDir.x, -levelDir.y, -levelDir.z};   // FUN_00411350
            SetColumn(targetFrame, 2, &back);
        }
        else
        {
            targetFrame = m;
        }

        Quaternion qTarget;
        CockpitMathEngine()->MatrixToQuaternion(qTarget, targetFrame);
        Quaternion qTurned;
        CockpitMathEngine()->MatrixToQuaternion(qTurned, m);

        // The angle between their column 2s: the cosine clamped to [0, 1] (the low test on the
        // unrounded value, the high on the rounded one).
        Vector camBack;
        GetColumn(&camBack, m, 2);
        Vector targetBack;
        GetColumn(&targetBack, targetFrame, 2);
        const double cosSum =
            (static_cast<double>(camBack.z) * targetBack.z +
             static_cast<double>(camBack.y) * targetBack.y) +
            static_cast<double>(targetBack.x) * camBack.x;
        float cosValue = static_cast<float>(cosSum);
        if (cosSum < 0.0)
            cosValue = 0.0f;
        else if (static_cast<double>(cosValue) > 1.0)
            cosValue = 1.0f;
        const float angle = static_cast<float>(acos(static_cast<double>(cosValue)));

        // The turn rate W = angle / dt, its growth capped by retail +0x1d4; the slerp fraction
        // dt / angle * W (1.0f for an angle not above 1e-4), capped by retail +0x1d8 -- which then also
        // recomputes W from the rounded 1/dt. W is kept in retail +0x1ac.
        const double invDt = 1.0f / static_cast<double>(deltaSeconds);
        const float invDtStored = static_cast<float>(invDt);
        double rate = invDt * angle;
        if (rate - m_PrevAngularRate > m_AngularAcceleration)
            rate = static_cast<double>(m_AngularAcceleration) + m_PrevAngularRate;
        float fraction = 1.0f;
        if (static_cast<double>(angle) > MIN_TURN_ANGLE)
            fraction = static_cast<float>(static_cast<double>(deltaSeconds) / angle * rate);
        if (fraction > m_AngularSlerpMultiplier)
        {
            fraction = m_AngularSlerpMultiplier;
            rate = static_cast<double>(invDtStored) * fraction * angle;
        }
        m_PrevAngularRate = static_cast<float>(rate);

        CockpitMathEngine()->QuatSlerp(qSlerp, qTarget, qTurned, fraction);
        qSlerpCopy = qSlerp;
        Matrix slerped;
        CockpitMathEngine()->QuaternionToMatrix(slerped, qSlerpCopy);
        m = slerped;

        // The offset through M onto the position -- via the Win3D engine cache DAT_006679d8,
        // not the cockpit one.
        Vector offset;
        Win3DTransformByMatrix(offset, m, AsVector(&cameraOffset));
        pos.x = static_cast<float>(static_cast<double>(offset.x) + pos.x);
        pos.y = static_cast<float>(static_cast<double>(pos.y) + offset.y);
        pos.z = static_cast<float>(static_cast<double>(pos.z) + offset.z);

        // The new level axis = -(ship rotation^T * M's column 2).
        Vector newBack;
        GetColumn(&newBack, m, 2);
        Vector backLocal;
        CockpitMathEngine()->TransposeTransform(backLocal, *shipRot, AsVector(&newBack));
        m_LevelAxis.x = -backLocal.x;
        m_LevelAxis.y = -backLocal.y;
        m_LevelAxis.z = -backLocal.z;

        // The history = M, then M = slerp(q(M), q(before), retail +0x1e8).
        m_ResetOrient = m;
        Quaternion qAfterTurn;
        CockpitMathEngine()->MatrixToQuaternion(qAfterTurn, m);
        const float lookAheadSlerp = m_TurnLookAheadSlerpAmount;
        CockpitMathEngine()->QuatSlerp(qSlerp, qAfterTurn, qBeforeTurn, lookAheadSlerp);
        qSlerpCopy = qSlerp;
        CockpitMathEngine()->QuaternionToMatrix(slerped, qSlerpCopy);
        m = slerped;
    }

    m_TranslationCache.x = pos.x;
    m_TranslationCache.y = pos.y;
    m_TranslationCache.z = pos.z;
    m_PrevSpeed = speed;
    CHUDCamera::ApplyShake(&m);
    out12->rotation = m;
    out12->translation.x = m_TranslationCache.x;
    out12->translation.y = m_TranslationCache.y;
    out12->translation.z = m_TranslationCache.z;
    return true;
}

bool CThirdPersonCamera::Load(const char* cockpitINIPath)
{
    // FUN_005187d0, in retail's order.
    bool ok = true;

    INIReader reader;
    if (!reader.Open(cockpitINIPath, false))
    {
        // Client\space\Cockpit.cpp:0x347
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: third person cockpit file not found '%s'\n",
              g_CockpitCpp, 0x347, cockpitINIPath);
        ok = false;
    }

    // Retail walks every header only to warn about [m_ThirdPerson]; no key is read from it. The
    // camera's real parameters come from the ship archetype (slot 0x58).
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("ThirdPerson"))
        {
            // Client\space\Cockpit.cpp:0x34e
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: [ThirdPerson] is obsolete in file %s\n",
                  g_CockpitCpp, 0x34e, cockpitINIPath);
        }
    }

    // The 4:3 aspect sanity check, read through the vtable (slots 0x18 and 0x1c).
    ICamera* const space = AsCamera(SpaceCameraOf(this));

    const double tanX = tan(static_cast<double>(space->GetHalfFovXDeg() * DEGREES_TO_RADIANS));
    const double tanY = tan(static_cast<double>(space->GetFovYDeg() * DEGREES_TO_RADIANS));
    const double aspect = tanX / tanY;

    if (fabs(aspect - EXPECTED_ASPECT) >= ASPECT_TOLERANCE)
    {
        // Client\space\Cockpit.cpp:0x35e
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: cockpit aspect (%f) is not PC-compatible?\n",
              g_CockpitCpp, 0x35e, aspect);
        ok = false;
    }

    return ok;
}

char const* CThirdPersonCamera::GetName()
{
    return ThirdPersonCameraGetName();
}

void CThirdPersonCamera::Deactivate()
{
    DerivedDeactivate();
}

void CThirdPersonCamera::DrawScene(unsigned layerFlags, unsigned param2)
{
    SpaceCameraRenderSlot78(this, layerFlags, param2);
}
