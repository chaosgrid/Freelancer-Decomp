// MarshalBuffer, the network message serialiser: put and get for the plain types, strings, FmtStr
// and costumes, and for EquipDescList and GoodDescList.
//
// The class is declared in common_net.h.
//
// Retail: Common.dll, class MarshalBuffer.

#include "Common/Net.h"
#include "Common/Text.h"  // FmtStr -- complete type for put_FmtStr / get_FmtStr
#include "Common/Goods.h" // EquipDescList, GoodDescList, GoodDesc
#include "Common/INIReader.h"   // StringAlloc -- get_EquipDescList's hardpoint names
#include "Port/BitCast.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <list>

// ===========================================================================
// MarshalBuffer
// ===========================================================================

MarshalBuffer::MarshalBuffer()
    : m_BufferBase(nullptr)
    , m_BufferSize(0)
    , m_Cursor(nullptr)
    , m_Remaining(0)
    , m_NumWritten(0)
    , m_ReadMode(1)
{
}

MarshalBuffer& MarshalBuffer::operator=(const MarshalBuffer& other)
{
    // RVA 0x3b40 (ICF-folded with Personality::RepairUseStruct::operator=): a raw copy, no
    // self-assignment check.
    m_BufferBase = other.m_BufferBase;
    m_BufferSize = other.m_BufferSize;
    m_Cursor = other.m_Cursor;
    m_Remaining = other.m_Remaining;
    m_NumWritten = other.m_NumWritten;
    m_ReadMode = other.m_ReadMode;
    return *this;
}

void MarshalBuffer::Clear()
{
    m_BufferBase = nullptr;
    m_BufferSize = 0;
    m_Cursor = nullptr;
    m_Remaining = 0;
    m_NumWritten = 0;
    m_ReadMode = 1;
}

void MarshalBuffer::UseDefault()
{
    // The static 0x4000-byte buffer at DAT_063fd2c8.
    static unsigned char gDefaultBuffer[0x4000];
    m_BufferBase = gDefaultBuffer;
    m_BufferSize = 0x4000;
    m_Cursor = gDefaultBuffer;
    m_Remaining = 0x4000;
    m_NumWritten = 0;
    m_ReadMode = 0;
}

void MarshalBuffer::UseReadBuffer(const unsigned char* data, int size)
{
    m_BufferBase = const_cast<unsigned char*>(data);
    m_BufferSize = size;
    m_Cursor = const_cast<unsigned char*>(data);
    m_Remaining = size;
    m_NumWritten = 0;
    m_ReadMode = 1;
}

void MarshalBuffer::UseWriteBuffer(unsigned char* data, int size)
{
    m_BufferBase = data;
    m_BufferSize = size;
    m_Cursor = data;
    m_Remaining = size;
    m_NumWritten = 0;
    m_ReadMode = 0;
}

// --- Core put/get_void ---

void MarshalBuffer::PutVoid(const void* src, int count)
{
    if (count == 0)
        return;

    unsigned char* dst = m_Cursor;
    const unsigned char* s = static_cast<const unsigned char*>(src);

    // Dwords, then the 0..3 tail bytes, as retail.
    unsigned int dwords = (unsigned int)count >> 2;
    for (unsigned int i = 0; i < dwords; i++)
    {
        memcpy(dst, s, 4);
        s += 4;
        dst += 4;
    }

    unsigned int bytes = (unsigned int)count & 3;
    for (unsigned int i = 0; i < bytes; i++)
    {
        *dst = *s;
        s++;
        dst++;
    }

    m_Cursor = dst;
    m_Remaining -= count;
    m_NumWritten += count;
}

void MarshalBuffer::GetVoid(void* dst, int count)
{
    if (count <= 0 || count > m_Remaining)
        return;

    unsigned char* d = static_cast<unsigned char*>(dst);
    const unsigned char* s = m_Cursor;

    unsigned int dwords = (unsigned int)count >> 2;
    for (unsigned int i = 0; i < dwords; i++)
    {
        memcpy(d, s, 4);
        s += 4;
        d += 4;
    }

    unsigned int bytes = (unsigned int)count & 3;
    for (unsigned int i = 0; i < bytes; i++)
    {
        *d = *s;
        s++;
        d++;
    }

    m_Cursor = const_cast<unsigned char*>(s);
    m_Remaining -= count;
}

void MarshalBuffer::SkipOver(int count)
{
    m_Cursor += count;
    m_Remaining -= count;
}

// --- Primitives ---

void MarshalBuffer::PutU8(unsigned char value)
{
    PutVoid(&value, 1);
}

// get_U8 / get_U16 / get_U32 / get_float (06263aa0 / 06263ad0 / 06263af0 / 06263b20) keep their
// result in the stack slot made by PUSH ECX, so when get_void reads nothing they return the
// bytes of `this` that sit there: the high byte, the high word, the whole pointer, the
// pointer's bits as a float. Retail quirk, reproduced on purpose.
unsigned char MarshalBuffer::GetU8()
{
    unsigned char v = (unsigned char)((std::uintptr_t)this >> 24);
    GetVoid(&v, 1);
    return v;
}

void MarshalBuffer::PutU16(unsigned short value)
{
    PutVoid(&value, 2);
}

unsigned short MarshalBuffer::GetU16()
{
    unsigned short v = (unsigned short)((std::uintptr_t)this >> 16);
    GetVoid(&v, 2);
    return v;
}

void MarshalBuffer::PutU32(unsigned long value)
{
    PutVoid(&value, 4);
}

unsigned long MarshalBuffer::GetU32()
{
    unsigned long v = (unsigned long)(std::uintptr_t)this;
    GetVoid(&v, 4);
    return v;
}

void MarshalBuffer::PutInt(int value)
{
    PutVoid(&value, 4);
}

int MarshalBuffer::GetInt()
{
    int v = 0;
    GetVoid(&v, 4);
    return v;
}

void MarshalBuffer::PutFloat(float value)
{
    PutVoid(&value, 4);
}

float MarshalBuffer::GetFloat()
{
    unsigned long bits = (unsigned long)(std::uintptr_t)this;
    GetVoid(&bits, 4);
    return BitCast<float>(bits);
}

void MarshalBuffer::PutBool(bool value)
{
    // Retail writes the byte directly (not via put_void), with no bounds check.
    *m_Cursor = value ? 1 : 0;
    m_Cursor++;
    m_Remaining--;
    m_NumWritten++;
}

bool MarshalBuffer::GetBool()
{
    // FUN_06312970. An empty buffer compares the high byte of the pushed `this` with 1 -- a
    // retail quirk, reproduced on purpose.
    if (m_Remaining < 1)
        return (unsigned char)((std::uintptr_t)this >> 24) == 1;

    unsigned char v = *m_Cursor;
    m_Cursor++;
    m_Remaining--;
    return v == 1;
}

// --- Strings ---

void MarshalBuffer::PutString(const char* str)
{
    if (str == nullptr)
    {
        int const sentinel = -1;
        memcpy(m_Cursor, &sentinel, 4);
        m_Cursor += 4;
        m_Remaining -= 4;
        m_NumWritten += 4;
        return;
    }

    unsigned int const len = (unsigned int)strlen(str);
    memcpy(m_Cursor, &len, 4);
    m_Cursor += 4;
    m_Remaining -= 4;
    m_NumWritten += 4;

    if (len > 0)
    {
        PutVoid(str, (int)len);
    }
}

char* MarshalBuffer::GetString()
{
    // FUN_06312b70. With fewer than 4 bytes left the length is the PUSH ECX slot, i.e.
    // (unsigned)this -- a retail quirk; a real object address is >= 0x4000, so that returns
    // NULL. malloc is not tested.
    unsigned int len = (unsigned int)(std::uintptr_t)this;
    if (m_Remaining >= 4)
    {
        len = *reinterpret_cast<unsigned int*>(m_Cursor);
        m_Cursor += 4;
        m_Remaining -= 4;
    }

    if (len == 0xFFFFFFFF || len >= 0x4000)
        return nullptr;

    char* result = static_cast<char*>(malloc(len + 1));
    GetVoid(result, (int)len);
    result[len] = '\0';
    return result;
}

void MarshalBuffer::GetStringToBuffer(char* buf, int maxLen)
{
    // FUN_06312bf0. MaxLen - 1 is compared unsigned with the length.
    unsigned int const cap = (unsigned int)(maxLen - 1);

    // With fewer than 4 bytes left the length is read from the Buf argument's own slot, i.e.
    // (unsigned)Buf -- a retail quirk; for a real pointer (>= 0x4000) that ends in Buf[0] = 0.
    unsigned int len = (unsigned int)(std::uintptr_t)buf;
    if (m_Remaining >= 4)
    {
        len = *reinterpret_cast<unsigned int*>(m_Cursor);
        m_Cursor += 4;
        m_Remaining -= 4;
    }

    if (len == 0xFFFFFFFF || len >= 0x4000)
    {
        buf[0] = '\0';
        return;
    }

    if (len > cap)
    {
        // Truncating: only Cap bytes fit in Buf, but retail still consumes the full Len bytes
        // so later reads stay cursor-aligned.
        GetVoid(buf, (int)cap);
        buf[cap] = '\0';
        m_Cursor += (len - cap);
        m_Remaining -= (int)(len - cap);
    }
    else
    {
        GetVoid(buf, (int)len);
        buf[len] = '\0';
    }
}

void MarshalBuffer::PutWstring(const wchar_t* str)
{
    if (str == nullptr)
    {
        int const sentinel = -1;
        memcpy(m_Cursor, &sentinel, 4);
        m_Cursor += 4;
        m_Remaining -= 4;
        m_NumWritten += 4;
        return;
    }

    unsigned int const charLen = (unsigned int)wcslen(str);
    memcpy(m_Cursor, &charLen, 4);
    m_Cursor += 4;
    m_Remaining -= 4;
    m_NumWritten += 4;

    unsigned int const byteLen = charLen * 2;
    if (byteLen > 0)
    {
        PutVoid(str, (int)byteLen);
    }
}

wchar_t* MarshalBuffer::GetWstring()
{
    // FUN_06312a40, the wide twin of get_string (same `this`-as-length quirk; malloc not
    // tested).
    unsigned int charLen = (unsigned int)(std::uintptr_t)this;
    if (m_Remaining >= 4)
    {
        charLen = *reinterpret_cast<unsigned int*>(m_Cursor);
        m_Cursor += 4;
        m_Remaining -= 4;
    }

    if (charLen == 0xFFFFFFFF || charLen >= 0x4000)
        return nullptr;

    wchar_t* result = static_cast<wchar_t*>(malloc(charLen * 2 + 2));
    GetVoid(result, (int)(charLen * 2));
    result[charLen] = 0;
    return result;
}

// --- Image helpers (thin wrappers) ---

void MarshalBuffer::PutImage(const unsigned char& v)  { PutVoid(&v, 1); }
void MarshalBuffer::GetImage(unsigned char* v)        { GetVoid(v, 1); }
void MarshalBuffer::PutImage(const unsigned short& v) { PutVoid(&v, 2); }
void MarshalBuffer::GetImage(unsigned short* v)       { GetVoid(v, 2); }
void MarshalBuffer::PutImage(const int& v)            { PutVoid(&v, 4); }
void MarshalBuffer::GetImage(int* v)                  { GetVoid(v, 4); }
void MarshalBuffer::PutImage(const unsigned long& v)  { PutVoid(&v, 4); }
void MarshalBuffer::GetImage(unsigned long* v)        { GetVoid(v, 4); }
void MarshalBuffer::PutImage(const float& v)          { PutVoid(&v, 4); }
void MarshalBuffer::GetImage(float* v)                { GetVoid(v, 4); }

// --- FL_ID ---

void MarshalBuffer::PutFLID(unsigned int id)
{
    memcpy(m_Cursor, &id, 4);
    m_Cursor += 4;
    m_Remaining -= 4;
    m_NumWritten += 4;
}

unsigned int MarshalBuffer::GetFLID()
{
    // FUN_06313560. Fewer than 4 bytes left returns the pushed `this` -- a retail quirk,
    // reproduced on purpose.
    if (m_Remaining < 4)
        return (unsigned int)(std::uintptr_t)this;

    unsigned int id = *reinterpret_cast<unsigned int*>(m_Cursor);
    m_Cursor += 4;
    m_Remaining -= 4;
    return id;
}

// --- Complex type marshalling ---

void MarshalBuffer::PutFmtStr(const FmtStr& fmt)
{
    // RVA 0xb2ce0: an upper-bound size from the recursive per-node sizer (FUN_06312d80, the
    // same recursion as FmtStr::Val::get_flattened_size), flatten() into a temporary, then
    // exactly what flatten() reports writing is copied out. The allocation is not tested.
    unsigned int totalSize = 6;
    for (FmtStr::Val const* node = fmt.m_Head; node != nullptr; node = node->m_Next)
        totalSize += node->GetFlattenedSize();

    unsigned char* tempBuf = new unsigned char[totalSize];
    int const written = fmt.Flatten(tempBuf, totalSize);
    if (written != 0)
    {
        PutVoid(tempBuf, written);
    }

    delete[] tempBuf;
}

FmtStr MarshalBuffer::GetFmtStr()
{
    // FUN_06312dd0: unflatten with a size argument of 0; the cursor moves by its result.
    // Retail copy-constructs the result from the local; returning the local has the same
    // effect.
    // Retail's unflatten ignores the size and reads on past the buffer when the FmtStr there is
    // longer than what is left. The port returns an empty FmtStr and moves nothing then, as
    // get_void moves nothing for a value that does not fit.
    FmtStr result;
    if (m_Remaining <= 0 || FmtStrFlatSize(m_Cursor, (unsigned int)m_Remaining) == 0)
        return result;
    int const consumed = result.Unflatten(m_Cursor, 0);
    m_Remaining -= consumed;
    m_Cursor += consumed;
    return result;
}

// ---------------------------------------------------------------------------
// MarshalBuffer::put_EquipDescList / get_EquipDescList (0xb2ea0 / 0xb2ff0).
//
// Ghidra names several of get_EquipDescList's setter calls after unrelated classes
// (SetSourcePlayerID, SetOwner, set_cause, set_destroyed): these are /OPT:ICF folds of
// one-line field stores. The real targets: 0x06309b30 m_ArchID (+0x4), 0x06309b40 Hardpoint
// (+0x8), 0x0633bad0 Count (+0x14), 0x06332f50 Health (+0x10), 0x06309b20 Id (+0x2, u16),
// 0x06309b50 m_Equipped (+0xc).
// Wire format: item count (int), then per item: m_ArchID (u32), Hardpoint (length-prefixed,
// null as -1), Count (int), Health (float), Id (u16 widened to 4 bytes), m_Equipped (byte
// 0/1), bMission (byte 0/1). EquipDesc::Cached (+0x00) and Owner (+0x1c) are not on the wire.
// ---------------------------------------------------------------------------

void MarshalBuffer::PutEquipDescList(const EquipDescList& list)
{
    PutInt((int)list.m_Items.size());
    for (std::list<EquipDesc>::const_iterator it = list.m_Items.begin(); it != list.m_Items.end(); ++it)
    {
        EquipDesc const& item = *it;
        PutU32(item.m_ArchID);
        PutString(item.m_Hardpoint);
        PutInt(item.m_Count);
        PutFloat(item.m_Health);
        PutU32((unsigned long)item.m_ID);
        PutU8(item.m_Equipped ? 1 : 0);
        PutU8(item.m_Mission ? 1 : 0);
    }
}

EquipDescList MarshalBuffer::GetEquipDescList()
{
    EquipDescList result;
    int itemCount = GetInt();
    for (int index = 0; index < itemCount; ++index)
    {
        EquipDesc item;
        item.m_ArchID = GetU32();

        // The malloc'd text is never freed -- retail leaks it on every item.
        char* hpText = GetString();
        CacheString hpCache;
        hpCache.m_Value = StringAlloc(hpText, false);
        item.SetHardpoint(hpCache);

        item.m_Count = GetInt();
        item.m_Health = GetFloat();
        item.m_ID = (unsigned short)GetU32();
        item.m_Equipped = GetU8() == 1;
        item.m_Mission = GetU8() == 1;

        result.m_Items.push_back(item);
    }
    return result;
}

// ---------------------------------------------------------------------------
// MarshalBuffer::put_GoodDescList / get_GoodDescList (0xb3250 / 0xb3330). Wire format: item
// count (int), then per item GoodId (u32), Count (int), Price (float), Field0C (float).
// ---------------------------------------------------------------------------

void MarshalBuffer::PutGoodDescList(const CGoodDescList& list)
{
    PutInt((int)list.Count());
    MetaNode<GoodDesc>* node = nullptr;
    while (list.Traverse(node, true))
    {
        PutU32(node->data->goodID);
        PutInt(node->data->count);
        PutFloat(node->data->price);
        PutFloat(node->data->field0C);
    }
}

// Retail allocates each element with ??2GoodDesc and reads straight into it.
CGoodDescList MarshalBuffer::GetGoodDescList()
{
    CGoodDescList result;
    int itemCount = GetInt();
    for (int index = 0; index < itemCount; ++index)
    {
        GoodDesc* item = new GoodDesc;
        item->goodID = GetU32();
        item->count = GetInt();
        item->price = GetFloat();
        item->field0C = GetFloat();
        result.Append(item);
    }
    return result;
}

void MarshalBuffer::PutCostume(const Costume& c)
{
    // FUN_06313590: the four part ids, the accessory count, then that many accessory ids
    // (signed loop, no clamp to 8), with no bounds check.
    for (int index = 0; index < 4; ++index)
        PutFLID(c.m_PartIDs[index]);
    PutFLID(c.m_AccessoryCount);
    for (int index = 0; index < (int)c.m_AccessoryCount; ++index)
        PutFLID(c.m_AccessoryIDs[index]);
}

Costume MarshalBuffer::GetCostume()
{
    // FUN_06313680, the inverse of put_Costume. Retail re-reads the loop bound each pass; the
    // port bounds it by the eight slots. A short read keeps the previous value. Deviation:
    // retail's short read of the first five dwords stores the hidden return pointer and
    // unwritten accessory slots are stack garbage; the port uses 0 and zeroes the local.
    Costume c;
    memset(&c, 0, sizeof(c));
    unsigned int scratch = 0;
    for (int index = 0; index < 4; ++index)
    {
        scratch = 0;
        if (m_Remaining >= 4)
        {
            scratch = *reinterpret_cast<unsigned int*>(m_Cursor);
            m_Cursor += 4;
            m_Remaining -= 4;
        }
        c.m_PartIDs[index] = scratch;
    }
    scratch = 0;
    if (m_Remaining >= 4)
    {
        scratch = *reinterpret_cast<unsigned int*>(m_Cursor);
        m_Cursor += 4;
        m_Remaining -= 4;
    }
    c.m_AccessoryCount = scratch;
    // Retail re-reads the bound from the count every pass (06313759..06313761), so a count above
    // the eight m_AccessoryIDs writes the ninth id over the count and runs on past the costume. The
    // port reads at most eight ids and stores a count of at most eight; a negative count reads
    // none, as in retail.
    if ((int)c.m_AccessoryCount > 8)
        c.m_AccessoryCount = 8;
    scratch = 0;
    for (int index = 0; index < (int)c.m_AccessoryCount; ++index)
    {
        if (m_Remaining >= 4)
        {
            scratch = *reinterpret_cast<unsigned int*>(m_Cursor);
            m_Cursor += 4;
            m_Remaining -= 4;
        }
        c.m_AccessoryIDs[index] = scratch;
    }
    return c;
}

// --- Status ---

bool MarshalBuffer::IsEmpty() const
{
    // 0x06263a80
    return m_Remaining == 0;
}

int MarshalBuffer::GetNumWritten() const
{
    // .text:06263a70
    return m_NumWritten;
}

unsigned char const* MarshalBuffer::GetBuffer() const
{
    // .text:06261d90 (shared ICF body).
    return m_BufferBase;
}

int MarshalBuffer::GetBufferSize() const
{
    // .text:062d1ad0 (shared ICF body).
    return m_BufferSize;
}
