// Declarations shared by the Thorn scene source files: the types and templates of the animation,
// csys, light and monitor-link helpers, and the declarations of the helper functions that more
// than one of ThornEvent.cpp, ThornEntity.cpp and ThornScene.cpp call (defined in
// ThornSceneHelpers.cpp).
//
// The helper functions have external linkage so that each is one function, as when the scene
// code was one file.

#pragma once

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

extern CI3DMathEngine* g_SceneEventMathEngine; // ThornSceneHelpers.cpp
extern CI3DMathEngine* g_SceneCsysMathEngine;  // ThornSceneHelpers.cpp


    CI3DMathEngine* AcquireSceneCsysMathEngine()
;

    CI3DMathEngine* AcquireSceneEventMathEngine()
;

    // Raw DWORD pose copy (FUN_06f38950/06f38a80). Forward reads/stores
    // keep overlapping outputs right and avoid x87 conversion.
    void CopyPoseWordsForward(float* dst, const float* src, int count)
;

    void CopyPoseWordsForward(Vector* dst, const Vector* src)
;

    void CopyPoseWordsForward(Matrix* dst, const Matrix* src)
;

    void Copy3(float* dst, const float* src)
;

    void Copy3(Vector* dst, const Vector* src)
;

    void Copy9(float* dst, const float* src)
;

    void Copy9(Matrix* dst, const Matrix* src)
;

    // FUN_06f23090: separate input/output, all FLD/FCHS before stores.
    void NegateVector3(Vector* result, const Vector* source)
;

    // FUN_06f3b670: every word is read before the first store; word [1][0] is a raw copy.
    void Transpose9(Matrix* out9, const Matrix* in9)
;

    // FUN_06f3b9a0: math +0x38 TransposeTransform(out, csys.orient, csys.pos).
    // Retail consumes the result without testing the Genresult and has no
    // manual-math fallback.
    void TransposeTransformCsysPos(Vector* out3, const ThornCsys* csys)
;

    // FUN_06f3b970: nine then three forward DWORD copies. Reading each word
    // just before its store keeps overlapping buffers right.
    void PackCsysWords(void* destination, const void* orientation, const void* position)
;

    // FUN_06f3b9a0 + FUN_06f23090 + FUN_06f3b670 + pack. Inverse of parent Csys.
    void InvertParentCsys(Transform* out12, const ThornCsys* csys)
;


enum class EventInverseNegateOrder
{
    SHARED,
    POSITION,
    ORIENTATION
};

    // FUN_06f409a0's inline negate: each component is stored before the next.
    void NegateInversePositionWords(Vector* words)
;

    // FUN_06f40b30's inline negate runs Z/Y/X.
    void NegateInverseOrientationWords(Vector* words)
;

    // Inline inverse in entity/event consumers uses DAT_06f61e20, distinct
    // from FUN_06f3b9a0's DAT_06f61e1c. The foreign output is consumed even
    // when its Genresult reports failure.
    void InvertEventParentCsys(Transform* out12, const ThornCsys* csys,
                               EventInverseNegateOrder negateOrder = EventInverseNegateOrder::SHARED)
;

    // Retail calls the typed foreign slots without native wrapper guards.
    Genresult SceneMathTransform(CI3DMathEngine* math, Vector* out, const Transform* xform, const Vector* source)
;

    Genresult SceneMathMulMatrix(CI3DMathEngine* math, Matrix* out, const Matrix* a, const Matrix* b)
;


struct ThornRetailLightTarget
{
    unsigned char bytes[0x68];
};

static_assert(sizeof(ThornRetailLightTarget) == 0x68, "retail compact light target size");

    float ReadRetailFloat(const unsigned char* blob, unsigned int offset)
;

    int ReadRetailInt(const unsigned char* blob, unsigned int offset)
;

    void WriteRetailFloat(unsigned char* blob, unsigned int offset, float value)
;

    void WriteRetailInt(unsigned char* blob, unsigned int offset, int value)
;

    // FUN_06f2eb20: compact source record (+0x00..+0x24) to the retail light
    // record (+0x00..+0x64). ThornLightProps is a port-side normalized record,
    // so its adapter is kept separate from this raw-layout code.
    void ConvertCompactLightRetail(const unsigned char* source, unsigned char* target)
;

    void ConvertCompactLight(ThornLightProps* blob)
;

    void UnpackEntityLightProps(CThornEntity* entity, const ThornLightProps* in)
;


struct ThornSceneFogSnapshot
{
    unsigned int prefix[7];
    ThornFog8 fog;
};
static_assert(sizeof(ThornSceneFogSnapshot) == 15 * sizeof(unsigned int), "packed scene snapshot");
static_assert(offsetof(ThornSceneFogSnapshot, fog) == 7 * sizeof(unsigned int), "packed fog offset");

    // FUN_06f431d0(blob, mask): copy 15 dwords, mirror words 5/6 through the
    // optional output pointers, and push the colour to the light control on
    // mask bit 1.
    void ApplySceneBlob(CThornEntity* entity, const void* blob15, unsigned char mask)
;

    int LightColorToInteger(const float* value)
;

    void ApplyEntityLightRuntimeProps(CThornEntity* entity, const ThornLightProps* props)
;

    // FUN_06f409a0: m_GeoControl GetPosition, then the inline parent inverse and
    // TransformXform through the DAT_06f61e20 math engine.
    void GetRetailRelativePosition(CThornEntity* entity, Vector* position)
;

    // FUN_06f40b30: m_GeoControl GetOrientation, then the inline parent inverse
    // and MulMatrix through DAT_06f61e20. Retail still computes the inverse
    // translation although only the rotation is used. The Genresult is not tested.
    void GetRetailRelativeOrientation(CThornEntity* entity, Matrix* orientation)
;

    // FUN_06f423a0: copy 8 dwords -> entity+0xf0, SET slot 9.
    void ApplyAudioProps(CThornEntity* entity, const float* props8)
;

    void ApplyCameraProps(CThornEntity* entity, const float* fovNearFarAspect)
;

    // FUN_06f41660: erase the first link to Other.
    unsigned char RemoveMonitorLink(CThornEntity* self, CThornEntity* other)
;

    unsigned char UnbindMonitorChildren(CThornEntity* self)
;

