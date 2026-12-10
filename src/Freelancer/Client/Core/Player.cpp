// Getters and setters of the player state (equipment list, ship archetype, costume, voice, rank,
// base and system ids), the rank refresh request, the loadout requests to the server and the
// CharacterSelect hand-off. Declared in Player.h.
//
// Retail: freelancer.exe, Client\nn\Player.cpp.

#include "Player.h"
#include "Common/GoodList.h"

#include "Server/CharacterSet.h"
#include "Common/FLIDMaker.h"
#include "Common/NewCharDB.h"
#include "Common/Reputation.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "RPC/IClientArgs.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "GameFlow/ObjectShip.h"
#include "FrameTimer.h"
#include "Network/LoginMgr.h"
#include "Interface/UISounds.h"
#include "Space/PlayerSpawn.h"
#include "Common/EqObjArchetype.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include <map>

// Types and helpers local to this file.
namespace
{
    // The visited-state block SetPlayerVisitFlags sends: the header and one visit.
#pragma pack(push, 1)
    struct OneVisitBlock
    {
        VisitedStateHeader Header;  // +0x00 Count 1
        VisitedStateEntry Visit;    // +0x04
    };
#pragma pack(pop)
    static_assert(sizeof(OneVisitBlock) == 9, "one-visit visited-state block is 9 bytes");

    // Client EquipDescList singleton (a std::list<EquipDesc>, as in the original).
    EquipDescList g_PlayerEquipDescList;

    // Collision-group desc list.
    std::list<CollisionGroupDesc> g_PlayerCollisionGroups;

    // Selected ship archetype id.
    unsigned g_PlayerShipArchetypeID = 0;

    // Relative health scale (1.0 = full). Zero at load; written only by
    // ClearPlayerShipArchAndHealth (= 0) and SetPlayerHealthScale.
    float g_PlayerHealthScale = 0.0f;

    // Credits.
    unsigned g_PlayerCredits = 0;

    // The kill, mission-success and mission-failure counts three IClient handlers store through
    // SetPlayerNumKills / SetPlayerMissionSuccesses / SetPlayerMissionFailures. Nothing reads
    // any of the three; zero at load.
    unsigned g_PlayerNumKills = 0;
    unsigned g_PlayerMissionSuccesses = 0;
    unsigned g_PlayerMissionFailures = 0;

    // The character's voice (CharacterInfo::VoiceID); the ship spawn reads it into
    // CreateParms::VoiceID.
    unsigned g_PlayerVoiceID = 0;

    // The player's rank level; -1 while a RequestRankLevel answer is pending
    // (HUDMessageQueueRequestRankRefresh).
    int g_PlayerRankLevel = 0;

    // The player's reputation vibe, from the character-select response; read through
    // GetPlayerRepVibe into CreateParms::VibeID and the reputation lookups.
    int g_PlayerRepVibe = -1;

    // Star system / base.
    unsigned g_PlayerStarSystemID = 0;
    unsigned g_PlayerBaseID = 0;

    // The location (CharacterInfo::LocationID) the character stands in.
    unsigned g_PlayerLocationID = 0;

    // The player ship's last position and orientation, written by the space frame through
    // SetPlayerLastPosition / SetPlayerLastOrientation.
    Vector g_PlayerLastPosition = {};
    float g_PlayerLastOrientation[9] = {};

    // The selected character's comm and base costume, back to back as in the original.
    struct PlayerCostumes
    {
        Costume Com;
        Costume Base;
    };
    static_assert(sizeof(Costume) == 0x34, "Costume 0x34");
    PlayerCostumes g_PlayerCostumes = {};

    // Generation counters bumped by equip/collision sync.
    unsigned g_EquipListGeneration = 0;
    unsigned g_CollisionListGeneration = 0;

    // The selected character's name.
    wchar_t g_PlayerCharacterName[24] = {};

    // The player's visit map: system (or object) id -> visit flags (a std::map<unsigned,
    // unsigned char> in the original too). The original builds it in a static initialiser and
    // destroys it at exit; a namespace-scope std::map has the same lifetime.
    std::map<unsigned, unsigned char> g_PlayerVisitMap;

    // The body SetPlayerBaseCostume and SetPlayerComCostume share: the four part ids,
    // AccessoryCount stored as it is, then that many AccessoryIDs, the signed loop bound re-read
    // from the stored count on every pass. No null test, and the accessories past the count keep
    // their old values. The original has no clamp to the eight accessory slots; a ninth copies
    // the count over itself and later ones run on past the costume (from the comm costume into
    // the base one).
    void CopyCostume(Costume& out, Costume const& source)
    {
        out.PartIDs[0] = source.PartIDs[0];
        out.PartIDs[1] = source.PartIDs[1];
        out.PartIDs[2] = source.PartIDs[2];
        out.PartIDs[3] = source.PartIDs[3];
        out.AccessoryCount = source.AccessoryCount;
        unsigned* const outWords = out.AccessoryIDs;
        unsigned const* const sourceWords = source.AccessoryIDs;
        for (int index = 0; index < (int)out.AccessoryCount; ++index)
            outWords[index] = sourceWords[index];
    }

    // The three members CharacterSelectReceiveCharacterInfo writes live on the login manager
    // itself, g_LoginMgr (LoginMgr.h): Characters, SaveFailureCount and
    // m_CharacterInfoArrived.
} // namespace

// Retail: 0x004c3e10
unsigned GetPlayerShipArchetypeID()
{
    return g_PlayerShipArchetypeID;
}

// Retail: 0x004c4060
EquipDescList& GetPlayerEquipDescList()
{
    return g_PlayerEquipDescList;
}

// Retail: 0x004c4f90
unsigned GetPlayerEquipRevision()
{
    return g_EquipListGeneration;
}

// Retail: 0x004c4fa0
unsigned GetPlayerCollisionRevision()
{
    return g_CollisionListGeneration;
}

// Retail: 0x004c43d0
bool ModifyPlayerEquip(unsigned short id, CacheString const* hardpoint, int count,
                             float health, unsigned char equipped)
{
    // Caller: ReqModifyPlayerEquip, below.
    EquipDesc* const item = g_PlayerEquipDescList.FindEquipmentItem(id);
    if (item == nullptr)
        return false;
    ++g_EquipListGeneration;

    // The same hardpoint (pointer compare): update the item where it is.
    if (item->Hardpoint.Value == hardpoint->Value)
    {
        item->SetCount(count);
        item->SetStatus(health);
        item->SetEquipped(equipped);
        return true;
    }

    // Another hardpoint: the item is removed whole and its copy added back.
    EquipDesc moved(*item);
    int const removed = g_PlayerEquipDescList.RemoveEquipmentItem(id, -1);
    moved.SetHardpoint(*hardpoint);
    moved.SetCount(count);
    moved.SetStatus(health);
    moved.SetEquipped(equipped);
    int const added = g_PlayerEquipDescList.AddEquipmentItem(moved, ArchIsCombinable(moved.ArchID));

    // The GF ObjectShip singleton: unmount, then mount.
    CObjectShip* const ship = GFObjectShip();
    if (ship == nullptr)
        return true;

    ship->UnmountEquipment(removed, moved.ArchID, moved.ID,
                           &moved.Hardpoint,
                           (unsigned)moved.Count);
    ship->MountEquipment(added, moved.ArchID, moved.ID, hardpoint, count, health);
    return true;
}

// Retail: 0x004c45d0
EquipDesc* FindPlayerNonMissionEquip(unsigned archID)
{
    EquipDesc* desc = g_PlayerEquipDescList.TraverseEquipmentType(archID, nullptr);
    while (desc != nullptr)
    {
        if (!desc->Mission)
        {
            return desc;
        }
        desc = g_PlayerEquipDescList.TraverseEquipmentType(archID, desc);
    }
    return nullptr;
}

// Retail: 0x004c4170
void AddPlayerEquip(unsigned char unusedFlag, EquipDesc const* desc)
{
    // The first argument is never read.
    (void)unusedFlag;
    // Bumped before anything else.
    ++g_EquipListGeneration;
    int const added = g_PlayerEquipDescList.AddEquipmentItem(*desc, ArchIsCombinable(desc->ArchID));
    // Mount on the GF ObjectShip singleton.
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
    {
        ship->MountEquipment(added, desc->ArchID, desc->ID,
                             &desc->Hardpoint, desc->Count,
                             desc->Health);
    }
}

// Retail: 0x004c4320
bool RemovePlayerEquip(unsigned char unusedFlag, unsigned short id, int count)
{
    // The first argument is never read.
    (void)unusedFlag;
    EquipDesc* const item = g_PlayerEquipDescList.FindEquipmentItem(id);
    if (item == nullptr)
        return false;
    // The item is copied before it goes.
    EquipDesc const removed(*item);
    ++g_EquipListGeneration;
    int const removedIndex = g_PlayerEquipDescList.RemoveEquipmentItem(id, count);
    // Unmount on the GF ObjectShip singleton, with the call's count.
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
    {
        ship->UnmountEquipment(removedIndex, removed.ArchID, removed.ID,
                               &removed.Hardpoint,
                               (unsigned)count);
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
// The player's loadout requests to the server
// ---------------------------------------------------------------------------------------------

// Retail: 0x004c4810
bool IsPlayerDocked()
{
    return (GetPlayerBaseID() & FLIDMaker::ID_VALUE_MASK) != 0;
}

// Retail: 0x004c4040
void ReqPlayerEquipment(EquipDescList const* list)
{
    // g_Server is not null-tested.
    g_Server->ReqEquipment(*list, GetPlayerConnectionID());
}

// Retail: 0x004c4540
bool ReqModifyPlayerEquip(unsigned short id, CacheString const* hardpoint, int count,
                                float health, unsigned char equipped)
{
    // The server request, then the local copy.
    g_Server->ReqModifyItem(id, hardpoint->Value, count, health, equipped,
                            GetPlayerConnectionID());
    return ModifyPlayerEquip(id, hardpoint, count, health, equipped);
}

// Retail: 0x004c3df0
void ReqPlayerShipArch(unsigned archID)
{
    // g_Server is not null-tested.
    g_Server->ReqShipArch(archID, GetPlayerConnectionID());
}

// Retail: 0x004c4f50
void ReqPlayerHullStatus(float health)
{
    // The float goes through as a dword.
    g_Server->ReqHullStatus(health, GetPlayerConnectionID());
}

// Retail: 0x004c3f10
void ReqPlayerCollisionGroups(std::list<CollisionGroupDesc> const* groups)
{
    // The list goes by reference.
    g_Server->ReqCollisionGroups(*groups, GetPlayerConnectionID());
}

// Retail: 0x004c4cc0
void ReqPlayerCash(int cash)
{
    g_Server->ReqSetCash(cash, GetPlayerConnectionID());
}

// Retail: 0x004c4d50
void ReqPlayerSpendCash(int amount)
{
    // The amount negated.
    g_Server->ReqChangeCash(-amount, GetPlayerConnectionID());
}

// Retail: 0x004c4d30
void ReqPlayerGainCash(int amount)
{
    // The amount as given.
    g_Server->ReqChangeCash(amount, GetPlayerConnectionID());
}

// Retail: 0x004c41d0
void ReqAddPlayerItemOnHardpoint(unsigned archID, CacheString const* hardpoint, float health)
{
    // (archID, *hardpoint, 1, health, 1, player connection).
    g_Server->ReqAddItem(archID, hardpoint->Value, 1, health, true, GetPlayerConnectionID());
}

// Retail: 0x004c4200
void ReqAddPlayerMountedCargo(unsigned archID, float health)
{
    // (archID, CARGO_BAY_HP_NAME, 1, health, 1, player connection).
    g_Server->ReqAddItem(archID, EquipDesc::CARGO_BAY_HP_NAME.Value, 1, health, true,
                         GetPlayerConnectionID());
}

// Retail: 0x004c4230
void ReqAddPlayerCargo(unsigned archID, int count, float health)
{
    // (archID, CARGO_BAY_HP_NAME, count, health, 0, player connection).
    g_Server->ReqAddItem(archID, EquipDesc::CARGO_BAY_HP_NAME.Value, count, health, false,
                         GetPlayerConnectionID());
}

// Retail: 0x004c4260
bool ReqRemovePlayerEquip(unsigned short id, int count)
{
    g_Server->ReqRemoveItem(id, count, GetPlayerConnectionID());
    // RemovePlayerEquip's body, inlined in the original.
    return RemovePlayerEquip(0, id, count);
}

// Retail: 0x004c3f00
std::list<CollisionGroupDesc>& GetPlayerCollisionGroupList()
{
    return g_PlayerCollisionGroups;
}

// Retail: 0x004c3de0
unsigned const* GetPlayerComCostumeParts()
{
    // Hands out the comm costume's own address.
    return g_PlayerCostumes.Com.PartIDs;
}

int GetPlayerComCostumeAccessoryCount()
{
    return (int)g_PlayerCostumes.Com.AccessoryCount;
}

unsigned const* GetPlayerComCostumeAccessories()
{
    return g_PlayerCostumes.Com.AccessoryIDs;
}

// Retail: 0x004c4650
unsigned GetPlayerVoiceID()
{
    return g_PlayerVoiceID;
}

// Retail: 0x004c4670
int GetPlayerRepVibe()
{
    return g_PlayerRepVibe;
}

// Retail: 0x004c4f70
float GetPlayerHealthScale()
{
    return g_PlayerHealthScale;
}

// Retail: 0x004c55d0
int GetPlayerRankLevel()
{
    return g_PlayerRankLevel;
}

// Retail: 0x004c55e0
void SetPlayerRankLevel(int level)
{
    g_PlayerRankLevel = level;
}

// The rank level becomes -1 (pending) and the server is asked for it again;
// CNNShipTrader::Update notices the change.
// Retail: 0x004c55f0
void HUDMessageQueueRequestRankRefresh()
{
    // No null test on g_Server.
    SetPlayerRankLevel(-1);
    unsigned char data[4] = {0, 0, 0, 0};
    g_Server->RequestRankLevel(GetPlayerConnectionID(), data, 4);
}

// Retail: 0x004c4ce0
unsigned GetPlayerCredits()
{
    return g_PlayerCredits;
}

// Retail: 0x004c4830
unsigned GetPlayerStarSystemID()
{
    return g_PlayerStarSystemID;
}

unsigned GetPlayerBaseID()
{
    return g_PlayerBaseID;
}

// Retail: 0x004c4a00
unsigned GetPlayerLocationID()
{
    return g_PlayerLocationID;
}

// Retail: 0x004c3e20
void SetPlayerShipArchetypeID(unsigned shipArchID)
{
    if (g_PlayerShipArchetypeID == shipArchID)
        return;

    // No generation counter here (the collision revision is bumped by
    // SyncPlayerCollisionGroupList and SetPlayerCollisionGroupHealth only).
    // The original stores an id it cannot resolve after the ERROR; every later reader of the
    // player's ship archetype then reads through null. The port keeps the current ship for such
    // an id.
    Archetype::CShipArchetype* shipArch = nullptr;
    if ((shipArchID & FLIDMaker::ID_VALUE_MASK) != 0)
    {
        shipArch = Archetype::GetShip(shipArchID);
        if (shipArch == nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Error retrieving ship type %u",
                  "E:\\FL\\Scratch\\Source\\Client\\nn\\Player.cpp", 0xae, shipArchID);
            return;
        }
    }

    g_PlayerShipArchetypeID = shipArchID;
    g_PlayerCollisionGroups.clear();
    if (shipArch != nullptr)
        shipArch->GetUndamagedCollisionGroupList(g_PlayerCollisionGroups);

    CObjectShip* const ship = GFObjectShip();
    if (ship == nullptr)
        return;
    ship->SetEquipment(&g_PlayerEquipDescList);
    ship->SetShipArchetype(g_PlayerShipArchetypeID);
    ship->RebuildModel();
}

// Retail: 0x004c4070
void SyncPlayerEquipDescList(EquipDescList const& source)
{
    // The singleton list is emptied first, unconditionally (an inlined erase loop; there is no
    // EquipDescList clear export), and only then assigned from source when source is not the
    // singleton itself.
    g_PlayerEquipDescList.Clear();
    if (&source != &g_PlayerEquipDescList)
        g_PlayerEquipDescList = source;
    ++g_EquipListGeneration;
}

// Retail: 0x004c3f30
void SyncPlayerCollisionGroupList(std::list<CollisionGroupDesc> const& source)
{
    // std::list::operator= is inlined in the original.
    if (&source != &g_PlayerCollisionGroups)
        g_PlayerCollisionGroups = source;
    ++g_CollisionListGeneration;
    // The model is rebuilt last.
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->RebuildModel();
}

// Retail: 0x004c3d20
void SetPlayerBaseCostume(Costume const& source)
{
    CopyCostume(g_PlayerCostumes.Base, source);
}

// Retail: 0x004c3d80
void SetPlayerComCostume(Costume const& source)
{
    CopyCostume(g_PlayerCostumes.Com, source);
}

// Retail: 0x004c4660
void SetPlayerVoiceID(unsigned voiceID)
{
    g_PlayerVoiceID = voiceID;
}

// Retail: 0x004c4680
void SetPlayerRepVibe(int vibe)
{
    g_PlayerRepVibe = vibe;
}

// Retail: 0x004c4f80
void SetPlayerHealthScale(float scale)
{
    g_PlayerHealthScale = scale;
}

// Retail: 0x004c4cf0
void SetPlayerCredits(unsigned credits, int fromCharacterSelect)
{
    // Only the low byte of fromCharacterSelect is tested. Otherwise (IClient SETCASH)
    // UI_SOUND_RECEIVE_MONEY plays only when the new amount is greater than the old one, a
    // signed compare.
    if (fromCharacterSelect == 0
        && (int)credits > (int)g_PlayerCredits)
        PlayOrRewindUISoundSlot(UI_SOUND_RECEIVE_MONEY);
    g_PlayerCredits = credits;
}

// Retail: 0x004c4d70
void SetPlayerNumKills(unsigned kills)
{
    g_PlayerNumKills = kills;
}

// Retail: 0x004c4d80
void SetPlayerMissionSuccesses(unsigned successes)
{
    g_PlayerMissionSuccesses = successes;
}

// Retail: 0x004c4d90
void SetPlayerMissionFailures(unsigned failures)
{
    g_PlayerMissionFailures = failures;
}

// Helpers local to this file.
namespace
{
    // The tail SetPlayerStarSystemID and SetPlayerBaseID share byte for byte: the system's own
    // visit byte (ISystem::GetVisit); with neither 0x80 nor 0x01 set, VISIT_SHOWN is added and
    // the result goes through the body of SetPlayerVisitFlags with the server notification on.
    void MarkPlayerSystemVisited(unsigned systemID)
    {
        Universe::ISystem const* const system = Universe::GetSystem(systemID);
        if (system == nullptr)
            return;
        unsigned char flags = system->GetVisit();
        if ((flags & 0x81) != 0)
            return;
        flags = (unsigned char)(flags | VISIT_SHOWN);
        SetPlayerVisitFlags(g_PlayerStarSystemID, flags, true);
    }
} // namespace

// Retail: 0x004c4840
void SetPlayerStarSystemID(unsigned systemID)
{
    g_PlayerStarSystemID = systemID;
    MarkPlayerSystemVisited(systemID);
}

// Retail: 0x004c4910
void SetPlayerBaseID(unsigned baseID)
{
    // The original takes the id through a pointer. Neither lookup is null-tested, as in the
    // original.
    g_PlayerBaseID = baseID;
    if ((baseID & FLIDMaker::ID_VALUE_MASK) == 0)
        return;
    Universe::IBase* const base = Universe::GetBase(baseID);
    g_PlayerStarSystemID = base->SystemID;
    MarkPlayerSystemVisited(g_PlayerStarSystemID);
}

// Retail: 0x004c4da0
bool GetPlayerVisitFlags(unsigned id, unsigned char* outFlags, unsigned isZone,
                               unsigned isFaction)
{
    // lower_bound, then the key test. The id kind arguments are never read.
    (void)isZone;
    (void)isFaction;
    std::map<unsigned, unsigned char>::const_iterator const it = g_PlayerVisitMap.find(id);
    if (it == g_PlayerVisitMap.end())
        return false;
    *outFlags = it->second;
    return true;
}

// Retail: 0x004c4e00
void SetPlayerVisitFlags(unsigned id, unsigned char flags, bool notifyServer)
{
    std::map<unsigned, unsigned char>::iterator const found = g_PlayerVisitMap.find(id);
    if (found != g_PlayerVisitMap.end() &&
        static_cast<unsigned char>(found->second & flags) == flags)
        return;

    // Insert, then a plain store, not an OR with what was there.
    std::pair<std::map<unsigned, unsigned char>::iterator, bool> const inserted =
        g_PlayerVisitMap.insert(std::make_pair(id, static_cast<unsigned char>(0)));
    inserted.first->second = flags;

    if (!notifyServer)
        return;
    // A visited-state block of one visit for IServer::SetVisitedState.
    OneVisitBlock block;
    block.Header.Count = 1;
    block.Visit.ID = id;
    block.Visit.VisitFlags = flags;
    g_Server->SetVisitedState(GetPlayerConnectionID(), reinterpret_cast<unsigned char*>(&block),
                              sizeof(block));
}

void ClearPlayerVisitMap()
{
    // The map clear PreConnectReset and TeardownConnectLists inline.
    g_PlayerVisitMap.clear();
}

void ClearPlayerShipArchAndHealth()
{
    // PreConnectReset only: two plain stores, not the setters.
    g_PlayerShipArchetypeID = 0;
    g_PlayerHealthScale = 0.0f;
}

// Retail: 0x004c4000
void SetPlayerCollisionGroupHealth(unsigned short id, float health)
{
    // The counter is bumped whether or not one matched.
    for (std::list<CollisionGroupDesc>::iterator it = g_PlayerCollisionGroups.begin();
         it != g_PlayerCollisionGroups.end(); ++it)
    {
        if (it->ID == id)
        {
            it->Health = health;
            break;
        }
    }
    ++g_CollisionListGeneration;
}

// Retail: 0x004c4a10
void SetPlayerLocationID(unsigned locationID)
{
    g_PlayerLocationID = locationID;
}

// Retail: 0x004c4a20
float const* GetPlayerLastPosition()
{
    return &g_PlayerLastPosition.x;
}

// Retail: 0x004c4a30
void SetPlayerLastPosition(float const* position)
{
    g_PlayerLastPosition = {position[0], position[1], position[2]};
}

// Retail: 0x004c4a50
float const* GetPlayerLastOrientation()
{
    return g_PlayerLastOrientation;
}

// Retail: 0x004c4a60
void SetPlayerLastOrientation(float const* orientation)
{
    for (int index = 0; index < 9; ++index)
        g_PlayerLastOrientation[index] = orientation[index];
}

bool ApplyCharacterSelectEquipFields(CharacterSet::CharacterInfo const* charInfo)
{
    // The extract tail of the login manager's character select, after the
    // IServer::CharacterSelect wait succeeds.
    if (charInfo == nullptr)
        return false;

    SetPlayerVoiceID(charInfo->VoiceID);
    SetPlayerHealthScale(charInfo->HullStatus);
    SetPlayerShipArchetypeID(charInfo->ShipArchetype);

    // The collision groups, then the record's own EquipDescList is list-assigned into the
    // client singleton.
    SyncPlayerCollisionGroupList(charInfo->CollisionGroups);
    SyncPlayerEquipDescList(charInfo->Equipment);

    SetPlayerCredits((unsigned)charInfo->Money, 1);

    SetPlayerBaseCostume(charInfo->BaseCostume);
    SetPlayerComCostume(charInfo->ComCostume);

    unsigned baseID = charInfo->BaseID;
    if ((baseID & FLIDMaker::ID_VALUE_MASK) != 0)
    {
        SetPlayerStarSystemID(0);
        SetPlayerBaseID(baseID);
    }
    else
    {
        SetPlayerBaseID(0);
        SetPlayerStarSystemID(charInfo->SystemID);
    }

    SetPlayerLocationID(charInfo->LocationID);

    // An empty name is the _Nullstr, i.e. L"". The original copies it with an unbounded wcscpy
    // into the 24 wchars; the port cuts a longer name at 23 characters.
    wchar_t const* const name = charInfo->Name.c_str();
    size_t const nameLength = wcslen(name);
    if (nameLength < 24)
    {
        wcscpy(g_PlayerCharacterName, name);
    }
    else
    {
        wmemcpy(g_PlayerCharacterName, name, 23);
        g_PlayerCharacterName[23] = L'\0';
    }

    return true;
}

bool IsCharacterInfoPlayable(CharacterSet::CharacterInfo const* charInfo)
{
    // Port-only. ApplyCharacterSelectEquipFields takes the record's base, or without one its
    // system, and its ship archetype as they are; one the client's universe or archetype data
    // lacks faults later (SetPlayerBaseID reads the base's system through null, StarSysEnter the
    // system, SpawnPlayerShip the ship).
    if ((charInfo->BaseID & FLIDMaker::ID_VALUE_MASK) != 0)
    {
        if (Universe::GetBase(charInfo->BaseID) == nullptr)
            return false;
    }
    else if (Universe::GetSystem(charInfo->SystemID) == nullptr)
    {
        return false;
    }
    if ((charInfo->ShipArchetype & FLIDMaker::ID_VALUE_MASK) != 0 &&
        Archetype::GetShip(charInfo->ShipArchetype) == nullptr)
        return false;
    return true;
}

// Works on the login manager; reached from the IClient character-info handler.
// Retail: 0x005aa9c0
void CharacterSelectReceiveCharacterInfo(CharacterSet const& set)
{
    g_LoginMgr.SetCharacterInfoArrived(1);

    // Each record is copied into a fresh one (the constructor inlined) and appended. The node's
    // Data is used without a null test.
    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    while (set.Characters.Traverse(node, true))
    {
        CharacterSet::CharacterInfo const* source = node->Data;
        CharacterSet::CharacterInfo* copy = new CharacterSet::CharacterInfo();
        copy->ID = source->ID;
        copy->IsRestart = source->IsRestart;
        copy->IsAutoSave = source->IsAutoSave;
        copy->Name = source->Name;
        copy->Description = source->Description;
        copy->DescripStrID = source->DescripStrID;
        copy->TimestampLow = source->TimestampLow;
        copy->TimestampHigh = source->TimestampHigh;
        copy->ShipArchetype = source->ShipArchetype;
        copy->Money = source->Money;
        copy->NumKills = source->NumKills;
        copy->NumMissionSuccesses = source->NumMissionSuccesses;
        copy->NumMissionFailures = source->NumMissionFailures;
        copy->HullStatus = source->HullStatus;
        copy->Equipment = source->Equipment;
        copy->CollisionGroups = source->CollisionGroups;
        copy->SystemID = source->SystemID;
        copy->BaseID = source->BaseID;
        copy->LocationID = source->LocationID;
        copy->VoiceID = source->VoiceID;
        copy->Rank = source->Rank;
        copy->ComCostume.CopyFrom(&source->ComCostume);
        copy->BaseCostume.CopyFrom(&source->BaseCostume);
        g_LoginMgr.Characters.Append(copy);
    }

    g_LoginMgr.SaveFailureCount = set.SaveFailureCount;
}

wchar_t* GetPlayerCharacterName()
{
    return g_PlayerCharacterName;
}

void NotifyCharacterSelectComplete(ServerCharSelectVerifiedInfo const& response)
{
    // CLoginMgr::OnCharacterSelectResponse after its first store (the completion flag). The
    // response is read without a null test.
    SetPlayerRepVibe(response.VibeHandle);

    if (!SinglePlayer())
    {
        Reputation::Vibe::SetClientID(response.VibeHandle, GetPlayerConnectionID());
    }

    // Both paths store the server time into the client clock double UpdateClientTiming advances
    // every frame (FrameTimer.cpp), copied bit for bit.
    double clientTime = 0.0;
    memcpy(&clientTime, &response.ServerTime, sizeof(clientTime));
    SeedClientAccumulatedTime(clientTime);
}
