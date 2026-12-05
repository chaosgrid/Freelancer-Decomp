// The text file layer of the INI reader: FileMap, LineParser32 and TextFile32.
//
// FileMap is a file mapped, or a buffer copied, into memory; LineParser32 is one line with its
// read cursor; TextFile32 is a FileMap plus a line counter. INI_Reader (INIReader.cpp) reads
// text INIs through these.
//
// Retail: Common.dll.

#include "Common/INIReader.h"

#include <stdlib.h>
#include <string.h>
#include <windows.h>

FileMap::FileMap()
    : m_FileHandle(INVALID_HANDLE_VALUE)
    , m_MappingHandle(nullptr)
    , m_View(nullptr)
    , m_Size(0)
    , m_Cursor(0)
{
    // .text:06263040
}

FileMap::~FileMap()
{
    // .text:06263310
    Close();
}

FileMap::FileMap(FileMap const& other)
    : m_FileName(other.m_FileName)
    , m_FileHandle(other.m_FileHandle)
    , m_MappingHandle(other.m_MappingHandle)
    , m_View(other.m_View)
    , m_Size(other.m_Size)
    , m_Cursor(other.m_Cursor)
{
    // .text:06262ac0: the handles are copied verbatim (shared, not duplicated).
}

FileMap& FileMap::operator=(FileMap const& other)
{
    // .text:06262c00. Nothing previously held by `this` is closed.
    m_FileName = other.m_FileName;
    m_FileHandle = other.m_FileHandle;
    m_MappingHandle = other.m_MappingHandle;
    m_View = other.m_View;
    m_Size = other.m_Size;
    m_Cursor = other.m_Cursor;
    return *this;
}

void FileMap::Close()
{
    // .text:06262630.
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

bool FileMap::Open(char const* path)
{
    // .text:06262750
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

bool FileMap::OpenMemory(void const* buffer, unsigned int bytes)
{
    // .text:06262980. No close() first; the malloc result is not checked.
    if (buffer == nullptr || bytes == 0)
        return false;

    m_View = static_cast<char*>(malloc(bytes));
    memcpy(m_View, buffer, bytes);
    m_Size = bytes;
    m_Cursor = 0;
    return true;
}

void FileMap::Seek(unsigned int pos)
{
    // .text:06262a10.
    if (m_View == nullptr)
        return;
    m_Cursor = (pos <= m_Size) ? pos : m_Size;
}

unsigned int FileMap::Tell() const
{
    // .text:06262a00.
    if (m_View != nullptr)
        return m_Cursor;
    return 0;
}

bool FileMap::Eof() const
{
    // .text:062629f0: no View check.
    return !(m_Cursor < m_Size);
}

unsigned int FileMap::GetFileLength() const
{
    // .text:062629e0
    return m_Size;
}

char const* FileMap::GetFileName() const
{
    // .text:062629d0
    return m_FileName.c_str();
}

void* FileMap::RequestPointer(unsigned int& bytes)
{
    // .text:06262a30.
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

unsigned int FileMap::Read(void* dest, unsigned int bytes)
{
    // .text:06262a70. Dest is not checked.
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
    // The three read_ptr bodies: an inlined request_pointer; a short read nulls the out pointer.
    template <typename T>
    bool ReadBiniPtr(FileMap& map, T*& out, unsigned int want)
    {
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

bool FileMap::ReadPtr(BINI_Header*& out)
{
    // .text:0626c010
    return ReadBiniPtr(*this, out, 0x0c);
}

bool FileMap::ReadPtr(BINI_Block*& out)
{
    // .text:0626c060
    return ReadBiniPtr(*this, out, 4);
}

bool FileMap::ReadPtr(BINI_Value*& out)
{
    // .text:0626c0b0
    return ReadBiniPtr(*this, out, 3);
}

void FileMap::HandoffTo(FileMap& other)
{
    // .text:062624c0. What Other held before is NOT closed; `this` keeps its name, Size and
    // Cursor. No self-check: handing off to itself drops the handles.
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

LineParser32::LineParser32()
{
    // .text:06262e50. Length +0x400, Position +0x404.
    m_Buffer[0] = '\0';
    m_Position = 0;
    m_Length = 0;
}

void LineParser32::Clear()
{
    // .text:06262e30
    m_Buffer[0] = '\0';
    m_Position = 0;
    m_Length = 0;
}

void LineParser32::Set(char const* text, unsigned int count)
{
    // .text:06262e70. Unclamped: a Count past 0x3ff overruns the buffer as in retail.
    memcpy(m_Buffer, text, count);
    m_Buffer[count] = '\0';
    m_Length = count;
    m_Position = 0;
}

bool LineParser32::Whitespace(char ch) const
{
    // .text:06262eb0
    return ch == ' ' || ch == '\t';
}

void LineParser32::SkipWhite()
{
    // .text:06262ed0. No Length bound; the NUL at Buffer[Length] stops it.
    while (m_Buffer[m_Position] == ' ' || m_Buffer[m_Position] == '\t')
        m_Position += 1;
}

char LineParser32::GetChar() const
{
    // .text:06262ef0
    if (m_Position < m_Length)
        return m_Buffer[m_Position];
    return '\0';
}

bool LineParser32::SkipChar(char ch)
{
    // .text:06262f10.
    if (m_Position < m_Length && m_Buffer[m_Position] == ch)
    {
        m_Position += 1;
        return true;
    }
    return false;
}

int LineParser32::FindChar(char ch) const
{
    // .text:06262f40
    for (unsigned int index = m_Position; index < m_Length; index += 1)
    {
        if (m_Buffer[index] == ch)
            return (int)index;
    }
    return -1;
}

unsigned int LineParser32::ReadString(char* dest, char const* terminators)
{
    // .text:06262f70. Position moves over the terminator, or past the NUL when there was none.
    // No Length bound and no null checks.
    char const* const start = m_Buffer + m_Position;
    unsigned int const count = (unsigned int)strcspn(start, terminators);
    memcpy(dest, start, count);
    dest[count] = '\0';
    m_Position += count + 1;
    return count;
}

bool LineParser32::TerminateLine(char ch)
{
    // .text:06262fd0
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

unsigned int LineParser32::FetchString(char* dest, unsigned int endPos)
{
    // .text:0630f170. Position is not advanced. A negative Count copies (unsigned)Count bytes
    // as retail does.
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

unsigned int LineParser32::ReadTerminator(char* dest, char term)
{
    // .text:0630f1d0. Position is left ON the terminator; trailing white space is dropped from
    // the copy only.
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

unsigned int LineParser32::ReadTerminator2(char* dest, char termA, char termB)
{
    // .text:0630f250: like read_terminator with two terminators, but every byte is stored
    // into Dest while scanning and the trailing ' ' / '\t' trim reads Dest.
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

LineParser32& LineParser32::operator=(LineParser32 const& other)
{
    // .text:06263010: no self check.
    memmove(m_Buffer, other.m_Buffer, sizeof(m_Buffer));
    m_Length = other.m_Length;
    m_Position = other.m_Position;
    return *this;
}

// ---------------------------------------------------------------------------------------------
// TextFile32 (FileMap + line counter)
// ---------------------------------------------------------------------------------------------

TextFile32::TextFile32()
{
    // .text:06263040, the FileMap ctor itself (ICF): LineNum (+0x24) is not written.
}

TextFile32::TextFile32(TextFile32 const& other)
    : FileMap(other)
    , m_LineNum(other.m_LineNum)
{
    // .text:06263070
}

TextFile32::~TextFile32()
{
    // .text:06263310, the FileMap dtor itself (ICF).
}

TextFile32& TextFile32::operator=(TextFile32 const& other)
{
    // .text:062631b0
    FileMap::operator=(other);
    m_LineNum = other.m_LineNum;
    return *this;
}

unsigned int TextFile32::GetLineNum() const
{
    // .text:06263030
    return m_LineNum;
}

bool TextFile32::ReadLine(LineParser32& line)
{
    // .text:0630f2c0. LineNum is bumped on every call, failures included. A line is at most a
    // 0x3ff-byte window; a longer one is split there. The pair partner (byte ^ 7: "\r\n" or
    // "\n\r") is consumed only when inside the window.
    unsigned int const start = (m_View != nullptr) ? m_Cursor : 0;
    m_LineNum += 1;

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
