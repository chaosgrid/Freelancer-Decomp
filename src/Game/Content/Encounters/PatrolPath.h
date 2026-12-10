// The zone path of a system: the zones sharing one "path_label", chained in path-index order
// into a polyline of points.
//
// CSystemInfo owns the paths and every zone of a path points at it. The class name is the
// port's.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"

#include <map>
#include <vector>

struct CSystemInfo;
struct ZonePathLabel;

// PatrolPath::Objects element: a space object near the path and the indices of the path
// points it is near.
struct PatrolPathObject
{
    unsigned int ObjectID = 0;
    std::vector<int> PointIndices;      // indices into PatrolPath::Points
};

// One element of PatrolPath::GetZoneSegments: the two points of PatrolPath::Points one path
// step spans.
struct PatrolPathSegment
{
    int FirstPoint;                     // step index
    int SecondPoint;                    // step index + 1
};

// PatrolPath::Usage (the "usage" keys of the zone's path_label).
enum PathUsage
{
    PATH_USAGE_PATROL = 0x1,    // "patrol"
    PATH_USAGE_TRADE = 0x10     // "trade"
};

// One zone path of a system: the polyline through the zones sharing a path_label, the
// objects near its points and the steps of each zone.
struct PatrolPath
{
    std::vector<PatrolPathObject> Objects;         // filled by RegisterObject
    IDString Label;                                // the shared "path_label"
    std::vector<Vector> Points;                     // the path polyline
    // Zone id -> the steps (indices of the path's zones in path-index order) of that
    // zone; step i spans Points[i]..Points[i + 1].
    std::map<unsigned int, std::vector<int>> ZoneSteps;
    CSystemInfo* System = nullptr;
    bool Loop = false;                             // the last point meets the first
    bool MissionEligible = false;                  // first label's "mission_eligible"
    unsigned int Usage = 0;                         // first label's "usage" bits

    // Takes pointers to the two iterators of the label range [first, last) of one
    // path_label; the labels' Start / End are written here.
    PatrolPath(ZonePathLabel* const* first, ZonePathLabel* const* last,
                CSystemInfo* inSystem);

    // Records objectID against every point closer than 5000 to
    // position; true when at least one point was.
    bool RegisterObject(unsigned int objectID, Vector const* position);
    // out = copies of the objects (each once) of type typeMask near
    // a point with index in [first, last] (-1 = the path's first / last point); when
    // first > last the range wraps around the end of the path.
    void FindObjectsInRange(std::vector<PatrolPathObject>* out, int first, int last,
                            unsigned int typeMask);
    // out = the point indices of objectID, empty when it is not
    // registered.
    void GetObjectPointIndices(unsigned int const* objectID, std::vector<int>* out);
    // out = the segments of zoneID's steps; false (out empty) when the
    // zone is not on the path.
    bool GetZoneSegments(unsigned int zoneID, std::vector<PatrolPathSegment>* out);
    // out = the zone ids of the path in ascending order; returns the
    // count.
    int GetZoneIDs(std::vector<unsigned int>* out);
};
