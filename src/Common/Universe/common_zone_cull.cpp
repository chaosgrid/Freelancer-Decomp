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

    float const CULL_HALF = 0.5f;          // .rdata:0639c13c (float)
    float const CULL_HALF_PI = 1.5707964f;  // .rdata:0639f5d4 (float)
    float const CULL_PI = 3.1415927f;      // .rdata:0639d208 (float)

    // .data:DAT_063edc78: the number of steps of FrustumCull's far-cap sweep, re-read on every
    // iteration.
    int g_FrustumCapSteps = 5;

    // The plane FUN_0632f8b0 builds: unit normal, then the offset along it.
    struct CullPlane
    {
        Vector normal; // +0x00
        float d;       // +0x0c
    };

    // FUN_062e0480 / FUN_062e04a0 / FUN_062d3af0: column 0 / 1 / 2 of the frustum matrix.
    Vector FrustumColumn(Geometry::Frustum const& frustum, int column)
    {
        Matrix const& rotation = frustum.xform.rotation;
        return MakeVector(rotation.e[0][column], rotation.e[1][column], rotation.e[2][column]);
    }

    // FUN_062c5a70
    Vector VecNegate(Vector const& v)
    {
        return MakeVector(-v.x, -v.y, -v.z);
    }

    // FUN_0632f8b0 (thiscall). D is computed from the unrounded normalised components. No guard:
    // a zero normal gives inf * 0, as in retail.
    void CullPlaneSet(CullPlane& plane, Vector const& point, Vector const& n)
    {
        plane.normal = n;
        double const inverse = 1.0 / sqrt(((double)plane.normal.x * plane.normal.x +
                                           (double)(plane.normal.y) * plane.normal.y) +
                                          (double)(plane.normal.z) * plane.normal.z);
        double const NX = inverse * plane.normal.x;
        plane.normal.x = (float)(NX);
        double const NY = inverse * plane.normal.y;
        plane.normal.y = (float)(NY);
        double const NZ = inverse * plane.normal.z;
        plane.normal.z = (float)(NZ);
        plane.d = (float)((NZ * point.z + NY * point.y) + NX * point.x);
    }

    // FUN_0633d150 (thiscall).
    void CullQuatFromAxisAngle(Quaternion& quat, Vector const& axis, float angle)
    {
        double const half = (double)(angle) * CULL_HALF;
        double const length = sqrt(((double)(axis.x) * axis.x + (double)(axis.y) * axis.y) +
                                   (double)(axis.z) * axis.z);
        float const scale = (float)(X87Sin(half) / length);
        quat.w = X87CosF(half);
        quat.x = scale * axis.x;
        quat.y = scale * axis.y;
        quat.z = scale * axis.z;
    }

    // FUN_0633d040 (cdecl, Out / Quat / V): V rotated by Quat,
    //   Out = (2W^2 - 1) V + 2 (q . V) q - 2W (V x q)
    // with retail's float stores: (V x q).z, 2W, the x term of 2W (V x q), the y and z terms
    // of 2 (q . V) q, the three (2W^2 - 1) V products and the z sum are floats; the rest stays
    // on the stack.
    Vector CullQuatRotate(Quaternion const& quat, Vector const& v)
    {
        double const crossX = (double)quat.z * v.y - (double)v.z * quat.y;
        double const crossY = (double)v.z * quat.x - (double)quat.z * v.x;
        float const crossZ = (float)((double)v.x * quat.y - (double)quat.x * v.y);
        float const twoW = (float)((double)quat.w + quat.w);
        float const spinX = (float)(crossX * twoW);
        double const spinY = crossY * twoW;
        double const spinZ = (double)(crossZ) * twoW;

        double const twoDot = (((double)quat.z * v.z + (double)quat.y * v.y) +
                               (double)quat.x * v.x) * 2.0;
        double const alongX = twoDot * quat.x;
        float const alongY = (float)(twoDot * quat.y);
        float const alongZ = (float)(twoDot * quat.z);

        double const cos2 = ((double)quat.w * quat.w) * 2.0 - 1.0;
        float const keepX = (float)(cos2 * v.x);
        float const keepY = (float)(cos2 * v.y);
        float const keepZ = (float)(cos2 * v.z);

        double const sumX = (double)(keepX) + alongX;
        double const sumY = (double)(keepY) + alongY;
        float const sumZ = (float)((double)(keepZ) + alongZ);

        return MakeVector((float)(sumX - spinX), (float)(sumY - spinY),
                          (float)((double)(sumZ) - spinZ));
    }

    // FUN_0633d5d0 (cdecl): FUN_0633d150 and FUN_0633d040 in one body but with its own float
    // stores -- each term vector is rounded to float, and the dot is summed x, y, z
    // (FUN_0633d040 sums z, y, x).
    Vector CullRotateAboutAxis(Vector const& v, Vector const& axis, float angle)
    {
        Quaternion quat;
        CullQuatFromAxisAngle(quat, axis, angle);

        double const crossX = (double)quat.z * v.y - (double)quat.y * v.z;
        double const crossY = (double)quat.x * v.z - (double)quat.z * v.x;
        double const crossZ = (double)quat.y * v.x - (double)quat.x * v.y;
        float const twoW = (float)((double)quat.w + quat.w);
        Vector const spin = MakeVector((float)(crossX * twoW), (float)(crossY * twoW),
                                       (float)(crossZ * twoW));

        double const twoDot = (((double)quat.x * v.x + (double)quat.y * v.y) +
                               (double)quat.z * v.z) * 2.0;
        Vector const along = MakeVector((float)(twoDot * quat.x), (float)(quat.y * twoDot),
                                        (float)(quat.z * twoDot));

        double const cos2 = ((double)quat.w * quat.w) * 2.0 - 1.0;
        Vector const keep = MakeVector((float)(cos2 * v.x), (float)(cos2 * v.y),
                                       (float)(cos2 * v.z));

        double const sumX = (double)(along.x) + keep.x;
        double const sumY = (double)(along.y) + keep.y;
        float const sumZ = (float)((double)(along.z) + keep.z);

        return MakeVector((float)(sumX - spin.x), (float)(sumY - spin.y),
                          (float)((double)(sumZ) - spin.z));
    }

    // FUN_0633cc20 (thiscall on the frustum): side Index of the frustum as a plane. 0 near,
    // 1 far, 2 / 3 the sides turned about column 1 by angleX, 4 / 5 about column 0 by angleY;
    // above 5 the point and normal are zero.
    CullPlane FrustumPlane(Geometry::Frustum const& frustum, unsigned index)
    {
        Vector const& apex = frustum.xform.translation;
        Vector point;
        Vector normal;
        switch (index)
        {
        case 0:
            point = apex;
            normal = VecNegate(FrustumColumn(frustum, 2));
            break;
        case 1:
        {
            Vector const forward = FrustumColumn(frustum, 2);
            point = Vec3Sub(apex, Vec3Scale(forward, frustum.distance));
            normal = FrustumColumn(frustum, 2);
            break;
        }
        case 2:
        case 3:
        case 4:
        case 5:
        {
            point = apex;
            bool const horizontal = (index == 2 || index == 3);
            Vector const axis = FrustumColumn(frustum, horizontal ? 1 : 0);
            Vector const back = VecNegate(FrustumColumn(frustum, 2));
            double const halfAngle = (double)(horizontal ? frustum.angleX : frustum.angleY) * CULL_HALF;
            float const angle = (index == 2 || index == 4)
                ? (float)(halfAngle - CULL_HALF_PI)
                : (float)(CULL_HALF_PI - halfAngle);
            Quaternion quat;
            CullQuatFromAxisAngle(quat, axis, angle);
            normal = CullQuatRotate(quat, back);
            break;
        }
        default:
            point = MakeVector(0.0f, 0.0f, 0.0f);
            normal = point;
            break;
        }

        CullPlane plane;
        CullPlaneSet(plane, point, normal);
        return plane;
    }

    // The result of EllipsoidPlaneSide, and the side a sphere is classified on in
    // FrustumCullsSphere.
    enum PlaneSide
    {
        PLANE_SIDE_STRADDLE = 0,
        PLANE_SIDE_FRONT = 1,
        PLANE_SIDE_BEHIND = 2,
    };
    // FUN_0633cb50 (thiscall on the ellipsoid): which side of Plane the ellipsoid lies -- 0 when
    // it straddles (or unordered), 2 behind, 1 in front. The transpose is built with
    // FUN_06284f70.
    int EllipsoidPlaneSide(ZoneEllipsoid const& ellipsoid, CullPlane const& plane)
    {
        Matrix transposed;
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
                transposed.e[row][column] = ellipsoid.scaled.e[column][row];
        }
        Vector const spread = EngineTransformMatrix(transposed, plane.normal);

        double const dist = (((double)(ellipsoid.pos.y) * plane.normal.y +
                              (double)(ellipsoid.pos.z) * plane.normal.z) +
                             (double)plane.normal.x * ellipsoid.pos.x) - plane.d;
        double const extent = ((double)(spread.z) * plane.normal.z +
                               (double)(spread.x) * plane.normal.x) +
                              (double)(spread.y) * plane.normal.y;
        if (!(extent <= dist * dist))
            return PLANE_SIDE_STRADDLE;
        if (dist < 0.0f)
            return PLANE_SIDE_BEHIND;
        return PLANE_SIDE_FRONT;
    }

    // FUN_0633d1e0 (cdecl): true when the sphere lies wholly on the outer side of one of the six
    // sides. The sides are built as FUN_0633cc20 builds them, except that cases 2 / 3 / 5 turn
    // the normal with FUN_0633d5d0 (case 4 keeps FUN_0633d150 + FUN_0633d040). Retail keeps the
    // six results in a local array nobody reads.
    bool FrustumCullsSphere(Geometry::Frustum const& frustum, ZoneSphere const& sphere)
    {
        Vector const& apex = frustum.xform.translation;
        for (unsigned index = 0; index < 6; ++index)
        {
            Vector point;
            Vector normal;
            switch (index)
            {
            case 0:
                point = apex;
                normal = VecNegate(FrustumColumn(frustum, 2));
                break;
            case 1:
                point = Vec3Sub(apex, Vec3Scale(FrustumColumn(frustum, 2), frustum.distance));
                normal = FrustumColumn(frustum, 2);
                break;
            case 2:
                point = apex;
                normal = CullRotateAboutAxis(VecNegate(FrustumColumn(frustum, 2)), FrustumColumn(frustum, 1),
                                             (float)((double)frustum.angleX * CULL_HALF - CULL_HALF_PI));
                break;
            case 3:
                point = apex;
                normal = CullRotateAboutAxis(VecNegate(FrustumColumn(frustum, 2)), FrustumColumn(frustum, 1),
                                             (float)(CULL_HALF_PI - (double)frustum.angleX * CULL_HALF));
                break;
            case 4:
            {
                point = apex;
                Quaternion quat;
                CullQuatFromAxisAngle(quat, FrustumColumn(frustum, 0),
                                      (float)((double)frustum.angleY * CULL_HALF - CULL_HALF_PI));
                normal = CullQuatRotate(quat, VecNegate(FrustumColumn(frustum, 2)));
                break;
            }
            case 5:
                point = apex;
                normal = CullRotateAboutAxis(VecNegate(FrustumColumn(frustum, 2)), FrustumColumn(frustum, 0),
                                             (float)(CULL_HALF_PI - (double)frustum.angleY * CULL_HALF));
                break;
            default:
                point = MakeVector(0.0f, 0.0f, 0.0f);
                normal = point;
                break;
            }

            CullPlane plane;
            CullPlaneSet(plane, point, normal);

            double const dist = (((double)plane.normal.x * sphere.center.x +
                                  (double)(plane.normal.z) * sphere.center.z) +
                                 (double)(plane.normal.y) * sphere.center.y) - plane.d;
            double const radius = sphere.radius;
            int side = PLANE_SIDE_STRADDLE;
            if (dist > radius)
                side = PLANE_SIDE_FRONT;
            else if (dist < -radius)
                side = PLANE_SIDE_BEHIND;
            if (side == PLANE_SIDE_BEHIND)
                return true;
        }
        return false;
    }

    // FUN_0633daa0 (thiscall on a frame whose Dim holds half extents): signed squared distance
    // from Point to the box surface, negative inside. Inside on all three axes, the axis with
    // the largest excess is snapped to the surface. The z coordinate stays on the stack.
    double BoxSignedDistanceSq(ZoneFrame const& frame, Vector const& point)
    {
        Vector const delta = MakeVector(point.x - frame.xform.translation.x, point.y - frame.xform.translation.y, point.z - frame.xform.translation.z);
        Vector const local = EngineTransposeTransform(frame.xform.rotation, delta);

        bool outside = false;
        float closestX = local.x;
        float closestY = local.y;
        double closestZ = local.z;

        double const rawX = fabs((double)local.x) - frame.dim[0];
        float const excessX = (float)(rawX);
        if (rawX >= 0.0)
        {
            closestX = (float)(copysign((double)(frame.dim[0]), (double)local.x));
            outside = true;
        }

        double const rawY = fabs((double)local.y) - frame.dim[1];
        float const excessY = (float)(rawY);
        if (rawY >= 0.0)
        {
            closestY = (float)(copysign((double)(frame.dim[1]), (double)local.y));
            outside = true;
        }

        double const rawZ = fabs((double)local.z) - frame.dim[2];
        float const excessZ = (float)(rawZ);
        if (rawZ >= 0.0)
        {
            closestZ = copysign((double)frame.dim[2], (double)local.z);
            outside = true;
        }
        else if (!outside)
        {
            if (excessX >= excessY)
            {
                if (excessX >= excessZ)
                    closestX = (float)(copysign((double)(frame.dim[0]), (double)local.x));
                else
                    closestZ = copysign((double)frame.dim[2], (double)local.z);
            }
            else
            {
                if (excessY >= excessZ)
                    closestY = (float)(copysign((double)(frame.dim[1]), (double)local.y));
                else
                    closestZ = copysign((double)frame.dim[2], (double)local.z);
            }
        }

        float const DX = (float)((double)local.x - closestX);
        float const DY = (float)((double)local.y - closestY);
        double const DZ = (double)local.z - closestZ;
        double value = ((DZ * DZ) + (double)(DY) * DY) + (double)(DX) * DX;
        if (!outside)
            value = -value;
        return value;
    }

    // FUN_0633dd10 (thiscall on the ellipsoid): Point's distance outside the surface. dy is
    // rounded to float, dx / dz are not. Within 1e-4 of the centre the result is -(smallest
    // radius).
    double EllipsoidSignedDistance(ZoneEllipsoid const& ellipsoid, Vector const& point)
    {
        double const DX = (double)(point.x) - ellipsoid.pos.x;
        float const DY = (float)((double)(point.y) - ellipsoid.pos.y);
        double const DZ = (double)(point.z) - ellipsoid.pos.z;
        double const length = sqrt((DX * DX + DZ * DZ) + (double)(DY) * DY);
        float const lengthF = (float)length;
        if (length < 1.0e-4)
            return -EllipsoidMinRadius(ellipsoid);

        double const inverse = 1.0 / lengthF;
        Vector const dir = MakeVector((float)(DX * inverse), (float)(DY * inverse),
                                      (float)(DZ * inverse));
        Vector const local = EngineTransposeTransform(ellipsoid.orientation, dir);
        return lengthF - EllipsoidRadiusAlong(ellipsoid, local);
    }

    // The ellipsoid FrustumCull and SphereCull build from a zone.
    ZoneEllipsoid CullEllipsoid(Universe::IZone const& zone)
    {
        ZoneEllipsoid ellipsoid;
        Vector const size = zone.GetSize();
        Transform const& xform = zone.GetTransform();
        ellipsoid.orientation = xform.rotation;
        ellipsoid.pos = xform.translation;
        EllipsoidSetRadii(ellipsoid, size);
        return ellipsoid;
    }

    // One step of FrustumCull's far-cap sweep: true when the ellipsoid lies in front of the
    // step's plane.
    bool CapStepCulls(ZoneEllipsoid const& ellipsoid, Vector const& center, float sweep, int step, bool horizontal)
    {
        double const angle = ((double)(step) * sweep) / g_FrustumCapSteps;
        // One rounding each (negation is exact).
        float const sin = X87SinF(angle);
        float const negCos = -X87CosF(angle);
        Vector const dir = horizontal ? MakeVector(sin, 0.0f, negCos) : MakeVector(0.0f, sin, negCos);
        CullPlane plane;
        CullPlaneSet(plane, center, dir);
        return EllipsoidPlaneSide(ellipsoid, plane) == PLANE_SIDE_FRONT;
    }
}

// .text:0633c6d0: true when the zone lies outside the frustum. A non-ellipsoid is culled as its
// bounding sphere (FUN_0633d1e0). An ellipsoid behind any side culls; otherwise, unless it
// straddles the far side, it stays. When exactly one of the left / right sides straddles,
// planes turned step by step around the far edge on that side are tried; the same for top /
// bottom afterwards.
bool __cdecl FrustumCull(Geometry::Frustum const& frustum, Universe::IZone const* zone)
{
    if (zone == nullptr)
        return false;

    if (zone->GetShape() != Universe::ZONE_SHAPE_ELLIPSOID)
    {
        ZoneSphere sphere;
        float const radius = zone->GetRadius();
        sphere.center = zone->GetPos();
        sphere.radius = radius;
        return FrustumCullsSphere(frustum, sphere);
    }

    ZoneEllipsoid const ellipsoid = CullEllipsoid(*zone);

    int sides[6];
    for (unsigned index = 0; index < 6; ++index)
    {
        CullPlane const plane = FrustumPlane(frustum, index);
        sides[index] = EllipsoidPlaneSide(ellipsoid, plane);
        if (sides[index] == PLANE_SIDE_BEHIND)
            return true;
    }
    if (sides[1] != PLANE_SIDE_STRADDLE)
        return false;

    // Bit 0..3 = side 2..5 straddles.
    unsigned const straddle = (sides[2] == PLANE_SIDE_STRADDLE ? 1u : 0u) |
                              (sides[3] == PLANE_SIDE_STRADDLE ? 2u : 0u) |
                              (sides[4] == PLANE_SIDE_STRADDLE ? 4u : 0u) |
                              (sides[5] == PLANE_SIDE_STRADDLE ? 8u : 0u);
    float const distance = frustum.distance;
    Vector const back = VecNegate(FrustumColumn(frustum, 2));

    unsigned const horizontal = straddle & 3;
    if (horizontal == 1 || horizontal == 2)
    {
        float const spread = (float)(X87Tan((double)frustum.angleX * 0.5) * distance);
        Vector const right = FrustumColumn(frustum, 0);
        Vector center = Vec3Add(frustum.xform.translation, Vec3Scale(back, distance));
        float sweep;
        if ((straddle & 1) != 0)
        {
            Vector const shift = Vec3Scale(right, -spread);
            center = MakeVector(shift.x + center.x, shift.y + center.y, shift.z + center.z);
            sweep = (float)(((double)frustum.angleX + CULL_PI) * -0.5);
        }
        else
        {
            Vector const shift = Vec3Scale(right, spread);
            center = MakeVector(shift.x + center.x, shift.y + center.y, shift.z + center.z);
            sweep = (float)(((double)frustum.angleX + CULL_PI) * 0.5);
        }
        for (int step = 1; step < g_FrustumCapSteps; ++step)
        {
            if (CapStepCulls(ellipsoid, center, sweep, step, true))
                return true;
        }
    }

    unsigned const vertical = straddle & 0xc;
    if (vertical != 4 && vertical != 8)
        return false;

    float const spread = (float)(X87Tan((double)frustum.angleY * 0.5) * distance);
    Vector const up = FrustumColumn(frustum, 1);
    Vector center = Vec3Add(frustum.xform.translation, Vec3Scale(back, distance));
    float sweep;
    if ((straddle & 4) != 0)
    {
        Vector const shift = Vec3Scale(up, spread);
        center = MakeVector(shift.x + center.x, shift.y + center.y, shift.z + center.z);
        sweep = (float)(((double)frustum.angleY + CULL_PI) * 0.5);
    }
    else
    {
        Vector const shift = Vec3Scale(up, -spread);
        center = MakeVector(shift.x + center.x, shift.y + center.y, shift.z + center.z);
        sweep = (float)(((double)frustum.angleY + CULL_PI) * -0.5);
    }
    for (int step = 1; step < g_FrustumCapSteps; ++step)
    {
        if (CapStepCulls(ellipsoid, center, sweep, step, false))
            return true;
    }
    return false;
}

// .text:0633d770: true when the sphere does not reach the zone. The shape is asked again before
// each test, as retail does.
bool __cdecl SphereCull(Geometry::Sphere const& sphere, Universe::IZone const* zone)
{
    if (zone == nullptr)
        return false;

    double const radius = sphere.radius;
    if (zone->GetShape() == Universe::ZONE_SHAPE_ELLIPSOID)
    {
        ZoneEllipsoid const ellipsoid = CullEllipsoid(*zone);
        return !(EllipsoidSignedDistance(ellipsoid, sphere.center) < radius);
    }

    if (zone->GetShape() == Universe::ZONE_SHAPE_BOX)
    {
        Vector const size = zone->GetSize();
        Vector const half = MakeVector(size.x * CULL_HALF, size.y * CULL_HALF, size.z * CULL_HALF);
        Transform const& xform = zone->GetTransform();
        ZoneFrame frame;
        frame.xform.rotation = xform.rotation;
        frame.xform.translation = xform.translation;
        frame.dim[0] = half.x;
        frame.dim[1] = half.y;
        frame.dim[2] = half.z;
        return !(BoxSignedDistanceSq(frame, sphere.center) < radius * radius);
    }

    if (zone->GetShape() == Universe::ZONE_SHAPE_CYLINDER)
    {
        // Measured as a box of half extents {Size.x, Size.y * 0.5, Size.x}; GetSize is called
        // three times, as retail does.
        float const dimX = zone->GetSize().x;
        float const dimZ = zone->GetSize().x;
        float const dimY = (float)((double)(zone->GetSize().y) * 0.5);
        Transform const& xform = zone->GetTransform();
        ZoneFrame frame;
        frame.xform.rotation = xform.rotation;
        frame.xform.translation = xform.translation;
        frame.dim[0] = dimX;
        frame.dim[1] = dimY;
        frame.dim[2] = dimZ;
        Vector const delta = Vec3Sub(sphere.center, frame.xform.translation);
        Vector const local = MathTransposeTransform(frame.xform.rotation, delta);
        Vector clamped;
        bool const outside = ClampToBoxSurface(frame, local, clamped);
        Vector const diff = Vec3Sub(local, clamped);
        double value = VecLengthSq(diff);
        if (!outside)
            value = -value;
        return !(value < radius * radius);
    }

    // Every other shape: the zone's bounding sphere.
    float const zoneRadius = zone->GetRadius();
    Vector const zonePos = zone->GetPos();
    double const DX = (double)(sphere.center.x) - zonePos.x;
    double const DY = (double)(sphere.center.y) - zonePos.y;
    double const DZ = (double)(sphere.center.z) - zonePos.z;
    double const reach = (double)(zoneRadius) + sphere.radius;
    double const sum = (DX * DX + DZ * DZ) + DY * DY;
    return !(reach * reach > sum);
}
