// CruiseBehavior: the AI behavior that engages the ship's cruise engine.
//
// A single-inheritance child of Behavior with no field of its own; slots 3 and 4 call
// ThrustManager::engage_cruise. The vtable notes are below the includes.
//
// Retail: Common.dll, class CruiseBehavior.

#pragma once

#include "../../../include/common_exports.h"
#include "../common_behavior.h"  // Behavior

#include <cstddef>

// ============================================================================
// CruiseBehavior -- AI "engage cruise engine" state (Behavior family)
// ============================================================================
//
// RTTI: COL .rdata:0x063a90dc -> ".?AVCruiseBehavior@@" (.data:0x063ebfd0), numBaseClasses
// = 2 (self + Behavior): single inheritance, like IdleBehavior.
//
// Constructor FUN_062ce360: FUN_062d2020 and the vtable only; no field of its own, no
// sub-object. Slot 0 is FUN_062c7090, the scalar-deleting-dtor thunk shared by 7 vtables.
//
// Slot 1 (LAB_062cf3e0) is a bare `JMP FUN_062d2090` (the binder), also used by 0639f650,
// DrasticEvadeBehavior (0639f8f0) and 0639feb8. Slots 3/4 call ThrustManager::engage_cruise.
// Slot 5 (LAB_062ce3c0) is ICF-shared with IdleBehavior::SetModeFromFlags and 0639ffb0.
// Slot 6 (LAB_062d1730) is `return 1`, shared with 0639f5f4 and 063a0258.
// ============================================================================

class CCruiseBehavior : public CBehavior  // retail: CruiseBehavior
{
public:
    // Retail's ctor argument is the behavior type id (12, "Cruise"), pushed by the factory out of
    // the descriptor's +0x04 -- see Behavior::TypeId in common_behavior.h.
    explicit CCruiseBehavior(int inTypeID);
    ~CCruiseBehavior() override;

    // ------------------------------------------------------------------
    // Vtable (.rdata:0x0639fd4c, 27 slots):
    //   0  (0x00) FUN_062c7090        scalar-deleting-dtor thunk, ICF-shared
    //   1  (0x04) LAB_062cf3e0        SetContext() (`JMP FUN_062d2090`)
    //   3  (0x0c) FUN_062ce380        Engage()
    //   4  (0x10) FUN_062ce3a0        Disengage()
    //   5  (0x14) LAB_062ce3c0        SetModeFromFlags() (ICF-shared w/ IdleBehavior)
    //   6  (0x18) LAB_062d1730        `return 1`
    //   7  (0x1c) LAB_062ce3e0        Update()
    // The rest are Behavior's base entries (see common_behavior.h).
    // ------------------------------------------------------------------

    // Slot 1, LAB_062cf3e0: the binder FUN_062d2090 (Behavior::BindContext).
    bool SetContext(IObjRW* param1, IBehaviorManager* param2, SystemManager* param3);

    // Slot 3, FUN_062ce380: FUN_062d20d0 (Behavior::OnEngage), then
    // ThrustManager::engage_cruise(m_SysMgr+0x18, true).
    void Engage();

    // Slot 4, FUN_062ce3a0: ThrustManager::engage_cruise(m_SysMgr+0x18, false), then
    // FUN_062d20f0 (Behavior::OnDisengage).
    void Disengage();

    // Slot 5, LAB_062ce3c0: `Readiness = Flag29 ? 3 : 1`, returned. RET 4.
    int SetModeFromFlags();

    // Slot 7, LAB_062ce3e0: `m_UpdateResult = m_OwnerContext ? 1 : 3`, returned.
    int Update();

    // Slot 7: IBehaviorManager::UpdateBehaviorTick dispatches through vtable +0x1c.
    int OnUpdate() override { return Update(); }

    // Slots 3/4/5/6 of the vftable (.rdata:0639fd4c). Slot 6 is LAB_062d1730
    // `MOV EAX,1; RET 4` (shared with FreeFlightBehavior slot 6 and NullBehavior slot 5).
    void OnEngage() override { Engage(); }                              // 3 FUN_062ce380
    void OnDisengage() override { Disengage(); }                           // 4 FUN_062ce3a0
    int OnEvaluateReadiness(float) override { return SetModeFromFlags(); }         // 5 LAB_062ce3c0
    EvaluateResult Evaluate(unsigned int) override { return (EvaluateResult)1; } // 6

    // No fields of its own: Behavior's +0x04..+0x29 only; retail size 0x2c.
};


// Retail object size from the factory's `PUSH 0x2c` before operator_new.
static_assert(sizeof(CCruiseBehavior) == 0x2c, "CCruiseBehavior size == retail operator_new argument");
