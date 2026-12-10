// CEqObj, the object that carries equipment (ships and solars), and its activation result.
//
// Retail: Common.dll, class CEqObj.

#pragma once

#include "Common/Equip.h"
#include "Common/Simple.h"

#include "ArchGroupManager.h"

// Return type of CEqObj::Activate. The original names none of these values; the names are ours.
// CEqObj::Activate and CSolar::Activate return OBJ_ACTIVATE_CHANGED when the stored flag changed
// and OBJ_ACTIVATE_NO_CHANGE when it already held the requested value. Every failure path
// returns OBJ_ACTIVATE_FAILED; CSolar's lane-ring branch returns OBJ_ACTIVATE_CHANGED.
enum ObjActivateResult
{
    OBJ_ACTIVATE_FAILED = 0,
    OBJ_ACTIVATE_CHANGED = 1,
    OBJ_ACTIVATE_NO_CHANGE = 2,
};

struct COMMON_API CEqObj : public CSimple
{
    // Creation parameters of a CEqObj, extending CSimple::CreateParms.
    struct CreateParms : CSimple::CreateParms
    {
        unsigned DockingBaseID;   // -> m_DockingBaseID; a solar's "base"
        unsigned VibeID;          // -> m_VibeID (stored as int)
        Costume SpaceCostume;     // -> m_SpaceCostume
        unsigned VoiceID;         // -> VoiceID
        EquipDescVector Equipment; // LoadEquipAndCargo
        // The collision groups Init hands to LoadArchGroups; CSolar::ReadObj fills it with
        // CEqObjArchetype::GetUndamagedCollisionGroupList.
        std::list<CollisionGroupDesc> ArchGroupDescs;
        // Read by CSolar::Init to seed CSolar::m_Nickname and to name the object in its
        // "dockable but no destination" warning. CEqObj and CShip never read it.
        IDString NicknameSrc;
        // Written by CSolar::ReadObj and read back by CSolar::Init. Named after the CSolar
        // fields they seed.
        unsigned char VisitValue;        // "visit" -> CSolar::m_VisitValue
        unsigned ParentNicknameID;       // "parent" -> CSolar::m_ParentNickname
        unsigned char Destructible;     // "destructible" -> CSolar::m_Destructible
        unsigned char Dynamic;          // -> CSolar::m_Dynamic
        unsigned DestSystem;             // "goto" system -> CSolar::m_DestSystem
        unsigned DestGateID;             // "goto" gate -> CSolar::m_DestGate
        unsigned PrevRing;               // "prev_ring"
        unsigned NextRing;               // "next_ring"
        unsigned TradelaneSpaceNameID;   // "tradelane_space_name" (an int in the ini)
        float AtmosphereRange;           // "atmosphere_range"
        unsigned DockWithBaseID;         // "dock_with" -> CSolar::InitDockingPoints
        // CSolar::CreateParms and CShip::CreateParms each extend the record from here with
        // their own fields.

        // Sets the defaults freelancer.exe's own default constructor of this record writes:
        // the CSimple part zeroed with HitPts -1.0f and an identity orientation, the CEqObj
        // fields zeroed with VibeID -1, the equipment vector and collision-group list empty.
        // The costume's accessory ids are not written. Run on a freshly constructed record,
        // whose std containers already start empty. Callers: SetWaypoint and the multiplayer
        // CREATESOLAR build (freelancer's HUD_Waypoint.cpp).
        void SetDefaults();

        // The stores of Server.dll's default constructor of this record (CreateSolar and
        // CreateShip; LoadObject has its own with VibeID 0): the marking player, docking base
        // and voice 0, VibeID -1, the costume's four part ids and accessory count 0 (the
        // accessory ids are not written).
        void SetEqObjDefaults()
        {
            MarkedByPlayerID = 0;
            DockingBaseID = 0;
            VibeID = 0xffffffff;
            SpaceCostume.PartIDs[0] = 0;
            SpaceCostume.PartIDs[1] = 0;
            SpaceCostume.PartIDs[2] = 0;
            SpaceCostume.PartIDs[3] = 0;
            SpaceCostume.AccessoryCount = 0;
            VoiceID = 0;
        }
    };

protected:
    // Protected in the original. Its default-constructor closure passes CLASS_EQ_OBJ.
    explicit CEqObj(Class objectClass = CLASS_EQ_OBJ);

public:
    // Exported because the class is, but nothing in any module calls it. A member-by-member
    // copy.
    CEqObj(CEqObj const& other);

protected:
    // The destructor and Init are protected virtuals in the original. CShip::Init and
    // CSolar::Init reach Init through the qualified base call.
    virtual ~CEqObj();

    CEqObj& operator=(CEqObj const&) = delete;

    virtual void Init(CreateParms const& parms);  // retail: init

public:
    // retail: load_equip_and_cargo
    virtual void LoadEquipAndCargo(EquipDescVector const& items, bool clear);
    virtual void ClearEquipAndCargo();  // retail: clear_equip_and_cargo
    virtual bool AddItem(EquipDesc const& desc);  // retail: add_item
    // Reserves outList for the manager's external plus internal equip count more elements,
    // then appends one EquipDesc per equip whose GetEquipDesc returns true, with VC6's
    // reserve and insert(end(), 1, x) and their growth written out.
    virtual void GetEquipDescList(EquipDescVector& outList) const;  // retail: get_equip_desc_list

protected:
    // Protected in the original.
    // retail: alloc_equip
    virtual CEquip* AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype* arch,
                                bool missionFlag);

public:
    // The mad-lib id of the object's Vibe name (overrides CSimple).
    virtual unsigned GetName() const;  // retail: get_name
    // SIMPLE_FLAG_TARGETABLE set and m_CloakPercent below 1.0f or NaN.
    virtual bool IsTargetable() const override;  // retail: is_targetable
    virtual void DisableControllers() override;  // retail: disable_controllers
    virtual void EnableControllers() override;  // retail: enable_controllers
    virtual void FlushAnimations();  // retail: flush_animations
    // Overrides CSimple::Connect/Disconnect(IObjDB*), a separate overload from the INotify*
    // pair below.
    virtual void Connect(IObjDB* objDB);  // retail: connect
    virtual void Disconnect(IObjDB* objDB);  // retail: disconnect
    virtual void Connect(INotify* notifyParam);  // retail: connect
    virtual void Disconnect(INotify* notifyParam);  // retail: disconnect
    virtual void Notify(INotify::Event eventParam, void* context);  // retail: notify
    // A third Disconnect overload. When the behavior manager's owner object is watcher, the
    // manager is deleted and m_BehaviorMgr is cleared.
    virtual void Disconnect(IObjRW* watcher);  // retail: disconnect
    // CEShield::DestroyIntruderChecker on every shield equip, then
    // CSimple::UnmakePhysical.
    virtual void UnmakePhysical() override;  // retail: unmake_physical
    // CObject::RemakePhysical, then CEShield::AttachIntruderChecker on every
    // shield equip.
    // retail: remake_physical
    virtual void RemakePhysical(PhySys::CreateParms const& parms, float radius) override;
    // Base update, per-equip Update, the behavior manager's UpdateBehaviorTick when allowed,
    // then the docking animations.
    virtual int Update(float dt, unsigned flags) override;  // retail: update
    // Sets the Active flag of m_DockingPoints[dockIndex]. dockIndex is bounded by the
    // archetype's DockingSpheres, which m_DockingPoints mirrors 1:1.
    virtual ObjActivateResult Activate(bool on, unsigned dockIndex);  // retail: activate
    // Appends one bool per m_DockingPoints entry (Active) and returns true if
    // any docking point is active. Not const in the original.
    virtual bool GetActivateState(std::vector<bool>& outStates);  // retail: get_activate_state
    // out = GetVelocity() first; then CExternalEquip::GetVelocity or
    // ArchGroup::GetVelocity into a temporary that overwrites out on success.
    // retail: get_sub_obj_velocity
    virtual bool GetSubObjVelocity(unsigned short subObjID, Vector& out) const;
    // Equip branch: CExternalEquip::GetCenterOfMass; arch-group branch:
    // ArchGroup::GetCenterOfMass. out is left untouched on failure.
    // retail: get_sub_obj_center_of_mass
    virtual bool GetSubObjCenterOfMass(unsigned short subObjID, Vector& out) const;
    // CEquip::GetMaxHitPoints or ArchGroup::GetMaxHitPoints.
    // retail: get_sub_obj_max_hit_pts
    virtual bool GetSubObjMaxHitPts(unsigned short subObjID, float& out) const;
    // CEquip::GetRelativeHealth, ArchGroup::GetRelativeHealth, or for
    // subObjID 1 CSimple::GetRelativeHealth.
    // retail: get_sub_obj_relative_health
    virtual bool GetSubObjRelativeHealth(unsigned short subObjID, float& out) const;
    // Equip branch: CAttachedEquip::Cast then GetRootIndex;
    // arch-group and subObjID 1 (m_EngineInstanceID) branches are direct.
    virtual long SubObjIDToInst(unsigned short subObjID) const;  // retail: sub_obj_id_to_inst
    // Creates the IBehaviorManager when there is none; its constructor binds owner as the
    // manager's owner object (the one Disconnect(IObjRW*) above compares) and builds its
    // PathfindManager. Then, whether the manager was just built or already existed, connects
    // it to the object database and calls SetStateGraph(graphID, false).
    // retail: create_behavior_interface
    IBehaviorManager* CreateBehaviorInterface(IObjRW* owner, int graphID);
    // First pass: walk existing CECargo equips (EquipTraverser filtered to EQUIP_TYPE_CARGO),
    // zeroing the count of anything missing from list, else syncing count and hit points from
    // it. Second pass: for every non-equipped list entry with no existing equip of that ID,
    // spawn a new CECargo (as AddCargoItem does).
    bool SyncCargo(EquipDescList const& list);  // retail: sync_cargo

    // A const method returning a non-const pointer, as in the original.
    Archetype::CEqObjArchetype* Eqobjarch() const;  // retail: eqobjarch
    // m_AttachedDamageObjs.find(name) != end().
    bool IsDamagedObjAttached(CacheString const& name) const;  // retail: is_damaged_obj_attached
    // m_AttachedDamageObjs.insert(name).
    void AttachingDamagedObj(CacheString const& name);  // retail: attaching_damaged_obj

protected:
    // Protected in the original. LinkShields is declared with the protected virtuals at the
    // end of the class.
    bool AddEquippedItem(EquipDesc const& desc);  // retail: add_equipped_item
    bool AddCargoItem(EquipDesc const& desc);  // retail: add_cargo_item

public:
    void LoadArchGroups(std::list<CollisionGroupDesc> const& descs);  // retail: load_arch_groups
    // Thin wrapper: m_ArchGroups.Clear().
    void ClearArchGroups();  // retail: clear_arch_groups
    // Appends one CollisionGroupDesc per live arch group (via m_ArchGroups.Traverse +
    // ArchGroup::GetCollisionGroupDesc) to the caller-supplied list.
    // retail: get_collision_group_description
    void GetCollisionGroupDescription(std::list<CollisionGroupDesc>& outDescs) const;
    // Reputation-based attitude towards another CEqObj.
    float AttitudeTowards(CEqObj const* other) const;  // retail: attitude_towards
    // Bidirectional reputation-based attitude.
    // retail: attitude_towards_symmetrical
    void AttitudeTowardsSymmetrical(float& outAtt, CEqObj const* other,
                                      float& outReverse) const;
    // Resolves a docking/launch hardpoint by index to a world position and orientation
    // (spread-adjusted); false and this object's own transform when hardpointIndex is out of
    // range.
    // retail: launch_pos
    bool LaunchPos(Vector& outPos, Matrix& outOrient, int hardpointIndex) const;
    // Lazily cached bounding sphere used by the explosion-damage impulse; see
    // ComputeExplosionDmgBoundingSphere for the one-time computation.
    // retail: get_explosion_dmg_bounding_sphere
    bool GetExplosionDmgBoundingSphere(float& outRadius, Vector& outCenter) const;
    // Not const in the original.
    IBehaviorManager* GetBehaviorInterface();  // retail: get_behavior_interface

    void SetControlExclusion(unsigned int flags);  // retail: set_control_exclusion
    bool IsControlExcluded(unsigned int flags) const;  // retail: is_control_excluded
    float GetCloakPercentage() const;  // retail: get_cloak_percentage
    // m_CloakPercent >= 1.0f (fully cloaked). Returns int 1/0 as in the original.
    int IsCloaked() const;  // retail: is_cloaked
    unsigned GetBase() const;  // retail: get_base
    bool IsBase() const;  // retail: is_base
    unsigned int const& GetDockTarget() const;  // retail: get_dock_target
    bool IsDock() const;  // retail: is_dock
    float GetPower() const;  // retail: get_power
    void SetPower(float newPower);  // retail: set_power
    float GetMaxPower() const;  // retail: get_max_power
    // Power / m_MaxPower, or 0 if m_MaxPower <= 0.
    float GetPowerRatio() const;  // retail: get_power_ratio
    int GetVibe() const;  // retail: get_vibe
    // Forwards to the private
    // DestroyEquipment() helper below, then ArchGroupManager::DestroyGroups(list, allowSeparation).
    virtual void DestroySubObjs(DamageList const& list, bool allowSeparation);  // retail: destroy_sub_objs
    // Sum of external+internal
    // attached-equipment counts plus the live arch-group count -- the total number of
    // destructible sub-objects this CEqObj currently exposes.
    virtual int EnumerateSubObjs() const;  // retail: enumerate_sub_objs
    // The docked base's name string id (GetStridName) via Universe::GetBase(), or 0 when the
    // low 30 bits of m_DockingBaseID are unset.
    unsigned GetBaseName() const;  // retail: get_base_name
    // Sum this object's own hit points/max hit points (or ratio) with every attached equip's
    // but the shield's GetHitPoints()/GetMaxHitPoints(), plus every arch group's that is
    // neither killed nor destroyed.
    virtual float GetTotalHitPts() const;  // retail: get_total_hit_pts
    virtual float GetTotalMaxHitPts() const;  // retail: get_total_max_hit_pts
    virtual float GetTotalRelativeHealth() const;  // retail: get_total_relative_health
    // subObjID routes to either an equip (EquipManager::FindByID +
    // GetHitPoints/SetHitPoints) or an arch group (ArchGroupManager::FindByID +
    // ArchGroup::GetHitPoints/SetHitPoints); false if subObjID matches neither category or
    // isn't found.
    // retail: get_sub_obj_hit_pts
    virtual bool GetSubObjHitPts(unsigned short subObjID, float& outHitPts) const;
    // retail: set_sub_obj_hit_pts
    virtual bool SetSubObjHitPts(unsigned short subObjID, float hitPts);
    // Engine instance handle ->
    // subObjID: the root instance (m_EngineInstanceID) always yields 1; otherwise tries
    // m_EquipManager.InstToSubObjID() then m_ArchGroups.InstToSubObjID(), falling back to 1.
    virtual unsigned short InstToSubobjID(long instance) const;  // retail: inst_to_subobj_id

protected:
    // A protected virtual in the original, declared after AllocEquip. CShip and CSolar do not
    // override it.
    virtual void LinkShields();  // retail: link_shields

    void InitDockingPoints(unsigned int baseID);  // retail: init_docking_points
    // One-time computation behind GetExplosionDmgBoundingSphere's cache.
    // retail: compute_explosion_dmg_bounding_sphere
    void ComputeExplosionDmgBoundingSphere(float& outRadius, Vector& outCenter) const;

private:
    // Private in the original. Called from Update() every tick; see EqObj.cpp.
    void UpdateDockingAnimations(float dt);  // retail: update_docking_animations
    // Private in the original. Called by DestroySubObjs(); see EqObj.cpp.
    void DestroyEquipment(DamageList const& damage, bool allowSeparation);  // retail: destroy_equipment

public:
    EquipManager const& GetEquipManager() const { return m_EquipManager; }
    // For lookups and walks whose results are changed, and for the manager's own updates.
    EquipManager& GetEquipManager() { return m_EquipManager; }
    Costume const& GetSpaceCostume() const { return m_SpaceCostume; }
    void SetCloakPercent(float value) { m_CloakPercent = value; }
    ArchGroupManager const& GetArchGroups() const { return m_ArchGroups; }
    // For lookups and walks whose results are changed, and for the manager's own updates.
    ArchGroupManager& GetArchGroups() { return m_ArchGroups; }
    unsigned char GetWeaponsOffline() const { return m_WeaponsOffline; }
    INotify* GetNotify() const { return m_Notify; }

protected:
    EquipManager m_EquipManager;
    int m_VibeID;                   // Reputation group id (GetVibe returns int; -1 = none)
    // The object's space costume (four part ids, eight accessory ids, the accessory count).
    // pub::SpaceObj::SendComm uses it as the default costume; Init stores the count unclamped.
    Costume m_SpaceCostume;
public:
    unsigned VoiceID;             // SendComm's default voice
protected:
    // The cloak fraction 0..1 (GetCloakPercentage returns it; CECloakingDevice's update stores
    // CloakPercent() here; >= 1.0 = fully cloaked).
    float m_CloakPercent;
    ArchGroupManager m_ArchGroups;
    unsigned char m_WeaponsOffline; // CELauncher::IsDisabled gate
    unsigned m_DockingBaseID;

public:
    // The state of one docking point: whether it is active, its animation channel, the last
    // stored duration of that animation and the archetype docking sphere it belongs to.
    struct COMMON_API DockAnimInfo
    {
        DockAnimInfo();
        DockAnimInfo& operator=(DockAnimInfo const&) = default;

        bool Active;
        int AnimChannel;                                   // -1 if none/failed
        // UpdateDockingAnimations caches the previous frame's GetStoredDuration() here for its
        // threshold comparisons.
        float LastDuration;
        Archetype::CEqObjArchetype::DockingSphere const* ArchPoint;  // pointer into the archetype
    };

protected:
    unsigned m_DockingPointBaseID;
    struct INotify* m_Notify;
    // GetExplosionDmgBoundingSphere's lazy cache. Both accessors are const, so the cache
    // fields are mutable.
    mutable bool m_ExplosionDmgCached;        // false = not yet computed
    mutable float m_ExplosionDmgRadius;        // local-space (instance-relative) radius
    mutable Vector m_ExplosionDmgCenter;       // local-space (instance-relative) center
    std::vector<DockAnimInfo> m_DockingPoints;
    unsigned int m_ControlExclusion;
    IBehaviorManager* m_BehaviorMgr;
    float m_Power;                  // set to m_MaxPower at init
    float m_MaxPower;               // sum of the CEPower archetypes' Capacity
public:
    int BehaviorIndex;            // -1; the behavior index set by the behavior manager, read when no manager is attached
};
