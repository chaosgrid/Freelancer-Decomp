// What the SpaceSupport controller (SpaceSupport.cpp) shares with the rest of the module: the
// guided-ship list and its registry, and the best-path helper.
//
// The dock queues, the spawn placement and the locked gates of the same translation unit are in
// DockQueues.h, SpawnPlacement.h and GateLocks.h.
//
// Retail: Content.dll.

#pragma once

#include <list>
#include <vector>

class CContentNpcShip;
class Vector;                      // INIReader.h
struct CSystemInfo;                // SystemInfo.h

// NPC ships whose guide wants every SpaceSupport message. The guides register their ship
// (RegisterGuidedShip) and unregister it by nulling its entry (UnregisterGuidedShip);
// SpaceSupport's HandleMessage tail forwards each message to the non-null entries
// (CContentNpcShip::ForwardToGuide) and then erases the null ones.
extern std::list<CContentNpcShip*> g_SpaceSupportGuidedShips;

// The guided-ship registry; the definitions are in SpacePaths.cpp.
// g_SpaceSupportGuidedShips.push_back(ship): the ship's
// guide wants every SpaceSupport message.
void __cdecl RegisterGuidedShip(CContentNpcShip* ship);
// The first g_SpaceSupportGuidedShips entry equal to ship is set to
// null (SpaceSupport erases null entries after forwarding a message).
void __cdecl UnregisterGuidedShip(CContentNpcShip* ship);

struct NNPathLeg;                 // MissionNNPath.h

// Only called for GameSupport msg 0x31: BuildNNPath (SpacePaths.h) with the last seven
// arguments; when it returns false (no lane path needed) legs is emptied and receives the
// single NN_PATH_LEG_FLIGHT leg from -> to (objects 0). Returns BuildNNPath's result. The first
// argument is not read.
bool __cdecl BuildBestPathLegs(unsigned int unused, CSystemInfo* system, Vector const* from,
                               Vector const* to, std::list<NNPathLeg>* legs, int flags,
                               float const* range, int unused7);
