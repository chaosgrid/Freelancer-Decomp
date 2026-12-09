// Client voice archetypes: a voice profile (a named set of spoken lines) and VoiceMsg, one
// spoken line, which is itself a sound archetype.
//
// The profiles are loaded from the voices= files of freelancer.ini [Data] into a registry keyed
// by CreateID of the nickname and are resolved by nickname. The port uses std::map for the
// registry and its layout is deliberately not retail-compatible.
//
// RTTI: Archetype::IVoice (pure base) implemented by VoiceProfile (vtable 005cad10 / 005cacec);
// Archetype::IVoiceMsg implemented by VoiceMsg (vtable 005cabfc).
//
// Retail: freelancer.exe, Client\cmn\Voice.cpp.

#pragma once

// FUN_00430b00 loads the `voices =` files listed in freelancer.ini [Data]; FUN_00430ab0
// resolves a profile by CreateID(nickname); FUN_00431850 clears the registry on engine
// shutdown. Retail's registry is the VC6 std::map at DAT_00667e18 (head DAT_00667e1c, size
// DAT_00667e28).

#include <list>
#include <map>
#include <string>

#include "Common/FLIDMaker.h"
#include "ISound.h"

struct CVoiceProfile;

// VoiceMsg — retail object 0x14 bytes, vtable 005cabfc (the 15 slots of Archetype::ISound, via
// Archetype::IVoiceMsg; RTTI in ISound.h). It IS a sound archetype: HUD_Comm hands it
// to the sound heap FUN_00428680 directly.
// FUN_004311d0 is the default ctor; FUN_00431690 copies +4..+0x13.
struct CVoiceMsg : Archetype::IVoiceMsg
{
private:
    IDString m_ID;            // +0x04 CreateID(msg)
    int m_SmArchID;            // +0x08 ISoundManager archetype, -1 when not created
    CVoiceProfile* m_Owner;
    signed char m_Priority;    // +0x10 `Priority =`
    signed char m_Attenuation; // +0x11 `attenuation =`
    short m_RefCount;

    // The profile's loader fills its messages; the profile names a message by its id.
    friend struct CVoiceProfile;

public:
    CVoiceMsg();

    int GetSmArchID() override { return m_SmArchID; }
    // Owner->GetSoundFile(Id).
    char const* GetFileName() override;
    unsigned GetSourceType() override { return 2; }
    // Create the wav archetype on first use, ++RefCount.
    unsigned char Acquire() override;
    // --RefCount, destroy archetype at 0; returns the signed count.
    int Release() override;
    int GetUseCount() override { return m_RefCount; }
    int GetAttenuation() override { return m_Attenuation; }
    // slots 7/8 LAB_004312c0 (DAT_005c7500).
    float GetRangeMin() override { return -1.f; }
    float GetRangeMax() override { return -1.f; }
    unsigned char IsStreamer() override { return 0; }
    unsigned char Is2d() override { return 1; }
    float GetRandomPitch() override { return 0.f; }
    Archetype::ISound* GetLinked() override { return this; }
    unsigned char IsPitchBendable() override { return 0; }
    int GetPriority() override { return m_Priority; }
};

// VoiceProfile — retail object 0x50 bytes, vtable 005cacec (the 8 slots of Archetype::IVoice,
// ISound.h). Retail callers reach every method through that table (e.g. VoiceMsg
// slot 1 LAB_00431200 calls the owner's slot 1, slot 3 FUN_00431220 its slot 2).
struct CVoiceProfile : Archetype::IVoice
{
private:
    IDString m_ID;                                  // +0x04 CreateID(nickname)
    char* m_Name;                                    // +0x08 StringAlloc(nickname)
    std::map<unsigned int, CVoiceMsg> m_Messages;
    std::list<std::string> m_Scripts;                // +0x20 `script =`
    std::string m_UTFPath;                           // +0x2C DATA\AUDIO\<nickname>.utf
    std::map<unsigned int, std::string> m_SoundFiles; // +0x3C `file =` per msg

public:
    CVoiceProfile();

    // Ignored while m_UTFPath is set.
    void SetSoundFile(unsigned int msgID, char const* file) override;
    // "0x%X" of the msg id when the profile has a .utf.
    char const* GetSoundFile(unsigned int msgID) override;
    // DALib::g_Data CreateInstance("FileSystem"/"UTF", m_UTFPath).
    IFileSystem* OpenScriptFileSystem() override;
    unsigned int GetID() const override { return m_ID.ID; }
    // ID_String::get_string, i.e. the hex id, not Name.
    char const* GetName() const override { return m_ID.GetString(); }
    CVoiceMsg* FindMessage(unsigned int msgID) override;
    // &Scripts.
    std::list<std::string>& GetScripts() override { return m_Scripts; }
    // Always ""; RET 4, the one argument is not read.
    char const* GetUnusedString(void* /*Unused*/) const override { return ""; }

    // Resolve DATA\AUDIO\<Name>.utf into m_UTFPath when it exists.
    void ResolveScriptFile();

    // FUN_00430b00 — parse one `voices =` file. Returns the number of profiles added.
    static int LoadClientVoicesINI(char const* fullPath);
};

// Profile by CreateID(nickname), null when unknown.
CVoiceProfile* LookupClientVoice(unsigned int voiceID);

// Drop every profile (WinMain teardown).
void ClearClientVoices();

// FUN_00445720 (the six `$BGCS_*` context tokens) is FCharacterObject::ResolveBgcsContextToken
// (CharacterObject.h), called on the speaking character.
