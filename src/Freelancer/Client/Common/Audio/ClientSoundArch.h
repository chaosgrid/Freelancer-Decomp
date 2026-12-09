// The client's sound engine interface: the [Sound] archetype table loaded from freelancer.ini,
// the heap of live sound sources, the per-frame mixer with its ducking fades, and the
// engine-thruster sound.
//
// Archetypes (CClientSoundArch) are loaded from the [Sound] sections that the Data entry sounds=
// names and looked up by CreateID. The sound heap plays an archetype (a CClientSoundArch or a
// CVoiceMsg) through ISoundManager. This is the client side only, not SoundManager.dll internals.
//
// Retail: freelancer.exe, Client\cmn\SoundArch.cpp, Sound.cpp and Sound.h.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"
#include "ISound.h"

struct ICamera;
struct ISoundSource;

// Read every [Sound] of the ini into the registry; returns how many archetypes it added. force
// is handed on to the redefine (CClientSoundArch::Redefine); the one caller passes false.
int LoadClientSoundArchINI(char const* fullPath, bool force);
// The registered archetype of id; null (with the "unknown Sound archetype" WARNING, which names
// id->GetString()) for an empty or unknown id.
Archetype::ISound* LookupClientSoundArch(struct IDString const* id);
// Every registered archetype whose persistence bits ((flags >> 20) & mask & 0xf) match and
// whose g_SoundManager id is still -1 is acquired once. Mask 1 from the space entry, 2 from the
// base entry.
void PreloadClientSoundArchesByCategory(unsigned mask);
// The same walk and test (g_SoundManager id -1 included), releasing once. Mask 1
// from the space exit, 2 from the base exit.
void UnloadClientSoundArchesByCategory(unsigned mask);

// App-shutdown teardown: force-release every archetype's wav references and
// free the whole registry. Called from WinMain's teardown right after the voice registry drop.
void ShutdownClientSoundArch();

// Archetype::ISound::Acquire / Release on arch: create the wav if needed and count the use, or
// drop it.
unsigned char AcquireClientSoundArch(Archetype::ISound* arch);
unsigned char ReleaseClientSoundArch(Archetype::ISound* arch);

// Look the archetype up by IDString (LookupClientSoundArch) and acquire it. Returns 0 for an
// empty id or an unknown archetype. Caller: the star system's [Archetype] `snd =`.
unsigned char PreloadClientSoundArch(struct IDString const* id);
// The matching release. Caller: the star system's leave.
void UnloadClientSoundArch(struct IDString const* id);

// Allocate a 3D source (CSpatialSource). The caller owns one reference and releases it when
// done. Used by the effect factory's create.
ISoundSource* CreateClientSoundSource3D();

// Allocate a plain source. Used by the effect factories: the tradelane camera flash plays
// unpositioned.
ISoundSource* CreateClientSoundSource();

class CClientEquippedObj;

// The ship's engine thruster sound: exterior archetype always, interior too for this client's
// own ship, looping. Null when the allocation fails. The ship holds it.
ISoundSource* CreateClientThrusterSound(CClientEquippedObj* ship);
// The per-update tick: the working thrusters' summed
// thrust sets the level and their mean position the 3D position; the player's first-person
// view switches to the interior sound. dt is not read.
void TickClientThrusterSound(ISoundSource* sound, float dt);

// A 3D source that holds a reference on arch, for engine equipment emitters; gun and
// InternalFX use CreateClientSoundSource3D and Start separately. Null only when the allocation
// fails; the caller releases it when done. arch must not be null: its Acquire is called
// unconditionally, as in the original.
ISoundSource* CreateClientEquipSoundEmitter(Archetype::ISound* arch);
// The archetype that emitter holds (the equipment restarts the emitter with it).
Archetype::ISound* GetClientEquipSoundEmitterArch(ISoundSource* emitter);

// The play key PlayClientSoundArch reads. Callers build it on the stack.
struct SoundPlayKey
{
    unsigned Offset;      // the start offset handed to the source's Start
    // Low byte: bit 0 loop, bit 1 spatial, bit 2 streamer; bit 3 is copied into the source's
    // flag bit 1.
    unsigned Flags;
    Vector Position;      // handed to the source's SetPosition
    float AttenuationDB;  // copied as bits into the source's m_AttenuationDB
};

// The flag byte of a SoundPlayKey from three values of which only bit 0 counts, as the
// original's three bit-field inserts into a clear byte give.
inline unsigned MakeSoundKeyFlags(unsigned streamer, unsigned spatial, unsigned loop)
{
    return ((streamer & 1) << 2) | ((spatial & 1) << 1) | (loop & 1);
}

// A null key plays unpositioned from offset 0 with the source's own flags.
unsigned char PlayClientSoundArch(Archetype::ISound* arch, SoundPlayKey const* playKey,
                                  ISoundSource** outHandle, unsigned char altStart);
// Restart a streamed source on arch at offset and kick its stream. Caller: the Gf script's
// streamed sound events (GFScript::PlayStreamedSoundEvent). The answer is only whether the
// source holds a stream handle.
unsigned char RestartClientStreamedSound(ISoundSource* handle, Archetype::ISound* arch, int offset);
// If any live source already plays arch, return 0; otherwise
// PlayClientSoundArch(arch, playKey, outHandle, 0).
unsigned char PlayClientSoundArchIfIdle(Archetype::ISound* arch, SoundPlayKey const* playKey,
                                        ISoundSource** outHandle);
// The first live source playing arch is rewound through SetStartOffset(0); with none,
// PlayClientSoundArch(arch, playKey, outHandle, 0).
void PlayOrRewindClientSoundArch(Archetype::ISound* arch, SoundPlayKey const* playKey, ISoundSource** outHandle);
// Every live source whose archetype is arch is stopped; the next node is read before the call.
void StopClientSoundArch(Archetype::ISound* arch);
// Stop and drop the background music / ambience sources, stop every live source whose
// archetype is not keepArch, g_SoundManager MixerTick(nullptr), reset the ducking state. Only
// caller: StopAllClientSounds.
void StopAllClientSoundsExceptArch(Archetype::ISound* keepArch);
// StopAllClientSoundsExceptArch(nullptr), then the "sound reference count leaks" warning when
// sources are still alive, then Heap::Shrink on the three source pools. Callers: space exit,
// base exit, shutdown.
void StopAllClientSounds();
// Every playing source (from the front) paused, resp. every paused one resumed. Only caller:
// the single-player server-tick pause, on its 0 -> 1 and 1 -> 0 edges.
void PauseAllClientSounds();
void ResumePausedClientSounds();
// How many live sources play arch. Caller: the UI sound table's "anything still playing" test.
int CountClientSoundArchSources(Archetype::ISound* arch);

// Hand out the background music / ambience source with a reference added.
unsigned char BindClientBackgroundMusic(ISoundSource** outSource);
unsigned char BindClientBackgroundAmbient(ISoundSource** outSource);
// Start nicknameID as the background music / ambience, fading the previous source out.
unsigned char SetClientBackgroundMusic(unsigned nicknameID, unsigned flags, float fade);
unsigned char SetClientBackgroundAmbient(unsigned nicknameID, unsigned flags, float fade);
// Fade the background music / ambience source to targetDB at rate dB per second (the fade
// time is |target - current| / rate). A target above 1e8 means the ducking down_by, a rate
// above 1e8 the ducking down_time as the time. unused is never read. Callers: the Gf script
// sequence setup / stop.
void FadeClientBackgroundMusic(int unused, float targetDB, float rate);
void FadeClientBackgroundAmbient(int unused, float targetDB, float rate);

// The per-frame client sound mixer: global ducking fade, listener update, audible-source
// collection, ranking by mixer score and the hand-over to ISoundManager. camera is the
// listener; null falls back to the manager's own listener position.
void TickClientSoundMixer(ICamera* camera, float deltaSeconds);

// The ICamera the mixer reads the listener velocity from (GetVelocity). The space camera mode
// switch writes it.
ICamera* GetClientSoundListenerObject();
void SetClientSoundListenerObject(ICamera* cameraOrNull);

// The cone setters of a CSpatialSource (not virtual).
void SetClientSoundSourceCone(ISoundSource* sourcePtr, float innerAngle, float outerAngle);
void SetClientSoundSourceConeOutsideVolume(ISoundSource* sourcePtr, float volume);
// A source's Type: the category the mixer picks the volume group by. The names are the audio_*
// groups of CSoundSource's mixer score (SourceCategoryDB).
enum SoundSourceType
{
    SOUND_SOURCE_SFX = 0,         // audio_sfx
    SOUND_SOURCE_INTERFACE = 1,   // audio_interface
    SOUND_SOURCE_VOICE = 2,       // audio_voice
    SOUND_SOURCE_MUSIC = 3,       // audio_music
    SOUND_SOURCE_AMBIENT = 4,     // audio_ambient
    SOUND_SOURCE_VOICE_DUCKED = 5  // audio_voice, also ducking the master volume
};

// The source's Type (a SoundSourceType), written directly by callers after
// PlayClientSoundArch (the comm HUD stores SOUND_SOURCE_VOICE).
void SetClientSoundSourceType(ISoundSource* sourcePtr, int type);

// One step of a dB fade. False when *remaining < 0 (no fade running).
// Otherwise *remaining -= dt; at or below zero *remaining = -1 and *outDB = toDB; else
// *outDB = fromDB..toDB interpolated dt / (old remaining) of the way in power-ratio space,
// -96 dB at or below 10^-9.6. Returns true. Caller: CHUD_Receiver::Update.
bool ClientSoundFadeDB(float fromDB, float toDB, float dt, float* remaining, float* outDB);

// Refcounted spaceflight ducking of the whole mix.
void PushClientSoundDucking();
void PopClientSoundDucking();

// The audio_* user-option callbacks. Each takes a 0..1 slider and stores 10*log2(x) dB
// (floored at -96) in the matching category master volume; SoundSourceType names the
// categories.
void SetClientAudioMusicVolume(float linear);
void SetClientAudioAmbientVolume(float linear);
void SetClientAudioSfxVolume(float linear);
void SetClientAudioInterfaceVolume(float linear);
void SetClientAudioVoiceVolume(float linear);

// The `sound_level_of_detail` option. Changing it re-resolves the `lod1=` / `lod2=` link of
// every archetype (CClientSoundArch::ResolveLOD); a lod naming NONE unlinks the archetype
// entirely, so it stops playing.
void SetClientSoundLOD(int lod);

// Direct reads a caller makes on a source or archetype: the source's archetype (what Start
// stored), the archetype's lod link and random pitch, and its nickname id. Caller:
// CClientGameobj::PlayHitSound.
Archetype::ISound* GetClientSoundSourceArch(ISoundSource* source);
Archetype::ISound* GetClientSoundArchLinked(Archetype::ISound* arch);
float GetClientSoundArchRandomPitch(Archetype::ISound* arch);
unsigned GetClientSoundArchID(Archetype::ISound* arch);

// Create arch's ISoundManager wav archetype. The name comes from GetFileName, the flags from
// Is2d / IsPitchBendable and the [AUDIO]/PITCH_BEND_SOUNDS options; parentFs is the
// IFileSystem the name lives in (a voice profile's .utf), null for DALib::g_DataFileSystem.
// Returns the SM archetype id or -1. Callers: CClientSoundArch::Acquire and
// CVoiceMsg::Acquire.
int CreateSoundArchWav(Archetype::ISound* arch, IFileSystem* parentFs);
// ISoundManager::DestroyArchetype; used by CVoiceMsg::Release.
void DestroyClientSoundWav(int smArchID);
