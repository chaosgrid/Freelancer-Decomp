// The power plant and the engine: CEPower, CPhysControllerEquip and CEEngine.
//
// Retail: Common.dll, classes CEPower, CPhysControllerEquip and CEEngine.

#pragma once

#include "Common/Equip.h"
#include "Common/PhySys.h"
#include "Common/RoomData.h"

// Listing CEPower operator_new(0x20). Type 0x40000. Capacity from Power+0x70.
// Base is CInternalEquip: ??_7CEPower@@6B@ (.rdata:0639ca64) slot 10 is
// CInternalEquip::GetEquipDesc, and ~CEPower (.text:0629f3ea) restamps the CInternalEquip table.
class COMMON_API CEPower : public CInternalEquip
{
public:
    CEPower(CEqObj* ownerObj, unsigned short equipID, Archetype::CPowerArchetype const* arch,
            bool missionFlag);
    // 0x34a90. Adds no fields: CEquip(Other) plus this class's vtable.
    CEPower(CEPower const& other);
    virtual ~CEPower();

    virtual bool Update(float dt, unsigned flags) override;
    float GetChargeRate() const;
    float GetCapacity() const;
    float GetThrustCapacity() const;
    float GetThrustChargeRate() const;
    static CEPower* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEPower const* __cdecl Cast(CEquip const* equip);  // retail: cast

protected:
    // ?PowerArch@CEPower@@IBEPBUPower@Archetype@@XZ (listing 0x3fb90, ICF-shared).
    Archetype::CPowerArchetype const* PowerArch() const;
};

static_assert(sizeof(CEPower) == 0x20, "CEPower sizeof 0x20");

// Defined ahead of CEEngine and CEThruster, which derive from it (CEEngine at +0x20,
// CEThruster at +0x4c); CSteering/CNudgeEngine/CStrafeEngine further down derive from it too.
// CPhysControllerEquip — base equipment physics controller (0x3b090)
class COMMON_API CPhysControllerEquip : public PhySys::CController
{
public:
    CPhysControllerEquip();
    CPhysControllerEquip(CPhysControllerEquip const& other);
    virtual ~CPhysControllerEquip();
    CPhysControllerEquip& operator=(CPhysControllerEquip const& other);

    // ??_7CPhysControllerEquip@@6B@ (listing 0x0639be44..0x0639be50): slot 7 EnableController
    // is _purecall (no ?EnableController@CPhysControllerEquip export), then DisableController,
    // IsControllerEnabled (listing 0x26e60: return retail [this+0x10]) and the protected
    // ControlObject.
    virtual bool EnableController() = 0;
    virtual bool DisableController();
    virtual bool IsControllerEnabled() const;

protected:
    // ?ControlObject@CPhysControllerEquip@@MAE_NPAUCObject@@@Z (listing 0x3b090).
    virtual bool ControlObject(CObject* object);

public:
    bool m_ControllerEnabled; // +0x0c (retail +0x10)
};

// 0x10 (retail 0x14), not 0x14: the base ends at the m_ControllerEnabled byte. The ctor
// (.text:06286e40) writes only m_ControllerEnabled, the copy ctor (.text:06286e70) and operator=
// (.text:06280ad0) stop there, and CEEngine keeps its own member right after this base, at this
// base's +0x10 (retail +0x14; .text:06295cb7, copy .text:06295ad8). The OwnerShip dword at +0x10
// (retail +0x14) belongs to CSteering/CNudgeEngine/CStrafeEngine, whose ctors (.text:062bb5ed,
// 062ad22d, 062bb92d) zero it themselves.
static_assert(sizeof(CPhysControllerEquip) == 0x10, "CPhysControllerEquip sizeof 0x10 (retail 0x14)");
static_assert(offsetof(CPhysControllerEquip, m_ControllerEnabled) == 0x0c, "CPhysControllerEquip+0x0c (retail +0x10)");

// Listing CEEngine operator_new(0x58). Type 0x20000.
// Two bases, as retail's two exported tables say: ??_7CEEngine@@6BCInternalEquip@@@ (.rdata
// 0639ce6c) and ??_7CEEngine@@6BCPhysControllerEquip@@@ (.rdata 0639ce3c). The ctor
// (.text:06295c8c-06295caa) constructs CInternalEquip at +0 and CPhysControllerEquip at +0x20
// (Controller() then [+0x2c (retail +0x30)] = 0), and stamps both tables at
// .text:06295cdc/06295ce3.
// EnableController/DisableController/IsControllerEnabled override the same-named virtuals of
// both bases; slots 7..9 of the second table are the compiler's this-0x20 adjustor thunks
// (.text:06296960.. SUB ECX,0x20; JMP), which is exactly what an override of both produces.
// Slot 4 of the second table (.rdata:0639ce4c) is do_simulation_controller, the protected
// override declared below.
class COMMON_API CEEngine : public CInternalEquip, public CPhysControllerEquip
{
public:
    CEEngine(CShip* ownerShip, unsigned short equipID, Archetype::CEngineArchetype const* arch,
             bool missionFlag);
    // 0x35a40. Deep-copies the nozzle array (exact-fit allocation) and the embedded
    // Controller-region bytes; see the .cpp.
    CEEngine(CEEngine const& other);
    virtual ~CEEngine();

    static CEEngine* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEEngine const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // Listing 0x3fb90 (ICF-shared): return [this+0xc].
    Archetype::CEngineArchetype const* EngineArch() const;

    // 0x36600: formats "HpEngine0<Index>" via vsprintf+StringAlloc.
    static void __cdecl BuildNozzleHPName(int index, CacheString& out);

    // 0x35ee0: IsActive() && !IsDisabled() (+0x10) && !IsDestroyed() &&
    // IsControllerEnabled() (+0x54) && (has a nozzle OR Arch->m_Indestructible).
    virtual bool IsFunctioning() const override;
    // 0x35f60. On deactivate, retail first calls EngageCruise(false, false); then
    // CEquip::Activate, then EnableController()/DisableController() (vtbl+0x4c/+0x50) on
    // success/failure respectively.
    virtual bool Activate(bool on) override;
    // .text:06295fa0..06296113: when functioning, the cruise charge timer and its
    // ENGINE_CRUISE_STATE_CHANGED notifications, then (Flags bit 0 clear) PhySys::Controller::wakeup
    // when the ship throttle changed to a non-zero value; always CEquip::Update.
    virtual bool Update(float dt, unsigned flags) override;
    // .text:06296250..062963db. Non-virtual. Notify codes are ints 3/2/1/0 (integer values, not
    // floats); every state change ends in PhySys::Controller::wakeup.
    bool EngageCruise(bool engage, bool instant);
    // .text:062961a0: if IsActive() (vtbl+4), the virtual ControlObject(Owner) of the
    // CPhysControllerEquip base (vtbl+0x28 of the table at +0x20); else false.
    virtual bool EnableController() override;
    // .text:062961c0: ADD ECX,0x20; JMP CPhysControllerEquip::DisableController.
    virtual bool DisableController() override;
    // 0x36120, slot 7 override. Removes every nozzle record whose leading uint16 equals
    // SubObjId, calling Notify(ARCH_GROUP_DESTROYED, SubObjId) per removal.
    virtual void NotifyArchGroupDestroyed(unsigned short subObjID) override;

    float GetLinearDrag() const;
    // .text:062963e0: FLD Arch+0x74; FADD CRUISE_DRAG -- the sum is returned unrounded in ST0
    // (callers FADD onto it before one FSTP), hence double.
    double GetCruiseDrag() const;
    float GetThrust(float throttle) const;
    float GetPowerDraw(float throttle) const;
    float GetCruiseThrust(float linearDrag) const;
    float GetCruisePowerDraw() const;
    bool IsCruiseEngaged() const;
    // .text:062961d0: MOV AL,[this+0x30] (retail offset) -- the CPhysControllerEquip base's
    // m_ControllerEnabled.
    // Slot 21 of the CInternalEquip table, so CEquip*/CInternalEquip* callers (IsFunctioning's
    // own vtbl[0x54] call) reach it.
    virtual bool IsControllerEnabled() const override;
    float GetCruiseChargeTimeElapsed() const;
    float GetCruiseChargeTime() const;

protected:
    // .text:06296430 (ordinal 2442, protected virtual; `this` is the CPhysControllerEquip
    // subobject at +0x20). Per PSI: when functioning, picks the thrust force and power rate by
    // cruise state (normal throttle thrust while cruise is still charging; the ramped
    // cruise force once charged; plain throttle thrust otherwise), drains Power by
    // rate * dt (no push if that would go negative), and pushes along -Z of the ship.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

public:
    // .text:06295a30 (ordinal 1867, ICF-folded with accessory::get_materials):
    // `LEA EAX,[this+0x34]; RET` (retail offset) -- the exhaust nozzle vector.
    std::vector<ExhaustNozzleInfo> const& NozzleInfos() const { return m_Nozzles; }

    // The port's CPhysControllerEquip base is 4 bytes smaller than retail's (PhySys::CController
    // leaves out retail's unused +0x0c), so every member below sits 4 lower than in retail.
    // +0x20 .. +0x2f: the CPhysControllerEquip base (m_ControllerEnabled at +0x2c, retail +0x30).
    // +0x30 (retail +0x34): retail's VC6 std::vector<ExhaustNozzleInfo> (allocator byte, then
    // begin/end/capacity at retail +0x38/+0x3c/+0x40; element stride 0x3c ==
    // sizeof(ExhaustNozzleInfo)). The ctor appends through FUN_06296640 (.text:06295d67), the
    // dtor frees retail +0x38 (.text:06295e7d). No retail ABI: a modern std::vector, so the
    // fields below sit at these offsets only where the vector is 0x10 bytes; they are reached
    // by name.
    std::vector<ExhaustNozzleInfo> m_Nozzles; // +0x30 (retail +0x34)
    // +0x40 (retail +0x44): the ship throttle (CShip::m_Throttle) the last time Update woke the
    // controller (.text:062960d6..06296101: a changed, non-zero throttle calls wakeup() and is
    // stored here).
    float m_LastWakeThrottle;
    unsigned char m_Opaque48[0x4];      // +0x44 (retail +0x48)  never written by the ctor
                                        // (.text:06295c40)
    // +0x48 (retail +0x4c): the cruise thrust ramp's elapsed time. do_simulation_controller
    // adds dt once the charge is done and scales cruise thrust by it / CRUISE_ACCEL_TIME
    // (capped at 1). A non-instant EngageCruise seeds it with CRUISE_ACCEL_TIME *
    // m_ThrustMultiplier / (ShipLinearDrag * CRUISING_SPEED), the point where the ramp matches
    // full throttle thrust; disengage zeroes it.
    float m_CruiseRampElapsed;
    float m_CruiseChargeTimeElapsed;    // +0x4c (retail +0x50)
    unsigned char m_CruiseActive;      // +0x50 (retail +0x54)  CShip::is_cruise_active
                                       // (+0x51..+0x53 padding)
};

static_assert(offsetof(CEEngine, m_Nozzles) == 0x30, "CEEngine+0x30 nozzle vector");
