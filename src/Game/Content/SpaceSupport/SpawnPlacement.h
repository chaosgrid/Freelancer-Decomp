// The spawn formation placement and the guide targets of a spawned leader. The code is in
// SpawnPlacement.cpp.
//
// Retail: Content.dll.

#pragma once

#include <list>
#include <vector>

struct CContentNpcShipParams;      // ContentNpcShip.h
struct SpawnPlan;                 // Guides.h
struct SpawnRequest;              // SpacePop.h
struct CSystemInfo;                // SystemInfo.h
struct SystemZone;                // SystemZoneEnumerator.h

// Called by EncounterParameters::SpawnFormation: places the formation blocks for request.
// arrival (the formation's arrival flags, by value) is copied; an arrival adds cruising in (7)
// and -- unless the leader is a patrol-path leader -- buzzing (8) instead of the trade lane
// (1). While plan->Kind is SPAWN_PLAN_NONE a random set method is tried and cleared: 1 trade
// lane, 2..6 dock launch (all five cleared), 7 cruise, 8 buzz. False when no method is left.
bool __cdecl PlaceSpawnFormation(SpawnRequest const* request, CSystemInfo* system,
                                 SystemZone* zone, double const* zoneCreationDistance,
                                 std::vector<unsigned char> arrival, SpawnPlan* plan,
                                 unsigned int const* faction,
                                 std::list<CContentNpcShipParams>* blocks);

// Called by EncounterParameters::SpawnFormation and others: the two trade targets of the
// leader's guide description (a CGuideDesc, not null-tested; CGuideDesc::SetTargets) from the
// plan: a dock launch starts at the launcher; a trade-lane arrival picks near the lane's far
// end, then a second target near its entry end or at the far end of another lane within
// 20000; a path formation picks along the zone path (writing plan->PathPoint); otherwise near
// the leader or anywhere in the system (the dockable object types). A GUIDE_TYPE_WANDER leader
// gets one target twice.
void __cdecl SetLeaderGuideTargets(CSystemInfo* system, SpawnPlan* plan,
                                   CContentNpcShipParams* leader);
