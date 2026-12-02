// Server-wide object lookup and transit: Server_FindObject and Server_FindLiveObject with their
// lookup cache, the table of objects in transit between systems, the queue of ships that have
// exited a dock, and the teardown steps that PlayerDB::cleanup and logout share.
//
// Retail: Server.dll.

#include "../../include/server_pub.h"
#include "../../include/common_net.h"
#include "../../include/common_physys.h"
#include "../../include/common_id.h"
#include "../../include/server_playerdata.h"
#include "../../include/common_ini.h"
#include "../../include/common_misc.h"
#include "../../include/x86math.h" // CI3DMathEngine
#include "../../include/common_universe.h"
#include "../../include/server_sysdb.h"
#include "../../include/server_gameobject.h" // GameObject's +0x154..+0x160 slots (StarSystem::RemovePlayer/unload)
#include "../../include/server_createinfo.h"
#include "../../include/rpc_iclient.h"
#include "../server_internal.h"
#include <windows.h>
#include <cmath>
#include <list>
#include "../../include/server_iserverimpl.h"   // IServerImpl, Server
#include "../../include/server_controller.h"
#include "../../include/server_fuse.h"     // ServerFuseDB (FUN_06cfd4b0 / FUN_06cfd3a0)

// FUN_06cfffd0 (cdecl), called only from IServerImpl::Startup. SysDB_Initialize never reads
// the argument retail pushes; FUN_06cfd4b0 is the fuse DB load.
void Server_PlayerSubsystemInit(unsigned int maxPlayers, unsigned int allowPvp) {
    (void)maxPlayers;
    g_AllowPvp = (unsigned char)allowPvp;
    SysDB_Initialize();
    ServerFuseDB::LoadAll();
}

CStarSystem* g_LookupCacheSystem = nullptr; // DAT_06d8d92c

// FUN_06cffff0, called only by IServerImpl::Shutdown. Only the StarSystem half of the
// lookup cache is cleared; the watcher half is left as it is.
void Server_CleanupPhysics() {
    ServerFuseDB::Clear();
    SysDB_Shutdown();
    g_LookupCacheSystem = nullptr;
}

// The two teardown steps PlayerDB::cleanup and PlayerDB::logout share, retail FUN_06d00010
// (leave the system, via FUN_06d08890) and FUN_06d18880 (leave the base).
//
// FUN_06d00010 / FUN_06d08890: StarSystem::RemovePlayer, flush the pending visits, event
// 0x3a when system_id was set, and in single player the last player out unloads the
// system (event 0x3d, StarSystem::unload).
//
// THE MISS ARM: on a SysMap miss retail runs FUN_06d08890 on the head node's value slot,
// which SysMap's constructor (FUN_06d104a0) never constructs, so it reads stale heap bytes
// (player-list head, ISystem*, loaded byte) and normally faults at .text:06d0874c. A miss
// needs a system id with no SysMap entry: +0x3e0 can come from IBase::SystemId, a bare
// CreateID of the base's `system` key that Common never checks against the system list.
// MSVC's std::map head is equally unconstructed (_Buyheadnode), so the port addresses that
// storage through the iterator's node pointer (MSVC-STL specific: _Ptr, _Myval) and runs
// the same body on it.
void PlayerDB_LeaveSystem(PlayerData& slot, unsigned int sessionID) {
    unsigned int const systemID = slot.m_SystemID;
    if ((systemID & 0x3fffffff) == 0) {
        return;
    }

    // A key above the id is a miss too.
    SysDB::SysMapType::iterator it = SysDB::g_SysMap.lower_bound(systemID);
    if (it == SysDB::g_SysMap.end() || systemID < it->first) {
        it = SysDB::g_SysMap.end();
    }
    // KNOWN CRASH (intentional, retail-faithful, owner's decision): on a miss System is the
    // unconstructed storage of SysMap's head node -- the player's system id has no SysMap
    // entry; check universe.ini. See THE MISS ARM above.
    CStarSystem& system = it._Ptr->_Myval.second; // KNOWN CRASH on SysMap miss, see above

    system.RemovePlayer(sessionID);                               // FUN_06d08740

    slot.FlushPendingVisits();

    if (slot.m_SystemID != 0) {
        slot.m_SystemID = 0;
        unsigned int payload[3];
        // KNOWN CRASH site on SysMap miss (garbage m_SystemInfo) -- see System above.
        payload[0] = system.m_SystemInfo->m_NicknameID;
        payload[1] = 0;
        payload[2] = sessionID;
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, payload);
    }

    // Single player: the last player out turns the system off.
    if (!SinglePlayer() || system.m_Loaded == 0)
        return;
    system.m_Loaded = 0;
    // KNOWN CRASH site on SysMap miss (garbage m_SystemInfo) -- see System above.
    unsigned int systemNickname = system.m_SystemInfo->m_NicknameID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_UNLOADED, &systemNickname);
    system.Unload();                                           // FUN_06d072c0
}

// ---------------------------------------------------------------------------
// The dock-exited ship list (server_gameobject.h). FUN_06d00090 / FUN_06d000d0 are
// this definition's construction and atexit destruction.
// ---------------------------------------------------------------------------
std::list<CSrvShip*> g_DockExitedShips;

// FUN_06d00130 (size at DAT_06d8d8e8).
void ShipQueueDockExited(CSrvShip* exitedShip)
{
    g_DockExitedShips.push_back(exitedShip);
}

// FUN_06d00180: every matching node is removed -- the walk does not stop at
// the first match.
void ShipForgetDockExited(CSrvShip* exitedShip)
{
    std::list<CSrvShip*>::iterator it = g_DockExitedShips.begin();
    while (it != g_DockExitedShips.end()) {
        if (*it == exitedShip)
            it = g_DockExitedShips.erase(it);
        else
            ++it;
    }
}

// FUN_06d001d0 (cdecl), called only by ElapseTime: step the systems, pump the phantom
// events (FUN_06cffdc0), then controller event 0x25 for every dock-exited ship (DAT_06d8d8e4)
// and empty that list. The system id is read BEFORE get_id.
void Server_PhysicsUpdate(float dt) {
    Server_StepSystems(dt);

    Server_PumpPhantomEvents();

    for (std::list<CSrvShip*>::iterator it = g_DockExitedShips.begin(); it != g_DockExitedShips.end(); ++it) {
        CSrvShip* const exited = *it;
        unsigned int event[3];
        event[2] = exited->m_OwnerSystem->m_SystemInfo->m_NicknameID;
        event[0] = exited->GetID();
        event[1] = exited->m_DockedObjID;                           // +0x90, the dock object
        Server_ControllerDispatch(0, pub::Controller::Message::SHIP_LEFT_SYSTEM, event);
    }
    g_DockExitedShips.clear();
}

// FUN_06d00280 -- look up a system in SysMap by id.
CStarSystem* SysDB_LookupSystem(unsigned int systemID) {
    if ((systemID & 0x3fffffff) == 0) return nullptr;
    SysDB::SysMapType::iterator it = SysDB::g_SysMap.find(systemID);
    if (it != SysDB::g_SysMap.end()) return &it->second;
    return nullptr;
}

// ---------------------------------------------------------------------------
// The objects between systems and the object lookup by id. See server_gameobject.h.
// ---------------------------------------------------------------------------

// Retail's CRT init LAB_06d002e0 / atexit FUN_06d00320 pair is this global std::list's
// constructor and destructor.
std::list<InTransitObject> g_InTransitObjects;

// FUN_06d006c0's one-entry lookup cache -- see server_sysdb.h. LAB_06cfff90 / FUN_06cfffb0
// are the watcher's CRT constructor and atexit destructor.
BaseWatcher g_LookupCacheObject;           // DAT_06d8d8ec

// FUN_06d00380 (cdecl). The cache's system half is left alone.
bool Server_TakeInTransit(CSrvGameObject* obj, PhySys::CreateParms& outParms)
{
    std::list<InTransitObject>::iterator it = g_InTransitObjects.begin();
    while (it != g_InTransitObjects.end() && it->obj != obj)
        ++it;
    if (it == g_InTransitObjects.end())
        return false;

    outParms = it->parms;
    g_InTransitObjects.erase(it);

    // set(nullptr) is set_pointer(0): something is watched on this path.
    CWatchable const* const watched = g_LookupCacheObject.Target();
    if (watched != nullptr &&
        static_cast<CSrvGameObject const*>(static_cast<IObjRW const*>(watched)) == obj)
        g_LookupCacheObject.Set(nullptr);
    return true;
}

// FUN_06d00410 (cdecl); only caller pub::SpaceObj::Destroy. Controller message 0x39 with
// every field 0 but the id, then the scalar deleting destructor.
bool Server_DestroyInTransit(CSrvGameObject* obj)
{
    std::list<InTransitObject>::iterator it = g_InTransitObjects.begin();
    while (it != g_InTransitObjects.end() && it->obj != obj)
        ++it;
    if (it == g_InTransitObjects.end())
        return false;

    g_InTransitObjects.erase(it);

    CWatchable const* const watched = g_LookupCacheObject.Target();
    CSrvGameObject const* const cached = (watched != nullptr)
        ? static_cast<CSrvGameObject const*>(static_cast<IObjRW const*>(watched))
        : nullptr;
    if (cached == obj)
        g_LookupCacheObject.Set(nullptr);

    ObjectDestroyedEvent event;
    event.killerID = 0;
    event.systemID = 0;
    event.ownerPlayer = 0;
    event.kind = 0;
    event.position = {0.0f, 0.0f, 0.0f};
    event.objID = obj->GetID();
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DESTROYED, &event);

    delete obj;
    return true;
}

// FUN_06d00560 (cdecl); only caller the system-transfer path when the target system is null.
void Server_PushInTransit(CSrvGameObject* obj, PhySys::CreateParms const& parms)
{
    InTransitObject entry;
    entry.parms = parms;
    entry.obj = obj;
    g_InTransitObjects.push_back(entry);
}

// FUN_06d005d0 (cdecl). See server_sysdb.h. Forgets the lookup cache when it holds ObjId
// (the cached object's CSimple id read unguarded).
void Server_LookupCacheForget(unsigned int const& objID)
{
    CWatchable const* const watched = g_LookupCacheObject.Target();
    if (watched == nullptr)
        return;
    CSrvGameObject const* const obj =
        static_cast<CSrvGameObject const*>(static_cast<IObjRW const*>(watched));
    if (obj->Csimple()->m_ID != objID)
        return;
    g_LookupCacheObject.Set(nullptr);
    g_LookupCacheSystem = nullptr;
}

unsigned int g_LookupCacheHits = 0;        // DAT_06d8d930

unsigned int g_LookupCacheMisses = 0;      // DAT_06d8d934

// FUN_06d006c0 (cdecl). The cache first (CSimple id read with no null test), then the
// cached system, then the in-transit list (no break: the LAST match stays, with OutSys 0),
// then every other system in SysMap order. On a miss OutSys keeps what the cached-system
// step wrote. A hit refreshes the cache.
bool Server_FindObject(unsigned int const& id, CSrvGameObject*& outObj, CStarSystem*& outSys)
{
    outObj = nullptr;
    outSys = nullptr;

    CWatchable const* const watched = g_LookupCacheObject.Target();
    if (watched != nullptr)
    {
        CSrvGameObject* const cached =
            static_cast<CSrvGameObject*>(static_cast<IObjRW*>(const_cast<CWatchable*>(watched)));
        if (cached->Csimple()->m_ID == id)
        {
            ++g_LookupCacheHits;
            outObj = cached;
            outSys = g_LookupCacheSystem;
            return true;
        }
    }
    ++g_LookupCacheMisses;

    if (outObj == nullptr)
    {
        if (g_LookupCacheSystem != nullptr)
        {
            outObj = g_LookupCacheSystem->FindObject(id);
            outSys = g_LookupCacheSystem;
        }
        if (outObj == nullptr)
        {
            for (std::list<InTransitObject>::iterator it = g_InTransitObjects.begin();
                 it != g_InTransitObjects.end(); ++it)
            {
                if (it->obj->GetID() == id)
                {
                    outObj = it->obj;
                    outSys = nullptr;
                }
            }
            if (outObj == nullptr)
            {
                for (SysDB::SysMapType::iterator sysIt = SysDB::g_SysMap.begin();
                     sysIt != SysDB::g_SysMap.end(); ++sysIt)
                {
                    if (&sysIt->second == g_LookupCacheSystem)
                        continue;
                    outObj = sysIt->second.FindObject(id);
                    if (outObj != nullptr)
                    {
                        outSys = &sysIt->second;
                        break;
                    }
                }
                if (outObj == nullptr)
                    return false;
            }
        }
    }

    g_LookupCacheObject.Set(static_cast<CWatchable const*>(outObj));
    g_LookupCacheSystem = outSys;
    return true;
}

// FUN_06d00630 (cdecl). A destroyed object counts as missing; OutSys is left as written.
bool Server_FindLiveObject(unsigned int id, CSrvGameObject*& outObj, CStarSystem*& outSys)
{
    if (Server_FindObject(id, outObj, outSys) && !outObj->IsDestroyed())
        return true;
    outObj = nullptr;
    return false;
}

// Object lookup over Server_FindObject (FUN_06d006c0): its one-entry cache, the cached
// system's blocks, the in-transit list, then every system in SysDB::SysMap. An object is
// found only once it is in a StarSystem block. Returns the GameObject wrapper:
// pub::SpaceObj::GetCenterOfMass (.text:06cf9069) reads CBase::Object at +0x0c+4 of it.
CSrvGameObject* Server_LookupGameObject(unsigned int objID) {
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    Server_FindObject(objID, obj, sys);
    return obj;
}

// Retail FUN_06d00670, cdecl, Flid by value: look an object up by flid (Server_FindObject,
// FUN_06d006c0) and reject it when destroyed. Not related to the local player.
// The liveness test is slot +0x160 of the wrapper's own vtable (GameObject::is_destroyed,
// .text:06cee6d0 in all thirteen Server.dll vtables), not an IObjInspect slot (those end
// at +0x150). Retail does not test the CObject's class here; callers that need it apply
// the guard themselves. Declared in server_gameobject.h.
CSrvGameObject* Server_LookupLiveObject(unsigned int flid) {
    CSrvGameObject* obj = Server_LookupGameObject(flid);
    if (obj == nullptr) return nullptr;
    if (obj->IsDestroyed()) return nullptr;
    return obj;
}

// Server_GetLaunchPosition -- retail FUN_06d00830 (cdecl).
// - Leaving a base: the first dockable solar of that base. A docking ring (type 0x20) is
//   kind 1; otherwise controller event 0x32 asks for a free terminal through the
//   g_ReportedFreeTerminal mailbox (-1 read back as 0). No ring at all FDUMPs and places
//   the ship 2.2 radii out from the base, facing away from the origin.
// - Otherwise the m_StartingRing solar, kind from its type bit 0x20; or, with no ring, the
//   slot's initial position and orientation.
// No object or system pointer is tested where retail does not test it.
void Server_GetLaunchPosition(unsigned int playerID, unsigned int* outObjID, int* outKind,
                              Vector* outPos, Quaternion* outOrient)
{
    *outObjID = 0;
    *outKind = -1;

    if ((g_Players[playerID].m_ExitedBaseID & 0x3fffffff) != 0)
    {
        std::list<CSrvGameObject*> rings;
        CStarSystem* const system = SysDB_LookupSystem(g_Players[playerID].m_SystemID);
        system->CollectDockableSolars(rings, g_Players[playerID].m_ExitedBaseID);

        if (rings.size() == 0)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: No docking rings for base %X",
                  "E:\\FL\\Scratch\\Source\\Server\\space\\ServerSpace.cpp", 0x1a3,
                  g_Players[playerID].m_ExitedBaseID);

            CSrvGameObject* const base = system->FindObject(g_Players[playerID].m_ExitedBaseID);
            CObject* const baseRaw = (base != nullptr) ? base->m_Object : nullptr;
            CSimple* const baseSimple = ObjectCast<CSimple>(baseRaw, CObject::CLASS_SIMPLE);
            Vector const& basePos = baseSimple->m_WorldPosition;

            // x87: each component stored as a float.
            Vector dir;
            dir.x = -basePos.x;
            dir.y = -basePos.y;
            dir.z = -basePos.z;
            double const len = std::sqrt((double)dir.x * dir.x +
                                         (double)dir.y * dir.y +
                                         (double)dir.z * dir.z);
            double const inv = 1.0 / len;
            dir.x = (float)(dir.x * inv);
            dir.y = (float)(dir.y * inv);
            dir.z = (float)(dir.z * inv);

            Vector center;
            float const radius = baseSimple->GetPhysicalRadiusR(center);

            // Two FUN_06cf4a10 scalings, each stored as a float.
            Vector scaled;
            scaled.x = (float)((double)radius * dir.x);
            scaled.y = (float)((double)radius * dir.y);
            scaled.z = (float)((double)radius * dir.z);
            Vector off;
            off.x = (float)((double)2.2f * scaled.x);
            off.y = (float)((double)2.2f * scaled.y);
            off.z = (float)((double)2.2f * scaled.z);

            outPos->x = (float)((double)basePos.x + off.x);
            outPos->y = (float)((double)basePos.y + off.y);
            outPos->z = (float)((double)basePos.z + off.z);

            Matrix const look = LookMatrix(dir);
            Quaternion orient;
            Server_MathEngine()->MatrixToQuaternion(orient, look);
            *outOrient = orient;
        }
        else
        {
            CSrvGameObject* const ring = rings.front();
            *outObjID = ring->GetID();
            if ((ring->GetTypeBits() & OBJ_DOCKING_RING) != 0)
            {
                *outKind = 1;
            }
            else
            {
                g_ReportedFreeTerminal = -1;
                unsigned int msg[2];
                msg[1] = *outObjID;
                msg[0] = playerID;
                Server_ControllerDispatch(0, pub::Controller::Message::FREE_TERMINAL_REQUEST, msg);
                int const reported = g_ReportedFreeTerminal;
                *outKind = (reported == -1) ? 0 : reported;
            }

            CObject* const ringRaw = ring->m_Object;
            CEqObj* const ringEq = ObjectCast<CEqObj>(ringRaw, CObject::CLASS_EQ_OBJ);
            Matrix launchOrient;
            ringEq->LaunchPos(*outPos, launchOrient, *outKind);

            Quaternion orient;
            Server_MathEngine()->MatrixToQuaternion(orient, launchOrient);
            *outOrient = orient;
        }

        g_Players[playerID].m_ExitedBaseID = 0;
        return;                                  // the list's erase + head free (~list)
    }

    // +0x414 is an ID_String in retail (ID_String::IsEmpty is called on it); the
    // port's PlayerData declares it as its one dword.
    if (!reinterpret_cast<IDString const&>(g_Players[playerID].m_StartingRing).IsEmpty())
    {
        CStarSystem* const system = SysDB_LookupSystem(g_Players[playerID].m_SystemID);
        CSrvGameObject* const found = system->FindSolar(&g_Players[playerID].m_StartingRing);
        CObject* const foundRaw = (found != nullptr) ? found->m_Object : nullptr;
        CSolar* const solar = ObjectCast<CSolar>(foundRaw, CObject::CLASS_SOLAR);
        *outObjID = solar->m_ID;
        int const kind = (int)(
            (reinterpret_cast<unsigned char const*>(&solar->m_TypeBits)[0] >> 5) & 1);
        *outKind = kind;
        Matrix launchOrient;
        solar->LaunchPos(*outPos, launchOrient, kind);

        Quaternion orient;
        Server_MathEngine()->MatrixToQuaternion(orient, launchOrient);
        *outOrient = orient;
        return;
    }

    PlayerData& slot = g_Players[playerID];
    *outPos = slot.m_InitialPos;
    Quaternion orient;
    Server_MathEngine()->MatrixToQuaternion(
        orient, slot.m_InitialOrnt);
    *outOrient = orient;
}
