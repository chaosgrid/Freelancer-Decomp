// ICRSplineSegment, the Catmull-Rom spline segment of the AI path code.
//
// Retail: Common.dll, class ICRSplineSegment.

#pragma once

#include "Common/Exports.h"
#include "Math/Math3D.h"

// ----------------------------------------------------------------------------
// ICRSplineSegment -- a 4-point uniform Catmull-Rom spline segment: P1..P2 is the
// interpolated curve, P0/P3 are the neighboring control points that only shape the
// incoming/outgoing tangent.
//
// Three unrelated objects embed it; its methods touch only its own fields. The copy
// assignment also copies the 8 bytes after SampleCount (Reserved38), which no method touches.
struct COMMON_API ICRSplineSegment
{
    // User-declared so that no implicit move members are generated and exported: the
    // original exports only the copy assignment.
    ICRSplineSegment& operator=(ICRSplineSegment const&) = default;

    Vector P0;             // neighbor control point before the segment
    Vector P1;              // segment start -- CalculateSplineVector(0) == P1
    Vector P2;              // segment end   -- CalculateSplineVector(1) == P2
    Vector P3;              // neighbor control point after the segment
    float ArcLength;        // running accumulated length; written by CalculateArclength()
    unsigned SampleCount;    // numerical-integration sample count; the constructor sets 20

    // Copied by operator=, never touched by the methods.
    unsigned char Reserved38[0x08];

    // Only SampleCount is set; P0..P3, ArcLength and Reserved38 stay uninitialised, so
    // callers must fill in P0..P3 before evaluating the curve.
    ICRSplineSegment() : SampleCount(20) {}

    // Uniform Catmull-Rom basis at t (0 == P1, 1 == P2):
    //   0.5 * ( 2*P1 + t*(P2-P0) + t^2*(2*P0-5*P1+4*P2-P3) + t^3*(-P0+3*P1-3*P2+P3) )
    // ICRSplineSegment.cpp keeps the original's term order and float stores.
    Vector CalculateSplineVector(float t);  // retail: calculate_spline_vector

    // Central-difference tangent: normalize(CalculateSplineVector(t+eps) -
    // CalculateSplineVector(t-eps)), eps == 0.001 (a double).
    Vector CalculateSplineTangent(float t);  // retail: calculate_spline_tangent

    // Sums SampleCount chord lengths (t = i/SampleCount, i in [1, SampleCount]) into
    // ArcLength. As in the original, the first chord starts from the raw control point P0,
    // not from CalculateSplineVector(0) == P1 (compare GetSplineLength).
    void CalculateArclength();  // retail: calculate_arclength

    // Same integration as CalculateArclength, but the running chord starts
    // from P1 and the sum is returned rather than stored.
    float GetSplineLength();  // retail: get_spline_length

    // A coarse one-directional line search, not a closest-point solve:
    // from t = startT step by stepT while the squared distance to point does not get
    // worse, and return the last accepted t. As in the original, it can loop indefinitely
    // if the distance never stops decreasing.
    // retail: get_t_from_point
    float GetTFromPoint(Vector const& point, float startT, float stepT);
};
