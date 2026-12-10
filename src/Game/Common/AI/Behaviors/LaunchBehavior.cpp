// The Launch behavior: the fly-out an NPC ship performs when it launches from an object, with
// its shields down and a time limit.
//
// The class is declared in LaunchBehavior.h. The behavior has no name, so no directive
// can ask for it; StartLaunchSequence sets it up and Update steps through m_LaunchState.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class LaunchBehavior.

#include "LaunchBehavior.h"

#include <cmath>
#include <cstring>

#include "Common/SystemManager.h"
#include "Common/IObjInspectImpl.h"

// Acquire3DMathEngine(), the cached DACOM_Acquire("3DMathEngine").
#include "Common/Csys.h"
#include "X86Math/X86Math.h"
#include "Math/X87Trig.h"
#include "Common/INIReader.h"    // VecNormalize3
#include "Common/AISteer.h"
#include "Common/IObjDB.h"
#include "Common/Universe.h"
#include "AI/AISteerInternal.h"  // the free AI geometry functions

// Helpers local to this file.
namespace
{
    // Rotates the (x, z) pair of each row of a 3x3 basis by angle, in place, using the original
    // x for z'. Products and sums stay unrounded; each result is stored as float.
    // LAUNCH_STATE_FLY_OUT and StartLaunchSequence() inline the same loop with the float pi
    // widened to double, so they share this body.
    // Retail: 0x062ce320
    void RotateBasisRowsXZ(Vector* rows, double angle)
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
} // namespace

// Retail: 0x062cd640
CLaunchBehavior::CLaunchBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_Move()
    , m_Face()
    , m_LaunchState(LAUNCH_STATE_NONE)
    , m_TargetWatcher()
    , m_SystemID(0)
    , m_TargetType(0)
    , m_DockPortIndex(0)
    , m_StraightLaunch(0)
    , m_LaunchDwellDuration(3.5f)
    , m_LaunchDwellElapsed(0.0f)
    , m_TotalLaunchElapsed(0.0f)
    , m_LaunchTimeout(0.0f)
    , m_LaunchOffset{}
    , m_DockPoint2{}
    , m_LaunchBasis{}
    , m_DockPoint1{}
    , m_DockPoint1Basis{}
    , m_DockMount{}
    , m_DockMountBasis{}
    , m_LaunchThrottleScale(15.0f)
    , m_HalfThrottleOnExit(0)
    , m_FlipHeadingOnExit(0)
{
}

// Clears m_TargetWatcher, then Face's watcher, then Move's; ~CBehavior chains after.
// Retail: 0x062cd700
CLaunchBehavior::~CLaunchBehavior()
{
    m_TargetWatcher.Set(nullptr);
    m_Face.ClearWatcher();
    m_Move.ClearWatcher();
}

// Retail: 0x062cd790
bool CLaunchBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    if (!BindContext(owner, manager, sys))
        return false;

    // Both ideas get the raw incoming manager as the manager argument.
    m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);

    ReleaseApproachStep(MOVE_MODE_ENGINE);

    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);

    // A player-flown ship gets a 15-second launch timeout, an NPC 60.
    m_LaunchTimeout = IsSelfPlayer() ? 15.0f : 60.0f;

    return true;
}

// Retail: 0x062cd830
void CLaunchBehavior::Engage()
{
    CBehavior::OnEngage();

    // The current system's id through the manager's object database.
    m_SystemID = FetchSystemID();

    // GetObjectTypeOrZero null-checks its argument itself.
    m_TargetType = GetObjectTypeOrZero(WatchedObject(m_TargetWatcher));

    m_SysMgr->GunGroups.SetShieldActive(0);

    m_LaunchState = LAUNCH_STATE_DWELL;
    m_StraightLaunch = 0;
    m_LaunchDwellElapsed = 0.0f;
    m_TotalLaunchElapsed = 0.0f;

    SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
}

// Move commits before Face here.
// Retail: 0x062cd8b0
void CLaunchBehavior::Disengage()
{
    ReleaseSubObject(&m_Move);
    ReleaseSubObject(&m_Face);

    CBehavior::OnDisengage();

    m_SysMgr->GunGroups.SetShieldActive(1);

    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);

    m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);

    m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_LAUNCH, pub::AI::DIRECTIVE_RESULT_COMPLETED);
}

// Retail: 0x062cd910
int CLaunchBehavior::SetModeFromFlags()
{
    BehaviorReadiness mode = (m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) ? BEHAVIOR_READINESS_SELECT : BEHAVIOR_READINESS_NOT_READY;
    if (m_UpdateResult == BEHAVIOR_UPDATE_FINISHED || m_UpdateResult == BEHAVIOR_UPDATE_ABORTED)
        mode = BEHAVIOR_READINESS_NOT_READY;
    if (m_Disabled != 0)
    {
        m_Readiness = BEHAVIOR_READINESS_DISABLED;
        return BEHAVIOR_READINESS_DISABLED;
    }
    m_Readiness = mode;
    return mode;
}

// Retail: 0x062cdf30
bool CLaunchBehavior::ApplyDirective(pub::AI::CDirectiveLaunchOp const* op)
{
    // Looks up the op's LaunchObjectID; the watcher is re-pointed only when the object differs.
    IObjRW* const found = FindLaunchObject(m_SysMgr, op);
    CWatchable const* const foundWatchable = found;

    if (foundWatchable != m_TargetWatcher.Target())
        m_TargetWatcher.Set(foundWatchable);

    m_DockPortIndex = op->DockPortIndex;

    if (WatchedObject(m_TargetWatcher) != nullptr)
    {
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return true;
    }

    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return false;
}

// Steps through m_LaunchState (see LaunchState); the LAUNCH_STATE_EXIT_BAY approach is
// skipped when m_StraightLaunch is set. An unknown state returns BEHAVIOR_UPDATE_BUSY with the
// state unchanged.
// Retail: 0x062cd950
int CLaunchBehavior::Update()
{
    if (m_OwnerContext == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }
    CWatchable const* watched168 = m_TargetWatcher.Target();
    if (watched168 == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    // A system change since Engage() finishes the behavior.
    if (m_SystemID != FetchSystemID())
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

    switch (m_LaunchState)
    {
    case LAUNCH_STATE_DWELL:
    {
        // Strictly greater advances.
        if (m_LaunchDwellElapsed > m_LaunchDwellDuration)
            m_LaunchState = LAUNCH_STATE_PLAN_APPROACH;
        m_LaunchDwellElapsed += m_DeltaTime;
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        return BEHAVIOR_UPDATE_BUSY;
    }
    case LAUNCH_STATE_PLAN_APPROACH:
    {
        ComputeLaunchApproachTransform();
        // Reached whether or not the helper finds the "hpmount" hardpoint; falls straight
        // into LAUNCH_STATE_AWAIT_PORT.
        m_LaunchState = LAUNCH_STATE_AWAIT_PORT;
        [[fallthrough]];
    }
    case LAUNCH_STATE_AWAIT_PORT:
    {
        if (m_DockPortIndex >= 0)
        {
            StartLaunchSequence();
            m_LaunchState = LAUNCH_STATE_EXIT_BAY;
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }
        if (m_DockPortIndex == -1)
        {
            m_LaunchState = LAUNCH_STATE_PLAN_APPROACH;
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }
        if (m_DockPortIndex == -2)
        {
            Disengage();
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
            m_LaunchState = LAUNCH_STATE_FLY_OUT;
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }

        PushApproachBasisToSubObjectB(&m_DockPoint1Basis[0]);
        TickSubObject(&m_Face, m_DeltaTime);
        SetApproachOffset(&m_DockPoint1);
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
        m_LaunchState = LAUNCH_STATE_FLY_OUT;
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        return BEHAVIOR_UPDATE_BUSY;
    }
    case LAUNCH_STATE_FLY_OUT:
    {
        PushApproachBasisToSubObjectB(&m_LaunchBasis[0]);
        TickSubObject(&m_Face, m_DeltaTime);
        SetApproachOffset(&m_DockPoint2);
        SetApproachMode(MOVE_STOP_FLY_THROUGH);
        int tickResult = TickSubObject(&m_Move, m_DeltaTime);

        // delta1 is stored to float.
        float const delta1X = m_DockPoint2.x - m_DockPoint1.x;
        float const delta1Y = m_DockPoint2.y - m_DockPoint1.y;
        float const delta1Z = m_DockPoint2.z - m_DockPoint1.z;

        // The self-target position cache refresh.
        SystemManager* const sys = m_SysMgr;
        sys->SelfTarget.RefreshPos();

        // delta2 is computed unconditionally and stays unrounded; a tick result of 1 then
        // skips the dot test.
        double const delta2X = (double)sys->SelfTarget.CachedPos.x - m_DockPoint2.x;
        double const delta2Y = (double)sys->SelfTarget.CachedPos.y - m_DockPoint2.y;
        double const delta2Z = (double)sys->SelfTarget.CachedPos.z - m_DockPoint2.z;
        if (tickResult != 1)
        {
            // Continue only on a strictly positive dot.
            double const dot = (delta1Z * delta2Z + delta1Y * delta2Y) + delta1X * delta2X;
            if (!(dot > 0.0))
            {
                m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
                return BEHAVIOR_UPDATE_BUSY;
            }
        }

        ReleaseSubObject(&m_Move);
        m_SysMgr->GunGroups.SetShieldActive(1);

        if (m_HalfThrottleOnExit != 0)
            AdjustNavHelperThrottle(0.5f);

        if (m_FlipHeadingOnExit != 0)
        {
            // The float pi widened to double: it overshoots true pi, so sin() is
            // -8.742278e-08, not 0.
            RotateBasisRowsXZ(m_LaunchBasis, 3.1415927410125732);

            m_LaunchState = LAUNCH_STATE_TURN_AROUND;
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }

        m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }
    case LAUNCH_STATE_TURN_AROUND:
    {
        // pi/8.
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
// The current system's id through m_ObjectDB's zone database, no null tests.
unsigned CLaunchBehavior::FetchSystemID() const
{
    Universe::ISystem const* const system = m_ObjectDB->GetZoneDB();
    return system->GetID();
}

// SystemManagerTimerTable::FindVerifiedObject on the op's LaunchObjectID.
IObjRW* CLaunchBehavior::FindLaunchObject(SystemManager* sysMgr, pub::AI::CDirectiveLaunchOp const* op)
{
    return sysMgr->Timers.FindVerifiedObject(&op->LaunchObjectID);
}

// SetContext()'s m_LaunchTimeout selector: IsPlayer() on the self target, no null test.
// CFaceBehavior::Update has the same chain.
bool CLaunchBehavior::IsSelfPlayer()
{
    SystemManager const* const sys = m_SysMgr;
    return sys->SelfTarget.Iface->IsPlayer();
}

// ----------------------------------------------------------------------------
// The work of LAUNCH_STATE_PLAN_APPROACH. A failed GetHardpoint("hpmount") on m_OwnerContext
// skips the tail; on success the tail computes m_LaunchOffset and stores it as m_Move's
// offset.
void CLaunchBehavior::ComputeLaunchApproachTransform()
{
    // Unguarded: Update()'s entry gate already proved both halves non-null.
    IObjRW* const owner = WatchedObject(m_TargetWatcher);

    // Left uninitialised, as in the original; GetDockHardpoints fills them.
    Transform xformA;
    Transform xformB;
    Transform xformC;
    owner->GetDockHardpoints(m_DockPortIndex, nullptr,
                                             &xformA, &xformB, &xformC, nullptr);

    m_DockMount = xformA.translation;
    std::memcpy(m_DockMountBasis, &xformA.rotation, sizeof(m_DockMountBasis));
    m_DockPoint1 = xformB.translation;
    std::memcpy(m_DockPoint1Basis, &xformB.rotation, sizeof(m_DockPoint1Basis));
    m_DockPoint2 = xformC.translation;
    std::memcpy(m_LaunchBasis, &xformC.rotation, sizeof(m_LaunchBasis));

    Vector hardpointPos;
    Matrix hardpointOrient;
    if (m_OwnerContext->GetHardpoint("hpmount", &hardpointPos,
                                                       &hardpointOrient) != 0)
        return;  // non-zero skips the tail

    SystemManager* const sys = m_SysMgr;

    // The same self-target cache refresh LAUNCH_STATE_FLY_OUT uses.
    sys->SelfTarget.RefreshPos();

    m_LaunchOffset.x = hardpointPos.x - sys->SelfTarget.CachedPos.x;
    m_LaunchOffset.y = hardpointPos.y - sys->SelfTarget.CachedPos.y;
    m_LaunchOffset.z = hardpointPos.z - sys->SelfTarget.CachedPos.z;

    Transform const& ownerXform = sys->SelfTarget.Iface->GetTransform();

    CI3DMathEngine* const math = Acquire3DMathEngine();

    // The world-space hardpoint offset rotated into the owner's local frame.
    Vector rotated = {0.0f, 0.0f, 0.0f};
    math->TransposeTransform(rotated, ownerXform.rotation, m_LaunchOffset);
    m_LaunchOffset = rotated;

    m_Move.SetOffset(m_LaunchOffset);
}

// Called only from LAUNCH_STATE_AWAIT_PORT, which ignores the result. Re-reads the
// terminal's dock hardpoints (same mapping as ComputeLaunchApproachTransform), decides
// whether the approach is already straight enough to skip the alignment stage, then
// special-cases the terminal type.
//   dir1 = normalize(B - A), dir2 = normalize(C - B)
//   dot1 = dir1 . dir2, dot2 = m_DockPoint1Basis.z . dir1 (both stored to float)
//   dir3 = normalize(m_DockMountBasis.z + m_DockPoint1Basis.z + m_LaunchBasis.z)
//   dot3 = dir1 . dir3 (left unrounded)
// m_StraightLaunch needs all three strictly above 0.999 / 0.99 / 0.9999 (as doubles);
// unordered clears it.
// Retail: 0x062cdfa0
bool CLaunchBehavior::StartLaunchSequence()
{
    CWatchable const* const watched = m_TargetWatcher.Target();
    if (watched == nullptr)
        return false;
    IObjRW const* const owner = ObjRwFromWatchable(watched);

    // All four out-buffers are left uninitialised, as in the original; GetDockHardpoints
    // fills them.
    TerminalType type;
    Transform xformA;
    Transform xformB;
    Transform xformC;
    owner->GetDockHardpoints(m_DockPortIndex, &type,
                                             &xformA, &xformB, &xformC, nullptr);
    m_DockMount = xformA.translation;
    std::memcpy(m_DockMountBasis, &xformA.rotation, sizeof(m_DockMountBasis));
    m_DockPoint1 = xformB.translation;
    std::memcpy(m_DockPoint1Basis, &xformB.rotation, sizeof(m_DockPoint1Basis));
    m_DockPoint2 = xformC.translation;
    std::memcpy(m_LaunchBasis, &xformC.rotation, sizeof(m_LaunchBasis));

    Vector scratch;
    scratch.x = m_DockPoint1.x - m_DockMount.x;
    scratch.y = m_DockPoint1.y - m_DockMount.y;
    scratch.z = m_DockPoint1.z - m_DockMount.z;
    Vector dir1;
    VecNormalize3(&scratch, &dir1);

    scratch.x = m_DockPoint2.x - m_DockPoint1.x;
    scratch.y = m_DockPoint2.y - m_DockPoint1.y;
    scratch.z = m_DockPoint2.z - m_DockPoint1.z;
    Vector dir2;
    VecNormalize3(&scratch, &dir2);

    float const dot1 = ClampedDot3(dir1, dir2);

    Vector basis2Z;
    basis2Z.x = m_DockPoint1Basis[0].z;
    basis2Z.y = m_DockPoint1Basis[1].z;
    basis2Z.z = m_DockPoint1Basis[2].z;
    float const dot2 = ClampedDot3(basis2Z, dir1);

    Vector launchZ;
    launchZ.x = m_LaunchBasis[0].z;
    launchZ.y = m_LaunchBasis[1].z;
    launchZ.z = m_LaunchBasis[2].z;
    Vector basis3Z;
    basis3Z.x = m_DockMountBasis[0].z;
    basis3Z.y = m_DockMountBasis[1].z;
    basis3Z.z = m_DockMountBasis[2].z;
    Vector sum;
    sum.x = basis3Z.x + basis2Z.x;
    sum.y = basis3Z.y + basis2Z.y;
    sum.z = basis3Z.z + basis2Z.z;

    scratch.x = sum.x + launchZ.x;
    scratch.y = sum.y + launchZ.y;
    scratch.z = sum.z + launchZ.z;
    Vector dir3;
    VecNormalize3(&scratch, &dir3);

    double const dot3 = ClampedDot3(dir1, dir3);

    double const straightDot1 = 0.999;
    double const straightDot2 = 0.99;
    double const straightDot3 = 0.9999;
    if (dot1 > straightDot1 && dot2 > straightDot2 && dot3 > straightDot3)
        m_StraightLaunch = 1;
    else
        m_StraightLaunch = 0;

    // Any other terminal type just returns.
    switch ((int)type)
    {
    case TERM_BERTH:
        m_HalfThrottleOnExit = 1;
        [[fallthrough]];
    case TERM_RING:
    case TERM_JUMP:
    case TERM_AIRLOCK:
        // The original rotates m_DockMountBasis by the pi constant stored as a double and the
        // other two by the float pi; both are the float pi widened, the same angle.
        RotateBasisRowsXZ(m_DockMountBasis, 3.1415927410125732);
        RotateBasisRowsXZ(m_DockPoint1Basis, (double)3.14159274f);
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

// CMoveIdea::SetArrivalRange. The value is an approach range in metres (25 / 5 / 15), not a
// speed, despite the method name.
void CLaunchBehavior::SetApproachSpeedParam(float value)
{
    m_Move.SetArrivalRange(value);
}

// CMoveIdea::SetMode.
void CLaunchBehavior::ReleaseApproachStep(int flag)
{
    m_Move.SetMode(flag);
}

// CMoveIdea::SetPosition.
void CLaunchBehavior::SetApproachOffset(Vector const* offsetVector)
{
    m_Move.SetPosition(*offsetVector);
}

// CFaceIdea::CopyBasisFrom: copies the caller's 3x3 basis into the idea.
void CLaunchBehavior::PushApproachBasisToSubObjectB(void const* srcVectorBlock)
{
    m_Face.CopyBasisFrom(srcVectorBlock);
}

// CMoveIdea::SetThrottleScale (also called from CDockBehavior::AdvancePreamble).
// The value is the throttle scale handed to GetProjectedThrottle.
void CLaunchBehavior::SetApproachThrottleScale(float scale)
{
    m_Move.SetThrottleScale(scale);
}

// CMoveIdea::SetStopStyle.
void CLaunchBehavior::SetApproachMode(int mode)
{
    m_Move.SetStopStyle(mode);
}

// CBaseIdea::Update / CBaseIdea::Commit on either idea.
int CLaunchBehavior::TickSubObject(CBaseIdea* subObject, float deltaTime) { return subObject->Update(deltaTime); }
void CLaunchBehavior::ReleaseSubObject(CBaseIdea* subObject) { subObject->Commit(); }

// CFaceIdea::SetFacingTolerance.
void CLaunchBehavior::SetHardpointCone(float angle)
{
    m_Face.SetFacingTolerance(angle);
}

// Sets the engine throttle through m_SysMgr->Thrust.
void CLaunchBehavior::AdjustNavHelperThrottle(float value)
{
    m_SysMgr->Thrust.SetThrottle(value, THROTTLE_MODE_ENGINE);
}
