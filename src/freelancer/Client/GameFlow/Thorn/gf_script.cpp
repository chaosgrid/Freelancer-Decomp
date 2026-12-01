// FGfScript (one loaded .thn script bound to its room), the Gf mirror property database, the
// helpers the sequence runs over a loaded script's IScriptEngine, and the port's script load
// that keeps a script name inside the data folder (GfLoadScriptEngine).
//
// The classes are declared in gf_script.h; the sequence and the manager are in
// gf_script_sequence.cpp, entity spawning is in gf_script_spawn.cpp.
//
// Retail: freelancer.exe, Client\Gf\Script.cpp and Client\Gf\MirrorDatabase.cpp.

#include "GameFlow/Thorn/gf_script.h"

#include "GameFlow/Thorn/gf_script_internal.h"

#include "DALib.h"
#include "GameFlow/character_info.h"
#include "common_goods.h" // ThornScriptLoad / ThornScriptDestroy
#include "common_ini.h"   // RefreshLoadingProgress
#include "common_misc.h"  // malloc_strcpy / malloc_strfree, SpaceflightLocationID
#include "server_pub.h" // IServer::RTCDone / MissionResponse
#include "dacom.h"
#include "Common/Graphics/fade_to_black.h"
#include "GameFlow/gameflow.h"
#include "GameFlow/gf_character_object.h" // FCharacterObject (slot 3, deleting dtor)
#include "GameFlow/Thorn/gf_thorn_camera.h"
#include "GameFlow/Thorn/gf_thorn_light.h"
#include "GameFlow/Thorn/gf_thorn_scene.h"
#include "GameFlow/Thorn/gf_thorn_component.h"
#include "GameFlow/Thorn/gf_thorn_sound.h"
#include "Common/mouse.h"
#include "NeuroNet/Missions/knowledge_map.h"  // KnowledgeMapLookupFmtStr (FUN_00459ad0)
#include "Network/login_mgr.h"      // G_Server (DAT_0067ecd0)
#include "NeuroNet/NavMap/nn_navmap.h"      // NavMapRequestFocus (FUN_004a2aa0)
#include "NeuroNet/Dialogs/nn_offer_dialog.h"
#include "Interface/win_factory.h"    // WinFactoryCreate (FUN_0059db20)
#include "Common/Audio/sound_arch.h"
#include "GameFlow/location_controller.h"
#include "NeuroNet/nn_arrival_text.h"
#include "GameFlow/object_prop.h"
#include "Space/player_spawn.h"   // GetPlayerConnectionId (DAT_00673344)
#include "GameFlow/room_camera.h"
#include "GameFlow/room_control.h"
#include "Common/Audio/sound_archetype.h"
#include "Common/Audio/sound_config.h"
#include "soundmanager.h"
#include "Space/space_letterbox.h"
#include "thorn_iface.h"

#include <math.h>
#include <string.h>

namespace
{
    // The play key FUN_00428680 takes (six dwords; flags byte at +4: bit 0 loop, bit 1 spatial,
    // bit 2 streamer).
    struct FScriptSoundKey
    {
        unsigned Offset;
        unsigned Flags;
        unsigned Rest[4];
    };

    unsigned char MakeKeyFlags(unsigned char bStreamer, unsigned char bSpatial,
                               unsigned char bLoop)
    {
        // Retail's three bit-field inserts into a byte whose low three bits were cleared.
        unsigned char Flags = 0;
        Flags = static_cast<unsigned char>(Flags ^ (((bStreamer << 2) ^ Flags) & 4));
        Flags = static_cast<unsigned char>(Flags ^ (((bSpatial << 1) ^ Flags) & 2));
        Flags = static_cast<unsigned char>(Flags ^ ((bLoop ^ Flags) & 1));
        return Flags;
    }
}

// =========================================================================================
// FGfScript
// =========================================================================================

// FUN_0044eab0. +0x34, +0x5c and +0x60 are not written by retail here (FUN_0044ece0 /
// FUN_0044f720 write them before anything reads them); the port zeroes them.
FGfScript::FGfScript()
    : Sequence(nullptr),
      bPropsToRoom(0),
      bSoundsUseFade(0)
{
    Init();
}

// FUN_0044eb20. Spawned objects are deleted through identity slot 13 (the scalar deleting dtor).
FGfScript::~FGfScript()
{
    int Index = 0;
    for (Index = 0; Index < SpawnedCount; ++Index)
    {
        if (Spawned[Index] != nullptr)
            delete Spawned[Index];
        Spawned[Index] = nullptr;
    }
    delete[] Spawned;
    Spawned = nullptr;
    SoundEvents.clear();
}

// FUN_0044ebf0. +0x34, +0x5c and +0x60 are not touched.
void FGfScript::Init()
{
    SetIdentityCsys(Frame);
    Room = nullptr;
    Mirror = nullptr;
    Engine = nullptr;
    Duration = 0;
    bPaused = 0;
    bTornDown = 0;
    Spawned = nullptr;
    SpawnedCount = 0;
    bFinished = 0;
    bPlayerActor = 0;
    PlayerCharacter = nullptr;
    SetIdentityCsys(PlayerCsys);
    PlayerFloorHeight = 0.0f;
    PlayerDeformInstance = nullptr;
    BindMode = 0;
    bLoop = 0;
    bOwnScript = 0;
    bApplySpatial = 1;
    Priority = 0;
    bFade = 0;
    bFadeStarted = 0;
    Name = nullptr;
    ScriptFile = nullptr;
}

// FUN_0044ece0 (RET 8).
void FGfScript::SetRoom(FRoomRuntime* InRoom, FGfScriptSequence* InSequence)
{
    Room = InRoom;
    Sequence = InSequence;
}

// FUN_0044ed00. The engine is not tested for null. The spawned objects themselves stay (the
// dtor deletes them).
void FGfScript::Teardown()
{
    if (bTornDown != 0)
        return;
    StopScriptSounds();
    int Index = 0;
    for (Index = 0; Index < SpawnedCount; ++Index)
    {
        FThornComponent* const Object = Spawned[Index];
        if (Object == nullptr)
            continue;
        Object->SetScene(nullptr);
        Spawned[Index]->Stop();
        Engine->DetachEntity(Index);
    }
    Engine = nullptr;
    Sequence->ClearProps();
    Mirror = nullptr;
    malloc_strfree(&Name);
    malloc_strfree(&ScriptFile);
    bTornDown = 1;
}

// FUN_0044f270. Every early exit leaves the rest of Out as it was, including the fields
// already written.
bool FGfScript::CollectSoundEvent(int EventId, FGfScriptSoundEvent* Out)
{
    if (Engine == nullptr)
        return false;
    FThornEventDesc const* const Event =
        static_cast<FThornEventDesc const*>(Engine->GetEventById(EventId));
    if (Event->Type != kThornTypeStartSound)
        return false;
    Out->StartMs = Event->StartMs;
    Out->EndMs = Event->StartMs + Event->DurationMs;
    Out->bLoop = static_cast<unsigned char>((static_cast<unsigned>(Event->Flags) >> 3) & 1);
    int const EntityIndex = Event->PrimaryIndex;
    FThornEntitySnap const* const Snap =
        static_cast<FThornEntitySnap const*>(Engine->GetEntityDesc(EntityIndex));
    if (Snap->Type != kThornEntitySound)
        return false;
    if ((Snap->Flags & 1) != 0)
        return false;
    Out->bSpatial = static_cast<unsigned char>((static_cast<unsigned>(Snap->Flags) >> 1) & 1);
    if (_stricmp(Snap->TemplateName, "PlayerShipSound") == 0)
        return false;
    FThornComponent* const Object = Spawned[EntityIndex];
    if (Object == nullptr)
        return false;
    FThornSound* const Sound = static_cast<FThornSound*>(Object);
    Out->Arch = Sound->Arch;
    Out->Sound = Sound;
    return true;
}

// FUN_0044f310.
void FGfScript::CollectSoundEvents()
{
    if (Engine == nullptr)
        return;
    int const Count = static_cast<int>(Engine->GetEventCount());
    int Index = 0;
    for (Index = 0; Index < Count; ++Index)
    {
        FThornEventDesc const* const Event =
            static_cast<FThornEventDesc const*>(Engine->GetEventByIndex(Index));
        FGfScriptSoundEvent Local;
        memset(&Local, 0, sizeof(Local));
        if (!CollectSoundEvent(Event->UniqueId, &Local))
            continue;
        Local.EventId = Event->UniqueId;
        Local.Handle = nullptr;
        Local.bStarted = 0;
        SoundEvents.push_back(Local);
    }
}

// FUN_0044f410. A node is marked started even without an archetype.
void FGfScript::StartScriptSounds()
{
    std::list<FGfScriptSoundEvent>::iterator It = SoundEvents.begin();
    for (; It != SoundEvents.end(); ++It)
    {
        FGfScriptSoundEvent& Node = *It;
        if (Node.bStarted != 0)
            continue;
        Archetype::ISound* const Arch = Node.Arch;
        if (Arch != nullptr)
        {
            if (Arch->IsStreamer() == 0)
            {
                Arch->Acquire();
            }
            else
            {
                FScriptSoundKey Key;
                memset(&Key, 0, sizeof(Key));
                Key.Flags = MakeKeyFlags(Arch->IsStreamer(), Node.bSpatial, Node.bLoop);
                ISoundSource* Handle = nullptr;
                PlayClientSoundArch(Arch, reinterpret_cast<unsigned*>(&Key),
                                    &Handle, 1);
                Node.Handle = Handle;
            }
        }
        Node.bStarted = 1;
    }
}

// FUN_0044f500. The engine is not tested; IsHoldingScript is FUN_00457380.
int FGfScript::GetSoundTailMs()
{
    int Tail = 0;
    int const Clock = Engine->GetClockMs();
    std::list<FGfScriptSoundEvent>::iterator It = SoundEvents.begin();
    for (; It != SoundEvents.end(); ++It)
    {
        if (It->Sound == nullptr)
            continue;
        if (!It->Sound->IsHoldingScript())
            continue;
        int const Remaining = It->EndMs - Clock;
        if (Remaining > Tail)
            Tail = Remaining;
    }
    return Tail;
}

// FUN_0044f550. A node is marked not started even without an archetype.
void FGfScript::StopScriptSounds()
{
    std::list<FGfScriptSoundEvent>::iterator It = SoundEvents.begin();
    for (; It != SoundEvents.end(); ++It)
    {
        FGfScriptSoundEvent& Node = *It;
        if (Node.bStarted == 0)
            continue;
        Archetype::ISound* const Arch = Node.Arch;
        if (Arch != nullptr)
        {
            if (Arch->IsStreamer() == 0)
            {
                Arch->Release();
            }
            else if (Node.Handle != nullptr)
            {
                ISoundSource* const Handle = Node.Handle;
                Handle->Stop();
                Handle->Release();
                Node.Handle = nullptr;
            }
        }
        Node.bStarted = 0;
    }
}

// FUN_0044f5c0.
void FGfScript::RemoveSoundEvent(ISoundSource* Handle)
{
    if (Handle == nullptr)
        return;
    std::list<FGfScriptSoundEvent>::iterator It = SoundEvents.begin();
    for (; It != SoundEvents.end(); ++It)
    {
        if (It->Handle == Handle)
        {
            SoundEvents.erase(It);
            return;
        }
    }
}

// FUN_0044f610. A held handle is restarted (FUN_0042a2a0, result dropped). Otherwise a new
// source is started (FUN_00428680, bAltStart 0) and answered, not stored in any node.
ISoundSource* FGfScript::PlayStreamedSoundEvent(int EventId, int Offset)
{
    ISoundSource* Result = nullptr;
    std::list<FGfScriptSoundEvent>::iterator It = SoundEvents.begin();
    for (; It != SoundEvents.end(); ++It)
    {
        if (It->EventId != EventId)
            continue;
        if (It->Handle != nullptr)
        {
            ISoundSource* const Handle = It->Handle;
            RestartClientStreamedSound(Handle, It->Arch, Offset);
            It->bStarted = 0;
            return Handle;
        }
        break;
    }

    FGfScriptSoundEvent Local;
    memset(&Local, 0, sizeof(Local));
    if (CollectSoundEvent(EventId, &Local))
    {
        Archetype::ISound* const Arch = Local.Arch;
        FScriptSoundKey Key;
        memset(&Key, 0, sizeof(Key));
        Key.Flags = MakeKeyFlags(Arch->IsStreamer(), Local.bSpatial, Local.bLoop);
        Key.Offset = static_cast<unsigned>(Offset);
        PlayClientSoundArch(Arch, reinterpret_cast<unsigned*>(&Key), &Result, 0);
    }
    return Result;
}

// FUN_0044f720. The name is copied into +0xa0 without freeing the old one (retail); the file
// is freed first.
void FGfScript::Start(IScriptEngine* InEngine, char const* InScriptFile, int InBindMode,
                      unsigned char bInLoop, unsigned char bInOwnScript,
                      unsigned char bInApplySpatial, int InPriority, unsigned char bInFade,
                      char const* InName, unsigned char bInPropsToRoom,
                      unsigned char bInSoundsUseFade)
{
    Engine = InEngine;
    BindMode = InBindMode;
    bOwnScript = bInOwnScript;
    bApplySpatial = bInApplySpatial;
    bLoop = bInLoop;
    bPropsToRoom = bInPropsToRoom;
    bFade = bInFade;
    Priority = InPriority;
    bFadeStarted = 0;
    bSoundsUseFade = bInSoundsUseFade;
    malloc_strcpy(&Name, InName);
    malloc_strfree(&ScriptFile);
    malloc_strcpy(&ScriptFile, InScriptFile);
    if (Engine == nullptr)
        return;
    Duration = Engine->GetScriptDuration();
    Spawn();
    CollectSoundEvents();
    StartScriptSounds();
    Engine->SetLooping(bLoop);
    Engine->StartPlayback(0);
    Engine->TickPlayback(0);
}

// FUN_0044f7f0. The clock compare is unsigned; the remaining time is loaded as an unsigned
// 64-bit integer. The fade starts once the remaining seconds are not above the fade duration
// DAT_0061650c (FUN_00412070 / FUN_00412050).
bool FGfScript::Update(int Ms)
{
    if (Engine == nullptr)
    {
        bFinished = 1;
        return bFinished != 0;
    }
    if (bFinished == 0)
    {
        if (bPaused == 0)
        {
            Engine->TickPlayback(GetSoundTailMs() + Ms);
            int const Clock = Engine->GetClockMs();
            if (bLoop == 0 && static_cast<unsigned>(Clock) >= static_cast<unsigned>(Duration))
                bFinished = 1;
            if (bFade != 0 && bFadeStarted == 0)
            {
                unsigned const RemainingMs =
                    static_cast<unsigned>(Duration) - static_cast<unsigned>(Clock);
                // The first compare is on the unrounded product still on the x87 stack; the
                // float copy feeds the rest.
                double const SecondsExact = static_cast<double>(RemainingMs) * 0.001;
                float const Seconds = static_cast<float>(SecondsExact);
                if (!(SecondsExact > static_cast<double>(GetFadeDuration())))
                {
                    if (Seconds > 0.0f)
                        SetFadeTarget(1.0f, static_cast<float>(1.0 / static_cast<double>(Seconds)));
                    else
                        SetFadeImmediate(1.0f);
                    bFadeStarted = 1;
                }
            }
        }
        else
        {
            Engine->TickPlayback(Duration - Engine->GetClockMs());
            if (bFade != 0)
            {
                SetFadeImmediate(1.0f);
                bFadeStarted = 1;
            }
            bFinished = 1;
            bPaused = 0;
        }
    }
    if (bFinished != 0)
    {
        Engine->TickPlayback(100);
        if (bFade != 0)
        {
            SetFadeImmediate(1.0f);
            bFadeStarted = 1;
        }
    }
    return bFinished != 0;
}

// FUN_0044f950.
void FGfScript::Restart()
{
    if (Engine == nullptr)
        return;
    Engine->StopPlayback();
    Engine->StartPlayback(0);
}

// FUN_0044f970.
void FGfScript::DrawEffects(ICamera* Camera)
{
    int Index = 0;
    for (Index = 0; Index < SpawnedCount; ++Index)
    {
        if (Spawned[Index] != nullptr)
            Spawned[Index]->DrawEffects(Camera);
    }
}

// FUN_0044f9a0. No null check on the entity or the sequence -- the callers only get here for an
// index FUN_0044fdd0 / FUN_0044ff30 just used.
void FGfScript::SetEntityPropDetached(int Index, unsigned char bDetached)
{
    InstanceIndex Instance = Spawned[Index]->GetEngineInstance();
    Sequence->SetPropDetached(Instance, bDetached);
}

// FUN_0044f9d0.
void FGfScript::Pause()
{
    bPaused = 1;
}

// FUN_0044f9e0. One more millisecond unless Scale < 1.0 (a NaN Scale counts as less).
void FGfScript::Advance(float Scale)
{
    unsigned const RemainingMs =
        static_cast<unsigned>(Duration) - static_cast<unsigned>(Engine->GetClockMs());
    if (RemainingMs == 0)
        return;
    double const Scaled =
        static_cast<double>(RemainingMs) * static_cast<double>(Scale) + 0.5;
    int Ms = static_cast<int>(floor(Scaled));
    if (!(static_cast<double>(Scale) < 1.0))
        ++Ms;
    Update(Ms);
}

// FUN_0044fa60. No check for a -1 instance on the way (the one caller tests the result
// afterwards).
InstanceIndex GfEngineInstanceAncestor(InstanceIndex Instance, int Levels)
{
    InstanceIndex Current = Instance;
    if (Levels > 0)
    {
        int Remaining = Levels;
        do
        {
            Current = DALib::g_Engine->GetInstanceParent(Current);
            --Remaining;
        } while (Remaining != 0);
    }
    return Current;
}

void GfScriptCharacterAnimations(IScriptEngine* Script, bool bAcquire)
{
    // FUN_0044fa90.
    if (Script == nullptr)
        return;
    int const Count = static_cast<int>(Script->GetEventCount());
    for (int Index = 0; Index < Count; ++Index)
    {
        FThornMotionEventDesc const* const Desc =
            static_cast<FThornMotionEventDesc const*>(Script->GetEventByIndex(Index));
        if (Desc->Common.Type != kThornTypeStartMotion)
            continue;
        // FUN_00435320 (queue) or FUN_00434eb0 (release).
        if (bAcquire)
            GetCharacterInfoDb()->QueueScript(Desc->Animation);
        else
            GetCharacterInfoDb()->ReleaseScriptByName(Desc->Animation);
    }
}

void GfScriptFindBackgroundAudio(IScriptEngine* Script, unsigned char* OutAmbient,
                                 unsigned char* OutMusic)
{
    // FUN_0044faf0.
    if (OutAmbient != nullptr)
        *OutAmbient = 0;
    if (OutMusic != nullptr)
        *OutMusic = 0;
    if (Script == nullptr)
        return;
    int const Count = static_cast<int>(Script->GetEntityCount());
    for (int Index = 0; Index < Count; ++Index)
    {
        FThornEntitySnap const* const Entity =
            static_cast<FThornEntitySnap const*>(Script->GetEntityDesc(Index));
        if (Entity->Type != kThornEntitySound)
            continue;
        unsigned char* Out = nullptr;
        if (_stricmp(Entity->TemplateName, "BackgroundAmbient") == 0)
            Out = OutAmbient;
        else if (_stricmp(Entity->TemplateName, "BackgroundMusic") == 0)
            Out = OutMusic;
        else
            continue;
        if (Out != nullptr)
            *Out = 1;
    }
}

void GfScriptTouchEntities(IScriptEngine* Script, bool bAcquire)
{
    // FUN_0044fb80: slot 6 count, slot 9 per entity, nothing kept. bAcquire is passed by both
    // callers and never read by retail.
    (void)bAcquire;
    if (Script == nullptr)
        return;
    int const Count = static_cast<int>(Script->GetEntityCount());
    for (int Index = 0; Index < Count; ++Index)
        Script->GetEntityDesc(Index);
}

// =========================================================================================
// FGfMirrorDatabase
// =========================================================================================

// FUN_004539b0.
FGfMirrorDatabase::FGfMirrorDatabase()
{
}

// FUN_004539e0.
FGfMirrorDatabase::~FGfMirrorDatabase()
{
    Entries.clear();
}

// FUN_00453a40. A null name is "" (DAT_005c865c).
void FGfMirrorDatabase::Add(FCharacterObject* Object, char const* ObjName)
{
    FEntry Entry;
    Entry.Object = Object;
    Entry.Name = ObjName != nullptr ? ObjName : "";
    Entries.push_back(Entry);
}

// FUN_00453b50.
FCharacterObject* FGfMirrorDatabase::First() const
{
    if (Entries.empty())
        return nullptr;
    return Entries.front().Object;
}

// FUN_00453b60. A node with null string storage reads as "".
FCharacterObject* FGfMirrorDatabase::Find(char const* ObjName) const
{
    std::list<FEntry>::const_iterator It = Entries.begin();
    for (; It != Entries.end(); ++It)
    {
        if (_stricmp(It->Name.c_str(), ObjName) == 0)
            return It->Object;
    }
    return nullptr;
}

static bool IsScriptPathSeparator(char Value)
{
    return Value == '\\' || Value == '/';
}

// True when Path names a file outside the data folder as ReadFile resolves it. ThornScriptLoad
// hands the name to the data file system (DALib::g_Data), whose root is the data folder; retail
// ReadFile joins the two (06b74514..06b7462c, the same code as 06b75420): a name with a leading
// '\' or '/' or a ':' as its second character is used as it is; otherwise the root comes first,
// one leading ".\" is dropped, and every leading ".." (two dots, with or without a separator
// after them) removes the root's last folder; the rest is appended and Windows resolves its "."
// and ".." components when the file is opened.
static bool ScriptPathLeavesDataFolder(char const* Path)
{
    // A root, drive, UNC path, or a ':' anywhere (drive or stream).
    if (IsScriptPathSeparator(Path[0]) || strchr(Path, ':') != nullptr)
        return true;

    // ReadFile's leading "..".
    char const* Rest = Path;
    if (Rest[0] == '.' && IsScriptPathSeparator(Rest[1]))
        Rest += 2;
    if (Rest[0] == '.' && Rest[1] == '.')
        return true;

    // A ".." component that climbs above the data folder.
    int Depth = 0;
    char const* Component = Path;
    for (;;)
    {
        // On a double-byte code page the file API takes a lead byte and the byte after it as
        // one character, also when that byte is 0x5c: it is no separator then.
        char const* End = Component;
        while (*End != '\0' && !IsScriptPathSeparator(*End))
        {
            if (IsDBCSLeadByte(static_cast<BYTE>(*End)) && End[1] != '\0')
                ++End;
            ++End;
        }
        size_t const Length = static_cast<size_t>(End - Component);
        if (Length == 2 && Component[0] == '.' && Component[1] == '.')
        {
            --Depth;
            if (Depth < 0)
                return true;
        }
        else if (Length != 0 && !(Length == 1 && Component[0] == '.'))
        {
            ++Depth;
        }
        if (*End == '\0')
            return false;
        Component = End + 1;
    }
}

IScriptEngine* GfLoadScriptEngine(char const* Path)
{
    if (Path != nullptr && Path[0] != '\0')
    {
        if (ScriptPathLeavesDataFolder(Path))
        {
            FDUMP(kFdumpError, "*** ERROR: Cannot load script file %s (outside the data folder)\n",
                  Path);
            return nullptr;
        }
    }
    return ThornScriptLoad(Path);
}
