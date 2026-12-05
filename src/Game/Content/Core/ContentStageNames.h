// The table mapping a story stage name ("base_0_rank" ... "mission_end") to its story mission
// number, and its lookup by name. Defined in ContentStageNames.cpp.
//
// Retail: Content.dll, PTR_s_base_0_rank_06fce5d0 (.data).

#pragma once

// Retail .data table PTR_s_base_0_rank_06fce5d0: 43 {name, value} pairs mapping a story
// stage name to the story mission number ("base_0_rank" = 0 ... "mission_end" = 0x2a),
// last entry {null, 0}. Read by name-lookup loops that walk all 43 entries in TU19, TU22
// and TU47 (FUN_06f4a9f0): FindContentStageValue.
struct ContentStageName
{
    char const* name;
    int value;
};

extern ContentStageName const g_ContentStageNames[43];

// The value of the first entry whose name matches `name` (_stricmp; all 43 entries, null
// names skipped); defaultValue when none does. Retail writes this walk out at each use
// (FUN_06eb40c0 twice, FUN_06ed4010 twice, FUN_06f4a9f0).
int FindContentStageValue(char const* name, int defaultValue);
