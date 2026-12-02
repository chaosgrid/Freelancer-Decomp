// Pipeline and library slot numbers of the renderer and the calls through the live vtable, named
// for the slots that have evidence.
//
// Call through the live vtable; do not invent C++ method names for unnamed slots. See
// docs/re/render.md and docs/re/shading.md.
//
// Retail: rp8.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"

// Pipeline / library slot numbers from docs/re/render.md and docs/re/shading.md.
// Call through the live vtable. Do not invent C++ method names for unnamed slots.

static const int PIPELINE_QUERY_DEVICE_ABILITY = 8;     // +0x20
static const int PIPELINE_SET_MODELVIEW = 31;          // +0x7C
static const int PIPELINE_SET_PERSPECTIVE = 37;        // +0x94
static const int PIPELINE_SET_MATERIAL = 43;           // +0xAC
static const int PIPELINE_GET_MATERIAL = 44;           // +0xB0
static const int PIPELINE_GET_RENDER_STATE = 61;        // +0xF4
static const int PIPELINE_SET_RENDER_STATE = 60;        // +0xF0
static const int PIPELINE_SET_TEXTURE_STAGE_STATE = 62;  // +0xF8
static const int PIPELINE_GET_TEXTURE_STAGE_STATE = 63;  // +0xFC (EnvMap: unnamed counterpart to
                                                       // SetTextureStageState +0xF8, used by
                                                       // LAB_066F5AF0 to probe which of stage
                                                       // 0/1 already carries TSS type 1 == 1
                                                       // before picking the stage to apply the
                                                       // dynamic envmap TSS pair at)
static const int PIPELINE_SET_TEXTURE_STAGE_TRANSFORM = 64; // +0x100
static const int PIPELINE_SET_TEXTURE_STAGE_TEXTURE = 66;   // +0x108
static const int PIPELINE_VERIFY_STATE = 68;           // +0x110
static const int PIPELINE_DRAW_PRIMITIVE_VB = 71;       // +0x11C
static const int PIPELINE_DRAW_INDEXED_PRIMITIVE_VB = 72; // +0x120
static const int VB_MGR_LOCK_VERTEX_MEMORY = 5;          // +0x14
static const int VB_MGR_UNLOCK_VERTEX_MEMORY = 6;        // +0x18
static const int VB_MGR_FILL_VERTEX_MEMORY = 8;          // +0x20 (IVertexBufferManager's own
                                                       // slot 8, not the pipeline's: takes
                                                       // (VbMgr, DestBase, Fvf, Mesh, Start, Count)
                                                       // and walks the Mesh's vertex arrays into
                                                       // the locked buffer; FlmFillMeshAndDraw)
static const int ENGINE_GET_INSTANCE_TRANSFORM = 40;    // +0xA0
static const int ENGINE_GET_INSTANCE_HANDLE = 25;       // +0x64
static const int ENGINE_RELEASE_HANDLE = 15;           // +0x3C
// IEngine::GetInstanceRelative (GetInstanceParent is slot 53).
static const int ENGINE_GET_INSTANCE_RELATIVE = 49;     // +0xC4 (parent ? inst+0x5C : 0)
static const int ENGINE_GET_ROOT = 55;                 // +0xDC (root via +0x10)
static const int ENGINE_QUERY_INSTANCE = 30;           // +0x78 IEngine->QueryInstance(inst, iid,
                                                       // &out); flmaterials Wire's Slot10 fetches
                                                       // IVMeshWire/IMesh off G_FlmEngineOuter
static const int RENDERER_GET_EXTENTS = 4;             // +0x10

static const int MATERIAL_LIBRARY_FIND_OR_CREATE = 15; // +0x3C
static const int MATERIAL_LIBRARY_SLOT18 = 18;       // +0x48
static const int MATERIAL_LIBRARY_SLOT23 = 23;       // +0x5C
static const int MATERIAL_LIBRARY_SLOT25 = 25;       // +0x64

static const int MAT_ANIM_LIBRARY_SLOT5 = 5; // +0x14

static const int BATCHED_SLOT6 = 6;  // +0x18
static const int BATCHED_SLOT7 = 7;  // +0x1C (Shadow's Slot9, LAB_066fa530, calls it on the
                                      // QI'd IBatchedMaterial; Backdrop/Cloak use slot 6)
static const int BATCHED_SLOT8 = 8;  // +0x20
static const int BATCHED_SLOT17 = 17; // +0x44
static const int BATCHED_SLOT18 = 18; // +0x48

// Ordinary virtual calls on IRenderPipeline; the kPipeline* numbers above are the offset map,
// the arity is IRenderPipeline.h's.
inline Genresult PipelineQueryDeviceAbility(IRenderPipeline* pipeline, unsigned long index,
                                            unsigned long* out)
{
    return pipeline->QueryDeviceAbility((unsigned int)index, out);
}

inline Genresult PipelineSetModelview(IRenderPipeline* pipeline, const float* matrix12)
{
    return pipeline->SetModelview((const Transform*)matrix12);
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

// The int / unsigned long bridge is the port's (the declared slot takes int*); retail passes
// the caller's out pointer straight through.
inline Genresult PipelineGetRenderState(IRenderPipeline* pipeline, D3DRENDERSTATETYPE state,
                                         unsigned long* out)
{
    int value = 0;
    const Genresult result = pipeline->GetRenderState(state, &value);
    *out = (unsigned long)value;
    return result;
}

// No null test: every retail SetTextureStageState site calls [vtable+0xF8] straight through
// the pipeline pointer (Freelancer.exe 0x0050b31c/0x0050b358/0x0050b37a, flmaterials.dll's
// bind paths). Callers own the pipeline's validity, exactly as in retail.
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

// Slot 64's second argument is the 4x4 UV matrix, not a flags dword: flmaterials.dll
// 0x066f9e3e and 0x067001e3 both push the address of a 0x40-byte stack buffer that the
// preceding MatAnim slot 6 call just filled.
inline Genresult PipelineSetTextureStageTransform(IRenderPipeline* pipeline, unsigned long stage,
                                                   const float* matrix16)
{
    return pipeline->SetTextureStageTransform((int)stage, matrix16);
}

inline Genresult PipelineVerifyState(IRenderPipeline* pipeline)
{
    return pipeline->VerifyState();
}

// RS/TSS tables: first dword is the start state/type (not consumed as a value).
// Then [+4]=value, [+8]=next, stride 8, stop when next==0.
// Retail inlines this loop at every site (Freelancer.exe 0x0050b366..0x0050b388) with no test
// of the pipeline or the table pointer; the tables are constants in .rdata.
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
