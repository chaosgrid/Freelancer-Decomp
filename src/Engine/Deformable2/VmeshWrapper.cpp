// Shared helpers of the deformable module: file-system enumeration wrappers, the 3DMathEngine
// accessor, and CVmeshWrapper, which lets a VMesh part serve as a deformable mesh.
//
// Retail: Deformable2.dll.

#include "Deformable2Internal.h"
#include "Render/Slots.h"
#include "EyeMaterial.h"
#include "Render/ICamera.h"
#include "Port/MsvcrtCompat.h"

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

// Helpers local to this file.
namespace
{
    CI3DMathEngine* g_MathEngine = nullptr;
} // namespace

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

// Retail: 0x065fdc60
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

// Retail: 0x065fdcc0
CVmeshWrapper::CVmeshWrapper(const char* name, ArchetypeIndex handle, IVMeshPart* part)
    : CDeformMesh(name)
    , m_EngineHandle(handle)
    , m_VMeshPart(part)
{
    if (part != nullptr)
        part->AddRef();
}

// The original keeps one lazily filled math engine cache per call site; here all share one.
CI3DMathEngine* AcquireMathEngine()
{
    if (g_MathEngine != nullptr)
        return g_MathEngine;
    g_MathEngine = Create3DMathEngine();
    return g_MathEngine;
}

// Saves one render state on construction and puts it back on destruction: CVmeshWrapper::Draw
// keeps three of them and restores them in reverse order on return.
struct SavedRenderState
{
    IRenderPipeline* Pipeline;
    D3DRENDERSTATETYPE State;
    int Old;

    SavedRenderState(IRenderPipeline* inPipeline, D3DRENDERSTATETYPE inState)
        : Pipeline(inPipeline)
        , State(inState)
        , Old(0)
    {
        Pipeline->GetRenderState(State, &Old);
    }
    ~SavedRenderState()
    {
        Pipeline->SetRenderState(State, Old);
    }
    SavedRenderState(const SavedRenderState&) = delete;
    SavedRenderState& operator=(const SavedRenderState&) = delete;
};

// Variables local to this file.
namespace
{
    // 1 and never written; only CVmeshWrapper::Draw reads it. It gates the bone palette and feeds
    // D3DRS_SOFTWAREVERTEXPROCESSING / D3DRS_INDEXEDVERTEXBLENDENABLE and, as D3DVBF_3WEIGHTS or
    // D3DVBF_DISABLE, D3DRS_VERTEXBLEND.
    unsigned long g_VmeshPaletteSkinning = 1;
} // namespace

// Retail: 0x065fdd10
unsigned char CVmeshWrapper::Draw(ICamera* camera, DeformPart* part)
{
    FLODHolder* const holder = part->LOD;
    const Transform* const view = camera->GetViewTransform();
    int haveView = 1;
    g_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &haveView);
    if (m_VMeshPart == nullptr)
        return 1;
    if (g_VmeshPaletteSkinning != 0 && holder->GetBindCursor() > 0)
    {
        int worldIndex = 1;
        do
        {
            CBoneRuntime* const bone = &holder->GetBoneSlots()[worldIndex - 1];
            if (haveView != 0)
            {
                Transform composed;
                AcquireMathEngine()->MulTransform(composed,
                                                  *view,
                                                  bone->WorldMatrix);
                Transform copy = composed;
                g_Pipeline->SetWorldN(worldIndex, &copy);
            }
            else
                g_Pipeline->SetWorldN(worldIndex, &bone->WorldMatrix);
            worldIndex += 1;
        } while (worldIndex - 1 < holder->GetBindCursor());
    }

    SavedRenderState softwareVertexProcessing(g_Pipeline, D3DRS_SOFTWAREVERTEXPROCESSING);
    g_Pipeline->SetRenderState(D3DRS_SOFTWAREVERTEXPROCESSING, (int)g_VmeshPaletteSkinning);
    SavedRenderState indexedVertexBlend(g_Pipeline, D3DRS_INDEXEDVERTEXBLENDENABLE);
    g_Pipeline->SetRenderState(D3DRS_INDEXEDVERTEXBLENDENABLE, (int)g_VmeshPaletteSkinning);
    SavedRenderState vertexBlend(g_Pipeline, D3DRS_VERTEXBLEND);
    g_Pipeline->SetRenderState(D3DRS_VERTEXBLEND,
                              g_VmeshPaletteSkinning != 0 ? D3DVBF_3WEIGHTS : D3DVBF_DISABLE);
    m_VMeshPart->Draw(camera, holder->GetBoneSlots()[0].Instance, 0, nullptr, nullptr);
    return 1;
}
