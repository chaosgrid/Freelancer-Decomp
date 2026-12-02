// The per-frame observer update that tells each client about the objects it can see (create,
// update and destroy records, within the bandwidth budget), and StarSystem::DamageObject, the
// damage fan-out. These are the only two callers of the Observer entry points.
//
// Retail: Server.dll, class Observer.

#include "../../include/server_pub.h"
#include "../../include/server_playerdata.h"
#include "../../include/common_misc.h"       // DamageList / DamageEntry, SUBOBJ_ID_NONE
#include "../../include/common_physys.h"     // Quaternion
#include "../../include/common_csys.h"       // Matrix
#include "../../include/x86math.h"           // CI3DMathEngine::MatrixToQuaternion
#include "../../include/common_cobject.h"
#include "../../include/common_cequip.h"
#include "../../include/common_archetype.h"
#include "../../include/server_createinfo.h"
#include "../../include/server_gameobject.h"
#include "../../include/server_sysdb.h"
#include "../../include/rpc_iclient.h"
#include "../../include/rpc_iclient_args.h"
#include "../../include/server_types.h"   // XSetTarget (IClient::SendCommonSetTarget)
#include "../server_internal.h"

#include <cstdlib>
#include <list>
#include <vector>

//   FUN_06cf53e0  Observer::update
//   FUN_06d0b800  StarSystem::DamageObject
// plus the PlayerData helper FUN_06d4f430 the second one needs. These are the only two
// callers of the Observer entry points.
// ===========================================================================
// The bandwidth governor. Every phase of the observer update re-asks
// IClient::GetLinkSaturation (vt+0x50) and stops once the answer is >= 0.9
// (six sites, all against the double 0.9 at .rdata:06d66990; compared in double
// precision). rpclocal's IClient answers a constant 0.0 (.text:06d8f0b0), so
// against the local transport the gate never trips.
// ===========================================================================
static double const BANDWIDTH_CEILING = 0.9;

// g_ClientInterface (.data:DAT_06d8fb14) is called through without a null test.
static bool HasBandwidth(unsigned int playerID)
{
    return g_ClientInterface->GetLinkSaturation(playerID) < BANDWIDTH_CEILING;
}

// ObserverTrackedList -- Observer+0x08, retail's std::list<SystemTrackedObject*>. See
// server_sysdb.h.

// Inside FUN_06cf51e0.
ObserverTrackedList::ObserverTrackedList()
{
    // Retail's allocator byte is a leftover argument byte with no value; the port writes 0.
    alloc = 0;
    SystemTrackedNode* const sentinel = new SystemTrackedNode;
    sentinel->next = sentinel;
    sentinel->prev = sentinel;
    head = sentinel;
    size = 0;
}

// FUN_06cf51e0 -- Observer's constructor; members in retail's order. +0x04 and +0x2C are
// not written, in retail or here.
CObserver::CObserver(unsigned int inPlayerID)
    : m_Tracked()
    , m_PendingDamageIDs()
{
    m_ShipGone = 0;
    m_ElapsedTime = 0.0;
    m_PlayerID = inPlayerID;
    m_Position = {0.0f, 0.0f, 0.0f};
}

// Inside FUN_06d0f6d0.
ObserverTrackedList::ObserverTrackedList(ObserverTrackedList const& source)
{
    alloc = source.alloc;
    SystemTrackedNode* const sentinel = new SystemTrackedNode;
    sentinel->next = sentinel;
    sentinel->prev = sentinel;
    head = sentinel;
    size = 0;

    // The record pointers are copied: the RECORD is shared, not duplicated.
    SystemTrackedNode* const srcSentinel = source.head;
    for (SystemTrackedNode* src = srcSentinel->next; src != srcSentinel; src = src->next) {
        SystemTrackedNode* const node = new SystemTrackedNode;
        node->next = sentinel;
        node->prev = sentinel->prev;
        sentinel->prev = node;
        node->prev->next = node;
        node->data = src->data;
        ++size;
    }
}

// FUN_06d0f6d0 -- Observer's copy constructor, compiled as std::list's _Construct (a
// placement new). Callers: list::insert (StarSystem::AddPlayer) and StarSystem's copy
// constructor (FUN_06d109c0). +0x04 and +0x2c are not written.
CObserver::CObserver(CObserver const& source)
    : m_Tracked(source.m_Tracked)
    , m_PendingDamageIDs(source.m_PendingDamageIDs)
{
    m_ShipGone = source.m_ShipGone;
    m_ElapsedTime = source.m_ElapsedTime;
    m_PlayerID = source.m_PlayerID;
    m_Position = source.m_Position;
}

// The tail of FUN_06cf52d0, MSVC6's ~list(). ~Observer's body has already emptied the
// list, so the walk finds nothing, in retail as here.
ObserverTrackedList::~ObserverTrackedList()
{
    SystemTrackedNode* const sentinel = head;
    SystemTrackedNode* node = sentinel->next;
    while (node != sentinel) {
        SystemTrackedNode* const next = node->next;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        delete node;
        --size;
        node = next;
    }
    delete sentinel;
    head = nullptr;
    size = 0;
}

// FUN_06cf52d0 -- ~Observer. Its scalar deleting destructor (FUN_06cf52b0) is vtable slot
// 0; every retail dispatch passes flag 0.
CObserver::~CObserver()
{
    // No null test on the list head; both constructors always allocate the sentinel.
    SystemTrackedNode* const sentinel = m_Tracked.head;
    SystemTrackedNode* node;
    // Pass 1: every RECORD (its CRemotePhysicsSimulation destroyed with it).
    for (node = sentinel->next; node != sentinel; node = node->next) {
        delete node->data;
    }
    // Pass 2: every node erased.
    node = sentinel->next;
    while (node != sentinel) {
        SystemTrackedNode* const next = node->next;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        delete node;
        --m_Tracked.size;
        node = next;
    }
    // ~m_PendingDamageIDs, then ~Tracked, follow.
}

// ---------------------------------------------------------------------------
// Wire records sent from here (layouts from the raw stores):
//
// IClient +0x010 SendCommonSetTarget (ch1 op 0x04, packet 0x2c): XSetTarget
//   {ObjectId, SubObjId, Pad, TargetObjectId, targetSubObjID, Pad}, the same 0x10 bytes
//   IServer::SetTarget takes. A `PUSH EAX` at .text:06cf591c shifts ESP mid-build, so
//   the store that looks like it hits +0x08 actually writes SubObjId at +0x04.
//
// IClient +0x0dc SendServerDestroyObject (ch2 op 0x06, 0x28): ServerDestroyObjectInfo,
//   +0x00 object id, byte +0x04 kind (always 0 here) plus pad. A `PUSH EDX` at
//   .text:06cf5cad shifts ESP, so the id goes first despite the face-value offsets.
//
// IClient +0x0d8 SendCommonUpdateObject (ch1 op 0x01, 0x4c): CommonUpdateObjectInfo,
//   +0x00 id, +0x04..+0x10 quaternion, +0x14..+0x1c position, +0x20 (float) ElapsedTime,
//   +0x24 CShip::Throttle (+0x29c; moved as a dword but a float), +0x28 byte seeded 0xff
//   and replaced by get_behavior_id() (vt+0x148) only for ships.
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// .text:06cf58de .. .text:06cf5a20 -- what the CREATESHIP branch does after the create
// packet: tell the client what the ship, then each of its guns, is aiming at.
// ---------------------------------------------------------------------------
static void SendShipTargets(unsigned int playerID, CShip* ship)
{
    // No null test on the ship; the only caller passes an already narrowed, non-null one.

    // The sub-target is read even when the target is null.
    IObjRW* const target = ship->GetTarget();
    unsigned short const subTarget = ship->GetSubTarget();
    if (target != nullptr) {
        SetTargetInfo msg;
        msg.objectID = ship->m_ID;                 // CShip+0xb0
        msg.subObjID = SUBOBJ_ID_NONE;
        msg.Pad_0x06 = 0;
        msg.targetObjectID = target->GetID();
        msg.targetSubObjID = subTarget;
        msg.Pad_0x0e = 0;
        g_ClientInterface->SendCommonSetTarget(playerID, msg);
    }

    // The ship's CEquipManager (+0xe4) with mask 0x80. The loop ends on the first null
    // CEGun::cast (end of traversal or a non-gun), it does not skip and keep walking.
    EquipTraverser walk(EQUIP_TYPE_GUN);
    for (;;) {
        CEGun* const gun = CEGun::Cast(ship->m_EquipManager.Traverse(walk));
        if (gun == nullptr)
            break;

        // The out-parameters are seeded before the call.
        CSimple* gunTarget = nullptr;
        unsigned short gunSub = SUBOBJ_ID_NONE;
        gun->GetTarget(gunTarget, gunSub);
        if (gunTarget == nullptr)
            continue;

        SetTargetInfo msg;
        // Retail reads the CREATESHIP record's +0x04, which FUN_06d07690 fills from
        // CShip+0xb0 -- the same ship id.
        msg.objectID = ship->m_ID;
        msg.subObjID = gun->m_ID;                  // CEquip+0x08
        msg.Pad_0x06 = 0;
        msg.targetObjectID = gunTarget->m_ID;
        msg.targetSubObjID = gunSub;
        msg.Pad_0x0e = 0;
        g_ClientInterface->SendCommonSetTarget(playerID, msg);
    }
}

// ===========================================================================
// FUN_06cf53e0 -- Observer::update(double Dt).
// ===========================================================================
void CObserver::Update(double dt)
{
    // No test on the view (thiscall on the list element).

    // Multiplayer only. This returns before the clock at +0x30 is touched, so
    // ElapsedTime never advances in single player.
    if (SinglePlayer())
        return;

    unsigned int const playerID = this->m_PlayerID;

    m_ElapsedTime += dt;

    // Refresh the observer's position (View+0x3c) from the player's ship
    // (PlayerData::m_ShipObjectID). No PlayerDB::is_valid: the slot is indexed raw off
    // Players. The lookup is FUN_06d006c0; a failed lookup skips the copy.
    {
        unsigned int const shipID = g_Players[playerID].GetShipObjectID();
        CSrvGameObject* const self = Server_LookupGameObject(shipID);
        if (self != nullptr)
            this->m_Position = self->GetPosition();
    }

    // Three empty working lists (retail: FUN_06cfc340, MSVC6 std::list::_Buynode).
    std::list<SystemTrackedObject*> uncreated;   // not on the client yet
    std::list<SystemTrackedObject*> created;     // already on the client
    std::list<SystemTrackedObject*> pending;     // needs an UPDATEOBJECT

    // -----------------------------------------------------------------------
    // Phase 1 -- split the tracked list on createdOnClient (record +0x2f0); the
    // created half also gets its CRemotePhysicsSimulation stepped with the caller's Dt.
    // -----------------------------------------------------------------------
    {
        // Neither a node nor its record is null-tested.
        SystemTrackedNode* const sentinel = m_Tracked.head;
        for (SystemTrackedNode* node = sentinel->next; node != sentinel;
             node = node->next) {
            SystemTrackedObject* const record = node->data;
            if (record->createdOnClient) {
                created.push_back(record);
                record->simulation.Doit(dt);
            } else {
                uncreated.push_back(record);
            }
        }
    }

    // -----------------------------------------------------------------------
    // Phase 2 -- for every record the client does not have yet, send the matching
    // CREATE* packet if the player can see it now.
    // -----------------------------------------------------------------------
    if (!HasBandwidth(playerID))
        return;

    for (std::list<SystemTrackedObject*>::iterator it = uncreated.begin();
         it != uncreated.end(); ++it) {
        // No null test on the record.
        SystemTrackedObject* const record = *it;
        CSrvGameObject* const obj = record->object;

        // FUN_06cf7260.
        if (!ShouldBeVisible(obj))
            continue;
        // The gauge is re-checked before every send.
        if (!HasBandwidth(playerID))
            return;

        // A null object is not skipped: FUN_06cf7260 answers true for null, every
        // narrowing below fails, and the record is still marked created. Skipping it
        // would leave the record in the uncreated half for ever.

        // Narrowings of the same CObject, tested in retail order Loot (0x803), Ship
        // (0x503), CounterMeasure (0x17), Mine (0xf), Guided (0xa7).
        CObject* const raw = (obj != nullptr) ? obj->Cobj() : nullptr;
        unsigned int const cls =
            (raw != nullptr) ? (unsigned int)raw->m_ObjectClass : 0;
        bool const isLoot = (raw != nullptr) && (cls & CObject::CLASS_LOOT) == CObject::CLASS_LOOT;
        bool const isShip = (raw != nullptr) && (cls & CObject::CLASS_SHIP) == CObject::CLASS_SHIP;
        bool const isCounter = (raw != nullptr) && (cls & CObject::CLASS_COUNTER_MEASURE) == CObject::CLASS_COUNTER_MEASURE;
        bool const isMine = (raw != nullptr) && (cls & CObject::CLASS_MINE) == CObject::CLASS_MINE;
        bool const isGuided = (raw != nullptr) && (cls & CObject::CLASS_GUIDED) == CObject::CLASS_GUIDED;

        if (isLoot) {
            // CREATELOOT, IClient +0x0c0: a 0x48-byte LootDesc filled by FUN_06d07b90
            // and the 0x14-byte request that points at it. The caller pre-zeroes
            // +0x00..+0x18 and seeds +0x44 = 1, +0x45 = 0, +0x46 = 0; the builder then
            // overwrites +0x45 and the caller +0x46.
            CLoot* const loot = static_cast<CLoot*>(raw);
            ServerLootDesc desc;
            desc.m_LootID = 0;
            desc.m_ContentsNickname = 0;
            desc.m_ContentsHitPts = 0.0f;
            desc.m_Units = 0;
            desc.m_ContainerNickname = 0;
            desc.m_HitPts = 0.0f;
            desc.m_NameOverride = 0;
            desc.Field_0x44 = 1;
            desc.m_Temporary = 0;
            desc.m_MarkedBy = 0;
            desc.Pad47 = 0;
            ServerLootDescFill(&desc, loot);
            // The first of two IsMarkedBy calls lands in the record.
            desc.m_MarkedBy =
                (unsigned char)(obj->IsMarkedBy(playerID) ? 1 : 0);

            ServerCreateLootRequest req;
            req.ownerID = loot->m_OwnerID;    // CLoot+0xe4
            req.kind = 5;
            req.items = &desc;
            req.count = 1;
            req.Pad0a[0] = 0;
            req.Pad0a[1] = 0;
            req.Pad11[0] = 0;
            req.Pad11[1] = 0;
            req.Pad11[2] = 0;
            // Retail calls IsMarkedBy a second time with the same argument.
            req.markedBy =
                (unsigned char)(obj->IsMarkedBy(playerID) ? 1 : 0);
            req.temporary = (unsigned char)(loot->m_Temporary ? 1 : 0);

            g_ClientInterface->SendServerCreateLoot(playerID, req);
        } else if (isShip) {
            // CREATESHIP, IClient +0x0bc: the 0xe0-byte CShipCreateInfo (base ctor
            // FUN_06cf63f0, filled by FUN_06d07690, destroyed by FUN_06cf64d0).
            CShip* const ship = static_cast<CShip*>(raw);
            CShipCreateInfo info;
            CShipCreateInfoFill(&info, ship);

            // Record +0xd4 = PlayerData::m_RepVibe (Players + id*0x418 - 0x100), indexed
            // raw without PlayerDB::is_valid.
            info.m_VibeOtherGroupID = g_Players[playerID].GetRepVibe();
            // Record +0xa8 (FUN_06cef450).
            info.m_MarkedBy =
                (unsigned char)(obj->IsMarkedBy(playerID) ? 1 : 0);

            g_ClientInterface->SendServerCreateShip(playerID, info);

            // Not part of the record: the ship's current target, then one SETTARGET per gun.
            SendShipTargets(playerID, ship);
        } else if (isCounter) {
            // CREATECOUNTER, IClient +0x0cc, filled by FUN_06d07c80. The caller zeroes
            // +0x00..+0x08, writes SUBOBJ_ID_NONE at +0x0c and zero-constructs Vectors at
            // +0x10, +0x2c and +0x38 (the last is how +0x38 is known to be a Vector).
            ServerCreateProjectileInfo info;
            info.objID = 0;
            info.archetypeNickname = 0;
            info.ownerID = 0;
            info.subObjID = SUBOBJ_ID_NONE;
            info.Pad0e = 0;
            info.position = {0.0f, 0.0f, 0.0f};
            info.velocity = {0.0f, 0.0f, 0.0f};
            info.angularVelocity = {0.0f, 0.0f, 0.0f};
            info.ownerPlayer = 0;
            ServerCreateProjectileInfoFill(&info, static_cast<CProjectile*>(raw));

            // SendServerCreateCounter and SendServerCreateGuided take the player id by
            // reference (&View->PlayerId, as the notifier FUN_06cf6bc0 also passes); the
            // other create slots take a value.
            g_ClientInterface->SendServerCreateCounter(this->m_PlayerID, info);
        } else if (isMine) {
            // CREATEMINE, IClient +0x0c4: the same preparation and builder (FUN_06d07c80)
            // as the countermeasure, but a by-value player id.
            ServerCreateProjectileInfo info;
            info.objID = 0;
            info.archetypeNickname = 0;
            info.ownerID = 0;
            info.subObjID = SUBOBJ_ID_NONE;
            info.Pad0e = 0;
            info.position = {0.0f, 0.0f, 0.0f};
            info.velocity = {0.0f, 0.0f, 0.0f};
            info.angularVelocity = {0.0f, 0.0f, 0.0f};
            info.ownerPlayer = 0;
            ServerCreateProjectileInfoFill(&info, static_cast<CProjectile*>(raw));

            g_ClientInterface->SendServerCreateMine(playerID, info);
        } else if (isGuided) {
            // CREATEGUIDED, IClient +0x0c8: the 0x38-byte record filled by FUN_06d07d40.
            // Retail pre-initialises nothing; the builder writes every field except the
            // two 2-byte pads, which the port zeroes.
            CGuided* const guided = static_cast<CGuided*>(raw);
            ServerCreateGuidedInfo info;
            info.Pad26 = 0;
            info.Pad36 = 0;
            ServerCreateGuidedInfoFill(&info, guided);

            // By-reference player id, as for CREATECOUNTER.
            g_ClientInterface->SendServerCreateGuided(this->m_PlayerID, info);

            // One SETTARGET for the missile's own target (CGuided+0xb0 id, +0xf8
            // sub-target). Retail loads the sub-target before the null test.
            IObjRW* const target = static_cast<IObjRW*>(guided->GetTarget());
            if (target != nullptr) {
                SetTargetInfo msg;
                msg.objectID = guided->m_ID;
                msg.subObjID = SUBOBJ_ID_NONE;
                msg.Pad_0x06 = 0;
                msg.targetObjectID = target->GetID();
                msg.targetSubObjID = guided->m_SubTarget;
                msg.Pad_0x0e = 0;
                // By-value player id here.
                g_ClientInterface->SendCommonSetTarget(playerID, msg);
            }
        }

        // Whatever branch ran, including none matching (LAB_06cf5bff), the record
        // is marked created and its simulation reset.
        record->createdOnClient = true;
        created.push_back(record);
        record->simulation.Reset();
    }

    // -----------------------------------------------------------------------
    // Phase 3 -- for everything the client already has: destroy it on the client
    // when it went out of view, otherwise ask the simulation whether it needs a resync.
    // -----------------------------------------------------------------------
    for (std::list<SystemTrackedObject*>::iterator it = created.begin();
         it != created.end(); ++it) {
        if (!HasBandwidth(playerID))
            return;

        // No null test on the record or its object anywhere in this phase.
        SystemTrackedObject* const record = *it;
        CSrvGameObject* const obj = record->object;

        if (!ShouldBeVisible(obj)) {
            // Clearing the flag lets the next frame's phase 2 create it again.
            ServerDestroyObjectInfo msg;
            msg.objectID = obj->GetID();
            msg.destroyType = 0;               // retail stores a dword 0 at +0x04
            msg.Pad_0x05[0] = 0;
            msg.Pad_0x05[1] = 0;
            msg.Pad_0x05[2] = 0;
            g_ClientInterface->SendServerDestroyObject(playerID, msg);
            record->createdOnClient = false;
            continue;
        }

        Vector const& position = obj->GetPosition();
        Quaternion orient;
        Server_MatrixToQuat(orient, obj->GetOrientation());

        // Only unowned objects are resynced. Retail reads +0xb4 through the CSimple
        // narrowing even when it is null (.text:06cf5d15); the port does the same.
        unsigned int const ownerPlayer = obj->Csimple()->m_OwnerPlayer;
        if (ownerPlayer != 0)
            continue;

        // Retail tests for exactly 1.
        if (!record->simulation.CheckForSync(this->m_Position, position, orient))
            continue;

        // Insert into Pending in descending GetSimulationTime() order (simulation
        // +0x2c0, record +0x2c8), so the record longest without an update is served
        // first from the remaining bandwidth. No slot found appends.
        double const ours = record->simulation.GetSimulationTime();
        std::list<SystemTrackedObject*>::iterator where = pending.begin();
        while (where != pending.end()) {
            // The neighbour record is read unguarded.
            SystemTrackedObject* const other = *where;
            if (other->simulation.GetSimulationTime() <= ours)
                break;
            ++where;
        }
        pending.insert(where, record);
    }

    // -----------------------------------------------------------------------
    // Phase 4 -- drain Pending into UPDATEOBJECT packets until the gauge fills.
    // -----------------------------------------------------------------------
    for (std::list<SystemTrackedObject*>::iterator it = pending.begin();
         it != pending.end(); ++it) {
        if (!HasBandwidth(playerID))
            return;

        // Record and object read unguarded.
        SystemTrackedObject* const record = *it;
        CSrvGameObject* const obj = record->object;

        Vector const& position = obj->GetPosition();
        Quaternion orient;
        Server_MatrixToQuat(orient, obj->GetOrientation());

        CommonUpdateObjectInfo msg;
        msg.objectID = obj->GetID();
        msg.throttle = 0.0f;         // the non-ship default
        msg.Pad_0x29[0] = 0;
        msg.Pad_0x29[1] = 0;
        msg.Pad_0x29[2] = 0;
        msg.orientation = orient;
        msg.position = position;
        // The observer clock crosses the wire narrowed to a float.
        msg.timestamp = (float)m_ElapsedTime;
        // Only the ship path replaces this.
        msg.state = 0xff;

        CObject* const raw = obj->Cobj();
        CShip* const ship = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
        if (ship != nullptr) {
            msg.throttle = ship->GetThrottle();   // retail CShip+0x29c
            // get_behavior_id (vt+0x148), stored as a byte.
            msg.state =
                (unsigned char)obj->GetBehaviorID();
        }

        g_ClientInterface->SendCommonUpdateObject(playerID, msg);

        // The same sample goes to the record's own simulation (CRemotePhysicsSimulation
        // vt+4) as (position, quaternion, ElapsedTime). The decompiler shows the
        // orientation as arg 0; a stack-adjusted read at .text:06cf5fdf makes it the
        // position. The quaternion is the one the packet carries; the clock goes as a
        // double here, unlike the float on the wire.
        record->simulation.RemoteUpdate(position, orient, m_ElapsedTime);
    }

    // -----------------------------------------------------------------------
    // Phase 5 -- the deferred-damage retry.
    // -----------------------------------------------------------------------
    if (!HasBandwidth(playerID))
        return;

    // Collect the pending ids whose objects are visible again.
    std::vector<CSrvGameObject*> retry;
    for (std::set<unsigned int>::const_iterator it = m_PendingDamageIDs.begin();
         it != m_PendingDamageIDs.end(); ++it) {
        // FUN_06d006c0; a failed lookup becomes a null object, rejected here.
        CSrvGameObject* const obj = Server_LookupGameObject(*it);
        if (obj == nullptr)
            continue;
        if (!ShouldBeVisible(obj))
            continue;
        retry.push_back(obj);
    }

    for (std::vector<CSrvGameObject*>::iterator it = retry.begin();
         it != retry.end(); ++it) {
        if (!HasBandwidth(playerID))
            return;

        CSrvGameObject* const obj = *it;
        if (obj == nullptr)
            continue;

        // Retail builds the DamageList in place: +0x0c = 0, +0x10 cause = 0x19,
        // +0x14 = 0, +0x18 = 0.
        DamageList damage;
        damage.SetDestroyed(false);
        // Retail's DmgCauseToString returns "???" for every cause (.text:062bbce0); the
        // enumerator name is the port's (common_misc.h).
        damage.SetCause(DamageCause::INITIAL_SYNC);
        damage.SetInflictorID(0);
        damage.SetInflictorOwnerPlayer(0);

        // vt+0x1a8; the pushed 0x40000000 is the float 2.0f, not a bitmask (see
        // GameObject::GetDamageList in server_gameobject.h).
        obj->GetDamageList(damage, 2.0f);

        if (!damage.m_Entries.empty()) {
            g_ClientInterface->SendServerDamageObject(playerID, obj->GetID(), damage);
        }

        // Retail re-asks get_id(). The erase is unconditional, so an object with no
        // damage to report leaves the queue too.
        m_PendingDamageIDs.erase(obj->GetID());
    }

    // Retail: FUN_06d07690 builds a DamageList of every shield's hit points
    // (CEquipTraverser 0x100, CEquip vt+0x3c) and destroys it without storing it, so
    // CEqObjCreateInfo's DamageList (+0x8c) crosses the wire empty from all three callers
    // (.text:06cf588a, .text:06d0843e, .text:06d0d256). A joining client gets item health
    // from the record's EquipDesc vector (+0x70, get_equip_desc_list) and group health
    // from its CollisionGroupDesc list (+0x80); shield hit points arrive only with the
    // object's next DAMAGEOBJECT. Solars are re-synced by StarSystem::AddPlayer
    // (cause 0x19, .text:06d07f56) and by the deferred-damage retry above.
}

// ===========================================================================
// FUN_06d4f430 -- PlayerData::SetCollisionGroupHealth. Health is the
// group's relative health (sole caller .text:06d0ba27 passes
// CArchGroup::GetRelativeHealth rounded to float).
// ===========================================================================
void PlayerData::SetCollisionGroupHealth(unsigned short groupID, float health)
{
    for (std::list<CollisionGroupDesc>::iterator it = m_CollisionGroups.begin();
         it != m_CollisionGroups.end(); ++it) {
        if (it->id == groupID) {
            it->health = health;
            return;
        }
    }
    // Retail falls off the end of the walk with no diagnostic at all.
}

// ===========================================================================
// FUN_06d0b800 -- StarSystem::DamageObject(IObjRW*, DamageList&). Three callers,
// all thiscall on a StarSystem: .text:06ceb4bf, .text:06ceef18, .text:06cf28bb.
// Retail reuses the incoming param_1 stack slot as scratch for the owner id it hands
// to PlayerDB::is_valid, and the allocator byte read from the param_2 slot is an
// MSVC6 allocator<> temporary with no value.
// ===========================================================================
void CStarSystem::DamageObject(CSrvGameObject* obj, DamageList* damage)
{
    // No null test on the system, the object or the damage list.

    if (damage->m_Entries.empty())
        return;

    unsigned int const objID = obj->GetID();

    // -----------------------------------------------------------------------
    // Part 1 -- mirror the damage into the owning player's PlayerData, only when
    // the damaged object is that player's current ship.
    // -----------------------------------------------------------------------
    // Read through the CSimple narrowing with no null test.
    unsigned int const ownerPlayer = obj->Csimple()->m_OwnerPlayer;

    CObject* const raw = obj->Cobj();
    // 0x103 is common to CLASS_SOLAR, CLASS_SHIP and CLASS_LOOT and absent from
    // CLASS_ASTEROID: "is a CEqObj".
    CEqObj* const eqObj = ObjectCast<CEqObj>(raw, CObject::CLASS_EQ_OBJ);

    bool const mirror =
        g_Players.IsValid(ownerPlayer) &&
        g_Players[ownerPlayer].GetShipObjectID() == objID &&
        eqObj != nullptr;

    if (mirror) {
        PlayerSlot& slot = g_Players[ownerPlayer];
        for (std::list<DamageEntry>::const_iterator it = damage->m_Entries.begin();
             it != damage->m_Entries.end(); ++it) {
            DamageEntry const& entry = *it;

            if (SubObjectID::IsEquipID(entry.m_SubObjID)) {
                // DamageEntry::Fate (entry +0x08): still there, or gone.
                if (entry.m_Fate == DamageEntry::SubObjFate::NONE) {
                    // The live equip describes itself into the player's own list.
                    EquipDesc desc;
                    CEquip* const equip =
                        eqObj->m_EquipManager.FindByID(entry.m_SubObjID);
                    if (equip == nullptr)
                        continue;
                    // CEquip::GetEquipDesc (vt+0x28).
                    if (!equip->GetEquipDesc(desc))
                        continue;
                    // The fifth argument is Desc+0x0c (m_Equipped), so damage keeps the
                    // mount state; retail's sixth argument is an unused zero, omitted.
                    slot.ModifyEquipment(desc.GetID(), desc.GetHardpoint(), desc.GetCount(),
                                          desc.GetStatus(), desc.IsEquipped());
                } else {
                    slot.RemoveEquipment(entry.m_SubObjID, -1,
                                          /*bNotify*/false);
                }
            } else if (SubObjectID::IsArchGroupID(entry.m_SubObjID)) {
                // A collision group stores the group's current relative health
                // (CArchGroup::GetRelativeHealth, rounded to float), not the entry's
                // hit points.
                ArchGroup* const group =
                    eqObj->m_ArchGroups.FindByID(entry.m_SubObjID);
                if (group == nullptr)
                    continue;
                slot.SetCollisionGroupHealth(entry.m_SubObjID,
                                                (float)group->GetRelativeHealth());
            } else if (entry.m_SubObjID == SUBOBJ_ID_ROOT) {
                // The hull lands in m_RelativeHealth.
                slot.SetRelativeHealth(eqObj->GetRelativeHealth(),
                                         /*bNotify*/false);
            }
        }
    }

    // -----------------------------------------------------------------------
    // Part 2 -- build the reduced list and tell every player in this system.
    // -----------------------------------------------------------------------

    // Empty; the cause (+0x10) stays 0 here, unlike the 0x19 the observer update writes.
    DamageList reduced;

    // Only a solar (CLASS_SOLAR, 0x303) gets a reduced list: the entries whose
    // sub-object was actually destroyed or separated.
    bool const isSolar =
        raw != nullptr && IsObjectClass(raw, CObject::CLASS_SOLAR);
    if (isSolar) {
        for (std::list<DamageEntry>::const_iterator it = damage->m_Entries.begin();
             it != damage->m_Entries.end(); ++it) {
            if (it->m_Fate != DamageEntry::SubObjFate::NONE)
                reduced.m_Entries.push_back(*it);
        }
        reduced.m_Count = (int)reduced.m_Entries.size();
    }

    // Fan out over StarSystem::m_PlayerListHead (+0xc); each node's Observer is
    // embedded at node+0x08 (an address, not a load). No null test on the head or a
    // node; the walk stops only at the sentinel.
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next) {
        node->view.DamageObject(objID, damage, &reduced);
    }
}

// ===========================================================================
// FUN_06cf4f40 (thiscall on the list) -- update every object (vt+0x16c); one that
// answers false is unlinked (MetaList::remove inlined) and appended to Deferred
// (FUN_06d11850 is Deferred's AllocNode). No null test on Data.
// ===========================================================================
void CObjectList::Tick(float dt, CObjectList* deferred)
{
    SystemListNode* node = nullptr;
    while (Traverse(node, true))
    {
        if (node->data->Update(dt))
            continue;
        CSrvGameObject* const data = node->data;
        Remove(node);
        deferred->Append(data);
    }
}

// FUN_06cf65b0 (thiscall on the view); only caller StarSystem::SPObjUpdate. The update
// goes to the client only once the object was created there, but the simulation is
// always fed.
void CObserver::SendObjectUpdate(CommonUpdateObjectInfo const* rec)
{
    if (SinglePlayer())
        return;

    for (SystemTrackedNode* node = this->m_Tracked.head->next; node != this->m_Tracked.head; node = node->next)
    {
        SystemTrackedObject* const tracked = node->data;
        if (tracked->object->GetID() != rec->objectID)
            continue;

        if (tracked->createdOnClient)
            ::g_ClientInterface->SendCommonUpdateObject(m_PlayerID, *rec);

        tracked->simulation.RemoteUpdate(rec->position, rec->orientation,
                                         (double)rec->timestamp);
        return;
    }
}

// ===========================================================================
// The five "create this object on that player's client" notifiers. Declared in
// server_sysdb.h. Retail's source file for all five is Observer.cpp (.rdata:06d669dc),
// not StarSys.cpp; RTTI .?AVObserver@@ names the class.
// ===========================================================================

static char const g_ObserverCppPath[] =
    "E:\\FL\\Scratch\\Source\\Server\\space\\Observer.cpp";

// FUN_06cf6630 -- CREATESHIP. The odd one out: it does NOT consult ShouldBeVisible or set
// createdOnClient, and sends only in SINGLE player (consistent, since AddTrackedObject
// seeds the flag from SinglePlayer()). In multiplayer it only registers the ship and lets
// the per-frame range check send the create later.
void CObserver::CreateShipForPlayer(CShipCreateInfo* info, CSrvGameObject* obj)
{
    // No test of View or Obj, nor on the (& 3) narrowing; every object here is a ship.
    unsigned int const ownerPlayer = obj->Csimple()->m_OwnerPlayer;

    // A player is never told to create their own ship.
    if (ownerPlayer == m_PlayerID)
        return;

    if (m_ShipGone != 0)
        return;

    if (obj->IsDestroyed()) {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Ship(%d) 'dead' before creation packet sent.",
              g_ObserverCppPath, 0x19b, obj->GetID());
        return;
    }

    // The record is discarded here, unlike in the other four.
    AddTrackedObject(obj);

    if (!SinglePlayer())
        return;

    // Raw slot, no is_valid; the same value goes into CREATESOLAR's payload.
    info->m_VibeOtherGroupID = g_Players[m_PlayerID].GetRepVibe();

    // The player id goes by VALUE.
    g_ClientInterface->SendServerCreateShip(m_PlayerID, *info);
}

// FUN_06cf66f0 (thiscall on the view). A dynamic solar is sent even out of range. Unlike
// the other notifiers a solar never gets a tracked record.
void CObserver::CreateSolarForPlayer(CSolarCreateInfo* info, CSrvGameObject* obj)
{
    if (m_ShipGone != 0)
        return;
    if (!ShouldBeVisible(obj) && info->m_Dynamic == 0)
        return;
    g_ClientInterface->SendServerCreateSolar(m_PlayerID, *info);
}

// FUN_06cf6730 (thiscall on the view): the ship's equipment list, only for a tracked
// object already created on the client. NO null test on the CShip narrowing: retail calls
// through it.
void CObserver::SendRemoteCargoUpdate(CSrvGameObject* obj)
{
    SystemTrackedNode* const head = m_Tracked.head;
    SystemTrackedNode* node = head->next;
    for (; node != head; node = node->next)
    {
        if (node->data->object == obj)
            break;
    }
    if (node == head)
        return;
    if (!node->data->createdOnClient)
        return;

    EquipDescVector items;
    CObject const* const cobj = obj->Cobject();
    CShip const* ship = ObjectCast<CShip>(cobj, CObject::CLASS_SHIP);
    ship->GetEquipDescList(items);
    g_ClientInterface->SendServerRemoteObjectCargoUpdate(m_PlayerID, ship->m_ID, items, 1);
}

// The mask FUN_06cf6820's third exit tests GetTypeBits against: every OBJECT_TYPE bit
// below 0x10000 except WAYPOINT (0x200), per Common.dll's DecodeType table
// (.data:063ec810). So it reads "a solar, not a waypoint": static system furniture the
// client builds from the system ini, which is why retail still sends the destroy for an
// object never in this player's tracked list. Ships, projectiles, mines, loot and
// asteroids stay silent.
static unsigned int const SOLAR_TYPE_BITS = OBJ_SOLAR_NO_WAYPOINT_MASK;

// FUN_06cf6820. Returns nothing in retail; the bool says whether the record was found and
// dropped, which the callers ignore.
bool CObserver::OnObjectDestroyed(CSrvGameObject* obj, int kind)
{
    // No null test on View or Obj.

    // Built BEFORE the search and reused on every exit. Retail stores Kind as a whole
    // dword, so its upper three bytes land in the pad.
    ServerDestroyObjectInfo wire;
    wire.objectID = obj->GetID();
    unsigned int const kindDword = (unsigned int)kind;
    wire.destroyType = (unsigned char)(kindDword & 0xff);
    wire.Pad_0x05[0] = (unsigned char)((kindDword >> 8) & 0xff);
    wire.Pad_0x05[1] = (unsigned char)((kindDword >> 16) & 0xff);
    wire.Pad_0x05[2] = (unsigned char)((kindDword >> 24) & 0xff);

    SystemTrackedNode* const node = FindByID(wire.objectID);

    if (node == nullptr) {
        // Not tracked. Retail still tells the client when the object belonged to this very
        // player (OwnerPlayer read through the narrowing with no null test)...
        unsigned int const ownerPlayer = obj->Csimple()->m_OwnerPlayer;
        if (ownerPlayer == m_PlayerID) {
            g_ClientInterface->SendServerDestroyObject(m_PlayerID, wire);
            return false;
        }

        // ...or when it is a solar other than a waypoint (SOLAR_TYPE_BITS): those exist on
        // the client whether or not this player ever tracked them.
        if ((obj->GetTypeBits() & SOLAR_TYPE_BITS) != 0) {
            g_ClientInterface->SendServerDestroyObject(m_PlayerID, wire);
        }
        return false;
    }

    // Tracked: notify only when the client was ever told the object exists. The record is
    // read with no null test here; the only null test is the one before the free below.
    SystemTrackedObject* const record = node->data;
    if (record->createdOnClient) {
        g_ClientInterface->SendServerDestroyObject(m_PlayerID, wire);
    }

    // delete runs ~CRemotePhysicsSimulation, as FUN_06cf6940 does before retail frees the
    // record.
    if (record != nullptr) {
        delete record;
        node->data = nullptr;
    }

    node->prev->next = node->next;
    node->next->prev = node->prev;
    delete node;
    m_Tracked.size--;
    return true;
}

// FUN_06cf6950 -- the per-player DAMAGEOBJECT gate, and the only writer of the deferred-
// damage set at View+0x14. The send takes `(PlayerId, ObjId, record)`, where `record` is
// the PRIMARY list on the visible path and the DEFERRED one on the deferred-but-non-empty
// path -- two arguments reaching one PUSH, which Ghidra's `piVar7` hides.
void CObserver::DamageObject(unsigned int objID, DamageList* primaryRecord,
                             DamageList* deferredRecord)
{
    // No null test on View.
    CSrvGameObject* const obj = Server_LookupGameObject(objID);
    if (obj == nullptr)
        return;

    // Solar only ((& 0x303), composed with cobj()'s (& 3)).
    CObject* const raw = obj->Cobj();
    CSimple* solar = nullptr;
    if (raw != nullptr && IsObjectClass(raw, CObject::CLASS_SOLAR)) {
        solar = obj->Csimple();
    }

    // Visible, or a tradelane ring (m_TypeBits 0x80): a ring's damage state has to reach the
    // client whether or not it is in range.
    bool send = IsObjectVisible(obj);
    DamageList* record = primaryRecord;
    if (!send && solar != nullptr && (solar->m_TypeBits & OBJ_TRADELANE_RING) != 0)
        send = true;

    if (!send) {
        // In single player there is nothing to defer TO.
        if (SinglePlayer())
            return;
        // A non-solar is dropped outright.
        if (solar == nullptr)
            return;
        if (deferredRecord->m_Count != 0) {
            // The caller's second record is already populated, so send that one instead of
            // remembering the id.
            record = deferredRecord;
            send = true;
        } else {
            m_PendingDamageIDs.insert(objID);
            return;
        }
    }

    // The player id goes by VALUE.
    g_ClientInterface->SendServerDamageObject(m_PlayerID, objID, *record);
}

// FUN_06cf6ac0 (thiscall on the view, 21 stack dwords; the Costume by value). Outside
// single player both sender and receiver must be visible (SinglePlayer() is called twice).
// Retail sets only the low byte of the own-ship flag; the marshaller reads & 0xff, so the
// port passes 0/1.
void CObserver::SendComm(unsigned int senderID, unsigned int receiverID, unsigned int voiceID,
                         Costume const& cost, unsigned int captionIDs, unsigned int* textIDs,
                         int textCount, unsigned int permutationIDs, float duration)
{
    if (!SinglePlayer()) {
        CSrvGameObject* senderObj = nullptr;
        CStarSystem* senderSystem = nullptr;
        if (!Server_FindObject(senderID, senderObj, senderSystem))
            senderObj = nullptr;
        if (!IsObjectVisible(senderObj))
            return;
    }
    if (!SinglePlayer()) {
        CSrvGameObject* receiverObj = nullptr;
        CStarSystem* receiverSystem = nullptr;
        if (!Server_FindObject(receiverID, receiverObj, receiverSystem))
            receiverObj = nullptr;
        if (!IsObjectVisible(receiverObj))
            return;
    }

    bool const receiverIsOwnShip =
        receiverID == g_Players[m_PlayerID].GetShipObjectID();
    static_assert(sizeof(Costume) == 13 * sizeof(unsigned int), "Costume is 13 dwords");
    g_ClientInterface->SendServerSendComm(m_PlayerID, senderID, receiverID, voiceID,
                                           cost, captionIDs, textIDs, textCount, permutationIDs, duration,
                                           receiverIsOwnShip);
}

// FUN_06cf6bc0 -- CREATECOUNTER.
void CObserver::CreateCounterForPlayer(ServerCreateProjectileInfo const* payload, CSrvGameObject* obj)
{
    // No null test on View or Obj.
    if (m_ShipGone != 0)
        return;

    if (obj->IsDestroyed()) {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: CounterMeasure(%d) 'dead' before creation packet sent.",
              g_ObserverCppPath, 0x23c, obj->GetID());
        return;
    }

    // The record is KEPT this time.
    SystemTrackedObject* const record = AddTrackedObject(obj);

    // Outside single player the object has to be in range before the client hears of it.
    if (!SinglePlayer() && !ShouldBeVisible(obj))
        return;

    record->createdOnClient = true;

    // This slot takes the ADDRESS of the player id (const unsigned int&), unlike the
    // ship / loot / mine slots.
    g_ClientInterface->SendServerCreateCounter(
        m_PlayerID, *payload);
}

// FUN_06cf6c50 -- CREATELOOT. The only notifier that tracks MORE THAN ONE object per call:
// it walks [First, Last) and sends one packet afterwards. No null tests on View, the
// elements or the payload.
void CObserver::CreateLootForPlayer(ServerCreateLootRequest* payload, CSrvGameObject* const* first,
                                      CSrvGameObject* const* last)
{
    if (m_ShipGone != 0)
        return;

    // An empty range skips straight to the send; it does not return.
    for (CSrvGameObject* const* it = first; it != last; ++it) {
        CSrvGameObject* const obj = *it;

        // Retail ABANDONS the whole call on the first dead entry (not a `continue`), and
        // at ERROR level, unlike the other three.
        if (obj->IsDestroyed()) {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Loot(%d) 'dead' before creation packet sent.",
                  g_ObserverCppPath, 0x256, obj->GetID());
            return;
        }

        // Stored INSIDE the loop, so the last element wins -- retail's own behaviour; do
        // not hoist it.
        payload->markedBy = obj->IsMarkedBy(m_PlayerID) ? 1u : 0u;

        AddTrackedObject(obj);
    }

    // The loot packet goes out ONLY in single player; there is no ShouldBeVisible arm and
    // createdOnClient is left to AddTrackedObject's seeding.
    if (!SinglePlayer())
        return;

    g_ClientInterface->SendServerCreateLoot(m_PlayerID, *payload);
}

// FUN_06cf6cf0 -- CREATEGUIDED. Takes the loot one's vector but uses ONLY its first element.
void CObserver::CreateGuidedForPlayer(ServerCreateGuidedInfo const* payload, CSrvGameObject* const* first,
                                        CSrvGameObject* const* last)
{
    // No null test on View, the element or the record; the null-first and empty-range
    // exits are retail's.
    if (m_ShipGone != 0)
        return;

    if (first == nullptr || first == last)
        return;

    CSrvGameObject* const obj = *first;

    // No is_destroyed() guard and no FDUMP in this one -- the only member of the family
    // without them. Do not add one.
    SystemTrackedObject* const record =
        AddTrackedObject(obj);

    if (!SinglePlayer() && !ShouldBeVisible(obj))
        return;

    record->createdOnClient = true;

    // Like the countermeasure slot, this one takes the ADDRESS of the player id.
    g_ClientInterface->SendServerCreateGuided(
        m_PlayerID, *payload);
}

// FUN_06cf6d60 -- CREATEMINE: the countermeasure one with a different FDUMP line and slot,
// and the player id passed BY VALUE.
void CObserver::CreateMineForPlayer(ServerCreateProjectileInfo const* payload, CSrvGameObject* obj)
{
    if (m_ShipGone != 0)
        return;

    if (obj->IsDestroyed()) {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Mine(%d) 'dead' before creation packet sent.",
              g_ObserverCppPath, 0x28a, obj->GetID());
        return;
    }

    SystemTrackedObject* const record =
        AddTrackedObject(obj);

    if (!SinglePlayer() && !ShouldBeVisible(obj))
        return;

    record->createdOnClient = true;

    g_ClientInterface->SendServerCreateMine(
        m_PlayerID, *payload);
}

// FUN_06cf6df0 -- EXPLODEASTEROIDMINE; only caller StarSystem::SendMineExplosion.
// Neither the IClient pointer nor the record is tested.
void CObserver::SendMineExplosion(MineExplosion* rec)
{
    unsigned int const mineID = rec->mineID;
    if (!SinglePlayer()) {
        CSrvGameObject* const obj = Server_LookupGameObject(mineID);
        if (!IsObjectVisible(obj))
            return;
    }
    g_ClientInterface->SendServerExplodeAsteroidMine(m_PlayerID, *rec);
}

// FUN_06cf6e60 -- "this object has left the system": the tracked-list drop, the
// deferred-damage set CLEAR, and the m_ShipGone latch.
void CObserver::OnObjectLeftSystem(unsigned int const* objID, unsigned int const* destination)
{
    // No null test on View, ObjId or Destination, nor on the sentinel, nodes, records or
    // their objects. The first hit ends the walk; +0x2f0 is read before the record's null
    // test, and size-- is unconditional.
    bool wasCreatedOnClient = false;
    SystemTrackedNode* const sentinel = m_Tracked.head;
    for (SystemTrackedNode* node = sentinel->next; node != sentinel; node = node->next) {
        SystemTrackedObject* const record = node->data;
        if (record->object->GetID() != *objID)
            continue;
        wasCreatedOnClient = (record->createdOnClient != false);
        delete record;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        delete node;
        --m_Tracked.size;
        break;
    }

    m_PendingDamageIDs.clear();

    // The latch: the player's own ship (raw slot, no is_valid).
    if (*objID == g_Players[m_PlayerID].GetShipObjectID())
        m_ShipGone = 1;

    // Sent when EITHER the dropped record had been created on the client OR m_ShipGone is set.
    if (!wasCreatedOnClient && m_ShipGone == 0)
        return;
    ServerSystemSwitchOutInfo wire;
    wire.shipID = *objID;
    wire.gateID = *destination;
    g_ClientInterface->SendServerSystemSwitchOut(m_PlayerID, wire);
}

// FUN_06cf6fc0 (thiscall on the view) -- "this object has landed". The LAND twin of the
// function above: same tracked-list drop, no set clear, no latch.
void CObserver::OnObjectLanded(unsigned int const* objID, unsigned int const* arg2,
                                unsigned int const* arg3)
{
    // As above: one hit at most, +0x2f0 read before the null test, size-- unguarded.
    bool wasCreatedOnClient = false;
    SystemTrackedNode* const sentinel = m_Tracked.head;
    for (SystemTrackedNode* node = sentinel->next; node != sentinel; node = node->next) {
        SystemTrackedObject* const record = node->data;
        if (record->object->GetID() != *objID)
            continue;
        wasCreatedOnClient = (record->createdOnClient != false);
        delete record;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        delete node;
        --m_Tracked.size;
        break;
    }

    // Built before either test.
    ServerLandInfo wire;
    wire.shipID = *objID;
    wire.dockID = *arg2;
    wire.baseID = *arg3;

    // A record never created on the client only goes out for this player's own ship.
    PlayerData& owner = g_Players[m_PlayerID];
    if (!wasCreatedOnClient && wire.shipID != owner.GetShipObjectID())
        return;

    // Outside single player, the player's own ship landing autosaves the slot.
    if (!SinglePlayer() && *objID == owner.GetShipObjectID())
        owner.AutoSave();                                 // FUN_06d4c430

    g_ClientInterface->SendServerLand(m_PlayerID, wire);
}

// FUN_06cf70c0 (thiscall on the view); only caller FUN_06d0f1c0. Tells this view's client
// the group id CPlayerGroup::AddMember / DelMember just stamped on a visible ship.
// Server_LookupGameObject's null covers both of retail's lookup early-outs.
void CObserver::SendGroupChange(unsigned int objID)
{
    CSrvGameObject* const obj = Server_LookupGameObject(objID);
    if (obj == nullptr)
        return;
    if (!IsObjectVisible(obj))
        return;
    CObject const* const cobj = obj->Cobject();
    if (cobj == nullptr)
        return;
    if (!IsObjectClass(cobj, CObject::CLASS_SHIP))
        return;
    unsigned int const groupID = static_cast<CShip const*>(cobj)->GetGroupID();
    g_ClientInterface->SendServerMiscObjUpdateObjectGroup(m_PlayerID, objID, groupID);
}

// FUN_06cf7140 -- the only producer the tracked-object list has in retail.
SystemTrackedObject* CObserver::AddTrackedObject(CSrvGameObject* obj)
{
    // No null test on the view or its list head; every Observer ctor allocates the sentinel.

    // +0x04 is never written (see SystemTrackedObject in server_sysdb.h).
    SystemTrackedObject* const record = new SystemTrackedObject;
    record->object = nullptr;
    record->createdOnClient = false;

    record->object = obj;

    // Seeded from SinglePlayer(): in single player the client already has everything, so
    // the record counts as created the moment it exists.
    record->createdOnClient = SinglePlayer();

    SystemTrackedNode* const sentinel = m_Tracked.head;
    SystemTrackedNode* const node = new SystemTrackedNode;
    node->next = sentinel;
    node->prev = sentinel->prev;
    node->data = record;
    sentinel->prev->next = node;
    sentinel->prev = node;

    ++m_Tracked.size;

    // Outside single player, prime the simulation with the object's current state.
    // SinglePlayer() is called a SECOND time, not reused from the flag above. The math
    // engine (DAT_06d8d7f8, shared with the observer update) is never null-checked.
    if (SinglePlayer())
        return record;

    Vector const& position = obj->GetPosition();          // slot 0
    Transform const& xform = obj->GetTransform();         // slot 3
    Quaternion orientation;
    Server_MatrixToQuat(orientation, xform.rotation);
    record->simulation.RemoteUpdate(position, orientation, m_ElapsedTime);

    return record;
}

// ===========================================================================
// The per-player object tracker that hangs off StarSystem+0x0C. Structures are in
// server_sysdb.h.
// ===========================================================================

// FUN_06cf7260's squared view radii: 2500^2, 5000^2 and 10000^2.
static float const VIEW_RADIUS_SQ_UNOWNED = 6.25e6f;    // .rdata:06d66aec

static float const VIEW_RADIUS_SQ_STRANGER = 2.5e7f;    // .rdata:06d66af0

static float const VIEW_RADIUS_SQ_GROUP_MATE = 1.0e8f;   // .rdata:06d66af4

// FUN_06cf7260.
bool CObserver::ShouldBeVisible(CSrvGameObject* obj)
{
    // A null object and single player are always "visible"; the tracker is a
    // multiplayer-only filter. No test on the view.
    if (obj == nullptr)
        return true;
    if (SinglePlayer())
        return true;

    // OwnerPlayer is read through the (& 3) narrowing with no test; every tracked object
    // is a CSimple.
    unsigned int const ownerPlayer = obj->Csimple()->m_OwnerPlayer;

    // Your own ship is never filtered.
    if (ownerPlayer == m_PlayerID)
        return true;

    Vector const& objPos = obj->GetPosition();

    // x87: retail keeps the squared distance on the FPU stack across the group test.
    float const dx = objPos.x - m_Position.x;
    float const dy = objPos.y - m_Position.y;
    float const dz = objPos.z - m_Position.z;
    float const distSq = dx * dx + dy * dy + dz * dz;

    // An object nobody owns gets the tightest radius. Each compare is "visible when
    // DistSq <= radius"; a NaN is not visible.
    if (ownerPlayer == 0)
        return distSq <= VIEW_RADIUS_SQ_UNOWNED;

    // Group mates see each other further. Both slots are indexed raw (no is_valid). A group
    // mate outside 10000 falls through to the stranger test, which it then fails as well.
    void const* const myGroup = g_Players[m_PlayerID].GetGroup();
    if (myGroup != nullptr && myGroup == g_Players[ownerPlayer].GetGroup()) {
        if (distSq <= VIEW_RADIUS_SQ_GROUP_MATE)
            return true;
    }
    return distSq <= VIEW_RADIUS_SQ_STRANGER;
}

// FUN_06cf7370. FUN_06d006c0 is Server_LookupGameObject here; its null on a miss is
// exactly what retail's miss path hands on.
bool CObserver::IsObjectIDVisible(unsigned int objID)
{
    if (SinglePlayer())
        return true;
    CSrvGameObject* const obj = Server_LookupGameObject(objID);
    return IsObjectVisible(obj);
}

SystemTrackedNode* CObserver::FindByID(unsigned int objID)
{
    SystemTrackedNode* const sentinel = m_Tracked.head;
    for (SystemTrackedNode* node = sentinel->next; node != sentinel; node = node->next) {
        if (node->data->object->GetID() == objID)
            return node;
    }
    return nullptr;
}

// Retail's inner-list search, inlined in FUN_06cf73d0 (by object POINTER) and FUN_06cf6820
// (by get_id()). For a live object those agree; the id form is what survives an object
// already being torn down, which is why the destroy path uses it. Neither tests the
// sentinel or the records.
SystemTrackedNode* CObserver::FindByPointer(CSrvGameObject* obj)
{
    SystemTrackedNode* const sentinel = m_Tracked.head;
    for (SystemTrackedNode* node = sentinel->next; node != sentinel; node = node->next) {
        if (node->data->object == obj)
            return node;
    }
    return nullptr;
}

// FUN_06cf73d0.
bool CObserver::IsObjectVisible(CSrvGameObject* obj)
{
    if (obj == nullptr)
        return true;
    if (SinglePlayer())
        return true;

    // Your own ship again; the (& 3) narrowing is read through unguarded.
    if (obj->Csimple()->m_OwnerPlayer == m_PlayerID)
        return true;

    // Already tracked: the record's "created on the client" byte, verbatim.
    SystemTrackedNode* const node = FindByPointer(obj);
    if (node != nullptr)
        return node->data->createdOnClient;

    return ShouldBeVisible(obj);
}

// FUN_06cf7440. Only caller FUN_06d0f190 below (IServerImpl::SubmitChat's local chat).
void CObserver::CollectCreatedOwners(std::set<unsigned int>* owners)
{
    for (SystemTrackedNode* node = m_Tracked.head->next; node != m_Tracked.head;
         node = node->next) {
        SystemTrackedObject* const record = node->data;
        CSrvGameObject* const obj = record->object;
        if (obj == nullptr)
            continue;
        // OwnerPlayer read with NO null check on the (& 3) narrowing, as in retail.
        unsigned int const owner = obj->Csimple()->m_OwnerPlayer;
        if (owner == 0)
            continue;
        if (!record->createdOnClient)
            continue;
        owners->insert(owner);
    }
}
