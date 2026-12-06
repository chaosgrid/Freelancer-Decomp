// The mbases.ini loader and the base code declared in BaseDB.h.
//
// The GF_NPC record parsers (TU22, 06ed3d90..06ed4220) are in BaseNpcRecords.cpp, the bar
// characters, bar offers and bar scenes in BarCharacters.cpp.
//
// Retail: Content.dll, TU17 (06ea7750-06eb2670).

// 06ea7750-06ea7930: TU17's own 16 static-ID initializers (DAT_06fceec0..DAT_06fcee84),
// before the g_ContentBases initializer 06ea7950.
#include "Core/StaticIDs.h"

#include "BaseDB.h"
#include "Core/ContentInternal.h"     // OpenContentDataINI
#include "Core/ContentPlayerState.h"
#include "GenericScripts.h"      // StartBarCharacterScript
#include "Core/ContentRef.h"           // RefHandle (FUN_06f28e10)
#include "Universe/SystemInfo.h"          // FindSystemInfo
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"

#include <cstring>
#include <utility>

// Helpers local to this file.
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
} // namespace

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
    m_Fidget.Clear();
    m_Role.Clear();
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

// Declared in BarCharacters.h with the bar code (BarCharacters.cpp); the definition stays here
// so that its static initialiser keeps its place in this TU.
std::map<int, CContentBase*> g_BarSceneBases;    // DAT_06fcee5c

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

// FUN_06ea9310 (06ea9310-06ea9339).
CSystemInfo* CContentBase::GetSystemInfo() const
{
    unsigned int systemID;
    if (pub::GetSystem(systemID, m_BaseID) != 0)
        return nullptr;
    return FindSystemInfo(&systemID);
}

// Types and helpers local to this file.
namespace
{
    // FUN_06eac4d0's local enumerator (vtable slot 0 LAB_06eac560, RET 4): {+4 base,
    // +8 &ids name, +0xc &position, +0x10 &nickname id}.
    struct CBaseDockObjectFinder : public pub::System::CSysObjEnumerator
    {
    private:
        unsigned int m_BaseID = 0;
        int* m_OutIDsName = nullptr;
        Vector* m_OutPosition = nullptr;
        unsigned int* m_OutNickname = nullptr;

    public:
        void SetBaseID(unsigned int value) { m_BaseID = value; }
        void SetOutIDsName(int* value) { m_OutIDsName = value; }
        void SetOutPosition(Vector* value) { m_OutPosition = value; }
        void SetOutNickname(unsigned int* value) { m_OutNickname = value; }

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
} // namespace

// FUN_06eac4d0 (06eac4d0-06eac54e).
unsigned int CContentBase::FindDockObject(Vector* outPosition) const
{
    unsigned int nickname = 0;
    int idsName = 0;
    CBaseDockObjectFinder finder;
    finder.SetBaseID(m_BaseID);
    finder.SetOutIDsName(&idsName);
    finder.SetOutPosition(outPosition);
    finder.SetOutNickname(&nickname);

    // A failed lookup gives a null m_SystemInfo whose +0x48 is read anyway (retail does not
    // test it).
    unsigned int systemID;
    CSystemInfo* system = nullptr;
    if (pub::GetSystem(systemID, m_BaseID) == 0)
        system = FindSystemInfo(&systemID);
    pub::System::EnumerateObjects(system->GetSystemID(), finder);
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
