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
class Behavior;
COMMON_API Behavior* __cdecl CREATE_BEHAVIOR(int TypeId);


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
inline IObjInspect const* ObjInspectOf(void const* Object)
{
    return static_cast<IObjInspect const*>(Object);
}

// `Watchable` is IObjRW's third base and sits at +8, so the `- 8` the AI state machines
// do on a watcher target is a downcast to the whole object. The AI TUs (common_aisteer.cpp,
// common_behaviormanager.cpp, common_targetmanager.cpp, ...) all spell it out by hand; this names it.
inline IObjRW* ObjRwFromWatchable(void* WatchableSubObject)
{
    if (WatchableSubObject == nullptr)
        return nullptr;
    return reinterpret_cast<IObjRW*>(static_cast<char*>(WatchableSubObject) - 8);
}

// The same for a typed Watchable, also a const one (a watcher's target() is const): the
// object is returned writable, as the original uses it.
inline IObjRW* ObjRwFromWatchable(Watchable const* watchable)
{
    if (watchable == nullptr)
        return nullptr;
    return reinterpret_cast<IObjRW*>(reinterpret_cast<char*>(const_cast<Watchable*>(watchable)) - 8);
}

// The object a watcher watches, or null: ObjRwFromWatchable of its target(). Reads the target
// once per call; a caller that reads it twice calls this twice. Callers that use the result
// without a test do so where the original does.
inline IObjRW* WatchedObject(BaseWatcher const& watcher)
{
    return ObjRwFromWatchable(watcher.target());
}

// The RequestType of IObjAffect::request_event / request_cancel and the first argument of
// RequestCB::OnResult: the controller message each one sends (DockRequest / DockCancel,
// FormationRequest / FormationLeave, TradelaneRequest / TradelaneRelease).
enum ERequestEventType
{
    kRequestEventDock = 0,
    kRequestEventFormation = 1,
    kRequestEventTradelane = 2,
};

// The ArgA of IObjAffect::slot_6c: the client plays the player's ship voice line for it
// (FClientShipGameobj::slot_6c, FUN_00547250); the other values it is called with (2, 3, 4)
// are ignored there.
enum EShipVoiceNotice
{
    kShipVoiceDockTooFar = 0,
    kShipVoiceTradeLaneDisrupted = 1,
    kShipVoiceFormationLost = 5,
};

// IObjAffect abstract interface — mutation methods.
struct IObjAffect
{
    // No virtual destructor: retail's slot 0 is set_throttle.

    // ".?AURequestCB@IObjAffect@@" (TypeDescriptor .data:063ebdc8). DockBehavior and
    // InstantTradeLaneBehavior implement it as a second base at mdisp 0x2c, each with a
    // one-slot secondary vtable (DockBehavior's .rdata:0639f498 -> LAB_062c53f0, which adjusts
    // `this` by -0x2c and dispatches). The caller is Server.dll's Ship::request_returned
    // (FUN_06d01e80), which passes its own three arguments; pub::SpaceObj::Dock calls it with
    // (0, its DOCK_HOST_RESPONSE, the dock port). A false answer drops the callback.
    //
    // Not COMMON_API: retail exports no RequestCB member. No virtual destructor: the
    // secondary vtables have one slot.
    struct RequestCB
    {
        virtual bool OnResult(int RequestType, int Response, int Arg3) = 0;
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

    virtual int set_throttle(float Throttle) = 0;  //  0 +0x00
    // Ship .text:06d01f30: CShip::set_throttle(Throttle) (IAT 06d645c4); return 0; RET 4.

    virtual int set_axis_throttle(Vector const& AxisThrottle) = 0;  //  1 +0x04
    // Ship .text:06d01f50: CSteering::SetAxisThrottle on CShip+0x230 -- exactly the body of
    // ?set_axis_throttle@CShip@@ (Common .text:06287b80 `ADD ECX,0x230; JMP
    // CSteering::SetAxisThrottle`), inlined. Paired getter IObjInspect::get_axis_throttle.

    virtual int set_nudge_vec(Vector const& NudgeVec) = 0;  //  2 +0x08
    // Ship .text:06d01f70: CShip::set_nudge_vec (IAT 06d645cc); return 0.

    virtual int set_strafe_dir(StrafeDir Dir) = 0;  //  3 +0x0C
    // Ship .text:06d01f90: CShip::get_strafe_dir, and on a change activates the first
    // 0x20000-class equipment through this interface's slot 19, then CShip::set_strafe_dir.

    virtual int set_formation_leader(IObjRW* Leader) = 0;  //  4 +0x10
    // Ship .text:06d029c0: BaseWatcher::set_pointer on CShip+0x1b8 with Leader+8 (null stays
    // null) -- the field IObjInspect::get_formation_leader reads (CShip::FormationLeader) --
    // then, for a player ship, reports get_formation_offset + Leader->get_id() to the client.
    // Caller: pub::AI::update_formation_state (.text:06d5d9c2).

    virtual int set_formation_offset(Vector const& Offset) = 0;  //  5 +0x14
    // Ship .text:06d02940: copies Offset into CShip+0x1c0 (CShip::FormationOffset, the field
    // get_formation_offset reads), then the same player report with get_formation_leader.

    virtual int add_formation_follower(IObjRW* Follower) = 0;  //  6 +0x18
    // Ship .text:06d02a50: JMP CShip::add_formation_follower (returns FORMATION_RTYPE).
    virtual int remove_formation_follower(IObjRW* Follower) = 0;  //  7 +0x1C
    // Ship .text:06d02a60: JMP CShip::remove_formation_follower.
    virtual int get_formation_follower_count() = 0;  //  8 +0x20
    // Ship .text:06d02a70: JMP CShip::get_formation_follower_count (RET, no arguments).
    virtual int set_follow_leader(IObjRW* Leader) = 0;  //  9 +0x24
    // Ship .text:06d02aa0: CShip::set_follow_leader (IAT 06d64608); return 0.
    virtual int set_follow_offset(Vector const& Offset) = 0;  // 10 +0x28
    // Ship .text:06d02a80: CShip::set_follow_offset (IAT 06d64604); return 0.
    virtual int add_follow_follower(IObjRW* Follower) = 0;  // 11 +0x2C
    // Ship .text:06d02ac0: JMP CShip::add_follow_follower.
    virtual int remove_follow_follower(IObjRW* Follower) = 0;  // 12 +0x30
    // Ship .text:06d02ad0: JMP CShip::remove_follow_follower.

    virtual int fire_weapons(unsigned short const* EquipIds, unsigned Count, Vector const* TargetPos,
                        int SourceClient) = 0;  // 13 +0x34
    // Ship/EqObj/Solar .text:06ce68a0 (RET 0x10): for each of the Count equipment ids, finds
    // the equipment and fires it (CEGun / CELauncher; a null TargetPos takes the launcher
    // path), then notifies the system with the ids that fired. EquipIds is an ARRAY of ids.

    virtual int jettison_cargo(unsigned short EquipId, int Count, int SourceClient) = 0;  // 14 +0x38
    // Ship .text:06d020d0 (RET 0xc): jettisons Count of a cargo item (CECargo). Caller
    // pub::SpaceObj::JettisonEquipment (.text:06cf93c0) pushes (id by value, count, 0).

    virtual int tractor_all(unsigned short const* EquipId, std::vector<IObjRW*> const& Targets,
                        int SourceClient) = 0;  // 15 +0x3C
    // .text:06ce6d80: CETractor::AddTarget for each object in Targets (the callee walks the
    // vector's begin/end); returns -2 when EquipId is not a tractor, -4 when nothing took.

    virtual int tractor_single(unsigned short const* EquipId, IObjRW* Target, int SourceClient) = 0;  // 16 +0x40
    // .text:06ce6ba0: the single-target form of slot 15 (CETractor::AddTarget once).

    virtual int set_gun_target(unsigned short const* EquipId, IObjRW* Target, unsigned short SubTarget,
                        int SourceClient) = 0;  // 17 +0x44
    // .text:06ce6f60 (RET 0x10): CEGun::SetTarget(Target->cobject(), SubTarget) on EquipId.

    virtual int set_target(IObjRW* Target, unsigned short SubTarget, int SourceClient) = 0;  // 18 +0x48
    // Ship .text:06d02340: compares with CShip::get_target / get_sub_target and, on a change,
    // CShip::set_target(Target) + CShip::set_sub_target(SubTarget) (IAT 06d645dc / 06d645d8).
    // Paired getters IObjInspect::get_target / get_subtarget. Guided overrides it too
    // (.text:06cf4c10 in .rdata:06d664bc).

    virtual int toggle_item(unsigned short const* EquipId, bool bActivate, int SourceClient) = 0;  // 19 +0x4C
    // .text:06ce70b0: activates / deactivates one equipment (the byte is read as BL).
    // Caller pub::SpaceObj::ActivateEquipment (.text:06cf9526) pushes (&id, EQInfo byte, 0).

    virtual int toggle_cruise(bool bEngage, bool bArg2, int SourceClient) = 0;  // 20 +0x50
    // Ship .text:06d02410: CEEngine::EngageCruise(bEngage, bArg2) (?EngageCruise@CEEngine@@
    // QAE_N_N0@Z) on the ship's engine. pub::SpaceObj::ActivateEquipment case 0 pushes
    // (1, 1, 0) at .text:06cf9464.

    virtual int toggle_thrusters(bool bActivate, int SourceClient) = 0;  // 21 +0x54
    // Ship .text:06d02500 (RET 8): toggles the thrusters. Paired getter
    // IObjInspect::are_thrusters_active.

    virtual int use_item(unsigned short EquipId, unsigned Count, int SourceClient) = 0;  // 22 +0x58
    // .text:06ce7210 (RET 0xc): removes up to Count of a cargo item (CECargo::Remove...,
    // clamped to what is held) and notifies the system.

    virtual int request_event(int RequestType, unsigned const* TargetId, unsigned const* SecondId,
                        int bFlag, RequestCB* Callback) = 0;  // 23 +0x5C
    // Ship .text:06d02670 (RET 0x14): unless a request is already pending (+0x94), stores
    // Callback at +0x98, latches +0x94 and raises controller event 0x12 / 0x19 / 0x14 for
    // RequestType 0 / 1 / 2. pub::SpaceObj::DockRequest (.text:06cfa6d9) pushes
    // (0, &TargetId, &<zero dword .rdata:06d66b04>, 1, nullptr); DockBehavior passes itself
    // as the RequestCB.

    virtual int request_cancel(int RequestType, unsigned const* TargetId, int Arg3) = 0;  // 24 +0x60
    // Ship .text:06d027a0 (RET 0xc): clears the pending request (+0x98 / +0x94) and raises
    // controller event 0x10 / 0x1a / 0x15 for RequestType 0 / 1 / 2.

    virtual int go_tradelane(IObjInspect const* EntranceRing, IObjInspect const* ExitRing,
                             bool bFastExit, float Speed) = 0;  // 25 +0x64
    // Ship .text:06d028c0 (RET 0x10): CShip::go_tradelane(EntranceRing, ExitRing,
    // <this IObjRW>, bFastExit, Speed) (IAT 06d645f4), and on success notifies the system.

    virtual int stop_tradelane() = 0;  // 26 +0x68
    // Ship .text:06d02880 (RET): CShip::stop_tradelane (IAT 06d645f0), then notifies the
    // system with the entrance / exit rings.

    virtual int slot_6c(int ArgA, int ArgB) = 0;  // 27 +0x6C
    // No Server.dll wrapper overrides it: all thirteen tables keep GameObject's
    // .text:06cef350 (`MOV EAX,-3; RET 8`). Common calls it (4, 0), (1, 0) and (0, 0).

    virtual int launch_complete(unsigned BaseObjId) = 0;  // 28 +0x70
    // Ship .text:06d02000: clears the one-shot latch at Ship+0xb8, sets invincibility, and
    // raises controller event 0x28 LaunchComplete {BaseObjId, get_id()}. Common passes a base
    // object id.

    virtual int jump_in_complete(unsigned SystemId) = 0;  // 29 +0x74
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
inline IObjAffect* ObjAffectOf(void* ObjRw)
{
    if (ObjRw == nullptr)
        return nullptr;
    return reinterpret_cast<IObjAffect*>(static_cast<char*>(ObjRw) + 4);
}

struct IObjRW : IObjInspect, IObjAffect, Watchable
{
};

static_assert(sizeof(IObjRW) == 0x0C, "IObjRW is two vtable pointers plus Watchable");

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
    IObjInspectImpl(IObjInspectImpl const& Other);
    virtual ~IObjInspectImpl();
    IObjInspectImpl& operator=(IObjInspectImpl const& Other);

    // IObjInspect implementation — delegates to CObject at +0x10
    int get_toughness() const override;
    Vector const& get_position() const override;
    Vector get_velocity() const override;
    Vector get_angular_velocity() const override;
    Transform const& get_transform() const override;
    Matrix const& get_orientation() const override;
    long get_index() const override;
    unsigned int const get_id() const override;
    int get_good_id(unsigned& OutId) const override;
    int get_archetype_extents(Vector& Min, Vector& Max) const override;
    float get_mass() const override;
    int get_physical_radius(float& Radius, Vector& Center) const override;
    int get_status(float& Health) const override;
    int get_status(float& HitPts, float& MaxHitPts) const override;
    int get_shield_status(float& Health, bool& bActive) const override;
    int get_shield_status(float& CurHealth, float& MaxHealth, bool& bActive) const override;
    int get_data(void const*& OutData) const override;
    float get_time_to_accelerate(float From, float To, float Dt,
                                 ThrustEquipType Type) const override;
    float get_distance_travelled(float Speed, float Dt, float Accel,
                                 ThrustEquipType Type) const override;
    float get_initial_speed_to_coast_distance(float Speed, bool bStop) const override;
    float get_speed(float Throttle, ThrustEquipType Type) const override;
    float get_projected_throttle(float Speed, ThrustEquipType Type) const override;
    float get_time_to_accelerate_angularly(float From, float To, float Dt) const override;
    float get_time_to_accelerate_angularly(float From, float To, float Dt,
                                            float MaxSpeed) const override;
    float get_angular_distance_travelled(float From, float To, float Dt) const override;
    float get_angular_distance_travelled(float From, float To, float Dt,
                                          float MaxSpeed) const override;
    float get_angular_speed_XY(float Speed, float MaxSpeed) const override;
    float get_projected_axis_throttle_XY(float Speed) const override;
    float get_projected_axis_throttle_Z(float Speed) const override;
    float get_angular_speed_Z(float Speed) const override;
    float get_max_bank_angle() const override;
    int get_throttle(float& OutThrottle) const override;
    int get_axis_throttle(Vector& OutThrottle) const override;
    int get_nudge_vec(Vector& OutVec) const override;
    int get_strafe_dir(StrafeDir& OutDir) const override;
    int are_thrusters_active(bool& OutActive) const override;
    int is_cruise_active(bool& OutActive) const override;
    int is_cruise_active(bool& OutCruise, bool& OutCharging) const override;
    int get_target(IObjRW*& OutTarget) const override;
    int get_rank(uint& OutRank) const override;
    int get_affiliation(uint& OutAffil) const override;
    int get_type(uint& OutType) const override;
    int get_base(uint& OutBase) const override;
    int get_dock_target(uint& OutDock) const override;
    int get_zone_props(unsigned long& OutProps) const override;
    float get_scanner_interference() const override;
    int get_power(float& OutPower) const override;
    int get_reputation(float& OutRep, uint const& GroupId) const override;
    int get_attitude_towards(float& OutAtt, IObjInspect const* Other) const override;
    int get_attitude_towards_symmetrical(float& OutAtt, IObjInspect const* Other,
                                          float& OutReverse) const override;
    bool is_player() const override;
    int get_hardpoint(char const* Name, Vector* Pos, Matrix* Orient) const override;
    // Not a slot of IObjInspect: exported as
    // `?find_equipment@IObjInspectImpl@@ABEHAAPBVCEquip@@ABG@Z` (`ABE`: private, non-virtual).
private:
    int find_equipment(CEquip const*& OutEquip, unsigned short const& EquipId) const;

public:
    int find_equipment(unsigned short* const Buf, uint MaxCount, uint TypeMask) const override;
    int get_equipment_status(EquipStatus& OutStatus, unsigned short const& Id) const override;
    int get_equipment_val(EquipmentVal& OutVal, unsigned short const& Id,
                           EquipmentValType Type, float Param) const override;
    int can_point_at(bool& OutCanPoint, unsigned short const& EquipId,
                      Vector const& Point, float Angle) const override;
    int is_pointing_at(bool& OutIsPointing, unsigned short const& EquipId,
                       float Angle) const override;
    int get_tgt_lead_fire_pos(unsigned short const& EquipId, Vector& OutPos) const override;
    int get_subtarget(unsigned short& OutSub) const override;
    int get_subtarget_center_of_mass(Vector& OutCenter) const override;
    Vector get_center_of_mass() const override;
    int get_sub_obj_center_of_mass(unsigned short SubId, Vector& OutCenter) const override;
    bool is_targetable() const override;
    int get_scanlist(ScanList const*& OutList, uint Type, bool bFlag) const override;
    int get_hold_left(float& OutHold) const override;
    CObject const* cobject() const override;
    bool has_dock_hardpoints() const override;
    int get_dock_hardpoints(int Index, TERMINAL_TYPE* Type, Transform* XformA,
                             Transform* XformB, Transform* XformC,
                             float* Distance) const override;
    int enumerate_subtargets(SubtargetEnumerator* Enum) const override;
    int enumerate_cargo(CargoEnumerator* Enum) const override;
    int scan_cargo(IObjRW* Scanner, EquipDescVector& OutCargo) const override;
    int get_formation_offset(Vector& OutOffset) const override;
    int get_formation_leader(IObjRW*& OutLeader) const override;
    int get_follow_offset(Vector& OutOffset) const override;
    int get_follow_leader(IObjRW*& OutLeader) const override;
    bool generate_follow_offset(IObjInspect const* Leader, Transform& OutXform) const override;
    int get_behavior_id() const override;
    int get_formation_followers(IObjRW** const OutFollowers, uint MaxCount) const override;
    int get_atmosphere_range(float& OutRange) const override;
    int is_using_tradelane(bool* OutUsing) const override;
    int get_lane_start(IObjInspect const* Self, IObjInspect const*& OutLane,
                       Vector& OutStart, Vector& OutEnd) const override;
    int get_lane_direction(Transform const& Xform, bool* OutDir) const override;
    int get_ring_side(Transform const& Xform, bool* OutSide) const override;
    int traverse_rings(uint& OutRing, bool bForward) const override;
    bool is_dying() const override;

    // The port's delegate-cast helpers (CSimple / CShip / CEqObj by ObjectClass mask) are
    // file-local functions in common_iobjinspectimpl.cpp: retail inlines those tests and exports no
    // such members.
};

static_assert(sizeof(IObjInspectImpl) == 0x14, "IObjInspectImpl sizeof 0x14");


#include "common_behaviormanager.h"
#include "common_scriptbehavior.h"
