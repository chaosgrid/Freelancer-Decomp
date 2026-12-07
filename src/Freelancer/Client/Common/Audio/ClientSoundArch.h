// The client's sound engine interface: the [Sound] archetype table loaded from freelancer.ini,
// the heap of live sound sources, the per-frame mixer with its ducking fades, and the
// engine-thruster sound.
//
// Archetypes (SoundArch) are loaded from the [Sound] sections that the Data entry sounds=
// names and looked up by CreateID. The sound heap plays an archetype (a SoundArch or a voice
// message) through ISoundManager. This is the client side only, not SoundManager.dll internals.
//
// Retail: freelancer.exe, Client\cmn\SoundArch.cpp, Sound.cpp and Sound.h.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"
#include "ISound.h"

struct ICamera;
struct ISoundSource;

// FUN_0042b5e0 creates the ISoundManager wav archetype into SmArchId. The heap play functions
// are FUN_00428680 / FUN_00428790 / FUN_00428850 / FUN_00429040.

// FUN_0042b030 -- read every [Sound] of the ini into the registry (DAT_00667cc0); returns how many
// SoundArchs it added. bForce = retail's second argument (0 from the one caller), handed on to
// the redefine FUN_0042bc70.
int LoadClientSoundArchINI(char const* fullPath, bool force);
// FUN_0042ae40 -- the registered SoundArch of Id; null (with the 0x168 "unknown Sound archetype"
// WARNING, which names Id->get_string()) for an empty or unknown id.
Archetype::ISound* LookupClientSoundArch(struct IDString const* id);
// FUN_0042acb0 -- every registered SoundArch whose persistence bits ((flags >> 20) & Mask & 0xf)
// match and whose g_SoundManager id is still -1 is acquired once. Mask 1 from the space entry,
// 2 from the base entry.
void PreloadClientSoundArchesByCategory(unsigned mask);
// FUN_0042ad30 -- the same walk and test (g_SoundManager id -1 included), releasing once. Mask 1
// from the space exit, 2 from the base exit.
void UnloadClientSoundArchesByCategory(unsigned mask);

// FUN_0042b4d0 — app-shutdown teardown: force-release every archetype's wav references and
// free the whole registry. Called from WinMain's teardown right after the voice registry drop.
void ShutdownClientSoundArch();

// FUN_0042b840 — slot 3: create wav if needed, bump UseCount.
unsigned char AcquireClientSoundArch(Archetype::ISound* arch);
// FUN_0042b8a0 — slot 4.
unsigned char ReleaseClientSoundArch(Archetype::ISound* arch);

// FUN_00427a10 — look the archetype up by ID_String (FUN_0042ae40) and Acquire it (slot 3).
// Returns 0 for an empty id or an unknown archetype. Caller: StarSys [Archetype] snd =.
unsigned char PreloadClientSoundArch(struct IDString const* id);
// FUN_00427a40 — the matching Release (slot 4). Caller: the StarSys leave FUN_00554ce0.
void UnloadClientSoundArch(struct IDString const* id);

// LAB_00503420 / FUN_00428790 — alloc Sound::Source3D (ISoundSource*). Caller owns one
// ref; Release when done. createeffect factory vt+4.
ISoundSource* CreateClientSoundSource3D();

// LAB_00513460 -- alloc a plain Sound::Source (0x30, FUN_00429040(1)). Slot 1 of the effect
// factories DAT_00674c5c and DAT_006751cc: the tradelane camera flash plays unpositioned.
ISoundSource* CreateClientSoundSource();

class CClientEquippedObj;

// FUN_00428f80(0x50) + FUN_0052efb0 -- a CliThrusterSound (vtable 005ddbfc) for the ship:
// exterior archetype always, interior too for this client's own ship, looping.
// Null when the allocation fails. The ship holds it at +0xf0.
ISoundSource* CreateClientThrusterSound(CClientEquippedObj* ship);
// FUN_0052f110 (RET 4) -- the per-update tick: the working thrusters' summed
// thrust sets the level and their mean position the 3D position; the player's first-person
// view switches to the interior sound. Dt is not read.
void TickClientThrusterSound(ISoundSource* sound, float dt);

// FUN_00527a70 — Source3D + Acquire(Arch). Engine equip emitters (retail sizeof 0x68, vtable
// 005dd084, arch reference held at +0x64 and released by its destructor FUN_00527b20);
// gun/InternalFX use CreateClientSoundSource3D + Start separately. Returns ISoundSource*
// (null only when the allocation fails); caller Release when done. Arch must not be null:
// retail calls its Acquire unconditionally.
ISoundSource* CreateClientEquipSoundEmitter(Archetype::ISound* arch);
// That emitter's +0x64 archetype (FUN_00528240 restarts the emitter with it through
// FUN_004291c0).
Archetype::ISound* GetClientEquipSoundEmitterArch(ISoundSource* emitter);

// The play key PlayClientSoundArch (FUN_00428680) reads. Callers build it on the stack.
struct SoundPlayKey
{
    unsigned Offset;      // +0x00 the start offset handed to the source's Start
    unsigned Flags;       // +0x04 low byte: bit 0 loop, bit 1 spatial, bit 2 streamer; bit 3 is
                          //       copied into the source's flag bit 1
    Vector Position;      // +0x08 handed to the source's SetPosition (slot 35, +0x8c)
    float AttenuationDB;  // +0x14 copied as bits into the source (+0x1c)
};

// The flag byte of a SoundPlayKey from three values of which only bit 0 counts: retail's three
// bit-field inserts into a byte whose low three bits are clear.
inline unsigned MakeSoundKeyFlags(unsigned streamer, unsigned spatial, unsigned loop)
{
    return ((streamer & 1) << 2) | ((spatial & 1) << 1) | (loop & 1);
}

// FUN_00428680. A null key plays unpositioned from offset 0 with the source's own flags.
unsigned char PlayClientSoundArch(Archetype::ISound* arch, SoundPlayKey const* playKey,
                                  ISoundSource** outHandle, unsigned char altStart);
// FUN_0042a2a0 (Sound::StreamedSource) -- restart a streamed source on Arch at Offset and kick
// its stream. Caller: the Gf script's streamed sound events (FGfScript::PlayStreamedSoundEvent,
// FUN_0044f610). The answer is only whether the source holds a stream handle.
unsigned char RestartClientStreamedSound(ISoundSource* handle, Archetype::ISound* arch, int offset);
// FUN_004285f0(Arch, PlayKey, OutHandle): if any live source already plays Arch, return 0;
// otherwise FUN_00428680(Arch, PlayKey, OutHandle, 0).
unsigned char PlayClientSoundArchIfIdle(Archetype::ISound* arch, SoundPlayKey const* playKey,
                                        ISoundSource** outHandle);
// FUN_00428640(Arch, PlayKey, OutHandle): the first live source playing Arch is rewound through
// vt+0x64 SetStartOffset(0); with none, FUN_00428680(Arch, PlayKey, OutHandle, 0).
void PlayOrRewindClientSoundArch(Archetype::ISound* arch, SoundPlayKey const* playKey, ISoundSource** outHandle);
// FUN_004285c0(Arch): every live source whose +0x18 is Arch gets vt+0x60 (Stop); the next
// node is read before the call.
void StopClientSoundArch(Archetype::ISound* arch);
// FUN_00428430(KeepArch) (cdecl) -- stop and drop the background music / ambience sources, Stop
// every live source whose archetype is not KeepArch, g_SoundManager MixerTick(0), reset the
// ducking state. Only caller: FUN_004284f0.
void StopAllClientSoundsExceptArch(Archetype::ISound* keepArch);
// FUN_004284f0 (cdecl) -- FUN_00428430(0), then the "sound reference count leaks" warning when
// Sound::Source instances are still alive (DAT_00667cbc), then Heap::Shrink on the three source
// pools (DAT_00667a44 / a34 / a24). Callers: space exit, base exit, shutdown.
void StopAllClientSounds();
// FUN_00428550 / FUN_00428580 (cdecl) -- every playing source (DAT_00667c70, from the front)
// paused (slot 26), resp. every paused one (slot 28) resumed (slot 27). Only caller:
// FUN_0042d6f0 (the single-player server-tick pause) on its 0 -> 1 and 1 -> 0 edges.
void PauseAllClientSounds();
void ResumePausedClientSounds();
// FUN_00428000(Arch) -- how many live sources play Arch. Caller: FUN_00564760 (the UI sound
// table's "anything still playing" test).
int CountClientSoundArchSources(Archetype::ISound* arch);

// FUN_00428ba0 / FUN_00428bc0: copy global BGM/ambient source.
unsigned char BindClientBackgroundMusic(ISoundSource** outSource);
unsigned char BindClientBackgroundAmbient(ISoundSource** outSource);
// FUN_004288e0 / FUN_00428a40 — DAT_00667cb0 / DAT_00667cb4 writers.
unsigned char SetClientBackgroundMusic(unsigned nicknameID, unsigned flags, float fade);
unsigned char SetClientBackgroundAmbient(unsigned nicknameID, unsigned flags, float fade);
// FUN_00428c50 / FUN_00428d00 (cdecl) -- fade the background music / ambience source to
// TargetDb at Rate dB per second (+0x34 target, +0x38 = |target - current| / Rate). A target
// above 1e8 means the ducking down_by, a rate above 1e8 the ducking down_time as the time.
// Unused is never read. Callers: the Gf script sequence setup / stop (FUN_00455290 /
// FUN_004554c0).
void FadeClientBackgroundMusic(int unused, float targetDB, float rate);
void FadeClientBackgroundAmbient(int unused, float targetDB, float rate);

// FUN_00428040 — per-frame client sound mixer: global ducking fade, listener update,
// audible-source collection, ranking by score (+0x28) and ISoundManager 38/46.
// Camera is retail's listener source (vtable +0xC/+0x10); null falls back to SM slot 22.
void TickClientSoundMixer(ICamera* camera, float deltaSeconds);

// FUN_0040f130 / FUN_0040f140 — DAT_006164dc: ICamera* the mixer reads for listener
// velocity (slot 16 / GetVelocity @ +0x48). Space camera mode switch writes it.
ICamera* GetClientSoundListenerObject();
void SetClientSoundListenerObject(ICamera* cameraOrNull);

// Sound::Source3D cone setters: FUN_00429ea0 / FUN_00429f10 (both non-virtual in retail).
void SetClientSoundSourceCone(ISoundSource* sourcePtr, float innerAngle, float outerAngle);
void SetClientSoundSourceConeOutsideVolume(ISoundSource* sourcePtr, float volume);
// Sound::Source +0x04: the category the mixer picks the volume group by. The names are the audio_*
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

// The source's +0x04 category (0 sfx, 1 interface, 2/5 voice, 3 music, 4 ambient), written
// directly by callers after FUN_00428680 (HUD_Comm stores 2).
void SetClientSoundSourceType(ISoundSource* sourcePtr, int type);

// FUN_00427940 (cdecl) -- one step of a dB fade. False when *Remaining < 0 (no fade running).
// Otherwise *Remaining -= Dt; at or below zero *Remaining = -1 and *OutDb = ToDb; else
// *OutDb = FromDb..ToDb interpolated Dt / (old remaining) of the way in power-ratio space,
// -96 dB at or below 10^-9.6. Returns true. Caller: HUD_Receiver::Update.
bool ClientSoundFadeDB(float fromDB, float toDB, float dt, float* remaining, float* outDB);

// FUN_00428db0 / FUN_00428de0 — refcounted spaceflight ducking of the whole mix.
void PushClientSoundDucking();
void PopClientSoundDucking();

// LAB_00428e00 / e30 / e60 / e90 / ec0 — the audio_* user-option callbacks. Each takes a
// 0..1 slider and stores 10*log2(x) dB (floored at -96) in the matching category master
// (DAT_00667c88 / c84 / c80 / c7c / c78). Category ← source type: sfx 0, interface 1,
// voice 2 and 5, music 3, ambient 4.
void SetClientAudioMusicVolume(float linear);
void SetClientAudioAmbientVolume(float linear);
void SetClientAudioSfxVolume(float linear);
void SetClientAudioInterfaceVolume(float linear);
void SetClientAudioVoiceVolume(float linear);

// FUN_0042ac30 — the `sound_level_of_detail` option (DAT_00667ce4). Changing it re-resolves
// the `lod1=` / `lod2=` link of every archetype (FUN_0042bf90); a lod naming NONE unlinks the
// archetype entirely, so it stops playing.
void SetClientSoundLOD(int lod);

// Direct reads a caller makes on a source or archetype: the source's +0x18 archetype (what
// Start stored), the archetype's slot 12 (+0x30) lod link and slot 11 (+0x2c) random pitch, and
// its +0x04 nickname id. Caller: GameObject slot 109 (FUN_0053a4c0).
Archetype::ISound* GetClientSoundSourceArch(ISoundSource* source);
Archetype::ISound* GetClientSoundArchLinked(Archetype::ISound* arch);
float GetClientSoundArchRandomPitch(Archetype::ISound* arch);
unsigned GetClientSoundArchID(Archetype::ISound* arch);

// FUN_0042b5e0 (cdecl): create Arch's ISoundManager wav archetype. The name comes from Arch
// slot 1, the flags from slots 10/13 and the [AUDIO]/PITCH_BEND_SOUNDS options; ParentFs is
// the IFileSystem the name lives in (a voice profile's .utf), null for DALib::g_Data.
// Returns the SM archetype id or -1. Callers: SoundImpl Acquire (FUN_0042b840) and
// VoiceMsg::Acquire (FUN_00431220).
int CreateSoundArchWav(Archetype::ISound* arch, IFileSystem* parentFs);
// ISoundManager slot 34 (+0x88) — used by VoiceMsg::Release (FUN_00431260).
void DestroyClientSoundWav(int smArchID);
