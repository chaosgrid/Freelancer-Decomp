// Voice data: the voice-line durations ([Voice] / [Sound] of audio\voices_space_male.ini,
// voices_space_female.ini and voices_recognizable.ini) and the voice properties ([mVoiceProp]
// of the same files and of missions\voice_properties.ini).
//
// LoadVoiceLines reads the durations into a table sorted by (voice id, message id);
// FindVoiceLineDuration looks a line up. LoadVoiceProperties fills g_VoiceProperties;
// FindVoiceProperties looks a voice up.
//
// Retail: Content.dll.

#pragma once

#include <map>
#include <vector>

class INIReader;

// One [Sound] line of the duration table, sorted by (VoiceID, MsgID) unsigned.
struct VoiceLine
{
    unsigned int VoiceID;                                    // pub::GetVoiceID of [Voice] nickname
    unsigned int MsgID;                                      // pub::GetNicknameID of msg
    float Duration;
};

// The voice-line durations of every loaded file.
extern std::vector<VoiceLine> g_VoiceLines;

// Append this file's lines, re-sort the table, return its size.
int __cdecl LoadVoiceLines(INIReader* reader);
// The duration of (voiceID, msgID), or -1.0f.
float __cdecl FindVoiceLineDuration(unsigned int const* voiceID, unsigned int const* msgID);

// ---------------------------------------------------------------------------------------
// Voice properties (missions\voice_properties.ini and the audio\voices_*.ini files).
// The vector is defined in RandomMissionGen.cpp.
// ---------------------------------------------------------------------------------------
// The gender bits of VoiceProperties::Flags ("gender = male / female" of voice_properties.ini).
enum VoiceGender : unsigned int
{
    VOICE_GENDER_MALE = 0x1,
    VOICE_GENDER_FEMALE = 0x2
};

struct VoiceProperties
{
    unsigned int VoiceID;                           // pub::GetVoiceID("voice")
    // VoiceGender bits (gender) and VoiceRole bits (supports_roles).
    unsigned int Flags;
    std::map<unsigned int, int> PermutationCounts;  // nickname id -> permutation count

    int GetPermutationCount(unsigned int const* nicknameID) const;
    bool SupportsRoles(unsigned int mask) const;
};

extern std::vector<VoiceProperties> g_VoiceProperties;

void __cdecl LoadVoiceProperties(INIReader* reader);
VoiceProperties* __cdecl FindVoiceProperties(unsigned int const* voiceID);
