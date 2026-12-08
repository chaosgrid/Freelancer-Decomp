// TrailBehavior: the AI behavior (type 3, "Trail") that trails a target ship.
//
// A single-inheritance child of Behavior built from a MatchThrottle2Idea, a FaceIdea, a MoveIdea
// and an AfterburnerIdea. The constructor and layout notes are below the includes.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class TrailBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"  // Behavior
#include "AI/Ideas/Idea.h"  // AfterburnerIdea
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/MatchThrottle2Idea.h"
#include "AI/Ideas/FaceIdea.h"

#include <cstddef>

class IBehaviorManager;
class SystemManager;
struct IObjRW;

// ============================================================================
// TrailBehavior -- behavior type 3 ("Trail", g_DescTrail in BehaviorTypes.cpp). Single-
// inheritance child of Behavior (RTTI).
//
// Constructor FUN_062ca350 builds, in this order:
//   +0x02c  MatchThrottle2Idea  FUN_062d5aa0
//   +0x088  FaceIdea            FUN_062d6750
//   +0x148  MoveIdea            FUN_062d4e60
//   +0x1c0  AfterburnerIdea     FUN_062da500
// then the bare BaseWatcher at +0x1d4, the vptr 0639fa6c and its scalars.
//
// Vtable .rdata:0639fa6c, 27 slots. Overrides of Behavior's table:
//    0  FUN_062ca4a0  scalar-deleting dtor around FUN_062ca4c0
//    1  LAB_062ca570  SetContext
//    3  LAB_062ca640  OnEngage
//    4  FUN_062ca7b0  OnDisengage
//    5  LAB_062ca820  OnEvaluateReadiness
//    6  LAB_062ca940  evaluate
//    7  LAB_062caa60  OnUpdate (the per-tick update)
//    8  LAB_062caa40  PostUpdate
//   10  LAB_062cb110  OnApplyDirective
//   12  FUN_062cb170  SetDirection
//   14  LAB_062cb2a0  SetCruise
// Every other slot is Behavior's own entry.
// ============================================================================
// Retail size 0x248.
class CTrailBehavior : public CBehavior  // retail: TrailBehavior
{
public:
    // FUN_062ca350.
    explicit CTrailBehavior(int inTypeID);
    // FUN_062ca4c0: set_pointer(0) on +0x1d4, +0x15c (MoveIdea's watcher), +0x9c (FaceIdea's)
    // and +0x40 (MatchThrottle2Idea's) -- the members' own destructors in reverse order --
    // then FUN_062d2080 (~Behavior).
    ~CTrailBehavior() override;

    CTrailBehavior(CTrailBehavior const&) = delete;
    CTrailBehavior& operator=(CTrailBehavior const&) = delete;

    // Slot 1, LAB_062ca570 (RET 0xc).
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;
    // Slot 3, LAB_062ca640 (RET 0): re-arm from the personality's TrailUseStruct.
    void OnEngage() override;
    // Slot 4, FUN_062ca7b0 (RET 0): release everything, then Behavior::OnDisengage.
    void OnDisengage() override;
    // Slot 5, LAB_062ca820 (RET 4, argument unread). Result stored at +0x0c.
    int OnEvaluateReadiness(float unused) override;
    // Slot 6, LAB_062ca940 (RET 4, argument unread): retarget the owner's target for the
    // player trail.
    EvaluateResult Evaluate(unsigned int context) override;
    // Slot 7, LAB_062caa60. Result stored at +0x10.
    int OnUpdate() override;
    // Slot 8, LAB_062caa40 (RET 0): MatchThrottle2Idea::SetObjectDB(m_DeltaTime) while it drives.
    void PostUpdate() override;
    // Slot 10, LAB_062cb110 (RET 4): take the DirectiveTrailOp's target and distance.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;
    // Slot 12, FUN_062cb170 (RET 4).
    void SetDirection(Vector const& dir) override;
    // Slot 14, LAB_062cb2a0: `ADD ECX,0x2c; JMP FUN_062d6700` -- MatchThrottle2Idea::SetMatchCruise.
    void SetCruise(bool on) override;

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    // ---- TrailBehavior's own fields ----
    CMatchThrottle2Idea m_MatchThrottle; // +0x2c
    CFaceIdea m_Face;                  // +0x88
    CMoveIdea m_Move;                  // +0x148
    CAfterburnerIdea m_Afterburner;    // +0x1c0
    BaseWatcher m_DirectiveTarget;    // +0x1d4, OnApplyDirective's DirectiveTrailOp target
    unsigned m_LeaderID;           // +0x1dc, id of the ship last trailed (OnEngage / OnUpdate)
    unsigned char m_HasDirectiveTarget; // +0x1e0, OnApplyDirective sets, SetContext / OnDisengage clear
    float m_TrailOffset;           // +0x1e4, ctor 0; OnUpdate: leader extent + m_TrailDistance
    float m_TrailDistance;         // +0x1e8, ctor 50.0f; op +0x10, SetDirection z, trailParams.TrailDistance
    unsigned char m_Lagging;      // +0x1ec, not written by the ctor; OnEngage clears
    float m_FacingCos;             // +0x1f0, ctor cos(pi/6); OnEngage cos(trailParams.trailLockConeAngle)
    float m_LagTimer;              // +0x1f4, not written by the ctor; OnEngage clears
    float m_AxisTimer;             // +0x1f8, not written by the ctor; OnEngage clears
    float m_LagTime;               // +0x1fc, ctor 2.5f; trailParams.trailBreakTime
    float m_AxisPause;             // +0x200, ctor 5.0f; never reloaded
    float m_AxisTime;              // +0x204, ctor 3.0f; trailParams.trailMinNoLockTime
    float m_BreakRollThrottle;                 // +0x208, ctor 0; trailParams.trailBreakRollThrottle
    unsigned char m_BreakAfterburner;  // +0x20c, ctor 0; trailParams.trailBreakAfterburner
    float m_MaxTurnThrottle;                 // +0x210, ctor 1.0f; trailParams.trailMaxTurnThrottle (also FaceIdea +0x94)
    unsigned char m_AxisArmed;    // +0x214, ctor 0
    float m_SightTimer;            // +0x218, not written by the ctor; OnEngage clears
    float m_SightTime;             // +0x21c, ctor 4.0f
    float m_TrailExtent;           // +0x220, not written by the ctor; OnUpdate
    // The original has a float here (+0x224) that the constructor sets to the bits 0x3d1de9e7; nothing reads it.
    // The original has a float here (+0x228) that the constructor sets to 400.0f; nothing reads it.
    unsigned char m_DirectionSet; // +0x22c, SetDirection sets, ctor / OnEngage clear
    float m_DirectionX;            // +0x230, SetDirection: -Dir.y normalised, clamped [-1,1]
    float m_DirectionY;            // +0x234, SetDirection: -Dir.x normalised, clamped [-1,1]
    float m_DirectionZ;            // +0x238, SetDirection: 0
    unsigned char m_MatchThrottleDriving; // +0x23c, OnUpdate: the MatchThrottle2Idea is driving
    // The original has a float here (+0x240) that the constructor sets to 20.0f; nothing reads it.
    float m_CatchUpRange;          // +0x244, ctor 1500.0f; handed to MatchThrottle2Idea
};
