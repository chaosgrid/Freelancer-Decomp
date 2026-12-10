// Universe\MissionCreatedSolars.ini: the positions and infocards of the bases that missions
// create at run time (they have no [Object] in a system file). Loaded once, on first use, into
// the vector g_MissionCreatedSolars.
//
// Retail: freelancer.exe, the MissionCreatedSolars loader.

#pragma once

//   [MissionCreatedSolar]
//   base     = <base nickname>
//   ids_info = <ids>
//   pos      = x, y, z
//
// Readers: the nav map's base / solar position lookups and the NN base-info code.

#include <vector>
#include "Math/Math3D.h"

// One [MissionCreatedSolar] record.
struct MissionCreatedSolar
{
    unsigned BaseID; // CreateID(base)
    Vector Pos;    // pos
    int IDsInfo;     // ids_info, truncated to int
};

extern std::vector<MissionCreatedSolar> g_MissionCreatedSolars;
// The load latch (set before the file is opened, so a missing file is not retried).
extern unsigned char g_MissionCreatedSolarsLoaded;

// Once: read MissionCreatedSolars.ini; a record is pushed as soon as a section
// has given all three keys (and the three flags start over).
void LoadMissionCreatedSolars();

// Load, then the first record for baseID: its position into outPos
// and its ids_info into outIDsInfo. False (nothing written) when there is none.
bool FindMissionCreatedSolar(unsigned baseID, Vector* outPos, int* outIDsInfo);
