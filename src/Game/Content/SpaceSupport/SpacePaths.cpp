// Implementation of the path and route helpers declared in SpacePaths.h.
//
// Retail: Content.dll.

#include "SpacePaths.h"

#include "Bases/BaseDB.h"
#include "NPCs/ContentShipBase.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "DockQueues.h"           // GetSpaceMathEngine (DockLaunchQueue.h)
#include "Encounters/Formations.h"           // SetMatrixIdentity
#include "Missions/MissionObject.h"        // NNPathLeg, MissionDirectiveList
#include "Missions/MissionObjList.h"
#include "SpacePop.h"
#include "SpaceSupport.h"
#include "Universe/SystemInfo.h"
#include "Server/Pub.h"
#include "X86Math/X86Math.h"
#include "Port/BitCast.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

// Types and helpers local to this file.
namespace
{
    // A subtraction that rounds each difference to float in x, y, z order. Where the original
    // computes z first, the shared SubtractVectors (ContentInternal.h) is used.
    Vector Subtract(Vector const& a, Vector const& b)
    {
        Vector out;
        out.x = a.x - b.x;
        out.y = a.y - b.y;
        out.z = a.z - b.z;
        return out;
    }

    // z*z + y*y, then + x*x, in x87 precision.
    // Retail: 0x06f5f4f0
    double LengthSquaredZyx(Vector const& v)
    {
        return (static_cast<double>(v.z) * v.z + static_cast<double>(v.y) * v.y) +
               static_cast<double>(v.x) * v.x;
    }

    // The fast inverse square root's bit guess, taken from the value rounded to float.
    float SqrtGuess(double lengthSquared)
    {
        float const stored = (float)lengthSquared;
        int32_t const bits = 0x5f3759df - (BitCast<int32_t>(stored) >> 1);
        float const guess = BitCast<float>(bits);
        return guess;
    }

    // The cost form of GetRouteCost (three uses): ((lengthSquared / divisor) * (1.5 - y * y *
    // lengthSquared * 0.5)) * y.
    double FastLengthOver(double lengthSquared, float divisor)
    {
        float const guess = SqrtGuess(lengthSquared);
        double const step = 1.5 - ((double)guess * guess * lengthSquared) * 0.5;
        return ((lengthSquared / divisor) * step) * guess;
    }

    // The unit vectors (cos(i * pi / 8), 0, sin(i * pi / 8)) of PickPointsAround, built on its
    // first call.
    Vector g_RingDirections[16];
    bool g_RingDirectionsBuilt = false;

    // *out = the rings of the first lane of system that has a ring with
    // ringID; out is untouched when no lane has it. Each lane's ring vector is copied into a
    // local and the copy is searched.
    // Retail: 0x06f62750
    void GetLaneRingsOf(CSystemInfo* system, unsigned int ringID, std::vector<TradeLaneRing>* out)
    {
        std::vector<TradeLane>* lanes = system->GetTradeLanes();
        for (std::vector<TradeLane>::iterator lane = lanes->begin(); lane != lanes->end(); ++lane)
        {
            std::vector<TradeLaneRing> rings(lane->Rings);
            for (std::vector<TradeLaneRing>::iterator ring = rings.begin(); ring != rings.end();
                 ++ring)
            {
                if (ring->ObjectID == ringID)
                {
                    *out = rings;
                    return;
                }
            }
        }
    }

    // *out = the ring *ringID of its lane (untouched when not found).
    // Retail: 0x06f62880
    void FindRing(CSystemInfo* system, unsigned int const* ringID, TradeLaneRing* out)
    {
        std::vector<TradeLaneRing> rings;
        GetLaneRingsOf(system, *ringID, &rings);
        for (std::vector<TradeLaneRing>::iterator ring = rings.begin(); ring != rings.end(); ++ring)
        {
            if (ring->ObjectID == *ringID)
            {
                *out = *ring;
                return;
            }
        }
    }

    // The lane end ring (first or last ring of a lane) nearest to
    // position. First ring: (x*x + z*z) + y*y kept in x87 precision; last ring:
    // (z*z + y*y) + x*x stored as a float. A ring wins while no ring was taken (best -1) or
    // when strictly nearer.
    // Retail: 0x06f62290
    void FindNearestLaneEnd(TradeLaneRing* out, CSystemInfo* system, Vector const* position)
    {
        TradeLaneRing bestRing;
        bestRing.InitEmpty();
        float best = -1.0f;

        std::vector<TradeLane>* lanes = system->GetTradeLanes();
        for (std::vector<TradeLane>::iterator lane = lanes->begin(); lane != lanes->end(); ++lane)
        {
            TradeLaneRing const& first = lane->Rings.front();
            TradeLaneRing const& last = lane->Rings.back();

            double const dx = (double)first.Position.x - position->x;
            double const dy = (double)first.Position.y - position->y;
            double const dz = (double)first.Position.z - position->z;
            double const firstDistance = (dx * dx + dz * dz) + dy * dy;

            // The differences stay on the x87 stack; only the sum is stored as a float.
            double const lx = (double)last.Position.x - position->x;
            double const ly = (double)last.Position.y - position->y;
            double const lz = (double)last.Position.z - position->z;
            float const lastDistance = (float)((lz * lz + ly * ly) + lx * lx);

            if (best == -1.0f || firstDistance < best)
            {
                best = (float)firstDistance;
                bestRing = first;
            }
            if (lastDistance < best)
            {
                bestRing = last;
                best = lastDistance;
            }
        }
        *out = bestRing;
    }

    // Over every lane, the entry ring FindEntryRing(position, lane, no
    // target) gives; the one nearest to position ((z*z + x*x) + y*y) wins, first taken while
    // best is -1, then only when strictly nearer.
    // Retail: 0x06f62120
    void FindNearestRing(TradeLaneRing* out, CSystemInfo* system, Vector const* position)
    {
        TradeLaneRing bestRing;
        bestRing.InitEmpty();
        float best = -1.0f;

        std::vector<TradeLane>* lanes = system->GetTradeLanes();
        for (std::vector<TradeLane>::iterator lane = lanes->begin(); lane != lanes->end(); ++lane)
        {
            TradeLaneRing ring;
            FindEntryRing(&ring, position, &lane->Rings, nullptr);
            double const dx = (double)ring.Position.x - position->x;
            double const dy = (double)ring.Position.y - position->y;
            double const dz = (double)ring.Position.z - position->z;
            double const distance = (dz * dz + dx * dx) + dy * dy;
            if (best == -1.0f || distance < best)
            {
                best = (float)distance;
                bestRing = ring;
            }
        }
        *out = bestRing;
    }

    // The planner state of BuildNNPath.
    struct NNPathPlanner
    {
        // Candidate routes, each a chain of lane legs.
        std::list<std::list<NNPathLeg>> Routes;
        // The system's lanes as trade lane legs, dropped once a route ends on them.
        std::list<NNPathLeg> Lanes;
        float DirectCost = 0.0f;         // |from - to| / 300 (not read afterwards)
        Vector Start;                    // from
        Vector End;                      // to

        bool FindExitRing(CSystemInfo* system, TradeLaneRing const* startRing,
                          Vector const* target, TradeLaneRing* out);
        void PickBestRoute(CSystemInfo* system, TradeLaneRing* current);
        void RemoveLaneEndingAt(TradeLaneRing const* ring);
        void ExtendRoutes(TradeLaneRing const* current);
        void CopyRouteEndingAt(TradeLaneRing const* ring, std::list<NNPathLeg>* out,
                               bool erase);
        double GetRouteCost(CSystemInfo* system, std::list<NNPathLeg> const* legs);
    };

    // The end of startRing's lane to leave it by. The other end when startRing is one of
    // them, else the end nearer to target (the last ring on a tie). No lane: out gets id 0,
    // position 0 and reputation -1; false.
    // Retail: 0x06f5f760
    bool NNPathPlanner::FindExitRing(CSystemInfo* system, TradeLaneRing const* startRing,
                                      Vector const* target, TradeLaneRing* out)
    {
        std::vector<TradeLaneRing> rings;
        GetLaneRingsOf(system, startRing->ObjectID, &rings);
        if (rings.empty())
        {
            out->Position = {0.0f, 0.0f, 0.0f};
            out->Reputation = 0xffffffff;
            out->ObjectID = 0;
            return false;
        }

        TradeLaneRing const first = rings.front();
        TradeLaneRing const* chosen = &rings.back();
        if (first.ObjectID != startRing->ObjectID)
        {
            if (chosen->ObjectID == startRing->ObjectID)
            {
                chosen = &first;
            }
            else
            {
                // (z*z + y*y) + x*x of each end in x87 precision (only the last ring's dz is
                // stored as float); the last ring stays unless strictly farther (unordered
                // keeps it too).
                double const fx = (double)first.Position.x - target->x;
                double const fy = (double)first.Position.y - target->y;
                double const fz = (double)first.Position.z - target->z;
                double const lx = (double)chosen->Position.x - target->x;
                double const ly = (double)chosen->Position.y - target->y;
                float const lzStored = (float)(
                    (double)chosen->Position.z - target->z);
                double const firstDistance = (fz * fz + fy * fy) + fx * fx;
                double const lastDistance =
                    ((double)lzStored * lzStored + ly * ly) + lx * lx;
                if (lastDistance > firstDistance)
                    chosen = &first;
            }
        }
        *out = *chosen;
        return true;
    }

    // The route of least summed cost wins (first taken while best is negative); *current =
    // the ring its last leg ends on (FindRing). Per leg:
    // (|B - End|^2 + |B - Start|^2) + (|A - End|^2 + |A - Start|^2), summed as a float.
    // Retail: 0x06f5f5c0
    void NNPathPlanner::PickBestRoute(CSystemInfo* system, TradeLaneRing* current)
    {
        float best = -1.0f;
        for (std::list<std::list<NNPathLeg>>::iterator route = Routes.begin();
             route != Routes.end(); ++route)
        {
            float sum = 0.0f;
            for (std::list<NNPathLeg>::iterator leg = route->begin(); leg != route->end(); ++leg)
            {
                Vector const aStart = SubtractVectors(leg->PointA, Start);
                Vector const aEnd = Subtract(leg->PointA, End);
                Vector const bStart = Subtract(leg->PointB, Start);
                double const bx = (double)leg->PointB.x - End.x;
                double const by = (double)leg->PointB.y - End.y;
                double const bz = (double)leg->PointB.z - End.z;
                double const bEnd = (bz * bz + by * by) + bx * bx;
                double const p = bEnd + LengthSquaredZyx(bStart);
                double const q = LengthSquaredZyx(aEnd);
                double const r = LengthSquaredZyx(aStart);
                sum = (float)(p + (q + r) + sum);
            }
            if (sum < best || best < 0.0f)
            {
                best = sum;
                FindRing(system, &route->back().ObjectB, current);
            }
        }
    }

    // Erase the first lane leg whose ObjectB is *ring's id.
    // Retail: 0x06f5f570
    void NNPathPlanner::RemoveLaneEndingAt(TradeLaneRing const* ring)
    {
        for (std::list<NNPathLeg>::iterator lane = Lanes.begin(); lane != Lanes.end(); ++lane)
        {
            if (lane->ObjectB == ring->ObjectID)
            {
                Lanes.erase(lane);
                return;
            }
        }
    }

    // The route ending on *current (last leg's ObjectB) is
    // taken out of Routes (empty base when none); each lane with an end within 11000 of
    // current's position gives a new route = base + that lane, oriented away from current
    // (a lane whose far end is near is reversed: a trade lane leg, ends and rings swapped).
    // Retail: 0x06f5fb90
    void NNPathPlanner::ExtendRoutes(TradeLaneRing const* current)
    {
        std::list<NNPathLeg> base;
        for (std::list<std::list<NNPathLeg>>::iterator route = Routes.begin();
             route != Routes.end(); ++route)
        {
            if (route->back().ObjectB == current->ObjectID)
            {
                base = *route;
                Routes.erase(route);
                break;
            }
        }

        for (std::list<NNPathLeg>::iterator lane = Lanes.begin(); lane != Lanes.end(); ++lane)
        {
            // Skipped when greater (or unordered).
            Vector const toA = SubtractVectors(lane->PointA, current->Position);
            double const distanceA = ((double)toA.z * toA.z +
                                      (double)toA.y * toA.y) +
                                     (double)toA.x * toA.x;
            if (distanceA <= 1.21e8)
            {
                std::list<NNPathLeg> route(base);
                route.push_back(*lane);
                Routes.push_back(route);
                continue;
            }
            Vector const toB = SubtractVectors(lane->PointB, current->Position);
            double const distanceB = ((double)toB.z * toB.z +
                                      (double)toB.y * toB.y) +
                                     (double)toB.x * toB.x;
            if (!(distanceB <= 1.21e8))
                continue;

            std::list<NNPathLeg> route(base);
            NNPathLeg reversed;
            reversed.Kind = 0;
            reversed.PointA = lane->PointB;
            reversed.PointB = lane->PointA;
            reversed.ObjectA = lane->ObjectB;
            reversed.ObjectB = lane->ObjectA;
            route.push_back(reversed);
            Routes.push_back(route);
        }
    }

    // *out = the first route ending on *ring (unless out is
    // that route); with erase the route is dropped from Routes.
    // Retail: 0x06f5fe50
    void NNPathPlanner::CopyRouteEndingAt(TradeLaneRing const* ring, std::list<NNPathLeg>* out,
                                           bool erase)
    {
        for (std::list<std::list<NNPathLeg>>::iterator route = Routes.begin();
             route != Routes.end(); ++route)
        {
            if (route->back().ObjectB != ring->ObjectID)
                continue;
            if (out != &*route)
                *out = *route;
            if (erase)
                Routes.erase(route);
            return;
        }
    }

    // Travel time of legs. The first leg adds Start to its
    // entry ring (FindEntryRing on its lane towards End) at 300 per second; then each leg its
    // length, free flight at 300, lanes at 2500 (FastLengthOver).
    // Retail: 0x06f5f930
    double NNPathPlanner::GetRouteCost(CSystemInfo* system, std::list<NNPathLeg> const* legs)
    {
        float total = 0.0f;
        for (std::list<NNPathLeg>::const_iterator leg = legs->begin(); leg != legs->end(); ++leg)
        {
            if (leg == legs->begin())
            {
                std::vector<TradeLaneRing> rings;
                GetLaneRingsOf(system, leg->ObjectA, &rings);
                if (!rings.empty())
                {
                    TradeLaneRing entry;
                    FindEntryRing(&entry, &Start, &rings, &End);
                    Vector const toEntry = SubtractVectors(Start, entry.Position);
                    double const lengthSquared = LengthSquaredZyx(toEntry);
                    total = static_cast<float>(FastLengthOver(lengthSquared, 300.0f) + total);
                }
            }
            if (leg->Kind == NN_PATH_LEG_FLIGHT)
            {
                Vector const along = Subtract(leg->PointA, leg->PointB);
                total = static_cast<float>(FastLengthOver(LengthSquaredZyx(along), 300.0f) + total);
            }
            else
            {
                double const dx = static_cast<double>(leg->PointA.x) - leg->PointB.x;
                double const dy = static_cast<double>(leg->PointA.y) - leg->PointB.y;
                double const dz = static_cast<double>(leg->PointA.z) - leg->PointB.z;
                double const lengthSquared = (dz * dz + dy * dy) + dx * dx;
                total = static_cast<float>(FastLengthOver(lengthSquared, 2500.0f) + total);
            }
        }
        return total;
    }

    // NN_PATH_LEG_FLIGHT, ObjectA / ObjectB 0 (the points are the caller's).
    // Retail: 0x06f5ea20
    NNPathLeg MakeFreeLeg(Vector const& pointA, Vector const& pointB)
    {
        NNPathLeg leg;
        leg.Kind = NN_PATH_LEG_FLIGHT;
        leg.PointA = pointA;
        leg.PointB = pointB;
        leg.ObjectA = 0;
        leg.ObjectB = 0;
        return leg;
    }
} // namespace

// Retail: 0x06f5f510
double __cdecl FastLength(double lengthSquared)
{
    float const guess = SqrtGuess(lengthSquared);
    double const step = 1.5 - ((double)guess * guess * lengthSquared) * 0.5;
    return (step * guess) * lengthSquared;
}

// Retail: 0x06f60d60
void __cdecl RegisterGuidedShip(CContentNpcShip* ship)
{
    g_SpaceSupportGuidedShips.push_back(ship);
}

// The entry is nulled, not erased.
// Retail: 0x06f60da0
void __cdecl UnregisterGuidedShip(CContentNpcShip* ship)
{
    for (std::list<CContentNpcShip*>::iterator it = g_SpaceSupportGuidedShips.begin();
         it != g_SpaceSupportGuidedShips.end(); ++it)
    {
        if (*it == ship)
        {
            *it = nullptr;
            return;
        }
    }
}

// Retail: 0x06f60e10
bool __cdecl IsSegmentClear(Vector const* from, Vector const* to, CSystemInfo* system)
{
    if (SpacePopGetSolarDetection() == 0)
        return true;

    // The length from (x*x + z*z) + y*y; dx stays in x87 precision, dy / dz are floats.
    double const dx = (double)to->x - from->x;
    float const dy = to->y - from->y;
    float const dz = to->z - from->z;
    double const length = std::sqrt((dx * dx + (double)dz * dz) +
                                    (double)dy * dy);
    // (600 + 400) against length * 0.5: below it the radius is 2000, else length.
    float scanRadius = (float)length;
    if (length * 0.5 < 1000.0)
        scanRadius = 2000.0f;

    struct ScanCenter
    {
        Vector Position;
        unsigned int SystemID;
    } center;
    center.Position.x = (float)(dx * 0.5 + from->x);
    center.Position.y = (float)(dy * 0.5f + from->y);
    center.Position.z = (float)(dz * 0.5f + from->z);
    center.SystemID = system->GetSystemID();

    unsigned int objects[0x20];
    unsigned int count = 0;
    pub::System::ScanObjects(center.SystemID, objects, 0x20, center.Position, scanRadius,
                             OBJ_SOLAR_NO_WAYPOINT_MASK, count);
    for (unsigned int index = 0; index < count; ++index)
    {
        float radius = 0.0f;
        Vector objectCenter;
        pub::SpaceObj::GetRadius(objects[index], radius, objectCenter);
        unsigned int type = 0;
        pub::SpaceObj::GetType(objects[index], type);
        double reach = radius;
        if ((type & (OBJ_MOON | OBJ_PLANET)) != 0)
            reach = (200.0 + 400.0) + radius;
        float const reachSquared = (float)(reach * reach);
        Vector closest;
        // Blocked when the distance is below the reach.
        if (DistanceSquaredToSegment(&objectCenter, from, to, &closest) < reachSquared)
            return false;
    }
    return true;
}

// Retail: 0x06f60fc0
bool __cdecl FindObstacleCenter(unsigned int systemID, Vector center, float range,
                                Vector* outCenter)
{
    unsigned int objects[0x20];
    unsigned int count = 0;
    float const scanRadius = (float)(((400.0 + 600.0) + range) * 0.5);
    pub::System::ScanObjects(systemID, objects, 0x20, center, scanRadius, OBJ_SOLAR_NO_WAYPOINT_MASK, count);

    Vector obstacles[0x20];
    int obstacleCount = 0;
    float const halfRange = (float)(range * 0.5);
    for (unsigned int index = 0; index < count; ++index)
    {
        float radius = 0.0f;
        Vector objectCenter;
        pub::SpaceObj::GetRadius(objects[index], radius, objectCenter);
        unsigned int type = 0;
        pub::SpaceObj::GetType(objects[index], type);
        double reach = radius;
        if ((type & (OBJ_MOON | OBJ_PLANET)) != 0)
            reach = 400.0 + radius;
        float const limit = (float)(halfRange + reach);

        double const dx = (double)center.x - objectCenter.x;
        double const dy = (double)center.y - objectCenter.y;
        double const dz = (double)center.z - objectCenter.z;
        double const distanceSquared = (dz * dz + dy * dy) + dx * dx;
        if ((double)limit * limit > distanceSquared)
        {
            obstacles[obstacleCount] = objectCenter;
            ++obstacleCount;
        }
    }

    *outCenter = {0.0f, 0.0f, 0.0f};
    if (obstacleCount <= 0)
        return obstacleCount > 0;

    float const inverse = (float)(1.0 / obstacleCount);
    double sumX = 0.0;
    double sumY = 0.0;
    double sumZ = 0.0;
    for (int index = 0; index < obstacleCount; ++index)
    {
        float const partY = inverse * obstacles[index].y;
        float const partZ = inverse * obstacles[index].z;
        sumX += (double)inverse * obstacles[index].x;
        sumY += partY;
        sumZ += partZ;
    }
    outCenter->x = (float)sumX;
    outCenter->z = (float)sumZ;
    outCenter->y = (float)sumY;
    return obstacleCount > 0;
}

// The table is built on the first call.
// Retail: 0x06f61430
void __cdecl PickPointsAround(Vector const* center, float const* minRange, float maxRange,
                              Vector* outPoints)
{
    if (!g_RingDirectionsBuilt)
    {
        for (int index = 0; index < 16; ++index)
        {
            double const angle = (double)index * 0.3926990926265717;
            g_RingDirections[index] = {(float)std::cos(angle), 0.0f,
                                      (float)std::sin(angle)};
        }
        g_RingDirectionsBuilt = true;
    }

    for (int index = 0; index < 16; ++index)
    {
        float const low = *minRange;
        double const range = (double)rand() * 3.0517578125e-05 *
                             ((double)maxRange - low) + low;
        float const offsetY = (float)(range * g_RingDirections[index].y);
        float const offsetZ = (float)(range * g_RingDirections[index].z);
        outPoints[index].x = (float)(range * g_RingDirections[index].x + center->x);
        outPoints[index].y = offsetY + center->y;
        outPoints[index].z = offsetZ + center->z;
    }
}

// Retail: 0x06f62440
void __cdecl FindEntryRing(TradeLaneRing* out, Vector const* position,
                           std::vector<TradeLaneRing> const* rings, Vector const* target)
{
    TradeLaneRing nearest;
    nearest.InitEmpty();
    float nearestDistance = -1.0f;
    TradeLaneRing crossing;
    crossing.InitEmpty();
    float crossingDistance = -1.0f;

    for (std::vector<TradeLaneRing>::const_iterator ring = rings->begin(); ring != rings->end();
         ++ring)
    {
        Vector const diff = Subtract(ring->Position, *position);
        double const wideDistance = LengthSquaredZyx(diff);
        float const distance = (float)wideDistance;
        // The unrounded value is compared; the float is stored.
        if (wideDistance < nearestDistance || nearestDistance == -1.0f)
        {
            nearest = *ring;
            nearestDistance = distance;
        }
        if (target == nullptr)
            continue;

        // The ring's -z axis through its rotation, normalised with 1 / sqrt((x*x + y*y) + z*z).
        Vector const back = {0.0f, 0.0f, -1.0f};
        Vector axis;
        GetSpaceMathEngine()->TransformMatrix(axis, ring->Placement.rotation, back);
        double const inverse = 1.0 / std::sqrt(((double)axis.x * axis.x +
                                                (double)axis.y * axis.y) +
                                               (double)axis.z * axis.z);
        double const nx = axis.x * inverse;
        double const ny = inverse * axis.y;
        double const nz = inverse * axis.z;
        // The plane's offset, then the signed distances of target and position; the ring
        // counts when their product is below 0 (the ring plane lies between them).
        double const offset = -((ring->Position.z * nz + ring->Position.x * nx) +
                                ring->Position.y * ny);
        double const targetSide = ((nz * target->z + ny * target->y) + nx * target->x) + offset;
        double const positionSide =
            ((nz * position->z + ny * position->y) + nx * position->x) + offset;
        if (!(targetSide * positionSide < 0.0))
            continue;
        if (distance < crossingDistance || crossingDistance == -1.0f)
        {
            crossing = *ring;
            crossingDistance = distance;
        }
    }

    // The crossing ring replaces the nearest one when a target was given
    // and its id is set.
    if (target != nullptr && (crossing.ObjectID & ID_VALUE_MASK) != 0)
        nearest = crossing;
    *out = nearest;
}

// The base record is not null-tested.
// Retail: 0x06f6cb60
bool __cdecl IsBaseOfAffiliation(int const* reputation, unsigned int const* baseID)
{
    unsigned int affiliation = 0;
    pub::Reputation::GetAffiliation(*reputation, affiliation);
    CContentBase* base = FindContentBaseInfo(baseID);
    return base->FindFaction(affiliation) != nullptr;
}

// Retail: 0x06f5ea40
bool __cdecl BuildNNPath(CSystemInfo* system, Vector const* from, Vector const* to,
                         std::list<NNPathLeg>* legs, int flags, float const* range,
                         int unused7)
{
    (void)flags;
    (void)unused7;
    bool result = true;

    // The lane end nearest to the destination.
    TradeLaneRing endRing;
    FindNearestLaneEnd(&endRing, system, to);

    NNPathPlanner planner;
    planner.Start = *from;
    planner.End = *to;
    planner.DirectCost = (float)(
        FastLength(LengthSquaredZyx(SubtractVectors(*from, *to))) / 300.0f);

    // Every lane as a trade lane leg between its end rings.
    std::vector<TradeLane>* lanes = system->GetTradeLanes();
    for (std::vector<TradeLane>::iterator lane = lanes->begin(); lane != lanes->end(); ++lane)
    {
        NNPathLeg leg = MakeFreeLeg(lane->StartPosition, lane->EndPosition);
        leg.Kind = NN_PATH_LEG_TRADE_LANE;
        leg.ObjectA = lane->Rings.empty() ? 0 : lane->Rings.front().ObjectID;
        leg.ObjectB = lane->Rings.empty() ? 0 : lane->Rings.back().ObjectID;
        planner.Lanes.push_back(leg);
    }

    if (planner.Routes.empty())
    {
        // The ring nearest to the start and the end of its lane to leave by.
        TradeLaneRing startRing;
        FindNearestRing(&startRing, system, &planner.Start);
        TradeLaneRing exitRing;
        exitRing.InitEmpty();
        if (!planner.FindExitRing(system, &startRing, &planner.End, &exitRing))
        {
            // No lane: straight to the destination; no path unless range^2 < distance^2.
            legs->clear();
            Vector const diff = SubtractVectors(*from, *to);
            double const distanceSquared = LengthSquaredZyx(diff);
            double const rangeValue = *range;
            if (!(rangeValue * rangeValue < distanceSquared))
                return false;
            legs->push_back(MakeFreeLeg(*from, *to));
            return result;
        }

        // The start lane (the one the exit ring belongs to) becomes the
        // first route, oriented towards the exit; entryPoint is where that lane is joined.
        // The original leaves entryPoint unset when no lane matches (which cannot happen: the
        // exit ring is a lane end); here it starts at 0.
        Vector entryPoint;
        entryPoint = {0.0f, 0.0f, 0.0f};
        for (std::list<NNPathLeg>::iterator lane = planner.Lanes.begin();
             lane != planner.Lanes.end(); ++lane)
        {
            if (exitRing.ObjectID == lane->ObjectA)
            {
                entryPoint = lane->PointB;
                std::list<NNPathLeg> route;
                NNPathLeg reversed = MakeFreeLeg(lane->PointB, lane->PointA);
                reversed.Kind = 0;
                reversed.ObjectA = lane->ObjectB;
                reversed.ObjectB = lane->ObjectA;
                route.push_back(reversed);
                planner.Routes.push_back(route);
                planner.Lanes.erase(lane);
                break;
            }
            if (exitRing.ObjectID != lane->ObjectB)
                continue;

            entryPoint = lane->PointA;
            std::list<NNPathLeg> route;
            route.push_back(*lane);
            planner.Routes.push_back(route);
            planner.Lanes.erase(lane);
            break;
        }

        // Every lane with an end within 11000 of entryPoint starts a route too, oriented away
        // from it.
        std::list<NNPathLeg>::iterator lane = planner.Lanes.begin();
        while (lane != planner.Lanes.end())
        {
            if (LengthSquaredZyx(SubtractVectors(entryPoint, lane->PointA)) < 1.21e8)
            {
                std::list<NNPathLeg> route;
                route.push_back(*lane);
                planner.Routes.push_back(route);
                lane = planner.Lanes.erase(lane);
                continue;
            }
            if (LengthSquaredZyx(SubtractVectors(entryPoint, lane->PointB)) < 1.21e8)
            {
                std::list<NNPathLeg> route;
                NNPathLeg reversed = MakeFreeLeg(lane->PointB, lane->PointA);
                reversed.Kind = 0;
                reversed.ObjectA = lane->ObjectB;
                reversed.ObjectB = lane->ObjectA;
                route.push_back(reversed);
                planner.Routes.push_back(route);
                lane = planner.Lanes.erase(lane);
                continue;
            }
            ++lane;
        }
    }

    // The ring the best route ends on; its lane leg leaves the pool. The
    // ring starts as id 0 with the identity transform; the original leaves its position
    // unset, here it is zeroed.
    TradeLaneRing current;
    current.InitEmpty();
    planner.PickBestRoute(system, &current);
    for (std::list<NNPathLeg>::iterator lane = planner.Lanes.begin();
         lane != planner.Lanes.end(); ++lane)
    {
        if (lane->ObjectB == current.ObjectID)
        {
            planner.Lanes.erase(lane);
            break;
        }
    }

    // Extend until the destination's lane end is reached, the routes run out, or the current
    // ring is within 11000 of that end (<= counts).
    Vector toEnd = SubtractVectors(current.Position, endRing.Position);
    bool close = LengthSquaredZyx(toEnd) <= 1.21e8;
    while (current.ObjectID != endRing.ObjectID && !planner.Routes.empty() && !close)
    {
        planner.ExtendRoutes(&current);
        planner.PickBestRoute(system, &current);
        planner.RemoveLaneEndingAt(&current);
        toEnd = SubtractVectors(current.Position, endRing.Position);
        close = LengthSquaredZyx(toEnd) <= 1.21e8;
    }

    // The chosen route, then free flight from its last ring.
    planner.CopyRouteEndingAt(&current, legs, false);
    legs->push_back(MakeFreeLeg(current.Position, *to));

    // The lanes must beat flying straight (the route stays unless cost > direct; unordered
    // keeps it too).
    float const cost = (float)planner.GetRouteCost(system, legs);
    double const direct = FastLength(LengthSquaredZyx(SubtractVectors(*from, *to))) / 300.0f;
    if (cost > direct)
    {
        // Straight flight, unless the destination is within *range (no path unless
        // range^2 < distance^2).
        legs->clear();
        double const distanceSquared = LengthSquaredZyx(SubtractVectors(*from, *to));
        double const rangeValue = *range;
        if (!(rangeValue * rangeValue < distanceSquared))
            return false;
        legs->push_back(MakeFreeLeg(*from, *to));
        return result;
    }

    // The first lane is joined at its ring nearest to from that lies
    // between from and the lane's far end; a lane joined at its exit is dropped (and an
    // emptied path becomes the straight flight).
    std::list<NNPathLeg>::iterator first = legs->begin();
    if (first != legs->end())
    {
        std::vector<TradeLaneRing> rings;
        GetLaneRingsOf(system, first->ObjectA, &rings);
        TradeLaneRing entry;
        FindEntryRing(&entry, from, &rings, &first->PointB);
        first->ObjectA = entry.ObjectID;
        first->PointA = entry.Position;
        if (first->ObjectA == first->ObjectB)
        {
            legs->pop_front();
            if (legs->empty())
                legs->push_back(MakeFreeLeg(*from, *to));
        }
    }
    return result;
}

// Per leg a dock (lane) or goto (free flight) directive from the factory, its setter,
// Op.Priority = 1, then appended with an AddRef; the holder releases its own reference at the
// end of the branch. The original returns the leg count; no caller reads it.
// Retail: 0x06f60020
void __cdecl BuildPathDirectives(CSystemInfo* system, Vector const* from, Vector const* to,
                                 std::list<CObjListDirective*>* directives, int flags,
                                 float const* range)
{
    std::list<NNPathLeg> legs;
    BuildNNPath(system, from, to, &legs, flags, range, 0);
    for (std::list<NNPathLeg>::iterator leg = legs.begin(); leg != legs.end(); ++leg)
    {
        if (leg->Kind == NN_PATH_LEG_TRADE_LANE)
        {
            RefHandle<CObjListDirective> directive;
            CreateObjListDirective(OBJLIST_DOCK, &directive.Pointer);
            CObjListDock* dock = static_cast<CObjListDock*>(directive.Pointer);
            dock->SetTarget(&leg->ObjectA, &leg->ObjectB);
            dock->Op.Priority = 1;
            directives->push_back(directive.Pointer);
            directive->AddRef();
        }
        else if (leg->Kind == NN_PATH_LEG_FLIGHT)
        {
            RefHandle<CObjListDirective> directive;
            CreateObjListDirective(OBJLIST_GOTO_VEC, &directive.Pointer);
            CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(directive.Pointer);
            objListGotoVec->SetDestination(&leg->PointB, *range, -1.0f, 0, false, false);
            objListGotoVec->Op.Priority = 1;
            directives->push_back(directive.Pointer);
            directive->AddRef();
        }
    }
}

// Retail: 0x06f68270
bool __cdecl IsSameShipOrFormation(CContentShipBase* ship, unsigned int otherID)
{
    CContentShipBase* other =
        static_cast<CContentShipBase*>(ship->GetSystem()->FindShip(otherID));
    if (other == nullptr)
        return false;
    if (other->GetFormationID() != NO_FORMATION_ID && other->GetFormationID() == ship->GetFormationID())
        return true;
    return ship->SpaceObjID == other->SpaceObjID;
}

// Helpers local to this file.
namespace
{
    // Used twice by SetFormationAttitudes: the ships of object's formation group
    // (CollectFormationMembers after room for 5 is reserved), or object alone when it flies in
    // no group.
    void CollectAttitudeMembers(std::vector<CContentShipBase*>* out, CContentShipBase* object)
    {
        if (object->GetFormationID() == NO_FORMATION_ID)
        {
            out->push_back(object);
            return;
        }
        out->reserve(5);
        CollectFormationMembers(out, object->GetFormationID());
    }
} // namespace

// IsNpcShip tells an NPC ship from a player ship; an NPC's reputation is its handle's, a
// player ship's pub::SpaceObj::GetRep (not checked inside the loops). SetAttitude(A, B) sets
// A's attitude towards B. As in the original, neither FindShip result is null-checked.
// Retail: 0x06f67d80
void __cdecl SetFormationAttitudes(CSystemInfo* system, unsigned int shipID, unsigned int otherID,
                                   bool formations, bool mutual, float attitude)
{
    if (!formations)
    {
        // The two objects only, never from a player's ship.
        int shipRep;
        int otherRep;
        if (pub::SpaceObj::GetRep(shipID, shipRep) != 0)
            return;
        if (pub::SpaceObj::GetRep(otherID, otherRep) != 0)
            return;
        if (FindContentPlayerStateByShip(&shipID) == nullptr)
            pub::Reputation::SetAttitude(shipRep, otherRep, attitude);
        if (mutual && FindContentPlayerStateByShip(&otherID) == nullptr)
            pub::Reputation::SetAttitude(otherRep, shipRep, attitude);
        return;
    }

    std::vector<CContentShipBase*> shipMembers;
    CollectAttitudeMembers(&shipMembers,
                           static_cast<CContentShipBase*>(system->FindShip(shipID)));

    // otherID is a ship when its type has a bit of OBJ_SHIP_MASK. GetType's result is ignored;
    // the original leaves the type unset on a failure, here it starts at 0.
    unsigned int otherType = 0;
    pub::SpaceObj::GetType(otherID, otherType);
    if ((otherType & OBJ_SHIP_MASK) == 0)
    {
        // Every member of the ship's group and the object's reputation.
        int otherRep;
        if (pub::SpaceObj::GetRep(otherID, otherRep) != 0)
            return;
        for (std::vector<CContentShipBase*>::iterator member = shipMembers.begin();
             member != shipMembers.end(); ++member)
        {
            if ((*member)->IsNpcShip())
            {
                int memberRep = (*member)->ReputationHandle->GetReputation();
                pub::Reputation::SetAttitude(memberRep, otherRep, attitude);
                if (mutual)
                {
                    int memberRepAgain = (*member)->ReputationHandle->GetReputation();
                    pub::Reputation::SetAttitude(otherRep, memberRepAgain, attitude);
                }
            }
            else if (mutual)
            {
                int memberRep;
                pub::SpaceObj::GetRep((*member)->SpaceObjID, memberRep);
                pub::Reputation::SetAttitude(otherRep, memberRep, attitude);
            }
        }
        return;
    }

    std::vector<CContentShipBase*> otherMembers;
    CollectAttitudeMembers(&otherMembers,
                           static_cast<CContentShipBase*>(system->FindShip(otherID)));

    for (std::vector<CContentShipBase*>::iterator member = shipMembers.begin();
         member != shipMembers.end(); ++member)
    {
        if ((*member)->IsNpcShip())
        {
            for (std::vector<CContentShipBase*>::iterator target = otherMembers.begin();
                 target != otherMembers.end(); ++target)
            {
                if ((*target)->IsNpcShip())
                {
                    int targetRep = (*target)->ReputationHandle->GetReputation();
                    int memberRep = (*member)->ReputationHandle->GetReputation();
                    pub::Reputation::SetAttitude(memberRep, targetRep, attitude);
                    if (mutual)
                    {
                        int memberRepAgain = (*member)->ReputationHandle->GetReputation();
                        int targetRepAgain = (*target)->ReputationHandle->GetReputation();
                        pub::Reputation::SetAttitude(targetRepAgain, memberRepAgain, attitude);
                    }
                }
                else
                {
                    // Towards a player's ship, one way only.
                    int targetRep;
                    pub::SpaceObj::GetRep((*target)->SpaceObjID, targetRep);
                    int memberRep = (*member)->ReputationHandle->GetReputation();
                    pub::Reputation::SetAttitude(memberRep, targetRep, attitude);
                }
            }
        }
        else if (mutual)
        {
            // A player's ship: only the NPC targets towards it.
            for (std::vector<CContentShipBase*>::iterator target = otherMembers.begin();
                 target != otherMembers.end(); ++target)
            {
                if (!(*target)->IsNpcShip())
                    continue;
                int memberRep;
                pub::SpaceObj::GetRep((*member)->SpaceObjID, memberRep);
                int targetRep = (*target)->ReputationHandle->GetReputation();
                pub::Reputation::SetAttitude(targetRep, memberRep, attitude);
            }
        }
    }
}
