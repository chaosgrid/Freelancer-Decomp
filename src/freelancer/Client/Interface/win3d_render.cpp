// The glClear translation to pipeline clears and the Win3D camera apply. Declared in
// win3d_render.h.
//
// Retail: freelancer.exe, Win3D / OpenGL layer helpers (FUN_004215e0 and neighbours).

#include "Interface/win3d_render.h"
#include "Interface/win3d_immediate.h"

#include "DALib/DALib.h"
#include "Core/globals.h"
#include "Render/IRenderPipeline.h"
#include "Render/Slots.h"          // Render::PipelineState
#include "Space/space_app.h"
#include "Common/CmnMisc.h"

#include <string.h>

#include <windows.h>

// The depth cache and the glEnable/glDisable translations live in win3d_immediate.cpp.

void ClearWin3DBuffers(unsigned int bits)
{
    // FUN_004215e0. No null test on the pipeline.
    IRenderPipeline* const pipe = DALib::g_Pipeline;

    unsigned long clearFlags = (bits & WIN3D_CLEAR_COLOUR) != 0 ? D3DCLEAR_TARGET : 0u;
    if ((bits & WIN3D_CLEAR_DEPTH) != 0)
        clearFlags |= D3DCLEAR_ZBUFFER;

    // The depth range is reset to [0, 1] on every clear, before the clear itself.
    pipe->SetDepthRange(0.0f, 1.0f);
    // The pipeline is re-read for the second call, as retail.
    DALib::g_Pipeline->ClearBuffers(clearFlags, nullptr);
}

void ClearWin3DBuffersToColor(unsigned char const* rgba)
{
    // FUN_00564f90. Each byte times the double 1/255, rounded to float.
    double const scale = 1.0 / 255.0;
    Win3DSetPipelineClearColor((float)(rgba[0] * scale), (float)(rgba[1] * scale),
                               (float)(rgba[2] * scale), (float)(rgba[3] * scale));
    ClearWin3DBuffers(WIN3D_CLEAR_COLOUR | WIN3D_CLEAR_DEPTH);
}

void Win3DApplyCamera(ICamera* camera)
{
    // FUN_00422950. No null checks: retail dereferences the camera and the pipeline
    // unconditionally. SetWorld gets the camera's own view pointer.
    float const zFar = camera->GetZFar();
    float const zNear = camera->GetZNear();
    float const aspect = camera->GetAspect();
    float const fovY = camera->GetFovYDeg();
    Win3DSetPerspective(fovY, aspect, zNear, zFar);

    const Transform* const view12 = camera->GetViewTransform();
    g_Win3DModelview = *view12;

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int viewspace = 1;                           // the out value is seeded with 1
    pipe->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &viewspace);
    if (viewspace != 0)
    {
        pipe->SetModelview(&g_Win3DModelview);
        return;
    }

    float identity[12] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f,
                          0.0f, 0.0f, 0.0f};
    pipe->SetView(reinterpret_cast<const Transform*>(identity));
    pipe->SetWorld(view12);
}
