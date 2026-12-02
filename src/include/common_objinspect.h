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

typedef unsigned int Uint; // Convenience typedef for IFACE interfaces

// ============================================================================
// Forward declarations for types not yet ported
// ============================================================================

// IStateGraph -- the pub::m_StateGraph record (common_newchar.h). IBehaviorManager+0x04 holds
// the one pub::m_StateGraph::get_state_graph_internal returned; the export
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
    int m_Kind;
    // +0x04: BaseOp::Priority (Server's SubmitDirective, CLaunchAction); rewritten by
    // set_directive_priority.
    pub::AI::DirectivePriority m_Priority;
    // +0x08: the behavior id the directive selects (Server's SubmitDirective
    // OpType -> id table; FleeBehavior tests it for 2 = Goto / 7 = Dock).
    unsigned m_BehaviorID;

    unsigned GetBehaviorID() const { return m_BehaviorID; }
};
static_assert(offsetof(IDirectiveInfo, m_Priority) == 0x04, "IDirectiveInfo::Priority offset");
static_assert(offsetof(IDirectiveInfo, m_BehaviorID) == 0x08, "IDirectiveInfo::BehaviorId offset");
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
    unsigned char flags;        // +0x00  bit0/bit1/bit2, see above
    unsigned char Pad01;
    unsigned char Pad02;
    unsigned char Pad03;
    unsigned equipFlags;        // +0x04  0x2 / 0x4 / 0x8 from CELauncher::GetStatus

    // FUN_062e8270, retail's out-of-line default constructor: clears the low 3 bits of flags
    // and the low 29 bits of equipFlags (common_iobjinspectimpl.cpp). Not called in the port.
    void InitBits();
};

// Bit names are likewise the port's.
unsigned char const EQUIP_STATUS_FLAG_ACTIVE = 0x01;      // CEquip vtable +0x04
unsigned char const EQUIP_STATUS_FLAG_DESTROYED = 0x02;   // CEquip vtable +0x08
unsigned char const EQUIP_STATUS_FLAG_DISABLED = 0x04;    // CEquip vtable +0x10 IsDisabled (CEquip::GetStatus 0629ae80)

// CELauncher::GetStatus EquipFlags (+0x04) bits.
unsigned const LAUNCHER_STATUS_REFIRE_ELAPSED = 0x02;     // vtable +0xbc RefireDelayElapsed
unsigned const LAUNCHER_STATUS_INSUFFICIENT_AMMO = 0x04;  // vtable +0xa0 AmmoNeedsMet == false
unsigned const LAUNCHER_STATUS_POWER_NEEDS_MET = 0x08;     // vtable +0xb0 PowerNeedsMet

// IObjInspect::get_equipment_val's selector, named from IObjInspectImpl::get_equipment_val's
// switch (.text:062c0460-062c0837); the value it writes depends on the equipment type.
enum EquipmentValType
{
    EQUIP_VAL_POWER_DRAW = 0,          // gun / engine / thruster power draw, power m_ChargeRate
    EQUIP_VAL_HULL_DAMAGE_PER_FIRE = 1,  // projectiles per fire * munition m_HullDamage
    EQUIP_VAL_REFIRE_DELAY = 2,        // gun archetype m_RefireDelay
    EQUIP_VAL_AMMO_COUNT = 3,
    EQUIP_VAL_CAPACITY = 4,           // power plant Capacity
    EQUIP_VAL_RANGE = 5,              // munition / radar / tractor range
    EQUIP_VAL_MUNITION_KIND = 6,       // int: 3 cruise disruptor, 2 HpType 0xa, else seeker != 0
    EQUIP_VAL_CARGO_SCAN_RANGE = 7,
    EQUIP_VAL_MUZZLE_VELOCITY = 8,
    EQUIP_VAL_AUTO_TURRET = 9,         // byte: gun archetype auto-turret flag
    EQUIP_VAL_SEEKER = 0xA,           // byte: munition seeker != 0
    EQUIP_VAL_TARGET_ID = 0xB          // int: CEGun::GetTarget's object id, or 0
};

// The answer of get_equipment_val(EQUIP_VAL_MUNITION_KIND).
enum EquipMunitionKind
{
    MUNITION_KIND_PLAIN = 0,            // munition without a seeker
    MUNITION_KIND_SEEKER = 1,
    MUNITION_KIND_TORPEDO = 2,          // HpType 0xa (HP_TYPE_TORPEDO)
    MUNITION_KIND_CRUISE_DISRUPTOR = 3,
};

struct EquipmentVal
{
    float value;
    unsigned short equipID;
    unsigned short pad;
};

// The docking terminal types (the enum name is retail's, from get_dock_hardpoints' mangling;
// the enumerators are the port's). get_dock_hardpoints answers Archetype::EqObj::
// DockingSphere::Type, filled from the PTR_s_berth_063eca00 table (berth 1, moor_small 3,
// moor_medium 4, moor_large 5, ring / pad 6, jump 7, airlock 8; no match 0);
// pub::SpaceObj::GetTerminalInfo answers the same value. pub::AI::DirectiveLaunchOp::
// m_TerminalType takes Content's [ObjList] Launch keywords: NONE 0, BERTH 1, PAD 2, MOOR_* 3..5,
// RING 6, JUMP_GATE 7.
enum TerminalType  // retail: TERMINAL_TYPE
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
    CANCEL_NONE = 0,
    CANCEL_CURRENT = 1,
    CANCEL_ALL = 2
};

enum EvaluateResult
{
    EVAL_OK = 0,
    EVAL_BLOCKED = 1,
    EVAL_SKIP = 2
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
    struct CCargoEnumerator  // retail: CargoEnumerator
    {
        // IObjInspectImpl::enumerate_cargo (.text:062c0bc0-062c0bdb) pushes, right to left,
        // [CEquip+0x28] (CECargo::Count), [CEquip+0x0C] (the archetype pointer, not its id)
        // and the address of a stack copy of CEquip+0x08 (the equip id). The one retail
        // implementation, RepairManager::enumerate (FUN_062ecf60, `RET 0xc`), reads the id
        // through the reference and calls Arch->get_class_type().
        virtual bool Enumerate(unsigned short const& id, Archetype::CEquipmentArchetype const* arch, int count) = 0;
    };
    struct CSubtargetEnumerator  // retail: SubtargetEnumerator
    {
        virtual bool EnumerateEquip(unsigned short id, unsigned type) = 0;
        virtual bool EnumerateSubpart(unsigned short id, unsigned collisionGroup) = 0;
    };
    virtual Vector const& GetPosition() const = 0;  //  0 +0x000  ABVVector@@XZ
    virtual Vector GetVelocity() const = 0;  //  1 +0x004  ?AVVector@@XZ
    virtual Vector GetAngularVelocity() const = 0;  //  2 +0x008  ?AVVector@@XZ
    virtual Transform const& GetTransform() const = 0;  //  3 +0x00C  ABVTransform@@XZ (folded with slot 4)
    virtual Matrix const& GetOrientation() const = 0;  //  4 +0x010  ABVMatrix@@XZ (folded with slot 3)
    virtual Vector GetCenterOfMass() const = 0;  //  5 +0x014  ?AVVector@@XZ
    virtual int GetSubObjCenterOfMass(unsigned short subID, Vector& outCenter) const = 0;  //  6 +0x018  HGAAVVector@@@Z
    virtual long GetIndex() const = 0;  //  7 +0x01C  JXZ
    virtual unsigned int const GetID() const = 0;  //  8 +0x020  ?BIXZ (const-qualified return)
    virtual int GetGoodID(unsigned& outID) const = 0;  //  9 +0x024  HAAI@Z
    virtual int GetArchetypeExtents(Vector& minimum, Vector& maximum) const = 0;  // 10 +0x028  HAAVVector@@0@Z
    virtual int GetPhysicalRadius(float& radius, Vector& center) const = 0;  // 11 +0x02C  HAAMAAVVector@@@Z
    virtual float GetMass() const = 0;  // 12 +0x030  MXZ
    virtual bool IsTargetable() const = 0;  // 13 +0x034  _NXZ
    virtual bool IsDying() const = 0;  // 14 +0x038  _NXZ
    virtual int GetStatus(float& hitPts, float& maxHitPts) const = 0;  // 15 +0x03C  HAAM0@Z
    virtual int GetStatus(float& health) const = 0;  // 16 +0x040  HAAM@Z
    virtual int GetShieldStatus(float& curHealth, float& maxHealth, bool& active) const = 0;  // 17 +0x044  HAAM0AA_N@Z
    virtual int GetShieldStatus(float& health, bool& active) const = 0;  // 18 +0x048  HAAMAA_N@Z
    virtual int GetThrottle(float& outThrottle) const = 0;  // 19 +0x04C  HAAM@Z
    virtual int GetAxisThrottle(Vector& outThrottle) const = 0;  // 20 +0x050  HAAVVector@@@Z
    virtual int GetNudgeVec(Vector& outVec) const = 0;  // 21 +0x054  HAAVVector@@@Z
    virtual int GetStrafeDir(StrafeDir& outDir) const = 0;  // 22 +0x058  HAAW4StrafeDir@@@Z
    virtual int IsCruiseActive(bool& outCruise, bool& outCharging) const = 0;  // 23 +0x05C  HAA_N0@Z
    virtual int IsCruiseActive(bool& outActive) const = 0;  // 24 +0x060  HAA_N@Z
    virtual int AreThrustersActive(bool& outActive) const = 0;  // 25 +0x064  HAA_N@Z
    virtual int GetAttitudeTowards(float& outAtt, IObjInspect const* other) const = 0;  // 26 +0x068  HAAMPBUIObjInspect@@@Z
    virtual int GetAttitudeTowardsSymmetrical(float& outAtt, IObjInspect const* other,
                                                  float& outReverse) const = 0;  // 27 +0x06C  HAAMPBUIObjInspect@@0@Z

    virtual int GetReputation(float& outRep, Uint const& groupID) const = 0;  // 28 +0x070  HAAMABI@Z
    virtual int GetTarget(IObjRW*& outTarget) const = 0;  // 29 +0x074  HAAPAUIObjRW@@@Z
    virtual int GetSubtarget(unsigned short& outSub) const = 0;  // 30 +0x078  HAAG@Z
    virtual int GetSubtargetCenterOfMass(Vector& outCenter) const = 0;  // 31 +0x07C  HAAVVector@@@Z
    virtual int GetRank(Uint& outRank) const = 0;  // 32 +0x080  HAAI@Z
    virtual int GetAffiliation(Uint& outAffil) const = 0;  // 33 +0x084  HAAI@Z
    virtual int GetType(Uint& outType) const = 0;  // 34 +0x088  HAAI@Z
    virtual int GetBase(Uint& outBase) const = 0;  // 35 +0x08C  HAAI@Z
    virtual int GetDockTarget(Uint& outDock) const = 0;  // 36 +0x090  HAAI@Z
    virtual int GetPower(float& outPower) const = 0;  // 37 +0x094  HAAM@Z
    virtual int GetZoneProps(unsigned long& outProps) const = 0;  // 38 +0x098  HAAK@Z
    virtual float GetScannerInterference() const = 0;  // 39 +0x09C  MXZ
    virtual int GetHoldLeft(float& outHold) const = 0;  // 40 +0x0A0  HAAM@Z
    virtual int EnumerateCargo(CCargoEnumerator* cargoEnumerator) const = 0;  // 41 +0x0A4  HPAUCargoEnumerator@IObjInspect@@@Z
    virtual int GetData(void const*& outData) const = 0;  // 42 +0x0A8  HAAPBX@Z
    virtual int GetFormationOffset(Vector& outOffset) const = 0;  // 43 +0x0AC  HAAVVector@@@Z
    virtual int GetFormationLeader(IObjRW*& outLeader) const = 0;  // 44 +0x0B0  HAAPAUIObjRW@@@Z
    virtual int GetFollowOffset(Vector& outOffset) const = 0;  // 45 +0x0B4  HAAVVector@@@Z
    virtual int GetFollowLeader(IObjRW*& outLeader) const = 0;  // 46 +0x0B8  HAAPAUIObjRW@@@Z
    virtual bool IsPlayer() const = 0;  // 47 +0x0BC  _NXZ
    virtual int GetHardpoint(char const* name, Vector* pos, Matrix* orient) const = 0;  // 48 +0x0C0  HPBDPAVVector@@PAVMatrix@@@Z
    virtual bool HasDockHardpoints() const = 0;  // 49 +0x0C4  _NXZ
    virtual int GetDockHardpoints(int index, TerminalType* type, Transform* xformA,
                                     Transform* xformB, Transform* xformC,
                                     float* distance) const = 0;  // 50 +0x0C8  HHPAW4TERMINAL_TYPE@@PAVTransform@@11PAM@Z

    virtual float GetTimeToAccelerate(float from, float to, float dt,
                                         ThrustEquipType type) const = 0;  // 51 +0x0CC  MMMMW4ThrustEquipType@IObject@@@Z

    virtual float GetDistanceTravelled(float speed, float dt, float accel,
                                         ThrustEquipType type) const = 0;  // 52 +0x0D0  MMMMW4ThrustEquipType@IObject@@@Z

    virtual float GetProjectedThrottle(float speed, ThrustEquipType type) const = 0;  // 53 +0x0D4  MMW4ThrustEquipType@IObject@@@Z
    virtual float GetSpeed(float throttle, ThrustEquipType type) const = 0;  // 54 +0x0D8  MMW4ThrustEquipType@IObject@@@Z
    virtual float GetInitialSpeedToCoastDistance(float speed, bool stop) const = 0;  // 55 +0x0DC  MM_N@Z
    virtual float GetTimeToAccelerateAngularly(float from, float to, float dt) const = 0;  // 56 +0x0E0  MMMM@Z
    virtual float GetTimeToAccelerateAngularly(float from, float to, float dt,
                                                    float maxSpeed) const = 0;  // 57 +0x0E4  MMMMM@Z

    virtual float GetAngularDistanceTravelled(float from, float to, float dt) const = 0;  // 58 +0x0E8  MMMM@Z
    virtual float GetAngularDistanceTravelled(float from, float to, float dt,
                                                  float maxSpeed) const = 0;  // 59 +0x0EC  MMMMM@Z

    virtual float GetAngularSpeedXY(float speed, float maxSpeed) const = 0;  // 60 +0x0F0  MMM@Z
    virtual float GetAngularSpeedZ(float speed) const = 0;  // 61 +0x0F4  MM@Z
    virtual float GetProjectedAxisThrottleXY(float speed) const = 0;  // 62 +0x0F8  MM@Z
    virtual float GetProjectedAxisThrottleZ(float speed) const = 0;  // 63 +0x0FC  MM@Z
    virtual float GetMaxBankAngle() const = 0;  // 64 +0x100  MXZ
    virtual int GetScanlist(ScanList const*& outList, Uint type, bool flag) const = 0;  // 65 +0x104  HAAPBUScanList@@I_N@Z
    virtual int GetTgtLeadFirePos(unsigned short const& equipID, Vector& outPos) const = 0;  // 66 +0x108  HABGAAVVector@@@Z
    virtual int IsPointingAt(bool& outIsPointing, unsigned short const& equipID,
                               float angle) const = 0;  // 67 +0x10C  HAA_NABGM@Z

    virtual int CanPointAt(bool& outCanPoint, unsigned short const& equipID,
                              Vector const& point, float angle) const = 0;  // 68 +0x110  HAA_NABGABVVector@@M@Z

    virtual int FindEquipment(unsigned short* const buf, Uint maxCount, Uint typeMask) const = 0;  // 69 +0x114  HQAGII@Z
    virtual int GetEquipmentStatus(EquipStatus& outStatus, unsigned short const& id) const = 0;  // 70 +0x118  HAAUEquipStatus@@ABG@Z
    virtual int GetEquipmentVal(EquipmentVal& outVal, unsigned short const& id,
                                   EquipmentValType type, float param) const = 0;  // 71 +0x11C  HAAUEquipmentVal@@ABGW4EquipmentValType@@M@Z

    virtual int ScanCargo(IObjRW* scanner, EquipDescVector& outCargo) const = 0;  // 72 +0x120  HPAUIObjRW@@AAUEquipDescVector@@@Z
    virtual int EnumerateSubtargets(CSubtargetEnumerator* subtargetEnumerator) const = 0;  // 73 +0x124  HPAUSubtargetEnumerator@IObjInspect@@@Z
    virtual int GetLaneDirection(Transform const& xform, bool* outDir) const = 0;  // 74 +0x128  HABVTransform@@PA_N@Z
    virtual int GetRingSide(Transform const& xform, bool* outSide) const = 0;  // 75 +0x12C  HABVTransform@@PA_N@Z
    virtual int TraverseRings(Uint& outRing, bool forward) const = 0;  // 76 +0x130  HAAI_N@Z
    virtual int IsUsingTradelane(bool* outUsing) const = 0;  // 77 +0x134  HPA_N@Z
    virtual int GetLaneStart(IObjInspect const* self, IObjInspect const*& outLane,
                               Vector& outStart, Vector& outEnd) const = 0;  // 78 +0x138  HPBUIObjInspect@@AAPBU2@AAVVector@@2@Z

    virtual bool GenerateFollowOffset(IObjInspect const* leader, Transform& outXform) const = 0;  // 79 +0x13C  _NPBUIObjInspect@@AAVTransform@@@Z
    virtual int GetAtmosphereRange(float& outRange) const = 0;  // 80 +0x140  HAAM@Z
    virtual int GetToughness() const = 0;  // 81 +0x144  HXZ
    virtual int GetBehaviorID() const = 0;  // 82 +0x148  HXZ
    virtual int GetFormationFollowers(IObjRW** const outFollowers, Uint maxCount) const = 0;  // 83 +0x14C  HQAPAUIObjRW@@I@Z
    virtual CObject const* Cobject() const = 0;  // 84 +0x150  PBUCObject@@XZ
};

// Retail Common.dll exports every member of std::vector<IObjInspect*> (VC6 vector, 47
// members). Its bodies are /OPT:ICF-folded with every other pointer vector, so the retail
// user cannot be pinned from the addresses; the export itself is what the port reproduces.
// The definition is in common_iobjinspectimpl.cpp; other modules import it through this declaration.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::vector<IObjInspect*>;
#endif
