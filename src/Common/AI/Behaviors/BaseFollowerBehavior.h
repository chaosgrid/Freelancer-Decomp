// BaseFollowerBehavior: the shared base of FormationBehavior and FollowBehavior, which keeps the
// ship in station on a watched leader and builds the +0x2c..+0x2a0 block of five ideas. The
// RTTI, vtable and layout notes are below the includes.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class BaseFollowerBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"  // Behavior
#include "AI/Ideas/Idea.h"  // AfterburnerIdea
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/MatchThrottle2Idea.h"
#include "AI/Ideas/FaceIdea.h"
#include "AI/Ideas/BreakAwayIdea.h"

#include <cstddef>

// ============================================================================
// BaseFollowerBehavior -- RTTI ".?AVBaseFollowerBehavior@@" (TypeDescriptor .data:063ebf30),
// the shared single-inheritance base of FormationBehavior (vftable 0639fb64) and
// FollowBehavior (vftable 0639fbe4). Own vftable .rdata:0639fae4, 29 slots (0639fae4..
// 0639fb54; 0639fb58 is the float constant DAT_0639fb58 and 0639fb60 the next COL).
// Constructor FUN_062cb2b0, destructor FUN_062cb3b0 (scalar-deleting 062cb390).
//
// The +0x2c..+0x2a0 block is declared here because FUN_062cb2b0 builds it and the base's
// slots 3/4/7/8/21/22 use it. sizeof is 0x2a0: base slot 4 (062cb5ee) writes +0x29c, so the
// Vector at +0x290 is a base member too.
//
// Vtable 0639fae4, overrides of Behavior's 27 plus the two this class adds:
//    0  062cb390  scalar-deleting dtor around FUN_062cb3b0
//    1  062cb470  SetContext
//    3  062cb540  OnEngage
//    4  062cb5e0  OnDisengage
//    5  06391fb0  _purecall
//    6  06391fb0  _purecall (evaluate)
//    7  062cb700  OnUpdate, the subtree's per-tick body (no subclass overrides it)
//    8  062cb6d0  PostUpdate
//   10  06391fb0  _purecall -- Behavior's concrete slot 10 is re-pured here
//   16  062ed730  SetAfterburner: bare `RET 4`
//   17  062cbfc0  SlideStrafeBurst: FUN_062e9030(Sys+0x18, 0), the argument replaced by 0
//   19  0629ba00  allow_head_tracking: `XOR AL,AL; RET`
//   21  062cf300  OnObjectLeftSystem
//   22  062cbea0  OnEvent
//   27  06391fb0  _purecall, UpdateFollowerSteering (void, no arguments: the one call site .text:062cbcbd
//                 pushes nothing and discards EAX)
//   28  06391fb0  _purecall, GetRotatedOffset (Vector by value: the `RET 4` pops MSVC's hidden
//                 return-buffer pointer -- .text:062cbc2d pushes a bare local and hands the
//                 returned EAX to FUN_062c50c0, which copies three dwords out of it)
// All four _purecall slots are `= 0` below; both subclasses override every one of them.
// ============================================================================
class CBaseFollowerBehavior : public CBehavior  // retail: BaseFollowerBehavior
{
public:
    // FUN_062cb2b0 (RET 4): FUN_062d2020(TypeId); m_LeadWatcher zeroed; the five Ideas at
    // +0x34/+0x90/+0x150/+0x1c8/+0x264 (EH states 2..6); bytes +0x280..+0x285 and +0x28c and
    // dwords +0x278/+0x27c zeroed; vptr 0639fae4. +0x288/+0x290/+0x29c are not written.
    explicit CBaseFollowerBehavior(int inTypeID);
    // FUN_062cb3b0: guarded set_pointer(0) on +0x1f0, +0x164, +0xa4, +0x48, +0x2c (the
    // members' own BaseWatcher destructors, in reverse order), then FUN_062d2080.
    ~CBaseFollowerBehavior() override;

    CBaseFollowerBehavior(CBaseFollowerBehavior const&) = delete;
    CBaseFollowerBehavior& operator=(CBaseFollowerBehavior const&) = delete;

    // Slot 1, LAB_062cb470 (RET 0xc).
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;
    // Slot 3, FUN_062cb540.
    void OnEngage() override;
    // Slot 4, FUN_062cb5e0.
    void OnDisengage() override;
    // Slots 5, 6 and 10 are _purecall in this table.
    int OnEvaluateReadiness(float value) override = 0;
    EvaluateResult Evaluate(unsigned int context) override = 0;
    // Slot 7, LAB_062cb700 (488 instructions).
    int OnUpdate() override;
    // Slot 8, LAB_062cb6d0.
    void PostUpdate() override;
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override = 0;
    // Slot 16, 062ed730: a bare `RET 4`.
    void SetAfterburner(bool on) override { (void)on; }
    // Slot 17, LAB_062cbfc0.
    void SlideStrafeBurst(StrafeDir dir) override;
    // Slot 19, 0629ba00: `XOR AL,AL; RET`.
    bool AllowHeadTracking() override { return false; }
    // Slot 21, LAB_062cf300 (RET 4). The argument is an object id (the manager's loop at
    // .text:062d405c hands every entry the dword at [Data+8]).
    void OnObjectLeftSystem(unsigned int leftID) override;
    // Slot 22, FUN_062cbea0 (RET 4). The argument is the manager's BehaviorManagerEvent.
    void OnEvent(BehaviorManagerEvent const* event) override;
    // Slots 27 and 28, _purecall here.
    virtual void UpdateFollowerSteering() = 0;
    virtual Vector GetRotatedOffset() = 0;

protected:
    // FUN_062cbcf0 (RET 4), OnUpdate's "final leg" payload, called at .text:062cbca4 with
    // m_DeltaTime. A switch on SystemManager+0x1810 (0..3; anything above 3 does nothing).
    void UpdateTickPayload(float delta);

public:
    // ---- BaseFollowerBehavior's own block, built by FUN_062cb2b0 ----
    // +0x2c: the ship being followed. OnUpdate re-points it every tick from the SystemManager's
    // +0x1364 directive record (FUN_062ecaf0); FormationBehavior's slots 5/27 from
    // FUN_062ecab0 / FUN_062ecad0, FollowBehavior's slot 10 from the directive op.
    BaseWatcher m_LeadWatcher;        // +0x2c
    CMatchThrottle2Idea m_MatchThrottle; // +0x34 (ctor FUN_062d5aa0)
    CFaceIdea m_Face;                  // +0x90 (ctor FUN_062d6750)
    CMoveIdea m_Move;                  // +0x150 (ctor FUN_062d4e60)
    CBreakAwayIdea m_BreakAway;        // +0x1c8 (ctor FUN_062d8970)
    CAfterburnerIdea m_Afterburner;    // +0x264 (ctor FUN_062da500)
    // +0x278 / +0x27c: the manager's own Dock (m_BehaviorDispatchTable[7], Manager+0x190) and
    // Goto (m_BehaviorDispatchTable[2], Manager+0x17c) behaviors, captured by OnEngage
    // (062cb58f / 062cb5c7). OnUpdate drives them as child behaviors: it stores its m_DeltaTime
    // to their +0x1c and dispatches slots 3/4/7/10, the manager's own protocol.
    CBehavior* m_DockDelegate;         // +0x278
    CBehavior* m_GotoDelegate;         // +0x27c
    unsigned char m_LeftTradeLane;      // +0x280: OnEvent sets it when the owner left a trade lane
    unsigned char m_InTradeLane;        // +0x281: go_tradelane accepted the record's lane order (returned 0)
    unsigned char m_DockDelegateActive; // +0x282: m_DockDelegate is running
    // +0x283: OnEngage sets it for a player owner; OnUpdate's one catch-up goto to a distant,
    // slow leader runs while it is set and clears it.
    unsigned char m_PlayerCatchUp;
    unsigned char m_GotoDelegateActive; // +0x284: m_GotoDelegate is running
    unsigned char m_LeaderLeftSystem; // +0x285: the leader left through a gate (record +0xb0 consumed); OnUpdate then
                                     // returns busy
    int m_Field288;                   // +0x288: OnEngage zeroes it; no reader found in this class
    unsigned char m_KeepThrottleOnCommit; // +0x28c: restored into m_MatchThrottle's m_KeepThrottleOnCommit after
                                         // FollowBehavior's forced Commit
    // +0x290: FormationBehavior: the owner's get_formation_offset (OnEngage, UpdateFollowerSteering);
    // FollowBehavior: the follow offset its slot 10 copies from the directive op.
    Vector m_Offset290;               // +0x290
    int m_Field29c;                   // +0x29c: OnDisengage zeroes it; no reader found in this class
};
static_assert(offsetof(CBaseFollowerBehavior, m_LeadWatcher) == 0x2c, "CBaseFollowerBehavior::LeadWatcher offset");
static_assert(offsetof(CBaseFollowerBehavior, m_MatchThrottle) == 0x34, "CBaseFollowerBehavior::MatchThrottle offset");
static_assert(offsetof(CBaseFollowerBehavior, m_Face) == 0x90, "CBaseFollowerBehavior::Face offset");
static_assert(offsetof(CBaseFollowerBehavior, m_Move) == 0x150, "CBaseFollowerBehavior::Move offset");
static_assert(offsetof(CBaseFollowerBehavior, m_BreakAway) == 0x1c8, "CBaseFollowerBehavior::BreakAway offset");
static_assert(offsetof(CBaseFollowerBehavior, m_Afterburner) == 0x264, "CBaseFollowerBehavior::Afterburner offset");
static_assert(offsetof(CBaseFollowerBehavior, m_DockDelegate) == 0x278, "CBaseFollowerBehavior::DockDelegate offset");
static_assert(offsetof(CBaseFollowerBehavior, m_GotoDelegate) == 0x27c, "CBaseFollowerBehavior::GotoDelegate offset");
static_assert(offsetof(CBaseFollowerBehavior, m_LeftTradeLane) == 0x280, "CBaseFollowerBehavior::bLeftTradeLane offset");
static_assert(offsetof(CBaseFollowerBehavior, m_LeaderLeftSystem) == 0x285, "CBaseFollowerBehavior::bLeaderLeftSystem offset");
static_assert(offsetof(CBaseFollowerBehavior, m_Field288) == 0x288, "CBaseFollowerBehavior::Field288 offset");
static_assert(offsetof(CBaseFollowerBehavior, m_KeepThrottleOnCommit) == 0x28c, "CBaseFollowerBehavior::bKeepThrottleOnCommit offset");
static_assert(offsetof(CBaseFollowerBehavior, m_Offset290) == 0x290, "CBaseFollowerBehavior::Offset290 offset");
static_assert(offsetof(CBaseFollowerBehavior, m_Field29c) == 0x29c, "CBaseFollowerBehavior::Field29c offset");
static_assert(sizeof(CBaseFollowerBehavior) == 0x2a0, "CBaseFollowerBehavior size (base slot 4 writes +0x29c)");
