// Action_Land: the IAction a client Ship's action list runs after the Ship asked to land on a
// dock (CClientShipGameobj::RequestLand, FUN_00543b40). It also rides the ship's physics as a
// PhySys::Controller and flies the ship into the dock for three seconds.
//
// Retail: freelancer.exe, Client\space\ship.cpp (.text 0x00542b70-0x00542f03).

#pragma once

//   struct Action_Land : IAction, PhySys::Controller   sizeof 0x50 (IAction::operator new(0x50)),
//                                                          RTTI .?AUAction_Land@@
//   The port's object is 0x4c bytes and its member offsets are 4 lower than retail's: its
//   PhySys::CController base leaves out retail's unused +0x0c. The same holds for
//   CAction_JumpOut below.
//   IAction face    .rdata:005dfc98 = {LAB_00542d10 get_id "Land", LAB_00542da0 update,
//                                      FUN_00542d20 deleting dtor}
//   Controller face .rdata:005dfc78 = {Controller thunks 005b734a / 005b7344 / 005b733e,
//                                      IVP defaults 0043d930 (1.0f) / 0053aaa0 (RET 8),
//                                      LAB_00542e10 do_simulation_controller,
//                                      LAB_00547400 (SUB ECX,8 -> FUN_00542d20)}

#include "Common/Equip.h"
#include "Common/ActionDB.h"  // IAction
#include "Common/Csys.h"   // Matrix
#include "Common/PhySys.h" // PhySys::Controller, IVP_Event_Sim
#include "X86Math/X86Math.h"       // Quaternion

class CClientGameobj;
class CClientShipGameobj;
struct CEqObj;

struct CAction_Land : public IAction, public PhySys::CController  // retail: Action_Land
{
public:
    // FUN_00542b70. Dock is the dock's object narrowed to a CEqObj by the caller.
    CAction_Land(CClientShipGameobj* inShip, CEqObj* dock);
    // FUN_00542d40 (body) / FUN_00542d20 (deleting).
    ~CAction_Land() override;

    // LAB_00542d10: "Land".
    char const* GetID() const override;
    // LAB_00542da0. Always true: the action list never drops it.
    bool Update(float dt) override;

protected:
    // LAB_00542e10 -- the Controller face's slot 4.
    void do_simulation_controller(IVP_Event_Sim* eventSim,
                                  IVP_U_Vector<IVP_Core>* coreList) override;

private:
    CClientGameobj* m_Gameobj;   // +0x14  the landing Ship gameobj (the ctor's first argument)
    unsigned m_BaseID;           // +0x18  the dock's CEqObj::m_DockingPointBaseID (+0x164)
    float m_Elapsed;             // +0x1c  0 at construction, + Dt every update
    float m_Speed;               // +0x20  |velocity| at construction
    bool m_NoDockingCamera;     // +0x24  !dock->eqobjarch()->m_DockingCamera (+0x81)
    Matrix m_Orient;             // +0x28  the dock's launch orientation, columns 0 and 2 negated
};

// freelancer.exe ship.cpp .text:00542f10-00543316: CAction_JumpOut, the IAction the Ship's jump
// out (CClientShipGameobj::BeginJumpOut, FUN_00543530) puts on its action list. As a
// PhySys::Controller it swings the ship from where it was to the gate's jump-out hardpoint over
// the gate's JumpOutTime, easing in (t squared), then marks itself done; its update keeps the
// controller awake until then and drops the action after.
//
//   struct CAction_JumpOut : IAction, PhySys::Controller   sizeof 0x64 (IAction::operator
//                                                            new(0x64))
//   IAction face    .rdata:005dfcc8 = {LAB_00543100 get_id "JumpOut", FUN_00543190 update,
//                                      FUN_00543110 deleting dtor}
//   Controller face .rdata:005dfca8 = {Controller thunks 005b734a / 005b7344 / 005b733e,
//                                      IVP defaults 0043d930 / 0053aaa0,
//                                      LAB_005431c0 do_simulation_controller,
//                                      LAB_005473f0 (SUB ECX,8 -> FUN_00543110)}
// Retail size 0x60.
struct CAction_JumpOut : public IAction, public PhySys::CController
{
public:
    // FUN_00542f10. Duration is the ship effect's JumpOutTime and GateType the gate solar's
    // get_type (0 without a gate).
    CAction_JumpOut(CClientShipGameobj* inShip, float inDuration, unsigned inGateType);
    // FUN_00543130 (body) / FUN_00543110 (deleting).
    ~CAction_JumpOut() override;

    // LAB_00543100: "JumpOut".
    char const* GetID() const override;
    // FUN_00543190. Dt is not read.
    bool Update(float dt) override;

protected:
    // LAB_005431c0 -- the Controller face's slot 4.
    void do_simulation_controller(IVP_Event_Sim* eventSim,
                                  IVP_U_Vector<IVP_Core>* coreList) override;

private:
    unsigned m_GateType;              // +0x14  bit 0x800: keep the start orientation (no slerp)
    float m_Elapsed;                  // +0x18  0 at construction, + delta_time every sim step
    float m_Duration;                 // +0x1c
    CClientShipGameobj* m_Ship;       // +0x20
    Quaternion m_StartRotation;      // +0x24  the ship's orientation at construction
    Vector m_StartPosition;           // +0x34  the ship's position at construction
    Quaternion m_EndRotation;        // +0x40  the jump effect's +0xa8 orientation (else the ship's)
    Vector m_EndPosition;             // +0x50  the jump effect's +0xa8 position (else the ship's)
    bool m_Done;                     // +0x5c  set once Elapsed passes Duration
};

// CClientShipGameobj::RequestLand is declared in Objects/ClientShipGameobj.h (FUN_00543b40).

// DAT_00678b68 -- ship.cpp's 3DMathEngine, acquired on first use; shared by the actions above
// and the Ship draw LAB_00546050.
CI3DMathEngine* GetShipMathEngine();
