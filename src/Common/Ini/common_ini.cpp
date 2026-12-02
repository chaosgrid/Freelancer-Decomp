// INI_Reader and the number and string parsing behind it: text INI files and binary BINI files.
//
// INI_Reader reads either format through one interface (read_header, read_value, is_value,
// get_value_*), with BiniFile for the binary form. Also StringIndex (field of a comma list),
// ParseNumber / ValueNum (the INI number grammar, with its own character class tables) and the
// loading screen progress hook (RegisterLoadingScreen, RefreshLoadingProgress). The text file
// layer under it is in common_textfile.cpp.
//
// Retail: Common.dll, Common\Ini.cpp and Common\Parse.cpp.

#include "Common/INIReader.h"
#include "Core/msvcrt_atof.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail's MSVCRT.DLL atoi wraps, the UCRT saturates
#include "DACOM/CallDacomStricmp.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <utility>

static_assert(sizeof(INIReader::State) == 0xC08, "text INIReader::State is cursor+line+3x0x400");
static_assert(offsetof(INIReader::State, text) == 4 && offsetof(INIReader::State, bini) == 4,
              "both State views start after the cursor");
static_assert(offsetof(INIReader::State::Bini, valueIndex) == 4 &&
                  offsetof(INIReader::State::Bini, valueOffset) == 8 &&
                  offsetof(INIReader::State::Bini, paramsOffset) == 0xc,
              "BINI get_state writes +4 dword, +8 word, +0xc dword, +0x10 dword");
static_assert(offsetof(BiniParam, intValue) == 1, "BINI param payload follows the type byte");
static_assert(sizeof(LineParser32) == 0x408, "LineParser32 is Buffer[0x400] + Length + Position");
static_assert(sizeof(Vector) == 12, "Vector is 3 floats");
static_assert(sizeof(BINI_Header) == 0xC, "BINI_Header is 0xC");
static_assert(sizeof(BINI_Block) == 4, "BINI_Block is 4");
static_assert(sizeof(BINI_Value) == 3, "BINI_Value is 3");
static_assert(sizeof(BiniParam) == 5, "BINI param is type + 4-byte payload");

namespace
{
    const char g_INISource[] = "E:\\FL\\Scratch\\Source\\Common\\Ini.cpp";
    const char g_ParseSource[] = "E:\\FL\\Scratch\\Source\\Common\\Parse.cpp";
    const unsigned int BINI_MAGIC = 0x494E4942; // 'BINI'
    const unsigned int BINI_HEADER_BYTES = 0xC;
    const unsigned int BINI_PARAM_BYTES = sizeof(BiniParam); // 5
    const char g_EmptyC[] = ""; // .rdata:063997b0

    char g_StringIndexScratch[0x400];

    // DAT_063fd198: the text-mode get_line_ptr buffer. Retail's is 0x100 bytes and is filled
    // by an unbounded sprintf("%s = %s") -- a line past 0xff chars overruns it (undefined
    // behaviour). Name and parameters are each < 0x400 chars, so this size holds any line.
    char g_TextLineScratch[0x808];

    // DAT_0658e800: the BINI get_line_ptr buffer, 0x100 bytes in retail and likewise
    // overrun by long values (undefined behaviour); the port truncates past this size.
    char g_BiniLineScratch[0x2000];

    // DAT_0658e900 (0x100 bytes): the "%d" / "%g" text of a numeric BINI parameter.
    char g_BiniNumScratch[0x100];

    // DAT_063fcf98 (0x100 wchar_t): the BINI get_value_wstring result, written by
    // mbstowcs(..., 0x100). The extra element is never written and keeps the result
    // terminated when mbstowcs fills all 0x100 (which in retail needs a join that has
    // already overrun its 0x100-byte buffer).
    wchar_t g_BiniWideScratch[0x101];

    ILoadingScreen* g_LoadingScreen = nullptr;

    // .data:063ed4a8 (128 bytes, character classes) immediately followed by .data:063ed528
    // (128 bytes, digit values), copied from the PE. Class bits: 0x01 letter, 0x02 upper,
    // 0x04 lower, 0x08 decimal digit, 0x10 hex digit, 0x20 identifier, 0x40 white space
    // (\t \n \r ' '), 0x80 operator. Retail indexes the class table with (c & 0x7f), and the
    // digit table with the SIGNED char - a byte >= 0x80 reads the class table that precedes
    // it; g_ParseTables keeps both in one array so that read is the same.
    unsigned char const g_ParseTables[256] = {
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x00, 0x00, 0x40, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x40, 0x80, 0x00, 0x20, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x80, 0x80, 0x00, 0x80, 0x00, 0x80,
        0x38, 0x38, 0x38, 0x38, 0x38, 0x38, 0x38, 0x38, 0x38, 0x38, 0x00, 0x00, 0x80, 0x80, 0x80, 0x00,
        0x00, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x23, 0x23, 0x23, 0x23, 0x23, 0x23, 0x23, 0x23, 0x23,
        0x23, 0x23, 0x23, 0x23, 0x23, 0x23, 0x23, 0x23, 0x23, 0x23, 0x23, 0x00, 0x00, 0x00, 0x80, 0x20,
        0x00, 0x35, 0x35, 0x35, 0x35, 0x35, 0x35, 0x25, 0x25, 0x25, 0x25, 0x25, 0x25, 0x25, 0x25, 0x25,
        0x25, 0x25, 0x25, 0x25, 0x25, 0x25, 0x25, 0x25, 0x25, 0x25, 0x25, 0x00, 0x80, 0x00, 0x80, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    };

    unsigned char const PARSE_CLASS_SPACE = 0x40;
    unsigned char const PARSE_CLASS_DIGIT = 0x08;
    unsigned char const PARSE_CLASS_HEX = 0x10;

    bool HasParseClass(char ch, unsigned char bits)
    {
        return (g_ParseTables[ch & 0x7f] & bits) != 0;
    }

    int ParseDigitValue(char ch)
    {
        return g_ParseTables[0x80 + (signed char)ch];
    }

    // ParseNumber's base-N accumulation. The digit compare is signed. The sign is applied by
    // the caller. Retail keeps Value on the x87 stack for the whole loop (80-bit); the port
    // accumulates in double.
    double ParseBaseN(char const* begin, char const* end, int base, char const* original)
    {
        double value = 0.0;
        double frac = 0.0;
        for (char const* cursor = begin; cursor < end; cursor += 1)
        {
            if (*cursor == '.')
            {
                frac = base;
                continue;
            }
            int const digit = ParseDigitValue(*cursor);
            if (digit >= base)
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: ParseNumber: illegal BASE-N digit(s) in argument! '%s'",
                      g_ParseSource, 0x14e, original);
                break;
            }
            if (!(frac > 0.0))
            {
                value = value * base + digit;
            }
            else
            {
                value = value + digit / frac;
                frac = frac * base;
            }
        }
        return value;
    }

    // MSVCRT tolower in the "C" locale, on the sign-extended char retail passes (MOVSX).
    int ParseToLower(char ch)
    {
        int const value = (signed char)ch;
        if (value >= 'A' && value <= 'Z')
            return value + ('a' - 'A');
        return value;
    }

    // strcat into a fixed buffer, truncating at its end. Stands in for retail's unbounded
    // strcat into the 0x100-byte join / line buffers (see the buffer notes above).
    void AppendBounded(char* dest, unsigned int destChars, char const* src)
    {
        size_t const used = strlen(dest);
        size_t add = strlen(src);
        if (used + add >= destChars)
            add = destChars - 1 - used;
        memcpy(dest + used, src, add);
        dest[used + add] = '\0';
    }
}

char const* __cdecl StringIndex(char const* text, unsigned int index)
{
    // 0631be30. Returns field Index of a comma list, white space trimmed, in DAT_06401350; a
    // missing field gives "" (only byte 0 is written). No null check of Text. Retail's copy
    // is unbounded (a field of 0x400+ bytes overflows - undefined behaviour); the port copies
    // at most 0x3ff bytes.
    char const* cursor = text;
    unsigned int remain = index;
    for (;;)
    {
        while (HasParseClass(*cursor, PARSE_CLASS_SPACE))
            cursor += 1;

        char const* const comma = strchr(cursor, ',');
        if (remain != 0)
        {
            if (comma == nullptr)
            {
                g_StringIndexScratch[0] = '\0';
                return g_StringIndexScratch;
            }
            cursor = comma + 1;
            remain -= 1;
            continue;
        }

        char const* end = comma;
        if (end == nullptr)
            end = cursor + strlen(cursor);
        while (end > cursor && HasParseClass(end[-1], PARSE_CLASS_SPACE))
            end -= 1;
        size_t copy = end - cursor;
        if (copy > sizeof(g_StringIndexScratch) - 1)
            copy = sizeof(g_StringIndexScratch) - 1;
        memcpy(g_StringIndexScratch, cursor, copy);
        g_StringIndexScratch[copy] = '\0';
        return g_StringIndexScratch;
    }
}

double __cdecl ParseNumber(char const* text)
{
    // 0631bb70. No null check of Text. A char literal ('x) is returned WITHOUT the sign.
    // Suffixes: a hex-digit run > 1 ending in 'd' / 'b' is base 10 / 2; a single digit
    // followed by a lowercase 'h' is base 16. Retail's 'e' exponent scan after the decimal
    // digits only advances a pointer atof never sees, so it is omitted.
    int sign = 1;
    int base = 10;
    char const* start = text;
    if (*start == '+')
        start += 1;
    if (*start == '-')
    {
        sign = -1;
        start += 1;
    }

    if (*start == '0')
    {
        char next;
        do
        {
            next = start[1];
            start += 1;
        } while (next == '0');
        if (ParseToLower(next) == 'x')
        {
            start += 1;
            base = 16;
        }
    }

    double value = 0.0;
    char const* end = start;
    if (base == 16)
    {
        while (HasParseClass(*end, PARSE_CLASS_HEX))
            end += 1;
        if (*end == '.')
            end += 1;
        while (HasParseClass(*end, PARSE_CLASS_HEX))
            end += 1;
        value = ParseBaseN(start, end, base, text);
    }
    else if (*start == '\'')
    {
        return (signed char)start[1];
    }
    else if (*start == '\0')
    {
        value = MsvcrtAtof(start);
    }
    else
    {
        while (HasParseClass(*end, PARSE_CLASS_HEX))
            end += 1;
        ptrdiff_t const run = end - start;
        if (run > 0)
        {
            int const last = ParseToLower(end[-1]);
            if (run > 1)
            {
                if (last == 'd')
                {
                    end -= 1;
                    base = 10;
                }
                else if (last == 'b')
                {
                    end -= 1;
                    base = 2;
                }
            }
            else if (*end == 'h')
            {
                base = 16;
            }
        }

        if (*end == '\0')
        {
            if (base == 10)
                value = MsvcrtAtof(start);
            else
                value = ParseBaseN(start, end, base, text);
        }
        else
        {
            if (*end == '.')
            {
                end += 1;
                while (HasParseClass(*end, PARSE_CLASS_DIGIT))
                    end += 1;
            }
            if (base == 10)
                value = MsvcrtAtof(start);
            else
                value = ParseBaseN(start, end, base, text);
        }
    }

    if (sign < 0)
        value = -value;
    return value;
}

double __cdecl ValueNum(char const* text, unsigned int index)
{
    // 0631bee0. Deliberately NOT ParseNumber -- retail calls MSVCRT atof directly, so "0x10"
    // reads back as 0 and the base-N suffixes are not honoured.
    return MsvcrtAtof(StringIndex(text, index));
}

void __cdecl RegisterLoadingScreen(ILoadingScreen* screen)
{
    // 06311420; DAT_063fd2a4.
    g_LoadingScreen = screen;
}

void __cdecl RefreshLoadingProgress()
{
    // 06311430.
    if (g_LoadingScreen == nullptr)
        return;
    g_LoadingScreen->Refresh();
}


// ---------------------------------------------------------------------------------------------
// INI_Reader's BINI half (+0x1428)
// ---------------------------------------------------------------------------------------------

INIReader::BiniFile::BiniFile()
    : m_FileHeader(nullptr)
    , m_StringBase(nullptr)
    , m_Block(nullptr)
    , m_Value(nullptr)
{
    // Inlined in the INI_Reader ctor (0630f690): FileMap part +0x1428..+0x1448, header
    // +0x144c, string base +0x1450, block +0x1454, value +0x145c. The value index (+0x1458),
    // the params pointer (+0x1460) and the join buffer are left uninitialised.
}

bool INIReader::BiniFile::Init()
{
    // FUN_0630fbd0, with seek(0) and FileMap::read_ptr(BINI_Header*&) inlined. The value
    // index (+0x30), the params pointer (+0x38) and the BINI flag (+0x1564, set by open)
    // are not touched here.
    BINI_Header const* candidate = nullptr;
    if (m_View != nullptr)
    {
        m_Cursor = 0;
        unsigned int const start = m_Cursor;
        if (start < m_Size)
        {
            unsigned int take = m_Size - start;
            if (take > BINI_HEADER_BYTES)
                take = BINI_HEADER_BYTES;
            BINI_Header const* const read = reinterpret_cast<BINI_Header const*>((m_View + start));
            m_Cursor = start + take;
            if (take == BINI_HEADER_BYTES && read->magic == BINI_MAGIC && read->stringTableOffset < m_Size)
                candidate = read;
        }
        if (candidate == nullptr)
            m_Cursor = 0;
    }

    m_FileHeader = candidate;
    if (candidate == nullptr)
        return false;
    m_StringBase = reinterpret_cast<char const*>(candidate) + candidate->stringTableOffset;
    m_Block = nullptr;
    m_Value = nullptr;
    return true;
}

char const* INIReader::BiniFile::String(unsigned int offset) const
{
    // Every BINI name/string read is `string base (+0x28) + offset` with no check.
    return m_StringBase + offset;
}

BiniParam const* INIReader::BiniFile::ParamAt(unsigned int index) const
{
    // No null check of the params pointer (+0x38), which read_value leaves null when the
    // file ends inside a value (a read through it faults, as in retail).
    return &m_Params[index];
}

void INIReader::BiniFile::ReportMissingParam(unsigned int index) const
{
    // The out-of-range branch every BINI getter inlines (e.g. 0630ffde). Block is read
    // without a check. Retail's sprintf into the 0x100 stack buffer is unbounded (undefined
    // behaviour for long names); the port truncates instead.
    char buffer[0x100];
    _snprintf(buffer, sizeof(buffer), "header [%s] value %s missing parameter %u",
              String(m_Block->nameOffset), String(m_Value->nameOffset), index);
    buffer[sizeof(buffer) - 1] = '\0';
    MessageBoxA(nullptr, buffer, "ERROR", 0);
}

char const* INIReader::BiniFile::FormatParam(unsigned int index)
{
    // FUN_0630ff40 (also inlined in get_value_string(unsigned), 06310a30). A null value
    // returns "" without a report. An unknown type returns DAT_0658e900 as it stands.
    if (m_Value == nullptr)
        return g_EmptyC;
    if (index >= m_Value->paramCount)
    {
        ReportMissingParam(index);
        return g_EmptyC;
    }

    BiniParam const* const param = ParamAt(index);
    switch (param->type)
    {
    case BINI_PARAM_BYTE:
        sprintf(g_BiniNumScratch, "%d", param->byte);
        return g_BiniNumScratch;
    case BINI_PARAM_INT:
        sprintf(g_BiniNumScratch, "%d", param->intValue);
        return g_BiniNumScratch;
    case BINI_PARAM_FLOAT:
        sprintf(g_BiniNumScratch, "%g", (double)param->floatValue);
        return g_BiniNumScratch;
    case BINI_PARAM_STRING:
        return String(param->stringOffset);
    default:
        return g_BiniNumScratch;
    }
}

char const* INIReader::BiniFile::JoinParams()
{
    // The loop get_line_ptr, get_value_string() and get_value_wstring share (join buffer
    // +0x3c). The parameter is formatted before ", " is appended. Retail appends with
    // unbounded strcat (see JOIN_CHARS).
    m_Joined[0] = '\0';
    if (m_Value == nullptr)
        return m_Joined;
    for (int index = 0; index < m_Value->paramCount; index += 1)
    {
        char const* const piece = FormatParam(index);
        if (index > 0)
            AppendBounded(m_Joined, JOIN_CHARS, ", ");
        AppendBounded(m_Joined, JOIN_CHARS, piece);
    }
    return m_Joined;
}

// ---------------------------------------------------------------------------------------------
// INI_Reader
// ---------------------------------------------------------------------------------------------

INIReader::INIReader()
{
    // .text:0630f660. LineNum +0x24, Header +0x28, m_BiniFlag +0x1564. ValueName, ValueParams and
    // m_ValueWide are left uninitialised.
    m_Text.m_LineNum = 0;
    m_Header[0] = '\0';
    m_BiniFlag = false;
}

// .text:062634f0 / 06263650: memberwise, in declaration order.
INIReader::INIReader(INIReader const& other) = default;
INIReader& INIReader::operator=(INIReader const& other) = default;

INIReader::~INIReader()
{
    // .text:06263860: member destructors only.
}

bool INIReader::Open(char const* path, bool fatal)
{
    // .text:0630f9b0. No null check of Path or of DALib's g_FatalErrorFn pointer. Neither of
    // the reader's own maps is closed first: whatever they still hold is overwritten.
    RefreshLoadingProgress();

    FileMap temp;
    if (!temp.Open(path))
    {
        if (fatal)
            g_FatalErrorFn(200, path);
        return false;
    }

    temp.Seek(0);
    BINI_Header* fileHeader = nullptr;
    if (temp.ReadPtr(fileHeader) && fileHeader->magic == BINI_MAGIC &&
        fileHeader->stringTableOffset < temp.m_Size)
    {
        // A failed Init falls through to the text path with the local's handles already
        // given away (so the text map gets no view).
        m_Bini.FileMap::operator=(temp);
        temp.m_View = nullptr;
        temp.m_MappingHandle = nullptr;
        temp.m_FileHandle = INVALID_HANDLE_VALUE;
        if (m_Bini.Init())
        {
            m_BiniFlag = true;
            return true;
        }
    }
    else
    {
        temp.Seek(0);
    }

    m_BiniFlag = false;
    temp.HandoffTo(m_Text);
    m_Text.m_LineNum = 0;
    m_Header[0] = '\0';
    m_Text.Seek(0);
    return true;
}

bool INIReader::OpenMemory(char const* buffer, unsigned int bytes)
{
    // .text:0630fc50. The previous text map is not closed. BINI data in memory is never
    // recognised.
    FileMap temp;
    if (!temp.OpenMemory(buffer, bytes))
        return false;

    m_BiniFlag = false;
    temp.HandoffTo(m_Text);
    m_Text.m_LineNum = 0;
    m_Header[0] = '\0';
    m_Text.Seek(0);
    return true;
}

void INIReader::Close()
{
    // .text:0630f770. The flag, the name buffers, LineNum and the BINI pointers are left as
    // they are.
    if (m_BiniFlag)
        m_Bini.Close();
    else
        m_Text.Close();
}

void INIReader::Reset()
{
    // .text:0630f920. BINI seeks past the header; the value index and params pointer stay.
    if (m_BiniFlag)
    {
        m_Bini.m_Block = nullptr;
        m_Bini.m_Value = nullptr;
        m_Bini.Seek(BINI_HEADER_BYTES);
        return;
    }

    m_Text.m_LineNum = 0;
    m_Header[0] = '\0';
    m_Text.Seek(0);
}

void INIReader::Seek(unsigned int pos)
{
    // .text:0630f6f0.
    if (m_BiniFlag)
        m_Bini.Seek(pos);
    else
        m_Text.Seek(pos);
}

unsigned int INIReader::Tell() const
{
    // .text:0630f740.
    if (m_BiniFlag)
        return m_Bini.Tell();
    return m_Text.Tell();
}

int INIReader::GetLineNum() const
{
    // .text:0630f970. BINI has no lines.
    if (m_BiniFlag)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_INISource, 0x1f6,
              "INI_Reader behavior here differs from traditional behavior.");
        return 0;
    }
    return m_Text.m_LineNum;
}

bool INIReader::IsEnd() const
{
    // .text:06310460. BINI data ends at the string table; the header pointer is read without
    // a check.
    if (m_BiniFlag)
    {
        unsigned int const table = m_Bini.m_FileHeader->stringTableOffset;
        if (m_Bini.m_View != nullptr)
            return !(m_Bini.m_Cursor < table);
        return !(0 < table);
    }
    if (m_Text.m_View != nullptr)
        return !(m_Text.m_Cursor < m_Text.m_Size);
    return !(0 < m_Text.m_Size);
}

bool INIReader::ReadTextHeader()
{
    // FUN_0630f3d0 (read_header / find_header text path). A section name that starts with
    // ';' is commented out and the scan goes on.
    LineParser32 line;
    if (!m_Text.ReadLine(line))
    {
        m_Header[0] = '\0';
        return false;
    }

    for (;;)
    {
        line.SkipWhite();
        if (line.m_Position < line.m_Length && line.m_Buffer[line.m_Position] == '[')
        {
            line.m_Position += 1;
            line.ReadTerminator(m_Header, ']');
            if (m_Header[0] != ';')
                return true;
        }
        if (!m_Text.ReadLine(line))
        {
            m_Header[0] = '\0';
            return false;
        }
    }
}

bool INIReader::ReadBiniHeader()
{
    // read_header's BINI branch (in 06310070). The unread values of the current block are
    // skipped first (signed index vs unsigned count). The params pointer stays; the header
    // pointer is read without a check.
    if (m_Bini.m_Block != nullptr)
    {
        while (m_Bini.m_ValueIndex < m_Bini.m_Block->valueCount)
        {
            unsigned int got = 3;
            m_Bini.m_Value = static_cast<BINI_Value const*>(m_Bini.RequestPointer(got));
            if (got != 3)
                m_Bini.m_Value = nullptr;
            else
                m_Bini.Seek(m_Bini.Tell() + m_Bini.m_Value->paramCount * BINI_PARAM_BYTES);
            ++m_Bini.m_ValueIndex;
        }
    }

    m_Bini.m_Block = nullptr;
    m_Bini.m_Value = nullptr;
    if (!(m_Bini.Tell() < m_Bini.m_FileHeader->stringTableOffset))
        return false;

    unsigned int got = 4;
    m_Bini.m_Block = static_cast<BINI_Block const*>(m_Bini.RequestPointer(got));
    if (got != 4)
    {
        m_Bini.m_Block = nullptr;
        return false;
    }
    m_Bini.m_ValueIndex = 0;
    return true;
}

bool INIReader::ReadHeader()
{
    // .text:06310070.
    if (m_BiniFlag)
        return ReadBiniHeader();
    return ReadTextHeader();
}

bool INIReader::ReadTextValue()
{
    // LAB_0630f4e0 (read_value's text path). A '[' line belongs to the next section: the line
    // number and cursor are restored and false is returned.
    LineParser32 line;
    for (;;)
    {
        unsigned int const savedLine = m_Text.m_LineNum;
        unsigned int const savedCursor = m_Text.Tell();
        line.Clear();
        if (!m_Text.ReadLine(line))
        {
            m_ValueName[0] = '\0';
            return false;
        }

        line.SkipWhite();
        if (!(line.m_Position < line.m_Length))
            continue;
        char const ch = line.m_Buffer[line.m_Position];
        if (ch == '\0' || ch == ';')
            continue;
        if (ch == '[')
        {
            m_Text.m_LineNum = savedLine;
            m_Text.Seek(savedCursor);
            return false;
        }

        line.ReadTerminator2(m_ValueName, '=', ';');
        if (!(line.m_Position < line.m_Length) || line.m_Buffer[line.m_Position] != '=')
        {
            m_ValueParams[0] = '\0';
            return true;
        }

        line.m_Position += 1;
        line.SkipWhite();
        line.ReadTerminator(m_ValueParams, ';');
        return true;
    }
}

bool INIReader::ReadValue()
{
    // .text:06310170. BINI: the block pointer is read without a check. The params pointer is
    // null when the file has no bytes left, and the result is true either way.
    if (!m_BiniFlag)
        return ReadTextValue();

    if (!(m_Bini.m_ValueIndex < m_Bini.m_Block->valueCount))
        return false;

    unsigned int got = 3;
    m_Bini.m_Value = static_cast<BINI_Value const*>(m_Bini.RequestPointer(got));
    if (got != 3)
    {
        m_Bini.m_Value = nullptr;
        return false;
    }

    unsigned int paramBytes = m_Bini.m_Value->paramCount * BINI_PARAM_BYTES;
    m_Bini.m_Params = static_cast<BiniParam const*>(m_Bini.RequestPointer(paramBytes));
    ++m_Bini.m_ValueIndex;
    return true;
}

bool INIReader::FindHeader(char const* name)
{
    // .text:06310250.
    Reset();
    while (ReadHeader())
    {
        if (IsHeader(name))
            return true;
    }
    return false;
}

bool INIReader::IsHeader(char const* name)
{
    // .text:063103c0. BINI reads the block pointer without a check.
    if (m_BiniFlag)
        return CallDacomStricmp(m_Bini.String(m_Bini.m_Block->nameOffset), name) == 0;
    return CallDacomStricmp(m_Header, name) == 0;
}

bool INIReader::IsValue(char const* name)
{
    // .text:06310410. BINI reads the value pointer without a check.
    if (m_BiniFlag)
        return CallDacomStricmp(m_Bini.String(m_Bini.m_Value->nameOffset), name) == 0;
    return CallDacomStricmp(m_ValueName, name) == 0;
}

char const* INIReader::GetHeaderPtr()
{
    // .text:063104c0. BINI reads the block pointer without a check.
    if (m_BiniFlag)
        return m_Bini.String(m_Bini.m_Block->nameOffset);
    return m_Header;
}

char const* INIReader::GetNamePtr()
{
    // .text:063104e0. BINI reads the value pointer without a check.
    if (m_BiniFlag)
        return m_Bini.String(m_Bini.m_Value->nameOffset);
    return m_ValueName;
}

char const* INIReader::GetFileName() const
{
    // .text:06310040.
    if (m_BiniFlag)
        return m_Bini.GetFileName();
    return m_Text.GetFileName();
}

char const* INIReader::GetName() const
{
    // .text:06263450: JMP get_file_name.
    return GetFileName();
}

char const* INIReader::GetLinePtr()
{
    // .text:0630fe10. Retail's sprintf / strcat are unbounded (see the scratch buffers).
    if (m_BiniFlag)
    {
        if (m_Bini.m_Value == nullptr)
            return g_EmptyC;
        _snprintf(g_BiniLineScratch, sizeof(g_BiniLineScratch), "%s = ",
                  m_Bini.String(m_Bini.m_Value->nameOffset));
        g_BiniLineScratch[sizeof(g_BiniLineScratch) - 1] = '\0';
        AppendBounded(g_BiniLineScratch, sizeof(g_BiniLineScratch), m_Bini.JoinParams());
        return g_BiniLineScratch;
    }

    _snprintf(g_TextLineScratch, sizeof(g_TextLineScratch), "%s = %s", m_ValueName, m_ValueParams);
    g_TextLineScratch[sizeof(g_TextLineScratch) - 1] = '\0';
    return g_TextLineScratch;
}

unsigned int INIReader::GetNumParameters() const
{
    // .text:06310510. BINI reads the value pointer without a check.
    if (m_BiniFlag)
        return m_Bini.m_Value->paramCount;

    char const* cursor = m_ValueParams;
    unsigned int count = 0;
    if (*cursor == '\0')
        return count;

    for (;;)
    {
        count += 1;
        cursor = strchr(cursor, ',');
        if (cursor == nullptr)
            break;
        cursor += 1;
    }
    return count;
}

bool INIReader::IsValueEmpty(unsigned int index)
{
    // .text:06310560.
    if (m_BiniFlag)
    {
        if (m_Bini.m_Value != nullptr && index < m_Bini.m_Value->paramCount)
            return false;
        return true;
    }
    return StringIndex(m_ValueParams, index)[0] == '\0';
}

bool INIReader::GetValueBool(unsigned int index)
{
    // .text:063105b0. A BINI float is false only when equal to 0.0 (double 0639c430): NaN
    // (unordered) is true.
    if (m_BiniFlag)
    {
        if (m_Bini.m_Value == nullptr)
            return false;
        if (index >= m_Bini.m_Value->paramCount)
        {
            m_Bini.ReportMissingParam(index);
            return false;
        }
        BiniParam const* const param = m_Bini.ParamAt(index);
        switch (param->type)
        {
        case BINI_PARAM_BYTE:
            return param->byte != 0;
        case BINI_PARAM_INT:
            return param->intValue != 0;
        case BINI_PARAM_FLOAT:
            return !(param->floatValue == 0.0);
        case BINI_PARAM_STRING:
        {
            char const* const field = m_Bini.String(param->stringOffset);
            if (CallDacomStricmp(field, "true") == 0)
                return true;
            if (CallDacomStricmp(field, "false") == 0)
                return false;
            return MsvcrtAtoi(field) != 0;
        }
        default:
            return false;
        }
    }

    char const* const field = StringIndex(m_ValueParams, index);
    if (CallDacomStricmp(field, "true") == 0)
        return true;
    if (CallDacomStricmp(field, "1") == 0)
        return true;
    if (CallDacomStricmp(field, "false") == 0)
        return false;
    if (CallDacomStricmp(field, "0") == 0)
        return false;

    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid bool value %s in .ini file %s\n", g_INISource, 0x126,
          field, m_Text.GetFileName());
    return false;
}

int INIReader::GetValueInt(unsigned int index)
{
    // .text:063107c0.
    if (m_BiniFlag)
    {
        if (m_Bini.m_Value == nullptr)
            return 0;
        if (index >= m_Bini.m_Value->paramCount)
        {
            m_Bini.ReportMissingParam(index);
            return 0;
        }
        BiniParam const* const param = m_Bini.ParamAt(index);
        switch (param->type)
        {
        case BINI_PARAM_BYTE:
            return param->byte;
        case BINI_PARAM_INT:
            return param->intValue;
        case BINI_PARAM_FLOAT:
            // _ftol truncates to 64 bits; EAX keeps the low half (2^32 -> 0).
            return (int)(long long)param->floatValue;
        case BINI_PARAM_STRING:
            return MsvcrtAtoi(m_Bini.String(param->stringOffset));
        default:
            return 0;
        }
    }
    return MsvcrtAtoi(StringIndex(m_ValueParams, index));
}

double INIReader::ValueAsNumber(unsigned int index)
{
    // get_value_float's body; the result stays on the x87 stack, so value_num sees it
    // unrounded. The BINI default is the float DAT_06399408 (0.0).
    if (m_BiniFlag)
    {
        if (m_Bini.m_Value == nullptr)
            return 0.0;
        if (index >= m_Bini.m_Value->paramCount)
        {
            m_Bini.ReportMissingParam(index);
            return 0.0;
        }
        BiniParam const* const param = m_Bini.ParamAt(index);
        switch (param->type)
        {
        case BINI_PARAM_BYTE:
            return param->byte;
        case BINI_PARAM_INT:
            return param->intValue;
        case BINI_PARAM_FLOAT:
            return param->floatValue;
        case BINI_PARAM_STRING:
            return MsvcrtAtof(m_Bini.String(param->stringOffset));
        default:
            return 0.0;
        }
    }
    return ParseNumber(StringIndex(m_ValueParams, index));
}

double INIReader::GetValueFloat(unsigned int index)
{
    // .text:063108f0: the x87 result is returned unrounded; callers either store it as a
    // float or use the full value.
    return ValueAsNumber(index);
}

char const* INIReader::GetValueString(unsigned int index)
{
    // .text:06310a30.
    if (m_BiniFlag)
        return m_Bini.FormatParam(index);
    return StringIndex(m_ValueParams, index);
}

char const* INIReader::GetValueString()
{
    // .text:06310b70.
    if (m_BiniFlag)
        return m_Bini.JoinParams();
    return m_ValueParams;
}

wchar_t const* INIReader::GetValueWstring()
{
    // .text:06310d20. m_ValueWide is +0xc28. No terminator is added (ValueParams always fits).
    if (m_BiniFlag)
    {
        mbstowcs(g_BiniWideScratch, m_Bini.JoinParams(), 0x100);
        return g_BiniWideScratch;
    }
    mbstowcs(m_ValueWide, m_ValueParams, NAME_CHARS);
    return m_ValueWide;
}

char const* INIReader::GetValuePtr()
{
    // .text:062634c0: JMP get_value_string().
    return GetValueString();
}

char const* INIReader::GetIndexedValue(unsigned int index)
{
    // .text:062634d0: JMP get_value_string(unsigned).
    return GetValueString(index);
}

bool INIReader::GetBool(unsigned int index)
{
    // .text:062634e0: JMP get_value_bool.
    return GetValueBool(index);
}

double INIReader::ValueNum(unsigned int index)
{
    // .text:062634b0: JMP get_value_float -- the unrounded x87 result.
    return ValueAsNumber(index);
}

Vector INIReader::GetVector()
{
    // .text:06263460: get_value_float(0), (1), (2) in that order.
    Vector result;
    result.x = GetValueFloat(0);
    result.y = GetValueFloat(1);
    result.z = GetValueFloat(2);
    return result;
}

void INIReader::GetState(State& out) const
{
    // .text:06310f00. BINI writes only the first five fields of State; a null pointer gives
    // a negative offset, kept as such.
    if (m_BiniFlag)
    {
        std::uintptr_t const base = (std::uintptr_t)m_Bini.m_View;
        out.cursor = m_Bini.Tell();
        out.bini.blockOffset = (int)((std::uintptr_t)m_Bini.m_Block - base);
        out.bini.valueIndex = m_Bini.m_ValueIndex;
        out.bini.valueOffset = (int)((std::uintptr_t)m_Bini.m_Value - base);
        out.bini.paramsOffset = (int)((std::uintptr_t)m_Bini.m_Params - base);
        return;
    }

    out.cursor = m_Text.Tell();
    out.text.lineNum = m_Text.m_LineNum;
    memcpy(out.text.header, m_Header, NAME_CHARS);
    memcpy(out.text.valueName, m_ValueName, NAME_CHARS);
    memcpy(out.text.valueParams, m_ValueParams, NAME_CHARS);
}

void INIReader::SetState(State const& in)
{
    // .text:06310fc0. BINI rebuilds the pointers as view + offset even without a view.
    if (m_BiniFlag)
    {
        std::uintptr_t const base = (std::uintptr_t)m_Bini.m_View;
        m_Bini.Seek(in.cursor);
        m_Bini.m_Block = reinterpret_cast<BINI_Block const*>((base + in.bini.blockOffset));
        m_Bini.m_ValueIndex = in.bini.valueIndex;
        m_Bini.m_Value = reinterpret_cast<BINI_Value const*>((base + in.bini.valueOffset));
        m_Bini.m_Params = reinterpret_cast<BiniParam const*>((base + in.bini.paramsOffset));
        return;
    }

    m_Text.Seek(in.cursor);
    m_Text.m_LineNum = in.text.lineNum;
    memcpy(m_Header, in.text.header, NAME_CHARS);
    memcpy(m_ValueName, in.text.valueName, NAME_CHARS);
    memcpy(m_ValueParams, in.text.valueParams, NAME_CHARS);
}

void INIReader::LogLink(char const* link) const
{
    // .text:062ed730: a bare `RET 4` (ICF-shared with CostumeDescriptions::warn). The
    // retail build compiled the link logging out; nothing happens.
    (void)link;
}

bool INIReader::IsNumber(char const* candidate) const
{
    // .text:06311080. No null check. A quoted letter ('a') is a number; after any other
    // quote the checks continue past the quote. "0x" with an empty rest is a number. One sign
    // is allowed, only after the exponent marker. tolower is MSVCRT's on the sign-extended char.
    char const* cursor = candidate;
    bool sawExp = false;
    bool sawDot = false;
    bool signLocked = true;

    if (*cursor == '-' || *cursor == '+')
        cursor += 1;
    if (*cursor == '.')
    {
        cursor += 1;
        sawDot = true;
    }
    if (*cursor == '\'')
    {
        cursor += 1;
        int const lower = ParseToLower(*cursor);
        if (lower >= 'a' && lower <= 'z' && cursor[1] == '\'')
            return true;
    }

    if (*cursor == '0' && ParseToLower(cursor[1]) == 'x')
    {
        cursor += 2;
        for (char ch = *cursor; ch != '\0'; cursor += 1, ch = *cursor)
        {
            if (ch >= '0' && ch <= '9')
                continue;
            int const lower = ParseToLower(ch); // -128..127: the byte compare retail does
            if (lower < 'a' || lower > 'f')
                return false;
        }
        return true;
    }

    if (*cursor < '0' || *cursor > '9')
        return false;
    cursor += 1;
    for (char ch = *cursor; ch != '\0'; cursor += 1, ch = *cursor)
    {
        if (ch >= '0' && ch <= '9')
            continue;
        if (!signLocked && (ch == '+' || ch == '-'))
        {
            signLocked = true;
            continue;
        }
        if (!sawDot && ch == '.')
        {
            sawDot = true;
            continue;
        }
        if (sawExp)
            return false;
        if (ParseToLower(ch) != 'e')
            return false;
        sawExp = true;
        signLocked = false;
    }
    return true;
}
