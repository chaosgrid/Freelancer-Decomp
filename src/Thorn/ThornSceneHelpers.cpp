// The helper functions of the Thorn scene code that the event, entity and scene files share:
// csys inversion and transforms, pose copies, light property conversion and application, camera
// and audio property application, and the monitor-link removal helpers.
//
// Declared in ThornSceneInternal.h.
//
// Retail: Thorn.dll, the helper functions of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "readfile.h"
#include "ThornControlCalls.h"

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

    // FUN_06f23090: all three components are read before the first store, so Result may be
    // Source.
    void NegateVector3(Vector* Result, const Vector* Source)
    {
        const float z = -Source->z;
        const float y = -Source->y;
        const float x = -Source->x;
        Result->x = x;
        Result->y = y;
        Result->z = z;
    }

    // FUN_06f3b670: every word is read before the first store, so Out9 may be In9. The [1][0]
    // word is copied as raw bits; retail moves the other eight through FLD/FSTP (docs/deviations.md,
    // "Float copies through the x87 stack are plain assignments").
    void Transpose9(Matrix* Out9, const Matrix* In9)
    {
        const float e22 = In9->E[2][2];
        unsigned int rawE10;
        std::memcpy(&rawE10, &In9->E[1][0], sizeof(rawE10));
        const float e12 = In9->E[1][2];
        const float e02 = In9->E[0][2];
        const float e21 = In9->E[2][1];
        const float e11 = In9->E[1][1];
        const float e01 = In9->E[0][1];
        const float e20 = In9->E[2][0];
        const float e00 = In9->E[0][0];
        Out9->E[0][0] = e00;
        std::memcpy(&Out9->E[0][1], &rawE10, sizeof(rawE10));
        Out9->E[0][2] = e20;
        Out9->E[1][0] = e01;
        Out9->E[1][1] = e11;
        Out9->E[1][2] = e21;
        Out9->E[2][0] = e02;
        Out9->E[2][1] = e12;
        Out9->E[2][2] = e22;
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

    void WriteRetailFloat(unsigned char* Blob, unsigned int Offset, float Value)
    {
        std::memcpy(Blob + Offset, &Value, sizeof(Value));
    }

    void WriteRetailInt(unsigned char* Blob, unsigned int Offset, int Value)
    {
        std::memcpy(Blob + Offset, &Value, sizeof(Value));
    }

    // FUN_06f2eb20: compact source record (+0x00..+0x24) to the retail light
    // record (+0x00..+0x64). FThornLightProps is a port-side normalized record,
    // so its adapter is kept separate from this raw-layout code.
    void ConvertCompactLightRetail(const unsigned char* Source, unsigned char* Target)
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
        if (ReadRetailInt(Source, 0x24) != 0)
            WriteRetailInt(Target, 0x00, 3);
        else
        {
            const float cutoff = ReadRetailFloat(Source, 0x1c);
            if (cutoff < 0.0f)
            {
                WriteRetailInt(Target, 0x00, 1);
                WriteRetailFloat(Target, 0x60, LIGHT_PI);
                WriteRetailFloat(Target, 0x64, LIGHT_PI);
            }
            else
            {
                WriteRetailInt(Target, 0x00, 2);
                // A float times a float fits a double exactly (at PC 24 it is rounded to 24 bits
                // first), so the local holds the x87 value. NaN takes the clamp.
                double theta = cutoff * static_cast<double>(DEGREES_TO_RADIANS);
                if (!(theta < LIGHT_PI_DOUBLE))
                    theta = LIGHT_PI_DOUBLE;
                WriteRetailFloat(Target, 0x60, static_cast<float>(theta));
                const float phi = theta * CUTOFF_WIDEN < LIGHT_PI
                    ? static_cast<float>(theta * CUTOFF_WIDEN) : LIGHT_PI;
                WriteRetailFloat(Target, 0x64, phi);
            }
        }
        // Each integer is widened to double, so it enters the product unrounded as with FILD.
        const float red = static_cast<float>(ReadRetailInt(Source, 0x00) * static_cast<double>(COLOR_SCALE));
        const float green = static_cast<float>(ReadRetailInt(Source, 0x04) * static_cast<double>(COLOR_SCALE));
        const float blue = static_cast<float>(ReadRetailInt(Source, 0x08) * static_cast<double>(COLOR_SCALE));
        WriteRetailFloat(Target, 0x04, red);
        WriteRetailFloat(Target, 0x08, green);
        WriteRetailFloat(Target, 0x0c, blue);
        WriteRetailFloat(Target, 0x10, 1.0f);
        std::memset(Target + 0x14, 0, 0x10);
        std::memset(Target + 0x24, 0, 0x10);
        WriteRetailFloat(Target, 0x50, 1.0f);
        // Below 0.0001 (strictly less; NaN takes the second branch).
        const float range = ReadRetailFloat(Source, 0x18);
        if (range < MINIMUM_RANGE)
        {
            WriteRetailFloat(Target, 0x58, MINIMUM_ATTENUATION);
            WriteRetailFloat(Target, 0x54, 0.0f);
            WriteRetailFloat(Target, 0x5c, 0.0f);
            WriteRetailFloat(Target, 0x4c, static_cast<float>(std::sqrt(FLOAT_MAXIMUM)));
        }
        else
        {
            WriteRetailFloat(Target, 0x54, 1.0f);
            WriteRetailFloat(Target, 0x58, 0.0f);
            WriteRetailFloat(Target, 0x5c, static_cast<float>(1.0 / (static_cast<double>(range) * range * 0.25)));
            WriteRetailFloat(Target, 0x4c, static_cast<float>(static_cast<double>(range) + range));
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

    // FUN_06f423a0: copy 8 dwords -> entity+0xf0, SET slot 9.
    void ApplyAudioProps(FThornEntity* Entity, const float* Props8)
    {
        // The control is read before the copy.
        ISoundControl* Control = Entity->SoundControl;
        CopyPoseWordsForward(Entity->Audio, Props8, 8);
        if (Control != nullptr)
            Control->SetAudioProps(Entity->Audio, -1);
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
            // Next is read after the reciprocal removal. Retail continues at SavedNext->Next
            // (06f416ef), so it skips every other link (wrapping through the sentinel); the port
            // continues at SavedNext and unbinds every link. A self-link frees Node in the
            // reciprocal removal, in retail as here.
            FThornMonitorLinkNode* SavedNext = Node->Next;
            Self->MonitorLinks.Erase(Node);
            Node = SavedNext;
        }
        return 1; // Also for an empty list.
    }
