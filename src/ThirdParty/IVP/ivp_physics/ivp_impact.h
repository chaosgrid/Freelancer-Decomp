// Declarations of the IVP impact system: the long-term impact solve of a contact and the
// IVP_Impact_System that propagates an impact through the pushed cores.
//
// The mapping from the port's class names to the Ipion SDK's is in the block below.
//
// Retail: Common.dll (Ipion physics), IVP_Impact_System.

#pragma once

// The Ipion impact system. Names are the Ipion SDK's roles (IVP_Mindist::do_impact,
// IVP_Impact_Solver_Long_Term::do_impact_long_term, IVP_Impact_System). Port names of the
// classes, from ivp_mindist.h:
//   IVP_Impact_Solver_Long_Term    = Ipion's name (the contact point's Owner)
//   IVP_Contact_Point              = Ipion's name
//   IVP_ListManager                = Ipion IVP_Friction_System
//   IVP_ListManager_CorePairEntry  = Ipion IVP_Friction_Core_Pair
//   IVP_Ledge_Mindist              = Ipion IVP_Mindist

#include "../ivp_collision/ivp_mindist.h"

// Ipion's IVP_Old_Sync_Rot_Z: the record IVP_Core::OldSyncInfo points at while an impact
// system runs. IVP_Core::recalc_interpolated_frame allocates it from the environment's
// frozen core arena and fills it; IVP_Core::restore_fast_sim_snapshot restores the core
// from it.
struct IVP_Old_Sync_Rot_Z
{
    Vector OldSyncRotSpeed;        // core RotSpeed at sync time
    // The 4th float of the OldSyncRotSpeed point; nothing writes or reads it.
    float Field_0x0c;
    IVP_U_Quat OldSyncQWorldFCore; // core QWorldFCoreNext at sync time
    // 0 at allocation; add_pushed_core_with_pairs_except sets 1 when the impact system
    // pushes the core.
    int32_t WasPushedDuringImpactSystem;
};

// The impact system, built on do_impact's stack. The vectors start without storage.
// LEnvironment, ImpactsWhileSystem and AssociatedFs are only written by
// init_and_solve_impact_system.
class IVP_Impact_System
{
public:
    IVP_Environment* LEnvironment;                    // Pair->CoreA->Environment
    int32_t ImpactsWhileSystem;                       // loop guard, at most 5000
    IVP_U_Vector<IVP_Core> PushedCores;               // cores whose speed the system changed
    IVP_U_Vector<IVP_Core> SyncedCores;               // cores whose IVP_Old_Sync_Rot_Z the system owns
    IVP_U_Vector<IVP_ListManager_CorePairEntry> Pairs; // core pairs taking part
    IVP_ListManager* AssociatedFs;

    IVP_Impact_System()
        : PushedCores(0)
        , SyncedCores(0)
        , Pairs(0)
    {
    }

    void init_and_solve_impact_system(IVP_Ledge_Mindist* Mindist, IVP_ListManager* Fs,
                                      IVP_ListManager_CorePairEntry* Pair, IVP_Contact_Point* Cp);

    // Re-runs the contact frame and the materials of every dist
    // of Pair except CpNot, and drops a dist from the friction system when its
    // long-term state says so.
    void recalc_pair_dists_except(IVP_ListManager_CorePairEntry* Pair, IVP_Contact_Point* CpNot);

    // `this` is not read.
    void synchronize_core_if_simulated(IVP_Core* Core);

    void add_pushed_core_with_pairs_except(IVP_Core* Core, IVP_ListManager_CorePairEntry* PairNot);

    // One impact of the system; 1 when an impact was done, 0
    // when nothing is left.
    int32_t test_loop_all_pairs();

    void clear_processed_state_of_core_dists(IVP_Core* Core);

    void recalc_all_affected_cores();
};

// Ipion's IVP_Mindist::do_impact. Only caller: IVP_Ledge_Mindist::do_impact.
void IVP_Mindist_Do_Impact(IVP_Ledge_Mindist* Mindist, IVP_Real_Object* ObjA, IVP_Real_Object* ObjB);

// Ipion's IVP_Impact_Solver_Long_Term::get_cos_sin_for_impact, a free function here because
// the original never reads its `this`.
void IVP_Impact_Solver_Long_Term_Get_Cos_Sin_For_Impact(float FrictionVal, float OrthComp,
                                                         float* OutCos, float* OutSin);
