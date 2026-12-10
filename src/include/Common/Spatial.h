// Spatial partitions of Common.dll: NewSpatial / FreeSpatial and the two concrete partitions
// behind them, CBspPartition ("BSP") and CLinearPartition ("Linear").
//
// The system's zone tree is built from SpatialEntry records. Implemented in
// src/Game/Common/Physics/Spatial.cpp.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "INIReader.h"

namespace Geometry { struct Sphere; struct Frustum; } // Geometry.h

// The entry the partitions store and Add / AddArray take. SYSTEM's zone-tree build fills one
// per listed zone as {zone, zone position, zone radius}.
struct SpatialEntry
{
    void* Object;
    Vector Position;
    float Radius;
};

// The result buffer the queries write into. Every caller builds it on the stack as
// {0x800, 0, items} (the SYSTEM queries, Server.dll pub::System::InZones).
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

// The segment QueryRay takes: origin, unit direction and length.
struct SpatialRay
{
    Vector Origin;
    Vector Direction;
    float Length;
};

// The base of CBspPartition and CLinearPartition. The original has no symbols for these
// methods, so the names below describe what both implementations do. Slot04 and Slot24 have
// no known caller and keep placeholder names.
struct ISpatialPartition
{
    virtual ~ISpatialPartition() {}
    // Both implementations return 0.
    virtual int Slot04() = 0;
    virtual void Clear() = 0;
    virtual void Remove(void* object) = 0;
    virtual void Add(SpatialEntry const* entry) = 0;
    virtual void AddArray(SpatialEntry const* entries, unsigned count) = 0;
    virtual int QueryFrustum(Geometry::Frustum const* frustum, SpatialQueryResult* result) = 0;
    virtual int QuerySphere(Geometry::Sphere const* sphere, SpatialQueryResult* result) = 0;
    virtual int QueryRay(SpatialRay const* ray, SpatialQueryResult* result) = 0;
    // Both implementations zero the six values.
    virtual void Slot24(unsigned long out[6]) = 0;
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

COMMON_API void __cdecl FreeSpatial(ISpatialPartition* spatial);
COMMON_API ISpatialPartition* __cdecl NewSpatial(char const* type);
