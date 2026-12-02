// Loader and lookup of the voice-line duration table declared in Voices.h.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840).

#include "Comms/Voices.h"

#include "Core/ContentSort.h"   // ContentSort (the VC6 std::sort of LoadVoiceLines)
#include "Common/INIReader.h"
#include "Server/Pub.h"

#include <algorithm>

std::vector<VoiceLine> g_VoiceLines;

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
}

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
