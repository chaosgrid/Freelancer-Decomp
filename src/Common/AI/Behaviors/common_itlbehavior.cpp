// The InstantTradeLane behavior: the state machine that puts an NPC ship into a trade lane at
// its entrance ring and takes it out at the exit ring.
//
// The class is declared in common_itlbehavior.h; it calls go_tradelane and
// request_exit_tradelane on the ship.
//
// Retail: Common.dll, class InstantTradeLaneBehavior.

#include "AI/Behaviors/common_itlbehavior.h"
#include "common_cobject.h"  // CObject::ObjectClass, CShip::request_exit_tradelane
#include "common_systemmanager.h"  // SystemManager::Thrust -- TurnOff

// FUN_062cee50. Behavior's ctor FUN_062d2020 runs first. Deviation: retail then installs the
// two vtables and writes nothing else; the port zero-initialises every field.
InstantTradeLaneBehavior::InstantTradeLaneBehavior(int InTypeId)
    : Behavior(InTypeId)
    , LaneState(kItlStateStart)
    , EntranceRing(nullptr)
    , ExitRing(nullptr)
    , LaneStart3c()
    , LaneEnd48()
    , bInTradeLane(0)
    , Flag55(0)
    , bLaneRequestActive(0)
    , Pad57(0)
    , LaneSpeed(0)
{
}

// Scalar deleting FUN_062c7090 (ICF-shared) only chains to ~Behavior; this class owns no
// watchers.
InstantTradeLaneBehavior::~InstantTradeLaneBehavior()
{
}

// Slot 1, LAB_062cee70. The fields are cleared only when BindContext (FUN_062d2090) succeeds.
bool InstantTradeLaneBehavior::SetContext(IObjRW* Param1, IBehaviorManager* Param2, SystemManager* Param3)
{
    bool const bInstalled = BindContext(Param1, Param2, Param3);

    if (bInstalled)
    {
        Flag55 = 0;
        bLaneRequestActive = 0;
        bInTradeLane = 0;
        EntranceRing = nullptr;
        ExitRing = nullptr;
        LaneSpeed = 0;
    }

    return bInstalled;
}

// Slot 3, FUN_062cef10.
void InstantTradeLaneBehavior::TurnOff()
{
    if (OwnerContext == nullptr)
        return;
    SetAvoidanceAllowed(0, kAvoidanceObstacleNudge | kAvoidancePoint);                                                    // FUN_062d21d0
    LaneState = kItlStateStart;
    Behavior::OnEngage();
    SysMgr->Thrust.engage_cruise(false);
}

// Slot 4, FUN_062cef40.
void InstantTradeLaneBehavior::RequestExitTradeLane()
{
    // The null test gates the whole body, tail included.
    if (OwnerContext == nullptr)
        return;

    bool const bWasStatusSet = (bInTradeLane != 0);
    Flag55 = 0;
    bLaneRequestActive = 0;
    StateFlags |= kBehaviorFlagDisengageRequested;

    if (bWasStatusSet)
    {
        bInTradeLane = 0;

        CObject const* const Obj = OwnerContext->cobject();

        CShip* Ship = nullptr;
        if (Obj != nullptr && (Obj->ObjectClass & CObject::ClassShip) == CObject::ClassShip)
            Ship = (CShip*)Obj;

        // Retail calls CShip::request_exit_tradelane on both paths, i.e. with a null `this`
        // whenever cobject() is null or fails the class test (a fault, 062cef87); the port
        // calls it only for a ship, as OnDisengage of the base follower does (062cb627).
        if (Ship != nullptr)
            Ship->request_exit_tradelane();
    }

    Behavior::OnDisengage();
    EntranceRing = nullptr;
    SetAvoidanceAllowed(0, kAvoidanceObstacleNudge | kAvoidancePoint);
}

// Slot 5, LAB_062ceeb0.
int InstantTradeLaneBehavior::UpdateMode()
{
    int Mode = 2;

    if (OwnerContext != nullptr)
    {
        if (bInTradeLane != 0)
            Mode = 1;

        if (EntranceRing != nullptr)
        {
            // Retail tests only the sign bit of the out-parameter's low byte (`TEST AL,AL;
            // JNS`); get_type's return value is discarded.
            unsigned SubObjectType = 0;
            EntranceRing->get_type(SubObjectType);
            if ((SubObjectType & OBJ_TRADELANE_RING) != 0)
                Mode = 1;
        }
    }

    if (bDisabled != 0)
        Mode = 3;

    Readiness = Mode;
    return Mode;
}

// Slot 7, LAB_062cefb0: a 7-way switch on LaneState.
int InstantTradeLaneBehavior::Update()
{
    // The exit-tradelane bit is already set.
    if (StateFlags & kBehaviorFlagDisengageRequested)
    {
        UpdateResult = kBehaviorUpdateFinished;
        return UpdateResult;
    }

    if (OwnerContext == nullptr)
    {
        UpdateResult = kBehaviorUpdateAborted;
        return UpdateResult;
    }

    // States above 6 join case 1. The vtable calls below are on OwnerContext (ECX is never
    // reloaded after the guard), not on this object.
    switch (LaneState)
    {
    case kItlStateStart:
    {
        if (ExitRing == nullptr)
        {
            IObjInspect const* OutLane = nullptr;
            int const LaneResult = OwnerContext->get_lane_start(
                EntranceRing, OutLane, LaneStart3c, LaneEnd48);

            // Zero is success.
            if (LaneResult != 0)
            {
                UpdateResult = kBehaviorUpdateAborted;
                return kBehaviorUpdateAborted;
            }
            ExitRing = OutLane;
        }

        UpdateResult = kBehaviorUpdateRunning;
        LaneState = kItlStateEnter;
        bLaneRequestActive = 1;
        Flag55 = 0;
        return kBehaviorUpdateRunning;
    }

    case kItlStateEnter:
    {
        // IObjAffect slot 25 on OwnerContext+4.
        int const AffectResult = OwnerContext->go_tradelane(EntranceRing, ExitRing, true, LaneSpeed);

        // Zero is success; the failure path still returns 1.
        if (AffectResult != 0)
        {
            UpdateResult = kBehaviorUpdateRunning;
            LaneState = kItlStateFailed;
            return kBehaviorUpdateRunning;
        }

        // FUN_062d4520 with Extra 0 and Duration 0.0f: OwnerContext's formation followers get
        // notification 0 at once. No null test on the manager.
        BehaviorMgr->QueueNotification(OwnerContext, 0, 0.0f);

        UpdateResult = kBehaviorUpdateBusy;
        bInTradeLane = 1;
        LaneState = kItlStateInLane;
        return kBehaviorUpdateBusy;
    }

    case kItlStateLeftLane:
    case kItlStateFailed:
    {
        // Retail picks the constant at the case label, before the virtual OnDisengage call,
        // so it must not be re-derived from LaneState afterwards.
        int const ManagerArg118 = (LaneState == kItlStateFailed) ? 2 : 0;

        StateFlags = static_cast<unsigned char>(StateFlags | kBehaviorFlagDisengageRequested);
        OnDisengage();
        BehaviorMgr->SetDirectiveResult(BEHAVIOR_INSTANT_TRADE_LANE, ManagerArg118);    // FUN_062d29a0
        UpdateResult = kBehaviorUpdateFinished;
        return kBehaviorUpdateFinished;
    }

    case 1:
    case 2:
    case kItlStateInLane:
    default:
        // Still running.
        UpdateResult = kBehaviorUpdateRunning;
        return kBehaviorUpdateRunning;
    }
}

// Slot 10, LAB_062cf0f0. Both lookups (FUN_062e74a0) go through the SysMgr (+0x24), not
// the manager at +0x20.
bool InstantTradeLaneBehavior::AttachDirective(void* Directive)
{
    StateFlags &= ~kBehaviorFlagDisengageRequested;

    pub::AI::DirectiveInstantTradelaneOp const* const Op =
        static_cast<pub::AI::DirectiveInstantTradelaneOp const*>(Directive);
    SystemManagerTimerTable const* const LookupThis = &SysMgr->Timers;

    EntranceRing = LookupThis->FindVerifiedObject(&Op->TradeLaneId);
    ExitRing = LookupThis->FindVerifiedObject(reinterpret_cast<unsigned const*>(&Op->ExitRingId));

    LaneSpeed = *reinterpret_cast<float const*>(&Op->LaneSpeed);   // float bits

    if (EntranceRing != nullptr)
        StateFlags |= kBehaviorFlagDirectiveAccepted;
    else
        StateFlags &= ~kBehaviorFlagDirectiveAccepted;

    return EntranceRing != nullptr;
}

// Slot 22, LAB_062cf1d0. Proceeds only for Tag 4 with a zero first payload byte.
void InstantTradeLaneBehavior::HandleTargetEvent(void* Event)
{
    FBehaviorManagerEvent const* Ev = static_cast<FBehaviorManagerEvent const*>(Event);

    if (Ev->Type != FBehaviorManagerEvent::kEventTradelane ||
        static_cast<FBehaviorTradelaneEvent const*>(Ev->Data)->bEnteringLane != 0)                         // no null test
        return;

    if (OwnerContext->get_id() != static_cast<FBehaviorTradelaneEvent const*>(Ev->Data)->ShipId)
        return;

    // Set regardless of EntranceRing; its null test gates only the cancel below.
    LaneState = kItlStateLeftLane;

    if (EntranceRing == nullptr)
        return;

    // Retail uses its own incoming parameter slot as the id scratch.
    unsigned SavedId = EntranceRing->get_id();
    (void)OwnerContext->request_cancel(kRequestEventTradelane, &SavedId, 0);
}

// IObjAffect::RequestCB override, the secondary vtable's single slot (LAB_062cf150); retail
// recovers the outer object from the adjusted `this`.
bool InstantTradeLaneBehavior::OnResult(int /*Param1*/, int /*Param2*/, int Param3)
{
    Flag55 = 0;

    if (Param3 != -1)
    {
        bLaneRequestActive = 1;
        LaneState = kItlStateEnter;
        return false;
    }

    LaneState = kItlStateFailed;

    // Retail also re-tests Flag55 here, which is dead since it was just zeroed; only bLaneRequestActive
    // gates the block.
    if (bLaneRequestActive != 0)
    {
        // Same (2, &SavedId, 0) shape as HandleTargetEvent; both calls unguarded in retail.
        unsigned SavedId = EntranceRing->get_id();
        (void)OwnerContext->request_cancel(kRequestEventTradelane, &SavedId, 0);

        Flag55 = 0;
        bLaneRequestActive = 0;
    }

    if (bInTradeLane != 0)
    {
        bInTradeLane = 0;
        LaneState = kItlStateFailed;
    }

    return false;
}
