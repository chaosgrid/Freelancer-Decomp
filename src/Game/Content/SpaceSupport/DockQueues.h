// The docking queues of ships (NPC and player).
//
// The queues decide which ship gets which docking terminal, with the dock target's response
// codes; the globals and the terminal types are listed below. The code is in DockQueues.cpp.
// The formation helpers are in ShipFormations.h, the dock launch queue in DockLaunchQueue.h.
//
// Retail: Content.dll.

#pragma once

// Globals:
//   g_DockWaitingShips     ships waiting for a free docking terminal
//   g_DockingShips         ships granted a terminal and flying in
//   g_DockTerminals        terminals marked occupied / free
//   g_DockLaunchQueues     ships queued to launch from a dock target (consumed by
//                          LaunchQueuedShips)
//   g_DockHostileAttitude  -0.6: the attitude at or below which a dock target refuses a ship
// The ship class ids of the four terminal sizes (ID_CAN_USE_BERTHS .. ID_CAN_USE_LARGE_MOORS)
// are in StaticIDs.h.
//
// Terminal types (pub::SpaceObj::TerminalInfo::Type, the docking sphere type): TERM_BERTH,
// TERM_PAD and TERM_RING take berth ships, TERM_MOOR_SMALL / TERM_MOOR_MEDIUM /
// TERM_MOOR_LARGE the moor sizes, TERM_JUMP and TERM_AIRLOCK every ship (ChooseDockTerminal's
// switch). The response codes are DockHostResponse values (Pub.h);
// DOCK_HOST_RESPONSE_NO_TERMINAL from TryStartDocking also means the ship is unknown.

#include "DockLaunchQueue.h"
#include "ShipFormations.h"
#include "Server/Pub.h"
#include "Server/Controller.h"

#include <list>
#include <vector>

class CContentShipBase;
class Vector;
struct CSystemInfo;

// An entry of both dock lists (waiting and docking).
struct DockQueueEntry
{
    // Time starts as the game time.
    DockQueueEntry();

    unsigned int SystemID;
    unsigned int ShipID;
    unsigned int DockTargetID;
    int DockIndex;                   // terminal index, -1 = any
    // Set on a docking entry for a ship leaving the terminal (player launch, airlock arrival,
    // NPC launch out of LaunchQueuedShips) and by SpaceSupport message 0x27: the entry then
    // does not time out and is finished by FinishDocking once the ship is off the dock point.
    // Waiting entries keep 0, which FinishDocking reads as a docking ring's terminal.
    bool FinishOnClear;
    double Time;                     // game time the ship entered the docking list
    // Set: the docking entry never times out. It is the dock request's NoTimeout; waiting
    // entries keep 0, so a grant out of the wait queue passes 0.
    bool NoTimeout;
};

// The occupied state of one terminal (g_DockTerminals, g_DockTerminalsApplied).
struct DockTerminal
{
    unsigned int DockTargetID;
    int DockIndex;
    bool Occupied;
};

extern std::list<DockQueueEntry> g_DockWaitingShips;
extern std::list<DockQueueEntry> g_DockingShips;
extern std::vector<DockTerminal> g_DockTerminals;
// The terminal states last handed to pub::SpaceObj::Activate. ApplyDockTerminalStates
// moves g_DockTerminals' changes into it.
extern std::vector<DockTerminal> g_DockTerminalsApplied;
extern float g_DockHostileAttitude;

// The first entry of list whose ShipID is shipID, or end().
std::list<DockQueueEntry>::iterator __cdecl FindDockQueueEntry(std::list<DockQueueEntry>* list,
                                                                unsigned int shipID);

// When the leader of formationID is in the docking list at a TERM_JUMP / TERM_AIRLOCK
// terminal, cancel ship's docking.
void __cdecl CancelDockingBehindLeader(CContentShipBase* ship, unsigned int formationID);

// The first docking entry of *shipID; outTerminalType's GetTerminalInfo result is
// not tested. False when the ship is not docking.
bool __cdecl GetShipDockingTarget(unsigned int const* shipID, unsigned int* dockTargetID,
                                  int* dockIndex, unsigned int* outTerminalType);

// ActivateEquipment EQINFO_TYPE_DOCKING_LIGHTS on shipID, or with formation on every member
// of its formation (the ship alone when it has none).
void __cdecl SetDockEquipment(unsigned int shipID, bool on, bool formation, CSystemInfo* system);

// Drop shipID from both dock lists (its docking entry answered with
// DOCK_HOST_RESPONSE_NO_TERMINAL); with formation, the rest of its formation too. passThrough
// is only handed to the recursive calls.
void __cdecl CancelShipDocking(unsigned int shipID, unsigned int passThrough, bool formation);

// The dock queue tick.
void __cdecl UpdateDockQueues();

// Erase *it from the docking list (freeing its terminal when nothing waits to
// launch there) and grant waiting ships their terminals.
void __cdecl FinishDocking(std::list<DockQueueEntry>::iterator* it);

// Ask for a terminal; on DOCK_HOST_RESPONSE_PROCEED the ship enters the docking list.
int __cdecl TryStartDocking(unsigned int systemID, unsigned int const* shipID,
                            unsigned int const* dockTargetID, int* dockIndex, bool noTimeout);

// Gate locks, the player's dock permission and the target's attitude, then
// ChooseDockTerminal; with DOCK_HOST_RESPONSE_PROCEED a moving target answers
// DOCK_HOST_RESPONSE_BUSY.
int __cdecl CheckDockPermission(std::vector<unsigned int> const* classIDs, int const* shipRep,
                                unsigned int const* shipID, Vector const* position,
                                unsigned int const* dockTargetID, int* dockIndex);

// Pick a free terminal of dockTargetID that fits classIDs (the one nearest
// position, else a random one).
int __cdecl ChooseDockTerminal(std::vector<unsigned int> const* classIDs,
                               unsigned int const* dockTargetID, Vector const* position,
                               int* dockIndex);

bool __cdecl IsShipAtDockPoint(unsigned int systemID, unsigned int const* shipID,
                               unsigned int const* dockTargetID, int const* dockIndex);

// TERM_JUMP for a jump gate / hole, TERM_AIRLOCK for an airlock, TERM_RING or 0 for a
// docking ring, else TERM_BERTH / TERM_MOOR_SMALL / TERM_MOOR_MEDIUM / TERM_MOOR_LARGE or 0.
int __cdecl GetDockTypeForClasses(unsigned int const* dockTargetID,
                                  std::vector<unsigned int> const* classIDs);

// FinishDocking passes (0, 1), SpaceSupport msg 0x11 (1, 0): a formation whose leader docks
// at a station breaks up -- the NPC members leave it, take the leader's directives and a clone
// of its guide; with either flag the players' ships leave it too, and with
// redirectPlayers each is sent to dock where the leader's first (Dock) directive or its own
// docking entry says.
void __cdecl BreakFormationAtDock(unsigned int const* systemID, unsigned int const* shipID,
                                  bool redirectPlayers, bool releasePlayers);

// The other members of the ship's formation enter the docking list behind it
// and are told to dock (DOCK_HOST_RESPONSE_PROCEED).
void __cdecl DockFormationFollowers(unsigned int const* systemID, unsigned int const* shipID,
                                    unsigned int const* dockTargetID, int const* dockIndex);

// The entry takes occupied unless its flag is already set; an unlisted pair is appended.
void __cdecl MarkDockTerminal(unsigned int dockTargetID, int dockIndex, bool occupied);

// After a refused formation request: a wingman whose formation leader is in the docking list
// at a TERM_JUMP or TERM_AIRLOCK terminal follows it in.
void __cdecl FollowLeaderIntoDock(CContentShipBase* ship);

// True when shipID is a player's ship or any member of its formation is.
bool __cdecl IsPlayerInShipFormation(CSystemInfo* system, unsigned int shipID);

// SpaceSupport message 0x12. A method of the support object in the original, but the body
// never uses the object, so here it is a free function. Returns the DockHostResponse.
int HandleDockRequest(pub::Controller::DockRequestMessage const* request);

// Members of the ship's formation that are players for whom dockTargetID is a
// locked gate leave the formation.
void __cdecl DropPlayersLockedOutOfGate(unsigned int const* shipID, unsigned int const* dockTargetID);

// *objectID's docking target is a base whose [BaseFaction] list has *group.
// Neither GetDockingTarget's result nor the base record is tested.
bool __cdecl IsGroupAtDockBase(unsigned int const* group, unsigned int const* objectID);

// Whether a ship of these classes could dock at *dockTargetID at all -- not a
// gate locked for *shipID, an attitude above -0.6 (the target's towards *shipRep, or with
// shipRep -1 the group feeling of the target's affiliation towards *group, 1.0 when either is
// -1), and some terminal that fits the classes (TERM_JUMP and TERM_AIRLOCK fit every ship).
bool __cdecl CanUseDockTarget(std::vector<unsigned int> const* classIDs, int const* shipRep,
                              unsigned int const* group, unsigned int const* shipID,
                              unsigned int const* dockTargetID);

// Run at the end of SpaceSupport HandleMessage for every message but JUMPGATE_ACT: each
// changed terminal state goes to pub::SpaceObj::Activate; on success it is recorded, and
// targets that became occupied get JUMPGATE_ACT afterwards. g_DockTerminals is emptied.
void __cdecl ApplyDockTerminalStates();
