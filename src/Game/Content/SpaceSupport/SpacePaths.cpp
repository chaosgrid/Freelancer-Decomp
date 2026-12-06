// Implementation of the path and route helpers declared in SpacePaths.h.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840).

#include "SpacePaths.h"

#include "Bases/BaseDB.h"               // FindContentBaseInfo, CContentBase::FindFaction
#include "NPCs/ContentShipBase.h"         // CContentShipBase (formation group +0x154)
#include "Core/ContentInternal.h"      // SubtractVectors (FUN_06eeaee0)
#include "Core/ContentPlayerState.h"   // FindContentPlayerStateByShip (FUN_06f49bc0)
#include "DockQueues.h"           // GetSpaceMathEngine (DockLaunchQueue.h; DAT_06fd1c70, shared with DockQueues)
#include "Encounters/Formations.h"           // SetMatrixIdentity (FUN_06efc7a0)
#include "Missions/MissionObject.h"        // NNPathLeg, MissionDirectiveList
#include "Missions/MissionObjList.h"       // CreateObjListDirective, CObjListDock, CObjListGotoVec
#include "SpacePop.h"           // SpacePopGetSolarDetection (FUN_06f5a7e0)
#include "SpaceSupport.h"         // g_SpaceSupportGuidedShips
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
    // The inlined subtraction whose three differences are passed as floats to the Vector
    // (x, y, z) ctor FUN_06eb7810. The call sites of FUN_06eeaee0 use the shared
    // SubtractVectors (ContentInternal.h), which stores z first.
    Vector Subtract(Vector const& a, Vector const& b)
    {
        Vector out;
        out.x = a.x - b.x;
        out.y = a.y - b.y;
        out.z = a.z - b.z;
        return out;
    }

    // FUN_06f5f4f0 (thiscall on the vector): z*z + y*y, then + x*x, on the x87 stack.
    double LengthSquaredZyx(Vector const& v)
    {
        return (static_cast<double>(v.z) * v.z + static_cast<double>(v.y) * v.y) +
               static_cast<double>(v.x) * v.x;
    }

    // The bit guess of the 0x5f3759df estimate, taken from the value rounded to float.
    float SqrtGuess(double lengthSquared)
    {
        float const stored = (float)lengthSquared;
        int32_t const bits = 0x5f3759df - (BitCast<int32_t>(stored) >> 1);
        float const guess = BitCast<float>(bits);
        return guess;
    }

    // The cost form of FUN_06f5f930 (three uses): ((LengthSquared / Divisor) * (1.5 - y * y *
    // LengthSquared * 0.5)) * y.
    double FastLengthOver(double lengthSquared, float divisor)
    {
        float const guess = SqrtGuess(lengthSquared);
        double const step = 1.5 - ((double)guess * guess * lengthSquared) * 0.5;
        return ((lengthSquared / divisor) * step) * guess;
    }

    // DAT_06fd1ac0 (16 x 0xc; built once, guard byte DAT_06fd1ab9): the unit vectors
    // (cos(i * pi / 8), 0, sin(i * pi / 8)) of FUN_06f61430. The float DAT_06fbbc44 is pi / 8.
    Vector g_RingDirections[16];
    bool g_RingDirectionsBuilt = false;

    // FUN_06f62750 (cdecl): *Out = the rings of the first lane of System that has a ring with
    // RingId; Out is untouched when no lane has it. Each lane's ring vector is copied into a
    // local and the copy is searched.
    void GetLaneRingsOf(CSystemInfo* system, unsigned int ringID, std::vector<TradeLaneRing>* out)
    {
        std::vector<TradeLane>* lanes = system->GetTradeLanes();
        for (std::vector<TradeLane>::iterator lane = lanes->begin(); lane != lanes->end(); ++lane)
        {
            std::vector<TradeLaneRing> rings(lane->rings);
            for (std::vector<TradeLaneRing>::iterator ring = rings.begin(); ring != rings.end();
                 ++ring)
            {
                if (ring->m_ObjectID == ringID)
                {
                    *out = rings;                                         // FUN_06f68ac0
                    return;
                }
            }
        }
    }

    // FUN_06f62880 (cdecl): *Out = the ring *RingId of its lane (untouched when not found).
    void FindRing(CSystemInfo* system, unsigned int const* ringID, TradeLaneRing* out)
    {
        std::vector<TradeLaneRing> rings;
        GetLaneRingsOf(system, *ringID, &rings);
        for (std::vector<TradeLaneRing>::iterator ring = rings.begin(); ring != rings.end(); ++ring)
        {
            if (ring->m_ObjectID == *ringID)
            {
                *out = *ring;
                return;
            }
        }
    }

    // FUN_06f62290 (cdecl): the lane end ring (first or last ring of a lane) nearest to
    // Position. First ring: (x*x + z*z) + y*y kept on the x87 stack; last ring:
    // (z*z + y*y) + x*x stored as a float. A ring wins while no ring was taken (Best -1) or
    // when strictly nearer.
    void FindNearestLaneEnd(TradeLaneRing* out, CSystemInfo* system, Vector const* position)
    {
        TradeLaneRing bestRing;
        bestRing.InitEmpty();
        float best = -1.0f;

        std::vector<TradeLane>* lanes = system->GetTradeLanes();
        for (std::vector<TradeLane>::iterator lane = lanes->begin(); lane != lanes->end(); ++lane)
        {
            TradeLaneRing const& first = lane->rings.front();
            TradeLaneRing const& last = lane->rings.back();

            double const dx = (double)first.m_Position.x - position->x;
            double const dy = (double)first.m_Position.y - position->y;
            double const dz = (double)first.m_Position.z - position->z;
            double const firstDistance = (dx * dx + dz * dz) + dy * dy;

            // The differences stay on the x87 stack; only the sum is stored as a float.
            double const lx = (double)last.m_Position.x - position->x;
            double const ly = (double)last.m_Position.y - position->y;
            double const lz = (double)last.m_Position.z - position->z;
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

    // FUN_06f62120 (cdecl): over every lane, the entry ring FindEntryRing(Position, lane, no
    // target) gives; the one nearest to Position ((z*z + x*x) + y*y) wins, first taken while
    // Best is -1, then only when strictly nearer.
    void FindNearestRing(TradeLaneRing* out, CSystemInfo* system, Vector const* position)
    {
        TradeLaneRing bestRing;
        bestRing.InitEmpty();
        float best = -1.0f;

        std::vector<TradeLane>* lanes = system->GetTradeLanes();
        for (std::vector<TradeLane>::iterator lane = lanes->begin(); lane != lanes->end(); ++lane)
        {
            TradeLaneRing ring;
            FindEntryRing(&ring, position, &lane->rings, nullptr);
            double const dx = (double)ring.m_Position.x - position->x;
            double const dy = (double)ring.m_Position.y - position->y;
            double const dz = (double)ring.m_Position.z - position->z;
            double const distance = (dz * dz + dx * dx) + dy * dy;
            if (best == -1.0f || distance < best)
            {
                best = (float)distance;
                bestRing = ring;
            }
        }
        *out = bestRing;
    }

    // The planner local of FUN_06f5ea40 (built inline; torn down by FUN_06f5ff50).
    struct NNPathPlanner
    {
    private:
        // +0x00: candidate routes, each a chain of lane legs (node 0x14, FUN_06f2cb90).
        std::list<std::list<NNPathLeg>> m_Routes;
        // +0x0c: the system's lanes as kind 0 legs, dropped once a route ends on them.
        std::list<NNPathLeg> m_Lanes;
        float m_DirectCost = 0.0f;         // +0x18 |From - To| / 300 (not read afterwards)
        Vector m_Start;                    // +0x1c From
        Vector m_End;                      // +0x28 To

    public:
        Vector const& GetStart() const { return m_Start; }
        void SetStart(Vector const& value) { m_Start = value; }
        Vector const& GetEnd() const { return m_End; }
        void SetEnd(Vector const& value) { m_End = value; }
        void SetDirectCost(float value) { m_DirectCost = value; }
        std::list<std::list<NNPathLeg>> const& GetRoutes() const { return m_Routes; }
        void AddRoute(std::list<NNPathLeg> const& route) { m_Routes.push_back(route); }
        void AddLane(NNPathLeg const& leg) { m_Lanes.push_back(leg); }
        std::list<NNPathLeg>& GetMutableLanes() { return m_Lanes; }

        bool FindExitRing(CSystemInfo* system, TradeLaneRing const* startRing,
                          Vector const* target, TradeLaneRing* out);
        void PickBestRoute(CSystemInfo* system, TradeLaneRing* current);
        void RemoveLaneEndingAt(TradeLaneRing const* ring);
        void ExtendRoutes(TradeLaneRing const* current);
        void CopyRouteEndingAt(TradeLaneRing const* ring, std::list<NNPathLeg>* out,
                               bool erase);
        double GetRouteCost(CSystemInfo* system, std::list<NNPathLeg> const* legs);
    };

    // FUN_06f5f760 (thiscall, `this` unused): the end of StartRing's lane to leave
    // it by. The other end when StartRing is one of them, else the end nearer to Target (the
    // last ring on a tie). No lane: Out gets id 0, position 0 and reputation -1; false.
    bool NNPathPlanner::FindExitRing(CSystemInfo* system, TradeLaneRing const* startRing,
                                      Vector const* target, TradeLaneRing* out)
    {
        std::vector<TradeLaneRing> rings;
        GetLaneRingsOf(system, startRing->m_ObjectID, &rings);
        if (rings.empty())
        {
            out->m_Position = {0.0f, 0.0f, 0.0f};
            out->m_Reputation = 0xffffffff;
            out->m_ObjectID = 0;
            return false;
        }

        TradeLaneRing const first = rings.front();
        TradeLaneRing const* chosen = &rings.back();
        if (first.m_ObjectID != startRing->m_ObjectID)
        {
            if (chosen->m_ObjectID == startRing->m_ObjectID)
            {
                chosen = &first;
            }
            else
            {
                // (z*z + y*y) + x*x of each end on the x87 stack (only the last ring's dz is
                // stored as float); the last ring stays unless strictly farther (unordered
                // keeps it too).
                double const fx = (double)first.m_Position.x - target->x;
                double const fy = (double)first.m_Position.y - target->y;
                double const fz = (double)first.m_Position.z - target->z;
                double const lx = (double)chosen->m_Position.x - target->x;
                double const ly = (double)chosen->m_Position.y - target->y;
                float const lzStored = (float)(
                    (double)chosen->m_Position.z - target->z);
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

    // FUN_06f5f5c0: the route of least summed cost wins (first taken while
    // Best is negative); *Current = the ring its last leg ends on (FUN_06f62880). Per leg:
    // (|B - End|^2 + |B - Start|^2) + (|A - End|^2 + |A - Start|^2), summed as a float.
    void NNPathPlanner::PickBestRoute(CSystemInfo* system, TradeLaneRing* current)
    {
        float best = -1.0f;
        for (std::list<std::list<NNPathLeg>>::iterator route = m_Routes.begin();
             route != m_Routes.end(); ++route)
        {
            float sum = 0.0f;
            for (std::list<NNPathLeg>::iterator leg = route->begin(); leg != route->end(); ++leg)
            {
                Vector const aStart = SubtractVectors(leg->pointA, m_Start); // FUN_06eeaee0
                Vector const aEnd = Subtract(leg->pointA, m_End);            // FUN_06eb7810
                Vector const bStart = Subtract(leg->pointB, m_Start);        // FUN_06eb7810
                double const bx = (double)leg->pointB.x - m_End.x;
                double const by = (double)leg->pointB.y - m_End.y;
                double const bz = (double)leg->pointB.z - m_End.z;
                double const bEnd = (bz * bz + by * by) + bx * bx;
                double const p = bEnd + LengthSquaredZyx(bStart);
                double const q = LengthSquaredZyx(aEnd);
                double const r = LengthSquaredZyx(aStart);
                sum = (float)(p + (q + r) + sum);
            }
            if (sum < best || best < 0.0f)
            {
                best = sum;
                FindRing(system, &route->back().objectB, current);         // FUN_06f62880
            }
        }
    }

    // FUN_06f5f570: erase the first lane leg whose ObjectB is *Ring's id.
    void NNPathPlanner::RemoveLaneEndingAt(TradeLaneRing const* ring)
    {
        for (std::list<NNPathLeg>::iterator lane = m_Lanes.begin(); lane != m_Lanes.end(); ++lane)
        {
            if (lane->objectB == ring->m_ObjectID)
            {
                m_Lanes.erase(lane);
                return;
            }
        }
    }

    // FUN_06f5fb90: the route ending on *Current (last leg's ObjectB) is
    // taken out of Routes (empty base when none); each lane with an end within 11000 of
    // Current's position gives a new route = base + that lane, oriented away from Current
    // (a lane whose far end is near is reversed: kind 0, ends and rings swapped).
    void NNPathPlanner::ExtendRoutes(TradeLaneRing const* current)
    {
        std::list<NNPathLeg> base;                                        // FUN_06f93280
        for (std::list<std::list<NNPathLeg>>::iterator route = m_Routes.begin();
             route != m_Routes.end(); ++route)
        {
            if (route->back().objectB == current->m_ObjectID)
            {
                base = *route;                                             // FUN_06f0ddb0
                m_Routes.erase(route);                                       // FUN_06f68f70
                break;
            }
        }

        for (std::list<NNPathLeg>::iterator lane = m_Lanes.begin(); lane != m_Lanes.end(); ++lane)
        {
            // Skipped when greater (or unordered).
            Vector const toA = SubtractVectors(lane->pointA, current->m_Position);
            double const distanceA = ((double)toA.z * toA.z +
                                      (double)toA.y * toA.y) +
                                     (double)toA.x * toA.x;
            if (distanceA <= 1.21e8)
            {
                std::list<NNPathLeg> route(base);                         // FUN_06f0dd10
                route.push_back(*lane);                                    // FUN_06f69780
                m_Routes.push_back(route);                                   // FUN_06f697d0
                continue;
            }
            Vector const toB = SubtractVectors(lane->pointB, current->m_Position);
            double const distanceB = ((double)toB.z * toB.z +
                                      (double)toB.y * toB.y) +
                                     (double)toB.x * toB.x;
            if (!(distanceB <= 1.21e8))
                continue;

            std::list<NNPathLeg> route(base);
            NNPathLeg reversed;
            reversed.kind = 0;
            reversed.pointA = lane->pointB;
            reversed.pointB = lane->pointA;
            reversed.objectA = lane->objectB;
            reversed.objectB = lane->objectA;
            route.push_back(reversed);
            m_Routes.push_back(route);
        }
    }

    // FUN_06f5fe50: *Out = the first route ending on *Ring (unless Out is
    // that route); with bErase the route is dropped from Routes.
    void NNPathPlanner::CopyRouteEndingAt(TradeLaneRing const* ring, std::list<NNPathLeg>* out,
                                           bool erase)
    {
        for (std::list<std::list<NNPathLeg>>::iterator route = m_Routes.begin();
             route != m_Routes.end(); ++route)
        {
            if (route->back().objectB != ring->m_ObjectID)
                continue;
            if (out != &*route)
                *out = *route;
            if (erase)
                m_Routes.erase(route);
            return;
        }
    }

    // FUN_06f5f930: travel time of Legs. The first leg adds Start to its
    // entry ring (FindEntryRing on its lane towards End) at 300 per second; then each leg its
    // length, free flight (kind 1) at 300, lanes at 2500 (FastLengthOver).
    double NNPathPlanner::GetRouteCost(CSystemInfo* system, std::list<NNPathLeg> const* legs)
    {
        float total = 0.0f;
        for (std::list<NNPathLeg>::const_iterator leg = legs->begin(); leg != legs->end(); ++leg)
        {
            if (leg == legs->begin())
            {
                std::vector<TradeLaneRing> rings;
                GetLaneRingsOf(system, leg->objectA, &rings);
                if (!rings.empty())
                {
                    TradeLaneRing entry;
                    FindEntryRing(&entry, &m_Start, &rings, &m_End);
                    Vector const toEntry = SubtractVectors(m_Start, entry.m_Position);
                    double const lengthSquared = LengthSquaredZyx(toEntry);
                    total = static_cast<float>(FastLengthOver(lengthSquared, 300.0f) + total);
                }
            }
            if (leg->kind == NN_PATH_LEG_FLIGHT)
            {
                Vector const along = Subtract(leg->pointA, leg->pointB);   // FUN_06eb7810
                total = static_cast<float>(FastLengthOver(LengthSquaredZyx(along), 300.0f) + total);
            }
            else
            {
                double const dx = static_cast<double>(leg->pointA.x) - leg->pointB.x;
                double const dy = static_cast<double>(leg->pointA.y) - leg->pointB.y;
                double const dz = static_cast<double>(leg->pointA.z) - leg->pointB.z;
                double const lengthSquared = (dz * dz + dy * dy) + dx * dx;
                total = static_cast<float>(FastLengthOver(lengthSquared, 2500.0f) + total);
            }
        }
        return total;
    }

    // FUN_06f5ea20 (thiscall): Kind 1, ObjectA / ObjectB 0 (the points are the caller's).
    NNPathLeg MakeFreeLeg(Vector const& pointA, Vector const& pointB)
    {
        NNPathLeg leg;
        leg.kind = NN_PATH_LEG_FLIGHT;
        leg.pointA = pointA;
        leg.pointB = pointB;
        leg.objectA = 0;
        leg.objectB = 0;
        return leg;
    }
} // namespace

// FUN_06f5f510 (thiscall on the vector) and the inline copies: see SpacePaths.h.
double __cdecl FastLength(double lengthSquared)
{
    float const guess = SqrtGuess(lengthSquared);
    double const step = 1.5 - ((double)guess * guess * lengthSquared) * 0.5;
    return (step * guess) * lengthSquared;
}

// FUN_06f60d60.
void __cdecl RegisterGuidedShip(CContentNpcShip* ship)
{
    g_SpaceSupportGuidedShips.push_back(ship);
}

// FUN_06f60da0: the entry is nulled, not erased.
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

// FUN_06f60e10.
bool __cdecl IsSegmentClear(Vector const* from, Vector const* to, CSystemInfo* system)
{
    if (SpacePopGetSolarDetection() == 0)                                  // FUN_06f5a7e0
        return true;

    // The length from (x*x + z*z) + y*y; dx stays on the x87 stack, dy / dz are floats.
    double const dx = (double)to->x - from->x;
    float const dy = to->y - from->y;
    float const dz = to->z - from->z;
    double const length = std::sqrt((dx * dx + (double)dz * dz) +
                                    (double)dy * dy);
    // (600 + 400) against Length * 0.5: below it the radius is 2000, else Length.
    float scanRadius = (float)length;
    if (length * 0.5 < 1000.0)
        scanRadius = 2000.0f;

    struct ScanCenter
    {
        Vector position;
        unsigned int systemID;
    } center;
    center.position.x = (float)(dx * 0.5 + from->x);
    center.position.y = (float)(dy * 0.5f + from->y);
    center.position.z = (float)(dz * 0.5f + from->z);
    center.systemID = system->GetSystemID();

    unsigned int objects[0x20];
    unsigned int count = 0;
    pub::System::ScanObjects(center.systemID, objects, 0x20, center.position, scanRadius,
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

// FUN_06f60fc0.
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

// FUN_06f61430. The table is built on the first call (the atexit entry
// of the guard DAT_06fd1b80, FUN_06f61560, is an empty function).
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

// FUN_06f62440.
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
        Vector const diff = Subtract(ring->m_Position, *position);          // FUN_06eb7810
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
        GetSpaceMathEngine()->TransformMatrix(axis, ring->m_Placement.rotation, back);
        double const inverse = 1.0 / std::sqrt(((double)axis.x * axis.x +
                                                (double)axis.y * axis.y) +
                                               (double)axis.z * axis.z);
        double const nx = axis.x * inverse;
        double const ny = inverse * axis.y;
        double const nz = inverse * axis.z;
        // The plane's offset, then the signed distances of Target and Position; the ring
        // counts when their product is below 0 (the ring plane lies between them).
        double const offset = -((ring->m_Position.z * nz + ring->m_Position.x * nx) +
                                ring->m_Position.y * ny);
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
    if (target != nullptr && (crossing.m_ObjectID & ID_VALUE_MASK) != 0)
        nearest = crossing;
    *out = nearest;
}

// FUN_06f6cb60 (the base record is not null-tested).
bool __cdecl IsBaseOfAffiliation(int const* reputation, unsigned int const* baseID)
{
    unsigned int affiliation = 0;
    pub::Reputation::GetAffiliation(*reputation, affiliation);
    CContentBase* base = FindContentBaseInfo(baseID);                      // FUN_06eac0c0
    return base->FindFaction(affiliation) != nullptr;                      // FUN_06eab770
}

// FUN_06f5ea40.
bool __cdecl BuildNNPath(CSystemInfo* system, Vector const* from, Vector const* to,
                         std::list<NNPathLeg>* legs, int flags, float const* range,
                         int unused7)
{
    (void)flags;
    (void)unused7;
    bool result = true;

    // The lane end nearest to the destination (FUN_06f62290).
    TradeLaneRing endRing;
    FindNearestLaneEnd(&endRing, system, to);

    NNPathPlanner planner;
    planner.SetStart(*from);
    planner.SetEnd(*to);
    planner.SetDirectCost((float)(
        FastLength(LengthSquaredZyx(SubtractVectors(*from, *to))) / 300.0f));

    // Every lane as a kind 0 leg between its end rings.
    std::vector<TradeLane>* lanes = system->GetTradeLanes();
    for (std::vector<TradeLane>::iterator lane = lanes->begin(); lane != lanes->end(); ++lane)
    {
        NNPathLeg leg = MakeFreeLeg(lane->startPosition, lane->endPosition);
        leg.kind = NN_PATH_LEG_TRADE_LANE;
        leg.objectA = lane->rings.empty() ? 0 : lane->rings.front().m_ObjectID;
        leg.objectB = lane->rings.empty() ? 0 : lane->rings.back().m_ObjectID;
        planner.AddLane(leg);                                      // FUN_06f68e70
    }

    if (planner.GetRoutes().empty())
    {
        // The ring nearest to the start and the end of its lane to leave by.
        TradeLaneRing startRing;
        FindNearestRing(&startRing, system, &planner.GetStart());              // FUN_06f62120
        TradeLaneRing exitRing;
        exitRing.InitEmpty();                                              // FUN_06f67050
        if (!planner.FindExitRing(system, &startRing, &planner.GetEnd(), &exitRing))
        {
            // No lane: straight to the destination; no path unless Range^2 < distance^2.
            legs->clear();
            Vector const diff = SubtractVectors(*from, *to);
            double const distanceSquared = LengthSquaredZyx(diff);
            double const rangeValue = *range;
            if (!(rangeValue * rangeValue < distanceSquared))
                return false;
            legs->push_back(MakeFreeLeg(*from, *to));                      // FUN_06f69780
            return result;
        }

        // The start lane (the one the exit ring belongs to) becomes the
        // first route, oriented towards the exit; EntryPoint is where that lane is joined.
        // Retail leaves EntryPoint unset when no lane matches (never: the exit ring is a lane
        // end); the port starts it at 0.
        Vector entryPoint;
        entryPoint = {0.0f, 0.0f, 0.0f};
        for (std::list<NNPathLeg>::iterator lane = planner.GetMutableLanes().begin();
             lane != planner.GetMutableLanes().end(); ++lane)
        {
            if (exitRing.m_ObjectID == lane->objectA)
            {
                entryPoint = lane->pointB;
                std::list<NNPathLeg> route;
                NNPathLeg reversed = MakeFreeLeg(lane->pointB, lane->pointA);
                reversed.kind = 0;
                reversed.objectA = lane->objectB;
                reversed.objectB = lane->objectA;
                route.push_back(reversed);
                planner.AddRoute(route);                           // FUN_06f68f20
                planner.GetMutableLanes().erase(lane);
                break;
            }
            if (exitRing.m_ObjectID != lane->objectB)
                continue;

            entryPoint = lane->pointA;
            std::list<NNPathLeg> route;
            route.push_back(*lane);
            planner.AddRoute(route);
            planner.GetMutableLanes().erase(lane);
            break;
        }

        // Every lane with an end within 11000 of EntryPoint starts a route too, oriented away
        // from it.
        std::list<NNPathLeg>::iterator lane = planner.GetMutableLanes().begin();
        while (lane != planner.GetMutableLanes().end())
        {
            if (LengthSquaredZyx(SubtractVectors(entryPoint, lane->pointA)) < 1.21e8)
            {
                std::list<NNPathLeg> route;
                route.push_back(*lane);
                planner.AddRoute(route);
                lane = planner.GetMutableLanes().erase(lane);
                continue;
            }
            if (LengthSquaredZyx(SubtractVectors(entryPoint, lane->pointB)) < 1.21e8)
            {
                std::list<NNPathLeg> route;
                NNPathLeg reversed = MakeFreeLeg(lane->pointB, lane->pointA);
                reversed.kind = 0;
                reversed.objectA = lane->objectB;
                reversed.objectB = lane->objectA;
                route.push_back(reversed);
                planner.AddRoute(route);
                lane = planner.GetMutableLanes().erase(lane);
                continue;
            }
            ++lane;
        }
    }

    // The ring the best route ends on; its lane leg leaves the pool. The
    // ring starts as id 0 with the identity transform (FUN_06f143d0); retail leaves its
    // position unset, the port zeroes it.
    TradeLaneRing current;
    current.InitEmpty();
    planner.PickBestRoute(system, &current);
    for (std::list<NNPathLeg>::iterator lane = planner.GetMutableLanes().begin();
         lane != planner.GetMutableLanes().end(); ++lane)
    {
        if (lane->objectB == current.m_ObjectID)
        {
            planner.GetMutableLanes().erase(lane);
            break;
        }
    }

    // Extend until the destination's lane end is reached, the routes run out, or the current
    // ring is within 11000 of that end (<= counts).
    Vector toEnd = SubtractVectors(current.m_Position, endRing.m_Position);
    bool close = LengthSquaredZyx(toEnd) <= 1.21e8;
    while (current.m_ObjectID != endRing.m_ObjectID && !planner.GetRoutes().empty() && !close)
    {
        planner.ExtendRoutes(&current);
        planner.PickBestRoute(system, &current);
        planner.RemoveLaneEndingAt(&current);
        toEnd = SubtractVectors(current.m_Position, endRing.m_Position);
        close = LengthSquaredZyx(toEnd) <= 1.21e8;
    }

    // The chosen route, then free flight from its last ring.
    planner.CopyRouteEndingAt(&current, legs, false);
    legs->push_back(MakeFreeLeg(current.m_Position, *to));

    // The lanes must beat flying straight (the route stays unless Cost > Direct; unordered
    // keeps it too).
    float const cost = (float)planner.GetRouteCost(system, legs);
    double const direct = FastLength(LengthSquaredZyx(SubtractVectors(*from, *to))) / 300.0f;
    if (cost > direct)
    {
        // Straight flight, unless the destination is within *Range (no path unless
        // Range^2 < distance^2).
        legs->clear();
        double const distanceSquared = LengthSquaredZyx(SubtractVectors(*from, *to));
        double const rangeValue = *range;
        if (!(rangeValue * rangeValue < distanceSquared))
            return false;
        legs->push_back(MakeFreeLeg(*from, *to));
        return result;
    }

    // The first lane is joined at its ring nearest to From that lies
    // between From and the lane's far end; a lane joined at its exit is dropped (and an
    // emptied path becomes the straight flight).
    std::list<NNPathLeg>::iterator first = legs->begin();
    if (first != legs->end())
    {
        std::vector<TradeLaneRing> rings;
        GetLaneRingsOf(system, first->objectA, &rings);
        TradeLaneRing entry;
        FindEntryRing(&entry, from, &rings, &first->pointB);
        first->objectA = entry.m_ObjectID;
        first->pointA = entry.m_Position;
        if (first->objectA == first->objectB)
        {
            legs->pop_front();                                             // FUN_06f68e40
            if (legs->empty())
                legs->push_back(MakeFreeLeg(*from, *to));
        }
    }
    return result;
}

// FUN_06f60020. Per leg a dock (lane) or goto (free flight) directive from the factory
// (FUN_06f24870), its setter, Op.Priority (+0x114) = 1, then appended with an AddRef; the
// holder releases its own reference at the end of the branch. Retail leaves the leg count in
// EAX; no caller reads it.
void __cdecl BuildPathDirectives(CSystemInfo* system, Vector const* from, Vector const* to,
                                 std::list<CObjListDirective*>* directives, int flags,
                                 float const* range)
{
    std::list<NNPathLeg> legs;
    BuildNNPath(system, from, to, &legs, flags, range, 0);
    for (std::list<NNPathLeg>::iterator leg = legs.begin(); leg != legs.end(); ++leg)
    {
        if (leg->kind == NN_PATH_LEG_TRADE_LANE)
        {
            RefHandle<CObjListDirective> directive;
            CreateObjListDirective(OBJLIST_DOCK, &directive.pointer);
            CObjListDock* dock = static_cast<CObjListDock*>(directive.pointer);
            dock->SetTarget(&leg->objectA, &leg->objectB);                 // FUN_06f276f0
            dock->SetOpPriority(1);
            directives->push_back(directive.pointer);
            directive->AddRef();
        }
        else if (leg->kind == NN_PATH_LEG_FLIGHT)
        {
            RefHandle<CObjListDirective> directive;
            CreateObjListDirective(OBJLIST_GOTO_VEC, &directive.pointer);
            CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(directive.pointer);
            objListGotoVec->SetDestination(&leg->pointB, *range, -1.0f, 0, false, false);   // FUN_06f26460
            objListGotoVec->m_Op.m_Priority = 1;
            directives->push_back(directive.pointer);
            directive->AddRef();
        }
    }
}

// FUN_06f68270.
bool __cdecl IsSameShipOrFormation(CContentShipBase* ship, unsigned int otherID)
{
    CContentShipBase* other =
        static_cast<CContentShipBase*>(ship->GetSystem()->FindShip(otherID));    // FUN_06f73930
    if (other == nullptr)
        return false;
    if (other->GetFormationID() != NO_FORMATION_ID && other->GetFormationID() == ship->GetFormationID())
        return true;
    return ship->GetSpaceObjID() == other->GetSpaceObjID();
}

// Helpers local to this file.
namespace
{
    // Inlined twice in FUN_06f67d80: the ships of Object's formation group (FUN_06f66220 after
    // room for 5 is reserved), or Object alone when it flies in no group (+0x154 == -1).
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

// FUN_06f67d80. IsNpcShip (vtable slot 1) tells an NPC ship from a player ship; an NPC's reputation is its handle's (FUN_06f33f80), a player
// ship's pub::SpaceObj::GetRep (not checked inside the loops). SetAttitude(A, B) sets A's
// attitude towards B. Neither FindShip result is null-checked (retail).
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
        if (FindContentPlayerStateByShip(&shipID) == nullptr)            // FUN_06f49bc0
            pub::Reputation::SetAttitude(shipRep, otherRep, attitude);
        if (mutual && FindContentPlayerStateByShip(&otherID) == nullptr)
            pub::Reputation::SetAttitude(otherRep, shipRep, attitude);
        return;
    }

    std::vector<CContentShipBase*> shipMembers;
    CollectAttitudeMembers(&shipMembers,
                           static_cast<CContentShipBase*>(system->FindShip(shipID)));

    // OtherId is a ship when its type has a bit of 0x7f0000. Retail ignores GetType's result
    // (the type stays unset on a failure); the port starts it at 0.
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
                int memberRep = (*member)->GetReputationHandle()->GetReputation();
                pub::Reputation::SetAttitude(memberRep, otherRep, attitude);
                if (mutual)
                {
                    int memberRepAgain = (*member)->GetReputationHandle()->GetReputation();
                    pub::Reputation::SetAttitude(otherRep, memberRepAgain, attitude);
                }
            }
            else if (mutual)
            {
                int memberRep;
                pub::SpaceObj::GetRep((*member)->GetSpaceObjID(), memberRep);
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
                    int targetRep = (*target)->GetReputationHandle()->GetReputation();
                    int memberRep = (*member)->GetReputationHandle()->GetReputation();
                    pub::Reputation::SetAttitude(memberRep, targetRep, attitude);
                    if (mutual)
                    {
                        int memberRepAgain = (*member)->GetReputationHandle()->GetReputation();
                        int targetRepAgain = (*target)->GetReputationHandle()->GetReputation();
                        pub::Reputation::SetAttitude(targetRepAgain, memberRepAgain, attitude);
                    }
                }
                else
                {
                    // Towards a player's ship, one way only.
                    int targetRep;
                    pub::SpaceObj::GetRep((*target)->GetSpaceObjID(), targetRep);
                    int memberRep = (*member)->GetReputationHandle()->GetReputation();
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
                pub::SpaceObj::GetRep((*member)->GetSpaceObjID(), memberRep);
                int targetRep = (*target)->GetReputationHandle()->GetReputation();
                pub::Reputation::SetAttitude(targetRep, memberRep, attitude);
            }
        }
    }
}
