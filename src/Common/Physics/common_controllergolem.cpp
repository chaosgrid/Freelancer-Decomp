// FLControllerGolem, the force controller that pulls a physics body toward a target pose, and
// the defaults of its FLControllerGolemParms tuning struct.
//
// The controller sits at CObject+0x60 and integrates forces and torques each simulation step
// (do_simulation_controller), or teleports the body when it is too far off (beam_to_target).
// CRemotePhysicsController (common_remotephysics.cpp) is its other subclass.
//
// Retail: Common.dll, class FLControllerGolem.

#include "Physics/common_physys_internal.h"

using namespace CmnPhySys;

// ============================================================================
// FLControllerGolem -- the force controller at CObject+0x60
// ============================================================================
//
// The class name is from RTTI: vftable .rdata:0639c1c8, COL 063a70e0, type descriptor
// .data:063eb0f8 ".?AVFLControllerGolem@@".
//
// VTABLE (8 slots, .rdata:0639c1c8). The indices follow PhySys::Controller's vftable
// (.rdata:0639b60c), whose exported get_controller_priority sits at +0x14, slot 5:
//   [0] +0x00  core_is_going_to_be_deleted_event -- LAB_06342fc0, delete-self through slot 6.
//   [1] +0x04  LAB_0627cd20, inherited from PhySys::Controller (loads a fixed .rdata float).
//              Not overridden, not ported.
//   [2] +0x08  get_associated_controlled_cores -- LAB_06285a60, the global vector DAT_0658a9e8
//              (IVP_Controller_Independent's).
//   [3] +0x0c  LAB_063435f0, IVP_Controller_Golem::reset_time (rebases +0x64/+0x68).
//   [4] +0x10  do_simulation_controller -- LAB_06343150, the per-tick force/torque integrator.
//   [5] +0x14  get_controller_priority -- LAB_06285a70, 500 (IVP_Controller_Motion's).
//   [6] +0x18  scalar deleting destructor -- FUN_062890d0.
//   [7] +0x1c  beam_to_target -- LAB_06288950; _purecall in the abstract base (063a53dc). The
//              integrator's teleport fallback (see beam_to_target).

// FLControllerGolemParms is declared in common_physys_internal.h (PhySys::RCBegin builds one
// too).

// FUN_06342c40 + FUN_06343020: the two-stage default constructor of the tuning struct.
void CmnPhySys::FLControllerGolemParmsInit(FLControllerGolemParms& parms)
{
    // FUN_06342c40 zeroes nine dwords first, then sets the non-zero defaults.
    parms.ForceFactor = 0.8f;
    parms.DampFactor = 1.0f;
    parms.TorqueFactor = 0.8f;
    parms.AngularDampFactor = 1.0f;
    parms.MaxTranslationForce[0] = 1.0e6f;
    parms.MaxTranslationForce[1] = 1.0e6f;
    parms.MaxTranslationForce[2] = 1.0e6f;
    parms.Field_0x1c = 0.0f;
    parms.MaxTorque = 1.0e6f;

    // FUN_06343020
    parms.maxDeltaPosition = 10.0f;
    parms.deltaOrientation = 1.5707964f;
    parms.Field_0x2c = 10.0f;
    parms.Field_0x30 = 1.0e20f;
    parms.Field_0x34 = 5.0f;
}

// IVP_Event_Sim, the context every controller's slot 4 receives (built by FUN_063499c0,
// dispatched by FUN_063496a0), is declared in ivp_controller.h.
static_assert(offsetof(IVP_Event_Sim, i_delta_time) == 0x04, "IVP_Event_Sim+0x04");
static_assert(offsetof(IVP_Event_Sim, environment) == 0x08, "IVP_Event_Sim+0x08");

// IVP_Controller_Golem is declared in ivp_controller.h. Retail has the abstract
// IVP_Controller_Golem (vftable 063a53dc) with two leaves, FLControllerGolem (0639c1c8) and
// CRemotePhysicsController (0639ba38, server_pub.h), over
// IVP_Controller_Motion : IVP_Controller_Independent : IVP_Controller (CHDs 063a70d0 /
// 063a6af8). Motion owns +0x04..+0x5c (ctor/dtor FUN_06342c80 / FUN_06342fd0), the golem layer
// +0x60..+0xcc. The base classes have no data members, so the retail offsets hold in the port
// (asserted below).
//
// Field notes:
// - CurrentTargetPosition (+0x04) / CurrentTargetQuat (+0x14), Motion's: zero vector and
//   identity quaternion from FUN_06342c80. The golem's slot 4 recomputes them every tick as the
//   target pose extrapolated to now (TargetPosition + dt*TargetSpeed; TargetQuat or the slerp
//   toward TargetRotQuat) and reads them back for the errors. Deviation: retail never
//   initialises the +0x10 pad; zeroed here.
// - Motion +0x24..+0x5c come from the parms (MaxTranslationForce +0x10..+0x18, MaxTorque +0x20
//   broadcast, the four factors +0x00..+0x0c) and the body (Environment = IVP_Object+0x18,
//   Core = IVP_Real_Object+0x98). The +0x30 / +0x40 pads are unwritten.
// - SmoothedPositionErrorSq (+0x60): an exponentially decaying (0.9f, DAT_063a53fc) sum of the
//   squared position error, written by slot 4. Nothing in the golem cluster reads it back; its
//   consumer, if any, was not found.
// - TargetPositionTime / TargetQuatTime (+0x64 / +0x6c): an IVP_Time copied as two raw dwords.
//   Slot 4 subtracts them as two separate floats ((lo - +0x64) + (hi - +0x68)), which is what
//   settles IVP_Time as a float pair. Kept as float[2] so the asserted offsets cannot shift;
//   [0] time_base, [1] time_offset.
// - InvRotDeltaTime +0x74 (1.0f default), bHasTargetRotQuat +0x78, TargetQuat +0x7c and
//   TargetRotQuat +0x8c (identity), TargetPosition +0x9c and TargetSpeed +0xac (zeroed, pads
//   unwritten), MaxDeltaPosition +0xbc, DeltaOrientation +0xc0, Field_0xc4/c8/cc from parms
//   +0x2c/+0x30/+0x34 (10.0f / 1e20f / 5.0f in practice).

// The leaf. Its constructor is inlined into FUN_06288e60 (vftable stamped right after
// FUN_06343050 returns); the scalar deleting destructor FUN_062890d0 jumps into FUN_06343120,
// so the leaf destructor adds nothing.
class CFLControllerGolem : public IVP_Controller_Golem  // retail: FLControllerGolem
{
public:
    CFLControllerGolem(IVP_Real_Object* inBody, FLControllerGolemParms const& parms)
        : IVP_Controller_Golem(inBody, parms)
    {
    }

    virtual ~CFLControllerGolem() {}

    // LAB_06288950, vftable slot 7.
    virtual int beam_to_target(IVP_Event_Sim const* eventSim, int reason) override;
};

static_assert(sizeof(IVP_Time) == 8, "IVP_Time is the 8 bytes retail copies verbatim");
static_assert(sizeof(CFLControllerGolem) == 0xd0, "CFLControllerGolem is operator_new(0xd0) at .text:06288f67");
static_assert(offsetof(IVP_Controller_Motion, CurrentTargetPosition) == 0x04, "golem+0x04");
static_assert(offsetof(IVP_Controller_Motion, CurrentTargetQuat) == 0x14, "golem+0x14");
static_assert(offsetof(IVP_Controller_Motion, MaxTranslationForce) == 0x24, "golem+0x24");
static_assert(offsetof(IVP_Controller_Motion, MaxTorque) == 0x34, "golem+0x34");
static_assert(offsetof(IVP_Controller_Motion, ForceFactor) == 0x44, "golem+0x44");
static_assert(offsetof(IVP_Controller_Motion, AngularDampFactor) == 0x50, "golem+0x50");
static_assert(offsetof(IVP_Controller_Motion, Environment) == 0x54, "golem+0x54");
static_assert(offsetof(IVP_Controller_Motion, Body) == 0x58, "golem+0x58");
static_assert(offsetof(IVP_Controller_Motion, Core) == 0x5c, "golem+0x5c");
static_assert(offsetof(IVP_Controller_Golem, SmoothedPositionErrorSq) == 0x60, "golem+0x60");
static_assert(offsetof(IVP_Controller_Golem, TargetPositionTime) == 0x64, "golem+0x64");
static_assert(offsetof(IVP_Controller_Golem, TargetQuatTime) == 0x6c, "golem+0x6c");
static_assert(offsetof(IVP_Controller_Golem, InvRotDeltaTime) == 0x74, "golem+0x74");
static_assert(offsetof(IVP_Controller_Golem, bHasTargetRotQuat) == 0x78, "golem+0x78");
static_assert(offsetof(IVP_Controller_Golem, TargetQuat) == 0x7c, "golem+0x7c");
static_assert(offsetof(IVP_Controller_Golem, TargetRotQuat) == 0x8c, "golem+0x8c");
static_assert(offsetof(IVP_Controller_Golem, TargetPosition) == 0x9c, "golem+0x9c");
static_assert(offsetof(IVP_Controller_Golem, TargetSpeed) == 0xac, "golem+0xac");
static_assert(offsetof(IVP_Controller_Golem, MaxDeltaPosition) == 0xbc, "golem+0xbc");
static_assert(offsetof(IVP_Controller_Golem, Field_0xcc) == 0xcc, "golem+0xcc");

// Slot 2 (LAB_06285a60) is IVP_Controller_Independent's; the golem does not declare it.

// FUN_06348f50 (IVP_Controller_Manager::ensure_core_to_be_in_simulation) and FUN_0634bb90
// (IVP_Environment::add_revive_core) are IVP_Controller_Manager_Ensure_Core_To_Be_In_Simulation
// / IVP_Environment::add_revive_core in src/IVP/ivp_physics/ivp_environment.cpp.

// FUN_06343050. Both arguments go unchanged to the IVP_Controller_Motion constructor
// FUN_06342c80; this level then fills +0x60..+0xcc.
IVP_Controller_Golem::IVP_Controller_Golem(IVP_Real_Object* inBody, FLControllerGolemParms const& parms)
    : IVP_Controller_Motion(inBody, parms)
{
    // FUN_06343050's own share.
    SmoothedPositionErrorSq = 0.0f;
    InvRotDeltaTime = 1.0f;
    bHasTargetRotQuat = 0;

    TargetQuat.x = 0.0f;
    TargetQuat.y = 0.0f;
    TargetQuat.z = 0.0f;
    TargetQuat.w = 1.0f;
    TargetRotQuat.x = 0.0f;
    TargetRotQuat.y = 0.0f;
    TargetRotQuat.z = 0.0f;
    TargetRotQuat.w = 1.0f;

    // Retail leaves the fourth floats (+0xa8, +0xb8) unwritten; so does the port.
    TargetPosition.set(0.0f, 0.0f, 0.0f);
    TargetSpeed.set(0.0f, 0.0f, 0.0f);

    MaxDeltaPosition = parms.maxDeltaPosition;
    DeltaOrientation = parms.deltaOrientation;
    Field_0xc4 = parms.Field_0x2c;
    Field_0xc8 = parms.Field_0x30;
    Field_0xcc = parms.Field_0x34;

    // The two IVP_Time stamps (+0x64..+0x70) are not written here either; every creator
    // primes them at once with set_target_position / set_target_quaternion.
}

// FUN_06343120, a tail jump to the IVP_Controller_Motion destructor FUN_06342fd0 (which
// detaches the controller). Scalar deleting wrapper FUN_06343100; the leaves use FUN_062890d0
// (FLControllerGolem) and FUN_06285a80 (CRemotePhysicsController).
IVP_Controller_Golem::~IVP_Controller_Golem()
{
}

// LAB_063435f0, vftable slot 3, shared by both leaves. Moves set_target_position's stamp
// (+0x64/+0x68) back by Delta and renormalises the fractional half into [0, 1]; TargetQuatTime
// is not touched. The carry loop runs on strictly greater, the borrow loop on !(x >= 0)
// (unordered enters it). x87: the loop tests use the unrounded difference, except the borrow
// entry test, which reloads the stored float.
void IVP_Controller_Golem::reset_time(IVP_Time delta)
{
    TargetPositionTime[0] -= delta.time_base;

    double offset = (double)TargetPositionTime[1] - (double)delta.time_offset;
    TargetPositionTime[1] = (float)offset;

    while (offset > 1.0)
    {
        TargetPositionTime[0] += 1.0f;
        offset = (double)TargetPositionTime[1] - 1.0;
        TargetPositionTime[1] = (float)offset;
    }

    if (TargetPositionTime[1] >= 0.0f) // the stored float
        return;

    do
    {
        TargetPositionTime[0] -= 1.0f;
        offset = (double)TargetPositionTime[1] + 1.0;
        TargetPositionTime[1] = (float)offset;
    } while (!(offset >= 0.0));
}

// FUN_06343580 (__thiscall). Argument order from the call sites (FUN_06288e60 at 0628909c,
// AnimDB::Update at 0627e2c3).
void IVP_Controller_Golem::set_target_position(Vector const& inTargetPosition,
                                               Vector const& inTargetSpeed,
                                               IVP_Time const& time)
{
    // Retail copies the stamp as two raw dwords.
    TargetPositionTime[0] = time.time_base;
    TargetPositionTime[1] = time.time_offset;

    TargetPosition.set(inTargetPosition.x, inTargetPosition.y, inTargetPosition.z);   // +0x9c
    TargetSpeed.set(inTargetSpeed.x, inTargetSpeed.y, inTargetSpeed.z);               // +0xac

    // FUN_06348f50: enqueue the core for wakeup. No test on Core.
    IVP_Controller_Manager_Ensure_Core_To_Be_In_Simulation(Core);
}

// FUN_06343670 (__thiscall). The call sites pass the IVP-ordered quaternion, the same IVP_Time
// as the position call, and 0, 0.
void IVP_Controller_Golem::set_target_quaternion(IVP_U_Quat const* inTargetQuat,
                                                 IVP_Time const& time,
                                                 IVP_U_Quat const* inTargetRotQuatOrNull,
                                                 float deltaTime)
{
    // (X,Y,Z,W) order, straight onto IVP_U_Quat's x/y/z/w (+0x7c).
    TargetQuat.x = inTargetQuat->x;
    TargetQuat.y = inTargetQuat->y;
    TargetQuat.z = inTargetQuat->z;
    TargetQuat.w = inTargetQuat->w;

    // The 1.0f numerator is DAT_063a53d0.
    if (inTargetRotQuatOrNull != nullptr)
    {
        TargetRotQuat.x = inTargetRotQuatOrNull->x;
        TargetRotQuat.y = inTargetRotQuatOrNull->y;
        TargetRotQuat.z = inTargetRotQuatOrNull->z;
        TargetRotQuat.w = inTargetRotQuatOrNull->w;
        bHasTargetRotQuat = 1;
        InvRotDeltaTime = 1.0f / deltaTime;
    }
    else
    {
        bHasTargetRotQuat = 0;
        // InvRotDeltaTime (+0x74) is left as it was, as in retail.
    }

    // A separate stamp from set_target_position's, copied after the branch.
    TargetQuatTime[0] = time.time_base;
    TargetQuatTime[1] = time.time_offset;

    // FUN_06348f50, no test on Core.
    IVP_Controller_Manager_Ensure_Core_To_Be_In_Simulation(Core);
}

// ============================================================================
// LAB_06343150 -- vftable slot 4, do_simulation_controller.
// ============================================================================
// Dispatched by the per-PSI controller loop FUN_063496a0 (ivp_simulation_unit.cpp).
//
// A critically damped PD servo that drags the body onto the extrapolated target pose by direct
// edits of Core->Speed and Core->RotSpeed (never SpeedChange/RotSpeedChange). Per axis:
//     Speed    += (ForceFactor*posErr + DampFactor*dt*(targetVel - vel)) / dt
//     RotSpeed += TorqueFactor*rotErr/dt - DampFactor*RotSpeed
// with both increments clamped per axis to MaxTranslationForce / MaxTorque as real forces and
// torques, and a teleport (beam_to_target) when either error exceeds MaxDeltaPosition /
// DeltaOrientation.
//
// x87 gates (all reproduced, NaN included):
// - Position teleport on |posErr|^2 strictly greater than MaxDeltaPosition^2; NaN keeps going.
// - Force and torque clamps run on >= the bound; the sign is restored by a copysign against
//   0.0f (DAT_063a53d4), not a compare with the bound.
// - Orientation teleport: the operands are reversed from the position gate
//   (DeltaOrientation^2 < |rotErr|^2 teleports).
// - The torque scale is negated when the quaternion dot product is >= 0 (C0 clear at
//   06343471): the error is current relative to target, so the correction opposes it, and the
//   dot flips the sign for the other double-cover representation (NaN keeps it positive).
// - The error accumulator decays by 0.9f (DAT_063a53fc).
//
// FPU-stack ordering that matters: the extrapolation keeps two live copies of the elapsed time
// so x multiplies the original dt; position stores come out x, y with z moved as an integer;
// both clamp loops walk z to x. Retail reaches Core's per-axis inertia (Core+0x14) through
// biased addressing (EBP = Core - this), which is why MaxTorque (this+0x34) and RotInertia walk
// in lockstep 0x20 apart.
void IVP_Controller_Golem::do_simulation_controller(IVP_Event_Sim* eventSim,
                                                    IVP_U_Vector<IVP_Core>* affectedCores)
{
    // The affected-core list is never read.
    (void)affectedCores;

    // Retail tests none of EventSim / environment / Body / Core.

    float const dt = eventSim->delta_time;
    float const iDt = eventSim->i_delta_time;
    IVP_Time const& now = eventSim->environment->current_time;

    // Everything retail keeps on the x87 stack is double below; a value is rounded only where
    // retail stores it to a float slot.

    // ---- 1. Extrapolate the stored target pose to this instant ----
    // The stamp halves are subtracted separately (IVP_Time is a float pair).
    double const posElapsed = (((double)(now.time_base) - TargetPositionTime[0])
                               + now.time_offset) - TargetPositionTime[1];

    // Retail's store order: z, x, y.
    CurrentTargetPosition.k[2] = (float)(posElapsed * TargetSpeed.k[2] + TargetPosition.k[2]);
    CurrentTargetPosition.k[0] = (float)(posElapsed * TargetSpeed.k[0] + TargetPosition.k[0]);
    CurrentTargetPosition.k[1] = (float)(posElapsed * TargetSpeed.k[1] + TargetPosition.k[1]);

    if (bHasTargetRotQuat == 0)
    {
        CurrentTargetQuat = TargetQuat;
    }
    else
    {
        // The rotation stamp gives the interpolation parameter, rounded to float as an argument.
        double const quatElapsed = (((double)(now.time_base) - TargetQuatTime[0])
                                    + now.time_offset) - TargetQuatTime[1];
        CurrentTargetQuat.set_interpolate_quat(&TargetQuat, &TargetRotQuat,
                                               (float)(quatElapsed * InvRotDeltaTime));  // FUN_06350df0
    }

    // ---- 2. Position error, and the teleport escape hatch ----
    // Core+0x124..+0x12c is MWorldFCore.vv, the matrix's translation row.
    IVP_U_Point delta;
    delta.k[0] = CurrentTargetPosition.k[0] - Core->MWorldFCore.vv.k[0];
    delta.k[1] = CurrentTargetPosition.k[1] - Core->MWorldFCore.vv.k[1];
    delta.k[2] = CurrentTargetPosition.k[2] - Core->MWorldFCore.vv.k[2];

    // Flag bits 0x0C00 at Body+0x78 clear: the body is offset from its core's origin, so the
    // core-to-object shift is rotated into world space and taken out of the error.
    if ((Body->flags & 0x0C00) == 0)
    {
        IVP_U_Point shiftWorld;
        Core->MWorldFCore.vmult(&Body->shift_core_f_object, &shiftWorld);
        delta.subtract(&delta, &shiftWorld);  // FUN_0628bea0, this = v1 - v2
    }

    // Written out because retail sums (y^2 + z^2) + x^2, not quad_length()'s order. x87: never
    // stored.
    double const deltaQuadLength =
        ((double)(delta.k[1]) * delta.k[1] + (double)(delta.k[2]) * delta.k[2])
        + (double)(delta.k[0]) * delta.k[0];

    SmoothedPositionErrorSq = (float)(
        (double)(SmoothedPositionErrorSq) * (double)(0.9f) + deltaQuadLength);

    if (deltaQuadLength > (double)(MaxDeltaPosition) * MaxDeltaPosition)
    {
        beam_to_target(eventSim, 0);
        return;
    }

    // ---- 3. Linear servo ----
    delta.k[0] *= ForceFactor;
    delta.k[1] *= ForceFactor;
    delta.k[2] *= ForceFactor;

    // Two add_multiple calls (FUN_0628be60, this = v1 + v2*f), the second negated: the velocity
    // error, target minus actual. Each scale is rounded to a float argument.
    float const dampDt = DampFactor * dt;
    delta.k[0] = (float)((double)(dampDt) * TargetSpeed.k[0] + delta.k[0]);
    delta.k[1] = (float)((double)(dampDt) * TargetSpeed.k[1] + delta.k[1]);
    delta.k[2] = (float)((double)(dampDt) * TargetSpeed.k[2] + delta.k[2]);

    float const negDampDt = -(DampFactor * dt);
    delta.k[0] = (float)((double)(negDampDt) * Core->Speed.x + delta.k[0]);
    delta.k[1] = (float)((double)(negDampDt) * Core->Speed.y + delta.k[1]);
    delta.k[2] = (float)((double)(negDampDt) * Core->Speed.z + delta.k[2]);

    // Per-axis force clamp, z to x. Delta becomes a velocity increment Delta*IDt, so its force
    // is Mass*Delta*IDt^2 and the clamp the inverse, InvMass*Dt^2*bound.
    {
        // x87: IDt squared stays on the stack across the loop.
        double const iDtSquared = (double)(iDt) * iDt;
        for (int axis = 2; axis >= 0; --axis)
        {
            double const axisForce = fabs((double)(Core->Mass) * delta.k[axis] * iDtSquared);
            if (!(axisForce >= MaxTranslationForce.k[axis]))
                continue;

            // Negated when the delta is below zero or unordered, hence !(>=).
            double clamped = (double)Core->InvMass * dt * dt * MaxTranslationForce.k[axis];
            if (!(delta.k[axis] >= 0.0f))
                clamped = -clamped;
            delta.k[axis] = (float)(clamped);
        }
    }

    // A direct velocity edit, stored z, x, y.
    Core->Speed.z = (float)((double)(delta.k[2]) * iDt + Core->Speed.z);
    Core->Speed.x = (float)((double)(delta.k[0]) * iDt + Core->Speed.x);
    Core->Speed.y = (float)((double)(delta.k[1]) * iDt + Core->Speed.y);

    // ---- 4. Orientation error, and its own teleport escape hatch ----
    // conj(target) * current, then 2*asin of each xyz component as the rotation vector
    // (FUN_063510c0 / FUN_063510f0 / FUN_06350a60).
    IVP_U_Quat invTargetQuat;
    invTargetQuat.set_invert_unit(&CurrentTargetQuat);

    IVP_U_Quat relativeQuat;
    relativeQuat.set_mult_quat(&invTargetQuat, &Core->QWorldFCoreNext);

    IVP_U_Point relativeQuatXYZ;
    relativeQuatXYZ.set(relativeQuat.x, relativeQuat.y, relativeQuat.z);
    IVP_U_Point rotError;
    IVP_DoubleAsinVector(&relativeQuatXYZ, &rotError);

    // Summed (z^2 + y^2) + x^2, a different order from the position error.
    double const rotQuadLength =
        ((double)(rotError.k[2]) * rotError.k[2] + (double)(rotError.k[1]) * rotError.k[1])
        + (double)(rotError.k[0]) * rotError.k[0];

    // A NaN length teleports too, hence !(>=) rather than <.
    if (!((double)(DeltaOrientation) * DeltaOrientation >= rotQuadLength))
    {
        beam_to_target(eventSim, 1);
        return;
    }

    // ---- 5. Angular servo ----
    // The dot product picks which double-cover representation the asin reduction landed on.
    double const quatDot =
        (((double)(Core->QWorldFCoreNext.w) * CurrentTargetQuat.w
          + (double)(Core->QWorldFCoreNext.z) * CurrentTargetQuat.z)
         + (double)(Core->QWorldFCoreNext.y) * CurrentTargetQuat.y)
        + (double)(CurrentTargetQuat.x) * Core->QWorldFCoreNext.x;

    // Negated on dot >= 0, kept on dot < 0 or unordered, as in retail.
    double rotScale = (double)(iDt) * TorqueFactor;
    if (quatDot >= 0.0)
        rotScale = -rotScale;

    // Stored z, x, y.
    rotError.k[2] = (float)(rotError.k[2] * rotScale);
    rotError.k[0] = (float)(rotScale * rotError.k[0]);
    rotError.k[1] = (float)(rotError.k[1] * rotScale);

    // Retail: rotation is damped with DampFactor (+0x48, fld [esi+48h] at 063434C3), the
    // linear factor; the golem never reads AngularDampFactor (+0x50), which only the
    // IVP_Controller_Motion servo uses.
    double const negDamp = -(double)(DampFactor);
    float rotDelta[3];
    rotDelta[0] = (float)(negDamp * Core->RotSpeed.x + rotError.k[0]);
    rotDelta[1] = (float)(negDamp * Core->RotSpeed.y + rotError.k[1]);
    rotDelta[2] = (float)(negDamp * Core->RotSpeed.z + rotError.k[2]);

    // The torque mirror of the force clamp, with per-axis inertia instead of scalar mass.
    {
        float const rotInertiaAxis[3] = {Core->RotInertia.x, Core->RotInertia.y,
                                         Core->RotInertia.z};
        float const invRotInertiaAxis[3] = {Core->InvRotInertia.x, Core->InvRotInertia.y,
                                            Core->InvRotInertia.z};
        for (int axis = 2; axis >= 0; --axis)
        {
            double const axisTorque = (double)(iDt) * rotInertiaAxis[axis] * rotDelta[axis];
            if (!(fabs(axisTorque) >= MaxTorque.k[axis]))
                continue;

            // The sign follows the signed torque (not the delta); unordered negates.
            double clamped = (double)invRotInertiaAxis[axis] * dt * MaxTorque.k[axis];
            if (!(axisTorque >= 0.0))
                clamped = -clamped;
            rotDelta[axis] = (float)(clamped);
        }
    }

    Core->RotSpeed.x = rotDelta[0] + Core->RotSpeed.x;
    Core->RotSpeed.y = rotDelta[1] + Core->RotSpeed.y;
    Core->RotSpeed.z = rotDelta[2] + Core->RotSpeed.z;
}

// FUN_06343130: a hard teleport of the body onto the extrapolated target pose
// (IVP_Real_Object::beam_object_to_new_position, FUN_06345f90, with
// optimize_for_repeated_calls = 1). CRemotePhysicsController calls it too. The event argument
// is never read.
void IVP_Controller_Golem::beam_to_current_target(IVP_Event_Sim const* eventSim)
{
    (void)eventSim;

    Body->beam_object_to_new_position(&CurrentTargetQuat, &CurrentTargetPosition, 1);
}

// LAB_06288950: forwards only the event, drops the 0/1 reason, returns 0.
int CFLControllerGolem::beam_to_target(IVP_Event_Sim const* eventSim, int reason)
{
    (void)reason;

    beam_to_current_target(eventSim);

    return 0;
}

// ---- port-local entry points declared in common_physys.h ----
// They stand for AnimDB::Update's direct calls on [CObject+0x60]; no null test of their own
// (the caller tests).

void __cdecl PhySys::GolemSetTargetPosition(CFLControllerGolem* golem,
                                            Vector const& targetPosition,
                                            Vector const& targetSpeed,
                                            IVP_Time const& time)
{
    golem->set_target_position(targetPosition, targetSpeed, time);
}

void __cdecl PhySys::GolemSetTargetQuaternion(CFLControllerGolem* golem,
                                              IVP_U_Quat const* targetQuat,
                                              IVP_Time const& time,
                                              IVP_U_Quat const* targetRotQuatOrNull,
                                              float deltaTime)
{
    golem->set_target_quaternion(targetQuat, time, targetRotQuatOrNull, deltaTime);
}

// ============================================================================
// PhySys::BeamBodyToWorldPose -- FUN_06343cc0
//
// Seats the body at an absolute world pose without moving its core: it recomputes the body's
// offset within the core (q_core_f_object / shift_core_f_object, via ApplyLocalCsys), which is
// what an animated sub-part welded into a parent's core needs. It then bumps the hull
// manager's outer margin, frees the narrow-phase cache slot, recalculates mindists and drains
// any hull-pool listeners the bump invalidated.
//
// __cdecl. Both call sites (AnimDB::Update and FUN_06343700) pass 0 as the first argument and
// a fifth argument the body never reads. Constants: DAT_063a53d4 0.0f, DAT_063a5400 10.0f,
// DAT_063a5404 0.01f. ApplyLocalCsys is vtable slot 2, which neither leaf (IVP_Polygon,
// IVP_Ball) overrides.
// ============================================================================
bool __cdecl PhySys::BeamBodyToWorldPose(IVP_Real_Object* referenceBodyOrNull, IVP_Real_Object* object,
                                         IVP_U_Quat const* worldQuat, Vector const& worldPosition)
{

    // ---- The reference/base transform ----
    // Retail's FUN_06273bc0 placement-construct calls run Csys::Csys, which writes nothing;
    // not reproduced.
    IVP_U_Matrix localBase;
    if (referenceBodyOrNull != nullptr)
    {
        // The reference body's narrow-phase cache slot (get_cache_object_no_lock), whose
        // WorldTransform is copied.
        IVP_NarrowPhaseCacheSlot* const slot = referenceBodyOrNull->get_cache_object_no_lock();
        localBase = slot->WorldTransform;
    }
    else
    {
        localBase.init();
    }

    // ---- The requested world pose ----
    IVP_U_Matrix worldFromObject;
    worldQuat->set_matrix(&worldFromObject);   // IVP (x,y,z,w) order
    worldFromObject.vv.set(worldPosition.x, worldPosition.y, worldPosition.z);

    IVP_U_Matrix combined;
    localBase.mmult4(&worldFromObject, &combined); // FUN_063481d0

    // ---- The core's own extrapolated world pose ----
    IVP_Core* const core = object->core;
    IVP_Environment* const env = object->environment;

    // One x87 chain, ((tb - psi_tb) + to) - psi_to, times IDeltaTime, rounded only at the end.
    float const alpha = (float)(
        (((double)(env->current_time.time_base) - core->TimeOfLastPsi.time_base)
         + env->current_time.time_offset - core->TimeOfLastPsi.time_offset)
        * core->IDeltaTime);

    // The same difference without the scale, for the position extrapolation.
    float const dTime = (float)(
        ((double)(env->current_time.time_base) - core->TimeOfLastPsi.time_base)
        + env->current_time.time_offset - core->TimeOfLastPsi.time_offset);

    IVP_U_Quat interpQuat;
    interpQuat.set_interpolate_quat(&core->QWorldFCore, &core->QWorldFCoreNext, alpha);

    IVP_U_Matrix coreWorld;
    interpQuat.set_matrix(&coreWorld);

    PhySys_Vec3AddMul((Vector&)coreWorld.vv, core->PosWorldFCore, core->DeltaWorldFCore, dTime);

    // ---- Re-seat the body inside its core ----
    // inverse(Combined) * CoreWorld: the core's frame in the object's frame, which
    // ApplyLocalCsys inverts back into shift_core_f_object / q_core_f_object.
    IVP_U_Matrix objectFromCore;
    combined.mimult4(&coreWorld, &objectFromCore); // FUN_063482c0
    object->ApplyLocalCsys(&objectFromCore);

    // ---- Widen the hull margin, in retail's write order ----
    IVP_Hull_Manager& hull = object->hull_manager;
    // x87: one extended sum, rounded at the stores.
    float const newOuter = (float)((double)(hull.AccumulatedDeltaA) + 0.01f);
    hull.OuterGradient = 0.0f;
    hull.AccumulatedDeltaA = newOuter;
    hull.InnerGradient = 0.0f;
    hull.OuterValueAtLastEdit = newOuter;

    IVP_Real_Object_Free_Cache_Object(object);   // FUN_0634d510

    object->recalc_exact_mindists();   // FUN_063454b0
    object->recalc_invalid_mindists(); // FUN_06345460

    // ---- Drain hull-pool listeners ----
    // Retail tests the guard before decrementing it, so the body runs at most 102 times.
    int guard = 100;
    // The difference goes to the listener as a float but is compared unrounded (a tiny
    // negative value would round to -0.0f). The loop continues while it is negative or NaN.
    double excessExact = (double)hull.PoolMinKey - hull.AccumulatedDeltaA;
    float excess = (float)excessExact;
    while (!(excessExact >= 0.0))
    {
        // The live entry's IVP_Listener_Hull gets hull_limit_exceeded_event (slot 1).
        IVP_Hull_Manager::Entry& e = hull.PoolEntries[hull.PoolLiveIndex];
        static_cast<IVP_Listener_Hull*>(e.Payload)->hull_limit_exceeded_event(&hull, excess);

        int const guardBeforeDecrement = guard;
        guard -= 1;
        if (guardBeforeDecrement < 0)
            break;

        excessExact = (double)hull.PoolMinKey - hull.AccumulatedDeltaA;
        excess = (float)excessExact;
    }

    // ---- Periodic rebase ----
    // Runs when the cached integer has fallen behind the timestamp, or the timestamp is NaN.
    if (!((double)(int32_t)hull.TimeOfNextReset >= (double)hull.LastEditTimeHi))
    {
        hull.DrainAndShift();
        // x87: the unrounded sum, truncated toward zero.
        hull.TimeOfNextReset = (uint32_t)(int32_t)((double)hull.LastEditTimeHi + 10.0f);
    }

    return true;  // constant, never inspected
}

// FUN_06288e60 (__cdecl). The per-child-part physics finalize; its only caller is FUN_06288b30,
// the loop that spawns a child CObject per Archetype::Root::get_phy_part entry. Mode 1 attaches
// a golem; mode 2 welds the body into GetRoot(Object)'s body.
void __cdecl PhySys::AttachGolemController(CObject* object, CreateParms const& parms)
{
    // CreateParms+0x18: 1 golem, 2 weld, anything else returns.
    if (parms.type == PhySys::ANIM_TECHNIQUE_GOLEM)
    {
        // The mode is set before the controller exists.
        object->m_PhysicsControlMode = PhySys::ANIM_TECHNIQUE_GOLEM;

        // Default-construct the tuning struct, then overwrite it from the GOLEM_* globals.
        FLControllerGolemParms golemParms;
        FLControllerGolemParmsInit(golemParms);

        golemParms.ForceFactor = PhySys::g_GolemForceFactor;
        golemParms.DampFactor = PhySys::g_GolemDampFactor;
        golemParms.TorqueFactor = PhySys::g_GolemTorqueFactor;
        golemParms.AngularDampFactor = PhySys::g_GolemAngularDampFactor;
        golemParms.MaxTranslationForce[0] = PhySys::g_GolemMaxTranslationForce.x;
        golemParms.MaxTranslationForce[1] = PhySys::g_GolemMaxTranslationForce.y;
        golemParms.MaxTranslationForce[2] = PhySys::g_GolemMaxTranslationForce.z;
        golemParms.MaxTorque = PhySys::g_GolemMaxTorque;
        golemParms.maxDeltaPosition = PhySys::g_GolemMaxDeltaPosition;
        golemParms.deltaOrientation = PhySys::g_GolemDeltaOrientation;

        // Deviation: retail copies an uninitialised stack local into parms+0x1c. Nothing reads
        // that field, so the port keeps the 0.0f default.

        // operator_new(0xd0). Retail stores a null result and then calls set_target_position
        // on it, a crash reproduced with nothrow.
        CFLControllerGolem* const golem = new (std::nothrow) CFLControllerGolem(object->m_BodyPtr, golemParms);
        object->m_GolemController = golem;

        // No miss test on the system lookup, as in retail.
        IVP_Time const now = PhySys::GetCurrentTime(parms.systemID);

        CI3DMathEngine* const math = Acquire3DMathEngine();

        Quaternion mathQuat = {0.0f, 0.0f, 0.0f, 0.0f};
        math->MatrixToQuaternion(mathQuat, object->m_Orientation);

        // Quaternion is (W,X,Y,Z); retail rotates it into IVP's (X,Y,Z,W).
        IVP_U_Quat const ivpQuat = {mathQuat.x, mathQuat.y, mathQuat.z, mathQuat.w};

        Vector const zeroSpeed = {0.0f, 0.0f, 0.0f};

        golem->set_target_position(object->m_WorldPosition, zeroSpeed, now);
        golem->set_target_quaternion(&ivpQuat, now, nullptr, 0.0f);
        return;
    }

    if (parms.type != PhySys::ANIM_TECHNIQUE_MERGED)
        return;

    object->m_PhysicsControlMode = PhySys::ANIM_TECHNIQUE_MERGED;

    // FUN_06343700(Root body, Object body, -1.0f).
    CObject* const root = GetRoot(object);
    IVP_Merge_Object_Into_Core(root->m_BodyPtr, object->m_BodyPtr, -1.0f);
}

