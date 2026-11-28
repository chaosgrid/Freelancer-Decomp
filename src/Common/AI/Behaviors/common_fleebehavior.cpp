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

using pub::AI::ContentCallback;

// FUN_062ecaf0 is FFormationLeaderState::GetCurrentLeader: the follow / formation leader
// watched at SystemManager+0x1364, or 0.
namespace
{
// DAT_0639f7a4: 00 40 1c 46 == 10000.0f. Ghidra merges its last byte into the string that
// follows ("FFleeBehavior::deactivate()..."); the string itself starts at 0639f7a8.
float const GFleeDestinationOffsetX = 10000.0f;

// The format strings of retail's dead diagnostics (formatted into a stack buffer and never
// read): 0639f6b8 and 0639f7a8.
char const* const GPerformUninitialized =
    "FleeBehavior::Perform() running uninitialized flee_type. Quitting behavior. Ship id: %d (decimal)";
char const* const GDeactivateUninitialized =
    "FleeBehavior::deactivate() running uninitialized flee_type. Quitting behavior. Ship id: %d (decimal)";

// OnEvaluateReadiness's hostile-power-ratio thresholds, indexed by
// JobParams.FleeSceneThreatStyle (0..4), default 0.5f: DAT_0639e0e0, DAT_0639e0dc,
// DAT_0639e0d8, DAT_0639e0d4, DAT_0639a1d0, DAT_0639c13c.
float FleeHostileRatioThreshold(int Level)
{
    switch (Level)
    {
    case pub::AI::Personality::ToughnessEasiest: return 0.15f;
    case pub::AI::Personality::ToughnessEasy: return 0.35f;
    case pub::AI::Personality::ToughnessEqual: return 0.65f;
    case pub::AI::Personality::ToughnessHard: return 0.85f;
    case pub::AI::Personality::ToughnessHardest: return 1.0f;
    default: return 0.5f;
    }
}
}

// FUN_062c7020: FUN_062d2020(TypeId), DirectiveGotoOp ctor on +0x4c, DirectiveDockOp ctor on
// +0xbc, +0x2c/+0x38/+0x34 = 0, +0x30 = 4. Retail leaves +0x3c..+0x48 unwritten (slots
// 3/4/5/22 write the delegate pointers before anything reads them); the port zeroes them.
FleeBehavior::FleeBehavior(int InTypeId)
    : Behavior(InTypeId)
    , bFleeActive(0)
    , Pad2d{}
    , FleeReason(ContentCallback::FleeReasonOther)
    , FleeDestType(ContentCallback::FleeDestNone)
    , bFollowFleeingTarget(0)
    , Pad39{}
    , GotoDelegate(nullptr)
    , DockDelegate(nullptr)
    , FormationDelegate(nullptr)
    , bHasSavedDirective(0)
    , Pad49{}
    , GotoOp()
    , DockOp()
{
}

// Slot 0 is FUN_062c7090, the scalar-deleting dtor ICF-shared by seven behavior vtables.
FleeBehavior::~FleeBehavior()
{
}

// Slot 1, LAB_062cf3e0: `JMP FUN_062d2090`.
bool FleeBehavior::SetContext(IObjRW* Owner, IBehaviorManager* Manager, SystemManager* Sys)
{
    return BindContext(Owner, Manager, Sys);
}

// The three loads slots 3/4/5/22 each open with (inlined in retail).
void FleeBehavior::RefreshDelegates()
{
    GotoDelegate = BehaviorMgr->BehaviorDispatchTable[2];    // +0x17c
    DockDelegate = BehaviorMgr->BehaviorDispatchTable[7];    // +0x190
    FormationDelegate = BehaviorMgr->BehaviorDispatchTable[10];   // +0x19c
}

// ============================================================================
// Slot 5, LAB_062c70b0.
// ============================================================================
int FleeBehavior::OnEvaluateReadiness(float Unused)
{
    (void)Unused;
    SystemManager* const Sys = SysMgr;
    pub::AI::Personality::JobStruct const& Job = Sys->PersonalityData.JobParams;

    // 2 is the "do not flee" answer.
    bFollowFleeingTarget = 0;
    int Result = 2;
    if (Job.bFleeWhenLeaderFleesStyle != 0)                                  // Sys+0x1950
    {
        IObjRW* const Watched = Sys->FormationLeaders.GetCurrentLeader();   // FUN_062ecaf0
        if (Watched != nullptr)
        {
            // GetBehaviorManager(obj)->CurrentBehaviorIndex == 4: the target is fleeing.
            IBehaviorManager* const TargetMgr = GetBehaviorManager(Watched);
            if (TargetMgr->CurrentBehaviorIndex == BEHAVIOR_FLEE)
            {
                bFollowFleeingTarget = 1;
                bFleeActive = 1;
                FleeReason = ContentCallback::FleeReasonLeaderFleeing;
            }
        }
    }

    // A flee already running answers 3 (with +0x29) or 0.
    if (bFleeActive != 0)
    {
        if (bDisabled != 0)
        {
            Readiness = 3;
            return 3;
        }
        Readiness = 0;
        return 0;
    }

    RefreshDelegates();

    // The own ship's shield (SystemManager's watcher at +0x08); retail calls through the
    // receiver even when it is null.
    float ShieldCur = 0.0f;
    float ShieldMax = 0.0f;
    bool bShieldActive = false;
    {
        IObjRW* const Object = ObjRwFromWatchable(const_cast<Watchable*>(Sys->Watcher.target()));
        (void)Object->get_shield_status(ShieldCur, ShieldMax, bShieldActive);
    }

    // Retail calls get_status twice; the ratio reads HitPts from the first call and MaxHitPts
    // from the second.
    float HitPtsA = 0.0f;
    float MaxHitPtsA = 0.0f;
    float HitPtsB = 0.0f;
    float MaxHitPtsB = 0.0f;
    IObjInspect const* const External = Sys->SelfTarget.Iface;
    (void)External->get_status(HitPtsA, MaxHitPtsA);
    (void)External->get_status(HitPtsB, MaxHitPtsB);

    // Strictly below FleeWhenHullDamagedPercent (Sys+0x194c); unordered does not flee.
    bool bFlee = false;
    {
        double const Ratio = (static_cast<double>(HitPtsA) + static_cast<double>(ShieldCur)) /
                             (static_cast<double>(MaxHitPtsB) + static_cast<double>(ShieldMax));
        if (Ratio < static_cast<double>(Job.FleeWhenHullDamagedPercent))
        {
            bFlee = true;
            FleeReason = ContentCallback::FleeReasonDamaged;
        }
    }

    // Targeting.AggressionRatio (Sys+0x1438) strictly above the per-level threshold.
    if (static_cast<double>(Sys->Targeting.AggressionRatio) >
        static_cast<double>(FleeHostileRatioThreshold(Job.FleeSceneThreatStyle)))   // Sys+0x1948
    {
        bFlee = true;
        FleeReason = ContentCallback::FleeReasonTough;
    }

    // With bFleeNoWeaponsStyle (Sys+0x1951), no ready weapon (FUN_062eb910) forces the flee.
    if (Job.bFleeNoWeaponsStyle != 0 && !Sys->GunGroups.HasReadyWeaponSlot())
    {
        FleeReason = ContentCallback::FleeReasonNoWeapons;
        Result = 0;
    }
    else if (bFlee)
    {
        Result = 0;
    }

    if (bDisabled != 0)
    {
        Readiness = 3;
        return 3;
    }
    Readiness = Result;
    return Result;
}

// ============================================================================
// Slot 7, FleeBehavior::Perform, LAB_062c72c0. SysMgr, ExternalIface and the delegates are
// not null-tested.
// ============================================================================
int FleeBehavior::Perform()
{
    SystemManager* const Sys = SysMgr;

    if (bFleeActive == 0)
    {
        bFleeActive = 1;

        // Retail seeds only Radius (500.0f); the other out-params are uninitialised stack.
        ContentCallback::FleeDestinationType Type =
            ContentCallback::FleeDestNone;
        Vector Destination = { 0.0f, 0.0f, 0.0f };
        uint DestinationId = 0;
        float Radius = 500.0f;
        uint const OwnerId = Sys->SelfTarget.Iface->get_id();
        if (!BehaviorMgr->RequestFleeDestination(
                OwnerId, static_cast<ContentCallback::FleeReason>(FleeReason),
                Type, Destination, DestinationId, Radius))
        {
            // Fallback: type 3, the cached physical centre pushed 10000 along X only.
            Type = ContentCallback::FleeDestPoint;
            if (Sys->SelfTarget.bPosValid == 0)
            {
                Sys->SelfTarget.bPosValid = 1;
                (void)Sys->SelfTarget.Iface->get_physical_radius(
                    Sys->SelfTarget.CachedRadius, Sys->SelfTarget.CachedPos);
            }
            Destination.x = Sys->SelfTarget.CachedPos.x + GFleeDestinationOffsetX;
            Destination.y = Sys->SelfTarget.CachedPos.y;
            Destination.z = Sys->SelfTarget.CachedPos.z;
            Radius = 500.0f;
        }

        FleeDestType = static_cast<int>(Type);
        if (FleeDestType == ContentCallback::FleeDestDock)
        {
            // Save the dock delegate's current op when it is the active directive (type 7).
            pub::AI::DirectiveDockOp Op;
            Op.DockObjectId = DestinationId;
            bHasSavedDirective = 0;
            IDirectiveInfo const* const Current = BehaviorMgr->get_current_directive();
            if (Current != nullptr &&
                Current->GetBehaviorId() == BEHAVIOR_DOCK)
            {
                if (static_cast<DockBehavior*>(DockDelegate)->CopyDockOp(&DockOp))
                    bHasSavedDirective = 1;
            }
            DockDelegate->OnApplyDirective(&Op);
            DockDelegate->OnEngage();
        }
        else if (FleeDestType == ContentCallback::FleeDestObject || FleeDestType == ContentCallback::FleeDestPoint)
        {
            pub::AI::DirectiveGotoOp Op;
            if (FleeDestType == ContentCallback::FleeDestPoint)
            {
                Op.GotoKind = kGotoKindPoint;
                Op.Destination = Destination;
            }
            else
            {
                Op.GotoKind = kGotoKindObject;
                Op.TargetId = static_cast<int32_t>(DestinationId);
            }
            Op.ArrivalRange = Radius;
            bHasSavedDirective = 0;
            IDirectiveInfo const* const Current = BehaviorMgr->get_current_directive();
            if (Current != nullptr &&
                Current->GetBehaviorId() == BEHAVIOR_GOTO)
            {
                if (static_cast<GotoBehavior*>(GotoDelegate)->CopyGotoOp(&GotoOp))
                    bHasSavedDirective = 1;
            }
            GotoDelegate->OnApplyDirective(&Op);
            GotoDelegate->OnEngage();
        }
        else
        {
            FDUMP(kFdumpError, "%s(%d) : *** ERROR: %s",
                  "E:\\FL\\Scratch\\Source\\Common\\Ai\\BehaviorClasses.cpp", 0x453,
                  "FleeBehavior::perform() has uninitialized flee type from callback. Come get Joel W");
        }

        if (bFleeActive == 0)
        {
            UpdateResult = kBehaviorUpdateRunning;
            return kBehaviorUpdateRunning;
        }
    }

    if (bFollowFleeingTarget != 0)
    {
        FormationDelegate->OnEngage();
        FormationDelegate->DeltaTime = DeltaTime;
        (void)FormationDelegate->OnUpdate();
        UpdateResult = kBehaviorUpdateRunning;
        return kBehaviorUpdateRunning;
    }

    // Types 1/3 drive GotoDelegate, type 2 DockDelegate, unguarded.
    if (FleeDestType == ContentCallback::FleeDestObject || FleeDestType == ContentCallback::FleeDestDock || FleeDestType == ContentCallback::FleeDestPoint)
    {
        Behavior* const Delegate = (FleeDestType == ContentCallback::FleeDestDock) ? DockDelegate : GotoDelegate;
        Delegate->DeltaTime = DeltaTime;
        int const ChildResult = Delegate->OnUpdate();
        if (ChildResult != kBehaviorUpdateFinished && ChildResult != kBehaviorUpdateAborted)
        {
            UpdateResult = kBehaviorUpdateRunning;
            return kBehaviorUpdateRunning;
        }
    }
    else
    {
        // Retail formats into a stack buffer that is never read, then finishes.
        char Buffer[0xf4];
        std::sprintf(Buffer, GPerformUninitialized, Sys->SelfTarget.Iface->get_id());
    }

    bFleeActive = 0;
    BehaviorMgr->SetDirectiveResult(BEHAVIOR_FLEE, 0);                              // FUN_062d29a0
    UpdateResult = kBehaviorUpdateFinished;
    return kBehaviorUpdateFinished;
}

// ============================================================================
// Slot 3, LAB_062c7570.
// ============================================================================
void FleeBehavior::OnEngage()
{
    RefreshDelegates();
    if (bFleeActive == 0)
        return;
    if (bFollowFleeingTarget != 0)
    {
        FormationDelegate->OnEngage();
        return;
    }
    if (FleeDestType == ContentCallback::FleeDestObject || FleeDestType == ContentCallback::FleeDestPoint)
    {
        GotoDelegate->OnEngage();
        return;
    }
    if (FleeDestType == ContentCallback::FleeDestDock)
    {
        DockDelegate->OnEngage();
        return;
    }
    // Retail formats the "deactivate()" message into a stack buffer that is never read.
    SystemManager* const Sys = SysMgr;
    char Buffer[0x100];
    std::sprintf(Buffer, GDeactivateUninitialized, Sys->SelfTarget.Iface->get_id());
}

// ============================================================================
// Slot 4, LAB_062c7610. Restores the delegate's saved op when it is still the active directive.
// ============================================================================
void FleeBehavior::OnDisengage()
{
    RefreshDelegates();
    if (bFollowFleeingTarget != 0)
    {
        FormationDelegate->OnDisengage();
        return;
    }
    if (FleeDestType == ContentCallback::FleeDestObject || FleeDestType == ContentCallback::FleeDestPoint)
    {
        if (GotoDelegate == nullptr)
            return;
        GotoDelegate->OnDisengage();
        IDirectiveInfo const* const Current = BehaviorMgr->get_current_directive();
        if (Current != nullptr &&
            Current->GetBehaviorId() == BEHAVIOR_GOTO &&
            bHasSavedDirective != 0)
        {
            GotoDelegate->OnApplyDirective(&GotoOp);
        }
        return;
    }
    if (FleeDestType == ContentCallback::FleeDestDock)
    {
        if (DockDelegate == nullptr)
            return;
        DockDelegate->OnDisengage();
        DockDelegate->ReleaseDirectiveTarget();                            // FUN_062d21c0
        IDirectiveInfo const* const Current = BehaviorMgr->get_current_directive();
        if (Current != nullptr &&
            Current->GetBehaviorId() == BEHAVIOR_DOCK &&
            bHasSavedDirective != 0)
        {
            DockDelegate->OnApplyDirective(&DockOp);
        }
        return;
    }
    // Formatted into a never-read buffer, as retail.
    SystemManager* const Sys = SysMgr;
    char Buffer[0x100];
    std::sprintf(Buffer, GDeactivateUninitialized, Sys->SelfTarget.Iface->get_id());
}

// ============================================================================
// Slot 22, LAB_062c7710.
// ============================================================================
void FleeBehavior::OnEvent(void* Event)
{
    RefreshDelegates();
    if (bFollowFleeingTarget != 0)
    {
        if (FormationDelegate != nullptr)
            FormationDelegate->OnEvent(Event);
        return;
    }
    if (FleeDestType == ContentCallback::FleeDestObject || FleeDestType == ContentCallback::FleeDestPoint)
    {
        if (GotoDelegate != nullptr)
            GotoDelegate->OnEvent(Event);
        return;
    }
    if (FleeDestType == ContentCallback::FleeDestDock)
    {
        if (DockDelegate != nullptr)
            DockDelegate->OnEvent(Event);
        return;
    }
    FDUMP(kFdumpError, "%s(%d) : *** ERROR: %s",
          "E:\\FL\\Scratch\\Source\\Common\\Ai\\BehaviorClasses.cpp", 0x504,
          "FleeBehavior::event_handler() has failed because of uninitialized values. Come get Joel W");
}
