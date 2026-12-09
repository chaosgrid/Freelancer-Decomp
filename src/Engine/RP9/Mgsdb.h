// Declarations of the hardware-quirk database: the scanner and matcher for the configuration
// database that tunes the renderer to an adapter, driver, OS and machine (flconfigdatabase.txt).
//
// The adapter identifier and caps keep their D3D8 shape (Rp9D3d8Types.h), so the database sees
// the same fields as in retail. MgsdbDatabase is the 0x584-byte match object.
//
// Retail: rp8.dll, the MGSDB code.

#pragma once

#include "Rp9D3d8Types.h"

#include <map>
#include <string>
#include <vector>

class MgsdbDatabase;

// One 0x20-byte record of a record set: name string +0x00, value string +0x10.
struct MgsdbRecord
{
    std::string Name;
    std::string Value;
};

// FUN_06d22810 (operator new(0x14)): a vector of records (+0x4..+0xC) and its owner (+0x10).
// The database's live set sits at object+0x18; every "propertyset" definition gets its own.
struct MgsdbRecordSet
{
    explicit MgsdbRecordSet(MgsdbDatabase* inOwner);

    // Overwrite the value of the record whose name _stricmp-matches, else append.
    void Insert(const char* name, const char* value);
    // Strncpy the value of the record whose name _stricmp-matches into Out.
    bool Find(const char* name, char* out, size_t outSize) const;

    std::vector<MgsdbRecord> Records;
    MgsdbDatabase* Owner;
};

// FUN_06d23e0a ("if <key> <op> <value>"): the kind of the key on the left, the comparison
// operator and, for the "os" key, the value (its keywords win95 .. winxp).
enum MgsdbIfKind
{
    MGSDB_KIND_NUMBER = 0, // cpuspeed, ram, videoram, subsysid, revision and the caps keys
    MGSDB_KIND_GUID = 1,   // "guid"
    MGSDB_KIND_DRIVER = 2, // "driver" (A.B.C.D)
    MGSDB_KIND_OS = 3      // "os"
};

enum MgsdbIfOp
{
    MGSDB_OP_EQ = 0,  // == =
    MGSDB_OP_NE = 1,  // != <>
    MGSDB_OP_GT = 2,  // >
    MGSDB_OP_LT = 3,  // <
    MGSDB_OP_GE = 4,  // >= =>
    MGSDB_OP_LE = 5,  // <= =<
    MGSDB_OP_AND = 6  // & (bit test)
};

enum MgsdbOs
{
    MGSDB_OS_WIN95 = 0,
    MGSDB_OS_WIN98 = 1,
    MGSDB_OS_WIN98_SE = 2,
    MGSDB_OS_WIN_ME = 3,
    MGSDB_OS_WIN2K = 4,
    MGSDB_OS_WIN_XP = 5
};

// The 0x584-byte match object (vtable 06d5eaf4). Field offsets are the retail ones.
class MgsdbDatabase
{
public:
    // FUN_06d27d63: operator new(0x584) + FUN_06d25e9a.
    static MgsdbDatabase* Create();

    MgsdbDatabase();  // FUN_06d25e9a
    ~MgsdbDatabase();

    bool Load(const char* path, const Rp9Identifier8* ident, const Rp9Caps8* caps,
              unsigned long ram, unsigned long videoRam, unsigned long cpuSpeed);
    // Destroy + operator delete.
    void Destroy();
    MgsdbRecordSet* GetRecords();
    // The record set of a propertyset definition, or null.
    MgsdbRecordSet* FindPropertySet(const char* name);
    // Slot 7, FUN_06d28010: +0x30 (written by the device match of FUN_06d26b14).
    const char* GetDeviceName() const;
    // Slot 8, FUN_06d28050: +0x40 (written by the vendor match of FUN_06d26b14).
    const char* GetVendorName() const;
    bool HasError() const;
    const char* GetError() const;

private:
    // Scanner primitives.
    void SkipLine();
    void SkipWhite();
    void SetError(const char* message);
    int ReadHexDigit();
    unsigned long ReadNumber();
    const char* ReadQuoted();
    const char* ReadFlag(MgsdbRecordSet* target);
    unsigned long ReadGUIDWord();
    unsigned long ReadGUIDWordSwapped();
    bool Match(const char* keyword) const;
    const char* EvaluateIf();
    // The parts of EvaluateIf, which retail has in one function.
    bool ReadIfKey(unsigned long* current, int* kind);
    bool ReadIfOperator(unsigned long* op);
    const char* CompareGuid(unsigned long op);
    const char* CompareDriverVersion(unsigned long op);
    const char* CompareIfValue(unsigned long current, int kind, unsigned long op);

    // Passes of Load.
    bool ReadPropertySets();
    bool ReadLeadingApplyToAll();
    bool ReadVendorDevice();
    bool ReadTrailingApplyToAll();
    bool ReadBlock(MgsdbRecordSet* target);

    char* m_Buffer;
    const char* m_Cursor;
    const char* m_End;
    const char* m_LineStart;
    unsigned long m_Line;
    MgsdbRecordSet* m_Records;
    bool m_ErrorFlag;
    std::string m_Error;
    std::string m_DeviceName;
    std::string m_VendorName;
    unsigned long m_CPUSpeed;
    unsigned long m_Ram;
    unsigned long m_VideoRam;
    Rp9Identifier8 m_Ident;         // +0x5C (D3DADAPTER_IDENTIFIER8 shape)
    Rp9Caps8 m_Caps;                // +0x488 (D3DCAPS8 shape)
    // +0x55C: propertyset name -> its record set (owned; deleted by the destructor).
    std::map<std::string, MgsdbRecordSet*> m_PropertySets;
    // +0x570: OverallGraphicDetail value -> the record set that set it (not owned).
    std::map<std::string, MgsdbRecordSet*> m_DetailSets;
};

// FUN_06d27cd7 (cdecl): every record of Source is inserted into Target (FUN_06d22851).
void MgsdbReplay(MgsdbRecordSet* target, const MgsdbRecordSet* source);
