// Jump-gate and jump-hole connection helpers over pub::System::EnumerateConnections, and the
// three system-path tables.
//
// The tables are g_SystemPathsAll (every connection, CONN_TYPE_ALL), g_SystemPathsGate (jump
// gates only, CONN_TYPE_JUMP_GATE) and g_SystemPathsHole (jump holes only,
// CONN_TYPE_JUMP_HOLE). Each is a map<from system, map<to system, list<system id>>> holding
// the system path from "from" to "to", filled by LoadSystemPathTables or
// BuildSystemPathTables.
//
// Retail: Content.dll.

#pragma once

#include "Common/INIReader.h"
#include "Server/Pub.h"

#include <list>
#include <map>

// map<to system, list<system id>> -- the inner node's value list is the path itself.
typedef std::map<unsigned int, std::list<unsigned int>> SystemPathsFrom;
// map<from system, SystemPathsFrom>.
typedef std::map<unsigned int, SystemPathsFrom> SystemPathTable;

extern SystemPathTable g_SystemPathsAll;
extern SystemPathTable g_SystemPathsGate;
extern SystemPathTable g_SystemPathsHole;

// Size of the fromSystemID -> toSystemID path in the table for type, -1 if none.
int GetSystemPathLength(unsigned int fromSystemID, unsigned int toSystemID, int type);

// The connection object in fromSystemID leading to the second system of the
// fromSystemID -> toSystemID path (0 when there is none).
unsigned int GetNextHopConnectionObject(unsigned int fromSystemID, unsigned int toSystemID, int type);

// Copy of the fromSystemID -> toSystemID path in the table for type (empty if none).
std::list<unsigned int> GetSystemPath(unsigned int fromSystemID, unsigned int toSystemID, int type);

// Position of connection object objectID in systemID; 0 found, -2 not.
int GetConnectionPosition(unsigned int systemID, unsigned int objectID, Vector* outPosition);

// Destination system of connection object objectID in systemID; 0 found,
// -2 not.
int GetConnectionGotoSystem(unsigned int systemID, unsigned int objectID, unsigned int* outGotoSystemID);

// ---------------------------------------------------------------------------------------
// Filling the tables.
// ---------------------------------------------------------------------------------------

// DATA\Universe\systems_shortest_path.ini exists -> LoadSystemPathTables,
// else BuildSystemPathTables(true). Caller GameSupport msg 0x40.
void __cdecl InitSystemPathTables();

// The three tables are emptied and read back from
// systems_shortest_path.ini (every connection), shortest_legal_path.ini (jump gates) and
// shortest_illegal_path.ini (jump holes).
void __cdecl LoadSystemPathTables();

// One [SystemConnections] section into table.
void __cdecl LoadSystemPathSection(INIReader* reader, SystemPathTable* table);

// The tables computed from the universe (a shortest-path search per system and connection
// type, locked gates left out); runs once per process.
// write: the three ini files are written afterwards (WriteSystemPathTables).
void __cdecl BuildSystemPathTables(bool write);

// The three tables into ..\data\Universe\*.ini, systems by nickname.
void __cdecl WriteSystemPathTables();

// out += the destination systems of systemID's connections of type whose object is not locked
// for everyone (IsContentGateLocked with player 0).
void __cdecl CollectOpenConnectionSystems(unsigned int systemID, std::list<unsigned int>* out,
                                          ConnectionType type);

// out = the first of the shortest paths of paths (out untouched when
// paths is empty); returns its length, -1 when paths is empty.
int __cdecl CopyShortestPath(std::list<std::list<unsigned int>>* paths, std::list<unsigned int>* out);
