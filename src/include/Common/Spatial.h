// Spatial partitions of Common.dll: NewSpatial / FreeSpatial and the two concrete partitions
// behind them, BspPartition ("BSP") and LinearPartition ("Linear").
//
// The system's zone tree is built from SpatialEntry records. Implemented in
// src/Game/Common/Physics/Spatial.cpp.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "INIReader.h"

// Common.dll spatial partitions: NewSpatial / FreeSpatial and the two concrete partitions
// behind them, BspPartition ("BSP") and LinearPartition ("Linear"). The implementation is
// src/Game/Common/Physics/Spatial.cpp.

namespace Geometry { struct Sphere; struct Frustum; } // Geometry.h

// The 0x14-byte entry the partitions store and Add (+0x10) / AddArray (+0x14) take. SYSTEM's
// zone-tree build fills one per listed zone as {zone, zone->Pos, zone radius}
// (.text:0633b061-0633b0a6).
// Retail size 0x14.
struct SpatialEntry
{
    void* Object;
    Vector Position;
    float Radius;
};

// The result buffer the queries write into. Every retail caller builds it on the stack as
// {0x800, 0, items} (SYSTEM slots 8-12, Server.dll pub::System::InZones .text:06cfb640/06cfb760).
// The queries append while Count < Capacity and never reset Count.
struct SpatialQueryResult
{
    unsigned Capacity;
    unsigned Count;
    void* Items[0x800];

    // Append object when it is set and there is room (Common's
    // Spatial.cpp).
    void Append(void* object);
};

// The segment the ray query (+0x20) takes: BspPartition reads the origin at +0x00, the
// direction at +0x0c and the length at +0x18 (FUN_063310c0, FUN_063311e0).
// Retail size 0x1c.
struct SpatialRay
{
    Vector Origin;
    Vector Direction;
    float Length;
};

// RTTI .?AUISpatialPartition@@ -- the base of BspPartition (vftable .rdata:063a4920) and
// LinearPartition (.rdata:063a48ec). Ten slots; retail has no symbols for them, so the names
// below describe what both implementations do. +0x04 and +0x24 have no caller identified
// and keep slot names.
struct ISpatialPartition
{
    virtual ~ISpatialPartition() {}
    virtual int Slot04() = 0;                                                                // +0x04 both: return 0
    virtual void Clear() = 0;
    virtual void Remove(void* object) = 0;
    virtual void Add(SpatialEntry const* entry) = 0;
    virtual void AddArray(SpatialEntry const* entries, unsigned count) = 0;
    virtual int QueryFrustum(Geometry::Frustum const* frustum, SpatialQueryResult* result) = 0;
    virtual int QuerySphere(Geometry::Sphere const* sphere, SpatialQueryResult* result) = 0;
    virtual int QueryRay(SpatialRay const* ray, SpatialQueryResult* result) = 0;
    virtual void Slot24(unsigned long out[6]) = 0;                                           // +0x24 both: zero 6 dwords
};

// Call helpers kept for the existing callers (SYSTEM zone tree, client object DB, HUD).
inline void SpatialAddObject(ISpatialPartition* spatial, SpatialEntry const* entry)
{
    spatial->Add(entry);
}

inline int SpatialFill(ISpatialPartition* spatial, Geometry::Sphere const* query, SpatialQueryResult* result)
{
    return spatial->QuerySphere(query, result);
}

inline int SpatialFillFrustum(ISpatialPartition* spatial, Geometry::Frustum const* query,
                              SpatialQueryResult* result)
{
    return spatial->QueryFrustum(query, result);
}

// ?FreeSpatial@@YAXPAUISpatialPartition@@@Z (.text:06331940) / ?NewSpatial@@YAPAUISpatialPartition@@PBD@Z
// (.text:0632e9f0).
COMMON_API void __cdecl FreeSpatial(ISpatialPartition* spatial);
COMMON_API ISpatialPartition* __cdecl NewSpatial(char const* type);
