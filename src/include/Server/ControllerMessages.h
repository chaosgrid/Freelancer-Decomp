// The payload records of the controller messages (pub::Controller::Message): one record per
// payload layout, used by the code that sends a message and by every receiver of it. A
// message whose payload is a single value (an id, a float, a FILE*, an object passed by
// address) has no record: its senders pass the value's address and its receivers read it
// through a pointer to that type. The records of the Server.dll object events (0x0d, 0x13,
// 0x18, 0x38, 0x39, 0x3b) are in GameObjectEvents.h.
//
// Offsets in the comments are byte offsets into the payload; a member whose purpose is not
// known keeps a placeholder name (Field_0x..).
//
// Retail: Server.dll and Content.dll, no named records (each sender builds the words on its
// stack).

#pragma once

#include "Common/FixedString.h"
#include "Math/Math3D.h"

class CContentShipBase;

namespace pub {
namespace Controller {

// DOCK_CANCEL (0x10): CSrvShip::RequestCancel for a dock request.
struct DockCancelMessage
{
    unsigned int shipID;        // +0x00
    unsigned int targetID;      // +0x04 the dock target of the request
    unsigned int Field_0x08;    // +0x08 RequestCancel's third argument (0 or -1); no receiver reads it
};

// DOCK_COMPLETE (0x11): CStarSystem::CompleteDock, a ship reached its dock.
struct DockCompleteMessage
{
    unsigned int shipID;        // +0x00
    unsigned int dockID;        // +0x04
    unsigned int systemID;      // +0x08
};

// DOCK_REQUEST (0x12): CSrvShip::RequestEvent for a dock request.
struct DockRequestMessage
{
    unsigned int shipID;        // +0x00
    unsigned int dockTargetID;  // +0x04
    unsigned int systemID;      // +0x08
    // +0x0c: the request's flag == 1 (pub::SpaceObj::DockRequest passes 1); SpaceSupport hands
    // it to TryStartDocking. The sender zeroes +0x0d..+0x0f.
    bool noTimeout;
};

// TRADELANE_REQUEST (0x14): CSrvShip::RequestEvent for a trade lane.
struct TradelaneRequestMessage
{
    unsigned int shipID;        // +0x00 the ship asking for the lane
    unsigned int ringID;        // +0x04 the ring it enters
    unsigned int endRingID;     // +0x08 the ring it travels to
    unsigned int systemID;      // +0x0c
};

// TRADELANE_RELEASE (0x15), FORMATION_REQUEST (0x19) and FORMATION_LEAVE (0x1a): a ship's
// request about a target object (the ring, the formation leader) or its cancel, from
// CSrvShip::RequestEvent / RequestCancel.
struct ShipRequestMessage
{
    unsigned int shipID;        // +0x00
    unsigned int targetID;      // +0x04
    unsigned int systemID;      // +0x08
};

// Msg0x27: CStarSystem::ProcessDockQueue, a docking ship's queue entry is served (land: the
// ship has landed and its docking ends).
struct DockEventMessage
{
    unsigned int shipID;        // +0x00
    unsigned int baseID;        // +0x04 the base of the dock entry
    unsigned int targetID;      // +0x08 the dock target, 0 when that object has a docking base
    bool land;                  // +0x0c; +0x0d..+0x0f are not written
};

// LOCATION_ENTER (0x29) and LOCATION_EXIT (0x2a): IServerImpl::LocationEnter / LocationExit,
// a player entering or leaving a room of a base.
struct LocationMessage
{
    unsigned int locationID;    // +0x00
    unsigned int playerID;      // +0x04
};

// COMBAT_STATE (0x1001): Content's combat_state_notification of the NPC ship and the solar
// NPC, sent to controller 0. objectID and targetID are the callback's two ids (Common's
// target manager passes the reporting object and its target, or 0).
struct CombatStateMessage
{
    unsigned int type;          // +0x00 pub::AI::CContentCallback::CSNType
    unsigned int objectID;      // +0x04
    unsigned int targetID;      // +0x08
    unsigned int systemID;      // +0x0c
};

// COMBAT_DRIFT (0x1002, combat_drift_event, to SpaceSupport) and NPC_SYSTEM_EXIT (0x100a, an
// NPC ship leaving its system, to the ship's controller with the system it left).
struct NpcShipSystemMessage
{
    unsigned int shipID;        // +0x00
    unsigned int systemID;      // +0x04
};

// NPC_TURNED_HOSTILE (0x1003, the attitude sweep of the combat reputation code: objectID is
// the object whose attitude changed) and SHIP_IN_SIGHTS (0x100e, ship_in_sights_event:
// objectID is the NPC ship, otherID the object in its sights); both to SpaceSupport.
struct ObjectPairMessage
{
    unsigned int objectID;      // +0x00
    unsigned int otherID;       // +0x04
    unsigned int systemID;      // +0x08
};

// FLEE_REQUEST (0x1004): request_flee_destination of the NPC ship, to SpaceSupport.
struct FleeRequestMessage
{
    unsigned int shipID;        // +0x00
    unsigned int reason;        // +0x04 pub::AI::CContentCallback::FleeReason
    unsigned int systemID;      // +0x08
};

// DAMAGE_REPUTATION (0x1005): the combat reputation code's damage handling, to controller 0.
struct DamageReputationMessage
{
    unsigned int provoked;      // +0x00 1 at hostility 50 and for damage causes 5 and 6, 0 at 25
    unsigned int attackerID;    // +0x04 the damage event's inflictorID
    unsigned int victimID;      // +0x08 the damage event's objID (or its solar parent)
    unsigned int systemID;      // +0x0c
};

// Msg0x1006: an NPC ship's comm lines are used up (CContentNpcShip::OnCommLineDone), to the
// ship's controller.
struct CommLinesDoneMessage
{
    unsigned int shipID;            // +0x00
    // +0x04: from the first queued directive by its GetType code, or 0 without one: the
    // m_NoFailOnTimeout of GotoShip, GotoSpline, GotoVec and Follow (1 unless the line sets it);
    // for Guide and GuideShip, which report GotoVec's code, the bits of the float
    // m_Op.m_GotoParams.m_TetherFarRange. 0 fails the mission. Retail sends 0 here and the
    // directive's value at +0x08 (CContentNpcShip::OnCommLineDone).
    unsigned int noFailOnTimeout;
    // +0x08: always 1; the mission maps 1 to the state message 0x5462 and takes any other
    // value as the message itself.
    unsigned int failMessageID;
};

// LEAD_OBJECT (0x1008): lead_object_event of the NPC ship, to the ship's controller.
struct LeadObjectMessage
{
    unsigned int objectID1;     // +0x00
    unsigned int objectID2;     // +0x04
    unsigned int progress;      // +0x08 pub::AI::CContentCallback::LeadProgressType
    float value;                // +0x0c
    Vector position;            // +0x10
};

// FORMATION_LEADER_CHANGED (0x1009): SpaceSupport picked a new leader for the formation of a
// leader that left it, to controller 0.
struct FormationLeaderChangedMessage
{
    CContentShipBase* newLeader;    // +0x00
    CContentShipBase* oldLeader;    // +0x04
};

// PLAYER_MISSION_CHANGED (0x100b): a player's mission changed (joined, left, restored from
// the save), to controller 0.
struct PlayerMissionChangedMessage
{
    unsigned int missionControllerID;   // +0x00 the mission's controller, 0 for none
    unsigned int playerID;              // +0x04
};

// RUMOR_HEARD (0x100d): BaseSupport, after a bar character told a rumor, to controller 0.
struct RumorHeardMessage
{
    unsigned int playerID;      // +0x00
    FixedString<32> role;       // +0x04 the bar character's role
};

// NPC_SYSTEM_ENTER (0x100f): never sent; the mission script makes it for its own trigger
// conditions when an NPC ship of its object list arrives in a system.
struct NpcSystemEnterMessage
{
    unsigned int shipID;        // +0x00
    unsigned int systemID;      // +0x04
    unsigned int arrivalObjID;  // +0x08
};

// TETHER_OBJECT (0x1011): tether_object_event of the NPC ship, to the ship's controller.
struct TetherObjectMessage
{
    unsigned int objectID1;     // +0x00
    unsigned int objectID2;     // +0x04
    unsigned int Field_0x08;    // +0x08 always 0; no receiver reads it
    // +0x0c: always 0 from the NPC ship; Cnd_TetherBroke keeps its tether while it is 0.
    unsigned char tetherReleased;
};

} // namespace Controller
} // namespace pub
