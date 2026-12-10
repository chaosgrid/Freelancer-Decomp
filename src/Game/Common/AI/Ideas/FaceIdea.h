// CFaceIdea: the idea that turns the ship to face an object, a point, a direction, a basis or an
// axis, with the FaceTargetKind values its target setters store.
//
// Retail: Common.dll, class FaceIdea.

#pragma once

#include "Idea.h"

#include <cstddef>
#include <cstring>

// What CFaceIdea faces. The target setters store it in m_TargetKind and Update switches on it.
enum FaceTargetKind
{
    FACE_TARGET_NONE = 0,
    FACE_TARGET_OBJECT = 1,      // SetWatchObject
    FACE_TARGET_POINT = 2,       // SetPosition
    FACE_TARGET_DIRECTION = 3,   // SetDirection
    FACE_TARGET_BASIS = 4,       // SetBasis
    FACE_TARGET_AXIS = 5,        // SetAxis
};

// Turns the ship toward its target. CGotoBehavior, CBuzzBehavior and CSplineMoveIdea embed one.
class CFaceIdea : public CBaseIdea  // retail: FaceIdea
{
public:
    CFaceIdea();

    // Binds the idea as CBaseIdea does, then sets m_AngularDistanceTravelled from the ship's
    // turn rate, m_AngleWeight9c to pi/16, and clears m_UpValid.
    bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext) override;

    // Turns toward the target for one tick. Returns IDEA_RESULT_DONE once m_RemainingAngle is
    // below m_FacingTolerance, IDEA_RESULT_FAILED when the watched object is gone,
    // IDEA_RESULT_NO_TARGET without an object or a target, else IDEA_RESULT_RUNNING.
    int Update(float deltaTime) override;

    short GetKind() const override { return 0x10; }

    // Zeroes the axis throttle.
    void Commit() override;

    // Each target setter stores its target and the matching FaceTargetKind.

    // Watches the object (FACE_TARGET_OBJECT), or nothing (FACE_TARGET_NONE) for null. Unlike
    // CMoveIdea's setter it does not tell the PathfindManager.
    void SetWatchObject(IObjRW const* object);

    void SetPosition(Vector const& point);

    // Stores the direction as given; CMoveIdea::SetDirection normalises it.
    void SetDirection(Vector const& dir);

    void SetBasis(Matrix const& basis);

    void SetAxis(Vector const& axis);

    // m_TurnThrottle becomes the ship's projected axis throttle for value.
    void SetThrottleScale(float value);

    // An extra steering vector, in the ship's frame, that the next Update adds once. A zero
    // vector only clears m_UpValid.
    void SetUpVector(Vector const& up);

    void SetFacingTolerance(float value);

    void SetTurnThrottle(float value);

    float GetRemainingAngle() const { return m_RemainingAngle; }

    // As SetDirection and SetPosition, but the target is stored before its kind.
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

    // SetBasis from an untyped block of nine floats.
    void CopyBasisFrom(void const* block)
    {
        m_TargetKind = FACE_TARGET_BASIS;
        std::memcpy(&m_Basis, block, sizeof(m_Basis));
    }

    void ClearWatcher() { m_Watcher.Set(nullptr); }

private:
    struct LayoutCheck;

    BaseWatcher m_Watcher;             // FACE_TARGET_OBJECT
    Vector m_Position;                 // FACE_TARGET_POINT
    Vector m_Direction;                // FACE_TARGET_DIRECTION
    Matrix m_Basis;                    // FACE_TARGET_BASIS: the frame is used as it is
    Vector m_Axis;                     // FACE_TARGET_AXIS
    // Set: Update aims with an explicit up direction (an object target's own up axis, column 1
    // of m_UpBasis for a point target). Only the constructor writes it, so it stays clear.
    unsigned char m_UseUpHint;
    // Update reads its column 1 as the up hint while m_UseUpHint is set. Only the constructor
    // writes it.
    Matrix m_UpBasis;
    // Update reports the facing reached once m_RemainingAngle is below this angle; pi/32 at
    // first.
    float m_FacingTolerance;
    // The original has a float here that the constructor zeroes and SetThrottleScale() sets to its argument; nothing reads it.
    // The longest axis-throttle vector Update hands to ThrustManager::SetAxisThrottle; 1 at
    // first. SetTurnThrottle sets it, SetThrottleScale from the ship's projected axis throttle.
    float m_TurnThrottle;
    // The reference angle Update passes to LimitAxisThrottleForTurn when no moving target leads
    // the aim; 0.61 at first, then set by SetContext from the ship's turn rate.
    float m_AngularDistanceTravelled;
    float m_AngleWeight9c;             // pi/16; nothing reads it
    FaceTargetKind m_TargetKind;
    // The original has four bytes here that no code touches.
    // The angle still between the ship's orientation and the target frame, written by Update
    // through TurnHelper::GetAngularThrottle; pi at first.
    float m_RemainingAngle;
    // The original has a byte here that nothing reads or writes.
    // Set by SetUpVector for a non-zero vector; Update adds m_UpVector once and clears it. The
    // original's constructor leaves it uninitialised.
    unsigned char m_UpValid;
    Vector m_UpVector;                 // written by SetUpVector
    float m_ThresholdBc;               // 0.98 at first; nothing reads it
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
};
