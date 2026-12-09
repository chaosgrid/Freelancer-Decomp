// Geometry tests for the AI: ray against sphere, box and capsule, swept-sphere collision time
// and bearing angles to an object or a point.
//
// See AISteerInternal.h for the per-function write-up.
//
// Retail: Common.dll (062df830..062e1c90).

#include "Common/AISteer.h"
#include "AISteerInternal.h"
#include "Port/BitCast.h"
#include "Common/Csys.h"          // Matrix, Transform, MatrixColumn0/1/2, Acquire3DMathEngine
#include "Common/CmnMisc.h"          // FastInvSqrt
#include "X86Math/X86Math.h"              // CI3DMathEngine::TransformXform

#include <cmath>
#include <cstring>

using namespace CmnAiSteer;

// Helpers local to this file.
namespace
{
    // Sole caller TransformedBoxesIntersect. The 15-axis OBB
    // separating-axis test: Rij = dot(A.Axis_i, B.Axis_j), T = B.Center - A.Center. T, the Rij,
    // the |Rij| and Ta_i = dot(T, A.Axis_i) are float locals in the sum orders written below;
    // every radius and |projection| stays on the x87 stack, and a test separates only on
    // radius < |projection| (NaN goes on).
    // Retail: 0x062e04c0
    bool OBBIntersect(OrientedBox const* a, OrientedBox const* b)
    {
        Vector const& AX = a->axisX;
        Vector const& AY = a->axisY;
        Vector const& AZ = a->axisZ;
        Vector const& BX = b->axisX;
        Vector const& BY = b->axisY;
        Vector const& BZ = b->axisZ;
        Vector const& AH = a->halfExtent;
        Vector const& BH = b->halfExtent;

        float const tx = b->center.x - a->center.x;
        float const ty = b->center.y - a->center.y;
        float const tz = b->center.z - a->center.z;

        // Row 0 and Ta0.
        float const r00 = (float)(((double)AX.z * BX.z + (double)BX.x * AX.x) + (double)AX.y * BX.y);
        float const r01 = (float)(((double)BY.z * AX.z + (double)BY.y * AX.y) + (double)BY.x * AX.x);
        float const r02 = (float)(((double)BZ.z * AX.z + (double)BZ.y * AX.y) + (double)BZ.x * AX.x);
        float const ta0 = (float)(((double)ty * AX.y + (double)tx * AX.x) + (double)tz * AX.z);
        float const absR00 = std::fabs(r00);
        float const absR01 = std::fabs(r01);
        float const absR02 = std::fabs(r02);
        // Axis A.axisX.
        if ((((double)absR00 * BH.x + (double)absR02 * BH.z) + (double)absR01 * BH.y) + AH.x < std::fabs(ta0))
            return false;

        // Row 1, Ta1, axis A.axisY.
        float const r10 = (float)(((double)AY.y * BX.y + (double)AY.z * BX.z) + (double)AY.x * BX.x);
        float const r11 = (float)(((double)AY.z * BY.z + (double)AY.y * BY.y) + (double)BY.x * AY.x);
        float const r12 = (float)(((double)AY.z * BZ.z + (double)AY.y * BZ.y) + (double)AY.x * BZ.x);
        float const ta1 = (float)(((double)tz * AY.z + (double)ty * AY.y) + (double)tx * AY.x);
        float const absR10 = std::fabs(r10);
        float const absR11 = std::fabs(r11);
        float const absR12 = std::fabs(r12);
        if ((((double)absR10 * BH.x + (double)absR12 * BH.z) + (double)absR11 * BH.y) + AH.y < std::fabs(ta1))
            return false;

        // Row 2, Ta2, axis A.axisZ.
        float const r20 = (float)(((double)AZ.y * BX.y + (double)AZ.z * BX.z) + (double)BX.x * AZ.x);
        float const r21 = (float)(((double)AZ.z * BY.z + (double)AZ.y * BY.y) + (double)BY.x * AZ.x);
        float const r22 = (float)(((double)AZ.z * BZ.z + (double)AZ.y * BZ.y) + (double)AZ.x * BZ.x);
        float const ta2 = (float)(((double)tz * AZ.z + (double)ty * AZ.y) + (double)tx * AZ.x);
        float const absR20 = std::fabs(r20);
        float const absR21 = std::fabs(r21);
        float const absR22 = std::fabs(r22);
        if ((((double)absR22 * BH.z + (double)absR21 * BH.y) + (double)absR20 * BH.x) + AH.z < std::fabs(ta2))
            return false;

        // Axes B.axisX / B.axisY / B.axisZ; the projections are not stored.
        if ((((double)absR20 * AH.z + (double)absR00 * AH.x) + (double)absR10 * AH.y) + BH.x <
            std::fabs(((double)tz * BX.z + (double)tx * BX.x) + (double)ty * BX.y))
            return false;
        if ((((double)absR21 * AH.z + (double)absR01 * AH.x) + (double)absR11 * AH.y) + BH.y <
            std::fabs(((double)tz * BY.z + (double)ty * BY.y) + (double)tx * BY.x))
            return false;
        if ((((double)absR22 * AH.z + (double)absR02 * AH.x) + (double)absR12 * AH.y) + BH.z <
            std::fabs(((double)tz * BZ.z + (double)ty * BZ.y) + (double)tx * BZ.x))
            return false;

        // The nine cross axes, each radius summed as (p1 + p2) + (p3 + p4).
        if (((double)absR02 * BH.y + (double)absR01 * BH.z) + ((double)absR10 * AH.z + (double)absR20 * AH.y) <
            std::fabs((double)ta2 * r10 - (double)r20 * ta1))
            return false;
        if (((double)absR11 * AH.z + (double)absR21 * AH.y) + ((double)absR02 * BH.x + (double)absR00 * BH.z) <
            std::fabs((double)ta2 * r11 - (double)r21 * ta1))
            return false;
        if (((double)absR12 * AH.z + (double)absR22 * AH.y) + ((double)absR01 * BH.x + (double)absR00 * BH.y) <
            std::fabs((double)ta2 * r12 - (double)r22 * ta1))
            return false;
        if (((double)absR20 * AH.x + (double)absR00 * AH.z) + ((double)absR12 * BH.y + (double)absR11 * BH.z) <
            std::fabs((double)r20 * ta0 - (double)ta2 * r00))
            return false;
        if (((double)absR21 * AH.x + (double)absR01 * AH.z) + ((double)absR12 * BH.x + (double)absR10 * BH.z) <
            std::fabs((double)r21 * ta0 - (double)ta2 * r01))
            return false;
        if (((double)absR22 * AH.x + (double)absR02 * AH.z) + ((double)absR11 * BH.x + (double)absR10 * BH.y) <
            std::fabs((double)r22 * ta0 - (double)ta2 * r02))
            return false;
        if (((double)absR10 * AH.x + (double)absR00 * AH.y) + ((double)absR22 * BH.y + (double)absR21 * BH.z) <
            std::fabs((double)ta1 * r00 - (double)r10 * ta0))
            return false;
        if (((double)absR11 * AH.x + (double)absR01 * AH.y) + ((double)absR20 * BH.z + (double)absR22 * BH.x) <
            std::fabs((double)ta1 * r01 - (double)r11 * ta0))
            return false;
        if (((double)absR12 * AH.x + (double)absR02 * AH.y) + ((double)absR20 * BH.y + (double)absR21 * BH.x) <
            std::fabs((double)ta1 * r02 - (double)r12 * ta0))
            return false;

        return true;
    }

    // The per-box setup retail inlines three times: twice in TransformedBoxesIntersect and
    // once in RayTransformedBoxNearestHit. Builds an OrientedBox from a Transform and a local
    // AABB given as {MinX,MaxX,MinY,MaxY,MinZ,MaxZ}:
    //   axes       = the rotation's columns 0/1/2, raw, no sign flip;
    //   HalfExtent = |max - min| * 0.5, with the double 0.5 at DAT_0639df88, one float round;
    //   Center     = FUN_06299880(Xform, LocalMin + HalfExtent): float add (FUN_062887d0),
    //                then 3DMathEngine slot 0x28 (TransformXform).
    OrientedBox BuildOBBFromTransformAndAABB(Transform const& xform, float const* aabbMinMax)
    {
        OrientedBox box;
        box.axisX = MatrixColumn0(xform.rotation);
        box.axisY = MatrixColumn1(xform.rotation);
        box.axisZ = MatrixColumn2(xform.rotation);
        box.halfExtent.x = (float)(std::fabs((double)aabbMinMax[1] - aabbMinMax[0]) * 0.5);
        box.halfExtent.y = (float)(std::fabs((double)aabbMinMax[3] - aabbMinMax[2]) * 0.5);
        box.halfExtent.z = (float)(std::fabs((double)aabbMinMax[5] - aabbMinMax[4]) * 0.5);
        Vector const localMin{ aabbMinMax[0], aabbMinMax[2], aabbMinMax[4] };
        Vector const localCenter = Add(localMin, box.halfExtent);
        Acquire3DMathEngine()->TransformXform(box.center, xform, localCenter);
        return box;
    }
} // namespace

bool TransformedBoxesIntersect(Transform const& xformA, float const* aabbA, Transform const& xformB, float const* aabbB)
{
    OrientedBox const boxA = BuildOBBFromTransformAndAABB(xformA, aabbA);
    OrientedBox const boxB = BuildOBBFromTransformAndAABB(xformB, aabbB);
    return OBBIntersect(&boxA, &boxB);
}

// ----------------------------------------------------------------------------
// Ray-intersection cluster. See AISteerInternal.h for the per-function writeup.
// ----------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // Slab-test half-space clip, inlined six times in RayAABBIntersect (once per box face):
    // the two per-axis blocks pass (Dir[i], -(Origin[i]+Half[i])) and
    // (-Dir[i], Origin[i]-Half[i]). Rejects if the ray starts on the wrong side and points
    // away; otherwise tightens whichever of TMin/TMax this plane bounds.
    // Precision: Denom and Numer are floats, the Denom*TMin / Denom*TMax products stay on the
    // x87 stack for their compare (NaN skips the store), and the quotient is rounded to float.
    bool ClipHalfSpace(float denom, float numer, float& tMin, float& tMax)
    {
        // Not-greater (and NaN) goes to the second test.
        if (denom > 0.0f)
        {
            if ((double)denom * tMax < numer)
                return false;
            if ((double)denom * tMin < numer)
                tMin = (float)((double)numer / denom);
        }
        // Not-less (zero and NaN) goes to the parallel-face test.
        else if (denom < 0.0f)
        {
            if ((double)denom * tMin < numer)
                return false;
            if ((double)denom * tMax < numer)
                tMax = (float)((double)numer / denom);
        }
        else // Denom == 0 (or NaN): ray parallel to this face's plane.
        {
            // Greater and unordered both reject.
            if (!(numer <= 0.0f))
                return false;
        }
        return true;
    }
} // namespace

// Retail: 0x062df830
bool RaySphereIntersect(Vector const& rayOrigin, Vector const& rayDir, Vector const& sphereCenter, float const& radius, float* outT)
{
    // L = Center - Origin stays on the x87 stack; B is rounded to float, Disc is not.
    double const lx = (double)sphereCenter.x - rayOrigin.x;
    double const ly = (double)sphereCenter.y - rayOrigin.y;
    double const lz = (double)sphereCenter.z - rayOrigin.z;
    float const b = (float)((lz * rayDir.z + ly * rayDir.y) + lx * rayDir.x);
    double const disc = ((double)b * b - ((lx * lx + lz * lz) + ly * ly)) + (double)radius * radius;
    // Leaves on less and on unordered.
    if (!(disc >= 0.0))
        return false;

    double const sq = std::sqrt(disc);
    float const t0 = (float)(b - sq);
    float const t1 = (float)(sq + b);

    if (t0 < 0.0f)
    {
        // Less or NaN fails.
        if (!(t1 >= 0.0f))
            return false;
        if (outT)
            *outT = t1;
        return true;
    }
    if (t1 < 0.0f)
    {
        if (outT)
            *outT = t0;
        return true;
    }
    // Not-less or NaN writes T1.
    if (outT)
        *outT = (t0 < t1) ? t0 : t1;
    return true;
}

// Retail: 0x062df940
bool RayAABBIntersect(Vector const& localOrigin, Vector const& localDir, Vector const& halfExtent, float& tMin, float& tMax)
{
    float const inTMin = tMin;
    float const inTMax = tMax;

    if (!ClipHalfSpace(localDir.x, -(localOrigin.x + halfExtent.x), tMin, tMax))
        return false;
    if (!ClipHalfSpace(-localDir.x, localOrigin.x - halfExtent.x, tMin, tMax))
        return false;
    if (!ClipHalfSpace(localDir.y, -(localOrigin.y + halfExtent.y), tMin, tMax))
        return false;
    if (!ClipHalfSpace(-localDir.y, localOrigin.y - halfExtent.y, tMin, tMax))
        return false;
    if (!ClipHalfSpace(localDir.z, -(localOrigin.z + halfExtent.z), tMin, tMax))
        return false;
    if (!ClipHalfSpace(-localDir.z, localOrigin.z - halfExtent.z, tMin, tMax))
        return false;

    // Retail's final guard: an interval unchanged from its input means no face test
    // tightened it.
    return tMin != inTMin || tMax != inTMax;
}

// Retail: 0x062dfd80
bool RayOrientedBoxIntersect(Vector const& rayOrigin, Vector const& rayDir, OrientedBox const& box, int* outHitType, Vector* outPoints)
{
    // FUN_06288800, float per component.
    Vector const o = Sub(rayOrigin, box.center);

    // Each sum (z-term + y-term) + x-term on the x87 stack, rounded to float.
    Vector const localOrigin{
        (float)(((double)o.z * box.axisX.z + (double)o.y * box.axisX.y) + (double)o.x * box.axisX.x),
        (float)(((double)o.z * box.axisY.z + (double)o.y * box.axisY.y) + (double)o.x * box.axisY.x),
        (float)(((double)o.z * box.axisZ.z + (double)o.y * box.axisZ.y) + (double)o.x * box.axisZ.x),
    };
    // The direction, summed (y-term + z-term) + x-term.
    Vector const localDir{
        (float)(((double)box.axisX.y * rayDir.y + (double)box.axisX.z * rayDir.z) + (double)box.axisX.x * rayDir.x),
        (float)(((double)box.axisY.y * rayDir.y + (double)box.axisY.z * rayDir.z) + (double)box.axisY.x * rayDir.x),
        (float)(((double)box.axisZ.y * rayDir.y + (double)box.axisZ.z * rayDir.z) + (double)rayDir.x * box.axisZ.x),
    };

    float tMin = 0.0f;
    float tMax = 3.4028235e+38f; // 0x7f7fffff (FLT_MAX)
    // Retail has no null test on OutHitType or OutPoints; its one caller passes both.
    if (!RayAABBIntersect(localOrigin, localDir, box.halfExtent, tMin, tMax))
    {
        *outHitType = RAY_BOX_MISS;
        return false;
    }

    // The exit point both arms write: TMax*D.z is rounded before its add, x and y add the
    // origin to the unrounded product.
    float const exitZProduct = tMax * rayDir.z;
    Vector const exit{
        (float)((double)tMax * rayDir.x + rayOrigin.x),
        (float)((double)tMax * rayDir.y + rayOrigin.y),
        exitZProduct + rayOrigin.z };

    // Not-greater (and NaN) is the inside arm.
    if (tMin > 0.0f)
    {
        // Entered from outside: hit type 2, entry point (TMin*D rounded into a Vector,
        // then + origin, two roundings) in [0], exit point in [1].
        *outHitType = RAY_BOX_ENTER;
        Vector const scaled{ tMin * rayDir.x, tMin * rayDir.y, tMin * rayDir.z };
        outPoints[0] = Vector{ scaled.x + rayOrigin.x, scaled.y + rayOrigin.y, scaled.z + rayOrigin.z };
        outPoints[1] = exit;
        return true;
    }

    // Ray origin already inside the box: hit type 1, ONLY the exit point, into
    // OutPoints[0]; OutPoints[1] is left untouched.
    *outHitType = RAY_BOX_INSIDE;
    outPoints[0] = exit;
    return true;
}

// See AISteerInternal.h.
// Retail: 0x062dffd0
bool RayTransformedBoxNearestHit(Vector const& rayOrigin, Vector const& rayDir,
                                            Transform const& xform, float const* aabbMinMax,
                                            Vector* outPoint, bool* outStartsInside)
{
    // The same inlined box setup as TransformedBoxesIntersect; the 15 contiguous float locals
    // are the OrientedBox FUN_062dfd80 indexes.
    OrientedBox const box = BuildOBBFromTransformAndAABB(xform, aabbMinMax);

    // Cleared before any test, so it is written even on the "no intersection" exits.
    // Retail null-guards this one pointer and no other.
    if (outStartsInside != 0)
        *outStartsInside = false;

    Vector const diff{ rayOrigin.x - box.center.x,
                       rayOrigin.y - box.center.y,
                       rayOrigin.z - box.center.z };

    // The rest is Eberly's ray-vs-OBB separating-axis test (Wild Magic Ray3Box3
    // "TestIntersection"), unrolled over the three box axes and then the three RayDir x Diff
    // cross axes. The parallel term is deliberately not part of the first three tests: this
    // is the ray form ("started outside the slab and heading away from it"), not the segment
    // form ("|DdU| > extent + |WdU|").
    // Precision (all six tests): the dots and products stay on the x87 stack; only |W.U_i| is
    // rounded to a float local for reuse. Unordered compares continue (do not reject).

    // --- Box.axisX ---
    double const wdU0 = ((double)box.axisX.z * rayDir.z + (double)box.axisX.y * rayDir.y) + (double)box.axisX.x * rayDir.x;
    float const aWdU0 = (float)std::fabs(wdU0);
    double const ddU0 = ((double)diff.z * box.axisX.z + (double)diff.y * box.axisX.y) + (double)diff.x * box.axisX.x;
    if (std::fabs(ddU0) > box.halfExtent.x && ddU0 * wdU0 >= 0.0)
        return false;

    // --- Box.axisY ---
    double const wdU1 = ((double)box.axisY.x * rayDir.x + (double)box.axisY.y * rayDir.y) + (double)box.axisY.z * rayDir.z;
    float const aWdU1 = (float)std::fabs(wdU1);
    double const ddU1 = ((double)box.axisY.z * diff.z + (double)box.axisY.y * diff.y) + (double)box.axisY.x * diff.x;
    if (std::fabs(ddU1) > box.halfExtent.y && ddU1 * wdU1 >= 0.0)
        return false;

    // --- Box.axisZ ---
    double const wdU2 = ((double)box.axisZ.x * rayDir.x + (double)box.axisZ.y * rayDir.y) + (double)box.axisZ.z * rayDir.z;
    float const aWdU2 = (float)std::fabs(wdU2);
    double const ddU2 = ((double)box.axisZ.z * diff.z + (double)box.axisZ.y * diff.y) + (double)box.axisZ.x * diff.x;
    if (std::fabs(ddU2) > box.halfExtent.z && ddU2 * wdU2 >= 0.0)
        return false;

    // WxD = RayDir x Diff. x and y are rounded; z is stored rounded but the first cross test
    // uses the unrounded z still in ST0.
    float const wxDx = (float)((double)diff.z * rayDir.y - (double)diff.y * rayDir.z);
    float const wxDy = (float)((double)diff.x * rayDir.z - (double)diff.z * rayDir.x);
    double const wxDzExact = (double)diff.y * rayDir.x - (double)diff.x * rayDir.y;
    float const wxDz = (float)wxDzExact;

    // --- RayDir x Box.axisX --- returns 0 only on |dot| > radius.
    double const aWxDdU0 = std::fabs((wxDzExact * box.axisX.z + (double)wxDy * box.axisX.y) + (double)wxDx * box.axisX.x);
    if (aWxDdU0 > (double)aWdU2 * box.halfExtent.y + (double)box.halfExtent.z * aWdU1)
        return false;

    // --- RayDir x Box.axisY ---
    double const aWxDdU1 = std::fabs(((double)box.axisY.z * wxDz + (double)box.axisY.y * wxDy) + (double)box.axisY.x * wxDx);
    if (aWxDdU1 > (double)aWdU2 * box.halfExtent.x + (double)box.halfExtent.z * aWdU0)
        return false;

    // --- RayDir x Box.axisZ --- compiled the other way up (continues on radius >= |dot| and
    // NaN); same sense as the two above.
    double const aWxDdU2 = std::fabs(((double)box.axisZ.z * wxDz + (double)box.axisZ.y * wxDy) + (double)box.axisZ.x * wxDx);
    if ((double)box.halfExtent.y * aWdU0 + (double)aWdU1 * box.halfExtent.x < aWxDdU2)
        return false;

    // The slab clipper for the actual points. Retail seeds the hit-type slot with 0 and
    // ignores FUN_062dfd80's bool, switching on the slot.
    int hitType = RAY_BOX_MISS;
    // RETAIL UB: this two-Vector scratch is uninitialised in retail. When FUN_062dfd80 reports type 0 after the SAT passed (reachable, e.g.
    // a NaN RayDir from a zero-length normalise in the caller, or a zero RayDir with
    // the origin inside the box), retail reads stack garbage in the two-point branch
    // below; the port zero-fills it instead.
    Vector hitPoints[2] = { Vector{ 0.0f, 0.0f, 0.0f }, Vector{ 0.0f, 0.0f, 0.0f } };
    RayOrientedBoxIntersect(rayOrigin, rayDir, box, &hitType, hitPoints);

    if (hitType == RAY_BOX_INSIDE)
    {
        // The ray origin was already inside the box.
        if (outStartsInside != 0)
            *outStartsInside = true;
        *outPoint = hitPoints[0];
        return true;
    }

    // Return whichever point is nearer the ray origin, compared as squared distances. The six
    // differences stay on the x87 stack except D1.z, which is rounded before it is squared.
    double const d0X = (double)hitPoints[0].x - rayOrigin.x;
    double const d0Y = (double)hitPoints[0].y - rayOrigin.y;
    double const d0Z = (double)hitPoints[0].z - rayOrigin.z;
    double const d1X = (double)hitPoints[1].x - rayOrigin.x;
    double const d1Y = (double)hitPoints[1].y - rayOrigin.y;
    float const d1Z = (float)((double)hitPoints[1].z - rayOrigin.z);
    double const dist0Sq = (d0Z * d0Z + d0Y * d0Y) + d0X * d0X;
    double const dist1Sq = ((double)d1Z * d1Z + d1Y * d1Y) + d1X * d1X;

    // !(a > b) rather than (a <= b) so that the unordered case picks point 1, as retail does.
    *outPoint = !(dist1Sq > dist0Sq) ? hitPoints[1] : hitPoints[0];
    return true;
}

// BuildPerpendicularBasis is FUN_062e0cf0; see AISteerInternal.h.
// Helpers local to this file.
namespace
{
    // FUN_062df7f0, cdecl, one float, result left unrounded in ST0; only called from
    // BuildPerpendicularBasis. 0.5f at DAT_063a073c, 1.5f at DAT_063a0740; the shift is
    // logical (SHR).
    double FastInvSqrtX87(float x)
    {
        double const half = (double)x * 0.5f;
        unsigned bits = BitCast<unsigned>(x);
        bits = 0x5f3759df - (bits >> 1);
        float const y = BitCast<float>(bits);
        return 1.5f * (double)y - (half * y) * ((double)y * y);
    }
} // namespace

// Retail: 0x062e0cf0
void BuildPerpendicularBasis(Vector* out1, Vector* out2, Vector* dir, bool alreadyNormalized)
{
    // A real normalise: each component times the unrounded reciprocal.
    if (!alreadyNormalized)
    {
        double const invLen = 1.0 / std::sqrt(((double)dir->x * dir->x + (double)dir->y * dir->y) +
                                              (double)dir->z * dir->z);
        dir->x = (float)(invLen * dir->x);
        dir->y = (float)(invLen * dir->y);
        dir->z = (float)(invLen * dir->z);
    }

    // Greater and unordered take the y-dominant arm. Each arm passes the float-rounded sum of
    // squares to FUN_062df7f0 and multiplies by its unrounded result.
    if (!(std::fabs(dir->y) <= std::fabs(dir->x)))
    {
        double const scale = FastInvSqrtX87((float)((double)dir->y * dir->y + (double)dir->z * dir->z));
        out1->x = 0.0f;
        out1->y = (float)(scale * dir->z);
        out1->z = (float)(-(scale * dir->y));
    }
    else
    {
        double const scale = FastInvSqrtX87((float)((double)dir->x * dir->x + (double)dir->z * dir->z));
        out1->y = 0.0f;
        out1->x = (float)(-(scale * dir->z));
        out1->z = (float)(scale * dir->x);
    }

    // Out2 = Out1 x Dir, one rounding per component.
    float const x = (float)((double)out1->z * dir->y - (double)out1->y * dir->z);
    float const y = (float)((double)out1->x * dir->z - (double)out1->z * dir->x);
    float const z = (float)((double)out1->y * dir->x - (double)out1->x * dir->y);
    out2->x = x;
    out2->y = y;
    out2->z = z;
}

// Ray vs capsule. See AISteerInternal.h.
// Retail: 0x062e0e10
int RaySegmentCapsuleIntersect(Vector const& rayOrigin, Vector const& rayDir, float radius,
                                           Vector const& segStart, Vector const& segDir, float* outT)
{
    // Retail passes SegStart and SegDir by value; the const references read the same floats.
    // Precision: a name ending in Exact stays on the x87 stack, every float is a rounded image.

    // Height = the inlined fast length (magic from L's float image, Newton step and multiply
    // on the unrounded L).
    double const axisLenSqExact = ((double)segDir.x * segDir.x + (double)segDir.y * segDir.y) +
                                  (double)segDir.z * segDir.z;
    float const height = (float)InlineFastLength(axisLenSqExact);
    // A real sqrt here; each axis component times the unrounded reciprocal.
    double const invAxisLen = 1.0 / std::sqrt(axisLenSqExact);
    Vector unitAxis{ (float)(segDir.x * invAxisLen), (float)(segDir.y * invAxisLen), (float)(segDir.z * invAxisLen) };

    // Already normalised, so UnitAxis is not modified.
    Vector basis1, basis2;
    BuildPerpendicularBasis(&basis1, &basis2, &unitAxis, true);

    // The three direction projections, each summed (x-term + z-term) + y-term.
    float const d1 = (float)(((double)basis1.x * rayDir.x + (double)basis1.z * rayDir.z) + (double)basis1.y * rayDir.y);
    float const d2 = (float)(((double)basis2.x * rayDir.x + (double)basis2.z * rayDir.z) + (double)basis2.y * rayDir.y);
    float const d3 = (float)(((double)unitAxis.x * rayDir.x + (double)unitAxis.z * rayDir.z) + (double)unitAxis.y * rayDir.y);

    // d2*d2 and d1*d1 are rounded; the length (d3*d3 + d2d2) + d1d1 stays unrounded, and its
    // inlined fast length is inverted.
    float const d2Sq = d2 * d2;
    float const d1Sq = d1 * d1;
    double const dirLenSqExact = ((double)d3 * d3 + d2Sq) + d1Sq;
    float const invDirLen = (float)(1.0 / InlineFastLength(dirLenSqExact));

    // r = RayOrigin - SegStart on the x87 stack; o1 / o2 / o3 against b1 / b2 / the axis.
    double const rx = (double)rayOrigin.x - segStart.x;
    double const ry = (double)rayOrigin.y - segStart.y;
    double const rz = (double)rayOrigin.z - segStart.z;
    float const o1 = (float)(((double)basis1.z * rz + ry * basis1.y) + rx * basis1.x);
    float const o2 = (float)(((double)basis2.z * rz + ry * basis2.y) + rx * basis2.x);
    float const o3 = (float)((rz * unitAxis.z + ry * unitAxis.y) + rx * unitAxis.x);

    double const radiusSqExact = (double)radius * radius;

    // Double 0.999999999999 at DAT_063a0750; less and unordered take the general path.
    if (std::fabs(d3) >= 0.999999999999)
    {
        // Ray parallel to the axis. Returns 0 on less and unordered.
        double const disc = (radiusSqExact - (double)o1 * o1) - (double)o2 * o2;
        if (!(disc >= 0.0))
            return 0;
        double const sqrtDisc = std::sqrt(disc);
        outT[0] = (float)(-((o3 + sqrtDisc) * invDirLen));
        outT[1] = (float)((((double)height - o3) + sqrtDisc) * invDirLen);
        return 2;
    }

    // The lateral cylinder quadratic.
    float const a = d2Sq + d1Sq;
    float b = (float)((double)d2 * o2 + (double)d1 * o1);
    float c = (float)(((double)o2 * o2 + (double)o1 * o1) - radiusSqExact);
    // The unrounded value is compared (NaN continues); the rounded image is used afterwards.
    double const cylDiscExact = (double)b * b - (double)c * a;
    if (cylDiscExact < 0.0)
        return 0;
    float const cylDisc = (float)cylDiscExact;

    int count = 0;
    // Not-greater (zero, NaN) is the tangent arm.
    if (cylDisc > 0.0f)
    {
        // The axis test uses the unrounded T0 (unordered rejects); the stored root is the
        // rounded T0 times Inv.
        double const sqrtCylDisc = std::sqrt((double)cylDisc);
        double const invA = 1.0f / (double)a;
        double const t0Exact = (-(double)b - sqrtCylDisc) * invA;
        float const t0 = (float)t0Exact;
        double const axisCoord0 = t0Exact * d3 + o3;
        if (axisCoord0 >= 0.0 && axisCoord0 <= height)
            outT[count++] = t0 * invDirLen;

        // T1 is rounded first and the rounded T1 is used for the axis test.
        float const t1 = (float)((sqrtCylDisc - b) * invA);
        double const axisCoord1 = (double)t1 * d3 + o3;
        if (axisCoord1 >= 0.0 && axisCoord1 <= height)
            outT[count++] = t1 * invDirLen;

        if (count == 2)
            return 2;
    }
    else
    {
        // The tangent root: the unrounded T goes through the axis tests, the rounded T is
        // stored.
        double const tExact = -((double)b / a);
        float const t = (float)tExact;
        double const axisCoord = tExact * d3 + o3;
        if (axisCoord >= 0.0 && axisCoord <= height)
        {
            outT[0] = t * invDirLen;
            return 1;
        }
    }

    // The cap at SegStart. B' and C' overwrite B / C rounded; the discriminant stays unrounded.
    b = (float)((double)o3 * d3 + b);
    c = (float)((double)o3 * o3 + c);
    double const discApex = (double)b * b - c;
    // Not-greater falls to a test that keeps only the equal case.
    bool apexRoots = false;
    double tApexNear = 0.0;
    double tApexFar = 0.0;
    if (discApex > 0.0)
    {
        double const sqrtDiscApex = std::sqrt(discApex);
        tApexNear = -(double)b - sqrtDiscApex;
        tApexFar = sqrtDiscApex - b;
        apexRoots = true;
        // A root counts when d3*T + o3 <= 0 (unordered rejects); the stored value is the
        // unrounded T times Inv.
        if ((double)d3 * tApexNear + o3 <= 0.0)
        {
            outT[count++] = (float)(tApexNear * invDirLen);
            if (count == 2)
                return 2;
        }
    }
    else if (discApex == 0.0)
    {
        // The single root -B'.
        tApexFar = -(double)b;
        apexRoots = true;
    }
    if (apexRoots)
    {
        // Sq - B' (or -B'), same test and store.
        if ((double)d3 * tApexFar + o3 <= 0.0)
        {
            outT[count++] = (float)(tApexFar * invDirLen);
            if (count == 2)
                return 2;
        }
    }

    // The cap at SegStart + SegDir. B'' is stored rounded, and its square is the unrounded
    // B'' times the rounded image; C'' stays unrounded.
    double const bTopExact = (double)b - (double)d3 * height;
    b = (float)bTopExact;
    double const cTop = ((double)height - ((double)o3 + o3)) * height + c;
    double const discTop = bTopExact * b - cTop;
    bool topRoots = false;
    double tTopFar = 0.0;
    if (discTop > 0.0)
    {
        double const sqrtDiscTop = std::sqrt(discTop);
        double const tTopNear = -(double)b - sqrtDiscTop;
        tTopFar = sqrtDiscTop - b;
        topRoots = true;
        // A root counts when d3*T + o3 >= H (unordered rejects).
        if ((double)d3 * tTopNear + o3 >= height)
        {
            outT[count++] = (float)(tTopNear * invDirLen);
            if (count == 2)
                return 2;
        }
    }
    else if (discTop == 0.0)
    {
        // The single root -B''.
        tTopFar = -(double)b;
        topRoots = true;
    }
    if (!topRoots)
        return count;

    if ((double)d3 * tTopFar + o3 >= height)
    {
        outT[count++] = (float)(tTopFar * invDirLen);
        if (count == 2)
            return 2;
    }

    return count;
}

// Returns the first hit, not the last; see AISteerInternal.h.
// Retail: 0x062e1330
bool RaySegmentCapsuleFirstHit(Vector const& rayOrigin, Vector const& rayDir, float radius,
                                           Vector const& segStart, Vector const& segDir, Vector* outPoint)
{
    // Retail takes a pointer to one 7-dword record {Radius, SegStart, SegDir} and copies it
    // onto the stack as FUN_062e0e10's by-value arguments; the port passes the three pieces.
    float ts[2];
    int const hitCount = RaySegmentCapsuleIntersect(rayOrigin, rayDir, radius, segStart, segDir, ts);

    // RETAIL UB: Points[0] is copied to *OutPoint unconditionally; with no valid t retail
    // copies uninitialised stack. The port zero-fills instead.
    Vector points[2] = { Vector{ 0.0f, 0.0f, 0.0f }, Vector{ 0.0f, 0.0f, 0.0f } };
    int validCount = 0;
    for (int i = 0; i < hitCount; ++i)
    {
        // Skips less and unordered.
        if (!(ts[i] >= 0.0f))
            continue;

        // y and z products are rounded before the origin is added; x adds the origin
        // to the unrounded t*dx.
        float const t = ts[i];
        float const ty = t * rayDir.y;
        float const tz = t * rayDir.z;
        points[validCount] = Vector{ (float)((double)t * rayDir.x + rayOrigin.x),
                                     ty + rayOrigin.y,
                                     tz + rayOrigin.z };
        ++validCount;
    }
    *outPoint = points[0];
    return validCount > 0;
}

// Point vs capsule. See AISteerInternal.h.
// Retail: 0x062e1410
bool PointInCapsule(Vector const& point, float radius, Vector const& segStart, Vector const& segDir)
{
    // Retail takes the same 7-dword capsule record as RaySegmentCapsuleFirstHit; the port
    // passes the pieces. The offset stays on the x87 stack.
    double ox = (double)point.x - segStart.x;
    double oy = (double)point.y - segStart.y;
    double oz = (double)point.z - segStart.z;

    // Skips the projection on less and equal (greater and NaN project). The compare tests the
    // unrounded sum; the rounded image is what is reused below.
    double const dotExact = (oz * segDir.z + oy * segDir.y) + ox * segDir.x;
    float const dot = (float)dotExact;
    if (!(dotExact <= 0.0))
    {
        // Less and NaN take the interior projection.
        float const segLenSq = (float)(((double)segDir.x * segDir.x + (double)segDir.y * segDir.y) +
                                       (double)segDir.z * segDir.z);
        if (!(dot >= segLenSq))
        {
            // T unrounded; T*Dx and T*Dy are rounded before the subtraction, T*Dz is not.
            double const t = (double)dot / segLenSq;
            ox -= (float)(t * segDir.x);
            oy -= (float)(t * segDir.y);
            oz -= t * segDir.z;
        }
        else
        {
            // Past the far end, offset from SegStart + SegDir.
            ox -= segDir.x;
            oy -= segDir.y;
            oz -= segDir.z;
        }
    }

    // All unrounded; returns 0 on R*R less (and NaN).
    double const distSq = (oz * oz + ox * ox) + oy * oy;
    return (double)radius * radius >= distSq;
}

// Clamps the dot to [-1, 1]; NaN passes unchanged. The result is
// returned in ST0 without a float store, so it is a double here: a caller that rounds it to
// float rounds where retail does, and one that keeps it on the stack keeps the full value.
// Retail: 0x062e1630
double ClampedDot3(Vector const& a, Vector const& b)
{
    double const dot = (static_cast<double>(a.z) * b.z + static_cast<double>(a.y) * b.y) +
                       static_cast<double>(a.x) * b.x;
    if (dot > 1.0)
        return 1.0;
    if (dot < -1.0)
        return -1.0;
    return dot;
}

// Swept sphere vs swept sphere. See AISteerInternal.h.
// Retail: 0x062e18f0
bool SweptSphereCollisionTime(float radiusA, Vector const& a0, Vector const& a1,
                                          float radiusB, Vector const& b0, Vector const& b1, float* outT)
{
    // The float / double split of each term follows which values retail rounds to locals.
    double const dAx = (double)a1.x - a0.x;
    double const dAy = (double)a1.y - a0.y;
    float const dAz = a1.z - a0.z;
    double const dBx = (double)b1.x - b0.x;
    float const dBy = b1.y - b0.y;
    float const dBz = b1.z - b0.z;
    float const px = b0.x - a0.x;
    float const py = b0.y - a0.y;
    float const pz = b0.z - a0.z;
    float const vx = (float)(dBx - dAx);
    double const vy = dBy - dAy;
    double const vz = (double)dBz - dAz;
    float const radiusSum = radiusA + radiusB;

    float const a = (float)((vz * vz + vy * vy) + (double)vx * vx);
    double const bHalf = (vz * pz + vy * py) + (double)vx * px;
    float const b = (float)(bHalf + bHalf);
    double const c0 = ((double)pz * pz + (double)py * py) + (double)px * px;
    double const combinedRadiusSq = (double)radiusSum * radiusSum;

    // Already touching writes 0 and returns 1; greater and unordered go on.
    if (c0 <= combinedRadiusSq)
    {
        *outT = 0.0f;
        return true;
    }

    // 4.0f at DAT_063a05c0.
    float const disc = (float)((double)b * b - ((c0 - combinedRadiusSq) * a) * 4.0f);
    // Less and unordered both fail to *OutT = -1.
    if (disc >= 0.0f && (double)a * a >= 0.01f)
    {
        // Root2 is rounded, Root1 stays unrounded.
        double const sqrtDisc = std::sqrt((double)disc);
        double const invTwoA = 1.0f / ((double)a + a);
        float const root2 = (float)((sqrtDisc - b) * invTwoA);
        double const root1 = (-(double)b - sqrtDisc) * invTwoA;
        // Root1 only when Root2 is strictly greater; equal and unordered keep Root2.
        float const t = (root2 > root1) ? (float)root1 : root2;
        *outT = t;
        // Only a negative T returns 0 (OutT keeps it); zero, positive and NaN return 1.
        return !(t < 0.0f);
    }

    *outT = -1.0f;
    return false;
}

// Helpers local to this file.
namespace
{
    // The clamp + _CIacos + FABS tail both bearing helpers inline. The dot arrives rounded to
    // float; the clamps are strict (NaN passes). The result stays unrounded in ST0 for the
    // caller, hence double.
    double BearingClampedAcos(float dot)
    {
        if (dot > 1.0f)
        {
            dot = 1.0f;
        }
        else if (dot < -1.0f)
        {
            dot = -1.0f;
        }
        return std::fabs(std::acos((double)dot));
    }
} // namespace

// Two-interface bearing: the angle between (Self's centre - Target's
// centre) and column 2 of Self's own transform.
// Retail: 0x062e1aa0
double BearingAngleToIface(IObjInspect const* self, IObjInspect const* target)
{
    if (self == nullptr || target == nullptr)
    {
        return 0.0;
    }

    // Retail queries Target first, then Self, each with the inlined GetIfacePositionOrZero.
    Vector posTarget;
    GetIfacePositionOrZero(&posTarget, target);
    Vector posSelf;
    GetIfacePositionOrZero(&posSelf, self);

    // The matrix is read at +8/+0x14/+0x20 (column 2).
    Matrix const& m = self->GetTransform().rotation;

    float const dx = posSelf.x - posTarget.x;
    float const dy = posSelf.y - posTarget.y;
    float const dz = posSelf.z - posTarget.z;

    double const len = std::sqrt(((double)dz * dz + (double)dy * dy)
                                 + (double)dx * dx);

    float nx;
    float ny;
    double nz;
    // Not-greater (or unordered) takes the zero path.
    if (len > (double)0.01f)
    {
        // The inverse stays unrounded; x and y are rounded to float, z stays on the stack.
        double const inv = 1.0 / len;
        nx = (float)(dx * inv);
        ny = (float)(dy * inv);
        nz = dz * inv;
    }
    else
    {
        nx = 0.0f;
        ny = 0.0f;
        nz = 0.0;
    }

    float const dot = (float)((nz * m.e[2][2] + (double)ny * m.e[1][2])
                                         + (double)m.e[0][2] * nx);
    return BearingClampedAcos(dot);
}

// FUN_062e1c90, cdecl(Self, Vector const* Point), two parameters; all three
// callers push two dwords. Same bearing as BearingAngleToIface against a caller-supplied
// point, but its normalisation rounds differently (see below).
double BearingAngleToPoint(IObjInspect const* self, Vector const& comparisonPoint)
{
    if (self == nullptr)
    {
        return 0.0;
    }

    Vector posSelf;
    GetIfacePositionOrZero(&posSelf, self);

    Matrix const& m = self->GetTransform().rotation;

    float const dx = posSelf.x - comparisonPoint.x;
    float const dy = posSelf.y - comparisonPoint.y;
    float const dz = posSelf.z - comparisonPoint.z;

    double const len = std::sqrt(((double)dz * dz + (double)dy * dy)
                                 + (double)dx * dx);

    double nx;
    double ny;
    double nz;
    // Not-greater (or unordered) takes the zero path.
    if (len > (double)0.01f)
    {
        // Unlike the sibling above, the inverse is rounded to float here, and the three
        // products stay unrounded on the stack.
        float const inv = (float)(1.0 / len);
        nx = (double)inv * dx;
        ny = (double)dy * inv;
        nz = (double)dz * inv;
    }
    else
    {
        nx = 0.0;
        ny = 0.0;
        nz = 0.0;
    }

    float const dot = (float)((nz * m.e[2][2] + ny * m.e[1][2]) + nx * m.e[0][2]);
    return BearingClampedAcos(dot);
}
