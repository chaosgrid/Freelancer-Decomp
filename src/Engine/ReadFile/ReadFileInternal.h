// The file subsystem's internal declarations: the module's constants and globals, the
// helpers more than one of its sources uses, the UTF and DOS records, and the classes
// (UTFWalker, CFileSystemBase with CDosFileSystem, CUTFFileSystem and CMemFileSystem,
// CSearchPathInstance and the factories). Only ReadFile's own sources include it. The
// shared functions are defined in the source of their main user: the path helpers in
// FileSystemBase.cpp, InvokeDosRootLockedCall in MemFileSystem.cpp, ReadUTFDword in
// UTFWalker.cpp; the globals in ReadFile.cpp.
//
// Retail: ReadFile.dll.

#pragma once

#include "ReadFile/ReadFile.h"

#include <cstring>
#include <list>
#include <map>
#include <vector>

const unsigned long READFILE_GENERIC_READ = 0x80000000;
const unsigned long READFILE_GENERIC_WRITE = 0x40000000;
const unsigned long READFILE_OPEN_EXISTING = 3;

class CDosFileSystem;
extern CDosFileSystem* g_DosFactory;
extern CRITICAL_SECTION* g_DosRootLock;
extern ICOManager* g_Dacom;

int InvokeDosRootLockedCall(unsigned long arg0, unsigned long callback, unsigned long arg1);
void CopyPath(char* dest, unsigned long destChars, const char* source);
int CopyClampedPathSuffix(char* out, unsigned long maxChars, const char* source);
bool IsJoinSeparator(char value);
int JoinRoot(const char* root, const char* rel, char* out, long outChars);

// The UTF archive map: the file, its mapping and view, size and position (default
// {-1, 0, 0, 0, 0}).
struct UTFArchiveMap
{
    HANDLE File;           // -1 when none
    HANDLE Mapping;
    void* View;
    unsigned long Size;
    unsigned long Pos;
};

unsigned long ReadUTFDword(const unsigned char* base, unsigned long offset);

// Handle to an in-place archive record; a null Node marks a released handle.
struct UTFHandle
{
    bool LargeNodes;
    const unsigned char* Node;
    unsigned long Position;

    // The directory flag of the node record.
    bool IsDirectory() const
    {
        if (LargeNodes)
            return ((Node[8] >> 4) & 1) != 0;
        return (ReadUTFDword(Node, 0) >> 31) != 0;
    }

    // The data size of the node record.
    unsigned long Size() const
    {
        return ReadUTFDword(Node, LargeNodes ? 0x1Cu : 0x08u);
    }

    // The data offset of the node record.
    unsigned long DataOffset() const
    {
        return ReadUTFDword(Node, LargeNodes ? 0x10u : 0x04u);
    }
};

// Find cursor, matched record, pattern and remaining record count.
struct UTFFindSlot
{
    const unsigned char* Next;
    const unsigned char* Last;
    char Pattern[0x108];
    unsigned long Remaining;
};

// The first block is embedded; the walker owns and zero-initializes appended blocks.
struct UTFFindBlock
{
    UTFFindBlock* Next;
    UTFFindSlot Slots[4];
};

struct DosOpenFile
{
    HANDLE File;
    HANDLE Mapping;
    void* View;
    unsigned long Size;
    unsigned long Pos;
};

struct DosMapToken
{
    DosOpenFile* Open;
};

// Reads either archive record layout in place. Clones borrow their owner's walker.
class UTFWalker
{
public:
    explicit UTFWalker(bool largeNodes);

    // Destroy owned find blocks; the handle list releases its own nodes.
    ~UTFWalker();

    // The root record's handle.
    UTFHandle* GetRootHandle() const
    {
        return m_RootHandle;
    }

    // The view, i.e. the archive header.
    const unsigned char* GetView() const
    {
        return m_View;
    }

    unsigned long GetLastError() const
    {
        return m_LastError;
    }

    bool InitializeArchiveView(HANDLE file, const void* mapView, unsigned long mapSize);

    // The FILE_ATTRIBUTE_DIRECTORY bit of the record path names, -1 when it is missing.
    int GetAttributes(const char* path, unsigned long baseValue) const;

    // -1 -> false; true when value is the address of a handle in the
    // list (released handles included).
    bool IsValidHandle(unsigned long value) const;

    // -1 -> 0, anything else is taken as a handle address as is.
    static UTFHandle* HandleFromValue(unsigned long value);

    UTFHandle* Open(const char* path, unsigned long baseValue, unsigned long extra);

    // A handle's record = 0 and the free count + 1 (no list or
    // double-release test); always true.
    bool CloseHandle(UTFHandle* handle);

    int FindFirst(const char* pattern, WIN32_FIND_DATAA* out, unsigned long baseValue);

    int FindNext(unsigned long id, WIN32_FIND_DATAA* out);

    // No slot or a free one -> error 6, 0; else free it, 1.
    int FindClose(unsigned long id);

    bool GetFileTimes(unsigned long handleValue, FILETIME* creation, FILETIME* access,
                      FILETIME* write) const;

private:
    bool IsDirectoryRecord(const unsigned char* record) const;

    // The record's name in the string block: large records store its offset directly, small
    // ones in the low 31 bits of their first dword (plus 4).
    const char* RecordName(const unsigned char* record) const;

    // The start record of slots 6 and 9: handle 0 and -1 mean the root record, a handle
    // whose record is null (released) falls back to the root record too.
    const unsigned char* ResolveBase(unsigned long baseValue) const;

    const unsigned char* FindChild(const char* name, const unsigned char* directory) const;

    const unsigned char* WalkPath(const unsigned char* node, const char* path) const;

    UTFHandle* AllocHandle(const unsigned char* node);

    // id - 1 (unsigned) walks one block per 4; a chain that ends first gives null (id 0 runs
    // off the chain).
    UTFFindSlot* SlotFromID(unsigned long id);

    void AdvanceSlot(UTFFindSlot* slot) const;

    bool m_LargeNodes;
    const unsigned char* m_View;
    UTFHandle* m_RootHandle;
    const char* m_Strings;
    std::list<UTFHandle> m_Handles;
    unsigned long m_FreeCount;
    UTFFindBlock m_FirstBlock;
    unsigned long m_LastError;
    FILETIME m_ArchiveTimes[3];         // creation / access / write (small-node walker only)
};

class CNamedFactory : public IComponentFactory
{
public:
    explicit CNamedFactory(const char* registeredName)
        : m_Name(registeredName), m_RefCount(1)
    {
    }

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;

    unsigned long DACOM_API AddRef() override;

    unsigned long DACOM_API Release() override;

    virtual ~CNamedFactory() {}

protected:
    const char* m_Name;

private:
    unsigned long m_RefCount;
};

class CFileSystemBase : public IFileSystem
{
public:
    CFileSystemBase();

    virtual ~CFileSystemBase();

    void AttachNestedChild(IFileSystem* child);

    unsigned long NestedHandle(unsigned long handle) const;

    void CopyNestedLastError();

    // Knows only "1.11_IFileSystem"; hit -> AddRef + *out = this; miss -> *out = 0, -3.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;

    unsigned long DACOM_API AddRef() override;

    unsigned long DACOM_API Release() override;

    int DACOM_API CloseFile(unsigned long handle) override;

    int DACOM_API Read(unsigned long handle, void* buffer, unsigned long size,
                       unsigned long* bytesRead, unsigned long extra) override;

    // m_LastError=5, return 0.
    int DACOM_API Write(unsigned long, const void*, unsigned long, unsigned long*,
                         const void*) override;
    // m_LastError=5, return 0.
    int DACOM_API GetOverlappedResult(unsigned long, unsigned long, unsigned long, unsigned long) override;
    int DACOM_API SeekFile(unsigned long handle, unsigned long offLow, unsigned long* offHighOut,
                         unsigned long origin) override;
    // m_LastError=5, return 0 (UTF and MEM override).
    int DACOM_API SetEndOfFile(unsigned long) override;

    unsigned long DACOM_API GetSize(unsigned long handle, unsigned long* highOut) override;
    int DACOM_API LockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override;
    int DACOM_API UnlockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override;
    int DACOM_API GetFileTimes(unsigned long handle, FILETIME* creationOut, FILETIME* accessOut,
                         FILETIME* writeOut) override;
    // m_LastError=5, return 0.
    int DACOM_API SetFileTimes(unsigned long, unsigned long, unsigned long, unsigned long) override;
    int DACOM_API CreateMapping(unsigned long fileKey, unsigned long security, unsigned long protect, unsigned long maxSizeHigh,
                         unsigned long maxSizeLow, unsigned long name) override;
    int DACOM_API MapFileView(unsigned long token, unsigned long access, unsigned long offHigh,
                         unsigned long offLow, unsigned long byteCount) override;

    // Always 1; does not call UnmapViewOfFile.
    int DACOM_API UnmapFileView(unsigned long) override
    {
        return 1;
    }
    int DACOM_API FindFirst(const char*, WIN32_FIND_DATAA*) override
    {
        return -1;
    }
    int DACOM_API FindNext(unsigned long, WIN32_FIND_DATAA*) override
    {
        return 0;
    }
    int DACOM_API FindClose(unsigned long) override
    {
        return 0;
    }
    // m_LastError=5, return 0.
    int DACOM_API CreateNode(const char*, unsigned long) override;
    // m_LastError=5, return 0.
    int DACOM_API RemoveNode(unsigned long) override;

    int DACOM_API GetCurrentPath(unsigned long maxChars, char* out) override;

    int DACOM_API OpenNode(const char* name) override;

    // m_LastError=5, return 0.
    int DACOM_API RemoveFile(unsigned long) override;
    // m_LastError=5, return 0.
    int DACOM_API CopyFileTo(unsigned long, unsigned long, unsigned long) override;
    // m_LastError=5, return 0.
    int DACOM_API MoveFileTo(unsigned long, unsigned long) override;
    int DACOM_API GetPathAttributes(const char* relPath) override;
    // m_LastError=5, return 0.
    int DACOM_API SetPathAttributes(unsigned long, unsigned long) override;
    int DACOM_API GetFileSystemError() override
    {
        return (int)(m_LastError);
    }
    int DACOM_API OpenByDesc(FileSystemDesc* desc) override;
    int DACOM_API GetFilePosition(unsigned long handle, unsigned long* highOut) override;

    void DACOM_API GetFileSysPath(char* out, unsigned long maxChars) override;
    int DACOM_API GetAccessFlags() override
    {
        return (int)(m_AccessFlags);
    }
    // *out = m_NestedChild (no out check), AddRef it when set, return 0.
    int DACOM_API GetParentFileSystem(IFileSystem** out) override;
    int DACOM_API FailOperation90(unsigned long, unsigned long) override
    {
        // Always fails.
        return (int)(0xFFFFFFFF);
    }
    int DACOM_API FailOperation94(unsigned long, unsigned long) override
    {
        // Always fails (one body with FailOperation90 in the original).
        return (int)(0xFFFFFFFF);
    }
    int DACOM_API FailOperation98(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override
    {
        // Always fails.
        return (int)(0xFFFFFFFF);
    }
    int DACOM_API FailOperation9C(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override
    {
        // Always fails (one body with FailOperation98 in the original).
        return (int)(0xFFFFFFFF);
    }
    int DACOM_API InvokeLockedCallback(unsigned long arg0, unsigned long callback, unsigned long arg1) override;
    int DACOM_API ResolvePath(char* dest, const char* src, unsigned long destChars) override;

    void CloseMappedFile();

    HANDLE InsertWin32File(const char* path, const FileSystemDesc* desc);

    bool OpenWin32File(const char* path, const FileSystemDesc* desc);

    DosOpenFile* FindOpenFile(unsigned long handle);

    void AdoptCurrentFile(HANDLE opened);

    void SyncCurrentFromOpen(const DosOpenFile* open);

    int DropMapToken(unsigned long token);

    void ReleaseOpenFile(DosOpenFile* open);

    void DetachTokensFromOpen(const DosOpenFile* open);

    // The hit path of CloseFile, which has already rejected the current file handle, so the
    // entry is never the current file.
    void CloseOneOpenFile(unsigned long handle);

    void CloseAllOpenFiles();

    HANDLE GetFileHandle() const { return m_FileHandle; }
    void SetFileHandle(HANDLE value) { m_FileHandle = value; }
    void SetMappingHandle(HANDLE value) { m_MappingHandle = value; }
    void* GetMappedView() const { return m_MappedView; }
    void SetMappedView(void* value) { m_MappedView = value; }
    unsigned long GetMappedSize() const { return m_MappedSize; }
    void SetMappedSize(unsigned long value) { m_MappedSize = value; }
    void SetMappedPos(unsigned long value) { m_MappedPos = value; }
    void SetAccessFlags(unsigned long value) { m_AccessFlags = value; }
    void SetFileInstance(unsigned long value) { m_FileInstance = value; }
    // Copies the path into the root path, and the root has no sealed prefix.
    void SetRootFromPath(const char* path)
    {
        std::strncpy(m_RootPath, path, 0x108);
        m_PathPrefix = 0;
    }

protected:
    unsigned long m_RefCount;
    char m_RootPath[264];
    IFileSystem* m_NestedChild;
    unsigned long m_PathPrefix;

public:
    CRITICAL_SECTION Lock;

protected:
    HANDLE m_FileHandle;
    HANDLE m_MappingHandle;
    void* m_MappedView;
    unsigned long m_MappedSize;
    unsigned long m_MappedPos;
    unsigned long m_LastError;
    unsigned long m_AccessFlags;
    // 1 once this instance is bound to one file (or to a nested
    // parent file); CDosFileSystem::CreateInstance refuses to run on such an instance.
    unsigned long m_FileInstance;
    std::map<unsigned long, DosOpenFile*> m_OpenFiles;
    std::vector<DosMapToken*> m_MapTokens;
};

class CDosFileSystem final : public CFileSystemBase
{
public:
    // A fresh instance's root is "\".
    CDosFileSystem();

    // Single exit: *instance = created; every early failure leaves created = 0.
    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;

private:
    void AdoptDirectoryRoot(const char* path);

    Genresult CreateOnSingleton(FileSystemDesc* fsDesc, void** created);

    Genresult CreateRelative(FileSystemDesc* fsDesc, void** created);
public:
    // OpenNode is CFileSystemBase::OpenNode.

    int DACOM_API FindFirst(const char* pattern, WIN32_FIND_DATAA* findData) override;
    int DACOM_API FindNext(unsigned long handle, WIN32_FIND_DATAA* findData) override;
    int DACOM_API FindClose(unsigned long handle) override;
};

class CUTFFileSystem final : public CFileSystemBase
{
public:
    CUTFFileSystem();

    ~CUTFFileSystem() override;

    // The walker every walker-backed method uses: m_ArchiveOwner's m_Walker, else the own
    // m_Walker.
    UTFWalker* ActiveWalker() const;

    // This object's root handle: the own walker's root handle, else m_OwnRootHandle (a
    // clone's node).
    UTFHandle* RootHandle() const;

    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;

private:
    void SetOwnPath(const char* path, UTFHandle* handle);

    static Genresult OpenArchiveFromDesc(FileSystemDesc* desc, const char* openPath,
                                         IDataBuffer* dataBuffer, void** created);

    static Genresult OpenArchive(FileSystemDesc* desc, UTFArchiveMap* map, void** out);

    Genresult CloneAtNode(FileSystemDesc* desc, void** created);

public:
    int DACOM_API GetCurrentPath(unsigned long maxChars, char* out) override;

    // Signed clamp. No terminator fix-up when maxChars cuts the path.
    void DACOM_API GetFileSysPath(char* out, unsigned long maxChars) override;

    // CFileSystemBase::ResolvePath's body with m_CurrentPath as the root.
    int DACOM_API ResolvePath(char* dest, const char* src, unsigned long destChars) override;

    int DACOM_API OpenNode(const char* name) override;

    UTFHandle* ResolveHandle(unsigned long handle) const;

    // No handle -> m_LastError=5, -1; else the handle's size.
    unsigned long DACOM_API GetSize(unsigned long handle, unsigned long* /*highOut*/) override;
    int DACOM_API SeekFile(unsigned long handle, unsigned long offLow, unsigned long*,
                         unsigned long origin) override;
    int DACOM_API GetFileTimes(unsigned long handle, FILETIME* creationOut, FILETIME* accessOut,
                         FILETIME* writeOut) override;
    int DACOM_API GetPathAttributes(const char* path) override;
    int DACOM_API GetFilePosition(unsigned long handle, unsigned long* highOut) override;

    int DACOM_API CloseFile(unsigned long handle) override;

    int DACOM_API Read(unsigned long handle, void* buffer, unsigned long size,
                       unsigned long* bytesRead, unsigned long /*extra*/) override;
    int DACOM_API CreateMapping(unsigned long fileKey, unsigned long, unsigned long protect,
                         unsigned long, unsigned long, unsigned long) override;
    int DACOM_API MapFileView(unsigned long token, unsigned long access, unsigned long,
                         unsigned long offLow, unsigned long byteCount) override;

    // The m_MapTokens entry whose payload address is value.
    std::list<UTFHandle*>::iterator FindMapToken(unsigned long value);

    // 1 if there is an m_ArchiveOwner, else error 5 / 0.
    int DACOM_API UnmapFileView(unsigned long) override;

    int DACOM_API OpenByDesc(FileSystemDesc* desc) override;

    // *out = m_ParentFileSystem (no out check), AddRef it when set, return 0.
    int DACOM_API GetParentFileSystem(IFileSystem** out) override;
    int DACOM_API InvokeLockedCallback(unsigned long arg0, unsigned long callback, unsigned long arg1) override
    {
        return m_ParentFileSystem->InvokeLockedCallback(arg0, callback, arg1);
    }
    int DACOM_API SetEndOfFile(unsigned long) override;
    int DACOM_API FindFirst(const char* pattern, WIN32_FIND_DATAA* findData) override;
    int DACOM_API FindNext(unsigned long handle, WIN32_FIND_DATAA* findData) override;
    int DACOM_API FindClose(unsigned long handle) override;

private:
    // m_OwnPath: the path this object was created from (desc->Path, "\" for the factory),
    // m_OwnPathPrefix: its length / the clone's prefix, m_CurrentPath: the current path
    // OpenNode keeps.
    char m_OwnPath[264];
    unsigned long m_OwnPathPrefix;
    char m_CurrentPath[264];
    UTFHandle* m_OpenNodeHandle;       // the handle OpenNode last opened
    CUTFFileSystem* m_ArchiveOwner;     // AddRef'd
    CUTFFileSystem* m_ParentFileSystem; // AddRef'd
    UTFWalker* m_Walker;               // archives only
    UTFHandle* m_OwnRootHandle;        // a clone's node handle (owner's walker)
    std::list<UTFHandle*> m_MapTokens; // MapFileView tokens
};

class CMemFileSystem final : public CFileSystemBase
{
public:
    class CMemDataBuffer final : public IDataBuffer
    {
    public:
        explicit CMemDataBuffer(CMemFileSystem* ownerIn) : m_Owner(ownerIn) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            return m_Owner->QueryInterface(iid, out);
        }
        unsigned long DACOM_API AddRef() override { return m_Owner->AddRef(); }
        unsigned long DACOM_API Release() override { return m_Owner->Release(); }
        // The owner's view and allocation size. No argument checks.
        Genresult DACOM_API GetBuffer(void** outPtr, unsigned long* outSize) override
        {
            *outPtr = m_Owner->GetMappedView();
            *outSize = m_Owner->m_AllocSize;
            return GR_OK;
        }

    private:
        CMemFileSystem* m_Owner;
    };

    CMemFileSystem()
        : CFileSystemBase(), m_Inner(this), m_AllocSize(0), m_MemFlags(0), m_Access(0), m_LogicalSize(0)
    {
    }

    ~CMemFileSystem() override;

    // "1.11_IFileSystem" resolves to this, "1.11_IDataBuffer" to m_Inner.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;

    // No null check of instance.
    Genresult DACOM_API CreateInstance(ComponentDesc*, void** instance) override;
    int DACOM_API GetAccessFlags() override
    {
        return (int)(m_Access);
    }
    Genresult InitializeFromDescriptor(FileSystemDesc* desc);

    // Owned (flags & 1) -> VirtualFree(MEM_RELEASE) when flags & 4, else
    // free(); the view is released without a null test and cleared in every path.
    void ReleaseMemBuffer();

    // The stubs below return 0 and leave m_LastError alone.
    int DACOM_API CloseFile(unsigned long) override { return 0; }
    int DACOM_API UnmapFileView(unsigned long) override { return 0; }
    int DACOM_API RemoveNode(unsigned long) override { return 0; }

    int DACOM_API OpenNode(const char*) override { return 0; }
    int DACOM_API RemoveFile(unsigned long) override { return 0; }
    int DACOM_API GetPathAttributes(const char*) override { return 0; }
    int DACOM_API CreateNode(const char*, unsigned long) override { return 0; }

    int DACOM_API GetCurrentPath(unsigned long, char*) override { return 0; }
    int DACOM_API MoveFileTo(unsigned long, unsigned long) override { return 0; }
    int DACOM_API SetPathAttributes(unsigned long, unsigned long) override { return 0; }
    int DACOM_API GetFileSystemError() override { return 0; }

    int DACOM_API OpenByDesc(FileSystemDesc*) override { return -1; }
    int DACOM_API InvokeLockedCallback(unsigned long arg0, unsigned long callback, unsigned long arg1) override
    {
        return InvokeDosRootLockedCall(arg0, callback, arg1);
    }
    int DACOM_API ResolvePath(char* destArg, const char* srcArg,
                         unsigned long destCharsArg) override;

    // *out = 0 (no out check), return -1.
    int DACOM_API GetParentFileSystem(IFileSystem** out) override;
    int DACOM_API GetFilePosition(unsigned long handle, unsigned long* highOut) override;

    // A real write, not the base failure stub.
    int DACOM_API Write(unsigned long handle, const void* buffer, unsigned long size,
                         unsigned long* bytesWritten, const void* positionOverride) override;
    int DACOM_API SetEndOfFile(unsigned long) override;
    int DACOM_API GetOverlappedResult(unsigned long, unsigned long, unsigned long, unsigned long) override
    {
        return 0;
    }
    int DACOM_API LockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override
    {
        return 1;
    }
    int DACOM_API UnlockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override
    {
        return 1;
    }
    int DACOM_API GetFileTimes(unsigned long, FILETIME*, FILETIME*, FILETIME*) override
    {
        return 0;
    }
    int DACOM_API SetFileTimes(unsigned long, unsigned long, unsigned long, unsigned long) override
    {
        return 0;
    }
    int DACOM_API CreateMapping(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long, unsigned long) override
    {
        return 0;
    }
    int DACOM_API MapFileView(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override
    {
        return 0;
    }
    int DACOM_API CopyFileTo(unsigned long, unsigned long, unsigned long) override
    {
        return 0;
    }

    int DACOM_API Read(unsigned long handle, void* buffer, unsigned long size,
                       unsigned long* bytesRead, unsigned long extra) override;

    unsigned long DACOM_API GetSize(unsigned long handle, unsigned long* highOut) override;
    int DACOM_API SeekFile(unsigned long handle, unsigned long offLow, unsigned long* offHighOut,
                         unsigned long origin) override;

private:
    CMemDataBuffer m_Inner;
    unsigned long m_AllocSize;
    unsigned long m_MemFlags;
    unsigned long m_Access;
    unsigned long m_LogicalSize;
};

class CMemFactory final : public CNamedFactory
{
public:
    CMemFactory() : CNamedFactory("FileSystem") {}

    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;
};

// Ordered child file systems searched for an instance request.
class CSearchPathInstance final : public ISearchPath
{
public:
    CSearchPathInstance() : m_RefCount(1), m_ChildCount(0)
    {
        std::memset(m_PathText, 0, sizeof(m_PathText));
    }

    // The vector frees itself here.
    ~CSearchPathInstance();

    // "1.11_ISearchPath" and "1.11_IComponentFactory" both resolve to this.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;

    unsigned long DACOM_API AddRef() override;

    unsigned long DACOM_API Release() override;

    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;

    int DACOM_API SetPath(const char* pathList) override;

    int SplitSearchPath(char* str, int depth);

    void OpenSearchPathSlot(size_t slot, char* segment);

    // Copy m_PathText.
    int DACOM_API GetPath(char* dest, unsigned long maxChars) override;

    // Slots are released from the last to the first.
    void ReleaseChildren();

private:
    unsigned long m_RefCount;
    char m_PathText[0x108];
    std::vector<IFileSystem*> m_Children; // slot count = size()
    int m_ChildCount;
};

class CSearchPathFactory final : public CNamedFactory
{
public:
    CSearchPathFactory() : CNamedFactory("SearchPath") {}

    // Case-sensitive name compare.
    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;
};
