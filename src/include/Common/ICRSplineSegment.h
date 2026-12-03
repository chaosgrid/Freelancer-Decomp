// ICRSplineSegment, the Catmull-Rom spline segment of the AI path code.
//
// Retail: Common.dll, class ICRSplineSegment.

#pragma once

#include "Common/Exports.h"
#include "Math/Math3D.h"

// ----------------------------------------------------------------------------
// ICRSplineSegment -- 0x063327e0-0x06332eab. A 4-point uniform Catmull-Rom
// spline segment: m_P1..m_P2 is the interpolated curve, m_P0/m_P3 are the neighboring
// control points that only shape the incoming/outgoing tangent.
//
// Retail embeds it at outer+0xc6, +0xd2 and +0x348 of three unrelated objects; its six
// methods touch only its own fields.
//
// Size 0x40: operator= (0x062830a0) is COMDAT-folded with
// pub::AI::Personality::GunUseStruct::operator= (sizeof 0x40, a 16-dword copy), so the
// type has 8 bytes past m_SampleCount that no method touches (Reserved38).
struct COMMON_API ICRSplineSegment
{
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    ICRSplineSegment& operator=(ICRSplineSegment const&) = default;

    Vector m_P0;              // +0x00  neighbor control point before the segment
    Vector m_P1;              // +0x0C  segment start -- calculate_spline_vector(0) == m_P1
    Vector m_P2;              // +0x18  segment end   -- calculate_spline_vector(1) == m_P2
    Vector m_P3;              // +0x24  neighbor control point after the segment
    float m_ArcLength;        // +0x30  running accumulated length; written by calculate_arclength()
    unsigned m_SampleCount;    // +0x34  numerical-integration sample count; ctor sets it to 20

    // +0x38 .. +0x3F: implied by the operator= fold (which copies them), never touched by
    // the six methods.
    unsigned char Reserved38[0x08];

    // 0x063327e0. Retail only sets m_SampleCount; m_P0..m_P3/m_ArcLength/Reserved38 stay
    // uninitialized, so callers must fill in m_P0..m_P3 before evaluating the curve.
    ICRSplineSegment() : m_SampleCount(20) {}

    // 0x063327f0. Uniform Catmull-Rom basis at T (0 == m_P1, 1 == m_P2):
    //   0.5 * ( 2*m_P1 + T*(m_P2-m_P0) + T^2*(2*m_P0-5*m_P1+4*m_P2-m_P3) + T^3*(-m_P0+3*m_P1-3*m_P2+m_P3) )
    // Terms in retail's order and stores (ICRSplineSegment.cpp).
    Vector CalculateSplineVector(float t);  // retail: calculate_spline_vector

    // 0x06332bb0. Central-difference tangent: normalize(calculate_spline_vector(T+eps) -
    // calculate_spline_vector(T-eps)), eps == 0.001 (double at .rdata:0639c9f0).
    Vector CalculateSplineTangent(float t);  // retail: calculate_spline_tangent

    // 0x06332c60. Sums m_SampleCount chord lengths (T = i/m_SampleCount, i in [1, m_SampleCount])
    // into m_ArcLength. Retail quirk kept: the first chord starts from the raw control point
    // m_P0, not from calculate_spline_vector(0) == m_P1 (compare get_spline_length).
    void CalculateArclength();  // retail: calculate_arclength

    // 0x06332d30. Same integration as calculate_arclength, but the running chord starts
    // from m_P1 and the sum is returned rather than stored.
    float GetSplineLength();  // retail: get_spline_length

    // 0x06332df0. A coarse one-directional line search, not a closest-point solve:
    // from T = StartT step by StepT while the squared distance to Point does not get
    // worse, and return the last accepted T. Like retail, it can loop indefinitely if
    // the distance never stops decreasing.
    // retail: get_t_from_point
    float GetTFromPoint(Vector const& point, float startT, float stepT);
};

static_assert(offsetof(ICRSplineSegment, m_P0) == 0x00, "ICRSplineSegment+0x00 P0");
static_assert(offsetof(ICRSplineSegment, m_P1) == 0x0c, "ICRSplineSegment+0x0c P1");
static_assert(offsetof(ICRSplineSegment, m_P2) == 0x18, "ICRSplineSegment+0x18 P2");
static_assert(offsetof(ICRSplineSegment, m_P3) == 0x24, "ICRSplineSegment+0x24 P3");
static_assert(offsetof(ICRSplineSegment, m_ArcLength) == 0x30, "ICRSplineSegment+0x30 ArcLength");
static_assert(offsetof(ICRSplineSegment, m_SampleCount) == 0x34, "ICRSplineSegment+0x34 SampleCount");
static_assert(offsetof(ICRSplineSegment, Reserved38) == 0x38, "ICRSplineSegment+0x38 Reserved38");
static_assert(sizeof(ICRSplineSegment) == 0x40, "ICRSplineSegment sizeof 0x40");
