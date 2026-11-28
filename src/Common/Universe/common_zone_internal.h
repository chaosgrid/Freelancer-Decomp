// Helpers shared by common_zone.cpp and common_zone_cull.cpp: the zone geometry records (sphere,
// segment, frame, ellipsoid), the vector and math-engine wrappers and the ellipsoid radius helpers.
//
// Private to those two files. The functions are inline and the variable is an inline variable, so
// that GZoneMathEngine, Systems.cpp's own 3DMathEngine pointer, exists once.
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
inline I3DMathEngine* GZoneMathEngine = nullptr;

char const kSystemsSource[] = "E:\\FL\\Scratch\\Source\\Common\\Systems.cpp";
char const kZoneTypeNotSupported[] = "PCI - zone type not supported!\n";

// FUN_06334ac0's first argument: a sphere {centre, radius}.
struct FZoneSphere
{
    Vector Center; // +0x00
    float Radius;  // +0x0c
};
static_assert(sizeof(FZoneSphere) == 0x10, "FZoneSphere is 0x10 bytes");

// The segment every clip function takes: {start, end}.
struct FZoneSegment
{
    Vector Start; // +0x00
    Vector End;   // +0x0c
};
static_assert(sizeof(FZoneSegment) == 0x18, "FZoneSegment is 0x18 bytes");

// The oriented frame the box / cylinder / ring code builds on the stack: the zone's
// transform followed by three dimensions. ClampPointToBoxSurface (FUN_062dba00) reads the
// dimensions at +0x30 as half extents; the clip functions read them as their own sizes.
struct FZoneFrame
{
    Transform Xform;    // +0x00
    float Dim[3];       // +0x30
};
static_assert(sizeof(FZoneFrame) == 0x3c, "FZoneFrame is 0x3c bytes");

// The ellipsoid object FUN_06339f20 / FUN_06339fb0 / FUN_0633dc90 work on.
struct FZoneEllipsoid
{
    Matrix Orientation; // +0x00
    Vector Pos;         // +0x24
    float Radius[3];    // +0x30
    Matrix Scaled;      // +0x3c
};
static_assert(sizeof(FZoneEllipsoid) == 0x60, "FZoneEllipsoid is 0x60 bytes");


inline I3DMathEngine* ZoneMathEngine()
{
    if (GZoneMathEngine == nullptr)
        GZoneMathEngine = Acquire3DMathEngine();
    return GZoneMathEngine;
}

// FUN_0628b030: this = {X, Y, Z}.
inline Vector MakeVector(float X, float Y, float Z)
{
    Vector Result;
    Result.x = X;
    Result.y = Y;
    Result.z = Z;
    return Result;
}

// FUN_06288800: Out = A - B, per component, float stores.
inline Vector Vec3Sub(Vector const& A, Vector const& B)
{
    return MakeVector(A.x - B.x, A.y - B.y, A.z - B.z);
}

// FUN_062887d0: Out = A + B, per component, float stores.
inline Vector Vec3Add(Vector const& A, Vector const& B)
{
    return MakeVector(A.x + B.x, A.y + B.y, A.z + B.z);
}

// FUN_06288830: Out = V * S, per component, float stores.
inline Vector Vec3Scale(Vector const& V, float S)
{
    return MakeVector(S * V.x, S * V.y, S * V.z);
}

// FUN_06347e60: sqrt((x*x + y*y) + z*z), left on the stack.
inline double VecLength(Vector const& V)
{
    return sqrt(((double)V.x * V.x + (double)(V.y) * V.y) +
                (double)V.z * V.z);
}

// FUN_062c4780: (x*x + y*y) + z*z, left on the stack.
inline double VecLengthSq(Vector const& V)
{
    return ((double)V.x * V.x + (double)(V.y) * V.y) +
           (double)V.z * V.z;
}

// FUN_062e25c0 (thiscall, RET 4): each component *= S, float stores.
inline void VecScaleInPlace(Vector& V, float S)
{
    V.x = S * V.x;
    V.y = S * V.y;
    V.z = S * V.z;
}

// 3DMathEngine vt+0x38 through DAT_0658a9b0: Dst = transpose(M) * Src.
inline Vector EngineTransposeTransform(Matrix const& M, Vector const& Src)
{
    Vector Dst;
    ZoneMathEngine()->TransposeTransform(Dst, M, Src);
    return Dst;
}

// 3DMathEngine vt+0x2c through DAT_0658a9b0: Dst = M * Src.
inline Vector EngineTransformMatrix(Matrix const& M, Vector const& Src)
{
    Vector Dst;
    ZoneMathEngine()->TransformMatrix(Dst, M, Src);
    return Dst;
}

// 3DMathEngine vt+0x28 through DAT_0658a9b0: Dst = Frame.Xform.Rotation * Src + Frame.Xform.Translation.
inline Vector EngineTransformXform(FZoneFrame const& Frame, Vector const& Src)
{
    Vector Dst;
    ZoneMathEngine()->TransformXform(Dst, Frame.Xform, Src);
    return Dst;
}

// FUN_062dbb90: Out = transpose(M) * Src through the shared 3DMathEngine.
inline Vector MathTransposeTransform(Matrix const& M, Vector const& Src)
{
    Vector Out;
    MathTransposeTransformVia3DMathEngine(&Out, &M, &Src);
    return Out;
}

// FUN_062dba00 on a frame whose Dim holds the half extents.
inline bool ClampToBoxSurface(FZoneFrame& Frame, Vector const& Src, Vector& Dst)
{
    return ClampPointToBoxSurface(reinterpret_cast<FOrientedBox const*>(&Frame), &Src, &Dst);
}

// The frame every shape builds from the zone (its 12 dwords at +0x0c); retail's identity
// initialisation before the copy does not survive.
inline FZoneFrame ZoneFrame(Universe::IZone const& Zone)
{
    FZoneFrame Frame;
    Frame.Xform.Rotation = Zone.Orientation;
    Frame.Xform.Translation = Zone.Pos;
    Frame.Dim[0] = 0.0f;
    Frame.Dim[1] = 0.0f;
    Frame.Dim[2] = 0.0f;
    return Frame;
}

inline void ZoneTypeNotSupported(int Line)
{
    FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: %s", kSystemsSource, Line, kZoneTypeNotSupported);
}

// FUN_06339f20 (thiscall). Each column of the matrix copy is scaled by that axis's squared
// radius (r*r kept on the x87 stack).
inline void EllipsoidSetRadii(FZoneEllipsoid& Ellipsoid, Vector const& Radii)
{
    Ellipsoid.Scaled = Ellipsoid.Orientation;
    Ellipsoid.Radius[0] = Radii.x;
    Ellipsoid.Radius[1] = Radii.y;
    Ellipsoid.Radius[2] = Radii.z;
    for (int Axis = 0; Axis < 3; ++Axis)
    {
        double const Square = (double)(Ellipsoid.Radius[Axis]) * Ellipsoid.Radius[Axis];
        for (int Row = 0; Row < 3; ++Row)
            Ellipsoid.Scaled.E[Row][Axis] =
                (float)(Square * Ellipsoid.Scaled.E[Row][Axis]);
    }
}

// FUN_06339fb0 (thiscall): the smallest radius.
inline float EllipsoidMinRadius(FZoneEllipsoid const& Ellipsoid)
{
    float const R0 = Ellipsoid.Radius[0];
    float const R1 = Ellipsoid.Radius[1];
    float const R2 = Ellipsoid.Radius[2];
    if (R0 < R1)
    {
        if (R0 < R2)
            return R0;
        return R2;
    }
    if (R1 < R2)
        return R1;
    return R2;
}

// FUN_0633dc90 (thiscall): the ellipsoid's radius along a unit local direction. 1e-4 is the
// double .rdata:0639c2b8.
inline double EllipsoidRadiusAlong(FZoneEllipsoid const& Ellipsoid, Vector const& Dir)
{
    double const A = (double)(Ellipsoid.Radius[0]) * Ellipsoid.Radius[0];
    double const B = (double)(Ellipsoid.Radius[1]) * Ellipsoid.Radius[1];
    double const C = (double)(Ellipsoid.Radius[2]) * Ellipsoid.Radius[2];
    double const X = Dir.x;
    double const Y = Dir.y;
    double const Z = Dir.z;
    double const Sum = ((((X * X) * C) * B) + (((Z * Z) * B) * A)) + (((Y * Y) * C) * A);
    double const Product = (A * (C * B)) * Sum;
    if (!(Product > 1.0e-4))
        return 0.0;
    return sqrt(Product) / Sum;
}

// The ring's surface scale along a unit tube direction W, inlined in slots +0x44 and +0x48.
inline double RingSurfaceScale(Vector const& Size, Vector const& W)
{
    double const HalfH = (double)Size.z * 0.5;
    double const AbsY = fabs((double)(W.y));
    double const Cutoff = HalfH / sqrt((double)Size.x * Size.x + HalfH * HalfH);
    if (AbsY > Cutoff)
        return HalfH / AbsY;
    return (((double)Size.x - Size.y) * 0.5) /
           sqrt((double)(W.z) * W.z + (double)(W.x) * W.x);
}
