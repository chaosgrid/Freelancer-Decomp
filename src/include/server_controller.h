// pub::Controller: the controller interface that Server.dll gives to the DLLs it loads
// (Content.dll and others): priorities, the message ids of IDLL::HandleMessage and the creation
// parameters.
//
// Message lists every message id with its sender and payload. Retail has no names for them; the
// names come from the sender or the payload. 0x00..0x41 are sent by Server.dll, 0x1000..0x1011 by
// Content.dll.
//
// Retail: Server.dll, namespace pub::Controller.

#pragma once

#include <cstdint>
#include "server_exports.h"

namespace pub {
namespace Controller {

// Values and names from Server.dll's priority table at .data:06d8d080 (five 0x14-byte
// rows {char[16] name, int value}), read by FUN_06d43840 for the [Initial * DLLs]
// `DLL` rows; Controller::Create keeps the list ordered by it, lowest value first.
// retail: PRIORITY
enum Priority { HIGHEST = 0, ABOVE_NORMAL = 1, NORMAL = 2, BELOW_NORMAL = 3, LOWEST = 4 };

// The message id of _SendMessage and IDLL::HandleMessage (Content.dll's controllers). Retail
// has no names for these; names come from the sender (IServer / ContentCallback method), the
// Cnd_* key Content's mission triggers bind to the id (FUN_06ebb850), or the payload.
// 0x00..0x41 are sent by Server.dll (through FUN_06d43650 = _SendMessage(&0u, id, data),
// unless noted), 0x1000..0x1011 by Content.dll. Nothing sends 0x0e, 0x0f or 0x34.
// Each line: sender, then the payload.
enum class Message : int
{
    PLAYER_WORTH_CHANGED    = 0x00, // PlayerData cash / cargo / equipment setters: &client id
    BASE_ENTER             = 0x01, // IServerImpl::BaseEnter: {base, player}
    BASE_EXIT              = 0x02, // IServerImpl::BaseExit: {base, player}
    CARGO_SCANNED          = 0x03, // IServerImpl::SPScanCargo: {scanner, target} (Cnd_CargoScanned)
    PLAYER_SAVE            = 0x04, // player save writer: {player, FILE*}
    PLAYER_LOAD            = 0x05, // character load; Content Story: {player, INI_Reader*}
    PLAYER_LAUNCH          = 0x06, // IServerImpl::PlayerLaunch: {player, exited base} (Cnd_PlayerLaunch)
    PLAYER_LOGIN           = 0x07, // IServerImpl::Login (result 3), character select: &player
    PLAYER_LOGOUT          = 0x08, // PlayerDB logout / character switch: &player
    GROUP_MEMBER_LEFT       = 0x09, // CPlayerGroup::DelMember: &player
    GROUP_MEMBER_JOINED     = 0x0a, // CPlayerGroup::AddMember: &player
    COMM_COMPLETE          = 0x0b, // IServerImpl::CommComplete; Content Gcs resend: 5 dwords (Cnd_CommComplete)
    CONTROLLER_DESTROYED   = 0x0c, // pub::Controller::Destroy (direct _SendMessage): &flid
    OBJECT_DAMAGED         = 0x0d, // damage paths: SubObjDamageEvent / FSolarHitEvent (Cnd_HealthDec, Cnd_ProjHit)
    DOCK_CANCEL            = 0x10, // Ship request cancel, type 0: {ship, target, arg}
    DOCK_COMPLETE          = 0x11, // StarSystem CompleteDock: {ship, dock, system}
    DOCK_REQUEST           = 0x12, // Ship request, type 0: {ship, target, system, byte}
    EQUIP_DROP_LOOT         = 0x13, // equipment about to drop as loot: EquipLootEvent (receiver may rewrite Desc)
    TRADELANE_REQUEST      = 0x14, // Ship request, type 2: {ship, ring, second ring, system}
    TRADELANE_RELEASE      = 0x15, // Ship request cancel, type 2: {ship, target, system}
    TRADELANE_ENTER        = 0x16, // StarSystem NotifyGoTradelane: {ship, entrance, exit, system} (Cnd_TLEntered)
    TRADELANE_EXIT         = 0x17, // StarSystem NotifyStopTradelane: {ship, entrance, exit, system} (Cnd_TLExited)
    LOOT_ACQUIRED          = 0x18, // StarSystem TractorLoot: FLootAcquiredEvent: {loot, ship, sub-object (16 bit) + pad, good, count} (Cnd_LootAcquired)
    FORMATION_REQUEST      = 0x19, // Ship request, type 1: {ship, leader, system}
    FORMATION_LEAVE        = 0x1a, // Ship request cancel, type 1: {ship, target, system}
    GF_OBJ_SELECT           = 0x1b, // IServerImpl::GFObjSelect: {object, player} (Cnd_CharSelect)
    GF_GOOD_BUY             = 0x1c, // IServerImpl::GFGoodBuy: SGFGoodBuyInfo dwords + player
    GF_GOOD_SELL            = 0x1d, // IServerImpl::GFGoodSell: SGFGoodSellInfo dwords + player
    GF_GOOD_VAPORIZED       = 0x1e, // IServerImpl::GFGoodVaporized: SGFGoodVaporizedInfo dwords + player
    HAIL                  = 0x1f, // IServerImpl::Hail: {object, arg1, arg2}
    HEARTBEAT             = 0x20, // controller heartbeat walk (vtbl[0] direct, not _SendMessage): float elapsed
    INTERFACE_ITEM_USED     = 0x21, // IServerImpl::InterfaceItemUsed: {player, item}
    RTC_DONE               = 0x22, // IServerImpl::RTCDone: {player, rtc} (Cnd_RTCDone)
    CARGO_JETTISONED       = 0x23, // Ship jettison request: {ship, word equip id, good, count}
    ABORT_MISSION          = 0x24, // IServerImpl::AbortMission: {player, mission}
    // Sent by IServerImpl::SystemSwitchOutComplete as {ship, gate, system} and for every ship
    // that finished leaving through its dock (Ship::m_DockedObjID) as {ship, dock object,
    // system}; SpaceSupport destroys Msg[0] when it is one of its system's objects,
    // MissionObject treats it as the ship's jump.
    SHIP_LEFT_SYSTEM        = 0x25,
    JUMP_IN_COMPLETE        = 0x26, // Ship (vtable slot 0x74): {arg, ship} (Cnd_JumpInComplete)
    // TODO(name): StarSystem dock-list update: {ship, base, target, byte land}; SpaceSupport
    // cancels the ship's docking when land != 0.
    Msg0x27               = 0x27,
    LAUNCH_COMPLETE        = 0x28, // Ship (vtable slot 0x70): {id, ship} (Cnd_LaunchComplete)
    LOCATION_ENTER         = 0x29, // IServerImpl::LocationEnter: {location, player} (Cnd_LocEnter)
    LOCATION_EXIT          = 0x2a, // IServerImpl::LocationExit: {location, player} (Cnd_LocExit)
    LOOT_SPAWNED           = 0x2b, // StarSystem CreateLoot: {loot, source object, good, count}
    MISSION_RESPONSE       = 0x2c, // IServerImpl::MissionResponse; Content: FMissionOfferAcceptMsg {offer id, MissionOfferKind, byte accepted, player} (Cnd_MsnResponse)
    PHANTOM_ENTER          = 0x2d, // phantom pump: {object, phantom, system}
    PHANTOM_EXIT           = 0x2e, // phantom pump: {object, phantom, system}
    PLAYER_MANEUVER        = 0x2f, // IServerImpl::SetManeuver (single player): {player, object, value} (Cnd_PlayerManeuver)
    POP_UP_DIALOG           = 0x30, // IServerImpl::PopUpDialog: {player, button} (Cnd_PopUpDialog)
    REQUEST_BEST_PATH       = 0x31, // IServerImpl::RequestBestPath: 10 dwords
    FREE_TERMINAL_REQUEST   = 0x32, // launch position search: {player, dock target}
    REQUEST_PLAYER_STATS    = 0x33, // IServerImpl::RequestPlayerStats: &player
    PLAYER_SHIP_ARCH_SET     = 0x35, // PlayerData ship arch setter: &client id
    SPACE_ENTER            = 0x36, // IServerImpl::PlayerLaunch: {system, player, launch object, launch kind} (Cnd_SpaceEnter)
    SPACE_EXIT             = 0x37, // StarSystem OnObjectDestroyed (the player's ship): {system, player} (Cnd_SpaceExit)
    DEATH_FUSE_LIT          = 0x38, // death fuse: DeathFuseEvent
    OBJECT_DESTROYED       = 0x39, // ObjectDestroyedEvent (Cnd_Destroyed)
    SYSTEM_EXIT            = 0x3a, // {system, destination system, player} (Cnd_SystemExit)
    SYSTEM_ENTER           = 0x3b, // {system, from system, player, arrival object, position} (Cnd_SystemEnter)
    SYSTEM_LOADED          = 0x3c, // StarSystem load: &system
    SYSTEM_UNLOADED        = 0x3d, // StarSystem shutdown / last player out: &system
    TIMER_EXPIRED          = 0x3e, // pub::SetTimer expiry (to the timer's own controller): TimerExpired
    TRADE_RESPONSE         = 0x3f, // IServerImpl::TradeResponse: TradeResponseInfo members + player
    LOAD_GAME              = 0x40, // server state load: INI_Reader*
    SAVE_GAME              = 0x41, // server state save: FILE*
    MISSION_START          = 0x1000, // Content Story (to the story mission): no payload
    COMBAT_STATE           = 0x1001, // Content combat_state_notification: {type, param1, param2, system}
    COMBAT_DRIFT           = 0x1002, // Content combat_drift_event: {ship, system}
    NPC_TURNED_HOSTILE      = 0x1003, // Content attitude sweep: {object, other, system}
    FLEE_REQUEST           = 0x1004, // Content request_flee_destination: {ship, reason, system}
    DAMAGE_REPUTATION      = 0x1005, // Content combat reputation: {provoked, attacker, victim, system}
    // TODO(name): Content FUN_06f34100, when an NPC ship's comm-line counter (+0x1b8,
    // counted down per finished comm line) reaches 0: {ship, a dword of its first directive
    // picked by directive type, 1} to the ship's controller.
    Msg0x1006             = 0x1006,
    JUMPGATE_ACT           = 0x1007, // Content dock terminal apply: &dock target (Cnd_JumpgateAct)
    LEAD_OBJECT            = 0x1008, // Content lead_object_event: {object, object, progress, value, position}
    FORMATION_LEADER_CHANGED = 0x1009, // Content: {new leader, old leader}
    NPC_SYSTEM_EXIT         = 0x100a, // Content NPC ship system change: {ship, old system} (Cnd_NPCSystemExit)
    PLAYER_MISSION_CHANGED  = 0x100b, // Content player state: {mission controller, player}
    ENCOUNTER_LAUNCHED     = 0x100c, // Content: std::list<uint> of encounter ids (Cnd_EncLaunched)
    RUMOR_HEARD            = 0x100d, // Content BaseSupport: {player, TString<32> role} (Cnd_RumorHeard)
    SHIP_IN_SIGHTS          = 0x100e, // Content ship_in_sights_event: {ship, object, system}
    NPC_SYSTEM_ENTER        = 0x100f, // never sent: a mission-trigger event made by Content: {ship, system, object} (Cnd_NPCSystemEnter)
    NPC_SHIP_CREATED        = 0x1010, // Content: FContentNpcShip* by address
    TETHER_OBJECT          = 0x1011, // Content tether_object_event (also a mission-trigger tick): {object, object, 0, 0} (Cnd_TetherBroke)
};

// Content.dll's StoryLauncher passes a polymorphic parameter object whose payload is the
// player ID read from message 7. Server forwards it unchanged.
struct CCreateParms { virtual ~CCreateParms() = default; };  // retail: CreateParms
struct CStoryCreateParms final : CCreateParms { unsigned int m_PlayerID; };
struct TimerExpired { unsigned int param1; unsigned int param2; };

SERVER_API unsigned int __cdecl Create(const char* dllPath, const char* instanceName, const CCreateParms* parms, Priority priority);
SERVER_API void __cdecl Destroy(unsigned int flid);
SERVER_API int __cdecl SetHeartbeatInterval(const unsigned int& flid, float interval);
SERVER_API int __cdecl _SendMessage(const unsigned int& flid, Message msgID, const void* msgData);

// What the offer id of IServer::MissionResponse / Message::MissionResponse identifies.
enum MissionOfferKind : unsigned
{
    MISSION_OFFER_CONTROLLER   = 0, // a mission controller: a story script's offer, or a bar mission just created
    MISSION_OFFER_BAR_CHARACTER = 1, // a bar character (Content's generic bar scripts)
    MISSION_OFFER_VENDOR       = 2, // a mission vendor (job board) offer
};

} // namespace Controller

SERVER_API int __cdecl SetTimer(const unsigned int& flid, const Controller::TimerExpired& timer, float timeout);

} // namespace pub

// Server.dll-internal: pub::Controller::_SendMessage's dispatch core (server_dlls.cpp,
// 0x06d44080). Retail FUN_06d43650 is only _SendMessage(&0u, MsgId, MsgData), so Server.dll
// calls Server_ControllerDispatch(0, ...) for it.
extern "C" int __cdecl Server_ControllerDispatch(unsigned int flid, pub::Controller::Message msgID,
                                                 const void* msgData);
