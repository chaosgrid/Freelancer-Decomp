// What plays a Thorn script in a room: GFScript (one loaded .thn bound to its room),
// GFScriptSequence (scripts played one after another) and CGFScriptManager (the list of live
// sequences), plus the Gf mirror property database.
//
// GFScript and the mirror database are implemented in Script.cpp and ScriptSpawn.cpp; the
// sequence and the manager are declared in ScriptSequence.h (included at the end of this
// header) and implemented in ScriptSequence.cpp.
//
// Retail: freelancer.exe, Client\Gf\Script.cpp, Client\Gf\ScriptSequence.cpp and
// Client\Gf\MirrorDatabase.h.

#pragma once

//   * GFScript (operator new(0xb4), ctor FUN_0044eab0) is one loaded .thn bound to its room:
//     it spawns one Thorn object per entity (FUN_0044ed90, ScriptSpawn.cpp), keeps the
//     script's streamed / preloaded sound events, and runs the IScriptEngine clock.
//   * GFScriptSequence (operator new(0x13c), ctor FUN_00454920) runs up to 0x20 scripts one
//     after another (entries of 0x40 bytes) and owns what their spawns create: the props of
//     COMPOUND entities (+0x130), the characters of DEFORMABLE entities (+0x124) and the
//     character bindings (+0x114).
//   * CGFScriptManager (the object at DAT_0066d2d0, vtable 0x005ce114) holds every live
//     sequence: RoomControl creates them (FUN_00456540), the Gameflow tick advances them
//     (FUN_00456650), the room draw draws their effects (FUN_00456740), the reference
//     entities find the entity they name through it (FUN_00456790). Retail keeps the Gf audio
//     fade in the same object (+0x10..+0x20); the port keeps that part in SoundConfig.cpp
//     (GetClientAudioFade / SnapClientAudioFade / TickClientAudioFade), so CGFScriptManager
//     itself does not carry those fields.
//
// Field offsets are retail's, in comments; the port's layout is not ABI (retail's VC6 lists and
// FmtStr pairs are held as current-STL members).

#include "EngBase/IEngineInstance.h" // InstanceIndex / ArchetypeIndex
#include "Common/Csys.h"
#include "Interface/EventHandler.h"

#include <list>
#include <string>

struct ISoundSource;
namespace Archetype
{
    struct ISound;
}

class CObjectProp;
class CNNOfferDialog;
struct CCharacterObject;
struct CRoomObject;
struct CRoomRuntime;
struct CThornComponent;
struct ThornEntitySnap;
struct CThornSound;
struct ICamera;
struct IScriptEngine;
struct GFScriptSequence;
class GFMirrorDatabase;

// One sound event a script plays or preloads (the 0x20-byte payload of a +0xa8 list node,
// built by FUN_0044f310 from FUN_0044f270's five words).
struct GFScriptSoundEvent
{
    Archetype::ISound* arch; // +0x00 the sound entity's archetype (Thorn_Sound +0x7c)
    CThornSound* sound;      // +0x04 the Thorn_Sound that plays it
    int startMs;             // +0x08 the event's start
    int endMs;               // +0x0c start + duration
    unsigned char loop;     // +0x10 event Flags bit 3
    unsigned char spatial;  // +0x11 entity Flags bit 1
    int eventID;             // +0x14 the event's unique id
    ISoundSource* handle;    // +0x18 the streamed sound's source, or null
    unsigned char started;  // +0x1c
};

struct GFScript
{
    // FUN_0044eab0 -- the empty event list, then FUN_0044ebf0.
    GFScript();
    // FUN_0044eb20 -- every spawned object deleted (identity slot 13), the table freed, the event
    // list freed.
    ~GFScript();

    // FUN_0044ebf0 -- every field back to its default (+0x34 is not written).
    void Init();
    // FUN_0044ece0 (thiscall, RET 8) -- +0x30 / +0x34.
    void SetRoom(CRoomRuntime* inRoom, GFScriptSequence* inSequence);
    // FUN_0044ed00 -- once: the script's sounds stopped, every spawned object told the scene
    // is gone (slot 19), stopped (slot 14) and detached from the engine (slot 13), the
    // sequence's props dropped (FUN_00455ca0), both names freed.
    void Teardown();
    // FUN_0044ed90 -- one Thorn object per entity of the engine (ScriptSpawn.cpp).
    void Spawn();

    // FUN_0044f270 (thiscall, RET 8) -- a START_SOUND event of a created, non-player sound
    // entity: its archetype, object, span and flags into Out. False otherwise.
    bool CollectSoundEvent(int eventID, GFScriptSoundEvent* out);
    // FUN_0044f310 -- one list entry per event FUN_0044f270 accepts.
    void CollectSoundEvents();
    // FUN_0044f410 -- every entry not started yet: a plain archetype acquired (slot 3), a
    // streamer started through FUN_00428680 (bAltStart 1); started either way.
    void StartScriptSounds();
    // FUN_0044f500 -- the longest time a held voice line still runs past the clock, 0 for none.
    int GetSoundTailMs();
    // FUN_0044f550 -- every started entry: an archetype released (slot 4), a streamed handle
    // stopped and released; not started any more.
    void StopScriptSounds();
    // FUN_0044f5c0 (thiscall, RET 4) -- the first entry holding Handle leaves the list. Callers:
    // Thorn_Sound's dtor and ISoundControl slot 4 (ScriptSound.cpp).
    void RemoveSoundEvent(ISoundSource* handle);
    // FUN_0044f610 (thiscall, RET 8) -- the streamed handle of EventId restarted at Offset
    // (entry found, handle held), or a new source for it (FUN_00428680, bAltStart 0). Caller:
    // Thorn_Sound's ISoundControl slot 3.
    ISoundSource* PlayStreamedSoundEvent(int eventID, int offset);

    // FUN_0044f720 (thiscall, RET 0x2c) -- bind the engine and play: spawn, the sound events,
    // IScriptEngine slots 20 (loop), 22 (start) and 26 (clock 0).
    void Start(IScriptEngine* inEngine, char const* inScriptFile, int inBindMode,
               unsigned char inLoop, unsigned char inOwnScript, unsigned char inApplySpatial,
               int inPriority, unsigned char inFade, char const* inName,
               unsigned char inPropsToRoom, unsigned char inSoundsUseFade);
    // FUN_0044f7f0 (thiscall, RET 4) -- advance the clock by Ms (or run out a paused script);
    // true once finished.
    bool Update(int ms);
    // FUN_0044f950 -- IScriptEngine slots 23 (stop) and 22 (start 0).
    void Restart();
    // FUN_0044f970 (thiscall, RET 4) -- identity slot 18 on every spawned object.
    void DrawEffects(ICamera* camera);
    // FUN_0044f9a0 (thiscall, RET 8) -- the prop behind entity Index is (un)detached: its
    // engine instance (Thorn object slot 17) goes to the sequence's FUN_00455d20. Callers: the
    // hardpoint connect / disconnect slots of Thorn_Compound and Thorn_Deformable, with 1 / 0.
    void SetEntityPropDetached(int index, unsigned char detached);
    // FUN_0044f9d0 -- +0x44 = 1: the next Update runs the script out.
    void Pause();
    // FUN_0044f9e0 (thiscall, RET 4) -- Update by the remaining time scaled by Scale
    // (rounded; one more millisecond unless Scale < 1).
    void Advance(float scale);

    // --- the spawn's factories (ScriptSpawn.cpp) -----------------------------------
    CThornComponent* SpawnScene(ThornEntitySnap const* snap);                  // FUN_0044d630
    void ApplySpecialMarker(ThornEntitySnap const* snap, CThornComponent* obj); // FUN_0044d6a0
    CThornComponent* SpawnMarker(ThornEntitySnap const* snap);                 // FUN_0044d810
    CThornComponent* SpawnMonitor(ThornEntitySnap const* snap);                // FUN_0044d9b0
    void ApplySpecialCamera(ThornEntitySnap const* snap, CThornComponent* obj,
                            float const* cameraProps4);                          // FUN_0044da40
    CThornComponent* SpawnCamera(ThornEntitySnap const* snap);                 // FUN_0044dba0
    CThornComponent* SpawnCameraReference(ThornEntitySnap const* snap);        // FUN_0044dc20
    CThornComponent* SpawnCompound(int index, ThornEntitySnap const* snap);    // FUN_0044dd80
    CThornComponent* SpawnDeformable(int index, ThornEntitySnap const* snap);  // FUN_0044ded0
    CThornComponent* SpawnSound(int index, ThornEntitySnap const* snap);       // FUN_0044e030
    CThornComponent* SpawnPlayerEngineSound(ThornEntitySnap const* snap);      // FUN_0044e180
    CThornComponent* SpawnSoundReference(ThornEntitySnap const* snap);         // FUN_0044e1f0
    CThornComponent* SpawnLight(ThornEntitySnap const* snap);                  // FUN_0044e260
    CThornComponent* SpawnLightReference(ThornEntitySnap const* snap);         // FUN_0044e2d0
    CThornComponent* SpawnPsys(ThornEntitySnap const* snap);                   // FUN_0044e340
    CThornComponent* SpawnPlayerEnginePsys(ThornEntitySnap const* snap);       // FUN_0044e3c0
    // FUN_0044e430 (thiscall, RET 0x1c) -- what a COMPOUND entity drives.
    void ResolveCompoundTarget(int index, CRoomObject** outObject, long* outInstance,
                               void** outAnimScript, Csys* outOffset, int* outCategory,
                               unsigned char* outUseScene);
    // FUN_0044e870 (thiscall, RET 8) -- the character a DEFORMABLE entity drives.
    CCharacterObject* ResolveCharacter(ThornEntitySnap const* snap, char const* actor);

    void SetFrame(Csys const& frame) { m_Frame = frame; }
    void SetMirror(GFMirrorDatabase* mirror) { m_Mirror = mirror; }
    bool IsPaused() const { return m_Paused != 0; }
    CThornComponent** GetSpawned() const { return m_Spawned; }
    int GetSpawnedCount() const { return m_SpawnedCount; }
    unsigned char GetOwnScript() const { return m_OwnScript; }
    bool HasPlayerActor() const { return m_PlayerActor != 0; }
    Csys const& GetPlayerCsys() const { return m_PlayerCsys; }
    float GetPlayerFloorHeight() const { return m_PlayerFloorHeight; }
    void* GetPlayerDeformInstance() const { return m_PlayerDeformInstance; }
    CCharacterObject* GetPlayerCharacter() const { return m_PlayerCharacter; }
    char* GetScriptFile() const { return m_ScriptFile; }

private:
    Csys m_Frame;                       // +0x00 identity; every Thorn object's base ctor copies it
    CRoomRuntime* m_Room;               // +0x30 the room this script plays in
    GFScriptSequence* m_Sequence;      // +0x34 the sequence that runs it
    GFMirrorDatabase* m_Mirror;        // +0x38 the sequence's +0x114 (FUN_00454fb0)
    IScriptEngine* m_Engine;            // +0x3c
    int m_Duration;                     // +0x40 IScriptEngine slot 17
    unsigned char m_Paused;            // +0x44 FUN_0044f9d0; Thorn_Sound slot 3 skips while set
    unsigned char m_TornDown;          // +0x45 FUN_0044ed00 ran
    CThornComponent** m_Spawned;        // +0x48 one Thorn object per entity, or null
    int m_SpawnedCount;                 // +0x4c
    int m_BindMode;                     // +0x50 how a DEFORMABLE's actor is found (FUN_0044e870)
    unsigned char m_Loop;              // +0x54 IScriptEngine slot 20
    unsigned char m_OwnScript;         // +0x55 a character's own script (FUN_00445340); handed
                                      //       to CharacterObject FUN_004454e0 by the spawn (the
                                      //       own script is kept) and to FUN_00445540 by
                                      //       Thorn_Deformable's slot 14 (it is let go)
    unsigned char m_ApplySpatial;      // +0x56 1: the spawn writes each entity's initial pose
    int m_Priority;                     // +0x58 camera pool priority ("priority" of the SCENE)
    unsigned char m_PropsToRoom;       // +0x5c a spawned prop goes to the room, not the sequence
    unsigned char m_Fade;              // +0x5d fade to black at the end
    unsigned char m_FadeStarted;       // +0x5e
    unsigned char m_Finished;          // +0x5f
    unsigned char m_SoundsUseFade;     // +0x60 handed to every Thorn_Sound's +0x84
    unsigned char m_PlayerActor;       // +0x61 a DEFORMABLE bound the player
    Csys m_PlayerCsys;                  // +0x64 that DEFORMABLE's character frame (FUN_00452e40)
    float m_PlayerFloorHeight;          // +0x94 the character's RoomObject floor height (slot 4)
    void* m_PlayerDeformInstance;       // +0x98 FUN_00452eb0
    CCharacterObject* m_PlayerCharacter; // +0x9c
    char* m_Name;                       // +0xa0 malloc'd (FUN_0044f720)
    char* m_ScriptFile;                 // +0xa4 malloc'd (FUN_0044f720)
    std::list<GFScriptSoundEvent> m_SoundEvents; // +0xa8 (head +0xac, size +0xb0)
};

// Gf\MirrorDatabase (0xc bytes at ScriptSequence +0x114): character objects by name -- the
// characters a sequence plays with (RoomControl FUN_0044a540 adds the room's).
// A list of {object, VC6 std::string}.
class GFMirrorDatabase
{
public:
    // FUN_004539b0 -- the empty list.
    GFMirrorDatabase();
    // FUN_004539e0 -- every node freed, the list gone.
    ~GFMirrorDatabase();

    // FUN_00453a40 (thiscall, RET 8) -- append {Object, Name}; a null Name is "".
    void Add(CCharacterObject* object, char const* objName);
    // FUN_00453b50 -- the first object, or null.
    CCharacterObject* First() const;
    // FUN_00453b60 (thiscall, RET 4) -- the first object whose name matches (stricmp), or null.
    CCharacterObject* Find(char const* objName) const;

    struct Entry
    {
        CCharacterObject* object; // node +0x08
        std::string name;         // node +0x0c
    };

    std::list<Entry> m_Entries;    // +0x04 head, +0x08 size
};

// FUN_0044fa60 (cdecl) -- Levels times DALib::g_Engine slot 53 (the parent instance) up from
// Instance; Levels not positive returns Instance itself. Caller: Thorn_Deformable's IK start
// with the descriptor's count_to_root.
InstanceIndex GFEngineInstanceAncestor(InstanceIndex instance, int levels);

// ---------------------------------------------------------------------------------------
// Thorn script scans the Gf script sequence runs over a loaded script (callers: the
// ScriptSequence setup FUN_00455290 and its teardown, Script.cpp).
// ---------------------------------------------------------------------------------------
struct IScriptEngine;

// FUN_0044fa90 (cdecl): every START_MOTION event's animation (Thorn.h
// ThornMotionEventDesc +0x3c) is queued in the CharacterInfo database (FUN_00435320) when
// bAcquire is set, released (FUN_00434eb0) otherwise. A null script does nothing.
void GFScriptCharacterAnimations(IScriptEngine* script, bool acquire);

// FUN_0044faf0 (cdecl): out-bytes cleared, then among the SOUND entities a template
// "BackgroundAmbient" sets *OutAmbient and "BackgroundMusic" sets *OutMusic (stricmp; either
// out may be null).
void GFScriptFindBackgroundAudio(IScriptEngine* script, unsigned char* outAmbient,
                                 unsigned char* outMusic);

// FUN_0044fb80 (cdecl): IScriptEngine slot 9 on every entity, the results dropped. Both callers
// pass a second byte -- 1 from the setup, 0 from the teardown, the same flag they give
// FUN_0044fa90 -- and the body never reads it.
void GFScriptTouchEntities(IScriptEngine* script, bool acquire);

// Port-only: ThornScriptLoad (Common) on Path, unless Path leaves the game's data folder as
// ReadFile resolves it (a leading '\' or '/', a ':' anywhere, a leading "..", or a ".."
// component that climbs above the start); such a name gets what a missing script file gets: an
// ERROR line and null. A null or empty Path goes to ThornScriptLoad as it is.
IScriptEngine* GFLoadScriptEngine(char const* path);

#include "ScriptSequence.h"
