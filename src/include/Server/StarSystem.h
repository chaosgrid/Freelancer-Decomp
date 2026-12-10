// StarSystem: Server.dll's per-system database, the objects, players, docks and observers of one
// star system, with CObserver and the SysDB functions.
//
// CStarSystem is the IObjDB of its system (IObjDB.h). It embeds the tracked-object lists and
// creates ships, solars, loot, mines and projectiles for the clients.
//
// Retail: Server.dll, classes StarSystem and Observer.

#pragma once

#include <list>
#include <set>

#include "Common/Universe.h"
#include "Common/IObjDB.h"
#include "Common/MetaList.h"
#include "Exports.h"
// CRemotePhysicsSimulation: SystemTrackedObject embeds one by value, so the definition
// has to be visible here and not only in the .cpp.
#include "Common/RemotePhysics.h"
#include "RPC/IClientArgs.h"

// SrvGameObject.h, what the lists below store. Not SERVER_API: the original Server.dll
// exports no symbol of this class, and a dllexport on this forward declaration makes the
// whole class dllexport, with its implicit copy constructor, operator= and vtables.
class CSrvGameObject;
class CSrvEqObj;   // SrvGameObject.h (CStarSystem::TractorLoot)
class CSrvLoot;    // SrvGameObject.h (CStarSystem::TractorLoot)
class CSrvSolar;   // SrvGameObject.h (CStarSystem::CreateSolar)
class CSrvShip;    // SrvGameObject.h (CStarSystem::CreateShip)
struct CShipCreateRequest; // CreateInfo.h (CStarSystem::CreateShip)

// DamageList.h's DamageList. Only ever used through a pointer here
// (CStarSystem::DamageObject below), so a declaration is enough and this header
// stays cheap to include.
struct DamageList;

// IServerTypes.h -- the CStarSystem members below take these by const reference.
struct TractorObjectsInfo;
struct SPObjUpdateInfo;
struct SPMunitionCollisionInfo;
struct SPBadLandsObjCollisionInfo;

// SrvGameObject.h -- CStarSystem's asteroid factories hand these back, and
// the explosion takes its record by reference. Pointer/reference only here.
namespace SrvAsteroid {
class CSrvMedAsteroid;
class CSrvMedMine;
}
struct ExplosionDamageEvent;
struct FLootRecord;   // GameObjectEvents.h, one loot element
struct ServerLaunchRecord;  // SrvGameObject.h, the CServerEquip launch record
struct ServerBulletRecord;  // SrvGameObject.h, CSrvGun::LaunchBullets' record

// The record CSrvGameObject::OnCollision builds and CStarSystem::CollisionDamage reads:
// the collision source (this object), the sub-object it was hit on, the partner and the
// partner's sub-object, and Collision::CalcCollisionDamage's result.
struct CollisionDamageInfo {
    unsigned int SourceID;            // +0x00  GetID()
    unsigned int SourceSubObjID;      // +0x04  the event's sub-object word, widened
    unsigned int TargetID;            // +0x08  the partner's GetID()
    unsigned short TargetSubObjID;    // +0x0c
    float Damage;                     // +0x10
};
static_assert(sizeof(CollisionDamageInfo) == 0x14, "CollisionDamageInfo is the 0x14-byte collision record");

// IClientArgs.h -- the BURNFUSE argument CSrvEqObj::LightFuse / UnlightFuse build and
// CStarSystem::BroadcastFuse fans out.
struct ServerBurnFuseInfo;

// CreateInfo.h's CREATESHIP record, the first argument of
// CObserver::CreateShipForPlayer below. Pointer-only here as well.
struct CShipCreateInfo;
struct Costume;           // Costume.h, 13 dwords (FLPACKET_SERVER_SENDCOMM)
struct CSolarCreateInfo;  // CreateInfo.h, CREATESOLAR's record
struct ServerCreateLootRequest;  // CreateInfo.h, CREATELOOT's record
struct ServerCreateProjectileInfo; // CreateInfo.h
struct ServerCreateGuidedInfo;     // CreateInfo.h

// ---------------------------------------------------------------------------
// CObjectList: the type of CStarSystem's ten object lists, a CMetaList<CSrvGameObject>
// whose node Data is the object wrapper. These are not the player list's nodes (a
// std::list of CObserver); do not unify them.
//
// The default constructor sets m_UseHeap; the copy constructor copies nothing and clears
// it. SysDB's build loop default-constructs a temporary and inserts a copy of it, so every
// CStarSystem in SysDB::g_SysMap has m_UseHeap = 0 on all ten lists: nodes are deleted,
// never pooled. There is no destructor beyond CMetaList's own.
// ---------------------------------------------------------------------------
struct CObjectList : public CMetaList<CSrvGameObject> {  // retail: ObjectList
    CObjectList() : CMetaList<CSrvGameObject>(true) {}
    CObjectList(CObjectList const& other) : CMetaList<CSrvGameObject>(false) { (void)other; }

    // CStarSystem reads and writes the list's fields directly.
    using CMetaList<CSrvGameObject>::m_Head;
    using CMetaList<CSrvGameObject>::m_Tail;
    using CMetaList<CSrvGameObject>::m_UseHeap;
    using CMetaList<CSrvGameObject>::m_FreeList;
    using CMetaList<CSrvGameObject>::FreeNode;

    // The first node whose object's GetID() equals id, or null.
    MetaNode<CSrvGameObject>* FindByID(unsigned int id) const;

    // How many nodes' objects answer a non-zero `mask & GetTypeBits()`. Unguarded:
    // node->Data is dereferenced straight away.
    unsigned int CountType(unsigned int mask) const;

    // Up to maxCount CSimple ids into outIDs of the objects in this list whose CSimple
    // type bits meet typeMask -- not destroyed when the mask has OBJ_SHIP_MASK -- and that
    // lie within radius of *pos (squared distance <= radius * radius as a float); a
    // negative radius takes every match. Returns the count. Caller:
    // CStarSystem::ScanObjects (ships, solars).
    unsigned int CollectInSphere(unsigned int* outIDs, unsigned int maxCount, Vector const* pos,
                                   float radius, unsigned int typeMask) const;

    CObjectList& operator=(CObjectList const&) = delete;

    // Calls CSrvGameObject::Update(dt) on each node's object, and when Update returns
    // false removes the node and appends its object to deferred (always m_Deferred).
    void Tick(float dt, CObjectList* deferred);
};

// The node of a CObjectList. Kept as a name because the list walks all
// over Server.dll spell it this way.
typedef MetaNode<CSrvGameObject> SystemListNode;

// ---------------------------------------------------------------------------
// Each player in a system has a CObserver in CStarSystem::m_Players. The observer owns a
// list of SystemTrackedObject records, one per object this player knows about, and a set
// of object ids whose damage update waits until the object is visible again.
// ---------------------------------------------------------------------------

// One tracked object, an element of CObserver::m_Tracked.
struct SystemTrackedObject {
    // The object being tracked.
    CSrvGameObject* Object;
    // The original has a dword here, the alignment gap before the 8-aligned
    // simulation, that nothing writes or reads.
    // The network-physics interpolator, by value.
    CRemotePhysicsSimulation Simulation;
    // "The client has been told this object exists". AddTrackedObject seeds it from
    // SinglePlayer(), so in single player every record starts already created. It is the
    // visibility answer for a tracked object, and the destroy notification goes out only
    // when it is set.
    bool CreatedOnClient;
};

// CObserver: the per-player view, an element of CStarSystem's player list. Polymorphic,
// with the virtual destructor as its only virtual member.
class CObserver {  // retail: Observer
public:
    // Builds the empty tracked-object list and the pending-damage set, zeroes the rest;
    // the only value that comes in is the session id.
    explicit CObserver(unsigned int inPlayerID);

    // Used by the player list's push_back and by
    // CStarSystem's copy constructor. The tracked records are shared with the
    // source, not duplicated (the list holds pointers); the pending-damage set is
    // copied.
    CObserver(CObserver const& source);

    // Destroys every tracked record (each one's CRemotePhysicsSimulation first); the
    // list and the pending-damage set free their own nodes.
    virtual ~CObserver();

    unsigned int GetPlayerID() const { return m_PlayerID; }

private:
    // The original has a dword here that nothing writes or reads.
    // The objects this view tracks, one record each, in the order they were added. The
    // records are owned by the view: ~CObserver deletes them.
    std::list<SystemTrackedObject*> m_Tracked;
    // Object ids whose damage update waits. DamageObject, the per-player
    // FLPACKET_SERVER_DAMAGEOBJECT gate, is its only writer: when the player cannot see the
    // object it remembers the id here instead of dropping the update. Update retries each
    // id that ShouldBeVisible now accepts, sends SendServerDamageObject and erases it;
    // OnObjectLeftSystem clears the set. A real member: do not memcpy a CObserver.
    std::set<unsigned int> m_PendingDamageIDs;
    // OnObjectLeftSystem latches it when the object that left is this player's
    // own ship (PlayerData::ShipObjectID). All the "create this object on the client"
    // notifiers (ship, solar, countermeasure, loot, guided, mine) return silently while it
    // is set. The name is the port's.
    unsigned char m_ShipGone;
    // The original has a dword here that nothing writes or reads.
    // The observer's own clock. Update accumulates its
    // double argument into it and stamps it (narrowed to float) into every UPDATEOBJECT
    // so the client can order samples.
    double m_ElapsedTime;
    unsigned int m_PlayerID;
    Vector m_Position;

public:
    // ---------------------------------------------------------------------------
    // Members retail does not export; the names are the port's.
    // ---------------------------------------------------------------------------

    // Starts tracking an object for this player: allocates the record, constructs its
    // CRemotePhysicsSimulation in place, seeds CreatedOnClient from SinglePlayer() and
    // appends the record. Returns the record.
    SystemTrackedObject* AddTrackedObject(CSrvGameObject* obj);

    // "This object is not tracked yet; should it become visible?" Reached only from
    // IsObjectVisible's miss path.
    //   true  when the object is null, in single player, or when the object's own
    //         CSimple::OwnerPlayer is this view's player
    //   otherwise a squared-distance test against one of three radii, chosen by
    //   ownership and grouping:
    //     object has no owning player            -> 2500^2
    //     owner is in a different group, or this
    //     player is in no group at all           -> 5000^2
    //     owner is in the same group             -> 10000^2
    //   The group is PlayerData::Group, only tested for null and compared between the
    //   two players.
    bool ShouldBeVisible(CSrvGameObject* obj);

    // "Can this player see this object right now?"
    bool IsObjectVisible(CSrvGameObject* obj);

    // The same question by object id: true in single player; otherwise the id is
    // resolved (Server_LookupGameObject) and the answer is IsObjectVisible's for the
    // object, a null object included.
    bool IsObjectIDVisible(unsigned int objID);

    // Multiplayer only: the tracked record for rec->ObjectID gets
    // FLPACKET_COMMON_UPDATEOBJECT (SendCommonUpdateObject) when already created on the
    // client, and its CRemotePhysicsSimulation::RemoteUpdate(pos, orientation, time)
    // either way. Only caller: CStarSystem::SPObjUpdate.
    void SendObjectUpdate(CommonUpdateObjectInfo const* rec);

    // If objID is a CShip this view can see, SendServerMiscObjUpdateObjectGroup(the
    // view's player id, objID, the ship's group id). Only caller:
    // CStarSystem::SendGroupChange.
    void SendGroupChange(unsigned int objID);

    // Collects into owners the owning player (CSimple::OwnerPlayer) of every tracked
    // object this view has already created on its client. Local chat's recipient list.
    void CollectCreatedOwners(std::set<unsigned int>* owners);

    // FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE for one view. If obj is tracked by this view
    // and already created on its client, the ship's CEqObj::GetEquipDescList fills a local
    // EquipDescVector and SendServerRemoteObjectCargoUpdate sends it with (the view's
    // player id, the ship's id, the vector, 1). The ship is the CLASS_SHIP narrowing of
    // Cobject(), not null-tested. Only caller: CStarSystem::SendRemoteCargoUpdate.
    void SendRemoteCargoUpdate(CSrvGameObject* obj);

    // "This object has been destroyed".
    bool OnObjectDestroyed(CSrvGameObject* obj, int kind);

    // The per-player FLPACKET_SERVER_DAMAGEOBJECT gate.
    //
    // Both records are Common's DamageList: the sole caller, CStarSystem::DamageObject,
    // passes its own list and the reduced one it built. This function only tests the
    // second one's size (deferredRecord->Count) and hands whichever it picked to
    // SendServerDamageObject, whose rpclocal marshaller reads it as a DamageList.
    void DamageObject(unsigned int objID, DamageList* primaryRecord, DamageList* deferredRecord);

    // The per-frame observer update (src/Game/Server/Space/Observer.cpp); the argument is
    // one double.
    //
    // Nothing happens in single player. Otherwise it runs in five phases, each one
    // re-checking the IClient bandwidth gauge (see the BANDWIDTH_CEILING note in the .cpp):
    //   1. split the tracked list in two -- already-created records get
    //      CRemotePhysicsSimulation::Doit(Dt), not-yet-created ones are queued;
    //   2. for every not-yet-created record that is now visible, send the matching
    //      CREATE* packet and move it to the created list;
    //   3. for every created record: if it is no longer visible send
    //      DESTROYOBJECT and clear its flag, otherwise ask CheckForSync and, when
    //      it says yes, insert the record into a third list kept in DESCENDING
    //      CRemotePhysicsSimulation::GetSimulationTime() order;
    //   4. drain that third list into UPDATEOBJECT packets;
    //   5. retry the deferred-damage set (m_PendingDamageIDs) -- resolve each id,
    //      keep the ones that are visible again, build the object's DamageList and
    //      send DAMAGEOBJECT, erasing the id from the set.
    void Update(double dt);

    // "This object has left the system". Drops the object from the tracked list, clears
    // the whole deferred-damage set, latches m_ShipGone when the departing object is this
    // player's own ship, and sends FLPACKET_SERVER_SYSTEM_SWITCH_OUT
    // (SendServerSystemSwitchOut) when either the record had been created on the client or
    // m_ShipGone is now set.
    //
    // The wire payload is the two dwords { *objID, *destination }; both come by pointer.
    void OnObjectLeftSystem(unsigned int const* objID, unsigned int const* destination);

    // "This object has landed". Drops the object from the tracked list, and when the
    // record had been created on the client or the object is this player's own ship, sends
    // FLPACKET_SERVER_LAND (SendServerLand) with the payload {*objID, *dockTargetID,
    // *baseID}; outside single player the player's own ship landing first autosaves the
    // slot. Its only caller is CStarSystem::ProcessDockQueue, walking the dock queue
    // (SystemDockEntry below). dockTargetID is the dock target's GetID() (0 if none) and
    // baseID is the dock entry's BaseID.
    void OnObjectLanded(unsigned int const* objID, unsigned int const* dockTargetID,
                          unsigned int const* baseID);

    // ---------------------------------------------------------------------------
    // The five "tell this client the object exists" notifiers:
    //   CreateShipForPlayer     -> SendServerCreateShip
    //   CreateCounterForPlayer  -> SendServerCreateCounter
    //   CreateLootForPlayer     -> SendServerCreateLoot
    //   CreateGuidedForPlayer   -> SendServerCreateGuided
    //   CreateMineForPlayer     -> SendServerCreateMine
    //
    // All five share one body:
    //   1. return at once when m_ShipGone is set;
    //   2. per object: when CSrvGameObject::IsDestroyed(), FDUMP and return without
    //      tracking anything;
    //   3. AddTrackedObject(obj);
    //   4. outside single player, drop out silently unless ShouldBeVisible(obj);
    //   5. mark the record CreatedOnClient and hand the payload to the IClient method.
    // The ship one does not follow 4/5; see its own comment in Observer.cpp.
    //
    // The first argument is the record the packet carries. The caller builds it and these
    // five only forward it. All five record types are published in
    // src/include/Server/CreateInfo.h, the one declaration rpclocal's marshallers read too.
    // The ship notifier writes a field of its record; the other four only forward theirs.
    void CreateShipForPlayer(CShipCreateInfo* info, CSrvGameObject* obj);

    // CREATESOLAR for one view: nothing when m_ShipGone; otherwise
    // SendServerCreateSolar(player id, info) when the solar should be visible to this view
    // or info->Dynamic is set. No tracked record is made. Only caller
    // CStarSystem::CreateSolar.
    void CreateSolarForPlayer(CSolarCreateInfo* info, CSrvGameObject* obj);

    // FLPACKET_SERVER_SENDCOMM for one view. Outside single player both the sender and the
    // receiver must be visible to the view (each looked up by id, then IsObjectVisible);
    // then SendServerSendComm with the view's player id, the caller's arguments and "the
    // receiver is this view's own ship". Only caller CStarSystem::SendComm.
    void SendComm(unsigned int senderID, unsigned int receiverID, unsigned int voiceID,
                   Costume const& cost, unsigned int captionIDs, unsigned int* textIDs,
                   int textCount, unsigned int permutationIDs, float duration);
    void CreateCounterForPlayer(ServerCreateProjectileInfo const* payload, CSrvGameObject* obj);
    void CreateMineForPlayer(ServerCreateProjectileInfo const* payload, CSrvGameObject* obj);

    // The loot and guided notifiers take a range of objects rather than one object. The
    // loot one walks the whole range; the guided one uses only *first, after checking the
    // range is not empty. The range is passed explicitly instead of a container so that
    // neither the iterator-debug pointer nor a copy of the vector can creep in.
    void CreateLootForPlayer(ServerCreateLootRequest* payload, CSrvGameObject* const* first,
                                CSrvGameObject* const* last);
    void CreateGuidedForPlayer(ServerCreateGuidedInfo const* payload, CSrvGameObject* const* first, CSrvGameObject* const* last);

    // The per-player half of CStarSystem::SendMineExplosion. In multiplayer the mine is
    // resolved by id and the packet goes out only when this player can see it; in single
    // player it always goes. SendServerExplodeAsteroidMine
    // (FLPACKET_SERVER_EXPLODEASTEROIDMINE) with the view's player id and rec.
    void SendMineExplosion(MineExplosion* rec);

    // The tracked-list search by GetID(). Defined in Observer.cpp.
    std::list<SystemTrackedObject*>::iterator FindByID(unsigned int objID);

    // The tracked-list search by object pointer. Defined in Observer.cpp.
    std::list<SystemTrackedObject*>::iterator FindByPointer(CSrvGameObject* obj);
};

// ---------------------------------------------------------------------------
// The element of CStarSystem::m_DockQueue: one object that has finished docking with
// something this step and is waiting for the system's own update (ProcessDockQueue) to
// land it or hand it over. QueueDock is the only producer.
//
// Both watchers watch the CWatchable sub-object of a CSrvGameObject wrapper. Object is
// the object that docks (the ship), Target what it docked with (null when
// IServerImpl::Dock queues a forced landing), BaseID the base id the LAND packet
// carries, and Land selects "land" (true) over "dock without landing" (false: the
// moor_small/moor_medium/moor_large docking spheres, types 3/4/5 -- see
// pub::SpaceObj::InstantDock's docking-sphere test). Names are the port's.
// ---------------------------------------------------------------------------
struct SystemDockEntry {
    BaseWatcher Object;
    BaseWatcher Target;
    unsigned int BaseID;
    bool Land;

    SystemDockEntry() : BaseID(0), Land(false) {}
    // BaseWatcher's own implicit copy would copy the watcher
    // chain link raw; retail re-links each watcher instead.
    SystemDockEntry(SystemDockEntry const& other)
        : BaseID(other.BaseID), Land(other.Land)
    {
        Object.Set(other.Object.Target());
        Target.Set(other.Target.Target());
    }
    SystemDockEntry& operator=(SystemDockEntry const&) = delete;

    // The watched CWatchable back to its wrapper, with the null test.
    static CSrvGameObject* WatchedObject(BaseWatcher const& watcher);
};

// CStarSystem: the runtime state of one star system, the mapped value of SysDB::g_SysMap.
// An IObjDB with exactly IObjDB's four virtual methods and no virtual destructor.
class CStarSystem : public IObjDB {  // retail: StarSystem
public:
    // Only caller: SysDB's build loop, which builds a temporary and inserts a copy of it.
    CStarSystem();
    // Builds the map's value_type pair; the map's node constructor inlines the same body.
    CStarSystem(CStarSystem const& other);
    // Runs inlined in the map pair's destructor.
    ~CStarSystem();
    CStarSystem& operator=(CStarSystem const&) = delete;

    // SysDB's per-entry init, run on the mapped value right after the insert.
    void Init(unsigned int systemID);

    // -- IObjDB ---------------------------------------------------------------
    IObjRW* __thiscall GetNext(ObjDBCursor* cursor) override;
    IObjRW* __thiscall FindByID(unsigned const* objectID) override;
    Universe::ISystem* __thiscall GetZoneDB() override;
    ISpatialPartition* __thiscall GetBucket(unsigned typeMask) override;

    // The object with this id in any of seven lists, searched in the order m_Ships,
    // m_Loot, m_GuidedMunitions, m_Mines, m_CounterMeasures, m_MedAsteroids, m_Solars;
    // null for an id with no bit inside 0x3fffffff. m_Beams, m_DockingSolars and
    // m_Deferred are never searched.
    CSrvGameObject* FindObject(unsigned int id);

    // The same, but the type mask picks one list (-1 falls back to FindObject).
    CSrvGameObject* FindObject(unsigned int id, unsigned int typeMask);

    Universe::ISystem* GetSystemInfo() const { return m_SystemInfo; }

private:
    // The Universe system this entry stands for. Init, which SysDB's build loop runs on
    // every new entry, stores Universe::GetSystem(systemID) here; every read of the
    // system's own nickname id goes through it.
    Universe::ISystem* m_SystemInfo;

    // The view of every player currently in this system, in arrival order. Declared before
    // the dock queue, so the destructor frees the dock queue first.
    std::list<CObserver> m_Players;

    // The dock queue (SystemDockEntry above). QueueDock is its only producer, the landing
    // block of the system update (ProcessDockQueue) its only consumer, which empties it.
    std::list<SystemDockEntry> m_DockQueue;

    // The system's spatial partition. Load() stores NewSpatial("BSP") here and bulk-adds
    // every solar; GetBucket returns it; Unload frees it with FreeSpatial and nulls it.
    // The copy constructor copies the pointer; the destructor does not free it.
    ISpatialPartition* m_Spatial;

    // The original has a vector here that the constructors, Unload and the destructor
    // create, empty and free; nothing fills or reads it.

    // The ten object lists (CObjectList above), named by the type mask each one answers
    // to in GetNext and FindObject(id, typeMask).
    // OBJ_SHIP_MASK (CREATESHIP in AddPlayer).
    CObjectList m_Ships;
    // OBJ_LOOT (CREATELOOT).
    CObjectList m_Loot;
    // OBJ_SOLAR_NO_WAYPOINT_MASK (CREATESOLAR); the BSP is built from it.
    CObjectList m_Solars;
    // OBJ_GUIDED (CreateGuided).
    CObjectList m_GuidedMunitions;
    // OBJ_BULLET; the multiplayer step calls CBeam::Move on every object in it.
    CObjectList m_Beams;
    // OBJ_MINE (CreateMine).
    CObjectList m_Mines;
    // OBJ_COUNTERMEASURE (CreateCounterMeasure).
    CObjectList m_CounterMeasures;
    // OBJ_ASTEROID / OBJ_DYNAMIC_ASTEROID: the SrvAsteroid medium asteroids and mines
    // (CreateMedAsteroid, CreateMedMine); torn down next to the asteroid fields in Unload.
    CObjectList m_MedAsteroids;
    // In no GetNext mask: solars with live CSrvEqObj dock-queue entries (AddDockingSolar
    // and RemoveDockingSolar per entry); every object in it gets Update once per step.
    CObjectList m_DockingSolars;
    // Objects whose Update() answered false; the step deletes them.
    CObjectList m_Deferred;

public:
    // Loaded flag (AddPlayer tests it for zero, Load() for one).
    unsigned char Loaded;

    // The number of players in this system whose id is not excludeID. The only member of
    // the class that Server.dll exports, so it carries SERVER_API itself rather than the
    // class.
    SERVER_API unsigned int CountPlayers(unsigned int excludeID) const;  // retail: count_players

    // ------------------------------------------------------------------
    // RemovePlayer: the first half of both "player left this system" entry points
    // (PlayerSwitchedOut and PlayerDB_LeaveSystem). Two independent passes:
    //
    //  (a) the player list: remove the first view whose player id equals sessionID. Only
    //      the first match goes.
    //
    //  (b) m_Ships: every object whose CSimple OwnerPlayer equals sessionID and which is
    //      not IsDestroyed() gets Destroy(DESTROY_VANISH, GetID()).
    void RemovePlayer(unsigned int sessionID);

    // PlayerSwitchedOut: the system-switch twin of PlayerDB_LeaveSystem (ObjectLookup.cpp).
    // Only caller: IServerImpl::SystemSwitchOutComplete, with (session id, the destination
    // system id). In order: RemovePlayer(sessionID); PlayerData::FlushPendingVisits on the
    // player's slot; when destSystemID != 0, controller event SYSTEM_EXIT {system id,
    // destSystemID, sessionID}; in single player with the system loaded, clear Loaded, send
    // SYSTEM_UNLOADED {system id} and Unload(). The name is the port's.
    void PlayerSwitchedOut(unsigned int sessionID, unsigned int destSystemID);

    // ActivateObject: only caller pub::SpaceObj::Activate. The object as a CSrvEqObj
    // (none -> false); CSrvEqObj::Activate(on, index); failed -> false, unchanged -> true.
    // A change sends ACTIVATEOBJECT {id, on, index} through SendServerActivateObject to
    // every player when the object is a solar, else only where CObserver::IsObjectVisible;
    // then true. The name is the port's.
    bool ActivateObject(CSrvGameObject* obj, bool on, unsigned int index);

    // SpawnMinedLoot: only caller IServerImpl::MineAsteroid, with (pos, crate archetype,
    // loot archetype, count). A fresh id from FLIDMaker; the contents archetype (none ->
    // return); the container archetype when non-zero, else (or when unknown) the contents'
    // GetLootAppearance() (none -> return); then one FLootRecord {id, container, its
    // HitPts, contents, its HitPts, count, pos, identity orientation, velocity
    // RandomInsideSphere(20), angular velocity RandomInsideSphere(3)} through
    // CreateLoot(0, 3, &rec, 1). The name is the port's.
    void SpawnMinedLoot(Vector const& pos, unsigned int containerArchID,
                          unsigned int contentsArchID, int count);

    // SendTractorObjects: every player but skipPlayerID that sees info.ObjectID gets a
    // copy {ObjectID, TractorEquipID, the ids of info.TargetIDs that player sees} through
    // SendCommonTractorObjects. The name is the port's.
    void SendTractorObjects(unsigned int const& skipPlayerID, TractorObjectsInfo const& info);

    // TractorLoot: only caller CSrvTractor::Notify, with (loot, ship, the ship's free
    // space for the contents, the tractor's equipment id). The name is the port's.
    //   take = min(space, the loot's units), unsigned.
    //   Health 1.0f; a non-combinable good carries ContentsHitPts / HitPts; a combinable
    //   commodity with decay > 0 taken whole carries
    //   max(ContentsHitPts - the loot's decay accumulator, 0) / HitPts; any other
    //   combinable good 1.0f.
    //   AddCargo(ship, arch, take, health, the loot's temporary flag).
    //   Controller event LOOT_ACQUIRED {loot id, ship id, cargo sub id, Arch2Good(arch),
    //   take}.
    //   ITEMTRACTORED (SendServerItemTractored) to every player that sees the ship.
    //   take < units: units -= take. Otherwise the tractor drops the target (unless a
    //   player ship in single player), the loot is destroyed (DESTROY_TRACTORED, ship id)
    //   and units = 0.
    void TractorLoot(::CSrvLoot* lootObj, CSrvEqObj* ship, unsigned int space, unsigned short tractorID);

    // UseItem: named after its packet, FLPACKET_SERVER_USE_ITEM. Only caller:
    // CSrvEqObj::UseItem, after CECargo::RemoveFromStack, with (the object, equip id,
    // count). A player's ship first loses the items (PlayerData::RemoveEquipment); then
    // USE_ITEM {id, equipID, count} through SendServerUseItem to every player that sees
    // the object.
    void UseItem(CSrvGameObject* obj, unsigned short equipID, int count);

    // SPObjUpdate: named after its only caller, IServerImpl::SPObjUpdate, with (info, the
    // sender's session id). The ship in m_Ships whose CSimple id is info.ObjectID (none ->
    // return); PhySys::RCSet(ship, pos, orientation, time); a CommonUpdateObjectInfo from
    // info; CObserver::SendObjectUpdate for every player but sessionID.
    void SPObjUpdate(SPObjUpdateInfo const& info, unsigned int sessionID);

    // ScanObjects: callers in pub::System and pub::SpaceObj. The name is the port's.
    //   typeMask & OBJ_SHIP_MASK: m_Ships.CollectInSphere.
    //   No bit of OBJ_SOLAR_NO_WAYPOINT_MASK in typeMask -> return.
    //   radius not > 0: m_Solars.CollectInSphere into the rest of the buffer;
    //   otherwise the spatial bucket's sphere query with {pos, radius} into a 0x800-slot
    //   block; each hit whose GetType succeeds and meets typeMask adds its GetID().
    // Returns how many ids were written.
    unsigned int ScanObjects(unsigned int* outIDs, unsigned int maxCount, Vector const* pos,
                              float radius, unsigned int typeMask);

    // ------------------------------------------------------------------
    // AddPlayer: the only thing that grows the player list.
    //   - When the system is not loaded yet, Load() first.
    //   - A session id with no bit inside 0x3fffffff is rejected outright; the top two
    //     bits do not count.
    //   - A CObserver built from the session id is appended to m_Players.
    //
    // Then the initial synchronisation, three passes over m_Solars, m_Ships and m_Loot.
    // The counts come from CObjectList::CountType(0xffffffff), which counts only the
    // nodes whose object answers a non-zero `mask & GetTypeBits()`.
    //   Single player: build the wire payload for every ship and loot object and send it
    //     straight away (CREATESHIP, CREATELOOT). Consistent with AddTrackedObject seeding
    //     CreatedOnClient from SinglePlayer(): the local client is told everything at once.
    //   Multiplayer: only register each ship and loot object in the joining player's
    //     tracked list and leave CreatedOnClient false, so the per-frame range check sends
    //     the creates later.
    // The one thing multiplayer does eagerly is the solar pass, preceded by
    // PlayerDB::SendSystemID. Per node: a dynamic solar gets CREATESOLAR
    // (SendServerCreateSolar); every other node, static solars included, gets its damage
    // list (SendServerDamageObject) if it has one. Every solar then gets SETREPUTATION
    // (SendServerSetReputation), one SETTARGET per functioning gun with a target
    // (SendCommonSetTarget) and one ACTIVATEOBJECT per active state
    // (SendServerActivateObject).
    // ------------------------------------------------------------------
    void AddPlayer(unsigned int sessionID);
    // AddPlayer's steps, in its order: the multiplayer solar pass (SendSystemID first), the
    // ships, the loot (the zero-count return). Defined in StarSystem.cpp.
    void SyncSolarsToPlayer(unsigned int sessionID);
    void SyncShipsToPlayer(CObserver* view, unsigned int sessionID, bool single);
    void SyncLootToPlayer(CObserver* view, unsigned int sessionID, bool single);

    // ------------------------------------------------------------------
    // Load: AddPlayer's first statement, and the only thing that puts objects into a
    // system. Its Loaded guard compares against 1, while AddPlayer's compares against
    // zero.
    //
    // In order:
    //   PhySys::Startup(system id).
    //   Single player: LoadSolars() wraps every solar the client already built, and
    //     SrvAsteroid_MapSystem mirrors its asteroid fields.
    //   Otherwise: Universe::GetFilename for the system file, CmnAsteroid::Load,
    //     SrvAsteroid_LoadSystem, then an INIReader over the file and LoadObject for every
    //     [Object] section.
    //   The BSP spatial partition: NewSpatial("BSP"); when that is not null, one
    //     SpatialEntry {object, position, radius} per solar, handed to AddArray, then
    //     freed.
    //   Loaded = 1, then controller event SYSTEM_LOADED {system id}.
    // ------------------------------------------------------------------
    void Load();

    // ------------------------------------------------------------------
    // LoadSolars: single player only. The client already built the system's solars, so
    // each one is wrapped: CObject::FindFirst(CLASS_SOLAR), then per object AddRef; a new
    // CSrvSolar; AttachExisting(the object when it is a CLASS_SOLAR, else null);
    // EnterSystem(this, null); CheckFuses; Release; the wrapper appended to m_Solars;
    // FindNext. When the walk found nothing: an FDUMP warning "failed to find any solar
    // objects". The name is the port's.
    // ------------------------------------------------------------------
    void LoadSolars();

    // ------------------------------------------------------------------
    // LoadObject: multiplayer, one [Object] section of the system file. A
    // CSolar::CreateParms filled by CSolar::ReadObj (its bool dropped); no archetype ->
    // null. Otherwise: the archetype's Load; a new CSrvSolar; Create(arch);
    // CSolar::Init(parms); the wrapper appended to m_Solars; the archetype's Release;
    // EnterSystem(this, null); CheckFuses; returns the wrapper. The name is the port's.
    // ------------------------------------------------------------------
    CSrvGameObject* LoadObject(INIReader& reader);

    // ------------------------------------------------------------------
    // CreateSolar: a scripted solar from a CREATESOLAR request; only caller
    // pub::SpaceObj::CreateSolar. Returns the new wrapper. req is written to: MarkedBy and
    // VibeOtherGroupID per player before CObserver::CreateSolarForPlayer hands it on. The
    // name is the port's.
    //   A new CSrvSolar created from Archetype::GetSolar(req.ArchetypeNickname).
    //   CSolar::CreateParms: the CEqObj defaults, then the solar fields from req (id, hit
    //     points, position, orientation, visit value, docking base, vibe, costume, voice,
    //     loadout plus req.Equipment, collision groups, nickname, dynamic); CSolar::Init.
    //   req.MarkPlayerID & 0x3fffffff -> MarkForPlayer(req.MarkPlayerID, 1).
    //   EnterSystem(this, null), CheckFuses, appended to m_Solars.
    //   The spatial bucket's single Add with {wrapper, GetPosition(), the CSolar radius}.
    //   CObject::EnableCollisionsR(true).
    //   Every player view: req.MarkedBy = IsMarkedBy(player), req.VibeOtherGroupID = the
    //     player's RepVibe, then CreateSolarForPlayer.
    // ------------------------------------------------------------------
    ::CSrvSolar* CreateSolar(CSolarCreateInfo& req);

    // ------------------------------------------------------------------
    // CreateShip: callers pub::SpaceObj::Create and IServerImpl::PlayerLaunch. Returns the
    // new wrapper. The name is the port's.
    //   A new CSrvShip and a CShipCreateInfo copy of req.
    //   An owned ship in single player: Find(req's id); the client's CShip already exists.
    //   Otherwise: Create from Archetype::GetShip, then CShip::CreateParms with the CEqObj
    //     defaults and the ship fields from the copy (id, owner, hit points, position,
    //     orientation, velocities, vibe, tradelane flag, costume, voice, rank, loadout plus
    //     copy.Equipment, collision groups, group name, docking base); CShip::Init; for an
    //     owner in a player group, CShip::GroupID = the group's id.
    //   The CSrvShip::EquipState from req; req.MarkPlayerID & 0x3fffffff ->
    //     MarkForPlayer(it, 1).
    //   EnterSystem(this, null), SetEquipState, appended to m_Ships.
    //   Not single player, or unowned -> CObject::EnableCollisionsR(true) on the CShip.
    //   Every player view but the owner: copy.MarkedBy = IsMarkedBy(player), then
    //     CObserver::CreateShipForPlayer.
    // ------------------------------------------------------------------
    ::CSrvShip* CreateShip(CShipCreateRequest const& req);

    // ------------------------------------------------------------------
    // OnObjectDestroyed: the middle statement of CSrvGameObject::Destroy, called on the
    // object's own m_OwnerSystem.
    //
    //  (a) resolve the object's CSimple::OwnerPlayer; when it is zero, skip to (c).
    //  (b) when the session's ship object id is this object's own GetID():
    //        PlayerData::TerminateTrade, CancelTradeRequest(true),
    //        kind == DESTROY_FUSE -> SetRelativeHealth(0.0f, false),
    //        ShipObjectID = 0, controller event SPACE_EXIT {system id, session id}.
    //  (c) unconditionally, every player view's CObserver::OnObjectDestroyed(obj, kind).
    //
    // kind is the first argument of CSrvGameObject::Destroy; the second (the object id)
    // never reaches here.
    // ------------------------------------------------------------------
    void OnObjectDestroyed(CSrvGameObject* obj, int kind);

    // ------------------------------------------------------------------
    // FindSolar: the first object in m_Solars whose CSolar nickname equals *nicknameID
    // (the key comes by pointer). The CSolar narrowing is not tested: a non-solar's null
    // pointer is read anyway, relying on the list holding solars only.
    // Callers: pub::System::Find, IServerImpl::SystemSwitchOutComplete and one more.
    // ------------------------------------------------------------------
    CSrvGameObject* FindSolar(unsigned int const* nicknameID) const;

    // ------------------------------------------------------------------
    // CreateMedAsteroid / CreateMedMine: both are the same four steps: a new object of the
    // class; appended to m_MedAsteroids; Find(objID); EnterSystem(this, nullptr); the
    // object returned. Only caller: SrvAsteroidCube::ApplyMarker.
    // ------------------------------------------------------------------
    SrvAsteroid::CSrvMedAsteroid* CreateMedAsteroid(unsigned int const& objID);
    SrvAsteroid::CSrvMedMine* CreateMedMine(unsigned int const& objID);

    // ------------------------------------------------------------------
    // SendMineExplosion: copies rec and hands the copy to CObserver::SendMineExplosion for
    // every player view, in list order. Only caller: CSrvMedMine::Update.
    // ------------------------------------------------------------------
    void SendMineExplosion(MineExplosion const& rec);

    // ------------------------------------------------------------------
    // Explode: one explosion in this system. Callers include CSrvEqObj::Explode and
    // CSrvMedMine::Update.
    //  (1) inflictor = FindObject(blast.InflictorID).
    //  (2) PhySys::FindSphereCollisions(system id, blast.Position,
    //      blast.ExplosionArch->Radius, up to 0x3c parts); the roots of every part whose
    //      collision group is not blast.SkipCollisionGroup (stricmp, both non-null).
    //  (3) Damage pass, only when HullDamage > 0 or EnergyDamage > 0: per CLASS_SIMPLE
    //      root whose id is not the exploding object's and not already seen:
    //      FindObject(id); live objects -- unless the g_AllowPvp gate says two players do
    //      not hurt each other -- get a DamageList {cause, inflictor id, inflictor's
    //      OwnerPlayer}, ExplosionHit(blast, list) and ApplyDamageList(list).
    //  (4) Impulse pass, only when Impulse != 0: per CLASS_SIMPLE root with OwnerPlayer
    //      0 -- duplicates included -- the unit vector from the blast to its centre of
    //      mass (a random unit vector when they coincide) times Impulse, applied with
    //      PhySys::AddImpulseAtPoint at blast.Position when the object has a physics body.
    // ------------------------------------------------------------------
    void Explode(ExplosionDamageEvent const& blast);

    // ------------------------------------------------------------------
    // MunitionCollision: one munition hitting one object. Three callers, each passing an
    // SPMunitionCollisionInfo: IServerImpl::SPMunitionCollision (the client's record as
    // is) and the CSrvGuided and CSrvBullet OnCollision.
    //  (1) target = FindObject(info.ObjectID), shooter = FindObject(info.AttackerID).
    //  (2) g_AllowPvp == 0 and a shooter that IsPlayer(): return unless there is a
    //      target and it is not a player.
    //  (3) No target, or a destroyed one: return.
    //  (4) MunitionImpact {shooter, munition, sub-object, hit position} and a DamageList
    //      {DamageCause::GUN for an OBJ_BULLET munition, GUIDED_HIT for OBJ_GUIDED, else
    //      COLLISION; inflictor = shooter id; inflictor owner = the shooter's CSimple
    //      OwnerPlayer when the shooter exists}; target->MunitionHit, then
    //      target->ApplyDamageList.
    // ------------------------------------------------------------------
    void MunitionCollision(SPMunitionCollisionInfo const& info);

    // ------------------------------------------------------------------
    // CreateLoot: one CSrvLoot per record. Every caller passes (the source's GetID(),
    // mode, records, count) on the source's m_OwnerSystem:
    //   CSrvShip::TickJettison          (mode 1, count 1)
    //   the CSrvEqObj cargo dump        (mode 2)
    //   CSrvEqObj::DropLoot             (mode 2)
    //   the CSrvEqObj equipment destruction, twice (1 when the cause is CARGO_POD_JETTISON, else 2)
    // records is only read. The name is the port's.
    // ------------------------------------------------------------------
    void CreateLoot(unsigned int sourceObjID, int mode, FLootRecord const* records, int count);

    // ------------------------------------------------------------------
    // Four members CSrvEqObj / CSrvGameObject reach through m_OwnerSystem. Names are the
    // port's.
    //
    // NotifyObjectLeft: walks m_Ships then m_Solars and calls every object's
    // OnObjectLeftSystem(objID). Caller: CSrvGameObject::LeaveSystem.
    void NotifyObjectLeft(unsigned int objID);

    // CollisionDamage: damages target for a collision: skipped when g_AllowPvp is clear
    // and both sides are players, and when target is null or already destroyed;
    // otherwise a DamageCause::COLLISION DamageList (inflictor = the source, its owner
    // player) through target's DamageSubObj then ApplyDamageList. Caller:
    // CSrvGameObject::OnCollision.
    void CollisionDamage(CollisionDamageInfo const& rec, CSrvGameObject* target);

    // BadlandsCollision: the object named by info.ObjectID, found in this system, is
    // destroyed (DESTROY_FUSE, killer info.BadLandsObjID) unless it is missing, already
    // destroyed or invincible. Only caller IServerImpl::SPBadLandsObjCollision.
    void BadlandsCollision(SPBadLandsObjCollisionInfo const& info);

    // CollectDockableSolars: appends to out every object of m_Solars whose CEqObj has a
    // docking base id -- all of them when baseID is 0, else the ones whose id equals it --
    // and, only when baseID is 0, every one without a docking base whose type bits lie
    // inside OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE. Callers
    // IServerImpl::SPRequestInvincibility and one more.
    void CollectDockableSolars(std::list<CSrvGameObject*>& out, unsigned int baseID);

    // SendComm: pub::SpaceObj::SendComm's system half, and its only caller. Resolves the
    // sender's position (when it has an id), then for every valid player view either sends
    // FLPACKET_SERVER_SENDCOMM (CObserver::SendComm) or skips it, by who the view's ship
    // is, broadcast and a 10000-unit radius.
    void SendComm(unsigned int senderID, unsigned int receiverID, unsigned int voiceID,
                   Costume const& cost, unsigned int captionIDs, unsigned int* textIDs,
                   int textCount, unsigned int permutationIDs, float duration, bool broadcast);

    // BroadcastFuse: BURNFUSE to every player of this system who can see info.ObjectID.
    // Callers: CSrvEqObj::LightFuse / UnlightFuse.
    void BroadcastFuse(ServerBurnFuseInfo const& info);

    // ------------------------------------------------------------------
    // The IObjAffect notifiers CSrvShip / CSrvEqObj / CSrvGuided call after changing a
    // ship's controls. Names are the port's; bodies in StarSystemEvents.cpp. Every one
    // tells the players of this system who can see the object, and the ones with
    // sourceClient skip the player whose id equals it -- the client that asked for the
    // change.
    //
    // SendCommonActivateEquip. Caller: CSrvEqObj::ToggleItem.
    void NotifyActivateEquip(unsigned int const& objID, unsigned short const& equipID,
                               bool activate, int const& sourceClient);
    // SendCommonActivateCruise. Caller: CSrvShip::ToggleCruise.
    void NotifyCruise(unsigned int const& objID, bool engage, bool instant,
                       int const& sourceClient);
    // SendCommonActivateThrusters. Caller: CSrvShip::ToggleThrusters.
    void NotifyThrusters(unsigned int const& objID, bool activate, int const& sourceClient);
    // SendCommonSetTarget. Callers: CSrvShip::SetTarget, CSrvEqObj::SetGunTarget and
    // CSrvGuided::SetTarget.
    void NotifySetTarget(unsigned int const& objID, unsigned short const& subObjID,
                           IObjRW* target, unsigned short const& subTarget,
                           int const& sourceClient);
    // The owner's PlayerData loses the items, then SendCommonJettisonCargo. Caller:
    // CSrvShip::JettisonCargo.
    void NotifyJettison(CSrvGameObject* obj, unsigned short equipID, int count);
    // CompleteDock: a ship has gone into a dock (base, gate, lane). Callers:
    // CSrvEqObj::ProcessDockQueue and pub::SpaceObj::InstantDock. shipObj must be a
    // CSrvShip: the body writes its DockedObjID and dock exit timer. The name is the
    // port's.
    //   DockedObjID != 0 -> return (already on its way out).
    //   Every unowned ship in m_Ships with a behavior interface gets an
    //     EVENT_OBJECT_LEFT_SYSTEM behavior event {dock id, dock type, ship id}.
    //   Controller event DOCK_COMPLETE {ship id, dock id, system id}.
    //   Every player view: CObserver::OnObjectLeftSystem(&ship id, &dock id).
    //   DockedObjID = dock id.
    //   Owned ship: a dock with OBJ_JUMP_GATE or OBJ_JUMP_HOLE ->
    //     SetInvincible({INVINCIBILITY_DOCKING, true, true, 0.0f}).
    //   Unowned, single player: CShip::SetJumpedOut(false).
    //   Unowned, multiplayer: CObject::EnableCollisionsR(false), then the dock exit timer
    //     12.0f when the dock is a jump gate or hole, else 0.0f.
    void CompleteDock(CSrvGameObject* shipObj, CSrvGameObject* dock);

    // ------------------------------------------------------------------
    // The system-transfer trio (names are the port's). Callers:
    // IServerImpl::SystemSwitchOutComplete, pub::SpaceObj::JumpIn / Relocate and
    // InstantDock.
    //
    // ArriveShip, with (obj, jumpObj, pos, orient):
    //   bits = jumpObj ? jumpObj->GetTypeBits() : 0.
    //   An unowned obj (OwnerPlayer read unguarded): bits OBJ_JUMP_GATE or OBJ_JUMP_HOLE
    //     -> CShip::JumpIn(obj, pos, orient, 0.5f), the jump object argument being obj
    //     itself; else OBJ_AIRLOCK_GATE -> CShip::AirlockIn(pos, orient). The CShip is not
    //     null-tested.
    //   PayloadServerSystemSwitchIn {obj id, bits, pos, the orientation as a quaternion}.
    //   Every player view that sees obj: SendServerSystemSwitchIn.
    void ArriveShip(CSrvGameObject* obj, CSrvGameObject* jumpObj, Vector const& pos, Matrix const& orient);

    // RemoveShip, with (obj, outParms):
    //   owner = obj's CSimple::OwnerPlayer (read unguarded).
    //   Every player view whose player id is not owner:
    //     CObserver::OnObjectDestroyed(obj, 0).
    //   Server_LookupCacheForget(obj->GetID()).
    //   The first m_Ships node holding obj is removed.
    //   obj->LeaveSystem(outParms), whether or not the node was found.
    void RemoveShip(CSrvGameObject* obj, PhySys::CreateParms* outParms);

    // AddShip, with (obj, parms, pos, orient):
    //   parms->SystemID = the system id (parms not null-tested).
    //   The raw object (CLASS_OBJECT narrowing, not null-tested after it): position = pos,
    //     orientation = orient.
    //   DALib::g_Engine->UpdateInstance(its instance, 0, null).
    //   obj->EnterSystem(this, parms); appended to m_Ships.
    //   A CShipCreateInfo, filled when the object is a CShip.
    //   Every player view: info.MarkedBy = obj->IsMarkedBy(player id), then
    //     CObserver::CreateShipForPlayer(&info, obj).
    void AddShip(CSrvGameObject* obj, PhySys::CreateParms* parms, Vector const& pos, Matrix const& orient);

    // Launch: the name is the original's, from its FDUMP "StarSystem::launch() called on
    // a player!". `this` is not read. Only caller: pub::SpaceObj::InstantDock's launch
    // arm, after AddShip.
    //   An owned shipObj (OwnerPlayer read unguarded) -> that FDUMP error and return.
    //   The dock's CEqObj (null-tested), the ship's CShip (not tested);
    //   CShip::Launch(shipObj, the CEqObj, dockPortIndex);
    //   CSrvShip::ApplyLaunchInvincibility.
    void Launch(CSrvGameObject* shipObj, CSrvGameObject* dock, int dockPortIndex);
    // Controller event TRADELANE_ENTER, CShip::UseTradelane(true), the unowned ships'
    // behaviors, SendCommonGoTradeLane. Callers: IServerImpl::GoTradelane and
    // CSrvShip::GoTradelane.
    void NotifyGoTradelane(unsigned int shipID, unsigned int entranceID, unsigned int exitID,
                             bool fastExit, float speed);
    // Controller event TRADELANE_EXIT, CShip::UseTradelane(false), the unowned ships'
    // behaviors, SendCommonStopTradeLane. Callers: IServerImpl::StopTradelane and
    // CSrvShip::StopTradelane.
    void NotifyStopTradelane(unsigned int shipID, unsigned int entranceID, unsigned int exitID);

    // RemoveDockingSolar: removes the first node of m_DockingSolars whose object is obj.
    // Caller: CSrvEqObj::DestroyNotify, once per entry of its dock queue.
    void RemoveDockingSolar(CSrvGameObject* obj);

    // AddDockingSolar: appends obj to m_DockingSolars when its GetTypeBits() has any bit
    // of OBJ_SOLAR_NO_WAYPOINT_MASK; otherwise nothing. Caller: the CSrvEqObj dock-queue
    // insert, once the queue entry is linked. The name is the port's.
    void AddDockingSolar(CSrvGameObject* obj);

    // ------------------------------------------------------------------
    // RemoveSolar: only caller CSrvSolar::Destroy. The name is the port's.
    //   Server_LookupCacheForget(obj->GetID()).
    //   The first m_Solars node whose Data is obj is removed; none -> return false.
    //   The spatial bucket, when there is one, removes obj.
    //   obj is appended to m_Deferred; return true.
    bool RemoveSolar(CSrvGameObject* obj);

    // ------------------------------------------------------------------
    // The CServerEquip launch/notify entry points.
    // CreateMine: caller CSrvMineDropper::Launch, one call per ProjLaunchInfo.
    void CreateMine(ServerLaunchRecord const& rec);
    // CreateCounterMeasure: caller CSrvCounterMeasureDropper::Launch.
    void CreateCounterMeasure(ServerLaunchRecord const& rec);
    // CreateGuided: caller CSrvGun::LaunchGuided.
    void CreateGuided(ServerLaunchRecord const& rec);
    // CreateBullet: caller CSrvGun::LaunchBullets.
    void CreateBullet(ServerBulletRecord const& rec);
    // NotifyFireWeapon: caller CSrvGun::FireForward: the shooter's id, the one-element id
    // vector, the aim point
    // (rotated into the lock target's frame when there is one) and the client.
    void NotifyFireWeapon(unsigned int const& objID, std::vector<unsigned short> const& equipIDs,
                            Vector const& target, int sourceClient);

    // ------------------------------------------------------------------
    // AddCargo / RemoveCargo: the in-space half of pub::Player::AddCargo / RemoveCargo:
    // the docked half writes the PlayerData EquipDescList directly, these two write the
    // live ship object's EquipManager and then mirror the result back into the slot.
    //
    // Their names are the original's own: the failure path's FDUMP text is
    // "StarSys::add_cargo().  Failed to get client cargo description."
    //
    // RemoveCargo takes three arguments: the count is separate from the second argument
    // (the equipment id).
    //
    // The original reaches `this` through the object lookup's owning-container
    // out-parameter; this port has no owner chain in its FLID registry, so pub::Player::
    // calls these through CSrvGameObject::m_OwnerSystem, which is the same CStarSystem --
    // see the member's own comment in SrvGameObject.h.
    // ------------------------------------------------------------------
    unsigned short AddCargo(CSrvGameObject* obj, unsigned int archID, unsigned int count,
                             float health, bool mission);
    void RemoveCargo(CSrvGameObject* obj, unsigned short equipID, int count);

    // ------------------------------------------------------------------
    // Unload: the single-player "last player left, tear the system down" pass that
    // PlayerSwitchedOut, PlayerDB_LeaveSystem and Shutdown run after the SYSTEM_UNLOADED
    // event. For each object list it deletes every non-null Data through the wrapper's
    // CBase sub-object (`delete static_cast<CBase*>(obj)`, which destroys the whole
    // object), then frees the nodes and nulls the list's head and tail.
    //
    // In order:
    //   the whole player list is erased (each view's destructor);
    //   m_Ships, m_Loot, m_GuidedMunitions, m_Beams, m_Mines, m_CounterMeasures;
    //   m_Deferred: delete every Data, then CMetaList::Free;
    //   m_Solars, then FreeSpatial(m_Spatial) and m_Spatial = null when it was set;
    //   SrvAsteroid_UnloadSystem(system id), CmnAsteroid::Unload(system id), then
    //     m_MedAsteroids;
    //   PhySys::Shutdown(system id).
    // m_DockingSolars is never touched, and Loaded is not written (Shutdown clears it).
    void Unload();

    // ------------------------------------------------------------------
    // QueueDock: appends one SystemDockEntry to m_DockQueue: Object watches object,
    // Target watches target (each null when the argument is), BaseID = *baseID,
    // Land = *land. The queue gets a copy; the local element releases its watchers on
    // return. Callers: IServerImpl::Dock (target null, land true),
    // pub::SpaceObj::InstantDock and CSrvEqObj::ProcessDockQueue.
    // ------------------------------------------------------------------
    void QueueDock(CSrvGameObject* object, CSrvGameObject* target,
                    unsigned int const* baseID, bool const* land);

    // ------------------------------------------------------------------
    // Shutdown: when the system is loaded, clear Loaded, send controller event
    // SYSTEM_UNLOADED {system id} and tear the system down with Unload. Nothing when it is
    // not loaded. Callers: ProcessDockQueue (single player only) and SysDB_Shutdown.
    // ------------------------------------------------------------------
    void Shutdown();

    // ---------------------------------------------------------------------------
    // Members retail does not export; the names are the port's.
    // ---------------------------------------------------------------------------

    // CObserver::SendGroupChange on every view in the system's player list. Callers
    // CPlayerGroup::AddMember / DelMember after they stamp a ship's group id.
    void SendGroupChange(unsigned int objID);

    // CObserver::SendRemoteCargoUpdate on every view in the system's player list whose
    // player id is not obj's own CSimple::OwnerPlayer. Only caller:
    // IServerImpl::AcceptTrade, once per trading ship.
    void SendRemoteCargoUpdate(CSrvGameObject* obj);

    // Finds playerID's view in the system's player list and runs
    // CObserver::CollectCreatedOwners on it. No match: nothing.
    void CollectCreatedOwners(unsigned int playerID, std::set<unsigned int>* owners);

    // "This object has just taken damage". In src/Game/Server/Space/StarSystemObjects.cpp.
    //
    // It does two unrelated things:
    //   * when the damaged object is the current ship of a valid player, it walks
    //     the DamageList and mirrors every entry into that player's own PlayerData
    //     -- equipment through EquipManager::FindByID + PlayerData::ModifyEquipment
    //     / PlayerData::RemoveEquipment, collision groups through
    //     CArchGroupManager::FindByID + PlayerData::SetCollisionGroupHealth, and the
    //     root subobject through PlayerData::SetRelativeHealth;
    //   * then it tells every player in the system, via
    //     CObserver::DamageObject. For a solar it first builds a reduced
    //     DamageList holding only the entries whose Fate != SubObjFate::NONE, and that reduced
    //     list is the one a player who cannot currently see the object receives.
    void DamageObject(CSrvGameObject* obj, DamageList* damage);

    // The system's collision pass. Defined in StarSystemObjects.cpp.
    void ProcessCollisions();

    // One side of a PhySys collision -> the wrapper and the sub-object it was hit
    // on. Defined in StarSystemObjects.cpp.
    void ResolveCollisionSide(CObject* part, unsigned int partID, CSrvGameObject** outObj,
                                unsigned short* outSubObjID);

    // One system's update for dt seconds. Defined in StarSystem.cpp.
    unsigned int Update(float dt);
    // Update's step loop, after the Tick passes: (a) the deferred deletes, (b) the dock queue
    // (while not empty), then in multiplayer with players the physics step. Defined in
    // StarSystem.cpp.
    void DeleteDeferredObjects();
    void ProcessDockQueue();
    void StepPhysics(float curStep);

    // The tail of Update, after the per-player view update; not a function of its own in
    // the original. Defined in StarSystem.cpp.
    void SendChangedAffiliations();

    // Update's ship-proximity pass; not a function of its own in the original. Defined in
    // StarSystem.cpp.
    void UpdateNearShips(float step);
};

// SysDB::g_SysMap, the exported system table. VC6 spelled the default allocator with the
// mapped type (allocator<StarSystem>); this is an ordinary std::map with its default
// allocator, so its decorated name differs from the original's on purpose.
namespace SysDB {
    typedef std::map<unsigned int, CStarSystem> SysMapType;
    extern SERVER_API SysMapType g_SysMap;  // retail: SysMap
}

// The CStarSystem for systemID, or nullptr if not found.
CStarSystem* SysDB_LookupSystem(unsigned int systemID);

// Creates a CStarSystem entry for every Universe system.
void SysDB_Initialize();

// Shuts down every loaded system and empties g_SysMap.
void SysDB_Shutdown();

// "Allow Players to Harm Other Players", initial value 1. Set once at server startup from
// the server configuration (FLServer.exe's Server Configuration dialog checkbox). Read
// only by Explode, MunitionCollision and CollisionDamage, which drop player-on-player
// damage while it is 0. Defined in src/Game/Server/IServerImpl.cpp.
extern unsigned char g_AllowPvp;

// The one-entry cache of the object lookup by id (Server_LookupGameObject,
// SrvGameObject.h), defined in src/Game/Server/Space/ObjectLookup.cpp. Readers and
// writers: Server_FindObject, Server_LookupCacheForget, Server_TakeInTransit /
// Server_DestroyInTransit and Server_CleanupPhysics, all in ObjectLookup.cpp.
//   g_LookupCacheObject   watcher on the last object found (its CWatchable).
//   g_LookupCacheSystem   the CStarSystem that object was found in; zeroed by
//                         Server_CleanupPhysics at server shutdown.
//   g_LookupCacheHits / g_LookupCacheMisses   hit and miss counters, never read by
//                         anything else.
struct BaseWatcher;
extern BaseWatcher g_LookupCacheObject;
extern CStarSystem* g_LookupCacheSystem;
extern unsigned int g_LookupCacheHits;
extern unsigned int g_LookupCacheMisses;

// Forgets the cached object when it is the one with this id (the cached wrapper's CSimple
// id is read with no null test on the narrowing): g_LookupCacheObject is released and
// g_LookupCacheSystem = 0. Callers: CStarSystem::RemoveSolar and CStarSystem::RemoveShip.
// The name is the port's.
void Server_LookupCacheForget(unsigned int const& objID);

