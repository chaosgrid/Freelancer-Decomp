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
struct GoodDescList;    // common_goodinfo.h
class INI_Reader;       // common_ini.h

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
    // the whole object (CRITICAL_SECTION bytes and the bInitialized flag included). That
    // aliases the OS critical section between the two objects; retail carries the same
    // footgun (whichever copy is destroyed first invalidates the other). No caller in the
    // port copies a live MPCritSec today, so the raw copy is kept for fidelity.
    MPCritSec& operator=(MPCritSec const& Other);

    // 0x06304780 ?lock@MPCritSec@@QAEXXZ / 0x063047b0 ?unlock@MPCritSec@@QAEXXZ.
    // Both are no-ops while DAT_063ed17c (single-player flag) is set.
    void lock();
    void unlock();

private:
    CRITICAL_SECTION CriticalSection; // +0x00, initialised on the first lock()
    bool bInitialized;                // +0x18
};

// The two asserts together pin bInitialized at +0x18 (offsetof cannot name the private field here).
static_assert(sizeof(CRITICAL_SECTION) == 0x18, "CRITICAL_SECTION is 0x18 bytes on x86");
static_assert(sizeof(MPCritSec) == 0x1C, "MPCritSec size");

// ---------------------------------------------------------------------------
// MarshalBuffer — binary serialization buffer
// Layout from Ghidra (ctor writes 5 DWORDs + 1 byte):
//   +0x00  BufferBase     (unsigned char*)
//   +0x04  BufferSize     (int)
//   +0x08  Cursor         (unsigned char*)
//   +0x0C  Remaining      (int)
//   +0x10  NumWritten     (int)
//   +0x14  bReadMode      (unsigned char / bool)
// sizeof == 0x15 → padded to 0x18 by MSVC alignment
// operator= copies 6 DWORDs = 24 bytes → confirms 0x18 with padding
// ---------------------------------------------------------------------------

class COMMON_API MarshalBuffer
{
public:
    MarshalBuffer();
    MarshalBuffer& operator=(const MarshalBuffer& Other);

    void clear();

    // Buffer setup
    void use_default();
    void use_read_buffer(const unsigned char* Data, int Size);
    void use_write_buffer(unsigned char* Data, int Size);

    // Primitive read/write
    void put_void(const void* Src, int Count);
    void get_void(void* Dst, int Count);
    void skip_over(int Count);

    void put_U8(unsigned char Value);
    unsigned char get_U8();

    void put_U16(unsigned short Value);
    unsigned short get_U16();

    void put_U32(unsigned long Value);
    unsigned long get_U32();

    void put_int(int Value);
    int get_int();

    void put_float(float Value);
    float get_float();

    void put_bool(bool Value);
    bool get_bool();

    // String serialization (length-prefixed; -1 = null)
    void put_string(const char* Str);
    char* get_string();                              // malloc'd — caller frees
    void get_string_to_buffer(char* Buf, int MaxLen);

    // Retail put_wstring/get_wstring (PBG/PAG = VC6 wchar_t); wchar_t here.
    void put_wstring(const wchar_t* Str);
    wchar_t* get_wstring();                          // malloc'd — caller frees

    // Image helpers (trivial wrappers around put/get_void)
    void put_image(const unsigned char& V);
    void get_image(unsigned char* V);
    void put_image(const unsigned short& V);
    void get_image(unsigned short* V);
    void put_image(const int& V);
    void get_image(int* V);
    void put_image(const unsigned long& V);
    void get_image(unsigned long* V);
    void put_image(const float& V);
    void get_image(float* V);

    // FL_ID (same as U32 but semantically distinct)
    void put_FL_ID(unsigned int Id);
    unsigned int get_FL_ID();

    // Complex types — real logic where evident, stubs otherwise
    void put_FmtStr(const FmtStr& Fmt);
    FmtStr get_FmtStr();

    void put_EquipDescList(const EquipDescList& List);
    EquipDescList get_EquipDescList();

    void put_GoodDescList(const GoodDescList& List);
    GoodDescList get_GoodDescList();

    void put_Costume(const Costume& C);
    Costume get_Costume();

    // Status
    bool is_empty() const;
    int  get_num_written() const;
    unsigned char const* get_buffer() const;    // .text:06261d90 (ICF fold): BufferBase
    int  get_buffer_size() const;               // .text:062d1ad0 (ICF fold): BufferSize

private:
    unsigned char* BufferBase;   // +0x00
    int            BufferSize;   // +0x04
    unsigned char* Cursor;       // +0x08
    int            Remaining;    // +0x0C
    int            NumWritten;   // +0x10
    unsigned char  bReadMode;    // +0x14
    // padding to 0x18
};

static_assert(sizeof(MarshalBuffer) == 0x18, "MarshalBuffer size");
