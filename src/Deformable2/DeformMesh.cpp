// CDeformMesh, the reference-counted base of deformable meshes, and the mesh cache that maps
// the CRC of a mesh name to the shared mesh.
//
// Retail: Deformable2.dll, Src\Deformable2\DeformableMesh.cpp.

#include "Deformable2Internal.h"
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


// Source paths used by diagnostics.
static const char* const g_FdumpFileDeformableMesh =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Deformable2\\DeformableMesh.cpp";


// DAT_06603158: the mesh cache -- an STL map from CRC32(name) to the mesh (FUN_065f2a40 find,
// FUN_065f2ab0 insert, FUN_065f3440/3320 + FUN_065f2cc0 erase). Both kinds of CDeformMesh
// live in it. The port uses the current std::map; no VC6 layout is kept.
static std::map<unsigned long, CDeformMesh*> g_MeshCache;

// FUN_065f26f0.
CDeformMesh* LoadDeformMesh(FLODHolder* holder, IFileSystem* meshFs, const char* name,
                            unsigned char skinned)
{
    const unsigned long key = DACOM_CRC::GetCRC32(name);
    std::map<unsigned long, CDeformMesh*>::iterator found = g_MeshCache.find(key);
    if (found != g_MeshCache.end())
    {
        CDeformMesh* cached = found->second;
        cached->AddRef();
        return cached;
    }

    CDeformMesh* result = nullptr;
    CMeshArchetype* mesh = new CMeshArchetype(name);
    if (mesh->LoadTables(holder, meshFs))
    {
        mesh->m_Skinned = skinned;
        result = mesh;
    }
    else
    {
        mesh->Release();
        EngineName archName;
        archName.text = name;
        archName.crc = DACOM_CRC::GetCRC32(name);
        ArchetypeIndex handle = g_Engine->CreateArchetypeHandle(&archName, meshFs);
        IVMeshPart* library = nullptr;
        // This query ABI accepts the const IID as an opaque mutable token.
        if (g_Engine->QueryEngineComponent((int)((intptr_t)handle),
                                           Iids::g_VMeshLibrary,
                                           (void**)(&library)) < 0)
        {
            g_Engine->ReleaseHandle(handle);
        }
        else
        {
            result = new CVmeshWrapper(name, handle, library);
        }
        if (library != nullptr)
            library->Release();
    }

    if (result == nullptr)
    {
        char message[0x2000];
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_FdumpFileDeformableMesh, 0x39,
              FormatDeformMessage(message, "Deformable: Could not load mesh %s", name));
        return nullptr;
    }
    g_MeshCache[key] = result;
    return result;
}

// PTR_LAB_06601378 -- the base's slots.
CDeformMesh::CDeformMesh(const char* name)
    : m_RefCount(1)
    , m_NameCRC(DACOM_CRC::GetCRC32(name))
{
}

// FUN_065f28b0 (cdecl): _vsnprintf(Buffer, 0x2000, Format, ...) and return Buffer. Every
// caller hands it a 0x2000-byte stack buffer.
char* FormatDeformMessage(char* buffer, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    _vsnprintf(buffer, 0x2000, format, args);
    va_end(args);
    return buffer;
}


// FUN_065f28e0.
void CDeformMesh::AddRef()
{
    m_RefCount += 1;
}

// FUN_065f28f0.
int CDeformMesh::Release()
{
    m_RefCount -= 1;
    const int remaining = m_RefCount;
    if (remaining > 0)
        return remaining;
    g_MeshCache.erase(m_NameCRC);
    delete this;
    return remaining;
}
