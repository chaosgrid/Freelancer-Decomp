// The Large Ship (move) behavior: movement for capital ships. It picks a goal point from the AI
// target list (hostile contacts and nearby large ships) and flies there, clear of the other
// targets' avoidance spheres.
//
// The class is declared in LargeShipBehavior.h; Update does the scan and commits the
// Move and Face ideas.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class LargeShipBehavior.

#include "LargeShipBehavior.h"
#include "Common/AISteer.h"
#include "AI/AITargetList.h"
#include "Common/SystemManager.h"
#include "Common/INIReader.h"
#include "AI/AISteerInternal.h"

#include <cmath>

// Retail: 0x062cfe20
CLargeShipBehavior::CLargeShipBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_AverageGunRange(1500.0f)
    , m_Move()
    , m_Face()
    , m_AvoidanceScanCooldown(0.0f)
    , m_ThreatCooldown(0.0f)
    , m_AvoidanceGoalPos{}
{
}

// Face's watcher is cleared before Move's; ~CBehavior chains after.
// Retail: 0x062cfec0
CLargeShipBehavior::~CLargeShipBehavior()
{
    m_Face.ClearWatcher();
    m_Move.ClearWatcher();
}

// As in the original, the ideas are bound whether or not BindContext succeeds (with whatever
// m_OwnerContext and m_SysMgr hold); the result is only returned.
// Retail: 0x062cff40
bool CLargeShipBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const bound = BindContext(owner, manager, sys);

    m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);

    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);

    return bound;
}

// Retail: 0x062cffa0
void CLargeShipBehavior::OnEngage()
{
    CBehavior::OnEngage();

    // pi, restoring CMoveIdea's constructor default.
    m_Move.SetMaxThrustBearing(3.14159274f);

    SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);

    // Keeps the average gun range, not the maximum.
    float outAverage = 0.0f;
    float outMax = 0.0f;
    if (m_SysMgr->GunGroups.ComputeGunRangeStats(&outAverage, &outMax))
        m_AverageGunRange = outAverage;
}

// Face commits before Move.
// Retail: 0x062d09e0
void CLargeShipBehavior::OnDisengage()
{
    m_Face.Commit();
    m_Move.Commit();

    CBehavior::OnDisengage();
}

// Retail: 0x062cfff0
int CLargeShipBehavior::OnEvaluateReadiness(float value)
{
    (void)value;   // argument unread
    BehaviorReadiness mode = BEHAVIOR_READINESS_NOT_READY;

    // The mask is tested on the out-parameter; GetType's return value is discarded.
    unsigned objectType = 0;
    m_OwnerContext->GetType(objectType);
    if ((objectType & OBJ_CRUISER) != 0)
    {
        if (m_SysMgr->Targeting.GetTarget() != nullptr)
            mode = BEHAVIOR_READINESS_WEIGHTED;
    }

    if (m_Disabled != 0)
    {
        m_Readiness = BEHAVIOR_READINESS_DISABLED;
        return BEHAVIOR_READINESS_DISABLED;
    }
    m_Readiness = mode;
    return mode;
}

// While m_ThreatCooldown has not run down this tick, the avoidance scan only averages the
// hostile-contact positions and commits both ideas instead of steering
// (threatCooldownExpired below). AITarget::Init and RefreshPos are in AITargetList.cpp.
// Retail: 0x062d0050
int CLargeShipBehavior::Update()
{
    IObjRW* const handle = m_SysMgr->Targeting.GetTarget();
    if (handle == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    // AttitudeRefIface is the behavior's own threat source, Iface the current target. The
    // original leaves the unused parts uninitialised; here they start at zero. Every field
    // read below is set by Init or one of the lazy refreshes.
    AITarget scratch = {};
    scratch.Init(m_OwnerContext, handle);

    // Clamped at zero.
    bool threatCooldownExpired = false;
    m_ThreatCooldown -= m_DeltaTime;
    if (m_ThreatCooldown <= 0.0f)
    {
        m_ThreatCooldown = 0.0f;
        threatCooldownExpired = true;
    }

    if ((scratch.GetFlags() & (OBJ_STATION | OBJ_CRUISER | OBJ_CAPITAL)) != 0)
    {
        // Steer straight at the threat and hold that decision for 30 seconds.
        scratch.RefreshPos();
        Vector const threatPos = scratch.CachedPos;

        m_Move.SetArrivalRange(500.0f);
        m_Move.SetMode(MOVE_MODE_ENGINE);
        m_Move.SetThrottle(0.6f);
        m_Face.SetPosition(threatPos);
        m_Move.SetPosition(threatPos);

        m_ThreatCooldown = 30.0f;
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return BEHAVIOR_UPDATE_RUNNING;  // early return: this path skips the shared tail's tick calls
    }

    // A separate cooldown gates the avoidance scan.
    m_AvoidanceScanCooldown -= m_DeltaTime;
    if (m_AvoidanceScanCooldown < 0.0f)
    {
        m_AvoidanceScanCooldown = 5.0f;

        SystemManager* const sys = m_SysMgr;

        // The owning ship's own world position; no null test, as in the original.
        Vector const selfPos = sys->OwnerObject()->GetPosition();

        // Rebuilt (or reused within one IBehaviorManager tick), see AITargetList.h.
        Vector hostileCentre = {0.0f, 0.0f, 0.0f};
        int hostileCount = 0;
        AITargetVector* const list = GetAITargetList(sys)->BuildAITargetList();

        // ---- Pass 1: sum the positions of every candidate whose cached attitude is
        // ---- hostile enough.
        for (AITarget* elem = list->Begin; elem != list->End; ++elem)
        {
            float attitude = 0.0f;
            float attitudeHigh = 0.0f;
            elem->GetCachedRange(&attitude, &attitudeHigh);

            // -0.6 here; the other consumer of the cached attitude uses -0.2. Iface is
            // dereferenced with no null test.
            if (!(attitude <= -0.6f))
                continue;

            Vector const& pos = elem->Iface->GetTransform().translation;
            hostileCentre.x += pos.x;
            hostileCentre.y += pos.y;
            hostileCentre.z += pos.z;
            ++hostileCount;
        }

        bool blocked = false;
        if (hostileCount > 0)
        {
            // The unrounded reciprocal multiplies each sum, one rounding each.
            double const invCount = 1.0 / (double)hostileCount;
            hostileCentre.x = (float)(hostileCentre.x * invCount);
            hostileCentre.y = (float)(hostileCentre.y * invCount);
            hostileCentre.z = (float)(hostileCentre.z * invCount);

            if (threatCooldownExpired)
            {
                // ---- Pass 2: average the positions of every nearby candidate of one of
                // ---- three exact types.
                Vector nearbyCentre = {0.0f, 0.0f, 0.0f};
                int nearbyCount = 0;
                for (AITarget* elem = list->Begin; elem != list->End; ++elem)
                {
                    // Neither pointer is tested.
                    IObjInspect const* const owner = sys->OwnerObject();
                    // Candidate id first.
                    unsigned const candID = elem->Iface->GetID();
                    unsigned const selfID = owner->GetID();
                    if (candID == selfID)
                    {
                        continue;
                    }

                    // Exact equality on the whole flags value, not a mask test; GetFlags runs
                    // again before each test, as in the original.
                    if (elem->GetFlags() != OBJ_CRUISER)
                    {
                        if (elem->GetFlags() != OBJ_TRANSPORT)
                        {
                            if (elem->GetFlags() != OBJ_CAPITAL)
                            {
                                continue;
                            }
                        }
                    }

                    Vector const& pos = elem->Iface->GetTransform().translation;
                    Vector delta = {};
                    Vec3Assign(&delta, pos.x - selfPos.x, pos.y - selfPos.y, pos.z - selfPos.z);

                    // Summed (x, z, y) in double; unordered skips.
                    double const distSq = ((double)delta.x * delta.x
                                           + (double)delta.z * delta.z)
                                        + (double)delta.y * delta.y;
                    if (!(CmnAiSteer::InlineFastLength(distSq) < 1500.0))
                    {
                        continue;
                    }

                    ++nearbyCount;  // counted before the refresh
                    elem->RefreshPos();
                    nearbyCentre.x += elem->CachedPos.x;
                    nearbyCentre.y += elem->CachedPos.y;
                    nearbyCentre.z += elem->CachedPos.z;
                }

                if (nearbyCount > 1)
                {
                    // Push away from the crowd: aim 500 units along the reverse of its
                    // bearing. One float rounding per component.
                    double const invNearby = 1.0 / (double)nearbyCount;
                    Vector awayDir = {};
                    Vec3Assign(&awayDir,
                               (float)(nearbyCentre.x * invNearby - selfPos.x),
                               (float)(nearbyCentre.y * invNearby - selfPos.y),
                               (float)(nearbyCentre.z * invNearby - selfPos.z));

                    // The exact square root here, not the fast length. x*inv stays unrounded; y*inv and
                    // z*inv are stored to float before their own * 500.
                    double const invLen = 1.0 / std::sqrt(((double)awayDir.x * awayDir.x
                                                           + (double)awayDir.z * awayDir.z)
                                                          + (double)awayDir.y * awayDir.y);
                    double const pushX = (awayDir.x * invLen) * 500.0;
                    float const normY = (float)(awayDir.y * invLen);
                    float const normZ = (float)(awayDir.z * invLen);
                    double const pushY = (double)normY * 500.0;
                    double const pushZ = (double)normZ * 500.0;
                    Vector goal = {};
                    Vec3Assign(&goal,
                               (float)(hostileCentre.x - pushX),
                               (float)(hostileCentre.y - pushY),
                               (float)(hostileCentre.z - pushZ));
                    m_AvoidanceGoalPos = goal;
                }
                else
                {
                    m_AvoidanceGoalPos = hostileCentre;
                }

                // Hold the goal within +/-50 units of our own altitude; the bounds stay
                // unrounded for the compares.
                double const ceiling = (double)selfPos.y + 50.0;
                if (ceiling < m_AvoidanceGoalPos.y)
                {
                    m_AvoidanceGoalPos.y = (float)ceiling;
                }
                double const floor = (double)selfPos.y - 50.0;
                if (floor > m_AvoidanceGoalPos.y)
                {
                    m_AvoidanceGoalPos.y = (float)floor;
                }

                // Already close enough: skip straight to the shared tail's ticks.
                Vector toGoal = {};
                Vec3Assign(&toGoal,
                           m_AvoidanceGoalPos.x - selfPos.x,
                           m_AvoidanceGoalPos.y - selfPos.y,
                           m_AvoidanceGoalPos.z - selfPos.z);
                double const toGoalSq = ((double)toGoal.x * toGoal.x
                                         + (double)toGoal.z * toGoal.z)
                                      + (double)toGoal.y * toGoal.y;
                if (CmnAiSteer::InlineFastLength(toGoalSq) < 100.0)
                {
                    m_Face.Update(m_DeltaTime);
                    m_Move.Update(m_DeltaTime);
                    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
                    return BEHAVIOR_UPDATE_RUNNING;
                }

                Vector rayDir = {};
                Vec3Assign(&rayDir,
                           m_AvoidanceGoalPos.x - selfPos.x,
                           m_AvoidanceGoalPos.y - selfPos.y,
                           m_AvoidanceGoalPos.z - selfPos.z);
                float bestHit = 0.0f;

                // ---- Pass 3: sweep the ray to the goal against every candidate and keep
                // ---- the nearest hit.
                for (AITarget* elem = list->Begin; elem != list->End; ++elem)
                {
                    // Neither pointer is tested.
                    IObjInspect const* const owner = sys->OwnerObject();
                    // Own id first here, the reverse of pass 2's order.
                    unsigned const selfID = owner->GetID();
                    unsigned const candID = elem->Iface->GetID();
                    if (candID == selfID)
                    {
                        continue;
                    }

                    // A mask test this time, with an exact-equality fallback.
                    if ((elem->GetFlags() & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
                    {
                        if (elem->GetFlags() != OBJ_CAPITAL)
                        {
                            continue;
                        }
                    }

                    // As in the original, the ray is renormalised in place on every qualifying
                    // iteration (idempotent after the first); one rounding per component.
                    double const rayInv = 1.0 / std::sqrt(((double)rayDir.x * rayDir.x
                                                           + (double)rayDir.y * rayDir.y)
                                                          + (double)rayDir.z * rayDir.z);
                    rayDir.x = (float)(rayDir.x * rayInv);
                    rayDir.y = (float)(rayDir.y * rayInv);
                    rayDir.z = (float)(rayDir.z * rayInv);

                    elem->RefreshPos();
                    float const limit = elem->CachedRadius + 500.0f;
                    float hit = 0.0f;
                    elem->RefreshPos();  // a second, redundant refresh, as in the original

                    // Already inside the candidate's clearance envelope: latch "blocked" and
                    // stop steering this tick. The differences stay unrounded, summed (z, y, x).
                    double const DX = (double)selfPos.x - elem->CachedPos.x;
                    double const DY = (double)selfPos.y - elem->CachedPos.y;
                    double const DZ = (double)selfPos.z - elem->CachedPos.z;
                    if (CmnAiSteer::InlineFastLength((DZ * DZ + DY * DY) + DX * DX) < limit)
                    {
                        blocked = true;
                        continue;
                    }

                    elem->RefreshPos();  // a third refresh, as in the original
                    if (!RaySphereIntersect(selfPos, rayDir, elem->CachedPos, limit, &hit))
                    {
                        continue;
                    }
                    // Take the hit outright the first time, then only when it is nearer.
                    if (bestHit == 0.0f || hit < bestHit)
                    {
                        bestHit = hit;
                    }
                }

                // Pull the goal back to the first thing the ray hits. The x and y products
                // stay unrounded until the add; z's is stored to float first.
                if (bestHit != 0.0f)
                {
                    m_AvoidanceGoalPos.x = (float)((double)rayDir.x * bestHit + selfPos.x);
                    m_AvoidanceGoalPos.y = (float)((double)rayDir.y * bestHit + selfPos.y);
                    float const scaledZ = (float)((double)rayDir.z * bestHit);
                    m_AvoidanceGoalPos.z = (float)((double)scaledZ + selfPos.z);
                }

                // Steer toward the goal unless blocked; when blocked, commit both ideas
                // instead.
                if (!blocked)
                {
                    m_Move.SetArrivalRange(250.0f);
                    m_Move.SetMode(MOVE_MODE_ENGINE);
                    m_Move.SetThrottle(0.6f);
                    m_Face.SetPosition(m_AvoidanceGoalPos);
                    m_Move.SetPosition(m_AvoidanceGoalPos);
                    m_ThreatCooldown = 30.0f;
                }

                if (blocked)
                {
                    m_Move.Commit();
                    m_Face.Commit();
                }
            }
            else
            {
                m_Move.Commit();
                m_Face.Commit();
            }
        }
        else
        {
            m_Move.Commit();
            m_Face.Commit();
        }
    }

    // The shared tail. Both results are discarded.
    m_Face.Update(m_DeltaTime);
    m_Move.Update(m_DeltaTime);

    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    return BEHAVIOR_UPDATE_RUNNING;
}
