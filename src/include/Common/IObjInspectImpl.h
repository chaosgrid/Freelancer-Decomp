// The object interfaces of Common.dll: IObjAffect, IObjRW and their implementation
// IObjInspectImpl; it also gathers IObjInspect.h (IObjInspect) and SystemManager.h, which
// brings TargetManager.h and IBehaviorManager.h.
//
// IObjInspect is the read side through which the AI and the HUD look at an object, IObjAffect the
// write side (requests and events), IObjRW both. IBehaviorManager owns a ship's behaviors and
// SystemManager (SystemManager.h) is its AI core.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"

#include "Object.h"
#include "Equip.h"
// SystemManager.h includes this header back, so when this header is read first, SystemManager.h
// and the headers it includes see only what stands above its include line. It is included
// further down, after IObjInspect.h and Ship.h: SystemManager embeds a TargetManager
// (TargetManager.h), and TargetManager derives from IObjInspect::CSubtargetEnumerator.
// Everything above that point needs SystemManager only by pointer.

#include <cstddef>

class SystemManager;
class PathfindManager; // PathfindManager.h


#include "IObjInspect.h"
#include "Ship.h"


// `Watchable` is IObjRW's third base, so the object a watcher target belongs to is a downcast
// of that target to IObjRW; null stays null. Defined after IObjRW below.
inline IObjRW* ObjRwFromWatchable(void* watchableSubObject);

// The same for a typed Watchable, also a const one (a watcher's target() is const): the
// object is returned writable, as the original uses it.
inline IObjRW* ObjRwFromWatchable(CWatchable const* watchable);

// The object a watcher watches, or null: ObjRwFromWatchable of its target(). Reads the target
// once per call; a caller that reads it twice calls this twice. Callers that use the result
// without a test do so where the original does. It stands above the SystemManager.h include
// because SystemManager::OwnerObject uses it.
inline IObjRW* WatchedObject(BaseWatcher const& watcher)
{
    return ObjRwFromWatchable(watcher.Target());
}

// Needs IObjInspect complete (the TargetManager inside SystemManager); see the note at the
// top of this file.
#include "SystemManager.h"

// Every `IObjRW` starts with its `IObjInspect` sub-object (its first base), so the Behavior
// family's shared context initializer can call IObjInspect methods on a bare owner pointer.
// This helper exists because the Behavior family still holds the owner as a bare `void*`.
inline IObjInspect const* ObjInspectOf(void const* object)
{
    return static_cast<IObjInspect const*>(object);
}

// The RequestType of IObjAffect::RequestEvent / RequestCancel and the first argument of
// CRequestCB::OnResult: the controller message each one sends (DockRequest / DOCK_CANCEL,
// FORMATION_REQUEST / FORMATION_LEAVE, TRADELANE_REQUEST / TRADELANE_RELEASE).
enum RequestEventType
{
    REQUEST_EVENT_DOCK = 0,
    REQUEST_EVENT_FORMATION = 1,
    REQUEST_EVENT_TRADELANE = 2,
};

// The ArgA of IObjAffect::PlayShipVoice: the client plays the player's ship voice line for it
// (CClientShipGameobj::PlayShipVoice); the other values it is called with (2, 3, 4)
// are ignored there.
enum ShipVoiceNotice
{
    SHIP_VOICE_DOCK_TOO_FAR = 0,
    SHIP_VOICE_TRADE_LANE_DISRUPTED = 1,
    SHIP_VOICE_FORMATION_LOST = 5,
};

// IObjAffect abstract interface — mutation methods.
struct IObjAffect
{
    // No virtual destructor: the original's first method is SetThrottle.

    // The answer to a RequestEvent. DockBehavior and InstantTradeLaneBehavior implement it as
    // a second base. The caller is Server.dll's CSrvShip::RequestReturned, which passes its
    // own three arguments; pub::SpaceObj::Dock calls it with (0, its DockHostResponse, the
    // dock port). A false answer drops the callback.
    //
    // Not COMMON_API: the original exports no CRequestCB member. No virtual destructor: the
    // interface has the one method.
    struct CRequestCB  // retail: RequestCB
    {
        virtual bool OnResult(int requestType, int response, int arg3) = 0;
    };

    // ------------------------------------------------------------------------------------
    // The thirty methods.
    //
    // Implemented in Server.dll and freelancer.exe. Server.dll's CSrvGameObject gives every
    // method a stub that returns an error code (-3; -8 for the formation and follow setters;
    // 0 for GetFormationFollowerCount). Eleven of the thirteen Server wrappers keep those
    // stubs; CSrvShip overrides 29 of the 30, and the EqObj and Solar wrappers share
    // CSrvShip's weapon and equipment bodies. freelancer.exe's client wrapper has the same
    // stubs. Every method returns int.
    //
    // The comments below describe CSrvShip's override ("Ship:") or the body the wrappers
    // share.
    //
    // sourceClient: the methods from FireWeapons to UseItem end in a client id that CSrvShip
    // first normalises (-1 -> 0) and then hands to the system notifier, which skips the
    // player whose id equals it. In single player a non-zero value also skips the local
    // simulation step. Common.dll's own callers always pass -1.

    virtual int SetThrottle(float throttle) = 0;
    // Ship: CShip::SetThrottle(throttle); returns 0.

    virtual int SetAxisThrottle(Vector const& axisThrottle) = 0;
    // Ship: CSteering::SetAxisThrottle on the ship's steering, which is the body of
    // CShip::SetAxisThrottle, inline. Paired getter IObjInspect::GetAxisThrottle.

    virtual int SetNudgeVec(Vector const& nudgeVec) = 0;
    // Ship: CShip::SetNudgeVec; returns 0.

    virtual int SetStrafeDir(StrafeDir dir) = 0;
    // Ship: CShip::GetStrafeDir, and on a change activates the first EQUIP_TYPE_ENGINE
    // equipment through this interface's ToggleItem, then CShip::SetStrafeDir.

    virtual int SetFormationLeader(IObjRW* leader) = 0;
    // Ship: points CShip::m_FormationLeader at leader (null stays null), the field
    // IObjInspect::GetFormationLeader reads, then, for a player ship, reports
    // GetFormationOffset + leader->GetID() to the client.
    // Caller: pub::AI::UpdateFormationState.

    virtual int SetFormationOffset(Vector const& offset) = 0;
    // Ship: copies offset into CShip::FormationOffset (the field GetFormationOffset reads),
    // then the same player report with GetFormationLeader.

    virtual int AddFormationFollower(IObjRW* follower) = 0;
    // Ship: CShip::AddFormationFollower (returns FormationRtype).
    virtual int RemoveFormationFollower(IObjRW* follower) = 0;
    // Ship: CShip::RemoveFormationFollower.
    virtual int GetFormationFollowerCount() = 0;
    // Ship: CShip::GetFormationFollowerCount.
    virtual int SetFollowLeader(IObjRW* leader) = 0;
    // Ship: CShip::SetFollowLeader; returns 0.
    virtual int SetFollowOffset(Vector const& offset) = 0;
    // Ship: CShip::SetFollowOffset; returns 0.
    virtual int AddFollowFollower(IObjRW* follower) = 0;
    // Ship: CShip::AddFollowFollower.
    virtual int RemoveFollowFollower(IObjRW* follower) = 0;
    // Ship: CShip::RemoveFollowFollower.

    virtual int FireWeapons(unsigned short const* equipIDs, unsigned count, Vector const* targetPos,
                        int sourceClient) = 0;
    // Ship, EqObj and Solar: for each of the count equipment ids, finds the equipment and
    // fires it (CEGun / CELauncher; a null targetPos takes the launcher path), then notifies
    // the system with the ids that fired. equipIDs is an array of ids.

    virtual int JettisonCargo(unsigned short equipID, int count, int sourceClient) = 0;
    // Ship: jettisons count of a cargo item (CECargo). pub::SpaceObj::JettisonEquipment
    // passes (id by value, count, 0).

    virtual int TractorAll(unsigned short const* equipID, std::vector<IObjRW*> const& targets,
                        int sourceClient) = 0;
    // CETractor::AddTarget for each object in targets; returns -2 when equipID is not a
    // tractor, -4 when nothing took.

    virtual int TractorSingle(unsigned short const* equipID, IObjRW* target, int sourceClient) = 0;
    // The single-target form of TractorAll (CETractor::AddTarget once).

    virtual int SetGunTarget(unsigned short const* equipID, IObjRW* target, unsigned short subTarget,
                        int sourceClient) = 0;
    // CEGun::SetTarget(target->Cobject(), subTarget) on equipID.

    virtual int SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient) = 0;
    // Ship: compares with CShip::GetTarget / GetSubTarget and, on a change,
    // CShip::SetTarget(target) + CShip::SetSubTarget(subTarget). Paired getters
    // IObjInspect::GetTarget / GetSubtarget. The server's guided-missile wrapper overrides it
    // too.

    virtual int ToggleItem(unsigned short const* equipID, bool activate, int sourceClient) = 0;
    // Activates / deactivates one equipment. pub::SpaceObj::ActivateEquipment passes
    // (&id, the EQInfo flag, 0).

    virtual int ToggleCruise(bool engage, bool instant, int sourceClient) = 0;
    // Ship: CEEngine::EngageCruise(engage, instant) on the ship's engine.
    // pub::SpaceObj::ActivateEquipment's case 0 passes (1, 1, 0).

    virtual int ToggleThrusters(bool activate, int sourceClient) = 0;
    // Ship: toggles the thrusters. Paired getter IObjInspect::AreThrustersActive.

    virtual int UseItem(unsigned short equipID, unsigned count, int sourceClient) = 0;
    // Removes up to count of a cargo item (CECargo's remove, clamped to what is held) and
    // notifies the system.

    virtual int RequestEvent(int requestType, unsigned const* targetID, unsigned const* secondID,
                        int flag, CRequestCB* callback) = 0;
    // Ship: unless a request is already pending, stores callback, marks the request pending
    // and raises controller event 0x12 / 0x19 / 0x14 for REQUEST_EVENT_DOCK /
    // REQUEST_EVENT_FORMATION / REQUEST_EVENT_TRADELANE. pub::SpaceObj::DockRequest passes
    // (0, &targetID, &<a zero dword>, 1, nullptr); DockBehavior passes itself as the
    // CRequestCB.

    virtual int RequestCancel(int requestType, unsigned const* targetID, int arg3) = 0;
    // Ship: clears the pending request and raises controller event 0x10 / 0x1a / 0x15 for
    // REQUEST_EVENT_DOCK / REQUEST_EVENT_FORMATION / REQUEST_EVENT_TRADELANE.

    virtual int GoTradelane(IObjInspect const* entranceRing, IObjInspect const* exitRing,
                             bool fastExit, float speed) = 0;
    // Ship: CShip::GoTradelane(entranceRing, exitRing, <this IObjRW>, fastExit, speed), and on
    // success notifies the system.

    virtual int StopTradelane() = 0;
    // Ship: CShip::StopTradelane, then notifies the system with the entrance / exit rings.

    virtual int PlayShipVoice(int argA, int argB) = 0;
    // No Server.dll wrapper overrides it: all thirteen keep CSrvGameObject's stub, which
    // returns -3. Common calls it (4, 0), (1, 0) and (0, 0).

    virtual int LaunchComplete(unsigned baseObjID) = 0;
    // Ship: clears the ship's one-shot launch latch, sets invincibility, and raises controller
    // event 0x28 LaunchComplete {baseObjID, GetID()}. Common passes a base object id.

    virtual int JumpInComplete(unsigned systemID) = 0;
    // Ship: raises controller event 0x26 JumpInComplete {systemID, GetID()} and clears
    // invincibility.
};

// IObjRW — the read/write handle on a simulated object, and the thing the whole AI side
// passes around. It adds no slots of its own; it exists to bundle the two interfaces and the
// watcher-list node.
struct IObjRW : IObjInspect, IObjAffect, CWatchable
{
};

// The IObjAffect sub-object of an object that callers still hold as void*; null stays null.
inline IObjAffect* ObjAffectOf(void* objRw)
{
    return static_cast<IObjRW*>(objRw);
}

inline IObjRW* ObjRwFromWatchable(void* watchableSubObject)
{
    return static_cast<IObjRW*>(static_cast<CWatchable*>(watchableSubObject));
}

inline IObjRW* ObjRwFromWatchable(CWatchable const* watchable)
{
    return static_cast<IObjRW*>(const_cast<CWatchable*>(watchable));
}

// A watcher target that names an object. Retail tests the watched pointer for null, downcasts
// it to IObjRW and tests the result again, which is this test.
inline bool IsLiveWatchable(CWatchable const* target)
{
    return ObjRwFromWatchable(target) != nullptr;
}

inline bool IsWatcherLive(BaseWatcher const& watcher)
{
    return IsLiveWatchable(watcher.Target());
}

// The original inlines it at both callers (Server.dll's CSrvShip and freelancer.exe's client
// ship).
inline void CShip::SetFormationLeader(IObjRW* leader)
{
    m_FormationLeader.Set(leader != nullptr ? static_cast<CWatchable const*>(leader) : nullptr);
}

// ============================================================================
// IObjInspectImpl — concrete implementation delegating to CObject/CSimple/CShip
// ============================================================================

// The IObjRW of a simulated object: the CBase part holds the CObject, and every IObjInspect
// getter delegates to it.
struct COMMON_API IObjInspectImpl : public IObjRW, public CBase
{
    IObjInspectImpl();
    IObjInspectImpl(IObjInspectImpl const& other);
    virtual ~IObjInspectImpl();
    IObjInspectImpl& operator=(IObjInspectImpl const& other);

    // IObjInspect implementation — delegates to the CBase's CObject
    int GetToughness() const override;  // retail: get_toughness
    Vector const& GetPosition() const override;  // retail: get_position
    Vector GetVelocity() const override;  // retail: get_velocity
    Vector GetAngularVelocity() const override;  // retail: get_angular_velocity
    Transform const& GetTransform() const override;  // retail: get_transform
    Matrix const& GetOrientation() const override;  // retail: get_orientation
    long GetIndex() const override;  // retail: get_index
    unsigned int const GetID() const override;  // retail: get_id
    int GetGoodID(unsigned& outID) const override;  // retail: get_good_id
    // retail: get_archetype_extents
    int GetArchetypeExtents(Vector& minimum, Vector& maximum) const override;
    float GetMass() const override;  // retail: get_mass
    // retail: get_physical_radius
    int GetPhysicalRadius(float& radius, Vector& center) const override;
    int GetStatus(float& health) const override;  // retail: get_status
    int GetStatus(float& hitPts, float& maxHitPts) const override;  // retail: get_status
    int GetShieldStatus(float& health, bool& active) const override;  // retail: get_shield_status
    // retail: get_shield_status
    int GetShieldStatus(float& curHealth, float& maxHealth, bool& active) const override;
    int GetData(void const*& outData) const override;  // retail: get_data
    // retail: get_time_to_accelerate
    float GetTimeToAccelerate(float from, float to, float dt,
                                 ThrustEquipType type) const override;
    // retail: get_distance_travelled
    float GetDistanceTravelled(float speed, float dt, float accel,
                                 ThrustEquipType type) const override;
    // retail: get_initial_speed_to_coast_distance
    float GetInitialSpeedToCoastDistance(float speed, bool stop) const override;
    float GetSpeed(float throttle, ThrustEquipType type) const override;  // retail: get_speed
    // retail: get_projected_throttle
    float GetProjectedThrottle(float speed, ThrustEquipType type) const override;
    // retail: get_time_to_accelerate_angularly
    float GetTimeToAccelerateAngularly(float from, float to, float dt) const override;
    // retail: get_time_to_accelerate_angularly
    float GetTimeToAccelerateAngularly(float from, float to, float dt,
                                            float maxSpeed) const override;
    // retail: get_angular_distance_travelled
    float GetAngularDistanceTravelled(float from, float to, float dt) const override;
    // retail: get_angular_distance_travelled
    float GetAngularDistanceTravelled(float from, float to, float dt,
                                          float maxSpeed) const override;
    // retail: get_angular_speed_XY
    float GetAngularSpeedXY(float speed, float maxSpeed) const override;
    // retail: get_projected_axis_throttle_XY
    float GetProjectedAxisThrottleXY(float speed) const override;
    // retail: get_projected_axis_throttle_Z
    float GetProjectedAxisThrottleZ(float speed) const override;
    float GetAngularSpeedZ(float speed) const override;  // retail: get_angular_speed_Z
    float GetMaxBankAngle() const override;  // retail: get_max_bank_angle
    int GetThrottle(float& outThrottle) const override;  // retail: get_throttle
    int GetAxisThrottle(Vector& outThrottle) const override;  // retail: get_axis_throttle
    int GetNudgeVec(Vector& outVec) const override;  // retail: get_nudge_vec
    int GetStrafeDir(StrafeDir& outDir) const override;  // retail: get_strafe_dir
    int AreThrustersActive(bool& outActive) const override;  // retail: are_thrusters_active
    int IsCruiseActive(bool& outActive) const override;  // retail: is_cruise_active
    // retail: is_cruise_active
    int IsCruiseActive(bool& outCruise, bool& outCharging) const override;
    int GetTarget(IObjRW*& outTarget) const override;  // retail: get_target
    int GetRank(Uint& outRank) const override;  // retail: get_rank
    int GetAffiliation(Uint& outAffil) const override;  // retail: get_affiliation
    int GetType(Uint& outType) const override;  // retail: get_type
    int GetBase(Uint& outBase) const override;  // retail: get_base
    int GetDockTarget(Uint& outDock) const override;  // retail: get_dock_target
    int GetZoneProps(unsigned long& outProps) const override;  // retail: get_zone_props
    float GetScannerInterference() const override;  // retail: get_scanner_interference
    int GetPower(float& outPower) const override;  // retail: get_power
    int GetReputation(float& outRep, Uint const& groupID) const override;  // retail: get_reputation
    // retail: get_attitude_towards
    int GetAttitudeTowards(float& outAtt, IObjInspect const* other) const override;
    // retail: get_attitude_towards_symmetrical
    int GetAttitudeTowardsSymmetrical(float& outAtt, IObjInspect const* other,
                                          float& outReverse) const override;
    bool IsPlayer() const override;  // retail: is_player
    // retail: get_hardpoint
    int GetHardpoint(char const* name, Vector* pos, Matrix* orient) const override;
    // Not an IObjInspect method: a private, non-virtual export in the original.
private:
    // retail: find_equipment
    int FindEquipment(CEquip const*& outEquip, unsigned short const& equipID) const;

public:
    // retail: find_equipment
    int FindEquipment(unsigned short* const buf, Uint maxCount, Uint typeMask) const override;
    // retail: get_equipment_status
    int GetEquipmentStatus(EquipStatus& outStatus, unsigned short const& id) const override;
    // retail: get_equipment_val
    int GetEquipmentVal(EquipmentVal& outVal, unsigned short const& id,
                           EquipmentValType type, float param) const override;
    // retail: can_point_at
    int CanPointAt(bool& outCanPoint, unsigned short const& equipID,
                      Vector const& point, float angle) const override;
    // retail: is_pointing_at
    int IsPointingAt(bool& outIsPointing, unsigned short const& equipID,
                       float angle) const override;
    // retail: get_tgt_lead_fire_pos
    int GetTgtLeadFirePos(unsigned short const& equipID, Vector& outPos) const override;
    int GetSubtarget(unsigned short& outSub) const override;  // retail: get_subtarget
    // retail: get_subtarget_center_of_mass
    int GetSubtargetCenterOfMass(Vector& outCenter) const override;
    Vector GetCenterOfMass() const override;  // retail: get_center_of_mass
    // retail: get_sub_obj_center_of_mass
    int GetSubObjCenterOfMass(unsigned short subID, Vector& outCenter) const override;
    bool IsTargetable() const override;  // retail: is_targetable
    // retail: get_scanlist
    int GetScanlist(ScanList const*& outList, Uint type, bool flag) const override;
    int GetHoldLeft(float& outHold) const override;  // retail: get_hold_left
    CObject const* Cobject() const override;  // retail: cobject
    bool HasDockHardpoints() const override;  // retail: has_dock_hardpoints
    // retail: get_dock_hardpoints
    int GetDockHardpoints(int index, TerminalType* type, Transform* xformA,
                             Transform* xformB, Transform* xformC,
                             float* distance) const override;
    // retail: enumerate_subtargets
    int EnumerateSubtargets(CSubtargetEnumerator* subtargetEnumerator) const override;
    // retail: enumerate_cargo
    int EnumerateCargo(CCargoEnumerator* cargoEnumerator) const override;
    int ScanCargo(IObjRW* scanner, EquipDescVector& outCargo) const override;  // retail: scan_cargo
    int GetFormationOffset(Vector& outOffset) const override;  // retail: get_formation_offset
    int GetFormationLeader(IObjRW*& outLeader) const override;  // retail: get_formation_leader
    int GetFollowOffset(Vector& outOffset) const override;  // retail: get_follow_offset
    int GetFollowLeader(IObjRW*& outLeader) const override;  // retail: get_follow_leader
    // retail: generate_follow_offset
    bool GenerateFollowOffset(IObjInspect const* leader, Transform& outXform) const override;
    int GetBehaviorID() const override;  // retail: get_behavior_id
    // retail: get_formation_followers
    int GetFormationFollowers(IObjRW** const outFollowers, Uint maxCount) const override;
    int GetAtmosphereRange(float& outRange) const override;  // retail: get_atmosphere_range
    int IsUsingTradelane(bool* outUsing) const override;  // retail: is_using_tradelane
    // retail: get_lane_start
    int GetLaneStart(IObjInspect const* self, IObjInspect const*& outLane,
                       Vector& outStart, Vector& outEnd) const override;
    // retail: get_lane_direction
    int GetLaneDirection(Transform const& xform, bool* outDir) const override;
    int GetRingSide(Transform const& xform, bool* outSide) const override;  // retail: get_ring_side
    int TraverseRings(Uint& outRing, bool forward) const override;  // retail: traverse_rings
    bool IsDying() const override;  // retail: is_dying

    // The port's delegate-cast helpers (CSimple / CShip / CEqObj by ObjectClass mask) are
    // file-local functions in IObjInspectImpl.cpp: the original exports no
    // such members.
};

