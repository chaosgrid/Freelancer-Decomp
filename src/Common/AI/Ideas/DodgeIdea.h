// DodgeIdea: the idea that jinks the ship in a weighted random direction at random intervals,
// with the DodgeStyle values Update switches on. Its DirectionPicker is declared in Idea.h.
// The vtable and layout notes are below the includes.
//
// Retail: Common.dll, class DodgeIdea.

#pragma once

#include "Idea.h"  // BaseIdea, DirectionPicker (m_Picker)

#include <cstddef>

// DodgeIdea::m_DodgeStyle (+0xb4), named after the EvadeDodgeStyleWeight* personality keys
// EvadeBehavior::PickDodgeStyle (FUN_062c8690) draws it from.
enum DodgeStyle
{
    DODGE_STYLE_WAGGLE = 0,
    DODGE_STYLE_WAGGLE_RANDOM = 1,
    DODGE_STYLE_SLIDE = 2,
    DODGE_STYLE_CORKSCREW = 3,
};

// ============================================================================
// DodgeIdea : public BaseIdea (+ DirectionPicker at +0x14) -- Common.dll RTTI
// name ".?AVDodgeIdea@@". Ctor FUN_062d77d0 (vptr 063a04c8 at .text:062d7819).
// ============================================================================
// BuzzBehavior embeds one at +0x178 (its Dodge). Size 0xe0: BuzzBehavior's ctor
// builds the next member (BreakAwayIdea) at +0x258, and this ctor's highest write
// is +0xdc (.text:062d78f5).
//
// Vtable .rdata:063a04c8:
//   0 LAB_062d7920  BaseIdea::SetContext
//   1 LAB_062d7950  Update (1163 instructions, common_dodgeidea.cpp)
//   3 LAB_062d9be0  `MOV AX,0x12; RET`
//   4 LAB_062d8830  Commit
//   2 / 5           BaseIdea's shared stubs
// ============================================================================
class CDodgeIdea : public CBaseIdea  // retail: DodgeIdea
{
public:
    CDodgeIdea();

    // Slot 1, LAB_062d7950.
    int Update(float deltaTime) override;

    short GetKind() const override { return 0x12; }

    // Slot 4, LAB_062d8830.
    void Commit() override;

    // FUN_062d88c0 (RET 4): copies the three dwords of *Value
    // into +0x58..+0x60, then `MOV byte [ECX+0x64],1`. Receivers: EvadeBehavior+0x30
    // (.text:062c85c9) and BuzzBehavior's DodgeIdea.
    void SetPreferredForward(Vector const& value);

    // ---- Confirmed own-data fields, ascending offset order. Every constant is
    // ---- the raw IEEE-754 dword the ctor stores, decoded from .text bytes. ----
    DirectionPicker m_Picker;         // +0x14, ends +0x34. The second base; see
                                      // DirectionPicker (Idea.h). m_AlongWatchedHeading gets 0.
    // Field names from +0x34 on follow the personality keys both owners copy in, raw dword
    // for raw dword: EvadeBehavior::Slot3 (.text:062c8308-062c83f7, [EvadeDodgeBlock]) and
    // BuzzBehavior::RecomputeApproach (.text:062c5fa7-062c605b, [BuzzHeadTowardBlock]) store
    // the same key of their block through the same setter address.
    float m_IntervalTime;                // +0x34. Ctor default 5.0f
                                       // (0x40a00000). evadeDodgeIntervalTime / buzzDodgeIntervalTime /
                                       // buzzSlideIntervalTime (.text:063275d0).
    float m_IntervalTimeVariancePercent; // +0x38. Ctor-zeroed. Update:
                                       // m_IntervalTimeLeft = m_IntervalTime - m_IntervalTime *
                                       // this * r (.text:062d79b0-062d79d7). The ...m_IntervalTime-
                                       // VariancePercent keys (.text:063275f0).
    float m_ConeAngle;                   // +0x3c. Ctor default 1.0471377f
                                       // (0x3f860a92) -- close to pi/3 but NOT equal to it (pi/3
                                       // is 0x3f860c48), so it is recorded as raw bits.
                                       // evadeDodgeConeAngle / buzzDodgeConeAngle (.text:062a66b0).
    float m_ConeAngleVariancePercent;    // +0x40. Ctor-zeroed. `FMUL [EBP+0x40]`
                                       // at 062d7c0f/7e3f. ...DodgeConeAngleVariancePercent.
    float m_WaggleAxisConeAngle;         // +0x44. Ctor-zeroed. `FMUL/FSUB
                                       // [EBP+0x44]` at 062d7e6d/7e72. ...DodgeWaggleAxisConeAngle.
    float m_RollAngle;                   // +0x48. Ctor-zeroed. Update pushes it as
                                       // FUN_062e2630's bank angle (062d7df9). ...DodgeRollAngle.
    float m_DodgeDistance;               // +0x4c. Ctor default 150.0f; Evade's
                                       // SetContext seeds 50.0f. evadeDodgeDistance
                                       // (.text:062a33d0); the limit in Update is Field50 * this.
    float m_DodgeDistanceScale;                      // +0x50. Ctor-zeroed; Commit()
                                                    // zeroes it again. Update FSTPs
                                                    // (062d79fa) and FLDs (062d829f) it.
    float m_DodgeDistanceVariance;                     // +0x54. Ctor default 0.2f
                                                      // (0x3e4ccccd).
    Vector m_PreferredForward;                           // +0x58, untouched by the ctor. Written
                                                        // only by SetPreferredForward (FUN_062d88c0).
    unsigned char m_HasPreferredForward;                  // +0x64. Ctor-zeroed byte.
    Matrix m_WorkingFrame;                                     // +0x68..+0x8b. Ctor-zeroed
                                                              // by `MOV ECX,9; REP STOSD`;
                                                              // Update's steering frame
                                                              // (every `LEA EDI,[EBP+0x68];
                                                              // MOV ECX,9; REP MOVSD`).
    float m_IntervalTimeLeft;            // +0x8c. Ctor-zeroed; Commit() zeroes
                                       // it again. Update counts it down by DeltaTime (062d7975)
                                       // and re-arms it from m_IntervalTime/-VariancePercent.
    float m_TurnThrottle;                // +0x90. Ctor default 1.0f. Scales the
                                       // angular throttle (062d8682-062d86d0).
                                       // evadeDodgeTurnThrottle / buzzDodgeTurnThrottle (FUN_062d8910).
    float m_Throttle;                    // +0x94. Untouched by the ctor. Update
                                       // feeds it to the throttle command (062d8216/062d82bf).
                                       // Writers (FUN_062d9490): EvadeBehavior::Slot3 passes the
                                       // owner's IObjInspect::get_throttle (062c82ed),
                                       // BuzzBehavior buzzHeadTowardEngineThrottle.
    unsigned char m_Field98;                                           // +0x98. Ctor 0, no other writer. Update 062d7a63
                                                                     // picks a point at +0x9c (else -column 2) by it;
                                                                     // result unused
    unsigned char m_Opaque99[0xb4 - 0x99];                               // +0x99, untouched.
    // +0xb4. Ctor default 1. Update's two switches dispatch on it.
    // EvadeBehavior::PickDodgeStyle (FUN_062c8690) picks it from the EvadeDodgeStyleWeight*
    // keys: 0 = Waggle, 1 = WaggleRandom, 2 = Slide, 3 = Corkscrew. BuzzBehavior writes 2 with
    // the BuzzSlide* keys, 0 for Waggle and 3 when buzzHeadTowardRollThrottle != 0.
    int m_DodgeStyle;
    Vector m_VectorB8;                                                      // +0xb8, ends +0xc4.
                                                                           // Ctor-zeroed.
    float m_FieldC4;                                                          // +0xc4. Ctor 30.0f (0x41f00000); no reader
    float m_SlideThrottle;               // +0xc8. Ctor default 1.0f. Scales the
                                       // slide nudge (062d86d0..). evadeDodgeSlideThrottle /
                                       // buzzSlideThrottle (FUN_062d8930).
    // +0xcc, ends +0xd8. Ctor default {0.1f, 0.0f, 1.0f}; Update transforms it by the own
    // orientation as one Vector. .x is evadeDodgeCorkscrewTurnThrottle (FUN_062d8940),
    // .z is evadeDodgeCorkscrewRollThrottle / buzzHeadTowardRollThrottle (FUN_062d8950).
    Vector m_VectorCc;
    unsigned char m_RollFlipDirection;  // +0xd8. Ctor-zeroed. Set: each style-3 reroll
                                       // negates m_VectorCc.z (062d8160). evadeDodgeCorkscrewRollFlipDirection /
                                       // buzzHeadTowardRollFlipDirection (FUN_062d8960).
    // +0xd9. Ctor-zeroed; no other access
    unsigned char m_FlagD9;
    // +0xda. Ctor 0. Set while Timers[4] (AfterburnerDamage) forces the afterburner on; switches it off after
    unsigned char m_DamageAfterburner;
    float m_ChaseSpeedScale;                                                            // +0xdc. Ctor
                                                                                       // default 1.0f.
};
static_assert(offsetof(CDodgeIdea, m_Picker) == 0x14, "CDodgeIdea::Picker offset");
static_assert(offsetof(CDodgeIdea, m_IntervalTime) == 0x34, "CDodgeIdea::IntervalTime offset");
static_assert(offsetof(CDodgeIdea, m_ConeAngle) == 0x3c, "CDodgeIdea::ConeAngle offset");
static_assert(offsetof(CDodgeIdea, m_DodgeDistance) == 0x4c, "CDodgeIdea::DodgeDistance offset");
static_assert(offsetof(CDodgeIdea, m_DodgeDistanceVariance) == 0x54, "CDodgeIdea::DodgeDistanceVariance offset");
static_assert(offsetof(CDodgeIdea, m_HasPreferredForward) == 0x64, "CDodgeIdea::bHasPreferredForward offset");
static_assert(offsetof(CDodgeIdea, m_WorkingFrame) == 0x68, "CDodgeIdea::WorkingFrame offset");
static_assert(offsetof(CDodgeIdea, m_DodgeDistanceScale) == 0x50, "CDodgeIdea::DodgeDistanceScale offset");
static_assert(offsetof(CDodgeIdea, m_IntervalTimeLeft) == 0x8c, "CDodgeIdea::IntervalTimeLeft offset");
static_assert(offsetof(CDodgeIdea, m_TurnThrottle) == 0x90, "CDodgeIdea::TurnThrottle offset");
static_assert(offsetof(CDodgeIdea, m_Throttle) == 0x94, "CDodgeIdea::Throttle offset");
static_assert(offsetof(CDodgeIdea, m_Field98) == 0x98, "CDodgeIdea::Field98 offset");
static_assert(offsetof(CDodgeIdea, m_DodgeStyle) == 0xb4, "CDodgeIdea::DodgeStyle offset");
static_assert(offsetof(CDodgeIdea, m_VectorB8) == 0xb8, "CDodgeIdea::VectorB8 offset");
static_assert(offsetof(CDodgeIdea, m_FieldC4) == 0xc4, "CDodgeIdea::FieldC4 offset");
static_assert(offsetof(CDodgeIdea, m_VectorCc) == 0xcc, "CDodgeIdea::VectorCc offset");
static_assert(offsetof(CDodgeIdea, m_SlideThrottle) == 0xc8, "CDodgeIdea::SlideThrottle offset");
static_assert(offsetof(CDodgeIdea, m_RollFlipDirection) == 0xd8, "CDodgeIdea::bRollFlipDirection offset");
static_assert(offsetof(CDodgeIdea, m_ChaseSpeedScale) == 0xdc, "CDodgeIdea::ChaseSpeedScale offset");
static_assert(sizeof(CDodgeIdea) == 0xe0, "CDodgeIdea size (CBuzzBehavior's 0x178..0x258 ctor gap meets the ctor's own +0xdc write)");
