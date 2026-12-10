// The Flee behavior: breaks off combat and runs, either to a destination or to a dock, and
// answers whether the ship should flee at all.
//
// The class is declared in FleeBehavior.h. OnEvaluateReadiness decides from the ship's
// health and shield and from the formation leader's state; the flight itself is delegated to
// the Goto, Dock and Formation behaviors of the same manager.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FleeBehavior.

#include "FleeBehavior.h"
#include "DockBehavior.h"
#include "GotoBehavior.h"
#include "Common/AISteer.h"
#include "Common/SystemManager.h"
#include "DACOM/DACOM.h"

#include <cstdio>

using pub::AI::CContentCallback;

// Helpers local to this file.
namespace
{
// How far along X the fallback flee point lies from the ship.
float const FLEE_DESTINATION_OFFSET_X = 10000.0f;

// The format strings of the dead diagnostics (formatted into a stack buffer and never read).
char const* const g_PerformUninitialized =
    "FleeBehavior::Perform() running uninitialized flee_type. Quitting behavior. Ship id: %d (decimal)";
char const* const g_DeactivateUninitialized =
    "FleeBehavior::deactivate() running uninitialized flee_type. Quitting behavior. Ship id: %d (decimal)";

// OnEvaluateReadiness's hostile-power-ratio thresholds, indexed by
// JobParams.FleeSceneThreatStyle; 0.5f for any other value.
float FleeHostileRatioThreshold(int level)
{
    switch (level)
    {
    case pub::AI::Personality::TOUGHNESS_EASIEST: return 0.15f;
    case pub::AI::Personality::TOUGHNESS_EASY: return 0.35f;
    case pub::AI::Personality::TOUGHNESS_EQUAL: return 0.65f;
    case pub::AI::Personality::TOUGHNESS_HARD: return 0.85f;
    case pub::AI::Personality::TOUGHNESS_HARDEST: return 1.0f;
    default: return 0.5f;
    }
}
} // namespace

// The original leaves the three delegates and m_HasSavedDirective unset (OnEngage, OnDisengage,
// OnEvaluateReadiness and OnEvent load the delegates before anything reads them); here they
// start at zero.
// Retail: 0x062c7020
CFleeBehavior::CFleeBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_FleeActive(0)
    , m_FleeReason(CContentCallback::FLEE_REASON_OTHER)
    , m_FleeDestType(CContentCallback::FLEE_DEST_NONE)
    , m_FollowFleeingTarget(0)
    , m_GotoDelegate(nullptr)
    , m_DockDelegate(nullptr)
    , m_FormationDelegate(nullptr)
    , m_HasSavedDirective(0)
    , m_GotoOp()
    , m_DockOp()
{
}

// Retail: 0x062c7090
CFleeBehavior::~CFleeBehavior()
{
}

// Retail: 0x062cf3e0
bool CFleeBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    return BindContext(owner, manager, sys);
}

// The three delegate loads OnEngage, OnDisengage, OnEvaluateReadiness and OnEvent begin with.
void CFleeBehavior::RefreshDelegates()
{
    m_GotoDelegate = m_BehaviorMgr->GetBehaviorDispatchTable()[2];
    m_DockDelegate = m_BehaviorMgr->GetBehaviorDispatchTable()[7];
    m_FormationDelegate = m_BehaviorMgr->GetBehaviorDispatchTable()[10];
}

// ============================================================================
// ============================================================================
// Retail: 0x062c70b0
int CFleeBehavior::OnEvaluateReadiness(float unused)
{
    (void)unused;
    SystemManager* const sys = m_SysMgr;
    pub::AI::Personality::JobStruct const& job = sys->PersonalityData.JobParams;

    // BEHAVIOR_READINESS_NOT_READY is the "do not flee" answer.
    m_FollowFleeingTarget = 0;
    BehaviorReadiness result = BEHAVIOR_READINESS_NOT_READY;
    if (job.FleeWhenLeaderFleesStyle != 0)
    {
        IObjRW* const watched = sys->FormationLeaders.GetCurrentLeader();
        if (watched != nullptr)
        {
            // The leader's own manager runs BEHAVIOR_FLEE: the leader is fleeing.
            IBehaviorManager* const targetMgr = GetBehaviorManager(watched);
            if (targetMgr->GetCurrentBehaviorIndex() == BEHAVIOR_FLEE)
            {
                m_FollowFleeingTarget = 1;
                m_FleeActive = 1;
                m_FleeReason = CContentCallback::FLEE_REASON_LEADER_FLEEING;
            }
        }
    }

    // A flee already running answers BEHAVIOR_READINESS_SELECT, or BEHAVIOR_READINESS_DISABLED
    // with m_Disabled set.
    if (m_FleeActive != 0)
    {
        if (m_Disabled != 0)
        {
            m_Readiness = BEHAVIOR_READINESS_DISABLED;
            return BEHAVIOR_READINESS_DISABLED;
        }
        m_Readiness = BEHAVIOR_READINESS_SELECT;
        return BEHAVIOR_READINESS_SELECT;
    }

    RefreshDelegates();

    // The own ship's shield; as in the original, the call goes through the owner object even
    // when it is null.
    float shieldCur = 0.0f;
    float shieldMax = 0.0f;
    bool shieldActive = false;
    {
        IObjRW* const object = sys->OwnerObject();
        (void)object->GetShieldStatus(shieldCur, shieldMax, shieldActive);
    }

    // GetStatus is called twice, as in the original; the ratio reads the hit points from the
    // first call and the maximum from the second.
    float hitPtsA = 0.0f;
    float maxHitPtsA = 0.0f;
    float hitPtsB = 0.0f;
    float maxHitPtsB = 0.0f;
    IObjInspect const* const external = sys->SelfTarget.Iface;
    (void)external->GetStatus(hitPtsA, maxHitPtsA);
    (void)external->GetStatus(hitPtsB, maxHitPtsB);

    // Strictly below FleeWhenHullDamagedPercent; unordered does not flee.
    bool flee = false;
    {
        double const ratio = ((double)hitPtsA + (double)shieldCur) /
                             ((double)maxHitPtsB + (double)shieldMax);
        if (ratio < (double)job.FleeWhenHullDamagedPercent)
        {
            flee = true;
            m_FleeReason = CContentCallback::FLEE_REASON_DAMAGED;
        }
    }

    // The target manager's aggression ratio strictly above the per-level threshold.
    if ((double)sys->Targeting.GetAggressionRatio() >
        (double)FleeHostileRatioThreshold(job.FleeSceneThreatStyle))
    {
        flee = true;
        m_FleeReason = CContentCallback::FLEE_REASON_TOUGH;
    }

    // With FleeNoWeaponsStyle, no ready weapon forces the flee.
    if (job.FleeNoWeaponsStyle != 0 && !sys->GunGroups.HasReadyWeaponSlot())
    {
        m_FleeReason = CContentCallback::FLEE_REASON_NO_WEAPONS;
        result = BEHAVIOR_READINESS_SELECT;
    }
    else if (flee)
    {
        result = BEHAVIOR_READINESS_SELECT;
    }

    if (m_Disabled != 0)
    {
        m_Readiness = BEHAVIOR_READINESS_DISABLED;
        return BEHAVIOR_READINESS_DISABLED;
    }
    m_Readiness = result;
    return result;
}

// ============================================================================
// m_SysMgr, SelfTarget.Iface and the delegates are not null-tested.
// ============================================================================
// Retail: 0x062c72c0
int CFleeBehavior::Perform()
{
    SystemManager* const sys = m_SysMgr;

    if (m_FleeActive == 0)
    {
        m_FleeActive = 1;

        // The original seeds only radius (500.0f) and leaves the other out-params unset; here
        // they start at zero.
        CContentCallback::FleeDestinationType type =
            CContentCallback::FLEE_DEST_NONE;
        Vector destination = { 0.0f, 0.0f, 0.0f };
        Uint destinationID = 0;
        float radius = 500.0f;
        Uint const ownerID = sys->SelfTarget.Iface->GetID();
        if (!m_BehaviorMgr->RequestFleeDestination(
                ownerID, (CContentCallback::FleeReason)m_FleeReason,
                type, destination, destinationID, radius))
        {
            // Fallback: FLEE_DEST_POINT, the cached position pushed 10000 along X only.
            type = CContentCallback::FLEE_DEST_POINT;
            sys->SelfTarget.RefreshPos();
            destination.x = sys->SelfTarget.CachedPos.x + FLEE_DESTINATION_OFFSET_X;
            destination.y = sys->SelfTarget.CachedPos.y;
            destination.z = sys->SelfTarget.CachedPos.z;
            radius = 500.0f;
        }

        m_FleeDestType = (int)type;
        if (m_FleeDestType == CContentCallback::FLEE_DEST_DOCK)
        {
            // Save the dock delegate's current op when it is the active directive.
            pub::AI::CDirectiveDockOp op;
            op.DockObjectID = destinationID;
            m_HasSavedDirective = 0;
            IDirectiveInfo const* const current = m_BehaviorMgr->GetCurrentDirective();
            if (current != nullptr &&
                current->GetBehaviorID() == BEHAVIOR_DOCK)
            {
                if (static_cast<CDockBehavior*>(m_DockDelegate)->CopyDockOp(&m_DockOp))
                    m_HasSavedDirective = 1;
            }
            m_DockDelegate->OnApplyDirective(&op);
            m_DockDelegate->OnEngage();
        }
        else if (m_FleeDestType == CContentCallback::FLEE_DEST_OBJECT || m_FleeDestType == CContentCallback::FLEE_DEST_POINT)
        {
            pub::AI::CDirectiveGotoOp op;
            if (m_FleeDestType == CContentCallback::FLEE_DEST_POINT)
            {
                op.GotoKind = GOTO_KIND_POINT;
                op.Destination = destination;
            }
            else
            {
                op.GotoKind = GOTO_KIND_OBJECT;
                op.TargetID = (int32_t)destinationID;
            }
            op.ArrivalRange = radius;
            m_HasSavedDirective = 0;
            IDirectiveInfo const* const current = m_BehaviorMgr->GetCurrentDirective();
            if (current != nullptr &&
                current->GetBehaviorID() == BEHAVIOR_GOTO)
            {
                if (static_cast<CGotoBehavior*>(m_GotoDelegate)->CopyGotoOp(&m_GotoOp))
                    m_HasSavedDirective = 1;
            }
            m_GotoDelegate->OnApplyDirective(&op);
            m_GotoDelegate->OnEngage();
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                  "E:\\FL\\Scratch\\Source\\Common\\Ai\\BehaviorClasses.cpp", 0x453,
                  "FleeBehavior::perform() has uninitialized flee type from callback. Come get Joel W");
        }

        if (m_FleeActive == 0)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return BEHAVIOR_UPDATE_RUNNING;
        }
    }

    if (m_FollowFleeingTarget != 0)
    {
        m_FormationDelegate->OnEngage();
        m_FormationDelegate->SetDeltaTime(m_DeltaTime);
        (void)m_FormationDelegate->OnUpdate();
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return BEHAVIOR_UPDATE_RUNNING;
    }

    // FLEE_DEST_OBJECT and FLEE_DEST_POINT drive m_GotoDelegate, FLEE_DEST_DOCK m_DockDelegate,
    // unguarded.
    if (m_FleeDestType == CContentCallback::FLEE_DEST_OBJECT || m_FleeDestType == CContentCallback::FLEE_DEST_DOCK || m_FleeDestType == CContentCallback::FLEE_DEST_POINT)
    {
        CBehavior* const delegate = (m_FleeDestType == CContentCallback::FLEE_DEST_DOCK) ? m_DockDelegate : m_GotoDelegate;
        delegate->SetDeltaTime(m_DeltaTime);
        int const childResult = delegate->OnUpdate();
        if (childResult != BEHAVIOR_UPDATE_FINISHED && childResult != BEHAVIOR_UPDATE_ABORTED)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return BEHAVIOR_UPDATE_RUNNING;
        }
    }
    else
    {
        // As in the original, the message goes into a stack buffer that is never read; then the
        // flee finishes.
        char buffer[0xf4];
        std::sprintf(buffer, g_PerformUninitialized, sys->SelfTarget.Iface->GetID());
    }

    m_FleeActive = 0;
    m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_FLEE, pub::AI::DIRECTIVE_RESULT_COMPLETED);
    m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
    return BEHAVIOR_UPDATE_FINISHED;
}

// ============================================================================
// ============================================================================
// Retail: 0x062c7570
void CFleeBehavior::OnEngage()
{
    RefreshDelegates();
    if (m_FleeActive == 0)
        return;
    if (m_FollowFleeingTarget != 0)
    {
        m_FormationDelegate->OnEngage();
        return;
    }
    if (m_FleeDestType == CContentCallback::FLEE_DEST_OBJECT || m_FleeDestType == CContentCallback::FLEE_DEST_POINT)
    {
        m_GotoDelegate->OnEngage();
        return;
    }
    if (m_FleeDestType == CContentCallback::FLEE_DEST_DOCK)
    {
        m_DockDelegate->OnEngage();
        return;
    }
    // As in the original, the "deactivate()" message goes into a stack buffer that is never
    // read.
    SystemManager* const sys = m_SysMgr;
    char buffer[0x100];
    std::sprintf(buffer, g_DeactivateUninitialized, sys->SelfTarget.Iface->GetID());
}

// ============================================================================
// Restores the delegate's saved op when it is still the active directive.
// ============================================================================
// Retail: 0x062c7610
void CFleeBehavior::OnDisengage()
{
    RefreshDelegates();
    if (m_FollowFleeingTarget != 0)
    {
        m_FormationDelegate->OnDisengage();
        return;
    }
    if (m_FleeDestType == CContentCallback::FLEE_DEST_OBJECT || m_FleeDestType == CContentCallback::FLEE_DEST_POINT)
    {
        if (m_GotoDelegate == nullptr)
            return;
        m_GotoDelegate->OnDisengage();
        IDirectiveInfo const* const current = m_BehaviorMgr->GetCurrentDirective();
        if (current != nullptr &&
            current->GetBehaviorID() == BEHAVIOR_GOTO &&
            m_HasSavedDirective != 0)
        {
            m_GotoDelegate->OnApplyDirective(&m_GotoOp);
        }
        return;
    }
    if (m_FleeDestType == CContentCallback::FLEE_DEST_DOCK)
    {
        if (m_DockDelegate == nullptr)
            return;
        m_DockDelegate->OnDisengage();
        m_DockDelegate->ReleaseDirectiveTarget();
        IDirectiveInfo const* const current = m_BehaviorMgr->GetCurrentDirective();
        if (current != nullptr &&
            current->GetBehaviorID() == BEHAVIOR_DOCK &&
            m_HasSavedDirective != 0)
        {
            m_DockDelegate->OnApplyDirective(&m_DockOp);
        }
        return;
    }
    // Formatted into a never-read buffer, as in the original.
    SystemManager* const sys = m_SysMgr;
    char buffer[0x100];
    std::sprintf(buffer, g_DeactivateUninitialized, sys->SelfTarget.Iface->GetID());
}

// ============================================================================
// ============================================================================
// Retail: 0x062c7710
void CFleeBehavior::OnEvent(BehaviorManagerEvent const* event)
{
    RefreshDelegates();
    if (m_FollowFleeingTarget != 0)
    {
        if (m_FormationDelegate != nullptr)
            m_FormationDelegate->OnEvent(event);
        return;
    }
    if (m_FleeDestType == CContentCallback::FLEE_DEST_OBJECT || m_FleeDestType == CContentCallback::FLEE_DEST_POINT)
    {
        if (m_GotoDelegate != nullptr)
            m_GotoDelegate->OnEvent(event);
        return;
    }
    if (m_FleeDestType == CContentCallback::FLEE_DEST_DOCK)
    {
        if (m_DockDelegate != nullptr)
            m_DockDelegate->OnEvent(event);
        return;
    }
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
          "E:\\FL\\Scratch\\Source\\Common\\Ai\\BehaviorClasses.cpp", 0x504,
          "FleeBehavior::event_handler() has failed because of uninitialized values. Come get Joel W");
}
