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
#include "ThornModernAdapters.h"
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

extern I3DMathEngine* G_SceneEventMathEngine; // ThornSceneHelpers.cpp
extern I3DMathEngine* G_SceneCsysMathEngine;  // ThornSceneHelpers.cpp


    I3DMathEngine* AcquireSceneCsysMathEngine()
;

    I3DMathEngine* AcquireSceneEventMathEngine()
;

    void IdentityOrient(Matrix* Out9)
;

    void Copy8(float* Dst, const float* Src)
;

    int BitsAsInt(const float* Slot)
;

    unsigned int BitsAsUInt(const float* Slot)
;

    // Raw DWORD pose copy (FUN_06f38950/06f38a80). Forward reads/stores
    // keep overlapping outputs right and avoid x87 conversion.
    void CopyPoseWordsForward(float* Dst, const float* Src, int Count)
;

    void CopyPoseWordsForward(Vector* Dst, const Vector* Src)
;

    void CopyPoseWordsForward(Matrix* Dst, const Matrix* Src)
;

    void Copy3(float* Dst, const float* Src)
;

    void Copy3(Vector* Dst, const Vector* Src)
;

    void Copy9(float* Dst, const float* Src)
;

    void Copy9(Matrix* Dst, const Matrix* Src)
;

    void Copy12(float* Dst, const float* Src)
;

    void PackXform(Transform* Out12, const Matrix* Orient9, const Vector* Pos3)
;

    void UnpackXform(const Transform* Xform12, Matrix* Orient9, Vector* Pos3)
;

    // FUN_06f23090: separate input/output, all FLD/FCHS before stores.
    void NegateVector3(Vector* Result, const Vector* Source)
;

    char* DupHeapString(const char* Src)
;


template<typename TChar>
void ReplaceOwnedString(TChar*& Target, const char* Source)
{
    char* Replacement = DupHeapString(Source);
    if (Source != nullptr && Replacement == nullptr)
        return;
    delete[] Target;
    Target = Replacement;
}

    // FUN_06f3b670: load all eight FP words before output; word3 is raw.
    // Preserve x87 sNaN conversion and input/output overlap ordering.
    void Transpose9(Matrix* Out9, const Matrix* In9)
;

    // FUN_06f3b9a0: math +0x38 TransposeTransform(out, csys.orient, csys.pos).
    // Retail consumes the result without testing the GENRESULT and has no
    // manual-math fallback.
    void TransposeTransformCsysPos(Vector* Out3, const FThornCsys* Csys)
;

    // FUN_06f3b970: nine then three forward DWORD copies. Reading each word
    // just before its store keeps overlapping buffers right.
    void PackCsysWords(void* Destination, const void* Orientation, const void* Position)
;

    // FUN_06f3b9a0 + FUN_06f23090 + FUN_06f3b670 + pack. Inverse of parent Csys.
    void InvertParentCsys(Transform* Out12, const FThornCsys* Csys)
;


enum class EEventInverseNegateOrder
{
    Shared,
    Position,
    Orientation
};

    // FUN_06f409a0's inline negate: each component is stored before the next.
    void NegateInversePositionWords(Vector* Words)
;

    // FUN_06f40b30's inline negate runs Z/Y/X.
    void NegateInverseOrientationWords(Vector* Words)
;

    // Inline inverse in entity/event consumers uses DAT_06f61e20, distinct
    // from FUN_06f3b9a0's DAT_06f61e1c. The foreign output is consumed even
    // when its GENRESULT reports failure.
    void InvertEventParentCsys(Transform* Out12, const FThornCsys* Csys,
                               EEventInverseNegateOrder NegateOrder = EEventInverseNegateOrder::Shared)
;

    // Retail calls the typed foreign slots without native wrapper guards.
    GENRESULT SceneMathTransform(I3DMathEngine* Math, Vector* Out, const Transform* Xform, const Vector* Source)
;

    GENRESULT SceneMathMulMatrix(I3DMathEngine* Math, Matrix* Out, const Matrix* A, const Matrix* B)
;

    // Type 11 after FUN_06f2e440 (LAB_06f44140): math +0x28 Transform pos,
    // +0x20 MulMatrix orient. Neither GENRESULT is tested.
    void ApplyForwardCsys(const FThornCsys* Csys, Vector* Pos, Matrix* Orient)
;

    void Lerp3(Vector* Out, const Vector* A, const Vector* B, float T)
;

    float Lerp1(float A, float B, float T);


struct FThornRetailLightTarget
{
    unsigned char Bytes[0x68];
};

static_assert(sizeof(FThornRetailLightTarget) == 0x68, "retail compact light target size");

    float ReadRetailFloat(const unsigned char* Blob, unsigned int Offset)
;

    int ReadRetailInt(const unsigned char* Blob, unsigned int Offset)
;

    // FUN_06f2eb20: compact source record (+0x00..+0x24) to the retail light
    // record (+0x00..+0x64). FThornLightProps is a port-side normalized record,
    // so its adapter is kept separate from this raw-layout code.
    void ConvertCompactLightRetail(const unsigned char* Source, unsigned char* Target)
;

    void ConvertCompactLight(FThornLightProps* Blob)
;

    void UnpackEntityLightProps(FThornEntity* Entity, const FThornLightProps* In)
;

    void Lerp9(float* Out, const float* A, const float* B, float T)
;

    void CopyQuat4(Quaternion* Dst, const Quaternion* Src)
;


struct FThornSceneFogSnapshot
{
    unsigned int Prefix[7];
    FThornFog8 Fog;
};
static_assert(sizeof(FThornSceneFogSnapshot) == 15 * sizeof(unsigned int), "packed scene snapshot");
static_assert(offsetof(FThornSceneFogSnapshot, Fog) == 7 * sizeof(unsigned int), "packed fog offset");

    // FUN_06f431d0(blob, mask): copy 15 dwords, mirror words 5/6 through the
    // optional output pointers, and push the colour to the light control on
    // mask bit 1.
    void ApplySceneBlob(FThornEntity* Entity, const void* Blob15, unsigned char Mask)
;

    int LightColorToInteger(const float* Value)
;

    void ApplyEntityLightRuntimeProps(FThornEntity* Entity, const FThornLightProps* Props)
;

    void ApplyLightProps(FThornEntity* Entity, const FThornLightProps* Props)
;

    // FUN_06f409a0: GeoControl GetPosition, then the inline parent inverse and
    // TransformXform through the DAT_06f61e20 math engine.
    void GetRetailRelativePosition(FThornEntity* Entity, Vector* Position)
;

    // FUN_06f40b30: GeoControl GetOrientation, then the inline parent inverse
    // and MulMatrix through DAT_06f61e20. Retail still computes the inverse
    // translation although only the rotation is used. The GENRESULT is not tested.
    void GetRetailRelativeOrientation(FThornEntity* Entity, Matrix* Orientation)
;

    // FUN_06f49f60 (per-type copies FUN_06f4a070/0d0/170/210/2b0/350): entity
    // slot 5 refreshes Snap.Pos in place through FUN_06f409a0 and returns
    // &Snap.Pos; the caller reads Y at +4.
    float GetLocalPosY(FThornEntity* Entity)
;

    // ICompoundControl +0x24: (ctrl, target_type int, name, xform).
    bool ResolveCompoundHardpoint(FThornEntity* Entity, int TypeId, const char* Name, Transform* Xform,
                                  bool bRequireType12)
;

    void ApplyGeoPose(FThornEntity* Entity, const Vector* Pos, const Matrix* Orient)
;

    // FUN_06f423a0: copy 8 dwords -> entity+0xf0, SET slot 9.
    void ApplyAudioProps(FThornEntity* Entity, const float* Props8)
;

    int EventElapsedTime(int TimeMs, int StartTimeMs)
;

    void ApplyCameraProps(FThornEntity* Entity, const float* FovNearFarAspect)
;

    // FUN_06f41660: erase the first link to Other.
    unsigned char RemoveMonitorLink(FThornEntity* Self, FThornEntity* Other)
;

    unsigned char UnbindMonitorChildren(FThornEntity* Self)
;

