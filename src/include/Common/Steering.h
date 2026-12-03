// The steering equipment of a ship: CSteering, CNudgeEngine and CStrafeEngine.
//
// Retail: Common.dll, classes CSteering, CNudgeEngine and CStrafeEngine.

#pragma once

#include "Common/EngineEquip.h"
#include "Common/StrafeDir.h"
#include "IVP/ivp_controller.h"

// CSteering — ship steering controller (pitch/yaw/roll torques) (0x5b5e0)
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
    // .text:062bb610: the product is left unrounded in ST0 and every retail caller (CShip,
    // 062b3d25..062b4717) FDIVs it directly, hence double.
    double GetAxisSteeringTorque(unsigned axis, float factor) const;
    Vector const& GetAxisThrottle() const;
    void SetAxisThrottle(Vector const& throttle);
    void SetOwner(CShip* ship);

protected:
    // .text:062bb7c0 (ordinal 2446, protected virtual, slot 4). When IsControllerEnabled(),
    // bActive and m_AxisThrottle is non-zero: the throttle is taken into the ship's frame
    // (CI3DMathEngine::InverseRotate), scaled per axis by Archetype::Ship::SteeringTorque{X,Y,Z},
    // rotated back out (CI3DMathEngine::Rotate) and applied with PhySys::Controller::rotate.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

    // ?AXIS_CHANGE_THRESHOLD@CSteering@@1MB: protected static.
    static float const AXIS_CHANGE_THRESHOLD;

public:
    CShip* m_OwnerShip;        // +0x10 (retail +0x14)
    bool m_Active;            // +0x14 (retail +0x18)  (+0x15..+0x17 alignment padding, never
                              // written)
    Vector m_AxisThrottle;     // +0x18 (retail +0x1c)
};

static_assert(offsetof(CSteering, m_OwnerShip) == 0x10, "CSteering+0x10");
static_assert(sizeof(CSteering) == 0x24, "CSteering sizeof 0x24 (retail 0x28)");
static_assert(offsetof(CSteering, m_Active) == 0x14, "CSteering+0x14");
static_assert(offsetof(CSteering, m_AxisThrottle) == 0x18, "CSteering+0x18");

// CNudgeEngine — lightweight controller that applies a nudge vector to a ship (0x5b7e0)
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
    // .text:062ad340 (ordinal 2444, protected virtual, slot 4). When IsControllerEnabled(),
    // bActive and m_CurrentNudge is non-zero (length squared compared with 0.0, not with
    // NUDGE_CHANGE_THRESHOLD): the nudge is rotated into world space (CI3DMathEngine::Rotate by
    // the ship's transform), scaled by Archetype::Ship::m_NudgeForce and pushed.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

    // ?NUDGE_CHANGE_THRESHOLD@CNudgeEngine@@1MB: protected static.
    static float const NUDGE_CHANGE_THRESHOLD;

public:
    CShip* m_OwnerShip;        // +0x10 (retail +0x14)
    bool m_Active;            // +0x14 (retail +0x18)  (+0x15..+0x17 alignment padding, never
                              // written)
    Vector m_CurrentNudge;     // +0x18 (retail +0x1c)
};

static_assert(offsetof(CNudgeEngine, m_OwnerShip) == 0x10, "CNudgeEngine+0x10");

static_assert(sizeof(CNudgeEngine) == 0x24, "CNudgeEngine sizeof 0x24 (retail 0x28)");
static_assert(offsetof(CNudgeEngine, m_Active) == 0x14, "CNudgeEngine+0x14");
static_assert(offsetof(CNudgeEngine, m_CurrentNudge) == 0x18, "CNudgeEngine+0x18");

// CStrafeEngine — strafe thruster controller (0x5b920)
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
    // .text:062bb960 (ordinal 2447, protected virtual, slot 4). While m_CurrentStrafe is set:
    // drains Archetype::Ship::m_StrafePowerUsage * dt from CShip::m_ThrustPower (or, when the pool
    // cannot cover it, drops m_CurrentStrafe to STRAFE_NONE) and pushes m_StrafeForce along -/+ the
    // ship's X column (Left/Right) or +/- its Y column (Up/Down).
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

public:
    CShip* m_OwnerShip;        // +0x10 (retail +0x14)
    StrafeDir m_CurrentStrafe; // +0x14 (retail +0x18)
};

static_assert(offsetof(CStrafeEngine, m_OwnerShip) == 0x10, "CStrafeEngine+0x10");

static_assert(sizeof(CStrafeEngine) == 0x18, "CStrafeEngine sizeof 0x18 (retail 0x1c)");
static_assert(offsetof(CStrafeEngine, m_CurrentStrafe) == 0x14, "CStrafeEngine+0x14");
