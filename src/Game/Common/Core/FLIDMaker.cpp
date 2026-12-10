// Name ids: FLIDMaker, the CRC hash that turns a name into an id, CreateID, MakeID and
// MakeLocationID, and the IDString and CharacterID types.
//
// The declarations are in FLIDMaker.h.
//
// Retail: Common.dll, Common\FLIDMaker.cpp.

#include "Common/FLIDMaker.h"
#include "Server/IServerTypes.h"

#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"

#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The FLIDMaker CRC state.
struct FlidCRCState
{
    unsigned int Table[256];
    unsigned int RegisterWidth;
    unsigned int CRCWidth;
    unsigned int Polynomial;
    unsigned int XorIn;
    unsigned int XorOut;
    unsigned char ReflectIn;
    unsigned char UseTablePath;
    unsigned int RunningCRC;

    // Feeds one byte into RunningCRC.
    void UpdateCRC(unsigned char byte);
};

// Retail: 0x0630d330
void FlidCRCState::UpdateCRC(unsigned char byte)
{
    if (ReflectIn != 0)
    {
        if (UseTablePath != 0)
        {
            unsigned int crc = RunningCRC;
            RunningCRC = Table[(crc & 0xFF) ^ byte] ^ (crc >> 8);
            return;
        }
        unsigned int shift = CRCWidth - 8;
        RunningCRC =
            ((unsigned int)byte << shift) ^
            Table[RunningCRC & 0xFF] ^
            (RunningCRC >> 8);
        return;
    }

    unsigned int crc = RunningCRC;
    unsigned int shift = CRCWidth - 8;
    if (UseTablePath != 0)
    {
        RunningCRC = Table[((crc >> shift) & 0xFF) ^ byte] ^ (crc << 8);
        return;
    }
    RunningCRC = Table[(crc >> shift) & 0xFF] ^ (crc << 8) ^ byte;
}

FLIDMaker* FLIDMaker::s_TheMaker = nullptr;

// Helpers local to this file.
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
        // CRC-16-CCITT poly 0x1021, MSB-first table.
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
        // Overwrites the low bitCount bits with value's bits reversed.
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

    unsigned int FinalizeStaticID(FlidCRCState* state)
    {
        // The tail of CreateStaticID; bit 31 marks a static id.
        unsigned int width32 = state->RegisterWidth;
        unsigned int crcWidth = state->CRCWidth;
        unsigned int msb = 1u << (crcWidth - 1);
        unsigned int mask = (msb * 2 - 1u) | 1u;
        unsigned int xored = mask & (state->RunningCRC ^ state->XorOut);

        unsigned int folded = 0;
        if (state->ReflectIn == 0)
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
} // namespace

FLIDMaker::FLIDMaker()
    : m_CRCState(nullptr)
    , m_NextDynamicID(1)
{
}

// Retail: 0x0630d030
FLIDMaker::~FLIDMaker()
{
    if (m_CRCState != nullptr)
        ::operator delete(m_CRCState);
}

// Retail: 0x0630cff0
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

// Retail: 0x0630d040
void __cdecl FLIDMaker::Shutdown()
{
    if (s_TheMaker != nullptr)
    {
        delete s_TheMaker;
        s_TheMaker = nullptr;
    }
}

// Retail: 0x0630d070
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

    state->RegisterWidth = 0x20;
    state->CRCWidth = 0x1e;
    state->Polynomial = 0x8005;
    state->XorIn = 0;
    state->XorOut = 0;
    state->ReflectIn = 1;
    state->UseTablePath = 1;
    state->RunningCRC = 0;

    unsigned int byteIndex = 0;
    do
    {
        unsigned int work = byteIndex;
        if (state->ReflectIn != 0)
            work = ReflectBits(byteIndex, 8);

        unsigned int msb = 1u << (state->CRCWidth - 1);
        work = work << (state->CRCWidth - 8);
        int bit = 8;
        do
        {
            if ((msb & work) == 0)
                work = work << 1;
            else
                work = (work * 2) ^ state->Polynomial;
            bit -= 1;
        } while (bit != 0);

        if (state->ReflectIn != 0 && (int)state->CRCWidth > 0)
            work = ReflectBits(work, (int)state->CRCWidth);

        unsigned int mask = (msb * 2 - 1u) | 1u;
        state->Table[byteIndex] = mask & work;
        byteIndex += 1;
    } while (byteIndex < 0x100);

    m_CRCState = state;
    return 1;
}

// Initialize's result is not checked (a failed allocation faults on the next read, as in the
// original). Port-only: the original copies the name into a 0x100-byte stack buffer unbounded;
// here at most 0xff bytes are copied and hashed.
// Retail: 0x0630d1f0
unsigned int FLIDMaker::CreateStaticID(char const* name)
{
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

    m_CRCState->RunningCRC = m_CRCState->XorIn;
    unsigned int remain = length;
    char const* ptr = local;
    while (remain > 0)
    {
        m_CRCState->UpdateCRC((unsigned char)*ptr);
        ptr += 1;
        remain -= 1;
    }

    return FinalizeStaticID(m_CRCState);
}

// Retail: 0x062a3a70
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
    ID = 0;
}

bool IDString::IsEmpty() const
{
    return ID == 0;
}

char const* IDString::GetString() const
{
    // Four rotating 0x20-byte slots; "0x" + hex.
    unsigned int slotOffset = (g_IDStringHexSlot & 3) * ID_STRING_HEX_SLOT_BYTES;
    g_IDStringHexSlot += 1;
    char* slot = g_IDStringHexScratch + slotOffset;
    slot[0] = '0';
    slot[1] = 'x';
    _itoa((int)ID, slot + 2, 16);
    return slot;
}

// ---------------------------------------------------------------------------
// CharacterID — the seven symbols Common.dll exports. All seven are COMMON_API in
// IServerTypes.h, so all seven must have exactly one out-of-line definition, here.
// ---------------------------------------------------------------------------

// Port-only: the original writes only Buffer[0]; here the whole buffer is zeroed (nothing reads
// past the terminator).
// Retail: 0x06261030
CharacterID::CharacterID()
{
    memset(Buffer, 0, sizeof(Buffer));
}

// Retail: 0x06261040
bool CharacterID::IsValid() const
{
    return Buffer[0] != '\0';
}

// One byte only.
// Retail: 0x06261050
void CharacterID::Invalidate()
{
    Buffer[0] = '\0';
}

// A strcpy, not a full-buffer copy.
// Retail: 0x0632e720
CharacterID const& CharacterID::operator=(CharacterID const& other)
{
    strcpy(Buffer, other.Buffer);
    return *this;
}

// The comparisons use DACOM.DLL stricmp.
// Retail: 0x0632e740
bool operator<(CharacterID const& lhs, CharacterID const& rhs)
{
    return CallDacomStricmp(lhs.Buffer, rhs.Buffer) < 0;
}

// Retail: 0x0632e760
bool operator==(CharacterID const& lhs, CharacterID const& rhs)
{
    return CallDacomStricmp(lhs.Buffer, rhs.Buffer) == 0;
}

// Retail: 0x0632e780
bool operator!=(CharacterID const& lhs, CharacterID const& rhs)
{
    return CallDacomStricmp(lhs.Buffer, rhs.Buffer) != 0;
}

// No null or length checks (a null name prints "(null)" in both CRTs). Port-only: the original's
// sprintf is unbounded; here it truncates at the 0x100 buffer.
// Retail: 0x062662d0
unsigned int __cdecl MakeLocationID(unsigned int baseID, char const* name)
{
    char local[0x100];
    _snprintf(local, sizeof(local), "%X_%s", baseID, name);
    local[sizeof(local) - 1] = '\0';
    return CreateID(local);
}

// Lower-cased, CRC from 0xFFFF through g_MakeIDTable. No null check. Port-only: the original's
// copy into the 0x80-byte buffer is unbounded; here at most 0x7f bytes are copied. The original's
// table is initialised data; here the same table is computed on first use.
// Retail: 0x0630e510
unsigned short __cdecl MakeID(char const* name)
{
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
