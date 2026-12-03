// The mission object's snapshot and save: what is written to a savegame for a mission, and
// how it is read back.
//
// This is the snapshot and save part of the mission object class (the rest is MissionObject.cpp,
// MissionObjectSpawn.cpp and MissionObjectLoad.cpp); the retail functions it holds are listed
// below.
//
// Retail: Content.dll, TU38 (06f0e000-06f24080).

//   FUN_06f130b0  SnapshotMissionObjects   (messages 4 and 0x37)
//   FUN_06f11ff0  SnapshotVibeInfos        (the tail of FUN_06f130b0)
//   FUN_06f12c10  ApplyVibeInfos           (message 0x36)
//   FUN_06f0ff90  SaveMission              (message 4)
//   FUN_06f11f70  SaveRandEncs             (message 4)
//   FUN_06f106e0  LoadMissionSave          (message 5)
//   FUN_06f11b90  LoadRandEncsSave         ([RandomEncounter] of the save)
//   FUN_06f12e10  LoadVibeInfos            ([MsnVibeInfo] of the save)
//   FUN_06f15790  FindMissionShipGroup
//   FUN_06f22f50  IsShipBeforeInFormation  (FUN_06f22b00 = std::sort with it)
//   FUN_06f68360  GetSpaceObjAttitude      (TU53, only TU38 callers)

#include "MissionObject.h"

#include "Core/ContentPlayerState.h"
#include "Core/ContentInternal.h"     // ID_VALUE_MASK
#include "Encounters/Formations.h"         // Formation (NPC ship +0x150)
#include "Guides/GuidesInternal.h"     // CFLineGuide: the save prints the guide's line (guide +0x18)
#include "MissionObjList.h"     // LoadObjList (FUN_06f25260)
#include "NPCs/ContentNpcShip.h"
#include "ObjListDirective.h"
#include "Encounters/RandomEncounters.h"
#include "Universe/SystemInfo.h"         // CSystemInfo::SystemId (+0x48)
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <string.h>

namespace
{
    // The 9 dwords of a rotation copied as one block.
    void CopyRotation(Matrix* dest, Matrix const* source)
    {
        *dest = *source;
    }

    // The inlined label walk: the NPC's +0x17c list holds LabelId.
    bool HasLabelID(CContentNpcShip const* npc, unsigned int labelID)
    {
        std::list<unsigned int>::const_iterator it = npc->m_LabelIDs.begin();
        for (; it != npc->m_LabelIDs.end(); ++it)
        {
            if (*it == labelID)
                return true;
        }
        return false;
    }

    // The inlined hit point read: the current value truncated.
    int ReadHitPoints(CContentNpcShip const* npc)
    {
        float current = 0.0f;
        float maximum = 0.0f;
        unsigned int objID = npc->m_SpaceObjID;
        pub::SpaceObj::GetHealth(objID, current, maximum);
        return (int)current;
    }

    // FUN_06f11ff0's filter: the NPC's +0x1bc is exactly -1.0f (DAT_06fb8584), or it carries
    // "Mission_Random_Encounter".
    bool IsVibeParty(CContentNpcShip const* npc)
    {
        if (npc->m_Longevity == -1.0f)
            return true;
        return HasLabelID(npc, ID_MISSION_RANDOM_ENCOUNTER);
    }

    // The ship takes the NPC's guide, then the guide's SetShip (slot 8, +0x20) with null. The
    // result is not null-tested.
    void TakeGuide(CMissionShip* ship, CContentGuide* guide)
    {
        if (ship->m_Guide.pointer != guide)
        {
            if (ship->m_Guide.pointer != nullptr)
            {
                ship->m_Guide.pointer->Release();
                ship->m_Guide = nullptr;
            }
            ship->m_Guide = guide;
            if (guide != nullptr)
                guide->AddRef();
        }
        ship->m_Guide.pointer->SetShip(nullptr);
    }

    // Target takes a copy of the NPC's directive list (CopyDirectives = FUN_06f14400).
    void TakeDirectives(MissionDirectiveList* target, CContentNpcShip const* npc)
    {
        MissionDirectiveList copied;
        copied.m_Items = npc->CopyDirectives();
        *target = copied;
    }

    // FUN_06eb70f0 / FUN_06eb7130.
    void ReadPlacement(CContentNpcShip const* npc, Transform* out)
    {
        Vector position;
        npc->GetPosition(&position);
        out->translation = position;
        Matrix orientation;
        npc->GetOrientation(&orientation);
        CopyRotation(&out->rotation, &orientation);
    }

    // The record takes the NPC's position and orientation.
    void ReadGroupPlacement(CContentNpcShip const* npc, MissionShipGroup* group)
    {
        npc->GetPosition(&group->position);
        Matrix orientation;
        npc->GetOrientation(&orientation);
        CopyRotation(&group->orientation, &orientation);
    }

    // The nine rotation floats as doubles, in memory order.
    void PrintOrientation(FILE* file, Matrix const* rotation)
    {
        std::fprintf(file, "orientation = %f,%f,%f, %f,%f,%f, %f,%f,%f\n",
                     (double)rotation->e[0][0], (double)rotation->e[0][1],
                     (double)rotation->e[0][2], (double)rotation->e[1][0],
                     (double)rotation->e[1][1], (double)rotation->e[1][2],
                     (double)rotation->e[2][0], (double)rotation->e[2][1],
                     (double)rotation->e[2][2]);
    }

    // A ship with a guide writes the guide's [MetaBehavior] line; retail passes the chars at
    // guide +0x18 (CFLineGuide::Line, only the goto / dock guides a [MetaBehavior] gives have
    // one) to fprintf as the format; the port prints it with "%s", so a '%' in the text is
    // written as is. A ship without one writes its directives under
    // [MObjective] (Save is slot 6, +0x18).
    void SaveGuideOrDirectives(FILE* file, CContentGuide* guide, MissionDirectiveList const* directives)
    {
        if (guide != nullptr)
        {
            std::fprintf(file, "\n[MetaBehavior]\n");
            std::fprintf(file, "%s", static_cast<CFLineGuide*>(guide)->m_Line.data);
            return;
        }
        if (directives->m_Items.empty())
            return;
        std::fprintf(file, "\n[MObjective]\n");
        std::list<CObjListDirective*>::const_iterator it = directives->m_Items.begin();
        for (; it != directives->m_Items.end(); ++it)
            (*it)->Save(file);
    }
}

// FUN_06f68360. Retail leaves both reputations unset before GetRep
// (which writes its out-parameter on every path); the port starts them at 0.
bool __cdecl GetSpaceObjAttitude(unsigned int fromID, unsigned int toID, float* outAttitude)
{
    int fromRep = 0;
    int toRep = 0;
    pub::SpaceObj::GetRep(fromID, fromRep);
    pub::SpaceObj::GetRep(toID, toRep);
    return pub::Reputation::GetAttitude(fromRep, toRep, *outAttitude) == 0;
}

// The template in FUN_06f130b0.
MissionRandEncRespawn::MissionRandEncRespawn()
    : formationRef(0xffffffff)
    , count(0)
    , guide(nullptr)
    , priority(0)
    , hitPoints(-1)
{
    encounterID.Clear();
    // FUN_06f143d0.
    TransformSetIdentity(placement);
}

// FUN_06f15790: per record, first its nickname, then each ship's.
MissionShipGroup* CMissionObject::FindMissionShipGroup(FixedString<0x30> const* nickname)
{
    std::list<MissionShipGroup>::iterator it = m_MissionShips.begin();
    for (; it != m_MissionShips.end(); ++it)
    {
        if (_stricmp(it->nickname.data, nickname->data) == 0)
            return &*it;
        std::vector<CMissionShip>::iterator shipIt = it->ships.begin();
        for (; shipIt != it->ships.end(); ++shipIt)
        {
            if (_stricmp(shipIt->m_Nickname.data, nickname->data) == 0)
                return &*it;
        }
    }
    return nullptr;
}

// FUN_06f22f50.
bool CMissionObject::IsShipBeforeInFormation(CMissionShip const* a, CMissionShip const* b)
{
    CContentNpcShip* npcA = FindNpcByName(&a->m_Nickname);
    CContentNpcShip* npcB = FindNpcByName(&b->m_Nickname);
    if (npcA == nullptr || npcB == nullptr)
        return false;
    return (int)npcA->m_FormationSlot < (int)npcB->m_FormationSlot;
}

// FUN_06f130b0.
void CMissionObject::SnapshotMissionObjects()
{
    m_RespawnShips.clear();
    m_RandEncRespawns.clear();
    m_RespawnSolars.clear();

    // Formation ref -> NPC, and the refs in first-seen order.
    std::multimap<unsigned int, CContentNpcShip*> formationNpcs;
    std::list<unsigned int> formationRefs;
    CSystemInfo* playerSystem = nullptr;
    if (FindContentPlayerState(m_PlayerID) != nullptr)
        playerSystem = m_PlayerState->GetSystemRecord();

    std::map<unsigned int, CContentNpcShip*>::iterator npcIt = m_NpcObjects.begin();
    for (; npcIt != m_NpcObjects.end(); ++npcIt)
    {
        CContentNpcShip* npc = npcIt->second;
        if (!HasLabelID(npc, ID_MISSION_RANDOM_ENCOUNTER))
        {
            // Only NPCs whose +0x1bc is exactly -1.0f.
            if (!(npc->m_Longevity == -1.0f))
                continue;
            unsigned int const formationRef = npc->m_FormationID;
            if (formationRef != 0xffffffff)
            {
                // Remembered for the formation pass.
                formationNpcs.insert(std::make_pair(formationRef, npc));
                if (std::find(formationRefs.begin(), formationRefs.end(), formationRef) ==
                    formationRefs.end())
                    formationRefs.push_back(formationRef);
                continue;
            }

            // A single mission ship: a copy of its [MsnShip] record.
            MissionShipGroup* group = FindMissionShipGroup(&npc->m_Nickname);
            if (group == nullptr)
                continue;
            m_RespawnShips.push_back(*group);
            MissionShipGroup& copy = m_RespawnShips.back();
            CSystemInfo* npcSystem = npc->GetSystem();
            if (npc->m_Formation != nullptr)
                copy.formation = npc->m_Formation->m_Nickname;
            // Retail does not test the ship for null.
            CMissionShip* ship = FindMissionShip(&npc->m_Nickname);
            ship->m_Priority = npc->GetPriority();
            ship->m_HitPoints = ReadHitPoints(npc);
            if (npcSystem != nullptr)
            {
                if (playerSystem != nullptr && npcSystem->m_SystemID == playerSystem->m_SystemID)
                    ReadGroupPlacement(npc, &copy);
            }
            else if (ship->m_Jumper != 0)
            {
                // A jumper out of every system arrives through the gate.
                copy.arrivalObjID = m_JumpGateID;
            }
            // The copy keeps only this ship.
            copy.ships.clear();
            CMissionShip* again = FindMissionShip(&npc->m_Nickname);
            if (again != nullptr)
            {
                again->m_HitPoints = ReadHitPoints(npc);
                copy.ships.push_back(*again);
            }
            if (copy.ships.empty())
                continue;
            CMissionShip& first = copy.ships.front();
            if (npc->m_Guide != nullptr)
            {
                TakeGuide(&first, npc->m_Guide);
            }
            else
            {
                first.m_InitObjectives.m_ID = ID_LOCAL_OBJECTIVE;
                TakeDirectives(&first.m_Directives, npc);
            }
            continue;
        }

        // A random-encounter ship: the first [MsnRandEnc] whose id it carries.
        std::list<MissionRandEnc>::iterator encIt = m_RandEncs.begin();
        for (; encIt != m_RandEncs.end(); ++encIt)
        {
            if (HasLabelID(npc, encIt->nicknameID.m_ID))
                break;
        }
        if (encIt == m_RandEncs.end())
            continue;

        // Every record of the ship's formation group counts it.
        bool found = false;
        std::list<MissionRandEncRespawn>::iterator recordIt = m_RandEncRespawns.begin();
        for (; recordIt != m_RandEncRespawns.end(); ++recordIt)
        {
            if (recordIt->formationRef != npc->m_FormationID)
                continue;
            ++recordIt->count;
            found = true;
            // A copy of the ship's class ids, alive to the end of the iteration; the choice is a
            // temporary pushed and destroyed at once.
            std::vector<unsigned int> classes(npc->m_ClassIDs);
            {
                RandEncShipChoice const choice{classes, 1.0f};
                recordIt->choices.push_back(choice);
            }
            recordIt->names.push_back(npc->m_Nickname);
            if (npc->m_FormationSlot != 0 && npc->m_FormationID != NO_FORMATION_ID)
                continue;
            // The leader gives the place, priority, hit points and guide (raw, no AddRef) or
            // directives.
            ReadPlacement(npc, &recordIt->placement);
            recordIt->priority = npc->GetPriority();
            recordIt->hitPoints = ReadHitPoints(npc);
            if (npc->m_Guide != nullptr)
            {
                recordIt->guide = npc->m_Guide;
                npc->m_Guide->SetShip(nullptr);
            }
            else
            {
                TakeDirectives(&recordIt->directives, npc);
            }
        }
        if (found)
            continue;

        // A new record for the group.
        MissionRandEncRespawn record;
        record.encounterID = encIt->nicknameID;
        record.formationRef = npc->m_FormationID;
        record.priority = npc->GetPriority();
        record.count = 1;
        // The class-id copy outlives the record's push, as in retail.
        std::vector<unsigned int> classes(npc->m_ClassIDs);
        {
            RandEncShipChoice const choice{classes, 1.0f};
            record.choices.push_back(choice);
        }
        record.names.push_back(npc->m_Nickname);
        if (npc->m_FormationSlot == 0 || npc->m_FormationID == NO_FORMATION_ID)
        {
            ReadPlacement(npc, &record.placement);
            record.hitPoints = ReadHitPoints(npc);
            if (npc->m_Guide != nullptr)
            {
                record.guide = npc->m_Guide;
                npc->m_Guide->SetShip(nullptr);
            }
            else
            {
                TakeDirectives(&record.directives, npc);
            }
        }
        m_RandEncRespawns.push_back(record);
    }

    // One +0x128 record per formation group, in first-seen order.
    std::list<unsigned int>::iterator refIt = formationRefs.begin();
    for (; refIt != formationRefs.end(); ++refIt)
    {
        m_RespawnShips.push_back(MissionShipGroup());
        MissionShipGroup& dest = m_RespawnShips.back();
        std::vector<CMissionShip> ships;
        MissionShipGroup* group = nullptr;
        bool abandon = false;
        std::pair<std::multimap<unsigned int, CContentNpcShip*>::iterator,
                  std::multimap<unsigned int, CContentNpcShip*>::iterator> range =
            formationNpcs.equal_range(*refIt);
        std::multimap<unsigned int, CContentNpcShip*>::iterator it = range.first;
        for (; it != range.second; ++it)
        {
            CContentNpcShip* npc = it->second;
            // A random-encounter ship ends the walk.
            if (HasLabelID(npc, ID_MISSION_RANDOM_ENCOUNTER))
                break;
            CMissionShip* ship = FindMissionShip(&npc->m_Nickname);
            if (ship == nullptr)
                continue;
            ship->m_Priority = npc->GetPriority();
            ship->m_HitPoints = ReadHitPoints(npc);
            if (npc->m_FormationSlot != 0 && npc->m_FormationID != NO_FORMATION_ID)
            {
                ships.push_back(*ship);
                continue;
            }
            // The leader's [MsnShip] record is copied over the new one; none: the record stays
            // empty.
            group = FindMissionShipGroup(&npc->m_Nickname);
            if (group == nullptr)
            {
                abandon = true;
                break;
            }
            dest = *group;
            if (npc->m_Formation != nullptr)
                dest.formation = npc->m_Formation->m_Nickname;
            CSystemInfo* npcSystem = npc->GetSystem();
            if (npcSystem != nullptr)
            {
                if (playerSystem != nullptr && npcSystem->m_SystemID == playerSystem->m_SystemID)
                    ReadGroupPlacement(npc, &dest);
            }
            else if (ship->m_Jumper != 0)
            {
                dest.arrivalObjID = m_JumpGateID;
            }
            // The vector's first ship (not necessarily the leader) takes the guide or the
            // directives.
            ships.push_back(*ship);
            CMissionShip& first = ships.front();
            if (npc->m_Guide != nullptr)
            {
                TakeGuide(&first, npc->m_Guide);
            }
            else
            {
                first.m_InitObjectives.m_ID = ID_LOCAL_OBJECTIVE;
                TakeDirectives(&first.m_Directives, npc);
            }
        }
        if (!abandon && group != nullptr)
            dest.ships = ships;
        // FUN_06f22b00 = std::sort by formation slot. The slots of one group's live ships are
        // distinct, so the order does not depend on VC6's introsort.
        std::sort(dest.ships.begin(), dest.ships.end(),
                  [this](CMissionShip const& a, CMissionShip const& b)
                  {
                      return IsShipBeforeInFormation(&a, &b);
                  });
    }

    // The spawned [MsnSolar]s of the player's system, by name.
    std::list<MissionSolar>::iterator solarIt = m_MissionSolars.begin();
    for (; solarIt != m_MissionSolars.end(); ++solarIt)
    {
        if (playerSystem == nullptr)
            continue;
        if (playerSystem->m_SystemID != solarIt->m_SystemID)
            continue;
        if (solarIt->m_Spawned != 1)
            continue;
        m_RespawnSolars.push_back(solarIt->m_Nickname);
    }

    SnapshotVibeInfos();
}

// FUN_06f11ff0. The label rows leave RepA / RepB unset in retail (only read for an empty
// name); the port zeroes them.
void CMissionObject::SnapshotVibeInfos()
{
    m_VibeInfos.clear();
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return;
    CSystemInfo* playerSystem = m_PlayerState->GetSystemRecord();
    if (playerSystem == nullptr)
        return;

    std::map<unsigned int, CContentNpcShip*>::iterator npcIt = m_NpcObjects.begin();
    for (; npcIt != m_NpcObjects.end(); ++npcIt)
    {
        CContentNpcShip* npc = npcIt->second;
        if (!IsVibeParty(npc))
            continue;

        // Towards the player.
        if (FindContentPlayerState(m_PlayerID) != nullptr)
        {
            int npcRep = 0;
            int playerRep = 0;
            float attitude = 0.0f;
            pub::SpaceObj::GetRep(npcIt->first, npcRep);
            pub::Player::GetRep(m_PlayerID, playerRep);
            pub::Reputation::GetAttitude(npcRep, playerRep, attitude);
            MissionVibeInfo row = {};
            row.objectA = npc->m_Nickname;
            row.objectB = PLAYER_LABEL;
            row.attitude = attitude;
            m_VibeInfos.push_back(row);
        }

        // Towards every NPC of the same filter (itself included).
        std::map<unsigned int, CContentNpcShip*>::iterator otherIt = m_NpcObjects.begin();
        for (; otherIt != m_NpcObjects.end(); ++otherIt)
        {
            CContentNpcShip* other = otherIt->second;
            if (!IsVibeParty(other))
                continue;
            float attitude = 0.0f;
            if (!GetSpaceObjAttitude(npcIt->first, otherIt->first, &attitude))
                continue;
            MissionVibeInfo row = {};
            row.objectA = npc->m_Nickname;
            row.objectB = other->m_Nickname;
            row.attitude = attitude;
            m_VibeInfos.push_back(row);
        }

        // Towards every spawned solar of the player's system.
        std::list<MissionSolar>::iterator solarIt = m_MissionSolars.begin();
        for (; solarIt != m_MissionSolars.end(); ++solarIt)
        {
            if (playerSystem->m_SystemID != solarIt->m_SystemID)
                continue;
            if (solarIt->m_Spawned != 1)
                continue;
            float attitude = 0.0f;
            if (!GetSpaceObjAttitude(npcIt->first, solarIt->m_SpaceObjID, &attitude))
                continue;
            MissionVibeInfo row = {};
            row.objectA = npc->m_Nickname;
            row.objectB = solarIt->m_Nickname;
            row.attitude = attitude;
            m_VibeInfos.push_back(row);
        }

        // Both ways with every +0x174 reputation.
        int npcRep = -1;
        pub::SpaceObj::GetRep(npcIt->first, npcRep);
        std::vector<int>::iterator repIt = m_SolarReps.begin();
        for (; repIt != m_SolarReps.end(); ++repIt)
        {
            // {"", npc, rep, -1}: the reputation towards the NPC.
            MissionVibeInfo towards = {};
            towards.repA = *repIt;
            towards.repB = -1;
            towards.objectB = npc->m_Nickname.data;
            pub::Reputation::GetAttitude(*repIt, npcRep, towards.attitude);
            m_VibeInfos.push_back(towards);

            // {npc, "", -1, rep}: the NPC towards the reputation.
            MissionVibeInfo from = {};
            from.repA = -1;
            from.repB = *repIt;
            from.objectA = npc->m_Nickname.data;
            pub::Reputation::GetAttitude(npcRep, *repIt, from.attitude);
            m_VibeInfos.push_back(from);
        }
    }

    // Every spawned solar of the player's system.
    std::list<MissionSolar>::iterator solarIt = m_MissionSolars.begin();
    for (; solarIt != m_MissionSolars.end(); ++solarIt)
    {
        if (playerSystem->m_SystemID != solarIt->m_SystemID)
            continue;
        if (solarIt->m_Spawned != 1)
            continue;

        // Towards the player.
        if (FindContentPlayerState(m_PlayerID) != nullptr)
        {
            int solarRep = 0;
            int playerRep = 0;
            float attitude = 0.0f;
            pub::SpaceObj::GetRep(solarIt->m_SpaceObjID, solarRep);
            pub::Player::GetRep(m_PlayerID, playerRep);
            pub::Reputation::GetAttitude(solarRep, playerRep, attitude);
            MissionVibeInfo row = {};
            row.objectA = solarIt->m_Nickname;
            row.objectB = PLAYER_LABEL;
            row.attitude = attitude;
            m_VibeInfos.push_back(row);
        }

        // Towards every NPC of the filter.
        std::map<unsigned int, CContentNpcShip*>::iterator npcIt2 = m_NpcObjects.begin();
        for (; npcIt2 != m_NpcObjects.end(); ++npcIt2)
        {
            CContentNpcShip* npc = npcIt2->second;
            if (!IsVibeParty(npc))
                continue;
            float attitude = 0.0f;
            if (!GetSpaceObjAttitude(solarIt->m_SpaceObjID, npcIt2->first, &attitude))
                continue;
            MissionVibeInfo row = {};
            row.objectA = solarIt->m_Nickname;
            row.objectB = npc->m_Nickname;
            row.attitude = attitude;
            m_VibeInfos.push_back(row);
        }

        // Towards every spawned solar of the player's system (itself included).
        std::list<MissionSolar>::iterator otherIt = m_MissionSolars.begin();
        for (; otherIt != m_MissionSolars.end(); ++otherIt)
        {
            if (playerSystem->m_SystemID != otherIt->m_SystemID)
                continue;
            if (otherIt->m_Spawned != 1)
                continue;
            float attitude = 0.0f;
            if (!GetSpaceObjAttitude(solarIt->m_SpaceObjID, otherIt->m_SpaceObjID, &attitude))
                continue;
            MissionVibeInfo row = {};
            row.objectA = solarIt->m_Nickname;
            row.objectB = otherIt->m_Nickname;
            row.attitude = attitude;
            m_VibeInfos.push_back(row);
        }

        // Both ways with every +0x174 reputation.
        int solarRep = -1;
        pub::SpaceObj::GetRep(solarIt->m_SpaceObjID, solarRep);
        std::vector<int>::iterator repIt = m_SolarReps.begin();
        for (; repIt != m_SolarReps.end(); ++repIt)
        {
            // {"", solar, rep, -1}.
            MissionVibeInfo towards = {};
            towards.repA = *repIt;
            towards.repB = -1;
            towards.objectB = solarIt->m_Nickname.data;
            pub::Reputation::GetAttitude(*repIt, solarRep, towards.attitude);
            m_VibeInfos.push_back(towards);

            // {solar, "", -1, rep}.
            MissionVibeInfo from = {};
            from.repA = -1;
            from.repB = *repIt;
            from.objectA = solarIt->m_Nickname.data;
            pub::Reputation::GetAttitude(solarRep, *repIt, from.attitude);
            m_VibeInfos.push_back(from);
        }
    }

    // Every +0x174 reputation towards the player.
    int playerRep = -1;
    pub::Player::GetRep(m_PlayerID, playerRep);
    std::vector<int>::iterator repIt = m_SolarReps.begin();
    for (; repIt != m_SolarReps.end(); ++repIt)
    {
        MissionVibeInfo row = {};
        row.repA = *repIt;
        row.repB = -1;
        row.objectB = PLAYER_LABEL.data;
        pub::Reputation::GetAttitude(*repIt, playerRep, row.attitude);
        m_VibeInfos.push_back(row);
    }
}

// FUN_06f12c10. A named party's reputation is GetRep of its label's object (GetLabelObjectID
// inlined twice), an unnamed one is the row's own.
void CMissionObject::ApplyVibeInfos()
{
    std::vector<MissionVibeInfo>::iterator it = m_VibeInfos.begin();
    for (; it != m_VibeInfos.end(); ++it)
    {
        int repA = -1;
        int repB = -1;
        if (it->objectA.length != 0)
            pub::SpaceObj::GetRep(GetLabelObjectID(&it->objectA), repA);
        else
            repA = it->repA;
        if (it->objectB.length != 0)
            pub::SpaceObj::GetRep(GetLabelObjectID(&it->objectB), repB);
        else
            repB = it->repB;
        pub::Reputation::SetAttitude(repA, repB, it->attitude);
    }
}

// FUN_06f0ff90.
void CMissionObject::SaveMission(FILE* file)
{
    std::list<MissionShipGroup>::iterator groupIt = m_RespawnShips.begin();
    for (; groupIt != m_RespawnShips.end(); ++groupIt)
    {
        // The ship names, written after the record.
        std::list<FixedString<0x30>> names;
        std::vector<CMissionShip>::iterator shipIt = groupIt->ships.begin();
        for (; shipIt != groupIt->ships.end(); ++shipIt)
        {
            FixedString<0x30> name;
            name.length = 0;
            name.data[0] = '\0';
            name = shipIt->m_Nickname.data;
            names.push_back(name);

            SaveGuideOrDirectives(file, shipIt->m_Guide.pointer, &shipIt->m_Directives);
            std::fprintf(file, "\n[MsnShipSave]\n");
            std::fprintf(file, "nickname = %s\n", shipIt->m_Nickname.data);
            std::fprintf(file, "npc = %u\n", shipIt->m_NpcID.m_ID);
            std::fprintf(file, "random_name = %d\n", shipIt->m_RandomName != 0 ? 1 : 0);
            std::fprintf(file, "ol_priority = %d\n", shipIt->m_Priority);
            std::fprintf(file, "jumper = %d\n", (int)shipIt->m_Jumper);
            std::fprintf(file, "original_jump_flag = %d\n", (int)shipIt->m_OriginalJumpFlag);
            std::fprintf(file, "hit_pts = %d\n", shipIt->m_HitPoints);
            std::fprintf(file, "radius = %f\n", (double)shipIt->m_Radius);
            std::list<unsigned int>::iterator labelIt = shipIt->m_LabelIDs.begin();
            for (; labelIt != shipIt->m_LabelIDs.end(); ++labelIt)
                std::fprintf(file, "label = %u\n", *labelIt);
        }

        std::fprintf(file, "\n[MsnWingSave]\n");
        std::fprintf(file, "nickname = %s\n", groupIt->nickname.data);
        if ((groupIt->arrivalObjID & ID_VALUE_MASK) == 0)
        {
            std::fprintf(file, "position = %f, %f, %f\n", (double)groupIt->position.x,
                         (double)groupIt->position.y,
                         (double)groupIt->position.z);
            PrintOrientation(file, &groupIt->orientation);
        }
        else
        {
            std::fprintf(file, "arrival_obj = %u\n", groupIt->arrivalObjID);
        }
        std::fprintf(file, "formation = %u\n", groupIt->formation.m_ID);
        std::list<FixedString<0x30>>::iterator nameIt = names.begin();
        for (; nameIt != names.end(); ++nameIt)
            std::fprintf(file, "ship = %s\n", nameIt->data);
    }

    std::list<MissionRandEncRespawn>::iterator recordIt = m_RandEncRespawns.begin();
    for (; recordIt != m_RandEncRespawns.end(); ++recordIt)
    {
        SaveGuideOrDirectives(file, recordIt->guide, &recordIt->directives);
        std::fprintf(file, "\n[MsnRandEncSave]\n");
        std::fprintf(file, "rand_enc_owner = %u\n", recordIt->encounterID.m_ID);
        std::fprintf(file, "position = %f, %f, %f\n",
                     (double)recordIt->placement.translation.x,
                     (double)recordIt->placement.translation.y,
                     (double)recordIt->placement.translation.z);
        PrintOrientation(file, &recordIt->placement.rotation);
        std::fprintf(file, "num_ships = %d\n", recordIt->count);
        std::fprintf(file, "ol_priority = %d\n", recordIt->priority);
        std::fprintf(file, "hit_pts = %d\n", recordIt->hitPoints);
        std::list<RandEncShipChoice>::iterator choiceIt = recordIt->choices.begin();
        for (; choiceIt != recordIt->choices.end(); ++choiceIt)
        {
            std::fprintf(file, "ship_type = ");
            std::vector<unsigned int>::iterator classIt = choiceIt->shipClasses.begin();
            for (; classIt != choiceIt->shipClasses.end(); ++classIt)
                std::fprintf(file, "%u, ", *classIt);
            std::fprintf(file, "END\n");
        }
        std::fprintf(file, "names = ");
        std::list<FixedString<0x30>>::iterator nameIt = recordIt->names.begin();
        for (; nameIt != recordIt->names.end(); ++nameIt)
            std::fprintf(file, "%s, ", nameIt->data);
        std::fprintf(file, "END\n");
    }

    if (!m_RespawnSolars.empty())
        std::fprintf(file, "\n[MsnSolarSave]\n");
    std::list<FixedString<0x30>>::iterator solarIt = m_RespawnSolars.begin();
    for (; solarIt != m_RespawnSolars.end(); ++solarIt)
        std::fprintf(file, "solar_name = %s\n", solarIt->data);

    if (!m_MarkObjNames.empty())
        std::fprintf(file, "\n[MarkObj]\n");
    std::list<FixedString<0x30>>::iterator markIt = m_MarkObjNames.begin();
    for (; markIt != m_MarkObjNames.end(); ++markIt)
        std::fprintf(file, "name = %s\n", markIt->data);

    if (!m_Invulnerables.empty())
        std::fprintf(file, "\n[Invulnerables]\n");
    std::list<MissionInvulnerable>::iterator invIt = m_Invulnerables.begin();
    for (; invIt != m_Invulnerables.end(); ++invIt)
        std::fprintf(file, "invulnerable = %s, %f, %d\n", invIt->nickname.data,
                     (double)invIt->maxHPLoss, invIt->playerCanDamage != 0 ? 1 : 0);

    if (!m_DecloakedNames.empty())
        std::fprintf(file, "\n[Decloaked]\n");
    std::list<FixedString<0x30>>::iterator decloakIt = m_DecloakedNames.begin();
    for (; decloakIt != m_DecloakedNames.end(); ++decloakIt)
        std::fprintf(file, "decloaked= %s\n", decloakIt->data);

    // An empty name is written "empty".
    if (!m_VibeInfos.empty())
    {
        std::fprintf(file, "\n[MsnVibeInfo]\n");
        std::vector<MissionVibeInfo>::iterator vibeIt = m_VibeInfos.begin();
        for (; vibeIt != m_VibeInfos.end(); ++vibeIt)
        {
            char const* nameB = vibeIt->objectB.length != 0 ? vibeIt->objectB.data : "empty";
            char const* nameA = vibeIt->objectA.length != 0 ? vibeIt->objectA.data : "empty";
            std::fprintf(file, "vibe = %s, %s, %u, %u, %f\n", nameA, nameB,
                         (unsigned int)vibeIt->repA,
                         (unsigned int)vibeIt->repB,
                         (double)vibeIt->attitude);
        }
    }

    // The first player's objectives; retail does not test the record for null.
    SaveNNObjectives(file, &GetFirstPlayer()->m_Objectives);
}

// FUN_06f11f70. Params is not null-tested.
void CMissionObject::SaveRandEncs(FILE* file)
{
    std::list<MissionRandEnc>::iterator it = m_RandEncs.begin();
    for (; it != m_RandEncs.end(); ++it)
    {
        std::fprintf(file, "[RandomEncounter]\n");
        std::fprintf(file, "nickname = %s\n", it->nickname.data);
        std::fprintf(file, "enabled = %d, %d\n", it->enabled != 0 ? 1 : 0, it->npcCount);
        it->params->Dump(file);
        std::fprintf(file, "\n");
    }
}

namespace
{
    // The nine "orientation" floats (values 0..8) in memory order.
    void ReadOrientation(INIReader* reader, Matrix* out)
    {
        Matrix read;
        read.e[0][0] = reader->GetValueFloat(0);
        read.e[0][1] = reader->GetValueFloat(1);
        read.e[0][2] = reader->GetValueFloat(2);
        read.e[1][0] = reader->GetValueFloat(3);
        read.e[1][1] = reader->GetValueFloat(4);
        read.e[1][2] = reader->GetValueFloat(5);
        read.e[2][0] = reader->GetValueFloat(6);
        read.e[2][1] = reader->GetValueFloat(7);
        read.e[2][2] = reader->GetValueFloat(8);
        *out = read;
    }

    // The terminator of the save's "END"-terminated lists (case-sensitive).
    bool IsEndMarker(char const* value)
    {
        FixedString<0x40> text;
        text = value;
        return text == "END";
    }

    // FUN_06f12e10's inlined unique insert into +0x174.
    void AddUniqueRep(std::vector<int>* reps, int rep)
    {
        if (std::find(reps->begin(), reps->end(), rep) == reps->end())
            reps->push_back(rep);
    }
}

// FUN_06f106e0 (message 5). Retail never empties the [MetaBehavior] list inside the loop
// (every later ship got the first entry's guide); the port empties it after each [MsnShipSave].
void CMissionObject::LoadMissionSave(INIReader* reader)
{
    reader->Reset();
    std::vector<CMissionShip> pendingShips;
    MissionDirectiveList objectiveList;
    MissionMetaBehaviorList metaList;
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("RandomEncounter"))
        {
            LoadRandEncsSave(reader);
        }
        else if (reader->IsHeader("MObjective"))
        {
            // Appends to the list; the nickname is dropped.
            IDString nickname;
            nickname.Clear();
            LoadObjList(reader, &objectiveList.m_Items, &nickname.m_ID);
        }
        else if (reader->IsHeader("MetaBehavior"))
        {
            // Appends to the list; the nickname is dropped.
            IDString nickname;
            nickname.Clear();
            LoadMetaBehavior(reader, &metaList.items, &nickname.m_ID);
        }
        else if (reader->IsHeader("MsnShipSave"))
        {
            CMissionShip ship;
            while (reader->ReadValue())
            {
                if (reader->IsValue("nickname"))
                    ship.m_Nickname = reader->GetValueString(0);
                else if (reader->IsValue("npc"))
                    ship.m_NpcID.m_ID = (unsigned int)reader->GetValueInt(0);
                else if (reader->IsValue("random_name"))
                    ship.m_RandomName = reader->GetValueBool(0) ? 1 : 0;
                else if (reader->IsValue("jumper"))
                    ship.m_Jumper = reader->GetValueBool(0) ? 1 : 0;
                else if (reader->IsValue("original_jump_flag"))
                    ship.m_OriginalJumpFlag = reader->GetValueBool(0) ? 1 : 0;
                else if (reader->IsValue("label"))
                    ship.m_LabelIDs.push_back((unsigned int)reader->GetValueInt(0));
                else if (reader->IsValue("ol_priority"))
                    ship.m_Priority = reader->GetValueInt(0);
                else if (reader->IsValue("hit_pts"))
                    ship.m_HitPoints = reader->GetValueInt(0);
                else if (reader->IsValue("radius"))
                    ship.m_Radius = reader->GetValueFloat(0);
            }
            // The pending [MObjective] directives.
            ship.m_InitObjectives.m_ID = ID_LOCAL_OBJECTIVE;
            ship.m_Directives = objectiveList;
            // With a [MetaBehavior] loaded, the guide of its first object instead.
            if (!metaList.items.empty())
            {
                ship.m_Directives.Clear();
                ship.m_InitMetaBehavior.m_ID = ID_LOCAL_OBJECTIVE;
                CreateGuide(metaList.items.front(), &ship.m_Guide.pointer);
            }
            // The slot waits for its [MsnWingSave]; the directives are dropped. Retail clears
            // only the objective list here, so every later ship got a guide from the first
            // [MetaBehavior] of the file; the port also empties the meta list, which the save
            // writer fills with the one section written before each ship.
            pendingShips.push_back(ship);
            objectiveList.Clear();
            for (std::list<CMetaBehavior*>::iterator it = metaList.items.begin();
                 it != metaList.items.end(); ++it)
                (*it)->Release();
            metaList.items.clear();
        }
        else if (reader->IsHeader("MsnRandEncSave"))
        {
            // A +0x8c record.
            MissionRandEncRespawn record;
            while (reader->ReadValue())
            {
                if (reader->IsValue("rand_enc_owner"))
                {
                    record.encounterID.m_ID = (unsigned int)reader->GetValueInt(0);
                }
                else if (reader->IsValue("position"))
                {
                    record.placement.translation.x = reader->GetValueFloat(0);
                    record.placement.translation.y = reader->GetValueFloat(1);
                    record.placement.translation.z = reader->GetValueFloat(2);
                }
                else if (reader->IsValue("ol_priority"))
                {
                    record.priority = reader->GetValueInt(0);
                }
                else if (reader->IsValue("orientation"))
                {
                    ReadOrientation(reader, &record.placement.rotation);
                }
                else if (reader->IsValue("hit_pts"))
                {
                    record.hitPoints = reader->GetValueInt(0);
                }
                else if (reader->IsValue("num_ships"))
                {
                    record.count = reader->GetValueInt(0);
                }
                else if (reader->IsValue("ship_type"))
                {
                    // Up to 0x20 class ids until "END", each once.
                    std::vector<unsigned int> classes;
                    for (unsigned int index = 0; index < 0x20; ++index)
                    {
                        if (IsEndMarker(reader->GetValueString(index)))
                            break;
                        unsigned int classID = (unsigned int)reader->GetValueInt(index);
                        if (std::find(classes.begin(), classes.end(), classID) == classes.end())
                            classes.push_back(classID);
                    }
                    RandEncShipChoice const choice{classes, 1.0f};
                    record.choices.push_back(choice);
                }
                else if (reader->IsValue("names"))
                {
                    // Up to 0x20 names until "END".
                    for (unsigned int index = 0; index < 0x20; ++index)
                    {
                        if (IsEndMarker(reader->GetValueString(index)))
                            break;
                        FixedString<0x30> name;
                        name = reader->GetValueString(index);
                        record.names.push_back(name);
                    }
                }
            }
            record.directives = objectiveList;
            m_RandEncRespawns.push_back(record);
            objectiveList.Clear();
        }
        else if (reader->IsHeader("MsnWingSave"))
        {
            // A +0x128 record that takes the pending ships.
            MissionShipGroup group;
            while (reader->ReadValue())
            {
                if (reader->IsValue("nickname"))
                {
                    group.nickname = reader->GetValueString(0);
                }
                else if (reader->IsValue("position"))
                {
                    group.position.x = reader->GetValueFloat(0);
                    group.position.y = reader->GetValueFloat(1);
                    group.position.z = reader->GetValueFloat(2);
                }
                else if (reader->IsValue("orientation"))
                {
                    ReadOrientation(reader, &group.orientation);
                }
                else if (reader->IsValue("arrival_obj"))
                {
                    group.arrivalObjID = (unsigned int)reader->GetValueInt(0);
                }
                else if (reader->IsValue("formation"))
                {
                    group.formation.m_ID = (unsigned int)reader->GetValueInt(0);
                }
            }
            group.ships = pendingShips;
            pendingShips.clear();
            m_RespawnShips.push_back(group);
        }
        else if (reader->IsHeader("MsnSolarSave"))
        {
            while (reader->ReadValue())
            {
                if (!reader->IsValue("solar_name"))
                    continue;
                FixedString<0x30> name;
                name = reader->GetValueString(0);
                m_RespawnSolars.push_back(name);
            }
        }
        else if (reader->IsHeader("MarkObj"))
        {
            while (reader->ReadValue())
            {
                if (!reader->IsValue("name"))
                    continue;
                FixedString<0x30> name;
                name = reader->GetValueString(0);
                m_MarkObjNames.push_back(name);
            }
        }
        else if (reader->IsHeader("Invulnerables"))
        {
            // Values read in the order 2, 1, 0 (get_indexed_value for the name).
            while (reader->ReadValue())
            {
                if (!reader->IsValue("invulnerable"))
                    continue;
                bool const playerCanDamage = reader->GetValueBool(2);
                float const maxHPLoss = reader->GetValueFloat(1);
                MissionInvulnerable row;
                row.nickname = reader->GetIndexedValue(0);
                row.maxHPLoss = maxHPLoss;
                row.playerCanDamage = playerCanDamage ? 1 : 0;
                m_Invulnerables.push_back(row);
            }
        }
        else if (reader->IsHeader("Decloaked"))
        {
            while (reader->ReadValue())
            {
                if (!reader->IsValue("decloaked"))
                    continue;
                FixedString<0x30> name;
                name = reader->GetValueString(0);
                m_DecloakedNames.push_back(name);
            }
        }
        else if (reader->IsHeader("MsnVibeInfo"))
        {
            LoadVibeInfos(reader);
        }
    }
}

// FUN_06f11b90: the values of one [RandomEncounter] section of the save. The nickname buffer is
// garbage in retail until "nickname" strncpy's it (0x20, possibly unterminated); the port
// zeroes it. "enabled" updates every +0x98 record of that name (not for
// "RandomMission"); "encounter_type" creates a new record only for the name "RandomMission".
void CMissionObject::LoadRandEncsSave(INIReader* reader)
{
    char nickname[0x20] = {};
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            std::strncpy(nickname, reader->GetValueString(0), 0x20);
        }
        else if (reader->IsValue("enabled"))
        {
            if (_stricmp(nickname, "RandomMission") == 0)
                continue;
            std::list<MissionRandEnc>::iterator it = m_RandEncs.begin();
            for (; it != m_RandEncs.end(); ++it)
            {
                if (_stricmp(it->nickname.data, nickname) != 0)
                    continue;
                it->enabled = reader->GetValueBool(0) ? 1 : 0;
                if (it->enabled != 0)
                    it->npcCount = 0;
                else if (!reader->IsValueEmpty(1))
                    it->npcCount = (unsigned int)reader->GetValueInt(1);
            }
        }
        else if (reader->IsValue("encounter_type"))
        {
            if (_stricmp(nickname, "RandomMission") != 0)
                continue;
            char const* type = reader->GetValueString(0);
            MissionRandEnc record;
            record.nickname = nickname;
            record.enabled = 0;
            // Case-sensitive here, unlike LoadMission's stricmp.
            char const* paramsName = nullptr;
            char const* populatorName = nullptr;
            if (std::strcmp(type, "TL_Attack") == 0)
            {
                paramsName = "TLParams";
                populatorName = "TLPzr";
            }
            else if (std::strcmp(type, "SP_Attack") == 0)
            {
                paramsName = "SPParams";
                populatorName = "SPPzr";
            }
            if (paramsName != nullptr)
            {
                if (record.params != nullptr)
                {
                    record.params->Release();
                    record.params = nullptr;
                }
                CreateRandEncParams(paramsName, &record.params.pointer);   // FUN_06efb830
                if (record.populator != nullptr)
                {
                    record.populator->Release();
                    record.populator = nullptr;
                }
                CreateRandEncPopulator(populatorName, &record.populator.pointer);  // FUN_06efb980
                record.populator->Parse(reader, record.params);
            }
            // No null test, as in retail.
            record.params->m_ControllerID = m_ControllerID;
            record.params->m_Player = m_PlayerState;
            m_RandEncs.push_back(record);
        }
    }
}

// FUN_06f12e10: one row per "vibe" value; a name "empty" (stricmp)
// leaves the party unnamed and adds its reputation (value 2 / 3) to +0x174 once.
void CMissionObject::LoadVibeInfos(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (!reader->IsValue("vibe"))
            continue;
        MissionVibeInfo row = {};
        row.repA = -1;
        row.repB = -1;
        row.attitude = 0.0f;
        if (_stricmp(reader->GetValueString(0), "empty") != 0)
            row.objectA = reader->GetValueString(0);
        else
            AddUniqueRep(&m_SolarReps, reader->GetValueInt(2));
        if (_stricmp(reader->GetValueString(1), "empty") != 0)
            row.objectB = reader->GetValueString(1);
        else
            AddUniqueRep(&m_SolarReps, reader->GetValueInt(3));
        row.repA = reader->GetValueInt(2);
        row.repB = reader->GetValueInt(3);
        row.attitude = reader->GetValueFloat(4);
        m_VibeInfos.push_back(row);
    }
}
