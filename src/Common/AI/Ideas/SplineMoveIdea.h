// SplineMoveIdea: the idea that flies the ship along a Catmull-Rom spline segment
// (ICRSplineSegment), steering with an embedded MoveIdea and FaceIdea. The constructor and
// layout notes are below the includes.
//
// Retail: Common.dll, class SplineMoveIdea.

#pragma once

#include "Idea.h"  // BaseIdea
#include "Common/ICRSplineSegment.h"  // ICRSplineSegment (m_Spline, SetSpline)
#include "AI/Ideas/MoveIdea.h"  // MoveIdea (m_Move)
#include "AI/Ideas/FaceIdea.h"  // FaceIdea (m_Face, GetFaceAngle)

#include <cstddef>

// ============================================================================
// SplineMoveIdea : public BaseIdea -- Common.dll RTTI name
// ".?AVSplineMoveIdea@@". Ctor FUN_062d9bf0 (vptr 063a0568 at .text:062d9c46).
// ============================================================================
// Vtable 063a0568:
//   0 FUN_062d9c80 RET 0xc  SetContext     1 LAB_062d9d00 RET 4  Update
//   3 LAB_062da300 `MOV AX,0x16; RET`      4 LAB_062da310        Commit
//   2 / 5 BaseIdea's shared stubs
//
// Ctor, in order:
//   [ESI]          = PTR_LAB_063a0410 (BaseIdea's own vtable -- the base
//                    sub-object ctor, re-stamped at the end of the body)
//   [ESI+4]/[+8]   = 0, [ESI+0x10] byte = 0        -- BaseIdea's own span
//   ECX = ESI+0x14; CALL FUN_062d4e60              -- MoveIdea Move  @ +0x14
//   ECX = ESI+0x8c; CALL FUN_062d6750              -- FaceIdea Face  @ +0x8c
//   [ESI+0x150] byte = 0
//   [ESI+0x158]      = 0
//   [ESI]          = PTR_FUN_063a0568              -- final vtable install
//   [ESI+0x168]      = 0x41200000 (10.0f)
//   [ESI+0x16c]      = 0x42480000 (50.0f)
//   [ESI+0x154]      = 0x3f800000 (1.0f)
// Size 0x174 from the embedders' gaps: GotoBehavior +0x164..+0x2d8, DockBehavior
// (FUN_062c2e60) +0x168..+0x2dc.
//
// The +0x1c/+0x20/+0x48/+0x4c/+0x54/+0x58/+0x5c offsets Update() writes are the embedded
// MoveIdea's (this+0x14+N): Move.Handle / Context / Mode / m_MaxThrustBearing (restored to
// its ctor default pi) / Throttle / m_StopStyle / m_TargetKind48.
// ============================================================================
class CSplineMoveIdea : public CBaseIdea  // retail: SplineMoveIdea
{
public:
    CSplineMoveIdea();

    // Slot 0, FUN_062d9c80, RET 0xc.
    bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext) override;

    // Slot 1, LAB_062d9d00, RET 4. Follows the spline: steers the embedded Move to its m_P2
    // and the embedded Face to the far point (or the m_P2->m_P3 chord), and commits itself
    // once the end is reached. 3 = not ready, 0 = steering, 1 = done.
    int Update(float deltaTime) override;

    short GetKind() const override { return 0x16; }

    // FUN_062da3f0 (.text:062da3f0-062da3f6): `FLD float ptr [ECX+0x134]; RET` -- the
    // embedded FaceIdea's m_RemainingAngle (+0x8c + 0xa8). Only caller: DockBehavior's
    // approach tail at .text:062c4de2 on its SplineMoveIdea (+0x168).
    float GetFaceAngle() const { return m_Face.m_RemainingAngle; }

    // Slot 4, LAB_062da310.
    void Commit() override;

    // Folded at .text:062da4d0 (also IBehaviorManager::set_camera_mode, hence
    // Ghidra's label): `MOV [ECX+0x154],EAX; RET 4`. One call site, .text:062fe148,
    // ECX = GotoBehavior+0x164 -- a SplineMoveIdea, not the manager.
    void SetBankBlendCap(float value);

    // FUN_062da4e0, RET 4: m_BankBlendCap = Object->get_projected_throttle(Value, 1)
    // (`PUSH 0x1` at .text:062da4ea; no Mode ladder, unlike MoveIdea's). Callers
    // GotoBehavior::Update (.text:062fe190), DockBehavior::AdvancePreamble (062c48e6).
    void SetThrottleScale(float value);

    // FUN_062da410, RET 4. Sole call site .text:062fe74b (GotoBehavior+0x164).
    // m_WideMode = the raw byte, then an inlined Move.SetMode(...) (its [ESI+0x48] is
    // Move.Mode, [ESI+0x1c] Move.Handle).
    void SetWideMode(unsigned char value);

    // FUN_062da400, RET 4: m_StopStyle = Value, an integer (0 or 2). Callers
    // .text:062fe89f (GotoBehavior+0x164) and .text:062c435e (DockBehavior+0x168).
    void SetStopStyle(int value);

    // FUN_062da380, RET 4. Callers .text:062fe73a (GotoBehavior+0x164), 062c5a62.
    // FUN_062e5ab0 is Behavior_GetCoastDistance (DAT_0639e6c8 = 0.001f).
    //
    // Retail's body, in this class's own field names (its `[ESI+0x50]` is
    // 0x14+0x3c == Move.m_ArrivalRange, its `[ESI+0x58]` is 0x14+0x44 ==
    // Move.m_StopStyle and its `[ESI+0x6d]` is 0x14+0x59 == Move.m_KillEngineOffBearing):
    //   Move.m_ArrivalRange          = m_ExtrapolateBase;       // 062da387/062da397
    //   Spline                     = NewSpline;             // 062da39b
    //   Move.m_StopStyle             = 2;                     // 062da3a1
    //   Move.m_KillEngineOffBearing = 0;                     // 062da3a8
    //   m_MaxSpeed15c  = Behavior_GetSpeed(Object, 1.0f, 1);  // 062da3ac
    //   m_CoastDistance = Behavior_GetCoastDistance(Object, m_MaxSpeed15c);
    //   m_SplineLength    = Spline->get_spline_length();         // 062da3d8
    // The middle pair is a genuine chain: retail FSTs the first result to a stack
    // slot at 062da3b1, reloads it as a raw dword at 062da3b5 and pushes THAT as
    // the second call's argument, so the two are not independent queries.
    void SetSpline(ICRSplineSegment* newSpline);

    // ---- Fields ----
    CMoveIdea m_Move;               // +0x14, ends +0x8c.
    CFaceIdea m_Face;               // +0x8c, ends +0x14c.
    ICRSplineSegment* m_Spline;    // +0x14c. Not ctor-initialized in retail;
                                  // SetContext() nulls it.
    unsigned char m_WideMode;        // +0x150. Ctor-zeroed byte.
    float m_BankBlendCap;             // +0x154. Ctor default 1.0f.
    int m_StopStyle;                   // +0x158. Ctor-zeroed. Integer (callers push
                                      // 0 / 2).
    float m_MaxSpeed15c;               // +0x15c. Not ctor-initialized. SetSpline():
                                      // get_speed(1.0f, Engine) (.text:062da3b9),
                                      // as MoveIdea::m_MaxSpeed5c.
    float m_CoastDistance;            // +0x160. NOT ctor-initialized. SetSpline():
                                     // Behavior_GetCoastDistance(Object, m_MaxSpeed15c),
                                     // the distance coasted from full speed.
    float m_SplineLength;              // +0x164. NOT ctor-initialized. SetSpline():
                                      // ICRSplineSegment::get_spline_length().
    float m_StepNumerator;              // +0x168. Ctor default 10.0f.
    float m_ExtrapolateBase;             // +0x16c. Ctor default 50.0f.
    float m_PersistedT;                   // +0x170. NOT ctor-initialized;
                                         // SetContext()/Commit() both zero it.
};
static_assert(offsetof(CSplineMoveIdea, m_Move) == 0x14, "CSplineMoveIdea::Move offset");
static_assert(offsetof(CSplineMoveIdea, m_Face) == 0x8c, "CSplineMoveIdea::Face offset");
static_assert(offsetof(CSplineMoveIdea, m_Spline) == 0x14c, "CSplineMoveIdea::Spline offset");
static_assert(offsetof(CSplineMoveIdea, m_WideMode) == 0x150, "CSplineMoveIdea::WideMode offset");
static_assert(offsetof(CSplineMoveIdea, m_BankBlendCap) == 0x154, "CSplineMoveIdea::BankBlendCap offset");
static_assert(offsetof(CSplineMoveIdea, m_StopStyle) == 0x158, "CSplineMoveIdea::StopStyle offset");
static_assert(offsetof(CSplineMoveIdea, m_MaxSpeed15c) == 0x15c, "CSplineMoveIdea::MaxSpeed15c offset");
static_assert(offsetof(CSplineMoveIdea, m_CoastDistance) == 0x160, "CSplineMoveIdea::CoastDistance offset");
static_assert(offsetof(CSplineMoveIdea, m_SplineLength) == 0x164, "CSplineMoveIdea::SplineLength offset");
static_assert(offsetof(CSplineMoveIdea, m_StepNumerator) == 0x168, "CSplineMoveIdea::StepNumerator offset");
static_assert(offsetof(CSplineMoveIdea, m_ExtrapolateBase) == 0x16c, "CSplineMoveIdea::ExtrapolateBase offset");
static_assert(offsetof(CSplineMoveIdea, m_PersistedT) == 0x170, "CSplineMoveIdea::PersistedT offset");
static_assert(sizeof(CSplineMoveIdea) == 0x174, "CSplineMoveIdea size (0x164+0x174==0x2d8 in CGotoBehavior, 0x168+0x174==0x2dc in FUN_062c2e60)");
