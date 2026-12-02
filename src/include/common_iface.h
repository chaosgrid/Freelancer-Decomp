// The object interfaces of Common.dll: IObjAffect, IObjRW and their implementation
// IObjInspectImpl; it also gathers common_objinspect.h (IObjInspect), common_targetmanager.h,
// common_behaviormanager.h and common_scriptbehavior.h.
//
// IObjInspect is the read side through which the AI and the HUD look at an object, IObjAffect the
// write side (requests and events), IObjRW both. IBehaviorManager owns a ship's behaviors and
// SystemManager (common_systemmanager.h) is its AI core.
//
// Retail: Common.dll.

#pragma once

#include "common_exports.h"

// Common.dll IFACE batch — IObjInspectImpl, IBehaviorManager, ScriptBehavior,
// BehaviorTypes, IAction.

#include "common_cobject.h"
#include "common_cequip.h"
#include "common_net.h"
#include "common_goods.h" // CBase, the second base of IObjInspectImpl
#include "common_text.h"
#include "common_pubai.h" // Wave 4: pub::AI types (Personality, callbacks, directives)
// common_systemmanager.h is included further down, right after TargetManager: SystemManager
// embeds a TargetManager at +0x142C, and TargetManager derives from
// IObjInspect::SubtargetEnumerator, so the header can only be read once IObjInspect and
// TargetManager exist. Everything above that point needs SystemManager only by pointer.

#include <cstddef>

class SystemManager;
class PathfindManager; // common_pathfind.h -- IBehaviorManager+0x0C
class CBehavior;
COMMON_API CBehavior* __cdecl CreateBehavior(int typeID);


#include "common_objinspect.h"
#include "common_targetmanager.h"


// Needs IObjInspect and TargetManager complete (SystemManager+0x142C); see the note at the
// top of this file.
#include "common_systemmanager.h"

// Every `IObjRW` carries its `IObjInspect` sub-object at offset 0. RTTI-proven, not assumed:
// Common.dll's ClassHierarchyDescriptor for IObjRW (.rdata:063a8b8c, numBaseClasses=4) lists
// the bases at .rdata:063a8b78 as IObjRW, IObjInspect, IObjAffect, Watchable, and the
// CompleteObjectLocator at .rdata:063a8b9c puts the IObjAffect sub-object at offset 4 -- which
// leaves IObjInspect at 0. That is why the Behavior family's shared context initializer
// (FUN_062d2090) can do `MOV EAX,[owner]; CALL [EAX+0x20]` on a bare owner pointer.
// This helper exists because the Behavior family still holds the owner as a bare `void*`.
inline IObjInspect const* ObjInspectOf(void const* object)
{
    return static_cast<IObjInspect const*>(object);
}

// `Watchable` is IObjRW's third base and sits at +8, so the `- 8` the AI state machines
// do on a watcher target is a downcast to the whole object. The AI TUs (common_aisteer.cpp,
// common_behaviormanager.cpp, common_targetmanager.cpp, ...) all spell it out by hand; this names it.
inline IObjRW* ObjRwFromWatchable(void* watchableSubObject)
{
    if (watchableSubObject == nullptr)
        return nullptr;
    return reinterpret_cast<IObjRW*>(static_cast<char*>(watchableSubObject) - 8);
}

// The same for a typed Watchable, also a const one (a watcher's target() is const): the
// object is returned writable, as the original uses it.
inline IObjRW* ObjRwFromWatchable(CWatchable const* watchable)
{
    if (watchable == nullptr)
        return nullptr;
    return reinterpret_cast<IObjRW*>(reinterpret_cast<char*>(const_cast<CWatchable*>(watchable)) - 8);
}

// The object a watcher watches, or null: ObjRwFromWatchable of its target(). Reads the target
// once per call; a caller that reads it twice calls this twice. Callers that use the result
// without a test do so where the original does.
inline IObjRW* WatchedObject(BaseWatcher const& watcher)
{
    return ObjRwFromWatchable(watcher.Target());
}

// The RequestType of IObjAffect::RequestEvent / RequestCancel and the first argument of
// RequestCB::OnResult: the controller message each one sends (DockRequest / DOCK_CANCEL,
// FORMATION_REQUEST / FORMATION_LEAVE, TRADELANE_REQUEST / TRADELANE_RELEASE).
enum RequestEventType
{
    REQUEST_EVENT_DOCK = 0,
    REQUEST_EVENT_FORMATION = 1,
    REQUEST_EVENT_TRADELANE = 2,
};

// The ArgA of IObjAffect::Slot6C: the client plays the player's ship voice line for it
// (FClientShipGameobj::Slot6C, FUN_00547250); the other values it is called with (2, 3, 4)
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
    // No virtual destructor: retail's slot 0 is set_throttle.

    // ".?AURequestCB@IObjAffect@@" (TypeDescriptor .data:063ebdc8). DockBehavior and
    // InstantTradeLaneBehavior implement it as a second base at mdisp 0x2c, each with a
    // one-slot secondary vtable (DockBehavior's .rdata:0639f498 -> LAB_062c53f0, which adjusts
    // `this` by -0x2c and dispatches). The caller is Server.dll's Ship::RequestReturned
    // (FUN_06d01e80), which passes its own three arguments; pub::SpaceObj::Dock calls it with
    // (0, its DOCK_HOST_RESPONSE, the dock port). A false answer drops the callback.
    //
    // Not COMMON_API: retail exports no RequestCB member. No virtual destructor: the
    // secondary vtables have one slot.
    struct CRequestCB  // retail: RequestCB
    {
        virtual bool OnResult(int requestType, int response, int arg3) = 0;
    };

    // ------------------------------------------------------------------------------------
    // The thirty slots.
    //
    // Implemented in Server.dll and freelancer.exe:
    //   * Server.dll GameObject's vftable for IObjAffect is .rdata:06d6576c (its ctor
    //     .text:06cee360 stores it at +4, .text:06cee444). Eleven of the thirteen Server
    //     wrappers keep it slot for slot; Ship's (.rdata:06d6709c, ctor .text:06d00f21)
    //     overrides 29 of the 30, and EqObj/Solar (.rdata:06d651c4, .rdata:06d673ec) share
    //     Ship's weapon/equipment bodies.
    //   * freelancer.exe's client wrapper (ctor .text:005392d0) installs .rdata:005de76c,
    //     which has the same thirty RET n values as Server's GameObject base.
    //
    // Arity comes from GameObject's base bodies, one-instruction `MOV EAX,<err>; RET n`
    // stubs (every slot returns int):
    //   .text:06cef3a0  MOV EAX,-3 / RET 4      slots 0-3, 28, 29
    //   .text:06cef340  MOV EAX,-8 / RET 4      slots 4-7, 9-12
    //   .text:06d567c0  XOR EAX,EAX / RET       slot 8 (ICF-folded with pub::Player::SetCostume)
    //   .text:06cef380  MOV EAX,-3 / RET 0x10   slots 13, 17, 25
    //   .text:06cef370  MOV EAX,-3 / RET 0xc    slots 14-16, 18-20, 22, 24
    //   .text:06cef350  MOV EAX,-3 / RET 8      slots 21, 27
    //   .text:06cef360  MOV EAX,-3 / RET 0x14   slot 23
    //   .text:06cef390  MOV EAX,-3 / RET        slot 26
    // freelancer.exe's base (.text:0053a8f0..0053a950, .text:004b5010) repeats the same RET
    // n values slot for slot.
    //
    // Names are given only where Ship's override forwards to a Common export or writes the
    // CShip field an IObjInspect getter reads back; the others stay slot_NN with Ship's body
    // cited.
    //
    // `SourceClient`: slots 13-22 end in a dword that Ship first normalises (-1 -> 0,
    // e.g. .text:06d02362) and then hands to the system notifier, which SKIPS the player
    // whose id equals it (.text:06d0e6b8 `CMP EAX,[ECX]` against StarSystem player node
    // +0x40). In single player a non-zero value also skips the local simulation step.
    // Common.dll's own callers always pass -1.

    virtual int SetThrottle(float throttle) = 0;  //  0 +0x00
    // Ship .text:06d01f30: CShip::set_throttle(Throttle) (IAT 06d645c4); return 0; RET 4.

    virtual int SetAxisThrottle(Vector const& axisThrottle) = 0;  //  1 +0x04
    // Ship .text:06d01f50: CSteering::SetAxisThrottle on retail CShip+0x230 -- exactly the body of
    // ?set_axis_throttle@CShip@@ (Common .text:06287b80 `ADD ECX,0x230; JMP
    // CSteering::SetAxisThrottle`), inlined. Paired getter IObjInspect::get_axis_throttle.

    virtual int SetNudgeVec(Vector const& nudgeVec) = 0;  //  2 +0x08
    // Ship .text:06d01f70: CShip::set_nudge_vec (IAT 06d645cc); return 0.

    virtual int SetStrafeDir(StrafeDir dir) = 0;  //  3 +0x0C
    // Ship .text:06d01f90: CShip::get_strafe_dir, and on a change activates the first
    // 0x20000-class equipment through this interface's slot 19, then CShip::set_strafe_dir.

    virtual int SetFormationLeader(IObjRW* leader) = 0;  //  4 +0x10
    // Ship .text:06d029c0: BaseWatcher::set_pointer on retail CShip+0x1b8 with Leader+8 (null stays
    // null) -- the field IObjInspect::get_formation_leader reads (CShip::m_FormationLeader) --
    // then, for a player ship, reports get_formation_offset + Leader->get_id() to the client.
    // Caller: pub::AI::update_formation_state (.text:06d5d9c2).

    virtual int SetFormationOffset(Vector const& offset) = 0;  //  5 +0x14
    // Ship .text:06d02940: copies Offset into retail CShip+0x1c0 (CShip::m_FormationOffset, the field
    // get_formation_offset reads), then the same player report with get_formation_leader.

    virtual int AddFormationFollower(IObjRW* follower) = 0;  //  6 +0x18
    // Ship .text:06d02a50: JMP CShip::add_formation_follower (returns FORMATION_RTYPE).
    virtual int RemoveFormationFollower(IObjRW* follower) = 0;  //  7 +0x1C
    // Ship .text:06d02a60: JMP CShip::remove_formation_follower.
    virtual int GetFormationFollowerCount() = 0;  //  8 +0x20
    // Ship .text:06d02a70: JMP CShip::get_formation_follower_count (RET, no arguments).
    virtual int SetFollowLeader(IObjRW* leader) = 0;  //  9 +0x24
    // Ship .text:06d02aa0: CShip::set_follow_leader (IAT 06d64608); return 0.
    virtual int SetFollowOffset(Vector const& offset) = 0;  // 10 +0x28
    // Ship .text:06d02a80: CShip::set_follow_offset (IAT 06d64604); return 0.
    virtual int AddFollowFollower(IObjRW* follower) = 0;  // 11 +0x2C
    // Ship .text:06d02ac0: JMP CShip::add_follow_follower.
    virtual int RemoveFollowFollower(IObjRW* follower) = 0;  // 12 +0x30
    // Ship .text:06d02ad0: JMP CShip::remove_follow_follower.

    virtual int FireWeapons(unsigned short const* equipIDs, unsigned count, Vector const* targetPos,
                        int sourceClient) = 0;  // 13 +0x34
    // Ship/EqObj/Solar .text:06ce68a0 (RET 0x10): for each of the Count equipment ids, finds
    // the equipment and fires it (CEGun / CELauncher; a null TargetPos takes the launcher
    // path), then notifies the system with the ids that fired. EquipIds is an ARRAY of ids.

    virtual int JettisonCargo(unsigned short equipID, int count, int sourceClient) = 0;  // 14 +0x38
    // Ship .text:06d020d0 (RET 0xc): jettisons Count of a cargo item (CECargo). Caller
    // pub::SpaceObj::JettisonEquipment (.text:06cf93c0) pushes (id by value, count, 0).

    virtual int TractorAll(unsigned short const* equipID, std::vector<IObjRW*> const& targets,
                        int sourceClient) = 0;  // 15 +0x3C
    // .text:06ce6d80: CETractor::AddTarget for each object in Targets (the callee walks the
    // vector's begin/end); returns -2 when EquipId is not a tractor, -4 when nothing took.

    virtual int TractorSingle(unsigned short const* equipID, IObjRW* target, int sourceClient) = 0;  // 16 +0x40
    // .text:06ce6ba0: the single-target form of slot 15 (CETractor::AddTarget once).

    virtual int SetGunTarget(unsigned short const* equipID, IObjRW* target, unsigned short subTarget,
                        int sourceClient) = 0;  // 17 +0x44
    // .text:06ce6f60 (RET 0x10): CEGun::SetTarget(Target->cobject(), SubTarget) on EquipId.

    virtual int SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient) = 0;  // 18 +0x48
    // Ship .text:06d02340: compares with CShip::get_target / get_sub_target and, on a change,
    // CShip::set_target(Target) + CShip::set_sub_target(SubTarget) (IAT 06d645dc / 06d645d8).
    // Paired getters IObjInspect::get_target / get_subtarget. Guided overrides it too
    // (.text:06cf4c10 in .rdata:06d664bc).

    virtual int ToggleItem(unsigned short const* equipID, bool activate, int sourceClient) = 0;  // 19 +0x4C
    // .text:06ce70b0: activates / deactivates one equipment (the byte is read as BL).
    // Caller pub::SpaceObj::ActivateEquipment (.text:06cf9526) pushes (&id, EQInfo byte, 0).

    virtual int ToggleCruise(bool engage, bool arg2, int sourceClient) = 0;  // 20 +0x50
    // Ship .text:06d02410: CEEngine::EngageCruise(bEngage, bArg2) (?EngageCruise@CEEngine@@
    // QAE_N_N0@Z) on the ship's engine. pub::SpaceObj::ActivateEquipment case 0 pushes
    // (1, 1, 0) at .text:06cf9464.

    virtual int ToggleThrusters(bool activate, int sourceClient) = 0;  // 21 +0x54
    // Ship .text:06d02500 (RET 8): toggles the thrusters. Paired getter
    // IObjInspect::are_thrusters_active.

    virtual int UseItem(unsigned short equipID, unsigned count, int sourceClient) = 0;  // 22 +0x58
    // .text:06ce7210 (RET 0xc): removes up to Count of a cargo item (CECargo::Remove...,
    // clamped to what is held) and notifies the system.

    virtual int RequestEvent(int requestType, unsigned const* targetID, unsigned const* secondID,
                        int flag, CRequestCB* callback) = 0;  // 23 +0x5C
    // Ship .text:06d02670 (RET 0x14): unless a request is already pending (+0x94), stores
    // Callback at +0x98, latches +0x94 and raises controller event 0x12 / 0x19 / 0x14 for
    // RequestType 0 / 1 / 2. pub::SpaceObj::DockRequest (.text:06cfa6d9) pushes
    // (0, &TargetId, &<zero dword .rdata:06d66b04>, 1, nullptr); DockBehavior passes itself
    // as the RequestCB.

    virtual int RequestCancel(int requestType, unsigned const* targetID, int arg3) = 0;  // 24 +0x60
    // Ship .text:06d027a0 (RET 0xc): clears the pending request (+0x98 / +0x94) and raises
    // controller event 0x10 / 0x1a / 0x15 for RequestType 0 / 1 / 2.

    virtual int GoTradelane(IObjInspect const* entranceRing, IObjInspect const* exitRing,
                             bool fastExit, float speed) = 0;  // 25 +0x64
    // Ship .text:06d028c0 (RET 0x10): CShip::go_tradelane(EntranceRing, ExitRing,
    // <this IObjRW>, bFastExit, Speed) (IAT 06d645f4), and on success notifies the system.

    virtual int StopTradelane() = 0;  // 26 +0x68
    // Ship .text:06d02880 (RET): CShip::stop_tradelane (IAT 06d645f0), then notifies the
    // system with the entrance / exit rings.

    virtual int Slot6C(int argA, int argB) = 0;  // 27 +0x6C
    // No Server.dll wrapper overrides it: all thirteen tables keep GameObject's
    // .text:06cef350 (`MOV EAX,-3; RET 8`). Common calls it (4, 0), (1, 0) and (0, 0).

    virtual int LaunchComplete(unsigned baseObjID) = 0;  // 28 +0x70
    // Ship .text:06d02000: clears the one-shot latch at Ship+0xb8, sets invincibility, and
    // raises controller event 0x28 LaunchComplete {BaseObjId, get_id()}. Common passes a base
    // object id.

    virtual int JumpInComplete(unsigned systemID) = 0;  // 29 +0x74
    // Ship .text:06d02070: raises controller event 0x26 JumpInComplete {SystemId, get_id()} and clears
    // invincibility.
};

// IObjRW — the read/write handle on a simulated object, and the thing the whole AI side
// passes around. It adds no slots of its own; it exists to bundle the two interfaces and the
// watcher-list node.
//
// RTTI: CHD .rdata:063a8b8c (multiple inheritance, numBaseClasses 4, array .rdata:063a8b78:
// IObjRW, IObjInspect, IObjAffect, Watchable). The COL at .rdata:063a8b9c (for the
// IObjAffect table at .rdata:0639f154, 30 _purecall entries since IObjRW is abstract) has
// offset 4, so IObjInspect is at 0 and Watchable at 8.
//
// The IObjAffect sub-object, `(char*)ObjRw + 4`. A cast because callers still hold the
// object as void*; with a real IObjRW* a static_cast does the same.
inline IObjAffect* ObjAffectOf(void* objRw)
{
    if (objRw == nullptr)
        return nullptr;
    return reinterpret_cast<IObjAffect*>(static_cast<char*>(objRw) + 4);
}

struct IObjRW : IObjInspect, IObjAffect, CWatchable
{
};

static_assert(sizeof(IObjRW) == 0x0C, "IObjRW is two vtable pointers plus Watchable");

// The original inlines it at both callers (Server FUN_06d029c0, freelancer.exe LAB_00547140).
inline void CShip::SetFormationLeader(IObjRW* leader)
{
    m_FormationLeader.Set(leader != nullptr ? static_cast<CWatchable const*>(leader) : nullptr);
}

// ============================================================================
// IObjInspectImpl — concrete implementation delegating to CObject/CSimple/CShip
// ============================================================================

// Layout from the ctor (0x062befa0):
//   +0x00  IObjInspect vtable ptr   \
//   +0x04  IObjAffect vtable ptr     > IObjRW
//   +0x08  Watchable::Head          /
//   +0x0C  CBase vtable ptr         \
//   +0x10  CBase::Object            / the CObject all the getters delegate to
// sizeof = 0x14
//
// Retail's ClassHierarchyDescriptor for IObjInspectImpl (.rdata:063a8b40, numBaseClasses 6,
// base array .rdata:063a8b24) lists IObjInspectImpl, IObjRW, IObjInspect, IObjAffect,
// Watchable, CBase -- i.e. `IObjInspectImpl : IObjRW, CBase`.
struct COMMON_API IObjInspectImpl : public IObjRW, public CBase
{
    IObjInspectImpl();
    IObjInspectImpl(IObjInspectImpl const& other);
    virtual ~IObjInspectImpl();
    IObjInspectImpl& operator=(IObjInspectImpl const& other);

    // IObjInspect implementation — delegates to CObject at +0x10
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
    // Not a slot of IObjInspect: exported as
    // `?find_equipment@IObjInspectImpl@@ABEHAAPBVCEquip@@ABG@Z` (`ABE`: private, non-virtual).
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

    // The port's delegate-cast helpers (CSimple / CShip / CEqObj by m_ObjectClass mask) are
    // file-local functions in common_iobjinspectimpl.cpp: retail inlines those tests and exports no
    // such members.
};

static_assert(sizeof(IObjInspectImpl) == 0x14, "IObjInspectImpl sizeof 0x14");


#include "common_behaviormanager.h"
#include "common_scriptbehavior.h"
