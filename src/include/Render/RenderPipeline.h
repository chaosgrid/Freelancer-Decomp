// Slot numbers of the render pipeline, engine, renderer and batched-material interfaces, and
// thin call wrappers over IRenderPipeline.
//
// Retail: rp8.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"

static const int PIPELINE_SET_TEXTURE_STAGE_TRANSFORM = 64;
static const int ENGINE_GET_INSTANCE_TRANSFORM = 40;
// IEngine::GetInstanceRelative (GetInstanceParent is slot 53).
static const int ENGINE_GET_INSTANCE_RELATIVE = 49;
static const int RENDERER_GET_EXTENTS = 4;

// IBatchedMaterial::Teardown. The shadow material's Teardown calls it on the queried
// IBatchedMaterial; the backdrop and cloak materials call Bind.
static const int BATCHED_SLOT7 = 7;
static const int BATCHED_SLOT8 = 8;

// Ordinary virtual calls on IRenderPipeline.
inline Genresult PipelineQueryDeviceAbility(IRenderPipeline* pipeline, unsigned long index,
                                            unsigned long* out)
{
    return pipeline->QueryDeviceAbility((unsigned int)index, out);
}

inline Genresult PipelineSetModelview(IRenderPipeline* pipeline, const Transform* modelview)
{
    return pipeline->SetModelview(modelview);
}

inline Genresult PipelineDrawPrimitiveVB(IRenderPipeline* pipeline, unsigned long prim, void* vb,
                                          unsigned long startVertex, unsigned long count,
                                          void* unused)
{
    return pipeline->DrawPrimitiveVB(prim, vb, (unsigned int)startVertex,
                                     (unsigned int)count, unused);
}

inline Genresult PipelineSetPerspective(IRenderPipeline* pipeline, float fovDeg, float aspect,
                                         float nearPlane, float farPlane)
{
    return pipeline->SetPerspective(fovDeg, aspect, nearPlane, farPlane);
}

inline Genresult PipelineSetRenderState(IRenderPipeline* pipeline, D3DRENDERSTATETYPE state,
                                         unsigned long value)
{
    return pipeline->SetRenderState(state, (int)value);
}

// GetRenderState takes an int*: the original passes the caller's out pointer straight through,
// here the value goes through a local int.
inline Genresult PipelineGetRenderState(IRenderPipeline* pipeline, D3DRENDERSTATETYPE state,
                                         unsigned long* out)
{
    int value = 0;
    const Genresult result = pipeline->GetRenderState(state, &value);
    *out = (unsigned long)value;
    return result;
}

// No null test, as in the original: callers own the pipeline's validity.
inline Genresult PipelineSetTextureStageState(IRenderPipeline* pipeline, unsigned long stage,
                                               unsigned long type, unsigned long value)
{
    return pipeline->SetTextureStageState((int)stage, (int)type,
                                         (int)value);
}

inline Genresult PipelineGetTextureStageState(IRenderPipeline* pipeline, unsigned long stage,
                                               unsigned long type, unsigned long* out)
{
    int value = 0;
    const Genresult result =
        pipeline->GetTextureStageState((int)stage, (int)type, &value);
    *out = (unsigned long)value;
    return result;
}

inline Genresult PipelineSetTextureStageTexture(IRenderPipeline* pipeline, unsigned long stage,
                                                 unsigned long handle)
{
    return pipeline->SetTextureStageTexture((int)stage,
                                           reinterpret_cast<void*>(handle));
}

// The second argument is the 4x4 UV matrix, which the flmaterials callers fill from the
// material animation just before.
inline Genresult PipelineSetTextureStageTransform(IRenderPipeline* pipeline, unsigned long stage,
                                                   const float* matrix16)
{
    return pipeline->SetTextureStageTransform((int)stage, matrix16);
}

inline Genresult PipelineVerifyState(IRenderPipeline* pipeline)
{
    return pipeline->VerifyState();
}

// Render-state and texture-stage-state tables: the first dword is the first state or type,
// then pairs of value and next state or type; a next of 0 ends the table. The original inlines
// this loop at every site; as there, neither the pipeline nor the table pointer is tested, and
// the tables are constants.
inline void PipelineApplyRsTable(IRenderPipeline* pipeline, const unsigned long* table)
{
    unsigned long state = table[0];
    const unsigned long* cursor = table;
    while (state != 0)
    {
        PipelineSetRenderState(pipeline, (D3DRENDERSTATETYPE)state, cursor[1]);
        state = cursor[2];
        cursor += 2;
    }
}

inline void PipelineApplyTssTable(IRenderPipeline* pipeline, unsigned long stage,
                                  const unsigned long* table)
{
    unsigned long type = table[0];
    const unsigned long* cursor = table;
    while (type != 0)
    {
        PipelineSetTextureStageState(pipeline, stage, type, cursor[1]);
        type = cursor[2];
        cursor += 2;
    }
}
