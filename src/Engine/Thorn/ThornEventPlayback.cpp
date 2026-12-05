// The Thorn event class, playback: the progress evaluation, TypeName, the Start handlers for
// event types 1 to 19, Stop, and the Tick handlers that play an event back, with the
// interpolation, axis, light and quaternion helpers they use and the CThornEntity captures they
// read (light, pose, camera, fog, ambient, psys).
//
// CThornEvent is declared in ThornScene.h; its descriptor side is in ThornEvent.cpp. The
// animation, csys and light helpers the event code shares with the entity and scene code are in
// ThornSceneInternal.h.
//
// Retail: Thorn.dll, the event class of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "ReadFile/ReadFile.h"
#include "ControlCalls.h" // ThornSetReverbProperties, ThornSetFloorHeight

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <malloc.h>
#include <new>
#include <memory>
#include <string>
#include <stdexcept>
#include <vector>
#include <windows.h>

#include "ThornSceneInternal.h"
#include "Port/BitCast.h"

// Helpers local to this file.
namespace
{
    // FUN_06f2ecc0: Z/Y/X differences; every input is read before the first store.
    void Cross3(Vector* result, const Vector* a, const Vector* b)
    {
        const float x = a->y * b->z - a->z * b->y;
        const float y = a->z * b->x - b->z * a->x;
        const float z = a->x * b->y - a->y * b->x;
        *result = {x, y, z};
    }

    // FUN_06f2ec80: (X*X + Y*Y) + Z*Z, then extended reciprocal.
    void Normalize3(Vector* v)
    {
        const float one = 1.0f;
        __asm
        {
            mov ecx, v
            fld dword ptr [ecx]Vector.z
            fld dword ptr [ecx]Vector.y
            fld dword ptr [ecx]Vector.x
            fld st(0)
            fmul st(0), st(1)
            fld st(2)
            fmul st(0), st(3)
            faddp st(1), st(0)
            fld st(3)
            fmul st(0), st(4)
            faddp st(1), st(0)
            fsqrt
            fstp st(3)
            fstp st(0)
            fstp st(0)
            fdivr dword ptr one
            mov eax, v
            fld st(0)
            fmul dword ptr [eax]Vector.x
            fstp dword ptr [eax]Vector.x
            fld st(0)
            fmul dword ptr [eax]Vector.y
            fstp dword ptr [eax]Vector.y
            fmul dword ptr [eax]Vector.z
            fstp dword ptr [eax]Vector.z
        }
    }

    void WriteColumn(Matrix* m9, int col, const Vector* v)
    {
        // FUN_06f2ed60/80/a0 interleave raw word reads and stores. Floating
        // loads would quiet signalling NaNs in the Debug build.
        for (int index = 0; index != 3; ++index)
        {
            unsigned int word;
            std::memcpy(&word, &v->x + index, sizeof(word));
            std::memcpy(&m9->e[index][col], &word, sizeof(word));
        }
    }

    // FUN_06f2ed00/20/40: the column getters; retail moves the words through
    // FLD/FSTP (docs/deviations.md, "Float copies through the x87 stack are
    // plain assignments"). V is never part of M9.
    void ReadColumn(const Matrix* m9, int col, Vector* v)
    {
        *v = {m9->e[0][col], m9->e[1][col], m9->e[2][col]};
    }

    Genresult SceneMathMulTransform(CI3DMathEngine* math, Transform* out, const Transform* a, const Transform* b)
    {
        Transform leftInput;
        Transform rightInput;
        Transform result;
        leftInput = *a;
        rightInput = *b;
        const Genresult status = math->MulTransform(result, leftInput, rightInput);
        *out = result;
        return status;
    }

    Genresult SceneMathRotate(CI3DMathEngine* math, Vector* out, const Transform* xform, const Vector* source)
    {
        Transform transformInput;
        Vector sourceInput;
        Vector result;
        transformInput = *xform;
        sourceInput = *source;
        const Genresult status = math->Rotate(result, transformInput, sourceInput);
        *out = result;
        return status;
    }

    Genresult SceneQuatToMatrix(CI3DMathEngine* math, Matrix* out, const Quaternion& source)
    {
        Quaternion quaternionInput;
        Matrix matrixResult;
        quaternionInput = source;
        const Genresult status = math->QuaternionToMatrix(matrixResult, quaternionInput);
        *out = matrixResult;
        return status;
    }

    // FUN_06f44ce0: takes an already prepared inverse; builds none and checks
    // no pointers.
    void MulTransformByPreparedInverse(const Transform* inverse, Transform* destination, const Transform* source)
    {
        CI3DMathEngine* math = AcquireSceneEventMathEngine();
        Transform result;
        SceneMathMulTransform(math, &result, inverse, source);
        *destination = result;
    }

    // Hardpoint callers use FUN_06f3b9a0 (math DAT_06f61e1c), then pass the
    // inverse to FUN_06f44ce0 (math DAT_06f61e20); both caches are kept.
    void MulXformByInverseCsys(const ThornCsys* csys, Transform* xform12)
    {
        Transform inverse;
        InvertParentCsys(&inverse, csys);
        MulTransformByPreparedInverse(&inverse, xform12, xform12);
    }

    // Csys math cache, Z/Y/X negate, raw transpose (integer moves, as retail), then the event
    // math cache.
    void TransformFloorHardpoint(const ThornCsys* parent, Transform* hardpoint)
    {
        Vector negativePosition;
        TransposeTransformCsysPos(&negativePosition, parent);
        NegateInverseOrientationWords(&negativePosition);
        Matrix transposed;
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
                BitCopy(transposed.e[row][column], parent->rotation.e[column][row]);
        }
        Transform inverse;
        PackCsysWords(&inverse, &transposed, &negativePosition);
        MulTransformByPreparedInverse(&inverse, hardpoint, hardpoint);
    }

    // Each inlined axis normalization multiplies by the still-extended
    // reciprocal and pops it last.
    void NormalizeAxis3(Vector* v)
    {
        const float one = 1.0f;
        __asm
        {
            mov ecx, v
            fld dword ptr [ecx]Vector.z
            fld dword ptr [ecx]Vector.y
            fld dword ptr [ecx]Vector.x
            fld st(0)
            fmul st(0), st(1)
            fld st(2)
            fmul st(0), st(3)
            faddp st(1), st(0)
            fld st(3)
            fmul st(0), st(4)
            faddp st(1), st(0)
            fsqrt
            fstp st(3)
            fstp st(0)
            fstp st(0)
            fdivr dword ptr one
            mov eax, v
            fld dword ptr [eax]Vector.x
            fmul st(0), st(1)
            fstp dword ptr [eax]Vector.x
            fld dword ptr [eax]Vector.y
            fmul st(0), st(1)
            fstp dword ptr [eax]Vector.y
            fld dword ptr [eax]Vector.z
            fmul st(0), st(1)
            fstp dword ptr [eax]Vector.z
            fstp st(0)
        }
    }

    // Inlined in FUN_06f2e440: Up cross Front, Z/Y/X float stores.
    // The initial basis differs only in the operand order of the final product.
    void CrossAxisSide3(Vector* result, const Vector* up, const Vector* front, bool initial)
    {
        const float* lastLeft = initial ? &front->y : &up->z;
        const float* lastRight = initial ? &up->z : &front->y;
        result->z = front->y * up->x - up->y * front->x;
        result->y = up->z * front->x - front->z * up->x;
        result->x = front->z * up->y - *lastLeft * *lastRight;
    }

    // Inlined in FUN_06f2e440: Dir cross Side, Z/Y/X float stores.
    void CrossAxisUp3(Vector* result, const Vector* dir, const Vector* side)
    {
        result->z = side->y * dir->x - dir->y * side->x;
        result->y = dir->z * side->x - side->z * dir->x;
        result->x = side->z * dir->y - side->y * dir->z;
    }

    bool AxisDotNotGreater(const Vector* up, const Vector* dir)
    {
        // DAT_06f5a248 = 3fefae147ae147ae (double 0.99). |dot| > 0.99 is two comparisons of the
        // unrounded sum; not-greater includes unordered.
        const double threshold = 0.99;
        return !(up->z * dir->z + up->y * dir->y + up->x * dir->x > threshold ||
                 up->z * dir->z + up->y * dir->y + up->x * dir->x < -threshold);
    }

    // FUN_06f2e440: look-at frame from direction + Lua up/front axis IDs (0..5).
    void BuildAxisFrame(Matrix* out9, const Vector* direction, unsigned frontAxis, unsigned upAxis,
                        const unsigned int* sceneFrontAxis, const unsigned int* sceneUpAxis)
    {
        static const Vector AXIS_TABLE[6] = {
            {1.0f, 0.0f, 0.0f},  {0.0f, 1.0f, 0.0f},  {0.0f, 0.0f, 1.0f},
            {-1.0f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}};

        int upIdx = 1;
        int frontIdx = 2;
        // A null or sentinel (6) scene up axis skips BOTH scene selections.
        if (sceneUpAxis != nullptr && *sceneUpAxis != THORN_AXIS_UNSET)
        {
            upIdx = (int)(*sceneUpAxis);
            if (sceneFrontAxis != nullptr && *sceneFrontAxis != THORN_AXIS_UNSET)
                frontIdx = (int)(*sceneFrontAxis);
        }

        Vector tableFront;
        Copy3(&tableFront, &AXIS_TABLE[frontIdx]);
        Vector tableUp;
        Copy3(&tableUp, &AXIS_TABLE[upIdx]);
        Vector tableSide;
        CrossAxisSide3(&tableSide, &tableUp, &tableFront, true);

        Vector dir;
        Copy3(&dir, direction);
        NormalizeAxis3(&dir);

        Vector upVec;
        Copy3(&upVec, &tableUp);

        if (frontAxis > 2)
            NegateVector3(&dir, &dir);
        if (upAxis > 2)
            NegateVector3(&upVec, &upVec);

        Vector orthoUp;
        Vector side;
        if (AxisDotNotGreater(&upVec, &dir))
        {
            CrossAxisSide3(&side, &upVec, &dir, false);
            NormalizeAxis3(&side);
            CrossAxisUp3(&orthoUp, &dir, &side);
            NormalizeAxis3(&orthoUp);
        }
        else
        {
            // Near-parallel: build the final up directly from Dir x TableSide.
            CrossAxisUp3(&orthoUp, &dir, &tableSide);
            NormalizeAxis3(&orthoUp);
            CrossAxisSide3(&side, &orthoUp, &dir, false);
            NormalizeAxis3(&side);
        }

        bool col0 = false;
        bool col1 = false;
        bool col2 = false;
        bool upColumn0 = false;
        switch (frontAxis)
        {
        case THORN_AXIS_X:
        case THORN_AXIS_NEG_X:
            WriteColumn(out9, 0, &dir);
            col0 = true;
            break;
        case THORN_AXIS_Y:
        case THORN_AXIS_NEG_Y:
            WriteColumn(out9, 1, &dir);
            col1 = true;
            break;
        case THORN_AXIS_Z:
        case THORN_AXIS_NEG_Z:
            WriteColumn(out9, 2, &dir);
            col2 = true;
            break;
        }
        switch (upAxis)
        {
        case THORN_AXIS_X:
        case THORN_AXIS_NEG_X:
            WriteColumn(out9, 0, &orthoUp);
            upColumn0 = true;
            break;
        case THORN_AXIS_Y:
        case THORN_AXIS_NEG_Y:
            WriteColumn(out9, 1, &orthoUp);
            col1 = true;
            break;
        case THORN_AXIS_Z:
        case THORN_AXIS_NEG_Z:
            WriteColumn(out9, 2, &orthoUp);
            col2 = true;
            break;
        }

        // Retail: up in column 0 skips the missing-X handling.
        if (!upColumn0 && !col0)
        {
            Vector colY;
            Vector colZ;
            Vector colX;
            // Z is read before the Y getter.
            colZ = {out9->e[0][2], out9->e[1][2], out9->e[2][2]};
            ReadColumn(out9, 1, &colY);
            Cross3(&colX, &colY, &colZ);
            Normalize3(&colX);
            WriteColumn(out9, 0, &colX);
            return;
        }
        if (col1)
        {
            if (col2)
                return;

            Vector colX;
            Vector colY;
            Vector colZ;
            ReadColumn(out9, 1, &colY);
            ReadColumn(out9, 0, &colX);
            Cross3(&colZ, &colX, &colY);
            Normalize3(&colZ);
            WriteColumn(out9, 2, &colZ);
            return;
        }
        Vector colX;
        Vector colZ;
        Vector colY;
        ReadColumn(out9, 0, &colX);
        ReadColumn(out9, 2, &colZ);
        Cross3(&colY, &colZ, &colX);
        Normalize3(&colY);
        WriteColumn(out9, 1, &colY);
    }

    // AUDIO tick: expects the caller's progress on the x87 stack at entry, as
    // retail keeps it there. Plain C++ changed the FADDP/store and pop stages.
    void AudioLerpFloat(const float* from, const float* to, float* output)
    {
        __asm
        {
            mov eax, from
            fld dword ptr [eax]
            mov eax, to
            fld dword ptr [eax]
            fsub st(0), st(1)
            fmul st(0), st(2)
            fadd st(0), st(1)
            mov eax, output
            fstp dword ptr [eax]
            fstp st(0)
        }
    }

    // AUDIO tick: the wrapped 32-bit difference times the progress, plus From (added signed).
    // Progress is on ST(0) at entry.
#pragma warning(push)
#pragma warning(disable: 4716) // The x86 double result is left in ST(0).
    __declspec(noinline) double ComputeAudioLerpInteger(int from, int to)
    {
        // The original takes this difference unsigned; here it is signed, so a downward animation interpolates.
        const int difference = (int)((unsigned int)to - (unsigned int)from);
        __asm
        {
            fild dword ptr difference
            fmul st(0), st(1)
            fiadd dword ptr from
        }
    }
#pragma warning(pop)

    // FOG, LIGHT and REVERB ticks: (To - From) * U + From, rounded once to float.
    void FogLerpFloat(const float* from, const float* to, const float* u, float* resultValue)
    {
        *resultValue = (*to - *from) * *u + *from;
    }

    // FOG and LIGHT ticks: the int32 wrapped difference times U plus From, truncated to 64 bits;
    // the low 32 bits are kept.
    int FogLerpInteger(int from, int to, const float* u)
    {
        const int difference = (int)((unsigned int)to - (unsigned int)from);
        return (int)(unsigned int)(
            (__int64)(difference * (double)(*u) + from));
    }

    void CopyLightProps(ThornLightProps* dst, const ThornLightProps* src)
    {
        if (dst == nullptr || src == nullptr)
            return;
        *dst = *src;
    }

    // Input-first signalling compare against 1.0: less and unordered skip.
    bool IsLightInterpolationComplete(const float* u)
    {
        return *u >= 1.0f;
    }

    // X's product and Z's difference are rounded to float; Y stays unrounded to its sum.
    void InterpolateLightDirection(Vector* out, const Vector* from, const Vector* to, const float* u)
    {
        const float deltaX = (to->x - from->x) * *u;
        const float differenceZ = to->z - from->z;
        out->x = deltaX + from->x;
        out->y = (to->y - from->y) * *u + from->y;
        out->z = differenceZ * *u + from->z;
    }

    // LAB_06f45890 mask loop. Out starts as the live primary; Target is the
    // target (or the live secondary).
    void EvalLightProps(ThornLightProps* out, const ThornLightProps* capture,
                        const ThornLightProps* target, const volatile int* maskOwner, const float* u)
    {
        int mask = *maskOwner;
        if ((mask & THORN_LIGHT_BIT_RANGE) != 0)
            FogLerpFloat(&capture->range, &target->range, u, &out->range);
        if ((mask & THORN_LIGHT_BIT_CUTOFF) != 0)
            FogLerpFloat(&capture->cutoff, &target->cutoff, u, &out->cutoff);
        if ((mask & THORN_LIGHT_BIT_TYPE) != 0 && IsLightInterpolationComplete(u))
            out->type = target->type;
        if ((mask & THORN_LIGHT_BIT_THETA) != 0)
            FogLerpFloat(&capture->theta, &target->theta, u, &out->theta);
        if ((mask & THORN_LIGHT_BIT_SPECULAR) != 0)
        {
            for (int index = 0; index < 3; ++index)
                FogLerpFloat(capture->specular + index, target->specular + index, u, out->specular + index);
        }
        if ((mask & THORN_LIGHT_BIT_AMBIENT) != 0)
        {
            for (int index = 0; index < 3; ++index)
                FogLerpFloat(capture->ambient + index, target->ambient + index, u, out->ambient + index);
        }
        if ((mask & THORN_LIGHT_BIT_DIFFUSE) != 0)
        {
            for (int index = 0; index < 3; ++index)
                FogLerpFloat(capture->diffuse + index, target->diffuse + index, u, out->diffuse + index);
        }
        if ((mask & THORN_LIGHT_BIT_ATTEN) != 0)
        {
            for (int index = 0; index < 3; ++index)
                FogLerpFloat(capture->atten + index, target->atten + index, u, out->atten + index);
        }
        if ((mask & THORN_LIGHT_BIT_COLOR) != 0)
        {
            out->color[0] = FogLerpInteger(capture->color[0], target->color[0], u);
            out->color[1] = FogLerpInteger(capture->color[1], target->color[1], u);
            out->color[2] = FogLerpInteger(capture->color[2], target->color[2], u);
        }
        mask = *maskOwner; // Retail rereads the mask after the color conversions.
        if ((mask & THORN_LIGHT_BIT_INFINITE) != 0 && IsLightInterpolationComplete(u))
            out->infinite = target->infinite;
        if ((mask & THORN_LIGHT_BIT_DIRECTION) != 0)
            InterpolateLightDirection(&out->direction, &capture->direction, &target->direction, u);
        if ((mask & THORN_LIGHT_BIT_ON) != 0 && IsLightInterpolationComplete(u))
            out->on = target->on;
    }

    // Control calls go through the typed interfaces in src/include/Thorn/Controls.h.

    // LAB_06f46a40 (math +0x54): the Genresult is not tested and there is no
    // identity fallback.
    void Quat4ToMat9(Matrix* out9, const Quaternion* src4)
    {
        Quaternion quat;
        quat = *src4;
        CI3DMathEngine* math = AcquireSceneEventMathEngine();
        SceneQuatToMatrix(math, out9, quat);
    }

    void SlerpQuat4(Quaternion* out4, const Quaternion& from4, const Quaternion& to4, const float* u)
    {
        CI3DMathEngine* math = AcquireSceneEventMathEngine();
        Quaternion fromQuat;
        Quaternion toQuat;
        Quaternion resultQuat;
        // Inputs are read after the math cache is acquired; U stays a pointer.
        fromQuat = from4;
        toQuat = to4;
        // QuatSlerp (+0x58) with the weight pushed as a raw dword.
        I3DMathEngineQuatSlerpRaw(math, resultQuat, fromQuat, toQuat, u);
        *out4 = resultQuat;
    }

    // Each component: (To - From) * Scale + From, rounded once to float.
    void LerpSpatialPosition(Vector* resultPosition, const Vector* from, const Vector* to, const float* scale)
    {
        resultPosition->x = (to->x - from->x) * *scale + from->x;
        resultPosition->y = (to->y - from->y) * *scale + from->y;
        resultPosition->z = (to->z - from->z) * *scale + from->z;
    }

    // The delta is stored as float; the new total adds the old one to the unrounded delta.
    void AccumulateAxisDelta(const float* animT, const float* angle, float* applied, float* delta)
    {
        *delta = *animT * *angle - *applied;
        *applied = (*animT * *angle - *applied) + *applied;
    }

    // FCOS is stored to float, FSIN stays on x87 through all three columns, and
    // the radian product has no intermediate float store.
    // Axis 0/3=X, 1/4=Y, 2/5=Z; unsigned >5 keeps identity without trig.
    void InitializeEventFrameWords(Matrix* frame);

    void ApplyAxisRotFpu(Matrix* orient9, const Quaternion& baseQuat4, int axisID, const float* deltaDeg)
    {
        const unsigned int piOver180Bits = 0x3c8efa35;
        const unsigned int kind = (unsigned int)axisID;
        Matrix rot;
        InitializeEventFrameWords(&rot);
        if (kind <= 5)
        {
            float cosValue;
            __asm
            {
                mov eax, deltaDeg
                fld dword ptr [eax]
                fmul dword ptr piOver180Bits
                fld st(0)
                fcos
                fstp dword ptr cosValue
                fsin
                mov edx, kind
                cmp edx, 0
                je AxisXColumns
                cmp edx, 3
                je AxisXColumns
                cmp edx, 1
                je AxisYColumns
                cmp edx, 4
                je AxisYColumns
                lea eax, rot
                add eax, 12
                mov ecx, 3
            AxisZLoop:
                fld dword ptr [eax-12]
                add eax, 4
                dec ecx
                fld dword ptr cosValue
                fmul st(0), st(1)
                fld st(2)
                fmul dword ptr [eax-4]
                fsubp st(1), st(0)
                fstp dword ptr [eax-16]
                fld dword ptr cosValue
                fmul dword ptr [eax-4]
                fxch st(1)
                fmul st(0), st(2)
                faddp st(1), st(0)
                fstp dword ptr [eax-4]
                jnz AxisZLoop
                jmp AxisColumnsDone
            AxisXColumns:
                lea eax, rot
                add eax, 24
                mov ecx, 3
            AxisXLoop:
                fld dword ptr [eax-12]
                add eax, 4
                dec ecx
                fld dword ptr cosValue
                fmul st(0), st(1)
                fld st(2)
                fmul dword ptr [eax-4]
                fsubp st(1), st(0)
                fstp dword ptr [eax-16]
                fmul st(0), st(1)
                fld dword ptr cosValue
                fmul dword ptr [eax-4]
                faddp st(1), st(0)
                fstp dword ptr [eax-4]
                jnz AxisXLoop
                jmp AxisColumnsDone
            AxisYColumns:
                lea eax, rot
                add eax, 24
                mov ecx, 3
            AxisYLoop:
                fld dword ptr [eax-24]
                add eax, 4
                dec ecx
                fld st(1)
                fmul dword ptr [eax-4]
                fld st(1)
                fmul dword ptr cosValue
                faddp st(1), st(0)
                fstp dword ptr [eax-28]
                fld dword ptr cosValue
                fmul dword ptr [eax-4]
                fxch st(1)
                fmul st(0), st(2)
                fsubp st(1), st(0)
                fstp dword ptr [eax-4]
                jnz AxisYLoop
            AxisColumnsDone:
                fstp st(0)
            }
        }

        CI3DMathEngine* math = AcquireSceneEventMathEngine();
        Quaternion baseQuaternion;
        Matrix baseMatrix;
        baseQuaternion = baseQuat4;
        math->QuaternionToMatrix(baseMatrix, baseQuaternion);
        Matrix base9;
        base9 = baseMatrix;
        math = AcquireSceneEventMathEngine();
        Matrix resultMatrix;
        if (kind <= 2)
            SceneMathMulMatrix(math, &resultMatrix, &rot, &base9);
        else
            SceneMathMulMatrix(math, &resultMatrix, &base9, &rot);
        // Copied before the primary orientation callback.
        *orient9 = resultMatrix;
    }

    // Retail stores the position Z/Y/X and the target X/Y/Z; the child word
    // is the first x87 operand.
    void AddAttachOffset(Vector* result, const Vector* childPosition, const Vector* offsetVector, bool reverseStores)
    {
        if (reverseStores)
        {
            result->z = childPosition->z + offsetVector->z;
            result->y = childPosition->y + offsetVector->y;
            result->x = childPosition->x + offsetVector->x;
        }
        else
        {
            result->x = childPosition->x + offsetVector->x;
            result->y = childPosition->y + offsetVector->y;
            result->z = childPosition->z + offsetVector->z;
        }
    }

    // Squared-length test with the Y/Z differences unrounded. Zero exits; nonzero or unordered goes
    // on to the look-at helper. The relational compare signals on NaN as FCOMP does.
    bool BuildAttachLookDirection(Vector* directionOut, const Vector* target, const Vector* origin)
    {
        directionOut->x = target->x - origin->x;
        directionOut->y = target->y - origin->y;
        directionOut->z = target->z - origin->z;
        return !(directionOut->x * directionOut->x + (target->y - origin->y) * (target->y - origin->y) +
                 (target->z - origin->z) * (target->z - origin->z) <= 0.0f);
    }

    // Identity written with raw MOVs, even with a pending x87 trap.
    void InitializeEventFrameWords(Matrix* frame)
    {
        static const unsigned int words[9] = {
            0x3f800000u, 0u, 0u, 0u, 0x3f800000u, 0u, 0u, 0u, 0x3f800000u};
        std::memcpy(frame, words, sizeof(words));
    }
    // The effector xform is event-owned and kept after the first hardpoint write.
    void BuildIkPose(CThornEvent* event, CThornEntity* primary, CThornEntity** secondaryEntry,
                     Vector* pos, Matrix* orient)
    {
        if (primary->GetCompoundControl() != nullptr)
        {
            primary->GetCompoundControl()->GetHardpointXform(THORN_TARGET_PART, event->m_EndEffector,
                                                      &event->m_IkEffectorXform);
            const ThornCsys* parent = event->m_ParentCsys;
            if (parent != nullptr)
                MulXformByInverseCsys(parent, &event->m_IkEffectorXform);
        }

        // Only the local frame is initialized: slot 5 returns the position and
        // neither IK body reads the secondary's orientation.
        InitializeEventFrameWords(orient);
        std::memset(pos, 0, sizeof(float) * 3);
        const Vector* secondaryPosition = (*secondaryEntry)->InnerGetPos();
        *pos = *secondaryPosition;

        if (event->m_TargetPart != nullptr && event->m_TargetType != 0)
        {
            const int secondaryType = (*secondaryEntry)->GetType();
            if (secondaryType == THORN_ENTITY_COMPOUND || secondaryType == THORN_ENTITY_DEFORMABLE)
            {
                ICompoundControl* compound = (*secondaryEntry)->GetCompoundControl();
                if (compound != nullptr)
                {
                    Transform hardpoint;
                    PackCsysWords(&hardpoint, orient, pos);
                    compound->GetHardpointXform(event->m_TargetType, event->m_TargetPart, &hardpoint);
                    const ThornCsys* parent = event->m_ParentCsys;
                    // With no parent the hardpoint result is ignored: the
                    // secondary position and identity frame stay.
                    if (parent != nullptr)
                    {
                        MulXformByInverseCsys(parent, &hardpoint);
                        *orient = hardpoint.rotation;
                        *pos = hardpoint.translation;
                    }
                }
            }
        }

        Vector stablePosition;
        stablePosition = *pos;
        Vector direction;
        direction.x = pos->x - event->m_IkEffectorXform.translation.x;
        direction.y = pos->y - event->m_IkEffectorXform.translation.y;
        direction.z = pos->z - event->m_IkEffectorXform.translation.z;
        BuildAxisFrame(orient, &direction, (unsigned)event->m_LookAtFrontAxis,
                       (unsigned)event->m_LookAtUpAxis, event->m_SceneFrontAxis,
                       event->m_SceneUpAxis);
        const ThornCsys* parent = event->m_ParentCsys;
        if (parent == nullptr)
            return;

        CI3DMathEngine* math = AcquireSceneEventMathEngine();
        Vector worldPosition;
        SceneMathTransform(math, &worldPosition, parent, &stablePosition);
        *pos = worldPosition;
        // Retail rereads the parent and the math engine after the point transform.
        parent = event->m_ParentCsys;
        math = AcquireSceneEventMathEngine();
        Matrix worldOrientation;
        SceneMathMulMatrix(math, &worldOrientation, &parent->rotation, orient);
        *orient = worldOrientation;
    }

    unsigned char HrToAl(Genresult hr)
    {
        return (hr == GR_OK) ? 1 : 0;
    }

    unsigned char RetailStillRunningPredicate(int timeMs, int endTimeMs)
    {
        // LAB_06f483a0 / LAB_06f485e0: unsigned compare (JC), then a negative
        // end time means unbounded. A signed compare differs for a negative
        // clock or a high-bit end value.
        const unsigned int timeBits = (unsigned int)timeMs;
        const unsigned int endBits = (unsigned int)endTimeMs;
        if (timeBits < endBits)
            return 1;
        if (endTimeMs < 0)
            return 1;
        return 0;
    }

    void ApplyEndTime(CThornEvent* event)
    {
        if ((event->m_Desc.flags & THORN_FLAG_USE_SCRIPT_DURATION) != 0)
            event->m_EndTimeMs = -1;
        else
        {
            const unsigned int endBits = (unsigned int)event->m_Desc.durationMs +
                                         (unsigned int)event->m_Desc.startMs;
            event->m_EndTimeMs = (int)endBits;
        }
    }

    // LAB_06f46a40: stores T as float but subtracts from the extended value;
    // later compares reload the stored float.
    void SpatialWrapScale(float* last, const ThornExtendedProgress* progress, float* roundedProgress, float* resultScale)
    {
        static const float zero = 0.0f;
        static const float one = 1.0f;
        static const double oneDouble = 1.0;
        float t;
        float delta;
        float scale;
        __asm
        {
            mov ecx, last
            mov edx, progress
            fld tbyte ptr [edx]
            fst t
            fsub dword ptr [ecx]
            fst delta
            fcomp zero
            fnstsw ax
            test ah, 44h
            // Equal: AH&44h=40h, odd parity -> JNP. Unordered=44h
            // has even parity and continues to the T comparison.
            jnp SpatialScaleZero
            fld t
            fcomp oneDouble
            fnstsw ax
            test ah, 05h
            // Greater/equal=00h and unordered=05h have even parity.
            // Less=01h has odd parity and enters the remainder branch.
            jp SpatialScaleOne
            fld one
            fsub dword ptr [ecx]
            fcom zero
            fnstsw ax
            test ah, 44h
            // Equal=40h (odd) falls through; nonzero/unordered (even)
            // keeps the unrounded remainder on ST1 for FDIV.
            jp SpatialScaleDivide
            mov edx, t
            fstp st(0)
            mov scale, 3f800000h
            mov dword ptr [ecx], edx
            jmp SpatialScaleDone
        SpatialScaleDivide:
            fld delta
            mov edx, t
            fdiv st(0), st(1)
            mov dword ptr [ecx], edx
            fstp scale
            fstp st(0)
            jmp SpatialScaleDone
        SpatialScaleOne:
            mov scale, 3f800000h
            jmp SpatialScaleDone
        SpatialScaleZero:
            mov scale, 0
        SpatialScaleDone:
        }
        // The initial FST dword feeds the later axis pass.
        *roundedProgress = t;
        *resultScale = scale;
    }

    // FLOOR tick: extended T stays below Delta/Remain and is stored as float
    // only by the conditional final Last update.
    void FloorWrapScale(CThornEvent* event, const ThornExtendedProgress* progress, float* scaleOutput)
    {
        float* last = &event->m_FloorWrapLast;
        const float zero = 0.0f;
        const float one = 1.0f;
        const double oneDouble = 1.0;
        float delta;
        float scale;
        __asm
        {
            mov ecx, last
            mov edx, progress
            fld tbyte ptr [edx]
            fld st(0)
            fsub dword ptr [ecx]
            fst delta
            fcomp zero
            fnstsw ax
            test ah, 44h
            // Equality=40h, odd parity -> JNP; unordered=44h continues.
            jnp FloorScaleZero
            fcom oneDouble
            fnstsw ax
            test ah, 05h
            // Greater/equal=00h and unordered=05h -> even parity JP.
            jp FloorScaleOne
            fld one
            fsub dword ptr [ecx]
            fcom zero
            fnstsw ax
            test ah, 44h
            // Nonzero/unordered has even parity -> divide; zero falls through.
            jp FloorScaleDivide
            fstp st(0)
            mov scale, 3f800000h
            fstp dword ptr [ecx]
            jmp FloorScaleDone
        FloorScaleDivide:
            fld delta
            fdiv st(0), st(1)
            fstp scale
            fstp st(0)
            fstp dword ptr [ecx]
            jmp FloorScaleDone
        FloorScaleOne:
            mov scale, 3f800000h
            jmp FloorScalePopT
        FloorScaleZero:
            mov scale, 0
        FloorScalePopT:
            fstp st(0)
        FloorScaleDone:
        }
        // Copied raw, as retail (no x87 load of a possibly denormal value).
        BitCopy(*scaleOutput, scale);
    }

    void InterpolateFloorHeight(const float* capture, const float* target, const float* scaleSource, float* heightOutput)
    {
        const float height = (*target - *capture) * *scaleSource + *capture;
        *heightOutput = height;
    }

    void EvaluateAnimT(CThornEvent* event, int timeMs, ThornExtendedProgress* result)
    {
        // Progress is kept in 80 bits.
        event->EvaluateProgressExtended(timeMs, result, event->m_Type == THORN_TYPE_REVERB_PROP_ANIM);
    }

    // Write the final float directly; returning it would add a reload/store.
    void StoreAnimTValue(const ThornExtendedProgress* progress, float* output)
    {
        __asm
        {
            mov ecx, progress
            fld tbyte ptr [ecx]
            mov ecx, output
            fstp dword ptr [ecx]
        }
    }

    float StoreAnimT(const ThornExtendedProgress* progress)
    {
        float value;
        StoreAnimTValue(progress, &value);
        return value;
    }

    // The original keeps the 80-bit progress in a register; here it is rounded to float first
    // (docs/deviations.md, "Thorn camera property animation: fields interpolated with the progress
    // rounded to float"). Fov, aspect, near, far in the original's order.
    void InterpolateCameraProps(float* resultValues, const float* targetValues,
                                const float* capturedValues,
                                const ThornExtendedProgress* progress, int mask)
    {
        const float u = StoreAnimT(progress);
        if ((mask & 1) != 0)
            resultValues[0] = (targetValues[0] - capturedValues[0]) * u + capturedValues[0];
        if ((mask & 8) != 0)
            resultValues[3] = (targetValues[3] - capturedValues[3]) * u + capturedValues[3];
        if ((mask & 2) != 0)
            resultValues[1] = (targetValues[1] - capturedValues[1]) * u + capturedValues[1];
        if ((mask & 4) != 0)
            resultValues[2] = (targetValues[2] - capturedValues[2]) * u + capturedValues[2];
    }

    ISubtitleControl* SubtitleOf(CThornEntity* entity)
    {
        if (entity == nullptr)
            return nullptr;
        // FUN_06f49d70/06f49e20 pick the subtitle facet by entity type; other
        // types get none even if a stale pointer exists.
        const int type = entity->GetType();
        if (type != THORN_ENTITY_DEFORMABLE &&
            type != THORN_ENTITY_CAMERA && type != THORN_ENTITY_MONITOR &&
            type != THORN_ENTITY_SOUND && type != THORN_ENTITY_SCENE)
            return nullptr;
        return entity->GetSubtitleControl();
    }
} // namespace

void CThornEntity::PackLightProps(ThornLightProps* out) const
{
    std::memset(out, 0, sizeof(*out));
    if (m_Snap.type == THORN_ENTITY_SCENE || m_Snap.type == THORN_ENTITY_SUB_SCENE)
    {
        out->color[0] = m_SceneAmbient[0];
        out->color[1] = m_SceneAmbient[1];
        out->color[2] = m_SceneAmbient[2];
        return;
    }
    out->color[0] = (int)m_LightColor[0];
    out->color[1] = (int)m_LightColor[1];
    out->color[2] = (int)m_LightColor[2];
    Copy3(&out->direction, &m_LightDirection);
    out->rangeTemp = m_LightRange;
    out->range = m_LightRange;
    out->cutoffTemp = m_LightCutoff;
    out->cutoff = m_LightCutoff;
    out->on = m_LightOn;
    out->infinite = m_LightInfinite;
    out->type = m_LightType;
    Copy3(out->diffuse, m_LightDiffuse);
    out->diffuse[3] = 1.0f;
    Copy3(out->specular, m_LightSpecular);
    out->specular[3] = 1.0f;
    Copy3(out->ambient, m_LightAmbient);
    out->ambient[3] = 1.0f;
    Copy3(out->atten, m_LightAtten);
    out->theta = m_LightTheta;
}

// LAB_06f456e0 / LAB_06f45890 GET into the 0x24-dword blob, then copy.
void CThornEntity::CaptureLightProps(ThornLightProps* out)
{
    if (out == nullptr)
        return;
    if (m_Snap.type == THORN_ENTITY_LIGHT)
    {
        // Retail GETs in place into the entity's persistent +0x160 blob and
        // copies all 0x24 dwords out; with no control bound the blob is
        // copied untouched. Seeding from m_LightEntityDescriptor keeps the
        // rangeTemp/cutoffTemp/Unused words that have no normalized field.
        *out = m_LightEntityDescriptor;
        if (m_D3DLightControl != nullptr)
        {
            // The D3DLIGHT8 that starts at Type (+0x28).
            m_D3DLightControl->GetLight(&out->type);
            m_D3DLightControl->GetOn(&out->on);
            m_D3DLightControl->GetDirection(&out->direction);
        }
        else if (m_LightControl != nullptr)
        {
            m_LightControl->GetColor(out->color);
            m_LightControl->GetDirection(&out->direction);
            m_LightControl->GetRange(&out->rangeTemp);
            m_LightControl->GetCutoff(&out->cutoffTemp);
            m_LightControl->GetInfinite(&out->infinite);
            m_LightControl->GetOn(&out->on);
            ConvertCompactLight(out);
        }
        m_LightEntityDescriptor = *out;
        return;
    }
    if (m_Snap.type == THORN_ENTITY_SCENE)
    {
        // Retail GETs the ambient (ILightControl slot 9) in place at scene
        // +0x11c and stages only those three dwords; the rest of its 0x24-
        // dword copy is uninitialized stack. Deviation: the tail is defined
        // here. Nothing reads it: the tick's SCENE sink copies only Color[0..2].
        PackLightProps(out);
        if (m_LightControl == nullptr)
            return;

        ThornLightProps live;
        CopyLightProps(&live, out);
        m_LightControl->GetColor(live.color);
        m_SceneAmbient[0] = live.color[0];
        m_SceneAmbient[1] = live.color[1];
        m_SceneAmbient[2] = live.color[2];
        out->color[0] = live.color[0];
        out->color[1] = live.color[1];
        out->color[2] = live.color[2];
        return;
    }
    // Other entity types: retail copies nothing. Deviation: the output is
    // zeroed so callers stay deterministic.
    std::memset(out, 0, sizeof(*out));
}

// The LIGHT tick's secondary capture: GETs from the bound control into the entity's own light
// descriptor in place.
const ThornLightProps& CThornEntity::RefreshLightProps()
{
    ThornLightProps& live = m_LightEntityDescriptor;
    if (m_D3DLightControl != nullptr)
    {
        // The control is reread before each call.
        m_D3DLightControl->GetLight(&live.type);
        m_D3DLightControl->GetOn(&live.on);
        m_D3DLightControl->GetDirection(&live.direction);
    }
    else if (m_LightControl != nullptr)
    {
        m_LightControl->GetColor(live.color);
        m_LightControl->GetDirection(&live.direction);
        m_LightControl->GetRange(&live.rangeTemp);
        m_LightControl->GetCutoff(&live.cutoffTemp);
        m_LightControl->GetInfinite(&live.infinite);
        m_LightControl->GetOn(&live.on);
        ConvertCompactLightRetail(reinterpret_cast<const unsigned char*>(&live),
                                  reinterpret_cast<unsigned char*>(&live.type));
    }
    return live;
}

void CThornEntity::GetLivePose(Vector* pos, Matrix* orient)
{
    Copy3(pos, &m_Snap.pos);
    Copy9(orient, &m_Snap.orient);
    if (m_GeoControl != nullptr)
    {
        m_GeoControl->GetPosition(pos);
        m_GeoControl->GetOrientation(orient);
    }
}

void CThornEntity::CaptureCameraProps(float* out4)
{
    if (m_CameraControl != nullptr)
    {
        // FUN_06f460f0 writes GET results into the runtime cache.
        m_CameraControl->GetFov(&m_CameraRuntimeProps[0]);
        m_CameraControl->GetNear(&m_CameraRuntimeProps[1]);
        m_CameraControl->GetFar(&m_CameraRuntimeProps[2]);
        m_CameraControl->GetAspect(&m_CameraRuntimeProps[3]);
    }
    // Forward raw copy, one dword at a time (as retail).
    for (int index = 0; index < 4; ++index)
        BitCopy(out4[index], m_CameraRuntimeProps[index]);
}

void CThornEntity::CaptureSceneFog()
{
    IFogControl* control = m_FogControl;
    if (control != nullptr)
        control->GetPacked(reinterpret_cast<ThornFog8*>(&m_LiveSceneBlob[7]));
}

// ILightControl slot GetColor into live blob words 0..2.
void CThornEntity::RefreshSceneAmbient()
{
    if (m_LightControl != nullptr)
        m_LightControl->GetColor(reinterpret_cast<int*>(m_LiveSceneBlob));
}

void CThornEntity::CapturePsysSparam()
{
    IPSysControl* control = m_PsysControl;
    if (control != nullptr)
        control->GetSparam(&m_PsysRuntimeSparam);
}

float CThornEvent::EvaluateControlBackedCurve(float scale, int timeMs)
{
    // FUN_06f454f0. Only an ordered zero scale gives 1; the relational compares signal on NaN as
    // the original's FCOMP does.
    if (scale <= 0.0f && scale >= 0.0f)
        return 1.0f;
    const unsigned int elapsedBits = (unsigned int)timeMs -
                                     (unsigned int)m_Desc.startMs;
    // Volatile keeps the 64-bit integer load: converting a known 32-bit unsigned value adds 2^32
    // with an FADD, which rounds under a 24-bit precision control.
    const volatile long long extendedElapsed = elapsedBits;
    const int duration = m_Desc.durationMs;
    IParamCurve* curve = m_ParamCurve;
    const float ratio = (float)(extendedElapsed / (double)duration);
    if (curve == nullptr)
        return extendedElapsed / (double)duration * scale + m_StartPercent;

    const int period = m_PcurvePeriod;
    // StartPercent is read only after the callback.
    if (period > 0)
        return curve->WrapEvaluate((int)elapsedBits, period) * scale + m_StartPercent;
    return curve->Evaluate(ratio) * scale + m_StartPercent;
}

#pragma warning(push)
#pragma warning(disable: 4716) // The retail result is returned explicitly in ST(0).
float CThornEvent::EvaluateProgress(int timeMs) const
{
    // LAB_06f4a450: USER_EVENT's progress is +0.
    if (m_UserDescriptorOwner)
        return 0.0f;
    // LAB_06f4a490: SET MONITOR's progress is +0, no curve call.
    if (&m_Desc == &m_SetCameraDesc)
        return 0.0f;
    // FUN_06f49b90: the unbound quotient stays extended.
    const int duration = m_Desc.durationMs;
    const float one = 1.0f;
    if (duration == 0)
    {
        __asm { fld one }
    }
    else
    {
        const unsigned int elapsedBits = (unsigned int)timeMs -
                                          (unsigned int)m_Desc.startMs;
        const long long extendedElapsed = elapsedBits;
        IParamCurve* curve = m_ParamCurve;
        if (curve != nullptr)
        {
            const int period = m_PcurvePeriod;
            if (period > 0)
            {
                return curve->WrapEvaluate((int)elapsedBits, period);
            }
            else
            {
                float ratio;
                __asm {
                    fild qword ptr extendedElapsed
                    fidiv duration
                    fstp ratio
                }
                return curve->Evaluate(ratio);
            }
        }
        else
        {
            __asm
            {
                fild qword ptr extendedElapsed
                fidiv duration
            }
        }
    }
}
#pragma warning(pop)

float CThornEvent::EvaluateProgressNoPeriodWrap(int timeMs) const
{
    // FUN_06f493e0: unlike EvaluateProgress, this copy always rounds the quotient to float, also
    // on the unbound path.
    const int duration = m_Desc.durationMs;
    if (duration == 0)
        return 1.0f;
    const unsigned int elapsedBits = (unsigned int)timeMs -
                                     (unsigned int)m_Desc.startMs;
    // Volatile keeps the 64-bit integer load (see EvaluateControlBackedCurve).
    const volatile long long extendedElapsed = elapsedBits;
    IParamCurve* curve = m_ParamCurve;
    const float ratio = (float)(extendedElapsed / (double)duration);
    if (curve != nullptr)
        return curve->Evaluate(ratio);
    return ratio;
}

void CThornEvent::EvaluateProgressExtended(int timeMs, ThornExtendedProgress* result,
                                           bool noPeriodWrap) const
{
    const int duration = m_Desc.durationMs;
    if (duration == 0)
    {
        const float one = 1.0f;
        __asm
        {
            fld one
            mov edx, result
            fstp tbyte ptr [edx]
        }
        return;
    }
    IParamCurve* curve = m_ParamCurve;
    const unsigned int elapsedBits = (unsigned int)timeMs -
                                      (unsigned int)m_Desc.startMs;
    const long long extendedElapsed = elapsedBits;
    if (!noPeriodWrap && curve != nullptr)
    {
        const int period = m_PcurvePeriod;
        if (period > 0)
        {
            // Keeps the wrap-evaluate result in 80 bits.
            curve->WrapEvaluateToExtended((int)elapsedBits, period, result);
            return;
        }
    }
    if (!noPeriodWrap && curve == nullptr)
    {
        __asm
        {
            fild qword ptr extendedElapsed
            fidiv duration
            mov edx, result
            fstp tbyte ptr [edx]
        }
        return;
    }
    // The Evaluate branches take a float argument; NoPeriodWrap also rounds
    // to float on the unbound path (FUN_06f493e0).
    float ratio;
    __asm
    {
        fild qword ptr extendedElapsed
        fidiv duration
        fstp ratio
    }
    if (curve != nullptr)
    {
        // The curve writes its 80-bit result directly.
        curve->EvaluateToExtended(&ratio, result);
    }
    else
    {
        __asm
        {
            fld ratio
            mov edx, result
            fstp tbyte ptr [edx]
        }
    }
}

const char* CThornEvent::TypeName() const
{
    // Retail event vtables (0x06f5b1cc .. 0x06f5b40c, 0x20 stride) have a
    // slot-7 getter returning a literal:
    //   LAB_06f4a3d0 "MOTION"            LAB_06f4a400 "IK"
    //   LAB_06f4a430 "SOUND"             LAB_06f4a460 "USER_EVENT"
    //   LAB_06f4a4a0 "SET MONITOR"       LAB_06f4a4d0 "PATH MOTION"
    //   LAB_06f4a500 "LIGHT PROP ANIM"   LAB_06f4a530 "CAMERA PROP ANIM"
    //   LAB_06f4a590 "SPATIAL PROP ANIM" LAB_06f4a560 "AUDIO PROP ANIM"
    //   LAB_06f4a5d0 "ATTACH"            LAB_06f4a600 "CONNECT"
    //   LAB_06f4a630 "START SUB-SCENE"   LAB_06f4a660 "START PSYS"
    //   LAB_06f4a690 "PSYS PROP ANIM"    LAB_06f4a6c0 "FOG PROP ANIM"
    //   LAB_06f4a6f0 "REVERB PROP ANIM"  LAB_06f4a720 "SPATIAL PROP ANIM"
    //   LAB_06f4a750 "SUBTITLE"
    // Type 18 (floor-height) reuses the "SPATIAL PROP ANIM" literal in retail.
    switch (m_NativeEventType != 0 ? m_NativeEventType : m_Type)
    {
    case THORN_TYPE_USER_EVENT:         return "USER_EVENT";
    case THORN_TYPE_SET_CAMERA:         return "SET MONITOR";
    case THORN_TYPE_START_SOUND:        return "SOUND";
    case THORN_TYPE_LIGHT_PROP_ANIM:     return "LIGHT PROP ANIM";
    case THORN_TYPE_CAMERA_PROP_ANIM:    return "CAMERA PROP ANIM";
    case THORN_TYPE_PATH_ANIM:          return "PATH MOTION";
    case THORN_TYPE_SPATIAL_PROP_ANIM:   return "SPATIAL PROP ANIM";
    case THORN_TYPE_ATTACH_ENTITY:      return "ATTACH";
    case THORN_TYPE_CONNECT_HARDPOINTS: return "CONNECT";
    case THORN_TYPE_START_MOTION:       return "MOTION";
    case THORN_TYPE_START_IK:           return "IK";
    case THORN_TYPE_START_SUB_SCENE:     return "START SUB-SCENE";
    case THORN_TYPE_START_PSYS:         return "START PSYS";
    case THORN_TYPE_PSYS_PROP_ANIM:      return "PSYS PROP ANIM";
    case THORN_TYPE_AUDIO_PROP_ANIM:     return "AUDIO PROP ANIM";
    case THORN_TYPE_FOG_PROP_ANIM:       return "FOG PROP ANIM";
    case THORN_TYPE_REVERB_PROP_ANIM:    return "REVERB PROP ANIM";
    case THORN_TYPE_FLOOR_HEIGHT_ANIM:   return "SPATIAL PROP ANIM";
    case THORN_TYPE_SUBTITLE:          return "SUBTITLE";
    default:
        // Unreachable in retail: every concrete event vtable has a getter.
        return "";
    }
}

unsigned char CThornEvent::StartSetCamera(ThornScene* scene)
{
    if (scene == nullptr)
        return 0;
    CThornEntity* destEnt = scene->EntityAt(m_PrimaryIndex);
    CThornEntity* sourceEnt = nullptr;
    if (m_SecondaryIndex >= 0)
        sourceEnt = scene->EntityAt(m_SecondaryIndex);
    // LAB_06f44ec0: a failed FUN_06f4aa40 lookup returns the scene sentinel;
    // here it is nullptr.
    if (destEnt == nullptr || sourceEnt == nullptr)
        return 0;

    if (sourceEnt->AddMonitorLink(destEnt) != 0)
    {
        destEnt->UnbindMonitorChildren();
        destEnt->AddMonitorLink(sourceEnt);
    }

    float props[4];
    sourceEnt->CaptureCameraProps(props);
    destEnt->ApplyCameraProps(props);

    // Retail calls the source's live pose getters (vtable +0x14/+0x18), not a
    // cached descriptor copy.
    Vector position;
    Matrix orient;
    sourceEnt->GetLivePose(&position, &orient);
    destEnt->InnerSetPos(&position);
    destEnt->InnerSetOrient(&orient);
    return 0;
}

unsigned char CThornEvent::StartCameraPropAnim(ThornScene* scene)
{
    // Only a CAMERA (3) primary is captured; otherwise the previous capture stays.
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    if (primary != nullptr && primary->GetType() == THORN_ENTITY_CAMERA)
        primary->CaptureCameraProps(m_CamCapture);
    ApplyEndTime(this);
    return 1;
}

unsigned char CThornEvent::StartSpatialPropAnim(ThornScene* scene)
{
    // LAB_06f46910: the entity is reread from its entry before each getter.
    m_AxisRotApplied = 0.0f;
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr)
    {
        CThornEntity* primary = *primaryEntry;
        CopyPoseWordsForward(&m_CapturePos, primary->InnerGetPos());
        primary = *primaryEntry;
        CopyPoseWordsForward(&m_CaptureOrient, primary->InnerGetOrient());
        primary = *primaryEntry;
        // The third getter's result pointer is kept across the engine acquire.
        const Matrix* quaternionMatrix = primary->InnerGetOrient();
        CI3DMathEngine* math = AcquireSceneEventMathEngine();
        SpatialMatrixToQuaternion(math, m_CaptureQuat, quaternionMatrix);
    }
    // The secondary ID is read after the primary callbacks.
    if (m_SecondaryIndex != -1)
    {
        CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
        if (secondaryEntry != nullptr)
        {
            CThornEntity* secondary = *secondaryEntry;
            CopyPoseWordsForward(&m_TargetPos, secondary->InnerGetPos());
        }
    }
    m_SpatialWrapLast = 0.0f;
    ApplyEndTime(this);
    return 1;
}

unsigned char CThornEvent::StartAttachEntity(ThornScene* scene)
{
    // LAB_06f478f0: an OR AL,80h makes the apparent flags gate unconditional.
    ApplyEndTime(this);
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return 1;
    CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
    if (secondaryEntry == nullptr)
        return 1;

    Transform child;
    TransformSetIdentity(child);
    CThornEntity* secondary = *secondaryEntry;
    CopyPoseWordsForward(&child.translation, secondary->InnerGetPos());
    secondary = *secondaryEntry;
    CopyPoseWordsForward(&child.rotation, secondary->InnerGetOrient());
    if (m_TargetPart != nullptr && m_TargetType != 0)
    {
        const int secondaryType = (*secondaryEntry)->GetType();
        if (secondaryType == THORN_ENTITY_COMPOUND || secondaryType == THORN_ENTITY_DEFORMABLE)
        {
            ICompoundControl* compound = (*secondaryEntry)->GetCompoundControl();
            if (compound != nullptr)
            {
                compound->GetHardpointXform(m_TargetType, m_TargetPart, &child);
                const ThornCsys* parent = m_ParentCsys;
                if (parent != nullptr)
                    MulXformByInverseCsys(parent, &child);
            }
        }
    }

    Transform primaryXform;
    TransformSetIdentity(primaryXform);
    CThornEntity* primary = *primaryEntry;
    CopyPoseWordsForward(&primaryXform.translation, primary->InnerGetPos());
    primary = *primaryEntry;
    CopyPoseWordsForward(&primaryXform.rotation, primary->InnerGetOrient());

    // The child is read only after the math engine is acquired.
    Vector transformedPosition;
    CI3DMathEngine* math = AcquireSceneEventMathEngine();
    Matrix childOrientation;
    Vector childPosition;
    Vector childInversePosition;
    childOrientation = child.rotation;
    childPosition = child.translation;
    math->TransposeTransform(childInversePosition, childOrientation, childPosition);
    transformedPosition = childInversePosition;
    Vector negativePosition;
    // Each Z/Y/X word is stored right after its negation.
    negativePosition.z = -transformedPosition.z;
    negativePosition.y = -transformedPosition.y;
    negativePosition.x = -transformedPosition.x;
    // Raw transpose (via FUN_06f428b0), integer moves as retail; unlike FUN_06f3b670 there
    // is no x87 load/store of the matrix words.
    Transform inverseChild;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            BitCopy(inverseChild.rotation.e[row][column], child.rotation.e[column][row]);
    }
    PackCsysWords(&inverseChild, &inverseChild, &negativePosition);
    Transform result;
    math = AcquireSceneEventMathEngine();
    SceneMathMulTransform(math, &result, &inverseChild, &primaryXform);
    m_AttachXform = result;
    return 1;
}

// LAB_06f48d40: signed key lookup, raw GET capture.
unsigned char CThornEvent::StartFogPropAnim(ThornScene* scene)
{
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr && (*primaryEntry)->GetType() == THORN_ENTITY_SCENE)
    {
        // The SCENE type getter (LAB_06f4a300) is a plain field read.
        CThornEntity* primary = *primaryEntry;
        primary->CaptureSceneFog();
        // Retail keeps the entity pointer captured before the GET.
        std::memcpy(&m_FogCapturePacked, &primary->GetLiveSceneBlob()[7], sizeof(m_FogCapturePacked));
    }
    ApplyEndTime(this);
    return 1;
}

// FUN_06f48de0: FOG tick.
unsigned char CThornEvent::TickFogPropAnim(int timeMs, ThornScene* scene)
{
    if (m_FogMask != 0)
    {
        ThornFog8 target;
        target = m_FogTarget;
        CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
        if (primaryEntry != nullptr)
        {
            ThornExtendedProgress progress;
            EvaluateProgressExtended(timeMs, &progress, false);
            float u;
            StoreAnimTValue(&progress, &u);
            if ((*primaryEntry)->GetType() == THORN_ENTITY_SCENE)
            {
                // Less and unordered skip the discrete fields.
                const bool snapDiscrete = u >= 1.0f;
                CThornEntity* primary = *primaryEntry;
                ThornSceneFogSnapshot out;
                std::memcpy(&out, primary->GetLiveSceneBlob(), sizeof(out));
                ThornFog8* resultFog = &out.fog;
                const ThornFog8* capture = &m_FogCapturePacked;
                if (snapDiscrete)
                {
                    const unsigned int snapMask = m_FogMask;
                    if ((snapMask & THORN_FOG_BIT_ON) != 0) resultFog->on = target.on;
                    if ((snapMask & THORN_FOG_BIT_TABLE) != 0) resultFog->table = target.table;
                    if ((snapMask & THORN_FOG_BIT_MODE) != 0) resultFog->mode = target.mode;
                }
                const unsigned int interpolationMask = m_FogMask;
                if ((interpolationMask & THORN_FOG_BIT_START) != 0)
                    FogLerpFloat(&capture->start, &target.start, &u, &resultFog->start);
                if ((interpolationMask & THORN_FOG_BIT_END) != 0)
                    FogLerpFloat(&capture->end, &target.end, &u, &resultFog->end);
                if ((interpolationMask & THORN_FOG_BIT_DENSITY) != 0)
                    FogLerpFloat(&capture->density, &target.density, &u, &resultFog->density);
                if ((interpolationMask & THORN_FOG_BIT_COLOR) != 0)
                {
                    resultFog->color[0] = FogLerpInteger(capture->color[0], target.color[0], &u);
                    resultFog->color[1] = FogLerpInteger(capture->color[1], target.color[1], &u);
                    resultFog->color[2] = FogLerpInteger(capture->color[2], target.color[2], &u);
                }
                // Mask 0; retail pushes a third argument that is unused.
                primary->ApplySceneBlob(&out, 0);
                primary->ApplySceneFog((unsigned char)m_FogMask);
            }
        }
    }
    return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
}

unsigned char CThornEvent::StartPsysPropAnim(ThornScene* scene)
{
    // LAB_06f489a0: primary lookup only.
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    if (primary != nullptr && primary->GetType() == THORN_ENTITY_PSYS)
    {
        primary->CapturePsysSparam();
        m_SparamCapture = primary->GetPsysRuntimeSparam();
    }
    // Flags/duration/start are read after the capture callbacks.
    ApplyEndTime(this);
    return 1;
}

unsigned char CThornEvent::StartReverbPropAnim(ThornScene* scene)
{
    // LAB_06f491e0: primary lookup only.
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr && (*primaryEntry)->GetType() == THORN_ENTITY_SCENE)
    {
        IReverbControl* control = (*primaryEntry)->GetReverbControl();
        if (control != nullptr)
            control->GetReverb(&m_ReverbCapture[0], &m_ReverbCapture[1],
                              &m_ReverbCapture[2], &m_ReverbCapture[3]);
        else
        {
            const unsigned int defaults[4] = {0, 0, 0x3f800000, 0x3f800000};
            std::memcpy(m_ReverbCapture, defaults, sizeof(m_ReverbCapture));
        }
    }
    // Flags/start/duration are read after the GET.
    ApplyEndTime(this);
    return 1;
}

unsigned char CThornEvent::TickReverbPropAnim(int timeMs, ThornScene* scene)
{
    // A zero mask skips the target read, lookup and progress callback.
    if (m_ReverbMask != 0)
    {
        ThornReverb4 target;
        target = m_ReverbTarget;
        CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
        if (primaryEntry != nullptr)
        {
            ThornExtendedProgress progress;
            EvaluateProgressExtended(timeMs, &progress, true);
            float u;
            StoreAnimTValue(&progress, &u);
            // The entry is reread after the progress callback.
            CThornEntity* primary = *primaryEntry;
            ThornReverb4 output;
            std::memcpy(&output, m_ReverbCapture, sizeof(output));
            if (primary->GetType() == THORN_ENTITY_SCENE)
            {
                IReverbControl* control = (*primaryEntry)->GetReverbControl();
                if (control != nullptr)
                {
                    // Only U >= 1 (ordered) replaces the environment.
                    if (u >= 1.0f && (m_ReverbMask & THORN_REVERB_BIT_ENVIRONMENT) != 0)
                        output.environment = target.environment;
                    const int mask = m_ReverbMask;
                    // Same x87 kernel as the FOG floats.
                    if ((mask & THORN_REVERB_BIT_VOLUME) != 0)
                        FogLerpFloat(&m_ReverbCapture[1], &target.volume, &u, &output.volume);
                    if ((mask & THORN_REVERB_BIT_DECAY) != 0)
                        FogLerpFloat(&m_ReverbCapture[2], &target.decay, &u, &output.decay);
                    if ((mask & THORN_REVERB_BIT_DAMPING) != 0)
                        FogLerpFloat(&m_ReverbCapture[3], &target.damping, &u, &output.damping);
                    ThornSetReverbProperties(control, &output);
                }
            }
        }
    }
    return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
}

unsigned char CThornEvent::StartAudioPropAnim(ThornScene* scene)
{
    // LAB_06f47320: primary lookup, SOUND (6) entities only.
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    if (primary != nullptr && primary->GetType() == THORN_ENTITY_SOUND)
    {
        float capturedWords[8];
        primary->CaptureAudioProps(capturedWords);
        std::memcpy(&m_AudioCapture, capturedWords, sizeof(m_AudioCapture));
    }
    ApplyEndTime(this);
    return 1;
}

unsigned char CThornEvent::TickAudioPropAnim(int timeMs, ThornScene* scene)
{
    // LAB_06f473a0: the target is copied before either lookup or the curve.
    if (m_AudioMask != 0)
    {
        ThornAudio8 to;
        to = m_AudioTarget;
        if (m_SecondaryIndex != -1)
        {
            CThornEntity* secondary = scene->EntityAt(m_SecondaryIndex);
            if (secondary != nullptr && secondary->GetType() == THORN_ENTITY_SOUND)
                std::memcpy(&to, secondary->GetAudio(), sizeof(to)); // no foreign GET
        }
        CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
        if (primaryEntry != nullptr)
        {
            ThornExtendedProgress progress;
            EvaluateProgressExtended(timeMs, &progress, false);
            // The 80-bit progress stays on the x87 stack for every term below.
            const ThornExtendedProgress* progressValue = &progress;
            __asm
            {
                mov eax, progressValue
                fld tbyte ptr [eax]
            }
            // The entity is read after the curve callback.
            CThornEntity* primary = *primaryEntry;
            const int mask = m_AudioMask;
            ThornAudio8 out;
            std::memcpy(&out, primary->GetAudio(), sizeof(out));
            if ((mask & THORN_AUDIO_BIT_ATTENUATION) != 0)
                AudioLerpFloat(&m_AudioCapture.attenuation, &to.attenuation, &out.attenuation);
            if ((mask & THORN_AUDIO_BIT_PAN) != 0)
                AudioLerpFloat(&m_AudioCapture.pan, &to.pan, &out.pan);
            // Retail repeats these two, FP exception effects included.
            if ((mask & THORN_AUDIO_BIT_ATTENUATION) != 0)
                AudioLerpFloat(&m_AudioCapture.attenuation, &to.attenuation, &out.attenuation);
            if ((mask & THORN_AUDIO_BIT_PAN) != 0)
                AudioLerpFloat(&m_AudioCapture.pan, &to.pan, &out.pan);
            if ((mask & THORN_AUDIO_BIT_DMIN) != 0)
                AudioLerpFloat(&m_AudioCapture.dmin, &to.dmin, &out.dmin);
            if ((mask & THORN_AUDIO_BIT_DMAX) != 0)
                AudioLerpFloat(&m_AudioCapture.dmax, &to.dmax, &out.dmax);
            if ((mask & THORN_AUDIO_BIT_AIN) != 0)
                out.ain = (int)(unsigned int)(__int64)(
                    ComputeAudioLerpInteger(m_AudioCapture.ain, to.ain));
            if ((mask & THORN_AUDIO_BIT_AOUT) != 0)
                out.aout = (int)(unsigned int)(__int64)(
                    ComputeAudioLerpInteger(m_AudioCapture.aout, to.aout));
            if ((mask & THORN_AUDIO_BIT_ATOUT) != 0)
                AudioLerpFloat(&m_AudioCapture.atout, &to.atout, &out.atout);
            if ((mask & THORN_AUDIO_BIT_RMIX) != 0)
                AudioLerpFloat(&m_AudioCapture.rmix, &to.rmix, &out.rmix);
            // Pop the progress before the output callback.
            __asm { fstp st(0) }
            float outWords[8];
            std::memcpy(outWords, &out, sizeof(out));
            primary->ApplyAudioProps(outWords);
        }
    }
    return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
}

unsigned char CThornEvent::StartFloorHeightAnim(ThornScene* scene)
{
    // FUN_06f497b0: primary capture, then the secondary lookup.
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr && (*primaryEntry)->GetType() == THORN_ENTITY_DEFORMABLE)
    {
        CThornEntity* primary = *primaryEntry;
        ICompoundControl* control = primary->GetCompoundControl();
        if (control != nullptr)
            control->GetFloorHeight(&m_FloorCapture);
        else
        {
            // One widened load feeds both stores; reloading would add a
            // denormal exception between them.
            const double height = (double)primary->GetSnap().floorHeight;
            primary->SetFloorHeight((float)height);
            m_FloorCapture = (float)height;
        }
    }
    if (m_SecondaryIndex != -1)
    {
        CThornEntity* secondary = scene->EntityAt(m_SecondaryIndex);
        if (secondary != nullptr)
        {
            m_FloorTarget = secondary->InnerGetPos()->y;
        }
    }
    m_FloorWrapLast = 0.0f;
    ApplyEndTime(this);
    return 1;
}

unsigned char CThornEvent::Start(ThornScene* scene, int timeMs)
{
    if (m_NativeEventType == THORN_TYPE_START_IK)
    {
        ApplyEndTime(this);
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary == nullptr)
            return 0;
        CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
        if (secondaryEntry == nullptr || primary->GetIkControl() == nullptr)
            return 0;
        Vector pos;
        Matrix orient;
        BuildIkPose(this, primary, secondaryEntry, &pos, &orient);
        PackIkDesc();
        return HrToAl(primary->GetIkControl()->StartIk(&m_IkDesc.common, &pos, &orient));
    }
    if (m_NativeEventType == THORN_TYPE_START_SUB_SCENE)
    {
        ApplyEndTime(this);
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary == nullptr || primary->GetScriptControl() == nullptr)
            return 0;
        IScriptControl* control = primary->GetScriptControl();
        const __int64 converted = (__int64)m_SubSceneStartTime;
        const unsigned int lowWord = (unsigned int)converted;
        int startValue;
        startValue = (int)lowWord;
        return HrToAl(control->Start(startValue));
    }
    if (m_NativeEventType == THORN_TYPE_START_PSYS)
    {
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary == nullptr || primary->GetPsysControl() == nullptr)
            return 0;
        return HrToAl(primary->GetPsysControl()->Start());
    }
    if (&m_Desc == &m_FloorDesc.common)
        return StartFloorHeightAnim(scene);
    if (&m_Desc == &m_ReverbDesc.common)
        return StartReverbPropAnim(scene);
    if (&m_Desc == &m_FogDesc.common)
        return StartFogPropAnim(scene);
    if (&m_Desc == &m_PsysPropDesc.common)
        return StartPsysPropAnim(scene);
    if (&m_Desc == &m_AudioPropDesc.common)
        return StartAudioPropAnim(scene);
    // Port-only check: the original has no such report, and the scene loop rejects event types
    // outside 1..19 before it calls Start, so the scene loop never reaches this branch.
    if (m_Type < THORN_EVENT_TYPE_MIN || m_Type > THORN_EVENT_TYPE_MAX)
    {
        ThornFdump("Start attempted on event with unknown type\n");
        return 0;
    }
    if (m_Type == THORN_TYPE_USER_EVENT)
    {
        ApplyEndTime(this);
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary == nullptr || primary->GetUserEventControl() == nullptr)
            return 0;
        IUserEventControl* control = primary->GetUserEventControl();
        // Retail passes event +0x28 directly, not through the GetDesc virtual.
        return HrToAl(control->StartUserEvent(&m_UserEventDesc));
    }
    if (m_Type == THORN_TYPE_CAMERA_PROP_ANIM)
        return StartCameraPropAnim(scene);
    if (m_Type == THORN_TYPE_SPATIAL_PROP_ANIM)
        return StartSpatialPropAnim(scene);
    if (m_Type == THORN_TYPE_ATTACH_ENTITY)
        return StartAttachEntity(scene);
    if (scene == nullptr)
        return 0;

    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    CThornEntity* secondary = nullptr;
    if (m_SecondaryIndex >= 0)
        secondary = scene->EntityAt(m_SecondaryIndex);

    if (m_Type == THORN_TYPE_SET_CAMERA)
        return StartSetCamera(scene);

    if (m_Type == THORN_TYPE_PATH_ANIM)
    {
        // LAB_06f45160: only the percent delta and end time; the parent Csys
        // is not touched.
        m_PercentDelta = m_StopPercent - m_StartPercent;
        ApplyEndTime(this);
        return 1;
    }

    if (m_Type == THORN_TYPE_START_MOTION)
    {
        ApplyEndTime(this);
        if (primary == nullptr || primary->GetCompoundControl() == nullptr)
            return 0;
        // LAB_06f43cd0: slot 3 with event +0x28, the whole motion descriptor.
        return HrToAl(primary->GetCompoundControl()->StartMotion(GetDesc()));
    }

    if (m_Type == THORN_TYPE_START_SOUND)
    {
        ApplyEndTime(this);
        if (primary == nullptr || primary->GetSoundControl() == nullptr)
            return 0;
        return HrToAl(primary->GetSoundControl()->StartSound(GetDesc(), timeMs));
    }

    if (m_Type == THORN_TYPE_LIGHT_PROP_ANIM)
    {
        // LAB_06f456e0: GET into the entity blob, copy 0x24 dwords -> event +0xe8.
        if (primary != nullptr && (primary->GetType() == THORN_ENTITY_LIGHT ||
                                   primary->GetType() == THORN_ENTITY_SCENE))
        {
            primary->CaptureLightProps(&m_LightCapture);
            primary->UnpackLightProps(&m_LightCapture);
        }
        ApplyEndTime(this);
        return 1;
    }

    if (m_Type == THORN_TYPE_SUBTITLE)
    {
        ISubtitleControl* sub = SubtitleOf(primary);
        if (sub != nullptr)
            sub->ShowSubtitle(m_Strid);
        ApplyEndTime(this);
        return 1;
    }

    if (m_Type == THORN_TYPE_CONNECT_HARDPOINTS)
    {
        ApplyEndTime(this);
        if (primary == nullptr || primary->GetCompoundControl() == nullptr)
            return 0;
        return HrToAl(primary->GetCompoundControl()->ConnectHardpoints(GetDesc()));
    }

    if (m_Type == THORN_TYPE_START_IK)
    {
        // LAB_06f44140: both lookups + IIKControl; inverse after the hardpoint;
        // FUN_06f2e440; forward Csys; slot 3. Returns 0 on a miss.
        ApplyEndTime(this);
        if (primary == nullptr || secondary == nullptr || primary->GetIkControl() == nullptr)
            return 0;
        Vector pos;
        Matrix orient;
        BuildIkPose(this, primary, &secondary, &pos, &orient);
        // Event +0x28: the descriptor, IK fields included.
        return HrToAl(primary->GetIkControl()->StartIk(GetDesc(), &pos, &orient));
    }

    if (m_Type == THORN_TYPE_START_PSYS)
    {
        // LAB_06f48760 is the one retail Start without the end-time prologue:
        // EndTimeMs stays as ApplyDesc (FUN_06f48700) left it, StartTime +
        // DurationMs, so a START_PSYS with USE_SCRIPT_DURATION ends at its own
        // start time rather than running unbounded. Retail quirk, kept.
        if (primary == nullptr || primary->GetPsysControl() == nullptr)
            return 0;
        return HrToAl(primary->GetPsysControl()->Start());
    }

    if (m_Type != THORN_TYPE_REVERB_PROP_ANIM)
        return 0;

    // LAB_06f491e0: type 9 GET slot 4; NULL control -> 0, 0, 1.0, 1.0.
    if (primary != nullptr && primary->GetType() == THORN_ENTITY_SCENE)
    {
        if (primary->GetReverbControl() != nullptr)
        {
            primary->GetReverbControl()->GetReverb(&m_ReverbCapture[0], &m_ReverbCapture[1],
                                              &m_ReverbCapture[2], &m_ReverbCapture[3]);
        }
        else
        {
            BitCopy(m_ReverbCapture[0], 0u); // the environment id slot holds integer bits
            m_ReverbCapture[1] = 0.0f;
            m_ReverbCapture[2] = 1.0f;
            m_ReverbCapture[3] = 1.0f;
        }
    }
    ApplyEndTime(this);
    return 1;

}

void CThornEvent::DispatchSubtitleControl(ThornScene* scene, bool show)
{
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    ISubtitleControl* control = SubtitleOf(primary);
    if (control == nullptr)
        return;

    if (show)
        control->ShowSubtitle(m_Strid);
    else
        control->HideSubtitle(m_Strid);
}

unsigned char CThornEvent::Stop(ThornScene* scene)
{
    // Dispatch on the constructed type: retail's vtable does not follow Type.
    switch (m_NativeEventType)
    {
    case THORN_TYPE_START_MOTION:
    case THORN_TYPE_START_SOUND:
    case THORN_TYPE_START_IK:
    case THORN_TYPE_CONNECT_HARDPOINTS:
    case THORN_TYPE_START_SUB_SCENE:
    case THORN_TYPE_START_PSYS:
    {
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary == nullptr)
            return 0;
        switch (m_NativeEventType)
        {
        case THORN_TYPE_START_MOTION:
            if (primary->GetCompoundControl() != nullptr)
            {
                ICompoundControl* control = primary->GetCompoundControl();
                PackMotionDesc();
                control->StopMotion(&m_MotionDesc.common);
            }
            break;
        case THORN_TYPE_START_SOUND:
            if (primary->GetSoundControl() != nullptr)
                primary->GetSoundControl()->StopSound(&m_Desc);
            break;
        case THORN_TYPE_START_IK:
            // The secondary lookup comes first, even for negative keys.
            if (scene->EntityAt(m_SecondaryIndex) != nullptr && primary->GetIkControl() != nullptr)
            {
                IIKControl* control = primary->GetIkControl();
                PackIkDesc();
                control->StopIk(&m_IkDesc.common);
            }
            break;
        case THORN_TYPE_CONNECT_HARDPOINTS:
            if (primary->GetCompoundControl() != nullptr)
            {
                ICompoundControl* control = primary->GetCompoundControl();
                PackConnectDesc();
                control->DisconnectHardpoints(&m_ConnectDesc.common);
            }
            break;
        case THORN_TYPE_START_SUB_SCENE:
            if (primary->GetScriptControl() != nullptr)
                primary->GetScriptControl()->Stop();
            break;
        case THORN_TYPE_START_PSYS:
            if (primary->GetPsysControl() != nullptr)
                primary->GetPsysControl()->StopEffect();
            break;
        }
        return 0;
    }
    case THORN_TYPE_SUBTITLE:
        DispatchSubtitleControl(scene, false);
        return 0;
    }

    // These Stop slots return 0 without touching the scene: FOG LAB_06f4a6b0,
    // REVERB LAB_06f4a6e0, CAMERA LAB_06f4a520, LIGHT LAB_06f4a4f0, SET
    // MONITOR LAB_06f4a480.
    if (&m_Desc == &m_FogDesc.common)
        return 0;
    if (&m_Desc == &m_ReverbDesc.common)
        return 0;
    if (&m_Desc == &m_CameraDesc.common)
        return 0;
    if (&m_Desc == &m_LightDesc.common)
        return 0;
    if (&m_Desc == &m_SetCameraDesc)
        return 0;
    if (&m_Desc == &m_AudioPropDesc.common)
        return 0;
    if (m_Type == THORN_TYPE_USER_EVENT)
    {
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary != nullptr && primary->GetUserEventControl() != nullptr)
        {
            IUserEventControl* control = primary->GetUserEventControl();
                control->StopUserEvent(&m_UserEventDesc);
        }
        return 0;
    }
    if (scene == nullptr)
        return 0;
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);

    if (m_Type == THORN_TYPE_START_MOTION && primary != nullptr && primary->GetCompoundControl() != nullptr)
        primary->GetCompoundControl()->StopMotion(GetDesc());
    else if (m_Type == THORN_TYPE_START_SOUND && primary != nullptr && primary->GetSoundControl() != nullptr)
        primary->GetSoundControl()->StopSound(&m_Desc);
    else if (m_Type == THORN_TYPE_START_SUB_SCENE && primary != nullptr &&
             primary->GetScriptControl() != nullptr)
        primary->GetScriptControl()->Stop();
    else if (m_Type == THORN_TYPE_START_PSYS && primary != nullptr && primary->GetPsysControl() != nullptr)
        primary->GetPsysControl()->StopEffect();
    else if (m_Type == THORN_TYPE_CONNECT_HARDPOINTS && primary != nullptr &&
             primary->GetCompoundControl() != nullptr)
    {
        primary->GetCompoundControl()->DisconnectHardpoints(GetDesc());
    }
    else if (m_Type == THORN_TYPE_START_IK && primary != nullptr && primary->GetIkControl() != nullptr)
    {
        // LAB_06f44860: both indices must resolve before IIKControl slot 4;
        // a missing secondary silently skips the stop.
        if (m_SecondaryIndex >= 0 && scene->EntityAt(m_SecondaryIndex) != nullptr)
            primary->GetIkControl()->StopIk(GetDesc());
    }
    else if (m_Type == THORN_TYPE_SUBTITLE)
    {
        ISubtitleControl* sub = SubtitleOf(primary);
        if (sub != nullptr)
            sub->HideSubtitle(m_Strid);
    }
    return 0;
}

unsigned char CThornEvent::TickCameraPropAnim(int timeMs, ThornScene* scene)
{
    if (m_CamMask != 0)
    {
        float targetValues[4];
        for (int index = 0; index < 4; ++index)
            targetValues[index] = m_CamTarget[index];
        // Only -1 skips; any other signed ID goes through the lookup.
        if (m_SecondaryIndex != -1)
        {
            CThornEntity* secondary = scene->EntityAt(m_SecondaryIndex);
            if (secondary != nullptr && secondary->GetType() == THORN_ENTITY_CAMERA)
                secondary->CaptureCameraProps(targetValues);
        }
        CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
        if (primaryEntry != nullptr)
        {
            ThornExtendedProgress progress;
            // Period-aware progress, whatever Type says by now.
            EvaluateProgressExtended(timeMs, &progress, false);
            // The entry found before the curve callback is reread after it
            // (no fresh lookup); the primary's runtime cache is used, no GET.
            CThornEntity* primary = *primaryEntry;
            float resultValues[4];
            for (int index = 0; index < 4; ++index)
                resultValues[index] = primary->GetCameraRuntimeProps()[index];
            InterpolateCameraProps(resultValues, targetValues, m_CamCapture, &progress, m_CamMask);
            primary->ApplyCameraProps(resultValues);
        }
    }
    return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
}

unsigned char CThornEvent::TickPsysPropAnim(int timeMs, ThornScene* scene)
{
    // LAB_06f48a40: the secondary's runtime sparam is read (no GetSparam)
    // before the primary lookup and the curve callback.
    if (m_PsysMask != 0)
    {
        float target;
        target = m_SparamTarget;
        if (m_SecondaryIndex != -1)
        {
            CThornEntity* secondary = scene->EntityAt(m_SecondaryIndex);
            if (secondary != nullptr && secondary->GetType() == THORN_ENTITY_PSYS)
                target = secondary->GetPsysRuntimeSparam();
        }
        CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
        if (primaryEntry != nullptr)
        {
            ThornExtendedProgress progress;
            EvaluateProgressExtended(timeMs, &progress, false);
            float scale;
            StoreAnimTValue(&progress, &scale);
            // The primary's type and cache are read after the curve call.
            if ((*primaryEntry)->GetType() == THORN_ENTITY_PSYS)
            {
                CThornEntity* primary = *primaryEntry;
                float result;
                result = primary->GetPsysRuntimeSparam();
                if ((m_PsysMask & THORN_PSYS_BIT_SPARAM) != 0)
                {
                    result = (target - m_SparamCapture) * scale + m_SparamCapture;
                }
                primary->ApplyPsysSparam(&result);
            }
        }
    }
    return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
}

unsigned char CThornEvent::TickLightPropAnim(int timeMs, ThornScene* scene)
{
    // LAB_06f45890: a zero mask skips all lookups and the curve.
    if (m_LightMask == 0)
        return RetailStillRunningPredicate(timeMs, m_EndTimeMs);

    ThornLightProps target;
    target = m_LightTarget;
    if (m_SecondaryIndex != -1)
    {
        CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
        if (secondaryEntry != nullptr)
        {
            if ((*secondaryEntry)->GetType() == THORN_ENTITY_LIGHT)
            {
                target = (*secondaryEntry)->RefreshLightProps();
            }
            else if ((*secondaryEntry)->GetType() == THORN_ENTITY_SCENE)
            {
                CThornEntity* secondary = *secondaryEntry;
                secondary->RefreshSceneAmbient();
                // Retail keeps color 2 in EBX rather than in the target copy;
                // all three feed the colour interpolation either way.
                std::memcpy(target.color, secondary->GetLiveSceneBlob(), sizeof(target.color));
            }
        }
    }

    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr)
    {
        ThornExtendedProgress progress;
        EvaluateProgressExtended(timeMs, &progress, false);
        float u;
        StoreAnimTValue(&progress, &u);

        ThornLightProps output = {};
        if ((*primaryEntry)->GetType() == THORN_ENTITY_LIGHT)
            output = (*primaryEntry)->GetLightEntityDescriptor();
        else if ((*primaryEntry)->GetType() == THORN_ENTITY_SCENE)
        {
            // Only the three colour words reach the scene sink; the rest is
            // zeroed here instead of retail's stack garbage.
            std::memcpy(output.color, (*primaryEntry)->GetLiveSceneBlob(), sizeof(output.color));
        }
        EvalLightProps(&output, &m_LightCapture, &target, &m_LightMask, &u);
        if ((*primaryEntry)->GetType() == THORN_ENTITY_LIGHT)
            (*primaryEntry)->ApplyLightProps(&output);
        else if ((*primaryEntry)->GetType() == THORN_ENTITY_SCENE)
        {
            unsigned int sceneSnapshot[15];
            std::memcpy(sceneSnapshot, (*primaryEntry)->GetLiveSceneBlob(), sizeof(sceneSnapshot));
            std::memcpy(sceneSnapshot, output.color, sizeof(output.color));
            // Retail passes -1 for both remaining arguments; the third is unused.
            (*primaryEntry)->ApplySceneBlob(sceneSnapshot, 0xff);
        }
    }
    return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
}

unsigned char CThornEvent::TickSpatialPropAnim(int timeMs, ThornScene* scene)
{
    // LAB_06f46a40: a zero mask skips the progress call and lookups. SPATIAL's
    // progress slot (LAB_06f47110) does not follow Type.
    if (m_SpatialMask == 0)
        return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
    ThornExtendedProgress progress;
    EvaluateProgressExtended(timeMs, &progress, false);
    float u;
    float scale;
    SpatialWrapScale(&m_SpatialWrapLast, &progress, &u, &scale);
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr)
    {
        // The position is copied to +0xdc before the orientation getter.
        CThornEntity* primary = *primaryEntry;
        m_CapturePos = *primary->InnerGetPos();
        primary = *primaryEntry;
        const Matrix* primaryOrientation = primary->InnerGetOrient();
        CI3DMathEngine* math = AcquireSceneEventMathEngine();
        SpatialMatrixToQuaternion(math, m_CaptureQuat, primaryOrientation);

        // The index is reread after the primary math callback.
        CThornEntity** secondaryEntry = m_SecondaryIndex != -1 ? scene->FindEntityEntry(m_SecondaryIndex) : nullptr;
        if (secondaryEntry != nullptr)
        {
            CThornEntity* secondary = *secondaryEntry;
            m_TargetPos = *secondary->InnerGetPos();
            secondary = *secondaryEntry;
            const Matrix* secondaryOrientation = secondary->InnerGetOrient();
            math = AcquireSceneEventMathEngine();
            SpatialMatrixToQuaternion(math, m_TargetQuat, secondaryOrientation);
            if (m_TargetPart != nullptr && m_TargetType != 0)
            {
                const int secondaryType = (*secondaryEntry)->GetType();
                // The name is reread after the type getter.
                const char* partName = m_TargetPart;
                if (partName != nullptr &&
                    (secondaryType == THORN_ENTITY_COMPOUND || secondaryType == THORN_ENTITY_DEFORMABLE))
                {
                    ICompoundControl* compound = (*secondaryEntry)->GetCompoundControl();
                    if (compound != nullptr)
                    {
                        Transform hpXform;
                        InitializeEventFrameWords(&hpXform.rotation);
                        std::memset(&hpXform.translation, 0, sizeof(float) * 3);
                        compound->GetHardpointXform(m_TargetType, partName, &hpXform);
                        const ThornCsys* parent = m_ParentCsys;
                        if (parent != nullptr)
                            MulXformByInverseCsys(parent, &hpXform);
                        // All 12 words are copied and the quaternion rebuilt
                        // even without a parent; the Genresult is ignored.
                        m_TargetOrient = hpXform.rotation;
                        m_TargetPos = hpXform.translation;
                        math = AcquireSceneEventMathEngine();
                        SpatialMatrixToQuaternion(math, m_TargetQuat, &m_TargetOrient);
                    }
                }
            }
        }

        if ((m_SpatialMask & THORN_SPATIAL_BIT_POS) != 0)
        {
            Vector pos;
            LerpSpatialPosition(&pos, &m_CapturePos, &m_TargetPos, &scale);
            (*primaryEntry)->InnerSetPos(&pos);
        }

        // Independent tests: with both bits set the orientation is written,
        // then overwritten by the axis rotation.
        if ((m_SpatialMask & THORN_SPATIAL_BIT_ORIENT) != 0)
        {
            Quaternion quat;
            Matrix orient;
            SlerpQuat4(&quat, m_CaptureQuat, m_TargetQuat, &scale);
            Quat4ToMat9(&orient, &quat);
            (*primaryEntry)->InnerSetOrient(&orient);
        }
        if ((m_SpatialMask & THORN_SPATIAL_BIT_AXIS_ROT) != 0)
        {
            Matrix orient;
            const int axisID = m_AxisRotAxis;
            float deltaDeg;
            AccumulateAxisDelta(&u, &m_AxisRotAngle, &m_AxisRotApplied, &deltaDeg);
            ApplyAxisRotFpu(&orient, m_CaptureQuat, axisID, &deltaDeg);
            (*primaryEntry)->InnerSetOrient(&orient);
        }
    }
    return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
}

unsigned char CThornEvent::TickAttachEntity(int timeMs, ThornScene* scene)
{
    // LAB_06f47c30: no progress/curve call on this tick.
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
    CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
    if (secondaryEntry == nullptr)
        return RetailStillRunningPredicate(timeMs, m_EndTimeMs);

    Transform child;
    TransformSetIdentity(child);
    CThornEntity* secondary = *secondaryEntry;
    Copy3(&child.translation, secondary->InnerGetPos());
    secondary = *secondaryEntry;
    Copy9(&child.rotation, secondary->InnerGetOrient());
    if (m_TargetPart != nullptr && m_TargetType != 0)
    {
        const int secondaryType = (*secondaryEntry)->GetType();
        if (secondaryType == THORN_ENTITY_COMPOUND || secondaryType == THORN_ENTITY_DEFORMABLE)
        {
            ICompoundControl* compound = (*secondaryEntry)->GetCompoundControl();
            if (compound != nullptr)
            {
                // Unlike SPATIAL there is no second part-name null test.
                compound->GetHardpointXform(m_TargetType, m_TargetPart, &child);
                const ThornCsys* parent = m_ParentCsys;
                if (parent != nullptr)
                    MulXformByInverseCsys(parent, &child);
            }
        }
    }
    if ((m_Desc.flags & THORN_FLAG_PARENT_CHILD) != 0)
    {
        Transform result;
        SceneMathMulTransform(AcquireSceneEventMathEngine(), &result, &child, &m_AttachXform);
        if ((m_Desc.flags & THORN_FLAG_POSITION) != 0)
            (*primaryEntry)->InnerSetPos(&result.translation);
        if ((m_Desc.flags & THORN_FLAG_ORIENTATION) != 0)
            (*primaryEntry)->InnerSetOrient(&result.rotation);
    }
    else
    {
        if ((m_Desc.flags & THORN_FLAG_POSITION) != 0)
        {
            Vector offset;
            Copy3(&offset, &m_PathOffset);
            if ((m_Desc.flags & THORN_FLAG_ENTITY_RELATIVE) != 0)
            {
                Vector rotated;
                SceneMathRotate(AcquireSceneEventMathEngine(), &rotated, &child, &offset);
                Copy3(&offset, &rotated);
            }
            Vector position;
            AddAttachOffset(&position, &child.translation, &offset, true);
            (*primaryEntry)->InnerSetPos(&position);
        }
        if ((m_Desc.flags & THORN_FLAG_ORIENTATION) != 0)
        {
            if ((m_Desc.flags & THORN_FLAG_ORIENT_RELATIVE) != 0)
            {
                Transform result;
                SceneMathMulTransform(AcquireSceneEventMathEngine(), &result, &child, &m_AttachXform);
                (*primaryEntry)->InnerSetOrient(&result.rotation);
            }
            else
                (*primaryEntry)->InnerSetOrient(&child.rotation);
        }
        else if ((m_Desc.flags & THORN_FLAG_LOOK_AT) != 0)
        {
            Vector offset;
            Copy3(&offset, &m_PathOffset);
            if ((m_Desc.flags & THORN_FLAG_ENTITY_RELATIVE) != 0)
            {
                Vector rotated;
                SceneMathRotate(AcquireSceneEventMathEngine(), &rotated, &child, &offset);
                Copy3(&offset, &rotated);
            }
            Vector target;
            AddAttachOffset(&target, &child.translation, &offset, false);
            // The entity's relative position getter, parent inverse included.
            CThornEntity* primary = *primaryEntry;
            const Vector* primaryPosition = primary->InnerGetPos();
            Vector direction;
            if (BuildAttachLookDirection(&direction, &target, primaryPosition))
            {
                Matrix orientation;
                BuildAxisFrame(&orientation, &direction, (unsigned)m_LookAtFrontAxis,
                               (unsigned)m_LookAtUpAxis, m_SceneFrontAxis, m_SceneUpAxis);
                (*primaryEntry)->InnerSetOrient(&orientation);
            }
        }
    }
    return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
}

// LAB_06f451a0: the secondary is captured before the progress call; the
// primary is reread from its entry after each callback.
unsigned char CThornEvent::TickPathAnim(int timeMs, ThornScene* scene)
{
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
    CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
    if (secondaryEntry == nullptr)
        return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
    CThornEntity* secondary = *secondaryEntry;
    if (secondary->GetMotionPath() == nullptr)
        return RetailStillRunningPredicate(timeMs, m_EndTimeMs);

    // PATH's progress slot is FUN_06f454f0; its extended result is stored once.
    const float percent = EvaluateControlBackedCurve(m_PercentDelta, timeMs);
    Vector position;
    Matrix orientation;
    CThornEntity* primary = *primaryEntry;
    Copy3(&position, primary->InnerGetPos());
    primary = *primaryEntry;
    Copy9(&orientation, primary->InnerGetOrient());

    Vector pathVector;
    if ((m_Desc.flags & THORN_FLAG_POSITION) != 0 &&
        secondary->GetMotionPath()->GetPositionAt(percent, &pathVector) == GR_OK)
    {
        Transform pathXform;
        TransformSetIdentity(pathXform);
        Copy9(&pathXform.rotation, secondary->InnerGetOrient());
        Copy3(&pathXform.translation, secondary->InnerGetPos());
        Vector offsetPosition;
        // Offsets are read after both getters; Z/Y/X stores.
        AddAttachOffset(&offsetPosition, &pathVector, &m_PathOffset, true);
        Vector worldPosition;
        CI3DMathEngine* math = AcquireSceneEventMathEngine();
        SceneMathTransform(math, &worldPosition, &pathXform, &offsetPosition);
        Copy3(&position, &worldPosition);
    }
    if ((m_Desc.flags & THORN_FLAG_ORIENTATION) != 0)
    {
        if ((m_Desc.flags & THORN_FLAG_LOOK_AT) != 0)
        {
            if (secondary->GetMotionPath()->GetTangentAt(percent, &pathVector) == GR_OK)
            {
                Transform pathXform;
                TransformSetIdentity(pathXform);
                Copy9(&pathXform.rotation, secondary->InnerGetOrient());
                Vector rotated;
                CI3DMathEngine* math = AcquireSceneEventMathEngine();
                SceneMathRotate(math, &rotated, &pathXform, &pathVector);
                Copy3(&pathVector, &rotated);
                BuildAxisFrame(&orientation, &pathVector,
                               (unsigned)m_LookAtFrontAxis,
                               (unsigned)m_LookAtUpAxis, m_SceneFrontAxis, m_SceneUpAxis);
            }
        }
        else
        {
            Quaternion quaternionWords;
            if (secondary->GetMotionPath()->GetOrientationAt(percent, &quaternionWords) == GR_OK)
            {
                Quaternion quat;
                quat = quaternionWords;
                Matrix pathMatrix;
                CI3DMathEngine* math = AcquireSceneEventMathEngine();
                math->QuaternionToMatrix(pathMatrix, quat);
                // The getter's result pointer is kept across the next acquire.
                const Matrix* secondaryMatrix = secondary->InnerGetOrient();
                math = AcquireSceneEventMathEngine();
                Matrix combined;
                SceneMathMulMatrix(math, &combined, secondaryMatrix, &pathMatrix);
                Copy9(&orientation, &combined);
            }
        }
    }
    (*primaryEntry)->InnerSetOrient(&orientation);
    (*primaryEntry)->InnerSetPos(&position);
    return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
}

unsigned char CThornEvent::TickFloorHeightAnim(int timeMs, ThornScene* scene)
{
    // FLOOR's progress slot does not follow Type.
    ThornExtendedProgress progress;
    EvaluateProgressExtended(timeMs, &progress, false);
    float scale;
    FloorWrapScale(this, &progress, &scale);
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    if (primary != nullptr)
    {
        ICompoundControl* captureControl = primary->GetCompoundControl();
        if (captureControl != nullptr)
            captureControl->GetFloorHeight(&m_FloorCapture);
        else
            m_FloorCapture = primary->GetFloorHeight();
        // The secondary ID is read after the primary GET callback.
        if (m_SecondaryIndex != -1)
        {
            CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
            if (secondaryEntry != nullptr)
            {
                CThornEntity* secondary = *secondaryEntry;
                m_FloorTarget = secondary->InnerGetPos()->y;
                if (m_TargetPart != nullptr && m_TargetType != 0)
                {
                    const int secondaryType = (*secondaryEntry)->GetType();
                    if (m_TargetPart != nullptr &&
                        (secondaryType == THORN_ENTITY_COMPOUND || secondaryType == THORN_ENTITY_DEFORMABLE))
                    {
                        ICompoundControl* hardpointControl = (*secondaryEntry)->GetCompoundControl();
                        if (hardpointControl != nullptr)
                        {
                            Transform hardpoint;
                            MatrixSetIdentity(hardpoint.rotation);
                            std::memset(&hardpoint.translation, 0, 3 * sizeof(float));
                            hardpointControl->GetHardpointXform(m_TargetType, m_TargetPart, &hardpoint);
                            // One parent read serves both math calls.
                            const ThornCsys* parent = m_ParentCsys;
                            if (parent != nullptr)
                                TransformFloorHardpoint(parent, &hardpoint);
                            m_FloorTarget = hardpoint.translation.y;
                        }
                    }
                }
            }
        }
        // Retail keeps the primary pointer from before the callbacks.
        ICompoundControl* outputControl = primary->GetCompoundControl();
        if (outputControl != nullptr)
        {
            float height;
            InterpolateFloorHeight(&m_FloorCapture, &m_FloorTarget, &scale, &height);
            ThornSetFloorHeight(outputControl, &height);
            primary->SetFloorHeight(height);
        }
    }
    return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
}

unsigned char CThornEvent::StillRunning(int timeMs, ThornScene* scene)
{
    const int eventType = m_NativeEventType != 0 ? m_NativeEventType : m_Type;
    if (eventType == THORN_TYPE_LIGHT_PROP_ANIM)
        return TickLightPropAnim(timeMs, scene);
    if (eventType == THORN_TYPE_START_IK)
    {
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary != nullptr)
        {
            CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
            if (secondaryEntry != nullptr && primary->GetIkControl() != nullptr)
            {
                Vector pos;
                Matrix orient;
                BuildIkPose(this, primary, secondaryEntry, &pos, &orient);
                PackIkDesc();
                primary->GetIkControl()->UpdateIk(&m_IkDesc.common, &pos, &orient);
            }
        }
        return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
    }
    // These tick slots only test the end time (LAB_06f43d50 etc.): no lookup,
    // no curve call.
    if (eventType == THORN_TYPE_START_MOTION || eventType == THORN_TYPE_START_SOUND ||
        eventType == THORN_TYPE_CONNECT_HARDPOINTS || eventType == THORN_TYPE_START_SUB_SCENE ||
        eventType == THORN_TYPE_START_PSYS || eventType == THORN_TYPE_SUBTITLE)
        return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
    // LAB_06f44d30: USER_EVENT's tick only tests the end time.
    if (m_UserDescriptorOwner)
        return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
    // LAB_06f44fb0: SET MONITOR is one-shot; its tick returns 0.
    if (&m_Desc == &m_SetCameraDesc)
        return 0;
    if (m_FloorEventOwner)
        return TickFloorHeightAnim(timeMs, scene);
    if (&m_Desc == &m_ReverbDesc.common)
        return TickReverbPropAnim(timeMs, scene);
    if (&m_Desc == &m_FogDesc.common)
        return TickFogPropAnim(timeMs, scene);
    if (&m_Desc == &m_PsysPropDesc.common)
        return TickPsysPropAnim(timeMs, scene);
    if (&m_Desc == &m_AudioPropDesc.common)
        return TickAudioPropAnim(timeMs, scene);
    if (m_Type == THORN_TYPE_CAMERA_PROP_ANIM)
        return TickCameraPropAnim(timeMs, scene);
    if (m_Type == THORN_TYPE_PSYS_PROP_ANIM)
        return TickPsysPropAnim(timeMs, scene);
    if (m_Type == THORN_TYPE_SPATIAL_PROP_ANIM)
        return TickSpatialPropAnim(timeMs, scene);
    if (m_Type == THORN_TYPE_ATTACH_ENTITY)
        return TickAttachEntity(timeMs, scene);
    if (m_Type == THORN_TYPE_PATH_ANIM)
        return TickPathAnim(timeMs, scene);
    if (scene != nullptr)
    {
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        CThornEntity* secondary = m_SecondaryIndex >= 0 ? scene->EntityAt(m_SecondaryIndex) : nullptr;
        // FOG skips the curve callback when its mask is zero.
        const bool skipCurve = m_Type == THORN_TYPE_FOG_PROP_ANIM &&
            (m_FogMask == 0 || primary == nullptr);
        ThornExtendedProgress progress;
        float u = 0.0f;
        if (!skipCurve)
        {
            EvaluateAnimT(this, timeMs, &progress);
            u = StoreAnimT(&progress);
        }

        if (m_Type == THORN_TYPE_START_IK && primary != nullptr && secondary != nullptr &&
                 primary->GetIkControl() != nullptr)
        {
            // LAB_06f444f0: same pose build as Start; IIKControl slot 5.
            Vector pos;
            Matrix orient;
            BuildIkPose(this, primary, &secondary, &pos, &orient);
            primary->GetIkControl()->UpdateIk(GetDesc(), &pos, &orient);
        }
        else if (m_Type == THORN_TYPE_REVERB_PROP_ANIM && m_ReverbMask != 0 && primary != nullptr &&
                 primary->GetReverbControl() != nullptr && primary->GetType() == THORN_ENTITY_SCENE)
        {
            // LAB_06f49290: no secondary; environment snaps at U >= 1; bits 2/4/8 lerp.
            float to[4];
            std::memcpy(to, &m_ReverbTarget, sizeof(to));
            float out[4];
            out[0] = m_ReverbCapture[0];
            out[1] = m_ReverbCapture[1];
            out[2] = m_ReverbCapture[2];
            out[3] = m_ReverbCapture[3];
            if (u >= 1.0f && (m_ReverbMask & THORN_REVERB_BIT_ENVIRONMENT) != 0)
                out[0] = to[0];
            if ((m_ReverbMask & THORN_REVERB_BIT_VOLUME) != 0)
                out[1] = m_ReverbCapture[1] + (to[1] - m_ReverbCapture[1]) * u;
            if ((m_ReverbMask & THORN_REVERB_BIT_DECAY) != 0)
                out[2] = m_ReverbCapture[2] + (to[2] - m_ReverbCapture[2]) * u;
            if ((m_ReverbMask & THORN_REVERB_BIT_DAMPING) != 0)
                out[3] = m_ReverbCapture[3] + (to[3] - m_ReverbCapture[3]) * u;
            primary->GetReverbControl()->SetReverb(BitCast<unsigned int>(out[0]), out[1], out[2], out[3]);
        }

    }

    return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
}
