// MPCritSec, the lazily initialised critical section, and MarshalBuffer, the binary
// serialisation buffer of the network messages.
//
// Implemented in Core/MPCritSec.cpp and Core/MarshalBuffer.cpp.
//
// Retail: Common.dll, classes MPCritSec and MarshalBuffer.

#pragma once

#include "Common/Costume.h"

#include "Exports.h"
#include "Reputation.h"

#include <cstddef>
#include <cstring>
#include <windows.h>

struct FmtStr;          // FmtStr.h
class EquipDescList;    // EquipDesc.h
struct CGoodDescList;    // GoodList.h
class INIReader;       // INIReader.h

// ---------------------------------------------------------------------------
// MPCritSec — a CRITICAL_SECTION wrapper that creates the section on the first Lock().
// ---------------------------------------------------------------------------

struct COMMON_API MPCritSec
{
public:
    MPCritSec();
    ~MPCritSec();

    // A memberwise copy of the whole object, the CRITICAL_SECTION bytes and m_Initialized
    // included. As in the original, that aliases the OS critical section between the two
    // objects: whichever copy is destroyed first invalidates the other. Nothing in the port
    // copies a live MPCritSec.
    MPCritSec& operator=(MPCritSec const& other);

    // Both are no-ops while g_SinglePlayer is set.
    void Lock();  // retail: lock
    void Unlock();  // retail: unlock

private:
    CRITICAL_SECTION m_CriticalSection; // initialised on the first Lock()
    bool m_Initialized;
};

static_assert(sizeof(CRITICAL_SECTION) == 0x18, "CRITICAL_SECTION is 0x18 bytes on x86");

// ---------------------------------------------------------------------------
// MarshalBuffer — the binary serialization buffer that network messages are read from and
// written to.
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

    // Wide strings, two bytes per character on the wire.
    void PutWstring(const wchar_t* str);  // retail: put_wstring
    wchar_t* GetWstring();                          // malloc'd — caller frees; retail: get_wstring

    // Image helpers (trivial wrappers around PutVoid/GetVoid)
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

    // Complex types (MarshalBuffer.cpp)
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
    unsigned char const* GetBuffer() const;
    // retail: get_buffer_size
    int  GetBufferSize() const;

private:
    unsigned char* m_BufferBase;
    int            m_BufferSize;
    unsigned char* m_Cursor;
    int            m_Remaining;
    int            m_NumWritten;
    unsigned char  m_ReadMode;
};
