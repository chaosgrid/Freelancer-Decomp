// ICRSplineSegment: Catmull-Rom spline evaluation, arc length and parameter search for one
// spline segment.
//
// The segment layout is described in ICRSplineSegment.h; SplineMoveIdea flies along these
// segments.
//
// Retail: Common.dll, class ICRSplineSegment (063327f0..06332df0).

#include "Common/AISteer.h"
#include "Common/ICRSplineSegment.h"

#include <cmath>

// Precision follows the listing: every Vector helper result (scale, negate, add, subtract,
// three-float constructor) is stored as float; values that stay on the x87 stack (chord
// components, sums of squares, the final sum of calculate_spline_vector) are double.

// Helpers local to this file.
namespace
{
    // One component of calculate_spline_vector (FUN_063327f0), in retail's term order:
    //   0.5 * (2*P1 + ((-P0 + P2)*T + ((2P0 - 5P1 + 4P2 - P3)*T2 + (3P1 + -P0 - 3P2 + P3)*T3)))
    // The two inner sums are added before the 2*P1 term; the last add and the * 0.5 run on
    // the stack.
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

Vector ICRSplineSegment::CalculateSplineVector(float t)
{
    // T*T is stored as float (FST); T^3 multiplies the unrounded T*T by T on the stack.
    float const t2 = t * t;
    float const t3 = (float)((double)t * t * t);

    Vector result;
    result.x = SplineComponent(m_P0.x, m_P1.x, m_P2.x, m_P3.x, t, t2, t3);
    result.y = SplineComponent(m_P0.y, m_P1.y, m_P2.y, m_P3.y, t, t2, t3);
    result.z = SplineComponent(m_P0.z, m_P1.z, m_P2.z, m_P3.z, t, t2, t3);
    return result;
}

Vector ICRSplineSegment::CalculateSplineTangent(float t)
{
    // 06332bb0: the 0.001 offset is a double (0639c9f0); the shifted T goes out as float.
    Vector const a = CalculateSplineVector((float)((double)t - 0.001));
    Vector const b = CalculateSplineVector((float)((double)t + 0.001));

    // The differences stay on the stack, except that the z difference is also stored as
    // float (FST) and that float is the second factor of z*z and the source of Result.z.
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

void ICRSplineSegment::CalculateArclength()
{
    // 06332c60. The first chord is measured from the raw P0, not from spline(0) == P1.
    float prevX = m_P0.x, prevY = m_P0.y, prevZ = m_P0.z;
    float const step = (float)(1.0 / (double)m_SampleCount);
    m_ArcLength = 0.0f;
    for (unsigned i = 1; i <= m_SampleCount; ++i)
    {
        Vector const v = CalculateSplineVector((float)((double)i * step));
        double const dx = (double)v.x - prevX;
        double const dy = (double)v.y - prevY;
        double const dz = (double)v.z - prevZ;
        prevX = v.x;
        prevY = v.y;
        prevZ = v.z;
        m_ArcLength = (float)(std::sqrt(dz * dz + dy * dy + dx * dx) * step + m_ArcLength);
    }
}

float ICRSplineSegment::GetSplineLength()
{
    // 06332d30. The first chord is measured from P1 here, unlike calculate_arclength.
    float prevX = m_P1.x, prevY = m_P1.y, prevZ = m_P1.z;
    float total = 0.0f;
    for (unsigned i = 1; i <= m_SampleCount; ++i)
    {
        // Retail quirk: the parameter is an unsigned integer division, so T is 0 for every
        // step but the last, which is 1.
        Vector const v = CalculateSplineVector((float)(i / m_SampleCount));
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

float ICRSplineSegment::GetTFromPoint(Vector const& point, float startT, float stepT)
{
    // 06332df0. A forward line search: step T while the squared distance to Point does not
    // get worse, and return the last accepted T. Can loop forever, as retail.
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
