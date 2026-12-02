// The shared base of the Formation and Follow behaviors: keeps the ship in station relative to
// a watched leader.
//
// Holds the constructor, destructor and per-tick OnUpdate of BaseFollowerBehavior and its slot
// overrides; the leader-relative steering itself is left to the subclasses'
// UpdateFollowerSteering. The class is declared in common_behavior.h and the follower helpers it
// calls are in common_behavior.cpp (common_behavior_internal.h).
//
// Retail: Common.dll, class BaseFollowerBehavior.

#include "AI/common_behavior.h"
#include "AI/Behaviors/common_gotobehavior.h"   // GotoKind
#include "AI/common_behavior_internal.h" // CmnBehavior:: follower helpers (common_behavior.cpp)
#include "Common/AISteer.h" // GetIfacePositionOrZero, IsWithinInterceptRangeOfIface
#include "Common/SystemManager.h" // SystemManager -- BaseFollowerBehavior::m_SysMgr's real type
#include "Common/CmnMisc.h" // SinglePlayer() -- OnUpdate's multiplayer group test
#include "Common/Object.h" // CShip::m_IsPlayer / GroupId
#include "Common/Csys.h"  // Matrix, Transform
#include "Common/IObjInspectImpl.h" // IObjInspect / IObjRW / ObjInspectOf / ObjRwFromWatchable
#include "X86Math/X86Math.h"      // Vector, Matrix
#include "Common/PathfindManager.h" // PathfindManager
#include "AI/Behaviors/common_dockbehavior.h" // DockBehavior::SetDestPointOffset (FUN_062c50c0)

#include <cmath>
#include <cstdint>
#include <cstring>
#include "AI/AISteerInternal.h"  // the free AI geometry functions

using CmnBehavior::OwnerIsPlayer;
using CmnBehavior::ShipOrNull;

// ============================================================================
// BaseFollowerBehavior
// ============================================================================

// FUN_062cb2b0. FUN_062d2020(TypeId) is Behavior's ctor; the five Ideas are constructed in
// declaration order. Retail leaves +0x288, +0x290..+0x29b and +0x29c unwritten; the port
// zeroes them.
CBaseFollowerBehavior::CBaseFollowerBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_LeadWatcher()
    , m_MatchThrottle()
    , m_Face()
    , m_Move()
    , m_BreakAway()
    , m_Afterburner()
    , m_DockDelegate(nullptr)
    , m_GotoDelegate(nullptr)
    , m_LeftTradeLane(0)
    , m_InTradeLane(0)
    , m_DockDelegateActive(0)
    , m_PlayerCatchUp(0)
    , m_GotoDelegateActive(0)
    , m_LeaderLeftSystem(0)
    , m_Field288(0)
    , m_KeepThrottleOnCommit(0)
    , m_Offset290{ 0.0f, 0.0f, 0.0f }
    , m_Field29c(0)
{
}

// FUN_062cb3b0: only the members' own BaseWatcher destructors (m_BreakAway +0x1f0, Move +0x164,
// Face +0xa4, m_MatchThrottle +0x48, m_LeadWatcher +0x2c), then FUN_062d2080 (~Behavior).
CBaseFollowerBehavior::~CBaseFollowerBehavior()
{
}

// ============================================================================
// BaseFollowerBehavior::OnUpdate -- LAB_062cb700 (no Ghidra function; read off the listing).
//
// The per-tick body of the whole BaseFollowerBehavior subtree: slot 7 of .rdata:0639fb00
// (BaseFollowerBehavior), 0639fb80 (FormationBehavior) and 0639fc00 (FollowBehavior) all hold
// this address. IBehaviorManager::UpdateBehaviorTick stores the tick delta into +0x1c first.
//
// In retail's order:
//   1. Bail out (result 3) with no owner; bail out (result 0) if the "order consumed"
//      latch at +0x285 is set.
//   2. Re-point m_LeadWatcher at whatever the SystemManager's AI-directive record
//      (SystemManager+0x1364) currently names as the override target.
//   3. Skip the whole validation block when the SystemManager's external interface
//      reports is_player() false.
//   4. Validate the watched leader: it must exist; in multiplayer, if both the owner
//      and the leader are player ships they must share the same group id; the leader's
//      get_type() bits must have something in 0x7f0000 and nothing in 0x200000; its
//      get_behavior_id() must not be 0x11 or 8; and walking its follow/formation leader
//      chain must not come back round to the owner. Every failure yields result 3.
//   5. If the record has a pending interrupt (its +0xbf latch), reset both idea
//      sub-objects and yield result 1.
//   6. Run the child goto delegate (+0x27c) while the +0x283 latch is set and the
//      leader is close and slow, and the child dock delegate (+0x278) while +0x282 is
//      set; either may end the tick with its own result.
//   7. Otherwise read the record's current dock order, and either hand it to the dock
//      delegate as a pub::AI::DirectiveDockOp, or -- when already inside the dock
//      candidate's physical radius -- commit it through the owner's IObjAffect slot
//      0x64.
//   8. With nothing pending at all, pick between the subclass's own UpdateFollowerSteering() and the
//      final-leg payload FUN_062cbcf0 on three gate checks.
//
// This is the only caller of the two virtuals BaseFollowerBehavior adds to Behavior's 27:
//   * UpdateFollowerSteering() (+0x6c): no argument pushed, result unused -> void().
//   * GetRotatedOffset() (+0x70): hidden return buffer handed to FUN_062c50c0 -> Vector().
// ============================================================================

// FormationLeaderState members used here (common_sysmgr_formationleader.cpp): FUN_062ecaf0
// GetCurrentLeader, 062ec5b0 TryGetLeaderDockTargetID, 062ec610 GetDirectiveOrder, 062ec650 SetLeaderExitGateID,
// 062ec680 TryGetLeaderExitGateID, 062ecb20/062ecc00 FollowerDirectiveGateA/B. FUN_062e74a0 is
// SystemManagerTimerTable::FindVerifiedObject; FUN_062c50c0 is DockBehavior::SetDestPointOffset.
// m_DockDelegate is m_BehaviorDispatchTable[7] (Dock).


int CBaseFollowerBehavior::OnUpdate()
{
    IObjRW* const owner = m_OwnerContext;
    if (owner == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    if (m_LeaderLeftSystem != 0)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        return BEHAVIOR_UPDATE_BUSY;
    }

    SystemManager* const sys = m_SysMgr;   // not null-tested from here on (as retail)
    FormationLeaderState* const rec = &sys->m_FormationLeaders;   // Sys + 0x1364

    // FUN_062ecaf0 returns an IObjRW* (or 0); retail adds 8 back to get the Watchable
    // sub-object and re-points only on change, which is BaseWatcher::set()'s own guard.
    {
        IObjRW* const override = sys->m_FormationLeaders.GetCurrentLeader();   // FUN_062ecaf0(Rec)
        m_LeadWatcher.Set(override);   // null stays null
    }

    if (OwnerIsPlayer(sys))
    {
        IObjRW* node = WatchedObject(m_LeadWatcher);
        if (node == nullptr)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
            return BEHAVIOR_UPDATE_ABORTED;
        }

        // Multiplayer only: when both ends are player ships, their group ids must both be
        // non-zero and equal.
        if (!SinglePlayer())
        {
            CShip const* const ownerShip = ShipOrNull(owner->Cobject());
            CShip const* const leaderShip = ShipOrNull(node->Cobject());
            if (ownerShip != nullptr && leaderShip != nullptr &&
                ownerShip->IsPlayer() && leaderShip->IsPlayer())
            {
                unsigned int const ownerGroup = ownerShip->GetGroupID();
                unsigned int const leaderGroup = leaderShip->GetGroupID();
                if (ownerGroup == 0 || leaderGroup == 0 || ownerGroup != leaderGroup)
                {
                    m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
                    return BEHAVIOR_UPDATE_ABORTED;
                }
            }
        }

        // get_type (IObjInspect +0x88) returns 0 on success.
        unsigned int typeBits = 0;
        if (node->GetType(typeBits) != 0)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
            return BEHAVIOR_UPDATE_ABORTED;
        }
        if ((typeBits & OBJ_SHIP_MASK) == 0 || (typeBits & OBJ_CAPITAL) != 0)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
            return BEHAVIOR_UPDATE_ABORTED;
        }
        int const behaviorID = node->GetBehaviorID();
        if (behaviorID == BEHAVIOR_FOLLOW || behaviorID == BEHAVIOR_LAUNCH)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
            return BEHAVIOR_UPDATE_ABORTED;
        }

        // Walk the leader chain: follow-leader first, formation-leader only when that left
        // the out-param null. Retail zeroes the out-param once, before the loop, so a getter
        // that declines to write leaves the previous leader in place.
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
                // Retail calls the owner's get_id first, then the leader's.
                unsigned int const ownerID = owner->GetID();
                if (leader->GetID() == ownerID)
                {
                    m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
                    return BEHAVIOR_UPDATE_ABORTED;
                }
            }
            node = leader;
            if (node == nullptr)
                break;
        }
    }

    // FUN_062ec5b0 answers the record's +0xbf latch and, when set, copies +0xb4 out;
    // retail never reads that copy.
    {
        unsigned int pendingDockTargetID = 0;
        if (rec->TryGetLeaderDockTargetID(&pendingDockTargetID) != 0)
        {
            m_MatchThrottle.Commit();
            m_Face.Commit();
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return BEHAVIOR_UPDATE_RUNNING;
        }
    }

    IObjRW* const watched = WatchedObject(m_LeadWatcher);
    if (watched == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    if (m_PlayerCatchUp != 0)
    {
        // Every non-returning path ends at LAB_062cba4a, which clears the latch.
        if (!IsWithinInterceptRangeOfIface(&sys->m_SelfTarget, watched, 200.0f))
        {
            // Speed-squared against DAT_0639fb58 (100.0f, i.e. speed 10). The JP is taken
            // on ">=-or-unordered" and clears the latch, so the goto delegate runs only
            // while the leader is strictly slower. The sum stays on the x87 stack, hence double.
            Vector const vel = watched->GetVelocity();
            double const speedSq = ((double)vel.x * vel.x
                                    + (double)vel.y * vel.y)
                                   + (double)vel.z * vel.z;
            if (speedSq < 100.0)
            {
                if (m_GotoDelegateActive == 0)
                {
                    pub::AI::CDirectiveGotoOp op;
                    op.m_GotoKind = GOTO_KIND_OBJECT;
                    op.m_TargetID = (int32_t)watched->GetID();
                    op.m_ArrivalRange = 100.0f;   // 0x42c80000
                    m_GotoDelegate->OnApplyDirective(&op);
                    m_GotoDelegate->OnEngage();
                    // Retail then tests the literal 1 it just stored; that branch is dead.
                    m_GotoDelegateActive = 1;
                }
                // Same hand-down as IBehaviorManager: child +0x1c, then slot 7.
                // +0x27c is not null-tested.
                m_GotoDelegate->m_DeltaTime = m_DeltaTime;
                int const childResult = m_GotoDelegate->OnUpdate();
                if (childResult == 1 || childResult == 0)
                {
                    m_UpdateResult = childResult;
                    return childResult;
                }
            }
        }
        m_PlayerCatchUp = 0;
    }
    else if (m_GotoDelegateActive != 0)
    {
        m_GotoDelegateActive = 0;
        m_GotoDelegate->OnDisengage();
    }

    if (m_DockDelegateActive != 0 && m_DockDelegate != nullptr)
    {
        m_DockDelegate->m_DeltaTime = m_DeltaTime;
        int const childResult = m_DockDelegate->OnUpdate();
        if (childResult == 1 || childResult == 0)
        {
            m_UpdateResult = childResult;
            return childResult;
        }
        m_DockDelegateActive = 0;
        m_DockDelegate->OnDisengage();
    }

    FollowerDirectiveOrder order;
    std::memset(&order, 0, sizeof(order));
    rec->GetDirectiveOrder(&order);

    bool runPendingLookup = false;
    if (m_InTradeLane != 0)
    {
        if (order.orderPending != 0 || m_LeftTradeLane == 0)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }
        m_LeftTradeLane = 0;
        m_InTradeLane = 0;
        runPendingLookup = true;
    }
    else if (order.orderPending == 0)
    {
        runPendingLookup = true;
    }

    if (!runPendingLookup)
    {
        // The vcall's arguments are (&float, &Vector) on locals (retail's LEA is offset by one
        // pushed dword, not the order block), i.e. IObjInspect::get_physical_radius.
        // The candidate is not null-tested.
        IObjInspect const* const candidate =
            sys->m_Timers.FindVerifiedObject(&order.dockObjectID);   // FUN_062e74a0
        float candidateRadius = 0.0f;
        Vector candidateCenter = { 0.0f, 0.0f, 0.0f };
        candidate->GetPhysicalRadius(candidateRadius, candidateCenter);

        bool commitDirectly = (order.midLane == 1);
        if (!commitDirectly)
        {
            // Refresh the cached physical centre unless the +0x157a latch says this frame did.
            if (sys->m_SelfTarget.m_PosValid == 0)
            {
                sys->m_SelfTarget.m_PosValid = 1;
                sys->m_SelfTarget.m_Iface->GetPhysicalRadius(sys->m_SelfTarget.m_CachedRadius,
                                                                      sys->m_SelfTarget.m_CachedPos);
            }
            // Kept on the x87 stack, so double; ((dz*dz + dx*dx) + dy*dy) in retail's order.
            double const dx = (double)sys->m_SelfTarget.m_CachedPos.x - candidateCenter.x;
            double const dy = (double)sys->m_SelfTarget.m_CachedPos.y - candidateCenter.y;
            double const dz = (double)sys->m_SelfTarget.m_CachedPos.z - candidateCenter.z;
            double const distance = std::sqrt((dz * dz + dx * dx) + dy * dy);
            // ">=-or-unordered" issues the dock directive; commit only strictly inside.
            commitDirectly = (distance < candidateRadius);
        }

        if (commitDirectly)
        {
            // IObjAffect (IObjRW's second base, +4) slot 25 go_tradelane; named from Server.dll's
            // Ship forwarder .text:06d028c0. Retail pushes a dword holding midLane plus pad;
            // the callee reads only the low byte.
            IObjRW* const secondary = sys->m_Timers.FindVerifiedObject(&order.secondaryObjectID);   // FUN_062e74a0
            IObjAffect* const affect = owner;
            int const committed =
                affect->GoTradelane(candidate, secondary,
                                     order.midLane != 0, order.maxRange);
            if (committed != 0)
            {
                m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
                return BEHAVIOR_UPDATE_RUNNING;
            }
            m_InTradeLane = 1;
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }

        // +0x278 is not null-tested on this path.
        {
            pub::AI::CDirectiveDockOp op;
            op.m_DockObjectID = order.dockObjectID;
            op.m_NextRingID = (int32_t)order.secondaryObjectID;
            m_DockDelegate->OnApplyDirective(&op);
            // FUN_062c50c0 copies the offset into the delegate's +0x444.
            Vector const offset = GetRotatedOffset();
            static_cast<CDockBehavior*>(m_DockDelegate)->SetDestPointOffset(offset);   // FUN_062c50c0
            m_DockDelegate->OnEngage();
        }
        m_DockDelegateActive = 1;
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return BEHAVIOR_UPDATE_RUNNING;
    }

    {
        unsigned int pendingExitGateID = 0;
        if (rec->TryGetLeaderExitGateID(&pendingExitGateID))
        {
            rec->SetLeaderExitGateID(0);
            m_LeaderLeftSystem = 1;
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }
    }

    // Retail calls gate B twice on the same path; not folded, since it dispatches a
    // virtual and is not provably side-effect-free.
    bool reachedPayload = false;
    if (!rec->FollowerDirectiveGateA() || rec->FollowerDirectiveGateB())
    {
        if (rec->FollowerDirectiveGateB() &&
            sys->m_PersonalityData.m_JobParams.forceAttackFormation != 0)   // Sys+0x1958
        {
            reachedPayload = true;
        }
    }

    if (reachedPayload)
    {
        UpdateTickPayload(m_DeltaTime);   // FUN_062cbcf0
    }
    else
    {
        UpdateFollowerSteering();
    }
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    return BEHAVIOR_UPDATE_RUNNING;
}

// FUN_062cbcf0. Switches on m_FormationParams.formationExitMode (SystemManager+0x1810), unsigned.
void CBaseFollowerBehavior::UpdateTickPayload(float delta)
{
    SystemManager* const sys = m_SysMgr;
    pub::AI::Personality::FormationUseStruct const& params = sys->m_PersonalityData.m_FormationParams;
    switch ((unsigned int)params.formationExitMode)
    {
    case FORMATION_EXIT_BREAK_AWAY_FROM_CENTER_AFTERBURNER:
        (void)m_Afterburner.Update(delta);
        // falls through into FORMATION_EXIT_BREAK_AWAY_FROM_CENTER
    case FORMATION_EXIT_BREAK_AWAY_FROM_CENTER:
    {
        IObjRW* const leader = WatchedObject(m_LeadWatcher);
        // The cached-physical-bounds latch (+0x157a), set before the call.
        if (sys->m_SelfTarget.m_PosValid == 0)
        {
            sys->m_SelfTarget.m_PosValid = 1;
            sys->m_SelfTarget.m_Iface->GetPhysicalRadius(sys->m_SelfTarget.m_CachedRadius,
                                                                  sys->m_SelfTarget.m_CachedPos);
        }
        Vector leaderPos{ 0.0f, 0.0f, 0.0f };
        GetIfacePositionOrZero(&leaderPos, leader);   // FUN_062e60e0
        Vector const away{ sys->m_SelfTarget.m_CachedPos.x - leaderPos.x,
                           sys->m_SelfTarget.m_CachedPos.y - leaderPos.y,
                           sys->m_SelfTarget.m_CachedPos.z - leaderPos.z };
        m_Face.SetDirection(away);                            // FUN_062d7590
        m_Face.SetScale94(params.formationExitTopTurnBreakAwayThrottle);                   // FUN_062d9490, +0x1814
        (void)m_Face.Update(delta);
        // Move along minus the own forward column.
        Matrix const& ownBasis = sys->m_SelfTarget.m_Iface->GetTransform().rotation;
        m_Move.SetDirection(Vector{ -ownBasis.e[0][2], -ownBasis.e[1][2], -ownBasis.e[2][2] }); // FUN_062d5890
        (void)m_Move.Update(delta);
        return;
    }
    case FORMATION_EXIT_BRAKE_REVERSE:
    {
        // FUN_062e8c20 / FUN_062e89a0 on Sys+0x18.
        Vector zero{ 0.0f, 0.0f, 0.0f };
        sys->m_Thrust.SetAxisThrottle(zero);
        (void)sys->m_Thrust.SetThrottle(-1.0f, THROTTLE_MODE_ENGINE);
        return;
    }
    case FORMATION_EXIT_OUTRUN:
        m_BreakAway.m_RollThrottle = params.formationExitRollOutrunThrottle;           // FUN_062d94a0, +0x1818
        m_BreakAway.m_BreakStyle = BREAK_STYLE_OUTRUN;                           // Outrun
        (void)m_BreakAway.Update(delta);
        return;
    default:
        return;
    }
}

// Slot 1, LAB_062cb470.
bool CBaseFollowerBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const bound = BindContext(owner, manager, sys);           // FUN_062d2090
    if (!bound)
        return bound;

    m_LeadWatcher.Set(nullptr);
    // Each Idea gets (this->Owner, this->Sys, Manager); the results are discarded.
    (void)m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);
    (void)m_MatchThrottle.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_MatchThrottle.SetMatchNudge(true);                              // FUN_062d6720
    m_MatchThrottle.SetAllowAfterburner(true);                              // FUN_062d6730
    (void)m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);
    (void)m_BreakAway.SetContext(m_OwnerContext, m_SysMgr, manager);
    (void)m_Afterburner.SetContext(m_OwnerContext, m_SysMgr, manager);
    return bound;
}

// Slot 3, FUN_062cb540.
void CBaseFollowerBehavior::OnEngage()
{
    CBehavior::OnEngage();                                              // FUN_062d20d0
    m_LeaderLeftSystem = 0;
    m_Field288 = 0;
    m_InTradeLane = 0;
    m_LeftTradeLane = 0;
    m_SysMgr->m_Thrust.SetStrafeDir(STRAFE_NONE);                     // FUN_062e9030
    m_SysMgr->m_Thrust.SetThrustersActive(false);                    // FUN_062e9120
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);                                            // FUN_062d21d0
    m_DockDelegateActive = 0;
    m_DockDelegate = m_BehaviorMgr->m_BehaviorDispatchTable[7];        // Manager+0x190
    m_GotoDelegateActive = 0;
    if (m_SysMgr->m_SelfTarget.m_Iface->IsPlayer())
        m_PlayerCatchUp = 1;
    m_GotoDelegate = m_BehaviorMgr->m_BehaviorDispatchTable[2];        // Manager+0x17c
}

// Slot 4, FUN_062cb5e0.
void CBaseFollowerBehavior::OnDisengage()
{
    m_Field29c = 0;
    if (m_InTradeLane != 0)
    {
        IObjInspect const* const owner = m_OwnerContext;
        if (owner->IsPlayer())
        {
            CObject const* const object = owner->Cobject();
            if (object != nullptr &&
                IsObjectClass(object, CObject::CLASS_SHIP))
                static_cast<CShip*>(const_cast<CObject*>(object))->RequestExitTradelane();
        }
    }
    m_InTradeLane = 0;
    m_Face.Commit();
    m_MatchThrottle.Commit();
    m_Move.Commit();
    m_BreakAway.Commit();
    m_Afterburner.Commit();
    if (m_DockDelegateActive != 0 && m_DockDelegate != nullptr)
        m_DockDelegate->OnDisengage();
    if (m_GotoDelegateActive != 0 && m_GotoDelegate != nullptr)
        m_GotoDelegate->OnDisengage();
    m_DockDelegateActive = 0;
    m_GotoDelegateActive = 0;
    m_GotoDelegate = nullptr;
    m_DockDelegate = nullptr;
    CBehavior::OnDisengage();                                              // FUN_062d20f0
}

// Slot 8, LAB_062cb6d0: unless the dock delegate runs or a lane order is out.
void CBaseFollowerBehavior::PostUpdate()
{
    if (m_DockDelegateActive != 0 || m_InTradeLane != 0)
        return;
    m_MatchThrottle.SyncCruise(m_DeltaTime);
}

// Slot 17, LAB_062cbfc0: the base Behavior body with its argument overwritten by 0.
void CBaseFollowerBehavior::SlideStrafeBurst(StrafeDir dir)
{
    (void)dir;
    m_SysMgr->m_Thrust.SetStrafeDir(STRAFE_NONE);
}

// Slot 21, LAB_062cf300.
void CBaseFollowerBehavior::OnObjectLeftSystem(void* arg)
{
    unsigned int const leftID = (unsigned int)reinterpret_cast<uintptr_t>(arg);
    IObjRW* const lead = WatchedObject(m_LeadWatcher);
    if (lead == nullptr)
        return;
    if (lead->GetID() == leftID)
        m_LeadWatcher.Set(nullptr);
}

// Slot 22, FUN_062cbea0.
void CBaseFollowerBehavior::OnEvent(void* arg)
{
    BehaviorManagerEvent const* const event = static_cast<BehaviorManagerEvent const*>(arg);
    if (m_DockDelegateActive != 0 && m_DockDelegate != nullptr)
        m_DockDelegate->OnEvent(arg);
    if (event->type != BehaviorManagerEvent::EVENT_TRADELANE)
        return;
    BehaviorTradelaneEvent const* const lane =
        static_cast<BehaviorTradelaneEvent const*>(event->data);
    IObjRW* const watched = m_SysMgr->m_FormationLeaders.GetCurrentLeader();
    unsigned int watchedID = 0;
    if (watched != nullptr)
        watchedID = watched->GetID();
    if (lane->enteringLane == 0 && watchedID == lane->shipID && lane->exitRequested != 0)
    {
        bool inLane = false;
        (void)m_OwnerContext->IsUsingTradelane(&inLane);
        if (inLane)
        {
            // Retail calls request_exit_tradelane unconditionally, on null when the owner is
            // not a ship (a fault, 062cbf3b); the port calls it only for a ship, as
            // OnDisengage does (062cb627).
            CObject const* const object = m_OwnerContext->Cobject();
            CShip* const ship = ObjectCast<CShip>(const_cast<CObject*>(object), CObject::CLASS_SHIP);
            if (ship != nullptr)
                ship->RequestExitTradelane();
        }
        else if (m_DockDelegateActive != 0 && m_DockDelegate != nullptr)
        {
            m_DockDelegateActive = 0;
            m_DockDelegate->OnDisengage();
        }
    }

    // The own ship (ExternalIface) left a lane.
    if (m_SysMgr->m_SelfTarget.m_Iface->GetID() != lane->shipID)
        return;
    if (lane->enteringLane != 0)
        return;
    m_LeftTradeLane = 1;
    if (m_DockDelegateActive != 0)
        return;
    unsigned int zero = 0;                                          // retail reuses the argument slot
    (void)ObjAffectOf(m_OwnerContext)->RequestCancel(REQUEST_EVENT_TRADELANE, &zero, 0);          // IObjAffect +0x60
}
