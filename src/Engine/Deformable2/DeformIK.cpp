// Inverse kinematics for characters: the small SVD and pseudo-inverse matrix routines, and the
// CIkEvent joint chain with its damped-least-squares solvers.
//
// Retail: Deformable2.dll, Src\Deformable2\deformIK.cpp and Mat.h.

#include "Deformable2Internal.h"
#include "EyeMaterial.h"
#include "Render/ICamera.h"
#include "Port/MsvcrtCompat.h"

#include <cstddef>
#include <cstdarg>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <vector>

// Helpers local to this file.
namespace
{
    double IkLen3(const Vector* vec);
    void IkCross3(Vector* dest, const Vector* left, const Vector* right);
    void IkColsToMat(Matrix* out, const Vector* col0, const Vector* col1, const Vector* col2);
    Matrix* IkEulerClamp(Matrix* out, const EngineJointBlock* bone, const Matrix* mat);

    void IkEulerExtract(float* outYaw, float* outPitch, float* outRoll, const Matrix* mat,
                        bool alt);

    void IkMathMulMatrix(Matrix* out, const Matrix* left, const Matrix* right);


    // IK current and trial poses; row zero holds the start joint.
    Matrix g_IkCurRot[IK_MAX_JOINTS + 1];
    Vector g_IkCurPos[IK_MAX_JOINTS + 1];
    Vector g_IkNewPos[IK_MAX_JOINTS + 1];
    Matrix g_IkNewRot[IK_MAX_JOINTS + 1];
} // namespace

// FUN_065f9d70 transpose; FUN_065faef0 A*B; FUN_065fafc0 A*x.
void SvdMatrix::Transpose(SvdMatrix* out) const
{
    out->m_RowCount = m_ColCount;
    out->m_ColCount = m_RowCount;
    const int rows = m_RowCount;
    const int cols = m_ColCount;
    for (int row = 0; row < rows; ++row)
    {
        for (int col = 0; col < cols; ++col)
            out->m_Cell[col][row] = m_Cell[row][col];
    }
}

// Shared helpers for the two damped-least-squares solvers.

// SvdMatrix-shaped vectors (FUN_065fafc0 writes its row count into the thirteenth dword).
struct IkVec
{
    float cell[12];
    int count;
};

static_assert(sizeof(IkVec) == 0x34, "IK vector is 13 dwords");

// Keep Rest9 adjacent: a locked first joint writes into the preceding cells.
struct IkDlsJacobian
{
    Matrix rest9;
    SvdMatrix j;
};

static_assert(offsetof(IkDlsJacobian, j) == 0x24, "the Jacobian sits right after the scratch");

// The locals both solvers share, by their frame slots (FUN_065fc000 / FUN_065fce60). Nothing
// in the frame is cleared: J, the vectors, TargetPos / targetMat when their flag is clear and
// Held3 before the first unlocked joint hold whatever was there, as in retail.
struct IkDlsFrame
{
    bool pos;               // [0x13] / [0x13]  m_AimFlags bit 5
    bool ori;               // [0x11] / [0x12]  m_AimFlags bit 6
    int posDim;              // [0x48] / [0x54]  pos ? 3 : 0
    int taskDim;             // [0x58] / [0x58]  posDim + (ori ? 3 : 0)
    int dof;                 // [0x38] / [0x40]
    int jointIters;          // [0x30] / [0x44]
    int endIndex;            // [0x64] / [0x70]  JointCount, the chain end's scratch row
    int counter;             // [0x24] / [0x20]
    int counterFloor;        // [0xa8] / [0x9c]
    float alpha;             // [0x20] / [0x28]
    float accum;             // [0x1c] / [0x24]
    Vector targetPos;        // [0x68] / [0x5c]  m_TargetA, copied when pos
    Matrix targetMat;        // [0x2d0] / [0x2c4] m_TargetB, copied when ori
    Quaternion targetQ;      // [0x124] / [0x118]
    Vector held3;            // [0xac] / [0xac]
    IkDlsJacobian block;    // [0x2f4] / [0x2e8]
    SvdMatrix jtJ;          // [0x560] / [0x554]
    SvdMatrix jt;           // [0x7a8] / [0x79c]
    SvdMatrix pinv;         // [0x9f0] / [0x9e4]
    IkVec error;            // [0x134] / [0x128]
    IkVec achieved;         // [0x168] / [0x15c]
    IkVec jtE;              // [0x19c] / [0x190]
    IkVec delta;            // [0x268] / [0x25c]
    IkVec pull;             // [0x29c] / [0x290]
};

// Helpers local to this file.
namespace
{
    // The dimension stores before the first round. The J counts are the only ones read as stored;
    // FUN_065f9d70, FUN_065faef0 and FUN_065fafc0 rewrite the others.
    void IkDlsSetup(IkDlsFrame* frame)
    {
        frame->block.j.m_RowCount = frame->taskDim;
        frame->block.j.m_ColCount = frame->dof;
        frame->jt.m_RowCount = frame->dof;
        frame->jt.m_ColCount = frame->taskDim;
        frame->jtJ.m_RowCount = frame->taskDim + frame->dof;
        frame->jtJ.m_ColCount = frame->dof;
        frame->delta.count = frame->dof;
        frame->achieved.count = frame->taskDim;
        frame->counter = 1;
        frame->counterFloor = 1;
        frame->alpha = 1.0f;
        frame->accum = 0.0f;
    }

    // Shared scratch used by the SVD scalar operations.
    float g_SvdSqrArg = 0.0f;

    // FUN_065f9e00 (two floats; ECX unused).
    double SvdPythag(float left, float right)
    {
        const double absLeft = std::fabs((double)left);
        const float absRight = std::fabs(right);
        if (absLeft > (double)absRight)
        {
            const double ratio = (double)absRight / absLeft;
            g_SvdSqrArg = (float)ratio;
            if (ratio == 0.0)
                return absLeft * std::sqrt(0.0 + 1.0);
            const double ratioF = (double)g_SvdSqrArg;
            return absLeft * std::sqrt(ratioF * ratioF + 1.0);
        }
        if ((double)absRight == 0.0)
            return 0.0;
        const double ratio = absLeft / (double)absRight;
        g_SvdSqrArg = (float)ratio;
        if (ratio == 0.0)
            return std::sqrt(0.0 + 1.0) * (double)absRight;
        const double ratioF = (double)g_SvdSqrArg;
        return std::sqrt(ratioF * ratioF + 1.0) * (double)absRight;
    }

    // FUN_065f9ed0. Retail rounds the sum to float once before the compare, as SSE float addition
    // does.
    bool SvdIsNegligible(float value, float anorm)
    {
        return (value + anorm) == anorm;
    }

    float SvdAbs(float value)
    {
        return (value < 0.0f) ? -value : value;
    }

    float g_SvdMaxArg1 = 0.0f;
    float g_SvdMaxArg2 = 0.0f;
    int g_SvdMinArg1 = 0;
    int g_SvdMinArg2 = 0;

    float& SvdCell(float* base, int row, int col)
    {
        return base[row * SVD_MAX_DIM + col];
    }

    // Retail's sign test before each FSQRT / FABS sets C0 when below zero OR unordered (a NaN
    // counts as negative).
    bool SvdSignC0(float value)
    {
        return !((double)value >= 0.0);
    }

    // |Value| negated unless the sign test set C0: the FABS / (C0 ? FCHS) / FCHS tail both
    // Householder halves use.
    double SvdNegSignOf(double value, bool signNegative)
    {
        double magnitude = std::fabs(value);
        if (signNegative)
            magnitude = -magnitude;
        return -magnitude;
    }
} // namespace

// FUN_065f9f00 (thiscall on the source matrix: A, W, V): Golub-Reinsch SVD.
unsigned char SvdMatrix::SvdCmp(float* a, float* w, float* v)
{
    float rv1[12];
    float g = 0.0f;
    float anorm = 0.0f;
    double scale = 0.0;
    int l = 0;
    int i = 0;
    while (i < m_ColCount)
    {
        l = i + 1;
        rv1[i] = (float)(scale * (double)g);
        g = 0.0f;
        scale = 0.0;
        double sum = 0.0;
        if (i < m_RowCount)
        {
            for (int k = i; k < m_RowCount; ++k)
                scale += std::fabs((double)(SvdCell(a, k, i)));
            if (scale != 0.0)
            {
                const double inv = 1.0 / scale;
                for (int k = i; k < m_RowCount; ++k)
                {
                    const double scaled = inv * (double)(SvdCell(a, k, i));
                    SvdCell(a, k, i) = (float)scaled;
                    sum += scaled * scaled;
                }
                const float f = SvdCell(a, i, i);
                g = (float)(SvdNegSignOf(std::sqrt(sum), SvdSignC0(f)));
                const double h = (double)f * (double)g - sum;
                SvdCell(a, i, i) = (float)((double)f - (double)g);
                if (l < m_ColCount)
                {
                    const double hInv = 1.0 / h;
                    for (int j = l; j < m_ColCount; ++j)
                    {
                        double dot = 0.0;
                        if (i < m_RowCount)
                        {
                            for (int k = i; k < m_RowCount; ++k)
                                dot += (double)(SvdCell(a, k, j)) *
                                       (double)(SvdCell(a, k, i));
                        }
                        const float factor = (float)(hInv * dot);
                        if (i >= m_RowCount)
                            continue;

                        for (int k = i; k < m_RowCount; ++k)
                            SvdCell(a, k, j) = (float)(
                                (double)factor * SvdCell(a, k, i) +
                                (double)(SvdCell(a, k, j)));
                    }
                }
                for (int k = i; k < m_RowCount; ++k)
                    SvdCell(a, k, i) = (float)(scale * (double)(SvdCell(a, k, i)));
            }
        }
        w[i] = (float)(scale * (double)g);

        g = 0.0f;
        scale = 0.0;
        sum = 0.0;
        if (i < m_RowCount && i != m_ColCount && l < m_ColCount)
        {
            for (int k = l; k < m_ColCount; ++k)
                scale += std::fabs((double)(SvdCell(a, i, k)));
            if (scale != 0.0)
            {
                const double inv = 1.0 / scale;
                for (int k = l; k < m_ColCount; ++k)
                {
                    const double scaled = inv * (double)(SvdCell(a, i, k));
                    SvdCell(a, i, k) = (float)scaled;
                    sum += scaled * scaled;
                }
                const float sumF = (float)sum;
                const float f = SvdCell(a, i, l);
                const double gd = SvdNegSignOf(std::sqrt((double)sumF), SvdSignC0(f));
                g = (float)gd;
                const float h = (float)(gd * (double)f -
                                                   (double)sumF);
                SvdCell(a, i, l) = (float)((double)f - (double)g);
                if (l < m_ColCount)
                {
                    const double hInv = 1.0 / (double)h;
                    for (int k = l; k < m_ColCount; ++k)
                        rv1[k] = (float)(hInv * (double)(SvdCell(a, i, k)));
                }
                if (l < m_RowCount)
                {
                    for (int j = l; j < m_RowCount; ++j)
                    {
                        double dot = 0.0;
                        if (l < m_ColCount)
                        {
                            for (int k = l; k < m_ColCount; ++k)
                                dot += (double)(SvdCell(a, i, k)) *
                                       (double)(SvdCell(a, j, k));
                        }
                        if (l >= m_ColCount)
                            continue;

                        for (int k = l; k < m_ColCount; ++k)
                            SvdCell(a, j, k) = (float)(
                                dot * (double)rv1[k] +
                                (double)(SvdCell(a, j, k)));
                    }
                }
                if (l < m_ColCount)
                {
                    for (int k = l; k < m_ColCount; ++k)
                        SvdCell(a, i, k) = (float)(scale * (double)(SvdCell(a, i, k)));
                }
            }
        }
        g_SvdMaxArg1 = anorm;
        g_SvdMaxArg2 = (float)(std::fabs((double)w[i]) +
                                          std::fabs((double)rv1[i]));
        if (!(anorm > g_SvdMaxArg2))
            anorm = g_SvdMaxArg2;
        i = l;
    }

    // Right-hand transforms into V, i from n-1 down; g (float) and l carry.
    i = m_ColCount - 1;
    while (i >= 0)
    {
        if (i < m_ColCount)
        {
            if (g != 0.0f)
            {
                if (l < m_ColCount)
                {
                    const double gInv = 1.0 / (double)g;
                    for (int j = l; j < m_ColCount; ++j)
                        SvdCell(v, j, i) = (float)(
                            (double)(SvdCell(a, i, j)) /
                            (double)(SvdCell(a, i, l)) * gInv);
                }
                if (l < m_ColCount)
                {
                    for (int j = l; j < m_ColCount; ++j)
                    {
                        double dot = 0.0;
                        if (l < m_ColCount)
                        {
                            for (int k = l; k < m_ColCount; ++k)
                                dot += (double)(SvdCell(v, k, j)) *
                                       (double)(SvdCell(a, i, k));
                        }
                        if (l >= m_ColCount)
                            continue;

                        for (int k = l; k < m_ColCount; ++k)
                            SvdCell(v, k, j) = (float)(
                                dot * (double)(SvdCell(v, k, i)) +
                                (double)(SvdCell(v, k, j)));
                    }
                }
            }
            if (l < m_ColCount)
            {
                for (int j = l; j < m_ColCount; ++j)
                {
                    SvdCell(v, j, i) = 0.0f;
                    SvdCell(v, i, j) = 0.0f;
                }
            }
        }
        SvdCell(v, i, i) = 1.0f;
        g = rv1[i];
        l = i;
        i -= 1;
    }

    // Left-hand transforms into A, i from min(m, n)-1 down (IMIN through DAT_066032a4 /
    // DAT_066032a0).
    g_SvdMinArg1 = m_RowCount;
    g_SvdMinArg2 = m_ColCount;
    const int minDim = (g_SvdMinArg1 < g_SvdMinArg2) ? g_SvdMinArg1 : g_SvdMinArg2;
    i = minDim - 1;
    while (i >= 0)
    {
        l = i + 1;
        const float wVal = w[i];
        if (l < m_ColCount)
        {
            for (int j = l; j < m_ColCount; ++j)
                SvdCell(a, i, j) = 0.0f;
        }
        if (wVal != 0.0f)
        {
            const float gInv = (float)(1.0 / (double)wVal);
            if (l < m_ColCount)
            {
                for (int j = l; j < m_ColCount; ++j)
                {
                    double dot = 0.0;
                    if (l < m_RowCount)
                    {
                        for (int k = l; k < m_RowCount; ++k)
                            dot += (double)(SvdCell(a, k, i)) *
                                   (double)(SvdCell(a, k, j));
                    }
                    const float factor = (float)(
                        dot / (double)(SvdCell(a, i, i)) * (double)gInv);
                    if (i >= m_RowCount)
                        continue;

                    for (int k = i; k < m_RowCount; ++k)
                        SvdCell(a, k, j) = (float)(
                            (double)factor * SvdCell(a, k, i) +
                            (double)(SvdCell(a, k, j)));
                }
            }
            if (i < m_RowCount)
            {
                for (int k = i; k < m_RowCount; ++k)
                    SvdCell(a, k, i) = (float)((double)gInv *
                                                          (double)(SvdCell(a, k, i)));
            }
        }
        else
        {
            if (i < m_RowCount)
            {
                for (int k = i; k < m_RowCount; ++k)
                    SvdCell(a, k, i) = 0.0f;
            }
        }
        SvdCell(a, i, i) = (float)((double)(SvdCell(a, i, i)) + 1.0);
        i -= 1;
    }

    // Diagonalisation, k from n-1 down, its from 1.
    int k = m_ColCount - 1;
    while (k >= 0)
    {
        int its = 1;
        for (;;)
        {
            // l from k down. |rv1[l]| negligible -> no cancellation;
            // |W[l-1]| negligible (or l ran below 0) -> cancellation with this l.
            bool cancel = true;
            int nm = k - 1;
            l = k;
            while (l >= 0)
            {
                nm = l - 1;
                if (SvdIsNegligible(SvdAbs(rv1[l]), anorm))
                {
                    cancel = false;
                    break;
                }
                if (SvdIsNegligible(SvdAbs(w[nm]), anorm))
                    break;
                l = nm;
            }
            if (cancel && l <= k)
            {
                // c is stored as float, s stays double on the FPU.
                float cosValue = 0.0f;
                double sinValue = 1.0;
                for (int row = l; row <= k; ++row)
                {
                    const float f = (float)(sinValue * (double)rv1[row]);
                    rv1[row] = (float)((double)cosValue * rv1[row]);
                    if (SvdIsNegligible(SvdAbs(f), anorm))
                        break;
                    const float gw = w[row];
                    const double hyp = SvdPythag(f, gw);
                    w[row] = (float)hyp;
                    const double hInv = 1.0 / hyp;
                    cosValue = (float)((double)gw * hInv);
                    sinValue = -(hInv * (double)f);
                    for (int j = 0; j < m_RowCount; ++j)
                    {
                        const double y = (double)(SvdCell(a, j, nm));
                        const double z = (double)(SvdCell(a, j, row));
                        SvdCell(a, j, nm) = (float)(y * cosValue + z * sinValue);
                        SvdCell(a, j, row) = (float)(z * cosValue - y * sinValue);
                    }
                }
            }

            const float z = w[k];
            if (l == k)
            {
                // Only "below zero" flips; an unordered compare (NaN) does not.
                if ((double)z < 0.0)
                {
                    w[k] = -z;
                    for (int j = 0; j < m_ColCount; ++j)
                        SvdCell(v, j, k) = -SvdCell(v, j, k);
                }
                break;
            }
            if (its == SVD_MAX_ITER)
                return 0;

            // Shift from the bottom 2x2 minor.
            float x = w[l];
            nm = k - 1;
            float y = w[nm];
            float gv = rv1[nm];
            float h = rv1[k];
            float f = (float)(
                (((double)y - z) * ((double)z + y) +
                 ((double)gv - h) * ((double)h + gv)) /
                ((double)y * h + (double)y * h));
            const double gSigned = SvdSignC0(f) ? -std::fabs(SvdPythag(f, 1.0f))
                                                : std::fabs(SvdPythag(f, 1.0f));
            f = (float)(
                (((double)y / ((double)f + gSigned) - h) * h +
                 ((double)x - z) * ((double)x + z)) /
                (double)x);
            float cosValue = 1.0f;
            float sinValue = 1.0f;

            // The QR sweep; every quantity is stored as float between steps.
            for (int j = l; j <= nm; ++j)
            {
                const int next = j + 1;
                const float gNext = rv1[next];
                y = w[next];
                h = (float)((double)sinValue * gNext);
                gv = (float)((double)cosValue * gNext);
                double zd = SvdPythag(f, h);
                rv1[j] = (float)zd;
                double zInv = 1.0 / zd;
                cosValue = (float)((double)f * zInv);
                sinValue = (float)(zInv * (double)h);
                f = (float)((double)x * cosValue + (double)gv * sinValue);
                gv = (float)((double)cosValue * gv - (double)x * sinValue);
                h = (float)((double)y * sinValue);
                y = (float)((double)y * cosValue);
                for (int jj = 0; jj < m_ColCount; ++jj)
                {
                    const double vx = (double)(SvdCell(v, jj, j));
                    const double vz = (double)(SvdCell(v, jj, next));
                    SvdCell(v, jj, j) = (float)(vx * cosValue + vz * sinValue);
                    SvdCell(v, jj, next) = (float)(vz * cosValue - vx * sinValue);
                }
                zd = SvdPythag(f, h);
                w[j] = (float)zd;
                if (zd != 0.0)
                {
                    zInv = 1.0 / zd;
                    cosValue = (float)((double)f * zInv);
                    sinValue = (float)(zInv * (double)h);
                }
                f = (float)((double)y * sinValue + (double)cosValue * gv);
                x = (float)((double)y * cosValue - (double)sinValue * gv);
                for (int jj = 0; jj < m_RowCount; ++jj)
                {
                    const double ay = (double)(SvdCell(a, jj, j));
                    const double az = (double)(SvdCell(a, jj, next));
                    SvdCell(a, jj, j) = (float)(ay * cosValue + az * sinValue);
                    SvdCell(a, jj, next) = (float)(az * cosValue - ay * sinValue);
                }
            }
            w[k] = x;
            rv1[l] = 0.0f;
            rv1[k] = f;
            its += 1;
            if (its > SVD_MAX_ITER)
                break;
        }
        k -= 1;
    }
    return 1;
}

// Helpers local to this file.
namespace
{
    const char* const g_FdumpFileMat =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Deformable2\\Mat.h";

    void SvdScaleColumns(const SvdMatrix* v, const float* w, SvdMatrix* out)
    {
        out->m_RowCount = v->m_RowCount;
        out->m_ColCount = v->m_ColCount;
        const int rows = v->m_RowCount;
        const int cols = v->m_ColCount;
        for (int row = 0; row < rows; ++row)
        {
            for (int col = 0; col < cols; ++col)
                out->m_Cell[row][col] = w[col] * v->m_Cell[row][col];
        }
    }

    void SvdMulABt(const SvdMatrix* left, const SvdMatrix* right, SvdMatrix* out)
    {
        out->m_RowCount = left->m_RowCount;
        out->m_ColCount = right->m_RowCount;
        const int rows = left->m_RowCount;
        // Retail quirk: Out.n = Right.m, but the loop bound is Right.n (+0x244).
        const int outCols = right->m_ColCount;
        const int inner = left->m_ColCount;
        // The cell is accumulated in place, so each step rounds to float once (the product never
        // does on its own).
        for (int row = 0; row < rows; ++row)
        {
            for (int col = 0; col < outCols; ++col)
            {
                float sum = 0.0f;
                for (int k = 0; k < inner; ++k)
                    sum = (float)((double)right->m_Cell[col][k] *
                                                 (double)left->m_Cell[row][k] +
                                             (double)sum);
                out->m_Cell[row][col] = sum;
            }
        }
    }
} // namespace

// FUN_065fadb0 (thiscall on the source matrix: Out).
void SvdMatrix::PseudoInverse(SvdMatrix* out)
{
    out->m_RowCount = m_ColCount;
    out->m_ColCount = m_RowCount;
    const int n = m_ColCount;
    float w[12];
    int index = 0;
    while (index < n)
    {
        w[index] = 0.0f;
        index += 1;
    }
    SvdMatrix v;
    v.m_RowCount = m_ColCount;
    v.m_ColCount = m_ColCount;
    SvdMatrix work = *this;

    if (SvdCmp(&work.m_Cell[0][0], w, &v.m_Cell[0][0]) == 0)
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_FdumpFileMat, 0x2E8,
              "svdcmp: didnt approach a finite soln.");

    index = 0;
    while (index < n)
    {
        if ((double)w[index] < 1.0e-6)
            w[index] = 0.0f;
        else
            w[index] = (float)(1.0 / (double)w[index]);
        index += 1;
    }

    SvdMatrix scaled;
    scaled.m_RowCount = v.m_RowCount;
    scaled.m_ColCount = v.m_ColCount;
    SvdScaleColumns(&v, w, &scaled);
    SvdMulABt(&scaled, &work, out);
}

// Constants local to this file.
namespace
{
    // .data:066029e8: the __FILE__ FUN_065fb030 pushes at line 0x15.
    const char* const g_FdumpFileDeformIk =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Deformable2\\deformIK.cpp";
} // namespace

// FUN_065fb030 (thiscall on the event: JointCount).
bool CIkEvent::SetJointCount(unsigned int jointCount)
{
    if (jointCount > (unsigned int)IK_MAX_JOINTS)
    {
        char message[0x2000];
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_FdumpFileDeformIk, 0x15,
              FormatFdumpText(message, "too many joints specified for ik event. %d / %d",
                                  (int)jointCount, IK_MAX_JOINTS));
        return false;
    }
    this->m_JointCount = (int)jointCount;
    return true;
}

// Helpers local to this file.
namespace
{
    // FUN_065fb090: count of yaw/pitch/roll outside [min,max] on Relative.
    int IkEulerOutOfRange(const EngineJointBlock* bone, float yaw, float pitch, float roll)
    {
        int count = 0;
        if (yaw < bone->yawMin || bone->yawMax < yaw)
            count += 1;
        if (pitch < bone->pitchMin || bone->pitchMax < pitch)
            count += 1;
        if (roll < bone->rollMin || bone->rollMax < roll)
            count += 1;
        return count;
    }

    void IkCopy3(Vector* dest, const Vector* src)
    {
        *dest = *src;
    }

    // FUN_065fb100 (Out, Dir, Parent 3x3, flags byte).
    void IkLookAt(Matrix* out, const Vector* dir, const Matrix* parent, unsigned char flags)
    {
        Vector col0 = {0.0f, 0.0f, 0.0f};
        Vector col1 = {0.0f, 0.0f, 0.0f};
        Vector col2 = {0.0f, 0.0f, 0.0f};
        if ((flags & IK_AIM_AXIS_X) != 0)
        {
            IkCopy3(&col0, dir);
            const double p2 = (double)parent->e[0][2];
            const double p5 = (double)parent->e[1][2];
            const double p8 = (double)parent->e[2][2];
            col2.x = (float)((double)col0.z * p5 - (double)col0.y * p8);
            col2.y = (float)(p8 * (double)col0.x - (double)col0.z * p2);
            col2.z = (float)((double)col0.y * p2 - p5 * (double)col0.x);
            const double y0 = (double)col2.x;
            const double y1 = (double)col2.y;
            const double y2 = (double)col2.z;
            const double inv = 1.0 / std::sqrt(y2 * y2 + y1 * y1 + y0 * y0);
            col1 = {(float)(y0 * inv), (float)(y1 * inv), (float)(y2 * inv)};
            IkCross3(&col2, &col0, &col1);
        }
        else if ((flags & IK_AIM_AXIS_Y) != 0)
        {
            IkCopy3(&col1, dir);
            Vector temp = {parent->e[0][0], parent->e[1][0], parent->e[2][0]};
            IkCross3(&col2, &temp, &col1);
            const double inv = 1.0 / IkLen3(&col2);
            col2.x = (float)((double)col2.x * inv);
            col2.y = (float)((double)col2.y * inv);
            col2.z = (float)((double)col2.z * inv);
            IkCross3(&col0, &col1, &col2);
        }
        else if ((flags & IK_AIM_AXIS_Z) != 0)
        {
            IkCopy3(&col2, dir);
            col1 = {parent->e[0][1], parent->e[1][1], parent->e[2][1]};
            IkCross3(&col0, &col1, &col2);
            const double inv = 1.0 / IkLen3(&col0);
            col0.x = (float)((double)col0.x * inv);
            col0.y = (float)((double)col0.y * inv);
            col0.z = (float)((double)col0.z * inv);
            IkCross3(&col1, &col2, &col0);
        }
        IkColsToMat(out, &col0, &col1, &col2);
    }

    // FUN_065fb480 (ECX = vec): returned in ST0 as a double, never rounded to float.
    double IkLen3(const Vector* vec)
    {
        const double x = (double)vec->x;
        const double y = (double)vec->y;
        const double z = (double)vec->z;
        return std::sqrt(x * x + y * y + z * z);
    }

    // FUN_065fb4b0: each component is a difference of two double products, stored once as float.
    void IkCross3(Vector* dest, const Vector* left, const Vector* right)
    {
        const double z = (double)left->x * right->y - (double)left->y * right->x;
        const double y = (double)left->z * right->x - (double)right->z * left->x;
        const double x = (double)left->y * right->z - (double)left->z * right->y;
        *dest = {(float)x, (float)y, (float)z};
    }

    // FUN_065fb4f0: columns → 3×3.
    void IkColsToMat(Matrix* out, const Vector* col0, const Vector* col1, const Vector* col2)
    {
        out->e[0][0] = col0->x;
        out->e[1][0] = col0->y;
        out->e[2][0] = col0->z;
        out->e[0][1] = col1->x;
        out->e[1][1] = col1->y;
        out->e[2][1] = col1->z;
        out->e[0][2] = col2->x;
        out->e[1][2] = col2->y;
        out->e[2][2] = col2->z;
    }

    void IkCopy4(Quaternion* dest, const Quaternion* src)
    {
        *dest = *src;
    }

    void IkCopy9(Matrix* dest, const Matrix* src)
    {
        float* const destFloats = &dest->e[0][0];
        const float* const srcFloats = &src->e[0][0];
        int index = 0;
        while (index < 9)
        {
            destFloats[index] = srcFloats[index];
            index += 1;
        }
    }
} // namespace

// The single-joint body LAB_065fb540 inlines; Bone is the IEngine +0xC4 result.
void CIkEvent::SolveSingleJoint(IkApplyGate* gate, const EngineJointBlock* bone)
{
    const InstanceIndex joint = gate->joint;
    const Matrix* parentRot = g_Engine->GetInstanceOrientation(g_Engine->GetInstanceParent(joint));
    Matrix local;
    IkCopy9(&local, parentRot);
    Matrix trans;
    if ((m_AimFlags & IK_AIM_ORIENTATION_TARGET) != 0)
    {
        trans.e[0][0] = local.e[0][0];
        trans.e[0][1] = local.e[1][0];
        trans.e[0][2] = local.e[2][0];
        trans.e[1][0] = local.e[0][1];
        trans.e[1][1] = local.e[1][1];
        trans.e[1][2] = local.e[2][1];
        trans.e[2][0] = local.e[0][2];
        trans.e[2][1] = local.e[1][2];
        trans.e[2][2] = local.e[2][2];
        AcquireMathEngine()->MulMatrix(local,
                                       trans,
                                       *m_TargetB);
    }
    else
    {
        const Vector* pos = g_Engine->GetInstancePosition(joint);
        Vector p;
        IkCopy3(&p, pos);
        const Vector* target = m_TargetA;
        Vector diff;
        const Vector* src = target;
        if ((m_AimFlags & IK_AIM_TARGET_IS_POINT) != 0)
        {
            diff.x = (float)((double)target->x - (double)p.x);
            diff.y = (float)((double)target->y - (double)p.y);
            diff.z = (float)((double)target->z - (double)p.z);
            src = &diff;
        }
        Vector dir;
        IkCopy3(&dir, src);
        const double x = (double)dir.x;
        const double y = (double)dir.y;
        const double z = (double)dir.z;
        const double inv = 1.0 / std::sqrt(y * y + z * z + x * x);
        dir = {(float)(x * inv), (float)(y * inv), (float)(z * inv)};
        Matrix look;
        IkLookAt(&look, &dir, &local, (unsigned char)m_AimFlags);
        trans.e[0][0] = local.e[0][0];
        trans.e[0][1] = local.e[1][0];
        trans.e[0][2] = local.e[2][0];
        trans.e[1][0] = local.e[0][1];
        trans.e[1][1] = local.e[1][1];
        trans.e[1][2] = local.e[2][1];
        trans.e[2][0] = local.e[0][2];
        trans.e[2][1] = local.e[1][2];
        trans.e[2][2] = local.e[2][2];
        AcquireMathEngine()->MulMatrix(local,
                                       trans,
                                       look);
    }
    Matrix result;
    IkCopy9(&result, &local);
    if ((m_AimFlags & IK_AIM_NO_CLAMP) == 0)
    {
        Matrix clamp;
        const Matrix* clamped = IkEulerClamp(&clamp, bone, &result);
        IkCopy9(&result, clamped);
    }
    Quaternion q;
    AcquireMathEngine()->MatrixToQuaternion(q,
                                            result); // +0x50
    IkCopy4(m_Quats, &q);
}

// LAB_065fb540, the IK event's only table slot (06601340): EngBase's FUN_0661b420 calls it on
// the channel owner with (sampled value, channel key, bind descriptor, time).
// LAB_065fb540 (IK event vtable slot 0: OutQuat, MatchId, Gate, Time).
int DACOM_API CIkEvent::Apply(float* outQuat, unsigned long channelKey, void* bindDesc, float time)
{
    int matchID = (int)channelKey;
    IkApplyGate* gate = static_cast<IkApplyGate*>(bindDesc);
    (void)time;
    if ((m_StateFlags & IK_STATE_STOPPED) != 0)
    {
        for (int index = 0; index < m_JointCount; ++index)
        {
            if ((int)m_Channels[index] != matchID)
                continue;

            g_Engine->GetJointParams(
                m_JointIDs[index], 0,
                outQuat);
            return 1;
        }
        return 1;
    }

    const int oldTick = m_ApplyTick;
    m_ApplyTick = oldTick + 1;
    if (oldTick == 0 && gate->skipFlag == 0)
    {
        const EngineJointBlock* bone = g_Engine->GetInstanceRelative(gate->joint);
        if (m_JointCount == 1)
            SolveSingleJoint(gate, bone);
        else if ((m_StateFlags & IK_STATE_SPHERE_AXIS) != 0)
            SolveDlsAlt();
        else
            SolveDls();
    }

    if (m_ApplyTick == m_JointCount)
        m_ApplyTick = 0;

    for (int index = 0; index < m_JointCount; ++index)
    {
        if ((int)m_Channels[index] == matchID)
        {
            IkCopy4(reinterpret_cast<Quaternion*>(outQuat), &m_Quats[index]);
            return 0;
        }
    }
    return 0;
}

// Helpers local to this file.
namespace
{
    // FUN_065fb900 (Out9, Bone, Mat9). Returns Out9.
    Matrix* IkEulerClamp(Matrix* out, const EngineJointBlock* bone, const Matrix* mat)
    {
        float yaw = 0.0f;
        float pitch = 0.0f;
        float roll = 0.0f;
        IkEulerExtract(&yaw, &pitch, &roll, mat, false);
        const int score = IkEulerOutOfRange(bone, yaw, pitch, roll);
        if (score != 0)
        {
            float altYaw = 0.0f;
            float altPitch = 0.0f;
            float altRoll = 0.0f;
            IkEulerExtract(&altYaw, &altPitch, &altRoll, mat, true);
            if (!(IkEulerOutOfRange(bone, altYaw, altPitch, altRoll) > score))
            {
                yaw = altYaw;
                pitch = altPitch;
                roll = altRoll;
            }
        }

        bool changed = false;
        if (yaw < bone->yawMin)
        {
            yaw = bone->yawMin;
            changed = true;
        }
        if (yaw > bone->yawMax)
        {
            yaw = bone->yawMax;
            changed = true;
        }
        if (pitch < bone->pitchMin)
        {
            pitch = bone->pitchMin;
            changed = true;
        }
        if (pitch > bone->pitchMax)
        {
            pitch = bone->pitchMax;
            changed = true;
        }
        if (roll < bone->rollMin)
        {
            roll = bone->rollMin;
            changed = true;
        }
        if (roll > bone->rollMax)
        {
            roll = bone->rollMax;
            changed = true;
        }

        Matrix local;
        if (!changed)
            IkCopy9(&local, mat);
        else
            IkEulerRebuild(&local, yaw, pitch, roll);
        IkCopy9(out, &local);
        return out;
    }

    // DAT_066013a8: the float 0x36000000 = 2^-19, written out exactly.
    const float IK_GIMBAL_EPS = 1.9073486328125e-06f;

    // FUN_065fbb90 (OutYaw, OutPitch, OutRoll, Mat9, bAlt byte).
    void IkEulerExtract(float* outYaw, float* outPitch, float* outRoll, const Matrix* mat,
                        bool alt)
    {
        const double m0 = (double)mat->e[0][0];
        const double m3 = (double)mat->e[1][0];
        const double m6 = (double)mat->e[2][0];
        const double hyp = std::sqrt(m0 * m0 + m3 * m3);
        if (!(hyp > (double)IK_GIMBAL_EPS))
        {
            if (alt)
            {
                *outYaw = (float)(std::atan2((double)mat->e[1][2], -(double)mat->e[1][1]));
                *outPitch = (float)(std::atan2(m6, -hyp));
            }
            else
            {
                *outYaw = (float)(std::atan2(-(double)mat->e[1][2], (double)mat->e[1][1]));
                *outPitch = (float)(std::atan2(-m6, hyp));
            }
            *outRoll = 0.0f;
            return;
        }
        if (alt)
        {
            *outYaw = (float)(std::atan2((double)mat->e[2][1], -(double)mat->e[2][2]));
            *outPitch = (float)(std::atan2(-m6, -hyp));
            *outRoll = (float)(std::atan2(m3, -m0));
            return;
        }
        *outYaw = (float)(std::atan2((double)mat->e[2][1], (double)mat->e[2][2]));
        *outPitch = (float)(std::atan2(-m6, hyp));
        *outRoll = (float)(std::atan2(m3, m0));
    }

    // DAT_066013b0: the double widening of 1e-5f (bytes 00000080b5f8e43e).
    const double IK_LOG_EPS = (double)1.0e-5f;

    // FUN_065fbc90 (Out3, Quat wxyz): quat -> log axis (acos / sin).
    void IkQuatLogVec(Vector* out, const Quaternion* quat)
    {
        const double w = (double)quat->w;
        if (std::fabs(1.0 - w) < IK_LOG_EPS)
        {
            *out = {0.0f, 0.0f, 0.0f};
            return;
        }
        const double scale = std::acos(w) / std::sqrt(1.0 - w * w);
        out->x = (float)(scale * (double)quat->x);
        out->y = (float)(scale * (double)quat->y);
        out->z = (float)(scale * (double)quat->z);
    }

    // DAT_06601348: the double 1e-5 (bytes f168e388b5f8e43e).
    const double IK_EXP_EPS = 1.0e-5;

    // FUN_065fbd30 (Out4 wxyz, Axis).
    void IkQuatExp(Quaternion* out, const Vector* axis)
    {
        const double len = IkLen3(axis);
        if (!(len > IK_EXP_EPS))
        {
            *out = {1.0f, 0.0f, 0.0f, 0.0f};
            return;
        }
        const float w = (float)(std::cos(len));
        const double scale = std::sin(len) / len;
        out->w = w;
        out->x = (float)(scale * (double)axis->x);
        out->y = (float)(scale * (double)axis->y);
        out->z = (float)(scale * (double)axis->z);
    }

    // FUN_065fbdf0 (Out3, A, B -- wxyz).
    void IkQuatLog(Vector* out, const Quaternion* quatA, const Quaternion* quatB)
    {
        const double dot = (double)quatA->z * quatB->z +
                           (double)quatA->y * quatB->y +
                           (double)quatA->x * quatB->x +
                           (double)quatA->w * quatB->w;
        Quaternion useB;
        if (!(dot >= 0.0))
        {
            useB.w = -quatB->w;
            useB.x = -quatB->x;
            useB.y = -quatB->y;
            useB.z = -quatB->z;
        }
        else
        {
            IkCopy4(&useB, quatB);
        }
        Quaternion conjA;
        conjA.w = quatA->w;
        conjA.x = -quatA->x;
        conjA.y = -quatA->y;
        conjA.z = -quatA->z;
        Quaternion prod;
        AcquireMathEngine()->MulQuat(prod,
                                     useB,
                                     conjA); // +0x18
        Vector log3;
        IkQuatLogVec(&log3, &prod);
        out->x = log3.x + log3.x;
        out->y = log3.y + log3.y;
        out->z = log3.z + log3.z;
    }
} // namespace


// FUN_065fbf40; vtable 06601340.
CIkEvent::~CIkEvent()
{
    int index = 0;
    while (index < m_JointCount)
    {
        g_Channel->Destroy(
            (unsigned long)((ptrdiff_t)m_Channels[index]));
        index += 1;
    }
    m_JointCount = 0;
    delete[] (unsigned char*)m_JointIDs;
    m_JointIDs = nullptr;
    delete[] (unsigned char*)m_Channels;
    m_Channels = nullptr;
    delete[] (unsigned char*)m_Quats;
    m_Quats = nullptr;
    delete[] (unsigned char*)m_BindMats;
    m_BindMats = nullptr;
    delete[] m_LockBytes;
    m_LockBytes = nullptr;
}

// Helpers local to this file.
namespace
{
    // The Jacobian's cells as the listing addresses them: flat, 12 per row, from Cell[0][0].
    float* IkDlsCells(IkDlsJacobian* block)
    {
        return (float*)block + 9;
    }

    // An unlocked joint's position rows: the skew matrix of the joint's lever arm (X, Y, Z) in columns Col..Col+2 of rows 0..2.
    void IkDlsWriteSkew(float* cells, int col, float axisX, float axisY, float axisZ)
    {
        cells[col] = 0.0f;
        cells[col + 1] = axisZ;
        cells[col + 2] = -axisY;
        cells[col + 12] = -axisZ;
        cells[col + 13] = 0.0f;
        cells[col + 14] = axisX;
        cells[col + 24] = axisY;
        cells[col + 25] = -axisX;
        cells[col + 26] = 0.0f;
    }

    // A locked joint's position rows: its skew terms are ADDED into the previous three columns (the
    // joint moves with the last unlocked one). Each add rounds to float once. No test of Col.
    void IkDlsAddSkew(float* cells, int col, float axisX, float axisY, float axisZ)
    {
        cells[col - 2] = axisZ + cells[col - 2];
        cells[col - 1] = cells[col - 1] - axisY;
        cells[col + 9] = cells[col + 9] - axisZ;
        cells[col + 11] = axisX + cells[col + 11];
        cells[col + 21] = axisY + cells[col + 21];
        cells[col + 22] = cells[col + 22] - axisX;
    }

    // An unlocked joint's orientation rows: identity in the 3x3
    // block at row posDim, column Col (First = Col + 12 * posDim).
    void IkDlsWriteIdentity(float* cells, int first)
    {
        cells[first] = 1.0f;
        cells[first + 1] = 0.0f;
        cells[first + 2] = 0.0f;
        cells[first + 12] = 0.0f;
        cells[first + 13] = 1.0f;
        cells[first + 14] = 0.0f;
        cells[first + 24] = 0.0f;
        cells[first + 25] = 0.0f;
        cells[first + 26] = 1.0f;
    }

    void IkMathMatrixToQuat(Quaternion* out, const Matrix* mat)
    {
        AcquireMathEngine()->MatrixToQuaternion(*out,
                                                *mat); // +0x50
    }

    // The write-back: for each unlocked joint among the first JointIters, the local rotation
    // transpose(NewRot[i]) x NewRot[i + 1] goes to Quats[i].
    void IkDlsWriteQuats(CIkEvent* event, int jointIters)
    {
        int joint = 0;
        while (joint < jointIters)
        {
            if (event->m_LockBytes[joint] == 0)
            {
                const Matrix* parent = &g_IkNewRot[joint];
                Matrix parentT;
                parentT.e[0][0] = parent->e[0][0];
                parentT.e[0][1] = parent->e[1][0];
                parentT.e[0][2] = parent->e[2][0];
                parentT.e[1][0] = parent->e[0][1];
                parentT.e[1][1] = parent->e[1][1];
                parentT.e[1][2] = parent->e[2][1];
                parentT.e[2][0] = parent->e[0][2];
                parentT.e[2][1] = parent->e[1][2];
                parentT.e[2][2] = parent->e[2][2];
                Matrix product;
                IkMathMulMatrix(&product, &parentT, &g_IkNewRot[joint + 1]);
                Matrix local;
                IkCopy9(&local, &product);
                Quaternion q;
                IkMathMatrixToQuat(&q, &local);
                IkCopy4(&event->m_Quats[joint], &q);
            }
            joint += 1;
        }
    }

    // The entry reads of the chain's start: IEngine +0x90 (position) and +0x98 (orientation).
    void IkDlsReadStart(CIkEvent* event)
    {
        const Vector* startPos = g_Engine->GetInstancePosition(event->m_StartJoint);
        IkCopy3(&g_IkNewPos[0], startPos);
        IkCopy3(&g_IkCurPos[0], startPos);
        IkCopy9(&g_IkNewRot[0], g_Engine->GetInstanceOrientation(event->m_StartJoint));
        IkCopy9(&g_IkCurRot[0], &g_IkNewRot[0]);
    }

    // Whether the chain end's orientation is off target.
    bool IkDlsOriOff(const IkDlsFrame* frame)
    {
        Quaternion curQ;
        IkMathMatrixToQuat(&curQ, &g_IkCurRot[frame->endIndex]);
        Vector log3;
        IkQuatLog(&log3, &curQ, &frame->targetQ);
        const double x = (double)log3.x;
        const double y = (double)log3.y;
        const double z = (double)log3.z;
        return std::sqrt((y * y + z * z) + x * x) > 0.01;
    }

    void SvdMulAB(const SvdMatrix* left, const SvdMatrix* right, SvdMatrix* out)
    {
        out->m_RowCount = left->m_RowCount;
        out->m_ColCount = right->m_ColCount;
        const int rows = left->m_RowCount;
        const int cols = right->m_ColCount;
        const int inner = left->m_ColCount;
        for (int row = 0; row < rows; ++row)
        {
            for (int col = 0; col < cols; ++col)
            {
                // Each step rounds to float once.
                float sum = 0.0f;
                for (int k = 0; k < inner; ++k)
                    sum = (float)((double)left->m_Cell[row][k] *
                                                 (double)right->m_Cell[k][col] +
                                             (double)sum);
                out->m_Cell[row][col] = sum;
            }
        }
    }

    void SvdMulVec(const SvdMatrix* left, const float* vec, float* out)
    {
        const int rows = left->m_RowCount;
        const int cols = left->m_ColCount;
        // Retail stores the integer m bits, not float(m).
        *(int*)(out + 12) = rows;
        for (int row = 0; row < rows; ++row)
        {
            // Each step rounds to float once.
            float sum = 0.0f;
            for (int col = 0; col < cols; ++col)
                sum = (float)((double)vec[col] *
                                             (double)left->m_Cell[row][col] +
                                         (double)sum);
            out[row] = sum;
        }
    }

    // The damping: Lam2 = float(Damping * Damping); every diagonal cell of JtJ becomes
    // float(Lam2 + cell).
    void IkDlsDamp(SvdMatrix* jtJ, float damp)
    {
        const float lam2 = (float)((double)damp * (double)damp);
        int row = 0;
        while (row < jtJ->m_RowCount)
        {
            int col = 0;
            while (col < jtJ->m_ColCount)
            {
                if (row == col)
                    jtJ->m_Cell[row][col] = (float)((double)lam2 +
                                                             (double)jtJ->m_Cell[row][col]);
                col += 1;
            }
            row += 1;
        }
    }

    // The rest pull, run when m_AimFlags bit 7 is clear.
    void IkDlsFillRestPull(CIkEvent* event, int jointIters, Matrix* rest9, float* pull)
    {
        float* cursor = pull + 1;
        int joint = 0;
        while (joint < jointIters)
        {
            if (event->m_LockBytes[joint] == 0)
            {
                Matrix product;
                IkMathMulMatrix(&product, &g_IkCurRot[joint], &event->m_BindMats[joint]);
                IkCopy9(rest9, &product);
                Quaternion curQ;
                IkMathMatrixToQuat(&curQ, &g_IkCurRot[joint + 1]);
                Quaternion restQ;
                IkMathMatrixToQuat(&restQ, rest9);
                Vector log3;
                IkQuatLog(&log3, &curQ, &restQ);
                cursor[-1] = log3.x;
                cursor[0] = log3.y;
                cursor[1] = log3.z;
                cursor += 3;
            }
            joint += 1;
        }
    }

    void IkMathTransform(Vector* out, const Matrix* mat, const Vector* vec)
    {
        AcquireMathEngine()->TransformMatrix(*out,
                                             *mat,
                                             *vec); // +0x2C
    }

    // The trial step over the first JointIters joints.
    void IkDlsStepJoints(CIkEvent* event, int jointIters, const float* delta, Vector* held3)
    {
        const float* cursor = delta + 2;
        int joint = 0;
        while (joint < jointIters)
        {
            const EngineJointBlock* bone = g_Engine->GetInstanceRelative(event->m_JointIDs[joint]);
            if (event->m_LockBytes[joint] == 0)
            {
                *held3 = {cursor[-2], cursor[-1], cursor[0]};
                cursor += 3;
            }
            Vector axis;
            axis.x = (float)((double)held3->x * 0.5);
            axis.y = (float)((double)held3->y * 0.5);
            axis.z = (float)((double)held3->z * 0.5);
            Quaternion stepQ;
            IkQuatExp(&stepQ, &axis);
            Matrix stepM;
            IkMathQuatToMatrix(&stepM, &stepQ);
            Matrix rotated;
            IkMathMulMatrix(&rotated, &stepM, &g_IkCurRot[joint + 1]);
            IkCopy9(&g_IkNewRot[joint + 1], &rotated);
            Vector arm;
            IkMathTransform(&arm, &g_IkNewRot[joint], &bone->parentPos);
            g_IkNewPos[joint + 1].x = (float)((double)arm.x +
                                                          (double)g_IkNewPos[joint].x);
            g_IkNewPos[joint + 1].y = (float)((double)arm.y +
                                                          (double)g_IkNewPos[joint].y);
            g_IkNewPos[joint + 1].z = (float)((double)arm.z +
                                                          (double)g_IkNewPos[joint].z);
            joint += 1;
        }
    }

    // The squared residual, the difference and its square in double (0.0 is DAT_06601318).
    double IkDlsResidual(const IkVec* error, const IkVec* achieved, int taskDim)
    {
        double sum = 0.0;
        int index = 0;
        while (index < taskDim)
        {
            const double diff = (double)error->cell[index] -
                                (double)achieved->cell[index];
            sum = sum + diff * diff;
            index += 1;
        }
        return sum;
    }

    // One round after the Jacobian is built; returns whether to run another.
    bool IkDlsRound(IkDlsFrame* frame, CIkEvent* event)
    {
        frame->block.j.Transpose(&frame->jt);
        SvdMulAB(&frame->jt, &frame->block.j, &frame->jtJ);
        IkDlsDamp(&frame->jtJ, event->m_Damping);
        frame->pinv.m_RowCount = frame->jtJ.m_ColCount;
        frame->pinv.m_ColCount = frame->jtJ.m_RowCount;
        frame->jtJ.PseudoInverse(&frame->pinv);

        const bool pull = ((event->m_AimFlags >> 7) & 1) == 0;
        frame->pull.count = frame->dof;
        if (pull)
            IkDlsFillRestPull(event, frame->jointIters, &frame->block.rest9, frame->pull.cell);

        float step = 2.0f;
        float prevErr = FLT_MAX;
        float errDelta = 0.0f;
        for (;;)
        {
            step = (float)((double)step * 0.5);
            const Vector* const end = &g_IkCurPos[frame->endIndex];
            Vector diff;
            diff.x = (float)((double)frame->targetPos.x - (double)end->x);
            diff.y = (float)((double)frame->targetPos.y - (double)end->y);
            diff.z = (float)((double)frame->targetPos.z - (double)end->z);
            const int divisor = frame->counter >= 1 ? frame->counter : frame->counterFloor;
            const double scale = 1.0 / (double)divisor;
            frame->counter -= 1;
            frame->error.count = frame->taskDim;
            const float scaledX = (float)((double)diff.x * scale);
            const float scaledY = (float)((double)diff.y * scale);
            const double scaledZ = scale * (double)diff.z;
            if (frame->pos)
            {
                frame->error.cell[0] = scaledX;
                frame->error.cell[1] = scaledY;
                frame->error.cell[2] = (float)scaledZ;
            }
            if (frame->ori)
            {
                Quaternion curQ;
                IkMathMatrixToQuat(&curQ, &g_IkCurRot[frame->endIndex]);
                Vector log3;
                IkQuatLog(&log3, &curQ, &frame->targetQ);
                frame->error.cell[frame->posDim] = log3.x;
                frame->error.cell[frame->posDim + 1] = log3.y;
                frame->error.cell[frame->posDim + 2] = log3.z;
            }

            frame->jtE.count = frame->error.count;
            SvdMulVec(&frame->jt, frame->error.cell, frame->jtE.cell);
            if (pull)
            {
                const float gain = (float)((double)event->m_Damping * 0.25);
                int index = 0;
                while (index < frame->jtE.count)
                {
                    frame->jtE.cell[index] = (float)(
                        (double)gain * (double)(frame->pull.cell[index]) +
                        (double)(frame->jtE.cell[index]));
                    index += 1;
                }
            }
            SvdMulVec(&frame->pinv, frame->jtE.cell, frame->delta.cell);

            Vector oldEnd;
            IkCopy3(&oldEnd, end);
            IkDlsStepJoints(event, frame->jointIters, frame->delta.cell, &frame->held3);
            if (frame->pos)
            {
                const Vector* const newEnd = &g_IkNewPos[frame->endIndex];
                frame->achieved.cell[0] = (float)((double)newEnd->x - (double)oldEnd.x);
                frame->achieved.cell[1] = (float)((double)newEnd->y - (double)oldEnd.y);
                frame->achieved.cell[2] = (float)((double)newEnd->z - (double)oldEnd.z);
            }
            if (frame->ori)
            {
                Quaternion newQ;
                IkMathMatrixToQuat(&newQ, &g_IkNewRot[frame->endIndex]);
                Vector log3;
                IkQuatLog(&log3, &newQ, &frame->targetQ);
                frame->achieved.cell[frame->posDim] = log3.x;
                frame->achieved.cell[frame->posDim + 1] = log3.y;
                frame->achieved.cell[frame->posDim + 2] = log3.z;
            }

            const double sum = IkDlsResidual(&frame->error, &frame->achieved, frame->taskDim);
            errDelta = (float)(sum - (double)prevErr);
            prevErr = (float)sum;
            if (!(sum > 0.01))
                break;
            if (!((double)errDelta < -1.0e-5))
                break;
        }

        frame->accum = (float)((double)step * (double)frame->alpha +
                                          (double)frame->accum);
        const double remain = 1.0 - (double)frame->accum;
        const float remainF = (float)remain;
        if (remain < (double)frame->alpha)
            frame->alpha = remainF;
        if (std::fabs((double)frame->accum - 1.0) <= 0.01)
            return false;
        return !(errDelta >= 0.0f);
    }
} // namespace

// FUN_065fc000 (thiscall on the event): LAB_065fb540 calls it for a chain of two or more joints
// when StateFlags bit 1 is clear.
void CIkEvent::SolveDls()
{
    IkDlsFrame frame;
    const unsigned long flags = m_AimFlags;
    frame.pos = ((flags >> 5) & 1) != 0;
    frame.ori = ((flags >> 6) & 1) != 0;
    const int count = m_JointCount;
    frame.dof = (frame.ori ? count : count - 1) * 3;
    frame.posDim = frame.pos ? 3 : 0;
    frame.taskDim = frame.posDim + (frame.ori ? 3 : 0);
    if (frame.ori)
        frame.dof += m_LockCount * -3;
    else if (frame.pos)
    {
        int locked = m_LockCount;
        if (locked > 0 && m_LockBytes[count - 1] != 0)
            locked -= 1;
        frame.dof += locked * -3;
    }

    IkDlsReadStart(this);
    int joint = 0;
    while (joint < m_JointCount)
    {
        g_Engine->GetJointParams(m_JointIDs[joint], 0, &m_Quats[joint].w);
        g_Engine->GetInstanceRelative(m_JointIDs[joint]);
        IkCopy3(&g_IkCurPos[joint + 1],
                g_Engine->GetInstancePosition(m_JointIDs[joint]));
        IkCopy9(&g_IkCurRot[joint + 1],
                g_Engine->GetInstanceOrientation(m_JointIDs[joint]));
        joint += 1;
    }

    frame.endIndex = m_JointCount;
    if (frame.pos)
        IkCopy3(&frame.targetPos, m_TargetA);
    if (frame.ori)
        IkCopy9(&frame.targetMat, m_TargetB);
    bool need = false;
    if (frame.pos)
    {
        const Vector* const end = &g_IkCurPos[frame.endIndex];
        const double dx = (double)frame.targetPos.x - (double)end->x;
        const double dy = (double)frame.targetPos.y - (double)end->y;
        const double dz = (double)frame.targetPos.z - (double)end->z;
        need = std::sqrt((dz * dz + dy * dy) + dx * dx) > 0.001;
    }
    IkMathMatrixToQuat(&frame.targetQ, &frame.targetMat);
    if (!need)
    {
        if (!frame.ori)
            return;
        if (!IkDlsOriOff(&frame))
            return;
    }

    IkDlsSetup(&frame);
    frame.jointIters = frame.ori ? m_JointCount : m_JointCount - 1;
    do
    {
        float* const cells = IkDlsCells(&frame.block);
        int limit = m_JointCount;
        if (frame.ori)
            limit += 1;
        int col = 0;
        int link = 1;
        while (link < limit)
        {
            if (frame.pos)
            {
                Vector arm;
                if (link == m_JointCount)
                {
                    arm = {0.0f, 0.0f, 0.0f};
                }
                else
                {
                    const EngineJointBlock* bone = g_Engine->GetInstanceRelative(m_JointIDs[link]);
                    IkMathTransform(&arm, &g_IkCurRot[link], &bone->parentPos);
                }
                if (m_LockBytes[link - 1] != 0)
                    IkDlsAddSkew(cells, col, arm.x, arm.y, arm.z);
                else
                    IkDlsWriteSkew(cells, col, arm.x, arm.y, arm.z);
            }
            if (frame.ori && m_LockBytes[link - 1] == 0)
                IkDlsWriteIdentity(cells, col + 12 * frame.posDim);
            if (m_LockBytes[link - 1] == 0)
                col += 3;
            link += 1;
        }
    } while (IkDlsRound(&frame, this));
    IkDlsWriteQuats(this, frame.jointIters);
}

// FUN_065fce60 (thiscall on the event): LAB_065fb540 calls it for a chain of two or more joints
// when StateFlags bit 1 is set.
void CIkEvent::SolveDlsAlt()
{
    IkDlsFrame frame;
    const unsigned long flags = m_AimFlags;
    frame.pos = ((flags >> 5) & 1) != 0;
    frame.ori = ((flags >> 6) & 1) != 0;
    frame.dof = m_JointCount * 3;
    frame.posDim = frame.pos ? 3 : 0;
    frame.taskDim = frame.posDim + (frame.ori ? 3 : 0);
    if (frame.ori)
        frame.dof += m_LockCount * -3;
    else if (frame.pos)
        frame.dof += m_LockCount * -3;

    IkDlsReadStart(this);
    int joint = 0;
    while (joint < m_JointCount)
    {
        g_Engine->GetJointParams(m_JointIDs[joint], 0, &m_Quats[joint].w);
        IkCopy3(&g_IkCurPos[joint + 1],
                g_Engine->GetInstancePosition(m_JointIDs[joint]));
        IkCopy9(&g_IkCurRot[joint + 1],
                g_Engine->GetInstanceOrientation(m_JointIDs[joint]));
        joint += 1;
    }

    frame.endIndex = m_JointCount;
    if (frame.pos)
        IkCopy3(&frame.targetPos, m_TargetA);
    if (frame.ori)
        IkCopy9(&frame.targetMat, m_TargetB);
    bool need = false;
    if (frame.pos)
    {
        const Vector* const end = &g_IkCurPos[frame.endIndex];
        const float fx = (float)((double)frame.targetPos.x - (double)end->x);
        const float fy = (float)((double)frame.targetPos.y - (double)end->y);
        const float fz = (float)((double)frame.targetPos.z - (double)end->z);
        const double x = (double)fx;
        const double y = (double)fy;
        const double z = (double)fz;
        need = std::sqrt((y * y + z * z) + x * x) > 0.001;
    }
    IkMathMatrixToQuat(&frame.targetQ, &frame.targetMat);
    if (!need)
    {
        if (!frame.ori)
            return;
        if (!IkDlsOriOff(&frame))
            return;
    }

    IkDlsSetup(&frame);
    frame.jointIters = m_JointCount;
    do
    {
        float* const cells = IkDlsCells(&frame.block);
        const int limit = m_JointCount + 1;
        int col = 0;
        int link = 1;
        while (link < limit)
        {
            if (frame.pos)
            {
                const EngineJointBlock* bone = g_Engine->GetInstanceRelative(m_JointIDs[link]);
                Vector arm;
                IkMathTransform(&arm, &g_IkCurRot[link], &bone->parentPos);
                if (m_LockBytes[link - 1] != 0)
                    IkDlsAddSkew(cells, col, arm.x, arm.y, arm.z);
                else
                    IkDlsWriteSkew(cells, col, arm.x, arm.y, arm.z);
            }
            if (frame.ori && m_LockBytes[link - 1] == 0)
                IkDlsWriteIdentity(cells, col + 12 * frame.posDim);
            if (m_LockBytes[link - 1] == 0)
                col += 3;
            link += 1;
        }
    } while (IkDlsRound(&frame, this));
    IkDlsWriteQuats(this, frame.jointIters);
}

// Helpers local to this file.
namespace
{
    // Float-array views of the math engine slots the IK solvers call (retail: DAT_066033a8, filled
    // by FUN_06600de0 on first use). They add no checks.
    void IkMathMulMatrix(Matrix* out, const Matrix* left, const Matrix* right)
    {
        AcquireMathEngine()->MulMatrix(*out,
                                       *left,
                                       *right); // +0x20
    }
} // namespace
