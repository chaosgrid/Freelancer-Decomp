// The locked gates: locks per player and for NPC ships, with their
// save-game load and save. The code is in GateLocks.cpp.
//
// Retail: Content.dll.

#pragma once

#include <cstdio>
#include <vector>

class INIReader;

void RegisterContentGateLock(unsigned int playerID, unsigned int gateID);
// Gates locked for this player or for player 0, in table order, unique.
void CollectContentGateLocks(unsigned int playerID, std::vector<unsigned int>& outGates);
// The gate is locked for this player or for player 0.
bool IsContentGateLocked(unsigned int const* playerID, unsigned int const* gateID);
// NPC gate lock, unique.
void RegisterContentNpcGateLock(unsigned int const* gateID);
// *gateID is in the NPC lock list.
bool IsContentNpcGateLocked(unsigned int const* gateID);
// Also SpaceSupport msg 0x39: the first NPC lock of *gateID is removed.
void RemoveContentNpcGateLock(unsigned int const* gateID);
// Also SpaceSupport msg 0x39 with player 0: *playerID 0 drops the whole lock of *gateID;
// *gateID 0 drops the player from every lock; otherwise from the lock of *gateID. In single
// player the player-0 entry of a touched lock goes too, and a lock left without players is
// removed.
void UnregisterContentGateLock(unsigned int const* playerID, unsigned int const* gateID);
// Called by CheckDockPermission: a player's ship asks IsContentGateLocked; an NPC ship only
// when it belongs to SpacePop (or is not a known ship of the gate's system) and the gate is in
// the NPC list.
bool IsGateLockedForShip(unsigned int shipID, unsigned int gateID);
// [locked_gates] of a save (GameSupport msg 0x40).
void LoadContentGateLocks(INIReader* reader);
// Write [locked_gates] (GameSupport msg 0x41).
void SaveContentGateLocks(FILE* file);
