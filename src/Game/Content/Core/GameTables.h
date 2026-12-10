// The loader of the static game tables.
//
// LoadContentGameTables / UnloadContentGameTables are called by the GameSupport ctor and dtor
// and load or release the tables of the other Content files. Implemented in GameTables.cpp.
//
// Retail: Content.dll.

#pragma once

void __cdecl LoadContentGameTables();
void __cdecl UnloadContentGameTables();
