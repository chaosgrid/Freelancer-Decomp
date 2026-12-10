// The path and route helpers: the NN path builder over trade lanes, the path directives, the
// obstacle and clear-segment tests.
//
// Used by the guides, the mission NN path and the random missions. The NN path builder
// (BuildNNPath) plans a trip through a system over its trade lanes: each lane is a leg of kind
// NN_PATH_LEG_TRADE_LANE between its two end rings, the free flight before / after the lanes a
// leg of kind NN_PATH_LEG_FLIGHT. The legs are NNPathLeg (MissionNNPath.h).
//
// Retail: Content.dll.

#pragma once

#include "Common/PubAI.h"

#include <list>
#include <vector>

class CContentNpcShip;
struct CSystemInfo;          // SystemInfo.h
class CObjListDirective;      // ObjListDirective.h
struct NNPathLeg;            // MissionNNPath.h
struct TradeLaneRing;        // TradeLane.h

// False when a space object (pub::System::ScanObjects around the middle of the segment,
// radius max(length, 2000), type mask OBJ_SOLAR_NO_WAYPOINT_MASK) lies closer to the segment
// from-to than its radius (+ 600 for moons and planets); true otherwise and whenever the
// solar detection of SpacePop is off.
bool __cdecl IsSegmentClear(Vector const* from, Vector const* to, CSystemInfo* system);

// The objects of the system within reach of center (ScanObjects radius (1000 + range) / 2,
// mask OBJ_SOLAR_NO_WAYPOINT_MASK; an object counts when its centre is closer than
// range / 2 + its radius (+ 400 for moons and planets)). *outCenter = the mean of their
// centres (0 when none). True when there is at least one.
bool __cdecl FindObstacleCenter(unsigned int systemID, Vector center, float range,
                                Vector* outCenter);

// 16 points around center in the xz plane, at the angles i * pi / 8, each at its own random
// distance minRange + rand() / 32768 * (maxRange - minRange).
void __cdecl PickPointsAround(Vector const* center, float const* minRange, float maxRange,
                              Vector* outPoints);

// The ring of rings nearest to position; when target is given and a
// ring's plane (its -z axis through its position) separates position from target, the nearest
// such ring instead (when its id is not 0).
void __cdecl FindEntryRing(TradeLaneRing* out, Vector const* position,
                           std::vector<TradeLaneRing> const* rings, Vector const* target);

// *reputation's affiliation has a [BaseFaction] entry at *baseID
// (CContentBase::FindFaction; the base is not null-checked).
bool __cdecl IsBaseOfAffiliation(int const* reputation, unsigned int const* baseID);

// The fast square-root estimate of the path code and the goto guide: y = the fast inverse
// square root guess from the float of lengthSquared, then
// ((1.5 - y * y * lengthSquared * 0.5) * y) * lengthSquared, all in x87 precision.
double __cdecl FastLength(double lengthSquared);

// Plan from -> to through system's trade lanes into legs (which the caller passes empty or
// cleared). flags (callers pass 0x19) and unused7 (0 or 1) are not read; *range: a trip
// shorter than it needs no path (false). Returns false when no path is needed, true otherwise
// (legs then ends with the NN_PATH_LEG_FLIGHT leg to to).
bool __cdecl BuildNNPath(CSystemInfo* system, Vector const* from, Vector const* to,
                         std::list<NNPathLeg>* legs, int flags, float const* range,
                         int unused7);

// BuildNNPath, then one directive per leg appended to directives (the list holds one
// reference on each): NN_PATH_LEG_TRADE_LANE -> OBJLIST_DOCK at the leg's first ring towards
// its second, NN_PATH_LEG_FLIGHT -> OBJLIST_GOTO_VEC to the leg's end with range *range; both
// with Op.Priority = 1.
void __cdecl BuildPathDirectives(CSystemInfo* system, Vector const* from, Vector const* to,
                                 std::list<CObjListDirective*>* directives, int flags,
                                 float const* range);

class CContentShipBase;       // ContentShipBase.h

// otherID is a ship of ship's system (FindShip) that flies in ship's formation group (not
// NO_FORMATION_ID) or is ship itself; false when no such ship is known.
bool __cdecl IsSameShipOrFormation(CContentShipBase* ship, unsigned int otherID);

// pub::Reputation::SetAttitude from shipID towards otherID (and back when mutual).
// formations: every member of both formation groups (CollectFormationMembers, or the ship
// alone outside a group; otherID's group only when otherID is a ship, else otherID's own
// reputation); an NPC member's reputation is its handle's, a player member's
// pub::SpaceObj::GetRep. Without formations only the two objects, and never from a player
// ship.
void __cdecl SetFormationAttitudes(CSystemInfo* system, unsigned int shipID, unsigned int otherID,
                                   bool formations, bool mutual, float attitude);
