// Oriented-box helpers shared by the PathfindManager user-zone probe and the zone shapes.
//
// Both helpers are defined in common_pathfind.cpp and used by common_zone.cpp.
//
// Port-only: shared declarations; retail exports neither helper.

#pragma once


#include "common_ini.h"  // Vector
#include "common_csys.h" // Matrix
#include <cstddef>

// FUN_062dbb90: Out = the 3DMathEngine's TransposeTransform (slot +0x38) of Src by M, bounced
// through a scratch Vector.
void MathTransposeTransformVia3DMathEngine(Vector* out, Matrix const* m, Vector const* src);

// The 0x3c-byte oriented box FUN_062dba00 works on: PathfindManager's UserZone
// {boxRotation, boxCenter, boxHalfExtent} and common_zone.cpp's FZoneFrame have this layout.
// Only HalfExtent is read.
struct OrientedBoxDesc
{
    Transform frame;      // +0x00 orientation, +0x24 centre
    float halfExtent[3];  // +0x30
};
static_assert(offsetof(OrientedBoxDesc, halfExtent) == 0x30, "OrientedBoxDesc::HalfExtent offset");
static_assert(sizeof(OrientedBoxDesc) == 0x3c, "OrientedBoxDesc size");

// FUN_062dba00 (__thiscall on Box in retail): Dst = Src snapped onto the box surface; returns
// whether Src was outside.
bool ClampPointToBoxSurface(OrientedBoxDesc const* box, Vector const* src, Vector* dst);
