// The helper functions of the Thorn scene code that the event, entity and scene files share:
// csys inversion and transforms, pose copies, light property conversion and application, camera
// and audio property application, and the monitor-link removal helpers.
//
// Declared in ThornSceneInternal.h.
//
// Retail: Thorn.dll, the helper functions of Src\THORN\Thorn.cpp.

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
#include "ThornSceneInternal.h"

I3DMathEngine* G_SceneEventMathEngine = nullptr; // DAT_06f61e20: retained, no Release.
I3DMathEngine* G_SceneCsysMathEngine = nullptr; // DAT_06f61e1c: retained, no Release.


    I3DMathEngine* AcquireSceneCsysMathEngine()
    {
        if (G_SceneCsysMathEngine == nullptr)
            G_SceneCsysMathEngine = ThornAcquire3DMathEngine();
        return G_SceneCsysMathEngine;
    }

    I3DMathEngine* AcquireSceneEventMathEngine()
    {
        if (G_SceneEventMathEngine == nullptr)
            G_SceneEventMathEngine = ThornAcquire3DMathEngine();
        return G_SceneEventMathEngine;
    }

    void IdentityOrient(Matrix* Out9)
    {
        std::memset(Out9, 0, sizeof(float) * 9);
        Out9->E[0][0] = 1.0f;
        Out9->E[1][1] = 1.0f;
        Out9->E[2][2] = 1.0f;
    }

    void Copy8(float* Dst, const float* Src)
    {
        if (Dst == nullptr || Src == nullptr)
            return;
        std::memcpy(Dst, Src, 8 * sizeof(float));
    }

    int BitsAsInt(const float* Slot)
    {
        int Value = 0;
        if (Slot != nullptr)
            std::memcpy(&Value, Slot, sizeof(Value));
        return Value;
    }

    unsigned int BitsAsUInt(const float* Slot)
    {
        unsigned int Value = 0;
        if (Slot != nullptr)
            std::memcpy(&Value, Slot, sizeof(Value));
        return Value;
    }

    // Raw DWORD pose copy (FUN_06f38950/06f38a80). Forward reads/stores
    // keep overlapping outputs right and avoid x87 conversion.
    void CopyPoseWordsForward(float* Dst, const float* Src, int Count)
    {
        for (int Index = 0; Index < Count; ++Index)
        {
            unsigned int Word;
            std::memcpy(&Word, Src + Index, sizeof(Word));
            std::memcpy(Dst + Index, &Word, sizeof(Word));
        }
    }

    void CopyPoseWordsForward(Vector* Dst, const Vector* Src)
    {
        CopyPoseWordsForward(&Dst->x, &Src->x, 3);
    }

    void CopyPoseWordsForward(Matrix* Dst, const Matrix* Src)
    {
        CopyPoseWordsForward(&Dst->E[0][0], &Src->E[0][0], 9);
    }

    void Copy3(float* Dst, const float* Src)
    {
        Dst[0] = Src[0];
        Dst[1] = Src[1];
        Dst[2] = Src[2];
    }

    void Copy3(Vector* Dst, const Vector* Src)
    {
        Dst->x = Src->x;
        Dst->y = Src->y;
        Dst->z = Src->z;
    }

    void Copy9(float* Dst, const float* Src)
    {
        for (int Index = 0; Index < 9; ++Index)
            Dst[Index] = Src[Index];
    }

    void Copy9(Matrix* Dst, const Matrix* Src)
    {
        Copy9(&Dst->E[0][0], &Src->E[0][0]);
    }

    void Copy12(float* Dst, const float* Src)
    {
        for (int Index = 0; Index < 12; ++Index)
            Dst[Index] = Src[Index];
    }

    void PackXform(Transform* Out12, const Matrix* Orient9, const Vector* Pos3)
    {
        Copy9(&Out12->Rotation, Orient9);
        Copy3(&Out12->Translation, Pos3);
    }

    void UnpackXform(const Transform* Xform12, Matrix* Orient9, Vector* Pos3)
    {
        Copy9(Orient9, &Xform12->Rotation);
        Copy3(Pos3, &Xform12->Translation);
    }

    // FUN_06f23090: separate input/output, all FLD/FCHS before stores.
    void NegateVector3(Vector* Result, const Vector* Source)
    {
        __asm
        {
            mov ecx, Source
            fld dword ptr [ecx+8]
            mov eax, Result
            fchs
            fld dword ptr [ecx+4]
            fchs
            fld dword ptr [ecx]
            fchs
            fstp dword ptr [eax]
            fstp dword ptr [eax+4]
            fstp dword ptr [eax+8]
        }
    }

    char* DupHeapString(const char* Src)
    {
        if (Src == nullptr)
            return nullptr;
        const unsigned int Len = static_cast<unsigned int>(std::strlen(Src));
        char* Dst = new (std::nothrow) char[Len + 1];
        if (Dst == nullptr)
            return nullptr;
        std::memcpy(Dst, Src, Len + 1);
        return Dst;
    }

    // FUN_06f3b670: load all eight FP words before output; word3 is raw.
    // Preserve x87 sNaN conversion and input/output overlap ordering.
    void Transpose9(Matrix* Out9, const Matrix* In9)
    {
        unsigned int RawWord;
        __asm
        {
            mov ecx, In9
            fld dword ptr [ecx+20h]
            mov eax, dword ptr [ecx+0ch]
            fld dword ptr [ecx+14h]
            mov RawWord, eax
            fld dword ptr [ecx+8]
            mov eax, Out9
            fld dword ptr [ecx+1ch]
            fld dword ptr [ecx+10h]
            fld dword ptr [ecx+4]
            fld dword ptr [ecx+18h]
            fld dword ptr [ecx]
            mov ecx, RawWord
            fstp dword ptr [eax]
            mov dword ptr [eax+4], ecx
            fstp dword ptr [eax+8]
            fstp dword ptr [eax+0ch]
            fstp dword ptr [eax+10h]
            fstp dword ptr [eax+14h]
            fstp dword ptr [eax+18h]
            fstp dword ptr [eax+1ch]
            fstp dword ptr [eax+20h]
        }
    }

    // FUN_06f3b9a0: math +0x38 TransposeTransform(out, csys.orient, csys.pos).
    // Retail consumes the result without testing the GENRESULT and has no
    // manual-math fallback.
    void TransposeTransformCsysPos(Vector* Out3, const FThornCsys* Csys)
    {
        I3DMathEngine* Math = AcquireSceneCsysMathEngine();
        // Snapshot the live input only after factory acquisition, as retail does.
        Matrix Orientation;
        Vector Position;
        Vector Result;
        std::memcpy(&Orientation, &Csys->Rotation, sizeof(Orientation));
        std::memcpy(&Position, &Csys->Translation, sizeof(Position));
        Math->TransposeTransform(Result, Orientation, Position);
        std::memcpy(Out3, &Result, sizeof(Result));
    }

    // FUN_06f3b970: nine then three forward DWORD copies. Reading each word
    // just before its store keeps overlapping buffers right.
    void PackCsysWords(void* Destination, const void* Orientation, const void* Position)
    {
        unsigned char* Output = static_cast<unsigned char*>(Destination);
        const unsigned char* Input = static_cast<const unsigned char*>(Orientation);
        for (int Index = 0; Index < 9; ++Index)
        {
            unsigned int Word;
            std::memcpy(&Word, Input + Index * 4, sizeof(Word));
            std::memcpy(Output + Index * 4, &Word, sizeof(Word));
        }
        Input = static_cast<const unsigned char*>(Position);
        for (int Index = 0; Index < 3; ++Index)
        {
            unsigned int Word;
            std::memcpy(&Word, Input + Index * 4, sizeof(Word));
            std::memcpy(Output + 36 + Index * 4, &Word, sizeof(Word));
        }
    }

    // FUN_06f3b9a0 + FUN_06f23090 + FUN_06f3b670 + pack. Inverse of parent Csys.
    void InvertParentCsys(Transform* Out12, const FThornCsys* Csys)
    {
        Vector Tmp;
        TransposeTransformCsysPos(&Tmp, Csys);
        Vector Neg;
        NegateVector3(&Neg, &Tmp);
        Matrix Transposed;
        Transpose9(&Transposed, &Csys->Rotation);
        PackCsysWords(Out12, &Transposed, &Neg);
    }

    // FUN_06f409a0's inline negate: each component is stored before the next.
    void NegateInversePositionWords(Vector* Words)
    {
        Words->x = -Words->x;
        Words->y = -Words->y;
        Words->z = -Words->z;
    }

    // FUN_06f40b30's inline negate runs Z/Y/X.
    void NegateInverseOrientationWords(Vector* Words)
    {
        Words->z = -Words->z;
        Words->y = -Words->y;
        Words->x = -Words->x;
    }

    // Inline inverse in entity/event consumers uses DAT_06f61e20, distinct
    // from FUN_06f3b9a0's DAT_06f61e1c. The foreign output is consumed even
    // when its GENRESULT reports failure.
    void InvertEventParentCsys(Transform* Out12, const FThornCsys* Csys,
                               EEventInverseNegateOrder NegateOrder)
    {
        I3DMathEngine* Math = AcquireSceneEventMathEngine();
        Matrix OrientationInput;
        Vector PositionInput;
        Vector TransformedPosition;
        std::memcpy(&OrientationInput, &Csys->Rotation, sizeof(OrientationInput));
        std::memcpy(&PositionInput, &Csys->Translation, sizeof(PositionInput));
        Math->TransposeTransform(TransformedPosition, OrientationInput, PositionInput);
        Vector Tmp;
        std::memcpy(&Tmp, &TransformedPosition, sizeof(Tmp));
        Vector Neg;
        if (NegateOrder == EEventInverseNegateOrder::Shared)
            NegateVector3(&Neg, &Tmp);
        else
        {
            std::memcpy(&Neg, &Tmp, sizeof(Neg));
            if (NegateOrder == EEventInverseNegateOrder::Position)
                NegateInversePositionWords(&Neg);
            else
                NegateInverseOrientationWords(&Neg);
        }
        // Raw word transpose, as in the inline inverse of FUN_06f409a0/06f40b30.
        unsigned int Transposed[9];
        const int SourceIndices[9] = {0, 3, 6, 1, 4, 7, 2, 5, 8};
        for (int Index = 0; Index < 9; ++Index)
            std::memcpy(&Transposed[Index], &Csys->Rotation.E[0][0] + SourceIndices[Index], sizeof(Transposed[Index]));
        PackCsysWords(Out12, Transposed, &Neg);
    }

    // Retail calls the typed foreign slots without native wrapper guards.
    GENRESULT SceneMathTransform(I3DMathEngine* Math, Vector* Out, const Transform* Xform, const Vector* Source)
    {
        // All callers pass a distinct output buffer.
        Transform TransformInput;
        Vector SourceInput;
        Vector Result;
        std::memcpy(&TransformInput, Xform, sizeof(TransformInput));
        std::memcpy(&SourceInput, Source, sizeof(SourceInput));
        const GENRESULT Status = Math->TransformXform(Result, TransformInput, SourceInput);
        std::memcpy(Out, &Result, sizeof(Result));
        return Status;
    }

    GENRESULT SceneMathMulMatrix(I3DMathEngine* Math, Matrix* Out, const Matrix* A, const Matrix* B)
    {
        Matrix LeftInput;
        Matrix RightInput;
        Matrix Result;
        std::memcpy(&LeftInput, A, sizeof(LeftInput));
        std::memcpy(&RightInput, B, sizeof(RightInput));
        const GENRESULT Status = Math->MulMatrix(Result, LeftInput, RightInput);
        std::memcpy(Out, &Result, sizeof(Result));
        return Status;
    }

    // Type 11 after FUN_06f2e440 (LAB_06f44140): math +0x28 Transform pos,
    // +0x20 MulMatrix orient. Neither GENRESULT is tested.
    void ApplyForwardCsys(const FThornCsys* Csys, Vector* Pos, Matrix* Orient)
    {
        if (Csys == nullptr || Pos == nullptr || Orient == nullptr)
            return;
        I3DMathEngine* Math = AcquireSceneEventMathEngine();
        Vector WorldPos;
        SceneMathTransform(Math, &WorldPos, Csys, Pos);
        Copy3(Pos, &WorldPos);
        Matrix WorldOrient;
        SceneMathMulMatrix(Math, &WorldOrient, &Csys->Rotation, Orient);
        Copy9(Orient, &WorldOrient);
    }

    void Lerp3(Vector* Out, const Vector* A, const Vector* B, float T)
    {
        Out->x = A->x + (B->x - A->x) * T;
        Out->y = A->y + (B->y - A->y) * T;
        Out->z = A->z + (B->z - A->z) * T;
    }

    float Lerp1(float A, float B, float T) { return A + (B - A) * T; }

    float ReadRetailFloat(const unsigned char* Blob, unsigned int Offset)
    {
        float Value = 0.0f;
        std::memcpy(&Value, Blob + Offset, sizeof(Value));
        return Value;
    }

    int ReadRetailInt(const unsigned char* Blob, unsigned int Offset)
    {
        int Value = 0;
        std::memcpy(&Value, Blob + Offset, sizeof(Value));
        return Value;
    }

    // FUN_06f2eb20: compact source record (+0x00..+0x24) to the retail light
    // record (+0x00..+0x64). FThornLightProps is a port-side normalized record,
    // so its adapter is kept separate from this raw-layout code.
    void ConvertCompactLightRetail(const unsigned char* Source, unsigned char* Target)
    {
        // Selective writes and literal x87 branches; the TEST AH,05h + JP
        // compares take equal/greater/unordered, strict less falls through.
        const unsigned int Constant_6f5a1d4 = 0x0u;
        const unsigned int Constant_6f5a230 = 0x3c8efa35u;
        const unsigned long long Constant_6f5a270 = 0x400921fb60000000ull;
        const unsigned int Constant_6f5a26c = 0x3f8ccccdu;
        const unsigned int Constant_6f5a268 = 0x40490fdbu;
        const unsigned int Constant_6f5a1e8 = 0x3b808081u;
        const unsigned long long Constant_6f5a260 = 0x3f1a36e2eb1c432dull;
        const unsigned long long Constant_6f5a258 = 0x47efffffe0000000ull;
        const unsigned int Constant_6f5a250 = 0x3e800000u;
        const unsigned int Constant_6f5a1b8 = 0x3f800000u;
        float Scratch[4];
        __asm
        {
            mov edx, Source
            mov ecx, Target
            lea ebx, Scratch
            mov eax, dword ptr [edx + 024h]
            test eax, eax
            je Compact_6f2eb3a
            mov dword ptr [ecx], 3
            jmp Compact_6f2eba2
            Compact_6f2eb3a:
            fld dword ptr [edx + 01ch]
            fcomp dword ptr Constant_6f5a1d4
            fnstsw ax
            test ah, 5
            jp Compact_6f2eb5d
            mov eax, 040490fdbh
            mov dword ptr [ecx], 1
            mov dword ptr [ecx + 060h], eax
            mov dword ptr [ecx + 064h], eax
            jmp Compact_6f2eba2
            Compact_6f2eb5d:
            mov dword ptr [ecx], 2
            fld dword ptr [edx + 01ch]
            fmul dword ptr Constant_6f5a230
            fcom qword ptr Constant_6f5a270
            fnstsw ax
            test ah, 5
            jnp Compact_6f2eb81
            fstp st(0)
            fld qword ptr Constant_6f5a270
            Compact_6f2eb81:
            fst dword ptr [ecx + 060h]
            fmul dword ptr Constant_6f5a26c
            fcom dword ptr Constant_6f5a268
            fnstsw ax
            test ah, 5
            jnp Compact_6f2eb9f
            fstp st(0)
            fld dword ptr Constant_6f5a268
            Compact_6f2eb9f:
            fstp dword ptr [ecx + 064h]
            Compact_6f2eba2:
            fild dword ptr [edx]
            lea eax, [ecx + 4]
            mov dword ptr [ebx + 0ch], 03f800000h
            fmul dword ptr Constant_6f5a1e8
            fstp dword ptr [ebx]
            mov esi, dword ptr [ebx]
            fild dword ptr [edx + 4]
            fmul dword ptr Constant_6f5a1e8
            fstp dword ptr [ebx + 4]
            fild dword ptr [edx + 8]
            mov dword ptr [eax], esi
            mov esi, dword ptr [ebx + 4]
            mov dword ptr [eax + 4], esi
            fmul dword ptr Constant_6f5a1e8
            fstp dword ptr [ebx + 8]
            mov esi, dword ptr [ebx + 8]
            mov dword ptr [eax + 8], esi
            mov esi, dword ptr [ebx + 0ch]
            mov dword ptr [eax + 0ch], esi
            xor eax, eax
            lea esi, [ecx + 014h]
            mov dword ptr [esi], eax
            mov dword ptr [esi + 4], eax
            mov dword ptr [esi + 8], eax
            mov dword ptr [esi + 0ch], eax
            lea esi, [ecx + 024h]
            mov dword ptr [esi], eax
            mov dword ptr [esi + 4], eax
            mov dword ptr [esi + 8], eax
            mov dword ptr [esi + 0ch], eax
            mov esi, 03f800000h
            mov dword ptr [ecx + 050h], esi
            fld dword ptr [edx + 018h]
            fcomp qword ptr Constant_6f5a260
            fnstsw ax
            test ah, 5
            jp Compact_6f2ec4a
            fld qword ptr Constant_6f5a258
            mov dword ptr [ecx + 058h], 038d1b717h
            fsqrt
            mov dword ptr [ecx + 054h], 0
            mov dword ptr [ecx + 05ch], 0
            fstp dword ptr [ecx + 04ch]
            jmp CompactDone
            Compact_6f2ec4a:
            mov dword ptr [ecx + 054h], esi
            mov dword ptr [ecx + 058h], 0
            fld dword ptr [edx + 018h]
            fld st(0)
            fmul st(0), st(1)
            fmul dword ptr Constant_6f5a250
            fdivr dword ptr Constant_6f5a1b8
            fstp dword ptr [ecx + 05ch]
            fstp st(0)
            fld dword ptr [edx + 018h]
            fadd st(0), st(0)
            fstp dword ptr [ecx + 04ch]
            jmp CompactDone
        CompactDone:
        }
    }

    void ConvertCompactLight(FThornLightProps* Blob)
    {
        unsigned char Source[0x28];
        std::memcpy(Source, Blob, sizeof(Source));
        FThornRetailLightTarget Target;
        ConvertCompactLightRetail(Source, Target.Bytes);
        Blob->Type = ReadRetailInt(Target.Bytes, 0x00);
        for (int Index = 0; Index < 4; ++Index)
            Blob->Diffuse[Index] = ReadRetailFloat(Target.Bytes, static_cast<unsigned int>(0x04 + Index * 4));
        Blob->Range = ReadRetailFloat(Target.Bytes, 0x4c);
        for (int Index = 0; Index < 3; ++Index)
            Blob->Atten[Index] = ReadRetailFloat(Target.Bytes, static_cast<unsigned int>(0x54 + Index * 4));
        // Type3 leaves these two output words untouched in retail.
        if (ReadRetailInt(Source, 0x24) == 0)
        {
            std::memcpy(&Blob->Theta, Target.Bytes + 0x60, sizeof(Blob->Theta));
            std::memcpy(&Blob->Cutoff, Target.Bytes + 0x64, sizeof(Blob->Cutoff));
        }
        Blob->Specular[0] = 0.0f;
        Blob->Specular[1] = 0.0f;
        Blob->Specular[2] = 0.0f;
        Blob->Specular[3] = 0.0f;
        Blob->Ambient[0] = 0.0f;
        Blob->Ambient[1] = 0.0f;
        Blob->Ambient[2] = 0.0f;
        Blob->Ambient[3] = 0.0f;
    }

    void UnpackEntityLightProps(FThornEntity* Entity, const FThornLightProps* In)
    {
        if (Entity == nullptr || In == nullptr)
            return;
        if (Entity->Snap.Type == kThornEntityScene || Entity->Snap.Type == kThornEntitySubScene)
        {
            Entity->SceneAmbient[0] = In->Color[0];
            Entity->SceneAmbient[1] = In->Color[1];
            Entity->SceneAmbient[2] = In->Color[2];
            return;
        }
        Entity->LightOn = In->On;
        Entity->LightInfinite = In->Infinite;
        Entity->LightType = In->Type;
        Entity->LightColor[0] = static_cast<float>(In->Color[0]);
        Entity->LightColor[1] = static_cast<float>(In->Color[1]);
        Entity->LightColor[2] = static_cast<float>(In->Color[2]);
        Copy3(&Entity->LightDirection, &In->Direction);
        Entity->LightRange = In->Range;
        Entity->LightCutoff = In->Cutoff;
        Entity->LightTheta = In->Theta;
        Copy3(Entity->LightDiffuse, In->Diffuse);
        Copy3(Entity->LightSpecular, In->Specular);
        Copy3(Entity->LightAmbient, In->Ambient);
        Copy3(Entity->LightAtten, In->Atten);
    }

    void Lerp9(float* Out, const float* A, const float* B, float T)
    {
        for (int Index = 0; Index < 9; ++Index)
            Out[Index] = A[Index] + (B[Index] - A[Index]) * T;
    }

    void CopyQuat4(Quaternion* Dst, const Quaternion* Src)
    {
        // Raw copy, no FP evaluation.
        std::memcpy(Dst, Src, sizeof(float) * 4);
    }

    // FUN_06f431d0(blob, mask): copy 15 dwords, mirror words 5/6 through the
    // optional output pointers, and push the colour to the light control on
    // mask bit 1.
    void ApplySceneBlob(FThornEntity* Entity, const void* Blob15, unsigned char Mask)
    {
        const unsigned char* Source = static_cast<const unsigned char*>(Blob15);
        for (int Index = 0; Index < 15; ++Index)
        {
            unsigned int Word;
            std::memcpy(&Word, Source + Index * sizeof(Word), sizeof(Word));
            std::memcpy(&Entity->LiveSceneBlob[Index], &Word, sizeof(Word));
        }
        if (Entity->UpAxisSink != nullptr)
            *Entity->UpAxisSink = Entity->LiveSceneBlob[5];
        if (Entity->FrontAxisSink != nullptr)
            *Entity->FrontAxisSink = Entity->LiveSceneBlob[6];
        if (Entity->LightControl != nullptr && (Mask & 1) != 0)
        {
            // +0x104 is ILightControl (from its QI); slot 3 reads RGB words 0..2.
            Entity->LightControl->SetColor(reinterpret_cast<int*>(Entity->LiveSceneBlob));
        }
    }

    int LightColorToInteger(const float* Value)
    {
        // Float * 255.0, qword _ftol, low 32 bits kept.
        const __int64 Converted = static_cast<__int64>(static_cast<double>(*Value) * 255.0);
        const unsigned int Word = static_cast<unsigned int>(Converted);
        int Result;
        std::memcpy(&Result, &Word, sizeof(Result));
        return Result;
    }

    void ApplyEntityLightRuntimeProps(FThornEntity* Entity, const FThornLightProps* Props)
    {
        static const float PiOver180 = 0.017453292f; // Retail 0x3c8efa35.
        ID3DLightControl* D3dLight = Entity->D3dLightControl;
        FThornLightProps& Live = Entity->LightEntityDescriptor;
        for (int Index = 0; Index < 36; ++Index)
        {
            unsigned int Word;
            std::memcpy(&Word, reinterpret_cast<const unsigned char*>(Props) +
                                   Index * sizeof(Word), sizeof(Word));
            std::memcpy(reinterpret_cast<unsigned char*>(&Live) +
                            Index * sizeof(Word), &Word, sizeof(Word));
        }
        if (D3dLight != nullptr)
        {
            D3dLight->SetOn(Live.On);
            Entity->D3dLightControl->SetDirection(&Live.Direction);
            Entity->D3dLightControl->SetLight(&Live.Type);
        }
        ILightControl* Light = Entity->LightControl;
        if (Light != nullptr)
        {
            int Color[3];
            Color[0] = LightColorToInteger(&Live.Diffuse[0]);
            Color[1] = LightColorToInteger(&Live.Diffuse[1]);
            Color[2] = LightColorToInteger(&Live.Diffuse[2]);
            Light->SetColor(Color);
            Entity->LightControl->SetDirection(&Live.Direction);
            Entity->LightControl->SetRange(Live.Range);
            if (Live.Type == kThornLightPoint)
                Entity->LightControl->SetCutoff(-1.0f);
            else
                Entity->LightControl->SetCutoff(Live.Cutoff * PiOver180);
            Entity->LightControl->SetInfinite((Live.Type == kThornLightDirect) ? 1 : 0);
            Entity->LightControl->SetOn(Live.On);
        }
    }

    void ApplyLightProps(FThornEntity* Entity, const FThornLightProps* Props)
    {
        if (Entity == nullptr || Props == nullptr)
            return;
        if (Entity->Snap.Type == kThornEntityScene || Entity->Snap.Type == kThornEntitySubScene)
        {
            std::memcpy(&Entity->LightEntityDescriptor, Props, sizeof(Entity->LightEntityDescriptor));
            UnpackEntityLightProps(Entity, Props);
            if (Entity->LightControl != nullptr)
                Entity->LightControl->SetColor(const_cast<int*>(Props->Color));
            return;
        }
        ApplyEntityLightRuntimeProps(Entity, Props);
    }

    // FUN_06f409a0: GeoControl GetPosition, then the inline parent inverse and
    // TransformXform through the DAT_06f61e20 math engine.
    void GetRetailRelativePosition(FThornEntity* Entity, Vector* Position)
    {
        if (Entity->GeoControl == nullptr)
            return;
        Entity->GeoControl->GetPosition(Position);
        if (Entity->ParentCsys != nullptr)
        {
            const FThornCsys* Parent = Entity->ParentCsys;
            Transform Inv;
            InvertEventParentCsys(&Inv, Parent, EEventInverseNegateOrder::Position);
            I3DMathEngine* Math = AcquireSceneEventMathEngine();
            Vector Result;
            SceneMathTransform(Math, &Result, &Inv, Position);
            std::memcpy(Position, &Result, sizeof(Result));
        }
    }

    // FUN_06f40b30: GeoControl GetOrientation, then the inline parent inverse
    // and MulMatrix through DAT_06f61e20. Retail still computes the inverse
    // translation although only the rotation is used. The GENRESULT is not tested.
    void GetRetailRelativeOrientation(FThornEntity* Entity, Matrix* Orientation)
    {
        if (Entity->GeoControl == nullptr)
            return;
        Entity->GeoControl->GetOrientation(Orientation);
        if (Entity->ParentCsys != nullptr)
        {
            const FThornCsys* Parent = Entity->ParentCsys;
            Transform Inv;
            InvertEventParentCsys(&Inv, Parent, EEventInverseNegateOrder::Orientation);
            I3DMathEngine* Math = AcquireSceneEventMathEngine();
            Matrix Result;
            SceneMathMulMatrix(Math, &Result, &Inv.Rotation, Orientation);
            std::memcpy(Orientation, &Result, sizeof(Result));
        }
    }

    // FUN_06f49f60 (per-type copies FUN_06f4a070/0d0/170/210/2b0/350): entity
    // slot 5 refreshes Snap.Pos in place through FUN_06f409a0 and returns
    // &Snap.Pos; the caller reads Y at +4.
    float GetLocalPosY(FThornEntity* Entity)
    {
        if (Entity == nullptr)
            return 0.0f;
        return Entity->InnerGetPos()->y;
    }

    // ICompoundControl +0x24: (ctrl, target_type int, name, xform).
    bool ResolveCompoundHardpoint(FThornEntity* Entity, int TypeId, const char* Name, Transform* Xform,
                                  bool bRequireType12)
    {
        if (Entity == nullptr || Entity->CompoundControl == nullptr || Xform == nullptr)
            return false;
        if (bRequireType12)
        {
            const int EntType = Entity->Snap.Type;
            if (EntType != kThornEntityCompound && EntType != kThornEntityDeformable)
                return false;
        }
        return Entity->CompoundControl->GetHardpointXform(TypeId, Name, Xform) == GR_OK;
    }

    void ApplyGeoPose(FThornEntity* Entity, const Vector* Pos, const Matrix* Orient)
    {
        if (Entity == nullptr)
            return;
        Entity->InnerSetPos(Pos);
        Entity->InnerSetOrient(Orient);
    }

    // FUN_06f423a0: copy 8 dwords -> entity+0xf0, SET slot 9.
    void ApplyAudioProps(FThornEntity* Entity, const float* Props8)
    {
        // The control is read before the copy.
        ISoundControl* Control = Entity->SoundControl;
        CopyPoseWordsForward(Entity->Audio, Props8, 8);
        if (Control != nullptr)
            Control->SetAudioProps(Entity->Audio, -1);
    }

    int EventElapsedTime(int TimeMs, int StartTimeMs)
    {
        // LAB_06f45ef0: 32-bit wrapping subtract before FILD; done unsigned
        // to avoid signed-overflow UB.
        const unsigned int ElapsedBits = static_cast<unsigned int>(TimeMs) -
                                         static_cast<unsigned int>(StartTimeMs);
        return static_cast<int>(ElapsedBits);
    }

    void ApplyCameraProps(FThornEntity* Entity, const float* FovNearFarAspect)
    {
        // Raw writes in near/far/fov/aspect order, before the SETs.
        const int StoreOrder[4] = {1, 2, 0, 3};
        for (int Index = 0; Index < 4; ++Index)
        {
            const int Field = StoreOrder[Index];
            unsigned int Word;
            std::memcpy(&Word, &FovNearFarAspect[Field], sizeof(Word));
            std::memcpy(&Entity->CameraRuntimeProps[Field], &Word, sizeof(Word));
        }
        if (Entity->CameraControl != nullptr)
        {
            // Every argument and receiver is reread after the preceding callback.
            Entity->CameraControl->SetFov(&Entity->CameraRuntimeProps[0]);
            Entity->CameraControl->SetAspect(&Entity->CameraRuntimeProps[3]);
            Entity->CameraControl->SetNear(&Entity->CameraRuntimeProps[1]);
            Entity->CameraControl->SetFar(&Entity->CameraRuntimeProps[2]);
        }
        if (Entity->Snap.Type != kThornEntityMonitor)
        {
            FThornMonitorLinkNode* Node = Entity->MonitorLinks.Sentinel->Next;
            while (Node != Entity->MonitorLinks.Sentinel)
            {
                ApplyCameraProps(Node->Entity, Entity->CameraRuntimeProps);
                // Next is read after the child callback, not before.
                Node = Node->Next;
            }
        }
    }

    // FUN_06f41660: erase the first link to Other.
    unsigned char RemoveMonitorLink(FThornEntity* Self, FThornEntity* Other)
    {
        FThornMonitorLinkNode* Sentinel = Self->MonitorLinks.Sentinel;
        FThornMonitorLinkNode* Node = Sentinel->Next;
        while (Node != Sentinel)
        {
            if (Node->Entity == Other)
            {
                Self->MonitorLinks.Erase(Node);
                return 1;
            }
            Node = Node->Next;
        }
        return 0;
    }

    unsigned char UnbindMonitorChildren(FThornEntity* Self)
    {
        FThornMonitorLinkNode* Node = Self->MonitorLinks.Sentinel->Next;
        while (Node != Self->MonitorLinks.Sentinel)
        {
            RemoveMonitorLink(Node->Entity, Self);
            // Retail quirk kept: Next is read after the reciprocal removal and
            // the loop continues at SavedNext->Next, skipping a node. A self-link
            // leaves Node dangling, as in retail.
            FThornMonitorLinkNode* SavedNext = Node->Next;
            Self->MonitorLinks.Erase(Node);
            Node = SavedNext->Next;
        }
        return 1; // Also for an empty list.
    }
