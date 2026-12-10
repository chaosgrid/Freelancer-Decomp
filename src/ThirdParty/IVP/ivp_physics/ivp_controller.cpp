// Controller helpers: the free functions that keep an IVP_Simulation_Unit in sync when an
// IVP_Controller is attached, detached or changes its cores, and the IVP_Controller_Motion
// implementation.
//
// They walk the controller's associated cores (get_associated_controlled_cores).
// Functions taking an IVP_Simulation_Unit* live in ivp_simulation_unit.cpp.
//
// Retail: Common.dll (Ipion physics), IVP_Controller.

#include "ivp_controller.h"
#include "ivp_core.h"
#include "ivp_simulation_unit.h"
#include "ivp_real_object.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>

// Detaches the controller from every associated core (backward), tracking the
// last core's OwningSimUnit (detach does not change it). If there was one:
// TOPOLOGY_CHANGED is set, so the unit's next PSI step rebalances it
// (rebalance_and_clear_topology_flag), then -- unless the second argument is
// nonzero -- update last-motion times if awake, else revive.
// Retail: 0x06348f60
void IVP_Controller_Detach_From_All_Cores(IVP_Controller* Controller, int SkipFinalWakeCheck)
{
    IVP_U_Vector<IVP_Core>* Cores = Controller->get_associated_controlled_cores();
    IVP_Simulation_Unit* SimUnit = nullptr;

    for (int i = static_cast<int>(Cores->n_elems) - 1; i >= 0; --i)
    {
        IVP_Core* Core = Cores->ElementAt(i);
        Core->detach_controller(Controller);
        SimUnit = Core->OwningSimUnit;        // read after the detach
    }

    if (SimUnit == nullptr)
    {
        return;
    }

    SimUnit->mark_topology_changed();

    if (SkipFinalWakeCheck != 0)
    {
        return;
    }

    if (static_cast<int8_t>(SimUnit->State & 0xFF) < IVP_MT_NOT_SIM)
    {
        SimUnit->update_cores_last_motion_time();
    }
    else
    {
        IVP_Core* FirstCore = SimUnit->Cores.ElementAt(0);
        SimUnit->revive_if_sleeping(FirstCore->Environment);
    }
}

// Only the first associated core's OwningSimUnit gets the same "update
// last-motion times if awake, else revive" dispatch; no-op without cores.
// Retail: 0x06348fe0
void IVP_Controller_Wake_Or_Refresh_Associated_Sim_Unit(IVP_Controller* Controller)
{
    IVP_U_Vector<IVP_Core>* Cores = Controller->get_associated_controlled_cores();
    if (Cores->n_elems == 0)
    {
        return;
    }

    IVP_Core* FirstCore = Cores->ElementAt(0);
    IVP_Simulation_Unit* SimUnit = FirstCore->OwningSimUnit;

    if (static_cast<int8_t>(SimUnit->State & 0xFF) < IVP_MT_NOT_SIM)
    {
        SimUnit->update_cores_last_motion_time();
    }
    else
    {
        IVP_Core* UnitFirstCore = SimUnit->Cores.ElementAt(0);
        SimUnit->revive_if_sleeping(UnitFirstCore->Environment);
    }
}

// EnvironmentPtrHolder is read once at the end and dereferenced for the
// IVP_Environment* handed to revive_if_sleeping. The only caller,
// PhySys::CController::Register, passes the address of the core's
// controller_manager->environment, so the function matches Ipion's
// IVP_Controller_Manager::announce_controller_to_environment with the
// manager as the first argument.
//
// Walks every core associated with Controller (backward). Cores with
// (Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0 are skipped entirely (no register_controller call
// either). For every OTHER core: AND-accumulates its MovementState low byte
// into MovementByteAcc (init 8); tracks the previous iteration's
// OwningSimUnit as PrevSimUnit, and whenever two consecutive valid cores
// disagree on SimUnit, merges them (absorbing the newer one into
// PrevSimUnit and freeing the now-empty absorbed unit's vector buffers +
// memory, the same pattern as IVP_Simulation_Unit::detach_core), then
// unconditionally re-registers the core with the controller
// (IVP_Core::register_controller). After the walk: if any merge
// happened, rebuilds PrevSimUnit's controller buckets from scratch; if the
// accumulated verdict ended up below 8 (at least one processed core is
// non-static), revives PrevSimUnit if it was asleep.
// Retail: 0x06349040
void IVP_Controller_Reconcile_Associated_Cores(IVP_Environment* const* EnvironmentPtrHolder, IVP_Controller* Controller)
{
    IVP_U_Vector<IVP_Core>* Cores = Controller->get_associated_controlled_cores();

    IVP_Simulation_Unit* PrevSimUnit = nullptr;
    bool MergeHappened = false;
    int MovementByteAcc = 8;

    for (int i = static_cast<int>(Cores->n_elems) - 1; i >= 0; --i)
    {
        IVP_Core* Core = Cores->ElementAt(i);
        if ((Core->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0)
        {
            continue; // dying/invalid core -- skipped entirely, not even re-registered
        }

        MovementByteAcc &= static_cast<int8_t>(Core->MovementState & 0xFF);
        IVP_Simulation_Unit* CurrentSimUnit = Core->OwningSimUnit;

        if (PrevSimUnit != nullptr && CurrentSimUnit != PrevSimUnit)
        {
            // Two neighbouring cores in the SAME controller's associated-list
            // disagree on their owning unit -- merge them.
            PrevSimUnit->absorb_cores_from(CurrentSimUnit);
            if (CurrentSimUnit != nullptr)
            {
                // The unit's destructor body (clear_controller_buckets, then
                // both vector buffers) and operator delete, as in
                // IVP_Simulation_Unit::detach_core.
                CurrentSimUnit->free_vector_buffers();
                ::operator delete(CurrentSimUnit);
            }
            MergeHappened = true;
        }
        else if (PrevSimUnit == nullptr)
        {
            PrevSimUnit = CurrentSimUnit;
        }

        Core->register_controller(Controller);
    }

    if (MergeHappened)
    {
        PrevSimUnit->clear_controller_buckets();
        PrevSimUnit->rebuild_controller_buckets();
    }

    if (MovementByteAcc < 8)
    {
        PrevSimUnit->revive_if_sleeping(*EnvironmentPtrHolder);
    }
}

// ============================================================================
// IVP_Controller_Independent / IVP_Controller_Motion (declared in ivp_controller.h).
// IVP_Controller_Golem (FLControllerGolem.cpp) derives from Motion.
// ============================================================================

// Variables local to this file.
namespace
{
    // The one IVP_U_Vector<IVP_Core> every independent controller hands out from
    // get_associated_controlled_cores. Constructed empty by a static initializer and destroyed
    // at exit; nothing ever adds an element.
    IVP_U_Vector<IVP_Core> G_IndependentControlledCores;
} // namespace

// Returns the shared empty vector.
// Retail: 0x06285a60
IVP_U_Vector<IVP_Core>* IVP_Controller_Independent::get_associated_controlled_cores()
{
    return &G_IndependentControlledCores;
}

// Retail: 0x06342c80
IVP_Controller_Motion::IVP_Controller_Motion(IVP_Real_Object* InBody,
                                             IVP_Controller_Motion_Parms const& Parms)
{
    // Zero target position and identity target quaternion. The hesse words of
    // CurrentTargetPosition, MaxTranslationForce and MaxTorque are never written, as in the
    // original.
    CurrentTargetPosition.set(0.0f, 0.0f, 0.0f);
    CurrentTargetQuat.x = 0.0f;
    CurrentTargetQuat.y = 0.0f;
    CurrentTargetQuat.z = 0.0f;
    CurrentTargetQuat.w = 1.0f;

    MaxTranslationForce.set(Parms.MaxTranslationForce[0],
                            Parms.MaxTranslationForce[1],
                            Parms.MaxTranslationForce[2]);

    // Parms.MaxTorque is one scalar broadcast across all three axes.
    MaxTorque.set(Parms.MaxTorque, Parms.MaxTorque, Parms.MaxTorque);

    ForceFactor = Parms.ForceFactor;
    DampFactor = Parms.DampFactor;
    TorqueFactor = Parms.TorqueFactor;
    AngularDampFactor = Parms.AngularDampFactor;

    // No null test on the body.
    Environment = InBody->environment;
    Body = InBody;
    Core = InBody->core;

    IVP_Controller_Manager_Add_Controller_To_Core(this, Core);
}

// IVP_Controller_Manager::add_controller_to_core: IVP_Core::register_controller with no
// null test.
// Retail: 0x06349020
void IVP_Controller_Manager_Add_Controller_To_Core(IVP_Controller* Controller, IVP_Core* Core)
{
    Core->register_controller(Controller);
}

// IVP_Controller_Manager::remove_controller_from_core, the same over
// IVP_Core::detach_controller.
// Retail: 0x06349030
void IVP_Controller_Manager_Remove_Controller_From_Core(IVP_Controller* Controller, IVP_Core* Core)
{
    Core->detach_controller(Controller);
}

// Removes the controller from its core, with no test on the core.
// Retail: 0x06342fd0
IVP_Controller_Motion::~IVP_Controller_Motion()
{
    IVP_Controller_Manager_Remove_Controller_From_Core(this, Core);
}

// Deletes this through the virtual destructor; the core argument is ignored.
// Inherited by the golem and both leaves. Core is not cleared first: the destructor
// detaches from the dying core.
// Retail: 0x06342fc0
void IVP_Controller_Motion::core_is_going_to_be_deleted_event(IVP_Core* DeletedCore)
{
    (void)DeletedCore;
    delete this;
}

// IVP_Controller_Motion's priority, below PhySys::Controller's IVP_CP_MOTION (1500).
// No IVP_CONTROLLER_PRIORITY enumerator is confirmed for 500.
constexpr IVP_CONTROLLER_PRIORITY MOTION_CONTROLLER_PRIORITY = (IVP_CONTROLLER_PRIORITY)500;

// Retail: 0x06285a70
IVP_CONTROLLER_PRIORITY IVP_Controller_Motion::get_controller_priority()
{
    return MOTION_CONTROLLER_PRIORITY;
}

// The same PD servo as IVP_Controller_Golem::do_simulation_controller (FLControllerGolem.cpp)
// minus its extrapolation step, body-shift correction, error accumulator and both teleport
// gates, and with one different term: the angular damping uses AngularDampFactor where the
// golem uses DampFactor. It never runs on a live golem (the golem overrides it), but the
// class is concrete.
// Retail: 0x06342d60
void IVP_Controller_Motion::do_simulation_controller(IVP_Event_Sim* EventSim,
                                                     IVP_U_Vector<IVP_Core>* AffectedCores)
{
    (void)AffectedCores;  // never read

    float const Dt = EventSim->delta_time;
    float const IDt = EventSim->i_delta_time;

    // Delta = (CurrentTargetPosition - MWorldFCore.vv) * ForceFactor, each component formed
    // in double and rounded once.
    IVP_U_Point Delta;
    Delta.k[0] = (float)(((double)CurrentTargetPosition.k[0] - Core->MWorldFCore.vv.k[0]) * ForceFactor);
    Delta.k[1] = (float)(((double)CurrentTargetPosition.k[1] - Core->MWorldFCore.vv.k[1]) * ForceFactor);
    Delta.k[2] = (float)(((double)CurrentTargetPosition.k[2] - Core->MWorldFCore.vv.k[2]) * ForceFactor);

    // Delta += Core->Speed * float(-(DampFactor * dt)): f*v2[i] + v1[i] in double,
    // rounded once.
    float const NegDampDt = -(DampFactor * Dt);
    Delta.k[0] = (float)((double)NegDampDt * Core->Speed.x + Delta.k[0]);
    Delta.k[1] = (float)((double)NegDampDt * Core->Speed.y + Delta.k[1]);
    Delta.k[2] = (float)((double)NegDampDt * Core->Speed.z + Delta.k[2]);

    // Per-axis force clamp, z -> x, (1/dt)^2 kept in double: when |Mass * Delta[i] *
    // (1/dt)^2| >= Max[i] (less or unordered skips), Delta[i] = +-InvMass * dt * dt * Max[i]
    // with the sign of Delta[i].
    {
        double const IDtSquared = (double)IDt * IDt;
        for (int Axis = 2; Axis >= 0; --Axis)
        {
            double const AxisForce = fabs((double)Core->Mass * Delta.k[Axis] * IDtSquared);
            if (AxisForce >= MaxTranslationForce.k[Axis])
            {
                double Clamped = (double)Core->InvMass * Dt * Dt * MaxTranslationForce.k[Axis];
                if (Delta.k[Axis] < 0.0f)
                    Clamped = -Clamped;
                Delta.k[Axis] = (float)Clamped;
            }
        }
    }

    // Speed[i] = float((1/dt)*Delta[i] + Speed[i]).
    Core->Speed.x = (float)((double)IDt * Delta.k[0] + Core->Speed.x);
    Core->Speed.y = (float)((double)IDt * Delta.k[1] + Core->Speed.y);
    Core->Speed.z = (float)((double)IDt * Delta.k[2] + Core->Speed.z);

    // Invert CurrentTargetQuat, Rel = inverse * QWorldFCoreNext, rotation-error vector --
    // the same three calls as the golem's do_simulation_controller.
    IVP_U_Quat InvTargetQuat;
    InvTargetQuat.set_invert_unit(&CurrentTargetQuat);

    IVP_U_Quat RelativeQuat;
    RelativeQuat.set_mult_quat(&InvTargetQuat, &Core->QWorldFCoreNext);

    IVP_U_Point RelativeQuatXYZ;
    RelativeQuatXYZ.set(RelativeQuat.x, RelativeQuat.y, RelativeQuat.z);
    IVP_U_Point RotError;
    IVP_DoubleAsinVector(&RelativeQuatXYZ, &RotError);

    // ((w*w' + z*z') + y*y') + x*x' of the core and target quaternions, in double.
    double const QuatDot =
        (((double)Core->QWorldFCoreNext.w * CurrentTargetQuat.w
          + (double)Core->QWorldFCoreNext.z * CurrentTargetQuat.z)
         + (double)Core->QWorldFCoreNext.y * CurrentTargetQuat.y)
        + (double)Core->QWorldFCoreNext.x * CurrentTargetQuat.x;

    // scale = (1/dt) * TorqueFactor in double, negated when the dot is >= 0 (a NaN dot
    // keeps the sign), as in the golem; then RotError[i] = float(RotError[i] * scale).
    double RotScale = (double)IDt * TorqueFactor;
    if (QuatDot >= 0.0)
        RotScale = -RotScale;

    RotError.k[0] = (float)(RotError.k[0] * RotScale);
    RotError.k[1] = (float)(RotError.k[1] * RotScale);
    RotError.k[2] = (float)(RotError.k[2] * RotScale);

    // float((-AngularDampFactor) * RotSpeed[i] + RotError[i]).
    float RotDelta[3];
    RotDelta[0] = (float)(-(double)AngularDampFactor * Core->RotSpeed.x + RotError.k[0]);
    RotDelta[1] = (float)(-(double)AngularDampFactor * Core->RotSpeed.y + RotError.k[1]);
    RotDelta[2] = (float)(-(double)AngularDampFactor * Core->RotSpeed.z + RotError.k[2]);

    // Torque clamp, z -> x, all products in double: when |(1/dt) * RotInertia[i] *
    // RotDelta[i]| >= MaxTorque[i], RotDelta[i] = +-InvRotInertia[i] * dt * MaxTorque[i]
    // with the sign of the torque.
    {
        float const RotInertiaAxis[3] = {Core->RotInertia.x, Core->RotInertia.y,
                                         Core->RotInertia.z};
        float const InvRotInertiaAxis[3] = {Core->InvRotInertia.x, Core->InvRotInertia.y,
                                            Core->InvRotInertia.z};
        for (int Axis = 2; Axis >= 0; --Axis)
        {
            double const AxisTorque = (double)IDt * RotInertiaAxis[Axis] * RotDelta[Axis];
            if (fabs(AxisTorque) >= MaxTorque.k[Axis])
            {
                double Clamped = (double)InvRotInertiaAxis[Axis] * Dt * MaxTorque.k[Axis];
                if (AxisTorque < 0.0)
                    Clamped = -Clamped;
                RotDelta[Axis] = (float)Clamped;
            }
        }
    }

    Core->RotSpeed.x = RotDelta[0] + Core->RotSpeed.x;
    Core->RotSpeed.y = RotDelta[1] + Core->RotSpeed.y;
    Core->RotSpeed.z = RotDelta[2] + Core->RotSpeed.z;
}
