// The table mapping a story stage name ("base_0_rank" ... "mission_end") to its story mission
// number, and its lookup by name. Defined in ContentStageNames.cpp.
//
// Retail: Content.dll.

#pragma once

// 43 {name, value} pairs mapping a story stage name to the story mission number
// ("base_0_rank" = 0 ... "mission_end" = 0x2a), last entry {null, 0}. Read by
// FindContentStageValue.
struct ContentStageName
{
    char const* Name;
    int Value;
};

extern ContentStageName const g_ContentStageNames[43];

// The value of the first entry whose name matches `name` (_stricmp; all 43 entries, null
// names skipped); defaultValue when none does. The original writes this walk out at each use.
int FindContentStageValue(char const* name, int defaultValue);
