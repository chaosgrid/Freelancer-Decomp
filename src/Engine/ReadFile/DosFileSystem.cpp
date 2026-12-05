// CDosFileSystem: the FileSystem component over Win32 files and directories, and its own
// factory.
//
// Retail: ReadFile.dll.

#include "ReadFileInternal.h"

#include <cstring>
#include <new>

// Helpers local to this file.
namespace
{
    // Retail DOS directory CreateInstance (LAB_06b746bf): cache strlen, drop one
    // trailing slash, write '\' there.
    unsigned long SealDirectoryPathPrefix(char* path, unsigned long pathChars)
    {
        if (path == nullptr || pathChars < 2)
            return 0;
        unsigned long len = (unsigned long)(std::strlen(path));
        if (len + 1 >= pathChars)
            len = pathChars - 2;
        if (len > 0 && (path[len - 1] == '\\' || path[len - 1] == '/'))
            len = len - 1;
        path[len] = '\\';
        path[len + 1] = '\0';
        return len;
    }
} // namespace

CDosFileSystem::CDosFileSystem()
{
    m_RootPath[0] = '\\';
    m_RootPath[1] = '\0';
}

Genresult DACOM_API CDosFileSystem::CreateInstance(Aggdesc* desc, void** instance)
{
    FileSystemDesc* fsDesc = reinterpret_cast<FileSystemDesc*>(desc);
    Genresult result = GR_OK;
    void* created = nullptr;

    // Retail compares 0xB bytes, which equals strcmp.
    if ((fsDesc->m_Size != offsetof(FileSystemDesc, m_MemBuffer) && fsDesc->m_Size != offsetof(FileSystemDesc, m_FindHandle)) ||
        std::strcmp(fsDesc->m_ComponentName, "FileSystem") != 0)
        result = GR_INTERFACE_UNSUPPORTED;
    // Only a null Path pointer is refused; "" resolves against the root.
    else if (fsDesc->m_Path == nullptr)
        result = GR_GENERIC;
    else if (fsDesc->m_Access != READFILE_GENERIC_READ || fsDesc->m_Creation != READFILE_OPEN_EXISTING)
        result = GR_GENERIC;
    // An instance already bound to a file cannot create.
    else if (m_FileInstance != 0)
        result = GR_GENERIC;
    else if (this == g_DosFactory)
        result = CreateOnSingleton(fsDesc, &created);
    else if (fsDesc->m_Parent != nullptr)
        result = GR_GENERIC;
    else
        result = CreateRelative(desc, &created);

    *instance = created;
    return result;
}

void CDosFileSystem::AdoptDirectoryRoot(const char* path)
{
    CopyPath(m_RootPath, 264, path);
    m_PathPrefix = SealDirectoryPathPrefix(m_RootPath, 264);
}

Genresult CDosFileSystem::CreateOnSingleton(FileSystemDesc* fsDesc, void** created)
{
    CDosFileSystem* child = new (std::nothrow) CDosFileSystem();
    *created = (child != nullptr) ? static_cast<IFileSystem*>(child) : nullptr;

    if (fsDesc->m_Parent != nullptr)
    {
        // Retail (06B7484C) uses the child without a null test and writes the path to
        // the singleton (06B748A8 lea [ebx+0Dh]); the port tests the child and gives it
        // the path.
        if (child == nullptr)
            return GR_GENERIC;
        child->AttachNestedChild(static_cast<IFileSystem*>(fsDesc->m_Parent));
        child->m_FileHandle = (HANDLE)(fsDesc->m_Extra);
        child->m_FileInstance = 1;
        child->m_AccessFlags = fsDesc->m_Access;
        std::strncpy(child->m_RootPath, fsDesc->m_Path, 0x108);
        child->m_PathPrefix = 0;
        return GR_OK;
    }

    const DWORD attributes = GetFileAttributesA(fsDesc->m_Path);
    if (attributes != INVALID_FILE_ATTRIBUTES)
    {
        if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        {
            child->m_AccessFlags = fsDesc->m_Access;
            child->AdoptDirectoryRoot(fsDesc->m_Path);
            return GR_OK;
        }
        if (child->OpenWin32File(fsDesc->m_Path, fsDesc))
        {
            std::strncpy(child->m_RootPath, fsDesc->m_Path, 0x108);
            child->m_PathPrefix = 0;
            child->m_AccessFlags = fsDesc->m_Access;
            child->m_FileInstance = 1;
            return GR_OK;
        }
    }

    // GetLastError is reported on THIS, not the child.
    if (child != nullptr)
        delete child;
    *created = nullptr;
    m_LastError = GetLastError();
    return (Genresult)(0xFFFFFFFA);
}

Genresult CDosFileSystem::CreateRelative(Aggdesc* desc, void** created)
{
    FileSystemDesc* fsDesc = reinterpret_cast<FileSystemDesc*>(desc);
    char resolved[0x105];
    if (JoinRoot(m_RootPath, fsDesc->m_Path, resolved, 0x104) == 0)
        return GR_GENERIC;

    const DWORD attributes = GetFileAttributesA(resolved);
    if (attributes == INVALID_FILE_ATTRIBUTES)
        return GR_GENERIC;

    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
    {
        CDosFileSystem* child = new (std::nothrow) CDosFileSystem();
        if (child == nullptr)
            return GR_GENERIC;
        child->AdoptDirectoryRoot(resolved);
        *created = static_cast<IFileSystem*>(child);
        return GR_OK;
    }

    // DAT_06b7a1d8; retail's 4-byte compare equals a case-sensitive strcmp.
    if (fsDesc->m_Implementation != nullptr && std::strcmp(fsDesc->m_Implementation, "DOS") == 0)
    {
        CDosFileSystem* child = new (std::nothrow) CDosFileSystem();
        // Retail (06B74758) uses the new object untested; the port fails like the
        // directory branch above.
        if (child == nullptr)
            return GR_GENERIC;
        if (!child->OpenWin32File(resolved, fsDesc))
        {
            delete child;
            m_LastError = GetLastError();
            return (Genresult)(0xFFFFFFFA);
        }
        // The root keeps Desc->Path as given, not the resolved path.
        std::strncpy(child->m_RootPath, fsDesc->m_Path, 0x108);
        child->m_PathPrefix = 0;
        child->m_AccessFlags = fsDesc->m_Access;
        child->m_FileInstance = 1;
        *created = static_cast<IFileSystem*>(child);
        return GR_OK;
    }

    // Not a "DOS" file: DACOM picks another "FileSystem" factory with desc+0x28 = this;
    // the field is cleared again afterwards.
    fsDesc->m_Parent = static_cast<IFileSystem*>(this);
    const Genresult result = g_Dacom->CreateInstance(desc, created);
    fsDesc->m_Parent = nullptr;
    return result;
}

int DACOM_API CDosFileSystem::FindFirst(const char* pattern, WIN32_FIND_DATAA* findData)
{
    if (m_FileInstance != 0)
    {
        m_LastError = ERROR_FILE_NOT_FOUND;
        return -1;
    }
    char resolved[0x105] = {};
    // Retail (06B753AD) inverts the join test, so a pattern that joins fails with 0xA1,
    // and tests FindFirstFileA against 0; the port searches when the join succeeds and
    // treats INVALID_HANDLE_VALUE as the failure it is.
    if (JoinRoot(m_RootPath, pattern, resolved, 0x104) == 0)
    {
        m_LastError = ERROR_BAD_PATHNAME;
        return -1;
    }
    const HANDLE found =
        FindFirstFileA(resolved, findData);
    if (found == INVALID_HANDLE_VALUE)
    {
        CopyNestedLastError();
        return -1;
    }
    return (int)((unsigned long)(found));
}

int DACOM_API CDosFileSystem::FindNext(unsigned long handle, WIN32_FIND_DATAA* findData)
{
    const BOOL result = FindNextFileA((HANDLE)(handle),
                                      findData);
    if (result == 0)
        CopyNestedLastError();
    return result;
}

int DACOM_API CDosFileSystem::FindClose(unsigned long handle)
{
    const BOOL result = ::FindClose((HANDLE)(handle));
    if (result == 0)
        CopyNestedLastError();
    return result;
}
