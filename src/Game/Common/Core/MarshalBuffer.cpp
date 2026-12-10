// MarshalBuffer, the network message serialiser: put and get for the plain types, strings, FmtStr
// and costumes, and for EquipDescList and CGoodDescList.
//
// The class is declared in MarshalBuffer.h.
//
// Retail: Common.dll, class MarshalBuffer.

#include "Common/GoodList.h"
#include "Common/INIReader.h"   // StringAlloc for GetEquipDescList's hardpoint names
#include "Port/BitCast.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <list>

// The size of the shared default buffer; the string getters also reject a length of this or
// more.
constexpr unsigned MARSHAL_DEFAULT_BUFFER_SIZE = 0x4000;

// ===========================================================================
// MarshalBuffer
// ===========================================================================

// Retail: 0x063127d0
MarshalBuffer::MarshalBuffer()
    : m_BufferBase(nullptr)
    , m_BufferSize(0)
    , m_Cursor(nullptr)
    , m_Remaining(0)
    , m_NumWritten(0)
    , m_ReadMode(1)
{
}

// A raw copy, no self-assignment check.
// Retail: 0x06263b40
MarshalBuffer& MarshalBuffer::operator=(const MarshalBuffer& other)
{
    m_BufferBase = other.m_BufferBase;
    m_BufferSize = other.m_BufferSize;
    m_Cursor = other.m_Cursor;
    m_Remaining = other.m_Remaining;
    m_NumWritten = other.m_NumWritten;
    m_ReadMode = other.m_ReadMode;
    return *this;
}

// Retail: 0x063127f0
void MarshalBuffer::Clear()
{
    m_BufferBase = nullptr;
    m_BufferSize = 0;
    m_Cursor = nullptr;
    m_Remaining = 0;
    m_NumWritten = 0;
    m_ReadMode = 1;
}

// Retail: 0x06312810
void MarshalBuffer::UseDefault()
{
    // The shared static buffer.
    static unsigned char gDefaultBuffer[MARSHAL_DEFAULT_BUFFER_SIZE];
    m_BufferBase = gDefaultBuffer;
    m_BufferSize = MARSHAL_DEFAULT_BUFFER_SIZE;
    m_Cursor = gDefaultBuffer;
    m_Remaining = MARSHAL_DEFAULT_BUFFER_SIZE;
    m_NumWritten = 0;
    m_ReadMode = 0;
}

// Retail: 0x06312840
void MarshalBuffer::UseReadBuffer(const unsigned char* data, int size)
{
    m_BufferBase = const_cast<unsigned char*>(data);
    m_BufferSize = size;
    m_Cursor = const_cast<unsigned char*>(data);
    m_Remaining = size;
    m_NumWritten = 0;
    m_ReadMode = 1;
}

// Retail: 0x06312870
void MarshalBuffer::UseWriteBuffer(unsigned char* data, int size)
{
    m_BufferBase = data;
    m_BufferSize = size;
    m_Cursor = data;
    m_Remaining = size;
    m_NumWritten = 0;
    m_ReadMode = 0;
}

// --- Core PutVoid/GetVoid ---

// Retail: 0x06312890
void MarshalBuffer::PutVoid(const void* src, int count)
{
    if (count == 0)
        return;

    unsigned char* dst = m_Cursor;
    const unsigned char* s = static_cast<const unsigned char*>(src);

    // Dwords, then the 0..3 tail bytes, as in the original.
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

// Retail: 0x063128e0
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

// Retail: 0x06312930
void MarshalBuffer::SkipOver(int count)
{
    m_Cursor += count;
    m_Remaining -= count;
}

// --- Primitives ---

// Retail: 0x06263a90
void MarshalBuffer::PutU8(unsigned char value)
{
    PutVoid(&value, 1);
}

// GetU8, GetU16, GetU32 and GetFloat start their result from the value of `this`, so when
// GetVoid reads nothing they return the high byte, the high word, the whole pointer, or the
// pointer's bits as a float. As in the original, on purpose.
// Retail: 0x06263aa0
unsigned char MarshalBuffer::GetU8()
{
    unsigned char v = (unsigned char)((std::uintptr_t)this >> 24);
    GetVoid(&v, 1);
    return v;
}

// Retail: 0x06263ac0
void MarshalBuffer::PutU16(unsigned short value)
{
    PutVoid(&value, 2);
}

// Retail: 0x06263ad0
unsigned short MarshalBuffer::GetU16()
{
    unsigned short v = (unsigned short)((std::uintptr_t)this >> 16);
    GetVoid(&v, 2);
    return v;
}

// Retail: 0x06263b10
void MarshalBuffer::PutU32(unsigned long value)
{
    PutVoid(&value, 4);
}

// Retail: 0x06263af0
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

// Retail: 0x06263b20
float MarshalBuffer::GetFloat()
{
    unsigned long bits = (unsigned long)(std::uintptr_t)this;
    GetVoid(&bits, 4);
    return BitCast<float>(bits);
}

// Retail: 0x06312940
void MarshalBuffer::PutBool(bool value)
{
    // As in the original, writes the byte directly rather than through PutVoid, with no bounds
    // check.
    *m_Cursor = value ? 1 : 0;
    m_Cursor++;
    m_Remaining--;
    m_NumWritten++;
}

// An empty buffer compares the high byte of `this` with 1, as in the original.
// Retail: 0x06312970
bool MarshalBuffer::GetBool()
{
    if (m_Remaining < 1)
        return (unsigned char)((std::uintptr_t)this >> 24) == 1;

    unsigned char v = *m_Cursor;
    m_Cursor++;
    m_Remaining--;
    return v == 1;
}

// --- Strings ---

// Retail: 0x06312ad0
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

// With fewer than 4 bytes left the length is the value of `this`, as in the original; a real
// object address is at least MARSHAL_DEFAULT_BUFFER_SIZE, so that returns NULL. malloc is not
// tested.
// Retail: 0x06312b70
char* MarshalBuffer::GetString()
{
    unsigned int len = (unsigned int)(std::uintptr_t)this;
    if (m_Remaining >= 4)
    {
        len = *reinterpret_cast<unsigned int*>(m_Cursor);
        m_Cursor += 4;
        m_Remaining -= 4;
    }

    if (len == 0xFFFFFFFF || len >= MARSHAL_DEFAULT_BUFFER_SIZE)
        return nullptr;

    char* result = static_cast<char*>(malloc(len + 1));
    GetVoid(result, (int)len);
    result[len] = '\0';
    return result;
}

// Retail: 0x06312bf0
void MarshalBuffer::GetStringToBuffer(char* buf, int maxLen)
{
    // maxLen - 1 is compared unsigned with the length.
    unsigned int const cap = (unsigned int)(maxLen - 1);

    // With fewer than 4 bytes left the length is the value of buf, as in the original; for a
    // real pointer (at least MARSHAL_DEFAULT_BUFFER_SIZE) that ends in buf[0] = 0.
    unsigned int len = (unsigned int)(std::uintptr_t)buf;
    if (m_Remaining >= 4)
    {
        len = *reinterpret_cast<unsigned int*>(m_Cursor);
        m_Cursor += 4;
        m_Remaining -= 4;
    }

    if (len == 0xFFFFFFFF || len >= MARSHAL_DEFAULT_BUFFER_SIZE)
    {
        buf[0] = '\0';
        return;
    }

    if (len > cap)
    {
        // Truncating: only cap bytes fit in buf, but the full len bytes are still consumed so
        // later reads stay cursor-aligned.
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

// Retail: 0x063129a0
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

// The wide twin of GetString (the same `this`-as-length behaviour; malloc not tested).
// Retail: 0x06312a40
wchar_t* MarshalBuffer::GetWstring()
{
    unsigned int charLen = (unsigned int)(std::uintptr_t)this;
    if (m_Remaining >= 4)
    {
        charLen = *reinterpret_cast<unsigned int*>(m_Cursor);
        m_Cursor += 4;
        m_Remaining -= 4;
    }

    if (charLen == 0xFFFFFFFF || charLen >= MARSHAL_DEFAULT_BUFFER_SIZE)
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

// Retail: 0x06313540
void MarshalBuffer::PutFLID(unsigned int id)
{
    memcpy(m_Cursor, &id, 4);
    m_Cursor += 4;
    m_Remaining -= 4;
    m_NumWritten += 4;
}

// Fewer than 4 bytes left returns the value of `this`, as in the original.
// Retail: 0x06313560
unsigned int MarshalBuffer::GetFLID()
{
    if (m_Remaining < 4)
        return (unsigned int)(std::uintptr_t)this;

    unsigned int id = *reinterpret_cast<unsigned int*>(m_Cursor);
    m_Cursor += 4;
    m_Remaining -= 4;
    return id;
}

// --- Complex type marshalling ---

// An upper-bound size from the recursive per-node sizer (FmtStr::Val::GetFlattenedSize),
// Flatten() into a temporary, then exactly what Flatten() reports writing is copied out. The
// allocation is not tested.
// Retail: 0x06312ce0
void MarshalBuffer::PutFmtStr(const FmtStr& fmt)
{
    unsigned int totalSize = 6;
    for (FmtStr::Val const* node = fmt.GetHead(); node != nullptr; node = node->Next)
        totalSize += node->GetFlattenedSize();

    unsigned char* tempBuf = new unsigned char[totalSize];
    int const written = fmt.Flatten(tempBuf, totalSize);
    if (written != 0)
    {
        PutVoid(tempBuf, written);
    }

    delete[] tempBuf;
}

// Unflatten with a size argument of 0; the cursor moves by its result. The original's Unflatten
// ignores the size and reads on past the buffer when the FmtStr there is longer than what is
// left; here an empty FmtStr comes back and nothing moves, as GetVoid moves nothing for a value
// that does not fit.
// Retail: 0x06312dd0
FmtStr MarshalBuffer::GetFmtStr()
{
    FmtStr result;
    if (m_Remaining <= 0 || FmtStrFlatSize(m_Cursor, (unsigned int)m_Remaining) == 0)
        return result;
    int const consumed = result.Unflatten(m_Cursor, 0);
    m_Remaining -= consumed;
    m_Cursor += consumed;
    return result;
}

// ---------------------------------------------------------------------------
// MarshalBuffer::PutEquipDescList / GetEquipDescList.
//
// Wire format: item count (int), then per item: ArchID (u32), Hardpoint (length-prefixed,
// null as -1), Count (int), Health (float), ID (u16 widened to 4 bytes), Equipped (byte
// 0/1), Mission (byte 0/1). EquipDesc::Cached and Owner are not on the wire.
// ---------------------------------------------------------------------------

// Retail: 0x06312ea0
void MarshalBuffer::PutEquipDescList(const EquipDescList& list)
{
    PutInt((int)list.Count());
    for (std::list<EquipDesc>::const_iterator it = list.begin(); it != list.end(); ++it)
    {
        EquipDesc const& item = *it;
        PutU32(item.ArchID);
        PutString(item.Hardpoint.Value);
        PutInt(item.Count);
        PutFloat(item.Health);
        PutU32((unsigned long)item.ID);
        PutU8(item.Equipped ? 1 : 0);
        PutU8(item.Mission ? 1 : 0);
    }
}

// Retail: 0x06312ff0
EquipDescList MarshalBuffer::GetEquipDescList()
{
    EquipDescList result;
    int itemCount = GetInt();
    for (int index = 0; index < itemCount; ++index)
    {
        EquipDesc item;
        item.ArchID = GetU32();

        // As in the original, the malloc'd text is never freed; it leaks on every item.
        char* hpText = GetString();
        CacheString hpCache;
        hpCache.Value = StringAlloc(hpText, false);
        item.SetHardpoint(hpCache);

        item.Count = GetInt();
        item.Health = GetFloat();
        item.ID = (unsigned short)GetU32();
        item.Equipped = GetU8() == 1;
        item.Mission = GetU8() == 1;

        result.Add(item);
    }
    return result;
}

// ---------------------------------------------------------------------------
// MarshalBuffer::PutGoodDescList / GetGoodDescList. Wire format: item count (int), then per
// item GoodID (u32), Count (int), Price (float), Field0C (float).
// ---------------------------------------------------------------------------

// Retail: 0x06313250
void MarshalBuffer::PutGoodDescList(const CGoodDescList& list)
{
    PutInt((int)list.Count());
    MetaNode<GoodDesc>* node = nullptr;
    while (list.Traverse(node, true))
    {
        PutU32(node->Data->GoodID);
        PutInt(node->Data->Count);
        PutFloat(node->Data->Price);
        PutFloat(node->Data->Field0C);
    }
}

// Each element is allocated with new GoodDesc and read straight into.
// Retail: 0x06313330
CGoodDescList MarshalBuffer::GetGoodDescList()
{
    CGoodDescList result;
    int itemCount = GetInt();
    for (int index = 0; index < itemCount; ++index)
    {
        GoodDesc* item = new GoodDesc;
        item->GoodID = GetU32();
        item->Count = GetInt();
        item->Price = GetFloat();
        item->Field0C = GetFloat();
        result.Append(item);
    }
    return result;
}

// The four part ids, the accessory count, then that many accessory ids (signed loop, no clamp
// to 8), with no bounds check.
// Retail: 0x06313590
void MarshalBuffer::PutCostume(const Costume& c)
{
    for (int index = 0; index < 4; ++index)
        PutFLID(c.PartIDs[index]);
    PutFLID(c.AccessoryCount);
    for (int index = 0; index < (int)c.AccessoryCount; ++index)
        PutFLID(c.AccessoryIDs[index]);
}

// The inverse of PutCostume. A short read keeps the previous value. Port-only: in the original a
// short read of the first five dwords stores the hidden return pointer and unwritten accessory
// slots are left unset; here those read as 0 and the local starts zeroed.
// Retail: 0x06313680
Costume MarshalBuffer::GetCostume()
{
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
        c.PartIDs[index] = scratch;
    }
    scratch = 0;
    if (m_Remaining >= 4)
    {
        scratch = *reinterpret_cast<unsigned int*>(m_Cursor);
        m_Cursor += 4;
        m_Remaining -= 4;
    }
    c.AccessoryCount = scratch;
    // The original re-reads the bound from the count every pass, so a count above the eight
    // AccessoryIDs writes the ninth id over the count and runs on past the costume. Here at most
    // eight ids are read and the stored count is at most eight; a negative count reads none, as
    // in the original.
    if ((int)c.AccessoryCount > 8)
        c.AccessoryCount = 8;
    scratch = 0;
    for (int index = 0; index < (int)c.AccessoryCount; ++index)
    {
        if (m_Remaining >= 4)
        {
            scratch = *reinterpret_cast<unsigned int*>(m_Cursor);
            m_Cursor += 4;
            m_Remaining -= 4;
        }
        c.AccessoryIDs[index] = scratch;
    }
    return c;
}

// --- Status ---

// Retail: 0x06263a80
bool MarshalBuffer::IsEmpty() const
{
    return m_Remaining == 0;
}

// Retail: 0x06263a70
int MarshalBuffer::GetNumWritten() const
{
    return m_NumWritten;
}

// Retail: 0x06261d90
unsigned char const* MarshalBuffer::GetBuffer() const
{
    return m_BufferBase;
}

// Retail: 0x062d1ad0
int MarshalBuffer::GetBufferSize() const
{
    return m_BufferSize;
}
