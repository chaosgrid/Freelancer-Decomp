// Loading of .3db meshes into engine instances for the client: the mesh holder (CMeshHolder),
// the material-cache slots it uses and the compound-instance analysis that fills its floats.
//
// The holder types are declared in MeshHolder.h.
//
// Retail: freelancer.exe, ObjectHandle and the mesh load.

#include "MeshHolder.h"

#include "DALib/DALib.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/Hierarchy.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"
#include "EngBase/EngBase.h"
#include "RendComp/RendComp.h"
#include "Render/RenderPipeline.h"

#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cmath>
#include <vector>
#include <windows.h>

// Helpers local to this file.
namespace
{
    // The CompoundInstanceAnalyze callback of LoadFromPath.
    // Retail: 0x0059ec60
    void __cdecl MeshAnalyzeSetUserData(long instance, void* context)
    {
        DALib::g_Engine->SetInstanceUserData(instance, context);
    }

    // The Win3D model cache. Freed at exit without releasing anything; Win3DModelCacheClear is
    // what releases the entries.
    std::vector<Win3DModelCacheEntry> g_Win3DModelCache;

    // The linear search of LoadFromPath and Win3DModelCachePreload.
    Win3DModelCacheEntry* FindModelCacheEntry(ArchetypeIndex archHandle)
    {
        size_t const count = g_Win3DModelCache.size();
        for (size_t index = 0; index < count; ++index)
        {
            if (g_Win3DModelCache[index].ArchHandle == archHandle)
                return &g_Win3DModelCache[index];
        }
        return nullptr;
    }

    // Append {archHandle, 0, 0}.
    void AppendModelCacheEntry(ArchetypeIndex archHandle)
    {
        Win3DModelCacheEntry entry;
        entry.ArchHandle = archHandle;
        entry.MaterialEntry = nullptr;
        entry.AuxMaterialEntry = nullptr;
        g_Win3DModelCache.push_back(entry);
    }
} // namespace

// Retail: 0x00420d10
CMeshHolder::~CMeshHolder()
{
    // Nothing to do; instance/material ownership is released explicitly.
}

void CClientMeshHolder::AnalyzeBoundInstance()
{
    long const inst = EngineInstance;
    CompoundInstanceAnalyze(inst, MeshAnalyzeSetUserData, m_UserFloats);
}

void CClientMeshHolder::Construct()
{
    // The constructor sequence the original inlines. None of the call sites tests the holder
    // for null.
    EngineInstance = INVALID_INSTANCE_INDEX;
    m_MaterialEntry = nullptr;
    m_AuxMaterialEntry = nullptr;
    m_AnimOrArchIndex = -1;
    m_UserFloats[0] = 1.0f;
    m_UserFloats[1] = 1.0f;
    m_UserFloats[2] = 1.0f;
    m_UserFloats[3] = 1.0f;
    m_UserFloats[4] = 1.0f;
}

// Retail: 0x00420d40
void CMeshHolder::Construct()
{
    // The field stores; the compiler owns the existing object's vptr.
    EngineInstance = INVALID_INSTANCE_INDEX;
    m_MaterialEntry = nullptr;
    m_AuxMaterialEntry = nullptr;
}

// Retail: 0x00420d60
bool CMeshHolder::HasInstance() const
{
    return EngineInstance != INVALID_INSTANCE_INDEX;
}

// Retail: 0x00420f70
void CMeshHolder::Release()
{
    if (EngineInstance != INVALID_INSTANCE_INDEX)
        DALib::g_Engine->DestroyInstance(EngineInstance);
    EngineInstance = INVALID_INSTANCE_INDEX;
    Archetype::ReleaseMaterialEntrySlot(&m_MaterialEntry);
    Archetype::ReleaseMaterialEntrySlot(&m_AuxMaterialEntry);
}

// Retail: 0x0059ef20
CClientMeshHolder::~CClientMeshHolder()
{
    // ReleaseWithAnim's body, then ~CMeshHolder, which does nothing.
    ReleaseWithAnim();
}

// Retail: 0x0059eee0
void CClientMeshHolder::ReleaseWithAnim()
{
    if (m_AnimOrArchIndex != -1)
    {
        DALib::g_Anim->CloseScript(reinterpret_cast<void*>(m_AnimOrArchIndex));
        m_AnimOrArchIndex = -1;
    }
    if (HasInstance())
        Release();
}

// Retail: 0x00420dd0
bool CMeshHolder::Load(char const* path, char const* auxPath)
{
    bool ok = false;

    // The DALib::OpenData-shaped FileSystem desc with no backend name.
    FileSystemDesc desc;
    desc.Init(path, "FileSystem");

    IFileSystem* fsOut = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_DataFileSystem)
            ->CreateInstance(&desc, reinterpret_cast<void**>(&fsOut)) == 0)
    {
        if (path != nullptr)
            m_MaterialEntry = Archetype::ResolveMaterialEntry(path, true, 0xffffffff);
        if (auxPath != nullptr)
            m_AuxMaterialEntry = Archetype::ResolveMaterialEntry(auxPath, true, 0xffffffff);

        long handle = -1;
        ok = Archetype::LoadMesh(fsOut, &handle, nullptr);
        if (ok)
        {
            // As in the original, an instance already bound is destroyed and BOTH cache slots
            // released -- including the two entries resolved just above.
            if (EngineInstance != INVALID_INSTANCE_INDEX)
            {
                DALib::g_Engine->DestroyInstance(EngineInstance);
                EngineInstance = INVALID_INSTANCE_INDEX;
                Archetype::ReleaseMaterialEntrySlot(&m_MaterialEntry);
                Archetype::ReleaseMaterialEntrySlot(&m_AuxMaterialEntry);
            }
            const ArchetypeIndex handlePtr = handle;
            EngineInstance = DALib::g_Engine->CreateInstance(handlePtr, nullptr);
            DALib::g_Engine->ReleaseHandle(handlePtr);
        }
    }

    if (fsOut != nullptr)
        fsOut->Release();
    return ok;
}

// Retail: 0x00420f30
void CMeshHolder::SetMaterials(char const* path, char const* auxPath)
{
    if (path != nullptr)
        m_MaterialEntry = Archetype::ResolveMaterialEntry(path, true, 0xffffffff);
    if (auxPath != nullptr)
        m_AuxMaterialEntry = Archetype::ResolveMaterialEntry(auxPath, true, 0xffffffff);
}

// Retail: 0x00420d70
bool CMeshHolder::BindInstance(ArchetypeIndex archHandle)
{
    // A bound instance takes both material entries with it.
    if (EngineInstance != INVALID_INSTANCE_INDEX)
    {
        DALib::g_Engine->DestroyInstance(EngineInstance);
        EngineInstance = INVALID_INSTANCE_INDEX;
        Archetype::ReleaseMaterialEntrySlot(&m_MaterialEntry);
        Archetype::ReleaseMaterialEntrySlot(&m_AuxMaterialEntry);
    }
    EngineInstance = DALib::g_Engine->CreateInstance(archHandle, nullptr);
    return EngineInstance != INVALID_INSTANCE_INDEX;
}

// Retail: 0x00421030
const Transform* CMeshHolder::GetTransform() const
{
    return DALib::g_Engine->GetInstanceTransform(EngineInstance);
}

// Variables local to this file.
namespace
{
    // GetBoundingSphere's lazily acquired math engine (no other reader).
    CI3DMathEngine* g_MeshHolderMathEngine = nullptr;
} // namespace

// Retail: 0x00421090
float CMeshHolder::GetBoundingSphere(Vector* outCenter) const
{
    float radius = 0.0f;
    DALib::g_Engine->GetInstanceExtent(EngineInstance, 0, &radius, outCenter);
    const Transform* const instanceXform = DALib::g_Engine->GetInstanceTransform(EngineInstance);
    if (g_MeshHolderMathEngine == nullptr)
        g_MeshHolderMathEngine = Acquire3DMathEngine();
    Vector world;
    g_MeshHolderMathEngine->TransformXform(world, *instanceXform,
                                           *outCenter);
    outCenter->x = world.x;
    outCenter->y = world.y;
    outCenter->z = world.z;
    return radius;
}

// Retail: 0x00421050
void CMeshHolder::SetMatrix(const Transform* xform)
{
    DALib::g_Engine->SetInstanceMatrix(EngineInstance, xform);
}

// Retail: 0x00421120
void CMeshHolder::Render(void* camera, unsigned long flags)
{
    DALib::g_Renderer->RenderInstance(camera, EngineInstance, 1.0f, flags, nullptr, nullptr);
}

// Retail: 0x00420fd0
void CMeshHolder::SetPosition(Vector const* position)
{
    DALib::g_Engine->SetInstancePosition(EngineInstance, position);
}

// Retail: 0x00420fb0
const Vector* CMeshHolder::GetPosition() const
{
    return DALib::g_Engine->GetInstancePosition(EngineInstance);
}

// Retail: 0x00420ff0
const Matrix* CMeshHolder::GetOrientation() const
{
    return DALib::g_Engine->GetInstanceOrientation(EngineInstance);
}

// Retail: 0x00421010
void CMeshHolder::SetOrientation(Matrix const* orientation)
{
    DALib::g_Engine->SetInstanceOrientation(EngineInstance, orientation);
}

// Retail: 0x00421070
void CMeshHolder::Update()
{
    DALib::g_Engine->UpdateInstance(EngineInstance, 0, nullptr);
}

// Retail: 0x004a1af0
void CClientMeshHolder::SetColor(unsigned char const* rgba)
{
    // The float 1/255, widened to double. m_UserFloats[3] is not written.
    double const inv255 = static_cast<double>(0.003921568859368563f);
    m_UserFloats[0] = static_cast<float>(static_cast<double>(rgba[0]) * inv255);
    m_UserFloats[1] = static_cast<float>(static_cast<double>(rgba[1]) * inv255);
    m_UserFloats[2] = static_cast<float>(static_cast<double>(rgba[2]) * inv255);
    m_UserFloats[4] = static_cast<float>(static_cast<double>(rgba[3]) * inv255);
}

// Retail: 0x0059ec80
bool CClientMeshHolder::LoadFromPath(char const* relPath, char const* materialPath,
                                     bool registerCache)
{
    NameKey name = {};
    name.Name = relPath;
    name.CRC = DACOM_CRC::GetCRC32(relPath);
    const ArchetypeIndex found = DALib::g_Engine->FindArchetype(&name);
    if (found != INVALID_ARCHETYPE_INDEX)
    {
        // Already loaded: no FileSystem, no material entries.
        if (BindInstance(found))
            AnalyzeBoundInstance();
        DALib::g_Engine->ReleaseHandle(found);
        return HasInstance();
    }

    // The FileSystem is an EH-guarded local released whatever happened.
    FileSystemDesc desc;
    desc.Init(relPath, "FileSystem");
    IFileSystem* fsOut = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_DataFileSystem)
            ->CreateInstance(&desc, reinterpret_cast<void**>(&fsOut)) == 0)
    {
        // The mesh's own material entry and the material library's.
        SetMaterials(relPath, materialPath);

        // Archetype::LoadMesh(fs, &handle, &m_AnimOrArchIndex) on both branches.
        long loadedHandle = -1;
        int* const animIndex = &m_AnimOrArchIndex;
        if (registerCache)
        {
            // A loaded handle is kept in the model cache and NOT released here
            // (Win3DModelCacheClear does that).
            if (Archetype::LoadMesh(fsOut, &loadedHandle, animIndex))
            {
                const ArchetypeIndex loaded = loadedHandle;
                if (FindModelCacheEntry(loaded) == nullptr)
                    AppendModelCacheEntry(loaded);
                if (BindInstance(loaded))
                    AnalyzeBoundInstance();
            }
        }
        else
        {
            if (Archetype::LoadMesh(fsOut, &loadedHandle, animIndex))
            {
                const ArchetypeIndex loaded = loadedHandle;
                if (BindInstance(loaded))
                    AnalyzeBoundInstance();
                DALib::g_Engine->ReleaseHandle(loaded);
            }
        }
    }

    bool const result = HasInstance();
    if (fsOut != nullptr)
        fsOut->Release();
    return result;
}

// Retail: 0x0059e980
bool Win3DModelCachePreload(char const* path, char const* auxPath)
{
    NameKey name = {};
    name.Name = path;
    name.CRC = DACOM_CRC::GetCRC32(path);
    const ArchetypeIndex found = DALib::g_Engine->FindArchetype(&name);
    if (found != INVALID_ARCHETYPE_INDEX)
    {
        // Not cached yet: the FindArchetype handle itself is kept. True either way.
        if (FindModelCacheEntry(found) == nullptr)
        {
            AppendModelCacheEntry(found);
            return true;
        }
        DALib::g_Engine->ReleaseHandle(found);
        return true;
    }

    bool result = false;
    FileSystemDesc desc;
    desc.Init(path, "FileSystem");
    IFileSystem* fsOut = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_DataFileSystem)
            ->CreateInstance(&desc, reinterpret_cast<void**>(&fsOut)) == 0)
    {
        IFileSystem* const filesys = fsOut;
        // ResolveMaterialEntryFromFs reads the mesh's own materials from the file system
        // already open; ResolveMaterialEntry takes auxPath as is.
        Archetype::CliMaterialEntry* const material =
            Archetype::ResolveMaterialEntryFromFs(filesys, path, true, 0xffffffff);
        Archetype::CliMaterialEntry* const auxMaterial =
            Archetype::ResolveMaterialEntry(auxPath, true, 0xffffffff);

        long loadedHandle = -1;
        int animIndex = -1;
        if (Archetype::LoadMesh(filesys, &loadedHandle, &animIndex))
        {
            const ArchetypeIndex loaded = loadedHandle;
            if (FindModelCacheEntry(loaded) == nullptr)
                AppendModelCacheEntry(loaded);
            // Every entry of that handle takes both material entries (whatever it held before
            // is overwritten, not released).
            size_t const count = g_Win3DModelCache.size();
            for (size_t index = 0; index < count; ++index)
            {
                if (g_Win3DModelCache[index].ArchHandle == loaded)
                {
                    g_Win3DModelCache[index].MaterialEntry = material;
                    g_Win3DModelCache[index].AuxMaterialEntry = auxMaterial;
                }
            }
            result = true;
        }
    }

    if (fsOut != nullptr)
        fsOut->Release();
    return result;
}

// Retail: 0x0059e8d0
void Win3DModelCacheClear()
{
    // ReleaseMaterialEntrySlot releases the material slots.
    size_t const count = g_Win3DModelCache.size();
    for (size_t index = 0; index < count; ++index)
    {
        Win3DModelCacheEntry& entry = g_Win3DModelCache[index];
        if (entry.ArchHandle != INVALID_ARCHETYPE_INDEX)
        {
            DALib::g_Engine->ReleaseHandle(entry.ArchHandle);
            entry.ArchHandle = INVALID_ARCHETYPE_INDEX;
        }
        Archetype::ReleaseMaterialEntrySlot(&entry.MaterialEntry);
        Archetype::ReleaseMaterialEntrySlot(&entry.AuxMaterialEntry);
    }
    // The storage is kept.
    g_Win3DModelCache.clear();
}

// Retail: 0x0059f0d0
bool CClientMeshHolder::QueryAABB(ClientMeshAABB* outAABB)
{
    // The only test is the instance against -1; outAABB is not cleared, and the renderer's
    // answer is not looked at.
    if (!HasInstance())
        return false;

    ArchetypeIndex arch = DALib::g_Engine->GetInstanceArchetype(EngineInstance);
    DALib::g_Renderer->GetBounds(arch, 1.0f, outAABB->Values);
    DALib::g_Engine->ReleaseHandle(arch);
    return true;
}
