// The placement of an encounter spawn: where a formation built by FEncounterParameters::
// SpawnFormation appears (out of a trade lane, launched from a dock, cruising in, or buzzing
// the player).
//
// PlaceSpawnFormation (FUN_06f65f10) picks one of the formation's arrival methods at random
// until one places the blocks and fills the FSpawnPlan (Guides.h): 1 trade lane, 2..6 dock
// launch, 7 cruising in, 8 buzzing. x87: retail keeps intermediate values in extended
// precision and rounds only on a float store; the port uses double for the unrounded values
// and float where retail stores a float.
//
// Retail: Content.dll, TU53 (06f61350-06f661f0).

#include "SpaceSupport/SpaceSupport.h"

#include "Core/ContentInternal.h"        // SubtractVectors (06eeaee0), FastReciprocalSqrt (06f5aeb0)
#include "Core/ContentPlayerState.h"     // FContentPlayerState, FContentPlayerShip (TU46)
#include "Core/ContentStaticIds.h"       // TU53's static ids (can_use_berths / *_moors)
#include "SpaceSupport/DockQueues.h"             // GetSpaceMathEngine (DAT_06fd1c70)
#include "Guides/Guides.h"                 // FGuideDescBase, FSpawnPlan
#include "Missions/MissionObjList.h"         // CreateObjListDirective, FObjListGotoVec, FObjListInstantTradelane
#include "NPCs/NpcShip.h"                // FContentNpcShipParams (TU43)
#include "Encounters/EncounterParams.h"         // EArrivalMethod
#include "Encounters/PatrolPaths.h"            // FPatrolPath, FPatrolPathSegment
#include "SpaceSupport/SpacePop.h"             // FSpawnRequest, FSpacePopExclusionSphere, SpacePopGetSolarDetection
#include "SpaceSupport/SpacePaths.h"             // IsSegmentClear (FUN_06f60e10)
#include "Universe/SystemInfo.h"             // FSystemInfo, FSystemZone, FTradeLaneRing, DistanceSquaredToSegment
#include "common_misc.h"            // random_inside_cylinder
#include "server_pub.h"
#include "x86math.h"                // Vector, Matrix

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <utility>

// The formation is built by TU29 FUN_06ef4eb0 (FEncounterParameters::SpawnFormation).

namespace
{
    // .rdata 06fbbb80: the ship reputation passed to the dock target picks (none).
    int const GNoShipRep = -1;
    // .rdata 06fbbb70: "no object" -- the excluded id of a first pick.
    unsigned int const GNoObjectId = 0;
    // .rdata 06fbbb7c: every object type (the path target picks of FUN_06f63cc0).
    unsigned int const GAnyObjectType = 0xffffffffu;
    // DAT_06fd0eb0 (static init LAB_06f62940 = 5000): how far from the spawn point a trade
    // lane ring must be to become the entry ring (FUN_06f62950, compared as an unsigned int64).
    unsigned int GTradeLaneEntryDistance = 5000;
    // DAT_06fbbc40: the clearance added to an object's squared radius (FUN_06f61350).
    float const GObjectClearanceSq = 90000.0f;
    // DAT_06fbbc54: the per-axis squared tolerance of "the walk reached a segment end".
    float const GSegmentEndToleranceSq = 0.01f;
    // DAT_06fbbc98: 3500^2, the dock-launch distance limit of FUN_06f65900.
    float const GDockLaunchDistanceSq = 12250000.0f;
    // DAT_06fb4448: 2^-15 (rand() to [0, 1)).
    float const GRandScale = 1.0f / 32768.0f;

    bool const GTrue = true;
    bool const GFalse = false;

    // FUN_06f0bb50 (thiscall): sqrt((x^2 + y^2) + z^2) on the x87 stack.
    double VectorLength(Vector const& V)
    {
        return std::sqrt((static_cast<double>(V.x) * V.x + static_cast<double>(V.y) * V.y) +
                         static_cast<double>(V.z) * V.z);
    }

    // The inline form: the components subtracted in place and stored through the
    // Vector(x, y, z) ctor FUN_06eb7810. The call sites of FUN_06eeaee0 use SubtractVectors.
    Vector Subtract(Vector const& A, Vector const& B)
    {
        Vector Out;
        Out.x = A.x - B.x;
        Out.y = A.y - B.y;
        Out.z = A.z - B.z;
        return Out;
    }

    // FUN_06f0bb80 (cdecl): *Out = A + B, each component stored as a float.
    Vector Add(Vector const& A, Vector const& B)
    {
        Vector Out;
        Out.x = A.x + B.x;
        Out.y = A.y + B.y;
        Out.z = A.z + B.z;
        return Out;
    }

    // FUN_06f60760 (cdecl): *Out = V * Scale, each product stored as a float.
    Vector Scale(Vector const& V, float Factor)
    {
        Vector Out;
        Out.x = Factor * V.x;
        Out.y = Factor * V.y;
        Out.z = Factor * V.z;
        return Out;
    }

    // std::find over a class list (FUN_06eb5f30 against the vector's end).
    bool HasClass(std::vector<unsigned int> const& Classes, unsigned int ClassId)
    {
        return std::find(Classes.begin(), Classes.end(), ClassId) != Classes.end();
    }

    // The "(rand() * Count) >> 15" index idiom (signed division).
    int RandIndex(int Count)
    {
        return (rand() * Count) / 32768;
    }

    // The "(rand() << 1) >> 15" coin of FUN_06f61800 / FUN_06f62ab0: 0 or 1.
    int RandCoin()
    {
        return (rand() * 2) / 32768;
    }

    // The exclusion spheres of the other players' ships (2500 around each ship that is not
    // the request's), appended in player order. Inline in FUN_06f64800, FUN_06f64fc0 and
    // FUN_06f65900.
    void AddOtherPlayerSpheres(FSystemInfo* System, FSpawnRequest const* Request,
                               std::vector<FSpacePopExclusionSphere>* Spheres)
    {
        std::vector<FContentPlayerState*>* Players = System->GetPlayers();          // FUN_06f78ee0
        for (std::vector<FContentPlayerState*>::iterator Player = Players->begin();
             Player != Players->end(); ++Player)
        {
            FContentPlayerShip* Ship = (*Player)->ShipObject;
            if (Ship == nullptr || Ship->SpaceObjId == Request->PlayerShip->SpaceObjId)
                continue;
            Vector Position;
            Ship->GetPosition(&Position);                                           // FUN_06eb70f0
            FSpacePopExclusionSphere const Sphere = {Position.x, Position.y, Position.z, 2500.0f};
            Spheres->push_back(Sphere);                                             // FUN_06f695a0
        }
    }

    // The spawner's directive insert: the new directive goes in front of the leader block's
    // list (FUN_06f1e390 at FUN_06f1df30's begin, or the same insert inlined), AddRef'ed
    // through the holder's pointer; the holder releases the creating reference.
    void AddLeaderDirective(FContentNpcShipParams* Leader, FObjListDirective* Directive)
    {
        Leader->Directives.Items.push_front(Directive);
        Directive->AddRef();
    }

    // FUN_06f61350 (cdecl): false when an object of the system (a scan of
    // 300 around Position, type 0x7f0000, 64 at most) is nearer than its radius plus 300
    // (squared radius + 90000 above the squared distance).
    bool IsClearOfObjects(Vector const* Position, FSystemInfo* System)
    {
        unsigned int const SystemId = System->SystemId;
        unsigned int Ids[0x40];
        unsigned int Count;
        pub::System::ScanObjects(SystemId, Ids, 0x40, *Position, 300.0f, OBJ_SHIP_MASK, Count);
        for (unsigned int Index = 0; Index < Count; ++Index)
        {
            float Radius;
            Vector Center;
            if (pub::SpaceObj::GetRadius(Ids[Index], Radius, Center) != 0)
                continue;
            float const RadiusSq = Radius * Radius;                                 // stored as float
            double const Dx = static_cast<double>(Position->x) - Center.x;
            double const Dy = static_cast<double>(Position->y) - Center.y;
            double const Dz = static_cast<double>(Position->z) - Center.z;
            double const DistanceSq = (Dz * Dz + Dx * Dx) + Dy * Dy;
            if (static_cast<double>(RadiusSq) + GObjectClearanceSq > DistanceSq)
                return false;
        }
        return true;
    }

    // FUN_06f61570 (cdecl): Out[256] = Center + *Radius * the unit
    // directions of a 16 x 16 polar grid (polar angle i * pi/16, azimuth j * pi/8; entry
    // j * 16 + i). The table is a function-local static (guard DAT_06fd1ab8 with the atexit
    // dtor FUN_06f616d0, an empty body) built once (flag DAT_06fd0eb4).
    void GetSpherePoints(Vector const* Center, float const* Radius, Vector* Out)
    {
        static Vector Directions[256];                                              // DAT_06fd0eb8
        static bool bDirectionsBuilt = false;                                       // DAT_06fd0eb4
        if (!bDirectionsBuilt)
        {
            for (int Polar = 0; Polar < 16; ++Polar)
            {
                double const PolarAngle = Polar * static_cast<double>(0.19634954631328583f); // DAT_06fbbc50
                double const SinPolar = std::sin(PolarAngle);
                float const CosPolar = static_cast<float>(std::cos(PolarAngle));
                for (int Azimuth = 0; Azimuth < 16; ++Azimuth)
                {
                    double const AzimuthAngle = Azimuth * 0.39269909262657166;       // DAT_06fbbc48
                    Vector& Direction = Directions[Azimuth * 16 + Polar];
                    Direction.x = static_cast<float>(std::cos(AzimuthAngle) * SinPolar);
                    Direction.y = static_cast<float>(std::sin(AzimuthAngle) * SinPolar);
                    Direction.z = CosPolar;
                }
            }
            bDirectionsBuilt = true;
        }
        for (int Index = 0; Index < 256; ++Index)
        {
            double const R = *Radius;
            // x is added unrounded; y and z are stored as floats first.
            float const Y = static_cast<float>(R * Directions[Index].y);
            float const Z = static_cast<float>(R * Directions[Index].z);
            Out[Index].x = static_cast<float>(R * Directions[Index].x + Center->x);
            Out[Index].y = Y + Center->y;
            Out[Index].z = Z + Center->z;
        }
    }

    // From FUN_06f61800: every axis of Point is within the squared tolerance of End (<= on
    // each compare, unordered fails).
    bool IsAtSegmentEnd(Vector const& Point, Vector const& End)
    {
        double const Dx = static_cast<double>(Point.x) - End.x;
        double const Dy = static_cast<double>(Point.y) - End.y;
        double const Dz = static_cast<double>(Point.z) - End.z;
        return Dx * Dx <= GSegmentEndToleranceSq && Dy * Dy <= GSegmentEndToleranceSq &&
               Dz * Dz <= GSegmentEndToleranceSq;
    }

    // FUN_06f61800 (cdecl): a spawn point on the segment
    // SegmentStart-SegmentEnd. The walk starts at the segment point nearest to Position and
    // steps 200 towards one end chosen at random (up to 15 points); the second and third pass
    // walk the other way. A point must be inside every InsideSpheres sphere, outside every
    // OutsideSpheres sphere, within MaxZoneDistance of every NearZones zone (unless it is -1),
    // outside every AvoidZones zone, have no object within 200 (solar detection only) and be
    // clear of objects. *OutTarget = the end walked towards, *OutDirection = -1 / 1 (the
    // second pass flips both).
    bool FindSegmentSpawnPoint(std::vector<FSpacePopExclusionSphere> const* OutsideSpheres,
                               std::vector<FSpacePopExclusionSphere> const* InsideSpheres,
                               std::vector<FSystemZone*> const* AvoidZones,
                               std::vector<FSystemZone*> const* NearZones, float MaxZoneDistance,
                               Vector const* Position, Vector const* SegmentStart,
                               Vector const* SegmentEnd, Vector* OutPosition, Vector* OutTarget,
                               int* OutDirection, FSystemInfo* System)
    {
        Vector Closest;
        DistanceSquaredToSegment(Position, SegmentStart, SegmentEnd, &Closest);    // FUN_06f611a0
        Vector const Delta = Subtract(*SegmentEnd, *SegmentStart);                  // FUN_06eb7810
        double const InvLength = 1.0 / std::sqrt(
            (static_cast<double>(Delta.x) * Delta.x + static_cast<double>(Delta.y) * Delta.y) +
            static_cast<double>(Delta.z) * Delta.z);                                // DAT_06fb5810
        Vector Step;
        Step.x = static_cast<float>(Delta.x * InvLength);
        Step.y = static_cast<float>(Delta.y * InvLength);
        Step.z = static_cast<float>(Delta.z * InvLength);

        Vector Far;
        if (RandCoin() != 0)
        {
            Step = Scale(Step, 200.0f);                                             // DAT_06fb8578
            *OutDirection = -1;
            *OutTarget = *SegmentStart;
            Far = *SegmentEnd;
        }
        else
        {
            Step = Scale(Step, -200.0f);                                            // DAT_06fbbc58
            *OutDirection = 1;
            *OutTarget = *SegmentEnd;
            Far = *SegmentStart;
        }

        bool bFound = false;
        for (int Pass = 0; Pass <= 2 && !bFound; ++Pass)
        {
            if (Pass == 1)
            {
                *OutTarget = Far;
                Step = Scale(Step, -1.0f);                                          // DAT_06fb5e84
                *OutDirection = -*OutDirection;
            }
            for (int StepIndex = 0; StepIndex < 15; ++StepIndex)
            {
                Vector Offset;                                                      // FUN_06eb7810
                Offset.x = static_cast<float>(static_cast<double>(Step.x) * StepIndex);
                Offset.y = static_cast<float>(static_cast<double>(Step.y) * StepIndex);
                Offset.z = static_cast<float>(static_cast<double>(Step.z) * StepIndex);
                *OutPosition = Add(Offset, Closest);

                Vector OnSegment;
                DistanceSquaredToSegment(OutPosition, SegmentStart, SegmentEnd, &OnSegment);
                // The walk left the segment at an end -> next pass.
                if (IsAtSegmentEnd(OnSegment, *SegmentStart) || IsAtSegmentEnd(OnSegment, *SegmentEnd))
                    break;

                if (!TestExclusionSpheres(OutPosition, InsideSpheres, &GTrue, &GTrue))
                    continue;
                if (!TestExclusionSpheres(OutPosition, OutsideSpheres, &GTrue, &GFalse))
                    continue;

                bool bZoneFailed = false;
                if (NearZones != nullptr)
                {
                    for (std::vector<FSystemZone*>::const_iterator Zone = NearZones->begin();
                         Zone != NearZones->end(); ++Zone)
                    {
                        // -1 turns the distance test off.
                        if (MaxZoneDistance == -1.0f)
                            continue;
                        if (pub::Zone::GetDistance((*Zone)->ZoneId, *OutPosition) > MaxZoneDistance)
                        {
                            bZoneFailed = true;
                            break;
                        }
                    }
                }
                if (bZoneFailed)
                    continue;
                if (AvoidZones != nullptr)
                {
                    for (std::vector<FSystemZone*>::const_iterator Zone = AvoidZones->begin();
                         Zone != AvoidZones->end(); ++Zone)
                    {
                        // Inside or on the zone (1.0 = DAT_06fb70c0).
                        if (pub::Zone::ClassifyPoint((*Zone)->ZoneId, *OutPosition) <= 1.0)
                        {
                            bZoneFailed = true;
                            break;
                        }
                    }
                }
                if (bZoneFailed)
                    continue;

                if (SpacePopGetSolarDetection())                                    // FUN_06f5a7e0
                {
                    unsigned int const SystemId = System->SystemId;
                    unsigned int Ids[0x20];
                    unsigned int Count;
                    pub::System::ScanObjects(SystemId, Ids, 0x20, *OutPosition, 200.0f,
                                             OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK, Count);
                    if (Count != 0)
                        continue;
                }
                if (IsClearOfObjects(OutPosition, System))                           // FUN_06f61350
                {
                    bFound = true;
                    break;
                }
            }
        }
        return bFound;
    }

    // FUN_06f61cb0 (cdecl): a spawn point on the sphere of
    // Radius around Center (GetSpherePoints) whose height is within CylinderHeight / 2 of
    // LookFrom's, inside every InsideSpheres sphere and outside every OutsideSpheres sphere;
    // the candidates are drawn at random. Each draw must be within MaxZoneDistance of every
    // NearZones zone (unless -1); then two attempts look for *OutFrom = LookFrom + a random
    // point of the cylinder (CylinderRadius, CylinderHeight) at the candidate's height with no
    // object within 200 of it (solar detection only; up to four draws), a clear segment to the
    // candidate and a candidate clear of objects. AvoidZones is queried (ClassifyPoint up to the
    // first zone the point is in) but its result is not used.
    bool FindSphereSpawnPoint(std::vector<FSpacePopExclusionSphere> const* OutsideSpheres,
                              std::vector<FSpacePopExclusionSphere> const* InsideSpheres,
                              std::vector<FSystemZone*> const* AvoidZones,
                              std::vector<FSystemZone*> const* NearZones, float MaxZoneDistance,
                              Vector Center, float Radius, Vector LookFrom, float CylinderRadius,
                              float CylinderHeight, Vector* OutPosition, Vector* OutFrom,
                              FSystemInfo* System)
    {
        Vector Points[256];
        GetSpherePoints(&Center, &Radius, Points);                                  // FUN_06f61570
        std::vector<std::pair<unsigned int, unsigned int>> Candidates;
        Candidates.reserve(256);
        double const HalfHeight = CylinderHeight * 0.5;                             // DAT_06fb74e0
        double const MaxHeight = LookFrom.y + HalfHeight;
        for (unsigned int Polar = 0; Polar < 16; ++Polar)
        {
            for (unsigned int Azimuth = 0; Azimuth < 16; ++Azimuth)
            {
                *OutPosition = Points[Polar * 16 + Azimuth];
                bool bFits = true;
                if (OutPosition->y > MaxHeight)
                    bFits = false;
                else if (LookFrom.y - HalfHeight > OutPosition->y)
                    bFits = false;
                if (!TestExclusionSpheres(OutPosition, InsideSpheres, &GTrue, &GTrue))
                    bFits = false;
                if (TestExclusionSpheres(OutPosition, OutsideSpheres, &GTrue, &GFalse) && bFits)
                    Candidates.push_back(std::make_pair(Polar, Azimuth));            // FUN_06f96770
            }
        }

        bool bFound = false;
        while (!Candidates.empty() && !bFound)
        {
            // floor(rand() * 2^-15 * (count - 1) + 0.5), then ftol.
            double const Scaled = std::floor(
                static_cast<double>(rand()) * GRandScale *
                    static_cast<double>(static_cast<long long>(Candidates.size() - 1)) +
                0.5);
            size_t const Pick = static_cast<size_t>(static_cast<int>(Scaled));
            *OutPosition = Points[Candidates[Pick].first * 16 + Candidates[Pick].second];
            Candidates.erase(Candidates.begin() + static_cast<std::ptrdiff_t>(Pick));

            bool bZoneFailed = false;
            if (NearZones != nullptr)
            {
                for (std::vector<FSystemZone*>::const_iterator Zone = NearZones->begin();
                     Zone != NearZones->end(); ++Zone)
                {
                    if (MaxZoneDistance == -1.0f)
                        continue;
                    if (pub::Zone::GetDistance((*Zone)->ZoneId, *OutPosition) > MaxZoneDistance)
                    {
                        bZoneFailed = true;
                        break;
                    }
                }
            }
            if (bZoneFailed)
                continue;
            if (AvoidZones != nullptr)
            {
                // Retail quirk: both exits of this loop continue the same way.
                for (std::vector<FSystemZone*>::const_iterator Zone = AvoidZones->begin();
                     Zone != AvoidZones->end(); ++Zone)
                {
                    if (pub::Zone::ClassifyPoint((*Zone)->ZoneId, *OutPosition) <= 1.0)
                        break;
                }
            }

            for (int Attempt = 1; Attempt < 3 && !bFound; ++Attempt)
            {
                unsigned int Tries = 0;
                bool bScanClear;
                do
                {
                    Vector const Offset = random_inside_cylinder(CylinderRadius, CylinderHeight);
                    OutFrom->x = LookFrom.x + Offset.x;
                    OutFrom->y = LookFrom.y + Offset.y;
                    OutFrom->z = LookFrom.z + Offset.z;
                    OutFrom->y = OutPosition->y;
                    ++Tries;
                    bScanClear = true;
                    if (SpacePopGetSolarDetection())                                // FUN_06f5a7e0
                    {
                        unsigned int const SystemId = System->SystemId;
                        unsigned int Ids[0x20];
                        unsigned int Count;
                        pub::System::ScanObjects(SystemId, Ids, 0x20, *OutFrom, 200.0f,
                                                 OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK, Count);
                        if (Count != 0)
                            bScanClear = false;
                    }
                } while (!bScanClear && Tries <= 3);
                // A fourth draw fails even when its scan is clear.
                if (bScanClear && Tries <= 3 && IsSegmentClear(OutFrom, OutPosition, System) &&
                    IsClearOfObjects(OutPosition, System))
                {
                    bFound = true;
                }
            }
        }
        return bFound;
    }

    // FUN_06f62950 (cdecl, recursive): from ring *Index along *Direction,
    // the first ring that has a ring behind it (Index - Direction) and lies farther than 5000
    // from *Position (distance by the reciprocal square root estimate); -1 / -1 and false when
    // the walk leaves the lane.
    bool FindLaneEntryRings(std::vector<FTradeLaneRing> const* Rings, int const* Index,
                            int const* Direction, Vector const* Position, int* OutRing,
                            int* OutPrevRing)
    {
        unsigned int const Count = static_cast<unsigned int>(Rings->size());
        int const Current = *Index;
        if (static_cast<unsigned int>(Current) >= Count)
        {
            *OutRing = -1;
            *OutPrevRing = -1;
            return false;
        }
        Vector const RingPosition = (*Rings)[static_cast<size_t>(Current)].Position;
        bool bCheck = false;
        if (*Direction == 1 && Current != 0)
            bCheck = true;
        else if (*Direction == -1 && static_cast<unsigned int>(Current) < Count - 1)
            bCheck = true;
        if (bCheck)
        {
            double const Dx = static_cast<double>(RingPosition.x) - Position->x;
            double const Dy = static_cast<double>(RingPosition.y) - Position->y;
            double const Dz = static_cast<double>(RingPosition.z) - Position->z;
            double const LengthSq = (Dz * Dz + Dy * Dy) + Dx * Dx;
            float const LengthSqF = static_cast<float>(LengthSq);
            int Bits;
            std::memcpy(&Bits, &LengthSqF, sizeof(Bits));
            Bits = 0x5f3759df - (Bits >> 1);
            float Guess;
            std::memcpy(&Guess, &Bits, sizeof(Guess));
            double const Length =
                ((1.5f - static_cast<double>(Guess) * Guess * LengthSq * 0.5f) * Guess) * LengthSq;
            // Found when 5000 (DAT_06fd0eb0, loaded as an unsigned 64-bit value) is below it.
            if (static_cast<double>(GTradeLaneEntryDistance) < Length)
            {
                *OutRing = Current;
                *OutPrevRing = Current - *Direction;
                return true;
            }
        }
        int const Next = Current + *Direction;
        return FindLaneEntryRings(Rings, &Next, Direction, Position, OutRing, OutPrevRing);
    }

    // FUN_06f62ab0 (cdecl): the entry rings of one lane for the request
    // (FindLaneEntryRings from the ring nearest to the request's position -- the scan stops
    // when the distances start to grow --, towards the lane's far end, or a random way from a
    // middle ring). The result also depends on the lane end the ships come from: when a
    // player's ship is within 4000 of it, sees it (4000, 70 degrees) or has a +0x124 object
    // within 4000 of it, the result is !bMiddle, otherwise bMiddle (the request is not the
    // heartbeat population at the ship, or the ship is in a lane zone and the nearest ring is
    // not an end ring).
    bool PickLaneEntry(FSystemInfo* System, std::vector<FTradeLaneRing> const* Rings,
                       FSpawnRequest const* Request, bool const* bInLaneZone, int* OutRing,
                       int* OutPrevRing)
    {
        Vector const& Position = Request->Placement.Position;
        int Nearest = -1;
        float NearestDistanceSq = -1.0f;
        int Index = 0;
        for (std::vector<FTradeLaneRing>::const_iterator Ring = Rings->begin(); Ring != Rings->end();
             ++Ring, ++Index)
        {
            double const Dx = static_cast<double>(Position.x) - Ring->Position.x;
            double const Dy = static_cast<double>(Position.y) - Ring->Position.y;
            double const Dz = static_cast<double>(Position.z) - Ring->Position.z;
            double const DistanceSq = (Dz * Dz + Dy * Dy) + Dx * Dx;
            // The first ring, or a nearer one, is taken; a farther one ends the scan; an equal
            // one goes on.
            if (NearestDistanceSq == -1.0f || static_cast<double>(NearestDistanceSq) > DistanceSq)
            {
                Nearest = Index;
                NearestDistanceSq = static_cast<float>(DistanceSq);
            }
            else if (static_cast<double>(NearestDistanceSq) < DistanceSq)
            {
                break;
            }
        }

        int const LastRing = static_cast<int>(Rings->size()) - 1;
        bool bMiddle;
        if (Request->ZoneList != kSpawnZonesAtShip)
            bMiddle = true;
        else if (!*bInLaneZone || Nearest == 0 || Nearest == LastRing)
            bMiddle = false;
        else
            bMiddle = true;

        Vector End;
        if (Nearest == 0)
        {
            int Start = 0;
            int Direction = 1;
            if (!FindLaneEntryRings(Rings, &Start, &Direction, &Position, OutRing, OutPrevRing))
                return false;
            End = Rings->front().Position;
        }
        else if (Nearest == LastRing)
        {
            int Start = Nearest;
            int Direction = -1;
            if (!FindLaneEntryRings(Rings, &Start, &Direction, &Position, OutRing, OutPrevRing))
                return false;
            End = Rings->back().Position;
        }
        else
        {
            int FirstDirection;
            int SecondDirection;
            if (RandCoin() == 1)
            {
                FirstDirection = 1;
                SecondDirection = -1;
            }
            else
            {
                FirstDirection = -1;
                SecondDirection = 1;
            }
            int Start = Nearest;
            if (!FindLaneEntryRings(Rings, &Start, &FirstDirection, &Position, OutRing, OutPrevRing))
            {
                int SecondStart = Nearest;
                if (!FindLaneEntryRings(Rings, &SecondStart, &SecondDirection, &Position, OutRing,
                                        OutPrevRing))
                {
                    return false;
                }
            }
            End = *OutPrevRing > *OutRing ? Rings->back().Position : Rings->front().Position;
        }

        float Radius = 4000.0f;
        float NearestPlayerSq;
        if (System->IsPlayerShipNear(&End, &Radius, &NearestPlayerSq))              // FUN_06f72dd0
            return !bMiddle;
        float MaxDistance = 4000.0f;
        float ConeAngle = 70.0f;
        if (System->IsSeenByPlayerShip(&End, &MaxDistance, &ConeAngle))             // FUN_06f730c0
            return !bMiddle;
        float ObjectRadius = 4000.0f;
        if (System->IsNearPlayerTradeLaneEndRing(&End, &ObjectRadius))                // FUN_06f73130
            return !bMiddle;
        return bMiddle;
    }

    // The ring-list pick of FUN_06f62f50 (inlined twice): the only list, or
    // (rand() * count) >> 15.
    std::vector<std::vector<FTradeLaneRing>>::iterator
    PickLane(std::vector<std::vector<FTradeLaneRing>>* Lanes)
    {
        int const Count = static_cast<int>(Lanes->size());
        int const Pick = Count - 1 == 0 ? 0 : RandIndex(Count);
        return Lanes->begin() + Pick;
    }

    // FUN_06f62f50 (cdecl): the trade-lane arrival point. The ring lists
    // of the lanes within 5000 of the request (in a lane zone of the heartbeat population at
    // the ship: only lanes whose first ring is in that zone) are tried in random order; a
    // lane's entry rings come from PickLaneEntry. The exit point is *Offset beyond the entry
    // ring along its z axis (or behind it, when the lane runs the other way) -- rejected when a
    // ship travelling that way is within 15000 of it or, near a lane end, one left less than 7 s
    // ago. On success *OutRingId / *OutNextRingId are the entry ring and the one before it,
    // *OutPosition is 255 above the exit point, *OutOrientation the ring's orientation (turned
    // around for the reverse direction). *OutRingId stays 0 when no lane works.
    void PickTradeLaneArrival(FSystemInfo* System, FSystemZone* Zone, FSpawnRequest const* Request,
                              unsigned int* OutRingId, unsigned int* OutNextRingId,
                              Vector* OutPosition, Matrix* OutOrientation, float const* Offset)
    {
        std::vector<std::vector<FTradeLaneRing>> Lanes;
        *OutRingId = 0;
        bool bInLaneZone;
        if (Zone != nullptr && Zone->bTradelane && Request->ZoneList == kSpawnZonesAtShip)
        {
            bInLaneZone = true;
            System->FindTradeLaneRingListsNear(&Request->Placement.Position, 5000.0f, &Lanes); // FUN_06f76970
            std::vector<std::vector<FTradeLaneRing>>::iterator Lane = Lanes.begin();
            while (Lane != Lanes.end())
            {
                // The first ring in or on the zone (<= 1.0, unordered too) keeps it.
                if (!(pub::Zone::ClassifyPoint(Zone->ZoneId, Lane->front().Position) > 1.0f))
                    ++Lane;
                else
                    Lane = Lanes.erase(Lane);                                       // FUN_06f69830
            }
        }
        else
        {
            bInLaneZone = false;
            System->FindTradeLaneRingListsNear(&Request->Placement.Position, 5000.0f, &Lanes);
        }
        if (Lanes.empty())
            return;

        for (;;)
        {
            // An emptied list clears both ring ids.
            if (Lanes.empty())
            {
                *OutNextRingId = 0;
                *OutRingId = 0;
                return;
            }
            std::vector<std::vector<FTradeLaneRing>>::iterator Lane = PickLane(&Lanes);
            int RingIndex;
            int PrevRingIndex;
            while (!PickLaneEntry(System, &*Lane, Request, &bInLaneZone, &RingIndex, &PrevRingIndex))
            {
                Lanes.erase(Lane);                                                  // FUN_06f69830
                if (Lanes.empty())
                {
                    *OutNextRingId = 0;
                    *OutRingId = 0;
                    return;
                }
                Lane = PickLane(&Lanes);
            }

            std::vector<FTradeLaneRing> const& Rings = *Lane;
            Vector RingPosition;
            Matrix RingOrientation;
            pub::SpaceObj::GetLocation(Rings[static_cast<size_t>(RingIndex)].ObjectId, RingPosition,
                                       RingOrientation);
            *OutRingId = Rings[static_cast<size_t>(RingIndex)].ObjectId;
            Vector PrevPosition;
            Matrix PrevOrientation;
            pub::SpaceObj::GetLocation(Rings[static_cast<size_t>(PrevRingIndex)].ObjectId,
                                       PrevPosition, PrevOrientation);
            Vector const LaneDirection = SubtractVectors(PrevPosition, RingPosition);
            *OutNextRingId = Rings[static_cast<size_t>(PrevRingIndex)].ObjectId;

            // The entry ring is next to a lane end.
            bool bNearLaneEnd = false;
            if (PrevRingIndex < RingIndex)
            {
                bNearLaneEnd = RingIndex == 1 || RingIndex == 2;
            }
            else if (PrevRingIndex > RingIndex)
            {
                int const Count = static_cast<int>(Rings.size());
                bNearLaneEnd = RingIndex == Count - 2 || RingIndex == Count - 3;
            }

            Matrix const RingMatrix = RingOrientation;
            double const Dot = (static_cast<double>(LaneDirection.x) * RingOrientation.E[0][2] +
                                static_cast<double>(LaneDirection.y) * RingOrientation.E[1][2]) +
                               static_cast<double>(LaneDirection.z) * RingOrientation.E[2][2];
            bool const bForward = Dot < 0.0;
            int const Direction = bForward ? 1 : -1;

            Vector Local;
            Local.x = 0.0f;
            Local.y = 0.0f;
            Local.z = bForward ? -*Offset : *Offset;
            Vector Rotated;
            GetSpaceMathEngine()->TransformMatrix(Rotated, RingMatrix, Local);
            Vector ExitPoint;
            ExitPoint.x = Rotated.x + RingPosition.x;
            ExitPoint.y = Rotated.y + RingPosition.y;
            ExitPoint.z = Rotated.z + RingPosition.z;

            int LeaveDirection = Direction;
            float const LeaveTime =
                static_cast<float>(System->GetTimeSinceLaneLeave(&LeaveDirection, OutRingId)); // FUN_06f78070
            float ShipDistance = 0.0f;
            int ShipDirection = Direction;
            bool bReject = false;
            // A ship within 15000 (DAT_06fbbc60) either way.
            if (System->GetLaneShipDistance(&ShipDirection, OutRingId, &ExitPoint, &ShipDistance) && // FUN_06f77e70
                !(std::fabs(static_cast<double>(ShipDistance)) > 15000.0))
            {
                bReject = true;
            }
            // Near a lane end, a ship left less than 7 s ago (a negative time accepts).
            else if (bNearLaneEnd && !(LeaveTime >= 7.0f) && !(LeaveTime < 0.0f))
            {
                bReject = true;
            }
            if (bReject)
            {
                Lanes.erase(Lane);
                continue;
            }

            Vector Lift;
            Lift.x = 0.0f;
            if (bForward)
            {
                Lift.y = 255.0f;
                Lift.z = -*Offset;
                *OutOrientation = RingOrientation;
            }
            else
            {
                // The ring's orientation with its first and third columns negated; the lift is
                // taken from the ring's own orientation.
                *OutOrientation = RingOrientation;
                for (int Row = 0; Row < 3; ++Row)
                {
                    OutOrientation->E[Row][0] = -RingOrientation.E[Row][0];
                    OutOrientation->E[Row][2] = -RingOrientation.E[Row][2];
                }
                Lift.y = -255.0f;
                Lift.z = *Offset;
            }
            Vector Lifted;
            GetSpaceMathEngine()->TransformMatrix(Lifted, RingMatrix, Lift);
            OutPosition->x = Lifted.x + RingPosition.x;
            OutPosition->y = Lifted.y + RingPosition.y;
            OutPosition->z = Lifted.z + RingPosition.z;
            return;
        }
    }

    // The formation's orientation from its forward vector, columns right, up, forward (the
    // shared tail of FUN_06f64800 / FUN_06f64fc0): Up = Forward x Right (each product stored
    // as a float), normalized by FUN_06f0bb50.
    Matrix BuildColumnMatrix(Vector const& Right, Vector const& Forward, Vector* OutUpRaw)
    {
        Vector Up;
        Up.x = static_cast<float>(static_cast<double>(Right.z) * Forward.y -
                                  static_cast<double>(Right.y) * Forward.z);
        Up.y = static_cast<float>(static_cast<double>(Forward.z) * Right.x -
                                  static_cast<double>(Right.z) * Forward.x);
        Up.z = static_cast<float>(static_cast<double>(Right.y) * Forward.x -
                                  static_cast<double>(Forward.y) * Right.x);
        *OutUpRaw = Up;
        double const InvUp = 1.0 / VectorLength(Up);                                // DAT_06fb5810
        Matrix Out;
        Out.E[0][0] = Right.x;
        Out.E[0][1] = static_cast<float>(Up.x * InvUp);
        Out.E[0][2] = Forward.x;
        Out.E[1][0] = Right.y;
        Out.E[1][1] = static_cast<float>(Up.y * InvUp);
        Out.E[1][2] = Forward.y;
        Out.E[2][0] = Right.z;
        Out.E[2][1] = static_cast<float>(Up.z * InvUp);
        Out.E[2][2] = Forward.z;
        return Out;
    }

    // Every block of the formation gets Orientation.
    void SetBlocksOrientation(std::list<FContentNpcShipParams>* Blocks, Matrix const& Orientation)
    {
        for (std::list<FContentNpcShipParams>::iterator Block = Blocks->begin();
             Block != Blocks->end(); ++Block)
        {
            Block->Orientation = Orientation;
        }
    }

    // FUN_06f65d20 (cdecl): arrival method 1, out of a trade lane.
    // PickTradeLaneArrival with the offset 0 for the zones ahead of the ship (request zone
    // list 2), else 3750; the entry ring must be outside every exclusion sphere of the request.
    // Plan kind 1 with both rings, the leader at the arrival point and orientation, and an
    // InstantTradelane directive (0x14) in front of the leader's list.
    bool PlaceOnTradeLane(FSpawnRequest const* Request, FSystemInfo* System, FSystemZone* Zone,
                          FSpawnPlan* Plan, std::list<FContentNpcShipParams>* Blocks)
    {
        float const Offset = Request->ZoneList == kSpawnZonesAhead ? 0.0f : 3750.0f;
        unsigned int RingId;
        unsigned int NextRingId;
        Vector Position;
        Matrix Orientation;
        PickTradeLaneArrival(System, Zone, Request, &RingId, &NextRingId, &Position, &Orientation,
                             &Offset);                                              // FUN_06f62f50
        if (RingId == 0)
            return false;

        Vector RingPosition;
        Matrix RingOrientation;
        pub::SpaceObj::GetLocation(RingId, RingPosition, RingOrientation);
        // Outside every sphere (bAll 1, bInside 0).
        if (!TestExclusionSpheres(&RingPosition, &Request->ExclusionSpheres, &GTrue, &GFalse))
            return false;

        Plan->RingId = RingId;
        Plan->NextRingId = NextRingId;
        Plan->Kind = SPAWN_PLAN_TRADELANE;
        FContentNpcShipParams& Leader = Blocks->front();
        Leader.Position = Position;
        Leader.Orientation = Orientation;

        TRefHandle<FObjListDirective> Directive;
        CreateObjListDirective(OBJLIST_INSTANT_TRADELANE, &Directive.Pointer);                           // FUN_06f24870
        // The offset's float bits go to the op's +0x14.
        unsigned int OffsetBits;
        std::memcpy(&OffsetBits, &Offset, sizeof(OffsetBits));
        static_cast<FObjListInstantTradelane*>(Directive.Pointer)->SetLane(&RingId, OffsetBits,
                                                                           &NextRingId); // FUN_06f27870
        AddLeaderDirective(&Leader, Directive);
        return true;
    }

    // FUN_06f65900 (cdecl): arrival methods 2..6, launched from a dock.
    // Only a formation of one ship. The object types come from Methods[3..6] (docking ring,
    // jump gate, station, capital; an arrival drops rings and gates). Ships that can use
    // moorings look within 4000 of the request and must not be nearer than 3500 (unless an
    // arrival: not farther); other ships look within 2700 (GEncounterPlacementRange) and must
    // be within it -- ships without berths only from rings / gates / stations with type bits
    // 0xc40; arrivals of ships without moorings never launch. Three picks (PickDockTarget,
    // excluding the previous pick); each launcher must be outside the request's spheres and
    // 2500 around the other players' ships. Plan kind 2 with the launcher in DockTarget.
    bool PlaceAtDock(FSpawnRequest const* Request, FSystemInfo* System, FSystemZone* Zone,
                     std::vector<unsigned char> const* Methods, FSpawnPlan* Plan,
                     unsigned int Faction, std::list<FContentNpcShipParams>* Blocks)
    {
        (void)Zone;
        if (Blocks->size() != 1)
            return false;

        unsigned char const* Method = Methods->data();
        unsigned int Mask = (Method[ARRIVAL_OBJECT_STATION] != 0 ? OBJ_STATION : 0u) |
                            (Method[ARRIVAL_OBJECT_CAPITAL] != 0 ? OBJ_CAPITAL : 0u) |
                            (Method[ARRIVAL_OBJECT_JUMP_GATE] != 0 ? OBJ_JUMP_GATE : 0u) |
                            (Method[ARRIVAL_OBJECT_DOCKING_RING] != 0 ? OBJ_DOCKING_RING : 0u);
        FContentNpcShipParams const& Block = Blocks->front();
        if (Request->bArrival)   // & 0xfffff39f
            Mask &= ~(OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE);

        bool bTry = true;
        bool bNear = false;
        float Range = 0.0f;
        std::vector<unsigned int> const& Classes = Block.ClassIds;
        if (HasClass(Classes, GIdCanUseSmallMoors) || HasClass(Classes, GIdCanUseMediumMoors) ||
            HasClass(Classes, GIdCanUseLargeMoors))                                 // DAT_06fd1c38/34/30
        {
            Range = 4000.0f;
            bNear = false;
        }
        else if (HasClass(Classes, GIdCanUseBerths))                                // DAT_06fd1c3c
        {
            if (Request->bArrival)
            {
                bTry = false;
            }
            else
            {
                Range = GEncounterPlacementRange;                                   // DAT_06fcf2f4
                bNear = true;
            }
        }
        else if (Request->bArrival || (Mask & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
        {
            bTry = false;
        }
        else
        {
            Range = GEncounterPlacementRange;
            bNear = true;
        }

        Plan->DockTarget = 0;
        std::vector<FSpacePopExclusionSphere> Spheres;
        bool bFound = false;
        for (int Try = 0; Try < 3; ++Try)
        {
            if (bFound || !bTry)
                break;
            Plan->DockTarget = System->PickDockTarget(&Block.ClassIds, &GNoShipRep, &Faction,
                                                      &Plan->DockTarget,
                                                      &Request->Placement.Position, Range,
                                                      &Mask);                       // FUN_06f724f0
            if ((Plan->DockTarget & GIdValueMask) == 0)
                continue;
            Vector Position;
            Matrix Orientation;
            pub::SpaceObj::GetLocation(Plan->DockTarget, Position, Orientation);
            // The spheres are gathered once (the request's, then the other players' ships).
            if (Spheres.empty())
            {
                for (std::vector<FSpacePopExclusionSphere>::const_iterator Sphere =
                         Request->ExclusionSpheres.begin();
                     Sphere != Request->ExclusionSpheres.end(); ++Sphere)
                {
                    Spheres.push_back(*Sphere);                                     // FUN_06f69d50
                }
                AddOtherPlayerSpheres(System, Request, &Spheres);
            }
            if (!TestExclusionSpheres(&Position, &Spheres, &GTrue, &GFalse))       // FUN_06f616e0
                continue;

            Vector const& From = Request->Placement.Position;
            double const Dx = static_cast<double>(Position.x) - From.x;
            double const Dy = static_cast<double>(Position.y) - From.y;
            double const Dz = static_cast<double>(Position.z) - From.z;
            double const DistanceSq = (Dz * Dz + Dy * Dy) + Dx * Dx;
            if (bNear)
            {
                // Fails when range^2 is below it.
                if (static_cast<double>(GEncounterPlacementRange) * GEncounterPlacementRange <
                    DistanceSq)
                    continue;
            }
            else if (!Request->bArrival)
            {
                // Fails when it is below 3500^2.
                if (DistanceSq < GDockLaunchDistanceSq)
                    continue;
            }
            else
            {
                // Fails when it is above 3500^2.
                if (DistanceSq > GDockLaunchDistanceSq)
                    continue;
            }
            Plan->Kind = SPAWN_PLAN_DOCK;
            bFound = true;
        }
        return bFound;
    }

    // FUN_06f64800 (cdecl): arrival method 7, cruising in. Exclusion
    // spheres: 2500 around the other players' ships, the request's, and one around the
    // request's position. A patrol-path leader (guide type 3; the description is not
    // null-tested) spawns on a random segment of the zone's path (FindSegmentSpawnPoint, sphere
    // 200 for arrivals, 2500 else; plan Path / PathTargetPoint / PathDirection); every other
    // formation on a sphere around the request (arrival: radius 100 + rand * 1775, sphere 100;
    // else around the position in 5 s, radius 2500 + rand * 50, looking from the position in
    // 7 s, sphere 2500) through FindSphereSpawnPoint (cylinder 2000 x 500). Plan kind 7; every
    // block faces the destination; the leader gets a GotoVec (500 on a path, else 100).
    bool PlaceCruising(FSpawnRequest const* Request, FSystemInfo* System, FSystemZone* Zone,
                       double const* ZoneCreationDistance, FSpawnPlan* Plan,
                       std::list<FContentNpcShipParams>* Blocks)
    {
        std::vector<FSpacePopExclusionSphere> Spheres;
        std::vector<FSystemZone*> Zones;
        if (Zone != nullptr)
            Zones.push_back(Zone);
        AddOtherPlayerSpheres(System, Request, &Spheres);
        for (std::vector<FSpacePopExclusionSphere>::const_iterator Sphere =
                 Request->ExclusionSpheres.begin();
             Sphere != Request->ExclusionSpheres.end(); ++Sphere)
        {
            Spheres.push_back(*Sphere);
        }

        Vector const& RequestPosition = Request->Placement.Position;
        Vector SpawnPosition;
        Vector Destination;
        bool bFound;
        bool const bPathLeader = Blocks->front().GuideDesc->Type == GUIDE_TYPE_PATROL_PATH;
        if (bPathLeader)
        {
            FPatrolPath* Path = Zone->GetPath();                                    // FUN_06fa8130
            FSpacePopExclusionSphere const Around = {
                RequestPosition.x, RequestPosition.y, RequestPosition.z,
                Request->bArrival ? 200.0f : 2500.0f};
            Spheres.push_back(Around);
            std::vector<FPatrolPathSegment> Segments;
            Path->GetZoneSegments(Zone->ZoneId, &Segments);                         // FUN_06f37ea0
            // The segment is not range-checked (an empty list is read).
            FPatrolPathSegment const* Segment =
                Segments.data() + RandIndex(static_cast<int>(Segments.size()));
            bFound = FindSegmentSpawnPoint(&Spheres, nullptr, nullptr, &Zones,
                                           static_cast<float>(*ZoneCreationDistance),
                                           &RequestPosition,
                                           &Path->Points[static_cast<size_t>(Segment->FirstPoint)],
                                           &Path->Points[static_cast<size_t>(Segment->SecondPoint)],
                                           &SpawnPosition, &Destination, &Plan->PathDirection,
                                           System);                                 // FUN_06f61800
            if (bFound)
            {
                Plan->Path = Path;
                Plan->PathTargetPoint =
                    Plan->PathDirection == 1 ? Segment->SecondPoint : Segment->FirstPoint;
            }
        }
        else
        {
            Vector Center;
            Vector LookFrom;
            float Radius;
            if (Request->bArrival)
            {
                // DAT_06fbbc80 / DAT_06fbbc78.
                Radius = static_cast<float>(static_cast<double>(rand()) * GRandScale * 1775.0 + 100.0);
                Center = RequestPosition;
                LookFrom = RequestPosition;
                FSpacePopExclusionSphere const Around = {
                    RequestPosition.x, RequestPosition.y, RequestPosition.z, 100.0f};
                Spheres.push_back(Around);
            }
            else
            {
                // DAT_06fbbc70 / DAT_06fbbc68.
                Radius = static_cast<float>(static_cast<double>(rand()) * GRandScale * 50.0 + 2500.0);
                Center = Add(RequestPosition, Scale(Request->Velocity, 5.0f));      // FUN_06f60760 / FUN_06f0bb80
                Vector Ahead;
                Ahead.x = Request->Velocity.x * 7.0f;                               // DAT_06fbbc5c
                Ahead.y = Request->Velocity.y * 7.0f;
                Ahead.z = Request->Velocity.z * 7.0f;
                LookFrom = Add(RequestPosition, Ahead);
                FSpacePopExclusionSphere const Around = {
                    RequestPosition.x, RequestPosition.y, RequestPosition.z, 2500.0f};
                Spheres.push_back(Around);
            }
            bFound = FindSphereSpawnPoint(&Spheres, nullptr, nullptr, &Zones,
                                          static_cast<float>(*ZoneCreationDistance), Center, Radius,
                                          LookFrom, 2000.0f, 500.0f, &SpawnPosition, &Destination,
                                          System);                                  // FUN_06f61cb0
        }
        if (!bFound)
            return false;

        Plan->Position = SpawnPosition;
        Plan->Kind = SPAWN_PLAN_CRUISE;
        Plan->Destination = Destination;
        Blocks->front().Position = SpawnPosition;

        // Forward = (spawn - destination) normalized, the squares summed x, z, y.
        Vector const Delta = SubtractVectors(SpawnPosition, Destination);
        double const InvLength = 1.0 / std::sqrt(
            (static_cast<double>(Delta.x) * Delta.x + static_cast<double>(Delta.z) * Delta.z) +
            static_cast<double>(Delta.y) * Delta.y);
        Vector Forward;
        Forward.x = static_cast<float>(Delta.x * InvLength);
        Forward.y = static_cast<float>(Delta.y * InvLength);
        Forward.z = static_cast<float>(Delta.z * InvLength);
        // Right = (0,1,0) x forward, unrounded, scaled by the float reciprocal of its length
        // (DAT_06fb444c = 0; the multiplications by 0 are kept for their NaN behaviour).
        double const Y0 = static_cast<double>(Forward.y) * 0.0f;
        double const RightX = Forward.z - Y0;
        double const RightY = static_cast<double>(Forward.x) * 0.0f - static_cast<double>(Forward.z) * 0.0f;
        double const RightZ = Y0 - Forward.x;
        float const InvRight = static_cast<float>(
            1.0 / std::sqrt((RightX * RightX + RightY * RightY) + RightZ * RightZ));
        Vector Right;
        Right.x = static_cast<float>(RightX * InvRight);
        Right.y = static_cast<float>(RightY * InvRight);
        Right.z = static_cast<float>(RightZ * InvRight);
        Vector UpRaw;
        Matrix const Orientation = BuildColumnMatrix(Right, Forward, &UpRaw);
        SetBlocksOrientation(Blocks, Orientation);

        // The leader's GotoVec to the destination.
        TRefHandle<FObjListDirective> Directive;
        CreateObjListDirective(OBJLIST_GOTO_VEC, &Directive.Pointer);                              // FUN_06f24870
        FObjListGotoVec* Goto = static_cast<FObjListGotoVec*>(Directive.Pointer);
        Goto->Op.Priority = 1;                                                      // +0x114
        // The guide type is read again from the leader's description (not null-tested).
        float const Range = Blocks->front().GuideDesc->Type == GUIDE_TYPE_PATROL_PATH ? 500.0f : 100.0f;
        Goto->SetDestination(&Destination, Range, -1.0f, 0, false, false);          // FUN_06f26460
        Goto->Op.bFlyThrough = 1;                                                      // +0x164
        AddLeaderDirective(&Blocks->front(), Directive);
        return true;
    }

    // FUN_06f64fc0 (cdecl): arrival method 8, buzzing the player. Exclusion
    // spheres: the request's, then 2500 around the other players' ships, and (not arrivals)
    // 2500 around the request's position. A ship slower than 5 gets a point on a sphere of
    // radius 2500 + rand * 50 around it; a moving one a point on a 45 sphere 150 above its
    // path (2500 + speed * 2.5 ahead), looking from 5000 behind it -- or, when that direction
    // is straight up / down, the stationary case around the ship looking from 5000 behind.
    // FindSphereSpawnPoint (cylinder 50 x 50). Plan kind 8; every block faces the destination,
    // the leader is moved 50 along the up axis and gets a GotoVec (401) to the destination.
    bool PlaceBuzzing(FSpawnRequest const* Request, FSystemInfo* System, FSystemZone* Zone,
                      double const* ZoneCreationDistance, FSpawnPlan* Plan,
                      std::list<FContentNpcShipParams>* Blocks)
    {
        Vector Velocity = Request->Velocity;
        std::vector<FSpacePopExclusionSphere> Spheres;
        std::vector<FSystemZone*> Zones;
        Zones.push_back(Zone);                                                      // not null-tested
        for (std::vector<FSpacePopExclusionSphere>::const_iterator Sphere =
                 Request->ExclusionSpheres.begin();
             Sphere != Request->ExclusionSpheres.end(); ++Sphere)
        {
            Spheres.push_back(*Sphere);
        }
        AddOtherPlayerSpheres(System, Request, &Spheres);

        Vector const& RequestPosition = Request->Placement.Position;
        // |v| = |v|^2 * FUN_06f5aeb0(|v|^2).
        float const SpeedSq = static_cast<float>(
            (static_cast<double>(Velocity.x) * Velocity.x + static_cast<double>(Velocity.y) * Velocity.y) +
            static_cast<double>(Velocity.z) * Velocity.z);
        double const Speed = FastReciprocalSqrt(SpeedSq) * SpeedSq;
        Vector Center;
        Vector LookFrom;
        float Radius;
        // Slow only when the speed is at most 5 (unordered counts as moving).
        if (Speed <= 5.0)                                                           // DAT_06fb6280
        {
            Center = RequestPosition;
            LookFrom = RequestPosition;
            Radius = static_cast<float>(static_cast<double>(rand()) * GRandScale * 50.0 + 2500.0);
        }
        else
        {
            // The direction of travel.
            double const InvSpeed = 1.0 / VectorLength(Velocity);
            Vector Direction;
            Direction.x = static_cast<float>(Velocity.x * InvSpeed);
            Direction.y = static_cast<float>(Velocity.y * InvSpeed);
            Direction.z = static_cast<float>(Velocity.z * InvSpeed);
            // 2500 + speed * 2.5 ahead (DAT_06fbbc90 / DAT_06fbbc68).
            float const SpeedSq2 = static_cast<float>(
                (static_cast<double>(Request->Velocity.x) * Request->Velocity.x +
                 static_cast<double>(Request->Velocity.y) * Request->Velocity.y) +
                static_cast<double>(Request->Velocity.z) * Request->Velocity.z);
            float const AheadDistance = static_cast<float>(
                FastReciprocalSqrt(SpeedSq2) * SpeedSq2 * 2.5 + 2500.0);
            Vector const Ahead = Add(RequestPosition, Scale(Direction, AheadDistance));
            Center = Ahead;
            Vector const Behind =
                SubtractVectors(RequestPosition, Scale(Direction, 5000.0f));
            LookFrom = Behind;
            // The direction from behind to ahead, and right = (0,1,0) x it.
            Vector const Track = SubtractVectors(Ahead, Behind);
            double const InvTrack = 1.0 / VectorLength(Track);
            Vector TrackDirection;
            TrackDirection.x = static_cast<float>(Track.x * InvTrack);
            TrackDirection.y = static_cast<float>(Track.y * InvTrack);
            TrackDirection.z = static_cast<float>(Track.z * InvTrack);
            double const Y0 = static_cast<double>(TrackDirection.y) * 0.0f;
            Vector Right;
            Right.x = static_cast<float>(TrackDirection.z - Y0);
            Right.y = static_cast<float>(static_cast<double>(TrackDirection.x) * 0.0f -
                                         static_cast<double>(TrackDirection.z) * 0.0f);
            Right.z = static_cast<float>(Y0 - TrackDirection.x);
            // Straight up / down: every component exactly 0.0 (DAT_06fbbc88).
            if (Right.x == 0.0 && Right.y == 0.0 && Right.z == 0.0)
            {
                Center = RequestPosition;
                Radius = static_cast<float>(static_cast<double>(rand()) * GRandScale * 50.0 + 2500.0);
            }
            else
            {
                double const InvRight = 1.0 / VectorLength(Right);
                Right.x = static_cast<float>(Right.x * InvRight);
                Right.y = static_cast<float>(Right.y * InvRight);
                Right.z = static_cast<float>(Right.z * InvRight);
                Vector Up;
                Up.x = static_cast<float>(static_cast<double>(TrackDirection.y) * Right.z -
                                          static_cast<double>(TrackDirection.z) * Right.y);
                Up.y = static_cast<float>(static_cast<double>(TrackDirection.z) * Right.x -
                                          static_cast<double>(TrackDirection.x) * Right.z);
                Up.z = static_cast<float>(static_cast<double>(TrackDirection.x) * Right.y -
                                          static_cast<double>(TrackDirection.y) * Right.x);
                double const InvUp = 1.0 / VectorLength(Up);
                Up.x = static_cast<float>(Up.x * InvUp);
                Up.y = static_cast<float>(Up.y * InvUp);
                Up.z = static_cast<float>(Up.z * InvUp);
                Vector const Raise = Scale(Up, 150.0f);
                Center.x = Center.x + Raise.x;                                      // FUN_06f658d0
                Center.y = Center.y + Raise.y;
                Center.z = Center.z + Raise.z;
                Radius = 45.0f;
            }
        }
        if (!Request->bArrival)
        {
            FSpacePopExclusionSphere const Around = {
                RequestPosition.x, RequestPosition.y, RequestPosition.z, 2500.0f};
            Spheres.push_back(Around);
        }

        Vector SpawnPosition;
        Vector Destination;
        if (!FindSphereSpawnPoint(&Spheres, nullptr, nullptr, &Zones,
                                  static_cast<float>(*ZoneCreationDistance), Center, Radius,
                                  LookFrom, 50.0f, 50.0f, &SpawnPosition, &Destination, System))
        {
            return false;
        }

        Plan->Position = SpawnPosition;
        Plan->Kind = SPAWN_PLAN_BUZZ;
        Plan->Destination = Destination;
        FContentNpcShipParams& Leader = Blocks->front();
        Leader.Position = SpawnPosition;

        // Forward = (spawn - destination) normalized by FUN_06f0bb50, right = (0,1,0) x forward
        // stored as floats, then normalized by FUN_06f0bb50.
        Vector const Delta = SubtractVectors(SpawnPosition, Destination);
        double const InvLength = 1.0 / VectorLength(Delta);
        Vector Forward;
        Forward.x = static_cast<float>(Delta.x * InvLength);
        Forward.y = static_cast<float>(Delta.y * InvLength);
        Forward.z = static_cast<float>(Delta.z * InvLength);
        double const Y0 = static_cast<double>(Forward.y) * 0.0f;
        Vector Right;
        Right.x = static_cast<float>(Forward.z - Y0);
        Right.y = static_cast<float>(static_cast<double>(Forward.x) * 0.0f -
                                     static_cast<double>(Forward.z) * 0.0f);
        Right.z = static_cast<float>(Y0 - Forward.x);
        double const InvRight = 1.0 / VectorLength(Right);
        Right.x = static_cast<float>(Right.x * InvRight);
        Right.y = static_cast<float>(Right.y * InvRight);
        Right.z = static_cast<float>(Right.z * InvRight);
        Vector UpRaw;
        Matrix const Orientation = BuildColumnMatrix(Right, Forward, &UpRaw);
        SetBlocksOrientation(Blocks, Orientation);

        // The leader moves 50 along the (renormalized) up axis.
        double const InvUp = 1.0 / VectorLength(UpRaw);
        Vector Up;
        Up.x = static_cast<float>(UpRaw.x * InvUp);
        Up.y = static_cast<float>(UpRaw.y * InvUp);
        Up.z = static_cast<float>(UpRaw.z * InvUp);
        Vector const Lift = Scale(Up, 50.0f);
        Leader.Position.x = Leader.Position.x + Lift.x;                             // FUN_06f658d0
        Leader.Position.y = Leader.Position.y + Lift.y;
        Leader.Position.z = Leader.Position.z + Lift.z;

        TRefHandle<FObjListDirective> Directive;
        CreateObjListDirective(OBJLIST_GOTO_VEC, &Directive.Pointer);                              // FUN_06f24870
        FObjListGotoVec* Goto = static_cast<FObjListGotoVec*>(Directive.Pointer);
        Goto->SetDestination(&Destination, 401.0f, -1.0f, 0, false, false);
        Goto->Op.Priority = 1;                                                      // +0x114
        Goto->Op.bFlyThrough = 1;                                                      // +0x164
        AddLeaderDirective(&Leader, Directive);
        return true;
    }
}

// FUN_06f65f10 (cdecl).
bool __cdecl PlaceSpawnFormation(FSpawnRequest const* Request, FSystemInfo* System,
                                 FSystemZone* Zone, double const* ZoneCreationDistance,
                                 std::vector<unsigned char> Arrival, FSpawnPlan* Plan,
                                 unsigned int const* Faction,
                                 std::list<FContentNpcShipParams>* Blocks)
{
    std::vector<unsigned char> Methods(Arrival);                                    // FUN_06f69570
    if (Request->bArrival)
    {
        // Arrivals may cruise in; unless the leader is a patrol-path
        // leader they may also buzz the player, but never come out of a trade lane.
        Methods[ARRIVAL_CRUISE] = 1;
        FGuideDescBase const* Desc = Blocks->front().GuideDesc;                     // FUN_06f1df30
        if (Desc == nullptr || Desc->Type != GUIDE_TYPE_PATROL_PATH)
        {
            Methods[ARRIVAL_BUZZ] = 1;
            Methods[ARRIVAL_TRADELANE] = 0;
        }
    }

    while (Plan->Kind == SPAWN_PLAN_NONE)
    {
        // No method left -> not placed.
        size_t Index = 0;
        while (Index < Methods.size() && Methods[Index] == 0)
            ++Index;
        if (Index >= Methods.size())
            return false;
        // A random start, then the next set method (wrapping).
        int const Count = static_cast<int>(Methods.size());
        unsigned int Pick = static_cast<unsigned int>((rand() * Count) / 32768);
        while (Methods[Pick % static_cast<unsigned int>(Count)] == 0)
            ++Pick;
        switch (Pick % static_cast<unsigned int>(Count))
        {
        case ARRIVAL_TRADELANE:
            PlaceOnTradeLane(Request, System, Zone, Plan, Blocks);                  // FUN_06f65d20
            Methods[ARRIVAL_TRADELANE] = 0;
            break;
        case ARRIVAL_UNNAMED_2:
        case ARRIVAL_OBJECT_DOCKING_RING:
        case ARRIVAL_OBJECT_JUMP_GATE:
        case ARRIVAL_OBJECT_STATION:
        case ARRIVAL_OBJECT_CAPITAL:
            PlaceAtDock(Request, System, Zone, &Methods, Plan, *Faction, Blocks);   // FUN_06f65900
            Methods[ARRIVAL_OBJECT_CAPITAL] = 0;
            Methods[ARRIVAL_OBJECT_STATION] = 0;
            Methods[ARRIVAL_OBJECT_JUMP_GATE] = 0;
            Methods[ARRIVAL_OBJECT_DOCKING_RING] = 0;
            Methods[ARRIVAL_UNNAMED_2] = 0;
            break;
        case ARRIVAL_CRUISE:
            PlaceCruising(Request, System, Zone, ZoneCreationDistance, Plan, Blocks); // FUN_06f64800
            Methods[ARRIVAL_CRUISE] = 0;
            break;
        case ARRIVAL_BUZZ:
            PlaceBuzzing(Request, System, Zone, ZoneCreationDistance, Plan, Blocks); // FUN_06f64fc0
            Methods[ARRIVAL_BUZZ] = 0;
            break;
        default:
            // Index 0 (never set by the arrival parser) or above 8: nothing; retail loops on.
            break;
        }
    }
    return Plan->Kind != SPAWN_PLAN_NONE;
}

namespace
{
    // The dock target picks of FUN_06f63cc0: the leader's classes, no ship reputation, the
    // leader's affiliation (FUN_06eb6bb0, fetched for each pick) and the type mask 0x600d60.
    unsigned int PickLeaderDockTarget(FSystemInfo* System, FContentNpcShipParams* Leader,
                                      unsigned int const* ExcludeId, Vector const* Position,
                                      float Range)
    {
        unsigned int const Mask = OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_STATION | OBJ_AIRLOCK_GATE |
                                  OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING;     // 0x600d60
        unsigned int const Affiliation = Leader->ReputationHandle->GetAffiliation();
        return System->PickDockTarget(&Leader->ClassIds, &GNoShipRep, &Affiliation, ExcludeId,
                                      Position, Range, &Mask);                  // FUN_06f724f0
    }

    // The point-index filter of FUN_06f63cc0 (inlined twice): drops the indices outside
    // [First, Last] (signed, the raw values: -1 is not remapped).
    void KeepPointsInRange(std::vector<int>* Points, int First, int Last)
    {
        std::vector<int>::iterator It = Points->begin();
        while (It != Points->end())
        {
            if (*It < First || *It > Last)
                It = Points->erase(It);
            else
                ++It;
        }
    }
}

// FUN_06f63cc0 (cdecl).
void __cdecl SetLeaderGuideTargets(FSystemInfo* System, FSpawnPlan* Plan,
                                   FContentNpcShipParams* Leader)
{
    FGuideDesc* Desc = static_cast<FGuideDesc*>(Leader->GuideDesc.Pointer);
    bool const bWander = Desc->Type == GUIDE_TYPE_WANDER;
    Vector Origin;                                                                  // retail zeroes it per pick
    Origin.x = 0.0f;
    Origin.y = 0.0f;
    Origin.z = 0.0f;

    if (Plan->Kind == SPAWN_PLAN_DOCK)
    {
        // Launched from a dock -- the launcher is the first target.
        unsigned int DockTarget = Plan->DockTarget;
        unsigned int Target2 = 0;
        if (bWander)
        {
            Target2 = DockTarget;
        }
        else if (Plan->Path != nullptr)
        {
            FPatrolPath* Path = Plan->Path;
            int First = -1;
            int Last = -1;
            if ((Path->Usage & kPathUsageTrade) != 0)
            {
                if (Plan->PathDirection == 1)
                {
                    First = Plan->PathTargetPoint;
                }
                else
                {
                    First = 0;
                    Last = Plan->PathTargetPoint;
                }
            }
            unsigned int const Affiliation = Leader->ReputationHandle->GetAffiliation();
            Target2 = System->PickPathDockTarget(&Leader->ClassIds, &GNoShipRep, &Affiliation,
                                                 &DockTarget, Path, First, Last, 0.0f,
                                                 &GAnyObjectType);                  // FUN_06f725c0
            std::vector<int> Points;
            Path->GetObjectPointIndices(&Target2, &Points);                         // FUN_06f37d30
            KeepPointsInRange(&Points, First, Last);
            // Retail picks from the list without an emptiness test (06f63e59). Its filter does
            // not treat -1 as open, so for a non-trade path and for direction 1 (Last stays -1)
            // the list always ends up empty but keeps its buffer, and retail reads a stale point
            // index from it; only an object with no entry on the path leaves the data null. The
            // port leaves PathPoint at -1 (no end point) for an empty list. The branch is not
            // reached: a dock plan never carries a path (the path is set with the cruise plan).
            if (!Points.empty())
                Plan->PathPoint = Points.data()[RandIndex(static_cast<int>(Points.size()))];
            if (Target2 == 0)
                Target2 = DockTarget;
        }
        else
        {
            Target2 = PickLeaderDockTarget(System, Leader, &DockTarget, &Origin, -1.0f);
        }
        int const Rep = Leader->ReputationHandle->GetReputation();                  // FUN_06f33f80
        Desc->SetTargets(&DockTarget, &Target2, &Leader->ClassIds, &Rep);           // FUN_06f06260
        return;
    }

    if (Plan->Kind == SPAWN_PLAN_TRADELANE)
    {
        // Out of a trade lane.
        unsigned int Target2 = 0;
        unsigned int Target1 = 0;
        FTradeLane* Lane;
        System->FindTradeLaneByRing(&Plan->RingId, &Lane);                          // FUN_06f77e00
        int const Order = System->GetTradeLaneRingOrder(&Plan->RingId, &Plan->NextRingId); // FUN_06f77b40
        Vector Anchor;
        if (Order == -1)
        {
            Anchor = Lane->StartPosition;
            Target2 = PickLeaderDockTarget(System, Leader, &GNoObjectId, &Lane->EndPosition,
                                           20000.0f);
        }
        else if (Order == 0)
        {
            return;
        }
        else if (Order == 1)
        {
            Anchor = Lane->EndPosition;
            Target2 = PickLeaderDockTarget(System, Leader, &GNoObjectId, &Lane->StartPosition,
                                           20000.0f);
        }

        if (bWander)
        {
            if (Target2 == 0)
                Target2 = PickLeaderDockTarget(System, Leader, &GNoObjectId, &Origin, -1.0f);
            Target1 = Target2;
        }
        else
        {
            std::vector<FTradeLane*> Near;
            System->FindTradeLanesNear(&Anchor, 20000.0f, &Near);                  // FUN_06f767d0
            bool const bOneLane = Near.size() == 1;
            // Below 0.5, or the only lane.
            if (static_cast<double>(rand()) * GRandScale < 0.5 || bOneLane)
                Target1 = PickLeaderDockTarget(System, Leader, &Target2, &Anchor, 20000.0f);
            std::vector<FTradeLane*>::iterator Own = std::find(Near.begin(), Near.end(), Lane);
            if (Own != Near.end())
                Near.erase(Own);                                                    // FUN_06f69a10
            while (Target1 == 0)
            {
                if (Near.empty())
                {
                    Target1 = PickLeaderDockTarget(System, Leader, &Target2, &Origin, -1.0f);
                    break;
                }
                int const Pick = RandIndex(static_cast<int>(Near.size()));
                FTradeLane* Other = Near[static_cast<size_t>(Pick)];
                Vector const ToStart = Subtract(Other->StartPosition, Anchor);
                Vector const ToEnd = Subtract(Other->EndPosition, Anchor);
                double const StartSq = (static_cast<double>(ToStart.z) * ToStart.z +
                                        static_cast<double>(ToStart.y) * ToStart.y) +
                                       static_cast<double>(ToStart.x) * ToStart.x;
                double const EndSq = (static_cast<double>(ToEnd.z) * ToEnd.z +
                                      static_cast<double>(ToEnd.y) * ToEnd.y) +
                                     static_cast<double>(ToEnd.x) * ToEnd.x;
                // The end only when it is farther.
                Vector const* FarEnd = EndSq > StartSq ? &Other->EndPosition : &Other->StartPosition;
                Target1 = PickLeaderDockTarget(System, Leader, &Target2, FarEnd, 20000.0f);
                Near.erase(Near.begin() + Pick);                                    // FUN_06f6a640
            }
            if (Target2 == 0)
                Target2 = PickLeaderDockTarget(System, Leader, &Target1, &Origin, -1.0f);
        }
        int const Rep = Leader->ReputationHandle->GetReputation();                  // FUN_06f33f80
        Desc->SetTargets(&Target2, &Target1, &Leader->ClassIds, &Rep);              // FUN_06f06260
        return;
    }

    // Cruising, buzzing, or not placed.
    unsigned int Target1 = 0;
    unsigned int Target2 = 0;
    FPatrolPath* Path = Plan->Path;
    if (Path != nullptr)
    {
        int const LastPoint = static_cast<int>(Path->Points.size()) - 1;
        int First;
        int Last;
        if ((Path->Usage & kPathUsageTrade) != 0)
        {
            if (Plan->PathDirection == 1)
            {
                First = Plan->PathTargetPoint;
                Last = LastPoint;
            }
            else
            {
                First = 0;
                Last = Plan->PathTargetPoint;
            }
        }
        else
        {
            First = 0;
            Last = LastPoint;
        }
        unsigned int const Affiliation = Leader->ReputationHandle->GetAffiliation();
        Target1 = System->PickPathDockTarget(&Leader->ClassIds, &GNoShipRep, &Affiliation,
                                             &GNoObjectId, Path, First, Last, 0.0f,
                                             &GAnyObjectType);                      // FUN_06f725c0
        std::vector<int> Points;
        Path->GetObjectPointIndices(&Target1, &Points);                             // FUN_06f37d30
        KeepPointsInRange(&Points, First, Last);
        // Cruise site (06f6458f): the ranges are those of PickPathDockTarget's own search, so
        // the list is empty only when no usable dock object was found (Target1 == 0, null
        // data), where retail reads index 0 of the null data and crashes. The port leaves
        // PathPoint at -1 (no end point).
        if (!Points.empty())
            Plan->PathPoint = Points.data()[RandIndex(static_cast<int>(Points.size()))];

        // The second target's point range.
        int SecondFirst;
        int SecondLast;
        if (!Path->bLoop)
        {
            if ((Path->Usage & kPathUsageTrade) != 0)
            {
                if (Plan->PathDirection == 1)
                {
                    SecondFirst = 0;
                    SecondLast = Plan->PathTargetPoint;
                }
                else
                {
                    SecondFirst = Plan->PathTargetPoint;
                    SecondLast = LastPoint;
                }
            }
            else
            {
                SecondFirst = 0;
                SecondLast = LastPoint;
            }
        }
        else
        {
            SecondFirst = Plan->PathTargetPoint;
            SecondLast = Plan->PathPoint;
        }
        unsigned int const SecondAffiliation = Leader->ReputationHandle->GetAffiliation();
        Target2 = System->PickPathDockTarget(&Leader->ClassIds, &GNoShipRep, &SecondAffiliation,
                                             &Target1, Path, SecondFirst, SecondLast, 5000.0f,
                                             &GAnyObjectType);
        if (Target2 == 0)
            Target2 = Target1;
    }
    else
    {
        // Below 0.5 the first target is near the leader.
        if (static_cast<double>(rand()) * GRandScale < 0.5)
            Target1 = PickLeaderDockTarget(System, Leader, &GNoObjectId, &Leader->Position, 20000.0f);
        if (Target1 == 0)
            Target1 = PickLeaderDockTarget(System, Leader, &GNoObjectId, &Origin, -1.0f);
        Target2 = PickLeaderDockTarget(System, Leader, &Target1, &Origin, -1.0f);
    }
    if (bWander)
    {
        if (Target2 == 0)
            Target2 = Target1;
        else if (Target1 == 0)
            Target1 = Target2;
    }
    int const Rep = Leader->ReputationHandle->GetReputation();                      // FUN_06f33f80
    Desc->SetTargets(&Target2, &Target1, &Leader->ClassIds, &Rep);                  // FUN_06f06260
}
