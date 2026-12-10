// The SpacePop controller's entry points that other Content files use: the flag and sphere
// accessors, the exclusion spheres and the population request.
//
// SpacePopSetGcsClampEnabled is declared in ContentInternal.h (defined in Content.cpp).
//
// Retail: Content.dll.

#pragma once

#include "NPCs/ContentSpaceObj.h"

#include <vector>

class CContentPlayerShip;     // ContentPlayerState.h
struct CContentNpcShipParams; // ContentNpcShip.h
struct CSystemInfo;           // SystemInfo.h
struct SystemZone;           // SystemZoneEnumerator.h

// One exclusion sphere of SpacePop (SpacePopAddExclusionSphere adds,
// SpacePopRemoveExclusionSphere removes).
struct SpacePopExclusionSphere
{
    float x;
    float y;
    float z;
    float Radius;
};

// SpacePop's exclusion spheres.
extern std::vector<SpacePopExclusionSphere> g_SpacePopExclusionSpheres;

// SpawnRequest::ZoneList, the zone list of CollectSpacePopZones a heartbeat request serves.
enum SpawnZoneList
{
    SPAWN_ZONES_AT_SHIP = 0,     // the zones at the ship (also every arrival)
    SPAWN_ZONES_ADDITIVE = 1,   // the additive zones within 2000
    SPAWN_ZONES_AHEAD = 2       // the zones ahead of the ship
};

// The population request SpacePop hands to the zone populations (Populate / PopulateUpTo)
// and through them to the encounter spawner. Only SpacePop builds it.
struct SpawnRequest
{
    // Set for the population around a ship that just launched / jumped in / left a trade lane
    // (PopulateArrival), clear for the heartbeat population (PopulateZones). With it set the
    // spawner takes every encounter, SuppressHails the created ships and, in single player,
    // sets the first block's InitialLifeTime (SpawnFormation).
    bool Arrival;
    // Which zone list of CollectSpacePopZones the heartbeat request serves (SpawnZoneList,
    // PopulateZones); SPAWN_ZONES_AT_SHIP for arrivals. Read by the trade-lane spawn placement
    // (SpawnPlacement.cpp): SPAWN_ZONES_AT_SHIP searches the lanes near the ship when its zone
    // is a trade lane and avoids the end rings, any other always takes a middle ring,
    // SPAWN_ZONES_AHEAD drops the 3750 ring offset.
    unsigned int ZoneList;
    unsigned int ControllerID;              // g_SpacePopControllerID
    CContentPlayerShip* PlayerShip;         // the ship the population is for
    SpaceObjPlacement Placement;           // orientation and position
    Vector Velocity;                        // the ship's linear velocity (0 = none)
    // A copy of g_SpacePopExclusionSpheres.
    std::vector<SpacePopExclusionSphere> ExclusionSpheres;

    // The original writes the identity placement first and then overwrites it with
    // the by-value argument.
    SpawnRequest(bool inArrival, unsigned int inZoneList, unsigned int inControllerID,
                  CContentPlayerShip* inPlayerShip, SpaceObjPlacement const& inPlacement,
                  Vector const& inVelocity,
                  std::vector<SpacePopExclusionSphere> const* inExclusionSpheres);
};

// SpacePop's controller ID, written by the CSpacePop constructor. Read by
// SpacePopClampBlockAttitudes and CContentNpcShip::IsSpacePopShip (an NPC ship owned by
// SpacePop has this controller id).
extern unsigned int g_SpacePopControllerID;

// The random-population attack clamp. The original has no accessor function: the byte is
// read and written in place -- set by the Mission_01a/01b constructors, the mission code and
// Act_RpopAttClamp; read by the mission code (save "att_clamp"), SpacePopClampBlockAttitudes
// and others.
extern unsigned char g_SpacePopAttackClamp;

// The hostile clamp, 1 at start: set by the mission code and by Act_HostileClamp, read by the
// mission code and the encounter spawner. While it is 0, the single-player encounter spawner
// skips formations of factions hostile to the player (standing <= -0.6).
void __cdecl SpacePopSetHostileClamp(unsigned char enabledByte);
unsigned char __cdecl SpacePopGetHostileClamp();
// The system's rpop_solar_detection, 1 at start: the setter stores the byte in single player
// only (called by CSystemInfo); the getter returns it in single player and 1 otherwise.
void __cdecl SpacePopSetSolarDetection(unsigned char enabledByte);
unsigned char __cdecl SpacePopGetSolarDetection();

// The population flags and the exclusion spheres.
void __cdecl SpacePopSetPopulationEnabled(unsigned char enabledByte);
unsigned char __cdecl SpacePopGetPopulationEnabled();
void __cdecl SpacePopSetEncounterEnabled(unsigned char enabledByte);
unsigned char __cdecl SpacePopGetEncounterEnabled();
void __cdecl SpacePopSetAttackClamp(unsigned char enabledByte);
bool __cdecl SpacePopPositionIsExcluded(Vector const* position);
void __cdecl SpacePopAddExclusionSphere(float x, float y, float z, float radius);
void __cdecl SpacePopRemoveExclusionSphere(float x, float y, float z, float radius);
void __cdecl SpacePopClearExclusionSpheres();

// Called by the encounter spawner once per created block: with g_SpacePopAttackClamp off
// only when the player's flags have PLAYER_FLAG_MISSION_AREA: the ship's block and every NPC
// ship / player ship of the system that belongs to the other side (SpacePop vs not) get their
// mutual attitudes raised to at least -0.59.
void __cdecl SpacePopClampBlockAttitudes(CContentPlayerShip* playerShip,
                                         CContentNpcShipParams const* params);
// The populated zones around placement. outAtShip = the zones within 10 of the position that
// have a patrol path plus the smallest one without (inserted at a random place); *outBlocked
// = one of them has density 0 (then the other two lists stay empty). outNear = the
// population_additive zones within 2000; outAhead = the population_additive zones of the
// 70x55 degree, 4000 deep view frustum whose surface is within 4000.
void __cdecl CollectSpacePopZones(CSystemInfo* system, SpaceObjPlacement const* placement,
                                  std::vector<SystemZone*>* outAtShip,
                                  std::vector<SystemZone*>* outNear,
                                  std::vector<SystemZone*>* outAhead, bool* outBlocked);

// SpacePop calls it with (true, false). position against the spheres (a point is inside a
// sphere when its distance is strictly below the radius). No vector -> true.
// all && inside: inside every sphere; all && !inside: outside every sphere; !all && inside:
// inside at least one; !all && !inside: outside at least one.
bool __cdecl TestExclusionSpheres(Vector const* position,
                                  std::vector<SpacePopExclusionSphere> const* spheres,
                                  bool const* all, bool const* inside);
