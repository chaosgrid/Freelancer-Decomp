// What the SpaceSupport controller (SpaceSupport.cpp) shares with the rest of the module: the
// guided-ship list and its registry, and the best-path helper.
//
// The dock queues, the spawn placement and the locked gates of the same translation unit are in
// DockQueues.h, SpawnPlacement.h and GateLocks.h.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840).

#pragma once

#include <list>
#include <vector>

class CContentNpcShip;
class Vector;                      // INIReader.h
struct CSystemInfo;                // SystemInfo.h (TU58)

// DAT_06fd1b9c (static init LAB_06f5cc60, atexit FUN_06f5cca0): NPC ships whose TU37 guide wants every SpaceSupport message. The TU37
// guides register their ship (FUN_06f60d60, push_back) and unregister it by nulling its entry
// (FUN_06f60da0); SpaceSupport's HandleMessage tail forwards each message to the non-null
// entries (CContentNpcShip::ForwardToGuide, FUN_06f34c30) and then erases the null ones.
extern std::list<CContentNpcShip*> g_SpaceSupportGuidedShips;

// The guided-ship registry; the definitions are in SpacePaths.cpp.
// FUN_06f60d60 (cdecl): g_SpaceSupportGuidedShips.push_back(Ship): the ship's
// guide wants every SpaceSupport message.
void __cdecl RegisterGuidedShip(CContentNpcShip* ship);
// FUN_06f60da0 (cdecl): the first g_SpaceSupportGuidedShips entry equal to Ship is set to
// null (SpaceSupport erases null entries after forwarding a message).
void __cdecl UnregisterGuidedShip(CContentNpcShip* ship);

struct NNPathLeg;                 // MissionNNPath.h

// FUN_06f5e910 (cdecl; only caller GameSupport msg 0x31): BuildNNPath (SpacePaths.h,
// FUN_06f5ea40) with the last seven arguments; when it returns false (no lane path needed)
// Legs is emptied and receives the single kind-1 leg From -> To (objects 0). Returns
// BuildNNPath's result. The first argument is not read.
bool __cdecl BuildBestPathLegs(unsigned int unused, CSystemInfo* system, Vector const* from,
                               Vector const* to, std::list<NNPathLeg>* legs, int flags,
                               float const* range, int unused7);
