// Loaders and lookups for the NPC ship archetypes, NPC character descriptions, mission [NPC]
// blocks and space_costume declared in NpcArchetypes.h.
//
// Retail: Content.dll.

#include "NpcArchetypes.h"

#include "Core/StaticIDs.h"
#include "Core/RandomIndex.h"
#include "Common/INIReader.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Server/Pub.h"
#include "Port/MsvcrtCompat.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>

NpcShipArchMap g_NpcShipArchs;
NpcCharacterDescMap g_SpecificNpcs;

NpcShipArch::NpcShipArch()
    : ShipArchetype(0)
    , Loadout(0)
    , StateGraph(-1)
    , Level(0)
{
    Nickname.Clear();
    Pilot.Clear();
}

// Retail: 0x06f32910
int NpcShipArch::GetLevel() const
{
    return Level;
}

// Retail: 0x06f32510
void __cdecl LoadNpcShipArchs(INIReader* reader, NpcShipArchMap* map)
{
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("NPCShipArch"))
            continue;

        NpcShipArch arch;
        IDString key;
        key.Clear();

        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                key.ID = CreateID(reader->GetValueString(0));
                arch.Nickname.ID = key.ID;
            }
            else if (reader->IsValue("ship_archetype"))
            {
                pub::GetShipID(arch.ShipArchetype, reader->GetValueString(0));
            }
            else if (reader->IsValue("pilot"))
            {
                arch.Pilot.ID = CreateID(reader->GetValueString(0));
            }
            else if (reader->IsValue("loadout"))
            {
                pub::GetLoadoutID(arch.Loadout, reader->GetValueString(0));
            }
            else if (reader->IsValue("state_graph"))
            {
                arch.StateGraph = pub::StateGraph::GetStateGraph(reader->GetValueString(0),
                                                                   pub::StateGraph::LEADER);
            }
            else if (reader->IsValue("npc_class"))
            {
                for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                {
                    unsigned int classID = CreateID(reader->GetValueString(index));
                    std::vector<unsigned int>::iterator found =
                        std::find(arch.NpcClasses.begin(), arch.NpcClasses.end(), classID);
                    if (found == arch.NpcClasses.end())
                        arch.NpcClasses.push_back(classID);
                }
            }
            else if (reader->IsValue("level"))
            {
                char const* text = reader->GetValueString(0);
                while ((*text < '0' || *text > '9') && *text != '\0')
                    ++text;
                arch.Level = MsvcrtAtoi(text);
            }
        }

        map->insert(NpcShipArchMap::value_type(key.ID, arch));
    }
}

// Retail: 0x06f32850
void __cdecl ClearNpcShipArchs()
{
    g_NpcShipArchs.erase(g_NpcShipArchs.begin(), g_NpcShipArchs.end());
}

// Retail: 0x06f32480
NpcShipArch* __cdecl FindNpcShipArch(unsigned int const* id, NpcShipArchMap* map)
{
    NpcShipArchMap::iterator it = map->find(*id);
    if (it == map->end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06f324d0
NpcShipArch* __cdecl FindNpcShipArchByShip(unsigned int shipArchetype, NpcShipArchMap* map)
{
    for (NpcShipArchMap::iterator it = map->begin(); it != map->end(); ++it)
    {
        if (it->second.ShipArchetype == shipArchetype)
            return &it->second;
    }
    return nullptr;
}

// Retail: 0x06f31390
bool __cdecl ParseSpaceCostume(Costume* outCostume, INIReader* reader)
{
    outCostume->PartIDs[0] = pub::GF::GetBodyPart(reader->GetValueString(0), 1);
    outCostume->PartIDs[1] = pub::GF::GetBodyPart(reader->GetValueString(1), 0);
    for (unsigned int index = 2; !reader->IsValueEmpty(index); ++index)
    {
        outCostume->AccessoryIDs[outCostume->AccessoryCount] =
            pub::GF::GetAccessory(reader->GetValueString(index));
        ++outCostume->AccessoryCount;
    }
    return outCostume->PartIDs[0] != 0 && outCostume->PartIDs[1] != 0;
}

// Retail: 0x06f32920
NpcCharacterDesc::NpcCharacterDesc()
{
    Appearance.PartIDs[0] = 0;
    Appearance.PartIDs[1] = 0;
    Appearance.PartIDs[2] = 0;
    Appearance.PartIDs[3] = 0;
    Appearance.AccessoryCount = 0;
    Voice = 0;
    IndividualName = 0;
    Affiliation = 0xFFFFFFFF;
    Nickname.Clear();
}

// Retail: 0x06f32950
bool NpcCharacterDesc::ParseValue(INIReader* reader, IDString* outNickname)
{
    if (reader->IsValue("base_appr"))
    {
        int costumeID;
        if (pub::GetCostumeID(costumeID, reader->GetValueString()) == 0)
            pub::GF::GetCostumeByID(costumeID, Appearance);
        return true;
    }
    if (reader->IsValue("head"))
    {
        Appearance.PartIDs[0] = pub::GF::GetBodyPart(reader->GetValueString(), 1);
        return true;
    }
    if (reader->IsValue("body"))
    {
        Appearance.PartIDs[1] = pub::GF::GetBodyPart(reader->GetValueString(), 0);
        return true;
    }
    if (reader->IsValue("lefthand"))
    {
        Appearance.PartIDs[2] = pub::GF::GetBodyPart(reader->GetValueString(), 2);
        return true;
    }
    if (reader->IsValue("righthand"))
    {
        Appearance.PartIDs[3] = pub::GF::GetBodyPart(reader->GetValueString(), 3);
        return true;
    }
    if (reader->IsValue("accessory"))
    {
        Appearance.AccessoryIDs[Appearance.AccessoryCount] = pub::GF::GetAccessory(reader->GetValueString());
        ++Appearance.AccessoryCount;
        return true;
    }
    if (reader->IsValue("nickname"))
    {
        unsigned int id = CreateID(reader->GetValueString());
        outNickname->ID = id;
        Nickname.ID = id;
        return true;
    }
    if (reader->IsValue("voice"))
    {
        pub::GetVoiceID(Voice, reader->GetValueString());
        return true;
    }
    if (reader->IsValue("individual_name"))
    {
        IndividualName = reader->GetValueInt(0);
        return true;
    }
    if (reader->IsValue("affiliation"))
    {
        pub::Reputation::GetReputationGroup(Affiliation, reader->GetValueString());
        return true;
    }
    return false;
}

// Retail: 0x06f32b50
bool NpcCharacterDesc::IsComplete() const
{
    return Appearance.PartIDs[1] != 0 && Voice != 0 && IndividualName != 0;
}

// Retail: 0x06f32b70
bool __cdecl LoadNpcCharacterDesc(IDString* outNickname, NpcCharacterDesc* desc, INIReader* reader)
{
    while (reader->ReadValue())
        desc->ParseValue(reader, outNickname);

    return !outNickname->IsEmpty() && desc->IsComplete();
}

// Helpers local to this file.
namespace
{
    // FmtStr::Val::Value of a value node read as an int, as the original loads it.
    int NameValue(FmtStr::Val const* node)
    {
        return (int)node->Value;
    }
} // namespace

// Retail: 0x06f322a0
bool __cdecl GetSecondNameValues(FmtStr const* /*first*/, FmtStr const* second, int* outA, int* outB)
{
    *outB = 1;
    *outA = 1;
    switch (second->GetMadLibID())
    {
    case NPC_NAME_LONE_FIGHTER:
    case NPC_NAME_LEADER:
    case NPC_NAME_RANKED_PILOT:
    {
        FmtStr::Val const* node = second->GetHead()->Next;
        *outA = NameValue(node);
        *outB = NameValue(node->Next);
        return true;
    }
    case NPC_NAME_PILOT:
    {
        FmtStr::Val const* node = second->GetHead();
        *outA = NameValue(node);
        *outB = NameValue(node->Next);
        return true;
    }
    case NPC_NAME_ESCORT:
        *outB = NameValue(second->GetHead()->Next->Next->Next);
        return true;
    default:
        return false;
    }
}

// Retail: 0x06f32320
bool __cdecl GetSecondNameThirdValue(FmtStr const* /*first*/, FmtStr const* second, int* out)
{
    *out = 1;
    if (second->GetMadLibID() != NPC_NAME_LONE_LARGE_SHIP && second->GetMadLibID() != NPC_NAME_LARGE_SHIP)
        return false;
    *out = NameValue(second->GetHead()->Next->Next);
    return true;
}

// Retail: 0x06f32350
bool __cdecl GetFirstNameValue(FmtStr const* first, FmtStr const* /*second*/, int* out)
{
    *out = 1;
    switch (first->GetMadLibID())
    {
    case NPC_NAME_LONE_FIGHTER_FIRST:
    case NPC_NAME_LONE_LARGE_SHIP_FIRST:
    case NPC_NAME_LARGE_SHIP_FIRST:
    case NPC_NAME_ESCORT_FIRST:
    case NPC_NAME_LEADER_FIRST:
        *out = NameValue(first->GetHead()->Next->Next);
        return true;
    case NPC_NAME_NAMED_LEADER_FIRST:
        *out = NameValue(first->GetHead()->Next);
        return true;
    default:
        return false;
    }
}

// Retail: 0x06f323c0
bool __cdecl GetFirstNameLastValue(FmtStr const* first, FmtStr const* /*second*/, int* out)
{
    *out = -1;
    switch (first->GetMadLibID())
    {
    case NPC_NAME_LONE_FIGHTER_FIRST:
    case NPC_NAME_LONE_LARGE_SHIP_FIRST:
    case NPC_NAME_LARGE_SHIP_FIRST:
    case NPC_NAME_ESCORT_FIRST:
    case NPC_NAME_LEADER_FIRST:
        *out = NameValue(first->GetHead()->Next->Next->Next);
        return true;
    case NPC_NAME_NAMED_LEADER_FIRST:
        *out = NameValue(first->GetHead()->Next->Next);
        return true;
    default:
        return false;
    }
}

// Retail: 0x06f32420
bool __cdecl RollNpcNameValue(FmtStr const* /*first*/, FmtStr const* /*second*/, int* out)
{
    *out = RandomIndex(5) + 1;
    return false;
}

// Retail: 0x06f31430
MsnNpc::MsnNpc()
{
    Affiliation = 0xFFFFFFFF;
    IndividualName = 0;
    NpcShipArch.Clear();
    Appearance.PartIDs[0] = 0;
    Appearance.PartIDs[1] = 0;
    Appearance.PartIDs[2] = 0;
    Appearance.PartIDs[3] = 0;
    Appearance.AccessoryCount = 0;
    Voice = 0;
    Nickname.Clear();
}

// Retail: 0x06f31470
bool __cdecl LoadMsnNpc(IDString* outNickname, MsnNpc* npc, INIReader* reader)
{
    npc->Voice = 0;

    // A fixed 0x50-char string in the original; the voice name is truncated to 0x4f.
    char voiceName[0x50];
    voiceName[0] = '\0';

    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            unsigned int id = CreateID(reader->GetValueString());
            outNickname->ID = id;
            npc->Nickname.ID = id;
        }
        else if (reader->IsValue("space_costume"))
        {
            // The ParseSpaceCostume body, without its result.
            npc->Appearance.PartIDs[0] = pub::GF::GetBodyPart(reader->GetValueString(0), 1);
            npc->Appearance.PartIDs[1] = pub::GF::GetBodyPart(reader->GetValueString(1), 0);
            for (unsigned int index = 2; !reader->IsValueEmpty(index); ++index)
            {
                npc->Appearance.AccessoryIDs[npc->Appearance.AccessoryCount] =
                    pub::GF::GetAccessory(reader->GetValueString(index));
                ++npc->Appearance.AccessoryCount;
            }
        }
        else if (reader->IsValue("voice"))
        {
            char const* value = reader->GetValueString();
            size_t length = 0;
            if (value != nullptr)
            {
                length = strlen(value);
                if (length >= 0x50)
                    length = 0x4f;
                memcpy(voiceName, value, length);
            }
            voiceName[length] = '\0';
            pub::GetVoiceID(npc->Voice, voiceName);
        }
        else if (reader->IsValue("npc_ship_arch"))
        {
            npc->NpcShipArch.ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("affiliation"))
        {
            pub::Reputation::GetReputationGroup(npc->Affiliation, reader->GetValueString());
        }
        else if (reader->IsValue("individual_name"))
        {
            npc->IndividualName = reader->GetValueInt(0);
        }
    }

    return !outNickname->IsEmpty();
}
