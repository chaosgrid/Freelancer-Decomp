// Client voice archetypes: a voice profile (a named set of spoken lines) and CVoiceMsg, one
// spoken line, which is itself a sound archetype.
//
// The profiles are loaded from the voices= files of freelancer.ini [Data] into a registry keyed
// by CreateID of the nickname and are resolved by nickname. The port uses std::map for the
// registry and its layout is deliberately not retail-compatible.
//
// Retail: freelancer.exe, Client\cmn\Voice.cpp.

#pragma once

#include <list>
#include <map>
#include <string>

#include "Common/FLIDMaker.h"
#include "ISound.h"

struct CVoiceProfile;

// One spoken line of a voice profile. It is a sound archetype itself: the comm HUD hands it to
// the sound heap (PlayClientSoundArch) directly.
struct CVoiceMsg : Archetype::IVoiceMsg
{
private:
    IDString m_ID;            // CreateID(msg)
    int m_SmArchID;            // ISoundManager archetype, -1 when not created
    CVoiceProfile* m_Owner;
    signed char m_Priority;    // `priority =`
    signed char m_Attenuation; // `attenuation =`
    short m_RefCount;

    // The profile's loader fills its messages; the profile names a message by its id.
    friend struct CVoiceProfile;

public:
    CVoiceMsg();

    int GetSmArchID() override { return m_SmArchID; }
    // m_Owner->GetSoundFile(m_ID).
    char const* GetFileName() override;
    unsigned GetSourceType() override { return 2; }
    // Create the wav archetype on first use, ++m_RefCount.
    unsigned char Acquire() override;
    // --m_RefCount, destroy the archetype at 0; returns the signed count.
    int Release() override;
    int GetUseCount() override { return m_RefCount; }
    int GetAttenuation() override { return m_Attenuation; }
    // A voice line has no range: both ends are -1.0f.
    float GetRangeMin() override { return -1.f; }
    float GetRangeMax() override { return -1.f; }
    unsigned char IsStreamer() override { return 0; }
    unsigned char Is2d() override { return 1; }
    float GetRandomPitch() override { return 0.f; }
    Archetype::ISound* GetLinked() override { return this; }
    unsigned char IsPitchBendable() override { return 0; }
    int GetPriority() override { return m_Priority; }
    unsigned GetID() override { return m_ID.ID; }
};

// A voice profile: a named set of spoken lines, each a CVoiceMsg. Callers reach every method
// through Archetype::IVoice (ISound.h), CVoiceMsg::GetFileName and CVoiceMsg::Acquire included.
struct CVoiceProfile : Archetype::IVoice
{
private:
    IDString m_ID;                                  // CreateID(nickname)
    char* m_Name;                                    // StringAlloc(nickname)
    std::map<unsigned int, CVoiceMsg> m_Messages;
    std::list<std::string> m_Scripts;                // `script =`
    std::string m_UTFPath;                           // DATA\AUDIO\<nickname>.utf
    std::map<unsigned int, std::string> m_SoundFiles; // `file =` per msg

public:
    CVoiceProfile();

    // Ignored while m_UTFPath is set.
    void SetSoundFile(unsigned int msgID, char const* file) override;
    // "0x%X" of the msg id when the profile has a .utf.
    char const* GetSoundFile(unsigned int msgID) override;
    // DALib::g_DataFileSystem CreateInstance("FileSystem"/"UTF", m_UTFPath).
    IFileSystem* OpenScriptFileSystem() override;
    unsigned int GetID() const override { return m_ID.ID; }
    // IDString::GetString, i.e. the hex id, not m_Name.
    char const* GetName() const override { return m_ID.GetString(); }
    CVoiceMsg* FindMessage(unsigned int msgID) override;
    // &m_Scripts.
    std::list<std::string>& GetScripts() override { return m_Scripts; }
    // Always ""; the one argument is not read.
    char const* GetUnusedString(void* /*Unused*/) const override { return ""; }

    // Resolve DATA\AUDIO\<m_Name>.utf into m_UTFPath when it exists.
    void ResolveScriptFile();

    // Parse one `voices =` file. Returns the number of profiles added.
    static int LoadClientVoicesINI(char const* fullPath);
};

// Profile by CreateID(nickname), null when unknown.
CVoiceProfile* LookupClientVoice(unsigned int voiceID);

// Drop every profile (WinMain teardown).
void ClearClientVoices();

// The six `$BGCS_*` context tokens are resolved by CCharacterObject::ResolveBgcsContextToken
// (CharacterObject.h), called on the speaking character.
