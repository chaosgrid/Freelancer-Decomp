// The formations database: the [Formation] blocks of missions\formations.ini.
//
// The loader of the static game tables is in Core/GameTables.h; the zone population block
// (ZonePopulation, TU30) is declared in ZonePopulation.h and implemented in ZonePopulation.cpp.
//
// Retail: Content.dll, TU31 tail (06efc9b0-06efe100).

#pragma once

#include "Common/FLIDMaker.h"
#include "X86Math/X86Math.h"

#include <map>
#include <vector>

class INIReader;

// ---------------------------------------------------------------------------------------
// TU31 tail -- formations (missions\formations.ini, [Formation] blocks).
// ---------------------------------------------------------------------------------------

// FUN_06efc7a0 (thiscall on the matrix, no return): the 3x3 identity.
void SetMatrixIdentity(Matrix* mat);

struct FormationSlot           // retail 0x34 bytes
{
    Vector position;           // +0x00 "pos" / "pl_pos" x, y, z
    Matrix orientation;        // +0x0c the loader always stores the identity
    bool playerSlot;           // +0x30 1 for "pl_pos", 0 for "pos"
};

struct Formation               // map value, retail 0x44 bytes
{
    IDString m_Nickname;         // +0x00 CreateID("nickname")
    Vector m_Position;           // +0x04 the loader leaves it zero
    Matrix m_Orientation;        // +0x10 the loader leaves it identity
    std::vector<FormationSlot> m_Slots;   // +0x34 (alloc byte) / +0x38..+0x40

    int CountPlayerSlots() const;                               // FUN_06efcac0
    int CountShipSlots() const;                                 // FUN_06efcaf0
    // Slot position in world space: Orientation * slot + Position; zero vector when
    // the slot vector is unallocated or Index is out of range.
    Vector GetSlotPosition(unsigned int index) const;          // FUN_06efcb20
    // Position as above plus Orientation * slot orientation; false (outputs untouched)
    // when the slot vector is unallocated or Index is out of range.
    bool GetSlotTransform(unsigned int index, Vector* outPosition,
                          Matrix* outOrientation) const;       // FUN_06efcbe0
    // No range check (retail).
    bool IsPlayerSlot(int index) const;                         // FUN_06efccd0
};

// DAT_06fcf38c: map<formation nickname id, formation>; static init LAB_06efc9b0, atexit
// FUN_06efc9e0.
extern std::map<unsigned int, Formation> g_Formations;

void __cdecl LoadFormation(INIReader* reader);                          // FUN_06efccf0
void __cdecl ClearFormations();                                          // FUN_06efd070
Formation* __cdecl FindFormation(unsigned int const* formationID);      // FUN_06efd1a0
