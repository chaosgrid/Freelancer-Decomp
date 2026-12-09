// Squared length, length and normalise of a Vector, with double
// intermediates in one fixed operand order. Callers that keep a result unrounded hold it as
// double; callers that store it round once.
//
// Port-only: one shared copy of helpers that the game's modules each compile on their own.

#pragma once

#include <cmath>

#include "Math/Math3D.h"

// (x*x + y*y) + z*z.
inline double LengthSquaredX87(Vector const& v)
{
    return ((double)v.x * v.x + (double)v.y * v.y) + (double)v.z * v.z;
}

// sqrt((x*x + y*y) + z*z), unrounded.
inline double LengthX87(Vector const& v)
{
    return std::sqrt(LengthSquaredX87(v));
}

// v scaled by the unrounded 1 / LengthX87(v), each component rounded once. No zero test: a
// zero vector divides by zero.
inline void NormalizeX87(Vector& v)
{
    double const inv = 1.0 / LengthX87(v);
    v.x = (float)(inv * v.x);
    v.y = (float)(inv * v.y);
    v.z = (float)(inv * v.z);
}
