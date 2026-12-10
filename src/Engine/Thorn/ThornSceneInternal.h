// Declarations shared by the Thorn scene source files: the types and templates of the animation,
// csys, light and monitor-link helpers, and the declarations of the helper functions that more
// than one of ThornEvent.cpp, ThornEventPlayback.cpp, ThornEntity.cpp and ThornScene.cpp call
// (defined in ThornSceneHelpers.cpp).
//
// The helper functions have external linkage so that each is one function, as when the scene
// code was one file.

#pragma once

#include "ThornScene.h"
#include "ReadFile/ReadFile.h"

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


CI3DMathEngine* AcquireSceneCsysMathEngine();

CI3DMathEngine* AcquireSceneEventMathEngine();

// Raw word-by-word pose copy. Forward reads and stores keep overlapping outputs right and avoid
// x87 conversion.
void CopyPoseWordsForward(float* dst, const float* src, int count);

void CopyPoseWordsForward(Vector* dst, const Vector* src);

void CopyPoseWordsForward(Matrix* dst, const Matrix* src);

void Copy3(float* dst, const float* src);

void Copy3(Vector* dst, const Vector* src);

void Copy9(float* dst, const float* src);

void Copy9(Matrix* dst, const Matrix* src);

// All three components are read and negated before the first store, so result may be source.
void NegateVector3(Vector* result, const Vector* source);

// Every word is read before the first store, so out9 may be in9.
void Transpose9(Matrix* out9, const Matrix* in9);

// The math engine's TransposeTransform of the csys position by the csys rotation. As in the
// original, the result is used without testing the Genresult and there is no fallback that does
// the math by hand.
void TransposeTransformCsysPos(Vector* out3, const ThornCsys* csys);

// Nine then three forward DWORD copies. Reading each word
// just before its store keeps overlapping buffers right.
void PackCsysWords(void* destination, const void* orientation, const void* position);

// Inverse of the parent csys: TransposeTransformCsysPos, NegateVector3 and Transpose9, packed
// into one Transform.
void InvertParentCsys(Transform* out12, const ThornCsys* csys);


enum class EventInverseNegateOrder
{
    SHARED,
    POSITION,
    ORIENTATION
};

// The negation in GetRelativePosition's inline inverse: each component is stored before the
// next.
void NegateInversePositionWords(Vector* words);

// The negation in GetRelativeOrientation's inline inverse runs Z, Y, X.
void NegateInverseOrientationWords(Vector* words);

// The inline inverse of the entity and event code. It uses its own cached math engine, separate
// from TransposeTransformCsysPos's. The math engine's output is used even when its Genresult
// reports failure.
void InvertEventParentCsys(Transform* out12, const ThornCsys* csys,
                           EventInverseNegateOrder negateOrder = EventInverseNegateOrder::SHARED);

// Calls the math engine directly, as the original does; no wrapper guard runs first.
Genresult SceneMathTransform(CI3DMathEngine* math, Vector* out, const Transform* xform, const Vector* source);

Genresult SceneMathMulMatrix(CI3DMathEngine* math, Matrix* out, const Matrix* a, const Matrix* b);

// SPATIAL: the math engine's MatrixToQuaternion writes straight into the event-owned destination, so
// a later FP exception leaves the components already written.
void SpatialMatrixToQuaternion(CI3DMathEngine* math, Quaternion& destination, const void* source);


// The script fields of a light (Color .. Infinite) to its D3DLIGHT8.
void ConvertCompactLightToD3d(const ThornLightProps* source, D3DLight8* target);

void ConvertCompactLight(ThornLightProps* blob);


struct ThornSceneFogSnapshot
{
    unsigned int Prefix[7];
    ThornFog8 Fog;
};
static_assert(sizeof(ThornSceneFogSnapshot) == 15 * sizeof(unsigned int), "packed scene snapshot");
static_assert(offsetof(ThornSceneFogSnapshot, Fog) == 7 * sizeof(unsigned int), "packed fog offset");

int LightColorToInteger(const float* value);



