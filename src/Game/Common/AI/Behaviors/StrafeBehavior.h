// StrafeBehavior: the AI behavior (type 13, "Strafe") that makes strafing runs at a target or runs
// away to the side.
//
// A single-inheritance child of Behavior; the factory allocates 0x1bc bytes. StrafeMode lists its
// modes. The vtable notes are below the includes.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class StrafeBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h" // Behavior
#include "AI/Ideas/Idea.h"  // AfterburnerIdea
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"

#include <cstddef>

struct IObjInspect;          // IObjInspectImpl.h -- SelectStrafePoint's second argument

// ============================================================================
// StrafeBehavior -- behavior type 13 ("Strafe"), factory body at .text:062d1cc0
// (operator new(0x1bc), then FUN_062c9540). Single-inheritance child of Behavior (RTTI).
//
// Vtable .rdata:0639f9dc, 27 slots. Overrides of Behavior's table:
//    0  FUN_062c95c0  scalar-deleting dtor around FUN_062c95e0
//    1  LAB_062c9660  SetContext
//    3  LAB_062ca1e0  OnEngage
//    4  FUN_062ca310  OnDisengage
//    5  LAB_062c9720  OnEvaluateReadiness
//    7  LAB_062c9d20  OnUpdate
//   10  LAB_062c96e0  OnApplyDirective
// Every other slot is Behavior's own entry.
// ============================================================================
// StrafeBehavior::m_StrafeMode (+0x48) and the Mode argument of SelectStrafePoint.
enum StrafeMode
{
    STRAFE_MODE_ATTACK = 0,    // run at the target (scale m_AttackThrottle / m_TurnThrottle); re-picks at m_TriggerRange
    STRAFE_MODE_RUN_AWAY = 1,   // fly to the point m_StrafeDistance off to the side
    STRAFE_MODE_START = 2,     // ctor / SetContext / OnEngage value: Update picks the first attack point
};

class CStrafeBehavior : public CBehavior  // retail: StrafeBehavior
{
public:
    // FUN_062c9540: FUN_062d2020(TypeId), MoveIdea +0x70, FaceIdea +0xe8,
    // AfterburnerIdea +0x1a8, vptr, +0x60 = 2, +0x48 = 2.
    explicit CStrafeBehavior(int inTypeID);
    // FUN_062c95e0 (slot 0 FUN_062c95c0 is the scalar-deleting thunk): the two embedded
    // ideas' BaseWatcher teardowns (+0xfc, +0x84) and ~Behavior -- the members' own dtors.
    ~CStrafeBehavior() override;

    CStrafeBehavior(CStrafeBehavior const&) = delete;
    CStrafeBehavior& operator=(CStrafeBehavior const&) = delete;

    // Slot 1, LAB_062c9660 (RET 0xc): FUN_062d2090; on success the three ideas' slot 0
    // (FaceIdea, MoveIdea, AfterburnerIdea, in that order) with (Owner, Sys, Manager),
    // then +0x60 = 2, +0x48 = 2, byte +0x64 = 0, +0x6c = 0, +0x68 = 999. Returns the
    // binder's result.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    // Slot 3, LAB_062ca1e0: FUN_062d20d0, SetAvoidanceAllowed(1, 3), the angular trigger range
    // (+0x2c), the ship's forward extent (+0x44), the strafe direction (-column 2), and the
    // personality's strafeParams into +0x34/+0x58/+0x5c; +0x48 = 2.
    void OnEngage() override;

    // Slot 4, FUN_062ca310: MoveIdea.PublishTargetID(0), the three ideas' Commit
    // (MoveIdea, FaceIdea, AfterburnerIdea), then `JMP FUN_062d20f0`.
    void OnDisengage() override;

    // Slot 5, LAB_062c9720 (RET 4, argument unread): 1 (and +0x60 = 1) when the gun
    // convergence gate is clear, the target is a ship-class object, this ship is one too,
    // and the target's speed squared is <= 400; else 2; 3 with +0x29. Stored at +0x0c.
    int OnEvaluateReadiness(float unused) override;

    // Slot 7, LAB_062c9d20.
    int OnUpdate() override;

    // Slot 10, LAB_062c96e0 (RET 4): Op non-null and FUN_062e74a0(Sys+0x34, &Op.TargetId) non-null
    // -> StateFlags |= 2, true; else StateFlags &= ~2, false.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;

    // FUN_062c9810. Mode 0 aims at Target (or its subtarget),
    // mode 1 picks a point m_StrafeDistance off to the side; both arms hand the point to the
    // MoveIdea and FaceIdea, and every path ends with m_StrafeMode = Mode.
    void SelectStrafePoint(StrafeMode mode, IObjInspect const* target);

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    // ---- StrafeBehavior's own fields ----
    float m_TriggerRange;        // +0x2c. OnEngage: angular distance * (1 + the 0.1-step
                                 // loop counter); OnUpdate mode 0 re-picks the strafe point
                                 // once the obstacle/target distance drops below it.
    // The original has four bytes here (+0x30) that no code touches.
    float m_StrafeDistance;      // +0x34. OnEngage: Personality.strafeParams.strafeRunAwayDistance.
    Vector m_StrafeDir;          // +0x38. OnEngage: -column 2 of the ship's rotation.
    float m_ForwardExtent;       // +0x44. OnEngage: the watched object's archetype Min.z.
    StrafeMode m_StrafeMode;     // +0x48. Ctor, SetContext and OnEngage set START.
    Vector m_StrafePoint;        // +0x4c
    float m_AttackThrottle;           // +0x58. OnEngage: strafeParams.strafeAttackThrottle (MoveIdea
                                 // scale when the bearing to the target is below pi/8).
    float m_TurnThrottle;            // +0x5c. OnEngage: strafeParams.strafeTurnThrottle.
    // The original has an int here (+0x60) that the constructor and SetContext() set to 2 and OnEvaluateReadiness() to 1; nothing reads it.
    // The original has a byte here (+0x64) that SetContext() and OnEngage() zero; nothing reads it.
    // The original has an int here (+0x68) that SetContext() sets to 999; nothing reads it.
    // The original has an int here (+0x6c) that SetContext() zeroes; nothing reads it.
    CMoveIdea m_Move;         // +0x70,  ctor FUN_062d4e60
    CFaceIdea m_Face;         // +0xe8,  ctor FUN_062d6750
    CAfterburnerIdea m_Afterburner;  // +0x1a8, ctor FUN_062da500
};
