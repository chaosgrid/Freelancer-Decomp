// CUTFFileSystem: the FileSystem component over a UTF resource archive (.cmp, .3db, .vms,
// .txm, .sph ...), and its own factory.
//
// Retail: ReadFile.dll, Src\DOSFile\ReadFile\BaseUTF.cpp (the UTF file system).

#include "ReadFileInternal.h"

#include <cstddef>
#include <cstring>
#include <io.h>
#include <list>

// Types and helpers local to this file.
namespace
{
    const unsigned long UTF_MAGIC = 0x20465455; // "UTF "
    const unsigned long UTF_VERSION = 0x101;
    const unsigned long UTF_HEADER_SIZE = 0x38;
    const unsigned long UTF_NODE12 = 0x0C;
    const unsigned long UTF_NODE2C = 0x2C;

    // On-disk UTF header. ReadFile reads only Magic, Version, TreeOffset, NodeSize,
    // StringOffset and DataOffset; the Unk fields are never touched.
    struct UTFHeader
    {
        unsigned long Magic;
        unsigned long Version;
        unsigned long TreeOffset;
        unsigned long TreeSize; // bytes of the node tree (a multiple of NodeSize)
        // Never read; 0 in 3034 of 3072 retail UTF files, unpatterned in the rest.
        unsigned long Unk10;
        unsigned long NodeSize;       // 0x0C or 0x2C
        unsigned long StringOffset;
        // Allocated bytes of the name block (DataOffset/TreeOffset - StringOffset).
        unsigned long StringSize;
        unsigned long StringUsedSize; // bytes of the name block in use (ends at the last name's NUL)
        unsigned long DataOffset;     // start of the file data; Read adds it to the view
        unsigned long Unk28; // never read; 0 in 3034 of 3072 retail UTF files
        unsigned long Unk2C; // never read; 0 in 3034 of 3072 retail UTF files
        unsigned long FileTimeLow; // low dword of the FILETIME the exporter stamped
        unsigned long FileTimeHigh; // high dword of that FILETIME
    };
    static_assert(sizeof(UTFHeader) == UTF_HEADER_SIZE, "UTFHeader size");
    static_assert(offsetof(UTFHeader, TreeOffset) == 0x08, "UTFHeader.TreeOffset");
    static_assert(offsetof(UTFHeader, NodeSize) == 0x14, "UTFHeader.NodeSize");
    static_assert(offsetof(UTFHeader, StringOffset) == 0x18, "UTFHeader.StringOffset");
    static_assert(offsetof(UTFHeader, DataOffset) == 0x24, "UTFHeader.DataOffset");
    static_assert(offsetof(UTFHeader, FileTimeLow) == 0x30, "UTFHeader.FileTimeLow");

    // With a mapping, unmap the view (if any, view and size -> 0) and close the mapping;
    // without one, only view and size -> 0.
    void ReleaseArchiveMapping(UTFArchiveMap* map)
    {
        if (map->Mapping != nullptr)
        {
            if (map->View != nullptr)
            {
                UnmapViewOfFile(map->View);
                map->View = nullptr;
                map->Size = 0;
            }
            CloseHandle(map->Mapping);
            map->Mapping = nullptr;
            return;
        }
        map->View = nullptr;
        map->Size = 0;
    }
} // namespace

CUTFFileSystem::CUTFFileSystem()
    : m_OwnPathPrefix(0), m_OpenNodeHandle(nullptr), m_ArchiveOwner(nullptr),
      m_ParentFileSystem(nullptr), m_Walker(nullptr), m_OwnRootHandle(nullptr)
{
    std::memset(m_OwnPath, 0, sizeof(m_OwnPath));
    std::memset(m_CurrentPath, 0, sizeof(m_CurrentPath));
    m_OwnPath[0] = '\\';
    m_CurrentPath[0] = '\\';
}

CUTFFileSystem::~CUTFFileSystem()
{
    if (m_OpenNodeHandle != nullptr)
    {
        ActiveWalker()->CloseHandle(m_OpenNodeHandle);
        m_OpenNodeHandle = nullptr;
    }
    if (m_ParentFileSystem != nullptr)
    {
        m_ParentFileSystem->Release();
        m_ParentFileSystem = nullptr;
    }
    if (m_ArchiveOwner != nullptr)
    {
        m_ArchiveOwner->Release();
        m_ArchiveOwner = nullptr;
    }
    if (m_Walker != nullptr)
    {
        delete m_Walker;
        m_Walker = nullptr;
    }
    if (m_MappingHandle != nullptr)
    {
        if (m_MappedView != nullptr)
        {
            UnmapViewOfFile(m_MappedView);
            m_MappedView = nullptr;
            m_MappedSize = 0;
        }
        CloseHandle(m_MappingHandle);
        m_MappingHandle = nullptr;
    }
    else
    {
        m_MappedView = nullptr;
        m_MappedSize = 0;
    }
    if (m_FileHandle != INVALID_HANDLE_VALUE)
    {
        CloseHandle(m_FileHandle);
        m_FileHandle = INVALID_HANDLE_VALUE;
    }
    m_MapTokens.clear();
}

UTFWalker* CUTFFileSystem::ActiveWalker() const
{
    if (m_ArchiveOwner != nullptr)
        return m_ArchiveOwner->m_Walker;
    return m_Walker;
}

UTFHandle* CUTFFileSystem::RootHandle() const
{
    if (m_Walker != nullptr)
        return m_Walker->GetRootHandle();
    return m_OwnRootHandle;
}

Genresult DACOM_API CUTFFileSystem::CreateInstance(ComponentDesc* desc, void** instance)
{
    *instance = nullptr;
    if (desc == nullptr || desc->InterfaceName == nullptr)
        return GR_GENERIC;
    if (desc->Size != offsetof(FileSystemDesc, MemBuffer) && desc->Size != offsetof(FileSystemDesc, FindHandle))
        return GR_INTERFACE_UNSUPPORTED;
    FileSystemDesc* fsDesc = static_cast<FileSystemDesc*>(desc);
    if (std::strcmp(fsDesc->InterfaceName, "FileSystem") != 0)
        return GR_INTERFACE_UNSUPPORTED;
    if (fsDesc->Implementation != nullptr && std::strcmp(fsDesc->Implementation, "UTF") != 0)
        return GR_GENERIC;
    if (fsDesc->Access != READFILE_GENERIC_READ || fsDesc->Creation != READFILE_OPEN_EXISTING)
        return GR_GENERIC;

    // One exit stores *Out = Created and Releases the IDataBuffer the parent may have
    // handed out.
    Genresult result = GR_OK;
    void* created = nullptr;
    IDataBuffer* dataBuffer = nullptr;
    const char* openPath = fsDesc->Path;
    // The root test is m_OwnPath == "\" (the registered factory; an archive or a clone holds
    // the desc->Path it was made from).
    const bool atRoot = m_OwnPath[0] == '\\' && m_OwnPath[1] == '\0';
    // Named UB: _fullpath's result is not checked; on failure the original hands
    // uninitialised stack bytes to _access/CreateFileA. Zero-filled here.
    char fullPath[0x104] = {};

    if (fsDesc->Parent != nullptr)
    {
        IFileSystem* parentFs = static_cast<IFileSystem*>(fsDesc->Parent);
        bool buildPath = true;
        if (atRoot &&
            parentFs->QueryInterface(Iids::g_DataBuffer,
                                     reinterpret_cast<void**>(&dataBuffer)) == GR_OK)
            buildPath = false;
        if (buildPath)
        {
            char dirPath[0x104] = {};
            char madePath[0x104] = {};
            parentFs->GetFileSysPath(dirPath, 0x104);
            _makepath(madePath, nullptr, dirPath, fsDesc->Path, nullptr);
            _fullpath(fullPath, madePath, 0x104);
            if (_access(fullPath, 0) == -1)
                result = GR_GENERIC;
            else
                openPath = fullPath;
        }
    }

    if (result == GR_OK)
    {
        if (atRoot)
            result = OpenArchiveFromDesc(fsDesc, openPath, dataBuffer, &created);
        else
            result = CloneAtNode(fsDesc, &created);
    }

    *instance = created;
    if (dataBuffer != nullptr)
        dataBuffer->Release();
    return result;
}

void CUTFFileSystem::SetOwnPath(const char* path, UTFHandle* handle)
{
    size_t length = std::strlen(path);
    if (length > sizeof(m_OwnPath) - 2)
        length = sizeof(m_OwnPath) - 2;
    m_OwnPathPrefix = (unsigned long)(length);
    std::memcpy(m_OwnPath, path, length);
    m_OwnPath[length] = '\0';
    if (handle == nullptr)
        return;
    m_OwnRootHandle = handle;
    if (!handle->IsDirectory())
        return;
    if ((long)(m_OwnPathPrefix) > 0 &&
        IsJoinSeparator(m_OwnPath[m_OwnPathPrefix - 1]))
        m_OwnPathPrefix = m_OwnPathPrefix - 1;
    m_OwnPath[m_OwnPathPrefix] = '\\';
}

Genresult CUTFFileSystem::OpenArchiveFromDesc(FileSystemDesc* desc, const char* openPath,
                                     IDataBuffer* dataBuffer, void** created)
{
    Genresult result = GR_OK;
    UTFArchiveMap map;
    map.File = INVALID_HANDLE_VALUE;
    map.Mapping = nullptr;
    map.View = nullptr;
    map.Size = 0;
    map.Pos = 0;
    if (dataBuffer != nullptr)
    {
        result = GR_GENERIC;
        void* buffer = nullptr;
        unsigned long size = 0;
        if (dataBuffer->GetBuffer(&buffer, &size) == GR_OK && buffer != nullptr &&
            size != 0)
        {
            map.Size = size;
            map.View = buffer;
            map.Pos = 0;
            result = OpenArchive(desc, &map, created);
        }
    }
    else
    {
        map.File = CreateFileA(openPath, desc->Access, desc->ShareMode,
                               (LPSECURITY_ATTRIBUTES)(desc->Security),
                               desc->Creation, desc->Flags,
                               (HANDLE)(desc->TemplateFile));
        if (map.File == INVALID_HANDLE_VALUE && map.View == nullptr)
            result = GR_GENERIC;
        else
        {
            if (map.File != nullptr)
            {
                map.Mapping =
                    CreateFileMappingA(map.File, nullptr, PAGE_READONLY, 0, 0, nullptr);
                if (map.Mapping != nullptr)
                {
                    map.Size = GetFileSize(map.File, nullptr);
                    map.View = MapViewOfFile(map.Mapping, FILE_MAP_READ, 0, 0, map.Size);
                    map.Pos = 0;
                }
            }
            result = OpenArchive(desc, &map, created);
        }
    }
    ReleaseArchiveMapping(&map);
    if (map.File != INVALID_HANDLE_VALUE)
    {
        CloseHandle(map.File);
        map.File = INVALID_HANDLE_VALUE;
    }
    ReleaseArchiveMapping(&map);
    return result;
}

Genresult CUTFFileSystem::OpenArchive(FileSystemDesc* desc, UTFArchiveMap* map, void** out)
{
    UTFHeader header;
    unsigned long got = 0;
    if (map->View != nullptr)
    {
        if (map->Pos < map->Size)
        {
            got = map->Size - map->Pos;
            if (got > UTF_HEADER_SIZE)
                got = UTF_HEADER_SIZE;
            std::memcpy(&header, static_cast<const char*>(map->View) + map->Pos, got);
            map->Pos = map->Pos + got;
        }
    }
    else
    {
        DWORD read = 0;
        if (ReadFile(map->File, &header, UTF_HEADER_SIZE, &read, nullptr) == 0)
            return (Genresult)(0xFFFFFFFA);
        got = read;
    }
    if (got != UTF_HEADER_SIZE || header.Magic != UTF_MAGIC || header.Version != UTF_VERSION)
        return (Genresult)(0xFFFFFFFA);

    CUTFFileSystem* object = new CUTFFileSystem();
    if (header.NodeSize != UTF_NODE12 && header.NodeSize != UTF_NODE2C)
    {
        object->Release();
        *out = nullptr;
        return (Genresult)(0xFFFFFFFA);
    }
    object->m_Walker = new UTFWalker(header.NodeSize == UTF_NODE2C);

    object->SetFileHandle(map->File);
    map->File = INVALID_HANDLE_VALUE;
    object->SetMappingHandle(map->Mapping);
    object->SetMappedView(map->View);
    object->SetMappedSize(map->Size);
    object->SetMappedPos(map->Pos);
    map->Mapping = nullptr;
    map->View = nullptr;
    object->SetOwnPath(desc->Path, nullptr);
    object->SetAccessFlags(desc->Access);
    if (!object->m_Walker->InitializeArchiveView(object->GetFileHandle(), object->GetMappedView(), object->GetMappedSize()))
    {
        object->Release();
        *out = nullptr;
        return (Genresult)(0xFFFFFFFA);
    }
    *out = static_cast<IFileSystem*>(object);
    return GR_OK;
}

Genresult CUTFFileSystem::CloneAtNode(FileSystemDesc* desc, void** created)
{
    UTFWalker* activeW = ActiveWalker();
    if (activeW == nullptr)
        return GR_GENERIC;
    char dest[0x105] = {};
    ResolvePath(dest, desc->Path,
           0x104);
    const unsigned long extra = desc->Size == offsetof(FileSystemDesc, MemBuffer) ? desc->FindHandle : 0xFFFFFFFF;
    UTFHandle* found =
        activeW->Open(dest, (unsigned long)(RootHandle()), extra);
    if (found == nullptr)
        return GR_GENERIC;

    CUTFFileSystem* child = new CUTFFileSystem();
    *created = static_cast<IFileSystem*>(child);
    child->SetOwnPath(desc->Path, found);
    if (child->m_ParentFileSystem != this)
    {
        child->m_ParentFileSystem = this;
        AddRef();
    }
    CUTFFileSystem* topmost = this;
    while (topmost->m_ParentFileSystem != nullptr)
        topmost = topmost->m_ParentFileSystem;
    if (child->m_ArchiveOwner != topmost)
    {
        child->m_ArchiveOwner = topmost;
        topmost->AddRef();
    }
    child->SetAccessFlags(m_AccessFlags & desc->Access);
    return GR_OK;
}

int DACOM_API CUTFFileSystem::GetCurrentPath(unsigned long maxChars, char* out)
{
    if (m_ParentFileSystem == nullptr)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    m_LastError = 0;
    return CopyClampedPathSuffix(out, maxChars, m_OwnPath + m_OwnPathPrefix);
}

void DACOM_API CUTFFileSystem::GetFileSysPath(char* out, unsigned long maxChars)
{
    long count = (long)(std::strlen(m_OwnPath)) + 1;
    if ((long)(maxChars) < count)
        count = (long)(maxChars);
    if (count > 0 && out != nullptr)
        std::memcpy(out, m_OwnPath, (size_t)(count));
}

int DACOM_API CUTFFileSystem::ResolvePath(char* dest, const char* src, unsigned long destChars)
{
    return JoinRoot(m_CurrentPath, src,
                    dest, (long)(destChars));
}

int DACOM_API CUTFFileSystem::OpenNode(const char* name)
{
    UTFHandle* root = RootHandle();
    UTFWalker* activeW = ActiveWalker();
    if (root == nullptr || !root->IsDirectory() || activeW == nullptr)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }

    char dest[0x105];
    if (ResolvePath(dest, name,
               0x104) == 0)
    {
        m_LastError = ERROR_BAD_PATHNAME;
        return 0;
    }

    UTFHandle* opened =
        activeW->Open(dest, (unsigned long)(RootHandle()), 0xFFFFFFFF);
    if (opened == nullptr)
    {
        m_LastError = ERROR_BAD_PATHNAME;
        return 0;
    }

    if (m_OpenNodeHandle != nullptr)
        activeW->CloseHandle(m_OpenNodeHandle);
    m_OpenNodeHandle = opened;
    // len >= 1 after a successful join.
    const size_t len = std::strlen(dest);
    std::memcpy(m_CurrentPath, dest, len + 1);
    if (!IsJoinSeparator(m_CurrentPath[len - 1]))
    {
        m_CurrentPath[len] = '\\';
        m_CurrentPath[len + 1] = '\0';
    }
    return 1;
}

UTFHandle* CUTFFileSystem::ResolveHandle(unsigned long handle) const
{
    if (handle == 0)
        return RootHandle();
    return UTFWalker::HandleFromValue(handle);
}

unsigned long DACOM_API CUTFFileSystem::GetSize(unsigned long handle, unsigned long* /*HighOut*/)
{
    UTFHandle* utfHandle = ResolveHandle(handle);
    if (utfHandle == nullptr)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0xFFFFFFFF;
    }
    return utfHandle->Size();
}

int DACOM_API CUTFFileSystem::SeekFile(unsigned long handle, unsigned long offLow, unsigned long*,
                     unsigned long origin)
{
    UTFHandle* utfHandle = ResolveHandle(handle);
    if (utfHandle == nullptr)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return -1;
    }
    const unsigned long size = utfHandle->Size();
    unsigned long newPos = offLow;
    if (origin == FILE_CURRENT)
        newPos = utfHandle->Position + offLow;
    else if (origin == FILE_END)
        newPos = size - offLow;
    if (newPos > size)
        return -1;
    utfHandle->Position = newPos;
    return (int)(newPos);
}

int DACOM_API CUTFFileSystem::GetFileTimes(unsigned long handle, FILETIME* creationOut, FILETIME* accessOut,
                     FILETIME* writeOut)
{
    UTFWalker* activeW = ActiveWalker();
    if (activeW == nullptr)
    {
        m_LastError = ERROR_INVALID_HANDLE;
        return 0;
    }
    UTFHandle* utfHandle = ResolveHandle(handle);
    if (utfHandle == nullptr)
    {
        m_LastError = ERROR_INVALID_HANDLE;
        return 0;
    }
    activeW->GetFileTimes((unsigned long)(utfHandle),
                          creationOut,
                          accessOut,
                          writeOut);
    return 1;
}

int DACOM_API CUTFFileSystem::GetPathAttributes(const char* path)
{
    UTFWalker* activeW = ActiveWalker();
    if (activeW == nullptr)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    char dest[0x105];
    if (ResolvePath(dest, path, 0x104) == 0)
    {
        m_LastError = ERROR_BAD_PATHNAME;
        return 0;
    }
    const int attributes =
        activeW->GetAttributes(dest, (unsigned long)(RootHandle()));
    if (attributes == -1)
    {
        m_LastError = ERROR_BAD_PATHNAME;
        return 0;
    }
    return attributes;
}

int DACOM_API CUTFFileSystem::GetFilePosition(unsigned long handle, unsigned long* highOut)
{
    if (m_ParentFileSystem == nullptr || handle == 0)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    const int result = m_ParentFileSystem->GetFilePosition(handle, highOut);
    if (result == -1)
        m_LastError = (unsigned long)(m_ParentFileSystem->GetFileSystemError());
    return result;
}

int DACOM_API CUTFFileSystem::CloseFile(unsigned long handle)
{
    if (handle == 0xFFFFFFFF)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    UTFWalker* activeW = ActiveWalker();
    if (activeW == nullptr)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    std::list<UTFHandle*>::iterator token = FindMapToken(handle);
    if (token != m_MapTokens.end())
    {
        m_MapTokens.erase(token);
        return 1;
    }
    UTFHandle* utfHandle = nullptr;
    if (activeW->IsValidHandle(handle))
        utfHandle = UTFWalker::HandleFromValue(handle);
    if (utfHandle == nullptr)
    {
        // The message names m_ArchiveOwner's or the own m_OwnPath.
        char message[0x2000];
        const char* path = m_ArchiveOwner != nullptr ? m_ArchiveOwner->m_OwnPath : m_OwnPath;
        _snprintf(message, sizeof(message), "attempting to close invalid handle (%s)", path);
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\DOSFile\\ReadFile\\BaseUTF.cpp",
              0x29B, message);
        m_LastError = ERROR_INVALID_HANDLE;
        return 0;
    }
    return activeW->CloseHandle(utfHandle) ? 1 : 0;
}

int DACOM_API CUTFFileSystem::Read(unsigned long handle, void* buffer, unsigned long size,
                   unsigned long* bytesRead, unsigned long /*Extra*/)
{
    if (buffer == nullptr || size == 0)
    {
        m_LastError = 0x57;
        return 0;
    }
    UTFHandle* utfHandle = ResolveHandle(handle);
    if (utfHandle == nullptr)
    {
        m_LastError = ERROR_INVALID_HANDLE;
        return 0;
    }
    CUTFFileSystem* archive = m_ArchiveOwner;
    if (archive == nullptr)
    {
        archive = this;
        AddRef();
        Release();
    }
    if ((archive->GetFileHandle() == INVALID_HANDLE_VALUE && archive->GetMappedView() == nullptr) ||
        archive->m_Walker == nullptr)
    {
        m_LastError = 0x1E;
        return 0;
    }
    const unsigned long dataSection = ReadUTFDword(archive->m_Walker->GetView(), 0x24);
    const unsigned long position = utfHandle->Position;
    const unsigned long fileOff = dataSection + utfHandle->DataOffset() + position;
    unsigned long end = position + size;
    const unsigned long handleSize = utfHandle->Size();
    if (end > handleSize)
        end = handleSize;
    utfHandle->Position = end;
    unsigned long count = end - position;
    if (fileOff > archive->GetMappedSize())
    {
        m_LastError = 0x1E;
        return 0;
    }
    if (count > archive->GetMappedSize() - fileOff)
        count = archive->GetMappedSize() - fileOff;
    std::memcpy(buffer, static_cast<const char*>(archive->GetMappedView()) + fileOff, count);
    archive->SetMappedPos(fileOff + count);
    if (count == 0)
    {
        m_LastError = 0x1E;
        return 0;
    }
    *bytesRead = count;
    return 1;
}

int DACOM_API CUTFFileSystem::CreateMapping(unsigned long fileKey, unsigned long, unsigned long protect,
                     unsigned long, unsigned long, unsigned long)
{
    if (protect != PAGE_READONLY || m_ArchiveOwner == nullptr || m_ArchiveOwner->GetMappedView() == nullptr ||
        m_ArchiveOwner->m_Walker == nullptr)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return -1;
    }
    UTFHandle* utfHandle = nullptr;
    if (fileKey == 0)
        utfHandle = m_OwnRootHandle;
    else
        utfHandle = UTFWalker::HandleFromValue(fileKey);
    if (utfHandle == nullptr)
    {
        m_LastError = ERROR_INVALID_HANDLE;
        return -1;
    }
    m_MapTokens.push_back(utfHandle);
    return (int)((unsigned long)(&m_MapTokens.back()));
}

int DACOM_API CUTFFileSystem::MapFileView(unsigned long token, unsigned long access, unsigned long,
                     unsigned long offLow, unsigned long byteCount)
{
    if (access != FILE_MAP_READ)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    std::list<UTFHandle*>::iterator found = FindMapToken(token);
    if (found == m_MapTokens.end())
    {
        m_LastError = ERROR_INVALID_HANDLE;
        return -1;
    }
    UTFWalker* activeW = ActiveWalker();
    if (activeW == nullptr)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    UTFHandle* utfHandle = *found;
    if (utfHandle == nullptr)
    {
        m_LastError = ERROR_INVALID_HANDLE;
        return 0;
    }
    if (m_ArchiveOwner == nullptr || m_ArchiveOwner->GetMappedView() == nullptr)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    if (byteCount > utfHandle->Size() - offLow)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    const unsigned long dataSection = ReadUTFDword(activeW->GetView(), 0x24);
    const unsigned long fileOff = dataSection + utfHandle->DataOffset();
    return (int)(
        (unsigned long)(static_cast<const char*>(m_ArchiveOwner->GetMappedView())) +
        fileOff + offLow);
}

std::list<UTFHandle*>::iterator CUTFFileSystem::FindMapToken(unsigned long value)
{
    std::list<UTFHandle*>::iterator it = m_MapTokens.begin();
    while (it != m_MapTokens.end())
    {
        if ((unsigned long)(&*it) == value)
            return it;
        ++it;
    }
    return m_MapTokens.end();
}

int DACOM_API CUTFFileSystem::UnmapFileView(unsigned long)
{
    if (m_ArchiveOwner != nullptr)
        return 1;
    m_LastError = ERROR_ACCESS_DENIED;
    return 0;
}

int DACOM_API CUTFFileSystem::OpenByDesc(FileSystemDesc* desc)
{
    UTFWalker* activeW = ActiveWalker();
    if (activeW == nullptr)
    {
        m_LastError = ERROR_FILE_NOT_FOUND;
        return -1;
    }
    UTFHandle* opened = nullptr;
    if (m_OpenNodeHandle != nullptr)
    {
        const unsigned long extra = desc->Size == offsetof(FileSystemDesc, MemBuffer) ? desc->FindHandle : 0xFFFFFFFF;
        opened = activeW->Open(desc->Path, (unsigned long)(m_OpenNodeHandle),
                               extra);
    }
    else
    {
        char dest[0x105];
        if (ResolvePath(dest,
                   desc->Path, 0x104) == 0)
        {
            m_LastError = ERROR_BAD_PATHNAME;
            return -1;
        }
        const unsigned long extra = desc->Size == offsetof(FileSystemDesc, MemBuffer) ? desc->FindHandle : 0xFFFFFFFF;
        opened = activeW->Open(dest, (unsigned long)(RootHandle()), extra);
    }
    if (opened == nullptr)
    {
        m_LastError = ERROR_FILE_NOT_FOUND;
        return -1;
    }
    return (int)((unsigned long)(opened));
}

int DACOM_API CUTFFileSystem::GetParentFileSystem(IFileSystem** out)
{
    *out = m_ParentFileSystem;
    if (m_ParentFileSystem != nullptr)
        m_ParentFileSystem->AddRef();
    return 0;
}

int DACOM_API CUTFFileSystem::SetEndOfFile(unsigned long)
{
    m_LastError = ERROR_ACCESS_DENIED;
    return 0;
}

int DACOM_API CUTFFileSystem::FindFirst(const char* pattern, WIN32_FIND_DATAA* findData)
{
    UTFWalker* activeW = ActiveWalker();
    if (activeW == nullptr)
    {
        m_LastError = ERROR_FILE_NOT_FOUND;
        return -1;
    }
    WIN32_FIND_DATAA* out = findData;
    int result = -1;
    if (m_OpenNodeHandle != nullptr)
        result = activeW->FindFirst(pattern, out,
                                    (unsigned long)(m_OpenNodeHandle));
    else
    {
        char dest[0x105];
        if (ResolvePath(dest, pattern, 0x104) == 0)
        {
            m_LastError = ERROR_BAD_PATHNAME;
            return -1;
        }
        result = activeW->FindFirst(dest, out, (unsigned long)(m_OwnRootHandle));
    }
    if (result == -1)
        m_LastError = activeW->GetLastError();
    return result;
}

int DACOM_API CUTFFileSystem::FindNext(unsigned long handle, WIN32_FIND_DATAA* findData)
{
    UTFWalker* activeW = ActiveWalker();
    if (activeW == nullptr)
    {
        m_LastError = ERROR_FILE_NOT_FOUND;
        return 0;
    }
    const int result =
        activeW->FindNext(handle, findData);
    if (result == 0)
        m_LastError = activeW->GetLastError();
    return result;
}

int DACOM_API CUTFFileSystem::FindClose(unsigned long handle)
{
    UTFWalker* activeW = ActiveWalker();
    if (activeW == nullptr)
    {
        m_LastError = ERROR_FILE_NOT_FOUND;
        return 0;
    }
    const int result = activeW->FindClose(handle);
    if (result == 0)
        m_LastError = activeW->GetLastError();
    return result;
}
