// The Thorn event class: construction and teardown, the connect-string storage, the Start
// handlers for event types 1 to 19, and the Tick and reset handlers that play an event back.
//
// CThornEvent and ThornConnectString are declared in ThornScene.h. The animation, csys and light
// helpers the handlers share with the entity and scene code are in ThornSceneInternal.h.
//
// Retail: Thorn.dll, the event class of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "readfile.h"
#include "ThornControlCalls.h"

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
#include "bit_cast.h"

namespace
{
    unsigned int g_NextEventID = 0; // DAT_06f61e24: module lifetime, wrapping counter.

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
            fld dword ptr [ecx+8]
            fld dword ptr [ecx+4]
            fld dword ptr [ecx]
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
            fmul dword ptr [eax]
            fstp dword ptr [eax]
            fld st(0)
            fmul dword ptr [eax+4]
            fstp dword ptr [eax+4]
            fmul dword ptr [eax+8]
            fstp dword ptr [eax+8]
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
            fld dword ptr [ecx+8]
            fld dword ptr [ecx+4]
            fld dword ptr [ecx]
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
            fld dword ptr [eax]
            fmul st(0), st(1)
            fstp dword ptr [eax]
            fld dword ptr [eax+4]
            fmul st(0), st(1)
            fstp dword ptr [eax+4]
            fld dword ptr [eax+8]
            fmul st(0), st(1)
            fstp dword ptr [eax+8]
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

    void PackEntityLightProps(ThornLightProps* out, const CThornEntity* entity)
    {
        std::memset(out, 0, sizeof(*out));
        if (entity == nullptr)
            return;
        if (entity->m_Snap.type == THORN_ENTITY_SCENE || entity->m_Snap.type == THORN_ENTITY_SUB_SCENE)
        {
            out->color[0] = entity->m_SceneAmbient[0];
            out->color[1] = entity->m_SceneAmbient[1];
            out->color[2] = entity->m_SceneAmbient[2];
            return;
        }
        out->color[0] = (int)entity->m_LightColor[0];
        out->color[1] = (int)entity->m_LightColor[1];
        out->color[2] = (int)entity->m_LightColor[2];
        Copy3(&out->direction, &entity->m_LightDirection);
        out->rangeTemp = entity->m_LightRange;
        out->range = entity->m_LightRange;
        out->cutoffTemp = entity->m_LightCutoff;
        out->cutoff = entity->m_LightCutoff;
        out->on = entity->m_LightOn;
        out->infinite = entity->m_LightInfinite;
        out->type = entity->m_LightType;
        Copy3(out->diffuse, entity->m_LightDiffuse);
        out->diffuse[3] = 1.0f;
        Copy3(out->specular, entity->m_LightSpecular);
        out->specular[3] = 1.0f;
        Copy3(out->ambient, entity->m_LightAmbient);
        out->ambient[3] = 1.0f;
        Copy3(out->atten, entity->m_LightAtten);
        out->theta = entity->m_LightTheta;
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

    // Control calls go through the typed interfaces in src/include/thorn_controls.h.

    void IdentityQuat4(Quaternion& output)
    {
        output.w = 1.0f;
        output.x = 0.0f;
        output.y = 0.0f;
        output.z = 0.0f;
    }

    // SPATIAL: math +0x50 writes straight into the event-owned destination, so
    // a later FP exception leaves the components already written.
    void SpatialMatrixToQuaternion(CI3DMathEngine* math, Quaternion& destination, const void* source)
    {
        Matrix matrixInput;
        std::memcpy(&matrixInput, source, sizeof(matrixInput));
        math->MatrixToQuaternion(destination, matrixInput);
    }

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

    // FUN_06f43140(mask): IFogControl from packed +0x138. Bits 1 / 0xA / 0x70 / 4.
    void ApplySceneFog(CThornEntity* entity, unsigned char mask)
    {
        if (entity->m_FogControl == nullptr)
            return;
        const unsigned char* fogBytes = reinterpret_cast<const unsigned char*>(&entity->m_LiveSceneBlob[7]);
        if ((mask & THORN_FOG_BIT_ON) != 0)
            entity->m_FogControl->SetOn(fogBytes[0]);
        if ((mask & (THORN_FOG_BIT_TABLE | THORN_FOG_BIT_MODE)) != 0)
            entity->m_FogControl->SetTableMode(fogBytes[1], entity->m_LiveSceneBlob[11]);
        if ((mask & (THORN_FOG_BIT_START | THORN_FOG_BIT_END | THORN_FOG_BIT_DENSITY)) != 0)
        {
            float rangeValues[3];
            std::memcpy(rangeValues, &entity->m_LiveSceneBlob[12], sizeof(rangeValues));
            entity->m_FogControl->SetRangeValue(&rangeValues[0], &rangeValues[1], &rangeValues[2]);
        }
        if ((mask & THORN_FOG_BIT_COLOR) != 0)
        {
            // The packed block's int colour, not a float copy.
            entity->m_FogControl->SetColor(reinterpret_cast<const int*>(&entity->m_LiveSceneBlob[8]));
        }
    }

    // LAB_06f456e0 / LAB_06f45890 GET into the 0x24-dword blob, then copy.
    void CaptureLiveLightProps(CThornEntity* entity, ThornLightProps* out)
    {
        if (entity == nullptr || out == nullptr)
            return;
        if (entity->m_Snap.type == THORN_ENTITY_LIGHT)
        {
            // Retail GETs in place into the entity's persistent +0x160 blob and
            // copies all 0x24 dwords out; with no control bound the blob is
            // copied untouched. Seeding from m_LightEntityDescriptor keeps the
            // rangeTemp/cutoffTemp/Unused words that have no normalized field.
            *out = entity->m_LightEntityDescriptor;
            if (entity->m_D3DLightControl != nullptr)
            {
                // The D3DLIGHT8 that starts at Type (+0x28).
                entity->m_D3DLightControl->GetLight(&out->type);
                entity->m_D3DLightControl->GetOn(&out->on);
                entity->m_D3DLightControl->GetDirection(&out->direction);
            }
            else if (entity->m_LightControl != nullptr)
            {
                entity->m_LightControl->GetColor(out->color);
                entity->m_LightControl->GetDirection(&out->direction);
                entity->m_LightControl->GetRange(&out->rangeTemp);
                entity->m_LightControl->GetCutoff(&out->cutoffTemp);
                entity->m_LightControl->GetInfinite(&out->infinite);
                entity->m_LightControl->GetOn(&out->on);
                ConvertCompactLight(out);
            }
            entity->m_LightEntityDescriptor = *out;
            return;
        }
        if (entity->m_Snap.type == THORN_ENTITY_SCENE)
        {
            // Retail GETs the ambient (ILightControl slot 9) in place at scene
            // +0x11c and stages only those three dwords; the rest of its 0x24-
            // dword copy is uninitialized stack. Deviation: the tail is defined
            // here. Nothing reads it: the tick's SCENE sink copies only Color[0..2].
            PackEntityLightProps(out, entity);
            if (entity->m_LightControl == nullptr)
                return;

            ThornLightProps live;
            CopyLightProps(&live, out);
            entity->m_LightControl->GetColor(live.color);
            entity->m_SceneAmbient[0] = live.color[0];
            entity->m_SceneAmbient[1] = live.color[1];
            entity->m_SceneAmbient[2] = live.color[2];
            out->color[0] = live.color[0];
            out->color[1] = live.color[1];
            out->color[2] = live.color[2];
            return;
        }
        // Other entity types: retail copies nothing. Deviation: the output is
        // zeroed so callers stay deterministic.
        std::memset(out, 0, sizeof(*out));
    }

    void GetLivePose(CThornEntity* entity, Vector* pos, Matrix* orient)
    {
        Copy3(pos, &entity->m_Snap.pos);
        Copy9(orient, &entity->m_Snap.orient);
        if (entity->m_GeoControl != nullptr)
        {
            entity->m_GeoControl->GetPosition(pos);
            entity->m_GeoControl->GetOrientation(orient);
        }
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
        if (primary->m_CompoundControl != nullptr)
        {
            primary->m_CompoundControl->GetHardpointXform(THORN_TARGET_PART, event->m_EndEffector,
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
            const int secondaryType = (*secondaryEntry)->m_Snap.type;
            if (secondaryType == THORN_ENTITY_COMPOUND || secondaryType == THORN_ENTITY_DEFORMABLE)
            {
                ICompoundControl* compound = (*secondaryEntry)->m_CompoundControl;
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

    // FUN_06f423d0: GET slot 10 -> entity+0xf0, copy 8 dwords out.
    void CaptureAudioFromEntity(CThornEntity* entity, float* out8)
    {
        entity->CaptureAudioProps(out8);
    }

    // FUN_06f43560: descriptor +0xc8 is untouched; +0xd0 is runtime state.
    // Retail loads the value once with FLD and stores it with FST/FSTP
    // (docs/deviations.md, "Float copies through the x87 stack are plain
    // assignments").
    void ApplyPsysSparam(CThornEntity* entity, const float* value)
    {
        const float argument = *value;
        entity->m_PsysRuntimeSparam = argument;
        // Retail reads the control after it stores the runtime float.
        IPSysControl* control = entity->m_PsysControl;
        if (control != nullptr)
        {
            // Slot 6.
            control->SetSparam(argument);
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

    void CaptureCameraProps(CThornEntity* entity, float* out4)
    {
        if (entity->m_CameraControl != nullptr)
        {
            // FUN_06f460f0 writes GET results into the runtime cache.
            entity->m_CameraControl->GetFov(&entity->m_CameraRuntimeProps[0]);
            entity->m_CameraControl->GetNear(&entity->m_CameraRuntimeProps[1]);
            entity->m_CameraControl->GetFar(&entity->m_CameraRuntimeProps[2]);
            entity->m_CameraControl->GetAspect(&entity->m_CameraRuntimeProps[3]);
        }
        // Forward raw copy, one dword at a time (as retail).
        for (int index = 0; index < 4; ++index)
            BitCopy(out4[index], entity->m_CameraRuntimeProps[index]);
    }

    ISubtitleControl* SubtitleOf(CThornEntity* entity)
    {
        if (entity == nullptr)
            return nullptr;
        // FUN_06f49d70/06f49e20 pick the subtitle facet by entity type; other
        // types get none even if a stale pointer exists.
        const int type = entity->m_Snap.type;
        if (type != THORN_ENTITY_DEFORMABLE &&
            type != THORN_ENTITY_CAMERA && type != THORN_ENTITY_MONITOR &&
            type != THORN_ENTITY_SOUND && type != THORN_ENTITY_SCENE)
            return nullptr;
        return entity->m_SubtitleControl;
    }

    // FUN_06f415f0: append Other unless already linked; returns 1 if added.
    unsigned char AddMonitorLink(CThornEntity* self, CThornEntity* other)
    {
        ThornMonitorLinkNode* sentinel = self->m_MonitorLinks.m_Sentinel;
        ThornMonitorLinkNode* node = sentinel->next;
        while (node != sentinel)
        {
            if (node->entity == other)
                return 0;
            node = node->next;
        }
        ThornMonitorLinkNode* previous = sentinel->previous;
        node = new ThornMonitorLinkNode;
        node->next = sentinel;
        // A null tail falls back to Node itself.
        if (previous == nullptr)
            previous = node;
        node->previous = previous;
        sentinel->previous = node;
        previous->next = node;
        node->entity = other;
        ++self->m_MonitorLinks.m_Count;
        return 1;
    }
}


bool ThornConnectString::Assign(const char* source)
{
    const size_t sourceLength = std::strlen(source);
    // Retail's inline max_size/_Xlen check. Allocation is plain new[], not
    // the VC6 reference-counted std::string buffer.
    if (sourceLength > 0xfffffffd)
        throw std::length_error("Thorn descriptor string too long");
    if (sourceLength == 0)
    {
        Reset();
        return false;
    }

    if (m_Capacity > 31 || m_Capacity < sourceLength)
    {
        // Retail frees the old buffer before growing (trim=true), leaving an
        // aliased source dangling; here it stays alive until copied.
        std::unique_ptr<char[]> aliasedData;
        const UINT_PTR sourceAddress = reinterpret_cast<UINT_PTR>(source);
        const UINT_PTR dataAddress = reinterpret_cast<UINT_PTR>(m_Data.get());
        if (m_Data && sourceAddress >= dataAddress && sourceAddress - dataAddress <= m_Length)
            aliasedData = std::move(m_Data);
        Reset();
        size_t newCapacity = sourceLength | 31;
        if (newCapacity > 0xfffffffd)
            newCapacity = sourceLength;
        try
        {
            m_Data.reset(new char[newCapacity + 1]);
        }
        catch (const std::bad_alloc&)
        {
            // The CRT's _Copy retries with the exact length. Its new-handler/COW
            // exception behaviour is not reproduced.
            newCapacity = sourceLength;
            m_Data.reset(new char[newCapacity + 1]);
        }
        m_Capacity = newCapacity;
        std::memcpy(m_Data.get(), source, sourceLength);
    }
    else
    {
        // Own-buffer substrings move toward the start, like retail's forward
        // REP copy.
        std::memmove(m_Data.get(), source, sourceLength);
    }
    m_Length = sourceLength;
    m_Data[m_Length] = '\0';
    return true;
}

char* ThornConnectString::GetPublishedData()
{
    // Owner data, or a static empty string (retail: the CRT's shared empty byte).
    static char empty[1] = {'\0'};
    return m_Data ? m_Data.get() : empty;
}

void ThornConnectString::Reset()
{
    m_Data.reset();
    m_Length = 0;
    m_Capacity = 0;
}

void CThornEvent::AdoptConnectStringStorage()
{
    // Strings arrive only through the setters, so nothing is adopted; the flag
    // only routes cleanup.
    m_ConnectStorageActive = true;
}

void CThornEvent::ReleaseConnectStringStorage()
{
    AdoptConnectStringStorage();
    // Parent hardpoint first, then hardpoint; the common base releases no curve.
    m_ConnectParentHardpointStorage.Reset();
    m_ConnectHardpointStorage.Reset();
}

void CThornEvent::SetConnectHardpoint(const char* name)
{
    AdoptConnectStringStorage();
    m_Hardpoint = nullptr;
    if (name != nullptr)
    {
        m_ConnectHardpointStorage.Assign(name);
        m_Hardpoint = m_ConnectHardpointStorage.GetPublishedData();
    }
}

void CThornEvent::SetConnectParentHardpoint(const char* name)
{
    AdoptConnectStringStorage();
    m_ParentHardpoint = nullptr;
    if (name != nullptr)
    {
        m_ConnectParentHardpointStorage.Assign(name);
        m_ParentHardpoint = m_ConnectParentHardpointStorage.GetPublishedData();
    }
}

void CThornEvent::AdoptSpatialStringStorage()
{
    m_SpatialStorageActive = true;
}

void CThornEvent::AdoptFloorStringStorage()
{
    m_FloorStorageActive = true;
}

void CThornEvent::SetFloorTargetPart(const char* name)
{
    AdoptFloorStringStorage();
    m_TargetPart = nullptr;
    // Null skips the assignment: the owner survives while the descriptor
    // pointer stays null.
    if (name != nullptr)
    {
        m_FloorTargetPartStorage.Assign(name);
        m_TargetPart = m_FloorTargetPartStorage.GetPublishedData();
    }
}

void CThornEvent::ApplyFloorHeightDesc(const void* descIn)
{
    AdoptFloorStringStorage();
    ApplyCommonDesc(descIn);
    // Common descriptor, forced type, cleared target, then the incoming type
    // is reread.
    m_Desc.type = THORN_TYPE_FLOOR_HEIGHT_ANIM;
    m_TargetPart = nullptr;
    m_TargetType = 0;
    const ThornFloorEventDesc* const in = static_cast<const ThornFloorEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_FLOOR_HEIGHT_ANIM)
    {
        m_FloorTarget = in->floorHeight;
        SetFloorTargetPart(in->targetPart);
        m_TargetType = in->targetType;
    }
    // Common timing/endpoints are mirrored after the payload.
    FinalizeDesc();
}

void CThornEvent::ReleaseFloorOwnedState()
{
    AdoptFloorStringStorage();
    try
    {
        if (m_ParamCurve != nullptr)
        {
            m_ParamCurve->Release();
        }
    }
    catch (...)
    {
        // Retail's unwind also frees the string if the curve Release throws.
        m_FloorTargetPartStorage.Reset();
        throw;
    }
    m_FloorTargetPartStorage.Reset();
}

CThornEvent::CThornEvent(int descriptorStorageType)
    : m_ParentCsys(nullptr), m_OwnsParentCsys(0), m_SceneUpAxis(nullptr), m_SceneFrontAxis(nullptr), m_StartTimeMs(0), m_UniqueID((int)g_NextEventID++), m_Type(0), m_PrimaryIndex(-1), m_SecondaryIndex(-1),
      m_EndTimeMs(-1), m_Unused20(0), m_FloorEventOwner(descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM), m_NativeEventType(descriptorStorageType), m_UserEventDesc{}, m_FogDesc{}, m_PsysPropDesc{}, m_AudioPropDesc{}, m_LightDesc{}, m_ReverbDesc{}, m_CameraDesc{}, m_SetCameraDesc{}, m_FloorDesc{}, m_PathDesc{},
      m_ParamCurve(descriptorStorageType == THORN_TYPE_FOG_PROP_ANIM
          ? m_FogDesc.common.paramCurve : descriptorStorageType == THORN_TYPE_PSYS_PROP_ANIM
              ? m_PsysPropDesc.common.paramCurve : descriptorStorageType == THORN_TYPE_AUDIO_PROP_ANIM
                  ? m_AudioPropDesc.common.paramCurve : descriptorStorageType == THORN_TYPE_LIGHT_PROP_ANIM
                      ? m_LightDesc.common.paramCurve : descriptorStorageType == THORN_TYPE_REVERB_PROP_ANIM
                          ? m_ReverbDesc.common.paramCurve : descriptorStorageType == THORN_TYPE_CAMERA_PROP_ANIM
                              ? m_CameraDesc.common.paramCurve : descriptorStorageType == THORN_TYPE_SET_CAMERA
                                  ? m_SetCameraDesc.paramCurve : descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM
                                      ? m_FloorDesc.common.paramCurve : descriptorStorageType == THORN_TYPE_PATH_ANIM
                                          ? m_PathDesc.common.paramCurve : m_UserEventDesc.common.paramCurve),
      m_Desc(descriptorStorageType == THORN_TYPE_FOG_PROP_ANIM
          ? m_FogDesc.common : descriptorStorageType == THORN_TYPE_PSYS_PROP_ANIM
              ? m_PsysPropDesc.common : descriptorStorageType == THORN_TYPE_AUDIO_PROP_ANIM
                  ? m_AudioPropDesc.common : descriptorStorageType == THORN_TYPE_LIGHT_PROP_ANIM
                      ? m_LightDesc.common : descriptorStorageType == THORN_TYPE_REVERB_PROP_ANIM
                          ? m_ReverbDesc.common : descriptorStorageType == THORN_TYPE_CAMERA_PROP_ANIM
                              ? m_CameraDesc.common : descriptorStorageType == THORN_TYPE_SET_CAMERA
                                  ? m_SetCameraDesc : descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM
                                      ? m_FloorDesc.common : descriptorStorageType == THORN_TYPE_PATH_ANIM
                                          ? m_PathDesc.common : m_UserEventDesc.common),
      m_PcurvePeriod(descriptorStorageType == THORN_TYPE_FOG_PROP_ANIM
          ? m_FogDesc.common.paramCurvePeriod : descriptorStorageType == THORN_TYPE_PSYS_PROP_ANIM
              ? m_PsysPropDesc.common.paramCurvePeriod : descriptorStorageType == THORN_TYPE_AUDIO_PROP_ANIM
                  ? m_AudioPropDesc.common.paramCurvePeriod : descriptorStorageType == THORN_TYPE_LIGHT_PROP_ANIM
                      ? m_LightDesc.common.paramCurvePeriod : descriptorStorageType == THORN_TYPE_REVERB_PROP_ANIM
                          ? m_ReverbDesc.common.paramCurvePeriod : descriptorStorageType == THORN_TYPE_CAMERA_PROP_ANIM
                              ? m_CameraDesc.common.paramCurvePeriod : descriptorStorageType == THORN_TYPE_SET_CAMERA
                                  ? m_SetCameraDesc.paramCurvePeriod : descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM
                                      ? m_FloorDesc.common.paramCurvePeriod : descriptorStorageType == THORN_TYPE_PATH_ANIM
                                          ? m_PathDesc.common.paramCurvePeriod : m_UserEventDesc.common.paramCurvePeriod), m_SpatialMask(0),
      m_AxisRotAngle(0.0f), m_AxisRotAxis(1), m_AxisRotApplied(0.0f), m_SpatialWrapLast(0.0f),
      m_HasTargetPos(false),
      m_HasTargetOrient(false), m_Captured(false), m_UserEventString(nullptr), m_CamMask(m_CameraDesc.mask), m_CamTarget(m_CameraDesc.target), m_LightMask(m_LightDesc.mask), m_LightTarget(m_LightDesc.target),
      m_StartPercent(m_PathDesc.startPercent), m_StopPercent(m_PathDesc.stopPercent),
      m_PercentDelta(m_PathDesc.percentDelta), m_PathOffset(m_PathDesc.offset), m_Animation(nullptr),
      m_LockedBone(nullptr), m_TransTime(0.0f), m_TimeScale(1.0f), m_Weight(1.0f), m_Heading(0.0f),
      m_TransScale(1.0f), m_MotionStartTime(0.0f), Field_0x40(0), Field_0x50(0), m_SubSceneStartTime(0.0f), m_Hardpoint(nullptr),
      m_ParentHardpoint(nullptr), m_EndEffector(nullptr), m_LegacyTargetPart(nullptr),
      m_TargetPart(descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM ? m_FloorDesc.targetPart : m_LegacyTargetPart),
      m_LegacyTargetType(0), m_TargetType(descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM ? m_FloorDesc.targetType : m_LegacyTargetType),
      m_LookAtUpAxis(m_PathDesc.lookAtUpAxis), m_LookAtFrontAxis(m_PathDesc.lookAtFrontAxis),
      m_PointAtFlag(0), m_MoveTo(0), m_IkID(0),
      m_CountToRoot(0),
      m_Damping(descriptorStorageType == THORN_TYPE_START_IK ? 1.0f : 0.0f),
      m_TransitionDuration(descriptorStorageType == THORN_TYPE_START_IK ? 1.0f : 0.0f), m_SparamTarget(m_PsysPropDesc.sparam), m_SparamCapture(0.0f), m_PsysMask(m_PsysPropDesc.mask),
      m_AudioMask(m_AudioPropDesc.mask), m_AudioTarget(m_AudioPropDesc.target), m_AudioCapture{}, m_FogMask(m_FogDesc.mask), m_FogTarget(m_FogDesc.target), m_FogCaptureOn(0), m_FogCaptureStart(0.0f), m_FogCaptureEnd(0.0f),
      m_FogCaptureDensity(0.0f), m_ReverbMask(m_ReverbDesc.mask), m_ReverbTarget(m_ReverbDesc.target), m_FloorTarget(m_FloorDesc.floorHeight), m_FloorCapture(0.0f),
      m_FloorWrapLast(0.0f), m_Strid(0),
      m_SoundStartTime(0)
{
    m_IkStorageActive = m_NativeEventType == THORN_TYPE_START_IK;
    m_UserEventDesc.externalPayloadWord = 0;
    std::memset(&m_Desc, 0, sizeof(m_Desc));
    m_Desc.uniqueID = -1;
    m_Desc.primaryIndex = -1;
    m_Desc.secondaryIndex = -1;
    m_Desc.paramCurvePeriod = -1;
    m_StartPercent = 0.0f;
    m_StopPercent = 1.0f;
    m_PercentDelta = 1.0f;
    m_LookAtUpAxis = 1;
    m_LookAtFrontAxis = 5;
    std::memset(&m_TargetPos, 0, sizeof(m_TargetPos));
    MatrixSetIdentity(m_TargetOrient);
    std::memset(&m_CapturePos, 0, sizeof(m_CapturePos));
    MatrixSetIdentity(m_CaptureOrient);
    IdentityQuat4(m_TargetQuat);
    IdentityQuat4(m_CaptureQuat);
    std::memset(m_CamTarget, 0, sizeof(m_CamTarget));
    std::memset(m_CamCapture, 0, sizeof(m_CamCapture));
    std::memset(&m_LightTarget, 0, sizeof(m_LightTarget));
    std::memset(&m_LightCapture, 0, sizeof(m_LightCapture));
    std::memset(&m_PathOffset, 0, sizeof(m_PathOffset));
    std::memset(m_PointAt, 0, sizeof(m_PointAt));
    TransformSetIdentity(m_AttachXform);
    // Retail audio defaults, written into the descriptor packet.
    m_AudioTarget.dmin = 50.0f;
    m_AudioTarget.dmax = 1000.0f;
    m_AudioTarget.ain = 0x168;
    m_AudioTarget.aout = 0x168;
    std::memset(&m_FogTarget, 0, sizeof(m_FogTarget));
    std::memset(m_FogCaptureColor, 0, sizeof(m_FogCaptureColor));
    std::memset(&m_FogCapturePacked, 0, sizeof(m_FogCapturePacked));
    // Deviation: retail (FUN_06f49070) leaves the four reverb target words
    // unwritten on a type mismatch; here they are zeroed.
    std::memset(m_ReverbCapture, 0, sizeof(m_ReverbCapture));
}

// Descriptor callbacks run inside construction, before the event joins MASTER.
// If they throw, C++ unwinds the delegated constructor and the storage; retail's
// per-type constructor unwind paths are not reproduced exactly.
CThornEvent::CThornEvent(int type, const void* desc)
    : CThornEvent(type)
{
    CThornEvent* event = this;
    struct ConstructorUnwindStage
    {
        CThornEvent* event;
        bool clearCurveOnFailure;
        bool completed;

        ~ConstructorUnwindStage()
        {
            // Retail's typed constructor unwind destroys only the common base.
            // This runs before the delegated destructor.
            if (!completed && clearCurveOnFailure)
                event->m_ParamCurve = nullptr;
        }
    };
    const bool clearCurveOnFailure =
        type == THORN_TYPE_LIGHT_PROP_ANIM ||
        type == THORN_TYPE_REVERB_PROP_ANIM ||
        type == THORN_TYPE_PSYS_PROP_ANIM ||
        type == THORN_TYPE_FOG_PROP_ANIM ||
        type == THORN_TYPE_AUDIO_PROP_ANIM ||
        type == THORN_TYPE_CAMERA_PROP_ANIM ||
        type == THORN_TYPE_SUBTITLE ||
        type == THORN_TYPE_PATH_ANIM ||
        type == THORN_TYPE_FLOOR_HEIGHT_ANIM ||
        type == THORN_TYPE_SPATIAL_PROP_ANIM ||
        type == THORN_TYPE_ATTACH_ENTITY;
    ConstructorUnwindStage constructorUnwind = {event, clearCurveOnFailure, false};
    // Each typed constructor overwrites the descriptor's ID with the event's
    // own only after its setter callbacks.
    if (type == THORN_TYPE_LIGHT_PROP_ANIM)
    {
        event->ApplyLightEventDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_REVERB_PROP_ANIM)
    {
        event->ApplyReverbPropAnimDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_PSYS_PROP_ANIM)
    {
        event->ApplyPsysPropAnimDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_FOG_PROP_ANIM)
    {
        event->ApplyFogPropAnimDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_AUDIO_PROP_ANIM)
    {
        event->ApplyAudioPropAnimDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_SET_CAMERA)
    {
        event->ApplySetCameraDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_CAMERA_PROP_ANIM)
    {
        event->ApplyCameraPropAnimDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_START_SUB_SCENE)
    {
        const float startTimeValue = static_cast<const ThornSubSceneEventDesc*>(desc)->startTime;
        event->ApplySubSceneDesc(desc, startTimeValue);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_SUBTITLE)
    {
        event->ApplySubtitleDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_USER_EVENT)
    {
        event->m_UserDescriptorOwner = true;
        event->ApplyUserEventDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_ATTACH_ENTITY)
    {
        event->ApplyAttachDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_CONNECT_HARDPOINTS)
        event->InitializeConnectDesc(desc);
    else if (type == THORN_TYPE_PATH_ANIM)
    {
        event->ApplyPathAnimDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_SPATIAL_PROP_ANIM)
    {
        event->ApplySpatialPropAnimDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_START_MOTION)
    {
        event->ApplyMotionDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_START_IK)
    {
        event->ApplyStartIkDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_START_PSYS)
    {
        event->ApplyStartPsysDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_START_SOUND)
    {
        event->ApplyStartSoundDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_FLOOR_HEIGHT_ANIM)
    {
        event->ApplyFloorHeightDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else
        event->ApplyDesc(desc);


    constructorUnwind.completed = true;
}

void CThornEvent::DestroyNative(CThornEvent*& event)
{
    if (event == nullptr)
        return;
    // Retail's typed deleting destructors (FUN_06f43a50/FUN_06f43ea0, ...) map
    // to the one destructor, which picks the type-specific string cleanup.
    delete event;
    event = nullptr;
}

CThornEvent::~CThornEvent() noexcept(false)
{
    struct CommonCleanupStage
    {
        CThornEvent* event;
        ~CommonCleanupStage() { event->m_ParentCsys = nullptr; }
    } commonCleanup{this};
    const int cleanupType = m_NativeEventType != 0 ? m_NativeEventType : m_Type;
    if (m_NativeEventType == THORN_TYPE_CONNECT_HARDPOINTS || m_ConnectStorageActive)
    {
        ReleaseConnectStringStorage();
        return;
    }
    if (m_NativeEventType == THORN_TYPE_START_MOTION || m_MotionStorageActive)
    {
        ReleaseMotionOwnedState();
        return;
    }
    if (cleanupType == THORN_TYPE_START_SOUND || cleanupType == THORN_TYPE_START_SUB_SCENE ||
        cleanupType == THORN_TYPE_START_PSYS)
        return;

    if (m_NativeEventType == THORN_TYPE_START_IK || m_IkStorageActive)
    {
        // FUN_06f43ec0: target string, end-effector string, then common base.
        // The IK class never releases the copied curve.
        ReleaseIkOwnedState();
        m_ParentCsys = nullptr;
        return;
    }
    if (&m_Desc == &m_FloorDesc.common)
    {
        // FUN_06f494e0: curve Release, string teardown, then parent clear.
        ReleaseFloorOwnedState();
        m_ParentCsys = nullptr;
        return;
    }
    if (&m_Desc == &m_SetCameraDesc)
    {
        // FUN_06f44e30 -> 06f44e50 -> 06f439a0: clears the borrowed parent; no
        // curve Release.
        m_ParentCsys = nullptr;
        m_ParamCurve = nullptr;
        return;
    }
    if (m_UserDescriptorOwner)
    {
        // FUN_06f44be0 -> 06f439a0: clears the borrowed parent. USER never
        // releases its copied curve, even on constructor failure.
        m_ParentCsys = nullptr;
        m_ParamCurve = nullptr;
        return;
    }
    if (cleanupType == THORN_TYPE_CONNECT_HARDPOINTS || m_ConnectStorageActive)
        ReleaseConnectStringStorage();
    if (m_FloorStorageActive || cleanupType == THORN_TYPE_FLOOR_HEIGHT_ANIM)
        ReleaseFloorOwnedState();
    else if (m_SpatialStorageActive)
        ReleaseSpatialOwnedState();
    else if (&m_Desc == &m_CameraDesc.common || cleanupType == THORN_TYPE_CAMERA_PROP_ANIM)
        ReleaseCameraOwnedState();
    else if (cleanupType == THORN_TYPE_AUDIO_PROP_ANIM)
        ReleaseAudioOwnedState();
    else if (cleanupType == THORN_TYPE_SPATIAL_PROP_ANIM)
        ReleaseSpatialOwnedState();
    else if (m_AttachStorageActive || cleanupType == THORN_TYPE_ATTACH_ENTITY)
        ReleaseAttachOwnedState();
    else if (m_ParamCurve != nullptr)
    {
        m_ParamCurve->Release();
        m_ParamCurve = nullptr;
    }
    delete[] m_UserEventString;
    m_UserEventString = nullptr;
    delete[] m_Animation;
    m_Animation = nullptr;
    delete[] m_LockedBone;
    m_LockedBone = nullptr;
    if (!m_ConnectStorageActive)
        delete[] m_Hardpoint;
    m_Hardpoint = nullptr;
    if (!m_ConnectStorageActive)
        delete[] m_ParentHardpoint;
    m_ParentHardpoint = nullptr;
    if (cleanupType == THORN_TYPE_START_MOTION)
        ReleaseMotionOwnedState();
    if (!m_SpatialStorageActive && cleanupType == THORN_TYPE_START_IK)
        ReleaseIkOwnedState();
    else
    {
        delete[] m_EndEffector;
        m_EndEffector = nullptr;
    }
    if (!m_FloorStorageActive && !m_SpatialStorageActive && !m_AttachStorageActive && cleanupType != THORN_TYPE_START_IK && cleanupType != THORN_TYPE_SPATIAL_PROP_ANIM &&
        cleanupType != THORN_TYPE_ATTACH_ENTITY)
    {
        delete[] m_TargetPart;
        m_TargetPart = nullptr;
    }
    if (m_OwnsParentCsys)
        delete m_ParentCsys;
    m_ParentCsys = nullptr;
    m_OwnsParentCsys = 0;
}

void CThornEvent::ApplyDesc(const void* descIn)
{
    if (&m_Desc == &m_FloorDesc.common)
    {
        ApplyFloorHeightDesc(descIn);
        return;
    }
    if (&m_Desc == &m_SetCameraDesc)
    {
        ApplySetCameraDesc(descIn);
        return;
    }
    if (&m_Desc == &m_ReverbDesc.common)
    {
        ApplyReverbPropAnimDesc(descIn);
        return;
    }
    if (&m_Desc == &m_LightDesc.common)
    {
        ApplyLightEventDesc(descIn);
        return;
    }
    if (&m_Desc == &m_AudioPropDesc.common)
    {
        ApplyAudioPropAnimDesc(descIn);
        return;
    }
    // Fallback for types without a typed setter: common record only.
    ApplyCommonDesc(descIn);
    FinalizeDesc();
}

void CThornEvent::ApplyCommonDesc(const void* descIn)
{
    // FUN_06f438c0. Retail snapshots the common record before any callback.
    ThornEventDesc incoming;
    std::memcpy(&incoming, descIn, sizeof(incoming));
    m_Desc.type = incoming.type;
    m_Desc.startMs = incoming.startMs;
    m_Desc.flags = incoming.flags;
    m_Desc.eventFlags = incoming.eventFlags;
    m_Desc.field10 = incoming.field10;
    m_Desc.uniqueID = incoming.uniqueID;
    m_Desc.durationMs = incoming.durationMs;
    m_Desc.primaryIndex = incoming.primaryIndex;
    m_Desc.secondaryIndex = incoming.secondaryIndex;
    if (m_ParamCurve != nullptr)
        m_ParamCurve->Release();
    m_ParamCurve = incoming.paramCurve;
    if (m_ParamCurve != nullptr)
        m_ParamCurve->AddRef();
    m_PcurvePeriod = incoming.paramCurvePeriod;
}

void CThornEvent::FinalizeDesc()
{
    // The per-type ApplyDesc tail that follows FUN_06f438c0.
    m_Type = m_Desc.type;
    m_StartTimeMs = m_Desc.startMs;
    m_PrimaryIndex = m_Desc.primaryIndex;
    m_SecondaryIndex = m_Desc.secondaryIndex;
    // Every retail tail (FUN_06f465f0, FUN_06f48700, ...) sets +0x1c =
    // DurationMs + startMs unconditionally. USE_SCRIPT_DURATION -> -1 is the
    // Start prologue's job (ApplyEndTime), which START_PSYS alone lacks.
    const unsigned int endBits = (unsigned int)m_StartTimeMs +
                                 (unsigned int)m_Desc.durationMs;
    m_EndTimeMs = (int)endBits;
}

void CThornEvent::ApplyUserEventDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_USER_EVENT;
    const ThornUserEventDesc* const in = static_cast<const ThornUserEventDesc*>(descIn);
    m_UserEventDesc.externalPayloadWord = in->common.type == THORN_TYPE_USER_EVENT
        ? in->externalPayloadWord : 0;
    FinalizeDesc();
}

void CThornEvent::ApplySubtitleDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_SUBTITLE;
    // FUN_06f49d00: a mismatched descriptor keeps the existing subtitle id.
    const ThornSubtitleEventDesc* const in = static_cast<const ThornSubtitleEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_SUBTITLE)
        m_Strid = (int)in->strid;
    FinalizeDesc();
}

void CThornEvent::ApplySubSceneDesc(const void* descIn, float startTimeValue)
{
    (void)startTimeValue;
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_START_SUB_SCENE;
    const ThornSubSceneEventDesc* const in = static_cast<const ThornSubSceneEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_START_SUB_SCENE)
        m_SubSceneStartTime = in->startTime;
    else
        m_SubSceneStartTime = 0.0f;
    FinalizeDesc();
}

void CThornEvent::InitializeConnectDesc(const void* descIn)
{
    // FUN_06f48050 applies the descriptor twice, both times from the original
    // input (callbacks from the first call may change it). Only the exposed
    // pointers are cleared in between; the string owners survive.
    ApplyConnectDesc(descIn);
    m_Hardpoint = nullptr;
    m_ParentHardpoint = nullptr;
    ApplyConnectDesc(descIn);
    m_Desc.uniqueID = m_UniqueID;
}

void CThornEvent::ApplyConnectDesc(const void* descIn)
{
    // FUN_06f48190: common eleven words, force CONNECT, two owned strings.
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_CONNECT_HARDPOINTS;
    AdoptConnectStringStorage();
    // Clears the exposed pointers without destroying either owner.
    m_Hardpoint = nullptr;
    m_ParentHardpoint = nullptr;
    const ThornConnectEventDesc* const in = static_cast<const ThornConnectEventDesc*>(descIn);
    const bool matchingType = in->common.type == THORN_TYPE_CONNECT_HARDPOINTS;
    if (matchingType)
    {
        const char* hardpointName = in->hardpoint;
        if (hardpointName != nullptr)
            SetConnectHardpoint(hardpointName);
        // The second name is read after the first string operation.
        const char* parentHardpointName = in->parentHardpoint;
        if (parentHardpointName != nullptr)
            SetConnectParentHardpoint(parentHardpointName);
    }
    FinalizeDesc();
}

void CThornEvent::ApplyAttachDesc(const void* descIn)
{
    m_AttachStorageActive = true;
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_ATTACH_ENTITY;
    m_TargetPart = nullptr;
    const ThornAttachEventDesc* const in = static_cast<const ThornAttachEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_ATTACH_ENTITY)
    {
        m_PathOffset = in->offset;
        m_TargetType = in->targetType;
        m_LookAtUpAxis = in->upAxis;
        m_LookAtFrontAxis = in->frontAxis;
        const char* targetPartName = in->targetPart;
        if (targetPartName != nullptr)
        {
            m_AttachTargetPartStorage.Assign(targetPartName);
            m_TargetPart = m_AttachTargetPartStorage.GetPublishedData();
        }
    }
    else
    {
        std::memset(&m_PathOffset, 0, sizeof(m_PathOffset));
        m_TargetType = 0;
        m_LookAtUpAxis = 1;
        m_LookAtFrontAxis = 5;
    }
    FinalizeDesc();
}

void CThornEvent::ApplyPathAnimDesc(const void* descIn)
{
    // FUN_06f450a0: common eleven words, force type 6, then dwords 11..18
    // (floats copied as raw bits) or, on a mismatch, the constructor defaults.
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_PATH_ANIM;
    const ThornPathEventDesc* const in = static_cast<const ThornPathEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_PATH_ANIM)
    {
        m_StartPercent = in->startPercent;
        m_StopPercent = in->stopPercent;
        m_PercentDelta = in->percentDelta;
        m_PathOffset = in->offset;
        m_LookAtUpAxis = in->lookAtUpAxis;
        m_LookAtFrontAxis = in->lookAtFrontAxis;
    }
    else
    {
        m_StartPercent = 0.0f;
        m_StopPercent = 1.0f;
        m_PercentDelta = 1.0f;
        m_PathOffset = {0.0f, 0.0f, 0.0f};
        m_LookAtUpAxis = 1;
        m_LookAtFrontAxis = 5;
    }
    FinalizeDesc();
}

void CThornEvent::ApplyLightEventDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    // The type is forced before the input is reread.
    m_Desc.type = THORN_TYPE_LIGHT_PROP_ANIM;
    const ThornLightEventDesc* const in = static_cast<const ThornLightEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_LIGHT_PROP_ANIM)
    {
        m_LightMask = in->mask;
        // Forward DWORD copy (REP MOVSD); stays defined if the input aliases
        // the destination.
        unsigned char* destination = reinterpret_cast<unsigned char*>(&m_LightTarget);
        const unsigned char* source = reinterpret_cast<const unsigned char*>(&in->target);
        for (int index = 0; index < 0x24; ++index)
        {
            unsigned int word;
            std::memcpy(&word, source + index * sizeof(word), sizeof(word));
            std::memcpy(destination + index * sizeof(word), &word, sizeof(word));
        }
    }
    else
    {
        // Only the mask is cleared; the previous target survives.
        m_LightMask = 0;
    }
    FinalizeDesc();
}

void CThornEvent::ApplyMotionDesc(const void* descIn)
{
    // FUN_06f43af0.
    m_MotionStorageActive = true;
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_START_MOTION;
    m_Animation = nullptr;
    m_LockedBone = nullptr;
    const ThornMotionEventDesc* const in = static_cast<const ThornMotionEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_START_MOTION)
    {
        // Every scalar is stored before either string operation.
        m_Heading = in->heading;
        Field_0x40 = in->field40;
        m_MotionStartTime = in->startTime;
        m_TimeScale = in->timeScale;
        Field_0x50 = in->field50;
        m_TransTime = in->transTime;
        m_TransScale = in->transScale;
        m_Weight = in->weight;
        const char* animationName = in->animation;
        if (animationName != nullptr)
        {
            m_MotionAnimationStorage.Assign(animationName);
            m_Animation = m_MotionAnimationStorage.GetPublishedData();
        }
        const char* boneName = in->lockedBone;
        if (boneName != nullptr)
        {
            m_MotionLockedBoneStorage.Assign(boneName);
            m_LockedBone = m_MotionLockedBoneStorage.GetPublishedData();
        }
    }
    else
    {
        m_MotionStartTime = 0.0f;
        m_TransTime = 0.0f;
        m_TimeScale = 1.0f;
        m_Weight = 1.0f;
        Field_0x40 = 0;
        m_Heading = -1.0f;
        m_TransScale = 1.0f;
        Field_0x50 = 0;
    }
    FinalizeDesc();
}

void CThornEvent::ApplySpatialPropAnimDesc(const void* descIn)
{
    // FUN_06f465f0. Pre-reset: +0x98 axis-rot angle = 0, +0x9c axis id = 1,
    // +0x104 applied rotation = 0; common eleven words; forced type 7; +0x54
    // mask, +0xa0 target-part c_str and +0xa4 target type cleared. Only an
    // input type 7 carries the payload: Desc[11] mask, Desc[12..20] target
    // orientation (+0x58), Desc[21..23] target position (+0x7c), Desc[24..27]
    // quaternion (+0x88) when THORN_FLAG_QUAT_ORIENT is set (else derived from
    // the orientation through math +0x50), Desc[28] angle, Desc[29] axis,
    // Desc[30] target part (VC6 basic_string at +0xa8), Desc[31] target type.
    // The Lua loader (FUN_06f25340 case 7) writes the same slots.
    m_AxisRotAngle = 0.0f;
    m_AxisRotApplied = 0.0f;
    m_AxisRotAxis = 1;
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_SPATIAL_PROP_ANIM;
    m_SpatialMask = 0;
    AdoptSpatialStringStorage();
    m_TargetPart = nullptr; // Clears the pointer, not the owner.
    m_TargetType = 0;
    const ThornSpatialEventDesc* const in = static_cast<const ThornSpatialEventDesc*>(descIn);
    if (in->common.type != THORN_TYPE_SPATIAL_PROP_ANIM)
    {
        FinalizeDesc();
        return;
    }
    m_SpatialMask = in->mask;
    const bool quaternionOrientation = (m_Desc.flags & THORN_FLAG_QUAT_ORIENT) != 0;
    // Forward copy, one value at a time; stays defined if the input aliases this storage.
    for (int index = 0; index < 9; ++index)
        (&m_TargetOrient.e[0][0])[index] = (&in->orient.e[0][0])[index];
    for (int index = 0; index < 3; ++index)
        (&m_TargetPos.x)[index] = (&in->position.x)[index];
    if (quaternionOrientation)
    {
        for (int index = 0; index < 4; ++index)
            std::memcpy(reinterpret_cast<unsigned char*>(&m_TargetQuat) + index * 4,
                        reinterpret_cast<const unsigned char*>(&in->quaternion) + index * 4, 4);
    }
    else
    {
        // Converts the descriptor's matrix, read after the engine is acquired,
        // not the TargetOrient copy.
        if (g_SceneEventMathEngine == nullptr)
            g_SceneEventMathEngine = ThornAcquire3DMathEngine();
        SpatialMatrixToQuaternion(g_SceneEventMathEngine, m_TargetQuat,
            &in->orient);
    }
    const char* targetPartName = in->targetPart;
    // TargetPart was cleared before the math callback; a null name skips the
    // assignment entirely.
    if (targetPartName != nullptr)
    {
        m_SpatialTargetPartStorage.Assign(targetPartName);
        m_TargetPart = m_SpatialTargetPartStorage.GetPublishedData();
    }
    // Read only after the string call, as retail does.
    m_TargetType = in->targetType;
    m_AxisRotAngle = in->axisRotAngle;
    m_AxisRotAxis = in->axisRotAxis;
    FinalizeDesc();
}

void CThornEvent::ApplyStartSoundDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_START_SOUND;
    // The input is reread after the common callbacks and the forced type.
    const ThornSoundEventDesc* const in = static_cast<const ThornSoundEventDesc*>(descIn);
    m_SoundStartTime = in->common.type == THORN_TYPE_START_SOUND ? in->soundStartTime : 0;
    FinalizeDesc();
}

void CThornEvent::ApplySetCameraDesc(const void* descIn)
{
    // FUN_06f44e60: common record, force type 2, common tail.
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_SET_CAMERA;
    FinalizeDesc();
}

void CThornEvent::ApplyCameraPropAnimDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_CAMERA_PROP_ANIM;
    // The input type is read after the common curve callbacks.
    const ThornCameraEventDesc* const in = static_cast<const ThornCameraEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_CAMERA_PROP_ANIM)
    {
        m_CamMask = in->mask;
        for (int index = 0; index < 4; ++index)
            m_CamTarget[index] = in->target[index];
    }
    else
        m_CamMask = 0; // The four target words are kept on a mismatch.
    FinalizeDesc();
}

void CThornEvent::ApplyStartPsysDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_START_PSYS;
    FinalizeDesc();
}

void CThornEvent::ApplyPsysPropAnimDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_PSYS_PROP_ANIM;
    // The input is reread after the common callbacks and the forced type.
    const ThornPsysPropEventDesc* const in = static_cast<const ThornPsysPropEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_PSYS_PROP_ANIM)
    {
        m_PsysMask = in->mask;
        // A raw dword move, as retail.
        BitCopy(m_SparamTarget, in->sparam);
    }
    else
    {
        m_PsysMask = 0;
        m_SparamTarget = 0.0f;
    }
    FinalizeDesc();
}

void CThornEvent::ApplyFogPropAnimDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_FOG_PROP_ANIM;
    // The input type is read after the common curve callbacks.
    const ThornFogEventDesc* const in = static_cast<const ThornFogEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_FOG_PROP_ANIM)
    {
        m_FogMask = in->mask;
        // Forward DWORD copy, flag bytes and padding included.
        for (int index = 0; index < 8; ++index)
        {
            unsigned int word;
            std::memcpy(&word, reinterpret_cast<const unsigned char*>(&in->target) + index * 4, sizeof(word));
            std::memcpy(reinterpret_cast<unsigned char*>(&m_FogTarget) + index * 4, &word, sizeof(word));
        }
    }
    else
        m_FogMask = 0;
    FinalizeDesc();
}

void CThornEvent::ApplyReverbPropAnimDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_REVERB_PROP_ANIM;
    // Type reread after the callbacks; four raw words copied in order.
    const ThornReverbEventDesc* const in = static_cast<const ThornReverbEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_REVERB_PROP_ANIM)
    {
        m_ReverbMask = in->mask;
        for (int index = 0; index < 4; ++index)
            std::memcpy(reinterpret_cast<unsigned char*>(&m_ReverbTarget) + index * 4,
                        reinterpret_cast<const unsigned char*>(&in->target) + index * 4, 4);
    }
    else
        m_ReverbMask = 0;
    FinalizeDesc();
}

void CThornEvent::ApplyAudioPropAnimDesc(const void* descIn)
{
    // Defaults, written before the common curve callbacks.
    m_AudioTarget.ain = 0x168;
    m_AudioTarget.aout = 0x168;
    m_AudioTarget.attenuation = 0.0f;
    m_AudioTarget.pan = 0.0f;
    m_AudioTarget.dmin = BitCast<float>(0x42480000u);
    m_AudioTarget.dmax = BitCast<float>(0x447a0000u);
    m_AudioTarget.atout = 0.0f;
    m_AudioTarget.rmix = 0.0f;
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_AUDIO_PROP_ANIM;
    // Type reread after the callbacks; a mismatch clears only the mask.
    const ThornAudioPropEventDesc* const in = static_cast<const ThornAudioPropEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_AUDIO_PROP_ANIM)
    {
        m_AudioMask = in->mask;
        // Forward DWORD copy; defined for overlapping input.
        for (int index = 0; index < 8; ++index)
        {
            unsigned int word;
            std::memcpy(&word, reinterpret_cast<const unsigned char*>(&in->target) + index * 4, sizeof(word));
            std::memcpy(reinterpret_cast<unsigned char*>(&m_AudioTarget) + index * 4, &word, sizeof(word));
        }
    }
    else
        m_AudioMask = 0;
    FinalizeDesc();
}

void CThornEvent::ReleaseAudioOwnedState()
{
    // FUN_06f47230: releases the +0x4c curve (ParamCurve) before the common
    // event cleanup.
    if (m_ParamCurve != nullptr)
    {
        m_ParamCurve->Release();
        m_ParamCurve = nullptr;
    }
}

void CThornEvent::ReleaseCameraOwnedState()
{
    // FUN_06f46010: releases the +0x4c curve (ParamCurve), then FUN_06f439a0.
    if (m_ParamCurve != nullptr)
    {
        m_ParamCurve->Release();
        m_ParamCurve = nullptr;
    }
}

void CThornEvent::ReleaseSpatialOwnedState()
{
    // FUN_06f46550: releases the +0x4c curve, then frees the ref-counted
    // target-part string at +0xac and clears its three words.
    AdoptSpatialStringStorage();
    try
    {
        if (m_ParamCurve != nullptr)
        {
            m_ParamCurve->Release();
        }
    }
    catch (...)
    {
        // Retail's unwind also frees the string if the curve Release throws.
        m_SpatialTargetPartStorage.Reset();
        throw;
    }
    m_SpatialTargetPartStorage.Reset();
    // As in retail, TargetPart is left stale; nothing reads it afterwards.
}

void CThornEvent::ReleaseAttachOwnedState()
{
    try
    {
        if (m_ParamCurve != nullptr)
            m_ParamCurve->Release();
    }
    catch (...)
    {
        // Retail's unwind also frees the string if the curve Release throws.
        m_AttachTargetPartStorage.Reset();
        throw;
    }
    m_AttachTargetPartStorage.Reset();
}

void CThornEvent::ReleaseIkOwnedState()
{
    // FUN_06f43ec0 leaves the exposed descriptor pointers set.
    m_IkTargetPartStorage.Reset();
    m_IkEndEffectorStorage.Reset();
}

void CThornEvent::ReleaseMotionOwnedState()
{
    // FUN_06f43a70: locked bone, animation, then common base; no curve Release.
    m_MotionLockedBoneStorage.Reset();
    m_MotionAnimationStorage.Reset();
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

namespace
{
    int GetIkDescriptorType(const ThornStartIkDesc* descriptor)
    {
        return descriptor->common.type;
    }

    template <typename FDescriptorType>
    void ApplyIkPayload(CThornEvent* event, const FDescriptorType* descriptor)
    {
        event->m_Desc.type = THORN_TYPE_START_IK;
        event->m_IkStorageActive = true;
        // Cleared before the type gate and either string assignment.
        event->m_EndEffector = nullptr;
        event->m_TargetPart = nullptr;
        if (GetIkDescriptorType(descriptor) == THORN_TYPE_START_IK)
        {
            event->m_CountToRoot = descriptor->countToRoot;
            event->m_LookAtUpAxis = descriptor->lookAtUpAxis;
            event->m_LookAtFrontAxis = descriptor->lookAtFrontAxis;
            CopyPoseWordsForward(&event->m_Damping, &descriptor->damping, 1);
            event->m_PointAtFlag = descriptor->pointAt;
            event->m_MoveTo = descriptor->moveTo;
            CopyPoseWordsForward(&event->m_TransitionDuration, &descriptor->transitionDuration, 1);
            if (descriptor->endEffector != nullptr)
            {
                event->m_IkEndEffectorStorage.Assign(descriptor->endEffector);
                event->m_EndEffector = event->m_IkEndEffectorStorage.GetPublishedData();
            }
            if (descriptor->targetPart != nullptr)
            {
                event->m_IkTargetPartStorage.Assign(descriptor->targetPart);
                event->m_TargetPart = event->m_IkTargetPartStorage.GetPublishedData();
            }
            event->m_TargetType = descriptor->targetType;
        }
        else
        {
            event->m_CountToRoot = 0;
            event->m_LookAtUpAxis = 1;
            event->m_LookAtFrontAxis = 5;
            event->m_Damping = 1.0f;
            event->m_PointAtFlag = 0;
            event->m_MoveTo = 0;
            event->m_TransitionDuration = 1.0f;
            event->m_TargetType = 0;
        }
        event->FinalizeDesc();
    }
}

void CThornEvent::ApplyStartIkDesc(const void* descIn)
{
    // ThornStartIkDesc has Key before CountToRoot; ThornIkEventDesc (the Lua
    // parser's) has none. The payload is read after the common callback.
    const ThornStartIkDesc* descriptor = static_cast<const ThornStartIkDesc*>(descIn);
    ApplyCommonDesc(&descriptor->common);
    ApplyIkPayload(this, descriptor);
}

static ThornPathEventDesc* GetPathEventDesc(CThornEvent* event)
{
    // LAB_06f4a4b0: the live PATH descriptor.
    return event != nullptr ? &event->m_PathDesc : nullptr;
}

void* CThornEvent::GetDesc()
{
    if (&m_Desc == &m_PathDesc.common)
        return GetPathEventDesc(this);
    if (&m_Desc == &m_FloorDesc.common)
        return &m_FloorDesc.common;
    if (&m_Desc == &m_SetCameraDesc)
        return &m_SetCameraDesc;
    // Live descriptor, even if Type has changed since (LAB_06f4a6d0).
    if (&m_Desc == &m_CameraDesc.common)
        return &m_CameraDesc.common;
    if (&m_Desc == &m_ReverbDesc.common)
        return &m_ReverbDesc.common;
    if (&m_Desc == &m_LightDesc.common)
        return &m_LightDesc.common;
    if (&m_Desc == &m_AudioPropDesc.common)
        return &m_AudioPropDesc.common;
    if (m_Type == THORN_TYPE_START_SUB_SCENE)
    {
        m_SubSceneDesc.common = m_Desc;
        m_SubSceneDesc.startTime = m_SubSceneStartTime;
        return &m_SubSceneDesc.common;
    }
    if (m_Type == THORN_TYPE_ATTACH_ENTITY)
    {
        PackAttachDesc();
        return &m_AttachDesc.common;
    }
    if (m_Type == THORN_TYPE_USER_EVENT)
    {
        return &m_UserEventDesc.common;
    }
    if (m_Type == THORN_TYPE_START_SOUND)
    {
        PackSoundDesc();
        return &m_SoundDesc.common;
    }
    // LAB_06f4a470: event +0x28. For START_MOTION the retail descriptor continues past the
    // common eleven words (FUN_06f43af0 layout); hand out the packed copy.
    if (m_Type == THORN_TYPE_START_MOTION)
    {
        PackMotionDesc();
        return &m_MotionDesc.common;
    }
    // START_IK's descriptor continues the same way (FUN_06f43f40 layout).
    if (m_Type == THORN_TYPE_START_IK)
    {
        PackIkDesc();
        return &m_IkDesc.common;
    }
    // CONNECT_HARDPOINTS' descriptor continues with the two hardpoint names.
    if (m_Type == THORN_TYPE_CONNECT_HARDPOINTS)
    {
        PackConnectDesc();
        return &m_ConnectDesc.common;
    }
    if (m_Type == THORN_TYPE_SPATIAL_PROP_ANIM)
    {
        m_SpatialDesc.common = m_Desc;
        m_SpatialDesc.mask = m_SpatialMask;
        m_SpatialDesc.orient = m_TargetOrient;
        m_SpatialDesc.position = m_TargetPos;
        m_SpatialDesc.quaternion = m_TargetQuat;
        m_SpatialDesc.axisRotAngle = m_AxisRotAngle;
        m_SpatialDesc.axisRotAxis = m_AxisRotAxis;
        m_SpatialDesc.targetPart = m_TargetPart;
        m_SpatialDesc.targetType = m_TargetType;
        return &m_SpatialDesc.common;
    }
    if (m_Type == THORN_TYPE_REVERB_PROP_ANIM)
        return &m_ReverbDesc.common;
    if (m_Type == THORN_TYPE_AUDIO_PROP_ANIM)
    {
        return &m_AudioPropDesc.common;
    }
    if (m_Type == THORN_TYPE_PSYS_PROP_ANIM)
    {
        // The live 13-word packet, not repacked (LAB_06f4a670).
        return &m_PsysPropDesc.common;
    }
    if (m_Type == THORN_TYPE_FOG_PROP_ANIM)
    {
        return &m_FogDesc.common;
    }
    if (m_Type == THORN_TYPE_SUBTITLE)
    {
        m_SubtitleDesc.common = m_Desc;
        m_SubtitleDesc.strid = (unsigned int)m_Strid;
        return &m_SubtitleDesc.common;
    }
    return &m_Desc;
}

void CThornEvent::PackAttachDesc()
{
    m_AttachDesc.common = m_Desc;
    m_AttachDesc.offset = m_PathOffset;
    m_AttachDesc.targetType = m_TargetType;
    m_AttachDesc.upAxis = m_LookAtUpAxis;
    m_AttachDesc.frontAxis = m_LookAtFrontAxis;
    m_AttachDesc.targetPart = m_TargetPart;
}

void CThornEvent::PackSoundDesc()
{
    m_SoundDesc.common = m_Desc;
    m_SoundDesc.soundStartTime = m_SoundStartTime;
}

void CThornEvent::PackConnectDesc()
{
    // Event +0x28: the common words, then hardpoint (+0x54 = desc +0x2c) and parent_hardpoint
    // (+0x58 = desc +0x30), the name pointers themselves (not copies).
    m_ConnectDesc.common = m_Desc;
    m_ConnectDesc.hardpoint = m_Hardpoint;
    m_ConnectDesc.parentHardpoint = m_ParentHardpoint;
}

void CThornEvent::PackIkDesc()
{
    // FUN_06f43f40 (thorn_iface.h ThornStartIkDesc): the common words, then the event's own
    // address at +0x2c, count_to_root +0x30, up +0x34, front +0x38, damping +0x3c,
    // point_at +0x40, move_to +0x41, transition_duration +0x44, the two name strings' c_str at
    // +0x48 / +0x4c (null without a name) and target_type +0x50.
    m_IkDesc.common = m_Desc;
    m_IkDesc.key = this;
    m_IkDesc.countToRoot = m_CountToRoot;
    m_IkDesc.lookAtUpAxis = m_LookAtUpAxis;
    m_IkDesc.lookAtFrontAxis = m_LookAtFrontAxis;
    m_IkDesc.damping = m_Damping;
    m_IkDesc.pointAt = m_PointAtFlag;
    m_IkDesc.moveTo = m_MoveTo;
    m_IkDesc.Pad42[0] = 0;
    m_IkDesc.Pad42[1] = 0;
    m_IkDesc.transitionDuration = m_TransitionDuration;
    m_IkDesc.endEffector = m_EndEffector;
    m_IkDesc.targetPart = m_TargetPart;
    m_IkDesc.targetType = m_TargetType;
}

void CThornEvent::PackMotionDesc()
{
    // FUN_06f43af0's layout (thorn_iface.h ThornMotionEventDesc): the common words, then
    // start_time +0x2c, trans_time +0x30, time_scale +0x34, weight +0x38, animation +0x3c,
    // the byte +0x40, heading +0x44, locked_bone +0x48, trans_scale +0x4c, +0x50.
    m_MotionDesc.common = m_Desc;
    m_MotionDesc.startTime = m_MotionStartTime;
    m_MotionDesc.transTime = m_TransTime;
    m_MotionDesc.timeScale = m_TimeScale;
    m_MotionDesc.weight = m_Weight;
    m_MotionDesc.animation = m_Animation;
    // field40/Field50: meaning unknown, copied through.
    m_MotionDesc.field40 = Field_0x40;
    m_MotionDesc.Pad41[0] = 0;
    m_MotionDesc.Pad41[1] = 0;
    m_MotionDesc.Pad41[2] = 0;
    m_MotionDesc.heading = m_Heading;
    m_MotionDesc.lockedBone = m_LockedBone;
    m_MotionDesc.transScale = m_TransScale;
    m_MotionDesc.field50 = Field_0x50;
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

    if (AddMonitorLink(sourceEnt, destEnt) != 0)
    {
        UnbindMonitorChildren(destEnt);
        AddMonitorLink(destEnt, sourceEnt);
    }

    float props[4];
    CaptureCameraProps(sourceEnt, props);
    ApplyCameraProps(destEnt, props);

    // Retail calls the source's live pose getters (vtable +0x14/+0x18), not a
    // cached descriptor copy.
    Vector position;
    Matrix orient;
    GetLivePose(sourceEnt, &position, &orient);
    destEnt->InnerSetPos(&position);
    destEnt->InnerSetOrient(&orient);
    return 0;
}

unsigned char CThornEvent::StartCameraPropAnim(ThornScene* scene)
{
    // Only a CAMERA (3) primary is captured; otherwise the previous capture stays.
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    if (primary != nullptr && primary->m_Snap.type == THORN_ENTITY_CAMERA)
        CaptureCameraProps(primary, m_CamCapture);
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
        GetRetailRelativePosition(primary, &primary->m_Snap.pos);
        CopyPoseWordsForward(&m_CapturePos, &primary->m_Snap.pos);
        primary = *primaryEntry;
        GetRetailRelativeOrientation(primary, &primary->m_Snap.orient);
        CopyPoseWordsForward(&m_CaptureOrient, &primary->m_Snap.orient);
        primary = *primaryEntry;
        GetRetailRelativeOrientation(primary, &primary->m_Snap.orient);
        // The third getter's result pointer is kept across the engine acquire.
        const Matrix* quaternionMatrix = &primary->m_Snap.orient;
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
            GetRetailRelativePosition(secondary, &secondary->m_Snap.pos);
            CopyPoseWordsForward(&m_TargetPos, &secondary->m_Snap.pos);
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
    GetRetailRelativePosition(secondary, &secondary->m_Snap.pos);
    CopyPoseWordsForward(&child.translation, &secondary->m_Snap.pos);
    secondary = *secondaryEntry;
    GetRetailRelativeOrientation(secondary, &secondary->m_Snap.orient);
    CopyPoseWordsForward(&child.rotation, &secondary->m_Snap.orient);
    if (m_TargetPart != nullptr && m_TargetType != 0)
    {
        const int secondaryType = (*secondaryEntry)->m_Snap.type;
        if (secondaryType == THORN_ENTITY_COMPOUND || secondaryType == THORN_ENTITY_DEFORMABLE)
        {
            ICompoundControl* compound = (*secondaryEntry)->m_CompoundControl;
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
    GetRetailRelativePosition(primary, &primary->m_Snap.pos);
    CopyPoseWordsForward(&primaryXform.translation, &primary->m_Snap.pos);
    primary = *primaryEntry;
    GetRetailRelativeOrientation(primary, &primary->m_Snap.orient);
    CopyPoseWordsForward(&primaryXform.rotation, &primary->m_Snap.orient);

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
    if (primaryEntry != nullptr && (*primaryEntry)->m_Snap.type == THORN_ENTITY_SCENE)
    {
        // The SCENE type getter (LAB_06f4a300) is a plain field read.
        CThornEntity* primary = *primaryEntry;
        IFogControl* control = primary->m_FogControl;
        if (control != nullptr)
            control->GetPacked(reinterpret_cast<ThornFog8*>(&primary->m_LiveSceneBlob[7]));
        // Retail keeps the entity pointer captured before the GET.
        std::memcpy(&m_FogCapturePacked, &primary->m_LiveSceneBlob[7], sizeof(m_FogCapturePacked));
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
            if ((*primaryEntry)->m_Snap.type == THORN_ENTITY_SCENE)
            {
                // Less and unordered skip the discrete fields.
                const bool snapDiscrete = u >= 1.0f;
                CThornEntity* primary = *primaryEntry;
                ThornSceneFogSnapshot out;
                std::memcpy(&out, primary->m_LiveSceneBlob, sizeof(out));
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
                ApplySceneBlob(primary, &out, 0);
                ApplySceneFog(primary, (unsigned char)m_FogMask);
            }
        }
    }
    return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
}

unsigned char CThornEvent::StartPsysPropAnim(ThornScene* scene)
{
    // LAB_06f489a0: primary lookup only.
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    if (primary != nullptr && primary->m_Snap.type == THORN_ENTITY_PSYS)
    {
        IPSysControl* control = primary->m_PsysControl;
        if (control != nullptr)
            control->GetSparam(&primary->m_PsysRuntimeSparam);
        m_SparamCapture = primary->m_PsysRuntimeSparam;
    }
    // Flags/duration/start are read after the capture callbacks.
    ApplyEndTime(this);
    return 1;
}

unsigned char CThornEvent::StartReverbPropAnim(ThornScene* scene)
{
    // LAB_06f491e0: primary lookup only.
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr && (*primaryEntry)->m_Snap.type == THORN_ENTITY_SCENE)
    {
        IReverbControl* control = (*primaryEntry)->m_ReverbControl;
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
            if (primary->m_Snap.type == THORN_ENTITY_SCENE)
            {
                IReverbControl* control = (*primaryEntry)->m_ReverbControl;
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
    if (primary != nullptr && primary->m_Snap.type == THORN_ENTITY_SOUND)
    {
        float capturedWords[8];
        CaptureAudioFromEntity(primary, capturedWords);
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
            if (secondary != nullptr && secondary->m_Snap.type == THORN_ENTITY_SOUND)
                std::memcpy(&to, secondary->m_Audio, sizeof(to)); // no foreign GET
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
            std::memcpy(&out, primary->m_Audio, sizeof(out));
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
            ApplyAudioProps(primary, outWords);
        }
    }
    return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
}

unsigned char CThornEvent::StartFloorHeightAnim(ThornScene* scene)
{
    // FUN_06f497b0: primary capture, then the secondary lookup.
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr && (*primaryEntry)->m_Snap.type == THORN_ENTITY_DEFORMABLE)
    {
        CThornEntity* primary = *primaryEntry;
        ICompoundControl* control = primary->m_CompoundControl;
        if (control != nullptr)
            control->GetFloorHeight(&m_FloorCapture);
        else
        {
            // One widened load feeds both stores; reloading would add a
            // denormal exception between them.
            const double height = (double)primary->m_Snap.floorHeight;
            primary->m_FloorHeight = (float)height;
            m_FloorCapture = (float)height;
        }
    }
    if (m_SecondaryIndex != -1)
    {
        CThornEntity* secondary = scene->EntityAt(m_SecondaryIndex);
        if (secondary != nullptr)
        {
            GetRetailRelativePosition(secondary, &secondary->m_Snap.pos);
            m_FloorTarget = secondary->m_Snap.pos.y;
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
        if (secondaryEntry == nullptr || primary->m_IkControl == nullptr)
            return 0;
        Vector pos;
        Matrix orient;
        BuildIkPose(this, primary, secondaryEntry, &pos, &orient);
        PackIkDesc();
        return HrToAl(primary->m_IkControl->StartIk(&m_IkDesc.common, &pos, &orient));
    }
    if (m_NativeEventType == THORN_TYPE_START_SUB_SCENE)
    {
        ApplyEndTime(this);
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary == nullptr || primary->m_ScriptControl == nullptr)
            return 0;
        IScriptControl* control = primary->m_ScriptControl;
        const __int64 converted = (__int64)m_SubSceneStartTime;
        const unsigned int lowWord = (unsigned int)converted;
        int startValue;
        startValue = (int)lowWord;
        return HrToAl(control->Start(startValue));
    }
    if (m_NativeEventType == THORN_TYPE_START_PSYS)
    {
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary == nullptr || primary->m_PsysControl == nullptr)
            return 0;
        return HrToAl(primary->m_PsysControl->Start());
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
    if (m_Type < THORN_EVENT_TYPE_MIN || m_Type > THORN_EVENT_TYPE_MAX)
    {
        ThornFdump("Start attempted on event with unknown type\n");
        return 0;
    }
    if (m_Type == THORN_TYPE_USER_EVENT)
    {
        ApplyEndTime(this);
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary == nullptr || primary->m_UserEventControl == nullptr)
            return 0;
        IUserEventControl* control = primary->m_UserEventControl;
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
        if (primary == nullptr || primary->m_CompoundControl == nullptr)
            return 0;
        // LAB_06f43cd0: slot 3 with event +0x28, the whole motion descriptor.
        return HrToAl(primary->m_CompoundControl->StartMotion(GetDesc()));
    }

    if (m_Type == THORN_TYPE_START_SOUND)
    {
        ApplyEndTime(this);
        if (primary == nullptr || primary->m_SoundControl == nullptr)
            return 0;
        return HrToAl(primary->m_SoundControl->StartSound(GetDesc(), timeMs));
    }


    if (m_Type == THORN_TYPE_LIGHT_PROP_ANIM)
    {
        // LAB_06f456e0: GET into the entity blob, copy 0x24 dwords -> event +0xe8.
        if (primary != nullptr && (primary->m_Snap.type == THORN_ENTITY_LIGHT ||
                                   primary->m_Snap.type == THORN_ENTITY_SCENE))
        {
            CaptureLiveLightProps(primary, &m_LightCapture);
            UnpackEntityLightProps(primary, &m_LightCapture);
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
        if (primary == nullptr || primary->m_CompoundControl == nullptr)
            return 0;
        return HrToAl(primary->m_CompoundControl->ConnectHardpoints(GetDesc()));
    }

    if (m_Type == THORN_TYPE_START_IK)
    {
        // LAB_06f44140: both lookups + IIKControl; inverse after the hardpoint;
        // FUN_06f2e440; forward Csys; slot 3. Returns 0 on a miss.
        ApplyEndTime(this);
        if (primary == nullptr || secondary == nullptr || primary->m_IkControl == nullptr)
            return 0;
        Vector pos;
        Matrix orient;
        BuildIkPose(this, primary, &secondary, &pos, &orient);
        // Event +0x28: the descriptor, IK fields included.
        return HrToAl(primary->m_IkControl->StartIk(GetDesc(), &pos, &orient));
    }

    if (m_Type == THORN_TYPE_START_PSYS)
    {
        // LAB_06f48760 is the one retail Start without the end-time prologue:
        // EndTimeMs stays as ApplyDesc (FUN_06f48700) left it, StartTime +
        // DurationMs, so a START_PSYS with USE_SCRIPT_DURATION ends at its own
        // start time rather than running unbounded. Retail quirk, kept.
        if (primary == nullptr || primary->m_PsysControl == nullptr)
            return 0;
        return HrToAl(primary->m_PsysControl->Start());
    }

    if (m_Type != THORN_TYPE_REVERB_PROP_ANIM)
        return 0;

    // LAB_06f491e0: type 9 GET slot 4; NULL control -> 0, 0, 1.0, 1.0.
    if (primary != nullptr && primary->m_Snap.type == THORN_ENTITY_SCENE)
    {
        if (primary->m_ReverbControl != nullptr)
        {
            primary->m_ReverbControl->GetReverb(&m_ReverbCapture[0], &m_ReverbCapture[1],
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
            if (primary->m_CompoundControl != nullptr)
            {
                ICompoundControl* control = primary->m_CompoundControl;
                PackMotionDesc();
                control->StopMotion(&m_MotionDesc.common);
            }
            break;
        case THORN_TYPE_START_SOUND:
            if (primary->m_SoundControl != nullptr)
                primary->m_SoundControl->StopSound(&m_Desc);
            break;
        case THORN_TYPE_START_IK:
            // The secondary lookup comes first, even for negative keys.
            if (scene->EntityAt(m_SecondaryIndex) != nullptr && primary->m_IkControl != nullptr)
            {
                IIKControl* control = primary->m_IkControl;
                PackIkDesc();
                control->StopIk(&m_IkDesc.common);
            }
            break;
        case THORN_TYPE_CONNECT_HARDPOINTS:
            if (primary->m_CompoundControl != nullptr)
            {
                ICompoundControl* control = primary->m_CompoundControl;
                PackConnectDesc();
                control->DisconnectHardpoints(&m_ConnectDesc.common);
            }
            break;
        case THORN_TYPE_START_SUB_SCENE:
            if (primary->m_ScriptControl != nullptr)
                primary->m_ScriptControl->Stop();
            break;
        case THORN_TYPE_START_PSYS:
            if (primary->m_PsysControl != nullptr)
                primary->m_PsysControl->StopEffect();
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
        if (primary != nullptr && primary->m_UserEventControl != nullptr)
        {
            IUserEventControl* control = primary->m_UserEventControl;
                control->StopUserEvent(&m_UserEventDesc);
        }
        return 0;
    }
    if (scene == nullptr)
        return 0;
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);

    if (m_Type == THORN_TYPE_START_MOTION && primary != nullptr && primary->m_CompoundControl != nullptr)
        primary->m_CompoundControl->StopMotion(GetDesc());
    else if (m_Type == THORN_TYPE_START_SOUND && primary != nullptr && primary->m_SoundControl != nullptr)
        primary->m_SoundControl->StopSound(&m_Desc);
    else if (m_Type == THORN_TYPE_START_SUB_SCENE && primary != nullptr &&
             primary->m_ScriptControl != nullptr)
        primary->m_ScriptControl->Stop();
    else if (m_Type == THORN_TYPE_START_PSYS && primary != nullptr && primary->m_PsysControl != nullptr)
        primary->m_PsysControl->StopEffect();
    else if (m_Type == THORN_TYPE_CONNECT_HARDPOINTS && primary != nullptr &&
             primary->m_CompoundControl != nullptr)
    {
        primary->m_CompoundControl->DisconnectHardpoints(GetDesc());
    }
    else if (m_Type == THORN_TYPE_START_IK && primary != nullptr && primary->m_IkControl != nullptr)
    {
        // LAB_06f44860: both indices must resolve before IIKControl slot 4;
        // a missing secondary silently skips the stop.
        if (m_SecondaryIndex >= 0 && scene->EntityAt(m_SecondaryIndex) != nullptr)
            primary->m_IkControl->StopIk(GetDesc());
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
            if (secondary != nullptr && secondary->m_Snap.type == THORN_ENTITY_CAMERA)
                CaptureCameraProps(secondary, targetValues);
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
                resultValues[index] = primary->m_CameraRuntimeProps[index];
            InterpolateCameraProps(resultValues, targetValues, m_CamCapture, &progress, m_CamMask);
            ApplyCameraProps(primary, resultValues);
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
            if (secondary != nullptr && secondary->m_Snap.type == THORN_ENTITY_PSYS)
                target = secondary->m_PsysRuntimeSparam;
        }
        CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
        if (primaryEntry != nullptr)
        {
            ThornExtendedProgress progress;
            EvaluateProgressExtended(timeMs, &progress, false);
            float scale;
            StoreAnimTValue(&progress, &scale);
            // The primary's type and cache are read after the curve call.
            if ((*primaryEntry)->m_Snap.type == THORN_ENTITY_PSYS)
            {
                CThornEntity* primary = *primaryEntry;
                float result;
                result = primary->m_PsysRuntimeSparam;
                if ((m_PsysMask & THORN_PSYS_BIT_SPARAM) != 0)
                {
                    result = (target - m_SparamCapture) * scale + m_SparamCapture;
                }
                ApplyPsysSparam(primary, &result);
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
            if ((*secondaryEntry)->m_Snap.type == THORN_ENTITY_LIGHT)
            {
                CThornEntity* secondary = *secondaryEntry;
                ThornLightProps& live = secondary->m_LightEntityDescriptor;
                if (secondary->m_D3DLightControl != nullptr)
                {
                    // The control is reread before each call.
                    secondary->m_D3DLightControl->GetLight(&live.type);
                    secondary->m_D3DLightControl->GetOn(&live.on);
                    secondary->m_D3DLightControl->GetDirection(&live.direction);
                }
                else if (secondary->m_LightControl != nullptr)
                {
                    secondary->m_LightControl->GetColor(live.color);
                    secondary->m_LightControl->GetDirection(&live.direction);
                    secondary->m_LightControl->GetRange(&live.rangeTemp);
                    secondary->m_LightControl->GetCutoff(&live.cutoffTemp);
                    secondary->m_LightControl->GetInfinite(&live.infinite);
                    secondary->m_LightControl->GetOn(&live.on);
                    ConvertCompactLightRetail(reinterpret_cast<const unsigned char*>(&live),
                                              reinterpret_cast<unsigned char*>(&live.type));
                }
                target = live;
            }
            else if ((*secondaryEntry)->m_Snap.type == THORN_ENTITY_SCENE)
            {
                CThornEntity* secondary = *secondaryEntry;
                if (secondary->m_LightControl != nullptr)
                    secondary->m_LightControl->GetColor(reinterpret_cast<int*>(secondary->m_LiveSceneBlob));
                // Retail keeps color 2 in EBX rather than in the target copy;
                // all three feed the colour interpolation either way.
                std::memcpy(target.color, secondary->m_LiveSceneBlob, sizeof(target.color));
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
        if ((*primaryEntry)->m_Snap.type == THORN_ENTITY_LIGHT)
            output = (*primaryEntry)->m_LightEntityDescriptor;
        else if ((*primaryEntry)->m_Snap.type == THORN_ENTITY_SCENE)
        {
            // Only the three colour words reach the scene sink; the rest is
            // zeroed here instead of retail's stack garbage.
            std::memcpy(output.color, (*primaryEntry)->m_LiveSceneBlob, sizeof(output.color));
        }
        EvalLightProps(&output, &m_LightCapture, &target, &m_LightMask, &u);
        if ((*primaryEntry)->m_Snap.type == THORN_ENTITY_LIGHT)
            ApplyEntityLightRuntimeProps(*primaryEntry, &output);
        else if ((*primaryEntry)->m_Snap.type == THORN_ENTITY_SCENE)
        {
            unsigned int sceneSnapshot[15];
            std::memcpy(sceneSnapshot, (*primaryEntry)->m_LiveSceneBlob, sizeof(sceneSnapshot));
            std::memcpy(sceneSnapshot, output.color, sizeof(output.color));
            // Retail passes -1 for both remaining arguments; the third is unused.
            ApplySceneBlob(*primaryEntry, sceneSnapshot, 0xff);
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
        GetRetailRelativePosition(primary, &primary->m_Snap.pos);
        m_CapturePos = primary->m_Snap.pos;
        primary = *primaryEntry;
        GetRetailRelativeOrientation(primary, &primary->m_Snap.orient);
        CI3DMathEngine* math = AcquireSceneEventMathEngine();
        SpatialMatrixToQuaternion(math, m_CaptureQuat, &primary->m_Snap.orient);

        // The index is reread after the primary math callback.
        CThornEntity** secondaryEntry = m_SecondaryIndex != -1 ? scene->FindEntityEntry(m_SecondaryIndex) : nullptr;
        if (secondaryEntry != nullptr)
        {
            CThornEntity* secondary = *secondaryEntry;
            GetRetailRelativePosition(secondary, &secondary->m_Snap.pos);
            m_TargetPos = secondary->m_Snap.pos;
            secondary = *secondaryEntry;
            GetRetailRelativeOrientation(secondary, &secondary->m_Snap.orient);
            math = AcquireSceneEventMathEngine();
            SpatialMatrixToQuaternion(math, m_TargetQuat, &secondary->m_Snap.orient);
            if (m_TargetPart != nullptr && m_TargetType != 0)
            {
                const int secondaryType = (*secondaryEntry)->m_Snap.type;
                // The name is reread after the type getter.
                const char* partName = m_TargetPart;
                if (partName != nullptr &&
                    (secondaryType == THORN_ENTITY_COMPOUND || secondaryType == THORN_ENTITY_DEFORMABLE))
                {
                    ICompoundControl* compound = (*secondaryEntry)->m_CompoundControl;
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
    GetRetailRelativePosition(secondary, &secondary->m_Snap.pos);
    Copy3(&child.translation, &secondary->m_Snap.pos);
    secondary = *secondaryEntry;
    GetRetailRelativeOrientation(secondary, &secondary->m_Snap.orient);
    Copy9(&child.rotation, &secondary->m_Snap.orient);
    if (m_TargetPart != nullptr && m_TargetType != 0)
    {
        const int secondaryType = (*secondaryEntry)->m_Snap.type;
        if (secondaryType == THORN_ENTITY_COMPOUND || secondaryType == THORN_ENTITY_DEFORMABLE)
        {
            ICompoundControl* compound = (*secondaryEntry)->m_CompoundControl;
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
            GetRetailRelativePosition(primary, &primary->m_Snap.pos);
            Vector direction;
            if (BuildAttachLookDirection(&direction, &target, &primary->m_Snap.pos))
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
    if (secondary->m_MotionPath == nullptr)
        return RetailStillRunningPredicate(timeMs, m_EndTimeMs);

    // PATH's progress slot is FUN_06f454f0; its extended result is stored once.
    const float percent = EvaluateControlBackedCurve(m_PercentDelta, timeMs);
    Vector position;
    Matrix orientation;
    CThornEntity* primary = *primaryEntry;
    GetRetailRelativePosition(primary, &primary->m_Snap.pos);
    Copy3(&position, &primary->m_Snap.pos);
    primary = *primaryEntry;
    GetRetailRelativeOrientation(primary, &primary->m_Snap.orient);
    Copy9(&orientation, &primary->m_Snap.orient);

    Vector pathVector;
    if ((m_Desc.flags & THORN_FLAG_POSITION) != 0 &&
        secondary->m_MotionPath->GetPositionAt(percent, &pathVector) == GR_OK)
    {
        Transform pathXform;
        TransformSetIdentity(pathXform);
        GetRetailRelativeOrientation(secondary, &secondary->m_Snap.orient);
        Copy9(&pathXform.rotation, &secondary->m_Snap.orient);
        GetRetailRelativePosition(secondary, &secondary->m_Snap.pos);
        Copy3(&pathXform.translation, &secondary->m_Snap.pos);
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
            if (secondary->m_MotionPath->GetTangentAt(percent, &pathVector) == GR_OK)
            {
                Transform pathXform;
                TransformSetIdentity(pathXform);
                GetRetailRelativeOrientation(secondary, &secondary->m_Snap.orient);
                Copy9(&pathXform.rotation, &secondary->m_Snap.orient);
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
            if (secondary->m_MotionPath->GetOrientationAt(percent, &quaternionWords) == GR_OK)
            {
                Quaternion quat;
                quat = quaternionWords;
                Matrix pathMatrix;
                CI3DMathEngine* math = AcquireSceneEventMathEngine();
                math->QuaternionToMatrix(pathMatrix, quat);
                GetRetailRelativeOrientation(secondary, &secondary->m_Snap.orient);
                // The getter's result pointer is kept across the next acquire.
                const Matrix* secondaryMatrix = &secondary->m_Snap.orient;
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
        ICompoundControl* captureControl = primary->m_CompoundControl;
        if (captureControl != nullptr)
            captureControl->GetFloorHeight(&m_FloorCapture);
        else
            m_FloorCapture = primary->m_FloorHeight;
        // The secondary ID is read after the primary GET callback.
        if (m_SecondaryIndex != -1)
        {
            CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
            if (secondaryEntry != nullptr)
            {
                CThornEntity* secondary = *secondaryEntry;
                GetRetailRelativePosition(secondary, &secondary->m_Snap.pos);
                m_FloorTarget = secondary->m_Snap.pos.y;
                if (m_TargetPart != nullptr && m_TargetType != 0)
                {
                    const int secondaryType = (*secondaryEntry)->m_Snap.type;
                    if (m_TargetPart != nullptr &&
                        (secondaryType == THORN_ENTITY_COMPOUND || secondaryType == THORN_ENTITY_DEFORMABLE))
                    {
                        ICompoundControl* hardpointControl = (*secondaryEntry)->m_CompoundControl;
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
        ICompoundControl* outputControl = primary->m_CompoundControl;
        if (outputControl != nullptr)
        {
            float height;
            InterpolateFloorHeight(&m_FloorCapture, &m_FloorTarget, &scale, &height);
            ThornSetFloorHeight(outputControl, &height);
            primary->m_FloorHeight = height;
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
            if (secondaryEntry != nullptr && primary->m_IkControl != nullptr)
            {
                Vector pos;
                Matrix orient;
                BuildIkPose(this, primary, secondaryEntry, &pos, &orient);
                PackIkDesc();
                primary->m_IkControl->UpdateIk(&m_IkDesc.common, &pos, &orient);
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
                 primary->m_IkControl != nullptr)
        {
            // LAB_06f444f0: same pose build as Start; IIKControl slot 5.
            Vector pos;
            Matrix orient;
            BuildIkPose(this, primary, &secondary, &pos, &orient);
            primary->m_IkControl->UpdateIk(GetDesc(), &pos, &orient);
        }
        else if (m_Type == THORN_TYPE_REVERB_PROP_ANIM && m_ReverbMask != 0 && primary != nullptr &&
                 primary->m_ReverbControl != nullptr && primary->m_Snap.type == THORN_ENTITY_SCENE)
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
            primary->m_ReverbControl->SetReverb(BitCast<unsigned int>(out[0]), out[1], out[2], out[3]);
        }

    }

    return RetailStillRunningPredicate(timeMs, m_EndTimeMs);
}
