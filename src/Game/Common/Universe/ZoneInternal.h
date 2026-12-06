// Helpers shared by Zone.cpp and ZoneCull.cpp: the zone geometry records (segment, frame,
// ellipsoid), the vector and math-engine wrappers and the ellipsoid radius helpers.
//
// Private to those two files. The functions are inline and the variable is an inline variable, so
// that g_ZoneMathEngine, Systems.cpp's own 3DMathEngine pointer, exists once.
//
// Retail: Common.dll, Common\Systems.cpp.

#pragma once

#include "Zone.h"
#include "Common/Archetype.h" // CacheString

#include "Common/Csys.h"  // Acquire3DMathEngine (FUN_06391cf0)
#include "Common/CmnMisc.h"
#include "Common/Geometry.h" // Geometry::Sphere, ZoneFrame
#include "Core/GeometryInternal.h" // MathTransposeTransformVia3DMathEngine
#include "X86Math/X86Math.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"

#include <math.h>
#include <stdlib.h>

// .data:DAT_0658a9b0 -- Systems.cpp's own 3DMathEngine pointer, fetched through
// FUN_06391cf0 the first time a zone function needs it (every use site tests it first).
// Defined in Zone.cpp.
inline CI3DMathEngine* g_ZoneMathEngine = nullptr;

char const g_SystemsSource[] = "E:\\FL\\Scratch\\Source\\Common\\Systems.cpp";
char const g_ZoneTypeNotSupported[] = "PCI - zone type not supported!\n";

// The segment every clip function takes: {start, end}.
// Retail size 0x18.
struct ZoneSegment
{
    Vector start; // +0x00
    Vector end;   // +0x0c
};

// The plane FUN_0632f8b0 builds: unit normal, then the offset along it.
struct CullPlane
{
    Vector m_Normal; // +0x00
    float m_D;       // +0x0c

    // FUN_0632f8b0 (thiscall): the plane through Point with normal N (ZoneCull.cpp).
    void Set(Vector const& point, Vector const& n);
};

// The ellipsoid object FUN_06339f20 / FUN_06339fb0 / FUN_0633dc90 / FUN_0633cb50 /
// FUN_0633dd10 work on (thiscall).
// Retail size 0x60.
struct ZoneEllipsoid
{
private:
    Matrix m_Orientation; // +0x00
    Vector m_Pos;         // +0x24
    float m_Radius[3];    // +0x30
    Matrix m_Scaled;      // +0x3c

public:
    Matrix const& GetOrientation() const { return m_Orientation; }
    Vector const& GetPos() const { return m_Pos; }

    // The orientation, then the position.
    void SetFrame(Matrix const& orientation, Vector const& pos)
    {
        m_Orientation = orientation;
        m_Pos = pos;
    }

    // FUN_06339f20. Each column of the matrix copy is scaled by that axis's squared radius
    // (r*r kept on the x87 stack).
    void SetRadii(Vector const& radii)
    {
        m_Scaled = m_Orientation;
        m_Radius[0] = radii.x;
        m_Radius[1] = radii.y;
        m_Radius[2] = radii.z;
        for (int axis = 0; axis < 3; ++axis)
        {
            double const square = (double)(m_Radius[axis]) * m_Radius[axis];
            for (int row = 0; row < 3; ++row)
                m_Scaled.e[row][axis] = (float)(square * m_Scaled.e[row][axis]);
        }
    }

    // FUN_06339fb0: the smallest radius.
    float MinRadius() const
    {
        float const r0 = m_Radius[0];
        float const r1 = m_Radius[1];
        float const r2 = m_Radius[2];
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

    // FUN_0633dc90: the ellipsoid's radius along a unit local direction. 1e-4 is the double
    // .rdata:0639c2b8.
    double RadiusAlong(Vector const& dir) const
    {
        double const a = (double)(m_Radius[0]) * m_Radius[0];
        double const b = (double)(m_Radius[1]) * m_Radius[1];
        double const c = (double)(m_Radius[2]) * m_Radius[2];
        double const x = dir.x;
        double const y = dir.y;
        double const z = dir.z;
        double const sum = ((((x * x) * c) * b) + (((z * z) * b) * a)) + (((y * y) * c) * a);
        double const product = (a * (c * b)) * sum;
        if (!(product > 1.0e-4))
            return 0.0;
        return sqrt(product) / sum;
    }

    // FUN_0633cb50: which side of Plane the ellipsoid lies (ZoneCull.cpp).
    int PlaneSide(CullPlane const& plane) const;

    // FUN_0633dd10: Point's distance outside the surface (ZoneCull.cpp).
    double SignedDistance(Vector const& point) const;
};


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

// 3DMathEngine vt+0x28 through DAT_0658a9b0: Dst = frame.xform.rotation * Src + frame.xform.translation.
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

// FUN_062dba00 on a frame whose dim holds the half extents.
inline bool ClampToBoxSurface(ZoneFrame& frame, Vector const& src, Vector& dst)
{
    return frame.ClampPointToBoxSurface(&src, &dst);
}

// The frame every shape builds from the zone (its 12 dwords at +0x0c); retail's identity
// initialisation before the copy does not survive.
inline ZoneFrame GetZoneFrame(Universe::IZone const& zone)
{
    ZoneFrame frame;
    frame.xform.rotation = zone.GetOrientationMatrix();
    frame.xform.translation = zone.GetPosition();
    frame.dim[0] = 0.0f;
    frame.dim[1] = 0.0f;
    frame.dim[2] = 0.0f;
    return frame;
}

inline void ZoneTypeNotSupported(int line)
{
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_SystemsSource, line, g_ZoneTypeNotSupported);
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
