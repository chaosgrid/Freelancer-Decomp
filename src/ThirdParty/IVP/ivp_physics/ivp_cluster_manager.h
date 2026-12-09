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
// IVP_Universe_Manager -- the caller-supplied object at IVP_Environment+0x2C
// (IVP_Environment_Create_Parms+0x14, never constructed or owned by IVP).
// Abstract; no implementation lives in Common.dll. Slots from the call sites:
//   slot 0  IVP_OV_Element re-file (0634ecbe): (object, &center, radius)
//   slot 1  check_for_unused_objects 0634b230: (object)
//   slot 2  IVP_Cluster_Manager::remove_object 0634b3e0: (object)
//   slot 3  check_for_unused_objects: () -> the four-int settings block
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
// The per-object listener tables the cluster manager keeps in its two hashes.
// Layout from the stack probe of 0634aef0 and the fire loops: +0x00 the object
// (the hash key), +0x04 an IVP_U_Vector of listeners whose inline sentinel is
// +0x0c. FUN_06348be0 is the table's destructor (the vector's Clear).
// ============================================================================
// Retail size 0xc.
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

// The two hashes. Built by the cluster manager's ctor (0634ad70) as
// IVP_VHash(0x10) (063522a0) with their own vtables:
//   IVP_Object_Callback_Table_Hash     vtbl 063a54c0 {0635d590 compare, 0634ae50 deleting dtor -> 0635d510}
//   IVP_Collision_Callback_Table_Hash  vtbl 063a54b8 {0635d590 compare, 0634ae70 deleting dtor -> 0635d450}
// compare (LAB_0635d590): the two tables' +0x00 keys are equal.
// The dtors (0635d510 / 0635d450, identical bodies) destroy and free every
// stored table from index SizeMm down to 0, then run ~IVP_VHash (063522f0).
// find_table / remove_table are 0634aef0 / 0634b350 (one body serves both
// hashes): a stack probe table holding only the key, hashed by 0635d4d0.
class IVP_Object_Callback_Table_Hash : public IVP_VHash
{
public:
    explicit IVP_Object_Callback_Table_Hash(int Size) : IVP_VHash(Size) {}
    ~IVP_Object_Callback_Table_Hash() override;
    int Compare(void* Elem0, void* Elem1) override;

    IVP_Object_Callback_Table* find_table(IVP_Real_Object* Object);   // 0634aef0
    IVP_Object_Callback_Table* remove_table(IVP_Real_Object* Object); // 0634b350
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
// IVP_Cluster_Manager -- the 0x18-byte object at IVP_Environment+0x0C, no
// vtable. ctor 0634ad70 (from the env ctor, 0634c2a9), dtor 0634b300 (env
// dtor). Class / method names are the IVP SDK's.
// ============================================================================
// Retail size 0x18 (operator new at 0634c2a9).
class IVP_Cluster_Manager
{
public:
    // FUN_0634ad70 (RET 4).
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

    // FUN_0634b230 (RET 4). Called from simulate_psi (0634d090) only when the
    // universe manager is set.
    void check_for_unused_objects(IVP_Universe_Manager* UniverseManager);

    // The obj_callback_hash fire loops (+0x08), listener slots 0 / 3 / 2:
    void fire_event_object_deleted(IVP_Environment_Object_Notify_Event* Event);
    void fire_event_object_frozen(IVP_Environment_Object_Notify_Event* Event);
    void fire_event_object_revived(IVP_Environment_Object_Notify_Event* Event);

    // The collision_callback_hash fire loops (+0x0c), gated on the listener's
    // enabled_callbacks (+0x04):
    void fire_event_pre_collision(IVP_Real_Object* Object, IVP_Event_Collision* Event);  // Flag 1, slot 0
    void fire_event_collision_object_deleted(IVP_Real_Object* Object);    // Flag 2, slot 1
    void fire_event_friction_created(IVP_Real_Object* Object, void* Event); // Flag 4, slot 2
    void fire_event_friction_deleted(IVP_Real_Object* Object, void* Event); // Flag 4, slot 3

    // The ICF-shared getter 06261d90 (returns +0x00) reached through
    // IVP_Environment::get_root_cluster (0634cb90).
    IVP_Cluster* get_root_cluster() { return root_cluster; }

    IVP_Cluster* root_cluster;
    IVP_Environment* environment;
    IVP_Object_Callback_Table_Hash* obj_callback_hash;
    IVP_Collision_Callback_Table_Hash* collision_callback_hash;
    IVP_Object* an_object_to_be_checked;                        // +0x10 round-robin cursor of check_for_unused_objects
    int32_t number_of_real_objects;
};

