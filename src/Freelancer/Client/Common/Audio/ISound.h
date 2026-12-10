// Archetype::ISound, the interface every client sound archetype implements.
//
// Two implementations: CClientSoundArch (the [Sound] archetypes of ClientSoundArch.cpp) and
// CVoiceMsg (one line of a voice profile, Voice.h). The sound heap only ever talks to an
// archetype through this interface, which is how the comm HUD hands a CVoiceMsg straight to
// the heap.
//
// Retail: freelancer.exe, Archetype::ISound.

#pragma once

#include <list>
#include <string>

struct IFileSystem;

namespace Archetype
{
    struct ISound
    {
        // The g_SoundManager archetype id: CClientSoundArch answers its lod-linked archetype's,
        // CVoiceMsg its own.
        virtual int GetSmArchID() = 0;
        // CClientSoundArch: its `file =`; CVoiceMsg: the file its profile names for its id.
        virtual char const* GetFileName() = 0;
        // CClientSoundArch: the type bits of its flags; CVoiceMsg: SOUND_SOURCE_VOICE.
        virtual unsigned GetSourceType() = 0;
        // Create the wav on first use and count the reference; answers "has a g_SoundManager
        // id".
        virtual unsigned char Acquire() = 0;
        // Both implementations return the remaining count sign-extended from its 16-bit word.
        virtual int Release() = 0;
        // The reference count.
        virtual int GetUseCount() = 0;
        // Attenuation in dB (signed byte).
        virtual int GetAttenuation() = 0;
        // The near end of the range; CVoiceMsg answers -1.0f.
        virtual float GetRangeMin() = 0;
        // The far end of the range; CVoiceMsg answers -1.0f.
        virtual float GetRangeMax() = 0;
        // CClientSoundArch: flag bit 26 (`streamer =`); CVoiceMsg: false.
        virtual unsigned char IsStreamer() = 0;
        // CClientSoundArch: flag bit 27 (`is_2d =`); CVoiceMsg: true.
        virtual unsigned char Is2d() = 0;
        // CClientSoundArch: a random pitch offset; CVoiceMsg: 0.0f.
        virtual float GetRandomPitch() = 0;
        // CClientSoundArch: resolves the lod link; CVoiceMsg: itself.
        virtual ISound* GetLinked() = 0;
        // CClientSoundArch: flag bit 24 (`pitch_bendable =`); CVoiceMsg: false.
        virtual unsigned char IsPitchBendable() = 0;
        // CClientSoundArch: 0; CVoiceMsg: its signed `priority =`.
        virtual int GetPriority() = 0;
        // CClientSoundArch: CreateID of its nickname; CVoiceMsg: CreateID of its message name.
        // Two archetypes with the same id are the same sound.
        virtual unsigned GetID() = 0;
    };

    // The voice-line archetype interface; it adds nothing to ISound.
    struct IVoiceMsg : ISound
    {
    };

    // The voice-profile interface. Its one implementation is CVoiceProfile (Voice.h). It has
    // no virtual destructor.
    struct IVoice
    {
        // `file =` of one message (ignored once the profile has a .utf).
        virtual void SetSoundFile(unsigned int msgID, char const* file) = 0;
        // The message's sound file ("0x%X" of the id inside a .utf profile).
        virtual char const* GetSoundFile(unsigned int msgID) = 0;
        // The profile's .utf as an IFileSystem, null without one.
        virtual IFileSystem* OpenScriptFileSystem() = 0;
        // The profile id.
        virtual unsigned int GetID() const = 0;
        // IDString::GetString of the id.
        virtual char const* GetName() const = 0;
        // The message by id, null when absent.
        virtual IVoiceMsg* FindMessage(unsigned int msgID) = 0;
        // The `script =` list.
        virtual std::list<std::string>& GetScripts() = 0;
        // Always ""; the one argument is never read.
        virtual char const* GetUnusedString(void* unused) const = 0;
    };
}
