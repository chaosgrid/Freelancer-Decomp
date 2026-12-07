// The helper functions of the Thorn scene code that the event, entity and scene files share:
// csys inversion and transforms, pose copies, and light property conversion and application.
//
// Declared in ThornSceneInternal.h.
//
// Retail: Thorn.dll, the helper functions of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "Port/BitCast.h"
#include "ReadFile/ReadFile.h"

#include <cfloat>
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

CI3DMathEngine* g_SceneEventMathEngine = nullptr; // DAT_06f61e20: retained, no Release.
CI3DMathEngine* g_SceneCsysMathEngine = nullptr; // DAT_06f61e1c: retained, no Release.


CI3DMathEngine* AcquireSceneCsysMathEngine()
{
    return MathEngineCached(g_SceneCsysMathEngine);
}

CI3DMathEngine* AcquireSceneEventMathEngine()
{
    return MathEngineCached(g_SceneEventMathEngine);
}

// Raw DWORD pose copy (FUN_06f38950/06f38a80). Forward reads/stores
// keep overlapping outputs right and avoid x87 conversion.
void CopyPoseWordsForward(float* dst, const float* src, int count)
{
    for (int index = 0; index < count; ++index)
    {
        unsigned int word;
        std::memcpy(&word, src + index, sizeof(word));
        std::memcpy(dst + index, &word, sizeof(word));
    }
}

void CopyPoseWordsForward(Vector* dst, const Vector* src)
{
    CopyPoseWordsForward(&dst->x, &src->x, 3);
}

void CopyPoseWordsForward(Matrix* dst, const Matrix* src)
{
    CopyPoseWordsForward(&dst->e[0][0], &src->e[0][0], 9);
}

void Copy3(float* dst, const float* src)
{
    dst[0] = src[0];
    dst[1] = src[1];
    dst[2] = src[2];
}

void Copy3(Vector* dst, const Vector* src)
{
    *dst = *src;
}

void Copy9(float* dst, const float* src)
{
    for (int index = 0; index < 9; ++index)
        dst[index] = src[index];
}

void Copy9(Matrix* dst, const Matrix* src)
{
    Copy9(&dst->e[0][0], &src->e[0][0]);
}

// FUN_06f23090: all three components are read before the first store, so Result may be
// Source.
void NegateVector3(Vector* result, const Vector* source)
{
    const float z = -source->z;
    const float y = -source->y;
    const float x = -source->x;
    *result = {x, y, z};
}

// FUN_06f3b670: every word is read before the first store, so Out9 may be In9. Retail moves
// the [1][0] word with integer moves and the other eight through FLD/FSTP; here all nine are
// plain assignments (docs/deviations.md, "Float copies through the x87 stack are plain
// assignments").
void Transpose9(Matrix* out9, const Matrix* in9)
{
    const float e22 = in9->e[2][2];
    const float e10 = in9->e[1][0];
    const float e12 = in9->e[1][2];
    const float e02 = in9->e[0][2];
    const float e21 = in9->e[2][1];
    const float e11 = in9->e[1][1];
    const float e01 = in9->e[0][1];
    const float e20 = in9->e[2][0];
    const float e00 = in9->e[0][0];
    out9->e[0][0] = e00;
    out9->e[0][1] = e10;
    out9->e[0][2] = e20;
    out9->e[1][0] = e01;
    out9->e[1][1] = e11;
    out9->e[1][2] = e21;
    out9->e[2][0] = e02;
    out9->e[2][1] = e12;
    out9->e[2][2] = e22;
}

// FUN_06f3b9a0: math +0x38 TransposeTransform(out, csys.Orient, csys.Pos).
// Retail consumes the result without testing the Genresult and has no
// manual-math fallback.
void TransposeTransformCsysPos(Vector* out3, const ThornCsys* csys)
{
    CI3DMathEngine* math = AcquireSceneCsysMathEngine();
    // Snapshot the live input only after factory acquisition, as retail does.
    Matrix orientation;
    Vector position;
    Vector result;
    orientation = csys->rotation;
    position = csys->translation;
    math->TransposeTransform(result, orientation, position);
    *out3 = result;
}

// FUN_06f3b970: nine then three forward DWORD copies. Reading each word
// just before its store keeps overlapping buffers right.
void PackCsysWords(void* destination, const void* orientation, const void* position)
{
    unsigned char* output = static_cast<unsigned char*>(destination);
    const unsigned char* input = static_cast<const unsigned char*>(orientation);
    for (int index = 0; index < 9; ++index)
    {
        unsigned int word;
        std::memcpy(&word, input + index * 4, sizeof(word));
        std::memcpy(output + index * 4, &word, sizeof(word));
    }
    input = static_cast<const unsigned char*>(position);
    for (int index = 0; index < 3; ++index)
    {
        unsigned int word;
        std::memcpy(&word, input + index * 4, sizeof(word));
        std::memcpy(output + 36 + index * 4, &word, sizeof(word));
    }
}

// FUN_06f3b9a0 + FUN_06f23090 + FUN_06f3b670 + pack. Inverse of parent Csys.
void InvertParentCsys(Transform* out12, const ThornCsys* csys)
{
    Vector tmp;
    TransposeTransformCsysPos(&tmp, csys);
    Vector neg;
    NegateVector3(&neg, &tmp);
    Matrix transposed;
    Transpose9(&transposed, &csys->rotation);
    PackCsysWords(out12, &transposed, &neg);
}

// FUN_06f409a0's inline negate: each component is stored before the next.
void NegateInversePositionWords(Vector* words)
{
    words->x = -words->x;
    words->y = -words->y;
    words->z = -words->z;
}

// FUN_06f40b30's inline negate runs Z/Y/X.
void NegateInverseOrientationWords(Vector* words)
{
    words->z = -words->z;
    words->y = -words->y;
    words->x = -words->x;
}

// Inline inverse in entity/event consumers uses DAT_06f61e20, distinct
// from FUN_06f3b9a0's DAT_06f61e1c. The foreign output is consumed even
// when its Genresult reports failure.
void InvertEventParentCsys(Transform* out12, const ThornCsys* csys,
                           EventInverseNegateOrder negateOrder)
{
    CI3DMathEngine* math = AcquireSceneEventMathEngine();
    Matrix orientationInput;
    Vector positionInput;
    Vector transformedPosition;
    orientationInput = csys->rotation;
    positionInput = csys->translation;
    math->TransposeTransform(transformedPosition, orientationInput, positionInput);
    Vector tmp;
    tmp = transformedPosition;
    Vector neg;
    if (negateOrder == EventInverseNegateOrder::SHARED)
        NegateVector3(&neg, &tmp);
    else
    {
        neg = tmp;
        if (negateOrder == EventInverseNegateOrder::POSITION)
            NegateInversePositionWords(&neg);
        else
            NegateInverseOrientationWords(&neg);
    }
    // Raw transpose (integer moves), as in the inline inverse of FUN_06f409a0/06f40b30.
    Matrix transposed;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            BitCopy(transposed.e[row][column], csys->rotation.e[column][row]);
    }
    PackCsysWords(out12, &transposed, &neg);
}

// Retail calls the typed foreign slots without native wrapper guards.
Genresult SceneMathTransform(CI3DMathEngine* math, Vector* out, const Transform* xform, const Vector* source)
{
    // All callers pass a distinct output buffer.
    Transform transformInput;
    Vector sourceInput;
    Vector result;
    transformInput = *xform;
    sourceInput = *source;
    const Genresult status = math->TransformXform(result, transformInput, sourceInput);
    *out = result;
    return status;
}

Genresult SceneMathMulMatrix(CI3DMathEngine* math, Matrix* out, const Matrix* a, const Matrix* b)
{
    Matrix leftInput;
    Matrix rightInput;
    Matrix result;
    leftInput = *a;
    rightInput = *b;
    const Genresult status = math->MulMatrix(result, leftInput, rightInput);
    *out = result;
    return status;
}

void SpatialMatrixToQuaternion(CI3DMathEngine* math, Quaternion& destination, const void* source)
{
    Matrix matrixInput;
    std::memcpy(&matrixInput, source, sizeof(matrixInput));
    math->MatrixToQuaternion(destination, matrixInput);
}

float ReadRetailFloat(const unsigned char* blob, unsigned int offset)
{
    float value = 0.0f;
    std::memcpy(&value, blob + offset, sizeof(value));
    return value;
}

int ReadRetailInt(const unsigned char* blob, unsigned int offset)
{
    int value = 0;
    std::memcpy(&value, blob + offset, sizeof(value));
    return value;
}

void WriteRetailFloat(unsigned char* blob, unsigned int offset, float value)
{
    std::memcpy(blob + offset, &value, sizeof(value));
}

void WriteRetailInt(unsigned char* blob, unsigned int offset, int value)
{
    std::memcpy(blob + offset, &value, sizeof(value));
}

// FUN_06f2eb20: compact source record (+0x00..+0x24) to the retail light
// record (+0x00..+0x64). ThornLightProps is a port-side normalized record,
// so its adapter is kept separate from this raw-layout code.
void ConvertCompactLightRetail(const unsigned char* source, unsigned char* target)
{
    const float LIGHT_PI = 3.14159274101257324f;             // 0x40490fdb
    const double LIGHT_PI_DOUBLE = 3.1415927410125732421875; // 0x400921fb60000000
    const float DEGREES_TO_RADIANS = 0.0174532924f;          // 0x3c8efa35
    const float CUTOFF_WIDEN = 1.1f;                         // 0x3f8ccccd
    const float COLOR_SCALE = 1.0f / 255.0f;                 // 0x3b808081
    const double MINIMUM_RANGE = 0.0001;                     // 0x3f1a36e2eb1c432d
    const double FLOAT_MAXIMUM = FLT_MAX;                    // 0x47efffffe0000000
    const float MINIMUM_ATTENUATION = 0.0001f;               // 0x38d1b717
    // Type 3 leaves +0x60/+0x64 untouched; type 1 is an ordered negative cutoff.
    if (ReadRetailInt(source, 0x24) != 0)
        WriteRetailInt(target, 0x00, 3);
    else
    {
        const float cutoff = ReadRetailFloat(source, 0x1c);
        if (cutoff < 0.0f)
        {
            WriteRetailInt(target, 0x00, 1);
            WriteRetailFloat(target, 0x60, LIGHT_PI);
            WriteRetailFloat(target, 0x64, LIGHT_PI);
        }
        else
        {
            WriteRetailInt(target, 0x00, 2);
            // A float times a float fits a double exactly (at PC 24 it is rounded to 24 bits
            // first), so the local holds the x87 value. NaN takes the clamp.
            double theta = cutoff * static_cast<double>(DEGREES_TO_RADIANS);
            if (!(theta < LIGHT_PI_DOUBLE))
                theta = LIGHT_PI_DOUBLE;
            WriteRetailFloat(target, 0x60, static_cast<float>(theta));
            const float phi = theta * CUTOFF_WIDEN < LIGHT_PI
                ? static_cast<float>(theta * CUTOFF_WIDEN) : LIGHT_PI;
            WriteRetailFloat(target, 0x64, phi);
        }
    }
    // Each integer is widened to double, so it enters the product unrounded as with FILD.
    const float red = static_cast<float>(ReadRetailInt(source, 0x00) * static_cast<double>(COLOR_SCALE));
    const float green = static_cast<float>(ReadRetailInt(source, 0x04) * static_cast<double>(COLOR_SCALE));
    const float blue = static_cast<float>(ReadRetailInt(source, 0x08) * static_cast<double>(COLOR_SCALE));
    WriteRetailFloat(target, 0x04, red);
    WriteRetailFloat(target, 0x08, green);
    WriteRetailFloat(target, 0x0c, blue);
    WriteRetailFloat(target, 0x10, 1.0f);
    std::memset(target + 0x14, 0, 0x10);
    std::memset(target + 0x24, 0, 0x10);
    WriteRetailFloat(target, 0x50, 1.0f);
    // Below 0.0001 (strictly less; NaN takes the second branch).
    const float range = ReadRetailFloat(source, 0x18);
    if (range < MINIMUM_RANGE)
    {
        WriteRetailFloat(target, 0x58, MINIMUM_ATTENUATION);
        WriteRetailFloat(target, 0x54, 0.0f);
        WriteRetailFloat(target, 0x5c, 0.0f);
        WriteRetailFloat(target, 0x4c, static_cast<float>(std::sqrt(FLOAT_MAXIMUM)));
    }
    else
    {
        WriteRetailFloat(target, 0x54, 1.0f);
        WriteRetailFloat(target, 0x58, 0.0f);
        WriteRetailFloat(target, 0x5c, static_cast<float>(1.0 / (static_cast<double>(range) * range * 0.25)));
        WriteRetailFloat(target, 0x4c, static_cast<float>(static_cast<double>(range) + range));
    }
}

void ConvertCompactLight(ThornLightProps* blob)
{
    unsigned char source[0x28];
    std::memcpy(source, blob, sizeof(source));
    ThornRetailLightTarget target;
    ConvertCompactLightRetail(source, target.Bytes);
    blob->Type = ReadRetailInt(target.Bytes, 0x00);
    for (int index = 0; index < 4; ++index)
        blob->Diffuse[index] = ReadRetailFloat(target.Bytes, (unsigned int)(0x04 + index * 4));
    blob->Range = ReadRetailFloat(target.Bytes, 0x4c);
    for (int index = 0; index < 3; ++index)
        blob->Atten[index] = ReadRetailFloat(target.Bytes, (unsigned int)(0x54 + index * 4));
    // Type3 leaves these two output words untouched in retail.
    if (ReadRetailInt(source, 0x24) == 0)
    {
        std::memcpy(&blob->Theta, target.Bytes + 0x60, sizeof(blob->Theta));
        std::memcpy(&blob->Cutoff, target.Bytes + 0x64, sizeof(blob->Cutoff));
    }
    blob->Specular[0] = 0.0f;
    blob->Specular[1] = 0.0f;
    blob->Specular[2] = 0.0f;
    blob->Specular[3] = 0.0f;
    blob->Ambient[0] = 0.0f;
    blob->Ambient[1] = 0.0f;
    blob->Ambient[2] = 0.0f;
    blob->Ambient[3] = 0.0f;
}

void CThornEntity::UnpackLightProps(const ThornLightProps* in)
{
    if (in == nullptr)
        return;
    if (m_Snap.Type == THORN_ENTITY_SCENE || m_Snap.Type == THORN_ENTITY_SUB_SCENE)
    {
        m_SceneAmbient[0] = in->Color[0];
        m_SceneAmbient[1] = in->Color[1];
        m_SceneAmbient[2] = in->Color[2];
        return;
    }
    m_LightOn = in->On;
    m_LightInfinite = in->Infinite;
    m_LightType = in->Type;
    m_LightColor[0] = (float)in->Color[0];
    m_LightColor[1] = (float)in->Color[1];
    m_LightColor[2] = (float)in->Color[2];
    Copy3(&m_LightDirection, &in->Direction);
    m_LightRange = in->Range;
    m_LightCutoff = in->Cutoff;
    m_LightTheta = in->Theta;
    Copy3(m_LightDiffuse, in->Diffuse);
    Copy3(m_LightSpecular, in->Specular);
    Copy3(m_LightAmbient, in->Ambient);
    Copy3(m_LightAtten, in->Atten);
}

int LightColorToInteger(const float* value)
{
    // Float * 255.0, qword _ftol, low 32 bits kept.
    const __int64 converted = (__int64)((double)(*value) * 255.0);
    const unsigned int word = (unsigned int)converted;
    int result;
    result = (int)word;
    return result;
}

void CThornEntity::ApplyLightProps(const ThornLightProps* props)
{
    static const float piOver180 = 0.017453292f; // Retail 0x3c8efa35.
    ID3DLightControl* d3DLight = m_D3DLightControl;
    ThornLightProps& live = m_LightEntityDescriptor;
    for (int index = 0; index < 36; ++index)
    {
        unsigned int word;
        std::memcpy(&word, reinterpret_cast<const unsigned char*>(props) +
                               index * sizeof(word), sizeof(word));
        std::memcpy(reinterpret_cast<unsigned char*>(&live) +
                        index * sizeof(word), &word, sizeof(word));
    }
    if (d3DLight != nullptr)
    {
        d3DLight->SetOn(live.On);
        m_D3DLightControl->SetDirection(&live.Direction);
        m_D3DLightControl->SetLight(&live.Type);
    }
    ILightControl* light = m_LightControl;
    if (light == nullptr)
        return;

    int color[3];
    color[0] = LightColorToInteger(&live.Diffuse[0]);
    color[1] = LightColorToInteger(&live.Diffuse[1]);
    color[2] = LightColorToInteger(&live.Diffuse[2]);
    light->SetColor(color);
    m_LightControl->SetDirection(&live.Direction);
    m_LightControl->SetRange(live.Range);
    if (live.Type == THORN_LIGHT_POINT)
        m_LightControl->SetCutoff(-1.0f);
    else
        m_LightControl->SetCutoff(live.Cutoff * piOver180);
    m_LightControl->SetInfinite((live.Type == THORN_LIGHT_DIRECT) ? 1 : 0);
    m_LightControl->SetOn(live.On);
}
