// Voice data: the voice-line durations ([Voice] / [Sound] of audio\voices_space_male.ini,
// voices_space_female.ini and voices_recognizable.ini) and the voice properties ([mVoiceProp]
// of the same files and of missions\voice_properties.ini).
//
// LoadVoiceLines reads the durations into a table sorted by (voice id, message id);
// FindVoiceLineDuration looks a line up. LoadVoiceProperties fills g_VoiceProperties;
// FindVoiceProperties looks a voice up.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840); the voice properties are TU63.

#pragma once

#include <map>
#include <vector>

class INIReader;

// One [Sound] line, 12 bytes (vector DAT_06fd1ba8..DAT_06fd1bb4), sorted by
// (VoiceId, MsgId) unsigned.
struct VoiceLine
{
    unsigned int voiceID;                                    // +0x00 pub::GetVoiceID of [Voice] nickname
    unsigned int msgID;                                      // +0x04 pub::GetNicknameId of msg
    float duration;                                          // +0x08
};
static_assert(sizeof(VoiceLine) == 0xc, "retail voice line is 12 bytes");

// DAT_06fd1ba8: constructed by LAB_06f5cbf0, freed by the atexit FUN_06f5cc20.
extern std::vector<VoiceLine> g_VoiceLines;

// FUN_06f67840: append this file's lines, re-sort the table, return its size.
int __cdecl LoadVoiceLines(INIReader* reader);
// FUN_06f67780: the duration of (VoiceId, MsgId), or -1.0f.
float __cdecl FindVoiceLineDuration(unsigned int const* voiceID, unsigned int const* msgID);

// ---------------------------------------------------------------------------------------
// TU63 -- voice properties (missions\voice_properties.ini and the audio\voices_*.ini files).
// DAT_06fd3d90: vector of 0x1c-byte records, static init LAB_06fa66e0, atexit FUN_06fa6710
// (record dtor FUN_06fa6d20).
// The vector is defined in RandomMissionGen.cpp.
// ---------------------------------------------------------------------------------------
// The gender bits of VoiceProperties::Flags ("gender = male / female" of voice_properties.ini).
enum VoiceGender : unsigned int
{
    VOICE_GENDER_MALE = 0x1,
    VOICE_GENDER_FEMALE = 0x2
};

struct VoiceProperties                             // retail 0x1c bytes
{
    unsigned int m_VoiceID;                           // +0x00 pub::GetVoiceID("voice")
    unsigned int m_Flags;                             // +0x04 gender: male 1, female 2;
                                                    //       supports_roles: combat_lev_1 0x4000,
                                                    //       combat_lev_2 0x4, combat_lev_3 0xc004,
                                                    //       scan 0x8, hail_hailee 0x10,
                                                    //       hail_dock 0x20, dockrequest_dock 0x40,
                                                    //       dockrequest_docker 0x80, behavior 0x100,
                                                    //       misc_chatter 0x200, fidget 0x400,
                                                    //       combat_dock 0x800,
                                                    //       random_mission_ship 0x1000,
                                                    //       mission_commission 0x2000
    std::map<unsigned int, int> m_PermutationCounts;  // +0x08 nickname id -> permutation count

    int GetPermutationCount(unsigned int const* nicknameID) const;              // FUN_06fa6de0
    bool SupportsRoles(unsigned int mask) const;                                // FUN_06fa6e30
};

extern std::vector<VoiceProperties> g_VoiceProperties;

void __cdecl LoadVoiceProperties(INIReader* reader);                            // FUN_06fa6760
VoiceProperties* __cdecl FindVoiceProperties(unsigned int const* voiceID);      // FUN_06fa6e50
