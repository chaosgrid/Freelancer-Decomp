// File, Common's buffered file object.
//
// Retail: Common.dll, class File.

#pragma once

#include "Common/Exports.h"

// ============================================================================
// File — simple file I/O wrapper (not IFileSystem)
// ============================================================================

// Retail layout, sizeof 0x8C: operator= (06262e10) copies 0x23 dwords; File::File
// (0630b270) zeroes Name[0], +0x80, +0x84, +0x88. The ErrorHandler log node embeds one at
// +0x14 (ErrorHandler.cpp), whose code reads and writes Handle (+0x80 of the File, node
// +0x94) through GetHandle / SetHandle.
class COMMON_API File
{
public:
    File();             // 0630b270
    ~File();            // JMP close

    File(File const&) = delete;

    // 06262e10: raw 0x8C-byte copy (MOVSD x 0x23) - the copy shares the source's FILE*.
    File& operator=(File const&);

    // A null or empty Path skips the body; otherwise the path is copied into
    // Name (unbounded in retail), fopen(Name, "rb"), and on success Length = file size,
    // Offset = 0. A handle already open is overwritten, not closed (as retail).
    // Returns Handle != null.
    bool Open(char const* path);  // retail: open
    void Close();                                         // retail: close
    // retail: read
    int Read(void* buffer, int bytes);                    // 0630cec0: fread, no Offset update
    // 06262de0: seek(OffsetFromStart), then read(Buffer, Bytes) - the offset is the
    // SECOND parameter (?read@File@@QAEHPAXHH@Z, param_2 goes to seek).
    int Read(void* buffer, int offsetFromStart, int bytes);  // retail: read
    int ReadLine(char* line, int maxLen);                // retail: read_line
    bool IsOpen();                                       // retail: is_open
    int Eof();                                            // Offset >= Length; retail: eof
    int Tell() const;                                     // Offset; retail: tell
    // -1 is a pure query; otherwise Offset changes only for a different value in
    // [0, Length]; then fseek to Offset, returning Offset, or 0 without a handle or on failure.
    int Seek(int newOffset);  // retail: seek
    int GetLength();                                     // Length; retail: get_length
    void GetInfo();                                      // retail: get_info
    // retail: set_name
    void SetName(char const* newName);                   // Copy into Name
    int SetOffset(int newOffset);                        // retail: set_offset
    // retail: get_name
    char const* GetName() const;                         // Returns this (Name)

    FILE* GetHandle() const { return m_Handle; }
    void SetHandle(FILE* value) { m_Handle = value; }

private:
    char m_Name[0x80];    // +0x00  path; open() fopen()s this buffer
    FILE* m_Handle;
    int m_Offset;         // +0x84  cached position (seek / set_offset / read_line / get_info)
    int m_Length;         // +0x88  cached size (open / get_info)
};
