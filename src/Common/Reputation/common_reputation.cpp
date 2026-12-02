// The reputation system: the faction group registry, the feelings between groups and their save
// and load.
//
// Startup / Shutdown load and free the groups; get_id, get_nickname and get_name look a group up;
// LoadFeelings, Save and the feelings setters keep the group-to-group attitudes. The per-object
// vibe store is in common_vibe.cpp, the costume database in common_costume.cpp.
//
// Retail: Common.dll, Common\Reputation.cpp.

#include "Common/Reputation.h"
#include "Reputation/common_reputation_internal.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Net.h"
#include "Server/ISave.h"  // ISave (declared once, Server implements it)
#include "DACOM/DACOM.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

using CmnReputation::EnsureStoryFactionIDs;
using CmnReputation::Group;
using CmnReputation::FindGroupConst;
using CmnReputation::g_StoryFactionIDs;

namespace
{
    const char g_ReputationSource[] = "E:\\FL\\Scratch\\Source\\Common\\Reputation.cpp";
    const unsigned MISSING_GROUP = 0xFFFFFFFF;

    char const* const g_StoryFactionNames[] = {
        "fc_ln_grp",
        "fc_kn_grp",
        "fc_rn_grp",
        "fc_n_grp",
        "fc_or_grp",
        "fc_f_grp",
        "fc_q_grp",
        "fc_ouk_grp",
        "fc_uk_grp",
        nullptr,
    };

    std::map<unsigned, Group> g_Groups;
}

namespace CmnReputation
{
    std::vector<unsigned> g_StoryFactionIDs;

    Group const* FindGroupConst(unsigned groupID)
    {
        std::map<unsigned, Group>::const_iterator it = g_Groups.find(groupID);
        if (it == g_Groups.end())
            return nullptr;
        return &it->second;
    }

    void EnsureStoryFactionIDs()
    {
        if (!g_StoryFactionIDs.empty())
            return;

        unsigned index = 0;
        while (g_StoryFactionNames[index] != nullptr)
        {
            unsigned short id = MakeID(g_StoryFactionNames[index]);
            g_StoryFactionIDs.push_back(id);
            index += 1;
        }
    }
}

namespace
{
    void ClearTString(FixedString<16>& dest)
    {
        dest.length = 0;
        dest.data[0] = '\0';
        unsigned index = 1;
        for (; index < 16; ++index)
            dest.data[index] = '\0';
    }

    void CopyTString(FixedString<16>& dest, char const* src)
    {
        ClearTString(dest);
        if (src == nullptr)
            return;

        unsigned len = 0;
        while (src[len] != '\0' && len < 15)
        {
            dest.data[len] = src[len];
            len += 1;
        }
        dest.data[len] = '\0';
        dest.length = len;
    }

    Group* FindGroup(unsigned groupID)
    {
        std::map<unsigned, Group>::iterator it = g_Groups.find(groupID);
        if (it == g_Groups.end())
            return nullptr;
        return &it->second;
    }


    void ReadRepValue(Group& group, INIReader& reader)
    {
        // 0631f0a0: INSERTED (FUN_063222f0, unique insert): a group already in the map keeps
        // its first value.
        FixedString<16> otherName;
        CopyTString(otherName, reader.GetValueString(1));
        unsigned otherID = (unsigned)MakeID(otherName.data);
        float feeling = reader.GetValueFloat(0);
        group.feelings.insert(std::pair<unsigned const, float>(otherID, feeling));
    }

    void ReadGroupBlock(INIReader& reader)
    {
        FixedString<16> name;
        ClearTString(name);
        reader.ReadValue();
        CopyTString(name, reader.GetValueString());
        unsigned id = MakeID(name.data);

        // Unique insert of an empty record (FUN_063225b0); an existing group keeps its feelings.
        // Retail's stack record leaves the three Ids uninitialised, but all are overwritten
        // below on every path.
        Group& group = g_Groups[id];
        group.nickname = name;

        reader.ReadValue();
        group.idsName = (int)reader.GetValueFloat(0);

        reader.ReadValue();
        if (reader.IsValue("ids_info"))
            group.idsInfo = (int)reader.GetValueFloat(0);
        else
            group.idsInfo = 0;

        reader.ReadValue();
        if (reader.IsValue("ids_short_name"))
            group.idsShortName = (int)reader.GetValueFloat(0);
        else
            group.idsShortName = 0;

        // Startup reads no `rep` values: feelings come from Reputation::LoadFeelings (the
        // server's load of the initial world / save game) and Reputation::set.
    }
}

bool __cdecl Reputation::Startup(char const* path)
{
    // .text:0631e9a0. No null check of Path.
    INIReader reader;
    if (!reader.Open(path, false))
        return false;

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Group"))
            ReadGroupBlock(reader);
    }
    return true;
}

void __cdecl Reputation::Shutdown()
{
    // .text:0631e8e0: the group registry DAT_064018ec only; the story-faction id list
    // DAT_064018dc is left as it is.
    g_Groups.clear();
}

void __cdecl Reputation::Save(ISave* writer)
{
    // 0631eef0. No null check on Writer.
    std::map<unsigned, Group>::const_iterator it = g_Groups.begin();
    for (; it != g_Groups.end(); ++it)
    {
        Group const& group = it->second;
        writer->WriteSection("Group");
        writer->WriteString("nickname", group.nickname.data);

        std::map<unsigned, float>::const_iterator feelIt = group.feelings.begin();
        for (; feelIt != group.feelings.end(); ++feelIt)
        {
            // Retail UB: for a stale relation (the id no longer names a group) retail prints the
            // map head node's uninitialised value area. The port prints an empty string there
            // and still writes the line.
            Group const* other = FindGroupConst(feelIt->first);
            char const* otherNick = (other != nullptr) ? other->nickname.data : "";
            char buffer[260];
            _snprintf_s(buffer, sizeof(buffer), _TRUNCATE, "%g, %s",
                        (double)feelIt->second, otherNick);
            writer->WriteString("rep", buffer);
        }
    }
}

void __cdecl Reputation::LoadFeelings(INIReader& reader)
{
    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("Group"))
            continue;

        FixedString<16> name;
        ClearTString(name);
        reader.ReadValue();
        CopyTString(name, reader.GetValueString());
        unsigned id = MakeID(name.data);
        // Retail UB: find() is not tested for end(), so an unknown group's `rep` lines go into
        // the head node's uninitialised map. The port skips the lines instead.
        Group* group = FindGroup(id);
        unsigned repCount = 0;
        while (reader.ReadValue())
        {
            if (!reader.IsValue("rep"))
                continue;
            repCount += 1;
            if (group != nullptr)
                ReadRepValue(*group, reader);
        }

        if (repCount != 0)
            continue;

        // The name printed is the found record's nickname, which differs from Name when two
        // nicknames share a 16-bit MakeId. Name.Data only stands in for the UB case above.
        char const* groupNick = (group != nullptr) ? group->nickname.data : name.data;
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: FACTION: save game has corrupted reputation data for group "
              "%s, please re-create the savegame",
              g_ReputationSource, 0x10e, groupNick);
    }
}

void __cdecl Reputation::FreeFeelings()
{
    std::map<unsigned, Group>::iterator it = g_Groups.begin();
    for (; it != g_Groups.end(); ++it)
        it->second.feelings.clear();
}

unsigned __cdecl Reputation::GetID(FixedString<16> const& name)
{
    if (name.length == 0)
        return MISSING_GROUP;
    unsigned id = MakeID(name.data);
    if (FindGroupConst(id) == nullptr)
        return MISSING_GROUP;
    return id;
}

int __cdecl Reputation::GetNickname(FixedString<16>& out, unsigned const& groupID)
{
    Group const* group = FindGroupConst(groupID);
    if (group == nullptr)
        return -1;
    // Out's bytes past the terminator are left as they were.
    char const* src = group->nickname.data;
    unsigned len = (unsigned)strlen(src);
    if (len >= 16)
        len = 15;
    memcpy(out.data, src, len);
    out.data[len] = '\0';
    out.length = len;
    return 0;
}

unsigned __cdecl Reputation::GetName(unsigned groupID)
{
    Group const* group = FindGroupConst(groupID);
    if (group == nullptr)
        return 0;
    return (unsigned)group->idsName;
}

unsigned __cdecl Reputation::GetShortName(unsigned groupID)
{
    Group const* group = FindGroupConst(groupID);
    if (group == nullptr)
        return 0;
    return (unsigned)group->idsShortName;
}

unsigned __cdecl Reputation::GetInfoCard(unsigned groupID)
{
    Group const* group = FindGroupConst(groupID);
    if (group == nullptr)
        return 0;
    return (unsigned)group->idsInfo;
}

unsigned __cdecl Reputation::GroupCount()
{
    return (unsigned)g_Groups.size();
}

void __cdecl Reputation::Enumerate(CRepGroupCB* callback)
{
    // 0631f600. No null test of Callback.
    std::map<unsigned, Group>::const_iterator it = g_Groups.begin();
    for (; it != g_Groups.end(); ++it)
    {
        unsigned const& id = it->first;
        if (callback->Execute(&id) == 0)
            return;
    }
}

int __cdecl Reputation::GetFeelingsTowards(unsigned fromID, unsigned toID, float& out)
{
    if (fromID == MISSING_GROUP || toID == MISSING_GROUP)
    {
        out = 0.0f;
        return 0;
    }

    Group const* from = FindGroupConst(fromID);
    if (from == nullptr)
        return -1;

    Group const* to = FindGroupConst(toID);
    if (to == nullptr)
        return -2;

    out = 0.0f;
    if (fromID == toID)
    {
        out = 1.0f;
        return 0;
    }

    std::map<unsigned, float>::const_iterator it = from->feelings.find(toID);
    if (it != from->feelings.end())
        out = it->second;
    return 0;
}

int __cdecl Reputation::AffectRelation(unsigned const& fromID, unsigned const& toID, float delta)
{
    Group* from = FindGroup(fromID);
    if (from == nullptr)
        return -1;

    // 0631f7a0. Retail checks for an existing Feelings entry FIRST and validates ToId only when
    // there is none: a relation to a group that has since disappeared is still updated in
    // place, not rejected with -2.
    std::map<unsigned, float>::iterator it = from->feelings.find(toID);
    if (it != from->feelings.end())
    {
        // The sum is clamped unrounded (x87); a NaN becomes 1.0.
        double value = (double)delta + (double)it->second;
        if (!(value < 1.0))
            value = 1.0;
        if (-1.0 > value)
            value = -1.0;
        it->second = (float)value;
        return 0;
    }

    if (FindGroupConst(toID) == nullptr)
        return -2;

    // The same clamp (NaN -> 1.0), then a unique insert (FUN_063222f0).
    float value = delta;
    if (!(value < 1.0f))
        value = 1.0f;
    if (-1.0f > value)
        value = -1.0f;
    from->feelings.insert(std::pair<unsigned const, float>(toID, value));
    return 0;
}

bool __cdecl Reputation::IsStoryFaction(unsigned groupID)
{
    EnsureStoryFactionIDs();
    unsigned index = 0;
    for (; index < g_StoryFactionIDs.size(); ++index)
    {
        if (g_StoryFactionIDs[index] == groupID)
            return true;
    }
    return false;
}

void __cdecl Reputation::Set(FixedString<16> const& name, Relation* const rels, unsigned count)
{
    // .text:0631f260.
    unsigned const id = MakeID(name.data);
    std::map<unsigned, Group>::iterator it = g_Groups.find(id);
    if (it != g_Groups.end())
    {
        it->second.feelings.clear();
    }
    else
    {
        // The new group has an EMPTY nickname, not Name. Retail UB: IdsName/IdsInfo/
        // idsShortName (+0x14/+0x18/+0x1c) carry stack garbage into the registry; the port
        // value-initialises them to 0.
        Group record = Group();
        record.nickname.length = 0;
        record.nickname.data[0] = '\0';
        it = g_Groups.insert(std::pair<unsigned const, Group>(id, record)).first;
    }

    // Unique inserts: for a repeated GroupId in Rels the first value wins.
    // Retail UB: the loop at 0631f3b0 has no exit -- after the Count == 0 test it jumps back
    // unconditionally, reading past Rels until the read faults. The port stops after Count
    // entries. Retail's only caller is freelancer's SETGROUPFEELINGS handler (FUN_0053da90),
    // and no server.dll code sends that packet.
    if (count == 0)
        return;
    std::map<unsigned, float>& feelings = it->second.feelings;
    unsigned index = 0;
    for (; index < count; ++index)
        feelings.insert(std::pair<unsigned const, float>(rels[index].groupID, rels[index].feeling));
}
