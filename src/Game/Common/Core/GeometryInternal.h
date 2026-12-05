// The transpose helper shared by the PathfindManager user-zone probe and the zone shapes.
//
// Defined in PathfindManager.cpp and used by Zone.cpp and ZoneCull.cpp; the box record both use,
// ZoneFrame, is in Common/Geometry.h.
//
// Port-only: shared declaration; retail does not export the helper.

#pragma once


#include "Common/INIReader.h"  // Vector
#include "Common/Csys.h" // Matrix
#include <cstddef>

// FUN_062dbb90: Out = the 3DMathEngine's TransposeTransform (slot +0x38) of Src by M, bounced
// through a scratch Vector.
void MathTransposeTransformVia3DMathEngine(Vector* out, Matrix const* m, Vector const* src);
