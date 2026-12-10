// INIReader and its building blocks: the text and binary (BINI) ini file readers of Common.dll,
// the file mapping and line parser under them, and OrientedBox.
//
// The decorated exports match retail Common.dll (linked into freelancer.exe). The object layout is
// not retail-compatible (no MSVCP60 std::string). See docs/re/common.md (INI).
//
// Retail: Common.dll, Common\Ini.cpp.

#pragma once

#include "Exports.h"

#include "Math/Math3D.h"

#include <cmath>
#include <string>



#include "Common/VectorOps.h"

#include "Common/StringCache.h"

#pragma pack(push, 1)
// The BINI file records: the file header, a block (section) header and a value header. The
// sizes 0x0c/4/3 are the byte counts each FileMap::ReadPtr requests.
struct BINI_Header
{
    unsigned int Magic;
    unsigned int Version;
    unsigned int StringTableOffset;
};

struct BINI_Block
{
    unsigned short NameOffset;
    unsigned short ValueCount;
};

struct BINI_Value
{
    unsigned short NameOffset;
    unsigned char ParamCount;
};

// One BINI parameter: a type byte and a 4-byte payload read according to it (the INIReader
// getters switch on Type).
enum BiniParamType : unsigned char
{
    BINI_PARAM_BYTE = 0,   // the payload's first byte, zero-extended
    BINI_PARAM_INT = 1,    // the payload dword as int
    BINI_PARAM_FLOAT = 2,  // the payload dword as float
    BINI_PARAM_STRING = 3, // the payload dword: an offset into the string table
};

struct BiniParam
{
    BiniParamType Type;
    union
    {
        unsigned char Byte;
        int IntValue;
        float FloatValue;
        unsigned int StringOffset;
    };
};
#pragma pack(pop)

// winnt.h's own definition, repeated so FileMap can hold its OS handles by type without
// pulling <windows.h> into every module that includes this header.
typedef void* HANDLE;

// FileMap -- a read-only view of a file (CreateFileMapping/MapViewOfFile) or of a malloc'd
// copy of a memory buffer. m_FileHandle is INVALID_HANDLE_VALUE when there is none. There is
// no "heap view" flag: Close() frees m_View whenever it is still set after the file branch,
// and the file branch only runs while m_FileHandle is valid.
struct COMMON_API FileMap
{
    FileMap();
    // Close(), then the string destructor.
    ~FileMap();

    // Copy (or assign) m_FileName, then the handles, view, size and cursor verbatim. The OS
    // handles are aliased, not duplicated.
    FileMap(FileMap const& other);
    FileMap& operator=(FileMap const& other);

    bool Open(char const* path);  // retail: open
    bool OpenMemory(void const* buffer, unsigned int bytes);  // retail: open_memory
    void Close();  // retail: close
    void Seek(unsigned int pos);  // retail: seek
    unsigned int Tell() const;  // retail: tell
    bool Eof() const;  // retail: eof
    unsigned int GetFileLength() const;  // retail: get_file_length
    char const* GetFileName() const;  // retail: get_file_name
    void* RequestPointer(unsigned int& bytes);  // retail: request_pointer
    unsigned int Read(void* dest, unsigned int bytes);  // retail: read
    bool ReadPtr(BINI_Header*& out);  // retail: read_ptr
    bool ReadPtr(BINI_Block*& out);  // retail: read_ptr
    bool ReadPtr(BINI_Value*& out);  // retail: read_ptr
    void HandoffTo(FileMap& other);  // retail: handoff_to

    // Inline reads of the view and the raw cursor (Tell returns 0 without a view).
    char* GetView() const { return m_View; }
    unsigned int GetCursor() const { return m_Cursor; }
    // The handles were copied to another map: forget them without closing (view, mapping,
    // file handle, in this order).
    void ForgetHandles()
    {
        m_View = nullptr;
        m_MappingHandle = nullptr;
        m_FileHandle = reinterpret_cast<HANDLE>(-1);  // INVALID_HANDLE_VALUE
    }

protected:
    std::string m_FileName;
    HANDLE m_FileHandle;
    HANDLE m_MappingHandle;
    char* m_View;
    unsigned int m_Size;
    unsigned int m_Cursor;
};

// LineParser32 -- one text line plus a read position. The original exports every method
// (whole struct).
struct COMMON_API LineParser32
{
    LineParser32();

    void Clear();  // retail: clear
    void Set(char const* text, unsigned int count);  // retail: set
    bool Whitespace(char ch) const;  // retail: whitespace
    void SkipWhite();  // retail: skip_white
    char GetChar() const;  // retail: get_char
    bool SkipChar(char ch);  // retail: skip_char
    int FindChar(char ch) const;  // retail: find_char
    unsigned int ReadString(char* dest, char const* terminators);  // retail: read_string
    bool TerminateLine(char ch);  // retail: terminate_line
    unsigned int FetchString(char* dest, unsigned int endPos);  // retail: fetch_string
    unsigned int ReadTerminator(char* dest, char term);  // retail: read_terminator
    unsigned int ReadTerminator2(char* dest, char termA, char termB);  // retail: read_terminator2

    LineParser32& operator=(LineParser32 const& other);

    // True while the read position is inside the line.
    bool HasMore() const { return m_Position < m_Length; }
    // The character at the read position (no bounds check; see HasMore).
    char PeekChar() const { return m_Buffer[m_Position]; }
    void Advance() { m_Position += 1; }

    // TextFile32::ReadLine fills the buffer, the length and the position in place.
    friend struct TextFile32;

private:
    char m_Buffer[0x400];
    unsigned int m_Length;
    unsigned int m_Position;
};

// TextFile32 -- a FileMap read line by line, with a line counter. Its default constructor and
// destructor have FileMap's own bodies, so the constructor leaves LineNum uninitialised.
struct COMMON_API TextFile32 : public FileMap
{
    TextFile32();
    TextFile32(TextFile32 const& other);
    ~TextFile32();
    TextFile32& operator=(TextFile32 const& other);

    unsigned int GetLineNum() const;  // retail: get_line_num
    bool ReadLine(LineParser32& line);  // retail: read_line

    unsigned int LineNum;
};

// Retail exports only the public API below, member by member (no private helper and
// no static constant of this port leaves the DLL), so the class itself is not dllexport.
//
// INIReader reads a text INI file or a binary BINI file through one interface: headers,
// values and their parameters.
class INIReader  // retail: INI_Reader
{
public:
    // A saved read position (GetState / SetState). The text reader saves the cursor, the line
    // number and its three name buffers. The BINI reader writes only Cursor and BiniReader;
    // the rest of the caller's State is left as it was.
    struct State
    {
        struct Text
        {
            int LineNum;
            char Header[0x400];
            char ValueName[0x400];
            char ValueParams[0x400];
        };
        // Offsets from the BINI view; a null pointer is saved as a negative offset.
        struct Bini
        {
            int BlockOffset;
            short ValueIndex;
            int ValueOffset;
            int ParamsOffset;
        };

        unsigned int Cursor;            // both modes
        union
        {
            Text TextReader;
            Bini BiniReader;
        };
    };

    COMMON_API INIReader();
    COMMON_API ~INIReader();

    // Memberwise copy / assignment of every member in declaration order -- both FileMaps included, so the copy aliases the source's open
    // OS mappings (see FileMap's own copy note).
    COMMON_API INIReader(INIReader const& other);
    COMMON_API INIReader& operator=(INIReader const& other);

    COMMON_API bool Open(char const* path, bool fatal);  // retail: open
    COMMON_API bool OpenMemory(char const* buffer, unsigned int bytes);  // retail: open_memory
    COMMON_API void Close();  // retail: close
    COMMON_API void Reset();  // retail: reset
    COMMON_API void Seek(unsigned int pos);  // retail: seek
    COMMON_API unsigned int Tell() const;  // retail: tell
    COMMON_API int GetLineNum() const;  // retail: get_line_num

    COMMON_API bool ReadHeader();  // retail: read_header
    COMMON_API bool ReadValue();  // retail: read_value
    COMMON_API bool FindHeader(char const* name);  // retail: find_header
    COMMON_API bool IsHeader(char const* name);  // retail: is_header
    COMMON_API bool IsValue(char const* name);  // retail: is_value
    COMMON_API bool IsEnd() const;  // retail: is_end

    COMMON_API char const* GetHeaderPtr();  // retail: get_header_ptr
    COMMON_API char const* GetNamePtr();  // retail: get_name_ptr
    COMMON_API char const* GetFileName() const;  // retail: get_file_name
    COMMON_API char const* GetName() const;  // retail: get_name
    COMMON_API char const* GetLinePtr();  // retail: get_line_ptr

    COMMON_API unsigned int GetNumParameters() const;  // retail: get_num_parameters
    COMMON_API bool IsValueEmpty(unsigned int index);  // retail: is_value_empty
    COMMON_API bool GetValueBool(unsigned int index);  // retail: get_value_bool
    COMMON_API int GetValueInt(unsigned int index);  // retail: get_value_int
    // The original leaves the result unrounded on the x87 stack and callers use it at that
    // precision, so this returns double.
    COMMON_API double GetValueFloat(unsigned int index);  // retail: get_value_float
    COMMON_API char const* GetValueString(unsigned int index);  // retail: get_value_string
    COMMON_API char const* GetValueString();  // retail: get_value_string
    COMMON_API wchar_t const* GetValueWstring();  // retail: get_value_wstring
    COMMON_API char const* GetValuePtr();  // retail: get_value_ptr
    COMMON_API char const* GetIndexedValue(unsigned int index);  // retail: get_indexed_value
    COMMON_API bool GetBool(unsigned int index);  // retail: get_bool
    COMMON_API double ValueNum(unsigned int index);  // retail: value_num
    COMMON_API Vector GetVector();  // retail: get_vector

    COMMON_API void GetState(State& out) const;  // retail: get_state
    COMMON_API void SetState(State const& in);  // retail: set_state
    COMMON_API bool IsNumber(char const* candidate) const;  // retail: is_number
    // The retail build compiled the link logging out.
    COMMON_API void LogLink(char const* link) const;  // retail: log_link

private:
    static unsigned int const NAME_CHARS = 0x400;
    // The original's join buffer is char[0x100] and is filled with unbounded strcat: a value
    // whose joined parameters reach 0x100 chars overruns into m_BiniFlag and past the object
    // (undefined behaviour). Here the buffer is larger and truncates only beyond it, which
    // changes the object size; every user of INIReader (content, server, freelancer,
    // flserver) is built against this header.
    static unsigned int const JOIN_CHARS = 0x1000;

    // The BINI half: a FileMap plus the header, block, value and parameter cursors. Init and
    // FormatParam run on this sub-object; nothing about it is exported.
    struct BiniFile : public FileMap
    {
        BiniFile();

        bool Init();
        char const* FormatParam(unsigned int index);
        void ReportMissingParam(unsigned int index) const;  // shared by every getter
        BiniParam const* ParamAt(unsigned int index) const;
        char const* String(unsigned int offset) const;
        char const* JoinParams();                           // parameters joined with ", "

        // INIReader's reading, header and save / restore functions step the block, value and
        // parameter cursors directly.
        friend class INIReader;

    private:
        BINI_Header const* m_FileHeader;
        char const* m_StringBase;
        BINI_Block const* m_Block;
        short m_ValueIndex;               // signed 16-bit
        BINI_Value const* m_Value;
        BiniParam const* m_Params;       // m_Value->ParamCount entries
        char m_Joined[JOIN_CHARS];
    };

    bool ReadTextHeader();
    bool ReadTextValue();
    bool ReadBiniHeader();   // ReadHeader's BINI branch
    double ValueAsNumber(unsigned int index); // GetValueFloat's unrounded x87 result

    TextFile32 m_Text;
    char m_Header[NAME_CHARS];
    char m_ValueName[NAME_CHARS];
    char m_ValueParams[NAME_CHARS];
    wchar_t m_ValueWide[NAME_CHARS];
    BiniFile m_Bini;
    bool m_BiniFlag;
};
