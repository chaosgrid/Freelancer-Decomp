// The client's player state: equipment list, ship archetype, health, credits, rank, base, star
// system and location ids, costume, voice, visit map and last position, with their getters and
// setters, the rank refresh request, and the extractors CharacterSelect calls when it completes.
//
// SpawnPlayerShip reads the same globals when building CShip::CreateParms.
//
// Retail: freelancer.exe, Client\nn\Player.cpp, with the CharacterSelect hand-off of the login
// manager.

#pragma once

#include "Common/Archetype.h"
#include "Server/CharacterSet.h"

#include <list>

// --- Getters ---
unsigned GetPlayerShipArchetypeID();
EquipDescList& GetPlayerEquipDescList();
unsigned GetPlayerEquipRevision();
unsigned GetPlayerCollisionRevision();
// Set the hardpoint / count / health / equipped state of the player's item id in the equipment
// list (moving it to another hardpoint re-adds it); false when there is no such item. Bumps the
// equipment revision.
bool ModifyPlayerEquip(unsigned short id, CacheString const* hardpoint, int count,
                             float health, unsigned char equipped);
// The first entry of the equipment list with this archetype id whose Mission flag is clear;
// null when there is none. Callers include HUD_Status.
EquipDesc* FindPlayerNonMissionEquip(unsigned archID);
// (The first argument is never read.) Remove count of the player's item id from the equipment
// list (EquipDescList::RemoveEquipmentItem), bumping the equipment revision; false when there is
// no such item, then the GF ObjectShip unmount notify. Callers include the launcher fire and six
// IClient handlers.
bool RemovePlayerEquip(unsigned char unusedFlag, unsigned short id, int count);
// (The first argument is never read.) Bump the equipment revision, add desc to the equipment
// list (combined when ArchIsCombinable), then the GF ObjectShip mount notify. Callers: two
// IClient handlers.
void AddPlayerEquip(unsigned char unusedFlag, EquipDesc const* desc);
std::list<CollisionGroupDesc>& GetPlayerCollisionGroupList();
// The comm costume (GetPlayerComCostumeParts hands out its address): the four part ids, the
// accessory count and the accessory ids.
unsigned const* GetPlayerComCostumeParts();
int GetPlayerComCostumeAccessoryCount();
unsigned const* GetPlayerComCostumeAccessories();
unsigned GetPlayerVoiceID();
int GetPlayerRepVibe();
float GetPlayerHealthScale();
int GetPlayerRankLevel();
void SetPlayerRankLevel(int level);
// The rank level = -1, then IServer::RequestRankLevel. Called by the CNNDealer constructor and
// CNNShipTrader::Create.
void HUDMessageQueueRequestRankRefresh();
unsigned GetPlayerCredits();
unsigned GetPlayerStarSystemID();
unsigned GetPlayerBaseID();
unsigned GetPlayerLocationID();

// --- Setters / sync (CharacterSelect field extractors) ---
void SetPlayerShipArchetypeID(unsigned shipArchID);
void SyncPlayerEquipDescList(EquipDescList const& source);
void SyncPlayerCollisionGroupList(std::list<CollisionGroupDesc> const& source);
void SetPlayerBaseCostume(Costume const& source);
void SetPlayerComCostume(Costume const& source);
void SetPlayerVoiceID(unsigned voiceID);
void SetPlayerRepVibe(int vibe);
void SetPlayerHealthScale(float scale);
void SetPlayerCredits(unsigned credits, int fromCharacterSelect);
void SetPlayerNumKills(unsigned kills);
void SetPlayerMissionSuccesses(unsigned successes);
void SetPlayerMissionFailures(unsigned failures);
void SetPlayerStarSystemID(unsigned systemID);
void SetPlayerBaseID(unsigned baseID);
void SetPlayerLocationID(unsigned locationID);

// The player ship's last position (3 floats) and orientation (9 floats), refreshed every space
// frame from the watched ship.
float const* GetPlayerLastPosition();
void SetPlayerLastPosition(float const* position);
float const* GetPlayerLastOrientation();
void SetPlayerLastOrientation(float const* orientation);

// Apply CharacterSelect response fields (the extract tail of the login manager's character
// select) from one record of the character list (src/include/Server/CharacterSet.h). Returns
// false if charInfo is null. Does NOT call IServer::CharacterSelect / wait.
bool ApplyCharacterSelectEquipFields(CharacterSet::CharacterInfo const* charInfo);

// Port-only: true when the record's base (or, without one, its system) and its ship archetype
// (0 = none) are in the client's universe and archetype data.
bool IsCharacterInfoPlayable(CharacterSet::CharacterInfo const* charInfo);

// The IClient handler of FLPACKET_SERVER_CHARACTERINFO on the login manager: mark the list as
// arrived, append a deep copy of every record to the login manager's list and keep the set's
// SaveFailureCount.
void CharacterSelectReceiveCharacterInfo(CharacterSet const& set);

// CLoginMgr::OnCharacterSelectResponse after the completion flag: the player's reputation vibe,
// Reputation::Vibe::SetClientID (multiplayer only), the client clock.
struct ServerCharSelectVerifiedInfo;
void NotifyCharacterSelectComplete(ServerCharSelectVerifiedInfo const& response);

// The name of the selected character (wcscpy'd by ApplyCharacterSelectEquipFields; read by
// EnterState case 19 and directly by three other readers).
wchar_t* GetPlayerCharacterName();

// The player's visit map (system / object id -> visit flags).
// The id's flags into *outFlags; false (nothing written) when the id has no entry. All 33 call
// sites pass four arguments. The last two mark the kind of id and are not read by the body: the
// zone lookups pass (1, 0), two faction lookups (the player info reputation list and the
// camera's affiliation pass) (0, 1), every other call (0, 0), one faction lookup included.
bool GetPlayerVisitFlags(unsigned id, unsigned char* outFlags, unsigned isZone,
                               unsigned isFaction);
// Unless the entry already carries every bit of flags, store flags as the entry's value (a
// store, not an OR) and, with notifyServer, send IServer::SetVisitedState one
// {count 1, id, flags} record.
void SetPlayerVisitFlags(unsigned id, unsigned char flags, bool notifyServer);
// The map clear PreConnectReset / TeardownConnectLists inline (not a function of its own in the
// original).
void ClearPlayerVisitMap();
// The two stores PreConnectReset inlines: ship archetype id = 0 and health scale = 0 -- plain
// stores, not SetPlayerShipArchetypeID / SetPlayerHealthScale. Not a function of its own in the
// original.
void ClearPlayerShipArchAndHealth();
// The health of the player's collision group id, then the collision revision bumped (also when
// there is no such group). Caller: one IClient handler.
void SetPlayerCollisionGroupHealth(unsigned short id, float health);

// --- The player's loadout requests -----------------------------------------------------------
// The original places them among the player-state accessors in Player.cpp, next to the counters
// they touch.

// The player is docked: the base id has a value bit set (FLIDMaker::ID_VALUE_MASK).
bool IsPlayerDocked();
// g_Server->ReqEquipment(*list, player connection).
void ReqPlayerEquipment(EquipDescList const* list);
// g_Server->ReqModifyItem with the same arguments, then ModifyPlayerEquip, whose result it
// returns.
bool ReqModifyPlayerEquip(unsigned short id, CacheString const* hardpoint, int count,
                                float health, unsigned char equipped);
// g_Server->ReqShipArch(archID, player connection).
void ReqPlayerShipArch(unsigned archID);
// g_Server->ReqHullStatus(health, player connection).
void ReqPlayerHullStatus(float health);
// g_Server->ReqCollisionGroups(*groups, player connection).
void ReqPlayerCollisionGroups(std::list<CollisionGroupDesc> const* groups);
// g_Server->ReqSetCash(cash, player connection).
void ReqPlayerCash(int cash);
// g_Server->ReqChangeCash(-amount, player connection).
// Callers: CNNRepair, the dealer purchase (BuyFromDealer).
void ReqPlayerSpendCash(int amount);
// g_Server->ReqChangeCash(amount, player connection).
// Caller: the sale (SellSelected).
void ReqPlayerGainCash(int amount);
// g_Server->ReqAddItem(archID, hardpoint->Value, 1, health, true, player connection): one item
// mounted on hardpoint.
void ReqAddPlayerItemOnHardpoint(unsigned archID, CacheString const* hardpoint, float health);
// ReqAddItem(archID, EquipDesc::CARGO_BAY_HP_NAME, 1, health, true, player connection): one
// item into the cargo bay, mounted.
void ReqAddPlayerMountedCargo(unsigned archID, float health);
// ReqAddItem(archID, EquipDesc::CARGO_BAY_HP_NAME, count, health, false, player connection):
// count into the cargo bay, not mounted.
void ReqAddPlayerCargo(unsigned archID, int count, float health);
// g_Server->ReqRemoveItem(id, count, player connection), then the local removal (inlined in
// the original; RemovePlayerEquip here).
bool ReqRemovePlayerEquip(unsigned short id, int count);
