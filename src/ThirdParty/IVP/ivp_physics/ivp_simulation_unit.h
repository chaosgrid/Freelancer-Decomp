// Declaration of IVP_Simulation_Unit: a group of cores that are simulated together.
//
// Retail: Common.dll (Ipion physics), IVP_Simulation_Unit.

#pragma once

#include "ivp_core.h"
#include "../ivp_utility/ivp_u_vector.h"
#include <cstdint>
#include <cstddef>

class IVP_Event_Sim; // ivp_controller.h

// ============================================================================
// IVP_Simulation_Unit: a group of cores simulated together, created by
// IVP_Core's constructor.
//   State             the low byte (signed < 8: active, else sleeping)
//                     selects which of the manager's two lists
//                     (sim_units_head / still_units_head) holds the unit; the
//                     flag fields above it are listed with the class.
//   Prev / Next       links within that list.
//   Cores             inline buffer of 2.
//   ControllerBuckets no inline buffer (always heap-grown).
// ============================================================================

// One bucket per controller attached to cores of a unit, holding those cores.
// Its constructor sets Cores to 2 inline slots.
struct IVP_Sim_Unit_Controller_Bucket
{
    IVP_Controller* Controller;            // bucket key
    IVP_U_Vector_Fixed<IVP_Core, 2> Cores; // cores attached via Controller within this IVP_Simulation_Unit
};

class IVP_Simulation_Unit
{
public:
    // State: the movement state (EIVP_MovementState) in the low byte, then flag fields.
    enum : uint32_t
    {
        MOVEMENT_STATE_MASK = 0xffu,
        // Bits 8-9: the unit's cores or controllers changed; the next PSI step
        // rebalances the unit (rebalance_and_clear_topology_flag).
        TOPOLOGY_CHANGED_MASK = 0x300u,
        TOPOLOGY_CHANGED_TRUE = 0x100u,
        // Bits 10-11: a core of the unit moved faster than 1 in this PSI step.
        FAST_CORE_MASK = 0xc00u,
        FAST_CORE_TRUE = 0x400u,
        // Bits 12-13: after a step without a fast core, the previous step's
        // FAST_CORE field (the unit has just slowed down).
        JUST_SLOWED_DOWN_MASK = 0x3000u,
    };

    uint32_t State;
    IVP_Simulation_Unit* Prev;
    IVP_Simulation_Unit* Next;
    IVP_U_Vector_Fixed<IVP_Core, 2> Cores;                      // inline storage for 2
    IVP_U_Vector<IVP_Sim_Unit_Controller_Bucket> ControllerBuckets;  // no inline storage

    // Sets Cores' inline buffer, ControllerBuckets = {0,0,null} and State's low
    // byte to 8. Port-only: the original ANDs State with 0xffffc008 (keeping
    // the allocation's upper bits) and leaves Prev/Next uninitialized until the
    // unit is first pushed onto a manager list; here they start at zero. Only
    // the low byte of State and the pushed links are ever read, so this is not
    // observable.
    IVP_Simulation_Unit();

    // Called from IVP_Core::~IVP_Core when the core's sim unit (OwningSimUnit)
    // is set. Removes Core from the unit and from every controller bucket; a
    // unit left without cores is unlinked from
    // Core->Environment->sim_units_manager and freed.
    void detach_core(IVP_Core* Core);

    // Removes Core from the bucket keyed by Controller; an emptied bucket is
    // deleted and its slot removed. Caller: IVP_Core::detach_controller.
    void detach_core_from_controller_bucket(IVP_Controller* Controller, IVP_Core* Core);

    // The insertion twin -- ensure a bucket for Controller, append Core,
    // re-sort by priority. Caller: IVP_Core's controller add.
    void register_core_with_controller(IVP_Controller* Controller, IVP_Core* Core);

    // Insertion sort of ControllerBuckets by each controller's
    // get_controller_priority() (signed compare).
    void sort_controller_buckets_by_priority();

    // Swaps ControllerBuckets.elems[i] and [j].
    void swap_controller_buckets(int i, int j);

    // update_time_of_last_motion on every core, backwards. The same
    // loop IVP_Core::ensure_in_simulation inlines.
    void update_cores_last_motion_time();

    // The library's sim_unit_revive_for_simulation. IVP_Core::revive_sleeping_core
    // forwards here.
    void revive_if_sleeping(IVP_Environment* Environment);

    // Per-PSI motion classification. Each core's classify_motion_state result
    // goes into its MovementState low byte; when all report IVP_MT_CALM ("long
    // idle") every core is frozen (freeze_and_fire_object_frozen) and the unit
    // moves to the sleeping list with State low byte IVP_MT_NOT_SIM. Returns 1
    // if it went to sleep.
    int update_motion_and_maybe_sleep(IVP_Environment* Environment);

    // Clear and rebuild the controller buckets, rebalance (split off
    // disconnected core groups), then clear TOPOLOGY_CHANGED_MASK.
    void rebalance_and_clear_topology_flag();

    // Sets the TOPOLOGY_CHANGED field to TOPOLOGY_CHANGED_TRUE. The mask keeps
    // the bit being set, as the original does.
    void mark_topology_changed()
    {
        State = (State & ~(TOPOLOGY_CHANGED_MASK & ~TOPOLOGY_CHANGED_TRUE)) | TOPOLOGY_CHANGED_TRUE;
    }

    // Does a bucket keyed by Controller exist? (The original keeps this and
    // find_controller_bucket_index as separate functions.)
    bool has_controller_bucket(IVP_Controller* Controller);

    // New bucket keyed by Controller, appended.
    void create_controller_bucket(IVP_Controller* Controller);

    // Re-finds the bucket for Controller (a second search, as in
    // retail) and appends Core. The bucket must exist.
    void add_core_to_controller_bucket(IVP_Controller* Controller, IVP_Core* Core);

    // Rebuilds the buckets from every core's Controllers, then sorts them by
    // priority (sort_controller_buckets_by_priority).
    void rebuild_controller_buckets();

    // Deletes every bucket, then the bucket array; safe at any time, not only
    // at teardown.
    void clear_controller_buckets();

    // The unit's destructor body -- clear_controller_buckets, then the
    // ControllerBuckets and Cores buffers. The caller frees the unit
    // (detach_core among others).
    void free_vector_buffers();

    // Union-find connectivity check. Clears every core's
    // MergedCoreWhichReplacedIt, unions the cores each bucket's controller
    // connects (get_associated_controlled_cores), and returns the first
    // core whose master differs from the first core's, or null when the unit is
    // one connected group.
    IVP_Core* find_disconnected_core();

    // Moves every core whose master is TargetMaster (and any further
    // disconnected group found among the rest) into new units, pushed onto the
    // same manager with State IVP_MT_MOVING ("awake"), each with rebuilt
    // buckets.
    void split_off_core_group(IVP_Core* TargetMaster);

    // When a disconnected group exists, clear the buckets, split it
    // off and rebuild.
    void rebalance();

    // Moves every core of Source into Unit and unlinks Source from
    // the manager, reached through the last moved core's environment (an empty
    // Source dereferences null, as in retail). Source is not freed here.
    void absorb_cores_from(IVP_Simulation_Unit* Source);

    // Merge two units (clear buckets, absorb, rebuild); the inverse
    // of split_off_core_group.
    void merge_from(IVP_Simulation_Unit* Source);

    // Removes Core from Cores (backward search, shift-remove).
    void remove_core(IVP_Core* Core);

    // Index of the bucket keyed by Controller; -1 when absent.
    int find_controller_bucket_index(IVP_Controller* Controller);

    // Deletes the bucket keyed by Controller and removes its slot.
    void free_controller_bucket(IVP_Controller* Controller);

    // The library's simulate_single_sim_unit_psi, called by
    // IVP_Sim_Units_Manager::simulate_sim_units_psi.
    void simulate_single_sim_unit_psi(IVP_Event_Sim* EventSim, IVP_U_Vector<IVP_Core>* OutputCoreList);
};

// ============================================================================
// IVP_Sim_Units_Manager: owned by IVP_Environment (sim_units_manager), no
// vtable. Built by the environment constructor and released by the
// environment destructor with a bare operator delete (no destructor). Its
// methods file units on the two list heads by State's low byte. Method names
// are the Ipion library's (recalled, not in the binary).
// ============================================================================
class IVP_Sim_Units_Manager
{
public:
    IVP_Environment* environment;
    float Field_0x04;                     // 9.0f from the ctor; nothing reads it.
    float Field_0x08;                     // ~0.73f from the ctor; nothing reads it.
    float Field_0x0c;                     // 0.0f; nothing reads it.
    float Field_0x10;                     // 0.3f; nothing reads it.
    IVP_Simulation_Unit* sim_units_head;  // units with State low byte < 8
    uint8_t Field_0x18[0x18c];            // never written by the ctor; nothing accesses it.
    IVP_Simulation_Unit* still_units_head; // units with State low byte >= 8

    // Field_0x18 is left as allocated.
    explicit IVP_Sim_Units_Manager(IVP_Environment* Environment);

    // Pushes Unit at the front of the list its State selects.
    void add_sim_unit_to_manager(IVP_Simulation_Unit* Unit);

    // Unlinks Unit from the list its State selects. Both pick the list from
    // State at call time, so moving a unit is unlink, change State, push (as
    // revive_if_sleeping does).
    void rem_sim_unit_from_manager(IVP_Simulation_Unit* Unit);

    // Every active unit's PSI step. Called from
    // IVP_Environment::simulate_psi with its 128-slot core vector, which
    // receives every core of every active unit.
    void simulate_sim_units_psi(IVP_Environment* Environment, IVP_U_Vector<IVP_Core>* CoresWhichNeedCalcNextPsi);
};


