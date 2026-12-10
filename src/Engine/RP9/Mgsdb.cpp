// The hardware-quirk database scanner and matching passes: reads the configuration database
// text, evaluates its "if" conditions against the adapter, driver, OS and memory, and collects
// the matching property sets. Declared in Mgsdb.h.
//
// Retail: rp8.dll, the MGSDB code.

#include "Mgsdb.h"
#include "Port/MsvcrtCompat.h"

#include <windows.h>
#include <winver.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#pragma comment(lib, "version.lib")

// Types and helpers local to this file.
namespace
{
    // The buffer ReadQuoted copies a quoted string into.
    char g_MgsdbQuoted[0x100];

    // The "true" result of EvaluateIf; null is "false", anything else is a message.
    const char* const g_MgsdbTrue = (const char*)1;

    // The characters that may follow a keyword.
    // Retail: 0x06d23c7f
    bool MgsdbIsSeparator(char c)
    {
        return c == '>' || c == '<' || c == '!' || c == '=' || c == ' ' || c == '\r' || c == '\t';
    }

    // EvaluateIf's caps keys: offsets of Rp9Caps8 members in the D3DCAPS8 copy m_Caps.
    // "MaxTextureHeight" has no key, as in the original.
    struct MgsdbCapsKey
    {
        const char* Name;
        unsigned int CapsOffset;
    };

    const MgsdbCapsKey g_MgsdbCapsKeys[] = {
        {"Caps", offsetof(Rp9Caps8, Caps)},
        {"Caps2", offsetof(Rp9Caps8, Caps2)},
        {"Caps3", offsetof(Rp9Caps8, Caps3)},
        {"PresentationIntervals", offsetof(Rp9Caps8, PresentationIntervals)},
        {"CursorCaps", offsetof(Rp9Caps8, CursorCaps)},
        {"DevCaps", offsetof(Rp9Caps8, DevCaps)},
        {"PrimitiveMiscCaps", offsetof(Rp9Caps8, PrimitiveMiscCaps)},
        {"RasterCaps", offsetof(Rp9Caps8, RasterCaps)},
        {"ZCmpCaps", offsetof(Rp9Caps8, ZCmpCaps)},
        {"SrcBlendCaps", offsetof(Rp9Caps8, SrcBlendCaps)},
        {"DestBlendCaps", offsetof(Rp9Caps8, DestBlendCaps)},
        {"AlphaCmpCaps", offsetof(Rp9Caps8, AlphaCmpCaps)},
        {"ShadeCaps", offsetof(Rp9Caps8, ShadeCaps)},
        {"TextureCaps", offsetof(Rp9Caps8, TextureCaps)},
        {"TextureFilterCaps", offsetof(Rp9Caps8, TextureFilterCaps)},
        {"CubeTextureFilterCaps", offsetof(Rp9Caps8, CubeTextureFilterCaps)},
        {"VolumeTextureFilterCaps", offsetof(Rp9Caps8, VolumeTextureFilterCaps)},
        {"TextureAddressCaps", offsetof(Rp9Caps8, TextureAddressCaps)},
        {"VolumeTextureAddressCaps", offsetof(Rp9Caps8, VolumeTextureAddressCaps)},
        {"LineCaps", offsetof(Rp9Caps8, LineCaps)},
        {"MaxTextureWidth", offsetof(Rp9Caps8, MaxTextureWidth)},
        {"MaxVolumeExtent", offsetof(Rp9Caps8, MaxVolumeExtent)},
        {"MaxTextureRepeat", offsetof(Rp9Caps8, MaxTextureRepeat)},
        {"MaxTextureAspectRatio", offsetof(Rp9Caps8, MaxTextureAspectRatio)},
        {"MaxAnisotropy", offsetof(Rp9Caps8, MaxAnisotropy)},
        {"StencilCaps", offsetof(Rp9Caps8, StencilCaps)},
        {"FVFCaps", offsetof(Rp9Caps8, FVFCaps)},
        {"TextureOpCaps", offsetof(Rp9Caps8, TextureOpCaps)},
        {"MaxTextureBlendStages", offsetof(Rp9Caps8, MaxTextureBlendStages)},
        {"MaxSimultaneousTextures", offsetof(Rp9Caps8, MaxSimultaneousTextures)},
        {"VertexProcessingCaps", offsetof(Rp9Caps8, VertexProcessingCaps)},
        {"MaxActiveLights", offsetof(Rp9Caps8, MaxActiveLights)},
        {"MaxUserClipPlanes", offsetof(Rp9Caps8, MaxUserClipPlanes)},
        {"MaxVertexBlendMatrices", offsetof(Rp9Caps8, MaxVertexBlendMatrices)},
        {"MaxVertexBlendMatrixIndex", offsetof(Rp9Caps8, MaxVertexBlendMatrixIndex)},
        {"MaxPrimitiveCount", offsetof(Rp9Caps8, MaxPrimitiveCount)},
        {"MaxVertexIndex", offsetof(Rp9Caps8, MaxVertexIndex)},
        {"MaxStreams", offsetof(Rp9Caps8, MaxStreams)},
        {"MaxStreamStride", offsetof(Rp9Caps8, MaxStreamStride)},
        {"VertexShaderVersion", offsetof(Rp9Caps8, VertexShaderVersion)},
        {"MaxVertexShaderConst", offsetof(Rp9Caps8, MaxVertexShaderConst)},
        {"PixelShaderVersion", offsetof(Rp9Caps8, PixelShaderVersion)},
    };
} // namespace

// ---- record set ----

// Retail: 0x06d22810
MgsdbRecordSet::MgsdbRecordSet(MgsdbDatabase* inOwner) : Owner(inOwner)
{
}

// Retail: 0x06d22851
void MgsdbRecordSet::Insert(const char* name, const char* value)
{
    for (size_t index = 0; index < Records.size(); ++index)
    {
        if (_stricmp(Records[index].Name.c_str(), name) == 0)
        {
            Records[index].Value = value;
            return;
        }
    }
    MgsdbRecord record;
    record.Name = name;
    record.Value = value;
    Records.push_back(record);
}

// Retail: 0x06d22bdf
bool MgsdbRecordSet::Find(const char* name, char* out, size_t outSize) const
{
    for (size_t index = 0; index < Records.size(); ++index)
    {
        if (_stricmp(Records[index].Name.c_str(), name) == 0)
        {
            strncpy(out, Records[index].Value.c_str(), outSize);
            return true;
        }
    }
    return false;
}

// Retail: 0x06d27cd7
void MgsdbReplay(MgsdbRecordSet* target, const MgsdbRecordSet* source)
{
    for (size_t index = 0; index < source->Records.size(); ++index)
        target->Insert(source->Records[index].Name.c_str(), source->Records[index].Value.c_str());
}

// ---- object ----

// Retail: 0x06d27d63
MgsdbDatabase* MgsdbDatabase::Create()
{
    return new (std::nothrow) MgsdbDatabase();
}

// The original leaves the scanner fields, the three counters and the two copied structs
// unwritten (Load writes all of them before anything reads them); they start zeroed here.
// Retail: 0x06d25e9a
MgsdbDatabase::MgsdbDatabase()
    : m_Buffer(nullptr), m_Cursor(nullptr), m_End(nullptr), m_LineStart(nullptr), m_Line(0),
      m_Records(nullptr), m_ErrorFlag(false), m_CPUSpeed(0), m_Ram(0), m_VideoRam(0)
{
    memset(&m_Ident, 0, sizeof(m_Ident));
    memset(&m_Caps, 0, sizeof(m_Caps));
}

// The live record set, then every propertyset's record set; the detail map only
// aliases sets owned elsewhere. The strings and maps release themselves.
// Retail: 0x06d26172
MgsdbDatabase::~MgsdbDatabase()
{
    delete m_Records;
    for (std::map<std::string, MgsdbRecordSet*>::iterator it = m_PropertySets.begin();
         it != m_PropertySets.end(); ++it)
    {
        delete it->second;
    }
}

// Retail: 0x06d27da0
void MgsdbDatabase::Destroy()
{
    delete this;
}

// Retail: 0x06d27ff0
MgsdbRecordSet* MgsdbDatabase::GetRecords()
{
    return m_Records;
}

// Retail: 0x06d22c93
MgsdbRecordSet* MgsdbDatabase::FindPropertySet(const char* name)
{
    std::map<std::string, MgsdbRecordSet*>::iterator it = m_PropertySets.find(std::string(name));
    if (it == m_PropertySets.end())
        return nullptr;
    return it->second;
}

// Retail: 0x06d28010
const char* MgsdbDatabase::GetDeviceName() const
{
    return m_DeviceName.c_str();
}

// Retail: 0x06d28050
const char* MgsdbDatabase::GetVendorName() const
{
    return m_VendorName.c_str();
}

// Retail: 0x06d28090
bool MgsdbDatabase::HasError() const
{
    return m_ErrorFlag;
}

// Retail: 0x06d280b0
const char* MgsdbDatabase::GetError() const
{
    return m_Error.c_str();
}

// The scanner buffer ends with one CR sentinel; remaining slack is uninitialized.
// Retail: 0x06d25808
bool MgsdbDatabase::Load(const char* path, const Rp9Identifier8* ident,
                          const Rp9Caps8* caps, unsigned long ram, unsigned long videoRam,
                          unsigned long cpuSpeed)
{
    if (m_Records == nullptr)
        m_Records = new (std::nothrow) MgsdbRecordSet(this);
    m_CPUSpeed = cpuSpeed;
    m_Ram = ram;
    m_VideoRam = videoRam;
    m_Ident = *ident;
    m_Caps = *caps;
    m_ErrorFlag = false;

    if ((m_Ident.DriverVersion.HighPart | m_Ident.DriverVersion.LowPart) == 0)
    {
        DWORD handle = 0;
        const DWORD size = GetFileVersionInfoSizeA(m_Ident.Driver, &handle);
        if (size != 0)
        {
            unsigned char* block = new unsigned char[size];
            BOOL ok = GetFileVersionInfoA(m_Ident.Driver, handle, size, block);
            if (ok != 0)
            {
                void* fixed = nullptr;
                UINT fixedSize = 0;
                ok = VerQueryValueA(block, "\\", &fixed, &fixedSize);
                if (ok != 0)
                {
                    unsigned long info[13];
                    memcpy(info, fixed, sizeof(info));
                    m_Ident.DriverVersion.HighPart = (LONG)info[2];
                    m_Ident.DriverVersion.LowPart = info[3];
                }
            }
            delete[] block;
        }
    }

    const HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                    0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        m_Error = "Cannot find file";
        return false;
    }
    const DWORD size = GetFileSize(file, nullptr);
    m_Buffer = new char[size + 0x10];
    DWORD read = 0;
    ReadFile(file, m_Buffer, size, &read, nullptr);
    CloseHandle(file);
    m_Buffer[size] = '\r';
    m_Cursor = m_Buffer;
    m_LineStart = m_Cursor;
    m_Line = 1;
    m_End = m_Buffer + size;

    bool result = false;
    if (ReadPropertySets() && ReadLeadingApplyToAll() && ReadVendorDevice() &&
        ReadTrailingApplyToAll())
    {
        result = true;
    }
    delete[] m_Buffer;
    return result;
}

// ---- scanner ----

// Retail: 0x06d22ed0
void MgsdbDatabase::SkipLine()
{
    do
    {
        ++m_Cursor;
        if (m_Cursor[-1] == '\r')
            break;
    } while (m_Cursor < m_End);
    if (m_Cursor < m_End && *m_Cursor == '\n')
        ++m_Cursor;
    m_LineStart = m_Cursor;
    ++m_Line;
}

// Retail: 0x06d22f4d
void MgsdbDatabase::SkipWhite()
{
    while (*m_Cursor == ' ' || *m_Cursor == '\t')
        ++m_Cursor;
}

// Only the first error is kept: "<message> on line <n> - '<first 0x24 chars of the line>'".
// Retail: 0x06d22f85
void MgsdbDatabase::SetError(const char* message)
{
    if (m_ErrorFlag)
        return;
    char snippet[0x28];
    const char* source = m_LineStart;
    char* dest = snippet;
    while (*source != '\r' && dest != snippet + 0x24)
        *dest++ = *source++;
    if (dest == snippet + 0x24)
    {
        *dest++ = '.';
        *dest++ = '.';
        *dest++ = '.';
    }
    *dest = '\0';
    char text[0x100];
    _snprintf(text, 0x100, "%s on line %d - '%s'", message, (int)m_Line, snippet);
    m_Error = text;
    m_ErrorFlag = true;
}

// Retail: 0x06d233dd
int MgsdbDatabase::ReadHexDigit()
{
    const char c = *m_Cursor;
    if (c >= '0' && c <= '9')
    {
        ++m_Cursor;
        return c - '0';
    }
    if (c >= 'a' && c <= 'f')
    {
        ++m_Cursor;
        return c - 0x57;
    }
    if (c > '@' && c < 'G')
    {
        ++m_Cursor;
        return c - 0x37;
    }
    return -1;
}

// Retail: 0x06d234a6
unsigned long MgsdbDatabase::ReadNumber()
{
    SkipWhite();
    if (m_Cursor[0] == '0' && m_Cursor[1] == 'x')
    {
        m_Cursor += 2;
        int digit = ReadHexDigit();
        if (digit == -1)
        {
            SetError("Number expected");
            return 0xFFFFFFFF;
        }
        unsigned long value = 0;
        unsigned long count = 0;
        do
        {
            if (count > 7)
            {
                SetError("Number too large");
                return 0xFFFFFFFF;
            }
            value = value * 0x10 + (unsigned long)digit;
            ++count;
            digit = ReadHexDigit();
        } while (digit != -1);
        SkipWhite();
        return value;
    }
    if (*m_Cursor < '0' || *m_Cursor > '9')
    {
        SetError("Number expected");
        return 0xFFFFFFFF;
    }
    unsigned long value = (unsigned long)ReadHexDigit();
    if (value == 0xFFFFFFFF)
    {
        SetError("Number expected");
        return 0xFFFFFFFF;
    }
    for (;;)
    {
        if (!(*m_Cursor > '/' && *m_Cursor < ':'))
            break;
        const int digit = ReadHexDigit();
        if (digit == -1)
            break;
        value = value * 10 + (unsigned long)digit;
    }
    SkipWhite();
    return value;
}

// No end-of-line stop: up to 0xFF characters until the closing quote.
// Retail: 0x06d23639
const char* MgsdbDatabase::ReadQuoted()
{
    SkipWhite();
    const char first = *m_Cursor++;
    if (first != '"')
    {
        SetError("Expecting ");
        return nullptr;
    }
    char* out = g_MgsdbQuoted;
    do
    {
        if (*m_Cursor == '"')
        {
            *out = '\0';
            ++m_Cursor;
            SkipWhite();
            return g_MgsdbQuoted;
        }
        *out++ = *m_Cursor++;
    } while (out <= g_MgsdbQuoted + 0xFF);
    SetError("String too long");
    return nullptr;
}

// "name" or "name = value": the name and an unquoted value are lowercased, a quoted value is
// kept with both quotes (the cursor stays on the closing one). Returns an error message or null.
// Retail: 0x06d236f4
const char* MgsdbDatabase::ReadFlag(MgsdbRecordSet* target)
{
    char name[0x100];
    char* pos = name;
    while (*m_Cursor != ' ' && *m_Cursor != '=' && *m_Cursor != '\r')
    {
        char c = *m_Cursor++;
        if (c > '@' && c < '[')
            c = (char)(c + ' ');
        *pos++ = c;
        if (pos == name + 0xFE)
            return "Flag too long";
    }
    *pos = '\0';
    SkipWhite();

    char value[0x100];
    pos = value;
    if (*m_Cursor != '\r')
    {
        if (*m_Cursor != '=')
            return "flag = xxx expected";
        ++m_Cursor;
        SkipWhite();
        if (*m_Cursor == '"')
        {
            do
            {
                *pos++ = *m_Cursor++;
                if (pos == value + 0xFE)
                    return "Flag too long";
            } while (*m_Cursor != '"' && *m_Cursor != '\r');
            if (*m_Cursor != '"')
                return "Missing Quote";
            *pos++ = '"';
            if (pos == value + 0xFE)
                return "Flag too long";
        }
        else
        {
            while (*m_Cursor != ' ' && *m_Cursor != '\r')
            {
                char c = *m_Cursor++;
                if (c > '@' && c < '[')
                    c = (char)(c + ' ');
                *pos++ = c;
                if (pos == value + 0xFE)
                    return "Flag too long";
            }
        }
    }
    *pos = '\0';
    target->Insert(name, value);
    if (_stricmp("OverallGraphicDetail", name) == 0)
        m_DetailSets[std::string(value)] = target;
    return nullptr;
}

// Retail: 0x06d23cc9
unsigned long MgsdbDatabase::ReadGUIDWord()
{
    const int a = ReadHexDigit();
    if (a == -1)
        return 0xFFFFFFFF;
    const int b = ReadHexDigit();
    if (b == -1)
        return 0xFFFFFFFF;
    const int c = ReadHexDigit();
    if (c == -1)
        return 0xFFFFFFFF;
    const unsigned long d = (unsigned long)ReadHexDigit();
    if (d == 0xFFFFFFFF)
        return 0xFFFFFFFF;
    return ((unsigned long)a << 12) | ((unsigned long)b << 8) |
           ((unsigned long)c << 4) | d;
}

// Retail: 0x06d23d5f
unsigned long MgsdbDatabase::ReadGUIDWordSwapped()
{
    const unsigned long word = ReadGUIDWord();
    if (word == 0xFFFFFFFF)
        return 0xFFFFFFFF;
    return ((word & 0xFF00) >> 8) + (word & 0xFF) * 0x100;
}

// Does not move the cursor.
// Retail: 0x06d23d9b
bool MgsdbDatabase::Match(const char* keyword) const
{
    const size_t length = strlen(keyword);
    return _strnicmp(m_Cursor, keyword, length) == 0 && MgsdbIsSeparator(m_Cursor[length]);
}

// The key of an "if": the machine value it names in *current, and in *kind what the value
// side is read as (a number, an OS name, a GUID or a driver version). False for an unknown key.
bool MgsdbDatabase::ReadIfKey(unsigned long* current, int* kind)
{
    if (Match("cpuspeed"))
    {
        *current = m_CPUSpeed;
        m_Cursor += strlen("cpuspeed");
    }
    else if (Match("ram"))
    {
        *current = m_Ram;
        m_Cursor += strlen("ram");
    }
    else
    {
        bool found = false;
        for (size_t index = 0; index < sizeof(g_MgsdbCapsKeys) / sizeof(g_MgsdbCapsKeys[0]); ++index)
        {
            if (!Match(g_MgsdbCapsKeys[index].Name))
                continue;

            *current = *(const unsigned long*)((const unsigned char*)&m_Caps + g_MgsdbCapsKeys[index].CapsOffset);
            m_Cursor += strlen(g_MgsdbCapsKeys[index].Name);
            found = true;
            break;
        }
        if (!found)
        {
            if (Match("videoram"))
            {
                *current = m_VideoRam;
                m_Cursor += 8;
            }
            else if (Match("subsysid"))
            {
                *current = m_Ident.SubSysId;
                m_Cursor += 8;
            }
            else if (Match("revision"))
            {
                *current = m_Ident.Revision;
                m_Cursor += 8;
            }
            else if (Match("guid"))
            {
                *kind = MGSDB_KIND_GUID;
                m_Cursor += 4;
            }
            else if (Match("driver"))
            {
                *kind = MGSDB_KIND_DRIVER;
                m_Cursor += 6;
            }
            else if (Match("os"))
            {
                OSVERSIONINFOA version;
                version.dwOSVersionInfoSize = sizeof(version);
#pragma warning(push)
#pragma warning(disable : 4996)
                GetVersionExA(&version);
#pragma warning(pop)
                if (version.dwPlatformId == VER_PLATFORM_WIN32_NT)
                {
                    *current = MGSDB_OS_WIN_XP;
                    if (version.dwMajorVersion == 5 && version.dwBuildNumber < 0xA28)
                        *current = MGSDB_OS_WIN2K;
                }
                else
                {
                    *current = MGSDB_OS_WIN_ME;
                    if ((version.dwBuildNumber & 0xFFFF) < 0x8AF)
                        *current = MGSDB_OS_WIN98_SE;
                    if ((version.dwBuildNumber & 0xFFFF) < 1999)
                        *current = MGSDB_OS_WIN98;
                    if ((version.dwBuildNumber & 0xFFFF) < 0x3B7)
                        *current = MGSDB_OS_WIN95;
                }
                *kind = MGSDB_KIND_OS;
                m_Cursor += 2;
            }
            else
            {
                return false;
            }
        }
    }
    return true;
}

// The operator: == = -> 0, != <> -> 1, > -> 2, < -> 3, >= => -> 4, <= =< -> 5, & -> 6. False for
// an unknown one.
bool MgsdbDatabase::ReadIfOperator(unsigned long* op)
{
    if (m_Cursor[0] == '=' && m_Cursor[1] == '=')
    {
        m_Cursor += 2;
        *op = MGSDB_OP_EQ;
    }
    else if (m_Cursor[0] == '!' && m_Cursor[1] == '=')
    {
        m_Cursor += 2;
        *op = MGSDB_OP_NE;
    }
    else if (m_Cursor[0] == '<' && m_Cursor[1] == '>')
    {
        m_Cursor += 2;
        *op = MGSDB_OP_NE;
    }
    else if (m_Cursor[0] == '=' && m_Cursor[1] == '>')
    {
        m_Cursor += 2;
        *op = MGSDB_OP_GE;
    }
    else if (m_Cursor[0] == '=' && m_Cursor[1] == '<')
    {
        m_Cursor += 2;
        *op = MGSDB_OP_LE;
    }
    else if (m_Cursor[0] == '<' && m_Cursor[1] == '=')
    {
        m_Cursor += 2;
        *op = MGSDB_OP_LE;
    }
    else if (m_Cursor[0] == '>' && m_Cursor[1] == '=')
    {
        m_Cursor += 2;
        *op = MGSDB_OP_GE;
    }
    else if (*m_Cursor == '=')
    {
        ++m_Cursor;
        *op = MGSDB_OP_EQ;
    }
    else if (*m_Cursor == '>')
    {
        ++m_Cursor;
        *op = MGSDB_OP_GT;
    }
    else if (*m_Cursor == '<')
    {
        ++m_Cursor;
        *op = MGSDB_OP_LT;
    }
    else
    {
        if (*m_Cursor != '&')
            return false;
        ++m_Cursor;
        *op = MGSDB_OP_AND;
    }
    return true;
}

// "guid <op> {GUID}" against the device identifier; only == and != are allowed.
const char* MgsdbDatabase::CompareGuid(unsigned long op)
{
    if (op >= MGSDB_OP_GT)
        return "Only == or != allowed";
    unsigned long guid[4];
    const unsigned long w1 = ReadGUIDWord();
    if (w1 == 0xFFFFFFFF)
        return "Invalid GUID";
    unsigned long w2 = ReadGUIDWord();
    if (w2 == 0xFFFFFFFF)
        return "Invalid GUID";
    guid[0] = w1 * 0x10000 + w2;
    if (*m_Cursor++ != '-')
        return "Invalid GUID";
    const unsigned long w3 = ReadGUIDWord();
    if (w3 == 0xFFFFFFFF)
        return "Invalid GUID";
    if (*m_Cursor++ != '-')
        return "Invalid GUID";
    const unsigned long w4 = ReadGUIDWord();
    if (w4 == 0xFFFFFFFF)
        return "Invalid GUID";
    guid[1] = w4 * 0x10000 + w3;
    if (*m_Cursor++ != '-')
        return "Invalid GUID";
    const unsigned long b1 = ReadGUIDWordSwapped();
    if (b1 == 0xFFFFFFFF)
        return "Invalid GUID";
    if (*m_Cursor++ != '-')
        return "Invalid GUID";
    const unsigned long b2 = ReadGUIDWordSwapped();
    if (b2 == 0xFFFFFFFF)
        return "Invalid GUID";
    guid[2] = b2 * 0x10000 + b1;
    const unsigned long b3 = ReadGUIDWordSwapped();
    if (b3 == 0xFFFFFFFF)
        return "Invalid GUID";
    const unsigned long b4 = ReadGUIDWordSwapped();
    if (b4 == 0xFFFFFFFF)
        return "Invalid GUID";
    guid[3] = b4 * 0x10000 + b3;
    const bool equal = memcmp(guid, &m_Ident.DeviceIdentifier, 0x10) == 0;
    if (op == MGSDB_OP_EQ)
        return equal ? g_MgsdbTrue : nullptr;
    return equal ? nullptr : g_MgsdbTrue;
}

// "driver <op> A.B.C.D" against the driver version.
const char* MgsdbDatabase::CompareDriverVersion(unsigned long op)
{
    // A.B.C.D against DriverVersion: HighPart = A<<16 + B (signed), LowPart = C<<16 + D.
    // As in retail, the second and fourth checks test A and C again, not B and D.
    const unsigned long a = ReadNumber();
    if (a == 0xFFFFFFFF || *m_Cursor++ != '.')
        return "Invalid driver number";
    const unsigned long b = ReadNumber();
    const long rhsHi = (long)(a * 0x10000 + b);
    if (a == 0xFFFFFFFF || *m_Cursor++ != '.')
        return "Invalid driver number";
    const unsigned long c = ReadNumber();
    if (c == 0xFFFFFFFF || *m_Cursor++ != '.')
        return "Invalid driver number";
    const unsigned long d = ReadNumber();
    const unsigned long rhsLo = c * 0x10000 + d;
    if (c == 0xFFFFFFFF)
        return "Invalid driver number";
    const unsigned long lo = m_Ident.DriverVersion.LowPart;
    const long hi = m_Ident.DriverVersion.HighPart;
    switch (op)
    {
    case MGSDB_OP_EQ:
        return (lo == rhsLo && hi == rhsHi) ? g_MgsdbTrue : nullptr;
    case MGSDB_OP_NE:
        return (lo == rhsLo && hi == rhsHi) ? nullptr : g_MgsdbTrue;
    case MGSDB_OP_GT:
        return (hi < rhsHi || (hi <= rhsHi && lo <= rhsLo)) ? nullptr : g_MgsdbTrue;
    case MGSDB_OP_LT:
        return (rhsHi < hi || (rhsHi <= hi && rhsLo <= lo)) ? nullptr : g_MgsdbTrue;
    case MGSDB_OP_GE:
        return (hi < rhsHi || (hi <= rhsHi && lo < rhsLo)) ? nullptr : g_MgsdbTrue;
    case MGSDB_OP_LE:
        return (rhsHi < hi || (rhsHi <= hi && rhsLo < lo)) ? nullptr : g_MgsdbTrue;
    default:
        return "Invalid";
    }
}

// "<number key> <op> <number>" or "os <op> <os name>" against the key's value.
const char* MgsdbDatabase::CompareIfValue(unsigned long current, int kind, unsigned long op)
{
    unsigned long rhs = 0;
    if (kind == MGSDB_KIND_OS)
    {
        if (Match("win95"))
        {
            rhs = MGSDB_OS_WIN95;
            m_Cursor += 5;
        }
        else if (Match("win98"))
        {
            rhs = MGSDB_OS_WIN98;
            m_Cursor += 5;
        }
        else if (Match("win98se"))
        {
            rhs = MGSDB_OS_WIN98_SE;
            m_Cursor += 7;
        }
        else if (Match("winme"))
        {
            rhs = MGSDB_OS_WIN_ME;
            m_Cursor += 5;
        }
        else if (Match("win2k"))
        {
            rhs = MGSDB_OS_WIN2K;
            m_Cursor += 5;
        }
        else if (Match("winxp"))
        {
            rhs = MGSDB_OS_WIN_XP;
            m_Cursor += 5;
        }
        else
        {
            return "Unknown OS";
        }
    }
    else
    {
        rhs = ReadNumber();
        if (rhs == 0xFFFFFFFF)
            return "Number expected";
    }
    switch (op)
    {
    case MGSDB_OP_EQ:
        return current == rhs ? g_MgsdbTrue : nullptr;
    case MGSDB_OP_NE:
        return current == rhs ? nullptr : g_MgsdbTrue;
    case MGSDB_OP_GT:
        return rhs < current ? g_MgsdbTrue : nullptr;
    case MGSDB_OP_LT:
        return current < rhs ? g_MgsdbTrue : nullptr;
    case MGSDB_OP_GE:
        return current < rhs ? nullptr : g_MgsdbTrue;
    case MGSDB_OP_LE:
        return rhs < current ? nullptr : g_MgsdbTrue;
    case MGSDB_OP_AND:
        return (current & rhs) == 0 ? nullptr : g_MgsdbTrue;
    default:
        return "Invalid";
    }
}

// "<key> <op> <value>": g_MgsdbTrue / null for true / false, otherwise the error message.
// Retail: 0x06d23e0a
const char* MgsdbDatabase::EvaluateIf()
{
    unsigned long current = 0;
    int kind = MGSDB_KIND_NUMBER;
    SkipWhite();
    if (!ReadIfKey(&current, &kind))
        return "Unknown value";

    SkipWhite();
    unsigned long op = MGSDB_OP_EQ;
    if (!ReadIfOperator(&op))
        return "Unknown operator";
    SkipWhite();

    if (kind == MGSDB_KIND_GUID)
        return CompareGuid(op);
    if (kind == MGSDB_KIND_DRIVER)
        return CompareDriverVersion(op);
    return CompareIfValue(current, kind, op);
}

// ---- passes ----

// Pass 1: "propertyset = "name"" definitions, each body read into its own record set, until
// "vendor" or "applytoall".
// Retail: 0x06d266f2
bool MgsdbDatabase::ReadPropertySets()
{
    for (;;)
    {
        if (Match("propertyset"))
        {
            m_Cursor += 11;
            SkipWhite();
            if (*m_Cursor != '=')
            {
                SetError("Missing =");
                return false;
            }
            ++m_Cursor;
            const char* quoted = ReadQuoted();
            if (quoted == nullptr)
                return false;
            const std::string name(quoted);
            SkipLine();
            MgsdbRecordSet* set = new (std::nothrow) MgsdbRecordSet(this);
            if (!ReadBlock(set))
            {
                delete set;
                return false;
            }
            // A second definition of the same name replaces the pointer; the old set is not
            // freed, as in the original.
            m_PropertySets[name] = set;
        }
        else if (Match("vendor") || Match("applytoall"))
        {
            return true;
        }
        SkipLine();
        if (m_End <= m_Cursor)
            return true;
    }
}

// Pass 2: every "applytoall" block into the live set until "vendor". The line the block
// stopped on is skipped as well.
// Retail: 0x06d26627
bool MgsdbDatabase::ReadLeadingApplyToAll()
{
    do
    {
        if (Match("applytoall"))
        {
            SkipLine();
            if (!ReadBlock(m_Records))
                return false;
        }
        else if (Match("vendor"))
        {
            break;
        }
        SkipLine();
    } while (m_Cursor < m_End);
    return true;
}

// Pass 3: the first "vendor = <id> "name"" (or "vendor = unknown") whose id is the adapter's,
// its vendor-wide lines, then the first "<id> = "name"" (or "unknown = ...") device line whose
// id is the adapter's and that device's block, all into the live set.
// Retail: 0x06d26b14
bool MgsdbDatabase::ReadVendorDevice()
{
    unsigned long vendor = 0xFFFFFFFF;
    do
    {
        if (Match("vendor"))
        {
            m_Cursor += 6;
            SkipWhite();
            if (*m_Cursor == '=')
            {
                ++m_Cursor;
                if (Match("unknown"))
                {
                    // The cursor stays on "unknown".
                    vendor = m_Ident.VendorId;
                    break;
                }
                const unsigned long id = ReadNumber();
                if (id == m_Ident.VendorId)
                {
                    vendor = id;
                    break;
                }
            }
        }
        else if (Match("applytoall"))
        {
            break;
        }
        SkipLine();
    } while (m_Cursor < m_End);
    if (vendor == 0xFFFFFFFF)
        return true;

    const char* quoted = ReadQuoted();
    if (quoted == nullptr)
        return false;
    m_VendorName = quoted;

    do
    {
        SkipLine();
        if (Match("vendor"))
            continue;

        SkipWhite();
        if (*m_Cursor > '/' && *m_Cursor < ':')
            break;
        if (*m_Cursor != '\r' && !(m_Cursor[0] == '/' && m_Cursor[1] == '/') &&
            !ReadBlock(m_Records))
        {
            return false;
        }
    } while (m_Cursor < m_End);

    unsigned long device = 0xFFFFFFFF;
    do
    {
        if (Match("vendor"))
            break;
        if (Match("unknown"))
        {
            device = m_Ident.DeviceId;
            m_Cursor += strlen("unknown");
            SkipWhite();
            break;
        }
        SkipWhite();
        if (*m_Cursor > '/' && *m_Cursor < ':')
        {
            const unsigned long id = ReadNumber();
            if (id == m_Ident.DeviceId)
            {
                device = id;
                break;
            }
        }
        SkipLine();
    } while (m_Cursor < m_End);
    if (device == 0xFFFFFFFF)
        return true;

    if (*m_Cursor != '=')
    {
        SetError("xxx = Device Name expected");
        return false;
    }
    ++m_Cursor;
    quoted = ReadQuoted();
    if (quoted == nullptr)
        return false;
    m_DeviceName = quoted;
    SkipLine();
    return ReadBlock(m_Records);
}

// Pass 4: every remaining "applytoall" block into the live set.
// Retail: 0x06d26699
bool MgsdbDatabase::ReadTrailingApplyToAll()
{
    do
    {
        if (Match("applytoall"))
        {
            SkipLine();
            if (!ReadBlock(m_Records))
                return false;
        }
        SkipLine();
    } while (m_Cursor < m_End);
    return true;
}

// Reads flags and property sets while tracking nested IF states.
// Retail: 0x06d27198
bool MgsdbDatabase::ReadBlock(MgsdbRecordSet* target)
{
    int stack[0x100];
    int depth = 0;
    int state = 0;
    bool first = true;
    do
    {
        if (!first)
            SkipLine();
        else
            first = false;
        if (Match("vendor"))
            return true;
        SkipWhite();
        if (*m_Cursor == '\r' || (m_Cursor[0] == '/' && m_Cursor[1] == '/') ||
            (*m_Cursor >= '0' && *m_Cursor <= '9') || Match("unknown"))
        {
            continue;
        }
        if (Match("break"))
            break;
        if (Match("MaxOverallGraphicDetail"))
        {
            m_Cursor += strlen("MaxOverallGraphicDetail");
            SkipWhite();
            if (*m_Cursor != '=')
            {
                SetError("Expecting '=', didn't get it");
                return false;
            }
            ++m_Cursor;
            SkipWhite();
            const unsigned long maximum = ReadNumber();
            if (maximum == 0xFFFFFFFF)
            {
                SetError("MaxOverallGraphicDetail did not specify a number!");
                return false;
            }
            char detail[0x10];
            memset(detail, 0, sizeof(detail));
            detail[0] = '0';
            char maxText[0x10];
            sprintf(maxText, "%d", (int)maximum);
            if (!m_Records->Find("OverallGraphicDetail", detail, 0x10) ||
                (unsigned long)MsvcrtAtoi(detail) <= maximum)
                continue;

            std::map<std::string, MgsdbRecordSet*>::iterator it =
                m_DetailSets.find(std::string(maxText));
            if (it == m_DetailSets.end())
            {
                SetError("Unrecognized graphic detail");
                return false;
            }
            MgsdbReplay(m_Records, it->second);
            continue;
        }
        if (Match("if"))
        {
            m_Cursor += 2;
            const char* result = EvaluateIf();
            stack[depth] = state;
            ++depth;
            if (depth == 0x10)
            {
                SetError("IF's nested too deep");
                return false;
            }
            if (result == g_MgsdbTrue)
            {
                if (state != 2)
                    state = 1;
            }
            else if (result == nullptr)
            {
                state = 2;
            }
            else
            {
                SetError(result);
                return false;
            }
            continue;
        }
        if (Match("endif"))
        {
            if (depth == 0)
            {
                SetError("Unexpected ENDIF");
                return false;
            }
            --depth;
            state = stack[depth];
            continue;
        }
        if (state != 0 && state != 1)
            continue;
        if (Match("propertyset"))
        {
            m_Cursor += 11;
            SkipWhite();
            if (*m_Cursor != '=')
            {
                SetError("Missing =");
                return false;
            }
            ++m_Cursor;
            const char* quoted = ReadQuoted();
            if (quoted == nullptr)
                return false;
            std::map<std::string, MgsdbRecordSet*>::iterator it =
                m_PropertySets.find(std::string(quoted));
            if (it == m_PropertySets.end())
            {
                SetError("Unrecognized property set");
                return false;
            }
            MgsdbReplay(target, it->second);
            continue;
        }
        const char* message = ReadFlag(target);
        if (message != nullptr)
        {
            SetError(message);
            return false;
        }
    } while (m_Cursor < m_End);
    if (state == 0 && depth == 0)
        return true;
    SetError("Bad IF/ENDIF");
    return false;
}
