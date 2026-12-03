// Oriented-box helpers shared by the PathfindManager user-zone probe and the zone shapes.
//
// Both helpers are defined in common_pathfind.cpp and used by common_zone.cpp.
//
// Port-only: shared declarations; retail exports neither helper.

#pragma once


#include "Common/INIReader.h"  // Vector
#include "Common/Csys.h" // Matrix
#include <cstddef>

// FUN_062dbb90: Out = the 3DMathEngine's TransposeTransform (slot +0x38) of Src by M, bounced
// through a scratch Vector.
void MathTransposeTransformVia3DMathEngine(Vector* out, Matrix const* m, Vector const* src);

// The 0x3c-byte oriented box FUN_062dba00 works on: PathfindManager's UserZone
// {boxRotation, boxCenter, boxHalfExtent} and common_zone.cpp's FZoneFrame have this layout.
// Only HalfExtent is read.
struct OrientedBoxDesc
{
    Transform m_Frame;      // +0x00 orientation, +0x24 centre
    float m_HalfExtent[3];  // +0x30

    // FUN_062dba00 (thiscall, RET 8): Dst = Src snapped onto the box surface; returns whether
    // Src was outside (common_pathfind.cpp).
    bool ClampPointToBoxSurface(Vector const* src, Vector* dst) const;
};
static_assert(offsetof(OrientedBoxDesc, m_HalfExtent) == 0x30, "OrientedBoxDesc::HalfExtent offset");
static_assert(sizeof(OrientedBoxDesc) == 0x3c, "OrientedBoxDesc size");
