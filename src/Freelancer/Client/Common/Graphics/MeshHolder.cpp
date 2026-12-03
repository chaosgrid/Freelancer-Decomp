// Loading of .3db meshes into engine instances for the client: the mesh holder (ObjectHandle),
// the material-cache slots it uses and the compound-instance analysis that fills its floats.
//
// The holder types are declared in MeshHolder.h.
//
// Retail: freelancer.exe, ObjectHandle and the mesh load.

#include "MeshHolder.h"

#include "DALib/DALib.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/Hierarchy.h"  // CompoundInstanceAnalyze
#include "Common/Csys.h"    // Acquire3DMathEngine (FUN_005b73e0)
#include "X86Math/X86Math.h"        // CI3DMathEngine::TransformXform
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h" // IFileSystem
#include "EngBase/EngBase.h"
#include "RendComp/RendComp.h" // IRenderer2
#include "Render/RenderPipeline.h"

#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cmath>
#include <vector>
#include <windows.h>

namespace
{
    // FUN_0059ec60 (cdecl Instance, Context) -- the CompoundInstanceAnalyze callback of
    // FUN_0059ec80.
    void __cdecl MeshAnalyzeSetUserData(long instance, void* context)
    {
        DALib::g_Engine->SetInstanceUserData(instance, context);
    }

    // Inlined three times in FUN_0059ec80: the holder's floats +0x14 are the context.
    void AnalyzeBoundInstance(CClientMeshHolder* holder)
    {
        long const inst = holder->m_EngineInstance;
        CompoundInstanceAnalyze(inst, MeshAnalyzeSetUserData, holder->m_UserFloats);
    }

    // The DALib::g_Data FileSystem description FUN_0059ec80 and FUN_0059e980 build on the stack
    // (no backend name).
    void BuildMeshFileSystemDesc(FileSystemAggDesc* desc, char const* path)
    {
        memset(desc, 0, sizeof(*desc));
        desc->size = 0x34;
        desc->componentName = "FileSystem";
        desc->dataPath = path;
        desc->access = GENERIC_READ;
        desc->shareMode = FILE_SHARE_READ;
        desc->creation = OPEN_EXISTING;
        desc->flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
        desc->findHandle = 0xffffffff;
    }

    // DAT_0067dcf4 -- the Win3D model cache. Constructed empty by the static initializer
    // LAB_0059ec10 (FUN_0059ec40), freed at exit by LAB_0059ec30 (FUN_004de730) without
    // releasing anything; FUN_0059e8d0 is what releases the entries.
    std::vector<Win3DModelCacheEntry> g_Win3DModelCache;

    // The linear search FUN_0059ec80 and FUN_0059e980 inline.
    Win3DModelCacheEntry* FindModelCacheEntry(ArchetypeIndex archHandle)
    {
        size_t const count = g_Win3DModelCache.size();
        for (size_t index = 0; index < count; ++index)
        {
            if (g_Win3DModelCache[index].archHandle == archHandle)
                return &g_Win3DModelCache[index];
        }
        return nullptr;
    }

    // FUN_0059ebf0 + FUN_0059f5b0 / FUN_00470c90: append {ArchHandle, 0, 0}.
    void AppendModelCacheEntry(ArchetypeIndex archHandle)
    {
        Win3DModelCacheEntry entry;
        entry.archHandle = archHandle;
        entry.materialEntry = nullptr;
        entry.auxMaterialEntry = nullptr;
        g_Win3DModelCache.push_back(entry);
    }
}

CMeshHolder::~CMeshHolder()
{
    // ObjectHandle only changes its vptr; instance/material ownership is released explicitly.
}

void ClientMeshHolderConstruct(CClientMeshHolder* holder)
{
    // FUN_00420d40 + FUN_00492250 on +0x14 + the Object3D vptr + +0x10 = -1: the inlined
    // Object3D constructor sequence. None of the retail sites tests the holder for null.
    holder->m_EngineInstance = INVALID_INSTANCE_INDEX;
    holder->m_MaterialEntry = nullptr;
    holder->m_AuxMaterialEntry = nullptr;
    holder->m_AnimOrArchIndex = -1;
    holder->m_UserFloats[0] = 1.0f;
    holder->m_UserFloats[1] = 1.0f;
    holder->m_UserFloats[2] = 1.0f;
    holder->m_UserFloats[3] = 1.0f;
    holder->m_UserFloats[4] = 1.0f;
}

void CMeshHolder::Construct()
{
    // FUN_00420d40 field stores; the compiler owns the existing object's vptr.
    m_EngineInstance = INVALID_INSTANCE_INDEX;
    m_MaterialEntry = nullptr;
    m_AuxMaterialEntry = nullptr;
}

bool CMeshHolder::HasInstance() const
{
    return m_EngineInstance != INVALID_INSTANCE_INDEX;
}

void CMeshHolder::Release()
{
    if (m_EngineInstance != INVALID_INSTANCE_INDEX)
        DALib::g_Engine->DestroyInstance(m_EngineInstance);
    m_EngineInstance = INVALID_INSTANCE_INDEX;
    Archetype::ReleaseMaterialEntrySlot(&m_MaterialEntry);
    Archetype::ReleaseMaterialEntrySlot(&m_AuxMaterialEntry);
}

CClientMeshHolder::~CClientMeshHolder()
{
    // FUN_0059ef20: FUN_0059eee0's body inlined, then FUN_00420d10, which only resets the vptr.
    ReleaseWithAnim();
}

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

bool CMeshHolder::Load(char const* path, char const* auxPath)
{
    // FUN_00420dd0 (thiscall, RET 8).
    bool ok = false;

    // The DALib::OpenData-shaped FileSystem desc with no backend name.
    FileSystemAggDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.size = 0x34;
    desc.componentName = "FileSystem";
    desc.dataPath = path;
    desc.access = GENERIC_READ;
    desc.shareMode = FILE_SHARE_READ;
    desc.creation = OPEN_EXISTING;
    desc.flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    desc.findHandle = 0xffffffff;

    IFileSystem* fsOut = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_Data)
            ->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), reinterpret_cast<void**>(&fsOut)) == 0)
    {
        if (path != nullptr)
            m_MaterialEntry = Archetype::ResolveMaterialEntry(path, true, 0xffffffff);
        if (auxPath != nullptr)
            m_AuxMaterialEntry = Archetype::ResolveMaterialEntry(auxPath, true, 0xffffffff);

        long handle = -1;
        ok = Archetype::LoadMesh(fsOut, &handle, nullptr);
        if (ok)
        {
            // Retail quirk: an instance already bound is destroyed and BOTH cache slots
            // released -- including the two entries resolved just above.
            if (m_EngineInstance != INVALID_INSTANCE_INDEX)
            {
                DALib::g_Engine->DestroyInstance(m_EngineInstance);
                m_EngineInstance = INVALID_INSTANCE_INDEX;
                Archetype::ReleaseMaterialEntrySlot(&m_MaterialEntry);
                Archetype::ReleaseMaterialEntrySlot(&m_AuxMaterialEntry);
            }
            const ArchetypeIndex handlePtr = handle;
            m_EngineInstance = DALib::g_Engine->CreateInstance(handlePtr, nullptr);
            DALib::g_Engine->ReleaseHandle(handlePtr);
        }
    }

    if (fsOut != nullptr)
        fsOut->Release();
    return ok;
}

void CMeshHolder::SetMaterials(char const* path, char const* auxPath)
{
    // FUN_00420f30.
    if (path != nullptr)
        m_MaterialEntry = Archetype::ResolveMaterialEntry(path, true, 0xffffffff);
    if (auxPath != nullptr)
        m_AuxMaterialEntry = Archetype::ResolveMaterialEntry(auxPath, true, 0xffffffff);
}

bool CMeshHolder::BindInstance(ArchetypeIndex archHandle)
{
    // FUN_00420d70. A bound instance takes both material entries with it.
    if (m_EngineInstance != INVALID_INSTANCE_INDEX)
    {
        DALib::g_Engine->DestroyInstance(m_EngineInstance);
        m_EngineInstance = INVALID_INSTANCE_INDEX;
        Archetype::ReleaseMaterialEntrySlot(&m_MaterialEntry);
        Archetype::ReleaseMaterialEntrySlot(&m_AuxMaterialEntry);
    }
    m_EngineInstance = DALib::g_Engine->CreateInstance(archHandle, nullptr);
    return m_EngineInstance != INVALID_INSTANCE_INDEX;
}

const Transform* CMeshHolder::GetTransform() const
{
    // FUN_00421030.
    return DALib::g_Engine->GetInstanceTransform(m_EngineInstance);
}

namespace
{
    // DAT_00616870 -- FUN_00421090's lazily acquired math engine (no other reader in the PE).
    CI3DMathEngine* g_MeshHolderMathEngine = nullptr;
}

float CMeshHolder::GetBoundingSphere(float* outCenter) const
{
    // FUN_00421090.
    float radius = 0.0f;
    DALib::g_Engine->GetInstanceExtent(m_EngineInstance, 0, &radius, reinterpret_cast<Vector*>(outCenter));
    const Transform* const instanceXform = DALib::g_Engine->GetInstanceTransform(m_EngineInstance);
    if (g_MeshHolderMathEngine == nullptr)
        g_MeshHolderMathEngine = Acquire3DMathEngine();
    Vector world;
    g_MeshHolderMathEngine->TransformXform(world, *instanceXform,
                                           *reinterpret_cast<Vector const*>(outCenter));
    outCenter[0] = world.x;
    outCenter[1] = world.y;
    outCenter[2] = world.z;
    return radius;
}

void CMeshHolder::SetMatrix(const Transform* xform)
{
    // FUN_00421050.
    DALib::g_Engine->SetInstanceMatrix(m_EngineInstance, xform);
}

void CMeshHolder::Render(void* camera, unsigned long flags)
{
    // FUN_00421120.
    DALib::g_Renderer->RenderInstance(camera, m_EngineInstance, 1.0f, flags, nullptr, nullptr);
}

void CMeshHolder::SetPosition(Vector const* position)
{
    // FUN_00420fd0.
    DALib::g_Engine->SetInstancePosition(m_EngineInstance, position);
}

const Vector* CMeshHolder::GetPosition() const
{
    // FUN_00420fb0.
    return DALib::g_Engine->GetInstancePosition(m_EngineInstance);
}

const Matrix* CMeshHolder::GetOrientation() const
{
    // FUN_00420ff0.
    return DALib::g_Engine->GetInstanceOrientation(m_EngineInstance);
}

void CMeshHolder::SetOrientation(float const orientation[9])
{
    // FUN_00421010.
    DALib::g_Engine->SetInstanceOrientation(m_EngineInstance,
                                          reinterpret_cast<const Matrix*>(const_cast<float*>(orientation)));
}

void CMeshHolder::Update()
{
    // FUN_00421070.
    DALib::g_Engine->UpdateInstance(m_EngineInstance, 0, nullptr);
}

void CClientMeshHolder::SetColor(unsigned char const* rgba)
{
    // FUN_004a1af0: float 1/255 is DAT_005c7f68. m_UserFloats[3] (+0x20) is not written.
    double const inv255 = static_cast<double>(0.003921568859368563f);
    m_UserFloats[0] = static_cast<float>(static_cast<double>(rgba[0]) * inv255);
    m_UserFloats[1] = static_cast<float>(static_cast<double>(rgba[1]) * inv255);
    m_UserFloats[2] = static_cast<float>(static_cast<double>(rgba[2]) * inv255);
    m_UserFloats[4] = static_cast<float>(static_cast<double>(rgba[3]) * inv255);
}

bool CClientMeshHolder::LoadFromPath(char const* relPath, char const* materialPath,
                                     bool registerCache)
{
    // FUN_0059ec80 (thiscall on the holder, RET 0xc).
    EngineName name = {};
    name.text = relPath;
    name.crc = DACOM_CRC::GetCRC32(relPath);
    const ArchetypeIndex found = DALib::g_Engine->FindArchetype(&name);
    if (found != INVALID_ARCHETYPE_INDEX)
    {
        // Already loaded: no FileSystem, no material entries.
        if (BindInstance(found))
            AnalyzeBoundInstance(this);
        DALib::g_Engine->ReleaseHandle(found);
        return HasInstance();
    }

    // The FileSystem is an EH-guarded local released whatever happened.
    FileSystemAggDesc desc;
    BuildMeshFileSystemDesc(&desc, relPath);
    IFileSystem* fsOut = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_Data)
            ->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), reinterpret_cast<void**>(&fsOut)) == 0)
    {
        // FUN_00420f30: the mesh's own material entry and the material library's.
        SetMaterials(relPath, materialPath);

        // Archetype::Load(Fs, &handle, holder +0x10) on both branches; the handle lands in
        // retail's own RelPath argument slot.
        long loadedHandle = -1;
        int* const animIndex = reinterpret_cast<int*>(&m_AnimOrArchIndex);
        if (registerCache)
        {
            // A loaded handle is kept in the model cache and NOT released here (FUN_0059e8d0
            // does that).
            if (Archetype::LoadMesh(fsOut, &loadedHandle, animIndex))
            {
                const ArchetypeIndex loaded = loadedHandle;
                if (FindModelCacheEntry(loaded) == nullptr)
                    AppendModelCacheEntry(loaded);
                if (BindInstance(loaded))
                    AnalyzeBoundInstance(this);
            }
        }
        else
        {
            if (Archetype::LoadMesh(fsOut, &loadedHandle, animIndex))
            {
                const ArchetypeIndex loaded = loadedHandle;
                if (BindInstance(loaded))
                    AnalyzeBoundInstance(this);
                DALib::g_Engine->ReleaseHandle(loaded);
            }
        }
    }

    bool const result = HasInstance();
    if (fsOut != nullptr)
        fsOut->Release();
    return result;
}

bool Win3DModelCachePreload(char const* path, char const* auxPath)
{
    // FUN_0059e980 (thiscall on DAT_0067dcf4, RET 8).
    EngineName name = {};
    name.text = path;
    name.crc = DACOM_CRC::GetCRC32(path);
    const ArchetypeIndex found = DALib::g_Engine->FindArchetype(&name);
    if (found != INVALID_ARCHETYPE_INDEX)
    {
        // Not cached yet: the FindArchetype handle itself is kept (FUN_00470c90). True either
        // way.
        if (FindModelCacheEntry(found) == nullptr)
        {
            AppendModelCacheEntry(found);
            return true;
        }
        DALib::g_Engine->ReleaseHandle(found);
        return true;
    }

    bool result = false;
    FileSystemAggDesc desc;
    BuildMeshFileSystemDesc(&desc, path);
    IFileSystem* fsOut = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_Data)
            ->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), reinterpret_cast<void**>(&fsOut)) == 0)
    {
        IFileSystem* const filesys = fsOut;
        // FUN_0041ade0 reads the mesh's own materials from the file system already open;
        // FUN_0041aa50 takes AuxPath as is.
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
                if (g_Win3DModelCache[index].archHandle == loaded)
                {
                    g_Win3DModelCache[index].materialEntry = material;
                    g_Win3DModelCache[index].auxMaterialEntry = auxMaterial;
                }
            }
            result = true;
        }
    }

    if (fsOut != nullptr)
        fsOut->Release();
    return result;
}

void Win3DModelCacheClear()
{
    // FUN_0059e8d0 (thiscall on DAT_0067dcf4). FUN_0041b030 releases the material slots.
    size_t const count = g_Win3DModelCache.size();
    for (size_t index = 0; index < count; ++index)
    {
        Win3DModelCacheEntry& entry = g_Win3DModelCache[index];
        if (entry.archHandle != INVALID_ARCHETYPE_INDEX)
        {
            DALib::g_Engine->ReleaseHandle(entry.archHandle);
            entry.archHandle = INVALID_ARCHETYPE_INDEX;
        }
        Archetype::ReleaseMaterialEntrySlot(&entry.materialEntry);
        Archetype::ReleaseMaterialEntrySlot(&entry.auxMaterialEntry);
    }
    // The storage is kept.
    g_Win3DModelCache.clear();
}

bool CClientMeshHolder::QueryAABB(ClientMeshAABB* outAABB)
{
    // FUN_0059f0d0 (thiscall on the holder, RET 4). The only test is the instance against -1;
    // OutAabb is not cleared, and the Renderer's answer is not looked at.
    if (!HasInstance())
        return false;

    ArchetypeIndex arch = DALib::g_Engine->GetInstanceArchetype(m_EngineInstance);
    // IRenderer2 slot 4 (+0x10).
    DALib::g_Renderer->GetBounds(arch, 1.0f, outAABB->values);
    DALib::g_Engine->ReleaseHandle(arch);
    return true;
}
