// The file subsystem: the FileSystem component in its DOS (Win32 directory), UTF (resource
// archive) and MEM (in-memory buffer) forms, and the SearchPath component.
//
// DllMain registers four factories. CDosFileSystem reads Win32 files (DosFileSystem.cpp),
// CUTFFileSystem walks the archive formats (.cmp, .3db, .vms, .txm, .sph ...) with a UTFWalker
// (UTFFileSystem.cpp, UTFWalker.cpp), CMemFileSystem serves a memory buffer (MemFileSystem.cpp)
// and CSearchPathInstance tries a list of roots separated by ';' (SearchPathInstance.cpp); the
// three file systems share CFileSystemBase (FileSystemBase.cpp). This file holds the module's
// globals, the factories of the MEM FileSystem and of the SearchPath component and DllMain;
// the declarations are in ReadFileInternal.h. The ABI (IFileSystem, ISearchPath, IDataBuffer)
// is src/include/ReadFile/ReadFile.h; the object contracts are in docs/re/readfile.md.
//
// Retail: ReadFile.dll, Src\DOSFile\ReadFile\BaseUTF.cpp (the UTF file system).

#include "ReadFileInternal.h"

#include <cstring>
#include <new>

CDosFileSystem* g_DosFactory = nullptr; // DAT_06b7a224
CRITICAL_SECTION* g_DosRootLock = nullptr;
ICOManager* g_Dacom = nullptr;          // DAT_06b7a220

Genresult DACOM_API CNamedFactory::QueryInterface(const char* iid, void** out)
{
    *out = nullptr;
    if (std::strcmp(Iids::g_ComponentFactory, iid) != 0)
        return GR_INTERFACE_UNSUPPORTED;
    IComponentFactory* face = this;
    *out = face;
    face->AddRef();
    return GR_OK;
}

unsigned long DACOM_API CNamedFactory::AddRef()
{
    m_RefCount = m_RefCount + 1;
    return m_RefCount;
}

unsigned long DACOM_API CNamedFactory::Release()
{
    if (m_RefCount != 0)
        m_RefCount = m_RefCount - 1;
    const unsigned long remaining = m_RefCount;
    if (remaining == 0)
    {
        m_RefCount = 1;
        delete this;
        return 0;
    }
    return remaining;
}

Genresult DACOM_API CMemFactory::CreateInstance(Aggdesc* desc, void** instance)
{
    if (desc->size != sizeof(FileSystemDesc) || std::strcmp(desc->interfaceName, m_Name) != 0)
    {
        *instance = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    CMemFileSystem* object = new (std::nothrow) CMemFileSystem();
    if (object == nullptr)
    {
        *instance = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    FileSystemDesc* memDesc = reinterpret_cast<FileSystemDesc*>(desc);
    const Genresult initResult = object->InitializeFromDescriptor(memDesc);
    if (initResult != GR_OK)
    {
        delete object;
        *instance = nullptr;
        return initResult;
    }
    *instance = static_cast<IFileSystem*>(object);
    return GR_OK;
}

Genresult DACOM_API CSearchPathFactory::CreateInstance(Aggdesc* desc, void** instance)
{
    if (desc->size != sizeof(Aggdesc) || std::strcmp(desc->interfaceName, m_Name) != 0)
    {
        *instance = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    CSearchPathInstance* object = new (std::nothrow) CSearchPathInstance();
    if (object == nullptr)
    {
        *instance = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    *instance = static_cast<ISearchPath*>(object);
    return GR_OK;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        g_DosFactory = new (std::nothrow) CDosFileSystem();
        if (g_DosFactory == nullptr)
            return TRUE;
        g_DosRootLock = &g_DosFactory->m_Lock;
        g_Dacom = DACOM_Acquire();
        if (g_Dacom == nullptr)
            return TRUE;
        g_Dacom->RegisterComponent(g_DosFactory, "FileSystem", reinterpret_cast<void*>(0x40000000));
        g_DosFactory->Release();

        // FUN_06b73d60 / FUN_06b77900 / FUN_06b78020 return null on allocation failure; a
        // null UTF or MEM factory is skipped, a null SearchPath factory ends the attach.
        CUTFFileSystem* utfFactory = new (std::nothrow) CUTFFileSystem();
        if (utfFactory != nullptr)
        {
            g_Dacom->RegisterComponent(utfFactory, "FileSystem", reinterpret_cast<void*>(0x80000000));
            utfFactory->Release();
        }

        CMemFactory* memFactory = new (std::nothrow) CMemFactory();
        if (memFactory != nullptr)
        {
            g_Dacom->RegisterComponent(memFactory, "FileSystem", reinterpret_cast<void*>(0x80000000));
            memFactory->Release();
        }

        CSearchPathFactory* searchFactory = new (std::nothrow) CSearchPathFactory();
        if (searchFactory == nullptr)
            return TRUE;
        g_Dacom->RegisterComponent(searchFactory, "SearchPath", reinterpret_cast<void*>(0x80000000));
        searchFactory->Release();
    }
    else if (reason == DLL_PROCESS_DETACH)
    {
        // FUN_06b76220 param==0: FUN_06b73e00 is empty; Release DAT_06b7a220
        // (ICOManager). No UnregisterComponent; DAT_06b7a220 is not cleared.
        if (g_Dacom != nullptr)
            g_Dacom->Release();
    }
    return TRUE;
}
