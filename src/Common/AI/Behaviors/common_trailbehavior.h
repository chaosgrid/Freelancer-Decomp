// TrailBehavior: the AI behavior (type 3, "Trail") that trails a target ship.
//
// A single-inheritance child of Behavior built from a MatchThrottle2Idea, a FaceIdea, a MoveIdea
// and an AfterburnerIdea. The constructor and layout notes are below the includes.
//
// Retail: Common.dll, class TrailBehavior.

#pragma once

#include "../../../include/common_exports.h"
#include "../common_behavior.h"  // Behavior
#include "../../../include/common_goods.h"     // BaseWatcher
#include "../Ideas/common_idea.h"      // MatchThrottle2Idea, FaceIdea, MoveIdea, AfterburnerIdea

#include <cstddef>

class IBehaviorManager;
class SystemManager;
struct IObjRW;

// ============================================================================
// TrailBehavior -- behavior type 3 ("Trail", g_DescTrail in common_behaviortypes.cpp). Single-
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
    bool OnApplyDirective(void* directiveOp) override;
    // Slot 12, FUN_062cb170 (RET 4).
    void SetDirection(Vector const& dir) override;
    // Slot 14, LAB_062cb2a0: `ADD ECX,0x2c; JMP FUN_062d6700` -- MatchThrottle2Idea::SetMatchCruise.
    void SetCruise(bool on) override;

    // ---- TrailBehavior's own fields ----
    CMatchThrottle2Idea m_MatchThrottle; // +0x2c
    CFaceIdea m_Face;                  // +0x88
    CMoveIdea m_Move;                  // +0x148
    CAfterburnerIdea m_Afterburner;    // +0x1c0
    BaseWatcher m_DirectiveTarget;    // +0x1d4, OnApplyDirective's DirectiveTrailOp target
    unsigned m_LeaderID1dc;           // +0x1dc, id of the ship last trailed (OnEngage / OnUpdate)
    unsigned char m_HasDirectiveTarget1e0; // +0x1e0, OnApplyDirective sets, SetContext / OnDisengage clear
    unsigned char Pad1e1[3];
    float m_TrailOffset1e4;           // +0x1e4, ctor 0; OnUpdate: leader extent + m_TrailDistance1e8
    float m_TrailDistance1e8;         // +0x1e8, ctor 50.0f; op +0x10, SetDirection z, m_TrailParams.TrailDistance
    unsigned char m_Lagging1ec;      // +0x1ec, not written by the ctor; OnEngage clears
    unsigned char Pad1ed[3];
    float m_FacingCos1f0;             // +0x1f0, ctor cos(pi/6); OnEngage cos(m_TrailParams.trailLockConeAngle)
    float m_LagTimer1f4;              // +0x1f4, not written by the ctor; OnEngage clears
    float m_AxisTimer1f8;             // +0x1f8, not written by the ctor; OnEngage clears
    float m_LagTime1fc;               // +0x1fc, ctor 2.5f; m_TrailParams.trailBreakTime
    float m_AxisPause200;             // +0x200, ctor 5.0f; never reloaded
    float m_AxisTime204;              // +0x204, ctor 3.0f; m_TrailParams.trailMinNoLockTime
    float m_AxisZ208;                 // +0x208, ctor 0; m_TrailParams.trailBreakRollThrottle
    unsigned char m_Afterburner20c;  // +0x20c, ctor 0; m_TrailParams.trailBreakAfterburner
    unsigned char Pad20d[3];
    float m_Scale210;                 // +0x210, ctor 1.0f; m_TrailParams.trailMaxTurnThrottle (also FaceIdea +0x94)
    unsigned char m_AxisArmed214;    // +0x214, ctor 0
    unsigned char Pad215[3];
    float m_SightTimer218;            // +0x218, not written by the ctor; OnEngage clears
    float m_SightTime21c;             // +0x21c, ctor 4.0f
    float m_TrailExtent220;           // +0x220, not written by the ctor; OnUpdate
    float m_Field224;                 // +0x224, ctor 0x3d1de9e7; no reader in this class's code
    float m_Field228;                 // +0x228, ctor 400.0f; no reader in this class's code
    unsigned char m_DirectionSet22c; // +0x22c, SetDirection sets, ctor / OnEngage clear
    unsigned char Pad22d[3];
    float m_DirectionX230;            // +0x230, SetDirection: -Dir.y normalised, clamped [-1,1]
    float m_DirectionY234;            // +0x234, SetDirection: -Dir.x normalised, clamped [-1,1]
    float m_DirectionZ238;            // +0x238, SetDirection: 0
    unsigned char m_MatchThrottle23c; // +0x23c, OnUpdate: the MatchThrottle2Idea is driving
    unsigned char Pad23d[3];
    float m_Field240;                 // +0x240, ctor 20.0f; no reader in this class's code
    float m_CatchUpRange244;          // +0x244, ctor 1500.0f; handed to MatchThrottle2Idea
};

static_assert(offsetof(CTrailBehavior, m_MatchThrottle) == 0x2c, "CTrailBehavior::MatchThrottle offset");
static_assert(offsetof(CTrailBehavior, m_Face) == 0x88, "CTrailBehavior::Face offset");
static_assert(offsetof(CTrailBehavior, m_Move) == 0x148, "CTrailBehavior::Move offset");
static_assert(offsetof(CTrailBehavior, m_Afterburner) == 0x1c0, "CTrailBehavior::Afterburner offset");
static_assert(offsetof(CTrailBehavior, m_DirectiveTarget) == 0x1d4, "CTrailBehavior::DirectiveTarget offset");
static_assert(offsetof(CTrailBehavior, m_LeaderID1dc) == 0x1dc, "CTrailBehavior::LeaderId1dc offset");
static_assert(offsetof(CTrailBehavior, m_HasDirectiveTarget1e0) == 0x1e0, "CTrailBehavior::bHasDirectiveTarget1e0 offset");
static_assert(offsetof(CTrailBehavior, m_TrailOffset1e4) == 0x1e4, "CTrailBehavior::TrailOffset1e4 offset");
static_assert(offsetof(CTrailBehavior, m_TrailDistance1e8) == 0x1e8, "CTrailBehavior::TrailDistance1e8 offset");
static_assert(offsetof(CTrailBehavior, m_Lagging1ec) == 0x1ec, "CTrailBehavior::bLagging1ec offset");
static_assert(offsetof(CTrailBehavior, m_FacingCos1f0) == 0x1f0, "CTrailBehavior::FacingCos1f0 offset");
static_assert(offsetof(CTrailBehavior, m_LagTimer1f4) == 0x1f4, "CTrailBehavior::LagTimer1f4 offset");
static_assert(offsetof(CTrailBehavior, m_AxisTimer1f8) == 0x1f8, "CTrailBehavior::AxisTimer1f8 offset");
static_assert(offsetof(CTrailBehavior, m_LagTime1fc) == 0x1fc, "CTrailBehavior::LagTime1fc offset");
static_assert(offsetof(CTrailBehavior, m_AxisPause200) == 0x200, "CTrailBehavior::AxisPause200 offset");
static_assert(offsetof(CTrailBehavior, m_AxisTime204) == 0x204, "CTrailBehavior::AxisTime204 offset");
static_assert(offsetof(CTrailBehavior, m_AxisZ208) == 0x208, "CTrailBehavior::AxisZ208 offset");
static_assert(offsetof(CTrailBehavior, m_Afterburner20c) == 0x20c, "CTrailBehavior::bAfterburner20c offset");
static_assert(offsetof(CTrailBehavior, m_Scale210) == 0x210, "CTrailBehavior::Scale210 offset");
static_assert(offsetof(CTrailBehavior, m_AxisArmed214) == 0x214, "CTrailBehavior::bAxisArmed214 offset");
static_assert(offsetof(CTrailBehavior, m_SightTimer218) == 0x218, "CTrailBehavior::SightTimer218 offset");
static_assert(offsetof(CTrailBehavior, m_SightTime21c) == 0x21c, "CTrailBehavior::SightTime21c offset");
static_assert(offsetof(CTrailBehavior, m_TrailExtent220) == 0x220, "CTrailBehavior::TrailExtent220 offset");
static_assert(offsetof(CTrailBehavior, m_Field224) == 0x224, "CTrailBehavior::Field224 offset");
static_assert(offsetof(CTrailBehavior, m_Field228) == 0x228, "CTrailBehavior::Field228 offset");
static_assert(offsetof(CTrailBehavior, m_DirectionSet22c) == 0x22c, "CTrailBehavior::bDirectionSet22c offset");
static_assert(offsetof(CTrailBehavior, m_DirectionX230) == 0x230, "CTrailBehavior::DirectionX230 offset");
static_assert(offsetof(CTrailBehavior, m_DirectionZ238) == 0x238, "CTrailBehavior::DirectionZ238 offset");
static_assert(offsetof(CTrailBehavior, m_MatchThrottle23c) == 0x23c, "CTrailBehavior::bMatchThrottle23c offset");
static_assert(offsetof(CTrailBehavior, m_Field240) == 0x240, "CTrailBehavior::Field240 offset");
static_assert(offsetof(CTrailBehavior, m_CatchUpRange244) == 0x244, "CTrailBehavior::CatchUpRange244 offset");
static_assert(sizeof(CTrailBehavior) == 0x248, "CTrailBehavior size must match retail 0x248");
