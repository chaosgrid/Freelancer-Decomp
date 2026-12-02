// The mission-objective table (g_BestPaths) and the accessors and server-message handlers that
// read and change it. Declared in best_path.h.
//
// Retail: freelancer.exe.

#include "NeuroNet/Missions/best_path.h"

#include "Core/player_state.h" // GetPlayerStarSystemIDRetail (FUN_004c4830 -> DAT_00673354)
#include "Space/client_gameobj.h"         // CClientGameobj
#include "Space/client_objdb.h"           // ClientObjDB_GetKindHead / ClientObjDB_FindEqObjByVibeID
#include "Common/Object.h"         // CObject, CEqObj::DockingBaseId
#include "Common/Goods.h"           // BaseWatcher
#include "Common/IObjInspectImpl.h"           // IObjRW, ObjRwFromWatchable
#include "Server/Pub.h"          // NNObjectiveState
#include "Common/Universe.h"        // Universe::get_base
#include "DACOM/DACOM.h"                  // FDUMP
#include "Port/BitCast.h"
#include "Space/HUD/hud_contact_list.h"       // g_HUDContactListRefreshRequested (DAT_0067494c)
#include "NeuroNet/NavMap/nn_navmap.h"              // g_NavMapRouteChanged (DAT_006720c9)
#include "NeuroNet/Missions/nn_story_star.h"          // StoryStarReset / StoryStarAddHistory / StoryStarPushPending
#include "Space/player_spawn.h"           // GetPlayerWaypointCountRetail / ResetPlayerWaypointsRetail
#include "RPC/IClientArgs.h"       // the slot 71 / 72 / 73 argument records

#include <cstring>
#include <utility>

// DAT_0067294c; static init LAB_004c3bd0 (FUN_004c59a0, the empty map), teardown LAB_004c3c00.
std::map<unsigned, BestPath> g_BestPaths;

namespace
{
    // DAT_006728d8 -- the docking solar of the last base a record named (static init
    // LAB_004c5060).
    // FUN_004c5940 is the exe's copy of BaseWatcher::BaseWatcher(IObjRW*); its one caller (static
    // init LAB_004c5060) constructs this watcher.
    BaseWatcher g_BestPathBaseWatcher;
    // DAT_006728e0 -- the star system of g_BestPathBaseID (0 until get_base answers).
    unsigned g_BestPathBaseSystem = 0;
    // DAT_00673394 -- the base id the watcher was resolved for.
    unsigned g_BestPathBaseID = 0;
    // DAT_00673398 -- ObjDB bucket 2 was searched for g_BestPathBaseID's solar.
    unsigned char g_BestPathBaseSearched = 0;

    // FUN_004c5090 (also inlined twice in FUN_004c5110): the first solar of ObjDB bucket 2
    // whose docking base (CEqObj +0x160) is g_BestPathBaseID becomes the watched object.
    void SearchBaseSolar()
    {
        g_BestPathBaseSearched = 1;
        int const solarKind = 2;
        for (CClientGameobj* go = ClientObjDB_GetKindHead(&solarKind); go != nullptr;
             go = go->m_ListNext)
        {
            // Narrowed to a CSolar and read unguarded, as in retail (bucket 2 only holds
            // solars).
            CObject* const obj = go->m_Object;
            CEqObj* solar = nullptr;
            if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SOLAR))
                solar = static_cast<CEqObj*>(obj);
            if (solar->m_DockingBaseID == g_BestPathBaseID)
            {
                g_BestPathBaseWatcher.Set(static_cast<CWatchable const*>(static_cast<IObjRW*>(go)));
                return;
            }
        }
    }

    // The 'B' branch of FUN_004c5110 and of FUN_004c52d0. The two spell it differently
    // (FUN_004c5110 inlines the search twice and guards set_pointer(0) with a null test;
    // FUN_004c52d0 calls FUN_004c5090 and BaseWatcher::set) but take the same paths. A base in
    // another system returns the (now empty) watcher at once.
    IObjRW* ResolveBaseObject(unsigned baseID)
    {
        if (g_BestPathBaseID != baseID)
        {
            g_BestPathBaseID = baseID;
            g_BestPathBaseSystem = 0;
            g_BestPathBaseWatcher.Set(nullptr);
            g_BestPathBaseSearched = 0;
            Universe::IBase* const base = Universe::GetBase(baseID);
            if (base != nullptr)
            {
                g_BestPathBaseSystem = base->m_SystemID;
                if (g_BestPathBaseSystem != GetPlayerStarSystemIDRetail())
                    return WatchedObject(g_BestPathBaseWatcher);
                SearchBaseSolar();
            }
        }
        if (g_BestPathBaseSystem == GetPlayerStarSystemIDRetail() && g_BestPathBaseSearched == 0)
            SearchBaseSolar();
        return WatchedObject(g_BestPathBaseWatcher);
    }

    // The first 'B' (0x42) or 'R' (0x52) token of the record's chain, as FUN_004c5110 and
    // FUN_004c52d0 walk it.
    FmtStr::Val const* FindObjectToken(BestPathWaypoint const* waypoint)
    {
        for (FmtStr::Val const* token = waypoint->m_Marker.m_Head; token != nullptr; token = token->m_Next)
        {
            if (token->m_TypeTag == FmtStr::TAG_BASE || token->m_TypeTag == FmtStr::TAG_REP_INSTANCE)
                return token;
        }
        return nullptr;
    }

    // The object a 'B' / 'R' token names: 'R' through FUN_00541890(data, 0), 'B' through
    // ResolveBaseObject.
    IObjRW* ResolveObjectToken(FmtStr::Val const* token)
    {
        unsigned const data = token->value;
        if (token->m_TypeTag == FmtStr::TAG_REP_INSTANCE)
            return ClientObjDB_FindEqObjByVibeID(data, 0);
        return ResolveBaseObject(data);
    }
}

int BestPathGetWaypointCount()
{
    // FUN_004c4fb0.
    if (g_BestPaths.empty())
        return 0;
    BestPath const& path = g_BestPaths.begin()->second;
    if (path.waypoints.empty())
        return 0;
    return static_cast<int>(path.waypoints.size());
}

BestPathWaypoint* BestPathGetWaypoint(int index)
{
    // FUN_004c4ff0.
    if (g_BestPaths.empty())
        return nullptr;
    if (index < 0)
        return nullptr;
    BestPath& path = g_BestPaths.begin()->second;
    if (path.waypoints.empty())
        return nullptr;
    if (static_cast<unsigned>(index) >= static_cast<unsigned>(path.waypoints.size()))
        return nullptr;
    return &path.waypoints[static_cast<size_t>(index)];
}

BestPath* BestPathGetFirst()
{
    // FUN_004c5040 (see best_path.h).
    if (g_BestPaths.empty())
        return nullptr;
    return &g_BestPaths.begin()->second;
}

int BestPathFirstWaypointNotKind3()
{
    // FUN_004c5490 (FUN_004c4ff0 inlined). The lookup cannot fail for Index < count, so the
    // null retail would dereference is never reached.
    int const count = BestPathGetWaypointCount();
    for (int index = 0; index < count; ++index)
    {
        BestPathWaypoint const* const waypoint = BestPathGetWaypoint(index);
        if (waypoint->m_ObjectiveState != NN_OBJECTIVE_COMPLETE)
            return index;
    }
    return -1;
}

bool BestPathHasText()
{
    // FUN_004c58e0.
    if (g_BestPaths.empty())
        return false;
    BestPath const& path = g_BestPaths.begin()->second;
    if (path.waypoints.empty())
        return false;
    unsigned const madLibID = path.text.m_MadLibID;
    return madLibID != 1 && madLibID != 0;
}

unsigned BestPathWaypointHash(int index)
{
    // FUN_004c5530 (FUN_004c4ff0 inlined).
    BestPathWaypoint* const waypoint = BestPathGetWaypoint(index);
    if (waypoint == nullptr)
        return 0;
    unsigned hash = waypoint->m_Marker.m_MadLibID;
    for (FmtStr::Val const* token = waypoint->m_Marker.m_Head; token != nullptr; token = token->m_Next)
    {
        hash = (hash << 1) | (hash >> 31);
        if (token->m_TypeTag != FmtStr::TAG_REP_INSTANCE && token->m_TypeTag != FmtStr::TAG_NAV_MARKER)
            hash += token->value; // the raw payload dword, whatever the tag (0x21 adds the pointer)
    }
    return hash;
}

IObjRW* BestPathWaypoint::ResolveObject() const
{
    // FUN_004c5110.
    FmtStr::Val const* const token = FindObjectToken(this);
    if (token == nullptr)
        return nullptr;
    return ResolveObjectToken(token);
}

bool BestPathWaypoint::ResolvePosition(Vector* outPos, unsigned* outSystem) const
{
    // FUN_004c52d0.
    FmtStr::Val const* const objectToken = FindObjectToken(this);
    if (objectToken != nullptr)
    {
        IObjRW* const object = ResolveObjectToken(objectToken);
        if (object != nullptr)
        {
            *outSystem = GetPlayerStarSystemIDRetail();
            *outPos = object->GetPosition();
            return true;
        }
    }

    // Otherwise the first 'N' (0x4e) token's data block {+0x00 system, +0x08 position}.
    for (FmtStr::Val const* token = m_Marker.m_Head; token != nullptr; token = token->m_Next)
    {
        if (token->m_TypeTag != FmtStr::TAG_NAV_MARKER)
            continue;

        FmtStr::NavMarker const* const block = token->marker;
        *outSystem = block->systemID;
        BitCopy(*outPos, block->position);   // marker data, copied bit for bit
        return true;
    }
    return false;
}

void BestPathObjectivesChanged()
{
    // FUN_004bcbf0.
    g_NavMapRouteChanged = 1;             // DAT_006720c9
    g_HUDContactListRefreshRequested = 1; // DAT_0067494c
    if (g_BestPaths.empty())
        return;

    ResetPlayerWaypointsRetail(); // FUN_004c46c0
    int const count = BestPathGetWaypointCount();
    for (int index = 0; index < count; ++index)
    {
        // FUN_004c4ff0 cannot fail for Index < Count; retail would read through the null
        // anyway.
        BestPathWaypoint* const waypoint = BestPathGetWaypoint(index);
        if ((waypoint->m_ObjectiveState & OBJECTIVE_REQUEST_RESET) != 0)
            StoryStarReset();                    // FUN_004b9bb0, inlined
        if ((waypoint->m_ObjectiveState & OBJECTIVE_REQUEST_HISTORY) != 0)
            StoryStarAddHistory(&waypoint->m_Marker);  // FUN_004ba2a0
        if ((waypoint->m_ObjectiveState & OBJECTIVE_REQUEST_PENDING) != 0)
            StoryStarPushPending(&waypoint->m_Marker); // FUN_004b9f90
        waypoint->m_ObjectiveState &= OBJECTIVE_STATE_MASK;
    }
}

void BestPathReplaceObjective(ServerReplaceMissionObjectiveInfo const* info)
{
    // FUN_005a5b60: retail takes the mission with operator[] (an unknown id gets an empty path)
    // and writes the record at the byte index with no bounds test. The port changes only a record
    // that exists.
    std::map<unsigned, BestPath>::iterator const it = g_BestPaths.find(info->missionID);
    if (it == g_BestPaths.end())
        return;
    if (info->objectiveIndex >= it->second.waypoints.size())
        return;
    BestPathWaypoint* const records = it->second.waypoints.data();
    records[info->objectiveIndex].m_Marker = info->text;
    records[info->objectiveIndex].m_ObjectiveState = info->objectiveType;
}

void BestPathSetObjectives(ServerSetMissionObjectivesInfo const* info)
{
    // LAB_005a5bc0.
    g_BestPaths.clear();                     // FUN_004c5a80

    // An empty title while the player has waypoints and a mission type of 7 or 8 returns at
    // once -- without FUN_004bcbf0.
    unsigned const titleMadLib = info->textA.m_MadLibID;
    if ((titleMadLib == 0 || titleMadLib == 1) && GetPlayerWaypointCountRetail() > 0 &&
        (info->missionType == 7 || info->missionType == 8))
        return;

    // No records -> straight to FUN_004bcbf0 with the map left empty.
    if (info->count != 0)
    {
        std::pair<std::map<unsigned, BestPath>::iterator, bool> const inserted =
            g_BestPaths.insert(std::make_pair(info->missionID, BestPath()));
        BestPath& path = inserted.first->second;

        path.waypoints.reserve(info->count);

        for (unsigned index = 0; index < info->count; ++index)
        {
            BestPathWaypoint record;
            record.m_Marker = info->entries[index].text;
            record.m_ObjectiveState = info->entries[index].state;
            path.waypoints.push_back(record);
        }

        path.title = info->textA;
        path.missionType = info->missionType;
        path.text = info->textB;
    }

    BestPathObjectivesChanged(); // FUN_004bcbf0
}

void BestPathSetObjectiveState(ServerMissionObjectiveStateInfo const* info)
{
    // LAB_005a5e80.
    std::map<unsigned, BestPath>::iterator const it = g_BestPaths.find(info->missionID);
    if (it == g_BestPaths.end())
        return;
    // Retail does not test the index (005a5e80); the port changes only a record that exists.
    if (info->objectiveIndex >= it->second.waypoints.size())
        return;
    it->second.waypoints.data()[info->objectiveIndex].m_ObjectiveState = info->state;
}
