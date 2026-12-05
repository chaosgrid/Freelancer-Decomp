// Helpers shared by the goods translation units (namespace CmnGoods); internal to Common.dll,
// nothing here is exported.
//
// AssignCostume is retail's inlined Costume assignment; MallocCopy is the malloc-string copy used
// for room, placement and character property strings.

#pragma once

#include "Common/CmnMisc.h"       // malloc_strcpy
#include "Common/Reputation.h"
#include "Common/Costume.h"    // Costume

namespace CmnGoods
{
    // Costume's inline operator=, as retail expands it wherever a Costume is assigned
    // (CostumeHint::operator=, CharacterProperties::init / operator= / unmarshal): only `count`
    // accessory ids are copied (signed loop). Retail quirk kept: no bound, so a count above 8
    // writes past m_AccessoryIDs; ids past the count keep their old values.
    inline void AssignCostume(Costume& dest, Costume const& src)
    {
        dest.m_PartIDs[0] = src.m_PartIDs[0];
        dest.m_PartIDs[1] = src.m_PartIDs[1];
        dest.m_PartIDs[2] = src.m_PartIDs[2];
        dest.m_PartIDs[3] = src.m_PartIDs[3];
        dest.m_AccessoryCount = src.m_AccessoryCount;
        for (int index = 0; index < (int)dest.m_AccessoryCount; ++index)
            dest.m_AccessoryIDs[index] = src.m_AccessoryIDs[index];
    }

    const unsigned PATH_CHARS = 0x104;

    // Every room / setpoint / placement / hotspot / character-property string is written in
    // retail with malloc_strcpy(&Field, Text) and released with malloc_strfree, never
    // StringAlloc. malloc_strcpy (06334400) is _strdup: a null source gives null, "" a fresh "".
    // It never frees the previous value.
    inline char const* MallocCopy(char const* text)
    {
        char* copy = nullptr;
        MallocStrcpy(&copy, text);
        return copy;
    }
}
