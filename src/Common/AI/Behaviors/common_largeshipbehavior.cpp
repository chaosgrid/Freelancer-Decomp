// The Large Ship (move) behavior: movement for capital ships. It picks a goal point from the AI
// target list (hostile contacts and nearby large ships) and flies there, clear of the other
// targets' avoidance spheres.
//
// The class is declared in common_largeshipbehavior.h; Update does the scan and commits the
// Move and Face ideas.
//
// Retail: Common.dll, class LargeShipBehavior.

#include "AI/Behaviors/common_largeshipbehavior.h"
#include "common_aisteer.h"        // AITarget, AITarget::GetCachedRange, RaySphereIntersect
#include "AI/common_aitargetlist.h"   // SystemManagerTimerTable::BuildAITargetList / GetAITargetList (FUN_062e7580)
#include "common_systemmanager.h"  // SystemManager, AITargetVector
#include "common_ini.h"            // Vec3Assign (FUN_0628b030)
#include "AI/common_aisteer_internal.h" // CmnAiSteer::InlineFastLength

#include <cmath>  // sqrtf, for the two places retail uses a real FSQRT rather than the bit-hack

// FUN_062cfe20. Move is a MoveIdea (FUN_062d4e60), Face a FaceIdea (FUN_062d6750).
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

// FUN_062cfec0 (scalar deleting FUN_062cfea0): Face's watcher (+0xbc) is cleared before
// Move's (+0x44); ~Behavior (FUN_062d2080) chains after.
CLargeShipBehavior::~CLargeShipBehavior()
{
    m_Face.m_Watcher.Set(nullptr);
    m_Move.m_Watcher.Set(nullptr);
}

// Slot 1, LAB_062cff40. Retail does not test the BindContext result before binding the ideas
// (they run with whatever +0x14/+0x24 hold); it only returns it.
bool CLargeShipBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const bound = BindContext(owner, manager, sys);

    m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);

    // FUN_062d5a10, called non-virtually like all MoveIdea setters.
    m_Move.SetField58(true);

    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);

    return bound;
}

// Slot 3, LAB_062cffa0.
void CLargeShipBehavior::OnEngage()
{
    CBehavior::OnEngage();

    // Retail calls the ICF fold named TextRenderContext::set_origin_h with pi (0x40490fdb),
    // restoring MoveIdea's ctor default.
    m_Move.SetAngle38(3.14159274f);

    SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);                                            // FUN_062d21d0

    // FUN_062eb5a0 (ComputeGunRangeStats): the average, not the max.
    float outAverage = 0.0f;
    float outMax = 0.0f;
    if (m_SysMgr->m_GunGroups.ComputeGunRangeStats(&outAverage, &outMax))
        m_AverageGunRange = outAverage;
}

// Slot 4, FUN_062d09e0. Face commits before Move.
void CLargeShipBehavior::OnDisengage()
{
    m_Face.Commit();
    m_Move.Commit();

    CBehavior::OnDisengage();
}

// Slot 5, LAB_062cfff0.
int CLargeShipBehavior::OnEvaluateReadiness(float value)
{
    (void)value;   // argument unread
    int mode = 2;

    // The mask is tested on the out-parameter; get_type's return value is discarded.
    unsigned objectType = 0;
    m_OwnerContext->GetType(objectType);
    if ((objectType & OBJ_CRUISER) != 0)
    {
        if (m_SysMgr->m_Targeting.GetTarget() != nullptr)      // FUN_062ed5a0
            mode = 1;
    }

    if (m_Disabled != 0)
    {
        m_Readiness = 3;
        return 3;
    }
    m_Readiness = mode;
    return mode;
}

// ============================================================================
// Update()'s AITarget helpers. Update()'s on-stack scratch is one ordinary AITarget
// (0x88 bytes): the two arguments are pushed before the `LEA ECX,[ESP+0x60]`, so it and the
// later `LEA ECX,[ESP+0x58]` are the same base. AITarget::Init (FUN_062d09b0) and
// RefreshPos (FUN_062c47c0) are in common_aitargetlist.cpp.
// ============================================================================

// The lazily-cached type-flags fetch retail inlines at six sites in Update(). Unlike
// RefreshPos, the guard is set AFTER the call.
static void RefreshAITargetFlags(AITarget& self)
{
    if (self.m_FlagsValid != 0)
    {
        return;
    }
    self.m_Iface->GetType(self.m_CachedFlags);   // no null test, as retail
    self.m_FlagsValid = 1;
}

// The owning ship's IObjInspect: the object of the SystemManager+0x08 watcher, or null.
// Retail inlines it three times and re-reads it each iteration.
static IObjInspect const* OwnerObjInspectOf(SystemManager* sys)
{
    return WatchedObject(sys->m_Watcher);
}

// Retail inlines the 0x5f3759df fast length three times in Update(); the squared length and
// the Newton step stay unrounded (CmnAiSteer::InlineFastLength).
static double FastLengthFromSquared(double lengthSq)
{
    return CmnAiSteer::InlineFastLength(lengthSq);
}

// ----------------------------------------------------------------------------
// Slot 7, LAB_062d0050 (no Ghidra decompile; from the raw listing).
//
// The byte the m_ThreatCooldown clamp writes ([ESP+0x27], read at 062d0274 as [ESP+0x2b] after
// a PUSH) gates the second half of the avoidance scan: while m_ThreatCooldown has not run down
// this tick, retail averages the hostile-contact positions and stops, committing both ideas
// instead of steering (bThreatCooldownExpired below).
// ----------------------------------------------------------------------------
int CLargeShipBehavior::Update()
{
    IObjRW* const handle = m_SysMgr->m_Targeting.GetTarget();
    if (handle == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    // m_AttitudeRefIface is the behaviour's own threat source, Iface the current target.
    // Deviation: zero-initialised where retail leaves the unused slices indeterminate; every
    // field read below is set by Init or one of the lazy refreshes.
    AITarget scratch = {};
    scratch.Init(m_OwnerContext, handle);

    // Clamped at zero (DAT_0639c430 = 0.0 double).
    bool threatCooldownExpired = false;
    m_ThreatCooldown -= m_DeltaTime;
    if (m_ThreatCooldown <= 0.0f)
    {
        m_ThreatCooldown = 0.0f;
        threatCooldownExpired = true;
    }

    RefreshAITargetFlags(scratch);
    if ((scratch.m_CachedFlags & (OBJ_STATION | OBJ_CRUISER | OBJ_CAPITAL)) != 0)
    {
        // Steer straight at the threat and hold that decision for 30 seconds.
        scratch.RefreshPos();
        Vector const threatPos = scratch.m_CachedPos;

        m_Move.SetRange3c(500.0f);  // DAT_0639f55c
        m_Move.SetMode(MOVE_MODE_ENGINE);
        m_Move.SetScale40(0.6f);    // DAT_0639f554
        m_Face.SetPosition(threatPos);
        m_Move.SetPosition(threatPos);

        m_ThreatCooldown = 30.0f;  // DAT_0639f550
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return BEHAVIOR_UPDATE_RUNNING;  // early return: this path skips the shared tail's tick calls
    }

    // A separate cooldown gates the avoidance scan (DAT_06399408 = 0.0f).
    m_AvoidanceScanCooldown -= m_DeltaTime;
    if (m_AvoidanceScanCooldown < 0.0f)
    {
        m_AvoidanceScanCooldown = 5.0f;  // DAT_0639f54c

        SystemManager* const sys = m_SysMgr;

        // The owning ship's own world position; no null test, as retail.
        Vector const selfPos = OwnerObjInspectOf(sys)->GetPosition();

        // Rebuilt (or reused within one IBehaviorManager tick), see common_aitargetlist.h.
        Vector hostileCentre = {0.0f, 0.0f, 0.0f};
        int hostileCount = 0;
        AITargetVector* const list = GetAITargetList(sys)->BuildAITargetList();

        // ---- Pass 1: sum the positions of every candidate whose cached attitude is
        // ---- hostile enough.
        for (AITarget* elem = list->m_Begin; elem != list->m_End; ++elem)
        {
            float attitude = 0.0f;
            float attitudeHigh = 0.0f;
            elem->GetCachedRange(&attitude, &attitudeHigh);

            // DAT_0639f540 = -0.6f here, not the -0.2f the other consumer uses. Iface is
            // dereferenced with no null test.
            if (!(attitude <= -0.6f))
                continue;

            // Retail dispatches slot +0x10 (folded with get_transform) and reads
            // Transform+0x24.
            Vector const& pos = elem->m_Iface->GetTransform().translation;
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
                for (AITarget* elem = list->m_Begin; elem != list->m_End; ++elem)
                {
                    // Neither pointer is tested.
                    IObjInspect const* const owner = OwnerObjInspectOf(sys);
                    // Candidate id first.
                    unsigned const candID = elem->m_Iface->GetID();
                    unsigned const selfID = owner->GetID();
                    if (candID == selfID)
                    {
                        continue;
                    }

                    // Exact equality on the whole flags dword (CMP, not TEST), each test
                    // preceded by its own copy of the lazy refresh.
                    RefreshAITargetFlags(*elem);
                    if (elem->m_CachedFlags != OBJ_CRUISER)
                    {
                        RefreshAITargetFlags(*elem);
                        if (elem->m_CachedFlags != OBJ_TRANSPORT)
                        {
                            RefreshAITargetFlags(*elem);
                            if (elem->m_CachedFlags != OBJ_CAPITAL)
                            {
                                continue;
                            }
                        }
                    }

                    Vector const& pos = elem->m_Iface->GetTransform().translation;
                    Vector delta = {};
                    Vec3Assign(&delta, pos.x - selfPos.x, pos.y - selfPos.y, pos.z - selfPos.z);

                    // Summed (x, z, y) in double; unordered skips.
                    double const distSq = ((double)delta.x * delta.x
                                           + (double)delta.z * delta.z)
                                        + (double)delta.y * delta.y;
                    if (!(FastLengthFromSquared(distSq) < 1500.0))  // DAT_0639ff94
                    {
                        continue;
                    }

                    ++nearbyCount;  // retail increments before the refresh
                    elem->RefreshPos();
                    nearbyCentre.x += elem->m_CachedPos.x;
                    nearbyCentre.y += elem->m_CachedPos.y;
                    nearbyCentre.z += elem->m_CachedPos.z;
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

                    // A real FSQRT here, not the fast length. x*inv stays unrounded; y*inv and
                    // z*inv are stored to float before their own * 500.
                    double const invLen = 1.0 / std::sqrt(((double)awayDir.x * awayDir.x
                                                           + (double)awayDir.z * awayDir.z)
                                                          + (double)awayDir.y * awayDir.y);
                    double const pushX = (awayDir.x * invLen) * 500.0;             // DAT_0639ff90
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

                // Hold the goal within +/-50 units of our own altitude (DAT_0639e6d4); the
                // bounds stay unrounded for the compares.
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
                if (FastLengthFromSquared(toGoalSq) < 100.0)  // DAT_0639fb58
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
                for (AITarget* elem = list->m_Begin; elem != list->m_End; ++elem)
                {
                    // Neither pointer is tested.
                    IObjInspect const* const owner = OwnerObjInspectOf(sys);
                    // Own id first here, the reverse of pass 2's order.
                    unsigned const selfID = owner->GetID();
                    unsigned const candID = elem->m_Iface->GetID();
                    if (candID == selfID)
                    {
                        continue;
                    }

                    // A mask test this time, with an exact-equality fallback.
                    RefreshAITargetFlags(*elem);
                    if ((elem->m_CachedFlags & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
                    {
                        RefreshAITargetFlags(*elem);
                        if (elem->m_CachedFlags != OBJ_CAPITAL)
                        {
                            continue;
                        }
                    }

                    // Retail renormalises the ray in place on every qualifying iteration
                    // (idempotent after the first); one rounding per component.
                    double const rayInv = 1.0 / std::sqrt(((double)rayDir.x * rayDir.x
                                                           + (double)rayDir.y * rayDir.y)
                                                          + (double)rayDir.z * rayDir.z);
                    rayDir.x = (float)(rayDir.x * rayInv);
                    rayDir.y = (float)(rayDir.y * rayInv);
                    rayDir.z = (float)(rayDir.z * rayInv);

                    elem->RefreshPos();
                    float const limit = elem->m_CachedRadius + 500.0f;  // DAT_0639ff90
                    float hit = 0.0f;
                    elem->RefreshPos();  // retail's own second, redundant refresh

                    // Already inside the candidate's clearance envelope: latch "blocked" and
                    // stop steering this tick. The differences stay unrounded, summed (z, y, x).
                    double const DX = (double)selfPos.x - elem->m_CachedPos.x;
                    double const DY = (double)selfPos.y - elem->m_CachedPos.y;
                    double const DZ = (double)selfPos.z - elem->m_CachedPos.z;
                    if (FastLengthFromSquared((DZ * DZ + DY * DY) + DX * DX) < limit)
                    {
                        blocked = true;
                        continue;
                    }

                    // FUN_062df830. Retail passes the radius by address (`float const&`); the
                    // port's plain `float` parameter computes the same thing.
                    elem->RefreshPos();  // retail's own third refresh
                    if (!RaySphereIntersect(selfPos, rayDir, elem->m_CachedPos, limit, &hit))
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

                // Retail re-tests bBlocked separately because LAB_062d0905 is also reached
                // directly when the candidate list is empty.
                if (!blocked)
                {
                    m_Move.SetRange3c(250.0f);  // DAT_0639f558
                    m_Move.SetMode(MOVE_MODE_ENGINE);
                    m_Move.SetScale40(0.6f);    // DAT_0639f554
                    m_Face.SetPosition(m_AvoidanceGoalPos);
                    m_Move.SetPosition(m_AvoidanceGoalPos);
                    m_ThreatCooldown = 30.0f;               // DAT_0639f550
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

    // LAB_062d0972, the shared tail. Both results are discarded.
    m_Face.Update(m_DeltaTime);
    m_Move.Update(m_DeltaTime);

    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    return BEHAVIOR_UPDATE_RUNNING;
}
