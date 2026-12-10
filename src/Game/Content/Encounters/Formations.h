// The formations database: the [Formation] blocks of missions\formations.ini.
//
// The loader of the static game tables is in Core/GameTables.h; the zone population block
// (ZonePopulation) is declared in ZonePopulation.h and implemented in ZonePopulation.cpp.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"
#include "X86Math/X86Math.h"

#include <map>
#include <vector>

class INIReader;

// Sets the 3x3 identity.
void SetMatrixIdentity(Matrix* mat);

struct FormationSlot
{
    Vector Position;           // "pos" / "pl_pos" x, y, z
    Matrix Orientation;        // the loader always stores the identity
    bool PlayerSlot;           // true for "pl_pos", false for "pos"
};

struct Formation               // one [Formation] block, the g_Formations value
{
    IDString Nickname;         // CreateID("nickname")
    Vector Position;           // the loader leaves it zero
    Matrix Orientation;        // the loader leaves it identity
    std::vector<FormationSlot> Slots;

    int CountPlayerSlots() const;
    int CountShipSlots() const;
    // Slot position in world space: Orientation * slot + Position; zero vector when
    // the slot vector is unallocated or index is out of range.
    Vector GetSlotPosition(unsigned int index) const;
    // Position as above plus Orientation * slot orientation; false (outputs untouched)
    // when the slot vector is unallocated or index is out of range.
    bool GetSlotTransform(unsigned int index, Vector* outPosition,
                          Matrix* outOrientation) const;
    // No range check, as in the original.
    bool IsPlayerSlot(int index) const;
};

// Formation nickname id -> formation.
extern std::map<unsigned int, Formation> g_Formations;

void __cdecl LoadFormation(INIReader* reader);
void __cdecl ClearFormations();
Formation* __cdecl FindFormation(unsigned int const* formationID);
