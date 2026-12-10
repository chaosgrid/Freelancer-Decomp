// Implementation of IVP_Core (ivp_core.h): mass and inertia, impulses and speed changes, object and
// controller registration, interpolated transforms, and the freeze and revive transitions.
//
// Retail: Common.dll (Ipion physics), IVP_Core.

#include "ivp_core.h"
#include "ivp_real_object.h"
#include "ivp_environment.h"
#include "ivp_simulation_unit.h"
#include "ivp_controller.h"
#include "../ivp_utility/ivp_u_memory.h"
#include "ivp_ov_element.h"
#include "ivp_cluster_manager.h"
#include "../ivp_collision/ivp_mindist.h"
#include "../ivp_collision/ivp_listmanager_topology.h" // contact-point helpers
#include "ivp_impact.h"
#include "ivp_mindist_settings.h"

#include <cstdint>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <new>

// The Robin-Hood key -> value store behind IVP_Core::ObjectHashMap in
// hashmap mode is IVP_VHash_Store: IVP_Core::remove_object below destroys it, and
// find_object_hash_entry() / register_object_hash_entry() /
// unregister_object_hash_entry() further down use its constructor, AddElem,
// RemoveElem and FindElem. ObjectHashMap stays void*
// because the single-slot mode stores a candidate pointer in it directly.
#include "../ivp_utility/ivp_vhash.h"
#include "../ivp_utility/ivp_signed_byte.h"


// IVP_U_Memory (ivp_utility/ivp_u_memory.h): the arena's mark/unmark is a ++/-- of
// its State, done directly at the call sites below.

// IVP_Real_Object::mindist_list heads the object's contact-point nodes: each node
// is a contact point's per-object link (its Synapse1 or Synapse2), node->next is
// the next node, and get_contact_point() leads from a node back to its contact point.
// Helpers local to this file.
namespace
{
    // A float constant by its exact bits (some differ from the nearest
    // decimal literal by one ulp).
    float IVP_Core_Float_From_Bits(uint32_t Bits)
    {
        float Value;
        std::memcpy(&Value, &Bits, sizeof(Value));
        return Value;
    }

    // The long-term impact info's constructor body: Status = 0 and
    // PACKED_STATE_RESET_MASK cleared. recalc_contact_points_of_fixed_core() does
    // the same two stores inline.
    // Retail: 0x06346770
    void IVP_Mindist_Reset_Long_Term_State(IVP_Impact_Solver_Long_Term* Info)
    {
        Info->PackedState &= ~IVP_Impact_Solver_Long_Term::PACKED_STATE_RESET_MASK;
        Info->Status = 0;
    }
} // namespace

// ============================================================================
// Helper Subroutines
// ============================================================================


// IVP_Core_StopMovementWithoutCollisionRecheck: Halts movement, zeros accumulators and velocities for static cores
void __fastcall IVP_Core_StopMovementWithoutCollisionRecheck(IVP_Core* Core)
{
    Core->MovementState = (Core->MovementState & 0xFFFFFF08) | IVP_MT_NOT_SIM;

    Core->RotSpeedChange.x = 0.0f;
    Core->RotSpeedChange.y = 0.0f;
    Core->RotSpeedChange.z = 0.0f;

    Core->SpeedChange.x = 0.0f;
    Core->SpeedChange.y = 0.0f;
    Core->SpeedChange.z = 0.0f;

    Core->RotSpeed.x = 0.0f;
    Core->RotSpeed.y = 0.0f;
    Core->RotSpeed.z = 0.0f;

    Core->Speed.x = 0.0f;
    Core->Speed.y = 0.0f;
    Core->Speed.z = 0.0f;

    Core->DeltaWorldFCore.x = 0.0f;
    Core->DeltaWorldFCore.y = 0.0f;
    Core->DeltaWorldFCore.z = 0.0f;

    // synchronize_simulation_time_snapshot() with the environment's
    // {delta_time, inv_delta_time}, no null test.
    Core->synchronize_simulation_time_snapshot(Core->Environment->delta_time,
                                                 Core->Environment->inv_delta_time);
}

// ============================================================================
// IVP_Core::recalc_contact_points_of_fixed_core / refresh_contact_points
// ============================================================================

// Reached only from refresh_contact_points()'s fixed-core branch. Port-local
// name. For every contact point of every object of a core that has just become
// fixed: flag its friction system (union_find_necessary = 1); if the OTHER side's
// core is fixed too (IVP_CORE_PHYSICAL_UNMOVEABLE) the contact point is destroyed,
// else the other core's objects are put back into simulation
// (ensure_objects_in_simulation()) and the contact point is recomputed
// (UpdateContactFrame, PopulateOwner into a reused long-term info,
// ComputeMassFactor).
// Retail: 0x063464a0
void IVP_Core::recalc_contact_points_of_fixed_core()
{
    IVP_U_Memory* const Arena = Environment->sim_unit_mem;
    ++Arena->State;

    IVP_Impact_Solver_Long_Term Info; // reused; only Status and PackedState are reset per use
    for (int32_t ObjIndex = static_cast<int32_t>(Objects.n_elems) - 1; ObjIndex >= 0; --ObjIndex) // count read once
    {
        IVP_Synapse_Friction* Node = Objects.elems[ObjIndex]->mindist_list;
        while (Node != nullptr)
        {
            IVP_Contact_Point* const Record = Node->get_contact_point();
            IVP_Synapse_Friction* const Next = Node->next; // read first

            IVP_ListManager* const FrictionSystem = Record->ListManagerOwner;
            FrictionSystem->union_find_necessary = 1;

            IVP_Core* OtherCore = Record->Synapse1.l_obj->core;
            if (OtherCore == this)
            {
                OtherCore = Record->Synapse2.l_obj->core;
            }

            if ((static_cast<uint8_t>(OtherCore->Flags) & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0)
            {
                if (Record != nullptr)
                {
                    Record->UnlinkFromObjects();
                    delete Record;
                }
            }
            else
            {
                OtherCore->ensure_objects_in_simulation();
                Record->UpdateContactFrame();
                IVP_Mindist_Reset_Long_Term_State(&Info);
                Record->PopulateOwner(&Info);
                Record->ComputeMassFactor();
            }
            Node = Next;
        }
    }

    --Arena->State;
    Arena->reset_chunks();
}

// Recomputes the inertia terms and the objects' movement byte, then either
// treats the core as fixed or merges and recomputes every object's contact
// points. The matching Ipion function is not known.
// Retail: 0x063465a0
void IVP_Core::refresh_contact_points()
{
    // Inertia terms inside an arena bracket.
    ++Environment->sim_unit_mem->State;
    RecomputeInverseInertia();
    --Environment->sim_unit_mem->State;
    Environment->sim_unit_mem->reset_chunks();

    // The movement byte every object takes over.
    int32_t ObjectMovement;
    if ((static_cast<uint8_t>(Flags) & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0)
    {
        MovementState = (MovementState & 0xffffff08u) | IVP_MT_NOT_SIM;
        ObjectMovement = IVP_MT_STATIC;
    }
    else
    {
        // Signed compare of the low byte.
        if (IVP_SignedLowByte(MovementState) > IVP_MT_NOT_SIM)
        {
            MovementState = (MovementState & 0xffffff08u) | IVP_MT_NOT_SIM;
        }
        ObjectMovement = static_cast<int8_t>(MovementState & 0xffu); // re-read, sign-extended
    }

    // Low byte of every object's flags := ObjectMovement.
    for (int32_t ObjIndex = static_cast<int32_t>(Objects.n_elems) - 1; ObjIndex >= 0; --ObjIndex)
    {
        IVP_Real_Object* const Object = Objects.elems[ObjIndex];
        Object->flags = ((Object->flags ^ static_cast<uint32_t>(ObjectMovement)) & 0xffu) ^ Object->flags;
    }

    if ((static_cast<uint8_t>(Flags) & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0) // re-tested
    {
        IVP_Core_StopMovementWithoutCollisionRecheck(this);
        recalc_contact_points_of_fixed_core();
        // The original then walks every object's contact-node list to its end
        // without reading or writing anything else; that has no effect and is
        // left out.
        return;
    }

    wake_or_ensure_simulation();
    ++Environment->sim_unit_mem->State;
    for (int32_t ObjIndex = static_cast<int32_t>(Objects.n_elems) - 1; ObjIndex >= 0; --ObjIndex) // count read once
    {
        IVP_Synapse_Friction* Node = Objects.elems[ObjIndex]->mindist_list;
        if (Node == nullptr)
        {
            continue;
        }
        // The friction system of the first contact point; every other one is
        // merged into it.
        IVP_ListManager* const FrictionSystem = Node->get_contact_point()->ListManagerOwner;
        do
        {
            IVP_Contact_Point* const Record = Node->get_contact_point();
            if (Record->ListManagerOwner != FrictionSystem)
            {
                FrictionSystem->MergeFrom(Record->ListManagerOwner);
            }

            // A fresh long-term info per contact point.
            IVP_Impact_Solver_Long_Term Info;
            IVP_Mindist_Reset_Long_Term_State(&Info);
            Record->UpdateContactFrame();
            Record->PopulateOwner(&Info);
            Record->ComputeMassFactor();

            Node = Node->next; // read after the calls
        } while (Node != nullptr);
    }
    --Environment->sim_unit_mem->State;
    Environment->sim_unit_mem->reset_chunks();
}

// IVP_Core_UnionFindGetFather: IVP_Core::get_master_core() equivalent. Cores can be merged
// (welded together, e.g. by a fixed constraint); when that happens one core's
// MergedCoreWhichReplacedIt is linked to point at the other (the union step
// joins two cores' chains and zero-initializes the field for a fresh group).
// This walks that chain to its terminal (null-linked) node, i.e. the current
// representative/master core for the merged group. A null input core is passed
// straight through, as in the original.
IVP_Core* __fastcall IVP_Core_UnionFindGetFather(IVP_Core* Core)
{
    if (Core == nullptr)
        return Core;

    IVP_Core* Master = Core;
    while (Master->MergedCoreWhichReplacedIt != nullptr)
        Master = Master->MergedCoreWhichReplacedIt;
    return Master;
}

// ============================================================================
// Core Management (Attachment / Detachment)
// ============================================================================

// Retail: 0x06346ef0
void IVP_Core::add_object(IVP_Real_Object* Object)
{
    Objects.Add(Object);
}

// Retail: 0x06346f20
void IVP_Core::remove_object(IVP_Real_Object* Object)
{
    int RemovedIndex = Objects.RemoveElement(Object);

    if (Objects.n_elems != 0)
        return;

    // MovementState's low byte is compared against IVP_MT_NOT_SIM SIGNED (0x80-0xFF
    // count as lower).
    if (static_cast<int8_t>(MovementState & 0xFF) < IVP_MT_NOT_SIM)
    {
        freeze_simulation_core(); // its object loop is empty here
    }

    // The original's IVP_Core destructor: four steps before the vector buffers
    // (which `delete this` frees through IVP_U_Vector's destructor).

    // Step 1: dequeue the core from Environment->event_queue (clears IVP_CORE_IS_IN_WAKEUP_VEC).
    Environment->dequeue_core(this);

    // Step 2: IVP_CORE_PHYSICAL_UNMOVEABLE_TRUE -> destroy and free ObjectHashMap.
    // Otherwise every controller gets core_is_going_to_be_deleted_event(this).
    if ((Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) == IVP_CORE_PHYSICAL_UNMOVEABLE_TRUE)
    {
        if (ObjectHashMap != nullptr)
        {
            static_cast<IVP_VHash_Store*>(ObjectHashMap)->~IVP_VHash_Store();
            free(ObjectHashMap);
            ObjectHashMap = nullptr;
        }
    }
    else
    {
        int ControllerCount = Controllers.Len();
        for (int i = ControllerCount - 1; i >= 0; --i) // count read once, elems re-read, no null test
        {
            Controllers.ElementAt(i)->core_is_going_to_be_deleted_event(this);
        }
    }

    // Step 3: detach from the owning sim unit.
    if (OwningSimUnit != nullptr)
    {
        OwningSimUnit->detach_core(this);
    }

    // Step 4: free SpinClipping unconditionally.
    free(SpinClipping);
    SpinClipping = nullptr;

    delete this;
}

// ============================================================================
// IVP_Core's full constructor (steps in the header). The original splits it in
// two: callers reach the outer function, which calls the inner one (steps 1-4)
// first; nothing else calls the inner one.
// ============================================================================
// Retail: 0x06347660
IVP_Core::IVP_Core(IVP_Real_Object* Owner, const IVP_U_Quat* InitialOrientation,
                    const IVP_U_Point* InitialPosition, uint32_t FlagsHi, uint32_t FlagsLo)
{
    // Step 1: zero all 0x6F dwords.
    memset(this, 0, sizeof(IVP_Core));

    // Step 2: re-initialise Objects in place (placement new, so elems points at
    // this object's own inline slot, not a temporary's), add Owner, take its
    // environment.
    new (&Objects) IVP_U_Vector_Fixed<IVP_Real_Object, 1>();
    Objects.Add(Owner);
    Environment = Owner->environment;

    // Step 3: the owning sim unit. Only the constructor is behind the allocation's
    // null test; the Add and the State store run on the result unconditionally,
    // as in the original.
    IVP_Simulation_Unit* Unit = new (std::nothrow) IVP_Simulation_Unit();
    OwningSimUnit = Unit;
    Unit->Cores.Add(this);
    OwningSimUnit->State = (OwningSimUnit->State & 0xFFFFFF08u) | IVP_MT_NOT_SIM;

    // Step 4: register with the environment's standard gravity controller.
    register_controller(Environment->standard_gravity_controller);
    MovementState = (MovementState & 0xFFFFFF08u) | IVP_MT_NOT_SIM; // after the register

    // Step 5: Flags bits [3:2] from FlagsHi, then OwningSimUnit goes to the
    // environment's sim-unit manager, unconditionally.
    Flags = (Flags & ~IVP_CORE_PHYSICAL_UNMOVEABLE) | ((FlagsHi & 0x3u) << 2);
    Environment->sim_units_manager->add_sim_unit_to_manager(OwningSimUnit);

    // Step 6: initial orientation, normalized, duplicated into QWorldFCoreNext.
    QWorldFCore = *InitialOrientation;
    QWorldFCore.normize();
    QWorldFCoreNext = QWorldFCore;

    // Step 7: initial position, zero pose delta, rotation-only matrix refresh,
    // then the matrix's own translation slot gets the same position again.
    // PosWorldFCore/DeltaWorldFCore are the plain 3-float `Vector` type
    // (VectorOps.h), not IVP_U_Point, hence the field-by-field copy.
    PosWorldFCore.x = InitialPosition->x;
    PosWorldFCore.y = InitialPosition->y;
    PosWorldFCore.z = InitialPosition->z;
    DeltaWorldFCore.x = 0.0f;
    DeltaWorldFCore.y = 0.0f;
    DeltaWorldFCore.z = 0.0f;
    QWorldFCore.set_matrix(&MWorldFCore); // writes rows only, not vv
    MWorldFCore.vv.set(InitialPosition);

    // Step 8: retail's default radii.
    SetRadius(1000.0f, 1000.0f);

    // Step 9: Flags bits [1:0] from FlagsLo.
    Flags = (Flags & ~IVP_CORE_FAST_PILING_ALLOWED) | (FlagsLo & 0x3u);
}

// Retail: 0x06346870
void IVP_Core::SetRadius(float NewUpperLimitRadius, float NewMaxSurfaceDeviation)
{
    UpperLimitRadius = NewUpperLimitRadius;
    MaxSurfaceDeviation = NewMaxSurfaceDeviation;
}

// The tail of wake_or_ensure_simulation(): OwningSimUnit->update_cores_last_motion_time(),
// with no null test on the unit or the cores' environments.
void IVP_Core::ensure_in_simulation()
{
    OwningSimUnit->update_cores_last_motion_time();
}

// Retail computes the (Sum, IntPart, Frac) triple twice, once per
// target pair; the port computes it once.
// Retail: 0x063470e0
void IVP_Core::update_time_of_last_motion()
{
    IVP_Environment* Env = this->Environment;

    // Sum = offset + base stays on the x87 stack; ftol truncates it; the int
    // part is float(int); the fraction is float(Sum - int) from the unrounded Sum.
    const double Sum = (double)(Env->current_time.time_offset) + Env->current_time.time_base;

    const int32_t IntValue = static_cast<int32_t>(Sum); // MSVCRT ftol, truncates toward 0
    const float IntPart = (float)(IntValue);
    const float Frac = (float)(Sum - (double)(IntValue));

    TimeOfLastMotion.time_base = IntPart;
    TimeOfLastMotion.time_offset = Frac;
    TimeOfLastLongMotion.time_base = IntPart;
    TimeOfLastLongMotion.time_offset = Frac;
}

// Retail: 0x06346e70
void IVP_Core::synchronize_simulation_time_snapshot(float DeltaTime, float InvDeltaTime)
{
    (void)DeltaTime; // never read by retail
    IDeltaTime = InvDeltaTime;

    QWorldFCoreNext = QWorldFCore; // struct copy, 4 floats (x/y/z/w)

    Speed.x = 0.0f;
    Speed.y = 0.0f;
    Speed.z = 0.0f;

    DeltaWorldFCore.x = 0.0f;
    DeltaWorldFCore.y = 0.0f;
    DeltaWorldFCore.z = 0.0f;

    AbsOmega = 0.0f;
    CurrentSpeed = 0.0f;
    MaxSurfaceRotSpeed = 0.0f;

    RotAxisWS.x = 1.0f;
    RotAxisWS.y = 0.0f;
    RotAxisWS.z = 0.0f;
}

// No null tests, as in the original.
// Retail: 0x06347170
void IVP_Core::mark_active_and_sync_objects()
{
    MovementState = (MovementState & 0xFFFFFF01u) | IVP_MT_MOVING;

    const IVP_Time Now = Environment->current_time;
    const double DeltaTime = Environment->delta_time;
    const int32_t DeltaInt = static_cast<int32_t>(DeltaTime);    // ftol (truncation)
    const float DeltaIntFloat = (float)(DeltaInt);
    const double DeltaFrac = DeltaTime - (double)(DeltaInt);
    const double Shifted = (((double)(Now.time_base) - DeltaIntFloat) + Now.time_offset) - DeltaFrac;
    const int32_t ShiftedInt = static_cast<int32_t>(Shifted);    // ftol
    TimeOfLastPsi.time_base = (float)(ShiftedInt);
    TimeOfLastPsi.time_offset = (float)(Shifted - (double)(ShiftedInt));

    update_time_of_last_motion();

    TimeOfLastPsi = Now;

    for (int32_t Index = static_cast<int32_t>(Objects.n_elems) - 1; Index >= 0; --Index)
    {
        IVP_Real_Object* const Obj = Objects.elems[Index];
        Obj->flags = IVP_Real_Object::WithMovementState(Obj->flags, IVP_MT_MOVING);
        Obj->recheck_ov_element_as_moving();
    }
}

// Evaluation order (Lever, Lin, Ang, Out):
//   C = Ang x Lever stays extended: Cx = Ang.y*L.z - Ang.z*L.y,
//   Cy = Ang.z*L.x - Ang.x*L.z, Cz = Ang.x*L.y - Ang.y*L.x.
//   X = (r0.z*Cz + r0.y*Cy) + r0.x*Cx      -> stored to Out.x
//   Y = (r1.z*Cz + r1.y*Cy) + r1.x*Cx      -> rounded, stored to Out.y
//   Z = (r2.z*Cz + r2.y*Cy) + r2.x*Cx      -> stored to Out.z, kept extended
//   Out.y = float(float(Y) + Lin.y); Out.z = float(Z + Lin.z);
//   Out.x = float(Lin.x + Out.x) -- Out.x is read back from memory.
// The rows are MWorldFCore's.
// Retail: 0x063461a0
void IVP_Core::calc_point_speed_ws(const Vector* LeverArmOS, const Vector* LinearVelocityWS,
                                    const Vector* AngularVelocityOS, Vector* OutWorldSpeed) const
{
    const double CrossX = (double)(AngularVelocityOS->y) * LeverArmOS->z -
                          (double)(AngularVelocityOS->z) * LeverArmOS->y;
    const double CrossY = (double)(AngularVelocityOS->z) * LeverArmOS->x -
                          (double)(AngularVelocityOS->x) * LeverArmOS->z;
    const double CrossZ = (double)(AngularVelocityOS->x) * LeverArmOS->y -
                          (double)(AngularVelocityOS->y) * LeverArmOS->x;

    const IVP_U_Point& Row0 = MWorldFCore.rows[0];
    const IVP_U_Point& Row1 = MWorldFCore.rows[1];
    const IVP_U_Point& Row2 = MWorldFCore.rows[2];

    OutWorldSpeed->x = (float)((Row0.z * CrossZ + Row0.y * CrossY) + Row0.x * CrossX);
    const float RotatedY = (float)((Row1.z * CrossZ + Row1.y * CrossY) + Row1.x * CrossX);
    OutWorldSpeed->y = RotatedY;
    const double RotatedZ = (Row2.z * CrossZ + Row2.y * CrossY) + Row2.x * CrossX;
    OutWorldSpeed->z = (float)(RotatedZ);

    const float NewY = (float)((double)(RotatedY) + LinearVelocityWS->y);
    const float NewZ = (float)(RotatedZ + LinearVelocityWS->z);
    const float NewX = (float)((double)(LinearVelocityWS->x) + OutWorldSpeed->x);
    OutWorldSpeed->z = NewZ;
    OutWorldSpeed->x = NewX;
    OutWorldSpeed->y = NewY;
}

// calc_point_speed_ws with this core's own Speed/RotSpeed.
// Retail: 0x06346be0
void IVP_Core::calc_speed_at_object_position(const Vector* LeverArmOS, Vector* OutWorldSpeed) const
{
    calc_point_speed_ws(LeverArmOS, &Speed, &RotSpeed, OutWorldSpeed);
}

// See the header.
// Retail: 0x06346cf0
void IVP_Core::calc_impulse_deltas(const Vector* LeverArmOS, const Vector* PointImpulseOS,
                                    const Vector* PointImpulseWS,
                                    Vector* OutLinearDelta, Vector* OutAngularDelta) const
{
    // x87:
    //   Cx = I.z*L.y - I.y*L.z, Cy = I.x*L.z - I.z*L.x stay extended;
    //   Cz = I.y*L.x - I.x*L.y is rounded to float first.
    //   OutAngular = (float(Cx*IRI.x), float(Cy*IRI.y), float(float(Cz)*IRI.z)),
    //   stored z, x, y; only then OutLinear = float(WS.c * InvMass), stored z, x, y.
    const double CrossX = (double)(PointImpulseOS->z) * LeverArmOS->y -
                          (double)(PointImpulseOS->y) * LeverArmOS->z;
    const double CrossY = (double)(PointImpulseOS->x) * LeverArmOS->z -
                          (double)(PointImpulseOS->z) * LeverArmOS->x;
    const float CrossZ = (float)((double)(PointImpulseOS->y) * LeverArmOS->x -
                                            (double)(PointImpulseOS->x) * LeverArmOS->y);

    const float AngularY = (float)(CrossY * InvRotInertia.y);
    OutAngularDelta->z = CrossZ * InvRotInertia.z;
    OutAngularDelta->x = (float)(CrossX * InvRotInertia.x);
    OutAngularDelta->y = AngularY;

    const float LinearY = PointImpulseWS->y * InvMass;
    const float LinearZ = PointImpulseWS->z * InvMass;
    const float LinearX = PointImpulseWS->x * InvMass;
    OutLinearDelta->z = LinearZ;
    OutLinearDelta->x = LinearX;
    OutLinearDelta->y = LinearY;
}

// The caller passes, per core, the same normal in object space (vimult) and
// world space.
//   1. IVP_CORE_PINNED -> 1.0f.
//   2. calc_impulse_deltas, then calc_point_speed_ws -- the chain
//      PushContactPoint uses too.
//   3. 1.0f / |PointVelDelta| (real_length): the response per
//      unit impulse is 1/mass, so this is a per-core MASS (the impact solver
//      forms the reduced mass 2*m0*m1/(m0+m1) from it).
// Returned unrounded; the only caller rounds to float.
// Retail: 0x06346790
double IVP_Core::calc_effective_mass_along_direction(const Vector* LeverArmOS,
                                                       const Vector* ImpulseDirOS,
                                                       const Vector* ImpulseDirWS) const
{
    if ((Flags & IVP_CORE_PINNED) != 0)
        return (double)(1.0f);

    Vector LinDelta, AngDelta;
    calc_impulse_deltas(LeverArmOS, ImpulseDirOS, ImpulseDirWS, &LinDelta, &AngDelta);

    IVP_U_Point PointVelDelta;
    calc_point_speed_ws(LeverArmOS, &LinDelta, &AngDelta, reinterpret_cast<Vector*>(&PointVelDelta));

    return (double)(1.0f) / PointVelDelta.real_length();
}

// Formula in the header. x87: z*z stays on the FPU; y*y and x*x
// are spilled as floats; each term is rounded to float; the result is returned
// unrounded. TermY replaces TermX only when greater (less/equal/unordered
// keeps TermX), then TermZ likewise.
// Retail: 0x063463f0
double IVP_Core::calc_conservative_effective_mass(const Vector* LeverArm) const
{
    const double Z2 = (double)(LeverArm->z) * LeverArm->z;
    const float Y2 = (float)((double)(LeverArm->y) * LeverArm->y);
    const float SumYZ = (float)(Y2 + Z2);
    const float X2 = (float)((double)(LeverArm->x) * LeverArm->x);
    const double SumZX = Z2 + X2;

    const float TermZ = (float)(((double)(X2) + Y2) * InvRotInertia.z);
    const float TermX = (float)((double)(SumYZ) * InvRotInertia.x);
    const float TermY = (float)(SumZX * InvRotInertia.y);

    float Max = TermX;
    if (TermY > TermX)
        Max = TermY;
    if (TermZ > Max)
        Max = TermZ;

    if ((Flags & IVP_CORE_PINNED) != 0)
        return 1.0 / ((double)(Max) + 1.0);
    return 1.0 / ((double)(Max) + InvMass);
}

// Ipion's IVP_Core::synchronize_with_rot_z:
//   OldSyncInfo = a new IVP_Old_Sync_Rot_Z record from Env->sim_unit_mem, filled
//     with WasPushedDuringImpactSystem = 0, RotSpeed and QWorldFCoreNext.
//   DeltaQuat = set_inv_mult_quat(&QWorldFCore, &QWorldFCoreNext),
//     unconditionally, before the interpolation below.
//   Alpha = float((((Etb - tb) + Eto) - to) * IDeltaTime)
//     (one rounding); QWorldFCoreNext = set_interpolate_quat(&QWorldFCore,
//     &QWorldFCoreNext, Alpha), with `this` aliased to q1, which the method
//     tolerates; set_matrix(&MWorldFCore).
//   The same elapsed chain rounded to float WITHOUT the
//     IDeltaTime factor is the scale of add_mult(&MWorldFCore.vv,
//     &PosWorldFCore, &DeltaWorldFCore), done inline below as
//     dst.c = float(scale*dir.c + base.c) -- DeltaWorldFCore is the linear
//     velocity, so the scale is seconds, not Alpha.
//   If IVP_CORE_ROT_INERTIAS_ARE_EQUAL is clear: TwoIDT = float(IDT +
//     IDT); RotSpeed.c = float(asin(DeltaQuat.c) * TwoIDT) for x, y, z.
// The record is arena memory (never freed with the core); it is read
// by the impact system (ivp_impact.cpp) and restored by restore_fast_sim_snapshot().
// Retail: 0x06347240
void IVP_Core::recalc_interpolated_frame()
{
    IVP_Environment* Env = this->Environment;

    // The sync record, from the environment's frozen-core arena,
    // filled before anything below changes the core.
    IVP_Old_Sync_Rot_Z* Sync =
        static_cast<IVP_Old_Sync_Rot_Z*>(Env->sim_unit_mem->GetMem(static_cast<int>(sizeof(IVP_Old_Sync_Rot_Z))));
    OldSyncInfo = Sync;
    Sync->WasPushedDuringImpactSystem = 0;
    Sync->OldSyncRotSpeed.x = RotSpeed.x;
    Sync->OldSyncRotSpeed.y = RotSpeed.y;
    Sync->OldSyncRotSpeed.z = RotSpeed.z;
    Sync->OldSyncQWorldFCore = QWorldFCoreNext;

    // Computed before QWorldFCoreNext is advanced; read only under the flag
    // test at the end.
    IVP_U_Quat DeltaQuat;
    DeltaQuat.set_inv_mult_quat(&QWorldFCore, &QWorldFCoreNext);

    // Retail evaluates the same x87 chain twice.
    const double ElapsedExt =
        (((double)(Env->current_time.time_base) - TimeOfLastPsi.time_base) + Env->current_time.time_offset) -
        TimeOfLastPsi.time_offset;
    const float Alpha = (float)(ElapsedExt * IDeltaTime);
    const float Elapsed = (float)(ElapsedExt);

    QWorldFCoreNext.set_interpolate_quat(&QWorldFCore, &QWorldFCoreNext, Alpha);
    QWorldFCoreNext.set_matrix(&MWorldFCore);

    // add_mult(&MWorldFCore.vv, &PosWorldFCore,
    // &DeltaWorldFCore, Elapsed): the velocity times the elapsed time, one
    // rounding per component.
    MWorldFCore.vv.y = (float)((double)(Elapsed) * DeltaWorldFCore.y + PosWorldFCore.y);
    MWorldFCore.vv.z = (float)((double)(Elapsed) * DeltaWorldFCore.z + PosWorldFCore.z);
    MWorldFCore.vv.x = (float)((double)(Elapsed) * DeltaWorldFCore.x + PosWorldFCore.x);

    if ((Flags & IVP_CORE_ROT_INERTIAS_ARE_EQUAL) != 0)
        return;

    const float TwoIDeltaTime = (float)((double)(IDeltaTime) + IDeltaTime);
    RotSpeed.x = (float)(std::asin((double)(DeltaQuat.x)) * TwoIDeltaTime);
    RotSpeed.y = (float)(std::asin((double)(DeltaQuat.y)) * TwoIDeltaTime);
    RotSpeed.z = (float)(std::asin((double)(DeltaQuat.z)) * TwoIDeltaTime);
}

// Ipion's IVP_Core::grow_friction_system:
//   Result = 0; objects from n_elems - 1 (read once).
//   per object, Syn = synapse_list_head; per synapse, Mdist = Syn->get_mindist()
//     and Next = Syn->next, read before anything else.
//   any mindist_function (a phantom mindist) -> next synapse.
//   Other = synapse[0].l_obj->core; when that is this core, synapse[1]'s.
//   Other fixed (IVP_CORE_PHYSICAL_UNMOVEABLE): if this core is fixed too, delete
//     Mdist; otherwise nothing.
//   Other movable: Other->ObjectHashMap non-null -> skip;
//     DispatchNarrowPhaseSolve; any recalc_result -> skip; go on
//     only when SeparationGap is below max_distance_for_friction or unordered.
//   ++sim_unit_mem->State;
//     try_to_generate_managed_friction(&FrictionSystem, &HavingNew, OwningSimUnit, 1);
//     --State and reset_chunks on the arena re-read through the environment;
//     HavingNew == 1 -> Result = 1, Other->update_time_of_last_motion().
// Retail: 0x063563d0
int IVP_Core::grow_friction_system()
{
    int Result = 0;
    for (int32_t ObjIndex = static_cast<int32_t>(Objects.n_elems) - 1; ObjIndex >= 0; --ObjIndex)
    {
        IVP_Synapse_Real* Syn = Objects.elems[ObjIndex]->synapse_list_head;
        while (Syn != nullptr)
        {
            IVP_Ledge_Mindist* const Mdist = Syn->get_mindist();
            IVP_Synapse_Real* const Next = Syn->next;
            if ((Mdist->StateFlags & IVP_Mindist_Base::FUNCTION_MASK) == 0)
            {
                IVP_Core* Other = Mdist->synapse[0].l_obj->core;
                if (Other == this)
                {
                    Other = Mdist->synapse[1].l_obj->core;
                }

                if ((static_cast<uint8_t>(Other->Flags) & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0)
                {
                    if ((static_cast<uint8_t>(Flags) & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0)
                    {
                        delete Mdist;
                    }
                }
                else if (Other->ObjectHashMap == nullptr)
                {
                    Mdist->DispatchNarrowPhaseSolve();
                    if ((Mdist->StateFlags & IVP_Mindist_Base::RECALC_RESULT_MASK) == 0 &&
                        !(Mdist->SeparationGap >= G_IVP_MindistSettings.max_distance_for_friction))
                    {
                        ++Environment->sim_unit_mem->State;
                        IVP_ListManager* FrictionSystem = nullptr;
                        int32_t HavingNew = 0;
                        Mdist->try_to_generate_managed_friction(&FrictionSystem, &HavingNew, OwningSimUnit, 1);
                        IVP_U_Memory* const Arena = Environment->sim_unit_mem;
                        --Arena->State;
                        Arena->reset_chunks();
                        if (HavingNew == 1)
                        {
                            Result = 1;
                            Other->update_time_of_last_motion();
                        }
                    }
                }
            }
            Syn = Next;
        }
    }
    return Result;
}

// Ipion revive_for_simulation's per-core step:
//   every object's flags low byte := IVP_MT_MOVING, n-1..0.
//   mark_active_and_sync_objects().
//   Alpha = ((next_psi_time_base - current_time.time_base) + next_psi_time_offset)
//     - current_time.time_offset, on the x87 stack.
//   Alpha > 1e-10f (ordered) -> {(float)Alpha, (float)(1.0 /
//     Alpha)} with the unrounded Alpha as divisor; else {env->delta_time,
//     env->inv_delta_time}.
//   synchronize_simulation_time_snapshot(pair).
//   Result = grow_friction_system().
//   per object n-1..0: event {Environment, Obj} -> the cluster manager's
//     fire_event_object_revived; a second event {Environment (re-read), Obj}
//     -> the environment's fire_event_object_revived.
// Retail: 0x0634b480
int IVP_Core::revive_pass()
{
    for (int32_t ObjIndex = static_cast<int32_t>(Objects.n_elems) - 1; ObjIndex >= 0; --ObjIndex)
    {
        IVP_Real_Object* const Obj = Objects.elems[ObjIndex];
        Obj->flags = IVP_Real_Object::WithMovementState(Obj->flags, IVP_MT_MOVING);
    }

    mark_active_and_sync_objects();

    IVP_Environment* const Env = this->Environment;
    const double CurrentTimeBase = (double)(Env->current_time.time_base);
    const double CurrentTimeOffset = (double)(Env->current_time.time_offset);
    const double Alpha = (((double)(Env->next_psi_time_base) - CurrentTimeBase) +
                          (double)(Env->next_psi_time_offset)) - CurrentTimeOffset;

    float DeltaTime;
    float InvDeltaTime;
    if (Alpha > (double)(1.0e-10f))
    {
        DeltaTime = (float)(Alpha);
        InvDeltaTime = (float)(1.0 / Alpha);
    }
    else
    {
        DeltaTime = Env->delta_time;
        InvDeltaTime = Env->inv_delta_time;
    }
    synchronize_simulation_time_snapshot(DeltaTime, InvDeltaTime);

    const int Result = grow_friction_system();

    for (int32_t ObjIndex = static_cast<int32_t>(Objects.n_elems) - 1; ObjIndex >= 0; --ObjIndex) // count read once
    {
        IVP_Real_Object* const Obj = Objects.elems[ObjIndex];
        IVP_Environment_Object_Notify_Event RevivedEvent{ this->Environment, Obj };
        this->Environment->cluster_manager->fire_event_object_revived(&RevivedEvent);
        IVP_Environment_Object_Notify_Event ListenerEvent{ this->Environment, Obj };
        this->Environment->fire_event_object_revived(&ListenerEvent);
    }

    return Result;
}

// The call OwningSimUnit->revive_if_sleeping(Environment) that
// wake_or_ensure_simulation() makes inline.
void IVP_Core::revive_sleeping_core()
{
    OwningSimUnit->revive_if_sleeping(Environment);
}

// Retail: 0x06349180
void IVP_Core::register_controller(IVP_Controller* Controller)
{
    Controllers.Add(Controller);
    OwningSimUnit->register_core_with_controller(Controller, this);
}

// Retail: 0x06349110
void IVP_Core::detach_controller(IVP_Controller* Controller)
{
    Controllers.RemoveElement(Controller);

    // No null test on OwningSimUnit, as in the original.
    OwningSimUnit->detach_core_from_controller_bucket(Controller, this);
}

// Hashmap mode: IVP_VHash_Store::FindElem(Key) on ObjectHashMap. Single-slot
// mode: the cached candidate when its FrictionSystem equals Key. The original
// function has 16 callers, some on other classes; only the IVP_Core ones are
// ported.
// Retail: 0x06347c40
IVP_Friction_Info_For_Core* IVP_Core::find_object_hash_entry(unsigned Key) const
{
    if ((this->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) == IVP_CORE_PHYSICAL_UNMOVEABLE_TRUE)
    {
        if (this->ObjectHashMap == nullptr)
            return nullptr;
        return static_cast<IVP_Friction_Info_For_Core*>(
            static_cast<IVP_VHash_Store*>(this->ObjectHashMap)->FindElem(reinterpret_cast<void*>(Key)));
    }

    IVP_Friction_Info_For_Core* Candidate = static_cast<IVP_Friction_Info_For_Core*>(this->ObjectHashMap);
    if (Candidate == nullptr)
        return nullptr;

    unsigned CandidateKey = static_cast<unsigned>(reinterpret_cast<uintptr_t>(Candidate->FrictionSystem));
    return (CandidateKey == Key) ? Candidate : nullptr;
}

// Registers Candidate under its FrictionSystem. Hashmap mode: a null
// ObjectHashMap is first created (the constructor runs only on a non-null
// block), then AddElem inserts (key, Candidate). Single-slot mode:
// ObjectHashMap = Candidate (no free; the slot never owns it).
// Retail: 0x06347c80
void IVP_Core::register_object_hash_entry(IVP_Friction_Info_For_Core* Candidate)
{
    if ((this->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) == IVP_CORE_PHYSICAL_UNMOVEABLE_TRUE)
    {
        if (this->ObjectHashMap == nullptr)
        {
            // MSVCRT operator new returns NULL on failure.
            this->ObjectHashMap = new (std::nothrow) IVP_VHash_Store(2);
        }

        unsigned CandidateKey = static_cast<unsigned>(reinterpret_cast<uintptr_t>(Candidate->FrictionSystem));
        static_cast<IVP_VHash_Store*>(this->ObjectHashMap)->AddElem(reinterpret_cast<void*>(CandidateKey), Candidate);
    }
    else
    {
        this->ObjectHashMap = Candidate;
    }
}

// Hashmap mode: RemoveElem removes the entry keyed by Candidate's
// FrictionSystem. Single-slot mode: ObjectHashMap = 0 without checking that
// Candidate is the cached one.
// Retail: 0x06347d20
void IVP_Core::unregister_object_hash_entry(IVP_Friction_Info_For_Core* Candidate)
{
    if ((this->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) == IVP_CORE_PHYSICAL_UNMOVEABLE_TRUE)
    {
        unsigned CandidateKey = static_cast<unsigned>(reinterpret_cast<uintptr_t>(Candidate->FrictionSystem));
        static_cast<IVP_VHash_Store*>(this->ObjectHashMap)->RemoveElem(reinterpret_cast<void*>(CandidateKey));
    }
    else
    {
        this->ObjectHashMap = nullptr;
    }
}

// IVP_Core::release_object_hash_entry is defined in
// ivp_friction_solver.cpp, next to IVP_Friction_Info_For_Core's users.

// Sole caller IVP_Real_Object::init_core_rest_state_and_damping, with this =
// Self->core, after Self->ApplyLocalCsys(&LocalCsys) and with the same LocalCsys.
//   MWorldFCore.mmult4(LocalCsys, &MWorldFCore);
//   PosWorldFCore = MWorldFCore.vv;
//   QWorldFCore.set_from_matrix(&MWorldFCore);     // reads the rotation only
//   QWorldFCoreNext = QWorldFCore;
// Retail: 0x063474d0
void IVP_Core::init_world_transform_from_local_csys(const IVP_U_Matrix* LocalCsys)
{
    MWorldFCore.mmult4(LocalCsys, &MWorldFCore); // result == this

    PosWorldFCore.x = MWorldFCore.vv.k[0];
    PosWorldFCore.y = MWorldFCore.vv.k[1];
    PosWorldFCore.z = MWorldFCore.vv.k[2];

    QWorldFCore.set_from_matrix(&MWorldFCore);
    QWorldFCoreNext = QWorldFCore;
}

// See the header. x87: 1/Izz and 1/Iyy stay on the stack and
// feed the isotropy test unrounded; 1/Ixx is the float re-read from InvRotInertia.x;
// the (1/Ixx - 1/Iyy) difference is rounded through a float local.
//   S = ((A - Cf)^2 + d3f^2) + (B - A)^2,   d3f = (float)(Cf - B)
//   M = (Cf^2 + B^2) + A^2
// with A = 1/Izz, B = 1/Iyy, Cf = (float)(1/Ixx). M * 0.010000001f > S sets
// IVP_CORE_ROT_INERTIAS_ARE_EQUAL to 1; <= or unordered sets it to 0.
// Retail: 0x06347410
void IVP_Core::RecomputeInverseInertia()
{
    const double InvIzz = 1.0 / (double)(RotInertia.z); // A
    const double InvIyy = 1.0 / (double)(RotInertia.y); // B
    const double InvIxx = 1.0 / (double)(RotInertia.x);
    InvRotInertia.x = (float)(InvIxx);
    InvRotInertia.y = (float)(InvIyy);
    InvRotInertia.z = (float)(InvIzz);
    InvMass = (float)(1.0 / (double)(Mass));

    const double InvIxxF = InvRotInertia.x; // re-read as float
    const double D1 = InvIyy - InvIzz;
    const double D2 = InvIzz - InvIxxF;
    const float D3 = (float)(InvIxxF - InvIyy);
    const double Spread = (D2 * D2 + (double)(D3) * D3) + D1 * D1;
    const double Magnitude = (InvIxxF * InvIxxF + InvIyy * InvIyy) + InvIzz * InvIzz;

    if (Magnitude * (double)(0.010000001f) > Spread)
        Flags = (Flags & 0xffffff7fu) | 0x40u;
    else
        Flags = Flags & 0xffffff3fu;

    DAngularLimitFactor = (float)(0.5 / (double)(UpperLimitRadius));
}

// ============================================================================
// The core helpers PhySys calls. x87 values that stay on the stack are kept in
// double; every float store is a (float) conversion.
// ============================================================================

// Ratio = NewMass / Mass on the stack; Mass = NewMass; each
// RotInertia component = float(Ratio * component); then RecomputeInverseInertia().
// Retail: 0x06347c10
void IVP_Core::set_mass(float NewMass)
{
    const double Ratio = (double)(NewMass) / Mass;
    Mass = NewMass;
    RotInertia.x = (float)(Ratio * RotInertia.x);
    RotInertia.y = (float)(Ratio * RotInertia.y);
    RotInertia.z = (float)(Ratio * RotInertia.z);
    RecomputeInverseInertia();
}

// RotInertia = *Inertia; then RecomputeInverseInertia().
// Retail: 0x06346bb0
void IVP_Core::set_rotation_inertia(const Vector* Inertia)
{
    RotInertia.x = Inertia->x;
    RotInertia.y = Inertia->y;
    RotInertia.z = Inertia->z;
    RecomputeInverseInertia();
}

// K = InvMass * Magnitude on the stack; the three accumulators
// get K * Direction + SpeedChange, stored z, x, y.
// Retail: 0x06346a00
void IVP_Core::push_core_linear(const Vector* Direction, float Magnitude)
{
    const double K = (double)(InvMass) * Magnitude;
    const float NewY = (float)(K * Direction->y + SpeedChange.y);
    const float NewZ = (float)(K * Direction->z + SpeedChange.z);
    const float NewX = (float)(K * Direction->x + SpeedChange.x);
    SpeedChange.z = NewZ;
    SpeedChange.x = NewX;
    SpeedChange.y = NewY;
}

// Local = MWorldFCore.vimult(AxisWs); x * InvRotInertia.x
// stays on the stack, y / z products are stored as floats; RotSpeedChange +=
// each * Magnitude.
// Retail: 0x06346c80
void IVP_Core::push_core_angular_ws(const Vector* AxisWs, float Magnitude)
{
    IVP_U_Point In;
    In.set(AxisWs->x, AxisWs->y, AxisWs->z);
    IVP_U_Point Local;
    MWorldFCore.vimult(&In, &Local);

    const double ScaledX = (double)(Local.k[0]) * InvRotInertia.x;
    const float ScaledY = (float)((double)(Local.k[1]) * InvRotInertia.y);
    const float ScaledZ = (float)((double)(Local.k[2]) * InvRotInertia.z);
    RotSpeedChange.x = (float)(ScaledX * Magnitude + RotSpeedChange.x);
    RotSpeedChange.y = (float)((double)(ScaledY) * Magnitude + RotSpeedChange.y);
    RotSpeedChange.z = (float)((double)(ScaledZ) * Magnitude + RotSpeedChange.z);
}

// The same as push_core_angular_ws() without the transform.
// Retail: 0x06346d80
void IVP_Core::push_core_angular_cs(const Vector* AxisCs, float Magnitude)
{
    const double ScaledX = (double)(InvRotInertia.x) * AxisCs->x;
    const float ScaledY = (float)((double)(InvRotInertia.y) * AxisCs->y);
    const float ScaledZ = (float)((double)(InvRotInertia.z) * AxisCs->z);
    RotSpeedChange.x = (float)(ScaledX * Magnitude + RotSpeedChange.x);
    RotSpeedChange.y = (float)((double)(ScaledY) * Magnitude + RotSpeedChange.y);
    RotSpeedChange.z = (float)((double)(ScaledZ) * Magnitude + RotSpeedChange.z);
}

// The sole caller sums it over the cores.
// The sum stays on the x87 stack and is returned unrounded, in the original's order:
//   Lin = ((L.x*L.x + L.y*L.y) + L.z*L.z) * Mass
//   Rot = (A.y^2*Iy + A.z^2*Iz) + A.x^2*Ix
//   E   = (Lin + Rot) * 0.5f
// Retail: 0x06346800
double IVP_Core::calc_kinetic_energy(const Vector* LinearVelocity, const Vector* AngularVelocityOS) const
{
    const double Ax = AngularVelocityOS->x;
    const double Ay = AngularVelocityOS->y;
    const double Az = AngularVelocityOS->z;
    const double Lx = LinearVelocity->x;
    const double Ly = LinearVelocity->y;
    const double Lz = LinearVelocity->z;

    const double Lin = ((Lx * Lx + Ly * Ly) + Lz * Lz) * (double)(Mass);
    const double Rot = ((Ay * Ay) * (double)(RotInertia.y) + (Az * Az) * (double)(RotInertia.z)) +
                       (Ax * Ax) * (double)(RotInertia.x);
    return (Lin + Rot) * (double)(0.5f);
}

// Ipion's IVP_Core::calc_at_matrix. The sole caller passes
// Environment->current_time and an output matrix.
//   MovementState low byte (signed) >= IVP_MT_NOT_SIM -> copy MWorldFCore.
//   DeltaExt = ((Base - TimeOfLastPsi.time_base) + Offset) -
//     TimeOfLastPsi.time_offset on the x87 stack, with a float copy; the
//     UNROUNDED value equal to 0.0f or unordered -> the same copy.
//   Alpha = float(Delta * IDeltaTime) (Delta = the float copy); a local quat
//     = set_interpolate_quat(&QWorldFCore, &QWorldFCoreNext, Alpha),
//     then set_matrix(OutMatrix).
//   OutMatrix->vv = DeltaWorldFCore (the linear velocity) * Delta +
//     PosWorldFCore -- the float elapsed time, NOT Alpha; product and sum
//     stay on the stack, one rounding each.
// Retail: 0x06346890
void IVP_Core::calc_interpolated_transform(float CurrentTimeBase, float CurrentTimeOffset,
                                            IVP_U_Matrix* OutMatrix) const
{
    if (!(static_cast<int8_t>(MovementState & 0xFFu) < IVP_MT_NOT_SIM))
    {
        std::memcpy(OutMatrix, &MWorldFCore, sizeof(IVP_U_Matrix));
        return;
    }

    const double DeltaExt = (((double)(CurrentTimeBase) - TimeOfLastPsi.time_base) + CurrentTimeOffset) -
                            TimeOfLastPsi.time_offset;
    const float Delta = (float)(DeltaExt);

    if (!(DeltaExt < 0.0 || DeltaExt > 0.0)) // equal or unordered
    {
        std::memcpy(OutMatrix, &MWorldFCore, sizeof(IVP_U_Matrix));
        return;
    }

    const float Alpha = (float)((double)(Delta) * IDeltaTime);

    IVP_U_Quat InterpolatedQuat;
    InterpolatedQuat.set_interpolate_quat(&QWorldFCore, &QWorldFCoreNext, Alpha);
    InterpolatedQuat.set_matrix(OutMatrix);

    OutMatrix->vv.y = (float)((double)(Delta) * DeltaWorldFCore.y + PosWorldFCore.y);
    OutMatrix->vv.z = (float)((double)(Delta) * DeltaWorldFCore.z + PosWorldFCore.z);
    OutMatrix->vv.x = (float)((double)(Delta) * DeltaWorldFCore.x + PosWorldFCore.x);
}

// Ipion's IVP_Core::damp_object(delta_time, rot_factor, speed_factor):
//   DTx = dt*Rot.x kept on the stack; DTy, DTz the same, each with a float copy.
//   Quad = ((DTz*DTz + DTy*DTy) + DTx*DTx) unrounded; >= 0.5f
//     takes the exp branch, < or unordered the linear one.
//   linear: Fx = 1.0f - DTx (kept), Fy = float(1 - DTy_f), Fz = float(1 - DTz_f).
//   exp (the x87 exp idiom, exp(-v)): Fx = exp(-DTx) kept, Fy =
//     float(exp(-DTy_f)), Fz = float(exp(-DTz_f)).
//   S = dt*speed_factor kept; >= 0.9f -> exp(-S), < or
//     unordered -> 1.0f - S; kept.
//   RotSpeed.y/z = float(Fy/Fz * RotSpeed.y/z), RotSpeed.x
//     = float(Fx * RotSpeed.x), Speed.x/y/z = float(Fs * Speed.c).
// Retail: 0x06346a50
void IVP_Core::apply_velocity_damping(float DeltaTime, const Vector* RotDampVec, float SpeedDampValue)
{
    const double DTx = (double)(DeltaTime) * RotDampVec->x;
    const double DTyExt = (double)(DeltaTime) * RotDampVec->y;
    const float DTy = (float)(DTyExt);
    const double DTzExt = (double)(DeltaTime) * RotDampVec->z;
    const float DTz = (float)(DTzExt);
    const double Quad = (DTzExt * DTzExt + DTyExt * DTyExt) + DTx * DTx;

    double Fx;
    float Fy;
    float Fz;
    if (!(Quad >= 0.5))
    {
        Fx = 1.0 - DTx;
        Fy = (float)(1.0 - (double)(DTy));
        Fz = (float)(1.0 - (double)(DTz));
    }
    else
    {
        Fx = std::exp(-DTx);
        Fy = (float)(std::exp(-(double)(DTy)));
        Fz = (float)(std::exp(-(double)(DTz)));
    }

    const double S = (double)(DeltaTime) * SpeedDampValue;
    const double Fs = !(S >= (double)(0.9f)) ? (1.0 - S) : std::exp(-S);

    RotSpeed.z = (float)((double)(Fz) * RotSpeed.z);
    RotSpeed.x = (float)(Fx * RotSpeed.x);
    RotSpeed.y = (float)((double)(Fy) * RotSpeed.y);

    Speed.x = (float)(Fs * Speed.x);
    Speed.y = (float)(Fs * Speed.y);
    Speed.z = (float)(Fs * Speed.z);
}

// MovementState's signed low byte >= IVP_MT_SLOW damps
// with RotSpeedDamp + 0.1f per axis and SpeedDamp + 0.1f (one rounding each);
// otherwise passes &RotSpeedDamp and SpeedDamp unchanged. Both paths call
// apply_velocity_damping() with DeltaTime.
// Retail: 0x06346980
void IVP_Core::damp_velocities(float DeltaTime)
{
    if (!(static_cast<int8_t>(MovementState & 0xFFu) < IVP_MT_SLOW))
    {
        Vector FudgedRotDamp;
        FudgedRotDamp.x = RotSpeedDamp.x + 0.1f;
        FudgedRotDamp.y = RotSpeedDamp.y + 0.1f;
        FudgedRotDamp.z = RotSpeedDamp.z + 0.1f;
        apply_velocity_damping(DeltaTime, &FudgedRotDamp, SpeedDamp + 0.1f);
    }
    else
    {
        apply_velocity_damping(DeltaTime, &RotSpeedDamp, SpeedDamp);
    }
}

// calc_impulse_deltas() accumulated into RotSpeedChange /
// SpeedChange; commit_speed_changes() flushes them.
// Retail: 0x06346c00
void IVP_Core::apply_impulse_at_point(const Vector* LeverArmOS, const Vector* PointImpulseOS,
                                       const Vector* PointImpulseWS)
{
    Vector LinearDelta, AngularDelta;
    calc_impulse_deltas(LeverArmOS, PointImpulseOS, PointImpulseWS, &LinearDelta, &AngularDelta);

    RotSpeedChange.x += AngularDelta.x;
    RotSpeedChange.y += AngularDelta.y;
    RotSpeedChange.z += AngularDelta.z;

    SpeedChange.x += LinearDelta.x;
    SpeedChange.y += LinearDelta.y;
    SpeedChange.z += LinearDelta.z;
}

// RotSpeed / Speed += the accumulators, which are then zeroed.
// Retail: 0x06346dd0
void IVP_Core::commit_speed_changes()
{
    RotSpeed.x += RotSpeedChange.x;
    RotSpeed.y += RotSpeedChange.y;
    RotSpeed.z += RotSpeedChange.z;

    Speed.x += SpeedChange.x;
    Speed.y += SpeedChange.y;
    Speed.z += SpeedChange.z;

    RotSpeedChange.x = 0.0f;
    RotSpeedChange.y = 0.0f;
    RotSpeedChange.z = 0.0f;

    SpeedChange.x = 0.0f;
    SpeedChange.y = 0.0f;
    SpeedChange.z = 0.0f;
}

// Zeroes RotSpeedChange then SpeedChange, leaving Pad80 alone. Sole caller
// the friction system's undo path (IVP_ListManager::UndoComplexPushes).
// Retail: 0x06346960
void IVP_Core::clear_speed_change()
{
    RotSpeedChange.x = 0.0f;
    RotSpeedChange.y = 0.0f;
    RotSpeedChange.z = 0.0f;
    SpeedChange.x = 0.0f;
    SpeedChange.y = 0.0f;
    SpeedChange.z = 0.0f;
}

// Ipion's IVP_Core::undo_synchronize_rot_z: RotSpeed and
// QWorldFCoreNext from the record, then OldSyncInfo = 0 (arena memory,
// not freed).
// The sole caller runs this when the record's WasPushedDuringImpactSystem is 0
// and does not null-check OldSyncInfo either.
// Retail: 0x063473b0
void IVP_Core::restore_fast_sim_snapshot()
{
    const IVP_Old_Sync_Rot_Z* Sync = OldSyncInfo;

    RotSpeed.x = Sync->OldSyncRotSpeed.x;
    RotSpeed.y = Sync->OldSyncRotSpeed.y;
    RotSpeed.z = Sync->OldSyncRotSpeed.z;

    QWorldFCoreNext = Sync->OldSyncQWorldFCore;

    OldSyncInfo = nullptr;
}

// Objects.Clear().
// Retail: 0x06347630
void IVP_Core::clear_objects_vector()
{
    Objects.Clear();
}

// The sole caller calls it per core of a sim unit with Environment->current_time
// and puts the result into MovementState's low byte.
//
// Two "has this core moved enough" checks, each comparing a squared position
// delta and a quaternion-similarity term against its own pair of thresholds
// -- a SHORT-term pair
// (against QWorldFCoreNext/PosLastMotion/QLastMotion, ~1e-4 / ~2.5e-5) and a
// LONG-term pair (against QWorldFCore/PosLastLongMotion/QLastLongMotion,
// 0.01 / 0.04, roughly 100x looser). Both checks share the exact rotation-
// similarity formula `2*(1 - dot(Qa,Qb)^2) * UpperLimitRadius^2`.
//
//   1. If EITHER short-term delta exceeds its threshold: update the
//      short-term checkpoint (QLastMotion=QWorldFCoreNext, PosLastMotion=
//      PosWorldFCore, TimeOfLastMotion=int/frac-split(CurrentTimeBase+
//      CurrentTimeOffset), same idiom as update_time_of_last_motion), THEN
//      fall through into the long-term check below (no return here).
//   2. Else (both short-term deltas small): return 2 if elapsed time since
//      the (unchanged) TimeOfLastMotion is <= Environment->freeze_check_dtime,
//      else return 3.
//   3. Long-term check (reached only via step 1's fallthrough): if EITHER
//      long-term delta exceeds its threshold, update the long-term
//      checkpoint (QLastLongMotion=QWorldFCore, PosLastLongMotion=
//      PosWorldFCore, TimeOfLastLongMotion=int/frac-split(...)) and return 1
//      unconditionally. Else, return 1 if elapsed time since the (unchanged)
//      TimeOfLastLongMotion is <= 4.0f, else return 3.
//
// Port-local name.
// Retail: 0x063478f0
int IVP_Core::classify_motion_state(float CurrentTimeBase, float CurrentTimeOffset)
{
    // Every threshold test is taken only on strictly greater, so NaN never
    // counts as movement and the elapsed tests give the "recent" result
    // (2 / 1) on NaN. Constants by their exact bits: 0.01 and 0.04 are one ulp
    // above the nearest float literal.
    const double ShortPosThresholdSq = IVP_Core_Float_From_Bits(0x38d1b717u);
    const double ShortRotThreshold = IVP_Core_Float_From_Bits(0x37d1b717u);
    const double LongPosThresholdSq = IVP_Core_Float_From_Bits(0x3c23d70bu);
    const double LongRotThreshold = IVP_Core_Float_From_Bits(0x3d23d70bu);
    const double LongElapsedThreshold = IVP_Core_Float_From_Bits(0x40800000u);

    // ((dz*dz + dy*dy) + dx*dx) on unrounded differences.
    const double ShortDX = (double)(PosWorldFCore.x) - PosLastMotion.x;
    const double ShortDY = (double)(PosWorldFCore.y) - PosLastMotion.y;
    const double ShortDZ = (double)(PosWorldFCore.z) - PosLastMotion.z;
    bool bShortMoved = ((ShortDZ * ShortDZ + ShortDY * ShortDY) + ShortDX * ShortDX) > ShortPosThresholdSq;
    if (!bShortMoved)
    {
        // Dot = ((Qlm.w*Qn.w + Qlm.z*Qn.z) + Qlm.y*Qn.y) + Qn.x*Qlm.x;
        // ((1 - Dot*Dot) * 2) * R * R.
        const double Dot = (((double)(QLastMotion.w) * QWorldFCoreNext.w +
                             (double)(QLastMotion.z) * QWorldFCoreNext.z) +
                            (double)(QLastMotion.y) * QWorldFCoreNext.y) +
                           (double)(QWorldFCoreNext.x) * QLastMotion.x;
        const double RotTerm = (((1.0 - Dot * Dot) + (1.0 - Dot * Dot)) * UpperLimitRadius) * UpperLimitRadius;
        bShortMoved = RotTerm > ShortRotThreshold;
    }

    if (!bShortMoved)
    {
        // ((t.base - last.base) + t.offset) - last.offset
        // against Environment->freeze_check_dtime; not greater (or unordered) -> 2, else 3.
        const double Elapsed = (((double)(CurrentTimeBase) - TimeOfLastMotion.time_base) + CurrentTimeOffset) -
                               TimeOfLastMotion.time_offset;
        return !(Elapsed > Environment->freeze_check_dtime) ? 2 : 3;
    }

    // Short-term checkpoint. Sum = offset + base stays on
    // the stack for both the int/frac split here and the long-term one below.
    QLastMotion = QWorldFCoreNext;
    PosLastMotion.x = PosWorldFCore.x;
    PosLastMotion.y = PosWorldFCore.y;
    PosLastMotion.z = PosWorldFCore.z;
    const double Sum = (double)(CurrentTimeOffset) + CurrentTimeBase;
    const int32_t SumInt = static_cast<int32_t>(Sum); // MSVCRT ftol, truncates
    const float SumIntPart = (float)(SumInt);
    const float SumFrac = (float)(Sum - (double)(SumInt));
    TimeOfLastMotion.time_base = SumIntPart;
    TimeOfLastMotion.time_offset = SumFrac;

    // The long-term pair against QWorldFCore.
    const double LongDX = (double)(PosWorldFCore.x) - PosLastLongMotion.x;
    const double LongDY = (double)(PosWorldFCore.y) - PosLastLongMotion.y;
    const double LongDZ = (double)(PosWorldFCore.z) - PosLastLongMotion.z;
    bool bLongMoved = ((LongDZ * LongDZ + LongDY * LongDY) + LongDX * LongDX) > LongPosThresholdSq;
    if (!bLongMoved)
    {
        const double Dot = (((double)(QLastLongMotion.w) * QWorldFCore.w +
                             (double)(QLastLongMotion.z) * QWorldFCore.z) +
                            (double)(QLastLongMotion.y) * QWorldFCore.y) +
                           (double)(QLastLongMotion.x) * QWorldFCore.x;
        const double RotTerm = (((1.0 - Dot * Dot) + (1.0 - Dot * Dot)) * UpperLimitRadius) * UpperLimitRadius;
        bLongMoved = RotTerm > LongRotThreshold;
    }

    if (!bLongMoved)
    {
        // Not greater than 4.0 (or unordered) -> 1, else 3.
        const double LongElapsed =
            (((double)(CurrentTimeBase) - TimeOfLastLongMotion.time_base) + CurrentTimeOffset) -
            TimeOfLastLongMotion.time_offset;
        return !(LongElapsed > LongElapsedThreshold) ? 1 : 3;
    }

    // Long-term checkpoint from the same Sum.
    QLastLongMotion = QWorldFCore;
    PosLastLongMotion.x = PosWorldFCore.x;
    PosLastLongMotion.y = PosWorldFCore.y;
    PosLastLongMotion.z = PosWorldFCore.z;
    TimeOfLastLongMotion.time_base = SumIntPart;
    TimeOfLastLongMotion.time_offset = SumFrac;
    return 1;
}

// MindistEventStamp = Environment->mindist_event_stamp (raw dword), then
// IVP_Real_Object::recheck_mindists_of_other_cores on each object,
// last first. No null tests.
// Retail: 0x06347be0
void IVP_Core::notify_objects_and_cache_env_field()
{
    const uint32_t RawBits = *reinterpret_cast<const uint32_t*>(&Environment->mindist_event_stamp);
    MindistEventStamp = RawBits;

    for (int32_t I = static_cast<int32_t>(Objects.n_elems) - 1; I >= 0; --I)
    {
        Objects.elems[I]->recheck_mindists_of_other_cores();
    }
}

// See the header.
// Retail: 0x06347d80
void IVP_Core::wake_or_ensure_simulation()
{
    if ((Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0)
        return;

    if ((MovementState & 0xFFu) == IVP_MT_NOT_SIM)
        revive_sleeping_core();
    else
        ensure_in_simulation();
}

// IVP_Real_Object::EnsureInSimulation() on each object, last first, no null
// test. Sole caller recalc_contact_points_of_fixed_core().
// Retail: 0x06347db0
void IVP_Core::ensure_objects_in_simulation()
{
    for (int i = Objects.Len() - 1; i >= 0; --i)
    {
        Objects.ElementAt(i)->EnsureInSimulation();
    }
}

// Retail: 0x0634d510
void IVP_Real_Object_Free_Cache_Object(IVP_Real_Object* Object)
{
    IVP_NarrowPhaseCacheSlot* Slot = Object->cache_object;
    if (Slot != nullptr)
    {
        Slot->Owner = nullptr;
        Object->cache_object = nullptr;
    }
}

// Retail: 0x06347040
void IVP_Core::freeze_simulation_core()
{
    IVP_Core_StopMovementWithoutCollisionRecheck(this); // stop movement

    // current_time captured once (dword copies).
    const float NowHi = Environment->current_time.time_base;
    const float NowLo = Environment->current_time.time_offset;

    for (int32_t Index = static_cast<int32_t>(Objects.n_elems) - 1; Index >= 0; --Index)
    {
        IVP_Real_Object* Object = Objects.elems[Index];

        // Movement byte = 8.
        Object->flags = IVP_Real_Object::WithMovementState(Object->flags, IVP_MT_NOT_SIM);

        Environment->mindist_manager->RecheckOvElement(Object);

        // dt = ((now_hi - t_hi) + now_lo) - t_lo; both values advance with their
        // gradients, which are zeroed (each multiply reads before the store).
        IVP_Hull_Manager* Hull = &Object->hull_manager;
        const double SinceLastEdit = (((double)(NowHi) - Hull->LastEditTimeHi) + NowLo) - Hull->LastEditTimeLo;
        const double OuterGradient = Hull->OuterGradient;
        Hull->OuterGradient = 0.0f;
        Hull->OuterValueAtLastEdit = (float)(SinceLastEdit * OuterGradient + Hull->OuterValueAtLastEdit);
        const double InnerGradient = Hull->InnerGradient;
        Hull->InnerGradient = 0.0f;
        Hull->InnerValueAtLastEdit = (float)(SinceLastEdit * InnerGradient + Hull->InnerValueAtLastEdit);

        Hull->DrainAndShift();

        if (Object->cache_object != nullptr)
        {
            IVP_Real_Object_Free_Cache_Object(Object);
        }
    }
}

// Retail: 0x0634b590
void IVP_Core::fire_event_object_frozen()
{
    for (int32_t Index = static_cast<int32_t>(Objects.n_elems) - 1; Index >= 0; --Index)
    {
        IVP_Real_Object* Object = Objects.elems[Index];

        // Cluster manager listeners of this object
        // (IVP_Cluster_Manager::fire_event_object_frozen).
        IVP_Environment_Object_Notify_Event ClusterEvent;
        ClusterEvent.Env = Environment;
        ClusterEvent.Object = Object;
        Environment->cluster_manager->fire_event_object_frozen(&ClusterEvent);

        // Environment object listeners; the same {environment, object} record,
        // built a second time.
        IVP_Environment_Object_Notify_Event EnvironmentEvent;
        EnvironmentEvent.Env = Environment;
        EnvironmentEvent.Object = Object;
        Environment->fire_event_object_frozen(&EnvironmentEvent);
    }
}

// Retail: 0x0634b5e0
void IVP_Core::freeze_and_fire_object_frozen()
{
    freeze_simulation_core();
    fire_event_object_frozen();
}

//   W = MWorldFCore.vmult(RotSpeed) in the original's summation order: rows 1
//     and 2 as (r.x*p.x + r.z*p.z) + r.y*p.y and row 0 as (r.z*p.z + r.y*p.y) +
//     r.x*p.x, stored as floats -- inlined here in that order (the generic
//     IVP_U_Matrix3::vmult sums in another order, in float).
//   D = PositionWs - MWorldFCore.vv, kept on the x87 stack.
//   C = W x D: Cx = Wy*Dz - Wz*Dy and Cy = Wz*Dx - Wx*Dz are stored as floats,
//     Cz = Wx*Dy - Wy*Dx stays on the stack.
//   Out.z = float(Cz + Speed.z), Out.x = float(Cx + Speed.x), Out.y =
//     float(Cy + Speed.y).
// Retail: 0x06346290
void IVP_Core::get_surface_speed(const IVP_U_Point* PositionWs, IVP_U_Point* SpeedWsOut) const
{
    const IVP_U_Matrix3& M = MWorldFCore;
    const float Wx = (float)(((double)(M.rows[0].k[2]) * RotSpeed.z + (double)(M.rows[0].k[1]) * RotSpeed.y) + (double)(M.rows[0].k[0]) * RotSpeed.x);
    const float Wy = (float)(((double)(M.rows[1].k[0]) * RotSpeed.x + (double)(M.rows[1].k[2]) * RotSpeed.z) + (double)(M.rows[1].k[1]) * RotSpeed.y);
    const float Wz = (float)(((double)(M.rows[2].k[0]) * RotSpeed.x + (double)(M.rows[2].k[2]) * RotSpeed.z) + (double)(M.rows[2].k[1]) * RotSpeed.y);

    const double Dx = (double)(PositionWs->x) - MWorldFCore.vv.x;
    const double Dy = (double)(PositionWs->y) - MWorldFCore.vv.y;
    const double Dz = (double)(PositionWs->z) - MWorldFCore.vv.z;

    const float Cx = (float)(Dz * Wy - Wz * Dy);
    const float Cy = (float)(Wz * Dx - Dz * Wx);
    const double Cz = Dy * Wx - Wy * Dx;

    SpeedWsOut->z = (float)(Cz + Speed.z);
    SpeedWsOut->x = (float)((double)(Cx) + Speed.x);
    SpeedWsOut->y = (float)((double)(Cy) + Speed.y);
}


