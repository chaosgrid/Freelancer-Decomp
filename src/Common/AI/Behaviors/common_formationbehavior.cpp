// The Formation behavior (type 10): places the ship in its slot of the leader's formation.
//
// The class is declared in common_behavior.h, after BaseFollowerBehavior. This file has the
// constructor, the slot overrides, UpdateFollowerSteering and GetRotatedOffset; the follower
// helpers are in common_behavior.cpp (common_behavior_internal.h).
//
// Retail: Common.dll, class FormationBehavior.

#include "AI/common_behavior.h"
#include "AI/common_behavior_internal.h" // CmnBehavior:: follower helpers (common_behavior.cpp)
#include "Common/AISteer.h"
#include "Common/SystemManager.h" // SystemManager -- m_SysMgr's real type
#include "Common/CmnMisc.h" // SinglePlayer() -- evaluate()'s multiplayer group test
#include "Common/Object.h" // CShip::m_IsPlayer / GroupId
#include "Common/Csys.h"  // Matrix, Transform, MatrixSetIdentity, Acquire3DMathEngine (UpdateFollowerSteering/GetRotatedOffset)
#include "Common/IObjInspectImpl.h" // IObjInspect / IObjRW / ObjInspectOf / ObjRwFromWatchable
#include "X86Math/X86Math.h"      // CI3DMathEngine::TransformMatrix (+0x2c), Vector, Matrix
#include "Common/PathfindManager.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include "AI/AISteerInternal.h"  // the free AI geometry functions

using CmnBehavior::ShipOrNull;

// FUN_062cbfe0. m_FaceAxis2ac is not written by retail; the port zeroes it.
CFormationBehavior::CFormationBehavior(int inTypeID)
    : CBaseFollowerBehavior(inTypeID)
    , m_StandoffDistance2a0(200.0f)
    , m_CruiseStandoffDistance2a4(500.0f)
    , m_DirectionSet2a8(0)
    , m_FaceAxis2ac{ 0.0f, 0.0f, 0.0f }
{
    m_LeftTradeLane = 0;                           // again, after the base ctor FUN_062cb2b0
    m_InTradeLane = 0;
}

// Slot 3, FUN_062cc3b0.
void CFormationBehavior::OnEngage()
{
    CBaseFollowerBehavior::OnEngage();
    (void)m_OwnerContext->GetFormationOffset(m_Offset290);
    if (m_SysMgr->m_SelfTarget.m_Iface->IsPlayer())
    {
        m_KeepThrottleOnCommit = 1;
        m_MatchThrottle.SetKeepThrottleOnCommit(true);
        m_Move.SetField44(MOVE_STOP_FLY_THROUGH);                                         // FUN_062d88b0
    }
    m_DirectionSet2a8 = 0;
}

// Slot 4, LAB_062cc410.
void CFormationBehavior::OnDisengage()
{
    CBaseFollowerBehavior::OnDisengage();
    if (!m_SysMgr->m_SelfTarget.m_Iface->IsPlayer())
        return;
    (void)m_SysMgr->m_FormationLeaders.RequestRelease();     // FUN_062ecd30
    unsigned int const id = m_OwnerContext->GetID();
    (void)ObjAffectOf(m_OwnerContext)->RequestCancel(REQUEST_EVENT_FORMATION, &id, -1);
}

// Slot 5, FUN_062cc030 (argument unread).
int CFormationBehavior::OnEvaluateReadiness(float value)
{
    (void)value;
    int result = (m_LeaderLeftSystem != 0) ? 1 : 2;
    FormationLeaderState* const rec = &m_SysMgr->m_FormationLeaders;   // +0x1364
    if (rec->GetFollowLeader() != nullptr)
    {
        m_LeadWatcher.Set(nullptr);
    }
    else
    {
        IObjRW* const defaultObject = rec->GetFormationLeader();
        m_LeadWatcher.Set(defaultObject != nullptr
            ? reinterpret_cast<CWatchable const*>(reinterpret_cast<unsigned char*>(defaultObject) + 8)
            : nullptr);
    }
    if (WatchedObject(m_LeadWatcher) != nullptr)
        result = 1;
    m_Readiness = (m_Disabled != 0) ? 3 : result;
    return m_Readiness;
}

// Slot 6, LAB_062cc0d0 (argument unread).
EvaluateResult CFormationBehavior::Evaluate(unsigned int context)
{
    (void)context;
    IObjInspect const* const owner = m_OwnerContext;
    IObjRW* target = nullptr;
    (void)owner->GetTarget(target);

    // The owner's ship and its group id, or (0, 0).
    CShip const* const ownShip = ShipOrNull(owner->Cobject());
    unsigned int const ownGroup = (ownShip != nullptr) ? ownShip->GetGroupID() : 0;

    if (target == nullptr)
        return EVAL_SKIP;
    bool inLane = false;
    (void)owner->IsUsingTradelane(&inLane);
    if (inLane)
        return EVAL_SKIP;

    // Multiplayer, both player ships: their group ids must match.
    if (!SinglePlayer())
    {
        CShip const* const a = ShipOrNull(owner->Cobject());
        CShip const* const b = ShipOrNull(target->Cobject());
        if (a != nullptr && b != nullptr && a->IsPlayer() && b->IsPlayer())
        {
            unsigned int const groupA = a->GetGroupID();
            unsigned int const groupB = b->GetGroupID();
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
    CShip const* const targetShip = ShipOrNull(target->Cobject());
    if (ownShip != nullptr && targetShip != nullptr && targetShip->IsPlayer())
    {
        if (ownGroup == 0)
            return EVAL_SKIP;
        if (targetShip->GetGroupID() != ownGroup)
            return EVAL_SKIP;
    }

    // Own cached centre (latch +0x157a, set before the call).
    SystemManager* const sys = m_SysMgr;
    if (sys->m_SelfTarget.m_PosValid == 0)
    {
        sys->m_SelfTarget.m_PosValid = 1;
        sys->m_SelfTarget.m_Iface->GetPhysicalRadius(sys->m_SelfTarget.m_CachedRadius,
                                                              sys->m_SelfTarget.m_CachedPos);
    }
    // DAT_0639fbd8 = 25000000.0f. Summed in double in retail's (x, z, y) order; unordered
    // leaves.
    Vector const& targetPos = target->GetPosition();
    double const dx = (double)targetPos.x - sys->m_SelfTarget.m_CachedPos.x;
    double const dy = (double)targetPos.y - sys->m_SelfTarget.m_CachedPos.y;
    double const dz = (double)targetPos.z - sys->m_SelfTarget.m_CachedPos.z;
    double const distSq = (dx * dx + dz * dz) + dy * dy;
    if (!(distSq <= 25000000.0))
        return EVAL_SKIP;

    // DAT_0639f540 = -0.6f.
    float attitude = 0.0f;
    (void)target->GetAttitudeTowards(attitude, owner);
    if (attitude > -0.6f)
        return EVAL_BLOCKED;
    return EVAL_SKIP;
}

// Slot 10, LAB_062cd630.
bool CFormationBehavior::OnApplyDirective(void* directiveOp)
{
    (void)directiveOp;
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return true;
}

// Slot 12, LAB_062cc990.
void CFormationBehavior::SetDirection(Vector const& dir)
{
    // Unordered |Dir|^2 counts as not set.
    double const lenSq = ((double)dir.x * dir.x + (double)dir.y * dir.y)
                         + (double)dir.z * dir.z;
    if (!(lenSq > 0.0))
    {
        m_DirectionSet2a8 = 0;
        return;
    }
    m_DirectionSet2a8 = 1;
    m_FaceAxis2ac.x = -dir.y;
    m_FaceAxis2ac.z = 0.0f;
    m_FaceAxis2ac.y = -dir.x;
    // DAT_0639c430 = 0.0 (double). The reciprocal stays on the x87 stack; each product is
    // rounded once.
    double const factor = m_BehaviorMgr->GetTurnSensitivityFactor();
    if (factor > 0.0)
    {
        double const inverse = 1.0 / factor;
        m_FaceAxis2ac.x = (float)(inverse * m_FaceAxis2ac.x);
        m_FaceAxis2ac.y = (float)(inverse * m_FaceAxis2ac.y);
    }
    // Clamp to [-1, 1] in retail's compare order (NaN becomes -1).
    m_FaceAxis2ac.x = !(m_FaceAxis2ac.x > -1.0f) ? -1.0f : (!(m_FaceAxis2ac.x < 1.0f) ? 1.0f : m_FaceAxis2ac.x);
    m_FaceAxis2ac.y = !(m_FaceAxis2ac.y > -1.0f) ? -1.0f : (!(m_FaceAxis2ac.y < 1.0f) ? 1.0f : m_FaceAxis2ac.y);
    m_FaceAxis2ac.z = -dir.z;
}

// The m_SysMgr cached-physical-bounds latch (+0x157a), inlined twice in
// UpdateFollowerSteering (062cc6b6, 062cc748). The latch is set before get_physical_radius
// runs; no null tests.
static void NavRefreshPhysicalBounds(SystemManager* nav)
{
    if (nav->m_SelfTarget.m_PosValid != 0)
        return;
    nav->m_SelfTarget.m_PosValid = 1;
    (void)nav->m_SelfTarget.m_Iface->GetPhysicalRadius(nav->m_SelfTarget.m_CachedRadius,
                                                               nav->m_SelfTarget.m_CachedPos);
}

// Own vtable slot 27 (.rdata:0639fbd0), LAB_062cc470.
void CFormationBehavior::UpdateFollowerSteering()
{
    // Re-point m_LeadWatcher at the directive record's formation leader. FollowBehavior's
    // slot 27 has no such step. m_SysMgr is dereferenced with no null test.
    {
        IObjRW* const directed = m_SysMgr->m_FormationLeaders.GetFormationLeader(); // FUN_062ecab0
        m_LeadWatcher.Set(directed != nullptr
            ? reinterpret_cast<CWatchable const*>(reinterpret_cast<unsigned char*>(directed) + 8)
            : nullptr);
    }

    IObjRW* const leader = WatchedObject(m_LeadWatcher);
    if (leader == nullptr)
        return;

    // Only the 3x3 rotation of the leader's transform is kept.
    Matrix const leaderBasis = Behavior_GetTransform(leader)->rotation;

    Vector leaderPos;
    GetIfacePositionOrZero(&leaderPos, leader);

    // No null test.
    (void)m_OwnerContext->GetFormationOffset(m_Offset290);

    // The leader's own formation offset; retail re-unwraps the watcher for it.
    Vector leaderFormationOffset{ 0.0f, 0.0f, 0.0f };
    (void)WatchedObject(m_LeadWatcher)->GetFormationOffset(leaderFormationOffset);

    CI3DMathEngine* const math = Acquire3DMathEngine();

    // Anchor = LeaderPos - Rot(LeaderBasis, LeaderOffset): FUN_06288800 is Vec3Sub (FSUB),
    // not the neighbouring Vec3Add FUN_062887d0 used for the slot point below.
    Vector leaderOffsetWorld{ 0.0f, 0.0f, 0.0f };
    math->TransformMatrix(leaderOffsetWorld, leaderBasis, leaderFormationOffset);
    Vector const anchor{ leaderPos.x - leaderOffsetWorld.x,
                         leaderPos.y - leaderOffsetWorld.y,
                         leaderPos.z - leaderOffsetWorld.z };

    // Slot = Anchor + Rot(LeaderBasis, OwnOffset).
    Vector ownOffsetWorld{ 0.0f, 0.0f, 0.0f };
    math->TransformMatrix(ownOffsetWorld, leaderBasis, m_Offset290);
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
    float const standoff = (cruise && !tradeLane) ? m_CruiseStandoffDistance2a4
                                                    : m_StandoffDistance2a0;

    // Own backward column dotted with the leader's, summed (z, y, x) in double; <= 0 and
    // unordered skip the clearance.
    double clearance = 0.0f;
    {
        Matrix const& ownBasis = m_SysMgr->m_SelfTarget.m_Iface->GetTransform().rotation;
        Vector const ownBackward{ -ownBasis.e[0][2], -ownBasis.e[1][2], -ownBasis.e[2][2] };
        double const facing = (double)ownBackward.z * leaderBackward.z
                            + (double)ownBackward.y * leaderBackward.y
                            + (double)ownBackward.x * leaderBackward.x;
        if (facing > 0.0)
        {
            NavRefreshPhysicalBounds(m_SysMgr);

            // Retail computes these and never reads them again (get_transform is still called).
            Vector const fromCentre{ slotPoint.x - m_SysMgr->m_SelfTarget.m_CachedPos.x,
                                     slotPoint.y - m_SysMgr->m_SelfTarget.m_CachedPos.y,
                                     slotPoint.z - m_SysMgr->m_SelfTarget.m_CachedPos.z };
            Matrix const& ownBasis2 = m_SysMgr->m_SelfTarget.m_Iface->GetTransform().rotation;
            Vector const ownBackward2{ -ownBasis2.e[0][2], -ownBasis2.e[1][2], -ownBasis2.e[2][2] };
            (void)fromCentre;
            (void)ownBackward2;

            NavRefreshPhysicalBounds(m_SysMgr);

            // Radius + Standoff stays unrounded; kept when >= 0 or unordered.
            double const reach = (double)m_SysMgr->m_SelfTarget.m_CachedRadius + standoff;
            if (!(reach < 0.0))
                clearance = reach;
        }
    }

    // Pull the formation slot back along the leader's local Z by the unrounded Clearance.
    Vector const adjustedOffset{ m_Offset290.x,
                                 m_Offset290.y,
                                 (float)((double)m_Offset290.z - clearance) };
    Vector adjustedWorld{ 0.0f, 0.0f, 0.0f };
    math->TransformMatrix(adjustedWorld, leaderBasis, adjustedOffset);
    Vector const targetPoint{ adjustedWorld.x + anchor.x,
                              adjustedWorld.y + anchor.y,
                              adjustedWorld.z + anchor.z };
    m_Face.SetPosition(targetPoint);

    // FUN_062e8840 (the byte at Timers+0x78).
    if (m_SysMgr->m_Timers.IsTimer5Active())
        m_Face.SetUpVector(Vector{ 0.0f, 0.0f, 1.0f });

    if (m_DirectionSet2a8 != 0)
    {
        Matrix const& ownBasis = m_SysMgr->m_SelfTarget.m_Iface->GetTransform().rotation; // no null test
        m_Face.SetAxis(m_FaceAxis2ac);
        m_Move.SetDirection(Vector{ -ownBasis.e[0][2],
                                  -ownBasis.e[1][2],
                                  -ownBasis.e[2][2] });
    }

    (void)m_Face.Update(m_DeltaTime);
    m_MatchThrottle.SetWatchAndPosition(leader, slotPoint);
    (void)m_MatchThrottle.Update(m_DeltaTime);
}

// ----------------------------------------------------------------------------
// Own vtable slot 28 (.rdata:0639fbd4), LAB_062cc8f0. BaseFollowerBehavior::OnUpdate
// (.text:062cbc2d) feeds the result to FUN_062c50c0, which copies it to NestedPtr278 + 0x444.
// Returned by value through a hidden buffer (`RET 0x4`).
// Like FollowBehavior::GetRotatedOffset, but the offset transformed is a fresh local filled
// by get_formation_offset, not the m_Offset290 member.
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
