// The IVP_Controller family of Common.dll: the Ipion physics controller bases (IVP_Controller,
// IVP_Controller_Dependent, IVP_Controller_Independent, IVP_Controller_Motion,
// IVP_Controller_Golem) that the game's physics controllers derive from.
//
// Public header (src/ThirdParty/IVP/ivp_physics/ivp_controller.h only includes it): Common.dll exports
// classes built on these bases (CRemotePhysicsController, PhySys::Controller, the engine
// controllers) and Server.dll dynamic_casts CObject::GolemController, so the hierarchy is a
// cross-DLL contract.
//
// Retail: Common.dll, the Ipion IVP library.

#pragma once

#include "../../ThirdParty/IVP/ivp_utility/ivp_u_vector.h"
#include "../../ThirdParty/IVP/ivp_utility/ivp_math.h"
#include "../../ThirdParty/IVP/ivp_physics/ivp_core.h"  // IVP_Time, passed by value to reset_time

// The third-party Ipion IVP_Controller family as Common.dll / Server.dll carry it. There are
// two branches under IVP_Controller: IVP_Controller_Dependent (PhySys::Controller and every
// Freelancer controller built on it -- CShip, the equipment controllers, Server's Mine and
// Guided) and IVP_Controller_Independent -> IVP_Controller_Motion -> IVP_Controller_Golem (the
// golem controllers FLControllerGolem and CRemotePhysicsController; the latter also derives
// from CRemotePhysicsSimulation).
//
// IVP_Core's destructor calls core_is_going_to_be_deleted_event(IVP_Core*) on every attached
// controller when (Flags & 0xC) != 4.
//
// The destructor is declared last, in the original's virtual function order.
class IVP_Core;
class IVP_Environment;

// IVP_Event_Sim -- the per-PSI simulation event handed to every controller's
// do_simulation_controller. The environment's controller step fills delta_time,
// i_delta_time and environment; the per-unit controller loop sets sim_unit to the
// simulation unit whose controllers are being run. The friction controllers test and
// rewrite that unit's State.
class IVP_Simulation_Unit;
class IVP_Event_Sim
{
public:
    float delta_time;               // IVP_Environment::delta_time
    float i_delta_time;             // IVP_Environment::inv_delta_time
    IVP_Environment* environment;
    IVP_Simulation_Unit* sim_unit;  // set by the per-unit controller loop
};

// IVP's controller-priority enum, the return type of get_controller_priority; a global-scope
// enum. Values are the original's, names the IVP SDK's: PhySys::Controller returns 1500
// (IVP_CP_MOTION); the friction system's controllers (IVP_ListManager in ivp_mindist.h) give 0
// for the static friction handle, 600 for the friction system itself and 2000 for the energy
// handle.
enum IVP_CONTROLLER_PRIORITY
{
    IVP_CP_NONE = 0,
    IVP_CP_STATIC_FRICTION = 0,
    IVP_CP_DYNAMIC_FRICTION = 600,
    IVP_CP_GRAVITY = 1000,          // IVP_Standard_Gravity_Controller
    IVP_CP_MOTION = 1500,
    IVP_CP_ENERGY_FRICTION = 2000
};

// IVP_Controller -- the base of every physics controller. No data members.
class IVP_Controller
{
public:
    // Not pure: an empty inline default. IVP_Core's teardown calls it.
    virtual void core_is_going_to_be_deleted_event(IVP_Core* Core) { (void)Core; }

    // An inline default of this base: every class that does not override it, in Common.dll
    // and in Server.dll (Mine, Guided), carries a copy of the body. So it returns a float and
    // is not pure. Named after Ipion's IVP_Controller, whose second virtual function is
    // get_minimum_simulation_frequency (default 1.0); its other virtual functions line up with
    // the original's one for one.
    virtual float get_minimum_simulation_frequency() { return 1.0f; }

    // The helpers in ivp_controller.cpp walk the vector of cores it returns.
    virtual IVP_U_Vector<IVP_Core>* get_associated_controlled_cores() = 0;

    // Named after Ipion's IVP_Controller::reset_time(IVP_Time offset): the friction system's
    // override (IVP_ListManager) is Ipion's IVP_Friction_System::reset_time loop exactly --
    // pairs backward, dists backward, each dist's own time stamp rebased by the offset.
    // PhySys::Controller and Server.dll's Mine / Guided keep this empty inline default; it is
    // not pure. The argument is one IVP_Time passed by value: IVP_Controller_Golem's override
    // subtracts its two floats from the two halves of its stored IVP_Time, then re-normalises
    // the pair.
    virtual void reset_time(IVP_Time Delta) { (void)Delta; }

    // Named by the six exported overrides (CEEngine, CEThruster, CNudgeEngine, CShip,
    // CSteering, CStrafeEngine). Pure in PhySys::Controller, so every concrete controller
    // overrides it; IVP_Controller_Golem's override is FLControllerGolem's force integrator
    // (FLControllerGolem.cpp). Its only caller is the per-PSI controller loop in
    // ivp_simulation_unit.cpp.
    virtual void do_simulation_controller(IVP_Event_Sim* EventSim, IVP_U_Vector<IVP_Core>* CoreList) = 0;

    // PhySys::Controller's override returns 1500.
    virtual IVP_CONTROLLER_PRIORITY get_controller_priority() = 0;

    // The golem family's core_is_going_to_be_deleted_event and PhySys::RCEnd (on the
    // CRemotePhysicsController it owns) delete controllers through it.
    virtual ~IVP_Controller() {}
};

class IVP_Real_Object;
class Vector;
struct FLControllerGolemParms;  // the stack-built tuning block, src/Game/Common/Physics/PhySysInternal.h

// ============================================================================
// IVP_Controller_Dependent -- the direct base of PhySys::Controller.
// ============================================================================
// Adds no virtual function, overrides only the destructor and has no data members.
// Header-only on purpose: Server.dll derives Mine/Guided from PhySys::Controller and does
// not link the IVP sources (they are compiled into Common.dll), as the original Server.dll
// carries its own copies of this family's inline defaults.
class IVP_Controller_Dependent : public IVP_Controller
{
public:
    virtual ~IVP_Controller_Dependent() {}
};

// ============================================================================
// IVP_Controller_Independent -- the direct base of IVP_Controller_Motion.
// ============================================================================
// What it contributes is get_associated_controlled_cores, shared by every controller built on it
// (Motion, Golem, FLControllerGolem, CRemotePhysicsController and three other IVP
// controllers). PhySys::Controller's branch (Dependent) returns its own per-object vector
// there instead. No data members.
class IVP_Controller_Independent : public IVP_Controller
{
public:
    virtual ~IVP_Controller_Independent() {}

    // Returns one process-wide IVP_U_Vector<IVP_Core> shared by every independent controller,
    // constructed empty by a static initializer and destroyed at exit. Nothing ever adds to
    // it, so an independent controller controls no cores through this list -- the controller
    // registers itself with its core directly instead (IVP_Core::register_controller, see
    // IVP_Controller_Motion's constructor). Defined in ivp_controller.cpp next to that vector.
    virtual IVP_U_Vector<IVP_Core>* get_associated_controlled_cores() override;
};

// The first part of the golem tuning block -- the part IVP_Controller_Motion's constructor
// reads (Field_0x1c is never read). The name is the port's; the original type name is not
// known. The split mirrors the original's own construction of the block: the golem block's
// initializer first fills these nine floats with their defaults, then adds its own five.
// FLControllerGolemParms (src/Game/Common/Physics/PhySysInternal.h) derives from this.
struct IVP_Controller_Motion_Parms
{
    float ForceFactor;             // default 0.8f
    float DampFactor;              // default 1.0f
    float TorqueFactor;            // default 0.8f
    float AngularDampFactor;       // default 1.0f
    float MaxTranslationForce[3];  // default 1e6f each
    // Default 0.0f; the fourth float of MaxTranslationForce's point, never read by the
    // IVP_Controller_Motion constructor.
    float Field_0x1c;
    float MaxTorque;               // default 1e6f
};

// ============================================================================
// IVP_Controller_Motion -- the direct base of IVP_Controller_Golem.
// ============================================================================
// Concrete: it deletes itself when its core goes away, runs a plain PD servo toward its
// current target pose and reports priority 500. Every field is this class's: its
// constructor writes all of them and the golem layer none.
class IVP_Controller_Motion : public IVP_Controller_Independent
{
public:
    // The first argument is the IVP_Real_Object, not the CObject: both callers (through the
    // golem constructor, in RCBegin and in the golem attach) pass the CObject's physics body.
    IVP_Controller_Motion(IVP_Real_Object* InBody, IVP_Controller_Motion_Parms const& Parms);

    virtual ~IVP_Controller_Motion();

    // ---- IVP_Controller ----
    // `delete this`.
    virtual void core_is_going_to_be_deleted_event(IVP_Core* DeletedCore) override;
    virtual void do_simulation_controller(IVP_Event_Sim* EventSim,
                                          IVP_U_Vector<IVP_Core>* AffectedCores) override;
    virtual IVP_CONTROLLER_PRIORITY get_controller_priority() override;

    // The field notes are in FLControllerGolem.cpp (FIELD NOTES).
public:
    IVP_U_Point CurrentTargetPosition;  // the pose do_simulation_controller servoes to
    IVP_U_Quat CurrentTargetQuat;
    IVP_U_Point MaxTranslationForce;
    IVP_U_Point MaxTorque;
    float ForceFactor;
    float DampFactor;
    float TorqueFactor;
    float AngularDampFactor;
    IVP_Environment* Environment;
    IVP_Real_Object* Body;
    IVP_Core* Core;
};

// ============================================================================
// IVP_Controller_Golem -- the Ipion golem controller.
// ============================================================================
// Abstract; FLControllerGolem (src/Game/Common/Physics/FLControllerGolem.cpp) and
// CRemotePhysicsController are built on it, and each supplies beam_to_target.
// The constructor calls IVP_Controller_Motion's with its own two arguments, then fills
// this class's fields; the destructor destroys nothing of its own. It overrides reset_time
// (rebases TargetPositionTime by an IVP_Time) and do_simulation_controller (the
// extrapolating PD servo; FLControllerGolem keeps it, CRemotePhysicsController overrides it),
// and adds beam_to_target, the leaf's "beam to the target" hook, which
// do_simulation_controller calls with 0 or 1.
class IVP_Controller_Golem : public IVP_Controller_Motion
{
public:
    IVP_Controller_Golem(IVP_Real_Object* InBody, FLControllerGolemParms const& Parms);

    virtual ~IVP_Controller_Golem();

    void set_target_position(Vector const& InTargetPosition, Vector const& InTargetSpeed,
                             IVP_Time const& Time);

    void set_target_quaternion(IVP_U_Quat const* InTargetQuat, IVP_Time const& Time,
                               IVP_U_Quat const* InTargetRotQuatOrNull, float DeltaTime);

    // The argument is never read; the body is
    // Body->beam_object_to_new_position(&CurrentTargetQuat, &CurrentTargetPosition, 1).
    // Called by FLControllerGolem's beam_to_target and by CRemotePhysicsController's
    // do_simulation_controller and beam_to_target.
    void beam_to_current_target(IVP_Event_Sim const* EventSim);

    // ---- IVP_Controller ----
    virtual void reset_time(IVP_Time Delta) override;
    virtual void do_simulation_controller(IVP_Event_Sim* EventSim,
                                          IVP_U_Vector<IVP_Core>* AffectedCores) override;

    // Called from do_simulation_controller with argument 0 (the position gate) and 1 (the
    // orientation gate).
    virtual int beam_to_target(IVP_Event_Sim const* EventSim, int Reason) = 0;

    // The field notes are in FLControllerGolem.cpp.
public:
    float SmoothedPositionErrorSq;
    float TargetPositionTime[2];        // IVP_Time halves (time_base, time_offset)
    float TargetQuatTime[2];
    float InvRotDeltaTime;
    int bHasTargetRotQuat;
    IVP_U_Quat TargetQuat;
    IVP_U_Quat TargetRotQuat;
    IVP_U_Point TargetPosition;
    IVP_U_Point TargetSpeed;
    float MaxDeltaPosition;
    float DeltaOrientation;
    // Copied from the parms by the constructor; nothing reads them.
    float Field_0xc4;                   // copy of the parms' Field_0x2c (10.0f)
    float Field_0xc8;                   // copy of the parms' Field_0x30 (1e20f)
    float Field_0xcc;                   // copy of the parms' Field_0x34 (5.0f)
};

// ============================================================================
// Free functions keeping an IVP_Controller's associated-cores list and the affected
// IVP_Simulation_Unit(s) in sync (ivp_controller.cpp).
// ============================================================================

void IVP_Controller_Detach_From_All_Cores(IVP_Controller* Controller, int SkipFinalWakeCheck);

void IVP_Controller_Wake_Or_Refresh_Associated_Sim_Unit(IVP_Controller* Controller);

// See ivp_controller.cpp for EnvironmentPtrHolder.
void IVP_Controller_Reconcile_Associated_Cores(IVP_Environment* const* EnvironmentPtrHolder, IVP_Controller* Controller);

// IVP_Controller_Manager::add_controller_to_core / remove_controller_from_core --
// forwarders to IVP_Core::register_controller / detach_controller.
void IVP_Controller_Manager_Add_Controller_To_Core(IVP_Controller* Controller, IVP_Core* Core);
void IVP_Controller_Manager_Remove_Controller_From_Core(IVP_Controller* Controller, IVP_Core* Core);

// IVP_Standard_Gravity_Controller::do_simulation_controller is ported next to the
// environment.
