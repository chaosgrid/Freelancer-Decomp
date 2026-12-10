// Intercept and clearance queries for the AI: intercept range and clearance, heading cones,
// cached ranges and the shape-biased avoid direction.
//
// Also the turn-circle approach cost and GetIfacePositionOrZero. See AISteerInternal.h for the
// subsystem write-up and the raw "Elem" layout note.
//
// Retail: Common.dll.

#include "Common/AISteer.h"
#include "AISteerInternal.h"
#include "X86Math/X86Math.h"
#include "Common/Csys.h"
#include "Common/IObjDB.h"

#include <cmath>

using namespace CmnAiSteer;

// ============================================================================
// Intercept-clearance cluster. See AISteerInternal.h for the shared "Elem"
// raw-layout note.
// ============================================================================

// Helpers local to this file.
namespace
{
    // Shared body of IsWithinInterceptRange / GetInterceptClearance when both objects'
    // cached flags have OBJ_FIGHTER | OBJ_FREIGHTER:
    // distance between cached positions minus the sum of the cached radii, clamped to
    // >= 0, returned unrounded. Each RefreshPos is retail's inlined guard, re-checks
    // included.
    double ComputeCachedRadialClearance(AITarget* elem, AITarget* target)
    {
        target->RefreshPos();
        Vector const targetPos = target->CachedPos;
        target->RefreshPos();
        float const targetRadius = target->CachedRadius;

        elem->RefreshPos();
        Vector const& elemPos = elem->CachedPos;

        double const dx = (double)elemPos.x - targetPos.x;
        double const dy = (double)elemPos.y - targetPos.y;
        double const dz = (double)elemPos.z - targetPos.z;
        double const distSq = (dz * dz + dy * dy) + dx * dx;
        // 0x5f3759df fast length; the distance is the only rounding.
        float const dist = (float)InlineFastLength(distSq);

        elem->RefreshPos();
        // Unrounded; NaN is kept.
        double const clearance = dist - ((double)elem->CachedRadius + targetRadius);
        if (clearance < 0.0)
            return 0.0;
        return clearance;
    }
} // namespace

// The result is returned unrounded.
// Retail: 0x062e4660
double EstimateLeadInterceptDistance(AITarget* elem, IObjInspect const* targetIface)
{
    AITarget* const self = elem;
    IObjInspect const* const target = targetIface;

    // Bounding-box corner cache, guarded by CornersValid (set before the calls). The
    // original reads the transform through GetOrientation, which shares one implementation
    // with GetTransform; the callee reads a whole Transform, so the port calls GetTransform().
    if (self->CornersValid == 0)
    {
        self->CornersValid = 1;
        Vector minimum;
        Vector maximum;
        self->Iface->GetArchetypeExtents(minimum, maximum);
        TransformBoundingBoxCorners(self->Iface->GetTransform(), minimum, maximum, self->CachedCorners);
    }

    Vector const& elemPos = self->Iface->GetTransform().translation;
    Vector const& targetPos = target->GetPosition();

    Vector dir{ targetPos.x - elemPos.x, targetPos.y - elemPos.y, targetPos.z - elemPos.z };

    // Normalise in place with the unrounded reciprocal.
    double const invLen = 1.0f / std::sqrt(((double)dir.z * dir.z +
                                            (double)dir.y * dir.y) +
                                           (double)dir.x * dir.x);
    dir.x = (float)(dir.x * invLen);
    dir.y = (float)(dir.y * invLen);
    dir.z = (float)(dir.z * invLen);

    self->RefreshPos();

    // The ray starts on Elem's bounding sphere, facing the target.
    float const radius = self->CachedRadius;
    Vector const offset{ dir.x * radius, dir.y * radius, dir.z * radius };
    Vector const rayOrigin{ elemPos.x + offset.x, elemPos.y + offset.y, elemPos.z + offset.z };

    // De-interleaved into the {MinX, MaxX, MinY, MaxY, MinZ, MaxZ} layout
    // RayTransformedBoxNearestHit takes.
    Vector boxMin;
    Vector boxMax;
    target->GetArchetypeExtents(boxMin, boxMax);
    float const aabb[6] = { boxMin.x, boxMax.x, boxMin.y, boxMax.y, boxMin.z, boxMax.z };

    bool startsInside = false;
    Vector hitPoint;
    if (!RayTransformedBoxNearestHit(rayOrigin, dir, target->GetTransform(), aabb, &hitPoint, &startsInside))
    {
        // Miss: fast length of (centre - elemPos). The radius is fetched and never read.
        float unusedRadius;
        Vector centre;
        target->GetPhysicalRadius(unusedRadius, centre);
        double const dx = (double)centre.x - elemPos.x;
        double const dy = (double)centre.y - elemPos.y;
        double const dz = (double)centre.z - elemPos.z;
        return InlineFastLength((dz * dz + dy * dy) + dx * dx);
    }

    // Hit: 0.0f when the ray origin is already inside the box, else the
    // fast length of (hitPoint - rayOrigin).
    double const dx = (double)hitPoint.x - rayOrigin.x;
    double const dy = (double)hitPoint.y - rayOrigin.y;
    double const dz = (double)hitPoint.z - rayOrigin.z;
    double const hitDistSq = (dz * dz + dy * dy) + dx * dx;
    if (startsInside)
        return 0.0;
    return InlineFastLength(hitDistSq);
}

// Retail: 0x062e4350
bool IsWithinInterceptRange(AITarget* elem, AITarget* target, float threshold)
{
    // AITarget::GetFlags inlined twice by the original; the target's flags are read only
    // when elem's have OBJ_FIGHTER | OBJ_FREIGHTER.
    bool haveBoth = false;
    if ((elem->GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0)
        haveBoth = (target->GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0;

    // Unrounded clearance; less or equal is in range, unordered is not.
    double const clearance = haveBoth
        ? ComputeCachedRadialClearance(elem, target)
        : EstimateLeadInterceptDistance(elem, target->Iface);
    return clearance <= threshold;
}

// IsWithinInterceptRange minus the final threshold compare.
// Retail: 0x062e4d00
double GetInterceptClearance(AITarget* elem, AITarget* target)
{
    bool haveBoth = false;
    if ((elem->GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0)
        haveBoth = (target->GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0;

    return haveBoth
        ? ComputeCachedRadialClearance(elem, target)
        : EstimateLeadInterceptDistance(elem, target->Iface);
}

// The overload of
// IsWithinInterceptRange for callers holding only the target's interface: the
// target's flags, position and radius are fetched fresh every call (no cache byte),
// and the direct path is also taken when the target's flags have any of
// OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_WAYPOINT set, regardless of elem's own
// OBJ_FIGHTER | OBJ_FREIGHTER bits.
// Retail: 0x062e4500
bool IsWithinInterceptRangeOfIface(AITarget* elem, IObjInspect const* targetIface, float threshold)
{
    unsigned targetFlags = 0;
    targetIface->GetType(targetFlags);

    bool const elemHasFlag = (elem->GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0;

    bool const useCached = (elemHasFlag && (targetFlags & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0) || (targetFlags & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_WAYPOINT)) != 0;

    // Unrounded from here to the final compare.
    double clearance;
    if (useCached)
    {
        // Retail leaves both uninitialised; the zeroes only matter if the callee
        // writes nothing.
        float targetRadius = 0.0f;
        Vector targetPos{};
        targetIface->GetPhysicalRadius(targetRadius, targetPos);

        elem->RefreshPos();
        Vector const& elemPos = elem->CachedPos;

        double const dx = (double)elemPos.x - targetPos.x;
        double const dy = (double)elemPos.y - targetPos.y;
        double const dz = (double)elemPos.z - targetPos.z;
        double const distSq = (dz * dz + dy * dy) + dx * dx;
        float const dist = (float)InlineFastLength(distSq);

        // Retail re-checks Elem's guard here.
        elem->RefreshPos();

        // NaN is kept.
        clearance = dist - ((double)elem->CachedRadius + targetRadius);
        if (clearance < 0.0)
            clearance = 0.0;
    }
    else
    {
        clearance = EstimateLeadInterceptDistance(elem, targetIface);
    }

    // Less or equal is in range, unordered is not.
    return clearance <= threshold;
}

// IsWithinInterceptRangeOfIface
// minus the final compare: the direct path returns the clearance clamped at zero,
// the fallback returns EstimateLeadInterceptDistance unclamped.
// Retail: 0x062e4bb0
double GetInterceptClearanceOfIface(AITarget* elem, IObjInspect const* targetIface)
{
    unsigned targetFlags = 0;
    targetIface->GetType(targetFlags);

    bool const elemHasFlag = (elem->GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0;
    bool const useCached = (elemHasFlag && (targetFlags & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0) || (targetFlags & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_WAYPOINT)) != 0;

    if (!useCached)
    {
        // Not clamped in retail.
        return EstimateLeadInterceptDistance(elem, targetIface);
    }

    float targetRadius = 0.0f;
    Vector targetPos{};
    targetIface->GetPhysicalRadius(targetRadius, targetPos);

    elem->RefreshPos();
    Vector const& elemPos = elem->CachedPos;

    double const dx = (double)elemPos.x - targetPos.x;
    double const dy = (double)elemPos.y - targetPos.y;
    double const dz = (double)elemPos.z - targetPos.z;
    double const distSq = (dz * dz + dy * dy) + dx * dx;
    float const dist = (float)InlineFastLength(distSq);

    // Retail re-checks Elem's guard here.
    elem->RefreshPos();

    // Unrounded; NaN is returned as is.
    double const clearance = dist - ((double)elem->CachedRadius + targetRadius);
    if (clearance < 0.0)
        return 0.0;
    return clearance;
}

// See AISteerInternal.h for the predicate's
// meaning.
// Retail: 0x062e53e0
bool IsPointOutsideHeadingCone(Vector const& point, IObjInspect const* iface,
                                          float cosThreshold)
{
    Vector centre{ 0.0f, 0.0f, 0.0f };
    if (iface != nullptr)
    {
        float radius = 0.0f;
        if (iface->GetPhysicalRadius(radius, centre) != 0)
        {
            // As in the original: a non-zero return calls GetID(), discards it, and uses the
            // origin as the centre, as for a null Iface. Only a zero return uses the
            // filled centre.
            (void)iface->GetID();
            centre = Vector{ 0.0f, 0.0f, 0.0f };
        }
    }

    // From the iface's centre to Point.
    Vector dir{ point.x - centre.x, point.y - centre.y, point.z - centre.z };

    // Unrounded length against 0.01f; not-greater zeroes the direction.
    double const length = std::sqrt(((double)dir.z * dir.z + (double)dir.y * dir.y) + (double)dir.x * dir.x);
    if (length > 0.01f)
    {
        // Unrounded reciprocal; only the products round.
        double const inv = 1.0 / length;
        dir.x = (float)(dir.x * inv);
        dir.y = (float)(dir.y * inv);
        dir.z = (float)(dir.z * inv);
    }
    else
    {
        dir = Vector{ 0.0f, 0.0f, 0.0f };
    }

    Vector heading{ 0.0f, 0.0f, 0.0f };
    if (iface != nullptr)
    {
        Vector const col2 = MatrixColumn2(iface->GetTransform().rotation);
        Vec3Assign(&heading, -col2.x, -col2.y, -col2.z);
    }

    // Unrounded dot clamped into [-1, 1].
    double const dot = ClampCos11(DotZyx(dir, heading));

    // Only strictly less returns true.
    return dot < cosThreshold;
}

// The two-object sibling of IsPointOutsideHeadingCone: same
// clamp and final compare, but the point is elem's cached centre, the cone belongs
// to targetIface, and the two headings must also agree (dot > 0).
// Retail: 0x062e5190
bool IsAlignedAndOutsideHeadingCone(AITarget* elem, IObjInspect const* targetIface, float cosThreshold)
{
    IObjInspect const* const target = targetIface;

    Vector targetHeading{ 0.0f, 0.0f, 0.0f };
    if (target != nullptr)
    {
        Vector const col2 = MatrixColumn2(target->GetTransform().rotation);
        targetHeading = -col2;
    }

    Vector ownerHeading{ 0.0f, 0.0f, 0.0f };
    {
        Vector const col2 = MatrixColumn2(elem->Iface->GetTransform().rotation);
        ownerHeading = -col2;
    }

    // Rounded once to float.
    float const headingAlignment = (float)DotZyx(targetHeading, ownerHeading);

    // Same quirk as IsPointOutsideHeadingCone: only a zero return uses the filled
    // centre; a non-zero return calls GetID() and keeps the origin.
    Vector targetCentre{ 0.0f, 0.0f, 0.0f };
    if (target != nullptr)
    {
        float radius = 0.0f;
        Vector centre{ 0.0f, 0.0f, 0.0f };
        if (target->GetPhysicalRadius(radius, centre) == 0)
        {
            targetCentre = centre;
        }
        else
        {
            (void)target->GetID();
        }
    }

    elem->RefreshPos();
    Vector const& elemCentre = elem->CachedPos;

    // From the target to Elem.
    Vector dir{ elemCentre.x - targetCentre.x,
                elemCentre.y - targetCentre.y,
                elemCentre.z - targetCentre.z };
    // The unrounded length is compared against 0.01f; the divide uses a rounded copy.
    double const distance = std::sqrt(((double)dir.z * dir.z + (double)dir.y * dir.y) + (double)dir.x * dir.x);
    if (distance > 0.01f)
    {
        dir /= (float)distance;
    }
    else
    {
        Vec3Assign(&dir, 0.0f, 0.0f, 0.0f);
    }

    // The original rebuilds targetIface's heading a second time rather than reusing it.
    Vector heading{ 0.0f, 0.0f, 0.0f };
    if (target != nullptr)
    {
        Vector const col2 = MatrixColumn2(target->GetTransform().rotation);
        heading = -col2;
    }
    else
    {
        Vec3Assign(&heading, 0.0f, 0.0f, 0.0f);
    }

    double const dot = ClampCos11(DotZyx(dir, heading));

    // Both compares fail on unordered.
    if (!(headingAlignment > 0.0f))
    {
        return false;
    }
    return dot < cosThreshold;
}

// Retail: 0x062e4ea0
double GetSignedRadialClearanceToPoint(AITarget* elem, Vector const& point)
{
    elem->RefreshPos();
    // Sum order (dx*dx + dz*dz) + dy*dy; only the distance is rounded.
    Vector const& elemPos = elem->CachedPos;
    double const dx = (double)elemPos.x - point.x;
    double const dy = (double)elemPos.y - point.y;
    double const dz = (double)elemPos.z - point.z;
    float const dist = (float)std::sqrt((dx * dx + dz * dz) + dy * dy);

    // Retail re-checks the guard here.
    elem->RefreshPos();
    return (double)dist - elem->CachedRadius;
}

// See AISteerInternal.h's declaration for the operand order.
// Retail: 0x062e4f60
bool IsTargetCoAlignedAndAhead(AITarget* target, AITarget* reference, float cosThreshold)
{
    // Dot of the two forward axes, rounded once. Retail negates both first
    // (Vector::operator-); (-a)*(-b) == a*b exactly, so the port drops the negations.
    Vector const refForward = MatrixColumn2(reference->Iface->GetTransform().rotation);
    Vector const targetForward = MatrixColumn2(target->Iface->GetTransform().rotation);
    float const headingDot = (float)DotZyx(refForward, targetForward);

    // Reference first, then Target.
    reference->RefreshPos();
    target->RefreshPos();

    Vector direction;
    direction.x = target->CachedPos.x - reference->CachedPos.x;
    direction.y = target->CachedPos.y - reference->CachedPos.y;
    direction.z = target->CachedPos.z - reference->CachedPos.z;

    // A real sqrt here, not the fast-length idiom; compared unrounded against 0.01f,
    // not-greater zeroes. Only the normalised components round.
    double const length = std::sqrt(((double)direction.z * direction.z +
                                     (double)direction.y * direction.y) +
                                    (double)direction.x * direction.x);
    if (length > 0.01f)
    {
        double const invLength = 1.0 / length;
        direction.x = (float)(direction.x * invLength);
        direction.y = (float)(direction.y * invLength);
        direction.z = (float)(direction.z * invLength);
    }
    else
    {
        direction.x = 0.0f;
        direction.y = 0.0f;
        direction.z = 0.0f;
    }

    // Retail re-fetches the reference's forward axis instead of reusing it; the
    // cosine stays unrounded through the clamp and compare.
    Vector const refForwardAgain = MatrixColumn2(reference->Iface->GetTransform().rotation);
    Vector const refHeading{ -refForwardAgain.x, -refForwardAgain.y, -refForwardAgain.z };
    double const cosine = ClampCos11(DotZyx(direction, refHeading));

    // Strictly greater than 0.0f.
    if (!(headingDot > 0.0f))
    {
        return false;
    }
    return cosine < cosThreshold;
}

// Minus column 2 (the forward axis) of the iface's transform; zero on
// null.
// Retail: 0x062e6150
void GetNegatedIfaceDirection(Vector* outDir, IObjInspect const* iface)
{
    if (iface != nullptr)
    {
        Matrix const& basis = iface->GetTransform().rotation;
        outDir->x = -basis.e[0][2];
        outDir->y = -basis.e[1][2];
        outDir->z = -basis.e[2][2];
        return;
    }
    *outDir = Vector{ 0.0f, 0.0f, 0.0f };
}

// The speed of the iface, returned unrounded.
// Retail: 0x062e61a0
double GetIfaceVectorMagnitude(IObjInspect const* iface)
{
    if (iface == nullptr)
        return 0.0f;

    Vector const v = iface->GetVelocity();
    double const x = v.x;
    double const y = v.y;
    double const z = v.z;
    return std::sqrt((x * x + y * y) + z * z);
}

// The original unrolls eight
// blocks, one per corner of [minimum, maximum] in 3-bit order (X high, Z low), each
// transformed by the math engine's TransformXform. Each block re-acquires the engine,
// hence the call inside the loop.
// Retail: 0x062e4910
void TransformBoundingBoxCorners(Transform const& xform, Vector const& minimum,
                                            Vector const& maximum, Vector* outCorners)
{
    for (int index = 0; index < 8; ++index)
    {
        Vector const corner{ ((index & 4) != 0) ? maximum.x : minimum.x,
                             ((index & 2) != 0) ? maximum.y : minimum.y,
                             ((index & 1) != 0) ? maximum.z : minimum.z };

        Vector transformed;
        Acquire3DMathEngine()->TransformXform(transformed, xform, corner);
        outCorners[index] = transformed;
    }
}

// A dodge direction around target, biased by the obstacle's shape and returned in
// world space.
// Retail: 0x062e55b0
Vector* ComputeShapeBiasedAvoidDirection(Vector* out, AITarget* elem, IObjInspect* target)
{
    // Zeroed before the null test.
    Vector direction{ 0.0f, 0.0f, 0.0f };

    if (target == nullptr)
    {
        *out = direction;
        return out;
    }

    // The radius is written and never read; its slot is not pre-zeroed.
    float radius;
    Vector targetCentre;
    target->GetPhysicalRadius(radius, targetCentre);

    // The target centre in elem's local space (InverseTransform).
    Vector localPos;
    Acquire3DMathEngine()->InverseTransform(localPos, elem->Iface->GetTransform(), targetCentre);

    // Fast length of the unrounded squared length against the double 1e-5; only "less"
    // answers (1, 0, 0).
    float const workX = localPos.x;
    float workY = localPos.y;
    float workZ = localPos.z;
    double const localLenSq = ((double)localPos.x * localPos.x +
                               (double)localPos.y * localPos.y) +
                              (double)localPos.z * localPos.z;
    if (InlineFastLength(localLenSq) < 1e-5)
    {
        out->x = 1.0f;
        out->y = 0.0f;
        out->z = 0.0f;
        return out;
    }

    // In double: flat = H / V > 2.0, tall = V / H > 2.0f.
    Vector extentsMin;
    Vector extentsMax;
    target->GetArchetypeExtents(extentsMin, extentsMax);
    double const horizontalHalf = (((double)extentsMax.z - extentsMin.z) +
                                   ((double)extentsMax.x - extentsMin.x)) * 0.5;
    double const verticalExtent = (double)extentsMax.y - extentsMin.y;
    bool const flatObstacle = (horizontalHalf / verticalExtent) > 2.0;
    bool const tallObstacle = (verticalExtent / horizontalHalf) > 2.0;

    // Flat: damp x by 0.3f and renormalise; axial stays unrounded, y and z use float(inv).
    double axial;
    if (flatObstacle)
    {
        double const scaled = (double)localPos.x * 0.3f;
        double const inv = 1.0 / std::sqrt(((double)workZ * workZ + (double)workY * workY) +
                                           scaled * scaled);
        float const invF = (float)inv;
        axial = scaled * inv;
        workY = (float)((double)invF * workY);
        workZ = (float)((double)workZ * invF);
    }
    else
    {
        axial = workX;
    }

    // Tall: damp y by 0.3f and renormalise; z is not written.
    if (tallObstacle)
    {
        double const scaled = (double)workY * 0.3f;
        double const inv = 1.0 / std::sqrt(((double)workZ * workZ + scaled * scaled) + axial * axial);
        axial = axial * inv;
        workY = (float)(inv * scaled);
    }

    // The local dodge direction: unit (-axial, -workY, 0); x uses the unrounded inv2, y
    // and z float(inv2) (z = inv2F * 0.0f).
    double const negAxial = -axial;
    double const negY = -(double)workY;
    double const inv2 = 1.0 / std::sqrt(negY * negY + negAxial * negAxial);
    float const inv2F = (float)inv2;
    direction.x = (float)(inv2 * negAxial);
    direction.y = (float)(negY * inv2F);
    direction.z = (float)((double)inv2F * 0.0f);

    // Back to world space (Rotate).
    Vector world;
    Acquire3DMathEngine()->Rotate(world, elem->Iface->GetTransform(), direction);
    *out = world;
    return out;
}

// The result is returned unrounded (the CMoveIdea caller compares it before storing).
// Retail: 0x062e5c00
double EstimateTurnCircleApproachCost(IObjInspect* iface, Vector const& point,
                                      float angularSpeed, float linearSpeed)
{
    // 1.0f is the early-exit result. The throttle is written and never read.
    float const defaultResult = 1.0f;
    float throttle = 1.0f;
    iface->GetThrottle(throttle);

    float radius = 0.0f;
    Vector center;
    iface->GetPhysicalRadius(radius, center);

    // The transform with its translation replaced by the centre.
    Transform frame = iface->GetTransform();
    frame.translation = center;
    Vector toPoint;
    toPoint.x = point.x - frame.translation.x;
    toPoint.y = point.y - frame.translation.y;
    toPoint.z = point.z - frame.translation.z;

    // A rounded copy of lenSq is kept; the fast length uses the unrounded sum.
    double const lenSq = ((double)toPoint.z * toPoint.z + (double)toPoint.y * toPoint.y) +
                         (double)toPoint.x * toPoint.x;
    float const lenSqF = (float)lenSq;
    double const dist = InlineFastLength(lenSq);

    // maxRange = max(radius * 5.0f, 100.0) unrounded; dist must lie strictly inside
    // (0.01f, maxRange), else 1.0f.
    double maxRange = (double)radius * 5.0f;
    if (!(maxRange > 100.0))
        maxRange = 100.0;
    if (!(dist > (double)0.01f))
        return defaultResult;
    if (!(dist < maxRange))
        return defaultResult;

    // Normalise by 1 / sqrt(rounded lenSq), kept unrounded.
    double const inv = 1.0 / std::sqrt((double)lenSqF);
    toPoint.x = (float)(toPoint.x * inv);
    toPoint.y = (float)(toPoint.y * inv);
    toPoint.z = (float)(toPoint.z * inv);

    // A zero speed argument is refilled from the iface (GetAngularSpeedXY / GetSpeed).
    if (angularSpeed == 0.0f)
        angularSpeed = iface->GetAngularSpeedXY(0.0f, 1.0f);
    if (linearSpeed == 0.0f)
        linearSpeed = iface->GetSpeed(1.0f, THRUST_EQUIP_ENGINE);

    // The unrounded quotient must exceed 0.01f.
    double const turnRadiusD = (double)linearSpeed / angularSpeed;
    float const turnRadius = (float)turnRadiusD;
    if (!(turnRadiusD > (double)0.01f))
        return defaultResult;

    // The two turn-circle centres, +/-TurnRadius along the local x axis.
    Vector const offsetRight{ turnRadius, 0.0f, 0.0f };
    Vector rightCentre;
    Acquire3DMathEngine()->TransformXform(rightCentre, frame, offsetRight);
    Vector const offsetLeft{ -turnRadius, 0.0f, 0.0f };
    Vector leftCentre;
    Acquire3DMathEngine()->TransformXform(leftCentre, frame, offsetLeft);

    // The right distance is rounded to float; the left one stays unrounded.
    Vector toRight;
    toRight.x = point.x - rightCentre.x;
    toRight.y = point.y - rightCentre.y;
    toRight.z = point.z - rightCentre.z;
    float const distRight = (float)InlineFastLength(
        ((double)toRight.z * toRight.z + (double)toRight.y * toRight.y) +
        (double)toRight.x * toRight.x);

    Vector toLeft;
    toLeft.x = point.x - leftCentre.x;
    toLeft.y = point.y - leftCentre.y;
    toLeft.z = point.z - leftCentre.z;
    double const distLeft = InlineFastLength(
        ((double)toLeft.z * toLeft.z + (double)toLeft.y * toLeft.y) +
        (double)toLeft.x * toLeft.x);

    // Unordered keeps the left distance. Inside a turn circle (strictly less than the
    // rounded turnRadius) the approach costs extra; otherwise 1.0f.
    double const minCentreDist = ((double)distRight < distLeft) ? distRight : distLeft;
    if (!(minCentreDist < (double)turnRadius))
        return defaultResult;

    float const scaled = (float)(minCentreDist * angularSpeed);

    // Facing is clamped at 0 only when strictly negative.
    Vector forward;
    forward.x = -frame.rotation.e[0][2];
    forward.y = -frame.rotation.e[1][2];
    forward.z = -frame.rotation.e[2][2];
    double const facingD = ((double)toPoint.z * forward.z + (double)toPoint.y * forward.y) +
                           (double)forward.x * toPoint.x;
    float facing = (float)facingD;
    if (facingD < 0.0)
        facing = 0.0f;

    // pow(facing, 2.0), unrounded.
    return std::pow((double)facing, 2.0) * scaled / linearSpeed;
}

// The null guard is the original's. The original does not pre-zero the out value;
// failure returns 0 either way, so the zero-init is equivalent.
// Retail: 0x062e6200
unsigned GetObjectTypeOrZero(IObjInspect const* iface)
{
    if (iface == nullptr)
        return 0;

    unsigned type = 0;
    if (iface->GetType(type) != 0) // nonzero == failure
        return 0;
    return type;
}

// See AISteerInternal.h.
// Retail: 0x062e60e0
void GetIfacePositionOrZero(Vector* outPos, IObjInspect const* iface)
{
    if (iface != nullptr)
    {
        // Writes the object's physical centre (GetPhysicalRadius), not its position;
        // the radius is discarded. A non-zero status calls GetID() and returns zero.
        float unusedRadius = 0.0f;
        int const status = iface->GetPhysicalRadius(unusedRadius, *outPos);
        if (status == 0)
            return;
        (void)iface->GetID();
    }
    *outPos = Vector{ 0.0f, 0.0f, 0.0f };
}
