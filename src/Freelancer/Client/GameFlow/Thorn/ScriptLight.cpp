// Thorn_Light and Thorn_LightReference: the objects LIGHT entities are bound to. The classes
// are declared in ScriptLight.h.
//
// The script light registry, the engine light wrapper and the nearest-light selection are defined
// here too.
//
// Retail: freelancer.exe, Client\GF\ScriptLight.cpp.

#include "ScriptLight.h"

#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/Graphics/EngineLight.h"
#include "Script.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <cstdint>
#include <cstring>

// Helpers local to this file.
namespace
{
    const int GF_LIGHT_REGISTRY_SIZE = 0x40;
    GFLightWrapper* g_GFLightRegistry[GF_LIGHT_REGISTRY_SIZE] = {};
    unsigned char g_GFLightEnabled[GF_LIGHT_REGISTRY_SIZE] = {};
} // namespace

// Retail: 0x00452f70
int GFLightRegistryCount()
{
    return GF_LIGHT_REGISTRY_SIZE;
}

GFLightWrapper* GFLightRegistryGet(int index)
{
    // FUN_00452f80: only an enable byte of exactly 1 returns the slot.
    if (g_GFLightEnabled[index] != 1)
        return nullptr;
    return g_GFLightRegistry[index];
}

int GFLightRegistryAdd(GFLightWrapper* wrapper, bool on)
{
    // Inlined in FUN_00452fa0: the first null slot of DAT_0066d130.
    int index = 0;
    for (index = 0; index < GF_LIGHT_REGISTRY_SIZE; ++index)
    {
        if (g_GFLightRegistry[index] == nullptr)
        {
            g_GFLightRegistry[index] = wrapper;
            g_GFLightEnabled[index] = on ? 1 : 0;
            return index;
        }
    }
    return -1;
}

void GFLightRegistrySetEnabled(int index, bool on)
{
    // Thorn_Light's D3D-light slot 3, LAB_00453310. The caller tests the index for -1 first.
    g_GFLightEnabled[index] = on ? 1 : 0;
}

bool GFLightRegistryIsEnabled(int index)
{
    // Thorn_Light's D3D-light slot 6, LAB_004533f0. The byte only ever holds 0 or 1.
    return g_GFLightEnabled[index] != 0;
}

void GFLightRegistryRemove(int index)
{
    // LAB_00453100. No range check, as retail.
    g_GFLightRegistry[index] = nullptr;
    g_GFLightEnabled[index] = 0;
}

GFLightWrapper* GFLightWrapperCreate(Csys const* frame12, D3DLight8 const* source,
                                      Vector const* direction, unsigned char group)
{
    // FUN_00556fd0: operator new(8), both fields zeroed.
    GFLightWrapper* wrapper = new GFLightWrapper;
    wrapper->Light = nullptr;
    wrapper->Group = 0;
    // The 0xc8 light, its source, position and look-at orientation, then the enable through its
    // slot 1 -- all of it is EngineLightCreate.
    wrapper->Light = EngineLightCreate(frame12, source, direction);
    wrapper->Group = group;
    return wrapper;
}

// Retail: 0x00557130
void GFLightWrapperDestroy(GFLightWrapper** field)
{
    GFLightWrapper* wrapper = *field;
    if (wrapper == nullptr)
        return;
    if (wrapper->Light != nullptr)
        EngineLightDestroy(wrapper->Light);
    wrapper->Light = nullptr;
    wrapper->Group = 0;
    delete wrapper;
    *field = nullptr;
}

bool GFLightScore(D3DLight8 const* light, Vector const* lightPos3, Vector const* dir3,
                  float const* pos3, float /*Radius*/, float* outScore)
{
    // FUN_005586f0 (cdecl; the fifth argument is never read). The x87 sequence is modelled at
    // the 53-bit precision control MSVC runs with: every float store is a float rounding below,
    // every value left on the stack stays a double.
    if (light->Type == LIGHT_DIRECTIONAL)
    {
        // Directional: always taken.
        *outScore = 3.0f;
        return true;
    }

    // Only an exact zero (not a NaN) is "not taken".
    double const rangeSq = static_cast<double>(light->Range) * static_cast<double>(light->Range);
    if (rangeSq == 0.0)
    {
        *outScore = 0.0f;
        return false;
    }

    // dx / dy are stored as floats, dz is kept on the stack and multiplied by its stored float;
    // sum order (dz*dz + dx*dx) + dy*dy.
    float const dx = static_cast<float>(static_cast<double>(pos3[0]) - lightPos3->x);
    float const dy = static_cast<float>(static_cast<double>(pos3[1]) - lightPos3->y);
    double const dzWide = static_cast<double>(pos3[2]) - lightPos3->z;
    float const dz = static_cast<float>(dzWide);
    double const distSq =
        (dzWide * dz + static_cast<double>(dx) * dx) + static_cast<double>(dy) * dy;

    // 2.0f is DAT_005d55b4; a point light keeps it.
    double base = 2.0;
    if (light->Type != LIGHT_POINT)
    {
        // The cone test runs unless DistSq < 1e-5 (DAT_005c75f0).
        if (!(distSq < 1e-5))
        {
            double const dot = (static_cast<double>(dir3->z) * dz +
                                static_cast<double>(dir3->y) * dy) +
                               static_cast<double>(dx) * dir3->x;
            double const cosAngle = dot / sqrt(distSq);
            float const cosAngleStored = static_cast<float>(cosAngle);
            // 2.0 is kept only when the angle is strictly inside the half cone.
            double const cosHalfPhi = cos(static_cast<double>(light->Phi) * 0.5);
            if (!(cosAngle > cosHalfPhi))
                base = cosAngleStored;
        }
    }

    *outScore = static_cast<float>(base - distSq / rangeSq);
    return true;
}

// Retail: 0x00557170
void GFLightsSelectNearest(GFLightWrapper* const* list, int count, float const* pos3,
                           float radius, unsigned char group, int maxCount,
                           CEngineLight** outLights, float* outScores, int* inOutCount)
{
    int index = 0;
    for (index = 0; index < *inOutCount; ++index)
    {
        outLights[index] = nullptr;
        outScores[index] = 0.0f;
    }
    *inOutCount = 0;

    for (index = 0; index < count; ++index)
    {
        GFLightWrapper* wrapper = list[index];
        if (wrapper == nullptr)
            continue;
        CEngineLight* light = wrapper->Light;
        if (light == nullptr)
            continue;
        if (wrapper->Group != group)
            continue;

        // FUN_00411370, then FUN_005586f0.
        Vector dir;
        Vector* dirOut = light->ComputeDirection(&dir, nullptr, nullptr);
        float score = 0.0f;
        if (!GFLightScore(&light->GetD3d(), &light->GetPosition(), dirOut, pos3, radius, &score))
            continue;

        // The arrays run from the highest score down.
        int const used = *inOutCount;
        int slot = 0;
        while (slot < used && score < outScores[slot])
            ++slot;
        int move = 0;
        for (move = used; move > slot; --move)
        {
            outLights[move] = outLights[move - 1];
            outScores[move] = outScores[move - 1];
        }
        outLights[slot] = light;
        outScores[slot] = score;
        ++*inOutCount;
    }

    // The count is cut to MaxCount only at the end.
    if (*inOutCount > maxCount)
        *inOutCount = maxCount;
}

// Retail: 0x005572b0
void GFLightsApplyNearest(GFLightWrapper* const* list, int count, InstanceIndex instance,
                          unsigned char group, ICamera* camera)
{
    const Vector* pos = DALib::g_Engine->GetInstancePosition(instance);
    // Radius 10000.0f (DAT_005e129c), at most 4 lights, 0x40-entry arrays with the in/out count
    // seeded to 0x40.
    CEngineLight* lights[0x40];
    float scores[0x40];
    int selected = 0x40;
    float const posCopy[3] = {pos->x, pos->y, pos->z};
    GFLightsSelectNearest(list, count, posCopy, 10000.0f, group, 4, lights, scores, &selected);
    EngineLightApplyList(lights, (unsigned)selected, camera, nullptr);
}

// Helpers local to this file.
namespace
{
    char const* const g_ScriptLightFile = "E:\\FL\\Scratch\\Source\\Client\\GF\\ScriptLight.cpp";

    // DAT_0066d27c -- this file's 3DMathEngine, acquired (FUN_005b73e0) on first use by each of
    // the three bodies that read it.
    CI3DMathEngine* g_ThornLightMath = nullptr;

    CI3DMathEngine* ThornLightMath()
    {
        if (g_ThornLightMath == nullptr)
            g_ThornLightMath = Acquire3DMathEngine();
        return g_ThornLightMath;
    }

    CEngineLight* EngineLightOf(GFLightWrapper* wrapper)
    {
        return wrapper->Light;
    }

} // namespace

// The tail shared by LAB_00453150 / LAB_004531e0 / LAB_00453330: the direction carried into
// the current orientation (3DMathEngine slot 11, TransformMatrix(out, Orient, Direction)),
// LookMatrixYup of it, and FUN_00410f60 on the engine light when the wrapper holds one. The
// wrapper itself is dereferenced without a test.
void CThornLight::PushLightOrientation()
{
    Vector rotated;
    ThornLightMath()->TransformMatrix(rotated, m_Orient,
                                      m_Direction);
    Vector look;
    look = rotated;
    Matrix const lookOrient = LookMatrixYup(look);
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
        light->SetOrientation(&lookOrient);
}

// ---------------------------------------------------------------------------------------
// Thorn_Light
// ---------------------------------------------------------------------------------------

// FUN_00452fa0. FUN_00556fd0 gets the snap's position, props+0x28 (the D3DLIGHT8), props+0x0c and
// the light group; the registry slot takes the enable byte props+0x20 != 0.
CThornLight::CThornLight(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_Wrapper(nullptr),
      m_RegistryIndex(-1)
{
    ThornLightProps const* const props = &desc->Light;
    // Pos (+0x08) and Orient (+0x14) of the snap are a Csys.
    m_Wrapper = GFLightWrapperCreate(reinterpret_cast<Csys const*>(&desc->Pos),
                                   ThornLightPropsD3d(props), ThornLightPropsTarget(props),
                                   desc->LtGrp);
    m_Orient = desc->Orient;
    m_Direction = desc->Light.Direction;
    m_RegistryIndex = GFLightRegistryAdd(m_Wrapper, desc->Light.On != 0);
}

// No script-frame transform.
// Retail: 0x004531e0
Genresult DACOM_API CThornLight::SetTransform(const Transform* transform12)
{
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
        light->SetPosition(&transform12->translation);
    m_Orient = transform12->rotation;
    PushLightOrientation();
    return GR_OK;
}

// Without a light the position part of Out is not written.
// Retail: 0x004532d0
Genresult DACOM_API CThornLight::GetTransform(Transform* outTransform12)
{
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
    {
        outTransform12->translation = light->GetPosition();
    }
    outTransform12->rotation = m_Orient;
    return GR_OK;
}

// LAB_00453130. CEngineLight::SetPosition is FUN_00410ef0.
Genresult DACOM_API CThornLight::SetPosition(const Vector* position)
{
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
        light->SetPosition(position);
    return GR_OK;
}

// Retail: 0x00453150
Genresult DACOM_API CThornLight::SetOrientation(const Matrix* orient9)
{
    m_Orient = *orient9;
    PushLightOrientation();
    return GR_OK;
}

// Without a light nothing is written.
// Retail: 0x00453280
Genresult DACOM_API CThornLight::GetPosition(Vector* outPosition)
{
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
    {
        *outPosition = light->GetPosition();
    }
    return GR_OK;
}

// Retail: 0x004532b0
Genresult DACOM_API CThornLight::GetOrientation(Matrix* outOrient9)
{
    *outOrient9 = m_Orient;
    return GR_OK;
}

// Retail: 0x00453310
Genresult DACOM_API CThornLight::SetOn(int on)
{
    if (m_RegistryIndex != -1)
        GFLightRegistrySetEnabled(m_RegistryIndex, on != 0);
    return GR_OK;
}

// LAB_004533d0. CEngineLight::SetLight is FUN_00411120.
Genresult DACOM_API CThornLight::SetLight(void const* d3DLight8)
{
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
        light->SetLight(static_cast<D3DLight8 const*>(d3DLight8));
    return GR_OK;
}

// Retail: 0x00453330
Genresult DACOM_API CThornLight::SetDirection(Vector* dir)
{
    m_Direction = *dir;
    PushLightOrientation();
    return GR_OK;
}

// Retail: 0x004533f0
Genresult DACOM_API CThornLight::GetOn(int* outOn)
{
    *outOn = 0;
    if (m_RegistryIndex != -1)
        *outOn = GFLightRegistryIsEnabled(m_RegistryIndex) ? 1 : 0;
    return GR_OK;
}

// 0x1a dwords from the light's +0x0c.
// Retail: 0x00453450
Genresult DACOM_API CThornLight::GetLight(void* outD3DLight8)
{
    CEngineLight* const light = EngineLightOf(m_Wrapper);
    if (light != nullptr)
        *static_cast<D3DLight8*>(outD3DLight8) = light->GetD3d();
    return GR_OK;
}

// Retail: 0x00453420
Genresult DACOM_API CThornLight::GetDirection(Vector* outDir)
{
    *outDir = m_Direction;
    return GR_OK;
}

// No -1 test on the registry index.
// Retail: 0x00453100
void CThornLight::Stop()
{
    GFLightRegistryRemove(m_RegistryIndex);
    m_RegistryIndex = -1;
    GFLightWrapperDestroy(&m_Wrapper);
}

// Retail: 0x00450870
InstanceIndex CThornLight::GetEngineInstance()
{
    return (intptr_t)(-1);
}

// ---------------------------------------------------------------------------------------
// Thorn_LightReference
// ---------------------------------------------------------------------------------------

// The lookup uses the snap's name, not the malloc'd copy.
// Retail: 0x00453480
CThornLightReference::CThornLightReference(Csys const& scriptFrame, GFScript* inOwner,
                                           ThornEntitySnap const* desc)
    : CThornReference(scriptFrame, inOwner, desc)
{
    SetTarget(g_GFScriptManager.FindCreatedEntity(THORN_ENTITY_LIGHT, desc->Name));
    if (GetTarget() == nullptr)
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid light reference to name %s",
              g_ScriptLightFile, 0x177, desc->Name);
}

// LAB_004535a0 .. LAB_00453640 -- the target's D3D-light facet, same slot; -1 without one.
Genresult DACOM_API CThornLightReference::SetOn(int on)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return static_cast<ID3DLightControl*>(GetTarget())->SetOn(on);
}

// Retail: 0x004535e0
Genresult DACOM_API CThornLightReference::SetLight(void const* d3DLight8)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return GetTarget()->SetLight(d3DLight8);
}

// Retail: 0x004535c0
Genresult DACOM_API CThornLightReference::SetDirection(Vector* dir)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return GetTarget()->SetDirection(dir);
}

// Retail: 0x00453600
Genresult DACOM_API CThornLightReference::GetOn(int* outOn)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return GetTarget()->GetOn(outOn);
}

// Retail: 0x00453640
Genresult DACOM_API CThornLightReference::GetLight(void* outD3DLight8)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return GetTarget()->GetLight(outD3DLight8);
}

// Retail: 0x00453620
Genresult DACOM_API CThornLightReference::GetDirection(Vector* outDir)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return GetTarget()->GetDirection(outDir);
}
