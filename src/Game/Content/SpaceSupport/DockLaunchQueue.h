// The dock launch queue: ships queued to launch from a dock target (defined in DockQueues.cpp,
// consumed by LaunchQueuedShips) and the math engine of the launch placement.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840).

#pragma once

#include <list>
#include <map>

class CContentNpcShip;
struct CI3DMathEngine;
struct CContentNpcShipParams;

extern std::map<unsigned int, std::list<CContentNpcShipParams>> g_DockLaunchQueues;    // DAT_06fd1b84

CI3DMathEngine* GetSpaceMathEngine();

// FUN_06f60340 (caller CSystemInfo::CreateNpcShip): a copy of *Params joins
// g_DockLaunchQueues[DockTarget], then the launch pump runs. Returns whether that queue is
// still not empty.
bool __cdecl QueueDockLaunch(CContentNpcShipParams const* params, unsigned int dockTarget,
                             CContentNpcShip** outShip);

// FUN_06f607e0 (also the SpaceSupport heartbeat): creates the NPC ships waiting in
// g_DockLaunchQueues whose dock target lets them out -- jump gates / holes / airlocks (type &
// 0xc40) jump them in, bases and docking rings (type & 0x600de0) take a terminal first and
// launch them from it. Returns the last created ship whose params +0x104 is not negative.
CContentNpcShip* __cdecl LaunchQueuedShips();
