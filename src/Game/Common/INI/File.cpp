// File: the thin wrapper around a CRT FILE* that Common uses for plain file reads.
//
// Open, Close, Read (from the cursor or from an offset), Eof, Tell and Seek.
//
// Retail: Common.dll.

#include "Common/CmnMisc.h"
#include "Common/File.h"

#include <cstdio>
#include <cstring>

// Retail: 0x0630b270
File::File()
{
    // The rest of m_Name stays uninitialised.
    m_Name[0] = '\0';
    m_Handle = nullptr;
    m_Length = 0;
    m_Offset = 0;
}

// Retail: 0x0630b290
File::~File()
{
    Close();
}

// Retail: 0x0630cdc0
bool File::Open(char const* path)
{
    // A null or empty path skips the whole body (the result is whether m_Handle is already
    // set). The original's copy into m_Name is unbounded (undefined past 0x80 bytes); here it
    // stops at the end of the buffer. An already open handle is overwritten without fclose,
    // as in the original.
    if (path != nullptr && path[0] != '\0')
    {
        size_t index = 0;
        for (; index < sizeof(m_Name) - 1 && path[index] != '\0'; ++index)
            m_Name[index] = path[index];
        m_Name[index] = '\0';

        m_Handle = fopen(m_Name, "rb");
        if (m_Handle != nullptr)
        {
            fseek(m_Handle, 0, SEEK_END);
            m_Length = (int)ftell(m_Handle);
            m_Offset = 0;
            fseek(m_Handle, 0, SEEK_SET);
        }
    }
    return m_Handle != nullptr;
}

// Retail: 0x0630cd40
void File::Close()
{
    // m_Offset and m_Length stay.
    if (m_Handle != nullptr)
    {
        fclose(m_Handle);
        m_Handle = nullptr;
    }
}

// Retail: 0x0630cec0
int File::Read(void* buffer, int bytes)
{
    // m_Offset is not updated.
    if (m_Handle == nullptr)
        return 0;
    return (int)fread(buffer, 1, bytes, m_Handle);
}

// Retail: 0x06262de0
int File::Read(void* buffer, int offsetFromStart, int bytes)
{
    Seek(offsetFromStart);
    return Read(buffer, bytes);
}

// Retail: 0x0630cef0
int File::ReadLine(char* line, int maxLen)
{
    // Reads up to maxLen - 1 chars, stopping at EOF, '\r' or '\n'. EOF with nothing read
    // returns 0. A '\r' not followed by '\n' pushes the peeked char back. The result counts
    // the NUL. With maxLen == 1 nothing is read, so the result is an empty line and 1.
    int count = 0;
    if (m_Handle == nullptr || line == nullptr || maxLen <= 0)
        return 0;

    int const limit = maxLen - 1;
    int last = 0; // limit <= 0 reads nothing: last is neither -1 nor '\r'
    if (limit > 0)
    {
        for (;;)
        {
            last = fgetc(m_Handle);
            if (last == -1 || last == '\r' || last == '\n')
                break;
            line[count] = (char)last;
            ++count;
            if (count >= limit)
                break;
        }
    }

    if (last == -1 && count == 0)
        return 0;

    line[count] = '\0';
    ++count;
    if (last == '\r')
    {
        if (fgetc(m_Handle) != '\n')
            fseek(m_Handle, -1, SEEK_CUR);
    }
    m_Offset = (int)ftell(m_Handle);
    return count;
}

// Retail: 0x06262d80
bool File::IsOpen()
{
    return m_Handle != nullptr;
}

// Retail: 0x06262d60
int File::Eof()
{
    // Signed compare.
    return m_Offset >= m_Length ? 1 : 0;
}

// Retail: 0x06262dd0
int File::Tell() const
{
    // The cached m_Offset; no handle check, no ftell.
    return m_Offset;
}

// Retail: 0x0630ce50
int File::Seek(int newOffset)
{
    // -1 is a pure query. Otherwise m_Offset changes only for a value in [0, m_Length]; then
    // a successful fseek returns m_Offset, and no handle or a failed fseek returns 0.
    if (newOffset == -1)
        return m_Offset;
    if (newOffset != m_Offset && newOffset >= 0 && newOffset <= m_Length)
        m_Offset = newOffset;
    if (m_Handle != nullptr)
    {
        if (fseek(m_Handle, m_Offset, SEEK_SET) == 0)
            return m_Offset;
    }
    return 0;
}

// Retail: 0x06262d50
int File::GetLength()
{
    return m_Length;
}

// Retail: 0x0630cd70
void File::GetInfo()
{
    // No handle check, as in the original (callers only reach it with an open handle).
    fseek(m_Handle, 0, SEEK_END);
    m_Length = (int)ftell(m_Handle);
    m_Offset = 0;
    fseek(m_Handle, 0, SEEK_SET);
}

// Retail: 0x06262d90
void File::SetName(char const* newName)
{
    // The original's copy is unbounded (undefined past 0x80 bytes); here it stops at the end
    // of the buffer.
    size_t index = 0;
    for (; index < sizeof(m_Name) - 1 && newName[index] != '\0'; ++index)
        m_Name[index] = newName[index];
    m_Name[index] = '\0';
}

// Retail: 0x06262db0
int File::SetOffset(int newOffset)
{
    // Signed compares.
    if (newOffset >= 0 && newOffset <= m_Length)
        m_Offset = newOffset;
    return m_Offset;
}

// Retail: 0x06261260
char const* File::GetName() const
{
    return m_Name;
}

// Retail: 0x06262e10
File& File::operator=(File const& other)
{
    // A raw copy of the whole object; the copy shares the source's FILE*, as in the original.
    memmove(static_cast<void*>(this), &other, sizeof(File)); // memmove: self-assignment
    return *this;
}
