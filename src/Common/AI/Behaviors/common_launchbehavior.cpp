// The Launch behavior: the fly-out an NPC ship performs when it launches from an object, with
// its shields down and a time limit.
//
// The class is declared in common_launchbehavior.h. The behavior has no name, so no directive
// can ask for it; StartLaunchSequence sets it up and Update steps through m_ModeState164.
//
// Retail: Common.dll, class LaunchBehavior.

#include "AI/Behaviors/common_launchbehavior.h"

#include <cmath>
#include <cstring>

#include "Common/SystemManager.h"
#include "Common/IObjInspectImpl.h"

// DAT_063fc538 caches FUN_06391cf0, the DACOM_Acquire("3DMathEngine") ported as
// Acquire3DMathEngine().
#include "Common/Csys.h"   // Transform / Matrix / Acquire3DMathEngine
#include "X86Math/X86Math.h"       // CI3DMathEngine::TransposeTransform, Vector, Matrix
#include "Math/X87Trig.h"      // retail's inline FSIN / FCOS (RotateBasisRowsXZ)
#include "Common/INIReader.h"    // VecNormalize3 (FUN_062e1680) -- StartLaunchSequence
#include "Common/AISteer.h" // ClampedDot3 (FUN_062e1630), GetObjectTypeOrZero (FUN_062e6200)
#include "Common/IObjDB.h"  // IObjDB::GetZoneDB -- FetchSystemID
#include "Common/Universe.h" // Universe::ISystem::GetId -- FetchSystemID
#include "AI/AISteerInternal.h"  // the free AI geometry functions

// FUN_062ce320: rotates the (x, z) pair of each row of a 3x3 basis by Angle, in place, using
// the original x for z'. Products and sums stay unrounded; each result is stored as float.
// Update() case 5 and StartLaunchSequence() inline the same loop with DAT_0639e2d0 (the float
// pi widened to double), so they share this body.
static void RotateBasisRowsXZ(Vector* rows, double angle)
{
    double const cos = X87Cos(angle);
    double const sin = X87Sin(angle);
    for (int row = 0; row < 3; ++row)
    {
        double const x = rows[row].x;
        double const z = rows[row].z;
        rows[row].x = (float)(x * cos - sin * z);
        rows[row].z = (float)(cos * z + x * sin);
    }
}

// FUN_062cd640. Move is a MoveIdea (FUN_062d4e60), Face a FaceIdea (FUN_062d6750).
CLaunchBehavior::CLaunchBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_Move()
    , m_Face()
    , m_ModeState164(0)
    , m_Watcher168()
    , m_CachedSystemID170(0)
    , m_TargetType174(0)
    , m_DockPortIndex(0)
    , m_StraightLaunch(0)
    , m_LaunchDwellDuration(3.5f)
    , m_LaunchDwellElapsed(0.0f)
    , m_TotalLaunchElapsed(0.0f)
    , m_LaunchTimeout(0.0f)
    , m_LaunchOffset{}
    , m_DockPointC{}
    , m_LaunchBasis{}
    , m_DockPointB{}
    , m_ApproachBasis2{}
    , m_DockPointA{}
    , m_ApproachBasis3{}
    , m_LaunchThrottleScale(15.0f)
    , m_HalfThrottleOnExit(0)
    , m_FlipHeadingOnExit(0)
{
}

// FUN_062cd700 (scalar deleting FUN_062cd6e0): clears +0x168, then Face's watcher
// (+0xb8), then Move's (+0x40); ~Behavior (FUN_062d2080) chains after.
CLaunchBehavior::~CLaunchBehavior()
{
    m_Watcher168.Set(nullptr);
    m_Face.m_Watcher.Set(nullptr);
    m_Move.m_Watcher.Set(nullptr);
}

// Slot 1, LAB_062cd790.
bool CLaunchBehavior::SetContext(IObjRW* param1, IBehaviorManager* param2, SystemManager* param3)
{
    if (!BindContext(param1, param2, param3))                     // FUN_062d2090
        return false;

    // Both ideas get the raw incoming Param2 as the manager argument.
    m_Move.SetContext(m_OwnerContext, m_SysMgr, param2);

    // FUN_062d5980(&Move, 0), MoveIdea::SetMode(0).
    ReleaseApproachStep(MOVE_MODE_ENGINE);

    m_Face.SetContext(m_OwnerContext, m_SysMgr, param2);

    // A player-flown ship gets a 15-second launch timeout, an NPC 60.
    m_LaunchTimeout = NestedNavQuery0xbc() ? 15.0f : 60.0f;

    return true;
}

// Slot 3, FUN_062cd830.
void CLaunchBehavior::Engage()
{
    CBehavior::OnEngage();

    // The current system's id through the manager's object database.
    m_CachedSystemID170 = FetchSystemID();

    // FUN_062e6200 null-checks its argument itself.
    CWatchable const* watched168 = m_Watcher168.Target();
    void const* rawBlock = watched168 ? (reinterpret_cast<unsigned char const*>(watched168) - 8) : nullptr;
    m_TargetType174 = GetObjectTypeOrZero(ObjInspectOf(rawBlock));

    m_SysMgr->m_GunGroups.SetShieldActive(0); // FUN_062e9a60

    m_ModeState164 = LAUNCH_STATE_DWELL;
    m_StraightLaunch = 0;
    m_LaunchDwellElapsed = 0.0f;
    m_TotalLaunchElapsed = 0.0f;

    SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);                                            // FUN_062d21d0
}

// Slot 4, FUN_062cd8b0. Move commits before Face here.
void CLaunchBehavior::Disengage()
{
    ReleaseSubObject(&m_Move);
    ReleaseSubObject(&m_Face);

    CBehavior::OnDisengage();

    m_SysMgr->m_GunGroups.SetShieldActive(1);

    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);

    m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);

    m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_LAUNCH, 0);
}

// Slot 5, LAB_062cd910.
int CLaunchBehavior::SetModeFromFlags()
{
    int mode = (m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) ? 0 : 2;
    if (m_UpdateResult == BEHAVIOR_UPDATE_FINISHED || m_UpdateResult == BEHAVIOR_UPDATE_ABORTED)
        mode = 2;
    if (m_Disabled != 0)
    {
        m_Readiness = 3;
        return 3;
    }
    m_Readiness = mode;
    return mode;
}

// Slot 10, FUN_062cdf30.
bool CLaunchBehavior::ApplyDirective(void const* param)
{
    // FUN_062e74a0 on the op's m_LaunchObjectID; set_pointer only when the Watchable differs.
    void* found = FindLaunchObject(m_SysMgr, param);
    void* adjusted = found ? (static_cast<unsigned char*>(found) + 8) : nullptr;
    CWatchable const* adjustedWatchable = static_cast<CWatchable const*>(adjusted);

    if (adjustedWatchable != m_Watcher168.Target())
        m_Watcher168.Set(adjustedWatchable);

    m_DockPortIndex = static_cast<pub::AI::CDirectiveLaunchOp const*>(param)->m_DockPortIndex;

    CWatchable const* watched168 = m_Watcher168.Target();
    void const* rawBlock = watched168 ? (reinterpret_cast<unsigned char const*>(watched168) - 8) : nullptr;

    if (rawBlock != nullptr)
    {
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return true;
    }

    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return false;
}

// Slot 7, LAB_062cd950 (no Ghidra decompile; from the raw listing). m_ModeState164:
//   1 dwell for m_LaunchDwellDuration (3.5 s), 2 fetch the dock hardpoints and fall into 3,
//   3 pick the launch path from m_DockPortIndex, 4 align along the approach (skipped when
//   m_StraightLaunch), 5 fly out to m_DockPointC, 6 optional pi turn after exit.
// Every out-of-range or mid-case abort lands on the plain tail 062cdc79 (result 0, mode
// unchanged); Ghidra shows it with the same label text as case 6's entry 062cdea8.
int CLaunchBehavior::Update()
{
    if (m_OwnerContext == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }
    CWatchable const* watched168 = m_Watcher168.Target();
    if (watched168 == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    // A system change since Engage() aborts with 2.
    if (m_CachedSystemID170 != FetchSystemID())
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    // Launch timeout. Strictly greater aborts.
    if (m_TotalLaunchElapsed > m_LaunchTimeout)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }
    m_TotalLaunchElapsed += m_DeltaTime;

    switch (m_ModeState164)
    {
    case LAUNCH_STATE_DWELL:
    {
        // Strictly greater advances.
        if (m_LaunchDwellElapsed > m_LaunchDwellDuration)
            m_ModeState164 = LAUNCH_STATE_PLAN_APPROACH;
        m_LaunchDwellElapsed += m_DeltaTime;
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        return BEHAVIOR_UPDATE_BUSY;
    }
    case LAUNCH_STATE_PLAN_APPROACH:
    {
        ComputeLaunchApproachTransform();
        // Also reached by the helper's early return on a successful get_hardpoint; retail
        // then falls straight into case 3.
        m_ModeState164 = LAUNCH_STATE_AWAIT_PORT;
        [[fallthrough]];
    }
    case LAUNCH_STATE_AWAIT_PORT:
    {
        if (m_DockPortIndex >= 0)
        {
            StartLaunchSequence();                                   // FUN_062cdfa0
            m_ModeState164 = LAUNCH_STATE_EXIT_BAY;
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }
        if (m_DockPortIndex == -1)
        {
            m_ModeState164 = LAUNCH_STATE_PLAN_APPROACH;
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }
        if (m_DockPortIndex == -2)
        {
            Disengage();                                             // own slot 4
            m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
            return BEHAVIOR_UPDATE_ABORTED;
        }
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        return BEHAVIOR_UPDATE_BUSY;
    }
    case LAUNCH_STATE_EXIT_BAY:
    {
        if (m_StraightLaunch != 0)
        {
            SetApproachSpeedParam(25.0f);
            ReleaseApproachStep(MOVE_MODE_ENGINE);
            m_ModeState164 = LAUNCH_STATE_FLY_OUT;
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }

        PushApproachBasisToSubObjectB(&m_ApproachBasis2[0]);
        TickSubObject(&m_Face, m_DeltaTime);
        SetApproachOffset(&m_DockPointB);
        SetApproachSpeedParam(5.0f);
        ReleaseApproachStep(MOVE_MODE_TRADELANE);
        SetApproachThrottleScale(m_LaunchThrottleScale);
        SetApproachMode(MOVE_STOP_FLY_THROUGH);
        int tickResult = TickSubObject(&m_Move, m_DeltaTime);
        if (tickResult != 1)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }
        SetApproachSpeedParam(15.0f);
        m_ModeState164 = LAUNCH_STATE_FLY_OUT;
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        return BEHAVIOR_UPDATE_BUSY;
    }
    case LAUNCH_STATE_FLY_OUT:
    {
        PushApproachBasisToSubObjectB(&m_LaunchBasis[0]);
        TickSubObject(&m_Face, m_DeltaTime);
        SetApproachOffset(&m_DockPointC);
        SetApproachMode(MOVE_STOP_FLY_THROUGH);
        int tickResult = TickSubObject(&m_Move, m_DeltaTime);

        // Delta1 is stored to float.
        float const delta1X = m_DockPointC.x - m_DockPointB.x;
        float const delta1Y = m_DockPointC.y - m_DockPointB.y;
        float const delta1Z = m_DockPointC.z - m_DockPointB.z;

        // The inlined FUN_062e6d40 cache refresh.
        SystemManager* const sys = m_SysMgr;
        if (sys->m_SelfTarget.m_PosValid == 0)
            EnsureNestedNavPositionCached();

        // Delta2 is loaded unconditionally and never stored; a tick result of 1 then skips
        // the dot test.
        double const delta2X = (double)sys->m_SelfTarget.m_CachedPos.x - m_DockPointC.x;
        double const delta2Y = (double)sys->m_SelfTarget.m_CachedPos.y - m_DockPointC.y;
        double const delta2Z = (double)sys->m_SelfTarget.m_CachedPos.z - m_DockPointC.z;
        if (tickResult != 1)
        {
            // Continue only on a strictly positive dot (DAT_06399408 = 0.0f).
            double const dot = (delta1Z * delta2Z + delta1Y * delta2Y) + delta1X * delta2X;
            if (!(dot > 0.0))
            {
                m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
                return BEHAVIOR_UPDATE_BUSY;
            }
        }

        ReleaseSubObject(&m_Move);
        m_SysMgr->m_GunGroups.SetShieldActive(1);

        if (m_HalfThrottleOnExit != 0)
            AdjustNavHelperThrottle(0.5f);

        if (m_FlipHeadingOnExit != 0)
        {
            // DAT_0639e2d0 = 0x400921FB60000000, the float pi widened: it overshoots true pi,
            // so sin() is -8.742278e-08, not 0.
            RotateBasisRowsXZ(m_LaunchBasis, 3.1415927410125732);

            m_ModeState164 = LAUNCH_STATE_TURN_AROUND;
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }

        m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }
    case LAUNCH_STATE_TURN_AROUND:
    {
        // pi/8 as an immediate (0x3ec90fdb), not from .rdata.
        SetHardpointCone(0.39269909f);
        PushApproachBasisToSubObjectB(&m_LaunchBasis[0]);
        int tickResult = TickSubObject(&m_Face, m_DeltaTime);
        if (tickResult != 1)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }
        m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }
    default:
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        return BEHAVIOR_UPDATE_BUSY;
    }
}

// ----------------------------------------------------------------------------
// Helpers.
// ----------------------------------------------------------------------------
// m_ObjectDB (+0x18, set through Behavior::SetObjectDB from FUN_062d2830) -> GetZoneDB (IObjDB
// slot 2) -> ISystem slot 0, no null tests.
unsigned CLaunchBehavior::FetchSystemID() const
{
    Universe::ISystem const* const system = m_ObjectDB->GetZoneDB();
    return system->GetID();
}

// FUN_062e74a0 on the op's m_LaunchObjectID.
void* CLaunchBehavior::FindLaunchObject(SystemManager* sysMgr, void const* param)
{
    return sysMgr->m_Timers.FindVerifiedObject(
        &static_cast<pub::AI::CDirectiveLaunchOp const*>(param)->m_LaunchObjectID);
}

// SetContext()'s m_LaunchTimeout selector: is_player() on SystemManager+0x1580 (retail spells
// the single load as `ADD EAX,0x14fc; MOV EAX,[EAX+0x84]`), no null test. FaceBehavior::Update
// has the identical chain (062c8e0a, 062c92d8).
bool CLaunchBehavior::NestedNavQuery0xbc()
{
    SystemManager const* const sys = m_SysMgr;
    return sys->m_SelfTarget.m_Iface->IsPlayer();
}

// ----------------------------------------------------------------------------
// Update() case 2's payload (062cda2f-062cdbdd). The three get_dock_hardpoints out-buffers
// are disjoint 0x30-byte frame slots. A successful get_hardpoint("hpmount") on
// m_OwnerContext skips the tail; the tail runs only on failure. FUN_062d5a80 stores
// m_LaunchOffset into Move+0x4c (MoveIdea::m_Offset4c).
void CLaunchBehavior::ComputeLaunchApproachTransform()
{
    // Unguarded: Update()'s entry gate already proved both halves non-null.
    CWatchable const* const watched = m_Watcher168.Target();
    void const* const owner = reinterpret_cast<unsigned char const*>(watched) - 8;

    // Retail leaves these three uninitialised too -- get_dock_hardpoints fills them.
    Transform xformA;
    Transform xformB;
    Transform xformC;
    ObjInspectOf(owner)->GetDockHardpoints(m_DockPortIndex, nullptr,
                                             &xformA, &xformB, &xformC, nullptr);

    m_DockPointA = xformA.translation;
    std::memcpy(m_ApproachBasis3, &xformA.rotation, sizeof(m_ApproachBasis3));
    m_DockPointB = xformB.translation;
    std::memcpy(m_ApproachBasis2, &xformB.rotation, sizeof(m_ApproachBasis2));
    m_DockPointC = xformC.translation;
    std::memcpy(m_LaunchBasis, &xformC.rotation, sizeof(m_LaunchBasis));

    Vector hardpointPos;
    Matrix hardpointOrient;
    if (m_OwnerContext->GetHardpoint("hpmount", &hardpointPos,
                                                       &hardpointOrient) != 0)
        return;  // non-zero skips the tail

    SystemManager* const sys = m_SysMgr;

    // The same inlined cache refresh case 5 uses (latch +0x157a).
    if (sys->m_SelfTarget.m_PosValid == 0)
        EnsureNestedNavPositionCached();

    m_LaunchOffset.x = hardpointPos.x - sys->m_SelfTarget.m_CachedPos.x;
    m_LaunchOffset.y = hardpointPos.y - sys->m_SelfTarget.m_CachedPos.y;
    m_LaunchOffset.z = hardpointPos.z - sys->m_SelfTarget.m_CachedPos.z;

    Transform const& ownerXform = sys->m_SelfTarget.m_Iface->GetTransform();

    CI3DMathEngine* const math = Acquire3DMathEngine();

    // Slot +0x38: the world-space hardpoint offset rotated into the owner's local frame.
    Vector rotated = {0.0f, 0.0f, 0.0f};
    math->TransposeTransform(rotated, ownerXform.rotation, m_LaunchOffset);
    m_LaunchOffset = rotated;

    m_Move.m_Offset4c = m_LaunchOffset;                              // FUN_062d5a80
}

// FUN_062cdfa0, called only from Update() case 3, which ignores the result. Re-reads the
// terminal's dock hardpoints (same mapping as case 2), decides whether the approach is
// already straight enough to skip the alignment stage, then special-cases the terminal type.
//   Dir1 = normalize(B - A), Dir2 = normalize(C - B)
//   Dot1 = Dir1 . Dir2, Dot2 = m_ApproachBasis2.z . Dir1 (both stored to float)
//   Dir3 = normalize(m_ApproachBasis3.z + m_ApproachBasis2.z + m_LaunchBasis.z)
//   Dot3 = Dir1 . Dir3 (left unrounded)
// m_StraightLaunch needs all three strictly above 0.999 / 0.99 / 0.9999 (doubles
// DAT_0639fd40 / DAT_0639dfe8 / DAT_0639fd38); unordered clears it.
bool CLaunchBehavior::StartLaunchSequence()
{
    CWatchable const* const watched = m_Watcher168.Target();
    if (watched == nullptr)
        return false;
    void const* const owner = reinterpret_cast<unsigned char const*>(watched) - 8;

    // Retail leaves all four out-buffers uninitialised; get_dock_hardpoints fills them.
    TerminalType type;
    Transform xformA;
    Transform xformB;
    Transform xformC;
    ObjInspectOf(owner)->GetDockHardpoints(m_DockPortIndex, &type,
                                             &xformA, &xformB, &xformC, nullptr);
    m_DockPointA = xformA.translation;
    std::memcpy(m_ApproachBasis3, &xformA.rotation, sizeof(m_ApproachBasis3));
    m_DockPointB = xformB.translation;
    std::memcpy(m_ApproachBasis2, &xformB.rotation, sizeof(m_ApproachBasis2));
    m_DockPointC = xformC.translation;
    std::memcpy(m_LaunchBasis, &xformC.rotation, sizeof(m_LaunchBasis));

    Vector scratch;
    scratch.x = m_DockPointB.x - m_DockPointA.x;
    scratch.y = m_DockPointB.y - m_DockPointA.y;
    scratch.z = m_DockPointB.z - m_DockPointA.z;
    Vector dir1;
    VecNormalize3(&scratch, &dir1);                                              // FUN_062e1680

    scratch.x = m_DockPointC.x - m_DockPointB.x;
    scratch.y = m_DockPointC.y - m_DockPointB.y;
    scratch.z = m_DockPointC.z - m_DockPointB.z;
    Vector dir2;
    VecNormalize3(&scratch, &dir2);

    float const dot1 = ClampedDot3(dir1, dir2);                                  // FUN_062e1630

    Vector basis2Z;
    basis2Z.x = m_ApproachBasis2[0].z;
    basis2Z.y = m_ApproachBasis2[1].z;
    basis2Z.z = m_ApproachBasis2[2].z;
    float const dot2 = ClampedDot3(basis2Z, dir1);

    Vector launchZ;
    launchZ.x = m_LaunchBasis[0].z;
    launchZ.y = m_LaunchBasis[1].z;
    launchZ.z = m_LaunchBasis[2].z;
    Vector basis3Z;
    basis3Z.x = m_ApproachBasis3[0].z;
    basis3Z.y = m_ApproachBasis3[1].z;
    basis3Z.z = m_ApproachBasis3[2].z;
    Vector sum;
    sum.x = basis3Z.x + basis2Z.x;                                               // FUN_062887d0
    sum.y = basis3Z.y + basis2Z.y;
    sum.z = basis3Z.z + basis2Z.z;

    scratch.x = sum.x + launchZ.x;
    scratch.y = sum.y + launchZ.y;
    scratch.z = sum.z + launchZ.z;
    Vector dir3;
    VecNormalize3(&scratch, &dir3);

    double const dot3 = ClampedDot3(dir1, dir3);

    double const straightDot1 = 0.999;   // DAT_0639fd40
    double const straightDot2 = 0.99;    // DAT_0639dfe8
    double const straightDot3 = 0.9999;  // DAT_0639fd38
    if (dot1 > straightDot1 && dot2 > straightDot2 && dot3 > straightDot3)
        m_StraightLaunch = 1;
    else
        m_StraightLaunch = 0;

    // switch (Type - 1); anything above 7 (unsigned) just returns.
    switch ((int)type)
    {
    case TERM_BERTH:
        m_HalfThrottleOnExit = 1;
        [[fallthrough]];
    case TERM_RING:
    case TERM_JUMP:
    case TERM_AIRLOCK:
        // m_ApproachBasis3 gets the inlined rotation with the double DAT_0639e2d0; the other
        // two go through FUN_062ce320 with the float immediate 0x40490fdb.
        RotateBasisRowsXZ(m_ApproachBasis3, 3.1415927410125732);                  // DAT_0639e2d0
        RotateBasisRowsXZ(m_ApproachBasis2, (double)3.14159274f);
        RotateBasisRowsXZ(m_LaunchBasis, (double)3.14159274f);
        return true;
    case TERM_PAD:
    case TERM_MOOR_SMALL:
    case TERM_MOOR_MEDIUM:
    case TERM_MOOR_LARGE:
        m_StraightLaunch = 0;
        m_FlipHeadingOnExit = 1;
        return true;
    default:
        return true;
    }
}

// MoveIdea::SetRange3c through the ICF fold 062a66b0 (Ghidra: CAsteroidCube::set_size /
// DeviceTRC::bind_to_dc). The value is an approach range in metres (25 / 5 / 15), not a
// speed, despite the method name.
void CLaunchBehavior::SetApproachSpeedParam(float value)
{
    m_Move.SetRange3c(value);
}

// FUN_062d5980, MoveIdea::SetMode.
void CLaunchBehavior::ReleaseApproachStep(int flag)
{
    m_Move.SetMode(flag);
}

// FUN_062d5840, MoveIdea::SetPosition.
void CLaunchBehavior::SetApproachOffset(Vector const* offsetVector)
{
    m_Move.SetPosition(*offsetVector);
}

// FUN_062d75c0: FaceIdea+0xa0 = 4 and nine dwords copied from the caller's basis into
// FaceIdea+0x34 (the data flows into the idea, not out of it).
void CLaunchBehavior::PushApproachBasisToSubObjectB(void const* srcVectorBlock)
{
    m_Face.m_TargetKind = FACE_TARGET_BASIS;
    std::memcpy(&m_Face.m_ZeroBlock34, srcVectorBlock, sizeof(m_Face.m_ZeroBlock34));
}

// FUN_062d5a20, MoveIdea::SetThrottleScale (also called from DockBehavior::AdvancePreamble).
// The value is the throttle scale handed to get_projected_throttle, not a radius.
void CLaunchBehavior::SetApproachThrottleScale(float scale)
{
    m_Move.SetThrottleScale(scale);
}

// FUN_062d88b0: MoveIdea+0x44 (m_StopStyle).
void CLaunchBehavior::SetApproachMode(int mode)
{
    m_Move.m_StopStyle = mode;
}

// BaseIdea slot 1 (Update) / slot 4 (Commit).
int CLaunchBehavior::TickSubObject(CBaseIdea* subObject, float deltaTime) { return subObject->Update(deltaTime); }
void CLaunchBehavior::ReleaseSubObject(CBaseIdea* subObject) { subObject->Commit(); }

// FUN_062e6d40's cache refresh, inlined in case 5 (062cdd89) and reached only when the
// latch (+0x157a) is clear. The latch is set BEFORE the call.
void CLaunchBehavior::EnsureNestedNavPositionCached()
{
    SystemManager* const sys = m_SysMgr;
    sys->m_SelfTarget.m_PosValid = 1;
    sys->m_SelfTarget.m_Iface->GetPhysicalRadius(sys->m_SelfTarget.m_CachedRadius,
                                                         sys->m_SelfTarget.m_CachedPos);
}

// FUN_062d93c0: FaceIdea+0x8c (m_FacingTolerance).
void CLaunchBehavior::SetHardpointCone(float angle)
{
    m_Face.m_FacingTolerance = angle;
}

// FUN_062e89a0, ThrustManager::SetThrottle.
void CLaunchBehavior::AdjustNavHelperThrottle(float value)
{
    m_SysMgr->m_Thrust.SetThrottle(value, THROTTLE_MODE_ENGINE);
}
