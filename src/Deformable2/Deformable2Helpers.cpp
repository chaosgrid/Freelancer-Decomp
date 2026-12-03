// Shared helpers of the deformable module: file-system enumeration wrappers, the 3DMathEngine
// accessor, and CVmeshWrapper, which lets a VMesh part serve as a deformable mesh.
//
// Retail: Deformable2.dll.

#include "Deformable2Internal.h"
#include "Render/Slots.h"
#include "EyeMaterial.h"     // RegisterEyeMaterialFactory (FUN_065fdfd0)
#include "Render/ICamera.h"   // ICamera (GetViewTransform +0x40, ClassifySphere +0x3C)
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include <cstddef>
#include <cstdarg>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <vector>

static CI3DMathEngine* g_MathEngine = nullptr; // DAT_066033a8 FUN_06600de0
static const int PART_DESC_STRIDE = 0x18;
static const int MAX_LOD_COUNT = 8;

// Enumerate FileSystem children using the published ReadFile contract.
int FsFindFirst(IFileSystem* fs, const char* pattern, WIN32_FIND_DATAA* findData)
{
    return fs->FindFirst(pattern,
                      findData);
}

int FsFindNext(IFileSystem* fs, int finder, WIN32_FIND_DATAA* findData)
{
    return fs->FindNext((unsigned long)finder, findData);
}

void FsFindClose(IFileSystem* fs, int finder)
{
    fs->FindClose((unsigned long)finder);
}

// FUN_065fdc60 (via FUN_065fdca0, vtable slot 6).
CVmeshWrapper::~CVmeshWrapper()
{
    if (m_EngineHandle != INVALID_ARCHETYPE_INDEX)
        g_Engine->ReleaseHandle(m_EngineHandle);
    if (m_VMeshPart != nullptr)
    {
        m_VMeshPart->Release();
        m_VMeshPart = nullptr;
    }
}

// FUN_065fdcc0; vtable PTR_LAB_066013dc.
CVmeshWrapper::CVmeshWrapper(const char* name, ArchetypeIndex handle, IVMeshPart* part)
    : CDeformMesh(name)
    , m_EngineHandle(handle)
    , m_VMeshPart(part)
{
    if (part != nullptr)
        part->AddRef();
}

// FUN_06600de0: CreateInstance "3DMathEngine" (the decompiler's ICOManager return type is wrong).
// Retail keeps one lazily-filled cache per call site (DAT_06603170, DAT_066031a4, ...); the port
// shares one.
CI3DMathEngine* AcquireMathEngine()
{
    if (g_MathEngine != nullptr)
        return g_MathEngine;
    ICOManager* manager = DACOM_Acquire();
    IkMathDesc desc;
    desc.size = 0xC;
    desc.name = g_Name3DMathEngine;
    desc.extra = nullptr;
    void* instance = nullptr;
    manager->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), &instance);
    g_MathEngine = static_cast<CI3DMathEngine*>(instance);
    return g_MathEngine;
}

// Saves one render state on construction and puts it back on destruction: LAB_065fdd10 keeps
// three {pipeline, state, old value} triples and restores them in reverse order on return.
struct SavedRenderState
{
    IRenderPipeline* pipeline;
    D3DRENDERSTATETYPE state;
    int old;

    SavedRenderState(IRenderPipeline* inPipeline, D3DRENDERSTATETYPE inState)
        : pipeline(inPipeline)
        , state(inState)
        , old(0)
    {
        pipeline->GetRenderState(state, &old);
    }
    ~SavedRenderState()
    {
        pipeline->SetRenderState(state, old);
    }
    SavedRenderState(const SavedRenderState&) = delete;
    SavedRenderState& operator=(const SavedRenderState&) = delete;
};

// DAT_06602a60: 1 in .data and never written (four reads, all in LAB_065fdd10). It gates the
// bone palette and feeds D3DRS_SOFTWAREVERTEXPROCESSING / D3DRS_INDEXEDVERTEXBLENDENABLE and,
// as 3 or 0, D3DRS_VERTEXBLEND.
static unsigned long g_VmeshPaletteSkinning = 1;

// LAB_065fdd10, the VMesh wrapper's slot 5 (Camera, Part).
unsigned char CVmeshWrapper::Draw(ICamera* camera, DeformPart* part)
{
    FLODHolder* const holder = part->m_LOD;
    const Transform* const view = camera->GetViewTransform();
    int haveView = 1;
    g_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &haveView);
    if (m_VMeshPart == nullptr)
        return 1;
    if (g_VmeshPaletteSkinning != 0 && holder->m_BindCursor > 0)
    {
        int worldIndex = 1;
        do
        {
            CBoneRuntime* const bone = &holder->m_BoneSlots[worldIndex - 1];
            if (haveView != 0)
            {
                Transform composed;
                AcquireMathEngine()->MulTransform(composed,
                                                  *view,
                                                  bone->m_WorldMatrix); // +0x1C
                Transform copy = composed; // FUN_065fdf80, a 0x30-byte copy
                g_Pipeline->SetWorldN(worldIndex, &copy);
            }
            else
                g_Pipeline->SetWorldN(worldIndex, &bone->m_WorldMatrix);
            worldIndex += 1;
        } while (worldIndex - 1 < holder->m_BindCursor);
    }

    SavedRenderState softwareVertexProcessing(g_Pipeline, D3DRS_SOFTWAREVERTEXPROCESSING);
    g_Pipeline->SetRenderState(D3DRS_SOFTWAREVERTEXPROCESSING, (int)g_VmeshPaletteSkinning);
    SavedRenderState indexedVertexBlend(g_Pipeline, D3DRS_INDEXEDVERTEXBLENDENABLE);
    g_Pipeline->SetRenderState(D3DRS_INDEXEDVERTEXBLENDENABLE, (int)g_VmeshPaletteSkinning);
    SavedRenderState vertexBlend(g_Pipeline, D3DRS_VERTEXBLEND);
    g_Pipeline->SetRenderState(D3DRS_VERTEXBLEND,
                              g_VmeshPaletteSkinning != 0 ? D3DVBF_3WEIGHTS : D3DVBF_DISABLE);
    m_VMeshPart->Draw(camera, holder->m_BoneSlots[0].m_Instance, 0, nullptr, nullptr);
    return 1;
}
