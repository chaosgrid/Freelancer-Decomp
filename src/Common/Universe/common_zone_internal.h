// Helpers shared by common_zone.cpp and common_zone_cull.cpp: the zone geometry records (sphere,
// segment, frame, ellipsoid), the vector and math-engine wrappers and the ellipsoid radius helpers.
//
// Private to those two files. The functions are inline and the variable is an inline variable, so
// that g_ZoneMathEngine, Systems.cpp's own 3DMathEngine pointer, exists once.
//
// Retail: Common.dll, Common\Systems.cpp.

#pragma once

#include "Universe/common_zone.h"
#include "common_archetype.h" // CacheString

#include "common_csys.h"  // Acquire3DMathEngine (FUN_06391cf0)
#include "common_misc.h"  // Geometry::Frustum / Sphere, FrustumCull, SphereCull
#include "Core/common_geometry_internal.h" // MathTransposeTransformVia3DMathEngine, ClampPointToBoxSurface
#include "x86math.h"

#include "DALib.h"
#include "dacom.h"

#include <math.h>
#include <stdlib.h>

// .data:DAT_0658a9b0 -- Systems.cpp's own 3DMathEngine pointer, fetched through
// FUN_06391cf0 the first time a zone function needs it (every use site tests it first).
// Defined in common_zone.cpp.
inline CI3DMathEngine* g_ZoneMathEngine = nullptr;

char const g_SystemsSource[] = "E:\\FL\\Scratch\\Source\\Common\\Systems.cpp";
char const g_ZoneTypeNotSupported[] = "PCI - zone type not supported!\n";

// FUN_06334ac0's first argument: a sphere {centre, radius}.
struct ZoneSphere
{
    Vector center; // +0x00
    float radius;  // +0x0c
};
static_assert(sizeof(ZoneSphere) == 0x10, "FZoneSphere is 0x10 bytes");

// The segment every clip function takes: {start, end}.
struct ZoneSegment
{
    Vector start; // +0x00
    Vector end;   // +0x0c
};
static_assert(sizeof(ZoneSegment) == 0x18, "FZoneSegment is 0x18 bytes");

// The oriented frame the box / cylinder / ring code builds on the stack: the zone's
// transform followed by three dimensions. ClampPointToBoxSurface (FUN_062dba00) reads the
// dimensions at +0x30 as half extents; the clip functions read them as their own sizes.
struct ZoneFrame
{
    Transform xform;    // +0x00
    float dim[3];       // +0x30
};
static_assert(sizeof(ZoneFrame) == 0x3c, "FZoneFrame is 0x3c bytes");

// The ellipsoid object FUN_06339f20 / FUN_06339fb0 / FUN_0633dc90 work on.
struct ZoneEllipsoid
{
    Matrix orientation; // +0x00
    Vector pos;         // +0x24
    float radius[3];    // +0x30
    Matrix scaled;      // +0x3c
};
static_assert(sizeof(ZoneEllipsoid) == 0x60, "FZoneEllipsoid is 0x60 bytes");


inline CI3DMathEngine* ZoneMathEngine()
{
    if (g_ZoneMathEngine == nullptr)
        g_ZoneMathEngine = Acquire3DMathEngine();
    return g_ZoneMathEngine;
}

// FUN_0628b030: this = {X, Y, Z}.
inline Vector MakeVector(float x, float y, float z)
{
    Vector result;
    result.x = x;
    result.y = y;
    result.z = z;
    return result;
}

// FUN_06288800: Out = A - B, per component, float stores.
inline Vector Vec3Sub(Vector const& a, Vector const& b)
{
    return MakeVector(a.x - b.x, a.y - b.y, a.z - b.z);
}

// FUN_062887d0: Out = A + B, per component, float stores.
inline Vector Vec3Add(Vector const& a, Vector const& b)
{
    return MakeVector(a.x + b.x, a.y + b.y, a.z + b.z);
}

// FUN_06288830: Out = V * S, per component, float stores.
inline Vector Vec3Scale(Vector const& v, float s)
{
    return MakeVector(s * v.x, s * v.y, s * v.z);
}

// FUN_06347e60: sqrt((x*x + y*y) + z*z), left on the stack.
inline double VecLength(Vector const& v)
{
    return sqrt(((double)v.x * v.x + (double)(v.y) * v.y) +
                (double)v.z * v.z);
}

// FUN_062c4780: (x*x + y*y) + z*z, left on the stack.
inline double VecLengthSq(Vector const& v)
{
    return ((double)v.x * v.x + (double)(v.y) * v.y) +
           (double)v.z * v.z;
}

// FUN_062e25c0 (thiscall, RET 4): each component *= S, float stores.
inline void VecScaleInPlace(Vector& v, float s)
{
    v.x = s * v.x;
    v.y = s * v.y;
    v.z = s * v.z;
}

// 3DMathEngine vt+0x38 through DAT_0658a9b0: Dst = transpose(M) * Src.
inline Vector EngineTransposeTransform(Matrix const& m, Vector const& src)
{
    Vector dst;
    ZoneMathEngine()->TransposeTransform(dst, m, src);
    return dst;
}

// 3DMathEngine vt+0x2c through DAT_0658a9b0: Dst = M * Src.
inline Vector EngineTransformMatrix(Matrix const& m, Vector const& src)
{
    Vector dst;
    ZoneMathEngine()->TransformMatrix(dst, m, src);
    return dst;
}

// 3DMathEngine vt+0x28 through DAT_0658a9b0: Dst = Frame.Xform.Rotation * Src + Frame.Xform.Translation.
inline Vector EngineTransformXform(ZoneFrame const& frame, Vector const& src)
{
    Vector dst;
    ZoneMathEngine()->TransformXform(dst, frame.xform, src);
    return dst;
}

// FUN_062dbb90: Out = transpose(M) * Src through the shared 3DMathEngine.
inline Vector MathTransposeTransform(Matrix const& m, Vector const& src)
{
    Vector out;
    MathTransposeTransformVia3DMathEngine(&out, &m, &src);
    return out;
}

// FUN_062dba00 on a frame whose Dim holds the half extents.
inline bool ClampToBoxSurface(ZoneFrame& frame, Vector const& src, Vector& dst)
{
    return ClampPointToBoxSurface(reinterpret_cast<OrientedBoxDesc const*>(&frame), &src, &dst);
}

// The frame every shape builds from the zone (its 12 dwords at +0x0c); retail's identity
// initialisation before the copy does not survive.
inline ZoneFrame GetZoneFrame(Universe::IZone const& zone)
{
    ZoneFrame frame;
    frame.xform.rotation = zone.m_Orientation;
    frame.xform.translation = zone.m_Pos;
    frame.dim[0] = 0.0f;
    frame.dim[1] = 0.0f;
    frame.dim[2] = 0.0f;
    return frame;
}

inline void ZoneTypeNotSupported(int line)
{
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_SystemsSource, line, g_ZoneTypeNotSupported);
}

// FUN_06339f20 (thiscall). Each column of the matrix copy is scaled by that axis's squared
// radius (r*r kept on the x87 stack).
inline void EllipsoidSetRadii(ZoneEllipsoid& ellipsoid, Vector const& radii)
{
    ellipsoid.scaled = ellipsoid.orientation;
    ellipsoid.radius[0] = radii.x;
    ellipsoid.radius[1] = radii.y;
    ellipsoid.radius[2] = radii.z;
    for (int axis = 0; axis < 3; ++axis)
    {
        double const square = (double)(ellipsoid.radius[axis]) * ellipsoid.radius[axis];
        for (int row = 0; row < 3; ++row)
            ellipsoid.scaled.e[row][axis] =
                (float)(square * ellipsoid.scaled.e[row][axis]);
    }
}

// FUN_06339fb0 (thiscall): the smallest radius.
inline float EllipsoidMinRadius(ZoneEllipsoid const& ellipsoid)
{
    float const r0 = ellipsoid.radius[0];
    float const r1 = ellipsoid.radius[1];
    float const r2 = ellipsoid.radius[2];
    if (r0 < r1)
    {
        if (r0 < r2)
            return r0;
        return r2;
    }
    if (r1 < r2)
        return r1;
    return r2;
}

// FUN_0633dc90 (thiscall): the ellipsoid's radius along a unit local direction. 1e-4 is the
// double .rdata:0639c2b8.
inline double EllipsoidRadiusAlong(ZoneEllipsoid const& ellipsoid, Vector const& dir)
{
    double const a = (double)(ellipsoid.radius[0]) * ellipsoid.radius[0];
    double const b = (double)(ellipsoid.radius[1]) * ellipsoid.radius[1];
    double const c = (double)(ellipsoid.radius[2]) * ellipsoid.radius[2];
    double const x = dir.x;
    double const y = dir.y;
    double const z = dir.z;
    double const sum = ((((x * x) * c) * b) + (((z * z) * b) * a)) + (((y * y) * c) * a);
    double const product = (a * (c * b)) * sum;
    if (!(product > 1.0e-4))
        return 0.0;
    return sqrt(product) / sum;
}

// The ring's surface scale along a unit tube direction W, inlined in slots +0x44 and +0x48.
inline double RingSurfaceScale(Vector const& size, Vector const& w)
{
    double const halfH = (double)size.z * 0.5;
    double const absY = fabs((double)(w.y));
    double const cutoff = halfH / sqrt((double)size.x * size.x + halfH * halfH);
    if (absY > cutoff)
        return halfH / absY;
    return (((double)size.x - size.y) * 0.5) /
           sqrt((double)(w.z) * w.z + (double)(w.x) * w.x);
}
