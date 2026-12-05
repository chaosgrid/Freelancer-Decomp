// Loaders and lookups of the voice-line duration table and of the voice properties declared
// in Voices.h.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840); the voice properties are TU63
// (FUN_06fa6760..FUN_06fa6e50).

#include "Voices.h"

#include "Gcs.h"            // VoiceRole (VOICE_ROLE_*)
#include "Core/Sort.h"   // ContentSort (the VC6 std::sort of LoadVoiceLines)
#include "Common/INIReader.h"
#include "Server/Pub.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <utility>

std::vector<VoiceLine> g_VoiceLines;

// Helpers local to this file.
namespace
{
    // The ordering inlined in FUN_06f67840's sort (06f67b3d) and FUN_06f67780's search
    // (06f677e0): VoiceId first, then MsgId, both unsigned.
    bool VoiceLineLess(VoiceLine const& left, VoiceLine const& right)
    {
        if (left.voiceID < right.voiceID)
            return true;
        if (left.voiceID > right.voiceID)
            return false;
        return left.msgID < right.msgID;
    }
} // namespace

// FUN_06f67840.
int __cdecl LoadVoiceLines(INIReader* reader)
{
    // Zeroed once per call and kept across sections.
    unsigned int voiceID = 0;

    while (reader->ReadHeader())
    {
        if (reader->IsHeader("Voice"))
        {
            while (reader->ReadValue())
            {
                if (reader->IsValue("nickname"))
                    pub::GetVoiceID(voiceID, reader->GetValueString());
            }
        }
        else if (reader->IsHeader("Sound"))
        {
            unsigned int msgID = 0;
            double duration = -1.0;
            while (reader->ReadValue())
            {
                if (reader->IsValue("msg"))
                    msgID = pub::GetNicknameID(reader->GetValueString());
                else if (reader->IsValue("duration"))
                    duration = reader->GetValueFloat(0);
            }

            // DAT_06fb78f0 (-1.0): only equal skips; unordered inserts.
            if (!(duration == -1.0))
            {
                VoiceLine line;
                line.voiceID = voiceID;
                line.msgID = msgID;
                line.duration = (float)duration;
                g_VoiceLines.insert(g_VoiceLines.end(), 1, line);              // FUN_06f6f3e0
            }
        }
    }

    // The VC6 std::sort (ContentSort; _Sort FUN_06f6b140), so equal keys keep retail's order.
    ContentSort(g_VoiceLines.data(), g_VoiceLines.data() + g_VoiceLines.size(), VoiceLineLess);
    return (int)g_VoiceLines.size();
}

// FUN_06f67780: lower_bound, then an exact-key check.
float __cdecl FindVoiceLineDuration(unsigned int const* voiceID, unsigned int const* msgID)
{
    VoiceLine key;
    key.voiceID = *voiceID;
    key.msgID = *msgID;
    key.duration = 0.0f;
    std::vector<VoiceLine>::iterator it =
        std::lower_bound(g_VoiceLines.begin(), g_VoiceLines.end(), key, VoiceLineLess);
    if (it != g_VoiceLines.end() && key.msgID == it->msgID && key.voiceID == it->voiceID)
        return it->duration;
    return -1.0f;                                                             // DAT_06fb5e84
}

// ---------------------------------------------------------------------------------------
// TU63 -- voice properties (g_VoiceProperties is defined in RandomMissionGen.cpp)
// ---------------------------------------------------------------------------------------

// FUN_06fa6760 -- [mVoiceProp] sections; called by LoadContentGameTables (FUN_06efe300) for
// audio\voices_space_male.ini, voices_space_female.ini, voices_recognizable.ini and
// missions\voice_properties.ini.
void __cdecl LoadVoiceProperties(INIReader* reader)
{
    // One GetVoiceID out-slot for all sections.
    unsigned int voiceID = 0;

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("mVoiceProp"))
            continue;

        // The record being filled -- an existing element, or a heap record (operator new
        // 0x1c) that is copied in at the end of the section and freed.
        VoiceProperties* record = nullptr;
        std::unique_ptr<VoiceProperties> fresh;
        bool existing = false;

        while (reader->ReadValue())
        {
            if (reader->IsValue("voice"))
            {
                pub::GetVoiceID(voiceID, reader->GetValueString());
                VoiceProperties* found = nullptr;
                for (std::vector<VoiceProperties>::iterator it = g_VoiceProperties.begin();
                     it != g_VoiceProperties.end(); ++it)
                {
                    if (it->m_VoiceID == voiceID)
                    {
                        found = &*it;
                        break;
                    }
                }
                if (found != nullptr)
                {
                    existing = true;
                    record = found;
                }
                else
                {
                    fresh.reset(new VoiceProperties());
                    fresh->m_VoiceID = 0;
                    fresh->m_Flags = 0;
                    record = fresh.get();
                }
                record->m_VoiceID = voiceID;
            }
            else if (reader->IsValue("gender"))
            {
                // "male" is compared case-insensitively, "female" case-sensitively.
                char const* value = reader->GetValueString();
                if (_stricmp(value, "male") == 0)
                    record->m_Flags |= VOICE_GENDER_MALE;
                else if (strcmp(value, "female") == 0)
                    record->m_Flags |= VOICE_GENDER_FEMALE;
            }
            else if (reader->IsValue("supports_roles"))
            {
                // Compared case-sensitively.
                for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                {
                    char const* role = reader->GetValueString(index);
                    if (strcmp(role, "combat_lev_1") == 0)
                        record->m_Flags |= VOICE_ROLE_COMBAT_LEV_1;
                    else if (strcmp(role, "combat_lev_2") == 0)
                        record->m_Flags |= VOICE_ROLE_COMBAT_LEV_2;
                    else if (strcmp(role, "combat_lev_3") == 0)
                        record->m_Flags |= VOICE_ROLE_COMBAT_LEV_3;
                    else if (strcmp(role, "scan") == 0)
                        record->m_Flags |= VOICE_ROLE_SCAN;
                    else if (strcmp(role, "hail_hailee") == 0)
                        record->m_Flags |= VOICE_ROLE_HAIL_HAILEE;
                    else if (strcmp(role, "hail_dock") == 0)
                        record->m_Flags |= VOICE_ROLE_HAIL_DOCK;
                    else if (strcmp(role, "dockrequest_dock") == 0)
                        record->m_Flags |= VOICE_ROLE_DOCKREQUEST_DOCK;
                    else if (strcmp(role, "dockrequest_docker") == 0)
                        record->m_Flags |= VOICE_ROLE_DOCKREQUEST_DOCKER;
                    else if (strcmp(role, "behavior") == 0)
                        record->m_Flags |= VOICE_ROLE_BEHAVIOR;
                    else if (strcmp(role, "misc_chatter") == 0)
                        record->m_Flags |= VOICE_ROLE_MISC_CHATTER;
                    else if (strcmp(role, "fidget") == 0)
                        record->m_Flags |= VOICE_ROLE_FIDGET;
                    else if (strcmp(role, "combat_dock") == 0)
                        record->m_Flags |= VOICE_ROLE_COMBAT_DOCK;
                    else if (strcmp(role, "random_mission_ship") == 0)
                        record->m_Flags |= VOICE_ROLE_RANDOM_MISSION_SHIP;
                    else if (strcmp(role, "mission_commission") == 0)
                        record->m_Flags |= VOICE_ROLE_MISSION_COMMISSION;
                }
            }
            else if (reader->IsValue("permutation_count"))
            {
                // Unique insert: an existing key is kept.
                unsigned int key = pub::GetNicknameID(reader->GetValueString(0));
                int count = reader->GetValueInt(1);
                record->m_PermutationCounts.insert(std::make_pair(key, count));
            }
        }

        // The record is dereferenced unconditionally, as in retail (a section without a
        // "voice" key has none).
        if (!existing)
            g_VoiceProperties.insert(g_VoiceProperties.end(), *record);
    }
}

// FUN_06fa6de0; callers in GCS.
int VoiceProperties::GetPermutationCount(unsigned int const* nicknameID) const
{
    std::map<unsigned int, int>::const_iterator it = m_PermutationCounts.find(*nicknameID);
    if (it == m_PermutationCounts.end())
        return 0;
    return it->second;
}

// FUN_06fa6e30; callers in GCS TU25, TU38, TU48.
bool VoiceProperties::SupportsRoles(unsigned int mask) const
{
    return (m_Flags & mask) == mask;
}

// FUN_06fa6e50; callers in GCS TU25, TU38, TU48.
VoiceProperties* __cdecl FindVoiceProperties(unsigned int const* voiceID)
{
    for (std::vector<VoiceProperties>::iterator it = g_VoiceProperties.begin();
         it != g_VoiceProperties.end(); ++it)
    {
        if (it->m_VoiceID == *voiceID)
            return &*it;
    }
    return nullptr;
}
