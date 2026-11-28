// The Guide behavior: an NPC leads the player along a course, flying to each point and waiting
// for the escort to keep up, and reports guide events to the manager's notification callback.
//
// The class is declared in common_guidebehavior.h. It drives the manager's Goto and Follow
// behaviors from the DirectiveGotoOp and DirectiveFollowOp it embeds.
//
// Retail: Common.dll, class GuideBehavior.

#include "AI/Behaviors/common_guidebehavior.h"
#include "AI/Behaviors/common_gotobehavior.h"   // EGotoKind
#include "common_pathfind.h" // PathfindManager (IBehaviorManager+0x0C)
#include "common_systemmanager.h" // SystemManager::Targeting / ExternalIface (NotifyManagerGuideEvent)

// ClampedDot3 (FUN_062e1630), GetIfacePositionOrZero (FUN_062e60e0),
// GetInterceptClearanceOfIface (FUN_062e4bb0), GetSignedRadialClearanceToPoint (FUN_062e4ea0).
#include "common_aisteer.h"

#include <cmath>
#include <cstdint>
#include <cstring>

// FUN_062cf230. Embedded ops: GotoOp at +0x68, FollowOp at +0xd8 (common_pubai.h).
GuideBehavior::GuideBehavior(int InTypeId)
    : Behavior(InTypeId)
    , EscortWatcher()
    , GuideRange(0.0f)
    , bStartFollowing(1)
    , Pad39{}
    , EscortMaxClearance(0.0f)
    , TetherFarRangeBits(0)
    , EscortMinClearance(0.0f)
    , GuideDestination{}
    , ArrivalRadius(0.0f)
    , ProgressDelta(0.0f)
    , ApproachAngleRad(0.0f)
    , GotoDelegate(nullptr)
    , FollowDelegate(nullptr)
    , GotoOp()
    , FollowOp()
    , DestinationWatcher()
    , SampleInterval(10.0f)
    , SampleElapsed(0.0f)
    , LastSampleDistance(0.0f)
    , Field110(0.0f)
    , ProgressLowThreshold(-10.0f)
    , ProgressHighThreshold(10.0f)
    , CourseAngleThreshold(0.39269909f)
    , bEscortFollowing(0)
{
    // Not reproduced: retail then tests DestinationWatcher (+0xfc) and set_pointer(nullptr)s it, which
    // is dead because the ctor has just zeroed it.
}

// FUN_062cf360 (scalar deleting FUN_062cf340): DestinationWatcher (+0xfc) is cleared before EscortWatcher
// (+0x2c); ~Behavior (FUN_062d2080) chains after.
GuideBehavior::~GuideBehavior()
{
    DestinationWatcher.set(nullptr);
    EscortWatcher.set(nullptr);
}

// Slot 1, LAB_062cf3e0: jumps to FUN_062d2090.
bool GuideBehavior::SetContext(IObjRW* Owner, IBehaviorManager* Manager, SystemManager* Sys)
{
    return BindContext(Owner, Manager, Sys);
}

// Slot 3, LAB_062cf3f0.
void GuideBehavior::OnEngage()
{
    Behavior::OnEngage();
    GotoDelegate = BehaviorMgr->BehaviorDispatchTable[2];       // Manager+0x17c (Goto)
    FollowDelegate = BehaviorMgr->BehaviorDispatchTable[17];      // Manager+0x1b8 (Follow)
    (void)GotoDelegate->OnApplyDirective(&GotoOp);
    GotoDelegate->OnEngage();
    (void)FollowDelegate->OnApplyDirective(&FollowOp);
    // Retail writes the follow behavior's fields directly.
    BaseFollowerBehavior* const Follow = static_cast<BaseFollowerBehavior*>(FollowDelegate);
    Follow->bKeepThrottleOnCommit = 1;
    Follow->MatchThrottle.SetKeepThrottleOnCommit(true);
    Follow->Move.SetField44(kMoveStopFlyThrough);
    FollowDelegate->OnEngage();
    GuideDestination = GotoOp.Destination;
    ArrivalRadius = GotoOp.ArrivalRange;
    SampleElapsed = 0.0f;
    // Summed (x, z, y) and square-rooted in double, rounded once.
    Vector Pos{ 0.0f, 0.0f, 0.0f };
    GetIfacePositionOrZero(&Pos, ObjRwFromWatchable(const_cast<Watchable*>(EscortWatcher.target())));
    double const Dx = static_cast<double>(Pos.x) - GuideDestination.x;
    double const Dy = static_cast<double>(Pos.y) - GuideDestination.y;
    double const Dz = static_cast<double>(Pos.z) - GuideDestination.z;
    bEscortFollowing = bStartFollowing;
    ProgressDelta = 0.0f;
    ApproachAngleRad = 0.0f;
    LastSampleDistance = static_cast<float>(std::sqrt((Dx * Dx + Dz * Dz) + Dy * Dy));
}

// Slot 4, FUN_062cf4f0.
void GuideBehavior::OnDisengage()
{
    if (GotoDelegate != nullptr)
    {
        GotoDelegate->OnDisengage();
        GotoDelegate->ReleaseDirectiveTarget();               // FUN_062d21c0
    }
    if (FollowDelegate != nullptr)
    {
        FollowDelegate->OnDisengage();
        FollowDelegate->ReleaseDirectiveTarget();
    }
    Behavior::OnDisengage();
}

// Slot 5, FUN_062cf530 (argument unread).
int GuideBehavior::OnEvaluateReadiness(float Value)
{
    (void)Value;
    if ((StateFlags & kBehaviorFlagDirectiveAccepted) != 0)
    {
        IObjRW* const Lead = ObjRwFromWatchable(const_cast<Watchable*>(EscortWatcher.target()));
        if (Lead != nullptr)
        {
            if (IsWithinInterceptRangeOfIface(&SysMgr->SelfTarget, Lead, GuideRange))
                Readiness = (bDisabled != 0) ? 3 : 1;
            else
                Readiness = (bDisabled != 0) ? 3 : 0;
            return Readiness;
        }
        BehaviorMgr->SetDirectiveResult(BEHAVIOR_GUIDE, 1);
    }
    Readiness = (bDisabled != 0) ? 3 : 2;
    return Readiness;
}

// Slot 10, LAB_062cfc70. The argument is a pub::AI::DirectiveGuideOp. The escort is the goto's
// tether object (op+0x68); its follow fields are read straight off the op (+0x8c..+0x98).
bool GuideBehavior::OnApplyDirective(void* DirectiveOp)
{
    pub::AI::DirectiveGuideOp const* const Op = static_cast<pub::AI::DirectiveGuideOp const*>(DirectiveOp);
    GotoDelegate = BehaviorMgr->BehaviorDispatchTable[2];
    FollowDelegate = BehaviorMgr->BehaviorDispatchTable[17];
    // Whole-object copies (0x1c and 9 dwords), vptr included.
    std::memcpy(static_cast<void*>(&GotoOp), &Op->GotoParams, sizeof(GotoOp));
    std::memcpy(static_cast<void*>(&FollowOp), &Op->FollowParams, sizeof(FollowOp));
    bool bResult = true;
    // DestinationWatcher = the object the copied GotoOp's TargetId names (FUN_062e74a0).
    IObjRW* const GotoTarget = SysMgr->Timers.FindVerifiedObject(
        reinterpret_cast<unsigned const*>(&GotoOp.TargetId));
    DestinationWatcher.set(GotoTarget != nullptr ? static_cast<Watchable const*>(GotoTarget) : nullptr);
    SampleInterval = Op->SampleInterval;
    CourseAngleThreshold = Op->CourseAngleThreshold;
    Field110 = static_cast<float>(Op->Field_AC);                    // int -> float (FILD)
    ProgressHighThreshold = Op->ProgressHighThreshold;
    ProgressLowThreshold = Op->ProgressLowThreshold;
    if (Op->GotoParams.TetherObjectId != 0)
    {
        IObjRW* const Escort = SysMgr->Timers.FindVerifiedObject(&Op->GotoParams.TetherObjectId);
        EscortWatcher.set(Escort != nullptr ? static_cast<Watchable const*>(Escort) : nullptr);
        if (ObjRwFromWatchable(const_cast<Watchable*>(EscortWatcher.target())) != nullptr)
        {
            EscortMaxClearance = Op->GotoParams.TetherNearRange;
            TetherFarRangeBits = *reinterpret_cast<unsigned const*>(&Op->GotoParams.TetherFarRange);
            // A positive |FollowOffset| gives len + 100.0f (DAT_0639fb58), rounded once;
            // otherwise FollowDistance.
            pub::AI::DirectiveFollowOp const& Follow = Op->FollowParams;
            double const Len = std::sqrt((static_cast<double>(Follow.FollowOffsetX) * Follow.FollowOffsetX
                                          + static_cast<double>(Follow.FollowOffsetY) * Follow.FollowOffsetY)
                                         + static_cast<double>(Follow.FollowOffsetZ) * Follow.FollowOffsetZ);
            if (Len > 0.0)
                EscortMinClearance = static_cast<float>(Len + 100.0);
            else
                EscortMinClearance = Follow.FollowDistance;
            if (!GotoDelegate->OnApplyDirective(&GotoOp))
                bResult = false;
            if (!FollowDelegate->OnApplyDirective(&FollowOp))
                bResult = false;
        }
        else
        {
            bResult = false;
        }
    }
    GuideRange = Op->GuideRange;
    bStartFollowing = Op->bStartFollowing;
    StateFlags = static_cast<unsigned char>((StateFlags & ~kBehaviorFlagDirectiveAccepted) | (bResult ? static_cast<unsigned>(kBehaviorFlagDirectiveAccepted) : 0u));
    return bResult;
}

// Slot 21, LAB_062cf300.
void GuideBehavior::OnObjectLeftSystem(void* Arg)
{
    unsigned int const LeftId = static_cast<unsigned int>(reinterpret_cast<uintptr_t>(Arg));
    IObjRW* const Lead = ObjRwFromWatchable(const_cast<Watchable*>(EscortWatcher.target()));
    if (Lead == nullptr)
        return;
    if (Lead->get_id() == LeftId)
        EscortWatcher.set(nullptr);
}

// Slot 24, LAB_062cf2f0.
IObjRW const* GuideBehavior::get_target()
{
    return ObjRwFromWatchable(const_cast<Watchable*>(EscortWatcher.target()));
}

// ===========================================================================
// Slot 7 Update() (LAB_062cf5f0) and its notification path NotifyManagerGuideEvent
// (FUN_062d2a70). The layout and per-step reasoning are in common_guidebehavior.h.
// ===========================================================================

// FUN_062d2a70. All four callers are in Update(); the receiver is the IBehaviorManager.
bool GuideBehavior::NotifyManagerGuideEvent(IBehaviorManager* BehaviorMgr, unsigned SelfId, unsigned WatchedId,
                                           int EventCode, float Clearance, Vector const* Point)
{
    // Only while attacking (+0x1434) and Guide (0xe) is the current behavior.
    if (BehaviorMgr->Sys->Targeting.AttackState == TargetManager::kAttackStateEngaged || BehaviorMgr->CurrentBehaviorIndex != BEHAVIOR_GUIDE)
        return false;

    // ContentCbPtr (+0x110) slot 2.
    if (BehaviorMgr->ContentCbPtr != nullptr)
    {
        BehaviorMgr->ContentCbPtr->lead_object_event(
            SelfId, WatchedId, (pub::AI::ContentCallback::LeadProgressType)EventCode, Clearance, *Point);
        return true;
    }

    // Retail still calls is_player() for effect before returning false.
    (void)BehaviorMgr->Sys->SelfTarget.Iface->is_player();
    return false;
}

// Shared body of Update()'s eight guide-event sites; only the event code differs.
void GuideBehavior::FireGuideEvent(IObjRW* Watched, FAiTarget* NavElem, int EventCode,
                                   float Clearance)
{
    unsigned const SelfId = NavElem->Iface->get_id();   // fetched first
    unsigned const WatchedId = Watched->get_id();
    NotifyManagerGuideEvent(BehaviorMgr, SelfId, WatchedId, EventCode, Clearance, &GuideDestination);
}

int GuideBehavior::Update()
{
    // ---- entry guards ----
    IObjRW* const ObjA = ObjRwFromWatchable(const_cast<Watchable*>(EscortWatcher.target()));
    if (ObjA == nullptr)
    {
        // Only this exit clears the flag bit.
        StateFlags = static_cast<unsigned char>(StateFlags & ~kBehaviorFlagDirectiveAccepted);
        UpdateResult = kBehaviorUpdateAborted;
        return kBehaviorUpdateAborted;
    }
    if (OwnerContext == nullptr)
    {
        UpdateResult = kBehaviorUpdateAborted;
        return kBehaviorUpdateAborted;
    }
    // Retail re-reads EscortWatcher and repeats both tests here; nothing in between can change it.

    FAiTarget* const NavElem = &SysMgr->SelfTarget;

    // ---- refresh the guide destination point ----
    int const GotoMode = GotoOp.GotoKind;
    if (GotoMode == kGotoKindObject)
    {
        IObjRW* const ObjB = ObjRwFromWatchable(const_cast<Watchable*>(DestinationWatcher.target()));
        if (ObjB == nullptr)
        {
            StateFlags = static_cast<unsigned char>(StateFlags & ~kBehaviorFlagDirectiveAccepted);
            BehaviorMgr->SetDirectiveResult(BEHAVIOR_GUIDE, 1);
            UpdateResult = kBehaviorUpdateFinished;
            return kBehaviorUpdateFinished;
        }
        // Retail re-tests the mode here (062cf66d), which is always zero: dead, not reproduced.
        Vector WatchedBPos;
        GetIfacePositionOrZero(&WatchedBPos, ObjB);
        GuideDestination = WatchedBPos;
    }
    else if (GotoMode == kGotoKindPoint)
    {
        GuideDestination = GotoOp.Destination;
    }
    // Any other mode keeps last tick's destination.

    ArrivalRadius = GotoOp.ArrivalRange;

    // ---- this tick's three steering measurements, each rounded to float ----
    Vector WatchedAPos;
    GetIfacePositionOrZero(&WatchedAPos, ObjA);
    float const Clearance = static_cast<float>(GetInterceptClearanceOfIface(NavElem, ObjA));            // FUN_062e4bb0
    float const RadialClearance = static_cast<float>(GetSignedRadialClearanceToPoint(NavElem, GuideDestination)); // FUN_062e4ea0
    float const Dist = (float)Distance3(&WatchedAPos, &GuideDestination);                 // FUN_062e4f20

    // Both flags gate the event table further down.
    bool const bInsideRadial = (Dist < RadialClearance);
    bool bLeaderIsSelf = false;

    // ---- is the escorted object formed up on me? ----
    if (ObjA->get_behavior_id() == BEHAVIOR_FORMATION)
    {
        IObjRW* Leader = nullptr;
        ObjA->get_formation_leader(Leader);
        if (Leader != nullptr)
        {
            unsigned const NavSelfId = NavElem->Iface->get_id();
            if (Leader->get_id() == NavSelfId)
            {
                bEscortFollowing = 0;
                bLeaderIsSelf = true;
            }
        }
    }

    // ---- ... or listed among my own formation followers ----
    if (SysMgr->FormationLeaders.IsIdAmongOwnerFormationFollowers(
            ObjA->get_id())) // FUN_062ec520
    {
        bEscortFollowing = 0;
    }

    // ---- sample the escort's progress, at most once per SampleInterval ----
    bool bSampled = false;
    if (SampleElapsed > SampleInterval)
    {
        ProgressDelta = LastSampleDistance - Dist;
        SampleElapsed = 0.0f;

        // From the escorted ship's own position to the guide point.
        Vector Delta;
        Delta.x = GuideDestination.x - WatchedAPos.x;
        Delta.y = GuideDestination.y - WatchedAPos.y;
        Delta.z = GuideDestination.z - WatchedAPos.z;

        Matrix const& Rotation = ObjA->get_transform().Rotation;
        Vector NegForward;
        NegForward.x = -Rotation.E[0][2];
        NegForward.y = -Rotation.E[1][2];
        NegForward.z = -Rotation.E[2][2];

        // VecNormalize3's port takes (Src, Out); retail pushes (Out, Src).
        Vector NormDelta;
        VecNormalize3(&Delta, &NormDelta);                                // FUN_062e1680
        ApproachAngleRad = std::acos(ClampedDot3(NegForward, NormDelta));          // FUN_062e1630

        LastSampleDistance = Dist;
        bSampled = true;
    }
    else
    {
        SampleElapsed = SampleElapsed + DeltaTime;
    }

    bool bSkipRadialTermination = false;

    if (bEscortFollowing != 0)
    {
        // ---- event table for the "escort is following me" state ----
        if (bSampled)
        {
            if (ProgressDelta < ProgressLowThreshold)
            {
                if (!bInsideRadial)
                    FireGuideEvent(ObjA, NavElem, pub::AI::ContentCallback::LeadFollowNeg, Clearance);
                bEscortFollowing = 0; // whether or not the event fired
            }
            else if (ProgressDelta > ProgressHighThreshold)
            {
                if (ApproachAngleRad > CourseAngleThreshold)
                {
                    if (!bInsideRadial)
                        FireGuideEvent(ObjA, NavElem, pub::AI::ContentCallback::LeadFollowPosAppOff, Clearance);
                    bEscortFollowing = 0;
                }
                else
                {
                    // The one arm that neither checks bInsideRadial nor clears bEscortFollowing.
                    FireGuideEvent(ObjA, NavElem, pub::AI::ContentCallback::LeadFollowPos, Clearance);
                }
            }
            else if (Clearance < EscortMinClearance)
            {
                if (!bInsideRadial)
                    FireGuideEvent(ObjA, NavElem, pub::AI::ContentCallback::LeadFollowFlat, Clearance);
                bEscortFollowing = 0;
            }
        }

        // ---- hand the flying to the right sibling ----
        if (bEscortFollowing != 0)
        {
            // Still following. Retail discards the slot-7 result here (the mirror branch below
            // tests it against 2).
            FollowDelegate->DeltaTime = DeltaTime;
            FollowDelegate->OnUpdate();
        }
        else
        {
            // Transition to leading.
            FollowDelegate->OnDisengage();
            GotoDelegate->OnApplyDirective(&GotoOp);
            GotoDelegate->OnEngage();
        }
    }
    else
    {
        // ---- event table for the "escort is not following me" state ----
        if (bSampled)
        {
            if (bLeaderIsSelf)
            {
                FireGuideEvent(ObjA, NavElem, pub::AI::ContentCallback::LeadSelf, Clearance);
            }
            else if (ProgressDelta < ProgressLowThreshold && !bInsideRadial)
            {
                FireGuideEvent(ObjA, NavElem, pub::AI::ContentCallback::LeadGotoNeg, Clearance);
            }
            else
            {
                // Retail evaluates both compares up front and reads the Clearance one twice:
                // once as "less" (TEST AH,0x5) and once as C0 alone (TEST AH,0x1, also set on
                // unordered).
                bool const bFarAhead = (ProgressDelta > ProgressHighThreshold);
                bool const bInsideField3c = (Clearance < EscortMaxClearance);
                bool const bField3cC0 = !(Clearance >= EscortMaxClearance);

                if (bFarAhead)
                {
                    if (bInsideField3c)
                    {
                        // Unordered skips the event.
                        if (ApproachAngleRad <= CourseAngleThreshold)
                        {
                            FireGuideEvent(ObjA, NavElem, pub::AI::ContentCallback::LeadGotoPos, Clearance);
                            bEscortFollowing = 1;
                        }
                    }
                    else if (bInsideRadial)
                    {
                        FireGuideEvent(ObjA, NavElem, pub::AI::ContentCallback::LeadSelf, Clearance);
                    }
                }
                else if (!bField3cC0 && !bInsideRadial)
                {
                    FireGuideEvent(ObjA, NavElem, pub::AI::ContentCallback::LeadGotoFlat, Clearance);
                    bEscortFollowing = 1;
                }
            }
        }

        // ---- hand the flying to the right sibling ----
        if (bEscortFollowing != 0)
        {
            // Transition to following.
            GotoDelegate->OnDisengage();
            FollowDelegate->OnApplyDirective(&FollowOp);
            FollowDelegate->OnEngage();
        }
        else
        {
            // Still leading: tick GotoDelegate. A result of 2 skips the radial termination test.
            GotoDelegate->DeltaTime = DeltaTime;
            if (GotoDelegate->OnUpdate() == kBehaviorUpdateFinished)
                bSkipRadialTermination = true;
        }
    }

    // ---- is the directive still running? ----
    // Both tests compare the unrounded return and keep going on greater OR unordered, hence
    // `!(a <= b)`.
    if (!bSkipRadialTermination)
    {
        if (!(GetSignedRadialClearanceToPoint(NavElem, GuideDestination) <= ArrivalRadius))
        {
            UpdateResult = kBehaviorUpdateRunning;
            return kBehaviorUpdateRunning;
        }
    }
    if (!(GetInterceptClearanceOfIface(NavElem, ObjA) <= GotoOp.TetherNearRange))
    {
        UpdateResult = kBehaviorUpdateRunning;
        return kBehaviorUpdateRunning;
    }

    StateFlags = static_cast<unsigned char>(StateFlags & ~kBehaviorFlagDirectiveAccepted);
    BehaviorMgr->SetDirectiveResult(BEHAVIOR_GUIDE, 0);
    UpdateResult = kBehaviorUpdateFinished;
    return kBehaviorUpdateFinished;
}
