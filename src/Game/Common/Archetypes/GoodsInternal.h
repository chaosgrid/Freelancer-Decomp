// Helpers shared by the goods translation units (namespace CmnGoods); internal to Common.dll,
// nothing here is exported.
//
// AssignCostume is the Costume assignment the original inlines; MallocCopy is the malloc-string copy used
// for room, placement and character property strings.

#pragma once

#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Common/Costume.h"

namespace CmnGoods
{
    // Costume's inline operator=, as the original expands it wherever a Costume is assigned
    // (CCostumeHint::operator=, the character properties' Init / operator= / Unmarshal): only
    // AccessoryCount accessory ids are copied (signed loop). As in the original there is no
    // bound, so a count above 8 writes past AccessoryIDs; ids past the count keep their old
    // values.
    inline void AssignCostume(Costume& dest, Costume const& src)
    {
        dest.PartIDs[0] = src.PartIDs[0];
        dest.PartIDs[1] = src.PartIDs[1];
        dest.PartIDs[2] = src.PartIDs[2];
        dest.PartIDs[3] = src.PartIDs[3];
        dest.AccessoryCount = src.AccessoryCount;
        for (int index = 0; index < (int)dest.AccessoryCount; ++index)
            dest.AccessoryIDs[index] = src.AccessoryIDs[index];
    }

    const unsigned PATH_CHARS = 0x104;

    // Every room / setpoint / placement / hotspot / character-property string is written with
    // MallocStrcpy(&field, text) and released with MallocStrfree, never StringAlloc.
    // MallocStrcpy is _strdup: a null source gives null, "" a fresh "". It never frees the
    // previous value.
    inline char const* MallocCopy(char const* text)
    {
        char* copy = nullptr;
        MallocStrcpy(&copy, text);
        return copy;
    }
}
