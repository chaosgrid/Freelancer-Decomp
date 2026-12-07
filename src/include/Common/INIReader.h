// INI_Reader and its building blocks: the text and binary (BINI) ini file readers of Common.dll,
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

// Common.dll INI_Reader (text + BINI) — Common.dll.c:146749–148523, Ini.cpp.
// Decorated exports match retail Common.dll (linked into freelancer.exe).
// Object layout is NOT retail-compatible (no MSVCP60 std::string). See docs/re/common.md (INI).


#include "Common/VectorOps.h"

#include "Common/StringCache.h"

#pragma pack(push, 1)
// Retail names from FileMap::read_ptr's mangling (BINI_Header/BINI_Block/BINI_Value); the
// sizes 0x0c/4/3 are the byte counts each read_ptr requests (.text:0626c017/0626c067/0626c0b7).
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

// One BINI parameter: a type byte and a 4-byte payload read according to it (the getters
// .text:0630ff40 / 063105b0 / 063107c0 / 063108f0 switch on Type 0..3).
enum BiniParamType : unsigned char
{
    BINI_PARAM_BYTE = 0,   // MOVZX of the payload's first byte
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
// copy of a memory buffer. Retail layout (ctor .text:06263040): +0x00 std::string FileName,
// +0x10 FileHandle (INVALID_HANDLE_VALUE when none), +0x14 m_MappingHandle, +0x18 View,
// +0x1c Size, +0x20 Cursor. There is no "heap view" flag: close() frees View whenever it is
// still set after the file branch, and the file branch only runs while FileHandle is valid.
struct COMMON_API FileMap
{
    FileMap();
    // .text:06263310: close() inlined, then the string dtor.
    ~FileMap();

    // .text:06262ac0 / .text:06262c00: copy (or assign) FileName, then copy the five
    // dwords +0x10..+0x20 verbatim. The OS handles are aliased, not duplicated.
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

// LineParser32 -- one text line plus a read position (retail size 0x408: Buffer[0x400],
// Length +0x400, Position +0x404). Every method is exported by retail (whole struct).
// Methods .text:06262e30..06263010 and 0630f170..0630f250.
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

// TextFile32 -- a FileMap read line by line. Retail size 0x28: the FileMap (0x24) and the
// line counter at +0x24. Its default ctor and dtor are FileMap's own bodies (ICF-folded
// .text:06263040 / 06263310), so the counter is NOT initialised by the ctor.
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
// Retail layout (ctor .text:0630f660), kept in the same member order here:
//   +0x0000 TextFile32 Text           the text-mode file and its line counter
//   +0x0028 char Header[0x400]        text [section] name
//   +0x0428 char ValueName[0x400]     text value name
//   +0x0828 char ValueParams[0x400]   text value parameters
//   +0x0c28 wchar m_ValueWide[0x400]    text get_value_wstring buffer
//   +0x1428 BINI half (BiniFile)     its own FileMap + header/string-table/block/
//                                     value-index/value/params + 0x100 join buffer
//   +0x1564 bool m_BiniFlag
class INIReader  // retail: INI_Reader
{
public:
    // Text snapshot is cursor+line+3x0x400 = 0xC08 (get_state .text:06310f6b). BINI writes
    // only the first 0x14 bytes: cursor, block-rel, word value index, value-rel, params-rel
    // (.text:06310f0e..06310f64); the rest of the caller's State is left as it was, the two
    // bytes after the word index included.
    // Retail size 0xc08.
    struct State
    {
        struct Text
        {
            int LineNum;                // +0x004
            char Header[0x400];         // +0x008
            char ValueName[0x400];      // +0x408
            char ValueParams[0x400];    // +0x808
        };
        // Offsets from the BINI view; a null pointer is saved as a negative offset.
        struct Bini
        {
            int BlockOffset;            // +0x004
            short ValueIndex;           // +0x008
            int ValueOffset;            // +0x00c
            int ParamsOffset;           // +0x010
        };

        unsigned int Cursor;            // +0x000, both modes
        union
        {
            Text TextReader;
            Bini BiniReader;
        };
    };

    COMMON_API INIReader();
    COMMON_API ~INIReader();

    // 0x062634f0 / 0x06263650: memberwise copy / assignment of every member in
    // declaration order -- both FileMaps included, so the copy aliases the source's open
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
    // Retail ?get_value_float@INI_Reader@@QAEMI@Z leaves the result unrounded in ST0 and
    // importers consume it as such (FSTP double, _ftol, FCOMP double), so the port returns double.
    COMMON_API double GetValueFloat(unsigned int index);  // retail: get_value_float
    COMMON_API char const* GetValueString(unsigned int index);  // retail: get_value_string
    COMMON_API char const* GetValueString();  // retail: get_value_string
    // Retail ?get_value_wstring@INI_Reader@@QAEPBGXZ (G = VC6 wchar_t).
    COMMON_API wchar_t const* GetValueWstring();  // retail: get_value_wstring
    COMMON_API char const* GetValuePtr();  // retail: get_value_ptr
    COMMON_API char const* GetIndexedValue(unsigned int index);  // retail: get_indexed_value
    COMMON_API bool GetBool(unsigned int index);  // retail: get_bool
    COMMON_API double ValueNum(unsigned int index);  // retail: value_num
    COMMON_API Vector GetVector();  // retail: get_vector

    COMMON_API void GetState(State& out) const;  // retail: get_state
    COMMON_API void SetState(State const& in);  // retail: set_state
    COMMON_API bool IsNumber(char const* candidate) const;  // retail: is_number
    // .text:062ed730: `RET 4` -- the retail build compiled the link logging out.
    COMMON_API void LogLink(char const* link) const;  // retail: log_link

private:
    static unsigned int const NAME_CHARS = 0x400;
    // Retail's join buffer is char[0x100] (+0x1464) and is filled with unbounded strcat:
    // a value whose joined parameters reach 0x100 chars overruns into m_BiniFlag and past the
    // object (undefined behaviour). Deviation: the port keeps the bytes in a larger buffer and
    // truncates only beyond it, so m_BiniFlag sits at +0x2464, not +0x1564. Every retail user of
    // INI_Reader (content, server, freelancer, flserver) is rebuilt against this header.
    static unsigned int const JOIN_CHARS = 0x1000;

    // The BINI half at +0x1428. Retail calls FUN_0630fbd0 and FUN_0630ff40 with this
    // sub-object as `this`; nothing about it is exported.
    struct BiniFile : public FileMap
    {
        BiniFile();

        bool Init();                                        // FUN_0630fbd0
        char const* FormatParam(unsigned int index);        // FUN_0630ff40
        void ReportMissingParam(unsigned int index) const;  // inlined in every getter
        BiniParam const* ParamAt(unsigned int index) const;
        char const* String(unsigned int offset) const;
        char const* JoinParams();                           // inlined join loop

        // INIReader's reading, header and save / restore functions step the block, value and
        // parameter cursors directly.
        friend class INIReader;

    private:
        BINI_Header const* m_FileHeader;  // +0x24
        char const* m_StringBase;         // +0x28
        BINI_Block const* m_Block;        // +0x2c
        short m_ValueIndex;               // +0x30 (MOVSX / INC word)
        BINI_Value const* m_Value;        // +0x34
        BiniParam const* m_Params;       // +0x38, Value->ParamCount entries
        char m_Joined[JOIN_CHARS];         // +0x3c (retail 0x100)
    };

    bool ReadTextHeader();   // FUN_0630f3d0
    bool ReadTextValue();    // LAB_0630f4e0
    bool ReadBiniHeader();   // read_header's BINI branch (.text:06310082-06310166)
    double ValueAsNumber(unsigned int index); // get_value_float's x87 result

    TextFile32 m_Text;
    char m_Header[NAME_CHARS];
    char m_ValueName[NAME_CHARS];
    char m_ValueParams[NAME_CHARS];
    wchar_t m_ValueWide[NAME_CHARS];
    BiniFile m_Bini;
    bool m_BiniFlag;
};
