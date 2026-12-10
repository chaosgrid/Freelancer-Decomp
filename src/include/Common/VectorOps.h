// The inline x87 vector helpers of the INI and archetype code: Vec3Assign, VecCross3,
// VecNormalize3, Distance3, OrientedBox, VecCosineProject3 and AngleToBasisZColumn3.
//
// Retail: Common.dll.

#pragma once

// The original's Vector(float, float, float) constructor; not exported. A function here
// because Vector stays an aggregate (Math3D.h).
inline void Vec3Assign(Vector* dst, float x, float y, float z)
{
    dst->x = x;
    dst->y = y;
    dst->z = z;
}

// out = a x b, returns out. Used by BuildOrientationBasis.
// Precision: each product pair and its difference stay in double and all three components
// are computed before the first store, so each component rounds to float once and out may
// alias a or b.
inline Vector* VecCross3(Vector* out, Vector const* a, Vector const* b)
{
    double const x = (double)a->y * b->z - (double)a->z * b->y;
    double const y = (double)a->z * b->x - (double)a->x * b->z;
    double const z = (double)a->x * b->y - (double)a->y * b->x;
    out->x = (float)x;
    out->y = (float)y;
    out->z = (float)z;
    return out;
}

// out = src / |src|, or zero when |src| <= 0.01f or is NaN; returns out. Precision: src is
// copied to three float locals; (z*z + y*y) + x*x, its square root and the reciprocal stay in
// double, and each component is local * inv rounded to float.
inline Vector* VecNormalize3(Vector const* src, Vector* out)
{
    float x = src->x;
    float y = src->y;
    float z = src->z;
    double const len = std::sqrt(((double)z * z + (double)y * y) + (double)x * x);
    if (len > 0.01f)
    {
        double const inv = 1.0 / len;
        x = (float)(x * inv);
        y = (float)(y * inv);
        z = (float)(z * inv);
    }
    else
    {
        x = 0.0f;
        y = 0.0f;
        z = 0.0f;
    }
    out->x = x;
    out->y = y;
    out->z = z;
    return out;
}

// Euclidean distance between two points. The three differences stay in double, the sum is
// (dx*dx + dz*dz) + dy*dy, and the result is returned unrounded -- hence double. GuideBehavior
// rounds it at once; the state graph code compares the unrounded value before storing it.
inline double Distance3(Vector const* a, Vector const* b)
{
    double const DX = (double)a->x - b->x;
    double const DY = (double)a->y - b->y;
    double const DZ = (double)a->z - b->z;
    return std::sqrt((DX * DX + DZ * DZ) + DY * DY);
}

// OrientedBox: the box (center, the three axes as columns of the owning rotation, halfExtent)
// that RayOrientedBoxIntersect takes and OBBIntersect (file-local in
// src/Game/Common/AI/AIRaycast.cpp) tests pairwise.
struct OrientedBox
{
    Vector center;
    Vector axisX;
    Vector axisY;
    Vector axisZ;
    Vector halfExtent;
};

// out = normalize(b) * (|a| * clamp(dot(normalize(a), normalize(b)), -1, 1)): a's length
// projected onto b's direction, as a vector along b. Used by FollowBehavior. The original name
// is not known.
// Precision: a is normalised with a double inverse (lengths gated at > 0.01f, else zero); b's
// inverse is rounded to float, b.z * inv is rounded to float while b.x * inv and b.y * inv
// stay in double; the dot product stays in double and is clamped (NaN kept);
// |a| = sqrt((x*x + y*y) + z*z) of the original a is rounded to float; scale =
// float(|a| * dot); each output component is rounded to float once.
inline Vector* VecCosineProject3(Vector* out, Vector const* a, Vector const* b)
{
    Vector normA;
    VecNormalize3(a, &normA);

    float const bx = b->x;
    float const by = b->y;
    float const bz = b->z;
    double const lenB = std::sqrt(((double)by * by + (double)bz * bz) + (double)bx * bx);
    double dirBx = 0.0;
    double dirBy = 0.0;
    float dirBz = 0.0f;
    if (lenB > 0.01f)
    {
        float const invB = (float)(1.0 / lenB);
        dirBx = (double)invB * bx;
        dirBy = (double)by * invB;
        dirBz = (float)((double)bz * invB);
    }

    double dot = ((double)normA.y * dirBy + (double)dirBz * normA.z) + dirBx * normA.x;
    if (dot > 1.0)
        dot = 1.0;
    else if (dot < -1.0)
        dot = -1.0;

    float const magA =
        (float)std::sqrt(((double)a->x * a->x + (double)a->y * a->y) + (double)a->z * a->z);
    float const scale = (float)((double)magA * dot);
    out->x = (float)(dirBx * scale);
    out->y = (float)(dirBy * scale);
    out->z = (float)((double)dirBz * scale);
    return out;
}

// The angle between basis's z column and normalize(a - b), as fabs(acos(clamp(dot, -1, 1)));
// the clamp is two compare-and-store steps. Used by BuzzBehavior.
//
// Precision: the normalisation is its own, not VecNormalize3: d = a - b, each component
// rounded to float; len = sqrt((d.z*d.z + d.x*d.x) + d.y*d.y) unrounded; above 0.01f,
// inv = (float)(1.0 / len) and n = inv * d stays in double, else n = 0.
// dot = (float)((n.z*basis[2].z + n.y*basis[1].z) + n.x*basis[0].z), clamped to [-1, 1]; the
// result is a double the callers compare unrounded.
inline double AngleToBasisZColumn3(Matrix const* basis, Vector const* a, Vector const* b)
{
    float const dx = a->x - b->x;
    float const dy = a->y - b->y;
    float const dz = a->z - b->z;
    double const len = std::sqrt(((double)dz * dz + (double)dx * dx) + (double)dy * dy);
    double nx = 0.0;
    double ny = 0.0;
    double nz = 0.0;
    if (len > (double)0.01f)
    {
        float const inv = (float)(1.0 / len);
        nx = (double)inv * dx;
        ny = (double)dy * inv;
        nz = (double)dz * inv;
    }

    float dot = (float)((nz * basis->e[2][2] + ny * basis->e[1][2]) + nx * basis->e[0][2]);
    if (dot > 1.0f)
        dot = 1.0f;
    else if (dot < -1.0f)
        dot = -1.0f;

    return std::fabs(std::acos((double)dot));
}
