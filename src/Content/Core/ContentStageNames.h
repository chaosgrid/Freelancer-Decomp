// The table mapping a story stage name ("base_0_rank" ... "mission_end") to its story mission
// number.
//
// The table is one object in retail, defined in RandomMissionDB.cpp.
//
// Retail: Content.dll, PTR_s_base_0_rank_06fce5d0 (.data).

#pragma once

// Retail .data table PTR_s_base_0_rank_06fce5d0: 43 {name, value} pairs mapping a story
// stage name to the story mission number ("base_0_rank" = 0 ... "mission_end" = 0x2a),
// last entry {null, 0}. Read by name-lookup loops that walk all 43 entries in TU19, TU22
// and TU47 (FUN_06f4a9f0). One object in retail; defined in RandomMissionDB.cpp.
struct FContentStageName
{
    char const* Name;
    int Value;
};

extern FContentStageName const GContentStageNames[43];
