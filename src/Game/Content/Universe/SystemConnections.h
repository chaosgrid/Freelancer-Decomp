// Jump-gate and jump-hole connection helpers over pub::System::EnumerateConnections, and the
// three system-path tables.
//
// The tables are DAT_06fd07c4 (every connection, ConnectionType 0, CONN_TYPE_ALL), DAT_06fd07ac
// (jump gates only, ConnectionType 1, CONN_TYPE_JUMP_GATE) and DAT_06fd0794 (jump holes only,
// ConnectionType 2, CONN_TYPE_JUMP_HOLE). Each is a map<from system, map<to system, list<system
// id>>> holding the system path from "from" to "to", filled by LoadSystemPathTables or
// BuildSystemPathTables.
//
// Retail: Content.dll, TU41.

#pragma once

#include "Common/INIReader.h"     // Vector, INI_Reader
#include "Server/Pub.h"  // ConnectionType

#include <list>
#include <map>

// map<to system, list<system id>> -- the inner node's value list is the path itself.
typedef std::map<unsigned int, std::list<unsigned int>> SystemPathsFrom;
// map<from system, SystemPathsFrom>.
typedef std::map<unsigned int, SystemPathsFrom> SystemPathTable;

extern SystemPathTable g_SystemPathsAll;   // DAT_06fd07c4 (type 0)
extern SystemPathTable g_SystemPathsGate;  // DAT_06fd07ac (type 1)
extern SystemPathTable g_SystemPathsHole;  // DAT_06fd0794 (type 2)

// FUN_06f29b20 -- size of the From->To path in the table for Type, -1 if none.
int GetSystemPathLength(unsigned int fromSystemID, unsigned int toSystemID, int type);

// FUN_06f29c10 -- the connection object in FromSystemId leading to the second system of the
// From->To path (0 when there is none).
unsigned int GetNextHopConnectionObject(unsigned int fromSystemID, unsigned int toSystemID, int type);

// FUN_06f29d80 -- copy of the From->To path in the table for Type (empty if none).
std::list<unsigned int> GetSystemPath(unsigned int fromSystemID, unsigned int toSystemID, int type);

// FUN_06f2a190 -- position of connection object ObjectId in SystemId; 0 found, -2 not.
int GetConnectionPosition(unsigned int systemID, unsigned int objectID, Vector* outPosition);

// FUN_06f2a240 -- destination system of connection object ObjectId in SystemId; 0 found,
// -2 not.
int GetConnectionGotoSystem(unsigned int systemID, unsigned int objectID, unsigned int* outGotoSystemID);

// ---------------------------------------------------------------------------------------
// Filling the tables.
// ---------------------------------------------------------------------------------------

// FUN_06f29a90 (cdecl): DATA\Universe\systems_shortest_path.ini exists -> LoadSystemPathTables,
// else BuildSystemPathTables(true). Caller GameSupport msg 0x40.
void __cdecl InitSystemPathTables();

// FUN_06f29750 (cdecl): the three tables are emptied and read back from
// systems_shortest_path.ini (every connection), shortest_legal_path.ini (jump gates) and
// shortest_illegal_path.ini (jump holes).
void __cdecl LoadSystemPathTables();

// FUN_06f29320 (cdecl): one [SystemConnections] section into Table.
void __cdecl LoadSystemPathSection(INIReader* reader, SystemPathTable* table);

// FUN_06f2a400 (cdecl): the tables computed from the universe (a shortest-path search per
// system and connection type, locked gates left out); runs once per process (DAT_06fd0818).
// bWrite: the three ini files are written afterwards (FUN_06f2bf30).
void __cdecl BuildSystemPathTables(bool write);

// FUN_06f2bf30 (cdecl): the three tables into ..\data\Universe\*.ini, systems by nickname.
void __cdecl WriteSystemPathTables();

// FUN_06f2a0b0 (cdecl): Out += the destination systems of SystemId's connections of Type
// whose object is not locked for everyone (TU53 FUN_06f6ce90 with player 0).
void __cdecl CollectOpenConnectionSystems(unsigned int systemID, std::list<unsigned int>* out,
                                          ConnectionType type);

// FUN_06f2a2e0 (cdecl): Out = the first of the shortest paths of Paths (Out untouched when
// Paths is empty); returns its length, -1 when Paths is empty.
int __cdecl CopyShortestPath(std::list<std::list<unsigned int>>* paths, std::list<unsigned int>* out);
