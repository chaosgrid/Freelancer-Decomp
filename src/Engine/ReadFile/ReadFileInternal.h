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

// The UTF archive map: a local of LAB_06b72990 and the object's +4..+0x14 (FUN_06b71420
// default {-1, 0, 0, 0, 0}).
struct UTFArchiveMap
{
    HANDLE file;           // +0x00  -1 when none
    HANDLE mapping;        // +0x04
    void* view;            // +0x08
    unsigned long size;    // +0x0C
    unsigned long pos;     // +0x10
};

unsigned long ReadUTFDword(const unsigned char* base, unsigned long offset);

// Handle to an in-place archive record; a null Node marks a released handle.
struct UTFHandle
{
    bool m_Node2C;
    const unsigned char* m_Node;   // +0x04
    unsigned long m_Position;      // +0x08

    // Slot 1: 06b73e50 (byte [node+8] >> 4 & 1) / 06b73e90 (node[0] >> 31).
    bool IsDirectory() const
    {
        if (m_Node2C)
            return ((m_Node[8] >> 4) & 1) != 0;
        return (ReadUTFDword(m_Node, 0) >> 31) != 0;
    }

    // Slot 2: 06b73e30 (node +0x1c) / 06b73e70 (node +8).
    unsigned long Size() const
    {
        return ReadUTFDword(m_Node, m_Node2C ? 0x1Cu : 0x08u);
    }

    // Slot 3: 06b73e40 (node +0x10) / 06b73e80 (node +4).
    unsigned long DataOffset() const
    {
        return ReadUTFDword(m_Node, m_Node2C ? 0x10u : 0x04u);
    }
};

// Find cursor, matched record, pattern and remaining record count.
// Retail size 0x114.
struct UTFFindSlot
{
    const unsigned char* next;
    const unsigned char* last;
    char pattern[0x108];
    unsigned long remaining;
};

// The first block is embedded; the walker owns and zero-initializes appended blocks.
// Retail size 0x454.
struct UTFFindBlock
{
    UTFFindBlock* next;
    UTFFindSlot slots[4];
};

struct DosOpenFile
{
    HANDLE file;
    HANDLE mapping;
    void* view;
    unsigned long size;
    unsigned long pos;
};

struct DosMapToken
{
    DosOpenFile* open;
};

// Reads either archive record layout in place. Clones borrow their owner's walker.
class UTFWalker
{
public:
    explicit UTFWalker(bool node2CIn);

    // Destroy owned find blocks; the handle list releases its own nodes.
    ~UTFWalker();

    // Slot 0: LAB_06b714c0 ([+8]) / LAB_06b71f40 ([+0xc]).
    UTFHandle* GetRootHandle() const
    {
        return m_RootHandle;
    }

    // Slot 1: LAB_06b714d0: the view (+4), i.e. the archive header.
    const unsigned char* GetView() const
    {
        return m_View;
    }

    // Slot 2: LAB_06b714e0: +0x474.
    unsigned long GetLastError() const
    {
        return m_LastError;
    }

    bool InitializeArchiveView(HANDLE file, const void* mapView, unsigned long mapSize);

    // Slot 6: LAB_06b71640 / LAB_06b720f0 (Path, Handle). Directory bit of the record the
    // path names (0x2C: byte [rec+8] & 0x10; 0x0C: bit 31 << 4), -1 when it is missing.
    int GetAttributes(const char* path, unsigned long baseValue) const;

    // Slot 7: LAB_06b717a0: -1 -> false; true when Value is the address of a handle in the
    // list (released handles included).
    bool IsValidHandle(unsigned long value) const;

    // Slot 8: LAB_06b71790: -1 -> 0, anything else is taken as a handle address as is.
    static UTFHandle* HandleFromValue(unsigned long value);

    UTFHandle* Open(const char* path, unsigned long baseValue, unsigned long extra);

    // Slot 10: LAB_06b719b0: a handle's record = 0 and the free count + 1 (no list or
    // double-release test); always true.
    bool CloseHandle(UTFHandle* handle);

    int FindFirst(const char* pattern, WIN32_FIND_DATAA* out, unsigned long baseValue);

    int FindNext(unsigned long id, WIN32_FIND_DATAA* out);

    // Slot 13: LAB_06b71dd0 (both walkers): no slot or a free one -> 6, 0; else free it, 1.
    int FindClose(unsigned long id);

    bool GetFileTimes(unsigned long handleValue, FILETIME* creation, FILETIME* access,
                      FILETIME* write) const;

private:
    bool IsDirectoryRecord(const unsigned char* record) const;

    // 0x2C: string block + rec[+4]; 0x0C: string block + (rec[0] & 0x7fffffff) + 4.
    const char* RecordName(const unsigned char* record) const;

    // The start record of slots 6 and 9: handle 0 and -1 mean the root record, a handle
    // whose record is null (released) falls back to the root record too.
    const unsigned char* ResolveBase(unsigned long baseValue) const;

    const unsigned char* FindChild(const char* name, const unsigned char* directory) const;

    const unsigned char* WalkPath(const unsigned char* node, const char* path) const;

    UTFHandle* AllocHandle(const unsigned char* node);

    // FUN_06b73ea0 and its inline copies: id - 1 (unsigned) walks one block per 4; a chain
    // that ends first gives null (id 0 runs off the chain).
    UTFFindSlot* SlotFromID(unsigned long id);

    void AdvanceSlot(UTFFindSlot* slot) const;

    bool m_Node2C;
    const unsigned char* m_View;        // +0x04
    UTFHandle* m_RootHandle;           // +0x08 (0x2C) / +0x0C (0x0C)
    const char* m_Strings;              // +0x0C (0x2C) / +0x08 (0x0C)
    std::list<UTFHandle> m_Handles;    // +0x10 (list, count +0x18)
    unsigned long m_FreeCount;          // +0x1C
    UTFFindBlock m_FirstBlock;         // +0x20
    unsigned long m_LastError;          // +0x474
    FILETIME m_ArchiveTimes[3];         // +0x478 / +0x480 / +0x488 (0x0C walker only)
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

    // LAB_06b74060 (UTF, table 06b79204) / LAB_06b770a0 (DOS, table 06b792c0): one-entry
    // {"1.11_IFileSystem", 0} table; hit -> AddRef + *Out = this; miss -> *Out = 0, -3.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;

    unsigned long DACOM_API AddRef() override;

    unsigned long DACOM_API Release() override;

    int DACOM_API CloseFile(unsigned long handle) override;

    int DACOM_API Read(unsigned long handle, void* buffer, unsigned long size,
                       unsigned long* bytesRead, unsigned long extra) override;

    // DOS LAB_06b75e70 / UTF LAB_06b73d50: m_LastError=5, return 0.
    int DACOM_API Write(unsigned long, const void*, unsigned long, unsigned long*,
                         const void*) override;
    // DOS LAB_06b75e90 / UTF LAB_06b73d40: m_LastError=5, return 0.
    int DACOM_API GetOverlappedResult(unsigned long, unsigned long, unsigned long, unsigned long) override;
    int DACOM_API SeekFile(unsigned long handle, unsigned long offLow, unsigned long* offHighOut,
                         unsigned long origin) override;
    // DOS LAB_06b75e50: m_LastError=5, return 0 (UTF and MEM override).
    int DACOM_API SetEndOfFile(unsigned long) override;

    unsigned long DACOM_API GetSize(unsigned long handle, unsigned long* highOut) override;
    int DACOM_API LockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override;
    int DACOM_API UnlockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override;
    int DACOM_API GetFileTimes(unsigned long handle, FILETIME* creationOut, FILETIME* accessOut,
                         FILETIME* writeOut) override;
    // DOS LAB_06b75e90 / UTF LAB_06b73d40: m_LastError=5, return 0.
    int DACOM_API SetFileTimes(unsigned long, unsigned long, unsigned long, unsigned long) override;
    int DACOM_API CreateMapping(unsigned long fileKey, unsigned long a2, unsigned long a3, unsigned long a4,
                         unsigned long a5, unsigned long a6) override;
    int DACOM_API MapFileView(unsigned long token, unsigned long access, unsigned long a3,
                         unsigned long offLow, unsigned long byteCount) override;

    // DOS LAB_06b75350: always 1. Does not UnmapViewOfFile.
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
    // DOS LAB_06b75ef0 / UTF LAB_06b73d20: m_LastError=5, return 0.
    int DACOM_API CreateNode(const char*, unsigned long) override;
    // DOS LAB_06b75e50 / UTF LAB_06b73d10: m_LastError=5, return 0.
    int DACOM_API RemoveNode(unsigned long) override;

    int DACOM_API GetCurrentPath(unsigned long maxChars, char* out) override;

    int DACOM_API OpenNode(const char* name) override;

    // DOS LAB_06b75e50 / UTF LAB_06b73d10: m_LastError=5, return 0.
    int DACOM_API RemoveFile(unsigned long) override;
    // DOS LAB_06b75ed0 / UTF LAB_06b73d30: m_LastError=5, return 0.
    int DACOM_API CopyFileTo(unsigned long, unsigned long, unsigned long) override;
    // DOS LAB_06b75ef0 / UTF LAB_06b73d20: m_LastError=5, return 0.
    int DACOM_API MoveFileTo(unsigned long, unsigned long) override;
    int DACOM_API GetPathAttributes(const char* relPath) override;
    // DOS LAB_06b75ef0 / UTF LAB_06b73d20: m_LastError=5, return 0.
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
    // DOS LAB_06b75e20: *Out = +0x120 (no Out check), AddRef it when set, return 0.
    int DACOM_API GetParentFileSystem(IFileSystem** out) override;
    int DACOM_API FailOperation90(unsigned long, unsigned long) override
    {
        // LAB_06b776a0: always fails.
        return (int)(0xFFFFFFFF);
    }
    int DACOM_API FailOperation94(unsigned long, unsigned long) override
    {
        // LAB_06b776a0 (shared with FailOperation90).
        return (int)(0xFFFFFFFF);
    }
    int DACOM_API FailOperation98(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override
    {
        // LAB_06b776b0: always fails.
        return (int)(0xFFFFFFFF);
    }
    int DACOM_API FailOperation9C(unsigned long, unsigned long, unsigned long, unsigned long,
                         unsigned long) override
    {
        // LAB_06b776b0 (shared with FailOperation98).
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

    // The hit path of FUN_06b74bf0. CloseFile has already rejected
    // the current handle +0x130, so the entry is never the current file.
    void CloseOneOpenFile(unsigned long handle);

    void CloseAllOpenFiles();

    // The DOS root factory's lock serializes the locked callbacks of every file system.
    CRITICAL_SECTION& GetMutableLock() { return m_Lock; }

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

private:
    unsigned long m_RefCount;

protected:
    char m_RootPath[264];

private:
    IFileSystem* m_NestedChild;

protected:
    unsigned long m_PathPrefix;

private:
    CRITICAL_SECTION m_Lock;

protected:
    HANDLE m_FileHandle;
    HANDLE m_MappingHandle;
    void* m_MappedView;
    unsigned long m_MappedSize;
    unsigned long m_MappedPos;
    unsigned long m_LastError;
    unsigned long m_AccessFlags;
    // Retail DOS +0x128: 1 once this instance is bound to one file (or to a nested
    // parent file); CDosFileSystem::CreateInstance refuses to run on such an instance.
    unsigned long m_FileInstance;

private:
    std::map<unsigned long, DosOpenFile*> m_OpenFiles;
    std::vector<DosMapToken*> m_MapTokens;
};

class CDosFileSystem final : public CFileSystemBase
{
public:
    // FUN_06b74b20 (DOS part): a fresh instance's root is "\".
    CDosFileSystem();

    // LAB_06b74470. Single exit: *Instance = Created; every early failure leaves Created = 0.
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override;

private:
    void AdoptDirectoryRoot(const char* path);

    Genresult CreateOnSingleton(FileSystemDesc* fsDesc, void** created);

    Genresult CreateRelative(Aggdesc* desc, void** created);
public:
    // OpenNode (+0x60) is CFileSystemBase::OpenNode = LAB_06b756b0.

    int DACOM_API FindFirst(const char* pattern, WIN32_FIND_DATAA* findData) override;
    int DACOM_API FindNext(unsigned long handle, WIN32_FIND_DATAA* findData) override;
    int DACOM_API FindClose(unsigned long handle) override;
};

class CUTFFileSystem final : public CFileSystemBase
{
public:
    CUTFFileSystem();

    ~CUTFFileSystem() override;

    // The walker every walker-backed slot uses: +0x230's +0x238, else the own +0x238.
    UTFWalker* ActiveWalker() const;

    // This object's root handle: the own walker's slot 0, else +0x23c (a clone's node).
    UTFHandle* RootHandle() const;

    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override;

private:
    void SetOwnPath(const char* path, UTFHandle* handle);

    static Genresult OpenArchiveFromDesc(FileSystemDesc* desc, const char* openPath,
                                         IDataBuffer* dataBuffer, void** created);

    static Genresult OpenArchive(FileSystemDesc* desc, UTFArchiveMap* map, void** out);

    Genresult CloneAtNode(FileSystemDesc* desc, void** created);

public:
    int DACOM_API GetCurrentPath(unsigned long maxChars, char* out) override;

    // UTF LAB_06b73c70: signed clamp. No terminator fix-up when MaxChars cuts the path.
    void DACOM_API GetFileSysPath(char* out, unsigned long maxChars) override;

    // UTF LAB_06b73130: FUN_06b75420's body with the root = the current path +0x128.
    int DACOM_API ResolvePath(char* dest, const char* src, unsigned long destChars) override;

    int DACOM_API OpenNode(const char* name) override;

    UTFHandle* ResolveHandle(unsigned long handle) const;

    // UTF LAB_06b72e90: no handle -> m_LastError=5, -1; else the handle's size (slot 2).
    unsigned long DACOM_API GetSize(unsigned long handle, unsigned long* /*HighOut*/) override;
    int DACOM_API SeekFile(unsigned long handle, unsigned long offLow, unsigned long*,
                         unsigned long origin) override;
    int DACOM_API GetFileTimes(unsigned long handle, FILETIME* creationOut, FILETIME* accessOut,
                         FILETIME* writeOut) override;
    int DACOM_API GetPathAttributes(const char* path) override;
    int DACOM_API GetFilePosition(unsigned long handle, unsigned long* highOut) override;

    int DACOM_API CloseFile(unsigned long handle) override;

    int DACOM_API Read(unsigned long handle, void* buffer, unsigned long size,
                       unsigned long* bytesRead, unsigned long /*Extra*/) override;
    int DACOM_API CreateMapping(unsigned long fileKey, unsigned long, unsigned long protect,
                         unsigned long, unsigned long, unsigned long) override;
    int DACOM_API MapFileView(unsigned long token, unsigned long access, unsigned long,
                         unsigned long offLow, unsigned long byteCount) override;

    // The +0x240 token whose payload address is Value.
    std::list<UTFHandle*>::iterator FindMapToken(unsigned long value);

    // UTF LAB_06b739e0: 1 if parent UTF at +0x230, else error 5 / 0.
    int DACOM_API UnmapFileView(unsigned long) override;

    int DACOM_API OpenByDesc(FileSystemDesc* desc) override;

    // UTF LAB_06b73cc0: *Out = +0x234 (no Out check), AddRef it when set, return 0.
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
    // +0x20: the path this object was created from (Desc->Path, "\" for the factory),
    // +0x124: its length / the clone's prefix, +0x128: the current path OpenNode keeps.
    char m_OwnPath[264];
    unsigned long m_OwnPathPrefix;
    char m_CurrentPath[264];
    UTFHandle* m_OpenNodeHandle;       // +0x22c, the handle OpenNode last opened
    CUTFFileSystem* m_ArchiveOwner;     // +0x230, AddRef'd
    CUTFFileSystem* m_ParentFileSystem; // +0x234, AddRef'd
    UTFWalker* m_Walker;               // +0x238, archives only
    UTFHandle* m_OwnRootHandle;        // +0x23c, a clone's node handle (owner's walker)
    std::list<UTFHandle*> m_MapTokens; // +0x240, Slot3C tokens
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
        // LAB_06b772a0 (slot 3 of the inner vtable 06b792e0, this = MEM+4): buffer [MEM+8],
        // size [MEM+0xC]. No argument checks.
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

    // LAB_06b77a50, table 06b79398: {"1.11_IFileSystem", 0}, {"1.11_IDataBuffer", 4}, null.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;

    // LAB_06b77290: no null check of Instance.
    Genresult DACOM_API CreateInstance(Aggdesc*, void** instance) override;
    int DACOM_API GetAccessFlags() override
    {
        return (int)(m_Access);
    }
    Genresult InitializeFromDescriptor(FileSystemDesc* desc);

    // FUN_06b77250: owned (flags & 1) -> VirtualFree(MEM_RELEASE) when flags & 4, else
    // free(); the view (+8) is released without a null test and cleared in every path.
    void ReleaseMemBuffer();

    // MEM (table 06b792f0) LAB_06b775b0: +0x10 / +0x44 / +0x50 / +0x58 / +0x60 /
    // +0x64 / +0x70, and LAB_06b775d0: +0x54 / +0x5C / +0x6C / +0x74, return 0 and leave
    // m_LastError alone (+0x50 comes from the base).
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

    // MEM LAB_06b77690: *Out = 0 (no Out check), return -1.
    int DACOM_API GetParentFileSystem(IFileSystem** out) override;
    int DACOM_API GetFilePosition(unsigned long handle, unsigned long* highOut) override;

    // MEM vtable 06b792f0 +0x18 = LAB_06b77330, not the DOS failure stub.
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

    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override;
};

// Ordered child file systems searched for an instance request.
class CSearchPathInstance final : public ISearchPath
{
public:
    CSearchPathInstance() : m_RefCount(1), m_ChildCount(0)
    {
        std::memset(m_PathText, 0, sizeof(m_PathText));
    }

    // FUN_06b78210. The vector frees itself here.
    ~CSearchPathInstance();

    // LAB_06b78140, table 06b793d8: {"1.11_ISearchPath", 0}, {"1.11_IComponentFactory", 0},
    // null. Both entries resolve to this.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;

    unsigned long DACOM_API AddRef() override;

    unsigned long DACOM_API Release() override;

    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override;

    int DACOM_API SetPath(const char* pathList) override;

    int SplitSearchPath(char* str, int depth);

    void OpenSearchPathSlot(size_t slot, char* segment);

    // LAB_06b77fc0: copy the path at +4.
    int DACOM_API GetPath(char* dest, unsigned long maxChars) override;

    // Inlined twice in retail: slots are released from the last to the first.
    void ReleaseChildren();

private:
    unsigned long m_RefCount;            // +0x114
    char m_PathText[0x108];              // +0x4
    std::vector<IFileSystem*> m_Children; // +0x10c block, slot count = size()
    int m_ChildCount;                    // +0x110
};

class CSearchPathFactory final : public CNamedFactory
{
public:
    CSearchPathFactory() : CNamedFactory("SearchPath") {}

    // LAB_06b78090: case-sensitive name compare; the object is calloc(0x118) in retail.
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override;
};
