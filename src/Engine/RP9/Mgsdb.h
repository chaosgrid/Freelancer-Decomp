// Declarations of the hardware-quirk database: the scanner and matcher for the configuration
// database that tunes the renderer to an adapter, driver, OS and machine (flconfigdatabase.txt).
//
// The adapter identifier and caps keep their D3D8 shape (Rp9D3d8Types.h), so the database sees
// the same fields as in retail. MgsdbDatabase is the match object.
//
// Retail: rp8.dll, the MGSDB code.

#pragma once

#include "Rp9D3d8Types.h"

#include <map>
#include <string>
#include <vector>

class MgsdbDatabase;

// One record of a record set: a name and its value.
struct MgsdbRecord
{
    std::string Name;
    std::string Value;
};

// A vector of records and its owner. The database's live set is m_Records; every
// "propertyset" definition gets its own.
struct MgsdbRecordSet
{
    explicit MgsdbRecordSet(MgsdbDatabase* inOwner);

    // Overwrite the value of the record whose name _stricmp-matches, else append.
    void Insert(const char* name, const char* value);
    // Strncpy the value of the record whose name _stricmp-matches into out.
    bool Find(const char* name, char* out, size_t outSize) const;

    std::vector<MgsdbRecord> Records;
    MgsdbDatabase* Owner;
};

// EvaluateIf ("if <key> <op> <value>"): the kind of the key on the left, the comparison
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

// The match object: loads the database text and collects the records that apply to this
// machine.
class MgsdbDatabase
{
public:
    // A new database, or null when the allocation fails.
    static MgsdbDatabase* Create();

    MgsdbDatabase();
    ~MgsdbDatabase();

    bool Load(const char* path, const Rp9Identifier8* ident, const Rp9Caps8* caps,
              unsigned long ram, unsigned long videoRam, unsigned long cpuSpeed);
    // Destroy + operator delete.
    void Destroy();
    MgsdbRecordSet* GetRecords();
    // The record set of a propertyset definition, or null.
    MgsdbRecordSet* FindPropertySet(const char* name);
    // m_DeviceName, written by the device match of ReadVendorDevice.
    const char* GetDeviceName() const;
    // m_VendorName, written by the vendor match of ReadVendorDevice.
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
    Rp9Identifier8 m_Ident;         // D3DADAPTER_IDENTIFIER8 shape
    Rp9Caps8 m_Caps;                // D3DCAPS8 shape
    // propertyset name -> its record set (owned; deleted by the destructor).
    std::map<std::string, MgsdbRecordSet*> m_PropertySets;
    // OverallGraphicDetail value -> the record set that set it (not owned).
    std::map<std::string, MgsdbRecordSet*> m_DetailSets;
};

// Every record of source is inserted into target.
void MgsdbReplay(MgsdbRecordSet* target, const MgsdbRecordSet* source);
