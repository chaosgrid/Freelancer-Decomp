// CFileSystemBase: the shared part of the three file systems (reference count, root path,
// the mapped file of an opened instance, the nested child and the IFileSystem slots they
// share).
//
// Retail: ReadFile.dll.

#include "ReadFileInternal.h"

#include <cstring>
#include <map>

void CopyPath(char* dest, unsigned long destChars, const char* source)
{
    if (dest == nullptr || destChars == 0)
        return;
    dest[0] = '\0';
    if (source == nullptr)
        return;
    std::strncpy(dest, source, destChars - 1);
    dest[destChars - 1] = '\0';
}

int CopyClampedPathSuffix(char* out, unsigned long maxChars, const char* source)
{
    unsigned long count = (unsigned long)(std::strlen(source));
    if (count <= 2)
        count = 2;
    if (count >= maxChars)
        count = maxChars;
    if (count == 0)
        return 0;
    std::memcpy(out, source, count);
    out[count - 1] = '\0';
    return (int)(count - 1);
}

bool IsJoinSeparator(char value)
{
    return value == '\\' || value == '/';
}

int JoinRoot(const char* root, const char* rel, char* out, long outChars)
{
    if (outChars <= 2)
        return 0;

    // Absolute (leading separator or drive colon) -> strncpy.
    if (rel[0] != '\0' && (IsJoinSeparator(rel[0]) || rel[1] == ':'))
    {
        std::strncpy(out, rel, (size_t)(outChars));
        out[outChars - 1] = '\0';
        return 1;
    }

    // Copy Root, failing once OutChars - 1 characters are used.
    long length = 0;
    char value = root[0];
    while (value != '\0')
    {
        if (length >= outChars - 1)
            return 0;
        out[length] = value;
        value = root[length + 1];
        length = length + 1;
    }

    // Ensure one separator after the root (even for an empty root).
    char* cursor = out + length;
    if (cursor == out || !IsJoinSeparator(cursor[-1]))
    {
        *cursor = '\\';
        cursor = cursor + 1;
    }

    // Drop one leading ".\"; every leading ".." pops one directory.
    if (rel[0] == '.')
    {
        if (IsJoinSeparator(rel[1]))
            rel = rel + 2;
        while (rel[0] == '.' && rel[1] == '.')
        {
            if (cursor - out <= 2)
                return 0;
            cursor = cursor - 2;
            while (!IsJoinSeparator(*cursor))
            {
                if (cursor == out)
                    return 0;
                cursor = cursor - 1;
            }
            rel = rel + 2 + (IsJoinSeparator(rel[2]) ? 1 : 0);
        }
    }

    // Ensure the separator again (the pop lands ON one).
    if (cursor == out || !IsJoinSeparator(cursor[-1]))
    {
        *cursor = '\\';
        cursor = cursor + 1;
    }

    // strncpy the tail into what is left, or terminate here.
    const long remaining = (long)((out + outChars) - cursor);
    if (remaining > 1)
    {
        std::strncpy(cursor, rel, (size_t)(remaining));
        out[outChars - 1] = '\0';
        return 1;
    }
    *cursor = '\0';
    return 1;
}

CFileSystemBase::CFileSystemBase() : m_RefCount(1), m_NestedChild(nullptr), m_PathPrefix(0)
{
    std::memset(m_RootPath, 0, sizeof(m_RootPath));
    m_FileHandle = INVALID_HANDLE_VALUE;
    m_MappingHandle = nullptr;
    m_MappedView = nullptr;
    m_MappedSize = 0;
    m_MappedPos = 0;
    m_LastError = 0;
    m_AccessFlags = 0;
    m_FileInstance = 0;
    InitializeCriticalSection(&Lock);
}

CFileSystemBase::~CFileSystemBase()
{
    CloseMappedFile();
    DeleteCriticalSection(&Lock);
}

void CFileSystemBase::AttachNestedChild(IFileSystem* child)
{
    if (m_NestedChild == child)
        return;
    if (m_NestedChild != nullptr)
    {
        m_NestedChild->Release();
        m_NestedChild = nullptr;
    }
    m_NestedChild = child;
    if (m_NestedChild != nullptr)
        m_NestedChild->AddRef();
}

unsigned long CFileSystemBase::NestedHandle(unsigned long handle) const
{
    if (handle != 0)
        return handle;
    return (unsigned long)(m_FileHandle);
}

void CFileSystemBase::CopyNestedLastError()
{
    if (m_NestedChild != nullptr)
        m_LastError = (unsigned long)(m_NestedChild->GetFileSystemError());
    else
        m_LastError = GetLastError();
}

Genresult DACOM_API CFileSystemBase::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(Iids::g_FileSystem, iid) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    IFileSystem* face = this;
    face->AddRef();
    *out = face;
    return GR_OK;
}

unsigned long DACOM_API CFileSystemBase::AddRef()
{
    m_RefCount = m_RefCount + 1;
    return m_RefCount;
}

unsigned long DACOM_API CFileSystemBase::Release()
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

int DACOM_API CFileSystemBase::CloseFile(unsigned long handle)
{
    const unsigned long current = (unsigned long)(m_FileHandle);
    if (handle == 0 || handle == current)
    {
        m_LastError = ERROR_INVALID_HANDLE;
        return 0;
    }
    if (m_NestedChild != nullptr)
    {
        const int result = m_NestedChild->CloseFile(handle);
        if (result == 0)
            m_LastError = (unsigned long)(m_NestedChild->GetFileSystemError());
        return result;
    }
    if (DropMapToken(handle) != 0)
        return 1;
    DosOpenFile* open = FindOpenFile(handle);
    if (open == nullptr)
    {
        m_LastError = ERROR_INVALID_HANDLE;
        return 0;
    }
    CloseOneOpenFile(handle);
    return 1;
}

int DACOM_API CFileSystemBase::Read(unsigned long handle, void* buffer, unsigned long size,
                   unsigned long* bytesRead, unsigned long extra)
{
    if (m_NestedChild != nullptr)
    {
        const int result =
            m_NestedChild->Read(NestedHandle(handle), buffer, size, bytesRead, extra);
        if (result == 0)
            m_LastError = (unsigned long)(m_NestedChild->GetFileSystemError());
        return result;
    }
    DosOpenFile* open = FindOpenFile(handle);
    if (open == nullptr)
        return (int)(size);
    unsigned long got = 0;
    if (open->View != nullptr)
    {
        if (open->Pos < open->Size)
        {
            got = size;
            if (got > open->Size - open->Pos)
                got = open->Size - open->Pos;
            std::memcpy(buffer, static_cast<const char*>(open->View) + open->Pos, got);
            open->Pos = open->Pos + got;
        }
    }
    else
    {
        DWORD readCount = size;
        if (ReadFile(open->File, buffer, size, &readCount, nullptr) != 0)
            got = readCount;
    }
    *bytesRead = got;
    if (got != size)
    {
        m_LastError = 0xFFFFFFFF;
        return 0;
    }
    return 1;
}

int DACOM_API CFileSystemBase::Write(unsigned long, const void*, unsigned long, unsigned long*,
                     const void*)
{
    m_LastError = ERROR_ACCESS_DENIED;
    return 0;
}

int DACOM_API CFileSystemBase::GetOverlappedResult(unsigned long, unsigned long, unsigned long, unsigned long)
{
    m_LastError = ERROR_ACCESS_DENIED;
    return 0;
}

int DACOM_API CFileSystemBase::SeekFile(unsigned long handle, unsigned long offLow, unsigned long* offHighOut,
                     unsigned long origin)
{
    if (m_NestedChild != nullptr)
    {
        const int result = m_NestedChild->SeekFile(NestedHandle(handle), offLow, offHighOut, origin);
        if (result == -1)
            m_LastError = (unsigned long)(m_NestedChild->GetFileSystemError());
        return result;
    }
    unsigned long* highPtr = offHighOut;
    unsigned long high = 0;
    if (highPtr != nullptr)
        high = *highPtr;
    else if ((long)(offLow) < 0)
        high = 0xFFFFFFFF;
    unsigned long long target = ((unsigned long long)(high) << 32) | offLow;
    if (origin == FILE_CURRENT)
    {
        unsigned long currentHigh = 0;
        const unsigned long currentLow = (unsigned long)(
            GetFilePosition(handle, &currentHigh));
        target = target + (((unsigned long long)(currentHigh) << 32) | currentLow);
    }
    else if (origin == FILE_END)
    {
        // The original reads the high dword from an uninitialised stack slot that only a
        // successful GetFileSize writes; this version starts it at 0.
        unsigned long sizeHigh = 0;
        const unsigned long sizeLow =
            GetSize(handle, &sizeHigh);
        target = (((unsigned long long)(sizeHigh) << 32) | sizeLow) - target;
    }
    const unsigned long newLow = (unsigned long)(target);
    const unsigned long newHigh = (unsigned long)(target >> 32);

    DosOpenFile* open = FindOpenFile(handle);
    if (open == nullptr || open->View == nullptr)
    {
        m_LastError = 0xFFFFFFFF;
        return -1;
    }
    open->Pos = newLow;
    if (newLow == 0xFFFFFFFF)
    {
        m_LastError = 0xFFFFFFFF;
        return -1;
    }
    if (highPtr != nullptr)
        *highPtr = newHigh;
    return (int)(newLow);
}

int DACOM_API CFileSystemBase::SetEndOfFile(unsigned long)
{
    m_LastError = ERROR_ACCESS_DENIED;
    return 0;
}

unsigned long DACOM_API CFileSystemBase::GetSize(unsigned long handle, unsigned long* highOut)
{
    unsigned long result = 0;
    if (m_NestedChild != nullptr)
        result = m_NestedChild->GetSize(NestedHandle(handle), highOut);
    else
        result = GetFileSize((HANDLE)(NestedHandle(handle)),
                             highOut);
    if (result == 0xFFFFFFFF)
        CopyNestedLastError();
    return result;
}

int DACOM_API CFileSystemBase::LockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                     unsigned long)
{
    m_LastError = ERROR_ACCESS_DENIED;
    return 1;
}

int DACOM_API CFileSystemBase::UnlockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                     unsigned long)
{
    m_LastError = ERROR_ACCESS_DENIED;
    return 1;
}

int DACOM_API CFileSystemBase::GetFileTimes(unsigned long handle, FILETIME* creationOut, FILETIME* accessOut,
                     FILETIME* writeOut)
{
    int result = 0;
    if (m_NestedChild != nullptr)
        result = m_NestedChild->GetFileTimes(NestedHandle(handle), creationOut, accessOut, writeOut);
    else
        result = GetFileTime((HANDLE)(NestedHandle(handle)),
                             creationOut,
                             accessOut,
                             writeOut);
    if (result == 0)
        CopyNestedLastError();
    return result;
}

int DACOM_API CFileSystemBase::SetFileTimes(unsigned long, unsigned long, unsigned long, unsigned long)
{
    m_LastError = ERROR_ACCESS_DENIED;
    return 0;
}

int DACOM_API CFileSystemBase::CreateMapping(unsigned long fileKey, unsigned long security, unsigned long protect, unsigned long maxSizeHigh,
                     unsigned long maxSizeLow, unsigned long name)
{
    if (m_NestedChild != nullptr)
    {
        const int result = m_NestedChild->CreateMapping(NestedHandle(fileKey), security, protect, maxSizeHigh, maxSizeLow, name);
        if (result == 0)
            m_LastError = (unsigned long)(m_NestedChild->GetFileSystemError());
        return result;
    }
    if ((m_AccessFlags & READFILE_GENERIC_WRITE) != 0)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    DosOpenFile* open = FindOpenFile(fileKey);
    if (open == nullptr)
    {
        m_LastError = ERROR_INVALID_HANDLE;
        return 0;
    }
    DosMapToken* token = new DosMapToken();
    token->Open = open;
    m_MapTokens.push_back(token);
    return (int)(token);
}

int DACOM_API CFileSystemBase::MapFileView(unsigned long token, unsigned long access, unsigned long offHigh,
                     unsigned long offLow, unsigned long byteCount)
{
    if (m_NestedChild != nullptr)
    {
        const int result = m_NestedChild->MapFileView(token, access, offHigh, offLow, byteCount);
        if (result == 0)
            CopyNestedLastError();
        return result;
    }
    if (access != FILE_MAP_READ)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    DosMapToken* found = nullptr;
    const unsigned long count = (unsigned long)(m_MapTokens.size());
    for (unsigned long index = 0; index < count; ++index)
    {
        if ((unsigned long)(m_MapTokens[index]) == token)
        {
            found = m_MapTokens[index];
            break;
        }
    }
    if (found == nullptr)
    {
        m_LastError = ERROR_INVALID_HANDLE;
        return -1;
    }
    DosOpenFile* open = found->Open;
    if (open == nullptr)
    {
        m_LastError = ERROR_INVALID_HANDLE;
        return 0;
    }
    if (open->View == nullptr)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    if (byteCount > open->Size - offLow)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    return (int)(static_cast<char*>(open->View) + offLow);
}

int DACOM_API CFileSystemBase::CreateNode(const char*, unsigned long)
{
    m_LastError = ERROR_ACCESS_DENIED;
    return 0;
}

int DACOM_API CFileSystemBase::RemoveNode(unsigned long)
{
    m_LastError = ERROR_ACCESS_DENIED;
    return 0;
}

int DACOM_API CFileSystemBase::GetCurrentPath(unsigned long maxChars, char* out)
{
    if (m_FileInstance != 0)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    const int copied = CopyClampedPathSuffix(out, maxChars, m_RootPath + m_PathPrefix);
    if (copied != 0)
        return copied;
    if (m_NestedChild != nullptr)
    {
        m_LastError = (unsigned long)(m_NestedChild->GetFileSystemError());
        return 0;
    }
    m_LastError = GetLastError();
    return 0;
}

int DACOM_API CFileSystemBase::OpenNode(const char* name)
{
    if (m_FileInstance != 0)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    char resolved[0x105];
    if (JoinRoot(m_RootPath, name, resolved, 0x104) == 0)
    {
        m_LastError = ERROR_BAD_PATHNAME;
        return 0;
    }
    const DWORD attr = GetFileAttributesA(resolved);
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY) == 0)
    {
        m_LastError = ERROR_BAD_PATHNAME;
        return 0;
    }
    // Len >= 1: a successful join always holds one character.
    const size_t len = std::strlen(resolved);
    std::memcpy(m_RootPath, resolved, len + 1);
    if (!IsJoinSeparator(m_RootPath[len - 1]))
    {
        m_RootPath[len] = '\\';
        m_RootPath[len + 1] = '\0';
    }
    return 1;
}

int DACOM_API CFileSystemBase::RemoveFile(unsigned long)
{
    m_LastError = ERROR_ACCESS_DENIED;
    return 0;
}

int DACOM_API CFileSystemBase::CopyFileTo(unsigned long, unsigned long, unsigned long)
{
    m_LastError = ERROR_ACCESS_DENIED;
    return 0;
}

int DACOM_API CFileSystemBase::MoveFileTo(unsigned long, unsigned long)
{
    m_LastError = ERROR_ACCESS_DENIED;
    return 0;
}

int DACOM_API CFileSystemBase::GetPathAttributes(const char* relPath)
{
    const char* name = relPath;
    if (m_FileInstance != 0 || name == nullptr)
    {
        m_LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    char resolved[0x105];
    if (JoinRoot(m_RootPath, name, resolved, 0x104) == 0)
    {
        m_LastError = ERROR_BAD_PATHNAME;
        return 0;
    }
    const DWORD attr = GetFileAttributesA(resolved);
    if (attr == INVALID_FILE_ATTRIBUTES)
        CopyNestedLastError();
    return (int)(attr);
}

int DACOM_API CFileSystemBase::SetPathAttributes(unsigned long, unsigned long)
{
    m_LastError = ERROR_ACCESS_DENIED;
    return 0;
}

int DACOM_API CFileSystemBase::OpenByDesc(FileSystemDesc* desc)
{
    if (desc == nullptr)
        return (int)((unsigned long)(m_FileHandle));
    if (m_FileInstance != 0 || desc->Path == nullptr)
    {
        m_LastError = ERROR_FILE_NOT_FOUND;
        return -1;
    }

    char resolved[0x105];
    if (JoinRoot(m_RootPath, desc->Path, resolved, 0x104) == 0)
    {
        m_LastError = ERROR_FILE_NOT_FOUND;
        return -1;
    }
    const DWORD attr = GetFileAttributesA(resolved);
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY) != 0)
    {
        m_LastError = ERROR_FILE_NOT_FOUND;
        return -1;
    }
    const HANDLE opened = InsertWin32File(resolved, desc);
    if (opened == INVALID_HANDLE_VALUE)
    {
        m_LastError = ERROR_FILE_NOT_FOUND;
        return -1;
    }
    return (int)((unsigned long)(opened));
}

int DACOM_API CFileSystemBase::GetFilePosition(unsigned long handle, unsigned long* highOut)
{
    if (m_NestedChild != nullptr)
        return m_NestedChild->GetFilePosition(NestedHandle(handle), highOut);
    if (highOut != 0)
        *highOut = 0;
    DosOpenFile* open = FindOpenFile(handle);
    if (open == nullptr || open->View == nullptr)
    {
        m_LastError = 0xFFFFFFFF;
        return -1;
    }
    return (int)(open->Pos);
}

void DACOM_API CFileSystemBase::GetFileSysPath(char* out, unsigned long maxChars)
{
    long count = (long)(std::strlen(m_RootPath)) + 1;
    if ((long)(maxChars) < count)
        count = (long)(maxChars);
    if (count <= 0 || out == nullptr)
        return;
    std::memcpy(out, m_RootPath, (size_t)(count));
    if (m_PathPrefix != 0 && count > (long)(m_PathPrefix))
    {
        out[m_PathPrefix] = '\0';
        return;
    }
    out[count - 1] = '\0';
}

int DACOM_API CFileSystemBase::GetParentFileSystem(IFileSystem** out)
{
    *out = m_NestedChild;
    if (m_NestedChild != nullptr)
        m_NestedChild->AddRef();
    return 0;
}

int DACOM_API CFileSystemBase::InvokeLockedCallback(unsigned long arg0, unsigned long callback, unsigned long arg1)
{
    if (m_NestedChild != nullptr)
        return m_NestedChild->InvokeLockedCallback(arg0, callback, arg1);
    typedef int(__stdcall* FLockedCallFn)(unsigned long, unsigned long);
    EnterCriticalSection(&Lock);
    const int result = ((FLockedCallFn)(callback))(arg0, arg1);
    LeaveCriticalSection(&Lock);
    return result;
}

int DACOM_API CFileSystemBase::ResolvePath(char* dest, const char* src, unsigned long destChars)
{
    return JoinRoot(m_RootPath + m_PathPrefix, src,
                    dest, (long)(destChars));
}

void CFileSystemBase::CloseMappedFile()
{
    if (m_NestedChild != nullptr)
    {
        m_NestedChild->CloseFile(NestedHandle(0));
        m_NestedChild->Release();
        m_NestedChild->Release();
        m_NestedChild = nullptr;
    }
    else
    {
        if (static_cast<const void*>(this) == static_cast<const void*>(g_DosFactory))
        {
            g_DosRootLock = nullptr;
            g_DosFactory = nullptr;
        }
        CloseAllOpenFiles();
    }
    m_FileHandle = INVALID_HANDLE_VALUE;
    m_MappingHandle = nullptr;
    m_MappedView = nullptr;
    m_MappedSize = 0;
    m_MappedPos = 0;
}

HANDLE CFileSystemBase::InsertWin32File(const char* path, const FileSystemDesc* desc)
{
    const HANDLE file = CreateFileA(path, desc->Access, desc->ShareMode,
                                    (LPSECURITY_ATTRIBUTES)(desc->Security),
                                    desc->Creation, desc->Flags,
                                    (HANDLE)(desc->TemplateFile));
    if (file == INVALID_HANDLE_VALUE)
        return INVALID_HANDLE_VALUE;

    const unsigned long key = (unsigned long)(file);
    if (m_OpenFiles.find(key) != m_OpenFiles.end())
        return INVALID_HANDLE_VALUE;
    DosOpenFile* open = new DosOpenFile();
    open->File = file;
    open->Mapping = nullptr;
    open->View = nullptr;
    open->Size = 0;
    open->Pos = 0;
    m_OpenFiles[key] = open;
    if (file == nullptr)
        return file;

    open->Mapping = CreateFileMappingA(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (open->Mapping != nullptr)
    {
        open->Size = GetFileSize(file, nullptr);
        open->View = MapViewOfFile(open->Mapping, FILE_MAP_READ, 0, 0, open->Size);
        open->Pos = 0;
    }
    return file;
}

bool CFileSystemBase::OpenWin32File(const char* path, const FileSystemDesc* desc)
{
    const HANDLE opened = InsertWin32File(path, desc);
    if (opened == INVALID_HANDLE_VALUE)
        return false;
    AdoptCurrentFile(opened);
    return true;
}

DosOpenFile* CFileSystemBase::FindOpenFile(unsigned long handle)
{
    unsigned long key = handle;
    if (key == 0)
        key = (unsigned long)(m_FileHandle);
    if (key == 0 || key == 0xFFFFFFFF)
        return nullptr;
    std::map<unsigned long, DosOpenFile*>::iterator it = m_OpenFiles.find(key);
    if (it == m_OpenFiles.end())
        return nullptr;
    return it->second;
}

void CFileSystemBase::AdoptCurrentFile(HANDLE opened)
{
    m_FileHandle = opened;
    DosOpenFile* open = FindOpenFile((unsigned long)(opened));
    if (open == nullptr)
    {
        m_MappingHandle = nullptr;
        m_MappedView = nullptr;
        m_MappedSize = 0;
        m_MappedPos = 0;
        return;
    }
    SyncCurrentFromOpen(open);
}

void CFileSystemBase::SyncCurrentFromOpen(const DosOpenFile* open)
{
    if (open == nullptr || open->File != m_FileHandle)
        return;
    m_MappingHandle = open->Mapping;
    m_MappedView = open->View;
    m_MappedSize = open->Size;
    m_MappedPos = open->Pos;
}

int CFileSystemBase::DropMapToken(unsigned long token)
{
    const unsigned long count = (unsigned long)(m_MapTokens.size());
    for (unsigned long index = 0; index < count; ++index)
    {
        if ((unsigned long)(m_MapTokens[index]) == token)
        {
            delete m_MapTokens[index];
            m_MapTokens.erase(m_MapTokens.begin() + (int)(index));
            return 1;
        }
    }
    return 0;
}

void CFileSystemBase::ReleaseOpenFile(DosOpenFile* open)
{
    if (open == nullptr)
        return;
    if (open->View != nullptr)
    {
        UnmapViewOfFile(open->View);
        open->View = nullptr;
    }
    open->Size = 0;
    open->Pos = 0;
    if (open->Mapping != nullptr)
    {
        CloseHandle(open->Mapping);
        open->Mapping = nullptr;
    }
    if (open->File != INVALID_HANDLE_VALUE)
    {
        CloseHandle(open->File);
        open->File = INVALID_HANDLE_VALUE;
    }
    delete open;
}

void CFileSystemBase::DetachTokensFromOpen(const DosOpenFile* open)
{
    const unsigned long count = (unsigned long)(m_MapTokens.size());
    for (unsigned long index = 0; index < count; ++index)
    {
        if (m_MapTokens[index]->Open == open)
            m_MapTokens[index]->Open = nullptr;
    }
}

void CFileSystemBase::CloseOneOpenFile(unsigned long handle)
{
    std::map<unsigned long, DosOpenFile*>::iterator it = m_OpenFiles.find(handle);
    if (it == m_OpenFiles.end())
        return;
    DosOpenFile* open = it->second;
    DetachTokensFromOpen(open);
    m_OpenFiles.erase(it);
    ReleaseOpenFile(open);
}

void CFileSystemBase::CloseAllOpenFiles()
{
    const unsigned long tokenCount = (unsigned long)(m_MapTokens.size());
    for (unsigned long index = 0; index < tokenCount; ++index)
        delete m_MapTokens[index];
    m_MapTokens.clear();

    std::map<unsigned long, DosOpenFile*>::iterator it = m_OpenFiles.begin();
    while (it != m_OpenFiles.end())
    {
        ReleaseOpenFile(it->second);
        it = m_OpenFiles.erase(it);
    }
}
