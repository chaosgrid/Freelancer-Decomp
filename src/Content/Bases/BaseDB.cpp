// The mbases.ini loader and the base, bar character, bar offer and bar scene code declared in
// BaseDB.h.
//
// The GF_NPC record parsers (TU22, 06ed3d90..06ed4220) are in BaseNpcRecords.cpp.
//
// Retail: Content.dll, TU17 (06ea7750-06eb2670).

// 06ea7750-06ea7930: TU17's own 16 static-ID initializers (DAT_06fceec0..DAT_06fcee84),
// before the g_ContentBases initializer 06ea7950.
#include "Core/ContentStaticIds.h"

#include "Bases/BaseDB.h"
#include "Bases/BaseSupport.h"         // MissionOfferAcceptMsg, RefreshMissionVendorOffers
#include "Core/ContentInternal.h"     // OpenContentDataINI
#include "Core/ContentPlayerState.h"
#include "NPCs/FactionProps.h"        // GetFactionHostileGroups (TU48 FUN_06f50e10)
#include "Bases/GenericScripts.h"      // PickFidgetScript
#include "Bases/LootProps.h"           // CreateBarMissionOffer (TU35 FUN_06f041c0)
#include "RandomMissions/RandomMission.h"       // CRandomMissionLoader
#include "RandomMissions/RandomMissionGen.h"    // RoundRmMoney (TU44 FUN_06f35b50)
#include "Core/ContentRef.h"           // RefHandle (FUN_06f28e10)
#include "Bases/RtcScripts.h"          // CharacterEncounter (TU23)
#include "Universe/SystemInfo.h"          // FindSystemInfo
#include "common_iface.h"        // CharacterBehaviorDescription
#include "common_goods.h"        // CharacterDescription
#include "common_id.h"
#include "common_ini.h"
#include "server_pub.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace
{
    // DAT_06fcee70: static init / atexit thunks at the head of TU17.
    std::map<unsigned int, CContentBase> g_ContentBases;

    // FUN_06ea7f60 (values 1 and 2): clamp of a "misn" difficulty to [0, 100]
    // (DAT_06fb43d0 = 0.0, DAT_06fb43d4 = 100.0) in retail's x87 compare order: an
    // unordered value passes the low test and becomes 100 at the high one.
    float ClampMissionDifficulty(float value)
    {
        float low = (value < 0.0f) ? 0.0f : value;
        if (!(low < 100.0f))
            return 100.0f;
        return (value < 0.0f) ? 0.0f : value;
    }
}

// ---------------------------------------------------------------------------------------
// TU17 -- GF_NPC
// ---------------------------------------------------------------------------------------

// FUN_06ea7f60 (06ea7f60-06ea8360).
bool __cdecl LoadBaseNpc(IDString* outNickname, BaseNpc* npc, INIReader* reader,
                         unsigned int baseID)
{
    while (reader->ReadValue())
    {
        if (npc->m_Desc.ParseValue(reader, outNickname))
            continue;

        if (reader->IsValue("misn"))
        {
            BaseNpcMission mission;
            mission.type = reader->GetValueString(0);
            mission.minDifficulty = ClampMissionDifficulty(reader->GetValueFloat(1));
            mission.maxDifficulty = ClampMissionDifficulty(reader->GetValueFloat(2));
            npc->m_Missions.push_back(mission);
        }
        else if (reader->IsValue("bribe"))
        {
            BaseNpcBribe bribe;
            if (bribe.Parse(reader))
                npc->m_Bribes.push_back(bribe);
        }
        else if (reader->IsValue("know"))
        {
            BaseNpcKnow know;
            if (know.Parse(reader))
                npc->m_Knows.push_back(know);
        }
        else if (reader->IsValue("rumor") || reader->IsValue("rumor_type2"))
        {
            // 06ea82e9: the whole 0x2c record is zeroed first.
            BaseNpcRumor rumor;
            memset(&rumor, 0, sizeof(rumor));
            if (rumor.Parse(reader))
                npc->m_Rumors.push_back(rumor);
        }
        else if (reader->IsValue("room"))
        {
            unsigned int roomID = pub::GF::FindLocation(baseID, reader->GetValueString());
            npc->m_Rooms.push_back(roomID);
        }
    }

    if (outNickname->IsEmpty())
        return false;
    return npc->m_Desc.IsComplete();
}

// ---------------------------------------------------------------------------------------
// TU17 -- fixtures
// ---------------------------------------------------------------------------------------

// FUN_06eaa820 06eaabe9-06eaac12.
CBaseFixture::CBaseFixture()
    : m_Npc(nullptr), m_Placement(0)
{
    m_Fidget.length = 0;
    m_Fidget.data[0] = '\0';
    m_Role.length = 0;
    m_Role.data[0] = '\0';
}

// The copy inside the BaseRoom copy-construct FUN_06eb1ba0 (06eb1bf1-06eb1cae): an empty
// list, the inlined FUN_06f20230 (nothing to release), Other's pointers copied, AddRef each.
BaseFixtureList::BaseFixtureList(BaseFixtureList const& other)
    : m_Fixtures(other.m_Fixtures)
{
    for (std::list<CBaseFixture*>::iterator it = m_Fixtures.begin(); it != m_Fixtures.end(); ++it)
        (*it)->AddRef();
}

// FUN_06f20230 (ICF-shared with MissionDirectiveList::operator=; callers here: the
// vector<BaseRoom>::insert element assignment 06eb0716/06eb0798/06eb07ce and Unload
// 06eab291): Release every own element and erase them, then -- unless self-assigned --
// copy Other's pointers, then AddRef every element now held. A self-assignment therefore
// leaves the list empty, as in retail.
BaseFixtureList& BaseFixtureList::operator=(BaseFixtureList const& other)
{
    Clear();
    if (this != &other)
        m_Fixtures = other.m_Fixtures;
    for (std::list<CBaseFixture*>::iterator it = m_Fixtures.begin(); it != m_Fixtures.end(); ++it)
        (*it)->AddRef();
    return *this;
}

// FUN_06eacbf0: Release every element, then free the nodes.
BaseFixtureList::~BaseFixtureList()
{
    Clear();
}

void BaseFixtureList::Add(CBaseFixture* fixture)
{
    m_Fixtures.push_back(fixture);
    fixture->AddRef();
}

// FUN_06ed2a00.
void BaseFixtureList::Clear()
{
    for (std::list<CBaseFixture*>::iterator it = m_Fixtures.begin(); it != m_Fixtures.end(); ++it)
        (*it)->Release();
    m_Fixtures.clear();
}

// ---------------------------------------------------------------------------------------
// TU17 -- MBase
// ---------------------------------------------------------------------------------------

bool g_BaseMissionTypesInSinglePlayer = true;    // DAT_06fce379
bool g_BaseMissionTypesInMultiplayer = true;     // DAT_06fce378

// FUN_06ea8f80 (06ea8f80-06ea90de).
CContentBase::CContentBase(unsigned int const* inBaseID)
    : m_BaseID(*inBaseID)
{
}

// FUN_06eab350 (06eab350-06eab735).
void CContentBase::LoadFactions(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("local_faction"))
            pub::Reputation::GetReputationGroup(m_LocalFaction, reader->GetValueString());
        else if (reader->IsValue("diff"))
            m_Diff = reader->GetValueInt(0);
        else
            ReadCommINIData(*reader);                // vtbl[+8]
    }

    if (!reader->ReadHeader())
        return;
    do
    {
        if (reader->IsHeader("BaseFaction"))
        {
            BaseFaction faction;
            float weight = -1.0f;
            while (reader->ReadValue())
            {
                if (reader->IsValue("faction"))
                {
                    pub::Reputation::GetReputationGroup(faction.group, reader->GetValueString());
                }
                else if (reader->IsValue("weight"))
                {
                    weight = reader->GetValueFloat(0);
                }
                else if (reader->IsValue("mission_type"))
                {
                    BaseMissionType missionType;
                    missionType.type = "DestroyMission";
                    missionType.minDifficulty = reader->GetValueFloat(1);
                    missionType.maxDifficulty = reader->GetValueFloat(2);
                    float typeWeight = 1.0f;
                    if (!reader->IsValueEmpty(3))
                        typeWeight = reader->GetValueFloat(3);
                    bool enabled = pub::SinglePlayer() ? g_BaseMissionTypesInSinglePlayer
                                                        : g_BaseMissionTypesInMultiplayer;
                    if (enabled)
                    {
                        missionType.weight = typeWeight;
                        faction.missionTypes.push_back(missionType);
                    }
                }
                else if (reader->IsValue("npc"))
                {
                    // 06eab59f-06eab607: unique insert (find, push_back when absent).
                    unsigned int npcID = CreateID(reader->GetValueString());
                    std::vector<unsigned int>::iterator it = faction.npcs.begin();
                    for (; it != faction.npcs.end(); ++it)
                    {
                        if (*it == npcID)
                            break;
                    }
                    if (it == faction.npcs.end())
                        faction.npcs.push_back(npcID);
                }
            }
            // Retail inserts a temporary copy carrying Weight (FUN_06eaf080); the local's own
            // +0x24 is never written.
            BaseFaction element(faction);
            element.weight = weight;
            m_Factions.push_back(element);
        }
        else if (reader->IsHeader("mBase"))
        {
            return;
        }
    } while (reader->ReadHeader());
}

// FUN_06eaa820 (06eaa820-06eaaffb).
void CContentBase::Load(INIReader* reader)
{
    int previousCount = m_LoadCount;
    ++m_LoadCount;
    if (previousCount != 0)
        return;

    INIReader ownReader;
    INIReader* current = reader;
    if (current == nullptr)
    {
        // 06eaa87d-06eaa963: find this base's [MBase] in missions\mBases.ini; the next
        // read_header then starts on the section after its nickname line.
        unsigned int id = m_BaseID;
        current = &ownReader;
        if (OpenContentDataINI("missions\\mBases.ini", &ownReader))
        {
            char nickname[0x40];
            pub::GetBaseNickname(nickname, 0x40, id);
            bool found = false;
            while (!found && ownReader.ReadHeader())
            {
                if (!ownReader.IsHeader("MBase") || !ownReader.ReadValue())
                    continue;
                do
                {
                    if (ownReader.IsValue("nickname") &&
                        _stricmp(nickname, ownReader.GetValueString()) == 0)
                    {
                        found = true;
                        break;
                    }
                } while (ownReader.ReadValue());
            }
        }
    }

    while (current->ReadHeader())
    {
        if (current->IsHeader("MVendor"))
        {
            while (current->ReadValue())
            {
                if (current->IsValue("num_offers"))
                {
                    m_VendorOffersMin = current->GetValueInt(0);
                    m_VendorOffersMax = current->GetValueInt(1);
                }
            }
        }
        else if (current->IsHeader("GF_NPC"))
        {
            BaseNpc npc;
            IDString nickname;
            nickname.Clear();
            LoadBaseNpc(&nickname, &npc, current, m_BaseID);
            m_Npcs.insert(std::pair<unsigned int const, BaseNpc>(nickname.m_ID, npc));
        }
        else if (current->IsHeader("mRoom"))
        {
            BaseRoom room;
            while (current->ReadValue())
            {
                if (current->IsValue("nickname"))
                {
                    room.roomID = pub::GF::FindLocation(m_BaseID, current->GetValueString());
                }
                else if (current->IsValue("character_density"))
                {
                    room.characterDensity = current->GetValueInt(0);
                }
                else if (current->IsValue("fixture"))
                {
                    CBaseFixture* fixture = new CBaseFixture;
                    unsigned int npcID = CreateID(current->GetValueString(0));
                    std::map<unsigned int, BaseNpc>::iterator npcIt = m_Npcs.find(npcID);
                    if (npcIt != m_Npcs.end())
                    {
                        fixture->m_Npc = &npcIt->second;
                        if (pub::GF::GetCharacterPlacementByName(room.roomID,
                                current->GetValueString(1), fixture->m_Placement) == 0)
                        {
                            fixture->m_Fidget = current->GetValueString(2);
                            fixture->m_Role = current->GetValueString(3);
                            // 06eaacc7-06eaad2c: for the roles "trader", "shipdealer" and
                            // "equipment" retail computes Npc->Missions.size() (or the
                            // address of Npc->Bribes when it is empty) into a local that
                            // 06eaad43 overwrites before any read -- no effect.
                            room.fixtures.Add(fixture);
                        }
                    }
                    fixture->Release();
                }
            }
            if ((room.roomID & ID_VALUE_MASK) != 0)
                m_Rooms.push_back(room);
        }
        else if (current->IsHeader("mBase"))
        {
            break;
        }
    }

    // 06eaade1-06eaae41: every [BaseFaction] npc takes the faction as its affiliation.
    // Retail writes through the lower_bound result unconditionally (+0x4c of the node); a
    // miss lands at +0x4c of the map's head node -- a full 0xa8 node (FUN_06eb13d0, built by
    // FUN_06ea8f80 06ea906c) whose value storage is never constructed or read -- so the
    // write has no observable effect. std::map has no head-node value, so the port skips it.
    for (std::vector<BaseFaction>::iterator factionIt = m_Factions.begin();
         factionIt != m_Factions.end(); ++factionIt)
    {
        for (std::vector<unsigned int>::iterator npcID = factionIt->npcs.begin();
             npcID != factionIt->npcs.end(); ++npcID)
        {
            std::map<unsigned int, BaseNpc>::iterator npcIt = m_Npcs.find(*npcID);
            if (npcIt != m_Npcs.end())
                npcIt->second.m_Desc.m_Affiliation = factionIt->group;
        }
    }
}

// FUN_06eab1c0 (06eab1c0-06eab34f). Retail's VC6 erase(begin, end) per container is
// clear() here.
void CContentBase::Unload()
{
    if (--m_LoadCount != 0)
        return;
    m_RoomStates.clear();
    m_Rooms.clear();
    m_Npcs.clear();
}

// FUN_06eac110 (06eac110-06eac15b).
BaseRoomState* CContentBase::FindRoomState(unsigned int const* roomID)
{
    std::map<unsigned int, BaseRoomState>::iterator it = m_RoomStates.find(*roomID);
    if (it == m_RoomStates.end())
        return nullptr;
    return &it->second;
}

// FUN_06eac0c0 (06eac0c0-06eac103): lower_bound + exact key check.
CContentBase* FindContentBaseInfo(unsigned int const* baseID)
{
    std::map<unsigned int, CContentBase>::iterator it = g_ContentBases.find(*baseID);
    if (it == g_ContentBases.end())
        return nullptr;
    return &it->second;
}

// FUN_06eab770 (06eab770-06eab78d, RET 4).
BaseFaction* CContentBase::FindFaction(unsigned int group)
{
    for (std::vector<BaseFaction>::iterator it = m_Factions.begin(); it != m_Factions.end(); ++it)
    {
        if (it->group == group)
            return &*it;
    }
    return nullptr;
}

// FUN_06eab790 (06eab790-06eabb65).
void __cdecl BuildContentBases()
{
    unsigned int baseID = 0;
    while (pub::NextBaseID(baseID))
    {
        CContentBase base(&baseID);
        g_ContentBases.insert(std::pair<unsigned int const, CContentBase>(baseID, base));
    }

    INIReader reader;
    if (OpenContentDataINI("missions\\mBases.ini", &reader))
        reader.ReadHeader();
    while (!reader.IsEnd())
    {
        if (!reader.IsHeader("mBase"))
            break;
        reader.ReadValue();
        unsigned int id;
        if (pub::GetBaseID(id, reader.GetValueString()) == 0)
        {
            std::map<unsigned int, CContentBase>::iterator it = g_ContentBases.find(id);
            if (it != g_ContentBases.end())
            {
                it->second.LoadFactions(&reader);
                continue;
            }
        }
        reader.ReadHeader();
    }
}

// FUN_06eabf40 (06eabf40-06eac082).
void __cdecl LoadDynBaseInfo(INIReader* reader)
{
    g_ContentBases.clear();
    BuildContentBases();

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("DynBaseInfo") || !reader->ReadValue())
            continue;
        do
        {
            if (!reader->IsValue("nickname"))
                continue;

            // 06eac047-06eac06b: the base is looked up and the result discarded.
            unsigned int id;
            pub::GetBaseID(id, reader->GetValueString());
            g_ContentBases.find(id);
            break;
        } while (reader->ReadValue());
    }
}

// FUN_06eabe80 (06eabe80-06eabf38).
void __cdecl UnloadContentBases()
{
    g_ContentBases.clear();
}

// FUN_06eac090 (06eac090-06eac0b8): iterates the whole table with an empty body.
void __cdecl SaveContentBases(FILE* /*File*/)
{
    for (std::map<unsigned int, CContentBase>::iterator it = g_ContentBases.begin();
         it != g_ContentBases.end(); ++it)
    {
    }
}

// ---------------------------------------------------------------------------------------
// TU17 -- bar characters
// ---------------------------------------------------------------------------------------

int g_BarCharacterCount = 0;     // DAT_06fceec4
std::map<int, CContentBase*> g_BarSceneBases;    // DAT_06fcee5c

namespace
{
    // DAT_06fce2f8 (.data, 1): the next bar scene id, post-incremented by
    // CContentBase::CreateBarScene only.
    int g_BarSceneNextID = 1;

    // {kind, weight} of FUN_06ea8370's local choice vector (8 bytes, reserve 5).
    struct BarOfferChoice
    {
        int kind;
        float weight;
    };

    // {rumor, weight} of FUN_06ea8370 case 3 (8 bytes).
    struct BarRumorChoice
    {
        BaseNpcRumor const* rumor;
        float weight;
    };

    // FUN_06eace60 (also inlined at 06ea85a8). The weights are summed in x87 extended
    // precision (double here); only a sum equal to 0 returns end(). The pick is
    // float(rand() * 2^-15 (DAT_06fb4448) * float(sum)); the first element whose running sum
    // is >= the pick is taken, end() when none is.
    template <typename ChoiceType>
    typename std::vector<ChoiceType>::const_iterator PickWeighted(std::vector<ChoiceType> const& choices)
    {
        double sum = 0.0;
        for (typename std::vector<ChoiceType>::const_iterator it = choices.begin();
             it != choices.end(); ++it)
        {
            sum += it->weight;
        }
        float const sumF = (float)sum;
        if (sum == 0.0)
            return choices.end();

        float const pick = (float)((double)rand() *
                                              (double)(1.0f / 32768.0f) * sumF);
        double running = 0.0;
        for (typename std::vector<ChoiceType>::const_iterator it = choices.begin();
             it != choices.end(); ++it)
        {
            running += it->weight;
            if (pick <= running)
                return it;
        }
        return choices.end();
    }

    // The random-element idiom of FUN_06ea8370 (inlined three times): a vector of one is
    // taken without calling rand; otherwise index rand() * size / 0x8000.
    template <typename T>
    typename std::vector<T>::const_iterator PickRandom(std::vector<T> const& values)
    {
        if (values.empty())
            return values.end();
        int count = static_cast<int>(values.size());
        if (count - 1 == 0)
            return values.begin();
        return values.begin() + (rand() * count) / 0x8000;
    }

    // TU48 FUN_06f50ea0 (06f50ea0-06f50ec9, cdecl): Base minus the feeling of Reputation
    // towards Group; pub::Reputation::GetReputation (IAT 06fb35e8) leaves 0 on failure.
    // A TU48 function kept local to this file.
    float GetFeelingShortfall(int reputation, unsigned int group, float base)
    {
        float feeling = 0.0f;
        pub::Reputation::GetReputation(reputation, group, feeling);
        return base - feeling;
    }
}

// FUN_06eacd40 (06eacd40-06eacd47). CContentRefObject (ContentRef.h) is defined
// here, in the TU that holds the retail body.
unsigned int CContentRefObject::AddRef()
{
    ++m_ReferenceCount;
    return m_ReferenceCount;
}

// FUN_06eacd50 (06eacd50-06eacd66).
unsigned int CContentRefObject::Release()
{
    unsigned int count = --m_ReferenceCount;
    if (count == 0)
        delete this;
    return count;
}

void BarOffer::ReleaseObject()
{
    if ((m_Kind == BAR_OFFER_MISSION || m_Kind == BAR_OFFER_BRIBE) && object != nullptr)
        object->Release();
}

BarOffer::BarOffer(BarOffer const& other)
    : m_Kind(other.m_Kind), object(other.object)
{
    if ((m_Kind == BAR_OFFER_MISSION || m_Kind == BAR_OFFER_BRIBE) && object != nullptr)
        object->AddRef();
}

// FUN_06ea8cd0 (06ea8cd0-06ea8d39). No self-assignment test in retail.
BarOffer& BarOffer::operator=(BarOffer const& other)
{
    ReleaseObject();
    object = nullptr;
    m_Kind = BAR_OFFER_NONE;
    m_Kind = other.m_Kind;
    object = other.object;
    if ((m_Kind == BAR_OFFER_MISSION || m_Kind == BAR_OFFER_BRIBE) && object != nullptr)
        object->AddRef();
    return *this;
}

// 06ea874e-06ea8773 with FUN_06eb2060 (06eb2060-06eb20c3).
CBarMissionOffer::CBarMissionOffer(BarMissionOfferData const* inData)
{
    m_Data.loader = inData->loader;
    m_Data.mission = inData->mission;
    m_Data.type = inData->type.data;
}

// FUN_06ea7b90 (06ea7b90-06ea7bef).
CBarMissionOffer::~CBarMissionOffer()
{
    if (m_Data.loader != nullptr)
    {
        m_Data.loader->ReleaseMission(m_Data.mission);
        m_Data.loader->Release();
        m_Data.loader = nullptr;
    }
}

// FUN_06ea7c30 (06ea7c30-06ea7c78).
BarOffer::~BarOffer()
{
    ReleaseObject();
    object = nullptr;
    m_Kind = BAR_OFFER_NONE;
}

// FUN_06ea7bf0 (06ea7bf0-06ea7c28).
BarCharacterDesc::BarCharacterDesc()
{
    playerID = 0;
    appearance.m_PartIDs[0] = 0;
    appearance.m_PartIDs[1] = 0;
    appearance.m_PartIDs[2] = 0;
    appearance.m_PartIDs[3] = 0;
    appearance.m_AccessoryCount = 0;
    placement = -1;
    role.length = 0;
    role.data[0] = '\0';
    fidget.length = 0;
    fidget.data[0] = '\0';
    nickname.Clear();
}

// FUN_06ea9340 06ea9361-06ea93af.
BarCharacter::BarCharacter()
    : m_UseCount(1), m_Behavior(0xffffffff), m_CharacterID(0), m_RoomID(0), m_Affiliation(NO_AFFILIATION),
      m_Placement(-1), m_PlayerID(0), m_Gender(-1), m_Voice(0), m_TalkCount(0)
{
    m_Role.length = 0;
    m_Role.data[0] = '\0';
    m_Nickname.Clear();
    ++g_BarCharacterCount;
}

// FUN_06eb15b0 (the list node construct): member-wise; the copy counts like the ctor.
BarCharacter::BarCharacter(BarCharacter const& other)
    : m_UseCount(other.m_UseCount), m_Behavior(other.m_Behavior), Field_0x08(other.Field_0x08),
      m_CharacterID(other.m_CharacterID), m_RoomID(other.m_RoomID), m_Affiliation(other.m_Affiliation),
      m_Placement(other.m_Placement), m_Role(other.m_Role), m_PlayerID(other.m_PlayerID),
      m_Gender(other.m_Gender), m_Voice(other.m_Voice), m_Nickname(other.m_Nickname),
      m_TalkCount(other.m_TalkCount), m_Offer(other.m_Offer)
{
    ++g_BarCharacterCount;
}

// FUN_06ea7c80 (06ea7c80-06ea7cd8).
BarCharacter::~BarCharacter()
{
    --g_BarCharacterCount;
}

// FUN_06ea7d20 (06ea7d20-06ea7ed4).
void BarCharacter::Create(BarCharacterDesc const* desc)
{
    // The accessory slots past the count are not written in retail (stack garbage), zero
    // here.
    CharacterDescription character = {};
    character.roomID = desc->roomID;
    character.cost.m_PartIDs[0] = desc->appearance.m_PartIDs[0];
    character.cost.m_PartIDs[1] = desc->appearance.m_PartIDs[1];
    character.cost.m_PartIDs[2] = desc->appearance.m_PartIDs[2];
    character.cost.m_PartIDs[3] = desc->appearance.m_PartIDs[3];
    character.cost.m_AccessoryCount = desc->appearance.m_AccessoryCount;
    for (int index = 0; index < (int)desc->appearance.m_AccessoryCount; ++index)
        character.cost.m_AccessoryIDs[index] = desc->appearance.m_AccessoryIDs[index];
    character.factionID = 0xffffffff;
    character.behaviorID = 0xffffffff;

    pub::GF::GetCostumeSkeletonGender(character.cost, m_Gender);

    character.nameIDs = (unsigned int)desc->individualName;
    character.factionID = desc->affiliation;

    if (desc->fidget.length == 0)
    {
        // Retail puts the posture in the Desc argument's stack slot and ignores the call's
        // result: a failed lookup leaves the pointer bits.
        unsigned long posture = (unsigned long)reinterpret_cast<uintptr_t>(desc);
        pub::GF::GetCharacterPlacementPosture(desc->roomID, desc->placement, posture);
        character.script = PickFidgetScript(m_Gender, (int)posture);
    }
    else
    {
        character.script = desc->fidget.data;
    }

    character.behaviorID = 0xffffffff;
    if (desc->placement != -1)
        character.location = pub::GF::GetCharacterPlacementName(desc->roomID, desc->placement);
    else
        character.location = nullptr;
    character.voiceID = desc->voice;
    character.filter = desc->playerID;
    m_CharacterID = pub::GF::CharacterCreate(character);

    m_PlayerID = desc->playerID;
    m_Affiliation = desc->affiliation;
    m_RoomID = desc->roomID;
    m_Placement = desc->placement;
    m_Role = desc->role.data;
    m_Nickname = desc->nickname;
    m_Voice = desc->voice;
}

// FUN_06ea7ce0 (06ea7ce0-06ea7d11).
void BarCharacter::SetBehavior(unsigned long newBehavior)
{
    if (m_Behavior != 0xffffffff)
        pub::GF::CharacterBehaviorDestroy(&m_Behavior);
    pub::GF::CharacterSetBehavior(m_CharacterID, newBehavior);
    m_Behavior = newBehavior;
}

// FUN_06ea7ef0 (06ea7ef0-06ea7f59).
void BarCharacter::SetOffer(BarOffer const* newOffer)
{
    m_Offer = *newOffer;
}

// FUN_06ea8d50 (06ea8d50-06ea8f75, RET 8). Kind 3 (rumor) and 0 return true untouched.
bool BarOffer::Accept(CContentPlayerState* state, BarCharacter* character)
{
    switch (m_Kind)
    {
    case BAR_OFFER_KNOW:
    {
        // Retail reads the cash into the State argument slot; the compare is unsigned.
        int cash = (int)reinterpret_cast<intptr_t>(state);
        pub::Player::InspectCash(state->m_PlayerID, cash);
        if ((unsigned int)cash < (unsigned int)know->m_Price)
            return false;
        pub::Player::AdjustCash(state->m_PlayerID, -know->m_Price);
        state->AddRumor((unsigned int)know->m_InfoIDs);       // FUN_06f48db0
        return true;
    }

    case BAR_OFFER_MISSION:
    {
        // Retail builds a zeroed FmtStr local and never uses it.
        CBarMissionOffer* missionOffer = static_cast<CBarMissionOffer*>(object);
        BarMissionOfferData* data = &missionOffer->m_Data;
        FmtStr unused;
        FindContentPlayerState(state->m_PlayerID);                            // result unused
        if (state->GetGroupLiveMission() == 0)                               // FUN_06f487d0
        {
            unsigned int controller = pub::Controller::Create(
                "content.dll", data->type.data, data->mission, pub::Controller::ABOVE_NORMAL);
            state->JoinMissionAsGroup(controller, state->GetBaseRecord()->m_BaseID,
                                      &character->m_Nickname, false, 0);     // FUN_06f488b0
            MissionOfferAcceptMsg msg;
            msg.offerID = controller;
            msg.kind = pub::Controller::MISSION_OFFER_CONTROLLER;
            msg.accepted = true;
            msg.playerID = state->m_PlayerID;
            pub::Controller::_SendMessage(controller, pub::Controller::Message::MISSION_RESPONSE, &msg);
        }
        return true;
    }

    case BAR_OFFER_BRIBE:
    {
        // Retail reads the cash into the Character argument slot.
        CBarBribeOffer* bribe = static_cast<CBarBribeOffer*>(object);
        int cash = (int)reinterpret_cast<intptr_t>(character);
        pub::Player::InspectCash(state->m_PlayerID, cash);
        if ((unsigned int)cash < (unsigned int)bribe->m_Price)
            return false;
        pub::Player::AdjustCash(state->m_PlayerID, -bribe->m_Price);
        ApplyFactionReputationChange(state->GetReputation(), bribe->m_Discount, bribe->m_Group,
                                     true);                                // FUN_06f50c50
        RefreshMissionVendorOffers(state);                                  // FUN_06eb55c0
        return true;
    }

    default:
        return true;
    }
}

// FUN_06eac160 (06eac160-06eac18b).
bool BaseRoomState::HasLock(unsigned int playerID, int placement) const
{
    for (std::list<BarPlacementLock>::const_iterator it = m_Locks.begin(); it != m_Locks.end(); ++it)
    {
        if (it->playerID == playerID && it->placement == placement)
            return true;
    }
    return false;
}

// FUN_06eac190 (06eac190-06eac1bb).
bool BaseRoomState::HasCharacter(unsigned int playerID, int placement) const
{
    for (BarCharacterList::const_iterator it = m_Characters.begin(); it != m_Characters.end(); ++it)
    {
        if (it->m_PlayerID == playerID && it->m_Placement == placement)
            return true;
    }
    return false;
}

// FUN_06eac1c0 (06eac1c0-06eac23d).
void BaseRoomState::AddLock(unsigned int playerID, int placement)
{
    for (std::list<BarPlacementLock>::iterator it = m_Locks.begin(); it != m_Locks.end(); ++it)
    {
        if (it->playerID == playerID && it->placement == placement)
        {
            ++it->count;
            return;
        }
    }
    BarPlacementLock lock;
    lock.playerID = playerID;
    lock.placement = placement;
    lock.count = 1;
    m_Locks.push_back(lock);
}

// FUN_06eac240 (06eac240-06eac293).
bool BaseRoomState::FindCharacter(FixedString<32> const* role, unsigned int playerID,
                                   BarCharacterList::iterator* outCharacter)
{
    for (BarCharacterList::iterator it = m_Characters.begin(); it != m_Characters.end(); ++it)
    {
        if (_stricmp(role->data, it->m_Role.data) == 0 && playerID == it->m_PlayerID)
        {
            *outCharacter = it;
            return true;
        }
    }
    return false;
}

// FUN_06eac2a0 (06eac2a0-06eac2bd).
int BaseRoomState::CountCharacters(unsigned int playerID) const
{
    int count = 0;
    for (BarCharacterList::const_iterator it = m_Characters.begin(); it != m_Characters.end(); ++it)
    {
        if (it->m_PlayerID == playerID)
            ++count;
    }
    return count;
}

// FUN_06ea9340 (06ea9340-06ea94b4).
BarCharacterList::iterator CContentBase::AddBarCharacter(BarCharacterDesc const* desc)
{
    BarCharacter character;
    character.Create(desc);                                             // FUN_06ea7d20
    std::map<unsigned int, BaseRoomState>::iterator state =
        m_RoomStates.insert(std::pair<unsigned int const, BaseRoomState>(desc->roomID,
                                                                        BaseRoomState())).first;
    state->second.m_Characters.push_front(character);
    return state->second.m_Characters.begin();
}

// FUN_06ea94c0 (06ea94c0-06ea95d9).
void CContentBase::RemoveBarCharacter(int /*Unused*/, BarCharacterList::iterator character,
                                      std::vector<RTCScriptRole> const* keepRoles)
{
    if (--character->m_UseCount != 0)
        return;

    if (keepRoles != nullptr)
    {
        // Case-sensitive (inline strcmp in retail).
        for (std::vector<RTCScriptRole>::const_iterator keep = keepRoles->begin();
             keep != keepRoles->end(); ++keep)
        {
            if (strcmp(keep->role.data, character->m_Role.data) == 0)
                return;
        }
    }

    // Retail does not test the find.
    BaseRoomState& state = m_RoomStates.find(character->m_RoomID)->second;
    if (character->m_Offer.m_Kind != BAR_OFFER_NONE)
    {
        if (character->m_Behavior != 0xffffffff)
            pub::GF::CharacterBehaviorDestroy(&character->m_Behavior);
        pub::GF::CharacterSetBehavior(character->m_CharacterID, 0xffffffff);
        character->m_Behavior = 0xffffffff;
    }
    unsigned int characterID = character->m_CharacterID;
    pub::GF::CharacterDestroy(&characterID);
    state.m_Characters.erase(character);
}

// FUN_06eac2f0 (06eac2f0-06eac4ca).
void BarScene::Release(std::vector<RTCScriptRole> const* keepRoles)
{
    bool keepFirst = false;
    if (keepRoles != nullptr && keepRoles->begin() != keepRoles->end())
    {
        // Retail dereferences Characters' begin without an empty test; the compare is a
        // case-sensitive inline strcmp.
        BarCharacterList::iterator first = *m_Characters.begin();
        for (std::vector<RTCScriptRole>::const_iterator keep = keepRoles->begin();
             keep != keepRoles->end(); ++keep)
        {
            if (strcmp(first->m_Role.data, keep->role.data) == 0)
            {
                keepFirst = true;
                break;
            }
        }
    }

    // The first character loses the scene's behavior.
    if (m_Characters.begin() != m_Characters.end() && !keepFirst)
    {
        BarCharacter& first = **m_Characters.begin();
        if (first.m_Behavior != 0xffffffff)
            pub::GF::CharacterBehaviorDestroy(&first.m_Behavior);
        pub::GF::CharacterSetBehavior(first.m_CharacterID, 0xffffffff);
        first.m_Behavior = 0xffffffff;
    }

    for (std::vector<BarCharacterList::iterator>::iterator it = m_Characters.begin();
         it != m_Characters.end(); ++it)
        m_Base->RemoveBarCharacter(m_SceneID, *it, keepRoles);
    m_Characters.clear();

    // A missing room gives null, which the lock loop below dereferences without a test
    // (as retail).
    std::map<unsigned int, BaseRoomState>::iterator room = m_Base->m_RoomStates.find(m_RoomID);
    BaseRoomState* state = room != m_Base->m_RoomStates.end() ? &room->second : nullptr;

    for (std::vector<int>::iterator placement = m_Placements.begin();
         placement != m_Placements.end(); ++placement)
    {
        for (std::list<BarPlacementLock>::iterator lock = state->m_Locks.begin();
             lock != state->m_Locks.end(); ++lock)
        {
            if (lock->playerID == m_PlayerID && lock->placement == *placement)
            {
                if (--lock->count == 0)
                    state->m_Locks.erase(lock);
                break;
            }
        }
    }
    m_Placements.clear();
}

// FUN_06ea9640 (06ea9640-06ea9f35).
int CContentBase::CreateBarScene(CharacterEncounter const* script, unsigned int playerID,
                                 unsigned int controllerID)
{
    int const sceneID = g_BarSceneNextID++;                                  // DAT_06fce2f8

    BarScene scene;
    scene.m_Base = this;
    scene.m_SceneID = sceneID;
    scene.m_PlayerID = playerID;
    scene.m_RoomID = script->m_LocationID;
    g_BarSceneBases.insert(std::pair<int const, CContentBase*>(sceneID, this));

    CharacterBehaviorDescription behavior;                                  // FUN_06eac990
    behavior.autoplay = (unsigned char)script->m_Autoplay;
    behavior.locationID = (int)script->m_LocationID;
    behavior.rtcID = script->m_SequenceID;
    behavior.genericScript = 0;
    behavior.bindSingleCharacter = 0;
    behavior.applySpatial = 1;

    // greet..offer (1, 0, 2, 3) paired with 0, then decision 1, accept 2, decline 3 --
    // seven inlined copies of FUN_06f01ab0 in retail.
    AppendBehaviorText(&behavior, script->FindActionText(ENCOUNTER_ACTION_WALKUP), 0);            // FUN_06ed4470
    AppendBehaviorText(&behavior, script->FindActionText(ENCOUNTER_ACTION_GREET), 0);
    AppendBehaviorText(&behavior, script->FindActionText(ENCOUNTER_ACTION_ACTION), 0);
    AppendBehaviorText(&behavior, script->FindActionText(ENCOUNTER_ACTION_OFFER), 0);
    AppendBehaviorText(&behavior, script->FindActionText(ENCOUNTER_ACTION_DECISION), 1);
    AppendBehaviorText(&behavior, script->FindActionText(ENCOUNTER_ACTION_ACCEPT), 2);
    AppendBehaviorText(&behavior, script->FindActionText(ENCOUNTER_ACTION_DECLINE), 3);

    behavior.startRoomLocationID = script->m_StartRoomLocationID;
    behavior.idArrayCount = 0;
    behavior.relocateLocationID = script->m_RelocateLocationID;
    behavior.nameFmtStr.BeginMadLib((unsigned int)script->m_MissionTextID);
    behavior.nameFmtStr.EndMadLib();
    // Only the offer text pointer is tested.
    behavior.dialogType = script->FindActionText(ENCOUNTER_ACTION_OFFER) != nullptr ? DIALOG_MISSION : DIALOG_STORY;
    behavior.filter = playerID;
    behavior.offerID = controllerID;
    behavior.offerKind = pub::Controller::MISSION_OFFER_CONTROLLER;

    BaseRoomState* roomState =
        &m_RoomStates.insert(std::pair<unsigned int const, BaseRoomState>(script->m_LocationID,
                                                                         BaseRoomState()))
             .first->second;

    scene.m_Placements.reserve(script->m_ReservedSpots.size());
    for (std::vector<int>::const_iterator spot = script->m_ReservedSpots.begin();
         spot != script->m_ReservedSpots.end(); ++spot)
    {
        roomState->AddLock(playerID, *spot);                                // FUN_06eac1c0
        scene.m_Placements.push_back(*spot);                                  // FUN_06eb5770
    }

    int const roleCount = (int)script->m_Roles.size();
    for (int index = roleCount - 1; index >= 0; --index)
    {
        RTCScriptRole const* role = &script->m_Roles[index];
        BarCharacterList::iterator character;
        bool found = false;
        // FindCharacter is inlined in retail.
        if (role->role.length != 0)
            found = roomState->FindCharacter(&role->role, playerID, &character);

        if (found)
        {
            ++character->m_UseCount;
            behavior.stringArray[index] = character->m_Role.data;
            behavior.idArray[index] = character->m_CharacterID;
        }
        else
        {
            // The description from the role's specific NPC record.
            BarCharacterDesc desc;                                         // FUN_06ea7bf0 inlined
            NpcCharacterDesc const* npc = role->character;
            desc.playerID = playerID;
            desc.individualName = npc->m_IndividualName;
            desc.affiliation = npc->m_Affiliation;
            desc.appearance.m_PartIDs[0] = npc->m_Appearance.m_PartIDs[0];
            desc.appearance.m_PartIDs[1] = npc->m_Appearance.m_PartIDs[1];
            desc.appearance.m_PartIDs[2] = npc->m_Appearance.m_PartIDs[2];
            desc.appearance.m_PartIDs[3] = npc->m_Appearance.m_PartIDs[3];
            desc.appearance.m_AccessoryCount = npc->m_Appearance.m_AccessoryCount;
            for (int accessory = 0;
                 accessory < (int)desc.appearance.m_AccessoryCount; ++accessory)
            {
                desc.appearance.m_AccessoryIDs[accessory] = npc->m_Appearance.m_AccessoryIDs[accessory];
            }
            desc.roomID = script->m_LocationID;
            desc.voice = npc->m_Voice;
            desc.placement = role->spot;
            desc.role = role->role.data;                                    // FUN_06ead6c0
            desc.fidget = role->fidget.c_str();                             // FUN_06ead640

            // AddBarCharacter (FUN_06ea9340) inlined, via operator[] here.
            BarCharacter newCharacter;
            newCharacter.Create(&desc);                                     // FUN_06ea7d20
            behavior.stringArray[index] = role->role.data;
            behavior.idArray[index] = newCharacter.m_CharacterID;
            BaseRoomState& state = m_RoomStates[script->m_LocationID];
            state.m_Characters.push_front(newCharacter);
            character = state.m_Characters.begin();
        }

        ++behavior.idArrayCount;
        if (index == 0)
        {
            // The scene's behavior goes to the first role's character, whose offer is
            // dropped.
            unsigned long const handle = pub::GF::CharacterBehaviorCreate(behavior);
            character->m_Offer = BarOffer();
            character->SetBehavior(handle);                                 // FUN_06ea7ce0 inlined
        }
        else if (character->m_Offer.m_Kind == BAR_OFFER_NONE)
        {
            character->SetBehavior(0xffffffff);                             // FUN_06ea7ce0 inlined
        }
        scene.m_Characters.insert(scene.m_Characters.begin(), character);
    }

    m_BarScenes.push_back(scene);
    return sceneID;
}

// FUN_06ea9fc0 (06ea9fc0-06eaa0e7).
void CContentBase::RemoveBarScene(int sceneID, std::vector<RTCScriptRole> const* keepRoles)
{
    for (std::list<BarScene>::iterator scene = m_BarScenes.begin(); scene != m_BarScenes.end();
         ++scene)
    {
        if (scene->m_SceneID == sceneID)
        {
            scene->Release(keepRoles);          // FUN_06eac2f0
            m_BarScenes.erase(scene);
            break;
        }
    }
    g_BarSceneBases.erase(sceneID);
}

// FUN_06ea95e0 (06ea95e0-06ea9639).
bool CContentBase::FindBarCharacter(BarCharacterList::iterator* outCharacter,
                                    BaseRoomState** outRoomState, unsigned int characterID)
{
    for (std::map<unsigned int, BaseRoomState>::iterator state = m_RoomStates.begin();
         state != m_RoomStates.end(); ++state)
    {
        for (BarCharacterList::iterator it = state->second.m_Characters.begin();
             it != state->second.m_Characters.end(); ++it)
        {
            if (it->m_CharacterID == characterID)
            {
                *outCharacter = it;
                *outRoomState = &state->second;
                return true;
            }
        }
    }
    return false;
}

// FUN_06ea9310 (06ea9310-06ea9339).
CSystemInfo* CContentBase::GetSystemInfo() const
{
    unsigned int systemID;
    if (pub::GetSystem(systemID, m_BaseID) != 0)
        return nullptr;
    return FindSystemInfo(&systemID);
}

namespace
{
    // FUN_06eac4d0's local enumerator (vtable slot 0 LAB_06eac560, RET 4): {+4 base,
    // +8 &ids name, +0xc &position, +0x10 &nickname id}.
    struct CBaseDockObjectFinder : public pub::System::CSysObjEnumerator
    {
        unsigned int m_BaseID = 0;
        int* m_OutIDsName = nullptr;
        Vector* m_OutPosition = nullptr;
        unsigned int* m_OutNickname = nullptr;

        // LAB_06eac560: dock_with (+0x58) != base -> go on; else
        // nickname id (pub::GetNicknameId of the record's name), ids name (+0x30),
        // position (+0x20), stop.
        bool OnObject(pub::System::SysObj const* object) override
        {
            if (object->dockWith != m_BaseID)
                return true;
            *m_OutNickname = pub::GetNicknameID(object->nickname);
            *m_OutIDsName = object->idsName;
            *m_OutPosition = object->pos;
            return false;
        }
    };
}

// FUN_06eac4d0 (06eac4d0-06eac54e).
unsigned int CContentBase::FindDockObject(Vector* outPosition) const
{
    unsigned int nickname = 0;
    int idsName = 0;
    CBaseDockObjectFinder finder;
    finder.m_BaseID = m_BaseID;
    finder.m_OutIDsName = &idsName;
    finder.m_OutPosition = outPosition;
    finder.m_OutNickname = &nickname;

    // A failed lookup gives a null m_SystemInfo whose +0x48 is read anyway (retail does not
    // test it).
    unsigned int systemID;
    CSystemInfo* system = nullptr;
    if (pub::GetSystem(systemID, m_BaseID) == 0)
        system = FindSystemInfo(&systemID);
    pub::System::EnumerateObjects(system->m_SystemID, finder);
    return nickname;
}

// FUN_06eac2c0 (06eac2c0-06eac2e7).
int CContentBase::GetRoomDensity(unsigned int roomID) const
{
    for (std::vector<BaseRoom>::const_iterator it = m_Rooms.begin(); it != m_Rooms.end(); ++it)
    {
        if (it->roomID == roomID)
            return it->characterDensity;
    }
    return 0;
}

// FUN_06eaa0f0 (06eaa0f0-06eaa24c, RET 4). The count local is unset in retail when the
// first Market call fails; the port starts it at 0.
void CContentBase::GetCommoditiesForSale(std::vector<BaseCommodity>* out) const
{
    int count = 0;
    pub::Market::GetNumCommoditiesForSale(m_BaseID, &count);
    if (count == 0)
    {
        out->clear();
        return;
    }
    std::vector<unsigned int> goods((size_t)count);
    pub::Market::GetCommoditiesForSale(m_BaseID, goods.data(), &count);
    if (out->capacity() < (size_t)count)
        out->reserve((size_t)count);
    for (int index = 0; index < count; ++index)
    {
        BaseCommodity const entry = {goods[index], 1};
        out->insert(out->end(), 1, entry);
    }
}

// FUN_06eaa250 (06eaa250-06eaa3cd, RET 4): as GetCommoditiesForSale over the goods in
// demand; the second dword is pub::Market::GetMinInventory(BaseId, good) (its out local is
// unset in retail on a failure; the port starts it at 0).
void CContentBase::GetCommoditiesInDemand(std::vector<BaseCommodity>* out) const
{
    int count = 0;
    pub::Market::GetNumCommoditiesInDemand(m_BaseID, &count);
    if (count == 0)
    {
        out->clear();
        return;
    }
    std::vector<unsigned int> goods((size_t)count);
    pub::Market::GetCommoditiesInDemand(m_BaseID, goods.data(), &count);
    if (out->capacity() < (size_t)count)
        out->reserve((size_t)count);
    for (int index = 0; index < count; ++index)
    {
        int minInventory = 0;
        pub::Market::GetMinInventory(m_BaseID, goods[index], minInventory);
        BaseCommodity const entry = {goods[index], (unsigned int)minInventory};
        out->insert(out->end(), 1, entry);
    }
}

// FUN_06eaa3e0 (06eaa3e0-06eaa77f).
void CContentBase::OnPlayerEnter(unsigned int playerID)
{
    for (std::vector<BaseRoom>::iterator room = m_Rooms.begin(); room != m_Rooms.end(); ++room)
    {
        std::list<CBaseFixture*>& fixtures = room->fixtures.m_Fixtures;
        for (std::list<CBaseFixture*>::iterator node = fixtures.begin(); node != fixtures.end();
             ++node)
        {
            // A counted local reference (FUN_06f28e10), released at the end of the iteration.
            RefHandle<CBaseFixture> fixture;
            fixture = *node;
            if (fixture != nullptr)
                fixture->AddRef();

            bool skip = false;
            std::map<unsigned int, BaseRoomState>::iterator stateIt =
                m_RoomStates.find(room->roomID);
            if (stateIt != m_RoomStates.end())
            {
                BaseRoomState& state = stateIt->second;
                if (state.HasLock(playerID, fixture->m_Placement))
                {
                    skip = true;
                }
                else
                {
                    // The player's character in this role is reused: one more use, one more
                    // visit reference.
                    for (BarCharacterList::iterator it = state.m_Characters.begin();
                         it != state.m_Characters.end(); ++it)
                    {
                        if (_stricmp(fixture->m_Role.data, it->m_Role.data) != 0 ||
                            playerID != it->m_PlayerID)
                            continue;

                        ++it->m_UseCount;
                        state.m_CharacterRefs.push_back(it);
                        skip = true;
                        break;
                    }
                }
            }

            if (skip)
                continue;

            BaseNpc const* npc = fixture->m_Npc;
            BarCharacterDesc desc;
            desc.playerID = playerID;
            desc.affiliation = npc->m_Desc.m_Affiliation;
            desc.individualName = npc->m_Desc.m_IndividualName;
            desc.appearance.m_PartIDs[0] = npc->m_Desc.m_Appearance.m_PartIDs[0];
            desc.appearance.m_PartIDs[1] = npc->m_Desc.m_Appearance.m_PartIDs[1];
            desc.appearance.m_PartIDs[2] = npc->m_Desc.m_Appearance.m_PartIDs[2];
            desc.appearance.m_PartIDs[3] = npc->m_Desc.m_Appearance.m_PartIDs[3];
            desc.appearance.m_AccessoryCount = npc->m_Desc.m_Appearance.m_AccessoryCount;
            for (int index = 0; index < (int)desc.appearance.m_AccessoryCount;
                 ++index)
            {
                desc.appearance.m_AccessoryIDs[index] = npc->m_Desc.m_Appearance.m_AccessoryIDs[index];
            }
            desc.voice = npc->m_Desc.m_Voice;
            desc.roomID = room->roomID;
            desc.placement = fixture->m_Placement;
            desc.role = fixture->m_Role.data;
            desc.fidget = fixture->m_Fidget.data;
            desc.nickname = npc->m_Desc.m_Nickname;

            BarCharacterList::iterator character = AddBarCharacter(&desc);   // FUN_06ea9340
            // Retail does not test this find (AddBarCharacter has just created the state).
            m_RoomStates.find(room->roomID)->second.m_CharacterRefs.push_back(character);

            BarOffer offer;
            npc->ChooseOffer(&offer, FindContentPlayerState(playerID));    // FUN_06ea8370
            character->m_Offer = offer;                                       // FUN_06ea8cd0
            StartBarCharacterScript(character);                             // FUN_06f00b60
            // The handle releases the fixture here.
        }
    }
}

// FUN_06eaa790 (06eaa790-06eaa814).
void CContentBase::OnPlayerExit(unsigned int playerID)
{
    for (std::map<unsigned int, BaseRoomState>::iterator state = m_RoomStates.begin();
         state != m_RoomStates.end(); ++state)
    {
        std::list<BarCharacterList::iterator>& refs = state->second.m_CharacterRefs;
        std::list<BarCharacterList::iterator>::iterator ref = refs.begin();
        while (ref != refs.end())
        {
            if ((*ref)->m_PlayerID == playerID)
            {
                RemoveBarCharacter(-1, *ref, nullptr);                          // FUN_06ea94c0
                ref = refs.erase(ref);
            }
            else
            {
                ++ref;
            }
        }
    }
}

// FUN_06ea8370 (06ea8370-06ea8ca9).
void BaseNpc::ChooseOffer(BarOffer* out, CContentPlayerState* player) const
{
    out->m_Kind = BAR_OFFER_NONE;
    std::vector<BarOfferChoice> choices;
    choices.reserve(5);

    // A mission when the game mode allows mission_type (the MP flag is tested outside
    // single player, the SP flag inside it).
    bool missionsEnabled;
    if (!pub::SinglePlayer() && g_BaseMissionTypesInMultiplayer)
        missionsEnabled = true;
    else
        missionsEnabled = pub::SinglePlayer() && g_BaseMissionTypesInSinglePlayer;
    if (missionsEnabled && !m_Missions.empty())
    {
        BarOfferChoice choice;
        choice.kind = BAR_OFFER_MISSION;
        choice.weight = 30.0f;
        choices.push_back(choice);
    }

    float feeling = 0.0f;
    int reputation = player->GetReputation();
    pub::Reputation::GetReputation(reputation, m_Desc.m_Affiliation, feeling);

    for (std::vector<BaseNpcBribe>::const_iterator it = m_Bribes.begin(); it != m_Bribes.end(); ++it)
    {
        if (!it->IsOffered(player))
            continue;

        BarOfferChoice choice;
        choice.kind = BAR_OFFER_BRIBE;
        choice.weight = 20.0f;
        choices.push_back(choice);
        break;
    }

    for (std::vector<BaseNpcKnow>::const_iterator it = m_Knows.begin(); it != m_Knows.end(); ++it)
    {
        if (!it->IsOffered(player, feeling))
            continue;

        BarOfferChoice choice;
        choice.kind = BAR_OFFER_KNOW;
        choice.weight = 15.0f;
        choices.push_back(choice);
        break;
    }

    unsigned int bestRumor = 0;
    for (std::vector<BaseNpcRumor>::const_iterator it = m_Rumors.begin(); it != m_Rumors.end(); ++it)
    {
        unsigned int weight = (unsigned int)it->GetWeight(player, feeling);
        if (weight > bestRumor)
            bestRumor = weight;
    }
    if (bestRumor != 0)
    {
        BarOfferChoice choice;
        choice.kind = BAR_OFFER_RUMOR;
        choice.weight = (float)(int)bestRumor;
        choices.insert(choices.end(), 1, choice);                  // FUN_06f96770
    }

    if (choices.empty())
        return;

    // The weights are all positive and the pick is below their sum, so an element is always
    // found; retail would read *end() otherwise.
    std::vector<BarOfferChoice>::const_iterator chosen = PickWeighted(choices);
    if (chosen == choices.end())
        return;

    switch (chosen->kind)
    {
    case BAR_OFFER_MISSION:
    {
        std::vector<BaseNpcMission>::const_iterator mission = PickRandom(m_Missions);
        unsigned int playerID = player->m_PlayerID;
        // The original leaves this unset when the query fails; here it starts at 0 (no offer).
        unsigned int shipID = 0;
        pub::Player::GetShipID(playerID, shipID);
        if (mission == m_Missions.end() || shipID == 0)
            break;

        BarMissionOfferData offerData;
        if (CreateBarMissionOffer(&*mission, player, player->GetBaseRecord()->m_BaseID,
                                  m_Desc.m_Affiliation, &offerData))                 // FUN_06f041c0
        {
            out->m_Kind = BAR_OFFER_MISSION;
            out->object = new CBarMissionOffer(&offerData);
        }
        else
        {
            // Retail does not test the loader (FUN_06f4d220 stores 0 only when new fails).
            offerData.loader->ReleaseMission(offerData.mission);
            offerData.loader->Release();
        }
        break;
    }
    case BAR_OFFER_BRIBE:
    {
        // A random offered bribe of a local copy (not offered ones are erased and the pick
        // repeats).
        std::vector<BaseNpcBribe> candidates(m_Bribes);
        std::vector<BaseNpcBribe>::const_iterator pick = PickRandom(candidates);
        while (!pick->IsOffered(player))
        {
            candidates.erase(candidates.begin() + (pick - candidates.cbegin()));
            pick = PickRandom(candidates);
        }

        CBarBribeOffer* bribe = new CBarBribeOffer;
        out->object = bribe;
        bribe->m_Discount = GetFeelingShortfall(player->GetReputation(), pick->m_Group, 0.6f);
        // 10.0 = DAT_06fb4438.
        double const cost = (double)(unsigned int)pick->m_Cost;
        bribe->m_Price = (int)(cost * bribe->m_Discount * 10.0);
        bribe->m_Price = (int)RoundRmMoney((unsigned int)bribe->m_Price); // FUN_06f35b50
        bribe->m_Group = pick->m_Group;
        bribe->m_TextIDs = pick->m_TextIDs;
        GetFactionHostileGroups(bribe->m_Group, bribe->m_IDs, 3);
        out->m_Kind = BAR_OFFER_BRIBE;
        break;
    }
    case BAR_OFFER_KNOW:
    {
        // The same repeat-until-offered pick over a copy of Knows, then the first element of
        // Knows bitwise equal to it.
        std::vector<BaseNpcKnow> candidates(m_Knows);
        std::vector<BaseNpcKnow>::const_iterator pick = PickRandom(candidates);
        while (!pick->IsOffered(player, feeling))
        {
            candidates.erase(candidates.begin() + (pick - candidates.cbegin()));
            pick = PickRandom(candidates);
        }
        std::vector<BaseNpcKnow>::const_iterator match = m_Knows.begin();
        for (; match != m_Knows.end(); ++match)
        {
            if (memcmp(&*match, &*pick, sizeof(BaseNpcKnow)) == 0)
                break;
        }
        // The scan's pointer as is (end() when nothing matched; the pick is a copy of a
        // Knows element, so a match always exists).
        out->know = m_Knows.data() + (match - m_Knows.begin());
        out->m_Kind = BAR_OFFER_KNOW;
        break;
    }
    case BAR_OFFER_RUMOR:
    {
        std::vector<BarRumorChoice> rumorChoices;
        rumorChoices.reserve(m_Rumors.size());                         // FUN_06ef7860
        for (std::vector<BaseNpcRumor>::const_iterator it = m_Rumors.begin(); it != m_Rumors.end();
             ++it)
        {
            int weight = it->GetWeight(player, feeling);
            if (weight == 0)
                continue;

            BarRumorChoice choice;
            choice.rumor = &*it;
            choice.weight = (float)(double)(unsigned int)weight;
            rumorChoices.insert(rumorChoices.end(), choice);    // FUN_06f537a0
        }
        std::vector<BarRumorChoice>::const_iterator rumor = PickWeighted(rumorChoices);
        out->rumor = (rumor != rumorChoices.end()) ? rumor->rumor : nullptr;
        out->m_Kind = BAR_OFFER_RUMOR;
        break;
    }
    default:
        break;
    }
}
