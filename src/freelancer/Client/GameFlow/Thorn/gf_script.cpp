// GFScript (one loaded .thn script bound to its room), the Gf mirror property database, the
// helpers the sequence runs over a loaded script's IScriptEngine, and the port's script load
// that keeps a script name inside the data folder (GFLoadScriptEngine).
//
// The classes are declared in gf_script.h; the sequence and the manager are in
// gf_script_sequence.cpp, entity spawning is in gf_script_spawn.cpp.
//
// Retail: freelancer.exe, Client\Gf\Script.cpp and Client\Gf\MirrorDatabase.cpp.

#include "GameFlow/Thorn/gf_script.h"

#include "GameFlow/Thorn/gf_script_internal.h"

#include "DALib/DALib.h"
#include "GameFlow/character_info.h"
#include "Common/Goods.h" // ThornScriptLoad / ThornScriptDestroy
#include "Common/INIReader.h"   // RefreshLoadingProgress
#include "Common/CmnMisc.h"  // malloc_strcpy / malloc_strfree, SpaceflightLocationID
#include "Server/Pub.h" // IServer::RTCDone / MissionResponse
#include "DACOM/DACOM.h"
#include "Common/Graphics/fade_to_black.h"
#include "GameFlow/gameflow.h"
#include "GameFlow/gf_character_object.h" // CCharacterObject (slot 3, deleting dtor)
#include "GameFlow/Thorn/gf_thorn_camera.h"
#include "GameFlow/Thorn/gf_thorn_light.h"
#include "GameFlow/Thorn/gf_thorn_scene.h"
#include "GameFlow/Thorn/gf_thorn_component.h"
#include "GameFlow/Thorn/gf_thorn_sound.h"
#include "Common/mouse.h"
#include "NeuroNet/Missions/knowledge_map.h"  // KnowledgeMapLookupFmtStr (FUN_00459ad0)
#include "Network/login_mgr.h"      // g_Server (DAT_0067ecd0)
#include "NeuroNet/NavMap/nn_navmap.h"      // NavMapRequestFocus (FUN_004a2aa0)
#include "NeuroNet/Dialogs/nn_offer_dialog.h"
#include "Interface/win_factory.h"    // WinFactoryCreate (FUN_0059db20)
#include "Common/Audio/sound_arch.h"
#include "GameFlow/location_controller.h"
#include "NeuroNet/nn_arrival_text.h"
#include "GameFlow/object_prop.h"
#include "Space/player_spawn.h"   // GetPlayerConnectionID (DAT_00673344)
#include "GameFlow/room_camera.h"
#include "GameFlow/room_control.h"
#include "Common/Audio/sound_archetype.h"
#include "Common/Audio/sound_config.h"
#include "SoundManager/SoundManager.h"
#include "Space/space_letterbox.h"
#include "Thorn/Thorn.h"
#include "Port/TextOrEmpty.h"

#include <math.h>
#include <string.h>

namespace
{
    // The play key FUN_00428680 takes (six dwords; flags byte at +4: bit 0 loop, bit 1 spatial,
    // bit 2 streamer).
    struct ScriptSoundKey
    {
        unsigned offset;
        unsigned flags;
        unsigned rest[4];
    };

    unsigned char MakeKeyFlags(unsigned char streamer, unsigned char spatial,
                               unsigned char loop)
    {
        // Retail's three bit-field inserts into a byte whose low three bits were cleared.
        unsigned char flags = 0;
        flags = (unsigned char)(flags ^ (((streamer << 2) ^ flags) & 4));
        flags = (unsigned char)(flags ^ (((spatial << 1) ^ flags) & 2));
        flags = (unsigned char)(flags ^ ((loop ^ flags) & 1));
        return flags;
    }
}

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

// FUN_0044eb20. Spawned objects are deleted through identity slot 13 (the scalar deleting dtor).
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

// FUN_0044ebf0. +0x34, +0x5c and +0x60 are not touched.
void GFScript::Init()
{
    SetIdentityCsys(m_Frame);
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
    SetIdentityCsys(m_PlayerCsys);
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

// FUN_0044ece0 (RET 8).
void GFScript::SetRoom(CRoomRuntime* inRoom, GFScriptSequence* inSequence)
{
    m_Room = inRoom;
    m_Sequence = inSequence;
}

// FUN_0044ed00. The engine is not tested for null. The spawned objects themselves stay (the
// dtor deletes them).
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

// FUN_0044f270. Every early exit leaves the rest of Out as it was, including the fields
// already written.
bool GFScript::CollectSoundEvent(int eventID, GFScriptSoundEvent* out)
{
    if (m_Engine == nullptr)
        return false;
    ThornEventDesc const* const event =
        static_cast<ThornEventDesc const*>(m_Engine->GetEventByID(eventID));
    if (event->type != THORN_TYPE_START_SOUND)
        return false;
    out->startMs = event->startMs;
    out->endMs = event->startMs + event->durationMs;
    out->loop = (unsigned char)(((unsigned)event->flags >> 3) & 1);
    int const entityIndex = event->primaryIndex;
    ThornEntitySnap const* const snap =
        static_cast<ThornEntitySnap const*>(m_Engine->GetEntityDesc(entityIndex));
    if (snap->type != THORN_ENTITY_SOUND)
        return false;
    if ((snap->flags & 1) != 0)
        return false;
    out->spatial = (unsigned char)(((unsigned)snap->flags >> 1) & 1);
    if (_stricmp(snap->templateName, "PlayerShipSound") == 0)
        return false;
    CThornComponent* const object = m_Spawned[entityIndex];
    if (object == nullptr)
        return false;
    CThornSound* const sound = static_cast<CThornSound*>(object);
    out->arch = sound->m_Arch;
    out->sound = sound;
    return true;
}

// FUN_0044f310.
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
        if (!CollectSoundEvent(event->uniqueID, &local))
            continue;
        local.eventID = event->uniqueID;
        local.handle = nullptr;
        local.started = 0;
        m_SoundEvents.push_back(local);
    }
}

// FUN_0044f410. A node is marked started even without an archetype.
void GFScript::StartScriptSounds()
{
    std::list<GFScriptSoundEvent>::iterator it = m_SoundEvents.begin();
    for (; it != m_SoundEvents.end(); ++it)
    {
        GFScriptSoundEvent& node = *it;
        if (node.started != 0)
            continue;
        Archetype::ISound* const arch = node.arch;
        if (arch != nullptr)
        {
            if (arch->IsStreamer() == 0)
            {
                arch->Acquire();
            }
            else
            {
                ScriptSoundKey key;
                memset(&key, 0, sizeof(key));
                key.flags = MakeKeyFlags(arch->IsStreamer(), node.spatial, node.loop);
                ISoundSource* handle = nullptr;
                PlayClientSoundArch(arch, reinterpret_cast<unsigned*>(&key),
                                    &handle, 1);
                node.handle = handle;
            }
        }
        node.started = 1;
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
        if (it->sound == nullptr)
            continue;
        if (!it->sound->IsHoldingScript())
            continue;
        int const remaining = it->endMs - clock;
        if (remaining > tail)
            tail = remaining;
    }
    return tail;
}

// FUN_0044f550. A node is marked not started even without an archetype.
void GFScript::StopScriptSounds()
{
    std::list<GFScriptSoundEvent>::iterator it = m_SoundEvents.begin();
    for (; it != m_SoundEvents.end(); ++it)
    {
        GFScriptSoundEvent& node = *it;
        if (node.started == 0)
            continue;
        Archetype::ISound* const arch = node.arch;
        if (arch != nullptr)
        {
            if (arch->IsStreamer() == 0)
            {
                arch->Release();
            }
            else if (node.handle != nullptr)
            {
                ISoundSource* const handle = node.handle;
                handle->Stop();
                handle->Release();
                node.handle = nullptr;
            }
        }
        node.started = 0;
    }
}

// FUN_0044f5c0.
void GFScript::RemoveSoundEvent(ISoundSource* handle)
{
    if (handle == nullptr)
        return;
    std::list<GFScriptSoundEvent>::iterator it = m_SoundEvents.begin();
    for (; it != m_SoundEvents.end(); ++it)
    {
        if (it->handle == handle)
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
        if (it->eventID != eventID)
            continue;
        if (it->handle == nullptr)
            break;

        ISoundSource* const handle = it->handle;
        RestartClientStreamedSound(handle, it->arch, offset);
        it->started = 0;
        return handle;
    }

    GFScriptSoundEvent local;
    memset(&local, 0, sizeof(local));
    if (!CollectSoundEvent(eventID, &local))
        return result;

    Archetype::ISound* const arch = local.arch;
    ScriptSoundKey key;
    memset(&key, 0, sizeof(key));
    key.flags = MakeKeyFlags(arch->IsStreamer(), local.spatial, local.loop);
    key.offset = (unsigned)offset;
    PlayClientSoundArch(arch, reinterpret_cast<unsigned*>(&key), &result, 0);
    return result;
}

// FUN_0044f720. The name is copied into +0xa0 without freeing the old one (retail); the file
// is freed first.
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

// FUN_0044f950.
void GFScript::Restart()
{
    if (m_Engine == nullptr)
        return;
    m_Engine->StopPlayback();
    m_Engine->StartPlayback(0);
}

// FUN_0044f970.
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

// FUN_0044f9d0.
void GFScript::Pause()
{
    m_Paused = 1;
}

// FUN_0044f9e0. One more millisecond unless Scale < 1.0 (a NaN Scale counts as less).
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

// FUN_0044fa60. No check for a -1 instance on the way (the one caller tests the result
// afterwards).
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

void GFScriptCharacterAnimations(IScriptEngine* script, bool acquire)
{
    // FUN_0044fa90.
    if (script == nullptr)
        return;
    int const count = (int)script->GetEventCount();
    for (int index = 0; index < count; ++index)
    {
        ThornMotionEventDesc const* const desc =
            static_cast<ThornMotionEventDesc const*>(script->GetEventByIndex(index));
        if (desc->common.type != THORN_TYPE_START_MOTION)
            continue;
        // FUN_00435320 (queue) or FUN_00434eb0 (release).
        if (acquire)
            GetCharacterInfoDB()->QueueScript(desc->animation);
        else
            GetCharacterInfoDB()->ReleaseScriptByName(desc->animation);
    }
}

void GFScriptFindBackgroundAudio(IScriptEngine* script, unsigned char* outAmbient,
                                 unsigned char* outMusic)
{
    // FUN_0044faf0.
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
        if (entity->type != THORN_ENTITY_SOUND)
            continue;
        unsigned char* out = nullptr;
        if (_stricmp(entity->templateName, "BackgroundAmbient") == 0)
            out = outAmbient;
        else if (_stricmp(entity->templateName, "BackgroundMusic") == 0)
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

// FUN_004539b0.
GFMirrorDatabase::GFMirrorDatabase()
{
}

// FUN_004539e0.
GFMirrorDatabase::~GFMirrorDatabase()
{
    m_Entries.clear();
}

// FUN_00453a40. A null name is "" (DAT_005c865c).
void GFMirrorDatabase::Add(CCharacterObject* object, char const* objName)
{
    Entry entry;
    entry.object = object;
    entry.name = TextOrEmpty(objName);
    m_Entries.push_back(entry);
}

// FUN_00453b50.
CCharacterObject* GFMirrorDatabase::First() const
{
    if (m_Entries.empty())
        return nullptr;
    return m_Entries.front().object;
}

// FUN_00453b60. A node with null string storage reads as "".
CCharacterObject* GFMirrorDatabase::Find(char const* objName) const
{
    std::list<Entry>::const_iterator it = m_Entries.begin();
    for (; it != m_Entries.end(); ++it)
    {
        if (_stricmp(it->name.c_str(), objName) == 0)
            return it->object;
    }
    return nullptr;
}

static bool IsScriptPathSeparator(char value)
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
static bool ScriptPathLeavesDataFolder(char const* path)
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
