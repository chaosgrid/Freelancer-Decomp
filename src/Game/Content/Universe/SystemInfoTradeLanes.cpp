// The trade lanes of a system declared in SystemInfo.h / TradeLane.h: building the lanes from
// the rings, the ships on them and the lane attacks.
//
// Retail: Content.dll.

#include "SystemInfo.h"
#include "SystemZoneEnumerator.h"

#include "NPCs/Cargo.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Encounters/Formations.h"
#include "NPCs/FactionProps.h"
#include "SpaceSupport/SpacePop.h"
#include "Encounters/RandomEncounters.h"
#include "Core/ContentRef.h"
#include "Core/RandomIndex.h"
#include "Server/Pub.h"
#include "DACOM/DACOM.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>
#include <utility>

// Helpers local to this file.
namespace
{
    // One ring record of BuildTradeLanes.
    TradeLaneRing MakeTradeLaneRing(TradeLaneRingInfo const& info)
    {
        TradeLaneRing ring;
        ring.ObjectID = info.ObjectID;
        ring.Position = info.Position;
        ring.Placement = info.Placement;
        ring.Reputation = info.Reputation;
        return ring;
    }
} // namespace

// StartPosition / EndPosition stay unset.
TradeLane::TradeLane()
{
    SetMatrixIdentity(&Placement.rotation);
    Placement.translation = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x06f77e00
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

// Retail: 0x06f77bd0
bool CSystemInfo::GetTradeLaneRingsByRing(unsigned int const* ringID,
                                          std::vector<TradeLaneRing>* outRings)
{
    std::map<unsigned int, TradeLane*>::iterator it = m_TradeLaneByRing.find(*ringID);
    if (it == m_TradeLaneByRing.end())
        return false;
    *outRings = it->second->Rings;
    return true;
}

// Helpers local to this file.
namespace
{
    // Retail: 0x06f778b0
    void SetRingPlacement(Transform* out, Matrix const* orientation)
    {
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
                out->rotation.e[row][column] = orientation->e[row][column];
        }
        out->translation = {0.0f, 0.0f, 0.0f};
    }

    // One live ring of RebuildTradeLanes, reputation -1.
    TradeLaneRing MakeLiveRing(unsigned int ringID)
    {
        Vector position;
        Matrix orientation;
        pub::SpaceObj::GetLocation(ringID, position, orientation);
        TradeLaneRing ring;
        SetRingPlacement(&ring.Placement, &orientation);
        ring.ObjectID = ringID;
        ring.Position = position;
        ring.Reputation = 0xffffffff;
        return ring;
    }
} // namespace

// Retail: 0x06f77090
int CSystemInfo::RebuildTradeLanes()
{
    // The ring map points into m_TradeLanes, so it is rebuilt with the lanes: a ring that is
    // gone since the last build has no lane.
    m_TradeLanes.clear();
    m_TradeLaneByRing.clear();

    // Every trade lane ring of the system (any distance).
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
        // match from index on, else every match below index.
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

        // The previous rings go to the front; every match below index and the first from
        // index on leave the scan list.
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
        lane.Rings = chain;
        lane.StartPosition = chain.front().Position;
        lane.Placement = chain.front().Placement;
        lane.EndPosition = chain.back().Position;
        m_TradeLanes.insert(m_TradeLanes.end(), 1, lane);
    }

    // The rings of every lane enter m_TradeLaneByRing and get their attack candidates; the
    // affiliation carries over from ring to ring when a lookup fails.
    for (std::vector<TradeLane>::iterator lane = m_TradeLanes.begin(); lane != m_TradeLanes.end(); ++lane)
    {
        unsigned int affiliation = NO_AFFILIATION;
        float laneMax = 0.0f;
        for (std::vector<TradeLaneRing>::size_type ringIndex = 0; ringIndex < lane->Rings.size(); ++ringIndex)
        {
            TradeLaneRing const ring = lane->Rings[ringIndex];
            m_TradeLaneByRing[ring.ObjectID] = &*lane;
            int rep = -1;
            pub::SpaceObj::GetSolarRep(ring.ObjectID, rep);
            pub::Reputation::GetAffiliation(rep, affiliation);

            TradeLaneRingCandidates found;
            found.RingIndex = (int)ringIndex;
            CollectRingCandidates(&ring, &ring.Position, &affiliation, &found);

            // The ring's largest weight, then the lane's; NaN never replaces.
            float ringMax = 0.0f;
            for (std::vector<std::pair<SystemZone*, float>>::const_iterator it = found.Candidates.begin();
                 it != found.Candidates.end(); ++it)
            {
                if (ringMax < it->second)
                    ringMax = it->second;
            }
            if (ringMax > laneMax)
                laneMax = ringMax;
            if (found.Candidates.empty())
                continue;

            TradeLaneRingCandidates entry;
            entry.RingIndex = found.RingIndex;
            entry.Candidates = found.Candidates;
            entry.MaxWeight = ringMax;
            lane->RingCandidates.insert(lane->RingCandidates.end(), 1, entry);
        }
        lane->MaxWeight = laneMax;
    }
    return (int)m_TradeLanes.size();
}

// Retail: 0x06f778e0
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
            placement.Orientation.e[row][column] = row == column ? 1.0f : 0.0f;
    }
    placement.Position = *position;
    bool blocked;
    CollectSpacePopZones(this, &placement, &atShip, &nearObject, &ahead, &blocked);

    // The zones at the ring, then the near ones. Retail keeps a running maximum that is
    // never read.
    for (int pass = 0; pass < 2; ++pass)
    {
        std::vector<SystemZone*> const& zones = pass == 0 ? atShip : nearObject;
        for (std::vector<SystemZone*>::const_iterator it = zones.begin(); it != zones.end(); ++it)
        {
            SystemZone* zone = *it;
            if (zone->Path == nullptr)
                continue;
            float hostileFrom;
            float hostileTo;
            GetHostileFactionShares(zone->GetPopulationFactions(), affiliation, &hostileFrom,
                                    &hostileTo);
            if (!(hostileTo > 0.0f))
                continue;
            float const weight = zone->GetTradelaneAttack();
            if (weight > 0.0f)
                out->Candidates.insert(out->Candidates.end(), 1,
                                       std::pair<SystemZone*, float>(zone, weight));
        }
    }
}

// Helpers local to this file.
namespace
{
    // Used twice by SpawnTradeLaneAttack. source arrives as a by-value copy, so out may be
    // the object source was copied from (the encounter loop).
    void CollectHostileFactions(WeightedVector<unsigned int> source, unsigned int affiliation,
                                WeightedVector<unsigned int>* out)
    {
        out->Items.clear();
        for (std::vector<std::pair<unsigned int, float>>::const_iterator it =
                 source.Items.begin();
             it != source.Items.end(); ++it)
        {
            if ((GetFactionFeelingMask(it->first, affiliation) & FEELING_HOSTILE) != 0)
                out->Items.push_back(*it);
        }
    }

    // The source name of the error lines.
    char const TRADE_LANES_SOURCE[] = "SystemInfoTradeLanes.cpp";
    // The encounters whose lane attack has been reported.
    std::set<unsigned int> g_ReportedLaneAttackEncounters;

    // Logs once per encounter why its lane attack is not spawned.
    void ReportLaneAttackEncounter(int line, unsigned int encounterID, unsigned int ringID,
                                   char const* problem)
    {
        if (!g_ReportedLaneAttackEncounters.insert(encounterID).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: Encounter 0x%08x, picked for a lane attack at ring 0x%08x, "
                "%s; the attack is not spawned\n",
                TRADE_LANES_SOURCE, line, encounterID, ringID, problem);
    }
} // namespace

// Retail: 0x06f782e0
void CSystemInfo::SpawnTradeLaneAttack(CContentPlayerShip* playerShip, int const* direction,
                                       int entryIndex, TradeLane** lane)
{
    // The player state is not null-tested.
    unsigned int shipID = playerShip->SpaceObjID;
    if ((FindContentPlayerStateByShip(&shipID)->GetFlags() & PLAYER_FLAG_MISSION_DEST_SYSTEM) != 0)
        return;

    // Within 180 s of the last roll only a LastAttackTime equal to 0 goes on (NaN returns).
    TradeLane* const theLane = *lane;
    if (!(GetContentGameTime() - (double)theLane->LastAttackTime > 180.0)
        && theLane->LastAttackTime != 0.0f)
        return;
    theLane->LastAttackTime = (float)GetContentGameTime();

    // rand() scaled by 2^-15; unordered returns.
    if (!((double)rand() * (1.0 / 32768.0) < (double)theLane->MaxWeight))
        return;

    // A destroyed ring (relative health equal to 0) stops it. A failed call leaves health
    // non-zero, as in the original, so it goes on.
    for (std::vector<TradeLaneRing>::iterator ring = theLane->Rings.begin();
         ring != theLane->Rings.end(); ++ring)
    {
        float health = 1.0f;
        pub::SpaceObj::GetRelativeHealth(ring->ObjectID, health);
        if (health == 0.0f)
            return;
    }

    // Over a copy of the ring entries: draw one by weight until a ring ahead of the ship --
    // beyond the next ring in the travel direction -- has no player ship within 5000; every
    // other draw is erased.
    std::vector<TradeLaneRingCandidates> candidates = theLane->RingCandidates;
    TradeLaneRingCandidates* selected = nullptr;
    float distanceSq = 0.0f;
    while (!candidates.empty() && selected == nullptr)
    {
        TradeLaneRingCandidates* pick = PickByWeight(
            candidates.data(), candidates.data() + candidates.size(),
            [](TradeLaneRingCandidates const& entry) { return entry.MaxWeight; });
        int const travel = *direction;
        if ((travel == 1 && pick->RingIndex > entryIndex + 1)
            || (travel == -1 && pick->RingIndex < entryIndex - 1))
        {
            TradeLaneRing const ring = theLane->Rings[pick->RingIndex];
            float const radius = 5000.0f;
            if (!IsPlayerShipNear(&ring.Position, &radius, &distanceSq))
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
        selected->Candidates.data(), selected->Candidates.data() + selected->Candidates.size(),
        [](std::pair<SystemZone*, float> const& entry) { return entry.second; })->first;

    std::vector<int> indices;
    indices.reserve(zone->Population.Encounters.size());

    // The ring's owner (return codes ignored; GetAffiliation stores -1 on failure). The
    // original leaves rep unset when GetSolarRep fails; here it starts at -1.
    TradeLaneRing const ring = theLane->Rings[selected->RingIndex];
    int rep = -1;
    unsigned int affiliation = 0;
    pub::SpaceObj::GetSolarRep(ring.ObjectID, rep);
    pub::Reputation::GetAffiliation(rep, affiliation);

    // The encounters whose factions hold one hostile to the owner.
    for (int index = 0; (unsigned int)index < zone->Population.Encounters.size(); ++index)
    {
        // hostile starts as a copy of the encounter's factions and is then filtered in place
        // from a second copy.
        WeightedVector<unsigned int> hostile(zone->Population.Encounters[index].Factions);
        CollectHostileFactions(hostile, affiliation, &hostile);
        if (!hostile.Items.empty())
            indices.push_back(index);
    }

    // One of them uniformly (signed, truncating) and its first formation. The list is empty
    // when the zone has dropped the encounters that made the ring a candidate; an encounter
    // file with no [EncounterFormation] (reported at load) has no formation to send.
    if (indices.empty())
        return;
    int const count = (int)indices.size();
    int const picked = indices.data()[RandomIndex(count)];
    EncounterParameters const& encounter = zone->Population.Encounters[picked];
    unsigned int const encounterID = encounter.m_Nickname.ID;
    if (encounter.GetFormations().empty())
        return;
    EncounterFormation const* formation = encounter.GetFormations().data();

    WeightedVector<unsigned int> hostileFactions;
    CollectHostileFactions(formation->Factions, affiliation, &hostileFactions);

    // A "TLParams" object (RAND_ENC_PARAMS_TL); the result is not tested. The ref holder
    // releases it.
    RefHandle<CRandEncParams> params;
    CreateRandEncParamsByType(RAND_ENC_PARAMS_TL, &params.Pointer);
    CRandEncTLParams* attack = static_cast<CRandEncTLParams*>(params.Pointer);

    attack->TargetTradelane = ring.ObjectID;
    attack->TargetObjectID = ring.ObjectID;
    attack->GotoTargetID = ring.ObjectID;
    attack->Direction = *direction;
    attack->TargetZone = zone;

    // The attackers' faction by weight: one of the formation's factions that is hostile to the
    // ring's owner and has a weight.
    std::pair<unsigned int, float>* const hostileEnd =
        hostileFactions.Items.data() + hostileFactions.Items.size();
    std::pair<unsigned int, float> const* const attacker = PickByWeight(
        hostileFactions.Items.data(), hostileEnd,
        [](std::pair<unsigned int, float> const& entry) { return entry.second; });
    if (attacker == hostileEnd)
    {
        ReportLaneAttackEncounter(__LINE__, encounterID, ring.ObjectID,
                                  "has no faction with a weight that can fly its first formation "
                                  "and is hostile to the ring's owner");
        return;
    }
    attack->AttackerRep = (int)attacker->first;

    // formation_by_class goes through the faction the encounter last picked for the formation;
    // a formation that has no picked faction has no formation list to look in.
    if (!formation->FormationByClass.IsEmpty() && GetFactionProps(&formation->Faction) == nullptr)
    {
        ReportLaneAttackEncounter(__LINE__, encounterID, ring.ObjectID,
                                  "has formation_by_class, but its first formation has no picked "
                                  "faction with [FactionProps]");
        return;
    }

    attack->System = this;
    attack->FormationsToSpawn = 1;
    RandEncPosition position;
    position.Position = {0.0f, 0.0f, (float)(*direction * 1400)};
    position.Weight = 80.0f;
    attack->Positions.push_back(position);
    attack->FormationsToSpawn = 1;
    attack->ControllerID = g_SpacePopControllerID;

    // Per formation to spawn, the encounter formation as a formation line: formation_by_class
    // through the faction's formations (GetFormation, result ignored), else formation.
    for (int formed = 0; formed < attack->FormationsToSpawn; ++formed)
    {
        RandEncFormation entry;
        entry.Nickname.Clear();
        if (!formation->FormationByClass.IsEmpty())
            GetFactionProps(&formation->Faction)->GetFormation(&formation->FormationByClass.ID,
                                                               &entry.Nickname.ID);
        else
            entry.Nickname.ID = formation->Formation.ID;
        entry.FormationArch = FindFormation(&entry.Nickname.ID);
        entry.MinCount = 0;
        entry.MaxCount = 0;
        for (std::vector<EncounterShip>::const_iterator line = formation->Ships.begin();
             line != formation->Ships.end(); ++line)
        {
            entry.MinCount += line->MinCount;
            entry.MaxCount += line->MaxCount;
            RandEncShipChoice choice;
            choice.ShipClasses = line->ShipClasses;
            choice.Weight = 1.0f;
            entry.ShipChoices.push_back(choice);
        }
        // A copy of entry gets weight 1.0 and is appended; the copy, then entry, die.
        {
            RandEncFormation weighted(entry);
            weighted.Weight = 1.0f;
            attack->Formations.push_back(weighted);
        }
    }

    // The CRandEncTLParams override.
    attack->Spawn(false);
}

// Retail reads the head node's value for an unknown ring.
// Retail: 0x06f78110
void CSystemInfo::AddTradeLaneShip(unsigned int const* ringID, int const* direction,
                                   unsigned int const* shipID)
{
    TradeLane* theLane = m_TradeLaneByRing.find(*ringID)->second;
    if (*direction == 1)
        theLane->ForwardShips.push_back(*shipID);
    else
        theLane->BackwardShips.push_back(*shipID);
}

// Retail: 0x06f78dd0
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
    // Set by the first removal and never reset, so later lanes skip BackwardShips.
    bool removed = false;
    while (theLane != m_TradeLanes.data() + m_TradeLanes.size())
    {
        std::vector<unsigned int>::iterator found =
            std::find(theLane->ForwardShips.begin(), theLane->ForwardShips.end(), *shipID);
        if (found != theLane->ForwardShips.end())
        {
            theLane->ForwardShips.erase(found);
            theLane->LastForwardLeaveTime = (float)GetContentGameTime();
            removed = true;
        }
        if (!removed)
        {
            found = std::find(theLane->BackwardShips.begin(), theLane->BackwardShips.end(), *shipID);
            if (found != theLane->BackwardShips.end())
            {
                theLane->BackwardShips.erase(found);
                theLane->LastBackwardLeaveTime = (float)GetContentGameTime();
                removed = true;
            }
        }
        if (*ringID != 0)
            break;
        ++theLane;
    }
}

// Retail: 0x06f78ee0
std::vector<CContentPlayerState*>* CSystemInfo::GetPlayers()
{
    return &m_Players;
}

// Retail: 0x06f767c0
std::vector<TradeLane>* CSystemInfo::GetTradeLanes()
{
    return &m_TradeLanes;
}

// Retail: 0x06f767d0
void CSystemInfo::FindTradeLanesNear(Vector const* position, float radius,
                                     std::vector<TradeLane*>* out)
{
    out->clear();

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
        double const distance = DistanceSquaredToSegment(position, &lane->StartPosition,
                                                         &lane->EndPosition, &closest);
        // Unordered skips.
        if (!(distance < (double)radiusSquared))
            continue;
        TradeLane* lanePtr = &*lane;
        std::vector<TradeLane*>::iterator found = out->begin();
        while (found != out->end() && *found != lanePtr)
            ++found;
        if (found == out->end())
            out->insert(out->end(), 1, lanePtr);
    }
}

// Helpers local to this file.
namespace
{
    // Both ring lists non-empty and their first rings have the same id.
    // Retail: 0x06f792c0
    bool SameFirstRing(std::vector<TradeLaneRing> const& list, TradeLane const& lane)
    {
        if (list.empty() || lane.Rings.empty())
            return false;
        return list.front().ObjectID == lane.Rings.front().ObjectID;
    }
} // namespace

// Retail: 0x06f76970
void CSystemInfo::FindTradeLaneRingListsNear(Vector const* position, float radius,
                                             std::vector<std::vector<TradeLaneRing>>* out)
{
    out->clear();

    if (radius == -1.0f)                          // as in FindTradeLanesNear
    {
        for (std::vector<TradeLane>::iterator lane = m_TradeLanes.begin();
             lane != m_TradeLanes.end(); ++lane)
        {
            std::vector<std::vector<TradeLaneRing>>::iterator found = out->begin();
            while (found != out->end() && !SameFirstRing(*found, *lane))
                ++found;
            if (found == out->end())
                out->push_back(lane->Rings);
        }
        return;
    }

    float const radiusSquared = radius * radius;
    for (std::vector<TradeLane>::iterator lane = m_TradeLanes.begin();
         lane != m_TradeLanes.end(); ++lane)
    {
        Vector closest;
        double const distance = DistanceSquaredToSegment(position, &lane->StartPosition,
                                                         &lane->EndPosition, &closest);
        if (!(distance < (double)radiusSquared))
            continue;
        std::vector<std::vector<TradeLaneRing>>::iterator found = out->begin();
        while (found != out->end() && !SameFirstRing(*found, *lane))
            ++found;
        if (found == out->end())
            out->insert(out->end(), 1, lane->Rings);
    }
}

// Retail: 0x06f76b10
int CSystemInfo::BuildTradeLanes(std::map<unsigned int, TradeLaneRingInfo>* rings)
{
    m_TradeLanes.clear();

    // Each lane restarts from begin().
    while (!rings->empty())
    {
        std::map<unsigned int, TradeLaneRingInfo>::iterator it = rings->begin();
        TradeLane lane;

        lane.Rings.insert(lane.Rings.end(), MakeTradeLaneRing(it->second));
        lane.Placement.rotation = it->second.Placement.rotation;
        if ((it->second.PrevRing & ID_VALUE_MASK) == 0)
            lane.StartPosition = it->second.Position;
        if ((it->second.NextRing & ID_VALUE_MASK) == 0)
            lane.EndPosition = it->second.Position;

        unsigned int const firstID = it->second.ObjectID;
        unsigned int prevKey = it->second.PrevRing;
        unsigned int nextKey = it->second.NextRing;
        rings->erase(it);

        // Walk prev_ring; each ring goes in front of the one reached before it (the end when
        // that one is not in the list).
        unsigned int lastID = firstID;
        it = rings->find(prevKey);
        while (it != rings->end())
        {
            std::vector<TradeLaneRing>::iterator before = lane.Rings.begin();
            while (before != lane.Rings.end() && before->ObjectID != lastID)
                ++before;
            lane.Rings.insert(before, 1, MakeTradeLaneRing(it->second));
            if ((it->second.PrevRing & ID_VALUE_MASK) == 0)
                lane.StartPosition = it->second.Position;
            lastID = prevKey;
            prevKey = it->second.PrevRing;
            rings->erase(it);
            it = rings->find(prevKey);
        }

        // Walk next_ring from the first ring; each ring goes right after the one reached
        // before it. That one is always in the list (it was inserted in this pass), so the
        // original's insert past the end for a miss is never taken.
        lastID = firstID;
        it = rings->find(nextKey);
        while (it != rings->end())
        {
            std::vector<TradeLaneRing>::iterator after = lane.Rings.begin();
            while (after != lane.Rings.end() && after->ObjectID != lastID)
                ++after;
            lane.Rings.insert(after + 1, 1, MakeTradeLaneRing(it->second));
            if ((it->second.NextRing & ID_VALUE_MASK) == 0)
                lane.EndPosition = it->second.Position;
            lastID = nextKey;
            nextKey = it->second.NextRing;
            rings->erase(it);
            it = rings->find(nextKey);
        }

        m_TradeLanes.insert(m_TradeLanes.end(), 1, lane);
    }

    return (int)m_TradeLanes.size();
}

// Retail: 0x06f77b40
int CSystemInfo::GetTradeLaneRingOrder(unsigned int const* firstRing,
                                       unsigned int const* secondRing)
{
    if (*firstRing == 0 || *secondRing == 0)
        return 0;
    // End gives a null lane, not tested, as retail.
    std::map<unsigned int, TradeLane*>::iterator found = m_TradeLaneByRing.find(*firstRing);
    TradeLane* theLane = found != m_TradeLaneByRing.end() ? found->second : nullptr;
    std::vector<TradeLaneRing> const& rings = theLane->Rings;
    size_t firstIndex = 0;
    while (firstIndex < rings.size() && rings[firstIndex].ObjectID != *firstRing)
        ++firstIndex;
    size_t secondIndex = 0;
    while (secondIndex < rings.size() && rings[secondIndex].ObjectID != *secondRing)
        ++secondIndex;
    return secondIndex == firstIndex + 1 ? 1 : -1;
}

// Retail: 0x06f77e70
bool CSystemInfo::GetLaneShipDistance(int const* direction, unsigned int const* ringID,
                                      Vector const* position, float* outDistance)
{
    // The find is not tested, as retail.
    TradeLane* theLane = m_TradeLaneByRing.find(*ringID)->second;
    std::vector<unsigned int> const& ships =
        *direction == 1 ? theLane->ForwardShips : theLane->BackwardShips;
    if (ships.empty())
        return false;

    float nearest = -1.0f;
    Vector nearestPosition;
    for (std::vector<unsigned int>::const_iterator ship = ships.begin(); ship != ships.end(); ++ship)
    {
        Vector shipPosition;
        Matrix orientation;
        pub::SpaceObj::GetLocation(*ship, shipPosition, orientation);
        float const dx = position->x - shipPosition.x;
        float const dy = position->y - shipPosition.y;
        float const dz = position->z - shipPosition.z;
        double const distanceSq = ((double)dz * dz + (double)dy * dy) +
                                  (double)dx * dx;
        // The first ship (nearest == -1), or a strictly nearer one.
        if (nearest == -1.0f || distanceSq < (double)nearest)
        {
            nearest = (float)distanceSq;
            nearestPosition = shipPosition;
        }
    }

    float const distance = (float)std::sqrt((double)nearest);
    *outDistance = distance;
    float const ax = position->x - nearestPosition.x;
    float const ay = position->y - nearestPosition.y;
    float const az = position->z - nearestPosition.z;
    // The lane's z axis: the third column of its placement.
    double const zx = theLane->Placement.rotation.e[0][2];
    double const zy = theLane->Placement.rotation.e[1][2];
    double const zz = theLane->Placement.rotation.e[2][2];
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

// Retail: 0x06f78070
double CSystemInfo::GetTimeSinceLaneLeave(int const* direction, unsigned int const* ringID)
{
    // The find is not tested, as retail.
    TradeLane* theLane = m_TradeLaneByRing.find(*ringID)->second;
    float const leaveTime =
        *direction == 1 ? theLane->LastForwardLeaveTime : theLane->LastBackwardLeaveTime;
    if (leaveTime == -1.0f)
        return -1.0f;
    return GetContentGameTime() - leaveTime;
}

// The original leaves the position unset (it is read only when a ring is found); here it is
// zeroed.
// Retail: 0x06f67050
void TradeLaneRing::InitEmpty()
{
    ObjectID = 0;
    Position = {0.0f, 0.0f, 0.0f};
    SetMatrixIdentity(&Placement.rotation);
    Placement.translation = {0.0f, 0.0f, 0.0f};
    Reputation = 0xffffffff;
}
