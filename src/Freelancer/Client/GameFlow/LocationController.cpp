// The LocationController: the registry of bases and rooms, the per-base mirror property caches
// (mission offers, news, characters, script behaviours) and the base and location changes
// (enter, leave, load, unload) every client state goes through. Declared in
// LocationController.h.
//
// Retail: freelancer.exe, Client\Gf\LocationController.cpp.

#include "LocationController.h"

#include "NeuroNet/Economy/BaseMarket.h"
#include "NeuroNet/Economy/NNInventory.h"    // INV_PROP_LOCATION_LEFT
#include "MirrorPropertyBucket.h" // FLocationBaseRuntime::missionOffers (+0x00)
#include "Common/Audio/ClientSoundArch.h"
#include "Common/Audio/SoundConfig.h"
#include "Core/Player.h" // SetPlayerBaseIDRetail / SetPlayerLocationIDRetail
#include "GF.h"               // SetGameflowLocationBase (FUN_0043d590)
#include "Network/LoginMgr.h"              // WaitForServerResponse (FUN_005a89b0), g_ServerDisconnected
#include "Core/MainCommandHandler.h"   // SetClientQuitRequested (FUN_005b2c50)
#include "Interface/Win3D.h"                  // Win3DFindByName (FUN_0059da10)
#include "Interface/WinControl.h"        // WinControl::SetProperty (slot 42)
#include "NavBar.h"                // NavBarDestroy (FUN_00442130)
#include "NeuroNet/NNArrivalText.h"        // NNArrivalTextDestroy (FUN_0045b380)
#include "NeuroNet/Missions/NNStoryStar.h"          // StoryStarForgetLastObjective (FUN_004b9b30)
#include "Space/PlayerSpawn.h"           // GetPlayerConnectionID (DAT_00673344)
#include "RoomControl.h"
#include "Network/ServerConnect.h"         // GetLocalServerInterface (DAT_0067ecd0)
#include "Interface/Win3DRenderables.h"

#include "Common/CmnMisc.h"

#include "DALib/DALib.h"
#include "RendComp/RendComp.h"
#include "Common/Archetype.h"
#include "Common/Graphics/MeshHolder.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/ScriptBehavior.h"            // ScriptBehavior (the room state's +0x18 bucket)
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/IServer.h"      // IServer
#include "Common/Universe.h"
#include "DACOM/DACOM.h"

#include <list>
#include <map>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

// Types and helpers local to this file.
namespace
{
    // this+0x58 (DAT_00668760) -- raised by the base enter FUN_005588a0; while it is set
    // FUN_0043bab0 keeps a music / ambience whose loop flag is clear, and it clears the byte
    // itself. No other writer.
    static bool g_LocationKeepAudio = false;

    // ------------------------------------------------------------------
    // LocationController registry — FUN_004393b0.
    //
    // Retail keeps a list of per-base records at this+0x04, each carrying the BaseData* and a
    // std::list of four-dword per-room records `{RoomData*, 0, 0, 0}`. Two maps index them:
    // this+0x20 by BaseData->+0x00 (BaseId) and this+0x0c by RoomData->+0x04, which
    // `BaseData::read_Room_block` fills with `CreateID("%X_%s", BaseId, nickname)` — the
    // location id `FUN_0043bab0` is called with.
    //
    // Rooms live in a std::list, not a vector: the room map stores pointers into it.
    // ------------------------------------------------------------------
    // FUN_004397a0 allocates the base runtime with `operator new(0x4c)` and three sub-object
    // ctors (FUN_0043c0d0 / FUN_0043c310 / FUN_0042abc0), then writes +0x44 = -1 and +0x48 = 0.
    // The two bytes at +0x14 and +0x2c are MirrorDatabase "synchronised" flags: the IClient
    // completion slots set them (FUN_0043aaf0 / FUN_0043a860) while FUN_004397a0 waits on each
    // through FUN_005a89b0; one still clear after the wait ends the base load (quit in single
    // player, disconnect otherwise).
    struct FLocationBaseRuntime
    {
        // +0x00..+0x18 — the MissionVendorProperties cache (FUN_0043c0d0). Its +0x14 byte
        // (bComplete) is what FUN_0043aaf0 sets. Filled by the IClient handlers FUN_004378f0
        // -> FUN_0043a960 (upsert) / LAB_004378d0 -> FUN_0043a9f0 (erase), IClientImpl.cpp.
        // Read by NN_MissionVendor (FUN_0048b6e0 / FUN_0048c770).
        MirrorPropertyBucket<MissionVendorProperties> missionOffers; // +0x00
        // +0x18..+0x30 — the NewsBroadcastProperties cache (FUN_0043c310; MetaList vftable
        // 0x005cb02c). Its +0x14 byte (Runtime+0x2c) is what FUN_0043a860 sets. Filled the same
        // way (FUN_0043a6c0 / FUN_0043a750). Read by NN_News (FUN_004a4fd0 through FUN_0043a630).
        MirrorPropertyBucket<NewsBroadcastProperties> news;          // +0x18
        ClientMarket market;     // +0x30 — FUN_0042abc0, filled by FUN_00437de0 (BaseMarket.h)
        unsigned newsID;          // +0x44 — the randomly picked news item, 0xffffffff = none
        unsigned startLocationID; // +0x48 — where the base drops the player
    };

    // Retail room record, from FUN_00439d80: +0x00 RoomData*, +0x04 a 0x48-byte state object
    // (three MirrorDatabase flags at +0x14 / +0x2c / +0x44), +0x08 the 0x13ac-byte room runtime
    // FUN_00449260 builds — whose +0x500 is the camera FUN_00438c90 hands to the sound mixer —
    // and +0x0c the visit refcount.
    // The room's MirrorDatabase state (0x48 bytes, allocated by FUN_00439d80): three buckets
    // the server fills through IClient slots 30..37, each with its completion byte. Destroyed by
    // FUN_0043a140 (the three bucket teardowns, last to first) + operator delete.
    struct FLocationRoomState
    {
        MirrorPropertyBucket<CharacterProperties> characters;          // +0x00 FUN_0043c550
        MirrorPropertyBucket<ScriptBehavior> scriptBehaviors;          // +0x18 FUN_0043c790
        MirrorPropertyBucket<AmbientScriptProperties> ambientScripts;  // +0x30 FUN_0043c9d0
    };

    struct FLocationRoomEntry
    {
        RoomData* room;         // +0x00
        FLocationRoomState* state; // +0x04 FUN_00439d80
        CRoomRuntime* runtime;  // +0x08 — FUN_00449260 (Camera* at Runtime+0x500)
        int refCount;           // +0x0C
    };

    // Retail base record: +0x00 BaseData*, +0x04 runtime, +0x08 refcount, +0x10 the room list.
    struct FLocationBaseEntry
    {
        BaseData* base;                       // +0x00
        FLocationBaseRuntime* runtime;        // +0x04
        int refCount;                         // +0x08
        std::list<FLocationRoomEntry> rooms;  // +0x10
    };

    static std::list<FLocationBaseEntry> g_LocationBases;              // this+0x04
    static std::map<unsigned, FLocationRoomEntry*> g_LocationRooms;    // this+0x0c
    static std::map<unsigned, FLocationBaseEntry*> g_LocationBaseByID; // this+0x20

    void UnloadLocationBase(unsigned baseID);
    FLocationBaseEntry* FindLocationBaseEntry(unsigned baseID);
    FLocationRoomEntry* FindLocationRoomEntry(unsigned locationID);
    void EnsureRoomRuntime(FLocationRoomEntry* entry, unsigned locationID);
    IServer* GetLocationServer();

    // LocationController scalars. this+0x34 is the base the player is in, this+0x38 the
    // location; this+0x59 is raised for the length of a room transition (FUN_0043b6b0).
    static unsigned g_LocationCurrentBase = 0;  // this+0x34
    static unsigned g_LocationCurrentRoom = 0;  // this+0x38
    // this+0x3c / +0x40 -- the base and room records of the current location, set by
    // FUN_0043b6b0 and cleared with +0x38 whenever the location is left. FUN_0043bbc0 draws
    // through +0x40's runtime.
    static FLocationBaseEntry* g_LocationCurrentBaseEntry = nullptr; // this+0x3c
    static FLocationRoomEntry* g_LocationCurrentRoomEntry = nullptr; // this+0x40
    // this+0x44..+0x50 -- a queued location change (FUN_0043ba90): the location, whether its
    // FUN_0043bab0 audio runs too, the time waited and the time to wait. FUN_00439540 counts
    // +0x4c up and makes the change once it reaches +0x50.
    static unsigned g_LocationPendingRoom = 0;      // this+0x44
    static bool g_LocationPendingAudio = false;    // this+0x48
    static float g_LocationPendingElapsed = 0.0f;   // this+0x4c
    static float g_LocationPendingDelay = 0.0f;     // this+0x50
    // this+0x54 -- the loaded base's solar object id (CreateID of the nickname of the system
    // object whose "base =" is it), written by FUN_004397a0, read through FUN_0043bc90.
    static unsigned g_LocationBaseSolarID = 0;      // this+0x54
    static bool g_LocationInTransition = false; // this+0x59 (DAT_00668761)
    // this+0x5a -- zeroed by the LocationController ctor, set by IntroFocus::Init, cleared when
    // the intro base is left. The controller reads it through `this+0x5a`, so a search for the
    // global address does not find those reads.
    static bool g_LocationNoServerNotify = false;  // this+0x5a

    // The controller's destructor FUN_00438fd0, run by the atexit entry LAB_00438de0 that the
    // static initializer LAB_00438dc0 registers after constructing DAT_00668708: FUN_00439260
    // (ClearClientLocationMaps) first, then the base map (+0x20), the room map (+0x0c) and the
    // base list (+0x04) freed. The port's containers above are those three; declared before
    // this object, their destructors run after its own, in the same order as retail's tail.
    struct FLocationControllerTeardown
    {
        ~FLocationControllerTeardown()
        {
            ClearClientLocationMaps();
        }
    };
    static FLocationControllerTeardown g_LocationControllerTeardown;

    void ApplyLocationAudio(unsigned locationID)
    {
        // FUN_0043bab0. FUN_00439610's lookup inlined: a miss FDUMPs ("Could not find location
        // id", line 0x110) and the record is read through null (retail).
        RoomData* const room = FindLocationRoomEntry(locationID)->room;

        // Unless this+0x58 is set, a non-looping music / ambience is cleared.
        unsigned musicID = room->GetMusic().m_ID;
        unsigned ambientID = room->GetAmbient().m_ID;
        if (!g_LocationKeepAudio)
        {
            if (!room->IsMusicLoop())
                musicID = 0;
            if (!room->IsAmbientLoop())
                ambientID = 0;
        }

        SetClientBackgroundMusic(musicID, room->IsMusicLoop() ? 1u : 0u, -1.f);
        SetClientBackgroundAmbient(ambientID, room->IsAmbientLoop() ? 1u : 0u, -1.f);
        g_LocationKeepAudio = false;

        // music_fade_time; the fades go through the Gf script manager DAT_0066d2d0.
        float fadeSeconds = 0.f;
        GetClientDuckingConfig(nullptr, nullptr, &fadeSeconds);
        SnapClientAudioFade(-96.f);
        SetClientAudioFade(0.f, fadeSeconds);
    }
} // namespace

void SetClientLocationNoServerNotify(bool disabled)
{
    g_LocationNoServerNotify = disabled;
}

void ApplyClientLocationAudio(unsigned locationID)
{
    // FUN_0043bab0, for callers outside the controller.
    ApplyLocationAudio(locationID);
}

void SetClientLocationKeepAudio()
{
    // Inlined in FUN_005588a0.
    g_LocationKeepAudio = true;
}

void BuildClientLocationMaps()
{
    // FUN_004393b0. Only caller FUN_00558850, paired with the teardown FUN_00439260 in
    // FUN_00558870; this function does not clear first. BaseDataList_get() is not null-tested
    // and no entry is skipped.
    BaseDataList* const baseList = BaseDataListGet();
    std::list<BaseData*>* const baseDataItems = baseList->GetBaseDataList();
    for (std::list<BaseData*>::iterator baseIt = baseDataItems->begin();
         baseIt != baseDataItems->end(); ++baseIt)
    {
        BaseData* const base = *baseIt;
        g_LocationBases.push_back(FLocationBaseEntry());
        FLocationBaseEntry& entry = g_LocationBases.back();
        entry.base = base;
        entry.runtime = nullptr;
        entry.refCount = 0;

        for (std::list<RoomData*>::iterator roomIt = base->m_Rooms.begin();
             roomIt != base->m_Rooms.end(); ++roomIt)
        {
            FLocationRoomEntry roomEntry;
            roomEntry.room = *roomIt;
            roomEntry.state = nullptr;
            roomEntry.runtime = nullptr;
            roomEntry.refCount = 0;
            entry.rooms.push_back(roomEntry);
        }
    }

    // Unique-key inserts (FUN_0046d6d0): an existing key is kept.
    for (std::list<FLocationBaseEntry>::iterator it = g_LocationBases.begin();
         it != g_LocationBases.end(); ++it)
    {
        g_LocationBaseByID.insert(
            std::map<unsigned, FLocationBaseEntry*>::value_type(it->base->m_BaseID, &(*it)));
        for (std::list<FLocationRoomEntry>::iterator roomIt = it->rooms.begin();
             roomIt != it->rooms.end(); ++roomIt)
        {
            g_LocationRooms.insert(std::map<unsigned, FLocationRoomEntry*>::value_type(
                roomIt->room->GetRoomID(), &(*roomIt)));
        }
    }
}

void ClearClientLocationMaps()
{
    // FUN_00439260. Each base's still-referenced rooms are unloaded, then the base itself.
    for (std::list<FLocationBaseEntry>::iterator baseIt = g_LocationBases.begin();
         baseIt != g_LocationBases.end(); ++baseIt)
    {
        for (std::list<FLocationRoomEntry>::iterator roomIt = baseIt->rooms.begin();
             roomIt != baseIt->rooms.end(); ++roomIt)
        {
            unsigned const locationID = roomIt->room->GetRoomID();
            FLocationRoomEntry* const roomEntry = FindLocationRoomEntry(locationID);
            if (roomEntry->refCount > 0)
            {
                UnloadClientLocationRoomState(locationID);
                roomEntry->refCount = 0;
            }
        }

        // FUN_00439590 inlined (FDUMP at line 0x100 on a miss).
        unsigned const baseID = baseIt->base->m_BaseID;
        FLocationBaseEntry* const baseEntry = FindLocationBaseEntry(baseID);
        if (baseEntry->refCount > 0)
        {
            UnloadLocationBase(baseID);
            baseEntry->refCount = 0;
        }
    }

    g_LocationBases.clear();
    g_LocationRooms.clear();
    g_LocationBaseByID.clear();

    NavBarDestroy();
}

RoomData* LookupClientLocationRoom(unsigned locationID)
{
    // Port-only: unlike retail's inlined lookup, a miss returns null.
    std::map<unsigned, FLocationRoomEntry*>::const_iterator it = g_LocationRooms.find(locationID);
    if (it == g_LocationRooms.end() || it->second == nullptr)
        return nullptr;
    return it->second->room;
}

BaseData* LookupClientLocationBase(unsigned baseID)
{
    // FUN_0043a2b0 -- the same inlined body as FUN_00439590.
    return FindLocationBaseEntry(baseID)->base;
}

// ----------------------------------------------------------------------------------------
// LocationController: base entry (FUN_0043b290 / FUN_004397a0 / FUN_00439590 / FUN_0043b3e0).
// ----------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    char const* const g_LocationControllerCpp =
        "E:\\FL\\Scratch\\Source\\Client\\Gf\\LocationController.cpp";

    // FUN_00439590 — lower_bound on the base map, FDUMP at LocationController.cpp:0x100 on miss.
    FLocationBaseEntry* FindLocationBaseEntry(unsigned baseID)
    {
        std::map<unsigned, FLocationBaseEntry*>::const_iterator it =
            g_LocationBaseByID.find(baseID);
        if (it != g_LocationBaseByID.end())
            return it->second;
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find base id %d\n",
              g_LocationControllerCpp, 0x100, baseID);
        return nullptr;
    }

    // FUN_00439610 — same shape on the room map, FDUMP at LocationController.cpp:0x110.
    FLocationRoomEntry* FindLocationRoomEntry(unsigned locationID)
    {
        std::map<unsigned, FLocationRoomEntry*>::const_iterator it =
            g_LocationRooms.find(locationID);
        if (it != g_LocationRooms.end())
            return it->second;
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find location id %d\n",
              g_LocationControllerCpp, 0x110, locationID);
        return nullptr;
    }

    // FUN_00439d80 -- load a room: its MirrorDatabase state, the server's location info, the
    // 0x13ac room runtime (FUN_00449260 + FUN_004496b0; Camera* at +0x500), the sync of the
    // state's three buckets, the scene scripts and the NavBar. Callers do the room lookup
    // themselves and call it only at a zero count, when +0x04 / +0x08 are clear: retail
    // allocates both unconditionally.
    void EnsureRoomRuntime(FLocationRoomEntry* entry, unsigned locationID)
    {
        // Retail hands this base id to FUN_004496b0; the port's CRoomRuntime::Create reads the same
        // RoomData +0x00 itself, so only the lookup (and its FDUMP on a miss) is kept.
        unsigned const roomBaseID = FindLocationBaseEntry(entry->room->GetBaseID())->base->m_BaseID;
        (void)roomBaseID;
        entry->state = new FLocationRoomState();
        entry->state->characters.m_Complete = 0;
        entry->state->scriptBehaviors.m_Complete = 0;
        entry->state->ambientScripts.m_Complete = 0;
        IServer* const server = GetLocationServer();
        if (server != nullptr)
            server->LocationInfoRequest(locationID, GetPlayerConnectionID(), true);
        entry->runtime = CRoomRuntime::Create(entry->room);
        // The three buckets are synchronized in turn. A flag still clear after the wait ends the
        // load without the scenes: quit in single player, disconnect otherwise. A set flag stays
        // set (the IClient completion slots wrote it).
        if (!g_LocationNoServerNotify)
        {
            unsigned char* const syncFlags[3] = {
                &entry->state->characters.m_Complete,
                &entry->state->scriptBehaviors.m_Complete,
                &entry->state->ambientScripts.m_Complete,
            };
            int syncIndex = 0;
            for (syncIndex = 0; syncIndex < 3; ++syncIndex)
            {
                unsigned char* const flag = syncFlags[syncIndex];
                if (WaitForServerResponse(flag, 5.0f, 60.0f) != SERVER_WAIT_ANSWERED)
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_LocationControllerCpp, 0x108,
                          "Synchronization failed\n");
                    *flag = 0;
                }
                if (*flag != 0)
                    continue;

                if (SinglePlayer())
                    SetClientQuitRequested(true); // FUN_005b2c50
                else
                    g_ServerDisconnected = true; // DAT_0067ecbe
                return;
            }
        }
        entry->runtime->PlayScenes();
        NavBarEnsure();
    }

    // FUN_004397a0 — load a base: its runtime, RoomData::load on every room, and (with +0x5a
    // clear) the server's base info, the MirrorDatabase sync of the mission and news buckets,
    // the random news item, the market, the base's solar object id (+0x54) and its visit flags.
    // Callers do the base lookup themselves and load only at a zero count, after FUN_00439b50
    // cleared +0x04.
    void LoadLocationBase(FLocationBaseEntry* entry, unsigned baseID)
    {
        entry->runtime = new FLocationBaseRuntime(); // buckets' ctors clear +0x14 / +0x2c
        entry->runtime->newsID = 0xffffffff;
        entry->runtime->startLocationID = 0;

        for (std::list<FLocationRoomEntry>::iterator it = entry->rooms.begin();
             it != entry->rooms.end(); ++it)
        {
            it->room->Load();
        }

        if (g_LocationNoServerNotify)
            return;

        entry->runtime->missionOffers.m_Complete = 0;
        entry->runtime->news.m_Complete = 0;
        IServer* const server = GetLocalServerInterface();
        if (server != nullptr)
            server->BaseInfoRequest(baseID, GetPlayerConnectionID(), true);

        // Same synchronisation as EnsureRoomRuntime, for the two base buckets.
        unsigned char* const syncFlags[2] = {
            &entry->runtime->missionOffers.m_Complete,
            &entry->runtime->news.m_Complete,
        };
        int syncIndex = 0;
        for (syncIndex = 0; syncIndex < 2; ++syncIndex)
        {
            unsigned char* const flag = syncFlags[syncIndex];
            if (WaitForServerResponse(flag, 5.0f, 60.0f) != SERVER_WAIT_ANSWERED)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_LocationControllerCpp, 0x108,
                      "Synchronization failed\n");
                *flag = 0;
            }
            if (*flag != 0)
                continue;

            if (SinglePlayer())
                SetClientQuitRequested(true); // FUN_005b2c50
            else
                g_ServerDisconnected = true; // DAT_0067ecbe
            return;
        }

        // +0x44 = the key of a random news entry; Pick = rand() * Count / 32768 as a truncating
        // signed divide. No entries -> -1.
        MirrorPropertyBucket<NewsBroadcastProperties>& news = entry->runtime->news;
        MetaNode<NewsBroadcastProperties>* node = nullptr;
        int newsCount = 0;
        while (news.m_List.Traverse(node, true))
            ++newsCount;
        if (newsCount > 0)
        {
            int const pick = (rand() * newsCount) / 32768;
            MetaNode<NewsBroadcastProperties>* picked = nullptr;
            int index = 0;
            node = nullptr;
            while (news.m_List.Traverse(node, true))
            {
                if (index == pick)
                {
                    picked = node;
                    break;
                }
                ++index;
            }
            // Retail reads the element through the (never null: Pick < Count) pick.
            entry->runtime->newsID = (unsigned)picked->data->GetKey();
        }
        else
        {
            entry->runtime->newsID = 0xffffffff;
        }

        // No explicit base: the current one (FUN_0043b630).
        ClientMarketFill(&entry->runtime->market, entry->base->m_PriceVariance, nullptr);

        // With a server: the first object of the player's system (not null-tested) whose base
        // (+0x88) is this one; none, or no server -> 0.
        unsigned solarID = 0;
        if (GetLocalServerInterface() != nullptr)
        {
            Universe::ISystem const* const system =
                Universe::GetSystem(GetPlayerStarSystemIDRetail());
            Universe::SystemObject object;
            object.nickname.length = 0;
            object.nickname.data[0] = '\0';
            object.reputation.length = 0;
            object.reputation.data[0] = '\0';
            object.nextRing.length = 0;
            object.nextRing.data[0] = '\0';
            object.prevRing.length = 0;
            object.prevRing.data[0] = '\0';
            unsigned const objectCount = (unsigned)system->GetObjectCount();
            unsigned objectIndex = 0;
            for (objectIndex = 0; objectIndex < objectCount; ++objectIndex)
            {
                if (!system->GetSystemObject(objectIndex, &object))
                    continue;
                if (object.baseID == baseID)
                {
                    solarID = CreateID(object.nickname.data);
                    break;
                }
            }
        }
        // The visit flags are read into a zeroed byte (the result ignored), | 0x1e stored back
        // with the server told.
        g_LocationBaseSolarID = solarID;
        if (solarID != 0)
        {
            unsigned char visitFlags = 0;
            GetPlayerVisitFlagsRetail(solarID, &visitFlags, 0, 0);
            visitFlags = (unsigned char)(visitFlags | VISIT_EXTRA_INFO | VISIT_COMMODITIES | VISIT_EQUIPMENT | VISIT_SHIPS);
            SetPlayerVisitFlagsRetail(solarID, visitFlags, true);
        }

        StoryStarForgetLastObjective();
    }

    // DAT_0067ecd0, the IServer every LocationController notification goes to, gated at every
    // site on this+0x5a being clear and the server existing; the session id is DAT_00673344.
    IServer* GetLocationServer()
    {
        if (g_LocationNoServerNotify)
            return nullptr;
        return GetLocalServerInterface();
    }

    // FUN_00439b50 -- the server told the base's info is no longer wanted, RoomData::unload on
    // every room (the room runtimes are dropped separately by FUN_0043a080 / FUN_00439690 when
    // their count reaches 0), the base runtime destroyed. A lookup miss reads through null, as
    // retail does.
    void UnloadLocationBase(unsigned baseID)
    {
        FLocationBaseEntry* const found = FindLocationBaseEntry(baseID);
        IServer* const server = GetLocationServer();
        if (server != nullptr)
            server->BaseInfoRequest(baseID, GetPlayerConnectionID(), false);
        for (std::list<FLocationRoomEntry>::iterator it = found->rooms.begin();
             it != found->rooms.end(); ++it)
        {
            it->room->Unload();
        }
        // FUN_00439c10 is the runtime's destructor: the implicit member destructors in reverse
        // order.
        delete found->runtime;
        found->runtime = nullptr;
    }
} // namespace

// ----------------------------------------------------------------------------------------
// LocationController: small field accessors (FUN_0043a460/a510/a5a0/a630/a860/a8d0/aaf0/ab60).
// Retail resolves the base/room record through the same map lookups as
// FindLocationBaseEntry/FindLocationRoomEntry above (COMDAT-folded onto one map-find helper),
// then reads or writes one field of the record. A miss FDUMPs (line 0x100 for bases, 0x110 for
// rooms) and reads through null in retail; the port's setters below skip a miss (the record is
// dropped), the getters make the same read as retail.
// ----------------------------------------------------------------------------------------

void* GetClientLocationBaseRuntime(unsigned baseID)
{
    // FUN_0043a8d0. Opaque because FLocationBaseRuntime is a port-local type.
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    return static_cast<void*>(entry->runtime);
}

MirrorPropertyBucket<MissionVendorProperties>* GetClientLocationBaseMissionOffers(unsigned baseID)
{
    // FUN_0043a8d0 as NN_MissionVendor uses it: the runtime pointer is the bucket (its +0x00).
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    return &entry->runtime->missionOffers;
}

MirrorPropertyBucket<NewsBroadcastProperties>* GetClientLocationBaseNews(unsigned baseID)
{
    // FUN_0043a630.
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    return &entry->runtime->news;
}

ClientMarket* GetClientLocationBaseMarket(unsigned baseID)
{
    // FUN_0043a510.
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    return &entry->runtime->market;
}

BaseData* GetClientCurrentLocationBaseData()
{
    // FUN_0043b630.
    FLocationBaseEntry* const entry = FindLocationBaseEntry(g_LocationCurrentBase);
    return entry->base;
}

void SetClientLocationBaseStartLocation(unsigned baseID, unsigned locationID)
{
    // FUN_0043a5a0.
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    if (entry != nullptr && entry->runtime != nullptr)
        entry->runtime->startLocationID = locationID;
}

void SetClientLocationBaseMissionListComplete(unsigned baseID)
{
    // FUN_0043aaf0. Caller: IClient slot 40 (LAB_00437990, ch2 0x10
    // GFCOMPLETEMISSIONCOMPUTERLIST). Retail guards only a null runtime, not a lookup miss
    // (0043ab47).
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    if (entry != nullptr && entry->runtime != nullptr)
        entry->runtime->missionOffers.m_Complete = 1;
}

void UpsertClientLocationBaseMissionOffer(MissionVendorProperties const& offer)
{
    // FUN_0043a960. Caller: IClient slot 39 (FUN_004378f0).
    FLocationBaseEntry* const entry = FindLocationBaseEntry(offer.GetBaseID());
    if (entry != nullptr && entry->runtime != nullptr)
        entry->runtime->missionOffers.Upsert(offer);
}

void EraseClientLocationBaseMissionOffer(unsigned baseID, unsigned long key)
{
    // FUN_0043a9f0 (the erase is inlined MirrorDatabase.h 0xf6). Caller: IClient slot 38
    // (LAB_004378d0).
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    if (entry != nullptr && entry->runtime != nullptr)
        entry->runtime->missionOffers.Erase(key);
}

void UpsertClientLocationBaseNews(NewsBroadcastProperties const& news)
{
    // FUN_0043a6c0. Caller: IClient slot 44 (FUN_00437a70).
    FLocationBaseEntry* const entry = FindLocationBaseEntry(news.GetBaseID());
    if (entry != nullptr && entry->runtime != nullptr)
        entry->runtime->news.Upsert(news);
}

void EraseClientLocationBaseNews(unsigned baseID, unsigned long key)
{
    // FUN_0043a750. Caller: IClient slot 43 (LAB_00437a50).
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    if (entry != nullptr && entry->runtime != nullptr)
        entry->runtime->news.Erase(key);
}

void SetClientLocationBaseNewsListComplete(unsigned baseID)
{
    // FUN_0043a860. Caller: IClient slot 45 (LAB_00437b10, ch2 0x0e
    // GFCOMPLETENEWSBROADCASTLIST).
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    if (entry != nullptr && entry->runtime != nullptr)
        entry->runtime->news.m_Complete = 1;
}

void* GetClientLocationRoomState(unsigned locationID)
{
    // FUN_0043ab60.
    FLocationRoomEntry* const entry = FindLocationRoomEntry(locationID);
    return static_cast<void*>(entry->state);
}

// Helpers local to this file.
namespace
{
    // FUN_0043ab60's shape with the typed state. Retail reads the state through the null entry
    // of an unknown room; the port answers no state, which the setters already skip.
    FLocationRoomState* FindClientLocationRoomState(unsigned locationID)
    {
        FLocationRoomEntry* const entry = FindLocationRoomEntry(locationID);
        return (entry != nullptr) ? entry->state : nullptr;
    }
} // namespace

void UpsertClientLocationRoomCharacter(CharacterProperties const& character)
{
    // FUN_0043abf0. The room entry is looked up a second time (FUN_0041bd10) for the
    // RoomControl update (FUN_00449e60).
    FLocationRoomState* const state = FindClientLocationRoomState(character.GetRoomID());
    if (state != nullptr)
        state->characters.Upsert(character);
    FLocationRoomEntry* const entry = FindLocationRoomEntry(character.GetRoomID());
    if (entry != nullptr && entry->runtime != nullptr)
        entry->runtime->UpdateCharacter(character);
}

void SetClientLocationRoomCharactersComplete(unsigned locationID)
{
    // FUN_0043ace0.
    FLocationRoomState* const state = FindClientLocationRoomState(locationID);
    if (state != nullptr)
        state->characters.m_Complete = 1;
}

void UpsertClientLocationRoomScriptBehavior(ScriptBehavior const& behavior)
{
    // FUN_0043ade0.
    FLocationRoomState* const state = FindClientLocationRoomState(behavior.GetLocationID());
    if (state != nullptr)
        state->scriptBehaviors.Upsert(behavior);
}

void EraseClientLocationRoomScriptBehavior(unsigned locationID, unsigned long key)
{
    // FUN_0043ae70.
    FLocationRoomState* const state = FindClientLocationRoomState(locationID);
    if (state != nullptr)
        state->scriptBehaviors.Erase(key);
}

void SetClientLocationRoomScriptBehaviorsComplete(unsigned locationID)
{
    // FUN_0043af80.
    FLocationRoomState* const state = FindClientLocationRoomState(locationID);
    if (state != nullptr)
        state->scriptBehaviors.m_Complete = 1;
}

void UpsertClientLocationRoomAmbientScript(AmbientScriptProperties const& script)
{
    // FUN_0043b080.
    FLocationRoomState* const state = FindClientLocationRoomState(script.GetRoomID());
    if (state != nullptr)
        state->ambientScripts.Upsert(script);
}

void EraseClientLocationRoomAmbientScript(unsigned locationID, unsigned long key)
{
    // FUN_0043b110.
    FLocationRoomState* const state = FindClientLocationRoomState(locationID);
    if (state != nullptr)
        state->ambientScripts.Erase(key);
}

void SetClientLocationRoomAmbientScriptsComplete(unsigned locationID)
{
    // FUN_0043b220.
    FLocationRoomState* const state = FindClientLocationRoomState(locationID);
    if (state != nullptr)
        state->ambientScripts.m_Complete = 1;
}

MirrorPropertyBucket<CharacterProperties>* GetClientLocationRoomCharacters(unsigned locationID)
{
    // FUN_0043ab60 again, typed: the state's +0x00 bucket is the state itself.
    FLocationRoomState* const state = FindClientLocationRoomState(locationID);
    return &state->characters;
}

MirrorPropertyBucket<ScriptBehavior>* GetClientLocationRoomScriptBehaviors(unsigned locationID)
{
    // FUN_0043ad50. No state check.
    FLocationRoomState* const state = FindClientLocationRoomState(locationID);
    return &state->scriptBehaviors;
}

MirrorPropertyBucket<AmbientScriptProperties>* GetClientLocationRoomAmbientScripts(
    unsigned locationID)
{
    // FUN_0043aff0. No state check.
    FLocationRoomState* const state = FindClientLocationRoomState(locationID);
    return &state->ambientScripts;
}

bool IsClientLocationRoomLoaded(unsigned locationID)
{
    // FUN_0043a340. RoomData +0x08 is RoomData::load's m_Loaded (Common .text:06277c53).
    FLocationRoomEntry* const entry = FindLocationRoomEntry(locationID);
    return entry->room->IsLoaded();
}

CRoomRuntime* GetClientCurrentLocationRuntime()
{
    // FUN_0043a460. Only the low 30 bits are tested, but the map is searched with the whole
    // value.
    if ((g_LocationCurrentRoom & 0x3fffffff) == 0)
        return nullptr;
    FLocationRoomEntry* const entry = FindLocationRoomEntry(g_LocationCurrentRoom);
    return entry->runtime;
}

void UnloadClientLocationRoomState(unsigned locationID)
{
    // FUN_0043a080. The 0x13ac runtime is released through its deleting dtor, the 0x48-byte
    // state through FUN_0043a140.
    FLocationRoomEntry* entry = FindLocationRoomEntry(locationID);
    IServer* const server = GetLocationServer();
    if (server != nullptr)
        server->LocationInfoRequest(locationID, GetPlayerConnectionID(), false);

    if (entry->runtime != nullptr)
        DestroyRoomRuntime(entry->runtime);
    entry->runtime = nullptr;
    delete entry->state;
    entry->state = nullptr;
}

ICamera* GetClientRoomCamera()
{
    // FUN_00438c90 (cdecl on DAT_00668708's fields: +0x38 is DAT_00668740, the room map
    // DAT_00668714). Same low-30-bit test as FUN_0043a460.
    if ((g_LocationCurrentRoom & 0x3fffffff) == 0)
        return nullptr;
    FLocationRoomEntry* const entry = FindLocationRoomEntry(g_LocationCurrentRoom);
    if (entry->runtime == nullptr)
        return nullptr;
    return GetRoomRuntimeCamera(entry->runtime);
}

// Helpers local to this file.
namespace
{
    // FUN_00439220 (also inlined in FUN_0043b3e0 and FUN_0043b970). NN_Inventory handles
    // the property in FUN_00479d10 as the ship-dealer reselect block.
    void NotifyInventoryLocationLeft()
    {
        CWin3D* const inventory = Win3DFindByName("NN_Inventory");
        if (inventory == nullptr)
            return;
        if (inventory->AsWinControl() == nullptr)
            return;
        inventory->AsWinControl()->SetProperty(INV_PROP_LOCATION_LEFT, 0, 0);
    }

    // FUN_0043b970 -- leave the current location while the base changes. Location is the
    // caller's +0x38; the body re-reads +0x38 itself.
    void LeaveClientLocationRoom(unsigned location)
    {
        NNArrivalTextDestroy();
        unsigned const current = g_LocationCurrentRoom;
        FLocationRoomEntry* const entry = FindLocationRoomEntry(current);
        entry->refCount -= 1;
        if (entry->refCount == 0)
        {
            // Retail looks the entry up a second time.
            FLocationRoomEntry* const again = FindLocationRoomEntry(current);
            IServer* const server = GetLocationServer();
            if (server != nullptr)
                server->LocationInfoRequest(current, GetPlayerConnectionID(), false);
            if (again->runtime != nullptr)
                DestroyRoomRuntime(again->runtime);
            again->runtime = nullptr;
            delete again->state;
            again->state = nullptr;
        }
        // LocationExit gets the argument, not +0x38.
        IServer* const server = GetLocationServer();
        if (server != nullptr)
            server->LocationExit(location, GetPlayerConnectionID());
        g_LocationCurrentRoom = 0;
        g_LocationCurrentBaseEntry = nullptr;
        g_LocationCurrentRoomEntry = nullptr;
        NotifyInventoryLocationLeft();
    }

    // FUN_00439690 -- drop one reference to Location; at 0 the server is told and the runtime
    // and state are released, as FUN_0043a080 does.
    void ReleaseClientLocationRoom(unsigned location)
    {
        FLocationRoomEntry* const entry = FindLocationRoomEntry(location);
        entry->refCount -= 1;
        if (entry->refCount != 0)
            return;
        FLocationRoomEntry* const again = FindLocationRoomEntry(location);
        IServer* const server = GetLocationServer();
        if (server != nullptr)
            server->LocationInfoRequest(location, GetPlayerConnectionID(), false);
        if (again->runtime != nullptr)
            DestroyRoomRuntime(again->runtime);
        again->runtime = nullptr;
        delete again->state;
        again->state = nullptr;
    }

    // The base id of the base Location belongs to, through Common's unloaded room data
    // (RoomData+0x00 = base id) and the base map: a pattern FUN_0043b6b0 inlines twice. 0 when
    // Location is 0; an unknown room FDUMPs (line 0x120) and answers 0.
    unsigned LocationBaseOf(unsigned location)
    {
        if (location == 0)
            return 0;
        RoomData* const room = BaseDataListGet()->GetUnloadedRoomData(location);
        if (room == nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find location %d\n",
                  g_LocationControllerCpp, 0x120, location);
            return 0;
        }
        FLocationBaseEntry* const entry = FindLocationBaseEntry(room->GetBaseID());
        if (entry == nullptr)
            return 0;
        return entry->base->m_BaseID;
    }
} // namespace

void ResetClientLocationController()
{
    // FUN_00439200.
    g_LocationCurrentBase = 0;
    g_LocationCurrentRoom = 0;
    g_LocationCurrentBaseEntry = nullptr;
    g_LocationCurrentRoomEntry = nullptr;
    g_LocationPendingRoom = 0;
    g_LocationPendingAudio = false;
    g_LocationPendingElapsed = 0.0f;
    g_LocationPendingDelay = 0.0f;
    g_LocationInTransition = false;
}

void TickClientLocationController(float deltaSeconds)
{
    // FUN_00439540.
    unsigned const pending = g_LocationPendingRoom;
    if ((pending & 0x3fffffff) == 0)
        return;
    // x87 compare: less or unordered keeps waiting.
    g_LocationPendingElapsed += deltaSeconds;
    if (g_LocationPendingElapsed < g_LocationPendingDelay ||
        g_LocationPendingElapsed != g_LocationPendingElapsed ||
        g_LocationPendingDelay != g_LocationPendingDelay)
    {
        return;
    }
    ChangeClientLocation(pending);
    // +0x44 is re-read after the change.
    if (g_LocationPendingAudio)
        ApplyLocationAudio(g_LocationPendingRoom);
    g_LocationPendingRoom = 0;
    g_LocationPendingAudio = false;
}

void QueueClientLocationChange(unsigned location, float delay, bool withAudio)
{
    // FUN_0043ba90.
    g_LocationPendingRoom = location;
    g_LocationPendingAudio = withAudio;
    g_LocationPendingElapsed = 0.0f;
    g_LocationPendingDelay = delay;
}

void EnterClientLocationBase(unsigned baseID)
{
    // FUN_0043b290.
    g_LocationCurrentBase = baseID;
    IServer* const server = GetLocationServer();
    if (server != nullptr)
        server->BaseEnter(baseID, GetPlayerConnectionID());

    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    if (entry->refCount == 0)
        LoadLocationBase(entry, baseID);
    entry->refCount += 1;

    // The start location the server set, else BaseData's own (+0x04). Retail looks the base up
    // again each time.
    unsigned startLocation = FindLocationBaseEntry(baseID)->runtime->startLocationID;
    if (startLocation == 0)
    {
        if (GetLocalServerInterface() != nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_LocationControllerCpp, 0x405,
                  "Failed to get start location\n");
        }
        startLocation = FindLocationBaseEntry(baseID)->base->m_StartRoomID;
    }

    ApplyLocationAudio(startLocation);
    ChangeClientLocation(startLocation);
}

void SetClientLocationBase(unsigned baseID)
{
    // FUN_0043b570.
    g_LocationCurrentBase = baseID;
    IServer* const server = GetLocationServer();
    if (server != nullptr)
        server->BaseEnter(baseID, GetPlayerConnectionID());
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    if (entry->refCount == 0)
        LoadLocationBase(entry, baseID);
    entry->refCount += 1;
}

void ChangeClientLocation(unsigned location)
{
    // FUN_0043b6b0.
    g_LocationInTransition = true;

    // The current location is tested whole here, not masked.
    unsigned const oldBase = LocationBaseOf(g_LocationCurrentRoom);
    unsigned const newBase = LocationBaseOf(location);

    if (oldBase != 0 && newBase != 0 && oldBase != newBase)
    {
        // A base change.
        if ((g_LocationCurrentRoom & 0x3fffffff) != 0)
            LeaveClientLocationRoom(g_LocationCurrentRoom);
        FLocationBaseEntry* const oldEntry = FindLocationBaseEntry(oldBase);
        oldEntry->refCount -= 1;
        if (oldEntry->refCount == 0)
            UnloadLocationBase(oldBase);
        IServer* server = GetLocationServer();
        if (server != nullptr)
            server->BaseExit(oldBase, GetPlayerConnectionID());
        g_LocationCurrentBase = 0;
        NavBarDestroy();
        g_LocationCurrentBase = newBase;
        server = GetLocationServer();
        if (server != nullptr)
            server->BaseEnter(newBase, GetPlayerConnectionID());
        FLocationBaseEntry* const newEntry = FindLocationBaseEntry(newBase);
        if (newEntry->refCount == 0)
            LoadLocationBase(newEntry, newBase);
        newEntry->refCount += 1;
        SetPlayerBaseIDRetail(newBase);
        SetPlayerLocationIDRetail(location);
        SetGameflowLocationBase(newBase);
    }
    else if ((g_LocationCurrentRoom & 0x3fffffff) != 0)
    {
        // The same base: leave the current location.
        unsigned const current = g_LocationCurrentRoom;
        NNArrivalTextDestroy();
        ReleaseClientLocationRoom(g_LocationCurrentRoom);
        IServer* const server = GetLocationServer();
        if (server != nullptr)
            server->LocationExit(current, GetPlayerConnectionID());
        g_LocationCurrentRoom = 0;
        g_LocationCurrentBaseEntry = nullptr;
        g_LocationCurrentRoomEntry = nullptr;
        NotifyInventoryLocationLeft(); // FUN_00439220
    }

    // The new location and its two records.
    g_LocationCurrentRoom = location;
    if (location != 0)
    {
        RoomData* const room = BaseDataListGet()->GetUnloadedRoomData(location);
        if (room != nullptr)
        {
            g_LocationCurrentBaseEntry = FindLocationBaseEntry(room->GetBaseID());
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find location %d\n",
                  g_LocationControllerCpp, 0x120, location);
            g_LocationCurrentBaseEntry = nullptr;
        }
        g_LocationCurrentRoomEntry = FindLocationRoomEntry(g_LocationCurrentRoom);
    }
    else
    {
        g_LocationCurrentBaseEntry = nullptr;
        g_LocationCurrentRoomEntry = nullptr;
    }
    // +0x4c / +0x50: the queued change's timer, not its target.
    g_LocationPendingElapsed = 0.0f;
    g_LocationPendingDelay = 0.0f;

    IServer* const server = GetLocationServer();
    if (server != nullptr)
        server->LocationEnter(location, GetPlayerConnectionID());

    // FUN_00439610 on +0x38 (FDUMP at 0x110 and a read through null on a miss, as retail); at a
    // zero count FUN_00439d80 loads the room.
    FLocationRoomEntry* const roomEntry = FindLocationRoomEntry(g_LocationCurrentRoom);
    if (roomEntry->refCount == 0)
        EnsureRoomRuntime(roomEntry, g_LocationCurrentRoom);
    roomEntry->refCount += 1;
    g_LocationInTransition = false;
}

void LeaveClientLocationBase()
{
    // FUN_0043b3e0 (thiscall).
    unsigned const base = g_LocationCurrentBase;
    if ((base & 0x3fffffff) == 0)
        return;

    unsigned const current = g_LocationCurrentRoom;
    if ((current & 0x3fffffff) != 0)
    {
        NNArrivalTextDestroy(); // FUN_0045b380
        FLocationRoomEntry* const roomEntry = FindLocationRoomEntry(g_LocationCurrentRoom);
        roomEntry->refCount -= 1;
        if (roomEntry->refCount == 0)
            UnloadClientLocationRoomState(g_LocationCurrentRoom); // FUN_0043a080
        IServer* const server = GetLocationServer();
        if (server != nullptr)
            server->LocationExit(current, GetPlayerConnectionID());
        g_LocationCurrentRoom = 0;
        g_LocationCurrentBaseEntry = nullptr;
        g_LocationCurrentRoomEntry = nullptr;
        NotifyInventoryLocationLeft();
    }

    // The base lookup is inlined (FDUMP at 0x100, read through null on a miss); at a zero count
    // FUN_00439b50; IServer slot 36.
    FLocationBaseEntry* const entry = FindLocationBaseEntry(base);
    entry->refCount -= 1;
    if (entry->refCount == 0)
        UnloadLocationBase(base);
    IServer* const server = GetLocationServer();
    if (server != nullptr)
        server->BaseExit(base, GetPlayerConnectionID());
    g_LocationCurrentBase = 0;
    NavBarDestroy(); // FUN_00442130
}

void DrawClientLocation()
{
    // FUN_0043bbc0 (thiscall). CRoomRuntime::Draw is FUN_0044b570.
    if (g_LocationCurrentRoomEntry == nullptr)
        return;
    CRoomRuntime* const runtime = g_LocationCurrentRoomEntry->runtime;
    if (runtime == nullptr)
        return;
    runtime->Draw();
}

unsigned GetClientLocationCurrentBase()
{
    return g_LocationCurrentBase;
}

unsigned GetClientLocationBaseSolarID()
{
    // FUN_0043bc90: controller +0x54.
    return g_LocationBaseSolarID;
}

int GetClientCurrentBaseStridName()
{
    // FUN_0043bbe0. FUN_00439590's lookup inlined on this+0x34 (the FDUMP at
    // LocationController.cpp:0x100 on a miss, after which retail reads through a null entry --
    // the same read is made here).
    FLocationBaseEntry* const entry = FindLocationBaseEntry(g_LocationCurrentBase);
    BaseData* const base = entry->base;
    if (base == nullptr)
        return 0;
    // Retail reads strid_name (+0x0c) through IBase slot 2.
    Universe::IBase const* const record = Universe::GetBase(base->GetBaseID());
    if (record == nullptr)
        return 0;
    return record->m_StridName;
}

unsigned GetClientLocationCurrentRoom()
{
    return g_LocationCurrentRoom;
}

bool IsClientLocationInTransition()
{
    return g_LocationInTransition;
}

void SetClientLocationInTransition()
{
    // Inlined in FUN_005588a0: DAT_00668761 (this+0x59) = 1.
    g_LocationInTransition = true;
}
