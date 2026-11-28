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
    void AppendUnique(std::vector<unsigned int>* Values, unsigned int Value)
    {
        std::vector<unsigned int>::iterator It = std::find(Values->begin(), Values->end(), Value);
        if (It == Values->end())
            Values->insert(Values->end(), Value);
    }

    void AppendUniqueInt(std::vector<int>* Values, int Value)
    {
        std::vector<int>::iterator It = std::find(Values->begin(), Values->end(), Value);
        if (It == Values->end())
            Values->insert(Values->end(), Value);
    }
}
