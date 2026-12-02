// FaceIdea: turns the ship to face an object, a point, a direction, a basis or an axis, by
// driving the steering from the bearing error.
//
// The class is declared in common_idea.h. The tag setters choose what to face and Update steers
// toward it.
//
// Retail: Common.dll, class FaceIdea.

#include "AI/Ideas/common_idea.h"
#include "AI/Ideas/common_idea_internal.h"
#include "common_aisteer.h"   // BearingAngleToPoint, GetIfacePositionOrZero
#include "AI/common_aisteer_internal.h"
#include "AI/common_behavior.h"
#include "common_cequip.h"    // ThrustEquipType (IObjInspect::get_speed's 2nd argument)
#include "common_csys.h"      // Matrix / Transform
#include "common_iface.h"     // IObjInspect / IObjRW / IBehaviorManager / ObjRwFromWatchable
#include "common_pathfind.h"  // PathfindManager (IBehaviorManager::Pathfind)
#include "common_systemmanager.h" // SystemManager / ThrustManager (BaseIdea::Handle)
#include "x86math.h"          // CI3DMathEngine::TransformMatrix

#include <cmath>
#include <cstring>

using namespace CmnIdea;
using namespace CmnAiSteer;

// ----------------------------------------------------------------------------
// FaceIdea
// ----------------------------------------------------------------------------

// FUN_062d6750 (no Ghidra decompile). Field citations are in common_idea.h.
CFaceIdea::CFaceIdea()
    : CBaseIdea()
    , m_Watcher()
    , m_Position1c{}
    , m_Direction28{}
    , m_ZeroBlock34{}
    , m_Vector58{}
    , m_UseUpHint(0)
    , m_Opaque65{}
    , m_FacingTolerance(BitCast<float>(0x3dc90fdbu))
    // Retail calls FUN_062e5ba0(this->Object, 1.0f) here while Object is still
    // null, so the result is 0.0f. SetThrottleScale() stores raw/derived the other
    // way round (raw in +0x90, derived in +0x94); that asymmetry is retail's.
    , m_Field90(Behavior_GetProjectedAxisThrottleXY(m_Object, 1.0f))   // FUN_062e5ba0
    , m_TurnThrottle(1.0f)
    , m_AngleWeight98(BitCast<float>(0x3f1c28f6u))
    , m_AngleWeight9c(BitCast<float>(0x3e490fdbu))
    , m_TargetKind(FACE_TARGET_NONE)
    , m_OpaqueA4{}
    , m_RemainingAngle(3.14159274f)        // 0x40490fdb
    , m_PadAc(0)
    , m_UpValid(0)     // not written by retail's ctor; port-only safety init
    , m_PadAe{}
    , m_UpB0{}
    , m_ThresholdBc(BitCast<float>(0x3f7ae148u))
{
}

// Own vtable slot 0 override -- LAB_062d6820, RET 0xc. Retail inlines the BaseIdea
// body.
bool CFaceIdea::SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext)
{
    if (!CBaseIdea::SetContext(inObject, inHandle, inContext))
        return false;

    IObjInspect const* const obj = m_Object;

    float const rate = Behavior_GetAngularSpeedXY(obj, 1.0f, 0.0f);   // FUN_062e5b20

    // FUN_062e5950; DAT_063a0400 == 1000.0f.
    m_AngleWeight98 = Behavior_GetAngularDistanceTravelled(obj, 0.0f, 0.0f, rate, 1000.0f);

    // FUN_062e5b50: a third push (0) is not read by the callee; the result is dropped.
    (void)Behavior_GetAngularSpeedZ(obj, 1.0f);

    m_AngleWeight9c = BitCast<float>(0x3e490fdbu);   // pi/16
    m_UpValid = 0;
    return true;
}

// Own vtable slot 4 override -- LAB_062d74e0. Handle + 0x18 is never tested.
void CFaceIdea::Commit()
{
    Vector zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->m_Thrust.SetAxisThrottle(zeroVector);
}

// ---------------------------------------------------------------------------
// FaceIdea's non-virtual setter family. Every one is RET 4 and stamps m_TargetKind;
// see common_idea.h for the receiver proofs and the tag table.
// ---------------------------------------------------------------------------

// FUN_062d7510.
void CFaceIdea::SetWatchObject(void const* object2)
{
    if (object2 == nullptr)
    {
        m_TargetKind = FACE_TARGET_NONE;
        m_Watcher.Set(nullptr);
        return;
    }

    // IObjRW -> Watchable adjustment, as in MoveIdea::SetWatchObject.
    m_TargetKind = FACE_TARGET_OBJECT;
    m_Watcher.Set(reinterpret_cast<CWatchable const*>(
        static_cast<unsigned char const*>(object2) + 8));
}

// FUN_062d7560.
void CFaceIdea::SetPosition(Vector const& point)
{
    m_TargetKind = FACE_TARGET_POINT;
    m_Position1c = point;
}

// FUN_062d7590. No renormalization, unlike MoveIdea::SetDirection.
void CFaceIdea::SetDirection(Vector const& dir)
{
    m_TargetKind = FACE_TARGET_DIRECTION;
    m_Direction28 = dir;
}

// FUN_062d75c0.
void CFaceIdea::SetBasis(Matrix const& basis)
{
    m_TargetKind = FACE_TARGET_BASIS;
    // Nine dwords to +0x34: sizeof(Matrix), and the extent of the ctor-zeroed block.
    m_ZeroBlock34 = basis;
}

// FUN_062d75e0.
void CFaceIdea::SetAxis(Vector const& axis)
{
    m_TargetKind = FACE_TARGET_AXIS;
    m_Vector58 = axis;
}

// FUN_062d7610. Raw argument to +0x90, derived value to +0x94; the ctor assigns
// them the other way round (retail's own asymmetry, see the declaration).
void CFaceIdea::SetThrottleScale(float value)
{
    m_Field90 = value;
    m_TurnThrottle = Behavior_GetProjectedAxisThrottleXY(m_Object, value);   // FUN_062e5ba0
}

// FUN_062d7640. Retail's three compares against DAT_06399408 (0.0f) are equality
// tests.
void CFaceIdea::SetUpVector(Vector const& up)
{
    if (up.x == 0.0f && up.y == 0.0f && up.z == 0.0f)
    {
        m_UpValid = 0;   // nothing else is written
        return;
    }

    m_UpValid = 1;
    m_UpB0 = up;
}

// .text:062d93c0: `MOV [ECX+0x8c],EAX; RET 4`. Possible ICF fold with DodgeIdea's /
// BreakAwayIdea's own +0x8c setter -- see the declaration.
void CFaceIdea::SetAngleWeight8c(float value)
{
    m_FacingTolerance = value;
}

// .text:062d9490: `MOV [ECX+0x94],EAX; RET 4`. Receiver is FaceIdea per
// .text:062fe34f (GotoBehavior's this+0xa4); same fold caveat.
void CFaceIdea::SetScale94(float value)
{
    m_TurnThrottle = value;
}

// ============================================================================
// FaceIdea::Update -- LAB_062d68b0, vtable 063a04ac slot 1 (settled by RTTI:
// COL 063a9a90 names FaceIdea). DodgeIdea::Update (LAB_062d7950, vtable 063a04c8)
// is its sibling in common_dodgeidea.cpp; both share common_aisteer_internal.h.
//
// The idea family's 6-slot vtable (063a04ac FaceIdea / 063a04c8 DodgeIdea /
// 063a04f8 BreakAwayIdea / 063a0524):
//   [0] SetContext("Bind")  [1] Update  [2] (ICF-folded, shared)
//   [3] GetKind             [4] Commit  [5] (ICF-folded, shared)
//
// The cached iface position / PosValid pair is Sys+0x1508 / Sys+0x157a
// (m_SelfTarget+0xc / +0x7e).
// ============================================================================

// The one raw read left (through `B`) is case 2's up-hint triple at +0x6c/+0x78/+0x84 (0xc
// apart, inside m_Opaque65; no writer found). +0x94 (m_TurnThrottle) is the steering magnitude
// cap; +0xa8 (m_RemainingAngle) is compared against +0x8c (m_FacingTolerance) for the return.
//
// Retail never reads m_DeltaTime here (no reroll timer on this variant).
int CFaceIdea::Update(float /*m_DeltaTime*/)
{
    unsigned char const* const b = reinterpret_cast<unsigned char const*>(this);

    if (m_Object == nullptr)
        return 3;

    SystemManager* const sys = m_Handle;
    IBehaviorManager* const manager = m_Context;
    PathfindManager* const pathfind = manager->m_Pathfind;

    // Every consumer re-reads the cached position after its own refresh; there is
    // no entry-time snapshot.
    // A tag above 5 reaches the shared tail with this frame never written
    // (uninitialised stack in retail, unreachable since every writer stores 0..5);
    // the port value-initialises it.
    Matrix workingFrame;
    Vector steerVector{ 0.0f, 0.0f, 0.0f };

    // Shared "no target" fallback (LAB_062d6a4a). The steering gate (FUN_062e92e0)
    // selects the frame builder:
    //   true : SteeringFrameFromRelativeDir(.., get_ship_up_direction())  [FUN_062e3730]
    //   false: BuildOrientationBasis(.., nullptr)                         [FUN_062e1f40]
    // Delta's first term is the watched target's position (this+0x14, -8 adjust)
    // on both branches.
    auto noTargetFallback = [&]()
    {
        bool const gate = sys->m_Thrust.CheckSteeringGate();
        RefreshCachedIfacePosition(sys);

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
        return 3;

    case FACE_TARGET_OBJECT:
    {
        CWatchable* const watched = const_cast<CWatchable*>(m_Watcher.Target());
        if (watched == nullptr)
            return 2;
        IObjRW* const adjusted = ObjRwFromWatchable(watched);
        if (adjusted == nullptr)
            return 2;

        Vector const angularVelocity = adjusted->GetAngularVelocity();   // slot 2

        // The precise-aim path below runs only with the +0x64 flag set and a nearly
        // non-rotating target: |angular velocity|^2 < 0.01 (DAT_0639e6b0), summed
        // (y*y + z*z) + x*x in double. Flag clear, >= 0.01 or unordered take the
        // fallback.
        double const angularSq = ((double)angularVelocity.y * angularVelocity.y +
                                  (double)angularVelocity.z * angularVelocity.z) +
                                 (double)angularVelocity.x * angularVelocity.x;
        if (m_UseUpHint == 0 || !(angularSq < 0.01))
        {
            noTargetFallback();
            break;
        }

        // Aim at the target with its own up axis: column 1 of the node's transform
        // (FUN_062e61f0; retail's +0x4/+0x10/+0x1c).
        Transform const* const nodeTransform = Behavior_GetTransform(adjusted);
        Vector nodeUp;
        nodeUp.x = nodeTransform->rotation.e[0][1];
        nodeUp.y = nodeTransform->rotation.e[1][1];
        nodeUp.z = nodeTransform->rotation.e[2][1];

        RefreshCachedIfacePosition(sys);

        Vector targetPos;
        GetIfacePositionOrZero(&targetPos, adjusted);
        Vector const relDir = Sub(targetPos, CachedIfacePosition(sys));

        BuildOrientationBasis(workingFrame, *IfaceOrientation(sys), relDir, &nodeUp);
        break;
    }

    case FACE_TARGET_POINT:
    {
        // Delta to this->0x1c is common to all three paths; the gates pick only
        // the frame builder and its up hint:
        //   this->0x64 != 0   : BuildOrientationBasis(.., &UpHintTriple)
        //   flag 0, gate true : SteeringFrameFromRelativeDir(.., ShipUp)
        //   flag 0, gate false: BuildOrientationBasis(.., nullptr)
        bool const useRawUpHint = m_UseUpHint != 0;
        bool gate = false;
        if (!useRawUpHint)
        {
            gate = sys->m_Thrust.CheckSteeringGate();
        }

        RefreshCachedIfacePosition(sys);
        Vector const relDir = Sub(m_Position1c, CachedIfacePosition(sys));

        Matrix const* const reference = IfaceOrientation(sys);
        if (useRawUpHint)
        {
            // The up-hint triple is 0xc apart, not packed.
            Vector const upHint{ *reinterpret_cast<float const*>(b + 0x6c),
                                  *reinterpret_cast<float const*>(b + 0x78),
                                  *reinterpret_cast<float const*>(b + 0x84) };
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
        // m_Direction28 is used as-is (no subtraction of the cached position, unlike
        // cases 1/2); the gate picks the builder as in the fallback.
        bool const gate = sys->m_Thrust.CheckSteeringGate();
        Matrix const* const reference = IfaceOrientation(sys);
        if (gate)
        {
            Vector const up = manager->GetShipUpDirection();
            SteeringFrameFromRelativeDir(workingFrame, *reference, m_Direction28, up);
        }
        else
        {
            BuildOrientationBasis(workingFrame, *reference, m_Direction28, nullptr);
        }
        break;
    }

    case FACE_TARGET_BASIS:
        // Raw 9-float frame, copied verbatim (no orientation rebuild at all).
        workingFrame = m_ZeroBlock34;
        break;

    default:
        // A tag above 5 goes straight to the shared tail.
        break;

    case FACE_TARGET_AXIS:
    {
        // Does not reach the shared tail: always ends in SetAxisThrottle and
        // returns 0. Retail's three paths collapse to two: non-player, or player
        // with camera-level status and the steering gate, take the banked frame
        // (Mode 0, not the tail's 1) on m_Vector58; otherwise m_Vector58 is
        // transformed by a fresh get_transform().
        workingFrame = *IfaceOrientation(sys);

        bool banked = !sys->m_SelfTarget.m_Iface->IsPlayer();
        if (!banked)
            banked = manager->GetCameraLevelStatus() && sys->m_Thrust.CheckSteeringGate();
        if (banked)
        {
            steerVector = m_Vector58;
            Vector const up = manager->GetShipUpDirection();
            ComputeBankedSteeringFrame(&sys->m_SelfTarget,up, workingFrame,
                                       steerVector, 0);
        }
        else
        {
            steerVector = TransformVectorByMatrix(*IfaceOrientation(sys), m_Vector58);
        }

        sys->m_Thrust.SetAxisThrottle(steerVector);
        return 0;
    }
    }

    // ---- Shared tail for cases 0-4 and the fallback.
    // Step 1: when Pathfind->m_AvoidRecordKind has bit 0x2 set (a bit test, not the `== 2`
    // DodgeIdea uses at its analogous site), recompute the frame toward
    // Pathfind->m_AvoidTargetPoint. Retail writes the same stack frame every case filled.
    Matrix& throttleFrame = workingFrame;
    if (((unsigned char)pathfind->m_AvoidRecordKind & AVOID_RECORD_POINT) != 0)
    {
        bool const gate = sys->m_Thrust.CheckSteeringGate();
        RefreshCachedIfacePosition(sys);

        Vector const recomputeDir = Sub(pathfind->m_AvoidTargetPoint, CachedIfacePosition(sys));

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

    // FUN_062d35c0(1) on the player ship.
    if (sys->m_SelfTarget.m_Iface->IsPlayer())
        manager->RelevelShipUpDirection(true);

    // Step 2: the working steering vector for the rest of the tail. OutAngle is
    // &this->0xa8 (m_RemainingAngle).
    steerVector = TurnHelper::GetAngularThrottle(*IfaceOrientation(sys), throttleFrame, &m_RemainingAngle);

    // Banked-frame refresh (Mode 1). Retail asks is_player() twice: a player
    // refreshes only if camera-level status and the steering gate both agree; a
    // non-player always refreshes. Both calls are kept.
    bool refreshBankedFrame = sys->m_SelfTarget.m_Iface->IsPlayer() && manager->GetCameraLevelStatus() &&
                               sys->m_Thrust.CheckSteeringGate();
    if (!refreshBankedFrame)
        refreshBankedFrame = !sys->m_SelfTarget.m_Iface->IsPlayer();
    if (refreshBankedFrame)
    {
        Vector const up = manager->GetShipUpDirection();
        ComputeBankedSteeringFrame(&sys->m_SelfTarget,up,
                                   throttleFrame, steerVector, 1);
    }

    // Step 3: FUN_062e2c70 (LimitAxisThrottleForTurn). With a watched target moving
    // faster than 1.0 (DAT_06399410, double), TurnAngle = lead angle and
    // ReferenceAngle = 0.35f; otherwise 0.0f and this->0x98.
    IObjInspect const* const boundObject = m_Object;
    IObjRW* const leadNode = WatchedObject(m_Watcher);

    Vector limitedSteer{ 0.0f, 0.0f, 0.0f };
    if (leadNode != nullptr && GetIfaceVectorMagnitude(leadNode) > 1.0)
    {
        // The second delta leads the target by one second of its velocity; the
        // angle between the two deltas is how far the aim point has to swing.
        RefreshCachedIfacePosition(sys);
        Vector nodePos{};
        GetIfacePositionOrZero(&nodePos, leadNode);
        Vector const directDelta = Sub(nodePos, CachedIfacePosition(sys));

        RefreshCachedIfacePosition(sys);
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

        // FUN_062e5ba0; retail discards the result. Issued for parity.
        (void)Behavior_GetProjectedAxisThrottleXY(boundObject, leadAngle);

        LimitAxisThrottleForTurn(limitedSteer, boundObject, steerVector, &throttleFrame,
                                 leadAngle, 0.35f, true); // 0x3eb33333 == 0.35f
    }
    else
    {
        LimitAxisThrottleForTurn(limitedSteer, boundObject, steerVector, &throttleFrame,
                                 0.0f, m_AngleWeight98, true);
    }
    steerVector = limitedSteer;

    // Cap the steering vector's magnitude at this->0x94, comparing squared lengths
    // in double first. x multiplies its unrounded x*Inv by Cap; y and z round
    // their *Inv to float first.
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
        steerVector = Add(steerVector, TransformVectorByMatrix(*IfaceOrientation(sys), m_UpB0));

    m_UpValid = 0;
    sys->m_Thrust.SetAxisThrottle(steerVector);

    // 1 = converged (remaining angle below tolerance); >= or unordered returns 0.
    return (m_RemainingAngle < m_FacingTolerance) ? 1 : 0;
}
