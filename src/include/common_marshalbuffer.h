// MPCritSec, the lazily initialised critical section, and MarshalBuffer, the binary
// serialisation buffer of the network messages.
//
// Implemented in Core/common_mpcritsec.cpp and Core/common_marshalbuffer.cpp.
//
// Retail: Common.dll, classes MPCritSec and MarshalBuffer.

#pragma once

#include "common_exports.h"
#include "common_reputation.h" // Costume

#include <cstddef>
#include <cstring>
#include <windows.h>           // CRITICAL_SECTION (MPCritSec)

struct FmtStr;          // common_text.h
class EquipDescList;    // common_equipdesc.h
struct CGoodDescList;    // common_goodinfo.h
class INIReader;       // common_ini.h

// ---------------------------------------------------------------------------
// MPCritSec — lazy-initialized CRITICAL_SECTION wrapper
// Layout: CRITICAL_SECTION (0x18 bytes on x86) + byte flag at +0x18 (MOV/TEST byte
// [this+0x18] in the ctor/dtor/lock, 06304750..0630479a). Total sizeof == 0x1C.
// ---------------------------------------------------------------------------

struct COMMON_API MPCritSec
{
public:
    MPCritSec();
    ~MPCritSec();

    // 0x06261d70 -- retail's operator= is a raw 7-dword memberwise copy of
    // the whole object (CRITICAL_SECTION bytes and the m_Initialized flag included). That
    // aliases the OS critical section between the two objects; retail carries the same
    // footgun (whichever copy is destroyed first invalidates the other). No caller in the
    // port copies a live MPCritSec today, so the raw copy is kept for fidelity.
    MPCritSec& operator=(MPCritSec const& other);

    // 0x06304780 ?lock@MPCritSec@@QAEXXZ / 0x063047b0 ?unlock@MPCritSec@@QAEXXZ.
    // Both are no-ops while DAT_063ed17c (single-player flag) is set.
    void Lock();
    void Unlock();

private:
    CRITICAL_SECTION m_CriticalSection; // +0x00, initialised on the first lock()
    bool m_Initialized;                // +0x18
};

// The two asserts together pin m_Initialized at +0x18 (offsetof cannot name the private field here).
static_assert(sizeof(CRITICAL_SECTION) == 0x18, "CRITICAL_SECTION is 0x18 bytes on x86");
static_assert(sizeof(MPCritSec) == 0x1C, "MPCritSec size");

// ---------------------------------------------------------------------------
// MarshalBuffer — binary serialization buffer
// Layout from Ghidra (ctor writes 5 DWORDs + 1 byte):
//   +0x00  m_BufferBase     (unsigned char*)
//   +0x04  BufferSize     (int)
//   +0x08  Cursor         (unsigned char*)
//   +0x0C  Remaining      (int)
//   +0x10  m_NumWritten     (int)
//   +0x14  m_ReadMode      (unsigned char / bool)
// sizeof == 0x15 → padded to 0x18 by MSVC alignment
// operator= copies 6 DWORDs = 24 bytes → confirms 0x18 with padding
// ---------------------------------------------------------------------------

class COMMON_API MarshalBuffer
{
public:
    MarshalBuffer();
    MarshalBuffer& operator=(const MarshalBuffer& other);

    void Clear();

    // Buffer setup
    void UseDefault();
    void UseReadBuffer(const unsigned char* data, int size);
    void UseWriteBuffer(unsigned char* data, int size);

    // Primitive read/write
    void PutVoid(const void* src, int count);
    void GetVoid(void* dst, int count);
    void SkipOver(int count);

    void PutU8(unsigned char value);
    unsigned char GetU8();

    void PutU16(unsigned short value);
    unsigned short GetU16();

    void PutU32(unsigned long value);
    unsigned long GetU32();

    void PutInt(int value);
    int GetInt();

    void PutFloat(float value);
    float GetFloat();

    void PutBool(bool value);
    bool GetBool();

    // String serialization (length-prefixed; -1 = null)
    void PutString(const char* str);
    char* GetString();                              // malloc'd — caller frees
    void GetStringToBuffer(char* buf, int maxLen);

    // Retail put_wstring/get_wstring (PBG/PAG = VC6 wchar_t); wchar_t here.
    void PutWstring(const wchar_t* str);
    wchar_t* GetWstring();                          // malloc'd — caller frees

    // Image helpers (trivial wrappers around put/get_void)
    void PutImage(const unsigned char& v);
    void GetImage(unsigned char* v);
    void PutImage(const unsigned short& v);
    void GetImage(unsigned short* v);
    void PutImage(const int& v);
    void GetImage(int* v);
    void PutImage(const unsigned long& v);
    void GetImage(unsigned long* v);
    void PutImage(const float& v);
    void GetImage(float* v);

    // FL_ID (same as U32 but semantically distinct)
    void PutFLID(unsigned int id);
    unsigned int GetFLID();

    // Complex types (common_marshalbuffer.cpp)
    void PutFmtStr(const FmtStr& fmt);
    FmtStr GetFmtStr();

    void PutEquipDescList(const EquipDescList& list);
    EquipDescList GetEquipDescList();

    void PutGoodDescList(const CGoodDescList& list);
    CGoodDescList GetGoodDescList();

    void PutCostume(const Costume& c);
    Costume GetCostume();

    // Status
    bool IsEmpty() const;
    int  GetNumWritten() const;
    unsigned char const* GetBuffer() const;    // .text:06261d90 (ICF fold): m_BufferBase
    int  GetBufferSize() const;               // .text:062d1ad0 (ICF fold): BufferSize

private:
    unsigned char* m_BufferBase;   // +0x00
    int            m_BufferSize;   // +0x04
    unsigned char* m_Cursor;       // +0x08
    int            m_Remaining;    // +0x0C
    int            m_NumWritten;   // +0x10
    unsigned char  m_ReadMode;    // +0x14
    // padding to 0x18
};

static_assert(sizeof(MarshalBuffer) == 0x18, "MarshalBuffer size");
