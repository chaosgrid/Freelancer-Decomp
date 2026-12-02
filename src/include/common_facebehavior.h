// FaceBehavior: the AI behavior that points the ship at its target, the engine-kill and
// coast-and-face maneuver tuned by the personality's m_EngineKillParams.
//
// A single-inheritance child of Behavior. The RTTI and layout notes are below the includes.
//
// Retail: Common.dll, class FaceBehavior.

#pragma once

#include "common_exports.h"
#include "../Common/AI/common_behavior.h"  // Behavior
#include "common_goods.h"     // BaseWatcher, Watchable
#include "common_csys.h"      // Matrix
#include "common_ini.h"       // Vector
#include "common_misc.h"      // PlayerTrailAvailable
#include "../Common/AI/Ideas/common_idea.h"      // MoveIdea, FaceIdea, AfterburnerIdea

#include <cstddef>

class SystemManager;

// ============================================================================
// FaceBehavior -- AI "point at target" state machine (Behavior family): the engine-kill /
// coast-and-face manoeuvre, tuned by the personality's m_EngineKillParams.
// ============================================================================
//
// RTTI: COL .rdata:0x063a8e94 -> ".?AVFaceBehavior@@", numBaseClasses = 2 (self +
// Behavior): single inheritance, no secondary vtable.
//
// Constructor FUN_062c88e0: FUN_062d2020, zeroes m_TargetKind2c/m_Watcher30, then
//   +0x68  MoveIdea         FUN_062d4e60 (0x78 bytes)
//   +0xe0  FaceIdea         FUN_062d6750 (0xc0 bytes)
//   +0x1a0 AfterburnerIdea  FUN_062da500 (0x14 bytes, ends at m_FaceAxisSet)
// then the vptr (PTR_FUN_0639f95c) and the remaining own fields (see the field list). The
// `CMP [this+0x30],0; JZ` right after the vptr store is always taken (dead, as in
// LootBehavior).
// ============================================================================

// FaceBehavior::m_TargetKind2c (+0x2c), written by OnApplyDirective from DirectiveFaceOp::Mode
// (Content's [ObjList] Face keywords give OBJECT 1 and POINT 2) and switched on by Update.
enum FaceKind
{
    FACE_KIND_OBJECT = 1,        // face the object m_Watcher30 watches
    FACE_KIND_POINT = 2,         // face m_TargetPosition5c
    FACE_KIND_ORIENTATION = 3,   // face along m_OrientMatrix38
    FACE_KIND_AHEAD = 4,         // keep facing the ship's own forward axis
};

class CFaceBehavior : public CBehavior  // retail: FaceBehavior
{
public:
    // Retail's ctor argument is the behavior type id (15, "Face"), pushed by the factory out of
    // the descriptor's +0x04 -- see Behavior::TypeId in common_behavior.h.
    explicit CFaceBehavior(int inTypeID);

    // ------------------------------------------------------------------
    // Vtable (.rdata:0x0639f95c, 27 slots); unlisted slots are Behavior's base entries:
    //   0  (0x00) FUN_062c8a10        scalar-deleting-dtor thunk -> real dtor FUN_062c8a30
    //   1  (0x04) LAB_062c8ac0        SetContext()
    //   3  (0x0c) FUN_062c9320        OnEngage()
    //   4  (0x10) FUN_062c9380        OnDisengage()
    //   5  (0x14) LAB_062c8c10        OnEvaluateReadiness()
    //   6  (0x18) LAB_062c8d80        evaluate()
    //   7  (0x1c) LAB_062c8de0        Update()
    //  10  (0x28) LAB_062c8b30        OnApplyDirective()
    //  12  (0x30) FUN_062c93c0        SetDirection()
    //  13  (0x34) LAB_062c9530        set_throttle()
    //  16  (0x40) 062ed730            SetAfterburner(): empty
    //  21  (0x54) LAB_062c89c0        OnObjectLeftSystem()
    //  24  (0x60) LAB_062c8a00        get_target()
    // ------------------------------------------------------------------

    // FUN_062c8a30 (called by the slot-0 thunk FUN_062c8a10): set_pointer(nullptr) on
    // +0xf4 (Face's watcher), +0x7c (Move's), +0x30 (m_Watcher30), then
    // FUN_062d2080.
    ~CFaceBehavior() override;

    // Slot 1, LAB_062c8ac0. The binder; on success SetContext(Param1, Param3, Param2) on
    // Face and Afterburner (not Move), then
    // m_Field1cc = Behavior_GetAngularSpeedXY(OwnerContext, 0, 1.0f) (FUN_062e5b20).
    bool SetContext(IObjRW* param1, IBehaviorManager* param2, SystemManager* param3) override;

    // Slot 3, FUN_062c9320: Behavior::OnEngage (FUN_062d20d0), zeroes
    // m_LockedOn/m_EngineKillStateElapsed/m_FaceAxisSet/m_FaceAxisX/Y/Z/m_AfterburnerElapsed,
    // SetAvoidanceAllowed(0, 3), and FUN_062e91d0(SysMgr+0x18, m_KillEngine == 0).
    void OnEngage() override;

    // Slot 4, FUN_062c9380. Clears m_Watcher30 unless StateFlags bit 0x2; Commit() on Face
    // and Afterburner (afterburner off); then FUN_062d20f0 (Behavior::OnDisengage).
    void OnDisengage() override;

    // Slot 5, LAB_062c8c10 (RET 4, argument unread). Fast path: StateFlags bit 0x2,
    // m_TargetKind2c == 1 and a live m_Watcher30 give bDisabled ? 3 : 1. Otherwise re-derives
    // m_Watcher30 (FUN_062e74a0) and runs the gate checks (+0x1364 FUN_062ecb20, the manager's
    // Pathfind +0x260/+0x264, +0x16e4 FUN_062e8280, a distance test against DAT_0639f9c8 and
    // FUN_062e8830); see the .cpp.
    int OnEvaluateReadiness(float unused) override;

    // Slot 6, LAB_062c8d80 (RET 4). 2 when PlayerTrailAvailable is false; otherwise
    // TargetManager::RetargetOwner (FUN_062ee940) with the owner's get_target(), returning 1.
    EvaluateResult Evaluate(unsigned int context) override;

    // Slot 7, LAB_062c8de0 (410 instructions); see the .cpp for the per-branch trace.
    int Update();

    // Slot 7: IBehaviorManager::UpdateBehaviorTick dispatches through vtable +0x1c.
    int OnUpdate() override { return Update(); }

    // Slot 10, LAB_062c8b30. Reads the DirectiveFaceOp's m_KillEngine and Mode (kind 1..4)
    // into m_TargetKind2c: kind 1 re-points m_Watcher30 at FUN_062e74a0's result; kind 2 copies
    // a Vector from +0x14 into m_TargetPosition5c; kind 3 a Matrix from +0x20 into
    // m_OrientMatrix38; kind 4 only sets the flag. Reached cases set StateFlags bit 0x2 and return
    // true; a null Message or an out-of-range kind clears it and returns false.
    bool OnApplyDirective(void* directiveOp) override;

    // Slot 12, FUN_062c93c0. The gate is `Dot(Offset, Offset) > 0.0f` (DAT_06399408 == 0.0f,
    // strictly greater). On the set path m_FaceAxisSet=1,
    // m_FaceAxisX=-Offset.y, m_FaceAxisY=-Offset.x, m_FaceAxisZ=Offset.z; then, when
    // IBehaviorManager::GetTurnSensitivityFactor() (FUN_062d4b20, manager +0x164) is
    // strictly greater than 0.0 (DAT_0639c430
    // is an all-zero double), both m_FaceAxisX and m_FaceAxisY are multiplied by
    // 1.0f/Sensitivity (DAT_0639a1d0 == 1.0f); then each is clamped into
    // [-1.0f, +1.0f] (DAT_06399404 == -1.0f, DAT_0639a1d0 == +1.0f).
    void SetDirection(Vector const& offset) override;

    // Slot 13, LAB_062c9530: `MOV byte [ECX+0x1d4],1; RET 4` -- an abort request Update()'s
    // entry guard consumes; the throttle argument is unread.
    void SetThrottle(float throttle) override;

    // Slot 16 is 062ed730, an empty `RET 4`, replacing Behavior's FUN_062d2110.
    void SetAfterburner(bool on) override { (void)on; }

    // Slot 21, LAB_062c89c0: clears m_Watcher30 when its object's get_id() is Id.
    void OnObjectLeftSystem(void* arg) override;

    // Slot 24, LAB_062c8a00: m_Watcher30's watched pointer minus 8, or null.
    IObjRW const* GetTarget() override;

    // The same `Ptr ? Ptr - 8 : 0` the slot-24 body computes, kept as the non-virtual helper
    // Update() uses (retail inlines it there).
    IObjRW* GetWatchedRawBlock() const;

public:
    // ------------------------------------------------------------------
    // Fields, ascending offset; +0x04..+0x29 is Behavior's. Retail size 0x1dc.
    // ------------------------------------------------------------------

    int m_TargetKind2c;             // +0x2c. Zeroed by ctor. "Target kind" selector (1=watched-object
                                   // candidate, 2=fixed Vector, 3=fixed Matrix, 4=flag-only) --
                                   // written by OnApplyDirective() from Message->+0xc.
    BaseWatcher m_Watcher30;        // +0x30 (ends +0x38). Zeroed by ctor; the dtor clears it.
    Matrix m_OrientMatrix38;        // +0x38 (ends +0x5c). OnApplyDirective kind 3 copies 9 dwords
                                   // from Message->+0x20.
    Vector m_TargetPosition5c;      // +0x5c (ends +0x68). OnApplyDirective kind 2 copies 3 dwords
                                   // from Message->+0x14.

    // +0x68. Unlike the sibling behaviors, SetContext/OnDisengage never call it; only the
    // dtor clears its watcher (+0x7c).
    CMoveIdea m_Move;    // +0x68.
    CFaceIdea m_Face;    // +0xe0.
    // +0x1a0 (ctor .text:062c8934). Slot 0 in SetContext (.text:062c8b08), slot 4 in
    // OnDisengage (062c93b5) and Update (062c8f16), slot 1 in Update (062c8ec5).
    CAfterburnerIdea m_Afterburner;
    unsigned char m_FaceAxisSet;     // +0x1b4. SetDirection() set path: Update faces m_FaceAxisX/Y/Z instead of the
                                    // target; OnEngage clears
    unsigned char Pad1b5[0x1b8 - 0x1b5];
    float m_FaceAxisX;                  // +0x1b8. Zeroed by ctor/OnEngage(). SetDirection()
                                      // writes -Offset.y (pre-clamp) on the set path.
    float m_FaceAxisY;                  // +0x1bc. Zeroed by ctor/OnEngage(). SetDirection()
                                      // writes -Offset.x (pre-clamp) on the set path.
    float m_FaceAxisZ;                  // +0x1c0. Zeroed by ctor/OnEngage(). SetDirection()
                                      // writes Offset.z (unclamped, unnegated) on the set path.
    unsigned char m_KillEngine;           // +0x1c4. Set to 1 by ctor. OnApplyDirective() overwrites it
                                      // from the op's m_KillEngine; OnEngage() passes m_KillEngine == 0 to
                                      // FUN_062e91d0.
    unsigned char m_LockedOn;         // +0x1c5. Zeroed by ctor/OnEngage(). Set when the target is within pi/16; then
                                     // engineKillFaceTime runs
    unsigned char Pad1c6[0x1c8 - 0x1c6];
    // +0x1c8: seconds the current engine-kill state has been held (x87 accesses at
    // .text:062c8f26 / 062c8fd8 / 062c8fbe), compared against m_EngineKillParams'
    // engineKillSearchTime / engineKillFaceTime.
    float m_EngineKillStateElapsed;                  // +0x1c8. Zeroed by ctor/OnEngage().
    float m_Field1cc;                  // +0x1cc. Zeroed by ctor; SetContext() stores Behavior_GetAngularSpeedXY(Owner, 0,
                                     // 1.0f); no reader
    float m_Field1d0;                  // +0x1d0. Set to 0.9f by ctor. No other access found.
    unsigned char m_ThrottleRequested; // +0x1d4. Set by set_throttle() (slot 13); Update consumes it and finishes with
                                      // result 2
    unsigned char Pad1d5[0x1d8 - 0x1d5];
    // +0x1d8: seconds spent turning toward the target while the bearing is still wide
    // (.text:062c8ea6 / 062c8e68), capped by m_EngineKillParams.engineKillAfterburnerTime.
    float m_AfterburnerElapsed;                   // +0x1d8. Zeroed by ctor/OnEngage().
};

static_assert(offsetof(CFaceBehavior, m_TargetKind2c) == 0x2c, "CFaceBehavior::TargetKind2c offset");
static_assert(offsetof(CFaceBehavior, m_Watcher30) == 0x30, "CFaceBehavior::Watcher30 offset");
static_assert(offsetof(CFaceBehavior, m_OrientMatrix38) == 0x38, "CFaceBehavior::OrientMatrix38 offset");
static_assert(offsetof(CFaceBehavior, m_TargetPosition5c) == 0x5c, "CFaceBehavior::TargetPosition5c offset");
static_assert(offsetof(CFaceBehavior, m_Move) == 0x68, "CFaceBehavior::Move offset");
static_assert(offsetof(CFaceBehavior, m_Face) == 0xe0, "CFaceBehavior::Face offset");
static_assert(offsetof(CFaceBehavior, m_Afterburner) == 0x1a0, "CFaceBehavior::Afterburner offset");
static_assert(offsetof(CFaceBehavior, m_FaceAxisSet) == 0x1b4, "CFaceBehavior::bFaceAxisSet offset");
static_assert(offsetof(CFaceBehavior, m_FaceAxisX) == 0x1b8, "CFaceBehavior::FaceAxisX offset");
static_assert(offsetof(CFaceBehavior, m_FaceAxisY) == 0x1bc, "CFaceBehavior::FaceAxisY offset");
static_assert(offsetof(CFaceBehavior, m_FaceAxisZ) == 0x1c0, "CFaceBehavior::FaceAxisZ offset");
static_assert(offsetof(CFaceBehavior, m_KillEngine) == 0x1c4, "CFaceBehavior::bKillEngine offset");
static_assert(offsetof(CFaceBehavior, m_LockedOn) == 0x1c5, "CFaceBehavior::bLockedOn offset");
static_assert(offsetof(CFaceBehavior, m_EngineKillStateElapsed) == 0x1c8, "CFaceBehavior::EngineKillStateElapsed offset");
static_assert(offsetof(CFaceBehavior, m_Field1cc) == 0x1cc, "CFaceBehavior::Field1cc offset");
static_assert(offsetof(CFaceBehavior, m_Field1d0) == 0x1d0, "CFaceBehavior::Field1d0 offset");
static_assert(offsetof(CFaceBehavior, m_ThrottleRequested) == 0x1d4, "CFaceBehavior::bThrottleRequested offset");
static_assert(offsetof(CFaceBehavior, m_AfterburnerElapsed) == 0x1d8, "CFaceBehavior::AfterburnerElapsed offset");
static_assert(sizeof(CFaceBehavior) >= 0x1dc, "CFaceBehavior minimum size (largest field actually read/written this pass)");

// Retail object size from the factory's `PUSH 0x1dc` before operator_new. The upper bound
// catches fields declared past the end of the retail object.
static_assert(sizeof(CFaceBehavior) <= 0x1dc, "CFaceBehavior must not exceed its retail size 0x1dc");
