// PathfindManager, the per-ship AI path and obstacle state that IBehaviorManager owns, with the
// user-zone submit and query calls.
//
// Also the user-zone probe pair and the two oriented-box helpers that the probe and the zone
// shapes (Zone.cpp) share. The class is declared in PathfindManager.h and the
// obstacle half is in ObstacleAvoidance.cpp.
//
// Retail: Common.dll, class PathfindManager.

#include "Common/PathfindManager.h"
#include "Common/Geometry.h"
#include "Core/GeometryInternal.h" // ClampPointToBoxSurface, MathTransposeTransformVia3DMathEngine
#include "Common/AISteer.h"
#include "Behavior.h"      // GetIfacePositionOrZero
#include "Common/Equip.h"        // IObject::THRUST_EQUIP_ENGINE (PathfindManager ctor)
#include "Common/IObjDB.h"        // IObjDB::GetZoneDB (PathfindManager::SetObjectDB, FUN_062db7c0)
#include "Common/Csys.h"          // Acquire3DMathEngine, Matrix
#include "Common/IObjInspectImpl.h"         // IBehaviorManager, IObjRW, ObjRwFromWatchable
#include "Common/CmnMisc.h"          // FastInvSqrt, SUBOBJ_ID_NONE
#include "Common/SystemManager.h" // SystemManager (Owner->Sys)
#include "Common/Universe.h"      // Universe::ISystem::GetSphereProperties (PathfindManager::Update's zone probe), GetId
#include "X86Math/X86Math.h"              // CI3DMathEngine::TransposeTransform (vtable +0x38)
#include "AISteerInternal.h"

#include <cmath>
#include <cstdlib>
#include <cstring>


// ============================================================================
// PathfindManager (PathfindManager.h)
// ============================================================================

void PathfindManager::ObstacleReaction::ResetState()
{
    // FUN_062db7a0, in retail's store order.
    m_State = 3;
    m_LastObstacleTag = 0;
    m_Heading.z = 0.0f;
    m_Heading.y = 0.0f;
    m_Heading.x = 0.0f;
    m_InReaction = false;
    m_CloseEncounter = false;
}

PathfindManager::PathfindManager(IBehaviorManager* newOwner)
    // Members are built in declaration order, which is retail's order for every member with
    // a constructor: Zone (FUN_062db740), m_DeflectionSlots, m_Watcher1C8, m_AvoidObstacleWatcher
    // (FUN_062de190 with a null object), Avoidance.
{
    // FUN_062db3b0. The stores follow retail's order; the member constructors have already
    // run (retail clears m_UserZoneActive before Zone's ctor).
    m_UserZoneActive = false;
    for (int index = 0; index < 8; ++index)
    {
        m_RecentObstacleIDs[index] = 0;
    }
    m_NextDeflectionSlot = 0;
    m_Reaction.ResetState();

    m_Watcher1C8.Set(nullptr);
    m_ZoneProbeTimer = 0.0f;
    m_ZoneProbePeriod = 1.0f;
    m_AvoidanceTickTimer = 0.0f;
    m_AvoidanceTickPeriod = 1.0f;
    m_AvoidRecordTimer = 0.0f;
    m_AvoidRecordPeriod = 1.0f;

    m_AvoidRecordKind = AVOID_RECORD_NONE;
    m_AvoidObstacleWatcher.Set(nullptr);
    m_AvoidNudgeDirection.z = 0.0f;
    m_AvoidNudgeDirection.y = 0.0f;
    m_AvoidNudgeDirection.x = 0.0f;
    m_AvoidTargetPoint.z = 0.0f;
    m_AvoidTargetPoint.y = 0.0f;
    m_AvoidTargetPoint.x = 0.0f;
    m_AvoidPointContact = false;
    m_AvoidPointScale = 1.0f;
    m_AvoidRecordSource = 0;

    m_CachedObstacleID = 0;
    m_HasCachedObstacle = false;

    m_Owner = newOwner;
    m_Field1F0 = 0;
    m_ObstacleAvoidanceEnabled = 1;
    m_NudgeObstacleTypeMask = -1;
    m_ObstacleNudgeAllowed = 1;
    m_Field250 = OBJ_SHIP_MASK;
    m_AvoidPointAllowed = 1;
    m_AvoidExcludeID = 0;
    m_Watcher1C8.Set(nullptr);
    m_Field1D0.z = 0.0f;
    m_Field1D0.y = 0.0f;
    m_Field1D0.x = 0.0f;
    m_Field1DC = 0;
    m_ZoneStatusFlags = 0;
    m_MaxEngineSpeed = 80.0f;
    m_MaxSpeedCoastDistance = 0.0f;
    m_CoastDistanceFrom300 = 0.0f;

    ObjRwFromWatchable(m_Owner->m_WatchablePtr)->GetType(m_OwnerType);

    m_Avoidance.AttachOwner(m_Owner);

    m_Avoidance.m_PhysSystemID = 0;
    m_CachedTargetPosition.z = 0.0f;
    m_CachedTargetPosition.y = 0.0f;
    m_CachedTargetPosition.x = 0.0f;
    m_ZoneProbePeriod = 1.0f;

    // Three phase offsets, rand() * (1/32768) (DAT_063997d0) * Period, rand() called in
    // this order.
    m_ZoneProbeTimer = (float)std::rand() * 3.0517578e-05f * m_ZoneProbePeriod;
    m_AvoidanceTickPeriod = 0.5f;
    m_AvoidanceTickTimer = (float)std::rand() * 3.0517578e-05f * m_AvoidanceTickPeriod;
    m_AvoidRecordPeriod = 0.1f;
    m_AvoidRecordTimer = (float)std::rand() * 3.0517578e-05f * m_AvoidRecordPeriod;

    m_BlendAvoidNudge = false;
    m_ZoneProperties = 0;
    m_NudgeObstacleFound = false;
    m_NudgeObstacleID = 0;
    m_LastAvoidPointKind = 0;
    m_BlendTimer = 0.0f;
    m_BlendEnabled = false;

    // Only an exact -1.0f (DAT_06399404) zeroes both distances; unordered goes on.
    float const speed = ObjRwFromWatchable(m_Owner->m_WatchablePtr)->GetSpeed(1.0f, IObject::THRUST_EQUIP_ENGINE);
    m_MaxEngineSpeed = speed;
    if (speed == -1.0f)
    {
        m_MaxSpeedCoastDistance = 0.0f;
        m_CoastDistanceFrom300 = 0.0f;
    }
    else
    {
        // 1000.0f is DAT_063a05b4.
        m_MaxSpeedCoastDistance = ObjRwFromWatchable(m_Owner->m_WatchablePtr)->GetDistanceTravelled(
            0.0f, speed, 1000.0f, IObject::THRUST_EQUIP_ENGINE);
        m_CoastDistanceFrom300 = ObjRwFromWatchable(m_Owner->m_WatchablePtr)->GetDistanceTravelled(
            0.0f, 300.0f, 1000.0f, IObject::THRUST_EQUIP_ENGINE);
    }

    m_BlendStart.x = 0.0f;
    m_BlendStart.y = 1.0f;
    m_BlendStart.z = 0.0f;
}

// FUN_062db7c0, thiscall. Sole caller is IBehaviorManager::ConnectObjectDB (FUN_062d2830).
void PathfindManager::SetObjectDB(IObjDB* objectDB)
{
    if (objectDB == nullptr)
    {
        m_Avoidance.m_PhysSystemID = 0;
        return;
    }

    // Retail runs the GetZoneDB()->GetId() pair twice and stores only the second result.
    // The zone database is the system's Universe::ISystem (the same chain
    // CheckLauncherLineOfFireCached walks).
    Universe::ISystem const* zoneDB = objectDB->GetZoneDB();
    (void)zoneDB->GetID();
    zoneDB = objectDB->GetZoneDB();
    m_Avoidance.m_PhysSystemID = zoneDB->GetID();
}

void PathfindManager::ClearUserZone()
{
    // FUN_062db820
    m_UserZoneActive = false;
}

void PathfindManager::SubmitUserZone(UserZone const& newZone)
{
    // FUN_062db800; the 0x58-byte zone is copied whole.
    m_UserZoneActive = true;
    m_Zone = newZone;
}

bool PathfindManager::GetUserZone(UserZone& outZone)
{
    // FUN_062c5ac0; OutZone is untouched when no zone is set.
    if (m_UserZoneActive)
    {
        outZone = m_Zone;
        return true;
    }
    return false;
}

void PathfindManager::SetAvoidanceAllowed(int value, unsigned int mask)
{
    // FUN_062dd3d0
    unsigned char const byte = (unsigned char)value;
    if ((mask & AVOIDANCE_POINT) != 0)
        m_AvoidPointAllowed = byte;
    unsigned int const bit0 = mask & AVOIDANCE_OBSTACLE_NUDGE;
    if (bit0 != 0)
        m_ObstacleNudgeAllowed = byte;
    if (byte != 0)
        return;

    // FUN_062e8ce0 on the owner's ThrustManager.
    if (bit0 != 0 && (m_AvoidRecordKind & AVOID_RECORD_NUDGE) != 0)
    {
        Vector zero;
        zero.x = 0.0f;
        zero.y = 0.0f;
        zero.z = 0.0f;
        m_Owner->m_Sys->m_Thrust.SetNudgeDirection(zero);
    }

    // Retail assigns the +0x214 record from a default-constructed temporary; field by field
    // that is the following (the temporary's watcher branches are never taken).
    m_AvoidRecordKind = AVOID_RECORD_NONE;
    m_AvoidObstacleWatcher.Set(nullptr);
    m_AvoidNudgeDirection.x = 0.0f;
    m_AvoidNudgeDirection.y = 0.0f;
    m_AvoidNudgeDirection.z = 0.0f;
    m_AvoidTargetPoint.x = 0.0f;
    m_AvoidTargetPoint.y = 0.0f;
    m_AvoidTargetPoint.z = 0.0f;
    m_AvoidPointContact = false;
    m_AvoidPointScale = 1.0f;
    m_AvoidRecordSource = 0;
}

void PathfindManager::Update(float dt)
{
    // FUN_062dd760. Clock sums stay on the x87 stack for the compare (double here); the
    // stored timers are floats.
    if ((m_OwnerType & OBJ_SHIP_MASK) == 0)
    {
        return;
    }

    // The behaviour index is read before the probe.
    int const behaviorIndex = m_Owner->m_CurrentBehaviorIndex;
    double const zoneClock = (double)dt + m_ZoneProbeTimer;
    float const zoneClockStored = (float)zoneClock;
    m_ZoneProbeTimer = zoneClockStored;
    if (zoneClock > m_ZoneProbePeriod)
    {
        // fmod of the stored (rounded) clock.
        m_ZoneProbeTimer = (float)std::fmod((double)zoneClockStored,
                                                (double)m_ZoneProbePeriod);

        // Zone properties of a 20.0f sphere around the owner.
        Vector const& position = ObjRwFromWatchable(m_Owner->m_WatchablePtr)->GetPosition();
        Universe::ISystem const* const system = m_Owner->m_ObjectDB->GetZoneDB();
        Geometry::Sphere probe;
        probe.center = position;
        probe.radius = 20.0f;
        unsigned const zoneProps = system->GetSphereProperties(&probe);

        m_ZoneProperties = (int)zoneProps;
        m_ZoneStatusFlags = 0;
        if ((zoneProps & 0x7000) != 0)
        {
            m_ZoneStatusFlags = 1;
        }
        if (m_Avoidance.m_HasContact == 1)
        {
            m_ZoneStatusFlags |= 8;
        }
    }

    // Behaviours 6, 8, 0x13 and none drop the obstacle state (FUN_062db780 inlined).
    if (behaviorIndex == BEHAVIOR_IDLE || behaviorIndex == BEHAVIOR_LAUNCH || behaviorIndex == BEHAVIOR_FREE_FLIGHT || behaviorIndex == -1)
    {
        m_Avoidance.ResetContact();
        m_Reaction.ResetState();
        return;
    }

    // m_AvoidRecordKind as it was before the refresh.
    int const previousRecord = m_AvoidRecordKind;
    double const recordClock = (double)dt + m_AvoidRecordTimer;
    float const recordClockStored = (float)recordClock;
    m_AvoidRecordTimer = recordClockStored;
    if (recordClock > m_AvoidRecordPeriod)
    {
        m_AvoidRecordTimer = (float)std::fmod((double)recordClockStored,
                                                (double)m_AvoidRecordPeriod);
        RefreshAvoidance();
    }

    // A live nudge record is blended into the ThrustManager (FUN_062e8e60) when m_BlendAvoidNudge
    // allows; one that has just ended hands it a zero vector (FUN_062e8ce0).
    if ((m_AvoidRecordKind & AVOID_RECORD_NUDGE) != 0)
    {
        if (m_BlendAvoidNudge)
        {
            m_Owner->m_Sys->m_Thrust.BlendNudgeDirection(m_AvoidNudgeDirection, dt);
        }
    }
    else if ((previousRecord & AVOID_RECORD_NUDGE) != 0)
    {
        Vector zero;
        zero.x = 0.0f;
        zero.y = 0.0f;
        zero.z = 0.0f;
        m_Owner->m_Sys->m_Thrust.SetNudgeDirection(zero);
    }

    if (m_ObstacleAvoidanceEnabled == 0 || m_AvoidPointAllowed == 0)
    {
        return;
    }

    UpdateHeadingBlend(dt);

    // The avoidance runs on its own clock and is handed its period as its Dt; the period
    // becomes 0.1f (DAT_0639d20c) while it is active or has a contact, 0.5f otherwise.
    double const avoidClock = (double)dt + m_AvoidanceTickTimer;
    float const avoidClockStored = (float)avoidClock;
    m_AvoidanceTickTimer = avoidClockStored;
    if (avoidClock > m_AvoidanceTickPeriod)
    {
        m_AvoidanceTickTimer = (float)std::fmod((double)avoidClockStored,
                                                (double)m_AvoidanceTickPeriod);
        m_Avoidance.Update(m_AvoidanceTickPeriod);
        if (m_Avoidance.m_Active != 0 || m_Avoidance.m_HasContact != 0)
        {
            m_AvoidanceTickPeriod = 0.1f;
        }
        else
        {
            m_AvoidanceTickPeriod = 0.5f;
        }
    }

    // Retail calls is_player and drops the result; no null test.
    (void)ObjRwFromWatchable(m_Owner->m_WatchablePtr)->IsPlayer();
}

void PathfindManager::RefreshAvoidance()
{
    // FUN_062dd580
    m_AvoidObstacleWatcher.Set(nullptr);
    m_AvoidRecordKind = AVOID_RECORD_NONE;
    m_AvoidTargetPoint.z = 0.0f;
    m_AvoidTargetPoint.y = 0.0f;
    m_AvoidTargetPoint.x = 0.0f;
    m_AvoidNudgeDirection.z = 0.0f;
    m_AvoidNudgeDirection.y = 0.0f;
    m_AvoidNudgeDirection.x = 0.0f;
    m_AvoidPointScale = 1.0f;
    m_AvoidRecordSource = 0;
    int kind;
    if (SelectAvoidancePoint(&m_AvoidTargetPoint, &m_AvoidPointScale, &kind) == 0)
    {
        // A point record.
        m_AvoidPointContact = m_Avoidance.m_HasContact;
        m_AvoidObstacleWatcher.Set(nullptr);
        m_AvoidRecordKind = AVOID_RECORD_POINT;
        m_AvoidRecordSource = kind;
        // Retail reads get_center_of_mass into a local that is never used.
        (void)ObjRwFromWatchable(m_Owner->m_WatchablePtr)->GetCenterOfMass();
        return;
    }

    // Only owner types in 0x130000 look for an obstacle to nudge around.
    if ((m_OwnerType & (OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_TRANSPORT)) == 0)
    {
        return;
    }
    IObjRW* obstacle = nullptr;
    Vector direction;
    if (SelectObstacleDirection(&direction, &obstacle, (unsigned)m_AvoidExcludeID) != 0)
    {
        return;
    }

    // Watch the obstacle (its Watchable at +8).
    m_AvoidObstacleWatcher.Set(obstacle != nullptr ? static_cast<CWatchable const*>(obstacle) : nullptr);
    m_AvoidRecordSource = 4;

    bool cruise = false;
    ObjRwFromWatchable(m_Owner->m_WatchablePtr)->IsCruiseActive(cruise);
    unsigned obstacleType = 0;
    if (m_AvoidObstacleWatcher.Target() != nullptr
        && WatchedObject(m_AvoidObstacleWatcher) != nullptr)
    {
        WatchedObject(m_AvoidObstacleWatcher)->GetType(obstacleType);
    }

    // Without blending the direction goes straight to the ThrustManager (FUN_062e8ce0).
    SystemManager* const sys = m_Owner->m_Sys;
    bool const blend = (!cruise || (obstacleType & OBJ_SHIP_MASK) != 0);
    m_BlendAvoidNudge = blend;
    if (!blend)
    {
        sys->m_Thrust.SetNudgeDirection(direction);
    }
    m_AvoidNudgeDirection = direction;
    m_AvoidRecordKind = AVOID_RECORD_NUDGE;
}

int PathfindManager::SelectAvoidancePoint(Vector* outPoint, float* outScale, int* outKind)
{
    // FUN_062dda10
    if (m_ObstacleAvoidanceEnabled == 0 || m_AvoidPointAllowed == 0)
    {
        return 2;
    }

    // The user-zone exit direction first.
    IObjRW* const ship = ObjRwFromWatchable(m_Owner->m_WatchablePtr);
    Vector exitDirection;
    if (GetUserZoneApproachDirection(&exitDirection) == 0)
    {
        // Kind 2: 100 units along the exit direction; *OutScale untouched. Retail calls
        // get_orientation, folded with get_transform.
        *outKind = 2;
        m_LastAvoidPointKind = 2;
        Transform const& xform = ship->GetTransform();
        Vector const reach{ exitDirection.x * 100.0f, exitDirection.y * 100.0f, exitDirection.z * 100.0f };
        *outPoint = Vector{ reach.x + xform.translation.x, reach.y + xform.translation.y,
                            reach.z + xform.translation.z };
        return 0;
    }

    if (m_Reaction.m_State != 3)
    {
        // Kind 3: 100 units along the reaction heading; x and y are summed unrounded, z is
        // rounded first.
        IObjRW* const self = ObjRwFromWatchable(m_Owner->m_WatchablePtr);
        Transform const& xform = self->GetTransform();
        double const reachX = static_cast<double>(m_Reaction.m_Heading.x) * 100.0f;
        double const reachY = static_cast<double>(m_Reaction.m_Heading.y) * 100.0f;
        float const reachZ = static_cast<float>(static_cast<double>(m_Reaction.m_Heading.z) * 100.0f);
        outPoint->x = static_cast<float>(reachX + xform.translation.x);
        outPoint->y = static_cast<float>(reachY + xform.translation.y);
        outPoint->z = reachZ + xform.translation.z;

        // FUN_062e5c00
        *outScale = static_cast<float>(EstimateTurnCircleApproachCost(self, *outPoint, 0.0f, 0.0f));

        // In a close encounter, a heading off the owner's forward by more than the 0.93f
        // (DAT_063a05d0) dot zeroes the scale.
        if (m_Reaction.m_CloseEncounter)
        {
            float const forwardX = -xform.rotation.e[0][2];
            double const dot = (static_cast<double>(-xform.rotation.e[2][2]) * m_Reaction.m_Heading.z
                                + static_cast<double>(-xform.rotation.e[1][2]) * m_Reaction.m_Heading.y)
                               + static_cast<double>(forwardX) * m_Reaction.m_Heading.x;
            if (dot < 0.93f)
            {
                *outScale = 0.0f;
            }
        }

        // A point within 1 of the world origin still answers 2 (unordered too).
        *outKind = 3;
        m_LastAvoidPointKind = 3;
        double const lengthSq = static_cast<double>(outPoint->x) * outPoint->x
                                + static_cast<double>(outPoint->y) * outPoint->y
                                + static_cast<double>(outPoint->z) * outPoint->z;
        if (!(lengthSq > 1.0))
        {
            return 2;
        }
        return 0;
    }

    // The avoidance point, unless its contact is the excluded m_AvoidExcludeID.
    Vector point;
    unsigned objectID;
    if (m_Avoidance.GetAvoidPoint(&point, &objectID) && objectID != (unsigned)m_AvoidExcludeID)
    {
        *outPoint = point;
        *outScale = m_Avoidance.GetCloseRateScale();
        *outKind = 1;
        m_LastAvoidPointKind = 1;
        return 0;
    }
    *outKind = 0;
    m_LastAvoidPointKind = 0;
    return 2;
}

int PathfindManager::SelectObstacleDirection(Vector* outDirection, IObjRW** outObstacle, unsigned excludeID)
{
    // FUN_062de050
    if (m_ObstacleAvoidanceEnabled == 0 || m_ObstacleNudgeAllowed == 0)
    {
        return 2;
    }

    // The closest obstacle first (FUN_062e7a30, type mask m_NudgeObstacleTypeMask).
    SystemManager* const sys = m_Owner->m_Sys;
    outDirection->z = 0.0f;
    outDirection->y = 0.0f;
    outDirection->x = 0.0f;
    m_NudgeObstacleFound = false;
    IObjInspect* const obstacle =
        sys->m_Timers.FindClosestObstacleToAvoid(excludeID, (unsigned)m_NudgeObstacleTypeMask);
    if (obstacle != nullptr)
    {
        // The shape-biased direction around it (FUN_062e55b0).
        Vector direction;
        *outDirection = *ComputeShapeBiasedAvoidDirection(&direction, &sys->m_SelfTarget, obstacle);
        *outObstacle = static_cast<IObjRW*>(obstacle);
        m_NudgeObstacleFound = true;
        m_NudgeObstacleID = (int)obstacle->GetID();
        return 0;
    }

    // Otherwise the avoidance direction and its contact, looked up by id.
    unsigned objectID = 0;
    if (!m_Avoidance.GetAvoidDirection(outDirection, &objectID))
        return 2;

    *outObstacle = m_Owner->m_ObjectDB->FindByID(&objectID);
    m_NudgeObstacleFound = true;
    m_NudgeObstacleID = (int)objectID;
    return 0;
}

// ============================================================================
// The AI proximity-volume probe family: FUN_062dbb90, FUN_062dba00, FUN_062db830,
// FUN_062ddcd0. The receiver is `*(IBehaviorManager+0x0c)`, the PathfindManager (both
// FUN_062ed780 call sites pass it). UserZone layout, as these bodies read it:
//   +0x008 bool   Active        -- probe disabled when clear
//   +0x00C int    Mode          -- 0 = point+radius sphere, 1 = oriented box,
//                                  2 = live-interface target, >=3 = inert
//   +0x010 int    Invert        -- dword, tested as a whole (not a byte)
//   +0x014 Vector TargetPoint   -- mode 0's target; mode 2 caches into it
//   +0x020 float  Radius        -- mode 0's sphere radius / distance bias
//   +0x024 Matrix boxRotation, +0x048 Vector BoxCenter, +0x054 Vector boxHalfExtent --
//                                  a 0x3C-byte oriented box in matrix-first order (not
//                                  VectorOps.h's OrientedBox, which puts Center first)
//   +0x060 Zone.targetKey       -- an object id; its address goes to IObjDB::FindByID
//   +0x1C0 IBehaviorManager* Owner
// FUN_06288800 (Vec3Sub) and FUN_0628b030 (Vec3Assign) are written out inline.
// ============================================================================

// FUN_062dbb90, cdecl (Out, M, Src). Rotates a world-space delta into the box's local frame
// via CI3DMathEngine::TransposeTransform (+0x38, stdcall), cached per call site in
// DAT_063FC994. The bounce through Scratch is retail's, so Out/Src aliasing is harmless.
// Also called directly by the zone shapes in Zone.cpp. Retail has no null guard.
void MathTransposeTransformVia3DMathEngine(Vector* out, Matrix const* m, Vector const* src)
{
    CI3DMathEngine* const engine = Acquire3DMathEngine();

    Vector scratch;
    engine->TransposeTransform(scratch, *m, *src);
    *out = scratch;
}

// FUN_062dba00, thiscall (Src, Dst), RET 8. The box is the 0x3C-byte block at UserZone+0x24
// (half extents at Box+0x30). Each axis with |Src| - HalfExtent >= 0 (equality included) is
// clamped to the face and latches "outside". A point strictly inside still has its nearest
// face axis (largest overshoot; ties resolve as in the chain below) snapped onto the surface,
// but returns false. So the result means "the input was outside", while Dst always lies on
// the surface; both callers rely on that. Also called by the zone box shape (Zone.cpp).
bool OrientedBoxDesc::ClampPointToBoxSurface(Vector const* src, Vector* dst) const
{
    float const* const extent = m_HalfExtent;
    float const* const in = reinterpret_cast<float const*>(src);
    float* const outAxis = reinterpret_cast<float*>(dst);

    float overshoot[3];
    bool wasOutside = false;

    for (int axis = 0; axis < 3; ++axis)
    {
        overshoot[axis] = std::fabs(in[axis]) - extent[axis];
        if (overshoot[axis] >= 0.0f)
        {
            outAxis[axis] = (float)_copysign(extent[axis], in[axis]);
            wasOutside = true;
        }
        else
        {
            outAxis[axis] = in[axis];
        }
    }

    if (wasOutside)
        return wasOutside;

    int nearestAxis = 2;
    if (overshoot[0] >= overshoot[1])
    {
        if (overshoot[0] >= overshoot[2])
            nearestAxis = 0;
    }
    else if (overshoot[1] >= overshoot[2])
    {
        nearestAxis = 1;
    }
    outAxis[nearestAxis] = (float)_copysign(extent[nearestAxis], in[nearestAxis]);

    return wasOutside;
}

// Both user-zone probes start by fetching the owner position (GetIfacePositionOrZero,
// FUN_062e60e0) on every mode. Mode 2 resolves Zone.targetKey through
// IBehaviorManager::ObjectDb->FindByID and takes the found object's position.

// FUN_062db830: is ProbePoint inside the volume? Retail is thiscall(This, ProbePoint, float*)
// with a float out-param it never touches; the dead argument is dropped.
//   * A disabled probe admits everything (retail, not a stub).
//   * Mode 0 / 2: sphere at TargetPoint (mode 2 does not write the cache); a missing
//     database or target returns false outright, ignoring Invert.
//   * Mode 1: oriented box; the squared distance to the clamped point is negated when the
//     point was not outside, and the point is inside iff that is < 0 (an interior point
//     still moves one axis, so the test is not degenerate).
//   * Mode >= 3: result stays false.
//   * Invert flips the result.
bool PathfindManager::UserZoneContainsPoint(Vector const* probePoint)
{
    if (!m_UserZoneActive)
        return true;

    Vector ownerPos;
    GetIfacePositionOrZero(&ownerPos, ObjRwFromWatchable(m_Owner->m_WatchablePtr));

    bool inside = false;

    // Set by mode 0 and mode 2; consumed by the shared sphere test.
    Vector sphereTarget;
    bool haveSphereTarget = false;

    if (m_Zone.mode == pub::AI::CSetZoneBehaviorParams::ZONE_SPHERE)
    {
        sphereTarget = m_Zone.targetPoint;
        haveSphereTarget = true;
    }
    else if (m_Zone.mode == pub::AI::CSetZoneBehaviorParams::ZONE_BOX)
    {
        OrientedBoxDesc const* const box = reinterpret_cast<OrientedBoxDesc const*>(&m_Zone.boxRotation);
        Vector const* const boxCenter = &m_Zone.boxCenter;

        Vector delta;
        delta.x = probePoint->x - boxCenter->x;
        delta.y = probePoint->y - boxCenter->y;
        delta.z = probePoint->z - boxCenter->z;

        Vector local;
        MathTransposeTransformVia3DMathEngine(&local, &m_Zone.boxRotation, &delta);

        Vector clamped;
        bool const wasOutside = box->ClampPointToBoxSurface(&local, &clamped);

        // The differences are rounded to float; the sum of squares stays unrounded.
        float const dx = local.x - clamped.x;
        float const dy = local.y - clamped.y;
        float const dz = local.z - clamped.z;
        double signedSq = ((double)dy * dy + (double)dz * dz) + (double)dx * dx;
        if (!wasOutside)
            signedSq = -signedSq;

        inside = (signedSq < 0.0f);
    }
    else if (m_Zone.mode == pub::AI::CSetZoneBehaviorParams::ZONE_OBJECT)
    {
        IObjDB* const objectDB = m_Owner->m_ObjectDB;
        if (objectDB == nullptr)
            return false;

        IObjRW* const found = objectDB->FindByID(&m_Zone.targetKey);
        if (found == nullptr)
            return false;

        sphereTarget = found->GetPosition();
        haveSphereTarget = true;
    }

    if (haveSphereTarget)
    {
        // Strict R^2 > DistSq, both unrounded; equality and unordered count as outside.
        double const dx = (double)ownerPos.x - sphereTarget.x;
        double const dy = (double)ownerPos.y - sphereTarget.y;
        double const dz = (double)ownerPos.z - sphereTarget.z;
        double const radius = m_Zone.radius;
        inside = (radius * radius > (dz * dz + dy * dy) + dx * dx);
    }

    if (m_Zone.invert != 0)
        return !inside;
    return inside;
}

// FUN_062ddcd0 (thunk 0x062de040), thiscall, RET 4. "How far am I from the volume": returns 0
// with a unit approach direction in *OutDir, or 2 ("not applicable") on every rejection.
//   * Disabled -> 2.
//   * Mode 0: gate = |OwnerPos - TargetPoint| - Radius, Dir = normalize(TargetPoint - OwnerPos).
//   * Mode 1: the owner's own position is clamped to the box (retail runs the chain twice with
//     identical inputs; computed once here); gate = sqrt of the signed squared distance when
//     it is > 0, else 0. Dir = normalize(BoxCenter - OwnerPos).
//   * Mode 2: refreshes (writes) TargetPoint from the live object, then as mode 0; a missing
//     database or target -> 2.
//   * Mode >= 3: the 0.0 gate fails both tests, so always 2; OutDir untouched.
//   * Gate: Invert == 0 needs gate > 0 and writes Dir; Invert != 0 needs gate < 0 and writes
//     -Dir.
// Callers: SelectAvoidancePoint, DodgeIdea, BreakAwayIdea, DodgeMissileIdea and
// TargetManager::UpdateAttackTargetOverride.
int PathfindManager::GetUserZoneApproachDirection(Vector* outDir)
{
    if (!m_UserZoneActive)
        return 2;

    Vector ownerPos;
    GetIfacePositionOrZero(&ownerPos, ObjRwFromWatchable(m_Owner->m_WatchablePtr));

    int const mode = m_Zone.mode;

    // The gate value lives on the x87 stack (double here) until the final compare.
    double gateValue = 0.0f;
    Vector dir;
    dir.x = 0.0f;
    dir.y = 0.0f;
    dir.z = 0.0f;

    if (mode == pub::AI::CSetZoneBehaviorParams::ZONE_OBJECT)
    {
        IObjDB* const objectDB = m_Owner->m_ObjectDB;
        if (objectDB == nullptr)
            return 2;

        IObjRW* const found = objectDB->FindByID(&m_Zone.targetKey);
        if (found == nullptr)
            return 2;

        m_Zone.targetPoint = found->GetPosition();
    }

    if (mode == pub::AI::CSetZoneBehaviorParams::ZONE_SPHERE || mode == pub::AI::CSetZoneBehaviorParams::ZONE_OBJECT)
    {
        Vector const* const target = &m_Zone.targetPoint;

        // The gate is left unrounded.
        float const bx = ownerPos.x - target->x;
        float const by = ownerPos.y - target->y;
        float const bz = ownerPos.z - target->z;
        float const radius = m_Zone.radius;
        gateValue = std::sqrt(((double)by * by + (double)bz * bz) + (double)bx * bx) - radius;

        // No zero-length guard, as in retail.
        dir.x = target->x - ownerPos.x;
        dir.y = target->y - ownerPos.y;
        dir.z = target->z - ownerPos.z;
        double const invLen = 1.0 / std::sqrt(((double)dir.z * dir.z + (double)dir.y * dir.y) + (double)dir.x * dir.x);
        dir.x = (float)(dir.x * invLen);
        dir.y = (float)(dir.y * invLen);
        dir.z = (float)(dir.z * invLen);
    }
    else if (mode == pub::AI::CSetZoneBehaviorParams::ZONE_BOX)
    {
        OrientedBoxDesc const* const box = reinterpret_cast<OrientedBoxDesc const*>(&m_Zone.boxRotation);
        Vector const* const boxCenter = &m_Zone.boxCenter;

        Vector delta;
        delta.x = ownerPos.x - boxCenter->x;
        delta.y = ownerPos.y - boxCenter->y;
        delta.z = ownerPos.z - boxCenter->z;

        Vector local;
        MathTransposeTransformVia3DMathEngine(&local, &m_Zone.boxRotation, &delta);

        Vector clamped;
        bool const wasOutside = box->ClampPointToBoxSurface(&local, &clamped);

        // Negated when the point was inside.
        float const dx = local.x - clamped.x;
        float const dy = local.y - clamped.y;
        float const dz = local.z - clamped.z;
        double signedSq = ((double)dy * dy + (double)dz * dz) + (double)dx * dx;
        if (!wasOutside)
            signedSq = -signedSq;

        // A NaN gate is rejected below either way. Retail evaluates the chain twice with
        // identical results; only the second run's sqrt, rounded to float, is kept.
        gateValue = (signedSq > 0.0f) ? (float)std::sqrt(signedSq) : 0.0f;

        // No zero-length guard, as in retail.
        dir.x = boxCenter->x - ownerPos.x;
        dir.y = boxCenter->y - ownerPos.y;
        dir.z = boxCenter->z - ownerPos.z;
        double const invLen = 1.0 / std::sqrt(((double)dir.x * dir.x + (double)dir.y * dir.y) + (double)dir.z * dir.z);
        dir.x = (float)(dir.x * invLen);
        dir.y = (float)(dir.y * invLen);
        dir.z = (float)(dir.z * invLen);
    }

    if (m_Zone.invert == 0)
    {
        if (!(gateValue > 0.0f))
            return 2;
        *outDir = dir;
        return 0;
    }

    if (!(gateValue < 0.0f))
        return 2;
    outDir->x = -dir.x;
    outDir->y = -dir.y;
    outDir->z = -dir.z;
    return 0;
}

