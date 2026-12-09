// GFScript (one loaded .thn script bound to its room), the Gf mirror property database, the
// helpers the sequence runs over a loaded script's IScriptEngine, and the port's script load
// that keeps a script name inside the data folder (GFLoadScriptEngine).
//
// The classes are declared in Script.h; the sequence and the manager are in
// ScriptSequence.cpp, entity spawning is in ScriptSpawn.cpp.
//
// Retail: freelancer.exe, Client\Gf\Script.cpp and Client\Gf\MirrorDatabase.h.

#include "Script.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "GameFlow/CharacterInfoDB.h"
#include "Common/INIReader.h"   // RefreshLoadingProgress
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "DACOM/DACOM.h"
#include "Common/Graphics/FadeToBlack.h"
#include "GameFlow/GF.h"
#include "GameFlow/CharacterObject.h" // CCharacterObject (slot 3, deleting dtor)
#include "ThornCamera.h"
#include "ScriptLight.h"
#include "ThornScene.h"
#include "ThornComponent.h"
#include "ScriptSound.h"
#include "Common/Mouse.h"
#include "NeuroNet/Missions/KnowledgeMap.h"  // KnowledgeMapLookupFmtStr (FUN_00459ad0)
#include "Network/LoginMgr.h"      // g_Server (DAT_0067ecd0)
#include "NeuroNet/NavMap/NNNavMap.h"      // NavMapRequestFocus (FUN_004a2aa0)
#include "NeuroNet/Dialogs/NNOfferDialog.h"
#include "Interface/WinFactory.h"    // WinFactoryCreate (FUN_0059db20)
#include "Common/Audio/ClientSoundArch.h"
#include "GameFlow/LocationController.h"
#include "NeuroNet/NNArrivalText.h"
#include "GameFlow/ObjectProp.h"
#include "Space/PlayerSpawn.h"   // GetPlayerConnectionID (DAT_00673344)
#include "GameFlow/RoomCamera.h"
#include "GameFlow/RoomControl.h"
#include "Common/Audio/ISound.h"
#include "Common/Audio/SoundConfig.h"
#include "SoundManager/SoundManager.h"
#include "Space/Letterbox.h"
#include "Thorn/Thorn.h"
#include "Port/TextOrEmpty.h"

#include <math.h>
#include <string.h>

// =========================================================================================
// GFScript
// =========================================================================================

// FUN_0044eab0. +0x34, +0x5c and +0x60 are not written by retail here (FUN_0044ece0 /
// FUN_0044f720 write them before anything reads them); the port zeroes them.
GFScript::GFScript()
    : m_Sequence(nullptr),
      m_PropsToRoom(0),
      m_SoundsUseFade(0)
{
    Init();
}

// Spawned objects are deleted through identity slot 13 (the scalar deleting dtor).
// Retail: 0x0044eb20
GFScript::~GFScript()
{
    int index = 0;
    for (index = 0; index < m_SpawnedCount; ++index)
    {
        if (m_Spawned[index] != nullptr)
            delete m_Spawned[index];
        m_Spawned[index] = nullptr;
    }
    delete[] m_Spawned;
    m_Spawned = nullptr;
    m_SoundEvents.clear();
}

// +0x34, +0x5c and +0x60 are not touched.
// Retail: 0x0044ebf0
void GFScript::Init()
{
    m_Frame.SetIdentity();
    m_Room = nullptr;
    m_Mirror = nullptr;
    m_Engine = nullptr;
    m_Duration = 0;
    m_Paused = 0;
    m_TornDown = 0;
    m_Spawned = nullptr;
    m_SpawnedCount = 0;
    m_Finished = 0;
    m_PlayerActor = 0;
    m_PlayerCharacter = nullptr;
    m_PlayerCsys.SetIdentity();
    m_PlayerFloorHeight = 0.0f;
    m_PlayerDeformInstance = nullptr;
    m_BindMode = 0;
    m_Loop = 0;
    m_OwnScript = 0;
    m_ApplySpatial = 1;
    m_Priority = 0;
    m_Fade = 0;
    m_FadeStarted = 0;
    m_Name = nullptr;
    m_ScriptFile = nullptr;
}

// Retail: 0x0044ece0
void GFScript::SetRoom(CRoomRuntime* inRoom, GFScriptSequence* inSequence)
{
    m_Room = inRoom;
    m_Sequence = inSequence;
}

// The engine is not tested for null. The spawned objects themselves stay (the
// dtor deletes them).
// Retail: 0x0044ed00
void GFScript::Teardown()
{
    if (m_TornDown != 0)
        return;
    StopScriptSounds();
    int index = 0;
    for (index = 0; index < m_SpawnedCount; ++index)
    {
        CThornComponent* const object = m_Spawned[index];
        if (object == nullptr)
            continue;
        object->SetScene(nullptr);
        m_Spawned[index]->Stop();
        m_Engine->DetachEntity(index);
    }
    m_Engine = nullptr;
    m_Sequence->ClearProps();
    m_Mirror = nullptr;
    MallocStrfree(&m_Name);
    MallocStrfree(&m_ScriptFile);
    m_TornDown = 1;
}

// Every early exit leaves the rest of Out as it was, including the fields
// already written.
// Retail: 0x0044f270
bool GFScript::CollectSoundEvent(int eventID, GFScriptSoundEvent* out)
{
    if (m_Engine == nullptr)
        return false;
    ThornEventDesc const* const event =
        static_cast<ThornEventDesc const*>(m_Engine->GetEventByID(eventID));
    if (event->Type != THORN_TYPE_START_SOUND)
        return false;
    out->StartMs = event->StartMs;
    out->EndMs = event->StartMs + event->DurationMs;
    out->Loop = (unsigned char)(((unsigned)event->Flags >> 3) & 1);
    int const entityIndex = event->PrimaryIndex;
    ThornEntitySnap const* const snap =
        static_cast<ThornEntitySnap const*>(m_Engine->GetEntityDesc(entityIndex));
    if (snap->Type != THORN_ENTITY_SOUND)
        return false;
    if ((snap->Flags & 1) != 0)
        return false;
    out->Spatial = (unsigned char)(((unsigned)snap->Flags >> 1) & 1);
    if (_stricmp(snap->TemplateName, "PlayerShipSound") == 0)
        return false;
    CThornComponent* const object = m_Spawned[entityIndex];
    if (object == nullptr)
        return false;
    CThornSound* const sound = static_cast<CThornSound*>(object);
    out->Arch = sound->GetArch();
    out->Sound = sound;
    return true;
}

// Retail: 0x0044f310
void GFScript::CollectSoundEvents()
{
    if (m_Engine == nullptr)
        return;
    int const count = (int)m_Engine->GetEventCount();
    int index = 0;
    for (index = 0; index < count; ++index)
    {
        ThornEventDesc const* const event =
            static_cast<ThornEventDesc const*>(m_Engine->GetEventByIndex(index));
        GFScriptSoundEvent local;
        memset(&local, 0, sizeof(local));
        if (!CollectSoundEvent(event->UniqueID, &local))
            continue;
        local.EventID = event->UniqueID;
        local.Handle = nullptr;
        local.Started = 0;
        m_SoundEvents.push_back(local);
    }
}

// A node is marked started even without an archetype.
// Retail: 0x0044f410
void GFScript::StartScriptSounds()
{
    std::list<GFScriptSoundEvent>::iterator it = m_SoundEvents.begin();
    for (; it != m_SoundEvents.end(); ++it)
    {
        GFScriptSoundEvent& node = *it;
        if (node.Started != 0)
            continue;
        Archetype::ISound* const arch = node.Arch;
        if (arch != nullptr)
        {
            if (arch->IsStreamer() == 0)
            {
                arch->Acquire();
            }
            else
            {
                SoundPlayKey key = {};
                key.Flags = MakeSoundKeyFlags(arch->IsStreamer(), node.Spatial, node.Loop);
                ISoundSource* handle = nullptr;
                PlayClientSoundArch(arch, &key, &handle, 1);
                node.Handle = handle;
            }
        }
        node.Started = 1;
    }
}

// FUN_0044f500. The engine is not tested; IsHoldingScript is FUN_00457380.
int GFScript::GetSoundTailMs()
{
    int tail = 0;
    int const clock = m_Engine->GetClockMs();
    std::list<GFScriptSoundEvent>::iterator it = m_SoundEvents.begin();
    for (; it != m_SoundEvents.end(); ++it)
    {
        if (it->Sound == nullptr)
            continue;
        if (!it->Sound->IsHoldingScript())
            continue;
        int const remaining = it->EndMs - clock;
        if (remaining > tail)
            tail = remaining;
    }
    return tail;
}

// A node is marked not started even without an archetype.
// Retail: 0x0044f550
void GFScript::StopScriptSounds()
{
    std::list<GFScriptSoundEvent>::iterator it = m_SoundEvents.begin();
    for (; it != m_SoundEvents.end(); ++it)
    {
        GFScriptSoundEvent& node = *it;
        if (node.Started == 0)
            continue;
        Archetype::ISound* const arch = node.Arch;
        if (arch != nullptr)
        {
            if (arch->IsStreamer() == 0)
            {
                arch->Release();
            }
            else if (node.Handle != nullptr)
            {
                ISoundSource* const handle = node.Handle;
                handle->Stop();
                handle->Release();
                node.Handle = nullptr;
            }
        }
        node.Started = 0;
    }
}

// Retail: 0x0044f5c0
void GFScript::RemoveSoundEvent(ISoundSource* handle)
{
    if (handle == nullptr)
        return;
    std::list<GFScriptSoundEvent>::iterator it = m_SoundEvents.begin();
    for (; it != m_SoundEvents.end(); ++it)
    {
        if (it->Handle == handle)
        {
            m_SoundEvents.erase(it);
            return;
        }
    }
}

// FUN_0044f610. A held handle is restarted (FUN_0042a2a0, result dropped). Otherwise a new
// source is started (FUN_00428680, bAltStart 0) and answered, not stored in any node.
ISoundSource* GFScript::PlayStreamedSoundEvent(int eventID, int offset)
{
    ISoundSource* result = nullptr;
    std::list<GFScriptSoundEvent>::iterator it = m_SoundEvents.begin();
    for (; it != m_SoundEvents.end(); ++it)
    {
        if (it->EventID != eventID)
            continue;
        if (it->Handle == nullptr)
            break;

        ISoundSource* const handle = it->Handle;
        RestartClientStreamedSound(handle, it->Arch, offset);
        it->Started = 0;
        return handle;
    }

    GFScriptSoundEvent local;
    memset(&local, 0, sizeof(local));
    if (!CollectSoundEvent(eventID, &local))
        return result;

    Archetype::ISound* const arch = local.Arch;
    SoundPlayKey key = {};
    key.Flags = MakeSoundKeyFlags(arch->IsStreamer(), local.Spatial, local.Loop);
    key.Offset = (unsigned)offset;
    PlayClientSoundArch(arch, &key, &result, 0);
    return result;
}

// The name is copied into +0xa0 without freeing the old one (retail); the file
// is freed first.
// Retail: 0x0044f720
void GFScript::Start(IScriptEngine* inEngine, char const* inScriptFile, int inBindMode,
                      unsigned char inLoop, unsigned char inOwnScript,
                      unsigned char inApplySpatial, int inPriority, unsigned char inFade,
                      char const* inName, unsigned char inPropsToRoom,
                      unsigned char inSoundsUseFade)
{
    m_Engine = inEngine;
    m_BindMode = inBindMode;
    m_OwnScript = inOwnScript;
    m_ApplySpatial = inApplySpatial;
    m_Loop = inLoop;
    m_PropsToRoom = inPropsToRoom;
    m_Fade = inFade;
    m_Priority = inPriority;
    m_FadeStarted = 0;
    m_SoundsUseFade = inSoundsUseFade;
    MallocStrcpy(&m_Name, inName);
    MallocStrfree(&m_ScriptFile);
    MallocStrcpy(&m_ScriptFile, inScriptFile);
    if (m_Engine == nullptr)
        return;
    m_Duration = m_Engine->GetScriptDuration();
    Spawn();
    CollectSoundEvents();
    StartScriptSounds();
    m_Engine->SetLooping(m_Loop);
    m_Engine->StartPlayback(0);
    m_Engine->TickPlayback(0);
}

// FUN_0044f7f0. The clock compare is unsigned; the remaining time is loaded as an unsigned
// 64-bit integer. The fade starts once the remaining seconds are not above the fade duration
// DAT_0061650c (FUN_00412070 / FUN_00412050).
bool GFScript::Update(int ms)
{
    if (m_Engine == nullptr)
    {
        m_Finished = 1;
        return m_Finished != 0;
    }
    if (m_Finished == 0)
    {
        if (m_Paused == 0)
        {
            m_Engine->TickPlayback(GetSoundTailMs() + ms);
            int const clock = m_Engine->GetClockMs();
            if (m_Loop == 0 && (unsigned)clock >= (unsigned)m_Duration)
                m_Finished = 1;
            if (m_Fade != 0 && m_FadeStarted == 0)
            {
                unsigned const remainingMs =
                    (unsigned)m_Duration - (unsigned)clock;
                // The first compare is on the unrounded product still on the x87 stack; the
                // float copy feeds the rest.
                double const secondsExact = (double)remainingMs * 0.001;
                float const seconds = (float)secondsExact;
                if (!(secondsExact > (double)GetFadeDuration()))
                {
                    if (seconds > 0.0f)
                        SetFadeTarget(1.0f, (float)(1.0 / (double)seconds));
                    else
                        SetFadeImmediate(1.0f);
                    m_FadeStarted = 1;
                }
            }
        }
        else
        {
            m_Engine->TickPlayback(m_Duration - m_Engine->GetClockMs());
            if (m_Fade != 0)
            {
                SetFadeImmediate(1.0f);
                m_FadeStarted = 1;
            }
            m_Finished = 1;
            m_Paused = 0;
        }
    }
    if (m_Finished == 0)
        return m_Finished != 0;

    m_Engine->TickPlayback(100);
    if (m_Fade != 0)
    {
        SetFadeImmediate(1.0f);
        m_FadeStarted = 1;
    }
    return m_Finished != 0;
}

// Retail: 0x0044f950
void GFScript::Restart()
{
    if (m_Engine == nullptr)
        return;
    m_Engine->StopPlayback();
    m_Engine->StartPlayback(0);
}

// Retail: 0x0044f970
void GFScript::DrawEffects(ICamera* camera)
{
    int index = 0;
    for (index = 0; index < m_SpawnedCount; ++index)
    {
        if (m_Spawned[index] != nullptr)
            m_Spawned[index]->DrawEffects(camera);
    }
}

// FUN_0044f9a0. No null check on the entity or the sequence -- the callers only get here for an
// index FUN_0044fdd0 / FUN_0044ff30 just used.
void GFScript::SetEntityPropDetached(int index, unsigned char detached)
{
    InstanceIndex instance = m_Spawned[index]->GetEngineInstance();
    m_Sequence->SetPropDetached(instance, detached);
}

// Retail: 0x0044f9d0
void GFScript::Pause()
{
    m_Paused = 1;
}

// One more millisecond unless Scale < 1.0 (a NaN Scale counts as less).
// Retail: 0x0044f9e0
void GFScript::Advance(float scale)
{
    unsigned const remainingMs =
        (unsigned)m_Duration - (unsigned)m_Engine->GetClockMs();
    if (remainingMs == 0)
        return;
    double const scaled =
        (double)remainingMs * (double)scale + 0.5;
    int ms = (int)floor(scaled);
    if (!((double)scale < 1.0))
        ++ms;
    Update(ms);
}

// No check for a -1 instance on the way (the one caller tests the result
// afterwards).
// Retail: 0x0044fa60
InstanceIndex GFEngineInstanceAncestor(InstanceIndex instance, int levels)
{
    InstanceIndex current = instance;
    if (levels <= 0)
        return current;

    int remaining = levels;
    do
    {
        current = DALib::g_Engine->GetInstanceParent(current);
        --remaining;
    } while (remaining != 0);
    return current;
}

// Retail: 0x0044fa90
void GFScriptCharacterAnimations(IScriptEngine* script, bool acquire)
{
    if (script == nullptr)
        return;
    int const count = (int)script->GetEventCount();
    for (int index = 0; index < count; ++index)
    {
        ThornMotionEventDesc const* const desc =
            static_cast<ThornMotionEventDesc const*>(script->GetEventByIndex(index));
        if (desc->Type != THORN_TYPE_START_MOTION)
            continue;
        // FUN_00435320 (queue) or FUN_00434eb0 (release).
        if (acquire)
            GetCharacterInfoDB()->QueueScript(desc->Animation);
        else
            GetCharacterInfoDB()->ReleaseScriptByName(desc->Animation);
    }
}

// Retail: 0x0044faf0
void GFScriptFindBackgroundAudio(IScriptEngine* script, unsigned char* outAmbient,
                                 unsigned char* outMusic)
{
    if (outAmbient != nullptr)
        *outAmbient = 0;
    if (outMusic != nullptr)
        *outMusic = 0;
    if (script == nullptr)
        return;
    int const count = (int)script->GetEntityCount();
    for (int index = 0; index < count; ++index)
    {
        ThornEntitySnap const* const entity =
            static_cast<ThornEntitySnap const*>(script->GetEntityDesc(index));
        if (entity->Type != THORN_ENTITY_SOUND)
            continue;
        unsigned char* out = nullptr;
        if (_stricmp(entity->TemplateName, "BackgroundAmbient") == 0)
            out = outAmbient;
        else if (_stricmp(entity->TemplateName, "BackgroundMusic") == 0)
            out = outMusic;
        else
            continue;
        if (out != nullptr)
            *out = 1;
    }
}

void GFScriptTouchEntities(IScriptEngine* script, bool acquire)
{
    // FUN_0044fb80: slot 6 count, slot 9 per entity, nothing kept. bAcquire is passed by both
    // callers and never read by retail.
    (void)acquire;
    if (script == nullptr)
        return;
    int const count = (int)script->GetEntityCount();
    for (int index = 0; index < count; ++index)
        script->GetEntityDesc(index);
}

// =========================================================================================
// GFMirrorDatabase
// =========================================================================================

// Retail: 0x004539b0
GFMirrorDatabase::GFMirrorDatabase()
{
}

// Retail: 0x004539e0
GFMirrorDatabase::~GFMirrorDatabase()
{
    Entries.clear();
}

// FUN_00453a40. A null name is "" (DAT_005c865c).
void GFMirrorDatabase::Add(CCharacterObject* object, char const* objName)
{
    Entry entry;
    entry.Object = object;
    entry.Name = TextOrEmpty(objName);
    Entries.push_back(entry);
}

// Retail: 0x00453b50
CCharacterObject* GFMirrorDatabase::First() const
{
    if (Entries.empty())
        return nullptr;
    return Entries.front().Object;
}

// A node with null string storage reads as "".
// Retail: 0x00453b60
CCharacterObject* GFMirrorDatabase::Find(char const* objName) const
{
    std::list<Entry>::const_iterator it = Entries.begin();
    for (; it != Entries.end(); ++it)
    {
        if (_stricmp(it->Name.c_str(), objName) == 0)
            return it->Object;
    }
    return nullptr;
}

// Helpers local to this file.
namespace
{
    bool IsScriptPathSeparator(char value)
    {
        return value == '\\' || value == '/';
    }

    // True when Path names a file outside the data folder as ReadFile resolves it. ThornScriptLoad
    // hands the name to the data file system (DALib::g_Data), whose root is the data folder; retail
    // ReadFile joins the two (06b74514..06b7462c, the same code as 06b75420): a name with a leading
    // '\' or '/' or a ':' as its second character is used as it is; otherwise the root comes first,
    // one leading ".\" is dropped, and every leading ".." (two dots, with or without a separator
    // after them) removes the root's last folder; the rest is appended and Windows resolves its "."
    // and ".." components when the file is opened.
    bool ScriptPathLeavesDataFolder(char const* path)
    {
        // A root, drive, UNC path, or a ':' anywhere (drive or stream).
        if (IsScriptPathSeparator(path[0]) || strchr(path, ':') != nullptr)
            return true;

        // ReadFile's leading "..".
        char const* rest = path;
        if (rest[0] == '.' && IsScriptPathSeparator(rest[1]))
            rest += 2;
        if (rest[0] == '.' && rest[1] == '.')
            return true;

        // A ".." component that climbs above the data folder.
        int depth = 0;
        char const* component = path;
        for (;;)
        {
            // On a double-byte code page the file API takes a lead byte and the byte after it as
            // one character, also when that byte is 0x5c: it is no separator then.
            char const* end = component;
            while (*end != '\0' && !IsScriptPathSeparator(*end))
            {
                if (IsDBCSLeadByte((BYTE)(*end)) && end[1] != '\0')
                    ++end;
                ++end;
            }
            size_t const length = (size_t)(end - component);
            if (length == 2 && component[0] == '.' && component[1] == '.')
            {
                --depth;
                if (depth < 0)
                    return true;
            }
            else if (length != 0 && !(length == 1 && component[0] == '.'))
            {
                ++depth;
            }
            if (*end == '\0')
                return false;
            component = end + 1;
        }
    }
} // namespace

IScriptEngine* GFLoadScriptEngine(char const* path)
{
    if (path != nullptr && path[0] != '\0')
    {
        if (ScriptPathLeavesDataFolder(path))
        {
            g_Fdump(FDUMP_ERROR, "*** ERROR: Cannot load script file %s (outside the data folder)\n",
                  path);
            return nullptr;
        }
    }
    return ThornScriptLoad(path);
}
