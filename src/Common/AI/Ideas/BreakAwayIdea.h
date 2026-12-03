// BreakAwayIdea: the break-away manoeuvre (outrun, sideways or reverse, the BreakStyle values) in
// a direction drawn by its DirectionPicker (Idea.h). The vtable and layout notes are below
// the includes.
//
// Retail: Common.dll, class BreakAwayIdea.

#pragma once

#include "Idea.h"  // BaseIdea, DirectionPicker (m_Picker)

#include <cstddef>

// BreakAwayIdea::m_BreakStyle (+0x34), named after the EvadeBreakStyleWeight* personality keys
// EvadeBehavior::OnEngage draws it from (see m_BreakStyle below).
enum BreakStyle
{
    BREAK_STYLE_OUTRUN = 0,     // the "drive forward" arm
    BREAK_STYLE_SIDEWAYS = 1,
    BREAK_STYLE_REVERSE = 2,    // runs the m_AttemptReverseTime / m_ReverseDistance checks
};

// ============================================================================
// BreakAwayIdea : public BaseIdea (+ DirectionPicker at +0x14) -- Common.dll
// RTTI name ".?AVBreakAwayIdea@@". Ctor FUN_062d8970 (vptr 063a04f8 at .text:062d89b6).
// ============================================================================
// BuzzBehavior embeds one at +0x258 (its m_BreakAway). Size 0x9c: BuzzBehavior's next
// member is at +0x2f4, and this ctor's highest write is +0x98 (.text:062d89e0).
//
// Vtable .rdata:063a04f8:
//   0 LAB_062d7920  BaseIdea::SetContext
//   1 LAB_062d8a50  Update (634 instructions)
//   3 LAB_062d93d0  `MOV AX,0x52; RET`
//   4 LAB_062d93e0  Commit: skips its notification when the owner's
//                   IObjInspect::is_player() (vt+0xbc, .text:062d9434) is true
//   2 / 5           BaseIdea's shared stubs
// ============================================================================
class CBreakAwayIdea : public CBaseIdea  // retail: BreakAwayIdea
{
public:
    CBreakAwayIdea();

    // Slot 1, LAB_062d8a50, RET 4. Returns 3 (no Object), 1 (done) or 0.
    int Update(float deltaTime) override;

    // FUN_062d9220, non-virtual; only caller Update (.text:062d8d9b, ECX = this).
    // Returns 2 (nothing watched / still closing), 1 (clear -- break off) or 0.
    int EvaluateBreakAwayClearance();

    // FUN_062d9450, RET 4, non-virtual. One caller, .text:062c6caf, on
    // BuzzBehavior+0x258 (LEA at .text:062c6c8e; the same EDI dispatches to
    // LAB_062d8a50 at 062c6cbc). Picker.Watcher.set(Object ? Object + 8 : nullptr),
    // then Picker.m_AlongWatchedHeading = 0 -- cleared, unlike FaceIdea/MoveIdea's tag setters.
    void SetWatchObject(void const* object);

    short GetKind() const override { return 0x52; }

    // Slot 4, LAB_062d93e0.
    void Commit() override;

    // ---- Fields ----
    DirectionPicker m_Picker;         // +0x14, ends +0x34. m_AlongWatchedHeading gets 1 here.
    // Names below follow the personality keys the owners copy in (EvadeBehavior::Slot3
    // .text:062c84aa-062c8568, [EvadeBreakBlock]; BuzzBehavior::Update .text:062c6c97,
    // [BuzzPassByBlock]; BaseFollowerBehavior .text:062cbe60, formationExitRollOutrunThrottle).
    //
    // +0x34. Ctor-zeroed. Update() dispatches on it (062d8d75). Evade picks it
    // from the EvadeBreakStyleWeight* keys (.text:062c843b-062c84a7): 0 = Outrun (the "drive
    // forward" arm; BaseFollowerBehavior's formationExitRollOutrunThrottle path writes 0),
    // 1 = Sideways, 2 = Reverse (the arm that runs the m_AttemptReverseTime / m_ReverseDistance
    // checks; EvadeBehavior case 3 writes 2). BuzzBehavior writes 1.
    int m_BreakStyle;
    float m_BreakAwayRange;               // +0x38. Ctor default 350.0f (0x43af0000). The range
                                        // Update() hands IsWithinInterceptRangeOfIface
                                        // (062d90d4 / 062d91dc). Evade and Buzz never set it.
    unsigned char m_Flag3c;                // +0x3c. Ctor 1; no reader
    float m_Throttle;                     // +0x40. Ctor default 1.0f. Update()
                                        // passes it to ThrustManager::SetThrottle (062d8e31,
                                        // 062d9182). Its one writer is EvadeBehavior::Slot3 with
                                        // the owner's IObjInspect::get_throttle (062c8303).
    unsigned char m_Flag44;                    // +0x44. Ctor-zeroed; no other access
    float m_AttemptReverseElapsed;        // +0x48. Ctor-zeroed. m_BreakStyle 2: DeltaTime sum (062d8dbb) compared
                                        // against m_AttemptReverseTime (062d8d8e).
    float m_AttemptReverseTime;           // +0x4c. Ctor default 4.0f.
                                        // evadeBreakAttemptReverseTime (.text:062a33d0).
    float m_ReverseHoldElapsed;                       // +0x50. Ctor-zeroed. `FADD [EBP+0x50];
                                                     // FST; FCOMP [EBP+0x58]` (062d8def).
    float m_ReverseDistance;              // +0x54. Ctor default 100.0f. The
                                        // clearance threshold EvaluateBreakAwayClearance()
                                        // compares against (062d92f9). evadeBreakReverseDistance
                                        // (FUN_062d93b0).
    float m_ReverseHoldTime;                              // +0x58. Ctor default 6.0f -- the
                                                         // cap on m_ReverseHoldElapsed.
    unsigned char m_Reversing;                             // +0x5c. Latched once the reverse (throttle -1) has begun;
                                                          // skips the start tests; cleared when past the beam
    Matrix m_Frame60;                                           // +0x60, ends +0x84. Not
                                                               // ctor-initialized. Update's
                                                               // reroll copies
                                                               // BuildOrientationBasis's
                                                               // output here (062d8c3b);
                                                               // the switch arms rotate its
                                                               // rows and pass it as a Matrix.
    float m_IntervalElapsed;              // +0x84. Ctor default 100000.0f
                                        // (0x47c35000); Commit() restores it. The reroll timer:
                                        // Update() adds DeltaTime and re-picks the break-away
                                        // direction once it reaches m_IntervalTime (062d8b9e).
    float m_IntervalTime;                 // +0x88. Ctor default 100000.0f.
                                        // evadeBreakIntervalTime (FUN_062d9480).
    float m_AfterburnerDelay;             // +0x8c. Ctor-zeroed. Evade:
                                        // evadeBreakAfterburnerDelay minus a random share of
                                        // ...AfterburnerDelayVariancePercent (FUN_062d93c0).
    float m_AfterburnerElapsed;           // +0x90. Ctor-zeroed; Commit() zeroes it.
                                        // DeltaTime sum; once it reaches m_AfterburnerDelay Update()
                                        // calls ThrustManager::SetThrustersActive(true)
                                        // (062d90a0-062d90c1, 062d9199-062d91ba).
    float m_TurnThrottle;                 // +0x94. Ctor default 1.0f. Scales the
                                        // steering command (062d8fa7). evadeBreakTurnThrottle /
                                        // buzzBreakTurnThrottle (FUN_062d9490).
    float m_RollThrottle;                 // +0x98. Ctor default 1.0f. The z of the
                                        // {0, 0, m_RollThrottle} command (062d9072, 062d9132).
                                        // evadeBreakRollThrottle / formationExitRollOutrunThrottle
                                        // (FUN_062d94a0).
};
static_assert(offsetof(CBreakAwayIdea, m_Picker) == 0x14, "CBreakAwayIdea::Picker offset");
static_assert(offsetof(CBreakAwayIdea, m_BreakStyle) == 0x34, "CBreakAwayIdea::BreakStyle offset");
static_assert(offsetof(CBreakAwayIdea, m_BreakAwayRange) == 0x38, "CBreakAwayIdea::BreakAwayRange offset");
static_assert(offsetof(CBreakAwayIdea, m_Flag3c) == 0x3c, "CBreakAwayIdea::Flag3c offset");
static_assert(offsetof(CBreakAwayIdea, m_Throttle) == 0x40, "CBreakAwayIdea::Throttle offset");
static_assert(offsetof(CBreakAwayIdea, m_Flag44) == 0x44, "CBreakAwayIdea::Flag44 offset");
static_assert(offsetof(CBreakAwayIdea, m_AttemptReverseTime) == 0x4c, "CBreakAwayIdea::AttemptReverseTime offset");
static_assert(offsetof(CBreakAwayIdea, m_ReverseDistance) == 0x54, "CBreakAwayIdea::ReverseDistance offset");
static_assert(offsetof(CBreakAwayIdea, m_ReverseHoldTime) == 0x58, "CBreakAwayIdea::ReverseHoldTime offset");
static_assert(offsetof(CBreakAwayIdea, m_Reversing) == 0x5c, "CBreakAwayIdea::bReversing offset");
static_assert(offsetof(CBreakAwayIdea, m_Frame60) == 0x60, "CBreakAwayIdea::Frame60 offset");
static_assert(offsetof(CBreakAwayIdea, m_IntervalElapsed) == 0x84, "CBreakAwayIdea::IntervalElapsed offset");
static_assert(offsetof(CBreakAwayIdea, m_AfterburnerDelay) == 0x8c, "CBreakAwayIdea::AfterburnerDelay offset");
static_assert(offsetof(CBreakAwayIdea, m_TurnThrottle) == 0x94, "CBreakAwayIdea::TurnThrottle offset");
static_assert(offsetof(CBreakAwayIdea, m_RollThrottle) == 0x98, "CBreakAwayIdea::RollThrottle offset");
static_assert(sizeof(CBreakAwayIdea) == 0x9c, "CBreakAwayIdea size (CBuzzBehavior's 0x258..0x2f4 upper bound meets the ctor's own +0x98 write)");
