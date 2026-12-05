// The loader of the static game tables.
//
// LoadContentGameTables / UnloadContentGameTables are called by the GameSupport ctor and dtor
// and load or release the tables of the other Content files. Implemented in GameTables.cpp.
//
// Retail: Content.dll, TU32 (06efe100-06efe8e0).

#pragma once

// ---------------------------------------------------------------------------------------
// TU32 -- the static game tables, loaded by the GameSupport ctor FUN_06efeb10 and
// released by its dtor FUN_06efebb0.
// ---------------------------------------------------------------------------------------
void __cdecl LoadContentGameTables();      // FUN_06efe300
void __cdecl UnloadContentGameTables();    // FUN_06efe870
