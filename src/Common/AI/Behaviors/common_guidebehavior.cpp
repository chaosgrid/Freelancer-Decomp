// The Guide behavior: an NPC leads the player along a course, flying to each point and waiting
// for the escort to keep up, and reports guide events to the manager's notification callback.
//
// The class is declared in common_guidebehavior.h. It drives the manager's Goto and Follow
// behaviors from the DirectiveGotoOp and DirectiveFollowOp it embeds.
//
// Retail: Common.dll, class GuideBehavior.

#include "AI/Behaviors/common_guidebehavior.h"
#include "AI/Behaviors/common_gotobehavior.h"   // GotoKind
#include "common_pathfind.h" // PathfindManager (IBehaviorManager+0x0C)
#include "common_systemmanager.h" // SystemManager::Targeting / ExternalIface (NotifyManagerGuideEvent)

// ClampedDot3 (FUN_062e1630), GetIfacePositionOrZero (FUN_062e60e0),
// GetInterceptClearanceOfIface (FUN_062e4bb0), GetSignedRadialClearanceToPoint (FUN_062e4ea0).
#include "common_aisteer.h"

#include <cmath>
#include <cstdint>
#include <cstring>

// FUN_062cf230. Embedded ops: m_GotoOp at +0x68, m_FollowOp at +0xd8 (common_pubai.h).
CGuideBehavior::CGuideBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_EscortWatcher()
    , m_GuideRange(0.0f)
    , m_StartFollowing(1)
    , Pad39{}
    , m_EscortMaxClearance(0.0f)
    , m_TetherFarRangeBits(0)
    , m_EscortMinClearance(0.0f)
    , m_GuideDestination{}
    , m_ArrivalRadius(0.0f)
    , m_ProgressDelta(0.0f)
    , m_ApproachAngleRad(0.0f)
    , m_GotoDelegate(nullptr)
    , m_FollowDelegate(nullptr)
    , m_GotoOp()
    , m_FollowOp()
    , m_DestinationWatcher()
    , m_SampleInterval(10.0f)
    , m_SampleElapsed(0.0f)
    , m_LastSampleDistance(0.0f)
    , m_Field110(0.0f)
    , m_ProgressLowThreshold(-10.0f)
    , m_ProgressHighThreshold(10.0f)
    , m_CourseAngleThreshold(0.39269909f)
    , m_EscortFollowing(0)
{
    // Not reproduced: retail then tests m_DestinationWatcher (+0xfc) and set_pointer(nullptr)s it, which
    // is dead because the ctor has just zeroed it.
}

// FUN_062cf360 (scalar deleting FUN_062cf340): m_DestinationWatcher (+0xfc) is cleared before m_EscortWatcher
// (+0x2c); ~Behavior (FUN_062d2080) chains after.
CGuideBehavior::~CGuideBehavior()
{
    m_DestinationWatcher.Set(nullptr);
    m_EscortWatcher.Set(nullptr);
}

// Slot 1, LAB_062cf3e0: jumps to FUN_062d2090.
bool CGuideBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    return BindContext(owner, manager, sys);
}

// Slot 3, LAB_062cf3f0.
void CGuideBehavior::OnEngage()
{
    CBehavior::OnEngage();
    m_GotoDelegate = m_BehaviorMgr->m_BehaviorDispatchTable[2];       // Manager+0x17c (Goto)
    m_FollowDelegate = m_BehaviorMgr->m_BehaviorDispatchTable[17];      // Manager+0x1b8 (Follow)
    (void)m_GotoDelegate->OnApplyDirective(&m_GotoOp);
    m_GotoDelegate->OnEngage();
    (void)m_FollowDelegate->OnApplyDirective(&m_FollowOp);
    // Retail writes the follow behavior's fields directly.
    CBaseFollowerBehavior* const follow = static_cast<CBaseFollowerBehavior*>(m_FollowDelegate);
    follow->m_KeepThrottleOnCommit = 1;
    follow->m_MatchThrottle.SetKeepThrottleOnCommit(true);
    follow->m_Move.SetField44(MOVE_STOP_FLY_THROUGH);
    m_FollowDelegate->OnEngage();
    m_GuideDestination = m_GotoOp.m_Destination;
    m_ArrivalRadius = m_GotoOp.m_ArrivalRange;
    m_SampleElapsed = 0.0f;
    // Summed (x, z, y) and square-rooted in double, rounded once.
    Vector pos{ 0.0f, 0.0f, 0.0f };
    GetIfacePositionOrZero(&pos, WatchedObject(m_EscortWatcher));
    double const dx = (double)pos.x - m_GuideDestination.x;
    double const dy = (double)pos.y - m_GuideDestination.y;
    double const dz = (double)pos.z - m_GuideDestination.z;
    m_EscortFollowing = m_StartFollowing;
    m_ProgressDelta = 0.0f;
    m_ApproachAngleRad = 0.0f;
    m_LastSampleDistance = (float)std::sqrt((dx * dx + dz * dz) + dy * dy);
}

// Slot 4, FUN_062cf4f0.
void CGuideBehavior::OnDisengage()
{
    if (m_GotoDelegate != nullptr)
    {
        m_GotoDelegate->OnDisengage();
        m_GotoDelegate->ReleaseDirectiveTarget();               // FUN_062d21c0
    }
    if (m_FollowDelegate != nullptr)
    {
        m_FollowDelegate->OnDisengage();
        m_FollowDelegate->ReleaseDirectiveTarget();
    }
    CBehavior::OnDisengage();
}

// Slot 5, FUN_062cf530 (argument unread).
int CGuideBehavior::OnEvaluateReadiness(float value)
{
    (void)value;
    if ((m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) != 0)
    {
        IObjRW* const lead = WatchedObject(m_EscortWatcher);
        if (lead != nullptr)
        {
            if (IsWithinInterceptRangeOfIface(&m_SysMgr->m_SelfTarget, lead, m_GuideRange))
                m_Readiness = (m_Disabled != 0) ? 3 : 1;
            else
                m_Readiness = (m_Disabled != 0) ? 3 : 0;
            return m_Readiness;
        }
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GUIDE, 1);
    }
    m_Readiness = (m_Disabled != 0) ? 3 : 2;
    return m_Readiness;
}

// Slot 10, LAB_062cfc70. The argument is a pub::AI::DirectiveGuideOp. The escort is the goto's
// tether object (op+0x68); its follow fields are read straight off the op (+0x8c..+0x98).
bool CGuideBehavior::OnApplyDirective(void* directiveOp)
{
    pub::AI::CDirectiveGuideOp const* const op = static_cast<pub::AI::CDirectiveGuideOp const*>(directiveOp);
    m_GotoDelegate = m_BehaviorMgr->m_BehaviorDispatchTable[2];
    m_FollowDelegate = m_BehaviorMgr->m_BehaviorDispatchTable[17];
    // Whole-object copies (0x1c and 9 dwords), vptr included.
    std::memcpy(static_cast<void*>(&m_GotoOp), &op->m_GotoParams, sizeof(m_GotoOp));
    std::memcpy(static_cast<void*>(&m_FollowOp), &op->m_FollowParams, sizeof(m_FollowOp));
    bool result = true;
    // m_DestinationWatcher = the object the copied m_GotoOp's TargetId names (FUN_062e74a0).
    IObjRW* const gotoTarget = m_SysMgr->m_Timers.FindVerifiedObject(
        reinterpret_cast<unsigned const*>(&m_GotoOp.m_TargetID));
    m_DestinationWatcher.Set(gotoTarget != nullptr ? static_cast<CWatchable const*>(gotoTarget) : nullptr);
    m_SampleInterval = op->m_SampleInterval;
    m_CourseAngleThreshold = op->m_CourseAngleThreshold;
    m_Field110 = (float)op->m_FieldAC;                    // int -> float (FILD)
    m_ProgressHighThreshold = op->m_ProgressHighThreshold;
    m_ProgressLowThreshold = op->m_ProgressLowThreshold;
    if (op->m_GotoParams.m_TetherObjectID != 0)
    {
        IObjRW* const escort = m_SysMgr->m_Timers.FindVerifiedObject(&op->m_GotoParams.m_TetherObjectID);
        m_EscortWatcher.Set(escort != nullptr ? static_cast<CWatchable const*>(escort) : nullptr);
        if (WatchedObject(m_EscortWatcher) != nullptr)
        {
            m_EscortMaxClearance = op->m_GotoParams.m_TetherNearRange;
            m_TetherFarRangeBits = *reinterpret_cast<unsigned const*>(&op->m_GotoParams.m_TetherFarRange);
            // A positive |m_FollowOffset| gives len + 100.0f (DAT_0639fb58), rounded once;
            // otherwise m_FollowDistance.
            pub::AI::CDirectiveFollowOp const& follow = op->m_FollowParams;
            double const len = std::sqrt(((double)follow.m_FollowOffsetX * follow.m_FollowOffsetX
                                          + (double)follow.m_FollowOffsetY * follow.m_FollowOffsetY)
                                         + (double)follow.m_FollowOffsetZ * follow.m_FollowOffsetZ);
            if (len > 0.0)
                m_EscortMinClearance = (float)(len + 100.0);
            else
                m_EscortMinClearance = follow.m_FollowDistance;
            if (!m_GotoDelegate->OnApplyDirective(&m_GotoOp))
                result = false;
            if (!m_FollowDelegate->OnApplyDirective(&m_FollowOp))
                result = false;
        }
        else
        {
            result = false;
        }
    }
    m_GuideRange = op->m_GuideRange;
    m_StartFollowing = op->m_StartFollowing;
    m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) | (result ? (unsigned)BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED : 0));
    return result;
}

// Slot 21, LAB_062cf300.
void CGuideBehavior::OnObjectLeftSystem(void* arg)
{
    unsigned int const leftID = (unsigned int)reinterpret_cast<uintptr_t>(arg);
    IObjRW* const lead = WatchedObject(m_EscortWatcher);
    if (lead == nullptr)
        return;
    if (lead->GetID() == leftID)
        m_EscortWatcher.Set(nullptr);
}

// Slot 24, LAB_062cf2f0.
IObjRW const* CGuideBehavior::GetTarget()
{
    return WatchedObject(m_EscortWatcher);
}

// ===========================================================================
// Slot 7 Update() (LAB_062cf5f0) and its notification path NotifyManagerGuideEvent
// (FUN_062d2a70). The layout and per-step reasoning are in common_guidebehavior.h.
// ===========================================================================

// FUN_062d2a70. All four callers are in Update(); the receiver is the IBehaviorManager.
bool CGuideBehavior::NotifyManagerGuideEvent(IBehaviorManager* behaviorMgr, unsigned selfID, unsigned watchedID,
                                           int eventCode, float clearance, Vector const* point)
{
    // Only while attacking (+0x1434) and Guide (0xe) is the current behavior.
    if (behaviorMgr->m_Sys->m_Targeting.m_AttackState == CTargetManager::ATTACK_STATE_ENGAGED || behaviorMgr->m_CurrentBehaviorIndex != BEHAVIOR_GUIDE)
        return false;

    // m_ContentCbPtr (+0x110) slot 2.
    if (behaviorMgr->m_ContentCbPtr != nullptr)
    {
        behaviorMgr->m_ContentCbPtr->LeadObjectEvent(
            selfID, watchedID, (pub::AI::CContentCallback::LeadProgressType)eventCode, clearance, *point);
        return true;
    }

    // Retail still calls is_player() for effect before returning false.
    (void)behaviorMgr->m_Sys->m_SelfTarget.m_Iface->IsPlayer();
    return false;
}

// Shared body of Update()'s eight guide-event sites; only the event code differs.
void CGuideBehavior::FireGuideEvent(IObjRW* watched, AITarget* navElem, int eventCode,
                                   float clearance)
{
    unsigned const selfID = navElem->m_Iface->GetID();   // fetched first
    unsigned const watchedID = watched->GetID();
    NotifyManagerGuideEvent(m_BehaviorMgr, selfID, watchedID, eventCode, clearance, &m_GuideDestination);
}

int CGuideBehavior::Update()
{
    // ---- entry guards ----
    IObjRW* const objA = WatchedObject(m_EscortWatcher);
    if (objA == nullptr)
    {
        // Only this exit clears the flag bit.
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }
    if (m_OwnerContext == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }
    // Retail re-reads m_EscortWatcher and repeats both tests here; nothing in between can change it.

    AITarget* const navElem = &m_SysMgr->m_SelfTarget;

    // ---- refresh the guide destination point ----
    int const gotoMode = m_GotoOp.m_GotoKind;
    if (gotoMode == GOTO_KIND_OBJECT)
    {
        IObjRW* const objB = WatchedObject(m_DestinationWatcher);
        if (objB == nullptr)
        {
            m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
            m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GUIDE, 1);
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return BEHAVIOR_UPDATE_FINISHED;
        }
        // Retail re-tests the mode here (062cf66d), which is always zero: dead, not reproduced.
        Vector watchedBPos;
        GetIfacePositionOrZero(&watchedBPos, objB);
        m_GuideDestination = watchedBPos;
    }
    else if (gotoMode == GOTO_KIND_POINT)
    {
        m_GuideDestination = m_GotoOp.m_Destination;
    }
    // Any other mode keeps last tick's destination.

    m_ArrivalRadius = m_GotoOp.m_ArrivalRange;

    // ---- this tick's three steering measurements, each rounded to float ----
    Vector watchedAPos;
    GetIfacePositionOrZero(&watchedAPos, objA);
    float const clearance = (float)GetInterceptClearanceOfIface(navElem, objA);            // FUN_062e4bb0
    float const radialClearance = (float)GetSignedRadialClearanceToPoint(navElem, m_GuideDestination); // FUN_062e4ea0
    float const dist = (float)Distance3(&watchedAPos, &m_GuideDestination);                 // FUN_062e4f20

    // Both flags gate the event table further down.
    bool const insideRadial = (dist < radialClearance);
    bool leaderIsSelf = false;

    // ---- is the escorted object formed up on me? ----
    if (objA->GetBehaviorID() == BEHAVIOR_FORMATION)
    {
        IObjRW* leader = nullptr;
        objA->GetFormationLeader(leader);
        if (leader != nullptr)
        {
            unsigned const navSelfID = navElem->m_Iface->GetID();
            if (leader->GetID() == navSelfID)
            {
                m_EscortFollowing = 0;
                leaderIsSelf = true;
            }
        }
    }

    // ---- ... or listed among my own formation followers ----
    if (m_SysMgr->m_FormationLeaders.IsIDAmongOwnerFormationFollowers(
            objA->GetID())) // FUN_062ec520
    {
        m_EscortFollowing = 0;
    }

    // ---- sample the escort's progress, at most once per m_SampleInterval ----
    bool sampled = false;
    if (m_SampleElapsed > m_SampleInterval)
    {
        m_ProgressDelta = m_LastSampleDistance - dist;
        m_SampleElapsed = 0.0f;

        // From the escorted ship's own position to the guide point.
        Vector delta;
        delta.x = m_GuideDestination.x - watchedAPos.x;
        delta.y = m_GuideDestination.y - watchedAPos.y;
        delta.z = m_GuideDestination.z - watchedAPos.z;

        Matrix const& rotation = objA->GetTransform().rotation;
        Vector negForward;
        negForward.x = -rotation.e[0][2];
        negForward.y = -rotation.e[1][2];
        negForward.z = -rotation.e[2][2];

        // VecNormalize3's port takes (Src, Out); retail pushes (Out, Src).
        Vector normDelta;
        VecNormalize3(&delta, &normDelta);                                // FUN_062e1680
        m_ApproachAngleRad = std::acos(ClampedDot3(negForward, normDelta));          // FUN_062e1630

        m_LastSampleDistance = dist;
        sampled = true;
    }
    else
    {
        m_SampleElapsed = m_SampleElapsed + m_DeltaTime;
    }

    bool skipRadialTermination = false;

    if (m_EscortFollowing != 0)
    {
        // ---- event table for the "escort is following me" state ----
        if (sampled)
        {
            if (m_ProgressDelta < m_ProgressLowThreshold)
            {
                if (!insideRadial)
                    FireGuideEvent(objA, navElem, pub::AI::CContentCallback::LEAD_FOLLOW_NEG, clearance);
                m_EscortFollowing = 0; // whether or not the event fired
            }
            else if (m_ProgressDelta > m_ProgressHighThreshold)
            {
                if (m_ApproachAngleRad > m_CourseAngleThreshold)
                {
                    if (!insideRadial)
                        FireGuideEvent(objA, navElem, pub::AI::CContentCallback::LEAD_FOLLOW_POS_APP_OFF, clearance);
                    m_EscortFollowing = 0;
                }
                else
                {
                    // The one arm that neither checks bInsideRadial nor clears m_EscortFollowing.
                    FireGuideEvent(objA, navElem, pub::AI::CContentCallback::LEAD_FOLLOW_POS, clearance);
                }
            }
            else if (clearance < m_EscortMinClearance)
            {
                if (!insideRadial)
                    FireGuideEvent(objA, navElem, pub::AI::CContentCallback::LEAD_FOLLOW_FLAT, clearance);
                m_EscortFollowing = 0;
            }
        }

        // ---- hand the flying to the right sibling ----
        if (m_EscortFollowing != 0)
        {
            // Still following. Retail discards the slot-7 result here (the mirror branch below
            // tests it against 2).
            m_FollowDelegate->m_DeltaTime = m_DeltaTime;
            m_FollowDelegate->OnUpdate();
        }
        else
        {
            // Transition to leading.
            m_FollowDelegate->OnDisengage();
            m_GotoDelegate->OnApplyDirective(&m_GotoOp);
            m_GotoDelegate->OnEngage();
        }
    }
    else
    {
        // ---- event table for the "escort is not following me" state ----
        if (sampled)
        {
            if (leaderIsSelf)
            {
                FireGuideEvent(objA, navElem, pub::AI::CContentCallback::LEAD_SELF, clearance);
            }
            else if (m_ProgressDelta < m_ProgressLowThreshold && !insideRadial)
            {
                FireGuideEvent(objA, navElem, pub::AI::CContentCallback::LEAD_GOTO_NEG, clearance);
            }
            else
            {
                // Retail evaluates both compares up front and reads the Clearance one twice:
                // once as "less" (TEST AH,0x5) and once as C0 alone (TEST AH,0x1, also set on
                // unordered).
                bool const farAhead = (m_ProgressDelta > m_ProgressHighThreshold);
                bool const insideField3c = (clearance < m_EscortMaxClearance);
                bool const field3CC0 = !(clearance >= m_EscortMaxClearance);

                if (farAhead)
                {
                    if (insideField3c)
                    {
                        // Unordered skips the event.
                        if (m_ApproachAngleRad <= m_CourseAngleThreshold)
                        {
                            FireGuideEvent(objA, navElem, pub::AI::CContentCallback::LEAD_GOTO_POS, clearance);
                            m_EscortFollowing = 1;
                        }
                    }
                    else if (insideRadial)
                    {
                        FireGuideEvent(objA, navElem, pub::AI::CContentCallback::LEAD_SELF, clearance);
                    }
                }
                else if (!field3CC0 && !insideRadial)
                {
                    FireGuideEvent(objA, navElem, pub::AI::CContentCallback::LEAD_GOTO_FLAT, clearance);
                    m_EscortFollowing = 1;
                }
            }
        }

        // ---- hand the flying to the right sibling ----
        if (m_EscortFollowing != 0)
        {
            // Transition to following.
            m_GotoDelegate->OnDisengage();
            m_FollowDelegate->OnApplyDirective(&m_FollowOp);
            m_FollowDelegate->OnEngage();
        }
        else
        {
            // Still leading: tick m_GotoDelegate. A result of 2 skips the radial termination test.
            m_GotoDelegate->m_DeltaTime = m_DeltaTime;
            if (m_GotoDelegate->OnUpdate() == BEHAVIOR_UPDATE_FINISHED)
                skipRadialTermination = true;
        }
    }

    // ---- is the directive still running? ----
    // Both tests compare the unrounded return and keep going on greater OR unordered, hence
    // `!(a <= b)`.
    if (!skipRadialTermination)
    {
        if (!(GetSignedRadialClearanceToPoint(navElem, m_GuideDestination) <= m_ArrivalRadius))
        {
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return BEHAVIOR_UPDATE_RUNNING;
        }
    }
    if (!(GetInterceptClearanceOfIface(navElem, objA) <= m_GotoOp.m_TetherNearRange))
    {
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return BEHAVIOR_UPDATE_RUNNING;
    }

    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GUIDE, 0);
    m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
    return BEHAVIOR_UPDATE_FINISHED;
}
