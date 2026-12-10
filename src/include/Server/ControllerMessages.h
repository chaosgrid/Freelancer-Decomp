// The payload records of the controller messages (pub::Controller::Message): one record per
// payload layout, used by the code that sends a message and by every receiver of it. A
// message whose payload is a single value (an id, a float, a FILE*, an object passed by
// address) has no record: its senders pass the value's address and its receivers read it
// through a pointer to that type. The records of the Server.dll object events
// (ObjectDamagedMessage 0x0d, EquipDropLootMessage 0x13, LootAcquiredMessage 0x18,
// DeathFuseLitMessage 0x38, ObjectDestroyedMessage 0x39) are in GameObjectEvents.h, beside the
// equipment types they hold; TIMER_EXPIRED's record, TimerExpired, is in Controller.h (it is
// part of pub::SetTimer's exported signature).
//
// No record (a single value): PLAYER_WORTH_CHANGED (0x00), PLAYER_LOGIN (0x07), PLAYER_LOGOUT
// (0x08), GROUP_MEMBER_LEFT (0x09), GROUP_MEMBER_JOINED (0x0a), CONTROLLER_DESTROYED (0x0c),
// REQUEST_PLAYER_STATS (0x33), PLAYER_SHIP_ARCH_SET (0x35), SYSTEM_LOADED (0x3c) and
// SYSTEM_UNLOADED (0x3d) pass an id; HEARTBEAT (0x20) a float; LOAD_GAME (0x40) an INIReader
// object; SAVE_GAME (0x41) a FILE object. MISSION_START (0x1000) has no payload.
//
// TRADE_RESPONSE (0x3f)'s record, TradeResponseMessage, is in IServerImpl.cpp, its only user: it
// holds two goods lists, and no controller reads the message.
//
// A member whose purpose is not known keeps a placeholder name (Field_0x..).
//
// Retail: Server.dll and Content.dll, no named records (each sender builds the words itself).

#pragma once

#include <cstdio>

#include "Common/FixedString.h"
#include "Math/Math3D.h"

class CContentShipBase;
class INIReader;

namespace pub {
namespace Controller {

// BASE_ENTER (0x01) and BASE_EXIT (0x02): IServerImpl::BaseEnter / BaseExit, a player landing
// on or leaving a base.
struct BaseMessage
{
    unsigned int BaseID;
    unsigned int PlayerID;
};

// CARGO_SCANNED (0x03): IServerImpl::SPScanCargo, a player's ship scanned another's cargo.
struct CargoScannedMessage
{
    unsigned int ScannerID;
    unsigned int ScannedID;
};

// PLAYER_SAVE (0x04): PlayerData::SerializeToFile, a player's save file is being written; the
// receivers append their sections to it.
struct PlayerSaveMessage
{
    unsigned int PlayerID;
    FILE* File;
};

// PLAYER_LOAD (0x05): PlayerData::LoadSelectedCharacter, a player's save file was read; also
// sent by CStory::OnLoad to the story mission with the same reader.
struct PlayerLoadMessage
{
    unsigned int PlayerID;
    INIReader* Reader;
};

// PLAYER_LAUNCH (0x06): IServerImpl::PlayerLaunch, before the ship is created.
struct PlayerLaunchMessage
{
    unsigned int PlayerID;
    unsigned int ExitedBaseID;  // the base the player just left; no receiver reads it
};

// COMM_COMPLETE (0x0b): a comm line finished playing. IServerImpl::CommComplete sends the
// client's report to every controller; Content's conversation manager
// (CGcsConversationManager::Update) sends its own lines to SpaceSupport.
struct CommCompleteMessage
{
    unsigned int ListenerID;    // the object spoken to
    unsigned int SystemID;      // the listener's system, else the speaker's
    unsigned int SpeakerID;
    unsigned int LastTextID;    // the id of the line's last text
    unsigned int Result;        // CommResult (0 success); the conversation manager sends 0
};

// DOCK_CANCEL (0x10): CSrvShip::RequestCancel for a dock request.
struct DockCancelMessage
{
    unsigned int ShipID;
    unsigned int TargetID;      // the dock target of the request
    // RequestCancel's third argument, 0 for every dock cancel (DockBehavior passes 0; the
    // network carries the argument as a byte, so the -1 of a formation cancel arrives as 255).
    // No receiver reads it.
    unsigned int Field_0x08;
};

// DOCK_COMPLETE (0x11): CStarSystem::CompleteDock, a ship reached its dock.
struct DockCompleteMessage
{
    unsigned int ShipID;
    unsigned int DockID;
    unsigned int SystemID;
};

// DOCK_REQUEST (0x12): CSrvShip::RequestEvent for a dock request.
struct DockRequestMessage
{
    unsigned int ShipID;
    unsigned int DockTargetID;
    unsigned int SystemID;
    // The request's flag == 1 (pub::SpaceObj::DockRequest passes 1); SpaceSupport hands it to
    // TryStartDocking. The sender zeroes the padding after it.
    bool NoTimeout;
};

// TRADELANE_REQUEST (0x14): CSrvShip::RequestEvent for a trade lane.
struct TradelaneRequestMessage
{
    unsigned int ShipID;        // the ship asking for the lane
    unsigned int RingID;        // the ring it enters
    unsigned int EndRingID;     // the ring it travels to
    unsigned int SystemID;
};

// TRADELANE_RELEASE (0x15), FORMATION_REQUEST (0x19) and FORMATION_LEAVE (0x1a): a ship's
// request about a target object (the ring, the formation leader) or its cancel, from
// CSrvShip::RequestEvent / RequestCancel.
struct ShipRequestMessage
{
    unsigned int ShipID;
    unsigned int TargetID;
    unsigned int SystemID;
};

// TRADELANE_ENTER (0x16) and TRADELANE_EXIT (0x17): CStarSystem::NotifyGoTradelane /
// NotifyStopTradelane, a ship entered or left a trade lane.
struct TradelaneMessage
{
    unsigned int ShipID;
    unsigned int EntranceRingID;    // the ring the ship entered at
    unsigned int ExitRingID;        // the ring it travels to
    unsigned int SystemID;
};

// GF_OBJ_SELECT (0x1b): IServerImpl::GFObjSelect, a player on a base selected an object of
// the base (a bar character).
struct BarCharacterSelectMessage
{
    unsigned int CharacterID;
    unsigned int PlayerID;
};

// GF_GOOD_BUY (0x1c): IServerImpl::GFGoodBuy, a player bought a good on a base. No controller
// reads it.
struct GoodBuyMessage
{
    unsigned int BaseID;
    unsigned int Field_0x04;    // GFGoodBuyInfo::Null04, 0 from the client
    unsigned int GoodID;
    unsigned int Count;
    unsigned int PlayerID;
};

// GF_GOOD_SELL (0x1d): IServerImpl::GFGoodSell, a player sold a good on a base. No controller
// reads it.
struct GoodSellMessage
{
    unsigned int BaseID;
    unsigned int GoodID;
    unsigned int Count;
    unsigned int PlayerID;
};

// GF_GOOD_VAPORIZED (0x1e): IServerImpl::GFGoodVaporized, the three words of
// GFGoodVaporizedInfo and the player. No controller reads it.
struct GoodVaporizedMessage
{
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
    unsigned int PlayerID;
};

// HAIL (0x1f): IServerImpl::Hail, a player hailed an object.
struct HailMessage
{
    unsigned int ShipID;        // the player's ship
    unsigned int TargetID;      // the hailed object
    unsigned int SystemID;
};

// INTERFACE_ITEM_USED (0x21): IServerImpl::InterfaceItemUsed. No controller reads it.
struct InterfaceItemUsedMessage
{
    unsigned int PlayerID;
    unsigned int ItemID;
};

// RTC_DONE (0x22): IServerImpl::RTCDone, a player's cut scene ended.
struct RTCDoneMessage
{
    unsigned int PlayerID;
    unsigned int RtcID;         // the cut scene's sequence id
};

// CARGO_JETTISONED (0x23): CSrvShip::JettisonCargo, a ship dropped cargo.
struct CargoJettisonedMessage
{
    unsigned int ShipID;
    unsigned short EquipID;     // the cargo's equipment id
    unsigned short Field_0x06;  // the original leaves it unwritten; here it is 0
    unsigned int GoodID;
    unsigned int Count;         // the amount dropped
};

// ABORT_MISSION (0x24): IServerImpl::AbortMission, a player abandons the mission.
struct AbortMissionMessage
{
    unsigned int PlayerID;
    unsigned int MissionID;     // the client's mission id; no receiver reads it
};

// SHIP_LEFT_SYSTEM (0x25): a ship left its system. IServerImpl::SystemSwitchOutComplete sends
// it for a jump; Server_PhysicsUpdate for every ship that finished leaving through its dock
// object.
struct ShipLeftSystemMessage
{
    unsigned int ShipID;
    // The jump gate of a jump; for a dock exit the ship's DockedObjID, which
    // CSrvShip::Update clears when it queues the ship, so 0.
    unsigned int GateID;
    unsigned int SystemID;      // the system left
};

// JUMP_IN_COMPLETE (0x26): CSrvShip::JumpInComplete, a ship finished its jump in.
struct JumpInCompleteMessage
{
    unsigned int SystemID;
    unsigned int ShipID;
};

// DOCK_EVENT: CStarSystem::ProcessDockQueue, a docking ship's queue entry is served (land: the
// ship has landed and its docking ends).
struct DockEventMessage
{
    unsigned int ShipID;
    unsigned int BaseID;        // the base of the dock entry
    unsigned int TargetID;      // the dock target, 0 when that object has a docking base
    bool Land;                  // the padding after it is not written
};

// LOOT_SPAWNED (0x2b): CStarSystem::CreateLoot, a loot object was created.
struct LootSpawnedMessage
{
    unsigned int LootID;
    unsigned int SourceObjID;   // the object that dropped it
    unsigned int GoodID;
    int Count;
};

// MISSION_RESPONSE (0x2c): a player answered a mission offer. IServerImpl::MissionResponse
// sends the client's answer; Content's bar characters send an accept to a mission controller
// just created, and BaseSupport passes a vendor offer's answer on to the mission it created.
struct MissionResponseMessage
{
    unsigned int OfferID;       // controller id / bar character id / vendor offer id
    unsigned int Kind;          // MissionOfferKind
    unsigned char Accepted;     // the client's byte, passed on unchanged
    unsigned int PlayerID;
};

// PHANTOM_ENTER (0x2d) and PHANTOM_EXIT (0x2e): Server_PumpPhantomEvents, an object entered
// or left a phantom (pub::Phantom).
struct PhantomMessage
{
    unsigned int ObjectID;
    void* Phantom;              // the phantom's handle (pub::Phantom::Create)
    unsigned int SystemID;
};

// PLAYER_MANEUVER (0x2f): IServerImpl::SetManeuver in single player, the maneuver the
// player picked on the HUD.
struct PlayerManeuverMessage
{
    unsigned int PlayerID;
    unsigned int TargetID;      // SetManeuverInfo::ObjectID
    unsigned int BehaviorID;    // SetManeuverInfo::Flag
};

// POP_UP_DIALOG (0x30): IServerImpl::PopUpDialog, the player closed a pop-up dialog.
struct PopUpDialogMessage
{
    unsigned int PlayerID;
    unsigned int Buttons;       // the button pressed (pub::Player::PopUpDialog bits)
};

// REQUEST_BEST_PATH (0x31): IServerImpl::RequestBestPath, a player asks for the best path
// between two points; GameSupport answers with pub::Player::ReturnBestPath.
struct BestPathRequestMessage
{
    unsigned int PlayerID;
    unsigned int ClientCookie;  // the client's request word, echoed in the reply header
    unsigned int FromSystemID;
    Vector FromPosition;
    Vector ToPosition;
    unsigned int ToSystemID;
};

// FREE_TERMINAL_REQUEST (0x32): the launch position search of the server asks Content for a
// free terminal of a dock target that is not a docking ring.
struct FreeTerminalRequestMessage
{
    unsigned int PlayerID;
    unsigned int DockTargetID;
};

// SPACE_ENTER (0x36): IServerImpl::PlayerLaunch, a player's ship is in space after a launch.
struct SpaceEnterMessage
{
    unsigned int SystemID;
    unsigned int PlayerID;
    unsigned int LaunchObjID;   // the object launched from (Server_GetLaunchPosition)
    int LaunchIndex;            // the launch position's index, -1 for none
};

// SPACE_EXIT (0x37): CStarSystem::OnObjectDestroyed, a player's ship left space (destroyed,
// docked or removed).
struct SpaceExitMessage
{
    unsigned int SystemID;
    unsigned int PlayerID;
};

// SYSTEM_EXIT (0x3a): a player leaves a system: a jump (CStarSystem::PlayerSwitchedOut), a
// landing on a base of another system (IServerImpl::BaseEnter, IServerImpl::Dock), or the
// player removed from the system (character select and deselect, logout, cleanup).
struct SystemExitMessage
{
    unsigned int SystemID;      // the system left
    // The system the player goes to; 0 when the player is removed from the system.
    // Cnd_SystemExit matches it against its second system.
    unsigned int ToSystemID;
    unsigned int PlayerID;
};

// SYSTEM_ENTER (0x3b): a player enters a system. IServerImpl::SystemSwitchOutComplete (the
// jump) fills every member; IServerImpl::CharacterSelect, BaseEnter and Dock leave
// ArrivalObjID and Position zero.
struct SystemEnterMessage
{
    unsigned int SystemID;      // the system entered
    unsigned int OtherSystemID; // the system left (0 from CharacterSelect)
    unsigned int PlayerID;
    unsigned int ArrivalObjID;  // the arrival object, or 0
    Vector Position;
};

// LAUNCH_COMPLETE (0x28): CSrvShip::LaunchComplete, a ship finished its launch.
struct LaunchCompleteMessage
{
    unsigned int BaseObjID;     // the object launched from
    unsigned int ShipID;
};

// LOCATION_ENTER (0x29) and LOCATION_EXIT (0x2a): IServerImpl::LocationEnter / LocationExit,
// a player entering or leaving a room of a base.
struct LocationMessage
{
    unsigned int LocationID;
    unsigned int PlayerID;
};

// COMBAT_STATE (0x1001): Content's CombatStateNotification of the NPC ship and the solar
// NPC, sent to controller 0. ObjectID and TargetID are the callback's two ids (Common's
// target manager passes the reporting object and its target, or 0).
struct CombatStateMessage
{
    unsigned int Type;          // pub::AI::CContentCallback::CSNType
    unsigned int ObjectID;
    unsigned int TargetID;
    unsigned int SystemID;
};

// COMBAT_DRIFT (0x1002, CombatDriftEvent, to SpaceSupport) and NPC_SYSTEM_EXIT (0x100a, an
// NPC ship leaving its system, to the ship's controller with the system it left).
struct NpcShipSystemMessage
{
    unsigned int ShipID;
    unsigned int SystemID;
};

// NPC_TURNED_HOSTILE (0x1003, the attitude sweep of the combat reputation code: ObjectID is
// the object whose attitude changed) and SHIP_IN_SIGHTS (0x100e, ShipInSightsEvent:
// ObjectID is the NPC ship, OtherID the object in its sights); both to SpaceSupport.
struct ObjectPairMessage
{
    unsigned int ObjectID;
    unsigned int OtherID;
    unsigned int SystemID;
};

// FLEE_REQUEST (0x1004): RequestFleeDestination of the NPC ship, to SpaceSupport.
struct FleeRequestMessage
{
    unsigned int ShipID;
    unsigned int Reason;        // pub::AI::CContentCallback::FleeReason
    unsigned int SystemID;
};

// DAMAGE_REPUTATION (0x1005): the combat reputation code's damage handling, to controller 0.
struct DamageReputationMessage
{
    unsigned int Provoked;      // 1 at hostility 50 and for damage causes 5 and 6, 0 at 25
    unsigned int AttackerID;    // the damage event's inflictorID
    unsigned int VictimID;      // the damage event's objID (or its solar parent)
    unsigned int SystemID;
};

// GUIDE_NOT_FOLLOWED (0x1006): an NPC ship played its fifth call-back comm line without the
// player following (CContentNpcShip::OnCommLineDone), to the ship's controller.
struct GuideNotFollowedMessage
{
    unsigned int ShipID;
    // Always 0 from the sender; the receivers fail the mission only when it is 0.
    unsigned int NoFail;
    // The mission's failure text, from the first queued directive by its GetType code
    // (the m_FailTextID of GotoShip, GotoSpline, GotoVec and Follow; for Guide and GuideShip,
    // which report GotoVec's code, the bits of the float m_Op.GotoParams.TetherFarRange),
    // or 1 without a directive or when that code is none of 3, 4, 5, 7, 8, 9. The mission
    // script shows 0x5462 for 1 and the value itself for any other.
    unsigned int FailTextID;
};

// LEAD_OBJECT (0x1008): LeadObjectEvent of the NPC ship, to the ship's controller.
struct LeadObjectMessage
{
    unsigned int ShipID;        // the NPC ship that leads
    unsigned int WatchedID;     // the object it leads (GuideBehavior's watched object)
    unsigned int Progress;      // pub::AI::CContentCallback::LeadProgressType
    float Value;                // CContentCallback::LeadObjectEvent's value
    Vector Position;
};

// FORMATION_LEADER_CHANGED (0x1009): SpaceSupport picked a new leader for the formation of a
// leader that left it, to controller 0.
struct FormationLeaderChangedMessage
{
    CContentShipBase* NewLeader;
    CContentShipBase* OldLeader;
};

// PLAYER_MISSION_CHANGED (0x100b): a player's mission changed (joined, left, restored from
// the save), to controller 0.
struct PlayerMissionChangedMessage
{
    unsigned int MissionControllerID;   // the mission's controller, 0 for none
    unsigned int PlayerID;
};

// RUMOR_HEARD (0x100d): BaseSupport, after a bar character told a rumor, to controller 0.
struct RumorHeardMessage
{
    unsigned int PlayerID;
    FixedString<32> Role;       // the bar character's role
};

// NPC_SYSTEM_ENTER (0x100f): never sent; the mission script makes it for its own trigger
// conditions (Cnd_NPCSystemEnter) when a ship arrives in a system. Three makers:
// CMissionObject::UpdateJumpers (a jumper NPC placed at the jump target, ArrivalObjID 0),
// CMissionObject::PlaceJumpersAtLaunch (a jumper NPC placed beside the player's arrival object)
// and CMissionScript::OnSystemEnter (the player's own ship; the arrival object only on a system
// change). Cnd_NPCSystemEnter reads ArrivalObjID only for the player's ship.
struct NpcSystemEnterMessage
{
    unsigned int ShipID;
    unsigned int SystemID;
    unsigned int ArrivalObjID;
};

// TETHER_OBJECT (0x1011): TetherObjectEvent of the NPC ship, to the ship's controller.
struct TetherObjectMessage
{
    unsigned int ShipID;        // the NPC ship on the tether
    unsigned int WatchedID;     // the object its ProximityWatcher watches
    unsigned int Field_0x08;    // always 0; no receiver reads it
    // Always 0 from the NPC ship; Cnd_TetherBroke keeps its tether while it is 0.
    unsigned char TetherReleased;
};

} // namespace Controller
} // namespace pub
