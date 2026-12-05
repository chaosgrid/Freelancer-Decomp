// The story stage names (declared in ContentStageNames.h) and the lookup of a stage by name.
//
// Retail: Content.dll, .data PTR_s_base_0_rank_06fce5d0; the lookup is written out at each use
// (twice in FUN_06eb40c0, twice in FUN_06ed4010, once in FUN_06f4a9f0).

#include "ContentStageNames.h"

#include <string.h>

ContentStageName const g_ContentStageNames[43] = {
    { "base_0_rank", 0x00 },
    { "mission_01a_loaded", 0x01 },
    { "mission_01a_accepted", 0x02 },
    { "mission_01b_loaded", 0x03 },
    { "mission_01b_accepted", 0x04 },
    { "freetime_01_02", 0x05 },
    { "mission_02_loaded", 0x07 },
    { "mission_02_accepted", 0x08 },
    { "freetime_02_03", 0x09 },
    { "mission_03_loaded", 0x0a },
    { "mission_03_accepted", 0x0b },
    { "freetime_03_04", 0x0c },
    { "mission_04_loaded", 0x0d },
    { "mission_04_accepted", 0x0e },
    { "freetime_04_05", 0x0f },
    { "mission_05_loaded", 0x10 },
    { "mission_05_accepted", 0x11 },
    { "freetime_05_06", 0x12 },
    { "mission_06_loaded", 0x13 },
    { "mission_06_accepted", 0x14 },
    { "freetime_06_07", 0x15 },
    { "mission_07_loaded", 0x16 },
    { "mission_07_accepted", 0x17 },
    { "freetime_07_08", 0x18 },
    { "mission_08_loaded", 0x19 },
    { "mission_08_accepted", 0x1a },
    { "freetime_08_09", 0x1b },
    { "mission_09_loaded", 0x1c },
    { "mission_09_accepted", 0x1d },
    { "freetime_09_10", 0x1e },
    { "mission_10_loaded", 0x1f },
    { "mission_10_accepted", 0x20 },
    { "freetime_10_11", 0x21 },
    { "mission_11_loaded", 0x22 },
    { "mission_11_accepted", 0x23 },
    { "freetime_11_12", 0x24 },
    { "mission_12_loaded", 0x25 },
    { "mission_12_accepted", 0x26 },
    { "freetime_12_13", 0x27 },
    { "mission_13_loaded", 0x28 },
    { "mission_13_accepted", 0x29 },
    { "mission_end", 0x2a },
    { nullptr, 0x00 },
};

int FindContentStageValue(char const* name, int defaultValue)
{
    for (int index = 0; index < 43; ++index)
    {
        if (g_ContentStageNames[index].name != nullptr &&
            _stricmp(name, g_ContentStageNames[index].name) == 0)
        {
            return g_ContentStageNames[index].value;
        }
    }
    return defaultValue;
}
