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

//   * GFScript is one loaded .thn bound to its room: it spawns one Thorn object per entity
//     (Spawn, ScriptSpawn.cpp), keeps the script's streamed / preloaded sound events, and runs
//     the IScriptEngine clock.
//   * GFScriptSequence runs up to 32 scripts one after another and owns what their spawns
//     create: the props of COMPOUND entities (m_Props), the characters of DEFORMABLE entities
//     (m_Characters) and the character bindings (m_Mirror).
//   * CGFScriptManager (g_GFScriptManager) holds every live sequence: RoomControl creates them
//     (CreateSequence), the Gameflow tick advances them (Update), the room draw draws their
//     effects (DrawEffects), the reference entities find the entity they name through it
//     (FindCreatedEntity). The original keeps the Gf audio fade in the same object; here that
//     part lives in SoundConfig.cpp (GetClientAudioFade / SnapClientAudioFade /
//     TickClientAudioFade), so CGFScriptManager itself does not carry those fields.

#include "EngBase/IEngineInstance.h"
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
struct CThornScene;
struct ThornEntitySnap;
struct CThornSound;
struct ICamera;
struct IScriptEngine;
struct GFScriptSequence;
class GFMirrorDatabase;

// One sound event a script plays or preloads (an entry of GFScript::m_SoundEvents, built by
// CollectSoundEvents from what CollectSoundEvent fills in).
struct GFScriptSoundEvent
{
    Archetype::ISound* Arch; // the sound entity's archetype (CThornSound::GetArch)
    CThornSound* Sound;      // the CThornSound that plays it
    int StartMs;             // the event's start
    int EndMs;               // start + duration
    unsigned char Loop;     // event Flags bit 3
    unsigned char Spatial;  // entity Flags bit 1
    int EventID;             // the event's unique id
    ISoundSource* Handle;    // the streamed sound's source, or null
    unsigned char Started;
};

struct GFScript
{
    // The empty event list, then Init().
    GFScript();
    // Every spawned object deleted, the table freed, the event list freed.
    ~GFScript();

    // Every field back to its default (m_Sequence, m_PropsToRoom and m_SoundsUseFade are not
    // written).
    void Init();
    void SetRoom(CRoomRuntime* inRoom, GFScriptSequence* inSequence);
    // Once: the script's sounds stopped, every spawned object told the scene is gone
    // (SetScene), stopped (Stop) and detached from the engine, the sequence's props dropped
    // (ClearProps), both names freed.
    void Teardown();
    // One Thorn object per entity of the engine (ScriptSpawn.cpp).
    void Spawn();

    // A START_SOUND event of a created, non-player sound
    // entity: its archetype, object, span and flags into Out. False otherwise.
    bool CollectSoundEvent(int eventID, GFScriptSoundEvent* out);
    // One list entry per event CollectSoundEvent accepts.
    void CollectSoundEvents();
    // Every entry not started yet: a plain archetype acquired, a streamer started through
    // PlayClientSoundArch (alternate start 1); marked started either way.
    void StartScriptSounds();
    // The longest time a held voice line still runs past the clock, 0 for none.
    int GetSoundTailMs();
    // Every started entry: an archetype released, a streamed handle
    // stopped and released; not started any more.
    void StopScriptSounds();
    // The first entry holding handle leaves the list. Callers:
    // CThornSound's destructor and StopSound (ScriptSound.cpp).
    void RemoveSoundEvent(ISoundSource* handle);
    // The streamed handle of eventID restarted at offset (entry found, handle held), or a new
    // source for it (PlayClientSoundArch, alternate start 0). Caller: CThornSound::StartSound.
    ISoundSource* PlayStreamedSoundEvent(int eventID, int offset);

    // Bind the engine and play: spawn, the sound events, then IScriptEngine SetLooping,
    // StartPlayback and TickPlayback(0).
    void Start(IScriptEngine* inEngine, char const* inScriptFile, int inBindMode,
               unsigned char inLoop, unsigned char inOwnScript, unsigned char inApplySpatial,
               int inPriority, unsigned char inFade, char const* inName,
               unsigned char inPropsToRoom, unsigned char inSoundsUseFade);
    // Advance the clock by ms (or run out a paused script); true once finished.
    bool Update(int ms);
    // IScriptEngine StopPlayback, then StartPlayback(0).
    void Restart();
    // DrawEffects on every spawned object.
    void DrawEffects(ICamera* camera);
    // The prop behind entity index is (un)detached: its engine instance (GetEngineInstance)
    // goes to the sequence's SetPropDetached. Callers: ConnectHardpoints / DisconnectHardpoints
    // of CThornCompound and CThornDeformable, with 1 / 0.
    void SetEntityPropDetached(int index, unsigned char detached);
    // m_Paused = 1: the next Update runs the script out.
    void Pause();
    // Update by the remaining time scaled by Scale
    // (rounded; one more millisecond unless Scale < 1).
    void Advance(float scale);

    // --- the spawn's factories (ScriptSpawn.cpp) -----------------------------------
    CThornScene* SpawnScene(ThornEntitySnap const* snap);
    void ApplySpecialMarker(ThornEntitySnap const* snap, CThornComponent* obj);
    CThornComponent* SpawnMarker(ThornEntitySnap const* snap);
    CThornComponent* SpawnMonitor(ThornEntitySnap const* snap);
    void ApplySpecialCamera(ThornEntitySnap const* snap, CThornComponent* obj,
                            float const* cameraProps4);
    CThornComponent* SpawnCamera(ThornEntitySnap const* snap);
    CThornComponent* SpawnCameraReference(ThornEntitySnap const* snap);
    CThornComponent* SpawnCompound(int index, ThornEntitySnap const* snap);
    CThornComponent* SpawnDeformable(int index, ThornEntitySnap const* snap);
    CThornComponent* SpawnSound(int index, ThornEntitySnap const* snap);
    CThornComponent* SpawnPlayerEngineSound(ThornEntitySnap const* snap);
    CThornComponent* SpawnSoundReference(ThornEntitySnap const* snap);
    CThornComponent* SpawnLight(ThornEntitySnap const* snap);
    CThornComponent* SpawnLightReference(ThornEntitySnap const* snap);
    CThornComponent* SpawnPsys(ThornEntitySnap const* snap);
    CThornComponent* SpawnPlayerEnginePsys(ThornEntitySnap const* snap);
    // What a COMPOUND entity drives.
    void ResolveCompoundTarget(int index, CRoomObject** outObject, long* outInstance,
                               void** outAnimScript, Csys* outOffset, int* outCategory,
                               unsigned char* outUseScene);
    // The character a DEFORMABLE entity drives.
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
    Csys m_Frame;                       // identity; every Thorn object's base ctor copies it
    CRoomRuntime* m_Room;               // the room this script plays in
    GFScriptSequence* m_Sequence;      // the sequence that runs it
    GFMirrorDatabase* m_Mirror;        // the sequence's m_Mirror (GFScriptSequence::StartEntry)
    IScriptEngine* m_Engine;
    int m_Duration;                     // IScriptEngine::GetScriptDuration
    unsigned char m_Paused;            // Pause(); CThornSound::StartSound skips while set
    unsigned char m_TornDown;          // Teardown ran
    CThornComponent** m_Spawned;        // one Thorn object per entity, or null
    int m_SpawnedCount;
    int m_BindMode;                     // how a DEFORMABLE's actor is found (ResolveCharacter)
    unsigned char m_Loop;              // IScriptEngine::SetLooping
    // A character's own script (CCharacterObject::CreateOwnScript); handed to
    // CCharacterObject::TakeOverForScript by the spawn (the own script is kept) and to
    // CCharacterObject::ResetScriptState by CThornDeformable::Stop (it is let go).
    unsigned char m_OwnScript;
    unsigned char m_ApplySpatial;      // 1: the spawn writes each entity's initial pose
    int m_Priority;                     // camera pool priority ("priority" of the SCENE)
    unsigned char m_PropsToRoom;       // a spawned prop goes to the room, not the sequence
    unsigned char m_Fade;              // fade to black at the end
    unsigned char m_FadeStarted;
    unsigned char m_Finished;
    unsigned char m_SoundsUseFade;     // handed to every CThornSound (SetUseScriptFade)
    unsigned char m_PlayerActor;       // a DEFORMABLE bound the player
    Csys m_PlayerCsys;                  // that DEFORMABLE's character frame (GetCharacterCsys)
    float m_PlayerFloorHeight;          // the character's floor height
    void* m_PlayerDeformInstance;
    CCharacterObject* m_PlayerCharacter;
    char* m_Name;                       // malloc'd (Start)
    char* m_ScriptFile;                 // malloc'd (Start)
    std::list<GFScriptSoundEvent> m_SoundEvents;
};

// Character objects by name: the characters a sequence plays with (RoomControl adds the
// room's). A list of {object, name}.
class GFMirrorDatabase
{
public:
    // The empty list.
    GFMirrorDatabase();
    // Every node freed, the list gone.
    ~GFMirrorDatabase();

    // Append {object, objName}; a null objName is "".
    void Add(CCharacterObject* object, char const* objName);
    // The first object, or null.
    CCharacterObject* First() const;
    // The first object whose name matches (stricmp), or null.
    CCharacterObject* Find(char const* objName) const;

    struct Entry
    {
        CCharacterObject* Object;
        std::string Name;
    };

    std::list<Entry> Entries;
};

// levels times DALib::g_Engine->GetInstanceParent up from instance; levels not positive
// returns instance itself. Caller: CThornDeformable::StartIk with the descriptor's
// count_to_root.
InstanceIndex GFEngineInstanceAncestor(InstanceIndex instance, int levels);

// ---------------------------------------------------------------------------------------
// Thorn script scans the Gf script sequence runs over a loaded script (callers:
// GFScriptSequence::Setup and GFScriptSequence::StopPlayback).
// ---------------------------------------------------------------------------------------
struct IScriptEngine;

// Every START_MOTION event's animation (ThornMotionEventDesc::Animation) is queued in the
// CharacterInfo database (QueueScript) when acquire is set, released (ReleaseScriptByName)
// otherwise. A null script does nothing.
void GFScriptCharacterAnimations(IScriptEngine* script, bool acquire);

// Out-bytes cleared, then among the SOUND entities a template
// "BackgroundAmbient" sets *OutAmbient and "BackgroundMusic" sets *OutMusic (stricmp; either
// out may be null).
void GFScriptFindBackgroundAudio(IScriptEngine* script, unsigned char* outAmbient,
                                 unsigned char* outMusic);

// IScriptEngine::GetEntityDesc on every entity, the results dropped. Both callers pass
// acquire -- true from the setup, false from the stop, the same flag they give
// GFScriptCharacterAnimations -- and the body never reads it.
void GFScriptTouchEntities(IScriptEngine* script, bool acquire);

// ThornScriptLoad (Common) on path, unless path leaves the game's data folder as ReadFile
// resolves it (a leading '\' or '/', a ':' anywhere, a leading "..", or a ".." component that
// climbs above the start); such a name gets what a missing script file gets: an ERROR line and
// null. The original loads any name. A null or empty path goes to ThornScriptLoad as it is.
IScriptEngine* GFLoadScriptEngine(char const* path);

#include "ScriptSequence.h"
