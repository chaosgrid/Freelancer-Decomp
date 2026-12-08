// The power plant and the engine: CEPower, CPhysControllerEquip and CEEngine.
//
// Retail: Common.dll, classes CEPower, CPhysControllerEquip and CEEngine.

#pragma once

#include "Common/Equip.h"
#include "Common/PhySys.h"
#include "Common/RoomData.h"

// Power plant equipment. While it functions, it recharges the owner's power and, on a ship, the
// thrust capacitor.
class COMMON_API CEPower : public CInternalEquip
{
public:
    // Activates the power plant.
    CEPower(CEqObj* ownerObj, unsigned short equipID, Archetype::CPowerArchetype const* arch,
            bool missionFlag);
    CEPower(CEPower const& other);
    virtual ~CEPower();

    // When functioning, adds charge rate * dt to the owner's power, capped at the maximum, and on
    // a ship adds thrust charge rate * dt to the thrust power in the same way. Always calls
    // CEquip::Update.
    virtual bool Update(float dt, unsigned flags) override;
    // These four return the archetype's value, or 0 when the power plant is destroyed.
    float GetChargeRate() const;
    float GetCapacity() const;
    float GetThrustCapacity() const;
    float GetThrustChargeRate() const;
    static CEPower* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEPower const* __cdecl Cast(CEquip const* equip);  // retail: cast

protected:
    Archetype::CPowerArchetype const* PowerArch() const;
};

// Base of the equipment that is also a physics controller: CEEngine, CEThruster, CSteering,
// CNudgeEngine and CStrafeEngine. It records whether the controller is registered with the
// physics system; the destructor unregisters it.
class COMMON_API CPhysControllerEquip : public PhySys::CController
{
public:
    CPhysControllerEquip();
    CPhysControllerEquip(CPhysControllerEquip const& other);
    virtual ~CPhysControllerEquip();
    CPhysControllerEquip& operator=(CPhysControllerEquip const& other);

    virtual bool EnableController() = 0;
    // Unregisters the controller if it is registered. Returns the enabled flag, which is then
    // false.
    virtual bool DisableController();
    virtual bool IsControllerEnabled() const;

protected:
    // Registers the controller for the object and wakes it, unless it is already registered.
    // Returns the enabled flag, which is then true.
    virtual bool ControlObject(CObject* object);

public:
    // The flag itself; IsControllerEnabled is the virtual that derived classes override.
    bool GetControllerEnabled() const { return m_ControllerEnabled; }

private:
    // True while the controller is registered with the physics system.
    bool m_ControllerEnabled;
};

// State of an engine's cruise drive. INotify::ENGINE_CRUISE_STATE_CHANGED carries a pointer to
// the new state.
enum CruiseState : int
{
    CRUISE_STATE_OFF = 0,        // disengaged
    CRUISE_STATE_DISRUPTED = 1,  // disengaged at once; charging is blocked for g_CruiseDisruptTime
    CRUISE_STATE_CHARGING = 2,   // engaged, the charge is running
    CRUISE_STATE_CHARGED = 3,    // engaged and charged
};

// Engine equipment. It is an internal equipment item and a physics controller that applies the
// engine's thrust to the ship each physics step. EnableController, DisableController and
// IsControllerEnabled override the virtual functions of both bases, so calls through either base
// reach them.
class COMMON_API CEEngine : public CInternalEquip, public CPhysControllerEquip
{
public:
    // Collects the exhaust nozzles from the ship's hardpoints, then activates the engine and
    // enables the controller if activation succeeds.
    CEEngine(CShip* ownerShip, unsigned short equipID, Archetype::CEngineArchetype const* arch,
             bool missionFlag);
    CEEngine(CEEngine const& other);
    virtual ~CEEngine();

    static CEEngine* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEEngine const* __cdecl Cast(CEquip const* equip);  // retail: cast
    Archetype::CEngineArchetype const* EngineArch() const;

    // Sets out to the hardpoint name "HpEngine0<index>"; index 10 gives "HpEngine010".
    static void __cdecl BuildNozzleHPName(int index, CacheString& out);

    // True when the engine is active, not disabled, not destroyed, its controller is enabled,
    // and it has a nozzle left or an indestructible archetype.
    virtual bool IsFunctioning() const override;
    // Deactivating first disengages cruise. Then calls CEquip::Activate and enables the
    // controller if that succeeds, or disables it if it fails. Returns the result of
    // CEquip::Activate.
    virtual bool Activate(bool on) override;
    // When functioning: advances the cruise charge timer and sends ENGINE_CRUISE_STATE_CHANGED
    // when the charge completes or a disruption ends; unless flags contain NO_DYNAMICS, wakes the
    // controller when the ship throttle has changed to a non-zero value. Always calls
    // CEquip::Update.
    virtual bool Update(float dt, unsigned flags) override;
    // Engages or disengages cruise and returns whether cruise is engaged. Does nothing when the
    // equipment is inactive or cruise is already in the requested state. Both directions set the
    // ship throttle to 1. An instant engage completes the charge at once; a normal engage starts
    // the charge and seeds the thrust ramp. An instant disengage starts the disruption timer.
    // Each change wakes the controller and sends ENGINE_CRUISE_STATE_CHANGED with the new
    // CruiseState. A normal engage during a disruption sends none.
    bool EngageCruise(bool engage, bool instant);
    // Registers the controller for the owner if the equipment is active; otherwise returns false.
    virtual bool EnableController() override;
    virtual bool DisableController() override;
    // Removes every nozzle on the destroyed sub-object and sends ARCH_GROUP_DESTROYED with
    // subObjID once per removed nozzle.
    virtual void NotifyArchGroupDestroyed(unsigned short subObjID) override;

    float GetLinearDrag() const;
    // The archetype's linear drag plus g_CruiseDrag. Returns double: callers add to the
    // unrounded sum.
    double GetCruiseDrag() const;
    // throttle * thrust multiplier; a negative throttle is first scaled by the reverse fraction.
    // It does not test IsFunctioning.
    float GetThrust(float throttle) const;
    // |throttle| * power draw factor, or 0 when the engine is not functioning.
    float GetPowerDraw(float throttle) const;
    // Ship linear drag * g_CruisingSpeed * the argument. Callers pass the throttle.
    float GetCruiseThrust(float linearDrag) const;
    // Power used per second while cruise is engaged.
    float GetCruisePowerDraw() const;
    bool IsCruiseEngaged() const;
    virtual bool IsControllerEnabled() const override;
    float GetCruiseChargeTimeElapsed() const;
    float GetCruiseChargeTime() const;

protected:
    // Physics callback for one step. When the engine is functioning and the ship has enough power
    // for the step, it takes that power and pushes the ship forward, along its -Z axis.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

public:
    std::vector<ExhaustNozzleInfo> const& NozzleInfos() const { return m_Nozzles; }
    // The raw cruise flag; IsCruiseEngaged tests it for nonzero.
    unsigned char GetCruiseActive() const { return m_CruiseActive; }

private:
    // The port leaves out the unused member noted below; its offset is the original's.
    // One entry per exhaust nozzle hardpoint found at construction. The entries of a destroyed
    // sub-object are removed.
    std::vector<ExhaustNozzleInfo> m_Nozzles;
    // Ship throttle at the last Update that woke the controller.
    float m_LastWakeThrottle;
    // The original has 4 bytes here (+0x48) that the constructor leaves unset and the copy
    // constructor copies; nothing reads them.
    // Elapsed time of the cruise thrust ramp, in seconds. Once cruise is charged,
    // do_simulation_controller adds dt and scales the cruise thrust by
    // min(1, m_CruiseRampElapsed / g_CruiseAccelTime). A normal engage seeds it with
    // g_CruiseAccelTime * thrust multiplier / (ship linear drag * g_CruisingSpeed), the value at
    // which the cruise thrust equals the engine's full-throttle thrust. Disengaging zeroes it.
    float m_CruiseRampElapsed;
    // Cruise charge time in seconds. It counts up from 0 while cruise is engaged; cruise is
    // charged when it reaches the archetype's cruiseChargeTime. A disruption sets it to
    // -g_CruiseDisruptTime; it then counts up to 0 while cruise is off, or on through the charge
    // while cruise is engaged.
    float m_CruiseChargeTimeElapsed;
    // Nonzero while cruise is engaged, also while it charges.
    unsigned char m_CruiseActive;
};
