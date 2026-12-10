// ICRSplineSegment: Catmull-Rom spline evaluation, arc length and parameter search for one
// spline segment.
//
// The segment layout is described in ICRSplineSegment.h; SplineMoveIdea flies along these
// segments.
//
// Retail: Common.dll, class ICRSplineSegment.

#include "Common/AISteer.h"
#include "Common/ICRSplineSegment.h"

#include <cmath>

// Precision follows the original: every Vector helper result (scale, negate, add, subtract,
// three-float constructor) is stored as float; values the original keeps on the x87 stack
// (chord components, sums of squares, the final sum of CalculateSplineVector) are double.

// Helpers local to this file.
namespace
{
    // One component of CalculateSplineVector, in the original's term order:
    //   0.5 * (2*P1 + ((-P0 + P2)*t + ((2P0 - 5P1 + 4P2 - P3)*t2 + (3P1 + -P0 - 3P2 + P3)*t3)))
    // The two inner sums are added before the 2*P1 term; the last add and the * 0.5 run in
    // double.
    float SplineComponent(float p0, float p1, float p2, float p3, float t, float t2, float t3)
    {
        float const twoP1 = p1 * 2.0f;
        float const linear = (-p0 + p2) * t;
        float const quadratic = ((p0 + p0) - p1 * 5.0f + p2 * 4.0f - p3) * t2;
        float const cubic = (p1 * 3.0f + -p0 - p2 * 3.0f + p3) * t3;
        float const rest = linear + (quadratic + cubic);
        return (float)(((double)twoP1 + rest) * 0.5);
    }
} // namespace

// Retail: 0x063327f0
Vector ICRSplineSegment::CalculateSplineVector(float t)
{
    // t*t is rounded to float; t^3 multiplies the unrounded t*t by t in double.
    float const t2 = t * t;
    float const t3 = (float)((double)t * t * t);

    Vector result;
    result.x = SplineComponent(P0.x, P1.x, P2.x, P3.x, t, t2, t3);
    result.y = SplineComponent(P0.y, P1.y, P2.y, P3.y, t, t2, t3);
    result.z = SplineComponent(P0.z, P1.z, P2.z, P3.z, t, t2, t3);
    return result;
}

// Retail: 0x06332bb0
Vector ICRSplineSegment::CalculateSplineTangent(float t)
{
    // The 0.001 offset is a double; the shifted t is rounded to float.
    Vector const a = CalculateSplineVector((float)((double)t - 0.001));
    Vector const b = CalculateSplineVector((float)((double)t + 0.001));

    // The differences stay in double, except that the z difference is also rounded to float,
    // and that float is the second factor of z*z and the source of result.z.
    double const dx = (double)b.x - a.x;
    double const dy = (double)b.y - a.y;
    double const dz = (double)b.z - a.z;
    float const dzStored = (float)dz;

    float const invLen = (float)(1.0 / std::sqrt(dz * dzStored + dy * dy + dx * dx));
    Vector result;
    result.x = (float)(dx * invLen);
    result.y = (float)(dy * invLen);
    result.z = dzStored * invLen;
    return result;
}

// Retail: 0x06332c60
void ICRSplineSegment::CalculateArclength()
{
    // The first chord is measured from the raw P0, not from spline(0) == P1.
    float prevX = P0.x, prevY = P0.y, prevZ = P0.z;
    float const step = (float)(1.0 / (double)SampleCount);
    ArcLength = 0.0f;
    for (unsigned i = 1; i <= SampleCount; ++i)
    {
        Vector const v = CalculateSplineVector((float)((double)i * step));
        double const dx = (double)v.x - prevX;
        double const dy = (double)v.y - prevY;
        double const dz = (double)v.z - prevZ;
        prevX = v.x;
        prevY = v.y;
        prevZ = v.z;
        ArcLength = (float)(std::sqrt(dz * dz + dy * dy + dx * dx) * step + ArcLength);
    }
}

// Retail: 0x06332d30
float ICRSplineSegment::GetSplineLength()
{
    // The first chord is measured from P1 here, unlike CalculateArclength.
    float prevX = P1.x, prevY = P1.y, prevZ = P1.z;
    float total = 0.0f;
    for (unsigned i = 1; i <= SampleCount; ++i)
    {
        // As in the original, the parameter is an unsigned integer division, so t is 0 for
        // every step but the last, which is 1.
        Vector const v = CalculateSplineVector((float)(i / SampleCount));
        double const dx = (double)v.x - prevX;
        double const dy = (double)v.y - prevY;
        double const dz = (double)v.z - prevZ;
        prevX = v.x;
        prevY = v.y;
        prevZ = v.z;
        total = (float)(std::sqrt(dz * dz + dy * dy + dx * dx) + total);
    }
    return total;
}

// Retail: 0x06332df0
float ICRSplineSegment::GetTFromPoint(Vector const& point, float startT, float stepT)
{
    // A forward line search: step t while the squared distance to point does not get worse,
    // and return the last accepted t. Can loop forever, as in the original.
    // The first distance sums dx^2 + dz^2 + dy^2 and is stored as float; the loop sums
    // dz^2 + dy^2 + dx^2 and compares the unstored value, stopping only when greater (equal or
    // unordered keeps going).
    Vector const start = CalculateSplineVector(startT);
    double const startDx = (double)start.x - point.x;
    double const startDy = (double)start.y - point.y;
    double const startDz = (double)start.z - point.z;
    float bestDist = (float)(startDx * startDx + startDz * startDz + startDy * startDy);

    float t = startT;
    for (;;)
    {
        float const nextT = t + stepT;
        Vector const v = CalculateSplineVector(nextT);
        double const dx = (double)v.x - point.x;
        double const dy = (double)v.y - point.y;
        double const dz = (double)v.z - point.z;
        double const nextDist = dz * dz + dy * dy + dx * dx;
        if (nextDist > bestDist)
            break;
        bestDist = (float)nextDist;
        t = nextT;
    }
    return t;
}
