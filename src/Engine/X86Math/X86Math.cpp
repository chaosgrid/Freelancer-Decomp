// The 3DMathEngine component: matrix, transform, quaternion and vector operations behind
// CI3DMathEngine, with a fast reciprocal square root table.
//
// One object serves both CI3DMathEngine and the component factory (two vtables). Results follow
// retail's x87 arithmetic, so several functions use inline assembly. The ABI is
// src/include/X86Math/X86Math.h and Math3D.h; docs/re/x86math.md describes how callers obtain the engine.
//
// Retail: x86math.dll.

#include "X86Math/X86Math.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <new>

#include "DACOM/CallDacomStricmp.h"

// Types and helpers local to this file.
namespace
{
    const char g_ComponentName[] = "3DMathEngine";
    const char* g_ImplementationID = "x86";
    const float MIN_DET = 1e-8f;
    const unsigned int REGISTER_PRIORITY = 0x40000000;
    // LAB_06f71170 compares exactly 13 bytes (12 chars + NUL), not CRT strcmp.
    const unsigned int COMPONENT_NAME_BYTES = 13;
    static_assert(sizeof(g_ComponentName) == COMPONENT_NAME_BYTES, "CMPSB ECX=0xD");

    // DAT_06f74030..06f7442f: 0x400 bytes (06f74430 is a separate guard byte). Readers index
    // with (bits >> 14) & 0x3FF.
    unsigned char g_InvSqrtTable[0x400];

    // The table is BSS in retail; FUN_06f71010 (from DllMain) fills all 0x400 entries via
    // FSQRT + FDIVR qword 1.0, then (bits + 0x2000) >> 15, on x87 as here.
    void BuildInvSqrtTable()
    {
        const double one = 1.0;
        for (unsigned int index = 0; index < 0x400; ++index)
        {
            unsigned int bits = (index | 0xFC00) << 14;
            unsigned int recipBits = 0;
#if defined(_M_IX86)
            __asm
            {
                fld dword ptr [bits]
                fsqrt
                fdivr qword ptr [one]
                fstp dword ptr [recipBits]
            }
#else
            union
            {
                unsigned int AsBits;
                float Value;
            } Pun;
            Pun.AsBits = Bits;
            Pun.Value = static_cast<float>(1.0 / std::sqrt(static_cast<double>(Pun.Value)));
            RecipBits = Pun.AsBits;
#endif
            g_InvSqrtTable[index] = (unsigned char)((recipBits + 0x2000) >> 15);
        }
        // Index 0x200 is the mantissa-1.0 slot (X = 1.0, 4.0, ...): its computed byte wraps
        // to 0x00, and retail patches it to 0xFF.
        g_InvSqrtTable[0x200] = 0xFF;
    }

    float TableInvSqrt(float x)
    {
        union
        {
            unsigned int bits;
            float value;
        } pun;
        pun.value = x;
        unsigned int exponent = (pun.bits >> 23) & 0xFF;
        const unsigned int tableIndex = (pun.bits >> 14) & 0x3FF;
        unsigned int guess = (0x5F000000 - (exponent << 22)) & 0xFF800000;
        guess |= (unsigned int)g_InvSqrtTable[tableIndex] << 15;
        pun.bits = guess;
        float y = pun.value;
        y = (3.0f - y * y * x) * y * 0.5f;
        y = (3.0f - y * y * x) * y * 0.5f;
        return y;
    }

    // LAB_06f71830: Rotate/TransformMatrix literal shared x87 body.
    // Stores precede the next component source reads, including aliased calls.
    void MulVecByMatrix(Vector& dst, const Matrix& mat, const Vector& source)
    {
        float* resultVector = &dst.x;
        const float* matrixValues = &mat.e[0][0];
        const float* sourceVector = &source.x;
        __asm
        {
            mov ecx, matrixValues
            mov eax, sourceVector
            mov edx, resultVector
            fld dword ptr [ecx + 8]
            fmul dword ptr [eax]Vector.z
            fld dword ptr [ecx + 4]
            fmul dword ptr [eax]Vector.y
            faddp st(1), st(0)
            fld dword ptr [ecx]
            fmul dword ptr [eax]Vector.x
            faddp st(1), st(0)
            fstp dword ptr [edx]Vector.x
            fld dword ptr [ecx + 014h]
            fmul dword ptr [eax]Vector.z
            fld dword ptr [ecx + 0ch]
            fmul dword ptr [eax]Vector.x
            faddp st(1), st(0)
            fld dword ptr [ecx + 010h]
            fmul dword ptr [eax]Vector.y
            faddp st(1), st(0)
            fstp dword ptr [edx]Vector.y
            fld dword ptr [ecx + 020h]
            fmul dword ptr [eax]Vector.z
            fld dword ptr [ecx + 018h]
            fmul dword ptr [eax]Vector.x
            faddp st(1), st(0)
            fld dword ptr [ecx + 01ch]
            fmul dword ptr [eax]Vector.y
            xor eax, eax
            faddp st(1), st(0)
            fstp dword ptr [edx]Vector.z
        }
    }

    // LAB_06f718f0: shared InverseRotate/TransposeTransform body. Each
    // output float is stored before the next component reads the source.
    void MulVecByTranspose(Vector& dst, const Matrix& mat, const Vector& source)
    {
        float* resultVector = &dst.x;
        const float* matrixValues = &mat.e[0][0];
        const float* sourceVector = &source.x;
        __asm
        {
            mov ecx, matrixValues
            mov eax, sourceVector
            mov edx, resultVector
            fld dword ptr [ecx + 018h]
            fmul dword ptr [eax]Vector.z
            fld dword ptr [ecx + 0ch]
            fmul dword ptr [eax]Vector.y
            faddp st(1), st(0)
            fld dword ptr [ecx]
            fmul dword ptr [eax]Vector.x
            faddp st(1), st(0)
            fstp dword ptr [edx]Vector.x
            fld dword ptr [ecx + 01ch]
            fmul dword ptr [eax]Vector.z
            fld dword ptr [ecx + 4]
            fmul dword ptr [eax]Vector.x
            faddp st(1), st(0)
            fld dword ptr [ecx + 010h]
            fmul dword ptr [eax]Vector.y
            faddp st(1), st(0)
            fstp dword ptr [edx]Vector.y
            fld dword ptr [ecx + 020h]
            fmul dword ptr [eax]Vector.z
            fld dword ptr [ecx + 8]
            fmul dword ptr [eax]Vector.x
            faddp st(1), st(0)
            fld dword ptr [ecx + 014h]
            fmul dword ptr [eax]Vector.y
            xor eax, eax
            faddp st(1), st(0)
            fstp dword ptr [edx]Vector.z
        }
    }

    void TransposeMatrix(Matrix& dst, const Matrix& source)
    {
        dst.e[0][0] = source.e[0][0];
        dst.e[0][1] = source.e[1][0];
        dst.e[0][2] = source.e[2][0];
        dst.e[1][0] = source.e[0][1];
        dst.e[1][1] = source.e[1][1];
        dst.e[1][2] = source.e[2][1];
        dst.e[2][0] = source.e[0][2];
        dst.e[2][1] = source.e[1][2];
        dst.e[2][2] = source.e[2][2];
    }

    void WriteAdjugate(Matrix& dst, const Matrix& source, float scale)
    {
        dst.e[0][0] = (source.e[1][1] * source.e[2][2] - source.e[1][2] * source.e[2][1]) * scale;
        dst.e[1][0] = -(source.e[1][0] * source.e[2][2] - source.e[1][2] * source.e[2][0]) * scale;
        dst.e[2][0] = (source.e[1][0] * source.e[2][1] - source.e[1][1] * source.e[2][0]) * scale;
        dst.e[0][1] = -(source.e[0][1] * source.e[2][2] - source.e[0][2] * source.e[2][1]) * scale;
        dst.e[1][1] = (source.e[0][0] * source.e[2][2] - source.e[0][2] * source.e[2][0]) * scale;
        dst.e[2][1] = -(source.e[0][0] * source.e[2][1] - source.e[0][1] * source.e[2][0]) * scale;
        dst.e[0][2] = (source.e[0][1] * source.e[1][2] - source.e[0][2] * source.e[1][1]) * scale;
        dst.e[1][2] = -(source.e[0][0] * source.e[1][2] - source.e[0][2] * source.e[1][0]) * scale;
        dst.e[2][2] = (source.e[0][0] * source.e[1][1] - source.e[0][1] * source.e[1][0]) * scale;
    }

    // FastDot (FUN_06f71af0 + LAB_06f71d60…LAB_06f71f90): classify each row coeff
    // as ==0 / ==1 / other. Retail layout: kernel @ +0xC, saved-ops int @ +0x10.
    // Callers: FUN_06f719b0 (slot 17) and LAB_06f71fb0 (slot 16) only.
    // Kernels are thiscall, one argument, result in ST0; slots 16/17 are DACOM stdcall.
    struct FastDot
    {
        float m_A;
        float m_B;
        float m_C;
        float (FastDot::*m_Kernel)(const Vector* vec);
        int m_SavedOps;

        float FastDotZZZ(const Vector* vec);
        float FastDotZZO(const Vector* vec);
        float FastDotZZG(const Vector* vec);
        float FastDotZOZ(const Vector* vec);
        float FastDotZOO(const Vector* vec);
        float FastDotZOG(const Vector* vec);
        float FastDotZGZ(const Vector* vec);
        float FastDotZGO(const Vector* vec);
        float FastDotZGG(const Vector* vec);
        float FastDotOZZ(const Vector* vec);
        float FastDotOZO(const Vector* vec);
        float FastDotOZG(const Vector* vec);
        float FastDotOOZ(const Vector* vec);
        float FastDotOOO(const Vector* vec);
        float FastDotOOG(const Vector* vec);
        float FastDotOGZ(const Vector* vec);
        float FastDotOGO(const Vector* vec);
        float FastDotOGG(const Vector* vec);
        float FastDotGZZ(const Vector* vec);
        float FastDotGZO(const Vector* vec);
        float FastDotGZG(const Vector* vec);
        float FastDotGOZ(const Vector* vec);
        float FastDotGOO(const Vector* vec);
        float FastDotGOG(const Vector* vec);
        float FastDotGGZ(const Vector* vec);
        float FastDotGGO(const Vector* vec);
        float FastDotGGG(const Vector* vec);
    };

    typedef float (FastDot::*FastDotKernel)(const Vector* vec);

    int ClassifyLane(float x)
    {
        if (x == 0.0f)
            return 0;
        if (x == 1.0f)
            return 1;
        return 2;
    }

#if defined(_M_IX86)
    // DAT_06f730fc — FLD of +0.0; FLDZ is the same value (ZZZ only).
    __declspec(naked) float FastDot::FastDotZZZ(const Vector* /*Vec*/)
    {
        __asm
        {
            fldz
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotZZO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotZZG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.m_C
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotZOZ(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.y
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotZOO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fadd dword ptr [eax]Vector.y
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotZOG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.m_C
            fadd dword ptr [eax]Vector.y
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotZGZ(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.m_B
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotZGO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.m_B
            fadd dword ptr [eax]Vector.z
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotZGG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.m_C
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.m_B
            faddp st(1), st
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOZZ(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOZO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fadd dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOZG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.m_C
            fadd dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOOZ(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.y
            fadd dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOOO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fadd dword ptr [eax]Vector.y
            fadd dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOOG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.m_C
            fadd dword ptr [eax]Vector.y
            fadd dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOGZ(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.m_B
            fadd dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOGO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.m_B
            fadd dword ptr [eax]Vector.z
            fadd dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOGG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.m_C
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.m_B
            faddp st(1), st
            fadd dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGZZ(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.m_A
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGZO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.m_A
            fadd dword ptr [eax]Vector.z
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGZG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.m_C
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.m_A
            faddp st(1), st
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGOZ(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.m_A
            fadd dword ptr [eax]Vector.y
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGOO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.m_A
            fadd dword ptr [eax]Vector.z
            fadd dword ptr [eax]Vector.y
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGOG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.m_C
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.m_A
            faddp st(1), st
            fadd dword ptr [eax]Vector.y
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGGZ(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.m_B
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.m_A
            faddp st(1), st
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGGO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.m_B
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.m_A
            faddp st(1), st
            fadd dword ptr [eax]Vector.z
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGGG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.m_C
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.m_B
            faddp st(1), st
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.m_A
            faddp st(1), st
            ret 4
        }
    }
#else
    float FFastDot::FastDotZZZ(const Vector*) { return 0.0f; }
    float FFastDot::FastDotZZO(const Vector* Vec) { return Vec->Z; }
    float FFastDot::FastDotZZG(const Vector* Vec) { return Vec->Z * C; }
    float FFastDot::FastDotZOZ(const Vector* Vec) { return Vec->Y; }
    float FFastDot::FastDotZOO(const Vector* Vec) { return Vec->Z + Vec->Y; }
    float FFastDot::FastDotZOG(const Vector* Vec) { return Vec->Z * C + Vec->Y; }
    float FFastDot::FastDotZGZ(const Vector* Vec) { return Vec->Y * B; }
    float FFastDot::FastDotZGO(const Vector* Vec) { return Vec->Y * B + Vec->Z; }
    float FFastDot::FastDotZGG(const Vector* Vec) { return Vec->Z * C + Vec->Y * B; }
    float FFastDot::FastDotOZZ(const Vector* Vec) { return Vec->X; }
    float FFastDot::FastDotOZO(const Vector* Vec) { return Vec->Z + Vec->X; }
    float FFastDot::FastDotOZG(const Vector* Vec) { return Vec->Z * C + Vec->X; }
    float FFastDot::FastDotOOZ(const Vector* Vec) { return Vec->Y + Vec->X; }
    float FFastDot::FastDotOOO(const Vector* Vec) { return Vec->Z + Vec->Y + Vec->X; }
    float FFastDot::FastDotOOG(const Vector* Vec) { return Vec->Z * C + Vec->Y + Vec->X; }
    float FFastDot::FastDotOGZ(const Vector* Vec) { return Vec->Y * B + Vec->X; }
    float FFastDot::FastDotOGO(const Vector* Vec) { return Vec->Y * B + Vec->Z + Vec->X; }
    float FFastDot::FastDotOGG(const Vector* Vec) { return Vec->Z * C + Vec->Y * B + Vec->X; }
    float FFastDot::FastDotGZZ(const Vector* Vec) { return Vec->X * A; }
    float FFastDot::FastDotGZO(const Vector* Vec) { return Vec->X * A + Vec->Z; }
    float FFastDot::FastDotGZG(const Vector* Vec) { return Vec->Z * C + Vec->X * A; }
    float FFastDot::FastDotGOZ(const Vector* Vec) { return Vec->X * A + Vec->Y; }
    float FFastDot::FastDotGOO(const Vector* Vec) { return Vec->X * A + Vec->Z + Vec->Y; }
    float FFastDot::FastDotGOG(const Vector* Vec) { return Vec->Z * C + Vec->X * A + Vec->Y; }
    float FFastDot::FastDotGGZ(const Vector* Vec) { return Vec->Y * B + Vec->X * A; }
    float FFastDot::FastDotGGO(const Vector* Vec) { return Vec->Y * B + Vec->X * A + Vec->Z; }
    float FFastDot::FastDotGGG(const Vector* Vec) { return Vec->Z * C + Vec->Y * B + Vec->X * A; }
#endif

    const FastDotKernel g_FastDotKernels[27] = {
        &FastDot::FastDotZZZ, &FastDot::FastDotZZO, &FastDot::FastDotZZG, &FastDot::FastDotZOZ,
        &FastDot::FastDotZOO, &FastDot::FastDotZOG, &FastDot::FastDotZGZ, &FastDot::FastDotZGO,
        &FastDot::FastDotZGG, &FastDot::FastDotOZZ, &FastDot::FastDotOZO, &FastDot::FastDotOZG,
        &FastDot::FastDotOOZ, &FastDot::FastDotOOO, &FastDot::FastDotOOG, &FastDot::FastDotOGZ,
        &FastDot::FastDotOGO, &FastDot::FastDotOGG, &FastDot::FastDotGZZ, &FastDot::FastDotGZO,
        &FastDot::FastDotGZG, &FastDot::FastDotGOZ, &FastDot::FastDotGOO, &FastDot::FastDotGOG,
        &FastDot::FastDotGGZ, &FastDot::FastDotGGO, &FastDot::FastDotGGG};

    const int g_FastDotSavedOps[27] = {5, 5, 4, 5, 4, 3, 4, 3, 2, 5, 4, 3, 4, 3, 2, 3, 2, 1, 4, 3, 2, 3, 2, 1, 2, 1, 0};

    static_assert(offsetof(FastDot, m_A) == 0, "FastDot A");
    static_assert(offsetof(FastDot, m_B) == 4, "FastDot B");
    static_assert(offsetof(FastDot, m_C) == 8, "FastDot C");
    static_assert(offsetof(FastDot, m_Kernel) == 0xC, "retail kernel @ +0xC");
    static_assert(offsetof(FastDot, m_SavedOps) == 0x10, "retail saved-ops @ +0x10");
    static_assert(sizeof(FastDotKernel) == 4, "MSVC simple-class member pointer is a code address");

    // Plain member dispatch; the ST0 result is stored straight to Dst.
    void StoreKernelPlain(FastDot& dot, const Vector* src, float* dst)
    {
        *dst = (dot.*dot.m_Kernel)(src);
    }

    void StoreKernelAdd(FastDot& dot, const Vector* src, float* dst, const float* addend)
    {
        *dst = (dot.*dot.m_Kernel)(src) + *addend;
    }

    void BindFastDot(FastDot& dot, float a, float b, float c)
    {
        dot.m_A = a;
        dot.m_B = b;
        dot.m_C = c;
        const int kernelID = ClassifyLane(a) * 9 + ClassifyLane(b) * 3 + ClassifyLane(c);
        dot.m_SavedOps = g_FastDotSavedOps[kernelID];
        dot.m_Kernel = g_FastDotKernels[kernelID];
    }

    void TransformListFast(Vector* dst, const Matrix& mat, const Vector* source, int count,
                           const Vector* translation)
    {
        FastDot row0;
        FastDot row1;
        FastDot row2;
        BindFastDot(row0, mat.e[0][0], mat.e[0][1], mat.e[0][2]);
        BindFastDot(row1, mat.e[1][0], mat.e[1][1], mat.e[1][2]);
        BindFastDot(row2, mat.e[2][0], mat.e[2][1], mat.e[2][2]);

        const Vector* end = source + count;
        const Vector* src = source;
        Vector* out = dst;

        if (row0.m_SavedOps + row1.m_SavedOps + row2.m_SavedOps < 4)
        {
            while (src < end)
            {
                const float x = src->x;
                const float y = src->y;
                const float z = src->z;
                if (translation != nullptr)
                {
                    // The FIRST row adds X/Z/Y; rows 1/2 add Z/Y/X.
                    // Each destination is written before reading the next row.
                    out->x = ((x * mat.e[0][0] + z * mat.e[0][2]) +
                              y * mat.e[0][1]) + translation->x;
                    out->y = ((z * mat.e[1][2] + y * mat.e[1][1]) +
                              x * mat.e[1][0]) + translation->y;
                    out->z = ((z * mat.e[2][2] + y * mat.e[2][1]) +
                              x * mat.e[2][0]) + translation->z;
                }
                else
                {
                    // Z/Y/X addition order, one final float store.
                    *out = {(z * mat.e[0][2] + y * mat.e[0][1]) + x * mat.e[0][0], (z * mat.e[1][2] + y * mat.e[1][1]) + x * mat.e[1][0], (z * mat.e[2][2] + y * mat.e[2][1]) + x * mat.e[2][0]};
                }
                ++src;
                ++out;
            }
            return;
        }

        if (translation != nullptr)
        {
            while (src < end)
            {
                StoreKernelAdd(row0, src, &out->x, &translation->x);
                StoreKernelAdd(row1, src, &out->y, &translation->y);
                StoreKernelAdd(row2, src, &out->z, &translation->z);
                ++src;
                ++out;
            }
            return;
        }

        while (src < end)
        {
            StoreKernelPlain(row0, src, &out->x);
            StoreKernelPlain(row1, src, &out->y);
            StoreKernelPlain(row2, src, &out->z);
            ++src;
            ++out;
        }
    }
} // namespace

struct CMathEngine final : CI3DMathEngine, IComponentFactory
{
    Genresult DACOM_API QueryInterface(const char* /*Iid*/, void** out) override
    {
        if (out != nullptr)
            *out = nullptr;
        return GR_GENERIC;
    }

    unsigned long DACOM_API AddRef() override { return 1; }
    unsigned long DACOM_API Release() override { return 1; }

    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override
    {
        if (instance == nullptr)
            return GR_INVALID_PARMS;
        *instance = nullptr;

        MathDesc* info = static_cast<MathDesc*>(desc);
        if (info == nullptr || info->interfaceName == nullptr)
            return GR_INVALID_PARMS;

        if (info->size != sizeof(MathDesc) ||
            std::memcmp(info->interfaceName, g_ComponentName, COMPONENT_NAME_BYTES) != 0)
            return GR_INTERFACE_UNSUPPORTED;

        if (info->implementation != nullptr && CallDacomStricmp(info->implementation, g_ImplementationID) != 0)
            return GR_INTERFACE_UNSUPPORTED;

        AddRef();
        *instance = static_cast<CI3DMathEngine*>(this);
        return GR_OK;
    }

    Genresult DACOM_API Inverse(Matrix& dst, const Matrix& source) override
    {
        const float determinant = Det(source);
        if (std::fabs(determinant) > MIN_DET)
        {
            WriteAdjugate(dst, source, 1.0f / determinant);
            return GR_OK;
        }
        WriteAdjugate(dst, source, 1.0f);
        return GR_INVALID_PARMS;
    }

    Genresult DACOM_API Scale(Matrix& dst, const Matrix& source, float scale) override
    {
        for (int row = 0; row < 3; ++row)
        {
            for (int col = 0; col < 3; ++col)
                dst.e[row][col] = source.e[row][col] * scale;
        }
        return GR_OK;
    }

    float DACOM_API Det(const Matrix& source) override
    {
        return source.e[0][0] * source.e[1][1] * source.e[2][2] +
               source.e[0][1] * source.e[1][2] * source.e[2][0] +
               source.e[0][2] * source.e[1][0] * source.e[2][1] -
               source.e[0][0] * source.e[1][2] * source.e[2][1] -
               source.e[0][1] * source.e[1][0] * source.e[2][2] -
               source.e[0][2] * source.e[1][1] * source.e[2][0];
    }

    Genresult DACOM_API MulQuat(Quaternion& dst, const Quaternion& a, const Quaternion& b) override
    {
        dst.w = a.w * b.w - (a.x * b.x + a.y * b.y + a.z * b.z);
        dst.x = a.w * b.x + b.w * a.x + (a.y * b.z - a.z * b.y);
        dst.y = a.w * b.y + b.w * a.y + (a.z * b.x - a.x * b.z);
        dst.z = a.w * b.z + b.w * a.z + (a.x * b.y - a.y * b.x);
        return GR_OK;
    }

    Genresult DACOM_API MulTransform(Transform& dst, const Transform& a, const Transform& b) override
    {
        // LAB_06f716f0: literal row/translation interleave and x87 sum order.
        // Input words are read after each output store, including aliased calls.
        float* resultTransform = &dst.rotation.e[0][0];
        const float* leftTransform = &a.rotation.e[0][0];
        const float* rightTransform = &b.rotation.e[0][0];
        __asm
        {
            mov eax, leftTransform
            mov ecx, rightTransform
            mov edx, resultTransform
            fld dword ptr [eax]
            fmul dword ptr [ecx]
            fld dword ptr [eax + 4]
            fmul dword ptr [ecx + 0ch]
            faddp st(1), st(0)
            fld dword ptr [ecx + 018h]
            fmul dword ptr [eax + 8]
            faddp st(1), st(0)
            fstp dword ptr [edx]
            fld dword ptr [eax + 4]
            fmul dword ptr [ecx + 010h]
            fld dword ptr [ecx + 01ch]
            fmul dword ptr [eax + 8]
            faddp st(1), st(0)
            fld dword ptr [ecx + 4]
            fmul dword ptr [eax]
            faddp st(1), st(0)
            fstp dword ptr [edx + 4]
            fld dword ptr [eax + 4]
            fmul dword ptr [ecx + 014h]
            fld dword ptr [ecx + 020h]
            fmul dword ptr [eax + 8]
            faddp st(1), st(0)
            fld dword ptr [ecx + 8]
            fmul dword ptr [eax]
            faddp st(1), st(0)
            fstp dword ptr [edx + 8]
            fld dword ptr [eax + 4]
            fmul dword ptr [ecx]Transform.translation.y
            fld dword ptr [ecx]Transform.translation.z
            fmul dword ptr [eax + 8]
            faddp st(1), st(0)
            fld dword ptr [ecx]Transform.translation.x
            fmul dword ptr [eax]
            faddp st(1), st(0)
            fadd dword ptr [eax]Transform.translation.x
            fstp dword ptr [edx]Transform.translation.x
            fld dword ptr [eax + 010h]
            fmul dword ptr [ecx + 0ch]
            fld dword ptr [eax + 0ch]
            fmul dword ptr [ecx]
            faddp st(1), st(0)
            fld dword ptr [eax + 014h]
            fmul dword ptr [ecx + 018h]
            faddp st(1), st(0)
            fstp dword ptr [edx + 0ch]
            fld dword ptr [eax + 014h]
            fmul dword ptr [ecx + 01ch]
            fld dword ptr [eax + 010h]
            fmul dword ptr [ecx + 010h]
            faddp st(1), st(0)
            fld dword ptr [eax + 0ch]
            fmul dword ptr [ecx + 4]
            faddp st(1), st(0)
            fstp dword ptr [edx + 010h]
            fld dword ptr [eax + 014h]
            fmul dword ptr [ecx + 020h]
            fld dword ptr [eax + 010h]
            fmul dword ptr [ecx + 014h]
            faddp st(1), st(0)
            fld dword ptr [eax + 0ch]
            fmul dword ptr [ecx + 8]
            faddp st(1), st(0)
            fstp dword ptr [edx + 014h]
            fld dword ptr [ecx]Transform.translation.z
            fmul dword ptr [eax + 014h]
            fld dword ptr [ecx]Transform.translation.y
            fmul dword ptr [eax + 010h]
            faddp st(1), st(0)
            fld dword ptr [ecx]Transform.translation.x
            fmul dword ptr [eax + 0ch]
            faddp st(1), st(0)
            fadd dword ptr [eax]Transform.translation.y
            fstp dword ptr [edx]Transform.translation.y
            fld dword ptr [eax + 01ch]
            fmul dword ptr [ecx + 0ch]
            fld dword ptr [eax + 020h]
            fmul dword ptr [ecx + 018h]
            faddp st(1), st(0)
            fld dword ptr [ecx]
            fmul dword ptr [eax + 018h]
            faddp st(1), st(0)
            fstp dword ptr [edx + 018h]
            fld dword ptr [eax + 020h]
            fmul dword ptr [ecx + 01ch]
            fld dword ptr [eax + 01ch]
            fmul dword ptr [ecx + 010h]
            faddp st(1), st(0)
            fld dword ptr [ecx + 4]
            fmul dword ptr [eax + 018h]
            faddp st(1), st(0)
            fstp dword ptr [edx + 01ch]
            fld dword ptr [eax + 020h]
            fmul dword ptr [ecx + 020h]
            fld dword ptr [eax + 01ch]
            fmul dword ptr [ecx + 014h]
            faddp st(1), st(0)
            fld dword ptr [ecx + 8]
            fmul dword ptr [eax + 018h]
            faddp st(1), st(0)
            fstp dword ptr [edx + 020h]
            fld dword ptr [eax + 020h]
            fmul dword ptr [ecx]Transform.translation.z
            fld dword ptr [eax + 01ch]
            fmul dword ptr [ecx]Transform.translation.y
            faddp st(1), st(0)
            fld dword ptr [ecx]Transform.translation.x
            fmul dword ptr [eax + 018h]
            faddp st(1), st(0)
            fadd dword ptr [eax]Transform.translation.z
            xor eax, eax
            fstp dword ptr [edx]Transform.translation.z
        }
        return GR_OK;
    }

    Genresult DACOM_API MulMatrix(Matrix& dst, const Matrix& a, const Matrix& b) override
    {
        // LAB_06f71670: literal x87 loop, preserving product/add/store order
        // and immediate alias visibility between individual result writes.
        float* resultMatrix = &dst.e[0][0];
        const float* leftMatrix = &a.e[0][0];
        const float* rightMatrix = &b.e[0][0];
        __asm
        {
            mov edx, resultMatrix
            mov ecx, rightMatrix
            mov edi, leftMatrix
            mov esi, edx
            sub esi, edi
            lea eax, [edi + 4]
            mov edi, 3
        MatrixRowLoop:
            fld dword ptr [eax + 4]
            fmul dword ptr [ecx + 18h]
            fld dword ptr [ecx + 0ch]
            fmul dword ptr [eax]
            add eax, 0ch
            add edx, 0ch
            dec edi
            faddp st(1), st(0)
            fld dword ptr [eax - 10h]
            fmul dword ptr [ecx]
            faddp st(1), st(0)
            fstp dword ptr [edx - 0ch]
            fld dword ptr [ecx + 4]
            fmul dword ptr [eax - 10h]
            fld dword ptr [eax - 8]
            fmul dword ptr [ecx + 1ch]
            faddp st(1), st(0)
            fld dword ptr [ecx + 10h]
            fmul dword ptr [eax - 0ch]
            faddp st(1), st(0)
            fstp dword ptr [esi + eax - 0ch]
            fld dword ptr [ecx + 8]
            fmul dword ptr [eax - 10h]
            fld dword ptr [eax - 8]
            fmul dword ptr [ecx + 20h]
            faddp st(1), st(0)
            fld dword ptr [ecx + 14h]
            fmul dword ptr [eax - 0ch]
            faddp st(1), st(0)
            fstp dword ptr [edx - 4]
            jnz MatrixRowLoop
        }
        return GR_OK;
    }

    Genresult DACOM_API TransformQuat(Vector& dst, const Quaternion& quat, const Vector& source) override
    {
        const float dotVv = quat.x * quat.x + quat.y * quat.y + quat.z * quat.z;
        const float scale = quat.w * quat.w - dotVv;
        const float dotQv = quat.x * source.x + quat.y * source.y + quat.z * source.z;
        const float crossX = quat.y * source.z - quat.z * source.y;
        const float crossY = quat.z * source.x - quat.x * source.z;
        const float crossZ = quat.x * source.y - quat.y * source.x;
        dst.x = source.x * scale + quat.x * (2.0f * dotQv) + crossX * (quat.w * 2.0f);
        dst.y = source.y * scale + quat.y * (2.0f * dotQv) + crossY * (quat.w * 2.0f);
        dst.z = source.z * scale + quat.z * (2.0f * dotQv) + crossZ * (quat.w * 2.0f);
        return GR_OK;
    }

    Genresult DACOM_API TransformXform(Vector& dst, const Transform& xform, const Vector& source) override
    {
        // LAB_06f71890: translation is added while each dot remains extended,
        // then that component is stored before the next source read.
        float* resultVector = &dst.x;
        const float* transformValues = &xform.rotation.e[0][0];
        const float* sourceVector = &source.x;
        __asm
        {
            mov eax, transformValues
            mov ecx, sourceVector
            mov edx, resultVector
            fld dword ptr [eax + 8]
            fmul dword ptr [ecx]Vector.z
            fld dword ptr [eax + 4]
            fmul dword ptr [ecx]Vector.y
            faddp st(1), st(0)
            fld dword ptr [eax]
            fmul dword ptr [ecx]Vector.x
            faddp st(1), st(0)
            fadd dword ptr [eax]Transform.translation.x
            fstp dword ptr [edx]Vector.x
            fld dword ptr [eax + 14h]
            fmul dword ptr [ecx]Vector.z
            fld dword ptr [eax + 0ch]
            fmul dword ptr [ecx]Vector.x
            faddp st(1), st(0)
            fld dword ptr [eax + 10h]
            fmul dword ptr [ecx]Vector.y
            faddp st(1), st(0)
            fadd dword ptr [eax]Transform.translation.y
            fstp dword ptr [edx]Vector.y
            fld dword ptr [eax + 20h]
            fmul dword ptr [ecx]Vector.z
            fld dword ptr [eax + 18h]
            fmul dword ptr [ecx]Vector.x
            faddp st(1), st(0)
            fld dword ptr [eax + 1ch]
            fmul dword ptr [ecx]Vector.y
            faddp st(1), st(0)
            fadd dword ptr [eax]Transform.translation.z
            fstp dword ptr [edx]Vector.z
        }
        return GR_OK;
    }

    Genresult DACOM_API TransformMatrix(Vector& dst, const Matrix& mat, const Vector& source) override
    {
        MulVecByMatrix(dst, mat, source);
        return GR_OK;
    }

    Genresult DACOM_API Rotate(Vector& dst, const Transform& xform, const Vector& source) override
    {
        MulVecByMatrix(dst, xform.rotation, source);
        return GR_OK;
    }

    Genresult DACOM_API InverseRotate(Vector& dst, const Transform& xform, const Vector& source) override
    {
        MulVecByTranspose(dst, xform.rotation, source);
        return GR_OK;
    }

    Genresult DACOM_API TransposeTransform(Vector& dst, const Matrix& mat, const Vector& source) override
    {
        MulVecByTranspose(dst, mat, source);
        return GR_OK;
    }

    Genresult DACOM_API InverseTransform(Vector& dst, const Transform& xform, const Vector& source) override
    {
        const Vector delta = {source.x - xform.translation.x, source.y - xform.translation.y,
                               source.z - xform.translation.z};
        MulVecByTranspose(dst, xform.rotation, delta);
        return GR_OK;
    }

    Genresult DACOM_API TransformListXform(Vector* dst, const Transform& xform, const Vector* source,
                                           int count) override
    {
        if (xform.translation.x == 0.0f && xform.translation.y == 0.0f && xform.translation.z == 0.0f)
            return TransformListMatrix(dst, xform.rotation, source, count);

        TransformListFast(dst, xform.rotation, source, count, &xform.translation);
        return GR_OK;
    }

    Genresult DACOM_API TransformListMatrix(Vector* dst, const Matrix& mat, const Vector* source,
                                            int count) override
    {
        TransformListFast(dst, mat, source, count, nullptr);
        return GR_OK;
    }

    Genresult DACOM_API TransposeTransformList(Vector* dst, const Matrix& mat, const Vector* source,
                                               int count) override
    {
        Matrix transposed;
        TransposeMatrix(transposed, mat);
        return TransformListMatrix(dst, transposed, source, count);
    }

    Genresult DACOM_API InverseTransformList(Vector* dst, const Transform& xform, const Vector* source,
                                             int count) override
    {
        Vector negTranslation = {-xform.translation.x, -xform.translation.y, -xform.translation.z};
        Vector invTranslation;
        MulVecByTranspose(invTranslation, xform.rotation, negTranslation);

        Transform inverse;
        std::memset(&inverse, 0, sizeof(inverse));
        TransposeMatrix(inverse.rotation, xform.rotation);
        inverse.translation = invTranslation;
        return TransformListXform(dst, inverse, source, count);
    }

    Genresult DACOM_API MatrixToQuaternion(Quaternion& dst, const Matrix& source) override
    {
        const Matrix* sourceMatrix = &source;
        Quaternion* destinationQuat = &dst;
        const float zero = 0.0f;
        const float one = 1.0f;
        const float half = 0.5f;
        static const int nextAxis[3] = {1, 2, 0};
        // LAB_06f72290 keeps the trace, root and reciprocal on x87;
        // only the four destination writes round to float. AND EAX,4100/JNZ
        // takes the not-greater (including unordered) branch in all three tests.
        // Keep the branch-specific store/read order for aliased source/output.
        __asm
        {
            mov ecx, sourceMatrix
            mov edi, destinationQuat
            fld dword ptr [ecx + 10h]
            fadd dword ptr [ecx]
            fadd dword ptr [ecx + 20h]
            fcom zero
            fnstsw ax
            and eax, 4100h
            jnz MatrixQuatNotPositive
            fadd one
            fsqrt
            fld half
            fmul st(0), st(1)
            fstp dword ptr [edi]Quaternion.w
            fdivr half
            fld dword ptr [ecx + 1ch]
            fsub dword ptr [ecx + 14h]
            fmul st(0), st(1)
            fstp dword ptr [edi]Quaternion.x
            fld dword ptr [ecx + 8]
            fsub dword ptr [ecx + 18h]
            fmul st(0), st(1)
            fstp dword ptr [edi]Quaternion.y
            fld dword ptr [ecx + 0ch]
            fsub dword ptr [ecx + 4]
            fmul st(0), st(1)
            fstp dword ptr [edi]Quaternion.z
            fstp st(0)
            jmp MatrixQuatDone
        MatrixQuatNotPositive:
            fstp st(0)
            fld dword ptr [ecx + 10h]
            fcomp dword ptr [ecx]
            xor edx, edx
            fnstsw ax
            and eax, 4100h
            jnz MatrixQuatSecondDiagonal
            mov edx, 1
        MatrixQuatSecondDiagonal:
            fld dword ptr [ecx + 20h]
            mov eax, edx
            shl eax, 4
            fcomp dword ptr [ecx + eax]
            fnstsw ax
            and eax, 4100h
            jnz MatrixQuatIndices
            mov edx, 2
        MatrixQuatIndices:
            mov eax, dword ptr nextAxis[edx * 4]
            mov esi, dword ptr nextAxis[eax * 4]
            mov ebx, esi
            shl ebx, 4
            fld dword ptr [ecx + ebx]
            mov ebx, eax
            shl ebx, 4
            fadd dword ptr [ecx + ebx]
            mov ebx, edx
            shl ebx, 4
            fsubr dword ptr [ecx + ebx]
            fadd one
            fsqrt
            fld half
            fmul st(0), st(1)
            fstp dword ptr [edi + edx * 4]Quaternion.x
            fdivr half
            lea ebx, [esi + esi * 2]
            add ebx, eax
            fld dword ptr [ecx + ebx * 4]
            lea ebx, [eax + eax * 2]
            add ebx, esi
            fsub dword ptr [ecx + ebx * 4]
            fmul st(0), st(1)
            fstp dword ptr [edi]Quaternion.w
            lea ebx, [edx + edx * 2]
            add ebx, eax
            fld dword ptr [ecx + ebx * 4]
            lea ebx, [eax + eax * 2]
            add ebx, edx
            fadd dword ptr [ecx + ebx * 4]
            fmul st(0), st(1)
            fstp dword ptr [edi + eax * 4]Quaternion.x
            lea ebx, [edx + edx * 2]
            add ebx, esi
            fld dword ptr [ecx + ebx * 4]
            lea ebx, [esi + esi * 2]
            add ebx, edx
            fadd dword ptr [ecx + ebx * 4]
            fmul st(0), st(1)
            fstp dword ptr [edi + esi * 4]Quaternion.x
            fstp st(0)
        MatrixQuatDone:
        }
        return GR_OK;
    }

    Genresult DACOM_API QuaternionToMatrix(Matrix& dst, const Quaternion& quat) override
    {
        // LAB_06f723c0: retain S/Xs and selected products on x87; the
        // asymmetric float scratch stores are part of the arithmetic contract.
        float scratch[5];
        float zs;
        const float one = 1.0f;
        const float two = 2.0f;
        __asm
        {
            mov eax, quat
            lea edx, scratch
            fld dword ptr [eax]Quaternion.z
            fld dword ptr [eax]Quaternion.y
            fld dword ptr [eax]Quaternion.x
            fld dword ptr [eax]Quaternion.w
            fld st(0)
            fmul st(0), st(1)
            fld st(2)
            fmul st(0), st(3)
            faddp st(1), st(0)
            fld st(3)
            fmul st(0), st(4)
            faddp st(1), st(0)
            fld st(4)
            fmul st(0), st(5)
            faddp st(1), st(0)
            fdivr two
            fstp st(4)
            fstp st(0)
            fstp st(0)
            fstp st(0)
            fld st(0)
            fmul dword ptr [eax]Quaternion.x
            fld st(1)
            fmul dword ptr [eax]Quaternion.y
            fstp dword ptr [edx]
            fxch st(1)
            fmul dword ptr [eax]Quaternion.z
            fstp zs
            fld st(0)
            fmul dword ptr [eax]Quaternion.w
            fstp dword ptr [edx + 0ch]
            fld dword ptr [edx]
            fmul dword ptr [eax]Quaternion.w
            fstp dword ptr [edx + 8]
            fld zs
            fmul dword ptr [eax]Quaternion.w
            fstp dword ptr [edx + 4]
            fmul dword ptr [eax]Quaternion.x
            fld dword ptr [edx]
            fmul dword ptr [eax]Quaternion.x
            fld zs
            fmul dword ptr [eax]Quaternion.x
            fld dword ptr [edx]
            fmul dword ptr [eax]Quaternion.y
            fstp dword ptr [edx + 10h]
            fld zs
            fmul dword ptr [eax]Quaternion.y
            fstp dword ptr [edx]
            fld zs
            fmul dword ptr [eax]Quaternion.z
            fld dword ptr [edx + 10h]
            // Every quaternion input read precedes the first output write.
            mov eax, dst
            fadd st(0), st(1)
            fsubr one
            fstp dword ptr [eax]
            fld st(2)
            fsub dword ptr [edx + 4]
            fstp dword ptr [eax + 4]
            fld st(1)
            fadd dword ptr [edx + 8]
            fstp dword ptr [eax + 8]
            fxch st(2)
            fadd dword ptr [edx + 4]
            fstp dword ptr [eax + 0ch]
            fxch st(1)
            fadd st(0), st(2)
            fsubr one
            fstp dword ptr [eax + 10h]
            fld dword ptr [edx]
            fsub dword ptr [edx + 0ch]
            fstp dword ptr [eax + 14h]
            fsub dword ptr [edx + 8]
            fstp dword ptr [eax + 18h]
            fld dword ptr [edx]
            fadd dword ptr [edx + 0ch]
            fstp dword ptr [eax + 1ch]
            fld dword ptr [edx + 10h]
            fadd st(0), st(1)
            fsubr one
            fstp dword ptr [eax + 20h]
            fstp st(0)
        }
        return GR_OK;
    }

    Genresult DACOM_API QuatSlerp(Quaternion& dst, const Quaternion& a, const Quaternion& b, float t) override
    {
        // LAB_06f724d0: normalized linear interpolation, literal x87 terms,
        // component store order and NaN hemisphere selection. Inputs may alias Dst.
        // T is read from its own stack slot at each FMUL, as in retail, so the word the
        // caller pushed reaches the multiplies unchanged.
        static const float zero = 0.0f;
        static const float one = 1.0f;
        __asm
        {
            lea esi, t
            mov ecx, a
            mov edx, b
            fld dword ptr [ecx]Quaternion.y
            fmul dword ptr [edx]Quaternion.y
            fld dword ptr [ecx]Quaternion.x
            fmul dword ptr [edx]Quaternion.x
            faddp st(1), st(0)
            fld dword ptr [edx]Quaternion.z
            fmul dword ptr [ecx]Quaternion.z
            faddp st(1), st(0)
            fld dword ptr [ecx]Quaternion.w
            fmul dword ptr [edx]Quaternion.w
            faddp st(1), st(0)
            fcomp zero
            fnstsw ax
            test ah, 05h
            mov eax, dst
            // Less=01h (odd parity) falls through. Nonnegative=00h and
            // unordered=05h (even parity) take the forward branch.
            jp QuatForwardHemisphere
            fld dword ptr [ecx]Quaternion.w
            fadd dword ptr [edx]Quaternion.w
            fmul dword ptr [esi]
            fsubr dword ptr [ecx]Quaternion.w
            fstp dword ptr [eax]Quaternion.w
            fld dword ptr [ecx]Quaternion.x
            fadd dword ptr [edx]Quaternion.x
            fmul dword ptr [esi]
            fsubr dword ptr [ecx]Quaternion.x
            fstp dword ptr [eax]Quaternion.x
            fld dword ptr [ecx]Quaternion.y
            fadd dword ptr [edx]Quaternion.y
            fmul dword ptr [esi]
            fsubr dword ptr [ecx]Quaternion.y
            fstp dword ptr [eax]Quaternion.y
            fld dword ptr [edx]Quaternion.z
            fadd dword ptr [ecx]Quaternion.z
            fmul dword ptr [esi]
            fsubr dword ptr [ecx]Quaternion.z
            jmp QuatNormalize
        QuatForwardHemisphere:
            fld dword ptr [edx]Quaternion.w
            fsub dword ptr [ecx]Quaternion.w
            fmul dword ptr [esi]
            fadd dword ptr [ecx]Quaternion.w
            fstp dword ptr [eax]Quaternion.w
            fld dword ptr [edx]Quaternion.x
            fsub dword ptr [ecx]Quaternion.x
            fmul dword ptr [esi]
            fadd dword ptr [ecx]Quaternion.x
            fstp dword ptr [eax]Quaternion.x
            fld dword ptr [edx]Quaternion.y
            fsub dword ptr [ecx]Quaternion.y
            fmul dword ptr [esi]
            fadd dword ptr [ecx]Quaternion.y
            fstp dword ptr [eax]Quaternion.y
            fld dword ptr [edx]Quaternion.z
            fsub dword ptr [ecx]Quaternion.z
            fmul dword ptr [esi]
            fadd dword ptr [ecx]Quaternion.z
        QuatNormalize:
            fstp dword ptr [eax]Quaternion.z
            fld dword ptr [eax]Quaternion.z
            fld dword ptr [eax]Quaternion.y
            fld dword ptr [eax]Quaternion.x
            fld dword ptr [eax]Quaternion.w
            fld st(0)
            fmul st(0), st(1)
            fld st(2)
            fmul st(0), st(3)
            faddp st(1), st(0)
            fld st(3)
            fmul st(0), st(4)
            faddp st(1), st(0)
            fld st(4)
            fmul st(0), st(5)
            faddp st(1), st(0)
            fsqrt
            fstp st(4)
            fstp st(0)
            fstp st(0)
            fstp st(0)
            fdivr one
            fld st(0)
            fmul dword ptr [eax]Quaternion.w
            fstp dword ptr [eax]Quaternion.w
            fld st(0)
            fmul dword ptr [eax]Quaternion.x
            fstp dword ptr [eax]Quaternion.x
            fld st(0)
            fmul dword ptr [eax]Quaternion.y
            fstp dword ptr [eax]Quaternion.y
            fmul dword ptr [eax]Quaternion.z
            fstp dword ptr [eax]Quaternion.z
        }
        return GR_OK;
    }

    Genresult DACOM_API GeneralInverse(Transform& dst, float& w, const Transform& source) override
    {
        const float determinant = source.rotation.e[0][0] * (source.rotation.e[1][1] * source.rotation.e[2][2] -
                                                             source.rotation.e[2][1] * source.rotation.e[1][2]) -
                                  source.rotation.e[0][1] * (source.rotation.e[1][0] * source.rotation.e[2][2] -
                                                             source.rotation.e[2][0] * source.rotation.e[1][2]) +
                                  source.rotation.e[0][2] * (source.rotation.e[1][0] * source.rotation.e[2][1] -
                                                             source.rotation.e[2][0] * source.rotation.e[1][1]);

        Genresult result = GR_OK;
        float invDet = 1.0f;
        if (std::fabs(determinant) > MIN_DET)
            invDet = 1.0f / determinant;
        else
            result = GR_INVALID_PARMS;

        WriteAdjugate(dst.rotation, source.rotation, invDet);

        const Matrix& m = source.rotation;
        const Vector& t = source.translation;
        dst.translation.x = -(m.e[0][1] * m.e[1][2] * t.z + m.e[1][1] * m.e[2][2] * t.x + m.e[2][1] * m.e[0][2] * t.y -
                              m.e[0][1] * m.e[2][2] * t.y - m.e[1][1] * m.e[0][2] * t.z - m.e[2][1] * m.e[1][2] * t.x) *
                            invDet;
        dst.translation.y = (m.e[0][0] * m.e[1][2] * t.z + m.e[1][0] * m.e[2][2] * t.x + m.e[2][0] * m.e[0][2] * t.y -
                             m.e[0][0] * m.e[2][2] * t.y - m.e[1][0] * m.e[0][2] * t.z - m.e[2][0] * m.e[1][2] * t.x) *
                            invDet;
        dst.translation.z = -(m.e[0][0] * m.e[1][1] * t.z + m.e[1][0] * m.e[2][1] * t.x + m.e[2][0] * m.e[0][1] * t.y -
                              m.e[0][0] * m.e[2][1] * t.y - m.e[1][0] * m.e[0][1] * t.z - m.e[2][0] * m.e[1][1] * t.x) *
                            invDet;

        w = (m.e[0][0] * m.e[1][1] * m.e[2][2] + m.e[1][0] * m.e[2][1] * m.e[0][2] + m.e[2][0] * m.e[0][1] * m.e[1][2] -
             m.e[2][0] * m.e[1][1] * m.e[0][2] - m.e[0][0] * m.e[2][1] * m.e[1][2] - m.e[1][0] * m.e[0][1] * m.e[2][2]) *
            invDet;
        return result;
    }

    Genresult DACOM_API InvSqrt(float& dst, float x) override
    {
        dst = TableInvSqrt(x);
        return GR_OK;
    }

    Genresult DACOM_API Sqrt(float& dst, float x) override
    {
        dst = TableInvSqrt(x) * x;
        return GR_OK;
    }
};

static_assert(sizeof(CMathEngine) == 8, "retail DllMain allocates operator_new(8) — two vfptrs");

CMathEngine* g_Engine = nullptr;

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;

    DisableThreadLibraryCalls(module);
    // On a failed allocation the engine stays null, attach still succeeds and the InvSqrt
    // table is not built.
    void* memory = ::operator new(sizeof(CMathEngine), std::nothrow);
    if (memory == nullptr)
    {
        g_Engine = nullptr;
        return TRUE;
    }
    g_Engine = new (memory) CMathEngine();
    BuildInvSqrtTable();
    // A null DACOM_Acquire skips registration silently (no log in retail).
    ICOManager* dacom = DACOM_Acquire();
    if (dacom != nullptr)
    {
        dacom->RegisterComponent(static_cast<IComponentFactory*>(g_Engine), g_ComponentName,
                                 reinterpret_cast<void*>(REGISTER_PRIORITY));
    }
    return TRUE;
}
