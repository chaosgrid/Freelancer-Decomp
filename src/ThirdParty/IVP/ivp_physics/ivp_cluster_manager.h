// Declarations of IVP_Cluster_Manager and the callback tables behind it: it adds and removes the
// environment's objects and fires the object, collision and friction events to the listeners.
//
// Also declares IVP_Universe_Manager, the abstract object the caller supplies to the environment.
//
// Retail: Common.dll (Ipion physics), IVP_Cluster_Manager, IVP_Universe_Manager.

#pragma once

#include <cstdint>

#include "../ivp_utility/ivp_u_vector.h"
#include "../ivp_utility/ivp_vhash.h"

class IVP_Environment;
class IVP_Object;
class IVP_Cluster;
class IVP_Real_Object;
class IVP_Listener_Object;
class IVP_Listener_Collision;
struct IVP_Environment_Object_Notify_Event;
struct IVP_Event_Collision; // ivp_listener.h

// ============================================================================
// IVP_Universe_Manager -- the caller-supplied object the environment keeps
// (passed in IVP_Environment_Create_Parms, never constructed or owned by IVP).
// Abstract; no implementation lives in Common.dll. Callers:
//   ensure_objects_in_environment  the IVP_OV_Element re-file
//   object_no_longer_needed        check_for_unused_objects
//   event_object_deleted           IVP_Cluster_Manager::remove_object
//   provide_universe_settings      check_for_unused_objects (the four-int settings block)
// Names are the IVP SDK's.
// ============================================================================
struct IVP_Universe_Manager_Settings
{
    int32_t num_objects_in_environment_threshold_0;
    int32_t check_objects_per_second_threshold_0;
    int32_t num_objects_in_environment_threshold_1;
    int32_t check_objects_per_second_threshold_1;
};

class IVP_Universe_Manager
{
public:
    virtual void ensure_objects_in_environment(IVP_Real_Object* Object, float* SphereCenter, float SphereRadius) = 0;
    virtual void object_no_longer_needed(IVP_Object* Object) = 0;
    virtual void event_object_deleted(IVP_Object* Object) = 0;
    virtual const IVP_Universe_Manager_Settings* provide_universe_settings() = 0;
};

// ============================================================================
// The per-object listener tables the cluster manager keeps in its two hashes:
// the object (the hash key) and a vector of listeners. The table's destructor
// clears the vector.
// ============================================================================
class IVP_Object_Callback_Table
{
public:
    IVP_Real_Object* real_object;
    IVP_U_Vector<IVP_Listener_Object> listeners;
};

class IVP_Collision_Callback_Table
{
public:
    IVP_Real_Object* real_object;
    IVP_U_Vector<IVP_Listener_Collision> listeners;
};

// The two hashes, built by the cluster manager's constructor with 0x10 slots.
// Compare: the two tables' keys are equal (one body serves both hashes).
// The destructors (identical bodies) destroy and free every stored table from
// index SizeMm down to 0, then run ~IVP_VHash.
// find_table / remove_table (one body serves both hashes) look up a probe table
// holding only the key, hashed by IVP_VHash_HashPointer.
class IVP_Object_Callback_Table_Hash : public IVP_VHash
{
public:
    explicit IVP_Object_Callback_Table_Hash(int Size) : IVP_VHash(Size) {}
    ~IVP_Object_Callback_Table_Hash() override;
    int Compare(void* Elem0, void* Elem1) override;

    IVP_Object_Callback_Table* find_table(IVP_Real_Object* Object);
    IVP_Object_Callback_Table* remove_table(IVP_Real_Object* Object);
};

class IVP_Collision_Callback_Table_Hash : public IVP_VHash
{
public:
    explicit IVP_Collision_Callback_Table_Hash(int Size) : IVP_VHash(Size) {}
    ~IVP_Collision_Callback_Table_Hash() override;
    int Compare(void* Elem0, void* Elem1) override;

    IVP_Collision_Callback_Table* find_table(IVP_Real_Object* Object);
    IVP_Collision_Callback_Table* remove_table(IVP_Real_Object* Object);
};

// ============================================================================
// IVP_Cluster_Manager -- owned by the environment, which creates it in its
// constructor and deletes it in its destructor. No virtual functions.
// Class / method names are the IVP SDK's.
// ============================================================================
class IVP_Cluster_Manager
{
public:
    explicit IVP_Cluster_Manager(IVP_Environment* Environment);

    ~IVP_Cluster_Manager();

    // number_of_real_objects++ (the object is not read).
    void add_object(IVP_Real_Object* Object);

    void remove_object(IVP_Real_Object* Object);

    // The object after `Object`
    // in a depth-first walk of the cluster tree, skipping clusters (object_type
    // 1); null when there are no real objects or the walk is exhausted. A null
    // `Object` starts at the root.
    IVP_Object* get_next_real_object_in_cluster_tree(IVP_Object* Object);

    // Called from simulate_psi only when the universe manager is set.
    void check_for_unused_objects(IVP_Universe_Manager* UniverseManager);

    // The obj_callback_hash fire loops:
    void fire_event_object_deleted(IVP_Environment_Object_Notify_Event* Event);
    void fire_event_object_frozen(IVP_Environment_Object_Notify_Event* Event);
    void fire_event_object_revived(IVP_Environment_Object_Notify_Event* Event);

    // The collision_callback_hash fire loops, gated on the listener's
    // enabled_callbacks:
    void fire_event_pre_collision(IVP_Real_Object* Object, IVP_Event_Collision* Event);  // Flag 1
    void fire_event_collision_object_deleted(IVP_Real_Object* Object);    // Flag 2
    void fire_event_friction_created(IVP_Real_Object* Object, void* Event); // Flag 4
    void fire_event_friction_deleted(IVP_Real_Object* Object, void* Event); // Flag 4

    // Reached through IVP_Environment::get_root_cluster.
    IVP_Cluster* get_root_cluster() { return root_cluster; }

    IVP_Cluster* root_cluster;
    IVP_Environment* environment;
    IVP_Object_Callback_Table_Hash* obj_callback_hash;
    IVP_Collision_Callback_Table_Hash* collision_callback_hash;
    IVP_Object* an_object_to_be_checked;                        // round-robin cursor of check_for_unused_objects
    int32_t number_of_real_objects;
};

