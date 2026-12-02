// ZONE: the Universe::IZone implementation (a system zone), and the segment clip functions of the
// zone shapes that ZONE::Intersect calls.
//
// A zone has a shape (sphere, ellipsoid, box, cylinder, ring or mesh), a transform, properties
// and an immersion test for a point. Declared in common_zone.h.
//
// Floating point: retail evaluates on the x87 stack at 53-bit precision and rounds only where it
// stores a float. A value retail keeps on the stack is a double here, a value retail stores to a
// float local is a float, and the slots whose result other slots consume in-register (+0x00,
// +0x3c, +0x40, +0x48) return double. Comparisons are written (`!(a >= b)` and the like) so that
// an unordered (NaN) operand takes the same branch as retail.
//
// The frustum and sphere culling is in common_zone_cull.cpp.
//
// Retail: Common.dll, Common\Systems.cpp (RTTI .?AUZONE@@).

#include "Universe/common_zone.h"

#include "Universe/common_zone_internal.h"

namespace
{
    // The clip functions' shared tail (cylinder, ring, box): Start + (End - Start) * T. The x
    // product is stored as a float before the add, y stays on the stack, and z's difference is
    // stored as a float before the multiply.
    void WriteClipPoint(ZoneSegment const& segment, float t, Vector& out)
    {
        double const deltaX = (double)(segment.end.x) - segment.start.x;
        double const deltaY = (double)(segment.end.y) - segment.start.y;
        float const deltaZ = (float)((double)(segment.end.z) - segment.start.z);
        float const offsetX = (float)(deltaX * t);
        out.x = offsetX + segment.start.x;
        out.y = (float)(deltaY * t + segment.start.y);
        out.z = (float)((double)(deltaZ) * t + segment.start.z);
    }

    // FUN_06334ac0 (cdecl): where the segment enters the sphere.
    bool ClipSegmentSphere(ZoneSphere const& sphere, ZoneSegment const& segment, Vector& out)
    {
        Vector const d = MakeVector(segment.end.x - segment.start.x, segment.end.y - segment.start.y,
                                    segment.end.z - segment.start.z);
        Vector const f = MakeVector(segment.start.x - sphere.center.x, segment.start.y - sphere.center.y,
                                    segment.start.z - sphere.center.z);
        float const a = (float)(((double)(d.z) * d.z + (double)d.y * d.y) +
                                           (double)d.x * d.x);
        double const b = ((double)(d.z) * f.z + (double)d.y * f.y) +
                         (double)(f.x) * d.x;
        double const c0 = ((double)(f.z) * f.z + (double)(f.y) * f.y) +
                          (double)(f.x) * f.x;
        double const r = sphere.radius;
        float const disc = (float)(b * b - (c0 - r * r) * a);

        if (!(disc >= 0.0f))
            return false;

        if (!(disc > 0.0f))
        {
            // Tangent. The 0 test uses the unrounded T, the 1 test the float; z's product is
            // stored as a float.
            double const t = -(b / a);
            float const TF = (float)t;
            if (!(t >= 0.0))
                return false;
            if (!(TF <= 1.0f))
                return false;
            float const offsetZ = d.z * TF;
            out.x = (float)((double)d.x * TF + segment.start.x);
            out.y = (float)((double)d.y * TF + segment.start.y);
            out.z = offsetZ + segment.start.z;
            return true;
        }

        double const root = sqrt((double)(disc));
        double const invA = 1.0 / a;
        float const t1 = (float)((-b - root) * invA);
        float const t2 = (float)((root - b) * invA);
        if (t1 > 1.0f)
            return false;
        if (t2 < 0.0f)
            return false;
        float const t = (t1 >= 0.0f) ? t1 : t2;
        float const offsetY = d.y * t;
        float const offsetZ = d.z * t;
        out.x = (float)((double)d.x * t + segment.start.x);
        out.y = offsetY + segment.start.y;
        out.z = offsetZ + segment.start.z;
        return true;
    }

    // FUN_06334d10 (cdecl): the ellipsoid clip. Both ends go into the ellipsoid's local frame
    // (engine vt+0x38), are divided per axis by the radii, clipped against the unit sphere,
    // and a hit is scaled back, rotated (engine vt+0x2c) and moved to the ellipsoid.
    bool ClipSegmentEllipsoid(ZoneFrame const& ellipsoid, ZoneSegment const& segment, Vector& out)
    {
        Vector const startRel = Vec3Sub(segment.start, ellipsoid.m_Xform.translation);
        Vector const localStart = EngineTransposeTransform(ellipsoid.m_Xform.rotation, startRel);
        Vector const endRel = MakeVector(segment.end.x - ellipsoid.m_Xform.translation.x, segment.end.y - ellipsoid.m_Xform.translation.y,
                                         segment.end.z - ellipsoid.m_Xform.translation.z);
        Vector const localEnd = EngineTransposeTransform(ellipsoid.m_Xform.rotation, endRel);

        // The inverses stay on the stack; only the end's z uses the float-rounded inverse.
        double const invX = 1.0 / ellipsoid.m_Dim[0];
        double const invY = 1.0 / ellipsoid.m_Dim[1];
        double const invZ = 1.0 / ellipsoid.m_Dim[2];
        float const invZF = (float)(invZ);

        ZoneSegment unit;
        unit.start = MakeVector((float)(localStart.x * invX), (float)(localStart.y * invY),
                                (float)(localStart.z * invZ));
        unit.end = MakeVector((float)(localEnd.x * invX), (float)(invY * localEnd.y),
                              (float)((double)(invZF) * localEnd.z));

        ZoneSphere unitSphere;
        unitSphere.center = MakeVector(0.0f, 0.0f, 0.0f);
        unitSphere.radius = 1.0f;

        bool const hit = ClipSegmentSphere(unitSphere, unit, out);
        if (hit)
        {
            out = MakeVector(out.x * ellipsoid.m_Dim[0], ellipsoid.m_Dim[1] * out.y, out.z * ellipsoid.m_Dim[2]);
            out = EngineTransformMatrix(ellipsoid.m_Xform.rotation, out);
            out = MakeVector(ellipsoid.m_Xform.translation.x + out.x, ellipsoid.m_Xform.translation.y + out.y, ellipsoid.m_Xform.translation.z + out.z);
        }
        return hit;
    }

    // One side-wall pass of the cylinder and ring clips: the roots of the circle equation in
    // the local XZ plane, kept only when inside the height band. TBest is the best parameter
    // so far (2.0f, .rdata:063a0498, on entry to the first pass) and is also the upper limit
    // here. Dy is kept on the stack for the T1 height test and rounded to float for the
    // following T2 test; when T1 does not count, the T2 test recomputes it unrounded.
    void ClipSideWall(float a, double b, double disc, Vector const& ls, Vector const& le, float halfH,
                      float& tBest)
    {
        if (disc > 0.0)
        {
            double const root = sqrt(disc);
            double const twoA = (double)(a) + a;
            float const t1 = (float)((-b - root) / twoA);
            float const t2 = (float)((root - b) / twoA);

            if (t1 >= 0.0f && t1 <= tBest)
            {
                double const dy = (double)le.y - ls.y;
                float const dyF = (float)(dy);
                if (halfH >= fabs(dy * t1 + ls.y))
                {
                    if (t2 >= 0.0f && t2 <= t1 && halfH >= fabs((double)(dyF) * t2 + ls.y))
                        tBest = t2;
                    else
                        tBest = t1;
                    return;
                }
            }

            if (t2 >= 0.0f && t2 <= tBest &&
                halfH >= fabs(((double)le.y - ls.y) * t2 + ls.y))
                tBest = t2;
            return;
        }

        if (disc != 0.0)
            return;

        double const t = -b / ((double)(a) + a);
        float const TF = (float)t;
        if (t >= 0.0 && TF <= tBest && halfH >= fabs(((double)le.y - ls.y) * TF + ls.y))
            tBest = TF;
    }

    // A cap plane of the cylinder / ring at local height where Num = +-HalfH - LS.y. The > 0
    // test uses the unrounded T, the TBest test its float.
    bool CapCrossing(float num, float dirY, Vector const& ls, float dxF, float dzF, float tBest, float& outT,
                     double& outRadialSq)
    {
        if (!((dirY > 0.0f && num > 0.0f) || (dirY < 0.0f && num < 0.0f)))
            return false;
        double const t = (double)(num) / dirY;
        float const TF = (float)t;
        if (!(t > 0.0))
            return false;
        if (!(TF < tBest))
            return false;
        float const offsetX = dxF * TF;
        double const x = (double)ls.x + offsetX;
        double const z = (double)ls.z + (double)(dzF) * TF;
        outT = TF;
        outRadialSq = z * z + x * x;
        return true;
    }

    // FUN_06334f30 (cdecl): the cylinder clip, Dim = {radius, height}.
    bool ClipSegmentCylinder(ZoneFrame const& cylinder, ZoneSegment const& segment, Vector& out)
    {
        Vector const startRel = MakeVector(segment.start.x - cylinder.m_Xform.translation.x, segment.start.y - cylinder.m_Xform.translation.y,
                                           segment.start.z - cylinder.m_Xform.translation.z);
        Vector const LS = EngineTransposeTransform(cylinder.m_Xform.rotation, startRel);
        Vector const endRel = MakeVector(segment.end.x - cylinder.m_Xform.translation.x, segment.end.y - cylinder.m_Xform.translation.y,
                                         segment.end.z - cylinder.m_Xform.translation.z);
        Vector const LE = EngineTransposeTransform(cylinder.m_Xform.rotation, endRel);

        float const halfH = (float)((double)(cylinder.m_Dim[1]) * 0.5);
        float tBest = 2.0f;
        double const dx = (double)(LE.x) - LS.x;
        float const dxF = (float)(dx);
        double const dz = (double)(LE.z) - LS.z;
        float const dzF = (float)(dz);
        float const a = (float)(dz * dz + dx * dx);
        double b = (double)LS.z * dz + (double)LS.x * dx;
        b = b + b;
        double const radius = cylinder.m_Dim[0];
        double const c0 = (double)LS.z * LS.z + (double)LS.x * LS.x;
        double const disc = b * b - ((c0 - radius * radius) * a) * 4.0f;

        ClipSideWall(a, b, disc, LS, LE, halfH, tBest);

        // The two caps, with the segment direction in local space.
        Vector const along = MakeVector(segment.end.x - segment.start.x, segment.end.y - segment.start.y,
                                        segment.end.z - segment.start.z);
        Vector const LD = EngineTransposeTransform(cylinder.m_Xform.rotation, along);
        double const radiusSq = radius * radius;

        float capT = 0.0f;
        double radialSq = 0.0;
        float const num1 = (float)(-(double)halfH - LS.y);
        if (CapCrossing(num1, LD.y, LS, dxF, dzF, tBest, capT, radialSq) && radiusSq > radialSq)
            tBest = capT;
        float const num2 = (float)((double)halfH - LS.y);
        if (CapCrossing(num2, LD.y, LS, dxF, dzF, tBest, capT, radialSq) && radiusSq > radialSq)
            tBest = capT;

        if (!(tBest >= 0.0f))
            return false;
        if (!(tBest <= 1.0f))
            return false;
        WriteClipPoint(segment, tBest, out);
        return true;
    }

    // FUN_06335440 (cdecl): the ring clip, Dim = {outer radius, inner radius, height}.
    bool ClipSegmentRing(ZoneFrame const& ring, ZoneSegment const& segment, Vector& out)
    {
        Vector const startRel = MakeVector(segment.start.x - ring.m_Xform.translation.x, segment.start.y - ring.m_Xform.translation.y,
                                           segment.start.z - ring.m_Xform.translation.z);
        Vector const LS = EngineTransposeTransform(ring.m_Xform.rotation, startRel);
        Vector const endRel = MakeVector(segment.end.x - ring.m_Xform.translation.x, segment.end.y - ring.m_Xform.translation.y,
                                         segment.end.z - ring.m_Xform.translation.z);
        Vector const LE = EngineTransposeTransform(ring.m_Xform.rotation, endRel);

        // The outer wall, as in the cylinder.
        float const halfH = (float)((double)(ring.m_Dim[2]) * 0.5);
        float tBest = 2.0f;
        double const dx = (double)(LE.x) - LS.x;
        float const dxF = (float)(dx);
        double const dz = (double)(LE.z) - LS.z;
        float const dzF = (float)(dz);
        float const a = (float)(dz * dz + dx * dx);
        double b = (double)LS.z * dz + (double)LS.x * dx;
        b = b + b;
        double const c0 = (double)LS.z * LS.z + (double)LS.x * LS.x;
        double const outer = ring.m_Dim[0];
        double const outerDisc = b * b - ((c0 - outer * outer) * a) * 4.0f;
        ClipSideWall(a, b, outerDisc, LS, LE, halfH, tBest);

        // The inner wall with the same B and C0, limited by TBest.
        double const inner = ring.m_Dim[1];
        double const innerDisc = b * b - ((c0 - inner * inner) * a) * 4.0f;
        ClipSideWall(a, b, innerDisc, LS, LE, halfH, tBest);

        // The caps count between the two radii.
        Vector const along = MakeVector(segment.end.x - segment.start.x, segment.end.y - segment.start.y,
                                        segment.end.z - segment.start.z);
        Vector const LD = EngineTransposeTransform(ring.m_Xform.rotation, along);
        double const outerSq = outer * outer;
        double const innerSq = inner * inner;

        float capT = 0.0f;
        double radialSq = 0.0;
        float const num1 = (float)(-(double)halfH - LS.y);
        if (CapCrossing(num1, LD.y, LS, dxF, dzF, tBest, capT, radialSq) && radialSq < outerSq &&
            radialSq > innerSq)
            tBest = capT;
        float const num2 = (float)((double)halfH - LS.y);
        if (CapCrossing(num2, LD.y, LS, dxF, dzF, tBest, capT, radialSq) && radialSq < outerSq &&
            radialSq > innerSq)
            tBest = capT;

        if (!(tBest >= 0.0f))
            return false;
        if (!(tBest <= 1.0f))
            return false;
        WriteClipPoint(segment, tBest, out);
        return true;
    }

    // The face point the box clip builds with three FUN_0628b030 calls: Q = LE - LS,
    // Q = Q * T, P = LS + Q, each a float store.
    Vector BoxFacePoint(Vector const& ls, Vector const& le, float t)
    {
        Vector const q = MakeVector(le.x - ls.x, le.y - ls.y, le.z - ls.z);
        Vector const scaled = MakeVector(q.x * t, q.y * t, q.z * t);
        return MakeVector(ls.x + scaled.x, ls.y + scaled.y, ls.z + scaled.z);
    }

    // FUN_06335b10 (cdecl): the box clip, Dim = the full size.
    bool ClipSegmentBox(ZoneFrame const& box, ZoneSegment const& segment, Vector& out)
    {
        Vector const startRel = MakeVector(segment.start.x - box.m_Xform.translation.x, segment.start.y - box.m_Xform.translation.y,
                                           segment.start.z - box.m_Xform.translation.z);
        Vector const LS = EngineTransposeTransform(box.m_Xform.rotation, startRel);
        Vector const endRel = MakeVector(segment.end.x - box.m_Xform.translation.x, segment.end.y - box.m_Xform.translation.y,
                                         segment.end.z - box.m_Xform.translation.z);
        Vector const LE = EngineTransposeTransform(box.m_Xform.rotation, endRel);

        // Retail quirk kept: a start inside the box returns the start in the box's LOCAL frame,
        // not the world. x compares the unrounded half extent.
        double const halfX = (double)(box.m_Dim[0]) * 0.5;
        float const halfXF = (float)(halfX);
        float const halfYF = (float)((double)(box.m_Dim[1]) * 0.5);
        float const halfZF = (float)((double)(box.m_Dim[2]) * 0.5);
        if (halfX > fabs((double)LS.x) && halfYF > fabs(LS.y) && halfZF > fabs(LS.z))
        {
            out = LS;
            return true;
        }

        Vector const along = MakeVector(segment.end.x - segment.start.x, segment.end.y - segment.start.y,
                                        segment.end.z - segment.start.z);
        Vector const LD = EngineTransposeTransform(box.m_Xform.rotation, along);
        float tBest = 2.0f;

        // X faces. T is NOT compared with TBest.
        {
            double num = 0.0;
            bool face = false;
            if (LD.x > 0.0f)
            {
                num = -(double)(halfXF) - LS.x;
                face = num > 0.0;
            }
            else if (LD.x < 0.0f)
            {
                num = (double)(halfXF) - LS.x;
                face = num < 0.0;
            }
            if (face)
            {
                float const TF = (float)(num / LD.x);
                Vector const p = BoxFacePoint(LS, LE, TF);
                if (halfYF > fabs(p.y) && halfZF > fabs(p.z))
                    tBest = TF;
            }
        }

        // Y faces: as X, but the unrounded T must be below TBest.
        {
            double num = 0.0;
            bool face = false;
            if (LD.y > 0.0f)
            {
                num = -(double)(halfYF) - LS.y;
                face = num > 0.0;
            }
            else if (LD.y < 0.0f)
            {
                num = (double)(halfYF) - LS.y;
                face = num < 0.0;
            }
            if (face)
            {
                double const t = num / LD.y;
                float const TF = (float)t;
                if (t < tBest)
                {
                    Vector const p = BoxFacePoint(LS, LE, TF);
                    if (halfXF > fabs(p.x) && halfZF > fabs(p.z))
                        tBest = TF;
                }
            }
        }

        // Z faces. The +Z face adds the Q * T products on the stack to LS and stores the point;
        // the -Z face stores x and keeps y on the stack.
        if (LD.z > 0.0f)
        {
            double const num = -(double)(halfZF) - LS.z;
            if (num > 0.0)
            {
                double const t = num / LD.z;
                float const TF = (float)t;
                if (t < tBest)
                {
                    Vector const q = MakeVector(LE.x - LS.x, LE.y - LS.y, LE.z - LS.z);
                    Vector const p = MakeVector((float)(LS.x + (double)(q.x) * TF),
                                                (float)(LS.y + (double)(q.y) * TF),
                                                (float)(LS.z + (double)(q.z) * TF));
                    if (halfXF > fabs(p.x) && halfYF > fabs(p.y))
                        tBest = TF;
                }
            }
        }
        else if (LD.z < 0.0f)
        {
            double const num = (double)(halfZF) - LS.z;
            if (num < 0.0)
            {
                double const t = num / LD.z;
                float const TF = (float)t;
                if (t < tBest)
                {
                    Vector const q = MakeVector(LE.x - LS.x, LE.y - LS.y, LE.z - LS.z);
                    float const PX = (float)(LS.x + (double)(q.x) * TF);
                    double const PY = (double)(LS.y) + (double)(q.y) * TF;
                    if (halfXF > fabs(PX) && halfYF > fabs(PY))
                        tBest = TF;
                }
            }
        }

        // Only the upper bound: there is no lower-bound test in the box clip.
        if (!(tBest <= 1.0f))
            return false;
        WriteClipPoint(segment, tBest, out);
        return true;
    }
}

// Inlined in FUN_06337250 (the stack ZONE, .text:063375cd).
CZone::CZone()
{
    m_NicknameID = 0;
    m_SystemID = 0;
    m_Orientation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    m_Pos = MakeVector(0.0f, 0.0f, 0.0f);
    m_Shape = 0;
    m_PropertyFlags = 0;
    m_Size = MakeVector(0.0f, 0.0f, 0.0f);
    m_MeshHandle = -1;
    m_EdgeFraction = 0.0f;
    m_PhysicalEffect = -1;
    m_DragModifier = 1.0f;
    m_Damage = 0.0f;
    m_Interference = 0.0f;
    m_CachedRadius = -1.0f;
    m_MusicID = 0;
    reinterpret_cast<CacheString*>(&m_Spacedust)->Clear(); // +0x70
    m_SpacedustMaxParticles = 0;
    m_FogColor = MakeVector(1.0f, 1.0f, 1.0f);
    m_OwnedLootEntry = nullptr;
    m_PathLabel = false;
    m_Visit = 0x20;
    m_IDsName = 0;
    m_IDsInfo = 0;
    // (Retail also calls CreateID(0) and drops the result: no effect.)
}

// FUN_0633e3f0: memberwise, the mesh handle and loot pointer included -- so every copy's
// destructor releases them again, as in retail (see InsertZone).
CZone::CZone(CZone const& other) = default;

// FUN_06339010.
CZone::~CZone()
{
    if (m_MeshHandle != -1)
    {
        DALib::g_Engine->ReleaseHandle(m_MeshHandle);
        m_MeshHandle = -1;
    }
    // FUN_06391d5a is free().
    if (m_OwnedLootEntry != nullptr)
        free(m_OwnedLootEntry);
}

// LAB_0633ac30.
double CZone::GetImmersion(Vector const& point) const
{
    // Outside the bounding sphere the answer is 0.
    float const dx = point.x - m_Pos.x;
    float const dy = point.y - m_Pos.y;
    float const dz = point.z - m_Pos.z;
    double const radius = GetRadius();
    double const distSq = ((double)dx * dx + (double)(dz) * dz) +
                          (double)(dy) * dy;
    if (radius * radius < distSq)
        return 0.0;

    // The 1.0 test uses the unrounded value, the ramp its float.
    double const value = ClassifyPoint(point);
    float const valueF = (float)(value);
    if (value >= 1.0)
        return 0.0;

    if ((1.0 - m_EdgeFraction) > valueF)
        return 1.0;
    if (m_EdgeFraction < 1.0e-4)
        return 1.0;
    return (1.0 - valueF) / m_EdgeFraction; // left on the stack
}

// 062d1ad0 (ICF) [+0x4]
unsigned CZone::GetID() const
{
    return m_NicknameID;
}

// 062a66a0 (ICF) [+0x8]
unsigned CZone::GetSystem() const
{
    return m_SystemID;
}

// 062d1ae0 (ICF, also slot +0x14) [+0xc]: the orientation and position as one transform.
Transform const& CZone::GetTransform() const
{
    return *reinterpret_cast<Transform const*>(&m_Orientation);
}

// 063390a0 [+0x30]
Vector const& CZone::GetPos() const
{
    return m_Pos;
}

// 062d1ae0 (ICF with slot +0x0c)
Matrix const& CZone::GetOrientation() const
{
    return m_Orientation;
}

// 0626c6b0 (ICF) [+0x3c]
unsigned CZone::GetShape() const
{
    return m_Shape;
}

// 062a6690 (ICF) [+0x40]
unsigned long CZone::GetProperties() const
{
    return m_PropertyFlags;
}

// 063390b0
bool CZone::Slot20() const
{
    return (m_PropertyFlags & 0x18000) != 0;
}

// 063390c0 [+0x78]
Vector const& CZone::GetFogColor() const
{
    return m_FogColor;
}

// 063390d0 [+0x44]
Vector CZone::GetSize() const
{
    return m_Size;
}

// 063390f0 (ICF) [+0x50]
long CZone::GetMeshHandle() const
{
    return m_MeshHandle;
}

// LAB_06339100.
float CZone::GetRadius() const
{
    // The cached value (+0x68) is returned unless it is below 0.0f (a NaN is returned too).
    if (!(m_CachedRadius < 0.0f))
        return m_CachedRadius;

    // The sums and square roots stay on the stack and are rounded once when stored to +0x68.
    double const x = m_Size.x;
    double const y = m_Size.y;
    double const z = m_Size.z;
    switch (m_Shape)
    {
    case Universe::ZONE_SHAPE_SPHERE:
        m_CachedRadius = m_Size.x;
        break;

    case Universe::ZONE_SHAPE_ELLIPSOID:
    {
        float largest = (m_Size.y < m_Size.x) ? m_Size.x : m_Size.y;
        if (largest < m_Size.z)
            largest = m_Size.z;
        m_CachedRadius = largest;
        break;
    }

    case Universe::ZONE_SHAPE_BOX:
        // 0.5 is the double .rdata:0639df88.
        m_CachedRadius = (float)(sqrt((x * x + y * y) + z * z) * 0.5);
        break;

    case Universe::ZONE_SHAPE_CYLINDER:
        // 0.25 is the double .rdata:063a0618.
        m_CachedRadius = (float)(sqrt(x * x + (y * y) * 0.25));
        break;

    case Universe::ZONE_SHAPE_RING:
        m_CachedRadius = (float)(sqrt(x * x + (z * z) * 0.25));
        break;

    default:
        // Retail caches a stack slot zeroed before the switch.
        ZoneTypeNotSupported(0x35c);
        m_CachedRadius = 0.0f;
        break;
    }
    return m_CachedRadius;
}

// LAB_06339220.
bool CZone::InZone(Vector const& point, float margin) const
{
    // z's difference is multiplied unrounded by its own float rounding. 1e-4f is
    // .rdata:063a4ab4.
    float const dx = point.x - m_Pos.x;
    float const dy = point.y - m_Pos.y;
    double const dzExact = (double)(point.z) - m_Pos.z;
    float const dz = (float)(dzExact);
    double const distSq = (dzExact * dz + (double)dx * dx) + (double)(dy) * dy;
    float const distSqF = (float)(distSq);
    if (distSq < 1.0e-4f)
        return true;

    // The bounding-sphere test uses the float-rounded distance.
    double const reach = (double)(GetRadius()) + margin;
    if (!(distSqF < reach * reach))
        return false;

    switch (m_Shape)
    {
    case Universe::ZONE_SHAPE_SPHERE:
        return true;

    case Universe::ZONE_SHAPE_ELLIPSOID:
    {
        float const length = (float)(sqrt((double)(distSqF)));
        double const inv = 1.0 / length;
        Vector const dir = MakeVector((float)(dx * inv), (float)(dy * inv),
                                      (float)(dz * inv));
        if (!((GetRadiusAlong(dir) + margin) >= length))
            return false;
        return true;
    }

    case Universe::ZONE_SHAPE_BOX:
    {
        // Signed squared distance to the surface (negative inside) against Margin^2.
        ZoneFrame frame = GetZoneFrame(*this);
        frame.m_Dim[0] = m_Size.x * 0.5f;
        frame.m_Dim[1] = m_Size.y * 0.5f;
        frame.m_Dim[2] = m_Size.z * 0.5f;
        Vector const delta = Vec3Sub(point, frame.m_Xform.translation);
        Vector const local = MathTransposeTransform(frame.m_Xform.rotation, delta);
        Vector clamped;
        bool const outside = ClampToBoxSurface(frame, local, clamped);
        Vector const diff = MakeVector(local.x - clamped.x, local.y - clamped.y, local.z - clamped.z);
        double value = ((double)diff.x * diff.x + (double)diff.y * diff.y) +
                       (double)diff.z * diff.z;
        if (!outside)
            value = -value;
        if (!(value < (double)margin * margin))
            return false;
        return true;
    }

    case Universe::ZONE_SHAPE_CYLINDER:
    {
        Vector const delta = MakeVector(point.x - m_Pos.x, point.y - m_Pos.y, point.z - m_Pos.z);
        Vector const local = EngineTransposeTransform(m_Orientation, delta);
        if (!((double)m_Size.y * 0.5 >= fabs((double)local.y) - margin))
            return false;
        double const radialSq = (double)local.x * local.x + (double)local.z * local.z;
        double const reach = ((double)margin + margin + m_Size.x) * m_Size.x +
                             (double)margin * margin;
        if (!(radialSq - reach < 0.0))
            return false;
        return true;
    }

    case Universe::ZONE_SHAPE_RING:
    {
        Vector const delta = MakeVector(point.x - m_Pos.x, point.y - m_Pos.y, point.z - m_Pos.z);
        Vector const local = EngineTransposeTransform(m_Orientation, delta);
        float const inner = (float)(sqrt((double)m_Size.y * m_Size.y +
                                                    ((double)m_Size.z * m_Size.z) * 0.25));
        if (!((double)m_Size.z * 0.5 >= fabs((double)local.y) - margin))
            return false;
        double const radialSq = (double)local.x * local.x + (double)local.z * local.z;
        double const outerReach = ((double)margin + margin + m_Size.x) * m_Size.x +
                                  (double)margin * margin;
        if (!(radialSq - outerReach <= 0.0))
            return false;
        double const innerReach = ((double)inner + inner + m_Size.y) * m_Size.y +
                                  (double)inner * inner;
        if (!(radialSq - innerReach >= 0.0))
            return false;
        return true;
    }

    case Universe::ZONE_SHAPE_MESH:
        // Both outcomes of retail's mesh-handle test return false.
        return false;

    default:
        ZoneTypeNotSupported(0x3bc);
        return false;
    }
}

// LAB_06339670: slot +0x34 in the zone's XZ plane -- the y difference is 0.0f throughout.
bool CZone::InZoneXZ(Vector const& point, float margin) const
{
    float const dx = point.x - m_Pos.x;
    float const dy = 0.0f;
    float const dz = point.z - m_Pos.z;
    double const distSq = (double)dx * dx + (double)(dz) * dz;
    float const distSqF = (float)(distSq);
    if (distSq < 1.0e-4f)
        return true;

    double const reach = (double)(GetRadius()) + margin;
    if (!(distSqF < reach * reach))
        return false;

    switch (m_Shape)
    {
    case Universe::ZONE_SHAPE_SPHERE:
        return true;

    case Universe::ZONE_SHAPE_ELLIPSOID:
    {
        float const length = (float)(sqrt((double)(distSqF)));
        double const inv = 1.0 / length;
        Vector const dir = MakeVector((float)(dx * inv), (float)(dy * inv),
                                      (float)(inv * dz));
        if (!((GetRadiusAlong(dir) + margin) >= length))
            return false;
        return true;
    }

    case Universe::ZONE_SHAPE_BOX:
    {
        // As slot +0x34, but the frame's position has y = 0 and the squared distance sums
        // (dy^2 + dz^2) + dx^2.
        ZoneFrame frame = GetZoneFrame(*this);
        frame.m_Xform.translation.y = 0.0f;
        frame.m_Dim[0] = m_Size.x * 0.5f;
        frame.m_Dim[1] = m_Size.y * 0.5f;
        frame.m_Dim[2] = m_Size.z * 0.5f;
        Vector const delta = Vec3Sub(point, frame.m_Xform.translation);
        Vector const local = MathTransposeTransform(frame.m_Xform.rotation, delta);
        Vector clamped;
        bool const outside = ClampToBoxSurface(frame, local, clamped);
        Vector const diff = MakeVector(local.x - clamped.x, local.y - clamped.y, local.z - clamped.z);
        double value = ((double)diff.y * diff.y + (double)diff.z * diff.z) +
                       (double)diff.x * diff.x;
        if (!outside)
            value = -value;
        if (!(value < (double)margin * margin))
            return false;
        return true;
    }

    case Universe::ZONE_SHAPE_CYLINDER:
    {
        // The height test is |0.0| - Margin: the height never excludes the point.
        Vector const delta = MakeVector(point.x - m_Pos.x, point.y - m_Pos.y, point.z - m_Pos.z);
        Vector const local = EngineTransposeTransform(m_Orientation, delta);
        if (!((double)m_Size.y * 0.5 >= fabs(0.0) - margin))
            return false;
        double const radialSq = (double)local.x * local.x + (double)local.z * local.z;
        double const reach = ((double)margin + margin + m_Size.x) * m_Size.x +
                             (double)margin * margin;
        if (!(radialSq - reach < 0.0))
            return false;
        return true;
    }

    case Universe::ZONE_SHAPE_RING:
    {
        Vector const delta = MakeVector(point.x - m_Pos.x, point.y - m_Pos.y, point.z - m_Pos.z);
        Vector const local = EngineTransposeTransform(m_Orientation, delta);
        float const inner = (float)(sqrt((double)m_Size.y * m_Size.y +
                                                    ((double)m_Size.z * m_Size.z) * 0.25));
        if (!((double)m_Size.z * 0.5 >= fabs(0.0) - margin))
            return false;
        double const radialSq = (double)local.x * local.x + (double)local.z * local.z;
        double const outerReach = ((double)margin + margin + m_Size.x) * m_Size.x +
                                  (double)margin * margin;
        if (!(radialSq - outerReach <= 0.0))
            return false;
        double const innerReach = ((double)inner + inner + m_Size.y) * m_Size.y +
                                  (double)inner * inner;
        if (!(radialSq - innerReach >= 0.0))
            return false;
        return true;
    }

    case Universe::ZONE_SHAPE_MESH:
        return false;

    default:
        ZoneTypeNotSupported(0x421);
        return false;
    }
}

// LAB_06339b00. Ring, mesh and invalid shapes take the general path.
double CZone::GetDistance(Vector const& point) const
{
    switch (m_Shape)
    {
    case Universe::ZONE_SHAPE_SPHERE:
    {
        Vector const delta = Vec3Sub(point, m_Pos);
        return sqrt(((double)delta.z * delta.z + (double)delta.y * delta.y) +
                    (double)delta.x * delta.x) -
               m_Size.x;
    }

    case Universe::ZONE_SHAPE_CYLINDER:
    case Universe::ZONE_SHAPE_BOX:
    {
        // The cylinder is measured as a box of half extents {Size.x, Size.y * 0.5, Size.x}.
        // Retail runs the clamp twice: the first pass feeds TransformXform, whose result is
        // overwritten unread.
        ZoneFrame frame = GetZoneFrame(*this);
        if (m_Shape == Universe::ZONE_SHAPE_CYLINDER)
        {
            frame.m_Dim[0] = m_Size.x;
            frame.m_Dim[1] = (float)((double)m_Size.y * 0.5);
            frame.m_Dim[2] = m_Size.x;
        }
        else
        {
            Vector const half = Vec3Scale(m_Size, 0.5f);
            frame.m_Dim[0] = half.x;
            frame.m_Dim[1] = half.y;
            frame.m_Dim[2] = half.z;
        }

        Vector const delta = Vec3Sub(point, frame.m_Xform.translation);
        Vector const local = MathTransposeTransform(frame.m_Xform.rotation, delta);
        Vector clamped;
        ClampToBoxSurface(frame, local, clamped);
        EngineTransformXform(frame, clamped);

        Vector const delta2 = Vec3Sub(point, frame.m_Xform.translation);
        Vector const local2 = MathTransposeTransform(frame.m_Xform.rotation, delta2);
        Vector clamped2;
        bool const outside = ClampToBoxSurface(frame, local2, clamped2);
        Vector const diff = Vec3Sub(local2, clamped2);

        double value = VecLengthSq(diff);
        if (!outside)
            value = -value;
        if (value < 0.0)
            return -sqrt(-value);
        return sqrt(value);
    }

    case Universe::ZONE_SHAPE_ELLIPSOID:
    {
        ZoneEllipsoid ellipsoid;
        ellipsoid.m_Orientation = m_Orientation;
        ellipsoid.m_Pos = m_Pos;
        ellipsoid.SetRadii(m_Size);
        Vector delta = Vec3Sub(point, ellipsoid.m_Pos);
        double const length = VecLength(delta);
        float const lengthF = (float)length;
        if (length < 1.0e-4)
            return -ellipsoid.MinRadius();
        VecScaleInPlace(delta, (float)(1.0 / lengthF));
        Vector const local = MathTransposeTransform(ellipsoid.m_Orientation, delta);
        return lengthF - ellipsoid.RadiusAlong(local); // left on the stack
    }

    default:
    {
        // The length of vt+0x44's surface point relative to Pos, negative when vt+0x34 says
        // the point is inside. Retail: measured from the zone centre, not from Point.
        Vector const surface = GetSurfacePoint(point);
        Vector const delta = Vec3Sub(surface, m_Pos);
        float const length = (float)(sqrt(((double)(delta.z) * delta.z +
                                                      (double)(delta.y) * delta.y) +
                                                     (double)(delta.x) * delta.x));
        if (InZone(point, 0.0f))
            return -length;
        return length;
    }
    }
}

// LAB_06339ff0. The radius along a world direction, left on the x87 stack (callers inside ZONE
// consume it in-register through vt+0x40).
double CZone::GetRadiusAlong(Vector const& direction) const
{
    switch (m_Shape)
    {
    case Universe::ZONE_SHAPE_SPHERE:
        return m_Size.x;

    case Universe::ZONE_SHAPE_ELLIPSOID:
    {
        ZoneEllipsoid ellipsoid;
        ellipsoid.m_Orientation = m_Orientation;
        ellipsoid.m_Pos = m_Pos;
        ellipsoid.SetRadii(m_Size);
        Vector const local = EngineTransposeTransform(m_Orientation, direction);
        return ellipsoid.RadiusAlong(local);
    }

    case Universe::ZONE_SHAPE_BOX:
    {
        // x and z are stored as floats, y stays on the stack.
        Vector const local = EngineTransposeTransform(m_Orientation, direction);
        double const absX = fabs((double)local.x);
        float const alongX = (absX > 1.0e-4f) ? (float)(m_Size.x / absX) : 1.0e10f;
        double const absY = fabs((double)local.y);
        double const alongY = (absY > 1.0e-4f) ? (m_Size.y / absY) : (double)(1.0e10f);
        double const absZ = fabs((double)local.z);
        float const alongZ = (absZ > 1.0e-4f) ? (float)(m_Size.z / absZ) : 1.0e10f;
        double smallest = (alongX < alongY) ? (double)(alongX) : alongY;
        if (!(smallest < alongZ))
            smallest = alongZ;
        return smallest * 0.5;
    }

    case Universe::ZONE_SHAPE_CYLINDER:
    case Universe::ZONE_SHAPE_RING:
    {
        Vector const local = EngineTransposeTransform(m_Orientation, direction);
        double const halfH = (double)((m_Shape == Universe::ZONE_SHAPE_CYLINDER) ? m_Size.y : m_Size.z) * 0.5;
        double const absY = fabs((double)local.y);
        double const cutoff = halfH / sqrt((double)m_Size.x * m_Size.x + halfH * halfH);
        if (absY > cutoff)
            return halfH / absY;
        return m_Size.x / sqrt((double)local.x * local.x + (double)local.z * local.z);
    }

    default:
        ZoneTypeNotSupported(0x4be);
        return GetRadius();
    }
}

// LAB_0633a290.
Vector CZone::GetSurfacePoint(Vector const& point) const
{
    if (m_Shape == Universe::ZONE_SHAPE_BOX)
    {
        ZoneFrame frame = GetZoneFrame(*this);
        frame.m_Dim[0] = m_Size.x * 0.5f;
        frame.m_Dim[1] = m_Size.y * 0.5f;
        frame.m_Dim[2] = m_Size.z * 0.5f;
        Vector const delta = Vec3Sub(point, frame.m_Xform.translation);
        Vector const local = MathTransposeTransform(frame.m_Xform.rotation, delta);
        Vector clamped;
        ClampToBoxSurface(frame, local, clamped);
        return EngineTransformXform(frame, clamped);
    }

    if (m_Shape == Universe::ZONE_SHAPE_RING)
    {
        // The nearest point on the ring's middle circle plus the tube direction scaled to the
        // surface.
        Vector const delta = Vec3Sub(point, m_Pos);
        Vector const local = EngineTransposeTransform(m_Orientation, delta);
        Vector rim = MakeVector(local.x, 0.0f, local.z);
        float const midRadius = (float)(((double)m_Size.y + m_Size.x) * 0.5);
        double const scale = midRadius / VecLength(rim);
        rim = MakeVector((float)(rim.x * scale), (float)(0.0f * scale),
                         (float)(rim.z * scale));
        Vector tube = Vec3Sub(local, rim);
        double const tubeLength = VecLength(tube);
        if (!(tubeLength < 1.0e-4f))
        {
            double const inv = 1.0 / tubeLength;
            tube = MakeVector((float)(tube.x * inv), (float)(tube.y * inv),
                              (float)(inv * tube.z));
        }
        double const surface = RingSurfaceScale(m_Size, tube);
        Vector const offset = MakeVector((float)(tube.x * surface), (float)(tube.y * surface),
                                         (float)(tube.z * surface));
        Vector const localSurface = Vec3Add(rim, offset);
        Vector const world = EngineTransformMatrix(m_Orientation, localSurface);
        return Vec3Add(m_Pos, world);
    }

    // Every other shape: the centre when the point is within 1e-4f of it.
    Vector delta = MakeVector(point.x - m_Pos.x, point.y - m_Pos.y, point.z - m_Pos.z);
    double const length = VecLength(delta);
    if (length < 1.0e-4f)
        return m_Pos;
    double const inv = 1.0 / length;
    delta = MakeVector((float)(delta.x * inv), (float)(delta.y * inv),
                       (float)(delta.z * inv));
    float const radius = (float)GetRadiusAlong(delta);
    Vector const offset = Vec3Scale(delta, radius);
    return MakeVector(offset.x + m_Pos.x, offset.y + m_Pos.y, offset.z + m_Pos.z);
}

// LAB_0633a6e0. The small-radius tail (LAB_0633aa25) returns a local zeroed at entry, not the
// float length: 0.0.
double CZone::ClassifyPoint(Vector const& point) const
{
    if (m_Shape == Universe::ZONE_SHAPE_BOX)
        return ClassifyBox(point);

    float lengthF = 0.0f;
    double radius = 0.0;
    if (m_Shape == Universe::ZONE_SHAPE_RING)
    {
        // The offset from the ring's middle circle and the surface scale along it.
        Vector const delta = Vec3Sub(point, m_Pos);
        Vector const local = EngineTransposeTransform(m_Orientation, delta);
        double const midRadius = ((double)m_Size.y + m_Size.x) * 0.5;
        double const scale = midRadius / sqrt((double)local.z * local.z +
                                              (double)local.x * local.x);
        float const rimX = (float)(scale * local.x);
        float const rimY = (float)(0.0f * scale);
        double const rimZ = local.z * scale;
        Vector tube = MakeVector(local.x - rimX, local.y - rimY,
                                 (float)((double)local.z - rimZ));
        // Retail sums the length twice (same value): once stored as float, once kept for the
        // test.
        double const tubeLength = sqrt(((double)(tube.y) * tube.y + (double)(tube.z) * tube.z) +
                                       (double)(tube.x) * tube.x);
        lengthF = (float)(tubeLength);
        if (!(tubeLength < 1.0e-4f))
            VecScaleInPlace(tube, (float)(1.0 / tubeLength));
        radius = RingSurfaceScale(m_Size, tube);
    }
    else
    {
        Vector delta = Vec3Sub(point, m_Pos);
        double const length = sqrt(((double)(delta.y) * delta.y + (double)(delta.z) * delta.z) +
                                   (double)(delta.x) * delta.x);
        lengthF = (float)length;
        if (length < 1.0e-4f)
            return 0.0;
        double const inv = 1.0 / lengthF;
        delta = MakeVector((float)(delta.x * inv), (float)(delta.y * inv),
                           (float)(delta.z * inv));
        radius = GetRadiusAlong(delta);
    }

    if (!(radius > 1.0e-4f))
        return 0.0;
    return lengthF / radius;
}

// FUN_0633a917 (a tail of slot +0x48 for the box): the squared distance to the surface
// (negative inside) as a float, then (v + r^2) / r^2 with r = vt+0x30.
double CZone::ClassifyBox(Vector const& point) const
{
    ZoneFrame frame = GetZoneFrame(*this);
    frame.m_Dim[0] = m_Size.x * 0.5f;
    frame.m_Dim[1] = m_Size.y * 0.5f;
    frame.m_Dim[2] = m_Size.z * 0.5f;
    Vector const delta = Vec3Sub(point, frame.m_Xform.translation);
    Vector const local = MathTransposeTransform(frame.m_Xform.rotation, delta);
    Vector clamped;
    bool const outside = ClampToBoxSurface(frame, local, clamped);
    Vector const diff = Vec3Sub(local, clamped);
    double value = ((double)diff.y * diff.y + (double)diff.z * diff.z) +
                   (double)diff.x * diff.x;
    if (!outside)
        value = -value;
    float const valueF = (float)(value);
    double const radius = GetRadius();
    double const radiusSq = radius * radius;
    return (valueF + radiusSq) / radiusSq;
}

// LAB_0633aa40.
bool CZone::Intersect(Vector const& start, Vector const& end, Vector& outHit) const
{
    ZoneSegment segment;
    segment.start = start;
    segment.end = end;

    ZoneFrame frame = GetZoneFrame(*this);
    switch (m_Shape)
    {
    case Universe::ZONE_SHAPE_ELLIPSOID:
        frame.m_Dim[0] = m_Size.x;
        frame.m_Dim[1] = m_Size.y;
        frame.m_Dim[2] = m_Size.z;
        return ClipSegmentEllipsoid(frame, segment, outHit);

    case Universe::ZONE_SHAPE_BOX:
        frame.m_Dim[0] = m_Size.x;
        frame.m_Dim[1] = m_Size.y;
        frame.m_Dim[2] = m_Size.z;
        return ClipSegmentBox(frame, segment, outHit);

    case Universe::ZONE_SHAPE_CYLINDER:
        // The third dimension is left as it was; the cylinder clip does not read it.
        frame.m_Dim[0] = m_Size.x;
        frame.m_Dim[1] = m_Size.y;
        return ClipSegmentCylinder(frame, segment, outHit);

    case Universe::ZONE_SHAPE_RING:
        frame.m_Dim[0] = m_Size.x;
        frame.m_Dim[1] = m_Size.y;
        frame.m_Dim[2] = m_Size.z;
        return ClipSegmentRing(frame, segment, outHit);

    case Universe::ZONE_SHAPE_SPHERE:
        break;

    default:
        // Reported, then treated as the sphere case.
        ZoneTypeNotSupported(0x55a);
        break;
    }

    ZoneSphere sphere;
    sphere.radius = GetRadius();
    sphere.center = m_Pos;
    return ClipSegmentSphere(sphere, segment, outHit);
}

// LAB_0633ac20 [+0x54]
float CZone::GetEdgeFraction() const
{
    return m_EdgeFraction;
}

// LAB_0633ad10: +0x58 is computed once and cached.
bool CZone::HasPhysicalEffect() const
{
    if (m_PhysicalEffect >= 0)
        return m_PhysicalEffect != 0;

    if (m_DragModifier < 1.0f || m_Interference > 0.0f || m_Damage > 0.0f)
        m_PhysicalEffect = 1;
    else
    {
        m_PhysicalEffect = 0;
        return false;
    }
    return m_PhysicalEffect != 0;
}

// 0633ad70 (ICF with Archetype::Asteroid::get_detect_radius) [+0x5c]
float CZone::GetDragModifier() const
{
    return m_DragModifier;
}

// 0633ad80 (ICF with Archetype::Asteroid::get_offset_dist) [+0x60]
float CZone::GetDamage() const
{
    return m_Damage;
}

// 0633ad90 (ICF with Archetype::Asteroid::get_recharge_time) [+0x64]
float CZone::GetInterference() const
{
    return m_Interference;
}

// LAB_0633add0
int CZone::GetPopulationCount() const
{
    if (m_Population.m_Items.data() == nullptr)
        return 0;
    return (int)m_Population.m_Items.size();
}

// FUN_0633adf0
bool CZone::GetPopulationEntry(int index, unsigned& outID, float& outWeight) const
{
    if (index < 0)
        return false;
    if (m_Population.m_Items.data() == nullptr)
        return false;
    if ((unsigned)index >= m_Population.m_Items.size())
        return false;
    outID = m_Population.m_Items[index].first;
    outWeight = m_Population.m_Items[index].second;
    return true;
}

// LAB_0633ae40 [+0x8c]
WeightedVector<unsigned int> const& CZone::GetPopulation() const
{
    return m_Population;
}

// LAB_0633ae50 [+0x88]
bool CZone::HasPathLabel() const
{
    return m_PathLabel;
}

// LAB_0633ada0 [+0x6c]
IDString CZone::GetMusic() const
{
    IDString result;
    result.m_ID = m_MusicID;
    return result;
}

// LAB_0633adb0 [+0x70 / +0x74]
bool CZone::GetSpacedust(char const*& outSpacedust, int& outMaxParticles) const
{
    outSpacedust = m_Spacedust;
    outMaxParticles = m_SpacedustMaxParticles;
    return ((m_PropertyFlags >> 0x15) & 1) != 0;
}

// 06262dd0 (ICF with File::tell) [+0x84]
CmnAsteroid::LootableZoneEntry* CZone::GetLootableInfo() const
{
    return m_OwnedLootEntry;
}

// LAB_0633ae60 [+0x9c]
unsigned char CZone::GetVisit() const
{
    return m_Visit;
}

// LAB_0633ae80 [+0xa0]
int CZone::GetName() const
{
    return m_IDsName;
}

// 0633ae90 [+0xa4]
int CZone::GetIDsInfo() const
{
    return m_IDsInfo;
}

// FUN_0633aea0
void CZone::SetLootableInfo(CmnAsteroid::LootableZoneEntry* lootEntry)
{
    if (m_OwnedLootEntry != nullptr)
    {
        free(m_OwnedLootEntry);
        m_OwnedLootEntry = nullptr;
    }
    m_OwnedLootEntry = lootEntry;
}

// FUN_0633ae70
void CZone::SetVisit(unsigned char newVisit)
{
    m_Visit = (unsigned char)(newVisit | 0x20);
}
