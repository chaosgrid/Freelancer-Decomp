// The mbases.ini loader and the base code declared in BaseDB.h.
//
// The GF_NPC record parsers are in BaseNpcRecords.cpp, the bar characters, bar offers and
// bar scenes in BarCharacters.cpp.
//
// Retail: Content.dll.

// First, so that the static IDs are initialised before g_ContentBases.
#include "Core/StaticIDs.h"

#include "BaseDB.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "GenericScripts.h"
#include "Core/ContentRef.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "DACOM/DACOM.h"

#include <cstring>
#include <utility>

// Helpers local to this file.
namespace
{
    // The source name of the error lines.
    char const BASE_DB_SOURCE[] = "BaseDB.cpp";

    // The base table, keyed by base id.
    std::map<unsigned int, CContentBase> g_ContentBases;

    // Clamp of a "misn" difficulty (values 1 and 2) to [0, 100] in the original's x87
    // compare order: an unordered value passes the low test and becomes 100 at the high one.
    float ClampMissionDifficulty(float value)
    {
        float low = (value < 0.0f) ? 0.0f : value;
        if (!(low < 100.0f))
            return 100.0f;
        return (value < 0.0f) ? 0.0f : value;
    }
} // namespace

// ---------------------------------------------------------------------------------------
// GF_NPC
// ---------------------------------------------------------------------------------------

// Retail: 0x06ea7f60
bool __cdecl LoadBaseNpc(IDString* outNickname, BaseNpc* npc, INIReader* reader,
                         unsigned int baseID)
{
    while (reader->ReadValue())
    {
        if (npc->Desc.ParseValue(reader, outNickname))
            continue;

        if (reader->IsValue("misn"))
        {
            BaseNpcMission mission;
            mission.Type = reader->GetValueString(0);
            mission.MinDifficulty = ClampMissionDifficulty(reader->GetValueFloat(1));
            mission.MaxDifficulty = ClampMissionDifficulty(reader->GetValueFloat(2));
            npc->Missions.push_back(mission);
        }
        else if (reader->IsValue("bribe"))
        {
            BaseNpcBribe bribe;
            if (bribe.Parse(reader))
                npc->Bribes.push_back(bribe);
        }
        else if (reader->IsValue("know"))
        {
            BaseNpcKnow know;
            if (know.Parse(reader))
                npc->Knows.push_back(know);
        }
        else if (reader->IsValue("rumor") || reader->IsValue("rumor_type2"))
        {
            // The whole record is zeroed first.
            BaseNpcRumor rumor;
            memset(&rumor, 0, sizeof(rumor));
            if (rumor.Parse(reader))
                npc->Rumors.push_back(rumor);
        }
        else if (reader->IsValue("room"))
        {
            unsigned int roomID = pub::GF::FindLocation(baseID, reader->GetValueString());
            npc->Rooms.push_back(roomID);
        }
    }

    if (outNickname->IsEmpty())
        return false;
    return npc->Desc.IsComplete();
}

// ---------------------------------------------------------------------------------------
// Fixtures
// ---------------------------------------------------------------------------------------

CBaseFixture::CBaseFixture()
    : Npc(nullptr), Placement(0)
{
    Fidget.Clear();
    Role.Clear();
}

// The copy inside the BaseRoom copy: other's pointers copied, AddRef each.
BaseFixtureList::BaseFixtureList(BaseFixtureList const& other)
    : Fixtures(other.Fixtures)
{
    for (std::list<CBaseFixture*>::iterator it = Fixtures.begin(); it != Fixtures.end(); ++it)
        (*it)->AddRef();
}

// Release every own element and erase them, then -- unless self-assigned -- copy other's
// pointers, then AddRef every element now held. A self-assignment therefore leaves the
// list empty, as in the original.
// Retail: 0x06f20230
BaseFixtureList& BaseFixtureList::operator=(BaseFixtureList const& other)
{
    Clear();
    if (this != &other)
        Fixtures = other.Fixtures;
    for (std::list<CBaseFixture*>::iterator it = Fixtures.begin(); it != Fixtures.end(); ++it)
        (*it)->AddRef();
    return *this;
}

// Release every element, then free the nodes.
// Retail: 0x06eacbf0
BaseFixtureList::~BaseFixtureList()
{
    Clear();
}

void BaseFixtureList::Add(CBaseFixture* fixture)
{
    Fixtures.push_back(fixture);
    fixture->AddRef();
}

// Retail: 0x06ed2a00
void BaseFixtureList::Clear()
{
    for (std::list<CBaseFixture*>::iterator it = Fixtures.begin(); it != Fixtures.end(); ++it)
        (*it)->Release();
    Fixtures.clear();
}

// ---------------------------------------------------------------------------------------
// CContentBase
// ---------------------------------------------------------------------------------------

bool g_BaseMissionTypesInSinglePlayer = true;
bool g_BaseMissionTypesInMultiplayer = true;

// Retail: 0x06ea8f80
CContentBase::CContentBase(unsigned int const* inBaseID)
    : BaseID(*inBaseID)
{
}

// Retail: 0x06eab350
void CContentBase::LoadFactions(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("local_faction"))
            pub::Reputation::GetReputationGroup(LocalFaction, reader->GetValueString());
        else if (reader->IsValue("diff"))
            Diff = reader->GetValueInt(0);
        else
            ReadCommINIData(*reader);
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
                    pub::Reputation::GetReputationGroup(faction.Group, reader->GetValueString());
                }
                else if (reader->IsValue("weight"))
                {
                    weight = reader->GetValueFloat(0);
                }
                else if (reader->IsValue("mission_type"))
                {
                    BaseMissionType missionType;
                    missionType.Type = "DestroyMission";
                    missionType.MinDifficulty = reader->GetValueFloat(1);
                    missionType.MaxDifficulty = reader->GetValueFloat(2);
                    float typeWeight = 1.0f;
                    if (!reader->IsValueEmpty(3))
                        typeWeight = reader->GetValueFloat(3);
                    bool enabled = pub::SinglePlayer() ? g_BaseMissionTypesInSinglePlayer
                                                        : g_BaseMissionTypesInMultiplayer;
                    if (enabled)
                    {
                        missionType.Weight = typeWeight;
                        faction.MissionTypes.push_back(missionType);
                    }
                }
                else if (reader->IsValue("npc"))
                {
                    // Unique insert (find, push_back when absent).
                    unsigned int npcID = CreateID(reader->GetValueString());
                    std::vector<unsigned int>::iterator it = faction.Npcs.begin();
                    for (; it != faction.Npcs.end(); ++it)
                    {
                        if (*it == npcID)
                            break;
                    }
                    if (it == faction.Npcs.end())
                        faction.Npcs.push_back(npcID);
                }
            }
            // The original inserts a temporary copy carrying Weight; the local's own Weight is
            // never written.
            BaseFaction element(faction);
            element.Weight = weight;
            Factions.push_back(element);
        }
        else if (reader->IsHeader("mBase"))
        {
            return;
        }
    } while (reader->ReadHeader());
}

// Retail: 0x06eaa820
void CContentBase::Load(INIReader* reader)
{
    int previousCount = LoadCount;
    ++LoadCount;
    if (previousCount != 0)
        return;

    INIReader ownReader;
    INIReader* current = reader;
    if (current == nullptr)
    {
        // Find this base's [MBase] in missions\mBases.ini; the next ReadHeader then starts
        // on the section after its nickname line.
        unsigned int id = BaseID;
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
                    VendorOffersMin = current->GetValueInt(0);
                    VendorOffersMax = current->GetValueInt(1);
                }
            }
        }
        else if (current->IsHeader("GF_NPC"))
        {
            // An npc with no nickname, body, voice or individual_name cannot be shown or
            // speak; it is left out, and the rooms and factions that name it skip it.
            BaseNpc npc;
            IDString nickname;
            nickname.Clear();
            if (!LoadBaseNpc(&nickname, &npc, current, BaseID))
            {
                char baseNickname[0x40] = "";
                unsigned int const baseID = BaseID;
                pub::GetBaseNickname(baseNickname, sizeof(baseNickname), baseID);
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: mBases.ini: [mBase] %s: [GF_NPC] 0x%08x lacks a "
                        "nickname, body, voice or individual_name; the npc is left out\n",
                        BASE_DB_SOURCE, __LINE__, baseNickname, nickname.ID);
                continue;
            }
            Npcs.insert(std::pair<unsigned int const, BaseNpc>(nickname.ID, npc));
        }
        else if (current->IsHeader("mRoom"))
        {
            BaseRoom room;
            while (current->ReadValue())
            {
                if (current->IsValue("nickname"))
                {
                    room.RoomID = pub::GF::FindLocation(BaseID, current->GetValueString());
                }
                else if (current->IsValue("character_density"))
                {
                    room.CharacterDensity = current->GetValueInt(0);
                }
                else if (current->IsValue("fixture"))
                {
                    CBaseFixture* fixture = new CBaseFixture;
                    unsigned int npcID = CreateID(current->GetValueString(0));
                    std::map<unsigned int, BaseNpc>::iterator npcIt = Npcs.find(npcID);
                    if (npcIt != Npcs.end())
                    {
                        fixture->Npc = &npcIt->second;
                        if (pub::GF::GetCharacterPlacementByName(room.RoomID,
                                current->GetValueString(1), fixture->Placement) == 0)
                        {
                            fixture->Fidget = current->GetValueString(2);
                            fixture->Role = current->GetValueString(3);
                            // For the roles "trader", "shipdealer" and "equipment" the
                            // original computes a value from the npc's missions into a
                            // local that is overwritten before any read -- no effect.
                            room.Fixtures.Add(fixture);
                        }
                    }
                    fixture->Release();
                }
            }
            if ((room.RoomID & ID_VALUE_MASK) != 0)
                Rooms.push_back(room);
        }
        else if (current->IsHeader("mBase"))
        {
            break;
        }
    }

    // Every [BaseFaction] npc takes the faction as its affiliation. An npc with no [GF_NPC]
    // is left out of the faction, so that the bar population (BasePop) only draws NPCs that
    // exist.
    for (std::vector<BaseFaction>::iterator factionIt = Factions.begin();
         factionIt != Factions.end(); ++factionIt)
    {
        std::vector<unsigned int>::iterator npcID = factionIt->Npcs.begin();
        while (npcID != factionIt->Npcs.end())
        {
            std::map<unsigned int, BaseNpc>::iterator npcIt = Npcs.find(*npcID);
            if (npcIt == Npcs.end())
            {
                char baseNickname[0x40] = "";
                unsigned int const baseID = BaseID;
                pub::GetBaseNickname(baseNickname, sizeof(baseNickname), baseID);
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: mBases.ini: [mBase] %s: [BaseFaction] 0x%08x names "
                        "npc 0x%08x, which has no [GF_NPC]; the npc is left out\n",
                        BASE_DB_SOURCE, __LINE__, baseNickname, factionIt->Group, *npcID);
                npcID = factionIt->Npcs.erase(npcID);
                continue;
            }
            npcIt->second.Desc.Affiliation = factionIt->Group;
            ++npcID;
        }
    }
}

// Retail: 0x06eab1c0
void CContentBase::Unload()
{
    if (--LoadCount != 0)
        return;
    RoomStates.clear();
    Rooms.clear();
    Npcs.clear();
}

// Retail: 0x06eac110
BaseRoomState* CContentBase::FindRoomState(unsigned int const* roomID)
{
    std::map<unsigned int, BaseRoomState>::iterator it = RoomStates.find(*roomID);
    if (it == RoomStates.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06eac0c0
CContentBase* FindContentBaseInfo(unsigned int const* baseID)
{
    std::map<unsigned int, CContentBase>::iterator it = g_ContentBases.find(*baseID);
    if (it == g_ContentBases.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06eab770
BaseFaction* CContentBase::FindFaction(unsigned int group)
{
    for (std::vector<BaseFaction>::iterator it = Factions.begin(); it != Factions.end(); ++it)
    {
        if (it->Group == group)
            return &*it;
    }
    return nullptr;
}

// Retail: 0x06eab790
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

// Retail: 0x06eabf40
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

            // The base is looked up and the result discarded.
            unsigned int id;
            pub::GetBaseID(id, reader->GetValueString());
            g_ContentBases.find(id);
            break;
        } while (reader->ReadValue());
    }
}

// Retail: 0x06eabe80
void __cdecl UnloadContentBases()
{
    g_ContentBases.clear();
}

// Iterates the whole table with an empty body.
// Retail: 0x06eac090
void __cdecl SaveContentBases(FILE* /*File*/)
{
    for (std::map<unsigned int, CContentBase>::iterator it = g_ContentBases.begin();
         it != g_ContentBases.end(); ++it)
    {
    }
}

// Declared in BarCharacters.h with the bar code (BarCharacters.cpp); the definition stays here
// so that its static initialiser keeps its place in this TU.
std::map<int, CContentBase*> g_BarSceneBases;

// CContentRefObject (ContentRef.h) is defined here, in the unit that holds the original
// body.
// Retail: 0x06eacd40
unsigned int CContentRefObject::AddRef()
{
    ++m_ReferenceCount;
    return m_ReferenceCount;
}

// Retail: 0x06eacd50
unsigned int CContentRefObject::Release()
{
    unsigned int count = --m_ReferenceCount;
    if (count == 0)
        delete this;
    return count;
}

// Retail: 0x06ea9310
CSystemInfo* CContentBase::GetSystemInfo() const
{
    unsigned int systemID;
    if (pub::GetSystem(systemID, BaseID) != 0)
        return nullptr;
    return FindSystemInfo(&systemID);
}

// Types and helpers local to this file.
namespace
{
    // The object enumerator of CContentBase::FindDockObject: the nickname id, ids name and
    // position of the first object that docks with BaseID.
    struct CBaseDockObjectFinder : public pub::System::CSysObjEnumerator
    {
        unsigned int BaseID = 0;
        int* OutIDsName = nullptr;
        Vector* OutPosition = nullptr;
        unsigned int* OutNickname = nullptr;

        // DockWith != base -> go on; else nickname id (pub::GetNicknameID of the record's
        // name), ids name, position, stop.
        // Retail: 0x06eac560
        bool OnObject(pub::System::SysObj const* object) override
        {
            if (object->DockWith != BaseID)
                return true;
            *OutNickname = pub::GetNicknameID(object->Nickname);
            *OutIDsName = object->IDsName;
            *OutPosition = object->Pos;
            return false;
        }
    };
} // namespace

// Retail: 0x06eac4d0
unsigned int CContentBase::FindDockObject(Vector* outPosition) const
{
    unsigned int nickname = 0;
    int idsName = 0;
    CBaseDockObjectFinder finder;
    finder.BaseID = BaseID;
    finder.OutIDsName = &idsName;
    finder.OutPosition = outPosition;
    finder.OutNickname = &nickname;

    // A failed lookup gives a null CSystemInfo that is read anyway (as in the original,
    // which does not test it).
    unsigned int systemID;
    CSystemInfo* system = nullptr;
    if (pub::GetSystem(systemID, BaseID) == 0)
        system = FindSystemInfo(&systemID);
    pub::System::EnumerateObjects(system->GetSystemID(), finder);
    return nickname;
}

// Retail: 0x06eac2c0
int CContentBase::GetRoomDensity(unsigned int roomID) const
{
    for (std::vector<BaseRoom>::const_iterator it = Rooms.begin(); it != Rooms.end(); ++it)
    {
        if (it->RoomID == roomID)
            return it->CharacterDensity;
    }
    return 0;
}

// The original leaves the count unset when the first Market call fails; here it starts
// at 0.
// Retail: 0x06eaa0f0
void CContentBase::GetCommoditiesForSale(std::vector<BaseCommodity>* out) const
{
    int count = 0;
    pub::Market::GetNumCommoditiesForSale(BaseID, &count);
    if (count == 0)
    {
        out->clear();
        return;
    }
    std::vector<unsigned int> goods((size_t)count);
    pub::Market::GetCommoditiesForSale(BaseID, goods.data(), &count);
    if (out->capacity() < (size_t)count)
        out->reserve((size_t)count);
    for (int index = 0; index < count; ++index)
    {
        BaseCommodity const entry = {goods[index], 1};
        out->insert(out->end(), 1, entry);
    }
}

// As GetCommoditiesForSale over the goods in demand; Count is
// pub::Market::GetMinInventory(BaseID, good) (the original leaves it unset on a failure;
// here it starts at 0).
// Retail: 0x06eaa250
void CContentBase::GetCommoditiesInDemand(std::vector<BaseCommodity>* out) const
{
    int count = 0;
    pub::Market::GetNumCommoditiesInDemand(BaseID, &count);
    if (count == 0)
    {
        out->clear();
        return;
    }
    std::vector<unsigned int> goods((size_t)count);
    pub::Market::GetCommoditiesInDemand(BaseID, goods.data(), &count);
    if (out->capacity() < (size_t)count)
        out->reserve((size_t)count);
    for (int index = 0; index < count; ++index)
    {
        int minInventory = 0;
        pub::Market::GetMinInventory(BaseID, goods[index], minInventory);
        BaseCommodity const entry = {goods[index], (unsigned int)minInventory};
        out->insert(out->end(), 1, entry);
    }
}

// Retail: 0x06eaa3e0
void CContentBase::OnPlayerEnter(unsigned int playerID)
{
    for (std::vector<BaseRoom>::iterator room = Rooms.begin(); room != Rooms.end(); ++room)
    {
        std::list<CBaseFixture*>& fixtures = room->Fixtures.Fixtures;
        for (std::list<CBaseFixture*>::iterator node = fixtures.begin(); node != fixtures.end();
             ++node)
        {
            // A counted local reference, released at the end of the iteration.
            RefHandle<CBaseFixture> fixture;
            fixture = *node;
            if (fixture != nullptr)
                fixture->AddRef();

            bool skip = false;
            std::map<unsigned int, BaseRoomState>::iterator stateIt =
                RoomStates.find(room->RoomID);
            if (stateIt != RoomStates.end())
            {
                BaseRoomState& state = stateIt->second;
                if (state.HasLock(playerID, fixture->Placement))
                {
                    skip = true;
                }
                else
                {
                    // The player's character in this role is reused: one more use, one more
                    // visit reference.
                    for (BarCharacterList::iterator it = state.Characters.begin();
                         it != state.Characters.end(); ++it)
                    {
                        if (_stricmp(fixture->Role.Data, it->Role.Data) != 0 ||
                            playerID != it->PlayerID)
                            continue;

                        ++it->UseCount;
                        state.CharacterRefs.push_back(it);
                        skip = true;
                        break;
                    }
                }
            }

            if (skip)
                continue;

            BaseNpc const* npc = fixture->Npc;
            BarCharacterDesc desc;
            desc.PlayerID = playerID;
            desc.Affiliation = npc->Desc.Affiliation;
            desc.IndividualName = npc->Desc.IndividualName;
            desc.Appearance.PartIDs[0] = npc->Desc.Appearance.PartIDs[0];
            desc.Appearance.PartIDs[1] = npc->Desc.Appearance.PartIDs[1];
            desc.Appearance.PartIDs[2] = npc->Desc.Appearance.PartIDs[2];
            desc.Appearance.PartIDs[3] = npc->Desc.Appearance.PartIDs[3];
            desc.Appearance.AccessoryCount = npc->Desc.Appearance.AccessoryCount;
            for (int index = 0; index < (int)desc.Appearance.AccessoryCount;
                 ++index)
            {
                desc.Appearance.AccessoryIDs[index] = npc->Desc.Appearance.AccessoryIDs[index];
            }
            desc.Voice = npc->Desc.Voice;
            desc.RoomID = room->RoomID;
            desc.Placement = fixture->Placement;
            desc.Role = fixture->Role.Data;
            desc.Fidget = fixture->Fidget.Data;
            desc.Nickname = npc->Desc.Nickname;

            BarCharacterList::iterator character = AddBarCharacter(&desc);
            // Retail does not test this find (AddBarCharacter has just created the state).
            RoomStates.find(room->RoomID)->second.CharacterRefs.push_back(character);

            BarOffer offer;
            npc->ChooseOffer(&offer, FindContentPlayerState(playerID));
            character->Offer = offer;
            StartBarCharacterScript(character);
            // The handle releases the fixture here.
        }
    }
}

// Retail: 0x06eaa790
void CContentBase::OnPlayerExit(unsigned int playerID)
{
    for (std::map<unsigned int, BaseRoomState>::iterator state = RoomStates.begin();
         state != RoomStates.end(); ++state)
    {
        std::list<BarCharacterList::iterator>& refs = state->second.CharacterRefs;
        std::list<BarCharacterList::iterator>::iterator ref = refs.begin();
        while (ref != refs.end())
        {
            if ((*ref)->PlayerID == playerID)
            {
                RemoveBarCharacter(-1, *ref, nullptr);
                ref = refs.erase(ref);
            }
            else
            {
                ++ref;
            }
        }
    }
}
