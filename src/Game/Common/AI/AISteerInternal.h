// Helpers shared by the AI steering source files, in namespace CmnAiSteer: the fast-length idiom
// and small vector helpers.
//
// Used by ObstacleAvoidance.cpp, AIIntercept.cpp, AIFireControl.cpp,
// AIRaycast.cpp, AISteer.cpp and the face, dodge and spline-move ideas. The small
// ones are inline, the rest are defined in AISteer.cpp. Consumers write
// `using namespace CmnAiSteer;` after their includes.
//
// None of these is exported from Common.dll.

#pragma once

#include "Common/INIReader.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/SystemManager.h"
#include "Port/BitCast.h"
#include "Math/VectorX87.h"

#include <cmath>
#include <cstring>

namespace CmnAiSteer
{
    // The fast-length idiom ObstacleAvoidance::Update inlines four times:
    // the squared length lenSq stays on the x87 stack, only its float image feeds
    // the 0x5f3759df guess, and the one Newton step plus the final multiply run on the
    // unrounded value: ((1.5f - y*y*lenSq*0.5f) * y) * lenSq == ~sqrt(lenSq).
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

    // The dot product as the original computes it: (a.z*b.z + a.y*b.y) + a.x*b.x on the x87
    // stack, returned unrounded.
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

    // CFaceIdea::Update / CDodgeIdea::Update plumbing.
    Vector CachedIfacePosition(SystemManager* sys);
    Matrix const* IfaceOrientation(SystemManager* sys);

    void SteeringFrameFromRelativeDir(Matrix& out, Matrix const& reference, Vector const& relDir, Vector const& upHint);
}

#include "Common/AISteer.h"

// The free AI geometry and steering functions (ray, box and capsule tests, intercept and
// clearance predicates, steering frames), private to Common's AI code.

// ----------------------------------------------------------------------------
// Ray-intersection cluster: pure-math free functions.
// ----------------------------------------------------------------------------

// Classic analytic
// ray-sphere intersection: L = sphereCenter - rayOrigin; b = dot(L, rayDir)
// (rayDir assumed unit-length, as in the original -- no normalization here);
// disc = radius^2 + b^2 - dot(L,L); t0 = b - sqrt(disc), t1 = b + sqrt(disc).
// Returns false if disc < 0 (no real root) or both t0 and t1 are negative
// (sphere entirely behind the ray origin). Otherwise returns true and writes
// the nearest non-negative root to *outT (t0 if t0 >= 0, else t1) -- outT may
// be null. The `t0 >= 0 && t1 < 0` branch is
// unreachable (t1 >= t0) but kept from the original's if-chain.
// radius is passed by reference because the original takes it by address.
bool RaySphereIntersect(Vector const& rayOrigin, Vector const& rayDir, Vector const& sphereCenter, float const& radius, float* outT);

// Ray-vs-axis-aligned-box slab test in LOCAL space (box spans
// [-halfExtent, +halfExtent] around the local origin) -- the classic
// Kay/Kajiya slab-clipping algorithm, one half-space test per box face (6
// total: +-X, +-Y, +-Z), narrowing [tMin, tMax] in place. tMin/tMax are
// in/out by reference (caller seeds them, e.g. [0, FLT_MAX] for a plain ray).
// Returns false the instant any face test proves the interval empty or the
// ray is parallel to a slab and starts outside it; true otherwise, but ONLY
// if tMin or tMax actually changed from their input values (the original's final
// guard -- an untouched interval means no face test ever
// tightened it, i.e. degenerate input, not a real hit).
bool RayAABBIntersect(Vector const& localOrigin, Vector const& localDir, Vector const& halfExtent, float& tMin, float& tMax);

// RayOrientedBoxIntersect's *outHitType.
enum RayBoxHit
{
    RAY_BOX_MISS = 0,
    RAY_BOX_INSIDE = 1,   // the ray origin is inside the box: only the exit point is written
    RAY_BOX_ENTER = 2,    // entered from outside: entry and exit points
};
// Ray-vs-oriented-box (box is VectorOps.h's OrientedBox).
// Transforms
// rayOrigin (recentered on the box) and rayDir into box-local space via dot
// products against each axis, then defers to RayAABBIntersect with
// tMin = 0 / tMax = FLT_MAX. On a hit, writes:
//   *outHitType = RAY_BOX_ENTER (entered from outside, tMin > 0): outPoints[0] = entry
//     point (rayOrigin + tMin*rayDir, world-space rayDir), outPoints[1] =
//     exit point (rayOrigin + tMax*rayDir).
//   *outHitType = RAY_BOX_INSIDE (ray origin already inside the box, tMin <= 0): only
//     the exit point is written, into outPoints[0]; outPoints[1] stays stale.
// *outHitType = RAY_BOX_MISS and false on a miss. outPoints must have room for 2
// Vectors even though only one is guaranteed written.
bool RayOrientedBoxIntersect(Vector const& rayOrigin, Vector const& rayDir, OrientedBox const& box, int* outHitType, Vector* outPoints);

// Takes a ray, a Transform and a local-space AABB laid out
// {MinX,MaxX,MinY,MaxY,MinZ,MaxZ} (the same 6-float shape
// TransformedBoxesIntersect takes; EstimateLeadInterceptDistance de-interleaves a
// GetArchetypeExtents(min, max) pair into it), builds the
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
// inside the box) sets *outStartsInside and returns that single point.
// *outStartsInside is cleared up front, so it is written even on false. Only that
// pointer is null-checked; outPoint is written unconditionally.
bool RayTransformedBoxNearestHit(Vector const& rayOrigin, Vector const& rayDir,
                                            Transform const& xform, float const* aabbMinMax,
                                            Vector* outPoint, bool* outStartsInside);

// Builds an orthonormal basis {out1, out2,
// dir} from a single direction vector dir (in/out -- normalized in place
// first unless alreadyNormalized is set), using the classic "zero out
// whichever of X/Y has the LARGER absolute value" single-vector basis
// construction: out1's other two components are built from the fast inverse square
// root of the sum of squares of Z plus whichever of X/Y was KEPT, making
// out1 unit-length and perpendicular to dir; out2 = cross(dir, out1)
// completes the basis. Only caller is RaySegmentCapsuleIntersect.
void BuildPerpendicularBasis(Vector* out1, Vector* out2, Vector* dir, bool alreadyNormalized);

// Ray vs capsule: a constant-radius cylinder over axis range [0, |segDir|]
// plus a sphere at each end (same shape as PointInCapsule).
//
// Builds an orthonormal (basis1, basis2, unitAxis) frame via
// BuildPerpendicularBasis above, projects rayDir and (rayOrigin-segStart)
// into it, and:
//   * If the ray is (near-)parallel to the axis (|dot(unitAxis,rayDir)| >= 1):
//     degenerates to testing whether the ray's (fixed) lateral offset is
//     within radius, writing both axis-crossing t's (0/2 hits only).
//   * Otherwise solves the constant-radius lateral (infinite-cylinder)
//     quadratic; each root is kept only if its axis-coordinate falls in
//     [0, height] (height = |segDir| through the fast-length idiom).
//   * Falls through (whether the lateral test produced 0 or 1 valid roots --
//     2 already returns immediately) to test both end-cap spheres (centered
//     at segStart and segStart+segDir, both of the given radius), each root
//     accepted only on the correct outward-facing side (axis-coordinate <= 0
//     for the segStart cap, >= height for the far cap) so it doesn't overlap
//     the cylinder body's own already-covered range.
// Returns the total hit count (0/1/2), writing that many t-values (ray
// parameter, i.e. hitPoint = rayOrigin + t*rayDir) into outT in the exact
// order the original produces them (lateral roots first, then end-cap roots) --
// this order matters, see RaySegmentCapsuleFirstHit below.
int RaySegmentCapsuleIntersect(Vector const& rayOrigin, Vector const& rayDir, float radius,
                                           Vector const& segStart, Vector const& segDir, float* outT);

// Thin wrapper: calls RaySegmentCapsuleIntersect, then walks its outT[]
// results in order and keeps rayOrigin + t*rayDir for the first t >= 0.0. The original
// computes later hits too and discards them. Returns true iff at
// least one t >= 0.0 was found.
bool RaySegmentCapsuleFirstHit(Vector const& rayOrigin, Vector const& rayDir, float radius,
                                           Vector const& segStart, Vector const& segDir, Vector* outPoint);

// Classic point-vs-capsule test: the capsule is radius around the segment from segStart
// along segDir (segDir NOT unit -- its own squared length is the segment's
// parameterization denominator). Projects
// point onto the segment, clamping to the near endpoint (t<0, i.e. the dot
// product gate fails) or far endpoint (t>1, i.e. dot >= segDir's squared
// length) exactly like a standard closest-point-on-segment routine, then
// compares the squared distance from point to that closest point against
// radius^2.
bool PointInCapsule(Vector const& point, float radius, Vector const& segStart, Vector const& segDir);

// Dot product of two Vectors clamped to [-1, 1] (the guard before an
// acos). Returns double: the original returns the value unrounded on the x87 stack.
double ClampedDot3(Vector const& a, Vector const& b);

// Classic continuous (swept) sphere-vs-sphere
// earliest-time-of-impact test over a single linear time step: sphere A
// moves from a0 to a1 (radius radiusA), sphere B moves from b0 to b1 (radius
// radiusB). relPos0 = b0-a0, relVel = (b1-b0)-(a1-a0) (relative displacement
// over the step); solves |relPos0 + t*relVel|^2 = (radiusA+radiusB)^2 for the
// smaller root of the resulting quadratic. Already-overlapping-at-t=0 short-
// circuits to *outT=0/true. A near-zero relative-velocity-squared (<0.01) or
// negative discriminant reports *outT=-1/false (no collision this step).
// Returns false (with a valid *outT) if the computed earliest-impact t itself
// is negative (the collision, if any, already happened before this step).
bool SweptSphereCollisionTime(float radiusA, Vector const& a0, Vector const& a1,
                                          float radiusB, Vector const& b0, Vector const& b1, float* outT);

// ----------------------------------------------------------------------------
// BearingAngleToIface / BearingAngleToPoint.
//
// Both return fabs(acos(clamp(dot, -1, 1))) where dot is the normalised
// (self centre - comparison point) dotted with column 2 of self's GetTransform()
// (not negated). The centre comes from GetIfacePositionOrZero. A null self (or, for
// the Iface variant, a null target) returns 0.0.
//
// Both return double: the fabs result stays unrounded on the x87 stack, and every
// caller compares it directly.
//
// The two inline normalisations are NOT the same and neither is VecNormalize3:
//   * Iface: inverse = 1.0f/len kept unrounded; x and y rounded to float, z left
//     unrounded.
//   * Point: inverse rounded to float, all three products left unrounded.
// The dot is (z*m22 + y*m12) + x*m02 in both, rounded to float before the clamp.
//
// BearingAngleToIface additionally queries target's centre (first, before self's).
double BearingAngleToIface(IObjInspect const* self, IObjInspect const* target);

double BearingAngleToPoint(IObjInspect const* self, Vector const& comparisonPoint);

// ----------------------------------------------------------------------------
// BuildOrientationBasis / TransformedBoxesIntersect.
// OrientedBox and the Vec*3 primitives they use are in VectorOps.h.
// ----------------------------------------------------------------------------

// "Look-at" orthonormal basis builder: given a forward
// direction and an optional up hint, builds out as [Right | Up' | Z] (column 0 =
// Right, column 1 = the re-orthogonalized Up, column 2 = Z), where Z =
// normalize(-forward).
//
//   * If forward is near-zero (|forward|^2 < 0.0001), out becomes
//     the all-zero matrix.
//   * If upHint is supplied and is not within ~2.56 degrees of parallel to Z
//     (|dot(upHint,Z)| < 0.999): Right = normalize(cross(upHint, Z)), and
//     Up' = cross(Z, Right), not re-normalized.
//   * Otherwise (upHint is null, or too close to parallel with Z): falls
//     back to reference's own column 0/1 (C0/C1, via MatrixColumn0/1) to rebuild
//     an orthogonal basis via Gram-Schmidt, picking C0 or C1 depending on which
//     is further from parallel with Z, then sign-flipping the result to stay
//     consistent with reference's own column 1 (near-parallel-to-C1 branch,
//     rebuilt from C0) or column 0 (otherwise, rebuilt from C1); the .cpp has the
//     per-branch details.
//
// reference is dereferenced without a null check in the fallback; upHint is the only
// nullable input.
void BuildOrientationBasis(Matrix& out, Matrix const& reference, Vector const& forward, Vector const* upHint);

// Returns &out. Call sites: spreadAngle is the literal pi/16 at three of
// the five call sites and a caller variable at the other two; bankAngle is 0.0f at
// three sites and a caller value at two.
//
// Algorithm:
//   1. quat0 = MatrixToQuaternion(reference)
//   2. quat1 = {cos(spreadAngle/2), RandomVector(1.0f) * (sin(spreadAngle/2) /
//      |RandomVector|)} -- a rotation of spreadAngle about a uniformly random
//      axis. The magnitude uses a real square root, not the
//      clearance cluster's fast-length idiom, and the divide is unguarded.
//   3. frame = QuaternionToMatrix(MulQuat(quat0, quat1))
//   4. forward = -column2(frame) (frame[0][2]/[1][2]/[2][2], negated).
//   5. BuildOrientationBasis(result, working, forward, &upHint), where working is a copy
//      of frame; the returned basis is copied back over working. The original needs the
//      copy only because it aims its output at frame's own storage.
//   6. Finally out = working.
//
// The branch gate is `bankAngle > 0.0f`. When it holds, upHint
// is reference's column 1 and a random-signed roll of bankAngle follows; otherwise
// upHint is (0, 1, 0) and no roll happens. upHint is never null here.
// The roll loops over the frame's three rows rotating each (col0, col1) pair -- a roll
// about local Z that leaves column 2 (forward) untouched.
//
// Dead code kept as in the original: the sign draw is
// `if (rand() * (1/32768) < 0.0f) bankAngle = -bankAngle`. rand() is never negative, so
// the roll is always positive (the intent was likely "< 0.5f").
Matrix* BuildRandomSpreadFrame(Matrix& out, Matrix const& reference,
                                          float spreadAngle, float bankAngle);

// Builds two OrientedBox values, one per (Transform, local-space AABB)
// pair --
//   center     = TransformXform(xform, aabbMin + halfExtent)   (world space)
//   axisX/Y/Z  = xform.rotation's raw columns 0/1/2 (MatrixColumn0/1/2, no flip)
//   halfExtent = per-axis |max-min|/2 of the AABB
// -- then calls OBBIntersect on the pair. Each AABB is 6 floats laid out
// {MinX,MaxX,MinY,MaxY,MinZ,MaxZ} (fields 0/2/4 are the min corner,
// |field[2k+1]-field[2k]| the half-extent).
bool TransformedBoxesIntersect(Transform const& xformA, float const* aabbA, Transform const& xformB, float const* aabbB);

// ---------------------------------------------------------------------------
// Intercept-clearance cluster, AIIntercept.cpp. Every
// "elem" is an AITarget (SystemManager.h): the
// own ship's SystemManager::SelfTarget or an element of the timer table's target
// vector. The clearance is the distance between two cached centres minus the sum of
// the cached radii, clamped to >= 0, through the inlined fast-length idiom; when
// the OBJ_FIGHTER | OBJ_FREIGHTER type bits are missing it falls back to
// EstimateLeadInterceptDistance.
bool IsWithinInterceptRange(AITarget* elem, AITarget* target, float threshold);
// The same body without the threshold compare; returns the clearance unrounded.
double GetInterceptClearance(AITarget* elem, AITarget* target);

// Sibling of IsWithinInterceptRange for callers that hold only the
// target's interface: it re-queries targetIface's flags every call (no FlagsValid cache),
// and OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_WAYPOINT alone also passes the gate. Details
// in AIIntercept.cpp.
bool IsWithinInterceptRangeOfIface(AITarget* elem, IObjInspect const* targetIface, float threshold);

// The clearance between elem and the object behind targetIface, computed as
// IsWithinInterceptRangeOfIface computes it, and returned unrounded.
double GetInterceptClearanceOfIface(AITarget* elem, IObjInspect const* targetIface);

// The whole body is one predicate: take the unit direction from `iface`'s own
// physical centre to `point`, dot it against `iface`'s heading (the NEGATED
// column 2 of its GetTransform(), its forward axis), clamp the dot into [-1, 1], and
// return whether it is strictly below `cosThreshold`. In other words: is `point`
// outside the cone of half-angle acos(cosThreshold) around where `iface` is pointing.
//
// Two shapes of the original kept as they are:
//   * GetPhysicalRadius returning NON-zero makes it call GetID() and DISCARD the
//     result, then use a zero centre -- the filled centre is used only on the ZERO
//     return.
//   * The near-zero guard is on the length AFTER the sqrt, against 0.01f, and a
//     shorter separation yields a zero direction (hence a zero dot), not an early out.
bool IsPointOutsideHeadingCone(Vector const& point, IObjInspect const* iface,
                                          float cosThreshold);

// The two-object sibling of IsPointOutsideHeadingCone: the point is `elem`'s cached
// centre (refreshed through PosValid, exactly as in IsWithinInterceptRangeOfIface), and
// the cone belongs to `targetIface`. Returns true only when BOTH hold:
//   * the two objects' headings point the same way (their dot is > 0), and
//   * the unit direction from targetIface's centre to elem's centre, dotted
//     against targetIface's heading and clamped into [-1, 1], is strictly below
//     cosThreshold.
// A null targetIface degenerates both terms to zero, which fails the first test.
bool IsAlignedAndOutsideHeadingCone(AITarget* elem, IObjInspect const* targetIface,
                                    float cosThreshold);

// elem is an AITarget, targetIface the other
// object's IObjInspect. Refreshes elem's bounding-box corner cache (CornersValid,
// TransformBoundingBoxCorners) and its PosValid cache, casts a ray from elem's surface
// point (frame translation + unit direction * cached radius) towards the target's
// position and intersects it with the target's oriented archetype box
// (RayTransformedBoxNearestHit). Returns, unrounded: 0 when the ray starts inside the
// box, the fast length to the nearest hit, or on a miss the fast length from
// elem's frame translation to the target's physical centre (radius unused).
double EstimateLeadInterceptDistance(AITarget* elem, IObjInspect const* targetIface);

// Distance from elem's cached position to an arbitrary world
// point, minus elem's cached radius -- unclamped (may be negative), and using
// a real sqrtf rather than the fast-length idiom of IsWithinInterceptRange.
// The original re-checks the PosValid guard a second time (dead, kept).
// Returns the value unrounded (double); callers compare or round it themselves.
double GetSignedRadialClearanceToPoint(AITarget* elem, Vector const& point);

// The first argument is the candidate, the second the reference.
//
// Returns true iff BOTH of:
//   1. dot(refForward, targetForward) > 0.0f -- the two objects' facings
//      point into the same half-space. The original builds each forward vector as
//      the negated MatrixColumn2 of the object's own GetTransform; negating both sides
//      leaves the dot product unchanged, so the port skips the two negations.
//   2. dot(normalize(targetPos - refPos), -refForward) < cosThreshold, with
//      the cosine clamped to [-1, +1]. At the one live call site
//      cosThreshold is 0.0f, i.e. "the target is in the reference's forward
//      half-space". A direction shorter than 0.01f degenerates to the zero
//      vector, which makes the dot product 0.0f and therefore fails a 0.0f threshold.
// Both objects' cached positions are refreshed through the usual PosValid /
// GetPhysicalRadius idiom before step 2.
bool IsTargetCoAlignedAndAhead(AITarget* target, AITarget* reference, float cosThreshold);


// The AITarget sibling of Behavior_GetIfaceMaxScalarAttribute (Behavior.cpp): where that
// one re-queries the interface every call, this one goes through the record's PosValid
// cache. Returns the larger of the object's physical radius (CachedRadius, refreshed
// through RefreshPos) and its atmosphere range (GetAtmosphereRange). The compare is
// strictly-greater, so a tie -- and an unordered compare -- yields the radius.
float GetAITargetEffectiveRadius(AITarget* target);

// The timer table (retail: FAiTargetList) is defined in SystemManager.h together with the
// eleven SustainedThresholdTimer entries it holds; the declaration below only repeats it.
struct SystemManagerTimerTable;


// The negated column 2 (the forward axis) of iface's GetTransform(); zero-fills on null
// iface.
void GetNegatedIfaceDirection(Vector* outDir, IObjInspect const* iface);

// |IObjInspect::GetVelocity()| of iface, 0.0f on null iface.
// Returns double: the original leaves the square root unrounded on the x87 stack, and
// every caller compares that unrounded value.
double GetIfaceVectorMagnitude(IObjInspect const* iface);

// Sole caller is EstimateLeadInterceptDistance, which passes elem's CachedCorners as
// outCorners.
//
// It writes the eight corners of the axis-aligned box [minimum, maximum], each pushed
// through the math engine's TransformXform, in a plain 3-bit order with
// X as the high bit and Z as the low one. The original acquires the math engine anew
// in each of the eight blocks.
//
// So AITarget::CachedCorners is an eight-Vector cache of world-space bounding-box
// corners, guarded by CornersValid.
void TransformBoundingBoxCorners(Transform const& xform, Vector const& minimum,
                                            Vector const& maximum, Vector* outCorners);

// elem is used only for its Iface. Sole caller passes SystemManager::SelfTarget as elem
// and SystemManagerTimerTable::FindClosestObstacleToAvoid's result as target.
//
// What it computes -- a lateral dodge direction, in world space:
//   1. target->GetPhysicalRadius(radius, centre). The radius is never
//      read again: dead code in the original.
//   2. localPos = InverseTransform(elem's own Transform, centre), i.e.
//      the obstacle's centre in elem's local frame.
//   3. If |localPos| < 1e-5 (a double), give up and answer
//      with the local +X axis, (1,0,0).
//   4. target->GetArchetypeExtents(min, max), then classify the box:
//      horizontalHalf = ((max.x-min.x) + (max.z-min.z)) * 0.5 in double
//      precision, verticalExtent = max.y-min.y.
//      flatObstacle = horizontalHalf/verticalExtent > 2.0; tallObstacle is the
//      reciprocal test. Mutually exclusive by construction.
//   5. flatObstacle squashes the local X (right) component by 0.3
//      before renormalising, which biases the dodge towards
//      going over/under a wide flat obstacle; tallObstacle squashes the local Y
//      (up) component instead, biasing towards going around a tall one. On the
//      tall path the original rescales only Y and X and leaves Z alone -- an asymmetry
//      that is reproduced as-is (it cannot change the answer, since Z is
//      discarded in step 6).
//   6. direction = normalize2D(-X, -Y) with Z forced to exactly zero (the original
//      multiplies the reciprocal by 0.0f to get it).
//   7. Result = Rotate(elem's Transform, direction) -- rotation only, no
//      translation, so this stays a pure direction.
// Freelancer's local frame is X=right, Y=up, Z=forward, so step 6 is a purely
// lateral sidestep away from the obstacle -- consistent with the caller being on
// the obstacle-avoidance path.
Vector* ComputeShapeBiasedAvoidDirection(Vector* out, AITarget* elem, IObjInspect* target);

// Two call sites; the CMoveIdea one passes its cached speeds.
//
// What it computes -- a steering cost in radians for reaching point:
//   1. frame = iface->GetTransform(), with its translation REPLACED by the
//      object's centre of mass from GetPhysicalRadius. (The original reads it through
//      GetOrientation, which shares one implementation with GetTransform, and copies a
//      full Transform; the port calls GetTransform().)
//   2. Return 1.0f unless 0.01f < |point - centre| < max(radius*5,100).
//   3. turnRadius = linearSpeed / angularSpeed, where a zero argument means "not
//      cached" and is refilled from GetAngularSpeedXY(0,1) and
//      GetSpeed(1.0f, THRUST_EQUIP_ENGINE) respectively. Return 1.0f unless
//      turnRadius > 0.01f.
//   4. The two turn-circle centres: TransformXform(frame, (+/-turnRadius,0,0))
//      through the math engine.
//   5. Return 1.0f unless point lies INSIDE the nearer circle (min centre distance <
//      turnRadius) -- i.e. only unreachable-without-turning-away targets cost
//      anything.
//   6. Result = max(dot(normalize(point-centre), -column2(frame)), 0)^2
//               * minCentreDist * angularSpeed / linearSpeed.
//      The exponent is the double 2.0, so the pow is a square. The trailing factor
//      has units of radians.
// Dead code kept as in the original: GetThrottle's out-parameter is written and never read.
// The result stays unrounded and the CMoveIdea caller compares it before rounding, so the
// port returns double.
double EstimateTurnCircleApproachCost(IObjInspect* iface, Vector const& point,
                                      float angularSpeed, float linearSpeed);

// iface->GetType(), or 0 on null iface or failure.
// Callers mask the result: 0x3 in FindObjectDockingAtBase, 0x30000 in
// BuzzBehavior::EvaluateReadiness, 0x7f0000 in DockBehavior/FollowBehavior::
// CheckClearanceProgress.
unsigned GetObjectTypeOrZero(IObjInspect const* iface);

// "Build a perpendicular frame with angle-threshold rejection":
// false if |direction|^2 < 1e-5 (a double); negDir =
// normalize(-direction) (zero when its length is not above 0.01f); false if
// outFrame is null; reference defaults to (0,1,0); false if
// |clamp(dot(negDir, reference), -1, 1)| is not below dotThreshold. Otherwise
// right = normalize(cross(reference, negDir)), up = cross(negDir, right), and
// *outFrame = [right | up | negDir] (column 2 through MatrixSetColumn2).
// outFrame is left untouched on every rejection.
bool BuildPerpendicularFrame(Vector const& direction, Matrix* outFrame, float dotThreshold, Vector const* reference);

// The math engine's TransformMatrix of v by m. m is the rotation of the iface's
// GetTransform() at ComputeBankedSteeringFrame's call site.
Vector TransformVectorByMatrix(Matrix const& m, Vector const& v);

// AISteer.cpp carries the detailed notes and constants.
//
// out = (p0 + p1) * ratio + p2 * zFactor, where p0/p1/p2 are command's
// projections onto obj's own orientation columns, ratio scales the pitch/yaw
// plane by how far obj still has to turn (clamped by the throttle it can
// actually deliver there), and zFactor scales the roll axis. With obj == null
// the whole body collapses to out = command. Returns &out, which every call site
// consumes.
//
// obj is the calling idea's own bound object, an IObjInspect.
//
// referenceAngle and bankBlend come straight from the call sites (0.35f and
// true at one, a member value and true at the other). turnAngle is an acos
// result on the angle path and a literal 0.0f on the other, and the body
// special-cases exactly that 0.0f.
Vector* LimitAxisThrottleForTurn(Vector& out, IObjInspect const* obj, Vector command,
                                            Matrix const* targetFrame, float turnAngle,
                                            float referenceAngle, bool bankBlend);

// ----------------------------------------------------------------------------
// ComputeBankedSteeringFrame.
//
// elem is SystemManager::SelfTarget (its Iface and its cached type flags). targetDir is
// the desired facing, workingFrame (in/out) the ship's orientation, bankVector
// (in/out) the bank state, mode selects whether bankVector is first taken
// into the iface's local frame (TransposeTransform) or used as is.
//
// Returns false without touching workingFrame / bankVector when the flags
// lack OBJ_FIGHTER | OBJ_FREIGHTER or (mode != 0) the frame is already within 0.98 of
// the iface forward. Otherwise workingFrame is always rebuilt by
// BuildOrientationBasis and bankVector re-expressed through the iface
// transform; the return value says whether the steer branch ran (targetDir
// not within 0.999 of the iface forward, and not behind the iface up axis
// unless the object is the player).
bool ComputeBankedSteeringFrame(AITarget* elem, Vector const& targetDir, Matrix& workingFrame, Vector& bankVector, unsigned char mode);

// Leaf helper with ~21 callers: writes iface's physical centre (GetPhysicalRadius; the
// radius is discarded). If iface is null, or the call returns non-zero (after which
// GetID is also called), *outPos is zero-filled.
void GetIfacePositionOrZero(Vector* outPos, IObjInspect const* iface);

// *out = the math engine's InverseTransform of *in by *self (through a local); returns
// out.
Vector* TransformInversePoint(Transform const* self, Vector* out, Vector const* in);

// rand()-weighted 4-way direction picker: the picker's LastDirection is
// the current 1..4 tag (the weight matching it is treated as 0 rather than
// re-read -- "don't re-pick the current state"), its four weights are the others.
// Draws `rand() * (1/32768) * (sum of the masked weights)` and walks
// a cumulative-threshold ladder to land on a new 1..4 tag, writes it back to
// LastDirection and returns it. Used by CDodgeIdea::Update's case-0 axis picker.
struct DirectionPicker;
int GenericWeightedPick(DirectionPicker& picker);
