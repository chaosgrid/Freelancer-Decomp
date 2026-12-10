// The placement of an encounter spawn: where a formation built by EncounterParameters::
// SpawnFormation appears (out of a trade lane, launched from a dock, cruising in, or buzzing
// the player).
//
// PlaceSpawnFormation picks one of the formation's arrival methods at random until one places
// the blocks and fills the SpawnPlan (Guides.h): 1 trade lane, 2..6 dock launch, 7 cruising
// in, 8 buzzing. x87: the original keeps intermediate values in extended precision and rounds
// only on a float store; here double holds the unrounded values and float is used where the
// original stores a float.
//
// Retail: Content.dll.

#include "SpawnPlacement.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/IDLists.h"
#include "Core/StaticIDs.h"
#include "Core/RandomIndex.h"
#include "DockQueues.h"
#include "Guides/Guides.h"
#include "Missions/MissionObjList.h"
#include "NPCs/ContentNpcShip.h"
#include "Encounters/EncounterParameters.h"
#include "Encounters/PatrolPath.h"
#include "SpacePop.h"
#include "SpacePaths.h"
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "X86Math/X86Math.h"
#include "Port/BitCast.h"
#include "Math/VectorX87.h"
#include "DACOM/DACOM.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <set>
#include <utility>

// Helpers local to this file.
namespace
{
    // The ship reputation passed to the dock target picks (none).
    int const NO_SHIP_REP = -1;
    // "No object" -- the excluded id of a first pick.
    unsigned int const NO_OBJECT_ID = 0;
    // Every object type (the path target picks of SetLeaderGuideTargets).
    unsigned int const ANY_OBJECT_TYPE = 0xffffffff;
    // How far from the spawn point a trade lane ring must be to become the entry ring
    // (FindLaneEntryRings).
    unsigned int g_TradeLaneEntryDistance = 5000;
    // The clearance added to an object's squared radius (IsClearOfObjects).
    float const OBJECT_CLEARANCE_SQ = 90000.0f;
    // The per-axis squared tolerance of "the walk reached a segment end".
    float const SEGMENT_END_TOLERANCE_SQ = 0.01f;
    // 3500^2, the dock-launch distance limit of PlaceAtDock.
    float const DOCK_LAUNCH_DISTANCE_SQ = 12250000.0f;
    // 2^-15 (rand() to [0, 1)).
    float const RAND_SCALE = 1.0f / 32768.0f;

    bool const TRUE_VALUE = true;
    bool const FALSE_VALUE = false;

    // The zones already reported by LogPathlessPatrolZone.
    std::set<unsigned int> g_ReportedPathlessZones;

    // Logs a zone that holds a patrol_path encounter but gives its leader no path segment,
    // once per zone.
    void LogPathlessPatrolZone(CSystemInfo* system, SystemZone const* zone, char const* problem)
    {
        if (!g_ReportedPathlessZones.insert(zone->ZoneID).second)
            return;
        char systemName[0x40] = "";
        unsigned int const systemID = system->GetSystemID();
        pub::GetSystemNickname(systemName, sizeof(systemName), systemID);
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: System %s: zone 0x%08x has a patrol_path encounter but %s; "
                "its formations are not placed on a path\n",
                "SpawnPlacement.cpp", __LINE__, systemName, zone->ZoneID, problem);
    }

    // Each difference rounded to float in x, y, z order. Where the original computes z first,
    // SubtractVectors is used.
    Vector Subtract(Vector const& a, Vector const& b)
    {
        Vector out;
        out.x = a.x - b.x;
        out.y = a.y - b.y;
        out.z = a.z - b.z;
        return out;
    }

    // a + b, each component stored as a float.
    // Retail: 0x06f0bb80
    Vector Add(Vector const& a, Vector const& b)
    {
        Vector out;
        out.x = a.x + b.x;
        out.y = a.y + b.y;
        out.z = a.z + b.z;
        return out;
    }

    // v * factor, each product stored as a float.
    // Retail: 0x06f60760
    Vector Scale(Vector const& v, float factor)
    {
        Vector out;
        out.x = factor * v.x;
        out.y = factor * v.y;
        out.z = factor * v.z;
        return out;
    }

    // The exclusion spheres of the other players' ships (2500 around each ship that is not
    // the request's), appended in player order. Used by PlaceCruising, PlaceBuzzing and
    // PlaceAtDock.
    void AddOtherPlayerSpheres(CSystemInfo* system, SpawnRequest const* request,
                               std::vector<SpacePopExclusionSphere>* spheres)
    {
        std::vector<CContentPlayerState*>* players = system->GetPlayers();
        for (std::vector<CContentPlayerState*>::iterator player = players->begin();
             player != players->end(); ++player)
        {
            CContentPlayerShip* ship = (*player)->GetShipObject();
            if (ship == nullptr || ship->SpaceObjID == request->PlayerShip->SpaceObjID)
                continue;
            Vector position;
            ship->GetPosition(&position);
            SpacePopExclusionSphere const sphere = {position.x, position.y, position.z, 2500.0f};
            spheres->push_back(sphere);
        }
    }

    // The spawner's directive insert: the new directive goes in front of the leader block's
    // list, AddRef'ed through the holder's pointer; the holder releases the creating
    // reference.
    void AddLeaderDirective(CContentNpcShipParams* leader, CObjListDirective* directive)
    {
        leader->Directives.Items.push_front(directive);
        directive->AddRef();
    }

    // False when an object of the system (a scan of
    // 300 around position, type mask OBJ_SHIP_MASK, 64 at most) is nearer than its radius plus
    // 300
    // (squared radius + 90000 above the squared distance).
    // Retail: 0x06f61350
    bool IsClearOfObjects(Vector const* position, CSystemInfo* system)
    {
        unsigned int const systemID = system->GetSystemID();
        unsigned int ids[0x40];
        unsigned int count;
        pub::System::ScanObjects(systemID, ids, 0x40, *position, 300.0f, OBJ_SHIP_MASK, count);
        for (unsigned int index = 0; index < count; ++index)
        {
            float radius;
            Vector center;
            if (pub::SpaceObj::GetRadius(ids[index], radius, center) != 0)
                continue;
            // Stored as float.
            float const radiusSq = radius * radius;
            double const dx = (double)position->x - center.x;
            double const dy = (double)position->y - center.y;
            double const dz = (double)position->z - center.z;
            double const distanceSq = (dz * dz + dx * dx) + dy * dy;
            if ((double)radiusSq + OBJECT_CLEARANCE_SQ > distanceSq)
                return false;
        }
        return true;
    }

    // out[256] = center + *radius * the unit directions of a 16 x 16 polar grid (polar angle
    // i * pi/16, azimuth j * pi/8; entry j * 16 + i). The table is a function-local static
    // built once.
    // Retail: 0x06f61570
    void GetSpherePoints(Vector const* center, float const* radius, Vector* out)
    {
        static Vector directions[256];
        static bool directionsBuilt = false;
        if (!directionsBuilt)
        {
            for (int polar = 0; polar < 16; ++polar)
            {
                double const polarAngle = polar * (double)0.19634954631328583f;
                double const sinPolar = std::sin(polarAngle);
                float const cosPolar = (float)std::cos(polarAngle);
                for (int azimuth = 0; azimuth < 16; ++azimuth)
                {
                    double const azimuthAngle = azimuth * 0.39269909262657166;
                    Vector& direction = directions[azimuth * 16 + polar];
                    direction = {(float)(std::cos(azimuthAngle) * sinPolar),
                                 (float)(std::sin(azimuthAngle) * sinPolar), cosPolar};
                }
            }
            directionsBuilt = true;
        }
        for (int index = 0; index < 256; ++index)
        {
            double const r = *radius;
            // x is added unrounded; y and z are stored as floats first.
            float const y = (float)(r * directions[index].y);
            float const z = (float)(r * directions[index].z);
            out[index].x = (float)(r * directions[index].x + center->x);
            out[index].y = y + center->y;
            out[index].z = z + center->z;
        }
    }

    // From FindSegmentSpawnPoint: every axis of point is within the squared tolerance of end
    // (<= on each compare, unordered fails).
    bool IsAtSegmentEnd(Vector const& point, Vector const& end)
    {
        double const dx = (double)point.x - end.x;
        double const dy = (double)point.y - end.y;
        double const dz = (double)point.z - end.z;
        return dx * dx <= SEGMENT_END_TOLERANCE_SQ && dy * dy <= SEGMENT_END_TOLERANCE_SQ &&
               dz * dz <= SEGMENT_END_TOLERANCE_SQ;
    }

    // A spawn point on the segment
    // segmentStart-segmentEnd. The walk starts at the segment point nearest to position and
    // steps 200 towards one end chosen at random (up to 15 points); the second and third pass
    // walk the other way. A point must be inside every insideSpheres sphere, outside every
    // outsideSpheres sphere, within maxZoneDistance of every nearZones zone (unless it is -1),
    // outside every avoidZones zone, have no object within 200 (solar detection only) and be
    // clear of objects. *outTarget = the end walked towards, *outDirection = -1 / 1 (the
    // second pass flips both).
    // Retail: 0x06f61800
    bool FindSegmentSpawnPoint(std::vector<SpacePopExclusionSphere> const* outsideSpheres,
                               std::vector<SpacePopExclusionSphere> const* insideSpheres,
                               std::vector<SystemZone*> const* avoidZones,
                               std::vector<SystemZone*> const* nearZones, float maxZoneDistance,
                               Vector const* position, Vector const* segmentStart,
                               Vector const* segmentEnd, Vector* outPosition, Vector* outTarget,
                               int* outDirection, CSystemInfo* system)
    {
        Vector closest;
        DistanceSquaredToSegment(position, segmentStart, segmentEnd, &closest);
        Vector const delta = Subtract(*segmentEnd, *segmentStart);
        double const invLength = 1.0 / std::sqrt(
            ((double)delta.x * delta.x + (double)delta.y * delta.y) +
            (double)delta.z * delta.z);
        Vector step;
        step.x = (float)(delta.x * invLength);
        step.y = (float)(delta.y * invLength);
        step.z = (float)(delta.z * invLength);

        Vector farObject;
        if (RandomIndex(2) != 0)
        {
            step = Scale(step, 200.0f);
            *outDirection = -1;
            *outTarget = *segmentStart;
            farObject = *segmentEnd;
        }
        else
        {
            step = Scale(step, -200.0f);
            *outDirection = 1;
            *outTarget = *segmentEnd;
            farObject = *segmentStart;
        }

        bool found = false;
        for (int pass = 0; pass <= 2 && !found; ++pass)
        {
            if (pass == 1)
            {
                *outTarget = farObject;
                step = Scale(step, -1.0f);
                *outDirection = -*outDirection;
            }
            for (int stepIndex = 0; stepIndex < 15; ++stepIndex)
            {
                Vector offset;
                offset.x = (float)((double)step.x * stepIndex);
                offset.y = (float)((double)step.y * stepIndex);
                offset.z = (float)((double)step.z * stepIndex);
                *outPosition = Add(offset, closest);

                Vector onSegment;
                DistanceSquaredToSegment(outPosition, segmentStart, segmentEnd, &onSegment);
                // The walk left the segment at an end -> next pass.
                if (IsAtSegmentEnd(onSegment, *segmentStart) || IsAtSegmentEnd(onSegment, *segmentEnd))
                    break;

                if (!TestExclusionSpheres(outPosition, insideSpheres, &TRUE_VALUE, &TRUE_VALUE))
                    continue;
                if (!TestExclusionSpheres(outPosition, outsideSpheres, &TRUE_VALUE, &FALSE_VALUE))
                    continue;

                bool zoneFailed = false;
                if (nearZones != nullptr)
                {
                    for (std::vector<SystemZone*>::const_iterator zone = nearZones->begin();
                         zone != nearZones->end(); ++zone)
                    {
                        // -1 turns the distance test off.
                        if (maxZoneDistance == -1.0f)
                            continue;
                        if (pub::Zone::GetDistance((*zone)->ZoneID, *outPosition) > maxZoneDistance)
                        {
                            zoneFailed = true;
                            break;
                        }
                    }
                }
                if (zoneFailed)
                    continue;
                if (avoidZones != nullptr)
                {
                    for (std::vector<SystemZone*>::const_iterator zone = avoidZones->begin();
                         zone != avoidZones->end(); ++zone)
                    {
                        // Inside or on the zone.
                        if (pub::Zone::ClassifyPoint((*zone)->ZoneID, *outPosition) <= 1.0)
                        {
                            zoneFailed = true;
                            break;
                        }
                    }
                }
                if (zoneFailed)
                    continue;

                if (SpacePopGetSolarDetection())
                {
                    unsigned int const systemID = system->GetSystemID();
                    unsigned int ids[0x20];
                    unsigned int count;
                    pub::System::ScanObjects(systemID, ids, 0x20, *outPosition, 200.0f,
                                             OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK, count);
                    if (count != 0)
                        continue;
                }
                if (IsClearOfObjects(outPosition, system))
                {
                    found = true;
                    break;
                }
            }
        }
        return found;
    }

    // A spawn point on the sphere of
    // radius around center (GetSpherePoints) whose height is within cylinderHeight / 2 of
    // lookFrom's, inside every insideSpheres sphere and outside every outsideSpheres sphere;
    // the candidates are drawn at random. Each draw must be within maxZoneDistance of every
    // nearZones zone (unless -1); then two attempts look for *outFrom = lookFrom + a random
    // point of the cylinder (cylinderRadius, cylinderHeight) at the candidate's height with no
    // object within 200 of it (solar detection only; up to four draws), a clear segment to the
    // candidate and a candidate clear of objects. avoidZones is queried (ClassifyPoint up to the
    // first zone the point is in) but its result is not used.
    // Retail: 0x06f61cb0
    bool FindSphereSpawnPoint(std::vector<SpacePopExclusionSphere> const* outsideSpheres,
                              std::vector<SpacePopExclusionSphere> const* insideSpheres,
                              std::vector<SystemZone*> const* avoidZones,
                              std::vector<SystemZone*> const* nearZones, float maxZoneDistance,
                              Vector center, float radius, Vector lookFrom, float cylinderRadius,
                              float cylinderHeight, Vector* outPosition, Vector* outFrom,
                              CSystemInfo* system)
    {
        Vector points[256];
        GetSpherePoints(&center, &radius, points);
        std::vector<std::pair<unsigned int, unsigned int>> candidates;
        candidates.reserve(256);
        double const halfHeight = cylinderHeight * 0.5;
        double const maxHeight = lookFrom.y + halfHeight;
        for (unsigned int polar = 0; polar < 16; ++polar)
        {
            for (unsigned int azimuth = 0; azimuth < 16; ++azimuth)
            {
                *outPosition = points[polar * 16 + azimuth];
                bool fits = true;
                if (outPosition->y > maxHeight)
                    fits = false;
                else if (lookFrom.y - halfHeight > outPosition->y)
                    fits = false;
                if (!TestExclusionSpheres(outPosition, insideSpheres, &TRUE_VALUE, &TRUE_VALUE))
                    fits = false;
                if (TestExclusionSpheres(outPosition, outsideSpheres, &TRUE_VALUE, &FALSE_VALUE) && fits)
                    candidates.push_back(std::make_pair(polar, azimuth));
            }
        }

        bool found = false;
        while (!candidates.empty() && !found)
        {
            // floor(rand() * 2^-15 * (count - 1) + 0.5), then truncated to int.
            double const scaled = std::floor(
                (double)rand() * RAND_SCALE *
                    (double)(long long)(candidates.size() - 1) +
                0.5);
            size_t const pick = (size_t)(int)scaled;
            *outPosition = points[candidates[pick].first * 16 + candidates[pick].second];
            candidates.erase(candidates.begin() + (std::ptrdiff_t)pick);

            bool zoneFailed = false;
            if (nearZones != nullptr)
            {
                for (std::vector<SystemZone*>::const_iterator zone = nearZones->begin();
                     zone != nearZones->end(); ++zone)
                {
                    if (maxZoneDistance == -1.0f)
                        continue;
                    if (pub::Zone::GetDistance((*zone)->ZoneID, *outPosition) > maxZoneDistance)
                    {
                        zoneFailed = true;
                        break;
                    }
                }
            }
            if (zoneFailed)
                continue;
            if (avoidZones != nullptr)
            {
                // As in the original, both exits of this loop continue the same way.
                for (std::vector<SystemZone*>::const_iterator zone = avoidZones->begin();
                     zone != avoidZones->end(); ++zone)
                {
                    if (pub::Zone::ClassifyPoint((*zone)->ZoneID, *outPosition) <= 1.0)
                        break;
                }
            }

            for (int attempt = 1; attempt < 3 && !found; ++attempt)
            {
                unsigned int tries = 0;
                bool scanClear;
                do
                {
                    Vector const offset = RandomInsideCylinder(cylinderRadius, cylinderHeight);
                    outFrom->x = lookFrom.x + offset.x;
                    outFrom->y = lookFrom.y + offset.y;
                    outFrom->z = lookFrom.z + offset.z;
                    outFrom->y = outPosition->y;
                    ++tries;
                    scanClear = true;
                    if (SpacePopGetSolarDetection())
                    {
                        unsigned int const systemID = system->GetSystemID();
                        unsigned int ids[0x20];
                        unsigned int count;
                        pub::System::ScanObjects(systemID, ids, 0x20, *outFrom, 200.0f,
                                                 OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK, count);
                        if (count != 0)
                            scanClear = false;
                    }
                } while (!scanClear && tries <= 3);
                // A fourth draw fails even when its scan is clear.
                if (scanClear && tries <= 3 && IsSegmentClear(outFrom, outPosition, system) &&
                    IsClearOfObjects(outPosition, system))
                {
                    found = true;
                }
            }
        }
        return found;
    }

    // Recursive: from ring *index along *direction, the first ring that has a ring behind it
    // (index - direction) and lies farther than 5000 from *position (distance by the
    // reciprocal square root estimate); -1 / -1 and false when the walk leaves the lane.
    // Retail: 0x06f62950
    bool FindLaneEntryRings(std::vector<TradeLaneRing> const* rings, int const* index,
                            int const* direction, Vector const* position, int* outRing,
                            int* outPrevRing)
    {
        unsigned int const count = (unsigned int)rings->size();
        int const current = *index;
        if ((unsigned int)current >= count)
        {
            *outRing = -1;
            *outPrevRing = -1;
            return false;
        }
        Vector const ringPosition = (*rings)[(size_t)current].Position;
        bool check = false;
        if (*direction == 1 && current != 0)
            check = true;
        else if (*direction == -1 && (unsigned int)current < count - 1)
            check = true;
        if (check)
        {
            double const dx = (double)ringPosition.x - position->x;
            double const dy = (double)ringPosition.y - position->y;
            double const dz = (double)ringPosition.z - position->z;
            double const lengthSq = (dz * dz + dy * dy) + dx * dx;
            float const lengthSqF = (float)lengthSq;
            int const bits = 0x5f3759df - (BitCast<int>(lengthSqF) >> 1);
            float const guess = BitCast<float>(bits);
            double const length =
                ((1.5f - (double)guess * guess * lengthSq * 0.5f) * guess) * lengthSq;
            // Found when g_TradeLaneEntryDistance is below it.
            if ((double)g_TradeLaneEntryDistance < length)
            {
                *outRing = current;
                *outPrevRing = current - *direction;
                return true;
            }
        }
        int const next = current + *direction;
        return FindLaneEntryRings(rings, &next, direction, position, outRing, outPrevRing);
    }

    // The entry rings of one lane for the request
    // (FindLaneEntryRings from the ring nearest to the request's position -- the scan stops
    // when the distances start to grow --, towards the lane's far end, or a random way from a
    // middle ring). The result also depends on the lane end the ships come from: when a
    // player's ship is within 4000 of it, sees it (4000, 70 degrees) or has its trade lane end
    // ring within 4000 of it, the result is !middle, otherwise middle (the request is not the
    // heartbeat population at the ship, or the ship is in a lane zone and the nearest ring is
    // not an end ring).
    // Retail: 0x06f62ab0
    bool PickLaneEntry(CSystemInfo* system, std::vector<TradeLaneRing> const* rings,
                       SpawnRequest const* request, bool const* inLaneZone, int* outRing,
                       int* outPrevRing)
    {
        Vector const& position = request->Placement.Position;
        int nearest = -1;
        float nearestDistanceSq = -1.0f;
        int index = 0;
        for (std::vector<TradeLaneRing>::const_iterator ring = rings->begin(); ring != rings->end();
             ++ring, ++index)
        {
            double const dx = (double)position.x - ring->Position.x;
            double const dy = (double)position.y - ring->Position.y;
            double const dz = (double)position.z - ring->Position.z;
            double const distanceSq = (dz * dz + dy * dy) + dx * dx;
            // The first ring, or a nearer one, is taken; a farther one ends the scan; an equal
            // one goes on.
            if (nearestDistanceSq == -1.0f || (double)nearestDistanceSq > distanceSq)
            {
                nearest = index;
                nearestDistanceSq = (float)distanceSq;
            }
            else if ((double)nearestDistanceSq < distanceSq)
            {
                break;
            }
        }

        int const lastRing = (int)rings->size() - 1;
        bool middle;
        if (request->ZoneList != SPAWN_ZONES_AT_SHIP)
            middle = true;
        else if (!*inLaneZone || nearest == 0 || nearest == lastRing)
            middle = false;
        else
            middle = true;

        Vector end;
        if (nearest == 0)
        {
            int start = 0;
            int direction = 1;
            if (!FindLaneEntryRings(rings, &start, &direction, &position, outRing, outPrevRing))
                return false;
            end = rings->front().Position;
        }
        else if (nearest == lastRing)
        {
            int start = nearest;
            int direction = -1;
            if (!FindLaneEntryRings(rings, &start, &direction, &position, outRing, outPrevRing))
                return false;
            end = rings->back().Position;
        }
        else
        {
            int firstDirection;
            int secondDirection;
            if (RandomIndex(2) == 1)
            {
                firstDirection = 1;
                secondDirection = -1;
            }
            else
            {
                firstDirection = -1;
                secondDirection = 1;
            }
            int start = nearest;
            if (!FindLaneEntryRings(rings, &start, &firstDirection, &position, outRing, outPrevRing))
            {
                int secondStart = nearest;
                if (!FindLaneEntryRings(rings, &secondStart, &secondDirection, &position, outRing,
                                        outPrevRing))
                {
                    return false;
                }
            }
            end = *outPrevRing > *outRing ? rings->back().Position : rings->front().Position;
        }

        float radius = 4000.0f;
        float nearestPlayerSq;
        if (system->IsPlayerShipNear(&end, &radius, &nearestPlayerSq))
            return !middle;
        float maxDistance = 4000.0f;
        float coneAngle = 70.0f;
        if (system->IsSeenByPlayerShip(&end, &maxDistance, &coneAngle))
            return !middle;
        float objectRadius = 4000.0f;
        if (system->IsNearPlayerTradeLaneEndRing(&end, &objectRadius))
            return !middle;
        return middle;
    }

    // The ring-list pick of PickTradeLaneArrival: the only list, or
    // (rand() * count) >> 15.
    std::vector<std::vector<TradeLaneRing>>::iterator
    PickLane(std::vector<std::vector<TradeLaneRing>>* lanes)
    {
        int const count = (int)lanes->size();
        int const pick = count - 1 == 0 ? 0 : RandomIndex(count);
        return lanes->begin() + pick;
    }

    // The trade-lane arrival point. The ring lists
    // of the lanes within 5000 of the request (in a lane zone of the heartbeat population at
    // the ship: only lanes whose first ring is in that zone) are tried in random order; a
    // lane's entry rings come from PickLaneEntry. The exit point is *offset beyond the entry
    // ring along its z axis (or behind it, when the lane runs the other way) -- rejected when a
    // ship travelling that way is within 15000 of it or, near a lane end, one left less than 7 s
    // ago. On success *outRingID / *outNextRingID are the entry ring and the one before it,
    // *outPosition is 255 above the exit point, *outOrientation the ring's orientation (turned
    // around for the reverse direction). *outRingID stays 0 when no lane works.
    // Retail: 0x06f62f50
    void PickTradeLaneArrival(CSystemInfo* system, SystemZone* zone, SpawnRequest const* request,
                              unsigned int* outRingID, unsigned int* outNextRingID,
                              Vector* outPosition, Matrix* outOrientation, float const* offset)
    {
        std::vector<std::vector<TradeLaneRing>> lanes;
        *outRingID = 0;
        bool inLaneZone;
        if (zone != nullptr && zone->Tradelane && request->ZoneList == SPAWN_ZONES_AT_SHIP)
        {
            inLaneZone = true;
            system->FindTradeLaneRingListsNear(&request->Placement.Position, 5000.0f, &lanes);
            std::vector<std::vector<TradeLaneRing>>::iterator lane = lanes.begin();
            while (lane != lanes.end())
            {
                // The first ring in or on the zone (<= 1.0, unordered too) keeps it.
                if (!(pub::Zone::ClassifyPoint(zone->ZoneID, lane->front().Position) > 1.0f))
                    ++lane;
                else
                    lane = lanes.erase(lane);
            }
        }
        else
        {
            inLaneZone = false;
            system->FindTradeLaneRingListsNear(&request->Placement.Position, 5000.0f, &lanes);
        }
        if (lanes.empty())
            return;

        for (;;)
        {
            // An emptied list clears both ring ids.
            if (lanes.empty())
            {
                *outNextRingID = 0;
                *outRingID = 0;
                return;
            }
            std::vector<std::vector<TradeLaneRing>>::iterator lane = PickLane(&lanes);
            int ringIndex;
            int prevRingIndex;
            while (!PickLaneEntry(system, &*lane, request, &inLaneZone, &ringIndex, &prevRingIndex))
            {
                lanes.erase(lane);
                if (lanes.empty())
                {
                    *outNextRingID = 0;
                    *outRingID = 0;
                    return;
                }
                lane = PickLane(&lanes);
            }

            std::vector<TradeLaneRing> const& rings = *lane;
            Vector ringPosition;
            Matrix ringOrientation;
            pub::SpaceObj::GetLocation(rings[(size_t)ringIndex].ObjectID, ringPosition,
                                       ringOrientation);
            *outRingID = rings[(size_t)ringIndex].ObjectID;
            Vector prevPosition;
            Matrix prevOrientation;
            pub::SpaceObj::GetLocation(rings[(size_t)prevRingIndex].ObjectID,
                                       prevPosition, prevOrientation);
            Vector const laneDirection = SubtractVectors(prevPosition, ringPosition);
            *outNextRingID = rings[(size_t)prevRingIndex].ObjectID;

            // The entry ring is next to a lane end.
            bool nearLaneEnd = false;
            if (prevRingIndex < ringIndex)
            {
                nearLaneEnd = ringIndex == 1 || ringIndex == 2;
            }
            else if (prevRingIndex > ringIndex)
            {
                int const count = (int)rings.size();
                nearLaneEnd = ringIndex == count - 2 || ringIndex == count - 3;
            }

            Matrix const ringMatrix = ringOrientation;
            double const dot = ((double)laneDirection.x * ringOrientation.e[0][2] +
                                (double)laneDirection.y * ringOrientation.e[1][2]) +
                               (double)laneDirection.z * ringOrientation.e[2][2];
            bool const forward = dot < 0.0;
            int const direction = forward ? 1 : -1;

            Vector local;
            local = {0.0f, 0.0f, forward ? -*offset : *offset};
            Vector rotated;
            GetSpaceMathEngine()->TransformMatrix(rotated, ringMatrix, local);
            Vector exitPoint;
            exitPoint.x = rotated.x + ringPosition.x;
            exitPoint.y = rotated.y + ringPosition.y;
            exitPoint.z = rotated.z + ringPosition.z;

            int leaveDirection = direction;
            float const leaveTime =
                (float)system->GetTimeSinceLaneLeave(&leaveDirection, outRingID);
            float shipDistance = 0.0f;
            int shipDirection = direction;
            bool reject = false;
            // A ship within 15000 either way.
            if (system->GetLaneShipDistance(&shipDirection, outRingID, &exitPoint, &shipDistance) &&
                !(std::fabs((double)shipDistance) > 15000.0))
            {
                reject = true;
            }
            // Near a lane end, a ship left less than 7 s ago (a negative time accepts).
            else if (nearLaneEnd && !(leaveTime >= 7.0f) && !(leaveTime < 0.0f))
            {
                reject = true;
            }
            if (reject)
            {
                lanes.erase(lane);
                continue;
            }

            Vector lift;
            lift.x = 0.0f;
            if (forward)
            {
                lift.y = 255.0f;
                lift.z = -*offset;
                *outOrientation = ringOrientation;
            }
            else
            {
                // The ring's orientation with its first and third columns negated; the lift is
                // taken from the ring's own orientation.
                *outOrientation = ringOrientation;
                for (int row = 0; row < 3; ++row)
                {
                    outOrientation->e[row][0] = -ringOrientation.e[row][0];
                    outOrientation->e[row][2] = -ringOrientation.e[row][2];
                }
                lift.y = -255.0f;
                lift.z = *offset;
            }
            Vector lifted;
            GetSpaceMathEngine()->TransformMatrix(lifted, ringMatrix, lift);
            outPosition->x = lifted.x + ringPosition.x;
            outPosition->y = lifted.y + ringPosition.y;
            outPosition->z = lifted.z + ringPosition.z;
            return;
        }
    }

    // The formation's orientation from its forward vector, columns right, up, forward (the
    // shared tail of PlaceCruising / PlaceBuzzing): up = forward x right (each product stored
    // as a float), normalized.
    Matrix BuildColumnMatrix(Vector const& right, Vector const& forward, Vector* outUpRaw)
    {
        Vector up;
        up.x = (float)((double)right.z * forward.y -
                                  (double)right.y * forward.z);
        up.y = (float)((double)forward.z * right.x -
                                  (double)right.z * forward.x);
        up.z = (float)((double)right.y * forward.x -
                                  (double)forward.y * right.x);
        *outUpRaw = up;
        double const invUp = 1.0 / LengthX87(up);
        Matrix out;
        out.e[0][0] = right.x;
        out.e[0][1] = (float)(up.x * invUp);
        out.e[0][2] = forward.x;
        out.e[1][0] = right.y;
        out.e[1][1] = (float)(up.y * invUp);
        out.e[1][2] = forward.y;
        out.e[2][0] = right.z;
        out.e[2][1] = (float)(up.z * invUp);
        out.e[2][2] = forward.z;
        return out;
    }

    // Every block of the formation gets orientation.
    void SetBlocksOrientation(std::list<CContentNpcShipParams>* blocks, Matrix const& orientation)
    {
        for (std::list<CContentNpcShipParams>::iterator block = blocks->begin();
             block != blocks->end(); ++block)
        {
            block->Orientation = orientation;
        }
    }

    // Arrival method 1, out of a trade lane.
    // PickTradeLaneArrival with the offset 0 for the zones ahead of the ship
    // (SPAWN_ZONES_AHEAD), else 3750; the entry ring must be outside every exclusion sphere of
    // the request. Plan kind SPAWN_PLAN_TRADELANE with both rings, the leader at the arrival
    // point and orientation, and an OBJLIST_INSTANT_TRADELANE directive in front of the
    // leader's list.
    // Retail: 0x06f65d20
    bool PlaceOnTradeLane(SpawnRequest const* request, CSystemInfo* system, SystemZone* zone,
                          SpawnPlan* plan, std::list<CContentNpcShipParams>* blocks)
    {
        float const offset = request->ZoneList == SPAWN_ZONES_AHEAD ? 0.0f : 3750.0f;
        unsigned int ringID;
        unsigned int nextRingID;
        Vector position;
        Matrix orientation;
        PickTradeLaneArrival(system, zone, request, &ringID, &nextRingID, &position, &orientation,
                             &offset);
        if (ringID == 0)
            return false;

        Vector ringPosition;
        Matrix ringOrientation;
        pub::SpaceObj::GetLocation(ringID, ringPosition, ringOrientation);
        // Outside every sphere.
        if (!TestExclusionSpheres(&ringPosition, &request->ExclusionSpheres, &TRUE_VALUE, &FALSE_VALUE))
            return false;

        plan->RingID = ringID;
        plan->NextRingID = nextRingID;
        plan->Kind = SPAWN_PLAN_TRADELANE;
        CContentNpcShipParams& leader = blocks->front();
        leader.Position = position;
        leader.Orientation = orientation;

        RefHandle<CObjListDirective> directive;
        CreateObjListDirective(OBJLIST_INSTANT_TRADELANE, &directive.Pointer);
        static_cast<CObjListInstantTradelane*>(directive.Pointer)->SetLane(&ringID, offset,
                                                                           &nextRingID);
        AddLeaderDirective(&leader, directive);
        return true;
    }

    // Arrival methods 2..6, launched from a dock.
    // Only a formation of one ship. The object types come from methods
    // ARRIVAL_OBJECT_DOCKING_RING .. ARRIVAL_OBJECT_CAPITAL (docking ring, jump gate, station,
    // capital; an arrival drops rings and gates). Ships that can use moorings look within 4000
    // of the request and must not be nearer than 3500 (unless an arrival: not farther); other
    // ships look within 2700 (g_EncounterPlacementRange) and must be within it -- ships without
    // berths only when the type mask has a jump gate, airlock or jump hole; arrivals of ships
    // without moorings never launch. Three picks (PickDockTarget, excluding the previous pick);
    // each launcher must be outside the request's spheres and 2500 around the other players'
    // ships. Plan kind SPAWN_PLAN_DOCK with the launcher in DockTarget.
    // Retail: 0x06f65900
    bool PlaceAtDock(SpawnRequest const* request, CSystemInfo* system, SystemZone* zone,
                     std::vector<unsigned char> const* methods, SpawnPlan* plan,
                     unsigned int faction, std::list<CContentNpcShipParams>* blocks)
    {
        (void)zone;
        if (blocks->size() != 1)
            return false;

        unsigned char const* method = methods->data();
        unsigned int mask = (method[ARRIVAL_OBJECT_STATION] != 0 ? OBJ_STATION : 0u) |
                            (method[ARRIVAL_OBJECT_CAPITAL] != 0 ? OBJ_CAPITAL : 0u) |
                            (method[ARRIVAL_OBJECT_JUMP_GATE] != 0 ? OBJ_JUMP_GATE : 0u) |
                            (method[ARRIVAL_OBJECT_DOCKING_RING] != 0 ? OBJ_DOCKING_RING : 0u);
        CContentNpcShipParams const& block = blocks->front();
        if (request->Arrival)
            mask &= ~(OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE);

        bool tryFlag = true;
        bool nearFlag = false;
        float range = 0.0f;
        std::vector<unsigned int> const& classes = block.ClassIDs;
        if (Contains(classes, ID_CAN_USE_SMALL_MOORS) || Contains(classes, ID_CAN_USE_MEDIUM_MOORS) ||
            Contains(classes, ID_CAN_USE_LARGE_MOORS))
        {
            range = 4000.0f;
            nearFlag = false;
        }
        else if (Contains(classes, ID_CAN_USE_BERTHS))
        {
            if (request->Arrival)
            {
                tryFlag = false;
            }
            else
            {
                range = g_EncounterPlacementRange;
                nearFlag = true;
            }
        }
        else if (request->Arrival || (mask & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
        {
            tryFlag = false;
        }
        else
        {
            range = g_EncounterPlacementRange;
            nearFlag = true;
        }

        plan->DockTarget = 0;
        std::vector<SpacePopExclusionSphere> spheres;
        bool found = false;
        for (int tryValue = 0; tryValue < 3; ++tryValue)
        {
            if (found || !tryFlag)
                break;
            plan->DockTarget = system->PickDockTarget(&block.ClassIDs, &NO_SHIP_REP, &faction,
                                                      &plan->DockTarget,
                                                      &request->Placement.Position, range,
                                                      &mask);
            if ((plan->DockTarget & ID_VALUE_MASK) == 0)
                continue;
            Vector position;
            Matrix orientation;
            pub::SpaceObj::GetLocation(plan->DockTarget, position, orientation);
            // The spheres are gathered once (the request's, then the other players' ships).
            if (spheres.empty())
            {
                for (std::vector<SpacePopExclusionSphere>::const_iterator sphere =
                         request->ExclusionSpheres.begin();
                     sphere != request->ExclusionSpheres.end(); ++sphere)
                {
                    spheres.push_back(*sphere);
                }
                AddOtherPlayerSpheres(system, request, &spheres);
            }
            if (!TestExclusionSpheres(&position, &spheres, &TRUE_VALUE, &FALSE_VALUE))
                continue;

            Vector const& from = request->Placement.Position;
            double const dx = (double)position.x - from.x;
            double const dy = (double)position.y - from.y;
            double const dz = (double)position.z - from.z;
            double const distanceSq = (dz * dz + dy * dy) + dx * dx;
            if (nearFlag)
            {
                // Fails when range^2 is below it.
                if ((double)g_EncounterPlacementRange * g_EncounterPlacementRange <
                    distanceSq)
                    continue;
            }
            else if (!request->Arrival)
            {
                // Fails when it is below 3500^2.
                if (distanceSq < DOCK_LAUNCH_DISTANCE_SQ)
                    continue;
            }
            else
            {
                // Fails when it is above 3500^2.
                if (distanceSq > DOCK_LAUNCH_DISTANCE_SQ)
                    continue;
            }
            plan->Kind = SPAWN_PLAN_DOCK;
            found = true;
        }
        return found;
    }

    // Arrival method 7, cruising in. Exclusion
    // spheres: 2500 around the other players' ships, the request's, and one around the
    // request's position. A patrol-path leader (GUIDE_TYPE_PATROL_PATH; the description is not
    // null-tested) spawns on a random segment of the zone's path (FindSegmentSpawnPoint, sphere
    // 200 for arrivals, 2500 else; plan Path / PathTargetPoint / PathDirection); every other
    // formation on a sphere around the request (arrival: radius 100 + rand * 1775, sphere 100;
    // else around the position in 5 s, radius 2500 + rand * 50, looking from the position in
    // 7 s, sphere 2500) through FindSphereSpawnPoint (cylinder 2000 x 500). Plan kind
    // SPAWN_PLAN_CRUISE; every block faces the destination; the leader gets a GotoVec (500 on
    // a path, else 100).
    // Retail: 0x06f64800
    bool PlaceCruising(SpawnRequest const* request, CSystemInfo* system, SystemZone* zone,
                       double const* zoneCreationDistance, SpawnPlan* plan,
                       std::list<CContentNpcShipParams>* blocks)
    {
        std::vector<SpacePopExclusionSphere> spheres;
        std::vector<SystemZone*> zones;
        if (zone != nullptr)
            zones.push_back(zone);
        AddOtherPlayerSpheres(system, request, &spheres);
        for (std::vector<SpacePopExclusionSphere>::const_iterator sphere =
                 request->ExclusionSpheres.begin();
             sphere != request->ExclusionSpheres.end(); ++sphere)
        {
            spheres.push_back(*sphere);
        }

        Vector const& requestPosition = request->Placement.Position;
        Vector spawnPosition;
        Vector destination;
        bool found;
        bool const pathLeader = blocks->front().GuideDesc->Type == GUIDE_TYPE_PATROL_PATH;
        if (pathLeader)
        {
            // A zone with no path_label has no path, and a path that does not pass the zone
            // has no segment in it; the leader is then not placed by cruising.
            if (zone == nullptr)
                return false;
            PatrolPath* path = zone->GetPath();
            if (path == nullptr)
            {
                LogPathlessPatrolZone(system, zone, "no path_label");
                return false;
            }
            SpacePopExclusionSphere const around = {
                requestPosition.x, requestPosition.y, requestPosition.z,
                request->Arrival ? 200.0f : 2500.0f};
            spheres.push_back(around);
            std::vector<PatrolPathSegment> segments;
            path->GetZoneSegments(zone->ZoneID, &segments);
            if (segments.empty())
            {
                LogPathlessPatrolZone(system, zone, "its path has no segment in it");
                return false;
            }
            PatrolPathSegment const* segment =
                segments.data() + RandomIndex((int)segments.size());
            found = FindSegmentSpawnPoint(&spheres, nullptr, nullptr, &zones,
                                           (float)(*zoneCreationDistance),
                                           &requestPosition,
                                           &path->Points[(size_t)segment->FirstPoint],
                                           &path->Points[(size_t)segment->SecondPoint],
                                           &spawnPosition, &destination, &plan->PathDirection,
                                           system);
            if (found)
            {
                plan->Path = path;
                plan->PathTargetPoint =
                    plan->PathDirection == 1 ? segment->SecondPoint : segment->FirstPoint;
            }
        }
        else
        {
            Vector center;
            Vector lookFrom;
            float radius;
            if (request->Arrival)
            {
                radius = (float)((double)rand() * RAND_SCALE * 1775.0 + 100.0);
                center = requestPosition;
                lookFrom = requestPosition;
                SpacePopExclusionSphere const around = {
                    requestPosition.x, requestPosition.y, requestPosition.z, 100.0f};
                spheres.push_back(around);
            }
            else
            {
                radius = (float)((double)rand() * RAND_SCALE * 50.0 + 2500.0);
                center = Add(requestPosition, Scale(request->Velocity, 5.0f));
                Vector ahead;
                ahead.x = request->Velocity.x * 7.0f;
                ahead.y = request->Velocity.y * 7.0f;
                ahead.z = request->Velocity.z * 7.0f;
                lookFrom = Add(requestPosition, ahead);
                SpacePopExclusionSphere const around = {
                    requestPosition.x, requestPosition.y, requestPosition.z, 2500.0f};
                spheres.push_back(around);
            }
            found = FindSphereSpawnPoint(&spheres, nullptr, nullptr, &zones,
                                          (float)(*zoneCreationDistance), center, radius,
                                          lookFrom, 2000.0f, 500.0f, &spawnPosition, &destination,
                                          system);
        }
        if (!found)
            return false;

        plan->Position = spawnPosition;
        plan->Kind = SPAWN_PLAN_CRUISE;
        plan->Destination = destination;
        blocks->front().Position = spawnPosition;

        // Forward = (spawn - destination) normalized, the squares summed x, z, y.
        Vector const delta = SubtractVectors(spawnPosition, destination);
        double const invLength = 1.0 / std::sqrt(
            ((double)delta.x * delta.x + (double)delta.z * delta.z) +
            (double)delta.y * delta.y);
        Vector forward;
        forward.x = (float)(delta.x * invLength);
        forward.y = (float)(delta.y * invLength);
        forward.z = (float)(delta.z * invLength);
        // Right = (0,1,0) x forward, unrounded, scaled by the float reciprocal of its length
        // (the multiplications by 0 are kept for their NaN behaviour).
        double const y0 = (double)forward.y * 0.0f;
        double const rightX = forward.z - y0;
        double const rightY = (double)forward.x * 0.0f - (double)forward.z * 0.0f;
        double const rightZ = y0 - forward.x;
        float const invRight = (float)(
            1.0 / std::sqrt((rightX * rightX + rightY * rightY) + rightZ * rightZ));
        Vector right;
        right = {(float)(rightX * invRight), (float)(rightY * invRight),
                 (float)(rightZ * invRight)};
        Vector upRaw;
        Matrix const orientation = BuildColumnMatrix(right, forward, &upRaw);
        SetBlocksOrientation(blocks, orientation);

        // The leader's GotoVec to the destination.
        RefHandle<CObjListDirective> directive;
        CreateObjListDirective(OBJLIST_GOTO_VEC, &directive.Pointer);
        CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(directive.Pointer);
        objListGotoVec->Op.Priority = 1;
        // The guide type is read again from the leader's description (not null-tested).
        float const range = blocks->front().GuideDesc->Type == GUIDE_TYPE_PATROL_PATH ? 500.0f : 100.0f;
        objListGotoVec->SetDestination(&destination, range, -1.0f, 0, false, false);
        objListGotoVec->Op.FlyThrough = 1;
        AddLeaderDirective(&blocks->front(), directive);
        return true;
    }

    // Arrival method 8, buzzing the player. Exclusion
    // spheres: the request's, then 2500 around the other players' ships, and (not arrivals)
    // 2500 around the request's position. A ship slower than 5 gets a point on a sphere of
    // radius 2500 + rand * 50 around it; a moving one a point on a 45 sphere 150 above its
    // path (2500 + speed * 2.5 ahead), looking from 5000 behind it -- or, when that direction
    // is straight up / down, the stationary case around the ship looking from 5000 behind.
    // FindSphereSpawnPoint (cylinder 50 x 50). Plan kind SPAWN_PLAN_BUZZ; every block faces the
    // destination,
    // the leader is moved 50 along the up axis and gets a GotoVec (401) to the destination.
    // Retail: 0x06f64fc0
    bool PlaceBuzzing(SpawnRequest const* request, CSystemInfo* system, SystemZone* zone,
                      double const* zoneCreationDistance, SpawnPlan* plan,
                      std::list<CContentNpcShipParams>* blocks)
    {
        Vector velocity = request->Velocity;
        std::vector<SpacePopExclusionSphere> spheres;
        std::vector<SystemZone*> zones;
        // Not null-tested.
        zones.push_back(zone);
        for (std::vector<SpacePopExclusionSphere>::const_iterator sphere =
                 request->ExclusionSpheres.begin();
             sphere != request->ExclusionSpheres.end(); ++sphere)
        {
            spheres.push_back(*sphere);
        }
        AddOtherPlayerSpheres(system, request, &spheres);

        Vector const& requestPosition = request->Placement.Position;
        // |v| = |v|^2 * FastReciprocalSqrt(|v|^2).
        float const speedSq = (float)(
            ((double)velocity.x * velocity.x + (double)velocity.y * velocity.y) +
            (double)velocity.z * velocity.z);
        double const speed = FastReciprocalSqrt(speedSq) * speedSq;
        Vector center;
        Vector lookFrom;
        float radius;
        // Slow only when the speed is at most 5 (unordered counts as moving).
        if (speed <= 5.0)
        {
            center = requestPosition;
            lookFrom = requestPosition;
            radius = (float)((double)rand() * RAND_SCALE * 50.0 + 2500.0);
        }
        else
        {
            // The direction of travel.
            double const invSpeed = 1.0 / LengthX87(velocity);
            Vector direction;
            direction.x = (float)(velocity.x * invSpeed);
            direction.y = (float)(velocity.y * invSpeed);
            direction.z = (float)(velocity.z * invSpeed);
            // 2500 + speed * 2.5 ahead.
            float const speedSq2 = (float)(
                ((double)request->Velocity.x * request->Velocity.x +
                 (double)request->Velocity.y * request->Velocity.y) +
                (double)request->Velocity.z * request->Velocity.z);
            float const aheadDistance = (float)(
                FastReciprocalSqrt(speedSq2) * speedSq2 * 2.5 + 2500.0);
            Vector const ahead = Add(requestPosition, Scale(direction, aheadDistance));
            center = ahead;
            Vector const behind =
                SubtractVectors(requestPosition, Scale(direction, 5000.0f));
            lookFrom = behind;
            // The direction from behind to ahead, and right = (0,1,0) x it.
            Vector const track = SubtractVectors(ahead, behind);
            double const invTrack = 1.0 / LengthX87(track);
            Vector trackDirection;
            trackDirection.x = (float)(track.x * invTrack);
            trackDirection.y = (float)(track.y * invTrack);
            trackDirection.z = (float)(track.z * invTrack);
            double const y0 = (double)trackDirection.y * 0.0f;
            Vector right;
            right.x = (float)(trackDirection.z - y0);
            right.y = (float)((double)trackDirection.x * 0.0f -
                                         (double)trackDirection.z * 0.0f);
            right.z = (float)(y0 - trackDirection.x);
            // Straight up / down: every component exactly 0.0.
            if (right.x == 0.0 && right.y == 0.0 && right.z == 0.0)
            {
                center = requestPosition;
                radius = (float)((double)rand() * RAND_SCALE * 50.0 + 2500.0);
            }
            else
            {
                double const invRight = 1.0 / LengthX87(right);
                right.x = (float)(right.x * invRight);
                right.y = (float)(right.y * invRight);
                right.z = (float)(right.z * invRight);
                Vector up;
                up.x = (float)((double)trackDirection.y * right.z -
                                          (double)trackDirection.z * right.y);
                up.y = (float)((double)trackDirection.z * right.x -
                                          (double)trackDirection.x * right.z);
                up.z = (float)((double)trackDirection.x * right.y -
                                          (double)trackDirection.y * right.x);
                double const invUp = 1.0 / LengthX87(up);
                up.x = (float)(up.x * invUp);
                up.y = (float)(up.y * invUp);
                up.z = (float)(up.z * invUp);
                Vector const raise = Scale(up, 150.0f);
                center.x = center.x + raise.x;
                center.y = center.y + raise.y;
                center.z = center.z + raise.z;
                radius = 45.0f;
            }
        }
        if (!request->Arrival)
        {
            SpacePopExclusionSphere const around = {
                requestPosition.x, requestPosition.y, requestPosition.z, 2500.0f};
            spheres.push_back(around);
        }

        Vector spawnPosition;
        Vector destination;
        if (!FindSphereSpawnPoint(&spheres, nullptr, nullptr, &zones,
                                  (float)(*zoneCreationDistance), center, radius,
                                  lookFrom, 50.0f, 50.0f, &spawnPosition, &destination, system))
        {
            return false;
        }

        plan->Position = spawnPosition;
        plan->Kind = SPAWN_PLAN_BUZZ;
        plan->Destination = destination;
        CContentNpcShipParams& leader = blocks->front();
        leader.Position = spawnPosition;

        // Forward = (spawn - destination) normalized, right = (0,1,0) x forward stored as
        // floats, then normalized.
        Vector const delta = SubtractVectors(spawnPosition, destination);
        double const invLength = 1.0 / LengthX87(delta);
        Vector forward;
        forward.x = (float)(delta.x * invLength);
        forward.y = (float)(delta.y * invLength);
        forward.z = (float)(delta.z * invLength);
        double const y0 = (double)forward.y * 0.0f;
        Vector right;
        right.x = (float)(forward.z - y0);
        right.y = (float)((double)forward.x * 0.0f -
                                     (double)forward.z * 0.0f);
        right.z = (float)(y0 - forward.x);
        double const invRight = 1.0 / LengthX87(right);
        right.x = (float)(right.x * invRight);
        right.y = (float)(right.y * invRight);
        right.z = (float)(right.z * invRight);
        Vector upRaw;
        Matrix const orientation = BuildColumnMatrix(right, forward, &upRaw);
        SetBlocksOrientation(blocks, orientation);

        // The leader moves 50 along the (renormalized) up axis.
        double const invUp = 1.0 / LengthX87(upRaw);
        Vector up;
        up.x = (float)(upRaw.x * invUp);
        up.y = (float)(upRaw.y * invUp);
        up.z = (float)(upRaw.z * invUp);
        Vector const lift = Scale(up, 50.0f);
        leader.Position.x = leader.Position.x + lift.x;
        leader.Position.y = leader.Position.y + lift.y;
        leader.Position.z = leader.Position.z + lift.z;

        RefHandle<CObjListDirective> directive;
        CreateObjListDirective(OBJLIST_GOTO_VEC, &directive.Pointer);
        CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(directive.Pointer);
        objListGotoVec->SetDestination(&destination, 401.0f, -1.0f, 0, false, false);
        objListGotoVec->Op.Priority = 1;
        objListGotoVec->Op.FlyThrough = 1;
        AddLeaderDirective(&leader, directive);
        return true;
    }
} // namespace

// Retail: 0x06f65f10
bool __cdecl PlaceSpawnFormation(SpawnRequest const* request, CSystemInfo* system,
                                 SystemZone* zone, double const* zoneCreationDistance,
                                 std::vector<unsigned char> arrival, SpawnPlan* plan,
                                 unsigned int const* faction,
                                 std::list<CContentNpcShipParams>* blocks)
{
    std::vector<unsigned char> methods(arrival);
    if (request->Arrival)
    {
        // Arrivals may cruise in; unless the leader is a patrol-path
        // leader they may also buzz the player, but never come out of a trade lane.
        methods[ARRIVAL_CRUISE] = 1;
        CGuideDescBase const* desc = blocks->front().GuideDesc;
        if (desc == nullptr || desc->Type != GUIDE_TYPE_PATROL_PATH)
        {
            methods[ARRIVAL_BUZZ] = 1;
            methods[ARRIVAL_TRADELANE] = 0;
        }
    }

    while (plan->Kind == SPAWN_PLAN_NONE)
    {
        // No method left -> not placed.
        size_t index = 0;
        while (index < methods.size() && methods[index] == 0)
            ++index;
        if (index >= methods.size())
            return false;
        // A random start, then the next set method (wrapping).
        int const count = (int)methods.size();
        unsigned int pick = (unsigned int)(RandomIndex(count));
        while (methods[pick % (unsigned int)count] == 0)
            ++pick;
        switch (pick % (unsigned int)count)
        {
        case ARRIVAL_TRADELANE:
            PlaceOnTradeLane(request, system, zone, plan, blocks);
            methods[ARRIVAL_TRADELANE] = 0;
            break;
        case ARRIVAL_UNNAMED_2:
        case ARRIVAL_OBJECT_DOCKING_RING:
        case ARRIVAL_OBJECT_JUMP_GATE:
        case ARRIVAL_OBJECT_STATION:
        case ARRIVAL_OBJECT_CAPITAL:
            PlaceAtDock(request, system, zone, &methods, plan, *faction, blocks);
            methods[ARRIVAL_OBJECT_CAPITAL] = 0;
            methods[ARRIVAL_OBJECT_STATION] = 0;
            methods[ARRIVAL_OBJECT_JUMP_GATE] = 0;
            methods[ARRIVAL_OBJECT_DOCKING_RING] = 0;
            methods[ARRIVAL_UNNAMED_2] = 0;
            break;
        case ARRIVAL_CRUISE:
            PlaceCruising(request, system, zone, zoneCreationDistance, plan, blocks);
            methods[ARRIVAL_CRUISE] = 0;
            break;
        case ARRIVAL_BUZZ:
            PlaceBuzzing(request, system, zone, zoneCreationDistance, plan, blocks);
            methods[ARRIVAL_BUZZ] = 0;
            break;
        default:
            // Index 0 (never set by the arrival parser) or above ARRIVAL_BUZZ: nothing; the loop
            // goes on, as in the original.
            break;
        }
    }
    return plan->Kind != SPAWN_PLAN_NONE;
}

// Helpers local to this file.
namespace
{
    // The dock target picks of SetLeaderGuideTargets: the leader's classes, no ship
    // reputation, the leader's affiliation (fetched for each pick) and the dockable types.
    unsigned int PickLeaderDockTarget(CSystemInfo* system, CContentNpcShipParams* leader,
                                      unsigned int const* excludeID, Vector const* position,
                                      float range)
    {
        unsigned int const mask = OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_STATION | OBJ_AIRLOCK_GATE |
                                  OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING;
        unsigned int const affiliation = leader->ReputationHandle->GetAffiliation();
        return system->PickDockTarget(&leader->ClassIDs, &NO_SHIP_REP, &affiliation, excludeID,
                                      position, range, &mask);
    }

    // The point-index filter of SetLeaderGuideTargets: drops the indices outside
    // [first, last] (signed, the raw values: -1 is not remapped).
    void KeepPointsInRange(std::vector<int>* points, int first, int last)
    {
        std::vector<int>::iterator it = points->begin();
        while (it != points->end())
        {
            if (*it < first || *it > last)
                it = points->erase(it);
            else
                ++it;
        }
    }
} // namespace

// Retail: 0x06f63cc0
void __cdecl SetLeaderGuideTargets(CSystemInfo* system, SpawnPlan* plan,
                                   CContentNpcShipParams* leader)
{
    CGuideDesc* desc = static_cast<CGuideDesc*>(leader->GuideDesc.Pointer);
    bool const wander = desc->Type == GUIDE_TYPE_WANDER;
    // The original zeroes it per pick.
    Vector origin;
    origin = {0.0f, 0.0f, 0.0f};

    if (plan->Kind == SPAWN_PLAN_DOCK)
    {
        // Launched from a dock -- the launcher is the first target.
        unsigned int dockTarget = plan->DockTarget;
        unsigned int target2 = 0;
        if (wander)
        {
            target2 = dockTarget;
        }
        else if (plan->Path != nullptr)
        {
            PatrolPath* path = plan->Path;
            int first = -1;
            int last = -1;
            if ((path->Usage & PATH_USAGE_TRADE) != 0)
            {
                if (plan->PathDirection == 1)
                {
                    first = plan->PathTargetPoint;
                }
                else
                {
                    first = 0;
                    last = plan->PathTargetPoint;
                }
            }
            unsigned int const affiliation = leader->ReputationHandle->GetAffiliation();
            target2 = system->PickPathDockTarget(&leader->ClassIDs, &NO_SHIP_REP, &affiliation,
                                                 &dockTarget, path, first, last, 0.0f,
                                                 &ANY_OBJECT_TYPE);
            std::vector<int> points;
            path->GetObjectPointIndices(&target2, &points);
            KeepPointsInRange(&points, first, last);
            // The original picks from the list without an emptiness test. Its filter does not
            // treat -1 as open, so for a non-trade path and for direction 1 (last stays -1) the
            // list always ends up empty and the original reads a stale point index from it.
            // Here PathPoint stays -1 (no end point) for an empty list. The branch is not
            // reached: a dock plan never carries a path (the path is set with the cruise plan).
            if (!points.empty())
                plan->PathPoint = points.data()[RandomIndex((int)points.size())];
            if (target2 == 0)
                target2 = dockTarget;
        }
        else
        {
            target2 = PickLeaderDockTarget(system, leader, &dockTarget, &origin, -1.0f);
        }
        int const rep = leader->ReputationHandle->GetReputation();
        desc->SetTargets(&dockTarget, &target2, &leader->ClassIDs, &rep);
        return;
    }

    if (plan->Kind == SPAWN_PLAN_TRADELANE)
    {
        // Out of a trade lane.
        unsigned int target2 = 0;
        unsigned int target1 = 0;
        TradeLane* lane;
        system->FindTradeLaneByRing(&plan->RingID, &lane);
        int const order = system->GetTradeLaneRingOrder(&plan->RingID, &plan->NextRingID);
        Vector anchor;
        if (order == -1)
        {
            anchor = lane->StartPosition;
            target2 = PickLeaderDockTarget(system, leader, &NO_OBJECT_ID, &lane->EndPosition,
                                           20000.0f);
        }
        else if (order == 0)
        {
            return;
        }
        else if (order == 1)
        {
            anchor = lane->EndPosition;
            target2 = PickLeaderDockTarget(system, leader, &NO_OBJECT_ID, &lane->StartPosition,
                                           20000.0f);
        }

        if (wander)
        {
            if (target2 == 0)
                target2 = PickLeaderDockTarget(system, leader, &NO_OBJECT_ID, &origin, -1.0f);
            target1 = target2;
        }
        else
        {
            std::vector<TradeLane*> nearObject;
            system->FindTradeLanesNear(&anchor, 20000.0f, &nearObject);
            bool const oneLane = nearObject.size() == 1;
            // Below 0.5, or the only lane.
            if ((double)rand() * RAND_SCALE < 0.5 || oneLane)
                target1 = PickLeaderDockTarget(system, leader, &target2, &anchor, 20000.0f);
            std::vector<TradeLane*>::iterator own = std::find(nearObject.begin(), nearObject.end(), lane);
            if (own != nearObject.end())
                nearObject.erase(own);
            while (target1 == 0)
            {
                if (nearObject.empty())
                {
                    target1 = PickLeaderDockTarget(system, leader, &target2, &origin, -1.0f);
                    break;
                }
                int const pick = RandomIndex((int)nearObject.size());
                TradeLane* other = nearObject[(size_t)pick];
                Vector const toStart = Subtract(other->StartPosition, anchor);
                Vector const toEnd = Subtract(other->EndPosition, anchor);
                double const startSq = ((double)toStart.z * toStart.z +
                                        (double)toStart.y * toStart.y) +
                                       (double)toStart.x * toStart.x;
                double const endSq = ((double)toEnd.z * toEnd.z +
                                      (double)toEnd.y * toEnd.y) +
                                     (double)toEnd.x * toEnd.x;
                // The end only when it is farther.
                Vector const* farEnd = endSq > startSq ? &other->EndPosition : &other->StartPosition;
                target1 = PickLeaderDockTarget(system, leader, &target2, farEnd, 20000.0f);
                nearObject.erase(nearObject.begin() + pick);
            }
            if (target2 == 0)
                target2 = PickLeaderDockTarget(system, leader, &target1, &origin, -1.0f);
        }
        int const rep = leader->ReputationHandle->GetReputation();
        desc->SetTargets(&target2, &target1, &leader->ClassIDs, &rep);
        return;
    }

    // Cruising, buzzing, or not placed.
    unsigned int target1 = 0;
    unsigned int target2 = 0;
    PatrolPath* path = plan->Path;
    if (path != nullptr)
    {
        int const lastPoint = (int)path->Points.size() - 1;
        int first;
        int last;
        if ((path->Usage & PATH_USAGE_TRADE) != 0)
        {
            if (plan->PathDirection == 1)
            {
                first = plan->PathTargetPoint;
                last = lastPoint;
            }
            else
            {
                first = 0;
                last = plan->PathTargetPoint;
            }
        }
        else
        {
            first = 0;
            last = lastPoint;
        }
        unsigned int const affiliation = leader->ReputationHandle->GetAffiliation();
        target1 = system->PickPathDockTarget(&leader->ClassIDs, &NO_SHIP_REP, &affiliation,
                                             &NO_OBJECT_ID, path, first, last, 0.0f,
                                             &ANY_OBJECT_TYPE);
        std::vector<int> points;
        path->GetObjectPointIndices(&target1, &points);
        KeepPointsInRange(&points, first, last);
        // The ranges are those of PickPathDockTarget's own search, so the list is empty only
        // when no usable dock object was found (target1 == 0), where the original reads index
        // 0 of a null list and crashes. Here PathPoint stays -1 (no end point).
        if (!points.empty())
            plan->PathPoint = points.data()[RandomIndex((int)points.size())];

        // The second target's point range.
        int secondFirst;
        int secondLast;
        if (!path->Loop)
        {
            if ((path->Usage & PATH_USAGE_TRADE) != 0)
            {
                if (plan->PathDirection == 1)
                {
                    secondFirst = 0;
                    secondLast = plan->PathTargetPoint;
                }
                else
                {
                    secondFirst = plan->PathTargetPoint;
                    secondLast = lastPoint;
                }
            }
            else
            {
                secondFirst = 0;
                secondLast = lastPoint;
            }
        }
        else
        {
            secondFirst = plan->PathTargetPoint;
            secondLast = plan->PathPoint;
        }
        unsigned int const secondAffiliation = leader->ReputationHandle->GetAffiliation();
        target2 = system->PickPathDockTarget(&leader->ClassIDs, &NO_SHIP_REP, &secondAffiliation,
                                             &target1, path, secondFirst, secondLast, 5000.0f,
                                             &ANY_OBJECT_TYPE);
        if (target2 == 0)
            target2 = target1;
    }
    else
    {
        // Below 0.5 the first target is near the leader.
        if ((double)rand() * RAND_SCALE < 0.5)
            target1 = PickLeaderDockTarget(system, leader, &NO_OBJECT_ID, &leader->Position, 20000.0f);
        if (target1 == 0)
            target1 = PickLeaderDockTarget(system, leader, &NO_OBJECT_ID, &origin, -1.0f);
        target2 = PickLeaderDockTarget(system, leader, &target1, &origin, -1.0f);
    }
    if (wander)
    {
        if (target2 == 0)
            target2 = target1;
        else if (target1 == 0)
            target1 = target2;
    }
    int const rep = leader->ReputationHandle->GetReputation();
    desc->SetTargets(&target2, &target1, &leader->ClassIDs, &rep);
}
