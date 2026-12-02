// What the SpaceSupport controller (SpaceSupport.cpp) shares with the rest of the module:
// the spawn formation placement, the exclusion sphere test, the guided-ship list and the
// best-path helper.
//
// The dock queues of the same translation unit are in DockQueues.h.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840).

#pragma once

#include <list>
#include <vector>

class CContentNpcShip;
class Vector;                      // common_ini.h
struct CContentNpcShipParams;      // NpcShip.h (TU43)
struct SpacePopExclusionSphere;   // SpacePop.h
struct SpawnPlan;                 // Guides.h (CGuideDesc +0x10)
struct SpawnRequest;              // SpacePop.h
struct CSystemInfo;                // m_SystemInfo.h (TU58)
struct SystemZone;                // m_SystemInfo.h (TU64)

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

// DAT_06fd1b9c (static init LAB_06f5cc60, atexit FUN_06f5cca0): NPC ships whose TU37 guide wants every SpaceSupport message. The TU37
// guides register their ship (FUN_06f60d60, push_back) and unregister it by nulling its entry
// (FUN_06f60da0); SpaceSupport's HandleMessage tail forwards each message to the non-null
// entries (CContentNpcShip::ForwardToGuide, FUN_06f34c30) and then erases the null ones.
extern std::list<CContentNpcShip*> g_SpaceSupportGuidedShips;

// FUN_06f616e0 (cdecl; callers SpacePop with (1, 0), TU53): Position against the spheres (a point is
// inside a sphere when its distance is strictly below the radius). No vector -> true.
// bAll && bInside: inside every sphere; bAll && !bInside: outside every sphere; !bAll &&
// bInside: inside at least one; !bAll && !bInside: outside at least one.
bool __cdecl TestExclusionSpheres(Vector const* position,
                                  std::vector<SpacePopExclusionSphere> const* spheres,
                                  bool const* all, bool const* inside);

struct NNPathLeg;                 // MissionObject.h

// FUN_06f5e910 (cdecl; only caller GameSupport msg 0x31): BuildNNPath (SpacePaths.h,
// FUN_06f5ea40) with the last seven arguments; when it returns false (no lane path needed)
// Legs is emptied and receives the single kind-1 leg From -> To (objects 0). Returns
// BuildNNPath's result. The first argument is not read.
bool __cdecl BuildBestPathLegs(unsigned int unused, CSystemInfo* system, Vector const* from,
                               Vector const* to, std::list<NNPathLeg>* legs, int flags,
                               float const* range, int unused7);
