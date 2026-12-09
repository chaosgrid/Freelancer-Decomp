// CFaceIdea: turns the ship to face an object, a point, a direction, a basis or an axis, by
// driving the steering from the bearing error.
//
// The target setters choose what to face; Update builds the target frame and steers toward it.
//
// Retail: Common.dll, class FaceIdea.

#include "FaceIdea.h"
#include "Port/BitCast.h"
#include "Common/AISteer.h"
#include "AI/AISteerInternal.h"
#include "AI/Behavior.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PathfindManager.h"
#include "Common/SystemManager.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstring>

using namespace CmnAiSteer;

// ----------------------------------------------------------------------------
// CFaceIdea
// ----------------------------------------------------------------------------

// Retail: 0x062d6750
CFaceIdea::CFaceIdea()
    : CBaseIdea()
    , m_Watcher()
    , m_Position{}
    , m_Direction{}
    , m_Basis{}
    , m_Axis{}
    , m_UseUpHint(0)
    , m_UpBasis{}
    , m_FacingTolerance(BitCast<float>(0x3dc90fdbu))
    // The original stores Behavior_GetProjectedAxisThrottleXY(m_Object, 1.0f) in an unread
    // member here; m_Object is still null, so that call only returns 0.0f.
    , m_TurnThrottle(1.0f)
    , m_AngularDistanceTravelled(BitCast<float>(0x3f1c28f6u))
    , m_AngleWeight9c(BitCast<float>(0x3e490fdbu))
    , m_TargetKind(FACE_TARGET_NONE)
    , m_RemainingAngle(3.14159274f)
    , m_UpValid(0)     // the original's constructor leaves it uninitialised
    , m_UpVector{}
    , m_ThresholdBc(BitCast<float>(0x3f7ae148u))
{
}

// Binds as CBaseIdea::SetContext does, then derives m_AngularDistanceTravelled from the ship's
// turn rate.
// Retail: 0x062d6820
bool CFaceIdea::SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext)
{
    if (!CBaseIdea::SetContext(inObject, inHandle, inContext))
        return false;

    IObjInspect const* const obj = m_Object;

    float const rate = Behavior_GetAngularSpeedXY(obj, 1.0f, 0.0f);

    m_AngularDistanceTravelled = Behavior_GetAngularDistanceTravelled(obj, 0.0f, 0.0f, rate, 1000.0f);

    // The original makes this query and drops the result.
    (void)Behavior_GetAngularSpeedZ(obj, 1.0f);

    m_AngleWeight9c = BitCast<float>(0x3e490fdbu);   // pi/16
    m_UpValid = 0;
    return true;
}

// Zeroes the axis throttle. m_Handle is not tested.
// Retail: 0x062d74e0
void CFaceIdea::Commit()
{
    Vector zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->Thrust.SetAxisThrottle(zeroVector);
}

// Retail: 0x062d7510
void CFaceIdea::SetWatchObject(IObjRW const* object2)
{
    if (object2 == nullptr)
    {
        m_TargetKind = FACE_TARGET_NONE;
        m_Watcher.Set(nullptr);
        return;
    }

    m_TargetKind = FACE_TARGET_OBJECT;
    m_Watcher.Set(object2);
}

// Retail: 0x062d7560
void CFaceIdea::SetPosition(Vector const& point)
{
    m_TargetKind = FACE_TARGET_POINT;
    m_Position = point;
}

// The direction is stored as given; CMoveIdea::SetDirection normalises it.
// Retail: 0x062d7590
void CFaceIdea::SetDirection(Vector const& dir)
{
    m_TargetKind = FACE_TARGET_DIRECTION;
    m_Direction = dir;
}

// Retail: 0x062d75c0
void CFaceIdea::SetBasis(Matrix const& basis)
{
    m_TargetKind = FACE_TARGET_BASIS;
    m_Basis = basis;
}

// Retail: 0x062d75e0
void CFaceIdea::SetAxis(Vector const& axis)
{
    m_TargetKind = FACE_TARGET_AXIS;
    m_Axis = axis;
}

// The original also stores the raw argument in an unread member.
// Retail: 0x062d7610
void CFaceIdea::SetThrottleScale(float value)
{
    m_TurnThrottle = Behavior_GetProjectedAxisThrottleXY(m_Object, value);
}

// A zero vector only clears m_UpValid.
// Retail: 0x062d7640
void CFaceIdea::SetUpVector(Vector const& up)
{
    if (up.x == 0.0f && up.y == 0.0f && up.z == 0.0f)
    {
        m_UpValid = 0;   // nothing else is written
        return;
    }

    m_UpValid = 1;
    m_UpVector = up;
}

// The original shares this body with CBreakAwayIdea::SetAfterburnerDelay.
// Retail: 0x062d93c0
void CFaceIdea::SetFacingTolerance(float value)
{
    m_FacingTolerance = value;
}

// The original shares this body with CDodgeIdea::SetThrottle and
// CBreakAwayIdea::SetTurnThrottle.
// Retail: 0x062d9490
void CFaceIdea::SetTurnThrottle(float value)
{
    m_TurnThrottle = value;
}

// Builds the target frame for m_TargetKind, rebuilds it toward the avoidance point when the
// PathfindManager has one, turns it into an axis throttle, limits that for the turn and caps
// its length at m_TurnThrottle. FACE_TARGET_AXIS steers along m_Axis and returns at once.
// m_UseUpHint is never set, so the up-hint paths do not run.
// Retail: 0x062d68b0
int CFaceIdea::Update(float /*deltaTime*/)
{
    if (m_Object == nullptr)
        return IDEA_RESULT_NO_TARGET;

    SystemManager* const sys = m_Handle;
    IBehaviorManager* const manager = m_Context;
    PathfindManager* const pathfind = manager->GetPathfind();

    // Each step refreshes and reads the cached position itself.
    // Only a kind above FACE_TARGET_AXIS would reach the shared tail with this frame unset;
    // no setter stores one.
    Matrix workingFrame;
    Vector steerVector{ 0.0f, 0.0f, 0.0f };

    // The fallback frame toward the watched object: with the steering gate open it is built
    // around the ship's up direction, else without an up hint.
    auto noTargetFallback = [&]()
    {
        bool const gate = sys->Thrust.CheckSteeringGate();
        sys->SelfTarget.RefreshPos();

        Vector targetPos{};
        GetIfacePositionOrZero(&targetPos, WatchedObject(m_Watcher));
        Vector const relDir = Sub(targetPos, CachedIfacePosition(sys));

        Matrix const* const reference = IfaceOrientation(sys);
        if (gate)
        {
            Vector const up = manager->GetShipUpDirection();
            SteeringFrameFromRelativeDir(workingFrame, *reference, relDir, up);
        }
        else
        {
            BuildOrientationBasis(workingFrame, *reference, relDir, nullptr);
        }
    };

    switch (m_TargetKind)
    {
    case FACE_TARGET_NONE:
        return IDEA_RESULT_NO_TARGET;

    case FACE_TARGET_OBJECT:
    {
        CWatchable* const watched = const_cast<CWatchable*>(m_Watcher.Target());
        if (watched == nullptr)
            return IDEA_RESULT_FAILED;
        IObjRW* const adjusted = ObjRwFromWatchable(watched);
        if (adjusted == nullptr)
            return IDEA_RESULT_FAILED;

        Vector const angularVelocity = adjusted->GetAngularVelocity();

        // Aiming with the target's own up axis needs m_UseUpHint and a target that hardly
        // rotates: squared angular speed below 0.01, summed y, z, x in double. Otherwise, and
        // for NaN, the fallback runs.
        double const angularSq = ((double)angularVelocity.y * angularVelocity.y +
                                  (double)angularVelocity.z * angularVelocity.z) +
                                 (double)angularVelocity.x * angularVelocity.x;
        if (m_UseUpHint == 0 || !(angularSq < 0.01))
        {
            noTargetFallback();
            break;
        }

        // Aim at the target with its own up axis, column 1 of its transform.
        Transform const* const nodeTransform = Behavior_GetTransform(adjusted);
        Vector nodeUp;
        nodeUp.x = nodeTransform->rotation.e[0][1];
        nodeUp.y = nodeTransform->rotation.e[1][1];
        nodeUp.z = nodeTransform->rotation.e[2][1];

        sys->SelfTarget.RefreshPos();

        Vector targetPos;
        GetIfacePositionOrZero(&targetPos, adjusted);
        Vector const relDir = Sub(targetPos, CachedIfacePosition(sys));

        BuildOrientationBasis(workingFrame, *IfaceOrientation(sys), relDir, &nodeUp);
        break;
    }

    case FACE_TARGET_POINT:
    {
        // All three paths aim at m_Position; m_UseUpHint and the steering gate pick the frame
        // builder and its up hint.
        bool const useRawUpHint = m_UseUpHint != 0;
        bool gate = false;
        if (!useRawUpHint)
        {
            gate = sys->Thrust.CheckSteeringGate();
        }

        sys->SelfTarget.RefreshPos();
        Vector const relDir = Sub(m_Position, CachedIfacePosition(sys));

        Matrix const* const reference = IfaceOrientation(sys);
        if (useRawUpHint)
        {
            Vector const upHint{ m_UpBasis.e[0][1], m_UpBasis.e[1][1], m_UpBasis.e[2][1] };
            BuildOrientationBasis(workingFrame, *reference, relDir, &upHint);
        }
        else if (gate)
        {
            Vector const up = manager->GetShipUpDirection();
            SteeringFrameFromRelativeDir(workingFrame, *reference, relDir, up);
        }
        else
        {
            BuildOrientationBasis(workingFrame, *reference, relDir, nullptr);
        }
        break;
    }

    case FACE_TARGET_DIRECTION:
    {
        // m_Direction is used as it is, without the cached position the object and point
        // targets subtract; the gate picks the builder as in the fallback.
        bool const gate = sys->Thrust.CheckSteeringGate();
        Matrix const* const reference = IfaceOrientation(sys);
        if (gate)
        {
            Vector const up = manager->GetShipUpDirection();
            SteeringFrameFromRelativeDir(workingFrame, *reference, m_Direction, up);
        }
        else
        {
            BuildOrientationBasis(workingFrame, *reference, m_Direction, nullptr);
        }
        break;
    }

    case FACE_TARGET_BASIS:
        // The basis is the target frame as it is.
        workingFrame = m_Basis;
        break;

    default:
        // A kind above FACE_TARGET_AXIS goes straight to the shared tail.
        break;

    case FACE_TARGET_AXIS:
    {
        // Steers along m_Axis and returns without the shared tail. A ship other than the
        // player's, or the player's with camera-level status and the steering gate open,
        // steers in the banked frame (mode 0; the tail uses 1). Otherwise m_Axis is turned from
        // the ship's frame into world space.
        workingFrame = *IfaceOrientation(sys);

        bool banked = !sys->SelfTarget.Iface->IsPlayer();
        if (!banked)
            banked = manager->GetCameraLevelStatus() && sys->Thrust.CheckSteeringGate();
        if (banked)
        {
            steerVector = m_Axis;
            Vector const up = manager->GetShipUpDirection();
            ComputeBankedSteeringFrame(&sys->SelfTarget,up, workingFrame,
                                       steerVector, 0);
        }
        else
        {
            steerVector = TransformVectorByMatrix(*IfaceOrientation(sys), m_Axis);
        }

        sys->Thrust.SetAxisThrottle(steerVector);
        return IDEA_RESULT_RUNNING;
    }
    }

    // ---- Shared tail for the object, point, direction and basis targets.
    // When the avoidance record has its AVOID_RECORD_POINT bit (a bit test; CDodgeIdea compares
    // the whole kind), the frame is rebuilt toward the avoidance target point.
    Matrix& throttleFrame = workingFrame;
    if (((unsigned char)pathfind->GetAvoidRecordKind() & AVOID_RECORD_POINT) != 0)
    {
        bool const gate = sys->Thrust.CheckSteeringGate();
        sys->SelfTarget.RefreshPos();

        Vector const recomputeDir = Sub(pathfind->GetAvoidTargetPoint(), CachedIfacePosition(sys));

        Matrix const* const recomputeReference = IfaceOrientation(sys);
        if (gate)
        {
            Vector const up = manager->GetShipUpDirection();
            SteeringFrameFromRelativeDir(throttleFrame, *recomputeReference, recomputeDir, up);
        }
        else
        {
            BuildOrientationBasis(throttleFrame, *recomputeReference, recomputeDir, nullptr);
        }
    }

    // The player's ship re-levels its up direction.
    if (sys->SelfTarget.Iface->IsPlayer())
        manager->RelevelShipUpDirection(true);

    // The axis throttle toward the frame; m_RemainingAngle receives the angle still to turn.
    steerVector = TurnHelper::GetAngularThrottle(*IfaceOrientation(sys), throttleFrame, &m_RemainingAngle);

    // Banked steering (mode 1): always for other ships, for the player's ship only with
    // camera-level status and the steering gate open. IsPlayer() is asked twice, as in the
    // original.
    bool refreshBankedFrame = sys->SelfTarget.Iface->IsPlayer() && manager->GetCameraLevelStatus() &&
                               sys->Thrust.CheckSteeringGate();
    if (!refreshBankedFrame)
        refreshBankedFrame = !sys->SelfTarget.Iface->IsPlayer();
    if (refreshBankedFrame)
    {
        Vector const up = manager->GetShipUpDirection();
        ComputeBankedSteeringFrame(&sys->SelfTarget,up,
                                   throttleFrame, steerVector, 1);
    }

    // LimitAxisThrottleForTurn: with a watched target faster than 1 (compared in double), the
    // lead angle and 0.35; otherwise 0 and m_AngularDistanceTravelled.
    IObjInspect const* const boundObject = m_Object;
    IObjRW* const leadNode = WatchedObject(m_Watcher);

    Vector limitedSteer{ 0.0f, 0.0f, 0.0f };
    if (leadNode != nullptr && GetIfaceVectorMagnitude(leadNode) > 1.0)
    {
        // The second delta leads the target by one second of its velocity; the
        // angle between the two deltas is how far the aim point has to swing.
        sys->SelfTarget.RefreshPos();
        Vector nodePos{};
        GetIfacePositionOrZero(&nodePos, leadNode);
        Vector const directDelta = Sub(nodePos, CachedIfacePosition(sys));

        sys->SelfTarget.RefreshPos();
        Vector nodePosAgain{};
        GetIfacePositionOrZero(&nodePosAgain, leadNode);
        Vector const nodeVelocity = leadNode->GetVelocity();
        // x and y round (pos + vel) to float before subtracting the cached centre;
        // z subtracts from the unrounded sum.
        Vector const center = CachedIfacePosition(sys);
        float const leadX = nodePosAgain.x + nodeVelocity.x;
        float const leadY = nodePosAgain.y + nodeVelocity.y;
        Vector leadDelta;
        leadDelta.x = leadX - center.x;
        leadDelta.y = leadY - center.y;
        leadDelta.z = (float)(((double)nodePosAgain.z + nodeVelocity.z) - center.z);

        Vector directDir{};
        Vector leadDir{};
        VecNormalize3(&directDelta, &directDir);
        VecNormalize3(&leadDelta, &leadDir);
        float const leadAngle = std::acos(ClampedDot3(directDir, leadDir));

        // The original makes this query and drops the result.
        (void)Behavior_GetProjectedAxisThrottleXY(boundObject, leadAngle);

        LimitAxisThrottleForTurn(limitedSteer, boundObject, steerVector, &throttleFrame,
                                 leadAngle, 0.35f, true);
    }
    else
    {
        LimitAxisThrottleForTurn(limitedSteer, boundObject, steerVector, &throttleFrame,
                                 0.0f, m_AngularDistanceTravelled, true);
    }
    steerVector = limitedSteer;

    // Cap the vector's length at m_TurnThrottle, comparing squared lengths in double. x keeps
    // x * inv in double before the cap; y and z round it to float first.
    double const steerSq = ((double)steerVector.z * steerVector.z +
                            (double)steerVector.y * steerVector.y) +
                           (double)steerVector.x * steerVector.x;
    double const magnitudeCap = m_TurnThrottle;
    if (steerSq > magnitudeCap * magnitudeCap)
    {
        double const inv = 1.0 / std::sqrt(steerSq);
        float const unitY = (float)(steerVector.y * inv);
        float const unitZ = (float)(steerVector.z * inv);
        steerVector.x = (float)(magnitudeCap * (steerVector.x * inv));
        steerVector.y = (float)((double)unitY * magnitudeCap);
        steerVector.z = (float)((double)unitZ * magnitudeCap);
    }

    if (m_UpValid != 0)
        steerVector = Add(steerVector, TransformVectorByMatrix(*IfaceOrientation(sys), m_UpVector));

    m_UpValid = 0;
    sys->Thrust.SetAxisThrottle(steerVector);

    // Done once the remaining angle is below the tolerance; not below, or NaN, keeps running.
    return (m_RemainingAngle < m_FacingTolerance) ? 1 : 0;
}
