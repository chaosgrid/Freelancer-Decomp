// Submitting an engine instance for a UI widget (plain, tinted, material, outlined), the
// cursor unproject through the Win3D scene camera, and the ray-versus-box hit test. Declared in
// win3d_engine_submit.h.
//
// Retail: freelancer.exe, Win3D engine submit helpers.

#include "Interface/win3d_engine_submit.h"

#include "Common/Csys.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Core/game_options.h"
#include "Core/globals.h"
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

// DAT_0067dd10
CI3DMathEngine* g_Win3DObjectMath = nullptr;

namespace
{
    constexpr float ONE = 1.0f;

    // RS 0x0e / 0x17.
    constexpr D3DRENDERSTATETYPE RS_Z_WRITE_ENABLE = D3DRS_ZWRITEENABLE;
    constexpr D3DRENDERSTATETYPE RS_DEPTH_FUNCTION = D3DRS_ZFUNC;

    // LAB_0059d020. Retail's atexit dtor only puts the camera vtables back -- nothing for the
    // port's plain CSpaceCamera to undo.
    struct Win3DSceneCameraStaticInit
    {
        Win3DSceneCameraStaticInit()
        {
            g_Win3DSceneCamera.Construct();
        }
    };
    Win3DSceneCameraStaticInit g_Win3DSceneCameraStaticInit;

    // DAT_0067dd4c -- the ray-box test's lazily acquired 3DMathEngine.
    CI3DMathEngine* g_RayBoxMathEngine = nullptr;

    IRenderPipeline* GetPipe()
    {
        return DALib::g_Pipeline;
    }

    // DAT_00667e38 -- the material and tinted submits' lazily acquired 3DMathEngine; nothing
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
        // Non-zero: D3DCMP_LESSEQUAL (4), no z write; else D3DCMP_ALWAYS (8), z write on.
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
}

CSpaceCamera* GetWin3DSceneCamera()
{
    // FUN_0059da60. The camera's viewport is written only by Win3DSetViewportSize, with the
    // created surface size.
    return &g_Win3DSceneCamera;
}

void CClientMeshHolder::SubmitWin3DEngineInstance(void* archAnchor, unsigned char depthTested,
                                                  float scale, unsigned long flags)
{
    // FUN_0059efa0 (thiscall on the holder, RET 0x10). No test of the holder, its instance, the
    // renderer or the pipeline; the depth states are not restored.
    ApplyDepthStates(GetPipe(), depthTested);

    // Scale != 1 passes a scaled identity with Flags | 0x30; else no matrix.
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

    DALib::g_Renderer->RenderInstance(archAnchor, m_EngineInstance, 1.0f, slotFlags, xform, nullptr);
}

void SubmitWin3DTintedEngineInstance(void* archAnchor, InstanceIndex engineInstance,
                                     unsigned char materialSelector, unsigned long flags,
                                     unsigned char const colorRGBA[4],
                                     unsigned char depthTested, float scale)
{
    // FUN_00434310 (cdecl, 7 args).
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

    // Neither GetOverrideMaterial's result nor the material is tested, as retail.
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
    double const byteToUnit = 0.00392156862745098; // DAT_005c89c8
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

void SubmitWin3DTintedEngineInstanceWrapped(void* archAnchor, InstanceIndex engineInstance,
                                            unsigned char frontCull,
                                            unsigned char const colorRGBA[4],
                                            unsigned char depthTested, float scale,
                                            unsigned long flags)
{
    // FUN_00434630.
    unsigned long orFlags = flags | 0x8200;
    if (frontCull == 0)
        orFlags |= DRAW_NO_CHILDREN;
    // The material selector is the constant 1, not the depth byte.
    SubmitWin3DTintedEngineInstance(archAnchor, engineInstance, 1, orFlags, colorRGBA,
                                    depthTested, scale);
}

int SubmitWin3DMaterialEngineInstance(void* camera, InstanceIndex engineInstance, unsigned char frontCull,
                                      unsigned char const colorRGBA[4],
                                      unsigned char depthTested, float scale,
                                      unsigned char param10, unsigned long flags)
{
    // FUN_00433f40
    if (engineInstance == INVALID_INSTANCE_INDEX)
        return 1;

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int savedDepthFunc = 0;
    int savedZWrite = 0;
    pipe->GetRenderState(RS_DEPTH_FUNCTION, &savedDepthFunc);
    pipe->GetRenderState(RS_Z_WRITE_ENABLE, &savedZWrite);
    ApplyDepthStates(pipe, depthTested);

    // Retail does not test the material before using it.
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

    // Parameter 0 = the colour (type 4), parameter 0xa = bParam10 (type 1).
    alignas(4) unsigned char colourValue[4 + 16];
    *reinterpret_cast<unsigned long*>(colourValue) = 4;
    float* const colour = reinterpret_cast<float*>(colourValue + 4);
    double const byteToUnit = 0.00392156862745098; // DAT_005c89c8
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

void SubmitWin3DOutlinedEngineInstance(void* camera, InstanceIndex engineInstance,
                                       unsigned char frontCull, unsigned char const colorRGBA[4],
                                       float scale, unsigned long flags)
{
    // FUN_00434670
    unsigned char const black[4] = {0, 0, 0, 0};
    SubmitWin3DMaterialEngineInstance(camera, engineInstance, frontCull, black, 0, scale, 0,
                                      flags);
    unsigned long orFlags = flags | 0x8100;
    if (frontCull == 0)
        orFlags |= DRAW_NO_CHILDREN;
    SubmitWin3DTintedEngineInstance(camera, engineInstance, 1, orFlags, colorRGBA, 1, scale);
}

bool Win3DRayHitsAABBHalfExtents(Vector const* halfExtents, Transform const* xform,
                                 Vector const* rayDir)
{
    // FUN_005a1130 (thiscall on HalfExtents, RET 8). The ray direction is inverse-transformed
    // as a point: LocalDir = Out + Translation, LocalOrigin = -Translation. Then the plane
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
