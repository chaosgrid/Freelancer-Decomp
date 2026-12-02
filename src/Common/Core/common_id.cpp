// Name ids: CFLIDMaker, the CRC hash that turns a name into an id, CreateID, MakeId and
// MakeLocationID, and the ID_String and CHARACTER_ID types.
//
// The declarations are in common_id.h.
//
// Retail: Common.dll, Common\FLIDMaker.cpp.

#include "common_id.h"
#include "server_types.h"

#include "dacom.h"
#include "Core/common_dacom_stricmp.h"

#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Retail FLIDMaker CRC state, 0x41c bytes.
struct FlidCRCState
{
    unsigned int table[256];
    unsigned int registerWidth;
    unsigned int crcWidth;
    unsigned int polynomial;
    unsigned int xorIn;
    unsigned int xorOut;
    unsigned char reflectIn;
    unsigned char useTablePath;
    unsigned char pad[2];
    unsigned int runningCRC;
};

static_assert(sizeof(FlidCRCState) == 0x41c, "CFLIDMaker CRC state must be 0x41c");

FLIDMaker* FLIDMaker::s_TheMaker = nullptr;

namespace
{
    const unsigned int NICKNAME_COPY_BYTES = 256;
    const unsigned int MAKE_ID_COPY_BYTES = 128;
    const unsigned int ID_STRING_HEX_SLOTS = 4;
    const unsigned int ID_STRING_HEX_SLOT_BYTES = 0x20;
    const char g_FlidMakerSource[] = "E:\\FL\\Scratch\\Source\\Common\\FLIDMaker.cpp";

    char g_IDStringHexScratch[ID_STRING_HEX_SLOTS * ID_STRING_HEX_SLOT_BYTES];
    unsigned int g_IDStringHexSlot = 0;

    unsigned short g_MakeIDTable[256];
    bool g_MakeIDTableReady = false;

    void InitMakeIDTable()
    {
        // DAT_063ed230: CRC-16-CCITT poly 0x1021, MSB-first table.
        if (g_MakeIDTableReady)
            return;

        unsigned int byteIndex = 0;
        do
        {
            unsigned int work = byteIndex << 8;
            int bit = 8;
            do
            {
                if ((work & 0x8000) == 0)
                    work = work << 1;
                else
                    work = (work << 1) ^ 0x1021;
                work &= 0xFFFF;
                bit -= 1;
            } while (bit != 0);
            g_MakeIDTable[byteIndex] = (unsigned short)work;
            byteIndex += 1;
        } while (byteIndex < 256);

        g_MakeIDTableReady = true;
    }

    unsigned int ReflectBits(unsigned int value, int bitCount)
    {
        // Overwrites the low BitCount bits with Value's bits reversed (inlined twice in
        // Initialize in retail).
        unsigned int result = value;
        unsigned int source = value;
        int bitIndex = 0;
        while (bitIndex < bitCount)
        {
            unsigned int mask = 1u << ((bitCount - bitIndex) - 1);
            if ((source & 1) == 0)
                result = result & ~mask;
            else
                result = result | mask;
            source >>= 1;
            bitIndex += 1;
        }
        return result;
    }

    void AsciiToLower(char* text, unsigned int length)
    {
        unsigned int index = 0;
        while (index < length)
        {
            unsigned char charValue = (unsigned char)text[index];
            if (charValue >= 'A' && charValue <= 'Z')
                text[index] = (char)(charValue + 32);
            index += 1;
        }
    }

    void UpdateCRC(FlidCRCState* state, unsigned char byte)
    {
        // FUN_0630d330, thiscall on the CRC state.
        if (state->reflectIn != 0)
        {
            if (state->useTablePath != 0)
            {
                unsigned int crc = state->runningCRC;
                state->runningCRC = state->table[(crc & 0xFF) ^ byte] ^ (crc >> 8);
                return;
            }
            unsigned int shift = state->crcWidth - 8;
            state->runningCRC =
                ((unsigned int)byte << shift) ^
                state->table[state->runningCRC & 0xFF] ^
                (state->runningCRC >> 8);
            return;
        }

        unsigned int crc = state->runningCRC;
        unsigned int shift = state->crcWidth - 8;
        if (state->useTablePath != 0)
        {
            state->runningCRC = state->table[((crc >> shift) & 0xFF) ^ byte] ^ (crc << 8);
            return;
        }
        state->runningCRC = state->table[(crc >> shift) & 0xFF] ^ (crc << 8) ^ byte;
    }

    unsigned int FinalizeStaticID(FlidCRCState* state)
    {
        // The tail of CreateStaticID; bit 31 marks a static id.
        unsigned int width32 = state->registerWidth;
        unsigned int crcWidth = state->crcWidth;
        unsigned int msb = 1u << (crcWidth - 1);
        unsigned int mask = (msb * 2 - 1u) | 1u;
        unsigned int xored = mask & (state->runningCRC ^ state->xorOut);

        unsigned int folded = 0;
        if (state->reflectIn == 0)
        {
            folded = xored << (width32 - crcWidth);
        }
        else
        {
            unsigned int shiftPos = 8;
            unsigned int remain = xored;
            if (width32 > 7)
            {
                do
                {
                    unsigned int byte = remain & 0xFF;
                    folded = folded | (byte << (width32 - shiftPos));
                    shiftPos += 8;
                    remain >>= 8;
                } while (shiftPos <= width32);
            }
        }

        return (folded >> (width32 - crcWidth)) | 0x80000000;
    }
}

FLIDMaker::FLIDMaker()
    : m_CRCState(nullptr)
    , m_NextDynamicID(1)
{
}

FLIDMaker::~FLIDMaker()
{
    // FUN_0630d030
    if (m_CRCState != nullptr)
        ::operator delete(m_CRCState);
}

FLIDMaker* __cdecl FLIDMaker::GetInstance()
{
    // VC6 operator new returns null; nothrow here.
    if (s_TheMaker == nullptr)
    {
        s_TheMaker = new (std::nothrow) FLIDMaker();
        if (s_TheMaker == nullptr)
            return nullptr;
    }
    return s_TheMaker;
}

void __cdecl FLIDMaker::Shutdown()
{
    if (s_TheMaker != nullptr)
    {
        delete s_TheMaker;
        s_TheMaker = nullptr;
    }
}

int FLIDMaker::Initialize()
{
    if (m_CRCState != nullptr)
        return 1;

    FlidCRCState* state = (FlidCRCState*)::operator new(sizeof(FlidCRCState), std::nothrow);
    if (state == nullptr)
    {
        m_CRCState = nullptr;
        return 0;
    }

    state->registerWidth = 0x20;
    state->crcWidth = 0x1e;
    state->polynomial = 0x8005;
    state->xorIn = 0;
    state->xorOut = 0;
    state->reflectIn = 1;
    state->useTablePath = 1;
    state->runningCRC = 0; // the two pad bytes +0x416/+0x417 are not written

    unsigned int byteIndex = 0;
    do
    {
        unsigned int work = byteIndex;
        if (state->reflectIn != 0)
            work = ReflectBits(byteIndex, 8);

        unsigned int msb = 1u << (state->crcWidth - 1);
        work = work << (state->crcWidth - 8);
        int bit = 8;
        do
        {
            if ((msb & work) == 0)
                work = work << 1;
            else
                work = (work * 2) ^ state->polynomial;
            bit -= 1;
        } while (bit != 0);

        if (state->reflectIn != 0 && (int)state->crcWidth > 0)
            work = ReflectBits(work, (int)state->crcWidth);

        unsigned int mask = (msb * 2 - 1u) | 1u;
        state->table[byteIndex] = mask & work;
        byteIndex += 1;
    } while (byteIndex < 0x100);

    m_CRCState = state;
    return 1;
}

unsigned int FLIDMaker::CreateStaticID(char const* name)
{
    // FUN_0630d1f0. Initialize's result is not checked (a failed allocation faults on the next
    // read, as in retail). Deviation: retail copies the name into a 0x100-byte stack buffer
    // unbounded; the port copies at most 0xff bytes and hashes what it copied.
    if (m_CRCState == nullptr)
        Initialize();

    if (name == nullptr)
        return 0;

    unsigned int length = (unsigned int)strlen(name);
    if (length > NICKNAME_COPY_BYTES - 1)
        length = NICKNAME_COPY_BYTES - 1;

    char local[NICKNAME_COPY_BYTES];
    memcpy(local, name, length);
    local[length] = '\0';
    AsciiToLower(local, length);

    m_CRCState->runningCRC = m_CRCState->xorIn;
    unsigned int remain = length;
    char const* ptr = local;
    while (remain > 0)
    {
        UpdateCRC(m_CRCState, (unsigned char)*ptr);
        ptr += 1;
        remain -= 1;
    }

    return FinalizeStaticID(m_CRCState);
}

unsigned int FLIDMaker::AllocateObjectID()
{
    unsigned int id = m_NextDynamicID;
    m_NextDynamicID = id + 1;
    return id & 0x3FFFFFFF;
}

unsigned int __cdecl CreateID(char const* name)
{
    FLIDMaker* maker = FLIDMaker::GetInstance();
    if (maker == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_FlidMakerSource, 0x88,
              "Failed to get pointer to global ID maker instance.\n");
        return 0;
    }
    return maker->CreateStaticID(name);
}

void IDString::Clear()
{
    m_ID = 0;
}

bool IDString::IsEmpty() const
{
    return m_ID == 0;
}

char const* IDString::GetString() const
{
    // Four rotating 0x20-byte slots at DAT_0640a780 (counter DAT_0658a818); "0x" + hex.
    unsigned int slotOffset = (g_IDStringHexSlot & 3) * ID_STRING_HEX_SLOT_BYTES;
    g_IDStringHexSlot += 1;
    char* slot = g_IDStringHexScratch + slotOffset;
    slot[0] = '0';
    slot[1] = 'x';
    _itoa((int)m_ID, slot + 2, 16);
    return slot;
}

// ---------------------------------------------------------------------------
// CHARACTER_ID — the seven symbols retail Common.dll exports. See the export
// table transcribed in server_types.h; all seven are COMMON_API there,
// so all seven must have exactly one out-of-line definition, here.
// ---------------------------------------------------------------------------

CharacterID::CharacterID()
{
    // RVA 0x1030. Deviation: retail writes only Buffer[0]; the port zeroes the whole buffer
    // (nothing reads past the terminator).
    memset(m_Buffer, 0, sizeof(m_Buffer));
}

bool CharacterID::IsValid() const
{
    // RVA 0x1040
    return m_Buffer[0] != '\0';
}

void CharacterID::Invalidate()
{
    // RVA 0x1050: one byte only.
    m_Buffer[0] = '\0';
}

CharacterID const& CharacterID::operator=(CharacterID const& other)
{
    // RVA 0xce720: a strcpy loop, not a full-buffer copy.
    strcpy(m_Buffer, other.m_Buffer);
    return *this;
}

// The comparisons (0632e740 / 0632e760 / 0632e780) use DACOM.DLL stricmp.
bool operator<(CharacterID const& lhs, CharacterID const& rhs)
{
    return CallDacomStricmp(lhs.m_Buffer, rhs.m_Buffer) < 0;
}

bool operator==(CharacterID const& lhs, CharacterID const& rhs)
{
    return CallDacomStricmp(lhs.m_Buffer, rhs.m_Buffer) == 0;
}

bool operator!=(CharacterID const& lhs, CharacterID const& rhs)
{
    return CallDacomStricmp(lhs.m_Buffer, rhs.m_Buffer) != 0;
}

unsigned int __cdecl MakeLocationID(unsigned int baseID, char const* name)
{
    // FUN_062662d0. No null or length checks (a null Name prints "(null)" in both CRTs).
    // Deviation: retail's sprintf is unbounded; the port truncates at the 0x100 buffer.
    char local[0x100];
    _snprintf(local, sizeof(local), "%X_%s", baseID, name);
    local[sizeof(local) - 1] = '\0';
    return CreateID(local);
}

unsigned short __cdecl MakeID(char const* name)
{
    // FUN_0630e510: lower-cased, CRC from 0xFFFF through DAT_063ed230. No null check.
    // Deviation: retail's copy into the 0x80-byte buffer is unbounded; the port copies at most
    // 0x7f bytes. DAT_063ed230 is initialised data in retail; the port computes the same table
    // on first use.
    InitMakeIDTable();

    char local[MAKE_ID_COPY_BYTES];
    unsigned int length = 0;
    while (length < MAKE_ID_COPY_BYTES - 1 && name[length] != '\0')
    {
        local[length] = name[length];
        length += 1;
    }
    local[length] = '\0';
    AsciiToLower(local, length);

    unsigned short crc = 0xFFFF;
    unsigned int remain = length;
    char const* ptr = local;
    while (remain > 0)
    {
        unsigned int index = (crc & 0xFFu) ^ (unsigned char)*ptr;
        crc = (unsigned short)(g_MakeIDTable[index] ^ (crc >> 8));
        ptr += 1;
        remain -= 1;
    }
    return crc;
}
