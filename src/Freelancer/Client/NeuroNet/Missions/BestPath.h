// The client's table of mission objectives: a map from mission id to BestPath, whose first
// entry is the route the nav map, the objectives list and the HUD waypoint show.
//
// Filled by the server messages that set, replace and update mission objectives; the BestPath*
// accessors read it.
//
// Retail: freelancer.exe.

#pragma once

// The map's first entry (the smallest key) is the route currently shown: the nav map's best
// path, its objectives and the HUD waypoint.
//
// Writers: SETMISSIONOBJECTIVES (clear, one entry, then BestPathObjectivesChanged),
// REPLACEMISSIONOBJECTIVE (one record), SETMISSIONOBJECTIVESTATE (one record's ObjectiveState)
// and the connect-list resets, which clear the map.

#include "Common/FmtStr.h"

#include <map>
#include <vector>

struct IObjRW;
class Vector;

// Values of BestPathWaypoint::ObjectiveState (from the server): the low nibble is the
// objective's state, the high bits are one-shot requests (below).
enum ObjectiveState
{
    // Marked on the nav map without a stop number; left out of its objective list.
    OBJECTIVE_STATE_NO_NUMBER = 9,
    OBJECTIVE_STATE_NUMBERED = 0xa // a numbered stop (ids 0x4df)
};
enum ObjectiveStateBits
{
    OBJECTIVE_STATE_MASK = 0xf,       // the state nibble
    OBJECTIVE_REQUEST_PENDING = 0x10, // StoryStarPushPending (mission-log queue)
    OBJECTIVE_REQUEST_HISTORY = 0x20, // StoryStarAddHistory (mission-log history)
    OBJECTIVE_REQUEST_RESET = 0x80    // StoryStarReset (story star reset)
};

// One waypoint record: a marker text whose tokens name a base (FmtStr::TAG_BASE), an object
// (FmtStr::TAG_REP_INSTANCE) or a nav-marker block (FmtStr::TAG_NAV_MARKER), and its state.
struct BestPathWaypoint
{
    FmtStr Marker;
    // From the server. The low nibble is the record kind the nav map's objective list reads
    // (OBJECTIVE_STATE_NO_NUMBER, OBJECTIVE_STATE_NUMBERED, anything else ids 0x331c);
    // BestPathFirstWaypointNotKind3 looks for the first one not NN_OBJECTIVE_COMPLETE. The
    // OBJECTIVE_REQUEST_* bits are one-shot requests BestPathObjectivesChanged serves and clears.
    unsigned ObjectiveState;

    // The object the first base or rep-instance token names: a base through the cached base
    // watcher (the base's docking solar, searched for only while the base's system is the
    // player's), a rep instance through ClientObjDB_FindEqObjByVibeID; null otherwise.
    IObjRW* ResolveObject() const;

    // The position and star system of the record: the base or rep-instance object's position
    // in the player's system, else the first nav-marker block's system and position; false when
    // neither.
    bool ResolvePosition(Vector* outPos, unsigned* outSystem) const;
};

// The value of one map entry: a mission's waypoints, title, text and type.
struct BestPath
{
    std::vector<BestPathWaypoint> Waypoints;
    // The mission title and text the nav map's info panel formats. SETMISSIONOBJECTIVES copies
    // them from its message.
    FmtStr Title;
    FmtStr Text;
    // 7 and 8 hide the nav map's abort-mission button; any other value is the mission id
    // CNNNavMap's abort sends (IServer::AbortMission).
    unsigned char MissionType;
};

extern std::map<unsigned, BestPath> g_BestPaths;

// The number of waypoints in the first route; 0 with no route or an
// unallocated vector.
int BestPathGetWaypointCount();

// Waypoint index of the first route; null with no route, a negative
// index, an unallocated vector or an index past the end (unsigned compare).
BestPathWaypoint* BestPathGetWaypoint(int index);

// The first route, null with none. The original returns the address of the waypoint vector
// inside the map node and its callers index from there; here the route itself is returned.
BestPath* BestPathGetFirst();

// The index of the first route's first waypoint whose ObjectiveState is not
// NN_OBJECTIVE_COMPLETE; -1 with no route, an unallocated or empty vector, or when every one is
// complete. Only caller: CNNNavMap::Draw, which drops the answer.
int BestPathFirstWaypointNotKind3();

// The first route has waypoints and its Text's mad-lib id is neither 0 nor 1. Caller:
// CNNNavMap.
bool BestPathHasText();

// A hash of waypoint index's tokens (0 without the record): from its mad-lib id, rotate left 1
// per token and add its value unless the tag is FmtStr::TAG_REP_INSTANCE or
// FmtStr::TAG_NAV_MARKER. The nav map caches its resolved position under it.
unsigned BestPathWaypointHash(int index);

// The objectives changed (SETMISSIONOBJECTIVES): raise the nav map's (g_NavMapRouteChanged) and
// the contact list's (g_HUDContactListRefreshRequested) refresh flags; with a route, drop the
// player's waypoints and serve every record's one-shot bits.
void BestPathObjectivesChanged();

struct ServerReplaceMissionObjectiveInfo; // IClientArgs.h
struct ServerSetMissionObjectivesInfo;
struct ServerMissionObjectiveStateInfo;

// REPLACEMISSIONOBJECTIVE: one record's marker and state.
void BestPathReplaceObjective(ServerReplaceMissionObjectiveInfo const* info);
// SETMISSIONOBJECTIVES: the mission's records, title, text and type.
void BestPathSetObjectives(ServerSetMissionObjectivesInfo const* info);
// SETMISSIONOBJECTIVESTATE: one record's new ObjectiveState.
void BestPathSetObjectiveState(ServerMissionObjectiveStateInfo const* info);
