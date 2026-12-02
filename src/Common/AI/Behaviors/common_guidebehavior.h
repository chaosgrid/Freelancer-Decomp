// GuideBehavior: the AI behavior that guides or escorts a ship along a point-to-point course.
//
// Holds a DirectiveGotoOp at +0x68 and a DirectiveFollowOp at +0xd8. The RTTI and constructor
// notes are below the includes.
//
// Retail: Common.dll, class GuideBehavior.

#pragma once

#include "../../../include/common_exports.h"
#include "../common_behavior.h"  // Behavior
#include "../../../include/common_goods.h"     // BaseWatcher, Watchable
#include "../../../include/common_pubai.h"       // pub::AI::DirectiveGotoOp, pub::AI::DirectiveFollowOp, pub::AI::DirectiveGuideOp

#include <cstddef>

// ============================================================================
// GuideBehavior -- AI "guide/escort a point-to-point course" state (Behavior family)
// ============================================================================
//
// RTTI: COL .rdata:0x063a91e4 -> ".?AVGuideBehavior@@", numBaseClasses = 2 (self +
// Behavior): single inheritance, no secondary vtable.
//
// Constructor FUN_062cf230: FUN_062d2020, zeroes m_EscortWatcher, builds DirectiveGotoOp at +0x68 and
// DirectiveFollowOp at +0xd8, zeroes m_DestinationWatcher, installs the vptr, then +0x11c = pi/8
// (0x3ec90fdb), +0x114 = -10.0f, +0x118 = 10.0f, zeroes +0x108/+0x44/+0x34, +0x104 = 10.0f,
// +0x38 = 1. The `CMP [this+0xfc],0; JZ` after the vptr store is always taken (dead, as in
// LootBehavior).
// ============================================================================

class CGuideBehavior : public CBehavior  // retail: GuideBehavior
{
public:
    // Retail's ctor argument is the behavior type id (14, "Guide"), pushed by the factory out of
    // the descriptor's +0x04 -- see Behavior::TypeId in common_behavior.h.
    explicit CGuideBehavior(int inTypeID);
    ~CGuideBehavior() override;

    // ------------------------------------------------------------------
    // Vtable (.rdata:0x0639feb4, 27 slots; 0x0639ff20 is LargeShipBehavior's COL).
    //
    //   0  FUN_062cf340  scalar-deleting dtor around FUN_062cf360
    //   1  LAB_062cf3e0  SetContext (`JMP FUN_062d2090`)
    //   3  LAB_062cf3f0  OnEngage (engage)
    //   4  FUN_062cf4f0  OnDisengage (disengage)
    //   5  FUN_062cf530  OnEvaluateReadiness
    //   6  LAB_062cf5e0  Behavior's own evaluate body (`MOV EAX,2; RET 4`), inherited
    //   7  LAB_062cf5f0  OnUpdate -> Update()
    //  10  LAB_062cfc70  OnApplyDirective (apply a DirectiveGuideOp)
    //  21  LAB_062cf300  OnObjectLeftSystem (shared with BaseFollowerBehavior)
    //  24  LAB_062cf2f0  get_target
    // Every other slot is Behavior's own entry.
    // ------------------------------------------------------------------

    // Slot 1, LAB_062cf3e0: `JMP FUN_062d2090` (BindContext), shared with Flee/Cruise/
    // DrasticEvade.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    // Slot 3, LAB_062cf3f0 (Engage): re-arm, capture the manager's Goto (+0x17c) and Follow
    // (+0x1b8) behaviors, hand them m_GotoOp/m_FollowOp and engage both.
    void OnEngage() override;

    // Slot 4, FUN_062cf4f0: disengage both siblings and release their directive bit.
    void OnDisengage() override;

    // Slot 5, FUN_062cf530 (RET 4, argument unread).
    int OnEvaluateReadiness(float value) override;

    // Slot 10, LAB_062cfc70 (RET 4): take a pub::AI::DirectiveGuideOp.
    bool OnApplyDirective(void* directiveOp) override;

    // ------------------------------------------------------------------
    // Slot 7, LAB_062cf5f0 (575 instructions), body in common_guidebehavior.cpp.
    //
    // The per-tick brain of the "guide/escort" behavior: an NPC leads
    // the watched object (m_EscortWatcher, in practice the player) along a course, hands the actual
    // flying to ONE OF TWO SIBLING Behavior objects owned by the manager, and emits a
    // numbered "guide event" to the manager's notification callback whenever the escort's
    // progress crosses a threshold.
    //
    // Structure, in retail order:
    //   1. 062cf5f0-062cf62e  Guards. No m_EscortWatcher -> clear StateFlags bit 0x2 and return
    //      m_UpdateResult = 3. No m_OwnerContext (or, re-tested, no m_EscortWatcher) -> return 3
    //      WITHOUT touching StateFlags. Retail re-reads +0x2c twice more; nothing in between can
    //      change it, so the port evaluates it once.
    //   2. 062cf630-062cf6bd  Refresh the guide destination m_GuideDestination from m_GotoOp.m_GotoKind
    //      (retail reads it at raw offset +0x74 == m_GotoOp+0x0C):
    //        0 -> m_DestinationWatcher's world position via GetIfacePositionOrZero; if m_DestinationWatcher is unset,
    //             clear StateFlags bit 0x2, NotifyBehaviorDone(0xe, 1) and return 2.
    //        1 -> a straight copy of m_GotoOp.Destination (raw +0x78 == m_GotoOp+0x10).
    //        anything else -> m_GuideDestination is left at whatever the last tick put there.
    //   3. 062cf6c0-062cf729  m_ArrivalRadius = m_GotoOp.m_ArrivalRange (raw +0xb8); then three steering
    //      queries on the m_SysMgr+0x14fc element: Clearance (to m_EscortWatcher),
    //      RadialClearance (to m_GuideDestination) and Dist (m_EscortWatcher position to m_GuideDestination).
    //   4. 062cf74e-062cf7ef  Two independent "is the escorted object actually mine" tests,
    //      either of which clears m_EscortFollowing: (a) m_EscortWatcher's get_behavior_id() == 10 and its
    //      get_formation_leader() has the same object id as the m_SysMgr element's own +0x84
    //      ship -- this one also latches bLeaderIsSelf; (b) m_EscortWatcher's id appears in the
    //      +0x1364 sub-object's formation-followers list (FUN_062ec520).
    //   5. 062cf7f1-062cf8b2  m_SampleElapsed accumulates m_DeltaTime until it passes m_SampleInterval
    //      (ctor default 10.0f). On overflow it samples: m_ProgressDelta = previous m_LastSampleDistance - Dist
    //      (distance closed since the last sample, positive == closing), m_ApproachAngleRad =
    //      acos(clamped dot of the escorted ship's negated forward axis with the normalized
    //      m_GuideDestination-minus-its-own-position delta) == how far off-course it is pointing, then
    //      m_LastSampleDistance = Dist and m_SampleElapsed = 0. Only on a sampling tick does step 6 run.
    //   6. 062cf8b4-062cfba5  The event table. Two mirror-image halves selected by m_EscortFollowing:
    //        m_EscortFollowing set  (following): 8 = fell behind hard (m_ProgressDelta < m_ProgressLowThreshold),
    //                                  6 = caught up hard but pointing away (m_ProgressDelta >
    //                                      m_ProgressHighThreshold and m_ApproachAngleRad > m_CourseAngleThreshold),
    //                                  5 = caught up hard and pointing the right way,
    //                                  7 = neither, but Clearance dropped below m_EscortMinClearance.
    //                                  8/6/7 also clear m_EscortFollowing; 5 does not.
    //        m_EscortFollowing clear (leading):  3 = fell behind hard, 1 = caught up and on course and
    //                                  inside m_EscortMaxClearance, 2 = steady but outside m_EscortMaxClearance,
    //                                  4 = the "leader is me" shortcut. 1 and 2 set m_EscortFollowing.
    //      The Dist < RadialClearance byte gates them unevenly (retail's asymmetry):
    //      8/6/7/3/2 are suppressed when it is set, 4's second entry
    //      (via 062cfb2d) REQUIRES it, and 1, 5 and 4's bLeaderIsSelf entry ignore it entirely.
    //      Each event is a NotifyManagerGuideEvent(SelfId, WatchedId, Code, Clearance, m_GuideDestination).
    //   7. 062cfa15 / 062cfba7  Hand off to a sibling: m_EscortFollowing set -> m_FollowDelegate drives and
    //      m_GotoDelegate is parked; m_EscortFollowing clear -> the reverse. A transition disengages the
    //      outgoing one (slot 4), pushes this class's matching directive struct into the
    //      incoming one (slot 10) and engages it (slot 3); no transition just writes
    //      m_DeltaTime into the active one's own +0x1c and ticks it (slot 7).
    //   8. 062cfbc7-062cfc66  Termination test: if the radial clearance to m_GuideDestination exceeds
    //      m_ArrivalRadius, or the intercept clearance to m_EscortWatcher exceeds m_GotoOp.m_TetherNearRange (raw
    //      +0xc8), the directive is still running -> m_UpdateResult = 1. Otherwise clear
    //      StateFlags bit 0x2, NotifyBehaviorDone(0xe, 0) and finish with m_UpdateResult = 2.
    //      (m_GotoDelegate's slot-7 result == 2 skips straight to the intercept test.)
    //
    // Compare polarity: the pair at 062cfab4-062cfad0 runs two compares through one AH -- the
    // first FNSTSW feeds `TEST AH,0x41`/`JNZ` (strictly greater), the second `TEST AH,0x5`/`JP`
    // (not less) and, at 062cfb3d, `TEST AH,0x1` (C0 of that second compare).
    //
    // Retail oddities kept: the `TEST ECX,ECX; JNZ` at 062cf66d is dead (ECX is zero since
    // 062cf635), and event 5's arm alone skips the Dist<RadialClearance suppression and
    // leaves m_EscortFollowing alone.
    int Update();

    // Slot 7: IBehaviorManager::UpdateBehaviorTick dispatches through vtable +0x1c.
    int OnUpdate() override { return Update(); }
    // ------------------------------------------------------------------

    // Slot 21, LAB_062cf300 (RET 4), the same body as BaseFollowerBehavior's slot 21 on this
    // class's own +0x2c: release m_EscortWatcher when its object id equals the argument.
    void OnObjectLeftSystem(void* arg) override;

    // Slot 24, LAB_062cf2f0: m_EscortWatcher's object (target - 8) or null.
    IObjRW const* GetTarget() override;

private:
    // FUN_062d2a70, `__thiscall bool(IBehaviorManager*, uint, uint, int, float, Vector const*)`, RET 0x14 --
    // the lead-event sibling of IBehaviorManager::NotifyFollowEvent (062d29c0) and
    // NotifyTetherEvent (062d2a10). ALL FOUR of its XREFs (062cf9b3/062cfa09/062cfb1f/062cfba2)
    // are inside Update() above. Retail: false unless Sys->Targeting.m_AttackState (+0x1434) is
    // nonzero and the current behavior index (+0xc0) is 0xe (Guide's own dispatch slot); then
    // m_ContentCbPtr (+0x110) slot 2 lead_object_event with the five arguments and true, or, with
    // no callback, Sys->ExternalIface->is_player() (+0xbc) for effect and false.
    static bool NotifyManagerGuideEvent(IBehaviorManager* behaviorMgr, unsigned selfID, unsigned watchedID,
                                        int eventCode, float clearance, Vector const* point);

    // The eight guide-event call sites in Update() are byte-identical apart from the event
    // code, so they are factored into this one helper. It reproduces retail's own evaluation
    // ORDER as well as its arguments: the m_SysMgr element's own +0x84 ship is asked for its
    // id FIRST (retail parks it in EBX), then the escorted object, then the manager call --
    // which matters because both are virtual calls on live game objects, not pure getters the
    // compiler may reorder.
    void FireGuideEvent(IObjRW* watched, AITarget* navElem, int eventCode, float clearance);

public:
    // ------------------------------------------------------------------
    // Fields, ascending offset; +0x04..+0x29 is Behavior's. Retail size 0x124.
    // ------------------------------------------------------------------

    BaseWatcher m_EscortWatcher;       // +0x2c (ends +0x34). Zeroed by ctor; cleared by dtor. The
                                 // escorted object.
    float m_GuideRange;               // +0x34. Ctor 0. OnApplyDirective copies DirectiveGuideOp::m_GuideRange;
                                  // OnEvaluateReadiness passes it to FUN_062e4500 as the range.
    unsigned char m_StartFollowing;        // +0x38. Set to 1 by ctor. OnApplyDirective overwrites it from
                                  // DirectiveGuideOp::m_StartFollowing; OnEngage seeds m_EscortFollowing from it.
    unsigned char Pad39[0x3c - 0x39];
    float m_EscortMaxClearance;                // +0x3c. OnApplyDirective: m_GotoParams.m_TetherNearRange
                                   // (062cfd62). Update() compares the intercept clearance with
                                   // it (062cfac3).
    unsigned m_TetherFarRangeBits;  // +0x40. OnApplyDirective: m_GotoParams.m_TetherFarRange as a raw
                                   // dword (062cfd68). No reader found.
    float m_EscortMinClearance;                // +0x44. Zeroed by ctor; written by OnEngage /
                                   // OnApplyDirective from a vector magnitude. Update() compares
                                   // the intercept clearance with it (062cf9be).
    Vector m_GuideDestination;               // +0x48..+0x54. The live "guide destination" point. Update()
                                   // refreshes it each tick (062cf637-062cf6bd) either from m_DestinationWatcher's
                                   // world position or from m_GotoOp.Destination, then uses it as the
                                   // reference point for every clearance/distance query and passes
                                   // its address as the 5th argument of every guide event.
    float m_ArrivalRadius;                // +0x54. Update() reloads it from m_GotoOp.m_ArrivalRange every tick
                                   // (062cf6c0, a raw dword copy from +0xb8) and compares the radial
                                   // clearance against it to decide whether the directive is done.
    float m_ProgressDelta;                // +0x58. Written only on a sampling tick (062cf81a): the previous
                                   // m_LastSampleDistance minus the current distance, i.e. how much ground was
                                   // closed since the last sample. Drives the guide event table.
    float m_ApproachAngleRad;                // +0x5c. Written only on a sampling tick (062cf894): the acos of
                                   // the clamped dot between the escorted ship's negated forward axis
                                   // and the normalized delta to m_GuideDestination -- an angle in radians,
                                   // compared against m_CourseAngleThreshold.
    // +0x60/+0x64: the manager's Goto (m_BehaviorDispatchTable entry 2, +0x17c) and Follow
    // (entry 17, +0x1b8) behaviors, captured by OnEngage. Update drives them through slots
    // 3/4/7/10 and their +0x1c delta, handing m_GotoDelegate &m_GotoOp and m_FollowDelegate
    // &m_FollowOp, alternating by m_EscortFollowing.
    CBehavior* m_GotoDelegate;
    CBehavior* m_FollowDelegate;

    pub::AI::CDirectiveGotoOp m_GotoOp;    // +0x68, ends +0xd8.
    pub::AI::CDirectiveFollowOp m_FollowOp; // +0xd8, ends +0xfc.

    BaseWatcher m_DestinationWatcher;        // +0xfc (ends +0x104). Zeroed by ctor; cleared by dtor.
    float m_SampleInterval;               // +0x104. Ctor 10.0f; OnApplyDirective:
                                   // DirectiveGuideOp::m_SampleInterval.
    float m_SampleElapsed;                // +0x108. Zeroed by ctor; Update() adds m_DeltaTime
                                    // (062cf8a5). The sampling-period accumulator.
    float m_LastSampleDistance;                 // +0x10c. Not touched by ctor. Distance to
                                     // m_GuideDestination at the last sampling tick.
    float m_Field110;                  // +0x110. Not touched by ctor. OnApplyDirective FILDs DirectiveGuideOp::m_FieldAC
                                     // into it; no reader
    float m_ProgressLowThreshold;                // +0x114. Ctor -10.0f; OnApplyDirective:
                                       // DirectiveGuideOp::m_ProgressLowThreshold.
    float m_ProgressHighThreshold;                // +0x118. Ctor 10.0f; OnApplyDirective:
                                        // DirectiveGuideOp::m_ProgressHighThreshold.
    float m_CourseAngleThreshold;            // +0x11c. Ctor pi/8; OnApplyDirective:
                                         // DirectiveGuideOp::m_CourseAngleThreshold.
    unsigned char m_EscortFollowing;               // +0x120. The "escort is following me" latch that picks
                                          // which delegate drives; seeded from m_StartFollowing by OnEngage.
};

static_assert(offsetof(CGuideBehavior, m_EscortWatcher) == 0x2c, "CGuideBehavior::EscortWatcher offset");
static_assert(offsetof(CGuideBehavior, m_GuideRange) == 0x34, "CGuideBehavior::GuideRange offset");
static_assert(offsetof(CGuideBehavior, m_StartFollowing) == 0x38, "CGuideBehavior::bStartFollowing offset");
static_assert(offsetof(CGuideBehavior, m_EscortMaxClearance) == 0x3c, "CGuideBehavior::EscortMaxClearance offset");
static_assert(offsetof(CGuideBehavior, m_TetherFarRangeBits) == 0x40, "CGuideBehavior::TetherFarRangeBits offset");
static_assert(offsetof(CGuideBehavior, m_EscortMinClearance) == 0x44, "CGuideBehavior::EscortMinClearance offset");
static_assert(offsetof(CGuideBehavior, m_GuideDestination) == 0x48, "CGuideBehavior::GuideDestination offset");
static_assert(offsetof(CGuideBehavior, m_ArrivalRadius) == 0x54, "CGuideBehavior::ArrivalRadius offset");
static_assert(offsetof(CGuideBehavior, m_ProgressDelta) == 0x58, "CGuideBehavior::ProgressDelta offset");
static_assert(offsetof(CGuideBehavior, m_ApproachAngleRad) == 0x5c, "CGuideBehavior::ApproachAngleRad offset");
static_assert(offsetof(CGuideBehavior, m_GotoDelegate) == 0x60, "CGuideBehavior::GotoDelegate offset");
static_assert(offsetof(CGuideBehavior, m_FollowDelegate) == 0x64, "CGuideBehavior::FollowDelegate offset");
static_assert(offsetof(CGuideBehavior, m_GotoOp) == 0x68, "CGuideBehavior::GotoOp offset");
static_assert(offsetof(CGuideBehavior, m_FollowOp) == 0xd8, "CGuideBehavior::FollowOp offset");
static_assert(offsetof(CGuideBehavior, m_DestinationWatcher) == 0xfc, "CGuideBehavior::DestinationWatcher offset");
static_assert(offsetof(CGuideBehavior, m_SampleInterval) == 0x104, "CGuideBehavior::SampleInterval offset");
static_assert(offsetof(CGuideBehavior, m_SampleElapsed) == 0x108, "CGuideBehavior::SampleElapsed offset");
static_assert(offsetof(CGuideBehavior, m_LastSampleDistance) == 0x10c, "CGuideBehavior::LastSampleDistance offset");
static_assert(offsetof(CGuideBehavior, m_Field110) == 0x110, "CGuideBehavior::Field110 offset");
static_assert(offsetof(CGuideBehavior, m_ProgressLowThreshold) == 0x114, "CGuideBehavior::ProgressLowThreshold offset");
static_assert(offsetof(CGuideBehavior, m_ProgressHighThreshold) == 0x118, "CGuideBehavior::ProgressHighThreshold offset");
static_assert(offsetof(CGuideBehavior, m_CourseAngleThreshold) == 0x11c, "CGuideBehavior::CourseAngleThreshold offset");
static_assert(offsetof(CGuideBehavior, m_EscortFollowing) == 0x120, "CGuideBehavior::bEscortFollowing offset");

// Retail object size from the factory's `PUSH 0x124` before operator_new.
static_assert(sizeof(CGuideBehavior) == 0x124, "CGuideBehavior size == retail operator_new(0x124)");

