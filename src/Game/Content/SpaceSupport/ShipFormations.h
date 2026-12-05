// The formation helpers of the dock queues and the spawners: formation members and leaders,
// forming and dissolving formations, ship relocation and the ship counts near a point.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840).

#pragma once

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

// FUN_06f66220 (45 callers): appends to Out every ship of formation FormationId -- per system
// the space objects, then every player ship -- and sorts all of Out by the formation slot.
// FormationId -1 does nothing.
void __cdecl CollectFormationMembers(std::vector<CContentShipBase*>* out, unsigned int formationID);

// FUN_06f67660: the leader (slot 0, or formation -1) of formation FormationId; null when none.
CContentShipBase* __cdecl FindFormationLeader(unsigned int formationID);

// FUN_06f671a0: resubmit Ship's state graph (escort behind its leader, else leader) and its
// formation state.
void __cdecl ResetFormationState(CContentShipBase* ship);

// FUN_06f67090: take Ship out of its formation; a leader dissolves the whole formation.
void __cdecl RemoveFromFormation(CContentShipBase* ship);

// FUN_06efeb00 (TU33, lives in GameSupport.cpp): ++DAT_06fcf42c, the new formation id.
unsigned int __cdecl AllocateFormationID();

// FUN_06f66dc0: every other member of Ship's formation leaves it; the ships of the players
// among them are appended to Ships first.
void __cdecl ReleaseFormationMembers(CContentShipBase* ship, std::list<CContentShipBase*>* ships);

// FUN_06f66ec0: the ships of Ships become a new formation laid out by Formation -- NPC ships
// take the non-player slots in list order, player ships the first player slot (every player
// the same one).
void __cdecl FormFormation(std::list<CContentShipBase*>* ships, Formation* formation,
                           bool releaseLeaderFollowers);

// FUN_06f67740: into no system the ship's docking is cancelled first; then the dock queues are
// updated (tail jump to FUN_06f6c250).
void __cdecl RelocateShip(unsigned int const* shipID, unsigned int const* systemID,
                          Vector const* position, Matrix const* orientation);

// FUN_06f682c0 (only caller the TU21 mission vibe setter FUN_06ec9b30): the attitude is Lo
// (Lo == Hi) or Lo + rand() / 32768 * (Hi - Lo); -2.0f when either GetRep fails.
float __cdecl SetObjectAttitude(unsigned int objA, unsigned int objB, float lo, float hi);

// FUN_06f66690 (SpaceSupport msg 0x19): *ShipId asks to join *LeaderId's formation. 0 =
// joined; -4 no leader ship, -3 no requesting ship, -1 already together, -8 formation records
// missing / the formation's first member is a wingman / players not grouped, -9 the formation
// docks at a gate locked for the player (or a 0x120-type target), -5 no free slot.
int __cdecl HandleFormationRequest(unsigned int const* shipID, unsigned int const* leaderID,
                                   CSystemInfo* system);

// FUN_06f66c80: the blocks become one new formation laid out by Formation around Placement --
// block i takes slot i unless that is a player slot (then it keeps its own values; i still
// advances), then every block is placed at its slot.
void __cdecl PlaceFormationBlocks(std::list<CContentNpcShipParams>* blocks, Formation* formation,
                                  Transform const* placement);

// FUN_06f67440: the NPC ships of System (m_ExcludeFromShipCount clear) within *Radius of the
// placement, or -- when *ConeRange > 0 -- within *ConeRange and inside the 35 degree cone
// around the placement's -z axis; with ClassId only ships of that class count.
int __cdecl CountNpcShipsNear(CSystemInfo* system, SpaceObjPlacement const* placement,
                              float const* radius, float const* coneRange,
                              unsigned int const* classID);
