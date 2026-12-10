// Server-wide object lookup and transit: Server_FindObject and Server_FindLiveObject with their
// lookup cache, the table of objects in transit between systems, the queue of ships that have
// exited a dock, and the teardown steps that PlayerDB::Cleanup and Logout share.
//
// Retail: Server.dll, Server\space\ServerSpace.cpp.

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Common/PhySys.h"
#include "Common/FLIDMaker.h"
#include "Server/PlayerData.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "X86Math/X86Math.h"
#include "Common/Universe.h"
#include "Server/StarSystem.h"
#include "SrvGameObject.h"
#include "Server/CreateInfo.h"
#include "RPC/IClient.h"
#include "../ServerInternal.h"
#include <windows.h>
#include <cmath>
#include <list>
#include "Server/IServerImpl.h"
#include "Server/Controller.h"
#include "../ServerFuse.h"
#include "Common/Solar.h"
#include <cstdio>

// Variables local to this file.
namespace
{
    // The source file name this file's FDUMP lines carry.
    char const* const SERVER_SPACE_SOURCE = "E:\\FL\\Scratch\\Source\\Server\\space\\ServerSpace.cpp";
} // namespace

// Called only from IServerImpl::Startup. maxPlayers is not read.
// Retail: 0x06cfffd0
void Server_PlayerSubsystemInit(unsigned int maxPlayers, unsigned int allowPvp) {
    (void)maxPlayers;
    g_AllowPvp = (unsigned char)allowPvp;
    SysDB_Initialize();
    ServerFuseDB::LoadAll();
}

CStarSystem* g_LookupCacheSystem = nullptr;

// Called only by IServerImpl::Shutdown. Only the system half of the
// lookup cache is cleared; the watcher half is left as it is.
// Retail: 0x06cffff0
void Server_CleanupPhysics() {
    ServerFuseDB::Clear();
    SysDB_Shutdown();
    g_LookupCacheSystem = nullptr;
}

// The first of the two teardown steps PlayerDB::Cleanup and PlayerDB::Logout share: leaving
// the system (the second leaves the base).
//
// CStarSystem::RemovePlayer, flush the pending visits, SYSTEM_EXIT when the player's
// SystemID was set, and in single player the last player out unloads the system
// (SYSTEM_UNLOADED, CStarSystem::Unload).
//
// THE MISS ARM: on a g_SysMap miss the original runs this body on the head node's value
// slot, which the map's constructor never constructs, so it reads stale heap bytes
// (player-list head, system pointer, loaded byte) and normally faults. A miss needs a
// system id with no g_SysMap entry: the player's SystemID can come from IBase::SystemID, a
// bare CreateID of the base's `system` key that Common never checks against the system
// list. MSVC's std::map head is equally unconstructed (_Buyheadnode), so here that storage
// is addressed through the iterator's node pointer (MSVC-STL specific: _Ptr, _Myval) and
// the same body runs on it.
// Retail: 0x06d00010
void PlayerDB_LeaveSystem(PlayerData& slot, unsigned int sessionID) {
    unsigned int const systemID = slot.SystemID;
    if ((systemID & FLIDMaker::ID_VALUE_MASK) == 0) {
        return;
    }

    // A key above the id is a miss too.
    SysDB::SysMapType::iterator it = SysDB::g_SysMap.lower_bound(systemID);
    if (it == SysDB::g_SysMap.end() || systemID < it->first) {
        it = SysDB::g_SysMap.end();
    }
    // KNOWN CRASH (kept on purpose, as in the original): on a miss system is the
    // unconstructed storage of g_SysMap's head node -- the player's system id has no
    // g_SysMap entry; check universe.ini. See THE MISS ARM above.
    CStarSystem& system = it._Ptr->_Myval.second; // KNOWN CRASH on g_SysMap miss, see above

    system.RemovePlayer(sessionID);

    slot.FlushPendingVisits();

    if (slot.SystemID != 0) {
        slot.SystemID = 0;
        pub::Controller::SystemExitMessage payload;
        // KNOWN CRASH site on g_SysMap miss (garbage m_SystemInfo) -- see system above.
        payload.SystemID = system.GetSystemInfo()->NicknameID;
        payload.ToSystemID = 0;
        payload.PlayerID = sessionID;
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
    }

    // Single player: the last player out turns the system off.
    if (!SinglePlayer() || system.Loaded == 0)
        return;
    system.Loaded = 0;
    // KNOWN CRASH site on g_SysMap miss (garbage m_SystemInfo) -- see system above.
    unsigned int systemNickname = system.GetSystemInfo()->NicknameID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_UNLOADED, &systemNickname);
    system.Unload();
}

// ---------------------------------------------------------------------------
// The dock-exited ship list (SrvGameObject.h).
// ---------------------------------------------------------------------------
std::list<CSrvShip*> g_DockExitedShips;

// Retail: 0x06d00130
void ShipQueueDockExited(CSrvShip* exitedShip)
{
    g_DockExitedShips.push_back(exitedShip);
}

// Every matching node is removed -- the walk does not stop at
// the first match.
// Retail: 0x06d00180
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

// Called only by ElapseTime: step the systems, pump the phantom events, then
// SHIP_LEFT_SYSTEM for every dock-exited ship, and empty that list. The system id is read
// before GetID.
// Retail: 0x06d001d0
void Server_PhysicsUpdate(float dt) {
    Server_StepSystems(dt);

    Server_PumpPhantomEvents();

    for (std::list<CSrvShip*>::iterator it = g_DockExitedShips.begin(); it != g_DockExitedShips.end(); ++it) {
        CSrvShip* const exited = *it;
        pub::Controller::ShipLeftSystemMessage event;
        event.SystemID = exited->GetOwnerSystem()->GetSystemInfo()->NicknameID;
        event.ShipID = exited->GetID();
        event.GateID = exited->DockedObjID;                       // the dock object
        Server_ControllerDispatch(0, pub::Controller::Message::SHIP_LEFT_SYSTEM, &event);
    }
    g_DockExitedShips.clear();
}

// Look up a system in g_SysMap by id.
// Retail: 0x06d00280
CStarSystem* SysDB_LookupSystem(unsigned int systemID) {
    if ((systemID & FLIDMaker::ID_VALUE_MASK) == 0) return nullptr;
    SysDB::SysMapType::iterator it = SysDB::g_SysMap.find(systemID);
    if (it != SysDB::g_SysMap.end()) return &it->second;
    return nullptr;
}

// ---------------------------------------------------------------------------
// The objects between systems and the object lookup by id. See SrvGameObject.h.
// ---------------------------------------------------------------------------

std::list<InTransitObject> g_InTransitObjects;

// Server_FindObject's one-entry lookup cache -- see StarSystem.h.
BaseWatcher g_LookupCacheObject;

// The cache's system half is left alone.
// Retail: 0x06d00380
bool Server_TakeInTransit(CSrvGameObject* obj, PhySys::CreateParms& outParms)
{
    std::list<InTransitObject>::iterator it = g_InTransitObjects.begin();
    while (it != g_InTransitObjects.end() && it->Obj != obj)
        ++it;
    if (it == g_InTransitObjects.end())
        return false;

    outParms = it->Parms;
    g_InTransitObjects.erase(it);

    // Set(nullptr) is SetPointer(0): something is watched on this path.
    CWatchable const* const watched = g_LookupCacheObject.Target();
    if (watched != nullptr &&
        static_cast<CSrvGameObject const*>(static_cast<IObjRW const*>(watched)) == obj)
        g_LookupCacheObject.Set(nullptr);
    return true;
}

// Only caller pub::SpaceObj::Destroy. OBJECT_DESTROYED with every field 0 but the id,
// then the object is deleted.
// Retail: 0x06d00410
bool Server_DestroyInTransit(CSrvGameObject* obj)
{
    std::list<InTransitObject>::iterator it = g_InTransitObjects.begin();
    while (it != g_InTransitObjects.end() && it->Obj != obj)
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

    ObjectDestroyedMessage event;
    event.KillerID = 0;
    event.SystemID = 0;
    event.OwnerPlayer = 0;
    event.Kind = 0;
    event.Position = {0.0f, 0.0f, 0.0f};
    event.ObjID = obj->GetID();
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DESTROYED, &event);

    delete obj;
    return true;
}

// Only caller the system-transfer path when the target system is null.
// Retail: 0x06d00560
void Server_PushInTransit(CSrvGameObject* obj, PhySys::CreateParms const& parms)
{
    InTransitObject entry;
    entry.Parms = parms;
    entry.Obj = obj;
    g_InTransitObjects.push_back(entry);
}

// See StarSystem.h. Forgets the lookup cache when it holds objID
// (the cached object's CSimple id read unguarded).
// Retail: 0x06d005d0
void Server_LookupCacheForget(unsigned int const& objID)
{
    CWatchable const* const watched = g_LookupCacheObject.Target();
    if (watched == nullptr)
        return;
    CSrvGameObject const* const obj =
        static_cast<CSrvGameObject const*>(static_cast<IObjRW const*>(watched));
    if (obj->Csimple()->GetID() != objID)
        return;
    g_LookupCacheObject.Set(nullptr);
    g_LookupCacheSystem = nullptr;
}

unsigned int g_LookupCacheHits = 0;

unsigned int g_LookupCacheMisses = 0;

// The cache first (CSimple id read with no null test), then the
// cached system, then the in-transit list (no break: the LAST match stays, with outSys 0),
// then every other system in g_SysMap order. On a miss outSys keeps what the cached-system
// step wrote. A hit refreshes the cache.
// Retail: 0x06d006c0
bool Server_FindObject(unsigned int const& id, CSrvGameObject*& outObj, CStarSystem*& outSys)
{
    outObj = nullptr;
    outSys = nullptr;

    CWatchable const* const watched = g_LookupCacheObject.Target();
    if (watched != nullptr)
    {
        CSrvGameObject* const cached =
            static_cast<CSrvGameObject*>(static_cast<IObjRW*>(const_cast<CWatchable*>(watched)));
        if (cached->Csimple()->GetID() == id)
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
                if (it->Obj->GetID() == id)
                {
                    outObj = it->Obj;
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

// A destroyed object counts as missing; outSys is left as written.
// Retail: 0x06d00630
bool Server_FindLiveObject(unsigned int id, CSrvGameObject*& outObj, CStarSystem*& outSys)
{
    if (Server_FindObject(id, outObj, outSys) && !outObj->IsDestroyed())
        return true;
    outObj = nullptr;
    return false;
}

// Object lookup over Server_FindObject: its one-entry cache, the cached system's blocks,
// the in-transit list, then every system in SysDB::g_SysMap. An object is found only once
// it is in a CStarSystem block. Returns the CSrvGameObject wrapper.
CSrvGameObject* Server_LookupGameObject(unsigned int objID) {
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    Server_FindObject(objID, obj, sys);
    return obj;
}

// Look an object up by flid through Server_FindObject and reject it when destroyed
// (CSrvGameObject::IsDestroyed). Not related to the local player. The CObject's class is
// not tested here; callers that need it apply the guard themselves. Declared in
// SrvGameObject.h.
// Retail: 0x06d00670
CSrvGameObject* Server_LookupLiveObject(unsigned int flid) {
    CSrvGameObject* obj = Server_LookupGameObject(flid);
    if (obj == nullptr) return nullptr;
    if (obj->IsDestroyed()) return nullptr;
    return obj;
}

// The launch point of a player's ship.
// - Leaving a base: the first dockable solar of that base. A docking ring
//   (OBJ_DOCKING_RING) is kind 1; otherwise FREE_TERMINAL_REQUEST asks for a free terminal
//   through the g_ReportedFreeTerminal mailbox (-1 read back as 0). No ring at all FDUMPs
//   and places the ship 2.2 radii out from the base, facing away from the origin; a base
//   with no object in the system launches at the origin.
// - Otherwise the StartingRing solar, kind from its docking-ring type bit; or, with no
//   ring, the slot's initial position and orientation, which a StartingRing that names no
//   solar also gets.
// The system is not null-tested; PlayerLaunch, the only caller, tests it first.
// Retail: 0x06d00830
void Server_GetLaunchPosition(unsigned int playerID, unsigned int* outObjID, int* outKind,
                              Vector* outPos, Quaternion* outOrient)
{
    *outObjID = 0;
    *outKind = -1;

    if ((g_Players[playerID].ExitedBaseID & FLIDMaker::ID_VALUE_MASK) != 0)
    {
        std::list<CSrvGameObject*> rings;
        CStarSystem* const system = SysDB_LookupSystem(g_Players[playerID].SystemID);
        system->CollectDockableSolars(rings, g_Players[playerID].ExitedBaseID);

        if (rings.size() == 0)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: No docking rings for base %X",
                  SERVER_SPACE_SOURCE, 0x1a3,
                  g_Players[playerID].ExitedBaseID);

            CSrvGameObject* const base = system->FindObject(g_Players[playerID].ExitedBaseID);
            CObject* const baseRaw = (base != nullptr) ? base->GetCObject() : nullptr;
            CSimple* const baseSimple = ObjectCast<CSimple>(baseRaw, CObject::CLASS_SIMPLE);

            // A base with no object in its system gives no launch point: the ship starts at
            // the system's origin with the identity orientation.
            if (baseSimple == nullptr)
            {
                unsigned int const baseID = g_Players[playerID].ExitedBaseID;
                Universe::IBase const* const baseInfo = Universe::GetBase(baseID);
                char baseIDText[16];
                sprintf_s(baseIDText, "0x%08x", baseID);
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: Base %s has no object in its system to launch from; "
                      "the ship launches at the system's origin\n",
                      SERVER_SPACE_SOURCE, __LINE__,
                      (baseInfo != nullptr) ? baseInfo->GetNickname() : baseIDText);
                *outPos = {0.0f, 0.0f, 0.0f};
                Matrix const identity(1.0f, 0.0f, 0.0f,
                                      0.0f, 1.0f, 0.0f,
                                      0.0f, 0.0f, 1.0f);
                Quaternion orient;
                Server_MathEngine()->MatrixToQuaternion(orient, identity);
                *outOrient = orient;
                g_Players[playerID].ExitedBaseID = 0;
                return;
            }
            Vector const& basePos = baseSimple->GetPosition();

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

            // Two scalings, each rounded to float.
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
                pub::Controller::FreeTerminalRequestMessage msg;
                msg.DockTargetID = *outObjID;
                msg.PlayerID = playerID;
                Server_ControllerDispatch(0, pub::Controller::Message::FREE_TERMINAL_REQUEST, &msg);
                int const reported = g_ReportedFreeTerminal;
                *outKind = (reported == -1) ? 0 : reported;
            }

            CObject* const ringRaw = ring->GetCObject();
            CEqObj* const ringEq = ObjectCast<CEqObj>(ringRaw, CObject::CLASS_EQ_OBJ);
            Matrix launchOrient;
            ringEq->LaunchPos(*outPos, launchOrient, *outKind);

            Quaternion orient;
            Server_MathEngine()->MatrixToQuaternion(orient, launchOrient);
            *outOrient = orient;
        }

        g_Players[playerID].ExitedBaseID = 0;
        return;
    }

    IDString const& startingRing = g_Players[playerID].StartingRing;
    if (!startingRing.IsEmpty())
    {
        CStarSystem* const system = SysDB_LookupSystem(g_Players[playerID].SystemID);
        CSrvGameObject* const found = system->FindSolar(&startingRing.ID);
        CObject* const foundRaw = (found != nullptr) ? found->GetCObject() : nullptr;
        CSolar* const solar = ObjectCast<CSolar>(foundRaw, CObject::CLASS_SOLAR);
        // A starting ring that is no solar of the system is passed over: the ship launches at
        // the slot's initial position.
        if (solar != nullptr)
        {
            *outObjID = solar->GetID();
            int const kind = (int)(
                ((unsigned char)solar->GetType() >> 5) & 1);
            *outKind = kind;
            Matrix launchOrient;
            solar->LaunchPos(*outPos, launchOrient, kind);

            Quaternion orient;
            Server_MathEngine()->MatrixToQuaternion(orient, launchOrient);
            *outOrient = orient;
            return;
        }
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: The starting_ring %s of player %u is no solar in system "
              "0x%08x; the ship launches at the saved position\n",
              SERVER_SPACE_SOURCE, __LINE__, startingRing.GetString(), playerID,
              g_Players[playerID].SystemID);
    }

    PlayerData& slot = g_Players[playerID];
    *outPos = slot.GetInitialPos();
    Quaternion orient;
    Server_MathEngine()->MatrixToQuaternion(
        orient, slot.GetInitialOrnt());
    *outOrient = orient;
}
