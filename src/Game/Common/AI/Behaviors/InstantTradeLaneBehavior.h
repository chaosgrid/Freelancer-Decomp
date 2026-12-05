// InstantTradeLaneBehavior: the AI behavior that runs a ship through a trade lane.
//
// Multiple inheritance of Behavior and IObjAffect::RequestCB (at +0x2c), like DockBehavior; the
// factory allocates 0x5c bytes. The RTTI and constructor notes are below the includes.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class InstantTradeLaneBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"  // Behavior
#include "Common/IObjInspectImpl.h"     // IObjAffect::RequestCB
#include "Common/INIReader.h"       // Vector

#include <cstddef>

// ============================================================================
// InstantTradeLaneBehavior -- AI trade-lane state machine (Behavior family)
// ============================================================================
//
// RTTI: COL .rdata:0x063a9138 -> ".?AVInstantTradeLaneBehavior@@" (.data:0x063ec00c), CHD
// 0x063a918c numBaseClasses = 3: [self, Behavior (BCD 0x063a8c78, COMDAT-shared with
// DockBehavior's), IObjAffect::RequestCB (BCD 0x063a914c, mdisp 0x2c, attributes 9)].
// Secondary COL .rdata:0x063a919c (offset 0x2c).
//
// Constructor FUN_062cee50: FUN_062d2020, then the vptrs (PTR_FUN_0639fe44 at +0,
// PTR_LAB_0639fe38 at +0x2c) and nothing else; the port zero-initialises the fields anyway.
// Sole factory FUN_062d1af0 allocates 0x5c.
//
// Destructor: slot 0 is the shared thunk FUN_062c7090 (7 vtables), which goes straight to
// FUN_062d2080; no own cleanup.
//
// Primary vtable .rdata:0x0639fe44 (27 slots). Own entries:
//   1  LAB_062cee70  SetContext (RET 0xc)
//   3  FUN_062cef10  TurnOff
//   4  FUN_062cef40  RequestExitTradeLane
//   5  LAB_062ceeb0  UpdateMode
//   7  LAB_062cefb0  Update
//  10  LAB_062cf0f0  AttachDirective
//  22  LAB_062cf1d0  HandleTargetEvent
// The rest are Behavior's entries or ICF stubs.
// Secondary vtable .rdata:0x0639fe38 (RequestCB, 1 slot): LAB_062cf150 OnResult.
// ============================================================================

// InstantTradeLaneBehavior::m_LaneState (+0x30), the state Update (LAB_062cefb0) switches on. States
// 1 and 2 are never entered; anything above 6 runs like 1.
enum ItlState
{
    ITL_STATE_START = 0,     // OnEngage's value: looks up the lane (get_lane_start)
    ITL_STATE_ENTER = 3,     // lane found / request granted: go_tradelane, then directive result BEHAVIOR_INSTANT_TRADE_LANE
    ITL_STATE_IN_LANE = 4,    // go_tradelane succeeded; travelling
    ITL_STATE_LEFT_LANE = 5,  // the ship left the lane (event 4, enteringLane == 0): finishes with result 0
    ITL_STATE_FAILED = 6,    // request refused or go_tradelane failed: finishes with result 2
};
// Behavior (0x2c bytes) comes first, so the RequestCB vptr lands at +0x2c and m_LaneState at +0x30.
// retail: InstantTradeLaneBehavior
class CInstantTradeLaneBehavior : public CBehavior, public IObjAffect::CRequestCB
{
public:
    // Retail's ctor argument is the behavior type id (9, "InstantTradeLane"), forwarded to Behavior's ctor.
    explicit CInstantTradeLaneBehavior(int inTypeID);

    // Slot 0 is the shared thunk; FUN_062d2080 (~Behavior) runs after this body.
    ~CInstantTradeLaneBehavior() override;

    // Slot 1, LAB_062cee70, RET 0xc (.text:062ceea2): BindContext (FUN_062d2090) with all
    // three parameters; on success (`CMP AL,CL; JZ` skips otherwise) clears the cached lane
    // state. Returns BindContext's bool.
    bool SetContext(IObjRW* param1, IBehaviorManager* param2, SystemManager* param3);

    // Slot 3, FUN_062cef10: with a target, SetAvoidanceAllowed(0, 3).
    void TurnOff();

    // Slot 4, FUN_062cef40 (.text:062cef66-062cef87):
    //   CObject const* Obj = m_OwnerContext->cobject();        // vtbl+0x150,
    //                                                       // IObjInspect slot 84
    //   CShip* Ship = (Obj && (Obj->m_ObjectClass & 0x503) == 0x503)
    //                     ? (CShip*)Obj : nullptr;          // +0x4c IS CObject::
    //                                                       // m_ObjectClass, Object.h
    //   Ship->request_exit_tradelane();                     // called unconditionally
    void RequestExitTradeLane();

    // Slot 5, LAB_062ceeb0:
    //   mode = 2;
    //   if (m_OwnerContext) {
    //       if (m_InTradeLane) mode = 1;
    //       if (m_EntranceRing) {
    //           uint Type = 0; m_EntranceRing->get_type(Type);   // vtbl+0x88, slot 34
    //           if (Type & 0x80) mode = 1;                     // low byte's sign bit
    //       }
    //   }
    //   if (bDisabled) mode = 3;
    //   Readiness = mode;
    // Retail reads only the low byte of get_type's result and branches on JNS
    // (.text:062ceee1-062ceee7), so the predicate is `Type & 0x80`.
    int UpdateMode();   // returns the mode in EAX, RET 4

    // Slot 7, LAB_062cefb0 (124 instructions), switch on m_LaneState:
    //   state 0: `m_OwnerContext->get_lane_start(m_EntranceRing, OutLane, m_LaneStart3c, m_LaneEnd48)`.
    //            Nonzero -> m_UpdateResult = 3, return 3. Zero (`JZ` is the success path) ->
    //            m_ExitRing = OutLane, m_LaneState = 3, m_LaneRequestActive = 1, m_Flag55 = 0, m_UpdateResult = 1,
    //            return 1. Skipped when m_ExitRing is already set.
    //   state 3: go_tradelane(m_EntranceRing, m_ExitRing, 1, m_LaneSpeed) on m_OwnerContext's
    //            IObjAffect. Zero -> m_BehaviorMgr->QueueNotification(m_OwnerContext, 0, 0.0f),
    //            m_UpdateResult = 0, m_InTradeLane = 1, m_LaneState = 4, return 0. Nonzero -> m_LaneState = 6,
    //            m_UpdateResult = 1, return 1.
    //   states 5/6: StateFlags |= 1, RequestExitTradeLane(), SetDirectiveResult(9,
    //            state 6 ? 2 : 0); m_UpdateResult = 2.
    //   states 1/2/4 and above 6: m_UpdateResult = 1, no other effect.
    int Update();

    // Slot 7: IBehaviorManager::UpdateBehaviorTick dispatches through vtable +0x1c.
    int OnUpdate() override { return Update(); }

    // The other own slots of .rdata:0639fe44.
    void OnEngage() override { TurnOff(); }                                   // 3  FUN_062cef10
    void OnDisengage() override { RequestExitTradeLane(); }                      // 4  FUN_062cef40
    int OnEvaluateReadiness(float) override { return UpdateMode(); }                     // 5  LAB_062ceeb0 (RET 4)
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override                                   // 10 LAB_062cf0f0
    { return AttachDirective(static_cast<pub::AI::CDirectiveInstantTradelaneOp const*>(directiveOp)); }
    void OnEvent(BehaviorManagerEvent const* event) override { HandleTargetEvent(event); } // 22 LAB_062cf1d0

    // Slot 10, LAB_062cf0f0: resolves m_EntranceRing / m_ExitRing through FUN_062e74a0
    // (SystemManagerTimerTable::FindVerifiedObject) on m_SysMgr+0x34, twice.
    bool AttachDirective(pub::AI::CDirectiveInstantTradelaneOp const* op);

    // Slot 22, LAB_062cf1d0: if the event's tag == 4, its first payload byte == 0 and
    // m_OwnerContext->get_id() equals payload +0xc, m_LaneState = 5 (regardless of m_EntranceRing);
    // then, with m_EntranceRing set, m_OwnerContext->RequestCancel(2, &m_EntranceRing->get_id(), 0).
    void HandleTargetEvent(BehaviorManagerEvent const* event);

    // RequestCB slot 0, LAB_062cf150 (47 instructions): `this` arrives adjusted to +0x2c.
    // Param3 != -1 -> m_LaneRequestActive = 1, m_LaneState = 3; else m_LaneState = 6 and, with m_LaneRequestActive, the same
    // RequestCancel as HandleTargetEvent.
    bool OnResult(int param1, int param2, int param3) override;

    // ------------------------------------------------------------------
    // Fields; retail size 0x5c. +0x04..+0x29 is Behavior's; +0x2c is
    // the RequestCB vptr.
    // ------------------------------------------------------------------

    int m_LaneState;              // +0x30. ItlState: Update's switch; OnEngage 0, Update/OnResult/HandleTargetEvent
                                // 3/4/5/6

    // +0x34: the ring the ship enters the lane at -- get_lane_start's `Self` and go_tradelane's
    // m_EntranceRing; get_type / get_id are called on it. AttachDirective() resolves it from the
    // op's m_TradeLaneID.
    IObjInspect const* m_EntranceRing;

    // +0x38: go_tradelane's m_ExitRing. AttachDirective() resolves it from the op's m_ExitRingID;
    // when that is 0, Update's state 0 fills it from get_lane_start's OutLane (.text:062cf02f).
    IObjInspect const* m_ExitRing;

    // +0x3c / +0x48: get_lane_start's OutStart / OutEnd (arguments 3 / 4 by the push order at
    // .text:062ceffe-062cf005).
    Vector m_LaneStart3c;
    Vector m_LaneEnd48;
    unsigned char m_InTradeLane; // +0x54. Set when go_tradelane succeeds (state 4); exit then calls
                                // request_exit_tradelane; readiness 1
    unsigned char m_Flag55;       // +0x55. Only ever zeroed; OnResult cancels the lane request when it or m_LaneRequestActive is set
                                // (.text:062cf17b)
    unsigned char m_LaneRequestActive; // +0x56. Set on entering state 3 (lane found or granted); a refused OnResult then
                                      // cancels the lane request
    float m_LaneSpeed;              // +0x58. Set by AttachDirective() from the op's m_LaneSpeed;
                                 // go_tradelane's fourth argument (Server's Ship body
                                 // .text:06d028c0 forwards it as CShip::go_tradelane's Speed).
};

static_assert(offsetof(CInstantTradeLaneBehavior, m_LaneState) == 0x30, "CInstantTradeLaneBehavior::LaneState offset");
static_assert(offsetof(CInstantTradeLaneBehavior, m_EntranceRing) == 0x34, "CInstantTradeLaneBehavior::EntranceRing offset");
static_assert(offsetof(CInstantTradeLaneBehavior, m_ExitRing) == 0x38, "CInstantTradeLaneBehavior::ExitRing offset");
static_assert(offsetof(CInstantTradeLaneBehavior, m_LaneStart3c) == 0x3c, "CInstantTradeLaneBehavior::LaneStart3c offset");
static_assert(offsetof(CInstantTradeLaneBehavior, m_LaneEnd48) == 0x48, "CInstantTradeLaneBehavior::LaneEnd48 offset");
static_assert(offsetof(CInstantTradeLaneBehavior, m_InTradeLane) == 0x54, "CInstantTradeLaneBehavior::bInTradeLane offset");
static_assert(offsetof(CInstantTradeLaneBehavior, m_Flag55) == 0x55, "CInstantTradeLaneBehavior::Flag55 offset");
static_assert(offsetof(CInstantTradeLaneBehavior, m_LaneRequestActive) == 0x56, "CInstantTradeLaneBehavior::bLaneRequestActive offset");
static_assert(offsetof(CInstantTradeLaneBehavior, m_LaneSpeed) == 0x58, "CInstantTradeLaneBehavior::LaneSpeed offset");
static_assert(sizeof(CInstantTradeLaneBehavior) == 0x5c, "CInstantTradeLaneBehavior size (operator_new(0x5c) in the factory)");
