// The SpacePop controller (the population of the zones around each player), with the
// population flags and the exclusion spheres. See SpacePop.h.
//
// Retail: Content.dll, TU52 (06f5a2e0-06f5c760).

#include "SpaceSupport/SpacePop.h"

#include "Bases/BaseDB.h"                    // CContentBase, BarCharacterList (TU17)
#include "Core/ContentStaticIds.h"          // TU52 static-init thunks
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"        // CContentPlayerState, CContentPlayerShip (TU46)
#include "SpaceSupport/DockQueues.h"                // CountNpcShipsNear (TU53 FUN_06f67440)
#include "Bases/GenericScripts.h"            // StartBarCharacterScript (TU34 FUN_06f00b60)
#include "NPCs/NpcShip.h"                   // CContentNpcShip, CContentNpcShipParams (TU43)
#include "RandomMissions/RandomMissionDB.h"           // ReleaseRmDestSystems (TU47 FUN_06f4d650)
#include "SpaceSupport/SpaceSupport.h"              // TestExclusionSpheres (TU53 FUN_06f616e0)
#include "Universe/SystemInfo.h"                // CSystemInfo, SystemZone, ZonePopulation
#include "server_pub.h"             // pub::SinglePlayer
#include "server_controller.h"
#include "server_gameobject.h"             // SystemEnterEvent (controller message 0x3b)
#include "x86math.h"
#include "bit_cast.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <intrin.h>
#include <map>
#include <memory>
#include <new>
#include <vector>

// Retail DAT_06fd0e54: an ordered vector of 16-byte records (static init LAB_06f5a4e0,
// atexit FUN_06f5a510).
std::vector<SpacePopExclusionSphere> g_SpacePopExclusionSpheres;

namespace
{
    // Retail DAT_06fce769, initialized to 01h in .data.
    unsigned char g_SpacePopPopulationEnabled = 1;
    // Retail DAT_06fce768, initialized to 01h in .data.
    unsigned char g_SpacePopEncounterEnabled = 1;
    // Retail DAT_06fce76a, initialized to 01h in .data (FUN_06f5a7a0 / FUN_06f5a7b0).
    unsigned char g_SpacePopHostileClamp = 1;
    // Retail DAT_06fce76b, initialized to 01h in .data (FUN_06f5a7c0 / FUN_06f5a7e0).
    unsigned char g_SpacePopSolarDetection = 1;
}

// Retail DAT_06fd0e64: SpacePop's controller ID, written by the ctor and compared by
// FUN_06f5a5d0 and TU43 FUN_06f33e80.
unsigned int g_SpacePopControllerID = 0;

// Retail DAT_06fd1c78 (.bss, 0): see SpacePop.h.
unsigned char g_SpacePopAttackClamp = 0;

// FUN_06f63a80 (TU53, RET 0x50).
SpawnRequest::SpawnRequest(bool inArrival, unsigned int inZoneList, unsigned int inControllerID,
                             CContentPlayerShip* inPlayerShip,
                             SpaceObjPlacement const& inPlacement, Vector const& inVelocity,
                             std::vector<SpacePopExclusionSphere> const* inExclusionSpheres)
    : arrival(inArrival)
    , zoneList(inZoneList)
    , controllerID(inControllerID)
    , playerShip(inPlayerShip)
    , placement(inPlacement)
    , velocity(inVelocity)
{
    exclusionSpheres = *inExclusionSpheres;
}

namespace
{
    // DAT_06fd0e4c: static init LAB_06f5a5b0 = float(DAT_06fbbb34 -0.6f + double 0.01
    // DAT_06fb7a88) = -0.59f.
    float const SPACE_POP_ATTITUDE_FLOOR =
        (float)((double)(-0.6f) + 0.01);

    unsigned int ZoneDensity(SystemZone const* zone)
    {
        // FUN_06ef9dc0 on zone +0x18; the callers compare it unsigned and widen it to 64 bits
        // before converting to floating point.
        return (unsigned int)zone->m_Population.m_Density;
    }

    // FUN_06f5bb10: DAT_06fbbb68.
    float GetSpacePopAheadStep()
    {
        return 2500.0f;
    }

    // FUN_06f5c6d0 (thiscall on the placement, RET 8): the point transformed by the placement
    // (CI3DMathEngine slot +0x28, TransformXform).
    Vector TransformByPlacement(SpaceObjPlacement const* placement, Vector const* point)
    {
        Transform placementXform;
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
                placementXform.rotation.e[row][column] = placement->orientation.e[row][column];
        }
        placementXform.translation = placement->position;
        Vector source;
        source = *point;
        Vector result;
        ContentMathEngine()->TransformXform(result, placementXform, source);
        Vector out;
        out = result;
        return out;
    }

    // FUN_06f5be70 (thiscall on the result, RET 4): identity orientation, Position.
    void SetPlacementAt(SpaceObjPlacement* out, Vector const* position)
    {
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
                out->orientation.e[row][column] = row == column ? 1.0f : 0.0f;
        }
        out->position = *position;
    }

    // FUN_06f5bb40 (cdecl): each zone's share of the population. Weight = max density /
    // repop_time * the average repop_time (all float stores); the share is the weight over
    // the sum of weights (0 when the sum is 0). AtShip zones count with their density, Near
    // zones with ftol(density * 0.6).
    void ComputeZoneShares(std::vector<SystemZone*> const* atShip,
                           std::vector<SystemZone*> const* nearObject,
                           std::vector<float>* outAtShipShares,
                           std::vector<float>* outNearShares)
    {
        float repopSum = 0.0f;
        unsigned int maxDensity = 0;
        for (std::vector<SystemZone*>::const_iterator it = atShip->begin(); it != atShip->end(); ++it)
        {
            repopSum = (*it)->m_Population.m_RepopTime + repopSum;
            unsigned int const density = ZoneDensity(*it);
            if (density > maxDensity)
                maxDensity = density;
        }
        for (std::vector<SystemZone*>::const_iterator it = nearObject->begin(); it != nearObject->end(); ++it)
        {
            repopSum = (*it)->m_Population.m_RepopTime + repopSum;
            // 0.6f = DAT_06fbbb38.
            unsigned int const density = (unsigned int)(__int64)(
                (double)ZoneDensity(*it) * (double)0.6f);
            if (density > maxDensity)
                maxDensity = density;
        }

        // The average repop time (0 without zones).
        unsigned int const count = (unsigned int)(atShip->size() + nearObject->size());
        float average = 0.0f;
        if (count != 0)
            average = (float)((double)repopSum / (double)count);

        std::vector<float> weights;
        weights.reserve(count);
        float weightSum = 0.0f;
        float const maxDensityF = (float)(double)maxDensity;
        for (std::vector<SystemZone*>::const_iterator it = atShip->begin(); it != atShip->end(); ++it)
        {
            float const weight = (float)((double)maxDensityF /
                (double)(*it)->m_Population.m_RepopTime * (double)average);
            weights.push_back(weight);                                      // FUN_06eb5770
            weightSum = weight + weightSum;
        }
        for (std::vector<SystemZone*>::const_iterator it = nearObject->begin(); it != nearObject->end(); ++it)
        {
            float const weight = (float)((double)maxDensityF /
                (double)(*it)->m_Population.m_RepopTime * (double)average);
            weights.insert(weights.end(), 1, weight);                       // FUN_06f937c0
            weightSum = weight + weightSum;
        }

        // The shares go to OutAtShipShares until the AtShip zones run out.
        std::vector<float>* out = outAtShipShares;
        for (std::vector<float>::size_type index = 0; index < weights.size(); ++index)
        {
            if (index == atShip->size())
                out = outNearShares;
            float share = 0.0f;
            if (weightSum != 0.0f)
                share = weights[index] / weightSum;
            out->insert(out->end(), 1, share);
        }
    }

    // CreateInstance("SpacePop") -> new 8 -> FUN_06f5a550; vtable 06fbbb4c
    // (slot 0 LAB_06f5c3f0, slot 1 FUN_06f5cd80 = IDLL::~IDLL + delete).
    class CSpacePop : public IDLL
    {
    public:
        explicit CSpacePop(unsigned int const* controllerID);
        void HandleMessage(pub::Controller::Message messageID, void const* parms) override;

        // FUN_06f5ac10 (RET 0xc): the arrival population around Position.
        void PopulateAround(CSystemInfo* system, CContentPlayerShip* ship, Vector const* position);
        // FUN_06f5aee0 (RET 0x10): PopulateAround 1200 beyond the lane ring *RingIndex (away
        // from its neighbour ring).
        void PopulateAtLaneEnd(CSystemInfo* system, TradeLane* lane, int const* ringIndex,
                               CContentPlayerShip* ship);
        // FUN_06f5b4e0: the heartbeat population around every player ship.
        void PopulatePlayers();
        // FUN_06f5b690 (RET 0x1c): one encounter at most, from the first zone list that
        // yields one.
        void PopulateZones(CSystemInfo* system, CContentPlayerShip* ship,
                           SpaceObjPlacement const* placement, Vector const* velocity,
                           std::vector<SystemZone*> const* atShip,
                           std::vector<SystemZone*> const* nearObject,
                           std::vector<SystemZone*> const* ahead);
        // FUN_06f5beb0 (RET 0x14): fills the zones up to their share of the density budget.
        void PopulateArrival(CSystemInfo* system, CContentPlayerShip* ship,
                             SpaceObjPlacement const* placement,
                             std::vector<SystemZone*> const* atShip,
                             std::vector<SystemZone*> const* nearObject);

    private:
        // +4: the retail object is 8 bytes; neither the ctor nor the handler writes it.
        unsigned int Field_0x4;
    };

    // FUN_06f5a550.
    CSpacePop::CSpacePop(unsigned int const* controllerID)
    {
        g_SpacePopControllerID = *controllerID;
        pub::Controller::SetHeartbeatInterval(g_SpacePopControllerID, 3.0f);
    }

    // FUN_06f5ac10.
    void CSpacePop::PopulateAround(CSystemInfo* system, CContentPlayerShip* ship,
                                   Vector const* position)
    {
        // Retail has an empty vector local (EH state 0) that nothing fills or reads; its
        // element type is not recoverable (shared trivial vector dtor FUN_06eec8d0). No effect.
        std::vector<SystemZone*> unused;
        if (SpacePopPositionIsExcluded(position))
            return;

        std::vector<SystemZone*> atShip;
        std::vector<SystemZone*> nearObject;
        std::vector<SystemZone*> ahead;
        SpaceObjPlacement placement;
        SetPlacementAt(&placement, position);
        bool blocked;
        CollectSpacePopZones(system, &placement, &atShip, &nearObject, &ahead, &blocked);
        ahead.clear();
        if (!blocked)
            PopulateArrival(system, ship, &placement, &atShip, &nearObject);
    }

    // FUN_06f5aee0.
    void CSpacePop::PopulateAtLaneEnd(CSystemInfo* system, TradeLane* lane, int const* ringIndex,
                                      CContentPlayerShip* ship)
    {
        Vector ringPosition;
        Matrix ringOrientation;
        pub::SpaceObj::GetLocation(lane->rings[*ringIndex].objectID, ringPosition, ringOrientation);
        // The neighbour ring -- the second for ring 0, else the previous one.
        unsigned int const otherID = *ringIndex == 0 ? lane->rings[1].objectID
                                                     : lane->rings[*ringIndex - 1].objectID;
        Vector otherPosition;
        Matrix otherOrientation;
        pub::SpaceObj::GetLocation(otherID, otherPosition, otherOrientation);

        // RingPosition + (RingPosition - OtherPosition) / |.| * 1200 (DAT_06fbbb58). dz is
        // stored as a float and squared as dz * float(dz); the x and y components are stored
        // after scaling, z is added unrounded.
        double const deltaX = (double)ringPosition.x - (double)otherPosition.x;
        double const deltaY = (double)ringPosition.y - (double)otherPosition.y;
        double const deltaZ = (double)ringPosition.z - (double)otherPosition.z;
        float const deltaZStored = (float)deltaZ;
        double const lengthSq = deltaZ * (double)deltaZStored + deltaY * deltaY +
                                deltaX * deltaX;
        float const invLength = (float)(1.0 / std::sqrt(lengthSq));
        float const scaledX = (float)(
            (double)(float)(deltaX * invLength) * 1200.0);
        float const scaledY = (float)(deltaY * invLength * 1200.0);
        Vector target;
        target.x = (float)((double)scaledX + (double)ringPosition.x);
        target.y = (float)((double)scaledY + (double)ringPosition.y);
        target.z = (float)((double)deltaZStored * invLength * 1200.0 +
                                      (double)ringPosition.z);
        PopulateAround(system, ship, &target);
    }

    // FUN_06f5b4e0.
    void CSpacePop::PopulatePlayers()
    {
        // The player states of DAT_06fd0bbc in key order.
        std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& states = GetContentPlayerStates();
        for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator it = states.begin();
             it != states.end(); ++it)
        {
            CContentPlayerState* state = it->second.get();
            CContentPlayerShip* ship = state->m_ShipObject;
            if (ship == nullptr || ship->IsInTradeLane())
                continue;
            CSystemInfo* system = state->GetSystemRecord();
            SpaceObjPlacement placement;
            ship->GetPlacement(&placement);                                 // FUN_06eb70a0
            Vector linear;
            Vector angular;
            ship->GetMotion(linear, angular);                               // FUN_06eb7170
            std::vector<SystemZone*> atShip;
            std::vector<SystemZone*> nearObject;
            std::vector<SystemZone*> ahead;
            bool blocked;
            CollectSpacePopZones(system, &placement, &atShip, &nearObject, &ahead, &blocked);
            if (blocked)
                continue;
            // In multiplayer the zones ahead are dropped.
            if (!pub::SinglePlayer())
                ahead.clear();
            PopulateZones(system, ship, &placement, &linear, &atShip, &nearObject, &ahead);
        }
    }

    // FUN_06f5b690.
    void CSpacePop::PopulateZones(CSystemInfo* system, CContentPlayerShip* ship,
                                  SpaceObjPlacement const* placement, Vector const* velocity,
                                  std::vector<SystemZone*> const* atShip,
                                  std::vector<SystemZone*> const* nearObject,
                                  std::vector<SystemZone*> const* ahead)
    {
        // The largest density of the zones at the ship; a near zone takes over with its own
        // density when the maximum is below 0.6 of it (compared in floating point).
        unsigned int maxDensity = 0;
        for (std::vector<SystemZone*>::const_iterator it = atShip->begin(); it != atShip->end(); ++it)
        {
            unsigned int const density = ZoneDensity(*it);
            if (density > maxDensity)
                maxDensity = density;
        }
        for (std::vector<SystemZone*>::const_iterator it = nearObject->begin(); it != nearObject->end(); ++it)
        {
            unsigned int const density = ZoneDensity(*it);
            if (!((double)maxDensity >=
                  (double)density * (double)0.6f))
                maxDensity = density;
        }
        float const time = (float)GetContentGameTime();          // FUN_06efec10

        // The position must be outside every exclusion sphere.
        bool const all = true;
        bool const inside = false;
        if (!TestExclusionSpheres(&placement->position, &g_SpacePopExclusionSpheres, &all,
                                  &inside))                                  // FUN_06f616e0
            return;

        int spawned = 0;
        // The zones at the ship.
        for (std::vector<SystemZone*>::const_iterator it = atShip->begin();
             it != atShip->end() && spawned == 0; ++it)
        {
            SpawnRequest request(false, SPAWN_ZONES_AT_SHIP, g_SpacePopControllerID, ship, *placement, *velocity,
                                  &g_SpacePopExclusionSpheres);
            float const scale = 1.0f;
            unsigned int const limit = maxDensity;
            spawned = (*it)->m_Population.Populate(&request, &time, &scale, &limit);   // FUN_06ef95d0
        }
        // The near zones.
        for (std::vector<SystemZone*>::const_iterator it = nearObject->begin();
             it != nearObject->end() && spawned == 0; ++it)
        {
            SpawnRequest request(false, SPAWN_ZONES_ADDITIVE, g_SpacePopControllerID, ship, *placement, *velocity,
                                  &g_SpacePopExclusionSpheres);
            float const scale = 1.0f;
            unsigned int const limit = maxDensity;
            spawned = (*it)->m_Population.Populate(&request, &time, &scale, &limit);
        }
        // The zones ahead, with a request 5000 ahead of the ship (identity orientation, no
        // velocity) and a third of each zone's own density.
        for (std::vector<SystemZone*>::const_iterator it = ahead->begin();
             it != ahead->end() && spawned == 0; ++it)
        {
            Vector offset;
            offset = {0.0f, 0.0f, GetSpacePopAheadStep() * -2.0f};                         // DAT_06fbbb64
            Vector const aheadPoint = TransformByPlacement(placement, &offset);
            SpaceObjPlacement aheadPlacement;
            SetPlacementAt(&aheadPlacement, &aheadPoint);
            Vector noVelocity;
            noVelocity = {0.0f, 0.0f, 0.0f};
            SpawnRequest request(false, SPAWN_ZONES_AHEAD, g_SpacePopControllerID, ship, aheadPlacement, noVelocity,
                                  &g_SpacePopExclusionSpheres);
            // 0.33f = DAT_06fbbb3c.
            unsigned int const limit = (unsigned int)(__int64)(
                (double)ZoneDensity(*it) * (double)0.33f);
            float const scale = 1.0f;
            spawned = (*it)->m_Population.Populate(&request, &time, &scale, &limit);
        }
    }

    // FUN_06f5beb0.
    void CSpacePop::PopulateArrival(CSystemInfo* system, CContentPlayerShip* ship,
                                    SpaceObjPlacement const* placement,
                                    std::vector<SystemZone*> const* atShip,
                                    std::vector<SystemZone*> const* nearObject)
    {
        // The density budget -- the largest density at the ship or ftol(0.6 * density) of a
        // near zone.
        unsigned int maxDensity = 0;
        for (std::vector<SystemZone*>::const_iterator it = atShip->begin(); it != atShip->end(); ++it)
        {
            unsigned int const density = ZoneDensity(*it);
            if (density > maxDensity)
                maxDensity = density;
        }
        for (std::vector<SystemZone*>::const_iterator it = nearObject->begin(); it != nearObject->end(); ++it)
        {
            unsigned int const density = (unsigned int)(__int64)(
                (double)ZoneDensity(*it) * (double)0.6f);
            if (density > maxDensity)
                maxDensity = density;
        }
        int budget = (int)maxDensity;
        // In multiplayer the NPC ships already within 9200 count against it.
        if (!pub::SinglePlayer())
        {
            float const noCone = 0.0f;
            budget -= CountNpcShipsNear(system, placement, &g_EncounterDensityRadiusMP, &noCone,
                                        nullptr);                             // FUN_06f67440
        }

        std::vector<float> atShipShares;
        std::vector<float> nearShares;
        ComputeZoneShares(atShip, nearObject, &atShipShares, &nearShares);         // FUN_06f5bb40
        float const time = (float)GetContentGameTime();          // FUN_06efec10

        bool const all = true;
        bool const inside = false;
        if (!TestExclusionSpheres(&placement->position, &g_SpacePopExclusionSpheres, &all,
                                  &inside))                                  // FUN_06f616e0
            return;

        Vector noVelocity;
        noVelocity = {0.0f, 0.0f, 0.0f};
        int spawned = 0;
        for (int pass = 0; pass < 2; ++pass)
        {
            // The zones at the ship, then the near zones (two unrolled loops in retail): each
            // zone gets Budget * its share (-1 for a zero share), at least 1, filled by
            // FUN_06ef9a60 until a call creates nothing or the count reaches it.
            std::vector<SystemZone*> const* zones = pass == 0 ? atShip : nearObject;
            std::vector<float> const* shares = pass == 0 ? &atShipShares : &nearShares;
            for (std::vector<SystemZone*>::size_type index = 0;
                 !zones->empty() && index < zones->size() && spawned < budget; ++index)
            {
                SpawnRequest request(true, SPAWN_ZONES_AT_SHIP, g_SpacePopControllerID, ship, *placement, noVelocity,
                                      &g_SpacePopExclusionSpheres);
                float const share = (*shares)[index];
                // -1.0 = DAT_06fb5e84.
                float target = (float)((double)budget *
                    (share == 0.0f ? -1.0 : (double)share));
                int count = 0;
                if (!(target > 0.0f))
                    continue;
                if (target < 1.0f)
                    target = 1.0f;
                unsigned int const limit = (unsigned int)(__int64)target;
                for (;;)
                {
                    unsigned int const maxCount = limit;
                    int const created = (*zones)[index]->m_Population.PopulateUpTo(&request, &time,
                                                                                &maxCount);   // FUN_06ef9a60
                    count += created;
                    if (ship != nullptr)
                        ship->UpdateHostileContacts(0.0f);                  // FUN_06f47590
                    if (created == 0)
                        break;
                    if (!((float)count < target))
                        break;
                }
                spawned += count;
            }
        }
    }

    // LAB_06f5c3f0: byte table 06f5c694 over MessageId - 0xf.
    void CSpacePop::HandleMessage(pub::Controller::Message messageID, void const* parms)
    {
        using pub::Controller::Message;
        unsigned int const* msg = static_cast<unsigned int const*>(parms);
        switch (messageID)
        {
        case Message::HEARTBEAT:
            if (g_SpacePopPopulationEnabled != 0)
                PopulatePlayers();
            break;
        case Message::SYSTEM_ENTER:
        {
            // {system, ?, player, arrival object, position}; the player state is not
            // null-tested.
            if (g_SpacePopPopulationEnabled == 0)
                break;
            SystemEnterEvent const* const event = static_cast<SystemEnterEvent const*>(parms);
            CContentPlayerState* state = FindContentPlayerState(event->playerID);    // FUN_06f49b00
            CContentPlayerShip* ship = state->m_ShipObject;
            if (ship == nullptr || event->otherSystemID == 0)
                break;
            Vector position = event->position;
            PopulateAround(state->GetSystemRecord(), ship, &position);
            break;
        }
        case Message::SPACE_ENTER:
        {
            // Player launch {system, player, dock target, terminal}; neither the state nor its
            // ship is null-tested.
            if (g_SpacePopPopulationEnabled == 0)
                break;
            CContentPlayerState* state = FindContentPlayerState(msg[1]);
            Vector position;
            state->m_ShipObject->GetPosition(&position);                      // FUN_06eb70f0
            PopulateAround(state->GetSystemRecord(), state->m_ShipObject, &position);
            break;
        }
        case Message::TRADELANE_ENTER:
        {
            // {ship, entry ring, exit ring, system}.
            CSystemInfo* system = FindSystemInfo(&msg[3]);                    // not null-tested
            if (system->FindShip(msg[0]) == nullptr)                         // FUN_06f73930
                break;
            TradeLane* lane;
            system->FindTradeLaneByRing(&msg[1], &lane);                     // FUN_06f77e00
            // Retail reads the lane without a test; the port skips a ring that has no lane.
            if (lane == nullptr)
                break;
            // The indices of both rings (the loop stops once both are known); -1 when a ring
            // is not on the lane.
            int entryIndex = -1;
            int exitIndex = -1;
            for (std::vector<TradeLaneRing>::size_type index = 0; index < lane->rings.size(); ++index)
            {
                unsigned int const ringID = lane->rings[index].objectID;
                if (ringID == msg[1])
                {
                    entryIndex = (int)index;
                    if (exitIndex != -1)
                        break;
                }
                else if (ringID == msg[2])
                {
                    exitIndex = (int)index;
                    if (entryIndex != -1)
                        break;
                }
            }
            if (g_SpacePopPopulationEnabled == 0)
                break;
            CContentPlayerState* state = FindContentPlayerStateByShip(&msg[0]);   // FUN_06f49bc0
            if (state == nullptr)
                break;
            CContentPlayerShip* ship = state->m_ShipObject;
            // The indices compare unsigned (-1 is largest).
            if ((unsigned int)entryIndex < (unsigned int)exitIndex)
            {
                if (g_SpacePopEncounterEnabled != 0)
                {
                    int const direction = 1;
                    system->SpawnTradeLaneAttack(ship, &direction, entryIndex, &lane);   // FUN_06f782e0
                }
                int const lastRing = (int)lane->rings.size() - 1;
                PopulateAtLaneEnd(system, lane, &lastRing, ship);
            }
            else
            {
                if (g_SpacePopEncounterEnabled != 0)
                {
                    int const direction = -1;
                    system->SpawnTradeLaneAttack(ship, &direction, entryIndex, &lane);   // FUN_06f782e0
                }
                int const firstRing = 0;
                PopulateAtLaneEnd(system, lane, &firstRing, ship);
            }
            break;
        }
        default:
            break;
        }
    }
}

// FUN_06f5a5d0.
void __cdecl SpacePopClampBlockAttitudes(CContentPlayerShip* playerShip,
                                         CContentNpcShipParams const* params)
{
    // Without the attack clamp only for a player in a random mission's area.
    if (g_SpacePopAttackClamp == 0)
    {
        unsigned int const shipID = playerShip->m_SpaceObjID;
        CContentPlayerState* state = FindContentPlayerStateByShip(&shipID);   // not null-tested
        if ((state->GetFlags() & PLAYER_FLAG_MISSION_AREA) == 0)
            return;
    }

    // Every ship / solar-ish object of the system (type mask 0x7f0000, radius -1 = no limit).
    unsigned int const systemID = playerShip->GetSystem()->m_SystemID;
    unsigned int objects[0x40];
    unsigned int objectCount = 0;
    Vector origin;
    origin = {0.0f, 0.0f, 0.0f};
    pub::System::ScanObjects(systemID, objects, 0x40, origin, -1.0f, OBJ_SHIP_MASK, objectCount);
    int const blockRep = params->m_ReputationHandle->GetReputation();          // FUN_06f33f80

    for (unsigned int index = 0; index < objectCount; ++index)
    {
        // An NPC ship of the other side (SpacePop vs not), or -- for a SpacePop block -- a
        // player ship.
        bool otherSide = params->m_ControllerID == g_SpacePopControllerID;
        CContentSpaceObj* object = playerShip->GetSystem()->FindSpaceObj(objects[index]);
        if (object != nullptr)
        {
            otherSide = static_cast<CContentNpcShip*>(object)->IsSpacePopShip() != otherSide;
        }
        else if (FindContentPlayerStateByShip(&objects[index]) == nullptr)
        {
            continue;
        }
        if (!otherSide)
            continue;

        // Both attitudes raised to at least SPACE_POP_ATTITUDE_FLOOR.
        int objectRep;
        pub::SpaceObj::GetRep(objects[index], objectRep);
        float attitude;
        pub::Reputation::GetAttitude(blockRep, objectRep, attitude);
        if (attitude < SPACE_POP_ATTITUDE_FLOOR)
            pub::Reputation::SetAttitude(blockRep, objectRep, SPACE_POP_ATTITUDE_FLOOR);
        pub::Reputation::GetAttitude(objectRep, blockRep, attitude);
        if (attitude < SPACE_POP_ATTITUDE_FLOOR)
            pub::Reputation::SetAttitude(objectRep, blockRep, SPACE_POP_ATTITUDE_FLOOR);
    }
}

// FUN_06f5b000.
void __cdecl CollectSpacePopZones(CSystemInfo* system, SpaceObjPlacement const* placement,
                                  std::vector<SystemZone*>* outAtShip,
                                  std::vector<SystemZone*>* outNear,
                                  std::vector<SystemZone*>* outAhead, bool* outBlocked)
{
    outAtShip->clear();                                                     // FUN_06eb5910
    outNear->clear();
    outAhead->clear();
    Vector const* position = &placement->position;

    // The zones within 10 of the position. Zones with a patrol path are
    // taken; of the others only the one with the smallest radius (0 for a trade lane zone)
    // survives -- the ids of the rest are zeroed so the later lists do not skip them.
    unsigned int atShipIDs[0x14];
    unsigned int atShipCount = 0;
    pub::System::InZones(system->m_SystemID, *position, 10.0f, atShipIDs, 0x14, atShipCount);
    int best = -1;
    float bestRadius = -1.0f;
    for (unsigned int index = 0; index < atShipCount; ++index)
    {
        SystemZone* zone = system->FindZone(atShipIDs[index]);             // FUN_06f72cb0
        if (zone == nullptr || zone->m_Unpopulated)
            continue;
        if (zone->m_Path != nullptr)
        {
            outAtShip->push_back(zone);                                     // FUN_06eb5770
            continue;
        }
        float const radius = zone->m_Tradelane ? 0.0f : pub::Zone::GetRadius(zone->m_ZoneID);
        if (bestRadius == -1.0f || bestRadius > radius)
        {
            if (best != -1)
                atShipIDs[best] = 0;
            bestRadius = radius;
            best = (int)index;
        }
        else
        {
            atShipIDs[index] = 0;
        }
    }
    // The smallest zone goes to a random place of the list.
    if (best != -1)
    {
        SystemZone* bestZone = system->FindZone(atShipIDs[best]);
        int const count = (int)outAtShip->size();
        int const slot = rand() * (count + 1) / 0x8000;
        outAtShip->insert(outAtShip->begin() + slot, 1, bestZone);          // FUN_06f937c0
    }

    // A zone at the ship with density 0 blocks the population.
    *outBlocked = false;
    for (std::vector<SystemZone*>::iterator it = outAtShip->begin(); it != outAtShip->end(); ++it)
    {
        if ((*it)->m_Population.m_Density == 0)
        {
            *outBlocked = true;
            return;
        }
    }

    // The population_additive zones within 2000 that were not seen above.
    unsigned int nearIDs[0x14];
    unsigned int nearCount = 0;
    pub::System::InZones(system->m_SystemID, *position, 2000.0f, nearIDs, 0x14, nearCount);
    for (unsigned int index = 0; index < nearCount; ++index)
    {
        bool seen = false;
        for (int other = 0; other < (int)atShipCount; ++other)
        {
            if (atShipIDs[other] == nearIDs[index])
            {
                seen = true;
                break;
            }
        }
        if (seen)
            continue;
        SystemZone* zone = system->FindZone(nearIDs[index]);
        if (zone != nullptr && !zone->m_Unpopulated && zone->m_Population.m_PopulationAdditive)
            outNear->insert(outNear->end(), 1, zone);                       // FUN_06f937c0
    }

    // The population_additive zones of the view frustum (70 x 55.4 degrees, 4000 deep) whose
    // surface is within 4000, not seen in either list above.
    Transform view;
    view.rotation = placement->orientation;
    view.translation = placement->position;
    unsigned int aheadIDs[0x14];
    unsigned int aheadCount = 0;
    float const angleX = 1.2217305f;                                        // 0x3f9c61aa
    float const angleY = 0.9671219f;                                        // 0x3f77954d
    pub::System::InZones(system->m_SystemID, view, angleX, angleY, 4000.0f, aheadIDs, 0x14,
                         aheadCount);
    for (unsigned int index = 0; index < aheadCount; ++index)
    {
        bool seen = false;
        for (int other = 0; other < (int)atShipCount; ++other)
        {
            if (atShipIDs[other] == aheadIDs[index])
            {
                seen = true;
                break;
            }
        }
        for (int other = 0; !seen && other < (int)nearCount; ++other)
        {
            if (nearIDs[other] == aheadIDs[index])
                seen = true;
        }
        if (seen)
            continue;
        SystemZone* zone = system->FindZone(aheadIDs[index]);
        if (zone == nullptr)
            continue;
        // Skipped when farther than 4000 (or NaN).
        if (!(pub::Zone::GetDistance(aheadIDs[index], *position) <= 4000.0f))
            continue;
        if (zone->m_Unpopulated || !zone->m_Population.m_PopulationAdditive)
            continue;
        outAhead->push_back(zone);
    }
}

// FUN_06f5a7a0.
unsigned char __cdecl SpacePopGetHostileClamp()
{
    return g_SpacePopHostileClamp;
}

// FUN_06f5a7b0: the byte as passed.
void __cdecl SpacePopSetHostileClamp(unsigned char enabledByte)
{
    g_SpacePopHostileClamp = enabledByte;
}

// FUN_06f5a7c0: stored only in single player.
void __cdecl SpacePopSetSolarDetection(unsigned char enabledByte)
{
    if (pub::SinglePlayer())
        g_SpacePopSolarDetection = enabledByte;
}

// FUN_06f5a7e0: the stored byte in single player, else 1.
unsigned char __cdecl SpacePopGetSolarDetection()
{
    if (!pub::SinglePlayer())
        return 1;
    return g_SpacePopSolarDetection;
}

void __cdecl SpacePopSetPopulationEnabled(unsigned char enabledByte)
{
    // FUN_06f5a800 stores the argument byte without normalizing it.
    g_SpacePopPopulationEnabled = enabledByte;
}

unsigned char __cdecl SpacePopGetPopulationEnabled()
{
    // FUN_06f5a810.
    return g_SpacePopPopulationEnabled;
}

void __cdecl SpacePopSetEncounterEnabled(unsigned char enabledByte)
{
    // FUN_06f5a820 stores the argument byte without normalizing it.
    g_SpacePopEncounterEnabled = enabledByte;
}

unsigned char __cdecl SpacePopGetEncounterEnabled()
{
    // FUN_06f5a830.
    return g_SpacePopEncounterEnabled;
}

void __cdecl SpacePopSetAttackClamp(unsigned char enabledByte)
{
    g_SpacePopAttackClamp = enabledByte;
}

// FUN_06eeaee0 (cdecl; the COMDAT copy the linker kept is in TU25): each component stored
// as a float, z first.
Vector __cdecl SubtractVectors(Vector const& a, Vector const& b)
{
    Vector result;
    result.z = a.z - b.z;
    result.y = a.y - b.y;
    result.x = a.x - b.x;
    return result;
}

// FUN_06f5aeb0 (cdecl): the 0x5f3759df inverse square root with one Newton step
// (0.5f DAT_06fb605c, 1.5f DAT_06fb6058); returned unrounded on the x87 stack, so double here.
double __cdecl FastReciprocalSqrt(float value)
{
    int const bits = 0x5f3759df - (BitCast<int>(value) >> 1);
    float const guess = BitCast<float>(bits);
    double const step = 1.5f - (double)guess * guess * value * 0.5f;
    return step * guess;
}

bool __cdecl SpacePopPositionIsExcluded(Vector const* position)
{
    // Inlined in FUN_06f5ac10 before any transform construction or encounter selection.
    Vector point;
    point = *position;
    for (size_t index = 0; index < g_SpacePopExclusionSpheres.size(); ++index)
    {
        SpacePopExclusionSphere const* sphere = &g_SpacePopExclusionSpheres[index];
        Vector center;
        center = {sphere->x, sphere->y, sphere->z};
        Vector const delta = SubtractVectors(center, point);
        // (z*z + y*y) + x*x, stored as float.
        float const square = (float)(
            ((double)delta.z * delta.z + (double)delta.y * delta.y) +
            (double)delta.x * delta.x);
        double const length = FastReciprocalSqrt(square) * square;
        // Only less excludes; equal and unordered go on to the next sphere.
        if (length < (double)sphere->radius)
            return true;
    }
    return false;
}

void __cdecl SpacePopAddExclusionSphere(float x, float y, float z, float radius)
{
    // FUN_06f5a840: retain the first matching sphere; compare each coordinate
    // independently, then the absolute radius difference.
    for (size_t index = 0; index < g_SpacePopExclusionSpheres.size(); ++index)
    {
        SpacePopExclusionSphere const& sphere = g_SpacePopExclusionSpheres[index];
        double deltaX = (double)sphere.x - (double)x;
        if (!(deltaX * deltaX <= (double)0.0001f))
            continue;
        double deltaY = (double)sphere.y - (double)y;
        if (!(deltaY * deltaY <= (double)0.0001f))
            continue;
        double deltaZ = (double)sphere.z - (double)z;
        if (!(deltaZ * deltaZ <= (double)0.0001f))
            continue;
        double deltaRadius = (double)sphere.radius - (double)radius;
        if (deltaRadius < 1.0 && deltaRadius > -1.0)
            return;
    }

    SpacePopExclusionSphere sphere = { x, y, z, radius };
    g_SpacePopExclusionSpheres.push_back(sphere);
}

void __cdecl SpacePopRemoveExclusionSphere(float x, float y, float z, float radius)
{
    // FUN_06f5aaf0: erase only the first matching record, shifting later
    // records one position left while keeping the allocation.
    for (size_t index = 0; index < g_SpacePopExclusionSpheres.size(); ++index)
    {
        SpacePopExclusionSphere const& sphere = g_SpacePopExclusionSpheres[index];
        double deltaX = (double)sphere.x - (double)x;
        if (!(deltaX * deltaX <= (double)0.0001f))
            continue;
        double deltaY = (double)sphere.y - (double)y;
        if (!(deltaY * deltaY <= (double)0.0001f))
            continue;
        double deltaZ = (double)sphere.z - (double)z;
        if (!(deltaZ * deltaZ <= (double)0.0001f))
            continue;
        double deltaRadius = (double)sphere.radius - (double)radius;
        if (deltaRadius < 1.0 && deltaRadius > -1.0)
        {
            g_SpacePopExclusionSpheres.erase(g_SpacePopExclusionSpheres.begin() + index);
            return;
        }
    }
}

void __cdecl SpacePopClearExclusionSpheres()
{
    // FUN_06f5abc0: end = begin; keep the backing allocation for reuse.
    g_SpacePopExclusionSpheres.clear();
}

IDLL* CreateSpacePop(char const* /*Name*/, unsigned int controllerID, void const* /*Parms*/)
{
    // FUN_06eeec50: operator new(8), FUN_06f5a550(&ControllerId).
    return new (std::nothrow) CSpacePop(&controllerID);
}
