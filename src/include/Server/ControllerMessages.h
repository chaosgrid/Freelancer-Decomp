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
// Offsets in the comments are byte offsets into the payload; a member whose purpose is not
// known keeps a placeholder name (Field_0x..).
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
    unsigned int BaseID;        // +0x00
    unsigned int PlayerID;      // +0x04
};

// CARGO_SCANNED (0x03): IServerImpl::SPScanCargo, a player's ship scanned another's cargo.
struct CargoScannedMessage
{
    unsigned int ScannerID;     // +0x00
    unsigned int ScannedID;     // +0x04
};

// PLAYER_SAVE (0x04): PlayerData::SerializeToFile, a player's save file is being written; the
// receivers append their sections to it.
struct PlayerSaveMessage
{
    unsigned int PlayerID;      // +0x00
    FILE* File;                 // +0x04
};

// PLAYER_LOAD (0x05): PlayerData::LoadSelectedCharacter, a player's save file was read; also
// sent by CStory::OnLoad to the story mission with the same reader.
struct PlayerLoadMessage
{
    unsigned int PlayerID;      // +0x00
    INIReader* Reader;          // +0x04
};

// PLAYER_LAUNCH (0x06): IServerImpl::PlayerLaunch, before the ship is created.
struct PlayerLaunchMessage
{
    unsigned int PlayerID;      // +0x00
    unsigned int ExitedBaseID;  // +0x04 the base the player just left; no receiver reads it
};

// COMM_COMPLETE (0x0b): a comm line finished playing. IServerImpl::CommComplete sends the
// client's report to every controller; Content's conversation manager
// (CGcsConversationManager::Update) sends its own lines to SpaceSupport.
struct CommCompleteMessage
{
    unsigned int ListenerID;    // +0x00 the object spoken to
    unsigned int SystemID;      // +0x04 the listener's system, else the speaker's
    unsigned int SpeakerID;     // +0x08
    unsigned int LastTextID;    // +0x0c the id of the line's last text
    unsigned int Result;        // +0x10 CommResult (0 success); the conversation manager sends 0
};

// DOCK_CANCEL (0x10): CSrvShip::RequestCancel for a dock request.
struct DockCancelMessage
{
    unsigned int ShipID;        // +0x00
    unsigned int TargetID;      // +0x04 the dock target of the request
    // +0x08: RequestCancel's third argument, 0 for every dock cancel (DockBehavior passes 0; the
    // network carries the argument as a byte, so the -1 of a formation cancel arrives as 255).
    // No receiver reads it.
    unsigned int Field_0x08;
};

// DOCK_COMPLETE (0x11): CStarSystem::CompleteDock, a ship reached its dock.
struct DockCompleteMessage
{
    unsigned int ShipID;        // +0x00
    unsigned int DockID;        // +0x04
    unsigned int SystemID;      // +0x08
};

// DOCK_REQUEST (0x12): CSrvShip::RequestEvent for a dock request.
struct DockRequestMessage
{
    unsigned int ShipID;        // +0x00
    unsigned int DockTargetID;  // +0x04
    unsigned int SystemID;      // +0x08
    // +0x0c: the request's flag == 1 (pub::SpaceObj::DockRequest passes 1); SpaceSupport hands
    // it to TryStartDocking. The sender zeroes +0x0d..+0x0f.
    bool NoTimeout;
};

// TRADELANE_REQUEST (0x14): CSrvShip::RequestEvent for a trade lane.
struct TradelaneRequestMessage
{
    unsigned int ShipID;        // +0x00 the ship asking for the lane
    unsigned int RingID;        // +0x04 the ring it enters
    unsigned int EndRingID;     // +0x08 the ring it travels to
    unsigned int SystemID;      // +0x0c
};

// TRADELANE_RELEASE (0x15), FORMATION_REQUEST (0x19) and FORMATION_LEAVE (0x1a): a ship's
// request about a target object (the ring, the formation leader) or its cancel, from
// CSrvShip::RequestEvent / RequestCancel.
struct ShipRequestMessage
{
    unsigned int ShipID;        // +0x00
    unsigned int TargetID;      // +0x04
    unsigned int SystemID;      // +0x08
};

// TRADELANE_ENTER (0x16) and TRADELANE_EXIT (0x17): CStarSystem::NotifyGoTradelane /
// NotifyStopTradelane, a ship entered or left a trade lane.
struct TradelaneMessage
{
    unsigned int ShipID;            // +0x00
    unsigned int EntranceRingID;    // +0x04 the ring the ship entered at
    unsigned int ExitRingID;        // +0x08 the ring it travels to
    unsigned int SystemID;          // +0x0c
};

// GF_OBJ_SELECT (0x1b): IServerImpl::GFObjSelect, a player on a base selected an object of
// the base (a bar character).
struct BarCharacterSelectMessage
{
    unsigned int CharacterID;   // +0x00
    unsigned int PlayerID;      // +0x04
};

// GF_GOOD_BUY (0x1c): IServerImpl::GFGoodBuy, a player bought a good on a base. No controller
// reads it.
struct GoodBuyMessage
{
    unsigned int BaseID;        // +0x00
    unsigned int Field_0x04;    // +0x04 GFGoodBuyInfo::Null04, 0 from the client
    unsigned int GoodID;        // +0x08
    unsigned int Count;         // +0x0c
    unsigned int PlayerID;      // +0x10
};

// GF_GOOD_SELL (0x1d): IServerImpl::GFGoodSell, a player sold a good on a base. No controller
// reads it.
struct GoodSellMessage
{
    unsigned int BaseID;        // +0x00
    unsigned int GoodID;        // +0x04
    unsigned int Count;         // +0x08
    unsigned int PlayerID;      // +0x0c
};

// GF_GOOD_VAPORIZED (0x1e): IServerImpl::GFGoodVaporized, the three words of
// GFGoodVaporizedInfo and the player. No controller reads it.
struct GoodVaporizedMessage
{
    unsigned int Field_0x00;    // +0x00
    unsigned int Field_0x04;    // +0x04
    unsigned int Field_0x08;    // +0x08
    unsigned int PlayerID;      // +0x0c
};

// HAIL (0x1f): IServerImpl::Hail, a player hailed an object.
struct HailMessage
{
    unsigned int ShipID;        // +0x00 the player's ship
    unsigned int TargetID;      // +0x04 the hailed object
    unsigned int SystemID;      // +0x08
};

// INTERFACE_ITEM_USED (0x21): IServerImpl::InterfaceItemUsed. No controller reads it.
struct InterfaceItemUsedMessage
{
    unsigned int PlayerID;      // +0x00
    unsigned int ItemID;        // +0x04
};

// RTC_DONE (0x22): IServerImpl::RTCDone, a player's cut scene ended.
struct RTCDoneMessage
{
    unsigned int PlayerID;      // +0x00
    unsigned int RtcID;         // +0x04 the cut scene's sequence id
};

// CARGO_JETTISONED (0x23): CSrvShip::JettisonCargo, a ship dropped cargo.
struct CargoJettisonedMessage
{
    unsigned int ShipID;        // +0x00
    unsigned short EquipID;     // +0x04 the cargo's equipment id
    unsigned short Field_0x06;  // +0x06 retail leaves it unwritten, the port writes 0
    unsigned int GoodID;        // +0x08
    unsigned int Count;         // +0x0c the amount dropped
};

// ABORT_MISSION (0x24): IServerImpl::AbortMission, a player abandons the mission.
struct AbortMissionMessage
{
    unsigned int PlayerID;      // +0x00
    unsigned int MissionID;     // +0x04 the client's mission id; no receiver reads it
};

// SHIP_LEFT_SYSTEM (0x25): a ship left its system. IServerImpl::SystemSwitchOutComplete sends
// it for a jump; Server_PhysicsUpdate for every ship that finished leaving through its dock
// object.
struct ShipLeftSystemMessage
{
    unsigned int ShipID;        // +0x00
    // +0x04 the jump gate of a jump; for a dock exit the ship's DockedObjID, which
    // CSrvShip::Update clears when it queues the ship, so 0.
    unsigned int GateID;
    unsigned int SystemID;      // +0x08 the system left
};

// JUMP_IN_COMPLETE (0x26): CSrvShip::JumpInComplete, a ship finished its jump in.
struct JumpInCompleteMessage
{
    unsigned int SystemID;      // +0x00
    unsigned int ShipID;        // +0x04
};

// DOCK_EVENT: CStarSystem::ProcessDockQueue, a docking ship's queue entry is served (land: the
// ship has landed and its docking ends).
struct DockEventMessage
{
    unsigned int ShipID;        // +0x00
    unsigned int BaseID;        // +0x04 the base of the dock entry
    unsigned int TargetID;      // +0x08 the dock target, 0 when that object has a docking base
    bool Land;                  // +0x0c; +0x0d..+0x0f are not written
};

// LOOT_SPAWNED (0x2b): CStarSystem::CreateLoot, a loot object was created.
struct LootSpawnedMessage
{
    unsigned int LootID;        // +0x00
    unsigned int SourceObjID;   // +0x04 the object that dropped it
    unsigned int GoodID;        // +0x08
    int Count;                  // +0x0c
};

// MISSION_RESPONSE (0x2c): a player answered a mission offer. IServerImpl::MissionResponse
// sends the client's answer; Content's bar characters send an accept to a mission controller
// just created, and BaseSupport passes a vendor offer's answer on to the mission it created.
// Retail size 0x10.
struct MissionResponseMessage
{
    unsigned int OfferID;       // +0x00 controller id / bar character id / vendor offer id
    unsigned int Kind;          // +0x04 MissionOfferKind
    unsigned char Accepted;     // +0x08 the client's byte, passed on unchanged
    unsigned int PlayerID;      // +0x0c
};

// PHANTOM_ENTER (0x2d) and PHANTOM_EXIT (0x2e): Server_PumpPhantomEvents, an object entered
// or left a phantom (pub::Phantom).
struct PhantomMessage
{
    unsigned int ObjectID;      // +0x00
    void* Phantom;              // +0x04 the phantom's handle (pub::Phantom::Create)
    unsigned int SystemID;      // +0x08
};

// PLAYER_MANEUVER (0x2f): IServerImpl::SetManeuver in single player, the maneuver the
// player picked on the HUD.
struct PlayerManeuverMessage
{
    unsigned int PlayerID;      // +0x00
    unsigned int TargetID;      // +0x04 SetManeuverInfo::ObjectID
    unsigned int BehaviorID;    // +0x08 SetManeuverInfo::Flag
};

// POP_UP_DIALOG (0x30): IServerImpl::PopUpDialog, the player closed a pop-up dialog.
struct PopUpDialogMessage
{
    unsigned int PlayerID;      // +0x00
    unsigned int Buttons;       // +0x04 the button pressed (pub::Player::PopUpDialog bits)
};

// REQUEST_BEST_PATH (0x31): IServerImpl::RequestBestPath, a player asks for the best path
// between two points; GameSupport answers with pub::Player::ReturnBestPath.
struct BestPathRequestMessage
{
    unsigned int PlayerID;      // +0x00
    unsigned int ClientCookie;  // +0x04 the client's request word, echoed in the reply header
    unsigned int FromSystemID;  // +0x08
    Vector FromPosition;        // +0x0c
    Vector ToPosition;          // +0x18
    unsigned int ToSystemID;    // +0x24
};

// FREE_TERMINAL_REQUEST (0x32): the launch position search of the server asks Content for a
// free terminal of a dock target that is not a docking ring.
struct FreeTerminalRequestMessage
{
    unsigned int PlayerID;      // +0x00
    unsigned int DockTargetID;  // +0x04
};

// SPACE_ENTER (0x36): IServerImpl::PlayerLaunch, a player's ship is in space after a launch.
struct SpaceEnterMessage
{
    unsigned int SystemID;      // +0x00
    unsigned int PlayerID;      // +0x04
    unsigned int LaunchObjID;   // +0x08 the object launched from (Server_GetLaunchPosition)
    int LaunchIndex;            // +0x0c the launch position's index, -1 for none
};

// SPACE_EXIT (0x37): CStarSystem::OnObjectDestroyed, a player's ship left space (destroyed,
// docked or removed).
struct SpaceExitMessage
{
    unsigned int SystemID;      // +0x00
    unsigned int PlayerID;      // +0x04
};

// SYSTEM_EXIT (0x3a): a player leaves a system: a jump (CStarSystem::PlayerSwitchedOut), a
// landing on a base of another system (IServerImpl::BaseEnter, IServerImpl::Dock), or the
// player removed from the system (character select and deselect, logout, cleanup).
struct SystemExitMessage
{
    unsigned int SystemID;      // +0x00 the system left
    // +0x04: the system the player goes to; 0 when the player is removed from the system.
    // Cnd_SystemExit matches it against its second system.
    unsigned int ToSystemID;
    unsigned int PlayerID;      // +0x08
};

// SYSTEM_ENTER (0x3b): a player enters a system. IServerImpl::SystemSwitchOutComplete (the
// jump) fills every member; IServerImpl::CharacterSelect, BaseEnter and Dock leave
// arrivalObjID and position zero.
struct SystemEnterMessage
{
    unsigned int SystemID;      // +0x00 the system entered
    unsigned int OtherSystemID; // +0x04 the system left (0 from CharacterSelect)
    unsigned int PlayerID;      // +0x08
    unsigned int ArrivalObjID;  // +0x0c the arrival object, or 0
    Vector Position;            // +0x10
};

// LAUNCH_COMPLETE (0x28): CSrvShip::LaunchComplete, a ship finished its launch.
struct LaunchCompleteMessage
{
    unsigned int BaseObjID;     // +0x00 the object launched from
    unsigned int ShipID;        // +0x04
};

// LOCATION_ENTER (0x29) and LOCATION_EXIT (0x2a): IServerImpl::LocationEnter / LocationExit,
// a player entering or leaving a room of a base.
struct LocationMessage
{
    unsigned int LocationID;    // +0x00
    unsigned int PlayerID;      // +0x04
};

// COMBAT_STATE (0x1001): Content's combat_state_notification of the NPC ship and the solar
// NPC, sent to controller 0. objectID and targetID are the callback's two ids (Common's
// target manager passes the reporting object and its target, or 0).
struct CombatStateMessage
{
    unsigned int Type;          // +0x00 pub::AI::CContentCallback::CSNType
    unsigned int ObjectID;      // +0x04
    unsigned int TargetID;      // +0x08
    unsigned int SystemID;      // +0x0c
};

// COMBAT_DRIFT (0x1002, combat_drift_event, to SpaceSupport) and NPC_SYSTEM_EXIT (0x100a, an
// NPC ship leaving its system, to the ship's controller with the system it left).
struct NpcShipSystemMessage
{
    unsigned int ShipID;        // +0x00
    unsigned int SystemID;      // +0x04
};

// NPC_TURNED_HOSTILE (0x1003, the attitude sweep of the combat reputation code: objectID is
// the object whose attitude changed) and SHIP_IN_SIGHTS (0x100e, ship_in_sights_event:
// objectID is the NPC ship, otherID the object in its sights); both to SpaceSupport.
struct ObjectPairMessage
{
    unsigned int ObjectID;      // +0x00
    unsigned int OtherID;       // +0x04
    unsigned int SystemID;      // +0x08
};

// FLEE_REQUEST (0x1004): request_flee_destination of the NPC ship, to SpaceSupport.
struct FleeRequestMessage
{
    unsigned int ShipID;        // +0x00
    unsigned int Reason;        // +0x04 pub::AI::CContentCallback::FleeReason
    unsigned int SystemID;      // +0x08
};

// DAMAGE_REPUTATION (0x1005): the combat reputation code's damage handling, to controller 0.
struct DamageReputationMessage
{
    unsigned int Provoked;      // +0x00 1 at hostility 50 and for damage causes 5 and 6, 0 at 25
    unsigned int AttackerID;    // +0x04 the damage event's inflictorID
    unsigned int VictimID;      // +0x08 the damage event's objID (or its solar parent)
    unsigned int SystemID;      // +0x0c
};

// GUIDE_NOT_FOLLOWED (0x1006): an NPC ship played its fifth call-back comm line without the
// player following (CContentNpcShip::OnCommLineDone), to the ship's controller.
struct GuideNotFollowedMessage
{
    unsigned int ShipID;            // +0x00
    // +0x04: always 0 from the sender; the receivers fail the mission only when it is 0.
    unsigned int NoFail;
    // +0x08: the mission's failure text, from the first queued directive by its GetType code
    // (the m_FailTextID of GotoShip, GotoSpline, GotoVec and Follow; for Guide and GuideShip,
    // which report GotoVec's code, the bits of the float m_Op.GotoParams.TetherFarRange),
    // or 1 without a directive or when that code is none of 3, 4, 5, 7, 8, 9. The mission
    // script shows 0x5462 for 1 and the value itself for any other.
    unsigned int FailTextID;
};

// LEAD_OBJECT (0x1008): lead_object_event of the NPC ship, to the ship's controller.
struct LeadObjectMessage
{
    unsigned int ShipID;        // +0x00 the NPC ship that leads
    unsigned int WatchedID;     // +0x04 the object it leads (GuideBehavior's watched object)
    unsigned int Progress;      // +0x08 pub::AI::CContentCallback::LeadProgressType
    float Value;                // +0x0c CContentCallback::LeadObjectEvent's value
    Vector Position;            // +0x10
};

// FORMATION_LEADER_CHANGED (0x1009): SpaceSupport picked a new leader for the formation of a
// leader that left it, to controller 0.
struct FormationLeaderChangedMessage
{
    CContentShipBase* NewLeader;    // +0x00
    CContentShipBase* OldLeader;    // +0x04
};

// PLAYER_MISSION_CHANGED (0x100b): a player's mission changed (joined, left, restored from
// the save), to controller 0.
struct PlayerMissionChangedMessage
{
    unsigned int MissionControllerID;   // +0x00 the mission's controller, 0 for none
    unsigned int PlayerID;              // +0x04
};

// RUMOR_HEARD (0x100d): BaseSupport, after a bar character told a rumor, to controller 0.
struct RumorHeardMessage
{
    unsigned int PlayerID;      // +0x00
    FixedString<32> Role;       // +0x04 the bar character's role
};

// NPC_SYSTEM_ENTER (0x100f): never sent; the mission script makes it for its own trigger
// conditions (Cnd_NPCSystemEnter) when a ship arrives in a system. Three makers:
// CMissionObject::UpdateJumpers (a jumper NPC placed at the jump target, arrivalObjID 0),
// CMissionObject::PlaceJumpersAtLaunch (a jumper NPC placed beside the player's arrival object)
// and CMissionScript::OnSystemEnter (the player's own ship; the arrival object only on a system
// change). Cnd_NPCSystemEnter reads arrivalObjID only for the player's ship.
struct NpcSystemEnterMessage
{
    unsigned int ShipID;        // +0x00
    unsigned int SystemID;      // +0x04
    unsigned int ArrivalObjID;  // +0x08
};

// TETHER_OBJECT (0x1011): tether_object_event of the NPC ship, to the ship's controller.
struct TetherObjectMessage
{
    unsigned int ShipID;        // +0x00 the NPC ship on the tether
    unsigned int WatchedID;     // +0x04 the object its ProximityWatcher watches
    unsigned int Field_0x08;    // +0x08 always 0; no receiver reads it
    // +0x0c: always 0 from the NPC ship; Cnd_TetherBroke keeps its tether while it is 0.
    unsigned char TetherReleased;
};

} // namespace Controller
} // namespace pub
