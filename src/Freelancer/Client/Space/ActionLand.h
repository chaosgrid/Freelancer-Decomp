// CAction_Land: the IAction a client Ship's action list runs after the Ship asked to land on a
// dock (CClientShipGameobj::RequestLand). It also rides the ship's physics as a
// PhySys::CController and flies the ship into the dock for three seconds.
//
// Retail: freelancer.exe, Client\space\ship.cpp.

#pragma once

#include "Common/Equip.h"
#include "Common/ActionDB.h"
#include "Common/Csys.h"
#include "Common/PhySys.h"
#include "X86Math/X86Math.h"

class CClientGameobj;
class CClientShipGameobj;
struct CEqObj;

struct CAction_Land : public IAction, public PhySys::CController  // retail: Action_Land
{
public:
    // dock is the dock's object narrowed to a CEqObj by the caller.
    CAction_Land(CClientShipGameobj* inShip, CEqObj* dock);
    ~CAction_Land() override;

    // "Land".
    char const* GetID() const override;
    // Always true: the action list never drops it.
    bool Update(float dt) override;

protected:
    // Called by the physics on every simulation step.
    void do_simulation_controller(IVP_Event_Sim* eventSim,
                                  IVP_U_Vector<IVP_Core>* coreList) override;

private:
    CClientGameobj* m_Gameobj;   // the landing Ship gameobj (the ctor's first argument)
    unsigned m_BaseID;           // the dock's GetDockTarget()
    float m_Elapsed;             // 0 at construction, + dt every update
    float m_Speed;               // |velocity| at construction
    bool m_NoDockingCamera;     // !dock->Eqobjarch()->DockingCamera
    Matrix m_Orient;             // the dock's launch orientation, columns 0 and 2 negated
};

// CAction_JumpOut: the IAction the Ship's jump out (CClientShipGameobj::BeginJumpOut) puts on
// its action list. As a PhySys::CController it swings the ship from where it was to the gate's
// jump-out hardpoint over the gate's JumpOutTime, easing in (t squared), then marks itself done;
// its update keeps the controller awake until then and drops the action after.
struct CAction_JumpOut : public IAction, public PhySys::CController
{
public:
    // inDuration is the ship effect's JumpOutTime and inGateType the gate solar's type (0
    // without a gate).
    CAction_JumpOut(CClientShipGameobj* inShip, float inDuration, unsigned inGateType);
    ~CAction_JumpOut() override;

    // "JumpOut".
    char const* GetID() const override;
    // dt is not read.
    bool Update(float dt) override;

protected:
    // Called by the physics on every simulation step.
    void do_simulation_controller(IVP_Event_Sim* eventSim,
                                  IVP_U_Vector<IVP_Core>* coreList) override;

private:
    unsigned m_GateType;              // OBJ_JUMP_HOLE: keep the start orientation (no slerp)
    float m_Elapsed;                  // 0 at construction, + delta_time every sim step
    float m_Duration;
    CClientShipGameobj* m_Ship;
    Quaternion m_StartRotation;      // the ship's orientation at construction
    Vector m_StartPosition;           // the ship's position at construction
    Quaternion m_EndRotation;        // the jump effect's gate hardpoint orientation (else the ship's)
    Vector m_EndPosition;             // the jump effect's gate hardpoint position (else the ship's)
    bool m_Done;                     // set once m_Elapsed passes m_Duration
};

// CClientShipGameobj::RequestLand is declared in Objects/ClientShipGameobj.h.

// The ship code's 3D math engine, acquired on first use; shared by the actions above and the
// Ship draw.
CI3DMathEngine* GetShipMathEngine();
