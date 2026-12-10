// CThornSound, CThornPlayerEngineSound and CThornSoundReference: the objects SOUND entities of
// a Thorn script are bound to.
//
// Retail: freelancer.exe, Client\Gf\ScriptSound.cpp.

#pragma once

// A CThornSound plays one sound archetype, a voice line of a speaking character
// ("VoiceProfile..." templates) or the room's background music / ambience
// ("BackgroundMusic" / "BackgroundAmbient"). Streamed archetypes are started by the owning
// script's event list (GFScript::PlayStreamedSoundEvent); the others straight through the
// client sound heap (PlayClientSoundArch). RefreshSound re-applies attenuation, pan and
// position to the playing handle; the Gf fade (GetClientAudioFade, SoundConfig.h) is added only
// for a non-background sound whose script asked for it (m_UseScriptFade).
//
// A CThornPlayerEngineSound drives the Gf CObjectShip's engine sound; a CThornSoundReference
// forwards to a CThornSound another script created.

#include "EngBase/IEngineInstance.h"
#include "Common/Csys.h"
#include "ThornComponent.h"

struct CCharacterObject;
struct ISoundSource;
namespace Archetype
{
    struct ISound;
}

// The mask bits of ISoundControl::SetAudioProps / GetAudioProps (CThornSound::SetAudioProps /
// GetAudioProps): bit i selects props8[i].
enum ThornAudioProp
{
    THORN_AUDIO_ATTENUATION = 0x01,
    THORN_AUDIO_PAN = 0x02,
    THORN_AUDIO_MIN_DISTANCE = 0x04,
    THORN_AUDIO_MAX_DISTANCE = 0x08,
    THORN_AUDIO_CONE_INSIDE_ANGLE = 0x10,
    THORN_AUDIO_CONE_OUTSIDE_ANGLE = 0x20,
    THORN_AUDIO_CONE_OUTSIDE_ATTENUATION = 0x40,
    THORN_AUDIO_REVERB_MIX = 0x80
};

struct CThornSound : CThornComponent
{
    CThornSound(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);
    ~CThornSound() override;

    // The template: background music / ambience take the global source, anything else (not a
    // voice line) its sound archetype. Caller: GFScript::SpawnSound.
    void BindTemplate(char const* inTemplate, unsigned char inVoice);
    // MallocStrcpy of the speaker unless it is null.
    void SetSpeaker(char const* inSpeaker);
    void SetSpatial(unsigned char inSpatial);
    // True for a voice line with m_HoldScript set whose handle's IsFinished answers true.
    // Caller: GFScript::GetSoundTailMs.
    bool IsHoldingScript() const;

    // ICompoundControl
    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    // ISoundControl
    Genresult DACOM_API StartSound(void* desc, int timeMs) override;
    Genresult DACOM_API StopSound(void* desc) override;
    Genresult DACOM_API SetAttenuation(float attenuation) override;
    Genresult DACOM_API SetPan(float pan) override;
    Genresult DACOM_API GetAttenuation(float* outAttenuation) override;
    Genresult DACOM_API GetPan(float* outPan) override;
    Genresult DACOM_API SetAudioProps(float const* props8, int mask) override;
    Genresult DACOM_API GetAudioProps(float* props8, int mask) override;

    // IGeoTransformControl
    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    // CThornComponent
    void SetSpawnTable(CThornComponent** table, int count) override;
    InstanceIndex GetEngineInstance() override;
    void RefreshSound() override;
    bool IsBackgroundSound() override;

    Archetype::ISound* GetArch() const { return m_Arch; }
    void SetUseScriptFade(unsigned char value) { m_UseScriptFade = value; }

private:
    char* m_Template;                // malloc'd template (the "VoiceProfile" prefix cut off)
    char* m_Speaker;                 // malloc'd "speaker" user property of a voice line
    unsigned char m_Voice;
    unsigned char m_Spatial;        // the entity's Flags bit 1
    unsigned char m_Ambient;        // "BackgroundAmbient"
    unsigned char m_Music;          // "BackgroundMusic"
    // The line's remaining time holds the script (IsHoldingScript); ResolveVoice writes 0 for
    // the base / faction tokens and "$BGCS_Trent_", 1 for "$BGCS_Faction_Rebuff_*".
    unsigned char m_HoldScript;
    Archetype::ISound* m_Arch;                    // the archetype (or CVoiceMsg) to play, or null
    ISoundSource* m_Handle;          // the playing source, or null
    unsigned char m_UseScriptFade;  // the owning script's m_SoundsUseFade, set by the spawn
    float m_Attenuation;             // audio prop 0 (dB)
    float m_Pan;                     // audio prop 1
    // Audio props 2..7, ThornAudio8's dmin / dmax / ain / aout / atout / rmix (the Thorn
    // script keys). Stored and handed back only; nothing here applies them to the handle.
    float m_MinDistance;             // dmin, 1e9
    float m_MaxDistance;             // dmax, 1e9
    unsigned int m_ConeInsideAngle;  // ain, integer 360
    unsigned int m_ConeOutsideAngle; // aout, integer 360
    float m_ConeOutsideAttenuation;  // atout, 0
    float m_ReverbMix;               // rmix, 0
    // Position 0, orientation identity; the handle takes the position (ISoundSource::
    // SetPosition).
    Csys m_Local;

    // Resolve the voice line for the speaking character: voiceID is the character's voice
    // (CThornDeformable::FindActor's first out), actor the character itself. Caller:
    // SetSpawnTable.
    void ResolveVoice(void* voiceID, CCharacterObject* actor);
};

struct CThornPlayerEngineSound : CThornComponent
{
    // Base ctor, m_Attenuation = 0.
    CThornPlayerEngineSound(Csys const& scriptFrame, GFScript* inOwner,
                            ThornEntitySnap const* desc);

    // ISoundControl
    Genresult DACOM_API StartSound(void* desc, int timeMs) override;
    Genresult DACOM_API StopSound(void* desc) override;
    Genresult DACOM_API SetAttenuation(float attenuation) override;
    Genresult DACOM_API GetAttenuation(float* outAttenuation) override;
    Genresult DACOM_API SetAudioProps(float const* props8, int mask) override;
    Genresult DACOM_API GetAudioProps(float* props8, int mask) override;

    // CThornComponent
    void Stop() override;
    InstanceIndex GetEngineInstance() override;

private:
    float m_Attenuation;
};

struct CThornSoundReference : CThornReference
{
    CThornSoundReference(Csys const& scriptFrame, GFScript* inOwner,
                         ThornEntitySnap const* desc);
    // m_Target = null, base dtor.
    ~CThornSoundReference() override;

    // The transform functions, Stop and GetEngineInstance: CThornReference's.

    // ISoundControl
    Genresult DACOM_API StartSound(void* desc, int timeMs) override;
    Genresult DACOM_API StopSound(void* desc) override;
    Genresult DACOM_API SetAttenuation(float attenuation) override;
    Genresult DACOM_API SetPan(float pan) override;
    Genresult DACOM_API GetAttenuation(float* outAttenuation) override;
    Genresult DACOM_API GetPan(float* outPan) override;
    Genresult DACOM_API SetAudioProps(float const* props8, int mask) override;
    Genresult DACOM_API GetAudioProps(float* props8, int mask) override;

    // m_Target: the created sound of that name, or null.
};
