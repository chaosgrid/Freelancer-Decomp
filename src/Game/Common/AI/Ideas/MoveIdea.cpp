// CMoveIdea: flies the ship to a position, along a direction or toward a watched object, setting
// the throttle for the approach and for the stop at the end.
//
// This file has the constructor, the setters and Update.
//
// Retail: Common.dll, class MoveIdea.

#include "MoveIdea.h"
#include "Port/BitCast.h"
#include "Common/AISteer.h"
#include "AI/Behavior.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PathfindManager.h"
#include "Common/SystemManager.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstring>
#include "AI/AISteerInternal.h"

// Helpers local to this file.
namespace
{
    // The length of a velocity, summed x, z, y in double.
    double VelocityMagnitude(Vector const& v)
    {
        return std::sqrt(((double)v.x * v.x + (double)v.z * v.z)
                         + (double)v.y * v.y);
    }
} // namespace

// ----------------------------------------------------------------------------
// CMoveIdea
// ----------------------------------------------------------------------------

// Retail: 0x062d4e60
CMoveIdea::CMoveIdea()
    : CBaseIdea()
    , m_Watcher()
    , m_Position{}
    , m_Direction{}
    , m_Mode(0)
    , m_MaxThrustBearing(3.14159274f)
    , m_ArrivalRange(200.0f)
    , m_Throttle(1.0f)
    , m_StopStyle(MOVE_STOP_THROTTLE_CUT)
    , m_TargetKind(MOVE_TARGET_NONE)
    , m_Offset{}
    , m_KillEngineOffBearing(1)
    , m_MaxSpeed(0.0f)
    , m_MaxAngularSpeedXY(0.0f)
    , m_EmbeddedStop()
{
}

// Retail: 0x062d4f20
bool CMoveIdea::SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext)
{
    if (inObject == nullptr || inHandle == nullptr)
    {
        return false;
    }

    m_Handle = inHandle;
    m_Object = inObject;
    m_Context = inContext;
    m_Attached = 1;

    // The ship's turn rate and its top engine speed.
    IObjInspect const* const inspect = inObject;
    m_MaxAngularSpeedXY = inspect->GetAngularSpeedXY(0.0f, 1.0f);

    m_MaxSpeed = inspect->GetSpeed(1.0f, THRUST_EQUIP_ENGINE);

    // m_EmbeddedStop is bound with the members just stored, not the arguments.
    m_EmbeddedStop.SetContext(m_Object, m_Handle, m_Context);

    return true;
}

// Retail: 0x062d4fa0
int CMoveIdea::Update(float deltaTime)
{
    if (m_Object == nullptr)
    {
        return IDEA_RESULT_NO_TARGET;
    }

    // Every steering path below returns IDEA_RESULT_RUNNING.
    IdeaResult const result = IDEA_RESULT_RUNNING;

    float bestDistSq = BitCast<float>(0x7effffffu);

    // Neither m_Handle nor the ship's interface is tested.
    AITarget* const nav = &m_Handle->SelfTarget;
    nav->RefreshPos();

    // Turn m_Offset from the ship's frame into world space with the 3D math engine (not
    // tested for null) and add the cached position.
    Transform const& xform = m_Handle->SelfTarget.Iface->GetTransform();
    Vector rotated;
    Acquire3DMathEngine()->TransformMatrix(rotated, xform.rotation, m_Offset);

    Vector const& navCentre = nav->CachedPos;
    Vector lead;
    lead.x = rotated.x + navCentre.x;
    lead.y = rotated.y + navCentre.y;
    lead.z = rotated.z + navCentre.z;

    // Only object and point targets give a distance; the others keep the large starting
    // value.
    CWatchable const* const rawBlock = m_Watcher.Target();
    IObjRW const* const watchedOuter = ObjRwFromWatchable(rawBlock);

    if (m_TargetKind == MOVE_TARGET_OBJECT)
    {
        // The clearance squared in double, rounded to float once.
        double const clearance = GetInterceptClearanceOfIface(nav, watchedOuter);
        bestDistSq = (float)(clearance * clearance);
    }
    else if (m_TargetKind == MOVE_TARGET_POINT)
    {
        // (dz*dz + dy*dy) + dx*dx in double; rounded once.
        double const dx = (double)lead.x - m_Position.x;
        double const dy = (double)lead.y - m_Position.y;
        double const dz = (double)lead.z - m_Position.z;
        bestDistSq = (float)((dz * dz + dy * dy) + dx * dx);
    }

    // Arrive only on strictly less (NaN continues); the range is squared in double.
    float const range = m_ArrivalRange;
    if (bestDistSq < (double)range * range)
    {
        Commit();
        return IDEA_RESULT_DONE;
    }

    // The PathfindManager is read once and not tested.
    PathfindManager const* const pathfind = m_Context->GetPathfind();

    bool const slotOverride = (((unsigned)pathfind->GetAvoidRecordKind() >> 1) & 1) != 0;

    Vector goal{ 0.0f, 0.0f, 0.0f };
    if (slotOverride)
    {
        goal = pathfind->GetAvoidTargetPoint();
    }
    else if (m_TargetKind == MOVE_TARGET_OBJECT)
    {
        GetIfacePositionOrZero(&goal, watchedOuter);
    }
    else if (m_TargetKind == MOVE_TARGET_POINT)
    {
        goal = m_Position;
    }
    else if (m_TargetKind == MOVE_TARGET_DIRECTION)
    {
        // A point 10000 units down the direction. z's product rounds to float first; x's and
        // y's stay in double until the add.
        double const farValue = 10000.0;
        float const farZ = (float)((double)m_Direction.z * farValue);
        goal.x = (float)((double)m_Direction.x * farValue + lead.x);
        goal.y = (float)((double)m_Direction.y * farValue + lead.y);
        goal.z = (float)((double)farZ + lead.z);
    }

    // Cruise ends within 3 * 300 units of the target (squared in double), unless the idea flies
    // through.
    if (m_Mode == MOVE_MODE_CRUISE && m_StopStyle != MOVE_STOP_FLY_THROUGH)
    {
        double const threshold = 3.0 * 300.0;
        if (threshold * threshold > (double)bestDistSq)
        {
            m_Mode = MOVE_MODE_ENGINE;
        }
    }

    // m_StopStyle picks the braking distance; MOVE_STOP_FLY_THROUGH leaves 0.
    float speed = 0.0f;
    if (m_StopStyle == MOVE_STOP_THROTTLE_CUT || m_StopStyle == MOVE_STOP_IDEA)
    {
        Vector const velocity = m_Handle->SelfTarget.Iface->GetVelocity();
        float const magnitude = (float)VelocityMagnitude(velocity);

        if (m_StopStyle == MOVE_STOP_THROTTLE_CUT)
        {
            speed = Behavior_GetCoastDistance(m_Object, magnitude);
        }
        else
        {
            ThrustEquipType const type = (m_Mode == MOVE_MODE_TRADELANE) ? THRUST_EQUIP_TRADELANE : THRUST_EQUIP_ENGINE;
            speed = Behavior_GetDistanceTravelled(m_Object, -1.0f, magnitude, 0.0f, type);
        }
    }

    // In double; never stored.
    double const scaledSpeed = (double)speed * 0.8f;

    // The mode for this tick, read after the cruise end above. An avoidance point from the
    // avoidance system, or one scaled below 1, forces engine mode.
    int modeEff = m_Mode;
    if (slotOverride)
    {
        if (pathfind->GetAvoidRecordSource() == AVOID_SOURCE_AVOIDANCE)
        {
            modeEff = 0;
        }
        else if (pathfind->GetAvoidPointScale() < 1.0f)
        {
            modeEff = 0;
        }
    }

    // Gate and its square in double; NaN counts as not close.
    double const gate = scaledSpeed + m_ArrivalRange;
    bool const close = ((double)bestDistSq < gate * gate);

    // Each mode arm asks for the velocity itself, as the original does. m_Handle is not
    // tested.
    if (modeEff == 2)
    {
        if (close)
        {
            Vector const velocity = m_Handle->SelfTarget.Iface->GetVelocity();
            // Against 0.1 in double; NaN skips.
            if (VelocityMagnitude(velocity) > 0.1)
            {
                m_Handle->Thrust.EngageCruise(false);

                if (m_StopStyle == MOVE_STOP_THROTTLE_CUT)
                {
                    m_Handle->Thrust.SetThrottle(0.0f, THROTTLE_MODE_CRUISE);
                }
                else if (m_StopStyle == MOVE_STOP_IDEA)
                {
                    m_EmbeddedStop.Update(deltaTime);
                }
                return result;
            }
        }

        // NaN counts as outside the bearing.
        double const bearing = BearingAngleToPoint(m_Object, goal);
        if (bearing < m_MaxThrustBearing)
        {
            m_Handle->Thrust.SetThrottle(m_Throttle, THROTTLE_MODE_CRUISE);
        }
        else
        {
            m_Handle->Thrust.EngageCruise(false);
        }
        return result;
    }

    if (modeEff == 1)
    {
        if (close)
        {
            Vector const velocity = m_Handle->SelfTarget.Iface->GetVelocity();
            if (VelocityMagnitude(velocity) > 0.1)                   // double 0.1
            {
                Vector const zeroVector{ 0.0f, 0.0f, 0.0f };
                m_Handle->Thrust.SetNudgeDirection(zeroVector);
                return result;
            }
        }

        // Nudge along (goal - lead), normalised and scaled; each step rounds.
        Vector const diff{ goal.x - lead.x, goal.y - lead.y, goal.z - lead.z };
        Vector dir;
        VecNormalize3(&diff, &dir);
        Vector const scaledDir{ dir.x * m_Throttle,
                                dir.y * m_Throttle,
                                dir.z * m_Throttle };
        m_Handle->Thrust.SetNudgeDirection(scaledDir);
        return result;
    }

    if (modeEff != 0)
    {
        return result;
    }

    if (close)
    {
        Vector const velocity = m_Handle->SelfTarget.Iface->GetVelocity();
        // This arm compares against the float 0.1f, not the double the other two arms use.
        if (VelocityMagnitude(velocity) > (double)0.1f)
        {
            if (m_StopStyle == MOVE_STOP_THROTTLE_CUT)
            {
                m_Handle->Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
                m_Handle->Thrust.SetEngineActive(true);
            }
            else if (m_StopStyle == MOVE_STOP_IDEA)
            {
                m_EmbeddedStop.Update(deltaTime);
            }
            return result;
        }
    }

    // Only strictly less goes on to the speed path; NaN counts as off the bearing.
    double const bearing = BearingAngleToPoint(m_Object, goal);
    if (!(bearing < m_MaxThrustBearing))
    {
        m_Handle->Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
        m_Handle->Thrust.SetEngineActive(m_KillEngineOffBearing == 0);
        return result;
    }

    // The smaller of m_Throttle and one candidate: with any avoidance record its point scale
    // (the whole kind is tested here, not the point bit), else the turn-circle estimate.
    float speed2 = m_Throttle;
    if (pathfind->GetAvoidRecordKind() != 0)
    {
        float const slotValue = pathfind->GetAvoidPointScale();
        if (slotValue < speed2)
        {
            speed2 = slotValue;
        }
    }
    else
    {
        // The double result is compared before it is stored.
        double const cost = EstimateTurnCircleApproachCost(
            m_Object, goal,
            m_MaxAngularSpeedXY, m_MaxSpeed);
        if (cost < (double)speed2)
        {
            speed2 = (float)cost;
        }
    }

    // Only this call's result is used: false (the gate refused) gives IDEA_RESULT_FAILED.
    if (m_Handle->Thrust.SetThrottle(speed2, THROTTLE_MODE_ENGINE))
    {
        return result;
    }
    return IDEA_RESULT_FAILED;
}

// Neither m_Handle nor m_Context is tested.
// Retail: 0x062d56b0
void CMoveIdea::Commit()
{
    Vector const zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->Thrust.SetNudgeDirection(zeroVector);

    // Signed range test on m_StopStyle.
    if (m_Mode != MOVE_MODE_TRADELANE && m_StopStyle >= MOVE_STOP_THROTTLE_CUT && m_StopStyle <= MOVE_STOP_IDEA)
    {
        m_Handle->Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
        m_Handle->Thrust.SetThrottle(0.0f, THROTTLE_MODE_CRUISE);
    }

    // Always: clear the PathfindManager's excluded id and cached target position, reading it
    // from m_Context each time.
    m_Context->GetPathfind()->SetAvoidExcludeID(0);
    m_Context->GetPathfind()->SetCachedTargetPosition(0.0f, 0.0f, 0.0f);
}

// Retail: 0x062d5840
void CMoveIdea::SetPosition(Vector const& pos)
{
    m_TargetKind = MOVE_TARGET_POINT;
    m_Position = pos;

    // The cached target position, read back from m_Position.
    PathfindManager* const pathfind = m_Context->GetPathfind();
    pathfind->SetCachedTargetPosition(m_Position.x, m_Position.y, m_Position.z);
}

// Retail: 0x062d5890
void CMoveIdea::SetDirection(Vector const& dir)
{
    m_TargetKind = MOVE_TARGET_DIRECTION;
    m_Direction = dir;
    NormalizeX87(m_Direction);
}

// The direction is minus column 2 of the basis.
// Retail: 0x062d58f0
void CMoveIdea::SetDirectionFrom(Matrix const* src)
{

    m_TargetKind = MOVE_TARGET_DIRECTION;

    // All three loads come before any store, which matters only if src aliased m_Direction.
    float const srcX = src->e[0][2];
    float const srcY = src->e[1][2];
    float const srcZ = src->e[2][2];
    m_Direction.x = -srcX;
    m_Direction.y = -srcY;
    m_Direction.z = -srcZ;

    NormalizeX87(m_Direction);
}

// Retail: 0x062d5760
void CMoveIdea::SetWatchObject(IObjRW const* object2)
{
    // The PathfindManager pointer is taken before the null test.
    PathfindManager* const pathfind = m_Context->GetPathfind();

    if (object2 == nullptr)
    {
        m_TargetKind = MOVE_TARGET_NONE;
        m_Watcher.Set(nullptr);
        m_Context->GetPathfind()->SetAvoidExcludeID(0);
        pathfind->SetCachedTargetPosition(0.0f, 0.0f, 0.0f);
        return;
    }

    m_TargetKind = MOVE_TARGET_OBJECT;
    m_Watcher.Set(object2);

    // Both read the watched object back from m_Watcher without a null test. The id goes
    // through a fresh GetPathfind(), the position through the pointer taken above.
    IObjRW* const outer = WatchedObject(m_Watcher);
    m_Context->GetPathfind()->SetAvoidExcludeID((int)outer->GetID());
    IObjRW* const outerAgain = WatchedObject(m_Watcher);
    Vector const& pos = outerAgain->GetPosition();
    pathfind->SetCachedTargetPosition(pos.x, pos.y, pos.z);
}

// m_Handle is not tested.
// Retail: 0x062d5980
void CMoveIdea::SetMode(int newMode)
{
    int const old = m_Mode;
    if (old != newMode)
    {
        ThrustManager* const thrust = &m_Handle->Thrust;

        if (old == MOVE_MODE_CRUISE)
        {
            thrust->SetThrottle(0.0f, THROTTLE_MODE_CRUISE);
            m_Mode = newMode;
            return;
        }

        if (old == MOVE_MODE_ENGINE && newMode != MOVE_MODE_CRUISE)
        {
            thrust->SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
            m_Mode = newMode;
            return;
        }

        // Only trade-lane mode reaches the zero nudge; every path stores the new mode.
        if (old == MOVE_MODE_TRADELANE)
        {
            Vector const zeroVector{ 0.0f, 0.0f, 0.0f };
            thrust->SetNudgeDirection(zeroVector);
        }
    }

    m_Mode = newMode;
}

// The original shares this body with setters of other classes.
// Retail: 0x063275f0
void CMoveIdea::SetMaxThrustBearing(float value)
{
    m_MaxThrustBearing = value;
}

// The original shares this body with setters of other classes.
// Retail: 0x062a66b0
void CMoveIdea::SetArrivalRange(float value)
{
    m_ArrivalRange = value;
}

// The original shares this body with setters of other classes.
// Retail: 0x062a33e0
void CMoveIdea::SetThrottle(float value)
{
    m_Throttle = value;
}

// Another mode passes value's bits as the thrust equipment type, as the original does; m_Mode
// holds whatever LaunchBehavior passes to SetMode.
// Retail: 0x062d5a20
void CMoveIdea::SetThrottleScale(float value)
{
    ThrustEquipType type;
    switch (m_Mode)
    {
    case MOVE_MODE_ENGINE:     type = THRUST_EQUIP_ENGINE;    break;
    case MOVE_MODE_TRADELANE:  type = THRUST_EQUIP_TRADELANE; break;
    case MOVE_MODE_CRUISE:     type = THRUST_EQUIP_CRUISE;    break;
    default:
    {
        int const valueBits = BitCast<int>(value);
        type = (ThrustEquipType)valueBits;
        break;
    }
    }

    m_Throttle = Behavior_GetProjectedThrottle(m_Object, value, type);
}

// Takes an int because Commit compares the field as a signed number. The original shares this
// body with setters of other classes.
// Retail: 0x062d88b0
void CMoveIdea::SetStopStyle(int value)
{
    m_StopStyle = value;
}

// Retail: 0x062d5a70
void CMoveIdea::SetKillEngineOffBearing(unsigned char value)
{
    m_KillEngineOffBearing = value;
}

// As SetPosition, with the cached target position assigned directly from m_Position.
void CMoveIdea::MoveToPoint(Vector const& pos)
{
    m_TargetKind = MOVE_TARGET_POINT;
    m_Position = pos;
    m_Context->GetPathfind()->CachedTargetPosition = m_Position;
}

// SetMode(MOVE_MODE_CRUISE) written out: only trade-lane mode gets the zero nudge.
void CMoveIdea::EnterCruiseMode()
{
    if (m_Mode != MOVE_MODE_CRUISE && m_Mode == MOVE_MODE_TRADELANE)
    {
        Vector zeroDir{ 0.0f, 0.0f, 0.0f };
        m_Handle->Thrust.SetNudgeDirection(zeroDir);
    }
    m_Mode = MOVE_MODE_CRUISE;
}
