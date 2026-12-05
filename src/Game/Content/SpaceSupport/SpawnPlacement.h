// The spawn formation placement and the guide targets of a spawned leader. The code is in
// SpawnPlacement.cpp.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840).

#pragma once

#include <list>
#include <vector>

struct CContentNpcShipParams;      // ContentNpcShip.h (TU43)
struct SpawnPlan;                 // Guides.h (CGuideDesc +0x10)
struct SpawnRequest;              // SpacePop.h
struct CSystemInfo;                // SystemInfo.h (TU58)
struct SystemZone;                // SystemZoneEnumerator.h (TU64)

// FUN_06f65f10 (cdecl; caller TU29 FUN_06ef4eb0; SpawnPlacement.cpp): places the
// formation Blocks for Request. Arrival (the formation's +0x44 flags, by value: the callee
// frees it) is copied; an arrival adds cruising in (7) and -- unless the leader is a patrol-
// path leader -- buzzing (8) instead of the trade lane (1). While Plan->Kind is 0 a random set
// method is tried and cleared: 1 trade lane, 2..6 dock launch (all five cleared), 7 cruise,
// 8 buzz. False when no method is left.
bool __cdecl PlaceSpawnFormation(SpawnRequest const* request, CSystemInfo* system,
                                 SystemZone* zone, double const* zoneCreationDistance,
                                 std::vector<unsigned char> arrival, SpawnPlan* plan,
                                 unsigned int const* faction,
                                 std::list<CContentNpcShipParams>* blocks);

// FUN_06f63cc0 (cdecl; callers TU29 FUN_06ef4eb0, TU60; SpawnPlacement.cpp):
// the two trade targets of the leader's guide description (an CGuideDesc, not null-tested;
// CGuideDesc::SetTargets) from the plan: a dock launch starts at the launcher; a trade-lane
// arrival picks near the lane's far end, then a second target near its entry end or at the
// far end of another lane within 20000; a path formation picks along the zone path (writing
// Plan->pathPoint); otherwise near the leader or anywhere in the system (type mask
// 0x600d60). A wander leader (type 4) gets one target twice.
void __cdecl SetLeaderGuideTargets(CSystemInfo* system, SpawnPlan* plan,
                                   CContentNpcShipParams* leader);
