// INI_Reader and its building blocks: the text and binary (BINI) ini file readers of Common.dll,
// the file mapping and line parser under them, and OrientedBox.
//
// The decorated exports match retail Common.dll (linked into freelancer.exe). The object layout is
// not retail-compatible (no MSVCP60 std::string). See docs/re/common.md (INI).
//
// Retail: Common.dll, Ini.cpp.

#pragma once

#include "common_exports.h"

#include "math3d.h"

#include <cmath>
#include <string>

// Common.dll INI_Reader (text + BINI) — Common.dll.c:146749–148523, Ini.cpp.
// Decorated exports match retail Common.dll (linked into freelancer.exe).
// Object layout is NOT retail-compatible (no MSVCP60 std::string). See docs/re/common.md (INI).


// 0x0628b030 -- the original's Vector(float, float, float) constructor (thiscall, RET 0xc,
// returns this). Not exported. A function here because Vector stays an aggregate
// (math3d.h).
inline void Vec3Assign(Vector* dst, float x, float y, float z)
{
    dst->x = x;
    dst->y = y;
    dst->z = z;
}

// FUN_062e25f0, __cdecl(Out, A, B): Out = A x B, returns Out. 3 call sites, all in
// BuildOrientationBasis.
// Precision (062e25f8-062e2627): each product pair and its FSUBP stay on the x87 stack and
// all three components are computed before the first FSTP float, so each component rounds
// once and Out may alias A or B.
inline Vector* VecCross3(Vector* out, Vector const* a, Vector const* b)
{
    double const x = (double)a->y * b->z - (double)a->z * b->y;
    double const y = (double)a->z * b->x - (double)a->x * b->z;
    double const z = (double)a->x * b->y - (double)a->y * b->x;
    out->x = (float)x;
    out->y = (float)y;
    out->z = (float)z;
    return out;
}

// FUN_062e1680, __cdecl(Out, Src), returns Out: Out = Src / |Src|, or zero when |Src| <=
// 0.01f (DAT_0639e6b8). 8 callers. Precision (.text:062e1680-062e1723): Src is copied to
// three float locals, (z*z + y*y) + x*x, FSQRT and the reciprocal (FDIVR 1.0f) stay on the
// x87 stack, the gate is `FCOM 0.01f; TEST AH,0x41; JNZ` (less, equal or unordered ->
// zero), and each component is `local * inv` FSTP'd to float.
inline Vector* VecNormalize3(Vector const* src, Vector* out)
{
    float x = src->x;
    float y = src->y;
    float z = src->z;
    double const len = std::sqrt(((double)z * z + (double)y * y) + (double)x * x);
    if (len > 0.01f)
    {
        double const inv = 1.0 / len;
        x = (float)(x * inv);
        y = (float)(y * inv);
        z = (float)(z * inv);
    }
    else
    {
        x = 0.0f;
        y = 0.0f;
        z = 0.0f;
    }
    out->x = x;
    out->y = y;
    out->z = z;
    return out;
}

// FUN_062e4f20, __cdecl(A, B): Euclidean distance between two points. 062e4f28-062e4f4e: the three
// FSUBs stay on the x87 stack, the sum is (dx*dx + dz*dz) + dy*dy, FSQRT, and the
// result is returned in ST0 UNROUNDED -- hence double. Callers: 0x062cf724
// (GuideBehavior, FSTP float at once) and 0x062e83ac (IUStateGraph, which FCOMs the
// unrounded value before storing it).
inline double Distance3(Vector const* a, Vector const* b)
{
    double const DX = (double)a->x - b->x;
    double const DY = (double)a->y - b->y;
    double const DZ = (double)a->z - b->z;
    return std::sqrt((DX * DX + DZ * DZ) + DY * DY);
}

// OrientedBox: the 15-float box (Center, the three axes as columns of the owning rotation,
// HalfExtent) RayOrientedBoxIntersect (FUN_062dfd80) takes and FUN_062e04c0 (OBBIntersect,
// file-local in src/Common/common_airaycast.cpp) tests pairwise.
struct OrientedBox
{
    Vector center;
    Vector axisX;
    Vector axisY;
    Vector axisZ;
    Vector halfExtent;
};

// FUN_062e1730, __cdecl(Out, A, B). Callers .text:062cd287 (FollowBehavior) and 062d7abd.
// Out = normalize(B) * (|A| * clamp(dot(normalize(A), normalize(B)), -1, 1)): A's length
// projected onto B's direction, as a vector along B. Retail name unknown.
// Precision (.text:062e1730-062e18ec): A is normalised with a
// double inverse (both lengths are sqrt((y*y + z*z) + x*x), gate `> 0.01f`, else zero); B's
// inverse is FSTP float, B.z * inv FSTP float, while B.x * inv and B.y * inv stay on the FPU;
// Dot = (A.y*b.y + b.z*A.z) + b.x*A.x on the FPU, clamped (above 1.0f -> 1.0f, below -1.0f ->
// -1.0f, NaN kept); Mag = sqrt((x*x + y*y) + z*z) of the original A FSTP float; Scale =
// float(Mag * Dot); Out = (b.x * Scale, b.y * Scale, float(b.z) * Scale), each FSTP float.
inline Vector* VecCosineProject3(Vector* out, Vector const* a, Vector const* b)
{
    Vector normA;
    VecNormalize3(a, &normA);

    float const bx = b->x;
    float const by = b->y;
    float const bz = b->z;
    double const lenB = std::sqrt(((double)by * by + (double)bz * bz) + (double)bx * bx);
    double dirBx = 0.0;
    double dirBy = 0.0;
    float dirBz = 0.0f;
    if (lenB > 0.01f)
    {
        float const invB = (float)(1.0 / lenB);
        dirBx = (double)invB * bx;
        dirBy = (double)by * invB;
        dirBz = (float)((double)bz * invB);
    }

    double dot = ((double)normA.y * dirBy + (double)dirBz * normA.z) + dirBx * normA.x;
    if (dot > 1.0)
        dot = 1.0;
    else if (dot < -1.0)
        dot = -1.0;

    float const magA =
        (float)std::sqrt(((double)a->x * a->x + (double)a->y * a->y) + (double)a->z * a->z);
    float const scale = (float)((double)magA * dot);
    out->x = (float)(dirBx * scale);
    out->y = (float)(dirBy * scale);
    out->z = (float)((double)dirBz * scale);
    return out;
}

// FUN_062e1e20, __cdecl(Basis, A, B): the angle between Basis's z column (Basis[0..2].z,
// `FLD [EAX+8]` / `[EAX+0x14]` / `[EAX+0x20]`) and normalize(A - B), as
// fabs(acos(clamp(dot, -1, 1))). Ghidra's rendering drops the two clamp stores. Constants
// DAT_06399404 = -1.0f, DAT_06399408 = 0.0f, DAT_0639a1d0 = 1.0f. Basis stays a raw
// 3-Vector array (no owning type confirmed). Caller: BuzzBehavior.
//
// Precision (.text:062e1e20-062e1f3e): the normalization is inlined, not VecNormalize3:
// D = A - B (each FSTP float); Len =
// sqrt((D.z*D.z + D.x*D.x) + D.y*D.y) unrounded; above 0.01f (TEST AH,0x41 + JNZ) Inv =
// (float)(1.0 / Len) and N = Inv * D stays on the x87 stack, else N = 0. Dot =
// (float)((N.z*Basis[2].z + N.y*Basis[1].z) + N.x*Basis[0].z) (the FXCH chain at
// 062e1ec6-062e1ee5); > 1.0f -> 1.0f, else < -1.0f (TEST AH,0x5 + JP keeps >=) -> -1.0f;
// returns FABS(_CIacos(Dot)) in ST0, i.e. a double the callers FCOMP unrounded.
inline double AngleToBasisZColumn3(Matrix const* basis, Vector const* a, Vector const* b)
{
    float const dx = a->x - b->x;
    float const dy = a->y - b->y;
    float const dz = a->z - b->z;
    double const len = std::sqrt(((double)dz * dz + (double)dx * dx) + (double)dy * dy);
    double nx = 0.0;
    double ny = 0.0;
    double nz = 0.0;
    if (len > (double)0.01f)
    {
        float const inv = (float)(1.0 / len);
        nx = (double)inv * dx;
        ny = (double)dy * inv;
        nz = (double)dz * inv;
    }

    float dot = (float)((nz * basis->e[2][2] + ny * basis->e[1][2]) + nx * basis->e[0][2]);
    if (dot > 1.0f)
        dot = 1.0f;
    else if (dot < -1.0f)
        dot = -1.0f;

    return std::fabs(std::acos((double)dot));
}

COMMON_API char const* __cdecl StringIndex(char const* text, unsigned int index);
COMMON_API double __cdecl ParseNumber(char const* text);
// 0x06333ca0. Returns a pointer into Common's static StringCache pool: never null,
// never freed or moved (null / "" -> the shared empty string; bTemporary == false interns
// case-insensitively, so equal names share one pointer).
COMMON_API char* __cdecl StringAlloc(char const* text, bool temporary);
// Port-only; the original has no such function. Names the client (RemoteClient's connection
// id, 1..128; 0 = none) whose packet the calling thread is handling, so that the one line the
// port adds to StringAlloc's overflow error, the first time the pool is full, says how many
// bytes the game's own data and each client put into the pool.
COMMON_API void __cdecl StringCacheSetSource(unsigned int clientID);

// 0x0631bee0, ?ValueNum@@YANPBDI@Z. Field Index of a comma-separated value,
// run through the CRT atof -- NOT through ParseNumber, so no 0x / base-N / char-literal
// handling here.
COMMON_API double __cdecl ValueNum(char const* text, unsigned int index);

// 0x06333c70, ?StringShutdown@@YAXXZ. Retail tears down the StringCache pool.
COMMON_API void __cdecl StringShutdown();

// Retail ILoadingScreen (PAVILoadingScreen). Slot 0 = thiscall, no extra args
// (.text:06311430 JMP [vtable+0]). Both retail implementers have exactly two slots
// (FLServer.exe vtable .rdata:0041d030, Freelancer.exe .rdata:005e448c), so slot 1 belongs to
// the interface. Its name is unrecoverable: no symbol names it and no retail module calls it
// through the vtable (Common's only reader of the registered pointer, DAT_063fd2a4, is the
// slot-0 call; Freelancer.exe runs the same body non-virtually as FUN_00579290).
class ILoadingScreen
{
public:
    virtual void Refresh() = 0;
    virtual void Start() = 0;   // +0x04
};

COMMON_API void __cdecl RegisterLoadingScreen(ILoadingScreen* screen);
COMMON_API void __cdecl RefreshLoadingProgress();

#pragma pack(push, 1)
// Retail names from FileMap::read_ptr's mangling (BINI_Header/BINI_Block/BINI_Value); the
// sizes 0x0c/4/3 are the byte counts each read_ptr requests (.text:0626c017/0626c067/0626c0b7).
struct BINI_Header
{
    unsigned int magic;
    unsigned int version;
    unsigned int stringTableOffset;
};

struct BINI_Block
{
    unsigned short nameOffset;
    unsigned short valueCount;
};

struct BINI_Value
{
    unsigned short nameOffset;
    unsigned char paramCount;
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
    BiniParamType type;
    union
    {
        unsigned char byte;
        int intValue;
        float floatValue;
        unsigned int stringOffset;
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

    unsigned int m_LineNum;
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
    struct State
    {
        struct Text
        {
            int lineNum;                // +0x004
            char header[0x400];         // +0x008
            char valueName[0x400];      // +0x408
            char valueParams[0x400];    // +0x808
        };
        // Offsets from the BINI view; a null pointer is saved as a negative offset.
        struct Bini
        {
            int blockOffset;            // +0x004
            short valueIndex;           // +0x008
            int valueOffset;            // +0x00c
            int paramsOffset;           // +0x010
        };

        unsigned int cursor;            // +0x000, both modes
        union
        {
            Text text;
            Bini bini;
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

        BINI_Header const* m_FileHeader;  // +0x24
        char const* m_StringBase;         // +0x28
        BINI_Block const* m_Block;        // +0x2c
        short m_ValueIndex;               // +0x30 (MOVSX / INC word)
        BINI_Value const* m_Value;        // +0x34
        BiniParam const* m_Params;       // +0x38, Value->paramCount entries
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
