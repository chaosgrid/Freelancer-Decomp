// The transpose helper shared by the PathfindManager user-zone probe and the zone shapes.
//
// Defined in PathfindManager.cpp and used by Zone.cpp and ZoneCull.cpp; the box record both use,
// ZoneFrame, is in Common/Geometry.h.
//
// Port-only: shared declaration; retail does not export the helper.

#pragma once


#include "Common/INIReader.h"
#include "Common/Csys.h"
#include <cstddef>

// Sets *out to the 3DMathEngine's TransposeTransform of src by m, through a scratch Vector.
void MathTransposeTransformVia3DMathEngine(Vector* out, Matrix const* m, Vector const* src);
