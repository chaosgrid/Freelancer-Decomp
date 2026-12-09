// AI obstacle avoidance: ObstacleAvoidance, the forward-raycast steering that PathfindManager
// embeds, and the obstacle-candidate and heading-blend helpers.
//
// See AISteer.h for the subsystem write-up.
//
// Retail: Common.dll.

#include "Common/AISteer.h"
#include "Common/Geometry.h"
#include "AISteerInternal.h"
#include "Port/BitCast.h"  // BitCast
#include "X86Math/X86Math.h"
#include "Common/Csys.h"          // Acquire3DMathEngine, Matrix
#include "Common/PhySys.h"        // PhySys::FindRayCollisions, RayHit, Quaternion
#include "Common/CmnMisc.h"          // FastInvSqrt, SUBOBJ_ID_NONE
#include "Common/Equip.h"
#include "Common/Object.h"       // CObject::CLASS_SHIP
#include "Behavior.h"      // Behavior_* helpers
#include "Common/SystemManager.h" // SystemManager, SystemManagerTimerTable
#include "Common/PathfindManager.h"      // PathfindManager (embeds ObstacleAvoidance at +0x268)
#include "Common/IObjDB.h"        // IObjDB
#include "Common/Spatial.h"       // ISpatialPartition, SpatialQueryResult (ClassifyShipObstaclePhase)
#include "Math/X87Trig.h"             // retail's inline FSIN / FCOS

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

using namespace CmnAiSteer;

// Helpers local to this file.
namespace
{
    // DAT_063fc9a0 / DAT_063fca14. A 25-dword all-zero .data table that FUN_062de490 shuffles
    // once and nothing ever reads; the only observable effect is the 50 rand() calls of the
    // first tick.
    unsigned g_AvoidIndexTable[25] = {};
    unsigned g_AvoidIndexTableShuffled = 0;

    // The solar object types ClassifyShipObstaclePhase scans as obstacles alongside the round
    // bodies (moon / planet / sun, scanned separately): the 0xfd58 filter mask of its
    // GetOwnScanList call and of the per-candidate re-test.
    unsigned const OBSTACLE_SOLAR_TYPE_MASK = OBJ_BLACKHOLE | OBJ_SATELLITE | OBJ_JUMP_GATE | OBJ_STATION |
                                            OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_WEAPONS_PLATFORM |
                                            OBJ_DESTROYABLE_DEPOT | OBJ_NON_TARGETABLE | OBJ_MISSION_SATELLITE;

    // DAT_063ec6a8, a writable .data float (2.0f), read once by FUN_062de490.
    float g_AvoidTurnGain = 2.0f;
} // namespace

// ============================================================================
// ObstacleAvoidance -- construction and owner bind (PathfindManager+0x268)
// ============================================================================

ObstacleAvoidance::ObstacleAvoidance()
{
    // Inlined into FUN_062db3b0; the 25 slots (0x1c bytes, from this+0x14) are built by the
    // vector constructor iterator, whose element ctor (0x062db770) only zeroes Timer.
    for (int index = 0; index < 25; ++index)
    {
        Slots[index].Timer = 0.0f;
    }
    CursorIndex = 0;
    ResetContact();
}

void ObstacleAvoidance::ResetContact()
{
    // FUN_062db780, ECX = this+0x2d4.
    Active = 0;
    HasContact = 0;
    ContactObjectID = 0;
    ContactCloseRate = 0.0f;
    ContactTimer = 0.0f;
}

void ObstacleAvoidance::AttachOwner(IBehaviorManager* newOwner)
{
    // FUN_062de220. Breadth takes SpanY on equal or unordered spans.
    Owner = newOwner;
    ElapsedTime = 0.0f;

    Vector minimum;
    Vector maximum;
    newOwner->OwnerObject()->GetArchetypeExtents(minimum, maximum);

    NoseDistance = -minimum.z;

    float const spanX = std::fabs(maximum.x - minimum.x);
    float const spanY = std::fabs(maximum.y - minimum.y);
    Breadth = (spanX > spanY) ? spanX : spanY;
}

float ObstacleAvoidance::GetCloseRateScale() const
{
    // FUN_062df2d0
    if (Active == 0)
    {
        return 1.0f;
    }
    // Retail tests both `W == 0` and `W - 8 == 0`.
    if (Owner->GetOwnerWatcher().Target() == nullptr || Owner->OwnerObject() == nullptr)
    {
        return 1.0f;
    }
    if (ContactCloseRate > 5.0) // double DAT_0639fa58
    {
        return 0.8f;
    }
    if (ContactCloseRate < 1.0)
    {
        return 0.4f;
    }
    // _CIpow with the double 2.0.
    double const excess = ((double)(ContactCloseRate) - 1.0) * 0.25;
    return (float)(std::pow(excess, 2.0) * 0.4f + 0.4f);
}

bool ObstacleAvoidance::GetAvoidDirection(Vector* outDirection, unsigned* outObjectID) const
{
    // FUN_062df360
    if (Active == 0)
    {
        return false;
    }
    *outDirection = AvoidDirection;
    *outObjectID = ContactObjectID;
    return true;
}

bool ObstacleAvoidance::GetAvoidPoint(Vector* outPoint, unsigned* outObjectID) const
{
    // FUN_062df3a0
    if (Active == 0)
    {
        return false;
    }
    *outPoint = AvoidPoint;
    *outObjectID = ContactObjectID;
    return true;
}

// Types and helpers local to this file.
namespace
{
    // The ship's frame for one tick of ObstacleAvoidance::Update.
    struct ProbeFrame
    {
        Vector Forward;         // the negated z column of the ship's rotation
        Vector Nose;            // NoseDistance along Forward from the ship's position
        Matrix Rotation;        // a copy of the ship's rotation
        float LookAhead;        // 50 * NoseDistance, at most 750
        CI3DMathEngine* Math;   // set by CastSpiralProbe
    };

    // What the forward probe found.
    enum ProbeResult
    {
        PROBE_CLEAR,          // no obstacle hit within the look-ahead
        PROBE_BLOCKED,        // an obstacle hit within the look-ahead
        PROBE_TARGET_FIRST,   // the steering target lies nearer than an obstacle hit
    };

    // Ages the slot timers and ContactTimer by dt and adds dt to ElapsedTime. The unrounded
    // difference is compared with 0 for each clamp.
    void AgeTimers(ObstacleAvoidance& avoidance, float dt)
    {
        for (int index = 0; index < 25; ++index)
        {
            ObstacleAvoidance::Slot& entry = avoidance.Slots[index];
            if (!(entry.Timer > 0.0f))
                continue;

            double const left = (double)(entry.Timer) - dt;
            entry.Timer = (float)(left);
            if (left < 0.0)
            {
                entry.Timer = 0.0f;
            }
        }

        avoidance.ElapsedTime = dt + avoidance.ElapsedTime;

        double const left = (double)(avoidance.ContactTimer) - dt;
        avoidance.ContactTimer = (float)(left);
        if (left < 0.0)
        {
            avoidance.ContactTimer = 0.0f;
        }
    }

    // Casts the forward probe: a ray from the nose to a point 900 ahead in ship space that
    // circles the nose axis at spiralAngle, with a radius of 900 / LookAhead * Breadth. Fetches
    // the math engine into the frame. Returns the number of hits (at most 8).
    int CastSpiralProbe(ObstacleAvoidance const& avoidance, ProbeFrame& frame, float spiralAngle,
                        PhySys::RayHit* hits)
    {
        // The radius stays unrounded.
        double const spiralRadius = 900.0f / (double)(frame.LookAhead) * avoidance.Breadth;
        Vector const probeLocal{ (float)(X87Cos((double)(spiralAngle)) * spiralRadius),
                                 (float)(X87Sin((double)(spiralAngle)) * spiralRadius),
                                 -900.0f };

        frame.Math = Acquire3DMathEngine();
        Vector probeOffset;
        frame.Math->TransformMatrix(probeOffset, frame.Rotation, probeLocal);
        Vector const probeEnd{ frame.Nose.x + probeOffset.x, frame.Nose.y + probeOffset.y,
                               frame.Nose.z + probeOffset.z };

        return PhySys::FindRayCollisions(avoidance.PhysSystemID, frame.Nose, probeEnd, hits, 8);
    }

    // One-time XOR shuffle of the all-zero, never-read table: 50 rand() calls on the first tick.
    void ShuffleIndexTableOnce()
    {
        if (g_AvoidIndexTableShuffled != 0)
            return;

        for (int round = 0; round < 25; ++round)
        {
            int const a = (std::rand() * 25) >> 15;
            int const b = (std::rand() * 25) >> 15;
            g_AvoidIndexTable[a] ^= g_AvoidIndexTable[b];
            g_AvoidIndexTable[b] ^= g_AvoidIndexTable[a];
            g_AvoidIndexTable[a] ^= g_AvoidIndexTable[b];
        }
        g_AvoidIndexTableShuffled = 1;
    }

    // Walks the probe hits. A hit counts when it is a satellite, gate, station, non-targetable,
    // mission satellite or capital, and not of the ship's own type. Every counted hit marks the
    // contact; one nearer than the look-ahead also records its point and normal. A steering
    // target nearer than a counted hit ends the walk with PROBE_TARGET_FIRST.
    ProbeResult ScanProbeHits(ObstacleAvoidance& avoidance, ProbeFrame const& frame,
                              PhySys::RayHit const* hits, int hitCount, unsigned ownType,
                              Vector const& target, bool haveTarget)
    {
        bool blocked = false;
        avoidance.HasContact = 0;
        for (int hitIndex = 0; hitIndex < hitCount; ++hitIndex)
        {
            PhySys::RayHit const& hit = hits[hitIndex];
            CObject* const hitObject = hit.Object;
            if (hitObject == nullptr)
            {
                continue;
            }
            if (!IsObjectClass(hitObject, CObject::CLASS_SIMPLE))
            {
                continue;
            }
            CSimple const* const hitSimple = static_cast<CSimple const*>(hitObject);
            unsigned const hitType = hitSimple->GetType();
            if ((hitType & (OBJ_SATELLITE | OBJ_JUMP_GATE | OBJ_STATION | OBJ_NON_TARGETABLE | OBJ_MISSION_SATELLITE | OBJ_CAPITAL)) == 0 || hitType == ownType)
            {
                continue;
            }

            Vector const& nose = frame.Nose;
            Vector const toHit{ hit.Point.x - nose.x, hit.Point.y - nose.y, hit.Point.z - nose.z };
            float const hitDistance = (float)(InlineFastLength(
                (double)(toHit.z) * toHit.z + (double)(toHit.y) * toHit.y
                + (double)(toHit.x) * toHit.x));

            if (haveTarget)
            {
                Vector const toTarget{ target.x - nose.x, target.y - nose.y, target.z - nose.z };
                double const targetDistance = InlineFastLength(
                    (double)(toTarget.z) * toTarget.z + (double)(toTarget.y) * toTarget.y
                    + (double)(toTarget.x) * toTarget.x);
                if (targetDistance < hitDistance)
                    return PROBE_TARGET_FIRST;
            }

            avoidance.HasContact = 1;
            avoidance.ContactObjectID = hitSimple->GetID();
            if (hitDistance < frame.LookAhead)
            {
                avoidance.ContactPoint = hit.Point;
                avoidance.ContactNormal = hit.Normal;
                blocked = true;
            }
        }
        return blocked ? PROBE_BLOCKED : PROBE_CLEAR;
    }

    // Turns forward by twice halfAngle about axis: a quaternion of halfAngle about the axis
    // scaled to unit length, applied through the math engine.
    Vector TurnAboutAxis(CI3DMathEngine* math, Vector const& axis, double halfAngle, Vector const& forward)
    {
        Quaternion turn;
        turn.w = X87CosF(halfAngle);
        float const axisScale = (float)(X87Sin(halfAngle) / std::sqrt(
            (double)(axis.z) * axis.z + (double)(axis.y) * axis.y
            + (double)(axis.x) * axis.x));
        turn.x = axis.x * axisScale;
        turn.y = axis.y * axisScale;
        turn.z = axis.z * axisScale;
        Matrix turnMatrix;
        math->QuaternionToMatrix(turnMatrix, turn);
        Vector heading;
        math->TransformMatrix(heading, turnMatrix, forward);
        return heading;
    }

    // No obstacle within the look-ahead. Only with ContactTimer below 0, which AgeTimers never
    // leaves, and a steering target that a ray from the nose hits on the way, Forward is turned
    // toward the target by (1 - dot) * g_AvoidTurnGain, or the target direction is taken when
    // the two are nearly parallel; AvoidDirection and an AvoidPoint 1000 along it are set and
    // Active is left as it is. Otherwise Active is cleared. The branch is kept although it is
    // never taken.
    void SteerTowardTarget(ObstacleAvoidance& avoidance, ProbeFrame const& frame, Vector const& target,
                           bool haveTarget)
    {
        if (!(avoidance.ContactTimer < 0.0f) || !haveTarget)
        {
            avoidance.Active = 0;
            return;
        }

        Vector const& nose = frame.Nose;
        PhySys::RayHit targetHit[1];
        if (PhySys::FindRayCollisions(avoidance.PhysSystemID, nose, target, targetHit, 1) <= 0)
        {
            avoidance.Active = 0;
            return;
        }

        Vector toTarget{ target.x - nose.x, target.y - nose.y, target.z - nose.z };
        double const invLength = 1.0f / std::sqrt((double)(toTarget.z) * toTarget.z
                                                  + (double)(toTarget.y) * toTarget.y
                                                  + (double)(toTarget.x) * toTarget.x);
        toTarget.x = (float)(toTarget.x * invLength);
        toTarget.y = (float)(toTarget.y * invLength);
        toTarget.z = (float)(toTarget.z * invLength);

        // Axis = Forward x ToTarget; Dot stays unrounded.
        Vector const& forward = frame.Forward;
        Vector const axis{
            (float)((double)(toTarget.z) * forward.y - (double)(forward.z) * toTarget.y),
            (float)((double)(forward.z) * toTarget.x - (double)(toTarget.z) * forward.x),
            (float)((double)(toTarget.y) * forward.x - (double)(forward.y) * toTarget.x) };
        double const dot = (double)(toTarget.z) * forward.z + (double)(forward.y) * toTarget.y
                           + (double)(forward.x) * toTarget.x;

        // Otherwise (unordered too) Forward is turned about Axis.
        Vector heading;
        if (std::fabs(dot) > 0.98)
        {
            heading = toTarget;
        }
        else
        {
            double const halfAngle = (1.0 - dot) * g_AvoidTurnGain * 0.5f;
            heading = TurnAboutAxis(frame.Math, axis, halfAngle, forward);
        }

        avoidance.AvoidDirection = heading;
        Vector const reach{ heading.x * 1000.0f, heading.y * 1000.0f, heading.z * 1000.0f };
        avoidance.AvoidPoint = Vector{ reach.x + nose.x, reach.y + nose.y, reach.z + nose.z };
    }

    // Picks the slot for a cone hit, walking (CursorIndex + K) % 25 for K = 0..24. An expired
    // slot is taken at once and CursorIndex becomes K, the step count, not the slot index.
    // Otherwise the lowest timer below 1e8 is tracked by K, and Slots[K] is taken, not the slot
    // it compared; with no timer below 1e8 the index is -1 (unreachable with the timers of 1
    // written by CastConeRays).
    ObstacleAvoidance::Slot* ChooseSlot(ObstacleAvoidance& avoidance)
    {
        float lowest = 100000000.0f;
        int lowestStep = -1;
        int cursor = avoidance.CursorIndex;
        for (int step = 0; step < 25; ++step, ++cursor)
        {
            ObstacleAvoidance::Slot& candidate = avoidance.Slots[cursor % 25];
            if (candidate.Timer <= 0.0f)
            {
                avoidance.CursorIndex = step;
                return &candidate;
            }
            if (lowest > candidate.Timer)
            {
                lowest = candidate.Timer;
                lowestStep = step;
            }
        }
        return avoidance.Slots + lowestStep;
    }

    // Casts three random rays from the nose into a cone of radius LookAhead * 0.5 at depth
    // LookAhead ahead. Every ray that hits stores the hit point and normal in the slot ChooseSlot
    // picks, with a timer of 1.
    void CastConeRays(ObstacleAvoidance& avoidance, ProbeFrame const& frame)
    {
        Vector const& nose = frame.Nose;
        float const coneRadius = (float)(frame.LookAhead * 0.5);
        float const coneDepth = -frame.LookAhead;
        for (int attempt = 3; attempt != 0; --attempt)
        {
            // The radius is rounded to float, the angle stays on the x87 stack.
            float const radius = (float)((double)(std::rand()) * 3.0517578125e-05f * coneRadius);
            double const angle = (double)(std::rand()) * 3.0517578125e-05f * 6.2831854820251465;
            Vector const coneLocal{ (float)(X87Cos(angle) * radius),
                                    (float)(X87Sin(angle) * radius), coneDepth };

            Vector coneOffset;
            frame.Math->TransformMatrix(coneOffset, frame.Rotation, coneLocal);
            Vector const coneEnd{ coneOffset.x + nose.x, coneOffset.y + nose.y, coneOffset.z + nose.z };
            Vector coneDirection{ coneEnd.x - nose.x, coneEnd.y - nose.y, coneEnd.z - nose.z };

            // Normalised and never read again.
            double const invConeLength = 1.0f / std::sqrt((double)(coneDirection.y) * coneDirection.y
                                                          + (double)(coneDirection.z) * coneDirection.z
                                                          + (double)(coneDirection.x) * coneDirection.x);
            coneDirection.x = (float)(coneDirection.x * invConeLength);
            coneDirection.y = (float)(coneDirection.y * invConeLength);
            coneDirection.z = (float)(coneDirection.z * invConeLength);

            PhySys::RayHit coneHit[1];
            if (PhySys::FindRayCollisions(avoidance.PhysSystemID, nose, coneEnd, coneHit, 1) <= 0)
            {
                continue;
            }

            // Never null here; the test is kept.
            ObstacleAvoidance::Slot* const chosen = ChooseSlot(avoidance);
            if (chosen != nullptr)
            {
                chosen->Point = coneHit[0].Point;
                chosen->Direction = coneHit[0].Normal;
                chosen->Timer = 1.0f;
            }
        }
    }

    // Steers along the escape direction of the active slots: sets AvoidDirection, ContactTimer
    // to 1 and the close rate (contact distance over the float speed, 0 at speeds up to 1).
    // Then Forward is turned toward the escape by (1 - dot) * 0.2, by 0 while the escape lies
    // ahead, unless the two are nearly parallel; AvoidDirection and an AvoidPoint
    // 10 * LookAhead along it are set.
    void SteerAlongEscape(ObstacleAvoidance& avoidance, ProbeFrame const& frame, Vector const& escape,
                          float speed)
    {
        Vector const& nose = frame.Nose;
        Vector const& forward = frame.Forward;

        avoidance.AvoidDirection = escape;
        avoidance.ContactTimer = 1.0f;

        Vector const toContact{ avoidance.ContactPoint.x - nose.x, avoidance.ContactPoint.y - nose.y,
                                avoidance.ContactPoint.z - nose.z };
        double const contactLengthSq = (double)(toContact.z) * toContact.z
                                       + (double)(toContact.y) * toContact.y
                                       + (double)(toContact.x) * toContact.x;
        if (speed > 1.0f)
        {
            avoidance.ContactCloseRate = (float)(InlineFastLength(contactLengthSq) / speed);
        }
        else
        {
            avoidance.ContactCloseRate = 0.0f;
        }

        // The unrounded |Dot| is tested against 0.999; the float image feeds the turn angle.
        Vector const& direction = avoidance.AvoidDirection;
        double const escapeDotExt = (double)(forward.z) * direction.z
                                    + (double)(forward.y) * direction.y
                                    + (double)(forward.x) * direction.x;
        float const escapeDot = (float)(escapeDotExt);
        Vector heading;
        if (std::fabs(escapeDotExt) <= 0.999)
        {
            Vector const axis{
                (float)((double)(forward.y) * direction.z - (double)(forward.z) * direction.y),
                (float)((double)(forward.z) * direction.x - (double)(forward.x) * direction.z),
                (float)((double)(forward.x) * direction.y - (double)(forward.y) * direction.x) };

            double turnAngle = (1.0 - escapeDot) * 0.2f;
            if (escapeDot > 0.0)
            {
                turnAngle = 0.0f;
            }
            double const halfAngle = turnAngle * 0.5f;
            heading = TurnAboutAxis(frame.Math, axis, halfAngle, forward);
        }
        else
        {
            heading = forward;
        }

        // x * LookAhead * 10 is rounded once, z * LookAhead before the * 10, and y stays
        // unrounded until the sum.
        avoidance.AvoidDirection = heading;
        float const reachX = (float)((double)(heading.x) * frame.LookAhead * 10.0f);
        double const reachY = (double)(heading.y) * frame.LookAhead * 10.0f;
        float const reachZScaled = (float)((double)(heading.z) * frame.LookAhead);
        avoidance.AvoidPoint = Vector{ reachX + nose.x,
                                       (float)(reachY + nose.y),
                                       (float)((double)(reachZScaled) * 10.0f + nose.z) };
    }
} // namespace

void ObstacleAvoidance::Update(float dt)
{
    // FUN_062de490. Values kept on the x87 stack are held in double; a float local is a float
    // store. The steps above are parts of it.

    // The watched object (0 when nothing is watched); it is dereferenced without a test.
    IObjRW* const ship = Owner->OwnerObject();

    AgeTimers(*this, dt);

    if (PhysSystemID == 0)
    {
        ResetContact();
        return;
    }

    // The fast speed is kept as a float for SteerAlongEscape; the unrounded length is compared
    // with 1.0f (unordered continues).
    Vector const velocity = ship->GetVelocity();
    double const speedExt = InlineFastLength((double)(velocity.x) * velocity.x
                                             + (double)(velocity.y) * velocity.y
                                             + (double)(velocity.z) * velocity.z);
    float const speed = (float)(speedExt);
    if (speedExt < 1.0)
    {
        ResetContact();
        return;
    }

    float const spiralAngle = (float)(
        std::fmod((double)(6.89f) * ElapsedTime, 6.2831854820251465));

    // Slot 4 (get_orientation) shares its body with get_transform.
    Transform const& shipXform = ship->GetTransform();

    ProbeFrame frame;
    frame.Forward = Vector{ -shipXform.rotation.e[0][2], -shipXform.rotation.e[1][2],
                            -shipXform.rotation.e[2][2] };

    // Each component a float.
    Vector const noseOffset{ frame.Forward.x * NoseDistance, frame.Forward.y * NoseDistance,
                             frame.Forward.z * NoseDistance };
    frame.Nose = Vector{ shipXform.translation.x + noseOffset.x, shipXform.translation.y + noseOffset.y,
                         shipXform.translation.z + noseOffset.z };

    frame.Rotation = shipXform.rotation;

    // The unrounded product is compared with 0; only "equal" bails.
    double const lookAheadExt = 50.0f * (double)(NoseDistance);
    frame.LookAhead = (float)(lookAheadExt);
    if (lookAheadExt == 0.0)
    {
        ResetContact();
        return;
    }

    if (frame.LookAhead > 750.0f)
    {
        frame.LookAhead = 750.0f;
    }

    PhySys::RayHit hits[8];
    int const hitCount = CastSpiralProbe(*this, frame, spiralAngle, hits);

    // Hits of the ship's own type are ignored. GetType stores 0 into ownType first on every
    // path, so the zero here changes nothing.
    unsigned ownType = 0;
    ship->GetType(ownType);

    ShuffleIndexTableOnce();

    // The steering target cached in the PathfindManager.
    Vector const target = Owner->GetPathfind()->CachedTargetPosition;
    bool const haveTarget = ((double)(target.z) * target.z + (double)(target.y) * target.y
                              + (double)(target.x) * target.x) > 1.0;

    ProbeResult const probe = ScanProbeHits(*this, frame, hits, hitCount, ownType, target, haveTarget);
    if (probe == PROBE_TARGET_FIRST)
    {
        ResetContact();
        return;
    }
    if (probe == PROBE_CLEAR)
    {
        SteerTowardTarget(*this, frame, target, haveTarget);
        return;
    }

    Active = 1;
    CastConeRays(*this, frame);

    Vector escape;
    if (!ObstacleAvoidanceAverageActiveDirection(Slots, shipXform, escape))
    {
        ResetContact();
        return;
    }

    SteerAlongEscape(*this, frame, escape, speed);
}

bool ObstacleAvoidanceAverageActiveDirection(ObstacleAvoidance::Slot const* slots,
                                              Transform const& ship,
                                              Vector& outDirection)
{
    // FUN_062de2a0
    Vector sum{ 0.0f, 0.0f, 0.0f };
    int count = 0;
    for (int index = 0; index < 25; ++index)
    {
        ObstacleAvoidance::Slot const& entry = slots[index];

        if (!(entry.Timer > 0.0f))
        {
            continue;
        }

        Vector away{ ship.translation.x - entry.Point.x, ship.translation.y - entry.Point.y,
                     ship.translation.z - entry.Point.z };

        double const invLength = 1.0f / std::sqrt((double)(away.z) * away.z
                                                  + (double)(away.y) * away.y
                                                  + (double)(away.x) * away.x);
        away.x = (float)(away.x * invLength);
        away.y = (float)(away.y * invLength);
        away.z = (float)(away.z * invLength);

        Vector const term{ (away.x + away.x) + entry.Direction.x, (away.y + away.y) + entry.Direction.y,
                           (away.z + away.z) + entry.Direction.z };
        ++count;
        sum.x = term.x + sum.x;
        sum.y = term.y + sum.y;
        sum.z = term.z + sum.z;
    }

    // No active slot: false, OutDirection untouched.
    if (count <= 0)
    {
        return false;
    }

    double const invCount = 1.0f / (double)(count);
    outDirection.x = (float)(sum.x * invCount);
    outDirection.y = (float)(sum.y * invCount);
    outDirection.z = (float)(sum.z * invCount);

    // Against double 1e-05 (DAT_0639f418); a short or unordered result is returned
    // un-normalised.
    double const lengthSq = (double)(outDirection.x) * outDirection.x
                            + (double)(outDirection.y) * outDirection.y
                            + (double)(outDirection.z) * outDirection.z;
    if (!(lengthSq > 1e-05))
    {
        return true;
    }

    double const invLength = 1.0f / std::sqrt(lengthSq);
    outDirection.x = (float)(invLength * outDirection.x);
    outDirection.y = (float)(invLength * outDirection.y);
    outDirection.z = (float)(invLength * outDirection.z);
    return true;
}

// ----------------------------------------------------------------------------
// Ship heading-blend classifier pair -- see AISteer.h for the field layout.
// ----------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // The ship's current Transform via m_OwnerWatcher's object, shared by ClassifyShipObstaclePhase
    // and UpdateShipHeadingBlend. Retail tests only the watched pointer for the -8 adjust
    // and then calls through the result unconditionally; there is no null return.
    Transform const* ResolveShipTransform(IBehaviorManager* owner)
    {
        IObjRW* const providerBase = owner->OwnerObject();
        // Retail calls slot 4 (get_orientation), folded with get_transform.
        return &providerBase->GetTransform();
    }
} // namespace

// FUN_062dc440, cdecl (Out, From, To, Angle). See AISteer.h for the algorithm and the
// shapes of the two math-engine calls. 0.999 is double DAT_0639fd40; Axis x and y stay
// unrounded, z is rounded to float. The math engine is used with no null test.
Vector RotateTowardBySlerp(Vector const& from, Vector const& to, float angle)
{
    double const dot = ((double)(from.x) * to.x + (double)(to.z) * from.z) +
                       (double)(from.y) * to.y;
    if (dot > 0.999)
        return to;

    double const axisX = (double)(from.y) * to.z - (double)(to.y) * from.z;
    double const axisY = (double)(to.x) * from.z - (double)(to.z) * from.x;
    float const axisZ = (float)((double)(to.y) * from.x - (double)(from.y) * to.x);
    double const halfAngle = (double)(angle) * 0.5f;
    double const axisLength = std::sqrt(((double)(axisZ) * axisZ + axisX * axisX) + axisY * axisY);
    float const sinOverLength = (float)(X87Sin(halfAngle) / axisLength);

    Quaternion quat;
    quat.w = X87CosF(halfAngle);
    quat.x = (float)(sinOverLength * axisX);
    quat.y = (float)(sinOverLength * axisY);
    quat.z = (float)((double)(axisZ) * sinOverLength);

    Matrix rotMatrix;
    Acquire3DMathEngine()->QuaternionToMatrix(rotMatrix, quat); // +0x54
    Vector result;
    Acquire3DMathEngine()->TransformMatrix(result,
                                           rotMatrix,
                                           from); // +0x2C
    return result;
}

// FUN_062dbfb0. See AISteer.h for the algorithm and field shapes.
// Helpers local to this file.
namespace
{
    // FUN_062dc3e0, cdecl, result left unrounded in ST0. Not the arithmetic of FUN_062df7f0
    // (1.5f*y - (0.5f*X*y)*(y*y)).
    double FastInvSqrtNewton(float x)
    {
        int bits = BitCast<int>(x);
        bits = 0x5f3759df - (bits >> 1);
        float const y = BitCast<float>(bits);
        return (1.5f - (((double)y * y) * x) * 0.5f) * y;
    }

    // The |V|^2 = (z*z + y*y) + x*x order NudgeObstaclePathPoint uses for every vector
    // it measures inline, left unrounded.
    double LenSqZyx(Vector const& v)
    {
        return ((double)v.z * v.z + (double)v.y * v.y) + (double)v.x * v.x;
    }
} // namespace

int NudgeObstaclePathPoint(ObstacleAvoidance::Slot const& candidate, Vector const& point,
                                       Transform const& obstacle, Vector* outPoint, bool extraCheck)
{
    Vector const midpoint = Add(candidate.Point, Scale(candidate.Direction, 0.5f));
    Vector const& obstaclePos = obstacle.translation; // Obstacle + 0x24

    // Scaled by the unrounded reciprocal of the FUN_06347e60 length.
    Vector dirToObstacle = Sub(obstaclePos, midpoint);
    {
        double const inv = 1.0 / LengthX87(dirToObstacle);
        dirToObstacle.x = (float)(dirToObstacle.x * inv);
        dirToObstacle.y = (float)(dirToObstacle.y * inv);
        dirToObstacle.z = (float)(dirToObstacle.z * inv);
    }

    // FUN_062e1330 with the candidate's capsule record.
    Vector hitPoint0;
    if (!RaySegmentCapsuleFirstHit(midpoint, dirToObstacle, candidate.Timer, candidate.Point, candidate.Direction, &hitPoint0))
        return 3;

    // The unrounded length is compared with 1.0f; FUN_062dc410 normalises by the float image.
    Vector obstacleDir = Sub(obstaclePos, midpoint);
    double const distToObstacle = std::sqrt(LenSqZyx(obstacleDir));
    if (distToObstacle < 1.0)
        return 1;
    obstacleDir /= (float)distToObstacle;

    Vector pointDir = Sub(point, midpoint);
    double const distPointToMid = std::sqrt(LenSqZyx(pointDir));
    if (distPointToMid < 1.0)
        return 1;
    pointDir /= (float)distPointToMid;

    // This length is never rounded to float.
    Vector obstacleToPointDir = Sub(point, obstaclePos);
    double const distPointToObstacle = std::sqrt(LenSqZyx(obstacleToPointDir));
    if (distPointToObstacle < 1.0)
        return 1;
    {
        double const inv = 1.0 / distPointToObstacle;
        obstacleToPointDir.x = (float)(obstacleToPointDir.x * inv);
        obstacleToPointDir.y = (float)(obstacleToPointDir.y * inv);
        obstacleToPointDir.z = (float)(obstacleToPointDir.z * inv);
    }

    double const alignDot = ((double)pointDir.z * obstacleDir.z + (double)pointDir.y * obstacleDir.y) +
                            (double)obstacleDir.x * pointDir.x;
    if (alignDot > 0.9f)
    {
        if (!extraCheck)
            return 1;
        // -column 2 of the obstacle's rotation (FUN_0628b030); NaN returns 1.
        Vector const negForward{ -obstacle.rotation.e[0][2], -obstacle.rotation.e[1][2], -obstacle.rotation.e[2][2] };
        double const facingDot = ((double)negForward.z * obstacleToPointDir.z + (double)negForward.y * obstacleToPointDir.y) +
                                 (double)negForward.x * obstacleToPointDir.x;
        if (!(facingDot < 0.85f))
            return 1;
    }

    // B's fast length runs on the unrounded B; A's on its float image, times 1.2f.
    float const lenSqA = (float)LenSqZyx(Sub(hitPoint0, midpoint));
    double const lenSqB = LenSqZyx(Sub(obstaclePos, midpoint));
    double const approxDistA = InlineFastLength((double)lenSqA) * 1.2f;
    double const approxDistB = InlineFastLength(lenSqB);
    if (approxDistA < approxDistB)
        return 2;

    // C is rounded to float; not-greater (and NaN) hands Point straight back.
    Vector const pointToObstacle = Sub(point, obstaclePos);
    float const lenSqC = (float)LenSqZyx(pointToObstacle);
    if (!(FastInvSqrtNewton(lenSqC) * lenSqC > 100.0f))
    {
        *outPoint = point;
        return 0;
    }

    // Swing ObstacleDir 0.3 rad toward PointDir and cast again, straight into OutPoint.
    Vector const rotatedDir = RotateTowardBySlerp(obstacleDir, pointDir, 0.3f);
    if (!RaySegmentCapsuleFirstHit(midpoint, rotatedDir, candidate.Timer, candidate.Point, candidate.Direction, outPoint))
        return 3;
    return 0;
}

// FUN_062dbbe0. A PathfindManager thiscall in retail whose `this` is never read, RET 8
// (Candidate, Slot).
bool ResolveObstacleCandidateSlot(IObjRW* candidate, ObstacleAvoidance::Slot& outSlot)
{
    IObjRW* const obj = candidate;

    // Retail calls slot +0x10, folded with get_transform.
    Transform const& candXform = obj->GetTransform();
    Vector minimum;
    Vector maximum;
    if (obj->GetArchetypeExtents(minimum, maximum) != 0)
    {
        // Sphere: Slot = {radius, centre, (0, 1, 0)}; a greater atmosphere range replaces
        // the radius.
        float radius = 0.0f;
        Vector centre;
        obj->GetPhysicalRadius(radius, centre);
        outSlot.Direction.x = 0.0f;
        outSlot.Direction.y = 1.0f;
        outSlot.Direction.z = 0.0f;
        outSlot.Point = centre;
        outSlot.Timer = radius;
        float range = 0.0f;
        obj->GetAtmosphereRange(range);
        if (range > radius)
            outSlot.Timer = range;
        return true;
    }

    Vector sum;
    sum.x = minimum.x + maximum.x;
    sum.y = minimum.y + maximum.y;
    sum.z = minimum.z + maximum.z;
    Vector localCentre;
    localCentre.x = sum.x * 0.5f;
    localCentre.y = sum.y * 0.5f;
    localCentre.z = sum.z * 0.5f;

    // The result is never read again (kept as retail).
    Vector worldCentre;
    Acquire3DMathEngine()->TransformXform(worldCentre, candXform, localCentre);

    // Ey and Ez are rounded to float, Ex stays unrounded.
    double const extentX = (double)(maximum.x) - minimum.x;
    float const extentY = (float)((double)(maximum.y) - minimum.y);
    float const extentZ = (float)((double)(maximum.z) - minimum.z);

    // The capsule runs along the strictly longest extent (X, then Y, else Z), starting at
    // Min on that axis and the centre on the other two; its radius is half the larger of
    // the other two extents (a tie takes the later-tested one).
    double across;
    if (extentX > extentY && extentX > extentZ)
    {
        outSlot.Point.x = minimum.x;
        outSlot.Point.y = localCentre.y;
        outSlot.Point.z = localCentre.z;
        outSlot.Direction.x = maximum.x - outSlot.Point.x;
        outSlot.Direction.y = localCentre.y - outSlot.Point.y;
        outSlot.Direction.z = localCentre.z - outSlot.Point.z;
        across = (extentY > extentZ) ? extentY : extentZ;
    }
    else if (extentY > extentX && extentY > extentZ)
    {
        outSlot.Point.x = localCentre.x;
        outSlot.Point.y = minimum.y;
        outSlot.Point.z = localCentre.z;
        outSlot.Direction.x = localCentre.x - outSlot.Point.x;
        outSlot.Direction.y = maximum.y - outSlot.Point.y;
        outSlot.Direction.z = localCentre.z - outSlot.Point.z;
        across = (extentX > extentZ) ? extentX : (double)(extentZ);
    }
    else
    {
        outSlot.Point.x = localCentre.x;
        outSlot.Point.y = localCentre.y;
        outSlot.Point.z = minimum.z;
        outSlot.Direction.x = localCentre.x - outSlot.Point.x;
        outSlot.Direction.y = localCentre.y - outSlot.Point.y;
        outSlot.Direction.z = maximum.z - outSlot.Point.z;
        across = (extentX > extentY) ? extentX : (double)(extentY);
    }

    outSlot.Timer = (float)(across * 0.5); // double DAT_0639df88

    Vector worldPoint;
    Acquire3DMathEngine()->TransformXform(worldPoint, candXform, outSlot.Point);
    outSlot.Point = worldPoint;
    Vector worldDir;
    Acquire3DMathEngine()->Rotate(worldDir, candXform, outSlot.Direction);
    outSlot.Direction = worldDir;
    return true;
}

// FUN_062dc840 (Owner at +0x1C0). Returns 4 for "no reaction", 0 after committing a reaction,
// or NudgeObstaclePathPoint's own non-zero result.
int PathfindManager::ClassifyObstaclePhase()
{
    m_Reaction.State = 3;
    m_Reaction.LastObstacleTag = 0;
    m_Reaction.Heading.z = 0.0f;
    m_Reaction.Heading.y = 0.0f;
    m_Reaction.Heading.x = 0.0f;
    m_Reaction.InReaction = false;
    m_Reaction.CloseEncounter = false;
    m_CachedObstacleID = 0;
    m_HasCachedObstacle = false;

    IBehaviorManager* const owner = this->m_Owner;
    Vector workingTarget = owner->GetPathfind()->CachedTargetPosition;
    m_TargetPosition = workingTarget;

    // Behaviour 10 never reacts.
    int const behaviorIndex = owner->GetCurrentBehaviorIndex();
    if (behaviorIndex == BEHAVIOR_FORMATION)
        return 4;

    int const lookaheadBehaviors[6] = { 1, 3, 5, 0xb, 0xd, 0x12 };
    bool flagA = false;
    for (int index = 0; index < 6; ++index)
    {
        if (lookaheadBehaviors[index] == behaviorIndex)
        {
            flagA = true;
            break;
        }
    }

    Transform const* const shipXform = ResolveShipTransform(owner);

    // No target (unordered keeps it): look 2000 ahead of the ship, or give up without FlagA.
    double const targetLenSq = ((double)(workingTarget.x) * workingTarget.x +
                                (double)(workingTarget.y) * workingTarget.y) +
                               (double)(workingTarget.z) * workingTarget.z;
    if (targetLenSq < 1.0)
    {
        if (!flagA)
        {
            m_BlendEnabled = false;
            return 4;
        }
        m_BlendEnabled = true;
        Vector const localAhead{ 0.0f, 0.0f, -2000.0f };
        Vector ahead;
        Acquire3DMathEngine()->TransformXform(ahead, *shipXform, localAhead);
        workingTarget = ahead;
    }
    else
    {
        m_BlendEnabled = true;
    }

    // 0.1 is double DAT_063a0460.
    float throttle = 1.0f;
    owner->OwnerObject()->GetThrottle(throttle);
    if ((double)(throttle) < 0.1)
        return 4;

    // The return value is ignored; only a null list returns 4.
    ScanList const* candidateList = nullptr;
    owner->GetSys()->Timers.GetOwnScanList(candidateList, OBSTACLE_SOLAR_TYPE_MASK);
    if (candidateList == nullptr)
        return 4;

    SpatialQueryResult nearby;
    nearby.Count = 0;
    nearby.Capacity = 0x800;
    ISpatialPartition* const bucket = owner->GetObjectDB()->GetBucket(7);
    if (bucket != nullptr)
    {
        Geometry::Sphere query;
        query.center = shipXform->translation;
        query.radius = 20000.0f;
        bucket->QuerySphere(&query, &nearby);
    }

    // Pass 0 walks the scan list (mask 0xfd58), pass 1 the sphere query (mask 7). A candidate
    // id missing from m_RecentObstacleIDs takes the next deflection slot, refilled by
    // FUN_062dbbe0.
    float bestDistance = 3.40282347e+38f; // 0x7f7fffff
    IObjRW* bestCandidate = nullptr;
    ObstacleAvoidance::Slot bestSlot{};   // read only after a candidate set it
    for (int pass = 0; pass < 2; ++pass)
    {
        unsigned const count = (pass == 0) ? (unsigned)candidateList->GetCount() : nearby.Count;
        for (unsigned index = 0; index < count; ++index)
        {
            IObjRW* candidate;
            unsigned typeMask;
            if (pass == 0)
            {
                candidate = WatchedObject(candidateList->GetEntries()[index]);
                typeMask = OBSTACLE_SOLAR_TYPE_MASK;
            }
            else
            {
                candidate = static_cast<IObjRW*>(nearby.Items[index]);
                typeMask = OBJ_MOON | OBJ_PLANET | OBJ_SUN;
            }

            unsigned type = 0;
            candidate->GetType(type);
            if ((type & typeMask) == 0)
                continue;
            bool const candidateClose = (type & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0;

            unsigned const candidateID = candidate->GetID();
            ObstacleAvoidance::Slot* slotPtr = nullptr;
            for (int cached = 0; cached < 8; ++cached)
            {
                if (m_RecentObstacleIDs[cached] == candidateID)
                {
                    slotPtr = &m_DeflectionSlots[cached];
                    break;
                }
            }
            if (slotPtr == nullptr)
            {
                int const next = ((int)m_NextDeflectionSlot + 1) % 8;   // signed remainder
                m_NextDeflectionSlot = (unsigned)next;
                slotPtr = &m_DeflectionSlots[next];
                ResolveObstacleCandidateSlot(candidate, *slotPtr);
            }

            // NaN passes both tests.
            if (slotPtr->Timer < 100.0f || slotPtr->Timer > 20000.0f)
                continue;

            double const scaled = (double)(slotPtr->Timer) * 0.15f;
            float const floor = (candidateClose && flagA) ? 750.0f : 250.0f;
            float const margin = ((double)(floor) > scaled) ? floor : (float)(scaled);

            // The running sum is not rounded in between.
            slotPtr->Timer = (float)(((double)(margin) + slotPtr->Timer) +
                                                (double)(m_CoastDistanceFrom300) * 0.5);

            // FUN_062e1410; the nearest slot midpoint to WorkingTarget wins.
            if (PointInCapsule(shipXform->translation, slotPtr->Timer, slotPtr->Point, slotPtr->Direction))
            {
                Vector mid;
                mid.x = slotPtr->Direction.x * 0.5f + slotPtr->Point.x;
                mid.y = slotPtr->Direction.y * 0.5f + slotPtr->Point.y;
                mid.z = slotPtr->Direction.z * 0.5f + slotPtr->Point.z;
                double const DX = (double)(mid.x) - workingTarget.x;
                double const DY = (double)(mid.y) - workingTarget.y;
                double const DZ = (double)(mid.z) - workingTarget.z;
                double const distance = InlineFastLength((DX * DX + DZ * DZ) + DY * DY);
                if (distance < (double)(bestDistance))
                {
                    bestDistance = (float)(distance);
                    bestSlot = *slotPtr;
                    bestCandidate = candidate;
                }
            }

            slotPtr->Timer = (float)((double)(slotPtr->Timer) - margin);
        }
    }

    if (bestCandidate == nullptr)
        return 4;

    // Behaviour 2: a winner sitting on the target (within 1.0) does not count; unordered
    // continues.
    if (behaviorIndex == BEHAVIOR_GOTO)
    {
        Vector const& winnerPos = bestCandidate->GetPosition();
        double const DX = (double)(winnerPos.x) - workingTarget.x;
        double const DY = (double)(winnerPos.y) - workingTarget.y;
        double const DZ = (double)(winnerPos.z) - workingTarget.z;
        double const distance = InlineFastLength((DX * DX + DZ * DZ) + DY * DY);
        if (distance <= 1.0)
            return 4;
    }

    m_CachedObstacleID = bestCandidate->GetID();
    m_HasCachedObstacle = true;
    unsigned winnerType = 0;
    bestCandidate->GetType(winnerType);
    bool const hasCloseFlags = (winnerType & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0;

    if (hasCloseFlags)
    {
        // The squared distance is rounded to float before the fast length.
        Vector const& winnerPos = bestCandidate->GetPosition();
        double const DX = (double)(winnerPos.x) - shipXform->translation.x;
        double const DY = (double)(winnerPos.y) - shipXform->translation.y;
        double const DZ = (double)(winnerPos.z) - shipXform->translation.z;
        float const lenSqF = (float)((DZ * DZ + DY * DY) + DX * DX);
        float range = 0.0f;
        bestCandidate->GetAtmosphereRange(range);
        if (InlineFastLength(lenSqF) <= (double)(range))
            m_Reaction.CloseEncounter = true;

        // With FlagA, a ship target farther than 500 replaces WorkingTarget.
        if (flagA)
        {
            IObjRW* target = nullptr;
            owner->OwnerObject()->GetTarget(target);
            if (target != nullptr)
            {
                Vector const& targetPos = target->GetPosition();
                double const TX = (double)(targetPos.x) - shipXform->translation.x;
                double const TY = (double)(targetPos.y) - shipXform->translation.y;
                double const TZ = (double)(targetPos.z) - shipXform->translation.z;
                if (InlineFastLength((TZ * TZ + TY * TY) + TX * TX) > 500.0)
                {
                    workingTarget = targetPos;
                }
                else
                {
                    // Within 500 (or unordered): head away from the slot midpoint. z is
                    // rounded and squared as z * float(z).
                    m_Reaction.ActiveSlot = bestSlot;
                    m_Reaction.State = 1;
                    m_Reaction.LastObstacleTag = bestCandidate->GetID();
                    m_Reaction.InReaction = true;
                    Vector mid;
                    mid.x = bestSlot.Direction.x * 0.5f + bestSlot.Point.x;
                    mid.y = bestSlot.Direction.y * 0.5f + bestSlot.Point.y;
                    mid.z = bestSlot.Direction.z * 0.5f + bestSlot.Point.z;
                    double const MX = (double)(mid.x) - shipXform->translation.x;
                    double const MY = (double)(mid.y) - shipXform->translation.y;
                    double const MZ = (double)(mid.z) - shipXform->translation.z;
                    float const mZf = (float)(MZ);
                    float const inv = (float)(1.0 / std::sqrt((MZ * mZf + MY * MY) + MX * MX));
                    m_Reaction.Heading.x = -(float)(MX * inv);
                    m_Reaction.Heading.y = -(float)(MY * inv);
                    m_Reaction.Heading.z = -(float)((double)(mZf) * inv);
                    return 0;
                }
            }
        }
    }

    // The shared commit (LAB_062dd273). The normalisation has no zero test; inReaction is
    // set when the heading is more than ~60 degrees off the ship's forward.
    auto commitReaction = [&](Vector const& outPoint) -> int
    {
        m_Reaction.ActiveSlot = bestSlot;
        m_Reaction.State = 0;
        m_Reaction.LastObstacleTag = bestCandidate->GetID();
        m_Reaction.InReaction = false;
        Vector& heading = m_Reaction.Heading;
        heading.x = outPoint.x - shipXform->translation.x;
        heading.y = outPoint.y - shipXform->translation.y;
        heading.z = outPoint.z - shipXform->translation.z;
        double const inv = 1.0 / std::sqrt(((double)(heading.x) * heading.x +
                                            (double)(heading.y) * heading.y) +
                                           (double)(heading.z) * heading.z);
        heading.x = (float)(inv * heading.x);
        heading.y = (float)(inv * heading.y);
        heading.z = (float)(inv * heading.z);
        Matrix const& rotation = shipXform->rotation;
        double const facing = (-(double)(rotation.e[2][2]) * heading.z +
                               -(double)(rotation.e[1][2]) * heading.y) +
                              -(double)(rotation.e[0][2]) * heading.x;
        if (facing < 0.5)
            m_Reaction.InReaction = true;
        return 0;
    };

    Vector outPoint;
    if (PointInCapsule(workingTarget, bestSlot.Timer, bestSlot.Point, bestSlot.Direction))
    {
        int const nudge = NudgeObstaclePathPoint(bestSlot, workingTarget, *shipXform, &outPoint,
                                                 m_Reaction.CloseEncounter);
        return nudge == 0 ? commitReaction(outPoint) : nudge;
    }

    if (hasCloseFlags)
    {
        // Ray from the ship toward WorkingTarget against the larger of radius and atmosphere
        // range plus 200 (FUN_062df830).
        float radius = 0.0f;
        Vector center;
        bestCandidate->GetPhysicalRadius(radius, center);
        float range = 0.0f;
        bestCandidate->GetAtmosphereRange(range);
        if (range > radius)
            radius = range;
        float const sphereRadius = (float)((double)(radius) + 200.0f);
        double const RX = (double)(workingTarget.x) - shipXform->translation.x;
        double const RY = (double)(workingTarget.y) - shipXform->translation.y;
        double const RZ = (double)(workingTarget.z) - shipXform->translation.z;
        float const rZf = (float)(RZ);
        float const inv = (float)(1.0 / std::sqrt((RZ * rZf + RY * RY) + RX * RX));
        Vector rayDir;
        rayDir.x = (float)(RX * inv);
        rayDir.y = (float)(RY * inv);
        rayDir.z = (float)((double)(rZf) * inv);
        if (!RaySphereIntersect(shipXform->translation, rayDir, center, sphereRadius, nullptr))
            return 4;
    }
    else
    {
        CObject const* const cobj = bestCandidate->Cobject();
        CObject* const exclude = ObjectCast<CSimple>(const_cast<CObject*>(cobj), CObject::CLASS_SIMPLE);
        PhySys::RayHit hit[1];
        if (PhySys::FindRayIntersect(exclude, shipXform->translation, workingTarget, hit, 1) == 0)
            return 4;
    }

    int const nudge = NudgeObstaclePathPoint(bestSlot, workingTarget, *shipXform, &outPoint, false);
    return nudge == 0 ? commitReaction(outPoint) : nudge;
}

// FUN_062dc590
void PathfindManager::UpdateHeadingBlend(float dt)
{
    // The ship transform is fetched before any branch.
    int const phase = ClassifyObstaclePhase();
    Transform const* const shipXform = ResolveShipTransform(m_Owner);

    Vector& heading = m_Reaction.Heading;
    float& timer = m_BlendTimer;

    if (phase == 0)
    {
        m_BlendStart = heading;
        timer = 4.0f;
        return;
    }

    if (phase != 1)
    {
        // The unrounded difference is compared; NaN continues.
        double const newTimer = (double)(timer) - dt;
        float const localTimer = (float)(newTimer);
        timer = localTimer;
        if (!(newTimer < 0.0) && m_BlendEnabled)
        {
            // x / y stay unrounded, z is rounded and squared as z * float(z).
            Vector const& targetPos = m_TargetPosition;
            double const DX = (double)(targetPos.x) - shipXform->translation.x;
            double const DY = (double)(targetPos.y) - shipXform->translation.y;
            double const DZ = (double)(targetPos.z) - shipXform->translation.z;
            float const dZf = (float)(DZ);
            float const inv = (float)(1.0 / std::sqrt((DZ * dZf + DX * DX) + DY * DY));
            Vector dir;
            dir.x = (float)(DX * inv);
            dir.y = (float)(DY * inv);
            dir.z = (float)((double)(dZf) * inv);

            // The unrounded Dot is compared; the float image feeds acos.
            double const dot = ((double)(dir.x) * m_BlendStart.x + (double)(dir.z) * m_BlendStart.z) +
                               (double)(dir.y) * m_BlendStart.y;
            float const dotF = (float)(dot);
            Vector newHeading;
            if (dot > 0.999)
            {
                newHeading = dir;
            }
            else
            {
                Vector axis;
                axis.x = (float)((double)(dir.z) * m_BlendStart.y - (double)(dir.y) * m_BlendStart.z);
                axis.y = (float)((double)(dir.x) * m_BlendStart.z - (double)(dir.z) * m_BlendStart.x);
                axis.z = (float)((double)(dir.y) * m_BlendStart.x - (double)(dir.x) * m_BlendStart.y);

                double const halfAngle = std::acos((double)(dotF)) *
                                         (((double)(4.0f) - localTimer) * 0.25f) * 0.5f;
                Quaternion quat;
                quat.w = X87CosF(halfAngle);

                // FUN_06288830 scales Axis by K (one float product per component).
                double const axisLength = std::sqrt(((double)(axis.z) * axis.z +
                                                     (double)(axis.x) * axis.x) +
                                                    (double)(axis.y) * axis.y);
                float const k = (float)(X87Sin(halfAngle) / axisLength);
                quat.x = axis.x * k;
                quat.y = axis.y * k;
                quat.z = axis.z * k;

                // The engine (DAT_063fc994) is created lazily with no null test.
                Matrix rotMatrix;
                Acquire3DMathEngine()->QuaternionToMatrix(rotMatrix, quat);
                Acquire3DMathEngine()->TransformMatrix(newHeading, rotMatrix, m_BlendStart);
            }

            m_Reaction.LastObstacleTag = 0;
            m_Reaction.InReaction = false;
            m_Reaction.State = 2;
            heading = newHeading;
            return;
        }
    }

    // Full reset: phase 1, timer expired, or blending disabled.
    timer = 0.0f;
    m_Reaction.LastObstacleTag = 0;
    m_Reaction.State = 3;
    heading = Vector{ 0.0f, 0.0f, 0.0f };
    m_Reaction.InReaction = false;
    m_Reaction.CloseEncounter = false;
}
