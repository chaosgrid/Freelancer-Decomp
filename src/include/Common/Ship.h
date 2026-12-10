// CShip, the ship object, and ShipGunStats, the summary of its guns.
//
// Retail: Common.dll, class CShip.

#pragma once

#include "Common/ActionDB.h"
#include "Common/EqObj.h"
#include "Common/Steering.h"
#include "Common/StrafeDir.h"

// The summary of a ship's guns that CShip::GetGunStats returns. Guns whose munition has no
// seeker accumulate into ActiveGunCount / AvgMuzzleVelocity / MaxMunitionRange below; seeker
// guns (missiles/torpedoes) accumulate into ActiveMissileCount / MaxActiveMissileRange instead.
struct COMMON_API ShipGunStats
{
    // Zeroes all five fields.
    ShipGunStats()
        : ActiveGunCount(0)
        , AvgMuzzleVelocity(0.0f)
        , MaxMunitionRange(0.0f)
        , ActiveMissileCount(0)
        , MaxActiveMissileRange(0.0f)
    {
    }

    // User-declared so that no implicit move members are generated and exported: the
    // original has none and exports exactly the copy assignment.
    ShipGunStats& operator=(ShipGunStats const&) = default;

    int ActiveGunCount;
    float AvgMuzzleVelocity;      // the launchers' muzzle velocity over active guns, averaged
    float MaxMunitionRange;       // farthest active non-seeker gun's CEGun::GetMunitionRange()
    int ActiveMissileCount;       // active seeker (missile/torpedo) guns
    float MaxActiveMissileRange;  // farthest active seeker gun's CEGun::GetMunitionRange()

    // Zeroes all five fields (same body as the default constructor).
    void Clear()  // retail: clear
    {
        ActiveGunCount = 0;
        AvgMuzzleVelocity = 0.0f;
        MaxMunitionRange = 0.0f;
        ActiveMissileCount = 0;
        MaxActiveMissileRange = 0.0f;
    }
};

// AnimScriptRef (CShip::m_BayAnim, CSolar::m_GateAnim / m_ContinualAnims) is declared in
// Equip.h, next to its third owner CEInternalFX.

// The ship: CEqObj plus the PhySys controller of its body, the formation and target watchers,
// steering, thrust power and tradelane state.
struct COMMON_API CShip : public CEqObj, public PhySys::CController
{
    // Extends CEqObj::CreateParms with the ship's own fields.
    struct CreateParms : CEqObj::CreateParms
    {
        // The original has one more field before FieldE8 that neither the Server's CreateShip
        // writes nor CShip::Init reads.
        unsigned FieldE8;        // zeroed by the Server's CreateShip; nothing known reads it
        unsigned GroupNameID;    // -> m_GroupNameID
        unsigned Rank;           // Vibe::SetRank
        unsigned char UsingTradelane; // -> m_UsingTradelane
    };

    CShip();
    // Exported but has no caller in any module; delegates to the CEqObj and
    // PhySys::CController copy constructors (see Ship.cpp).
    CShip(CShip const& other);
    virtual ~CShip();

    CShip& operator=(CShip const&) = delete;

    virtual void Init(CreateParms const& parms);  // retail: init

protected:
    // Protected, as in the original.
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);
    // retail: alloc_equip
    virtual CEquip* AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype* arch,
                                bool missionFlag);

public:
    // The archetype's name id (the same body as CSimple's).
    virtual unsigned GetName() const;  // retail: get_name
    // Per-frame update of the ship.
    virtual int Update(float dt, unsigned flags) override;  // retail: update
    // Opens the bay doors. The original returns float, but its counter path leaves
    // script - stored unrounded on the x87 stack and the client adds it there, so this returns
    // double (the Server drops the result).
    double OpenBay();  // retail: open_bay
    // Notifies the ship about a target change.
    void NotifySetTarget(CShip* targetShip, bool isTarget);  // retail: notify_set_target
    // Launches the ship from a dock or base.
    void Launch(IObjRW* dockObj, CEqObj* baseObj, int dockPortIndex);  // retail: launch
    int GetStatus(char* p1, int p2) const;  // retail: get_status

    // Physics setters
    void SetThrottle(float throttleValue);  // retail: set_throttle
    void SetNudgeVec(Vector const& nudgeValue);  // retail: set_nudge_vec
    void SetStrafeDir(StrafeDir dir);  // retail: set_strafe_dir
    void SetSubTarget(unsigned short subTargetID);  // retail: set_sub_target

    // Tradelane methods
    void UseTradelane(bool useTradelane);  // retail: use_tradelane
    void StopTradelane();  // retail: stop_tradelane
    void RequestExitTradelane();  // retail: request_exit_tradelane
    void SetTradelaneSpeed(float speed);  // retail: set_tradelane_speed
    // A reference to m_FollowOffset; not const, as in the original.
    Vector const& GetFollowOffset();  // retail: get_follow_offset
    void SetFollowOffset(Vector const& offset);  // retail: set_follow_offset

    // Formation methods
    void SetFollowLeader(IObjRW* leader);  // retail: set_follow_leader
    FormationRtype RemoveFollowFollower(IObjRW* follower);  // retail: remove_follow_follower
    FormationRtype RemoveFormationFollower(IObjRW* follower);  // retail: remove_formation_follower

private:
    // Private, as in the original.
    void RecalculateFormationSpeed();  // retail: recalculate_formation_speed

public:
    IObjRW* NextEnemy();  // retail: next_enemy
    IObjRW* PreviousEnemy();  // retail: previous_enemy
    IObjRW* NextTarget(bool reverse);  // retail: next_target
    bool LeavingSystemUpdate(unsigned& leavingObjID);  // retail: leaving_system_update
    Archetype::CShipArchetype const* Shiparch() const;  // retail: shiparch

    static float const JETTISON_CLEARANCE_TIME;
    // Returns the renderable subtarget index.
    long GetRenderableSubtarget() const;  // retail: get_renderable_subtarget

    bool IsCruiseActive() const;  // retail: is_cruise_active
    bool IsUsingTradelane() const;  // retail: is_using_tradelane
    // Checks if any thrusters are active.
    bool AnyThrustersOn() const;  // retail: any_thrusters_on
    // Computes the lead fire position for the current target.
    bool GetTgtLeadFirePos(Vector& outPos) const;  // retail: get_tgt_lead_fire_pos
    // Returns the sub-target index.
    unsigned short GetSubTarget() const;  // retail: get_sub_target
    // Returns the current target.
    IObjRW* GetTarget() const;  // retail: get_target
    // Sets the current target.
    void SetTarget(IObjRW* newTarget);  // retail: set_target
    // Returns the formation follower count.
    int GetFormationFollowerCount();  // retail: get_formation_follower_count
    // Fills the array with the formation followers.
    // retail: get_formation_followers
    int GetFormationFollowers(IObjRW** const outFollowers, unsigned int maxCount);
    // Returns the follow leader.
    IObjRW* GetFollowLeader();  // retail: get_follow_leader
    // Returns the nudge direction vector.
    Vector GetNudgeVec() const;  // retail: get_nudge_vec
    // Returns the strafe direction.
    StrafeDir GetStrafeDir() const;  // retail: get_strafe_dir
    // Returns the farthest active gun range.
    bool GetFarthestActiveGunRange(float& outRange) const;  // retail: get_farthest_active_gun_range
    // Returns the cached gun statistics by reference.
    ShipGunStats const& GetGunStats() const;  // retail: get_gun_stats
    // Returns the remaining cargo hold capacity. The original returns float, but leaves
    // hold - used unrounded on the x87 stack and its callers keep it there, so this returns
    // double.
    double GetCargoHoldRemaining() const;  // retail: get_cargo_hold_remaining
    // Returns the remaining repair kit capacity.
    int GetRepairKitCapacityRemaining() const;  // retail: get_repair_kit_capacity_remaining
    // Returns the remaining shield battery capacity.
    int GetShieldBatteryCapacityRemaining() const;  // retail: get_shield_battery_capacity_remaining
    // Returns the ammo capacity for the given equipment type.
    // retail: get_ammo_capacity_remaining
    int GetAmmoCapacityRemaining(unsigned equipClassType) const;
    // Thin overload forwarding arch->GetID() to the unsigned overload.
    // retail: get_ammo_capacity_remaining
    int GetAmmoCapacityRemaining(Archetype::CEquipmentArchetype const* arch) const;
    // Returns the space available for the cargo type.
    // retail: get_space_for_cargo_type
    int GetSpaceForCargoType(Archetype::CEquipmentArchetype const* cargoArch) const;
    // Returns the pilot name string.
    wchar_t const* GetPilotName() const;  // retail: get_pilot_name
    // Returns true if the ship is launching.
    bool IsLaunching() const;  // retail: is_launching
    // Returns true if the ship is jumping.
    bool IsJumping() const;  // retail: is_jumping
    // Checks if the other object is an enemy by reputation. Not const, as in the original.
    bool IsEnemy(IObjInspect* otherInspect);  // retail: is_enemy
    // Returns the group name hash.
    unsigned GetGroupName() const;  // retail: get_group_name
    // Returns the count of enemies targeting this ship.
    int GetTargetedEnemyCount();  // retail: get_targeted_enemy_count
    // Adds the object to the formation.
    FormationRtype AddFormationFollower(IObjRW* follower);  // retail: add_formation_follower
    // Adds the object as a follow follower.
    FormationRtype AddFollowFollower(IObjRW* follower);  // retail: add_follow_follower
    // Generates the offset for a follow formation.
    // retail: generate_follow_offset
    bool GenerateFollowOffset(IObjInspect const* inspect, Transform& outOffset) const;
    // Returns the tradelane entrance ring.
    unsigned GetTradelaneEntranceRing();  // retail: get_tradelane_entrance_ring
    // Returns the tradelane exit ring.
    unsigned GetTradelaneExitRing();  // retail: get_tradelane_exit_ring
    // Returns the tradelane speed.
    float GetTradelaneSpeed();  // retail: get_tradelane_speed
    // Starts a tradelane jump.
    // retail: go_tradelane
    int GoTradelane(IObjInspect const* entranceRing, IObjInspect const* exitRing,
                     IObjRW* tradelaneObj, bool fastExit, float speed);
    // Airlocks the ship into a base at the position and orientation.
    void AirlockIn(Vector const& pos, Matrix const& orient);  // retail: airlock_in
    // Closes the bay doors.
    float CloseBay();  // retail: close_bay
    // Jumps the ship in from hyperspace.
    // retail: jump_in
    void JumpIn(IObjRW* jumpObj, Vector const& pos, Matrix const& orient, float duration);

private:
    // Collects force components for the thrust calculation. Private, as in the original.
    // retail: collect_force_components
    void CollectForceComponents(float throttle, ThrustEquipType thrustType,
                                  float& outForceX, float& outForceY) const;
    // Collects angular force components for rotation. Private, as in the original.
    // retail: collect_angular_force_components
    void CollectAngularForceComponents(unsigned axis, float throttle,
                                          float& outTorqueX, float& outTorqueY) const;

public:
    // Returns the linear drag coefficient. The original returns float, but the zone branch
    // leaves the product unrounded on the x87 stack and every caller (all in CEEngine) keeps
    // it there, so this returns double. No caller outside Common imports it.
    double GetLinearDrag() const;  // retail: get_linear_drag
    // Returns the angular drag vector.
    Vector GetAngularDrag() const;  // retail: get_angular_drag
    // Time to accelerate from fromSpeed to toSpeed at the given throttle.
    // retail: get_time_to_accelerate
    float GetTimeToAccelerate(float throttle, float fromSpeed, float toSpeed,
                                 ThrustEquipType thrustType) const;
    // Roll-axis acceleration time (3 params).
    // retail: get_time_to_accelerate_angularly
    float GetTimeToAccelerateAngularly(float throttle, float fromAngVel,
                                           float toAngVel) const;
    // Pitch/yaw acceleration time (4 params).
    // retail: get_time_to_accelerate_angularly
    float GetTimeToAccelerateAngularly(float pitchThrottle, float yawThrottle,
                                           float fromAngVel, float toAngVel) const;
    // Distance travelled in time starting at fromSpeed.
    // retail: get_distance_travelled
    float GetDistanceTravelled(float throttle, float fromSpeed, float time,
                                 ThrustEquipType thrustType) const;
    // Coasting distance from the initial speed.
    // retail: get_initial_speed_to_coast_distance
    float GetInitialSpeedToCoastDistance(float speed, bool stop) const;
    // Speed at the given throttle for the thrust type.
    float GetSpeed(float throttle, ThrustEquipType thrustType) const;  // retail: get_speed
    // Throttle needed for the desired speed.
    // retail: get_projected_throttle
    float GetProjectedThrottle(float speed, ThrustEquipType thrustType) const;
    // Projected throttle in the XY plane.
    float GetProjectedAxisThrottleXY(float speed) const;  // retail: get_projected_axis_throttle_XY
    // Projected throttle on the Z axis.
    float GetProjectedAxisThrottleZ(float speed) const;  // retail: get_projected_axis_throttle_Z
    // Angular speed in the XY plane.
    // retail: get_angular_speed_XY
    float GetAngularSpeedXY(float maxRollRate, float maxPitchRate) const;
    // Angular speed around the Z axis.
    float GetAngularSpeedZ(float maxYawRate) const;  // retail: get_angular_speed_Z
    // Roll-axis angular distance travelled (3 params).
    // retail: get_angular_distance_travelled
    float GetAngularDistanceTravelled(float throttle, float fromAngVel,
                                         float time) const;
    // Pitch/yaw angular distance travelled (4 params).
    // retail: get_angular_distance_travelled
    float GetAngularDistanceTravelled(float pitchThrottle, float yawThrottle,
                                         float fromAngVel, float time) const;
    // Returns the maximum bank angle.
    float GetMaxBankAngle() const;  // retail: get_max_bank_angle
    // Returns the thrust power ratio.
    float GetThrustPowerRatio() const;  // retail: get_thrust_power_ratio
    // Verifies that the current target is valid.
    void VerifyTarget();
    // Lead fire position for a specific target.
    // retail: get_tgt_lead_fire_pos
    bool GetTgtLeadFirePos(IObjInspect const* targetInspect, Vector& outPos) const;
    // Checks the formation follower status over time.
    bool CheckFormationFollowerStatus(float dt);  // retail: check_formation_follower_status
    // Flushes all animations.
    virtual void FlushAnimations();  // retail: flush_animations
    // Disables the steering controllers.
    virtual void DisableControllers();  // retail: disable_controllers
    // Enables the steering controllers.
    virtual void EnableControllers();  // retail: enable_controllers

private:
    // Internal acceleration time helper.
    // retail: get_time_to_accelerate
    float GetTimeToAccelerate(float forceOverMass, float mass, float drag,
                                 float fromSpeed, float toSpeed) const;
    // Internal distance travelled helper.
    // retail: get_distance_travelled
    float GetDistanceTravelled(float forceOverMass, float mass, float drag,
                                 float fromSpeed, float time) const;
    // Internal coast distance helper: (speed / mass) * drag with speed > 0, mass >= 0,
    // drag >= 0.01f: the tests of the public overload, which computes (drag / mass) * speed
    // from the ship's own mass and drag. Nothing but the export calls it.
    // retail: get_initial_speed_to_coast_distance
    float GetInitialSpeedToCoastDistance(float speed, float mass, float drag) const;
    // Does nothing: CShip's own PhySys controller exerts no force; its equipment controllers
    // (CEEngine, CEThruster, CSteering, ...) do. Private, as in the original.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

public:
    // Field access. The ones with an original name are inline in the original too.
    bool IsPlayer() const { return m_IsPlayer != 0; }  // retail: is_player
    // The member m_BayState hides the enum inside CShip, hence the elaborated type specifier.
    enum BayState GetBayState() const { return (enum BayState)m_BayState; }  // retail: get_bay_state
    float GetThrottle() const { return m_Throttle; }  // retail: get_throttle
    Vector const& GetAxisThrottle() const { return m_Steering.GetAxisThrottle(); }  // retail: get_axis_throttle
    void SetAxisThrottle(Vector const& axisThrottleValue) { m_Steering.SetAxisThrottle(axisThrottleValue); }  // retail: set_axis_throttle
    float GetThrustPower() const { return m_ThrustPower; }  // retail: get_thrust_power
    void SetThrustPower(float power) { m_ThrustPower = power; }  // retail: set_thrust_power
    float GetMaxThrustPower() const { return m_MaxThrustPower; }  // retail: get_max_thrust_power
    void SetAngularDragFactor(float factor) { m_AngularDragFactor = factor; }  // retail: set_angular_drag_factor
    void SetGunStatsDirty() { m_GunStatsDirty = 1; }  // retail: set_gun_stats_dirty

    // The stored id; GetGroupName falls back to the vibe's affiliation when it is 0.
    unsigned GetGroupNameID() const { return m_GroupNameID; }

    ObjRWWatcher const& GetFormationLeader() const { return m_FormationLeader; }
    // Inline, defined in IObjInspectImpl.h after IObjRW (the conversion needs the complete type).
    void SetFormationLeader(IObjRW* leader);
    // Slot lists: a removed follower leaves a cleared watcher behind; readers skip null owners.
    std::vector<ObjRWWatcher> const& GetFormationFollowerSlots() const { return m_FormationFollowers; }
    std::vector<ObjRWWatcher> const& GetFollowFollowerSlots() const { return m_FollowFollowers; }

    bool HasJumpedOut() const { return m_JumpedOut != 0; }
    void SetJumpedOut(bool jumpedOut) { m_JumpedOut = jumpedOut; }
    CSolar* GetAtmosphereSolar() const { return m_AtmosphereSolar; }

    // CShip is smaller than the original's: the PhySys::CController base and the three
    // controllers embedded below each leave out an unused field of the original.
    //
    // The multiplayer group id; not part of PhySys::CController. The Server's
    // CPlayerGroup::AddMember / DelMember and ship creation and the client's MISCOBJUPDATE
    // write it. Readers compare two player ships' values (equal and non-zero -> same group).
    unsigned GroupID;
private:
    // The formation leader. The copy constructor builds it from the other ship's leader, and
    // GetFormationLeader returns the watched IObjRW. Writers outside Common go through
    // BaseWatcher::Set.
    ObjRWWatcher m_FormationLeader;
public:
    Vector FormationOffset;          // GetFormationOffset (IObjInspectImpl)
private:
    // The slowest formation follower's speed at throttle 1 (1.0e8f when there is none),
    // written only by RecalculateFormationSpeed and the add / remove follower paths. The
    // constructor stores 0.
    float m_FormationSpeed;
    // The constructor reserves 16 in each of the two follower lists. Formation followers come
    // and go through AddFormationFollower / RemoveFormationFollower, follow followers through
    // AddFollowFollower / RemoveFollowFollower. Removing never erases: the slot's watcher is
    // cleared, and the next add reuses the first cleared slot. Readers skip slots whose owner
    // is null.
    std::vector<ObjRWWatcher> m_FormationFollowers;
    ObjRWWatcher m_FollowLeader;                       // SetFollowLeader / GetFollowLeader
    Vector m_FollowOffset;              // SetFollowOffset / GetFollowOffset
    std::vector<ObjRWWatcher> m_FollowFollowers;
    // The ships that currently target this one, maintained by NotifySetTarget from the
    // targeting ship's SetTarget / Update; the constructor reserves 16.
    std::vector<SimpleWatcher> m_Targeters;
    // Set when a non-player ship has finished jumping out in single player. Common only zeroes
    // and copies it. The client sets it when the ship's "JumpOut" action completes; the Server
    // clears it on the single-player jump path, and its death handling removes a ship with the
    // flag set at once instead of running the death timer.
    unsigned char m_JumpedOut;
    // The CSolar whose atmosphere this ship is inside, or null; CShip::Update rewrites it every
    // frame.
    CSolar* m_AtmosphereSolar;
    // The name id GetGroupName returns when non-zero (else the vibe's affiliation name); set
    // from CreateParms::GroupNameID by Init.
    unsigned m_GroupNameID;
    ObjRWWatcher m_Target;             // GetTarget / SetTarget
    unsigned short m_SubTargetIndex;    // SetSubTarget / GetRenderableSubtarget
    AnimScriptRef m_BayAnim;           // bay door animation script, -1 = none
    CSteering m_Steering;
    CNudgeEngine m_NudgeEngine;
    CStrafeEngine m_StrafeEngine;
    float m_Throttle;                   // GetThrottle; AirlockIn sets 1.0f
    float m_ThrustPower;                // GetThrustPower / SetThrustPower; drained by thrusters and strafe
    float m_MaxThrustPower;             // GetMaxThrustPower: sum of the power plants' thrust capacity
    int m_BayDoorCounter;               // counted down by CloseBay
    int m_BayState;                     // a BayState, tested by CloseBay
    ActionDB m_Actions;
    float m_TradelaneSpeed;             // GetTradelaneSpeed (while IsUsingTradelane)
    unsigned char m_UsingTradelane;    // IsUsingTradelane flag
    unsigned char m_IsPlayer;          // OwnerPlayer != 0
    float m_AngularDragFactor;          // starts at 1.0f
    mutable unsigned char m_GunStatsDirty; // GetGunStats recomputes while set (mutable for the const method)
    // The cached gun stats; GetGunStats returns a reference to them.
    mutable ShipGunStats m_GunStats;
};
