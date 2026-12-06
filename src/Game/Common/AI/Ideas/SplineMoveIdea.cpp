// SplineMoveIdea: flies the ship along a Catmull-Rom spline, with an embedded MoveIdea and
// FaceIdea doing the steering.
//
// The class is declared in SplineMoveIdea.h; GotoBehavior and DockBehavior embed one for trade
// lanes and other spline approaches.
//
// Retail: Common.dll, class SplineMoveIdea.

#include "SplineMoveIdea.h"
#include "Common/AISteer.h"   // BearingAngleToPoint, GetIfacePositionOrZero
#include "AI/AISteerInternal.h"
#include "AI/Behavior.h"
#include "Common/Equip.h"    // ThrustEquipType (IObjInspect::get_speed's 2nd argument)
#include "Common/Csys.h"      // Matrix / Transform
#include "AI/Behaviors/GotoBehavior.h" // FormationFollowerEnvelope (SplineMoveIdea::Update)
#include "Common/IObjInspectImpl.h"     // IObjInspect / IObjRW / IBehaviorManager / ObjRwFromWatchable
#include "Common/PathfindManager.h"  // PathfindManager (IBehaviorManager::Pathfind)
#include "Common/SystemManager.h" // SystemManager / ThrustManager (BaseIdea::Handle)
#include "X86Math/X86Math.h"          // CI3DMathEngine::TransformMatrix

#include <cmath>
#include <cstring>

using namespace CmnAiSteer;

// ----------------------------------------------------------------------------
// SplineMoveIdea
// ----------------------------------------------------------------------------

// FUN_062d9bf0. See SplineMoveIdea.h for the RTTI walk and field citations. Retail
// leaves Spline/m_CoastDistance/m_SplineLength/m_PersistedT untouched; zeroed here as a
// port-only safety init.
CSplineMoveIdea::CSplineMoveIdea()
    : CBaseIdea()
    , m_Move()
    , m_Face()
    , m_Spline(nullptr)
    , m_WideMode(0)
    , m_BankBlendCap(1.0f)
    , m_StopStyle(MOVE_STOP_THROTTLE_CUT)
    , m_MaxSpeed(0.0f)
    , m_CoastDistance(0.0f)
    , m_SplineLength(0.0f)
    , m_StepNumerator(10.0f)
    , m_ExtrapolateBase(50.0f)
    , m_PersistedT(0.0f)
{
}

// Own vtable slot 0 override -- FUN_062d9c80, RET 0xc. All three context pointers
// go to both embedded members (the caller pushes all three).
bool CSplineMoveIdea::SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext)
{
    if (inObject == nullptr || inHandle == nullptr)
    {
        return false;
    }

    m_Attached = 1;
    m_Object = inObject;
    m_Handle = inHandle;
    m_Context = inContext;

    // Real virtual dispatch through each member's own slot 0.
    m_Move.SetContext(inObject, inHandle, inContext);
    m_Face.SetContext(inObject, inHandle, inContext);

    m_Spline = nullptr;

    // Context is dereferenced unguarded, as retail does.
    m_Context->GetPathfind()->SetAvoidExcludeID(0);

    m_PersistedT = 0.0f;
    return true;
}

// Own vtable slot 4 override -- LAB_062da310.
void CSplineMoveIdea::Commit()
{
    m_Context->GetPathfind()->SetAvoidExcludeID(0);

    m_Move.Commit();
    m_Face.Commit();

    Vector const zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->m_Thrust.SetNudgeDirection(zeroVector); // never tested

    m_PersistedT = 0.0f;
}

// Folded at .text:062da4d0 with IBehaviorManager::set_camera_mode --
// `MOV [ECX+0x154],EAX; RET 4`. See the declaration for the receiver proof.
void CSplineMoveIdea::SetBankBlendCap(float value)
{
    m_BankBlendCap = value;
}

// FUN_062da4e0. No Mode ladder: the thrust type is always THRUST_EQUIP_ENGINE.
void CSplineMoveIdea::SetThrottleScale(float value)
{
    m_BankBlendCap = Behavior_GetProjectedThrottle(m_Object, value, THRUST_EQUIP_ENGINE);
}

// FUN_062da400 -- `MOV [ECX+0x158],EAX; RET 4`. See the declaration for the
// receiver proof.
void CSplineMoveIdea::SetStopStyle(int value)
{
    m_StopStyle = value;
}

// FUN_062da410, RET 4. Retail's branch tree is MoveIdea::SetMode (FUN_062d5980)
// inlined on Move with NewMode == (bWide ? 2 : 0); every transition matches.
void CSplineMoveIdea::SetWideMode(unsigned char value)
{
    m_WideMode = value; // the caller's byte stored raw
    m_Move.SetMode(value != 0 ? MOVE_MODE_CRUISE : MOVE_MODE_ENGINE);
}

// FUN_062da380, RET 4.
void CSplineMoveIdea::SetSpline(ICRSplineSegment* newSpline)
{
    m_Move.m_ArrivalRange = m_ExtrapolateBase;

    m_Spline = newSpline;
    m_Move.m_StopStyle = MOVE_STOP_FLY_THROUGH;
    m_Move.m_KillEngineOffBearing = 0;

    // FUN_062e5af0: get_speed at full engine throttle.
    m_MaxSpeed = Behavior_GetSpeed(m_Object, 1.0f, THRUST_EQUIP_ENGINE);

    // FUN_062e5ab0 consumes the rounded result above.
    m_CoastDistance = Behavior_GetCoastDistance(m_Object, m_MaxSpeed);

    // No null test on the spline, as retail.
    m_SplineLength = m_Spline->GetSplineLength();
}

// Own vtable slot 1 -- LAB_062d9d00, RET 4. Returns 3 when not attached / no spline
// / no object, 0 while steering, 1 once the segment end is reached and the idea
// has committed itself.
int CSplineMoveIdea::Update(float dt)
{
    if (m_Attached == 0)
        return IDEA_RESULT_NO_TARGET;
    if (m_Spline == nullptr)
        return IDEA_RESULT_NO_TARGET;
    if (m_Object == nullptr)
        return IDEA_RESULT_NO_TARGET;

    // FUN_062ebf50 on Handle+0x1364 into an envelope retail zeroes first. Its
    // Throttle is read twice: here and as the tail's first min-clamp.
    FormationFollowerEnvelope envelope;
    envelope.speed = 0.0f;
    envelope.throttle = 0.0f;
    envelope.angularSpeed = 0.0f;
    envelope.angularThrottle = 0.0f;
    if (m_Handle->m_FormationLeaders.ComputeFormationFollowerEnvelope(&envelope))
        m_Move.m_Throttle = envelope.throttle;

    AITarget* const elem = &m_Handle->m_SelfTarget;

    // AITarget::RefreshPos, inlined by retail.
    elem->RefreshPos();
    // The centre is copied once; both get_t_from_point and the look-ahead use the copy.
    Vector const elemPos = elem->m_CachedPos;

    float const t1 = m_Spline->GetTFromPoint(elemPos, m_PersistedT, m_StepNumerator / m_SplineLength);
    m_PersistedT = t1;
    // Retail samples at T1 and never reads the result.
    (void)m_Spline->CalculateSplineVector(t1);

    // Unrounded |v| against 1.0f; not-less (and NaN) normalises the velocity.
    Vector const rawForward = m_Object->GetVelocity();
    double const rawForwardLen = std::sqrt(((double)rawForward.y * rawForward.y + (double)rawForward.z * rawForward.z) +
                                           (double)rawForward.x * rawForward.x);
    Vector dirA;
    if (!(rawForwardLen < 1.0))
    {
        VecNormalize3(&rawForward, &dirA);
    }
    else
    {
        // Nearly stopped: use the heading, -(column 2).
        Vector const column2 = MatrixColumn2(elem->m_Iface->GetTransform().rotation);
        dirA.x = -column2.x;
        dirA.y = -column2.y;
        dirA.z = -column2.z;
    }

    // LookaheadPoint = ElemPos + DirA * m_CoastDistance (the element position, not the
    // spline sample); the scaled vector rounds before the add.
    Vector const scaledDirA{ dirA.x * m_CoastDistance, dirA.y * m_CoastDistance, dirA.z * m_CoastDistance };
    Vector const lookaheadPoint{ elemPos.x + scaledDirA.x, elemPos.y + scaledDirA.y, elemPos.z + scaledDirA.z };
    float const t2 = m_Spline->GetTFromPoint(lookaheadPoint, t1, m_StepNumerator / m_SplineLength);

    bool const wide = m_WideMode != 0;
    double bankBlend = 1.0f;

    // Both arms refresh the cached radius again and sample the far point at
    // T3 = ((Radius + bonus) / m_SplineLength) + T2, rounded once.
    elem->RefreshPos();
    float const lookaheadRadiusBonus = wide ? 200.0f : 50.0f; // DAT_0639b22c / DAT_0639e6d4
    float const t3 = (float)(((double)elem->m_CachedRadius + lookaheadRadiusBonus) / m_SplineLength + t2);
    Vector const farPoint = m_Spline->CalculateSplineVector(t3);

    if (!wide)
    {
        Vector const delta = Sub(farPoint, lookaheadPoint);
        // Unrounded |Delta| against 0.99989998f (DAT_0639f538); not-less (and NaN)
        // takes the dot arm.
        double const deltaLen = std::sqrt(((double)delta.y * delta.y + (double)delta.z * delta.z) +
                                          (double)delta.x * delta.x);
        double bankFactor = 1.0f;
        if (!(deltaLen < 0.99989998f))
        {
            // Unrounded dot, floored at 0.1f (NaN kept).
            Vector normDelta;
            VecNormalize3(&delta, &normDelta);
            double const dot = ClampedDot3(normDelta, dirA);
            bankFactor = (dot < 0.1f) ? (double)0.1f : dot;
        }

        // FUN_062e5bc0 then FUN_062e5b70(Object, that, Engine).
        IObjInspect const* const inspect = m_Object;
        float const slotDCResult = Behavior_GetInitialSpeedToCoastDistance(inspect, (float)(bankFactor * m_CoastDistance));
        bankBlend = Behavior_GetProjectedThrottle(inspect, slotDCResult, THRUST_EQUIP_ENGINE);
    }
    else
    {
        // MoveIdea::SetMode(2) inlined.
        if (m_Move.m_Mode != MOVE_MODE_CRUISE && m_Move.m_Mode == MOVE_MODE_TRADELANE)
        {
            Vector zeroDir{ 0.0f, 0.0f, 0.0f };
            m_Move.m_Handle->m_Thrust.SetNudgeDirection(zeroDir);
        }
        m_Move.m_Mode = MOVE_MODE_CRUISE;
    }

    // Two min-clamps on the unrounded value: the first keeps it on less or
    // unordered, the second on less, equal or unordered.
    if (!(bankBlend < envelope.throttle))
        bankBlend = envelope.throttle;
    if (bankBlend > m_BankBlendCap)
        bankBlend = m_BankBlendCap;

    // Move's bearing default back to pi (0x40490fdb).
    m_Move.m_Throttle = (float)bankBlend;
    m_Move.m_MaxThrustBearing = BitCast<float>(0x40490fdbu);
    m_Move.m_TargetKind = MOVE_TARGET_POINT;

    // Retail dereferences the Context->Pathfind chain unconditionally.
    m_Move.m_Position = m_Spline->GetP2();
    m_Move.m_Context->GetPathfind()->SetCachedTargetPosition(m_Move.m_Position);

    m_Move.m_Context->GetPathfind()->SetNudgeObstacleTypeMask(OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_MISSION_SATELLITE | OBJ_SATELLITE | OBJ_LOOT | OBJ_ASTEROID);

    int const moveResult = m_Move.Update(dt);

    // Against the double 1.0 (DAT_06399410): not-less (and NaN) faces along the
    // chord m_P3 - m_P2 (tag 3), less faces FarPoint (tag 2).
    if (!((double)t2 < 1.0))
    {
        Vector const chord{ m_Spline->GetP3().x - m_Spline->GetP2().x, m_Spline->GetP3().y - m_Spline->GetP2().y, m_Spline->GetP3().z - m_Spline->GetP2().z };
        m_Face.m_Direction = chord;
        m_Face.m_TargetKind = FACE_TARGET_DIRECTION;
    }
    else
    {
        m_Face.m_Position = farPoint;
        m_Face.m_TargetKind = FACE_TARGET_POINT;
    }
    (void)m_Face.Update(dt);

    // Probe only when Move returned 1, or else when T1 > the double 1.0.
    if (moveResult != IDEA_RESULT_DONE && !((double)t1 > 1.0))
        return IDEA_RESULT_RUNNING;

    // ProbePos = m_P2 + normalize(m_P3 - m_P2) * s, s = -m_ExtrapolateBase - 1.0f unrounded;
    // the x and y products round before their adds, z's does not.
    Vector const chord{ m_Spline->GetP3().x - m_Spline->GetP2().x, m_Spline->GetP3().y - m_Spline->GetP2().y, m_Spline->GetP3().z - m_Spline->GetP2().z };
    Vector chordDir;
    VecNormalize3(&chord, &chordDir);
    double const extrapolateFactor = -(double)m_ExtrapolateBase - 1.0f;
    float const scaledX = (float)(chordDir.x * extrapolateFactor);
    float const scaledY = (float)(chordDir.y * extrapolateFactor);
    Vector const probePos{
        scaledX + m_Spline->GetP2().x,
        scaledY + m_Spline->GetP2().y,
        (float)(extrapolateFactor * chordDir.z + m_Spline->GetP2().z)
    };
    // FUN_062e53e0.
    if (!IsPointOutsideHeadingCone(probePos, m_Object, 0.0f))
        return IDEA_RESULT_RUNNING;

    // Commit() is a virtual call through this object's slot 4.
    m_Move.m_StopStyle = m_StopStyle;
    Commit();
    return IDEA_RESULT_DONE;
}
