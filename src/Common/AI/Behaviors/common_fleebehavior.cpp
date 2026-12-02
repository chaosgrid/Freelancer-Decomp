// The Flee behavior: breaks off combat and runs, either to a destination or to a dock, and
// answers whether the ship should flee at all.
//
// The class is declared in common_fleebehavior.h. OnEvaluateReadiness decides from the ship's
// health and shield and from the formation leader's state; the flight itself is delegated to
// the Goto, Dock and Formation behaviors of the same manager.
//
// Retail: Common.dll, class FleeBehavior (Common\Ai\BehaviorClasses.cpp).

#include "AI/Behaviors/common_fleebehavior.h"
#include "AI/Behaviors/common_dockbehavior.h"     // DockBehavior::CopyDockOp (FUN_062c3590)
#include "AI/Behaviors/common_gotobehavior.h"     // GotoBehavior::CopyGotoOp (FUN_062fe940)
#include "common_aisteer.h"          // HasReadyWeaponSlot (FUN_062eb910)
#include "common_systemmanager.h"    // SystemManager
#include "dacom.h"                   // FDUMP

#include <cstdio>   // std::sprintf -- the dead diagnostics retail formats into stack buffers

// FleeBehavior; see common_fleebehavior.h.

using pub::AI::CContentCallback;

// FUN_062ecaf0 is FormationLeaderState::GetCurrentLeader: the follow / formation leader
// watched at SystemManager+0x1364, or 0.
namespace
{
// DAT_0639f7a4: 00 40 1c 46 == 10000.0f. Ghidra merges its last byte into the string that
// follows ("FFleeBehavior::deactivate()..."); the string itself starts at 0639f7a8.
float const FLEE_DESTINATION_OFFSET_X = 10000.0f;

// The format strings of retail's dead diagnostics (formatted into a stack buffer and never
// read): 0639f6b8 and 0639f7a8.
char const* const g_PerformUninitialized =
    "FleeBehavior::Perform() running uninitialized flee_type. Quitting behavior. Ship id: %d (decimal)";
char const* const g_DeactivateUninitialized =
    "FleeBehavior::deactivate() running uninitialized flee_type. Quitting behavior. Ship id: %d (decimal)";

// OnEvaluateReadiness's hostile-power-ratio thresholds, indexed by
// m_JobParams.fleeSceneThreatStyle (0..4), default 0.5f: DAT_0639e0e0, DAT_0639e0dc,
// DAT_0639e0d8, DAT_0639e0d4, DAT_0639a1d0, DAT_0639c13c.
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
}

// FUN_062c7020: FUN_062d2020(TypeId), DirectiveGotoOp ctor on +0x4c, DirectiveDockOp ctor on
// +0xbc, +0x2c/+0x38/+0x34 = 0, +0x30 = 4. Retail leaves +0x3c..+0x48 unwritten (slots
// 3/4/5/22 write the delegate pointers before anything reads them); the port zeroes them.
CFleeBehavior::CFleeBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_FleeActive(0)
    , Pad2d{}
    , m_FleeReason(CContentCallback::FLEE_REASON_OTHER)
    , m_FleeDestType(CContentCallback::FLEE_DEST_NONE)
    , m_FollowFleeingTarget(0)
    , Pad39{}
    , m_GotoDelegate(nullptr)
    , m_DockDelegate(nullptr)
    , m_FormationDelegate(nullptr)
    , m_HasSavedDirective(0)
    , Pad49{}
    , m_GotoOp()
    , m_DockOp()
{
}

// Slot 0 is FUN_062c7090, the scalar-deleting dtor ICF-shared by seven behavior vtables.
CFleeBehavior::~CFleeBehavior()
{
}

// Slot 1, LAB_062cf3e0: `JMP FUN_062d2090`.
bool CFleeBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    return BindContext(owner, manager, sys);
}

// The three loads slots 3/4/5/22 each open with (inlined in retail).
void CFleeBehavior::RefreshDelegates()
{
    m_GotoDelegate = m_BehaviorMgr->m_BehaviorDispatchTable[2];    // +0x17c
    m_DockDelegate = m_BehaviorMgr->m_BehaviorDispatchTable[7];    // +0x190
    m_FormationDelegate = m_BehaviorMgr->m_BehaviorDispatchTable[10];   // +0x19c
}

// ============================================================================
// Slot 5, LAB_062c70b0.
// ============================================================================
int CFleeBehavior::OnEvaluateReadiness(float unused)
{
    (void)unused;
    SystemManager* const sys = m_SysMgr;
    pub::AI::Personality::JobStruct const& job = sys->m_PersonalityData.m_JobParams;

    // 2 is the "do not flee" answer.
    m_FollowFleeingTarget = 0;
    int result = 2;
    if (job.fleeWhenLeaderFleesStyle != 0)                                  // Sys+0x1950
    {
        IObjRW* const watched = sys->m_FormationLeaders.GetCurrentLeader();   // FUN_062ecaf0
        if (watched != nullptr)
        {
            // GetBehaviorManager(obj)->m_CurrentBehaviorIndex == 4: the target is fleeing.
            IBehaviorManager* const targetMgr = GetBehaviorManager(watched);
            if (targetMgr->m_CurrentBehaviorIndex == BEHAVIOR_FLEE)
            {
                m_FollowFleeingTarget = 1;
                m_FleeActive = 1;
                m_FleeReason = CContentCallback::FLEE_REASON_LEADER_FLEEING;
            }
        }
    }

    // A flee already running answers 3 (with +0x29) or 0.
    if (m_FleeActive != 0)
    {
        if (m_Disabled != 0)
        {
            m_Readiness = 3;
            return 3;
        }
        m_Readiness = 0;
        return 0;
    }

    RefreshDelegates();

    // The own ship's shield (SystemManager's watcher at +0x08); retail calls through the
    // receiver even when it is null.
    float shieldCur = 0.0f;
    float shieldMax = 0.0f;
    bool shieldActive = false;
    {
        IObjRW* const object = WatchedObject(sys->m_Watcher);
        (void)object->GetShieldStatus(shieldCur, shieldMax, shieldActive);
    }

    // Retail calls get_status twice; the ratio reads HitPts from the first call and MaxHitPts
    // from the second.
    float hitPtsA = 0.0f;
    float maxHitPtsA = 0.0f;
    float hitPtsB = 0.0f;
    float maxHitPtsB = 0.0f;
    IObjInspect const* const external = sys->m_SelfTarget.m_Iface;
    (void)external->GetStatus(hitPtsA, maxHitPtsA);
    (void)external->GetStatus(hitPtsB, maxHitPtsB);

    // Strictly below fleeWhenHullDamagedPercent (Sys+0x194c); unordered does not flee.
    bool flee = false;
    {
        double const ratio = ((double)hitPtsA + (double)shieldCur) /
                             ((double)maxHitPtsB + (double)shieldMax);
        if (ratio < (double)job.fleeWhenHullDamagedPercent)
        {
            flee = true;
            m_FleeReason = CContentCallback::FLEE_REASON_DAMAGED;
        }
    }

    // Targeting.m_AggressionRatio (Sys+0x1438) strictly above the per-level threshold.
    if ((double)sys->m_Targeting.m_AggressionRatio >
        (double)FleeHostileRatioThreshold(job.fleeSceneThreatStyle))   // Sys+0x1948
    {
        flee = true;
        m_FleeReason = CContentCallback::FLEE_REASON_TOUGH;
    }

    // With fleeNoWeaponsStyle (Sys+0x1951), no ready weapon (FUN_062eb910) forces the flee.
    if (job.fleeNoWeaponsStyle != 0 && !sys->m_GunGroups.HasReadyWeaponSlot())
    {
        m_FleeReason = CContentCallback::FLEE_REASON_NO_WEAPONS;
        result = 0;
    }
    else if (flee)
    {
        result = 0;
    }

    if (m_Disabled != 0)
    {
        m_Readiness = 3;
        return 3;
    }
    m_Readiness = result;
    return result;
}

// ============================================================================
// Slot 7, FleeBehavior::Perform, LAB_062c72c0. m_SysMgr, ExternalIface and the delegates are
// not null-tested.
// ============================================================================
int CFleeBehavior::Perform()
{
    SystemManager* const sys = m_SysMgr;

    if (m_FleeActive == 0)
    {
        m_FleeActive = 1;

        // Retail seeds only Radius (500.0f); the other out-params are uninitialised stack.
        CContentCallback::FleeDestinationType type =
            CContentCallback::FLEE_DEST_NONE;
        Vector destination = { 0.0f, 0.0f, 0.0f };
        Uint destinationID = 0;
        float radius = 500.0f;
        Uint const ownerID = sys->m_SelfTarget.m_Iface->GetID();
        if (!m_BehaviorMgr->RequestFleeDestination(
                ownerID, (CContentCallback::FleeReason)m_FleeReason,
                type, destination, destinationID, radius))
        {
            // Fallback: type 3, the cached physical centre pushed 10000 along X only.
            type = CContentCallback::FLEE_DEST_POINT;
            if (sys->m_SelfTarget.m_PosValid == 0)
            {
                sys->m_SelfTarget.m_PosValid = 1;
                (void)sys->m_SelfTarget.m_Iface->GetPhysicalRadius(
                    sys->m_SelfTarget.m_CachedRadius, sys->m_SelfTarget.m_CachedPos);
            }
            destination.x = sys->m_SelfTarget.m_CachedPos.x + FLEE_DESTINATION_OFFSET_X;
            destination.y = sys->m_SelfTarget.m_CachedPos.y;
            destination.z = sys->m_SelfTarget.m_CachedPos.z;
            radius = 500.0f;
        }

        m_FleeDestType = (int)type;
        if (m_FleeDestType == CContentCallback::FLEE_DEST_DOCK)
        {
            // Save the dock delegate's current op when it is the active directive (type 7).
            pub::AI::CDirectiveDockOp op;
            op.m_DockObjectID = destinationID;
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
                op.m_GotoKind = GOTO_KIND_POINT;
                op.m_Destination = destination;
            }
            else
            {
                op.m_GotoKind = GOTO_KIND_OBJECT;
                op.m_TargetID = (int32_t)destinationID;
            }
            op.m_ArrivalRange = radius;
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
        m_FormationDelegate->m_DeltaTime = m_DeltaTime;
        (void)m_FormationDelegate->OnUpdate();
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return BEHAVIOR_UPDATE_RUNNING;
    }

    // Types 1/3 drive m_GotoDelegate, type 2 m_DockDelegate, unguarded.
    if (m_FleeDestType == CContentCallback::FLEE_DEST_OBJECT || m_FleeDestType == CContentCallback::FLEE_DEST_DOCK || m_FleeDestType == CContentCallback::FLEE_DEST_POINT)
    {
        CBehavior* const delegate = (m_FleeDestType == CContentCallback::FLEE_DEST_DOCK) ? m_DockDelegate : m_GotoDelegate;
        delegate->m_DeltaTime = m_DeltaTime;
        int const childResult = delegate->OnUpdate();
        if (childResult != BEHAVIOR_UPDATE_FINISHED && childResult != BEHAVIOR_UPDATE_ABORTED)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return BEHAVIOR_UPDATE_RUNNING;
        }
    }
    else
    {
        // Retail formats into a stack buffer that is never read, then finishes.
        char buffer[0xf4];
        std::sprintf(buffer, g_PerformUninitialized, sys->m_SelfTarget.m_Iface->GetID());
    }

    m_FleeActive = 0;
    m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_FLEE, 0);                              // FUN_062d29a0
    m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
    return BEHAVIOR_UPDATE_FINISHED;
}

// ============================================================================
// Slot 3, LAB_062c7570.
// ============================================================================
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
    // Retail formats the "deactivate()" message into a stack buffer that is never read.
    SystemManager* const sys = m_SysMgr;
    char buffer[0x100];
    std::sprintf(buffer, g_DeactivateUninitialized, sys->m_SelfTarget.m_Iface->GetID());
}

// ============================================================================
// Slot 4, LAB_062c7610. Restores the delegate's saved op when it is still the active directive.
// ============================================================================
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
        m_DockDelegate->ReleaseDirectiveTarget();                            // FUN_062d21c0
        IDirectiveInfo const* const current = m_BehaviorMgr->GetCurrentDirective();
        if (current != nullptr &&
            current->GetBehaviorID() == BEHAVIOR_DOCK &&
            m_HasSavedDirective != 0)
        {
            m_DockDelegate->OnApplyDirective(&m_DockOp);
        }
        return;
    }
    // Formatted into a never-read buffer, as retail.
    SystemManager* const sys = m_SysMgr;
    char buffer[0x100];
    std::sprintf(buffer, g_DeactivateUninitialized, sys->m_SelfTarget.m_Iface->GetID());
}

// ============================================================================
// Slot 22, LAB_062c7710.
// ============================================================================
void CFleeBehavior::OnEvent(void* event)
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
