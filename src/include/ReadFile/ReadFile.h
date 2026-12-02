// Public ABI of ReadFile.dll: the DACOM FileSystem component (DOS, UTF and MEM file systems) and
// SearchPath.
//
// Every module that touches game data calls through it; it is declared here and nowhere else
// (docs/cross_dll_protocol.md). FileSystemDesc is the AGGDESC (size 0x30 or 0x34) that
// DALib::OpenData and ReadFile.dll take.
//
// Retail: ReadFile.dll.

#pragma once


#include "DACOM/DACOM.h"

#include <cstddef>
#include <cstring>

// Digital Anvil FileSystem AGGDESC (size 0x30 or 0x34). DALib::OpenData / ReadFile.dll.c.
// FileSystemDesc::m_MemFlags of a "MEM" file system descriptor (FUN_06b777f0).
enum MemFileDescFlag
{
    MEM_DESC_USE_BUFFER = 0x1,    // wrap m_MemBuffer in place instead of allocating a buffer of m_MemSize
    MEM_DESC_OWN_BUFFER = 0x2,    // with MEM_DESC_USE_BUFFER: the file object frees m_MemBuffer on release
};

struct FileSystemDesc
{
    unsigned long m_Size;              // +0x00  0x30 or 0x34
    const char* m_ComponentName;       // +0x04  "FileSystem"
    const char* m_Implementation;      // +0x08  "DOS" / "UTF" / "MEM"
    const char* m_Path;                // +0x0C
    unsigned long m_Access;            // +0x10  GENERIC_READ 0x80000000
    unsigned long m_ShareMode;         // +0x14  FILE_SHARE_READ
    void* m_Security;                  // +0x18
    unsigned long m_Creation;          // +0x1C  OPEN_EXISTING 3
    unsigned long m_Flags;             // +0x20  0x08000080
    void* m_TemplateFile;              // +0x24
    IDAComponent* m_Parent;            // +0x28
    unsigned long m_Extra;             // +0x2C
    unsigned long m_FindHandle;           // +0x30  0xFFFFFFFF when Size==0x34
    void* m_MemBuffer;                 // +0x34  MEM size 0x40 only (FUN_06b777f0)
    unsigned long m_MemSize;           // +0x38
    unsigned long m_MemFlags;          // +0x3C  bit0=wrap pointer, bit1=flag+1

    // Each module compiles its own copy (RendComp FUN_06c24980, Deformable2 FUN_065f3e80;
    // thiscall, RET 8). The 0x34 descriptor for path in componentName ("FileSystem"):
    // GENERIC_READ, share 1, OPEN_EXISTING, 0x8000080, +0x30 = -1; returns this. Retail clears
    // only +0x08..+0x33; the whole record is zeroed here.
    FileSystemDesc* Init(const char* path, const char* componentName)
    {
        std::memset(this, 0, sizeof(FileSystemDesc));
        m_ComponentName = componentName;
        m_Access = GENERIC_READ;
        m_ShareMode = FILE_SHARE_READ;
        m_Creation = OPEN_EXISTING;
        m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
        m_Path = path;
        m_Size = 0x34;
        m_FindHandle = 0xFFFFFFFF;
        return this;
    }
};

// Callers fill `Size` (0x30 / 0x34 for DOS and UTF, 0x40 for MEM) and the callee reads
// only that much, so the DOS-sized prefix layout is the invariant that matters.
static_assert(offsetof(FileSystemDesc, m_FindHandle) == 0x30, "DOS/UTF desc prefix is 0x34");
static_assert(sizeof(FileSystemDesc) == 0x40, "MEM tail extends the desc to 0x40");

// File-system instances also expose their component factory. Slots +0x10..+0x78 follow the
// Win32 file API one for one, in winbase.h order and with its argument counts (the MEM table
// 06b792f0 confirms each RET size): CloseHandle, ReadFile, WriteFile, GetOverlappedResult,
// SetFilePointer, SetEndOfFile, GetFileSize, LockFile, UnlockFile, Get/SetFileTime, the mapping
// trio, FindFirst/Next/Close, Create/RemoveDirectory, Get/SetCurrentDirectory (OpenNode),
// DeleteFile, CopyFile, MoveFile, Get/SetFileAttributes, GetLastError. The names avoid the
// Win32 A/W macros.
struct IFileSystem : IComponentFactory
{
    virtual int DACOM_API CloseFile(unsigned long handle) = 0;                          // +0x10
    virtual int DACOM_API Read(unsigned long handle, void* buffer, unsigned long size,
                               unsigned long* bytesRead, unsigned long extra) = 0;      // +0x14
    virtual int DACOM_API Write(unsigned long handle, const void* buffer, unsigned long size,
                                 unsigned long* bytesWritten, const void* positionOverride) = 0; // +0x18
    virtual int DACOM_API GetOverlappedResult(unsigned long handle, unsigned long overlapped,
                                 unsigned long bytesTransferredOut, unsigned long wait) = 0; // +0x1C
    virtual int DACOM_API SeekFile(unsigned long handle, unsigned long offLow, unsigned long* offHighOut,
                                  unsigned long origin) = 0; // +0x20
    virtual int DACOM_API SetEndOfFile(unsigned long handle) = 0; // +0x24
    virtual unsigned long DACOM_API GetSize(unsigned long handle, unsigned long* highOut) = 0; // +0x28
    virtual int DACOM_API LockFileRegion(unsigned long handle, unsigned long offLow, unsigned long offHigh,
                                 unsigned long countLow, unsigned long countHigh) = 0; // +0x2C
    virtual int DACOM_API UnlockFileRegion(unsigned long handle, unsigned long offLow, unsigned long offHigh,
                                 unsigned long countLow, unsigned long countHigh) = 0; // +0x30
    virtual int DACOM_API GetFileTimes(unsigned long handle, FILETIME* creationOut, FILETIME* accessOut,
                                  FILETIME* writeOut) = 0; // +0x34
    virtual int DACOM_API SetFileTimes(unsigned long handle, unsigned long creation, unsigned long access,
                                 unsigned long write) = 0; // +0x38
    virtual int DACOM_API CreateMapping(unsigned long handle, unsigned long security, unsigned long protect,
                                 unsigned long maxSizeHigh, unsigned long maxSizeLow,
                                 unsigned long name) = 0; // +0x3C
    virtual int DACOM_API MapFileView(unsigned long mapping, unsigned long access, unsigned long offHigh,
                                 unsigned long offLow, unsigned long byteCount) = 0; // +0x40
    virtual int DACOM_API UnmapFileView(unsigned long view) = 0; // +0x44
    virtual int DACOM_API FindFirst(const char* pattern, WIN32_FIND_DATAA* findData) = 0; // +0x48
    virtual int DACOM_API FindNext(unsigned long handle, WIN32_FIND_DATAA* findData) = 0; // +0x4C
    virtual int DACOM_API FindClose(unsigned long handle) = 0; // +0x50
    // +0x54: alchemy's library savers call it with (name, 0) before OpenNode on that name.
    virtual int DACOM_API CreateNode(const char* name, unsigned long security) = 0; // +0x54
    virtual int DACOM_API RemoveNode(unsigned long name) = 0; // +0x58
    virtual int DACOM_API GetCurrentPath(unsigned long maxChars, char* out) = 0;        // +0x5C
    virtual int DACOM_API OpenNode(const char* name) = 0;                               // +0x60
    virtual int DACOM_API RemoveFile(unsigned long name) = 0; // +0x64
    virtual int DACOM_API CopyFileTo(unsigned long existingName, unsigned long newName,
                                 unsigned long failIfExists) = 0; // +0x68
    virtual int DACOM_API MoveFileTo(unsigned long existingName, unsigned long newName) = 0; // +0x6C
    virtual int DACOM_API GetPathAttributes(const char* path) = 0; // +0x70
    virtual int DACOM_API SetPathAttributes(unsigned long name, unsigned long attributes) = 0; // +0x74
    virtual int DACOM_API GetFileSystemError() = 0; // +0x78
    virtual int DACOM_API OpenByDesc(FileSystemDesc* desc) = 0;                        // +0x7C
    virtual int DACOM_API GetFilePosition(unsigned long handle, unsigned long* highOut) = 0; // +0x80
    virtual void DACOM_API GetFileSysPath(char* out, unsigned long maxChars) = 0;       // +0x84
    virtual int DACOM_API GetAccessFlags() = 0; // +0x88
    virtual int DACOM_API GetParentFileSystem(IFileSystem** out) = 0; // +0x8C
    virtual int DACOM_API FailOperation90(unsigned long a1, unsigned long a2) = 0; // +0x90 TODO: original operation contract.
    virtual int DACOM_API FailOperation94(unsigned long a1, unsigned long a2) = 0; // +0x94 TODO: original operation contract.
    virtual int DACOM_API FailOperation98(unsigned long a1, unsigned long a2, unsigned long a3,
                                 unsigned long a4, unsigned long a5) = 0; // +0x98 TODO: original operation contract.
    virtual int DACOM_API FailOperation9C(unsigned long a1, unsigned long a2, unsigned long a3,
                                 unsigned long a4, unsigned long a5) = 0; // +0x9C TODO: original operation contract.
    // +0xA0: Callback(Arg0, Arg1) under the instance lock (DOS: its critical section).
    virtual int DACOM_API InvokeLockedCallback(unsigned long arg0, unsigned long callback,
                                 unsigned long arg1) = 0; // +0xA0
    virtual int DACOM_API ResolvePath(char* dest, const char* src,
                                 unsigned long destChars) = 0; // +0xA4
};

// Access to a memory file system's underlying buffer.
struct IDataBuffer : IDAComponent
{
    virtual Genresult DACOM_API GetBuffer(void** outPtr, unsigned long* outSize) = 0; // +0x0C
};

struct ISearchPath : IComponentFactory
{
    virtual int DACOM_API SetPath(const char* pathList) = 0;                            // +0x10
    virtual int DACOM_API GetPath(char* dest, unsigned long maxChars) = 0; // +0x14
};
