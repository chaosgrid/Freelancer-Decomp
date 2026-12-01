// The petal interface database: records of mesh and extra names per nickname for the room,
// ship, solar, asteroid, equipment, cart and prop categories, read from the petal INI.
//
// PetalInterfaceDatabase is declared in common_petaldb.h; the one database instance is here.
//
// Retail: Common.dll, Common\PetalDB.cpp.

#include "common_petaldb.h"

#include "common_ini.h"
#include "common_misc.h" // GetFileSysPath
#include "DALib.h"
#include "Core/common_dacom_stricmp.h"

#include <algorithm>
#include <cstdlib>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <utility>

extern "C"
{
    __declspec(dllimport) extern void(__cdecl* FDUMP)(int flags, const char* fmt, ...);
}

namespace
{
    const char kPetalSource[] = "E:\\FL\\Scratch\\Source\\Common\\PetalDB.cpp";

    const unsigned kPetalNameChars = 0x400;
    const int kMaxPetalExtras = 0x10;
    // load_from_ini's GetFileSysPath destination is 0x400 bytes (the frame slot size), not
    // MAX_PATH.
    const unsigned kPetalPathChars = 0x400;

    PetalInterfaceDatabase GPetalDb;

    // Deviation: load_from_ini's value copies are unbounded inline strcpy loops into 0x400-byte
    // heap buffers in retail; the port keeps the copy inside the buffer. The source is never
    // null: get_value_string(int) returns "" for a missing parameter.
    void CopyZ(char* Dest, unsigned DestChars, char const* Src)
    {
        unsigned Index = 0;
        for (; Index + 1 < DestChars && Src[Index] != '\0'; ++Index)
            Dest[Index] = Src[Index];
        Dest[Index] = '\0';
    }

    // DACOM stricmp.
    int ObjectTableCategory(char const* ValueName)
    {
        if (CallDacomStricmp(ValueName, "room") == 0)
            return PetalCategoryRoom;
        if (CallDacomStricmp(ValueName, "cart") == 0)
            return PetalCategoryEquipmentCart;
        if (CallDacomStricmp(ValueName, "prop") == 0)
            return PetalCategoryProp;
        return -1;
    }
}

PetalInterfaceDatabase::PetalInterfaceDatabase()
{
}

PetalInterfaceDatabase::~PetalInterfaceDatabase()
{
    destroy();
}

void PetalInterfaceDatabase::destroy()
{
    unsigned Category = 0;
    for (; Category < PetalCategoryCount; ++Category)
        Categories[Category].clear();
}

int __cdecl PetalInterfaceDatabase::get_category(char const* Name)
{
    if (Name == nullptr || Name[0] == '\0')
        return -1;
    if (std::strcmp(Name, "Room") == 0)
        return PetalCategoryRoom;
    if (std::strcmp(Name, "Spaceship") == 0)
        return PetalCategorySpaceship;
    if (std::strcmp(Name, "Solar") == 0)
        return PetalCategorySolar;
    if (std::strcmp(Name, "Asteroid") == 0)
        return PetalCategoryAsteroid;
    if (std::strcmp(Name, "Equipment") == 0)
        return PetalCategoryEquipment;
    if (std::strcmp(Name, "Equipment Cart") == 0)
        return PetalCategoryEquipmentCart;
    if (std::strcmp(Name, "Prop") == 0)
        return PetalCategoryProp;

    FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: Unknown Petal category name %s\n", kPetalSource, 0xbb,
          Name);
    return -1;
}

// FUN_0631c870. The nickname text is dropped (only its id kept); extras are StringAlloc'd with
// the temporary flag. The first record under a nickname stays. Category is used as an index
// with no range test.
void PetalInterfaceDatabase::add_record(int Category, char const* Nickname, char const* Mesh,
                                        char** ExtraNames, int ExtraCount)
{
    petal_record Record;
    Record.NicknameId = CreateID(Nickname);
    Record.Mesh.assign(Mesh, strlen(Mesh));

    int ExtraIndex = 0;
    for (ExtraIndex = 0; ExtraIndex < ExtraCount; ++ExtraIndex)
        Record.Extras.push_back(StringAlloc(ExtraNames[ExtraIndex], true));

    Categories[Category].insert(
        std::pair<unsigned const, petal_record>(Record.NicknameId, Record));
}

// FUN_0631cb40; no range test of Category.
PetalInterfaceDatabase::petal_record const* PetalInterfaceDatabase::find_record(
    int Category, unsigned long NicknameId) const
{
    std::map<unsigned, petal_record>::const_iterator It =
        Categories[Category].find(NicknameId);
    if (It == Categories[Category].end())
        return nullptr;
    return &It->second;
}

void PetalInterfaceDatabase::load_from_ini(char const* RelPath)
{
    // FUN_0631c210. Retail heap-allocates the 18 scratch buffers with operator new(0x400); the
    // port keeps the same sizes on the stack.
    char FullPath[kPetalPathChars];
    GetFileSysPath(FullPath, RelPath, DALib::g_Data);

    INI_Reader Reader;
    if (!Reader.open(FullPath, false))
    {
        FDUMP(kFdumpError, "%s(%d) : *** ERROR: Cannot open petal database file %s\n", kPetalSource,
              0x86, FullPath);
        return;
    }

    while (Reader.read_header())
    {
        if (!Reader.is_header("ObjectTable"))
            continue;
        if (!Reader.read_value())
            continue;

        do
        {
            char const* ValueName = Reader.get_name_ptr();
            int Category = ObjectTableCategory(ValueName);
            if (Category < 0)
            {
                FDUMP(kFdumpError, "%s(%d) : *** ERROR: Invalid category '%s' in petal database file %s\n",
                      kPetalSource, 0x59, ValueName, FullPath);
            }

            if (Reader.is_value_empty(0) || Reader.is_value_empty(1))
            {
                FDUMP(kFdumpError,
                      "%s(%d) : *** ERROR: Invalid PetalDB entry %s in .ini file %s, cannot find nickname and mesh\n",
                      kPetalSource, 0x61, Reader.get_value_string(), FullPath);
            }

            char NicknameBuf[kPetalNameChars];
            char MeshBuf[kPetalNameChars];
            char ExtraBufs[kMaxPetalExtras][kPetalNameChars];
            char* ExtraPtrs[kMaxPetalExtras];

            CopyZ(NicknameBuf, kPetalNameChars, Reader.get_value_string(0));
            CopyZ(MeshBuf, kPetalNameChars, Reader.get_value_string(1));

            // Deviation: retail has no upper bound on the extras even though only 16 buffers
            // exist (more than 16 writes through garbage pointers); the port stops at 16.
            int ExtraCount = 0;
            unsigned ParamIndex = 2;
            while (!Reader.is_value_empty(ParamIndex) && ExtraCount < kMaxPetalExtras)
            {
                CopyZ(ExtraBufs[ExtraCount], kPetalNameChars, Reader.get_value_string(ParamIndex));
                ExtraPtrs[ExtraCount] = ExtraBufs[ExtraCount];
                ExtraCount += 1;
                ParamIndex += 1;
            }

            // An unrecognised value name still parses its strings, it just never reaches
            // add_record.
            if (Category != -1)
                add_record(Category, NicknameBuf, MeshBuf, ExtraPtrs, ExtraCount);
        } while (Reader.read_value());
    }

    // Retail closes the reader explicitly here; the failed-open path does not.
    Reader.close();
}

void __cdecl PetalDB_load(char const* RelPath)
{
    GPetalDb.load_from_ini(RelPath);
}

void __cdecl PetalDB_destroy()
{
    GPetalDb.destroy();
}

PetalInterfaceDatabase const* __cdecl PetalDB_get()
{
    return &GPetalDb;
}
