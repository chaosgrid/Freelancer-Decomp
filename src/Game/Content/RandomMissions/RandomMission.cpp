// The random mission data (CRandomMissionData and its TU47 base CRmMissionDataBase) and the
// random mission loader (CRandomMissionLoader) declared in RandomMission.h: the TU27 members and
// loader slots 3, 4, 6 and 7 with their helpers, the TU47 base members, loader dtor and factory.
//
// Retail: Content.dll, TU27 (06ef0550-06ef2070) and TU47 (06f4d220-06f4d540).

#include "RandomMission.h"

#include "Bases/BaseDB.h"                 // FindContentBaseInfo
#include "Core/ContentInternal.h"         // ContentMathEngine
#include "Core/IDLists.h"                 // AppendUnique
#include "Core/ContentPlayerState.h"      // FindContentPlayerState
#include "Core/RandomIndex.h"
#include "NPCs/FactionProps.h"            // GetFactionProps, FACTION_LEGALITY_*
#include "RandomMissionDB.h"    // RegisterRmDestSystem, RmRef
#include "RandomMissionGen.h"   // RmOfferQuery, RmDifficultyToMoney
#include "RandomMissionOffer.h" // CRmOffer
#include "SpaceSupport/GateLocks.h"       // IsContentGateLocked, CollectContentGateLocks
#include "Universe/SystemConnections.h"   // GetNextHopConnectionObject, GetConnectionGotoSystem
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/WeightedVector.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

// Types and helpers local to this file.
namespace
{

    // .rdata DAT_06fb7608: game units per range unit (300).
    float const RM_RANGE_SCALE = 300.0f;

    // Zone enumerator of FUN_06ef1810 (vtable 06fb782c, 0x14 bytes); the reader is unused.
    struct CRmZoneEnumerator : public pub::System::CZoneEnumerator
    {
        std::vector<unsigned int> Zones;            // +0x04 (alloc byte) / +0x08..+0x10

        void OnZone(unsigned int const* zoneID, INIReader* /*Reader*/) override
        {
            Zones.push_back(*zoneID);
        }
    };

    // The zone filter inlined in FUN_06ef0e30 / FUN_06ef0f20 / FUN_06ef1240: every zone of
    // the InZones result that System knows and whose mission_type is lawful or unlawful
    // (+0x12 / +0x13) is appended once (FUN_06f95e00).
    void CollectMissionZones(CSystemInfo* system, Vector const& position, float radius,
                             std::vector<unsigned int>* outZones)
    {
        unsigned int zoneIDs[0x100];
        // Retail leaves the count uninitialised; pub::System::InZones always writes it.
        unsigned int count = 0;
        pub::System::InZones(system->GetSystemID(), position, radius, zoneIDs, 0x100, count);
        for (unsigned int index = 0; index < count; ++index)
        {
            SystemZone* zone = system->FindZone(zoneIDs[index]);
            if (zone != nullptr && (zone->Lawful || zone->Unlawful))
                AppendUnique(outZones, zoneIDs[index]);
        }
    }

    // The population filter inlined twice in FUN_06ef1810: every populating group except
    // 0x62e8 that OfferGroup feels at or below -0.2 (DAT_06fb75e0; greater and unordered skip)
    // is appended once (FUN_06f95e00). pub::Zone::GetPopulation's result is not tested.
    void CollectHostileGroups(unsigned int zoneID, int offerGroup,
                              std::vector<unsigned int>* outGroups)
    {
        WeightedVector<unsigned int> const* population = nullptr;
        pub::Zone::GetPopulation(zoneID, population);
        unsigned int const offerGroupID = (unsigned int)offerGroup;
        for (std::vector<std::pair<unsigned int, float>>::const_iterator it =
                 population->Items.begin();
             it != population->Items.end(); ++it)
        {
            // TODO: which reputation group 0x62e8 is (an id constant in the listing).
            if (it->first == 0x62e8)
                continue;
            // Retail keeps the previous stack value when GetReputation fails (-4, unknown
            // group) without writing it; the port starts from 0.
            float feeling = 0.0f;
            pub::Reputation::GetReputation(offerGroupID, it->first, feeling);
            if (feeling < -0.2f || feeling == -0.2f)
                AppendUnique(outGroups, it->first);
        }
    }

    // The random pick inlined in FUN_06ef15b0 and FUN_06ef1810, the same expression as
    // FUN_06f4d200 (signed division).
    unsigned int PickRandomID(std::vector<unsigned int> const& ids)
    {
        int const count = (int)ids.size();
        int index = 0;
        if (count - 1 != 0)
            index = RandomIndex(count);
        return ids[index];
    }
} // namespace

// =======================================================================================
// CRandomMissionData
// =======================================================================================

// FUN_06ef0600 (cdecl): operator new(0x88); always returns true, *OutMission 0 on failure.
bool CRandomMissionData::Create(CRandomMissionData** outMission)
{
    *outMission = new (std::nothrow) CRandomMissionData();
    return true;
}

// FUN_06ef06d0 (deleting dtor FUN_06ef0550, thunk LAB_06ef2060). The list, tree path and
// base (~FmtStr +0x24) then die in the port's member order.
CRandomMissionData::~CRandomMissionData()
{
    if (ObjectiveZone != 0)
    {
        std::vector<unsigned int>::iterator it =
            std::find(g_RmObjectiveZones.begin(), g_RmObjectiveZones.end(), ObjectiveZone);
        if (it != g_RmObjectiveZones.end())
            g_RmObjectiveZones.erase(it);
    }
    for (std::list<CRmOffer*>::iterator it = Offers.begin(); it != Offers.end(); ++it)
        (*it)->Release();
}

// FUN_06ef0810. The tree path is not saved.
void CRandomMissionData::Save(FILE* file)
{
    CRmMissionDataBase::Save(file);
    fprintf(file, "enemy_group = %u\n", EnemyGroup);
    fprintf(file, "dest_sys = %u\n", DestSys);
    fprintf(file, "objective_pos = %g,%g,%g\n", (double)ObjectivePos.x,
            (double)ObjectivePos.y, (double)ObjectivePos.z);
    fprintf(file, "objective_zone = %u\n", ObjectiveZone);
    fprintf(file, "random_seed = %u\n", RandomSeed);
    fprintf(file, "\n");
}

// LAB_06ef0890. The base's result is not read. The position values are read as integers
// (FILD). FUN_06f937c0 appends the zone; the find that follows it in retail has no effect.
void CRandomMissionData::LoadValue(INIReader* reader)
{
    CRmMissionDataBase::LoadValue(reader);
    if (reader->IsValue("enemy_group"))
    {
        EnemyGroup = (unsigned int)reader->GetValueInt(0);
        return;
    }
    if (reader->IsValue("dest_sys"))
    {
        DestSys = (unsigned int)reader->GetValueInt(0);
        return;
    }
    if (reader->IsValue("objective_pos"))
    {
        ObjectivePos = {(float)reader->GetValueInt(0),
                        (float)reader->GetValueInt(1),
                        (float)reader->GetValueInt(2)};
        return;
    }
    if (reader->IsValue("objective_zone"))
    {
        ObjectiveZone = (unsigned int)reader->GetValueInt(0);
        AppendUnique(&g_RmObjectiveZones, ObjectiveZone);
        return;
    }
    if (reader->IsValue("random_seed"))
        RandomSeed = (unsigned int)reader->GetValueInt(0);
}

// =======================================================================================
// CRandomMissionLoader -- TU27 slots and helpers
// =======================================================================================

// FUN_06ef09c0. The argument is not read (Load passes 1, CreateMission 0). srand(randomSeed)
// makes the tree walk repeat the saved mission. 2 when the offer list is still empty, else 0.
int CRandomMissionLoader::FinalizeMission(int /*Unused*/)
{
    int result = 0;
    RmOfferQuery query;
    query.OfferGroup = m_Mission->OfferGroup;
    query.EnemyGroup = m_Mission->EnemyGroup;
    query.Reward = m_Mission->Reward;
    query.RepReward = m_Mission->RepReward;
    query.RepHit = m_Mission->RepHit;
    query.OfferBase = m_Mission->OfferBase;
    query.Difficulty = m_Mission->Difficulty;
    query.ObjectiveZone = m_Mission->ObjectiveZone;
    query.ObjectivePos = m_Mission->ObjectivePos;
    query.PlayerID = m_Mission->PlayerID;
    query.DestSys = m_Mission->DestSys;

    RmRef<CRmOffer> offer;
    std::srand(m_Mission->RandomSeed);
    // DAT_06fcf25c vtable +0xc.
    if (g_RandomMissionGenerator->BuildOffer(&query, offer.GetAddress(), &m_Mission->TreePath))
    {
        m_Mission->Offers.push_back(offer.Get());           // FUN_06f1e390 at the end
        offer->AddRef();
        m_Mission->Description = offer->Text;                 // FmtStr::operator= (offer +0x3c)
    }

    if (m_Mission->Offers.empty())
        result = 2;
    return result;
}

// LAB_06ef0b00. The new mission is not null-tested; *OutMission gets it without an AddRef.
bool CRandomMissionLoader::Load(INIReader* reader, CRandomMissionData** outMission,
                                unsigned int playerID)
{
    bool loaded = false;
    INIReader::State savedState;
    reader->GetState(savedState);
    reader->Reset();

    if (m_Mission != nullptr)
    {
        m_Mission->Release();
        m_Mission = nullptr;
    }
    CRandomMissionData::Create(&m_Mission);
    m_Mission->PlayerID = playerID;

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("RandomMission"))
            continue;
        while (reader->ReadValue())
            m_Mission->LoadValue(reader);
        loaded = FinalizeMission(1) == 0;
    }

    reader->SetState(savedState);
    *outMission = m_Mission;
    return loaded;
}

// FUN_06ef0be0. The title uses the LOADER's mission's system (retail reads [this + 8], not the
// argument). +0x58 (IconTextureId) carries the reward and +0x5c (Filter) the player; OfferId
// and OfferKind are not written.
void CRandomMissionLoader::GetOfferDescription(CRandomMissionData const* inMission,
                                               MissionVendorOfferDescription* outDescription)
{
    outDescription->BaseID = inMission->OfferBase;
    outDescription->MissionClass =
        (unsigned int)inMission->Offers.front()->Type + 1;

    outDescription->Title.BeginMadLib(0x734);
    outDescription->Title.AppendSystem(m_Mission->DestSys);
    outDescription->Title.EndMadLib();

    outDescription->Description.BeginMadLib(0x72a);
    // Retail reuses the argument slot for the name id; GetGroupName always writes it.
    unsigned int groupNameID = 0;
    pub::Reputation::GetGroupName((unsigned int)inMission->OfferGroup, groupNameID);
    outDescription->Description.AppendString(groupNameID);
    outDescription->Description.EndMadLib();

    outDescription->Briefing = inMission->Description;
    outDescription->IconTextureID = (unsigned int)inMission->Reward;
    outDescription->Filter = inMission->PlayerID;
}

// FUN_06ef0c90. The route is walked one connection at a time (TU41 FUN_06f29c10 /
// FUN_06f2a240); a missing hop or a gate locked for the player or everybody (TU53
// FUN_06f6d2b0) blocks it.
bool CRandomMissionLoader::IsRouteBlocked(unsigned int fromSystem, unsigned int toSystem,
                                          unsigned int playerID)
{
    if (fromSystem == toSystem)
        return false;
    if (fromSystem == 0 || toSystem == 0 || playerID == 0)
        return true;

    bool blocked = false;
    std::vector<unsigned int> lockedGates;
    CollectContentGateLocks(playerID, lockedGates);
    unsigned int current = fromSystem;
    while (current != toSystem)
    {
        unsigned int const connection =
            GetNextHopConnectionObject(current, toSystem, m_Mission->JumpPref);
        if (connection == 0)
        {
            blocked = true;
            break;
        }
        if (std::find(lockedGates.begin(), lockedGates.end(), connection) != lockedGates.end())
        {
            blocked = true;
            break;
        }
        GetConnectionGotoSystem(current, connection, &current);
    }
    return blocked;
}

// LAB_06ef0dc0.
bool CRandomMissionLoader::CanAccept(CRandomMissionData const* /*Unused*/, FmtStr* outReason,
                                     int* outCode)
{
    bool blocked = false;
    // Retail's slot holds the pushed ECX until pub::GetSystem writes it.
    unsigned int offerSystem = 0;
    pub::GetSystem(offerSystem, m_Mission->OfferBase);
    if (offerSystem == m_Mission->DestSys)
        return !blocked;

    blocked = IsRouteBlocked(offerSystem, m_Mission->DestSys, m_Mission->PlayerID);
    if (blocked)
    {
        outReason->BeginMadLib(0x740);
        outReason->EndMadLib();
        *outCode = 2;
    }
    return !blocked;
}

// FUN_06ef0e30. Returns on Range <= 0 and unordered (DAT_06fb444c).
void CRandomMissionLoader::CollectZonesInRange(unsigned int /*PlayerId*/, CSystemInfo* system,
                                               Vector const* position, float range,
                                               std::vector<unsigned int>* outZones)
{
    if (!(range > 0.0f))
        return;
    CollectMissionZones(system, *position, range * RM_RANGE_SCALE, outZones);
}

// FUN_06ef0f20. Range > 10 (DAT_06fb7614). For every trade lane within Range * 300
// (FUN_06f767d0) the nearer end is the entry and the other the exit; the exit is searched
// again with the range left (the recursion also runs when it is <= 0 and returns at once).
void CRandomMissionLoader::CollectZonesAlongTradeLanes(unsigned int playerID,
                                                       CSystemInfo* system,
                                                       Vector const* position, float range,
                                                       std::vector<unsigned int>* outZones)
{
    if (!(range > 10.0f))
        return;

    std::vector<TradeLane*> lanes;
    system->FindTradeLanesNear(position, range * RM_RANGE_SCALE, &lanes);
    for (std::vector<TradeLane*>::iterator laneIt = lanes.begin(); laneIt != lanes.end();
         ++laneIt)
    {
        TradeLane const* lane = *laneIt;
        Vector const& start = lane->StartPosition;
        Vector const& end = lane->EndPosition;
        // Retail builds Start - End (FUN_06eb7810) and never reads it.

        // Each difference is stored as a float; the sums of squares (z, y, x order) are
        // stored as floats too.
        float const startDx = start.x - position->x;
        float const startDy = start.y - position->y;
        float const startDz = start.z - position->z;
        float const startDistSq = (float)(
            (double)startDz * startDz + (double)startDy * startDy +
            (double)startDx * startDx);
        float const endDx = end.x - position->x;
        float const endDy = end.y - position->y;
        float const endDz = end.z - position->z;
        float const endDistSq = (float)(
            (double)endDz * endDz + (double)endDy * endDy +
            (double)endDx * endDx);


        // The start only when strictly nearer; unordered takes the end branch.
        float distance = 0.0f;
        Vector exit;
        if (startDistSq < endDistSq)
        {
            ContentMathEngine()->Sqrt(distance, startDistSq);
            exit = end;
        }
        else
        {
            ContentMathEngine()->Sqrt(distance, endDistSq);
            exit = start;
        }

        if (!(distance > 0.0f))
            continue;
        double const remaining = (double)range -
                                 (double)distance / RM_RANGE_SCALE - 10.0;
        if (!(remaining > 0.0))
            continue;

        // DAT_06fb7610: the recursion gets the float, the compare uses the unrounded value.
        double const exitRangeExact = remaining - 10.0;
        float const exitRange = (float)exitRangeExact;
        if (exitRangeExact > 0.0)
            CollectMissionZones(system, exit, exitRange * RM_RANGE_SCALE, outZones);

        CollectZonesAlongTradeLanes(playerID, system, &exit, exitRange, outZones);
        CollectZonesThroughJumps(playerID, system, &exit, exitRange, outZones);
    }
}

// FUN_06ef1240. Range > 45 (DAT_06fb7618). For every usable jump the far system is loaded
// (FUN_06f4d5e0) and its jump back (ObjectId == gotoObject) is the arrival point, searched
// again with the range left.
void CRandomMissionLoader::CollectZonesThroughJumps(unsigned int playerID, CSystemInfo* system,
                                                    Vector const* position, float range,
                                                    std::vector<unsigned int>* outZones)
{
    if (!(range > 45.0f))
        return;

    // Retail builds an empty std::list (FUN_06f93790; 0xc-byte node, so a 4-byte element)
    // and never uses it; unsigned int stands in for the unknowable element type.
    std::list<unsigned int> unusedList;

    // TU48 FUN_06f50650 (no null test) +0x58, 0 = any jump type.
    unsigned int offerGroupID = (unsigned int)m_Mission->OfferGroup;
    int const jumpPreference = GetFactionProps(&offerGroupID)->GetJumpPreference();

    for (unsigned int jumpIndex = 0; jumpIndex < system->GetJumps().size(); ++jumpIndex)
    {
        SystemJump const jump = system->GetJumps()[jumpIndex];

        float const dx = position->x - jump.Position.x;
        float const dy = position->y - jump.Position.y;
        float const dz = position->z - jump.Position.z;
        double const distanceExact =
            std::sqrt((double)dz * dz + (double)dy * dy +
                      (double)dx * dx);
        float const distance = (float)distanceExact;
        if (!(distanceExact > 0.0))
            continue;
        if (jumpPreference != 0 && jumpPreference != jump.Type)
            continue;

        double const remainingExact = (double)range -
                                      (double)distance / RM_RANGE_SCALE - 45.0;
        float const remaining = (float)remainingExact;
        if (!(remainingExact > 0.0))
            continue;

        // TU53 FUN_06f6ce90: the gate locked for this player or for everybody.
        if (IsContentGateLocked(&playerID, &jump.GotoObject))
            continue;

        CSystemInfo* target = FindSystemInfo(&jump.GotoSystem);
        RegisterRmDestSystem(target->GetSystemID());

        bool found = false;
        Vector arrival;
        arrival = {1e10f, 1e10f, 1e10f};                          // 0x501502f9
        for (unsigned int backIndex = 0; backIndex < target->GetJumps().size(); ++backIndex)
        {
            if (target->GetJumps()[backIndex].ObjectID == jump.GotoObject)
            {
                arrival = target->GetJumps()[backIndex].Position;
                found = true;
                break;
            }
        }
        if (!found)
            continue;
        // DAT_06fb781c: equal skips, unordered goes on.
        if (arrival.x == 1e10f || arrival.y == 1e10f || arrival.z == 1e10f)
            continue;

        double const arrivalRangeExact = (double)remaining - 10.0;
        float const arrivalRange = (float)arrivalRangeExact;
        if (arrivalRangeExact > 0.0)
            CollectMissionZones(target, arrival, arrivalRange * RM_RANGE_SCALE, outZones);

        CollectZonesAlongTradeLanes(playerID, target, &arrival, arrivalRange, outZones);
        CollectZonesThroughJumps(playerID, target, &arrival, arrivalRange, outZones);
    }
}

// FUN_06ef15b0. A candidate survives when it is not already an objective and the offering
// faction's legality (TU48 record +0x94) matches the zone's mission_type. 0 when none
// survives or the picked zone's route is blocked.
unsigned int CRandomMissionLoader::PickObjectiveZone(unsigned int playerID, CSystemInfo* system,
                                                     Vector const* position, float range)
{
    RegisterRmDestSystem(system->GetSystemID());
    std::vector<unsigned int> zones;
    unsigned int picked = 0;

    float const searchRange = range - 10.0f;
    CollectZonesInRange(playerID, system, position, searchRange, &zones);
    CollectZonesAlongTradeLanes(playerID, system, position, searchRange, &zones);
    CollectZonesThroughJumps(playerID, system, position, searchRange, &zones);

    std::vector<unsigned int>::iterator it = zones.begin();
    while (it != zones.end())
    {
        unsigned int zoneSystemID = pub::Zone::GetSystem(*it);
        SystemZone* zone = FindSystemInfo(&zoneSystemID)->FindZone(*it);
        bool keep = false;
        if (std::find(g_RmObjectiveZones.begin(), g_RmObjectiveZones.end(), *it) ==
            g_RmObjectiveZones.end())
        {
            // TU48 FUN_06f50650 (no null test), looked up twice.
            unsigned int offerGroupID = (unsigned int)m_Mission->OfferGroup;
            if (GetFactionProps(&offerGroupID)->GetLegality() == FACTION_LEGALITY_LAWFUL &&
                zone->Lawful)
                keep = true;
            else if (GetFactionProps(&offerGroupID)->GetLegality() == FACTION_LEGALITY_UNLAWFUL &&
                     zone->Unlawful)
                keep = true;
        }
        if (keep)
            ++it;
        else
            it = zones.erase(it);
    }

    if (!zones.empty())
    {
        picked = PickRandomID(zones);
        if (IsRouteBlocked(system->GetSystemID(), pub::Zone::GetSystem(picked), playerID))
            picked = 0;
    }
    return picked;
}

// FUN_06ef1810. Hostile groups of the zones within 7500 (DAT_06fb761c), else of every zone
// of the system; -1 when there is none.
unsigned int CRandomMissionLoader::PickEnemyGroup(CSystemInfo* system, Vector const* position,
                                                  int offerGroup)
{
    RegisterRmDestSystem(system->GetSystemID());
    std::vector<unsigned int> groups;

    unsigned int zoneIDs[0x100];
    unsigned int count = 0;
    pub::System::InZones(system->GetSystemID(), *position, 7500.0f, zoneIDs, 0x100, count);
    for (unsigned int index = 0; index < count; ++index)
        CollectHostileGroups(zoneIDs[index], offerGroup, &groups);

    if (groups.empty())
    {
        CRmZoneEnumerator enumerator;
        unsigned int systemID = system->GetSystemID();
        pub::System::EnumerateZones(systemID, enumerator);
        for (std::vector<unsigned int>::iterator it = enumerator.Zones.begin();
             it != enumerator.Zones.end(); ++it)
        {
            CollectHostileGroups(*it, offerGroup, &groups);
        }
    }

    if (groups.empty())
        return 0xffffffff;
    return PickRandomID(groups);
}

// LAB_06ef1c70. The new mission is not null-tested. The search starts at the base's dock
// object (FUN_06eac0c0 -> FUN_06eac4d0, no null test) in the player's system with range 90,
// in multiplayer 90 + 30 per other player there, at most 300 (<= and unordered keep it). No
// zone -> 3, no enemy group -> 1, else FinalizeMission's 0 / 2. *OutMission = the mission in
// every case (no AddRef).
int CRandomMissionLoader::CreateMission(RmMissionRequest const* request,
                                        CRandomMissionData** outMission)
{
    int const noObjective = RM_CREATE_NO_OBJECTIVE;
    if (m_Mission != nullptr)
    {
        m_Mission->Release();
        m_Mission = nullptr;
    }
    CRandomMissionData::Create(&m_Mission);
    m_Mission->RandomSeed = (unsigned int)std::rand();
    std::srand(m_Mission->RandomSeed);
    m_Mission->PlayerID = request->PlayerID;
    m_Mission->OfferBase = request->OfferBase;
    m_Mission->OfferGroup = request->OfferGroup;
    m_Mission->Difficulty = request->Difficulty;
    m_Mission->Reward = (int)RmDifficultyToMoney(m_Mission->Difficulty);
    m_Mission->RepReward = 0.15f;
    m_Mission->RepHit = -0.15f;

    // Retail's local is uninitialised when the base has no dock object.
    Vector dockPosition = {};
    FindContentBaseInfo(&m_Mission->OfferBase)->FindDockObject(&dockPosition);

    CSystemInfo* system = FindContentPlayerState(m_Mission->PlayerID)->GetSystemRecord();
    RegisterRmDestSystem(system->GetSystemID());

    float range = 90.0f;                                            // 0x42b40000
    if (!pub::SinglePlayer())
    {
        // FUN_06f78ee0 = &m_SystemInfo +0xb8 (the players); a null begin counts 0.
        int const otherPlayers = (int)(
            FindContentPlayerState(m_Mission->PlayerID)->GetSystemRecord()->GetPlayers()->size()) - 1;
        double scaled = (double)otherPlayers * 30.0 + 90.0; // DAT_06fb7828/7824
        if (scaled > 300.0)                                             // DAT_06fb7820
            scaled = 300.0;
        range = (float)scaled;
    }

    unsigned int const zone = PickObjectiveZone(m_Mission->PlayerID, system, &dockPosition, range);
    if (zone == 0)
    {
        *outMission = m_Mission;
        return noObjective;
    }

    AppendUnique(&g_RmObjectiveZones, zone);
    m_Mission->DestSys = pub::Zone::GetSystem(zone);
    CSystemInfo* destSystem = FindSystemInfo(&m_Mission->DestSys);
    m_Mission->ObjectiveZone = zone;
    m_Mission->ObjectivePos = pub::Zone::GetPos(zone);
    m_Mission->EnemyGroup = PickEnemyGroup(destSystem, &m_Mission->ObjectivePos, m_Mission->OfferGroup);
    if (m_Mission->EnemyGroup == 0xffffffff)
    {
        unsigned int baseSystemID = 0;
        pub::GetSystem(baseSystemID, m_Mission->OfferBase);
        CSystemInfo* baseSystem = FindSystemInfo(&baseSystemID);
        if (baseSystem == nullptr)
        {
            m_Mission->EnemyGroup = 0xffffffff;
        }
        else
        {
            Vector origin;
            origin = {0.0f, 0.0f, 0.0f};
            m_Mission->EnemyGroup = PickEnemyGroup(baseSystem, &origin, m_Mission->OfferGroup);
        }
    }

    if (m_Mission->EnemyGroup != 0xffffffff)
    {
        int const result = FinalizeMission(0);
        *outMission = m_Mission;
        return result;
    }
    *outMission = m_Mission;
    return RM_CREATE_NO_ENEMY_GROUP;
}

// =======================================================================================
// TU47 -- random mission data base (RandomMission.h)
// =======================================================================================

// FUN_06ef0570 (TU27 COMDAT): ~FmtStr at +0x24, then the base dtors (vptrs 06fb43f8 /
// 06fb4338). The deleting dtor FUN_06f4d370 and the this-4 thunk FUN_06f4ed50 are the
// compiler's.
CRmMissionDataBase::~CRmMissionDataBase()
{
}

// FUN_06f4d390.
void CRmMissionDataBase::Save(FILE* file)
{
    fprintf(file, "offer_group = %d\n", OfferGroup);
    fprintf(file, "offer_base = %u\n", OfferBase);
    fprintf(file, "offer_ids = %d\n", OfferIDs);
    fprintf(file, "reward = %d\n", Reward);
    fprintf(file, "rep_reward = %g\n", (double)RepReward);
    fprintf(file, "rep_hit = %g\n", (double)RepHit);
    fprintf(file, "difficulty = %g\n", (double)Difficulty);
    fprintf(file, "jump_pref = %d\n", JumpPref);
}

// FUN_06f4d420.
void CRmMissionDataBase::LoadValue(INIReader* reader)
{
    if (reader->IsValue("offer_group"))
    {
        OfferGroup = reader->GetValueInt(0);
        return;
    }
    if (reader->IsValue("offer_base"))
    {
        OfferBase = (unsigned int)reader->GetValueInt(0);
        return;
    }
    if (reader->IsValue("offer_ids"))
    {
        OfferIDs = reader->GetValueInt(0);
        return;
    }
    if (reader->IsValue("reward"))
    {
        Reward = reader->GetValueInt(0);
        return;
    }
    if (reader->IsValue("rep_reward"))
    {
        RepReward = reader->GetValueFloat(0);
        return;
    }
    if (reader->IsValue("rep_hit"))
    {
        RepHit = reader->GetValueFloat(0);
        return;
    }
    if (reader->IsValue("difficulty"))
    {
        Difficulty = reader->GetValueFloat(0);
        return;
    }
    if (reader->IsValue("jump_pref"))
        JumpPref = reader->GetValueInt(0);
}

// =======================================================================================
// TU47 -- the random-mission loader (RandomMission.h)
// =======================================================================================

// FUN_06f4d220: operator new(0xc); returns 1 even when new fails.
bool __cdecl CreateRandomMissionLoader(char const* /*MissionType*/,
                                       CRandomMissionLoader** outLoader)
{
    *outLoader = new (std::nothrow) CRandomMissionLoader();
    return true;
}

// FUN_06f4d280: the mission is released through its interface at +0x04. The deleting dtor
// FUN_06f4d260 is the compiler's.
CRandomMissionLoader::~CRandomMissionLoader()
{
    if (m_Mission != nullptr)
    {
        m_Mission->Release();
        m_Mission = nullptr;
    }
}

// FUN_06ebf6f0: empty (ICF-shared slot).
void CRandomMissionLoader::ReleaseMission(CRandomMissionData* /*Mission*/)
{
}
