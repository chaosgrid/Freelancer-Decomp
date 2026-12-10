// Declarations of IVP_Environment, the root object of one physics world, and the managers it owns
// (IVP_Sim_Unit_Manager, IVP_Event_Manager, IVP_Range_Manager, gravity, performance counters).
//
// Also the IVP_Environment_Create_Parms a caller fills to create it.
//
// Retail: Common.dll (Ipion physics), IVP_Environment.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "ivp_anomaly_manager.h"
#include "ivp_time_event.h"
#include "../ivp_utility/ivp_u_memory.h"
#include "../ivp_utility/ivp_u_vector.h"

// Forward declarations
class IVP_Real_Object;
class IVP_Collision_Filter;
class IVP_Environment_Manager; // defined below IVP_Environment
class IVP_Material_Manager; // ivp_material.h
class IVP_U_Active_Value_Manager; // ivp_active_value.h
class IVP_Cluster;                 // ivp_real_object.h
class IVP_OV_Tree_Manager;         // ivp_ov_element.h
class IVP_Cluster_Manager;         // ivp_cluster_manager.h
class IVP_Universe_Manager;        // ivp_cluster_manager.h
class IVP_Sim_Units_Manager;       // ivp_simulation_unit.h
class IVP_Environment;
class IVP_Collision_Delegator_Root;  // ivp_collision.h
class IVP_Polygon;
class IVP_Ball;
class IVP_SurfaceManager;
struct IVP_RealObjectConstructionTemplate;
struct IVP_Environment_Create_Parms;

// The IVP SDK's IVP_Controller_Manager: holds only the environment. Its methods
// are the free functions in ivp_controller.cpp and ivp_environment.cpp.
class IVP_Controller_Manager
{
public:
    IVP_Environment* environment;
};

// IVP_Environment::cache_object_manager: the IVP SDK's IVP_Cache_Object_Manager.
// A ring of number_of_cache_objects cache objects (IVP_NarrowPhaseCacheSlot,
// ivp_real_object.h), handed out round robin.
struct IVP_NarrowPhaseCacheSlot;
class IVP_Cache_Object_Manager
{
public:
    int32_t number_of_cache_objects;          // constructor argument (IVP_Environment_Create_Parms::NumberOfCacheObjects); a power of two
    int32_t next_free_index;                  // round-robin cursor
    IVP_NarrowPhaseCacheSlot* cache_objects;  // calloc(number_of_cache_objects, sizeof(IVP_NarrowPhaseCacheSlot))

    explicit IVP_Cache_Object_Manager(int32_t NumberOfCacheObjects);
    ~IVP_Cache_Object_Manager();
    IVP_NarrowPhaseCacheSlot* get_cache_object(IVP_Real_Object* Object);
};

// IVP_Environment::interval_gate, set_time'd once per
// IVP_Environment::simulate_dtime. Port-local name. Raises bWithinInterval while
// less than Threshold has passed since the last time let through (kept in a
// file-static). Nothing reads the flag, Field_0x00 or the two vectors.
class IVP_Env_Interval_Gate
{
public:
    int32_t Field_0x00;           // 1 (ctor). No reader found.
    IVP_U_Vector<void> VectorA;   // emptied by the ctor, cleared by the dtor; never filled, element type unknown.
    IVP_U_Vector<void> VectorB;   // same.
    float LastTime;               // set_time's argument. Not written by the ctor.
    int32_t bWithinInterval;      // 1 (ctor), set by set_time
    float Threshold;              // 1.0f (ctor)

    IVP_Env_Interval_Gate();
    ~IVP_Env_Interval_Gate(); // clears the two member vectors
    void set_time(float Time);
};

#include "ivp_core.h"
#include "ivp_controller.h" // IVP_Controller_Independent (IVP_Standard_Gravity_Controller's base)
#include "ivp_listener.h"   // IVP_PerformanceCounter (IVP_PerformanceCounter_Simple's base), IVP_Collision_Filter

// The generic fixed-slot priority pool, defined in ivp_real_object.h.
class IVP_Priority_Pool;

#pragma pack(push, 4)

// Every payload of IVP_Sim_Unit_Manager's event pool is an IVP_Time_Event
// (ivp_time_event.h): the pool slot lives in its EventQueueHandle and the
// event loops call its simulate_time_event.
class IVP_Sim_Unit_Manager;

// IVP_Time_Event_PSI: the event at IVP_Sim_Unit_Manager::PsiEvent, queued with
// key 0 by IVP_SimUnitManager_Construct. Its simulate_time_event is the PSI
// advance.
class IVP_Time_Event_PSI : public IVP_Time_Event
{
public:
    void simulate_time_event(IVP_Environment* Environment) override;
};

// IVP_Event_Manager: the strategy object at IVP_Sim_Unit_Manager::EventManager.
// It has no virtual destructor; IVP_Sim_Unit_Manager::DestroyContents frees it
// with a plain delete.
class IVP_Event_Manager
{
public:
    // Library name: mode. Both event loops stop after an event when it is 1;
    // nothing writes it after the ctor.
    int32_t Mode;

    IVP_Event_Manager() : Mode(0) {}

    // Run every queued event due up to (UntilHi, UntilLo),
    // then set the environment's time to it.
    virtual void simulate_time_events(IVP_Sim_Unit_Manager* TimeManager, IVP_Environment* Environment,
                                      float UntilHi, float UntilLo);

    // Run events until the PSI event comes up for the second
    // time, re-arming the PSI step to DeltaTime on the first.
    virtual void simulate_variable_time_step(IVP_Sim_Unit_Manager* TimeManager, IVP_Environment* Environment,
                                             IVP_Time_Event_PSI* PsiEvent, float DeltaTime);
};

// ============================================================================
// IVP_Sim_Unit_Manager: IVP_Environment::sim_unit_manager, the environment's
// time-ordered event queue. Pool keys are seconds from the split-precision
// time base TimeBaseHi/TimeBaseLo; the PSI advance
// (IVP_Time_Event_PSI::simulate_time_event) subtracts the elapsed time from
// every key and moves the base to the environment's previous-PSI stamp, hence
// the enqueue key formula below.
// ============================================================================
class IVP_Sim_Unit_Manager
{
public:
    uint32_t Field_0x00;            // +0x00: zeroed by IVP_SimUnitManager_Construct; no reader
    IVP_Event_Manager* EventManager; // +0x04
    IVP_Priority_Pool* EventPool;   // +0x08: built as IVP_Priority_Pool(0x10)
    IVP_Time_Event_PSI* PsiEvent;   // +0x0C
    // +0x10: key of the event being dispatched (both loops store the pool's
    // minimum key before removing it); the PSI advance resets it to 0. No
    // reader found.
    float LastEventRelTime;               // +0x10
    float TimeBaseHi;               // +0x14
    float TimeBaseLo;               // +0x18

    // ((EventHi - TimeBaseHi) + EventLo) - TimeBaseLo, in this association
    // order, as ScheduleListener and IVP_Ledge_Mindist::RescheduleCollisionEvent's inlined copy
    // compute it. Stays on the x87 stack until one float store, hence double.
    float MakeEventKey(float EventHi, float EventLo) const
    {
        return (float)((((double)EventHi - TimeBaseHi) + EventLo) - TimeBaseLo);
    }

    // The enqueue that IVP_Ledge_Mindist::RescheduleCollisionEvent inlines. Returns
    // the pool slot; the caller stores it in the payload's EventQueueHandle.
    uint16_t EnqueueEvent(void* Payload, float EventHi, float EventLo);

    // Retail takes the payload and reads the handle from it; the
    // port takes the handle, which both call sites already hold.
    void CancelEvent(int32_t Handle);

    // EnqueueEvent plus the write-back into the listener's handle.
    void ScheduleListener(IVP_Time_Event* Listener, float EventHi, float EventLo);

    // Forwards to IVP_Environment::set_current_time; `this` is not read.
    void env_set_current_time(IVP_Environment* Environment, float TimeHi, float TimeLo);

    // Clamp DeltaTime into [0.005, 0.1] and hand it to
    // EventManager->simulate_variable_time_step together with PsiEvent, under
    // 64-bit x87 precision.
    void simulate_variable_time_step(IVP_Environment* Environment, float DeltaTime);

    // Remove the minimum-key entry and return its payload; null
    // on an empty pool.
    void* PopMinEventPayload();

    // The manager's destructor body, called by ~IVP_Environment.
    // Does not free the manager itself.
    void DestroyContents();
};
static_assert(sizeof(IVP_Sim_Unit_Manager) == 0x1c, "IVP_Sim_Unit_Manager is 0x1c bytes (its constructor zeroes 7 dwords)");
static_assert(offsetof(IVP_Sim_Unit_Manager, EventManager) == 0x04, "IVP_Sim_Unit_Manager+0x04");
static_assert(offsetof(IVP_Sim_Unit_Manager, EventPool) == 0x08, "IVP_Sim_Unit_Manager+0x08");
static_assert(offsetof(IVP_Sim_Unit_Manager, PsiEvent) == 0x0c, "IVP_Sim_Unit_Manager+0x0c");
static_assert(offsetof(IVP_Sim_Unit_Manager, LastEventRelTime) == 0x10, "IVP_Sim_Unit_Manager+0x10");
static_assert(offsetof(IVP_Sim_Unit_Manager, TimeBaseHi) == 0x14, "IVP_Sim_Unit_Manager+0x14");
static_assert(offsetof(IVP_Sim_Unit_Manager, TimeBaseLo) == 0x18, "IVP_Sim_Unit_Manager+0x18");

// IVP_Environment::mindist_manager, declared in ivp_ov_element.h.
class IVP_Mindist_Manager;

// ============================================================================
// IVP_Standard_Gravity_Controller: IVP_Environment::standard_gravity_controller
// (library name). Built by the environment constructor; adds gravity to the
// speed of every core it controls. Every IVP_Core registers with it.
// ============================================================================
class IVP_Standard_Gravity_Controller : public IVP_Controller_Independent
{
public:
    // grav_vec stays as allocated until set_grav_vector.
    IVP_Standard_Gravity_Controller() {}

    // grav_vec.hesse is not touched.
    void set_grav_vector(const IVP_U_Point* Gravity);

    void do_simulation_controller(IVP_Event_Sim* EventSim, IVP_U_Vector<IVP_Core>* CoreList) override;

    IVP_CONTROLLER_PRIORITY get_controller_priority() override;

    IVP_U_Point grav_vec; // x, y, z; hesse never written
};

// ============================================================================
// IVP_Range_Manager: IVP_Environment::range_manager (library name), the
// look-ahead ranges of the collision detection. Built by the environment
// constructor when the create parms carry none. It has no virtual destructor;
// environment_will_be_deleted frees it with a plain delete.
// The ten floats are the RMGR_LOOK_AHEAD_* tuning PhySys writes after creating
// the environment: the _INTRA five, then the _WORLD five, each in the order
// TIME, MAX_RADIUS, MIN_DISTANCE, MAX_DISTANCE, MIN_SECONDS.
// ============================================================================
class IVP_Range_Manager
{
public:
    IVP_Range_Manager(IVP_Environment* Environment, int32_t bInDeleteOnEnvDelete);

    virtual void get_coll_range_intra_objects(const IVP_Real_Object* Object0, const IVP_Real_Object* Object1,
                                              float* Range0, float* Range1);

    // Returns the x87 value unrounded (double here).
    virtual double get_coll_range_in_world(const IVP_Real_Object* Object);

    // Deletes the manager when bDeleteOnEnvDelete is set.
    virtual void environment_will_be_deleted(IVP_Environment* Environment);

    int32_t          bDeleteOnEnvDelete;              // ctor's second argument
    IVP_Environment* environment;                     // ctor's first argument
    float            look_ahead_time_intra;           // default 0.5f
    float            look_ahead_max_radius_intra;     // default 0.9f
    float            look_ahead_min_distance_intra;   // default 0.8f
    float            look_ahead_max_distance_intra;   // default 10.0f
    float            look_ahead_min_seconds_intra;    // default 0.1f
    float            look_ahead_time_world;           // default 1.0f
    float            look_ahead_max_radius_world;     // default 5.0f
    float            look_ahead_min_distance_world;   // default 0.5f
    float            look_ahead_max_distance_world;   // default 15.0f
    float            look_ahead_min_seconds_world;    // default 0.1f
};

// ============================================================================
// IVP_PerformanceCounter_Simple: the default IVP_Environment::performance_counter
// (library name). Built by the environment constructor when the create parms
// carry none. Sums the time between pcount calls per element and prints the
// per-PSI averages on reset.
// ============================================================================
class IVP_PerformanceCounter_Simple : public IVP_PerformanceCounter
{
public:
    // Zeroes every member.
    IVP_PerformanceCounter_Simple();

    void start_pcount() override;
    void pcount(int32_t Element) override;
    void stop_pcount() override {}
    void environment_is_going_to_be_deleted(IVP_Environment* Env) override;
    void reset_and_print_performance_counters(float TimeHi, float TimeLo) override;
    ~IVP_PerformanceCounter_Simple() override {}

    struct FCounter
    {
        int32_t Microseconds; // +0x00: accumulated by pcount
        int32_t Field_0x04;   // +0x04: only ever zeroed; no reader found.
    };

    int32_t  Field_0x04;       // +0x04: only ever zeroed; no reader found.
    uint32_t LastCounterLow;   // +0x08: QueryPerformanceCounter low dword of the previous pcount
    int32_t  LastCounterHigh;  // +0x0c: its high dword (written, never read back)
    int32_t  CurrentElement;   // +0x10: element the next pcount charges the elapsed time to
    int32_t  CountPSIs;        // +0x14: pcount(1) calls since the last reset
    FCounter Counters[17];     // +0x18..+0x9f
    IVP_Time TimeOfLastReset;  // +0xa0: reset_and_print_performance_counters's argument
};
static_assert(sizeof(IVP_PerformanceCounter_Simple) == 0xa8, "IVP_PerformanceCounter_Simple is retail's 0xa8-byte allocation");

// A node of IVP_Environment::buffer_node_list. Only the members the teardown
// reads are known. No code allocates or links a node, so its size is unknown.
struct IVP_Env_Buffer_Node
{
    IVP_Env_Buffer_Node* Next;
    uint8_t              Unread04[0x24];
    void*                OwnedBuffer; // malloc'd; freed with free

    ~IVP_Env_Buffer_Node();
};

// IVP_Environment: the root object of one physics world. Owns the managers,
// the simulation time and the listener lists.
class IVP_Environment
{
public:
    IVP_Standard_Gravity_Controller* standard_gravity_controller; // +0x00
    // +0x04: built by IVP_SimUnitManager_Construct.
    IVP_Sim_Unit_Manager* sim_unit_manager;      // +0x04
    IVP_Sim_Units_Manager* sim_units_manager;     // +0x08
    // +0x0C: not the IVP SDK's controller manager, which is controller_manager.
    IVP_Cluster_Manager*  cluster_manager;       // +0x0C
    IVP_Mindist_Manager*  mindist_manager;       // +0x10
    // +0x14: the object-volume tree (ivp_ov_element.h).
    IVP_OV_Tree_Manager*  ov_tree_manager;       // +0x14
    // +0x18: IVP's collision filter (stock IVP_Collision_Filter_Coll_Group_Ident).
    // Its check_objects_for_collision_detection returns 1 when either object's
    // 8-byte coll_group_ident is empty, else strncmp(a, b, 8) != 0, so objects
    // sharing a non-empty group never collide. environment_will_be_deleted
    // deletes it when it is owned. The game installs its own filter of the same
    // class, hence adopt-or-construct: adopted from Parms->CollisionFilter if
    // non-null. Last gate of IVP_Mindist_Manager::RecheckOvElement.
    IVP_Collision_Filter* collision_filter;     // +0x18
    // +0x1C: adopted from Parms->RangeManager, else new IVP_Range_Manager(this, 1).
    IVP_Range_Manager*    range_manager;         // +0x1C
    // +0x20/+0x24: see ivp_anomaly_manager.h. Callers index these directly
    // from Core->Environment. Each is adopted from Parms if non-null, else
    // built owned (constructor argument 1).
    IVP_Anomaly_Manager*  anomaly_manager;       // +0x20
    IVP_Anomaly_Limits*   anomaly_limits;        // +0x24
    // +0x28: adopted from Parms->PerformanceCounter, else new
    // IVP_PerformanceCounter_Simple.
    IVP_PerformanceCounter* performance_counter; // +0x28
    // +0x2C: the caller-supplied IVP_Universe_Manager (ivp_cluster_manager.h),
    // a plain copy of Parms->UniverseManager, never constructed or owned here.
    // Users: simulate_psi (check_for_unused_objects),
    // IVP_Cluster_Manager::remove_object, the OV element re-file.
    IVP_Universe_Manager* universe_manager;      // +0x2C
    // +0x30: an IVP_Ball built by create_ball.
    IVP_Real_Object*      static_object;         // +0x30
    // +0x34..+0x87: statistics, zero-filled by IVP_Environment_Init_Block34.
    // The *_count dwords are only ever incremented (nothing reads them); each
    // is named after its one increment site.
    IVP_Environment*      statistics_owner;      // +0x34: back-pointer to this environment, set by the ctor
    char                  manager_context_38[0x14]; // +0x38..+0x4B
    int32_t               impact_solver_count;   // +0x4C: ++ per IVP_Impact_Solver::DoImpactSystem
    int32_t               impact_loop_count;     // +0x50: += the impacts one impact system ran (Count + 1)
    char                  manager_context_54[0x08]; // +0x54..+0x5B
    int32_t               impact_deferred_commit_count; // +0x5C: ++ on FinalizeImpact's deferred-commit path
    int32_t               impact_priority_calc_count;   // +0x60: ++ per contact whose priority test_loop_all_pairs recomputes
    int32_t               impact_flagged_core_count;    // +0x64: ++ when DoImpactSystem leaves a core with MovementState bits 8-15 set
    // +0x68: += the energy each contact-axis impulse consumes
    // (IVP_ListManager_CorePairEntry::TickBudget, ivp_listmanager_topology.cpp); no reader.
    float                 contact_axis_energy_sum; // +0x68
    // +0x6c/+0x70/+0x74: the library's mindist statistics. The IVP_Mindist
    // ctor increments sum_of_mindists and mindists_generated; its dtor
    // decrements sum_of_mindists and increments mindists_deleted.
    int32_t               sum_of_mindists;       // +0x6C: live mindists
    int32_t               mindists_generated;    // +0x70
    int32_t               mindists_deleted;      // +0x74
    int32_t               range_intra_exceeded;  // +0x78: ++ in two callers before get_coll_range_intra_objects
    int32_t               ov_element_recheck_count; // +0x7C: ++ per IVP_Mindist_Manager::RecheckOvElement, after the element leaves the OV tree
    int32_t               long_term_solver_count;   // +0x80: ++ per IVP_Impact_Solver_Long_Term IVP_AllocatePairRecordOwner allocates
    char                  manager_context_84[0x04]; // +0x84..+0x87
    // +0x88: the library's freeze manager (one float, set by
    // IVP_Freeze_Manager_Construct). IVP_Core::classify_motion_state compares
    // the time since a core last moved against it.
    float                 freeze_check_dtime;    // +0x88 (0.3f)
    IVP_Env_Interval_Gate* interval_gate;        // +0x8C
    // +0x90: the IVP SDK's IVP_Controller_Manager (holds only the
    // environment); PhySys passes it to the controller-manager functions.
    IVP_Controller_Manager* controller_manager;  // +0x90
    // +0x94: built with Parms->NumberOfCacheObjects.
    IVP_Cache_Object_Manager* cache_object_manager;
    // +0x98 (ivp_active_value.h). Adopted from Parms->ActiveValueManager if
    // non-null.
    IVP_U_Active_Value_Manager* l_active_value_manager;
    // +0x9C (ivp_material.h). Adopted from Parms->MaterialManager if non-null.
    IVP_Material_Manager* l_material_manager;
    // +0xA0/+0xA4: two IVP_U_Memory arenas over the halves of the caller's
    // Parms->MemoryBlock (see ivp_u_memory.h). short_term_mem is the per-PSI
    // scratch of the friction solver and IVP_MergeRedundantContacts;
    // sim_unit_mem holds the cores' sync records and the sim-unit / mindist
    // transactions (State++ ... reset_chunks).
    IVP_U_Memory*         short_term_mem;        // +0xA0: first half
    IVP_U_Memory*         sim_unit_mem;          // +0xA4: second half
    float                 field_a8;              // +0xA8: zeroed by the ctor's block clear, no other access found
    // +0xAC: delta_PSI_time, default 1/66 s; set together with inv_delta_time
    // by set_delta_PSI_time.
    float                 delta_time;            // +0xAC
    float                 inv_delta_time;        // +0xB0. 1.0f / delta_time.
    // +0xB4..+0xBC: the gravity vector; default {0, 9.83f, 0} (9.83f, not the
    // usual 9.81f).
    float                 gravity_x;             // +0xB4 (0)
    float                 gravity_y;             // +0xB8 (9.83f)
    float                 gravity_z;             // +0xBC (0)
    float                 field_c0;              // +0xC0: 4th float of the gravity point; never written or read
    float                 gravity_length;        // +0xC4: |gravity|, set by set_gravity
    IVP_U_Vector<IVP_Listener_Collision> collision_listeners; // +0xC8
    IVP_U_Vector<IVP_Listener_PSI> psi_listeners;             // +0xD0
    IVP_U_Vector<IVP_Core> event_queue;                       // +0xD8 cores queued for revival
    IVP_U_Vector<void>    vector_e0;                          // +0xE0 constructed and cleared only
    // +0xE8: strdup of the licence name, or null; PhySys passes "digitalanvil".
    // Ipion's customer name.
    char*                 license_name;          // +0xE8
    // +0xEC: plain copy of the constructor's LicenseKey (PhySys passes
    // 0x11c2de34). Ipion's customer code.
    void*                 license_key;           // +0xEC
    // +0xF0: the literal 10 from the constructor, not derived from the
    // memory-block size. Nothing reads it; its meaning is not known.
    int32_t               field_f0;              // +0xF0
    // +0xF4: always the IVP_Environment_Manager singleton. The ctor appends
    // `this` to its Environments vector and the destructor removes it.
    IVP_Environment_Manager* environment_manager; // +0xF4
    // +0xF8..+0x107: two split-precision float timestamps. Consumers
    // difference them as `(hi2 - hi1) + (lo2 - lo1)`, for the simulation
    // horizon and for elapsed time. The ctor seeds the second as
    // split(delta_time): the time of the next PSI.
    IVP_Time              current_time;          // +0xF8 (8 bytes: +0xF8 / +0xFC)
    float                 next_psi_time_base;    // +0x100: high half of the second split-precision stamp
    float                 next_psi_time_offset;  // +0x104: low half
    // +0x108/+0x10C: the time of the running PSI. The PSI event copies
    // current_time here and derives next_psi_time from it; the calc-next-PSI
    // solver stamps it into IVP_Core::TimeOfLastPsi.
    IVP_Time              time_of_last_psi;      // +0x108 (8 bytes: +0x108 / +0x10C)
    int32_t               sim_step_count;        // +0x110
    // +0x114: incremented once per do_impact; copied into
    // IVP_Core::MindistEventStamp, which recheck_mindists_of_other_cores
    // compares between the two cores.
    int32_t               mindist_event_stamp;   // +0x114
    // +0x118: countdown, in sim-unit PSI steps, to the next movement check.
    // The ctor seeds 10; every unit step decrements it and on 0 reseeds
    // 15 - ftol(rand * -5.0f) and runs the motion/sleep check
    // IVP_Simulation_Unit::update_motion_and_maybe_sleep.
    int16_t               next_movement_check;   // +0x118
    int16_t               field_11a;             // +0x11A: never accessed (zero from the ctor's block clear)
    int32_t               sim_substate;          // +0x11C
    // +0x120: pow(0.9f, delta_time), set by the ctor; each tick scales every
    // core pair's IntegratedAntiEnergy by it.
    float                 integrated_energy_damp; // +0x120
    IVP_U_Vector<IVP_Listener_Object> object_listeners;       // +0x124
    // +0x12C: IVP_Collision_Delegator_Root* elements; the ctor appends
    // Parms->CollisionDelegatorRoot or a new IVP_Collision_Delegator_Root_Mindist.
    IVP_U_Vector<IVP_Collision_Delegator_Root> collision_delegator_roots; // +0x12C
    float                 field_134;             // +0x134: zeroed by the ctor's block clear; never read
    float                 field_138;             // +0x138: zeroed by the ctor's block clear; never read
    // +0x13C: singly-linked list freed by the destructor (free_buffer_node_list).
    // Nothing links a node in, so it is empty in practice.
    IVP_Env_Buffer_Node*  buffer_node_list;      // +0x13C
    float                 field_140;             // +0x140: zeroed by the ctor's block clear; never accessed
    int32_t               state_magic;           // +0x144: STATE_MAGIC_CONSTRUCTED once constructed

    // state_magic: set by the constructor; destroy() runs the full teardown
    // only when it holds this value.
    enum : int32_t
    {
        STATE_MAGIC_CONSTRUCTED = 123456,
    };

    // Drains the whole wake/event queue (ivp_environment.cpp).
    void process_wake_queue();

    // Single-entry removal from the wake queue; used by IVP_Core::~IVP_Core.
    void dequeue_core(IVP_Core* core);

    // event_pre_collision to every collision_listeners entry whose
    // enabled_callbacks has IVP_LISTENER_COLLISION_CALLBACK_PRE_COLLISION set.
    void fire_event_pre_collision(IVP_Event_Collision* arg);

    // object_listeners' event_object_revived, backward, no gate; the argument
    // is forwarded untouched.
    void fire_event_object_revived(IVP_Environment_Object_Notify_Event* event_data);

    // collision_delegator_roots' object_is_removed_from_collision_detection,
    // backward. The destructor's own collision_delegator_roots loop calls
    // environment_is_going_to_be_deleted_event instead.
    void notify_object_removed_from_collision_detection(IVP_Real_Object* arg);

    // Frees each node's buffer inline, deletes the node, then nulls
    // the head. Called from the destructor.
    void free_buffer_node_list();

    // object_listeners' event_object_deleted / event_object_frozen, backward,
    // no gate.
    void fire_event_object_deleted(IVP_Environment_Object_Notify_Event* arg);
    void fire_event_object_frozen(IVP_Environment_Object_Notify_Event* arg);

    // object_listeners' event_object_created, no null test.
    // Called by the IVP_Polygon and IVP_Ball constructors.
    void fire_event_object_created(IVP_Environment_Object_Notify_Event* arg);

    // collision_listeners' event_friction_created / event_friction_deleted,
    // gated on IVP_LISTENER_COLLISION_CALLBACK_FRICTION.
    void notify_friction_created(void* arg);
    void notify_friction_deleted(void* arg);

    // ++sim_step_count; current_time = {TimeHi, TimeLo}.
    void set_current_time(float TimeHi, float TimeLo);

    // cluster_manager's root cluster. Every IVP object is created into it.
    IVP_Cluster* get_root_cluster();

    // One PSI step. The IVP_Time argument is never read.
    void simulate_psi(IVP_Time /*current_sim_time*/);

    // event_PSI to every psi_listeners entry, last to first.
    void fire_event_PSI();

    // The IVP SDK's add_revive_core. Appends `core` to event_queue
    // unless (core->Flags & 0x30) == 0x10, then sets Flags = (Flags & ~0x20) | 0x10.
    // Drained by IVP_Environment::process_wake_queue. Callers:
    // IVP_Real_Object::EnsureInSimulation and
    // IVP_Controller_Manager_Ensure_Core_To_Be_In_Simulation below.
    void add_revive_core(IVP_Core* core);

    // ~IVP_Environment().
    void destroy();

    // Append onto object_listeners.
    void add_listener_object(IVP_Listener_Object* listener);

    // Append onto collision_listeners.
    void add_listener_collision(IVP_Listener_Collision* listener);

    // Callers: the env ctor and PhySys.
    void set_delta_PSI_time(float dt);

    // Feeds the target time to the interval gate, then runs the variable time
    // step. PhySys calls it from its Update.
    void simulate_dtime(float DeltaTime);

    // Stores the vector and its length (gravity_length), then
    // standard_gravity_controller->set_grav_vector. Callers: the env ctor and
    // PhySys.
    void set_gravity(const IVP_U_Point* Gravity);

    // A new IVP_Polygon in the root cluster. Called by PhySys.
    IVP_Polygon* create_polygon(IVP_SurfaceManager* SurfaceManager,
                                const IVP_RealObjectConstructionTemplate* Template,
                                const IVP_U_Quat* Rotation, const IVP_U_Point* Position);

    // A new IVP_Ball in the root cluster. BallRadius is the library's
    // IVP_Template_Ball*, of which only the radius (its first member) is read.
    // Callers: PhySys and the env ctor's static_object.
    IVP_Ball* create_ball(const float* BallRadius,
                          const IVP_RealObjectConstructionTemplate* Template,
                          const IVP_U_Quat* Rotation, const IVP_U_Point* Position);

    // IVP_Environment's constructor.
    //
    // `Registry` is always the process-wide IVP_Environment_Manager (see
    // environment_manager above). `LicenseName` is strdup'd into license_name;
    // `LicenseKey` is copied into license_key.
    IVP_Environment* construct(IVP_Environment_Manager* Registry,
                               const IVP_Environment_Create_Parms* Parms, const char* LicenseName,
                               void* LicenseKey);
};

#pragma pack(pop)

static_assert(sizeof(IVP_Environment) == 0x148, "IVP_Environment size mismatch");
static_assert(offsetof(IVP_Environment, ov_tree_manager) == 0x14, "IVP_Environment+0x14");
static_assert(offsetof(IVP_Environment, anomaly_manager) == 0x20, "IVP_Environment+0x20");
static_assert(offsetof(IVP_Environment, anomaly_limits) == 0x24, "IVP_Environment+0x24");
static_assert(offsetof(IVP_Environment, statistics_owner) == 0x34, "IVP_Environment+0x34");
static_assert(offsetof(IVP_Environment, contact_axis_energy_sum) == 0x68, "IVP_Environment+0x68");
static_assert(offsetof(IVP_Environment, impact_solver_count) == 0x4C, "IVP_Environment+0x4C");
static_assert(offsetof(IVP_Environment, impact_deferred_commit_count) == 0x5C, "IVP_Environment+0x5C");
static_assert(offsetof(IVP_Environment, impact_flagged_core_count) == 0x64, "IVP_Environment+0x64");
static_assert(offsetof(IVP_Environment, ov_element_recheck_count) == 0x7C, "IVP_Environment+0x7C");
static_assert(offsetof(IVP_Environment, long_term_solver_count) == 0x80, "IVP_Environment+0x80");
static_assert(offsetof(IVP_Environment, freeze_check_dtime) == 0x88, "IVP_Environment+0x88");
static_assert(offsetof(IVP_Environment, inv_delta_time) == 0xB0, "IVP_Environment+0xB0");

// The IVP SDK's IVP_Controller_Manager::ensure_core_to_be_in_simulation,
// without the controller manager, which the body never reads. Callers: the
// golem setters (FLControllerGolem.cpp) and CRemotePhysicsSimulation
// (RemotePhysics.cpp).
void IVP_Controller_Manager_Ensure_Core_To_Be_In_Simulation(IVP_Core* core);

// {Environment*, IVP_Real_Object*} record that IVP_Core::revive_pass builds on
// its stack for the object-listener notifications.
struct IVP_Environment_Object_Notify_Event
{
    IVP_Environment* Env;
    IVP_Real_Object* Object;
};

struct IVP_Event_Collision; // ivp_listener.h


// ============================================================================
// IVP_Environment construction
// ============================================================================

// ----------------------------------------------------------------------------
// IVP_Environment_Create_Parms: port-local name for the read-only descriptor
// the constructor takes. A non-null sub-manager is adopted as-is (not owned);
// a null one makes the environment construct its own.
// ----------------------------------------------------------------------------
struct IVP_Environment_Create_Parms
{
    int32_t  NumberOfCacheObjects; // -> IVP_Cache_Object_Manager ctor argument.
    char*    MemoryBlock;        // -> split in half across the two IVP_U_Memory arenas.
    int32_t  MemoryBlockSize;    // -> an arithmetic shift right by 1 gives each arena's half.
    IVP_Material_Manager* MaterialManager; // -> l_material_manager, else new IVP_Material_Manager(1).
    IVP_Collision_Filter* CollisionFilter; // -> collision_filter, else new IVP_Collision_Filter_Coll_Group_Ident(1).
    IVP_Universe_Manager* UniverseManager; // -> universe_manager verbatim, never constructed here.
    IVP_PerformanceCounter* PerformanceCounter; // -> performance_counter, else new IVP_PerformanceCounter_Simple.
    IVP_Anomaly_Manager* AnomalyManager; // -> anomaly_manager, else new IVP_Anomaly_Manager(1).
    IVP_Anomaly_Limits* AnomalyLimits; // -> anomaly_limits, else new IVP_Anomaly_Limits(1).
    IVP_Collision_Delegator_Root* CollisionDelegatorRoot; // -> appended to collision_delegator_roots, else new IVP_Collision_Delegator_Root_Mindist.
    IVP_U_Active_Value_Manager* ActiveValueManager; // -> l_active_value_manager, else new IVP_U_Active_Value_Manager(1).
    IVP_Range_Manager* RangeManager; // -> range_manager, else new IVP_Range_Manager(env, 1).

    // PhySys's world init builds one on its stack.
    IVP_Environment_Create_Parms()
    {
        std::memset(this, 0, sizeof(*this));
        NumberOfCacheObjects = 0x100;
    }
};

// Zero-fills the statistics block of IVP_Environment (statistics_owner up to
// freeze_check_dtime). Runs as a member ctor before the constructor body wipes
// the same bytes.
void* IVP_Environment_Init_Block34(void* block34);

// The freeze manager's init, freeze_check_dtime = 0.3f.
void IVP_Freeze_Manager_Init(float* FreezeManager);

// The freeze_check_dtime sub-object ctor; returns `this`.
float* IVP_Freeze_Manager_Construct(float* FreezeManager);

// The constructor's default: 1.0f/66.0f, IVP's stock PSI rate.
extern const float IVP_ENVIRONMENT_DEFAULT_DELTA_PSI_TIME;

// Once-only global table init called by the constructor right after
// IVP_Mindist_Minimize_Solver::init_mms_function_table. The table and its
// handlers live in ivp_ledge_sweep_solver.cpp.
void IVP_InitSimUnitDispatchTable(void);

// Constructor of IVP_Environment::sim_unit_manager.
IVP_Sim_Unit_Manager* IVP_SimUnitManager_Construct(IVP_Sim_Unit_Manager* self);

// ============================================================================
// IVP_Environment_Manager: the process-wide singleton. A C++ global with these
// members reproduces the original's static construction and the atexit
// destruction of Environments.
// Environments is the environment registry (appended by the env ctor, removed
// by the destructor).
// ============================================================================
class IVP_Environment_Manager
{
public:
    int32_t Field_0x00;                        // zeroed by the ctor; no reader found.
    IVP_U_Vector<IVP_Environment> Environments;
    int32_t InlineSentinel_0x0c;               // never written; only its address is compared by the Environments destructor.

    IVP_Environment_Manager() : Field_0x00(0), InlineSentinel_0x0c(0) {}

    static IVP_Environment_Manager* get_environment_manager();

    // operator new + IVP_Environment::construct. The license name and key
    // become the environment's license_name and license_key. PhySys's world
    // init passes "digitalanvil" and 0x11c2de34.
    IVP_Environment* create_environment(IVP_Environment_Create_Parms* Parms,
                                        const char* LicenseName, uint32_t LicenseKey);
};
