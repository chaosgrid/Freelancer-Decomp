// IObjInspect, the read side through which the AI and the HUD look at an object, with the
// records and enums of its method signatures (EquipStatus, EquipmentVal, TERMINAL_TYPE, ...) and
// IDirectiveInfo.
//
// IObjAffect and IObjRW are in common_iface.h; IObjInspectImpl is implemented in
// Objects/common_iobjinspectimpl.cpp.
//
// Retail: Common.dll, class IObjInspect.

#pragma once

#include "common_exports.h"
#include "common_cobject.h"
#include "common_cequip.h"
#include "common_net.h"
#include "common_text.h"

#include <cstddef>
#include <vector>

typedef unsigned int uint; // Convenience typedef for IFACE interfaces

// ============================================================================
// Forward declarations for types not yet ported
// ============================================================================

// IStateGraph -- the pub::StateGraph record (common_newchar.h). IBehaviorManager+0x04 holds
// the one pub::StateGraph::get_state_graph_internal returned; the export
// ?get_state_graph@IBehaviorManager@@QAEPBUIStateGraph@@XZ names it. The former
// "IUStateGraph" here was an invented name for the same pointer.
struct IStateGraph;

// SystemManager is defined in common_systemmanager.h (ctor FUN_062e6260, size
// 0x195C; IBehaviorManager's ctor allocates it into +0x08).

// IDirectiveInfo — directive info struct (12 bytes). Retail exports no member of it (it is
// only named, `UIDirectiveInfo@@`, by IBehaviorManager's get/set_current_directive), so no
// export macro: a dllexport POD would still export its implicit operator=.
struct IDirectiveInfo
{
    // +0x00: 0 no directive (set_current_directive cancels), 1 a directive that
    // selects BehaviorId, 2 one that XSetManeuver (OnEvent case 2) completes.
    int Kind;
    // +0x04: BaseOp::Priority (Server's SubmitDirective, LaunchAction); rewritten by
    // set_directive_priority.
    pub::AI::DirectivePriority Priority;
    // +0x08: the behavior id the directive selects (Server's SubmitDirective
    // OpType -> id table; FleeBehavior tests it for 2 = Goto / 7 = Dock).
    unsigned BehaviorId;

    unsigned GetBehaviorId() const { return BehaviorId; }
};
static_assert(offsetof(IDirectiveInfo, Priority) == 0x04, "IDirectiveInfo::Priority offset");
static_assert(offsetof(IDirectiveInfo, BehaviorId) == 0x08, "IDirectiveInfo::BehaviorId offset");
static_assert(sizeof(IDirectiveInfo) == 0x0c, "IDirectiveInfo size");

// ============================================================================
// Enums used by IFACE classes
// ============================================================================

// ?get_equipment_status@IObjInspectImpl@@UBEHAAUEquipStatus@@ABG@Z -- U, so a struct, not an
// enum. Shape recovered from CEquip::GetStatus (0629ae80) and CELauncher::GetStatus (06299410):
//
//   +0x00  a byte of bit flags written with the classic (dst & ~m) | (src & m) idiom.
//          bit 0 <- CEquip vtable +0x04, bit 1 <- +0x08, bit 2 <- +0x10. CELauncher then
//          tests (Flags & 0x6) to decide whether to bother with the ammo checks below.
//   +0x04  a dword of equipment-specific flags. CELauncher ORs 0x4 (vtable +0xa0 said no),
//          0x8 (vtable +0xb0) and 0x2 (vtable +0xbc) into it.
//
// The field NAMES are the port's: nothing about EquipStatus is exported, so only the offsets
// and the bit positions are recovered. The size is a lower bound -- the only two writers stop
// at +0x08, and no caller in freelancer.exe allocates one visibly (every reference is a vtable
// slot, never a direct call), so 8 is what the evidence supports and no more.
struct EquipStatus
{
    unsigned char Flags;        // +0x00  bit0/bit1/bit2, see above
    unsigned char Pad01;
    unsigned char Pad02;
    unsigned char Pad03;
    unsigned EquipFlags;        // +0x04  0x2 / 0x4 / 0x8 from CELauncher::GetStatus
};

// Bit names are likewise the port's.
unsigned char const EquipStatusFlagActive = 0x01;      // CEquip vtable +0x04
unsigned char const EquipStatusFlagDestroyed = 0x02;   // CEquip vtable +0x08
unsigned char const EquipStatusFlagDisabled = 0x04;    // CEquip vtable +0x10 IsDisabled (CEquip::GetStatus 0629ae80)

// CELauncher::GetStatus EquipFlags (+0x04) bits.
unsigned const LauncherStatusRefireElapsed = 0x02;     // vtable +0xbc RefireDelayElapsed
unsigned const LauncherStatusInsufficientAmmo = 0x04;  // vtable +0xa0 AmmoNeedsMet == false
unsigned const LauncherStatusPowerNeedsMet = 0x08;     // vtable +0xb0 PowerNeedsMet

// IObjInspect::get_equipment_val's selector, named from IObjInspectImpl::get_equipment_val's
// switch (.text:062c0460-062c0837); the value it writes depends on the equipment type.
enum EquipmentValType
{
    EquipValPowerDraw = 0,          // gun / engine / thruster power draw, power ChargeRate
    EquipValHullDamagePerFire = 1,  // projectiles per fire * munition HullDamage
    EquipValRefireDelay = 2,        // gun archetype RefireDelay
    EquipValAmmoCount = 3,
    EquipValCapacity = 4,           // power plant Capacity
    EquipValRange = 5,              // munition / radar / tractor range
    EquipValMunitionKind = 6,       // int: 3 cruise disruptor, 2 HpType 0xa, else seeker != 0
    EquipValCargoScanRange = 7,
    EquipValMuzzleVelocity = 8,
    EquipValAutoTurret = 9,         // byte: gun archetype auto-turret flag
    EquipValSeeker = 0xA,           // byte: munition seeker != 0
    EquipValTargetId = 0xB          // int: CEGun::GetTarget's object id, or 0
};

// The answer of get_equipment_val(EquipValMunitionKind).
enum EEquipMunitionKind
{
    kMunitionKindPlain = 0,            // munition without a seeker
    kMunitionKindSeeker = 1,
    kMunitionKindTorpedo = 2,          // HpType 0xa (HpTypeTorpedo)
    kMunitionKindCruiseDisruptor = 3,
};

struct EquipmentVal
{
    float Value;
    unsigned short EquipId;
    unsigned short Pad;
};

// The docking terminal types (the enum name is retail's, from get_dock_hardpoints' mangling;
// the enumerators are the port's). get_dock_hardpoints answers Archetype::EqObj::
// DockingSphere::Type, filled from the PTR_s_berth_063eca00 table (berth 1, moor_small 3,
// moor_medium 4, moor_large 5, ring / pad 6, jump 7, airlock 8; no match 0);
// pub::SpaceObj::GetTerminalInfo answers the same value. pub::AI::DirectiveLaunchOp::
// TerminalType takes Content's [ObjList] Launch keywords: NONE 0, BERTH 1, PAD 2, MOOR_* 3..5,
// RING 6, JUMP_GATE 7.
enum TERMINAL_TYPE
{
    TERM_NONE = 0,
    TERM_BERTH = 1,
    TERM_PAD = 2,           // the Launch keyword "PAD"; the archetype table maps "pad" to 6
    TERM_MOOR_SMALL = 3,
    TERM_MOOR_MEDIUM = 4,
    TERM_MOOR_LARGE = 5,
    TERM_RING = 6,
    TERM_JUMP = 7,
    TERM_AIRLOCK = 8,
};

enum CancelRequestType
{
    CancelNone = 0,
    CancelCurrent = 1,
    CancelAll = 2
};

enum EvaluateResult
{
    EvalOk = 0,
    EvalBlocked = 1,
    EvalSkip = 2
};

// ============================================================================
// IObjInspect / IObjAffect — abstract interfaces (vtable only)
// ============================================================================

// Defined below; the slot signatures need the name first.
struct IObjRW;

// ScanList (?get_scanlist@IObjInspectImpl@@UBEHAAPBUScanList@@I_N@Z) is declared in
// common_cequip.h, next to CEScanner, whose +0x24 member it is.

// IObjInspect -- pure virtual query methods on game objects, 85 slots in retail order, all
// __thiscall const.
//
// From `??_7IObjInspectImpl@@6BIObjInspect@@@` (.rdata:0639effc..0639f14c, 85 entries, each
// resolved through the export ordinals). Raw `Vtable[N]` comments elsewhere use these
// retail offsets.
//
// Not slots of this interface:
//   * a destructor: slot 0 is `get_position`; IObjInspectImpl's destructor overrides
//     IObjAffect's (the second base).
//   * `find_equipment`: exported `ABE`, private non-virtual.
//
// Slots 3 and 4 share one address (0x062bf1f0): `get_transform` and `get_orientation` have
// identical bodies and MSVC folded them; the order here (transform, then orientation) is an
// assumption.
//
// Slot 14 is 0x0629ba00, an address seven different `bool ()` bodies were folded onto; the
// one belonging to this interface is `?is_dying@IObjInspectImpl@@UBE_NXZ`. Slot 84 is
// 0x06263a70, folded the same way, and its member here is `?cobject@...@@UBEPBUCObject@@XZ`.
struct IObjInspect
{
    // Nested enumerator callback types. Both are confirmed by the mangled names of the slots
    // that take them: `PAUCargoEnumerator@IObjInspect@@` (41) and
    // `PAUSubtargetEnumerator@IObjInspect@@` (73).
    struct CargoEnumerator
    {
        // IObjInspectImpl::enumerate_cargo (.text:062c0bc0-062c0bdb) pushes, right to left,
        // [CEquip+0x28] (CECargo::Count), [CEquip+0x0C] (the archetype pointer, not its id)
        // and the address of a stack copy of CEquip+0x08 (the equip id). The one retail
        // implementation, RepairManager::enumerate (FUN_062ecf60, `RET 0xc`), reads the id
        // through the reference and calls Arch->get_class_type().
        virtual bool enumerate(unsigned short const& Id, Archetype::Equipment const* Arch, int Count) = 0;
    };
    struct SubtargetEnumerator
    {
        virtual bool enumerate_equip(unsigned short Id, unsigned Type) = 0;
        virtual bool enumerate_subpart(unsigned short Id, unsigned CollisionGroup) = 0;
    };
    virtual Vector const& get_position() const = 0;  //  0 +0x000  ABVVector@@XZ
    virtual Vector get_velocity() const = 0;  //  1 +0x004  ?AVVector@@XZ
    virtual Vector get_angular_velocity() const = 0;  //  2 +0x008  ?AVVector@@XZ
    virtual Transform const& get_transform() const = 0;  //  3 +0x00C  ABVTransform@@XZ (folded with slot 4)
    virtual Matrix const& get_orientation() const = 0;  //  4 +0x010  ABVMatrix@@XZ (folded with slot 3)
    virtual Vector get_center_of_mass() const = 0;  //  5 +0x014  ?AVVector@@XZ
    virtual int get_sub_obj_center_of_mass(unsigned short SubId, Vector& OutCenter) const = 0;  //  6 +0x018  HGAAVVector@@@Z
    virtual long get_index() const = 0;  //  7 +0x01C  JXZ
    virtual unsigned int const get_id() const = 0;  //  8 +0x020  ?BIXZ (const-qualified return)
    virtual int get_good_id(unsigned& OutId) const = 0;  //  9 +0x024  HAAI@Z
    virtual int get_archetype_extents(Vector& Min, Vector& Max) const = 0;  // 10 +0x028  HAAVVector@@0@Z
    virtual int get_physical_radius(float& Radius, Vector& Center) const = 0;  // 11 +0x02C  HAAMAAVVector@@@Z
    virtual float get_mass() const = 0;  // 12 +0x030  MXZ
    virtual bool is_targetable() const = 0;  // 13 +0x034  _NXZ
    virtual bool is_dying() const = 0;  // 14 +0x038  _NXZ
    virtual int get_status(float& HitPts, float& MaxHitPts) const = 0;  // 15 +0x03C  HAAM0@Z
    virtual int get_status(float& Health) const = 0;  // 16 +0x040  HAAM@Z
    virtual int get_shield_status(float& CurHealth, float& MaxHealth, bool& bActive) const = 0;  // 17 +0x044  HAAM0AA_N@Z
    virtual int get_shield_status(float& Health, bool& bActive) const = 0;  // 18 +0x048  HAAMAA_N@Z
    virtual int get_throttle(float& OutThrottle) const = 0;  // 19 +0x04C  HAAM@Z
    virtual int get_axis_throttle(Vector& OutThrottle) const = 0;  // 20 +0x050  HAAVVector@@@Z
    virtual int get_nudge_vec(Vector& OutVec) const = 0;  // 21 +0x054  HAAVVector@@@Z
    virtual int get_strafe_dir(StrafeDir& OutDir) const = 0;  // 22 +0x058  HAAW4StrafeDir@@@Z
    virtual int is_cruise_active(bool& OutCruise, bool& OutCharging) const = 0;  // 23 +0x05C  HAA_N0@Z
    virtual int is_cruise_active(bool& OutActive) const = 0;  // 24 +0x060  HAA_N@Z
    virtual int are_thrusters_active(bool& OutActive) const = 0;  // 25 +0x064  HAA_N@Z
    virtual int get_attitude_towards(float& OutAtt, IObjInspect const* Other) const = 0;  // 26 +0x068  HAAMPBUIObjInspect@@@Z
    virtual int get_attitude_towards_symmetrical(float& OutAtt, IObjInspect const* Other,
                                                  float& OutReverse) const = 0;  // 27 +0x06C  HAAMPBUIObjInspect@@0@Z

    virtual int get_reputation(float& OutRep, uint const& GroupId) const = 0;  // 28 +0x070  HAAMABI@Z
    virtual int get_target(IObjRW*& OutTarget) const = 0;  // 29 +0x074  HAAPAUIObjRW@@@Z
    virtual int get_subtarget(unsigned short& OutSub) const = 0;  // 30 +0x078  HAAG@Z
    virtual int get_subtarget_center_of_mass(Vector& OutCenter) const = 0;  // 31 +0x07C  HAAVVector@@@Z
    virtual int get_rank(uint& OutRank) const = 0;  // 32 +0x080  HAAI@Z
    virtual int get_affiliation(uint& OutAffil) const = 0;  // 33 +0x084  HAAI@Z
    virtual int get_type(uint& OutType) const = 0;  // 34 +0x088  HAAI@Z
    virtual int get_base(uint& OutBase) const = 0;  // 35 +0x08C  HAAI@Z
    virtual int get_dock_target(uint& OutDock) const = 0;  // 36 +0x090  HAAI@Z
    virtual int get_power(float& OutPower) const = 0;  // 37 +0x094  HAAM@Z
    virtual int get_zone_props(unsigned long& OutProps) const = 0;  // 38 +0x098  HAAK@Z
    virtual float get_scanner_interference() const = 0;  // 39 +0x09C  MXZ
    virtual int get_hold_left(float& OutHold) const = 0;  // 40 +0x0A0  HAAM@Z
    virtual int enumerate_cargo(CargoEnumerator* Enum) const = 0;  // 41 +0x0A4  HPAUCargoEnumerator@IObjInspect@@@Z
    virtual int get_data(void const*& OutData) const = 0;  // 42 +0x0A8  HAAPBX@Z
    virtual int get_formation_offset(Vector& OutOffset) const = 0;  // 43 +0x0AC  HAAVVector@@@Z
    virtual int get_formation_leader(IObjRW*& OutLeader) const = 0;  // 44 +0x0B0  HAAPAUIObjRW@@@Z
    virtual int get_follow_offset(Vector& OutOffset) const = 0;  // 45 +0x0B4  HAAVVector@@@Z
    virtual int get_follow_leader(IObjRW*& OutLeader) const = 0;  // 46 +0x0B8  HAAPAUIObjRW@@@Z
    virtual bool is_player() const = 0;  // 47 +0x0BC  _NXZ
    virtual int get_hardpoint(char const* Name, Vector* Pos, Matrix* Orient) const = 0;  // 48 +0x0C0  HPBDPAVVector@@PAVMatrix@@@Z
    virtual bool has_dock_hardpoints() const = 0;  // 49 +0x0C4  _NXZ
    virtual int get_dock_hardpoints(int Index, TERMINAL_TYPE* Type, Transform* XformA,
                                     Transform* XformB, Transform* XformC,
                                     float* Distance) const = 0;  // 50 +0x0C8  HHPAW4TERMINAL_TYPE@@PAVTransform@@11PAM@Z

    virtual float get_time_to_accelerate(float From, float To, float Dt,
                                         ThrustEquipType Type) const = 0;  // 51 +0x0CC  MMMMW4ThrustEquipType@IObject@@@Z

    virtual float get_distance_travelled(float Speed, float Dt, float Accel,
                                         ThrustEquipType Type) const = 0;  // 52 +0x0D0  MMMMW4ThrustEquipType@IObject@@@Z

    virtual float get_projected_throttle(float Speed, ThrustEquipType Type) const = 0;  // 53 +0x0D4  MMW4ThrustEquipType@IObject@@@Z
    virtual float get_speed(float Throttle, ThrustEquipType Type) const = 0;  // 54 +0x0D8  MMW4ThrustEquipType@IObject@@@Z
    virtual float get_initial_speed_to_coast_distance(float Speed, bool bStop) const = 0;  // 55 +0x0DC  MM_N@Z
    virtual float get_time_to_accelerate_angularly(float From, float To, float Dt) const = 0;  // 56 +0x0E0  MMMM@Z
    virtual float get_time_to_accelerate_angularly(float From, float To, float Dt,
                                                    float MaxSpeed) const = 0;  // 57 +0x0E4  MMMMM@Z

    virtual float get_angular_distance_travelled(float From, float To, float Dt) const = 0;  // 58 +0x0E8  MMMM@Z
    virtual float get_angular_distance_travelled(float From, float To, float Dt,
                                                  float MaxSpeed) const = 0;  // 59 +0x0EC  MMMMM@Z

    virtual float get_angular_speed_XY(float Speed, float MaxSpeed) const = 0;  // 60 +0x0F0  MMM@Z
    virtual float get_angular_speed_Z(float Speed) const = 0;  // 61 +0x0F4  MM@Z
    virtual float get_projected_axis_throttle_XY(float Speed) const = 0;  // 62 +0x0F8  MM@Z
    virtual float get_projected_axis_throttle_Z(float Speed) const = 0;  // 63 +0x0FC  MM@Z
    virtual float get_max_bank_angle() const = 0;  // 64 +0x100  MXZ
    virtual int get_scanlist(ScanList const*& OutList, uint Type, bool bFlag) const = 0;  // 65 +0x104  HAAPBUScanList@@I_N@Z
    virtual int get_tgt_lead_fire_pos(unsigned short const& EquipId, Vector& OutPos) const = 0;  // 66 +0x108  HABGAAVVector@@@Z
    virtual int is_pointing_at(bool& OutIsPointing, unsigned short const& EquipId,
                               float Angle) const = 0;  // 67 +0x10C  HAA_NABGM@Z

    virtual int can_point_at(bool& OutCanPoint, unsigned short const& EquipId,
                              Vector const& Point, float Angle) const = 0;  // 68 +0x110  HAA_NABGABVVector@@M@Z

    virtual int find_equipment(unsigned short* const Buf, uint MaxCount, uint TypeMask) const = 0;  // 69 +0x114  HQAGII@Z
    virtual int get_equipment_status(EquipStatus& OutStatus, unsigned short const& Id) const = 0;  // 70 +0x118  HAAUEquipStatus@@ABG@Z
    virtual int get_equipment_val(EquipmentVal& OutVal, unsigned short const& Id,
                                   EquipmentValType Type, float Param) const = 0;  // 71 +0x11C  HAAUEquipmentVal@@ABGW4EquipmentValType@@M@Z

    virtual int scan_cargo(IObjRW* Scanner, EquipDescVector& OutCargo) const = 0;  // 72 +0x120  HPAUIObjRW@@AAUEquipDescVector@@@Z
    virtual int enumerate_subtargets(SubtargetEnumerator* Enum) const = 0;  // 73 +0x124  HPAUSubtargetEnumerator@IObjInspect@@@Z
    virtual int get_lane_direction(Transform const& Xform, bool* OutDir) const = 0;  // 74 +0x128  HABVTransform@@PA_N@Z
    virtual int get_ring_side(Transform const& Xform, bool* OutSide) const = 0;  // 75 +0x12C  HABVTransform@@PA_N@Z
    virtual int traverse_rings(uint& OutRing, bool bForward) const = 0;  // 76 +0x130  HAAI_N@Z
    virtual int is_using_tradelane(bool* OutUsing) const = 0;  // 77 +0x134  HPA_N@Z
    virtual int get_lane_start(IObjInspect const* Self, IObjInspect const*& OutLane,
                               Vector& OutStart, Vector& OutEnd) const = 0;  // 78 +0x138  HPBUIObjInspect@@AAPBU2@AAVVector@@2@Z

    virtual bool generate_follow_offset(IObjInspect const* Leader, Transform& OutXform) const = 0;  // 79 +0x13C  _NPBUIObjInspect@@AAVTransform@@@Z
    virtual int get_atmosphere_range(float& OutRange) const = 0;  // 80 +0x140  HAAM@Z
    virtual int get_toughness() const = 0;  // 81 +0x144  HXZ
    virtual int get_behavior_id() const = 0;  // 82 +0x148  HXZ
    virtual int get_formation_followers(IObjRW** const OutFollowers, uint MaxCount) const = 0;  // 83 +0x14C  HQAPAUIObjRW@@I@Z
    virtual CObject const* cobject() const = 0;  // 84 +0x150  PBUCObject@@XZ
};

// Retail Common.dll exports every member of std::vector<IObjInspect*> (VC6 vector, 47
// members). Its bodies are /OPT:ICF-folded with every other pointer vector, so the retail
// user cannot be pinned from the addresses; the export itself is what the port reproduces.
// The definition is in common_iobjinspectimpl.cpp; other modules import it through this declaration.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::vector<IObjInspect*>;
#endif
