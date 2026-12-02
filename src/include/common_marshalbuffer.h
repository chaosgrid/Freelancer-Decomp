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
    void Lock();  // retail: lock
    void Unlock();  // retail: unlock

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

    void Clear();  // retail: clear

    // Buffer setup
    void UseDefault();  // retail: use_default
    void UseReadBuffer(const unsigned char* data, int size);  // retail: use_read_buffer
    void UseWriteBuffer(unsigned char* data, int size);  // retail: use_write_buffer

    // Primitive read/write
    void PutVoid(const void* src, int count);  // retail: put_void
    void GetVoid(void* dst, int count);  // retail: get_void
    void SkipOver(int count);  // retail: skip_over

    void PutU8(unsigned char value);  // retail: put_U8
    unsigned char GetU8();  // retail: get_U8

    void PutU16(unsigned short value);  // retail: put_U16
    unsigned short GetU16();  // retail: get_U16

    void PutU32(unsigned long value);  // retail: put_U32
    unsigned long GetU32();  // retail: get_U32

    void PutInt(int value);  // retail: put_int
    int GetInt();  // retail: get_int

    void PutFloat(float value);  // retail: put_float
    float GetFloat();  // retail: get_float

    void PutBool(bool value);  // retail: put_bool
    bool GetBool();  // retail: get_bool

    // String serialization (length-prefixed; -1 = null)
    void PutString(const char* str);  // retail: put_string
    char* GetString();                              // malloc'd — caller frees; retail: get_string
    void GetStringToBuffer(char* buf, int maxLen);  // retail: get_string_to_buffer

    // Retail put_wstring/get_wstring (PBG/PAG = VC6 wchar_t); wchar_t here.
    void PutWstring(const wchar_t* str);  // retail: put_wstring
    wchar_t* GetWstring();                          // malloc'd — caller frees; retail: get_wstring

    // Image helpers (trivial wrappers around put/get_void)
    void PutImage(const unsigned char& v);  // retail: put_image
    void GetImage(unsigned char* v);  // retail: get_image
    void PutImage(const unsigned short& v);  // retail: put_image
    void GetImage(unsigned short* v);  // retail: get_image
    void PutImage(const int& v);  // retail: put_image
    void GetImage(int* v);  // retail: get_image
    void PutImage(const unsigned long& v);  // retail: put_image
    void GetImage(unsigned long* v);  // retail: get_image
    void PutImage(const float& v);  // retail: put_image
    void GetImage(float* v);  // retail: get_image

    // FL_ID (same as U32 but semantically distinct)
    void PutFLID(unsigned int id);  // retail: put_FL_ID
    unsigned int GetFLID();  // retail: get_FL_ID

    // Complex types (common_marshalbuffer.cpp)
    void PutFmtStr(const FmtStr& fmt);  // retail: put_FmtStr
    FmtStr GetFmtStr();  // retail: get_FmtStr

    void PutEquipDescList(const EquipDescList& list);  // retail: put_EquipDescList
    EquipDescList GetEquipDescList();  // retail: get_EquipDescList

    void PutGoodDescList(const CGoodDescList& list);  // retail: put_GoodDescList
    CGoodDescList GetGoodDescList();  // retail: get_GoodDescList

    void PutCostume(const Costume& c);  // retail: put_Costume
    Costume GetCostume();  // retail: get_Costume

    // Status
    bool IsEmpty() const;  // retail: is_empty
    int  GetNumWritten() const;  // retail: get_num_written
    // retail: get_buffer
    unsigned char const* GetBuffer() const;    // .text:06261d90 (ICF fold): m_BufferBase
    // retail: get_buffer_size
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
