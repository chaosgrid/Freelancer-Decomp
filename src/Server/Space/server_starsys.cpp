// StarSystem, the server's runtime star system: loading its solars, adding and removing
// players and ships, creating loot, mines, countermeasures, guided missiles and bullets,
// the per-frame update, docking and launching, collisions and damage, tradelane and equipment
// notifications, and comms.
//
// Retail: Server.dll, class StarSystem.

#include "../../include/server_pub.h"
#include "../../include/common_net.h"
#include "../../include/common_physys.h"
#include "../../include/ivp/ivp_real_object.h" // IVP_Real_Object +0x1c/+0xa4 (StarSystem_MPCollisionFilter)
#include "../../include/common_cequip.h" // TractorArm
#include "../../include/common_casteroid.h" // CmnAsteroid::CAsteroidSystem (SrvAsteroidSystem AddRef/Release/get_sys_id)
#include "../../include/common_id.h"
#include "../../include/server_playerdata.h"
#include "../../include/common_ini.h"
#include "../../include/common_misc.h"
#include "../../include/common_universe.h"
#include "../../include/common_reputation.h"
#include "../../include/server_sysdb.h"
#include "../../include/server_gameobject.h" // GameObject's +0x154..+0x160 slots (StarSystem::RemovePlayer/unload)
#include "../../include/common_cobjdb.h"  // IObjDB::GetZoneDB (SrvAsteroid_UpdateSystem, FUN_06d03480)
#include "../../include/DALib.h"          // DALib::g_Data (SrvAsteroid's GetFileSysPath calls)
#include "../../include/server_createinfo.h"
#include "../../include/rpc_iclient.h"
#include "../../include/rpc_iclient_args.h" // ServerSetReputationInfo / PayloadServerActivateObject (AddPlayer MP walk)
#include "../server_internal.h"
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
#include "../../include/server_iserverimpl.h"   // IServerImpl, Server
#include "../../include/server_controller.h"
#include "../../include/common_animdb.h"     // AnimDB::Update (FUN_06d10320)

// LAB_06d06a40 -- SrvTractor's vtable slot 0 (.rdata:06d65544).
void CSrvTractor::Notify(Event code, void* param)
{
    // Event 0x18: TractorArm::Update's consume timer ran out; Param is the TractorArm.
    if (code == TRACTOR_ARM_ACQUIRE_TIME_UP)
    {
        CLoot* const target = static_cast<TractorArm*>(param)->GetTarget();
        if (target != nullptr)
        {
            // The owner's CShip, not null-tested before the call.
            CObject* const raw = (m_Owner != nullptr) ? m_Owner->m_Object : nullptr;
            CShip* const shipCobj = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);

            int const space = shipCobj->GetSpaceForCargoType(target->m_ContentsArch);
            if (space != 0)
            {
                // The mask only matches Loot::GetTypeBits.
                CSrvGameObject* const lootObj = m_Owner->m_OwnerSystem->FindObject(target->m_ID, OBJ_LOOT);
                if (lootObj != nullptr && !lootObj->IsDestroyed())
                {
                    m_Owner->m_OwnerSystem->TractorLoot(static_cast<CSrvLoot*>(lootObj), m_Owner,
                                                     (unsigned int)space, m_Equip->m_ID);
                }
            }
        }
    }

    // Always the base body.
    CServerEquip::Notify(code, param);
}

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
    Pad1[0] = Pad1[1] = Pad1[2] = 0;
    Pad2[0] = Pad2[1] = Pad2[2] = 0;
    Pad3[0] = Pad3[1] = Pad3[2] = 0;
    Pad4[0] = Pad4[1] = Pad4[2] = 0;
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

// StarSystem::load -- retail FUN_06d06ed0, a thiscall with no stack arguments (Ghidra's
// void(void) is wrong). See server_sysdb.h.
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

// FUN_06d07130. See server_sysdb.h.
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

// StarSystem::LoadSolars -- retail FUN_06d07170. See server_sysdb.h.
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

// StarSystem::AddPlayer -- retail FUN_06d07e20. See server_sysdb.h.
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
        int const playerRep = g_Players[sessionID].m_RepVibe;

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
        // The element is embedded IN the node at +0x08 (a LEA, despite Ghidra's
        // rendering); retail calls its scalar deleting destructor with 0 -- destroy in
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

// StarSystem::PlayerSwitchedOut -- retail FUN_06d087f0. See server_sysdb.h.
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

// FUN_06d08940. See server_sysdb.h.
bool CStarSystem::RemoveSolar(CSrvGameObject* obj)
{
    unsigned int const objID = obj->GetID();
    Server_LookupCacheForget(objID);

    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Solars.m_Head : node->next;
        if (node == nullptr)
            return false;
        if (node->data == obj)
            break;
    }

    m_Solars.Remove(node);

    // Out of the BSP the load pass bulk-added it to.
    ISpatialPartition* const bucket = GetBucket(0xfdff);
    if (bucket != nullptr)
    {
        bucket->Remove(static_cast<IObjRW*>(obj));
    }

    // Onto the Deferred list (+0xe8).
    m_Deferred.Append(obj);
    return true;
}

// StarSystem::CreateLoot -- retail FUN_06d08a40.
void CStarSystem::CreateLoot(unsigned int sourceObjID, int mode, FLootRecord const* records, int count)
{
    ServerLootDesc* const items =
        static_cast<ServerLootDesc*>(operator new((size_t)count * sizeof(ServerLootDesc)));
    for (int index = 0; index < count; ++index)
        items[index].Init();

    // The CREATELOOT request every player view gets at the end.
    ServerCreateLootRequest request = {};
    request.ownerID = sourceObjID;
    request.kind = (unsigned int)mode;
    request.markedBy = 0;
    request.temporary = 0;
    request.items = items;
    request.count = (unsigned char)count;

    std::vector<CSrvGameObject*> spawned;

    // An unsigned test: nothing to spawn skips straight to the player walk (which still
    // runs).
    if ((unsigned int)count != 0) {
        spawned.reserve((size_t)(count >= 0 ? count : 0));

        FLootRecord const* record = records;
        ServerLootDesc* item = items;
        for (unsigned int left = (unsigned int)count; left != 0; --left) {
            ::CSrvLoot* const obj = new ::CSrvLoot();

            // The result is not tested.
            obj->Create(const_cast<Archetype::CEquipmentArchetype*>(record->arch));

            CLoot* const lootObject = obj->Cloot();

            // FUN_06d08e20's defaults come from the member initialisers.
            CLoot::CreateParms parms;
            parms.Pad58 = 0;
            parms.id = record->id;
            parms.objDB = this;
            parms.hitPts = record->hitPts;
            parms.pos = record->position;
            parms.ownerPlayer = 0;
            parms.orient = record->orientation;
            parms.velocity = record->velocity;
            parms.angularVelocity = record->angularVelocity;
            parms.ownerID = sourceObjID;
            parms.units = (unsigned int)record->count;
            parms.nameID = (int)record->nameID;
            parms.contentsArch = record->contentsArch;
            parms.temporary = record->mission != 0;
            parms.contentsHitPts = record->contentsHitPts;
            parms.canAITractor = record->canAITractor != 0;

            lootObject->Init(parms);

            if ((record->markForPlayer & 0x3fffffff) != 0)
                obj->MarkForPlayer(record->markForPlayer, 1);

            obj->EnterSystem(this, nullptr);

            m_Loot.Append(obj);

            spawned.push_back(obj);

            // Controller message 0x2b. The field names are what the stores say; retail
            // names none.
            struct ControllerMsg2B {
                unsigned int lootID;
                unsigned int sourceObjID;
                unsigned int goodID;
                int count;
            } msg;
            msg.lootID = parms.id;
            msg.sourceObjID = sourceObjID;
            msg.goodID = Arch2Good(record->contentsArch->GetID());
            msg.count = record->count;
            Server_ControllerDispatch(0, pub::Controller::Message::LOOT_SPAWNED, &msg);

            ServerLootDescFill(item, lootObject);                  // FUN_06d07b90

            ++item;
            ++record;
        }
    }

    SystemPlayerNode* node = m_PlayerListHead->next;
    while (node != m_PlayerListHead) {
        CSrvGameObject* const* const first = spawned.empty() ? nullptr : &spawned[0];
        CSrvGameObject* const* const last = first + spawned.size();
        node->view.CreateLootForPlayer(&request, first, last);
        node = node->next;
    }

    operator delete(items);
}

// FUN_06d08e80 -- ServerLootDesc's constructor. Position, orientation, velocity and +0x47
// are left alone.
void ServerLootDesc::Init()
{
    m_LootID = 0;
    m_ContentsNickname = 0;
    m_ContentsHitPts = 0.0f;
    m_Units = 0;
    m_ContainerNickname = 0;
    m_HitPts = 0.0f;
    m_NameOverride = 0;
    Field_0x44 = 1;
    m_Temporary = 0;
    m_MarkedBy = 0;
}

// StarSystem::CreateMine -- retail FUN_06d08ef0. One mine per launch record, from
// SrvMineDropper::launch.
void CStarSystem::CreateMine(ServerLaunchRecord const& rec)
{
    FLIDMaker* const maker = FLIDMaker::GetInstance();
    if (maker == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x3aa,
              "Failed to get instance of global ID maker.\n");
        return;
    }

    ::CSrvMine* const obj = new ::CSrvMine();                               // FUN_06cf3330

    Archetype::CEquipmentArchetype* const arch = const_cast<Archetype::CEquipmentArchetype*>(rec.arch);
    arch->Load();
    obj->Create(arch);
    arch->Release();

    CMine* const mineObject = obj->Cmine();

    // FUN_06d08e20's defaults are the member initialisers.
    CMine::CreateParms parms;

    parms.id = maker->AllocateObjectID();
    if ((parms.id & 0x3fffffff) == 0)
    {
        // The mine wrapper built above is neither entered nor freed (retail).
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x3c2,
              "Failed to allocate valid ID for new mine.\n");
        return;
    }

    parms.objDB = this;
    parms.ownerPlayer = 0;
    parms.pos = rec.position;
    parms.orient = rec.orientation;
    parms.velocity = rec.velocity;

    // random_inside_sphere(|Velocity|). x87: (x*x + y*y) + z*z at double precision, the
    // root passed as a float.
    double lengthSq = (double)rec.velocity.x * (double)rec.velocity.x +
                      (double)rec.velocity.y * (double)rec.velocity.y;
    lengthSq += (double)rec.velocity.z * (double)rec.velocity.z;
    float const speed = (float)std::sqrt(lengthSq);
    parms.angularVelocity = RandomInsideSphere(speed);
    parms.ownerID = rec.ownerID;

    mineObject->Init(parms);
    obj->EnterSystem(this, nullptr);
    obj->Arm();                                                     // FUN_06cf3560

    m_Mines.Append(obj);

    // The CREATEMINE record; every default of retail's inlined ctor but +0x44 is
    // overwritten.
    ServerCreateProjectileInfo info;
    info.objID = parms.id;
    info.archetypeNickname = arch->GetID();
    info.ownerID = rec.ownerID;
    info.subObjID = rec.equipID;
    info.Pad0e = 0;
    info.position = parms.pos;
    Server_MatrixToQuat(info.orientation, parms.orient);
    info.velocity = parms.velocity;
    info.angularVelocity = parms.angularVelocity;
    info.ownerPlayer = 0;

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
        player->view.CreateMineForPlayer(&info, obj);
}

SrvAsteroid::CSrvMedMine* CStarSystem::CreateMedMine(unsigned int const& objID)
{
    SrvAsteroid::CSrvMedMine* const obj = new SrvAsteroid::CSrvMedMine();
    m_MedAsteroids.Append(obj);
    obj->Find(objID);
    obj->EnterSystem(this, nullptr);
    return obj;
}

// StarSystem::SendMineExplosion -- retail FUN_06d09270, on a local copy of the record.
void CStarSystem::SendMineExplosion(MineExplosion const& rec)
{
    MineExplosion local = rec;
    SystemPlayerNode* node = m_PlayerListHead->next;
    while (node != m_PlayerListHead) {
        node->view.SendMineExplosion(&local);
        node = node->next;
    }
}

// StarSystem::CreateCounterMeasure -- retail FUN_06d092c0, from
// SrvCounterMeasureDropper::launch. CreateMine's body with different FDUMP lines (the id
// text still says "new mine", retail's string), the (& 0x17) narrowing, DivertMissiles
// after EnterSystem, m_CounterMeasures, and the countermeasure notifier.
void CStarSystem::CreateCounterMeasure(ServerLaunchRecord const& rec)
{
    FLIDMaker* const maker = FLIDMaker::GetInstance();
    if (maker == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x401,
              "Failed to get instance of global ID maker.\n");
        return;
    }

    ::CSrvCounterMeasure* const obj = new ::CSrvCounterMeasure();          // FUN_06ce6170

    Archetype::CEquipmentArchetype* const arch = const_cast<Archetype::CEquipmentArchetype*>(rec.arch);
    arch->Load();
    obj->Create(arch);
    arch->Release();

    CCounterMeasure* const cmObject = obj->Ccountermeasure();

    CCounterMeasure::CreateParms parms;

    parms.id = maker->AllocateObjectID();
    if ((parms.id & 0x3fffffff) == 0)
    {
        // The wrapper built above is neither entered nor freed.
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x419,
              "Failed to allocate valid ID for new mine.\n");
        return;
    }

    parms.objDB = this;
    parms.ownerPlayer = 0;
    parms.pos = rec.position;
    parms.orient = rec.orientation;
    parms.velocity = rec.velocity;

    // As in CreateMine (x87, double precision).
    double lengthSq = (double)rec.velocity.x * (double)rec.velocity.x +
                      (double)rec.velocity.y * (double)rec.velocity.y;
    lengthSq += (double)rec.velocity.z * (double)rec.velocity.z;
    float const speed = (float)std::sqrt(lengthSq);
    parms.angularVelocity = RandomInsideSphere(speed);
    parms.ownerID = rec.ownerID;

    cmObject->Init(parms);
    obj->EnterSystem(this, nullptr);
    obj->DivertMissiles();                                         // FUN_06ce6300

    m_CounterMeasures.Append(obj);

    ServerCreateProjectileInfo info;
    info.objID = parms.id;
    info.archetypeNickname = arch->GetID();
    info.ownerID = rec.ownerID;
    info.subObjID = rec.equipID;
    info.Pad0e = 0;
    info.position = parms.pos;
    Server_MatrixToQuat(info.orientation, parms.orient);
    info.velocity = parms.velocity;
    info.angularVelocity = parms.angularVelocity;
    info.ownerPlayer = 0;

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
        player->view.CreateCounterForPlayer(&info, obj);
}

// StarSystem::CreateGuided -- retail FUN_06d09640, from SrvGun::LaunchGuided. Unlike
// CreateMine, the id is allocated and the target looked up BEFORE the wrapper is built.
void CStarSystem::CreateGuided(ServerLaunchRecord const& rec)
{
    FLIDMaker* const maker = FLIDMaker::GetInstance();
    if (maker == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x446,
              "Failed to get instance of global ID maker.\n");
        return;
    }

    unsigned int const id = maker->AllocateObjectID();
    if ((id & 0x3fffffff) == 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x44d,
              "Failed to allocate valid, dynamic ID for guided object.\n");
        return;
    }

    // The lock target.
    CSrvGameObject* const target = FindObject(rec.targetID);

    CSrvGuided* const obj = new CSrvGuided();                           // FUN_06cf3ce0

    Archetype::CEquipmentArchetype* const arch = const_cast<Archetype::CEquipmentArchetype*>(rec.arch);
    arch->Load();
    obj->Create(arch);
    arch->Release();

    CGuided* const guidedObject = obj->Cguided();

    CGuided::CreateParms parms;
    parms.id = id;
    parms.objDB = this;
    parms.ownerPlayer = 0;
    parms.pos = rec.position;
    parms.orient = rec.orientation;
    parms.velocity = rec.velocity;
    parms.ownerID = rec.ownerID;
    parms.target = static_cast<IObjRW*>(target);
    parms.subTarget = rec.targetSubID;

    guidedObject->Init(parms);

    m_GuidedMunitions.Append(obj);

    obj->EnterSystem(this, nullptr);
    obj->Arm();

    std::vector<CSrvGameObject*> spawned;
    spawned.push_back(obj);

    ServerCreateGuidedInfo info;
    info.objID = parms.id;
    info.position = parms.pos;
    Server_MatrixToQuat(info.orientation, parms.orient);
    info.targetID = rec.targetID;
    info.targetSubObjID = rec.targetSubID;
    info.Pad26 = 0;
    info.archetypeNickname = arch->GetID();
    info.ownerPlayer = 0;
    info.ownerID = rec.ownerID;
    info.subObjID = rec.equipID;
    info.Pad36 = 0;

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        CSrvGameObject* const* const first = &spawned[0];
        player->view.CreateGuidedForPlayer(&info, first, first + spawned.size());
    }

    // A live CEqObj target with a behavior interface hears of the incoming missile (event 6,
    // {owner id, missile id}).
    if (target == nullptr || target->IsDestroyed())
        return;

    CObject* const raw = target->m_Object;
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
        return;

    IBehaviorManager* const behavior = static_cast<CEqObj*>(raw)->GetBehaviorInterface();
    if (behavior == nullptr)
        return;

    BehaviorMissileLaunchedEvent missileBlock;
    missileBlock.ownerID = rec.ownerID;
    missileBlock.missileID = id;
    BehaviorManagerEvent missileEvent;
    missileEvent.type = BehaviorManagerEvent::EVENT_MISSILE_LAUNCHED;
    missileEvent.data = &missileBlock;
    behavior->OnEvent(&missileEvent);
}

// StarSystem::CreateBullet -- retail FUN_06d099e0, one gun round from
// SrvGun::LaunchBullets. No player view or controller hears of it here: the client builds
// its own rounds from the FIREWEAPON notify (FUN_06d0e2e0).
void CStarSystem::CreateBullet(ServerBulletRecord const& rec)
{
    CSrvBullet* const obj = new CSrvBullet();

    Archetype::CMunitionArchetype* const arch = const_cast<Archetype::CMunitionArchetype*>(rec.arch);
    arch->Load();
    obj->Create(arch);                                              // FUN_06cf4d40
    arch->Release();

    CBeam* const beam = obj->Cbeam();

    // Every field is written here; retail inlines the ctor away.
    CProjectile::CreateParms parms;
    parms.id = 0;
    parms.objDB = this;
    parms.ownerPlayer = 0;
    parms.hitPts = -1.0f;
    parms.pos = rec.position;
    parms.orient = rec.orientation;
    parms.velocity = rec.velocity;
    parms.angularVelocity = Vector{0.0f, 0.0f, 0.0f};
    parms.Pad58 = 0;
    parms.ownerID = rec.ownerID;
    // Rec.EquipId is not read.

    beam->Init(parms);
    obj->EnterSystem(this, nullptr);

    m_Beams.Append(obj);
}

// StarSystem::CreateMedAsteroid / CreateMedMine -- retail FUN_06d09bb0 / FUN_06d09c80.
// See server_sysdb.h. No test of find()'s answer: the object is entered either way.
SrvAsteroid::CSrvMedAsteroid* CStarSystem::CreateMedAsteroid(unsigned int const& objID)
{
    SrvAsteroid::CSrvMedAsteroid* const obj = new SrvAsteroid::CSrvMedAsteroid();
    m_MedAsteroids.Append(obj);
    obj->Find(objID);
    obj->EnterSystem(this, nullptr);
    return obj;
}

// StarSystem::LoadObject -- retail FUN_06d09d60. See server_sysdb.h.
// Retail inlines the CreateParms ctor and dtor. Fields the inlined ctor leaves alone are
// zeroed here (retail leaves stack garbage for CSolar::ReadObj to overwrite).
// ContinualAnims (+0xe4) is filled by ReadObj, one name per "anim" key, and freed by the
// parms' destructor after CSolar::init.
CSrvGameObject* CStarSystem::LoadObject(INIReader& reader)
{
    CSolar::CreateParms parms;
    parms.Pad58 = 0;
    parms.dockingBaseID = 0;
    parms.vibeID = 0;
    parms.spaceCostume.m_PartIDs[0] = 0;                             // FUN_06d0a060
    parms.spaceCostume.m_PartIDs[1] = 0;
    parms.spaceCostume.m_PartIDs[2] = 0;
    parms.spaceCostume.m_PartIDs[3] = 0;
    for (int index = 0; index < 8; ++index)
        parms.spaceCostume.m_AccessoryIDs[index] = 0;
    parms.spaceCostume.m_AccessoryCount = 0;
    parms.voiceID = 0;
    parms.nicknameSrc.m_ID = 0;                                      // ID_String::clear
    parms.visitValue = 0;
    parms.parentNicknameID = 0;                                    // ID_String::clear
    parms.destructible = 0;
    parms.dynamic = 0;
    parms.destSystem = 0;
    parms.destGateID = 0;                                          // ID_String::clear
    parms.prevRing = 0;
    parms.nextRing = 0;
    parms.tradelaneSpaceNameID = 0;
    parms.atmosphereRange = 0.0f;
    parms.dockWithBaseID = 0;

    // The bool result is not read.
    Archetype::CSolarArchetype* arch = nullptr;
    CSolar::ReadObj(reader, arch, parms);
    // Set after ReadObj and before the archetype test; CSolar::init's connect() hands it to
    // init_physics.
    parms.objDB = this;

    ::CSrvSolar* wrapper = nullptr;
    if (arch == nullptr)
        return wrapper;

    arch->Load();
    wrapper = new ::CSrvSolar();                                   // FUN_06d02b70
    wrapper->Create(arch);
    wrapper->Csolar()->Init(parms);

    m_Solars.Append(wrapper);

    arch->Release();
    wrapper->EnterSystem(this, nullptr);
    wrapper->CheckFuses();

    return wrapper;
}

// StarSystem::CreateSolar -- retail FUN_06d0a200. See server_sysdb.h.
::CSrvSolar* CStarSystem::CreateSolar(CSolarCreateInfo& req)
{
    ::CSrvSolar* const wrapper = new ::CSrvSolar();

    // No null test on the archetype.
    Archetype::CSolarArchetype* const arch = Archetype::GetSolar(req.m_ArchetypeNickname);
    arch->Load();
    wrapper->Create(arch);
    arch->Release();

    CObject* const raw = wrapper->m_Object;
    CSolar* const cs = ObjectCast<CSolar>(raw, CObject::CLASS_SOLAR);

    // FUN_06d0a770's values: VibeId -1, the accessory ids (+0x74..+0x93) not written.
    CSolar::CreateParms parms;
    parms.Pad58 = 0;
    parms.dockingBaseID = 0;
    parms.vibeID = 0xffffffff;
    parms.spaceCostume.m_PartIDs[0] = 0;
    parms.spaceCostume.m_PartIDs[1] = 0;
    parms.spaceCostume.m_PartIDs[2] = 0;
    parms.spaceCostume.m_PartIDs[3] = 0;
    parms.spaceCostume.m_AccessoryCount = 0;
    parms.voiceID = 0;

    parms.nicknameSrc.Clear();
    parms.visitValue = 0;
    reinterpret_cast<IDString&>(parms.parentNicknameID).Clear();
    parms.destructible = 0;
    parms.dynamic = 0;
    parms.destSystem = 0;
    reinterpret_cast<IDString&>(parms.destGateID).Clear();
    parms.prevRing = 0;
    parms.nextRing = 0;
    parms.tradelaneSpaceNameID = 0;
    parms.atmosphereRange = 0.0f;
    parms.dockWithBaseID = 0;

    parms.hitPts = (float)req.m_HitPts;
    parms.id = req.m_ObjID;
    parms.objDB = this;
    parms.pos = req.m_Position;
    parms.ownerPlayer = 0;
    Server_QuatToMatrix(parms.orient, req.m_Orientation);            // DAT_06d8da08 vt +0x54

    // Req.DockingBaseId feeds both DockingBaseId and dockWithBaseID.
    parms.visitValue = req.m_VisitValue;
    parms.dockingBaseID = req.m_DockingBaseID;
    parms.dockWithBaseID = req.m_DockingBaseID;
    parms.vibeID = (unsigned int)req.m_VibeGroupID;
    parms.spaceCostume.m_PartIDs[0] = req.m_CostumeHead;
    parms.voiceID = req.m_VoiceID;
    parms.spaceCostume.m_PartIDs[1] = req.m_CostumeBody;
    parms.spaceCostume.m_PartIDs[2] = req.m_CostumeLeftHand;
    parms.spaceCostume.m_PartIDs[3] = req.m_CostumeRightHand;
    parms.spaceCostume.m_AccessoryCount = req.m_CostumeAccessoryCount;
    // Signed loop, no clamp to the 8 slots.
    for (int index = 0; index < (int)parms.spaceCostume.m_AccessoryCount; ++index)
        parms.spaceCostume.m_AccessoryIDs[index] = req.m_CostumeAccessory[index];

    // VC6's vector operator= into the still-empty Equipment: the reallocating branch for a
    // non-empty source. Loadout::Get's result is not tested.
    if (req.m_LoadoutID != 0)
    {
        Loadout::Map const* const map = Loadout::Get(req.m_LoadoutID);
        int const count = (int)map->items.size();
        if (count > 0)
        {
            EquipDesc* const block =
                static_cast<EquipDesc*>(::operator new((size_t)count * sizeof(EquipDesc)));
            EquipDesc* dest = block;
            for (int index = 0; index < count; ++index)
            {
                new (dest) EquipDesc(map->items[(size_t)index]);
                ++dest;
            }
            parms.equipment.m_Begin = block;
            parms.equipment.m_End = dest;
            parms.equipment.m_Cap = dest;
        }
    }
    parms.equipment.Append(req.m_Equipment);

    parms.archGroupDescs = req.m_CollisionGroups;

    parms.nicknameSrc = req.m_NicknameSrc;
    parms.destructible = 1;
    parms.dynamic = req.m_Dynamic;
    cs->Init(parms);

    if ((req.m_MarkPlayerID & 0x3fffffff) != 0)
        wrapper->MarkForPlayer(req.m_MarkPlayerID, 1);

    wrapper->EnterSystem(this, nullptr);
    wrapper->CheckFuses();

    m_Solars.Append(wrapper);

    // The spatial partition's single add, with the record load() bulk-adds.
    ISpatialPartition* const bucket = GetBucket(0xfdff);
    if (bucket != nullptr)
    {
        CObject* const bucketRaw = wrapper->m_Object;
        CSolar* const bucketSolar = ObjectCast<CSolar>(bucketRaw, CObject::CLASS_SOLAR);
        float const radius = bucketSolar->m_Radius;
        Vector const& position = wrapper->GetPosition();
        SpatialEntry entry;
        entry.position = position;
        entry.radius = radius;
        entry.object = static_cast<IObjRW*>(wrapper);
        bucket->Add(&entry);
    }

    cs->EnableCollisionsR(true);

    // Every player of this system; the request is patched per player.
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        req.m_MarkedBy = wrapper->IsMarkedBy(player->view.m_PlayerID) ? 1u : 0u;
        req.m_VibeOtherGroupID = g_Players[player->view.m_PlayerID].m_RepVibe;
        player->view.CreateSolarForPlayer(&req, wrapper);
    }

    return wrapper;
}

// StarSystem::CreateShip -- retail FUN_06d0a880. See server_sysdb.h.
::CSrvShip* CStarSystem::CreateShip(CShipCreateRequest const& req)
{
    ::CSrvShip* const wrapper = new ::CSrvShip();                           // FUN_06d00e80

    CShipCreateInfo copy(static_cast<CShipCreateInfo const&>(req));

    CShip* cs = nullptr;
    if (copy.m_OwnerPlayer != 0 && SinglePlayer())
    {
        // Single player: the client's own ship already exists; find it by the request's id
        // (not the copy's).
        wrapper->Find(req.m_ObjID);
        CObject* const raw = wrapper->m_Object;
        cs = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
    }
    else
    {
        // No null test on the archetype.
        Archetype::CShipArchetype* const arch = Archetype::GetShip(copy.m_ArchetypeNickname);
        arch->Load();
        wrapper->Create(arch);
        arch->Release();

        CObject* const raw = wrapper->m_Object;
        cs = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);

        // FUN_06d0a770's values (see CreateSolar), then the CShip tail. The CEqObj tail
        // +0xb8 .. +0xe4 is stack garbage in retail; CShip::init does not read it.
        CShip::CreateParms parms;
        parms.Pad58 = 0;
        parms.dockingBaseID = 0;
        parms.vibeID = 0xffffffff;
        parms.spaceCostume.m_PartIDs[0] = 0;
        parms.spaceCostume.m_PartIDs[1] = 0;
        parms.spaceCostume.m_PartIDs[2] = 0;
        parms.spaceCostume.m_PartIDs[3] = 0;
        parms.spaceCostume.m_AccessoryCount = 0;
        parms.voiceID = 0;
        parms.fieldE8 = 0;
        parms.groupNameID = 0;
        parms.rank = 0;
        parms.usingTradelane = 0;

        parms.hitPts = (float)copy.m_HitPts;
        parms.ownerPlayer = copy.m_OwnerPlayer;
        parms.id = copy.m_ObjID;
        parms.pos = copy.m_Position;
        parms.objDB = this;
        Server_QuatToMatrix(parms.orient, copy.m_Orientation);
        parms.velocity = copy.m_Velocity;
        parms.angularVelocity = copy.m_AngularVelocity;
        parms.vibeID = (unsigned int)copy.m_VibeGroupID;
        parms.usingTradelane = copy.m_UsingTradelane;
        parms.spaceCostume.m_PartIDs[0] = copy.m_CostumeHead;
        parms.voiceID = copy.m_VoiceID;
        parms.spaceCostume.m_PartIDs[3] = copy.m_CostumeRightHand;
        parms.rank = copy.m_ReputationRank;
        parms.spaceCostume.m_PartIDs[2] = copy.m_CostumeLeftHand;
        parms.spaceCostume.m_PartIDs[1] = copy.m_CostumeBody;
        parms.spaceCostume.m_AccessoryCount = copy.m_CostumeAccessoryCount;
        // Signed loop, no clamp to the 8 slots.
        for (int index = 0; index < (int)parms.spaceCostume.m_AccessoryCount; ++index)
            parms.spaceCostume.m_AccessoryIDs[index] = copy.m_CostumeAccessory[index];

        // As in CreateSolar; no test on Loadout::Get.
        if (copy.m_LoadoutID != 0)
        {
            Loadout::Map const* const map = Loadout::Get(copy.m_LoadoutID);
            int const count = (int)map->items.size();
            if (count > 0)
            {
                EquipDesc* const block =
                    static_cast<EquipDesc*>(::operator new((size_t)count * sizeof(EquipDesc)));
                EquipDesc* dest = block;
                for (int index = 0; index < count; ++index)
                {
                    new (dest) EquipDesc(map->items[(size_t)index]);
                    ++dest;
                }
                parms.equipment.m_Begin = block;
                parms.equipment.m_End = dest;
                parms.equipment.m_Cap = dest;
            }
        }
        parms.equipment.Append(copy.m_Equipment);

        parms.archGroupDescs = copy.m_CollisionGroups;

        parms.groupNameID = copy.m_GroupNameID;
        parms.dockingBaseID = copy.m_DockingBaseID;
        cs->Init(parms);

        // The owner's player group id into CShip::GroupId.
        if (copy.m_OwnerPlayer != 0)
        {
            CPlayerGroup* const group =
                g_Players[copy.m_OwnerPlayer].m_GroupPtr;
            if (group != nullptr)
            {
                unsigned int const groupID = group->GetID();
                cs->m_GroupID = groupID;
            }
        }
    }

    ::CSrvShip::EquipState state;
    state.equipIDs = req.m_EquipIDs;
    state.data = req.m_EquipStateData;

    if ((req.m_MarkPlayerID & 0x3fffffff) != 0)
        wrapper->MarkForPlayer(req.m_MarkPlayerID, 1);

    wrapper->EnterSystem(this, nullptr);
    wrapper->SetEquipState(state);                               // FUN_06d010e0

    m_Ships.Append(wrapper);

    if (!SinglePlayer() || copy.m_OwnerPlayer == 0)
        cs->EnableCollisionsR(true);

    // Every player of this system but the owner.
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        if (player->view.m_PlayerID == copy.m_OwnerPlayer)
            continue;
        copy.m_MarkedBy = wrapper->IsMarkedBy(player->view.m_PlayerID) ? 1u : 0u;
        player->view.CreateShipForPlayer(&copy, wrapper);
    }

    return wrapper;
}

// FUN_06d0b110 (thiscall on the StarSystem): every player but the owner (OwnerPlayer read
// with no null test on the narrowing).
void CStarSystem::SendRemoteCargoUpdate(CSrvGameObject* obj)
{
    for (SystemPlayerNode* node = m_PlayerListHead->next;
         node != m_PlayerListHead; node = node->next)
    {
        if (obj->Csimple()->m_OwnerPlayer != node->view.m_PlayerID)
            node->view.SendRemoteCargoUpdate(obj);
    }
}

// StarSystem::OnObjectDestroyed -- retail FUN_06d0b160. See server_sysdb.h.
void CStarSystem::OnObjectDestroyed(CSrvGameObject* obj, int kind)
{
    // No null test on Obj; OwnerPlayer read through the (& 3) narrowing unguarded.
    unsigned int const sessionID = obj->Csimple()->m_OwnerPlayer;

    if (sessionID != 0)
    {
        // Computed BEFORE the slot lookup.
        unsigned int const objID = obj->GetID();

        PlayerSlot* const slot = PlayerDB_GetPlayer(sessionID);

        // Only when the destroyed object IS the session's current ship.
        if (slot != nullptr && slot->m_ShipObjectID == objID)
        {
            slot->TerminateTrade();
            // Retail passes true (lost as `unaff_BL` in Ghidra): the partner's inbound
            // entry is dropped too.
            slot->CancelTradeRequest(/*bDropPartnerEntry*/true);
            // Only Kind == 1 zeroes the health.
            if (kind == DESTROY_FUSE)
                slot->SetRelativeHealth(0.0f, /*bNotify*/false);
            slot->m_ShipObjectID = 0;
            unsigned int payload[2];
            payload[0] = slot->m_SystemID;
            payload[1] = sessionID;
            Server_ControllerDispatch(0, pub::Controller::Message::SPACE_EXIT, payload);
        }
    }

    // Unconditionally, every player in this system is told. No null test on the sentinel
    // or a node.
    {
        for (SystemPlayerNode* node = m_PlayerListHead->next;
             node != m_PlayerListHead; node = node->next) {
            node->view.OnObjectDestroyed(obj, kind);
        }
    }
}

// StarSystem::explode -- retail FUN_06d0b260. See server_sysdb.h for the outline.
void CStarSystem::Explode(ExplosionDamageEvent const& blast)
{
    CSrvGameObject* const inflictor = FindObject(blast.inflictorID);

    // Up to 0x3c parts in the blast sphere.
    CObject* parts[0x3c];
    int const count = PhySys::FindSphereCollisions(m_SystemInfo->m_NicknameID, blast.position,
                                                   blast.explosion->m_Radius, parts, 0x3c);

    // Reserve only for a non-zero count; a negative count clamps to 0.
    std::vector<CObject*> roots;
    if (count != 0)
        roots.reserve(count < 0 ? 0 : (size_t)count);

    // Parts of the skipped collision group are left out; the rest go in by root.
    for (int index = 0; index < count; ++index) {
        char const* const group = PhySys::GetCollisionGroup(parts[index]);
        if (blast.skipCollisionGroup != nullptr && group != nullptr &&
            _stricmp(blast.skipCollisionGroup, group) == 0)
            continue;
        roots.push_back(GetRoot(parts[index]));
    }

    Archetype::Explosion const* const explosion = blast.explosion;

    // The damage pass, when there is hull or energy damage.
    if (explosion->m_HullDamage > 0.0f || explosion->m_EnergyDamage > 0.0f) {
        // The ids already damaged.
        std::vector<unsigned int> damaged;

        for (std::vector<CObject*>::iterator it = roots.begin(); it != roots.end(); ++it) {
            CObject* const root = *it;
            if (root == nullptr || !IsObjectClass(root, CObject::CLASS_SIMPLE))
                continue;
            unsigned int const id = static_cast<CSimple*>(root)->m_ID;
            // Not the exploding object itself.
            if (id == blast.explodingObjID)
                continue;
            // Each object once.
            if (std::find(damaged.begin(), damaged.end(), id) != damaged.end())
                continue;
            damaged.push_back(id);

            CSrvGameObject* const obj = FindObject(id);
            if (obj == nullptr)
                continue;
            if (obj->IsDestroyed())
                continue;
            // Player-on-player damage is skipped unless DAT_06d88a80 is set.
            if (g_AllowPvp == 0 && inflictor != nullptr && inflictor->IsPlayer() &&
                obj->IsPlayer())
                continue;

            DamageList damage;
            damage.SetCause(blast.cause);
            damage.SetInflictorID(blast.inflictorID);
            // Read through the (& 3) narrowing with no null test, as retail does.
            if (inflictor != nullptr)
                damage.SetInflictorOwnerPlayer(inflictor->Csimple()->m_OwnerPlayer);

            obj->ExplosionHit(blast, damage);
            obj->ApplyDamageList(damage);
        }
    }

    // The impulse pass; skipped only when the impulse is exactly 0.
    if (explosion->m_Impulse == 0.0f)
        return;
    std::vector<unsigned int> pushed;

    for (std::vector<CObject*>::iterator it = roots.begin(); it != roots.end(); ++it) {
        CObject* const root = *it;
        if (root == nullptr || !IsObjectClass(root, CObject::CLASS_SIMPLE))
            continue;
        CSimple* const simple = static_cast<CSimple*>(root);
        // Players' objects are not pushed.
        if (simple->m_OwnerPlayer != 0)
            continue;
        // Unlike the damage pass the insert's answer is NOT tested, so an object whose
        // several parts were in range is pushed once per part (retail).
        if (std::find(pushed.begin(), pushed.end(), simple->m_ID) == pushed.end())
            pushed.push_back(simple->m_ID);

        Vector const center = root->GetCenterOfMass();
        Vector dir;
        dir.x = center.x - blast.position.x;
        dir.y = center.y - blast.position.y;
        dir.z = center.z - blast.position.z;

        // Retail's order: y*y + z*z, then + x*x. A zero length gets a random direction.
        float const lengthSq = (dir.y * dir.y + dir.z * dir.z) + dir.x * dir.x;
        if (!(lengthSq == 0.0f)) {
            float const inverse = 1.0f / sqrtf(lengthSq);
            dir.x = dir.x * inverse;
            dir.y = dir.y * inverse;
            dir.z = dir.z * inverse;
        } else {
            dir = RandomOnUnitSphere();
        }

        float const impulse = blast.explosion->m_Impulse;
        dir.x = dir.x * impulse;
        dir.y = dir.y * impulse;
        dir.z = dir.z * impulse;

        // Only with a physics body.
        if (root->m_BodyPtr != nullptr)
            PhySys::AddImpulseAtPoint(root, dir, blast.position);
    }
}

// FUN_06d0bbc0. See server_sysdb.h for the map.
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

// The `Server` export (ordinal 524) is the IServerImpl object, defined in server_iserverimpl.cpp.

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

// FUN_06d0bcd0 (0x201c-byte frame). See server_sysdb.h for the map.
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
        unsigned int const ship = slot.m_ShipObjectID;
        int const vibe = slot.m_RepVibe;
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
        unsigned int const shipID = g_Players[node->view.m_PlayerID].m_ShipObjectID;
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

// FUN_06d0be50 -- StarSystem's update, thiscall with one float. The name is the port's;
// it is a file-scope function because everything it calls lives here.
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
            // SrvAsteroid::SrvAsteroidSystem map at DAT_06d8d980 (server_srvasteroid.cpp).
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

            // (b) The dock queue at +0x14 (server_sysdb.h, SystemDockNode), skipped while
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

// FUN_06d0c6d0: solars only.
void CStarSystem::AddDockingSolar(CSrvGameObject* obj)
{
    if ((obj->GetTypeBits() & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
        return;
    m_DockingSolars.Append(obj);
}

// FUN_06d0c730: the first match only.
void CStarSystem::RemoveDockingSolar(CSrvGameObject* obj)
{
    MetaNode<CSrvGameObject>* node = nullptr;
    while (m_DockingSolars.Traverse(node, true))
    {
        if (node->data == obj)
        {
            m_DockingSolars.Remove(node);
            return;
        }
    }
}

// StarSystem::FindSolar -- retail FUN_06d0c7e0. See server_sysdb.h.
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

// FUN_06d0c970. See server_sysdb.h.
void CStarSystem::CompleteDock(CSrvGameObject* shipObj, CSrvGameObject* dock)
{
    ::CSrvShip* const dockingShip = static_cast< ::CSrvShip*>(shipObj);
    if (dockingShip->m_DockedObjID != 0)
        return;

    // Every unowned ship's behavior manager hears of the dock (OwnerPlayer read unguarded,
    // no test on the 0x503 narrowing).
    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Ships.m_Head : node->next;
        if (node == nullptr)
            break;
        CSrvGameObject* const obj = node->data;
        if (obj->Csimple()->m_OwnerPlayer != 0)
            continue;
        CObject* const raw = (obj != nullptr) ? obj->m_Object : nullptr;
        CEqObj* const other = ObjectCast<CEqObj>(raw, CObject::CLASS_SHIP);
        IBehaviorManager* const behavior = other->GetBehaviorInterface();
        if (behavior == nullptr)
            continue;
        // Event 3, {dock id, dock type, ship id}; the calls in retail order.
        unsigned int leftBlock[3];
        leftBlock[2] = shipObj->GetID();
        leftBlock[0] = dock->GetID();
        unsigned int dockType;
        dock->GetType(dockType);
        leftBlock[1] = dockType;
        BehaviorManagerEvent leftEvent;
        leftEvent.type = BehaviorManagerEvent::EVENT_OBJECT_LEFT_SYSTEM;
        leftEvent.data = leftBlock;
        behavior->OnEvent(&leftEvent);
    }

    unsigned int msg[3];
    msg[0] = shipObj->GetID();
    msg[1] = dock->GetID();
    msg[2] = m_SystemInfo->m_NicknameID;
    Server_ControllerDispatch(0, pub::Controller::Message::DOCK_COMPLETE, msg);

    // Every player view hears that the ship left for the dock; both ids fetched per player.
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        unsigned int const dockID = dock->GetID();
        unsigned int const shipID = shipObj->GetID();
        player->view.OnObjectLeftSystem(&shipID, &dockID);
    }

    dockingShip->m_DockedObjID = dock->GetID();

    if (shipObj->Csimple()->m_OwnerPlayer != 0)
    {
        // A jump gate / jump hole protects the player's ship while it goes through.
        if ((dock->GetTypeBits() & OBJ_JUMP_GATE) == 0 && (dock->GetTypeBits() & OBJ_JUMP_HOLE) == 0)
            return;

        Invincibility cmd;
        cmd.type = 2;
        cmd.protect = true;
        cmd.fromPlayers = true;
        cmd.Pad06[0] = 0;
        cmd.Pad06[1] = 0;
        cmd.maxHPLoss = 0.0f;
        shipObj->SetInvincible(cmd);
        return;
    }

    // An AI ship's CShip (not null-tested after the narrowing).
    CObject* const raw = shipObj->m_Object;
    CShip* const cs = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);

    if (SinglePlayer())
    {
        cs->m_JumpedOut = 0;
        return;
    }

    // A gate or hole gives the ship 12 seconds to go through.
    cs->EnableCollisionsR(false);
    if ((dock->GetTypeBits() & OBJ_JUMP_GATE) != 0 || (dock->GetTypeBits() & OBJ_JUMP_HOLE) != 0)
        dockingShip->m_DockExitTimer = 12.0f;                // .rdata:06d67cc0
    else
        dockingShip->m_DockExitTimer = 0.0f;
}

// FUN_06d0cc00. See server_sysdb.h.
void CStarSystem::ArriveShip(CSrvGameObject* obj, CSrvGameObject* jumpObj, Vector const& pos, Matrix const& orient)
{
    unsigned int bits = 0;
    if (jumpObj != nullptr)
        bits = jumpObj->GetTypeBits();

    // OwnerPlayer read unguarded.
    if (obj->Csimple()->m_OwnerPlayer == 0)
    {
        // Handed on without a null test.
        CObject* const raw = (obj != nullptr) ? obj->m_Object : nullptr;
        CShip* const cs = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);

        if ((bits & OBJ_JUMP_GATE) != 0 || (bits & OBJ_JUMP_HOLE) != 0)
        {
            // Retail passes Obj itself as the jump object.
            cs->JumpIn(static_cast<IObjRW*>(obj), pos, orient, 0.5f);
        }
        else if ((bits & OBJ_AIRLOCK_GATE) != 0)
        {
            cs->AirlockIn(pos, orient);
        }
    }

    PayloadServerSystemSwitchIn record;
    record.shipID = obj->GetID();
    record.jumpObjTypeBits = bits;
    record.position = pos;
    Server_MatrixToQuat(record.orientation, orient);

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next)
    {
        if (!node->view.IsObjectVisible(obj))
            continue;
        g_ClientInterface->SendServerSystemSwitchIn(node->view.m_PlayerID, record);
    }
}

// FUN_06d0cd60: solars docking at BaseId (any base when 0), plus, for BaseId 0, baseless
// solars whose type bits lie within 0xc40 (jump gate / airlock / jump hole).
void CStarSystem::CollectDockableSolars(std::list<CSrvGameObject*>& out, unsigned int baseID)
{
    MetaNode<CSrvGameObject>* node = nullptr;
    while (m_Solars.Traverse(node, true))
    {
        CSrvGameObject* const obj = node->data;
        CObject* const cobj = obj->Cobj();
        CEqObj* eq = ObjectCast<CEqObj>(cobj, CObject::CLASS_SOLAR);
        // Retail reads +0x164 through the narrowed pointer without testing it.
        unsigned int const base = eq->m_DockingPointBaseID;
        if (base != 0)
        {
            if (baseID != 0 && base != baseID)
                continue;
            out.push_back(obj);
            continue;
        }
        unsigned int const bits = eq->m_TypeBits;
        if ((bits & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != bits)
            continue;
        if (baseID != 0)
            continue;
        out.push_back(obj);
    }
}

// FUN_06d0cee0. See server_sysdb.h.
void CStarSystem::Launch(CSrvGameObject* shipObj, CSrvGameObject* dock, int dockPortIndex)
{
    if (shipObj->Csimple()->m_OwnerPlayer != 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x9f2,
              "StarSystem::launch() called on a player!");
        return;
    }

    CObject* const dockRaw = (dock != nullptr) ? dock->m_Object : nullptr;
    CEqObj* const dockEq = ObjectCast<CEqObj>(dockRaw, CObject::CLASS_EQ_OBJ);

    // Not tested afterwards.
    CObject* const shipRaw = (shipObj != nullptr) ? shipObj->m_Object : nullptr;
    CShip* const cs = ObjectCast<CShip>(shipRaw, CObject::CLASS_SHIP);

    cs->Launch(static_cast<IObjRW*>(shipObj), dockEq, dockPortIndex);
    static_cast< ::CSrvShip*>(shipObj)->ApplyLaunchInvincibility();  // FUN_06d01110
}

// Four StarSystem members GameObject / EqObj reach through m_OwnerSystem; see server_sysdb.h.

// FUN_06d0cfa0: ships first, then solars.
void CStarSystem::NotifyObjectLeft(unsigned int objID)
{
    MetaNode<CSrvGameObject>* node = nullptr;
    while (m_Ships.Traverse(node, true))
        node->data->OnObjectLeftSystem(objID);
    node = nullptr;
    while (m_Solars.Traverse(node, true))
        node->data->OnObjectLeftSystem(objID);
}

// FUN_06d0d000. See server_sysdb.h.
void CStarSystem::RemoveShip(CSrvGameObject* obj, PhySys::CreateParms* outParms)
{
    // Read unguarded.
    unsigned int const owner = obj->Csimple()->m_OwnerPlayer;

    // Every view but the owner's.
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        if (player->view.m_PlayerID == owner)
            continue;
        player->view.OnObjectDestroyed(obj, 0);
    }

    unsigned int const objID = obj->GetID();
    Server_LookupCacheForget(objID);

    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Ships.m_Head : node->next;
        if (node == nullptr)
            break;
        if (node->data == obj)
        {
            m_Ships.Remove(node);
            break;
        }
    }

    // On both paths.
    obj->LeaveSystem(outParms);
}

// FUN_06d0d100. See server_sysdb.h.
void CStarSystem::AddShip(CSrvGameObject* obj, PhySys::CreateParms* parms, Vector const& pos, Matrix const& orient)
{
    parms->systemID = m_SystemInfo->m_NicknameID;

    // The (& 1) narrowing; the writes below do not test the result.
    CObject* const raw =
        (obj != nullptr && obj->m_Object != nullptr && IsObjectClass(obj->m_Object, CObject::CLASS_OBJECT))
            ? obj->m_Object : nullptr;
    raw->m_WorldPosition = pos;
    raw->m_Orientation = orient;

    DALib::g_Engine->UpdateInstance(raw->m_EngineInstanceID, 0, nullptr);

    obj->EnterSystem(this, parms);

    m_Ships.Append(obj);

    CObject* const shipRaw = (obj != nullptr) ? obj->m_Object : nullptr;
    CShip* const cs = ObjectCast<CShip>(shipRaw, CObject::CLASS_SHIP);

    // Filled only when the object is a CShip.
    CShipCreateInfo info;
    if (cs != nullptr)
        CShipCreateInfoFill(&info, cs);                            // FUN_06d07690

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        info.m_MarkedBy = obj->IsMarkedBy(player->view.m_PlayerID) ? 1 : 0;
        player->view.CreateShipForPlayer(&info, obj);
    }
}

// ===========================================================================
// The dock queue at StarSystem+0x14 (server_sysdb.h, SystemDockNode).
// ===========================================================================

// Retail's `[watcher] - 8` back to the wrapper, with its null test. The Watchable is a
// non-virtual base of IObjRW, so the downcast is a static one.
CSrvGameObject* SystemDockEntry::WatchedObject(BaseWatcher const& watcher)
{
    CWatchable const* const target = watcher.Target();
    if (target == nullptr)
        return nullptr;
    return static_cast<CSrvGameObject*>(static_cast<IObjRW*>(const_cast<CWatchable*>(target)));
}

// FUN_06d0d370. See server_sysdb.h.
void CStarSystem::QueueDock(CSrvGameObject* object, CSrvGameObject* target,
                            unsigned int const* baseID, bool const* land)
{
    // BaseWatcher::set is retail's compare-then-set_pointer.
    SystemDockEntry element;
    element.m_Object.Set(object != nullptr ? static_cast<CWatchable const*>(object) : nullptr);
    element.m_Target.Set(target != nullptr ? static_cast<CWatchable const*>(target) : nullptr);
    element.m_BaseID = *baseID;
    element.m_Land = *land;

    // A push_back, with MSVC6 _Buynode's null-Prev fallback.
    SystemDockNode* const sentinel = m_DockQueueHead;
    SystemDockNode* const node =
        static_cast<SystemDockNode*>(::operator new(sizeof(SystemDockNode)));
    node->next = sentinel;
    node->prev = sentinel->prev != nullptr ? sentinel->prev : node;
    sentinel->prev = node;
    node->prev->next = node;

    new (&node->entry) SystemDockEntry(element);                   // FUN_06d0f830

    ++m_DockQueueSize;
}

// FUN_06d0d500 -- StarSystem::MunitionCollision. See server_sysdb.h for the record.
void CStarSystem::MunitionCollision(SPMunitionCollisionInfo const& info)
{
    CSrvGameObject* const target = FindObject(info.objectID);
    CSrvGameObject* const shooter = FindObject(info.attackerID);

    // Without PvP (DAT_06d88a80), a player's shot at a missing or player target ends here.
    if (g_AllowPvp == 0 && shooter != nullptr && shooter->IsPlayer())
    {
        if (target == nullptr)
            return;
        if (target->IsPlayer())
            return;
    }

    if (target == nullptr)
        return;
    if (target->IsDestroyed())
        return;

    // GetEquipment's result is not tested in retail.
    MunitionImpact impact;
    impact.shooterID = 0;
    impact.munition = nullptr;
    impact.subObjID = SUBOBJ_ID_NONE;
    Archetype::CEquipmentArchetype* const munitionArch = Archetype::GetEquipment(info.projectileArchID);
    // Retail (06d0d5a4) uses the lookup as a Munition without a test; the port ignores a
    // report whose projectile archetype is not a munition.
    if (munitionArch == nullptr || munitionArch->GetClassType() != Archetype::A_CLASS_MUNITION)
        return;
    impact.munition = static_cast<Archetype::CMunitionArchetype const*>(munitionArch);
    impact.shooterID = info.attackerID;
    impact.subObjID = info.subObjID;
    std::memcpy(&impact.hitPos, &info.hitPosX, sizeof(Vector));

    DamageList damage;

    // The cause from the munition's type: BULLET (0x2000000) -> 2, GUIDED (0x1000000) -> 3,
    // anything else -> 1.
    unsigned int const objectType = munitionArch->m_ObjectType;
    if (objectType == OBJ_BULLET)
        damage.SetCause(DamageCause::GUN);
    else
        damage.SetCause((objectType == OBJ_GUIDED) ? DamageCause::GUIDED_HIT : DamageCause::COLLISION);

    damage.SetInflictorID(info.attackerID);

    // Not null-tested after the (& 3) narrowing.
    if (shooter != nullptr)
        damage.SetInflictorOwnerPlayer(shooter->Csimple()->m_OwnerPlayer);

    target->MunitionHit(impact, damage);
    target->ApplyDamageList(damage);
}

// FUN_06d0d6e0.
void CStarSystem::BadlandsCollision(SPBadLandsObjCollisionInfo const& info)
{
    CSrvGameObject* const obj = FindObject(info.objectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    if (obj->IsInvincible())
        return;
    obj->Destroy(DESTROY_FUSE, info.badLandsObjID);
}

// FUN_06d0d730.
void CStarSystem::CollisionDamage(CollisionDamageInfo const& rec, CSrvGameObject* target)
{
    CSrvGameObject* const source = FindObject(rec.sourceID);

    // Without PvP (DAT_06d88a80), a player source never damages a player target.
    if (g_AllowPvp == 0 && source != nullptr && source->IsPlayer())
    {
        if (target == nullptr)
            return;
        if (target->IsPlayer())
            return;
    }
    if (target == nullptr)
        return;
    if (target->IsDestroyed())
        return;

    // Byte +0x0c is the low byte of this function's own first argument slot, i.e. of the
    // Rec POINTER; retail never writes a value of its own there. Reproduced as read.
    SubObjDamage hit;
    hit.inflictorID = rec.sourceID;
    hit.subObjID = rec.targetSubObjID;
    hit.damage = rec.damage;
    hit.Field_0x0c = (unsigned char)(reinterpret_cast<uintptr_t>(&rec) & 0xff);

    // Collision; the owner player read through the narrowing without a null test.
    DamageList damage;
    damage.m_Cause = DamageCause::COLLISION;
    damage.m_InflictorID = rec.sourceID;
    damage.m_InflictorOwner = 0;
    if (source != nullptr)
        damage.m_InflictorOwner = source->Csimple()->m_OwnerPlayer;

    target->DamageSubObj(hit, damage);
    target->ApplyDamageList(damage);
}

// FUN_06d0d8a0. See server_sysdb.h for the map.
bool CStarSystem::ActivateObject(CSrvGameObject* obj, bool on, unsigned int index)
{
    CSrvEqObj* const eq = dynamic_cast<CSrvEqObj*>(obj);
    if (eq == nullptr)
        return false;

    // FUN_06ce7850: the (& 0x103) narrowing of the raw object (not null-tested), then
    // CEqObj::activate.
    ObjActivateResult const result = eq->Activate(on, index);

    // Only an actual change is announced.
    if (result == OBJ_ACTIVATE_FAILED)
        return false;
    if (result != OBJ_ACTIVATE_CHANGED)
        return true;

    // A solar is announced to every player, anything else only where seen.
    CObject const* solar = obj->Cobject();
    if (solar != nullptr && !IsObjectClass(solar, CObject::CLASS_SOLAR))
        solar = nullptr;

    // The pad bytes are never written.
    PayloadServerActivateObject rec;
    rec.objectID = obj->GetID();
    rec.activate = (unsigned char)on;
    rec.activateParam = index;

    SystemPlayerNode* const sentinel = m_PlayerListHead;
    for (SystemPlayerNode* node = sentinel->next; node != sentinel; node = node->next)
    {
        if (solar == nullptr && !node->view.IsObjectVisible(obj))
            continue;
        g_ClientInterface->SendServerActivateObject(node->view.m_PlayerID, rec);
    }

    return true;
}

// FUN_06d0d9b0. See server_sysdb.h for the map.
void CStarSystem::SpawnMinedLoot(Vector const& pos, unsigned int containerArchID,
                                  unsigned int contentsArchID, int count)
{
    // Bytes +0x6a/+0x6b of the record are never written.
    FLootRecord rec;
    rec.arch = nullptr;
    rec.hitPts = 0.0f;
    rec.contentsHitPts = 0.0f;
    rec.count = 0;
    rec.markForPlayer = 0;
    rec.nameID = 0;
    rec.canAITractor = 1;
    rec.mission = 0;

    // Allocated before any archetype is looked up, so spent even on the early outs.
    rec.id = FLIDMaker::GetInstance()->AllocateObjectID();

    Archetype::CEquipmentArchetype* const contents = Archetype::GetEquipment(contentsArchID);
    if (contents == nullptr)
        return;
    rec.contentsArch = contents;
    rec.contentsHitPts = contents->m_HitPts;
    rec.count = count;

    // A zero or unknown container falls back to the contents' loot appearance.
    Archetype::CEquipmentArchetype* container = nullptr;
    if (containerArchID != 0)
        container = Archetype::GetEquipment(containerArchID);
    if (container == nullptr)
    {
        container = contents->GetLootAppearance();
        if (container == nullptr)
            return;
    }
    rec.arch = container;
    rec.hitPts = container->m_HitPts;

    rec.position = pos;

    rec.orientation = Matrix(1.0f, 0.0f, 0.0f,
                             0.0f, 1.0f, 0.0f,
                             0.0f, 0.0f, 1.0f);

    rec.velocity = RandomInsideSphere(20.0f);

    rec.angularVelocity = RandomInsideSphere(3.0f);

    CreateLoot(0, 3, &rec, 1);                                    // FUN_06d08a40
}

// StarSystem::SendComm -- FUN_06d0db30. With no sender (id & 0x3fffffff == 0) every valid
// player gets it in single player, when addressed, or on a broadcast. Otherwise the
// addressee gets it (and a non-broadcast stops there), and a broadcast reaches every
// player within 10000 of the sender (an unordered compare sends). x87: the squared
// distance (dz^2 + dx^2) + dy^2 is taken in double, as at MSVC's default precision.
void CStarSystem::SendComm(unsigned int senderID, unsigned int receiverID, unsigned int voiceID,
                           Costume const& cost, unsigned int captionIDs, unsigned int* textIDs,
                           int textCount, unsigned int permutationIDs, float duration, bool broadcast)
{
    bool noSender = false;
    Vector senderPos = {};
    if ((senderID & 0x3fffffff) == 0) {
        noSender = true;
    } else {
        CSrvGameObject* const sender = FindObject(senderID);
        if (sender == nullptr)
            return;
        senderPos = sender->GetPosition();
    }

    for (SystemPlayerNode* node = m_PlayerListHead->next;
         node != m_PlayerListHead; node = node->next)
    {
        unsigned int const playerID = node->view.m_PlayerID;
        if (!g_Players.IsValid(playerID))
            continue;
        unsigned int const shipID = g_Players[playerID].m_ShipObjectID;

        if (noSender) {
            if (SinglePlayer() || receiverID == shipID || broadcast)
                node->view.SendComm(senderID, receiverID, voiceID, cost,
                                     captionIDs, textIDs, textCount, permutationIDs, duration);
            continue;
        }

        if (receiverID == shipID) {
            node->view.SendComm(senderID, receiverID, voiceID, cost,
                                 captionIDs, textIDs, textCount, permutationIDs, duration);
            if (!broadcast)
                return;
            continue;
        }

        if (!broadcast)
            continue;
        CSrvGameObject* const ship = FindObject(shipID);
        if (ship == nullptr)
            continue;
        Vector const& pos = ship->GetPosition();
        double const dx = (double)pos.x - (double)senderPos.x;
        double const dy = (double)pos.y - (double)senderPos.y;
        double const dz = (double)pos.z - (double)senderPos.z;
        double const distSq = (dz * dz + dx * dx) + dy * dy;
        if (distSq > (double)1.0e8f)
            continue;
        node->view.SendComm(senderID, receiverID, voiceID, cost,
                             captionIDs, textIDs, textCount, permutationIDs, duration);
    }
}

// Slot 1 -- LAB_06d0dd40, a tail jump into FindObject.
IObjRW* __thiscall CStarSystem::FindByID(unsigned const* objectID)
{
    return FindObject(*objectID);
}

// ===========================================================================
// StarSystem as IObjDB -- the four slots of .rdata:06d67cd0.
// ===========================================================================

// The walk state Common hands to slot 0 ({0, 0, mask} at the start): the node last
// returned, its list, and the type mask, which slot 0 re-reads before every list.
struct StarSystemObjDBCursor {
    SystemListNode* node;             // +0x00
    CObjectList* list;                  // +0x04
    unsigned int mask;                 // +0x08
};

// FUN_06d0dd50 (cdecl). A walk already running in ANOTHER list returns null at once,
// cursor untouched. With bFilter, a non-zero get_type result or no common bit skips the
// node (retail uses the bFilter stack slot as get_type's out parameter). A null Data ends
// this list's walk like running off its end.
static CSrvGameObject* StarSystem_ObjDBStep(unsigned int mask, CObjectList* list,
                                        SystemListNode** cursorNode,
                                        CObjectList** cursorList, bool filter)
{
    if (*cursorList != nullptr && *cursorList != list)
        return nullptr;

    SystemListNode* node = *cursorNode;
    CSrvGameObject* data = nullptr;
    for (;;) {
        node = (node == nullptr) ? list->m_Head : node->next;
        if (node == nullptr) {
            data = nullptr;
            break;
        }
        data = node->data;
        if (filter) {
            unsigned int bits = 0;
            if (data->GetType(bits) != 0)
                continue;
            if ((bits & mask) == 0)
                continue;
        }
        if (data == nullptr)
            break;
        *cursorNode = node;
        *cursorList = list;
        return data;
    }
    *cursorNode = nullptr;
    *cursorList = nullptr;
    return data;
}

// Slot 0 -- FUN_06d0dde0. Each list is tried when its mask test passes, in this order; the
// first object found wins. Ships and solars are filtered unless the mask covers their
// whole group; the rest are unfiltered.
IObjRW* __thiscall CStarSystem::GetNext(void* iterState)
{
    StarSystemObjDBCursor* const cursor = static_cast<StarSystemObjDBCursor*>(iterState);
    CSrvGameObject* found = nullptr;

    unsigned int mask = cursor->mask;
    if ((mask & OBJ_SHIP_MASK) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_Ships, &cursor->node, &cursor->list,
                                     (mask & OBJ_SHIP_MASK) != OBJ_SHIP_MASK);
        if (found != nullptr)
            return found;
    }
    mask = cursor->mask;
    if ((mask & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_Solars, &cursor->node, &cursor->list,
                                     (mask & OBJ_SOLAR_NO_WAYPOINT_MASK) != OBJ_SOLAR_NO_WAYPOINT_MASK);
        if (found != nullptr)
            return found;
    }
    mask = cursor->mask;
    if ((mask & OBJ_LOOT) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_Loot, &cursor->node, &cursor->list, false);
        if (found != nullptr)
            return found;
    }
    mask = cursor->mask;
    if ((mask & OBJ_GUIDED) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_GuidedMunitions, &cursor->node, &cursor->list, false);
        if (found != nullptr)
            return found;
    }
    mask = cursor->mask;
    if ((mask & OBJ_BULLET) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_Beams, &cursor->node, &cursor->list, false);
        if (found != nullptr)
            return found;
    }
    mask = cursor->mask;
    if ((mask & OBJ_MINE) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_Mines, &cursor->node, &cursor->list, false);
        if (found != nullptr)
            return found;
    }
    mask = cursor->mask;
    if ((mask & OBJ_COUNTERMEASURE) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_CounterMeasures, &cursor->node, &cursor->list, false);
        if (found != nullptr)
            return found;
    }
    mask = cursor->mask;
    if ((mask & OBJ_ASTEROID) != 0)
        found = StarSystem_ObjDBStep(mask, &m_MedAsteroids, &cursor->node, &cursor->list, false);
    return found;
}

// FUN_06d0df40. Callers: IServerImpl::GoTradelane and Ship go_tradelane.
// Pass 1 over the ships: the lane ship itself fires controller event 0x16 and
// use_tradelane(true), and moves on; every other unowned ship's behavior manager gets a
// type-4 "entered a lane" event (get_behavior_interface called with no test on the
// narrowing). Pass 2 sends GOTRADELANE to every player but the owner who can see the ship.
void CStarSystem::NotifyGoTradelane(unsigned int shipID, unsigned int entranceID,
                                     unsigned int exitID, bool fastExit, float speed)
{
    unsigned int skipPlayer = 0;
    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Ships.m_Head : node->next;
        if (node == nullptr)
            break;
        CSrvGameObject* const obj = node->data;
        if (obj->GetID() == shipID)
        {
            skipPlayer = obj->Csimple()->m_OwnerPlayer;
            unsigned int msg[4];
            msg[0] = shipID;
            msg[1] = entranceID;
            msg[2] = exitID;
            msg[3] = m_SystemInfo->m_NicknameID;
            Server_ControllerDispatch(0, pub::Controller::Message::TRADELANE_ENTER, msg);
            CObject* const raw = obj->m_Object;
            if (raw != nullptr && IsObjectClass(raw, CObject::CLASS_SHIP))
                static_cast<CShip*>(raw)->UseTradelane(true);
            continue;
        }

        if (obj->Csimple()->m_OwnerPlayer != 0)
            continue;
        CObject* const raw = obj->m_Object;
        CEqObj* const ship = ObjectCast<CEqObj>(raw, CObject::CLASS_SHIP);
        IBehaviorManager* const behavior = ship->GetBehaviorInterface();
        if (behavior == nullptr)
            continue;
        // Byte +3 is never written.
        BehaviorTradelaneEvent payload;
        payload.entranceID = entranceID;
        payload.fastExit = (unsigned char)fastExit;
        payload.speed = speed;
        payload.exitRequested = 0;
        payload.enteringLane = 1;
        payload.Field_0x08 = 0;
        payload.exitID = exitID;
        payload.shipID = shipID;
        BehaviorManagerEvent laneEvent;
        laneEvent.type = BehaviorManagerEvent::EVENT_TRADELANE;
        laneEvent.data = &payload;
        behavior->OnEvent(&laneEvent);
    }

    GoTradelaneInfo record = {};
    record.objectID = shipID;
    record.tradelaneRing1 = entranceID;
    record.tradelaneRing2 = exitID;
    record.midLane = fastExit;
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        if (skipPlayer == player->view.m_PlayerID)
            continue;
        if (!player->view.IsObjectIDVisible(shipID))
            continue;
        g_ClientInterface->SendCommonGoTradeLane(player->view.m_PlayerID, record);
    }
}

// FUN_06d0e120. Callers: IServerImpl::StopTradelane and Ship stop_tradelane. NOT the same
// shape as NotifyGoTradelane: after event 0x17 and use_tradelane(false) the lane ship
// FALLS THROUGH into the second test, so every live unowned ship, the matched one
// included, gets the type-4 "left the lane" event.
void CStarSystem::NotifyStopTradelane(unsigned int shipID, unsigned int entranceID,
                                       unsigned int exitID)
{
    unsigned int skipPlayer = 0;
    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Ships.m_Head : node->next;
        if (node == nullptr)
            break;
        CSrvGameObject* const obj = node->data;
        if (obj->GetID() == shipID)
        {
            skipPlayer = obj->Csimple()->m_OwnerPlayer;
            unsigned int msg[4];
            msg[0] = shipID;
            msg[1] = entranceID;
            msg[2] = exitID;
            msg[3] = m_SystemInfo->m_NicknameID;
            Server_ControllerDispatch(0, pub::Controller::Message::TRADELANE_EXIT, msg);
            CObject* const raw = obj->m_Object;
            if (raw != nullptr && IsObjectClass(raw, CObject::CLASS_SHIP))
                static_cast<CShip*>(raw)->UseTradelane(false);
        }

        if (obj->Csimple()->m_OwnerPlayer != 0)
            continue;
        if (obj->IsDestroyed())
            continue;
        CObject* const raw = obj->m_Object;
        CEqObj* const ship = ObjectCast<CEqObj>(raw, CObject::CLASS_SHIP);
        IBehaviorManager* const behavior = ship->GetBehaviorInterface();
        if (behavior == nullptr)
            continue;
        // The "left the lane" form; byte +3 is never written.
        BehaviorTradelaneEvent payload;
        payload.entranceID = entranceID;
        payload.fastExit = 0;
        payload.speed = 0.0f;
        payload.exitID = 0;
        payload.enteringLane = 0;
        payload.exitRequested = 0;
        payload.Field_0x08 = 0;
        payload.shipID = shipID;
        BehaviorManagerEvent laneEvent;
        laneEvent.type = BehaviorManagerEvent::EVENT_TRADELANE;
        laneEvent.data = &payload;
        behavior->OnEvent(&laneEvent);
    }

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        if (skipPlayer == player->view.m_PlayerID)
            continue;
        if (!player->view.IsObjectIDVisible(shipID))
            continue;
        g_ClientInterface->SendCommonStopTradeLane(player->view.m_PlayerID, shipID, entranceID, exitID);
    }
}

// StarSystem::NotifyFireWeapon -- retail FUN_06d0e2e0, from SrvGun::FireForward.
void CStarSystem::NotifyFireWeapon(unsigned int const& objID, std::vector<unsigned short> const& equipIDs,
                                    Vector const& target, int sourceClient)
{
    FireWeaponInfo info;
    info.objectID = objID;
    info.targetPos = target;

    // VC6's operator= into an empty vector, as std::vector's.
    info.hardpoints = equipIDs;

    // Every player but SourceClient that can see the shooter.
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        if (player->view.m_PlayerID == (unsigned int)sourceClient)
            continue;
        if (!player->view.IsObjectIDVisible(objID))
            continue;
        g_ClientInterface->SendCommonFireWeapon(player->view.m_PlayerID, info);
    }
}

// ===========================================================================
// The IObjAffect notifiers. Each walks the player list with no null test on the head and
// calls g_ClientInterface unguarded. The player-skip forms compare the view's player with
// *SourceClient, the client that asked for the change, so it is not told of its own action.
// ===========================================================================

// FUN_06d0e500; only caller EqObj slot_4c. The record's pad byte is uninitialised in
// retail, zero here.
void CStarSystem::NotifyActivateEquip(unsigned int const& objID, unsigned short const& equipID,
                                       bool activate, int const& sourceClient)
{
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next)
    {
        if (node->view.m_PlayerID == (unsigned int)sourceClient)
            continue;
        if (!node->view.IsObjectIDVisible(objID))
            continue;
        ActivateEquipInfo record = {};
        record.objectID = objID;
        record.equipID = equipID;
        record.activate = activate;
        g_ClientInterface->SendCommonActivateEquip(node->view.m_PlayerID, record);
    }
}

// FUN_06d0e580; only caller Ship slot_50.
void CStarSystem::NotifyCruise(unsigned int const& objID, bool engage, bool arg2,
                               int const& sourceClient)
{
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next)
    {
        if (node->view.m_PlayerID == (unsigned int)sourceClient)
            continue;
        if (!node->view.IsObjectIDVisible(objID))
            continue;
        ActivateCruiseInfo record = {};
        record.objectID = objID;
        record.activate = engage;
        record.disruptCruise = arg2 ? 1u : 0u;
        g_ClientInterface->SendCommonActivateCruise(node->view.m_PlayerID, record);
    }
}

// FUN_06d0e600; only caller Ship slot_54.
void CStarSystem::NotifyThrusters(unsigned int const& objID, bool activate, int const& sourceClient)
{
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next)
    {
        if (node->view.m_PlayerID == (unsigned int)sourceClient)
            continue;
        if (!node->view.IsObjectIDVisible(objID))
            continue;
        ActivateThrustersInfo record = {};
        record.objectID = objID;
        record.activate = activate;
        g_ClientInterface->SendCommonActivateThrusters(node->view.m_PlayerID, record);
    }
}

// FUN_06d0e670. Callers: Ship set_target, EqObj slot_44, Guided set_target. A missing
// object is tested per node, not once. A solar type (& 0xfdff) is sent without the
// visibility test; anything else must be visible.
void CStarSystem::NotifySetTarget(unsigned int const& objID, unsigned short const& subObjID,
                                   IObjRW* target, unsigned short const& subTarget,
                                   int const& sourceClient)
{
    CSrvGameObject* const obj = Server_LookupGameObject(objID);
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next)
    {
        if (node->view.m_PlayerID == (unsigned int)sourceClient)
            continue;
        if (obj == nullptr)
            continue;
        unsigned int type = 0;
        obj->GetType(type);
        if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0 && !node->view.IsObjectVisible(obj))
            continue;
        SetTargetInfo record = {};
        record.objectID = objID;
        record.subObjID = subObjID;
        record.targetObjectID = (target != nullptr) ? target->GetID() : 0;
        record.targetSubObjID = subTarget;
        g_ClientInterface->SendCommonSetTarget(node->view.m_PlayerID, record);
    }
}

// FUN_06d0e750.
void CStarSystem::BroadcastFuse(ServerBurnFuseInfo const& info)
{
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next)
    {
        if (!node->view.IsObjectIDVisible(info.objectID))
            continue;
        g_ClientInterface->SendServerBurnFuse(node->view.m_PlayerID, info);
    }
}

// FUN_06d0e7a0. See server_sysdb.h for the map.
void CStarSystem::SendTractorObjects(unsigned int const& skipPlayerID, TractorObjectsInfo const& info)
{
    // Every player but SkipPlayerId that sees the tractoring object gets the target ids it
    // can see (sent even when none survive). The pad word +0x06 is never written.
    for (SystemPlayerNode* node = m_PlayerListHead->next;
         node != m_PlayerListHead; node = node->next)
    {
        if (node->view.m_PlayerID == skipPlayerID)
            continue;

        if (!node->view.IsObjectIDVisible(info.objectID))
            continue;

        TractorObjectsInfo msg;
        msg.objectID = info.objectID;
        msg.tractorEquipID = info.tractorEquipID;

        int const count = (int)info.targetIDs.size();
        for (int index = 0; index < count; ++index)
        {
            if (node->view.IsObjectIDVisible(info.targetIDs[index]))
                msg.targetIDs.push_back(info.targetIDs[index]);
        }

        g_ClientInterface->SendCommonTractorObjects(node->view.m_PlayerID, msg);
    }
}

// StarSystem::AddCargo -- retail FUN_06d0e8d0.
unsigned short CStarSystem::AddCargo(CSrvGameObject* obj, unsigned int archID,
                                     unsigned int count, float health, bool mission)
{
    // No null test on Obj.
    CECargo* stack = nullptr;
    bool combined = false;

    // The mission flag SUPPRESSES the combine, so such an item always becomes its own entry.
    if (ArchIsCombinable(archID) && !mission)
    {
        // No test of the narrowing.
        CEqObj* const eqObj = obj->Ceqobj();
        {
            EquipTraverser walk(EQUIP_TYPE_CARGO);
            EquipManager& mgr = eqObj->m_EquipManager;
            for (CEquip* item = mgr.Traverse(walk); item != nullptr;
                 item = mgr.Traverse(walk))
            {
                // No test of Arch.
                if (item->m_Arch->GetID() != archID)
                    continue;

                // Retail trusts the traverser's cargo mask and reads Count with no cast;
                // CECargo::cast cannot disagree for that mask.
                CECargo* const cargo = CECargo::Cast(item);
                if (cargo != nullptr && cargo->m_Count != 0)
                {
                    cargo->AddToStack(count, health);
                    stack = cargo;
                    combined = true;
                }
                else
                {
                    // Then fall through to the "make a new one" path below.
                    mgr.CleanUp();
                }
                break;
            }
        }
    }

    // The owning player's slot, resolved the same way on both paths: a live client whose
    // ship is this object. OwnerPlayer read unguarded.
    unsigned int const sessionID = obj->Csimple()->m_OwnerPlayer;
    unsigned int const objID = obj->GetID();
    PlayerSlot* slot = (sessionID != 0) ? PlayerDB_GetPlayer(sessionID) : nullptr;
    if (slot != nullptr && (slot->m_ClientID == 0 || slot->m_ShipObjectID != objID))
        slot = nullptr;

    if (combined)
    {
        // FUN_06d4f230: AddEquipment with the cargo-bay hardpoint baked in. The combine
        // path forces bMission and bNotify both to zero.
        if (slot != nullptr)
        {
            slot->AddEquipment(archID, EquipDesc::CARGO_BAY_HP_NAME,
                                (int)count, health, /*m_Equipped*/false,
                                /*bMission*/false, /*bNotify*/false);
        }
    }
    else
    {
        // Here the mission flag DOES travel on.
        unsigned short equipID = SUBOBJ_ID_NONE;
        if (slot != nullptr)
        {
            equipID = slot->AddEquipment(archID,
                                          EquipDesc::CARGO_BAY_HP_NAME,
                                          (int)count, health, /*m_Equipped*/false,
                                          mission, /*bNotify*/false);
        }
        else
        {
            // No class test: retail assumes anything reaching here without a player slot
            // is a Ship (FUN_06d01c30).
            equipID = static_cast<CSrvShip*>(obj)->AllocateEquipID();
        }

        // Built in retail's own order.
        EquipDesc desc;
        desc.SetID(equipID);
        desc.SetArchID(archID);
        desc.SetCount((int)count);
        desc.SetStatus(health);
        desc.SetEquipped(false);
        // A direct byte store in retail (no setter import), so the in-space path DOES put
        // AddCargo's mission flag into EquipDesc::bMission.
        desc.m_Mission = mission;
        desc.MakeInternal();

        // No test of the narrowing.
        CEqObj* const eqObj = obj->Ceqobj();
        if (eqObj->AddItem(desc))
        {
            stack = CECargo::Cast(eqObj->m_EquipManager.FindByID(equipID));
        }
    }

    // The broadcast, from a SECOND EquipDesc filled by the cargo's own GetEquipDesc; with
    // no cargo or no description retail FDUMPs and sends nothing.
    EquipDesc wire;
    bool const haveDesc = (stack != nullptr) && stack->GetEquipDesc(wire);
    if (haveDesc)
    {
        // Every player that can see the object; no null tests.
        SystemPlayerNode* const sentinel = m_PlayerListHead;
        {
            for (SystemPlayerNode* node = sentinel->next;
                 node != sentinel; node = node->next) {
                if (!node->view.IsObjectVisible(obj))
                    continue;
                // The first argument goes by ADDRESS.
                g_ClientInterface->SendServerObjectCargoUpdate(node->view.m_PlayerID,
                                                                obj->GetID(), wire);
            }
        }
    } else {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0xd8e,
              "StarSys::add_cargo().  Failed to get client cargo description.");
    }

    return (stack != nullptr) ? stack->m_ID : SUBOBJ_ID_NONE;
}

// StarSystem::RemoveCargo -- retail FUN_06d0ebf0.
void CStarSystem::RemoveCargo(CSrvGameObject* obj, unsigned short equipID, int count)
{
    // No test on the narrowing; only FindByID's result is tested.
    CEqObj* const eqObj = obj->Ceqobj();
    CEquip* const item = eqObj->m_EquipManager.FindByID(equipID);
    if (item == nullptr)
        return;

    // Unlike AddCargo, the remove path really casts: FindByID is not filtered by type.
    CECargo* const cargo = CECargo::Cast(item);
    if (cargo == nullptr)
        return;
    // An empty stack is left alone entirely.
    if (cargo->m_Count == 0)
        return;

    // Filled from the cargo first...
    EquipDesc wire;
    cargo->GetEquipDesc(wire);

    // Ghidra passes param_2 here; the raw bytes load the THIRD argument.
    cargo->RemoveFromStack((unsigned)count);

    // ...then patched with what is left.
    wire.SetCount((int)cargo->m_Count);
    wire.SetStatus((float)cargo->GetRelativeHealth());

    // OwnerPlayer read unguarded; the player's copy loses the items without the notify.
    unsigned int const sessionID = obj->Csimple()->m_OwnerPlayer;
    unsigned int const objID = obj->GetID();
    if (sessionID != 0 && g_Players.IsValidShipOwner(sessionID, objID))
        g_Players[sessionID].RemoveEquipment(equipID, count, /*bNotify*/false);

    for (SystemPlayerNode* node = m_PlayerListHead->next;
         node != m_PlayerListHead; node = node->next) {
        if (!node->view.IsObjectVisible(obj))
            continue;
        // The player id goes by ADDRESS.
        g_ClientInterface->SendServerObjectCargoUpdate(node->view.m_PlayerID, obj->GetID(), wire);
    }
}

// FUN_06d0ed40. See server_sysdb.h for the map.
void CStarSystem::TractorLoot(::CSrvLoot* lootObj, CSrvEqObj* ship, unsigned int space, unsigned short tractorID)
{
    // Not null-tested before use.
    CLoot* const cl = (lootObj != nullptr) ? lootObj->Cloot() : nullptr;

    // Take = min(Space, Units), unsigned.
    Archetype::CEquipmentArchetype const* const contents = cl->m_ContentsArch;
    unsigned int const units = cl->m_Units;
    unsigned int const contentsArchID = contents->GetID();
    unsigned int take = space;
    if (take > units)
        take = units;

    float health = 1.0f;

    // The carried health.
    if (!ArchIsCombinable(contentsArchID))
    {
        health = cl->m_ContentsHitPts / contents->m_HitPts;
    }
    else if (contents->GetClassType() == Archetype::A_CLASS_COMMODITY)
    {
        // Only a strictly positive decay, and only when the whole stack is taken.
        Archetype::CCommodityArchetype const* const commodityArch =
            static_cast<Archetype::CCommodityArchetype const*>(contents);
        if (commodityArch->GetDecayPerSecond() > 0.0f && take == units)
        {
            // x87: the difference stays at extended precision until the final float store.
            double remaining = (double)cl->m_ContentsHitPts -
                               (double)lootObj->m_DecayAccum;
            if (!(remaining > 0.0))
                remaining = 0.0;
            health = (float)(remaining / (double)contents->m_HitPts);
        }
    }

    // The CLoot's bTemporary is the mission flag.
    unsigned short const subObjID = AddCargo(ship, contentsArchID, take, health, cl->m_Temporary);

    // Controller event 0x18. The word at +0x0a is never written.
    FLootAcquiredEvent msg18;
    msg18.lootID = lootObj->GetID();
    msg18.shipID = ship->GetID();
    msg18.goodID = Arch2Good(contentsArchID);
    msg18.subObjID = subObjID;
    msg18.count = take;
    Server_ControllerDispatch(0, pub::Controller::Message::LOOT_ACQUIRED, &msg18);

    // The inlined constructor's defaults, then overwritten field by field.
    PayloadServerItemTractored tractored;
    tractored.lootID = 0;
    tractored.shipID = 0;
    tractored.tractorEquipID = SUBOBJ_ID_NONE;
    tractored.unitsTaken = 0;
    tractored.lootID = lootObj->GetID();
    tractored.shipID = ship->GetID();
    tractored.tractorEquipID = tractorID;
    tractored.unitsTaken = (unsigned short)take;

    // Every player that sees the ship.
    for (SystemPlayerNode* node = m_PlayerListHead->next;
         node != m_PlayerListHead; node = node->next)
    {
        if (!node->view.IsObjectIDVisible(tractored.shipID))
            continue;
        g_ClientInterface->SendServerItemTractored(node->view.m_PlayerID, tractored);
    }

    // Part of the stack: the rest stays in space.
    if (take != units)
    {
        cl->m_Units = units - take;
        return;
    }

    // A player's ship in single player keeps its tractor target (CSimple not null-tested).
    if (!(ship->Csimple()->m_OwnerPlayer != 0 && SinglePlayer()))
    {
        // The CShip narrowing is not null-tested before its m_EquipManager is used.
        CObject* const raw = ship->m_Object;
        CShip* const shipCobj = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
        CETractor* const tractor = CETractor::Cast(shipCobj->m_EquipManager.FindByID(tractorID));
        if (tractor != nullptr)
            tractor->RemoveTarget(lootObj->GetID());
    }

    unsigned int const shipID = ship->GetID();
    lootObj->Destroy(DESTROY_TRACTORED, shipID);

    cl->m_Units = 0;
}

// FUN_06d0efe0. See server_sysdb.h for the map.
void CStarSystem::UseItem(CSrvGameObject* obj, unsigned short equipID, int count)
{
    // The (& 3) narrowing is not null-tested.
    unsigned int const ownerPlayer = obj->Csimple()->m_OwnerPlayer;
    unsigned int const objID = obj->GetID();

    if (ownerPlayer != 0 && g_Players.IsValidShipOwner(ownerPlayer, objID))
        g_Players[ownerPlayer].RemoveEquipment(equipID, count, false);

    // get_id() is called again here.
    PayloadServerUseItem rec;
    rec.objectID = obj->GetID();
    rec.equipID = equipID;
    rec.count = (unsigned short)count;

    for (SystemPlayerNode* node = m_PlayerListHead->next;
         node != m_PlayerListHead; node = node->next)
    {
        if (!node->view.IsObjectIDVisible(rec.objectID))
            continue;
        g_ClientInterface->SendServerUseItem(node->view.m_PlayerID, rec);
    }
}

// FUN_06d0f0c0; only caller Ship slot_38 (the jettison). OwnerPlayer is read unguarded;
// a player's ship loses the items without the notify. No player skip here.
void CStarSystem::NotifyJettison(CSrvGameObject* obj, unsigned short equipID, int count)
{
    unsigned int const owner = obj->Csimple()->m_OwnerPlayer;
    unsigned int const objID = obj->GetID();
    if (g_Players.IsValidShipOwner(owner, objID))
        g_Players[owner].RemoveEquipment(equipID, count, false);

    JettisonCargoInfo record = {};
    record.objectID = objID;
    record.itemID = equipID;
    record.count = (unsigned int)count;

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next)
    {
        if (!node->view.IsObjectIDVisible(objID))
            continue;
        g_ClientInterface->SendCommonJettisonCargo(node->view.m_PlayerID, record);
    }
}

// FUN_06d0f190 (thiscall on the StarSystem).
void CStarSystem::CollectCreatedOwners(unsigned int playerID, std::set<unsigned int>* owners)
{
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next) {
        if (node->view.m_PlayerID == playerID) {
            node->view.CollectCreatedOwners(owners);
            return;
        }
    }
}

// FUN_06d0f1c0 (thiscall on the StarSystem). Callers CPlayerGroup::AddMember and DelMember.
void CStarSystem::SendGroupChange(unsigned int objID)
{
    SystemPlayerNode* const sentinel = m_PlayerListHead;
    for (SystemPlayerNode* node = sentinel->next; node != sentinel; node = node->next)
        node->view.SendGroupChange(objID);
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

// FUN_06d0f410. See server_sysdb.h.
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
// entry's ObjectLists have m_UseHeap = 0 (server_sysdb.h). No "already initialised" latch,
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
        const unsigned int sysID = player->m_SystemID;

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
    Pad1[0] = Pad1[1] = Pad1[2] = 0;
    Pad2[0] = Pad2[1] = Pad2[2] = 0;
    Pad3[0] = Pad3[1] = Pad3[2] = 0;
    Pad4[0] = Pad4[1] = Pad4[2] = 0;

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

// CDeadReckonedVector -- declared once, in common_cobject.h. Server.dll's own copies of its
// members (copy ctor .text:06ce2020, operator= 06ce2180, CalcError 06ce1f40, GetSample
// 06ce1f70, NormalizeProjectedPosition 06ce1f80, NormalizeTrackedPosition 06ce1fd0, ??_7
// .rdata:06d64f10) are the header's inline bodies; this module defines nothing for it.

// CRemotePhysicsSimulation -- declared once in server_pub.h; the class is Common.dll's.
// The eight members retail emits into every module (copy ctor ord 8, operator= ord 27,
// CalcPositionError 70, GetLatestUpdate 200, GetSample 258, GetSampleCount 259,
// GetSimulationTime 273, SetLogging 420, Server's own ??_7 ord 38) are inline in that header
// (SHARED_INLINE_API; Server's copies .text:06ce2380 .. 06ce29b0). The seven Common-only
// members resolve through Common.lib, as retail Server.dll imports them; their only bodies
// are in src/Common/common_physys.cpp. Do not add a body for any of them to this file.

// OwnerList<pub::SpaceObj::CargoDesc> -- the template's members are defined in
// server_pub.h. This explicit instantiation makes Server.dll export the members retail's
// Server.dll exports: ??0 (ord 2), copy ??0 (ord 1), ??1 (ord 18), ??4 (ord 23), ??_7 (ord
// 34, .rdata:06d64f24) and free (ord 483). ??_7 is the one retail export this cannot emit.
OWNERLIST_CARGODESC_EXPORTS

// CMD5Hash, IClient, IServerImpl, CDeadReckonedVector, pub::AI::ContentCallback: their
// Server.dll exports come from the declarations themselves (MD5HASH_API, RPC_ICLIENT_API,
// SERVER_API, SHARED_INLINE_API), the way retail's headers produced them. No linker
// /EXPORT aliases.

// ===========================================================================
// Retail Server.dll data exports
// ===========================================================================

// SysDB::SysMap -- RVA 0xADA2C, export ordinal 460: THE system table.
namespace SysDB {
    SysMapType g_SysMap;
}

// ObjectList::CountType -- FUN_06cf5130: the objects whose type bits intersect Mask (not a
// size read, not an equality test). Every StarSystem caller passes 0xffffffff, so in
// practice it counts nodes with ANY type bit. node->Data is dereferenced unguarded.
unsigned int CObjectList::CountType(unsigned int mask) const
{
    unsigned int count = 0;
    for (MetaNode<CSrvGameObject>* node = m_Head; node != nullptr; node = node->next) {
        if ((mask & node->data->GetTypeBits()) != 0)
            ++count;
    }
    return count;
}

// ObjectList::CollectInSphere -- FUN_06cf5020. A negative radius takes every matching
// object without a distance test. x87: the squared radius is stored as a float, the
// distance (dx*dx + dz*dz) + dy*dy stays at extended precision.
unsigned int CObjectList::CollectInSphere(unsigned int* outIDs, unsigned int maxCount,
                                           Vector const* pos, float radius,
                                           unsigned int typeMask) const
{
    float const radiusSq = (float)((double)radius * (double)radius);
    unsigned int count = 0;
    if (maxCount == 0)
        return 0;

    MetaNode<CSrvGameObject>* node = nullptr;
    do
    {
        node = (node == nullptr) ? m_Head : node->next;
        if (node == nullptr)
            break;

        CSrvGameObject* const wrapper = node->data;
        if (wrapper == nullptr)
            continue;
        CObject* const raw = wrapper->m_Object;
        if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SIMPLE))
            continue;
        CSimple* const simple = static_cast<CSimple*>(raw);
        if ((simple->m_TypeBits & typeMask) == 0)
            continue;
        if ((typeMask & OBJ_SHIP_MASK) != 0 && wrapper->IsDestroyed())
            continue;

        if ((double)radius < 0.0)
        {
            outIDs[count] = simple->m_ID;
            ++count;
            continue;
        }

        double const dx = (double)pos->x - (double)simple->m_WorldPosition.x;
        double const dy = (double)pos->y - (double)simple->m_WorldPosition.y;
        double const dz = (double)pos->z - (double)simple->m_WorldPosition.z;
        double const distSq = (dx * dx + dz * dz) + dy * dy;
        if (distSq <= (double)radiusSq)
        {
            outIDs[count] = simple->m_ID;
            ++count;
        }
    } while (count < maxCount);
    return count;
}

// ObjectList::find_by_id -- FUN_06cf4f00: the first node whose get_id() matches, or null.
MetaNode<CSrvGameObject>* CObjectList::FindByID(unsigned int id) const
{
    MetaNode<CSrvGameObject>* node = nullptr;
    for (;;) {
        node = (node == nullptr) ? m_Head : node->next;
        if (node == nullptr)
            break;
        if (node->data->GetID() == id)
            break;
    }
    return node;
}
