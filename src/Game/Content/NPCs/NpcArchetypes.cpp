// Loaders and lookups for the NPC ship archetypes, NPC character descriptions, mission [NPC]
// blocks and space_costume declared in NpcArchetypes.h.
//
// The std::map instantiations retail emits for the two tables (insert FUN_06f32d50, _Insert
// FUN_06f32f60, _Buynode FUN_06f331b0, iterator step FUN_06f331d0, pair copy FUN_06f33230, map
// ctor FUN_06f32ce0, _Tidy LAB_06f32c20) are the std::map objects below.
//
// Retail: Content.dll, TU42.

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
    : m_ShipArchetype(0)
    , m_Loadout(0)
    , m_StateGraph(-1)
    , m_Level(0)
{
    m_Nickname.Clear();
    m_Pilot.Clear();
}

int NpcShipArch::GetLevel() const
{
    return m_Level;
}

// FUN_06f32510.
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
                key.m_ID = CreateID(reader->GetValueString(0));
                arch.m_Nickname.m_ID = key.m_ID;
            }
            else if (reader->IsValue("ship_archetype"))
            {
                pub::GetShipID(arch.m_ShipArchetype, reader->GetValueString(0));
            }
            else if (reader->IsValue("pilot"))
            {
                arch.m_Pilot.m_ID = CreateID(reader->GetValueString(0));
            }
            else if (reader->IsValue("loadout"))
            {
                pub::GetLoadoutID(arch.m_Loadout, reader->GetValueString(0));
            }
            else if (reader->IsValue("state_graph"))
            {
                arch.m_StateGraph = pub::StateGraph::GetStateGraph(reader->GetValueString(0),
                                                                   pub::StateGraph::LEADER);
            }
            else if (reader->IsValue("npc_class"))
            {
                for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                {
                    unsigned int classID = CreateID(reader->GetValueString(index));
                    std::vector<unsigned int>::iterator found =
                        std::find(arch.m_NpcClasses.begin(), arch.m_NpcClasses.end(), classID);
                    if (found == arch.m_NpcClasses.end())
                        arch.m_NpcClasses.push_back(classID);
                }
            }
            else if (reader->IsValue("level"))
            {
                char const* text = reader->GetValueString(0);
                while ((*text < '0' || *text > '9') && *text != '\0')
                    ++text;
                arch.m_Level = MsvcrtAtoi(text);
            }
        }

        map->insert(NpcShipArchMap::value_type(key.m_ID, arch));
    }
}

// FUN_06f32850.
void __cdecl ClearNpcShipArchs()
{
    g_NpcShipArchs.erase(g_NpcShipArchs.begin(), g_NpcShipArchs.end());
}

// FUN_06f32480.
NpcShipArch* __cdecl FindNpcShipArch(unsigned int const* id, NpcShipArchMap* map)
{
    NpcShipArchMap::iterator it = map->find(*id);
    if (it == map->end())
        return nullptr;
    return &it->second;
}

// FUN_06f324d0.
NpcShipArch* __cdecl FindNpcShipArchByShip(unsigned int shipArchetype, NpcShipArchMap* map)
{
    for (NpcShipArchMap::iterator it = map->begin(); it != map->end(); ++it)
    {
        if (it->second.m_ShipArchetype == shipArchetype)
            return &it->second;
    }
    return nullptr;
}

// FUN_06f31390.
bool __cdecl ParseSpaceCostume(Costume* outCostume, INIReader* reader)
{
    outCostume->m_PartIDs[0] = pub::GF::GetBodyPart(reader->GetValueString(0), 1);
    outCostume->m_PartIDs[1] = pub::GF::GetBodyPart(reader->GetValueString(1), 0);
    for (unsigned int index = 2; !reader->IsValueEmpty(index); ++index)
    {
        outCostume->m_AccessoryIDs[outCostume->m_AccessoryCount] =
            pub::GF::GetAccessory(reader->GetValueString(index));
        ++outCostume->m_AccessoryCount;
    }
    return outCostume->m_PartIDs[0] != 0 && outCostume->m_PartIDs[1] != 0;
}

// FUN_06f32920.
NpcCharacterDesc::NpcCharacterDesc()
{
    m_Appearance.m_PartIDs[0] = 0;
    m_Appearance.m_PartIDs[1] = 0;
    m_Appearance.m_PartIDs[2] = 0;
    m_Appearance.m_PartIDs[3] = 0;
    m_Appearance.m_AccessoryCount = 0;
    m_Voice = 0;
    m_IndividualName = 0;
    m_Affiliation = 0xFFFFFFFF;
    m_Nickname.Clear();
}

// FUN_06f32950.
bool NpcCharacterDesc::ParseValue(INIReader* reader, IDString* outNickname)
{
    if (reader->IsValue("base_appr"))
    {
        int costumeID;
        if (pub::GetCostumeID(costumeID, reader->GetValueString()) == 0)
            pub::GF::GetCostumeByID(costumeID, m_Appearance);
        return true;
    }
    if (reader->IsValue("head"))
    {
        m_Appearance.m_PartIDs[0] = pub::GF::GetBodyPart(reader->GetValueString(), 1);
        return true;
    }
    if (reader->IsValue("body"))
    {
        m_Appearance.m_PartIDs[1] = pub::GF::GetBodyPart(reader->GetValueString(), 0);
        return true;
    }
    if (reader->IsValue("lefthand"))
    {
        m_Appearance.m_PartIDs[2] = pub::GF::GetBodyPart(reader->GetValueString(), 2);
        return true;
    }
    if (reader->IsValue("righthand"))
    {
        m_Appearance.m_PartIDs[3] = pub::GF::GetBodyPart(reader->GetValueString(), 3);
        return true;
    }
    if (reader->IsValue("accessory"))
    {
        m_Appearance.m_AccessoryIDs[m_Appearance.m_AccessoryCount] = pub::GF::GetAccessory(reader->GetValueString());
        ++m_Appearance.m_AccessoryCount;
        return true;
    }
    if (reader->IsValue("nickname"))
    {
        unsigned int id = CreateID(reader->GetValueString());
        outNickname->m_ID = id;
        m_Nickname.m_ID = id;
        return true;
    }
    if (reader->IsValue("voice"))
    {
        pub::GetVoiceID(m_Voice, reader->GetValueString());
        return true;
    }
    if (reader->IsValue("individual_name"))
    {
        m_IndividualName = reader->GetValueInt(0);
        return true;
    }
    if (reader->IsValue("affiliation"))
    {
        pub::Reputation::GetReputationGroup(m_Affiliation, reader->GetValueString());
        return true;
    }
    return false;
}

// FUN_06f32b50.
bool NpcCharacterDesc::IsComplete() const
{
    return m_Appearance.m_PartIDs[1] != 0 && m_Voice != 0 && m_IndividualName != 0;
}

// FUN_06f32b70.
bool __cdecl LoadNpcCharacterDesc(IDString* outNickname, NpcCharacterDesc* desc, INIReader* reader)
{
    while (reader->ReadValue())
        desc->ParseValue(reader, outNickname);

    // FUN_06f32b50 inlined.
    return !outNickname->IsEmpty() && desc->IsComplete();
}

// Helpers local to this file.
namespace
{
    // FmtStr::Val::Value of a value node read as the dword retail loads ([node+4]).
    int NameValue(FmtStr::Val const* node)
    {
        return (int)node->value;
    }
} // namespace

// FUN_06f322a0.
bool __cdecl GetSecondNameValues(FmtStr const* /*First*/, FmtStr const* second, int* outA, int* outB)
{
    *outB = 1;
    *outA = 1;
    switch (second->m_MadLibID)
    {
    case 0x3f18:
    case 0x3f21:
    case 0x3f22:
    {
        FmtStr::Val const* node = second->m_Head->m_Next;
        *outA = NameValue(node);
        *outB = NameValue(node->m_Next);
        return true;
    }
    case 0x3f23:
    {
        FmtStr::Val const* node = second->m_Head;
        *outA = NameValue(node);
        *outB = NameValue(node->m_Next);
        return true;
    }
    case 0x3f1e:
        *outB = NameValue(second->m_Head->m_Next->m_Next->m_Next);
        return true;
    default:
        return false;
    }
}

// FUN_06f32320.
bool __cdecl GetSecondNameThirdValue(FmtStr const* /*First*/, FmtStr const* second, int* out)
{
    *out = 1;
    if (second->m_MadLibID != 0x3f1a && second->m_MadLibID != 0x3f1c)
        return false;
    *out = NameValue(second->m_Head->m_Next->m_Next);
    return true;
}

// FUN_06f32350.
bool __cdecl GetFirstNameValue(FmtStr const* first, FmtStr const* /*Second*/, int* out)
{
    *out = 1;
    switch (first->m_MadLibID)
    {
    case 0x3f17:
    case 0x3f19:
    case 0x3f1b:
    case 0x3f1d:
    case 0x3f20:
        *out = NameValue(first->m_Head->m_Next->m_Next);
        return true;
    case 0x3f24:
        *out = NameValue(first->m_Head->m_Next);
        return true;
    default:
        return false;
    }
}

// FUN_06f323c0.
bool __cdecl GetFirstNameLastValue(FmtStr const* first, FmtStr const* /*Second*/, int* out)
{
    *out = -1;
    switch (first->m_MadLibID)
    {
    case 0x3f17:
    case 0x3f19:
    case 0x3f1b:
    case 0x3f1d:
    case 0x3f20:
        *out = NameValue(first->m_Head->m_Next->m_Next->m_Next);
        return true;
    case 0x3f24:
        *out = NameValue(first->m_Head->m_Next->m_Next);
        return true;
    default:
        return false;
    }
}

// FUN_06f32420.
bool __cdecl RollNpcNameValue(FmtStr const* /*First*/, FmtStr const* /*Second*/, int* out)
{
    *out = RandomIndex(5) + 1;
    return false;
}

// FUN_06f31430.
MsnNpc::MsnNpc()
{
    affiliation = 0xFFFFFFFF;
    individualName = 0;
    npcShipArch.Clear();
    Field_0x0C.Clear();
    appearance.m_PartIDs[0] = 0;
    appearance.m_PartIDs[1] = 0;
    appearance.m_PartIDs[2] = 0;
    appearance.m_PartIDs[3] = 0;
    appearance.m_AccessoryCount = 0;
    voice = 0;
    nickname.Clear();
}

// FUN_06f31470.
bool __cdecl LoadMsnNpc(IDString* outNickname, MsnNpc* npc, INIReader* reader)
{
    npc->voice = 0;

    // A length + char[0x50] stack string in retail; the voice name is truncated to 0x4f.
    char voiceName[0x50];
    voiceName[0] = '\0';

    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            unsigned int id = CreateID(reader->GetValueString());
            outNickname->m_ID = id;
            npc->nickname.m_ID = id;
        }
        else if (reader->IsValue("space_costume"))
        {
            // FUN_06f31390 inlined without its result.
            npc->appearance.m_PartIDs[0] = pub::GF::GetBodyPart(reader->GetValueString(0), 1);
            npc->appearance.m_PartIDs[1] = pub::GF::GetBodyPart(reader->GetValueString(1), 0);
            for (unsigned int index = 2; !reader->IsValueEmpty(index); ++index)
            {
                npc->appearance.m_AccessoryIDs[npc->appearance.m_AccessoryCount] =
                    pub::GF::GetAccessory(reader->GetValueString(index));
                ++npc->appearance.m_AccessoryCount;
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
            pub::GetVoiceID(npc->voice, voiceName);
        }
        else if (reader->IsValue("npc_ship_arch"))
        {
            npc->npcShipArch.m_ID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("affiliation"))
        {
            pub::Reputation::GetReputationGroup(npc->affiliation, reader->GetValueString());
        }
        else if (reader->IsValue("individual_name"))
        {
            npc->individualName = reader->GetValueInt(0);
        }
    }

    return !outNickname->IsEmpty();
}
