// The per-system hub: entering and leaving a system, loading the system ini, the preload lists,
// the nebula list, texture panels, the background star sphere, and the per-frame tick of them.
//
// The globals are mapped in star_sys.h.
//
// Retail: freelancer.exe, Client\space\StarSys.cpp (with the m_StarSphere.h background object).

#include "Space/Environment/star_sys.h"

#include "Space/Environment/cli_asteroid.h"
#include "Space/Environment/nebula.h"
#include "Common/client_cliobj.h"
#include "Space/client_gameobj.h"
#include "Common/Graphics/client_mesh_load.h"
#include "Space/client_objdb.h"
#include "Common/Graphics/engine_light.h"
#include "Core/game_options.h"
#include "Core/globals.h"
#include "Common/Audio/sound_arch.h"
#include "Space/player_behavior.h"
#include "Space/player_spawn.h"
#include "Space/Environment/space_dust.h"
#include "Space/space_scene_obj_draw.h"
#include "Space/Environment/space_solar_world.h"
#include "Space/Cameras/space_camera.h" // CSpaceCamera: the listener camera
#include "Space/Environment/star_sphere.h" // StarSphereDestroyAll (FUN_0050c6e0)
#include "Space/Environment/texture_panels.h"
#include "Common/Graphics/texture_shapes.h"
#include "Space/Effects/tradelane_fx.h"
#include "Common/Audio/voice_profiles.h"

#include "DALib.h"
#include "common_casteroid.h"
#include "common_cequip.h"
#include "common_cobject.h"
#include "common_id.h"
#include "common_iface.h"
#include "common_ini.h"
#include "common_misc.h"
#include "common_physys.h"
#include "ivp/ivp_real_object.h" // IVP_Real_Object::client_data (+0xa4), the collision filter
#include "common_universe.h"
#include "dacom.h"
#include "dacom_iids.h"
#include "engine/engbase.h"
#include "render/IFLAppearance.h"
#include "soundmanager.h"

#include <cstring>
#include <list>

namespace
{
    char const* const g_StarSysFile = "E:\\FL\\Scratch\\Source\\Client\\space\\StarSys.cpp";
    char const* const g_StarSphereFile = "E:\\FL\\Scratch\\Source\\Client\\space\\StarSphere.h";

    // {voice, msg} pair of the [Archetype] voice = list (node payload 8 bytes, FUN_00553590).
    struct StarSysVoiceLine
    {
        unsigned voiceID;
        unsigned msgID;
    };

    // DAT_00679870 -- roots still loaded when the previous system was left (FUN_00554e20).
    std::list<Archetype::CRootArchetype*> g_KeepAliveRoots;
    // DAT_0067987c -- [Archetype] voice = pairs.
    std::list<StarSysVoiceLine> g_PreloadVoices;
    // DAT_00679888 -- [Archetype] snd = ids.
    std::list<unsigned> g_PreloadSounds;
    // DAT_00679894 -- [Archetype] archetype preloads.
    std::list<Archetype::CRootArchetype*> g_PreloadArchetypes;
    // DAT_006798a0 -- [Object] archetype= preloads (FUN_005547c0), released once the INI loaded.
    std::list<Archetype::CRootArchetype*> g_ObjectArchetypes;
    // DAT_006798ac -- the [TexturePanels] shape DB (static ctor LAB_00552e40, dtor LAB_00552e60).
    ShapeDB g_StarSysShapeDB;
    // DAT_006798c4 -- the nebulae of the current system.
    std::list<CNebulaEffect*> g_Nebulae;

    // DAT_006798d0..e4 -- the scripted music override (FUN_00553340 / FUN_00553380).
    // Retail .bss (no static initializer writes d0/d4/6c); FUN_005545a0 stores 1 / -1.0f /
    // 1000.0f on every system enter.
    unsigned char g_MusicOverrideNoFade = 0; // DAT_006798d0
    float g_MusicOverrideFade = 0.0f;        // DAT_006798d4
    unsigned g_MusicOverrideTrack = 0;       // DAT_006798d8
    unsigned g_MusicOverrideBattle = 0;      // DAT_006798dc
    unsigned g_MusicOverrideDanger = 0;      // DAT_006798e0
    unsigned g_MusicOverrideSpace = 0;       // DAT_006798e4
    // DAT_006798e8..f4 -- the system's own tracks ([Music] battle/danger/space; e8 is only
    // ever zeroed).
    unsigned g_MusicSystemOverride = 0;      // DAT_006798e8
    unsigned g_MusicSystemBattle = 0;        // DAT_006798ec
    unsigned g_MusicSystemDanger = 0;        // DAT_006798f0
    unsigned g_MusicSystemSpace = 0;         // DAT_006798f4

    // DAT_00679954 -- the current system.
    Universe::ISystem const* g_System = nullptr;

    // DAT_00679958..70 -- music state machine.
    // g_MusicState: the track the music state machine plays.
    enum MusicState
    {
        MUSIC_STATE_SPACE = 0,
        MUSIC_STATE_DANGER = 1,
        MUSIC_STATE_BATTLE = 2,
        MUSIC_STATE_OVERRIDE = 3,
        MUSIC_STATE_SILENT = 4 // the player's ship is jumping
    };
    int g_MusicState = MUSIC_STATE_SPACE;     // DAT_00679958
    unsigned g_MusicTrack = 0;               // DAT_0067995c
    unsigned char g_MusicCrossFading = 0;   // DAT_00679960
    float g_MusicCrossFadeTime = 0.0f;       // DAT_00679964
    unsigned char g_MusicBattleHit = 0;     // DAT_00679968
    float g_MusicDangerScanTime = 0.0f;      // DAT_0067996c
    unsigned char g_MusicDanger = 0;        // DAT_00679970

    // DAT_00679978 -- player collisions are not reported until this client time.
    double g_PlayerCollisionsSuppressedUntil = 0.0;

    // DAT_006140b4..b6 -- [System] space_color (.data initial {0, 0, 0x40}).
    unsigned char g_SpaceColor[3] = {0x00, 0x00, 0x40};

    // FUN_0054baf0 hands out the player's IObjRW; the CObject behind it is IObjInspectImpl's
    // CBase::Object.
    IObjRW* PlayerObjRW()
    {
        return GetPlayerObjRW();
    }

    CObject* PlayerCObject(IObjRW* player)
    {
        return static_cast<IObjInspectImpl*>(player)->m_Object;
    }

    // FUN_005416c0(id, 0) -- the client ObjDB lookup (ClientObjDB_FindObject).
    IObjRW* FindClientObject(unsigned id)
    {
        return ClientObjDB_FindObject(id, 0);
    }

    // ------------------------------------------------------------ FUN_00553100
    // Pin one [Object] archetype of the system file: resolve it by kind (0 simple, 2 solar,
    // 4 asteroid), build the companion's material cache, AddRef, remember it.
    enum PreloadArchKind
    {
        PRELOAD_ARCH_SIMPLE = 0,
        PRELOAD_ARCH_SOLAR = 2,
        PRELOAD_ARCH_ASTEROID = 4
    };
    void PreloadObjectArchetype(char const* name, int kind)
    {
        // Retail (0x0055315f / 0x005531b4, then 0x005531ef) goes on with the NAME pointer as the
        // archetype after a miss on a solar or asteroid lookup (an error is logged) and for an
        // unknown Kind, and preloads and AddRefs through it. The port skips the entry then (and
        // when GetSimple finds nothing), so nothing is pinned for it.
        Archetype::CRootArchetype* arch = nullptr;
        if (kind == PRELOAD_ARCH_SIMPLE)
        {
            IDString nick;
            nick.m_ID = CreateID(name);
            arch = Archetype::GetSimple(Archetype::GetSimpleID(nick));
        }
        else if (kind == PRELOAD_ARCH_SOLAR)
        {
            IDString nick;
            nick.m_ID = CreateID(name);
            unsigned const id = Archetype::GetSolarID(nick);
            if ((id & 0x3fffffff) != 0)
                arch = Archetype::GetSolar(id);
            else
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: unknown Solar archetype (%s)\n",
                      g_StarSysFile, 0x8a, name);
        }
        else if (kind == PRELOAD_ARCH_ASTEROID)
        {
            IDString nick;
            nick.m_ID = CreateID(name);
            unsigned const id = Archetype::GetAsteroidID(nick);
            if ((id & 0x3fffffff) != 0)
                arch = Archetype::GetAsteroid(id);
            else
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: unknown Asteroid archetype (%s)\n",
                      g_StarSysFile, 0x9b, name);
        }

        if (arch == nullptr)
            return;
        Archetype::CliObjPreloadMaterials(arch->m_Companion, false); // FUN_00407310(0)
        arch->AddRef();
        g_ObjectArchetypes.push_back(arch);
    }

    // ------------------------------------------------------------ FUN_00553590
    void PreloadVoiceLine(unsigned voiceID, unsigned msgID)
    {
        CVoiceProfile* const voice = LookupClientVoice(voiceID);
        if (voice == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Voice %u is invalid\n", g_StarSysFile, 0x2d1,
                  voiceID);
            return;
        }
        CVoiceMsg* const msg = voice->FindMessage(msgID); // slot 5 (+0x14)
        if (msg == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Voice message %u is invalid for voice %u\n",
                  g_StarSysFile, 0x2cc, msgID, voiceID);
            return;
        }
        msg->Acquire(); // slot 3 (+0x0c)
        StarSysVoiceLine line;
        line.voiceID = voiceID;
        line.msgID = msgID;
        g_PreloadVoices.push_back(line);
    }

    // ------------------------------------------------------------ FUN_005547c0
    // Walk the system file's [Object] blocks and pin every archetype= as a solar.
    void PreloadSystemObjectArchetypes(unsigned const* systemID)
    {
        char path[0x104];
        Universe::GetFilename(path, Universe::GetSystem(*systemID)->GetFile());

        INIReader reader;
        if (!reader.Open(path, false))
            return;

        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Object"))
                continue;
            while (reader.ReadValue())
            {
                if (reader.IsValue("archetype"))
                    PreloadObjectArchetype(reader.GetValueString(), PRELOAD_ARCH_SOLAR);
            }
        }
    }

    // Copy Src into a TString<N>-shaped buffer: at most N-1 characters, always terminated;
    // a null source gives the empty string.
    void CopyTruncated(char* dest, unsigned capacity, char const* src)
    {
        if (src == nullptr)
        {
            dest[0] = '\0';
            return;
        }
        unsigned len = (unsigned)strlen(src);
        if (len >= capacity)
            len = capacity - 1;
        memcpy(dest, src, len);
        dest[len] = '\0';
    }

    unsigned char FloatToByte(float value)
    {
        // MSVCRT ftol truncates; the low byte is stored.
        return (unsigned char)(int)value;
    }

    // ------------------------------------------------------------ FUN_00553740
    // Load the system INI. Retail parses the file in one pass, section by section.
    void StarSysLoadINI(char const* path)
    {
        ClientObjDB_FreeSpatial(); // FUN_00540e90
        SpaceResetFarClip();       // FUN_00410130

        bool asteroidsLoaded = false; // once per call

        INIReader reader;
        if (!reader.Open(path, false))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown system (%s)\n", g_StarSysFile, 0x446,
                  path);
            ClientObjDB_RebuildSpatial(); // no close on this path
            return;
        }

        while (reader.ReadHeader())
        {
            if (reader.IsHeader("System") || reader.IsHeader("SystemInfo"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("space_color"))
                    {
                        g_SpaceColor[0] = FloatToByte(reader.GetValueFloat(0));
                        g_SpaceColor[1] = FloatToByte(reader.GetValueFloat(1));
                        g_SpaceColor[2] = FloatToByte(reader.GetValueFloat(2));
                    }
                    else if (reader.IsValue("space_farclip"))
                    {
                        SpaceSetFarClip(reader.GetValueFloat(0)); // FUN_00410150
                    }
                }
            }
            else if (reader.IsHeader("Music"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("space"))
                        g_MusicSystemSpace = CreateID(reader.GetValueString());
                    else if (reader.IsValue("danger"))
                        g_MusicSystemDanger = CreateID(reader.GetValueString());
                    else if (reader.IsValue("battle"))
                        g_MusicSystemBattle = CreateID(reader.GetValueString());
                    else if (reader.IsValue("explore"))
                        g_Fdump(FDUMP_WARNING,
                              "%s(%d) : *** WARNING: explore music is obsolete in system file "
                              "%s, valid types are space, danger and battle",
                              g_StarSysFile, 0x3c1, path);
                }
            }
            else if (reader.IsHeader("Archetype"))
            {
                while (reader.ReadValue())
                {
                    char const* const value = reader.GetValueString();
                    if (reader.IsValue("snd"))
                    {
                        IDString snd;
                        snd.m_ID = CreateID(value);
                        PreloadClientSoundArch(&snd); // FUN_00427a10(&id, 1)
                        g_PreloadSounds.push_back(CreateID(value));
                        continue;
                    }
                    if (reader.IsValue("voice"))
                    {
                        unsigned const voiceID = CreateID(reader.GetValueString(0));
                        PreloadVoiceLine(voiceID, CreateID(reader.GetValueString(1)));
                        continue;
                    }

                    IDString nick;
                    nick.m_ID = CreateID(value);
                    Archetype::CRootArchetype* arch = nullptr;
                    if (reader.IsValue("ship"))
                        arch = Archetype::GetShipByName(nick);
                    else if (reader.IsValue("equipment"))
                        arch = Archetype::GetEquipmentByName(nick);
                    else if (reader.IsValue("simple"))
                        arch = Archetype::GetSimpleByName(nick);
                    else if (reader.IsValue("solar"))
                        arch = Archetype::GetSolarByName(nick);
                    else if (reader.IsValue("asteroid"))
                        arch = Archetype::GetAsteroidByName(nick);
                    else
                        g_Fdump(FDUMP_WARNING,
                              "%s(%d) : *** WARNING: unknown (or old-style) preload archetype\n"
                              "  (%s)",
                              g_StarSysFile, 0x315, reader.GetLinePtr());

                    if (arch != nullptr)
                    {
                        arch->Load(); // Root slot 3
                        if (arch->m_Companion != nullptr)
                            arch->m_Companion->Load(1); // ICliObj slot 8
                        g_PreloadArchetypes.push_back(arch); // FUN_005556b0
                    }
                    else
                    {
                        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to preload archetype\n  %s",
                              g_StarSysFile, 0x321, reader.GetLinePtr());
                    }
                }
            }
            else if (reader.IsHeader("Ambient"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("color"))
                    {
                        g_StarSysAmbientRGB[0] = FloatToByte(reader.GetValueFloat(0));
                        g_StarSysAmbientRGB[1] = FloatToByte(reader.GetValueFloat(1));
                        g_StarSysAmbientRGB[2] = FloatToByte(reader.GetValueFloat(2));
                    }
                }
            }
            else if (reader.IsHeader("Background"))
            {
                StarSphereBackground& bg = g_StarSphereBackground;
                bg.m_Layers[1].name.m_Value = StringAlloc("", false); // DAT_00679924
                bg.m_Layers[2].name.m_Value = StringAlloc("", false); // DAT_00679938
                bg.m_Layers[0].name.m_Value = StringAlloc("", false); // DAT_00679910
                while (reader.ReadValue())
                {
                    if (reader.IsValue("basic_stars"))
                        bg.m_Layers[1].name.m_Value = StringAlloc(reader.GetValueString(), false);
                    else if (reader.IsValue("complex_stars"))
                        bg.m_Layers[2].name.m_Value = StringAlloc(reader.GetValueString(), false);
                    else if (reader.IsValue("nebulae"))
                        bg.m_Layers[0].name.m_Value = StringAlloc(reader.GetValueString(), false);
                    else if (reader.IsValue("file"))
                        bg.m_Layers[2].name.m_Value = StringAlloc(reader.GetValueString(), false);
                }
            }
            else if (reader.IsHeader("Dust"))
            {
                CacheString dust;
                dust.Clear();
                while (reader.ReadValue())
                {
                    if (reader.IsValue("spacedust"))
                        dust.m_Value = StringAlloc(reader.GetValueString(), false);
                }
                SpaceDustSetSystemDust(&dust); // FUN_0054bde0
            }
            else if (reader.IsHeader("LightSource"))
            {
                void* const mem = GameLightHeapAlloc(0x12c); // FUN_00537a90
                CGameLight* light = nullptr;
                if (mem != nullptr)
                    light = GameLightConstruct(static_cast<CGameLight*>(mem)); // FUN_005374e0
                light->Load(&reader);                               // FUN_00537a40
                light->Release();                                     // FUN_00537ad0
            }
            else if (reader.IsHeader("Object"))
            {
                SpawnWorldSolarFromObjectSection(reader); // FUN_00548a20
            }
            else if (reader.IsHeader("TexturePanels"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("file"))
                        g_StarSysShapeDB.Load(GetFullFilename(reader.GetValueString()),
                                              nullptr); // FUN_00425b30
                }
            }
            else if (reader.IsHeader("Asteroids"))
            {
                if (!asteroidsLoaded)
                {
                    CmnAsteroid::Load(g_System != nullptr ? g_System->GetID() : 0);
                    asteroidsLoaded = true;
                }
                char file[0x100];  // TString<256>
                char zone[0x40];   // TString<64>
                file[0] = '\0';
                zone[0] = '\0';
                while (reader.ReadValue())
                {
                    if (reader.IsValue("file"))
                        CopyTruncated(file, sizeof(file), reader.GetValueString());
                    else if (reader.IsValue("zone"))
                        CopyTruncated(zone, sizeof(zone), reader.GetValueString());
                }
                CliAsteroidCreateAndLoad(file, zone); // FUN_0051ff50
            }
            else if (reader.IsHeader("Nebula"))
            {
                char file[0x100];  // TString<256>
                char zone[0x40];   // TString<64>
                file[0] = '\0';
                zone[0] = '\0';
                CNebulaEffect* nebula = nullptr;
                while (reader.ReadValue())
                {
                    if (reader.IsValue("file"))
                    {
                        // Every file= creates a new nebula (FUN_00509b00); an earlier one of the
                        // same block is dropped without being freed, as in retail.
                        CopyTruncated(file, sizeof(file), reader.GetValueString());
                        nebula = NebulaCreate();
                    }
                    else if (reader.IsValue("zone"))
                    {
                        CopyTruncated(zone, sizeof(zone), reader.GetValueString());
                    }
                }
                if (nebula != nullptr)
                {
                    nebula->Load(file, zone); // slot 0
                    g_Nebulae.push_back(nebula);
                }
            }
        }
        reader.Close();
        ClientObjDB_RebuildSpatial(); // FUN_00540eb0
    }

    // ------------------------------------------------------------ FUN_00554ce0
    // Drop the [Archetype] preloads of the system being left.
    void ReleaseSystemPreloads()
    {
        for (std::list<Archetype::CRootArchetype*>::iterator it = g_PreloadArchetypes.begin();
             it != g_PreloadArchetypes.end(); ++it)
            (*it)->Release();
        g_PreloadArchetypes.clear();

        for (std::list<unsigned>::iterator it = g_PreloadSounds.begin();
             it != g_PreloadSounds.end(); ++it)
        {
            IDString snd;
            snd.m_ID = *it;
            UnloadClientSoundArch(&snd); // FUN_00427a40
        }
        g_PreloadSounds.clear();

        for (std::list<StarSysVoiceLine>::iterator it = g_PreloadVoices.begin();
             it != g_PreloadVoices.end(); ++it)
        {
            CVoiceProfile* const voice = LookupClientVoice(it->voiceID);
            if (voice == nullptr)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Voice %u is invalid\n", g_StarSysFile,
                      0x354, it->voiceID);
                continue;
            }
            CVoiceMsg* const msg = voice->FindMessage(it->msgID);
            if (msg != nullptr)
                msg->Release(); // slot 4 (+0x10)
            else
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Voice message %u is invalid for voice %u\n",
                      g_StarSysFile, 0x34f, it->msgID, it->voiceID);
        }
        g_PreloadVoices.clear();
    }

    // ------------------------------------------------------------ FUN_00554e20
    // The Archetype::Enum* callback of the leave path: keep every loaded root alive across the
    // system switch (released again by the next FUN_005545a0).
    struct CKeepLoadedRoots : Archetype::CArchEnumeratorArchetype
    {
        bool Enumerate(Archetype::CRootArchetype* record) override
        {
            if (record->m_LoadCount > 0)
            {
                record->AddRef();
                g_KeepAliveRoots.push_back(record);
            }
            return true;
        }
    };

    // ------------------------------------------------------------ LAB_005544e0
    // PhySys::m_pCollisionFilter while in a system: in multiplayer, collisions that involve the
    // local player's own objects are ignored until DAT_00679978.
    IVP_BOOL __cdecl StarSysCollisionFilter(IVP_Real_Object* a, IVP_Real_Object* b)
    {
        if (SinglePlayer())
            return IVP_TRUE;
        if (a == nullptr || b == nullptr)
            return IVP_TRUE;

        // IVP_Real_Object::client_data (+0xa4), the CObject back-pointer.
        CObject* objA = static_cast<CObject*>(a->client_data);
        CObject* objB = static_cast<CObject*>(b->client_data);

        if (objA != nullptr && IsObjectClass(objA, CObject::CLASS_BEAM))
            return IVP_TRUE;
        if (objB != nullptr && IsObjectClass(objB, CObject::CLASS_BEAM))
            return IVP_TRUE;

        if (objA != nullptr && !IsObjectClass(objA, CObject::CLASS_SIMPLE))
            objA = nullptr;
        if (objB != nullptr && !IsObjectClass(objB, CObject::CLASS_SIMPLE))
            objB = nullptr;

        unsigned const ownerA = objA != nullptr ? static_cast<CSimple*>(objA)->m_OwnerPlayer : 0;
        unsigned const ownerB = objB != nullptr ? static_cast<CSimple*>(objB)->m_OwnerPlayer : 0;
        unsigned const self = GetPlayerConnectionID(); // DAT_00673344
        if (ownerA != self && ownerB != self)
            return IVP_FALSE;

        // TRUE once now > DAT_00679978 (or unordered).
        if (GetClientElapsedTime() <= g_PlayerCollisionsSuppressedUntil)
            return IVP_FALSE;
        return IVP_TRUE;
    }

    // ------------------------------------------------------------ FUN_00555240
    // Is anything on the player's scanner hostile to the player?
    bool ScannerSeesHostile()
    {
        IObjRW* const player = PlayerObjRW();
        if (player == nullptr)
            return false;
        CObject* const obj = PlayerCObject(player);
        if (obj == nullptr)
            return false;
        if (!IsObjectClass(obj, CObject::CLASS_SHIP))
            return false;

        CEScanner* const scanner =
            static_cast<CEScanner*>(static_cast<CEqObj*>(obj)->m_EquipManager.FindFirst(EQUIP_TYPE_SCANNER));
        if (scanner == nullptr)
            return false;

        for (int i = 0; i < scanner->m_Scans.m_Count; ++i)
        {
            CWatchable const* const watched = scanner->m_Scans.m_Entries[i].Target();
            if (watched == nullptr)
                continue;
            // The watcher points at the Watchable sub-object at IObjRW+8.
            IObjRW const* const target = reinterpret_cast<IObjRW const*>(
                reinterpret_cast<unsigned char const*>(watched) - 8);
            if (target == nullptr)
                continue;
            // FUN_0045a490(player, target): the target's attitude towards the player.
            if (GetAttitudeClass(PlayerObjRW(), target) == -1)
                return true;
        }
        return false;
    }

    // ------------------------------------------------------------ FUN_00552fd0
    // Load one background layer's mesh when it is not bound yet.
    void StarSphereLoadLayer(StarSphereLayer* layer)
    {
        if (!layer->holder.HasInstance())
        {
            if (layer->holder.Load(layer->name.m_Value, nullptr)) // FUN_00420dd0
            {
                float extent = 0.0f;
                Vector center = {0.0f, 0.0f, 0.0f};
                DALib::g_Engine->GetInstanceExtent(layer->holder.m_EngineInstance, 0, &extent,
                                                 &center);
                layer->holder.SetPosition(&center); // FUN_00420fd0
                layer->holder.Update();              // FUN_00421070
            }
            if (!layer->holder.HasInstance())
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: couldnt create starsphere %s",
                      g_StarSphereFile, 0x35, layer->name.m_Value);
        }
        (void)layer->holder.HasInstance(); // the return value is unused
    }

} // namespace

// ------------------------------------------------------------ FUN_00552ea0
void StarSphereBackground::Render(CSpaceCamera* camera)
{
    if (GetGameOption(GAME_OPT_BACKGROUND_GROUP) == 0)
        return;

    if (m_DesiredQuality != m_CurrentQuality)
    {
        switch (m_DesiredQuality)
        {
        case STAR_SPHERE_QUALITY_NEBULAE:
            StarSphereLoadLayer(&m_Layers[0]);
            m_Layers[1].holder.Release();
            m_Layers[2].holder.Release();
            break;
        case STAR_SPHERE_QUALITY_BASIC_STARS:
            StarSphereLoadLayer(&m_Layers[0]);
            StarSphereLoadLayer(&m_Layers[1]);
            m_Layers[2].holder.Release();
            break;
        case STAR_SPHERE_QUALITY_COMPLEX_STARS:
            StarSphereLoadLayer(&m_Layers[0]);
            m_Layers[1].holder.Release();
            StarSphereLoadLayer(&m_Layers[2]);
            break;
        default:
            m_Layers[0].holder.Release();
            m_Layers[1].holder.Release();
            m_Layers[2].holder.Release();
            break;
        }
        m_CurrentQuality = m_DesiredQuality;
    }

    IFLAppearance* appearance = nullptr;
    if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance,
                                      reinterpret_cast<void**>(&appearance)) == 0)
    {
        // Draw order: basic stars, complex stars, nebulae.
        if (m_Layers[1].holder.HasInstance())
            appearance->DrawStarsphere(camera, m_Layers[1].holder.m_EngineInstance);
        if (m_Layers[2].holder.HasInstance())
            appearance->DrawStarsphere(camera, m_Layers[2].holder.m_EngineInstance);
        if (m_Layers[0].holder.HasInstance())
            appearance->DrawStarsphere(camera, m_Layers[0].holder.m_EngineInstance);
    }
    if (appearance != nullptr)
        appearance->Release();
}

// ------------------------------------------------------------------------ globals

unsigned char g_StarSysAmbientRGB[3] = {0, 0, 0};     // DAT_006798f8
unsigned char g_StarSysAmbientWorkRGB[3] = {0, 0, 0}; // DAT_0067986c

StarSphereBackground g_StarSphereBackground; // DAT_00679900, static ctor LAB_00552b60

// ------------------------------------------------------------------------ m_StarSphere

StarSphereBackground::StarSphereBackground()
{
    // FUN_00552b80: each layer = FUN_00420d40 + CacheString::clear.
    for (int i = 0; i < 3; ++i)
    {
        m_Layers[i].holder.Construct();
        m_Layers[i].name.Clear();
    }
    m_CurrentQuality = STAR_SPHERE_QUALITY_OFF;
    m_DesiredQuality = STAR_SPHERE_QUALITY_COMPLEX_STARS;
}

StarSphereBackground::~StarSphereBackground()
{
    // FUN_00552c70: FUN_00420d10 on the layers, last first. That base destructor only resets
    // the helper's vptr; the instance is not destroyed here.
}

void StarSphereDraw(CSpaceCamera* camera)
{
    // FUN_00552e70
    if (GetGameOption(GAME_OPT_BACKGROUND_GROUP) != 0 && GetGameOption(GAME_OPT_STARS) != 0)
        g_StarSphereBackground.Render(camera);
}

void StarSphereApplyDetail(float value)
{
    // LAB_00552cd0: the thresholds are doubles (DAT_005debf8 0.75, DAT_005c75e8 0.5,
    // DAT_005c75f8 0.001); every step is strictly greater.
    double const v = (double)value;
    if (v > 0.75)
    {
        g_StarSphereBackground.m_DesiredQuality = STAR_SPHERE_QUALITY_COMPLEX_STARS;
        return;
    }
    if (v > 0.5)
    {
        g_StarSphereBackground.m_DesiredQuality = STAR_SPHERE_QUALITY_BASIC_STARS;
        return;
    }
    g_StarSphereBackground.m_DesiredQuality = STAR_SPHERE_QUALITY_NEBULAE;
    if (!(v > 0.001))
        g_StarSphereBackground.m_DesiredQuality = STAR_SPHERE_QUALITY_OFF;
}

// ------------------------------------------------------------------------ StarSys

Universe::ISystem const* StarSysGetSystem()
{
    return g_System; // FUN_005556a0
}

unsigned StarSysGetActiveSystemID()
{
    // FUN_00554e90: ISystem slot 0.
    if (g_System == nullptr)
        return 0;
    return g_System->GetID();
}

std::list<CNebulaEffect*>& StarSysNebulaList()
{
    return g_Nebulae; // FUN_005553a0
}

CNebulaEffect* StarSysFindNebula(Vector const* pos, float* outFactor, CNebulaEffect* hint)
{
    // FUN_005553b0.
    float* const posFloats = const_cast<float*>(reinterpret_cast<float const*>(pos));
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0 && GetGameOption(GAME_OPT_NEBULA) != 0)
    {
        if (hint != nullptr)
        {
            float const factor = hint->ZoneExteriorFactor(posFloats);
            if (factor > 0.0f)
            {
                if (outFactor != nullptr)
                    *outFactor = factor;
                return hint;
            }
        }
        for (std::list<CNebulaEffect*>::iterator it = g_Nebulae.begin(); it != g_Nebulae.end();
             ++it)
        {
            CNebulaEffect* const nebula = *it;
            float const factor = nebula->ZoneExteriorFactor(posFloats);
            if (factor > 0.0f)
            {
                if (outFactor != nullptr)
                    *outFactor = factor;
                return nebula;
            }
        }
    }
    if (outFactor != nullptr)
        *outFactor = 0.0f;
    return nullptr;
}

void StarSysGetFogColor(Vector const* pos, unsigned char* outRGB)
{
    // FUN_005552e0.
    float factor = 0.0f;
    CNebulaEffect* const nebula = StarSysFindNebula(pos, &factor, nullptr);
    if (nebula != nullptr && factor >= 1.0f)
    {
        ColorRGB rgb = {0.0f, 0.0f, 0.0f};
        nebula->FillFogRGB(&rgb); // slot 13 (+0x34)
        outRGB[0] = FloatToByte(rgb.r * 255.0f);
        outRGB[1] = FloatToByte(rgb.g * 255.0f);
        outRGB[2] = FloatToByte(rgb.b * 255.0f);
        return;
    }
    outRGB[0] = g_SpaceColor[0];
    outRGB[1] = g_SpaceColor[1];
    outRGB[2] = g_SpaceColor[2];
}

unsigned char const* StarSysSpaceColor()
{
    return g_SpaceColor; // FUN_00555460
}

unsigned char const* StarSysAmbientColor()
{
    // FUN_00555470: base + AMBIENT (option 0x3b), clamped at 0xff only (JG).
    int const ambient = GetGameOption(GAME_OPT_AMBIENT);
    for (int i = 0; i < 3; ++i)
    {
        int const sum = (int)g_StarSysAmbientRGB[i] + ambient;
        g_StarSysAmbientWorkRGB[i] =
            sum > 0xff ? (unsigned char)0xff : (unsigned char)sum;
    }
    return g_StarSysAmbientWorkRGB;
}

void StarSysEnter(unsigned systemID)
{
    // FUN_005545a0.
    RefreshLoadingProgress();
    g_System = Universe::GetSystem(systemID);
    if (g_System == nullptr)
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_StarSysFile, 0x48b,
              "Player trying to ENTER invalid system");

    // Retail continues without a test: a null system faults on the next line.
    char path[0x104];
    Universe::GetFilename(path, g_System->GetFile());

    g_MusicOverrideTrack = 0;
    g_MusicSystemOverride = 0;
    g_MusicOverrideBattle = 0;
    g_MusicSystemBattle = 0;
    g_MusicOverrideDanger = 0;
    g_MusicSystemDanger = 0;
    g_MusicOverrideSpace = 0;
    g_MusicSystemSpace = 0;
    g_MusicOverrideNoFade = 1;
    g_MusicOverrideFade = -1.0f;
    g_MusicState = MUSIC_STATE_SPACE;
    g_MusicTrack = 0;
    g_MusicCrossFading = 0;
    g_MusicCrossFadeTime = 0.0f;
    g_MusicBattleHit = 0;
    g_MusicDangerScanTime = 1000.0f;
    g_MusicDanger = 0;

    PreloadSystemObjectArchetypes(&systemID); // FUN_005547c0

    PhySys::g_CollisionFilter = &StarSysCollisionFilter; // LAB_005544e0
    PhySys::Startup(systemID);
    RefreshLoadingProgress();

    StarSysLoadINI(path); // FUN_00553740
    RefreshLoadingProgress();

    for (std::list<Archetype::CRootArchetype*>::iterator it = g_ObjectArchetypes.begin();
         it != g_ObjectArchetypes.end(); ++it)
        (*it)->Release();
    g_ObjectArchetypes.clear();
    RefreshLoadingProgress();

    IObjRW* const player = PlayerObjRW();
    if (player != nullptr)
    {
        CObject* const obj = PlayerCObject(player);
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            static_cast<CSimple*>(obj)->Connect(GetClientObjDB()); // vt+0x90
    }

    for (std::list<Archetype::CRootArchetype*>::iterator it = g_KeepAliveRoots.begin();
         it != g_KeepAliveRoots.end(); ++it)
        (*it)->Release();
    g_KeepAliveRoots.clear();
}

void StarSysLeave(IObjRW* player)
{
    // FUN_00554ab0
    if (player != nullptr)
    {
        CKeepLoadedRoots keep; // vtable PTR_FUN_005e1210 -> FUN_00554e20
        Archetype::EnumSimples(&keep);
        Archetype::EnumShips(&keep);
        Archetype::EnumSolars(&keep);
        Archetype::EnumAsteroids(&keep);
        Archetype::EnumDynamicAsteroids(&keep);
        Archetype::EnumEquipment(&keep);
    }

    // A local list holding Player -- pushed even when Player is null -- handed to FUN_00541210
    // below. The Gameobj list entries are the IObjRW pointers themselves (IObjRW is the
    // Gameobj's first base).
    std::list<CClientGameobj*> keepObjects;
    keepObjects.push_back(static_cast<CClientGameobj*>(player));
    // Slot 100 (LAB_00524e60 on the Gameobj base: draw states cleared, +0x34 = 10.0f).
    if (player != nullptr)
        static_cast<CClientGameobj*>(player)->ResetNebula();
    RefreshLoadingProgress();
    // FUN_005200b0 -- destroy every client asteroid field.
    CliAsteroidDestroyAll();
    if (!SinglePlayer())
        CmnAsteroid::Unload(StarSysGetActiveSystemID());
    RefreshLoadingProgress();
    TradeLaneShutdown(); // FUN_00515500
    // FUN_00541210 -- the ObjDB cleared except the list.
    ClientObjDB_ClearExcept(&keepObjects);
    // FUN_005382f0 (light grid reset), then FUN_005383c0 (every GameLight detached and
    // disabled, the still-referenced ones re-enabled).
    LightGridReset();
    GameLightLeaveSystem();
    PhySys::Shutdown(StarSysGetActiveSystemID());
    RefreshLoadingProgress();

    g_StarSphereBackground.m_Layers[0].holder.Release();
    g_StarSphereBackground.m_Layers[1].holder.Release();
    g_StarSphereBackground.m_Layers[2].holder.Release();
    g_StarSphereBackground.m_CurrentQuality = STAR_SPHERE_QUALITY_OFF;
    RefreshLoadingProgress();

    SpaceDustShutdown(); // FUN_0054be20
    RefreshLoadingProgress();
    StarSphereDestroyAll(); // FUN_0050c6e0

    for (std::list<CNebulaEffect*>::iterator it = g_Nebulae.begin(); it != g_Nebulae.end(); ++it)
        NebulaDestroy(*it); // FUN_00509b70: slot 22 (+0x58) with 1
    g_Nebulae.clear();

    TexturePanelsDestroyAll();  // FUN_0050c040
    g_StarSysShapeDB.Clear();   // FUN_00425a20
    ReleaseSystemPreloads();    // FUN_00554ce0
    RefreshLoadingProgress();
}

void StarSysLeaveWithoutPlayer()
{
    // FUN_00554e80
    StarSysLeave(nullptr);
}

void StarSysUpdate(float dt)
{
    // FUN_00554eb0
    CSpaceCamera* const camera = static_cast<CSpaceCamera*>(GetClientSoundListenerObject()); // FUN_0040f130
    if (camera != nullptr)
    {
        SpaceDustUpdate(g_System, camera); // FUN_0054beb0
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_StarSysFile, 0x513,
              "No active camera available upon StarSys update");
    }

    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0)
    {
        // Every nebula through its vtable slot 2 with (camera, dt).
        if (GetGameOption(GAME_OPT_NEBULA) != 0 && !g_Nebulae.empty())
        {
            for (std::list<CNebulaEffect*>::iterator it = g_Nebulae.begin();
                 it != g_Nebulae.end(); ++it)
                (*it)->Update(camera, dt);
        }
        TexturePanelsUpdateAll(camera, dt); // FUN_00509f20 walk, slot 3 (+0x0c)
    }

    if ((int)CliAsteroidRegistryCount() > 0) // FUN_005201c0
    {
        if (!SinglePlayer() && GetGameOption(GAME_OPT_ASTEROIDS) != 0)
            CmnAsteroid::Update(GetClientObjDB(), dt);
        CliAsteroidUpdateFields(camera, dt); // FUN_00520130
    }

    // ---- music ----
    ISoundSource* source = nullptr;
    if (BindClientBackgroundMusic(&source)) // FUN_00428ba0 (AddRef'd)
    {
        if (source->IsFinished()) // slot 29 (+0x74)
            StarSysClearMusicOverride();
        source->Release();
    }

    unsigned spaceTrack = g_MusicOverrideSpace != 0 ? g_MusicOverrideSpace : g_MusicSystemSpace;
    unsigned const dangerTrack =
        g_MusicOverrideDanger != 0 ? g_MusicOverrideDanger : g_MusicSystemDanger;
    unsigned const battleTrack =
        g_MusicOverrideBattle != 0 ? g_MusicOverrideBattle : g_MusicSystemBattle;
    unsigned const overrideTrack =
        g_MusicOverrideTrack != 0 ? g_MusicOverrideTrack : g_MusicSystemOverride;

    if (g_MusicOverrideSpace == 0)
    {
        IObjRW* const player = PlayerObjRW();
        if (g_System != nullptr && player != nullptr)
        {
            // ISystem slot 12 (+0x30): the zone at the player's position with mask 0x400000;
            // its slot 29 (+0x74) music replaces the system's space track.
            Universe::IZone const* const zone =
                g_System->GetSmallestZoneWithPropertiesAt(&player->GetPosition(), Universe::ZONE_PROP_MUSIC);
            if (zone != nullptr)
            {
                IDString const zoneMusic = zone->GetMusic();
                if (!zoneMusic.IsEmpty())
                    spaceTrack = zoneMusic.m_ID;
            }
        }
    }

    bool const wasBattle = g_MusicState == MUSIC_STATE_BATTLE;
    bool const battleHit = g_MusicBattleHit == 1;
    g_MusicBattleHit = 0;

    bool playerFlag = false;
    {
        IObjRW* const player = GetPlayerObjRW();
        // The player ship Gameobj's jump state (+0x158), read with no class test.
        if (player != nullptr)
            playerFlag = static_cast<CClientShipGameobj const*>(player)->m_JumpState != 0;
    }

    // x87: the sum is stored as a float but the unrounded value is compared with
    // MUSIC_CROSS_FADE_DELAY; below, or unordered, keeps fading.
    bool timeCrossFade = false;
    double crossFade = 0.0;
    if (wasBattle && battleHit)
    {
        g_MusicCrossFading = 1;
        crossFade = 0.0 + (double)dt;
        timeCrossFade = true;
    }
    else if (g_MusicCrossFading != 0)
    {
        crossFade = (double)g_MusicCrossFadeTime + (double)dt;
        timeCrossFade = true;
    }
    if (timeCrossFade)
    {
        g_MusicCrossFadeTime = (float)crossFade;
        if (crossFade >= (double)g_MusicCrossFadeDelay)
        {
            g_MusicCrossFading = 0;
            g_MusicCrossFadeTime = 0.0f;
            g_MusicDangerScanTime = 1000.0f;
        }
    }

    if (overrideTrack != 0)
        g_MusicCrossFading = 0;
    else if (g_MusicCrossFading != 0)
        return;

    // The same unrounded compare against 2.0f (DAT_005d55b4).
    double const scanTime = (double)g_MusicDangerScanTime + (double)dt;
    g_MusicDangerScanTime = (float)scanTime;
    if (scanTime >= 2.0)
    {
        g_MusicDanger = ScannerSeesHostile() ? 1 : 0; // FUN_00555240
        g_MusicDangerScanTime = 0.0f;
    }

    int state = MUSIC_STATE_SPACE;
    if (battleHit)
        state = MUSIC_STATE_BATTLE;
    else if (g_MusicDanger != 0)
        state = MUSIC_STATE_DANGER;
    else
        state = playerFlag ? MUSIC_STATE_SILENT : MUSIC_STATE_SPACE;
    if (overrideTrack != 0)
        state = MUSIC_STATE_OVERRIDE;

    if (state != g_MusicState)
    {
        g_MusicState = state;
        g_MusicCrossFading = 1;
        g_MusicCrossFadeTime = 0.0f;
    }

    unsigned track = 0;
    switch (g_MusicState)
    {
    case MUSIC_STATE_SPACE:
        track = spaceTrack;
        break;
    case MUSIC_STATE_DANGER:
        track = dangerTrack;
        break;
    case MUSIC_STATE_BATTLE:
        track = battleTrack;
        break;
    case MUSIC_STATE_OVERRIDE:
        track = overrideTrack;
        break;
    default:
        track = 0; // MUSIC_STATE_SILENT and anything else
        break;
    }

    if (g_MusicTrack != track)
    {
        SetClientBackgroundMusic(track, g_MusicOverrideNoFade, g_MusicOverrideFade); // FUN_004288e0
        g_MusicTrack = track;
    }
}

bool StarSysHasVoiceMessage(unsigned voiceID, unsigned msgID)
{
    // FUN_00553660.
    for (std::list<StarSysVoiceLine>::iterator it = g_PreloadVoices.begin();
         it != g_PreloadVoices.end(); ++it)
    {
        if (it->msgID == msgID && it->voiceID == voiceID)
            return true;
    }
    return false;
}

void StarSysPreloadVoiceMessage(unsigned voiceID, unsigned msgID)
{
    // FUN_00553590.
    PreloadVoiceLine(voiceID, msgID);
}

void StarSysSetMusicOverride(unsigned spaceMusic, unsigned dangerMusic, unsigned battleMusic,
                             unsigned overrideMusic, float fade, bool noFadeFlag)
{
    // FUN_00553340: the byte flag stores SETZ of the sixth argument.
    g_MusicOverrideSpace = spaceMusic;
    g_MusicOverrideTrack = overrideMusic;
    g_MusicOverrideDanger = dangerMusic;
    g_MusicOverrideBattle = battleMusic;
    g_MusicOverrideFade = fade;
    g_MusicOverrideNoFade = noFadeFlag ? 0 : 1;
}

void StarSysClearMusicOverride()
{
    // FUN_00553380 (the same six stores are inlined in FUN_00554eb0).
    g_MusicOverrideTrack = 0;
    g_MusicOverrideBattle = 0;
    g_MusicOverrideDanger = 0;
    g_MusicOverrideSpace = 0;
    g_MusicOverrideFade = -1.0f;
    g_MusicOverrideNoFade = 1;
}

void StarSysNoteDamage(IObjRW* victim, DamageList const* damage)
{
    // FUN_00553250. The inflictor is read inline (+0x14), not through get_inflictor_id.
    IObjRW* const player = PlayerObjRW();
    if (player == nullptr)
        return;
    unsigned const playerID = player->GetID();
    unsigned const inflictorID = damage->m_InflictorID;

    bool flag = false;
    if (victim->GetID() == playerID)
    {
        if (GetAttitudeClass(PlayerObjRW(), FindClientObject(inflictorID)) == -1)
            flag = true;
    }
    if (inflictorID == playerID)
    {
        if (GetAttitudeClass(PlayerObjRW(), victim) == -1)
        {
            g_MusicBattleHit = 1;
            return;
        }
    }
    if (flag)
        g_MusicBattleHit = 1;
}

void StarSysNoteTargetChange(unsigned shipID)
{
    // FUN_005532d0.
    IObjRW* const player = PlayerObjRW();
    if (player == nullptr)
        return;
    if (shipID != player->GetID())
        return;
    IObjRW* const go = FindClientObject(shipID);
    if (go == nullptr)
        return;
    CObject* const obj = PlayerCObject(go);
    if (obj == nullptr)
        return;
    if (!IsObjectClass(obj, CObject::CLASS_SHIP))
        return;
    IObjRW* const target = static_cast<CShip*>(obj)->GetTarget();
    if (target == nullptr)
        return;
    if (GetAttitudeClass(PlayerObjRW(), target) == -1) // FUN_0045a490(player, target)
        g_MusicBattleHit = 1;
}

void StarSysSuppressPlayerCollisions(double seconds)
{
    // FUN_005544d0.
    g_PlayerCollisionsSuppressedUntil = GetClientElapsedTime() + seconds;
}

int GetAttitudeClass(IObjInspect const* target, IObjInspect const* viewer)
{
    // FUN_0045a490: -1 hostile (<= -0.6), 1 friendly (>= 0.6), 0 otherwise / on failure.
    if (target == nullptr || viewer == nullptr)
        return 0;
    float attitude = 0.0f;
    if (viewer->GetAttitudeTowards(attitude, target) != 0)
        return 0;
    // -1 unless Attitude > -0.6 (or unordered).
    if (attitude <= -0.6f)
        return -1;
    // 0 when below (or unordered).
    if (!(attitude >= 0.6f))
        return 0;
    return 1;
}
