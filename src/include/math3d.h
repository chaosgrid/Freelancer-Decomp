// The 3D math types every module shares: Vector, Matrix, Transform and Quaternion.
//
// The 3DMathEngine interface (x86math.h), the engine and render interfaces and Common's exported
// classes are all spelled in terms of them. Retail's decorated names carry the class names
// (?get_transform@Csys@@QBE?AVTransform@@XZ, ...ABVVector@@..., ...ABVMatrix@@...). Matrix is
// 3x3 row-major, Transform is Matrix then translation, Quaternion is (w, x, y, z).
//
// Retail: Common.dll, classes Vector, Matrix and Transform.

#pragma once

// An aggregate (no constructor): `Vector V = {1, 2, 3};` and `= {}` are used everywhere. The
// original's three-float constructor (Common .text:0628b030, thiscall, RET 0xc, returns this) is
// Vec3Assign in common_ini.h for that reason.
class Vector
{
public:
    float x;
    float y;
    float z;

    // The member operators are not exported; the original compiles them out of line in each
    // module (freelancer.exe FUN_004d7270 is operator+=), thiscall; the assignment operators
    // return this.

    // Common FUN_062e2590 (RET 4). Caller: BuildOrientationBasis (FUN_062e1f40, 2 sites).
    Vector& operator-=(Vector const& V)
    {
        x -= V.x;
        y -= V.y;
        z -= V.z;
        return *this;
    }

    // freelancer.exe FUN_004d7270 (RET 4), each sum in the original's operand order.
    Vector& operator+=(Vector const& V)
    {
        x = V.x + x;
        y = V.y + y;
        z = V.z + z;
        return *this;
    }

    // Common FUN_062e25c0 (RET 4). Callers: BuildOrientationBasis (4 sites) and
    // ComputeInitialSplit (FUN_0632f480, 2 sites).
    Vector& operator*=(float S)
    {
        x *= S;
        y *= S;
        z *= S;
        return *this;
    }

    // Common FUN_062dc410 (RET 4): 1/S once (`FLD 1.0f; FDIV S`, kept on the x87 stack for the
    // three multiplies through 062dc42d, only the stores round), then this times that
    // reciprocal. The callers normalise by a length already computed (VectorLength,
    // FUN_06347e60).
    Vector& operator/=(float S)
    {
        double const Inv = 1.0 / (double)S;
        x = (float)(x * Inv);
        y = (float)(y * Inv);
        z = (float)(z * Inv);
        return *this;
    }

    // Common FUN_062c5a70 (RET 4: the hidden result pointer, returned in EAX).
    Vector operator-() const
    {
        Vector R;
        R.x = -x;
        R.y = -y;
        R.z = -z;
        return R;
    }
};

class Matrix
{
public:
    // Leaves the nine floats alone, as retail's does. Defaulted rather than written out, so
    // that a struct holding a Matrix is still zeroed as a whole by `= {}`.
    Matrix() = default;

    // Not exported by Common.dll, Server.dll or freelancer.exe: every module compiles its own
    // copy of this header body (Common .text:06284f70, freelancer.exe .text:00447b60 -- the
    // same 20 instructions, arguments stored row-major to +0x00..+0x20, RET 0x24).
    Matrix(float m00, float m01, float m02,
           float m10, float m11, float m12,
           float m20, float m21, float m22)
    {
        E[0][0] = m00;
        E[0][1] = m01;
        E[0][2] = m02;
        E[1][0] = m10;
        E[1][1] = m11;
        E[1][2] = m12;
        E[2][0] = m20;
        E[2][1] = m21;
        E[2][2] = m22;
    }

    float E[3][3];
};

// Writes the identity. Port helper: the original writes the nine values in place wherever it
// needs an identity (Csys::set_identity, Common .text:06261170), without a function.
inline void MatrixSetIdentity(Matrix& out)
{
    out.E[0][0] = 1.0f;
    out.E[0][1] = 0.0f;
    out.E[0][2] = 0.0f;
    out.E[1][0] = 0.0f;
    out.E[1][1] = 1.0f;
    out.E[1][2] = 0.0f;
    out.E[2][0] = 0.0f;
    out.E[2][1] = 0.0f;
    out.E[2][2] = 1.0f;
}

class Transform
{
public:
    Matrix Rotation;    // +0x00
    Vector Translation; // +0x24
};

// Writes the identity rotation and a zero translation (twelve plain stores, inlined).
// freelancer.exe has a function for it (FUN_004b5150); elsewhere the original writes it in
// place, often as a memset of the Transform and the three diagonal 1.0f stores.
inline void TransformSetIdentity(Transform& out)
{
    MatrixSetIdentity(out.Rotation);
    out.Translation.x = 0.0f;
    out.Translation.y = 0.0f;
    out.Translation.z = 0.0f;
}

// Four floats (w, x, y, z).
class Quaternion
{
public:
    float w;
    float x;
    float y;
    float z;
};

static_assert(sizeof(Quaternion) == 0x10, "Quaternion 4 floats");

static_assert(sizeof(Vector) == 0xC, "Vector is three floats");
static_assert(sizeof(Matrix) == 0x24, "Matrix is nine floats");
static_assert(sizeof(Transform) == 0x30, "Transform is Matrix + Vector");
