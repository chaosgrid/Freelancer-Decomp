// Csys, a coordinate frame (position plus orientation), and the matrix helpers around it: look,
// Euler and rotation matrix builders, column accessors and frame interpolation.
//
// Also the bridges to the engine, DALib_Engine_get_csys and set_csys, and Acquire3DMathEngine.
// The classes are declared in Csys.h.
//
// Retail: Common.dll, class Csys.

#include "Common/Csys.h"
#include "X86Math/X86Math.h" // CI3DMathEngine

#include "DALib/DALib.h"   // DALib::g_Engine, for DALib_Engine_get_csys
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"   // DACOM_Acquire, AGGDESC
#include "Math/X87Trig.h" // retail's inline FSIN / FCOS (EulerMatrix, RotateMatrix)

#include <cmath>     // fabs(float) (CsysError)
#include <math.h>
#include <stdlib.h>  // abs(int) -- retail truncates the dot product through it

namespace
{
    void CopyVector(Vector& dst, Vector const& src)
    {
        dst.x = src.x;
        dst.y = src.y;
        dst.z = src.z;
    }

    void CopyMatrix(Matrix& dst, Matrix const& src)
    {
        unsigned row = 0;
        for (; row < 3; ++row)
        {
            unsigned col = 0;
            for (; col < 3; ++col)
                dst.e[row][col] = src.e[row][col];
        }
    }

    void TransposeMatrix(Matrix& dst, Matrix const& src)
    {
        unsigned row = 0;
        for (; row < 3; ++row)
        {
            unsigned col = 0;
            for (; col < 3; ++col)
                dst.e[row][col] = src.e[col][row];
        }
    }

}

void CsysFromPosOrient(Csys& out, Vector const& pos, Matrix const& orient)
{
    out.m_Pos.x = pos.x;
    out.m_Pos.y = pos.y;
    out.m_Pos.z = pos.z;
    unsigned cell = 0;
    for (; cell < 9; ++cell)
        out.m_Orient.e[cell / 3][cell % 3] = orient.e[cell / 3][cell % 3];
}

Csys::Csys()
{
}

void Csys::SetIdentity()
{
    m_Pos.x = 0.0f;
    m_Pos.y = 0.0f;
    m_Pos.z = 0.0f;
    MatrixSetIdentity(m_Orient);
}

void Csys::Init(Vector const& newPos, Matrix const& newOrient)
{
    CopyVector(m_Pos, newPos);
    CopyMatrix(m_Orient, newOrient);
}

Transform Csys::GetTransform() const
{
    Transform out;
    CopyMatrix(out.rotation, m_Orient);
    CopyVector(out.translation, m_Pos);
    return out;
}

void Csys::SetTransform(Transform const& xform)
{
    CopyVector(m_Pos, xform.translation);
    CopyMatrix(m_Orient, xform.rotation);
}

// The Csys transforms go through the 3DMathEngine (retail's TU cache DAT_063fceb8, lazily
// filled by FUN_06391cf0 = Acquire3DMathEngine); its return codes are ignored, as in retail.

// FUN_06307490: TransformMatrix (slot +0x2c), then + Pos.
Vector Csys::TransFromFrame(Vector const& local) const
{
    Vector rotated;
    Acquire3DMathEngine()->TransformMatrix(rotated, m_Orient, local);
    Vector out;
    out.x = rotated.x + m_Pos.x;
    out.y = rotated.y + m_Pos.y;
    out.z = rotated.z + m_Pos.z;
    return out;
}

// FUN_06307500: MulMatrix (slot +0x20).
Matrix Csys::TransFromFrame(Matrix const& local) const
{
    Matrix out;
    Acquire3DMathEngine()->MulMatrix(out, m_Orient, local);
    return out;
}

// FUN_06307550: the two members above, in this order.
Csys Csys::TransFromFrame(Csys const& local) const
{
    Csys out;
    out.m_Pos = TransFromFrame(local.m_Pos);
    out.m_Orient = TransFromFrame(local.m_Orient);
    return out;
}

// FUN_06307610: World - Pos, then TransposeTransform (slot +0x38).
Vector Csys::TransToFrame(Vector const& world) const
{
    Vector delta;
    delta.x = world.x - m_Pos.x;
    delta.y = world.y - m_Pos.y;
    delta.z = world.z - m_Pos.z;
    Vector out;
    Acquire3DMathEngine()->TransposeTransform(out, m_Orient, delta);
    return out;
}

// FUN_06307680: transpose Orient, then MulMatrix (slot +0x20).
Matrix Csys::TransToFrame(Matrix const& world) const
{
    Matrix transposed;
    TransposeMatrix(transposed, m_Orient);
    Matrix out;
    Acquire3DMathEngine()->MulMatrix(out, transposed, world);
    return out;
}

// FUN_06307710: the two members above, in this order.
Csys Csys::TransToFrame(Csys const& world) const
{
    Csys out;
    out.m_Pos = TransToFrame(world.m_Pos);
    out.m_Orient = TransToFrame(world.m_Orient);
    return out;
}

// FUN_063079b0: Pos' = -TransposeTransform(Orient, Pos); Orient' = transpose(Orient).
Csys Csys::GetInverse() const
{
    Vector back;
    Acquire3DMathEngine()->TransposeTransform(back, m_Orient, m_Pos);
    Csys out;
    out.m_Pos.x = -back.x;
    out.m_Pos.y = -back.y;
    out.m_Pos.z = -back.z;
    TransposeMatrix(out.m_Orient, m_Orient);
    return out;
}

Csys __cdecl CsysIdentity()
{
    Csys out;
    out.SetIdentity();
    return out;
}

Csys __cdecl CsysInit(Vector const& pos, Matrix const& orient)
{
    Csys out;
    out.Init(pos, orient);
    return out;
}

// FUN_06307a80: trans_from_frame(Csys) with Left as `this`.
Csys __cdecl operator*(Csys const& left, Csys const& right)
{
    return left.TransFromFrame(right);
}

// FUN_063038b0. x87 stack values are double here, stored floats are float.
// - Degenerate look (1, 0, 0) unless the length is strictly greater than 1e-4 (unordered takes
//   the degenerate arm).
// - Side = (0, 1) only when |LookX| and |LookY| are both strictly below 1e-4; otherwise
//   (-LookX, LookY), NaN included.
// - The *0.0 terms are real multiplies (they carry NaN / infinity), and the normalisation has
//   no length guard.
Matrix __cdecl LookMatrix(Vector const& direction)
{
    Matrix out;

    const double x = direction.x;
    const double y = direction.y;
    const double z = direction.z;
    const double length = sqrt((x * x + y * y) + z * z);

    float lookX;
    float lookY;
    float lookZ;
    if (length > 1e-4)
    {
        const double inv = -1.0 / length;
        lookX = (float)(inv * direction.x);
        lookY = (float)(inv * direction.y);
        lookZ = (float)(inv * direction.z);
    }
    else
    {
        lookX = 1.0f;
        lookY = 0.0f;
        lookZ = 0.0f;
    }

    double sideX;
    double sideY;
    if (!(fabs((double)(lookX)) < 1e-4) || !(fabs((double)(lookY)) < 1e-4))
    {
        sideX = -(double)(lookX);
        sideY = lookY;
    }
    else
    {
        sideX = 0.0;
        sideY = 1.0;
    }

    const float c0 = (float)((double)(lookY) * 0.0 - (double)(lookZ) * sideX);
    const float c1 = (float)((double)(lookZ) * sideY - (double)(lookX) * 0.0);
    const float c2 = (float)(sideX * lookX - sideY * lookY);

    const float invN = (float)(1.0 / sqrt(((double)(c2) * c2 + (double)(c1) * c1) +
                                                     (double)(c0) * c0));
    const double c0N = (double)(c0) * invN;
    const double c1N = (double)(c1) * invN;
    const float c2N = (float)((double)(c2) * invN);

    out.e[2][2] = lookZ;
    out.e[2][1] = c2N;
    out.e[0][0] = (float)((double)(lookZ) * c1N - (double)(c2N) * lookY);
    out.e[1][0] = (float)((double)(c2N) * lookX - (double)(lookZ) * c0N);
    out.e[2][0] = (float)(c0N * lookY - c1N * lookX);
    out.e[0][1] = (float)(c0N);
    out.e[1][1] = (float)(c1N);
    out.e[0][2] = lookX;
    out.e[1][2] = lookY;
    return out;
}

Matrix __cdecl LookMatrixYup(Vector const& direction)
{
    // FUN_06303a60. x87 stack values are double here, stored floats are float.
    Matrix out;

    // Note the test is on the squared length, unlike LookMatrix. Degenerate look (0, 0, -1)
    // unless strictly greater (unordered takes the degenerate arm).
    const double x = direction.x;
    const double y = direction.y;
    const double z = direction.z;
    const double lenSq = (x * x + y * y) + z * z;
    float lookX;
    float lookY;
    float lookZ;
    if (lenSq > 1e-4)
    {
        const double inv = -1.0 / sqrt(lenSq);
        lookX = (float)(inv * x);
        lookY = (float)(inv * y);
        lookZ = (float)(inv * z);
    }
    else
    {
        lookX = 0.0f;
        lookY = 0.0f;
        lookZ = -1.0f;
    }

    // Ref = (0, 0, 1) only when |LookX| and |LookZ| are both strictly below 1e-4; otherwise
    // (-LookX, 0, LookZ), NaN included.
    const double lx = lookX;
    const double ly = lookY;
    const double lz = lookZ;
    double refX;
    double refZ;
    if (!(fabs(lx) < 1e-4) || !(fabs(lz) < 1e-4))
    {
        refX = -lx;
        refZ = lz;
    }
    else
    {
        refX = 0.0;
        refZ = 1.0;
    }

    // X and Z are the cross product of (RefX, 0, RefZ) with Look; the middle one is
    // RefZ*LookZ - RefX*LookX (still perpendicular to Look). The *0.0f terms are real
    // multiplies (they carry NaN / infinity).
    const double upX = (float)(refX * ly - lz * 0.0f);
    const double upY = (float)(refZ * lz - refX * lx);
    const double upZ = (float)(lx * 0.0f - ly * refZ);

    // No length guard. UpX and UpY scaled stay on the stack; UpZ is stored.
    const float upInv = (float)(1.0f / sqrt((upZ * upZ + upY * upY) + upX * upX));
    const double upXn = upX * upInv;
    const double upYn = upY * upInv;
    const double upZn = (float)(upZ * upInv);

    // Column 2 = Look, column 1 = Up, column 0 = Up x Look.
    out.e[2][2] = lookZ;
    out.e[2][1] = (float)upZn;
    out.e[0][0] = (float)(lz * upYn - upZn * ly);
    out.e[1][0] = (float)(upZn * lx - upXn * lz);
    out.e[2][0] = (float)(ly * upXn - upYn * lx);
    out.e[0][1] = (float)upXn;
    out.e[1][1] = (float)upYn;
    out.e[0][2] = lookX;
    out.e[1][2] = lookY;
    return out;
}

Matrix __cdecl EulerMatrix(Vector const& anglesDegrees)
{
    // FUN_06304230. The angles are stored as floats (degrees * DAT_0639d210); FSIN / FCOS
    // results stay on the x87 stack (cos(yaw) is spilled as a double). Only SinR*CosP and
    // CosR*CosP are rounded to float; each element is one double expression rounded at its
    // store.
    static const float DEG_TO_RAD = 0.017453292f;

    const float pitch = anglesDegrees.x * DEG_TO_RAD;
    const float yaw = anglesDegrees.y * DEG_TO_RAD;
    const float roll = anglesDegrees.z * DEG_TO_RAD;

    const double sinP = X87Sin((double)pitch);
    const double cosP = X87Cos((double)pitch);
    const double sinY = X87Sin((double)yaw);
    const double cosY = X87Cos((double)yaw);
    const double sinR = X87Sin((double)roll);
    const double cosR = X87Cos((double)roll);

    const double sinYSinP = sinY * sinP;
    const double sinRCosP = (float)(sinR * cosP);
    const double cosRCosP = (float)(cosR * cosP);

    Matrix out;
    out.e[0][0] = (float)(cosR * cosY);
    out.e[0][1] = (float)(sinYSinP * cosR - sinRCosP);
    out.e[0][2] = (float)(cosRCosP * sinY + sinR * sinP);
    out.e[1][0] = (float)(sinR * cosY);
    out.e[1][1] = (float)(sinYSinP * sinR + cosRCosP);
    out.e[1][2] = (float)(sinRCosP * sinY - cosR * sinP);
    out.e[2][0] = (float)(-sinY);
    out.e[2][1] = (float)(cosY * sinP);
    out.e[2][2] = (float)(cosY * cosP);
    return out;
}

Matrix __cdecl RotateMatrix(Vector const& anglesDegrees)
{
    // FUN_06303fe0. Starting from identity, the axes are folded in Y, X, Z, each by a MulMatrix
    // (engine slot +0x20) with the engine's return code ignored. An axis whose |angle| is not
    // strictly greater than 0.01 degrees (unordered included) is skipped.
    // Y (FUN_063041b0) and Z (FUN_063041f0) take cos/sin of the float-rounded angle. X is
    // inlined: FCOS uses the unrounded x*k still on the stack, FSIN the float-rounded copy.
    static const float DEG_TO_RAD = 0.017453292f;   // .rdata:0639d210
    static const double ANGLE_EPSILON = 0.01;      // .rdata:0639e6b0, compared against fabs()

    Matrix accum;
    MatrixSetIdentity(accum);
    Matrix tmp;

    if (fabs((double)(anglesDegrees.y)) > ANGLE_EPSILON)
    {
        const float angle = anglesDegrees.y * DEG_TO_RAD;
        const float cos = X87CosF((double)(angle));
        const float sin = X87SinF((double)(angle));
        Matrix rot;
        rot.e[0][0] = cos;  rot.e[0][1] = 0.0f; rot.e[0][2] = sin;
        rot.e[1][0] = 0.0f; rot.e[1][1] = 1.0f; rot.e[1][2] = 0.0f;
        rot.e[2][0] = -sin; rot.e[2][1] = 0.0f; rot.e[2][2] = cos;
        Acquire3DMathEngine()->MulMatrix(tmp, accum, rot);
        CopyMatrix(accum, tmp);
    }

    if (fabs((double)(anglesDegrees.x)) > ANGLE_EPSILON)
    {
        const double angleExact = (double)(anglesDegrees.x) * DEG_TO_RAD;
        const float angleRounded = (float)(angleExact);
        const float cos = X87CosF(angleExact);
        const float sin = X87SinF((double)(angleRounded));
        Matrix rot;
        rot.e[0][0] = 1.0f; rot.e[0][1] = 0.0f; rot.e[0][2] = 0.0f;
        rot.e[1][0] = 0.0f; rot.e[1][1] = cos;  rot.e[1][2] = -sin;
        rot.e[2][0] = 0.0f; rot.e[2][1] = sin;  rot.e[2][2] = cos;
        Acquire3DMathEngine()->MulMatrix(tmp, accum, rot);
        CopyMatrix(accum, tmp);
    }

    if (fabs((double)(anglesDegrees.z)) > ANGLE_EPSILON)
    {
        const float angle = anglesDegrees.z * DEG_TO_RAD;
        const float cos = X87CosF((double)(angle));
        const float sin = X87SinF((double)(angle));
        Matrix rot;
        rot.e[0][0] = cos;  rot.e[0][1] = -sin; rot.e[0][2] = 0.0f;
        rot.e[1][0] = sin;  rot.e[1][1] = cos;  rot.e[1][2] = 0.0f;
        rot.e[2][0] = 0.0f; rot.e[2][1] = 0.0f; rot.e[2][2] = 1.0f;
        Acquire3DMathEngine()->MulMatrix(tmp, accum, rot);
        CopyMatrix(accum, tmp);
    }

    return accum;
}

Matrix __cdecl GetDirectionMatrix(Transform const& xform, Vector const& target)
{
    // FUN_06303c10: aim the transform at Target. Column 2 becomes the normalised vector from
    // Target back to the transform's position, and the other two columns are rebuilt around it.
    Matrix base = xform.rotation;

    Vector delta;
    delta.x = xform.translation.x - target.x;
    delta.y = xform.translation.y - target.y;
    delta.z = xform.translation.z - target.z;

    // Only three exact zeros return the rotation unchanged (NaN rebuilds).
    if (delta.x == 0.0f && delta.y == 0.0f && delta.z == 0.0f)
        return base;

    // x87 stack values are double below, stored floats are float.
    const double dx = delta.x;
    const double dy = delta.y;
    const double dz = delta.z;
    const double invLen = 1.0 / sqrt((dz * dz + dy * dy) + dx * dx);
    Vector dir;
    dir.x = (float)(dx * invLen);
    dir.y = (float)(dy * invLen);
    dir.z = (float)(invLen * dz);

    // How parallel column 1 already is to Dir. Retail truncates the dot product to an integer
    // (_ftol) and takes the integer abs before the 0.98 compare (06303cf9..06303d16: ftol,
    // integer abs, FILD, FCOMP double 0.98), so only |dot| >= 1 picks column 0. The port
    // matches this on purpose; GetDirectionMatrix has no direct caller in freelancer.exe,
    // only the IAT slot 005c65a0.
    const double dot = ((double)base.e[1][1] * dir.y + (double)base.e[2][1] * dir.z) +
                       (double)base.e[0][1] * dir.x;
    const int truncated = abs((int)(long long)dot);

    Vector col0;
    Vector col1;
    if ((double)truncated <= 0.98)
    {
        // Reference axis: column 1 of the incoming rotation.
        Vector ref;
        ref.x = base.e[0][1];
        ref.y = base.e[1][1];
        ref.z = base.e[2][1];

        // Ortho = Ref - Dir * Along, one float product each.
        const float along = (float)(((double)ref.z * dir.z + (double)ref.y * dir.y) + (double)ref.x * dir.x);
        Vector ortho;
        ortho.x = ref.x - along * dir.x;
        ortho.y = ref.y - along * dir.y;
        ortho.z = ref.z - along * dir.z;

        // The reciprocal stays on the stack.
        const double ox = ortho.x;
        const double oy = ortho.y;
        const double oz = ortho.z;
        const double inv = 1.0f / sqrt((ox * ox + oy * oy) + oz * oz);
        col1.x = (float)(ox * inv);
        col1.y = (float)(oy * inv);
        col1.z = (float)(oz * inv);

        // Col0 = Col1 x Dir.
        col0.z = (float)((double)col1.x * dir.y - (double)col1.y * dir.x);
        col0.y = (float)((double)col1.z * dir.x - (double)col1.x * dir.z);
        col0.x = (float)((double)col1.y * dir.z - (double)col1.z * dir.y);
    }
    else
    {
        // Reference axis: column 0 instead.
        Vector ref;
        ref.x = base.e[0][0];
        ref.y = base.e[1][0];
        ref.z = base.e[2][0];

        const float along = (float)(((double)ref.z * dir.z + (double)ref.y * dir.y) + (double)ref.x * dir.x);
        Vector ortho;
        ortho.x = ref.x - along * dir.x;
        ortho.y = ref.y - along * dir.y;
        ortho.z = ref.z - along * dir.z;

        const double ox = ortho.x;
        const double oy = ortho.y;
        const double oz = ortho.z;
        const double inv = 1.0f / sqrt((ox * ox + oy * oy) + oz * oz);
        col0.x = (float)(ox * inv);
        col0.y = (float)(oy * inv);
        col0.z = (float)(oz * inv);

        // Dir x Col0, the opposite order from the other arm, so the basis stays right-handed.
        col1.x = (float)((double)col0.z * dir.y - (double)col0.y * dir.z);
        col1.y = (float)((double)col0.x * dir.z - (double)col0.z * dir.x);
        col1.z = (float)((double)col0.y * dir.x - (double)col0.x * dir.y);
    }

    // FUN_06275ee0 writes its three arguments as columns.
    Matrix out;
    out.e[0][0] = col0.x; out.e[1][0] = col0.y; out.e[2][0] = col0.z;
    out.e[0][1] = col1.x; out.e[1][1] = col1.y; out.e[2][1] = col1.z;
    out.e[0][2] = dir.x;  out.e[1][2] = dir.y;  out.e[2][2] = dir.z;
    return out;
}

Vector __cdecl MatrixColumn2(Matrix const& m)
{
    // FUN_062d3af0 (thiscall in retail). Raw column 2, no sign flip -- unlike the inlined
    // "Forward = -E[*][2]" call sites elsewhere.
    Vector out;
    out.x = m.e[0][2];
    out.y = m.e[1][2];
    out.z = m.e[2][2];
    return out;
}

Vector __cdecl MatrixColumn0(Matrix const& m)
{
    // FUN_062e0480 (thiscall in retail). Raw column 0, no sign flip.
    Vector out;
    out.x = m.e[0][0];
    out.y = m.e[1][0];
    out.z = m.e[2][0];
    return out;
}

Vector __cdecl MatrixColumn1(Matrix const& m)
{
    // FUN_062e04a0 (thiscall in retail). Raw column 1, no sign flip.
    Vector out;
    out.x = m.e[0][1];
    out.y = m.e[1][1];
    out.z = m.e[2][1];
    return out;
}

void __cdecl MatrixSetColumn2(Matrix& m, Vector const& src)
{
    // FUN_062e3710, the setter mirror of MatrixColumn2.
    m.e[0][2] = src.x;
    m.e[1][2] = src.y;
    m.e[2][2] = src.z;
}

Csys __cdecl DALibEngineGetCsys(long handle)
{
    // FUN_06307900: GetInstanceTransform (engine slot +0xa0) repacked as a Csys. Nothing is
    // tested.
    Transform const* const xform =
        DALib::g_Engine->GetInstanceTransform(handle);

    Csys out;
    out.m_Pos = xform->translation;
    out.m_Orient = xform->rotation;
    return out;
}


// FUN_06307cc0: the largest |A - B| over the position and the nine matrix elements. A NaN
// difference is never taken.
float __cdecl CsysError(Csys const& a, Csys const& b)
{
    float error = 0.0f;
    float const deltaX = fabs(a.m_Pos.x - b.m_Pos.x);
    float const deltaY = fabs(a.m_Pos.y - b.m_Pos.y);
    float const deltaZ = fabs(a.m_Pos.z - b.m_Pos.z);

    if (error < deltaX) error = deltaX;
    if (error < deltaY) error = deltaY;
    if (error < deltaZ) error = deltaZ;

    unsigned row = 0;
    for (; row < 3; ++row)
    {
        unsigned col = 0;
        for (; col < 3; ++col)
        {
            float const delta = fabs(a.m_Orient.e[row][col] - b.m_Orient.e[row][col]);
            if (error < delta) error = delta;
        }
    }
    return error;
}

// FUN_06307b40 (ordinal 1332). x87: dx, dy, dy*T and dz*T stay on the stack; dz and dx*T are
// spilled as floats. Orientation: MatrixToQuaternion of B then A, QuatSlerp, a temporary copy,
// QuaternionToMatrix; return codes are ignored.
Csys __cdecl CsysInterpolate(Csys a, Csys b, float t)
{
    double const dx = (double)(b.m_Pos.x) - (double)(a.m_Pos.x);
    double const dy = (double)(b.m_Pos.y) - (double)(a.m_Pos.y);
    float const dzF = (float)((double)(b.m_Pos.z) - (double)(a.m_Pos.z));
    float const dxTF = (float)(dx * (double)(t));
    double const dyT = dy * (double)(t);
    double const dzT = (double)(dzF) * (double)(t);

    Csys result;
    result.m_Pos.x = (float)((double)(dxTF) + (double)(a.m_Pos.x));
    result.m_Pos.y = (float)(dyT + (double)(a.m_Pos.y));
    result.m_Pos.z = (float)(dzT + (double)(a.m_Pos.z));

    Quaternion quatB;
    Quaternion quatA;
    Quaternion quatOut;
    Acquire3DMathEngine()->MatrixToQuaternion(quatB, b.m_Orient);
    Acquire3DMathEngine()->MatrixToQuaternion(quatA, a.m_Orient);
    Acquire3DMathEngine()->QuatSlerp(quatOut, quatA, quatB, t);
    Quaternion const quatTmp = quatOut;
    Acquire3DMathEngine()->QuaternionToMatrix(result.m_Orient, quatTmp);
    return result;
}

// FUN_06307960: the Csys as a Transform, to SetInstanceMatrix (engine slot +0x9c). The engine
// is not tested.
void __cdecl DALibEngineSetCsys(long handle, Csys const& inCsys)
{
    Transform xform = inCsys.GetTransform();
    DALib::g_Engine->SetInstanceMatrix(handle, &xform);
}

// FUN_06391cf0. DEVIATION: retail's body does not cache; it acquires and calls CreateInstance
// every time, and the caching lives in about 25 per-translation-unit statics at the call
// sites. The port's call sites do not cache, so the cache is collapsed into this one static.
// Retail may hold up to 25 references to the engine, the port holds one; no call site ever
// releases its reference. If CreateInstance ever stops returning a shared instance, move the
// cache back out to the call sites.
CI3DMathEngine* __cdecl Acquire3DMathEngine()
{
    static CI3DMathEngine* cachedEngine = nullptr;
    if (cachedEngine != nullptr)
        return cachedEngine;

    // A 12-byte descriptor: AGGDESC's {size, interface name} plus a null third dword.
    struct Faggdesc12
    {
        Aggdesc base;
        void* Reserved08;
    };

    Faggdesc12 desc;
    desc.base.size = 12;
    desc.base.interfaceName = "3DMathEngine";
    desc.Reserved08 = nullptr;

    // CreateInstance (slot +0x0c) with no test of the manager.
    void* engine = nullptr;
    ICOManager* const manager = DACOM_Acquire();
    manager->CreateInstance(&desc.base, &engine);

    cachedEngine = static_cast<CI3DMathEngine*>(engine);
    return cachedEngine;
}
