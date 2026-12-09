// File: the thin wrapper around a CRT FILE* that Common uses for plain file reads.
//
// open, close, read (from the cursor or from an offset), eof, tell and seek. The class layout
// (sizeof 0x8C) is declared in File.h.
//
// Retail: Common.dll.

#include "Common/CmnMisc.h"
#include "Common/File.h"

#include <cstdio>
#include <cstring>

// ============================================================================
// File class — CRT FILE* wrapper, retail layout (sizeof 0x8C, see File.h)

File::File()
{
    // FUN_0630b270. The rest of Name stays uninitialised.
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

bool File::Open(char const* path)
{
    // FUN_0630cdc0. A null or empty Path skips the whole body (the result is the existing
    // handle's null-ness). Deviation: retail's copy into Name is unbounded (UB past 0x80
    // bytes); the port stops at the buffer. An already open handle is overwritten without
    // fclose, as retail.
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

void File::Close()
{
    // FUN_0630cd40: Offset and Length stay.
    if (m_Handle != nullptr)
    {
        fclose(m_Handle);
        m_Handle = nullptr;
    }
}

int File::Read(void* buffer, int bytes)
{
    // FUN_0630cec0. Offset is not updated.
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

int File::ReadLine(char* line, int maxLen)
{
    // FUN_0630cef0. Reads up to MaxLen - 1 chars, stopping at EOF, '\r' or '\n'. EOF with
    // nothing read returns 0. A '\r' not followed by '\n' pushes the peeked char back. The
    // result counts the NUL. With MaxLen == 1 retail holds the Line pointer as the "last
    // char" (never -1 or '\r'), so the result is an empty line and 1.
    int count = 0;
    if (m_Handle == nullptr || line == nullptr || maxLen <= 0)
        return 0;

    int const limit = maxLen - 1;
    int last = 0; // Limit <= 0: retail holds the Line pointer here - never -1 or '\r'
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

int File::Eof()
{
    // FUN_06262d60 (signed compare).
    return m_Offset >= m_Length ? 1 : 0;
}

int File::Tell() const
{
    // FUN_06262dd0: the cached Offset; no handle check, no ftell.
    return m_Offset;
}

int File::Seek(int newOffset)
{
    // FUN_0630ce50. -1 is a pure query. Otherwise Offset changes only for a value in
    // [0, Length]; then a successful fseek returns Offset, and no handle or a failed fseek
    // returns 0.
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

int File::GetLength()
{
    // FUN_06262d50 (ICF-shared with several archetype getters).
    return m_Length;
}

void File::GetInfo()
{
    // FUN_0630cd70. No handle check in retail (callers only reach it with an open handle).
    fseek(m_Handle, 0, SEEK_END);
    m_Length = (int)ftell(m_Handle);
    m_Offset = 0;
    fseek(m_Handle, 0, SEEK_SET);
}

void File::SetName(char const* newName)
{
    // FUN_06262d90. Deviation: retail's copy is unbounded (UB past 0x80 bytes); the port stops
    // at the buffer.
    size_t index = 0;
    for (; index < sizeof(m_Name) - 1 && newName[index] != '\0'; ++index)
        m_Name[index] = newName[index];
    m_Name[index] = '\0';
}

int File::SetOffset(int newOffset)
{
    // FUN_06262db0 (signed compares).
    if (newOffset >= 0 && newOffset <= m_Length)
        m_Offset = newOffset;
    return m_Offset;
}

char const* File::GetName() const
{
    // FUN_06261260 (ICF): Name is at +0.
    return m_Name;
}

File& File::operator=(File const& other)
{
    // FUN_06262e10: a raw 0x8C-byte copy; the copy shares the source's FILE* (retail).
    memmove(static_cast<void*>(this), &other, sizeof(File)); // memmove: self-assignment
    return *this;
}
