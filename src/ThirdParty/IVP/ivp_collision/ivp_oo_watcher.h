// Declarations of IVP_OO_Watcher and IVP_Synapse_OO: the collision record created for an object
// pair whose surface managers do not both hand out a single convex ledge.
//
// The watcher keeps one hull listener (IVP_Synapse_OO) on each object and, whenever either hull
// value passes its key, rebuilds the pair's exact mindists.
//
// Retail: Common.dll (Ipion physics), IVP_OO_Watcher.

#pragma once

#include <cstdint>

#include "ivp_collision.h"
#include "../ivp_physics/ivp_listener.h"
#include "../ivp_utility/ivp_u_vector.h"

class IVP_Real_Object;
class IVP_Hull_Manager;
class IVP_OO_Watcher;

// ============================================================================
// IVP_OO_Watcher / IVP_Synapse_OO (Ipion names). The collision record
// IVP_Collision_Delegator_Root_Mindist::delegate_collisions_for_object
// creates for an object pair whose surface managers do not both hand out a
// single convex ledge. The watcher keeps one hull listener on each object
// and, whenever either hull value passes its key, rebuilds the pair's exact
// mindists into its own vector, acting as their delegator.
// ============================================================================

// One of the watcher's two hull listeners. The constructor leaves the fields
// unset; init_synapse_oo fills them.
class IVP_Synapse_OO : public IVP_Listener_Hull
{
public:
    // HullPoolSlot (IVP_Listener_Hull) holds the slot the object's hull pool
    // returned for this listener.
    IVP_Real_Object* object;
    IVP_OO_Watcher*  watcher;

    // Leaves the fields unset.
    IVP_Synapse_OO() {}

    virtual ~IVP_Synapse_OO();

    void init_synapse_oo(IVP_OO_Watcher* Watcher, IVP_Real_Object* Object);

    int32_t get_type() override { return 2; }

    // Watcher->hull_limit_exceeded_event(); the two
    // arguments are not read.
    void hull_limit_exceeded_event(IVP_Hull_Manager* HullManager, float HullIntrusionValue) override;

    // Deletes the watcher when there is one.
    void hull_manager_is_going_to_be_deleted_event(IVP_Hull_Manager* HullManager) override;

    // hull_manager_is_reset is the base's, not overridden.
};

// Watches an object pair's hulls and owns the exact mindists it rebuilds
// between them.
class IVP_OO_Watcher : public IVP_Collision, public IVP_Collision_Delegator
{
public:
    IVP_Synapse_OO synapses[2];
    IVP_U_Vector<IVP_Collision> mindists;   // memsize 8, heap buffer from the ctor

    IVP_OO_Watcher(IVP_Collision_Delegator* Delegator, IVP_Real_Object* Object0, IVP_Real_Object* Object1);

    ~IVP_OO_Watcher() override;

    void hull_limit_exceeded_event();

    void get_objects(IVP_Real_Object* Out[2]) override;

    void get_ledges(const IVP_Compact_Ledge* Out[2]) override;

    void collision_is_going_to_be_deleted_event(IVP_Collision* Collision) override;
};
