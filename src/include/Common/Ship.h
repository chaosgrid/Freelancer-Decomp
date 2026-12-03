// CShip, the ship object, and ShipGunStats, the summary of its guns.
//
// Retail: Common.dll, class CShip.

#pragma once

#include "Common/ActionDB.h"
#include "Common/EqObj.h"
#include "Common/Steering.h"
#include "Common/StrafeDir.h"

// CShip::get_gun_stats return structure (code at 0x514f0/0x514b0/0x51290).
// Retail traverses EQUIP_TYPE_GUN equips and reads each Archetype::Gun through an ICF-folded
// "return this->Arch" accessor (shared with CEArmor::ArmorArch and
// CECounterMeasureDropper::CounterMeasureArch). Guns whose munition Seeker == 0 accumulate into m_ActiveGunCount / m_AvgMuzzleVelocity /
// m_MaxMunitionRange below; seeker guns (missiles/torpedoes, Munition::Seeker != 0) accumulate
// into m_ActiveMissileCount / m_MaxActiveMissileRange instead.
struct COMMON_API ShipGunStats
{
    // .text:06287ae0 (ordinal 439): stores 0 into all five dwords +0x00..+0x10. Retail
    // inlines it into CShip's ctor as the m_GunStats member construction (.text:062b07c9-062b07d8,
    // EH state 0xf).
    ShipGunStats()
        : m_ActiveGunCount(0)
        , m_AvgMuzzleVelocity(0.0f)
        , m_MaxMunitionRange(0.0f)
        , m_ActiveMissileCount(0)
        , m_MaxActiveMissileRange(0.0f)
    {
    }

    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    ShipGunStats& operator=(ShipGunStats const&) = default;

    int m_ActiveGunCount;           // +0x00
    float m_AvgMuzzleVelocity;      // +0x04  sum of Launcher::m_MuzzleVelocity over active guns, averaged
    float m_MaxMunitionRange;       // +0x08  farthest active non-seeker gun's CEGun::GetMunitionRange()
    int m_ActiveMissileCount;       // +0x0c  active seeker (missile/torpedo) guns
    float m_MaxActiveMissileRange;  // +0x10  farthest active seeker gun's CEGun::GetMunitionRange()

    // Listing 0x27b00: zeroes all five fields (same body as the default ctor at 0x27ae0).
    void Clear()  // retail: clear
    {
        m_ActiveGunCount = 0;
        m_AvgMuzzleVelocity = 0.0f;
        m_MaxMunitionRange = 0.0f;
        m_ActiveMissileCount = 0;
        m_MaxActiveMissileRange = 0.0f;
    }
};

static_assert(sizeof(ShipGunStats) == 0x14, "ShipGunStats sizeof 0x14");

// AnimScriptRef (CShip::m_BayAnim, CSolar +0x1c0 / +0x1cc) is declared in Equip.h,
// next to its third owner CEInternalFX.

struct COMMON_API CShip : public CEqObj, public PhySys::CController
{
public:
    // CShip::CreateParms extends CEqObj (init 0x52690).
    struct CreateParms : CEqObj::CreateParms
    {
        // Retail offsets; the base's std::list makes the port's own offsets differ.
        // Retail +0xe4 is neither written by Server's CreateShip nor read by CShip::init.
        unsigned fieldE8;        // retail +0xe8  zeroed by CreateShip (.text:06d0aa50), read by nothing known
        unsigned groupNameID;    // retail +0xec → m_GroupNameID
        unsigned rank;           // retail +0xf0  Vibe::SetRank
        unsigned char usingTradelane; // retail +0xf4 → m_UsingTradelane
    };

    CShip();
    // 0x06287bb0. Exported (dllexport class) but has no caller in any module; delegates to
    // the CEqObj/PhySys::Controller copy ctors (see Ship.cpp).
    CShip(CShip const& other);
    virtual ~CShip();

    CShip& operator=(CShip const&) = delete;

    virtual void Init(CreateParms const& parms);  // retail: init

protected:
    // Retail: ?init_physics@CShip@@MAE... and ?alloc_equip@CShip@@MAE... (protected virtual).
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);
    // retail: alloc_equip
    virtual CEquip* AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype* arch,
                                bool missionFlag);

public:
    // Listing 0x55f70 (shared with CSimple). Returns archetype nickname ID.
    virtual unsigned GetName() const;  // retail: get_name
    // Listing 0x50e30. Main game loop update for ships.
    virtual int Update(float dt, unsigned flags) override;  // retail: update
    // .text:062b2aa0. Opens ship bay doors. Retail ?open_bay@CShip@@QAEMXZ returns float, but
    // its counter path leaves Script - Stored unrounded in ST0 and freelancer.exe 005468b4
    // adds it on the FPU, so the port returns double (Server drops the result).
    double OpenBay();  // retail: open_bay
    // Listing 0x524d0. Notifies ship about target change.
    void NotifySetTarget(CShip* targetShip, bool isTarget);  // retail: notify_set_target
    // Listing 0x52a20. Launches ship from dock/base.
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
    // .text:062b4f00: `LEA EAX,[this+0x1e8]; RET` (retail offset) -- a reference to
    // m_FollowOffset, and not const (?get_follow_offset@CShip@@QAEABVVector@@XZ).
    Vector const& GetFollowOffset();  // retail: get_follow_offset
    void SetFollowOffset(Vector const& offset);  // retail: set_follow_offset

    // Formation methods
    void SetFollowLeader(IObjRW* leader);  // retail: set_follow_leader
    FormationRtype RemoveFollowFollower(IObjRW* follower);  // retail: remove_follow_follower
    FormationRtype RemoveFormationFollower(IObjRW* follower);  // retail: remove_formation_follower

private:
    // Retail: ?recalculate_formation_speed@CShip@@AAEXXZ (A = private).
    void RecalculateFormationSpeed();  // retail: recalculate_formation_speed

public:
    IObjRW* NextEnemy();  // retail: next_enemy
    IObjRW* PreviousEnemy();  // retail: previous_enemy
    IObjRW* NextTarget(bool reverse);  // retail: next_target
    bool LeavingSystemUpdate(unsigned& leavingObjID);  // retail: leaving_system_update
    Archetype::CShipArchetype const* Shiparch() const;  // retail: shiparch

    static float const JETTISON_CLEARANCE_TIME;
    // Listing 0x52310. Returns renderable subtarget index.
    long GetRenderableSubtarget() const;  // retail: get_renderable_subtarget

    bool IsCruiseActive() const;  // retail: is_cruise_active
    bool IsUsingTradelane() const;  // retail: is_using_tradelane
    // Listing 0x51660. Checks if any thrusters are active.
    bool AnyThrustersOn() const;  // retail: any_thrusters_on
    // Listing 0x51480. Computes lead fire position for current target.
    bool GetTgtLeadFirePos(Vector& outPos) const;  // retail: get_tgt_lead_fire_pos
    // Listing 0x52300. Returns sub-target index.
    unsigned short GetSubTarget() const;  // retail: get_sub_target
    // Listing 0x523c0. Returns current target IObjRW pointer.
    IObjRW* GetTarget() const;  // retail: get_target
    // Listing 0x523e0. Sets current target.
    void SetTarget(IObjRW* newTarget);  // retail: set_target
    // Listing 0x54a90. Returns formation follower count.
    int GetFormationFollowerCount();  // retail: get_formation_follower_count
    // Listing 0x54ac0. Fills array with formation followers.
    // retail: get_formation_followers
    int GetFormationFollowers(IObjRW** const outFollowers, unsigned int maxCount);
    // Listing 0x54ee0. Returns follow leader IObjRW pointer.
    IObjRW* GetFollowLeader();  // retail: get_follow_leader
    // Listing 0x51700. Returns nudge direction vector.
    Vector GetNudgeVec() const;  // retail: get_nudge_vec
    // Listing 0x51740. Returns strafe direction enum.
    StrafeDir GetStrafeDir() const;  // retail: get_strafe_dir
    // Listing 0x514b0. Returns farthest active gun range.
    bool GetFarthestActiveGunRange(float& outRange) const;  // retail: get_farthest_active_gun_range
    // Listing 0x514f0. Returns the cached gun statistics by reference
    // (?get_gun_stats@CShip@@QBEABUShipGunStats@@XZ).
    ShipGunStats const& GetGunStats() const;  // retail: get_gun_stats
    // Listing 0x53040. Returns remaining cargo hold capacity.
    // .text:062b3040. Retail ?get_cargo_hold_remaining@CShip@@QBEMXZ returns float, but leaves
    // Hold - Used unrounded in ST0 and its consumers (Common 0629e59d / 062ce8e8 / 062cebe2,
    // freelancer.exe 004c230d.., Server 06cf9728) keep it on the FPU, so the port returns double.
    double GetCargoHoldRemaining() const;  // retail: get_cargo_hold_remaining
    // Listing 0x530f0. Returns remaining repair kit capacity.
    int GetRepairKitCapacityRemaining() const;  // retail: get_repair_kit_capacity_remaining
    // Listing 0x53180. Returns remaining shield battery capacity.
    int GetShieldBatteryCapacityRemaining() const;  // retail: get_shield_battery_capacity_remaining
    // Listing 0x53220. Returns ammo capacity for given equipment type.
    // retail: get_ammo_capacity_remaining
    int GetAmmoCapacityRemaining(unsigned equipClassType) const;
    // 0x062b3210: thin overload forwarding Arch->get_id() to the unsigned overload.
    // retail: get_ammo_capacity_remaining
    int GetAmmoCapacityRemaining(Archetype::CEquipmentArchetype const* arch) const;
    // Listing 0x532e0. Returns space available for cargo type.
    // retail: get_space_for_cargo_type
    int GetSpaceForCargoType(Archetype::CEquipmentArchetype const* cargoArch) const;
    // Listing 0x53630. Returns pilot name string (retail ?get_pilot_name@CShip@@QBEPBGXZ,
    // G = VC6 wchar_t).
    wchar_t const* GetPilotName() const;  // retail: get_pilot_name
    // Listing 0x51a00. Returns true if ship is launching.
    bool IsLaunching() const;  // retail: is_launching
    // Listing 0x51a20. Returns true if ship is jumping.
    bool IsJumping() const;  // retail: is_jumping
    // Listing 0x51b70. Checks if other object is enemy based on reputation. Retail's is NOT
    // const (?is_enemy@CShip@@QAE_NPAUIObjInspect@@@Z).
    bool IsEnemy(IObjInspect* otherInspect);  // retail: is_enemy
    // Listing 0x52640. Returns group name hash.
    unsigned GetGroupName() const;  // retail: get_group_name
    // Listing 0x524a0. Returns count of enemies targeting this ship.
    int GetTargetedEnemyCount();  // retail: get_targeted_enemy_count
    // Listing 0x54810. Adds object to formation.
    FormationRtype AddFormationFollower(IObjRW* follower);  // retail: add_formation_follower
    // Listing 0x54d10. Adds object as follow follower.
    FormationRtype AddFollowFollower(IObjRW* follower);  // retail: add_follow_follower
    // Listing 0x54f10. Generates offset for follow formation.
    // retail: generate_follow_offset
    bool GenerateFollowOffset(IObjInspect const* inspect, Transform& outOffset) const;
    // Listing 0x51810. Returns tradelane entrance ring.
    unsigned GetTradelaneEntranceRing();  // retail: get_tradelane_entrance_ring
    // Listing 0x51840. Returns tradelane exit ring.
    unsigned GetTradelaneExitRing();  // retail: get_tradelane_exit_ring
    // Listing 0x517c0. Returns tradelane speed.
    float GetTradelaneSpeed();  // retail: get_tradelane_speed
    // Listing 0x51960. Initiates tradelane jump.
    // retail: go_tradelane
    int GoTradelane(IObjInspect const* entranceRing, IObjInspect const* exitRing,
                     IObjRW* tradelaneObj, bool fastExit, float speed);
    // Listing 0x52ff0. Airlocks ship into base at position/orientation.
    void AirlockIn(Vector const& pos, Matrix const& orient);  // retail: airlock_in
    // Listing 0x52c10. Closes bay doors.
    float CloseBay();  // retail: close_bay
    // Listing 0x52d40. Jumps ship in from hyperspace.
    // retail: jump_in
    void JumpIn(IObjRW* jumpObj, Vector const& pos, Matrix const& orient, float duration);

private:
    // Listing 0x54540. Collects force components for thrust calculation. Retail:
    // ?collect_force_components@CShip@@ABEXMW4ThrustEquipType@IObject@@AAM1@Z (private).
    // retail: collect_force_components
    void CollectForceComponents(float throttle, ThrustEquipType thrustType,
                                  float& outForceX, float& outForceY) const;
    // Listing 0x54700. Collects angular force components for rotation (private in retail).
    // retail: collect_angular_force_components
    void CollectAngularForceComponents(unsigned axis, float throttle,
                                          float& outTorqueX, float& outTorqueY) const;

public:
    // Listing 0x53730. Returns linear drag coefficient. Retail ?get_linear_drag@CShip@@QBEMXZ
    // returns float, but the zone branch leaves the product unrounded in ST0 and every caller
    // (CEEngine 062962fd / 0629640c / 06296505, all in Common) keeps it on the FPU, so the
    // port returns double. No caller outside Common imports it.
    double GetLinearDrag() const;  // retail: get_linear_drag
    // Listing 0x537b0. Returns angular drag vector.
    Vector GetAngularDrag() const;  // retail: get_angular_drag
    // .text:062b37f0. Time to accelerate from FromSpeed to ToSpeed at the given throttle.
    // retail: get_time_to_accelerate
    float GetTimeToAccelerate(float throttle, float fromSpeed, float toSpeed,
                                 ThrustEquipType thrustType) const;
    // .text:062b3db0. Roll-axis acceleration time (3 params).
    // retail: get_time_to_accelerate_angularly
    float GetTimeToAccelerateAngularly(float throttle, float fromAngVel,
                                           float toAngVel) const;
    // .text:062b3ce0. Pitch/yaw acceleration time (4 params).
    // retail: get_time_to_accelerate_angularly
    float GetTimeToAccelerateAngularly(float pitchThrottle, float yawThrottle,
                                           float fromAngVel, float toAngVel) const;
    // .text:062b3900. Distance travelled in Time starting at FromSpeed.
    // retail: get_distance_travelled
    float GetDistanceTravelled(float throttle, float fromSpeed, float time,
                                 ThrustEquipType thrustType) const;
    // Listing 0x53aa0. Coasting distance from initial speed.
    // retail: get_initial_speed_to_coast_distance
    float GetInitialSpeedToCoastDistance(float speed, bool stop) const;
    // Listing 0x53c30. Speed at given throttle for thrust type.
    float GetSpeed(float throttle, ThrustEquipType thrustType) const;  // retail: get_speed
    // Listing 0x53b70. Throttle needed for desired speed.
    // retail: get_projected_throttle
    float GetProjectedThrottle(float speed, ThrustEquipType thrustType) const;
    // Listing 0x540e0. Projected throttle in XY plane.
    float GetProjectedAxisThrottleXY(float speed) const;  // retail: get_projected_axis_throttle_XY
    // Listing 0x541b0. Projected throttle in Z axis.
    float GetProjectedAxisThrottleZ(float speed) const;  // retail: get_projected_axis_throttle_Z
    // Listing 0x54250. Angular speed in XY plane.
    // retail: get_angular_speed_XY
    float GetAngularSpeedXY(float maxRollRate, float maxPitchRate) const;
    // Listing 0x542c0. Angular speed around Z axis.
    float GetAngularSpeedZ(float maxYawRate) const;  // retail: get_angular_speed_Z
    // .text:062b3fb0. Roll-axis angular distance travelled (3 params).
    // retail: get_angular_distance_travelled
    float GetAngularDistanceTravelled(float throttle, float fromAngVel,
                                         float time) const;
    // .text:062b3e40. Pitch/yaw angular distance travelled (4 params).
    // retail: get_angular_distance_travelled
    float GetAngularDistanceTravelled(float pitchThrottle, float yawThrottle,
                                         float fromAngVel, float time) const;
    // Listing 0x27ba0. Returns maximum bank angle.
    float GetMaxBankAngle() const;  // retail: get_max_bank_angle
    // Listing 0x28270. Returns thrust power ratio.
    float GetThrustPowerRatio() const;  // retail: get_thrust_power_ratio
    // Listing 0x51190. Verifies current target is valid.
    void VerifyTarget();
    // Listing 0x51290. Lead fire position for specific target.
    // retail: get_tgt_lead_fire_pos
    bool GetTgtLeadFirePos(IObjInspect const* targetInspect, Vector& outPos) const;
    // Listing 0x54bf0. Checks formation follower status over time.
    bool CheckFormationFollowerStatus(float dt);  // retail: check_formation_follower_status
    // Listing 0x50dd0. Flushes all animations.
    virtual void FlushAnimations();  // retail: flush_animations
    // Listing 0x50d30. Disables steering controllers.
    virtual void DisableControllers();  // retail: disable_controllers
    // Listing 0x50d80. Enables steering controllers.
    virtual void EnableControllers();  // retail: enable_controllers

private:
    // .text:062b42f0. Internal acceleration time helper.
    // retail: get_time_to_accelerate
    float GetTimeToAccelerate(float forceOverMass, float mass, float drag,
                                 float fromSpeed, float toSpeed) const;
    // .text:062b4440. Internal distance travelled helper.
    // retail: get_distance_travelled
    float GetDistanceTravelled(float forceOverMass, float mass, float drag,
                                 float fromSpeed, float time) const;
    // .text:062b44f0. Internal coast distance helper: (A / B) * C with A > 0, B >= 0,
    // C >= 0.01f (meaning of B/C not established -- no retail caller besides the export).
    // retail: get_initial_speed_to_coast_distance
    float GetInitialSpeedToCoastDistance(float a, float b, float c) const;
    // .text:0628f050 (ordinal 2445, ?do_simulation_controller@CShip@@EAEXPAVIVP_Event_Sim@@
    // PAV?$IVP_U_Vector@VIVP_Core@@@@@Z -- E = private virtual): slot 4 of CShip's
    // PhySys::Controller table (.rdata:0639c01c). The body is a bare `RET 0x8` (ICF-folded
    // with JustifyNode::Execute and many other two-argument no-ops): CShip's own controller
    // exerts nothing; its equipment controllers (CEEngine, CEThruster, CSteering, ...) do.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

public:
    // Field access. The retail-named ones are inline in the original too (their exported
    // copies sit among the emitted inline members, .text:06287b40..062882a0).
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

    unsigned GetGroupID() const { return m_GroupID; }
    void SetGroupID(unsigned groupID) { m_GroupID = groupID; }
    // The stored id; GetGroupName falls back to the vibe's affiliation when it is 0.
    unsigned GetGroupNameID() const { return m_GroupNameID; }

    ObjRWWatcher const& GetFormationLeader() const { return m_FormationLeader; }
    // Inline, defined in IObjInspectImpl.h after IObjRW (the conversion needs the complete type).
    void SetFormationLeader(IObjRW* leader);
    Vector const& GetFormationOffset() const { return m_FormationOffset; }
    void SetFormationOffset(Vector const& offset) { m_FormationOffset = offset; }
    // Slot lists: a removed follower leaves a cleared watcher behind; readers skip null owners.
    std::vector<ObjRWWatcher> const& GetFormationFollowerSlots() const { return m_FormationFollowers; }
    std::vector<ObjRWWatcher> const& GetFollowFollowerSlots() const { return m_FollowFollowers; }

    bool HasJumpedOut() const { return m_JumpedOut != 0; }
    void SetJumpedOut(bool jumpedOut) { m_JumpedOut = jumpedOut; }
    CSolar* GetAtmosphereSolar() const { return m_AtmosphereSolar; }

private:
    struct LayoutCheck;  // the offset static_asserts after the class

    // The offsets below are the port's. Its PhySys::CController base (+0x1a4) and the three
    // controllers embedded below are each 4 bytes smaller than retail's (CController leaves out
    // retail's unused +0x0c), so the members sit 4 lower than retail's up to m_Steering, 8 lower
    // for m_NudgeEngine, 12 for m_StrafeEngine and 16 from m_Throttle on (retail sizeof 0x2dc).
    //
    // +0x1b0: the multiplayer group id. Not part of PhySys::Controller (that ctor runs on +0x1a4
    // at 0x062b06a8; +0x1b0 is zeroed separately at 0x062b06ad, copied by the copy ctor at
    // 0x06287d4b). Writers: Server CPlayerGroup::AddMember / DelMember (0x06d5b8a5 /
    // 0x06d5bb1b), the server's ship creation (0x06d0acc3), the client's IClient slot 113
    // (MISCOBJUPDATE 0x0009, 0x0053e2b0). Readers compare two player ships' values: Common
    // 0x062cb7a2, freelancer.exe 0x0045a4e0 / 0x004d0250 / 0x004d0470 / 0x004d3fd0 (equal and
    // non-zero -> same group).
    unsigned m_GroupID;
    // +0x1b4 .. +0x1bb: a BaseWatcher on the leader's Watchable (IObjRW+8) -- Watched at +0x1b4,
    // Next at +0x1b8. ctor 0x062b06b3/b9 zeroes both, the copy ctor builds it from the other
    // ship's leader (0x06287d57..86 set_pointer), the dtor releases it (0x062b0be0..fe),
    // get_formation_leader returns Watched - 8 (0x062c030d). Writers outside Common go through
    // BaseWatcher::set (Server 0x06d029e5, freelancer.exe 0x00547182 -- the inline compare +
    // set_pointer).
    ObjRWWatcher m_FormationLeader;    // +0x1b4
    Vector m_FormationOffset;          // +0x1bc  get_formation_offset (IObjInspectImpl @ 0x602B0)
    // +0x1c8: the slowest formation follower's speed at throttle 1 (1.0e8f, 0x4cbebc20, when
    // there is none), written only by recalculate_formation_speed and the add / remove follower paths.
    // The ctor stores 0 (.text:062b06c9).
    float m_FormationSpeed;
    // +0x1cc / +0x1f0: VC6 std::vector<ObjRWWatcher> (allocator byte, _First, _Last, _End), the
    // ctor reserves 16 in each (.text:062b0839..062b0906, 062b0909..062b0989). Formation
    // followers come and go through add_ / remove_formation_follower, follow followers through
    // add_ / remove_follow_follower. Removing never erases: the slot's watcher is cleared, and
    // the next add reuses the first cleared slot. Readers skip slots whose owner is null.
    std::vector<ObjRWWatcher> m_FormationFollowers;   // +0x1cc .. +0x1db
    ObjRWWatcher m_FollowLeader;                       // +0x1dc  set_ / get_follow_leader
    Vector m_FollowOffset;              // +0x1e4  set_follow_offset / get_follow_offset (3 floats)
    std::vector<ObjRWWatcher> m_FollowFollowers;      // +0x1f0 .. +0x1ff
    // +0x200: VC6 std::vector<SimpleWatcher> of the ships that currently target this one,
    // maintained by notify_set_target from the targeting ship's set_target / update; reserved
    // to 16 by the ctor (FUN_062b5100, .text:062b0994).
    std::vector<SimpleWatcher> m_Targeters;            // +0x200 .. +0x20f
    // +0x210: set when a non-player ship has finished jumping out in single player.
    // Common only zeroes (.text:062b0718) and copies it. freelancer.exe sets it to 1 when the
    // ship's "JumpOut" action completes (.text:00543978); Server.dll clears it on the single-
    // player jump path (.text:06d0cb27), and its death arm (.text:06d014d8) removes a ship with
    // the flag set at once instead of running the death timer.
    unsigned char m_JumpedOut;         // (+0x211 .. +0x213: padding)
    // +0x214: the CSolar whose atmosphere this ship is inside, or null; CShip::update rewrites
    // it every frame (.text:062b1005 / 062b10d1).
    CSolar* m_AtmosphereSolar;
    // +0x218: the name id get_group_name returns when non-zero (else the vibe's affiliation
    // name); set from CreateParms retail +0xec by init (.text:062b26a3).
    unsigned m_GroupNameID;
    ObjRWWatcher m_Target;             // +0x21c  get_target / set_target
    unsigned short m_SubTargetIndex;    // +0x224  set_sub_target/get_renderable_subtarget (+0x226: padding)
    AnimScriptRef m_BayAnim;           // +0x228  bay door animation script, -1 = none
    CSteering m_Steering;               // +0x22c (0x24 bytes, 0x22c..0x24f)
    CNudgeEngine m_NudgeEngine;         // +0x250 (0x24 bytes, 0x250..0x273)
    CStrafeEngine m_StrafeEngine;       // +0x274 (0x18 bytes, 0x274..0x28b)
    float m_Throttle;                   // +0x28c  get_throttle / airlock_in (=1.0f)
    float m_ThrustPower;                // +0x290  get/set_thrust_power; drained by thrusters and strafe
    float m_MaxThrustPower;             // +0x294  get_max_thrust_power: sum of power plants' m_ThrustCapacity
    int m_BayDoorCounter;               // +0x298  close_bay (DEC)
    int m_BayState;                     // +0x29c  close_bay (CMP 2,3)
    ActionDB m_Actions;                 // +0x2a0  (0x08 bytes, 0x2a0..0x2a7)
    float m_TradelaneSpeed;             // +0x2a8  get_tradelane_speed (when is_using_tradelane)
    unsigned char m_UsingTradelane;    // +0x2ac  is_using_tradelane flag
    unsigned char m_IsPlayer;          // +0x2ad  (OwnerPlayer != 0) (+0x2ae: padding)
    float m_AngularDragFactor;          // +0x2b0  1.0f (angular drag factor)
    mutable unsigned char m_GunStatsDirty; // +0x2b4  get_gun_stats flag (mutable for const method) (+0x2b5: padding)
    // ShipGunStats cached at +0x2b8..+0x2cb; get_gun_stats returns a reference to it
    // (?get_gun_stats@CShip@@QBEABUShipGunStats@@XZ).
    mutable ShipGunStats m_GunStats;    // +0x2b8
};

struct CShip::LayoutCheck
{
    static_assert(offsetof(CShip, m_GroupID) == 0x1b0, "CShip GroupId +0x1b0");
    static_assert(offsetof(CShip, m_FormationLeader) == 0x1b4, "CShip+0x1b4 formation leader");
    static_assert(offsetof(CShip, m_FormationOffset) == 0x1bc, "CShip+0x1bc formation offset");
    static_assert(offsetof(CShip, m_FormationSpeed) == 0x1c8, "CShip+0x1c8 formation speed");
    static_assert(offsetof(CShip, m_FormationFollowers) == 0x1cc, "CShip+0x1cc formation followers");
    static_assert(offsetof(CShip, m_FollowLeader) == 0x1dc, "CShip+0x1dc follow leader");
    static_assert(offsetof(CShip, m_FollowFollowers) == 0x1f0, "CShip+0x1f0 follow followers");
    static_assert(offsetof(CShip, m_Targeters) == 0x200, "CShip+0x200 targeters");
    static_assert(offsetof(CShip, m_JumpedOut) == 0x210, "CShip+0x210 jumped-out flag");
    static_assert(offsetof(CShip, m_AtmosphereSolar) == 0x214, "CShip+0x214 atmosphere solar");
    static_assert(offsetof(CShip, m_GroupNameID) == 0x218, "CShip+0x218");
    static_assert(offsetof(CShip, m_Target) == 0x21c, "CShip+0x21c target");
    static_assert(offsetof(CShip, m_SubTargetIndex) == 0x224, "CShip+0x224 sub target");
    static_assert(offsetof(CShip, m_BayAnim) == 0x228, "CShip+0x228 anim");
    static_assert(offsetof(CShip, m_Steering) == 0x22c, "CShip+0x22c Steering");
    static_assert(offsetof(CShip, m_NudgeEngine) == 0x250, "CShip+0x250 NudgeEngine");
    static_assert(offsetof(CShip, m_StrafeEngine) == 0x274, "CShip+0x274 StrafeEngine");
    static_assert(offsetof(CShip, m_Throttle) == 0x28c, "CShip+0x28c Throttle");
    static_assert(offsetof(CShip, m_ThrustPower) == 0x290, "CShip+0x290");
    static_assert(offsetof(CShip, m_MaxThrustPower) == 0x294, "CShip+0x294");
    static_assert(offsetof(CShip, m_Actions) == 0x2a0, "CShip+0x2a0 Actions");
    static_assert(offsetof(CShip, m_TradelaneSpeed) == 0x2a8, "CShip+0x2a8 TradelaneSpeed");
    static_assert(offsetof(CShip, m_UsingTradelane) == 0x2ac, "CShip+0x2ac");
    static_assert(offsetof(CShip, m_IsPlayer) == 0x2ad, "CShip+0x2ad player flag");
    static_assert(offsetof(CShip, m_AngularDragFactor) == 0x2b0, "CShip+0x2b0 angular drag factor");
    static_assert(offsetof(CShip, m_GunStatsDirty) == 0x2b4, "CShip+0x2b4 GunStatsDirty");
    static_assert(offsetof(CShip, m_GunStats) == 0x2b8, "CShip+0x2b8 GunStats");
};
static_assert(sizeof(CShip) == 0x2cc, "CShip sizeof 0x2cc (retail 0x2dc)");
