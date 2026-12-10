// The text file layer of the INI reader: FileMap, LineParser32 and TextFile32.
//
// FileMap is a file mapped, or a buffer copied, into memory; LineParser32 is one line with its
// read cursor; TextFile32 is a FileMap plus a line counter. INIReader (INIReader.cpp) reads
// text INIs through these.
//
// Retail: Common.dll.

#include "Common/INIReader.h"

#include <stdlib.h>
#include <string.h>
#include <windows.h>

// Retail: 0x06263040
FileMap::FileMap()
    : m_FileHandle(INVALID_HANDLE_VALUE)
    , m_MappingHandle(nullptr)
    , m_View(nullptr)
    , m_Size(0)
    , m_Cursor(0)
{
}

// Retail: 0x06263310
FileMap::~FileMap()
{
    Close();
}

// Retail: 0x06262ac0
FileMap::FileMap(FileMap const& other)
    : m_FileName(other.m_FileName)
    , m_FileHandle(other.m_FileHandle)
    , m_MappingHandle(other.m_MappingHandle)
    , m_View(other.m_View)
    , m_Size(other.m_Size)
    , m_Cursor(other.m_Cursor)
{
    // The handles are copied verbatim (shared, not duplicated).
}

// Retail: 0x06262c00
FileMap& FileMap::operator=(FileMap const& other)
{
    // Nothing previously held by `this` is closed.
    m_FileName = other.m_FileName;
    m_FileHandle = other.m_FileHandle;
    m_MappingHandle = other.m_MappingHandle;
    m_View = other.m_View;
    m_Size = other.m_Size;
    m_Cursor = other.m_Cursor;
    return *this;
}

// Retail: 0x06262630
void FileMap::Close()
{
    m_FileName.clear();
    if (m_FileHandle != INVALID_HANDLE_VALUE)
    {
        if (m_MappingHandle != nullptr)
        {
            if (m_View != nullptr)
            {
                UnmapViewOfFile(m_View);
                m_View = nullptr;
                m_Size = 0;
            }
            CloseHandle(m_MappingHandle);
            m_MappingHandle = nullptr;
        }
        CloseHandle(m_FileHandle);
        m_FileHandle = INVALID_HANDLE_VALUE;
    }
    if (m_View != nullptr)
    {
        free(m_View);
        m_View = nullptr;
        m_Size = 0;
    }
    m_Cursor = 0;
}

// Retail: 0x06262750
bool FileMap::Open(char const* path)
{
    Close();
    m_FileName = path;

    m_FileHandle = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (m_FileHandle != INVALID_HANDLE_VALUE)
    {
        m_MappingHandle = CreateFileMappingA(m_FileHandle, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (m_MappingHandle != nullptr)
        {
            m_Size = GetFileSize(m_FileHandle, nullptr);
            m_View = static_cast<char*>(MapViewOfFile(m_MappingHandle, FILE_MAP_READ, 0, 0, m_Size));
            if (m_View != nullptr)
            {
                m_Cursor = 0;
                return true;
            }
        }
    }

    Close();
    return false;
}

// Retail: 0x06262980
bool FileMap::OpenMemory(void const* buffer, unsigned int bytes)
{
    // No Close() first; the malloc result is not checked.
    if (buffer == nullptr || bytes == 0)
        return false;

    m_View = static_cast<char*>(malloc(bytes));
    memcpy(m_View, buffer, bytes);
    m_Size = bytes;
    m_Cursor = 0;
    return true;
}

// Retail: 0x06262a10
void FileMap::Seek(unsigned int pos)
{
    if (m_View == nullptr)
        return;
    m_Cursor = (pos <= m_Size) ? pos : m_Size;
}

// Retail: 0x06262a00
unsigned int FileMap::Tell() const
{
    if (m_View != nullptr)
        return m_Cursor;
    return 0;
}

// Retail: 0x062629f0
bool FileMap::Eof() const
{
    // No m_View check.
    return !(m_Cursor < m_Size);
}

// Retail: 0x062629e0
unsigned int FileMap::GetFileLength() const
{
    return m_Size;
}

// Retail: 0x062629d0
char const* FileMap::GetFileName() const
{
    return m_FileName.c_str();
}

// Retail: 0x06262a30
void* FileMap::RequestPointer(unsigned int& bytes)
{
    if (m_View != nullptr && m_Cursor < m_Size)
    {
        unsigned int const remain = m_Size - m_Cursor;
        if (bytes > remain)
            bytes = remain;
        unsigned int const start = m_Cursor;
        m_Cursor = start + bytes;
        return m_View + start;
    }
    bytes = 0;
    return nullptr;
}

// Retail: 0x06262a70
unsigned int FileMap::Read(void* dest, unsigned int bytes)
{
    // dest is not checked.
    if (m_View == nullptr || m_Cursor >= m_Size)
        return 0;

    unsigned int const remain = m_Size - m_Cursor;
    if (bytes > remain)
        bytes = remain;

    char const* const src = m_View + m_Cursor;
    m_Cursor += bytes;
    if (src != nullptr)
        memcpy(dest, src, bytes);
    return bytes;
}

// Helpers local to this file.
namespace
{
    // The body of the three ReadPtr overloads: RequestPointer for one record; a short read
    // nulls the out pointer.
    template <typename T>
    bool ReadBiniPtr(FileMap& map, T*& out)
    {
        unsigned int const want = sizeof(T);
        unsigned int got = want;
        out = static_cast<T*>(map.RequestPointer(got));
        if (got != want)
        {
            out = nullptr;
            return false;
        }
        return true;
    }
} // namespace

// Retail: 0x0626c010
bool FileMap::ReadPtr(BINI_Header*& out)
{
    return ReadBiniPtr(*this, out);
}

// Retail: 0x0626c060
bool FileMap::ReadPtr(BINI_Block*& out)
{
    return ReadBiniPtr(*this, out);
}

// Retail: 0x0626c0b0
bool FileMap::ReadPtr(BINI_Value*& out)
{
    return ReadBiniPtr(*this, out);
}

// Retail: 0x062624c0
void FileMap::HandoffTo(FileMap& other)
{
    // What other held before is not closed; `this` keeps its name, m_Size and m_Cursor. No
    // self-check: handing off to itself drops the handles.
    other.m_FileName = m_FileName;
    other.m_FileHandle = m_FileHandle;
    other.m_MappingHandle = m_MappingHandle;
    other.m_View = m_View;
    other.m_Size = m_Size;
    other.m_Cursor = m_Cursor;

    m_View = nullptr;
    m_MappingHandle = nullptr;
    m_FileHandle = INVALID_HANDLE_VALUE;
}

// ---------------------------------------------------------------------------------------------
// LineParser32
// ---------------------------------------------------------------------------------------------

// Retail: 0x06262e50
LineParser32::LineParser32()
{
    m_Buffer[0] = '\0';
    m_Position = 0;
    m_Length = 0;
}

// Retail: 0x06262e30
void LineParser32::Clear()
{
    m_Buffer[0] = '\0';
    m_Position = 0;
    m_Length = 0;
}

// Retail: 0x06262e70
void LineParser32::Set(char const* text, unsigned int count)
{
    // Unclamped: a count past 0x3ff overruns the buffer, as in the original.
    memcpy(m_Buffer, text, count);
    m_Buffer[count] = '\0';
    m_Length = count;
    m_Position = 0;
}

// Retail: 0x06262eb0
bool LineParser32::Whitespace(char ch) const
{
    return ch == ' ' || ch == '\t';
}

// Retail: 0x06262ed0
void LineParser32::SkipWhite()
{
    // No m_Length bound; the NUL at m_Buffer[m_Length] stops it.
    while (m_Buffer[m_Position] == ' ' || m_Buffer[m_Position] == '\t')
        m_Position += 1;
}

// Retail: 0x06262ef0
char LineParser32::GetChar() const
{
    if (m_Position < m_Length)
        return m_Buffer[m_Position];
    return '\0';
}

// Retail: 0x06262f10
bool LineParser32::SkipChar(char ch)
{
    if (m_Position < m_Length && m_Buffer[m_Position] == ch)
    {
        m_Position += 1;
        return true;
    }
    return false;
}

// Retail: 0x06262f40
int LineParser32::FindChar(char ch) const
{
    for (unsigned int index = m_Position; index < m_Length; index += 1)
    {
        if (m_Buffer[index] == ch)
            return (int)index;
    }
    return -1;
}

// Retail: 0x06262f70
unsigned int LineParser32::ReadString(char* dest, char const* terminators)
{
    // m_Position moves over the terminator, or past the NUL when there was none. No m_Length
    // bound and no null checks.
    char const* const start = m_Buffer + m_Position;
    unsigned int const count = (unsigned int)strcspn(start, terminators);
    memcpy(dest, start, count);
    dest[count] = '\0';
    m_Position += count + 1;
    return count;
}

// Retail: 0x06262fd0
bool LineParser32::TerminateLine(char ch)
{
    for (unsigned int index = m_Position; index < m_Length; index += 1)
    {
        if (m_Buffer[index] == ch)
        {
            m_Length = index;
            return true;
        }
    }
    return false;
}

// Retail: 0x0630f170
unsigned int LineParser32::FetchString(char* dest, unsigned int endPos)
{
    // m_Position is not advanced. A negative count copies (unsigned)count bytes, as in the
    // original.
    int count = (int)(endPos - m_Position);
    if (count > 0)
    {
        char const* last = m_Buffer + m_Position + count - 1;
        while (*last == ' ' || *last == '\t')
        {
            count -= 1;
            last -= 1;
            if (count <= 0)
                break;
        }
    }
    memcpy(dest, m_Buffer + m_Position, (unsigned int)count);
    dest[count] = '\0';
    return (unsigned int)count;
}

// Retail: 0x0630f1d0
unsigned int LineParser32::ReadTerminator(char* dest, char term)
{
    // m_Position is left on the terminator; trailing white space is dropped from the copy
    // only.
    unsigned int const remain = m_Length - m_Position;
    unsigned int count = 0;
    if (remain != 0)
    {
        do
        {
            if (m_Buffer[m_Position + count] == term)
                break;
            count += 1;
        } while (count < remain);
    }
    char const* const start = m_Buffer + m_Position;
    m_Position += count;
    while (count != 0 && (start[count - 1] == ' ' || start[count - 1] == '\t'))
        count -= 1;
    memcpy(dest, start, count);
    dest[count] = '\0';
    return count;
}

// Retail: 0x0630f250
unsigned int LineParser32::ReadTerminator2(char* dest, char termA, char termB)
{
    // Like ReadTerminator with two terminators, but every byte is stored into dest while
    // scanning and the trailing ' ' / '\t' trim reads dest.
    unsigned int const remain = m_Length - m_Position;
    unsigned int count = 0;
    if (remain != 0)
    {
        do
        {
            char const ch = m_Buffer[m_Position + count];
            if (ch == termA || ch == termB)
                break;
            dest[count] = ch;
            count += 1;
        } while (count < remain);
    }
    m_Position += count;
    while (count != 0 && (dest[count - 1] == ' ' || dest[count - 1] == '\t'))
        count -= 1;
    dest[count] = '\0';
    return count;
}

// Retail: 0x06263010
LineParser32& LineParser32::operator=(LineParser32 const& other)
{
    // No self check.
    memmove(m_Buffer, other.m_Buffer, sizeof(m_Buffer));
    m_Length = other.m_Length;
    m_Position = other.m_Position;
    return *this;
}

// ---------------------------------------------------------------------------------------------
// TextFile32 (FileMap + line counter)
// ---------------------------------------------------------------------------------------------

// Retail: 0x06263040
TextFile32::TextFile32()
{
    // The same body as the FileMap constructor: LineNum is not written.
}

// Retail: 0x06263070
TextFile32::TextFile32(TextFile32 const& other)
    : FileMap(other)
    , LineNum(other.LineNum)
{
}

// Retail: 0x06263310
TextFile32::~TextFile32()
{
    // The same body as the FileMap destructor.
}

// Retail: 0x062631b0
TextFile32& TextFile32::operator=(TextFile32 const& other)
{
    FileMap::operator=(other);
    LineNum = other.LineNum;
    return *this;
}

// Retail: 0x06263030
unsigned int TextFile32::GetLineNum() const
{
    return LineNum;
}

// Retail: 0x0630f2c0
bool TextFile32::ReadLine(LineParser32& line)
{
    // LineNum is bumped on every call, failures included. A line is at most a
    // 0x3ff-byte window; a longer one is split there. The pair partner (byte ^ 7: "\r\n" or
    // "\n\r") is consumed only when inside the window.
    unsigned int const start = (m_View != nullptr) ? m_Cursor : 0;
    LineNum += 1;

    if (m_View != nullptr && m_Cursor < m_Size)
    {
        unsigned int window = 0x3ff;
        unsigned int const remain = m_Size - m_Cursor;
        if (remain < window)
            window = remain;
        char const* const src = m_View + m_Cursor;
        m_Cursor += window;
        if (src != nullptr)
        {
            unsigned int textLength = window;
            unsigned int consumed = window;
            for (unsigned int index = 0; index < window; index += 1)
            {
                char const ch = src[index];
                if (ch != '\r' && ch != '\n')
                    continue;

                textLength = index;
                unsigned int next = index + 1;
                if (next < window && src[next] == (char)(ch ^ 7))
                    next += 1;
                consumed = next;
                break;
            }

            memcpy(line.m_Buffer, src, textLength);
            line.m_Buffer[textLength] = '\0';
            line.m_Length = textLength;
            line.m_Position = 0;

            unsigned int const newCursor = start + consumed;
            if (m_View != nullptr)
                m_Cursor = (newCursor <= m_Size) ? newCursor : m_Size;
            return true;
        }
    }

    line.m_Buffer[0] = '\0';
    line.m_Position = 0;
    line.m_Length = 0;
    return false;
}
