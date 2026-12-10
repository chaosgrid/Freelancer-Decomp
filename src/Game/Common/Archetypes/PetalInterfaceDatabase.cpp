// The petal interface database: records of mesh and extra names per nickname for the room,
// ship, solar, asteroid, equipment, cart and prop categories, read from the petal INI.
//
// PetalInterfaceDatabase is declared in PetalInterfaceDatabase.h; the one database instance is here.
//
// Retail: Common.dll, Common\PetalDB.cpp.

#include "Common/PetalInterfaceDatabase.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DALib/DALib.h"
#include "DACOM/CallDacomStricmp.h"

#include <algorithm>
#include <cstdlib>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <utility>

extern "C"
{
    __declspec(dllimport) extern void(__cdecl* g_Fdump)(int flags, const char* fmt, ...);
}

// Helpers local to this file.
namespace
{
    const char g_PetalSource[] = "E:\\FL\\Scratch\\Source\\Common\\PetalDB.cpp";

    const unsigned PETAL_NAME_CHARS = 0x400;
    const int MAX_PETAL_EXTRAS = 0x10;
    // LoadFromINI's GetFileSysPath destination is 0x400 bytes, not MAX_PATH.
    const unsigned PETAL_PATH_CHARS = 0x400;

    PetalInterfaceDatabase g_PetalDB;

    // The original copies LoadFromINI's values with unbounded strcpy loops into 0x400-byte
    // heap buffers; here the copy stays inside the buffer. The source is never null:
    // GetValueString(int) returns "" for a missing parameter.
    void CopyZ(char* dest, unsigned destChars, char const* src)
    {
        unsigned index = 0;
        for (; index + 1 < destChars && src[index] != '\0'; ++index)
            dest[index] = src[index];
        dest[index] = '\0';
    }

    // DACOM stricmp.
    int ObjectTableCategory(char const* valueName)
    {
        if (CallDacomStricmp(valueName, "room") == 0)
            return PETAL_CATEGORY_ROOM;
        if (CallDacomStricmp(valueName, "cart") == 0)
            return PETAL_CATEGORY_EQUIPMENT_CART;
        if (CallDacomStricmp(valueName, "prop") == 0)
            return PETAL_CATEGORY_PROP;
        return -1;
    }
} // namespace

PetalInterfaceDatabase::PetalInterfaceDatabase()
{
}

// Retail: 0x0631c040
PetalInterfaceDatabase::~PetalInterfaceDatabase()
{
    Destroy();
}

// Retail: 0x0631c150
void PetalInterfaceDatabase::Destroy()
{
    unsigned category = 0;
    for (; category < PETAL_CATEGORY_COUNT; ++category)
        m_Categories[category].clear();
}

// Retail: 0x0631c750
int __cdecl PetalInterfaceDatabase::GetCategory(char const* name)
{
    if (name == nullptr || name[0] == '\0')
        return -1;
    if (std::strcmp(name, "Room") == 0)
        return PETAL_CATEGORY_ROOM;
    if (std::strcmp(name, "Spaceship") == 0)
        return PETAL_CATEGORY_SPACESHIP;
    if (std::strcmp(name, "Solar") == 0)
        return PETAL_CATEGORY_SOLAR;
    if (std::strcmp(name, "Asteroid") == 0)
        return PETAL_CATEGORY_ASTEROID;
    if (std::strcmp(name, "Equipment") == 0)
        return PETAL_CATEGORY_EQUIPMENT;
    if (std::strcmp(name, "Equipment Cart") == 0)
        return PETAL_CATEGORY_EQUIPMENT_CART;
    if (std::strcmp(name, "Prop") == 0)
        return PETAL_CATEGORY_PROP;

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Unknown Petal category name %s\n", g_PetalSource, 0xbb,
          name);
    return -1;
}

// The nickname text is dropped (only its id kept); extras are StringAlloc'd with
// the temporary flag. The first record under a nickname stays. Category is used as an index
// with no range test.
// Retail: 0x0631c870
void PetalInterfaceDatabase::AddRecord(int category, char const* nickname, char const* mesh,
                                        char** extraNames, int extraCount)
{
    PetalRecord record;
    record.NicknameID = CreateID(nickname);
    record.Mesh.assign(mesh, strlen(mesh));

    int extraIndex = 0;
    for (extraIndex = 0; extraIndex < extraCount; ++extraIndex)
        record.Extras.push_back(StringAlloc(extraNames[extraIndex], true));

    m_Categories[category].insert(
        std::pair<unsigned const, PetalRecord>(record.NicknameID, record));
}

// No range test of Category.
// Retail: 0x0631cb40
PetalInterfaceDatabase::PetalRecord const* PetalInterfaceDatabase::FindRecord(
    int category, unsigned long nicknameID) const
{
    std::map<unsigned, PetalRecord>::const_iterator it =
        m_Categories[category].find(nicknameID);
    if (it == m_Categories[category].end())
        return nullptr;
    return &it->second;
}

// Retail: 0x0631c210
void PetalInterfaceDatabase::LoadFromINI(char const* relPath)
{
    // The original heap-allocates the 18 scratch buffers at 0x400 bytes each; here they sit on
    // the stack with the same sizes.
    char fullPath[PETAL_PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

    INIReader reader;
    if (!reader.Open(fullPath, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot open petal database file %s\n", g_PetalSource,
              0x86, fullPath);
        return;
    }

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("ObjectTable"))
            continue;
        if (!reader.ReadValue())
            continue;

        do
        {
            char const* valueName = reader.GetNamePtr();
            int category = ObjectTableCategory(valueName);
            if (category < 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid category '%s' in petal database file %s\n",
                      g_PetalSource, 0x59, valueName, fullPath);
            }

            if (reader.IsValueEmpty(0) || reader.IsValueEmpty(1))
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: Invalid PetalDB entry %s in .ini file %s, cannot find nickname and mesh\n",
                      g_PetalSource, 0x61, reader.GetValueString(), fullPath);
            }

            char nicknameBuf[PETAL_NAME_CHARS];
            char meshBuf[PETAL_NAME_CHARS];
            char extraBufs[MAX_PETAL_EXTRAS][PETAL_NAME_CHARS];
            char* extraPtrs[MAX_PETAL_EXTRAS];

            CopyZ(nicknameBuf, PETAL_NAME_CHARS, reader.GetValueString(0));
            CopyZ(meshBuf, PETAL_NAME_CHARS, reader.GetValueString(1));

            // The original has no upper bound on the extras even though only 16 buffers exist
            // (more than 16 write through garbage pointers); here the loop stops at 16.
            int extraCount = 0;
            unsigned paramIndex = 2;
            while (!reader.IsValueEmpty(paramIndex) && extraCount < MAX_PETAL_EXTRAS)
            {
                CopyZ(extraBufs[extraCount], PETAL_NAME_CHARS, reader.GetValueString(paramIndex));
                extraPtrs[extraCount] = extraBufs[extraCount];
                extraCount += 1;
                paramIndex += 1;
            }

            // An unrecognised value name still parses its strings, it just never reaches
            // AddRecord.
            if (category != -1)
                AddRecord(category, nicknameBuf, meshBuf, extraPtrs, extraCount);
        } while (reader.ReadValue());
    }

    // The reader is closed explicitly here, as in the original; the failed-open path does not
    // close it.
    reader.Close();
}

void __cdecl PetalDBLoad(char const* relPath)
{
    g_PetalDB.LoadFromINI(relPath);
}

void __cdecl PetalDBDestroy()
{
    g_PetalDB.Destroy();
}

PetalInterfaceDatabase const* __cdecl PetalDBGet()
{
    return &g_PetalDB;
}
