// The LocationController: the registry of bases and rooms, the per-base mirror property caches
// (mission offers, news, characters, script behaviours) and the base and location changes
// (enter, leave, load, unload) every client state goes through. Declared in
// LocationController.h.
//
// Retail: freelancer.exe, Client\Gf\LocationController.cpp.

#include "LocationController.h"

#include "NeuroNet/Economy/BaseMarket.h"
#include "NeuroNet/Economy/NNInventory.h"
#include "MirrorPropertyBucket.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Common/Audio/SoundConfig.h"
#include "Core/Player.h"
#include "GF.h"
#include "Network/LoginMgr.h"
#include "Core/MainCommandHandler.h"
#include "Interface/Win3D.h"
#include "Interface/WinControl.h"
#include "NavBar.h"
#include "NeuroNet/NNArrivalText.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "Space/PlayerSpawn.h"
#include "RoomControl.h"
#include "Network/ServerConnect.h"
#include "Interface/Win3DRenderables.h"

#include "Common/CmnMisc.h"

#include "DALib/DALib.h"
#include "RendComp/RendComp.h"
#include "Common/Archetype.h"
#include "Common/Graphics/MeshHolder.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/ScriptBehavior.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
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
    // File-local shorthand for FLIDMaker::ID_VALUE_MASK, the value bits of an id.
    constexpr unsigned ID_VALUE_MASK = FLIDMaker::ID_VALUE_MASK;

    // Raised by EnterGameflowBase; while it is set ApplyLocationAudio keeps a music / ambience
    // whose loop flag is clear, and it clears the flag itself. No other writer.
    static bool g_LocationKeepAudio = false;

    // ------------------------------------------------------------------
    // LocationController registry.
    //
    // A list of per-base records, each carrying the BaseData* and a list of per-room records.
    // Two maps index them: by BaseData::BaseID and by RoomData::RoomID, which
    // BaseData::ReadRoomBlock fills with CreateID("%X_%s", BaseID, nickname) -- the location id
    // ApplyLocationAudio is called with.
    //
    // Rooms live in a std::list, not a vector: the room map stores pointers into it.
    // ------------------------------------------------------------------
    // The base runtime: two MirrorDatabase caches and the market. The caches' Complete bytes are
    // the "synchronised" flags: the IClient completion handlers set them while LoadLocationBase
    // waits on each; one still clear after the wait ends the base load (quit in single player,
    // disconnect otherwise).
    struct FLocationBaseRuntime
    {
        // The MissionVendorProperties cache, filled by the IClient handlers through
        // UpsertClientLocationBaseMissionOffer / EraseClientLocationBaseMissionOffer
        // (IClientImpl.cpp). Read by NN_MissionVendor.
        MirrorPropertyBucket<MissionVendorProperties> MissionOffers;
        // The NewsBroadcastProperties cache, filled the same way (UpsertClientLocationBaseNews /
        // EraseClientLocationBaseNews). Read by NN_News through GetClientLocationBaseNews.
        MirrorPropertyBucket<NewsBroadcastProperties> News;
        ClientMarket Market;     // filled by ClientMarketFill (BaseMarket.h)
        unsigned NewsID;          // the randomly picked news item, 0xffffffff = none
        unsigned StartLocationID; // where the base drops the player
    };

    // The room's MirrorDatabase state: three buckets the server fills through the IClient
    // handlers, each with its completion byte.
    struct FLocationRoomState
    {
        MirrorPropertyBucket<CharacterProperties> Characters;
        MirrorPropertyBucket<ScriptBehavior> ScriptBehaviors;
        MirrorPropertyBucket<AmbientScriptProperties> AmbientScripts;
    };

    struct FLocationRoomEntry
    {
        RoomData* Room;
        FLocationRoomState* State;
        CRoomRuntime* Runtime;
        int RefCount;
    };

    // One base: its BaseData, runtime, reference count and rooms.
    struct FLocationBaseEntry
    {
        BaseData* Base;
        FLocationBaseRuntime* Runtime;
        int RefCount;
        std::list<FLocationRoomEntry> Rooms;
    };

    static std::list<FLocationBaseEntry> g_LocationBases;
    static std::map<unsigned, FLocationRoomEntry*> g_LocationRooms;
    static std::map<unsigned, FLocationBaseEntry*> g_LocationBaseByID;

    void UnloadLocationBase(unsigned baseID);
    FLocationBaseEntry* FindLocationBaseEntry(unsigned baseID);
    FLocationRoomEntry* FindLocationRoomEntry(unsigned locationID);
    void EnsureRoomRuntime(FLocationRoomEntry* entry, unsigned locationID);
    IServer* GetLocationServer();

    // LocationController scalars: the base the player is in and the location.
    static unsigned g_LocationCurrentBase = 0;
    static unsigned g_LocationCurrentRoom = 0;
    // The base and room records of the current location, set by ChangeClientLocation and
    // cleared with g_LocationCurrentRoom whenever the location is left. DrawClientLocation draws
    // through the room record's runtime.
    static FLocationBaseEntry* g_LocationCurrentBaseEntry = nullptr;
    static FLocationRoomEntry* g_LocationCurrentRoomEntry = nullptr;
    // A queued location change (QueueClientLocationChange): the location, whether its audio runs
    // too, the time waited and the time to wait. TickClientLocationController counts
    // g_LocationPendingElapsed up and makes the change once it reaches g_LocationPendingDelay.
    static unsigned g_LocationPendingRoom = 0;
    static bool g_LocationPendingAudio = false;
    static float g_LocationPendingElapsed = 0.0f;
    static float g_LocationPendingDelay = 0.0f;
    // The loaded base's solar object id (CreateID of the nickname of the system object whose
    // "base =" is it), written by LoadLocationBase, read through GetClientLocationBaseSolarID.
    static unsigned g_LocationBaseSolarID = 0;
    // Raised for the length of a room transition (ChangeClientLocation).
    static bool g_LocationInTransition = false;
    // Set by CIntroFocus::Init, cleared when the intro base is left.
    static bool g_LocationNoServerNotify = false;

    // The controller's teardown at exit: ClearClientLocationMaps first, then the base map, the
    // room map and the base list freed. The containers above are those three; declared before
    // this object, their destructors run after its own, in the same order as the original's.
    struct FLocationControllerTeardown
    {
        // Retail: 0x00438fd0
        ~FLocationControllerTeardown()
        {
            ClearClientLocationMaps();
        }
    };
    static FLocationControllerTeardown g_LocationControllerTeardown;

    // Retail: 0x0043bab0
    void ApplyLocationAudio(unsigned locationID)
    {
        // Every caller passes a room of a loaded base.
        RoomData* const room = FindLocationRoomEntry(locationID)->Room;

        // Unless g_LocationKeepAudio is set, a non-looping music / ambience is cleared.
        unsigned musicID = room->Music.ID;
        unsigned ambientID = room->Ambient.ID;
        if (!g_LocationKeepAudio)
        {
            if (!room->MusicLoop)
                musicID = 0;
            if (!room->AmbientLoop)
                ambientID = 0;
        }

        SetClientBackgroundMusic(musicID, room->MusicLoop ? 1u : 0u, -1.f);
        SetClientBackgroundAmbient(ambientID, room->AmbientLoop ? 1u : 0u, -1.f);
        g_LocationKeepAudio = false;

        // music_fade_time; the fades go through the GameFlow script manager.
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
    // For callers outside the controller.
    ApplyLocationAudio(locationID);
}

void SetClientLocationKeepAudio()
{
    g_LocationKeepAudio = true;
}

// Retail: 0x004393b0
void BuildClientLocationMaps()
{
    // Only caller InitGameflowData, paired with ClearClientLocationMaps in ShutdownGameflow;
    // this function does not clear first. BaseDataListGet() is not null-tested and no entry is
    // skipped.
    BaseDataList* const baseList = BaseDataListGet();
    std::list<BaseData*>* const baseDataItems = baseList->GetBaseDataList();
    for (std::list<BaseData*>::iterator baseIt = baseDataItems->begin();
         baseIt != baseDataItems->end(); ++baseIt)
    {
        BaseData* const base = *baseIt;
        g_LocationBases.push_back(FLocationBaseEntry());
        FLocationBaseEntry& entry = g_LocationBases.back();
        entry.Base = base;
        entry.Runtime = nullptr;
        entry.RefCount = 0;

        for (std::list<RoomData*>::iterator roomIt = base->Rooms.begin();
             roomIt != base->Rooms.end(); ++roomIt)
        {
            FLocationRoomEntry roomEntry;
            roomEntry.Room = *roomIt;
            roomEntry.State = nullptr;
            roomEntry.Runtime = nullptr;
            roomEntry.RefCount = 0;
            entry.Rooms.push_back(roomEntry);
        }
    }

    // Unique-key inserts: an existing key is kept.
    for (std::list<FLocationBaseEntry>::iterator it = g_LocationBases.begin();
         it != g_LocationBases.end(); ++it)
    {
        g_LocationBaseByID.insert(
            std::map<unsigned, FLocationBaseEntry*>::value_type(it->Base->BaseID, &(*it)));
        for (std::list<FLocationRoomEntry>::iterator roomIt = it->Rooms.begin();
             roomIt != it->Rooms.end(); ++roomIt)
        {
            g_LocationRooms.insert(std::map<unsigned, FLocationRoomEntry*>::value_type(
                roomIt->Room->RoomID, &(*roomIt)));
        }
    }
}

// Retail: 0x00439260
void ClearClientLocationMaps()
{
    // Each base's still-referenced rooms are unloaded, then the base itself.
    for (std::list<FLocationBaseEntry>::iterator baseIt = g_LocationBases.begin();
         baseIt != g_LocationBases.end(); ++baseIt)
    {
        for (std::list<FLocationRoomEntry>::iterator roomIt = baseIt->Rooms.begin();
             roomIt != baseIt->Rooms.end(); ++roomIt)
        {
            unsigned const locationID = roomIt->Room->RoomID;
            FLocationRoomEntry* const roomEntry = FindLocationRoomEntry(locationID);
            if (roomEntry->RefCount > 0)
            {
                UnloadClientLocationRoomState(locationID);
                roomEntry->RefCount = 0;
            }
        }

        unsigned const baseID = baseIt->Base->BaseID;
        FLocationBaseEntry* const baseEntry = FindLocationBaseEntry(baseID);
        if (baseEntry->RefCount > 0)
        {
            UnloadLocationBase(baseID);
            baseEntry->RefCount = 0;
        }
    }

    g_LocationBases.clear();
    g_LocationRooms.clear();
    g_LocationBaseByID.clear();

    CNavBar::DestroyBar();
}

RoomData* LookupClientLocationRoom(unsigned locationID)
{
    // Port-only: a miss returns null; the original reads through null.
    std::map<unsigned, FLocationRoomEntry*>::const_iterator it = g_LocationRooms.find(locationID);
    if (it == g_LocationRooms.end() || it->second == nullptr)
        return nullptr;
    return it->second->Room;
}

// Retail: 0x0043a2b0
BaseData* LookupClientLocationBase(unsigned baseID)
{
    return FindLocationBaseEntry(baseID)->Base;
}

// ----------------------------------------------------------------------------------------
// LocationController: base and room loading.
// ----------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    char const* const g_LocationControllerCpp =
        "E:\\FL\\Scratch\\Source\\Client\\Gf\\LocationController.cpp";

    // The base map lookup; an error to the debug log on a miss.
    // Retail: 0x00439590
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

    // The base the player enters. A base with no base ini file (universe.ini [Base] without
    // file, or a base only the server knows) has no rooms to show, and the game stops.
    FLocationBaseEntry* FindEnteredBaseEntry(unsigned baseID)
    {
        FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
        if (entry == nullptr)
        {
            DACOM_FatalError(g_LocationControllerCpp, __LINE__,
                             "The player enters base 0x%08x, which has no base ini file in "
                             "universe.ini; the game cannot go on",
                             baseID);
        }
        return entry;
    }

    // The same on the room map.
    // Retail: 0x00439610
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

    // Loads a room: its MirrorDatabase state, the server's location info, the room runtime, the
    // sync of the state's three buckets, the scene scripts and the NavBar. Callers do the room
    // lookup themselves and call it only at a zero count, when State and Runtime are clear: the
    // original allocates both unconditionally.
    // Retail: 0x00439d80
    void EnsureRoomRuntime(FLocationRoomEntry* entry, unsigned locationID)
    {
        // The original hands this base id to the room runtime's setup; CRoomRuntime::Create
        // reads the same RoomData::BaseID itself, so only the lookup (and its error on a miss)
        // is kept.
        unsigned const roomBaseID = FindLocationBaseEntry(entry->Room->BaseID)->Base->BaseID;
        (void)roomBaseID;
        entry->State = new FLocationRoomState();
        entry->State->Characters.Complete = 0;
        entry->State->ScriptBehaviors.Complete = 0;
        entry->State->AmbientScripts.Complete = 0;
        IServer* const server = GetLocationServer();
        if (server != nullptr)
            server->LocationInfoRequest(locationID, GetPlayerConnectionID(), true);
        entry->Runtime = CRoomRuntime::Create(entry->Room);
        // The three buckets are synchronized in turn. A flag still clear after the wait ends the
        // load without the scenes: quit in single player, disconnect otherwise. A set flag stays
        // set (the IClient completion slots wrote it).
        if (!g_LocationNoServerNotify)
        {
            unsigned char* const syncFlags[3] = {
                &entry->State->Characters.Complete,
                &entry->State->ScriptBehaviors.Complete,
                &entry->State->AmbientScripts.Complete,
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
                    SetClientQuitRequested(true);
                else
                    g_ServerDisconnected = true;
                return;
            }
        }
        entry->Runtime->PlayScenes();
        CNavBar::Ensure();
    }

    // Loads a base: its runtime, RoomData::Load on every room, and (with
    // g_LocationNoServerNotify clear) the server's base info, the MirrorDatabase sync of the
    // mission and news buckets, the random news item, the market, the base's solar object id and
    // its visit flags. Callers do the base lookup themselves and load only at a zero count,
    // after UnloadLocationBase cleared Runtime.
    // Retail: 0x004397a0
    void LoadLocationBase(FLocationBaseEntry* entry, unsigned baseID)
    {
        entry->Runtime = new FLocationBaseRuntime(); // the buckets' ctors clear Complete
        entry->Runtime->NewsID = 0xffffffff;
        entry->Runtime->StartLocationID = 0;

        for (std::list<FLocationRoomEntry>::iterator it = entry->Rooms.begin();
             it != entry->Rooms.end(); ++it)
        {
            it->Room->Load();
        }

        if (g_LocationNoServerNotify)
            return;

        entry->Runtime->MissionOffers.Complete = 0;
        entry->Runtime->News.Complete = 0;
        IServer* const server = GetLocalServerInterface();
        if (server != nullptr)
            server->BaseInfoRequest(baseID, GetPlayerConnectionID(), true);

        // Same synchronisation as EnsureRoomRuntime, for the two base buckets.
        unsigned char* const syncFlags[2] = {
            &entry->Runtime->MissionOffers.Complete,
            &entry->Runtime->News.Complete,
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
                SetClientQuitRequested(true);
            else
                g_ServerDisconnected = true;
            return;
        }

        // NewsID = the key of a random news entry; pick = rand() * newsCount / 32768 as a
        // truncating signed divide. No entries -> -1.
        MirrorPropertyBucket<NewsBroadcastProperties>& news = entry->Runtime->News;
        MetaNode<NewsBroadcastProperties>* node = nullptr;
        int newsCount = 0;
        while (news.List.Traverse(node, true))
            ++newsCount;
        if (newsCount > 0)
        {
            int const pick = (rand() * newsCount) / 32768;
            MetaNode<NewsBroadcastProperties>* picked = nullptr;
            int index = 0;
            node = nullptr;
            while (news.List.Traverse(node, true))
            {
                if (index == pick)
                {
                    picked = node;
                    break;
                }
                ++index;
            }
            // The pick is never null (pick < newsCount).
            entry->Runtime->NewsID = (unsigned)picked->Data->GetKey();
        }
        else
        {
            entry->Runtime->NewsID = 0xffffffff;
        }

        // No explicit base: the current one.
        ClientMarketFill(&entry->Runtime->Market, entry->Base->PriceVariance, nullptr);

        // With a server: the first object of the player's system (not null-tested) whose base
        // is this one; none, or no server -> 0.
        unsigned solarID = 0;
        if (GetLocalServerInterface() != nullptr)
        {
            Universe::ISystem const* const system =
                Universe::GetSystem(GetPlayerStarSystemID());
            Universe::SystemObject object;
            object.Nickname.Length = 0;
            object.Nickname.Data[0] = '\0';
            object.Reputation.Length = 0;
            object.Reputation.Data[0] = '\0';
            object.NextRing.Length = 0;
            object.NextRing.Data[0] = '\0';
            object.PrevRing.Length = 0;
            object.PrevRing.Data[0] = '\0';
            unsigned const objectCount = (unsigned)system->GetObjectCount();
            unsigned objectIndex = 0;
            for (objectIndex = 0; objectIndex < objectCount; ++objectIndex)
            {
                if (!system->GetSystemObject(objectIndex, &object))
                    continue;
                if (object.BaseID == baseID)
                {
                    solarID = CreateID(object.Nickname.Data);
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
            GetPlayerVisitFlags(solarID, &visitFlags, 0, 0);
            visitFlags = (unsigned char)(visitFlags | VISIT_EXTRA_INFO | VISIT_COMMODITIES | VISIT_EQUIPMENT | VISIT_SHIPS);
            SetPlayerVisitFlags(solarID, visitFlags, true);
        }

        StoryStarForgetLastObjective();
    }

    // The IServer every LocationController notification goes to, gated at every site on
    // g_LocationNoServerNotify being clear and the server existing.
    IServer* GetLocationServer()
    {
        if (g_LocationNoServerNotify)
            return nullptr;
        return GetLocalServerInterface();
    }

    // The server told the base's info is no longer wanted, RoomData::Unload on every room (the
    // room runtimes are dropped separately by UnloadClientLocationRoomState /
    // ReleaseClientLocationRoom when their count reaches 0), the base runtime destroyed. A
    // lookup miss reads through null, as in the original.
    // Retail: 0x00439b50
    void UnloadLocationBase(unsigned baseID)
    {
        FLocationBaseEntry* const found = FindLocationBaseEntry(baseID);
        IServer* const server = GetLocationServer();
        if (server != nullptr)
            server->BaseInfoRequest(baseID, GetPlayerConnectionID(), false);
        for (std::list<FLocationRoomEntry>::iterator it = found->Rooms.begin();
             it != found->Rooms.end(); ++it)
        {
            it->Room->Unload();
        }
        // The runtime's destructor is the implicit member destructors in reverse order.
        delete found->Runtime;
        found->Runtime = nullptr;
    }
} // namespace

// ----------------------------------------------------------------------------------------
// LocationController: small field accessors. Each resolves the base / room record through
// FindLocationBaseEntry / FindLocationRoomEntry, then reads or writes one field of the record.
// A miss writes an error to the debug log and the original reads through null; the setters
// below skip a miss (the record is dropped), the getters make the same read as the original.
// ----------------------------------------------------------------------------------------

// Retail: 0x0043a8d0
void* GetClientLocationBaseRuntime(unsigned baseID)
{
    // Opaque because FLocationBaseRuntime is a file-local type.
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    return static_cast<void*>(entry->Runtime);
}

MirrorPropertyBucket<MissionVendorProperties>* GetClientLocationBaseMissionOffers(unsigned baseID)
{
    // GetClientLocationBaseRuntime as NN_MissionVendor uses it: the bucket starts the runtime.
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    return &entry->Runtime->MissionOffers;
}

// Retail: 0x0043a630
MirrorPropertyBucket<NewsBroadcastProperties>* GetClientLocationBaseNews(unsigned baseID)
{
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    return &entry->Runtime->News;
}

// Retail: 0x0043a510
ClientMarket* GetClientLocationBaseMarket(unsigned baseID)
{
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    return &entry->Runtime->Market;
}

// Retail: 0x0043b630
BaseData* GetClientCurrentLocationBaseData()
{
    FLocationBaseEntry* const entry = FindLocationBaseEntry(g_LocationCurrentBase);
    return entry->Base;
}

// Retail: 0x0043a5a0
void SetClientLocationBaseStartLocation(unsigned baseID, unsigned locationID)
{
    // A start location that is no room of any base is stored as none; the base's own start
    // room is used then.
    if (locationID != 0 && LookupClientLocationRoom(locationID) == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Start location 0x%08x of base 0x%08x is no room of any base; "
              "the base's start room is used\n",
              g_LocationControllerCpp, __LINE__, locationID, baseID);
        locationID = 0;
    }
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    if (entry != nullptr && entry->Runtime != nullptr)
        entry->Runtime->StartLocationID = locationID;
}

// Retail: 0x0043aaf0
void SetClientLocationBaseMissionListComplete(unsigned baseID)
{
    // Caller: the IClient GFCOMPLETEMISSIONCOMPUTERLIST handler. The original guards only a
    // null runtime, not a lookup miss.
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    if (entry != nullptr && entry->Runtime != nullptr)
        entry->Runtime->MissionOffers.Complete = 1;
}

// Retail: 0x0043a960
void UpsertClientLocationBaseMissionOffer(MissionVendorProperties const& offer)
{
    // Caller: the IClient mission offer handler.
    FLocationBaseEntry* const entry = FindLocationBaseEntry(offer.BaseID);
    if (entry != nullptr && entry->Runtime != nullptr)
        entry->Runtime->MissionOffers.Upsert(offer);
}

// Retail: 0x0043a9f0
void EraseClientLocationBaseMissionOffer(unsigned baseID, unsigned long key)
{
    // Caller: the IClient mission offer removal handler.
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    if (entry != nullptr && entry->Runtime != nullptr)
        entry->Runtime->MissionOffers.Erase(key);
}

// Retail: 0x0043a6c0
void UpsertClientLocationBaseNews(NewsBroadcastProperties const& news)
{
    // Caller: the IClient news handler.
    FLocationBaseEntry* const entry = FindLocationBaseEntry(news.BaseID);
    if (entry != nullptr && entry->Runtime != nullptr)
        entry->Runtime->News.Upsert(news);
}

// Retail: 0x0043a750
void EraseClientLocationBaseNews(unsigned baseID, unsigned long key)
{
    // Caller: the IClient news removal handler.
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    if (entry != nullptr && entry->Runtime != nullptr)
        entry->Runtime->News.Erase(key);
}

// Retail: 0x0043a860
void SetClientLocationBaseNewsListComplete(unsigned baseID)
{
    // Caller: the IClient GFCOMPLETENEWSBROADCASTLIST handler.
    FLocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    if (entry != nullptr && entry->Runtime != nullptr)
        entry->Runtime->News.Complete = 1;
}

// Retail: 0x0043ab60
void* GetClientLocationRoomState(unsigned locationID)
{
    FLocationRoomEntry* const entry = FindLocationRoomEntry(locationID);
    return static_cast<void*>(entry->State);
}

// Helpers local to this file.
namespace
{
    // GetClientLocationRoomState with the typed state. The original reads the state through the
    // null entry of an unknown room; here a miss gives no state, which the setters skip.
    FLocationRoomState* FindClientLocationRoomState(unsigned locationID)
    {
        FLocationRoomEntry* const entry = FindLocationRoomEntry(locationID);
        return (entry != nullptr) ? entry->State : nullptr;
    }
} // namespace

// Retail: 0x0043abf0
void UpsertClientLocationRoomCharacter(CharacterProperties const& character)
{
    // The room entry is looked up a second time for the room runtime's update.
    FLocationRoomState* const state = FindClientLocationRoomState(character.RoomID);
    if (state != nullptr)
        state->Characters.Upsert(character);
    FLocationRoomEntry* const entry = FindLocationRoomEntry(character.RoomID);
    if (entry != nullptr && entry->Runtime != nullptr)
        entry->Runtime->UpdateCharacter(character);
}

// Retail: 0x0043ace0
void SetClientLocationRoomCharactersComplete(unsigned locationID)
{
    FLocationRoomState* const state = FindClientLocationRoomState(locationID);
    if (state != nullptr)
        state->Characters.Complete = 1;
}

// Retail: 0x0043ade0
void UpsertClientLocationRoomScriptBehavior(ScriptBehavior const& behavior)
{
    FLocationRoomState* const state = FindClientLocationRoomState(behavior.LocationID);
    if (state != nullptr)
        state->ScriptBehaviors.Upsert(behavior);
}

// Retail: 0x0043ae70
void EraseClientLocationRoomScriptBehavior(unsigned locationID, unsigned long key)
{
    FLocationRoomState* const state = FindClientLocationRoomState(locationID);
    if (state != nullptr)
        state->ScriptBehaviors.Erase(key);
}

// Retail: 0x0043af80
void SetClientLocationRoomScriptBehaviorsComplete(unsigned locationID)
{
    FLocationRoomState* const state = FindClientLocationRoomState(locationID);
    if (state != nullptr)
        state->ScriptBehaviors.Complete = 1;
}

// Retail: 0x0043b080
void UpsertClientLocationRoomAmbientScript(AmbientScriptProperties const& script)
{
    FLocationRoomState* const state = FindClientLocationRoomState(script.RoomID);
    if (state != nullptr)
        state->AmbientScripts.Upsert(script);
}

// Retail: 0x0043b110
void EraseClientLocationRoomAmbientScript(unsigned locationID, unsigned long key)
{
    FLocationRoomState* const state = FindClientLocationRoomState(locationID);
    if (state != nullptr)
        state->AmbientScripts.Erase(key);
}

// Retail: 0x0043b220
void SetClientLocationRoomAmbientScriptsComplete(unsigned locationID)
{
    FLocationRoomState* const state = FindClientLocationRoomState(locationID);
    if (state != nullptr)
        state->AmbientScripts.Complete = 1;
}

MirrorPropertyBucket<CharacterProperties>* GetClientLocationRoomCharacters(unsigned locationID)
{
    // GetClientLocationRoomState, typed: the character bucket starts the state. No state check.
    FLocationRoomState* const state = FindClientLocationRoomState(locationID);
    return &state->Characters;
}

// Retail: 0x0043ad50
MirrorPropertyBucket<ScriptBehavior>* GetClientLocationRoomScriptBehaviors(unsigned locationID)
{
    // No state check.
    FLocationRoomState* const state = FindClientLocationRoomState(locationID);
    return &state->ScriptBehaviors;
}

// Retail: 0x0043aff0
MirrorPropertyBucket<AmbientScriptProperties>* GetClientLocationRoomAmbientScripts(
    unsigned locationID)
{
    // No state check.
    FLocationRoomState* const state = FindClientLocationRoomState(locationID);
    return &state->AmbientScripts;
}

// Retail: 0x0043a340
bool IsClientLocationRoomLoaded(unsigned locationID)
{
    // Loaded is set by RoomData::Load.
    FLocationRoomEntry* const entry = FindLocationRoomEntry(locationID);
    return entry->Room->Loaded;
}

// Retail: 0x0043a460
CRoomRuntime* GetClientCurrentLocationRuntime()
{
    // Only the low 30 bits are tested, but the map is searched with the whole
    // value.
    if ((g_LocationCurrentRoom & ID_VALUE_MASK) == 0)
        return nullptr;
    FLocationRoomEntry* const entry = FindLocationRoomEntry(g_LocationCurrentRoom);
    return entry->Runtime;
}

// Retail: 0x0043a080
void UnloadClientLocationRoomState(unsigned locationID)
{
    FLocationRoomEntry* entry = FindLocationRoomEntry(locationID);
    IServer* const server = GetLocationServer();
    if (server != nullptr)
        server->LocationInfoRequest(locationID, GetPlayerConnectionID(), false);

    if (entry->Runtime != nullptr)
        DestroyRoomRuntime(entry->Runtime);
    entry->Runtime = nullptr;
    delete entry->State;
    entry->State = nullptr;
}

// Retail: 0x00438c90
ICamera* GetClientRoomCamera()
{
    // Same low-30-bit test as GetClientCurrentLocationRuntime.
    if ((g_LocationCurrentRoom & ID_VALUE_MASK) == 0)
        return nullptr;
    FLocationRoomEntry* const entry = FindLocationRoomEntry(g_LocationCurrentRoom);
    if (entry->Runtime == nullptr)
        return nullptr;
    return GetRoomRuntimeCamera(entry->Runtime);
}

// Helpers local to this file.
namespace
{
    // NN_Inventory handles the property as the ship-dealer reselect block.
    // Retail: 0x00439220
    void NotifyInventoryLocationLeft()
    {
        CWin3D* const inventory = Win3DFindByName("NN_Inventory");
        if (inventory == nullptr)
            return;
        if (inventory->AsWinControl() == nullptr)
            return;
        inventory->AsWinControl()->SetProperty(INV_PROP_LOCATION_LEFT, 0, 0);
    }

    // Leave the current location while the base changes. location is the caller's
    // g_LocationCurrentRoom; the body re-reads it itself.
    // Retail: 0x0043b970
    void LeaveClientLocationRoom(unsigned location)
    {
        NNArrivalTextDestroy();
        unsigned const current = g_LocationCurrentRoom;
        FLocationRoomEntry* const entry = FindLocationRoomEntry(current);
        entry->RefCount -= 1;
        if (entry->RefCount == 0)
        {
            // The entry is looked up a second time, as in the original.
            FLocationRoomEntry* const again = FindLocationRoomEntry(current);
            IServer* const server = GetLocationServer();
            if (server != nullptr)
                server->LocationInfoRequest(current, GetPlayerConnectionID(), false);
            if (again->Runtime != nullptr)
                DestroyRoomRuntime(again->Runtime);
            again->Runtime = nullptr;
            delete again->State;
            again->State = nullptr;
        }
        // LocationExit gets the argument, not g_LocationCurrentRoom.
        IServer* const server = GetLocationServer();
        if (server != nullptr)
            server->LocationExit(location, GetPlayerConnectionID());
        g_LocationCurrentRoom = 0;
        g_LocationCurrentBaseEntry = nullptr;
        g_LocationCurrentRoomEntry = nullptr;
        NotifyInventoryLocationLeft();
    }

    // Drops one reference to location; at 0 the server is told and the runtime and state are
    // released, as UnloadClientLocationRoomState does.
    // Retail: 0x00439690
    void ReleaseClientLocationRoom(unsigned location)
    {
        FLocationRoomEntry* const entry = FindLocationRoomEntry(location);
        entry->RefCount -= 1;
        if (entry->RefCount != 0)
            return;
        FLocationRoomEntry* const again = FindLocationRoomEntry(location);
        IServer* const server = GetLocationServer();
        if (server != nullptr)
            server->LocationInfoRequest(location, GetPlayerConnectionID(), false);
        if (again->Runtime != nullptr)
            DestroyRoomRuntime(again->Runtime);
        again->Runtime = nullptr;
        delete again->State;
        again->State = nullptr;
    }

    // The base id of the base location belongs to, through Common's unloaded room data and the
    // base map; ChangeClientLocation uses it twice. 0 when location is 0; an unknown
    // room writes an error to the debug log and answers 0.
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
        FLocationBaseEntry* const entry = FindLocationBaseEntry(room->BaseID);
        if (entry == nullptr)
            return 0;
        return entry->Base->BaseID;
    }
} // namespace

// Retail: 0x00439200
void ResetClientLocationController()
{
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

// Retail: 0x00439540
void TickClientLocationController(float deltaSeconds)
{
    unsigned const pending = g_LocationPendingRoom;
    if ((pending & ID_VALUE_MASK) == 0)
        return;
    // x87 compare: less or unordered keeps waiting.
    g_LocationPendingElapsed += deltaSeconds;
    if (g_LocationPendingElapsed < g_LocationPendingDelay ||
        g_LocationPendingElapsed != g_LocationPendingElapsed ||
        g_LocationPendingDelay != g_LocationPendingDelay)
    {
        return;
    }
    // A change to a location that is no room of any base is refused.
    if (LookupClientLocationRoom(pending) == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Room change to location 0x%08x, which is no room of any base, "
              "is refused\n",
              g_LocationControllerCpp, __LINE__, pending);
        g_LocationPendingRoom = 0;
        g_LocationPendingAudio = false;
        return;
    }
    ChangeClientLocation(pending);
    // g_LocationPendingRoom is re-read after the change.
    if (g_LocationPendingAudio)
        ApplyLocationAudio(g_LocationPendingRoom);
    g_LocationPendingRoom = 0;
    g_LocationPendingAudio = false;
}

// Retail: 0x0043ba90
void QueueClientLocationChange(unsigned location, float delay, bool withAudio)
{
    g_LocationPendingRoom = location;
    g_LocationPendingAudio = withAudio;
    g_LocationPendingElapsed = 0.0f;
    g_LocationPendingDelay = delay;
}

// Retail: 0x0043b290
void EnterClientLocationBase(unsigned baseID)
{
    g_LocationCurrentBase = baseID;
    IServer* const server = GetLocationServer();
    if (server != nullptr)
        server->BaseEnter(baseID, GetPlayerConnectionID());

    FLocationBaseEntry* const entry = FindEnteredBaseEntry(baseID);
    if (entry->RefCount == 0)
        LoadLocationBase(entry, baseID);
    entry->RefCount += 1;

    // The start location the server set, else BaseData's own. The base is looked up again each
    // time, as in the original.
    unsigned startLocation = FindLocationBaseEntry(baseID)->Runtime->StartLocationID;
    if (startLocation == 0)
    {
        if (GetLocalServerInterface() != nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_LocationControllerCpp, 0x405,
                  "Failed to get start location\n");
        }
        startLocation = FindLocationBaseEntry(baseID)->Base->StartRoomID;
    }

    // A base with no room to start in cannot be shown.
    if (LookupClientLocationRoom(startLocation) == nullptr)
    {
        DACOM_FatalError(g_LocationControllerCpp, __LINE__,
                         "Base 0x%08x has start room 0x%08x, which is no room of the base in its "
                         "base ini file; the game cannot go on",
                         baseID, startLocation);
    }

    ApplyLocationAudio(startLocation);
    ChangeClientLocation(startLocation);
}

// Retail: 0x0043b570
void SetClientLocationBase(unsigned baseID)
{
    g_LocationCurrentBase = baseID;
    IServer* const server = GetLocationServer();
    if (server != nullptr)
        server->BaseEnter(baseID, GetPlayerConnectionID());
    FLocationBaseEntry* const entry = FindEnteredBaseEntry(baseID);
    if (entry->RefCount == 0)
        LoadLocationBase(entry, baseID);
    entry->RefCount += 1;
}

// Retail: 0x0043b6b0
void ChangeClientLocation(unsigned location)
{
    g_LocationInTransition = true;

    // The current location is tested whole here, not masked.
    unsigned const oldBase = LocationBaseOf(g_LocationCurrentRoom);
    unsigned const newBase = LocationBaseOf(location);

    if (oldBase != 0 && newBase != 0 && oldBase != newBase)
    {
        // A base change.
        if ((g_LocationCurrentRoom & ID_VALUE_MASK) != 0)
            LeaveClientLocationRoom(g_LocationCurrentRoom);
        FLocationBaseEntry* const oldEntry = FindLocationBaseEntry(oldBase);
        oldEntry->RefCount -= 1;
        if (oldEntry->RefCount == 0)
            UnloadLocationBase(oldBase);
        IServer* server = GetLocationServer();
        if (server != nullptr)
            server->BaseExit(oldBase, GetPlayerConnectionID());
        g_LocationCurrentBase = 0;
        CNavBar::DestroyBar();
        g_LocationCurrentBase = newBase;
        server = GetLocationServer();
        if (server != nullptr)
            server->BaseEnter(newBase, GetPlayerConnectionID());
        FLocationBaseEntry* const newEntry = FindLocationBaseEntry(newBase);
        if (newEntry->RefCount == 0)
            LoadLocationBase(newEntry, newBase);
        newEntry->RefCount += 1;
        SetPlayerBaseID(newBase);
        SetPlayerLocationID(location);
        SetGameflowLocationBase(newBase);
    }
    else if ((g_LocationCurrentRoom & ID_VALUE_MASK) != 0)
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
        NotifyInventoryLocationLeft();
    }

    // The new location and its two records.
    g_LocationCurrentRoom = location;
    if (location != 0)
    {
        RoomData* const room = BaseDataListGet()->GetUnloadedRoomData(location);
        if (room != nullptr)
        {
            g_LocationCurrentBaseEntry = FindLocationBaseEntry(room->BaseID);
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
    // The queued change's timer is reset, not its target.
    g_LocationPendingElapsed = 0.0f;
    g_LocationPendingDelay = 0.0f;

    IServer* const server = GetLocationServer();
    if (server != nullptr)
        server->LocationEnter(location, GetPlayerConnectionID());

    // The room lookup (every caller passes a room of a loaded base); at a zero count
    // EnsureRoomRuntime loads the room.
    FLocationRoomEntry* const roomEntry = FindLocationRoomEntry(g_LocationCurrentRoom);
    if (roomEntry->RefCount == 0)
        EnsureRoomRuntime(roomEntry, g_LocationCurrentRoom);
    roomEntry->RefCount += 1;
    g_LocationInTransition = false;
}

// Retail: 0x0043b3e0
void LeaveClientLocationBase()
{
    unsigned const base = g_LocationCurrentBase;
    if ((base & ID_VALUE_MASK) == 0)
        return;

    unsigned const current = g_LocationCurrentRoom;
    if ((current & ID_VALUE_MASK) != 0)
    {
        NNArrivalTextDestroy();
        FLocationRoomEntry* const roomEntry = FindLocationRoomEntry(g_LocationCurrentRoom);
        roomEntry->RefCount -= 1;
        if (roomEntry->RefCount == 0)
            UnloadClientLocationRoomState(g_LocationCurrentRoom);
        IServer* const server = GetLocationServer();
        if (server != nullptr)
            server->LocationExit(current, GetPlayerConnectionID());
        g_LocationCurrentRoom = 0;
        g_LocationCurrentBaseEntry = nullptr;
        g_LocationCurrentRoomEntry = nullptr;
        NotifyInventoryLocationLeft();
    }

    // The base lookup reads through null on a miss, as in the original; at a zero count the base
    // is unloaded; then BaseExit.
    FLocationBaseEntry* const entry = FindLocationBaseEntry(base);
    entry->RefCount -= 1;
    if (entry->RefCount == 0)
        UnloadLocationBase(base);
    IServer* const server = GetLocationServer();
    if (server != nullptr)
        server->BaseExit(base, GetPlayerConnectionID());
    g_LocationCurrentBase = 0;
    CNavBar::DestroyBar();
}

// Retail: 0x0043bbc0
void DrawClientLocation()
{
    if (g_LocationCurrentRoomEntry == nullptr)
        return;
    CRoomRuntime* const runtime = g_LocationCurrentRoomEntry->Runtime;
    if (runtime == nullptr)
        return;
    runtime->Draw();
}

unsigned GetClientLocationCurrentBase()
{
    return g_LocationCurrentBase;
}

// Retail: 0x0043bc90
unsigned GetClientLocationBaseSolarID()
{
    return g_LocationBaseSolarID;
}

// Retail: 0x0043bbe0
int GetClientCurrentBaseStridName()
{
    // On a miss the lookup writes an error to the debug log and the null entry is read, as in
    // the original.
    FLocationBaseEntry* const entry = FindLocationBaseEntry(g_LocationCurrentBase);
    BaseData* const base = entry->Base;
    if (base == nullptr)
        return 0;
    Universe::IBase const* const record = Universe::GetBase(base->GetBaseID());
    if (record == nullptr)
        return 0;
    return record->StridName;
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
    g_LocationInTransition = true;
}
