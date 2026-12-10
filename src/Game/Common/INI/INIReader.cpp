// INIReader and the number and string parsing behind it: text INI files and binary BINI files.
//
// INIReader reads either format through one interface (ReadHeader, ReadValue, IsValue,
// GetValue*), with BiniFile for the binary form. Also StringIndex (field of a comma list),
// ParseNumber / ValueNum (the INI number grammar, with its own character class tables) and the
// loading screen progress hook (RegisterLoadingScreen, RefreshLoadingProgress). The text file
// layer under it is in TextFile.cpp.
//
// Retail: Common.dll, Common\Ini.cpp and Common\Parse.cpp.

#include "Common/INIReader.h"
#include "Core/MsvcrtAtof.h"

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

static_assert(offsetof(BiniParam, IntValue) == 1, "BINI param payload follows the type byte");
static_assert(sizeof(Vector) == 12, "Vector is 3 floats");
static_assert(sizeof(BINI_Header) == 0xC, "BINI_Header is 0xC");
static_assert(sizeof(BINI_Block) == 4, "BINI_Block is 4");
static_assert(sizeof(BINI_Value) == 3, "BINI_Value is 3");
static_assert(sizeof(BiniParam) == 5, "BINI param is type + 4-byte payload");

// Helpers local to this file.
namespace
{
    const char g_INISource[] = "E:\\FL\\Scratch\\Source\\Common\\Ini.cpp";
    const char g_ParseSource[] = "E:\\FL\\Scratch\\Source\\Common\\Parse.cpp";
    const unsigned int BINI_MAGIC = 0x494E4942; // 'BINI'
    const unsigned int BINI_HEADER_BYTES = sizeof(BINI_Header);
    const unsigned int BINI_BLOCK_BYTES = sizeof(BINI_Block);
    const unsigned int BINI_VALUE_BYTES = sizeof(BINI_Value);
    const unsigned int BINI_PARAM_BYTES = sizeof(BiniParam); // 5
    const char g_EmptyC[] = "";

    char g_StringIndexScratch[0x400];

    // The text-mode GetLinePtr buffer. The original's is 0x100 bytes and is filled by an
    // unbounded sprintf("%s = %s") -- a line past 0xff chars overruns it (undefined
    // behaviour). Name and parameters are each < 0x400 chars, so this size holds any line.
    char g_TextLineScratch[0x808];

    // The BINI GetLinePtr buffer, 0x100 bytes in the original and likewise overrun by long
    // values (undefined behaviour); here it truncates past this size.
    char g_BiniLineScratch[0x2000];

    // The "%d" / "%g" text of a numeric BINI parameter.
    char g_BiniNumScratch[0x100];

    // The BINI GetValueWstring result, written by mbstowcs(..., 0x100). The extra element is
    // never written and keeps the result terminated when mbstowcs fills all 0x100 (which in
    // the original needs a join that has already overrun its 0x100-byte buffer).
    wchar_t g_BiniWideScratch[0x101];

    ILoadingScreen* g_LoadingScreen = nullptr;

    // 128 bytes of character classes immediately followed by 128 bytes of digit values, as in
    // the original. Class bits: 0x01 letter, 0x02 upper, 0x04 lower, 0x08 decimal digit,
    // 0x10 hex digit, 0x20 identifier, 0x40 white space (\t \n \r ' '), 0x80 operator. The
    // class table is indexed with (c & 0x7f) and the digit table with the signed char, so a
    // byte >= 0x80 reads the class table that precedes it, as in the original; g_ParseTables
    // keeps both in one array so that read is the same.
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
    // the caller. The original keeps the value on the x87 stack for the whole loop (80-bit);
    // here it accumulates in double.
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

    // MSVCRT tolower in the "C" locale, on the sign-extended char.
    int ParseToLower(char ch)
    {
        int const value = (signed char)ch;
        if (value >= 'A' && value <= 'Z')
            return value + ('a' - 'A');
        return value;
    }

    // strcat into a fixed buffer, truncating at its end. Stands in for the original's unbounded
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
} // namespace

// Retail: 0x0631be30
char const* __cdecl StringIndex(char const* text, unsigned int index)
{
    // Returns field index of a comma list, white space trimmed, in g_StringIndexScratch; a
    // missing field gives "" (only byte 0 is written). No null check of text. The original's
    // copy is unbounded (a field of 0x400+ bytes overflows - undefined behaviour); here at
    // most 0x3ff bytes are copied.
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

// Retail: 0x0631bb70
double __cdecl ParseNumber(char const* text)
{
    // No null check of text. A char literal ('x) is returned without the sign.
    // Suffixes: a hex-digit run > 1 ending in 'd' / 'b' is base 10 / 2; a single digit
    // followed by a lowercase 'h' is base 16. The original's 'e' exponent scan after the
    // decimal digits only advances a pointer atof never sees, so it is left out here.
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

// Retail: 0x0631bee0
double __cdecl ValueNum(char const* text, unsigned int index)
{
    // MSVCRT atof directly, as in the original, and not ParseNumber, so "0x10" reads back as
    // 0 and the base-N suffixes are not honoured.
    return MsvcrtAtof(StringIndex(text, index));
}

// Retail: 0x06311420
void __cdecl RegisterLoadingScreen(ILoadingScreen* screen)
{
    g_LoadingScreen = screen;
}

// Retail: 0x06311430
void __cdecl RefreshLoadingProgress()
{
    if (g_LoadingScreen == nullptr)
        return;
    g_LoadingScreen->Refresh();
}


// ---------------------------------------------------------------------------------------------
// INIReader's BINI half
// ---------------------------------------------------------------------------------------------

INIReader::BiniFile::BiniFile()
    : m_FileHeader(nullptr)
    , m_StringBase(nullptr)
    , m_Block(nullptr)
    , m_Value(nullptr)
{
    // Part of the INIReader constructor. m_ValueIndex, m_Params and m_Joined are left
    // uninitialised.
}

// Retail: 0x0630fbd0
bool INIReader::BiniFile::Init()
{
    // Seek(0) and FileMap::ReadPtr(BINI_Header*&) written out. m_ValueIndex, m_Params and
    // INIReader::m_BiniFlag (set by Open) are not touched here.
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
            if (take == BINI_HEADER_BYTES && read->Magic == BINI_MAGIC && read->StringTableOffset < m_Size)
                candidate = read;
        }
        if (candidate == nullptr)
            m_Cursor = 0;
    }

    m_FileHeader = candidate;
    if (candidate == nullptr)
        return false;
    m_StringBase = reinterpret_cast<char const*>(candidate) + candidate->StringTableOffset;
    m_Block = nullptr;
    m_Value = nullptr;
    return true;
}

char const* INIReader::BiniFile::String(unsigned int offset) const
{
    // Every BINI name/string read is `m_StringBase + offset` with no check.
    return m_StringBase + offset;
}

BiniParam const* INIReader::BiniFile::ParamAt(unsigned int index) const
{
    // No null check of m_Params, which ReadValue leaves null when the file ends inside a value
    // (a read through it faults, as in the original).
    return &m_Params[index];
}

void INIReader::BiniFile::ReportMissingParam(unsigned int index) const
{
    // The out-of-range branch of every BINI getter. m_Block is read without a check. The
    // original's sprintf into the 0x100-byte buffer is unbounded (undefined behaviour for
    // long names); here it truncates instead.
    char buffer[0x100];
    _snprintf(buffer, sizeof(buffer), "header [%s] value %s missing parameter %u",
              String(m_Block->NameOffset), String(m_Value->NameOffset), index);
    buffer[sizeof(buffer) - 1] = '\0';
    MessageBoxA(nullptr, buffer, "ERROR", 0);
}

// Retail: 0x0630ff40
char const* INIReader::BiniFile::FormatParam(unsigned int index)
{
    // Also the BINI body of GetValueString(unsigned). A null m_Value returns "" without a
    // report. An unknown type returns g_BiniNumScratch as it stands.
    if (m_Value == nullptr)
        return g_EmptyC;
    if (index >= m_Value->ParamCount)
    {
        ReportMissingParam(index);
        return g_EmptyC;
    }

    BiniParam const* const param = ParamAt(index);
    switch (param->Type)
    {
    case BINI_PARAM_BYTE:
        sprintf(g_BiniNumScratch, "%d", param->Byte);
        return g_BiniNumScratch;
    case BINI_PARAM_INT:
        sprintf(g_BiniNumScratch, "%d", param->IntValue);
        return g_BiniNumScratch;
    case BINI_PARAM_FLOAT:
        sprintf(g_BiniNumScratch, "%g", (double)param->FloatValue);
        return g_BiniNumScratch;
    case BINI_PARAM_STRING:
        return String(param->StringOffset);
    default:
        return g_BiniNumScratch;
    }
}

char const* INIReader::BiniFile::JoinParams()
{
    // The loop GetLinePtr, GetValueString() and GetValueWstring share. The parameter is
    // formatted before ", " is appended. The original appends with unbounded strcat (see
    // JOIN_CHARS).
    m_Joined[0] = '\0';
    if (m_Value == nullptr)
        return m_Joined;
    for (int index = 0; index < m_Value->ParamCount; index += 1)
    {
        char const* const piece = FormatParam(index);
        if (index > 0)
            AppendBounded(m_Joined, JOIN_CHARS, ", ");
        AppendBounded(m_Joined, JOIN_CHARS, piece);
    }
    return m_Joined;
}

// ---------------------------------------------------------------------------------------------
// INIReader
// ---------------------------------------------------------------------------------------------

// Retail: 0x0630f660
INIReader::INIReader()
{
    // m_ValueName, m_ValueParams and m_ValueWide are left uninitialised.
    m_Text.LineNum = 0;
    m_Header[0] = '\0';
    m_BiniFlag = false;
}

// Memberwise, in declaration order.
// Retail: 0x062634f0
INIReader::INIReader(INIReader const& other) = default;
// Retail: 0x06263650
INIReader& INIReader::operator=(INIReader const& other) = default;

// Retail: 0x06263860
INIReader::~INIReader()
{
    // Member destructors only.
}

// Retail: 0x0630f9b0
bool INIReader::Open(char const* path, bool fatal)
{
    // No null check of path or of DALib's g_FatalErrorFn pointer. Neither of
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
    if (temp.ReadPtr(fileHeader) && fileHeader->Magic == BINI_MAGIC &&
        fileHeader->StringTableOffset < temp.GetFileLength())
    {
        // A failed Init falls through to the text path with the local's handles already
        // given away (so the text map gets no view).
        m_Bini.FileMap::operator=(temp);
        temp.ForgetHandles();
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
    m_Text.LineNum = 0;
    m_Header[0] = '\0';
    m_Text.Seek(0);
    return true;
}

// Retail: 0x0630fc50
bool INIReader::OpenMemory(char const* buffer, unsigned int bytes)
{
    // The previous text map is not closed. BINI data in memory is never
    // recognised.
    FileMap temp;
    if (!temp.OpenMemory(buffer, bytes))
        return false;

    m_BiniFlag = false;
    temp.HandoffTo(m_Text);
    m_Text.LineNum = 0;
    m_Header[0] = '\0';
    m_Text.Seek(0);
    return true;
}

// Retail: 0x0630f770
void INIReader::Close()
{
    // m_BiniFlag, the name buffers, LineNum and the BINI pointers are left as they are.
    if (m_BiniFlag)
        m_Bini.Close();
    else
        m_Text.Close();
}

// Retail: 0x0630f920
void INIReader::Reset()
{
    // BINI seeks past the header; m_ValueIndex and m_Params stay.
    if (m_BiniFlag)
    {
        m_Bini.m_Block = nullptr;
        m_Bini.m_Value = nullptr;
        m_Bini.Seek(BINI_HEADER_BYTES);
        return;
    }

    m_Text.LineNum = 0;
    m_Header[0] = '\0';
    m_Text.Seek(0);
}

// Retail: 0x0630f6f0
void INIReader::Seek(unsigned int pos)
{
    if (m_BiniFlag)
        m_Bini.Seek(pos);
    else
        m_Text.Seek(pos);
}

// Retail: 0x0630f740
unsigned int INIReader::Tell() const
{
    if (m_BiniFlag)
        return m_Bini.Tell();
    return m_Text.Tell();
}

// Retail: 0x0630f970
int INIReader::GetLineNum() const
{
    // BINI has no lines.
    if (m_BiniFlag)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_INISource, 0x1f6,
              "INI_Reader behavior here differs from traditional behavior.");
        return 0;
    }
    return m_Text.LineNum;
}

// Retail: 0x06310460
bool INIReader::IsEnd() const
{
    // BINI data ends at the string table; m_FileHeader is read without a check.
    if (m_BiniFlag)
    {
        unsigned int const table = m_Bini.m_FileHeader->StringTableOffset;
        if (m_Bini.GetView() != nullptr)
            return !(m_Bini.GetCursor() < table);
        return !(0 < table);
    }
    if (m_Text.GetView() != nullptr)
        return !(m_Text.GetCursor() < m_Text.GetFileLength());
    return !(0 < m_Text.GetFileLength());
}

// Retail: 0x0630f3d0
bool INIReader::ReadTextHeader()
{
    // The text path of ReadHeader and FindHeader. A section name that starts with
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
        if (line.HasMore() && line.PeekChar() == '[')
        {
            line.Advance();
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
    // ReadHeader's BINI branch. The unread values of the current block are skipped first
    // (signed index vs unsigned count). m_Params stays; m_FileHeader is read without a check.
    if (m_Bini.m_Block != nullptr)
    {
        while (m_Bini.m_ValueIndex < m_Bini.m_Block->ValueCount)
        {
            unsigned int got = BINI_VALUE_BYTES;
            m_Bini.m_Value = static_cast<BINI_Value const*>(m_Bini.RequestPointer(got));
            if (got != BINI_VALUE_BYTES)
                m_Bini.m_Value = nullptr;
            else
                m_Bini.Seek(m_Bini.Tell() + m_Bini.m_Value->ParamCount * BINI_PARAM_BYTES);
            ++m_Bini.m_ValueIndex;
        }
    }

    m_Bini.m_Block = nullptr;
    m_Bini.m_Value = nullptr;
    if (!(m_Bini.Tell() < m_Bini.m_FileHeader->StringTableOffset))
        return false;

    unsigned int got = BINI_BLOCK_BYTES;
    m_Bini.m_Block = static_cast<BINI_Block const*>(m_Bini.RequestPointer(got));
    if (got != BINI_BLOCK_BYTES)
    {
        m_Bini.m_Block = nullptr;
        return false;
    }
    m_Bini.m_ValueIndex = 0;
    return true;
}

// Retail: 0x06310070
bool INIReader::ReadHeader()
{
    if (m_BiniFlag)
        return ReadBiniHeader();
    return ReadTextHeader();
}

bool INIReader::ReadTextValue()
{
    // ReadValue's text path. A '[' line belongs to the next section: the line
    // number and cursor are restored and false is returned.
    LineParser32 line;
    for (;;)
    {
        unsigned int const savedLine = m_Text.LineNum;
        unsigned int const savedCursor = m_Text.Tell();
        line.Clear();
        if (!m_Text.ReadLine(line))
        {
            m_ValueName[0] = '\0';
            return false;
        }

        line.SkipWhite();
        if (!(line.HasMore()))
            continue;
        char const ch = line.PeekChar();
        if (ch == '\0' || ch == ';')
            continue;
        if (ch == '[')
        {
            m_Text.LineNum = savedLine;
            m_Text.Seek(savedCursor);
            return false;
        }

        line.ReadTerminator2(m_ValueName, '=', ';');
        if (!(line.HasMore()) || line.PeekChar() != '=')
        {
            m_ValueParams[0] = '\0';
            return true;
        }

        line.Advance();
        line.SkipWhite();
        line.ReadTerminator(m_ValueParams, ';');
        return true;
    }
}

// Retail: 0x06310170
bool INIReader::ReadValue()
{
    // BINI: m_Block is read without a check. m_Params is null when the file has no bytes
    // left, and the result is true either way.
    if (!m_BiniFlag)
        return ReadTextValue();

    if (!(m_Bini.m_ValueIndex < m_Bini.m_Block->ValueCount))
        return false;

    unsigned int got = BINI_VALUE_BYTES;
    m_Bini.m_Value = static_cast<BINI_Value const*>(m_Bini.RequestPointer(got));
    if (got != BINI_VALUE_BYTES)
    {
        m_Bini.m_Value = nullptr;
        return false;
    }

    unsigned int paramBytes = m_Bini.m_Value->ParamCount * BINI_PARAM_BYTES;
    m_Bini.m_Params = static_cast<BiniParam const*>(m_Bini.RequestPointer(paramBytes));
    ++m_Bini.m_ValueIndex;
    return true;
}

// Retail: 0x06310250
bool INIReader::FindHeader(char const* name)
{
    Reset();
    while (ReadHeader())
    {
        if (IsHeader(name))
            return true;
    }
    return false;
}

// Retail: 0x063103c0
bool INIReader::IsHeader(char const* name)
{
    // BINI reads m_Block without a check.
    if (m_BiniFlag)
        return CallDacomStricmp(m_Bini.String(m_Bini.m_Block->NameOffset), name) == 0;
    return CallDacomStricmp(m_Header, name) == 0;
}

// Retail: 0x06310410
bool INIReader::IsValue(char const* name)
{
    // BINI reads m_Value without a check.
    if (m_BiniFlag)
        return CallDacomStricmp(m_Bini.String(m_Bini.m_Value->NameOffset), name) == 0;
    return CallDacomStricmp(m_ValueName, name) == 0;
}

// Retail: 0x063104c0
char const* INIReader::GetHeaderPtr()
{
    // BINI reads m_Block without a check.
    if (m_BiniFlag)
        return m_Bini.String(m_Bini.m_Block->NameOffset);
    return m_Header;
}

// Retail: 0x063104e0
char const* INIReader::GetNamePtr()
{
    // BINI reads m_Value without a check.
    if (m_BiniFlag)
        return m_Bini.String(m_Bini.m_Value->NameOffset);
    return m_ValueName;
}

// Retail: 0x06310040
char const* INIReader::GetFileName() const
{
    if (m_BiniFlag)
        return m_Bini.GetFileName();
    return m_Text.GetFileName();
}

// Retail: 0x06263450
char const* INIReader::GetName() const
{
    return GetFileName();
}

// Retail: 0x0630fe10
char const* INIReader::GetLinePtr()
{
    // The original's sprintf / strcat are unbounded (see the scratch buffers).
    if (m_BiniFlag)
    {
        if (m_Bini.m_Value == nullptr)
            return g_EmptyC;
        _snprintf(g_BiniLineScratch, sizeof(g_BiniLineScratch), "%s = ",
                  m_Bini.String(m_Bini.m_Value->NameOffset));
        g_BiniLineScratch[sizeof(g_BiniLineScratch) - 1] = '\0';
        AppendBounded(g_BiniLineScratch, sizeof(g_BiniLineScratch), m_Bini.JoinParams());
        return g_BiniLineScratch;
    }

    _snprintf(g_TextLineScratch, sizeof(g_TextLineScratch), "%s = %s", m_ValueName, m_ValueParams);
    g_TextLineScratch[sizeof(g_TextLineScratch) - 1] = '\0';
    return g_TextLineScratch;
}

// Retail: 0x06310510
unsigned int INIReader::GetNumParameters() const
{
    // BINI reads m_Value without a check.
    if (m_BiniFlag)
        return m_Bini.m_Value->ParamCount;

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

// Retail: 0x06310560
bool INIReader::IsValueEmpty(unsigned int index)
{
    if (m_BiniFlag)
    {
        if (m_Bini.m_Value != nullptr && index < m_Bini.m_Value->ParamCount)
            return false;
        return true;
    }
    return StringIndex(m_ValueParams, index)[0] == '\0';
}

// Retail: 0x063105b0
bool INIReader::GetValueBool(unsigned int index)
{
    // A BINI float is false only when equal to 0.0: NaN (unordered) is true.
    if (m_BiniFlag)
    {
        if (m_Bini.m_Value == nullptr)
            return false;
        if (index >= m_Bini.m_Value->ParamCount)
        {
            m_Bini.ReportMissingParam(index);
            return false;
        }
        BiniParam const* const param = m_Bini.ParamAt(index);
        switch (param->Type)
        {
        case BINI_PARAM_BYTE:
            return param->Byte != 0;
        case BINI_PARAM_INT:
            return param->IntValue != 0;
        case BINI_PARAM_FLOAT:
            return !(param->FloatValue == 0.0);
        case BINI_PARAM_STRING:
        {
            char const* const field = m_Bini.String(param->StringOffset);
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

// Retail: 0x063107c0
int INIReader::GetValueInt(unsigned int index)
{
    if (m_BiniFlag)
    {
        if (m_Bini.m_Value == nullptr)
            return 0;
        if (index >= m_Bini.m_Value->ParamCount)
        {
            m_Bini.ReportMissingParam(index);
            return 0;
        }
        BiniParam const* const param = m_Bini.ParamAt(index);
        switch (param->Type)
        {
        case BINI_PARAM_BYTE:
            return param->Byte;
        case BINI_PARAM_INT:
            return param->IntValue;
        case BINI_PARAM_FLOAT:
            // _ftol truncates to 64 bits and the low half is kept (2^32 -> 0).
            return (int)(long long)param->FloatValue;
        case BINI_PARAM_STRING:
            return MsvcrtAtoi(m_Bini.String(param->StringOffset));
        default:
            return 0;
        }
    }
    return MsvcrtAtoi(StringIndex(m_ValueParams, index));
}

double INIReader::ValueAsNumber(unsigned int index)
{
    // GetValueFloat's body; the result stays on the x87 stack, so ValueNum sees it
    // unrounded. The BINI default is 0.0.
    if (m_BiniFlag)
    {
        if (m_Bini.m_Value == nullptr)
            return 0.0;
        if (index >= m_Bini.m_Value->ParamCount)
        {
            m_Bini.ReportMissingParam(index);
            return 0.0;
        }
        BiniParam const* const param = m_Bini.ParamAt(index);
        switch (param->Type)
        {
        case BINI_PARAM_BYTE:
            return param->Byte;
        case BINI_PARAM_INT:
            return param->IntValue;
        case BINI_PARAM_FLOAT:
            return param->FloatValue;
        case BINI_PARAM_STRING:
            return MsvcrtAtof(m_Bini.String(param->StringOffset));
        default:
            return 0.0;
        }
    }
    return ParseNumber(StringIndex(m_ValueParams, index));
}

// Retail: 0x063108f0
double INIReader::GetValueFloat(unsigned int index)
{
    // The x87 result is returned unrounded; callers either store it as a
    // float or use the full value.
    return ValueAsNumber(index);
}

// Retail: 0x06310a30
char const* INIReader::GetValueString(unsigned int index)
{
    if (m_BiniFlag)
        return m_Bini.FormatParam(index);
    return StringIndex(m_ValueParams, index);
}

// Retail: 0x06310b70
char const* INIReader::GetValueString()
{
    if (m_BiniFlag)
        return m_Bini.JoinParams();
    return m_ValueParams;
}

// Retail: 0x06310d20
wchar_t const* INIReader::GetValueWstring()
{
    // No terminator is added (m_ValueParams always fits).
    if (m_BiniFlag)
    {
        mbstowcs(g_BiniWideScratch, m_Bini.JoinParams(), 0x100);
        return g_BiniWideScratch;
    }
    mbstowcs(m_ValueWide, m_ValueParams, NAME_CHARS);
    return m_ValueWide;
}

// Retail: 0x062634c0
char const* INIReader::GetValuePtr()
{
    return GetValueString();
}

// Retail: 0x062634d0
char const* INIReader::GetIndexedValue(unsigned int index)
{
    return GetValueString(index);
}

// Retail: 0x062634e0
bool INIReader::GetBool(unsigned int index)
{
    return GetValueBool(index);
}

// Retail: 0x062634b0
double INIReader::ValueNum(unsigned int index)
{
    // GetValueFloat's unrounded x87 result.
    return ValueAsNumber(index);
}

// Retail: 0x06263460
Vector INIReader::GetVector()
{
    // GetValueFloat(0), (1), (2) in that order.
    Vector result;
    result.x = GetValueFloat(0);
    result.y = GetValueFloat(1);
    result.z = GetValueFloat(2);
    return result;
}

// Retail: 0x06310f00
void INIReader::GetState(State& out) const
{
    // BINI writes only Cursor and BiniReader; a null pointer gives
    // a negative offset, kept as such.
    if (m_BiniFlag)
    {
        std::uintptr_t const base = (std::uintptr_t)m_Bini.GetView();
        out.Cursor = m_Bini.Tell();
        out.BiniReader.BlockOffset = (int)((std::uintptr_t)m_Bini.m_Block - base);
        out.BiniReader.ValueIndex = m_Bini.m_ValueIndex;
        out.BiniReader.ValueOffset = (int)((std::uintptr_t)m_Bini.m_Value - base);
        out.BiniReader.ParamsOffset = (int)((std::uintptr_t)m_Bini.m_Params - base);
        return;
    }

    out.Cursor = m_Text.Tell();
    out.TextReader.LineNum = m_Text.LineNum;
    memcpy(out.TextReader.Header, m_Header, NAME_CHARS);
    memcpy(out.TextReader.ValueName, m_ValueName, NAME_CHARS);
    memcpy(out.TextReader.ValueParams, m_ValueParams, NAME_CHARS);
}

// Retail: 0x06310fc0
void INIReader::SetState(State const& in)
{
    // BINI rebuilds the pointers as view + offset even without a view.
    if (m_BiniFlag)
    {
        std::uintptr_t const base = (std::uintptr_t)m_Bini.GetView();
        m_Bini.Seek(in.Cursor);
        m_Bini.m_Block = reinterpret_cast<BINI_Block const*>((base + in.BiniReader.BlockOffset));
        m_Bini.m_ValueIndex = in.BiniReader.ValueIndex;
        m_Bini.m_Value = reinterpret_cast<BINI_Value const*>((base + in.BiniReader.ValueOffset));
        m_Bini.m_Params = reinterpret_cast<BiniParam const*>((base + in.BiniReader.ParamsOffset));
        return;
    }

    m_Text.Seek(in.Cursor);
    m_Text.LineNum = in.TextReader.LineNum;
    memcpy(m_Header, in.TextReader.Header, NAME_CHARS);
    memcpy(m_ValueName, in.TextReader.ValueName, NAME_CHARS);
    memcpy(m_ValueParams, in.TextReader.ValueParams, NAME_CHARS);
}

// Retail: 0x062ed730
void INIReader::LogLink(char const* link) const
{
    // The original build compiled the link logging out; nothing happens.
    (void)link;
}

// Retail: 0x06311080
bool INIReader::IsNumber(char const* candidate) const
{
    // No null check. A quoted letter ('a') is a number; after any other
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
