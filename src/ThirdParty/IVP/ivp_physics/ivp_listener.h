// Declarations of the IVP listener, collision-filter and performance-counter interfaces: object,
// collision, hull and PSI listeners, IVP_Collision_Filter and IVP_PerformanceCounter.
//
// The class names are those of the game classes' bases in the original; details are in the
// block below.
//
// Retail: Common.dll (Ipion physics), IVP_Listener_Object, IVP_Listener_Collision,
// IVP_Collision_Filter.

#pragma once

// ============================================================================
// IVP listener / collision-filter / performance-counter interfaces (IVP SDK).
// The names are those of the game classes' bases in the original:
//   CPhysicalSystem derives from IVP_Listener_Object, IVP_Listener_Collision
//     and IVP_Collision_Filter_Coll_Group_Ident (an IVP_Collision_Filter);
//   PhySys::CPhyPerfCounter derives from IVP_PerformanceCounter.
// ============================================================================

#include <cstdint>

class IVP_Environment;
class IVP_Real_Object;
class IVP_Compact_Edge;

// The event record IVP passes to IVP_Listener_Object slots: {environment,
// real object}. Declared in ivp_environment.h.
struct IVP_Environment_Object_Notify_Event;

// What an IVP_Event_Collision points at (the IVP_Impact_Solver_Long_Term).
// Only the members CPhysicalSystem::event_pre_collision reads are
// named; the object is larger.
struct IVP_Contact_Situation
{
    float surf_normal[4];                     // x, y, z read
    float speed[4];                           // x, y, z read
    float contact_point_ws[4];                // x, y, z read
    IVP_Real_Object* objects[2];
    const IVP_Compact_Edge* compact_edges[2];
};

// Built on the stack by IVP_Mindist_Do_Impact before it fires the collision
// listeners.
struct IVP_Event_Collision
{
    float d_time_since_last_collision;
    IVP_Environment* environment;
    IVP_Contact_Situation* contact_situation;
};

// Receives object lifecycle events; IVP fires them through env->object_listeners.
class IVP_Listener_Object
{
public:
    virtual void event_object_deleted(IVP_Environment_Object_Notify_Event* Event) = 0;
    virtual void event_object_created(IVP_Environment_Object_Notify_Event* Event) = 0;
    virtual void event_object_revived(IVP_Environment_Object_Notify_Event* Event) = 0;
    virtual void event_object_frozen(IVP_Environment_Object_Notify_Event* Event) = 0;
    virtual ~IVP_Listener_Object() {}
};

// IVP_Listener_Collision::enabled_callbacks bits: 1 gates event_pre_collision, 2
// event_collision_object_deleted, 4 event_friction_created and event_friction_deleted.
enum : int32_t
{
    IVP_LISTENER_COLLISION_CALLBACK_PRE_COLLISION = 0x01,
    IVP_LISTENER_COLLISION_CALLBACK_OBJECT_DELETED = 0x02,
    IVP_LISTENER_COLLISION_CALLBACK_FRICTION = 0x04,
};

// Receives collision events; every handler does nothing by default. IVP keeps
// these in env->collision_listeners.
class IVP_Listener_Collision
{
public:
    explicit IVP_Listener_Collision(int32_t InEnabledCallbacks)
        : enabled_callbacks(InEnabledCallbacks)
    {
    }

    virtual void event_pre_collision(IVP_Event_Collision* /*Event*/) {}
    // Fired by IVP_Cluster_Manager (enabled_callbacks & 2)
    // from ~IVP_Real_Object with the object being deleted.
    virtual void event_collision_object_deleted(IVP_Real_Object* /*Object*/) {}
    virtual void event_friction_created(void* /*Arg*/) {}                 // enabled_callbacks & 4
    virtual void event_friction_deleted(void* /*Arg*/) {}                 // enabled_callbacks & 4
    virtual ~IVP_Listener_Collision() {}

    int32_t enabled_callbacks;
};

// ============================================================================
// IVP_Listener_Hull: the payloads of an IVP_Hull_Manager's priority pool
// (library name). The hull manager calls hull_limit_exceeded_event when the
// hull value passes an entry's key (from IVP_Calc_Next_PSI_Solver),
// hull_manager_is_going_to_be_deleted_event when it is destroyed and
// hull_manager_is_reset when it rebases (arguments (-outer, -inner)).
// Implementations: IVP_OV_Element and the mindist synapses. No virtual
// destructor at this level. HullPoolSlot is the entry's pool slot index, the
// full dword the insert returned.
// ============================================================================
class IVP_Hull_Manager;
class IVP_Listener_Hull
{
public:
    virtual int32_t get_type() = 0;
    virtual void hull_limit_exceeded_event(IVP_Hull_Manager* HullManager, float HullIntrusionValue) = 0;
    virtual void hull_manager_is_going_to_be_deleted_event(IVP_Hull_Manager* HullManager) = 0;
    virtual void hull_manager_is_reset(float /*DeltaTime*/, float /*CenterDeltaTime*/) {}

    uint32_t HullPoolSlot;

protected:
    IVP_Listener_Hull() {}
    ~IVP_Listener_Hull() {}
};

// The record IVP_Environment's PSI broadcast passes: a stack local holding
// only the environment.
struct IVP_Event_PSI
{
    IVP_Environment* environment;
};

// Elements of IVP_Environment::psi_listeners, library name
// IVP_Listener_PSI. No implementation is known, so only the two called
// methods are declared.
class IVP_Listener_PSI
{
public:
    virtual void event_PSI(IVP_Event_PSI* Event) = 0; // the PSI broadcast
    // ~IVP_Environment calls it on every element, last to first.
    virtual void environment_will_be_deleted(IVP_Environment* Environment) = 0;
};

// Decides which pairs of objects IVP collision-tests.
class IVP_Collision_Filter
{
public:
    // Nonzero (IVP_BOOL) = the pair may be collision-tested.
    virtual int32_t check_objects_for_collision_detection(IVP_Real_Object* A, IVP_Real_Object* B) = 0;
    virtual void environment_will_be_deleted(IVP_Environment* Env) = 0;
    virtual ~IVP_Collision_Filter() {}
};

// The collision filter that compares the objects' group tags.
class IVP_Collision_Filter_Coll_Group_Ident : public IVP_Collision_Filter
{
public:
    explicit IVP_Collision_Filter_Coll_Group_Ident(int32_t bInDeleteOnEnvDelete);

    virtual int32_t check_objects_for_collision_detection(IVP_Real_Object* A, IVP_Real_Object* B) override;
    virtual void environment_will_be_deleted(IVP_Environment* Env) override;
    virtual ~IVP_Collision_Filter_Coll_Group_Ident() {}

    int32_t bDeleteOnEnvDelete;
};

// IVP's performance counter interface; PhySys::CPhyPerfCounter implements it.
class IVP_PerformanceCounter
{
public:
    virtual void start_pcount() = 0;
    virtual void pcount(int32_t Arg) = 0;
    virtual void stop_pcount() = 0;
    // CPhyPerfCounter's override deletes the counter.
    virtual void environment_is_going_to_be_deleted(IVP_Environment* Env) = 0;
    // IVP_PerformanceCounter_Simple reads the two arguments as one IVP_Time.
    virtual void reset_and_print_performance_counters(float Arg0, float Arg1) = 0;
    virtual ~IVP_PerformanceCounter() {}
};
