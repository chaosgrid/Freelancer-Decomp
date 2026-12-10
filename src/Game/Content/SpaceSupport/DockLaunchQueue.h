// The dock launch queue: ships queued to launch from a dock target (defined in DockQueues.cpp,
// consumed by LaunchQueuedShips) and the math engine of the launch placement.
//
// Retail: Content.dll.

#pragma once

#include <list>
#include <map>

class CContentNpcShip;
struct CI3DMathEngine;
struct CContentNpcShipParams;

extern std::map<unsigned int, std::list<CContentNpcShipParams>> g_DockLaunchQueues;

CI3DMathEngine* GetSpaceMathEngine();

// Called by CSystemInfo::CreateNpcShip: a copy of *params joins g_DockLaunchQueues[dockTarget],
// then the launch pump runs. Returns whether that queue is still not empty.
bool __cdecl QueueDockLaunch(CContentNpcShipParams const* params, unsigned int dockTarget,
                             CContentNpcShip** outShip);

// Also run by the SpaceSupport heartbeat: creates the NPC ships waiting in g_DockLaunchQueues
// whose dock target lets them out -- jump gates / holes / airlocks jump them in, bases and
// docking rings take a terminal first and launch them from it. Returns the last created ship
// whose params' Longevity is not negative.
CContentNpcShip* __cdecl LaunchQueuedShips();
