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
    void WriteClipPoint(FZoneSegment const& Segment, float T, Vector& Out)
    {
        double const DeltaX = (double)(Segment.End.x) - Segment.Start.x;
        double const DeltaY = (double)(Segment.End.y) - Segment.Start.y;
        float const DeltaZ = (float)((double)(Segment.End.z) - Segment.Start.z);
        float const OffsetX = (float)(DeltaX * T);
        Out.x = OffsetX + Segment.Start.x;
        Out.y = (float)(DeltaY * T + Segment.Start.y);
        Out.z = (float)((double)(DeltaZ) * T + Segment.Start.z);
    }

    // FUN_06334ac0 (cdecl): where the segment enters the sphere.
    bool ClipSegmentSphere(FZoneSphere const& Sphere, FZoneSegment const& Segment, Vector& Out)
    {
        Vector const D = MakeVector(Segment.End.x - Segment.Start.x, Segment.End.y - Segment.Start.y,
                                    Segment.End.z - Segment.Start.z);
        Vector const F = MakeVector(Segment.Start.x - Sphere.Center.x, Segment.Start.y - Sphere.Center.y,
                                    Segment.Start.z - Sphere.Center.z);
        float const A = (float)(((double)(D.z) * D.z + (double)D.y * D.y) +
                                           (double)D.x * D.x);
        double const B = ((double)(D.z) * F.z + (double)D.y * F.y) +
                         (double)(F.x) * D.x;
        double const C0 = ((double)(F.z) * F.z + (double)(F.y) * F.y) +
                          (double)(F.x) * F.x;
        double const R = Sphere.Radius;
        float const Disc = (float)(B * B - (C0 - R * R) * A);

        if (!(Disc >= 0.0f))
            return false;

        if (!(Disc > 0.0f))
        {
            // Tangent. The 0 test uses the unrounded T, the 1 test the float; z's product is
            // stored as a float.
            double const T = -(B / A);
            float const TF = (float)T;
            if (!(T >= 0.0))
                return false;
            if (!(TF <= 1.0f))
                return false;
            float const OffsetZ = D.z * TF;
            Out.x = (float)((double)D.x * TF + Segment.Start.x);
            Out.y = (float)((double)D.y * TF + Segment.Start.y);
            Out.z = OffsetZ + Segment.Start.z;
            return true;
        }

        double const Root = sqrt((double)(Disc));
        double const InvA = 1.0 / A;
        float const T1 = (float)((-B - Root) * InvA);
        float const T2 = (float)((Root - B) * InvA);
        if (T1 > 1.0f)
            return false;
        if (T2 < 0.0f)
            return false;
        float const T = (T1 >= 0.0f) ? T1 : T2;
        float const OffsetY = D.y * T;
        float const OffsetZ = D.z * T;
        Out.x = (float)((double)D.x * T + Segment.Start.x);
        Out.y = OffsetY + Segment.Start.y;
        Out.z = OffsetZ + Segment.Start.z;
        return true;
    }

    // FUN_06334d10 (cdecl): the ellipsoid clip. Both ends go into the ellipsoid's local frame
    // (engine vt+0x38), are divided per axis by the radii, clipped against the unit sphere,
    // and a hit is scaled back, rotated (engine vt+0x2c) and moved to the ellipsoid.
    bool ClipSegmentEllipsoid(FZoneFrame const& Ellipsoid, FZoneSegment const& Segment, Vector& Out)
    {
        Vector const StartRel = Vec3Sub(Segment.Start, Ellipsoid.Xform.Translation);
        Vector const LocalStart = EngineTransposeTransform(Ellipsoid.Xform.Rotation, StartRel);
        Vector const EndRel = MakeVector(Segment.End.x - Ellipsoid.Xform.Translation.x, Segment.End.y - Ellipsoid.Xform.Translation.y,
                                         Segment.End.z - Ellipsoid.Xform.Translation.z);
        Vector const LocalEnd = EngineTransposeTransform(Ellipsoid.Xform.Rotation, EndRel);

        // The inverses stay on the stack; only the end's z uses the float-rounded inverse.
        double const InvX = 1.0 / Ellipsoid.Dim[0];
        double const InvY = 1.0 / Ellipsoid.Dim[1];
        double const InvZ = 1.0 / Ellipsoid.Dim[2];
        float const InvZF = (float)(InvZ);

        FZoneSegment Unit;
        Unit.Start = MakeVector((float)(LocalStart.x * InvX), (float)(LocalStart.y * InvY),
                                (float)(LocalStart.z * InvZ));
        Unit.End = MakeVector((float)(LocalEnd.x * InvX), (float)(InvY * LocalEnd.y),
                              (float)((double)(InvZF) * LocalEnd.z));

        FZoneSphere UnitSphere;
        UnitSphere.Center = MakeVector(0.0f, 0.0f, 0.0f);
        UnitSphere.Radius = 1.0f;

        bool const bHit = ClipSegmentSphere(UnitSphere, Unit, Out);
        if (bHit)
        {
            Out = MakeVector(Out.x * Ellipsoid.Dim[0], Ellipsoid.Dim[1] * Out.y, Out.z * Ellipsoid.Dim[2]);
            Out = EngineTransformMatrix(Ellipsoid.Xform.Rotation, Out);
            Out = MakeVector(Ellipsoid.Xform.Translation.x + Out.x, Ellipsoid.Xform.Translation.y + Out.y, Ellipsoid.Xform.Translation.z + Out.z);
        }
        return bHit;
    }

    // One side-wall pass of the cylinder and ring clips: the roots of the circle equation in
    // the local XZ plane, kept only when inside the height band. TBest is the best parameter
    // so far (2.0f, .rdata:063a0498, on entry to the first pass) and is also the upper limit
    // here. Dy is kept on the stack for the T1 height test and rounded to float for the
    // following T2 test; when T1 does not count, the T2 test recomputes it unrounded.
    void ClipSideWall(float A, double B, double Disc, Vector const& LS, Vector const& LE, float HalfH,
                      float& TBest)
    {
        if (Disc > 0.0)
        {
            double const Root = sqrt(Disc);
            double const TwoA = (double)(A) + A;
            float const T1 = (float)((-B - Root) / TwoA);
            float const T2 = (float)((Root - B) / TwoA);

            if (T1 >= 0.0f && T1 <= TBest)
            {
                double const Dy = (double)LE.y - LS.y;
                float const DyF = (float)(Dy);
                if (HalfH >= fabs(Dy * T1 + LS.y))
                {
                    if (T2 >= 0.0f && T2 <= T1 && HalfH >= fabs((double)(DyF) * T2 + LS.y))
                        TBest = T2;
                    else
                        TBest = T1;
                    return;
                }
            }

            if (T2 >= 0.0f && T2 <= TBest &&
                HalfH >= fabs(((double)LE.y - LS.y) * T2 + LS.y))
                TBest = T2;
            return;
        }

        if (Disc == 0.0)
        {
            double const T = -B / ((double)(A) + A);
            float const TF = (float)T;
            if (T >= 0.0 && TF <= TBest && HalfH >= fabs(((double)LE.y - LS.y) * TF + LS.y))
                TBest = TF;
        }
    }

    // A cap plane of the cylinder / ring at local height where Num = +-HalfH - LS.y. The > 0
    // test uses the unrounded T, the TBest test its float.
    bool CapCrossing(float Num, float DirY, Vector const& LS, float DxF, float DzF, float TBest, float& OutT,
                     double& OutRadialSq)
    {
        if (!((DirY > 0.0f && Num > 0.0f) || (DirY < 0.0f && Num < 0.0f)))
            return false;
        double const T = (double)(Num) / DirY;
        float const TF = (float)T;
        if (!(T > 0.0))
            return false;
        if (!(TF < TBest))
            return false;
        float const OffsetX = DxF * TF;
        double const X = (double)LS.x + OffsetX;
        double const Z = (double)LS.z + (double)(DzF) * TF;
        OutT = TF;
        OutRadialSq = Z * Z + X * X;
        return true;
    }

    // FUN_06334f30 (cdecl): the cylinder clip, Dim = {radius, height}.
    bool ClipSegmentCylinder(FZoneFrame const& Cylinder, FZoneSegment const& Segment, Vector& Out)
    {
        Vector const StartRel = MakeVector(Segment.Start.x - Cylinder.Xform.Translation.x, Segment.Start.y - Cylinder.Xform.Translation.y,
                                           Segment.Start.z - Cylinder.Xform.Translation.z);
        Vector const LS = EngineTransposeTransform(Cylinder.Xform.Rotation, StartRel);
        Vector const EndRel = MakeVector(Segment.End.x - Cylinder.Xform.Translation.x, Segment.End.y - Cylinder.Xform.Translation.y,
                                         Segment.End.z - Cylinder.Xform.Translation.z);
        Vector const LE = EngineTransposeTransform(Cylinder.Xform.Rotation, EndRel);

        float const HalfH = (float)((double)(Cylinder.Dim[1]) * 0.5);
        float TBest = 2.0f;
        double const Dx = (double)(LE.x) - LS.x;
        float const DxF = (float)(Dx);
        double const Dz = (double)(LE.z) - LS.z;
        float const DzF = (float)(Dz);
        float const A = (float)(Dz * Dz + Dx * Dx);
        double B = (double)LS.z * Dz + (double)LS.x * Dx;
        B = B + B;
        double const Radius = Cylinder.Dim[0];
        double const C0 = (double)LS.z * LS.z + (double)LS.x * LS.x;
        double const Disc = B * B - ((C0 - Radius * Radius) * A) * 4.0f;

        ClipSideWall(A, B, Disc, LS, LE, HalfH, TBest);

        // The two caps, with the segment direction in local space.
        Vector const Along = MakeVector(Segment.End.x - Segment.Start.x, Segment.End.y - Segment.Start.y,
                                        Segment.End.z - Segment.Start.z);
        Vector const LD = EngineTransposeTransform(Cylinder.Xform.Rotation, Along);
        double const RadiusSq = Radius * Radius;

        float CapT = 0.0f;
        double RadialSq = 0.0;
        float const Num1 = (float)(-(double)HalfH - LS.y);
        if (CapCrossing(Num1, LD.y, LS, DxF, DzF, TBest, CapT, RadialSq) && RadiusSq > RadialSq)
            TBest = CapT;
        float const Num2 = (float)((double)HalfH - LS.y);
        if (CapCrossing(Num2, LD.y, LS, DxF, DzF, TBest, CapT, RadialSq) && RadiusSq > RadialSq)
            TBest = CapT;

        if (!(TBest >= 0.0f))
            return false;
        if (!(TBest <= 1.0f))
            return false;
        WriteClipPoint(Segment, TBest, Out);
        return true;
    }

    // FUN_06335440 (cdecl): the ring clip, Dim = {outer radius, inner radius, height}.
    bool ClipSegmentRing(FZoneFrame const& Ring, FZoneSegment const& Segment, Vector& Out)
    {
        Vector const StartRel = MakeVector(Segment.Start.x - Ring.Xform.Translation.x, Segment.Start.y - Ring.Xform.Translation.y,
                                           Segment.Start.z - Ring.Xform.Translation.z);
        Vector const LS = EngineTransposeTransform(Ring.Xform.Rotation, StartRel);
        Vector const EndRel = MakeVector(Segment.End.x - Ring.Xform.Translation.x, Segment.End.y - Ring.Xform.Translation.y,
                                         Segment.End.z - Ring.Xform.Translation.z);
        Vector const LE = EngineTransposeTransform(Ring.Xform.Rotation, EndRel);

        // The outer wall, as in the cylinder.
        float const HalfH = (float)((double)(Ring.Dim[2]) * 0.5);
        float TBest = 2.0f;
        double const Dx = (double)(LE.x) - LS.x;
        float const DxF = (float)(Dx);
        double const Dz = (double)(LE.z) - LS.z;
        float const DzF = (float)(Dz);
        float const A = (float)(Dz * Dz + Dx * Dx);
        double B = (double)LS.z * Dz + (double)LS.x * Dx;
        B = B + B;
        double const C0 = (double)LS.z * LS.z + (double)LS.x * LS.x;
        double const Outer = Ring.Dim[0];
        double const OuterDisc = B * B - ((C0 - Outer * Outer) * A) * 4.0f;
        ClipSideWall(A, B, OuterDisc, LS, LE, HalfH, TBest);

        // The inner wall with the same B and C0, limited by TBest.
        double const Inner = Ring.Dim[1];
        double const InnerDisc = B * B - ((C0 - Inner * Inner) * A) * 4.0f;
        ClipSideWall(A, B, InnerDisc, LS, LE, HalfH, TBest);

        // The caps count between the two radii.
        Vector const Along = MakeVector(Segment.End.x - Segment.Start.x, Segment.End.y - Segment.Start.y,
                                        Segment.End.z - Segment.Start.z);
        Vector const LD = EngineTransposeTransform(Ring.Xform.Rotation, Along);
        double const OuterSq = Outer * Outer;
        double const InnerSq = Inner * Inner;

        float CapT = 0.0f;
        double RadialSq = 0.0;
        float const Num1 = (float)(-(double)HalfH - LS.y);
        if (CapCrossing(Num1, LD.y, LS, DxF, DzF, TBest, CapT, RadialSq) && RadialSq < OuterSq &&
            RadialSq > InnerSq)
            TBest = CapT;
        float const Num2 = (float)((double)HalfH - LS.y);
        if (CapCrossing(Num2, LD.y, LS, DxF, DzF, TBest, CapT, RadialSq) && RadialSq < OuterSq &&
            RadialSq > InnerSq)
            TBest = CapT;

        if (!(TBest >= 0.0f))
            return false;
        if (!(TBest <= 1.0f))
            return false;
        WriteClipPoint(Segment, TBest, Out);
        return true;
    }

    // The face point the box clip builds with three FUN_0628b030 calls: Q = LE - LS,
    // Q = Q * T, P = LS + Q, each a float store.
    Vector BoxFacePoint(Vector const& LS, Vector const& LE, float T)
    {
        Vector const Q = MakeVector(LE.x - LS.x, LE.y - LS.y, LE.z - LS.z);
        Vector const Scaled = MakeVector(Q.x * T, Q.y * T, Q.z * T);
        return MakeVector(LS.x + Scaled.x, LS.y + Scaled.y, LS.z + Scaled.z);
    }

    // FUN_06335b10 (cdecl): the box clip, Dim = the full size.
    bool ClipSegmentBox(FZoneFrame const& Box, FZoneSegment const& Segment, Vector& Out)
    {
        Vector const StartRel = MakeVector(Segment.Start.x - Box.Xform.Translation.x, Segment.Start.y - Box.Xform.Translation.y,
                                           Segment.Start.z - Box.Xform.Translation.z);
        Vector const LS = EngineTransposeTransform(Box.Xform.Rotation, StartRel);
        Vector const EndRel = MakeVector(Segment.End.x - Box.Xform.Translation.x, Segment.End.y - Box.Xform.Translation.y,
                                         Segment.End.z - Box.Xform.Translation.z);
        Vector const LE = EngineTransposeTransform(Box.Xform.Rotation, EndRel);

        // Retail quirk kept: a start inside the box returns the start in the box's LOCAL frame,
        // not the world. x compares the unrounded half extent.
        double const HalfX = (double)(Box.Dim[0]) * 0.5;
        float const HalfXF = (float)(HalfX);
        float const HalfYF = (float)((double)(Box.Dim[1]) * 0.5);
        float const HalfZF = (float)((double)(Box.Dim[2]) * 0.5);
        if (HalfX > fabs((double)LS.x) && HalfYF > fabs(LS.y) && HalfZF > fabs(LS.z))
        {
            Out = LS;
            return true;
        }

        Vector const Along = MakeVector(Segment.End.x - Segment.Start.x, Segment.End.y - Segment.Start.y,
                                        Segment.End.z - Segment.Start.z);
        Vector const LD = EngineTransposeTransform(Box.Xform.Rotation, Along);
        float TBest = 2.0f;

        // X faces. T is NOT compared with TBest.
        {
            double Num = 0.0;
            bool bFace = false;
            if (LD.x > 0.0f)
            {
                Num = -(double)(HalfXF) - LS.x;
                bFace = Num > 0.0;
            }
            else if (LD.x < 0.0f)
            {
                Num = (double)(HalfXF) - LS.x;
                bFace = Num < 0.0;
            }
            if (bFace)
            {
                float const TF = (float)(Num / LD.x);
                Vector const P = BoxFacePoint(LS, LE, TF);
                if (HalfYF > fabs(P.y) && HalfZF > fabs(P.z))
                    TBest = TF;
            }
        }

        // Y faces: as X, but the unrounded T must be below TBest.
        {
            double Num = 0.0;
            bool bFace = false;
            if (LD.y > 0.0f)
            {
                Num = -(double)(HalfYF) - LS.y;
                bFace = Num > 0.0;
            }
            else if (LD.y < 0.0f)
            {
                Num = (double)(HalfYF) - LS.y;
                bFace = Num < 0.0;
            }
            if (bFace)
            {
                double const T = Num / LD.y;
                float const TF = (float)T;
                if (T < TBest)
                {
                    Vector const P = BoxFacePoint(LS, LE, TF);
                    if (HalfXF > fabs(P.x) && HalfZF > fabs(P.z))
                        TBest = TF;
                }
            }
        }

        // Z faces. The +Z face adds the Q * T products on the stack to LS and stores the point;
        // the -Z face stores x and keeps y on the stack.
        if (LD.z > 0.0f)
        {
            double const Num = -(double)(HalfZF) - LS.z;
            if (Num > 0.0)
            {
                double const T = Num / LD.z;
                float const TF = (float)T;
                if (T < TBest)
                {
                    Vector const Q = MakeVector(LE.x - LS.x, LE.y - LS.y, LE.z - LS.z);
                    Vector const P = MakeVector((float)(LS.x + (double)(Q.x) * TF),
                                                (float)(LS.y + (double)(Q.y) * TF),
                                                (float)(LS.z + (double)(Q.z) * TF));
                    if (HalfXF > fabs(P.x) && HalfYF > fabs(P.y))
                        TBest = TF;
                }
            }
        }
        else if (LD.z < 0.0f)
        {
            double const Num = (double)(HalfZF) - LS.z;
            if (Num < 0.0)
            {
                double const T = Num / LD.z;
                float const TF = (float)T;
                if (T < TBest)
                {
                    Vector const Q = MakeVector(LE.x - LS.x, LE.y - LS.y, LE.z - LS.z);
                    float const PX = (float)(LS.x + (double)(Q.x) * TF);
                    double const PY = (double)(LS.y) + (double)(Q.y) * TF;
                    if (HalfXF > fabs(PX) && HalfYF > fabs(PY))
                        TBest = TF;
                }
            }
        }

        // Only the upper bound: there is no lower-bound test in the box clip.
        if (!(TBest <= 1.0f))
            return false;
        WriteClipPoint(Segment, TBest, Out);
        return true;
    }
}

// Inlined in FUN_06337250 (the stack ZONE, .text:063375cd).
ZONE::ZONE()
{
    NicknameId = 0;
    SystemId = 0;
    Orientation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    Pos = MakeVector(0.0f, 0.0f, 0.0f);
    Shape = 0;
    PropertyFlags = 0;
    Size = MakeVector(0.0f, 0.0f, 0.0f);
    MeshHandle = -1;
    EdgeFraction = 0.0f;
    PhysicalEffect = -1;
    DragModifier = 1.0f;
    Damage = 0.0f;
    Interference = 0.0f;
    CachedRadius = -1.0f;
    MusicId = 0;
    reinterpret_cast<CacheString*>(&Spacedust)->clear(); // +0x70
    SpacedustMaxParticles = 0;
    FogColor = MakeVector(1.0f, 1.0f, 1.0f);
    OwnedLootEntry = nullptr;
    bPathLabel = false;
    Visit = 0x20;
    IdsName = 0;
    IdsInfo = 0;
    // (Retail also calls CreateID(0) and drops the result: no effect.)
}

// FUN_0633e3f0: memberwise, the mesh handle and loot pointer included -- so every copy's
// destructor releases them again, as in retail (see InsertZone).
ZONE::ZONE(ZONE const& Other) = default;

// FUN_06339010.
ZONE::~ZONE()
{
    if (MeshHandle != -1)
    {
        DALib::g_Engine->ReleaseHandle(MeshHandle);
        MeshHandle = -1;
    }
    // FUN_06391d5a is free().
    if (OwnedLootEntry != nullptr)
        free(OwnedLootEntry);
}

// LAB_0633ac30.
double ZONE::GetImmersion(Vector const& Point) const
{
    // Outside the bounding sphere the answer is 0.
    float const Dx = Point.x - Pos.x;
    float const Dy = Point.y - Pos.y;
    float const Dz = Point.z - Pos.z;
    double const Radius = GetRadius();
    double const DistSq = ((double)Dx * Dx + (double)(Dz) * Dz) +
                          (double)(Dy) * Dy;
    if (Radius * Radius < DistSq)
        return 0.0;

    // The 1.0 test uses the unrounded value, the ramp its float.
    double const Value = ClassifyPoint(Point);
    float const ValueF = (float)(Value);
    if (Value >= 1.0)
        return 0.0;

    if ((1.0 - EdgeFraction) > ValueF)
        return 1.0;
    if (EdgeFraction < 1.0e-4)
        return 1.0;
    return (1.0 - ValueF) / EdgeFraction; // left on the stack
}

// 062d1ad0 (ICF) [+0x4]
unsigned ZONE::GetId() const
{
    return NicknameId;
}

// 062a66a0 (ICF) [+0x8]
unsigned ZONE::GetSystem() const
{
    return SystemId;
}

// 062d1ae0 (ICF, also slot +0x14) [+0xc]: the orientation and position as one transform.
Transform const& ZONE::GetTransform() const
{
    return *reinterpret_cast<Transform const*>(&Orientation);
}

// 063390a0 [+0x30]
Vector const& ZONE::GetPos() const
{
    return Pos;
}

// 062d1ae0 (ICF with slot +0x0c)
Matrix const& ZONE::GetOrientation() const
{
    return Orientation;
}

// 0626c6b0 (ICF) [+0x3c]
unsigned ZONE::GetShape() const
{
    return Shape;
}

// 062a6690 (ICF) [+0x40]
unsigned long ZONE::GetProperties() const
{
    return PropertyFlags;
}

// 063390b0
bool ZONE::Slot20() const
{
    return (PropertyFlags & 0x18000) != 0;
}

// 063390c0 [+0x78]
Vector const& ZONE::GetFogColor() const
{
    return FogColor;
}

// 063390d0 [+0x44]
Vector ZONE::GetSize() const
{
    return Size;
}

// 063390f0 (ICF) [+0x50]
long ZONE::GetMeshHandle() const
{
    return MeshHandle;
}

// LAB_06339100.
float ZONE::GetRadius() const
{
    // The cached value (+0x68) is returned unless it is below 0.0f (a NaN is returned too).
    if (!(CachedRadius < 0.0f))
        return CachedRadius;

    // The sums and square roots stay on the stack and are rounded once when stored to +0x68.
    double const X = Size.x;
    double const Y = Size.y;
    double const Z = Size.z;
    switch (Shape)
    {
    case Universe::ZoneShapeSphere:
        CachedRadius = Size.x;
        break;

    case Universe::ZoneShapeEllipsoid:
    {
        float Largest = (Size.y < Size.x) ? Size.x : Size.y;
        if (Largest < Size.z)
            Largest = Size.z;
        CachedRadius = Largest;
        break;
    }

    case Universe::ZoneShapeBox:
        // 0.5 is the double .rdata:0639df88.
        CachedRadius = (float)(sqrt((X * X + Y * Y) + Z * Z) * 0.5);
        break;

    case Universe::ZoneShapeCylinder:
        // 0.25 is the double .rdata:063a0618.
        CachedRadius = (float)(sqrt(X * X + (Y * Y) * 0.25));
        break;

    case Universe::ZoneShapeRing:
        CachedRadius = (float)(sqrt(X * X + (Z * Z) * 0.25));
        break;

    default:
        // Retail caches a stack slot zeroed before the switch.
        ZoneTypeNotSupported(0x35c);
        CachedRadius = 0.0f;
        break;
    }
    return CachedRadius;
}

// LAB_06339220.
bool ZONE::InZone(Vector const& Point, float Margin) const
{
    // z's difference is multiplied unrounded by its own float rounding. 1e-4f is
    // .rdata:063a4ab4.
    float const Dx = Point.x - Pos.x;
    float const Dy = Point.y - Pos.y;
    double const DzExact = (double)(Point.z) - Pos.z;
    float const Dz = (float)(DzExact);
    double const DistSq = (DzExact * Dz + (double)Dx * Dx) + (double)(Dy) * Dy;
    float const DistSqF = (float)(DistSq);
    if (DistSq < 1.0e-4f)
        return true;

    // The bounding-sphere test uses the float-rounded distance.
    double const Reach = (double)(GetRadius()) + Margin;
    if (!(DistSqF < Reach * Reach))
        return false;

    switch (Shape)
    {
    case Universe::ZoneShapeSphere:
        return true;

    case Universe::ZoneShapeEllipsoid:
    {
        float const Length = (float)(sqrt((double)(DistSqF)));
        double const Inv = 1.0 / Length;
        Vector const Dir = MakeVector((float)(Dx * Inv), (float)(Dy * Inv),
                                      (float)(Dz * Inv));
        if (!((GetRadiusAlong(Dir) + Margin) >= Length))
            return false;
        return true;
    }

    case Universe::ZoneShapeBox:
    {
        // Signed squared distance to the surface (negative inside) against Margin^2.
        FZoneFrame Frame = ZoneFrame(*this);
        Frame.Dim[0] = Size.x * 0.5f;
        Frame.Dim[1] = Size.y * 0.5f;
        Frame.Dim[2] = Size.z * 0.5f;
        Vector const Delta = Vec3Sub(Point, Frame.Xform.Translation);
        Vector const Local = MathTransposeTransform(Frame.Xform.Rotation, Delta);
        Vector Clamped;
        bool const bOutside = ClampToBoxSurface(Frame, Local, Clamped);
        Vector const Diff = MakeVector(Local.x - Clamped.x, Local.y - Clamped.y, Local.z - Clamped.z);
        double Value = ((double)Diff.x * Diff.x + (double)Diff.y * Diff.y) +
                       (double)Diff.z * Diff.z;
        if (!bOutside)
            Value = -Value;
        if (!(Value < (double)Margin * Margin))
            return false;
        return true;
    }

    case Universe::ZoneShapeCylinder:
    {
        Vector const Delta = MakeVector(Point.x - Pos.x, Point.y - Pos.y, Point.z - Pos.z);
        Vector const Local = EngineTransposeTransform(Orientation, Delta);
        if (!((double)Size.y * 0.5 >= fabs((double)Local.y) - Margin))
            return false;
        double const RadialSq = (double)Local.x * Local.x + (double)Local.z * Local.z;
        double const Reach = ((double)Margin + Margin + Size.x) * Size.x +
                             (double)Margin * Margin;
        if (!(RadialSq - Reach < 0.0))
            return false;
        return true;
    }

    case Universe::ZoneShapeRing:
    {
        Vector const Delta = MakeVector(Point.x - Pos.x, Point.y - Pos.y, Point.z - Pos.z);
        Vector const Local = EngineTransposeTransform(Orientation, Delta);
        float const Inner = (float)(sqrt((double)Size.y * Size.y +
                                                    ((double)Size.z * Size.z) * 0.25));
        if (!((double)Size.z * 0.5 >= fabs((double)Local.y) - Margin))
            return false;
        double const RadialSq = (double)Local.x * Local.x + (double)Local.z * Local.z;
        double const OuterReach = ((double)Margin + Margin + Size.x) * Size.x +
                                  (double)Margin * Margin;
        if (!(RadialSq - OuterReach <= 0.0))
            return false;
        double const InnerReach = ((double)Inner + Inner + Size.y) * Size.y +
                                  (double)Inner * Inner;
        if (!(RadialSq - InnerReach >= 0.0))
            return false;
        return true;
    }

    case Universe::ZoneShapeMesh:
        // Both outcomes of retail's mesh-handle test return false.
        return false;

    default:
        ZoneTypeNotSupported(0x3bc);
        return false;
    }
}

// LAB_06339670: slot +0x34 in the zone's XZ plane -- the y difference is 0.0f throughout.
bool ZONE::InZoneXZ(Vector const& Point, float Margin) const
{
    float const Dx = Point.x - Pos.x;
    float const Dy = 0.0f;
    float const Dz = Point.z - Pos.z;
    double const DistSq = (double)Dx * Dx + (double)(Dz) * Dz;
    float const DistSqF = (float)(DistSq);
    if (DistSq < 1.0e-4f)
        return true;

    double const Reach = (double)(GetRadius()) + Margin;
    if (!(DistSqF < Reach * Reach))
        return false;

    switch (Shape)
    {
    case Universe::ZoneShapeSphere:
        return true;

    case Universe::ZoneShapeEllipsoid:
    {
        float const Length = (float)(sqrt((double)(DistSqF)));
        double const Inv = 1.0 / Length;
        Vector const Dir = MakeVector((float)(Dx * Inv), (float)(Dy * Inv),
                                      (float)(Inv * Dz));
        if (!((GetRadiusAlong(Dir) + Margin) >= Length))
            return false;
        return true;
    }

    case Universe::ZoneShapeBox:
    {
        // As slot +0x34, but the frame's position has y = 0 and the squared distance sums
        // (dy^2 + dz^2) + dx^2.
        FZoneFrame Frame = ZoneFrame(*this);
        Frame.Xform.Translation.y = 0.0f;
        Frame.Dim[0] = Size.x * 0.5f;
        Frame.Dim[1] = Size.y * 0.5f;
        Frame.Dim[2] = Size.z * 0.5f;
        Vector const Delta = Vec3Sub(Point, Frame.Xform.Translation);
        Vector const Local = MathTransposeTransform(Frame.Xform.Rotation, Delta);
        Vector Clamped;
        bool const bOutside = ClampToBoxSurface(Frame, Local, Clamped);
        Vector const Diff = MakeVector(Local.x - Clamped.x, Local.y - Clamped.y, Local.z - Clamped.z);
        double Value = ((double)Diff.y * Diff.y + (double)Diff.z * Diff.z) +
                       (double)Diff.x * Diff.x;
        if (!bOutside)
            Value = -Value;
        if (!(Value < (double)Margin * Margin))
            return false;
        return true;
    }

    case Universe::ZoneShapeCylinder:
    {
        // The height test is |0.0| - Margin: the height never excludes the point.
        Vector const Delta = MakeVector(Point.x - Pos.x, Point.y - Pos.y, Point.z - Pos.z);
        Vector const Local = EngineTransposeTransform(Orientation, Delta);
        if (!((double)Size.y * 0.5 >= fabs(0.0) - Margin))
            return false;
        double const RadialSq = (double)Local.x * Local.x + (double)Local.z * Local.z;
        double const Reach = ((double)Margin + Margin + Size.x) * Size.x +
                             (double)Margin * Margin;
        if (!(RadialSq - Reach < 0.0))
            return false;
        return true;
    }

    case Universe::ZoneShapeRing:
    {
        Vector const Delta = MakeVector(Point.x - Pos.x, Point.y - Pos.y, Point.z - Pos.z);
        Vector const Local = EngineTransposeTransform(Orientation, Delta);
        float const Inner = (float)(sqrt((double)Size.y * Size.y +
                                                    ((double)Size.z * Size.z) * 0.25));
        if (!((double)Size.z * 0.5 >= fabs(0.0) - Margin))
            return false;
        double const RadialSq = (double)Local.x * Local.x + (double)Local.z * Local.z;
        double const OuterReach = ((double)Margin + Margin + Size.x) * Size.x +
                                  (double)Margin * Margin;
        if (!(RadialSq - OuterReach <= 0.0))
            return false;
        double const InnerReach = ((double)Inner + Inner + Size.y) * Size.y +
                                  (double)Inner * Inner;
        if (!(RadialSq - InnerReach >= 0.0))
            return false;
        return true;
    }

    case Universe::ZoneShapeMesh:
        return false;

    default:
        ZoneTypeNotSupported(0x421);
        return false;
    }
}

// LAB_06339b00. Ring, mesh and invalid shapes take the general path.
double ZONE::GetDistance(Vector const& Point) const
{
    switch (Shape)
    {
    case Universe::ZoneShapeSphere:
    {
        Vector const Delta = Vec3Sub(Point, Pos);
        return sqrt(((double)Delta.z * Delta.z + (double)Delta.y * Delta.y) +
                    (double)Delta.x * Delta.x) -
               Size.x;
    }

    case Universe::ZoneShapeCylinder:
    case Universe::ZoneShapeBox:
    {
        // The cylinder is measured as a box of half extents {Size.x, Size.y * 0.5, Size.x}.
        // Retail runs the clamp twice: the first pass feeds TransformXform, whose result is
        // overwritten unread.
        FZoneFrame Frame = ZoneFrame(*this);
        if (Shape == Universe::ZoneShapeCylinder)
        {
            Frame.Dim[0] = Size.x;
            Frame.Dim[1] = (float)((double)Size.y * 0.5);
            Frame.Dim[2] = Size.x;
        }
        else
        {
            Vector const Half = Vec3Scale(Size, 0.5f);
            Frame.Dim[0] = Half.x;
            Frame.Dim[1] = Half.y;
            Frame.Dim[2] = Half.z;
        }

        Vector const Delta = Vec3Sub(Point, Frame.Xform.Translation);
        Vector const Local = MathTransposeTransform(Frame.Xform.Rotation, Delta);
        Vector Clamped;
        ClampToBoxSurface(Frame, Local, Clamped);
        EngineTransformXform(Frame, Clamped);

        Vector const Delta2 = Vec3Sub(Point, Frame.Xform.Translation);
        Vector const Local2 = MathTransposeTransform(Frame.Xform.Rotation, Delta2);
        Vector Clamped2;
        bool const bOutside = ClampToBoxSurface(Frame, Local2, Clamped2);
        Vector const Diff = Vec3Sub(Local2, Clamped2);

        double Value = VecLengthSq(Diff);
        if (!bOutside)
            Value = -Value;
        if (Value < 0.0)
            return -sqrt(-Value);
        return sqrt(Value);
    }

    case Universe::ZoneShapeEllipsoid:
    {
        FZoneEllipsoid Ellipsoid;
        Ellipsoid.Orientation = Orientation;
        Ellipsoid.Pos = Pos;
        EllipsoidSetRadii(Ellipsoid, Size);
        Vector Delta = Vec3Sub(Point, Ellipsoid.Pos);
        double const Length = VecLength(Delta);
        float const LengthF = (float)Length;
        if (Length < 1.0e-4)
            return -EllipsoidMinRadius(Ellipsoid);
        VecScaleInPlace(Delta, (float)(1.0 / LengthF));
        Vector const Local = MathTransposeTransform(Ellipsoid.Orientation, Delta);
        return LengthF - EllipsoidRadiusAlong(Ellipsoid, Local); // left on the stack
    }

    default:
    {
        // The length of vt+0x44's surface point relative to Pos, negative when vt+0x34 says
        // the point is inside. Retail: measured from the zone centre, not from Point.
        Vector const Surface = GetSurfacePoint(Point);
        Vector const Delta = Vec3Sub(Surface, Pos);
        float const Length = (float)(sqrt(((double)(Delta.z) * Delta.z +
                                                      (double)(Delta.y) * Delta.y) +
                                                     (double)(Delta.x) * Delta.x));
        if (InZone(Point, 0.0f))
            return -Length;
        return Length;
    }
    }
}

// LAB_06339ff0. The radius along a world direction, left on the x87 stack (callers inside ZONE
// consume it in-register through vt+0x40).
double ZONE::GetRadiusAlong(Vector const& Direction) const
{
    switch (Shape)
    {
    case Universe::ZoneShapeSphere:
        return Size.x;

    case Universe::ZoneShapeEllipsoid:
    {
        FZoneEllipsoid Ellipsoid;
        Ellipsoid.Orientation = Orientation;
        Ellipsoid.Pos = Pos;
        EllipsoidSetRadii(Ellipsoid, Size);
        Vector const Local = EngineTransposeTransform(Orientation, Direction);
        return EllipsoidRadiusAlong(Ellipsoid, Local);
    }

    case Universe::ZoneShapeBox:
    {
        // x and z are stored as floats, y stays on the stack.
        Vector const Local = EngineTransposeTransform(Orientation, Direction);
        double const AbsX = fabs((double)Local.x);
        float const AlongX = (AbsX > 1.0e-4f) ? (float)(Size.x / AbsX) : 1.0e10f;
        double const AbsY = fabs((double)Local.y);
        double const AlongY = (AbsY > 1.0e-4f) ? (Size.y / AbsY) : (double)(1.0e10f);
        double const AbsZ = fabs((double)Local.z);
        float const AlongZ = (AbsZ > 1.0e-4f) ? (float)(Size.z / AbsZ) : 1.0e10f;
        double Smallest = (AlongX < AlongY) ? (double)(AlongX) : AlongY;
        if (!(Smallest < AlongZ))
            Smallest = AlongZ;
        return Smallest * 0.5;
    }

    case Universe::ZoneShapeCylinder:
    case Universe::ZoneShapeRing:
    {
        Vector const Local = EngineTransposeTransform(Orientation, Direction);
        double const HalfH = (double)((Shape == Universe::ZoneShapeCylinder) ? Size.y : Size.z) * 0.5;
        double const AbsY = fabs((double)Local.y);
        double const Cutoff = HalfH / sqrt((double)Size.x * Size.x + HalfH * HalfH);
        if (AbsY > Cutoff)
            return HalfH / AbsY;
        return Size.x / sqrt((double)Local.x * Local.x + (double)Local.z * Local.z);
    }

    default:
        ZoneTypeNotSupported(0x4be);
        return GetRadius();
    }
}

// LAB_0633a290.
Vector ZONE::GetSurfacePoint(Vector const& Point) const
{
    if (Shape == Universe::ZoneShapeBox)
    {
        FZoneFrame Frame = ZoneFrame(*this);
        Frame.Dim[0] = Size.x * 0.5f;
        Frame.Dim[1] = Size.y * 0.5f;
        Frame.Dim[2] = Size.z * 0.5f;
        Vector const Delta = Vec3Sub(Point, Frame.Xform.Translation);
        Vector const Local = MathTransposeTransform(Frame.Xform.Rotation, Delta);
        Vector Clamped;
        ClampToBoxSurface(Frame, Local, Clamped);
        return EngineTransformXform(Frame, Clamped);
    }

    if (Shape == Universe::ZoneShapeRing)
    {
        // The nearest point on the ring's middle circle plus the tube direction scaled to the
        // surface.
        Vector const Delta = Vec3Sub(Point, Pos);
        Vector const Local = EngineTransposeTransform(Orientation, Delta);
        Vector Rim = MakeVector(Local.x, 0.0f, Local.z);
        float const MidRadius = (float)(((double)Size.y + Size.x) * 0.5);
        double const Scale = MidRadius / VecLength(Rim);
        Rim = MakeVector((float)(Rim.x * Scale), (float)(0.0f * Scale),
                         (float)(Rim.z * Scale));
        Vector Tube = Vec3Sub(Local, Rim);
        double const TubeLength = VecLength(Tube);
        if (!(TubeLength < 1.0e-4f))
        {
            double const Inv = 1.0 / TubeLength;
            Tube = MakeVector((float)(Tube.x * Inv), (float)(Tube.y * Inv),
                              (float)(Inv * Tube.z));
        }
        double const Surface = RingSurfaceScale(Size, Tube);
        Vector const Offset = MakeVector((float)(Tube.x * Surface), (float)(Tube.y * Surface),
                                         (float)(Tube.z * Surface));
        Vector const LocalSurface = Vec3Add(Rim, Offset);
        Vector const World = EngineTransformMatrix(Orientation, LocalSurface);
        return Vec3Add(Pos, World);
    }

    // Every other shape: the centre when the point is within 1e-4f of it.
    Vector Delta = MakeVector(Point.x - Pos.x, Point.y - Pos.y, Point.z - Pos.z);
    double const Length = VecLength(Delta);
    if (Length < 1.0e-4f)
        return Pos;
    double const Inv = 1.0 / Length;
    Delta = MakeVector((float)(Delta.x * Inv), (float)(Delta.y * Inv),
                       (float)(Delta.z * Inv));
    float const Radius = (float)GetRadiusAlong(Delta);
    Vector const Offset = Vec3Scale(Delta, Radius);
    return MakeVector(Offset.x + Pos.x, Offset.y + Pos.y, Offset.z + Pos.z);
}

// LAB_0633a6e0. The small-radius tail (LAB_0633aa25) returns a local zeroed at entry, not the
// float length: 0.0.
double ZONE::ClassifyPoint(Vector const& Point) const
{
    if (Shape == Universe::ZoneShapeBox)
        return ClassifyBox(Point);

    float LengthF = 0.0f;
    double Radius = 0.0;
    if (Shape == Universe::ZoneShapeRing)
    {
        // The offset from the ring's middle circle and the surface scale along it.
        Vector const Delta = Vec3Sub(Point, Pos);
        Vector const Local = EngineTransposeTransform(Orientation, Delta);
        double const MidRadius = ((double)Size.y + Size.x) * 0.5;
        double const Scale = MidRadius / sqrt((double)Local.z * Local.z +
                                              (double)Local.x * Local.x);
        float const RimX = (float)(Scale * Local.x);
        float const RimY = (float)(0.0f * Scale);
        double const RimZ = Local.z * Scale;
        Vector Tube = MakeVector(Local.x - RimX, Local.y - RimY,
                                 (float)((double)Local.z - RimZ));
        // Retail sums the length twice (same value): once stored as float, once kept for the
        // test.
        double const TubeLength = sqrt(((double)(Tube.y) * Tube.y + (double)(Tube.z) * Tube.z) +
                                       (double)(Tube.x) * Tube.x);
        LengthF = (float)(TubeLength);
        if (!(TubeLength < 1.0e-4f))
            VecScaleInPlace(Tube, (float)(1.0 / TubeLength));
        Radius = RingSurfaceScale(Size, Tube);
    }
    else
    {
        Vector Delta = Vec3Sub(Point, Pos);
        double const Length = sqrt(((double)(Delta.y) * Delta.y + (double)(Delta.z) * Delta.z) +
                                   (double)(Delta.x) * Delta.x);
        LengthF = (float)Length;
        if (Length < 1.0e-4f)
            return 0.0;
        double const Inv = 1.0 / LengthF;
        Delta = MakeVector((float)(Delta.x * Inv), (float)(Delta.y * Inv),
                           (float)(Delta.z * Inv));
        Radius = GetRadiusAlong(Delta);
    }

    if (!(Radius > 1.0e-4f))
        return 0.0;
    return LengthF / Radius;
}

// FUN_0633a917 (a tail of slot +0x48 for the box): the squared distance to the surface
// (negative inside) as a float, then (v + r^2) / r^2 with r = vt+0x30.
double ZONE::ClassifyBox(Vector const& Point) const
{
    FZoneFrame Frame = ZoneFrame(*this);
    Frame.Dim[0] = Size.x * 0.5f;
    Frame.Dim[1] = Size.y * 0.5f;
    Frame.Dim[2] = Size.z * 0.5f;
    Vector const Delta = Vec3Sub(Point, Frame.Xform.Translation);
    Vector const Local = MathTransposeTransform(Frame.Xform.Rotation, Delta);
    Vector Clamped;
    bool const bOutside = ClampToBoxSurface(Frame, Local, Clamped);
    Vector const Diff = Vec3Sub(Local, Clamped);
    double Value = ((double)Diff.y * Diff.y + (double)Diff.z * Diff.z) +
                   (double)Diff.x * Diff.x;
    if (!bOutside)
        Value = -Value;
    float const ValueF = (float)(Value);
    double const Radius = GetRadius();
    double const RadiusSq = Radius * Radius;
    return (ValueF + RadiusSq) / RadiusSq;
}

// LAB_0633aa40.
bool ZONE::Intersect(Vector const& Start, Vector const& End, Vector& OutHit) const
{
    FZoneSegment Segment;
    Segment.Start = Start;
    Segment.End = End;

    FZoneFrame Frame = ZoneFrame(*this);
    switch (Shape)
    {
    case Universe::ZoneShapeEllipsoid:
        Frame.Dim[0] = Size.x;
        Frame.Dim[1] = Size.y;
        Frame.Dim[2] = Size.z;
        return ClipSegmentEllipsoid(Frame, Segment, OutHit);

    case Universe::ZoneShapeBox:
        Frame.Dim[0] = Size.x;
        Frame.Dim[1] = Size.y;
        Frame.Dim[2] = Size.z;
        return ClipSegmentBox(Frame, Segment, OutHit);

    case Universe::ZoneShapeCylinder:
        // The third dimension is left as it was; the cylinder clip does not read it.
        Frame.Dim[0] = Size.x;
        Frame.Dim[1] = Size.y;
        return ClipSegmentCylinder(Frame, Segment, OutHit);

    case Universe::ZoneShapeRing:
        Frame.Dim[0] = Size.x;
        Frame.Dim[1] = Size.y;
        Frame.Dim[2] = Size.z;
        return ClipSegmentRing(Frame, Segment, OutHit);

    case Universe::ZoneShapeSphere:
        break;

    default:
        // Reported, then treated as the sphere case.
        ZoneTypeNotSupported(0x55a);
        break;
    }

    FZoneSphere Sphere;
    Sphere.Radius = GetRadius();
    Sphere.Center = Pos;
    return ClipSegmentSphere(Sphere, Segment, OutHit);
}

// LAB_0633ac20 [+0x54]
float ZONE::GetEdgeFraction() const
{
    return EdgeFraction;
}

// LAB_0633ad10: +0x58 is computed once and cached.
bool ZONE::HasPhysicalEffect() const
{
    if (PhysicalEffect < 0)
    {
        if (DragModifier < 1.0f || Interference > 0.0f || Damage > 0.0f)
            PhysicalEffect = 1;
        else
        {
            PhysicalEffect = 0;
            return false;
        }
    }
    return PhysicalEffect != 0;
}

// 0633ad70 (ICF with Archetype::Asteroid::get_detect_radius) [+0x5c]
float ZONE::GetDragModifier() const
{
    return DragModifier;
}

// 0633ad80 (ICF with Archetype::Asteroid::get_offset_dist) [+0x60]
float ZONE::GetDamage() const
{
    return Damage;
}

// 0633ad90 (ICF with Archetype::Asteroid::get_recharge_time) [+0x64]
float ZONE::GetInterference() const
{
    return Interference;
}

// LAB_0633add0
int ZONE::GetPopulationCount() const
{
    if (Population.Items.data() == nullptr)
        return 0;
    return (int)Population.Items.size();
}

// FUN_0633adf0
bool ZONE::GetPopulationEntry(int Index, unsigned& OutId, float& OutWeight) const
{
    if (Index < 0)
        return false;
    if (Population.Items.data() == nullptr)
        return false;
    if ((unsigned)Index >= Population.Items.size())
        return false;
    OutId = Population.Items[Index].first;
    OutWeight = Population.Items[Index].second;
    return true;
}

// LAB_0633ae40 [+0x8c]
weighted_vector<unsigned int> const& ZONE::GetPopulation() const
{
    return Population;
}

// LAB_0633ae50 [+0x88]
bool ZONE::HasPathLabel() const
{
    return bPathLabel;
}

// LAB_0633ada0 [+0x6c]
ID_String ZONE::GetMusic() const
{
    ID_String Result;
    Result.Id = MusicId;
    return Result;
}

// LAB_0633adb0 [+0x70 / +0x74]
bool ZONE::GetSpacedust(char const*& OutSpacedust, int& OutMaxParticles) const
{
    OutSpacedust = Spacedust;
    OutMaxParticles = SpacedustMaxParticles;
    return ((PropertyFlags >> 0x15) & 1) != 0;
}

// 06262dd0 (ICF with File::tell) [+0x84]
CmnAsteroid::LootableZoneEntry* ZONE::GetLootableInfo() const
{
    return OwnedLootEntry;
}

// LAB_0633ae60 [+0x9c]
unsigned char ZONE::GetVisit() const
{
    return Visit;
}

// LAB_0633ae80 [+0xa0]
int ZONE::GetName() const
{
    return IdsName;
}

// 0633ae90 [+0xa4]
int ZONE::GetIdsInfo() const
{
    return IdsInfo;
}

// FUN_0633aea0
void ZONE::SetLootableInfo(CmnAsteroid::LootableZoneEntry* LootEntry)
{
    if (OwnedLootEntry != nullptr)
    {
        free(OwnedLootEntry);
        OwnedLootEntry = nullptr;
    }
    OwnedLootEntry = LootEntry;
}

// FUN_0633ae70
void ZONE::SetVisit(unsigned char NewVisit)
{
    Visit = (unsigned char)(NewVisit | 0x20);
}
