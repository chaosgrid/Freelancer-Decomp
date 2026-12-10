// Submitting an engine instance for a UI widget (plain, tinted, material, outlined), the
// cursor unproject through the Win3D scene camera, and the ray-versus-box hit test. Declared in
// Win3DEngineSubmit.h.
//
// Retail: freelancer.exe, Win3D engine submit helpers.

#include "Win3DEngineSubmit.h"

#include "Common/Csys.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Core/GameOptions.h"
#include "Render/IFLAppearance.h"
#include "Render/IMaterial.h"
#include "Render/IRenderPipeline.h"
#include "RendComp/RendComp.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <windows.h>

CSpaceCamera g_Win3DSceneCamera;

CI3DMathEngine* g_Win3DObjectMath = nullptr;

// Types and helpers local to this file.
namespace
{
    constexpr float ONE = 1.0f;

    constexpr D3DRENDERSTATETYPE RS_Z_WRITE_ENABLE = D3DRS_ZWRITEENABLE;
    constexpr D3DRENDERSTATETYPE RS_DEPTH_FUNCTION = D3DRS_ZFUNC;

    // The original's exit-time destructor undoes nothing that CSpaceCamera needs undone, so
    // there is none here.
    struct Win3DSceneCameraStaticInit
    {
        Win3DSceneCameraStaticInit()
        {
            g_Win3DSceneCamera.Construct();
        }
    };
    Win3DSceneCameraStaticInit g_Win3DSceneCameraStaticInit;

    // The ray-box test's lazily acquired 3DMathEngine.
    CI3DMathEngine* g_RayBoxMathEngine = nullptr;

    IRenderPipeline* GetPipe()
    {
        return DALib::g_Pipeline;
    }

    // The material and tinted submits' lazily acquired 3DMathEngine; nothing
    // releases it.
    CI3DMathEngine* g_Win3DSubmitMath = nullptr;

    // The scaled-identity block the three submits each inline: Scale on the local identity's
    // rotation, in place.
    void ScaleIdentityRotation(CI3DMathEngine*& cache, Matrix& rotation, float scale)
    {
        if (cache == nullptr)
            cache = Acquire3DMathEngine();
        cache->Scale(rotation, rotation, scale);
    }

    void ApplyDepthStates(IRenderPipeline* pipe, unsigned char depthTested)
    {
        // Non-zero: D3DCMP_LESSEQUAL, no z write; else D3DCMP_ALWAYS, z write on.
        if (depthTested != 0)
        {
            pipe->SetRenderState(RS_DEPTH_FUNCTION, D3DCMP_LESSEQUAL);
            pipe->SetRenderState(RS_Z_WRITE_ENABLE, 0);
        }
        else
        {
            pipe->SetRenderState(RS_DEPTH_FUNCTION, D3DCMP_ALWAYS);
            pipe->SetRenderState(RS_Z_WRITE_ENABLE, 1);
        }
    }

    bool SlabHitStrict(float originA, float originB, float originC, float dirA, float dirB,
                       float dirC, float halfB, float halfC)
    {
        // t is rounded to float.
        if (dirA == 0.0f)
            return false;
        float const t = -(originA / dirA);
        if (!(t > 0.0f))
            return false;
        if (!(std::fabs(originB + dirB * t) < halfB))
            return false;
        if (!(std::fabs(originC + dirC * t) < halfC))
            return false;
        return true;
    }
} // namespace

// Retail: 0x0059efa0
void CClientMeshHolder::SubmitWin3DEngineInstance(void* archAnchor, unsigned char depthTested,
                                                  float scale, unsigned long flags)
{
    // As in the original, nothing tests the holder, its instance, the renderer or the pipeline;
    // the depth states are not restored.
    ApplyDepthStates(GetPipe(), depthTested);

    // A scale other than 1 passes a scaled identity with DRAW_ROTATE_OFFSET | DRAW_CONJUGATE;
    // else no matrix.
    Transform const* xform = nullptr;
    unsigned long slotFlags = flags;
    Transform scaleMtx;
    if (scale != ONE)
    {
        TransformSetIdentity(scaleMtx);
        ScaleIdentityRotation(g_Win3DObjectMath, scaleMtx.rotation, scale);
        xform = &scaleMtx;
        slotFlags |= DRAW_ROTATE_OFFSET | DRAW_CONJUGATE;
    }

    DALib::g_Renderer->RenderInstance(archAnchor, EngineInstance, 1.0f, slotFlags, xform, nullptr);
}

// Retail: 0x00434310
void SubmitWin3DTintedEngineInstance(void* archAnchor, InstanceIndex engineInstance,
                                     unsigned char materialSelector, unsigned long flags,
                                     unsigned char const colorRGBA[4],
                                     unsigned char depthTested, float scale)
{
    if (GetGameOption(GAME_OPT_SHIP_WIRES) == 0)
        return;
    if (engineInstance == INVALID_INSTANCE_INDEX)
        return;

    // The two depth states saved, then set; restored at the end.
    IRenderPipeline* const pipe = GetPipe();
    int savedDepthFunc = 0;
    int savedZWrite = 0;
    pipe->GetRenderState(RS_DEPTH_FUNCTION, &savedDepthFunc);
    pipe->GetRenderState(RS_Z_WRITE_ENABLE, &savedZWrite);
    ApplyDepthStates(pipe, depthTested);

    // Neither GetOverrideMaterial's result nor the material is tested, as in the original.
    IMaterial* material = nullptr;
    IFLAppearance* ifl = nullptr;
    if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance, reinterpret_cast<void**>(&ifl)) >= 0)
    {
        void* outMat = nullptr;
        ifl->GetOverrideMaterial((unsigned long)materialSelector, &outMat);
        material = reinterpret_cast<IMaterial*>(outMat);
        ifl->Release();
    }
    else if (ifl != nullptr)
    {
        ifl->Release();
    }

    // Parameter 0 = the colour (value type 4, each byte times the double 1/255, as floats).
    alignas(4) unsigned char valueBlob[4 + 16];
    *reinterpret_cast<unsigned long*>(valueBlob) = 4;
    float* const floats = reinterpret_cast<float*>(valueBlob + 4);
    double const byteToUnit = 0.00392156862745098;
    floats[0] = (float)((double)colorRGBA[0] * byteToUnit);
    floats[1] = (float)((double)colorRGBA[1] * byteToUnit);
    floats[2] = (float)((double)colorRGBA[2] * byteToUnit);
    floats[3] = (float)((double)colorRGBA[3] * byteToUnit);
    material->SetParameterValue(0, valueBlob);

    Transform const* xform = nullptr;
    unsigned long slotFlags = flags;
    Transform scaleMtx;
    if (scale != ONE)
    {
        TransformSetIdentity(scaleMtx);
        ScaleIdentityRotation(g_Win3DSubmitMath, scaleMtx.rotation, scale);
        xform = &scaleMtx;
        slotFlags |= DRAW_ROTATE_OFFSET | DRAW_CONJUGATE;
    }

    DALib::g_Renderer->RenderInstance(archAnchor, engineInstance, 1.0f, slotFlags, xform, material);
    pipe->SetRenderState(RS_DEPTH_FUNCTION, savedDepthFunc);
    pipe->SetRenderState(RS_Z_WRITE_ENABLE, savedZWrite);
}

// Retail: 0x00434630
void SubmitWin3DTintedEngineInstanceWrapped(void* archAnchor, InstanceIndex engineInstance,
                                            unsigned char frontCull,
                                            unsigned char const colorRGBA[4],
                                            unsigned char depthTested, float scale,
                                            unsigned long flags)
{
    // 0x200 has no reader in RendComp.
    unsigned long orFlags = flags | DRAW_NO_VERTEX_COPY | 0x200;
    if (frontCull == 0)
        orFlags |= DRAW_NO_CHILDREN;
    // The material selector is the constant 1.
    SubmitWin3DTintedEngineInstance(archAnchor, engineInstance, 1, orFlags, colorRGBA,
                                    depthTested, scale);
}

// Retail: 0x00433f40
int SubmitWin3DMaterialEngineInstance(void* camera, InstanceIndex engineInstance, unsigned char frontCull,
                                      unsigned char const colorRGBA[4],
                                      unsigned char depthTested, float scale,
                                      unsigned char param10, unsigned long flags)
{
    if (engineInstance == INVALID_INSTANCE_INDEX)
        return 1;

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int savedDepthFunc = 0;
    int savedZWrite = 0;
    pipe->GetRenderState(RS_DEPTH_FUNCTION, &savedDepthFunc);
    pipe->GetRenderState(RS_Z_WRITE_ENABLE, &savedZWrite);
    ApplyDepthStates(pipe, depthTested);

    // As in the original, the material is not tested before use.
    IMaterial* material = nullptr;
    IFLAppearance* ifl = nullptr;
    if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance, reinterpret_cast<void**>(&ifl)) >= 0)
    {
        void* outMat = nullptr;
        ifl->GetOverrideMaterial(0, &outMat);
        material = reinterpret_cast<IMaterial*>(outMat);
        ifl->Release();
    }
    else if (ifl != nullptr)
    {
        ifl->Release();
    }

    // Parameter 0 = the colour (type 4), parameter 0xa = param10 (type 1).
    alignas(4) unsigned char colourValue[4 + 16];
    *reinterpret_cast<unsigned long*>(colourValue) = 4;
    float* const colour = reinterpret_cast<float*>(colourValue + 4);
    double const byteToUnit = 0.00392156862745098;
    colour[0] = (float)((double)colorRGBA[0] * byteToUnit);
    colour[1] = (float)((double)colorRGBA[1] * byteToUnit);
    colour[2] = (float)((double)colorRGBA[2] * byteToUnit);
    colour[3] = (float)((double)colorRGBA[3] * byteToUnit);
    material->SetParameterValue(0, colourValue);
    alignas(4) unsigned char flagValue[4 + 16];
    memset(flagValue, 0, sizeof(flagValue));
    *reinterpret_cast<unsigned long*>(flagValue) = 1;
    *reinterpret_cast<unsigned long*>(flagValue + 4) = (param10 != 0) ? 1u : 0u;
    material->SetParameterValue(0xa, flagValue);

    unsigned long slotFlags = flags | DRAW_NO_CULL;
    if (frontCull == 0)
        slotFlags |= DRAW_NO_CHILDREN;
    Transform const* xform = nullptr;
    Transform scaleMtx;
    if (scale != 1.0f)
    {
        TransformSetIdentity(scaleMtx);
        ScaleIdentityRotation(g_Win3DSubmitMath, scaleMtx.rotation, scale);
        xform = &scaleMtx;
        slotFlags |= DRAW_ROTATE_OFFSET | DRAW_CONJUGATE;
    }
    int const result =
        DALib::g_Renderer->RenderInstance(camera, engineInstance, 1.0f, slotFlags, xform, material);

    pipe->SetRenderState(RS_DEPTH_FUNCTION, savedDepthFunc);
    pipe->SetRenderState(RS_Z_WRITE_ENABLE, savedZWrite);
    return result;
}

// Retail: 0x00434670
void SubmitWin3DOutlinedEngineInstance(void* camera, InstanceIndex engineInstance,
                                       unsigned char frontCull, unsigned char const colorRGBA[4],
                                       float scale, unsigned long flags)
{
    unsigned char const black[4] = {0, 0, 0, 0};
    SubmitWin3DMaterialEngineInstance(camera, engineInstance, frontCull, black, 0, scale, 0,
                                      flags);
    unsigned long orFlags = flags | DRAW_NO_VERTEX_COPY | DRAW_NO_CULL;
    if (frontCull == 0)
        orFlags |= DRAW_NO_CHILDREN;
    SubmitWin3DTintedEngineInstance(camera, engineInstance, 1, orFlags, colorRGBA, 1, scale);
}

// Retail: 0x005a1130
bool Win3DRayHitsAABBHalfExtents(Vector const* halfExtents, Transform const* xform,
                                 Vector const* rayDir)
{
    // The ray direction is inverse-transformed as a point: localDir = out + translation,
    // localOrigin = -translation. Then the plane
    // crossing on each axis whose direction is non-zero: t > 0 and both other coordinates
    // strictly inside their halves.
    if (halfExtents->x == 0.0f && halfExtents->y == 0.0f && halfExtents->z == 0.0f)
        return false;

    if (g_RayBoxMathEngine == nullptr)
        g_RayBoxMathEngine = Acquire3DMathEngine();

    Vector out;
    g_RayBoxMathEngine->InverseTransform(out, *xform, *rayDir);

    float const localDir[3] = {out.x + xform->translation.x, out.y + xform->translation.y,
                               out.z + xform->translation.z};
    float const localOrigin[3] = {-xform->translation.x, -xform->translation.y,
                                  -xform->translation.z};

    if (SlabHitStrict(localOrigin[0], localOrigin[1], localOrigin[2], localDir[0], localDir[1],
                      localDir[2], halfExtents->y, halfExtents->z))
        return true;
    if (SlabHitStrict(localOrigin[1], localOrigin[0], localOrigin[2], localDir[1], localDir[0],
                      localDir[2], halfExtents->x, halfExtents->z))
        return true;
    if (SlabHitStrict(localOrigin[2], localOrigin[0], localOrigin[1], localDir[2], localDir[0],
                      localDir[1], halfExtents->x, halfExtents->y))
        return true;
    return false;
}
