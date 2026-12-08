// DockBehavior: the AI docking-maneuver state machine.
//
// Multiple inheritance of Behavior and IObjAffect::RequestCB (at +0x2c); size 0x470. The RTTI,
// state table and layout notes are below the includes.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DockBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"  // Behavior
#include "Common/IObjInspectImpl.h"     // IObjAffect::RequestCB
#include "Common/PubAI.h"       // pub::AI::DirectiveDockOp, pub::AI::DirectiveGotoOp
#include "Common/AISteer.h"
#include "Common/Csys.h"      // Matrix (LookMatrixYup output, see Orient3d8 below)
#include "AI/Ideas/Idea.h"  // AfterburnerIdea (GotoDirectiveHandle)
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"
#include "AI/Ideas/SplineMoveIdea.h"
#include "ProximityWatcher.h" // ProximityWatcher

#include <cstddef>

// ============================================================================
// DockBehavior -- AI docking-maneuver state machine (Behavior family)
// ============================================================================
//
// RTTI: COL .rdata:0x063a8c4c -> ".?AVDockBehavior@@" (.data:0x063ebe04); BaseClassArray
// @ 0x063a8ca8 = [ DockBehavior, Behavior (mdisp 0), IObjAffect::RequestCB (mdisp 0x2c) ]:
// multiple inheritance, not BaseFollowerBehavior. The second COL (.rdata:0x063a8cc8,
// offset 0x2c) belongs to the RequestCB vtable, which the ctor FUN_062c2e60 stamps at +0x2c
// (PTR_LAB_0639f498) after the primary at +0 (PTR_FUN_0639f4a4). InstantTradeLaneBehavior
// has the same Behavior + RequestCB(0x2c) shape.
//
// Size 0x470 (factory .text:062d1a07). FUN_062c4900 (UpdateApproachTail, called from
// Update's tail at .text:062c3cea) and FUN_062c3d10 (the ten-case EnterState; also called
// from the RequestCB slot LAB_062c53f0 with this-0x2c and from slots 3/4/22) are this
// class's own members: they write up to +0x46c, past FormationBehavior's 0x2b8.
// ============================================================================

// DockBehavior::m_DockState (+0x320), the state EnterState (FUN_062c3d10) switches into and
// UpdateApproachTail / CheckCanProceed switch on. The final approach runs over the three dock
// hardpoints from the outer one (m_InterceptPoint) through the middle one (m_DestPoint) to the
// dock point (m_DockPoint).
enum DockState
{
    DOCK_STATE_IDLE = 0,         // Disengage / OnApplyDirective leave it here
    DOCK_STATE_GOTO = 1,         // flying to the target under the Goto behavior (navPilotPtr)
    DOCK_STATE_APPROACH = 2,     // flying to m_InterceptPoint with the Move / Face ideas
    DOCK_STATE_REQUEST = 3,      // UpdateApproachTail issues the dock request (RequestEvent)
    DOCK_STATE_AWAIT_REPLY = 4,   // stopped while the request is pending (m_RequestPending); OnResult answers
    DOCK_STATE_OUTER_POINT = 6,  // to the outer hardpoint in m_InterceptOrient; a lane ring or gate faces m_DestPoint
    DOCK_STATE_MIDDLE_POINT = 7, // to the middle hardpoint in m_DestOrient (skipped with m_StraightApproach)
    DOCK_STATE_SPLINE = 8,       // trade lane / jump gate final approach on the spline (m_SplineMove)
    DOCK_STATE_DOCK_POINT = 9,   // the last move onto the dock point; a lane ring then starts go_tradelane
    DOCK_STATE_IN_TRADELANE = 10, // after a successful go_tradelane, until the lane is left
    DOCK_STATE_COOLDOWN = 0xb,   // waits m_CooldownTimer, then Disengage + RecomputeApproach
    DOCK_STATE_DONE = 0xc,       // finishes with DIRECTIVE_RESULT_COMPLETED
    DOCK_STATE_FAILED = 0xd,     // finishes with DIRECTIVE_RESULT_FAILED
};

// Behavior (0x2c bytes) comes first, so the RequestCB vptr lands at +0x2c and the
// sub-objects start at +0x30.
class CDockBehavior : public CBehavior, public IObjAffect::CRequestCB  // retail: DockBehavior
{
public:
    // Retail's ctor argument is the behavior type id (7, "Dock"), forwarded to Behavior's ctor.
    explicit CDockBehavior(int inTypeID);

    // ------------------------------------------------------------------
    // Primary vtable (.rdata:0x0639f4a4, 27 slots); unlisted slots are Behavior's ICF-folded
    // base entries:
    //   0  (0x00) FUN_062c3020        scalar-deleting-dtor thunk (real dtor FUN_062c30d0)
    //   1  (0x04) LAB_062c31c0        SetContext()
    //   3  (0x0c) LAB_062c3720        RecomputeApproach()
    //   4  (0x10) LAB_062c3910        Disengage()
    //   5  (0x14) LAB_062c35c0        SetModeFromFlags()
    //   6  (0x18) LAB_062c35f0        CheckClearanceProgress()
    //   7  (0x1c) LAB_062c3b70        Update()
    //  10  (0x28) FUN_062c3370        OnApplyDirective() (apply DirectiveDockOp)
    //  11  (0x2c) LAB_062c3000        IsClearanceState()
    //  12  (0x30) LAB_062c5540        SubmitGotoDirective()
    //  13  (0x34) LAB_062c5650        set_throttle
    //  14  (0x38) LAB_062c5670        SetCruise
    //  16  (0x40) LAB_062c5690        SetAfterburner
    //  17  (0x44) LAB_062c56b0        SlideStrafeBurst
    //  21  (0x54) FUN_062c2f60        OnObjectLeftSystem() (drop watchers on id)
    //  22  (0x58) LAB_062c54b0        OnWatchedObjectDestroyed()
    //  24  (0x60) LAB_062c2fe0        GetWatchedRawBlock()
    //  26  (0x68) LAB_062c2fe0        same target as slot 24
    //
    // Secondary vtable (.rdata:0x0639f498, IObjAffect::RequestCB at +0x2c), 1 slot:
    //   0  (0x00) LAB_062c53f0        OnResult()
    // ------------------------------------------------------------------

    // FUN_062c30d0: member teardown in reverse declaration order (six
    // BaseWatcher destructors) and FUN_062d2080 (~Behavior) -- all compiler-generated.
    ~CDockBehavior() override;

    // Slot 5, LAB_062c35c0: mode = (StateFlags & 0x2) ? 1 : 2, 3 if bDisabled; stored in
    // Readiness and returned (RET 4).
    int SetModeFromFlags();

    // Slot 11, LAB_062c3000: m_DockState is none of OUTER_POINT, MIDDLE_POINT, SPLINE and
    // IN_TRADELANE.
    bool IsClearanceState() const;

    // Slots 24 and 26, LAB_062c2fe0: m_TargetWatcher's watched pointer minus 8, or null.
    IObjRW* GetWatchedRawBlock() const;

    // Slot 7, LAB_062c3b70 (RET 0): early outs 2/3, the player-owner docking-target
    // health latch (m_LaneDisruptedNotified, IObjAffect PlayShipVoice), release of both Ideas while the target
    // moves faster than sqrt(0.3), else the +0x450 proximity watcher (FUN_062c2af0 /
    // FUN_062c2d90) and UpdateApproachTail.
    int Update();

    // FUN_062c4900, not a vtable slot: the tail half of Update(), its only caller
    // (.text:062c3cea, unadjusted this). Returns the tri-state left in m_UpdateResult
    // (0 = done/idle, 1 = continue, 2 = give up).
    int UpdateApproachTail();

    // Slot 7: IBehaviorManager::UpdateBehaviorTick dispatches through vtable +0x1c.
    int OnUpdate() override { return Update(); }

    // The other slots of the vftable (.rdata:0639f4a4).
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;                // 10 FUN_062c3370 (RET 4)
    void OnObjectLeftSystem(unsigned int leftID) override;                            // 21 FUN_062c2f60 (RET 4)
    void OnEngage() override { RecomputeApproach(); }                       // 3  LAB_062c3720
    void OnDisengage() override { Disengage(); }                               // 4  LAB_062c3910
    int OnEvaluateReadiness(float) override { return SetModeFromFlags(); }             // 5  LAB_062c35c0 (RET 4)
    EvaluateResult Evaluate(unsigned int) override                       // 6  LAB_062c35f0 (RET 4)
    { return (EvaluateResult)CheckClearanceProgress(); }
    bool AllowUserSteering() override { return IsClearanceState(); }                // 11 LAB_062c3000
    void SetDirection(Vector const& dir) override { SubmitGotoDirective(dir); } // 12 LAB_062c5540
    // 13 LAB_062c5650 / 14 LAB_062c5670: `ECX = [this+0x2f0]; if (ECX) JMP [[ECX]+0x34/+0x38]`
    // with the argument passed through -- forwarded to the Goto pilot when there is one.
    void SetThrottle(float throttle) override;
    void SetCruise(bool on) override;
    // 16 LAB_062c5690 / 17 LAB_062c56b0: `if ([this+0x2f0]) JMP FUN_062d2110 / FUN_062d21b0`
    // with this unchanged -- Behavior's own bodies, only while a pilot is attached.
    void SetAfterburner(bool on) override;
    void SlideStrafeBurst(StrafeDir dir) override;
    void OnEvent(BehaviorManagerEvent const* event) override { OnWatchedObjectDestroyed(event); } // 22 LAB_062c54b0

    // FUN_062c3590, `RET 4`, sole caller FleeBehavior::Perform (.text:062c7403):
    // `REP MOVSD` of 0xb dwords from this+0x2f4 (m_DockOp) into *Out, then
    // `(StateFlags >> 1) & 1`.
    bool CopyDockOp(pub::AI::CDirectiveDockOp* out) const;
    // 24 / 26: both LAB_062c2fe0 -- m_TargetWatcher's object (target - 8) or null.
    IObjRW const* GetTarget() override { return GetWatchedRawBlock(); }
    IObjRW* GetDockTarget() override { return GetWatchedRawBlock(); }

    // IObjAffect::RequestCB override, the secondary vtable's only slot (LAB_062c53f0);
    // reaches EnterState and FUN_062c50e0 with this-0x2c.
    bool OnResult(int requestEvent, int response, int dockPortIndex) override;

    // Slot 1, LAB_062c31c0. The binder FUN_062d2090 (false when m_P1 or m_P3 is null) gates the
    // rest: resets m_InTradeLane/m_LaneDisruptedNotified, SetContext on Move/B/C with
    // (m_OwnerContext, m_SysMgr, raw manager), zeroes Opaque444 (+0x444..+0x44c) and
    // StateFlags bit 0x2, and when the "hpmount" hardpoint lookup fails rebuilds
    // m_DestOrient from the m_SysMgr's own target. Returns the binder's result.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* systemManager) override;

    // Slot 3, LAB_062c3720. Early-outs to `EnterState(DOCK_STATE_FAILED)` if
    // m_TargetWatcher's watched block is gone; otherwise resets several per-tick
    // fields (m_DockPortIndex=-1, m_StraightApproach=0, m_BrakingDistance via FUN_062e5af0/
    // FUN_062e5ab0*3.0, SetAvoidanceAllowed(1,3) via FUN_062d21d0), then branches on
    // m_TargetType's sign bit: if clear, calls m_OwnerContext's vtbl+0x138
    // "get transform" (writes Opaque388/m_ApproachDirection/an intercept-point out-param),
    // builds m_DestOrient via LookMatrixYup, and updates
    // Move via FUN_062d4e50 with the watched block's vtbl+0x20 result;
    // if set and bit 0x40 set, tail-calls FUN_062c50e0.
    // Finally checks m_OwnerContext's vtbl+0xbc "is threatening" bool and a
    // distance-squared-vs-DAT_063fc518 test on the watched block's position to
    // decide DOCK_STATE_FAILED vs DOCK_STATE_GOTO, then FUN_062d5a80 on Move and a
    // PI-shaped dword store to +0x46c.
    void RecomputeApproach();

    // Slot 4, LAB_062c3910, the "give up the maneuver" routine.
    //   * DOCK_STATE_IDLE: short tail LAB_062c3afc -- return unless m_ApproachCleared;
    //     else reset m_TerminalType/m_RequestedDockPortIndex/m_ApproachCleared and cancel
    //     the owner's request.
    //   * Otherwise lock_maneuvers(false) and release navPilotPtr, then by m_TargetType's
    //     sign bit: set -> Move.SetStopStyle(2) (FUN_062d88b0), the m_InTradeLane/m_TradeLaneExited
    //     gated CShip::request_exit_tradelane and the m_RequestPending gated cancel; clear ->
    //     SetStopStyle(2 when the owner is the player in DOCK_STATE_GOTO, else 0) and,
    //     unless StateFlags bit 0, the resets.
    //   * Shared tail LAB_062c3a9e: clear m_RequestPending/m_InTradeLane, m_GotoDirective vtbl+0x10,
    //     Face.Commit(), Move.Commit(), SetAvoidanceAllowed(1,3),
    //     gunGroups.SetShieldActive(1) (FUN_062e9a60), FUN_062d20f0, m_DockState = 0.
    //     GotoWatcherPtr is not cleared here.
    void Disengage();

    // Slot 6, LAB_062c35f0. Returns 1 or 2 (an EvaluateResult, hence int). 1 if
    // m_InTradeLane; 2 without a target. Otherwise the target's type bits decide
    // (0x600de0 / 0x8c0 / 0x120, or for bases FindObjectDockingAtBase, FUN_062e7400)
    // whether a speed/facing check follows (vtbl+0x40 against DAT_06399408, vtbl+0x4
    // squared against DAT_0639f484): 1 if both pass, else 2.
    int CheckClearanceProgress();

    // Slot 12, LAB_062c5540. No-op without navPilotPtr. When the squared magnitude of
    // ReferencePoint compares unordered against DAT_06399408, forwards it to navPilotPtr's
    // vtbl+0x30. Otherwise builds a pub::AI::DirectiveGotoOp (m_ArrivalRange from DAT_063ebdb4,
    // arrival radii from m_ProxWatcher, destination from the intercept point at +0x3cc when
    // m_TargetType & 0xc0, else the watched object's position) and submits it via
    // navPilotPtr vtbl+0x28.
    void SubmitGotoDirective(Vector const& referencePoint);

    // Slot 22, LAB_062c54b0. A notification-message handler:
    // `event->type` (+0) selects between two "is this about MY watched
    // object" identity checks against `event->data` (+4) -- type 4 checks
    // a flag byte plus two vtbl+0x20 "get id" calls (m_OwnerContext's and
    // m_TargetWatcher's watched-block's) against data+0xc/+0x10; type 3 checks
    // m_SysMgr's nested +0x14fc/+0x84 sub-object's own vtbl+0x20 result
    // against data+8. On a match, sets m_TradeLaneExited=1 and calls
    // `EnterState(DOCK_STATE_DONE)`. Any other type, or a non-matching identity check, is a
    // silent no-op.
    void OnWatchedObjectDestroyed(BehaviorManagerEvent const* event);

    // FUN_062c3d10, the ten-case state entry; not a vtable slot. Callers: RecomputeApproach
    // (.text:062c375b, 062c38c4), OnResult (.text:062c5440..062c552e),
    // OnWatchedObjectDestroyed, all with an unadjusted this.
    void EnterState(DockState newState);

private:
    // Helpers of UpdateApproachTail()/EnterState().
    bool CheckCanProceed();                                  // FUN_062c4530
    // FUN_062c56d0: builds the final-approach spline (+0x348) and hands it to m_SplineMove.
    void BuildFinalApproachSpline();

    // FUN_062c47f0 (thiscall). Computes this tick's linear and angular speed caps and
    // pushes them into the three Idea sub-objects; see the .cpp.
    void AdvancePreamble();
    // .rdata:DAT_0639f518, the double 0.6, the only multiplier EnterState()'s case 9 applies
    // to m_DockPointRadius (.text:062c439f).
    static double const ENTER_STATE9_RADIUS_SCALE;   // DAT_0639f518, a double

    // The retail setters these bodies call are Idea members (MoveIdea.h, FaceIdea.h):
    //   FUN_062d5840 MoveIdea::SetPosition, FUN_062d5a80 MoveIdea::m_Offset,
    //   FUN_062d7560 FaceIdea::SetPosition, FUN_062d7590 FaceIdea::SetDirection,
    //   FUN_062d75c0 FaceIdea::SetBasis, FUN_062d5980 MoveIdea::SetMode,
    //   .text:062a66b0 MoveIdea::SetArrivalRange, .text:063275f0 MoveIdea::SetMaxThrustBearing,
    //   FUN_062d5a70 MoveIdea::SetKillEngineOffBearing (+0x59; 062d5a10 writes the unread +0x58),
    //   FUN_062d88b0 MoveIdea::SetStopStyle (all eleven callers pass Move).
    static float QueryHandleRange(void* handleField, int mode);            // FUN_062c2ad0


    // Disengage's three owner IObjAffect slot-0x60 sites (RequestType, &m_TargetWatcher id, 0).
    void CancelOwnerRequest(int requestType);
    // FUN_062c50e0, thiscall, RET 0: re-reads the dock hardpoints of m_TargetWatcher's
    // object for m_DockPortIndex into the approach fields and sets m_StraightApproach / m_ApproachDirection.
    // Called from RecomputeApproach() and OnResult()'s requestEvent==0 path.
    void RefreshApproachState();

public:
    BaseWatcher const& GetTargetWatcher() const { return m_TargetWatcher; }
    int GetDockPortIndex() const { return m_DockPortIndex; }

private:
    struct LayoutCheck;

    // ------------------------------------------------------------------
    // Fields, ascending offset; retail size exactly 0x470.
    // +0x04..+0x29 is Behavior's; +0x2c is the RequestCB vptr.
    // ------------------------------------------------------------------

    CMoveIdea m_Move;    // +0x30 (ctor FUN_062d4e60, 0x78 bytes)
    CFaceIdea m_Face;    // +0xa8 (ctor FUN_062d6750, 0xc0 bytes)
    // +0x168, ends +0x2dc (ctor FUN_062d9bf0, vtable .rdata:063a0568, 0x174 bytes). Its
    // Move/Face watchers at +0x190 / +0x208 are two of the dtor's six watcher clears.
    CSplineMoveIdea m_SplineMove;

    // +0x2dc (ends +0x2f4): an AfterburnerIdea by value (ctor FUN_062da500) followed by the
    // manager's Goto behavior pointer. EnterState (.text:062c3d6a) and Disengage
    // (062c3ab6) call Commit with this+0x2dc as the receiver; SetContext (062c3229) calls
    // SetContext.
    // Retail size 0x18.
    struct GotoDirectiveHandle
    {
        CAfterburnerIdea Idea;               // +0x00 (absolute +0x2dc)
        CBehavior* NavPilotPtr;              // +0x14 (absolute +0x2f0), the manager's Goto behavior
    };
    GotoDirectiveHandle m_GotoDirective; // +0x2dc

    pub::AI::CDirectiveDockOp m_DockOp;   // +0x2f4. Real, already-ported type (PubAI.h). Ends at +0x320.

    DockState m_DockState;    // +0x320. Zeroed by ctor; the EnterState() state.
    BaseWatcher m_TargetWatcher;    // +0x324 (ends +0x32c). Ctor zeroes both dwords; the dtor
                                // (FUN_062c30d0) clears it via set_pointer(nullptr).
                                // GetWatchedRawBlock() reads its Watched pointer.
    unsigned m_TargetType;    // +0x32c. The dock target's object type bits (RecomputeApproach); zeroed by ctor.
    int m_RequestedDockPortIndex;               // +0x330. Set to -1 (sentinel) by RecomputeApproach()/Disengage().
    unsigned char m_ApproachCleared; // +0x334. Cleared by RecomputeApproach()/Disengage().
    float m_StandOffRadius;              // +0x338. EnterState(DOCK_STATE_APPROACH) (.text:062c4148, FSTP dword): the
                                  // watched object's FUN_062e6010 attribute times 0.5f
                                  // (m_TargetType bit 0x80) or 1/3 (bit 0x40). Retail's ctor
                                  // (062c2e60) leaves it unwritten, and so does the port.
    float m_BrakingDistance;              // +0x33c. Written by RecomputeApproach() from
                                  // FUN_062e5af0/FUN_062e5ab0.
    // +0x340: the DOCK_STATE_COOLDOWN elapsed seconds UpdateApproachTail() accumulates
    // (.text:062c5019 FADD / 062c5049 FCOMP) and EnterState() clears.
    float m_CooldownTimer;
    // +0x344. Set by RefreshApproachState when the three dock hardpoints lie on one line, so the
    // middle one is skipped; cleared by RecomputeApproach().
    unsigned char m_StraightApproach;
    ICRSplineSegment m_Spline;   // +0x348, ends at +0x388.

    // +0x388 (4 bytes, a pointer to a polymorphic object): out-param 1 of
    // m_OwnerContext->vtbl[0x138] in RecomputeApproach (out-params +0x388 / +0x3cc /
    // +0x38c); UpdateApproachTail null-tests it (.text:062c4a2c) and calls its vtbl+0x20
    // (062c4c8b).
    IObjInspect const* m_LaneNextRing;
    Vector m_ApproachDirection;          // +0x38c (ends +0x398). Out-param 3 of the same call; input to
                                // LookMatrixYup for m_DestOrient.
    unsigned char m_InTradeLane; // +0x398. Set once go_tradelane succeeded; Disengage then requests the lane exit
    unsigned char m_TradeLaneExited; // +0x399. Set when the owner leaves the watched lane ring (slot 22); Disengage then
                                    // skips request_exit_tradelane
    unsigned char m_RequestPending; // +0x39a. Set once the dock/lane request is sent or go_tradelane succeeds; Disengage
                                   // cancels the request
    unsigned char m_LaneDisruptedNotified; // +0x39b. One-shot latch of the player's TradeLaneDisrupted voice (dock
                                          // target status <= 0)
    // +0x39c (ends +0x3a8): a computed lead/intercept point. EnterState()'s APPROACH and OUTER_POINT
    // pass its address to the MoveIdea/FaceIdea setters (.text:062c416a / 062c4244 /
    // 062c4028).
    Vector m_InterceptPoint;
    // +0x3a8 (ends +0x3cc): RefreshApproachState copies the third dock-hardpoint rotation
    // here (.text:062c51d4); EnterState case 6 passes it to FaceIdea::SetBasis
    // (FUN_062d75c0).
    Matrix m_InterceptOrient;
    // +0x3cc (ends +0x3d8): the destination point -- EnterState case 1 copies it into
    // DirectiveGotoOp::Destination, OUTER_POINT / MIDDLE_POINT feed it to the Move/Face setters, and
    // .text:062c4c6f copies it into m_DockPoint.
    Vector m_DestPoint;
    Matrix m_DestOrient;    // +0x3d8 (ends +0x3fc). Built by RecomputeApproach() via
                                // LookMatrixYup and copied in (9-dword MOVSD.REP).
    // +0x3fc (ends +0x408): the copy of m_DestPoint; case 9 builds its retreat point from it
    // (.text:062c4ebb).
    Vector m_DockPoint;
    float m_DockPointRadius;            // +0x408. Set to 16.0f by OnResult() under one branch (retail:
                                // `MOV dword ptr [outer+0x408],0x41800000`). Also the float*
                                // out-param of get_dock_hardpoints in RefreshApproachState.
    // +0x40c (ends +0x430). A Matrix: RefreshApproachState copies the first dock-hardpoint
    // transform's rotation here (9-dword MOVSD at .text:062c5175-062c5184) and reads its
    // column z (+0x414/+0x420/+0x42c).
    Matrix m_DockOrient;
    // +0x430: the own ship's "hpmount" hardpoint relative to its centre, in its local frame
    // (SetContext, .text:062c31c0..); zeroed when there is no such hardpoint. EnterState hands
    // it to MoveIdea's m_Offset.
    Vector m_HPMountOffset;
    int m_DockPortIndex;              // +0x43c. Set by OnResult() to its own 3rd int parameter; also
                                // reset to -1 by RecomputeApproach().
    int m_TerminalType;       // +0x440. Cleared by RecomputeApproach()/Disengage().
    // +0x444: a Vector offset from m_DestPoint. SetContext zeroes its three dwords;
    // BuildFinalApproachSpline (.text:062c57a4) adds it to m_DestPoint for the spline's P2.
    Vector m_DestPointOffset;

public:
    // FUN_062c50c0 (RET 4): m_DestPointOffset = Offset. Sole caller BaseFollowerBehavior
    // (.text:062cbc3e) on its m_DockDelegate with its GetRotatedOffset result.
    void SetDestPointOffset(Vector const& offset);

private:
    // +0x450 (ends +0x46c): the proximity watcher FUN_062c2af0/FUN_062c2d90 operate on
    // (ECX = this+0x450). A BaseWatcher (ctor zeroes it, dtor clears it) followed by two
    // distances, a speed ratio and two flag dwords; OnApplyDirective rewrites the tail.
    // Absolute offsets: Watcher +0x450, nearDistance +0x458, farDistance +0x45c,
    // cruiseSpeedRatio +0x460 (OnApplyDirective (FUN_062c3370) writes it: the op's +0x28 when
    // > 0, else own get_speed(1, 4) over the docking target's get_speed(1, 1), clamped up to
    // 1.0f (FCOMP float at 062c3547)), ZoneFlags +0x464, PrevZoneFlags +0x468.
    typedef ProximityWatcher DockProximityWatcher;
    DockProximityWatcher m_ProxWatcher; // +0x450, ends +0x46c

    // +0x46c (ends +0x470): the approach speed cap. EnterState() sets it on entry to
    // DAT_0639f47c (1000.0f, "no limit", .text:062c3d76), then 10.0f (case 6, 062c4213) or
    // DAT_063ebdb8 (18.0f, 062c4270 / 062c4333 / 062c4486). AdvancePreamble (062c47fc)
    // min-clamps it against FormationFollowerEnvelope::Speed and ProximityWatcher::ComputeSpeedCap
    // and feeds it to MoveIdea/SplineMoveIdea::SetThrottleScale.
    float m_MaxApproachSpeed;
};

struct CDockBehavior::LayoutCheck
{
    static_assert(sizeof(CDockBehavior::DockProximityWatcher) == 0x1c, "DockProximityWatcher size (0x450..0x46c)");
};
