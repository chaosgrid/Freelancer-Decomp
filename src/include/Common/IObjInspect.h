// IObjInspect, the read side through which the AI and the HUD look at an object, with the
// records and enums of its method signatures (EquipStatus, EquipmentVal, TerminalType, ...) and
// IDirectiveInfo.
//
// IObjAffect and IObjRW are in IObjInspectImpl.h; IObjInspectImpl is implemented in
// Objects/IObjInspectImpl.cpp.
//
// Retail: Common.dll, class IObjInspect.

#pragma once

#include "Exports.h"
#include "Object.h"
#include "Common/PubTypes.h"
#include "Common/StrafeDir.h"
#include "Common/UtilityEquip.h"
#include "Equip.h"

#include <cstddef>
#include <vector>

// ============================================================================
// Forward declarations
// ============================================================================

// IStateGraph -- the pub::StateGraph record (Common/PubStateGraph.h). IBehaviorManager holds
// the one pub::StateGraph::GetStateGraphInternal returned.
struct IStateGraph;

// SystemManager is defined in SystemManager.h; IBehaviorManager's constructor allocates one.

// What an IDirectiveInfo asks of the behavior manager. Written by Server's SubmitDirective,
// the client's maneuver requests and CLaunchAction; IBehaviorManager stores and tests it.
enum DirectiveInfoKind
{
    DIRECTIVE_INFO_CANCEL = 0,    // no directive: SetCurrentDirective cancels the current one
    DIRECTIVE_INFO_BEHAVIOR = 1,  // selects BehaviorID
    DIRECTIVE_INFO_MANEUVER = 2,  // a player maneuver, completed by EVENT_SET_MANEUVER
};

// The directive the behavior manager runs. The original exports no member of it (only
// IBehaviorManager's GetCurrentDirective / SetCurrentDirective name it), so no export macro:
// a dllexport POD would still export its implicit operator=.
struct IDirectiveInfo
{
    DirectiveInfoKind Kind;
    // CBaseOp::Priority (Server's SubmitDirective, CLaunchAction); rewritten by
    // SetDirectivePriority.
    pub::AI::DirectivePriority Priority;
    // The behavior id the directive selects (Server's SubmitDirective OpType -> id table;
    // FleeBehavior tests it for BEHAVIOR_GOTO / BEHAVIOR_DOCK).
    unsigned BehaviorID;

    unsigned GetBehaviorID() const { return BehaviorID; }
};

// ============================================================================
// Enums used by IFACE classes
// ============================================================================

// The status IObjInspect::GetEquipmentStatus fills, written by CEquip::GetStatus and
// CELauncher::GetStatus.
//
//   Flags       bit flags written with the (dst & ~m) | (src & m) idiom: the
//               EQUIP_STATUS_FLAG_* bits. CELauncher then tests (Flags & 0x6) to decide
//               whether to bother with the ammo checks.
//   EquipFlags  equipment-specific flags. CELauncher ORs the LAUNCHER_STATUS_* bits into it.
//
// The field names are the port's: nothing about EquipStatus is exported.
struct EquipStatus
{
    unsigned char Flags;        // EQUIP_STATUS_FLAG_* bits, see above
    unsigned EquipFlags;        // LAUNCHER_STATUS_* bits from CELauncher::GetStatus

    // The original's default constructor: clears the low 3 bits of Flags and the low 29 bits
    // of EquipFlags (IObjInspectImpl.cpp). Nothing in the port calls it.
    void InitBits();
};

// Bit names are likewise the port's.
unsigned char const EQUIP_STATUS_FLAG_ACTIVE = 0x01;      // CEquip::IsActive
unsigned char const EQUIP_STATUS_FLAG_DESTROYED = 0x02;   // CEquip::IsDestroyed
unsigned char const EQUIP_STATUS_FLAG_DISABLED = 0x04;    // CEquip::IsDisabled

// CELauncher::GetStatus EquipFlags bits.
unsigned const LAUNCHER_STATUS_REFIRE_ELAPSED = 0x02;     // RefireDelayElapsed
unsigned const LAUNCHER_STATUS_INSUFFICIENT_AMMO = 0x04;  // AmmoNeedsMet == false
unsigned const LAUNCHER_STATUS_POWER_NEEDS_MET = 0x08;     // PowerNeedsMet

// The selector of IObjInspect::GetEquipmentVal; the value it writes depends on the equipment
// type.
enum EquipmentValType
{
    EQUIP_VAL_POWER_DRAW = 0,          // gun / engine / thruster power draw, power chargeRate
    EQUIP_VAL_HULL_DAMAGE_PER_FIRE = 1,  // projectiles per fire * munition hullDamage
    EQUIP_VAL_REFIRE_DELAY = 2,        // gun archetype refireDelay
    EQUIP_VAL_AMMO_COUNT = 3,
    EQUIP_VAL_CAPACITY = 4,           // power plant Capacity
    EQUIP_VAL_RANGE = 5,              // munition / radar / tractor range
    EQUIP_VAL_MUNITION_KIND = 6,       // int: an EquipMunitionKind
    EQUIP_VAL_CARGO_SCAN_RANGE = 7,
    EQUIP_VAL_MUZZLE_VELOCITY = 8,
    EQUIP_VAL_AUTO_TURRET = 9,         // byte: gun archetype auto-turret flag
    EQUIP_VAL_SEEKER = 0xA,           // byte: munition seeker != 0
    EQUIP_VAL_TARGET_ID = 0xB          // int: CEGun::GetTarget's object id, or 0
};

// The answer of GetEquipmentVal(EQUIP_VAL_MUNITION_KIND).
enum EquipMunitionKind
{
    MUNITION_KIND_PLAIN = 0,            // munition without a seeker
    MUNITION_KIND_SEEKER = 1,
    MUNITION_KIND_TORPEDO = 2,          // HPType HP_TYPE_TORPEDO
    MUNITION_KIND_CRUISE_DISRUPTOR = 3,
};

struct EquipmentVal
{
    float Value;
    unsigned short EquipID;
};

// The docking terminal types (the enumerators are the port's). GetDockHardpoints answers
// Archetype::CEqObjArchetype::DockingSphere::Type, filled from the berth table (berth 1,
// moor_small 3, moor_medium 4, moor_large 5, ring / pad 6, jump 7, airlock 8; no match 0);
// pub::SpaceObj::GetTerminalInfo answers the same value. pub::AI::CDirectiveLaunchOp::
// TerminalType takes Content's [ObjList] Launch keywords: NONE 0, BERTH 1, PAD 2, MOOR_* 3..5,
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
// IObjInspect / IObjAffect — abstract interfaces (pure virtual only)
// ============================================================================

// Defined below; the slot signatures need the name first.
struct IObjRW;

// ScanList is declared in UtilityEquip.h, next to CEScanner, which holds one.

// IObjInspect -- pure virtual query methods on game objects, all const, in the original's
// order.
//
// Not members of this interface: a destructor (IObjInspectImpl's destructor overrides
// IObjAffect's, the second base) and IObjInspectImpl's private non-virtual FindEquipment.
//
// GetTransform and GetOrientation have one shared body in the original, so both slots return
// the same address and their order here (transform, then orientation) changes nothing.
struct IObjInspect
{
    // Nested enumerator callback types, for EnumerateCargo and EnumerateSubtargets.
    struct CCargoEnumerator  // retail: CargoEnumerator
    {
        // IObjInspectImpl::EnumerateCargo passes a reference to a copy of the equip id, the
        // archetype pointer (not its id) and the CECargo count. The one implementation,
        // CRepairManager::Enumerate, reads the id through the reference and calls
        // arch->GetClassType().
        virtual bool Enumerate(unsigned short const& id, Archetype::CEquipmentArchetype const* arch, int count) = 0;
    };
    struct CSubtargetEnumerator  // retail: SubtargetEnumerator
    {
        virtual bool EnumerateEquip(unsigned short id, unsigned type) = 0;
        virtual bool EnumerateSubpart(unsigned short id, unsigned collisionGroup) = 0;
    };
    virtual Vector const& GetPosition() const = 0;
    virtual Vector GetVelocity() const = 0;
    virtual Vector GetAngularVelocity() const = 0;
    virtual Transform const& GetTransform() const = 0;
    virtual Matrix const& GetOrientation() const = 0;
    virtual Vector GetCenterOfMass() const = 0;
    virtual int GetSubObjCenterOfMass(unsigned short subID, Vector& outCenter) const = 0;
    virtual long GetIndex() const = 0;
    // The const-qualified return is the original's.
    virtual unsigned int const GetID() const = 0;
    virtual int GetGoodID(unsigned& outID) const = 0;
    virtual int GetArchetypeExtents(Vector& minimum, Vector& maximum) const = 0;
    virtual int GetPhysicalRadius(float& radius, Vector& center) const = 0;
    virtual float GetMass() const = 0;
    virtual bool IsTargetable() const = 0;
    virtual bool IsDying() const = 0;
    virtual int GetStatus(float& hitPts, float& maxHitPts) const = 0;
    virtual int GetStatus(float& health) const = 0;
    virtual int GetShieldStatus(float& curHealth, float& maxHealth, bool& active) const = 0;
    virtual int GetShieldStatus(float& health, bool& active) const = 0;
    virtual int GetThrottle(float& outThrottle) const = 0;
    virtual int GetAxisThrottle(Vector& outThrottle) const = 0;
    virtual int GetNudgeVec(Vector& outVec) const = 0;
    virtual int GetStrafeDir(StrafeDir& outDir) const = 0;
    virtual int IsCruiseActive(bool& outCruise, bool& outCharging) const = 0;
    virtual int IsCruiseActive(bool& outActive) const = 0;
    virtual int AreThrustersActive(bool& outActive) const = 0;
    virtual int GetAttitudeTowards(float& outAtt, IObjInspect const* other) const = 0;
    virtual int GetAttitudeTowardsSymmetrical(float& outAtt, IObjInspect const* other,
                                                  float& outReverse) const = 0;

    virtual int GetReputation(float& outRep, Uint const& groupID) const = 0;
    virtual int GetTarget(IObjRW*& outTarget) const = 0;
    virtual int GetSubtarget(unsigned short& outSub) const = 0;
    virtual int GetSubtargetCenterOfMass(Vector& outCenter) const = 0;
    virtual int GetRank(Uint& outRank) const = 0;
    virtual int GetAffiliation(Uint& outAffil) const = 0;
    virtual int GetType(Uint& outType) const = 0;
    virtual int GetBase(Uint& outBase) const = 0;
    virtual int GetDockTarget(Uint& outDock) const = 0;
    virtual int GetPower(float& outPower) const = 0;
    virtual int GetZoneProps(unsigned long& outProps) const = 0;
    virtual float GetScannerInterference() const = 0;
    virtual int GetHoldLeft(float& outHold) const = 0;
    virtual int EnumerateCargo(CCargoEnumerator* cargoEnumerator) const = 0;
    virtual int GetData(void const*& outData) const = 0;
    virtual int GetFormationOffset(Vector& outOffset) const = 0;
    virtual int GetFormationLeader(IObjRW*& outLeader) const = 0;
    virtual int GetFollowOffset(Vector& outOffset) const = 0;
    virtual int GetFollowLeader(IObjRW*& outLeader) const = 0;
    virtual bool IsPlayer() const = 0;
    virtual int GetHardpoint(char const* name, Vector* pos, Matrix* orient) const = 0;
    virtual bool HasDockHardpoints() const = 0;
    virtual int GetDockHardpoints(int index, TerminalType* type, Transform* xformA,
                                     Transform* xformB, Transform* xformC,
                                     float* distance) const = 0;

    virtual float GetTimeToAccelerate(float from, float to, float dt,
                                         ThrustEquipType type) const = 0;

    virtual float GetDistanceTravelled(float speed, float dt, float accel,
                                         ThrustEquipType type) const = 0;

    virtual float GetProjectedThrottle(float speed, ThrustEquipType type) const = 0;
    virtual float GetSpeed(float throttle, ThrustEquipType type) const = 0;
    virtual float GetInitialSpeedToCoastDistance(float speed, bool stop) const = 0;
    virtual float GetTimeToAccelerateAngularly(float from, float to, float dt) const = 0;
    virtual float GetTimeToAccelerateAngularly(float from, float to, float dt,
                                                    float maxSpeed) const = 0;

    virtual float GetAngularDistanceTravelled(float from, float to, float dt) const = 0;
    virtual float GetAngularDistanceTravelled(float from, float to, float dt,
                                                  float maxSpeed) const = 0;

    virtual float GetAngularSpeedXY(float speed, float maxSpeed) const = 0;
    virtual float GetAngularSpeedZ(float speed) const = 0;
    virtual float GetProjectedAxisThrottleXY(float speed) const = 0;
    virtual float GetProjectedAxisThrottleZ(float speed) const = 0;
    virtual float GetMaxBankAngle() const = 0;
    virtual int GetScanlist(ScanList const*& outList, Uint type, bool flag) const = 0;
    virtual int GetTgtLeadFirePos(unsigned short const& equipID, Vector& outPos) const = 0;
    virtual int IsPointingAt(bool& outIsPointing, unsigned short const& equipID,
                               float angle) const = 0;

    virtual int CanPointAt(bool& outCanPoint, unsigned short const& equipID,
                              Vector const& point, float angle) const = 0;

    virtual int FindEquipment(unsigned short* const buf, Uint maxCount, Uint typeMask) const = 0;
    virtual int GetEquipmentStatus(EquipStatus& outStatus, unsigned short const& id) const = 0;
    virtual int GetEquipmentVal(EquipmentVal& outVal, unsigned short const& id,
                                   EquipmentValType type, float param) const = 0;

    virtual int ScanCargo(IObjRW* scanner, EquipDescVector& outCargo) const = 0;
    virtual int EnumerateSubtargets(CSubtargetEnumerator* subtargetEnumerator) const = 0;
    virtual int GetLaneDirection(Transform const& xform, bool* outDir) const = 0;
    virtual int GetRingSide(Transform const& xform, bool* outSide) const = 0;
    virtual int TraverseRings(Uint& outRing, bool forward) const = 0;
    virtual int IsUsingTradelane(bool* outUsing) const = 0;
    virtual int GetLaneStart(IObjInspect const* self, IObjInspect const*& outLane,
                               Vector& outStart, Vector& outEnd) const = 0;

    virtual bool GenerateFollowOffset(IObjInspect const* leader, Transform& outXform) const = 0;
    virtual int GetAtmosphereRange(float& outRange) const = 0;
    virtual int GetToughness() const = 0;
    virtual int GetBehaviorID() const = 0;
    virtual int GetFormationFollowers(IObjRW** const outFollowers, Uint maxCount) const = 0;
    virtual CObject const* Cobject() const = 0;
};

// The original Common.dll exports every member of std::vector<IObjInspect*>; the port
// reproduces that export.
// The definition is in IObjInspectImpl.cpp; other modules import it through this declaration.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::vector<IObjInspect*>;
#endif
