// DllMain and the registration of the renderer module's six component factories, the factory
// slots they share, the shared globals, and small helpers for file system access, matrix math
// and the pipeline submit that the mesh plugins use.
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

IRenderPipeline* g_Pipeline = nullptr;
IRPDraw* g_Draw = nullptr;
IRPIndexBuffer* g_IndexBuffer = nullptr;
IRPVertexBuffer* g_VertexBuffer = nullptr;
IVertexBufferManager* g_VBManager = nullptr;
IMaterialLibrary* g_MaterialLibrary = nullptr;
IEngine* g_Engine = nullptr;

// The per-caller 3DMathEngine caches (RendComp.h, MathEngineCached).
CI3DMathEngine* g_MathTriMeshDraw = nullptr; // DAT_06c37cc0
CI3DMathEngine* g_MathSphere = nullptr;      // DAT_06c37cc8
CI3DMathEngine* g_MathVMesh = nullptr;       // DAT_06c37d44
CI3DMathEngine* g_MathRenderMgr = nullptr;   // DAT_06c37d48

// Retail calls through the FDUMP import with no null check.
void RendCompFdumpAt(int flags, const char* file, int line, const char* message)
{
    const char* format = g_FdumpFmtNotice;
    if (flags == FDUMP_ERROR)
        format = g_FdumpFmtError;
    else if (flags == FDUMP_WARNING)
        format = g_FdumpFmtWarning;
    g_Fdump(flags, format, file, line, message);
}

// FUN_06c24980 (thiscall on the desc).
FileSystemDesc* FileSystemDesc::Init(const char* path, const char* componentName)
{
    std::memset(this, 0, sizeof(FileSystemDesc));
    this->m_ComponentName = componentName;
    m_Access = GENERIC_READ;
    m_ShareMode = FILE_SHARE_READ;
    m_Creation = OPEN_EXISTING;
    m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    this->m_Path = path;
    m_Size = 0x34;
    m_FindHandle = 0xFFFFFFFF;
    return this;
}

void ReleaseIf(IDAComponent* object)
{
    if (object != nullptr)
        object->Release();
}

// FUN_06c34e60: DACOM_Acquire's result is dereferenced unchecked and the CreateInstance result
// is ignored. Retail's out slot is uninitialised stack; the port's starts at nullptr.
CI3DMathEngine* AcquireMathEngine()
{
    ICOManager* manager = DACOM_Acquire();
    MathDesc desc;
    desc.size = 0xC;
    desc.interfaceName = "3DMathEngine";
    desc.implementation = nullptr;
    void* math = nullptr;
    manager->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), &math);
    return static_cast<CI3DMathEngine*>(math);
}

void PipelineApplySubmit(ICamera* camera, InstanceIndex inst, const void* extraXform,
                         const Transform** outCameraView, const Transform** outWorld)
{
    const Transform* cameraView = (camera->GetViewTransform());
    const Transform* world =
        static_cast<const Transform*>(g_Engine->GetInstanceTransform(inst));
    *outCameraView = cameraView;
    *outWorld = world;
    int state = 1;
    g_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &state);

    const Transform* extra = static_cast<const Transform*>(extraXform);
    if (state != 0)
    {
        Transform modelview;
        if (extra != nullptr)
        {
            Transform extraWorld;
            MathEngineCached(g_MathTriMeshDraw)->MulTransform(extraWorld, *extra, *world);
            MathEngineCached(g_MathTriMeshDraw)->MulTransform(modelview, *cameraView, extraWorld);
        }
        else
        {
            MathEngineCached(g_MathTriMeshDraw)->MulTransform(modelview, *cameraView, *world);
        }
        g_Pipeline->SetModelview(&modelview);
        return;
    }

    if (extra != nullptr)
    {
        Transform unused;
        MathEngineCached(g_MathTriMeshDraw)->MulTransform(unused, *extra, *world);
    }
    g_Pipeline->SetWorld(world);
}

// FUN_06c33090 (thiscall on Src). Only caller: IRenderer slot 7.
void VectorNegate3(const Vector* src, Vector* dest)
{
    dest->x = -src->x;
    dest->y = -src->y;
    dest->z = -src->z;
}

// FUN_06c330b0 (thiscall on Src).
Matrix* TransposeXform3X3(const Transform* src, Matrix* dest)
{
    dest->e[0][0] = src->rotation.e[0][0];
    dest->e[0][1] = src->rotation.e[1][0];
    dest->e[0][2] = src->rotation.e[2][0];
    dest->e[1][0] = src->rotation.e[0][1];
    dest->e[1][1] = src->rotation.e[1][1];
    dest->e[1][2] = src->rotation.e[2][1];
    dest->e[2][0] = src->rotation.e[0][2];
    dest->e[2][1] = src->rotation.e[1][2];
    dest->e[2][2] = src->rotation.e[2][2];
    return dest;
}

// FUN_06c33100: math engine DAT_06c37d48, TransposeTransform into a local. No fallback.
Vector* TransformPoint3(Vector* dest, const Transform* xform, const Vector* point)
{
    Vector local;
    MathEngineCached(g_MathRenderMgr)->TransposeTransform(local, xform->rotation, *point);
    *dest = local;
    return dest;
}

// LAB_06c221d0 (slot 0 of every RendComp factory vtable): a 0x17-byte compare against
// "1.11_IComponentFactory" (NUL included, so an exact match).
Genresult DACOM_API CDacomFactory::QueryInterface(const char* iid, void** out)
{
    *out = nullptr;
    if (std::strcmp(iid, Iids::g_ComponentFactory) != 0)
        return GR_INTERFACE_UNSUPPORTED;
    *out = static_cast<IComponentFactory*>(this);
    AddRef();
    return GR_OK;
}

// LAB_06c306b0.
unsigned long DACOM_API CDacomFactory::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// FUN_06c2a3a0: at zero the count is pinned at 1 before operator delete (FUN_06c34ea0). The
// factories have no destructor; every derived factory is the 0xC base.
unsigned long DACOM_API CDacomFactory::Release()
{
    if (m_RefCount > 0)
        m_RefCount -= 1;
    if (m_RefCount != 0)
        return m_RefCount;
    m_RefCount = 1;
    operator delete(this);
    return 0;
}

namespace
{
    template <typename FactoryType>
    void RegisterFactoryUnchecked(const char* name, const char* iid)
    {
        FactoryType* factory = new (std::nothrow) FactoryType();
        if (factory == nullptr)
            return;
        factory->m_RefCount = 1;
        factory->m_Name = name != nullptr ? name : iid;
        ICOManager* manager = DACOM_Acquire();
        manager->RegisterComponent(factory, name,
                                   (void*)REGISTER_PRIORITY);
        factory->Release();
    }

    template <typename FactoryType>
    FactoryType* RegisterFactoryChecked(const char* name, const char* iid)
    {
        FactoryType* factory = new FactoryType();
        factory->m_RefCount = 1;
        factory->m_Name = name != nullptr ? name : iid;
        ICOManager* manager = DACOM_Acquire();
        if (manager != nullptr)
            manager->RegisterComponent(factory, name,
                                       (void*)REGISTER_PRIORITY);
        return factory;
    }

    // FUN_06c2ecf0.
    void RegisterVMeshLibrary()
    {
        RegisterFactoryUnchecked<CVMeshLibraryFactory>(g_NameVMeshLibrary, Iids::g_VMeshLibrary);
    }

    // FUN_06c2f490.
    void RegisterVMeshWire()
    {
        RegisterFactoryUnchecked<CVMeshWireFactory>(g_NameVMeshWire, nullptr);
    }

    // FUN_06c21a90.
    void RegisterTriMesh()
    {
        CTriMeshFactory* factory =
            RegisterFactoryChecked<CTriMeshFactory>(g_NameTriMesh, Iids::g_RenderComponent);
        factory->Release();
    }

    // FUN_06c2a000.
    void RegisterSphereMesh()
    {
        CSphereMeshFactory* factory =
            RegisterFactoryChecked<CSphereMeshFactory>(g_NameSphereMesh, Iids::g_RenderComponent);
        factory->Release();
    }

    // FUN_06c2dae0: registers VMesh, then g_VMeshLibrary and g_VMeshWire, and only then releases
    // its own factory.
    void RegisterVMesh()
    {
        CVMeshPluginFactory* factory =
            RegisterFactoryChecked<CVMeshPluginFactory>(g_NameVMesh, Iids::g_RenderComponent);
        RegisterVMeshLibrary();
        RegisterVMeshWire();
        factory->Release();
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;

    // FUN_06c34080: g_RenderManager inline, then FUN_06c21a90, FUN_06c2a000,
    // FUN_06c2dae0 (which chains FUN_06c2ecf0 and FUN_06c2f490).
    DisableThreadLibraryCalls(module);
    RegisterFactoryUnchecked<CRenderManagerFactory>(g_NameRenderManager, Iids::g_Renderer2);
    RegisterTriMesh();
    RegisterSphereMesh();
    RegisterVMesh();
    return TRUE;
}
