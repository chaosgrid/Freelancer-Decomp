// The inline x87 vector helpers of the INI and archetype code: Vec3Assign, VecCross3,
// VecNormalize3, Distance3, OrientedBox, VecCosineProject3 and AngleToBasisZColumn3.
//
// Retail: Common.dll.

#pragma once

// 0x0628b030 -- the original's Vector(float, float, float) constructor (thiscall, RET 0xc,
// returns this). Not exported. A function here because Vector stays an aggregate
// (math3d.h).
inline void Vec3Assign(Vector* dst, float x, float y, float z)
{
    dst->x = x;
    dst->y = y;
    dst->z = z;
}

// FUN_062e25f0, __cdecl(Out, A, B): Out = A x B, returns Out. 3 call sites, all in
// BuildOrientationBasis.
// Precision (062e25f8-062e2627): each product pair and its FSUBP stay on the x87 stack and
// all three components are computed before the first FSTP float, so each component rounds
// once and Out may alias A or B.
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

// FUN_062e1680, __cdecl(Out, Src), returns Out: Out = Src / |Src|, or zero when |Src| <=
// 0.01f (DAT_0639e6b8). 8 callers. Precision (.text:062e1680-062e1723): Src is copied to
// three float locals, (z*z + y*y) + x*x, FSQRT and the reciprocal (FDIVR 1.0f) stay on the
// x87 stack, the gate is `FCOM 0.01f; TEST AH,0x41; JNZ` (less, equal or unordered ->
// zero), and each component is `local * inv` FSTP'd to float.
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

// FUN_062e4f20, __cdecl(A, B): Euclidean distance between two points. 062e4f28-062e4f4e: the three
// FSUBs stay on the x87 stack, the sum is (dx*dx + dz*dz) + dy*dy, FSQRT, and the
// result is returned in ST0 UNROUNDED -- hence double. Callers: 0x062cf724
// (GuideBehavior, FSTP float at once) and 0x062e83ac (IUStateGraph, which FCOMs the
// unrounded value before storing it).
inline double Distance3(Vector const* a, Vector const* b)
{
    double const DX = (double)a->x - b->x;
    double const DY = (double)a->y - b->y;
    double const DZ = (double)a->z - b->z;
    return std::sqrt((DX * DX + DZ * DZ) + DY * DY);
}

// OrientedBox: the 15-float box (Center, the three axes as columns of the owning rotation,
// HalfExtent) RayOrientedBoxIntersect (FUN_062dfd80) takes and FUN_062e04c0 (OBBIntersect,
// file-local in src/Common/common_airaycast.cpp) tests pairwise.
struct OrientedBox
{
    Vector center;
    Vector axisX;
    Vector axisY;
    Vector axisZ;
    Vector halfExtent;
};

// FUN_062e1730, __cdecl(Out, A, B). Callers .text:062cd287 (FollowBehavior) and 062d7abd.
// Out = normalize(B) * (|A| * clamp(dot(normalize(A), normalize(B)), -1, 1)): A's length
// projected onto B's direction, as a vector along B. Retail name unknown.
// Precision (.text:062e1730-062e18ec): A is normalised with a
// double inverse (both lengths are sqrt((y*y + z*z) + x*x), gate `> 0.01f`, else zero); B's
// inverse is FSTP float, B.z * inv FSTP float, while B.x * inv and B.y * inv stay on the FPU;
// Dot = (A.y*b.y + b.z*A.z) + b.x*A.x on the FPU, clamped (above 1.0f -> 1.0f, below -1.0f ->
// -1.0f, NaN kept); Mag = sqrt((x*x + y*y) + z*z) of the original A FSTP float; Scale =
// float(Mag * Dot); Out = (b.x * Scale, b.y * Scale, float(b.z) * Scale), each FSTP float.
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

// FUN_062e1e20, __cdecl(Basis, A, B): the angle between Basis's z column (Basis[0..2].z,
// `FLD [EAX+8]` / `[EAX+0x14]` / `[EAX+0x20]`) and normalize(A - B), as
// fabs(acos(clamp(dot, -1, 1))). Ghidra's rendering drops the two clamp stores. Constants
// DAT_06399404 = -1.0f, DAT_06399408 = 0.0f, DAT_0639a1d0 = 1.0f. Basis stays a raw
// 3-Vector array (no owning type confirmed). Caller: BuzzBehavior.
//
// Precision (.text:062e1e20-062e1f3e): the normalization is inlined, not VecNormalize3:
// D = A - B (each FSTP float); Len =
// sqrt((D.z*D.z + D.x*D.x) + D.y*D.y) unrounded; above 0.01f (TEST AH,0x41 + JNZ) Inv =
// (float)(1.0 / Len) and N = Inv * D stays on the x87 stack, else N = 0. Dot =
// (float)((N.z*Basis[2].z + N.y*Basis[1].z) + N.x*Basis[0].z) (the FXCH chain at
// 062e1ec6-062e1ee5); > 1.0f -> 1.0f, else < -1.0f (TEST AH,0x5 + JP keeps >=) -> -1.0f;
// returns FABS(_CIacos(Dot)) in ST0, i.e. a double the callers FCOMP unrounded.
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
