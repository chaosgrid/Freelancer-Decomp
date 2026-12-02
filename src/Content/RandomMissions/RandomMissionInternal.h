// Helpers private to the random-mission database files (RandomMissionDB.cpp and
// RandomMissionLoot.cpp): insert-if-absent for the id lists the INI loaders build.
//
// Retail: Content.dll, FUN_06f95e00 and its inline copies.

#pragma once

#include <algorithm>
#include <vector>

namespace
{
    // FUN_06f95e00 and its inline copies: linear find, insert at end when absent.
    void AppendUnique(std::vector<unsigned int>* values, unsigned int value)
    {
        std::vector<unsigned int>::iterator it = std::find(values->begin(), values->end(), value);
        if (it == values->end())
            values->insert(values->end(), value);
    }

    void AppendUniqueInt(std::vector<int>* values, int value)
    {
        std::vector<int>::iterator it = std::find(values->begin(), values->end(), value);
        if (it == values->end())
            values->insert(values->end(), value);
    }
}
