// The locked gates of TU53 (DAT_06fd1ca8): locks per player and for NPC ships, with their
// save-game load and save. The code is in SpaceSupport.cpp.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840).

#pragma once

#include <cstdio>
#include <vector>

class INIReader;

// TU53 locked gates (DAT_06fd1ca8, ordered {gate, players}); live in SpaceSupport.cpp.
// FUN_06f6d400.
void RegisterContentGateLock(unsigned int playerID, unsigned int gateID);
// FUN_06f6d2b0: gates locked for this player or for player 0, in table order, unique.
void CollectContentGateLocks(unsigned int playerID, std::vector<unsigned int>& outGates);
// FUN_06f6ce90: the gate is locked for this player or for player 0.
bool IsContentGateLocked(unsigned int const* playerID, unsigned int const* gateID);
// FUN_06f6d1c0: NPC gate lock (DAT_06fd1cbc), unique.
void RegisterContentNpcGateLock(unsigned int const* gateID);
// FUN_06f6d280 (cdecl; callers TU58): *GateId is in the NPC lock list.
bool IsContentNpcGateLocked(unsigned int const* gateID);
// FUN_06f6d220 (cdecl; callers TU21, SpaceSupport msg 0x39): the first NPC lock of *GateId
// is removed.
void RemoveContentNpcGateLock(unsigned int const* gateID);
// FUN_06f6d5d0 (cdecl; callers TU21, SpaceSupport msg 0x39 with player 0): *PlayerId 0 drops the whole lock of *GateId; *GateId 0
// drops the player from every lock; otherwise from the lock of *GateId. In single player the
// player-0 entry of a touched lock goes too, and a lock left without players is removed.
void UnregisterContentGateLock(unsigned int const* playerID, unsigned int const* gateID);
// FUN_06f6cf20 (cdecl, by value; caller TU53 FUN_06f6c920): a player's ship asks
// IsContentGateLocked; an NPC ship only when it belongs to SpacePop (or is not a known
// ship of the gate's system) and the gate is in the NPC list.
bool IsGateLockedForShip(unsigned int shipID, unsigned int gateID);
// FUN_06f67cd0: [locked_gates] of a save (GameSupport msg 0x40).
void LoadContentGateLocks(INIReader* reader);
// FUN_06f67bc0: write [locked_gates] (GameSupport msg 0x41).
void SaveContentGateLocks(FILE* file);
