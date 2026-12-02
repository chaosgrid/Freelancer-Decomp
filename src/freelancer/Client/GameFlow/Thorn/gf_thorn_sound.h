// Thorn_Sound, Thorn_PlayerEngineSound and Thorn_SoundReference: the objects SOUND entities of
// a Thorn script are bound to. RTTI .?AUThorn_Sound@@ / .?AUThorn_PlayerEngineSound@@ /
// .?AUThorn_SoundReference@@.
//
// Retail: freelancer.exe, Client\Gf\ScriptSound.cpp.

#pragma once

// A Thorn_Sound (operator new(0xd8) in FUN_0044e030, ctor FUN_00456d80, identity vtable
// 0x005ce264) plays one sound archetype, a voice line of a speaking character
// ("VoiceProfile..." templates) or the room's background music / ambience
// ("BackgroundMusic" / "BackgroundAmbient"). Streamed archetypes are started by the owning
// script's event list (GFScript::PlayStreamedSoundEvent); the others straight through the
// client sound heap (FUN_00428680). Identity slot 21 re-applies attenuation, pan and position to
// the playing handle; the Gf fade (DAT_0066d2d0 +0x10, sound_config.h) is added only for a
// non-background sound whose script asked for it (+0x84).
//
// A Thorn_PlayerEngineSound (operator new(0x70) in FUN_0044e180, ctor FUN_004578a0) drives the
// Gf ObjectShip's engine sound; a Thorn_SoundReference (operator new(0x70) in FUN_0044e1f0,
// ctor FUN_00457a80) forwards to a Thorn_Sound another script created.

#include "engine/engine_instance.h" // InstanceIndex / ArchetypeIndex
#include "common_csys.h"
#include "GameFlow/Thorn/gf_thorn_component.h"

struct CCharacterObject;
struct ISoundSource;
namespace Archetype
{
    struct ISound;
}

// The Mask bits of ISoundControl::SetAudioProps / GetAudioProps (CThornSound LAB_00457760 /
// LAB_00457810): bit i selects Props8[i].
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
    // FUN_00456d80 (thiscall, RET 0xc).
    CThornSound(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);
    // FUN_00456ee0 (FUN_00456ec0 is the scalar deleting destructor).
    ~CThornSound() override;

    // FUN_00456ff0 (thiscall, RET 8) -- the template: background music / ambience take the
    // global source, anything else (not a voice line) its sound archetype. Caller: the spawn
    // FUN_0044e030.
    void BindTemplate(char const* inTemplate, unsigned char inVoice);
    // FUN_004572b0 (thiscall, RET 4) -- malloc_strcpy of the speaker unless it is null.
    void SetSpeaker(char const* inSpeaker);
    // FUN_004572d0 (thiscall, RET 4) -- +0x75.
    void SetSpatial(unsigned char inSpatial);
    // FUN_00457380 (thiscall) -- true for a playing voice line with m_HoldScript set whose
    // handle's slot 29 answers true. Caller: GFScript::GetSoundTailMs (FUN_0044f500).
    bool IsHoldingScript() const;

    // ICompoundControl (0x005ce290 / 0x005ce294)
    Genresult DACOM_API SetTransform(const Transform* transform12) override;   // 11 LAB_00457400
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;      // 12 LAB_00457490

    // ISoundControl (0x005ce234)
    Genresult DACOM_API StartSound(void* desc, int timeMs) override;        // 3  LAB_004574d0
    Genresult DACOM_API StopSound(void* desc) override;                     // 4  FUN_004575e0
    Genresult DACOM_API SetAttenuation(float attenuation) override;         // 5  LAB_004576c0
    Genresult DACOM_API SetPan(float pan) override;                         // 6  LAB_00457720
    Genresult DACOM_API GetAttenuation(float* outAttenuation) override;     // 7  LAB_00457700
    Genresult DACOM_API GetPan(float* outPan) override;                     // 8  LAB_00457740
    Genresult DACOM_API SetAudioProps(float const* props8, int mask) override; // 9  LAB_00457760
    Genresult DACOM_API GetAudioProps(float* props8, int mask) override;    // 10 LAB_00457810

    // IGeoTransformControl (0x005ce1f8)
    Genresult DACOM_API SetPosition(const Vector* position) override;             // 3  LAB_004573b0
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;           // 4  LAB_004573e0
    Genresult DACOM_API GetPosition(Vector* outPosition) override;          // 5  LAB_00457440
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;        // 6  LAB_00457470

    // identity tail
    void SetSpawnTable(CThornComponent** table, int count) override;       // 15 LAB_004572e0
    InstanceIndex GetEngineInstance() override;                                    // 17 FUN_00450870
    void RefreshSound() override;                                          // 21 LAB_00457630
    bool IsBackgroundSound() override;                                     // 22 LAB_00456ea0

    char* m_Template;                // +0x6c malloc'd template (the "VoiceProfile" prefix cut off)
    char* m_Speaker;                 // +0x70 malloc'd "speaker" user property of a voice line
    unsigned char m_Voice;          // +0x74
    unsigned char m_Spatial;        // +0x75 the entity's Flags bit 1
    unsigned char m_Ambient;        // +0x76 "BackgroundAmbient"
    unsigned char m_Music;          // +0x77 "BackgroundMusic"
    unsigned char m_HoldScript;     // +0x78 the line's remaining time holds the script
                                   //       (IsHoldingScript); FUN_004570a0 writes 0 for the base /
                                   //       faction tokens and "$BGCS_Trent_", 1 for
                                   //       "$BGCS_Faction_Rebuff_*"
    unsigned char Pad79[3];
    Archetype::ISound* m_Arch;                    // +0x7c Archetype::ISound (or VoiceMsg) to play, or null
    ISoundSource* m_Handle;          // +0x80 the playing source, or null
    unsigned char m_UseScriptFade;  // +0x84 the owning script's +0x60, set by the spawn
    unsigned char Pad85[3];
    float m_Attenuation;             // +0x88 audio prop 0 (dB)
    float m_Pan;                     // +0x8c audio prop 1
    // Audio props 2..7, ThornAudio8's dmin / dmax / ain / aout / atout / rmix (the Thorn
    // script keys). Stored and handed back only; nothing here applies them to the handle.
    float m_MinDistance;             // +0x90 dmin, 1e9
    float m_MaxDistance;             // +0x94 dmax, 1e9
    unsigned int m_ConeInsideAngle;  // +0x98 ain, integer 360
    unsigned int m_ConeOutsideAngle; // +0x9c aout, integer 360
    float m_ConeOutsideAttenuation;  // +0xa0 atout, 0
    float m_ReverbMix;               // +0xa4 rmix, 0
    Csys m_Local;                    // +0xa8 position 0, orientation identity; the handle takes
                                   //       the position (ISoundSource slot 35)

private:
    // FUN_004570a0 (thiscall, RET 8) -- resolve the voice line for the speaking character:
    // VoiceId is the character's voice (Thorn_Deformable FindActor's first out), Actor the
    // character itself. Caller: SetSpawnTable.
    void ResolveVoice(void* voiceID, CCharacterObject* actor);
};

struct CThornPlayerEngineSound : CThornComponent
{
    // FUN_004578a0 (thiscall, RET 0xc) -- base ctor, +0x6c = 0.
    CThornPlayerEngineSound(Csys const& scriptFrame, GFScript* inOwner,
                            ThornEntitySnap const* desc);

    // ISoundControl (0x005ce508)
    Genresult DACOM_API StartSound(void* desc, int timeMs) override;        // 3  LAB_004579a0
    Genresult DACOM_API StopSound(void* desc) override;                     // 4  LAB_004579c0
    Genresult DACOM_API SetAttenuation(float attenuation) override;         // 5  LAB_004579e0
    Genresult DACOM_API GetAttenuation(float* outAttenuation) override;     // 7  LAB_00457a10
    Genresult DACOM_API SetAudioProps(float const* props8, int mask) override; // 9  LAB_00457a30
    Genresult DACOM_API GetAudioProps(float* props8, int mask) override;    // 10 LAB_00457a60

    // identity tail
    void Stop() override;                                                  // 14 LAB_00457980
    InstanceIndex GetEngineInstance() override;                                    // 17 FUN_00450870

    float m_Attenuation; // +0x6c
};

struct CThornSoundReference : CThornComponent
{
    // FUN_00457a80 (thiscall, RET 0xc).
    CThornSoundReference(Csys const& scriptFrame, GFScript* inOwner,
                         ThornEntitySnap const* desc);
    // FUN_00457b70 (FUN_00457b50 is the scalar deleting destructor): +0x6c = 0, base dtor.
    ~CThornSoundReference() override;

    // ICompoundControl
    Genresult DACOM_API SetTransform(const Transform* transform12) override;   // 11 LAB_00457c00
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;      // 12 LAB_00457c20

    // ISoundControl (0x005ce6e8)
    Genresult DACOM_API StartSound(void* desc, int timeMs) override;        // 3  LAB_00457c40
    Genresult DACOM_API StopSound(void* desc) override;                     // 4  LAB_00451370
    Genresult DACOM_API SetAttenuation(float attenuation) override;         // 5  LAB_00457c50
    Genresult DACOM_API SetPan(float pan) override;                         // 6  LAB_00457ca0
    Genresult DACOM_API GetAttenuation(float* outAttenuation) override;     // 7  LAB_00457c80
    Genresult DACOM_API GetPan(float* outPan) override;                     // 8  LAB_00457cd0
    Genresult DACOM_API SetAudioProps(float const* props8, int mask) override; // 9  LAB_00457cf0
    Genresult DACOM_API GetAudioProps(float* props8, int mask) override;    // 10 LAB_00457d10

    // IGeoTransformControl (0x005ce6ac)
    Genresult DACOM_API SetPosition(const Vector* position) override;             // 3  LAB_00457bc0
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;           // 4  LAB_00457be0
    Genresult DACOM_API GetPosition(Vector* outPosition) override;          // 5  LAB_00453560
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;        // 6  LAB_00453580

    // identity tail
    void Stop() override;                                                  // 14 LAB_00450cd0
    InstanceIndex GetEngineInstance() override;                                    // 17 LAB_00453550

    CThornComponent* m_Target; // +0x6c the created sound of that name, or null
};
