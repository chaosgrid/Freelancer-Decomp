// FrustumCull and SphereCull, the culling of a zone against a view frustum or a sphere, with the
// plane, quaternion and ellipsoid helpers they use.
//
// Declared in common_misc.h (namespace Geometry). A non-ellipsoid zone is culled as its bounding
// sphere; an ellipsoid is tested against the frustum planes and the swept far cap.
//
// Retail: Common.dll, Common\Systems.cpp (0633c6d0 FrustumCull, 0633d770 SphereCull).

#include "Universe/common_zone_internal.h"

#include "x87_trig.h" // retail's inline FSIN / FCOS / FPTAN (CullQuatFromAxisAngle, FrustumCull)

namespace
{
    // ------------------------------------------------------------------------------------
    // Frustum / sphere culling: FrustumCull (0633c6d0), SphereCull (0633d770) and their
    // helpers 0633cb50 / 0633cc20 / 0633d040 / 0633d150 / 0633d1e0 / 0633d5d0 / 0633daa0 /
    // 0633dd10.
    // ------------------------------------------------------------------------------------

    float const kCullHalf = 0.5f;          // .rdata:0639c13c (float)
    float const kCullHalfPi = 1.5707964f;  // .rdata:0639f5d4 (float)
    float const kCullPi = 3.1415927f;      // .rdata:0639d208 (float)

    // .data:DAT_063edc78: the number of steps of FrustumCull's far-cap sweep, re-read on every
    // iteration.
    int GFrustumCapSteps = 5;

    // The plane FUN_0632f8b0 builds: unit normal, then the offset along it.
    struct FCullPlane
    {
        Vector Normal; // +0x00
        float D;       // +0x0c
    };

    // FUN_062e0480 / FUN_062e04a0 / FUN_062d3af0: column 0 / 1 / 2 of the frustum matrix.
    Vector FrustumColumn(Geometry::Frustum const& Frustum, int Column)
    {
        Matrix const& Rotation = Frustum.Xform.Rotation;
        return MakeVector(Rotation.E[0][Column], Rotation.E[1][Column], Rotation.E[2][Column]);
    }

    // FUN_062c5a70
    Vector VecNegate(Vector const& V)
    {
        return MakeVector(-V.x, -V.y, -V.z);
    }

    // FUN_0632f8b0 (thiscall). D is computed from the unrounded normalised components. No guard:
    // a zero normal gives inf * 0, as in retail.
    void CullPlaneSet(FCullPlane& Plane, Vector const& Point, Vector const& N)
    {
        Plane.Normal = N;
        double const Inverse = 1.0 / sqrt(((double)Plane.Normal.x * Plane.Normal.x +
                                           (double)(Plane.Normal.y) * Plane.Normal.y) +
                                          (double)(Plane.Normal.z) * Plane.Normal.z);
        double const NX = Inverse * Plane.Normal.x;
        Plane.Normal.x = (float)(NX);
        double const NY = Inverse * Plane.Normal.y;
        Plane.Normal.y = (float)(NY);
        double const NZ = Inverse * Plane.Normal.z;
        Plane.Normal.z = (float)(NZ);
        Plane.D = (float)((NZ * Point.z + NY * Point.y) + NX * Point.x);
    }

    // FUN_0633d150 (thiscall).
    void CullQuatFromAxisAngle(Quaternion& Quat, Vector const& Axis, float Angle)
    {
        double const Half = (double)(Angle) * kCullHalf;
        double const Length = sqrt(((double)(Axis.x) * Axis.x + (double)(Axis.y) * Axis.y) +
                                   (double)(Axis.z) * Axis.z);
        float const Scale = (float)(X87Sin(Half) / Length);
        Quat.w = X87CosF(Half);
        Quat.x = Scale * Axis.x;
        Quat.y = Scale * Axis.y;
        Quat.z = Scale * Axis.z;
    }

    // FUN_0633d040 (cdecl, Out / Quat / V): V rotated by Quat,
    //   Out = (2W^2 - 1) V + 2 (q . V) q - 2W (V x q)
    // with retail's float stores: (V x q).z, 2W, the x term of 2W (V x q), the y and z terms
    // of 2 (q . V) q, the three (2W^2 - 1) V products and the z sum are floats; the rest stays
    // on the stack.
    Vector CullQuatRotate(Quaternion const& Quat, Vector const& V)
    {
        double const CrossX = (double)Quat.z * V.y - (double)V.z * Quat.y;
        double const CrossY = (double)V.z * Quat.x - (double)Quat.z * V.x;
        float const CrossZ = (float)((double)V.x * Quat.y - (double)Quat.x * V.y);
        float const TwoW = (float)((double)Quat.w + Quat.w);
        float const SpinX = (float)(CrossX * TwoW);
        double const SpinY = CrossY * TwoW;
        double const SpinZ = (double)(CrossZ) * TwoW;

        double const TwoDot = (((double)Quat.z * V.z + (double)Quat.y * V.y) +
                               (double)Quat.x * V.x) * 2.0;
        double const AlongX = TwoDot * Quat.x;
        float const AlongY = (float)(TwoDot * Quat.y);
        float const AlongZ = (float)(TwoDot * Quat.z);

        double const Cos2 = ((double)Quat.w * Quat.w) * 2.0 - 1.0;
        float const KeepX = (float)(Cos2 * V.x);
        float const KeepY = (float)(Cos2 * V.y);
        float const KeepZ = (float)(Cos2 * V.z);

        double const SumX = (double)(KeepX) + AlongX;
        double const SumY = (double)(KeepY) + AlongY;
        float const SumZ = (float)((double)(KeepZ) + AlongZ);

        return MakeVector((float)(SumX - SpinX), (float)(SumY - SpinY),
                          (float)((double)(SumZ) - SpinZ));
    }

    // FUN_0633d5d0 (cdecl): FUN_0633d150 and FUN_0633d040 in one body but with its own float
    // stores -- each term vector is rounded to float, and the dot is summed x, y, z
    // (FUN_0633d040 sums z, y, x).
    Vector CullRotateAboutAxis(Vector const& V, Vector const& Axis, float Angle)
    {
        Quaternion Quat;
        CullQuatFromAxisAngle(Quat, Axis, Angle);

        double const CrossX = (double)Quat.z * V.y - (double)Quat.y * V.z;
        double const CrossY = (double)Quat.x * V.z - (double)Quat.z * V.x;
        double const CrossZ = (double)Quat.y * V.x - (double)Quat.x * V.y;
        float const TwoW = (float)((double)Quat.w + Quat.w);
        Vector const Spin = MakeVector((float)(CrossX * TwoW), (float)(CrossY * TwoW),
                                       (float)(CrossZ * TwoW));

        double const TwoDot = (((double)Quat.x * V.x + (double)Quat.y * V.y) +
                               (double)Quat.z * V.z) * 2.0;
        Vector const Along = MakeVector((float)(TwoDot * Quat.x), (float)(Quat.y * TwoDot),
                                        (float)(Quat.z * TwoDot));

        double const Cos2 = ((double)Quat.w * Quat.w) * 2.0 - 1.0;
        Vector const Keep = MakeVector((float)(Cos2 * V.x), (float)(Cos2 * V.y),
                                       (float)(Cos2 * V.z));

        double const SumX = (double)(Along.x) + Keep.x;
        double const SumY = (double)(Along.y) + Keep.y;
        float const SumZ = (float)((double)(Along.z) + Keep.z);

        return MakeVector((float)(SumX - Spin.x), (float)(SumY - Spin.y),
                          (float)((double)(SumZ) - Spin.z));
    }

    // FUN_0633cc20 (thiscall on the frustum): side Index of the frustum as a plane. 0 near,
    // 1 far, 2 / 3 the sides turned about column 1 by AngleX, 4 / 5 about column 0 by AngleY;
    // above 5 the point and normal are zero.
    FCullPlane FrustumPlane(Geometry::Frustum const& Frustum, unsigned Index)
    {
        Vector const& Apex = Frustum.Xform.Translation;
        Vector Point;
        Vector Normal;
        switch (Index)
        {
        case 0:
            Point = Apex;
            Normal = VecNegate(FrustumColumn(Frustum, 2));
            break;
        case 1:
        {
            Vector const Forward = FrustumColumn(Frustum, 2);
            Point = Vec3Sub(Apex, Vec3Scale(Forward, Frustum.Distance));
            Normal = FrustumColumn(Frustum, 2);
            break;
        }
        case 2:
        case 3:
        case 4:
        case 5:
        {
            Point = Apex;
            bool const bHorizontal = (Index == 2 || Index == 3);
            Vector const Axis = FrustumColumn(Frustum, bHorizontal ? 1 : 0);
            Vector const Back = VecNegate(FrustumColumn(Frustum, 2));
            double const HalfAngle = (double)(bHorizontal ? Frustum.AngleX : Frustum.AngleY) * kCullHalf;
            float const Angle = (Index == 2 || Index == 4)
                ? (float)(HalfAngle - kCullHalfPi)
                : (float)(kCullHalfPi - HalfAngle);
            Quaternion Quat;
            CullQuatFromAxisAngle(Quat, Axis, Angle);
            Normal = CullQuatRotate(Quat, Back);
            break;
        }
        default:
            Point = MakeVector(0.0f, 0.0f, 0.0f);
            Normal = Point;
            break;
        }

        FCullPlane Plane;
        CullPlaneSet(Plane, Point, Normal);
        return Plane;
    }

    // The result of EllipsoidPlaneSide, and the side a sphere is classified on in
    // FrustumCullsSphere.
    enum EPlaneSide
    {
        kPlaneSideStraddle = 0,
        kPlaneSideFront = 1,
        kPlaneSideBehind = 2,
    };
    // FUN_0633cb50 (thiscall on the ellipsoid): which side of Plane the ellipsoid lies -- 0 when
    // it straddles (or unordered), 2 behind, 1 in front. The transpose is built with
    // FUN_06284f70.
    int EllipsoidPlaneSide(FZoneEllipsoid const& Ellipsoid, FCullPlane const& Plane)
    {
        Matrix Transposed;
        for (int Row = 0; Row < 3; ++Row)
        {
            for (int Column = 0; Column < 3; ++Column)
                Transposed.E[Row][Column] = Ellipsoid.Scaled.E[Column][Row];
        }
        Vector const Spread = EngineTransformMatrix(Transposed, Plane.Normal);

        double const Dist = (((double)(Ellipsoid.Pos.y) * Plane.Normal.y +
                              (double)(Ellipsoid.Pos.z) * Plane.Normal.z) +
                             (double)Plane.Normal.x * Ellipsoid.Pos.x) - Plane.D;
        double const Extent = ((double)(Spread.z) * Plane.Normal.z +
                               (double)(Spread.x) * Plane.Normal.x) +
                              (double)(Spread.y) * Plane.Normal.y;
        if (!(Extent <= Dist * Dist))
            return kPlaneSideStraddle;
        if (Dist < 0.0f)
            return kPlaneSideBehind;
        return kPlaneSideFront;
    }

    // FUN_0633d1e0 (cdecl): true when the sphere lies wholly on the outer side of one of the six
    // sides. The sides are built as FUN_0633cc20 builds them, except that cases 2 / 3 / 5 turn
    // the normal with FUN_0633d5d0 (case 4 keeps FUN_0633d150 + FUN_0633d040). Retail keeps the
    // six results in a local array nobody reads.
    bool FrustumCullsSphere(Geometry::Frustum const& Frustum, FZoneSphere const& Sphere)
    {
        Vector const& Apex = Frustum.Xform.Translation;
        for (unsigned Index = 0; Index < 6; ++Index)
        {
            Vector Point;
            Vector Normal;
            switch (Index)
            {
            case 0:
                Point = Apex;
                Normal = VecNegate(FrustumColumn(Frustum, 2));
                break;
            case 1:
                Point = Vec3Sub(Apex, Vec3Scale(FrustumColumn(Frustum, 2), Frustum.Distance));
                Normal = FrustumColumn(Frustum, 2);
                break;
            case 2:
                Point = Apex;
                Normal = CullRotateAboutAxis(VecNegate(FrustumColumn(Frustum, 2)), FrustumColumn(Frustum, 1),
                                             (float)((double)Frustum.AngleX * kCullHalf - kCullHalfPi));
                break;
            case 3:
                Point = Apex;
                Normal = CullRotateAboutAxis(VecNegate(FrustumColumn(Frustum, 2)), FrustumColumn(Frustum, 1),
                                             (float)(kCullHalfPi - (double)Frustum.AngleX * kCullHalf));
                break;
            case 4:
            {
                Point = Apex;
                Quaternion Quat;
                CullQuatFromAxisAngle(Quat, FrustumColumn(Frustum, 0),
                                      (float)((double)Frustum.AngleY * kCullHalf - kCullHalfPi));
                Normal = CullQuatRotate(Quat, VecNegate(FrustumColumn(Frustum, 2)));
                break;
            }
            case 5:
                Point = Apex;
                Normal = CullRotateAboutAxis(VecNegate(FrustumColumn(Frustum, 2)), FrustumColumn(Frustum, 0),
                                             (float)(kCullHalfPi - (double)Frustum.AngleY * kCullHalf));
                break;
            default:
                Point = MakeVector(0.0f, 0.0f, 0.0f);
                Normal = Point;
                break;
            }

            FCullPlane Plane;
            CullPlaneSet(Plane, Point, Normal);

            double const Dist = (((double)Plane.Normal.x * Sphere.Center.x +
                                  (double)(Plane.Normal.z) * Sphere.Center.z) +
                                 (double)(Plane.Normal.y) * Sphere.Center.y) - Plane.D;
            double const Radius = Sphere.Radius;
            int Side = kPlaneSideStraddle;
            if (Dist > Radius)
                Side = kPlaneSideFront;
            else if (Dist < -Radius)
                Side = kPlaneSideBehind;
            if (Side == kPlaneSideBehind)
                return true;
        }
        return false;
    }

    // FUN_0633daa0 (thiscall on a frame whose Dim holds half extents): signed squared distance
    // from Point to the box surface, negative inside. Inside on all three axes, the axis with
    // the largest excess is snapped to the surface. The z coordinate stays on the stack.
    double BoxSignedDistanceSq(FZoneFrame const& Frame, Vector const& Point)
    {
        Vector const Delta = MakeVector(Point.x - Frame.Xform.Translation.x, Point.y - Frame.Xform.Translation.y, Point.z - Frame.Xform.Translation.z);
        Vector const Local = EngineTransposeTransform(Frame.Xform.Rotation, Delta);

        bool bOutside = false;
        float ClosestX = Local.x;
        float ClosestY = Local.y;
        double ClosestZ = Local.z;

        double const RawX = fabs((double)Local.x) - Frame.Dim[0];
        float const ExcessX = (float)(RawX);
        if (RawX >= 0.0)
        {
            ClosestX = (float)(copysign((double)(Frame.Dim[0]), (double)Local.x));
            bOutside = true;
        }

        double const RawY = fabs((double)Local.y) - Frame.Dim[1];
        float const ExcessY = (float)(RawY);
        if (RawY >= 0.0)
        {
            ClosestY = (float)(copysign((double)(Frame.Dim[1]), (double)Local.y));
            bOutside = true;
        }

        double const RawZ = fabs((double)Local.z) - Frame.Dim[2];
        float const ExcessZ = (float)(RawZ);
        if (RawZ >= 0.0)
        {
            ClosestZ = copysign((double)Frame.Dim[2], (double)Local.z);
            bOutside = true;
        }
        else if (!bOutside)
        {
            if (ExcessX >= ExcessY)
            {
                if (ExcessX >= ExcessZ)
                    ClosestX = (float)(copysign((double)(Frame.Dim[0]), (double)Local.x));
                else
                    ClosestZ = copysign((double)Frame.Dim[2], (double)Local.z);
            }
            else
            {
                if (ExcessY >= ExcessZ)
                    ClosestY = (float)(copysign((double)(Frame.Dim[1]), (double)Local.y));
                else
                    ClosestZ = copysign((double)Frame.Dim[2], (double)Local.z);
            }
        }

        float const DX = (float)((double)Local.x - ClosestX);
        float const DY = (float)((double)Local.y - ClosestY);
        double const DZ = (double)Local.z - ClosestZ;
        double Value = ((DZ * DZ) + (double)(DY) * DY) + (double)(DX) * DX;
        if (!bOutside)
            Value = -Value;
        return Value;
    }

    // FUN_0633dd10 (thiscall on the ellipsoid): Point's distance outside the surface. dy is
    // rounded to float, dx / dz are not. Within 1e-4 of the centre the result is -(smallest
    // radius).
    double EllipsoidSignedDistance(FZoneEllipsoid const& Ellipsoid, Vector const& Point)
    {
        double const DX = (double)(Point.x) - Ellipsoid.Pos.x;
        float const DY = (float)((double)(Point.y) - Ellipsoid.Pos.y);
        double const DZ = (double)(Point.z) - Ellipsoid.Pos.z;
        double const Length = sqrt((DX * DX + DZ * DZ) + (double)(DY) * DY);
        float const LengthF = (float)Length;
        if (Length < 1.0e-4)
            return -EllipsoidMinRadius(Ellipsoid);

        double const Inverse = 1.0 / LengthF;
        Vector const Dir = MakeVector((float)(DX * Inverse), (float)(DY * Inverse),
                                      (float)(DZ * Inverse));
        Vector const Local = EngineTransposeTransform(Ellipsoid.Orientation, Dir);
        return LengthF - EllipsoidRadiusAlong(Ellipsoid, Local);
    }

    // The ellipsoid FrustumCull and SphereCull build from a zone.
    FZoneEllipsoid CullEllipsoid(Universe::IZone const& Zone)
    {
        FZoneEllipsoid Ellipsoid;
        Vector const Size = Zone.GetSize();
        Transform const& Xform = Zone.GetTransform();
        Ellipsoid.Orientation = Xform.Rotation;
        Ellipsoid.Pos = Xform.Translation;
        EllipsoidSetRadii(Ellipsoid, Size);
        return Ellipsoid;
    }

    // One step of FrustumCull's far-cap sweep: true when the ellipsoid lies in front of the
    // step's plane.
    bool CapStepCulls(FZoneEllipsoid const& Ellipsoid, Vector const& Center, float Sweep, int Step, bool bHorizontal)
    {
        double const Angle = ((double)(Step) * Sweep) / GFrustumCapSteps;
        // One rounding each (negation is exact).
        float const Sin = X87SinF(Angle);
        float const NegCos = -X87CosF(Angle);
        Vector const Dir = bHorizontal ? MakeVector(Sin, 0.0f, NegCos) : MakeVector(0.0f, Sin, NegCos);
        FCullPlane Plane;
        CullPlaneSet(Plane, Center, Dir);
        return EllipsoidPlaneSide(Ellipsoid, Plane) == kPlaneSideFront;
    }
}

// .text:0633c6d0: true when the zone lies outside the frustum. A non-ellipsoid is culled as its
// bounding sphere (FUN_0633d1e0). An ellipsoid behind any side culls; otherwise, unless it
// straddles the far side, it stays. When exactly one of the left / right sides straddles,
// planes turned step by step around the far edge on that side are tried; the same for top /
// bottom afterwards.
bool __cdecl FrustumCull(Geometry::Frustum const& Frustum, Universe::IZone const* Zone)
{
    if (Zone == nullptr)
        return false;

    if (Zone->GetShape() != Universe::ZoneShapeEllipsoid)
    {
        FZoneSphere Sphere;
        float const Radius = Zone->GetRadius();
        Sphere.Center = Zone->GetPos();
        Sphere.Radius = Radius;
        return FrustumCullsSphere(Frustum, Sphere);
    }

    FZoneEllipsoid const Ellipsoid = CullEllipsoid(*Zone);

    int Sides[6];
    for (unsigned Index = 0; Index < 6; ++Index)
    {
        FCullPlane const Plane = FrustumPlane(Frustum, Index);
        Sides[Index] = EllipsoidPlaneSide(Ellipsoid, Plane);
        if (Sides[Index] == kPlaneSideBehind)
            return true;
    }
    if (Sides[1] != kPlaneSideStraddle)
        return false;

    // Bit 0..3 = side 2..5 straddles.
    unsigned const Straddle = (Sides[2] == kPlaneSideStraddle ? 1u : 0u) |
                              (Sides[3] == kPlaneSideStraddle ? 2u : 0u) |
                              (Sides[4] == kPlaneSideStraddle ? 4u : 0u) |
                              (Sides[5] == kPlaneSideStraddle ? 8u : 0u);
    float const Distance = Frustum.Distance;
    Vector const Back = VecNegate(FrustumColumn(Frustum, 2));

    unsigned const Horizontal = Straddle & 3u;
    if (Horizontal == 1u || Horizontal == 2u)
    {
        float const Spread = (float)(X87Tan((double)Frustum.AngleX * 0.5) * Distance);
        Vector const Right = FrustumColumn(Frustum, 0);
        Vector Center = Vec3Add(Frustum.Xform.Translation, Vec3Scale(Back, Distance));
        float Sweep;
        if ((Straddle & 1u) != 0)
        {
            Vector const Shift = Vec3Scale(Right, -Spread);
            Center = MakeVector(Shift.x + Center.x, Shift.y + Center.y, Shift.z + Center.z);
            Sweep = (float)(((double)Frustum.AngleX + kCullPi) * -0.5);
        }
        else
        {
            Vector const Shift = Vec3Scale(Right, Spread);
            Center = MakeVector(Shift.x + Center.x, Shift.y + Center.y, Shift.z + Center.z);
            Sweep = (float)(((double)Frustum.AngleX + kCullPi) * 0.5);
        }
        for (int Step = 1; Step < GFrustumCapSteps; ++Step)
        {
            if (CapStepCulls(Ellipsoid, Center, Sweep, Step, true))
                return true;
        }
    }

    unsigned const Vertical = Straddle & 0xcu;
    if (Vertical == 4u || Vertical == 8u)
    {
        float const Spread = (float)(X87Tan((double)Frustum.AngleY * 0.5) * Distance);
        Vector const Up = FrustumColumn(Frustum, 1);
        Vector Center = Vec3Add(Frustum.Xform.Translation, Vec3Scale(Back, Distance));
        float Sweep;
        if ((Straddle & 4u) != 0)
        {
            Vector const Shift = Vec3Scale(Up, Spread);
            Center = MakeVector(Shift.x + Center.x, Shift.y + Center.y, Shift.z + Center.z);
            Sweep = (float)(((double)Frustum.AngleY + kCullPi) * 0.5);
        }
        else
        {
            Vector const Shift = Vec3Scale(Up, -Spread);
            Center = MakeVector(Shift.x + Center.x, Shift.y + Center.y, Shift.z + Center.z);
            Sweep = (float)(((double)Frustum.AngleY + kCullPi) * -0.5);
        }
        for (int Step = 1; Step < GFrustumCapSteps; ++Step)
        {
            if (CapStepCulls(Ellipsoid, Center, Sweep, Step, false))
                return true;
        }
    }
    return false;
}

// .text:0633d770: true when the sphere does not reach the zone. The shape is asked again before
// each test, as retail does.
bool __cdecl SphereCull(Geometry::Sphere const& Sphere, Universe::IZone const* Zone)
{
    if (Zone == nullptr)
        return false;

    double const Radius = Sphere.Radius;
    if (Zone->GetShape() == Universe::ZoneShapeEllipsoid)
    {
        FZoneEllipsoid const Ellipsoid = CullEllipsoid(*Zone);
        return !(EllipsoidSignedDistance(Ellipsoid, Sphere.Center) < Radius);
    }

    if (Zone->GetShape() == Universe::ZoneShapeBox)
    {
        Vector const Size = Zone->GetSize();
        Vector const Half = MakeVector(Size.x * kCullHalf, Size.y * kCullHalf, Size.z * kCullHalf);
        Transform const& Xform = Zone->GetTransform();
        FZoneFrame Frame;
        Frame.Xform.Rotation = Xform.Rotation;
        Frame.Xform.Translation = Xform.Translation;
        Frame.Dim[0] = Half.x;
        Frame.Dim[1] = Half.y;
        Frame.Dim[2] = Half.z;
        return !(BoxSignedDistanceSq(Frame, Sphere.Center) < Radius * Radius);
    }

    if (Zone->GetShape() == Universe::ZoneShapeCylinder)
    {
        // Measured as a box of half extents {Size.x, Size.y * 0.5, Size.x}; GetSize is called
        // three times, as retail does.
        float const DimX = Zone->GetSize().x;
        float const DimZ = Zone->GetSize().x;
        float const DimY = (float)((double)(Zone->GetSize().y) * 0.5);
        Transform const& Xform = Zone->GetTransform();
        FZoneFrame Frame;
        Frame.Xform.Rotation = Xform.Rotation;
        Frame.Xform.Translation = Xform.Translation;
        Frame.Dim[0] = DimX;
        Frame.Dim[1] = DimY;
        Frame.Dim[2] = DimZ;
        Vector const Delta = Vec3Sub(Sphere.Center, Frame.Xform.Translation);
        Vector const Local = MathTransposeTransform(Frame.Xform.Rotation, Delta);
        Vector Clamped;
        bool const bOutside = ClampToBoxSurface(Frame, Local, Clamped);
        Vector const Diff = Vec3Sub(Local, Clamped);
        double Value = VecLengthSq(Diff);
        if (!bOutside)
            Value = -Value;
        return !(Value < Radius * Radius);
    }

    // Every other shape: the zone's bounding sphere.
    float const ZoneRadius = Zone->GetRadius();
    Vector const ZonePos = Zone->GetPos();
    double const DX = (double)(Sphere.Center.x) - ZonePos.x;
    double const DY = (double)(Sphere.Center.y) - ZonePos.y;
    double const DZ = (double)(Sphere.Center.z) - ZonePos.z;
    double const Reach = (double)(ZoneRadius) + Sphere.Radius;
    double const Sum = (DX * DX + DZ * DZ) + DY * DY;
    return !(Reach * Reach > Sum);
}
