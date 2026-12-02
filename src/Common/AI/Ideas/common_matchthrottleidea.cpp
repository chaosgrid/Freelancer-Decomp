// MatchThrottle2Idea: matches the throttle of a watched ship, from the distance and closing
// speed to it, and so holds station behind it.
//
// The class is declared in common_idea.h. Update converts the distance and speed through the
// owner's thrust model into a throttle for the ThrustManager; TrailBehavior embeds it.
//
// Retail: Common.dll, class MatchThrottle2Idea.

#include "AI/Ideas/common_idea.h"
#include "Port/BitCast.h"  // BitCast
#include "Common/AISteer.h"   // BearingAngleToPoint, GetIfacePositionOrZero
#include "AI/common_behavior.h"  // Behavior_GetProjectedThrottle / D8, Behavior_GetTimeToAccelerate / ...
#include "Common/Equip.h"    // ThrustEquipType (IObjInspect::get_speed's 2nd argument)
#include "Common/Csys.h"      // Matrix / Transform
#include "Common/IObjInspectImpl.h"     // IObjInspect / IObjRW / IBehaviorManager / ObjRwFromWatchable
#include "Common/PathfindManager.h"  // PathfindManager (IBehaviorManager::Pathfind)
#include "Common/SystemManager.h" // SystemManager / ThrustManager (BaseIdea::Handle)
#include "X86Math/X86Math.h"          // CI3DMathEngine::TransformMatrix

#include <cmath>
#include <cstring>
#include "AI/AISteerInternal.h"  // the free AI geometry functions

// ----------------------------------------------------------------------------
// MatchThrottle2Idea. Handle is the SystemManager, Context the IBehaviorManager,
// Object the owner IObjRW.
// ----------------------------------------------------------------------------

namespace
{
    PathfindManager* MatchPathfindOf(IBehaviorManager* context)
    {
        return context->m_Pathfind;
    }

    IObjRW* MatchWatched(BaseWatcher const& watcher)
    {
        return WatchedObject(watcher);
    }

    // The shared tail of FUN_062d65f0 / FUN_062d6670: the watcher is re-read with no
    // null test (a null watch faults in retail) and its position copied to
    // Pathfind+0x200.
    void MirrorWatchedPosition(IBehaviorManager* context, BaseWatcher const& watcher)
    {
        PathfindManager* const pathfind = MatchPathfindOf(context);
        pathfind->m_CachedTargetPosition = MatchWatched(watcher)->GetPosition();
    }
}

// FUN_062d5aa0. m_Distance28 (+0x28) and m_Speed4c/50 (+0x4c/+0x50) are not written by
// retail's ctor (they are set by SetWatchAnd* / SetContext); the port zeroes them.
CMatchThrottle2Idea::CMatchThrottle2Idea()
    : CBaseIdea()
    , m_Watcher()
    , m_Position{ 0.0f, 0.0f, 0.0f }
    , m_Distance28(0.0f)              // not written by retail
    , m_Speed2c(0.0f)
    , m_ThrottleBias30(0.0f)
    , m_MaxBearing34(0.78539819f)     // 0x3f490fdb
    , m_MatchCruise(1)
    , m_KeepThrottleOnCommit(0)
    , m_MatchNudge(0)
    , m_AllowAfterburner(0)
    , m_AllowCatchUp(1)
    , m_CatchingUp(0)
    , m_ClosingFloor40(-200.0f)
    , m_ClosingBias44(-0.5f)
    , m_Field48(0.05f)                // 0x3d4ccccd
    , m_Speed4c(0.0f)                 // not written by retail
    , m_Speed50(0.0f)                 // not written by retail
    , m_ClosingWindow54(5.0f)
    , m_CatchUpRange58(500.0f)
{
}

// Slot 0, LAB_062d5b50 (RET 0xc).
bool CMatchThrottle2Idea::SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext)
{
    if (inObject == nullptr || inHandle == nullptr)
        return false;

    m_Handle = inHandle;
    m_Object = inObject;
    m_Context = inContext;
    m_Attached = 1;

    IObjInspect const* const owner = m_Object;

    // Retail shares one argument frame between the two calls: get_speed's result is
    // stored over a pushed dword and reused as FUN_062e5850's third argument.
    // 300.0f is .rdata:0639fe30.
    float const cruiseSpeed = Behavior_GetSpeed(owner, 1.0f, THRUST_EQUIP_CRUISE);
    m_Speed4c = (float)(
        (double)Behavior_GetTimeToAccelerate(owner, 0.0f, cruiseSpeed, 0.0f, THRUST_EQUIP_CRUISE) + 300.0f);

    // Same pair for Engine; 50.0f is .rdata:0639e6d4.
    float const engineSpeed = Behavior_GetSpeed(owner, 1.0f, THRUST_EQUIP_ENGINE);
    m_Speed50 = (float)(
        (double)Behavior_GetTimeToAccelerate(owner, 0.0f, engineSpeed, 0.0f, THRUST_EQUIP_ENGINE) + 50.0f);
    return true;
}

// Slot 2, LAB_062d5bf0 (RET 4). The argument is never read.
void CMatchThrottle2Idea::SyncCruise(float deltaTime)
{
    (void)deltaTime;
    IObjRW* const watched = MatchWatched(m_Watcher);
    if (watched == nullptr || m_Object == nullptr)
        return;

    ThrustManager& thrust = m_Handle->m_Thrust;
    if (m_MatchCruise == 0)
    {
        thrust.EngageCruise(false);
        return;
    }

    bool cruise = false;
    watched->IsCruiseActive(cruise);
    Vector const velocity = watched->GetVelocity();
    unsigned char const engaged = thrust.m_CruiseEngaged;           // Handle+0x2c

    if (cruise)
    {
        // 900.0f is .rdata:063a0494; unordered leaves.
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

// Slot 4, LAB_062d6550.
void CMatchThrottle2Idea::Commit()
{
    SystemManager* const sys = m_Handle;
    Vector const zero{ 0.0f, 0.0f, 0.0f };
    sys->m_Thrust.SetNudgeDirection(zero);
    if (m_KeepThrottleOnCommit == 0)
    {
        sys->m_Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
        sys->m_Thrust.EngageCruise(false);
    }
    sys->m_Thrust.SetThrustersActive(false);
    MatchPathfindOf(m_Context)->m_CachedTargetPosition = Vector{ 0.0f, 0.0f, 0.0f };
}

// FUN_062d65f0 (RET 8).
void CMatchThrottle2Idea::SetWatchAndPosition(void const* object2, Vector const& point)
{
    m_Watcher.Set(object2 != nullptr
        ? reinterpret_cast<CWatchable const*>(static_cast<unsigned char const*>(object2) + 8)
        : nullptr);
    m_Position = point;
    m_Distance28 = 0.0f;
    MirrorWatchedPosition(m_Context, m_Watcher);
}

// FUN_062d6670 (RET 8). As FUN_062d65f0, but the point is zeroed and the float
// lands in +0x28.
void CMatchThrottle2Idea::SetWatchAndDistance(void const* object2, float distance)
{
    m_Watcher.Set(object2 != nullptr
        ? reinterpret_cast<CWatchable const*>(static_cast<unsigned char const*>(object2) + 8)
        : nullptr);
    m_Position = Vector{ 0.0f, 0.0f, 0.0f };
    m_Distance28 = distance;
    MirrorWatchedPosition(m_Context, m_Watcher);
}

// Slot 1, LAB_062d5ce0 (RET 4). DeltaTime is never read.
int CMatchThrottle2Idea::Update(float deltaTime)
{
    (void)deltaTime;
    m_CatchingUp = 0;
    IObjRW* const watched = MatchWatched(m_Watcher);
    if (watched == nullptr || m_Object == nullptr)
        return 3;

    IObjRW* const owner = m_Object;
    SystemManager* const sys = m_Handle;
    AITarget* const nav = &m_Handle->m_SelfTarget;

    // Own cached centre minus the watched position, each component rounded.
    nav->RefreshPos();
    Vector const& watchedPos = watched->GetPosition();
    Vector delta;
    delta.z = nav->m_CachedPos.z - watchedPos.z;
    delta.y = nav->m_CachedPos.y - watchedPos.y;
    delta.x = nav->m_CachedPos.x - watchedPos.x;

    // Distance by the 0x5f3759df trick: DistSq stays double except for the rounded
    // copy that supplies the bit pattern; DistSq * s * (1.5 - 0.5 * s * s * DistSq).
    double const distSq = ((double)delta.x * delta.x + (double)delta.y * delta.y) +
                          (double)delta.z * delta.z;
    float const distSqF = (float)distSq;
    int const distSqBits = BitCast<int>(distSqF);
    int const seedBits = 0x5f3759df - (distSqBits >> 1);           // arithmetic shift
    float const seed = BitCast<float>(seedBits);
    float const distance = (float)(
        ((1.5f - (((double)seed * seed) * distSq) * 0.5f) * seed) * distSq);

    // m_MatchCruise: ask whether the watched ship cruises / rides a lane (slot 23).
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
    if (m_Distance28 > 0.0f)
    {
        Vector watchedCenter;
        GetIfacePositionOrZero(&watchedCenter, watched);   // FUN_062e60e0

        // Inside 95% of the standoff (0.95 is a double, .rdata:063a04a0) the aim is
        // zero.
        if ((double)m_Distance28 * 0.95 > distance)
        {
            aim = Vector{ 0.0f, 0.0f, 0.0f };
        }
        else
        {
            // Standoff = max(radius, atmosphere) of the watched object (FUN_062e6010)
            // + own cached radius + m_Distance28.
            nav->RefreshPos();
            float const ownRadius = nav->m_CachedRadius;
            float const standoff = (float)(
                ((double)Behavior_GetIfaceMaxScalarAttribute(watched) + ownRadius) + m_Distance28);
            // Unit vector from the watched centre to the own centre.
            nav->RefreshPos();
            Vector away;
            away.z = nav->m_CachedPos.z - watchedCenter.z;
            away.y = nav->m_CachedPos.y - watchedCenter.y;
            away.x = nav->m_CachedPos.x - watchedCenter.x;
            Vector awayDir;
            VecNormalize3(&away, &awayDir);
            // (Standoff * dir) rounded, then + the watched centre.
            aim.x = standoff * awayDir.x;
            aim.y = standoff * awayDir.y;
            aim.z = standoff * awayDir.z;
            aim.x = aim.x + watchedCenter.x;
            aim.y = aim.y + watchedCenter.y;
            aim.z = aim.z + watchedCenter.z;
            nav->RefreshPos();
            aim.x = aim.x - nav->m_CachedPos.x;
            aim.y = aim.y - nav->m_CachedPos.y;
            aim.z = aim.z - nav->m_CachedPos.z;
        }
        m_Position = watchedCenter;
    }
    else
    {
        // The fixed point relative to the own centre.
        nav->RefreshPos();
        aim.x = m_Position.x - nav->m_CachedPos.x;
        aim.y = m_Position.y - nav->m_CachedPos.y;
        aim.z = m_Position.z - nav->m_CachedPos.z;
    }

    // Both forward vectors: the watched one by FUN_062e6150, the own one as -column 2.
    Vector watchedFwd;
    GetNegatedIfaceDirection(&watchedFwd, watched);
    Transform const& ownXf = sys->m_SelfTarget.m_Iface->GetTransform();
    Vector ownFwd;
    ownFwd.x = -ownXf.rotation.e[0][2];
    ownFwd.y = -ownXf.rotation.e[1][2];
    ownFwd.z = -ownXf.rotation.e[2][2];

    float throttle;
    int mode;
    // Dot accumulated x, z, y.
    double const facing = ((double)ownFwd.x * watchedFwd.x + (double)ownFwd.z * watchedFwd.z) +
                          (double)ownFwd.y * watchedFwd.y;
    if (!(facing > 0.0) && !(m_Distance28 > 0.0f))
    {
        throttle = 1.0f;
    }
    else
    {
        // Closing = |Aim| * clamp(dot(WatchedFwd, unit(Aim))): how far ahead of the
        // owner, along the watched heading, the aim point lies.
        Vector aimDir;
        VecNormalize3(&aim, &aimDir);
        double const cos = ClampedDot3(watchedFwd, aimDir);         // FUN_062e1630
        double const aimLen = std::sqrt(((double)aim.x * aim.x + (double)aim.z * aim.z) +
                                        (double)aim.y * aim.y);
        float const closing = (float)(aimLen * cos);

        // Retail calls get_speed(1.0f, type) and discards the result; m_Speed2c takes
        // the matching cached speed.
        if (watchedCruise)
        {
            (void)Behavior_GetSpeed(owner, 1.0f, THRUST_EQUIP_CRUISE);
            m_Speed2c = m_Speed4c;
            mode = THRUST_EQUIP_CRUISE;
        }
        else
        {
            (void)Behavior_GetSpeed(owner, 1.0f, THRUST_EQUIP_ENGINE);
            m_Speed2c = m_Speed50;
            mode = THRUST_EQUIP_ENGINE;
        }

        m_ThrottleBias30 = 0.0f;
        // Unordered skips the bias block.
        if (m_ClosingWindow54 < std::fabs(closing))
        {
            m_ThrottleBias30 = (float)((double)closing / m_Speed2c);
            if ((double)watchedSpeed > 0.01 && ownSpeed > watchedSpeed && closing > 0.0f)
            {
                // Time to slow from the own speed to the watched one, and the
                // distance covered meanwhile (stored to +0x2c).
                ThrustEquipType const type = (ThrustEquipType)mode;
                float const slowTime = Behavior_GetTimeToAccelerate(owner, 0.0f, ownSpeed, watchedSpeed, type);
                float const slowDistance = Behavior_GetDistanceTravelled(owner, 0.0f, ownSpeed, slowTime, type);
                m_Speed2c = slowDistance;
                if (closing <= slowDistance && (double)slowDistance > 0.01)
                    m_ThrottleBias30 = 0.0f;
            }
            if (closing < m_ClosingFloor40)
                m_ThrottleBias30 = m_ClosingBias44;
        }

        throttle = (float)((double)matchThrottle + m_ThrottleBias30);
        if (throttle < 0.0f)
            throttle = 0.0f;
    }

    if (watchedCruise)
    {
        mode = THROTTLE_MODE_CRUISE;
        if (matchThrottle > 0.8f && throttle < 0.8f)
            throttle = 0.8f;                                        // 0x3f4ccccd
    }
    else
    {
        mode = THROTTLE_MODE_ENGINE;
    }

    // Target outside the bearing cone and more than 200 out: set the throttle
    // directly (Mode 2) or 0, skipping catch-up and the thruster notify.
    if (BearingAngleToPoint(owner, m_Position) > m_MaxBearing34 &&                 // FUN_062e1c90
        GetSignedRadialClearanceToPoint(nav, m_Position) > 200.0f)              // FUN_062e4ea0
    {
        sys->m_Thrust.SetThrottle((mode == THROTTLE_MODE_CRUISE) ? throttle : 0.0f, mode);
    }
    else
    {
        // Catch up when too far behind.
        if (m_AllowCatchUp != 0 && distance > m_CatchUpRange58)
        {
            m_CatchingUp = 1;
            throttle = 1.2f;                                        // 0x3f99999a
            mode = THROTTLE_MODE_CRUISE;
        }
        if (m_AllowAfterburner != 0 || sys->m_Timers.IsTimer4Active())   // FUN_062e8850
        {
            if (!sys->m_SelfTarget.m_Iface->IsPlayer() && mode == THROTTLE_MODE_ENGINE)
                sys->m_Thrust.SetThrustersActive(throttle > 2.0f);
        }
        else
        {
            sys->m_Thrust.SetThrustersActive(false);
        }
        sys->m_Thrust.SetThrottle(throttle, mode);
    }

    // No nudge matching while PathfindManager::m_AvoidRecordKind bit 0 is set or m_MatchNudge is
    // clear.
    if ((MatchPathfindOf(m_Context)->m_AvoidRecordKind & AVOID_RECORD_NUDGE) != 0 || m_MatchNudge == 0)
        return 0;

    // The watched ship's nudge vector (slot 21); its length is compared unrounded.
    Vector nudge{ 0.0f, 0.0f, 0.0f };
    watched->GetNudgeVec(nudge);
    double const nudgeLenD = std::sqrt(((double)nudge.z * nudge.z + (double)nudge.y * nudge.y) +
                                       (double)nudge.x * nudge.x);
    float const nudgeLen = (float)nudgeLenD;
    if (!(nudgeLenD > 0.1f))
    {
        Vector const zero{ 0.0f, 0.0f, 0.0f };
        sys->m_Thrust.SetNudgeDirection(zero);
        return 0;
    }

    // Watched speed for that nudge, the own throttle for that speed, along the unit
    // nudge, into IObjAffect::set_nudge_vec (Object+4, slot 2). Direct vcalls, no
    // null tests.
    float const nudgeSpeed = watched->GetSpeed(nudgeLen, THRUST_EQUIP_TRADELANE);
    float const nudgeThrottle = owner->GetProjectedThrottle(nudgeSpeed, THRUST_EQUIP_TRADELANE);
    Vector nudgeDir;
    VecNormalize3(&nudge, &nudgeDir);
    Vector out;
    out.x = nudgeThrottle * nudgeDir.x;
    out.y = nudgeThrottle * nudgeDir.y;
    out.z = nudgeThrottle * nudgeDir.z;
    static_cast<IObjAffect*>(owner)->SetNudgeVec(out);
    return 0;
}
