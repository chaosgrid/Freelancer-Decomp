// The base of the AI "idea" classes of Common.dll, BaseIdea, with the small ideas StopIdea,
// AfterburnerIdea and IdleIdea, and DirectionPicker, the second base of DodgeIdea and
// BreakAwayIdea. MoveIdea, MatchThrottle2Idea, FaceIdea, SplineMoveIdea, DodgeIdea, BreakAwayIdea
// and DodgeMissileIdea have their own headers beside this one.
//
// Every Behavior (Behavior.h) embeds ideas as its low-level execution primitives (MoveIdea
// drives toward a point, FaceIdea orients, ...). The vtable-to-class map, the BaseIdea slots and
// the layout notes are below the includes.
//
// Retail: Common.dll, class BaseIdea and its subclasses.

#pragma once

#include "Common/Exports.h"
#include "Common/Csys.h"      // Matrix (FaceIdea::SetBasis's 9-dword REP MOVSD source)
#include "Common/Watchable.h"     // BaseWatcher
#include "Common/INIReader.h"       // Vector (MoveIdea::Position / MoveIdea::Direction)

#include <cstddef>

class SystemManager;    // BaseIdea::Handle (pointer only)
struct IObjRW;          // BaseIdea::Object (pointer only)
class IBehaviorManager; // BaseIdea::Context (pointer only)

// ============================================================================
// BaseIdea family -- RTTI-identified AI "Idea" decision-object hierarchy.
// ============================================================================
//
// The Idea objects every Behavior subclass embeds as its low-level execution
// primitives (MoveIdea drives toward a point, FaceIdea orients, ...). All are
// single-inheritance children of BaseIdea (mdisp 0) except DodgeIdea /
// BreakAwayIdea, which also inherit DirectionPicker (mdisp 0x14).
//
// Vtable -> class map (each table six slots, COL at [-4]):
//   .rdata:063a0410  COL 063a9970  BaseIdea           (abstract; slot 0 is the
//                                                      pure-call stub 06391fb0)
//   .rdata:063a042c  COL 063a9a00  MoveIdea           ctor FUN_062d4e60
//   .rdata:063a0448  COL 063a99b8  StopIdea           (also installed inline at
//                                                      MoveIdea+0x64)
//   .rdata:063a047c  COL 063a9a48  MatchThrottle2Idea ctor FUN_062d5aa0
//   .rdata:063a04ac  COL 063a9a90  FaceIdea           ctor FUN_062d6750
//   .rdata:063a04c8  COL 063a9af4  DodgeIdea          (+ DirectionPicker base)
//   .rdata:063a04f8  COL 063a9b40  BreakAwayIdea      (+ DirectionPicker base)
//   .rdata:063a0524  COL 063a9b88  DodgeMissileIdea
//   .rdata:063a054c  COL 063a9bd0  IdleIdea
//   .rdata:063a0568  COL 063a9c18  SplineMoveIdea     ctor FUN_062d9bf0
//   .rdata:063a0584  COL 063a9c60  AfterburnerIdea    ctor FUN_062da500
//
// BaseIdea slots (no destructor slot: Ideas are always embedded by value, so
// BaseIdea declares no virtual destructor):
//   0 SetContext(void*,void*,void*)->bool  shared default LAB_062d7920, used by
//     IdleIdea/AfterburnerIdea/DodgeIdea/BreakAwayIdea/DodgeMissileIdea;
//     StopIdea/MoveIdea/FaceIdea override it.
//   1 Update(float)->int                    always overridden.
//   2 SyncCruise(float)                     see below.
//   3 GetKind()->short                      `MOV AX,<k>; RET` (Move 6, Face 0x10, Stop 2).
//   4 Commit()                              thiscall, no args; real logic in MoveIdea
//     (LAB_062d56b0) / FaceIdea (LAB_062d74e0), ICF no-op in StopIdea.
//   5 Slot5(void*,void*)                    see below.
//
// BaseIdea's own data is +0x04..+0x10 (size 0x14): AfterburnerIdea's ctor and
// MoveIdea's embedded StopIdea stop at +0x11. The BaseWatcher at +0x14 is
// MoveIdea's / FaceIdea's own first field.
// ============================================================================

class CBaseIdea  // retail: BaseIdea
{
public:
    CBaseIdea();

    // Slot 0, LAB_062d7920: false if InObject or InHandle is null; else stores
    // Handle/Context/Object, sets Attached = 1 and returns true.
    virtual bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext);

    // Slot 1.
    virtual int Update(float deltaTime) = 0;

    // Slot 2. Every table but MatchThrottle2Idea's (LAB_062d5bf0) holds
    // .text:062ed730, a bare `RET 4`. The one caller found, TrailBehavior slot 8
    // (.text:062caa4a), pushes the behavior's DeltaTime. Retail has no name for it.
    virtual void SyncCruise(float deltaTime) { (void)deltaTime; }

    // Slot 3. Kind tag.
    virtual short GetKind() const = 0;

    // Slot 4. No arguments.
    virtual void Commit() = 0;

    // Slot 5. All eleven tables hold .text:0632c0c0, `XOR AL,AL; RET 8`. No caller
    // found; retail has no name for it.
    virtual bool Slot5(void* arg1, void* arg2) { (void)arg1; (void)arg2; return false; }

    // FUN_062d4e50, thiscall, RET 4: `MOV EAX,[ECX+0xc];
    // MOV ECX,[EAX+0xc]; MOV [ECX+0x64],arg` -- Context is the IBehaviorManager, its +0x0C
    // the PathfindManager, whose m_AvoidExcludeID receives the id. No null tests. Called on the
    // MoveIdea members of DockBehavior (.text:062c3822/062c3834), BuzzBehavior
    // (FUN_062c6170) and StrafeBehavior (FUN_062ca310). Retail name unknown.
    void PublishTargetID(unsigned int id);

    IObjRW* m_Object;            // +0x04. SetContext()'s 1st arg (ctor-zeroed).
    SystemManager* m_Handle;      // +0x08. SetContext()'s 2nd arg (ctor-zeroed): the owner's
                                // SystemManager, the behaviors' +0x24 m_SysMgr. Retail reaches
                                // its m_SelfTarget (+0x14fc) and Thrust (+0x18) with plain ADDs
                                // and never tests it.
    IBehaviorManager* m_Context;    // +0x0c. SetContext()'s 3rd arg. Retail's ctors leave it
                                   // uninitialized; the port zeroes it. MoveIdea's SetPosition /
                                   // SetWatchObject / Commit and SplineMoveIdea's SetContext /
                                   // Commit write m_AvoidExcludeID and m_CachedTargetPosition in
                                   // its PathfindManager (+0x0c) without testing either level,
                                   // as retail does (e.g. 062d584e / 062d5865).
    unsigned char m_Attached;         // +0x10. Ctor-zeroed; SetContext() sets 1
                                     // on success.
};
static_assert(offsetof(CBaseIdea, m_Object) == 0x04, "CBaseIdea::Object offset");
static_assert(offsetof(CBaseIdea, m_Handle) == 0x08, "CBaseIdea::Handle offset");
static_assert(offsetof(CBaseIdea, m_Context) == 0x0c, "CBaseIdea::Context offset");
static_assert(offsetof(CBaseIdea, m_Attached) == 0x10, "CBaseIdea::Attached offset");
static_assert(sizeof(CBaseIdea) == 0x14, "CBaseIdea size (own data ends at +0x14 -- see class comment)");

// ============================================================================
// StopIdea : public BaseIdea -- Common.dll RTTI name ".?AVStopIdea@@".
// ============================================================================
// No fields beyond BaseIdea (MoveIdea embeds one at +0x64, ending at +0x78).
// Slot 0 LAB_062d76a0 `MOV AL,1; RET 0xc` (ICF-shared with NullBehavior::SetContext);
// slot 3 LAB_062da560 returns 2; slot 4 is an ICF-folded no-op.
// ============================================================================
class CStopIdea : public CBaseIdea  // retail: StopIdea
{
public:
    CStopIdea();

    // Slot 0: returns true, touches nothing.
    bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext) override;

    // Slot 1, LAB_0632b010 (`XOR EAX,EAX; RET 4`, ICF-folded): returns 0.
    int Update(float deltaTime) override;

    short GetKind() const override { return 2; }

    void Commit() override {}
};

// ============================================================================
// AfterburnerIdea : public BaseIdea -- Common.dll RTTI name
// ".?AVAfterburnerIdea@@". Ctor FUN_062da500 zeroes BaseIdea's span only (no own
// fields); also embedded as DockBehavior::GotoDirectiveHandle::Idea.
// Slot 0 is BaseIdea's default; slot 3 (LAB_062da560) is StopIdea's, returning 2.
// ============================================================================
class CAfterburnerIdea : public CBaseIdea  // retail: AfterburnerIdea
{
public:
    CAfterburnerIdea();

    // Slot 1, FUN_062da520: Object null -> 3; else SetThrustersActive(true) and
    // SetThrottle(1.0f, 0) on Handle->Thrust; returns 0.
    int Update(float deltaTime) override;

    short GetKind() const override { return 2; }

    // Slot 4, LAB_062da570: SetThrustersActive(false). No Handle null test (retail).
    void Commit() override;
};

// ============================================================================
// IdleIdea : public BaseIdea -- RTTI COL 063a9bd0 at [vtable-4] of .rdata:063a054c
// (see the table at the head of this header). Ctor FUN_062d9b10: zeroes
// BaseIdea's +0x04/+0x08/+0x10 and installs 063a054c -- no fields of its own (0x14 bytes).
// Embedded at IdleBehavior+0x2c and DelayBehavior+0x2c (FUN_062d0a10). Vtable:
//   0 LAB_062d7920 BaseIdea::SetContext      1 LAB_062d9b30 Update (below)
//   2 062ed730 `RET 4`                        3 LAB_062d9be0 `MOV AX,0x12; RET`
//   4 062a8920 bare `RET` (Commit)           5 0632c0c0 `XOR AL,AL; RET 8`
// ============================================================================
class CIdleIdea : public CBaseIdea  // retail: IdleIdea
{
public:
    CIdleIdea();

    // LAB_062d9b30, RET 4: Object null -> 3; else on Handle+0x18 (the
    // ThrustManager): FUN_062e89a0(0, 2), FUN_062e89a0(0, 0), FUN_062e8c20(&zero),
    // FUN_062e8ce0(&zero), FUN_062e9030(0), FUN_062e9120(0); returns 0.
    int Update(float deltaTime) override;

    // Slot 3, LAB_062d9be0: `MOV AX,0x12; RET`.
    short GetKind() const override { return 0x12; }

    // Slot 4, .text:062a8920 (ICF-folded bare RET).
    void Commit() override {}
};
static_assert(sizeof(CIdleIdea) == 0x14, "CIdleIdea adds no fields to CBaseIdea");

// The direction GenericWeightedPick (FUN_062d76d0) draws, stored in DirectionPicker::m_LastDirection:
// the tag of the weight it drew, in the order of SetWeights(Left, Right, Up, Down). 0 before the
// first draw.
enum DodgeDirection
{
    DODGE_DIR_LEFT = 1,
    DODGE_DIR_RIGHT = 2,
    DODGE_DIR_UP = 3,
    DODGE_DIR_DOWN = 4,
};

// ============================================================================
// DirectionPicker -- the second base of DodgeIdea and BreakAwayIdea.
// ============================================================================
// RTTI: DodgeIdea's CHD (.rdata:063a9ae4, numBaseClasses 3) lists
// [DodgeIdea, BaseIdea, 063a9aa4]; 063a9aa4's TypeDescriptor is DirectionPicker,
// mdisp 0x14. FaceIdea's CHD does not list it.
//
// Size from the two derived ctors, FUN_062d77d0 (DodgeIdea) and FUN_062d8970
// (BreakAwayIdea), which initialise +0x14..+0x33 inline with identical code
// except one constant:
//   [this+0x14] = 0                             062d780c / 062d89aa
//   [this+0x18] = [this+0x1c] = [this+0x20]
//             = [this+0x24] = 1.0f              062d7800-062d7806 / 062d899e-062d89a7
//   LEA ECX,[this+0x28]; two dwords zeroed;
//   then the `CMP [ECX],0` + BaseWatcher::
//   set_pointer(null) pattern every BaseWatcher
//   member in this family uses                  062d77fd-062d7860 / 062d899b-062d89c9
//   [this+0x30] byte = 0 (Dodge) / 1 (m_BreakAway) 062d7877 / 062d8a0e
// then diverge (+0x34 = 5.0f in DodgeIdea, 0 in BreakAwayIdea): size 0x20.
//
// No vtable at +0x14, so no virtuals. Modeled as a member, not a base, so the
// offsets stay pinned by static_assert.
// ============================================================================
struct DirectionPicker
{
    // No retail function: both derived ctors inline this prologue.
    DirectionPicker();

    // FUN_062d88e0 (RET 4). Retail's receiver is
    // the enclosing Idea (DodgeIdea at EvadeBehavior+0x30, BreakAwayIdea at +0x110 --
    // .text:062c8295/062c82b1), and it touches only the Idea's +0x28 and +0x30, i.e. this
    // picker's Watcher (rel +0x14) and m_AlongWatchedHeading (rel +0x1c): Watcher.set(Object ? Object+8 :
    // null) with set()'s own dedup, then m_AlongWatchedHeading = 1. Declared on the picker because both
    // receiving Idea classes hold it at +0x14 and the body reads nothing else.
    void SetWatchObject(void const* object);

    // FUN_062d76b0 (.text:062d76b0-062d76cc, RET 0x10): the four weights, in argument
    // order. Called on <Idea>+0x14 (.text:062c840d `LEA ECX,[ESI+0x44]`, 062c8523
    // `LEA ECX,[ESI+0x124]`), so the receiver really is this sub-object. Every caller passes
    // the four <Block>DirectionWeight{Left,Right,Up,Down} keys in that order (EvadeDodge /
    // EvadeBreak at .text:062c83ee-062c840c / 062c8504-062c8522, BuzzDodge / BuzzBreak in
    // BuzzBehavior::RecomputeApproach), which names the four weights.
    void SetWeights(float left, float right, float up, float down);

    // rel +0x00. Ctor-zeroed. GenericWeightedPick (FUN_062d76d0) zeroes the
    // weight of the direction stored here (1 Left, 2 Right, 3 Up, 4 Down), draws a new one and
    // stores it back -- so it is the last picked direction, never picked twice running.
    int m_LastDirection;
    float m_WeightLeft;          // rel +0x04. Ctor default 1.0f.
    float m_WeightRight;          // rel +0x08. Ctor default 1.0f.
    float m_WeightUp;             // rel +0x0c. Ctor default 1.0f.
    float m_WeightDown;           // rel +0x10. Ctor default 1.0f.
    BaseWatcher m_Watcher;        // rel +0x14, ends rel +0x1c.
    unsigned char m_AlongWatchedHeading; // rel +0x1c. Set: aim along the watched object's forward (Dodge: also its
                                        // speed); clear: opposite
};
static_assert(offsetof(DirectionPicker, m_WeightLeft) == 0x04, "FDirectionPicker::WeightLeft offset");
static_assert(offsetof(DirectionPicker, m_WeightDown) == 0x10, "FDirectionPicker::WeightDown offset");
static_assert(offsetof(DirectionPicker, m_Watcher) == 0x14, "FDirectionPicker::Watcher offset");
static_assert(offsetof(DirectionPicker, m_AlongWatchedHeading) == 0x1c, "FDirectionPicker::bAlongWatchedHeading offset");
static_assert(sizeof(DirectionPicker) == 0x20, "FDirectionPicker size (both derived ctors' shared region is +0x14..+0x34)");
