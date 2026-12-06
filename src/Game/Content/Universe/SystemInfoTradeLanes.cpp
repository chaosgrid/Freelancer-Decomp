// The trade lanes of a system declared in SystemInfo.h / TradeLane.h: building the lanes from
// the rings, the ships on them and the lane attacks.
//
// Retail: Content.dll, TU58 (06f767c0-06f79300); TradeLaneRing::InitEmpty TU53 FUN_06f67050.

#include "SystemInfo.h"
#include "SystemZoneEnumerator.h"

#include "NPCs/Cargo.h"              // GetHostileFactionShares (TU44 FUN_06f35190)
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Encounters/Formations.h"   // SetMatrixIdentity, FindFormation
#include "NPCs/FactionProps.h"       // GetFactionProps (TU48 FUN_06f50650)
#include "SpaceSupport/SpacePop.h"   // CollectSpacePopZones, g_SpacePopControllerID
#include "Encounters/RandomEncounters.h" // CRandEncTLParams, CreateRandEncParamsByType (TU31 FUN_06efb8e0)
#include "Core/ContentRef.h"         // RefHandle (FUN_06f28e10)
#include "Core/RandomIndex.h"
#include "Server/Pub.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

// Helpers local to this file.
namespace
{
    // The ring-record half of FUN_06f76b10 (inlined three times).
    TradeLaneRing MakeTradeLaneRing(TradeLaneRingInfo const& info)
    {
        TradeLaneRing ring;
        ring.m_ObjectID = info.objectID;
        ring.m_Position = info.position;
        ring.m_Placement = info.placement;
        ring.m_Reputation = info.reputation;
        return ring;
    }
} // namespace

// Inlined in FUN_06f76b10 / FUN_06f77090 (transform FUN_06f143d0). Start/End stay unset.
TradeLane::TradeLane()
{
    SetMatrixIdentity(&placement.rotation);
    placement.translation = {0.0f, 0.0f, 0.0f};
}

// FUN_06f77e00.
bool CSystemInfo::FindTradeLaneByRing(unsigned int const* ringID, TradeLane** outLane)
{
    std::map<unsigned int, TradeLane*>::iterator it = m_TradeLaneByRing.find(*ringID);
    if (it == m_TradeLaneByRing.end())
    {
        *outLane = nullptr;
        return false;
    }
    *outLane = it->second;
    return true;
}

// FUN_06f77bd0; the vector operator= is inlined.
bool CSystemInfo::GetTradeLaneRingsByRing(unsigned int const* ringID,
                                          std::vector<TradeLaneRing>* outRings)
{
    std::map<unsigned int, TradeLane*>::iterator it = m_TradeLaneByRing.find(*ringID);
    if (it == m_TradeLaneByRing.end())
        return false;
    *outRings = it->second->rings;
    return true;
}

// Helpers local to this file.
namespace
{
    // FUN_06f778b0 (thiscall on the transform).
    void SetRingPlacement(Transform* out, Matrix const* orientation)
    {
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
                out->rotation.e[row][column] = orientation->e[row][column];
        }
        out->translation = {0.0f, 0.0f, 0.0f};
    }

    // One live ring of FUN_06f77090 (inlined three times), reputation -1.
    TradeLaneRing MakeLiveRing(unsigned int ringID)
    {
        Vector position;
        Matrix orientation;
        pub::SpaceObj::GetLocation(ringID, position, orientation);
        TradeLaneRing ring;
        SetRingPlacement(&ring.m_Placement, &orientation);                    // FUN_06f778b0
        ring.m_ObjectID = ringID;
        ring.m_Position = position;
        ring.m_Reputation = 0xffffffff;
        return ring;
    }
} // namespace

// FUN_06f77090.
int CSystemInfo::RebuildTradeLanes()
{
    m_TradeLanes.clear();

    // Every trade lane ring of the system (type 0x80, radius -1).
    unsigned int rings[0x80];
    unsigned int ringCount = 0;
    Vector origin;
    origin = {0.0f, 0.0f, 0.0f};
    pub::System::ScanObjects(m_SystemID, rings, 0x80, origin, -1.0f, OBJ_TRADELANE_RING, ringCount);

    for (unsigned int index = 0; index < ringCount; ++index)
    {
        if (rings[index] == 0)
            continue;
        std::vector<TradeLaneRing> chain;
        chain.insert(chain.end(), MakeLiveRing(rings[index]));
        unsigned int next;
        unsigned int prev;
        pub::SpaceObj::GetTradelaneNextAndPrev(rings[index], next, prev);

        // The next rings go to the back; each one is taken off the scan list -- the first
        // match from Index on, else every match below Index.
        while (next != 0)
        {
            chain.insert(chain.end(), 1, MakeLiveRing(next));
            unsigned int slot = index;
            for (; slot < ringCount; ++slot)
            {
                if (rings[slot] == next)
                {
                    rings[slot] = 0;
                    break;
                }
            }
            if (slot == ringCount)
            {
                for (int below = (int)index - 1; below >= 0; --below)
                {
                    if (rings[below] == next)
                        rings[below] = 0;
                }
            }
            unsigned int const current = next;
            pub::SpaceObj::GetTradelaneNextAndPrev(current, next, prev);
        }

        // The previous rings go to the front; every match below Index and the first from
        // Index on leave the scan list.
        pub::SpaceObj::GetTradelaneNextAndPrev(rings[index], next, prev);
        while (prev != 0)
        {
            chain.insert(chain.begin(), 1, MakeLiveRing(prev));
            for (int below = (int)index - 1; below >= 0; --below)
            {
                if (rings[below] == prev)
                    rings[below] = 0;
            }
            for (unsigned int slot = index; slot < ringCount; ++slot)
            {
                if (rings[slot] == prev)
                {
                    rings[slot] = 0;
                    break;
                }
            }
            unsigned int const current = prev;
            pub::SpaceObj::GetTradelaneNextAndPrev(current, next, prev);
        }

        TradeLane lane;
        lane.rings = chain;
        lane.startPosition = chain.front().m_Position;
        lane.placement = chain.front().m_Placement;
        lane.endPosition = chain.back().m_Position;
        m_TradeLanes.insert(m_TradeLanes.end(), 1, lane);
    }

    // The rings of every lane enter m_TradeLaneByRing and get their attack candidates; the
    // affiliation carries over from ring to ring when a lookup fails.
    for (std::vector<TradeLane>::iterator lane = m_TradeLanes.begin(); lane != m_TradeLanes.end(); ++lane)
    {
        unsigned int affiliation = NO_AFFILIATION;
        float laneMax = 0.0f;
        for (std::vector<TradeLaneRing>::size_type ringIndex = 0; ringIndex < lane->rings.size(); ++ringIndex)
        {
            TradeLaneRing const ring = lane->rings[ringIndex];
            m_TradeLaneByRing[ring.m_ObjectID] = &*lane;
            int rep = -1;
            pub::SpaceObj::GetSolarRep(ring.m_ObjectID, rep);
            pub::Reputation::GetAffiliation(rep, affiliation);

            TradeLaneRingCandidates found;
            found.ringIndex = (int)ringIndex;
            CollectRingCandidates(&ring, &ring.m_Position, &affiliation, &found);   // FUN_06f778e0

            // The ring's largest weight, then the lane's; NaN never replaces.
            float ringMax = 0.0f;
            for (std::vector<std::pair<SystemZone*, float>>::const_iterator it = found.candidates.begin();
                 it != found.candidates.end(); ++it)
            {
                if (ringMax < it->second)
                    ringMax = it->second;
            }
            if (ringMax > laneMax)
                laneMax = ringMax;
            if (found.candidates.empty())
                continue;

            TradeLaneRingCandidates entry;
            entry.ringIndex = found.ringIndex;
            entry.candidates = found.candidates;
            entry.maxWeight = ringMax;
            lane->ringCandidates.insert(lane->ringCandidates.end(), 1, entry);
        }
        lane->maxWeight = laneMax;
    }
    return (int)m_TradeLanes.size();
}

// FUN_06f778e0.
void CSystemInfo::CollectRingCandidates(TradeLaneRing const* /*Ring*/, Vector const* position,
                                        unsigned int const* affiliation,
                                        TradeLaneRingCandidates* out)
{
    std::vector<SystemZone*> atShip;
    std::vector<SystemZone*> nearObject;
    std::vector<SystemZone*> ahead;
    SpaceObjPlacement placement;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            placement.m_Orientation.e[row][column] = row == column ? 1.0f : 0.0f;   // FUN_06efc7a0
    }
    placement.m_Position = *position;
    bool blocked;
    CollectSpacePopZones(this, &placement, &atShip, &nearObject, &ahead, &blocked);  // FUN_06f5b000

    // The zones at the ring, then the near ones. Retail keeps a running maximum that is
    // never read.
    for (int pass = 0; pass < 2; ++pass)
    {
        std::vector<SystemZone*> const& zones = pass == 0 ? atShip : nearObject;
        for (std::vector<SystemZone*>::const_iterator it = zones.begin(); it != zones.end(); ++it)
        {
            SystemZone* zone = *it;
            if (zone->m_Path == nullptr)
                continue;
            float hostileFrom;
            float hostileTo;
            GetHostileFactionShares(zone->GetPopulationFactions(), affiliation, &hostileFrom,
                                    &hostileTo);                           // FUN_06fa7fb0 / FUN_06f35190
            if (!(hostileTo > 0.0f))
                continue;
            float const weight = zone->GetTradelaneAttack();                // FUN_06fa7fd0
            if (weight > 0.0f)
                out->candidates.insert(out->candidates.end(), 1,
                                       std::pair<SystemZone*, float>(zone, weight));
        }
    }
}

// Helpers local to this file.
namespace
{
    // Inlined twice in FUN_06f782e0. Source arrives as a by-value copy (Common weighted_vector
    // copy ctor), so Out may be the object Source was copied from (the encounter loop).
    void CollectHostileFactions(WeightedVector<unsigned int> source, unsigned int affiliation,
                                WeightedVector<unsigned int>* out)
    {
        out->m_Items.clear();
        for (std::vector<std::pair<unsigned int, float>>::const_iterator it =
                 source.m_Items.begin();
             it != source.m_Items.end(); ++it)
        {
            if ((GetFactionFeelingMask(it->first, affiliation) & FEELING_HOSTILE) != 0)   // FUN_06f350f0
                out->m_Items.push_back(*it);
        }
    }
} // namespace

// FUN_06f782e0.
void CSystemInfo::SpawnTradeLaneAttack(CContentPlayerShip* playerShip, int const* direction,
                                       int entryIndex, TradeLane** lane)
{
    // The player state is not null-tested.
    unsigned int shipID = playerShip->GetSpaceObjID();
    if ((FindContentPlayerStateByShip(&shipID)->GetFlags() & PLAYER_FLAG_MISSION_DEST_SYSTEM) != 0)
        return;

    // 180.0 is DAT_06fbbf90; otherwise only a lastAttackTime equal to 0 goes on (NaN returns).
    TradeLane* const theLane = *lane;
    if (!(GetContentGameTime() - (double)theLane->lastAttackTime > 180.0)
        && theLane->lastAttackTime != 0.0f)
        return;
    theLane->lastAttackTime = (float)GetContentGameTime();

    // 2^-15 is DAT_06fb4448; unordered returns.
    if (!((double)rand() * (1.0 / 32768.0) < (double)theLane->maxWeight))
        return;

    // A destroyed ring (relative health equal to 0) stops it. A failed call leaves retail's
    // slot holding the ship id -- non-zero, so it goes on.
    for (std::vector<TradeLaneRing>::iterator ring = theLane->rings.begin();
         ring != theLane->rings.end(); ++ring)
    {
        float health = 1.0f;
        pub::SpaceObj::GetRelativeHealth(ring->m_ObjectID, health);
        if (health == 0.0f)
            return;
    }

    // Over a copy of the ring entries: draw one by weight until a ring ahead of the ship --
    // beyond the next ring in the travel direction -- has no player ship within 5000
    // (DAT_06fbbf04); every other draw is erased.
    std::vector<TradeLaneRingCandidates> candidates = theLane->ringCandidates;
    TradeLaneRingCandidates* selected = nullptr;
    float distanceSq = 0.0f;
    while (!candidates.empty() && selected == nullptr)
    {
        TradeLaneRingCandidates* pick = PickByWeight(
            candidates.data(), candidates.data() + candidates.size(),
            [](TradeLaneRingCandidates const& entry) { return entry.maxWeight; });
        int const travel = *direction;
        if ((travel == 1 && pick->ringIndex > entryIndex + 1)
            || (travel == -1 && pick->ringIndex < entryIndex - 1))
        {
            TradeLaneRing const ring = theLane->rings[pick->ringIndex];
            float const radius = 5000.0f;
            if (!IsPlayerShipNear(&ring.m_Position, &radius, &distanceSq))
            {
                selected = pick;
                continue;
            }
        }
        candidates.erase(candidates.begin() + (pick - candidates.data()));
    }
    if (selected == nullptr)
        return;

    // One of the ring's attack zones by weight.
    SystemZone* zone = PickByWeight(
        selected->candidates.data(), selected->candidates.data() + selected->candidates.size(),
        [](std::pair<SystemZone*, float> const& entry) { return entry.second; })->first;

    std::vector<int> indices;
    indices.reserve(zone->m_Population.GetEncounters().size());

    // The ring's owner (return codes ignored; GetAffiliation stores -1 on failure). The
    // original leaves Rep unset when GetSolarRep fails; here it starts at -1.
    TradeLaneRing const ring = theLane->rings[selected->ringIndex];
    int rep = -1;
    unsigned int affiliation = 0;
    pub::SpaceObj::GetSolarRep(ring.m_ObjectID, rep);
    pub::Reputation::GetAffiliation(rep, affiliation);

    // The encounters whose factions hold one hostile to the owner.
    for (int index = 0; (unsigned int)index < zone->m_Population.GetEncounters().size(); ++index)
    {
        // Hostile starts as a copy of the encounter's factions and is then filtered in place
        // from a second copy.
        WeightedVector<unsigned int> hostile(zone->m_Population.GetEncounters()[index].m_Factions);
        CollectHostileFactions(hostile, affiliation, &hostile);
        if (!hostile.m_Items.empty())
            indices.push_back(index);
    }

    // One of them uniformly (signed, truncating) and its first formation; neither the index
    // list nor the formation vector is tested for empty, as retail.
    int const count = (int)indices.size();
    int const picked = indices.data()[RandomIndex(count)];
    EncounterFormation const* formation = zone->m_Population.GetEncounters()[picked].GetFormations().data();

    WeightedVector<unsigned int> hostileFactions;
    CollectHostileFactions(formation->m_Factions, affiliation, &hostileFactions);

    // A "TLParams" object (type 3); the result is not tested. The ref holder releases through
    // FUN_06f28e10.
    RefHandle<CRandEncParams> params;
    CreateRandEncParamsByType(RAND_ENC_PARAMS_TL, &params.pointer);                          // FUN_06efb8e0
    CRandEncTLParams* attack = static_cast<CRandEncTLParams*>(params.pointer);

    attack->m_TargetTradelane = ring.m_ObjectID;
    attack->m_TargetObjectID = ring.m_ObjectID;
    attack->m_GotoTargetID = ring.m_ObjectID;
    attack->m_Direction = *direction;
    attack->m_TargetZone = zone;

    // The attackers' faction by weight (End dereferenced when none, as retail).
    attack->m_AttackerRep = (int)PickByWeight(
        hostileFactions.m_Items.data(), hostileFactions.m_Items.data() + hostileFactions.m_Items.size(),
        [](std::pair<unsigned int, float> const& entry) { return entry.second; })->first;

    attack->m_System = this;
    attack->m_FormationsToSpawn = 1;
    RandEncPosition position;
    position.position = {0.0f, 0.0f, (float)(*direction * 1400)};
    position.weight = 80.0f;
    attack->m_Positions.push_back(position);
    attack->m_FormationsToSpawn = 1;
    attack->m_ControllerID = g_SpacePopControllerID;                           // DAT_06fd0e64

    // Per formation to spawn, the encounter formation as a formation line: formation_by_class
    // through the faction's formations (GetFormation FUN_06f4f3d0, result ignored), else
    // formation.
    for (int formed = 0; formed < attack->m_FormationsToSpawn; ++formed)
    {
        RandEncFormation entry;
        entry.nickname.Clear();
        if (!formation->m_FormationByClass.IsEmpty())
            GetFactionProps(&formation->m_Faction)->GetFormation(&formation->m_FormationByClass.m_ID,
                                                               &entry.nickname.m_ID);
        else
            entry.nickname.m_ID = formation->m_Formation.m_ID;
        entry.formation = FindFormation(&entry.nickname.m_ID);                // FUN_06efd1a0
        entry.minCount = 0;
        entry.maxCount = 0;
        for (std::vector<EncounterShip>::const_iterator line = formation->m_Ships.begin();
             line != formation->m_Ships.end(); ++line)
        {
            entry.minCount += line->minCount;
            entry.maxCount += line->maxCount;
            RandEncShipChoice choice;
            choice.shipClasses = line->shipClasses;
            choice.weight = 1.0f;
            entry.shipChoices.push_back(choice);
        }
        // A copy of Entry gets weight 1.0 and is appended; the copy, then Entry, die.
        {
            RandEncFormation weighted(entry);
            weighted.weight = 1.0f;
            attack->m_Formations.push_back(weighted);
        }
    }

    // Slot 4: the TL override FUN_06f83af0.
    attack->Spawn(false);
}

// FUN_06f78110. Retail reads the head node's value for an unknown ring.
void CSystemInfo::AddTradeLaneShip(unsigned int const* ringID, int const* direction,
                                   unsigned int const* shipID)
{
    TradeLane* theLane = m_TradeLaneByRing.find(*ringID)->second;
    if (*direction == 1)
        theLane->forwardShips.push_back(*shipID);
    else
        theLane->backwardShips.push_back(*shipID);
}

// FUN_06f78dd0.
void CSystemInfo::RemoveTradeLaneShip(unsigned int const* shipID, unsigned int const* ringID)
{
    // The ring's lane, else the first. Retail reads the find result without testing it; the
    // ring comes from the client (IServerImpl::StopTradelane), so the port returns for a ring
    // that has no lane.
    TradeLane* theLane = m_TradeLanes.data();
    if (*ringID != 0)
    {
        std::map<unsigned int, TradeLane*>::iterator const found = m_TradeLaneByRing.find(*ringID);
        if (found == m_TradeLaneByRing.end())
            return;
        theLane = found->second;
    }
    // Set by the first removal and never reset, so later lanes skip backwardShips.
    bool removed = false;
    while (theLane != m_TradeLanes.data() + m_TradeLanes.size())
    {
        std::vector<unsigned int>::iterator found =
            std::find(theLane->forwardShips.begin(), theLane->forwardShips.end(), *shipID);
        if (found != theLane->forwardShips.end())
        {
            theLane->forwardShips.erase(found);
            theLane->lastForwardLeaveTime = (float)GetContentGameTime();
            removed = true;
        }
        if (!removed)
        {
            found = std::find(theLane->backwardShips.begin(), theLane->backwardShips.end(), *shipID);
            if (found != theLane->backwardShips.end())
            {
                theLane->backwardShips.erase(found);
                theLane->lastBackwardLeaveTime = (float)GetContentGameTime();
                removed = true;
            }
        }
        if (*ringID != 0)
            break;
        ++theLane;
    }
}

// FUN_06f78ee0.
std::vector<CContentPlayerState*>* CSystemInfo::GetPlayers()
{
    return &m_Players;
}

// FUN_06f767c0.
std::vector<TradeLane>* CSystemInfo::GetTradeLanes()
{
    return &m_TradeLanes;
}

// FUN_06f767d0.
void CSystemInfo::FindTradeLanesNear(Vector const* position, float radius,
                                     std::vector<TradeLane*>* out)
{
    out->clear();

    // -1.0f is DAT_06fb5e84.
    if (radius == -1.0f)
    {
        for (std::vector<TradeLane>::iterator lane = m_TradeLanes.begin();
             lane != m_TradeLanes.end(); ++lane)
        {
            TradeLane* lanePtr = &*lane;
            std::vector<TradeLane*>::iterator found = out->begin();
            while (found != out->end() && *found != lanePtr)
                ++found;
            if (found == out->end())
                out->push_back(lanePtr);
        }
        return;
    }

    // The squared radius is stored as a float.
    float const radiusSquared = radius * radius;
    for (std::vector<TradeLane>::iterator lane = m_TradeLanes.begin();
         lane != m_TradeLanes.end(); ++lane)
    {
        Vector closest;
        double const distance = DistanceSquaredToSegment(position, &lane->startPosition,
                                                         &lane->endPosition, &closest);
        // Unordered skips.
        if (!(distance < (double)radiusSquared))
            continue;
        TradeLane* lanePtr = &*lane;
        std::vector<TradeLane*>::iterator found = out->begin();
        while (found != out->end() && *found != lanePtr)
            ++found;
        if (found == out->end())
            out->insert(out->end(), 1, lanePtr);  // retail's re-find is discarded
    }
}

// Helpers local to this file.
namespace
{
    // FUN_06f792c0: both ring lists non-empty and their first rings have the same id.
    bool SameFirstRing(std::vector<TradeLaneRing> const& list, TradeLane const& lane)
    {
        if (list.empty() || lane.rings.empty())
            return false;
        return list.front().m_ObjectID == lane.rings.front().m_ObjectID;
    }
} // namespace

// FUN_06f76970.
void CSystemInfo::FindTradeLaneRingListsNear(Vector const* position, float radius,
                                             std::vector<std::vector<TradeLaneRing>>* out)
{
    out->clear();

    if (radius == -1.0f)                          // as in FUN_06f767d0
    {
        for (std::vector<TradeLane>::iterator lane = m_TradeLanes.begin();
             lane != m_TradeLanes.end(); ++lane)
        {
            std::vector<std::vector<TradeLaneRing>>::iterator found = out->begin();
            while (found != out->end() && !SameFirstRing(*found, *lane))
                ++found;
            if (found == out->end())
                out->push_back(lane->rings);
        }
        return;
    }

    float const radiusSquared = radius * radius;
    for (std::vector<TradeLane>::iterator lane = m_TradeLanes.begin();
         lane != m_TradeLanes.end(); ++lane)
    {
        Vector closest;
        double const distance = DistanceSquaredToSegment(position, &lane->startPosition,
                                                         &lane->endPosition, &closest);
        if (!(distance < (double)radiusSquared))
            continue;
        std::vector<std::vector<TradeLaneRing>>::iterator found = out->begin();
        while (found != out->end() && !SameFirstRing(*found, *lane))
            ++found;
        if (found == out->end())
            out->insert(out->end(), 1, lane->rings);
    }
}

// FUN_06f76b10.
int CSystemInfo::BuildTradeLanes(std::map<unsigned int, TradeLaneRingInfo>* rings)
{
    m_TradeLanes.clear();

    // Each lane restarts from begin().
    while (!rings->empty())
    {
        std::map<unsigned int, TradeLaneRingInfo>::iterator it = rings->begin();
        TradeLane lane;

        lane.rings.insert(lane.rings.end(), MakeTradeLaneRing(it->second));
        lane.placement.rotation = it->second.placement.rotation;
        if ((it->second.prevRing & ID_VALUE_MASK) == 0)
            lane.startPosition = it->second.position;
        if ((it->second.nextRing & ID_VALUE_MASK) == 0)
            lane.endPosition = it->second.position;

        unsigned int const firstID = it->second.objectID;
        unsigned int prevKey = it->second.prevRing;
        unsigned int nextKey = it->second.nextRing;
        rings->erase(it);

        // Walk prev_ring; each ring goes in front of the one reached before it (the end when
        // that one is not in the list).
        unsigned int lastID = firstID;
        it = rings->find(prevKey);
        while (it != rings->end())
        {
            std::vector<TradeLaneRing>::iterator before = lane.rings.begin();
            while (before != lane.rings.end() && before->m_ObjectID != lastID)
                ++before;
            lane.rings.insert(before, 1, MakeTradeLaneRing(it->second));
            if ((it->second.prevRing & ID_VALUE_MASK) == 0)
                lane.startPosition = it->second.position;
            lastID = prevKey;
            prevKey = it->second.prevRing;
            rings->erase(it);
            it = rings->find(prevKey);
        }

        // Walk next_ring from the first ring; each ring goes right after the one reached
        // before it. That one is always in the list (it was inserted in this pass), so
        // retail's "end + 0x44" for a miss is never taken.
        lastID = firstID;
        it = rings->find(nextKey);
        while (it != rings->end())
        {
            std::vector<TradeLaneRing>::iterator after = lane.rings.begin();
            while (after != lane.rings.end() && after->m_ObjectID != lastID)
                ++after;
            lane.rings.insert(after + 1, 1, MakeTradeLaneRing(it->second));
            if ((it->second.nextRing & ID_VALUE_MASK) == 0)
                lane.endPosition = it->second.position;
            lastID = nextKey;
            nextKey = it->second.nextRing;
            rings->erase(it);
            it = rings->find(nextKey);
        }

        m_TradeLanes.insert(m_TradeLanes.end(), 1, lane);
    }

    return (int)m_TradeLanes.size();
}

// FUN_06f77b40.
int CSystemInfo::GetTradeLaneRingOrder(unsigned int const* firstRing,
                                       unsigned int const* secondRing)
{
    if (*firstRing == 0 || *secondRing == 0)
        return 0;
    // End gives a null lane, not tested, as retail.
    std::map<unsigned int, TradeLane*>::iterator found = m_TradeLaneByRing.find(*firstRing);
    TradeLane* theLane = found != m_TradeLaneByRing.end() ? found->second : nullptr;
    std::vector<TradeLaneRing> const& rings = theLane->rings;
    size_t firstIndex = 0;
    while (firstIndex < rings.size() && rings[firstIndex].m_ObjectID != *firstRing)
        ++firstIndex;
    size_t secondIndex = 0;
    while (secondIndex < rings.size() && rings[secondIndex].m_ObjectID != *secondRing)
        ++secondIndex;
    return secondIndex == firstIndex + 1 ? 1 : -1;
}

// FUN_06f77e70.
bool CSystemInfo::GetLaneShipDistance(int const* direction, unsigned int const* ringID,
                                      Vector const* position, float* outDistance)
{
    // The find is not tested, as retail.
    TradeLane* theLane = m_TradeLaneByRing.find(*ringID)->second;
    std::vector<unsigned int> const& ships =
        *direction == 1 ? theLane->forwardShips : theLane->backwardShips;
    if (ships.empty())
        return false;

    float nearest = -1.0f;                                                          // an arg slot in retail
    Vector nearestPosition;
    for (std::vector<unsigned int>::const_iterator ship = ships.begin(); ship != ships.end(); ++ship)
    {
        Vector shipPosition;
        Matrix orientation;
        pub::SpaceObj::GetLocation(*ship, shipPosition, orientation);
        float const dx = position->x - shipPosition.x;                              // FUN_06eb7810
        float const dy = position->y - shipPosition.y;
        float const dz = position->z - shipPosition.z;
        double const distanceSq = ((double)dz * dz + (double)dy * dy) +
                                  (double)dx * dx;
        // The first ship (Nearest == -1), or a strictly nearer one.
        if (nearest == -1.0f || distanceSq < (double)nearest)
        {
            nearest = (float)distanceSq;
            nearestPosition = shipPosition;
        }
    }

    float const distance = (float)std::sqrt((double)nearest);
    *outDistance = distance;
    float const ax = position->x - nearestPosition.x;                               // FUN_06eb7810
    float const ay = position->y - nearestPosition.y;
    float const az = position->z - nearestPosition.z;
    // The lane's z axis: the third column of its placement.
    double const zx = theLane->placement.rotation.e[0][2];
    double const zy = theLane->placement.rotation.e[1][2];
    double const zz = theLane->placement.rotation.e[2][2];
    if (*direction == 1)
    {
        // Negative only when the dot product is below 0 (ordered).
        double const dot = (az * zz + ay * zy) + ax * zx;
        if (dot < 0.0)
            *outDistance = -distance;
    }
    else
    {
        // Negative only when it is above 0 (ordered); retail's operand order differs here.
        double const dot = (az * zz + zy * ay) + zx * ax;
        if (dot > 0.0)
            *outDistance = -distance;
    }
    return true;
}

// FUN_06f78070.
double CSystemInfo::GetTimeSinceLaneLeave(int const* direction, unsigned int const* ringID)
{
    // The find is not tested, as retail.
    TradeLane* theLane = m_TradeLaneByRing.find(*ringID)->second;
    float const leaveTime =
        *direction == 1 ? theLane->lastForwardLeaveTime : theLane->lastBackwardLeaveTime;
    if (leaveTime == -1.0f)
        return -1.0f;                                                               // DAT_06fb5e84
    return GetContentGameTime() - leaveTime;                                        // FUN_06efec10
}

// FUN_06f67050, also inlined in FUN_06f62120, FUN_06f62290 and FUN_06f62440. The original
// leaves the position unset (it is read only when a ring is found); here it is zeroed.
void TradeLaneRing::InitEmpty()
{
    m_ObjectID = 0;
    m_Position = {0.0f, 0.0f, 0.0f};
    SetMatrixIdentity(&m_Placement.rotation);
    m_Placement.translation = {0.0f, 0.0f, 0.0f};
    m_Reputation = 0xffffffff;
}
