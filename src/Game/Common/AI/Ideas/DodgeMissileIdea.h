// DodgeMissileIdea: the idea that dodges one incoming missile, with the DodgeMissileMode values
// EvadeBehavior selects. The vtable and layout notes are below the includes.
//
// Retail: Common.dll, class DodgeMissileIdea.

#pragma once

#include "Idea.h"  // BaseIdea

#include <cstddef>

// DodgeMissileIdea::m_Mode1c (+0x1c), set by EvadeBehavior::OnUpdate's mode 4 from which of the
// Personality MissileReaction EvadeBreak / EvadeSlide / EvadeAfterburn reaction times the
// incoming missile is inside (SystemManagerTimerTable::MissileWithinReaction00 / 04 / 08).
enum DodgeMissileMode
{
    DODGE_MISSILE_AFTERBURN = 0,   // zero steering command, thrusters on
    DODGE_MISSILE_BREAK = 1,       // fly the perpendicular escape frame
    DODGE_MISSILE_SLIDE = 2,       // nudge sideways
};

// ============================================================================
// DodgeMissileIdea : public BaseIdea -- Common.dll RTTI name
// ".?AVDodgeMissileIdea@@". Ctor FUN_062d94b0 (vptr 063a0524 at .text:062d94dc;
// COL 063a9b88, CHD 063a9b78 numBaseClasses 2: single inheritance).
// ============================================================================
// Size 0x20: Update reads +0x1c (.text:062d964b), and the one embedder,
// FUN_062c7790 (EvadeBehavior's ctor), builds it at +0x1ac and its next member at
// +0x1cc (.text:062c77d6/062c77e6).
//
// Vtable .rdata:063a0524:
//   0 LAB_062d7920  BaseIdea::SetContext
//   1 LAB_062d94f0  Update (428 instructions, RET 4 on all five exits)
//   3 LAB_062d9a60  `MOV AX,0x56; RET`
//   4 LAB_062d9a70  Commit
//   2 / 5           BaseIdea's shared stubs
//
// A thin dispatcher: it turns one watched incoming object (m_MissileWatcher) and a
// mode (m_Mode1c) into nav commands through shared helpers
// (AiVolumeProbeApproachDirection, BuildOrientationBasis, BuildRandomSpreadFrame,
// TurnHelper::get_angular_throttle, ComputeBankedSteeringFrame). The dodge
// direction is normalize(DirToMissile x Axis), Axis being the ship's up or forward
// column depending on how head-on the missile is.
// ============================================================================
class CDodgeMissileIdea : public CBaseIdea  // retail: DodgeMissileIdea
{
public:
    CDodgeMissileIdea();

    // Slot 1, LAB_062d94f0. Returns 3 (no Object), 1 (nothing watched) or 0.
    int Update(float deltaTime) override;

    short GetKind() const override { return 0x56; }

    // Slot 4, LAB_062d9a70.
    void Commit() override;

    // FUN_062d9ae0 (.text:062d9ae0-062d9aff, RET 4): m_MissileWatcher.set(Object ? Object+8 :
    // null), retail's own `CMP EAX,[ECX]; JZ` dedup then a tail JMP into set_pointer.
    // No tag byte. Only caller: EvadeBehavior::Slot7 mode 4 (.text:062c7f30/7f62/7f75/7faa).
    void SetWatchObject(void const* object);

    // ---- Fields ----

    // +0x14, ends +0x1c. A bare BaseWatcher (the ctor zeroes only these two dwords,
    // .text:062d94d2/062d94d5), not an DirectionPicker.
    BaseWatcher m_MissileWatcher;

    // +0x1c. Update's switch (.text:062d964b-062d965f): 0, 1, 2; anything else
    // returns 0. Not ctor-initialized in retail; the port zeroes it. Written by
    // EvadeBehavior::Slot7 mode 4 through .text:0631d950 (`MOV [ECX+0x1c],EAX;
    // RET 4`, ICF-labelled CEquip::ConnectClientEquip) on this+0x1ac (062c7fb1)
    // with 1, 2 or 0.
    int m_Mode1c;
};
static_assert(offsetof(CDodgeMissileIdea, m_MissileWatcher) == 0x14, "CDodgeMissileIdea::MissileWatcher offset");
static_assert(offsetof(CDodgeMissileIdea, m_Mode1c) == 0x1c, "CDodgeMissileIdea::Mode1c offset");
static_assert(sizeof(CDodgeMissileIdea) == 0x20, "CDodgeMissileIdea size (host FUN_062c7790's 0x1ac..0x1cc sub-object span meets Update's own +0x1c read)");
