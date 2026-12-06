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
    CVoiceProfile* m_Owner;    // +0x0C
    signed char m_Priority;    // +0x10 `Priority =`
    signed char m_Attenuation; // +0x11 `attenuation =`
    short m_RefCount;          // +0x12

    // The profile's loader fills its messages; the profile names a message by its id.
    friend struct CVoiceProfile;

public:
    CVoiceMsg();

    // slot 0 LAB_0042adc0.
    int GetSmArchID() override { return m_SmArchID; }
    // slot 1 LAB_00431200 — Owner->GetSoundFile(Id).
    char const* GetFileName() override;
    // slot 2 LAB_00517320.
    unsigned GetSourceType() override { return 2; }
    // slot 3 FUN_00431220 — create the wav archetype on first use, ++RefCount.
    unsigned char Acquire() override;
    // slot 4 FUN_00431260 — --RefCount, destroy archetype at 0; returns the signed count.
    int Release() override;
    // slot 5 LAB_004312a0.
    int GetUseCount() override { return m_RefCount; }
    // slot 6 LAB_004312b0.
    int GetAttenuation() override { return m_Attenuation; }
    // slots 7/8 LAB_004312c0 (DAT_005c7500).
    float GetRangeMin() override { return -1.f; }
    float GetRangeMax() override { return -1.f; }
    // slot 9 FUN_0044fd00.
    unsigned char IsStreamer() override { return 0; }
    // slot 10 FUN_004b6c50.
    unsigned char Is2d() override { return 1; }
    // slot 11 LAB_004312d0.
    float GetRandomPitch() override { return 0.f; }
    // slot 12 FUN_0043d950.
    Archetype::ISound* GetLinked() override { return this; }
    // slot 13 FUN_0044fd00.
    unsigned char IsPitchBendable() override { return 0; }
    // slot 14 LAB_00431210.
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
    std::map<unsigned int, CVoiceMsg> m_Messages;    // +0x0C
    std::list<std::string> m_Scripts;                // +0x20 `script =`
    std::string m_UTFPath;                           // +0x2C DATA\AUDIO\<nickname>.utf
    std::map<unsigned int, std::string> m_SoundFiles; // +0x3C `file =` per msg

public:
    CVoiceProfile();

    // slot 0 LAB_00431410 — ignored while m_UTFPath is set.
    void SetSoundFile(unsigned int msgID, char const* file) override;
    // slot 1 LAB_004314e0 — "0x%X" of the msg id when the profile has a .utf.
    char const* GetSoundFile(unsigned int msgID) override;
    // slot 2 LAB_00431590 — DALib::g_Data CreateInstance("FileSystem"/"UTF", m_UTFPath).
    IFileSystem* OpenScriptFileSystem() override;
    // slot 3 LAB_004313f0.
    unsigned int GetID() const override { return m_ID.m_ID; }
    // slot 4 LAB_00431400 — ID_String::get_string, i.e. the hex id, not Name.
    char const* GetName() const override { return m_ID.GetString(); }
    // slot 5 LAB_00431630.
    CVoiceMsg* FindMessage(unsigned int msgID) override;
    // slot 6 LAB_00431680 — &Scripts.
    std::list<std::string>& GetScripts() override { return m_Scripts; }
    // slot 7 LAB_00431580 — always ""; RET 4, the one argument is not read.
    char const* GetUnusedString(void* /*Unused*/) const override { return ""; }

    // FUN_004312e0 — resolve DATA\AUDIO\<Name>.utf into m_UTFPath when it exists.
    void ResolveScriptFile();

    // FUN_00430b00 — parse one `voices =` file. Returns the number of profiles added.
    static int LoadClientVoicesINI(char const* fullPath);
};

// FUN_00430ab0 — profile by CreateID(nickname), null when unknown.
CVoiceProfile* LookupClientVoice(unsigned int voiceID);

// FUN_00431850 — drop every profile (WinMain teardown).
void ClearClientVoices();

// FUN_00445720 (the six `$BGCS_*` context tokens) is FCharacterObject::ResolveBgcsContextToken
// (CharacterObject.h), called on the speaking character.
