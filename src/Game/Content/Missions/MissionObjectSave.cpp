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
#include "Core/IDLists.h"             // AppendUnique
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

// Helpers local to this file.
namespace
{
    // The 9 dwords of a rotation copied as one block.
    void CopyRotation(Matrix* dest, Matrix const* source)
    {
        *dest = *source;
    }

    // The inlined hit point read: the current value truncated.
    int ReadHitPoints(CContentNpcShip const* npc)
    {
        float current = 0.0f;
        float maximum = 0.0f;
        unsigned int objID = npc->GetSpaceObjID();
        pub::SpaceObj::GetHealth(objID, current, maximum);
        return (int)current;
    }

    // FUN_06f11ff0's filter: the NPC's +0x1bc is exactly -1.0f (DAT_06fb8584), or it carries
    // "Mission_Random_Encounter".
    bool IsVibeParty(CContentNpcShip const* npc)
    {
        if (npc->GetLongevity() == -1.0f)
            return true;
        return npc->HasLabel(ID_MISSION_RANDOM_ENCOUNTER);
    }

    // The ship takes the NPC's guide, then the guide's SetShip (slot 8, +0x20) with null. The
    // result is not null-tested.
    void TakeGuide(CMissionShip* ship, CContentGuide* guide)
    {
        if (ship->Guide.Pointer != guide)
        {
            if (ship->Guide.Pointer != nullptr)
            {
                ship->Guide.Pointer->Release();
                ship->Guide = nullptr;
            }
            ship->Guide = guide;
            if (guide != nullptr)
                guide->AddRef();
        }
        ship->Guide.Pointer->SetShip(nullptr);
    }

    // Target takes a copy of the NPC's directive list (CopyDirectives = FUN_06f14400).
    void TakeDirectives(MissionDirectiveList* target, CContentNpcShip const* npc)
    {
        MissionDirectiveList copied;
        copied.Items = npc->CopyDirectives();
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
        npc->GetPosition(&group->Position);
        Matrix orientation;
        npc->GetOrientation(&orientation);
        CopyRotation(&group->Orientation, &orientation);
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
            std::fprintf(file, "%s", static_cast<CFLineGuide*>(guide)->GetLine().Data);
            return;
        }
        if (directives->Items.empty())
            return;
        std::fprintf(file, "\n[MObjective]\n");
        std::list<CObjListDirective*>::const_iterator it = directives->Items.begin();
        for (; it != directives->Items.end(); ++it)
            (*it)->Save(file);
    }
} // namespace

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
    : FormationRef(0xffffffff)
    , Count(0)
    , Guide(nullptr)
    , Priority(0)
    , HitPoints(-1)
{
    EncounterID.Clear();
    // FUN_06f143d0.
    TransformSetIdentity(Placement);
}

// FUN_06f15790: per record, first its nickname, then each ship's.
MissionShipGroup* CMissionObject::FindMissionShipGroup(FixedString<0x30> const* nickname)
{
    std::list<MissionShipGroup>::iterator it = m_MissionShips.begin();
    for (; it != m_MissionShips.end(); ++it)
    {
        if (_stricmp(it->Nickname.Data, nickname->Data) == 0)
            return &*it;
        std::vector<CMissionShip>::iterator shipIt = it->Ships.begin();
        for (; shipIt != it->Ships.end(); ++shipIt)
        {
            if (_stricmp(shipIt->Nickname.Data, nickname->Data) == 0)
                return &*it;
        }
    }
    return nullptr;
}

// FUN_06f22f50.
bool CMissionObject::IsShipBeforeInFormation(CMissionShip const* a, CMissionShip const* b)
{
    CContentNpcShip* npcA = FindNpcByName(&a->Nickname);
    CContentNpcShip* npcB = FindNpcByName(&b->Nickname);
    if (npcA == nullptr || npcB == nullptr)
        return false;
    return (int)npcA->GetFormationSlot() < (int)npcB->GetFormationSlot();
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
        if (!npc->HasLabel(ID_MISSION_RANDOM_ENCOUNTER))
        {
            // Only NPCs whose +0x1bc is exactly -1.0f.
            if (!(npc->GetLongevity() == -1.0f))
                continue;
            unsigned int const formationRef = npc->GetFormationID();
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
            MissionShipGroup* group = FindMissionShipGroup(&npc->GetNickname());
            if (group == nullptr)
                continue;
            m_RespawnShips.push_back(*group);
            MissionShipGroup& copy = m_RespawnShips.back();
            CSystemInfo* npcSystem = npc->GetSystem();
            if (npc->GetFormation() != nullptr)
                copy.Formation = npc->GetFormation()->Nickname;
            // Retail does not test the ship for null.
            CMissionShip* ship = FindMissionShip(&npc->GetNickname());
            ship->Priority = npc->GetPriority();
            ship->HitPoints = ReadHitPoints(npc);
            if (npcSystem != nullptr)
            {
                if (playerSystem != nullptr && npcSystem->GetSystemID() == playerSystem->GetSystemID())
                    ReadGroupPlacement(npc, &copy);
            }
            else if (ship->Jumper != 0)
            {
                // A jumper out of every system arrives through the gate.
                copy.ArrivalObjID = m_JumpGateID;
            }
            // The copy keeps only this ship.
            copy.Ships.clear();
            CMissionShip* again = FindMissionShip(&npc->GetNickname());
            if (again != nullptr)
            {
                again->HitPoints = ReadHitPoints(npc);
                copy.Ships.push_back(*again);
            }
            if (copy.Ships.empty())
                continue;
            CMissionShip& first = copy.Ships.front();
            if (npc->GetGuide() != nullptr)
            {
                TakeGuide(&first, npc->GetGuide());
            }
            else
            {
                first.InitObjectives.ID = ID_LOCAL_OBJECTIVE;
                TakeDirectives(&first.Directives, npc);
            }
            continue;
        }

        // A random-encounter ship: the first [MsnRandEnc] whose id it carries.
        std::list<MissionRandEnc>::iterator encIt = m_RandEncs.begin();
        for (; encIt != m_RandEncs.end(); ++encIt)
        {
            if (npc->HasLabel(encIt->NicknameID.ID))
                break;
        }
        if (encIt == m_RandEncs.end())
            continue;

        // Every record of the ship's formation group counts it.
        bool found = false;
        std::list<MissionRandEncRespawn>::iterator recordIt = m_RandEncRespawns.begin();
        for (; recordIt != m_RandEncRespawns.end(); ++recordIt)
        {
            if (recordIt->FormationRef != npc->GetFormationID())
                continue;
            ++recordIt->Count;
            found = true;
            // A copy of the ship's class ids, alive to the end of the iteration; the choice is a
            // temporary pushed and destroyed at once.
            std::vector<unsigned int> classes(npc->GetClassIDs());
            {
                RandEncShipChoice const choice{classes, 1.0f};
                recordIt->Choices.push_back(choice);
            }
            recordIt->Names.push_back(npc->GetNickname());
            if (npc->GetFormationSlot() != 0 && npc->GetFormationID() != NO_FORMATION_ID)
                continue;
            // The leader gives the place, priority, hit points and guide (raw, no AddRef) or
            // directives.
            ReadPlacement(npc, &recordIt->Placement);
            recordIt->Priority = npc->GetPriority();
            recordIt->HitPoints = ReadHitPoints(npc);
            if (npc->GetGuide() != nullptr)
            {
                recordIt->Guide = npc->GetGuide();
                npc->GetGuide()->SetShip(nullptr);
            }
            else
            {
                TakeDirectives(&recordIt->Directives, npc);
            }
        }
        if (found)
            continue;

        // A new record for the group.
        MissionRandEncRespawn record;
        record.EncounterID = encIt->NicknameID;
        record.FormationRef = npc->GetFormationID();
        record.Priority = npc->GetPriority();
        record.Count = 1;
        // The class-id copy outlives the record's push, as in retail.
        std::vector<unsigned int> classes(npc->GetClassIDs());
        {
            RandEncShipChoice const choice{classes, 1.0f};
            record.Choices.push_back(choice);
        }
        record.Names.push_back(npc->GetNickname());
        if (npc->GetFormationSlot() == 0 || npc->GetFormationID() == NO_FORMATION_ID)
        {
            ReadPlacement(npc, &record.Placement);
            record.HitPoints = ReadHitPoints(npc);
            if (npc->GetGuide() != nullptr)
            {
                record.Guide = npc->GetGuide();
                npc->GetGuide()->SetShip(nullptr);
            }
            else
            {
                TakeDirectives(&record.Directives, npc);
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
            if (npc->HasLabel(ID_MISSION_RANDOM_ENCOUNTER))
                break;
            CMissionShip* ship = FindMissionShip(&npc->GetNickname());
            if (ship == nullptr)
                continue;
            ship->Priority = npc->GetPriority();
            ship->HitPoints = ReadHitPoints(npc);
            if (npc->GetFormationSlot() != 0 && npc->GetFormationID() != NO_FORMATION_ID)
            {
                ships.push_back(*ship);
                continue;
            }
            // The leader's [MsnShip] record is copied over the new one; none: the record stays
            // empty.
            group = FindMissionShipGroup(&npc->GetNickname());
            if (group == nullptr)
            {
                abandon = true;
                break;
            }
            dest = *group;
            if (npc->GetFormation() != nullptr)
                dest.Formation = npc->GetFormation()->Nickname;
            CSystemInfo* npcSystem = npc->GetSystem();
            if (npcSystem != nullptr)
            {
                if (playerSystem != nullptr && npcSystem->GetSystemID() == playerSystem->GetSystemID())
                    ReadGroupPlacement(npc, &dest);
            }
            else if (ship->Jumper != 0)
            {
                dest.ArrivalObjID = m_JumpGateID;
            }
            // The vector's first ship (not necessarily the leader) takes the guide or the
            // directives.
            ships.push_back(*ship);
            CMissionShip& first = ships.front();
            if (npc->GetGuide() != nullptr)
            {
                TakeGuide(&first, npc->GetGuide());
            }
            else
            {
                first.InitObjectives.ID = ID_LOCAL_OBJECTIVE;
                TakeDirectives(&first.Directives, npc);
            }
        }
        if (!abandon && group != nullptr)
            dest.Ships = ships;
        // FUN_06f22b00 = std::sort by formation slot. The slots of one group's live ships are
        // distinct, so the order does not depend on VC6's introsort.
        std::sort(dest.Ships.begin(), dest.Ships.end(),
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
        if (playerSystem->GetSystemID() != solarIt->SystemID)
            continue;
        if (solarIt->Spawned != 1)
            continue;
        m_RespawnSolars.push_back(solarIt->Nickname);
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
            row.ObjectA = npc->GetNickname();
            row.ObjectB = PLAYER_LABEL;
            row.Attitude = attitude;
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
            row.ObjectA = npc->GetNickname();
            row.ObjectB = other->GetNickname();
            row.Attitude = attitude;
            m_VibeInfos.push_back(row);
        }

        // Towards every spawned solar of the player's system.
        std::list<MissionSolar>::iterator solarIt = m_MissionSolars.begin();
        for (; solarIt != m_MissionSolars.end(); ++solarIt)
        {
            if (playerSystem->GetSystemID() != solarIt->SystemID)
                continue;
            if (solarIt->Spawned != 1)
                continue;
            float attitude = 0.0f;
            if (!GetSpaceObjAttitude(npcIt->first, solarIt->SpaceObjID, &attitude))
                continue;
            MissionVibeInfo row = {};
            row.ObjectA = npc->GetNickname();
            row.ObjectB = solarIt->Nickname;
            row.Attitude = attitude;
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
            towards.RepA = *repIt;
            towards.RepB = -1;
            towards.ObjectB = npc->GetNickname().Data;
            pub::Reputation::GetAttitude(*repIt, npcRep, towards.Attitude);
            m_VibeInfos.push_back(towards);

            // {npc, "", -1, rep}: the NPC towards the reputation.
            MissionVibeInfo from = {};
            from.RepA = -1;
            from.RepB = *repIt;
            from.ObjectA = npc->GetNickname().Data;
            pub::Reputation::GetAttitude(npcRep, *repIt, from.Attitude);
            m_VibeInfos.push_back(from);
        }
    }

    // Every spawned solar of the player's system.
    std::list<MissionSolar>::iterator solarIt = m_MissionSolars.begin();
    for (; solarIt != m_MissionSolars.end(); ++solarIt)
    {
        if (playerSystem->GetSystemID() != solarIt->SystemID)
            continue;
        if (solarIt->Spawned != 1)
            continue;

        // Towards the player.
        if (FindContentPlayerState(m_PlayerID) != nullptr)
        {
            int solarRep = 0;
            int playerRep = 0;
            float attitude = 0.0f;
            pub::SpaceObj::GetRep(solarIt->SpaceObjID, solarRep);
            pub::Player::GetRep(m_PlayerID, playerRep);
            pub::Reputation::GetAttitude(solarRep, playerRep, attitude);
            MissionVibeInfo row = {};
            row.ObjectA = solarIt->Nickname;
            row.ObjectB = PLAYER_LABEL;
            row.Attitude = attitude;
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
            if (!GetSpaceObjAttitude(solarIt->SpaceObjID, npcIt2->first, &attitude))
                continue;
            MissionVibeInfo row = {};
            row.ObjectA = solarIt->Nickname;
            row.ObjectB = npc->GetNickname();
            row.Attitude = attitude;
            m_VibeInfos.push_back(row);
        }

        // Towards every spawned solar of the player's system (itself included).
        std::list<MissionSolar>::iterator otherIt = m_MissionSolars.begin();
        for (; otherIt != m_MissionSolars.end(); ++otherIt)
        {
            if (playerSystem->GetSystemID() != otherIt->SystemID)
                continue;
            if (otherIt->Spawned != 1)
                continue;
            float attitude = 0.0f;
            if (!GetSpaceObjAttitude(solarIt->SpaceObjID, otherIt->SpaceObjID, &attitude))
                continue;
            MissionVibeInfo row = {};
            row.ObjectA = solarIt->Nickname;
            row.ObjectB = otherIt->Nickname;
            row.Attitude = attitude;
            m_VibeInfos.push_back(row);
        }

        // Both ways with every +0x174 reputation.
        int solarRep = -1;
        pub::SpaceObj::GetRep(solarIt->SpaceObjID, solarRep);
        std::vector<int>::iterator repIt = m_SolarReps.begin();
        for (; repIt != m_SolarReps.end(); ++repIt)
        {
            // {"", solar, rep, -1}.
            MissionVibeInfo towards = {};
            towards.RepA = *repIt;
            towards.RepB = -1;
            towards.ObjectB = solarIt->Nickname.Data;
            pub::Reputation::GetAttitude(*repIt, solarRep, towards.Attitude);
            m_VibeInfos.push_back(towards);

            // {solar, "", -1, rep}.
            MissionVibeInfo from = {};
            from.RepA = -1;
            from.RepB = *repIt;
            from.ObjectA = solarIt->Nickname.Data;
            pub::Reputation::GetAttitude(solarRep, *repIt, from.Attitude);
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
        row.RepA = *repIt;
        row.RepB = -1;
        row.ObjectB = PLAYER_LABEL.Data;
        pub::Reputation::GetAttitude(*repIt, playerRep, row.Attitude);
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
        if (it->ObjectA.Length != 0)
            pub::SpaceObj::GetRep(GetLabelObjectID(&it->ObjectA), repA);
        else
            repA = it->RepA;
        if (it->ObjectB.Length != 0)
            pub::SpaceObj::GetRep(GetLabelObjectID(&it->ObjectB), repB);
        else
            repB = it->RepB;
        pub::Reputation::SetAttitude(repA, repB, it->Attitude);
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
        std::vector<CMissionShip>::iterator shipIt = groupIt->Ships.begin();
        for (; shipIt != groupIt->Ships.end(); ++shipIt)
        {
            FixedString<0x30> name;
            name.Clear();
            name = shipIt->Nickname.Data;
            names.push_back(name);

            SaveGuideOrDirectives(file, shipIt->Guide.Pointer, &shipIt->Directives);
            std::fprintf(file, "\n[MsnShipSave]\n");
            std::fprintf(file, "nickname = %s\n", shipIt->Nickname.Data);
            std::fprintf(file, "npc = %u\n", shipIt->NpcID.ID);
            std::fprintf(file, "random_name = %d\n", shipIt->RandomName != 0 ? 1 : 0);
            std::fprintf(file, "ol_priority = %d\n", shipIt->Priority);
            std::fprintf(file, "jumper = %d\n", (int)shipIt->Jumper);
            std::fprintf(file, "original_jump_flag = %d\n", (int)shipIt->OriginalJumpFlag);
            std::fprintf(file, "hit_pts = %d\n", shipIt->HitPoints);
            std::fprintf(file, "radius = %f\n", (double)shipIt->Radius);
            std::list<unsigned int>::iterator labelIt = shipIt->LabelIDs.begin();
            for (; labelIt != shipIt->LabelIDs.end(); ++labelIt)
                std::fprintf(file, "label = %u\n", *labelIt);
        }

        std::fprintf(file, "\n[MsnWingSave]\n");
        std::fprintf(file, "nickname = %s\n", groupIt->Nickname.Data);
        if ((groupIt->ArrivalObjID & ID_VALUE_MASK) == 0)
        {
            std::fprintf(file, "position = %f, %f, %f\n", (double)groupIt->Position.x,
                         (double)groupIt->Position.y,
                         (double)groupIt->Position.z);
            PrintOrientation(file, &groupIt->Orientation);
        }
        else
        {
            std::fprintf(file, "arrival_obj = %u\n", groupIt->ArrivalObjID);
        }
        std::fprintf(file, "formation = %u\n", groupIt->Formation.ID);
        std::list<FixedString<0x30>>::iterator nameIt = names.begin();
        for (; nameIt != names.end(); ++nameIt)
            std::fprintf(file, "ship = %s\n", nameIt->Data);
    }

    std::list<MissionRandEncRespawn>::iterator recordIt = m_RandEncRespawns.begin();
    for (; recordIt != m_RandEncRespawns.end(); ++recordIt)
    {
        SaveGuideOrDirectives(file, recordIt->Guide, &recordIt->Directives);
        std::fprintf(file, "\n[MsnRandEncSave]\n");
        std::fprintf(file, "rand_enc_owner = %u\n", recordIt->EncounterID.ID);
        std::fprintf(file, "position = %f, %f, %f\n",
                     (double)recordIt->Placement.translation.x,
                     (double)recordIt->Placement.translation.y,
                     (double)recordIt->Placement.translation.z);
        PrintOrientation(file, &recordIt->Placement.rotation);
        std::fprintf(file, "num_ships = %d\n", recordIt->Count);
        std::fprintf(file, "ol_priority = %d\n", recordIt->Priority);
        std::fprintf(file, "hit_pts = %d\n", recordIt->HitPoints);
        std::list<RandEncShipChoice>::iterator choiceIt = recordIt->Choices.begin();
        for (; choiceIt != recordIt->Choices.end(); ++choiceIt)
        {
            std::fprintf(file, "ship_type = ");
            std::vector<unsigned int>::iterator classIt = choiceIt->ShipClasses.begin();
            for (; classIt != choiceIt->ShipClasses.end(); ++classIt)
                std::fprintf(file, "%u, ", *classIt);
            std::fprintf(file, "END\n");
        }
        std::fprintf(file, "names = ");
        std::list<FixedString<0x30>>::iterator nameIt = recordIt->Names.begin();
        for (; nameIt != recordIt->Names.end(); ++nameIt)
            std::fprintf(file, "%s, ", nameIt->Data);
        std::fprintf(file, "END\n");
    }

    if (!m_RespawnSolars.empty())
        std::fprintf(file, "\n[MsnSolarSave]\n");
    std::list<FixedString<0x30>>::iterator solarIt = m_RespawnSolars.begin();
    for (; solarIt != m_RespawnSolars.end(); ++solarIt)
        std::fprintf(file, "solar_name = %s\n", solarIt->Data);

    if (!m_MarkObjNames.empty())
        std::fprintf(file, "\n[MarkObj]\n");
    std::list<FixedString<0x30>>::iterator markIt = m_MarkObjNames.begin();
    for (; markIt != m_MarkObjNames.end(); ++markIt)
        std::fprintf(file, "name = %s\n", markIt->Data);

    if (!m_Invulnerables.empty())
        std::fprintf(file, "\n[Invulnerables]\n");
    std::list<MissionInvulnerable>::iterator invIt = m_Invulnerables.begin();
    for (; invIt != m_Invulnerables.end(); ++invIt)
        std::fprintf(file, "invulnerable = %s, %f, %d\n", invIt->Nickname.Data,
                     (double)invIt->MaxHPLoss, invIt->PlayerCanDamage != 0 ? 1 : 0);

    if (!m_DecloakedNames.empty())
        std::fprintf(file, "\n[Decloaked]\n");
    std::list<FixedString<0x30>>::iterator decloakIt = m_DecloakedNames.begin();
    for (; decloakIt != m_DecloakedNames.end(); ++decloakIt)
        std::fprintf(file, "decloaked= %s\n", decloakIt->Data);

    // An empty name is written "empty".
    if (!m_VibeInfos.empty())
    {
        std::fprintf(file, "\n[MsnVibeInfo]\n");
        std::vector<MissionVibeInfo>::iterator vibeIt = m_VibeInfos.begin();
        for (; vibeIt != m_VibeInfos.end(); ++vibeIt)
        {
            char const* nameB = vibeIt->ObjectB.Length != 0 ? vibeIt->ObjectB.Data : "empty";
            char const* nameA = vibeIt->ObjectA.Length != 0 ? vibeIt->ObjectA.Data : "empty";
            std::fprintf(file, "vibe = %s, %s, %u, %u, %f\n", nameA, nameB,
                         (unsigned int)vibeIt->RepA,
                         (unsigned int)vibeIt->RepB,
                         (double)vibeIt->Attitude);
        }
    }

    // The first player's objectives; retail does not test the record for null.
    SaveNNObjectives(file, &GetFirstPlayer()->GetObjectives());
}

// FUN_06f11f70. Params is not null-tested.
void CMissionObject::SaveRandEncs(FILE* file)
{
    std::list<MissionRandEnc>::iterator it = m_RandEncs.begin();
    for (; it != m_RandEncs.end(); ++it)
    {
        std::fprintf(file, "[RandomEncounter]\n");
        std::fprintf(file, "nickname = %s\n", it->Nickname.Data);
        std::fprintf(file, "enabled = %d, %d\n", it->Enabled != 0 ? 1 : 0, it->NpcCount);
        it->Params->Dump(file);
        std::fprintf(file, "\n");
    }
}

// Helpers local to this file.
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
} // namespace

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
            LoadObjList(reader, &objectiveList.Items, &nickname.ID);
        }
        else if (reader->IsHeader("MetaBehavior"))
        {
            // Appends to the list; the nickname is dropped.
            IDString nickname;
            nickname.Clear();
            LoadMetaBehavior(reader, &metaList.Items, &nickname.ID);
        }
        else if (reader->IsHeader("MsnShipSave"))
        {
            CMissionShip ship;
            while (reader->ReadValue())
            {
                if (reader->IsValue("nickname"))
                    ship.Nickname = reader->GetValueString(0);
                else if (reader->IsValue("npc"))
                    ship.NpcID.ID = (unsigned int)reader->GetValueInt(0);
                else if (reader->IsValue("random_name"))
                    ship.RandomName = reader->GetValueBool(0) ? 1 : 0;
                else if (reader->IsValue("jumper"))
                    ship.Jumper = reader->GetValueBool(0) ? 1 : 0;
                else if (reader->IsValue("original_jump_flag"))
                    ship.OriginalJumpFlag = reader->GetValueBool(0) ? 1 : 0;
                else if (reader->IsValue("label"))
                    ship.LabelIDs.push_back((unsigned int)reader->GetValueInt(0));
                else if (reader->IsValue("ol_priority"))
                    ship.Priority = reader->GetValueInt(0);
                else if (reader->IsValue("hit_pts"))
                    ship.HitPoints = reader->GetValueInt(0);
                else if (reader->IsValue("radius"))
                    ship.Radius = reader->GetValueFloat(0);
            }
            // The pending [MObjective] directives.
            ship.InitObjectives.ID = ID_LOCAL_OBJECTIVE;
            ship.Directives = objectiveList;
            // With a [MetaBehavior] loaded, the guide of its first object instead.
            if (!metaList.Items.empty())
            {
                ship.Directives.Clear();
                ship.InitMetaBehavior.ID = ID_LOCAL_OBJECTIVE;
                CreateGuide(metaList.Items.front(), &ship.Guide.Pointer);
            }
            // The slot waits for its [MsnWingSave]; the directives are dropped. Retail clears
            // only the objective list here, so every later ship got a guide from the first
            // [MetaBehavior] of the file; the port also empties the meta list, which the save
            // writer fills with the one section written before each ship.
            pendingShips.push_back(ship);
            objectiveList.Clear();
            for (std::list<CMetaBehavior*>::iterator it = metaList.Items.begin();
                 it != metaList.Items.end(); ++it)
                (*it)->Release();
            metaList.Items.clear();
        }
        else if (reader->IsHeader("MsnRandEncSave"))
        {
            // A +0x8c record.
            MissionRandEncRespawn record;
            while (reader->ReadValue())
            {
                if (reader->IsValue("rand_enc_owner"))
                {
                    record.EncounterID.ID = (unsigned int)reader->GetValueInt(0);
                }
                else if (reader->IsValue("position"))
                {
                    record.Placement.translation.x = reader->GetValueFloat(0);
                    record.Placement.translation.y = reader->GetValueFloat(1);
                    record.Placement.translation.z = reader->GetValueFloat(2);
                }
                else if (reader->IsValue("ol_priority"))
                {
                    record.Priority = reader->GetValueInt(0);
                }
                else if (reader->IsValue("orientation"))
                {
                    ReadOrientation(reader, &record.Placement.rotation);
                }
                else if (reader->IsValue("hit_pts"))
                {
                    record.HitPoints = reader->GetValueInt(0);
                }
                else if (reader->IsValue("num_ships"))
                {
                    record.Count = reader->GetValueInt(0);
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
                        AppendUnique(&classes, classID);
                    }
                    RandEncShipChoice const choice{classes, 1.0f};
                    record.Choices.push_back(choice);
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
                        record.Names.push_back(name);
                    }
                }
            }
            record.Directives = objectiveList;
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
                    group.Nickname = reader->GetValueString(0);
                }
                else if (reader->IsValue("position"))
                {
                    group.Position.x = reader->GetValueFloat(0);
                    group.Position.y = reader->GetValueFloat(1);
                    group.Position.z = reader->GetValueFloat(2);
                }
                else if (reader->IsValue("orientation"))
                {
                    ReadOrientation(reader, &group.Orientation);
                }
                else if (reader->IsValue("arrival_obj"))
                {
                    group.ArrivalObjID = (unsigned int)reader->GetValueInt(0);
                }
                else if (reader->IsValue("formation"))
                {
                    group.Formation.ID = (unsigned int)reader->GetValueInt(0);
                }
            }
            group.Ships = pendingShips;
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
                row.Nickname = reader->GetIndexedValue(0);
                row.MaxHPLoss = maxHPLoss;
                row.PlayerCanDamage = playerCanDamage ? 1 : 0;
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
                if (_stricmp(it->Nickname.Data, nickname) != 0)
                    continue;
                it->Enabled = reader->GetValueBool(0) ? 1 : 0;
                if (it->Enabled != 0)
                    it->NpcCount = 0;
                else if (!reader->IsValueEmpty(1))
                    it->NpcCount = (unsigned int)reader->GetValueInt(1);
            }
        }
        else if (reader->IsValue("encounter_type"))
        {
            if (_stricmp(nickname, "RandomMission") != 0)
                continue;
            char const* type = reader->GetValueString(0);
            MissionRandEnc record;
            record.Nickname = nickname;
            record.Enabled = 0;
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
                if (record.Params != nullptr)
                {
                    record.Params->Release();
                    record.Params = nullptr;
                }
                CreateRandEncParams(paramsName, &record.Params.Pointer);   // FUN_06efb830
                if (record.Populator != nullptr)
                {
                    record.Populator->Release();
                    record.Populator = nullptr;
                }
                CreateRandEncPopulator(populatorName, &record.Populator.Pointer);  // FUN_06efb980
                record.Populator->Parse(reader, record.Params);
            }
            // No null test, as in retail.
            record.Params->ControllerID = m_ControllerID;
            record.Params->Player = m_PlayerState;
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
        row.RepA = -1;
        row.RepB = -1;
        row.Attitude = 0.0f;
        if (_stricmp(reader->GetValueString(0), "empty") != 0)
            row.ObjectA = reader->GetValueString(0);
        else
            AppendUnique(&m_SolarReps, reader->GetValueInt(2));
        if (_stricmp(reader->GetValueString(1), "empty") != 0)
            row.ObjectB = reader->GetValueString(1);
        else
            AppendUnique(&m_SolarReps, reader->GetValueInt(3));
        row.RepA = reader->GetValueInt(2);
        row.RepB = reader->GetValueInt(3);
        row.Attitude = reader->GetValueFloat(4);
        m_VibeInfos.push_back(row);
    }
}
