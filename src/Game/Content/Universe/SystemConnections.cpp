// Building, loading and writing of the shortest-path tables, and the readers over them. See
// SystemConnections.h for the table layout.
//
// Retail: Content.dll.

#include "SystemConnections.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/GateLocks.h"
#include "Core/StaticIDs.h"
#include "SystemInfo.h"
#include "Server/Pub.h"
#include "Common/FixedString.h"
#include "ReadFile/ReadFile.h"

#include <cstdio>
#include <stdlib.h>
#include <vector>

// The three path tables, filled by LoadSystemPathTables or BuildSystemPathTables.
SystemPathTable g_SystemPathsAll;
SystemPathTable g_SystemPathsGate;
SystemPathTable g_SystemPathsHole;

// Helpers local to this file.
namespace
{
// The table of a connection type; any other type has no table.
SystemPathTable* GetSystemPathTable(int type)
{
    switch (type)
    {
    case CONN_TYPE_ALL: return &g_SystemPathsAll;
    case CONN_TYPE_JUMP_GATE: return &g_SystemPathsGate;
    case CONN_TYPE_JUMP_HOLE: return &g_SystemPathsHole;
    default: return nullptr;
    }
}

// Empties an enumerator before use (the struct has no constructor).
void ResetConnectionEnumerator(pub::System::ConnectionEnumerator& enumerator)
{
    for (unsigned int index = 0; index < pub::System::ConnectionEnumerator::CAPACITY; ++index)
    {
        enumerator.Object[index].Clear();
    }
    enumerator.Count = 0;
}

// Set by the first BuildSystemPathTables and never cleared.
bool g_SystemPathTablesBuilt = false;

// The player CollectOpenConnectionSystems asks IsContentGateLocked about.
unsigned int const ANY_PLAYER_ID = 0;

// One search of BuildSystemPathTables for one source system and connection type. The only
// difference between the types: the CONN_TYPE_ALL pass tests that the SOURCE system has a
// CSystemInfo and on a miss keeps the path queued (unreachable, the sources come from
// g_SystemInfos), the other two test the path's LAST system and drop the path on a miss.
void BuildSystemPathsFrom(unsigned int sourceSystemID, int type, SystemPathTable* table)
{
    std::list<std::list<unsigned int>> queue;
    std::list<unsigned int> neighbours;
    CollectOpenConnectionSystems(sourceSystemID, &neighbours, (ConnectionType)type);
    for (std::list<unsigned int>::iterator it = neighbours.begin(); it != neighbours.end(); ++it)
    {
        std::list<unsigned int> path;
        path.push_back(sourceSystemID);
        path.push_back(*it);
        queue.push_back(path);
    }

    while (!queue.empty())
    {
        // The first of the shortest queued paths.
        std::list<unsigned int> path;
        CopyShortestPath(&queue, &path);
        unsigned int const lastSystemID = path.back();

        unsigned int const checkedSystemID = (type == CONN_TYPE_ALL) ? sourceSystemID : lastSystemID;
        if (FindSystemInfo(&checkedSystemID) == nullptr)
        {
            if (type != CONN_TYPE_ALL)
                queue.remove(path);
            continue;
        }

        // table[source] exists, and holds source -> {source}; both are unique inserts. The
        // empty map is a local that lives to the end of the iteration.
        SystemPathsFrom emptyPaths;
        table->insert(SystemPathTable::value_type(sourceSystemID, emptyPaths));
        SystemPathTable::iterator from = table->find(sourceSystemID);
        if (from != table->end())
        {
            std::list<unsigned int> self;
            self.push_back(sourceSystemID);
            from->second.insert(SystemPathsFrom::value_type(sourceSystemID, self));
        }

        // Every queued copy of this path is dropped.
        queue.remove(path);

        // A known path of the same length or shorter wins.
        int const knownLength = GetSystemPathLength(sourceSystemID, lastSystemID, type);
        if (knownLength >= 0 && knownLength <= (int)path.size())
            continue;

        // The extension list is built before the record step.
        std::list<unsigned int> next;

        // Record the path (insert, or assign over the known one).
        from = table->find(sourceSystemID);
        if (from != table->end())
        {
            SystemPathsFrom::iterator to = from->second.find(lastSystemID);
            if (to == from->second.end())
            {
                // As in the original, {lastSystemID, path} goes into a throw-away map first,
                // then into the inner map.
                SystemPathsFrom scratch;
                scratch.insert(SystemPathsFrom::value_type(lastSystemID, path));
                from->second.insert(SystemPathsFrom::value_type(lastSystemID, path));
            }
            else
            {
                to->second = path;
            }
        }

        // Every open connection of the last system extends the path.
        CollectOpenConnectionSystems(lastSystemID, &next, (ConnectionType)type);
        for (std::list<unsigned int>::iterator it = next.begin(); it != next.end(); ++it)
        {
            std::list<unsigned int> longer(path);
            longer.push_back(*it);
            queue.push_back(longer);
        }
    }
}

// One file of WriteSystemPathTables. The original prints the head node's value for a system
// without a universe.ini nickname; the find() == end() dereference here is equally undefined
// (every path system comes from universe.ini). writePathSystems false drops the ", %s" path
// systems: the second file's stream mix-up (see WriteSystemPathTables).
void WriteSystemPathFile(FILE* file, bool writePathSystems, SystemPathTable const& table,
                         std::map<unsigned int, FixedString<0x10>> const& names)
{
    for (SystemPathTable::const_iterator from = table.begin(); from != table.end(); ++from)
    {
        fprintf(file, "[SystemConnections]\n\n");
        for (SystemPathsFrom::const_iterator to = from->second.begin(); to != from->second.end(); ++to)
        {
            fprintf(file, "Path = %s, %s", names.find(from->first)->second.Data,
                    names.find(to->first)->second.Data);
            if (writePathSystems)
            {
                for (std::list<unsigned int>::const_iterator it = to->second.begin();
                     it != to->second.end(); ++it)
                    fprintf(file, ", %s", names.find(*it)->second.Data);
            }
            fprintf(file, "\n");
        }
        fprintf(file, "\n");
    }
}
} // namespace

// Retail: 0x06f29b20
int GetSystemPathLength(unsigned int fromSystemID, unsigned int toSystemID, int type)
{
    SystemPathTable* table = GetSystemPathTable(type);
    if (table == nullptr)
    {
        return -1;
    }
    SystemPathTable::iterator outer = table->find(fromSystemID);
    if (outer == table->end())
    {
        return -1;
    }
    SystemPathsFrom::iterator inner = outer->second.find(toSystemID);
    if (inner == outer->second.end())
    {
        return -1;
    }
    return (int)inner->second.size();
}

// Retail: 0x06f29c10
unsigned int GetNextHopConnectionObject(unsigned int fromSystemID, unsigned int toSystemID, int type)
{
    std::list<unsigned int> path = GetSystemPath(fromSystemID, toSystemID, type);

    unsigned int nextSystemID = 0;
    if (path.size() != 0)
    {
        std::list<unsigned int>::iterator second = path.begin();
        ++second;
        if (second != path.end())
        {
            nextSystemID = *second;
        }
    }

    unsigned int result = 0;
    unsigned int systemID = fromSystemID;
    if ((systemID & ID_VALUE_MASK) == 0 || (nextSystemID & ID_VALUE_MASK) == 0)
        return result;

    pub::System::ConnectionEnumerator enumerator;
    ResetConnectionEnumerator(enumerator);
    if (pub::System::EnumerateConnections(systemID, enumerator, (ConnectionType)type) == 0)
    {
        for (int index = 0; index < (int)enumerator.Count; ++index)
        {
            if (enumerator.GotoSystemID[index] == nextSystemID)
            {
                result = enumerator.ObjectID[index];
                break;
            }
        }
    }
    return result;
}

// Retail: 0x06f29d80
std::list<unsigned int> GetSystemPath(unsigned int fromSystemID, unsigned int toSystemID, int type)
{
    std::list<unsigned int> path;
    SystemPathTable* table = GetSystemPathTable(type);
    if (table != nullptr)
    {
        SystemPathTable::iterator outer = table->find(fromSystemID);
        if (outer != table->end())
        {
            SystemPathsFrom::iterator inner = outer->second.find(toSystemID);
            if (inner != outer->second.end())
            {
                path = inner->second;
            }
        }
    }
    return path;
}

// Retail: 0x06f2a190
int GetConnectionPosition(unsigned int systemID, unsigned int objectID, Vector* outPosition)
{
    pub::System::ConnectionEnumerator enumerator;
    ResetConnectionEnumerator(enumerator);
    if (pub::System::EnumerateConnections(systemID, enumerator, CONN_TYPE_ALL) != 0)
        return -2;

    for (int index = 0; index < (int)enumerator.Count; ++index)
    {
        if (enumerator.ObjectID[index] == objectID)
        {
            *outPosition = enumerator.Pos[index];
            return 0;
        }
    }
    return -2;
}

// Retail: 0x06f2a240
int GetConnectionGotoSystem(unsigned int systemID, unsigned int objectID, unsigned int* outGotoSystemID)
{
    pub::System::ConnectionEnumerator enumerator;
    ResetConnectionEnumerator(enumerator);
    if (pub::System::EnumerateConnections(systemID, enumerator, CONN_TYPE_ALL) != 0)
        return -2;

    for (int index = 0; index < (int)enumerator.Count; ++index)
    {
        if (enumerator.ObjectID[index] == objectID)
        {
            *outGotoSystemID = enumerator.GotoSystemID[index];
            return 0;
        }
    }
    return -2;
}

// Every value line -- "Path" or not -- inserts {toSystemID, the systems read so far} into the
// section's map (a unique insert) and empties the list; a line other than "Path" re-inserts
// the previous toSystemID (no-op) or {0, empty} first. The section's map goes into table
// under the last fromSystemID, unless its ID_VALUE_MASK bits are 0.
// Retail: 0x06f29320
void __cdecl LoadSystemPathSection(INIReader* reader, SystemPathTable* table)
{
    unsigned int toSystemID = 0;
    unsigned int fromSystemID = 0;
    unsigned int pathSystemID = 0;      // unset in the original; kept across lines
    std::list<unsigned int> path;
    SystemPathsFrom paths;
    while (reader->ReadValue())
    {
        if (reader->IsValue("Path"))
        {
            // Value 0 = from, value 1 = to, values 2.. = the path.
            pub::GetSystemID(fromSystemID, reader->GetValueString(0));
            pub::GetSystemID(toSystemID, reader->GetValueString(1));
            for (unsigned int index = 2; !reader->IsValueEmpty(index); ++index)
            {
                pub::GetSystemID(pathSystemID, reader->GetValueString(index));
                path.push_back(pathSystemID);
            }
        }
        paths.insert(SystemPathsFrom::value_type(toSystemID, path));
        path.clear();
    }
    if ((fromSystemID & ID_VALUE_MASK) != 0)
        table->insert(SystemPathTable::value_type(fromSystemID, paths));
}

// The three readers are constructed in this order and destroyed together at the
// end.
// Retail: 0x06f29750
void __cdecl LoadSystemPathTables()
{
    g_SystemPathsAll.clear();
    g_SystemPathsGate.clear();
    g_SystemPathsHole.clear();

    INIReader allReader;
    OpenContentDataINI("Universe\\systems_shortest_path.ini", &allReader);   // result dropped
    while (allReader.ReadHeader())
    {
        if (allReader.IsHeader("SystemConnections"))
            LoadSystemPathSection(&allReader, &g_SystemPathsAll);
    }
    allReader.Close();

    INIReader gateReader;
    OpenContentDataINI("Universe\\shortest_legal_path.ini", &gateReader);
    while (gateReader.ReadHeader())
    {
        if (gateReader.IsHeader("SystemConnections"))
            LoadSystemPathSection(&gateReader, &g_SystemPathsGate);
    }
    gateReader.Close();

    INIReader holeReader;
    OpenContentDataINI("Universe\\shortest_illegal_path.ini", &holeReader);
    while (holeReader.ReadHeader())
    {
        if (holeReader.IsHeader("SystemConnections"))
            LoadSystemPathSection(&holeReader, &g_SystemPathsHole);
    }
    holeReader.Close();
}

// The existence test keeps the file open until after the load.
// Retail: 0x06f29a90
void __cdecl InitSystemPathTables()
{
    char dataDir[MAX_PATH];
    char fullPath[MAX_PATH];
    IFileSystem* dataFileSystem = pub::GetDataPath();
    dataFileSystem->GetFileSysPath(dataDir, MAX_PATH);
    _makepath(fullPath, nullptr, dataDir, "Universe\\systems_shortest_path.ini", nullptr);
    FILE* file = fopen(fullPath, "r");
    if (file == nullptr)
    {
        BuildSystemPathTables(true);
        return;
    }
    LoadSystemPathTables();
    fclose(file);
}

// Retail: 0x06f2a0b0
void __cdecl CollectOpenConnectionSystems(unsigned int systemID, std::list<unsigned int>* out,
                                          ConnectionType type)
{
    pub::System::ConnectionEnumerator enumerator;
    ResetConnectionEnumerator(enumerator);
    if (pub::System::EnumerateConnections(systemID, enumerator, type) != 0)
        return;
    for (int index = 0; index < (int)enumerator.Count; ++index)
    {
        // The goto system is appended unless the object is locked.
        unsigned int const gotoSystemID = enumerator.GotoSystemID[index];
        if (!IsContentGateLocked(&ANY_PLAYER_ID, &enumerator.ObjectID[index]))
            out->push_back(gotoSystemID);
    }
}

// A later path of equal length does not replace the first.
// Retail: 0x06f2a2e0
int __cdecl CopyShortestPath(std::list<std::list<unsigned int>>* paths, std::list<unsigned int>* out)
{
    int bestLength = -1;
    for (std::list<std::list<unsigned int>>::iterator it = paths->begin(); it != paths->end(); ++it)
    {
        int const length = (int)it->size();
        if (bestLength != -1 && bestLength <= length)
            continue;
        if (out != &*it)
            *out = *it;
        bestLength = length;
    }
    return bestLength;
}

// As in the original, the loops run over a full copy of g_SystemInfos and read only its keys.
// Retail: 0x06f2a400
void __cdecl BuildSystemPathTables(bool write)
{
    if (g_SystemPathTablesBuilt)
        return;
    g_SystemPathsHole.clear();
    g_SystemPathsGate.clear();
    g_SystemPathsAll.clear();
    g_SystemPathTablesBuilt = true;

    std::map<unsigned int, CSystemInfo> const systems(g_SystemInfos);

    for (std::map<unsigned int, CSystemInfo>::const_iterator it = systems.begin(); it != systems.end(); ++it)
        BuildSystemPathsFrom(it->first, CONN_TYPE_ALL, &g_SystemPathsAll);
    for (std::map<unsigned int, CSystemInfo>::const_iterator it = systems.begin(); it != systems.end(); ++it)
        BuildSystemPathsFrom(it->first, CONN_TYPE_JUMP_GATE, &g_SystemPathsGate);
    for (std::map<unsigned int, CSystemInfo>::const_iterator it = systems.begin(); it != systems.end(); ++it)
        BuildSystemPathsFrom(it->first, CONN_TYPE_JUMP_HOLE, &g_SystemPathsHole);

    if (write)
        WriteSystemPathTables();
}

// Nicknames of the universe.ini [System] sections (at most 15 characters; unique insert per
// id), then the three files with their paths hardcoded relative to the working directory.
// Retail: 0x06f2bf30
void __cdecl WriteSystemPathTables()
{
    std::map<unsigned int, FixedString<0x10>> names;
    INIReader reader;
    OpenContentDataINI("Universe\\universe.ini", &reader);
    unsigned int systemID = 0;          // unset in the original
    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("System"))
            continue;
        while (reader.ReadValue())
        {
            if (!reader.IsValue("nickname"))
                continue;
            FixedString<0x10> nickname;
            nickname = reader.GetValueString(0);
            pub::GetSystemID(systemID, nickname.Data);
            names.insert(std::map<unsigned int, FixedString<0x10>>::value_type(systemID, nickname));
        }
    }
    reader.Close();

    FILE* allFile = fopen("..\\data\\Universe\\systems_shortest_path.ini", "wt");
    bool const allFileOpened = allFile != nullptr;
    if (allFile != nullptr)
    {
        WriteSystemPathFile(allFile, true, g_SystemPathsAll, names);
        fclose(allFile);
    }

    // In the original the second file's ", %s" lines go through the FIRST file's closed FILE*.
    // The runtime's fopen takes the first free stream slot and nothing opens a stream in
    // between, so the second fopen gets the first file's slot back and the lines land in the
    // second file, where they belong. When the first fopen failed, the original writes to a
    // null stream; here those lines are dropped and the closed stream is never touched.
    FILE* gateFile = fopen("..\\data\\Universe\\shortest_legal_path.ini", "wt");
    if (gateFile != nullptr)
    {
        WriteSystemPathFile(gateFile, allFileOpened, g_SystemPathsGate, names);
        fclose(gateFile);
    }

    FILE* holeFile = fopen("..\\data\\Universe\\shortest_illegal_path.ini", "wt");
    if (holeFile != nullptr)
    {
        WriteSystemPathFile(holeFile, true, g_SystemPathsHole, names);
        fclose(holeFile);
    }
}
