// Small vector and matrix helpers retail keeps in EngineLight.cpp but calls from outside the light
// code: the negate, length and scale of a 3-float vector, a nibble pack, and the store of column 2
// of a 3x3 matrix.
//
// The definitions are in Graphics/EngineLight.cpp.
//
// Retail: freelancer.exe, Client\cmn\EngineLight.cpp.

#pragma once

#include "Math/Math3D.h"

// Generic 3-float negate.
void Vec3Negate(Vector* out, Vector const* in);
// sqrt((x*x + y*y) + z*z), returned unrounded as double (x87).
double Vec3Length(Vector const* v);
// Generic out = scalar * v.
void ScaleVec3(float* out, float const* v, float scalar);
// Pack two nibbles into a byte-ish uint: *out = (lo & 0xF) | (hi << 4). Its purpose beyond the
// bit operation is not known.
void PackNibbleByte(unsigned int* out, int hi, unsigned int lo);
// Write column 2 of a row-major 3x3 (elements 2, 5, 8). Also called from outside the light
// code.
void MatrixSetColumn2(Matrix* matrix9, Vector const* vec3);
