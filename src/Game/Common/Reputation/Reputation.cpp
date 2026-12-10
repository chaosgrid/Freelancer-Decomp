// The reputation system: the faction group registry, the feelings between groups and their save
// and load.
//
// Startup / Shutdown load and free the groups; GetID, GetNickname and GetName look a group up;
// LoadFeelings, Save and the feelings setters keep the group-to-group attitudes. The per-object
// vibe store is in Vibe.cpp, the costume database in CostumeDescriptions.cpp.
//
// Retail: Common.dll, Common\Reputation.cpp.

#include "Common/Reputation.h"
#include "ReputationInternal.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Server/ISave.h"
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

// Helpers local to this file.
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
} // namespace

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

// Helpers local to this file.
namespace
{
    void ClearTString(FixedString<16>& dest)
    {
        dest.Clear();
        unsigned index = 1;
        for (; index < 16; ++index)
            dest.Data[index] = '\0';
    }

    void CopyTString(FixedString<16>& dest, char const* src)
    {
        ClearTString(dest);
        if (src == nullptr)
            return;

        unsigned len = 0;
        while (src[len] != '\0' && len < 15)
        {
            dest.Data[len] = src[len];
            len += 1;
        }
        dest.Data[len] = '\0';
        dest.Length = len;
    }

    Group* FindGroup(unsigned groupID)
    {
        std::map<unsigned, Group>::iterator it = g_Groups.find(groupID);
        if (it == g_Groups.end())
            return nullptr;
        return &it->second;
    }


    // One `rep` value of LoadFeelings, which the original has inline.
    void ReadRepValue(Group& group, INIReader& reader)
    {
        // A unique insert: a group already in the map keeps its first value.
        FixedString<16> otherName;
        CopyTString(otherName, reader.GetValueString(1));
        unsigned otherID = (unsigned)MakeID(otherName.Data);
        float feeling = reader.GetValueFloat(0);
        group.Feelings.insert(std::pair<unsigned const, float>(otherID, feeling));
    }

    void ReadGroupBlock(INIReader& reader)
    {
        FixedString<16> name;
        ClearTString(name);
        reader.ReadValue();
        CopyTString(name, reader.GetValueString());
        unsigned id = MakeID(name.Data);

        // Unique insert of an empty record; an existing group keeps its feelings. The
        // original's stack record leaves the three ids uninitialised, but all are overwritten
        // below on every path.
        Group& group = g_Groups[id];
        group.Nickname = name;

        reader.ReadValue();
        group.IDsName = (int)reader.GetValueFloat(0);

        reader.ReadValue();
        if (reader.IsValue("ids_info"))
            group.IDsInfo = (int)reader.GetValueFloat(0);
        else
            group.IDsInfo = 0;

        reader.ReadValue();
        if (reader.IsValue("ids_short_name"))
            group.IDsShortName = (int)reader.GetValueFloat(0);
        else
            group.IDsShortName = 0;

        // Startup reads no `rep` values: feelings come from Reputation::LoadFeelings (the
        // server's load of the initial world / save game) and Reputation::Set.
    }
} // namespace

// Retail: 0x0631e9a0
bool __cdecl Reputation::Startup(char const* path)
{
    // No null check of path.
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

// Retail: 0x0631e8e0
void __cdecl Reputation::Shutdown()
{
    // The group registry only; the story-faction id list is left as it is.
    g_Groups.clear();
}

// Retail: 0x0631eef0
void __cdecl Reputation::Save(ISave* writer)
{
    // No null check on writer.
    std::map<unsigned, Group>::const_iterator it = g_Groups.begin();
    for (; it != g_Groups.end(); ++it)
    {
        Group const& group = it->second;
        writer->WriteSection("Group");
        writer->WriteString("nickname", group.Nickname.Data);

        std::map<unsigned, float>::const_iterator feelIt = group.Feelings.begin();
        for (; feelIt != group.Feelings.end(); ++feelIt)
        {
            // For a stale relation (the id no longer names a group) the original prints the
            // uninitialised value of the map's head node; here the nickname is an empty string
            // and the line is still written.
            Group const* other = FindGroupConst(feelIt->first);
            char const* otherNick = (other != nullptr) ? other->Nickname.Data : "";
            char buffer[260];
            _snprintf_s(buffer, sizeof(buffer), _TRUNCATE, "%g, %s",
                        (double)feelIt->second, otherNick);
            writer->WriteString("rep", buffer);
        }
    }
}

// Retail: 0x0631efe0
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
        unsigned id = MakeID(name.Data);
        // The original does not test find() against end(), so an unknown group's `rep` lines go
        // into the head node's uninitialised map; here the lines are skipped.
        Group* group = FindGroup(id);
        if (group == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: [Group] %s names no group of the [Data] groups file "
                  "(initialworld.ini); its rep lines are ignored\n",
                  g_ReputationSource, __LINE__, reader.GetFileName(), name.Data);
        }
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

        // The name printed is the found record's nickname, which differs from name when two
        // nicknames share a 16-bit MakeID. name.Data only stands in for the unknown group above.
        char const* groupNick = (group != nullptr) ? group->Nickname.Data : name.Data;
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: FACTION: save game has corrupted reputation data for group "
              "%s, please re-create the savegame",
              g_ReputationSource, 0x10e, groupNick);
    }
}

// Retail: 0x0631f160
void __cdecl Reputation::FreeFeelings()
{
    std::map<unsigned, Group>::iterator it = g_Groups.begin();
    for (; it != g_Groups.end(); ++it)
        it->second.Feelings.clear();
}

// Retail: 0x0631f3f0
unsigned __cdecl Reputation::GetID(FixedString<16> const& name)
{
    if (name.Length == 0)
        return MISSING_GROUP;
    unsigned id = MakeID(name.Data);
    if (FindGroupConst(id) == nullptr)
        return MISSING_GROUP;
    return id;
}

// Retail: 0x0631f460
int __cdecl Reputation::GetNickname(FixedString<16>& out, unsigned const& groupID)
{
    Group const* group = FindGroupConst(groupID);
    if (group == nullptr)
        return -1;
    // out's bytes past the terminator are left as they were.
    char const* src = group->Nickname.Data;
    unsigned len = (unsigned)strlen(src);
    if (len >= 16)
        len = 15;
    memcpy(out.Data, src, len);
    out.Data[len] = '\0';
    out.Length = len;
    return 0;
}

unsigned __cdecl Reputation::GetName(unsigned groupID)
{
    Group const* group = FindGroupConst(groupID);
    if (group == nullptr)
        return 0;
    return (unsigned)group->IDsName;
}

// Retail: 0x0631f550
unsigned __cdecl Reputation::GetShortName(unsigned groupID)
{
    Group const* group = FindGroupConst(groupID);
    if (group == nullptr)
        return 0;
    return (unsigned)group->IDsShortName;
}

// Retail: 0x0631f5a0
unsigned __cdecl Reputation::GetInfoCard(unsigned groupID)
{
    Group const* group = FindGroupConst(groupID);
    if (group == nullptr)
        return 0;
    return (unsigned)group->IDsInfo;
}

// Retail: 0x0631f5f0
unsigned __cdecl Reputation::GroupCount()
{
    return (unsigned)g_Groups.size();
}

// Retail: 0x0631f600
void __cdecl Reputation::Enumerate(CRepGroupCB* callback)
{
    // No null test of callback.
    std::map<unsigned, Group>::const_iterator it = g_Groups.begin();
    for (; it != g_Groups.end(); ++it)
    {
        unsigned const& id = it->first;
        if (callback->Execute(&id) == 0)
            return;
    }
}

// Retail: 0x0631f670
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

    std::map<unsigned, float>::const_iterator it = from->Feelings.find(toID);
    if (it != from->Feelings.end())
        out = it->second;
    return 0;
}

// Retail: 0x0631f7a0
int __cdecl Reputation::AffectRelation(unsigned const& fromID, unsigned const& toID, float delta)
{
    Group* from = FindGroup(fromID);
    if (from == nullptr)
        return -1;

    // An existing Feelings entry is looked up first and toID is validated only when there is
    // none: a relation to a group that has since disappeared is still updated in place, not
    // rejected with -2.
    std::map<unsigned, float>::iterator it = from->Feelings.find(toID);
    if (it != from->Feelings.end())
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

    // The same clamp (NaN -> 1.0), then a unique insert.
    float value = delta;
    if (!(value < 1.0f))
        value = 1.0f;
    if (-1.0f > value)
        value = -1.0f;
    from->Feelings.insert(std::pair<unsigned const, float>(toID, value));
    return 0;
}

// Retail: 0x0631f910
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

// Retail: 0x0631f260
void __cdecl Reputation::Set(FixedString<16> const& name, Relation* const rels, unsigned count)
{
    unsigned const id = MakeID(name.Data);
    std::map<unsigned, Group>::iterator it = g_Groups.find(id);
    if (it != g_Groups.end())
    {
        it->second.Feelings.clear();
    }
    else
    {
        // The new group has an empty nickname, not name. The original carries uninitialised
        // IDsName, IDsInfo and IDsShortName into the registry; here they start at 0.
        Group record = Group();
        record.Nickname.Clear();
        it = g_Groups.insert(std::pair<unsigned const, Group>(id, record)).first;
    }

    // Unique inserts: for a repeated GroupID in rels the first value wins.
    // The original loop has no exit: after the count == 0 test it reads on past rels until the
    // read faults; here it stops after count entries. The only caller is Freelancer's
    // SETGROUPFEELINGS handler, and no server code sends that packet.
    if (count == 0)
        return;
    std::map<unsigned, float>& feelings = it->second.Feelings;
    unsigned index = 0;
    for (; index < count; ++index)
        feelings.insert(std::pair<unsigned const, float>(rels[index].GroupID, rels[index].Feeling));
}
