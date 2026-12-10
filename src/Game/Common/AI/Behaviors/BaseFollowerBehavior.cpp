// The shared base of the Formation and Follow behaviors: keeps the ship in station relative to
// a watched leader.
//
// Holds the constructor, destructor and per-tick OnUpdate of CBaseFollowerBehavior and its
// overrides; the leader-relative steering itself is left to the subclasses'
// UpdateFollowerSteering. The class is declared in BaseFollowerBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class BaseFollowerBehavior.

#include "BaseFollowerBehavior.h"
#include "GotoBehavior.h"
#include "Common/AISteer.h"
#include "Common/SystemManager.h"
#include "Common/CmnMisc.h" // SinglePlayer() -- OnUpdate's multiplayer group test
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "X86Math/X86Math.h"
#include "Common/PathfindManager.h"
#include "DockBehavior.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include "AI/AISteerInternal.h"  // the free AI geometry functions

// The five ideas are constructed in declaration order. The original leaves m_FollowOffset
// unwritten; here it starts at zero.
// Retail: 0x062cb2b0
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
    , m_KeepThrottleOnCommit(0)
    , m_FollowOffset{ 0.0f, 0.0f, 0.0f }
{
}

// Only the members' own watcher destructors run.
// Retail: 0x062cb3b0
CBaseFollowerBehavior::~CBaseFollowerBehavior()
{
}

// The per-tick body of the whole CBaseFollowerBehavior subtree; no subclass overrides it.
// IBehaviorManager::UpdateBehaviorTick stores the tick delta in m_DeltaTime first.
//
// In order:
//   1. Abort without an owner; return busy while m_LeaderLeftSystem is set.
//   2. Re-point m_LeadWatcher at the leader the formation-leader state currently names.
//   3. Skip the whole validation block unless the own ship's interface reports IsPlayer().
//   4. Validate the watched leader: it must exist; in multiplayer, if both the owner and the
//      leader are player ships they must share a non-zero group id; its type bits must have
//      something in OBJ_SHIP_MASK and nothing in OBJ_CAPITAL; its GetBehaviorID() must not be
//      BEHAVIOR_FOLLOW or BEHAVIOR_LAUNCH; and walking its follow/formation leader chain must
//      not come back round to the owner. Every failure aborts.
//   5. If the leader has a pending dock target, commit the match-throttle and face ideas and
//      return running.
//   6. Run the Goto delegate while m_PlayerCatchUp is set and the leader is distant and slow,
//      and the Dock delegate while m_DockDelegateActive is set; either may end the tick with its
//      own result.
//   7. Otherwise read the current directive order, and either hand it to the Dock delegate as
//      a pub::AI::CDirectiveDockOp, or, when already inside the dock candidate's physical
//      radius, commit it through the owner's GoTradelane.
//   8. With nothing pending at all, choose between the subclass's UpdateFollowerSteering() and
//      the formation-exit manoeuvre UpdateTickPayload on the follower directive gate, the
//      formation exit time and the personality's ForceAttackFormation.
//
// OnUpdate is the only caller of UpdateFollowerSteering() and GetRotatedOffset().
// Retail: 0x062cb700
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

    SystemManager* const sys = m_SysMgr;   // not null-tested from here on, as in the original
    FormationLeaderState* const rec = &sys->FormationLeaders;

    // GetCurrentLeader returns null when there is no leader; Set re-points the watcher only on
    // a change.
    {
        IObjRW* const override = sys->FormationLeaders.GetCurrentLeader();
        m_LeadWatcher.Set(override);   // null stays null
    }

    if (sys->SelfTarget.Iface->IsPlayer())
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
            CShip const* const ownerShip = ObjectCast<CShip>(owner->Cobject(), CObject::CLASS_SHIP);
            CShip const* const leaderShip = ObjectCast<CShip>(node->Cobject(), CObject::CLASS_SHIP);
            if (ownerShip != nullptr && leaderShip != nullptr &&
                ownerShip->IsPlayer() && leaderShip->IsPlayer())
            {
                unsigned int const ownerGroup = ownerShip->GroupID;
                unsigned int const leaderGroup = leaderShip->GroupID;
                if (ownerGroup == 0 || leaderGroup == 0 || ownerGroup != leaderGroup)
                {
                    m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
                    return BEHAVIOR_UPDATE_ABORTED;
                }
            }
        }

        // GetType returns 0 on success.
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
                // The owner's GetID is called first, then the leader's.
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

    // TryGetLeaderDockTargetID reports a pending leader dock target and copies its id out;
    // nothing reads that copy.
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
        // Every path that does not return clears the latch.
        if (!IsWithinInterceptRangeOfIface(&sys->SelfTarget, watched, 200.0f))
        {
            // Speed squared against 100 (speed 10). Greater-or-equal and unordered clear the
            // latch, so the Goto delegate runs only while the leader is strictly slower. The sum
            // stays on the x87 stack, hence double.
            Vector const vel = watched->GetVelocity();
            double const speedSq = ((double)vel.x * vel.x
                                    + (double)vel.y * vel.y)
                                   + (double)vel.z * vel.z;
            if (speedSq < 100.0)
            {
                if (m_GotoDelegateActive == 0)
                {
                    pub::AI::CDirectiveGotoOp op;
                    op.GotoKind = GOTO_KIND_OBJECT;
                    op.TargetID = (int32_t)watched->GetID();
                    op.ArrivalRange = 100.0f;
                    m_GotoDelegate->OnApplyDirective(&op);
                    m_GotoDelegate->OnEngage();
                    // The original then tests the 1 it just stored; that branch is dead.
                    m_GotoDelegateActive = 1;
                }
                // Same hand-down as IBehaviorManager: the delta time, then OnUpdate.
                // m_GotoDelegate is not null-tested.
                m_GotoDelegate->SetDeltaTime(m_DeltaTime);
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
        m_DockDelegate->SetDeltaTime(m_DeltaTime);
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
        if (order.OrderPending != 0 || m_LeftTradeLane == 0)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }
        m_LeftTradeLane = 0;
        m_InTradeLane = 0;
        runPendingLookup = true;
    }
    else if (order.OrderPending == 0)
    {
        runPendingLookup = true;
    }

    if (!runPendingLookup)
    {
        // The candidate is not null-tested.
        IObjInspect const* const candidate =
            sys->Timers.FindVerifiedObject(&order.DockObjectID);
        float candidateRadius = 0.0f;
        Vector candidateCenter = { 0.0f, 0.0f, 0.0f };
        candidate->GetPhysicalRadius(candidateRadius, candidateCenter);

        bool commitDirectly = (order.MidLane == 1);
        if (!commitDirectly)
        {
            // Refresh the cached physical centre unless this frame already did.
            sys->SelfTarget.RefreshPos();
            // Kept on the x87 stack, so double; ((dz*dz + dx*dx) + dy*dy) in the original's order.
            double const dx = (double)sys->SelfTarget.CachedPos.x - candidateCenter.x;
            double const dy = (double)sys->SelfTarget.CachedPos.y - candidateCenter.y;
            double const dz = (double)sys->SelfTarget.CachedPos.z - candidateCenter.z;
            double const distance = std::sqrt((dz * dz + dx * dx) + dy * dy);
            // ">=-or-unordered" issues the dock directive; commit only strictly inside.
            commitDirectly = (distance < candidateRadius);
        }

        if (commitDirectly)
        {
            // GoTradelane on the owner's IObjAffect base.
            IObjRW* const secondary = sys->Timers.FindVerifiedObject(&order.SecondaryObjectID);
            IObjAffect* const affect = owner;
            int const committed =
                affect->GoTradelane(candidate, secondary,
                                     order.MidLane != 0, order.MaxRange);
            if (committed != 0)
            {
                m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
                return BEHAVIOR_UPDATE_RUNNING;
            }
            m_InTradeLane = 1;
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }

        // m_DockDelegate is not null-tested on this path.
        {
            pub::AI::CDirectiveDockOp op;
            op.DockObjectID = order.DockObjectID;
            op.NextRingID = (int32_t)order.SecondaryObjectID;
            m_DockDelegate->OnApplyDirective(&op);
            // The offset goes into the delegate's m_DestPointOffset.
            Vector const offset = GetRotatedOffset();
            static_cast<CDockBehavior*>(m_DockDelegate)->SetDestPointOffset(offset);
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

    // IsWithinFormationExitTime is called twice on the same path, as in the original; it
    // dispatches a virtual call that may have side effects.
    bool reachedPayload = false;
    if (!rec->FollowerDirectiveGateA() || rec->IsWithinFormationExitTime())
    {
        if (rec->IsWithinFormationExitTime() &&
            sys->PersonalityData.JobParams.ForceAttackFormation != 0)
        {
            reachedPayload = true;
        }
    }

    if (reachedPayload)
    {
        UpdateTickPayload(m_DeltaTime);
    }
    else
    {
        UpdateFollowerSteering();
    }
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    return BEHAVIOR_UPDATE_RUNNING;
}

// Switches on the personality's FormationParams.FormationExitMode, unsigned.
// Retail: 0x062cbcf0
void CBaseFollowerBehavior::UpdateTickPayload(float delta)
{
    SystemManager* const sys = m_SysMgr;
    pub::AI::Personality::FormationUseStruct const& params = sys->PersonalityData.FormationParams;
    switch ((unsigned int)params.FormationExitMode)
    {
    case FORMATION_EXIT_BREAK_AWAY_FROM_CENTER_AFTERBURNER:
        (void)m_Afterburner.Update(delta);
        // falls through into FORMATION_EXIT_BREAK_AWAY_FROM_CENTER
    case FORMATION_EXIT_BREAK_AWAY_FROM_CENTER:
    {
        IObjRW* const leader = WatchedObject(m_LeadWatcher);
        // The cached physical centre.
        sys->SelfTarget.RefreshPos();
        Vector leaderPos{ 0.0f, 0.0f, 0.0f };
        GetIfacePositionOrZero(&leaderPos, leader);
        Vector const away{ sys->SelfTarget.CachedPos.x - leaderPos.x,
                           sys->SelfTarget.CachedPos.y - leaderPos.y,
                           sys->SelfTarget.CachedPos.z - leaderPos.z };
        m_Face.SetDirection(away);
        m_Face.SetTurnThrottle(params.FormationExitTopTurnBreakAwayThrottle);
        (void)m_Face.Update(delta);
        // Move along minus the own forward column.
        Matrix const& ownBasis = sys->SelfTarget.Iface->GetTransform().rotation;
        m_Move.SetDirection(Vector{ -ownBasis.e[0][2], -ownBasis.e[1][2], -ownBasis.e[2][2] });
        (void)m_Move.Update(delta);
        return;
    }
    case FORMATION_EXIT_BRAKE_REVERSE:
    {
        Vector zero{ 0.0f, 0.0f, 0.0f };
        sys->Thrust.SetAxisThrottle(zero);
        (void)sys->Thrust.SetThrottle(-1.0f, THROTTLE_MODE_ENGINE);
        return;
    }
    case FORMATION_EXIT_OUTRUN:
        m_BreakAway.SetRollThrottle(params.FormationExitRollOutrunThrottle);
        m_BreakAway.SetBreakStyle(BREAK_STYLE_OUTRUN);                           // Outrun
        (void)m_BreakAway.Update(delta);
        return;
    default:
        return;
    }
}

// Retail: 0x062cb470
bool CBaseFollowerBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const bound = BindContext(owner, manager, sys);
    if (!bound)
        return bound;

    m_LeadWatcher.Set(nullptr);
    // Each idea gets (m_OwnerContext, m_SysMgr, manager); the results are discarded.
    (void)m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);
    (void)m_MatchThrottle.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_MatchThrottle.SetMatchNudge(true);
    m_MatchThrottle.SetAllowAfterburner(true);
    (void)m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);
    (void)m_BreakAway.SetContext(m_OwnerContext, m_SysMgr, manager);
    (void)m_Afterburner.SetContext(m_OwnerContext, m_SysMgr, manager);
    return bound;
}

// Retail: 0x062cb540
void CBaseFollowerBehavior::OnEngage()
{
    CBehavior::OnEngage();
    m_LeaderLeftSystem = 0;
    m_InTradeLane = 0;
    m_LeftTradeLane = 0;
    m_SysMgr->Thrust.SetStrafeDir(STRAFE_NONE);
    m_SysMgr->Thrust.SetThrustersActive(false);
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
    m_DockDelegateActive = 0;
    m_DockDelegate = m_BehaviorMgr->GetBehaviorDispatchTable()[7];
    m_GotoDelegateActive = 0;
    if (m_SysMgr->SelfTarget.Iface->IsPlayer())
        m_PlayerCatchUp = 1;
    m_GotoDelegate = m_BehaviorMgr->GetBehaviorDispatchTable()[2];
}

// Retail: 0x062cb5e0
void CBaseFollowerBehavior::OnDisengage()
{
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
    CBehavior::OnDisengage();
}

// Unless the dock delegate runs or a lane order is out.
// Retail: 0x062cb6d0
void CBaseFollowerBehavior::PostUpdate()
{
    if (m_DockDelegateActive != 0 || m_InTradeLane != 0)
        return;
    m_MatchThrottle.SyncCruise(m_DeltaTime);
}

// The base CBehavior body with STRAFE_NONE in place of the argument.
// Retail: 0x062cbfc0
void CBaseFollowerBehavior::SlideStrafeBurst(StrafeDir dir)
{
    (void)dir;
    m_SysMgr->Thrust.SetStrafeDir(STRAFE_NONE);
}

// Retail: 0x062cf300
void CBaseFollowerBehavior::OnObjectLeftSystem(unsigned int leftID)
{
    IObjRW* const lead = WatchedObject(m_LeadWatcher);
    if (lead == nullptr)
        return;
    if (lead->GetID() == leftID)
        m_LeadWatcher.Set(nullptr);
}

// Retail: 0x062cbea0
void CBaseFollowerBehavior::OnEvent(BehaviorManagerEvent const* event)
{
    if (m_DockDelegateActive != 0 && m_DockDelegate != nullptr)
        m_DockDelegate->OnEvent(event);
    if (event->EventType != BehaviorManagerEvent::EVENT_TRADELANE)
        return;
    BehaviorTradelaneEvent const* const lane =
        static_cast<BehaviorTradelaneEvent const*>(event->Data);
    IObjRW* const watched = m_SysMgr->FormationLeaders.GetCurrentLeader();
    unsigned int watchedID = 0;
    if (watched != nullptr)
        watchedID = watched->GetID();
    if (lane->EnteringLane == 0 && watchedID == lane->ShipID && lane->ExitRequested != 0)
    {
        bool inLane = false;
        (void)m_OwnerContext->IsUsingTradelane(&inLane);
        if (inLane)
        {
            // The original calls RequestExitTradelane unconditionally, on null when the owner
            // is not a ship (a fault); here it is called only for a ship, as OnDisengage does.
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

    // The own ship left a lane.
    if (m_SysMgr->SelfTarget.Iface->GetID() != lane->ShipID)
        return;
    if (lane->EnteringLane != 0)
        return;
    m_LeftTradeLane = 1;
    if (m_DockDelegateActive != 0)
        return;
    unsigned int zero = 0;
    (void)ObjAffectOf(m_OwnerContext)->RequestCancel(REQUEST_EVENT_TRADELANE, &zero, 0);
}

void CBaseFollowerBehavior::KeepThrottleAndFlyThrough()
{
    m_KeepThrottleOnCommit = 1;
    m_MatchThrottle.SetKeepThrottleOnCommit(true);
    m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
}
