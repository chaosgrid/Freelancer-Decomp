// Helpers shared by the AI steering source files, in namespace CmnAiSteer: the fast-length idiom
// and small vector helpers.
//
// Used by common_obstacleavoidance.cpp, common_aiintercept.cpp, common_aifirecontrol.cpp,
// common_airaycast.cpp, common_aisteer.cpp and the face, dodge and spline-move ideas. The small
// ones are inline, the rest are defined in common_aisteer.cpp. Consumers write
// `using namespace CmnAiSteer;` after their includes.
//
// VectorLengthX87 (retail FUN_06347e60) is shared by common_obstacleavoidance.cpp and
// common_sysmgr_timertable.cpp and sits in an anonymous namespace.
//
// Port-only: none of these is an export of retail's Common.dll.

#pragma once

#include "Common/INIReader.h"           // Vector
#include "Common/Csys.h"          // Matrix
#include "Common/IObjInspectImpl.h"         // IObjInspect
#include "Common/SystemManager.h" // SystemManager
#include "Port/BitCast.h"  // BitCast

#include <cmath>
#include <cstring>

namespace CmnAiSteer
{
    // The fast-length idiom ObstacleAvoidance::Update inlines four times (e.g. 062de596):
    // the squared length LenSq stays on the x87 stack, only its float image feeds
    // the 0x5f3759df guess, and the one Newton step plus the final multiply run on the
    // unrounded value: ((1.5f - y*y*LenSq*0.5f) * y) * LenSq == ~sqrt(LenSq).
    inline double InlineFastLength(double lenSq)
    {
        float const lenSqImage = (float)lenSq;
        int bits = BitCast<int>(lenSqImage);
        bits = 0x5f3759df - (bits >> 1);
        float const guess = BitCast<float>(bits);
        double const refined = (1.5f - (double)guess * guess * lenSq * 0.5f) * guess;
        return refined * lenSq;
    }

    inline Vector Sub(Vector const& a, Vector const& b) { return Vector{ a.x - b.x, a.y - b.y, a.z - b.z }; }
    inline Vector Add(Vector const& a, Vector const& b) { return Vector{ a.x + b.x, a.y + b.y, a.z + b.z }; }
    inline Vector Scale(Vector const& a, float s) { return Vector{ a.x * s, a.y * s, a.z * s }; }
    inline float LenSq(Vector const& a) { return a.x * a.x + a.y * a.y + a.z * a.z; }

    // FUN_062c47a0 as retail computes it: (A.z*B.z + A.y*B.y) + A.x*B.x on the x87
    // stack, returned in ST0 unrounded.
    inline double DotZyx(Vector const& a, Vector const& b)
    {
        return ((double)a.z * b.z + (double)a.y * b.y) + (double)a.x * b.x;
    }

    // [-1, 1] clamp of an unrounded x87 cosine, the shape the heading-cone predicates
    // share; NaN survives both tests.
    inline double ClampCos11(double v)
    {
        if (v > 1.0f)
            return 1.0f;
        if (v < -1.0f)
            return -1.0f;
        return v;
    }

    // FaceIdea::Update / DodgeIdea::Update plumbing.
    void RefreshCachedIfacePosition(SystemManager* sys);
    Vector CachedIfacePosition(SystemManager* sys);
    Matrix const* IfaceOrientation(SystemManager* sys);

    // FUN_062e3730, cdecl (Out, Reference, RelDir, UpHint).
    void SteeringFrameFromRelativeDir(Matrix& out, Matrix const& reference, Vector const& relDir, Vector const& upHint);

    // The owner object PathfindManager's ctor and ObstacleAvoidance::AttachOwner query: the
    // watched object behind IBehaviorManager+0xF0 (Watchable - 8), 0 when nothing is
    // watched. Retail re-reads it before every call and dereferences it without a further
    // test.
    inline IObjRW* PathfindOwnerObject(IBehaviorManager const* owner)
    {
        return ObjRwFromWatchable(owner->m_WatchablePtr);
    }
}

namespace
{
    // FUN_06347e60 as retail leaves it in ST0: sqrt((x*x + y*y) + z*z), never rounded.
    double VectorLengthX87(Vector const& v)
    {
        return std::sqrt(((double)(v.x) * v.x + (double)(v.y) * v.y) +
                         (double)(v.z) * v.z);
    }
}

#include "Common/AISteer.h"

// The free AI geometry and steering functions (ray, box and capsule tests, intercept and
// clearance predicates, steering frames), private to Common's AI code.

// ----------------------------------------------------------------------------
// Ray-intersection cluster (0x062df830-0x062dfd80+): pure-math free functions.
// ----------------------------------------------------------------------------

// FUN_062df830. Classic analytic
// ray-sphere intersection: L = SphereCenter - RayOrigin; b = dot(L, RayDir)
// (RayDir assumed unit-length, per retail -- no normalization here);
// disc = Radius^2 + b^2 - dot(L,L); t0 = b - sqrt(disc), t1 = b + sqrt(disc).
// Returns false if disc < 0 (no real root) or both t0 and t1 are negative
// (sphere entirely behind the ray origin). Otherwise returns true and writes
// the nearest non-negative root to *OutT (t0 if t0 >= 0, else t1) -- OutT may
// be null (retail checks before writing). The `t0 >= 0 && t1 < 0` branch is
// unreachable (t1 >= t0) but kept from retail's if-chain.
// Radius is passed by address in retail (callee does FLD [EAX]; callers at
// .text:062d083e / 062dd23c push an address), hence the reference.
bool RaySphereIntersect(Vector const& rayOrigin, Vector const& rayDir, Vector const& sphereCenter, float const& radius, float* outT);

// FUN_062df940. Ray-vs-axis-aligned-box slab test in LOCAL space (box spans
// [-HalfExtent, +HalfExtent] around the local origin) -- the classic
// Kay/Kajiya slab-clipping algorithm, one half-space test per box face (6
// total: +-X, +-Y, +-Z), narrowing [TMin, TMax] in place. TMin/TMax are
// in/out by reference (caller seeds them, e.g. [0, FLT_MAX] for a plain ray).
// Returns false the instant any face test proves the interval empty or the
// ray is parallel to a slab and starts outside it; true otherwise, but ONLY
// if TMin or TMax actually changed from their input values (retail's final
// `local_out == in` guard -- an untouched interval means no face test ever
// tightened it, i.e. degenerate input, not a real hit).
bool RayAABBIntersect(Vector const& localOrigin, Vector const& localDir, Vector const& halfExtent, float& tMin, float& tMax);

// RayOrientedBoxIntersect's *OutHitType.
enum RayBoxHit
{
    RAY_BOX_MISS = 0,
    RAY_BOX_INSIDE = 1,   // the ray origin is inside the box: only the exit point is written
    RAY_BOX_ENTER = 2,    // entered from outside: entry and exit points
};
// FUN_062dfd80. Ray-vs-oriented-box (Box is common_ini.h's OrientedBox; Ghidra
// mistypes it as float). Transforms
// RayOrigin (recentered on the box) and RayDir into box-local space via dot
// products against each axis row, then defers to RayAABBIntersect with
// TMin=0/TMax=FLT_MAX. On a hit, writes:
//   *OutHitType = 2 (entered from outside, TMin > 0): OutPoints[0] = entry
//     point (RayOrigin + TMin*RayDir, WORLD-space RayDir), OutPoints[1] =
//     exit point (RayOrigin + TMax*RayDir).
//   *OutHitType = 1 (ray origin already inside the box, TMin <= 0): retail
//     writes only the exit point, into OutPoints[0]; OutPoints[1] stays stale.
// *OutHitType = 0 and false on a miss. OutPoints must have room for 2
// Vector3s (6 floats) even though only one is guaranteed written.
bool RayOrientedBoxIntersect(Vector const& rayOrigin, Vector const& rayDir, OrientedBox const& box, int* outHitType, Vector* outPoints);

// FUN_062dffd0 (no Ghidra decompile; read from the listing). The helper calls are
// MatrixColumn0/1/2 (FUN_062e0480/FUN_062e04a0/FUN_062d3af0), and local_64..local_2c
// are one OrientedBox plus dot products.
//
// Takes a ray, a Transform and a local-space AABB laid out
// {MinX,MaxX,MinY,MaxY,MinZ,MaxZ} (the same 6-float shape
// TransformedBoxesIntersect takes; the caller at 0x062e47b0 de-interleaves a
// get_bounding_box(Min,Max) pair into it), builds the
// world-space OrientedBox, and runs Eberly's ray-vs-OBB separating-axis test
// (Wild Magic Ray3Box3): three box-axis tests of the form
// `|dot(Diff,A_i)| > Extent_i && dot(Diff,A_i)*dot(Dir,A_i) >= 0`, then three
// cross-axis tests `|dot(Dir x Diff, A_i)| > E_j*|dot(Dir,A_k)| +
// E_k*|dot(Dir,A_j)|`. Any one of them returns false. The box-axis tests
// are the ray form (start outside the slab, heading away), not the segment
// form: there is no `+ |dot(Dir,A_i)|` term.
//
// On a hit it defers to RayOrientedBoxIntersect for the real entry/exit points
// and returns the one nearer the ray origin; a hit-type of 1 (origin already
// inside the box) sets *OutStartsInside and returns that single point.
// *OutStartsInside is cleared up front, so it is written even on false. Retail
// null-checks only that pointer; OutPoint is written unconditionally.
bool RayTransformedBoxNearestHit(Vector const& rayOrigin, Vector const& rayDir,
                                            Transform const& xform, float const* aabbMinMax,
                                            Vector* outPoint, bool* outStartsInside);

// FUN_062e0cf0. Builds an orthonormal basis {Out1, Out2,
// Dir} from a single direction vector Dir (in/out -- normalized in place
// first unless AlreadyNormalized is set), using the classic "zero out
// whichever of X/Y has the LARGER absolute value" single-vector basis
// construction: Out1's other two components are built from
// FastInvSqrt(sum-of-squares) of Z plus whichever of X/Y was KEPT, making
// Out1 unit-length and perpendicular to Dir; Out2 = cross(Dir, Out1)
// completes the basis. Ghidra's extraout_EDX locals are just Dir. Only caller is
// RaySegmentCapsuleIntersect.
void BuildPerpendicularBasis(Vector* out1, Vector* out2, Vector* dir, bool alreadyNormalized);

// FUN_062e0e10. Ray vs capsule: a constant-radius cylinder over axis range [0, |SegDir|]
// plus a sphere at each end (same shape as PointInCapsule).
//
// Builds an orthonormal (Basis1, Basis2, UnitAxis) frame via
// BuildPerpendicularBasis above, projects RayDir and (RayOrigin-SegStart)
// into it, and:
//   * If the ray is (near-)parallel to the axis (|dot(UnitAxis,RayDir)| >= 1):
//     degenerates to testing whether the ray's (fixed) lateral offset is
//     within Radius, writing both axis-crossing t's (0/2 hits only).
//   * Otherwise solves the constant-radius lateral (infinite-cylinder)
//     quadratic; each root is kept only if its axis-coordinate falls in
//     [0, Height] (Height = |SegDir| approximated as FastInvSqrt(x)*x).
//   * Falls through (whether the lateral test produced 0 or 1 valid roots --
//     2 already returns immediately) to test both end-cap spheres (centered
//     at SegStart and SegStart+SegDir, both radius Radius), each root
//     accepted only on the correct outward-facing side (axis-coordinate <= 0
//     for the SegStart cap, >= Height for the far cap) so it doesn't overlap
//     the cylinder body's own already-covered range.
// Returns the total hit count (0/1/2), writing that many t-values (ray
// parameter, i.e. HitPoint = RayOrigin + t*RayDir) into OutT in the exact
// order retail produces them (lateral roots first, then end-cap roots) --
// this order matters, see RaySegmentCapsuleFirstHit below.
int RaySegmentCapsuleIntersect(Vector const& rayOrigin, Vector const& rayDir, float radius,
                                           Vector const& segStart, Vector const& segDir, float* outT);

// FUN_062e1330. Thin wrapper: calls RaySegmentCapsuleIntersect, then walks its OutT[]
// results in order and keeps RayOrigin + t*RayDir for the first t >= 0.0. Retail
// computes later hits too but writes them to a dead stack slot. Returns true iff at
// least one t >= 0.0 was found.
bool RaySegmentCapsuleFirstHit(Vector const& rayOrigin, Vector const& rayDir, float radius,
                                           Vector const& segStart, Vector const& segDir, Vector* outPoint);

// FUN_062e1410. Classic point-vs-capsule test: Capsule is a
// 7-float record {Radius, SegStart(3), SegDir(3), SegDir NOT unit -- its own
// squared length is the segment's parameterization denominator}. Projects
// Point onto the segment, clamping to the near endpoint (t<0, i.e. the dot
// product gate fails) or far endpoint (t>1, i.e. dot >= SegDir's squared
// length) exactly like a standard closest-point-on-segment routine, then
// compares the squared distance from Point to that closest point against
// Radius^2.
bool PointInCapsule(Vector const& point, float radius, Vector const& segStart, Vector const& segDir);

// FUN_062e1630. Dot product of two Vector3s clamped to [-1, 1] (the guard before an
// acos). Returns double: retail leaves the value in ST0 unrounded.
double ClampedDot3(Vector const& a, Vector const& b);

// FUN_062e18f0. Classic continuous (swept) sphere-vs-sphere
// earliest-time-of-impact test over a single linear time step: sphere A
// moves from A0 to A1 (radius RadiusA), sphere B moves from B0 to B1 (radius
// RadiusB). RelPos0 = B0-A0, RelVel = (B1-B0)-(A1-A0) (relative displacement
// over the step); solves |RelPos0 + t*RelVel|^2 = (RadiusA+RadiusB)^2 for the
// smaller root of the resulting quadratic. Already-overlapping-at-t=0 short-
// circuits to *OutT=0/true. A near-zero relative-velocity-squared (<0.01) or
// negative discriminant reports *OutT=-1/false (no collision this step).
// Returns false (with a valid *OutT) if the computed earliest-impact t itself
// is negative (the collision, if any, already happened before this step).
bool SweptSphereCollisionTime(float radiusA, Vector const& a0, Vector const& a1,
                                          float radiusB, Vector const& b0, Vector const& b1, float* outT);

// ----------------------------------------------------------------------------
// BearingAngleToIface / BearingAngleToPoint -- FUN_062e1aa0 / FUN_062e1c90.
//
// Both return fabs(acos(clamp(Dot, -1, 1))) where Dot is the normalised
// (Self centre - comparison point) dotted with column 2 of Self's get_transform()
// (+8/+0x14/+0x20, not negated). The centre is IObjInspect slot 0x2c's Vector
// out-parameter, inlined in the GetIfacePositionOrZero shape. A null Self (or, for
// the Iface variant, a null Target) returns 0.0 (DAT_06399408).
//
// Both return DOUBLE: the FABS result is left unrounded in ST0, and every retail
// caller FCOMPs it directly (062c8e96, 062c8fae, 062c9f3b, 062ca8dd, 062d5422,
// 062d55fe, 062d631e).
//
// The two inline normalisations are NOT the same and neither is VecNormalize3:
//   * Iface: inverse = 1.0f/Len kept unrounded; x and y FSTP'd to float, z left on
//     the stack.
//   * Point: inverse FSTP'd to float, all three products left on the stack.
// The dot is (z*m22 + y*m12) + x*m02 in both, FSTP'd to float before the clamp.
//
// BearingAngleToIface additionally queries Target's centre (first, before Self's).
double BearingAngleToIface(IObjInspect const* self, IObjInspect const* target);

// Ghidra counts one parameter; the point is read at 062e1d02 (entry ESP + 8), and all
// three callers push two dwords.
double BearingAngleToPoint(IObjInspect const* self, Vector const& comparisonPoint);

// ----------------------------------------------------------------------------
// BuildOrientationBasis / TransformedBoxesIntersect (0x062e0000-0x06301280).
// OBBIntersect, OrientedBox and the Vec*3 primitives they use are in common_ini.h.
// ----------------------------------------------------------------------------

// FUN_062e1f40. "Look-at" orthonormal basis builder: given a Forward
// direction and an optional Up hint, builds Out as [Right | Up' | Z] (column 0 =
// Right, column 1 = the re-orthogonalized Up, column 2 = Z), where Z =
// normalize(-Forward).
//
//   * If Forward is near-zero (|Forward|^2 < 0.0001, DAT_0639c2b8), Out stays
//     the all-zero matrix retail fills up front.
//   * If UpHint is supplied and is not within ~2.56 degrees of parallel to Z
//     (|dot(UpHint,Z)| < 0.999): Right = normalize(cross(UpHint, Z)), and
//     Up' = cross(Z, Right), not re-normalized.
//   * Otherwise (UpHint is null, or too close to parallel with Z): retail falls
//     back to Reference's own column 0/1 (C0/C1, via MatrixColumn0/1) to rebuild
//     an orthogonal basis via Gram-Schmidt, picking C0 or C1 depending on which
//     is further from parallel with Z, then sign-flipping the result to stay
//     consistent with Reference's own column 1 (near-parallel-to-C1 branch,
//     rebuilt from C0) or column 0 (otherwise, rebuilt from C1); the .cpp has the
//     per-branch details.
//
// Reference is dereferenced without a null check in the fallback; UpHint is the only
// nullable input.
void BuildOrientationBasis(Matrix& out, Matrix const& reference, Vector const& forward, Vector const* upHint);

// FUN_062e2630. Ghidra's unaff_EBX / unaff_retaddr are Reference / SpreadAngle; all five
// callers clean 0x10 bytes (Out is the hidden return pointer, returned in EAX).
// Observed arguments: SpreadAngle is the literal 0x3e490fdb (pi/16) at three of
// the five sites and a caller variable at the other two; BankAngle is 0.0f at
// three sites and a caller value at two.
//
// Algorithm:
//   1. Quat0 = MatrixToQuaternion(*Reference)                    [+0x50]
//   2. Quat1 = {cos(SpreadAngle/2), RandomVector(1.0f) * (sin(SpreadAngle/2) /
//      |RandomVector|)} -- a rotation of SpreadAngle about a uniformly random
//      axis. The 0.5f is DAT_0639c13c; the magnitude uses a real FSQRT, not the
//      clearance cluster's FastInvSqrt idiom, and the divide is unguarded.
//   3. Frame = QuaternionToMatrix(MulQuat(Quat0, Quat1))         [+0x18, +0x54]
//   4. Forward = -column2(Frame) (Frame[0][2]/[1][2]/[2][2], negated).
//   5. BuildOrientationBasis(Frame, WorkingCopyOfFrame, Forward, &UpHint), then
//      the returned frame is copied back over the working copy. Retail needs the
//      copy only because it aims Out at Frame's own storage.
//   6. Finally *Out = the working frame, and EAX = Out.
//
// The branch gate is `BankAngle > 0.0f` (DAT_06399408 == 0.0f). When it holds, UpHint
// is Reference's column 1 and a random-signed roll of BankAngle follows; otherwise
// UpHint is (0, 1, 0) and no roll happens. UpHint is never null here.
// The roll loops over Frame's three rows rotating each (col0, col1) pair -- a roll
// about local Z that leaves column 2 (Forward) untouched.
//
// Retail dead code kept: the sign draw is `if (rand() * (1/32768) < 0.0f) BankAngle =
// -BankAngle` (DAT_063997d0 == 1/32768). rand() is never negative, so the roll is
// always positive (the intent was likely "< 0.5f").
Matrix* BuildRandomSpreadFrame(Matrix& out, Matrix const& reference,
                                          float spreadAngle, float bankAngle);

// FUN_062e0a60. Builds two OrientedBox values, one per (Transform, local-space AABB)
// pair --
//   Center     = TransformXform(Xform, AabbMin + AabbHalfExtent)   (world space)
//   axisX/Y/Z  = Xform.Rotation's raw columns 0/1/2 (MatrixColumn0/1/2, no flip)
//   HalfExtent = per-axis |max-min|/2 of the AABB
// -- then calls OBBIntersect on the pair. AabbMinMax is 6 floats laid out
// {MinX,MaxX,MinY,MaxY,MinZ,MaxZ} (retail reads exactly this pattern: fields
// 0/2/4 as the min corner, |field[2k+1]-field[2k]| as the half-extent).
// TransformXform is FUN_06299880 (thiscall on the Transform, hidden Dst, Vector const&).
bool TransformedBoxesIntersect(Transform const& xformA, float const* aabbA, Transform const& xformB, float const* aabbB);

// ---------------------------------------------------------------------------
// Intercept-clearance cluster (0x062e4350-0x062e4ea0), common_aiintercept.cpp. Every
// "Elem" is an AITarget (common_systemmanager.h): the
// own ship's SystemManager::m_SelfTarget or an element of the timer table's target
// vector. The clearance is the distance between two cached centres minus the sum of
// the cached radii, clamped to >= 0, through retail's inlined fast-length idiom; when
// the 0x30000 type bits are missing retail falls back to EstimateLeadInterceptDistance.
bool IsWithinInterceptRange(AITarget* elem, AITarget* target, float threshold); // FUN_062e4350
double GetInterceptClearance(AITarget* elem, AITarget* target); // FUN_062e4d00 (same body minus the threshold compare; ST0 return)

// FUN_062e4500. Sibling of IsWithinInterceptRange for callers that hold only the
// target's interface: it re-queries TargetIface's flags every call (no 0x7d cache), and
// TargetFlags&0x207 alone also passes the gate. Details in common_aiintercept.cpp.
bool IsWithinInterceptRangeOfIface(AITarget* elem, IObjInspect const* targetIface, float threshold); // FUN_062e4500

// FUN_062e4bb0. Same body as IsWithinInterceptRangeOfIface, returning the clamped
// clearance instead of comparing it (Ghidra shows both parameters "<UNASSIGNED>"
// because their home slots are reused as scratch). MoveIdea::Update reaches it through
// NavInterceptClearanceOfIface. Returns double: retail leaves the clearance in ST0.
double GetInterceptClearanceOfIface(AITarget* elem, IObjInspect const* targetIface); // FUN_062e4bb0

// FUN_062e53e0, __cdecl, nine call sites.
//
// The whole body is one predicate: take the unit direction from `Iface`'s own
// physical centre to `Point`, dot it against `Iface`'s heading (the NEGATED
// column 2 of its get_transform(), i.e. the axis this module's LookMatrix calls
// "forward"), clamp the dot into [-1, 1], and return whether it is strictly
// below `CosThreshold`. In other words: is `Point` outside the cone of half-
// angle acos(CosThreshold) around where `Iface` is pointing.
// Retail reuses the Iface argument slot as get_physical_radius's Radius out-param.
//
// Two retail shapes kept as read:
//   * get_physical_radius returning NON-zero makes retail call get_id()
//     (slot 0x20) and DISCARD the result, then use a zero centre -- the filled
//     centre is used only on the ZERO return (062e53fd/062e5423).
//   * The near-zero guard is on the length AFTER the sqrt, against
//     .rdata:DAT_0639e6b8 == 0x3c23d70a == 0.01f, and a shorter separation
//     yields a zero direction (hence a zero dot), not an early out.
bool IsPointOutsideHeadingCone(Vector const& point, IObjInspect const* iface,
                                          float cosThreshold); // FUN_062e53e0

// FUN_062e5190. All four callers clean 0xc, so it takes three arguments (Ghidra lists
// two; see the .cpp for where the third is read).
//
// The two-object sibling of IsPointOutsideHeadingCone: `Elem` is the nav block
// (its owner at +0x84, its refresh byte at +0x7e and its cached centre/radius at
// +0x0c/+0x18, exactly as in IsWithinInterceptRangeOfIface), and the cone
// belongs to `TargetIface`. Returns true only when BOTH hold:
//   * the two objects' headings point the same way (their dot is > 0), and
//   * the unit direction from TargetIface's centre to Elem's centre, dotted
//     against TargetIface's heading and clamped into [-1, 1], is strictly below
//     CosThreshold.
// A null TargetIface degenerates both terms to zero, which fails the first test.
bool IsAlignedAndOutsideHeadingCone(AITarget* elem, IObjInspect const* targetIface,
                                    float cosThreshold); // FUN_062e5190

// FUN_062e4660. Elem is an AITarget, TargetIface the other
// object's IObjInspect. Refreshes Elem's bounding-box corner cache (+0x7f,
// FUN_062e4910) and its PosValid cache, casts a ray from Elem's surface point
// (frame translation + unit direction * cached radius) towards the target's
// position and intersects it with the target's oriented archetype box
// (FUN_062dffd0). Returns, in ST0 (double): 0 when the ray starts inside the
// box, the fast length to the nearest hit, or on a miss the fast length from
// Elem's frame translation to the target's physical centre (radius unused).
double EstimateLeadInterceptDistance(AITarget* elem, IObjInspect const* targetIface); // FUN_062e4660

// FUN_062e4ea0. Distance from Elem's cached position to an arbitrary world
// Point, minus Elem's cached radius -- unclamped (may be negative), and using
// a real sqrtf rather than the FastInvSqrt idiom of IsWithinInterceptRange.
// Retail re-checks the PosValid guard a second time (dead, kept).
// Returns the ST0 value unrounded (double); callers FCOMP / FSTP it themselves.
double GetSignedRadialClearanceToPoint(AITarget* elem, Vector const& point); // FUN_062e4ea0

// FUN_062e4f60. Argument order from the caller at 0x062e78df (PUSH 0; PUSH SelfElem;
// PUSH CandidateElem): the first argument is the candidate, the second the reference.
// Retail reuses Reference's stack slot as scratch for the heading dot.
//
// Returns true iff BOTH of:
//   1. dot(RefForward, TargetForward) > 0.0f -- the two objects' facings
//      point into the same half-space. Retail builds each forward vector as
//      MatrixColumn2 of the object's own get_transform (slot +0x0C) and runs
//      it through Vector::operator- (0x062c5a70) first; negating both sides leaves
//      the dot product unchanged, so the port skips the two negations.
//   2. dot(normalize(TargetPos - RefPos), -RefForward) < CosThreshold, with
//      the cosine clamped to [-1, +1]. At the one live call site
//      CosThreshold is 0.0f, i.e. "the target is in the reference's forward
//      half-space". A direction shorter than 0.01f degenerates to the zero
//      vector (retail's own epsilon branch at 0x062e5079), which makes the
//      dot product 0.0f and therefore fails a 0.0f threshold.
// Both objects' cached positions are refreshed through the usual m_PosValid /
// get_physical_radius idiom before step 2.
bool IsTargetCoAlignedAndAhead(AITarget* target, AITarget* reference, float cosThreshold); // FUN_062e4f60

 // FUN_062e6a80

// FUN_062e6070, __cdecl. Ghidra's unaff_ESI / unaff_retaddr are the m_CachedRadius local
// and the Target argument slot, which retail reuses as get_atmosphere_range's out-param.
//
// The AITarget sibling of Behavior_GetIfaceMaxScalarAttribute (FUN_062e6010,
// common_behavior.cpp): where that one re-queries the interface
// every call, this one goes through the record's m_PosValid cache. Returns the
// larger of the object's physical radius (+0x18, refreshed through the same
// slot-11 get_physical_radius guard RefreshPos uses) and its atmosphere range
// (slot 80, +0x140). The compare is strictly-greater, so a tie -- and an
// unordered compare -- yields the radius.
float GetAITargetEffectiveRadius(AITarget* target); // FUN_062e6070

// FAiTargetList, a.k.a. SystemManagerTimerTable (common_systemmanager.h) --
// SystemManager+0x34. Forward-declared rather than included: the type carries
// an 0xB0-byte blob that is really this file's own SustainedThresholdTimer, so
// common_systemmanager.h deliberately does not include common_aisteer.h and
// the dependency must not be closed in the other direction either.
struct SystemManagerTimerTable;

 // FUN_062e7a30

// FUN_062e6150. Negated direction/basis-row vector fetched through
// Iface's vtable slot 0xc; zero-fills on null Iface.
void GetNegatedIfaceDirection(Vector* outDir, IObjInspect const* iface);

// FUN_062e61a0: |IObjInspect::get_velocity()| of Iface, 0.0f on null Iface.
// Returns double: retail leaves the FSQRT result on the x87 stack (no FSTP to a float
// before the RET), and every caller compares that unrounded value.
double GetIfaceVectorMagnitude(IObjInspect const* iface);

// FUN_062e4910, __cdecl. Ghidra recovered two of four parameters (unaff_EBX is Xform,
// unaff_retaddr is OutCorners). Sole caller is EstimateLeadInterceptDistance, which
// passes Elem+0x1C as OutCorners. EAX at return is incidental.
//
// It writes the eight corners of the axis-aligned box [Min, Max], each pushed
// through CI3DMathEngine::TransformXform (slot +0x28), in a plain 3-bit order with
// X as the high bit and Z as the low one. Retail inlines the DAT_063fca48 singleton
// init in each of the eight blocks.
//
// So AITarget+0x1C..+0x7C is an eight-Vector cache of world-space bounding-box
// corners, guarded by +0x7F (alongside +0x7C RangeValid, +0x7D FlagsValid, +0x7E
// PosValid).
void TransformBoundingBoxCorners(Transform const& xform, Vector const& minimum,
                                            Vector const& maximum, Vector* outCorners); // FUN_062e4910

// FUN_062e55b0, __cdecl (Out is the hidden struct return). Ghidra recovered one of three
// parameters: unaff_EBP is Elem (used only as *(Elem+0x84)), unaff_ESI is Target, and
// unaff_retaddr is Target's slot reused as scratch. Sole caller passes
// SystemManager+0x14FC as Elem and SystemManagerTimerTable::FindClosestObstacleToAvoid's result as Target.
//
// What it computes -- a lateral dodge direction, in world space:
//   1. Target->get_physical_radius(Radius, Centre) [+0x2c]. The radius is never
//      read again: retail dead code.
//   2. LocalPos = InverseTransform(Elem's own Transform, Centre) [+0x3c], i.e.
//      the obstacle's centre in the Elem's local frame.
//   3. If |LocalPos| < 1e-5 (the DOUBLE at .rdata:0639f418), give up and answer
//      with the local +X axis, (1,0,0).
//   4. Target->get_archetype_extents(Min, Max) [+0x28], then classify the box:
//      HorizontalHalf = ((Max.x-Min.x) + (Max.z-Min.z)) * 0.5 in DOUBLE
//      precision (.rdata:0639df88), VerticalExtent = Max.y-Min.y.
//      bFlatObstacle = HorizontalHalf/VerticalExtent > 2.0; bTallObstacle is the
//      reciprocal test. Mutually exclusive by construction.
//   5. bFlatObstacle squashes the local X (right) component by 0.3
//      (.rdata:063a0788) before renormalising, which biases the dodge towards
//      going over/under a wide flat obstacle; bTallObstacle squashes the local Y
//      (up) component instead, biasing towards going around a tall one. On the
//      tall path retail rescales only Y and X and leaves Z alone -- an asymmetry
//      that is reproduced as-is (it cannot change the answer, since Z is
//      discarded in step 6).
//   6. Direction = normalize2D(-X, -Y) with Z forced to exactly zero (retail
//      multiplies the reciprocal by .rdata:06399408 == 0.0f to get it).
//   7. Result = Rotate(Elem's Transform, Direction) [+0x30] -- rotation only, no
//      translation, so this stays a pure direction.
// Freelancer's local frame is X=right, Y=up, Z=forward, so step 6 is a purely
// lateral sidestep away from the obstacle -- consistent with the caller being on
// the obstacle-avoidance path.
Vector* ComputeShapeBiasedAvoidDirection(Vector* out, AITarget* elem, IObjInspect* target); // FUN_062e55b0

// FUN_062e5c00, __cdecl. Ghidra recovered one of four parameters; its unaff_ESI is the
// default-1.0f return slot, unaff_EBX the Radius out-param, unaff_retaddr / (float)param_1
// the third / fourth parameters, and -(float)pfVar2 is -TurnRadius. Callers 062d563f
// (passes cached *(Obj+0x60) / *(Obj+0x5c) as the speeds) and 062ddb91.
//
// What it computes -- a steering cost in radians for reaching Point:
//   1. Frame = Iface->get_transform(), with its translation REPLACED by the
//      object's centre of mass from get_physical_radius. (Retail dispatches slot
//      +0x10, get_orientation, but copies a full Transform; sound only because
//      slots 3 and 4 fold to one implementation. The port calls get_transform().)
//   2. Bail (returning 1.0f) unless 0.01f < |Point - Centre| < max(Radius*5,100)
//      (.rdata:0639e6b8 = 0.01f, 063a078c = 5.0f, 0639fb58 = 100.0f).
//   3. TurnRadius = LinearSpeed / AngularSpeed, where a zero argument means "not
//      cached" and is refilled from get_angular_speed_XY(0,1) [+0xf0] and
//      get_speed(1.0f, THRUST_EQUIP_ENGINE) [+0xd8] respectively. Bail unless
//      TurnRadius > 0.01f.
//   4. The two turn-circle centres: TransformXform(Frame, (+/-TurnRadius,0,0))
//      through the 3DMathEngine singleton (slot +0x28).
//   5. Bail unless Point lies INSIDE the nearer circle (min centre distance <
//      TurnRadius) -- i.e. only unreachable-without-turning-away targets cost
//      anything.
//   6. Result = max(dot(normalize(Point-Centre), -column2(Frame)), 0)^2
//               * MinCentreDist * AngularSpeed / LinearSpeed.
//      The exponent at .rdata:0639c420 is the double 2.0, so retail's _CIpow is
//      a square. The trailing factor has units of radians.
// Retail dead code kept: get_throttle's out-parameter is written and never read.
// The result stays in ST0 unrounded in retail and the MoveIdea caller compares it
// before rounding (062d5644), so the port returns double.
double EstimateTurnCircleApproachCost(IObjInspect* iface, Vector const& point,
                                      float angularSpeed, float linearSpeed); // FUN_062e5c00

// FUN_062e6200. Iface->get_type() (IObjInspect slot +0x88), or 0 on null Iface or
// failure. Retail reuses its own argument slot as the out-param (Ghidra's unaff_retaddr).
// Callers mask the result: 0x3 in FindObjectDockingAtBase, 0x30000 in
// BuzzBehavior::EvaluateReadiness, 0x7f0000 in DockBehavior/FollowBehavior::
// CheckClearanceProgress.
unsigned GetObjectTypeOrZero(IObjInspect const* iface); // FUN_062e6200

// FUN_062e7400 is SystemManagerTimerTable::FindObjectDockingAtBase (common_systemmanager.h):
// given a moon/planet (type & 0x3), walks the IObjDB for docking rings (TypeMask 0x20)
// and returns the one whose get_dock_target() equals the base's get_base() id -- the
// fallback DockBehavior::RecomputeApproach uses when a planet has no dock hardpoints.

// FUN_062e3460. cdecl, four arguments, returns
// bool in AL. "Build a perpendicular frame with angle-threshold rejection":
// false if |Direction|^2 < 1e-5 (double DAT_0639f418); NegDir =
// normalize(-Direction) (zero when its length is not above 0.01f); false if
// OutFrame is null; Reference defaults to (0,1,0); false if
// |clamp(dot(NegDir, Reference), -1, 1)| is not below DotThreshold. Otherwise
// Right = normalize(cross(Reference, NegDir)), Up = cross(NegDir, Right), and
// OutFrame = [Right | Up | NegDir] (column 0 at +0/+0xc/+0x18, column 1 at
// +4/+0x10/+0x1c, column 2 through MatrixSetColumn2 / FUN_062e3710).
// OutFrame is left untouched on every rejection.
bool BuildPerpendicularFrame(Vector const& direction, Matrix* outFrame, float dotThreshold, Vector const* reference);

// FUN_062e2c00. 3DMathEngine-singleton wrapper (DAT_063fca48 lazy init): returns
// MathEngine->vtable[0x2c](&Result, &M, &V), i.e. TransformMatrix. M is the Matrix*
// from the iface's slot 0xc at ComputeBankedSteeringFrame's call site.
Vector TransformVectorByMatrix(Matrix const& m, Vector const& v);

// FUN_062e2c70 (no Ghidra pseudocode; common_aisteer.cpp carries the hand trace,
// .rdata constants and the nine __cdecl arguments).
//
// Out = (m_P0 + m_P1) * Ratio + m_P2 * ZFactor, where m_P0/m_P1/m_P2 are Command's scalar
// projections onto Obj's own orientation columns, Ratio scales the pitch/yaw
// plane by how far Obj still has to turn (clamped by the throttle it can
// actually deliver there), and ZFactor scales the roll axis. With Obj == null
// the whole body collapses to Out = Command. Returns &Out, matching retail's
// EAX-on-exit, which every call site consumes.
//
// Obj is the caller's own bound Object (this->0x4), an IObjInspect; the six slots it
// touches (0x8, 0xc, 0x50, 0xe4, 0xec, 0xf8) are ordinary IObjInspect getters.
//
// ReferenceAngle and the bank flag come straight from the call sites (0.35f and
// true at 062d72ee, this->0x98 and true at 062d731b). TurnAngle is an acos
// result on the angle path and a literal 0.0f on the other, and the body
// special-cases exactly that 0.0f.
Vector* LimitAxisThrottleForTurn(Vector& out, IObjInspect const* obj, Vector command,
                                            Matrix const* targetFrame, float turnAngle,
                                            float referenceAngle, bool bankBlend);

// ----------------------------------------------------------------------------
// FUN_062e8e60 is ThrustManager::BlendNudgeDirection (common_systemmanager.h,
// common_thrustmanager.cpp). Retail callers: DodgeIdea::Update (062d849e) and
// PathfindManager (062dd8f7).

// ----------------------------------------------------------------------------
// ComputeBankedSteeringFrame -- FUN_062e37e0, cdecl, caller cleans 0x14.
//
// Elem is the SystemManager+0x14FC view (IObjInspect at Elem+0x84, cached
// get_type flags at Elem+8, their valid byte at Elem+0x7d). TargetDir is the
// desired facing, WorkingFrame (in/out) the ship's orientation, BankVector
// (in/out) the bank state, Mode selects whether BankVector is first taken
// into the iface's local frame (TransposeTransform) or used as is.
//
// Returns false without touching WorkingFrame / BankVector when the flags
// lack bit 0x30000 or (Mode != 0) the frame is already within 0.98 of the
// iface forward. Otherwise WorkingFrame is always rebuilt by
// BuildOrientationBasis and BankVector re-expressed through the iface
// transform; the return value says whether the steer branch ran (TargetDir
// not within 0.999 of the iface forward, and not behind the iface up axis
// unless the object is the player). The .cpp has the section-by-section addresses.
bool ComputeBankedSteeringFrame(AITarget* elem, Vector const& targetDir, Matrix& workingFrame, Vector& bankVector, unsigned char mode);

// LAB_062d9d00 is SplineMoveIdea::Update (SplineMoveIdea.h, common_splinemoveidea.cpp).

// SustainedThresholdTimer (FUN_062e6a20) is declared in common_systemmanager.h, next to the
// timer table that holds eleven of them.

// FUN_062e60e0 (Ghidra's unaff_ESI is an artifact). Leaf helper with ~21 callers:
// fetches a position through Iface's vtable slot 0x2c (this, void** UnusedOut,
// Vector* Out); the middle out-param lands in the stack copy of Iface and is never
// read. If Iface is null, or the call returns non-zero (after which slot 0x20 is also
// called), *OutPos is zero-filled.
void GetIfacePositionOrZero(Vector* outPos, IObjInspect const* iface);

// The AI fire-control functions FUN_062ea050..FUN_062ebb10 are members of
// SystemManagerGunGroupManager / CmDropperWatcher (common_systemmanager.h); their
// definitions are in common_aifirecontrol.cpp. FUN_062e8400 is
// SystemManagerTimerTable::HasTargetInForwardArc (common_sysmgr_timertable.cpp).

// FUN_062eb020. A thiscall helper on a Transform, RET 8: *Out = the math engine's
// InverseTransform (+0x3c) of *In by *Self (through a 12-byte local); returns Out.
Vector* TransformInversePoint(Transform const* self, Vector* out, Vector const* in);

// The SystemManager+0x1364 block's ctor / Update / SetFormationLeader / SetFollowLeader /
// SyncFormationLeader (FUN_062ebbc0 / 062ebcb0 / 062ec870 / 062ec970 / 062ec6b0) are
// FormationLeaderState members (common_systemmanager.h, common_sysmgr_formationleader.cpp).

// FUN_062d76d0. rand()-weighted 4-way state picker: State[0] is
// the current 1..4 tag (the entry matching it is treated as 0 rather than
// re-read -- "don't re-pick the current state"), State[1..4] are 4 float
// weights. Draws `rand() * (1/32768) * (sum of the masked weights)` and walks
// a cumulative-threshold ladder to land on a new 1..4 tag, writes it back to
// State[0] and returns it. Used by DodgeIdea::Update's case-0 axis picker.
int GenericWeightedPick(int* state);
