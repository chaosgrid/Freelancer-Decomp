// Declarations shared by the three translation units of retail's Reputation.cpp and
// CharDescrip.cpp cluster: common_costume.cpp, common_reputation.cpp and common_vibe.cpp.
// Internal to Common.dll, none of it exported.
//
// Everything is defined in common_reputation.cpp.

#pragma once

#include "common_reputation.h"
#include "Core/common_dacom_stricmp.h"

#include <map>
#include <vector>

namespace CmnReputation
{
    // A record of the group registry DAT_064018ec (std::map keyed by the 16-bit MakeId value;
    // record = node+0x10): +0x00 nickname TString<16>, +0x14 ids_name, +0x18 ids_info,
    // +0x1c ids_short_name, +0x20 feelings map.
    struct Group
    {
        FixedString<16> nickname;
        int idsName;
        int idsInfo;
        int idsShortName;
        std::map<unsigned, float> feelings;
    };

    // The story-faction ids, filled lazily by EnsureStoryFactionIDs.
    extern std::vector<unsigned> g_StoryFactionIDs;

    Group const* FindGroupConst(unsigned groupID);
    void EnsureStoryFactionIDs();
}
