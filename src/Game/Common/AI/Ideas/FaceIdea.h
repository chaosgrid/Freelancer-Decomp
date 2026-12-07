// FaceIdea: the idea that turns the ship to face an object, a point, a direction, a basis or an
// axis, with the FaceTargetKind tag its setters stamp. The setter and layout notes are below the
// includes.
//
// Retail: Common.dll, class FaceIdea.

#pragma once

#include "Idea.h"  // BaseIdea

#include <cstddef>
#include <cstring>  // std::memcpy (CopyBasisFrom)

// FaceIdea::m_TargetKind (+0xa0), the aim-mode tag the target setters stamp and Update switches on.
enum FaceTargetKind
{
    FACE_TARGET_NONE = 0,
    FACE_TARGET_OBJECT = 1,      // SetWatchObject
    FACE_TARGET_POINT = 2,       // SetPosition
    FACE_TARGET_DIRECTION = 3,   // SetDirection
    FACE_TARGET_BASIS = 4,       // SetBasis
    FACE_TARGET_AXIS = 5,        // SetAxis
};

// ============================================================================
// FaceIdea : public BaseIdea -- ".?AVFaceIdea@@", ctor FUN_062d6750, 0xc0 bytes.
// ============================================================================
// Ctor: zeroes Watcher, m_Direction, m_Basis (REP STOSD, 9 dwords), m_Field64,
// m_TargetKind; +0x8c = 0.098175f, +0x90 = FUN_062e5ba0(Object, 1.0f) (0.0f, Object
// still null), +0x94 = 1.0f, +0x98 = 0.61f, +0x9c = pi/16, +0xa8 = pi,
// +0xbc = 0.976563f. Other bytes are left uninitialized.
//
// Slot 0 LAB_062d6820, slot 1 LAB_062d68b0 (FaceIdea.cpp), slot 3
// LAB_062d74d0 (0x10), slot 4 LAB_062d74e0: Handle->Thrust.SetAxisThrottle(zero).
//
// Setters: GotoBehavior+0xa4 and BuzzBehavior+0xa4 are FaceIdeas (FUN_062d6750 on
// them), and GotoBehavior::Update calls FUN_062d75e0/7560/7510/7610/9490 on +0xa4.
// Each tag setter writes +0xa0 (m_TargetKind, the analogue of MoveIdea::m_TargetKind):
//   FUN_062d7510  tag 1 / 0   watch an object      (Watcher at +0x14)
//   FUN_062d7560  tag 2       face a fixed point   (Vector at +0x1c)
//   FUN_062d7590  tag 3       face a direction     (Vector at +0x28)
//   FUN_062d75c0  tag 4       face along a basis   (9 dwords at +0x34)
//   FUN_062d75e0  tag 5       face an axis         (Vector at +0x58)
//   FUN_062d7640  (no tag)    optional up-vector   (flag retail +0xad, Vector +0xb0)
//   FUN_062d7610  (no tag)    throttle scale       (+0x90 raw, +0x94 derived)
// .text:062d93c0 (+0x8c store) and .text:062d9490 (+0x94 store) are one-instruction
// setters DodgeIdea / BreakAwayIdea may share by ICF (their ctors write those
// offsets); the call sites at .text:062c84dd/062c84ee/062c84ff are probably
// BreakAwayIdea's. Each caller has to prove its own receiver.
// ============================================================================
class CFaceIdea : public CBaseIdea  // retail: FaceIdea
{
public:
    CFaceIdea();

    // Slot 0, LAB_062d6820: BaseIdea's binding, then m_AngularDistanceTravelled from the
    // object's angular speed / distance (FUN_062e5b20 / FUN_062e5950), a discarded
    // FUN_062e5b50 query, m_AngleWeight9c = pi/16 and m_UpValid = 0.
    bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext) override;

    // Slot 1, LAB_062d68b0 (FaceIdea.cpp; helpers shared with
    // DodgeIdea::Update in AISteer.cpp).
    int Update(float deltaTime) override;

    short GetKind() const override { return 0x10; }

    // Slot 4, LAB_062d74e0.
    void Commit() override;

    // ---- Non-virtual setters (RET 4; see the table above). ----

    // FUN_062d7510. m_TargetKind = 1 and Watcher.set(Object + 8) when Object is
    // non-null, else m_TargetKind = 0 and Watcher.set(nullptr). No slot-array mirror.
    void SetWatchObject(IObjRW const* object);

    // FUN_062d7560. m_TargetKind = 2, m_Position = Point.
    void SetPosition(Vector const& point);

    // FUN_062d7590. m_TargetKind = 3, m_Direction = Dir; not renormalized (unlike
    // MoveIdea::SetDirection).
    void SetDirection(Vector const& dir);

    // FUN_062d75c0. m_TargetKind = 4, then `MOV ECX,0x9; REP MOVSD` from Basis into
    // m_Basis.
    void SetBasis(Matrix const& basis);

    // FUN_062d75e0. m_TargetKind = 5, m_Axis = Axis.
    void SetAxis(Vector const& axis);

    // FUN_062d7610. m_AngularSpeedCap = Value (raw) and m_TurnThrottle =
    // Object->get_projected_axis_throttle_XY(Value) (FUN_062e5ba0) -- the reverse of
    // the ctor, which puts the derived value in +0x90 and 1.0f in +0x94 (retail).
    void SetThrottleScale(float value);

    // FUN_062d7640. If every component of Up equals 0.0f (`TEST AH,0x44; JP`),
    // m_UpValid = 0 and nothing else is written; otherwise m_UpValid = 1, m_UpVector = Up.
    void SetUpVector(Vector const& up);

    // .text:062d93c0: m_FacingTolerance = Value. Possible ICF fold (see above).
    void SetAngleWeight8c(float value);

    // .text:062d9490: m_TurnThrottle = Value. Receiver proved FaceIdea at
    // .text:062fe34f; same fold caveat.
    void SetScale94(float value);

    float GetRemainingAngle() const { return m_RemainingAngle; }

    // Stores the direction (the point) first, then the target tag.
    void AimAlongDirection(Vector const& dir)
    {
        m_Direction = dir;
        m_TargetKind = FACE_TARGET_DIRECTION;
    }
    void AimAtPoint(Vector const& point)
    {
        m_Position = point;
        m_TargetKind = FACE_TARGET_POINT;
    }

    // The basis tag, then the nine dwords of the basis copied from `block`.
    void CopyBasisFrom(void const* block)
    {
        m_TargetKind = FACE_TARGET_BASIS;
        std::memcpy(&m_Basis, block, sizeof(m_Basis));
    }

    void ClearWatcher() { m_Watcher.Set(nullptr); }

private:
    struct LayoutCheck;

    // ---- Fields. ----
    BaseWatcher m_Watcher;             // +0x14, ends +0x1c.
    Vector m_Position;                 // +0x1c, ends +0x28. SetPosition(), tag 2.
    Vector m_Direction;                  // +0x28, ends +0x34. Ctor-zeroed (three
                                          // dwords). SetDirection(), tag 3.
    Matrix m_Basis;                    // +0x34..+0x57. Ctor-zeroed; SetBasis(), tag 4.
    Vector m_Axis;                          // +0x58, ends +0x64. SetAxis(), tag 5.
    // +0x64. Ctor-zeroed byte. Update() reads it twice: case 1 aims along the
    // watched node's up only when it is set (062d6959), case 2 takes the floats at
    // +0x6c/+0x78/+0x84 as the up hint when it is set (062d6c53). No writer other
    // than the ctor was found, so the meaning stays open.
    unsigned char m_UseUpHint; // +0x64. Ctor 0, never set in retail. Update: aim with an explicit up (case 1 target's
                              // up, case 2 +0x6c/78/84)
    // Update reads its column 1 as the up hint while m_UseUpHint is set. Only the constructor
    // writes it.
    Matrix m_UpBasis;
    // +0x8c. Ctor default 0.098175f (0x3dc90fdb);
    // SetAngleWeight8c(). Update() returns 1 (facing reached) when m_RemainingAngle is
    // below it, 0 otherwise (062d7483-062d7499).
    float m_FacingTolerance;
    float m_AngularSpeedCap;                                 // +0x90. The turn-rate cap the
                                                            // behavior hands to
                                                            // SetThrottleScale(), which turns
                                                            // it into m_TurnThrottle. The ctor
                                                            // stores FUN_062e5ba0(Object, 1.0f)
                                                            // (0.0f, Object is null). Nothing
                                                            // reads it.
    // +0x94. Ctor default 1.0f; SetScale94(), and
    // SetThrottleScale() stores get_projected_axis_throttle_XY into it. Update() caps
    // the length of the axis-throttle vector it hands to ThrustManager::
    // SetAxisThrottle at this value (062d7385-062d7406).
    float m_TurnThrottle;
    float m_AngularDistanceTravelled;                                       // +0x98. Ctor default 0.61f
                                                                // (0x3f1c28f6).
    float m_AngleWeight9c;                                         // +0x9c. Ctor default
                                                                  // 0.19634955f == pi/16 (0x3e490fdb).
    // +0xa0. Ctor-zeroed. The aim-mode tag every setter above stamps and Update() switches
    // on (062d68db) -- FaceIdea's analogue of MoveIdea::m_TargetKind.
    FaceTargetKind m_TargetKind;
    unsigned char m_OpaqueA4[0xa8 - 0xa4];                             // +0xa4, unconfirmed.
    // +0xa8. Ctor default PI (0x40490fdb). Update() passes
    // its address as TurnHelper::get_angular_throttle's OutAngle (062d7083), i.e. the
    // rotation angle still between the current orientation and the target frame.
    float m_RemainingAngle;
    // Retail has a byte at +0xac that nothing reads or writes; the port leaves it out, so
    // m_UpValid sits one lower than in retail.
    unsigned char m_UpValid;                                               // +0xac (retail
                                                                           // +0xad).
                                                                           // SetUpVector()
                                                                           // writes 1 when Up is
                                                                           // any non-zero vector,
                                                                           // 0 otherwise. NOT
                                                                           // ctor-initialized in
                                                                           // retail.
    Vector m_UpVector;                                                              // +0xb0, ends +0xbc.
                                                                               // SetUpVector(), only
                                                                               // written when
                                                                               // m_UpValid is set.
    float m_ThresholdBc;                                                     // +0xbc. Ctor
                                                                            // default 0.976563f
                                                                            // (0x3f7ae148).
};
struct CFaceIdea::LayoutCheck
{
    static_assert(offsetof(CFaceIdea, m_Watcher) == 0x14, "CFaceIdea::Watcher offset");
    static_assert(offsetof(CFaceIdea, m_Position) == 0x1c, "CFaceIdea::Position1c offset");
    static_assert(offsetof(CFaceIdea, m_Direction) == 0x28, "CFaceIdea::Direction28 offset");
    static_assert(offsetof(CFaceIdea, m_Basis) == 0x34, "CFaceIdea::ZeroBlock34 offset");
    static_assert(offsetof(CFaceIdea, m_Axis) == 0x58, "CFaceIdea::Vector58 offset");
    static_assert(offsetof(CFaceIdea, m_UseUpHint) == 0x64, "CFaceIdea::bUseUpHint offset");
    static_assert(offsetof(CFaceIdea, m_FacingTolerance) == 0x8c, "CFaceIdea::FacingTolerance offset");
    static_assert(offsetof(CFaceIdea, m_AngularSpeedCap) == 0x90, "CFaceIdea::AngularSpeedCap offset");
    static_assert(offsetof(CFaceIdea, m_TurnThrottle) == 0x94, "CFaceIdea::TurnThrottle offset");
    static_assert(offsetof(CFaceIdea, m_AngularDistanceTravelled) == 0x98, "CFaceIdea::AngleWeight98 offset");
    static_assert(offsetof(CFaceIdea, m_AngleWeight9c) == 0x9c, "CFaceIdea::AngleWeight9c offset");
    static_assert(offsetof(CFaceIdea, m_TargetKind) == 0xa0, "CFaceIdea::TargetKind offset");
    static_assert(offsetof(CFaceIdea, m_RemainingAngle) == 0xa8, "CFaceIdea::RemainingAngle offset");
    static_assert(offsetof(CFaceIdea, m_UpValid) == 0xac, "CFaceIdea::bUpValid offset (retail 0xad)");
    static_assert(offsetof(CFaceIdea, m_UpVector) == 0xb0, "CFaceIdea::UpB0 offset");
    static_assert(offsetof(CFaceIdea, m_ThresholdBc) == 0xbc, "CFaceIdea::ThresholdBc offset");
};
static_assert(sizeof(CFaceIdea) == 0xc0, "CFaceIdea size 0xc0");
