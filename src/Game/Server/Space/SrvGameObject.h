// Server.dll's read/write object wrappers: CSrvGameObject, CSrvEqObj, CSrvShip, CSrvSolar,
// CSrvLoot and the projectiles. The event records they raise are in
// Server/GameObjectEvents.h.
//
// These are not the simulated objects (those are Common.dll's CObject family); each wrapper
// implements IObjRW over one of them, and the pub::SpaceObj exports resolve an id to one and
// dispatch through its virtual functions. IObjInspectImpl already implements IObjInspect by
// delegating to the CObject it holds, which is why the wrappers stay thin.
//
// Retail: Server.dll, classes GameObject, EqObj, Ship, Solar and Loot.

#pragma once

#include <cstddef>
#include <list>
#include <vector>

#include "Common/IObjInspectImpl.h"
#include "Common/Object.h"
#include "Common/Archetype.h"
#include "Common/DamageList.h"
#include "Server/Exports.h"
#include "Server/SpaceObjInfo.h"
#include "Server/GameObjectEvents.h"

class CStarSystem;   // StarSystem.h
class CSrvGameObject;
struct PlayerData;  // PlayerData.h (CSrvEqObj::PlayerOfShip)
class CServerEquip;  // Server.dll's per-equipment listener; defined below CSrvEqObj
class CEShield;     // EShield.h
struct CLoot;       // Loot.h
struct CSolar;      // Solar.h
struct CMine;       // Projectile.h
struct CGuided;     // Projectile.h
struct CBeam;       // Projectile.h
struct CCounterMeasure;  // Projectile.h
// CServerFuse is held by value in CSrvEqObj's fuse list, so its full definition is needed
// here.
#include "../ServerFuse.h"

// The EquipTraverser type masks Server.dll walks with: CAttachedEquip's family (the guns,
// dropper, shield, shield generator, thruster, cargo pod and cloak), the same without the
// shield, and every external type.
enum ServerEquipMask
{
    EQUIP_MASK_ATTACHED_NO_SHIELD = EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN |
                                 EQUIP_TYPE_SHIELD_GEN | EQUIP_TYPE_THRUSTER | EQUIP_TYPE_CARGO_POD |
                                 EQUIP_TYPE_CLOAK,
    EQUIP_MASK_ATTACHED = EQUIP_MASK_ATTACHED_NO_SHIELD | EQUIP_TYPE_SHIELD,
    EQUIP_MASK_EXTERNAL = EQUIP_MASK_ATTACHED | EQUIP_TYPE_LIGHT | EQUIP_TYPE_ATTACHED_FX,
};
static_assert(EQUIP_MASK_ATTACHED_NO_SHIELD == 0x1ee0 && EQUIP_MASK_ATTACHED == 0x1fe0 &&
                  EQUIP_MASK_EXTERNAL == 0x1fe3, "the retail traverser masks");

// ---------------------------------------------------------------------------
// CSrvGameObject -- the base wrapper.
// ---------------------------------------------------------------------------
class CSrvGameObject : public IObjInspectImpl  // retail: GameObject
{
public:
    CSrvGameObject();
    virtual ~CSrvGameObject();

    // -- CSrvGameObject's own virtual functions ---------------------------------

    // The type bits of the guarded CSimple.
    virtual unsigned int GetTypeBits() const;

    // Zeroes the hull, tells the star system (CStarSystem::OnObjectDestroyed) and calls
    // DestroyNotify(); always returns true. Only kind reaches the system, which tests it
    // against DESTROY_FUSE. The base ignores objID; subclasses report it as the killer's id.
    virtual bool Destroy(int kind, unsigned int objID);

    // Sets m_Destroyed, then disconnects the CSimple from m_OwnerSystem unless it is a
    // player's object in single player. CSrvEqObj first drains its dock queue, then runs
    // this body.
    virtual void DestroyNotify();

    // The m_Destroyed latch; CStarSystem::RemovePlayer skips objects that have it set.
    virtual bool IsDestroyed() const;

    // Allocates the subclass's CObject into m_Object, creates its engine instance, opens it
    // on arch and calls Advise(true). The order differs per subclass (CSrvShip advises
    // before Open, CSrvSolar opens first, CSrvLoot opens first and creates the instance
    // last) and so does the result (CSrvShip and CSrvSolar: m_Object != nullptr; CSrvLoot
    // and CSrvCounterMeasure: GetIndex() != -1).
    virtual bool Create(Archetype::CRootArchetype* arch) = 0;

    // CObject::Find(id, class) instead of Alloc, then the same Advise(true).
    virtual bool Find(unsigned int const& id) = 0;

    // Called every physics tick by the star system. The base returns !IsDestroyed().
    virtual bool Update(float dt);

    // Sets m_OwnerSystem; when parms is given, CObject::RemakePhysical(*parms, 0.0f);
    // outside single player an owned object starts remote-controlled physics
    // (PhySys::RCBegin); then CSimple::Connect(sys) unless it is a player's object in
    // single player.
    virtual void EnterSystem(CStarSystem* sys, PhySys::CreateParms const* parms);

    // The inverse of EnterSystem: the system is told first (OnObjectLeftSystem on every
    // object), RCEnd, then outParms (when given) is filled from the live physics body, the
    // body is unmade, CSimple::Disconnect, m_OwnerSystem = nullptr.
    virtual void LeaveSystem(PhySys::CreateParms* outParms);

    // Called by the star system on every object of the system when objID leaves it. A
    // CEqObj forwards an EVENT_OBJECT_LEFT_SYSTEM notification to its IBehaviorManager.
    virtual void OnObjectLeftSystem(unsigned int objID);

    // Hull part: DamageHull(hit.Damage) when hit.SubObjID is SUBOBJ_ID_ROOT or
    // SUBOBJ_ID_NONE.
    virtual void DamageSubObj(SubObjDamage const& hit, DamageList& damage);

    // Hull part: DamageHull with the munition's HullDamage for a hit on the root or on no
    // sub-object.
    virtual void MunitionHit(MunitionImpact const& hit, DamageList& damage);

    // Hull damage from an explosion, in three distance bands of the blast radius.
    virtual void ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage);

    // Applies a finished DamageList: root entries through ApplyRootDamage, the system
    // broadcast (CStarSystem::DamageObject), and Destroy(DESTROY_FUSE, InflictorID) when
    // the list says destroyed.
    virtual void ApplyDamageList(DamageList& damage);

    virtual bool IsInDamageCallback() const;

    // Sets the m_InDamageCallback latch; clearing it flushes whatever m_PendingDamage
    // collected meanwhile through ApplyDamageList.
    virtual void SetInDamageCallback(bool in);

    // Adds or replaces one invincibility command (keyed by Type) in m_Invincibilities and
    // recomputes m_Invincible, m_InvincibleFlag and m_MaxHPLoss.
    virtual void SetInvincible(Invincibility const& cmd);

    virtual unsigned char GetInvincibleFlag() const;
    virtual unsigned char IsInvincible() const;
    virtual float GetMaxHPLoss() const;

    // Object-vs-object collision: relative speed -> Collision::CalcCollisionDamage, handed
    // to the system (CStarSystem::CollisionDamage), which damages the other object.
    virtual void OnCollision(CollisionEvent const& hit);

    // The per-frame observer update calls it with 2.0f on a stack DamageList and then tests
    // the list for emptiness. statusCeiling is a health ceiling: a sub-object is listed,
    // with its hit points, when its relative health is below it, so 2.0f lists every one.
    // CSrvEqObj overrides it for the equipment.
    virtual void GetDamageList(DamageList& out, float statusCeiling) const;

    // Queues a root entry of GetMaxHitPts() * relative in m_PendingDamage (destroyed when
    // <= 0) and, unless already inside a damage callback, applies it at once.
    virtual void SetRelativeHealth(float relative);

    // Adds the new root hit points to damage, honouring the invincibility floor; true when
    // the hull reaches 0. CSrvEqObj applies the difficulty scale and armor first.
    virtual bool DamageHull(float amount, DamageList& damage);

    virtual void ApplyRootDamage(DamageEntry const& entry);

    // The invincibility gate: causes >= 0x10 are never blocked; otherwise a player
    // inflictor is checked against m_InvincibleFlag, everything else against m_Invincible.
    virtual bool IsDamageBlocked(DamageList const& damage) const;

    // The CObject this wrapper reads and writes, with the original's guard: null unless
    // m_Object is a CSimple. Non-virtual on purpose -- the original inlines the guard
    // everywhere.
    CObject* Cobj() const;
    CSimple* Csimple() const;
    // Cobj() narrowed to the equipment-carrying CEqObj; null when it is not one.
    CEqObj* Ceqobj() const;

    // -----------------------------------------------------------------
    // The "marked by" player list: pub::Player::MarkObj adds and removes player ids through
    // MarkForPlayer, and IsMarkedBy answers "has that player marked this object?". The
    // answer is a wire field of CREATELOOT, CREATESHIP and CREATESOLAR.
protected:
    std::list<unsigned int> m_MarkedByPlayers;

public:
    // The original tests markType against the literals 1 (add when absent) and 0
    // (erase when present); any other value does nothing -- keep the int, not a bool.
    void MarkForPlayer(unsigned int playerID, int markType);

    bool IsMarkedBy(unsigned int playerID) const;

    CStarSystem* GetOwnerSystem() const { return m_OwnerSystem; }

protected:
    // CSrvGameObject's own data members.

    // Zeroed by the constructor. Only writer: CSrvEqObj::ApplyDamageList stores the time
    // while the hull's relative health is above 0; read by CSrvEqObj::Update and
    // CStarSystem.
    double m_LastDamageTime;

    // The active invincibility commands, one per Type, maintained only by SetInvincible.
    std::list<Invincibility> m_Invincibilities;

    // m_Invincible, m_InvincibleFlag and m_MaxHPLoss are the reduction of
    // m_Invincibilities that SetInvincible recomputes: "any command blocks non-player
    // damage", "any command blocks player damage", and the minimum over the commands of
    // the fraction of max hit points the object may still lose (the floor is 1 - that
    // fraction, see DamageHull). The constructor zeroes the first two and sets
    // m_MaxHPLoss to 1.0f.
    unsigned char m_Invincible;
    unsigned char m_InvincibleFlag;
    float m_MaxHPLoss;

    // Written only by DestroyNotify() and read only by IsDestroyed(); a one-way latch.
    unsigned char m_Destroyed;

    // Read by IsInDamageCallback, written by SetInDamageCallback.
    unsigned char m_InDamageCallback;

    // The constructor sets its Cause to PENDING; SetRelativeHealth queues into it and
    // SetInDamageCallback drains it.
    DamageList m_PendingDamage;

    // The star system this object lives in. DestroyNotify() and LeaveSystem() hand it to
    // CSimple::Disconnect as its IObjDB.
    CStarSystem* m_OwnerSystem;

public:
    // -- IObjAffect: CSrvGameObject's own entries are error stubs (-3 / -8 / 0, see
    //    SrvGameObject.cpp). CSrvShip and CSrvEqObj override most of them (CSrvEqObj's
    //    six below, CSrvShip's in its own class). ---------------------------------------
    int SetThrottle(float throttle) override;
    int SetAxisThrottle(Vector const& axisThrottle) override;
    int SetNudgeVec(Vector const& nudgeVec) override;
    int SetStrafeDir(StrafeDir dir) override;
    int SetFormationLeader(IObjRW* leader) override;
    int SetFormationOffset(Vector const& offset) override;
    int AddFormationFollower(IObjRW* follower) override;
    int RemoveFormationFollower(IObjRW* follower) override;
    int GetFormationFollowerCount() override;
    int SetFollowLeader(IObjRW* leader) override;
    int SetFollowOffset(Vector const& offset) override;
    int AddFollowFollower(IObjRW* follower) override;
    int RemoveFollowFollower(IObjRW* follower) override;
    int FireWeapons(unsigned short const* equipIDs, unsigned count, Vector const* targetPos,
                int sourceClient) override;
    int JettisonCargo(unsigned short equipID, int count, int sourceClient) override;
    int TractorAll(unsigned short const* equipID, std::vector<IObjRW*> const& targets,
                int sourceClient) override;
    int TractorSingle(unsigned short const* equipID, IObjRW* target, int sourceClient) override;
    int SetGunTarget(unsigned short const* equipID, IObjRW* target, unsigned short subTarget,
                int sourceClient) override;
    int SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient) override;
    int ToggleItem(unsigned short const* equipID, bool activate, int sourceClient) override;
    int ToggleCruise(bool engage, bool instant, int sourceClient) override;
    int ToggleThrusters(bool activate, int sourceClient) override;
    int UseItem(unsigned short equipID, unsigned count, int sourceClient) override;
    int RequestEvent(int requestType, unsigned const* targetID, unsigned const* secondID,
                int flag, CRequestCB* callback) override;
    int RequestCancel(int requestType, unsigned const* targetID, int arg3) override;
    int GoTradelane(IObjInspect const* entranceRing, IObjInspect const* exitRing,
                     bool fastExit, float speed) override;
    int StopTradelane() override;
    int PlayShipVoice(int argA, int argB) override;
    int LaunchComplete(unsigned baseObjID) override;
    int JumpInComplete(unsigned systemID) override;

protected:
    // CSrvShip's create and find sequences. CSrvSolar::Create and CSrvLoot::Create order
    // the same calls differently (see Create() above), so they spell their own sequence
    // out.
    bool CreateOfClass(CObject::Class objectClass, Archetype::CRootArchetype* arch);
    bool FindOfClass(CObject::Class objectClass, unsigned int const& id);

    // The flush SetInDamageCallback and SetRelativeHealth share. Defined in
    // SrvGameObject.cpp.
    void FlushPendingDamage(DamageList& pending);
};

// ---------------------------------------------------------------------------
// CSrvEqObj -- the base of the equipment-carrying wrappers, CSrvShip and CSrvSolar.
// ---------------------------------------------------------------------------
class CSrvEqObj : public CSrvGameObject  // retail: EqObj
{
public:
    CSrvEqObj();
    virtual ~CSrvEqObj();

    // The equipment-aware override, shared by CSrvShip and CSrvSolar.
    virtual void GetDamageList(DamageList& out, float statusCeiling) const;

    // The base gate, the weapons-offline repair pass, the dock-bay tick
    // (ProcessDockQueue), every CServerEquip's Update, the cargo-decay timer
    // (m_CargoDecayTimer, DecayCargo every 1.0 s), Burn on every lit fuse; true while alive.
    bool Update(float dt) override;

    // -- IObjInspect and CSrvGameObject functions CSrvEqObj overrides ------------
    // IsDeathFuseBurning().
    bool IsDying() const override;

    // -- IObjAffect overrides; CSrvShip and CSrvSolar keep these six. ------------
    // Fires count equips by id.
    int FireWeapons(unsigned short const* equipIDs, unsigned count, Vector const* targetPos,
                int sourceClient) override;
    // Tractors every object of targets.
    int TractorAll(unsigned short const* equipID, std::vector<IObjRW*> const& targets,
                int sourceClient) override;
    // Tractors one object.
    int TractorSingle(unsigned short const* equipID, IObjRW* target, int sourceClient) override;
    // CEGun::SetTarget on one gun.
    int SetGunTarget(unsigned short const* equipID, IObjRW* target, unsigned short subTarget,
                int sourceClient) override;
    // (De)activates one equip.
    int ToggleItem(unsigned short const* equipID, bool activate, int sourceClient) override;
    // Uses count of a repair kit or shield battery cargo stack.
    int UseItem(unsigned short equipID, unsigned count, int sourceClient) override;
    // UseItem's repair-kit branch; mends the hull and returns how many kits that took.
    // equipID is not read.
    int UseRepairKits(unsigned short equipID, Archetype::CRepairKitArchetype const* kit, int count);
    // UseItem's shield-battery branch; recharges the weakest shield and returns how many
    // batteries that took. equipID is not read.
    int UseShieldBatteries(unsigned short equipID, Archetype::CShieldBatteryArchetype const* battery,
                             int count);
    bool Destroy(int kind, unsigned int objID) override;
    void DestroyNotify() override;
    void DamageSubObj(SubObjDamage const& hit, DamageList& damage) override;
    void MunitionHit(MunitionImpact const& hit, DamageList& damage) override;
    void ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage) override;
    void ApplyDamageList(DamageList& damage) override;
    bool DamageHull(float amount, DamageList& damage) override;

    // -- CSrvEqObj's own virtual functions ------------------------------------
    // CSrvShip overrides LightFuse and CollectDroppableEquip; CSrvSolar overrides
    // ExplosionHitHull and adds ChooseSystemArrivalLocation.

    // RebuildServerEquip, then lights every archetype fuse whose hit-point threshold the
    // hull has reached, then every arch group's FuseIgnitions.
    virtual void CheckFuses();
    // DamageHull(damage) -- with canKill only for damage >= 0, without it only when the
    // hull stays above 0.
    virtual void InflictHullDamage(float damage, bool canKill, DamageList& out);
    // By arch-group name (StringAlloc and the arch group manager's FindByName); false when
    // there is no such group.
    virtual bool InflictGroupDamage(char const* groupName, float damage, bool canKill,
                                      DamageList& out);
    // DestroyGroup(group, fate, out, true).
    virtual bool DestroyGroupByName(char const* groupName, DamageEntry::SubObjFate fate,
                                       DamageList& out);
    // By hardpoint (EquipManager::FindByHardpoint).
    virtual bool InflictEquipDamage(char const* hardpoint, float damage, bool canKill,
                                      DamageList& out);
    // DestroyEquip(equip, fate, out).
    virtual bool DestroyEquipByHardpoint(char const* hardpoint, DamageEntry::SubObjFate fate,
                                            DamageList& out);
    // Every cargo item goes out as loot through BuildLoot and CStarSystem::CreateLoot;
    // hardpoint (may be null) becomes the loot's origin hardpoint.
    virtual bool DumpCargo(char const* hardpoint, DamageList& out);
    // DamageShield(shield, -1.0f, out) for every shield; always true.
    virtual bool DrainShields(DamageList& out);
    // ClearServerEquip, then one CServerEquip (CreateServerEquip) per CEquip.
    virtual void RebuildServerEquip();
    // Deletes every CServerEquip and empties m_ServerEquips.
    virtual void ClearServerEquip();
    // Re-ignites the burning copy of fuseID if there is one; otherwise copies the
    // prototype out of ServerFuseDB into m_Fuses, binds this object as owner, raises
    // the controller's DEATH_FUSE_LIT event the first time a death fuse is lit, applies the lifetime
    // override and ignites it. Broadcasts through the star system when the ignition took.
    // Returns whether a fuse was found.
    virtual bool LightFuse(unsigned int sourceID, IDString const& fuseID,
                            unsigned short subObjID, float atT, float lifetime);
    // UnBurn on the burning copy of fuseID, broadcast through the star system when it
    // took. Returns whether it was found.
    virtual bool UnlightFuse(IDString const& fuseID, unsigned short subObjID, float atT);
    // Any death fuse not yet spent.
    virtual bool IsDeathFuseBurning();
    // The archetype's ExplosionArch, as an EXPLOSION-cause ExplosionDamageEvent through
    // CStarSystem::Explode.
    virtual void Explode();
    // Appends the EquipDesc of every intact, lootable, non-cargo-pod equip.
    virtual void CollectDroppableEquip(std::vector<EquipDesc>& out);
    // At most six BuildLoot records' worth of descs, created as loot through
    // CStarSystem::CreateLoot.
    virtual void DropLoot(std::vector<EquipDesc> const& descs);
    // The four explosion passes ExplosionHit runs -- shield first (ExplosionHitShield;
    // true == absorbed, the rest is skipped), then equipment, arch groups and power.
    // ExplosionHitHull is the hull pass (CEqObj::GetExplosionDmgBoundingSphere, then
    // DamageHull); ExplosionHitSubobjs walks the attached equipment
    // (EQUIP_MASK_ATTACHED_NO_SHIELD, DamageEquip) and then every arch group (DamageGroup).
    virtual void ExplosionHitHull(ExplosionDamageEvent const& blast, DamageList& out);
    virtual void ExplosionHitSubobjs(ExplosionDamageEvent const& blast, DamageList& out);
    virtual bool ExplosionHitShield(ExplosionDamageEvent const& blast, DamageList& out);
    virtual void ExplosionHitPower(ExplosionDamageEvent const& blast, DamageList& out);
    // A munition hitting the shield bubble.
    virtual void MunitionHitShield(CEShield* shield, Archetype::CMunitionArchetype const* munition,
                                     DamageList& out);
    // Damages one equip (not a shield). Returns true only when the equip was destroyed
    // (and DestroyEquip ran); CSrvShip::ApplyDamageRatio tests it.
    virtual bool DamageEquip(CEquip* equip, float damage, DamageList& out);
    // Damages the shield; damage < 0 drains it. Returns true when the new hit points cross
    // the shield's m_OfflineThreshold in either direction.
    virtual bool DamageShield(CEShield* shield, float damage, DamageList& out);
    // Damages one arch group. Returns true only when the group was destroyed;
    // CSrvShip::ApplyDamageRatio tests it.
    virtual bool DamageGroup(ArchGroup* group, float damage, DamageList& out);
    // Energy (power) damage; true when the new power entry is <= 0.
    virtual bool DamagePower(float damage, DamageList& out);
    virtual void DestroyGroup(ArchGroup* group, DamageEntry::SubObjFate fate, DamageList& out,
                               bool withChildren);
    // Destroys one equip; the loot fates spawn it as loot, cargo pods go through
    // DestroyCargo.
    virtual void DestroyEquip(CEquip* equip, DamageEntry::SubObjFate fate, DamageList& out);
    virtual void DestroyCargo(CEquip* equip, DamageEntry::SubObjFate fate, DamageList& out);
    // ArchGroup::LinkedEquipmentType's equipment takes LinkedEquipmentDamage * its max hit
    // points (DamageEquip); linked shields only FDUMP "Implement me!".
    virtual void DamageLinkedEquipment(ArchGroup* group, DamageList& out);
    // Everything mounted inside the group dies with it: external equipment through
    // DestroyEquip with fate DESTROYED, child groups through DestroyGroup(DESTROYED,
    // false).
    virtual void DestroyGroupContents(ArchGroup* group, DamageList& out);
    // ApplyDamageList's per-entry dispatch: root, equip, power, arch group. The list is
    // the first parameter.
    virtual void ApplyRootEntry(DamageList const& damage, DamageEntry const& entry);
    virtual void ApplyEquipEntry(DamageList const& damage, DamageEntry const& entry);
    virtual void ApplyPowerEntry(DamageList const& damage, DamageEntry const& entry);
    // Group entries are written: the fate is cleared while a death fuse burns and the
    // cause is < 0x10.
    virtual void ApplyGroupEntry(DamageList const& damage, DamageEntry& entry);
    // Appends the loot record(s) one EquipDesc turns into; returns how many.
    virtual int BuildLoot(EquipDesc const& desc, std::vector<FLootRecord>& out);
    // One attached equip -> one loot record (fresh id, position/orientation from the
    // engine instance, explosive impulse and a random spin); returns true.
    virtual bool BuildEquipLoot(CAttachedEquip const* equip, FLootRecord& out);
    // Cargo decay: every cargo stack with a count loses GetDecayDamagePerSecond * elapsed,
    // gated on the object not being a solar, EquipManager::m_DecayingCargoCount > 0 and
    // the owning player having no open trade. Update() calls it with m_CargoDecayTimer.
    virtual void DecayCargo(float elapsed);

    // One CServerEquip for the equip with this id, by type; other types get none.
    void CreateServerEquip(unsigned short equipID);
    // The dock-bay tick over m_DockQueue, run by Update().
    void ProcessDockQueue(float dt);
    // True when an m_DockQueue node carries this ship id. Only caller:
    // IServerImpl::SPRequestInvincibility.
    bool IsShipQueued(unsigned int shipID) const;
    // Ceqobj() -- the null it can yield is dereferenced -- then the CEqObj's activate.
    // Only caller: CStarSystem::ActivateObject.
    ObjActivateResult Activate(bool on, unsigned int dockIndex);
    // Appends {port, shipID} to m_DockQueue and registers this object with its system
    // (CStarSystem::AddDockingSolar). Only caller: pub::SpaceObj::Dock.
    void QueueDockRequest(int port, unsigned int shipID);
    // Erases the first m_DockQueue node carrying shipID whose port matches (any port when
    // port < 0), then CStarSystem::RemoveDockingSolar; false when no node matched. Only
    // caller: pub::SpaceObj::Dock.
    bool DequeueDockRequest(int port, unsigned int shipID);

private:
    // -- CSrvEqObj's own members -----------------------------------------------
    // Ships queued on this object's docking points. Drained through the star system by
    // DestroyNotify and cleared first thing in the destructor.
    struct DockRequest
    {
        int Port;
        unsigned int ShipID;
    };
    std::list<DockRequest> m_DockQueue;
    // Update() adds dt and, past 1.0f, hands it to DecayCargo and zeroes it. The
    // constructor zeroes it.
    float m_CargoDecayTimer;
    // One CServerEquip per CEquip (RebuildServerEquip / ClearServerEquip).
    std::list<CServerEquip*> m_ServerEquips;
    // The fuses lit on this object (LightFuse).
    std::list<CServerFuse> m_Fuses;
    // Set by LightFuse the first time a fuse with CServerFuse::m_HasDestroyRoot is lit;
    // gates the controller's DEATH_FUSE_LIT event.
    unsigned char m_DeathFuseLit;

public:
    // Only caller CSrvEqObj::Destroy: the CSimple's OwnerPlayer. Defined in SrvEqObj.cpp.
    unsigned int OwnerPlayer() const;

    // The slot of the connected player whose CURRENT ship this is, else null. Retail inlines
    // the test at every difficulty-scale site. Defined in SrvEqObj.cpp.
    PlayerData* PlayerOfShip() const;

    // The CSolar narrowing retail inlines at the loot-visit sites; null for everything that
    // is not a solar. Defined in SrvEqObj.cpp.
    CSolar* AsSolar() const;

    // The light / unlight pass ApplyRootEntry and ApplyGroupEntry both inline in retail.
    // Defined in SrvEqObjDamage.cpp.
    template <typename FReadHitPtsType>
    void SweepFuses(std::vector<Archetype::GroupFuse> const& list, FReadHitPtsType readHitPts,
                     float after, unsigned short subObjID, unsigned int inflictorID);
};

// ---------------------------------------------------------------------------
// CServerEquip -- Server.dll's per-equipment listener. One per CEquip of a CSrvEqObj, made
// by CSrvEqObj::CreateServerEquip and held in its m_ServerEquips. The constructor stores
// the equip and the owning CSrvEqObj and registers itself as the equip's server listener
// (CEquip::ConnectServerEquip). Subclasses: CSrvTractor, CSrvRepairDroid, CSrvThruster,
// CSrvMineDropper, CSrvCounterMeasureDropper and CSrvGun.
// ---------------------------------------------------------------------------
class CServerEquip : public INotify  // retail: ServerEquip
{
public:
    // Stores the equip and the owner, then inEquip->ConnectServerEquip(this) -- no null
    // test on the equip.
    CServerEquip(CEquip* inEquip, CSrvEqObj* inOwner);
    // CEquip::NotifyDisconnecting(this) while an equip is held.
    virtual ~CServerEquip();

    // Event 0xa (the equip is being destroyed):
    // NotifyDisconnecting(this) and forget the equip.
    void Notify(Event code, void* param) override;
    // m_Equip != nullptr; dt is not read.
    virtual bool Update(float dt);

    CEquip* GetEquip() const { return m_Equip; }
    CSrvEqObj* GetOwner() const { return m_Owner; }

protected:
    CEquip* m_Equip;

private:
    CSrvEqObj* m_Owner;
};

class CSrvThruster : public CServerEquip  // retail: SrvThruster
{
public:
    CSrvThruster(CEquip* inEquip, CSrvEqObj* inOwner);
    void Notify(Event code, void* param) override;
};

class CSrvTractor : public CServerEquip  // retail: SrvTractor
{
public:
    CSrvTractor(CEquip* inEquip, CSrvEqObj* inOwner);
    void Notify(Event code, void* param) override;
};

class CSrvRepairDroid : public CServerEquip  // retail: SrvRepairDroid
{
public:
    CSrvRepairDroid(CEquip* inEquip, CSrvEqObj* inOwner);
    bool Update(float dt) override;

    // The most damaged attached, non-shield equip or arch group of the droid's owner
    // (strictly below 1.0 relative health); SUBOBJ_ID_NONE when everything is whole.
    unsigned short PickTarget() const;

private:
    float m_RepairTimer;            // the factory stores 0
    unsigned short m_TargetID;       // SUBOBJ_ID_NONE from the factory
};

// The base of the three launcher wrappers: a fire count, the last damage time and three
// fire functions.
class CSrvLauncher : public CServerEquip  // retail: SrvLauncher
{
public:
    CSrvLauncher(CEquip* inEquip, CSrvEqObj* inOwner);

    // CELauncher::Fire(target) must answer FIRE_OK, then the shot is paid for
    // (ConsumeFireResources), counted and launched.
    virtual bool Fire(Vector const& target) = 0;
    // Fires straight along the barrels -- Fire at GetAvgBarrelPosWS + GetAvgBarrelDirWS *
    // (1e10 / |dir|). The mine and countermeasure droppers do not read the argument; the
    // gun also announces the shot to the system.
    virtual bool FireForward(int sourceClient);
    // The shot without CELauncher::Fire -- UseAmmo and, when it succeeds, the launch.
    virtual bool FireUnchecked(Vector const& target) = 0;

    // The vector is not read. Refuses a destroyed equip or owner; bumps m_FireCount;
    // outside single player needs CELauncher::AmmoNeedsMet and calls ConsumeFireResources;
    // and when the owner is a player's current ship and the projectile needs ammo, removes
    // one round from that player's cargo (PlayerData::RemoveCargo).
    bool UseAmmo(Vector const& target);


protected:
    int m_FireCount;               // the factory stores 0

public:
    // The time of the last damage, written by CSrvEqObj::ApplyEquipEntry and read by
    // CSrvEqObj::Update's weapons-offline repair. The original's factory never writes it;
    // here it starts at zero.
    double LastDamageTime;
};

class CSrvMineDropper : public CSrvLauncher  // retail: SrvMineDropper
{
public:
    CSrvMineDropper(CEquip* inEquip, CSrvEqObj* inOwner);
    bool Fire(Vector const& target) override;
    bool FireUnchecked(Vector const& target) override;
    // One CStarSystem::CreateMine per launch record.
    void Launch(Vector const& target);
};

class CSrvCounterMeasureDropper : public CSrvLauncher  // retail: SrvCounterMeasureDropper
{
public:
    CSrvCounterMeasureDropper(CEquip* inEquip, CSrvEqObj* inOwner);
    // Event 0x19 on an AI-owned dropper fires it through
    // the owner's FireWeapons; event 0xa as the base.
    void Notify(Event code, void* param) override;
    bool Fire(Vector const& target) override;
    bool FireUnchecked(Vector const& target) override;
    // One CStarSystem::CreateCounterMeasure per record.
    void Launch(Vector const& target);
};

class CSrvGun : public CSrvLauncher  // retail: SrvGun
{
public:
    CSrvGun(CEquip* inEquip, CSrvEqObj* inOwner);
    bool Fire(Vector const& target) override;
    bool FireForward(int sourceClient) override;
    bool FireUnchecked(Vector const& target) override;
    // One CStarSystem::CreateBullet per launch record. Fire calls it for an unguided
    // munition outside single player.
    virtual void LaunchBullets(Vector const& target);
    // One CStarSystem::CreateGuided per record (with the lock target); Fire and
    // FireUnchecked call it when the munition's Seeker is non-zero.
    virtual void LaunchGuided(Vector const& target);
};

// The launch records the dropper and gun wrappers hand to the star system for mines,
// countermeasures and guided missiles.
struct ServerLaunchRecord
{
    unsigned int OwnerPlayer;                // the owner's owning player
    unsigned int OwnerID;                    // the owner's id
    unsigned short EquipID;
    Archetype::CEquipmentArchetype const* Arch;        // Mine / CounterMeasure / Munition
    Vector Position;
    Matrix Orientation;
    Vector Velocity;
    unsigned int TargetID;                   // guided only: the lock target's id, or 0
    unsigned short TargetSubID;              // guided only
};

// CSrvGun::LaunchBullets' record, for CStarSystem::CreateBullet.
struct ServerBulletRecord
{
    unsigned int OwnerID;
    Archetype::CMunitionArchetype const* Arch;
    unsigned short EquipID;
    Vector Position;
    Matrix Orientation;
    Vector Velocity;
};

// ---------------------------------------------------------------------------
// CSrvShip -- the wrapper of a ship.
// ---------------------------------------------------------------------------
class CSrvShip : public CSrvEqObj  // retail: Ship
{
public:
    CSrvShip();
    virtual ~CSrvShip();

    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(unsigned int const& id) override;

    bool Update(float dt) override;

    // CSrvShip's override of IObjInspect::GetData: hands out m_EquipStateData and
    // returns 0. The base IObjInspectImpl::GetData returns null and -3.
    int GetData(void const*& outData) const override;

    // -- CSrvGameObject and CSrvEqObj functions CSrvShip overrides --------------
    // CSrvGameObject::EnterSystem, then DockedObjID = 0.
    void EnterSystem(CStarSystem* sys, PhySys::CreateParms const* parms) override;
    // A CRUISE_DISRUPTER list on a ship nobody owns first drops out of cruise
    // (ToggleCruise(false, true, 0)), then CSrvEqObj::ApplyDamageList.
    void ApplyDamageList(DamageList& damage) override;
    // CSrvEqObj::LightFuse; a lit g_DeathCommFuse is then told to the behaviors of this
    // ship's formation followers and follow followers.
    bool LightFuse(unsigned int sourceID, IDString const& fuseID,
                    unsigned short subObjID, float atT, float lifetime) override;
    // CSrvEqObj::CollectDroppableEquip, then every EquipDesc still in the jettison queue.
    void CollectDroppableEquip(std::vector<EquipDesc>& out) override;

    // -- IObjAffect overrides. FireWeapons, TractorAll, TractorSingle, SetGunTarget,
    //    ToggleItem and UseItem are CSrvEqObj's and PlayShipVoice is CSrvGameObject's;
    //    everything else is here. ---------------------------------------------------
    int SetThrottle(float throttle) override;
    int SetAxisThrottle(Vector const& axisThrottle) override;
    int SetNudgeVec(Vector const& nudgeVec) override;
    int SetStrafeDir(StrafeDir dir) override;
    int SetFormationLeader(IObjRW* leader) override;
    int SetFormationOffset(Vector const& offset) override;
    int AddFormationFollower(IObjRW* follower) override;
    int RemoveFormationFollower(IObjRW* follower) override;
    int GetFormationFollowerCount() override;
    int SetFollowLeader(IObjRW* leader) override;
    int SetFollowOffset(Vector const& offset) override;
    int AddFollowFollower(IObjRW* follower) override;
    int RemoveFollowFollower(IObjRW* follower) override;
    int JettisonCargo(unsigned short equipID, int count, int sourceClient) override;
    int SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient) override;
    int ToggleCruise(bool engage, bool instant, int sourceClient) override;
    int ToggleThrusters(bool activate, int sourceClient) override;
    int RequestEvent(int requestType, unsigned const* targetID, unsigned const* secondID,
                int flag, CRequestCB* callback) override;
    int RequestCancel(int requestType, unsigned const* targetID, int arg3) override;
    int GoTradelane(IObjInspect const* entranceRing, IObjInspect const* exitRing,
                     bool fastExit, float speed) override;
    int StopTradelane() override;
    int LaunchComplete(unsigned baseObjID) override;
    int JumpInComplete(unsigned systemID) override;

    // The answer to a request RequestEvent raised. Callers: pub::SpaceObj's three response
    // exports, which pass requestType 0, 1 and 2 -- the same kinds RequestEvent raises
    // controller events 0x12 / 0x19 / 0x14 for. With an m_PendingRequest callback its
    // OnResult gets the three arguments and a false answer clears the request; without one
    // the owner's client is told through IClient::SendServerRequestReturned and
    // m_DockInUse is re-armed for (0, 3).
    void RequestReturned(int requestType, int response, int extra);

    // An object that belongs to a player must take its ids from that player's own
    // PlayerData::EquipIDGenerator instead; for one this FDUMPs and returns
    // SUBOBJ_ID_NONE. Only unowned objects mint them here. CStarSystem::AddCargo is the
    // single caller.
    unsigned short AllocateEquipID();

    // The record SetEquipState reads: the EquipIDMaker state and a data pointer. Its only
    // builder is the star system's ship creation, which fills it from its create request
    // just before the call.
    struct EquipState
    {
        SubObjectID::EquipIDMaker EquipIDs;
        void const* Data;                     // -> m_EquipStateData
    };

    // A direct call of CSrvEqObj::CheckFuses (CSrvShip does not override it), then the two
    // fields of state. Only caller: the star system's ship creation, right after
    // EnterSystem.
    void SetEquipState(EquipState const& state);

    // The one-shot invincibility grant behind the m_LaunchInvincible latch (see that
    // member). Callers: the server after a player ship is built and the star system after
    // the CShip launches.
    void ApplyLaunchInvincibility();

    // The zone-damage tick Update runs last on the live path.
    void TickZoneDamage(float dt);

    // Spreads a damage ratio over hull, equipment and arch groups; true when any of them
    // reported destruction. Only caller: TickZoneDamage.
    bool ApplyDamageRatio(float ratio, DamageList& damage);

    // The jettison tick Update runs first on the live path. Owns m_Jettison,
    // m_JettisonTimer and m_PendingBayCloses.
    void TickJettison(float dt);

    // Where a jettisoned item leaves the ship: the bay hardpoints' transform and the
    // direction from bay surface to bay exterior, or the ship's own transform and its -Y
    // axis without them; the direction is scaled to a randomised
    // JETTISONED_CARGO_VELOCITY and the ship's velocity is added. Only caller:
    // TickJettison.
    void ComputeJettisonLaunch(Vector* outPos, Matrix* outOrient, Vector* outVel);

    void SetDockExitTimer(float value) { m_DockExitTimer = value; }
    unsigned char GetDockInUse() const { return m_DockInUse; }

    // -----------------------------------------------------------------
    // CSrvShip's own state:
    //
    //  * Update takes the live path while DockedObjID is 0: CObject::Update
    //    (CObject::NO_SCANNER for an unowned ship, CObject::UPDATE_DUMB for a player's
    //    outside single player), then the jettison tick and the damage tick. While
    //    DockedObjID is set the ship is leaving through the object it docked with instead:
    //    in single player it waits until the CShip has jumped out, then queues the dock
    //    exit (ShipQueueDockExited) and clears DockedObjID; in multiplayer it waits while
    //    the CShip is a player's, counts m_DockExitTimer down by dt and, when it reaches 0,
    //    re-enables collisions, queues the dock exit and clears both.
    //  * CStarSystem::CompleteDock arms it with the id of the dock object (station, jump
    //    gate, jump hole) the ship docked with and stores the delay: 0 normally, 12 seconds
    //    when the dock object's GetTypeBits() has OBJ_JUMP_GATE or OBJ_JUMP_HOLE.
    //  * RequestReturned owns m_DockInUse and m_PendingRequest: without a pending request
    //    it answers the client directly (FLPACKET_SERVER_REQUEST_RETURNED) and sets
    //    m_DockInUse; with one it calls its OnResult and clears both on a false answer.
    //  * TickJettison owns the jettison queue: m_JettisonTimer counts down by dt and is
    //    re-armed from JETTISON_CLEARANCE_TIME after every ejection; m_PendingBayCloses is
    //    how many bay closes are still owed and is drained one per tick once the queue
    //    empties.
    //  * TickZoneDamage owns m_AccumulatedDamage, which accumulates the zone's damage rate
    //    * dt, and m_AccumulatedDamageTime, which accumulates dt. Once m_AccumulatedDamage
    //    is non-zero and m_AccumulatedDamageTime > 1.0 the accumulated damage is divided by
    //    the total max hit points and, above 1%, applied through ApplyDamageRatio;
    //    m_AccumulatedDamage is then zeroed. As in the original, nothing ever resets
    //    m_AccumulatedDamageTime, so after the first second accumulated damage applies on
    //    every tick that pushes the ratio above 1%.
    //
    // Names for what the original leaves anonymous are the port's own.
    unsigned int DockedObjID;            // the dock object's id; 0 == the live path
private:
    float m_DockExitTimer;                  // seconds; armed to 12.0f or 0.0f
    // RequestReturned sets it to (requestType == 0 && response == 3), i.e.
    // (EventRequestType::StationJumpDock && DockHostResponse::DockInUse), and
    // pub::SpaceObj reads it back. Set while an async dock/event request is in flight or
    // queued.
    unsigned char m_DockInUse;
    IObjAffect::CRequestCB* m_PendingRequest; // RequestEvent stores it; RequestReturned calls its OnResult
    // The jettison queue.
    EquipDescList m_Jettison;
    float m_JettisonTimer;                  // JETTISON_CLEARANCE_TIME countdown
    int m_PendingBayCloses;
    // The constructor leaves it alone; SetEquipState is the only writer, copying the
    // second field of the record whose first seeds m_EquipIDs. Its only reader is
    // GetData, which hands it out as the IObjInspect `void const*` data pointer -- hence
    // the type.
    void const* m_EquipStateData;
    // A one-shot latch. ApplyLaunchInvincibility sets it and calls SetInvincible exactly
    // once per ship with an Invincibility {1, 1, 1, 0.0f}.
    unsigned char m_LaunchInvincible;
    float m_AccumulatedDamage;
    float m_AccumulatedDamageTime;

    // Mints the equipment ids of an unowned ship (AllocateEquipID).
    SubObjectID::EquipIDMaker m_EquipIDs;
};

// ---------------------------------------------------------------------------
// CSrvSolar -- the wrapper of a solar.
// ---------------------------------------------------------------------------
class CSrvSolar : public CSrvEqObj  // retail: Solar
{
public:
    CSrvSolar();
    // Calls CSrvEqObj::DestroyNotify on this, then ~CSrvEqObj.
    virtual ~CSrvSolar();

    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(unsigned int const& id) override;

    // The name is the port's. Wraps a CObject that already exists: m_Object = obj,
    // CObject::AddRef(obj), Advise(true), return m_Object != nullptr. Only caller: the
    // single-player walk of the star system's load.
    bool AttachExisting(CObject* obj);

    // -- CSrvSolar's overrides ---------------------------------------------------
    bool Update(float dt) override;
    bool Destroy(int kind, unsigned int objID) override;
    void DamageSubObj(SubObjDamage const& hit, DamageList& damage) override;
    void MunitionHit(MunitionImpact const& hit, DamageList& damage) override;
    void ExplosionHitHull(ExplosionDamageEvent const& blast, DamageList& out) override;

    // CSrvSolar's own virtual function. Callers: SystemSwitchOutComplete and
    // pub::SpaceObj::JumpIn, both on the arrival solar, both passing the arriving object
    // first -- which this body never reads.
    virtual void ChooseSystemArrivalLocation(CSrvGameObject* arriving, Vector& outPos, Matrix& outOrient);

    CSolar* Csolar() const;
};

// ---------------------------------------------------------------------------
// CSrvLoot -- the wrapper of loot floating in space.
// ---------------------------------------------------------------------------
class CSrvLoot : public CSrvGameObject  // retail: Loot
{
public:
    CSrvLoot();
    virtual ~CSrvLoot();

    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(unsigned int const& id) override;

    // A constant, OBJ_LOOT, instead of the CSimple's type bits.
    unsigned int GetTypeBits() const override;

    // CSrvLoot's own overrides. Bodies in src/Game/Server/Space/SrvLoot.cpp.
    bool Destroy(int kind, unsigned int objID) override;
    bool Update(float dt) override;
    void ApplyDamageList(DamageList& damage) override;

    // Commodity decay, called only by Update. False when the last unit decayed and the
    // loot was destroyed, true otherwise; the caller ignores it.
    bool UpdateDecay(float dt);
    // The archetype's ExplosionArch as an EXPLOSION-cause blast through
    // CStarSystem::Explode; Destroy(DESTROY_FUSE, ...) only.
    void ExplodeOnDestroy();
    // A cargo pod whose contents exceed UnitsPerContainer splits into at most five new
    // loot records, spawned through CStarSystem::CreateLoot (mode 2);
    // Destroy(DESTROY_FUSE, ...) only.
    void SplitStack();

    CLoot* Cloot() const;

    float GetDecayAccum() const { return m_DecayAccum; }

private:
    // The constructor zeroes all three.
    float m_CheckTimer;   // seconds since the last unseen-radius scan (every 3 s)
    float m_UnseenLife;   // counts down; reset to g_LootUnseenLifeTime near a player
    float m_DecayAccum;   // decayed hit points not yet taken off a unit
};

// ---------------------------------------------------------------------------
// CSrvProjectile -- the abstract base of CSrvMine, CSrvMunition (CSrvGuided, CSrvBullet)
// and CSrvCounterMeasure. It adds nothing to CSrvGameObject.
// ---------------------------------------------------------------------------
class CSrvProjectile : public CSrvGameObject  // retail: Projectile
{
};

// ---------------------------------------------------------------------------
// CSrvMine -- a mine in space. A proximity phantom (PhySys::CObjectCB) counts or latches
// intruders, and a seeking mine registers as a physics controller (PhySys::CController)
// to accelerate toward its target. Bodies in src/Game/Server/Space/SrvMine.cpp.
// ---------------------------------------------------------------------------
// retail: Mine
class CSrvMine : public CSrvProjectile, public PhySys::CController, public PhySys::CObjectCB
{
public:
    CSrvMine();
    virtual ~CSrvMine();

    unsigned int GetTypeBits() const override;
    bool Destroy(int kind, unsigned int objID) override;
    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(unsigned int const& id) override;
    bool Update(float dt) override;
    void DamageSubObj(SubObjDamage const& hit, DamageList& damage) override;
    void MunitionHit(MunitionImpact const& hit, DamageList& damage) override;

    // PhySys::CObjectCB: an object entered or left the phantom.
    void Added(CObject* obj) override;
    void Deleted(CObject* obj) override;

    // The proximity phantom and, for a seeking mine, the controller registration. Only
    // caller: the mine spawner, right after EnterSystem. The name is the port's.
    void Arm();

    // CMine narrowing: null unless m_Object is a CMine.
    CMine* Cmine() const;

protected:
    // PhySys::CController callback: accelerate toward the target.
    void do_simulation_controller(IVP_Event_Sim* eventSim,
                                  IVP_U_Vector<IVP_Core>* coreList) override;

private:
    // The port leaves out the unused members noted below.
    void* m_Phantom;                  // PhySys phantom handle (CreatePhantom)
    unsigned int m_IntruderCount;     // objects inside the phantom (Added ++ / Deleted --)
    // The original has a dword here that nothing writes or reads.
    bool m_Seeking;                  // Update sets it while a target is in range
    Vector m_Target;                  // closest intruder position (GetClosestPhantomIntruderPos)
    float m_SeekTimer;                // constructor FLT_MAX; Update adds dt, zeroed past 1.0
    bool m_Triggered;                // Added() latch: a hostile ship touched the phantom
    unsigned int m_TriggerObjID;      // that ship's id
    // The original has a dword here that nothing writes or reads.
};

// ---------------------------------------------------------------------------
// CSrvMunition -- the shared base of CSrvGuided and CSrvBullet. Like CSrvProjectile it
// adds nothing. CSrvGuided::Arm and CSrvBullet::Slot1bc take different arguments, so
// neither is a CSrvMunition virtual.
// ---------------------------------------------------------------------------
class CSrvMunition : public CSrvProjectile  // retail: Munition
{
};

// ---------------------------------------------------------------------------
// CSrvGuided -- a guided missile. Like CSrvMine it has a proximity phantom
// (PhySys::CObjectCB) and a physics controller (PhySys::CController). Bodies in
// src/Game/Server/Space/Guided.cpp.
// ---------------------------------------------------------------------------
// retail: Guided
class CSrvGuided : public CSrvMunition, public PhySys::CController, public PhySys::CObjectCB
{
public:
    CSrvGuided();
    virtual ~CSrvGuided();

    unsigned int GetTypeBits() const override;
    bool Destroy(int kind, unsigned int objID) override;
    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(unsigned int const& id) override;
    bool Update(float dt) override;
    void DamageSubObj(SubObjDamage const& hit, DamageList& damage) override;
    void MunitionHit(MunitionImpact const& hit, DamageList& damage) override;
    void OnCollision(CollisionEvent const& hit) override;

    // Registers the controller and builds the proximity phantom. Only caller: the missile
    // spawner, right after EnterSystem. The name is the port's.
    virtual void Arm();

    int SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient) override;

    // PhySys::CObjectCB: an object entered or left the phantom; Deleted does nothing.
    void Added(CObject* obj) override;
    void Deleted(CObject* obj) override;

    // CGuided narrowing: null unless m_Object is a CGuided.
    CGuided* Cguided() const;

protected:
    // PhySys::CController callback: the motor's thrust.
    void do_simulation_controller(IVP_Event_Sim* eventSim,
                                  IVP_U_Vector<IVP_Core>* coreList) override;

    // Turn toward the target (proportional navigation on the line of sight) and keep the
    // velocity on the nose. Only caller: Update. The name is the port's.
    void Seek(Vector const& targetPos, Vector const& targetVel);

private:
    void* m_Phantom;                  // PhySys phantom handle (CreatePhantom)
    bool m_Triggered;                // Added() latch: something touched the phantom
    unsigned int m_TriggerObjID;      // its root's id (0 for a non-CSimple root)
    unsigned int m_LastSeekStep;      // the system's physics step count at the last Seek
};

// ---------------------------------------------------------------------------
// CSrvBullet -- a gun round (CBeam), with no state of its own. Bodies in
// src/Game/Server/Space/Guided.cpp.
// ---------------------------------------------------------------------------
class CSrvBullet : public CSrvMunition  // retail: Bullet
{
public:
    unsigned int GetTypeBits() const override;
    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(unsigned int const& id) override;
    bool Update(float dt) override;
    void DamageSubObj(SubObjDamage const& hit, DamageList& damage) override;
    void MunitionHit(MunitionImpact const& hit, DamageList& damage) override;
    void ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage) override;
    void OnCollision(CollisionEvent const& hit) override;

    // An empty two-argument function of the original's. Nothing calls it; its name and
    // argument types are not known.
    virtual void Slot1bc(unsigned int arg1, unsigned int arg2);

    // CBeam narrowing: null unless m_Object is a CBeam.
    CBeam* Cbeam() const;
};

// ---------------------------------------------------------------------------
// CSrvCounterMeasure -- a dropped decoy (CCounterMeasure), with no state of its own. Its
// DamageSubObj and MunitionHit both destroy it. Bodies in
// src/Game/Server/Space/SrvCounterMeasure.cpp.
// ---------------------------------------------------------------------------
class CSrvCounterMeasure : public CSrvProjectile  // retail: CounterMeasure
{
public:
    CSrvCounterMeasure();

    unsigned int GetTypeBits() const override;
    bool Destroy(int kind, unsigned int objID) override;
    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(unsigned int const& id) override;
    bool Update(float dt) override;
    void DamageSubObj(SubObjDamage const& hit, DamageList& damage) override;
    void MunitionHit(MunitionImpact const& hit, DamageList& damage) override;

    // The decoy pass: every guided missile of another owner inside the archetype's Range
    // may be retargeted onto this countermeasure (diversionPctg). Only caller: the
    // countermeasure spawner, right after EnterSystem. The name is the port's.
    void DivertMissiles();

    // CCounterMeasure narrowing: null unless m_Object is a CCounterMeasure.
    CCounterMeasure* Ccountermeasure() const;
};

// ---------------------------------------------------------------------------
// SrvAsteroid::CSrvMedAsteroid / SrvAsteroid::CSrvMedMine -- the server objects that stand
// in for a live asteroid / mine of an active asteroid-field cube. Created only by the star
// system's factories on behalf of SrvAsteroidCube::ApplyMarker and kept in
// CStarSystem::m_MedAsteroids. Bodies in SrvAsteroid.cpp.
//
// Everything not overridden below is CSrvGameObject's. Create returns false in both;
// DamageSubObj, MunitionHit and ExplosionHit do nothing in both; CSrvMedMine alone
// overrides Update; CSrvMedAsteroid alone overrides ApplyDamageList, with an empty body.
// ---------------------------------------------------------------------------
namespace SrvAsteroid {

class CSrvMedAsteroid : public CSrvGameObject  // retail: MedAsteroid
{
public:
    CSrvMedAsteroid();
    // Frees Field_0x64 when it is set.
    virtual ~CSrvMedAsteroid();

    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(unsigned int const& id) override;
    void DamageSubObj(SubObjDamage const& hit, DamageList& damage) override;
    void MunitionHit(MunitionImpact const& hit, DamageList& damage) override;
    void ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage) override;
    void ApplyDamageList(DamageList& damage) override;

    // The port leaves out the unused members noted below.
    // The original has a byte here that the constructor zeroes; nothing reads it.
    // The constructor clears it, the destructor frees it (operator delete) when it is
    // non-null, and nothing else writes it. Its meaning is not known; the type is the one
    // the constructor and destructor use (a heap pointer).
    void* Field_0x64;
};

// A second base, PhySys::CObjectCB, holds the two phantom callbacks.
class CSrvMedMine : public CSrvGameObject, public PhySys::CObjectCB  // retail: MedMine
{
public:
    // m_RechargeTimer and m_RechargeTime start at 1.0f, m_Explosion at null. The phantom,
    // the intruder count, the direction and m_ExplosionOffset are left alone until Arm()
    // fills them.
    CSrvMedMine();
    // PhySys::DestroyPhantom(m_Phantom) -- no null test -- then m_Phantom = nullptr.
    virtual ~CSrvMedMine();

    bool Create(Archetype::CRootArchetype* arch) override;
    bool Find(unsigned int const& id) override;
    bool Update(float dt) override;
    void DamageSubObj(SubObjDamage const& hit, DamageList& damage) override;
    void MunitionHit(MunitionImpact const& hit, DamageList& damage) override;
    void ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage) override;

    // An empty two-argument function of the original's, like CSrvBullet's. Nothing calls
    // it; its name and argument types are not known.
    virtual void Slot1bc(unsigned int arg1, unsigned int arg2);

    // PhySys::CObjectCB: a ship entered or left the phantom.
    void Added(CObject* obj) override;
    void Deleted(CObject* obj) override;

    // (radius, system id). Only caller SrvAsteroidCube::ApplyMarker, right after the
    // factory.
    void Arm(float detectRadius, unsigned int systemID);

private:
    void* m_Phantom;                                // PhySys phantom handle
    unsigned int m_IntruderCount;                   // ships inside (unsigned)
    Vector m_Direction;                             // unit vector mine -> last ship that entered
    Archetype::Explosion const* m_Explosion;        // GetExplosion(arch m_ExplosionArch)
    float m_RechargeTimer;
    float m_RechargeTime;                           // Archetype::Asteroid::m_RechargeTime
    float m_ExplosionOffset;                        // Archetype::Asteroid::m_ExplosionOffset
};

} // namespace SrvAsteroid

// ---------------------------------------------------------------------------
// The dock-exited ship list, a file-static std::list<Ship*> in the original's ship.cpp.
// CSrvShip::Update queues a ship when its dock exit completes (ShipQueueDockExited) and
// ~CSrvShip removes every node of it (ShipForgetDockExited). Drained by
// Server_PhysicsUpdate: controller event 0x25 {ship id, DockedObjID, system id} per ship,
// then the list is emptied.
// ---------------------------------------------------------------------------
extern std::list<CSrvShip*> g_DockExitedShips;
void ShipQueueDockExited(CSrvShip* exitedShip);
void ShipForgetDockExited(CSrvShip* exitedShip);

// ---------------------------------------------------------------------------
// Objects between star systems. The system-transfer path parks an object here when the
// target system is null; the lookup below searches it between the cached system and
// SysDB::g_SysMap. Defined in src/Game/Server/Space/ObjectLookup.cpp.
// ---------------------------------------------------------------------------
struct InTransitObject
{
    PhySys::CreateParms Parms;   // the physics state LeaveSystem handed back
    CSrvGameObject* Obj;
};
extern std::list<InTransitObject> g_InTransitObjects;

// The first entry holding obj is taken out -- its Parms copied to outParms, the node
// freed -- and the lookup cache's watcher is cleared when it watches obj. False when obj
// is not in the list. Callers: the system transfer.
bool Server_TakeInTransit(CSrvGameObject* obj, PhySys::CreateParms& outParms);

// As above without the copy, then controller message OBJECT_DESTROYED
// (ObjectDestroyedMessage, only ObjID set) and the wrapper is deleted. False when obj is
// not in the list. Only caller: pub::SpaceObj::Destroy.
bool Server_DestroyInTransit(CSrvGameObject* obj);

// push_back {parms, obj}. Only caller: the system transfer.
void Server_PushInTransit(CSrvGameObject* obj, PhySys::CreateParms const& parms);

// The pub::Phantom event pump -- controller events 0x2d / 0x2e for every id a phantom saw
// enter / leave since the last tick. Only caller: Server_PhysicsUpdate. Defined in
// PubPhantom.cpp next to the phantom record.
void Server_PumpPhantomEvents();

// ---------------------------------------------------------------------------
// The object lookup by id. Server-internal: the original Server.dll exports neither.
// ---------------------------------------------------------------------------
// The one-entry cache (g_LookupCacheObject / g_LookupCacheSystem, StarSystem.h), then the
// cached system's FindObject, then g_InTransitObjects, then every other system in
// SysDB::g_SysMap. outSys is the system the object lives in, null for an in-transit
// object. On success the cache is re-pointed at the result.
bool Server_FindObject(unsigned int const& id, CSrvGameObject*& outObj, CStarSystem*& outSys);

// Server_FindObject, then false -- with outObj reset to null, outSys left as the lookup
// wrote it -- when the object's IsDestroyed() answers true.
bool Server_FindLiveObject(unsigned int id, CSrvGameObject*& outObj, CStarSystem*& outSys);

// Server_FindObject for the callers that only keep the object: the original passes a
// dummy for outSys at those sites. A false return always leaves outObj null,
// so the object pointer carries the whole answer. Defined in src/Game/Server/Space/ObjectLookup.cpp.
CSrvGameObject* Server_LookupGameObject(unsigned int objID);

// The lookup above, then null when the object's IsDestroyed() answers true. Defined in
// src/Game/Server/Space/ObjectLookup.cpp.
CSrvGameObject* Server_LookupLiveObject(unsigned int flid);

// ---------------------------------------------------------------------------
// The launch placement for a player leaving a base (ObjectLookup.cpp). Only caller
// IServerImpl::PlayerLaunch; the original name is not known. outObjID gets the object the
// ship launches from (0 when none), outKind the LaunchPos index (-1 when the ship is not
// launched from an object), outPos / outOrient the launch transform. Clears
// Players[playerID].ExitedBaseID when the player was in a base. Defined in
// src/Game/Server/Space/ObjectLookup.cpp.
// ---------------------------------------------------------------------------
class Quaternion;
void Server_GetLaunchPosition(unsigned int playerID, unsigned int* outObjID, int* outKind,
                              Vector* outPos, Quaternion* outOrient);

// The free-terminal mailbox pub::ReportFreeTerminal writes and Server_GetLaunchPosition
// reads back after controller event 0x32. Defined in src/Game/Server/Pub.cpp.
extern int g_ReportedFreeTerminal;
