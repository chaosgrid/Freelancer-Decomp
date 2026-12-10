// The formation helpers of the dock queues and the spawners: formation members and leaders,
// forming and dissolving formations, ship relocation and the ship counts near a point.
//
// Retail: Content.dll.

#pragma once

#include "Common/PubTypes.h"

#include <list>
#include <vector>

class CContentShipBase;
struct SpaceObjPlacement;
class Transform;
class Matrix;
struct Formation;
class Vector;
struct CContentNpcShipParams;
struct CSystemInfo;

// Appends to out every ship of formation formationID -- per system the space objects, then
// every player ship -- and sorts all of out by the formation slot. NO_FORMATION_ID does
// nothing.
void __cdecl CollectFormationMembers(std::vector<CContentShipBase*>* out, unsigned int formationID);

// The leader (slot 0, or formation -1) of formation formationID; null when none.
CContentShipBase* __cdecl FindFormationLeader(unsigned int formationID);

// Resubmit ship's state graph (escort behind its leader, else leader) and its
// formation state.
void __cdecl ResetFormationState(CContentShipBase* ship);

// Take ship out of its formation; a leader dissolves the whole formation.
void __cdecl RemoveFromFormation(CContentShipBase* ship);

// Defined in GameSupport.cpp: the next formation id from a running counter.
unsigned int __cdecl AllocateFormationID();

// Every other member of ship's formation leaves it; the ships of the players
// among them are appended to ships first.
void __cdecl ReleaseFormationMembers(CContentShipBase* ship, std::list<CContentShipBase*>* ships);

// The ships of ships become a new formation laid out by formation -- NPC ships
// take the non-player slots in list order, player ships the first player slot (every player
// the same one).
void __cdecl FormFormation(std::list<CContentShipBase*>* ships, Formation* formation,
                           bool releaseLeaderFollowers);

// Into no system the ship's docking is cancelled first; then the dock queues are updated.
void __cdecl RelocateShip(unsigned int const* shipID, unsigned int const* systemID,
                          Vector const* position, Matrix const* orientation);

// Used by the mission vibe setter: the attitude is lo (lo == hi) or
// lo + rand() / 32768 * (hi - lo); -2.0f when either GetRep fails.
float __cdecl SetObjectAttitude(unsigned int objA, unsigned int objB, float lo, float hi);

// SpaceSupport msg 0x19: *shipID asks to join *leaderID's formation. OK = joined;
// LEADER_NOT_FOUND no leader ship, NOT_FOUND no requesting ship, SELF already together,
// REFUSED formation records missing / the formation's first member is a wingman / players not
// grouped, DOCK_TARGET_LOCKED the formation docks at a gate locked for the player (or at a
// docking ring or station), FULL no free slot.
FormationRtype __cdecl HandleFormationRequest(unsigned int const* shipID,
                                              unsigned int const* leaderID, CSystemInfo* system);

// The blocks become one new formation laid out by formation around placement --
// block i takes slot i unless that is a player slot (then it keeps its own values; i still
// advances), then every block is placed at its slot.
void __cdecl PlaceFormationBlocks(std::list<CContentNpcShipParams>* blocks, Formation* formation,
                                  Transform const* placement);

// The NPC ships of system (m_ExcludeFromShipCount clear) within *radius of the
// placement, or -- when *coneRange > 0 -- within *coneRange and inside the 35 degree cone
// around the placement's -z axis; with classID only ships of that class count.
int __cdecl CountNpcShipsNear(CSystemInfo* system, SpaceObjPlacement const* placement,
                              float const* radius, float const* coneRange,
                              unsigned int const* classID);
