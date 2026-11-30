// DllMain and component registration of the renderer module (RenderManager, VMeshLibrary,
// VMeshWire), the plugin factory, the shared globals, and small helpers for file system access,
// matrix math and the pipeline submit that the mesh plugins use.
//
// Retail: RendComp.dll.

#include "RendComp.h"
#include "readfile.h"
#include "render/shading.h"
#include "x86math.h"
#include "common_misc.h" // ICamera::GetViewTransform (+0x40), read by PipelineApplySubmit

#include <cstdio>
#include <cstring>
#include <new>

#pragma comment(lib, "dacom.lib")

IRenderPipeline* G_Pipeline = nullptr;
IRPDraw* G_Draw = nullptr;
IRPIndexBuffer* G_IndexBuffer = nullptr;
IRPVertexBuffer* G_VertexBuffer = nullptr;
IVertexBufferManager* G_VbManager = nullptr;
IMaterialLibrary* G_MaterialLibrary = nullptr;
IEngine* G_Engine = nullptr;

// The per-caller 3DMathEngine caches (RendComp.h, MathEngineCached).
I3DMathEngine* G_MathTriMeshDraw = nullptr; // DAT_06c37cc0
I3DMathEngine* G_MathSphere = nullptr;      // DAT_06c37cc8
I3DMathEngine* G_MathVMesh = nullptr;       // DAT_06c37d44
I3DMathEngine* G_MathRenderMgr = nullptr;   // DAT_06c37d48

// Retail calls through the FDUMP import with no null check.
void RendCompFdumpAt(int Flags, const char* File, int Line, const char* Message)
{
    const char* Format = G_FdumpFmtNotice;
    if (Flags == kFdumpError)
        Format = G_FdumpFmtError;
    else if (Flags == kFdumpWarning)
        Format = G_FdumpFmtWarning;
    FDUMP(Flags, Format, File, Line, Message);
}

// FUN_06c24980 (thiscall on the desc).
FFileSystemDesc* FFileSystemDesc::Init(const char* Path, const char* ComponentName)
{
    std::memset(this, 0, sizeof(FFileSystemDesc));
    this->ComponentName = ComponentName;
    Access = GENERIC_READ;
    ShareMode = FILE_SHARE_READ;
    Creation = OPEN_EXISTING;
    Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    this->Path = Path;
    Size = 0x34;
    FindHandle = 0xFFFFFFFF;
    return this;
}

void ReleaseIf(IDAComponent* Object)
{
    if (Object != nullptr)
        Object->Release();
}

// FUN_06c34e60: DACOM_Acquire's result is dereferenced unchecked and the CreateInstance result
// is ignored. Retail's out slot is uninitialised stack; the port's starts at nullptr.
I3DMathEngine* AcquireMathEngine()
{
    ICOManager* Manager = DACOM_Acquire();
    FMathDesc Desc;
    Desc.Size = 0xC;
    Desc.InterfaceName = "3DMathEngine";
    Desc.Implementation = nullptr;
    void* Math = nullptr;
    Manager->CreateInstance(reinterpret_cast<AGGDESC*>(&Desc), &Math);
    return static_cast<I3DMathEngine*>(Math);
}

void PipelineApplySubmit(ICamera* Camera, InstanceIndex Inst, const void* ExtraXform,
                         const Transform** OutCameraView, const Transform** OutWorld)
{
    const Transform* CameraView = (Camera->GetViewTransform());
    const Transform* World =
        static_cast<const Transform*>(G_Engine->GetInstanceTransform(Inst));
    *OutCameraView = CameraView;
    *OutWorld = World;
    int State = 1;
    G_Pipeline->GetPipelineState(Render::PipelineStateViewspaceLights, &State);

    const Transform* Extra = static_cast<const Transform*>(ExtraXform);
    if (State != 0)
    {
        Transform Modelview;
        if (Extra != nullptr)
        {
            Transform ExtraWorld;
            MathEngineCached(G_MathTriMeshDraw)->MulTransform(ExtraWorld, *Extra, *World);
            MathEngineCached(G_MathTriMeshDraw)->MulTransform(Modelview, *CameraView, ExtraWorld);
        }
        else
        {
            MathEngineCached(G_MathTriMeshDraw)->MulTransform(Modelview, *CameraView, *World);
        }
        G_Pipeline->SetModelview(&Modelview);
        return;
    }

    if (Extra != nullptr)
    {
        Transform Unused;
        MathEngineCached(G_MathTriMeshDraw)->MulTransform(Unused, *Extra, *World);
    }
    G_Pipeline->SetWorld(World);
}

// FUN_06c33090 (thiscall on Src). Only caller: IRenderer slot 7.
void VectorNegate3(const Vector* Src, Vector* Dest)
{
    Dest->x = -Src->x;
    Dest->y = -Src->y;
    Dest->z = -Src->z;
}

// FUN_06c330b0 (thiscall on Src).
Matrix* TransposeXform3x3(const Transform* Src, Matrix* Dest)
{
    Dest->E[0][0] = Src->Rotation.E[0][0];
    Dest->E[0][1] = Src->Rotation.E[1][0];
    Dest->E[0][2] = Src->Rotation.E[2][0];
    Dest->E[1][0] = Src->Rotation.E[0][1];
    Dest->E[1][1] = Src->Rotation.E[1][1];
    Dest->E[1][2] = Src->Rotation.E[2][1];
    Dest->E[2][0] = Src->Rotation.E[0][2];
    Dest->E[2][1] = Src->Rotation.E[1][2];
    Dest->E[2][2] = Src->Rotation.E[2][2];
    return Dest;
}

// FUN_06c33100: math engine DAT_06c37d48, TransposeTransform into a local. No fallback.
Vector* TransformPoint3(Vector* Dest, const Transform* Xform, const Vector* Point)
{
    Vector Local;
    MathEngineCached(G_MathRenderMgr)->TransposeTransform(Local, Xform->Rotation, *Point);
    Dest->x = Local.x;
    Dest->y = Local.y;
    Dest->z = Local.z;
    return Dest;
}

GENRESULT DACOM_API PluginFactoryCreate(FDacomFactory* This, AGGDESC* Desc, void** Out)
{
    FRenderPluginDesc* Extended = reinterpret_cast<FRenderPluginDesc*>(Desc);
    if (Extended->Size != 0x10 || std::strcmp(Extended->Name, This->Name) != 0)
    {
        *Out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    if (std::strcmp(This->Name, G_NameTriMesh) == 0)
        return Extended->CreateTriMesh(Out);
    return CreateSphereMeshPlugin(Extended, Out);
}

// LAB_06c221d0 (slot 0 of every RendComp factory vtable): a 0x17-byte compare against
// "1.11_IComponentFactory" (NUL included, so an exact match).
GENRESULT DACOM_API FDacomFactory::QueryInterface(const char* Iid, void** Out)
{
    *Out = nullptr;
    if (std::strcmp(Iid, Iids::ComponentFactory) != 0)
        return GR_INTERFACE_UNSUPPORTED;
    *Out = static_cast<IComponentFactory*>(this);
    AddRef();
    return GR_OK;
}

// LAB_06c306b0.
unsigned long DACOM_API FDacomFactory::AddRef()
{
    RefCount += 1;
    return RefCount;
}

// FUN_06c2a3a0: at zero the count is pinned at 1 before operator delete (FUN_06c34ea0).
unsigned long DACOM_API FDacomFactory::Release()
{
    if (RefCount > 0)
        RefCount -= 1;
    if (RefCount != 0)
        return RefCount;
    RefCount = 1;
    delete this;
    return 0;
}

// Slot 3: the factory's own CreateInstance -- RenderManagerFactoryCreate,
// VMeshLibraryFactoryCreate, VMeshWireFactoryCreate, VMeshPluginFactoryCreate
// (PTR_LAB_06c36414, FUN_06c2dae0) or PluginFactoryCreate, chosen by the registrar below.
GENRESULT DACOM_API FDacomFactory::CreateInstance(AGGDESC* Desc, void** Out)
{
    return Create(this, Desc, Out);
}

namespace
{
    void RegisterFactoryUnchecked(FDacomFactoryCreateFn Create, const char* Name, const char* Iid)
    {
        FDacomFactory* Factory = new (std::nothrow) FDacomFactory(Create);
        if (Factory == nullptr)
            return;
        Factory->RefCount = 1;
        Factory->Name = Name != nullptr ? Name : Iid;
        ICOManager* Manager = DACOM_Acquire();
        Manager->RegisterComponent(Factory, Name,
                                   (void*)G_RegisterPriority);
        Factory->Release();
    }

    FDacomFactory* RegisterFactoryChecked(FDacomFactoryCreateFn Create, const char* Name,
                                          const char* Iid)
    {
        FDacomFactory* Factory = new FDacomFactory(Create);
        Factory->RefCount = 1;
        Factory->Name = Name != nullptr ? Name : Iid;
        ICOManager* Manager = DACOM_Acquire();
        if (Manager != nullptr)
            Manager->RegisterComponent(Factory, Name,
                                       (void*)G_RegisterPriority);
        return Factory;
    }

    // FUN_06c2ecf0.
    void RegisterVMeshLibrary()
    {
        RegisterFactoryUnchecked(&VMeshLibraryFactoryCreate, G_NameVMeshLibrary, Iids::VMeshLibrary);
    }

    // FUN_06c2f490.
    void RegisterVMeshWire()
    {
        RegisterFactoryUnchecked(&VMeshWireFactoryCreate, G_NameVMeshWire, nullptr);
    }

    // FUN_06c21a90.
    void RegisterTriMesh()
    {
        FDacomFactory* Factory =
            RegisterFactoryChecked(&PluginFactoryCreate, G_NameTriMesh, Iids::RenderComponent);
        Factory->Release();
    }

    // FUN_06c2a000.
    void RegisterSphereMesh()
    {
        FDacomFactory* Factory =
            RegisterFactoryChecked(&PluginFactoryCreate, G_NameSphereMesh, Iids::RenderComponent);
        Factory->Release();
    }

    // FUN_06c2dae0: registers VMesh, then VMeshLibrary and VMeshWire, and only then releases
    // its own factory.
    void RegisterVMesh()
    {
        FDacomFactory* Factory =
            RegisterFactoryChecked(&VMeshPluginFactoryCreate, G_NameVMesh, Iids::RenderComponent);
        RegisterVMeshLibrary();
        RegisterVMeshWire();
        Factory->Release();
    }
}

BOOL APIENTRY DllMain(HMODULE Module, DWORD Reason, LPVOID /*Reserved*/)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        // FUN_06c34080: RenderManager inline, then FUN_06c21a90, FUN_06c2a000,
        // FUN_06c2dae0 (which chains FUN_06c2ecf0 and FUN_06c2f490).
        DisableThreadLibraryCalls(Module);
        RegisterFactoryUnchecked(&RenderManagerFactoryCreate, G_NameRenderManager, Iids::Renderer2);
        RegisterTriMesh();
        RegisterSphereMesh();
        RegisterVMesh();
    }
    return TRUE;
}
