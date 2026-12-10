// File, Common's buffered file object.
//
// Retail: Common.dll, class File.

#pragma once

#include "Common/Exports.h"

// ============================================================================
// File — simple file I/O wrapper (not IFileSystem)
// ============================================================================

// A CRT FILE* opened for binary reads, with its path, cached size and cached position. The
// ErrorHandler log node embeds one (ErrorHandler.cpp) and reads and writes m_Handle through
// GetHandle / SetHandle.
class COMMON_API File
{
public:
    File();
    ~File();            // Close()

    File(File const&) = delete;

    // A raw copy of the whole object; the copy shares the source's FILE*.
    File& operator=(File const&);

    // A null or empty path skips the body; otherwise the path is copied into
    // m_Name (unbounded in the original), fopen(m_Name, "rb"), and on success m_Length = file
    // size, m_Offset = 0. A handle already open is overwritten, not closed (as in the
    // original). Returns m_Handle != null.
    bool Open(char const* path);  // retail: open
    void Close();                                         // retail: close
    // retail: read
    int Read(void* buffer, int bytes);                    // fread, no m_Offset update
    // Seek(offsetFromStart), then Read(buffer, bytes); the offset is the second parameter.
    int Read(void* buffer, int offsetFromStart, int bytes);  // retail: read
    int ReadLine(char* line, int maxLen);                // retail: read_line
    bool IsOpen();                                       // retail: is_open
    int Eof();                                            // m_Offset >= m_Length; retail: eof
    int Tell() const;                                     // m_Offset; retail: tell
    // -1 is a pure query; otherwise m_Offset changes only for a different value in
    // [0, m_Length]; then fseek to m_Offset, returning m_Offset, or 0 without a handle or on
    // failure.
    int Seek(int newOffset);  // retail: seek
    int GetLength();                                     // m_Length; retail: get_length
    void GetInfo();                                      // retail: get_info
    // retail: set_name
    void SetName(char const* newName);                   // Copy into m_Name
    int SetOffset(int newOffset);                        // retail: set_offset
    // retail: get_name
    char const* GetName() const;                         // Returns m_Name

    FILE* GetHandle() const { return m_Handle; }
    void SetHandle(FILE* value) { m_Handle = value; }

private:
    char m_Name[0x80];    // path; Open() fopen()s this buffer
    FILE* m_Handle;
    int m_Offset;         // cached position (Seek / SetOffset / ReadLine / GetInfo)
    int m_Length;         // cached size (Open / GetInfo)
};
