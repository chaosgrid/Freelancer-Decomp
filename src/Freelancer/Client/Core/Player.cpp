// Getters and setters of the player state (equipment list, ship archetype, costume, voice, rank,
// base and system ids), the rank refresh request, the loadout requests to the server and the
// CharacterSelect hand-off. Declared in Player.h.
//
// Retail: freelancer.exe, Client\nn\Player.cpp (FUN_004c3e10 and neighbours).

#include "Player.h"
#include "Common/GoodList.h"

#include "Server/CharacterSet.h"
#include "Common/FLIDMaker.h"
#include "Common/NewCharDB.h"
#include "Common/Reputation.h" // Reputation::Vibe::SetClientID
#include "Server/Pub.h"
#include "Server/IServer.h" // IServer::SetVisitedState
#include "RPC/IClientArgs.h" // ServerCharSelectVerifiedInfo
#include "Common/CmnMisc.h"       // SinglePlayer
#include "Common/Universe.h"
#include "DACOM/DACOM.h"       // FDUMP
#include "GameFlow/ObjectShip.h" // GFObjectShip (FUN_00446be0) and its equipment entry points
#include "FrameTimer.h"    // SeedClientAccumulatedTime (DAT_0067ecd8)
#include "Network/LoginMgr.h"   // g_LoginMgr (DAT_0067e7b8)
#include "Interface/UISounds.h" // PlayOrRewindUISoundSlot (FUN_005645c0)
#include "Space/PlayerSpawn.h" // GetPlayerConnectionID (DAT_00673344)
#include "Common/EqObjArchetype.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include <map>

// Types and helpers local to this file.
namespace
{
    // DAT_00672960 — client EquipDescList singleton (a std::list<EquipDesc>, as in retail).
    EquipDescList g_PlayerEquipDescList;

    // DAT_0067296c — collision-group desc list (retail std::list at EquipDescList+0xc area).
    std::list<CollisionGroupDesc> g_PlayerCollisionGroups;

    // DAT_0067337c — selected ship archetype id.
    unsigned g_PlayerShipArchetypeID = 0;

    // DAT_00673380 — relative health scale (1.0 = full). Retail .bss (zero at load); written only
    // by FUN_004c4a80 (= 0) and FUN_004c4f80.
    float g_PlayerHealthScale = 0.0f;

    // DAT_00673364 — credits.
    unsigned g_PlayerCredits = 0;

    // DAT_00673368 / DAT_0067336c / DAT_00673370 -- the kill, mission-success and
    // mission-failure counts IClient slots 78..80 store through FUN_004c4d70 / 80 / 90. The
    // exe has no reader of any of the three; uninitialised .data, so zero at load.
    unsigned g_PlayerNumKills = 0;
    unsigned g_PlayerMissionSuccesses = 0;
    unsigned g_PlayerMissionFailures = 0;

    // DAT_00673360 -- the character's voice (CharacterInfo +0x26c, FUN_004c4660); the ship
    // spawn reads it into CreateParms::VoiceId (FUN_004c4650).
    unsigned g_PlayerVoiceID = 0;

    // DAT_0067338c — the player's rank level (FUN_004c55d0 / FUN_004c55e0); -1 while a
    // RequestRankLevel answer is pending (FUN_004c55f0).
    int g_PlayerRankLevel = 0;

    // DAT_0061226c -- the player's reputation vibe, from the character-select response
    // (FUN_004c4680); read through FUN_004c4670 into CreateParms::VibeId and the reputation
    // lookups.
    int g_PlayerRepVibe = -1;

    // DAT_00673354 / DAT_00673358 — star system / base (FUN_004c4840/4910).
    unsigned g_PlayerStarSystemID = 0;
    unsigned g_PlayerBaseID = 0;

    // DAT_0067335c -- the location (CharacterInfo +0x268) the character stands in
    // (FUN_004c4a10 / FUN_004c4a00).
    unsigned g_PlayerLocationID = 0;

    // DAT_006732e4..ec / DAT_006732c0..e0 -- the player ship's last position and orientation,
    // written by the space frame through FUN_004c4a30 / FUN_004c4a60.
    Vector g_PlayerLastPosition = {};
    float g_PlayerLastOrientation[9] = {};

    // DAT_006728e4 / DAT_00672918 -- the selected character's comm and base Costume
    // (FUN_004c3d80 / FUN_004c3d20), back to back as in retail.
    struct PlayerCostumes
    {
        Costume com;  // DAT_006728e4
        Costume base; // DAT_00672918
    };
    static_assert(sizeof(Costume) == 0x34, "Costume 0x34");
    PlayerCostumes g_PlayerCostumes = {};

    // DAT_00673384 / DAT_00673388 — generation counters bumped by equip/collision sync.
    unsigned g_EquipListGeneration = 0;
    unsigned g_CollisionListGeneration = 0;

    // DAT_006732f0 -- 0x30 bytes up to DAT_00673320: the selected character's name.
    wchar_t g_PlayerCharacterName[24] = {};

    // DAT_00673320 -- the player's visit map: system (or object) id -> visit flags (retail VC6
    // std::map<unsigned, unsigned char>: head DAT_00673324, size DAT_00673330, node key +0xc,
    // value +0x10). Built by the static initialiser LAB_004c39d0 (FUN_004c5a10) and destroyed by
    // its atexit entry LAB_004c3a00; a namespace-scope std::map has the same lifetime.
    std::map<unsigned, unsigned char> g_PlayerVisitMap;

    // The body FUN_004c3d20 and FUN_004c3d80 share: the four part dwords, the accessory count
    // (+0x30) stored as it is, then that many accessory dwords from +0x10, the signed loop bound
    // re-read from the stored count on every pass. No null test, and the accessories past the
    // count keep their old values. Retail: no clamp to the eight accessory slots; a ninth copies
    // the count over itself and later ones run on past the costume (from the comm costume into
    // the base one).
    void CopyCostume(Costume& out, Costume const& source)
    {
        out.m_PartIDs[0] = source.m_PartIDs[0];
        out.m_PartIDs[1] = source.m_PartIDs[1];
        out.m_PartIDs[2] = source.m_PartIDs[2];
        out.m_PartIDs[3] = source.m_PartIDs[3];
        out.m_AccessoryCount = source.m_AccessoryCount;
        unsigned* const outWords = out.m_AccessoryIDs;
        unsigned const* const sourceWords = source.m_AccessoryIDs;
        for (int index = 0; index < (int)out.m_AccessoryCount; ++index)
            outWords[index] = sourceWords[index];
    }

    // The three members FUN_005aa9c0 writes live on the connect context itself,
    // g_LoginMgr (DAT_0067e7b8, LoginMgr.h): Characters (+0x1b4), SaveFailureCount
    // (+0x1cc) and m_CharacterInfoArrived (+0x1d4).
} // namespace

unsigned GetPlayerShipArchetypeIDRetail()
{
    return g_PlayerShipArchetypeID;
}

EquipDescList& GetPlayerEquipDescListRetail()
{
    return g_PlayerEquipDescList;
}

unsigned GetPlayerEquipRevisionRetail()
{
    // FUN_004c4f90.
    return g_EquipListGeneration;
}

unsigned GetPlayerCollisionRevisionRetail()
{
    // FUN_004c4fa0.
    return g_CollisionListGeneration;
}

bool ModifyPlayerEquipRetail(unsigned short id, CacheString const* hardpoint, int count,
                             float health, unsigned char equipped)
{
    // FUN_004c43d0 (cdecl). Caller: FUN_004c4540 (ReqModifyPlayerEquipRetail, below).
    EquipDesc* const item = g_PlayerEquipDescList.FindEquipmentItem(id);
    if (item == nullptr)
        return false;
    ++g_EquipListGeneration; // DAT_00673384

    // The same hardpoint (pointer compare): update the item where it is.
    if (item->m_Hardpoint == hardpoint->m_Value)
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
    int const added = g_PlayerEquipDescList.AddEquipmentItem(moved, ArchIsCombinable(moved.m_ArchID));

    // The GF ObjectShip singleton (FUN_00446be0, DAT_00668a9c): FUN_00447850 / FUN_004477d0.
    CObjectShip* const ship = GFObjectShip();
    if (ship == nullptr)
        return true;

    ship->UnmountEquipment(removed, moved.m_ArchID, moved.m_ID,
                           reinterpret_cast<CacheString const*>(&moved.m_Hardpoint),
                           (unsigned)moved.m_Count);
    ship->MountEquipment(added, moved.m_ArchID, moved.m_ID, hardpoint, count, health);
    return true;
}

EquipDesc* FindPlayerNonMissionEquipRetail(unsigned archID)
{
    // FUN_004c45d0.
    EquipDesc* desc = g_PlayerEquipDescList.TraverseEquipmentType(archID, nullptr);
    while (desc != nullptr)
    {
        if (!desc->m_Mission)
        {
            return desc;
        }
        desc = g_PlayerEquipDescList.TraverseEquipmentType(archID, desc);
    }
    return nullptr;
}

void AddPlayerEquipRetail(unsigned char unusedFlag, EquipDesc const* desc)
{
    // FUN_004c4170 (cdecl). The first argument is never read.
    (void)unusedFlag;
    // Bumped before anything else.
    ++g_EquipListGeneration;
    int const added = g_PlayerEquipDescList.AddEquipmentItem(*desc, ArchIsCombinable(desc->m_ArchID));
    // FUN_004477d0 on the GF ObjectShip singleton.
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
    {
        ship->MountEquipment(added, desc->m_ArchID, desc->m_ID,
                             reinterpret_cast<CacheString const*>(&desc->m_Hardpoint), desc->m_Count,
                             desc->m_Health);
    }
}

bool RemovePlayerEquipRetail(unsigned char unusedFlag, unsigned short id, int count)
{
    // FUN_004c4320 (cdecl). The first argument is never read.
    (void)unusedFlag;
    EquipDesc* const item = g_PlayerEquipDescList.FindEquipmentItem(id);
    if (item == nullptr)
        return false;
    // The item is copied before it goes.
    EquipDesc const removed(*item);
    ++g_EquipListGeneration;
    int const removedIndex = g_PlayerEquipDescList.RemoveEquipmentItem(id, count);
    // FUN_00447850 on the GF ObjectShip singleton, with the call's Count.
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
    {
        ship->UnmountEquipment(removedIndex, removed.m_ArchID, removed.m_ID,
                               reinterpret_cast<CacheString const*>(&removed.m_Hardpoint),
                               (unsigned)count);
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
// The player's loadout requests to the server (0x004c3df0..0x004c4f50)
// ---------------------------------------------------------------------------------------------

bool IsPlayerDockedRetail()
{
    // FUN_004c4810.
    return (GetPlayerBaseIDRetail() & 0x3fffffff) != 0;
}

void ReqPlayerEquipmentRetail(EquipDescList const* list)
{
    // FUN_004c4040 (cdecl): g_Server slot 28 (+0x70); g_Server is not null-tested.
    g_Server->ReqEquipment(*list, GetPlayerConnectionID());
}

bool ReqModifyPlayerEquipRetail(unsigned short id, CacheString const* hardpoint, int count,
                                float health, unsigned char equipped)
{
    // FUN_004c4540 (cdecl): g_Server slot 32 (+0x80), then the local copy.
    g_Server->ReqModifyItem(id, hardpoint->m_Value, count, health, equipped,
                            GetPlayerConnectionID());
    return ModifyPlayerEquipRetail(id, hardpoint, count, health, equipped);
}

void ReqPlayerShipArchRetail(unsigned archID)
{
    // FUN_004c3df0 (cdecl): g_Server slot 25 (+0x64); g_Server is not null-tested.
    g_Server->ReqShipArch(archID, GetPlayerConnectionID());
}

void ReqPlayerHullStatusRetail(float health)
{
    // FUN_004c4f50 (cdecl): g_Server slot 26 (+0x68); the float goes through as a dword.
    g_Server->ReqHullStatus(health, GetPlayerConnectionID());
}

void ReqPlayerCollisionGroupsRetail(std::list<CollisionGroupDesc> const* groups)
{
    // FUN_004c3f10 (cdecl): g_Server slot 27 (+0x6c) with the list by reference.
    g_Server->ReqCollisionGroups(*groups, GetPlayerConnectionID());
}

void ReqPlayerCashRetail(int cash)
{
    // FUN_004c4cc0 (cdecl): g_Server slot 33 (+0x84).
    g_Server->ReqSetCash(cash, GetPlayerConnectionID());
}

void ReqPlayerSpendCashRetail(int amount)
{
    // FUN_004c4d50 (cdecl): g_Server slot 34 (+0x88) with the amount negated.
    g_Server->ReqChangeCash(-amount, GetPlayerConnectionID());
}

void ReqPlayerGainCashRetail(int amount)
{
    // FUN_004c4d30 (cdecl): g_Server slot 34 (+0x88) with the amount as given.
    g_Server->ReqChangeCash(amount, GetPlayerConnectionID());
}

void ReqAddPlayerItemOnHardpointRetail(unsigned archID, CacheString const* hardpoint, float health)
{
    // FUN_004c41d0 (cdecl): g_Server slot 30 (+0x78) -- (ArchId, *Hardpoint, 1, Health, 1,
    // DAT_00673344).
    g_Server->ReqAddItem(archID, hardpoint->m_Value, 1, health, true, GetPlayerConnectionID());
}

void ReqAddPlayerMountedCargoRetail(unsigned archID, float health)
{
    // FUN_004c4200 (cdecl): slot 30 -- (ArchId, CARGO_BAY_HP_NAME, 1, Health, 1, DAT_00673344).
    g_Server->ReqAddItem(archID, EquipDesc::CARGO_BAY_HP_NAME.m_Value, 1, health, true,
                         GetPlayerConnectionID());
}

void ReqAddPlayerCargoRetail(unsigned archID, int count, float health)
{
    // FUN_004c4230 (cdecl): slot 30 -- (ArchId, CARGO_BAY_HP_NAME, Count, Health, 0,
    // DAT_00673344).
    g_Server->ReqAddItem(archID, EquipDesc::CARGO_BAY_HP_NAME.m_Value, count, health, false,
                         GetPlayerConnectionID());
}

bool ReqRemovePlayerEquipRetail(unsigned short id, int count)
{
    // FUN_004c4260 (cdecl): g_Server slot 31 (+0x7c).
    g_Server->ReqRemoveItem(id, count, GetPlayerConnectionID());
    // FUN_004c4320's body, inlined in retail.
    return RemovePlayerEquipRetail(0, id, count);
}

std::list<CollisionGroupDesc>& GetPlayerCollisionGroupListRetail()
{
    return g_PlayerCollisionGroups;
}

unsigned const* GetPlayerComCostumePartsRetail()
{
    // FUN_004c3de0 hands out &DAT_006728e4 itself.
    return g_PlayerCostumes.com.m_PartIDs;
}

int GetPlayerComCostumeAccessoryCountRetail()
{
    return (int)g_PlayerCostumes.com.m_AccessoryCount;
}

unsigned const* GetPlayerComCostumeAccessoriesRetail()
{
    return g_PlayerCostumes.com.m_AccessoryIDs;
}

unsigned GetPlayerVoiceIDRetail()
{
    return g_PlayerVoiceID;
}

int GetPlayerRepVibeRetail()
{
    return g_PlayerRepVibe;
}

float GetPlayerHealthScaleRetail()
{
    return g_PlayerHealthScale;
}

int GetPlayerRankLevelRetail()
{
    // FUN_004c55d0.
    return g_PlayerRankLevel;
}

void SetPlayerRankLevelRetail(int level)
{
    // FUN_004c55e0 (cdecl).
    g_PlayerRankLevel = level;
}

// FUN_004c55f0 -- the rank level becomes -1 (pending) and the server is asked for it again;
// NN_ShipTrader::Update notices the change.
void HUDMessageQueueRequestRankRefresh()
{
    // No null test on g_Server.
    SetPlayerRankLevelRetail(-1);
    unsigned char data[4] = {0, 0, 0, 0};
    g_Server->RequestRankLevel(GetPlayerConnectionID(), data, 4);
}

unsigned GetPlayerCreditsRetail()
{
    return g_PlayerCredits;
}

unsigned GetPlayerStarSystemIDRetail()
{
    return g_PlayerStarSystemID;
}

unsigned GetPlayerBaseIDRetail()
{
    return g_PlayerBaseID;
}

unsigned GetPlayerLocationIDRetail()
{
    return g_PlayerLocationID;
}

void SetPlayerShipArchetypeIDRetail(unsigned shipArchID)
{
    // FUN_004c3e20 (cdecl).
    if (g_PlayerShipArchetypeID == shipArchID)
        return;

    // No generation counter here (DAT_00673388 is bumped by FUN_004c3f30 and FUN_004c4000
    // only).
    // Retail stores an id it cannot resolve after the ERROR (FUN_004c3e20); every later reader
    // of the player's ship archetype then reads through null. The port keeps the current ship
    // for such an id.
    Archetype::CShipArchetype* shipArch = nullptr;
    if ((shipArchID & 0x3fffffff) != 0)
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
    ship->SetEquipment(&g_PlayerEquipDescList);       // FUN_00448540
    ship->SetShipArchetype(g_PlayerShipArchetypeID); // FUN_00448680
    ship->RebuildModel();                             // FUN_00447210 (tail jump)
}

void SyncPlayerEquipDescListRetail(EquipDescList const& source)
{
    // FUN_004c4070 — the singleton list is emptied first, unconditionally (an inlined erase
    // loop; there is no EquipDescList::clear export), and only then assigned from Source when
    // Source is not the singleton itself.
    g_PlayerEquipDescList.m_Items.clear();
    if (&source != &g_PlayerEquipDescList)
        g_PlayerEquipDescList.m_Items = source.m_Items;
    ++g_EquipListGeneration;
}

void SyncPlayerCollisionGroupListRetail(std::list<CollisionGroupDesc> const& source)
{
    // FUN_004c3f30 (cdecl), with VC6 std::list::operator= inlined.
    if (&source != &g_PlayerCollisionGroups)
        g_PlayerCollisionGroups = source;
    ++g_CollisionListGeneration;
    // thunk_FUN_00447210 (tail jump).
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->RebuildModel();
}

void SetPlayerBaseCostumeRetail(Costume const& source)
{
    // FUN_004c3d20.
    CopyCostume(g_PlayerCostumes.base, source);
}

void SetPlayerComCostumeRetail(Costume const& source)
{
    // FUN_004c3d80.
    CopyCostume(g_PlayerCostumes.com, source);
}

void SetPlayerVoiceIDRetail(unsigned voiceID)
{
    g_PlayerVoiceID = voiceID;
}

void SetPlayerRepVibeRetail(int vibe)
{
    g_PlayerRepVibe = vibe;
}

void SetPlayerHealthScaleRetail(float scale)
{
    g_PlayerHealthScale = scale;
}

void SetPlayerCreditsRetail(unsigned credits, int fromCharacterSelect)
{
    // FUN_004c4cf0 (cdecl). Only the low byte of bFromCharacterSelect is tested. Otherwise
    // (IClient SETCASH) UI sound slot 0x26 plays only when the new amount is greater than the
    // old one, a signed compare.
    if (fromCharacterSelect == 0
        && (int)credits > (int)g_PlayerCredits)
        PlayOrRewindUISoundSlot(UI_SOUND_RECEIVE_MONEY);
    g_PlayerCredits = credits;
}

void SetPlayerNumKillsRetail(unsigned kills)
{
    // FUN_004c4d70.
    g_PlayerNumKills = kills;
}

void SetPlayerMissionSuccessesRetail(unsigned successes)
{
    // FUN_004c4d80.
    g_PlayerMissionSuccesses = successes;
}

void SetPlayerMissionFailuresRetail(unsigned failures)
{
    // FUN_004c4d90.
    g_PlayerMissionFailures = failures;
}

// Helpers local to this file.
namespace
{
    // The tail FUN_004c4840 and FUN_004c4910 share byte for byte: the system's own visit byte
    // (ISystem vt+0x48); with neither 0x80 nor 0x01 set, bit 0 is added and the result goes
    // through the body of FUN_004c4e00 with the server notification on.
    void MarkPlayerSystemVisited(unsigned systemID)
    {
        Universe::ISystem const* const system = Universe::GetSystem(systemID);
        if (system == nullptr)
            return;
        unsigned char flags = system->GetVisit();
        if ((flags & 0x81) != 0)
            return;
        flags = (unsigned char)(flags | VISIT_SHOWN);
        SetPlayerVisitFlagsRetail(g_PlayerStarSystemID, flags, true);
    }
} // namespace

void SetPlayerStarSystemIDRetail(unsigned systemID)
{
    // FUN_004c4840.
    g_PlayerStarSystemID = systemID;
    MarkPlayerSystemVisited(systemID);
}

void SetPlayerBaseIDRetail(unsigned baseID)
{
    // FUN_004c4910 (retail takes the id through a pointer). The base's system is IBase vt+0x10;
    // neither lookup is null-tested, as retail.
    g_PlayerBaseID = baseID;
    if ((baseID & 0x3fffffff) == 0)
        return;
    Universe::IBase* const base = Universe::GetBase(baseID);
    g_PlayerStarSystemID = base->m_SystemID;
    MarkPlayerSystemVisited(g_PlayerStarSystemID);
}

bool GetPlayerVisitFlagsRetail(unsigned id, unsigned char* outFlags, unsigned arg3,
                               unsigned arg4)
{
    // FUN_004c4da0: lower_bound (FUN_0052c7a0), then the key test. The third and fourth
    // arguments are never read.
    (void)arg3;
    (void)arg4;
    std::map<unsigned, unsigned char>::const_iterator const it = g_PlayerVisitMap.find(id);
    if (it == g_PlayerVisitMap.end())
        return false;
    *outFlags = it->second;
    return true;
}

void SetPlayerVisitFlagsRetail(unsigned id, unsigned char flags, bool notifyServer)
{
    // FUN_004c4e00. The find is FUN_00432240.
    std::map<unsigned, unsigned char>::iterator const found = g_PlayerVisitMap.find(id);
    if (found != g_PlayerVisitMap.end() &&
        static_cast<unsigned char>(found->second & flags) == flags)
        return;

    // Insert (FUN_0046d6d0), then a plain store, not an OR with what was there.
    std::pair<std::map<unsigned, unsigned char>::iterator, bool> const inserted =
        g_PlayerVisitMap.insert(std::make_pair(id, static_cast<unsigned char>(0)));
    inserted.first->second = flags;

    if (!notifyServer)
        return;
    // IServer vt+0x11c.
    unsigned char record[9];
    int const count = 1;
    memcpy(record, &count, sizeof(count));
    memcpy(record + 4, &id, sizeof(id));
    record[8] = flags;
    g_Server->SetVisitedState(GetPlayerConnectionID(), record, 9);
}

void ClearPlayerVisitMapRetail()
{
    // The map clear FUN_004c4a80 and FUN_004c4bc0 inline.
    g_PlayerVisitMap.clear();
}

void ClearPlayerShipArchAndHealthRetail()
{
    // FUN_004c4a80 only: two plain stores, not the setters.
    g_PlayerShipArchetypeID = 0;   // DAT_0067337c
    g_PlayerHealthScale = 0.0f;    // DAT_00673380
}

void SetPlayerCollisionGroupHealthRetail(unsigned short id, float health)
{
    // FUN_004c4000 (cdecl). The counter is bumped whether or not one matched.
    for (std::list<CollisionGroupDesc>::iterator it = g_PlayerCollisionGroups.begin();
         it != g_PlayerCollisionGroups.end(); ++it)
    {
        if (it->id == id)
        {
            it->health = health;
            break;
        }
    }
    ++g_CollisionListGeneration;
}

void SetPlayerLocationIDRetail(unsigned locationID)
{
    g_PlayerLocationID = locationID;
}

float const* GetPlayerLastPositionRetail()
{
    // FUN_004c4a20.
    return &g_PlayerLastPosition.x;
}

void SetPlayerLastPositionRetail(float const* position)
{
    // FUN_004c4a30.
    g_PlayerLastPosition = {position[0], position[1], position[2]};
}

float const* GetPlayerLastOrientationRetail()
{
    // FUN_004c4a50.
    return g_PlayerLastOrientation;
}

void SetPlayerLastOrientationRetail(float const* orientation)
{
    // FUN_004c4a60.
    for (int index = 0; index < 9; ++index)
        g_PlayerLastOrientation[index] = orientation[index];
}

void InitCreateParmsScratchRetail(void* parmsBytes)
{
    // FUN_0052e0a0 (thiscall, returns this) -- the exe's compiled CSimple::CreateParms default
    // constructor: +0x00..+0x58 zero except HitPts +0x0c = -1.0f and the matrix diagonal
    // +0x1c / +0x2c / +0x3c = 1.0f. No null test.
    unsigned* words = static_cast<unsigned*>(parmsBytes);
    for (int index = 0; index < 0x17; ++index)
        words[index] = 0;
    words[3] = 0xbf800000;  // -1.0f HitPts
    words[7] = 0x3f800000;
    words[0xb] = 0x3f800000;
    words[0xf] = 0x3f800000;
}

bool ApplyCharacterSelectEquipFields(CharacterSet::CharacterInfo const* charInfo)
{
    // FUN_005ab250's extract tail, after the IServer::CharacterSelect wait succeeds. The
    // record's retail offsets are on each line.
    if (charInfo == nullptr)
        return false;

    SetPlayerVoiceIDRetail(charInfo->voiceID);                     // +0x26c FUN_004c4660
    SetPlayerHealthScaleRetail(charInfo->hullStatus);              // +0x244 FUN_004c4f80
    SetPlayerShipArchetypeIDRetail(charInfo->shipArchetype);       // +0x230 FUN_004c3e20

    // +0x254 FUN_004c3f30, then +0x248 FUN_004c4070: the record's own EquipDescList is
    // list-assigned into the client singleton.
    SyncPlayerCollisionGroupListRetail(charInfo->collisionGroups);
    SyncPlayerEquipDescListRetail(charInfo->equipment);

    SetPlayerCreditsRetail((unsigned)charInfo->money, 1);    // +0x234 FUN_004c4cf0

    SetPlayerBaseCostumeRetail(charInfo->baseCostume);             // +0x2a8 FUN_004c3d20
    SetPlayerComCostumeRetail(charInfo->comCostume);               // +0x274 FUN_004c3d80

    unsigned baseID = charInfo->baseID;                            // +0x264
    if ((baseID & 0x3fffffff) != 0)
    {
        SetPlayerStarSystemIDRetail(0);
        SetPlayerBaseIDRetail(baseID);
    }
    else
    {
        SetPlayerBaseIDRetail(0);
        SetPlayerStarSystemIDRetail(charInfo->systemID);           // +0x260
    }

    SetPlayerLocationIDRetail(charInfo->locationID);               // +0x268 FUN_004c4a10

    // An empty name is the _Nullstr, i.e. L"". Retail copies it with an unbounded wcscpy into the
    // 24 wchars (005ab364); the port cuts a longer name at 23 characters.
    wchar_t const* const name = charInfo->name.c_str();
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
    // Port-only. ApplyCharacterSelectEquipFields (FUN_005ab250's tail) takes the record's
    // base, or without one its system, and its ship archetype as they are; one the client's
    // universe or archetype data lacks faults later (FUN_004c4910 reads the base's system
    // through null, StarSysEnter FUN_005545a0 the system, SpawnPlayerShip the ship).
    if ((charInfo->baseID & 0x3fffffff) != 0)
    {
        if (Universe::GetBase(charInfo->baseID) == nullptr)
            return false;
    }
    else if (Universe::GetSystem(charInfo->systemID) == nullptr)
    {
        return false;
    }
    if ((charInfo->shipArchetype & 0x3fffffff) != 0 &&
        Archetype::GetShip(charInfo->shipArchetype) == nullptr)
        return false;
    return true;
}

void CharacterSelectReceiveCharacterInfo(CharacterSet const& set)
{
    // FUN_005aa9c0 (thiscall on DAT_0067e7b8), reached from IClient slot 13 (LAB_005a8220).
    g_LoginMgr.m_CharacterInfoArrived = 1;

    // Each record is copied into a fresh one (operator new(0x2dc), the ctor inlined) and
    // appended (FUN_005ae700). The node's Data is used without a null test.
    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    while (set.characters.Traverse(node, true))
    {
        CharacterSet::CharacterInfo const* source = node->data;
        CharacterSet::CharacterInfo* copy = new CharacterSet::CharacterInfo();
        copy->id = source->id;
        copy->isRestart = source->isRestart;
        copy->isAutoSave = source->isAutoSave;
        copy->name = source->name;
        copy->description = source->description;
        copy->descripStrID = source->descripStrID;
        copy->timestampLow = source->timestampLow;
        copy->timestampHigh = source->timestampHigh;
        copy->shipArchetype = source->shipArchetype;
        copy->money = source->money;
        copy->numKills = source->numKills;
        copy->numMissionSuccesses = source->numMissionSuccesses;
        copy->numMissionFailures = source->numMissionFailures;
        copy->hullStatus = source->hullStatus;
        copy->equipment = source->equipment;
        copy->collisionGroups = source->collisionGroups;
        copy->systemID = source->systemID;
        copy->baseID = source->baseID;
        copy->locationID = source->locationID;
        copy->voiceID = source->voiceID;
        copy->rank = source->rank;
        copy->comCostume.CopyFrom(&source->comCostume);   // FUN_0053c250
        copy->baseCostume.CopyFrom(&source->baseCostume); // FUN_0053c250
        g_LoginMgr.m_Characters.Append(copy);
    }

    // +0x1cc = the set's +0x14.
    g_LoginMgr.m_SaveFailureCount = set.saveFailureCount;
}

wchar_t* GetPlayerCharacterNameRetail()
{
    return g_PlayerCharacterName;
}

void NotifyCharacterSelectComplete(ServerCharSelectVerifiedInfo const& response)
{
    // FUN_005ab380 after its first store (CLoginMgr+0x21c = 1, done by
    // CLoginMgr::OnCharacterSelectResponse). The response is read without a null test.
    SetPlayerRepVibeRetail(response.vibeHandle); // FUN_004c4680

    if (!SinglePlayer())
    {
        Reputation::Vibe::SetClientID(response.vibeHandle, GetPlayerConnectionID());
    }

    // Both paths store the server time into DAT_0067ecd8 / DAT_0067ecdc, the low and high dwords of
    // the client clock double FUN_005b2360 advances every frame (FrameTimer.cpp), copied bit
    // for bit.
    double clientTime = 0.0;
    memcpy(&clientTime, &response.serverTime, sizeof(clientTime));
    SeedClientAccumulatedTime(clientTime);
}
