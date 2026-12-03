// The docking queues of ships (NPC and player).
//
// The queues decide which ship gets which docking terminal, with the dock target's response
// codes; the globals and the terminal types are listed below. The code is in DockQueues.cpp.
// The formation helpers are in ShipFormations.h, the dock launch queue in DockLaunchQueue.h.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840; SpaceSupport.cpp in retail).

#pragma once

// Globals (current std containers, no retail ABI):
//   DAT_06fd1bb8  list<DockQueueEntry>  ships waiting for a free docking terminal
//   DAT_06fd1bc8  list<DockQueueEntry>  ships granted a terminal and flying in
//   DAT_06fd1c88  vector<DockTerminal>  terminals marked occupied / free
//   DAT_06fd1b84  map<dock target, list<NPC ship params>>  ships queued to launch from a
//                 dock target (consumed by FUN_06f607e0)
//   DAT_06fd1c84  float, -0.6: the attitude at or below which a dock target refuses a ship
//   DAT_06fd1ccc..06fd1cd8  ship class ids of the four terminal sizes
//
// Terminal types (pub::SpaceObj::TerminalInfo::Value, the docking sphere type): 1, 2, 6 berth,
// 3 small moor, 4 medium moor, 5 large moor, 7 and 8 open to every ship (FUN_06f6c580's
// switch). The response codes are DOCK_HOST_RESPONSE values (Pub.h): 1 access
// denied, 2 no terminal fits the ship, 3 every fitting terminal is busy / the target moves,
// 4 proceed, 5 the target has no terminal (or, from FUN_06f6d820, the ship is unknown).

#include "SpaceSupport/DockLaunchQueue.h" // QueueDockLaunch, LaunchQueuedShips, g_DockLaunchQueues
#include "SpaceSupport/ShipFormations.h"  // the formation helpers
#include "Server/Pub.h"           // DOCK_HOST_RESPONSE

#include <list>
#include <vector>

class CContentShipBase;
class Vector;
struct CSystemInfo;

// The 0x28-byte value of both dock lists (node + 8).
struct DockQueueEntry
{
    // FUN_06f6bbf0: Time = the game time (FUN_06efec10).
    DockQueueEntry();

    unsigned int systemID;           // +0x00
    unsigned int shipID;             // +0x04
    unsigned int dockTargetID;       // +0x08
    int dockIndex;                   // +0x0c terminal index, -1 = any
    // +0x10: set on a docking entry for a ship leaving the terminal (player launch, airlock
    // arrival, NPC launch out of LaunchQueuedShips) and by SpaceSupport message 0x27: the entry
    // then does not time out and is finished by FUN_06f6e9d0 once the ship is off the dock
    // point. Waiting entries keep 0, which FinishDocking reads as a docking ring's terminal.
    bool finishOnClear;
    double time;                     // +0x18 game time the ship entered the docking list
    // +0x20: set, the docking entry never times out. It is the dock request's +0x0c byte;
    // waiting entries keep 0, so a grant out of the wait queue passes 0.
    bool noTimeout;
};

// DAT_06fd1c88 element (0xc).
struct DockTerminal
{
    unsigned int dockTargetID;       // +0x00
    int dockIndex;                   // +0x04
    bool occupied;                  // +0x08
};

extern std::list<DockQueueEntry> g_DockWaitingShips;                                  // DAT_06fd1bb8
extern std::list<DockQueueEntry> g_DockingShips;                                      // DAT_06fd1bc8
extern std::vector<DockTerminal> g_DockTerminals;                                     // DAT_06fd1c88
// DAT_06fd1c98: the terminal states last handed to pub::SpaceObj::Activate. FUN_06f6bc20
// moves g_DockTerminals' changes into it.
extern std::vector<DockTerminal> g_DockTerminalsApplied;
extern float g_DockHostileAttitude;                                                     // DAT_06fd1c84
// DAT_06fd1cd8 / DAT_06fd1cd4 / DAT_06fd1cd0 / DAT_06fd1ccc (can_use_berths / small / medium /
// large moors) are the last four of TU54's 16 static ids: DockQueues.cpp's private GIdCanUse*
// copies from StaticIDs.h.

// FUN_06f601f0: the first entry of List whose ShipId is ShipId, or end().
std::list<DockQueueEntry>::iterator __cdecl FindDockQueueEntry(std::list<DockQueueEntry>* list,
                                                                unsigned int shipID);

// FUN_06f6ee40: when the leader of FormationId is in the docking list at a type 7 / 8
// terminal, cancel Ship's docking.
void __cdecl CancelDockingBehindLeader(CContentShipBase* ship, unsigned int formationID);

// FUN_06f6eca0: the first docking entry of *ShipId; OutTerminalType's GetTerminalInfo result is
// not tested. False when the ship is not docking.
bool __cdecl GetShipDockingTarget(unsigned int const* shipID, unsigned int* dockTargetID,
                                  int* dockIndex, unsigned int* outTerminalType);

// FUN_06f6dff0: ActivateEquipment type 3 on ShipId, or with bFormation on every member of its
// formation (the ship alone when it has none).
void __cdecl SetDockEquipment(unsigned int shipID, bool on, bool formation, CSystemInfo* system);

// FUN_06f6e810: drop ShipId from both dock lists (its docking entry answered with response 5);
// with bFormation, the rest of its formation too. PassThrough is only handed to the recursive
// calls.
void __cdecl CancelShipDocking(unsigned int shipID, unsigned int passThrough, bool formation);

// FUN_06f6c250: the dock queue tick.
void __cdecl UpdateDockQueues();

// FUN_06f6e9d0: erase *It from the docking list (freeing its terminal when nothing waits to
// launch there) and grant waiting ships their terminals.
void __cdecl FinishDocking(std::list<DockQueueEntry>::iterator* it);

// FUN_06f6d820: ask for a terminal; on 4 the ship enters the docking list.
int __cdecl TryStartDocking(unsigned int systemID, unsigned int const* shipID,
                            unsigned int const* dockTargetID, int* dockIndex, bool noTimeout);

// FUN_06f6c920: gate locks, the player's dock permission and the target's attitude, then
// ChooseDockTerminal; with 4 a moving target answers 3.
int __cdecl CheckDockPermission(std::vector<unsigned int> const* classIDs, int const* shipRep,
                                unsigned int const* shipID, Vector const* position,
                                unsigned int const* dockTargetID, int* dockIndex);

// FUN_06f6c580: pick a free terminal of DockTargetId that fits ClassIds (the one nearest
// Position, else a random one).
int __cdecl ChooseDockTerminal(std::vector<unsigned int> const* classIDs,
                               unsigned int const* dockTargetID, Vector const* position,
                               int* dockIndex);

// FUN_06f6bdd0.
bool __cdecl IsShipAtDockPoint(unsigned int systemID, unsigned int const* shipID,
                               unsigned int const* dockTargetID, int const* dockIndex);

// FUN_06f6e420: 7 jump gate / hole, 8 airlock, docking ring 6 or 0, else 1 / 3 / 4 / 5 or 0.
int __cdecl GetDockTypeForClasses(unsigned int const* dockTargetID,
                                  std::vector<unsigned int> const* classIDs);

// FUN_06f6d920 (FinishDocking passes (0, 1), SpaceSupport msg 0x11 (1, 0)): a formation whose
// leader docks at a station breaks up -- the NPC members leave it, take the leader's directives
// and a clone of its guide; with either flag the players' ships leave it too, and with
// bRedirectPlayers each is sent to dock where the leader's first (Dock) directive or its own
// docking entry says.
void __cdecl BreakFormationAtDock(unsigned int const* systemID, unsigned int const* shipID,
                                  bool redirectPlayers, bool releasePlayers);

// FUN_06f6dd80: the other members of the ship's formation enter the docking list behind it
// and are told to dock (response 4).
void __cdecl DockFormationFollowers(unsigned int const* systemID, unsigned int const* shipID,
                                    unsigned int const* dockTargetID, int const* dockIndex);

// FUN_06f6e530 (also inlined in FUN_06f6c250 / FUN_06f6e9d0): the entry takes bOccupied unless
// its flag is already set; an unlisted pair is appended.
void __cdecl MarkDockTerminal(unsigned int dockTargetID, int dockIndex, bool occupied);

// FUN_06f6ed10 (after a refused formation request): a wingman whose formation leader is in the
// docking list at a terminal of type 7 or 8 follows it in.
void __cdecl FollowLeaderIntoDock(CContentShipBase* ship);

// FUN_06f6df00: true when ShipId is a player's ship or any member of its formation is.
bool __cdecl IsPlayerInShipFormation(CSystemInfo* system, unsigned int shipID);

// The 0x10-byte parameter block of SpaceSupport message 0x12 (a ship asks to dock).
struct DockRequest
{
    unsigned int shipID;          // +0x00
    unsigned int dockTargetID;    // +0x04
    unsigned int systemID;        // +0x08
    bool noTimeout;              // +0x0c handed to TryStartDocking
};

// FUN_06f6e110: SpaceSupport message 0x12. A __thiscall on the support object in retail, but
// the body never reads this, so the port keeps it a free function. Returns the
// DOCK_HOST_RESPONSE.
int HandleDockRequest(DockRequest const* request);

// FUN_06f6d040: members of the ship's formation that are players for whom DockTargetId is a
// locked gate leave the formation.
void __cdecl DropPlayersLockedOutOfGate(unsigned int const* shipID, unsigned int const* dockTargetID);

// FUN_06f6cb20: *ObjectId's docking target is a base whose [BaseFaction] list has *Group.
// Neither GetDockingTarget's result nor the base record is tested.
bool __cdecl IsGroupAtDockBase(unsigned int const* group, unsigned int const* objectID);

// FUN_06f6cb90: whether a ship of these classes could dock at *DockTargetId at all -- not a
// gate locked for *ShipId, an attitude above -0.6 (the target's towards *ShipRep, or with
// ShipRep -1 the group feeling of the target's affiliation towards *Group, 1.0 when either is
// -1), and some terminal that fits the classes (7 and 8 fit every ship).
bool __cdecl CanUseDockTarget(std::vector<unsigned int> const* classIDs, int const* shipRep,
                              unsigned int const* group, unsigned int const* shipID,
                              unsigned int const* dockTargetID);

// FUN_06f6bc20 (SpaceSupport HandleMessage tail, every message but 0x1007): each changed
// terminal state goes to pub::SpaceObj::Activate; on success it is recorded, and targets that
// became occupied get message 0x1007 afterwards. g_DockTerminals is emptied.
void __cdecl ApplyDockTerminalStates();
