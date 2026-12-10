// The steering equipment of a ship: CSteering, CNudgeEngine and CStrafeEngine.
//
// Retail: Common.dll, classes CSteering, CNudgeEngine and CStrafeEngine.

#pragma once

#include "Common/EngineEquip.h"
#include "Common/StrafeDir.h"
#include "IVP/ivp_controller.h"

// CSteering — ship steering controller (pitch/yaw/roll torques)
class COMMON_API CSteering : public CPhysControllerEquip
{
public:
    CSteering();
    CSteering(CSteering const& other);
    virtual ~CSteering();
    CSteering& operator=(CSteering const& other);

    virtual bool EnableController() override;

    bool Activate(bool on);
    bool IsActive() const;
    // The product is left unrounded and every caller in CShip divides by it directly, hence
    // double.
    double GetAxisSteeringTorque(unsigned axis, float factor) const;
    Vector const& GetAxisThrottle() const;
    void SetAxisThrottle(Vector const& throttle);
    void SetOwner(CShip* ship);

protected:
    // When IsControllerEnabled(), m_Active and m_AxisThrottle is non-zero: the throttle is
    // taken into the ship's frame (CI3DMathEngine::InverseRotate), scaled per axis by the ship
    // archetype's SteeringTorqueX/Y/Z, rotated back out (CI3DMathEngine::Rotate) and applied
    // with PhySys::CController::Rotate.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

    // Protected static, as in the original.
    static float const AXIS_CHANGE_THRESHOLD;

private:
    CShip* m_OwnerShip;
    bool m_Active;
    Vector m_AxisThrottle;
};

// CNudgeEngine — lightweight controller that applies a nudge vector to a ship
class COMMON_API CNudgeEngine : public CPhysControllerEquip
{
public:
    CNudgeEngine();
    CNudgeEngine(CNudgeEngine const& other);
    virtual ~CNudgeEngine();
    CNudgeEngine& operator=(CNudgeEngine const& other);

    virtual bool EnableController() override;

    bool Activate(bool on);
    bool IsActive() const;
    Vector GetNudgeVec() const;
    void SetNudgeVec(Vector const& vec);
    void SetOwner(CShip* ship);

protected:
    // When IsControllerEnabled(), m_Active and m_CurrentNudge is non-zero (length squared
    // compared with 0.0, not with NUDGE_CHANGE_THRESHOLD): the nudge is rotated into world
    // space (CI3DMathEngine::Rotate by the ship's transform), scaled by the ship archetype's
    // NudgeForce and pushed.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

    // Protected static, as in the original.
    static float const NUDGE_CHANGE_THRESHOLD;

private:
    CShip* m_OwnerShip;
    bool m_Active;
    Vector m_CurrentNudge;
};

// CStrafeEngine — strafe thruster controller
class COMMON_API CStrafeEngine : public CPhysControllerEquip
{
public:
    CStrafeEngine();
    CStrafeEngine(CStrafeEngine const& other);
    virtual ~CStrafeEngine();
    CStrafeEngine& operator=(CStrafeEngine const& other);

    virtual bool EnableController() override;

    StrafeDir GetStrafe() const;
    void SetStrafe(StrafeDir dir);
    void SetOwner(CShip* ship);

protected:
    // While m_CurrentStrafe is set: drains the ship archetype's StrafePowerUsage * dt from the
    // ship's thrust power (or, when the pool cannot cover it, drops m_CurrentStrafe to
    // STRAFE_NONE) and pushes StrafeForce along -/+ the ship's X column (STRAFE_LEFT /
    // STRAFE_RIGHT) or +/- its Y column (STRAFE_UP / STRAFE_DOWN).
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

private:
    CShip* m_OwnerShip;
    StrafeDir m_CurrentStrafe;
};
