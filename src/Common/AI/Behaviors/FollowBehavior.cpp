// The Follow behavior: the ship follows a leader at a set distance, engaging or releasing
// intercept steering as the leader goes in and out of range.
//
// The class is declared in FollowBehavior.h; it adds the follow distance and ranges to
// BaseFollowerBehavior and supplies UpdateFollowerSteering and OnApplyDirective.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FollowBehavior.

#include "FollowBehavior.h"
#include "Common/IObjInspectImpl.h" // IObjInspect / IObjAffect / ObjRwFromWatchable
#include "Common/AISteer.h" // GetIfacePositionOrZero, IsWithinInterceptRangeOfIface,
                             // GetInterceptClearanceOfIface, GetIfaceVectorMagnitude,
                             // GetObjectTypeOrZero, SetFollowLeader
#include "Common/SystemManager.h" // SystemManager::m_FormationLeaders (m_SysMgr+0x1364)
#include "Common/Csys.h"  // Matrix, Transform, MatrixSetIdentity, Acquire3DMathEngine
#include "X86Math/X86Math.h"      // CI3DMathEngine::TransformMatrix (vtable +0x2c), Vector, Matrix

#include <cmath>
#include "AI/AISteerInternal.h"  // the free AI geometry functions

// FUN_062ccaf0.
CFollowBehavior::CFollowBehavior(int inTypeID)
    : CBaseFollowerBehavior(inTypeID)
    , m_FollowDistance(150.0f)
    , m_LeaderInRange(1)
    , m_Distance2a8(0.0f)              // not written by retail; the port zeroes it
    , m_Field2ac(150.0f)
    , m_LeadClearanceScale(2.0f)
    , m_EngageRange(400.0f)
    , m_FollowRangeBias(100.0f)
{
    m_InTradeLane = 0;
    m_LeftTradeLane = 0;
    m_Offset290.x = 0.0f;
    m_Offset290.y = 0.0f;
    m_Offset290.z = 0.0f;
    m_LeaderLeftSystem = 0;
}

// Slot 3, FUN_062ccc80.
void CFollowBehavior::OnEngage()
{
    CBaseFollowerBehavior::OnEngage();
    IObjRW* const lead = WatchedObject(m_LeadWatcher);
    if (lead == nullptr)
        return;
    (void)ObjAffectOf(lead)->AddFollowFollower(m_OwnerContext);
    // Retail re-reads the watcher here (FUN_062ec970).
    m_SysMgr->m_FormationLeaders.SetFollowLeader(
        WatchedObject(m_LeadWatcher));
}

// Slot 4, FUN_062ccce0.
void CFollowBehavior::OnDisengage()
{
    CBaseFollowerBehavior::OnDisengage();
    IObjRW* const lead = WatchedObject(m_LeadWatcher);
    if (lead == nullptr)
        return;
    (void)ObjAffectOf(lead)->RemoveFollowFollower(m_OwnerContext);
    m_SysMgr->m_FormationLeaders.SetFollowLeader(nullptr);
}

// Slot 5, FUN_062ccb70 (argument unread).
int CFollowBehavior::OnEvaluateReadiness(float value)
{
    (void)value;
    IObjRW* const lead = WatchedObject(m_LeadWatcher);
    if ((m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) == 0 || lead == nullptr)
    {
        m_Readiness = (m_Disabled != 0) ? 3 : 2;
        return m_Readiness;
    }
    if (IsWithinInterceptRangeOfIface(&m_SysMgr->m_SelfTarget, lead, m_EngageRange))
        m_Readiness = (m_Disabled != 0) ? 3 : 1;
    else
        m_Readiness = (m_Disabled != 0) ? 3 : 0;
    return m_Readiness;
}

// Slot 6, LAB_062ccc10 (argument unread).
EvaluateResult CFollowBehavior::Evaluate(unsigned int context)
{
    (void)context;
    IObjRW* target = nullptr;
    (void)m_OwnerContext->GetTarget(target);
    if (target == nullptr)
        return EVAL_SKIP;
    bool inLane = false;
    (void)m_OwnerContext->IsUsingTradelane(&inLane);
    if (inLane)
        return EVAL_SKIP;
    // FUN_062e6200: any ship-class bit.
    if ((GetObjectTypeOrZero(target) & OBJ_SHIP_MASK) != 0)
        return EVAL_BLOCKED;
    return EVAL_SKIP;
}

// Slot 10, FUN_062cd3d0.
bool CFollowBehavior::OnApplyDirective(void* param)
{
    if (param != nullptr)
    {
        pub::AI::CDirectiveFollowOp const* const op = static_cast<pub::AI::CDirectiveFollowOp const*>(param);

        // FUN_062e74a0: the object whose id the op's TargetId holds, through the IObjDB at
        // SystemManager::Timers+0x00, only if that object reports the same id.
        IObjRW* const candidate = m_SysMgr->m_Timers.FindVerifiedObject(&op->m_TargetID);
        m_LeadWatcher.Set(candidate);

        if (WatchedObject(m_LeadWatcher) != nullptr)
        {
            m_Offset290.x = op->m_FollowOffsetX;
            m_Offset290.y = op->m_FollowOffsetY;
            m_Offset290.z = op->m_FollowOffsetZ;
            // x87: summed and square-rooted in double, rounded to float once.
            m_Distance2a8 = (float)std::sqrt(
                ((double)m_Offset290.x * m_Offset290.x
                 + (double)m_Offset290.y * m_Offset290.y)
                + (double)m_Offset290.z * m_Offset290.z);
            m_FollowDistance = op->m_FollowDistance;

            (void)ObjAffectOf(m_OwnerContext)->SetFollowOffset(m_Offset290); // no null test

            m_SysMgr->m_FormationLeaders.SetFollowLeader(
                WatchedObject(m_LeadWatcher));

            m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
            return true;
        }

        m_EngageRange = op->m_EngageRange;
    }

    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return false;
}

// ============================================================================
// The two virtuals BaseFollowerBehavior adds to Behavior's 27 (vtable offsets 0x6c and 0x70).
// ============================================================================

namespace
{

// The `m_LeadWatcher.target() - 8` downcast. Retail does not special-case the 0x8 "watching
// nothing" sentinel, because 8 - 8 is 0 anyway.
IObjRW* LeaderObjectOf(BaseWatcher const& watcher)
{
    return WatchedObject(watcher);
}

// Lazy per-frame bounds refill, inlined twice into UpdateFollowerSteering (062cd236,
// 062cd2cc): the valid flag is set BEFORE get_physical_radius runs. No null tests in retail.
void RefreshNavPhysicalBounds(SystemManager* nav)
{
    if (nav->m_SelfTarget.m_PosValid != 0)
        return;
    nav->m_SelfTarget.m_PosValid = 1;
    (void)nav->m_SelfTarget.m_Iface->GetPhysicalRadius(nav->m_SelfTarget.m_CachedRadius,
                                                                nav->m_SelfTarget.m_CachedPos);
}

} // namespace

// Inlined twice in retail (062ccf83, 062cd0a3: UpdateFollowerSteering's watch and point
// blocks). Toggles m_LeaderInRange when the leader crosses the follow range and reports the
// transition to the manager (FUN_062d29c0). Retail re-reads m_LeadWatcher for every use.
void CFollowBehavior::UpdateInterceptEngageState()
{
    // The range sum is rounded to float once.
    bool const inRange = IsWithinInterceptRangeOfIface(
        &m_SysMgr->m_SelfTarget, LeaderObjectOf(m_LeadWatcher),
        m_FollowRangeBias + m_FollowDistance);

    if (inRange)
    {
        if (m_LeaderInRange != 0)
            return;
        m_LeaderInRange = 1;
        IObjRW* const leader = LeaderObjectOf(m_LeadWatcher);
        unsigned const ownID = m_SysMgr->m_SelfTarget.m_Iface->GetID();
        // Retail pushes the range and status before the leader's get_id() runs.
        float const range = m_FollowRangeBias + m_FollowDistance;
        unsigned const leaderID = leader->GetID();
        (void)m_BehaviorMgr->NotifyFollowEvent(ownID, leaderID,
                                                pub::AI::CContentCallback::FOLLOW_ENTER_RANGE, range);
        return;
    }

    if (m_LeaderInRange == 0)
        return;
    m_LeaderInRange = 0;
    IObjRW* const leader = LeaderObjectOf(m_LeadWatcher);
    unsigned const ownID = m_SysMgr->m_SelfTarget.m_Iface->GetID();
    unsigned const leaderID = leader->GetID();
    // Disengage passes the raw m_FollowDistance, not the biased range.
    (void)m_BehaviorMgr->NotifyFollowEvent(ownID, leaderID,
                                            pub::AI::CContentCallback::FOLLOW_LEAVE_RANGE,
                                            m_FollowDistance);
}

// Own vtable slot 27 (offset 0x6c), LAB_062ccd30.
void CFollowBehavior::UpdateFollowerSteering()
{
    if (LeaderObjectOf(m_LeadWatcher) == nullptr)
        return;

    // Nothing reads the result; retail issues the call anyway.
    bool cruiseActive = false;
    (void)m_OwnerContext->IsCruiseActive(cruiseActive);

    // Only the 3x3 of the leader's transform is copied (nine dwords).
    Matrix leaderBasis = Behavior_GetTransform(LeaderObjectOf(m_LeadWatcher))->rotation;
    float speed = m_FollowDistance;

    Vector leaderPos;
    GetIfacePositionOrZero(&leaderPos, LeaderObjectOf(m_LeadWatcher));

    Transform probe;
    TransformSetIdentity(probe);

    // Per component (DAT_06399408 = 0.0f): the offset counts as present unless every square
    // compares <= 0, so unordered counts as present. The squares stay double on the x87 stack;
    // a float square of a tiny component would underflow to 0.
    double const offX = m_Offset290.x;
    double const offY = m_Offset290.y;
    double const offZ = m_Offset290.z;
    bool const hasOffset = !(offX * offX <= 0.0) || !(offY * offY <= 0.0) || !(offZ * offZ <= 0.0);

    Vector targetPoint;
    bool watchBlock = false;

    // Only with a zero offset does the leader get to generate one.
    bool const generated =
        !hasOffset &&
        LeaderObjectOf(m_LeadWatcher)
            ->GenerateFollowOffset(m_OwnerContext, probe);

    if (generated)
    {
        targetPoint = probe.translation;
        leaderBasis = probe.rotation;
        speed = 50.0f;
        watchBlock = false;
    }
    else
    {
        // Retail has two identical copies (062cce8e zero offset, 062ccefd offset present)
        // that differ only in the block flag.
        Vector rotated;
        Acquire3DMathEngine()->TransformMatrix(rotated, leaderBasis, m_Offset290);
        targetPoint.x = rotated.x + leaderPos.x;
        targetPoint.y = rotated.y + leaderPos.y;
        targetPoint.z = rotated.z + leaderPos.z;
        watchBlock = !hasOffset;
    }

    // Cleared only by the weight clamp below.
    bool updateMatchThrottle = true;

    // Retail inlines the engage toggle at the head of both blocks.
    UpdateInterceptEngageState();

    if (watchBlock)
    {
        m_MatchThrottle.SetWatchAndDistance(LeaderObjectOf(m_LeadWatcher), speed);
        m_Face.SetWatchObject(LeaderObjectOf(m_LeadWatcher));
    }
    else
    {
        m_MatchThrottle.SetWatchAndPosition(LeaderObjectOf(m_LeadWatcher), targetPoint);

        // The bound (DAT_0639fb58 = 100.0f) stays unrounded on the x87 stack.
        double const clearance = GetInterceptClearanceOfIface(
            &m_SysMgr->m_SelfTarget, LeaderObjectOf(m_LeadWatcher));
        if (!(clearance < (double)m_Distance2a8 + 100.0))
        {
            m_Face.SetPosition(targetPoint);
        }
        else
        {
            // The unrounded magnitude is compared with 1.0f (DAT_0639a1d0).
            double const leaderSpeed = GetIfaceVectorMagnitude(LeaderObjectOf(m_LeadWatcher));
            float weight = (float)leaderSpeed;
            if (leaderSpeed < 1.0)
            {
                weight = 1.0f;
                updateMatchThrottle = false;
                m_MatchThrottle.SetKeepThrottleOnCommit(0);
                m_MatchThrottle.Commit();
                m_MatchThrottle.SetKeepThrottleOnCommit(m_KeepThrottleOnCommit);
            }

            // Column 2 of LeaderBasis.
            Vector const forward{ leaderBasis.e[0][2], leaderBasis.e[1][2], leaderBasis.e[2][2] };

            RefreshNavPhysicalBounds(m_SysMgr);

            Vector const delta{ m_SysMgr->m_SelfTarget.m_CachedPos.x - targetPoint.x,
                                m_SysMgr->m_SelfTarget.m_CachedPos.y - targetPoint.y,
                                m_SysMgr->m_SelfTarget.m_CachedPos.z - targetPoint.z };
            Vector projected;
            Vector const* const projectedOut = VecCosineProject3(&projected, &delta, &forward);

            // Length in double, rounded to float once.
            double const PX = projectedOut->x;
            double const PY = projectedOut->y;
            double const PZ = projectedOut->z;
            speed = (float)std::sqrt((PX * PX + PY * PY) + PZ * PZ);
            if (speed < 0.0f)
                speed = 0.0f;

            RefreshNavPhysicalBounds(m_SysMgr);

            // Scalar stays unrounded. The x and y products are stored to float before
            // TargetPoint is added; the z product stays on the x87 stack and is added unrounded.
            double const scalar =
                ((double)weight * m_LeadClearanceScale + m_SysMgr->m_SelfTarget.m_CachedRadius) + speed;
            float const productX = (float)(-(double)forward.x * scalar);
            float const productY = (float)(-(double)forward.y * scalar);
            double const productZ = -(double)forward.z * scalar;
            Vector const aim{ productX + targetPoint.x,
                              productY + targetPoint.y,
                              (float)(productZ + targetPoint.z) };
            m_Face.SetPosition(aim);
        }
    }

    if (updateMatchThrottle)
        (void)m_MatchThrottle.Update(m_DeltaTime);

    // Retail computes the clearance again and discards it.
    (void)GetInterceptClearanceOfIface(&m_SysMgr->m_SelfTarget,
                                       LeaderObjectOf(m_LeadWatcher));
    (void)m_Face.Update(m_DeltaTime);
}

// Own vtable slot 28 (offset 0x70), LAB_062cd4c0.
Vector CFollowBehavior::GetRotatedOffset()
{
    Vector out;

    Transform const* const leaderXform = Behavior_GetTransform(LeaderObjectOf(m_LeadWatcher));

    // No null tests in retail.
    Acquire3DMathEngine()->TransformMatrix(out, leaderXform->rotation, m_Offset290);
    return out;
}
