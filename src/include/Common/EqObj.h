// CEqObj, the object that carries equipment (ships and solars), and its activation result.
//
// Retail: Common.dll, class CEqObj.

#pragma once

#include "Common/Equip.h"
#include "Common/Simple.h"

#include "ArchGroupManager.h"

// Return type of CEqObj::activate (?activate@CEqObj@@UAE?AW4...).
// Retail never names these values; the names are ours. The numbers come from the success path
// of CEqObj::activate (.text:062ab16e..062ab17d) and CSolar::activate (.text:062b7d0c..
// 062b7d1f): `CMP new,old; SETNZ; TEST; SETZ AL; INC EAX`, i.e. 1 when the stored byte changed
// and 2 when it already held the requested value. Every failure path returns 0; CSolar's
// lane-ring branch (.text:062b7d2a) returns 1.
enum ObjActivateResult
{
    OBJ_ACTIVATE_FAILED = 0,
    OBJ_ACTIVATE_CHANGED = 1,
    OBJ_ACTIVATE_NO_CHANGE = 2,
};

struct COMMON_API CEqObj : public CSimple
{
public:
    // CEqObj::CreateParms extends CSimple::CreateParms (init 0x492e0).
    struct CreateParms : CSimple::CreateParms
    {
        unsigned dockingBaseID;   // +0x5c → CEqObj::DockingBaseId (+0x160); a solar's "base"
        unsigned vibeID;          // +0x60 → this+0x104 (stored as int)
        Costume spaceCostume;     // +0x64 → this+0x108 (13 dwords)
        unsigned voiceID;         // +0x98 → this+0x13c
        EquipDescVector equipment; // +0x9c load_equip_and_cargo
        // Retail +0xac: a std::list<CollisionGroupDesc> (VC6: allocator, head, size). The
        // export ?load_arch_groups@CEqObj@@QAEXABV?$list@UCollisionGroupDesc@@...@std@@@Z takes
        // it, CEqObj::init passes Parms+0xac, and CSolar::ReadObj hands the same address to
        // Archetype::EqObj::get_undamaged_collision_group_list (.text:062b808e-062b8097).
        // A modern std::list is smaller than VC6's, so every offset from here on is retail's,
        // given in the comments only; the fields are reached by name.
        std::list<CollisionGroupDesc> archGroupDescs; // retail +0xac load_arch_groups
        // Retail +0xb8, an ID_String. Read by CSolar::init (0x57560) to seed CSolar+0x1a4 and to name the object in its "dockable but no destination"
        // warning. CEqObj/CShip themselves never read it -- only CSolar does.
        IDString nicknameSrc;
        // Retail +0xbc..+0xe7: written by CSolar::ReadObj (0x57ff0) and read back by
        // CSolar::init (0x57560). Named after the CSolar fields they seed.
        unsigned char visitValue;        // retail +0xbc  "visit" -> CSolar::VisitValue
                                         // retail +0xbd..+0xbf: alignment
        unsigned parentNicknameID;       // retail +0xc0  "parent" -> CSolar::m_ParentNickname
        unsigned char destructible;     // retail +0xc4  "destructible" -> CSolar::bDestructible
        unsigned char dynamic;          // retail +0xc5  -> CSolar::bDynamic
                                         // retail +0xc6/+0xc7: alignment
        unsigned destSystem;             // retail +0xc8  "goto" system -> CSolar::DestSystem
        unsigned destGateID;             // retail +0xcc  "goto" gate -> CSolar::m_DestGate
        unsigned prevRing;               // retail +0xd0  "prev_ring"
        unsigned nextRing;               // retail +0xd4  "next_ring"
        unsigned tradelaneSpaceNameID;   // retail +0xd8  "tradelane_space_name" (an int in the ini)
        float atmosphereRange;           // retail +0xdc  "atmosphere_range"
        unsigned dockWithBaseID;         // retail +0xe0  "dock_with" -> CSolar::init_docking_points
        // Retail's CEqObj::CreateParms ends here, at +0xe4. Both extensions start at that
        // boundary with unrelated content: CSolar::CreateParms puts its anim-name std::list
        // there (+0xe4..+0xef), CShip::CreateParms its own fields (+0xe8..+0xf4). Server's
        // ~CSolar::CreateParms FUN_06d0a120 destroys the list at +0xe4 and only then the
        // base's +0xac list and +0x9c vector (FUN_06d0a080 is the base part alone).

        // freelancer.exe FUN_004f4930 (thiscall, returns this) -- freelancer.exe's own compiled
        // default constructor of this record (0xb8 bytes in retail): the CSimple part
        // (+0x0..+0x8 = 0, +0xc = -1.0f, +0x10..+0x18 = 0, identity at +0x1c, +0x40..+0x54 =
        // 0), +0x58 / +0x5c = 0, +0x60 = -1, +0x64..+0x70 = 0, +0x94 / +0x98 = 0, the
        // equipment vector and collision-group list empty. +0x74..+0x90 are not written. A
        // named member run on a freshly constructed record, whose std containers start empty
        // as retail's inline construction does. Callers: SetWaypoint and the multiplayer
        // CREATESOLAR build FUN_0053ac10 (freelancer's HUD_Waypoint.cpp).
        void SetDefaults();

        // Server.dll FUN_06d0a770, the stores of its compiled default constructor of this
        // record (CreateSolar and CreateShip; LoadObject inlines its own with VibeId 0): the
        // marking player, docking base and voice 0, VibeId -1, the costume's four part ids and
        // accessory count 0 (the accessory ids are not written).
        void SetEqObjDefaults()
        {
            markedByPlayerID = 0;
            dockingBaseID = 0;
            vibeID = 0xffffffff;
            spaceCostume.m_PartIDs[0] = 0;
            spaceCostume.m_PartIDs[1] = 0;
            spaceCostume.m_PartIDs[2] = 0;
            spaceCostume.m_PartIDs[3] = 0;
            spaceCostume.m_AccessoryCount = 0;
            voiceID = 0;
        }
    };

    static_assert(offsetof(CreateParms, dockingBaseID) == 0x5c, "CEqObj::CreateParms+0x5c");
    static_assert(offsetof(CreateParms, vibeID) == 0x60, "CEqObj::CreateParms+0x60");
    static_assert(offsetof(CreateParms, spaceCostume) == 0x64, "CEqObj::CreateParms+0x64 costume");
    static_assert(offsetof(CreateParms, voiceID) == 0x98, "CEqObj::CreateParms+0x98 voice");
    static_assert(offsetof(CreateParms, equipment) == 0x9c, "CEqObj::CreateParms+0x9c EquipDescVector");
    static_assert(offsetof(CreateParms, archGroupDescs) == 0xac, "CEqObj::CreateParms+0xac CollisionGroupDesc");

protected:
    // Retail: ??0CEqObj@@IAE@W4Class@CObject@@@Z (I = protected).
    // Default argument: CEqObj::`default constructor closure' (.text:06287600) pushes 0x103.
    explicit CEqObj(Class objectClass = CLASS_EQ_OBJ);

public:
    // 0x062872c0. Exported (dllexport class) but has no caller in any module. Retail's body is
    // the memberwise copy with the CSimple, CEquipManager and CArchGroupManager copies inlined.
    CEqObj(CEqObj const& other);

protected:
    // Retail: ??1CEqObj@@MAE@XZ and ?init@CEqObj@@MAEXABUCreateParms@1@@Z (M = protected
    // virtual). CShip::init and CSolar::init reach init through the qualified base call.
    virtual ~CEqObj();

    CEqObj& operator=(CEqObj const&) = delete;

    virtual void Init(CreateParms const& parms);  // retail: init

public:
    // retail: load_equip_and_cargo
    virtual void LoadEquipAndCargo(EquipDescVector const& items, bool clear);
    virtual void ClearEquipAndCargo();  // retail: clear_equip_and_cargo
    virtual bool AddItem(EquipDesc const& desc);  // retail: add_item
    // 0x062a9f00 (?get_equip_desc_list@CEqObj@@UBEXAAUEquipDescVector@@@Z).
    // Reserves OutList for (m_ExternalCount + m_InternalCount) more elements, then appends one
    // EquipDesc per equip whose GetEquipDesc (vtable+0x28) returns true -- the inlined VC6
    // reserve and insert(end(), 1, x) with their own growth.
    virtual void GetEquipDescList(EquipDescVector& outList) const;  // retail: get_equip_desc_list

protected:
    // Retail: ?alloc_equip@CEqObj@@MAEPAVCEquip@@GPAUEquipment@Archetype@@_N@Z (protected).
    // retail: alloc_equip
    virtual CEquip* AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype* arch,
                                bool missionFlag);

public:
    // Listing 0x4a420. Returns archetype nickname ID (overrides CSimple).
    virtual unsigned GetName() const;  // retail: get_name
    // .text:06287240: `(m_SimpleFlags & 1) && !(m_CloakPercent >= 1.0f)` (FCOMP vs DAT_0639a1d0 = 1.0f,
    // TEST AH,1 -> true when m_CloakPercent is below it or NaN).
    virtual bool IsTargetable() const override;  // retail: is_targetable
    // Overrides of CObject's +0x5c / +0x60 (CEqObj vftable 0x0639beb8 / 0x0639bebc).
    virtual void DisableControllers() override;  // retail: disable_controllers
    virtual void EnableControllers() override;  // retail: enable_controllers
    virtual void FlushAnimations();  // retail: flush_animations
    // Overrides CSimple::connect/disconnect(IObjDB*) -- a separate overload from the
    // INotify* connect/disconnect pair below (different retail addresses/vtable slots).
    virtual void Connect(IObjDB* objDB);  // retail: connect
    virtual void Disconnect(IObjDB* objDB);  // retail: disconnect
    virtual void Connect(INotify* notifyParam);  // retail: connect
    virtual void Disconnect(INotify* notifyParam);  // retail: disconnect
    virtual void Notify(INotify::Event eventParam, void* context);  // retail: notify
    // 0x062aa3d0. A third disconnect overload, with its own vtable slot. When the object
    // m_BehaviorMgr's +0xF0 watcher holds is Watcher, the manager is destroyed (FUN_062d2530,
    // ~IBehaviorManager) and freed, and m_BehaviorMgr is cleared.
    virtual void Disconnect(IObjRW* watcher);  // retail: disconnect
    // .text:062aa2f0: CEShield::DestroyIntruderChecker on every shield equip, then
    // CSimple::unmake_physical.
    virtual void UnmakePhysical() override;  // retail: unmake_physical
    // .text:062aa360: CObject::remake_physical, then CEShield::AttachIntruderChecker on every
    // shield equip.
    // retail: remake_physical
    virtual void RemakePhysical(PhySys::CreateParms const& parms, float radius) override;
    // .text:062aa520: base update, per-equip Update, the behavior manager's tick
    // (IBehaviorManager::UpdateBehaviorTick, FUN_062d2b10) when allowed, docking animations.
    virtual int Update(float dt, unsigned flags) override;  // retail: update
    // 0x062ab130. Toggles m_DockingPoints[DockIndex]'s activation flag. m_DockingPoints mirrors
    // Archetype::EqObj::m_DockingSpheres 1:1, so its size() stands in for retail's archetype
    // begin/end count.
    virtual ObjActivateResult Activate(bool on, unsigned dockIndex);  // retail: activate
    // 0x062ab190. Appends one bool per m_DockingPoints entry (bActive) and returns true if
    // any docking point is active.
    // ?get_activate_state@CEqObj@@UAE_NAAV?$vector@_N...@std@@@Z -- not const in retail.
    virtual bool GetActivateState(std::vector<bool>& outStates);  // retail: get_activate_state
    // .text:062ab330: Out = get_velocity() first; then CExternalEquip::GetVelocity (+0x6c) or
    // CArchGroup::GetVelocity into a temporary that overwrites Out on success.
    // retail: get_sub_obj_velocity
    virtual bool GetSubObjVelocity(unsigned short subObjID, Vector& out) const;
    // 0x062ab3f0. Equip branch: CExternalEquip::GetCenterOfMass (+0x70); arch-group branch:
    // CArchGroup::GetCenterOfMass. Retail leaves Out untouched on failure.
    // retail: get_sub_obj_center_of_mass
    virtual bool GetSubObjCenterOfMass(unsigned short subObjID, Vector& out) const;
    // 0x062ab820: CEquip::GetMaxHitPoints or CArchGroup::GetMaxHitPoints.
    // retail: get_sub_obj_max_hit_pts
    virtual bool GetSubObjMaxHitPts(unsigned short subObjID, float& out) const;
    // 0x062ab8a0: CEquip::GetRelativeHealth, CArchGroup::GetRelativeHealth, or for
    // SubObjId 1 CSimple::get_relative_health.
    // retail: get_sub_obj_relative_health
    virtual bool GetSubObjRelativeHealth(unsigned short subObjID, float& out) const;
    // 0x062ab990. Equip branch: CAttachedEquip::cast then GetRootIndex (vtable+0x84);
    // arch-group and SubObjId 1 (EngineInstanceId) branches are direct.
    virtual long SubObjIDToInst(unsigned short subObjID) const;  // retail: sub_obj_id_to_inst
    // 0x062ac240. Retail allocates a 0x1cc-byte IBehaviorManager via
    // FUN_062d2220(Owner), which binds Owner into the manager's +0xf0 watcher (the same
    // sub-object disconnect(IObjRW*) above refers to) and builds its PathfindManager; the
    // port's IBehaviorManager(IObjRW*) does both. Then, whether the manager was just built or
    // already existed, IBehaviorManager::ConnectObjectDB(m_ObjectDB) (FUN_062d2830, .text:062ac2ab)
    // and set_state_graph(GraphId, false).
    // retail: create_behavior_interface
    IBehaviorManager* CreateBehaviorInterface(IObjRW* owner, int graphID);
    // 0x062a9920 (?sync_cargo@CEqObj@@QAE_NABVEquipDescList@@@Z).
    // First pass: walk existing CECargo equips (CEquipTraverser filtered to EQUIP_TYPE_CARGO),
    // zeroing Count for anything missing from List, else syncing Count/HitPoints from it.
    // Second pass: for every non-equipped List entry with no existing equip of that Id, spawn
    // a new CECargo (mirrors add_cargo_item).
    bool SyncCargo(EquipDescList const& list);  // retail: sync_cargo

    // 0x06262d50 (ICF fold, `MOV EAX,[this+0x88]; RET`): ?eqobjarch@CEqObj@@QBEPAUEqObj@Archetype@@XZ
    // -- a const method returning a non-const pointer.
    Archetype::CEqObjArchetype* Eqobjarch() const;  // retail: eqobjarch
    // .text:062a9590: m_AttachedDamageObjs.find(Name) != end().
    bool IsDamagedObjAttached(CacheString const& name) const;  // retail: is_damaged_obj_attached
    // .text:062a95f0: m_AttachedDamageObjs.insert(Name).
    void AttachingDamagedObj(CacheString const& name);  // retail: attaching_damaged_obj

protected:
    // Retail: ?add_equipped_item@CEqObj@@IAE_NABUEquipDesc@@@Z / ?add_cargo_item@... (I =
    // protected). link_shields is declared with the protected virtuals at the end of the class.
    bool AddEquippedItem(EquipDesc const& desc);  // retail: add_equipped_item
    bool AddCargoItem(EquipDesc const& desc);  // retail: add_cargo_item

public:
    void LoadArchGroups(std::list<CollisionGroupDesc> const& descs);  // retail: load_arch_groups
    // 0x062a94f0. Thin wrapper: m_ArchGroups.Clear().
    void ClearArchGroups();  // retail: clear_arch_groups
    // 0x062a9500 (?get_collision_group_description@CEqObj@@QBEXAAV?$list@...).
    // Appends one CollisionGroupDesc per live arch group (via m_ArchGroups.Traverse +
    // CArchGroup::GetCollisionGroupDesc) to the caller-supplied list.
    // retail: get_collision_group_description
    void GetCollisionGroupDescription(std::list<CollisionGroupDesc>& outDescs) const;
    // Listing 0x4a640. Reputation-based attitude towards another CEqObj.
    float AttitudeTowards(CEqObj const* other) const;  // retail: attitude_towards
    // Listing 0x4a600. Bidirectional reputation-based attitude.
    // retail: attitude_towards_symmetrical
    void AttitudeTowardsSymmetrical(float& outAtt, CEqObj const* other,
                                      float& outReverse) const;
    // Listing 0x4a980. Resolves a docking/launch hardpoint by index to a world position and
    // orientation (spread-adjusted); false + this object's own transform when HardpointIndex
    // is out of range. See EqObj.cpp for the retail asm trace.
    // retail: launch_pos
    bool LaunchPos(Vector& outPos, Matrix& outOrient, int hardpointIndex) const;
    // Listing 0x4bd50. Lazily-cached bounding sphere used by the explosion-damage-impulse
    // system; see compute_explosion_dmg_bounding_sphere for the one-time computation.
    // retail: get_explosion_dmg_bounding_sphere
    bool GetExplosionDmgBoundingSphere(float& outRadius, Vector& outCenter) const;
    // ?get_behavior_interface@CEqObj@@QAEPAVIBehaviorManager@@XZ -- not const in retail.
    IBehaviorManager* GetBehaviorInterface();  // retail: get_behavior_interface

    void SetControlExclusion(unsigned int flags);  // retail: set_control_exclusion
    bool IsControlExcluded(unsigned int flags) const;  // retail: is_control_excluded
    float GetCloakPercentage() const;  // retail: get_cloak_percentage
    // 0x06287210. m_CloakPercent >= 1.0f (fully cloaked). Retail returns int 1/0
    // (?is_cloaked@CEqObj@@QBEHXZ; .text:06287223 MOV EAX,1 / .text:06287229 XOR EAX,EAX).
    int IsCloaked() const;  // retail: is_cloaked
    unsigned GetBase() const;  // retail: get_base
    bool IsBase() const;  // retail: is_base
    unsigned int const& GetDockTarget() const;  // retail: get_dock_target
    bool IsDock() const;  // retail: is_dock
    float GetPower() const;  // retail: get_power
    void SetPower(float newPower);  // 0x062876c0; retail: set_power
    float GetMaxPower() const;  // retail: get_max_power
    // 0x062876e0. Power / m_MaxPower, or 0 if m_MaxPower <= 0.
    float GetPowerRatio() const;  // retail: get_power_ratio
    int GetVibe() const;  // retail: get_vibe
    // 0x062aba50 (?destroy_sub_objs@CEqObj@@UAEXABUDamageList@@_N@Z). Forwards to the private
    // destroy_equipment() helper below, then CArchGroupManager::DestroyGroups(List, Param2).
    virtual void DestroySubObjs(DamageList const& list, bool param2);  // retail: destroy_sub_objs
    // 0x062aba80 (?enumerate_sub_objs@CEqObj@@UBEHXZ). Sum of external+internal
    // attached-equipment counts plus the live arch-group count -- the total number of
    // destructible sub-objects this CEqObj currently exposes.
    virtual int EnumerateSubObjs() const;  // retail: enumerate_sub_objs
    // 0x062ab100 (?get_base_name@CEqObj@@QBEIXZ). DockingBaseId's nickname ID
    // via Universe::get_base(), or 0 when not docked/DockingBaseId's low 30 bits are unset.
    unsigned GetBaseName() const;  // retail: get_base_name
    // 0x062ab4c0/0x062ab570/0x062ab620. Sum this object's own hit points/max hit points
    // (or ratio) with every attached CAttachedEquip-mask (0x1ee0) equip's own
    // GetHitPoints()/GetMaxHitPoints(), plus every non-Killed/Destroyed arch group's
    // GetHitPoints()/GetMaxHitPoints().
    virtual float GetTotalHitPts() const;  // retail: get_total_hit_pts
    virtual float GetTotalMaxHitPts() const;  // retail: get_total_max_hit_pts
    virtual float GetTotalRelativeHealth() const;  // retail: get_total_relative_health
    // 0x062ab720/0x062ab7a0. SubObjId routes to either an equip (CEquipManager::
    // FindByID + GetHitPoints/SetHitPoints) or an arch group (CArchGroupManager::FindByID +
    // CArchGroup::GetHitPoints/SetHitPoints); false if SubObjId matches neither category or
    // isn't found.
    // retail: get_sub_obj_hit_pts
    virtual bool GetSubObjHitPts(unsigned short subObjID, float& outHitPts) const;
    // retail: set_sub_obj_hit_pts
    virtual bool SetSubObjHitPts(unsigned short subObjID, float hitPts);
    // 0x062ab940 (?inst_to_subobj_id@CEqObj@@UBEGJ@Z). Engine instance handle ->
    // SubObjId: the root instance (EngineInstanceId) always yields 1; otherwise tries
    // m_EquipManager.InstToSubObjID() then m_ArchGroups.InstToSubObjID(), falling back to 1.
    virtual unsigned short InstToSubobjID(long instance) const;  // retail: inst_to_subobj_id

protected:
    // 0x062abbe0, ?link_shields@CEqObj@@MAEXXZ: protected VIRTUAL in retail, the
    // last slot of ??_7CEqObj@@6B@ (.rdata:0639bf64, right after alloc_equip). CShip's and
    // CSolar's vtables keep CEqObj's entry (.rdata:0639c134 / 0639d4cc) -- no override.
    virtual void LinkShields();  // retail: link_shields

    void InitDockingPoints(unsigned int baseID);  // retail: init_docking_points
    // Listing 0x4bda0. One-time computation behind get_explosion_dmg_bounding_sphere's cache.
    // retail: compute_explosion_dmg_bounding_sphere
    void ComputeExplosionDmgBoundingSphere(float& outRadius, Vector& outCenter) const;

private:
    // 0x062aab50, private in retail. Called from update() every tick; see EqObj.cpp.
    void UpdateDockingAnimations(float dt);  // retail: update_docking_animations
    // 0x062abaa0, private in retail. Called by destroy_sub_objs(); see EqObj.cpp.
    void DestroyEquipment(DamageList const& damage, bool param2);  // retail: destroy_equipment

public:

    EquipManager m_EquipManager;     // +0xe4
    int m_VibeID;                   // +0x104  Reputation group id (get_vibe returns int; -1 = none)
    // +0x108..+0x13b: the object's space costume (13 dwords: four part ids, eight accessory
    // ids, the accessory count). pub::SpaceObj::SendComm (Server.dll 06cf931a) takes
    // `LEA ESI,[EqObj+0x108]` as the default Costume const* and copies 0xd dwords; CEqObj::init
    // stores the count unclamped.
    Costume m_SpaceCostume;
    unsigned m_VoiceID;             // +0x13c  SendComm's default voice (06cf930c)
    // +0x140: the cloak fraction 0..1 (get_cloak_percentage 06287230 returns it; CECloakingDevice
    // update 06294738 stores cloak_percent() here; >= 1.0 = fully cloaked).
    float m_CloakPercent;
    ArchGroupManager m_ArchGroups; // +0x144
    unsigned char m_WeaponsOffline; // +0x15c  CELauncher::IsDisabled gate (+0x15d..: padding)
    unsigned m_DockingBaseID;       // +0x160
    // Retail name CEqObj::DockAnimInfo: ctor .text:06287270 (byte +0 = 0, +4 = -1, +8 = 0,
    // +0xc = 0), operator= .text:06287290 (four-dword copy, ICF-folded with
    // CEquipTraverser::operator=). CEqObj::activate (.text:062ab130) reads and writes +0 as a
    // byte (`MOV DL,[EAX+ESI]` / `MOV [EAX],CL`), so it is a bool, not a dword of flags.
    struct COMMON_API DockAnimInfo
    {
        DockAnimInfo();
        DockAnimInfo& operator=(DockAnimInfo const&) = default;

        bool active;                                      // +0x00 (+0x01..+0x03: alignment, the ctor leaves them)
        int animChannel;                                   // +0x04 (-1 if none/failed)
        // +0x08: update_docking_animations caches the previous frame's Anim
        // GetStoredDuration() (vtable slot 16) here for its threshold comparisons.
        float lastDuration;                                // +0x08
        Archetype::CEqObjArchetype::DockingSphere const* archPoint;  // +0x0C (pointer into Archetype)
    };

    unsigned m_DockingPointBaseID;  // +0x164
    struct INotify* m_Notify;       // +0x168
    // get_explosion_dmg_bounding_sphere's lazy cache (0x062abd50/0x062abda0). Both
    // accessors are const in retail (QBE/IBE...const), so the cache fields are mutable.
    // +0x16c is a byte: ctor 062a90fa `MOV byte [ESI+0x16c],BL`, getter 062abd56 `MOV AL,byte`
    // / 062abd70 `MOV byte ..,1`, copy ctor 0628750f byte copy. The 3 bytes after it are
    // never written by any of them.
    mutable bool m_ExplosionDmgCached;        // +0x16c  false = not yet computed (+0x16d..: padding)
    mutable float m_ExplosionDmgRadius;        // +0x170  local-space (instance-relative) radius
    mutable Vector m_ExplosionDmgCenter;       // +0x174  local-space (instance-relative) center
    std::vector<DockAnimInfo> m_DockingPoints; // +0x180
    unsigned int m_ControlExclusion; // +0x190
    IBehaviorManager* m_BehaviorMgr; // +0x194
    float m_Power;                  // +0x198  set to m_MaxPower at init
    float m_MaxPower;               // +0x19c  CEPower arch+0x70 sum
    int m_BehaviorIndex;            // +0x1a0  -1; the behaviour index set by the behaviour manager (062d35a9), read when no manager is attached
};

static_assert(sizeof(CEqObj) == 0x1a4, "CEqObj sizeof 0x1a4: CShip's Controller starts there");
static_assert(offsetof(CEqObj, m_EquipManager) == 0xe4, "CEqObj+0xe4 CEquipManager");
static_assert(offsetof(CEqObj, m_VibeID) == 0x104, "CEqObj+0x104 vibe");
static_assert(offsetof(CEqObj, m_SpaceCostume) == 0x108, "CEqObj+0x108 space costume");
static_assert(offsetof(CEqObj, m_VoiceID) == 0x13c, "CEqObj+0x13c voice id");
static_assert(offsetof(CEqObj, m_CloakPercent) == 0x140, "CEqObj+0x140 cloak percent");
static_assert(offsetof(CEqObj, m_ArchGroups) == 0x144, "CEqObj+0x144 CArchGroupManager");
static_assert(offsetof(CEqObj, m_WeaponsOffline) == 0x15c, "CEqObj+0x15c IsDisabled gate");
static_assert(offsetof(CEqObj, m_DockingBaseID) == 0x160, "CEqObj+0x160");
static_assert(offsetof(CEqObj, m_ExplosionDmgCached) == 0x16c, "CEqObj+0x16c explosion dmg cache flag");
static_assert(offsetof(CEqObj, m_ExplosionDmgRadius) == 0x170, "CEqObj+0x170 explosion dmg radius");
static_assert(offsetof(CEqObj, m_ExplosionDmgCenter) == 0x174, "CEqObj+0x174 explosion dmg center");
static_assert(offsetof(CEqObj, m_ControlExclusion) == 0x190, "CEqObj+0x190 control exclusion flags");
static_assert(offsetof(CEqObj, m_BehaviorMgr) == 0x194, "CEqObj+0x194 BehaviorMgr");
static_assert(offsetof(CEqObj, m_Power) == 0x198, "CEqObj+0x198 power");
static_assert(offsetof(CEqObj, m_MaxPower) == 0x19c, "CEqObj+0x19c max power");
static_assert(offsetof(CEqObj, m_BehaviorIndex) == 0x1a0, "CEqObj+0x1a0 behaviour index");
