// CMatchThrottle2Idea: matches the throttle of a watched ship, from the distance and closing
// speed to it, and so holds station behind it.
//
// The class is declared in MatchThrottle2Idea.h. Update converts the distance and speed through
// the ship's thrust model into a throttle for the ThrustManager; CTrailBehavior embeds it.
//
// Retail: Common.dll, class MatchThrottle2Idea.

#include "MatchThrottle2Idea.h"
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

// ----------------------------------------------------------------------------
// CMatchThrottle2Idea
// ----------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    PathfindManager* MatchPathfindOf(IBehaviorManager* context)
    {
        return context->GetPathfind();
    }

    // The shared end of SetWatchAndPosition and SetWatchAndDistance: the watched object is
    // read back with no null test (watching null crashes, as in the original) and its
    // position copied to PathfindManager::CachedTargetPosition.
    void MirrorWatchedPosition(IBehaviorManager* context, BaseWatcher const& watcher)
    {
        PathfindManager* const pathfind = MatchPathfindOf(context);
        pathfind->CachedTargetPosition = WatchedObject(watcher)->GetPosition();
    }
} // namespace

// m_Distance, m_CruiseSpeed and m_EngineSpeed, which the original's constructor leaves unset
// (SetWatchAnd* and SetContext set them), start at zero here.
// Retail: 0x062d5aa0
CMatchThrottle2Idea::CMatchThrottle2Idea()
    : CBaseIdea()
    , m_Watcher()
    , m_Position{ 0.0f, 0.0f, 0.0f }
    , m_Distance(0.0f)
    , m_ReferenceSpeed(0.0f)
    , m_ThrottleBias(0.0f)
    , m_MaxBearing(0.78539819f)
    , m_MatchCruise(1)
    , m_KeepThrottleOnCommit(0)
    , m_MatchNudge(0)
    , m_AllowAfterburner(0)
    , m_AllowCatchUp(1)
    , m_CatchingUp(0)
    , m_ClosingFloor(-200.0f)
    , m_ClosingBias(-0.5f)
    , m_CruiseSpeed(0.0f)
    , m_EngineSpeed(0.0f)
    , m_ClosingWindow(5.0f)
    , m_CatchUpRange(500.0f)
{
}

// Retail: 0x062d5b50
bool CMatchThrottle2Idea::SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext)
{
    if (inObject == nullptr || inHandle == nullptr)
        return false;

    m_Handle = inHandle;
    m_Object = inObject;
    m_Context = inContext;
    m_Attached = 1;

    IObjInspect const* const owner = m_Object;

    // The top cruise speed is passed on as the target speed of
    // Behavior_GetTimeToAccelerate; 300 is added in double.
    float const cruiseSpeed = Behavior_GetSpeed(owner, 1.0f, THRUST_EQUIP_CRUISE);
    m_CruiseSpeed = (float)(
        (double)Behavior_GetTimeToAccelerate(owner, 0.0f, cruiseSpeed, 0.0f, THRUST_EQUIP_CRUISE) + 300.0f);

    // The same pair for the engine, plus 50.
    float const engineSpeed = Behavior_GetSpeed(owner, 1.0f, THRUST_EQUIP_ENGINE);
    m_EngineSpeed = (float)(
        (double)Behavior_GetTimeToAccelerate(owner, 0.0f, engineSpeed, 0.0f, THRUST_EQUIP_ENGINE) + 50.0f);
    return true;
}

// The argument is never read.
// Retail: 0x062d5bf0
void CMatchThrottle2Idea::SyncCruise(float deltaTime)
{
    (void)deltaTime;
    IObjRW* const watched = WatchedObject(m_Watcher);
    if (watched == nullptr || m_Object == nullptr)
        return;

    ThrustManager& thrust = m_Handle->Thrust;
    if (m_MatchCruise == 0)
    {
        thrust.EngageCruise(false);
        return;
    }

    bool cruise = false;
    watched->IsCruiseActive(cruise);
    Vector const velocity = watched->GetVelocity();
    unsigned char const engaged = thrust.CruiseEngaged;

    if (cruise)
    {
        // Engage once the watched ship is faster than 30 (squared: 900); NaN leaves.
        double const speedSq = ((double)velocity.y * velocity.y +
                                (double)velocity.z * velocity.z) +
                               (double)velocity.x * velocity.x;
        if (speedSq > 900.0f && engaged == 0)
            thrust.EngageCruise(true);
        return;
    }

    if (engaged != 0 && m_CatchingUp == 0)
        thrust.EngageCruise(true);
}

// Retail: 0x062d6550
void CMatchThrottle2Idea::Commit()
{
    SystemManager* const sys = m_Handle;
    Vector const zero{ 0.0f, 0.0f, 0.0f };
    sys->Thrust.SetNudgeDirection(zero);
    if (m_KeepThrottleOnCommit == 0)
    {
        sys->Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
        sys->Thrust.EngageCruise(false);
    }
    sys->Thrust.SetThrustersActive(false);
    MatchPathfindOf(m_Context)->CachedTargetPosition = Vector{ 0.0f, 0.0f, 0.0f };
}

// Retail: 0x062d65f0
void CMatchThrottle2Idea::SetWatchAndPosition(IObjRW const* object2, Vector const& point)
{
    m_Watcher.Set(object2);
    m_Position = point;
    m_Distance = 0.0f;
    MirrorWatchedPosition(m_Context, m_Watcher);
}

// As SetWatchAndPosition, but the point is zeroed and the distance goes to m_Distance.
// Retail: 0x062d6670
void CMatchThrottle2Idea::SetWatchAndDistance(IObjRW const* object2, float distance)
{
    m_Watcher.Set(object2);
    m_Position = Vector{ 0.0f, 0.0f, 0.0f };
    m_Distance = distance;
    MirrorWatchedPosition(m_Context, m_Watcher);
}

// deltaTime is never read.
// Retail: 0x062d5ce0
int CMatchThrottle2Idea::Update(float deltaTime)
{
    (void)deltaTime;
    m_CatchingUp = 0;
    IObjRW* const watched = WatchedObject(m_Watcher);
    if (watched == nullptr || m_Object == nullptr)
        return IDEA_RESULT_NO_TARGET;

    IObjRW* const owner = m_Object;
    SystemManager* const sys = m_Handle;
    AITarget* const nav = &m_Handle->SelfTarget;

    // Own cached centre minus the watched position, each component rounded.
    nav->RefreshPos();
    Vector const& watchedPos = watched->GetPosition();
    Vector delta;
    delta.z = nav->CachedPos.z - watchedPos.z;
    delta.y = nav->CachedPos.y - watchedPos.y;
    delta.x = nav->CachedPos.x - watchedPos.x;

    // The distance by the fast inverse square root (one Newton step from the 0x5f3759df
    // seed): distSq stays double except for the rounded copy that supplies the bit pattern;
    // distSq * s * (1.5 - 0.5 * s * s * distSq).
    double const distSq = ((double)delta.x * delta.x + (double)delta.y * delta.y) +
                          (double)delta.z * delta.z;
    float const distSqF = (float)distSq;
    int const distSqBits = BitCast<int>(distSqF);
    int const seedBits = 0x5f3759df - (distSqBits >> 1);           // arithmetic shift
    float const seed = BitCast<float>(seedBits);
    float const distance = (float)(
        ((1.5f - (((double)seed * seed) * distSq) * 0.5f) * seed) * distSq);

    // m_MatchCruise: ask whether the watched ship cruises or rides a lane.
    bool watchedCruise = false;
    bool watchedLane = false;
    if (m_MatchCruise != 0)
        watched->IsCruiseActive(watchedCruise, watchedLane);

    Vector const watchedVel = watched->GetVelocity();
    float const watchedSpeed = (float)std::sqrt(
        ((double)watchedVel.x * watchedVel.x + (double)watchedVel.y * watchedVel.y) +
        (double)watchedVel.z * watchedVel.z);
    Vector const ownVel = owner->GetVelocity();
    float const ownSpeed = (float)std::sqrt(
        ((double)ownVel.x * ownVel.x + (double)ownVel.y * ownVel.y) +
        (double)ownVel.z * ownVel.z);

    // The throttle that matches the watched speed: cruise only when cruising and not
    // in a lane, engine otherwise.
    ThrustEquipType const matchType = (watchedCruise && !watchedLane) ? THRUST_EQUIP_CRUISE : THRUST_EQUIP_ENGINE;
    float const matchThrottle = Behavior_GetProjectedThrottle(owner, watchedSpeed, matchType);

    // The aim vector, relative to the own centre.
    Vector aim;
    if (m_Distance > 0.0f)
    {
        Vector watchedCenter;
        GetIfacePositionOrZero(&watchedCenter, watched);

        // Inside 95% of the standoff (0.95 as a double) the aim is zero.
        if ((double)m_Distance * 0.95 > distance)
        {
            aim = Vector{ 0.0f, 0.0f, 0.0f };
        }
        else
        {
            // standoff = max(radius, atmosphere) of the watched object + the own cached
            // radius + m_Distance.
            nav->RefreshPos();
            float const ownRadius = nav->CachedRadius;
            float const standoff = (float)(
                ((double)Behavior_GetIfaceMaxScalarAttribute(watched) + ownRadius) + m_Distance);
            // Unit vector from the watched centre to the own centre.
            nav->RefreshPos();
            Vector away;
            away.z = nav->CachedPos.z - watchedCenter.z;
            away.y = nav->CachedPos.y - watchedCenter.y;
            away.x = nav->CachedPos.x - watchedCenter.x;
            Vector awayDir;
            VecNormalize3(&away, &awayDir);
            // (standoff * dir) rounded, then + the watched centre.
            aim.x = standoff * awayDir.x;
            aim.y = standoff * awayDir.y;
            aim.z = standoff * awayDir.z;
            aim.x = aim.x + watchedCenter.x;
            aim.y = aim.y + watchedCenter.y;
            aim.z = aim.z + watchedCenter.z;
            nav->RefreshPos();
            aim.x = aim.x - nav->CachedPos.x;
            aim.y = aim.y - nav->CachedPos.y;
            aim.z = aim.z - nav->CachedPos.z;
        }
        m_Position = watchedCenter;
    }
    else
    {
        // The fixed point relative to the own centre.
        nav->RefreshPos();
        aim.x = m_Position.x - nav->CachedPos.x;
        aim.y = m_Position.y - nav->CachedPos.y;
        aim.z = m_Position.z - nav->CachedPos.z;
    }

    // Both forward vectors: the watched one by GetNegatedIfaceDirection, the own one as minus
    // column 2.
    Vector watchedFwd;
    GetNegatedIfaceDirection(&watchedFwd, watched);
    Transform const& ownXf = sys->SelfTarget.Iface->GetTransform();
    Vector ownFwd;
    ownFwd.x = -ownXf.rotation.e[0][2];
    ownFwd.y = -ownXf.rotation.e[1][2];
    ownFwd.z = -ownXf.rotation.e[2][2];

    float throttle;
    int mode;
    // Dot summed x, z, y.
    double const facing = ((double)ownFwd.x * watchedFwd.x + (double)ownFwd.z * watchedFwd.z) +
                          (double)ownFwd.y * watchedFwd.y;
    if (!(facing > 0.0) && !(m_Distance > 0.0f))
    {
        throttle = 1.0f;
    }
    else
    {
        // closing = |aim| * clamp(dot(watchedFwd, unit(aim))): how far ahead of the ship,
        // along the watched heading, the aim point lies.
        Vector aimDir;
        VecNormalize3(&aim, &aimDir);
        double const cos = ClampedDot3(watchedFwd, aimDir);
        double const aimLen = std::sqrt(((double)aim.x * aim.x + (double)aim.z * aim.z) +
                                        (double)aim.y * aim.y);
        float const closing = (float)(aimLen * cos);

        // The original asks for the top speed and drops the result; m_ReferenceSpeed takes
        // the matching value from SetContext.
        if (watchedCruise)
        {
            (void)Behavior_GetSpeed(owner, 1.0f, THRUST_EQUIP_CRUISE);
            m_ReferenceSpeed = m_CruiseSpeed;
            mode = THRUST_EQUIP_CRUISE;
        }
        else
        {
            (void)Behavior_GetSpeed(owner, 1.0f, THRUST_EQUIP_ENGINE);
            m_ReferenceSpeed = m_EngineSpeed;
            mode = THRUST_EQUIP_ENGINE;
        }

        m_ThrottleBias = 0.0f;
        // NaN skips the bias block.
        if (m_ClosingWindow < std::fabs(closing))
        {
            m_ThrottleBias = (float)((double)closing / m_ReferenceSpeed);
            if ((double)watchedSpeed > 0.01 && ownSpeed > watchedSpeed && closing > 0.0f)
            {
                // Time to slow from the own speed to the watched one, and the
                // distance covered meanwhile (stored in m_ReferenceSpeed).
                ThrustEquipType const type = (ThrustEquipType)mode;
                float const slowTime = Behavior_GetTimeToAccelerate(owner, 0.0f, ownSpeed, watchedSpeed, type);
                float const slowDistance = Behavior_GetDistanceTravelled(owner, 0.0f, ownSpeed, slowTime, type);
                m_ReferenceSpeed = slowDistance;
                if (closing <= slowDistance && (double)slowDistance > 0.01)
                    m_ThrottleBias = 0.0f;
            }
            if (closing < m_ClosingFloor)
                m_ThrottleBias = m_ClosingBias;
        }

        throttle = (float)((double)matchThrottle + m_ThrottleBias);
        if (throttle < 0.0f)
            throttle = 0.0f;
    }

    if (watchedCruise)
    {
        mode = THROTTLE_MODE_CRUISE;
        if (matchThrottle > 0.8f && throttle < 0.8f)
            throttle = 0.8f;
    }
    else
    {
        mode = THROTTLE_MODE_ENGINE;
    }

    // Target outside the bearing cone and more than 200 out: set the throttle
    // (cruise) or 0, skipping catch-up and the thrusters.
    if (BearingAngleToPoint(owner, m_Position) > m_MaxBearing &&
        GetSignedRadialClearanceToPoint(nav, m_Position) > 200.0f)
    {
        sys->Thrust.SetThrottle((mode == THROTTLE_MODE_CRUISE) ? throttle : 0.0f, mode);
    }
    else
    {
        // Catch up when too far behind.
        if (m_AllowCatchUp != 0 && distance > m_CatchUpRange)
        {
            m_CatchingUp = 1;
            throttle = 1.2f;
            mode = THROTTLE_MODE_CRUISE;
        }
        if (m_AllowAfterburner != 0 || sys->Timers.IsTimer4Active())
        {
            if (!sys->SelfTarget.Iface->IsPlayer() && mode == THROTTLE_MODE_ENGINE)
                sys->Thrust.SetThrustersActive(throttle > 2.0f);
        }
        else
        {
            sys->Thrust.SetThrustersActive(false);
        }
        sys->Thrust.SetThrottle(throttle, mode);
    }

    // No nudge matching while the avoidance record has its AVOID_RECORD_NUDGE bit or
    // m_MatchNudge is clear.
    if ((MatchPathfindOf(m_Context)->GetAvoidRecordKind() & AVOID_RECORD_NUDGE) != 0 || m_MatchNudge == 0)
        return IDEA_RESULT_RUNNING;

    // The watched ship's nudge vector; its length is compared unrounded.
    Vector nudge{ 0.0f, 0.0f, 0.0f };
    watched->GetNudgeVec(nudge);
    double const nudgeLenD = std::sqrt(((double)nudge.z * nudge.z + (double)nudge.y * nudge.y) +
                                       (double)nudge.x * nudge.x);
    float const nudgeLen = (float)nudgeLenD;
    if (!(nudgeLenD > 0.1f))
    {
        Vector const zero{ 0.0f, 0.0f, 0.0f };
        sys->Thrust.SetNudgeDirection(zero);
        return IDEA_RESULT_RUNNING;
    }

    // The watched speed for that nudge, the own throttle for that speed, along the unit
    // nudge, into IObjAffect::SetNudgeVec. No null tests.
    float const nudgeSpeed = watched->GetSpeed(nudgeLen, THRUST_EQUIP_TRADELANE);
    float const nudgeThrottle = owner->GetProjectedThrottle(nudgeSpeed, THRUST_EQUIP_TRADELANE);
    Vector nudgeDir;
    VecNormalize3(&nudge, &nudgeDir);
    Vector out;
    out.x = nudgeThrottle * nudgeDir.x;
    out.y = nudgeThrottle * nudgeDir.y;
    out.z = nudgeThrottle * nudgeDir.z;
    static_cast<IObjAffect*>(owner)->SetNudgeVec(out);
    return IDEA_RESULT_RUNNING;
}
