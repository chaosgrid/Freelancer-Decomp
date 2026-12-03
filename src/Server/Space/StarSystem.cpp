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
#include "IVP/ivp_real_object.h" // IVP_Real_Object +0x1c/+0xa4 (StarSystem_MPCollisionFilter)
#include "Common/Equip.h" // EquipTraverser
#include "Common/ELauncher.h" // CEGun (AddPlayer)
#include "Common/AsteroidSystem.h" // CmnAsteroid::CAsteroidSystem (SrvAsteroidSystem AddRef/Release/get_sys_id)
#include "Common/FLIDMaker.h"
#include "Server/PlayerData.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Common/Reputation.h"
#include "Server/StarSystem.h"
#include "SrvGameObject.h" // GameObject's +0x154..+0x160 slots (StarSystem::RemovePlayer/unload)
#include "Common/IObjDB.h"  // IObjDB::GetZoneDB (SrvAsteroid_UpdateSystem, FUN_06d03480)
#include "DALib/DALib.h"          // DALib::g_Data (SrvAsteroid's GetFileSysPath calls)
#include "Server/CreateInfo.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h" // ServerSetReputationInfo / PayloadServerActivateObject (AddPlayer MP walk)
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
#include <new>          // placement new: Observer is constructed into a raw
                        // player-list node, as std::list's _Construct does
#include <algorithm>
#include "Server/IServerImpl.h"   // IServerImpl, Server
#include "Server/Controller.h"
#include "Common/AnimDB.h"     // AnimDB::Update (FUN_06d10320)
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "Common/Solar.h"

// LAB_06d06c30 -- the multiplayer collision filter StarSystem::init installs into
// PhySys::m_pCollisionFilter. Collides when either side's client object is a munition (beam or
// guided: CLASS_MUNITION). Retail calls GetRoot on both and DISCARDS the results.
static IVP_BOOL __cdecl StarSystem_MPCollisionFilter(IVP_Real_Object* a, IVP_Real_Object* b)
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

// ===========================================================================
// StarSystem's constructors, destructor and SysDB init.
// ===========================================================================

// FUN_06d0f3e0(0, 0): the player list's self-linked sentinel. MSVC6's _Buynode allocates a
// full node (0x50 in retail; sizeof here, since the port's Observer embeds a CRT-sized
// std::set).
static SystemPlayerNode* StarSystem_NewPlayerSentinel()
{
    SystemPlayerNode* const node =
        static_cast<SystemPlayerNode*>(::operator new(sizeof(SystemPlayerNode)));
    node->next = node;
    node->prev = node;
    return node;
}

// The dock queue's self-linked 0x20-byte sentinel (also FUN_06d10aa0 in the copy).
static SystemDockNode* StarSystem_NewDockSentinel()
{
    SystemDockNode* const node =
        static_cast<SystemDockNode*>(::operator new(sizeof(SystemDockNode)));
    node->next = node;
    node->prev = node;
    return node;
}

// FUN_06d06ce0. The ten ObjectLists get m_UseHeap = 1. Retail's allocator bytes are copies
// of an uninitialised stack byte and +0x04 is not written at all (FUN_06d06ea0 sets it on
// the map's copy first); the port writes zero instead of copying indeterminate memory.
CStarSystem::CStarSystem()
    : m_SystemInfo(nullptr),
      m_ListAlloc(0),
      m_PlayerListHead(StarSystem_NewPlayerSentinel()),
      m_PlayerListSize(0),
      m_DockQueueAlloc(0),
      m_DockQueueHead(StarSystem_NewDockSentinel()),
      m_DockQueueSize(0),
      m_Spatial(nullptr),
      m_VectorAlloc(0),
      m_VectorBegin(nullptr),
      m_VectorEnd(nullptr),
      m_VectorCapacity(nullptr),
      m_Loaded(0)
{
}

// Slot 2 -- .text:06ce10f0 (ICF-shared with CPlayerGroup::GetID).
Universe::ISystem* __thiscall CStarSystem::GetZoneDB()
{
    return m_SystemInfo;
}

// Slot 3 -- LAB_06d06e90. The mask is ignored.
ISpatialPartition* __thiscall CStarSystem::GetBucket(unsigned typeMask)
{
    (void)typeMask;
    return m_Spatial;
}

// FUN_06d06ea0.
void CStarSystem::Init(unsigned int systemID)
{
    m_SystemInfo = const_cast<Universe::ISystem*>(Universe::GetSystem(systemID));
    if (!SinglePlayer()) {
        PhySys::g_CollisionFilter = &StarSystem_MPCollisionFilter;
    }
}

// StarSystem::load -- retail FUN_06d06ed0, a thiscall with no stack arguments.
// See StarSystem.h.
void CStarSystem::Load()
{
    // Tests for 1, not non-zero (AddPlayer's guard is the one that tests for zero).
    if (m_Loaded == 1)
        return;

    // ISystem slot 0 (NicknameId in this port's flat record); no null test on m_SystemInfo.
    unsigned int const systemID = m_SystemInfo->m_NicknameID;

    PhySys::Startup(systemID);

    // Single player wraps the solars the client already built and mirrors its asteroid
    // fields.
    if (SinglePlayer()) {
        LoadSolars();
        SrvAsteroid::SrvAsteroid_MapSystem(systemID);
    } else {
        char systemINIPath[260];
        Universe::GetFilename(systemINIPath, m_SystemInfo->m_File);

        // Both results dropped.
        CmnAsteroid::Load(systemID);
        SrvAsteroid::SrvAsteroid_LoadSystem(systemID, systemINIPath);

        // Every [Object] section goes to LoadObject (FUN_06d09d60), its result dropped.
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
            node = (node == nullptr) ? m_Solars.m_Head : node->next;
            if (node == nullptr)
                break;
            CSrvGameObject* const obj = node->data;
            out->object = static_cast<IObjRW*>(obj);
            out->position = obj->GetPosition();
            out->radius = obj->Cobject()->m_Radius;
            ++out;
        }
        // ISpatialPartition +0x14: AddArray(entries, count).
        m_Spatial->AddArray(entries, (unsigned)solarCount);
        ::operator delete(entries);
    }

    m_Loaded = 1;

    // "This system is now loaded"; retail re-reads the same id off m_SystemInfo.
    unsigned int eventData = systemID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_LOADED, &eventData);
}

// FUN_06d07130. See StarSystem.h.
void CStarSystem::Shutdown()
{
    if (m_Loaded == 0)
        return;

    // Cleared before the event goes out.
    m_Loaded = 0;

    // No null test on m_SystemInfo.
    unsigned int systemID = m_SystemInfo->m_NicknameID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_UNLOADED, &systemID);

    Unload();
}

// StarSystem::LoadSolars -- retail FUN_06d07170. See StarSystem.h.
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
            ::CSrvSolar* const wrapper = new ::CSrvSolar();                 // FUN_06d02b70

            CObject* const attached = IsObjectClass(obj, CObject::CLASS_SOLAR) ? obj : nullptr;
            wrapper->AttachExisting(attached);                     // FUN_06d02c20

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
          "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x129,
          "failed to find any solar objects\n");
}

// ===========================================================================
// StarSystem::unload -- retail FUN_06d072c0. Single player only, after event 0x3d, when the
// last player leaves a system. See the declaration for the order.
// ===========================================================================

// Retail's per-object disposal: the scalar deleting destructor (flag 1) of the wrapper's
// CBase sub-object at +0x0c, which destroys and frees the whole wrapper; null Data skipped.
static void StarSystem_DeleteObject(CSrvGameObject* obj)
{
    delete static_cast<CBase*>(obj);
}

// StarSystem::AddPlayer -- retail FUN_06d07e20. See StarSystem.h.
void CStarSystem::AddPlayer(unsigned int sessionID)
{
    // Tests for zero here, while load()'s own guard compares against 1.
    if (m_Loaded == 0)
        Load();

    // The id is tested against 0x3fffffff, not zero: an id with only the top two bits set
    // is rejected too.
    if ((sessionID & 0x3fffffff) == 0)
        return;

    // A push_back; no null test on the sentinel (the StarSystem ctor always allocates it).
    SystemPlayerNode* const sentinel = m_PlayerListHead;

    // Retail builds the Observer on the stack, copies it into the node and destroys the
    // temporary at the end of this block.
    {
        CObserver temp(sessionID);

        // FUN_06d0f330 (list::insert), inlined, including MSVC6 _Buynode's null-Prev
        // fallback.
        SystemPlayerNode* prev = sentinel->prev;
        SystemPlayerNode* const node =
            static_cast<SystemPlayerNode*>(::operator new(sizeof(SystemPlayerNode)));
        node->next = sentinel;
        if (prev == nullptr)
            prev = node;
        node->prev = prev;
        sentinel->prev = node;
        node->prev->next = node;
        ::new (static_cast<void*>(&node->view)) CObserver(temp);
        ++m_PlayerListSize;
    }

    // The live element, kept for every pass below.
    CObserver* const view = &sentinel->prev->view;

    // The multiplayer-only head is SKIPPED in single player.
    bool const single = SinglePlayer();

    if (!single) {
        // Retail pushes id-then-session, so the session is the FIRST parameter. m_SystemInfo
        // is read unguarded.
        g_Players.SendSystemID(sessionID, m_SystemInfo->m_NicknameID);

        // Unchecked raw slot; read back only by the AttitudeTowards call below.
        int const playerRep = g_Players[sessionID].GetRepVibe();

        // The walk is skipped when CountType finds nothing.
        SystemListNode* const solarHead = m_Solars.m_Head;
        if (m_Solars.CountType(0xffffffff) != 0) {
            for (SystemListNode* solarNode = solarHead; solarNode != nullptr;
                 solarNode = solarNode->next) {
                // node->Data dereferenced unguarded.
                CSrvGameObject* const obj = solarNode->data;

                CObject* raw = const_cast<CObject*>(obj->Cobject());
                CSolar* solar = ObjectCast<CSolar>(raw, CObject::CLASS_SOLAR);

                if (solar != nullptr && solar->m_Dynamic) {
                    // A DYNAMIC solar gets CREATESOLAR and skips the damage list.
                    CSolarCreateInfo info;
                    CSolarCreateInfoFill(&info, solar);                // FUN_06d07950
                    info.m_MarkedBy = obj->IsMarkedBy(sessionID) ? 1u : 0u;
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
                    if (!damage.m_Entries.empty()) {
                        g_ClientInterface->SendServerDamageObject(sessionID, obj->GetID(), damage);
                    }
                }

                // The rest only for a solar, dynamic or not.
                if (solar == nullptr)
                    continue;

                // SETREPUTATION for the solar's vibe. +0x0c is never written (stack residue
                // in retail, zeroed here).
                ServerSetReputationInfo rep;
                rep.rank = 0;
                rep.relations = nullptr;
                rep.relationCount = 0;
                rep.displayName[0] = L'\0';
                rep.vibeHandle = (int)solar->m_VibeID;
                ::Reputation::Vibe::AttitudeTowards(rep.vibeHandle, playerRep,
                                                    rep.attitude);
                ::Reputation::Vibe::GetAffiliation(rep.vibeHandle, rep.affiliation,
                                                   false);
                g_ClientInterface->SendServerSetReputation(sessionID, rep);

                // Each functioning gun's target. No CEGun::cast: the traverser's mask
                // already selects guns.
                EquipTraverser walk(EQUIP_TYPE_GUN);
                for (CEquip* equip = solar->m_EquipManager.Traverse(walk);
                     equip != nullptr;
                     equip = solar->m_EquipManager.Traverse(walk)) {
                    if (!equip->IsFunctioning())
                        continue;
                    CSimple* target = nullptr;
                    unsigned short targetSub = SUBOBJ_ID_NONE;
                    static_cast<CEGun*>(equip)->GetTarget(target, targetSub);
                    if (target == nullptr)
                        continue;
                    // Retail never writes the two pad words.
                    SetTargetInfo msg;
                    msg.objectID = solar->m_ID;
                    msg.subObjID = equip->m_ID;
                    msg.Pad_0x06 = 0;
                    msg.targetObjectID = target->m_ID;
                    msg.targetSubObjID = targetSub;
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
                    activate.objectID = solar->m_ID;
                    activate.activate = 1;
                    activate.Pad_0x05[0] = 0;
                    activate.Pad_0x05[1] = 0;
                    activate.Pad_0x05[2] = 0;
                    activate.activateParam = index;
                    g_ClientInterface->SendServerActivateObject(sessionID, activate);
                }
            }
        }
    }

    // Ships: single player sends CREATESHIP at once; multiplayer only tracks the live ones.
    {
        SystemListNode* node2 = m_Ships.m_Head;
        while (node2 != nullptr) {
            SystemListNode* const next = node2->next;
            CSrvGameObject* const obj = node2->data;
            if (single) {
                CObject* const raw = obj->Cobj();
                CShip* const ship = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
                if (ship != nullptr) {
                    CShipCreateInfo info;
                    CShipCreateInfoFill(&info, ship);
                    info.m_MarkedBy =
                        obj->IsMarkedBy(sessionID) ? 1u : 0u;
                    view->CreateShipForPlayer(&info, obj);
                }
            } else if (!obj->IsDestroyed()) {
                view->AddTrackedObject(obj);           // FUN_06cf7140
            }
            node2 = next;
        }
    }

    // Loot, counted the same way; both branches return at once on a zero count.
    {
        SystemListNode* const lootHead = m_Loot.m_Head;
        unsigned int const lootCount = m_Loot.CountType(0xffffffff);
        if (lootCount == 0)
            return;

        if (single) {
            // Single player: one CREATELOOT for all of it. OwnerId stays 0 here (the
            // observer's per-object path is the one that copies CLoot+0xe4).
            std::vector<CSrvGameObject*> lootObjs;
            lootObjs.reserve(lootCount);
            ServerLootDesc* const descs = static_cast<ServerLootDesc*>(
                ::operator new(sizeof(ServerLootDesc) * lootCount));
            if (descs == nullptr)
                return;
            unsigned int filled = 0;
            for (SystemListNode* lootNode = lootHead; lootNode != nullptr;
                 lootNode = lootNode->next) {
                if (filled >= lootCount)
                    break;
                CSrvGameObject* const obj = lootNode->data;
                CObject* const raw = obj->Cobj();
                CLoot* const loot = ObjectCast<CLoot>(raw, CObject::CLASS_LOOT);
                ServerLootDesc* const desc = &descs[filled];
                std::memset(desc, 0, sizeof(*desc));
                desc->Field_0x44 = 1;
                ServerLootDescFill(desc, loot);
                desc->m_MarkedBy = obj->IsMarkedBy(sessionID) ? 1u : 0u;
                lootObjs.push_back(obj);
                ++filled;
            }

            ServerCreateLootRequest req;
            req.ownerID = 0;
            req.kind = 5;
            req.markedBy = 0;
            req.temporary = 0;
            req.Pad0a[0] = 0;
            req.Pad0a[1] = 0;
            req.items = descs;
            req.count = (unsigned char)filled;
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
                SystemListNode* const next = node2->next;
                CSrvGameObject* const obj = node2->data;
                if (!obj->IsDestroyed()) {
                    view->AddTrackedObject(obj);
                }
                node2 = next;
            }
        }
    }
}

// StarSystem::RemovePlayer -- retail FUN_06d08740, the first half of both system-exit
// entry points (FUN_06d087f0 and FUN_06d08890).
void CStarSystem::RemovePlayer(unsigned int sessionID)
{
    // (a) Unlink this session's player node (one match only). Retail dereferences the
    //     head at once, with no null test.
    SystemPlayerNode* const sentinel = m_PlayerListHead;
    // KNOWN CRASH (intentional, retail-faithful): a fault on a garbage Sentinel coming from
    // PlayerDB_LeaveSystem means `this` is SysMap's unconstructed head node -- a SysMap
    // miss (bad universe.ini system id). See PlayerDB_LeaveSystem.
    for (SystemPlayerNode* node = sentinel->next; node != sentinel; node = node->next) {
        if (node->view.m_PlayerID != sessionID)
            continue;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        // The element is embedded IN the node at +0x08 (a LEA, not a load);
        // retail calls its scalar deleting destructor with 0 -- destroy in
        // place, do not free -- and frees the node separately.
        CObserver* const element = &node->view;
        element->~CObserver();
        ::operator delete(node);
        --m_PlayerListSize;
        break;
    }

    // (b) Destroy every live ship this session owns. The next node is read AFTER the
    //     destroy. Retail reads CSimple::OwnerPlayer (+0xb4) with no test after the (& 3)
    //     narrowing, so a non-CSimple object faults; every object on this list is a
    //     CSimple there, and the port does the same unguarded read.
    SystemListNode* node = nullptr;
    for (;;) {
        node = (node == nullptr) ? m_Ships.m_Head : node->next;
        if (node == nullptr)
            break;
        CSrvGameObject* const obj = node->data;
        if (obj->Csimple()->m_OwnerPlayer != sessionID)
            continue;
        if (obj->IsDestroyed())
            continue;
        obj->Destroy(DESTROY_VANISH, obj->GetID());
    }
}

// StarSystem::PlayerSwitchedOut -- retail FUN_06d087f0. See StarSystem.h.
void CStarSystem::PlayerSwitchedOut(unsigned int sessionID, unsigned int destSystemID)
{
    RemovePlayer(sessionID);

    // The raw slot.
    g_Players[sessionID].FlushPendingVisits();

    if (destSystemID != 0)
    {
        unsigned int payload[3];
        payload[0] = m_SystemInfo->m_NicknameID;
        payload[1] = destSystemID;
        payload[2] = sessionID;
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, payload);
    }

    // Single player: the system turns itself off.
    if (!SinglePlayer() || m_Loaded == 0)
        return;

    m_Loaded = 0;
    unsigned int systemNickname = m_SystemInfo->m_NicknameID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_UNLOADED, &systemNickname);
    Unload();                                                   // FUN_06d072c0
}

// FUN_06d0bbc0. See StarSystem.h for the map.
void CStarSystem::SPObjUpdate(SPObjUpdateInfo const& info, unsigned int sessionID)
{
    // Find the ship; its CSimple Id is read without a test on the (& 3) narrowing.
    CSimple* ship = nullptr;
    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Ships.m_Head : node->next;
        if (node == nullptr)
            return;
        ship = (node->data != nullptr) ? node->data->Csimple() : nullptr;
        if (ship->m_ID == info.objectID)
            break;
    }

    PhySys::RCSet(ship, info.position, info.orientation, info.timestamp);

    // The timestamp narrowed to a float, the throttle a raw dword copy; the pad bytes are
    // never written.
    CommonUpdateObjectInfo rec;
    rec.objectID = info.objectID;
    rec.orientation = info.orientation;
    rec.position = info.position;
    rec.timestamp = (float)info.timestamp;
    std::memcpy(&rec.throttle, &info.throttleBits, sizeof(rec.throttle));
    rec.state = info.state;

    // Every player but the sender.
    for (SystemPlayerNode* player = m_PlayerListHead->next;
         player != m_PlayerListHead; player = player->next)
    {
        if (player->view.m_PlayerID == sessionID)
            continue;
        player->view.SendObjectUpdate(&rec);
    }
}

// The `Server` export (ordinal 524) is the IServerImpl object, defined in IServerImpl.cpp.

// StarSystem::count_players -- retail RVA 0x2BCB0, ordinal 476: the players whose id
// (node+0x40) is not ExcludeId. No null test on the sentinel.
unsigned int CStarSystem::CountPlayers(unsigned int excludeID) const
{
    unsigned int count = 0;
    SystemPlayerNode const* const sentinel = m_PlayerListHead;
    for (SystemPlayerNode const* node = sentinel->next; node != sentinel; node = node->next) {
        if (node->view.m_PlayerID != excludeID) {
            count++;
        }
    }
    return count;
}

// FUN_06d0bcd0 (0x201c-byte frame). See StarSystem.h for the map.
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
    struct BucketResult
    {
        unsigned int capacity;
        unsigned int count;
        IObjRW* data[0x800];
    } found;
    found.capacity = 0x800;
    found.count = 0;
    // ISpatialPartition +0x1c (sphere query); the stack result has the layout of
    // SpatialQueryResult.
    bucket->QuerySphere(&sphere,
                                                         reinterpret_cast<SpatialQueryResult*>(&found));

    // Each hit while the buffer has room; a non-zero get_type result skips it.
    for (unsigned int index = 0; index < found.count; ++index)
    {
        if (count >= maxCount)
            return count;
        IObjRW* const hit = (index < found.count) ? found.data[index] : nullptr;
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

// FUN_06d0be50's payload for controller event 0x27 (land, or dock without landing). The
// three bytes after the flag are never written.
struct DockEventPayload {
    unsigned int objectID;    // +0x00
    unsigned int baseID;      // +0x04
    unsigned int targetID;    // +0x08
    bool land;               // +0x0C
};

// FUN_06d0be50's tail (after the per-player view update): consume Common's
// changed-affiliation map (null while empty; the old affiliation is never read). A client
// in a ship is announced to every view of THIS system that sees the ship
// (FUN_06cf73d0); one without a ship gets (Client, 0, Aff). The map is Common's single
// global, so the first system updated in a frame consumes it and the others see null, as
// in retail.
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
        unsigned int const ship = slot.GetShipObjectID();
        int const vibe = slot.GetRepVibe();
        unsigned int affiliation = NO_AFFILIATION;
        ::Reputation::Vibe::GetAffiliation(vibe, affiliation, false);

        if (ship != 0)
        {
            CSrvGameObject* const obj = Server_LookupGameObject(ship);
            SystemPlayerNode* const head = m_PlayerListHead;
            for (SystemPlayerNode* node = head->next; node != head; node = node->next)
            {
                if (node->view.IsObjectVisible(obj))
                    g_ClientInterface->SendServerMiscObjUpdateAffiliation(node->view.m_PlayerID, ship, affiliation);
            }
        }
        else
        {
            g_ClientInterface->SendServerMiscObjUpdateAffiliation(client, 0, affiliation);
        }
    }

    changed->clear();
}

// FUN_06d0be50's ship-proximity pass, run once per step between the +0x70 and +0x48
// ticks: every object within 10000 (DAT_06d88af0) of a player's ship, plus every object
// of the block at +0xd4, gets update(Step) once. The de-duplication zeroes only the FIRST
// later duplicate of each item, as retail does.
void CStarSystem::UpdateNearShips(float step)
{
    ISpatialPartition* const bucket = GetBucket(0xfdff);
    if (bucket == nullptr)
        return;

    struct ScanList {
        unsigned int capacity;
        unsigned int count;
        IObjRW* items[0x800];
    };
    ScanList scan;                     // on retail's 0x20a0-byte frame
    scan.capacity = 0x800;
    scan.count = 0;

    // ISpatialPartition +0x1c (sphere query); FScanList has the layout of SpatialQueryResult.
    ISpatialPartition* const partition = bucket;

    for (SystemPlayerNode* node = m_PlayerListHead->next;
         node != m_PlayerListHead;
         node = node->next)
    {
        unsigned int const shipID = g_Players[node->view.m_PlayerID].GetShipObjectID();
        CSrvGameObject* const ship = Server_LookupGameObject(shipID);
        if (ship == nullptr)
            continue;
        Geometry::Sphere sphere;
        sphere.radius = 10000.0f;       // DAT_06d88af0
        sphere.center = ship->GetPosition();
        partition->QuerySphere(&sphere, reinterpret_cast<SpatialQueryResult*>(&scan));
    }

    SystemListNode* it = nullptr;
    while (m_DockingSolars.Traverse(it, true))
    {
        if (it->data == nullptr)
            continue;
        if (scan.count < scan.capacity)
        {
            scan.items[scan.count] = it->data;
            ++scan.count;
        }
    }

    if (scan.count > 1)
    {
        int const count = (int)scan.count;
        int kept = 0;
        for (int index = 0; index < count; ++index)
        {
            IObjRW* const item = scan.items[index];
            if (item == nullptr)
                continue;
            for (int later = index + 1; later < count; ++later)
            {
                if (scan.items[later] == item)
                {
                    scan.items[later] = nullptr;
                    break;
                }
            }
            scan.items[kept] = scan.items[index];
            ++kept;
        }
        scan.count = (unsigned int)kept;
    }

    for (unsigned int index = 0; index < scan.count; ++index)
    {
        CSrvGameObject* const obj =
            dynamic_cast<CSrvGameObject*>(scan.items[index]);
        if (obj != nullptr)
            obj->Update(step);
    }
}

// FUN_06d0be50 -- StarSystem's update, thiscall with one float. The name is the port's.
// Target is the double of the original dt; in MP the step is clamped to 0.2 (double
// DAT_06d68298). The loop runs while 0.0 < Target (NaN skips), adding the float step into a
// double accumulator and shortening the last step to the remainder.
// No iteration cap is needed: freelancer.exe caps ElapseTime dt at 1 s (DAT_00610a08), SP
// runs exactly one step, MP at most five, and the double add always moves the
// accumulator forward. A hang or many iterations means an upstream bad dt.
// Callers: Server_PhysicsUpdate (FUN_06d10320) and IServerImpl::Dock (0.2f).
// Returns the number of step iterations, a port diagnostic; retail returns nothing.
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

            // Every FUN_06cf4f40 call gets the block at +0xe8 as the deferred list.
            CObjectList* const deferred = &this->m_Deferred;
            m_Ships.Tick(curStep, deferred);
            m_GuidedMunitions.Tick(curStep, deferred);

            UpdateNearShips(curStep);

            m_Loot.Tick(curStep, deferred);
            m_Beams.Tick(curStep, deferred);
            m_Mines.Tick(curStep, deferred);
            m_CounterMeasures.Tick(curStep, deferred);

            // COMMON.DLL::CmnAsteroid::Update (cdecl): StarSystem is the IObjDB it walks.
            CmnAsteroid::Update(this, curStep);

            // FUN_06d03480: runs FUN_06d04480 on each field of this system's entry in the
            // SrvAsteroid::SrvAsteroidSystem map at DAT_06d8d980 (SrvAsteroid.cpp).
            SrvAsteroid::SrvAsteroid_UpdateSystem(this);

            m_MedAsteroids.Tick(curStep, deferred);

            // (a) Drain the deferred block, which the passes above fill with the objects
            // whose update() answered false. The node removed is always the head, so the
            // next traverse starts from the head again.
            {
                SystemListNode* it = nullptr;
                while (deferred->Traverse(it, true))
                {
                    CSrvGameObject* const data = it->data;
                    if (data != nullptr)
                    {
                        // The deleting destructor through the CBase sub-object.
                        delete static_cast<CBase*>(data);
                    }
                    it->data = nullptr;
                    deferred->Remove(it);
                }
            }

            // (b) The dock queue at +0x14 (StarSystem.h, SystemDockNode), skipped while
            // empty.
            if (m_DockQueueSize != 0)
            {
                // The players whose ships land this step.
                std::list<unsigned int> landed;

                // The end test re-reads the head every pass.
                SystemDockNode* node = m_DockQueueHead->next;
                while (node != m_DockQueueHead)
                {
                    CSrvGameObject* const obj = SystemDockEntry::WatchedObject(node->entry.m_Object);
                    CSrvGameObject* const dockTarget = SystemDockEntry::WatchedObject(node->entry.m_Target);

                    // The target's id, but only when its CEqObj has no DockingBaseId
                    // (+0x160). Retail reads +0x160 without a null test on the narrowed
                    // CEqObj; every producer passes a CEqObj-backed wrapper or no target.
                    unsigned int targetID = 0;
                    if (dockTarget != nullptr)
                    {
                        CObject* const targetObject = dockTarget->m_Object;
                        CEqObj* targetEq = ObjectCast<CEqObj>(targetObject, CObject::CLASS_EQ_OBJ);
                        if (targetEq->m_DockingBaseID == 0)
                            targetID = dockTarget->GetID();
                    }

                    if (node->entry.m_Land)
                    {
                        // Every player in the system is told (FLPACKET_SERVER_LAND, and the
                        // multiplayer autosave of the owner's slot). ObjId is re-read for
                        // each view.
                        SystemPlayerNode* view = m_PlayerListHead->next;
                        while (view != m_PlayerListHead)
                        {
                            unsigned int objID = obj->GetID();
                            view->view.OnObjectLanded(&objID, &targetID,
                                                        &node->entry.m_BaseID);
                            view = view->next;
                        }

                        DockEventPayload event;
                        event.objectID = obj->GetID();
                        event.baseID = node->entry.m_BaseID;
                        event.targetID = targetID;
                        event.land = true;
                        Server_ControllerDispatch(0, pub::Controller::Message::Msg0x27, &event);

                        // CSimple::OwnerPlayer read without a null test.
                        unsigned int const owner = obj->Csimple()->m_OwnerPlayer;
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
                        DockEventPayload event;
                        event.objectID = obj->GetID();
                        event.baseID = node->entry.m_BaseID;
                        event.targetID = targetID;
                        event.land = false;
                        Server_ControllerDispatch(0, pub::Controller::Message::Msg0x27, &event);
                    }

                    node = node->next;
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
                SystemDockNode* const dockHead = m_DockQueueHead;
                EraseDocks(dockHead->next, dockHead);   // FUN_06d0f410
            }

            // Multiplayer only, and only while the system has players. SinglePlayer() is
            // called again here, not reused from the clamp.
            if (!SinglePlayer() && m_PlayerListSize != 0)
            {
                // CBeam::move is called even when the node does not narrow to a CBeam --
                // retail has no test, so every object on this block is a beam there.
                SystemListNode* beamNode = nullptr;
                while (m_Beams.Traverse(beamNode, true))
                {
                    CSrvGameObject* const beamWrapper = beamNode->data;
                    CObject* const beamObject =
                        (beamWrapper != nullptr) ? beamWrapper->m_Object : nullptr;
                    CBeam* beam = ObjectCast<CBeam>(beamObject, CObject::CLASS_BEAM);
                    beam->Move(curStep);
                }

                PhySys::Update(m_SystemInfo->m_NicknameID, curStep);

                ProcessCollisions();
            }

            if (target - accum < (double)curStep)
                curStep = (float)(target - accum);
        } while (accum < target);
    }

    // After the step loop (or the skip): every player view gets FUN_06cf53e0 with the
    // original dt as a double.
    if (m_PlayerListSize != 0)
    {
        for (SystemPlayerNode* node = m_PlayerListHead->next;
             node != m_PlayerListHead; node = node->next)
        {
            node->view.Update(target);
        }
    }

    SendChangedAffiliations();

    return iterations;
}

// StarSystem::FindSolar -- retail FUN_06d0c7e0. See StarSystem.h.
CSrvGameObject* CStarSystem::FindSolar(unsigned int const* nicknameID) const
{
    CSrvGameObject* found = nullptr;
    SystemListNode* node = nullptr;
    for (;;) {
        node = (node == nullptr) ? m_Solars.m_Head : node->next;
        if (node == nullptr || found != nullptr)
            break;
        CSrvGameObject* const obj = node->data;
        CObject* const raw = const_cast<CObject*>(obj->Cobject());
        CSolar* solar = ObjectCast<CSolar>(raw, CObject::CLASS_SOLAR);
        // Retail reads the nickname even off the zeroed pointer; the solar list never
        // holds anything else.
        if (solar->m_Nickname.m_ID == *nicknameID)
            found = obj;
    }
    return found;
}

// FUN_06d0c840: the lists in retail's order, first hit wins. Beams (+0x84) is not searched.
CSrvGameObject* CStarSystem::FindObject(unsigned int id)
{
    if ((id & 0x3fffffff) == 0)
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
    return (node != nullptr) ? node->data : nullptr;
}

// FUN_06d0c8d0: a mask of -1 searches everything; otherwise the FIRST matching test picks
// one list.
CSrvGameObject* CStarSystem::FindObject(unsigned int id, unsigned int typeMask)
{
    if ((id & 0x3fffffff) == 0)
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
    return (node != nullptr) ? node->data : nullptr;
}

// Slot 1 -- LAB_06d0dd40, a tail jump into FindObject.
IObjRW* __thiscall CStarSystem::FindByID(unsigned const* objectID)
{
    return FindObject(*objectID);
}

// The two passes retail runs over each list: pass 1 deletes every non-null Data (without
// clearing it), pass 2 frees the nodes and zeroes Head/Tail.
static void StarSystem_DeleteBlock(CObjectList& list)
{
    SystemListNode* node = nullptr;
    for (;;) {
        node = (node == nullptr) ? list.m_Head : node->next;
        if (node == nullptr)
            break;
        if (node->data != nullptr)
            StarSystem_DeleteObject(node->data);
    }

    node = list.m_Head;
    while (node != nullptr) {
        SystemListNode* const current = node;
        node = node->next;
        list.FreeNode(current);
    }
    list.m_Tail = nullptr;
    list.m_Head = nullptr;
}

void CStarSystem::Unload()
{
    // FUN_06d0f390: erase the whole player list (each view destroyed in place, flag 0).
    SystemPlayerNode* const sentinel = m_PlayerListHead;
    SystemPlayerNode* view = sentinel->next;
    while (view != sentinel) {
        SystemPlayerNode* const node = view;
        view = view->next;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        CObserver* const element = &node->view;
        element->~CObserver();
        ::operator delete(node);
        --m_PlayerListSize;
    }

    // Six lists in retail's order.
    StarSystem_DeleteBlock(m_Ships);           // +0x34
    StarSystem_DeleteBlock(m_Loot);            // +0x48
    StarSystem_DeleteBlock(m_GuidedMunitions); // +0x70
    StarSystem_DeleteBlock(m_Beams);           // +0x84
    StarSystem_DeleteBlock(m_Mines);           // +0x98
    StarSystem_DeleteBlock(m_CounterMeasures); // +0xac

    // +0xe8: a forward traverse deleting every non-null Data, then MetaList::free.
    {
        SystemListNode* node = nullptr;
        while (m_Deferred.Traverse(node, true)) {
            if (node->data != nullptr)
                StarSystem_DeleteObject(node->data);
        }
        m_Deferred.Free();
    }

    // FUN_06d07570: the solars, then the partition.
    StarSystem_DeleteBlock(m_Solars);
    if (m_Spatial != nullptr) {
        FreeSpatial(m_Spatial);
        m_Spatial = nullptr;
    }

    // FUN_06d075f0: drop one reference on the asteroid system (result dropped), then the
    // asteroid objects.
    unsigned int const systemID = m_SystemInfo->m_NicknameID;
    SrvAsteroid::SrvAsteroid_UnloadSystem(systemID);
    CmnAsteroid::Unload(systemID);
    StarSystem_DeleteBlock(m_MedAsteroids);

    // FUN_06d0f2f0: clear the 0xC-byte POD vector.
    m_VectorEnd = m_VectorBegin;

    PhySys::Shutdown(m_SystemInfo->m_NicknameID);
}

// FUN_06d0f410. See StarSystem.h.
SystemDockNode* CStarSystem::EraseDocks(SystemDockNode* first, SystemDockNode* last)
{
    while (first != last) {
        SystemDockNode* const node = first;
        first = first->next;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        node->entry.~SystemDockEntry();             // FUN_06d0d4a0
        ::operator delete(node);
        --m_DockQueueSize;
    }
    return first;
}

// FUN_06d0fb40 -- SysDB initialization: a StarSystem per Universe system, inserted as a
// copy of a temporary and then init()ed (FUN_06d06ea0). The map holds the COPY, so every
// entry's ObjectLists have m_UseHeap = 0 (StarSystem.h). No "already initialised" latch,
// as in retail; its only caller runs once per server startup.
void SysDB_Initialize() {

    Universe::ISystem* sys = Universe::GetFirstSystem();
    while (sys != nullptr) {
        unsigned int const sysID = sys->m_NicknameID;
        CStarSystem temp;
        std::pair<SysDB::SysMapType::iterator, bool> const inserted =
            SysDB::g_SysMap.insert(SysDB::SysMapType::value_type(sysID, temp));
        inserted.first->second.Init(sys->m_NicknameID);

        sys = Universe::GetNextSystem();
    }
}

// FUN_06d10030 (the map pair's destructor inlines it). The ObjectLists' own destructors run
// afterwards in member order. Nothing deletes the objects the lists point at, and the
// partition is not freed here: unload() does both.
CStarSystem::~CStarSystem()
{
    ::operator delete(m_VectorBegin);
    m_VectorBegin = nullptr;
    m_VectorEnd = nullptr;
    m_VectorCapacity = nullptr;

    SystemDockNode* const dockHead = m_DockQueueHead;
    EraseDocks(dockHead->next, dockHead);
    ::operator delete(m_DockQueueHead);
    m_DockQueueHead = nullptr;
    m_DockQueueSize = 0;

    // FUN_06d0f230.
    SystemPlayerNode* const sentinel = m_PlayerListHead;
    SystemPlayerNode* node = sentinel->next;
    while (node != sentinel) {
        SystemPlayerNode* const current = node;
        node = node->next;
        current->prev->next = current->next;
        current->next->prev = current->prev;
        CObserver* const element = &current->view;
        element->~CObserver();
        ::operator delete(current);
        --m_PlayerListSize;
    }
    ::operator delete(m_PlayerListHead);
    m_PlayerListHead = nullptr;
    m_PlayerListSize = 0;
    // The ten ObjectLists are destroyed after this body; retail runs them first. The
    // order is not observable: a list's destructor frees only its own nodes.
}

// FUN_06d10200 -- SysDB teardown, called only by Server_CleanupPhysics (FUN_06cffff0):
// StarSystem::shutdown (FUN_06d07130) on every loaded system, then the inlined
// map erase(begin, end), i.e. ~StarSystem (FUN_06d10030) per node. (FUN_06d0fa60 is
// SysMap's atexit destructor, not this.)
void SysDB_Shutdown() {
    for (SysDB::SysMapType::iterator it = SysDB::g_SysMap.begin();
         it != SysDB::g_SysMap.end(); ++it) {
        if (it->second.m_Loaded != 0)
            it->second.Shutdown();
    }
    SysDB::g_SysMap.clear();
}

// FUN_06d10320 (cdecl) -- the per-frame walk. Outside single player AnimDB::Update runs
// first. A function-local static vector (DAT_06d8da18) remembers the systems already
// stepped this frame; every active player's system is stepped once, with no loaded test
// and no cap, as in retail (retail's redundant third find has no effect). The vector is
// emptied, its storage kept.
void Server_StepSystems(float dt) {
    if (!SinglePlayer())
        AnimDB::Update(dt);

    static std::vector<unsigned int> steppedSystems;

    PlayerData* player = g_Players.TraverseActive(nullptr);
    while (player != nullptr)
    {
        const unsigned int sysID = player->GetSystemID();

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

// FUN_06d10520; FUN_06d11330 inlines the same body for the map node. Both player views and
// dock entries are copied; the partition POINTER is shared; the vector is copied with a
// block allocated even for 0 elements; the ten ObjectLists come out EMPTY with m_UseHeap = 0
// (nothing of Other's is copied).
CStarSystem::CStarSystem(CStarSystem const& other)
    : IObjDB(),
      m_SystemInfo(other.m_SystemInfo),
      m_ListAlloc(other.m_ListAlloc),
      m_PlayerListHead(StarSystem_NewPlayerSentinel()),
      m_PlayerListSize(0),
      m_DockQueueAlloc(other.m_DockQueueAlloc),
      m_DockQueueHead(StarSystem_NewDockSentinel()),
      m_DockQueueSize(0),
      m_Spatial(other.m_Spatial),
      m_VectorAlloc(other.m_VectorAlloc),
      m_VectorBegin(nullptr),
      m_VectorEnd(nullptr),
      m_VectorCapacity(nullptr),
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
      m_Loaded(other.m_Loaded)
{

    // FUN_06d109c0: push_back of a copy of every player view.
    {
        SystemPlayerNode* const end = m_PlayerListHead;
        SystemPlayerNode* const srcEnd = other.m_PlayerListHead;
        for (SystemPlayerNode* src = srcEnd->next; src != srcEnd; src = src->next) {
            SystemPlayerNode* const node =
                static_cast<SystemPlayerNode*>(::operator new(sizeof(SystemPlayerNode)));
            node->next = end;
            node->prev = (end->prev != nullptr) ? end->prev : node;
            end->prev = node;
            node->prev->next = node;
            ::new (static_cast<void*>(&node->view)) CObserver(src->view);   // FUN_06d0f6d0
            ++m_PlayerListSize;
        }
    }

    // FUN_06d10a30: the same for the dock queue (FUN_06d0f830 copies each entry).
    {
        SystemDockNode* const end = m_DockQueueHead;
        SystemDockNode* const srcEnd = other.m_DockQueueHead;
        for (SystemDockNode* src = srcEnd->next; src != srcEnd; src = src->next) {
            SystemDockNode* const node =
                static_cast<SystemDockNode*>(::operator new(sizeof(SystemDockNode)));
            node->next = end;
            node->prev = (end->prev != nullptr) ? end->prev : node;
            end->prev = node;
            node->prev->next = node;
            ::new (static_cast<void*>(&node->entry)) SystemDockEntry(src->entry);
            ++m_DockQueueSize;
        }
    }

    // The 0xC-byte-element vector.
    int count = 0;
    if (other.m_VectorBegin != nullptr) {
        count = (int)(
            (static_cast<char const*>(other.m_VectorEnd) -
             static_cast<char const*>(other.m_VectorBegin)) / 0xC);
    }
    if (count < 0)
        count = 0;
    m_VectorBegin = ::operator new((size_t)count * 0xC);
    size_t const bytes = (size_t)(
        static_cast<char const*>(other.m_VectorEnd) - static_cast<char const*>(other.m_VectorBegin));
    if (bytes != 0)
        memcpy(m_VectorBegin, other.m_VectorBegin, bytes);
    m_VectorEnd = static_cast<char*>(m_VectorBegin) + bytes;
    m_VectorCapacity = m_VectorEnd;
}

// ===========================================================================
// Retail Server.dll data exports
// ===========================================================================

// SysDB::SysMap -- RVA 0xADA2C, export ordinal 460: THE system table.
namespace SysDB {
    SysMapType g_SysMap;
}
