// Small vector and matrix helpers retail keeps in EngineLight.cpp but calls from outside the light
// code: the negate, length and scale of a 3-float vector, a nibble pack, and the store of column 2
// of a 3x3 matrix.
//
// The definitions are in Graphics/EngineLight.cpp.
//
// Retail: freelancer.exe, Client\cmn\EngineLight.cpp.

#pragma once

#include "Math/Math3D.h"

// FUN_00411350 — generic 3-float negate. Lives in EngineLight.cpp in retail (most callers are
// outside this subsystem).
void Vec3Negate(Vector* out, Vector const* in);
// FUN_00410190 (thiscall on a 3-float vector) — sqrt((x*x + y*y) + z*z), left on the FPU
// (so returned as double).
double Vec3Length(Vector const* v);
// FUN_00411d60 — generic Out = Scalar * V.
void ScaleVec3(float* out, float const* v, float scalar);
// FUN_00411c50 — pack two nibbles into a byte-ish uint: *Out = (Lo & 0xF) | (Hi << 4). Purpose
// beyond the raw bit-op not recovered.
void PackNibbleByte(unsigned int* out, int hi, unsigned int lo);
// FUN_00411f70 — write column 2 of a row-major 3x3 (elements 2, 5, 8). Also called from outside
// the light code.
void MatrixSetColumn2(Matrix* matrix9, Vector const* vec3);
