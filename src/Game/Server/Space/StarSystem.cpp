// StarSystem, the server's runtime star system: construction and loading, adding and removing
// players, the per-frame update, object lookups, unloading, and the SysDB table and stepping.
// Object creation, destruction and collisions are in StarSystemObjects.cpp; docking, client
// notifications and cargo are in StarSystemEvents.cpp.
//
// Retail: Server.dll, Server\space\StarSys.cpp, class StarSystem.

#include "Server/Pub.h"
#include "Common/Geometry.h"
#include "Common/Hierarchy.h"
#include "Server/PlayerDB.h"
#include "Common/PhySys.h"
#include "IVP/ivp_real_object.h"
#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "Common/AsteroidSystem.h"
#include "Common/FLIDMaker.h"
#include "Server/PlayerData.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Common/Reputation.h"
#include "Server/StarSystem.h"
#include "SrvGameObject.h"
#include "Common/IObjDB.h"
#include "DALib/DALib.h"
#include "Server/CreateInfo.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "../ServerInternal.h"
#include <windows.h>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <vector>
#include <list>
#include <map>
#include <set>
#include <algorithm>
#include "Server/IServerImpl.h"
#include "Server/Controller.h"
#include "Common/AnimDB.h"
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "Common/Solar.h"

// Helpers local to this file.
namespace
{
    // The source file name this file's FDUMP lines carry.
    char const* const STAR_SYSTEM_SOURCE = "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp";

    // The multiplayer collision filter CStarSystem::Init installs into
    // PhySys::g_CollisionFilter. Collides when either side's client object is a munition (beam
    // or guided: CLASS_MUNITION). GetRoot is called on both and the results are dropped, as in
    // the original.
    // Retail: 0x06d06c30
    IVP_BOOL __cdecl StarSystem_MPCollisionFilter(IVP_Real_Object* a, IVP_Real_Object* b)
    {
        if (SinglePlayer())
            return IVP_TRUE;
        if (a == nullptr)
            return IVP_TRUE;
        if (b == nullptr)
            return IVP_TRUE;

        CObject* clientA = static_cast<CObject*>(a->client_data);
        if (clientA == nullptr && a->controller_phantom != nullptr)
            return IVP_TRUE;
        if (b->client_data == nullptr && b->controller_phantom != nullptr)
            return IVP_TRUE;

        if (clientA != nullptr)
            GetRoot(clientA);
        CObject* clientB = static_cast<CObject*>(b->client_data);
        if (clientB != nullptr)
            GetRoot(clientB);

        if (clientA != nullptr && !IsObjectClass(clientA, CObject::CLASS_MUNITION))
            clientA = nullptr;
        if (clientB != nullptr && !IsObjectClass(clientB, CObject::CLASS_MUNITION))
            clientB = nullptr;

        if (clientA != nullptr || clientB != nullptr)
            return IVP_TRUE;
        return IVP_FALSE;
    }
} // namespace

// ===========================================================================
// StarSystem's constructors, destructor and SysDB init.
// ===========================================================================

// The ten CObjectLists get m_UseHeap = 1. The system info is set on the map's copy by Init.
// Retail: 0x06d06ce0
CStarSystem::CStarSystem()
    : m_SystemInfo(nullptr),
      m_Spatial(nullptr),
      Loaded(0)
{
}

// Retail: 0x06ce10f0
Universe::ISystem* __thiscall CStarSystem::GetZoneDB()
{
    return m_SystemInfo;
}

// The mask is ignored.
// Retail: 0x06d06e90
ISpatialPartition* __thiscall CStarSystem::GetBucket(unsigned typeMask)
{
    (void)typeMask;
    return m_Spatial;
}

// Retail: 0x06d06ea0
void CStarSystem::Init(unsigned int systemID)
{
    m_SystemInfo = const_cast<Universe::ISystem*>(Universe::GetSystem(systemID));
    if (!SinglePlayer()) {
        PhySys::g_CollisionFilter = &StarSystem_MPCollisionFilter;
    }
}

// See StarSystem.h.
// Retail: 0x06d06ed0
void CStarSystem::Load()
{
    // Tests for 1, not non-zero (AddPlayer's guard is the one that tests for zero).
    if (Loaded == 1)
        return;

    // The system's nickname id; no null test on m_SystemInfo.
    unsigned int const systemID = m_SystemInfo->NicknameID;

    PhySys::Startup(systemID);

    // Single player wraps the solars the client already built and mirrors its asteroid
    // fields.
    if (SinglePlayer()) {
        LoadSolars();
        SrvAsteroid::SrvAsteroid_MapSystem(systemID);
    } else {
        char systemINIPath[260];
        Universe::GetFilename(systemINIPath, m_SystemInfo->File.Value);

        // Both results dropped.
        CmnAsteroid::Load(systemID);
        SrvAsteroid::SrvAsteroid_LoadSystem(systemID, systemINIPath);

        // Every [Object] section goes to LoadObject, its result dropped.
        INIReader reader;
        if (reader.Open(systemINIPath, false)) {
            while (reader.ReadHeader()) {
                if (reader.IsHeader("Object"))
                    LoadObject(reader);
            }
        }
    }

    // The BSP spatial partition over the solars. The array is sized by CountType (which
    // filters) but filled for EVERY node of the list (which does not).
    int const solarCount = (int)m_Solars.CountType(0xffffffff);
    m_Spatial = NewSpatial("BSP");
    if (m_Spatial != nullptr) {
        SpatialEntry* const entries = static_cast<SpatialEntry*>(
            ::operator new((size_t)solarCount * sizeof(SpatialEntry)));
        SpatialEntry* out = entries;
        SystemListNode* node = nullptr;
        for (;;) {
            node = (node == nullptr) ? m_Solars.m_Head : node->Next;
            if (node == nullptr)
                break;
            CSrvGameObject* const obj = node->Data;
            out->Object = static_cast<IObjRW*>(obj);
            out->Position = obj->GetPosition();
            out->Radius = obj->Cobject()->GetRadius();
            ++out;
        }
        m_Spatial->AddArray(entries, (unsigned)solarCount);
        ::operator delete(entries);
    }

    Loaded = 1;

    // "This system is now loaded"; retail re-reads the same id off m_SystemInfo.
    unsigned int eventData = systemID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_LOADED, &eventData);
}

// See StarSystem.h.
// Retail: 0x06d07130
void CStarSystem::Shutdown()
{
    if (Loaded == 0)
        return;

    // Cleared before the event goes out.
    Loaded = 0;

    // No null test on m_SystemInfo.
    unsigned int systemID = m_SystemInfo->NicknameID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_UNLOADED, &systemID);

    Unload();
}

// See StarSystem.h.
// Retail: 0x06d07170
void CStarSystem::LoadSolars()
{
    int count = 0;
    CObject* obj = CObject::FindFirst(CObject::CLASS_SOLAR);
    if (obj != nullptr)
    {
        do
        {
            // The walk's own reference; AttachExisting takes the wrapper's.
            obj->AddRef();
            ::CSrvSolar* const wrapper = new ::CSrvSolar();

            CObject* const attached = IsObjectClass(obj, CObject::CLASS_SOLAR) ? obj : nullptr;
            wrapper->AttachExisting(attached);

            wrapper->EnterSystem(this, nullptr);
            wrapper->CheckFuses();
            obj->Release();

            m_Solars.Append(wrapper);
            ++count;

            obj = CObject::FindNext();
        } while (obj != nullptr);

        if (count != 0)
            return;
    }

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
          STAR_SYSTEM_SOURCE, 0x129,
          "failed to find any solar objects\n");
}

// ===========================================================================
// CStarSystem::Unload: single player only, after the SYSTEM_UNLOADED event, when the last
// player leaves a system. See the declaration for the order.
// ===========================================================================

// Helpers local to this file.
namespace
{
    // The per-object disposal: a delete through the wrapper's CBase sub-object, which
    // destroys and frees the whole wrapper. The callers skip null Data.
    void StarSystem_DeleteObject(CSrvGameObject* obj)
    {
        delete static_cast<CBase*>(obj);
    }
} // namespace

// See StarSystem.h.
// Retail: 0x06d07e20
void CStarSystem::AddPlayer(unsigned int sessionID)
{
    // Tests for zero here, while Load()'s own guard compares against 1.
    if (Loaded == 0)
        Load();

    // The id is tested with ID_VALUE_MASK, not against zero: an id with only the top two bits set
    // is rejected too.
    if ((sessionID & FLIDMaker::ID_VALUE_MASK) == 0)
        return;

    // The CObserver is built on the stack, copied to the back of the list and the temporary
    // destroyed at the end of this block.
    {
        CObserver temp(sessionID);
        m_Players.push_back(temp);
    }

    // The live element, kept for every pass below.
    CObserver* const view = &m_Players.back();

    // The multiplayer-only head is SKIPPED in single player.
    bool const single = SinglePlayer();

    if (!single)
        SyncSolarsToPlayer(sessionID);

    SyncShipsToPlayer(view, sessionID, single);

    SyncLootToPlayer(view, sessionID, single);
}

// AddPlayer's multiplayer solar pass: SendSystemID, then per solar its create or damage
// list, reputation, gun targets and activation states.
void CStarSystem::SyncSolarsToPlayer(unsigned int sessionID)
{
    // m_SystemInfo is read unguarded.
    g_Players.SendSystemID(sessionID, m_SystemInfo->NicknameID);

    // Unchecked raw slot; read back only by the AttitudeTowards call below.
    int const playerRep = g_Players[sessionID].RepVibe;

    // The walk is skipped when CountType finds nothing.
    SystemListNode* const solarHead = m_Solars.m_Head;
    if (m_Solars.CountType(0xffffffff) != 0) {
        for (SystemListNode* solarNode = solarHead; solarNode != nullptr;
             solarNode = solarNode->Next) {
            // node->Data dereferenced unguarded.
            CSrvGameObject* const obj = solarNode->Data;

            CObject* raw = const_cast<CObject*>(obj->Cobject());
            CSolar* solar = ObjectCast<CSolar>(raw, CObject::CLASS_SOLAR);

            if (solar != nullptr && solar->IsDynamic()) {
                // A DYNAMIC solar gets CREATESOLAR and skips the damage list.
                CSolarCreateInfo info;
                CSolarCreateInfoFill(&info, solar);
                info.MarkedBy = obj->IsMarkedBy(sessionID) ? 1u : 0u;
                g_ClientInterface->SendServerCreateSolar(sessionID, info);
            } else {
                // Everything else, a static solar included: its damage list, sent
                // only when non-empty.
                DamageList damage;
                damage.SetDestroyed(false);
                // The same cause the observer writes.
                damage.SetCause(DamageCause::INITIAL_SYNC);
                damage.SetInflictorID(0);
                damage.SetInflictorOwnerPlayer(0);
                obj->GetDamageList(damage, 1.0f);
                if (!damage.Entries.empty()) {
                    g_ClientInterface->SendServerDamageObject(sessionID, obj->GetID(), damage);
                }
            }

            // The rest only for a solar, dynamic or not.
            if (solar == nullptr)
                continue;

            // SETREPUTATION for the solar's vibe. One field the original leaves as stack
            // residue is zeroed here.
            ServerSetReputationInfo rep;
            rep.Rank = 0;
            rep.Relations = nullptr;
            rep.RelationCount = 0;
            rep.DisplayName[0] = L'\0';
            rep.VibeHandle = (int)solar->GetVibe();
            ::Reputation::Vibe::AttitudeTowards(rep.VibeHandle, playerRep,
                                                rep.Attitude);
            ::Reputation::Vibe::GetAffiliation(rep.VibeHandle, rep.Affiliation,
                                               false);
            g_ClientInterface->SendServerSetReputation(sessionID, rep);

            // Each functioning gun's target. No CEGun::cast: the traverser's mask
            // already selects guns.
            EquipTraverser walk(EQUIP_TYPE_GUN);
            for (CEquip* equip = solar->GetEquipManager().Traverse(walk);
                 equip != nullptr;
                 equip = solar->GetEquipManager().Traverse(walk)) {
                if (!equip->IsFunctioning())
                    continue;
                CSimple* target = nullptr;
                unsigned short targetSub = SUBOBJ_ID_NONE;
                static_cast<CEGun*>(equip)->GetTarget(target, targetSub);
                if (target == nullptr)
                    continue;
                // Retail never writes the two pad words.
                SetTargetInfo msg;
                msg.ObjectID = solar->GetID();
                msg.SubObjID = equip->GetID();
                msg.Pad_0x06 = 0;
                msg.TargetObjectID = target->GetID();
                msg.TargetSubObjID = targetSub;
                msg.Pad_0x0e = 0;
                g_ClientInterface->SendCommonSetTarget(sessionID, msg);
            }

            // One ACTIVATEOBJECT per active entry.
            std::vector<bool> states;
            if (!solar->GetActivateState(states))
                continue;
            for (unsigned int index = 0;
                 index < (unsigned int)states.size(); ++index) {
                if (!states[index])
                    continue;
                PayloadServerActivateObject activate;
                activate.ObjectID = solar->GetID();
                activate.Activate = 1;
                activate.Pad_0x05[0] = 0;
                activate.Pad_0x05[1] = 0;
                activate.Pad_0x05[2] = 0;
                activate.ActivateParam = index;
                g_ClientInterface->SendServerActivateObject(sessionID, activate);
            }
        }
    }
}

// Ships: single player sends CREATESHIP at once; multiplayer only tracks the live ones.
void CStarSystem::SyncShipsToPlayer(CObserver* view, unsigned int sessionID, bool single)
{
    SystemListNode* node2 = m_Ships.m_Head;
    while (node2 != nullptr) {
        SystemListNode* const next = node2->Next;
        CSrvGameObject* const obj = node2->Data;
        if (single) {
            CObject* const raw = obj->Cobj();
            CShip* const ship = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
            if (ship != nullptr) {
                CShipCreateInfo info;
                CShipCreateInfoFill(&info, ship);
                info.MarkedBy =
                    obj->IsMarkedBy(sessionID) ? 1u : 0u;
                view->CreateShipForPlayer(&info, obj);
            }
        } else if (!obj->IsDestroyed()) {
            view->AddTrackedObject(obj);
        }
        node2 = next;
    }
}

// Loot, counted the same way; both branches return at once on a zero count.
void CStarSystem::SyncLootToPlayer(CObserver* view, unsigned int sessionID, bool single)
{
    SystemListNode* const lootHead = m_Loot.m_Head;
    unsigned int const lootCount = m_Loot.CountType(0xffffffff);
    if (lootCount == 0)
        return;

    if (single) {
        // Single player: one CREATELOOT for all of it. OwnerID stays 0 here (the
        // observer's per-object path is the one that copies the loot's owner).
        std::vector<CSrvGameObject*> lootObjs;
        lootObjs.reserve(lootCount);
        ServerLootDesc* const descs = static_cast<ServerLootDesc*>(
            ::operator new(sizeof(ServerLootDesc) * lootCount));
        if (descs == nullptr)
            return;
        unsigned int filled = 0;
        for (SystemListNode* lootNode = lootHead; lootNode != nullptr;
             lootNode = lootNode->Next) {
            if (filled >= lootCount)
                break;
            CSrvGameObject* const obj = lootNode->Data;
            CObject* const raw = obj->Cobj();
            CLoot* const loot = ObjectCast<CLoot>(raw, CObject::CLASS_LOOT);
            ServerLootDesc* const desc = &descs[filled];
            std::memset(desc, 0, sizeof(*desc));
            desc->Field_0x44 = 1;
            ServerLootDescFill(desc, loot);
            desc->MarkedBy = obj->IsMarkedBy(sessionID) ? 1u : 0u;
            lootObjs.push_back(obj);
            ++filled;
        }

        ServerCreateLootRequest req;
        req.OwnerID = 0;
        req.Kind = 5;
        req.MarkedBy = 0;
        req.Temporary = 0;
        req.Pad0a[0] = 0;
        req.Pad0a[1] = 0;
        req.Items = descs;
        req.Count = (unsigned char)filled;
        req.Pad11[0] = 0;
        req.Pad11[1] = 0;
        req.Pad11[2] = 0;

        if (filled > 0) {
            view->CreateLootForPlayer(&req, &lootObjs[0], &lootObjs[0] + lootObjs.size());
        }
        ::operator delete(descs);
    } else {
        SystemListNode* node2 = lootHead;
        while (node2 != nullptr) {
            SystemListNode* const next = node2->Next;
            CSrvGameObject* const obj = node2->Data;
            if (!obj->IsDestroyed()) {
                view->AddTrackedObject(obj);
            }
            node2 = next;
        }
    }
}

// The first half of both system-exit entry points (PlayerSwitchedOut and
// PlayerDB_LeaveSystem).
// Retail: 0x06d08740
void CStarSystem::RemovePlayer(unsigned int sessionID)
{
    // (a) Remove this session's view (one match only).
    // Known crash, kept as in the original: a fault on a garbage list coming from
    // PlayerDB_LeaveSystem means `this` is g_SysMap's unconstructed head node -- a g_SysMap
    // miss (bad universe.ini system id). See PlayerDB_LeaveSystem.
    for (std::list<CObserver>::iterator view = m_Players.begin(); view != m_Players.end(); ++view) {
        if (view->GetPlayerID() != sessionID)
            continue;
        m_Players.erase(view);
        break;
    }

    // (b) Destroy every live ship this session owns. The next node is read after the
    //     destroy. CSimple::OwnerPlayer is read with no test on the narrowing, as in the
    //     original: every object on this list is a CSimple.
    SystemListNode* node = nullptr;
    for (;;) {
        node = (node == nullptr) ? m_Ships.m_Head : node->Next;
        if (node == nullptr)
            break;
        CSrvGameObject* const obj = node->Data;
        if (obj->Csimple()->GetOwnerPlayer() != sessionID)
            continue;
        if (obj->IsDestroyed())
            continue;
        obj->Destroy(DESTROY_VANISH, obj->GetID());
    }
}

// See StarSystem.h.
// Retail: 0x06d087f0
void CStarSystem::PlayerSwitchedOut(unsigned int sessionID, unsigned int destSystemID)
{
    RemovePlayer(sessionID);

    // The raw slot.
    g_Players[sessionID].FlushPendingVisits();

    if (destSystemID != 0)
    {
        pub::Controller::SystemExitMessage payload;
        payload.SystemID = m_SystemInfo->NicknameID;
        payload.ToSystemID = destSystemID;
        payload.PlayerID = sessionID;
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
    }

    // Single player: the system turns itself off.
    if (!SinglePlayer() || Loaded == 0)
        return;

    Loaded = 0;
    unsigned int systemNickname = m_SystemInfo->NicknameID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_UNLOADED, &systemNickname);
    Unload();
}

// See StarSystem.h.
// Retail: 0x06d0bbc0
void CStarSystem::SPObjUpdate(SPObjUpdateInfo const& info, unsigned int sessionID)
{
    // Find the ship; its CSimple Id is read without a test on the (& 3) narrowing.
    CSimple* ship = nullptr;
    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Ships.m_Head : node->Next;
        if (node == nullptr)
            return;
        ship = (node->Data != nullptr) ? node->Data->Csimple() : nullptr;
        if (ship->GetID() == info.ObjectID)
            break;
    }

    PhySys::RCSet(ship, info.Position, info.Orientation, info.Timestamp);

    // The timestamp narrowed to a float, the throttle a raw dword copy; the pad bytes are
    // never written.
    CommonUpdateObjectInfo rec;
    rec.ObjectID = info.ObjectID;
    rec.Orientation = info.Orientation;
    rec.Position = info.Position;
    rec.Timestamp = (float)info.Timestamp;
    std::memcpy(&rec.Throttle, &info.ThrottleBits, sizeof(rec.Throttle));
    rec.State = info.State;

    // Every player but the sender.
    for (CObserver& view : m_Players)
    {
        if (view.GetPlayerID() == sessionID)
            continue;
        view.SendObjectUpdate(&rec);
    }
}

// The `Server` export is the IServerImpl object, defined in IServerImpl.cpp.

// The players whose id is not excludeID.
// Retail: 0x06d0bcb0
unsigned int CStarSystem::CountPlayers(unsigned int excludeID) const
{
    unsigned int count = 0;
    for (CObserver const& view : m_Players) {
        if (view.GetPlayerID() != excludeID) {
            count++;
        }
    }
    return count;
}

// See StarSystem.h.
// Retail: 0x06d0bcd0
unsigned int CStarSystem::ScanObjects(unsigned int* outIDs, unsigned int maxCount, Vector const* pos,
                                      float radius, unsigned int typeMask)
{
    unsigned int count = 0;

    // Ships first.
    if ((typeMask & OBJ_SHIP_MASK) != 0)
        count = m_Ships.CollectInSphere(outIDs, maxCount, pos, radius, typeMask);

    if ((typeMask & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
        return count;

    // A radius that is not strictly positive walks the solar list instead of the spatial
    // bucket, into what is left of the buffer.
    if (!(radius > 0.0f))
    {
        count += m_Solars.CollectInSphere(outIDs + count, maxCount - count, pos, radius, typeMask);
        return count;
    }

    ISpatialPartition* const bucket = GetBucket(0xfdff);
    if (bucket == nullptr)
        return count;

    // Up to 0x800 hits; the query's return value is not used, the count is read back from
    // the block.
    Geometry::Sphere sphere;
    sphere.center = *pos;
    sphere.radius = radius;
    SpatialQueryResult found;
    found.Capacity = 0x800;
    found.Count = 0;
    bucket->QuerySphere(&sphere, &found);

    // Each hit while the buffer has room; a non-zero GetType result skips it.
    for (unsigned int index = 0; index < found.Count; ++index)
    {
        if (count >= maxCount)
            return count;
        IObjRW* const hit = (index < found.Count) ? static_cast<IObjRW*>(found.Items[index]) : nullptr;
        unsigned int hitType;
        if (hit->GetType(hitType) != 0)
            continue;
        if ((hitType & typeMask) == 0)
            continue;
        outIDs[count] = hit->GetID();
        ++count;
    }
    return count;
}

// Update's tail (after the per-player view update): consume Common's changed-affiliation
// map (null while empty; the old affiliation is never read). A client in a ship is
// announced to every view of this system that sees the ship; one without a ship gets
// (client, 0, affiliation). The map is Common's single global, so the first system updated
// in a frame consumes it and the others see null, as in the original.
void CStarSystem::SendChangedAffiliations()
{
    std::map<unsigned int, unsigned int>* const changed =
        ::Reputation::GetChangedAffiliationClientMap();
    if (changed == nullptr)
        return;

    std::map<unsigned int, unsigned int>::const_iterator it = changed->begin();
    for (; it != changed->end(); ++it)
    {
        unsigned int const client = it->first;
        PlayerData& slot = g_Players[client];
        unsigned int const ship = slot.ShipObjectID;
        int const vibe = slot.RepVibe;
        unsigned int affiliation = NO_AFFILIATION;
        ::Reputation::Vibe::GetAffiliation(vibe, affiliation, false);

        if (ship != 0)
        {
            CSrvGameObject* const obj = Server_LookupGameObject(ship);
            for (CObserver& view : m_Players)
            {
                if (view.IsObjectVisible(obj))
                    g_ClientInterface->SendServerMiscObjUpdateAffiliation(view.GetPlayerID(), ship, affiliation);
            }
        }
        else
        {
            g_ClientInterface->SendServerMiscObjUpdateAffiliation(client, 0, affiliation);
        }
    }

    changed->clear();
}

// Update's ship-proximity pass, run once per step between the m_GuidedMunitions and m_Loot
// ticks: every object within 10000 of a player's ship, plus every object of
// m_DockingSolars, gets Update(step) once. The de-duplication zeroes only the first later
// duplicate of each item, as in the original.
void CStarSystem::UpdateNearShips(float step)
{
    ISpatialPartition* const bucket = GetBucket(0xfdff);
    if (bucket == nullptr)
        return;

    SpatialQueryResult scan;
    scan.Capacity = 0x800;
    scan.Count = 0;

    ISpatialPartition* const partition = bucket;

    for (CObserver& view : m_Players)
    {
        unsigned int const shipID = g_Players[view.GetPlayerID()].ShipObjectID;
        CSrvGameObject* const ship = Server_LookupGameObject(shipID);
        if (ship == nullptr)
            continue;
        Geometry::Sphere sphere;
        sphere.radius = 10000.0f;
        sphere.center = ship->GetPosition();
        partition->QuerySphere(&sphere, &scan);
    }

    SystemListNode* it = nullptr;
    while (m_DockingSolars.Traverse(it, true))
    {
        if (it->Data == nullptr)
            continue;
        if (scan.Count < scan.Capacity)
        {
            scan.Items[scan.Count] = it->Data;
            ++scan.Count;
        }
    }

    if (scan.Count > 1)
    {
        int const count = (int)scan.Count;
        int kept = 0;
        for (int index = 0; index < count; ++index)
        {
            IObjRW* const item = static_cast<IObjRW*>(scan.Items[index]);
            if (item == nullptr)
                continue;
            for (int later = index + 1; later < count; ++later)
            {
                if (scan.Items[later] == item)
                {
                    scan.Items[later] = nullptr;
                    break;
                }
            }
            scan.Items[kept] = scan.Items[index];
            ++kept;
        }
        scan.Count = (unsigned int)kept;
    }

    for (unsigned int index = 0; index < scan.Count; ++index)
    {
        CSrvGameObject* const obj =
            dynamic_cast<CSrvGameObject*>(static_cast<IObjRW*>(scan.Items[index]));
        if (obj != nullptr)
            obj->Update(step);
    }
}

// The system's update. The name is the port's. target is the double of the original dt;
// in multiplayer the step is clamped to 0.2. The loop runs while 0.0 < target (NaN skips),
// adding the float step into a double accumulator and shortening the last step to the
// remainder.
// No iteration cap is needed: freelancer.exe caps the frame dt at 1 s, single player runs
// exactly one step, multiplayer at most five, and the double add always moves the
// accumulator forward. A hang or many iterations means an upstream bad dt.
// Callers: Server_StepSystems and IServerImpl::Dock (0.2f).
// Returns the number of step iterations, a port diagnostic; the original returns nothing.
// Retail: 0x06d0be50
unsigned int CStarSystem::Update(float dt)
{
    float step = dt;
    if (!SinglePlayer() && (double)step > 0.2)
        step = 0.2f;

    const double target = (double)dt;
    unsigned int iterations = 0;

    if (target > 0.0)
    {
        double accum = 0.0;
        float curStep = step;
        do
        {
            accum = (double)curStep + accum;   // a double add
            ++iterations;

            // Every Tick gets m_Deferred as the deferred list.
            CObjectList* const deferred = &this->m_Deferred;
            m_Ships.Tick(curStep, deferred);
            m_GuidedMunitions.Tick(curStep, deferred);

            UpdateNearShips(curStep);

            m_Loot.Tick(curStep, deferred);
            m_Beams.Tick(curStep, deferred);
            m_Mines.Tick(curStep, deferred);
            m_CounterMeasures.Tick(curStep, deferred);

            // This system is the IObjDB CmnAsteroid::Update walks.
            CmnAsteroid::Update(this, curStep);

            // Updates each asteroid field of this system's entry in the SrvAsteroid system
            // map (SrvAsteroid.cpp).
            SrvAsteroid::SrvAsteroid_UpdateSystem(this);

            m_MedAsteroids.Tick(curStep, deferred);

            // (a) Drain the deferred block.
            DeleteDeferredObjects();

            // (b) The dock queue, skipped while empty.
            if (!m_DockQueue.empty())
                ProcessDockQueue();

            // Multiplayer only, and only while the system has players. SinglePlayer() is
            // called again here, not reused from the clamp.
            if (!SinglePlayer() && !m_Players.empty())
                StepPhysics(curStep);

            if (target - accum < (double)curStep)
                curStep = (float)(target - accum);
        } while (accum < target);
    }

    // After the step loop (or the skip): every player view gets CObserver::Update with the
    // original dt as a double.
    if (!m_Players.empty())
    {
        for (CObserver& view : m_Players)
        {
            view.Update(target);
        }
    }

    SendChangedAffiliations();

    return iterations;
}

// Update's step (a). Drain the deferred block, which the passes above fill with the objects
// whose Update() answered false. The node removed is always the head, so the
// next traverse starts from the head again.
void CStarSystem::DeleteDeferredObjects()
{
    CObjectList* const deferred = &this->m_Deferred;
    SystemListNode* it = nullptr;
    while (deferred->Traverse(it, true))
    {
        CSrvGameObject* const data = it->Data;
        if (data != nullptr)
        {
            // The deleting destructor through the CBase sub-object.
            delete static_cast<CBase*>(data);
        }
        it->Data = nullptr;
        deferred->Remove(it);
    }
}

// Update's step (b): the dock queue (StarSystem.h, SystemDockEntry); Update skips it while
// empty. Lands or reports each entry, then the landed players leave the system.
void CStarSystem::ProcessDockQueue()
{
    // The players whose ships land this step.
    std::list<unsigned int> landed;

    // An entry queued during the walk is visited too.
    for (std::list<SystemDockEntry>::iterator entry = m_DockQueue.begin();
         entry != m_DockQueue.end(); ++entry)
    {
        CSrvGameObject* const obj = SystemDockEntry::WatchedObject(entry->Object);
        CSrvGameObject* const dockTarget = SystemDockEntry::WatchedObject(entry->Target);

        // A ship deleted after it was queued (destroyed in the same step) has cleared its
        // watcher; its entry is dropped.
        if (obj == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: A ship queued to dock at base 0x%08x no longer exists; "
                  "its dock is dropped\n",
                  STAR_SYSTEM_SOURCE, __LINE__, entry->BaseID);
            continue;
        }

        // The target's id, but only when its CEqObj has no docking base. The base is read
        // without a null test on the narrowed CEqObj, as in the original; every producer
        // passes a CEqObj-backed wrapper or no target.
        unsigned int targetID = 0;
        if (dockTarget != nullptr)
        {
            CObject* const targetObject = dockTarget->GetCObject();
            CEqObj* targetEq = ObjectCast<CEqObj>(targetObject, CObject::CLASS_EQ_OBJ);
            if (targetEq->GetBase() == 0)
                targetID = dockTarget->GetID();
        }

        if (entry->Land)
        {
            // Every player in the system is told (FLPACKET_SERVER_LAND, and the
            // multiplayer autosave of the owner's slot). The object id is re-read for
            // each view.
            for (CObserver& view : m_Players)
            {
                unsigned int objID = obj->GetID();
                view.OnObjectLanded(&objID, &targetID, &entry->BaseID);
            }

            pub::Controller::DockEventMessage event;
            event.ShipID = obj->GetID();
            event.BaseID = entry->BaseID;
            event.TargetID = targetID;
            event.Land = true;
            Server_ControllerDispatch(0, pub::Controller::Message::DOCK_EVENT, &event);

            // CSimple::OwnerPlayer read without a null test.
            unsigned int const owner = obj->Csimple()->GetOwnerPlayer();
            if (owner == 0)
            {
                // Nobody owns it, it just goes.
                obj->Destroy(DESTROY_VANISH, 0);
            }
            else
            {
                landed.push_back(owner);
            }
        }
        else
        {
            pub::Controller::DockEventMessage event;
            event.ShipID = obj->GetID();
            event.BaseID = entry->BaseID;
            event.TargetID = targetID;
            event.Land = false;
            Server_ControllerDispatch(0, pub::Controller::Message::DOCK_EVENT, &event);
        }
    }

    // Every collected player leaves the system; in single player the system
    // is also shut down.
    for (std::list<unsigned int>::iterator it = landed.begin(); it != landed.end(); ++it)
    {
        unsigned int const playerID = *it;
        RemovePlayer(playerID);
        g_Players[playerID].FlushPendingVisits();
        if (SinglePlayer())
            Shutdown();
    }

    landed.clear();
    m_DockQueue.clear();
}

// Update's multiplayer step, while the system has players: the beams move, PhySys steps
// the system, then the collision pass.
void CStarSystem::StepPhysics(float curStep)
{
    // CBeam::Move is called with no test on the narrowing, as in the original: every
    // object on m_Beams is a beam.
    SystemListNode* beamNode = nullptr;
    while (m_Beams.Traverse(beamNode, true))
    {
        CSrvGameObject* const beamWrapper = beamNode->Data;
        CObject* const beamObject =
            (beamWrapper != nullptr) ? beamWrapper->GetCObject() : nullptr;
        CBeam* beam = ObjectCast<CBeam>(beamObject, CObject::CLASS_BEAM);
        beam->Move(curStep);
    }

    PhySys::Update(m_SystemInfo->NicknameID, curStep);

    ProcessCollisions();
}

// See StarSystem.h.
// Retail: 0x06d0c7e0
CSrvGameObject* CStarSystem::FindSolar(unsigned int const* nicknameID) const
{
    CSrvGameObject* found = nullptr;
    SystemListNode* node = nullptr;
    for (;;) {
        node = (node == nullptr) ? m_Solars.m_Head : node->Next;
        if (node == nullptr || found != nullptr)
            break;
        CSrvGameObject* const obj = node->Data;
        CObject* const raw = const_cast<CObject*>(obj->Cobject());
        CSolar* solar = ObjectCast<CSolar>(raw, CObject::CLASS_SOLAR);
        // The nickname is read even off a null narrowing, as in the original; the solar
        // list never holds anything else.
        if (solar->GetNickname().ID == *nicknameID)
            found = obj;
    }
    return found;
}

// The lists in the original's order, first hit wins. m_Beams is not searched.
// Retail: 0x06d0c840
CSrvGameObject* CStarSystem::FindObject(unsigned int id)
{
    if ((id & FLIDMaker::ID_VALUE_MASK) == 0)
        return nullptr;
    SystemListNode* node = m_Ships.FindByID(id);
    if (node == nullptr)
        node = m_Loot.FindByID(id);
    if (node == nullptr)
        node = m_GuidedMunitions.FindByID(id);
    if (node == nullptr)
        node = m_Mines.FindByID(id);
    if (node == nullptr)
        node = m_CounterMeasures.FindByID(id);
    if (node == nullptr)
        node = m_MedAsteroids.FindByID(id);
    if (node == nullptr)
        node = m_Solars.FindByID(id);
    return (node != nullptr) ? node->Data : nullptr;
}

// A mask of -1 searches everything; otherwise the FIRST matching test picks
// one list.
// Retail: 0x06d0c8d0
CSrvGameObject* CStarSystem::FindObject(unsigned int id, unsigned int typeMask)
{
    if ((id & FLIDMaker::ID_VALUE_MASK) == 0)
        return nullptr;
    if (typeMask == 0xffffffff)
        return FindObject(id);

    CObjectList* list = nullptr;
    if ((typeMask & OBJ_SHIP_MASK) != 0)
        list = &m_Ships;
    else if ((typeMask & OBJ_LOOT) != 0)
        list = &m_Loot;
    else if ((typeMask & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
        list = &m_Solars;
    else if ((typeMask & OBJ_MINE) != 0)
        list = &m_Mines;
    else if ((typeMask & OBJ_GUIDED) != 0)
        list = &m_GuidedMunitions;
    else if ((typeMask & OBJ_COUNTERMEASURE) != 0)
        list = &m_CounterMeasures;
    else if ((typeMask & (OBJ_ASTEROID | OBJ_DYNAMIC_ASTEROID)) != 0)
        list = &m_MedAsteroids;
    else
        return nullptr;

    SystemListNode* const node = list->FindByID(id);
    return (node != nullptr) ? node->Data : nullptr;
}

// Forwards to FindObject.
// Retail: 0x06d0dd40
IObjRW* __thiscall CStarSystem::FindByID(unsigned const* objectID)
{
    return FindObject(*objectID);
}

// Helpers local to this file.
namespace
{
    // The two passes retail runs over each list: pass 1 deletes every non-null Data (without
    // clearing it), pass 2 frees the nodes and zeroes Head/Tail.
    void StarSystem_DeleteBlock(CObjectList& list)
    {
        SystemListNode* node = nullptr;
        for (;;) {
            node = (node == nullptr) ? list.m_Head : node->Next;
            if (node == nullptr)
                break;
            if (node->Data != nullptr)
                StarSystem_DeleteObject(node->Data);
        }

        node = list.m_Head;
        while (node != nullptr) {
            SystemListNode* const current = node;
            node = node->Next;
            list.FreeNode(current);
        }
        list.m_Tail = nullptr;
        list.m_Head = nullptr;
    }
} // namespace

// Retail: 0x06d072c0
void CStarSystem::Unload()
{
    // Every player view goes, front to back.
    m_Players.clear();

    // Six lists in retail's order.
    StarSystem_DeleteBlock(m_Ships);
    StarSystem_DeleteBlock(m_Loot);
    StarSystem_DeleteBlock(m_GuidedMunitions);
    StarSystem_DeleteBlock(m_Beams);
    StarSystem_DeleteBlock(m_Mines);
    StarSystem_DeleteBlock(m_CounterMeasures);

    // m_Deferred: a forward traverse deleting every non-null Data, then Free.
    {
        SystemListNode* node = nullptr;
        while (m_Deferred.Traverse(node, true)) {
            if (node->Data != nullptr)
                StarSystem_DeleteObject(node->Data);
        }
        m_Deferred.Free();
    }

    // The solars, then the partition.
    StarSystem_DeleteBlock(m_Solars);
    if (m_Spatial != nullptr) {
        FreeSpatial(m_Spatial);
        m_Spatial = nullptr;
    }

    // Drop one reference on the asteroid system (result dropped), then the
    // asteroid objects.
    unsigned int const systemID = m_SystemInfo->NicknameID;
    SrvAsteroid::SrvAsteroid_UnloadSystem(systemID);
    CmnAsteroid::Unload(systemID);
    StarSystem_DeleteBlock(m_MedAsteroids);

    PhySys::Shutdown(m_SystemInfo->NicknameID);
}

// SysDB initialization: a CStarSystem per Universe system, inserted as a copy of a
// temporary and then Init()ed. The map holds the copy, so every entry's CObjectLists have
// m_UseHeap = 0 (StarSystem.h). No "already initialised" latch, as in the original; its
// only caller runs once per server startup.
// Retail: 0x06d0fb40
void SysDB_Initialize() {

    Universe::ISystem* sys = Universe::GetFirstSystem();
    while (sys != nullptr) {
        unsigned int const sysID = sys->NicknameID;
        CStarSystem temp;
        std::pair<SysDB::SysMapType::iterator, bool> const inserted =
            SysDB::g_SysMap.insert(SysDB::SysMapType::value_type(sysID, temp));
        inserted.first->second.Init(sys->NicknameID);

        sys = Universe::GetNextSystem();
    }
}

// The map pair's destructor inlines it. The members go in reverse order: the ten
// CObjectLists, the dock queue, then the player views. Nothing deletes the objects the lists
// point at, and the partition is not freed here: Unload() does both. The order of the
// CObjectLists against the two std::lists is not observable: each frees only its own nodes.
// Retail: 0x06d10030
CStarSystem::~CStarSystem()
{
}

// SysDB teardown, called only by Server_CleanupPhysics: Shutdown on every loaded system,
// then the inlined map erase(begin, end), i.e. ~CStarSystem per node. g_SysMap's own
// destructor at exit is a different function.
// Retail: 0x06d10200
void SysDB_Shutdown() {
    for (SysDB::SysMapType::iterator it = SysDB::g_SysMap.begin();
         it != SysDB::g_SysMap.end(); ++it) {
        if (it->second.Loaded != 0)
            it->second.Shutdown();
    }
    SysDB::g_SysMap.clear();
}

// The per-frame walk. Outside single player AnimDB::Update runs first. A function-local
// static vector remembers the systems already stepped this frame; every active player's
// system is stepped once, with no loaded test and no cap, as in the original (whose
// redundant third find has no effect). The vector is emptied, its storage kept.
// Retail: 0x06d10320
void Server_StepSystems(float dt) {
    if (!SinglePlayer())
        AnimDB::Update(dt);

    static std::vector<unsigned int> steppedSystems;

    PlayerData* player = g_Players.TraverseActive(nullptr);
    while (player != nullptr)
    {
        const unsigned int sysID = player->SystemID;

        bool already = false;
        for (size_t i = 0; i < steppedSystems.size(); ++i)
        {
            if (steppedSystems[i] == sysID)
            {
                already = true;
                break;
            }
        }

        if (!already)
        {
            SysDB::SysMapType::iterator it = SysDB::g_SysMap.find(sysID);
            if (it != SysDB::g_SysMap.end())
            {
                it->second.Update(dt);
            }

            bool present = false;
            for (size_t i = 0; i < steppedSystems.size(); ++i)
            {
                if (steppedSystems[i] == sysID)
                {
                    present = true;
                    break;
                }
            }
            if (!present)
                steppedSystems.push_back(sysID);
        }

        player = g_Players.TraverseActive(player);
    }

    steppedSystems.clear();
}

// The map node's constructor inlines the same body. Both player views and dock entries are
// copied; the partition pointer is shared; the ten CObjectLists come out empty with
// m_UseHeap = 0 (nothing of other's is copied).
// Retail: 0x06d10520
CStarSystem::CStarSystem(CStarSystem const& other)
    : IObjDB(),
      m_SystemInfo(other.m_SystemInfo),
      m_Players(other.m_Players),
      m_DockQueue(other.m_DockQueue),
      m_Spatial(other.m_Spatial),
      m_Ships(other.m_Ships),
      m_Loot(other.m_Loot),
      m_Solars(other.m_Solars),
      m_GuidedMunitions(other.m_GuidedMunitions),
      m_Beams(other.m_Beams),
      m_Mines(other.m_Mines),
      m_CounterMeasures(other.m_CounterMeasures),
      m_MedAsteroids(other.m_MedAsteroids),
      m_DockingSolars(other.m_DockingSolars),
      m_Deferred(other.m_Deferred),
      Loaded(other.Loaded)
{
}

// ===========================================================================
// Retail Server.dll data exports
// ===========================================================================

// SysDB::g_SysMap, the system table.
namespace SysDB {
    SysMapType g_SysMap;
}
