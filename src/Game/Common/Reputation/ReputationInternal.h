// Declarations shared by the three translation units of retail's Reputation.cpp and
// CharDescrip.cpp cluster: CostumeDescriptions.cpp, Reputation.cpp and Vibe.cpp.
// Internal to Common.dll, none of it exported.
//
// Everything is defined in Reputation.cpp.

#pragma once

#include "Common/Reputation.h"
#include "DACOM/CallDacomStricmp.h"

#include <map>
#include <vector>

namespace CmnReputation
{
    // A record of the group registry (a std::map keyed by the 16-bit MakeID value): the
    // nickname, the ids_name, ids_info and ids_short_name strings and the feelings towards other
    // groups.
    struct Group
    {
        FixedString<16> Nickname;
        int IDsName;
        int IDsInfo;
        int IDsShortName;
        std::map<unsigned, float> Feelings;
    };

    // The story-faction ids, filled lazily by EnsureStoryFactionIDs.
    extern std::vector<unsigned> g_StoryFactionIDs;

    Group const* FindGroupConst(unsigned groupID);
    void EnsureStoryFactionIDs();
}
