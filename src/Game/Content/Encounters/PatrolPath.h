// The zone path of a system: the zones sharing one "path_label", chained in path-index order
// into a polyline of points.
//
// m_SystemInfo (TU58) owns the paths (CSystemInfo +0x50, built by FUN_06f76380) and every zone
// of a path points at it (SystemZone +0x0c, TU64 FUN_06fa8120). Retail's own class name is
// not in the binary (no RTTI).
//
// Retail: Content.dll, the COMDAT run at the head of TU45 (06f37110-06f38e00).

#pragma once

#include "Common/FLIDMaker.h"      // ID_String
#include "Common/INIReader.h"     // Vector

#include <map>
#include <vector>

struct CSystemInfo;
struct ZonePathLabel;

// +0x00 vector element, retail 0x14 bytes (element copy FUN_06f310f0, dtor FUN_06f98760): a
// space object near the path and the indices of the path points it is near.
struct PatrolPathObject
{
    unsigned int objectID = 0;          // +0x00
    std::vector<int> pointIndices;      // +0x04 indices into PatrolPath::Points
};

// One element of PatrolPath::GetZoneSegments, retail 8 bytes (copy FUN_06f305b0): the two
// points of PatrolPath::Points one path step spans.
struct PatrolPathSegment
{
    int firstPoint;                     // +0x00 step index
    int secondPoint;                    // +0x04 step index + 1
};

// PatrolPath::Usage (the "usage" keys of the zone's path_label).
enum PathUsage
{
    PATH_USAGE_PATROL = 0x1,    // "patrol"
    PATH_USAGE_TRADE = 0x10     // "trade"
};

// Retail 0x44 bytes. Ctor FUN_06f37110; copy and dtor are member-wise (the ctor's unwind
// funclets destroy +0x24 FUN_06f377f0, +0x14 and +0x00).
struct PatrolPath
{
    std::vector<PatrolPathObject> m_Objects;         // +0x00 RegisterObject FUN_06f378c0
    IDString m_Label;                                // +0x10 the shared "path_label"
    std::vector<Vector> m_Points;                     // +0x14 the path polyline
    // +0x24: zone id -> the steps (indices of the path's zones in path-index order) of that
    // zone; step i spans Points[i]..Points[i + 1].
    std::map<unsigned int, std::vector<int>> m_ZoneSteps;
    CSystemInfo* m_System = nullptr;                  // +0x38
    bool m_Loop = false;                             // +0x3c the last point meets the first
    bool m_MissionEligible = false;                  // +0x3d first label's "mission_eligible"
    unsigned int m_Usage = 0;                         // +0x40 first label's "usage" bits

    // FUN_06f37110 (RET 0xc). Retail takes pointers to the two iterators of the label range
    // [First, Last) of one path_label; the labels' Start / End are written here.
    PatrolPath(ZonePathLabel* const* first, ZonePathLabel* const* last,
                CSystemInfo* inSystem);

    // FUN_06f378c0 (RET 8): records ObjectId against every point closer than 5000 to
    // Position; true when at least one point was.
    bool RegisterObject(unsigned int objectID, Vector const* position);
    // FUN_06f37aa0 (RET 0x10): Out = copies of the objects (each once) of type TypeMask near
    // a point with index in [First, Last] (-1 = the path's first / last point); when
    // First > Last the range wraps around the end of the path.
    void FindObjectsInRange(std::vector<PatrolPathObject>* out, int first, int last,
                            unsigned int typeMask);
    // FUN_06f37d30 (RET 8): Out = the point indices of ObjectId, empty when it is not
    // registered.
    void GetObjectPointIndices(unsigned int const* objectID, std::vector<int>* out);
    // FUN_06f37ea0 (RET 8): Out = the segments of ZoneId's steps; false (Out empty) when the
    // zone is not on the path.
    bool GetZoneSegments(unsigned int zoneID, std::vector<PatrolPathSegment>* out);
    // FUN_06f37ff0 (RET 4): Out = the zone ids of the path in ascending order; returns the
    // count.
    int GetZoneIDs(std::vector<unsigned int>* out);
};
