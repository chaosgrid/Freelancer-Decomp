// The per-frame observer update that tells each client about the objects it can see (create,
// update and destroy records, within the bandwidth budget), and the CObserver entry points
// CStarSystem calls.
//
// Retail: Server.dll, Server\space\Observer.cpp, class Observer.

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Server/PlayerData.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"
#include "Common/Object.h"
#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "Common/Archetype.h"
#include "Server/CreateInfo.h"
#include "SrvGameObject.h"
#include "Server/StarSystem.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "Server/IServerTypes.h"
#include "../ServerInternal.h"
#include "Common/Loot.h"
#include "Common/Projectile.h"

#include <cstdlib>
#include <list>
#include <vector>

// Helpers local to this file.
namespace
{
    // CObserver::Update and CStarSystem::DamageObject (in StarSystemObjects.cpp) are the only
    // two callers of the CObserver entry points; the PlayerData helper DamageObject needs is
    // in PlayerData.cpp.
    // ===========================================================================
    // The bandwidth governor. Every phase of the observer update re-asks
    // IClient::GetLinkSaturation and stops once the answer is >= 0.9 (six sites, compared
    // in double precision). rpclocal's IClient answers a constant 0.0, so against the
    // local transport the gate never trips.
    // ===========================================================================
    double const BANDWIDTH_CEILING = 0.9;

    // g_ClientInterface is called through without a null test.
    bool HasBandwidth(unsigned int playerID)
    {
        return g_ClientInterface->GetLinkSaturation(playerID) < BANDWIDTH_CEILING;
    }
} // namespace

// Members in the original's order.
// Retail: 0x06cf51e0
CObserver::CObserver(unsigned int inPlayerID)
    : m_Tracked()
    , m_PendingDamageIDs()
{
    m_ShipGone = 0;
    m_ElapsedTime = 0.0;
    m_PlayerID = inPlayerID;
    m_Position = {0.0f, 0.0f, 0.0f};
}

// Callers: the player list's push_back (CStarSystem::AddPlayer) and CStarSystem's copy
// constructor. The record pointers are copied: the RECORD is shared, not duplicated.
// Retail: 0x06d0f6d0
CObserver::CObserver(CObserver const& source)
    : m_Tracked(source.m_Tracked)
    , m_PendingDamageIDs(source.m_PendingDamageIDs)
{
    m_ShipGone = source.m_ShipGone;
    m_ElapsedTime = source.m_ElapsedTime;
    m_PlayerID = source.m_PlayerID;
    m_Position = source.m_Position;
}

// Retail: 0x06cf52d0
CObserver::~CObserver()
{
    // Every RECORD (its CRemotePhysicsSimulation destroyed with it), front to back.
    for (SystemTrackedObject* record : m_Tracked)
        delete record;
    // ~m_PendingDamageIDs, then ~m_Tracked, follow.
}

// ---------------------------------------------------------------------------
// Wire records sent from here:
//
// SendCommonSetTarget (ch1 op 0x04, packet 0x2c): SetTargetInfo
//   {ObjectID, SubObjID, pad, TargetObjectID, TargetSubObjID, pad}, the same record
//   IServer::SetTarget takes.
//
// SendServerDestroyObject (ch2 op 0x06, 0x28): ServerDestroyObjectInfo, the object id and
//   a kind byte (always 0 here) plus pad.
//
// SendCommonUpdateObject (ch1 op 0x01, 0x4c): CommonUpdateObjectInfo, the id, quaternion,
//   position, m_ElapsedTime as a float, the CShip throttle (a float), and a state byte
//   seeded 0xff and replaced by GetBehaviorID() only for ships.
// ---------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // ---------------------------------------------------------------------------
    // What the CREATESHIP branch does after the create packet: tell the client what the
    // ship, then each of its guns, is aiming at.
    // ---------------------------------------------------------------------------
    void SendShipTargets(unsigned int playerID, CShip* ship)
    {
        // No null test on the ship; the only caller passes an already narrowed, non-null one.

        // The sub-target is read even when the target is null.
        IObjRW* const target = ship->GetTarget();
        unsigned short const subTarget = ship->GetSubTarget();
        if (target != nullptr) {
            SetTargetInfo msg;
            msg.ObjectID = ship->GetID();
            msg.SubObjID = SUBOBJ_ID_NONE;
            msg.Pad_0x06 = 0;
            msg.TargetObjectID = target->GetID();
            msg.TargetSubObjID = subTarget;
            msg.Pad_0x0e = 0;
            g_ClientInterface->SendCommonSetTarget(playerID, msg);
        }

        // The ship's EquipManager, guns only. The loop ends on the first null CEGun::Cast
        // (end of traversal or a non-gun), it does not skip and keep walking.
        EquipTraverser walk(EQUIP_TYPE_GUN);
        for (;;) {
            CEGun* const gun = CEGun::Cast(ship->GetEquipManager().Traverse(walk));
            if (gun == nullptr)
                break;

            // The out-parameters are seeded before the call.
            CSimple* gunTarget = nullptr;
            unsigned short gunSub = SUBOBJ_ID_NONE;
            gun->GetTarget(gunTarget, gunSub);
            if (gunTarget == nullptr)
                continue;

            SetTargetInfo msg;
            // The original reads the id from the CREATESHIP record, which holds the same
            // ship id.
            msg.ObjectID = ship->GetID();
            msg.SubObjID = gun->GetID();
            msg.Pad_0x06 = 0;
            msg.TargetObjectID = gunTarget->GetID();
            msg.TargetSubObjID = gunSub;
            msg.Pad_0x0e = 0;
            g_ClientInterface->SendCommonSetTarget(playerID, msg);
        }
    }
} // namespace

// ===========================================================================
// CObserver::Update
// ===========================================================================
// Retail: 0x06cf53e0
void CObserver::Update(double dt)
{
    // No test on the view.

    // Multiplayer only. This returns before the clock is touched, so m_ElapsedTime never
    // advances in single player.
    if (SinglePlayer())
        return;

    unsigned int const playerID = this->m_PlayerID;

    m_ElapsedTime += dt;

    // Refresh the observer's position from the player's ship (PlayerData::ShipObjectID).
    // No PlayerDB::IsValid: the slot is indexed raw off g_Players. A failed lookup skips
    // the copy.
    {
        unsigned int const shipID = g_Players[playerID].ShipObjectID;
        CSrvGameObject* const self = Server_LookupGameObject(shipID);
        if (self != nullptr)
            this->m_Position = self->GetPosition();
    }

    // Three empty working lists.
    std::list<SystemTrackedObject*> uncreated;   // not on the client yet
    std::list<SystemTrackedObject*> created;     // already on the client
    std::list<SystemTrackedObject*> pending;     // needs an UPDATEOBJECT

    // -----------------------------------------------------------------------
    // Phase 1 -- split the tracked list on CreatedOnClient; the created half also gets
    // its CRemotePhysicsSimulation stepped with the caller's dt.
    // -----------------------------------------------------------------------
    {
        // No record is null-tested.
        for (SystemTrackedObject* const record : m_Tracked) {
            if (record->CreatedOnClient) {
                created.push_back(record);
                record->Simulation.Doit(dt);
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
        CSrvGameObject* const obj = record->Object;

        if (!ShouldBeVisible(obj))
            continue;
        // The gauge is re-checked before every send.
        if (!HasBandwidth(playerID))
            return;

        // A null object is not skipped: ShouldBeVisible answers true for null, every
        // narrowing below fails, and the record is still marked created. Skipping it
        // would leave the record in the uncreated half for ever.

        // Narrowings of the same CObject, tested in the original's order: loot, ship,
        // countermeasure, mine, guided.
        CObject* const raw = (obj != nullptr) ? obj->Cobj() : nullptr;
        unsigned int const cls =
            (raw != nullptr) ? (unsigned int)raw->ObjectClass : 0;
        bool const isLoot = (raw != nullptr) && (cls & CObject::CLASS_LOOT) == CObject::CLASS_LOOT;
        bool const isShip = (raw != nullptr) && (cls & CObject::CLASS_SHIP) == CObject::CLASS_SHIP;
        bool const isCounter = (raw != nullptr) && (cls & CObject::CLASS_COUNTER_MEASURE) == CObject::CLASS_COUNTER_MEASURE;
        bool const isMine = (raw != nullptr) && (cls & CObject::CLASS_MINE) == CObject::CLASS_MINE;
        bool const isGuided = (raw != nullptr) && (cls & CObject::CLASS_GUIDED) == CObject::CLASS_GUIDED;

        if (isLoot) {
            // CREATELOOT: a ServerLootDesc filled by ServerLootDescFill and the request
            // that points at it. The caller pre-zeroes the leading fields and seeds
            // Field_0x44 = 1, Temporary = 0, MarkedBy = 0; the builder then overwrites
            // Temporary and the caller MarkedBy.
            CLoot* const loot = static_cast<CLoot*>(raw);
            ServerLootDesc desc;
            desc.LootID = 0;
            desc.ContentsNickname = 0;
            desc.ContentsHitPts = 0.0f;
            desc.Units = 0;
            desc.ContainerNickname = 0;
            desc.HitPts = 0.0f;
            desc.NameOverride = 0;
            desc.Field_0x44 = 1;
            desc.Temporary = 0;
            desc.MarkedBy = 0;
            desc.Pad47 = 0;
            ServerLootDescFill(&desc, loot);
            // The first of two IsMarkedBy calls lands in the record.
            desc.MarkedBy =
                (unsigned char)(obj->IsMarkedBy(playerID) ? 1 : 0);

            ServerCreateLootRequest req;
            req.OwnerID = loot->GetOwner();
            req.Kind = 5;
            req.Items = &desc;
            req.Count = 1;
            req.Pad0a[0] = 0;
            req.Pad0a[1] = 0;
            req.Pad11[0] = 0;
            req.Pad11[1] = 0;
            req.Pad11[2] = 0;
            // IsMarkedBy is called a second time with the same argument, as in the
            // original.
            req.MarkedBy =
                (unsigned char)(obj->IsMarkedBy(playerID) ? 1 : 0);
            req.Temporary = (unsigned char)(loot->IsLootTemporary() ? 1 : 0);

            g_ClientInterface->SendServerCreateLoot(playerID, req);
        } else if (isShip) {
            // CREATESHIP: the CShipCreateInfo filled by CShipCreateInfoFill.
            CShip* const ship = static_cast<CShip*>(raw);
            CShipCreateInfo info;
            CShipCreateInfoFill(&info, ship);

            // PlayerData::RepVibe, indexed raw without PlayerDB::IsValid.
            info.VibeOtherGroupID = g_Players[playerID].RepVibe;
            info.MarkedBy =
                (unsigned char)(obj->IsMarkedBy(playerID) ? 1 : 0);

            g_ClientInterface->SendServerCreateShip(playerID, info);

            // Not part of the record: the ship's current target, then one SETTARGET per gun.
            SendShipTargets(playerID, ship);
        } else if (isCounter) {
            // CREATECOUNTER: the caller initialises the record as below, then
            // ServerCreateProjectileInfoFill fills it.
            ServerCreateProjectileInfo info;
            info.ObjID = 0;
            info.ArchetypeNickname = 0;
            info.OwnerID = 0;
            info.SubObjID = SUBOBJ_ID_NONE;
            info.Pad0e = 0;
            info.Position = {0.0f, 0.0f, 0.0f};
            info.Velocity = {0.0f, 0.0f, 0.0f};
            info.AngularVelocity = {0.0f, 0.0f, 0.0f};
            info.OwnerPlayer = 0;
            ServerCreateProjectileInfoFill(&info, static_cast<CProjectile*>(raw));

            // SendServerCreateCounter and SendServerCreateGuided take the player id by
            // reference (m_PlayerID, as CreateCounterForPlayer also passes); the other
            // create slots take a value.
            g_ClientInterface->SendServerCreateCounter(this->m_PlayerID, info);
        } else if (isMine) {
            // CREATEMINE: the same preparation and builder as the countermeasure, but a
            // by-value player id.
            ServerCreateProjectileInfo info;
            info.ObjID = 0;
            info.ArchetypeNickname = 0;
            info.OwnerID = 0;
            info.SubObjID = SUBOBJ_ID_NONE;
            info.Pad0e = 0;
            info.Position = {0.0f, 0.0f, 0.0f};
            info.Velocity = {0.0f, 0.0f, 0.0f};
            info.AngularVelocity = {0.0f, 0.0f, 0.0f};
            info.OwnerPlayer = 0;
            ServerCreateProjectileInfoFill(&info, static_cast<CProjectile*>(raw));

            g_ClientInterface->SendServerCreateMine(playerID, info);
        } else if (isGuided) {
            // CREATEGUIDED: the record filled by ServerCreateGuidedInfoFill. The builder
            // writes every field except the two 2-byte pads, which the original leaves
            // unset; here they are zero.
            CGuided* const guided = static_cast<CGuided*>(raw);
            ServerCreateGuidedInfo info;
            info.Pad26 = 0;
            info.Pad36 = 0;
            ServerCreateGuidedInfoFill(&info, guided);

            // By-reference player id, as for CREATECOUNTER.
            g_ClientInterface->SendServerCreateGuided(this->m_PlayerID, info);

            // One SETTARGET for the missile's own target and sub-target.
            IObjRW* const target = static_cast<IObjRW*>(guided->GetTarget());
            if (target != nullptr) {
                SetTargetInfo msg;
                msg.ObjectID = guided->GetID();
                msg.SubObjID = SUBOBJ_ID_NONE;
                msg.Pad_0x06 = 0;
                msg.TargetObjectID = target->GetID();
                msg.TargetSubObjID = guided->GetSubTarget();
                msg.Pad_0x0e = 0;
                // By-value player id here.
                g_ClientInterface->SendCommonSetTarget(playerID, msg);
            }
        }

        // Whatever branch ran, including none matching, the record
        // is marked created and its simulation reset.
        record->CreatedOnClient = true;
        created.push_back(record);
        record->Simulation.Reset();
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
        CSrvGameObject* const obj = record->Object;

        if (!ShouldBeVisible(obj)) {
            // Clearing the flag lets the next frame's phase 2 create it again.
            ServerDestroyObjectInfo msg;
            msg.ObjectID = obj->GetID();
            msg.DestroyType = 0;
            msg.Pad_0x05[0] = 0;
            msg.Pad_0x05[1] = 0;
            msg.Pad_0x05[2] = 0;
            g_ClientInterface->SendServerDestroyObject(playerID, msg);
            record->CreatedOnClient = false;
            continue;
        }

        Vector const& position = obj->GetPosition();
        Quaternion orient;
        Server_MatrixToQuat(orient, obj->GetOrientation());

        // Only unowned objects are resynced. The owner is read through the CSimple
        // narrowing even when it is null, as in the original.
        unsigned int const ownerPlayer = obj->Csimple()->GetOwnerPlayer();
        if (ownerPlayer != 0)
            continue;

        // The original tests the result for exactly 1.
        if (!record->Simulation.CheckForSync(this->m_Position, position, orient))
            continue;

        // Insert into pending in descending GetSimulationTime() order, so the record
        // longest without an update is served first from the remaining bandwidth. No
        // slot found appends.
        double const ours = record->Simulation.GetSimulationTime();
        std::list<SystemTrackedObject*>::iterator where = pending.begin();
        while (where != pending.end()) {
            // The neighbour record is read unguarded.
            SystemTrackedObject* const other = *where;
            if (other->Simulation.GetSimulationTime() <= ours)
                break;
            ++where;
        }
        pending.insert(where, record);
    }

    // -----------------------------------------------------------------------
    // Phase 4 -- drain pending into UPDATEOBJECT packets until the gauge fills.
    // -----------------------------------------------------------------------
    for (std::list<SystemTrackedObject*>::iterator it = pending.begin();
         it != pending.end(); ++it) {
        if (!HasBandwidth(playerID))
            return;

        // Record and object read unguarded.
        SystemTrackedObject* const record = *it;
        CSrvGameObject* const obj = record->Object;

        Vector const& position = obj->GetPosition();
        Quaternion orient;
        Server_MatrixToQuat(orient, obj->GetOrientation());

        CommonUpdateObjectInfo msg;
        msg.ObjectID = obj->GetID();
        msg.Throttle = 0.0f;         // the non-ship default
        msg.Pad_0x29[0] = 0;
        msg.Pad_0x29[1] = 0;
        msg.Pad_0x29[2] = 0;
        msg.Orientation = orient;
        msg.Position = position;
        // The observer clock crosses the wire narrowed to a float.
        msg.Timestamp = (float)m_ElapsedTime;
        // Only the ship path replaces this.
        msg.State = 0xff;

        CObject* const raw = obj->Cobj();
        CShip* const ship = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
        if (ship != nullptr) {
            msg.Throttle = ship->GetThrottle();
            // GetBehaviorID, stored as a byte.
            msg.State =
                (unsigned char)obj->GetBehaviorID();
        }

        g_ClientInterface->SendCommonUpdateObject(playerID, msg);

        // The same sample goes to the record's own simulation as (position, quaternion,
        // m_ElapsedTime). The quaternion is the one the packet carries; the clock goes as a
        // double here, unlike the float on the wire.
        record->Simulation.RemoteUpdate(position, orient, m_ElapsedTime);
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
        // A failed lookup becomes a null object, rejected here.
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

        DamageList damage;
        damage.SetDestroyed(false);
        // The original's DmgCauseToString returns "???" for every cause; the enumerator
        // name is this code's own (DamageList.h).
        damage.SetCause(DamageCause::INITIAL_SYNC);
        damage.SetInflictorID(0);
        damage.SetInflictorOwnerPlayer(0);

        // The second argument is the float 2.0f, not a bitmask (see
        // CSrvGameObject::GetDamageList in SrvGameObject.h).
        obj->GetDamageList(damage, 2.0f);

        if (!damage.Entries.empty()) {
            g_ClientInterface->SendServerDamageObject(playerID, obj->GetID(), damage);
        }

        // GetID() is asked again. The erase is unconditional, so an object with no damage
        // to report leaves the queue too.
        m_PendingDamageIDs.erase(obj->GetID());
    }

    // The create-record builder (CShipCreateInfoFill) leaves CEqObjCreateInfo's DamageList
    // empty: the original builds a list of every shield's hit points and destroys it
    // without storing it, so the list crosses the wire empty from all three callers. A
    // joining client gets item health from the record's EquipDesc vector
    // (GetEquipDescList) and group health from its CollisionGroupDesc list; shield hit
    // points arrive only with the object's next DAMAGEOBJECT. Solars are re-synced by
    // CStarSystem::AddPlayer (INITIAL_SYNC) and by the deferred-damage retry above.
}

// Only caller CStarSystem::SPObjUpdate. The update goes to the client only once the object
// was created there, but the simulation is always fed.
// Retail: 0x06cf65b0
void CObserver::SendObjectUpdate(CommonUpdateObjectInfo const* rec)
{
    if (SinglePlayer())
        return;

    for (SystemTrackedObject* const tracked : m_Tracked)
    {
        if (tracked->Object->GetID() != rec->ObjectID)
            continue;

        if (tracked->CreatedOnClient)
            ::g_ClientInterface->SendCommonUpdateObject(m_PlayerID, *rec);

        tracked->Simulation.RemoteUpdate(rec->Position, rec->Orientation,
                                         (double)rec->Timestamp);
        return;
    }
}

// ===========================================================================
// The five "create this object on that player's client" notifiers. Declared in
// StarSystem.h.
// ===========================================================================

// Constants local to this file.
namespace
{
    char const g_ObserverCppPath[] =
        "E:\\FL\\Scratch\\Source\\Server\\space\\Observer.cpp";
} // namespace

// CREATESHIP. The odd one out: it does NOT consult ShouldBeVisible or set
// CreatedOnClient, and sends only in SINGLE player (consistent, since AddTrackedObject
// seeds the flag from SinglePlayer()). In multiplayer it only registers the ship and lets
// the per-frame range check send the create later.
// Retail: 0x06cf6630
void CObserver::CreateShipForPlayer(CShipCreateInfo* info, CSrvGameObject* obj)
{
    // No test of obj, nor on the CSimple narrowing; every object here is a ship.
    unsigned int const ownerPlayer = obj->Csimple()->GetOwnerPlayer();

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

    // Raw slot, no IsValid; the same value goes into CREATESOLAR's payload.
    info->VibeOtherGroupID = g_Players[m_PlayerID].RepVibe;

    // The player id goes by VALUE.
    g_ClientInterface->SendServerCreateShip(m_PlayerID, *info);
}

// A dynamic solar is sent even out of range. Unlike the other notifiers a solar never gets
// a tracked record.
// Retail: 0x06cf66f0
void CObserver::CreateSolarForPlayer(CSolarCreateInfo* info, CSrvGameObject* obj)
{
    if (m_ShipGone != 0)
        return;
    if (!ShouldBeVisible(obj) && info->Dynamic == 0)
        return;
    g_ClientInterface->SendServerCreateSolar(m_PlayerID, *info);
}

// The ship's equipment list, only for a tracked object already created on the client. NO
// null test on the CShip narrowing, as in the original.
// Retail: 0x06cf6730
void CObserver::SendRemoteCargoUpdate(CSrvGameObject* obj)
{
    std::list<SystemTrackedObject*>::iterator const node = FindByPointer(obj);
    if (node == m_Tracked.end())
        return;
    if (!(*node)->CreatedOnClient)
        return;

    EquipDescVector items;
    CObject const* const cobj = obj->Cobject();
    CShip const* ship = ObjectCast<CShip>(cobj, CObject::CLASS_SHIP);
    ship->GetEquipDescList(items);
    g_ClientInterface->SendServerRemoteObjectCargoUpdate(m_PlayerID, ship->GetID(), items, 1);
}

// Constants local to this file.
namespace
{
    // The mask OnObjectDestroyed's third exit tests GetTypeBits against: every object type
    // bit below 0x10000 except the waypoint bit. So it reads "a solar, not a waypoint":
    // static system furniture the client builds from the system ini, which is why the
    // destroy still goes out for an object never in this player's tracked list. Ships,
    // projectiles, mines, loot and asteroids stay silent.
    unsigned int const SOLAR_TYPE_BITS = OBJ_SOLAR_NO_WAYPOINT_MASK;
} // namespace

// The bool says whether the record was found and dropped, which the callers ignore; the
// original returns nothing.
// Retail: 0x06cf6820
bool CObserver::OnObjectDestroyed(CSrvGameObject* obj, int kind)
{
    // No null test on obj.

    // Built BEFORE the search and reused on every exit. kind is stored as a whole dword,
    // as in the original, so its upper three bytes land in the pad.
    ServerDestroyObjectInfo wire;
    wire.ObjectID = obj->GetID();
    unsigned int const kindDword = (unsigned int)kind;
    wire.DestroyType = (unsigned char)(kindDword & 0xff);
    wire.Pad_0x05[0] = (unsigned char)((kindDword >> 8) & 0xff);
    wire.Pad_0x05[1] = (unsigned char)((kindDword >> 16) & 0xff);
    wire.Pad_0x05[2] = (unsigned char)((kindDword >> 24) & 0xff);

    std::list<SystemTrackedObject*>::iterator const node = FindByID(wire.ObjectID);

    if (node == m_Tracked.end()) {
        // Not tracked. The client is still told when the object belonged to this very
        // player (OwnerPlayer read through the narrowing with no null test)...
        unsigned int const ownerPlayer = obj->Csimple()->GetOwnerPlayer();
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
    SystemTrackedObject* const record = *node;
    if (record->CreatedOnClient) {
        g_ClientInterface->SendServerDestroyObject(m_PlayerID, wire);
    }

    // delete runs ~CRemotePhysicsSimulation before the record is freed.
    delete record;
    m_Tracked.erase(node);
    return true;
}

// The per-player DAMAGEOBJECT gate, and the only writer of m_PendingDamageIDs. The send
// takes `(m_PlayerID, objID, record)`, where `record` is the PRIMARY list on the visible
// path and the DEFERRED one on the deferred-but-non-empty path.
// Retail: 0x06cf6950
void CObserver::DamageObject(unsigned int objID, DamageList* primaryRecord,
                             DamageList* deferredRecord)
{
    CSrvGameObject* const obj = Server_LookupGameObject(objID);
    if (obj == nullptr)
        return;

    // Solar only.
    CObject* const raw = obj->Cobj();
    CSimple* solar = nullptr;
    if (raw != nullptr && IsObjectClass(raw, CObject::CLASS_SOLAR)) {
        solar = obj->Csimple();
    }

    // Visible, or a tradelane ring (OBJ_TRADELANE_RING): a ring's damage state has to reach the
    // client whether or not it is in range.
    bool send = IsObjectVisible(obj);
    DamageList* record = primaryRecord;
    if (!send && solar != nullptr && (solar->GetType() & OBJ_TRADELANE_RING) != 0)
        send = true;

    if (!send) {
        // In single player there is nothing to defer TO.
        if (SinglePlayer())
            return;
        // A non-solar is dropped outright.
        if (solar == nullptr)
            return;
        if (deferredRecord->Count != 0) {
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

// Outside single player both sender and receiver must be visible (SinglePlayer() is called
// twice). The original sets only the low byte of the own-ship flag and the marshaller
// reads only that byte, so a bool is passed here.
// Retail: 0x06cf6ac0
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
        receiverID == g_Players[m_PlayerID].ShipObjectID;
    static_assert(sizeof(Costume) == 13 * sizeof(unsigned int), "Costume is 13 dwords");
    g_ClientInterface->SendServerSendComm(m_PlayerID, senderID, receiverID, voiceID,
                                           cost, captionIDs, textIDs, textCount, permutationIDs, duration,
                                           receiverIsOwnShip);
}

// CREATECOUNTER.
// Retail: 0x06cf6bc0
void CObserver::CreateCounterForPlayer(ServerCreateProjectileInfo const* payload, CSrvGameObject* obj)
{
    // No null test on obj.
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

    record->CreatedOnClient = true;

    // This slot takes the ADDRESS of the player id (const unsigned int&), unlike the
    // ship / loot / mine slots.
    g_ClientInterface->SendServerCreateCounter(
        m_PlayerID, *payload);
}

// CREATELOOT. The only notifier that tracks MORE THAN ONE object per call:
// it walks [first, last) and sends one packet afterwards. No null tests on the elements or
// the payload.
// Retail: 0x06cf6c50
void CObserver::CreateLootForPlayer(ServerCreateLootRequest* payload, CSrvGameObject* const* first,
                                      CSrvGameObject* const* last)
{
    if (m_ShipGone != 0)
        return;

    // An empty range skips straight to the send; it does not return.
    for (CSrvGameObject* const* it = first; it != last; ++it) {
        CSrvGameObject* const obj = *it;

        // The whole call is ABANDONED on the first dead entry (not a `continue`), and at
        // ERROR level, unlike the other three, as in the original.
        if (obj->IsDestroyed()) {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Loot(%d) 'dead' before creation packet sent.",
                  g_ObserverCppPath, 0x256, obj->GetID());
            return;
        }

        // Stored INSIDE the loop, so the last element wins, as in the original; do not
        // hoist it.
        payload->MarkedBy = obj->IsMarkedBy(m_PlayerID) ? 1u : 0u;

        AddTrackedObject(obj);
    }

    // The loot packet goes out ONLY in single player; there is no ShouldBeVisible arm and
    // CreatedOnClient is left to AddTrackedObject's seeding.
    if (!SinglePlayer())
        return;

    g_ClientInterface->SendServerCreateLoot(m_PlayerID, *payload);
}

// CREATEGUIDED. Takes the loot one's vector but uses ONLY its first element.
// Retail: 0x06cf6cf0
void CObserver::CreateGuidedForPlayer(ServerCreateGuidedInfo const* payload, CSrvGameObject* const* first,
                                        CSrvGameObject* const* last)
{
    // No null test on the element or the record; the null-first and empty-range exits are
    // as in the original.
    if (m_ShipGone != 0)
        return;

    if (first == nullptr || first == last)
        return;

    CSrvGameObject* const obj = *first;

    // No IsDestroyed() guard and no FDUMP in this one -- the only member of the family
    // without them. Do not add one.
    SystemTrackedObject* const record =
        AddTrackedObject(obj);

    if (!SinglePlayer() && !ShouldBeVisible(obj))
        return;

    record->CreatedOnClient = true;

    // Like the countermeasure slot, this one takes the ADDRESS of the player id.
    g_ClientInterface->SendServerCreateGuided(
        m_PlayerID, *payload);
}

// CREATEMINE: the countermeasure one with a different FDUMP line and slot,
// and the player id passed BY VALUE.
// Retail: 0x06cf6d60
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

    record->CreatedOnClient = true;

    g_ClientInterface->SendServerCreateMine(
        m_PlayerID, *payload);
}

// EXPLODEASTEROIDMINE; only caller CStarSystem::SendMineExplosion.
// Neither the IClient pointer nor the record is tested.
// Retail: 0x06cf6df0
void CObserver::SendMineExplosion(MineExplosion* rec)
{
    unsigned int const mineID = rec->MineID;
    if (!SinglePlayer()) {
        CSrvGameObject* const obj = Server_LookupGameObject(mineID);
        if (!IsObjectVisible(obj))
            return;
    }
    g_ClientInterface->SendServerExplodeAsteroidMine(m_PlayerID, *rec);
}

// "this object has left the system": the tracked-list drop, the
// deferred-damage set CLEAR, and the m_ShipGone latch.
// Retail: 0x06cf6e60
void CObserver::OnObjectLeftSystem(unsigned int const* objID, unsigned int const* destination)
{
    // No null test on objID or destination, nor on the records or their objects. The
    // first hit ends the walk.
    bool wasCreatedOnClient = false;
    for (std::list<SystemTrackedObject*>::iterator node = m_Tracked.begin();
         node != m_Tracked.end(); ++node) {
        SystemTrackedObject* const record = *node;
        if (record->Object->GetID() != *objID)
            continue;
        wasCreatedOnClient = (record->CreatedOnClient != false);
        delete record;
        m_Tracked.erase(node);
        break;
    }

    m_PendingDamageIDs.clear();

    // The latch: the player's own ship (raw slot, no IsValid).
    if (*objID == g_Players[m_PlayerID].ShipObjectID)
        m_ShipGone = 1;

    // Sent when EITHER the dropped record had been created on the client OR m_ShipGone is set.
    if (!wasCreatedOnClient && m_ShipGone == 0)
        return;
    ServerSystemSwitchOutInfo wire;
    wire.ShipID = *objID;
    wire.GateID = *destination;
    g_ClientInterface->SendServerSystemSwitchOut(m_PlayerID, wire);
}

// "this object has landed". The LAND twin of the function above: same tracked-list drop,
// no set clear, no latch.
// Retail: 0x06cf6fc0
void CObserver::OnObjectLanded(unsigned int const* objID, unsigned int const* dockTargetID,
                                unsigned int const* baseID)
{
    // As above: one hit at most.
    bool wasCreatedOnClient = false;
    for (std::list<SystemTrackedObject*>::iterator node = m_Tracked.begin();
         node != m_Tracked.end(); ++node) {
        SystemTrackedObject* const record = *node;
        if (record->Object->GetID() != *objID)
            continue;
        wasCreatedOnClient = (record->CreatedOnClient != false);
        delete record;
        m_Tracked.erase(node);
        break;
    }

    // Built before either test.
    ServerLandInfo wire;
    wire.ShipID = *objID;
    wire.DockID = *dockTargetID;
    wire.BaseID = *baseID;

    // A record never created on the client only goes out for this player's own ship.
    PlayerData& owner = g_Players[m_PlayerID];
    if (!wasCreatedOnClient && wire.ShipID != owner.ShipObjectID)
        return;

    // Outside single player, the player's own ship landing autosaves the slot.
    if (!SinglePlayer() && *objID == owner.ShipObjectID)
        owner.AutoSave();

    g_ClientInterface->SendServerLand(m_PlayerID, wire);
}

// Tells this view's client the group id CPlayerGroup::AddMember / DelMember just stamped
// on a visible ship. Server_LookupGameObject's null covers both of the original's lookup
// early-outs.
// Retail: 0x06cf70c0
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
    unsigned int const groupID = static_cast<CShip const*>(cobj)->GroupID;
    g_ClientInterface->SendServerMiscObjUpdateObjectGroup(m_PlayerID, objID, groupID);
}

// The only producer of the tracked-object list.
// Retail: 0x06cf7140
SystemTrackedObject* CObserver::AddTrackedObject(CSrvGameObject* obj)
{
    SystemTrackedObject* const record = new SystemTrackedObject;
    record->Object = nullptr;
    record->CreatedOnClient = false;

    record->Object = obj;

    // Seeded from SinglePlayer(): in single player the client already has everything, so
    // the record counts as created the moment it exists.
    record->CreatedOnClient = SinglePlayer();

    m_Tracked.push_back(record);

    // Outside single player, prime the simulation with the object's current state.
    // SinglePlayer() is called a SECOND time, not reused from the flag above. The math
    // engine (shared with the observer update) is never null-checked.
    if (SinglePlayer())
        return record;

    Vector const& position = obj->GetPosition();
    Transform const& xform = obj->GetTransform();
    Quaternion orientation;
    Server_MatrixToQuat(orientation, xform.rotation);
    record->Simulation.RemoteUpdate(position, orientation, m_ElapsedTime);

    return record;
}

// ===========================================================================
// The per-player object tracker that hangs off each CStarSystem. Structures are in
// StarSystem.h.
// ===========================================================================

// Constants local to this file.
namespace
{
    // ShouldBeVisible's squared view radii: 2500^2, 5000^2 and 10000^2.
    float const VIEW_RADIUS_SQ_UNOWNED = 6.25e6f;

    float const VIEW_RADIUS_SQ_STRANGER = 2.5e7f;

    float const VIEW_RADIUS_SQ_GROUP_MATE = 1.0e8f;
} // namespace

// Retail: 0x06cf7260
bool CObserver::ShouldBeVisible(CSrvGameObject* obj)
{
    // A null object and single player are always "visible"; the tracker is a
    // multiplayer-only filter. No test on the view.
    if (obj == nullptr)
        return true;
    if (SinglePlayer())
        return true;

    // OwnerPlayer is read through the CSimple narrowing with no test; every tracked object
    // is a CSimple.
    unsigned int const ownerPlayer = obj->Csimple()->GetOwnerPlayer();

    // Your own ship is never filtered.
    if (ownerPlayer == m_PlayerID)
        return true;

    Vector const& objPos = obj->GetPosition();

    // x87: the original keeps the squared distance unrounded across the group test.
    float const dx = objPos.x - m_Position.x;
    float const dy = objPos.y - m_Position.y;
    float const dz = objPos.z - m_Position.z;
    float const distSq = dx * dx + dy * dy + dz * dz;

    // An object nobody owns gets the tightest radius. Each compare is "visible when
    // distSq <= radius"; a NaN is not visible.
    if (ownerPlayer == 0)
        return distSq <= VIEW_RADIUS_SQ_UNOWNED;

    // Group mates see each other further. Both slots are indexed raw (no IsValid). A group
    // mate outside 10000 falls through to the stranger test, which it then fails as well.
    void const* const myGroup = g_Players[m_PlayerID].Group;
    if (myGroup != nullptr && myGroup == g_Players[ownerPlayer].Group) {
        if (distSq <= VIEW_RADIUS_SQ_GROUP_MATE)
            return true;
    }
    return distSq <= VIEW_RADIUS_SQ_STRANGER;
}

// Server_LookupGameObject's null on a miss is exactly what the original's miss path hands
// on.
// Retail: 0x06cf7370
bool CObserver::IsObjectIDVisible(unsigned int objID)
{
    if (SinglePlayer())
        return true;
    CSrvGameObject* const obj = Server_LookupGameObject(objID);
    return IsObjectVisible(obj);
}

std::list<SystemTrackedObject*>::iterator CObserver::FindByID(unsigned int objID)
{
    for (std::list<SystemTrackedObject*>::iterator node = m_Tracked.begin();
         node != m_Tracked.end(); ++node) {
        if ((*node)->Object->GetID() == objID)
            return node;
    }
    return m_Tracked.end();
}

// The inner-list search, used by IsObjectVisible (by object POINTER) and OnObjectDestroyed
// (by GetID()). For a live object those agree; the id form is what survives an object
// already being torn down, which is why the destroy path uses it. Neither tests the
// records. A miss returns end().
std::list<SystemTrackedObject*>::iterator CObserver::FindByPointer(CSrvGameObject* obj)
{
    for (std::list<SystemTrackedObject*>::iterator node = m_Tracked.begin();
         node != m_Tracked.end(); ++node) {
        if ((*node)->Object == obj)
            return node;
    }
    return m_Tracked.end();
}

// Retail: 0x06cf73d0
bool CObserver::IsObjectVisible(CSrvGameObject* obj)
{
    if (obj == nullptr)
        return true;
    if (SinglePlayer())
        return true;

    // Your own ship again; the CSimple narrowing is read through unguarded.
    if (obj->Csimple()->GetOwnerPlayer() == m_PlayerID)
        return true;

    // Already tracked: the record's "created on the client" byte, verbatim.
    std::list<SystemTrackedObject*>::iterator const node = FindByPointer(obj);
    if (node != m_Tracked.end())
        return (*node)->CreatedOnClient;

    return ShouldBeVisible(obj);
}

// Only caller IServerImpl::SubmitChat's local chat.
// Retail: 0x06cf7440
void CObserver::CollectCreatedOwners(std::set<unsigned int>* owners)
{
    for (SystemTrackedObject* const record : m_Tracked) {
        CSrvGameObject* const obj = record->Object;
        if (obj == nullptr)
            continue;
        // OwnerPlayer read with NO null check on the CSimple narrowing, as in the original.
        unsigned int const owner = obj->Csimple()->GetOwnerPlayer();
        if (owner == 0)
            continue;
        if (!record->CreatedOnClient)
            continue;
        owners->insert(owner);
    }
}
