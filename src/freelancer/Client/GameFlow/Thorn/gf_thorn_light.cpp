// Thorn_Light and Thorn_LightReference: the objects LIGHT entities are bound to. The classes
// are declared in gf_thorn_light.h.
//
// The script light registry, the engine light wrapper and the nearest-light selection are defined
// here too.
//
// Retail: freelancer.exe, Client\GF\ScriptLight.cpp.

#include "GameFlow/Thorn/gf_thorn_light.h"

#include "dacom.h"
#include "DALib.h"
#include "Common/Graphics/engine_light.h"
#include "GameFlow/Thorn/gf_script.h"
#include "x86math.h"

#include <math.h>
#include <cstdint>
#include <cstring>

namespace
{
    // DAT_0066d130 / DAT_0066d230.
    const int kGfLightRegistrySize = 0x40;
    FGfLightWrapper* G_GfLightRegistry[kGfLightRegistrySize] = {};
    unsigned char G_GfLightEnabled[kGfLightRegistrySize] = {};
}

int GfLightRegistryCount()
{
    // FUN_00452f70.
    return kGfLightRegistrySize;
}

FGfLightWrapper* GfLightRegistryGet(int Index)
{
    // FUN_00452f80: only an enable byte of exactly 1 returns the slot.
    if (G_GfLightEnabled[Index] != 1)
        return nullptr;
    return G_GfLightRegistry[Index];
}

int GfLightRegistryAdd(FGfLightWrapper* Wrapper, bool bOn)
{
    // Inlined in FUN_00452fa0: the first null slot of DAT_0066d130.
    int Index = 0;
    for (Index = 0; Index < kGfLightRegistrySize; ++Index)
    {
        if (G_GfLightRegistry[Index] == nullptr)
        {
            G_GfLightRegistry[Index] = Wrapper;
            G_GfLightEnabled[Index] = bOn ? 1 : 0;
            return Index;
        }
    }
    return -1;
}

void GfLightRegistrySetEnabled(int Index, bool bOn)
{
    // Thorn_Light's D3D-light slot 3, LAB_00453310. The caller tests the index for -1 first.
    G_GfLightEnabled[Index] = bOn ? 1 : 0;
}

bool GfLightRegistryIsEnabled(int Index)
{
    // Thorn_Light's D3D-light slot 6, LAB_004533f0. The byte only ever holds 0 or 1.
    return G_GfLightEnabled[Index] != 0;
}

void GfLightRegistryRemove(int Index)
{
    // LAB_00453100. No range check, as retail.
    G_GfLightRegistry[Index] = nullptr;
    G_GfLightEnabled[Index] = 0;
}

FGfLightWrapper* GfLightWrapperCreate(Csys const* Frame12, FD3dLight8 const* Source,
                                      Vector const* Direction, unsigned char Group)
{
    // FUN_00556fd0: operator new(8), both fields zeroed.
    FGfLightWrapper* Wrapper = new FGfLightWrapper;
    Wrapper->Light = nullptr;
    Wrapper->Group = 0;
    // The 0xc8 light, its source, position and look-at orientation, then the enable through its
    // slot 1 -- all of it is EngineLightCreate.
    Wrapper->Light = EngineLightCreate(Frame12, Source, Direction);
    Wrapper->Group = Group;
    return Wrapper;
}

void GfLightWrapperDestroy(FGfLightWrapper** Field)
{
    // FUN_00557130.
    FGfLightWrapper* Wrapper = *Field;
    if (Wrapper == nullptr)
        return;
    if (Wrapper->Light != nullptr)
        EngineLightDestroy(Wrapper->Light);
    Wrapper->Light = nullptr;
    Wrapper->Group = 0;
    delete Wrapper;
    *Field = nullptr;
}

bool GfLightScore(FD3dLight8 const* D3d, Vector const* LightPos3, Vector const* Dir3,
                  float const* Pos3, float /*Radius*/, float* OutScore)
{
    // FUN_005586f0 (cdecl; the fifth argument is never read). The x87 sequence is modelled at
    // the 53-bit precision control MSVC runs with: every float store is a float rounding below,
    // every value left on the stack stays a double.
    if (D3d->Type == kLightDirectional)
    {
        // Directional: always taken.
        *OutScore = 3.0f;
        return true;
    }

    // Only an exact zero (not a NaN) is "not taken".
    double const RangeSq = static_cast<double>(D3d->Range) * static_cast<double>(D3d->Range);
    if (RangeSq == 0.0)
    {
        *OutScore = 0.0f;
        return false;
    }

    // dx / dy are stored as floats, dz is kept on the stack and multiplied by its stored float;
    // sum order (dz*dz + dx*dx) + dy*dy.
    float const Dx = static_cast<float>(static_cast<double>(Pos3[0]) - LightPos3->x);
    float const Dy = static_cast<float>(static_cast<double>(Pos3[1]) - LightPos3->y);
    double const DzWide = static_cast<double>(Pos3[2]) - LightPos3->z;
    float const Dz = static_cast<float>(DzWide);
    double const DistSq =
        (DzWide * Dz + static_cast<double>(Dx) * Dx) + static_cast<double>(Dy) * Dy;

    // 2.0f is DAT_005d55b4; a point light keeps it.
    double Base = 2.0;
    if (D3d->Type != kLightPoint)
    {
        // The cone test runs unless DistSq < 1e-5 (DAT_005c75f0).
        if (!(DistSq < 1e-5))
        {
            double const Dot = (static_cast<double>(Dir3->z) * Dz +
                                static_cast<double>(Dir3->y) * Dy) +
                               static_cast<double>(Dx) * Dir3->x;
            double const CosAngle = Dot / sqrt(DistSq);
            float const CosAngleStored = static_cast<float>(CosAngle);
            // 2.0 is kept only when the angle is strictly inside the half cone.
            double const CosHalfPhi = cos(static_cast<double>(D3d->Phi) * 0.5);
            if (!(CosAngle > CosHalfPhi))
                Base = CosAngleStored;
        }
    }

    *OutScore = static_cast<float>(Base - DistSq / RangeSq);
    return true;
}

void GfLightsSelectNearest(FGfLightWrapper* const* List, int Count, float const* Pos3,
                           float Radius, unsigned char Group, int MaxCount,
                           FEngineLight** OutLights, float* OutScores, int* InOutCount)
{
    // FUN_00557170 (cdecl).
    int Index = 0;
    for (Index = 0; Index < *InOutCount; ++Index)
    {
        OutLights[Index] = nullptr;
        OutScores[Index] = 0.0f;
    }
    *InOutCount = 0;

    for (Index = 0; Index < Count; ++Index)
    {
        FGfLightWrapper* Wrapper = List[Index];
        if (Wrapper == nullptr)
            continue;
        FEngineLight* Light = Wrapper->Light;
        if (Light == nullptr)
            continue;
        if (Wrapper->Group != Group)
            continue;

        // FUN_00411370, then FUN_005586f0.
        Vector Dir;
        Vector* DirOut = Light->ComputeDirection(&Dir, nullptr, nullptr);
        float Score = 0.0f;
        if (!GfLightScore(&Light->D3d, &Light->Position, DirOut, Pos3, Radius, &Score))
            continue;

        // The arrays run from the highest score down.
        int const Used = *InOutCount;
        int Slot = 0;
        while (Slot < Used && Score < OutScores[Slot])
            ++Slot;
        int Move = 0;
        for (Move = Used; Move > Slot; --Move)
        {
            OutLights[Move] = OutLights[Move - 1];
            OutScores[Move] = OutScores[Move - 1];
        }
        OutLights[Slot] = Light;
        OutScores[Slot] = Score;
        ++*InOutCount;
    }

    // The count is cut to MaxCount only at the end.
    if (*InOutCount > MaxCount)
        *InOutCount = MaxCount;
}

void GfLightsApplyNearest(FGfLightWrapper* const* List, int Count, InstanceIndex Instance,
                          unsigned char Group, ICamera* Camera)
{
    // FUN_005572b0 (cdecl).
    const Vector* Pos = DALib::g_Engine->GetInstancePosition(Instance);
    // Radius 10000.0f (DAT_005e129c), at most 4 lights, 0x40-entry arrays with the in/out count
    // seeded to 0x40.
    FEngineLight* Lights[0x40];
    float Scores[0x40];
    int Selected = 0x40;
    float const PosCopy[3] = {Pos->x, Pos->y, Pos->z};
    GfLightsSelectNearest(List, Count, PosCopy, 10000.0f, Group, 4, Lights, Scores, &Selected);
    // FUN_004102c0.
    EngineLightApplyList(Lights, static_cast<unsigned>(Selected), Camera, nullptr);
}

namespace
{
    char const* const GScriptLightFile = "E:\\FL\\Scratch\\Source\\Client\\GF\\ScriptLight.cpp";

    // DAT_0066d27c -- this file's 3DMathEngine, acquired (FUN_005b73e0) on first use by each of
    // the three bodies that read it.
    I3DMathEngine* G_ThornLightMath = nullptr;

    I3DMathEngine* ThornLightMath()
    {
        if (G_ThornLightMath == nullptr)
            G_ThornLightMath = Acquire3DMathEngine();
        return G_ThornLightMath;
    }

    FEngineLight* EngineLightOf(FGfLightWrapper* Wrapper)
    {
        return Wrapper->Light;
    }

    // The tail shared by LAB_00453150 / LAB_004531e0 / LAB_00453330: the direction carried into
    // the current orientation (3DMathEngine slot 11, TransformMatrix(out, Orient, Direction)),
    // LookMatrixYup of it, and FUN_00410f60 on the engine light when the wrapper holds one. The
    // wrapper itself is dereferenced without a test.
    void PushLightOrientation(FThornLight& Self)
    {
        Vector Rotated;
        ThornLightMath()->TransformMatrix(Rotated, Self.Orient,
                                          Self.Direction);
        Vector Look;
        Look.x = Rotated.x;
        Look.y = Rotated.y;
        Look.z = Rotated.z;
        Matrix const LookOrient = LookMatrixYup(Look);
        FEngineLight* const Light = EngineLightOf(Self.Wrapper);
        if (Light != nullptr)
            Light->SetOrientation(&LookOrient.E[0][0]);
    }
}

// ---------------------------------------------------------------------------------------
// Thorn_Light
// ---------------------------------------------------------------------------------------

// FUN_00452fa0. FUN_00556fd0 gets the snap's position, props+0x28 (the D3DLIGHT8), props+0x0c and
// the light group; the registry slot takes the enable byte props+0x20 != 0.
FThornLight::FThornLight(Csys const& ScriptFrame, FGfScript* InOwner, FThornEntitySnap const* Desc)
    : FThornComponent(ScriptFrame, InOwner, Desc),
      Wrapper(nullptr),
      RegistryIndex(-1)
{
    FThornLightProps const* const Props = &Desc->Light;
    // Pos (+0x08) and Orient (+0x14) of the snap are a Csys.
    Wrapper = GfLightWrapperCreate(reinterpret_cast<Csys const*>(&Desc->Pos),
                                   ThornLightPropsD3d(Props), ThornLightPropsTarget(Props),
                                   Desc->LtGrp);
    memcpy(&Orient, &Desc->Orient, sizeof(Orient));
    Direction.x = Desc->Light.Direction.x;
    Direction.y = Desc->Light.Direction.y;
    Direction.z = Desc->Light.Direction.z;
    RegistryIndex = GfLightRegistryAdd(Wrapper, Desc->Light.On != 0);
}

// LAB_004531e0. No script-frame transform.
GENRESULT DACOM_API FThornLight::SetTransform(const Transform* Transform12)
{
    FEngineLight* const Light = EngineLightOf(Wrapper);
    if (Light != nullptr)
        Light->SetPosition(&Transform12->Translation);
    memcpy(&Orient, Transform12, sizeof(Orient));
    PushLightOrientation(*this);
    return GR_OK;
}

// LAB_004532d0. Without a light the position part of Out is not written.
GENRESULT DACOM_API FThornLight::GetTransform(Transform* OutTransform12)
{
    FEngineLight* const Light = EngineLightOf(Wrapper);
    if (Light != nullptr)
    {
        OutTransform12->Translation.x = Light->Position.x;
        OutTransform12->Translation.y = Light->Position.y;
        OutTransform12->Translation.z = Light->Position.z;
    }
    memcpy(OutTransform12, &Orient, sizeof(Orient));
    return GR_OK;
}

// LAB_00453130. FEngineLight::SetPosition is FUN_00410ef0.
GENRESULT DACOM_API FThornLight::SetPosition(const Vector* Position)
{
    FEngineLight* const Light = EngineLightOf(Wrapper);
    if (Light != nullptr)
        Light->SetPosition(Position);
    return GR_OK;
}

// LAB_00453150.
GENRESULT DACOM_API FThornLight::SetOrientation(const Matrix* Orient9)
{
    memcpy(&Orient, Orient9, sizeof(Orient));
    PushLightOrientation(*this);
    return GR_OK;
}

// LAB_00453280. Without a light nothing is written.
GENRESULT DACOM_API FThornLight::GetPosition(Vector* OutPosition)
{
    FEngineLight* const Light = EngineLightOf(Wrapper);
    if (Light != nullptr)
    {
        OutPosition->x = Light->Position.x;
        OutPosition->y = Light->Position.y;
        OutPosition->z = Light->Position.z;
    }
    return GR_OK;
}

// LAB_004532b0.
GENRESULT DACOM_API FThornLight::GetOrientation(Matrix* OutOrient9)
{
    memcpy(OutOrient9, &Orient, sizeof(Orient));
    return GR_OK;
}

// LAB_00453310.
GENRESULT DACOM_API FThornLight::SetOn(int On)
{
    if (RegistryIndex != -1)
        GfLightRegistrySetEnabled(RegistryIndex, On != 0);
    return GR_OK;
}

// LAB_004533d0. FEngineLight::SetLight is FUN_00411120.
GENRESULT DACOM_API FThornLight::SetLight(void const* D3dLight8)
{
    FEngineLight* const Light = EngineLightOf(Wrapper);
    if (Light != nullptr)
        Light->SetLight(static_cast<FD3dLight8 const*>(D3dLight8));
    return GR_OK;
}

// LAB_00453330.
GENRESULT DACOM_API FThornLight::SetDirection(Vector* Dir)
{
    Direction.x = Dir->x;
    Direction.y = Dir->y;
    Direction.z = Dir->z;
    PushLightOrientation(*this);
    return GR_OK;
}

// LAB_004533f0.
GENRESULT DACOM_API FThornLight::GetOn(int* OutOn)
{
    *OutOn = 0;
    if (RegistryIndex != -1)
        *OutOn = GfLightRegistryIsEnabled(RegistryIndex) ? 1 : 0;
    return GR_OK;
}

// LAB_00453450. 0x1a dwords from the light's +0x0c.
GENRESULT DACOM_API FThornLight::GetLight(void* OutD3dLight8)
{
    FEngineLight* const Light = EngineLightOf(Wrapper);
    if (Light != nullptr)
        memcpy(OutD3dLight8, &Light->D3d, sizeof(FD3dLight8));
    return GR_OK;
}

// LAB_00453420.
GENRESULT DACOM_API FThornLight::GetDirection(Vector* OutDir)
{
    OutDir->x = Direction.x;
    OutDir->y = Direction.y;
    OutDir->z = Direction.z;
    return GR_OK;
}

// LAB_00453100. No -1 test on the registry index.
void FThornLight::Stop()
{
    GfLightRegistryRemove(RegistryIndex);
    RegistryIndex = -1;
    GfLightWrapperDestroy(&Wrapper);
}

// FUN_00450870.
InstanceIndex FThornLight::GetEngineInstance()
{
    return static_cast<intptr_t>(-1);
}

// ---------------------------------------------------------------------------------------
// The reference forwarders (ICF-shared by the light, marker and sound references)
// ---------------------------------------------------------------------------------------

GENRESULT ThornReferenceSetPosition(FThornComponent* Target, const Vector* Position)
{
    if (Target == nullptr)
        return kThornReferenceMissing;
    return Target->SetPosition(Position);
}

GENRESULT ThornReferenceSetOrientation(FThornComponent* Target, const Matrix* Orient9)
{
    if (Target == nullptr)
        return kThornReferenceMissing;
    return Target->SetOrientation(Orient9);
}

GENRESULT ThornReferenceGetPosition(FThornComponent* Target, Vector* OutPosition)
{
    if (Target == nullptr)
        return kThornReferenceMissing;
    return Target->GetPosition(OutPosition);
}

GENRESULT ThornReferenceGetOrientation(FThornComponent* Target, Matrix* OutOrient9)
{
    if (Target == nullptr)
        return kThornReferenceMissing;
    return Target->GetOrientation(OutOrient9);
}

GENRESULT ThornReferenceSetTransform(FThornComponent* Target, const Transform* Xform12)
{
    if (Target == nullptr)
        return kThornReferenceMissing;
    return Target->SetTransform(Xform12);
}

GENRESULT ThornReferenceGetTransform(FThornComponent* Target, Transform* OutXform12)
{
    if (Target == nullptr)
        return kThornReferenceMissing;
    return Target->GetTransform(OutXform12);
}

InstanceIndex ThornReferenceGetEngineInstance(FThornComponent* Target)
{
    if (Target == nullptr)
        return static_cast<intptr_t>(-1);
    return Target->GetEngineInstance();
}

// ---------------------------------------------------------------------------------------
// Thorn_LightReference
// ---------------------------------------------------------------------------------------

// FUN_00453480. The lookup uses the snap's name, not the malloc'd copy.
FThornLightReference::FThornLightReference(Csys const& ScriptFrame, FGfScript* InOwner,
                                           FThornEntitySnap const* Desc)
    : FThornComponent(ScriptFrame, InOwner, Desc),
      Target(nullptr)
{
    Target = G_GfScriptManager.FindCreatedEntity(kThornEntityLight, Desc->Name);
    if (Target == nullptr)
        FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: invalid light reference to name %s",
              GScriptLightFile, 0x177, Desc->Name);
}

// LAB_00457c00 / LAB_00457c20.
GENRESULT DACOM_API FThornLightReference::SetTransform(const Transform* Transform12)
{
    return ThornReferenceSetTransform(Target, Transform12);
}

GENRESULT DACOM_API FThornLightReference::GetTransform(Transform* OutTransform12)
{
    return ThornReferenceGetTransform(Target, OutTransform12);
}

// LAB_00457bc0 / LAB_00457be0 / LAB_00453560 / LAB_00453580.
GENRESULT DACOM_API FThornLightReference::SetPosition(const Vector* Position)
{
    return ThornReferenceSetPosition(Target, Position);
}

GENRESULT DACOM_API FThornLightReference::SetOrientation(const Matrix* Orient9)
{
    return ThornReferenceSetOrientation(Target, Orient9);
}

GENRESULT DACOM_API FThornLightReference::GetPosition(Vector* OutPosition)
{
    return ThornReferenceGetPosition(Target, OutPosition);
}

GENRESULT DACOM_API FThornLightReference::GetOrientation(Matrix* OutOrient9)
{
    return ThornReferenceGetOrientation(Target, OutOrient9);
}

// LAB_004535a0 .. LAB_00453640 -- the target's D3D-light facet, same slot; -1 without one.
GENRESULT DACOM_API FThornLightReference::SetOn(int On)
{
    if (Target == nullptr)
        return kThornReferenceMissing;
    return static_cast<ID3DLightControl*>(Target)->SetOn(On);
}

GENRESULT DACOM_API FThornLightReference::SetLight(void const* D3dLight8)
{
    if (Target == nullptr)
        return kThornReferenceMissing;
    return Target->SetLight(D3dLight8);
}

GENRESULT DACOM_API FThornLightReference::SetDirection(Vector* Dir)
{
    if (Target == nullptr)
        return kThornReferenceMissing;
    return Target->SetDirection(Dir);
}

GENRESULT DACOM_API FThornLightReference::GetOn(int* OutOn)
{
    if (Target == nullptr)
        return kThornReferenceMissing;
    return Target->GetOn(OutOn);
}

GENRESULT DACOM_API FThornLightReference::GetLight(void* OutD3dLight8)
{
    if (Target == nullptr)
        return kThornReferenceMissing;
    return Target->GetLight(OutD3dLight8);
}

GENRESULT DACOM_API FThornLightReference::GetDirection(Vector* OutDir)
{
    if (Target == nullptr)
        return kThornReferenceMissing;
    return Target->GetDirection(OutDir);
}

// LAB_00450cd0.
void FThornLightReference::Stop()
{
    Target = nullptr;
}

// LAB_00453550.
InstanceIndex FThornLightReference::GetEngineInstance()
{
    return ThornReferenceGetEngineInstance(Target);
}
