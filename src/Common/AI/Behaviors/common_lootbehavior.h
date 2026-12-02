// LootBehavior: the AI behavior (type 16, "Loot") that flies to a loot object and collects it.
//
// Holds a MoveIdea at +0x2c, a FaceIdea at +0xa4 and the loot-target slot at +0x174; the factory
// allocates 0x180 bytes. The RTTI and vtable notes are below the includes.
//
// Retail: Common.dll, class LootBehavior.

#pragma once

#include "../../../include/common_exports.h"
#include "../common_behavior.h"  // Behavior
#include "../../../include/common_goods.h"     // BaseWatcher
#include "../Ideas/common_idea.h"      // MoveIdea, FaceIdea

#include <cstddef>

class IBehaviorManager;
class SystemManager;
struct IObjRW;

// ============================================================================
// LootBehavior -- behavior type 16 ("Loot", g_DescLoot in common_behaviortypes.cpp), factory body
// .text:062d1df7 (`PUSH 0x180; CALL operator_new; ... CALL FUN_062ce400`). RTTI: the COL at
// vftable-4 of .rdata:0639fdbc names ".?AVLootBehavior@@", single inheritance from Behavior.
//
// Constructor FUN_062ce400 builds MoveIdea +0x2c (FUN_062d4e60, EH 0) and FaceIdea +0xa4
// (FUN_062d6750, EH 1), the loot-target slot at +0x174 (EH 4), the vptr and its scalars.
//
// Vtable .rdata:0639fdbc, 27 slots. Overrides of Behavior's table:
//    0  FUN_062ce4a0  scalar-deleting dtor around FUN_062ce4c0
//    1  LAB_062ce550  SetContext
//    3  LAB_062cd5d0  OnEngage (`JMP FUN_062d20d0`, shared with IdleBehavior)
//    4  FUN_062ce660  OnDisengage
//    5  FUN_062ce6b0  OnEvaluateReadiness
//    7  LAB_062ceb50  OnUpdate
//   10  FUN_062cedd0  OnApplyDirective
// ============================================================================
class CLootBehavior : public CBehavior  // retail: LootBehavior
{
public:
    // The +0x174 record FUN_062ce870 receives by pointer: the loot object being collected and
    // a byte at +8 that OnApplyDirective sets and the search / release paths clear.
    struct FLootTarget
    {
        BaseWatcher watcher;            // +0x00
        unsigned char directed;        // +0x08
        unsigned char Pad09[3];
    };

    // FUN_062ce400 (.text:062ce400-062ce48f).
    explicit CLootBehavior(int inTypeID);
    // FUN_062ce4c0: set_pointer(0) on +0x174, +0xb8 (FaceIdea's watcher), +0x40 (MoveIdea's)
    // -- the members' own destructors -- then FUN_062d2080.
    ~CLootBehavior() override;

    CLootBehavior(CLootBehavior const&) = delete;
    CLootBehavior& operator=(CLootBehavior const&) = delete;

    // Slot 1, LAB_062ce550 (RET 0xc).
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;
    // Slot 3, LAB_062cd5d0: `JMP FUN_062d20d0`.
    void OnEngage() override;
    // Slot 4, FUN_062ce660.
    void OnDisengage() override;
    // Slot 5, FUN_062ce6b0 (RET 4, argument unread). Result stored at +0x0c.
    int OnEvaluateReadiness(float unused) override;
    // Slot 7, LAB_062ceb50. Result stored at +0x10 (except the "collected" exit).
    int OnUpdate() override;
    // Slot 10, FUN_062cedd0 (RET 4).
    bool OnApplyDirective(void* directiveOp) override;

    // FUN_062ce740 (RET 4, non-virtual): true unless the loot object is a nearly-empty
    // container already claimed by another ship's LootBehavior.
    bool IsLootUnclaimed(IObjRW* loot);
    // FUN_062ce870 (RET 4, non-virtual): pick the nearest collectable loot into Slot.
    bool AcquireLootTarget(FLootTarget* slot);

    // ---- LootBehavior's own fields ----
    CMoveIdea m_Move;                  // +0x2c
    CFaceIdea m_Face;                  // +0xa4
    unsigned char m_HasTractor164;   // +0x164, SetContext: the owner carries tractor equipment
    unsigned char Pad165[3];
    float m_TractorReach168;          // +0x168, SetContext: tractor range * 0.75
    unsigned char m_Flag16c;          // +0x16c, ctor 1; OnApplyDirective copies DirectiveTractorBeamOp::m_Field10; no
                                    // reader
    unsigned char Pad16d[3];
    float m_Field170;                 // +0x170, ctor 13.0f; no reader in this class's code
    FLootTarget m_Target;             // +0x174
};

static_assert(sizeof(CLootBehavior::FLootTarget) == 0x0c, "CLootBehavior::FLootTarget size");
static_assert(offsetof(CLootBehavior, m_Move) == 0x2c, "CLootBehavior::Move offset");
static_assert(offsetof(CLootBehavior, m_Face) == 0xa4, "CLootBehavior::Face offset");
static_assert(offsetof(CLootBehavior, m_HasTractor164) == 0x164, "CLootBehavior::bHasTractor164 offset");
static_assert(offsetof(CLootBehavior, m_TractorReach168) == 0x168, "CLootBehavior::TractorReach168 offset");
static_assert(offsetof(CLootBehavior, m_Flag16c) == 0x16c, "CLootBehavior::Flag16c offset");
static_assert(offsetof(CLootBehavior, m_Field170) == 0x170, "CLootBehavior::Field170 offset");
static_assert(offsetof(CLootBehavior, m_Target) == 0x174, "CLootBehavior::Target offset");
static_assert(sizeof(CLootBehavior) == 0x180, "CLootBehavior size must match operator_new(0x180) at 062d1df7");
