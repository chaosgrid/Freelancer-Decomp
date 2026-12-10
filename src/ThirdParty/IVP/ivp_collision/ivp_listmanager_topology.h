// The topology of the friction system (IVP_ListManager, Ipion IVP_Friction_System) and the
// contact-axis energy split.
//
// Contact point destruction, the union-find connectivity and split over the registered cores and
// core pairs, and the per-core-pair energy budget with its restitution and impulse-split math.
// The functions living in other files are listed in the block below.
//
// Retail: Common.dll (Ipion physics), IVP_Friction_System.

#pragma once

// IVP_ListManager (the friction system, ivp_mindist.h) topology and the
// contact-axis energy split.
//   * IVP_Contact_Point::UnlinkFromObjects: the contact point's destructor
//     body (unlink + events).
//   * FindDisconnectedCore / SplitOffCoreGroup: union-find connectivity and
//     split over RegisteredCores / CorePairEntries, the ListManager twins of
//     IVP_Simulation_Unit::find_disconnected_core / split_off_core_group
//     (ivp_simulation_unit.cpp).
//   * TickAllCorePairBudgets .. ComputeAndApplyContactAxisImpulse: per-core-pair
//     energy budget and the restitution/impulse-split math on a stack scratch.
// IVP_ListManager::reset_time and further friction-system members live in
// ivp_friction_solver.cpp; two contact-frame helpers in ivp_contact_frame.cpp.

#include "ivp_mindist.h"
#include "../ivp_physics/ivp_core.h"

// IVP_Core_UnionFindGetFather is declared in ivp_core.h; do not redeclare it
// with `extern "C"` (C2732).

// get_contact_point -- the existing record of a dist or a new
// one (*OutTag 0 = found, 1 = created) (ivp_listmanager_topology.cpp).
IVP_Contact_Point* IVP_FindOrCreatePairRecord(IVP_Ledge_Mindist* Mindist, int32_t* OutTag);

// ---------------------------------------------------------------------------
// Scalar restitution / impulse-axis math.
// ---------------------------------------------------------------------------
// The scratch IVP_ListManager_CorePairEntry::ComputeAndApplyContactAxisImpulse
// builds on its stack and uses through Populate / ComputeEnergies /
// ApplyImpulses: the pair's relative linear and spin motion, each with the
// two sides' masses / axis inertias, and the energy in each. Side A is CoreA,
// the unmoveable side when there is one. No original class name is known.
struct IVP_PairContactAxisSetup
{
    float LinearAxis[3];     // Normalised CoreB.Speed - CoreA.Speed.
    float Pad03;             // Not written.
    float SpinAxisA[3];      // Normalised world spin delta, in A's frame.
    float Pad07;
    float SpinAxisB[3];      // The negated delta, in B's frame.
    float Pad0b;
    float LinearSpeed;       // |CoreB.Speed - CoreA.Speed|
    float MassA;
    float MassB;
    float InvMassA;
    float InvMassB;
    float SpinSpeed;         // |world spin delta|
    float AxisInertiaA;      // |RotInertia * SpinAxisA| (1.0f when below 1e-10f)
    float AxisInertiaB;
    float InvAxisInertiaA;
    float InvAxisInertiaB;
    float SpinEnergy;
    float LinearEnergy;
    IVP_Core* CoreA;
    IVP_Core* CoreB;
    float EnergySum;         // SpinEnergy + LinearEnergy

    // Orders the two cores (a kinematic
    // CoreB is swapped into CoreA), then stores the normalised relative
    // linear speed, the normalised relative world spin taken back into each
    // core's frame, the inertia-weighted lengths with their inverses, and the
    // masses / inverse masses.
    void Populate(IVP_Core* CoreA, IVP_Core* CoreB);

    // Two IVP_SolveContactAxisEnergySplit calls (spin, then linear)
    // into SpinEnergy / LinearEnergy, their sum into EnergySum.
    void ComputeEnergies();

    // Adds the two roots' impulses onto both cores' SpeedChange /
    // RotSpeedChange; only CoreA is gated on kinematic flags.
    void ApplyImpulses(float Scale);
};

// (A - sqrt(|A*A - (D+D)*(B+C)|)) * (1/(B+C)), left on the x87
// stack (double here); both callers round it to float.
double IVP_SolveContactAxisRoot(float A, float B, float C, float D);

// With t = A/(D+E) and X = A - t*E:
// 0.5f * ((A*A*C - (t*D)^2*B) - float(X*X*C)), left on the x87 stack.
double IVP_SolveContactAxisEnergySplit(float A, float B, float C, float D, float E);

// The two sides' IVP_Material* -- the object's
// material, or the environment material manager's get_material_by_index for
// a tagged feature. Implemented in ivp_contact_frame.cpp.
class IVP_Material;
