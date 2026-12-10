// The Formation behavior (type 10): places the ship in its slot of the leader's formation.
//
// The class is declared in FormationBehavior.h. This file has the
// constructor, the slot overrides, UpdateFollowerSteering and GetRotatedOffset.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FormationBehavior.

#include "FormationBehavior.h"
#include "Common/AISteer.h"
#include "Common/SystemManager.h"
#include "Common/CmnMisc.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "X86Math/X86Math.h"
#include "Common/PathfindManager.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include "AI/AISteerInternal.h"

// Evaluate's candidate range, squared: 5000.
constexpr double FORMATION_CANDIDATE_RANGE_SQ = 25000000.0;

// The original leaves m_FaceAxis unset; here it starts at zero.
// Retail: 0x062cbfe0
CFormationBehavior::CFormationBehavior(int inTypeID)
    : CBaseFollowerBehavior(inTypeID)
    , m_StandoffDistance(200.0f)
    , m_CruiseStandoffDistance(500.0f)
    , m_DirectionSet(0)
    , m_FaceAxis{ 0.0f, 0.0f, 0.0f }
{
    m_LeftTradeLane = 0;                           // again, after the base constructor
    m_InTradeLane = 0;
}

// Retail: 0x062cc3b0
void CFormationBehavior::OnEngage()
{
    CBaseFollowerBehavior::OnEngage();
    (void)m_OwnerContext->GetFormationOffset(m_FollowOffset);
    if (m_SysMgr->SelfTarget.Iface->IsPlayer())
    {
        m_KeepThrottleOnCommit = 1;
        m_MatchThrottle.SetKeepThrottleOnCommit(true);
        m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
    }
    m_DirectionSet = 0;
}

// Retail: 0x062cc410
void CFormationBehavior::OnDisengage()
{
    CBaseFollowerBehavior::OnDisengage();
    if (!m_SysMgr->SelfTarget.Iface->IsPlayer())
        return;
    (void)m_SysMgr->FormationLeaders.RequestRelease();
    unsigned int const id = m_OwnerContext->GetID();
    (void)ObjAffectOf(m_OwnerContext)->RequestCancel(REQUEST_EVENT_FORMATION, &id, -1);
}

// The argument is unread.
// Retail: 0x062cc030
int CFormationBehavior::OnEvaluateReadiness(float value)
{
    (void)value;
    BehaviorReadiness result = (m_LeaderLeftSystem != 0) ? BEHAVIOR_READINESS_WEIGHTED : BEHAVIOR_READINESS_NOT_READY;
    FormationLeaderState* const rec = &m_SysMgr->FormationLeaders;
    if (rec->GetFollowLeader() != nullptr)
    {
        m_LeadWatcher.Set(nullptr);
    }
    else
    {
        IObjRW* const defaultObject = rec->GetFormationLeader();
        m_LeadWatcher.Set(defaultObject);
    }
    if (WatchedObject(m_LeadWatcher) != nullptr)
        result = BEHAVIOR_READINESS_WEIGHTED;
    m_Readiness = (m_Disabled != 0) ? BEHAVIOR_READINESS_DISABLED : result;
    return m_Readiness;
}

// The argument is unread.
// Retail: 0x062cc0d0
EvaluateResult CFormationBehavior::Evaluate(unsigned int context)
{
    (void)context;
    IObjInspect const* const owner = m_OwnerContext;
    IObjRW* target = nullptr;
    (void)owner->GetTarget(target);

    // The owner's ship and its group id, or (0, 0).
    CShip const* const ownShip = ObjectCast<CShip>(owner->Cobject(), CObject::CLASS_SHIP);
    unsigned int const ownGroup = (ownShip != nullptr) ? ownShip->GroupID : 0;

    if (target == nullptr)
        return EVAL_SKIP;
    bool inLane = false;
    (void)owner->IsUsingTradelane(&inLane);
    if (inLane)
        return EVAL_SKIP;

    // Multiplayer, both player ships: their group ids must match.
    if (!SinglePlayer())
    {
        CShip const* const a = ObjectCast<CShip>(owner->Cobject(), CObject::CLASS_SHIP);
        CShip const* const b = ObjectCast<CShip>(target->Cobject(), CObject::CLASS_SHIP);
        if (a != nullptr && b != nullptr && a->IsPlayer() && b->IsPlayer())
        {
            unsigned int const groupA = a->GroupID;
            unsigned int const groupB = b->GroupID;
            if (groupA == 0 || groupB == 0 || groupA != groupB)
                return EVAL_SKIP;
        }
    }

    unsigned int typeBits = 0;
    if (target->GetType(typeBits) != 0)
        return EVAL_SKIP;
    if ((typeBits & OBJ_SHIP_MASK) == 0 || (typeBits & OBJ_CAPITAL) != 0)
        return EVAL_SKIP;
    int const behaviorID = target->GetBehaviorID();
    if (behaviorID == BEHAVIOR_FOLLOW || behaviorID == BEHAVIOR_LAUNCH)
        return EVAL_SKIP;

    // The leader chain must not come back to the owner. The out-param is zeroed once,
    // before the loop, as in OnUpdate.
    {
        IObjRW* node = target;
        IObjRW* leader = nullptr;
        for (;;)
        {
            node->GetFollowLeader(leader);
            if (leader == nullptr)
                node->GetFormationLeader(leader);
            if (leader == node)
                break;
            if (leader != nullptr)
            {
                unsigned int const ownerID = owner->GetID();       // owner's id is fetched first
                if (leader->GetID() == ownerID)
                    return EVAL_SKIP;
            }
            node = leader;
            if (node == nullptr)
                break;
        }
    }

    if ((GetObjectTypeOrZero(target) & OBJ_SHIP_MASK) == 0)
        return EVAL_SKIP;

    // Against the owner's ship captured at the top.
    CShip const* const targetShip = ObjectCast<CShip>(target->Cobject(), CObject::CLASS_SHIP);
    if (ownShip != nullptr && targetShip != nullptr && targetShip->IsPlayer())
    {
        if (ownGroup == 0)
            return EVAL_SKIP;
        if (targetShip->GroupID != ownGroup)
            return EVAL_SKIP;
    }

    // Own cached position.
    SystemManager* const sys = m_SysMgr;
    sys->SelfTarget.RefreshPos();
    // Within FORMATION_CANDIDATE_RANGE_SQ, summed in double in (x, z, y) order; unordered
    // leaves.
    Vector const& targetPos = target->GetPosition();
    double const dx = (double)targetPos.x - sys->SelfTarget.CachedPos.x;
    double const dy = (double)targetPos.y - sys->SelfTarget.CachedPos.y;
    double const dz = (double)targetPos.z - sys->SelfTarget.CachedPos.z;
    double const distSq = (dx * dx + dz * dz) + dy * dy;
    if (!(distSq <= FORMATION_CANDIDATE_RANGE_SQ))
        return EVAL_SKIP;

    float attitude = 0.0f;
    (void)target->GetAttitudeTowards(attitude, owner);
    if (attitude > -0.6f)
        return EVAL_BLOCKED;
    return EVAL_SKIP;
}

// Retail: 0x062cd630
bool CFormationBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    (void)directiveOp;
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return true;
}

// Retail: 0x062cc990
void CFormationBehavior::SetDirection(Vector const& dir)
{
    // Unordered |Dir|^2 counts as not set.
    double const lenSq = ((double)dir.x * dir.x + (double)dir.y * dir.y)
                         + (double)dir.z * dir.z;
    if (!(lenSq > 0.0))
    {
        m_DirectionSet = 0;
        return;
    }
    m_DirectionSet = 1;
    m_FaceAxis.x = -dir.y;
    m_FaceAxis.z = 0.0f;
    m_FaceAxis.y = -dir.x;
    // The reciprocal stays on the x87 stack; each product is rounded once.
    double const factor = m_BehaviorMgr->GetTurnSensitivityFactor();
    if (factor > 0.0)
    {
        double const inverse = 1.0 / factor;
        m_FaceAxis.x = (float)(inverse * m_FaceAxis.x);
        m_FaceAxis.y = (float)(inverse * m_FaceAxis.y);
    }
    // Clamp to [-1, 1] in retail's compare order (NaN becomes -1).
    m_FaceAxis.x = !(m_FaceAxis.x > -1.0f) ? -1.0f : (!(m_FaceAxis.x < 1.0f) ? 1.0f : m_FaceAxis.x);
    m_FaceAxis.y = !(m_FaceAxis.y > -1.0f) ? -1.0f : (!(m_FaceAxis.y < 1.0f) ? 1.0f : m_FaceAxis.y);
    m_FaceAxis.z = -dir.z;
}

// Retail: 0x062cc470
void CFormationBehavior::UpdateFollowerSteering()
{
    // Re-point m_LeadWatcher at the directive record's formation leader.
    // CFollowBehavior::UpdateFollowerSteering has no such step. m_SysMgr is dereferenced with
    // no null test.
    {
        IObjRW* const directed = m_SysMgr->FormationLeaders.GetFormationLeader();
        m_LeadWatcher.Set(directed);
    }

    IObjRW* const leader = WatchedObject(m_LeadWatcher);
    if (leader == nullptr)
        return;

    // Only the 3x3 rotation of the leader's transform is kept.
    Matrix const leaderBasis = Behavior_GetTransform(leader)->rotation;

    Vector leaderPos;
    GetIfacePositionOrZero(&leaderPos, leader);

    // No null test.
    (void)m_OwnerContext->GetFormationOffset(m_FollowOffset);

    // The leader's own formation offset; retail re-unwraps the watcher for it.
    Vector leaderFormationOffset{ 0.0f, 0.0f, 0.0f };
    (void)WatchedObject(m_LeadWatcher)->GetFormationOffset(leaderFormationOffset);

    CI3DMathEngine* const math = Acquire3DMathEngine();

    // anchor = leaderPos - Rot(leaderBasis, leaderFormationOffset).
    Vector leaderOffsetWorld{ 0.0f, 0.0f, 0.0f };
    math->TransformMatrix(leaderOffsetWorld, leaderBasis, leaderFormationOffset);
    Vector const anchor{ leaderPos.x - leaderOffsetWorld.x,
                         leaderPos.y - leaderOffsetWorld.y,
                         leaderPos.z - leaderOffsetWorld.z };

    // slotPoint = anchor + Rot(leaderBasis, m_FollowOffset).
    Vector ownOffsetWorld{ 0.0f, 0.0f, 0.0f };
    math->TransformMatrix(ownOffsetWorld, leaderBasis, m_FollowOffset);
    Vector const slotPoint{ ownOffsetWorld.x + anchor.x,
                            ownOffsetWorld.y + anchor.y,
                            ownOffsetWorld.z + anchor.z };

    // Minus the leader's forward column.
    Vector leaderBackward{ 0.0f, 0.0f, 0.0f };
    GetNegatedIfaceDirection(&leaderBackward, leader);

    // The standoff picked here is added to the ship's own physical radius further down.
    bool cruise = false;
    bool tradeLane = false;
    (void)m_OwnerContext->IsCruiseActive(cruise, tradeLane);   // no null test
    float const standoff = (cruise && !tradeLane) ? m_CruiseStandoffDistance
                                                    : m_StandoffDistance;

    // Own backward column dotted with the leader's, summed (z, y, x) in double; <= 0 and
    // unordered skip the clearance.
    double clearance = 0.0f;
    {
        Matrix const& ownBasis = m_SysMgr->SelfTarget.Iface->GetTransform().rotation;
        Vector const ownBackward{ -ownBasis.e[0][2], -ownBasis.e[1][2], -ownBasis.e[2][2] };
        double const facing = (double)ownBackward.z * leaderBackward.z
                            + (double)ownBackward.y * leaderBackward.y
                            + (double)ownBackward.x * leaderBackward.x;
        if (facing > 0.0)
        {
            m_SysMgr->SelfTarget.RefreshPos();

            // As in the original, these are computed and never read again (GetTransform is
            // still called).
            Vector const fromCentre{ slotPoint.x - m_SysMgr->SelfTarget.CachedPos.x,
                                     slotPoint.y - m_SysMgr->SelfTarget.CachedPos.y,
                                     slotPoint.z - m_SysMgr->SelfTarget.CachedPos.z };
            Matrix const& ownBasis2 = m_SysMgr->SelfTarget.Iface->GetTransform().rotation;
            Vector const ownBackward2{ -ownBasis2.e[0][2], -ownBasis2.e[1][2], -ownBasis2.e[2][2] };
            (void)fromCentre;
            (void)ownBackward2;

            m_SysMgr->SelfTarget.RefreshPos();

            // Radius + Standoff stays unrounded; kept when >= 0 or unordered.
            double const reach = (double)m_SysMgr->SelfTarget.CachedRadius + standoff;
            if (!(reach < 0.0))
                clearance = reach;
        }
    }

    // Pull the formation slot back along the leader's local Z by the unrounded clearance.
    Vector const adjustedOffset{ m_FollowOffset.x,
                                 m_FollowOffset.y,
                                 (float)((double)m_FollowOffset.z - clearance) };
    Vector adjustedWorld{ 0.0f, 0.0f, 0.0f };
    math->TransformMatrix(adjustedWorld, leaderBasis, adjustedOffset);
    Vector const targetPoint{ adjustedWorld.x + anchor.x,
                              adjustedWorld.y + anchor.y,
                              adjustedWorld.z + anchor.z };
    m_Face.SetPosition(targetPoint);

    if (m_SysMgr->Timers.IsTimer5Active())
        m_Face.SetUpVector(Vector{ 0.0f, 0.0f, 1.0f });

    if (m_DirectionSet != 0)
    {
        Matrix const& ownBasis = m_SysMgr->SelfTarget.Iface->GetTransform().rotation; // no null test
        m_Face.SetAxis(m_FaceAxis);
        m_Move.SetDirection(Vector{ -ownBasis.e[0][2],
                                  -ownBasis.e[1][2],
                                  -ownBasis.e[2][2] });
    }

    (void)m_Face.Update(m_DeltaTime);
    m_MatchThrottle.SetWatchAndPosition(leader, slotPoint);
    (void)m_MatchThrottle.Update(m_DeltaTime);
}

// ----------------------------------------------------------------------------
// CBaseFollowerBehavior::OnUpdate passes the result on.
// Like CFollowBehavior::GetRotatedOffset, but the offset transformed is a fresh local filled
// by GetFormationOffset, not the m_FollowOffset member.
// Retail: 0x062cc8f0
Vector CFormationBehavior::GetRotatedOffset()
{
    Vector formationOffsetLocal{ 0.0f, 0.0f, 0.0f };
    (void)m_OwnerContext->GetFormationOffset(formationOffsetLocal);   // no null test

    IObjRW* const leader = WatchedObject(m_LeadWatcher);

    // The 3x3 rotation only.
    Matrix const leaderBasis = Behavior_GetTransform(leader)->rotation;

    Vector out;
    Acquire3DMathEngine()->TransformMatrix(out, leaderBasis, formationOffsetLocal);
    return out;
}
