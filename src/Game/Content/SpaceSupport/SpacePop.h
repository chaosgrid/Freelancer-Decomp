// The SpacePop controller's entry points that other Content files use: the flag and sphere
// accessors, the exclusion spheres and the population request.
//
// SpacePopSetGcsClampEnabled is declared in ContentInternal.h (defined in Content.cpp).
//
// Retail: Content.dll, TU52 (06f5a2e0-06f5c760).

#pragma once

#include "NPCs/ContentSpaceObj.h"          // SpaceObjPlacement, Vector

#include <vector>

class CContentPlayerShip;     // ContentPlayerState.h (TU46)
struct CContentNpcShipParams; // ContentNpcShip.h (TU43)
struct CSystemInfo;           // SystemInfo.h (TU58)
struct SystemZone;           // SystemZoneEnumerator.h (TU64)

// One exclusion sphere of SpacePop (16 bytes; FUN_06f5a840 adds, FUN_06f5aaf0 removes).
struct SpacePopExclusionSphere
{
    float x;
    float y;
    float z;
    float radius;
};

// DAT_06fd0e54 (allocator byte; first/last/end at DAT_06fd0e58/5c/60): SpacePop's exclusion
// spheres; static init LAB_06f5a4e0, atexit FUN_06f5a510.
extern std::vector<SpacePopExclusionSphere> g_SpacePopExclusionSpheres;

// SpawnRequest::zoneList, the zone list of FUN_06f5b000 a heartbeat request serves.
enum SpawnZoneList
{
    SPAWN_ZONES_AT_SHIP = 0,     // the zones at the ship (also every arrival)
    SPAWN_ZONES_ADDITIVE = 1,   // the additive zones within 2000
    SPAWN_ZONES_AHEAD = 2       // the zones ahead of the ship
};

// The population request SpacePop hands to the zone populations (TU30 FUN_06ef95d0 /
// FUN_06ef9a60) and through them to the encounter spawner (TU29 FUN_06ef54e0), retail 0x5c
// bytes on the stack of its builders. Ctor TU53 FUN_06f63a80 (all five callers are SpacePop);
// the dtor (inlined, and the EH funclet FUN_06f5bb20) frees the sphere vector.
struct SpawnRequest
{
    // +0x00: 1 for the population around a ship that just launched / jumped in / left a trade
    // lane (FUN_06f5beb0), 0 for the heartbeat population (FUN_06f5b690). With it set the
    // spawner takes every encounter, SuppressHails the created ships and, in single player,
    // sets the first block's +0x108 (TU29 SpawnFormation).
    bool arrival;
    // +0x04: which zone list of FUN_06f5b000 the heartbeat request serves: 0 the zones at the
    // ship, 1 the additive zones within 2000, 2 the zones ahead (FUN_06f5b690); 0 for arrivals.
    // Read by the TU53 trade-lane spawn placement (SpawnPlacement.cpp): 0 searches the lanes
    // near the ship when its zone is a trade lane and avoids the end rings, non-zero always
    // takes a middle ring, 2 drops the 3750 ring offset.
    unsigned int zoneList;
    unsigned int controllerID;              // +0x08 g_SpacePopControllerID
    CContentPlayerShip* playerShip;         // +0x0c the ship the population is for
    SpaceObjPlacement placement;           // +0x10 orientation, position at +0x34
    Vector velocity;                        // +0x40 the ship's linear velocity (0 = none)
    // +0x4c: a copy of g_SpacePopExclusionSpheres (the ctor's vector assignment).
    std::vector<SpacePopExclusionSphere> exclusionSpheres;

    // FUN_06f63a80: retail writes the identity placement first and then overwrites it with
    // the by-value argument.
    SpawnRequest(bool inArrival, unsigned int inZoneList, unsigned int inControllerID,
                  CContentPlayerShip* inPlayerShip, SpaceObjPlacement const& inPlacement,
                  Vector const& inVelocity,
                  std::vector<SpacePopExclusionSphere> const* inExclusionSpheres);
};

static_assert(sizeof(SpaceObjPlacement) == 0x30, "FSpawnRequest +0x10 block");

// DAT_06fd0e64: SpacePop's controller ID, written by the SpacePop ctor FUN_06f5a550.
// Readers: FUN_06f5a5d0 and TU43 FUN_06f33e80 (an NPC ship owned by SpacePop: ship +0x170 ==
// this id).
extern unsigned int g_SpacePopControllerID;

// DAT_06fd1c78: the random-population attack clamp. Retail has no accessor function: the
// byte is read and written in place -- set by the Mission_01a/01b ctors, TU21 and
// Act_RpopAttClamp; read by TU21 (save "att_clamp"), SpacePop FUN_06f5a5d0 and TU56.
extern unsigned char g_SpacePopAttackClamp;

// DAT_06fce76a (1 in .data): FUN_06f5a7b0 stores the byte (callers TU21 and the Act slot
// LAB_06ecafe0 of vtable 06fb5e20, next to the Act_HostileClamp ctor), FUN_06f5a7a0 returns
// it (TU21, TU29 Spawn). The name follows that Act; unconfirmed.
void __cdecl SpacePopSetHostileClamp(unsigned char enabledByte);
unsigned char __cdecl SpacePopGetHostileClamp();
// DAT_06fce76b (1 in .data), the system's rpop_solar_detection: FUN_06f5a7c0 stores the
// byte in single player only (callers m_SystemInfo); FUN_06f5a7e0 returns it in single player
// and 1 otherwise (callers TU53).
void __cdecl SpacePopSetSolarDetection(unsigned char enabledByte);
unsigned char __cdecl SpacePopGetSolarDetection();

// SpacePop exclusion spheres (retail DAT_06fd0e58/5c/60).
void __cdecl SpacePopSetPopulationEnabled(unsigned char enabledByte);
unsigned char __cdecl SpacePopGetPopulationEnabled();
void __cdecl SpacePopSetEncounterEnabled(unsigned char enabledByte);
unsigned char __cdecl SpacePopGetEncounterEnabled();
void __cdecl SpacePopSetAttackClamp(unsigned char enabledByte);
bool __cdecl SpacePopPositionIsExcluded(Vector const* position);
void __cdecl SpacePopAddExclusionSphere(float x, float y, float z, float radius);
void __cdecl SpacePopRemoveExclusionSphere(float x, float y, float z, float radius);
void __cdecl SpacePopClearExclusionSpheres();

// FUN_06f5a5d0 (cdecl; caller TU29, once per created block): with the attack clamp
// DAT_06fd1c78 off only when the player's flags have bit 2: the ship's block and every NPC
// ship / player ship of the system that belongs to the other side (SpacePop vs not) get their
// mutual attitudes raised to at least -0.59 (DAT_06fd0e4c).
void __cdecl SpacePopClampBlockAttitudes(CContentPlayerShip* playerShip,
                                         CContentNpcShipParams const* params);
// FUN_06f5b000 (cdecl; callers SpacePop, TU58): the populated zones around
// Placement. OutAtShip = the zones within 10 of the position that have a patrol path plus
// the smallest one without (inserted at a random place); *OutBlocked = one of them has
// density 0 (then the other two lists stay empty). OutNear = the population_additive zones
// within 2000; OutAhead = the population_additive zones of the 70x55 degree, 4000 deep view
// frustum whose surface is within 4000.
void __cdecl CollectSpacePopZones(CSystemInfo* system, SpaceObjPlacement const* placement,
                                  std::vector<SystemZone*>* outAtShip,
                                  std::vector<SystemZone*>* outNear,
                                  std::vector<SystemZone*>* outAhead, bool* outBlocked);

// FUN_06f616e0 (cdecl; callers SpacePop with (1, 0), TU53): Position against the spheres (a point is
// inside a sphere when its distance is strictly below the radius). No vector -> true.
// bAll && bInside: inside every sphere; bAll && !bInside: outside every sphere; !bAll &&
// bInside: inside at least one; !bAll && !bInside: outside at least one.
bool __cdecl TestExclusionSpheres(Vector const* position,
                                  std::vector<SpacePopExclusionSphere> const* spheres,
                                  bool const* all, bool const* inside);
