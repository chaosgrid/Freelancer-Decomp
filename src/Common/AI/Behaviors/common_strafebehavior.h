// StrafeBehavior: the AI behavior (type 13, "Strafe") that makes strafing runs at a target or runs
// away to the side.
//
// A single-inheritance child of Behavior; the factory allocates 0x1bc bytes. StrafeMode lists its
// modes. The vtable notes are below the includes.
//
// Retail: Common.dll, class StrafeBehavior.

#pragma once

#include "../../../include/common_exports.h"
#include "../common_behavior.h" // Behavior
#include "../Ideas/common_idea.h"     // MoveIdea, FaceIdea, AfterburnerIdea (embedded sub-objects)

#include <cstddef>

struct IObjInspect;          // common_iface.h -- SelectStrafePoint's second argument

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
// StrafeBehavior::m_StrafeMode48 (+0x48) and the Mode argument of SelectStrafePoint.
enum StrafeMode
{
    STRAFE_MODE_ATTACK = 0,    // run at the target (scale m_ScaleNear58 / m_ScaleFar5c); re-picks at m_TriggerRange2c
    STRAFE_MODE_RUN_AWAY = 1,   // fly to the point m_StrafeDistance34 off to the side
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
    // personality's m_StrafeParams into +0x34/+0x58/+0x5c; +0x48 = 2.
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
    bool OnApplyDirective(void* directiveOp) override;

    // FUN_062c9810. Mode 0 aims at Target (or its subtarget),
    // mode 1 picks a point m_StrafeDistance34 off to the side; both arms hand the point to the
    // MoveIdea and FaceIdea, and every path ends with m_StrafeMode48 = Mode.
    void SelectStrafePoint(int mode, IObjInspect const* target);

    // ---- StrafeBehavior's own fields ----
    float m_TriggerRange2c;        // +0x2c. OnEngage: angular distance * (1 + the 0.1-step
                                 // loop counter); OnUpdate mode 0 re-picks the strafe point
                                 // once the obstacle/target distance drops below it.
    unsigned char m_Opaque30[0x34 - 0x30];
    float m_StrafeDistance34;      // +0x34. OnEngage: Personality.m_StrafeParams.strafeRunAwayDistance.
    Vector m_StrafeDir38;          // +0x38. OnEngage: -column 2 of the ship's rotation.
    float m_ForwardExtent44;       // +0x44. OnEngage: the watched object's archetype Min.z.
    int m_StrafeMode48;            // +0x48. 0/1/2; ctor, SetContext and OnEngage set 2.
    Vector m_StrafePoint4c;        // +0x4c
    float m_ScaleNear58;           // +0x58. OnEngage: m_StrafeParams.strafeAttackThrottle (MoveIdea
                                 // scale when the bearing to the target is below pi/8).
    float m_ScaleFar5c;            // +0x5c. OnEngage: m_StrafeParams.strafeTurnThrottle.
    int m_Field60;                 // +0x60. Ctor/SetContext 2; OnEvaluateReadiness writes 1; no reader
    unsigned char m_Field64;       // +0x64. SetContext/OnEngage clear it; no reader
    unsigned char Pad65[0x68 - 0x65];
    int m_Field68;                 // +0x68. SetContext: 999; no reader
    int m_Field6c;                 // +0x6c. SetContext: 0; no reader
    CMoveIdea m_Move;         // +0x70,  ctor FUN_062d4e60
    CFaceIdea m_Face;         // +0xe8,  ctor FUN_062d6750
    CAfterburnerIdea m_Afterburner;  // +0x1a8, ctor FUN_062da500
};

static_assert(offsetof(CStrafeBehavior, m_TriggerRange2c) == 0x2c, "CStrafeBehavior::TriggerRange2c offset");
static_assert(offsetof(CStrafeBehavior, m_StrafeDistance34) == 0x34, "CStrafeBehavior::StrafeDistance34 offset");
static_assert(offsetof(CStrafeBehavior, m_StrafeDir38) == 0x38, "CStrafeBehavior::StrafeDir38 offset");
static_assert(offsetof(CStrafeBehavior, m_ForwardExtent44) == 0x44, "CStrafeBehavior::ForwardExtent44 offset");
static_assert(offsetof(CStrafeBehavior, m_StrafeMode48) == 0x48, "CStrafeBehavior::StrafeMode48 offset");
static_assert(offsetof(CStrafeBehavior, m_StrafePoint4c) == 0x4c, "CStrafeBehavior::StrafePoint4c offset");
static_assert(offsetof(CStrafeBehavior, m_ScaleNear58) == 0x58, "CStrafeBehavior::ScaleNear58 offset");
static_assert(offsetof(CStrafeBehavior, m_ScaleFar5c) == 0x5c, "CStrafeBehavior::ScaleFar5c offset");
static_assert(offsetof(CStrafeBehavior, m_Field60) == 0x60, "CStrafeBehavior::Field60 offset");
static_assert(offsetof(CStrafeBehavior, m_Field64) == 0x64, "CStrafeBehavior::Field64 offset");
static_assert(offsetof(CStrafeBehavior, m_Field68) == 0x68, "CStrafeBehavior::Field68 offset");
static_assert(offsetof(CStrafeBehavior, m_Field6c) == 0x6c, "CStrafeBehavior::Field6c offset");
static_assert(offsetof(CStrafeBehavior, m_Move) == 0x70, "CStrafeBehavior::Move offset");
static_assert(offsetof(CStrafeBehavior, m_Face) == 0xe8, "CStrafeBehavior::Face offset");
static_assert(offsetof(CStrafeBehavior, m_Afterburner) == 0x1a8, "CStrafeBehavior::Afterburner offset");
static_assert(sizeof(CStrafeBehavior) == 0x1bc, "CStrafeBehavior size must match retail 0x1bc");
