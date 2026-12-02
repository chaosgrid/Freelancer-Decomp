// The client's player state: equipment list, ship archetype, health, credits, rank, base, star
// system and location ids, costume, voice, visit map and last position, with their getters and
// setters, the rank refresh request, and the extractors CharacterSelect calls when it completes.
//
// SpawnPlayerShip reads the same globals when building CShip::CreateParms.
//
// Retail: freelancer.exe, the player-state globals (FUN_004c4670..FUN_004c58b0, CharacterSelect
// hand-off FUN_005ab250, FUN_0054b520).

#pragma once

#include "Common/Archetype.h"
#include "Common/Goods.h"
#include "Server/CharacterSet.h"

#include <list>

// --- Getters (retail FUN_004c3e10 / 4060 / 3f00 / 3de0 / 4650 / 4670 / 4f70 / 4830) ---
unsigned GetPlayerShipArchetypeIDRetail();          // FUN_004c3e10 → DAT_0067337c
EquipDescList& GetPlayerEquipDescListRetail();      // FUN_004c4060 → DAT_00672960
unsigned GetPlayerEquipRevisionRetail();            // FUN_004c4f90 → DAT_00673384
unsigned GetPlayerCollisionRevisionRetail();        // FUN_004c4fa0 → DAT_00673388
// FUN_004c43d0 (cdecl) -- set the hardpoint / count / health / equipped state of the player's
// item Id in DAT_00672960 (moving it to another hardpoint re-adds it); false when there is no
// such item. Bumps DAT_00673384.
bool ModifyPlayerEquipRetail(unsigned short id, CacheString const* hardpoint, int count,
                             float health, unsigned char equipped);
// FUN_004c45d0 (cdecl) -- the first entry of DAT_00672960 with this archetype id whose
// bMission (+0x18) is clear; null when there is none. Callers include HUD_Status.
EquipDesc* FindPlayerNonMissionEquipRetail(unsigned archID);
// FUN_004c4320 (cdecl; the first argument is never read) -- remove Count of the player's item
// Id from DAT_00672960 (EquipDescList::remove_equipment_item), bumping DAT_00673384; false when
// there is no such item, then the ObjectShip unmount notify (FUN_00446be0 / FUN_00447850).
// Callers include the launcher fire and six IClient handlers.
bool RemovePlayerEquipRetail(unsigned char unusedFlag, unsigned short id, int count);
// FUN_004c4170 (cdecl; the first argument is never read) -- DAT_00673384++, add Desc to
// DAT_00672960 (combined when arch_is_combinable), then the GF ObjectShip mount notify
// (FUN_00446be0 / FUN_004477d0). Callers: IClient slots 26 and 86.
void AddPlayerEquipRetail(unsigned char unusedFlag, EquipDesc const* desc);
std::list<CollisionGroupDesc>& GetPlayerCollisionGroupListRetail(); // FUN_004c3f00
// The comm Costume DAT_006728e4 (FUN_004c3de0 hands out its address): the four part ids, the
// accessory count (+0x30, DAT_00672914) and the accessory ids (+0x10).
unsigned const* GetPlayerComCostumePartsRetail();      // FUN_004c3de0 → &DAT_006728e4
int GetPlayerComCostumeAccessoryCountRetail();         // DAT_00672914
unsigned const* GetPlayerComCostumeAccessoriesRetail(); // DAT_006728f4
unsigned GetPlayerVoiceIDRetail();                  // FUN_004c4650 → DAT_00673360
int GetPlayerRepVibeRetail();                       // FUN_004c4670 → DAT_0061226c
float GetPlayerHealthScaleRetail();                 // FUN_004c4f70 → DAT_00673380
int GetPlayerRankLevelRetail();                     // FUN_004c55d0 → DAT_0067338c
void SetPlayerRankLevelRetail(int level);           // FUN_004c55e0 → DAT_0067338c
// FUN_004c55f0 -- the rank level (DAT_0067338c) = -1, then IServer::RequestRankLevel. Called by
// the NN_Dealer ctor and NN_ShipTrader::Create.
void HUDMessageQueueRequestRankRefresh();
unsigned GetPlayerCreditsRetail();                  // FUN_004c4ce0 → DAT_00673364
unsigned GetPlayerStarSystemIDRetail();             // FUN_004c4830 → DAT_00673354
unsigned GetPlayerBaseIDRetail();                   // DAT_00673358 (FUN_004c4910)
unsigned GetPlayerLocationIDRetail();               // FUN_004c4a00 → DAT_0067335c

// --- Setters / sync (CharacterSelect field extractors) ---
void SetPlayerShipArchetypeIDRetail(unsigned shipArchID); // FUN_004c3e20
void SyncPlayerEquipDescListRetail(EquipDescList const& source); // FUN_004c4070
void SyncPlayerCollisionGroupListRetail(std::list<CollisionGroupDesc> const& source); // FUN_004c3f30
void SetPlayerBaseCostumeRetail(Costume const& source); // FUN_004c3d20 → DAT_00672918
void SetPlayerComCostumeRetail(Costume const& source);  // FUN_004c3d80 → DAT_006728e4
void SetPlayerVoiceIDRetail(unsigned voiceID);          // FUN_004c4660
void SetPlayerRepVibeRetail(int vibe);                  // FUN_004c4680
void SetPlayerHealthScaleRetail(float scale);           // FUN_004c4f80
void SetPlayerCreditsRetail(unsigned credits, int fromCharacterSelect); // FUN_004c4cf0
void SetPlayerNumKillsRetail(unsigned kills);           // FUN_004c4d70 → DAT_00673368
void SetPlayerMissionSuccessesRetail(unsigned successes); // FUN_004c4d80 → DAT_0067336c
void SetPlayerMissionFailuresRetail(unsigned failures); // FUN_004c4d90 → DAT_00673370
void SetPlayerStarSystemIDRetail(unsigned systemID);    // FUN_004c4840
void SetPlayerBaseIDRetail(unsigned baseID);            // FUN_004c4910
void SetPlayerLocationIDRetail(unsigned locationID);    // FUN_004c4a10

// The player ship's last position (DAT_006732e4, 3 floats) and orientation (DAT_006732c0,
// 9 floats), refreshed every space frame from the watched ship.
float const* GetPlayerLastPositionRetail();                   // FUN_004c4a20
void SetPlayerLastPositionRetail(float const* position);      // FUN_004c4a30
float const* GetPlayerLastOrientationRetail();                // FUN_004c4a50
void SetPlayerLastOrientationRetail(float const* orientation); // FUN_004c4a60

// Zero-init a CSimple::CreateParms-sized scratch (FUN_0052e0a0), as FUN_0054b520 does.
void InitCreateParmsScratchRetail(void* parmsBytes);

// Apply CharacterSelect response fields (FUN_005ab250 extract tail) from one record
// of the character list (src/include/server_characterset.h). Returns false if
// CharInfo is null. Does NOT call IServer::CharacterSelect / wait.
bool ApplyCharacterSelectEquipFields(CharacterSet::CharacterInfo const* charInfo);

// Port-only: true when the record's base (or, without one, its system) and its ship archetype
// (0 = none) are in the client's universe and archetype data.
bool IsCharacterInfoPlayable(CharacterSet::CharacterInfo const* charInfo);

// FUN_005aa9c0 -- IClient slot 13 (ch2 0x03 FLPACKET_SERVER_CHARACTERINFO) on the
// connect context DAT_0067e7b8: mark the list as arrived (+0x1d4), append a deep
// copy of every record to the context's list (+0x1b4) and keep the set's
// SaveFailureCount (+0x1cc).
void CharacterSelectReceiveCharacterInfo(CharacterSet const& set);

// FUN_005ab380 after the completion flag (CLoginMgr::OnCharacterSelectResponse sets it):
// the player's reputation vibe, Reputation::Vibe::SetClientID (multiplayer only), the client
// clock.
void NotifyCharacterSelectComplete(unsigned const response4[4]);

// DAT_006732f0 -- the name of the selected character (wcscpy'd by FUN_005ab250; read by
// EnterState case 19 through FUN_005aad30, and directly by three other readers).
wchar_t* GetPlayerCharacterNameRetail();

// The player's visit map DAT_00673320 (system / object id -> visit flags).
// FUN_004c4da0 (cdecl, four arguments at all 33 call sites) -- the id's flags into *OutFlags;
// false (nothing written) when the id has no entry. Arg3 / Arg4 are not read by the body; most
// callers pass (0, 0), the zone lookups (1, 0) and two callers (0, 1). Their meaning is not
// recovered.
bool GetPlayerVisitFlagsRetail(unsigned id, unsigned char* outFlags, unsigned arg3,
                               unsigned arg4);
// FUN_004c4e00 (cdecl) -- unless the entry already carries every bit of Flags, store Flags as
// the entry's value (a store, not an OR) and, with bNotifyServer, send IServer::SetVisitedState
// (vt+0x11c) one {count 1, Id, Flags} record.
void SetPlayerVisitFlagsRetail(unsigned id, unsigned char flags, bool notifyServer);
// The map clear FUN_004c4a80 / FUN_004c4bc0 inline (not a retail function of its own).
void ClearPlayerVisitMapRetail();
// The two stores FUN_004c4a80 inlines: DAT_0067337c = 0 and
// DAT_00673380 = 0 -- plain stores, not FUN_004c3e20 / FUN_004c4f80. Not a retail function.
void ClearPlayerShipArchAndHealthRetail();
// FUN_004c4000 (cdecl) -- the health of the player's collision group Id in DAT_0067296c, then
// DAT_00673388++ (also when there is no such group). Caller: IClient slot 63.
void SetPlayerCollisionGroupHealthRetail(unsigned short id, float health);
