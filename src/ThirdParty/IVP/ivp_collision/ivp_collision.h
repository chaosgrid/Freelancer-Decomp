// Declarations of the IVP collision interfaces: IVP_Collision (one record per colliding pair or
// feature) and the delegators that create and own those records for an object pair.
//
// Retail: Common.dll (Ipion physics), IVP_Collision, IVP_Collision_Delegator,
// IVP_Collision_Delegator_Root_Mindist.

#pragma once

#include <cstdint>

#include "../ivp_physics/ivp_time_event.h"

// Class and method names are the Ipion (IVP) library's own.

class IVP_Collision;
class IVP_Environment;
class IVP_Real_Object;
class IVP_Compact_Ledge;

// ----------------------------------------------------------------------------
// IVP_Collision_Delegator -- the owner of a set of collision records: it is
// told when one of them is deleted and keeps the count of spawned mindists.
// ----------------------------------------------------------------------------
class IVP_Collision_Delegator
{
public:
    virtual void collision_is_going_to_be_deleted_event(IVP_Collision* Collision) = 0;

    virtual ~IVP_Collision_Delegator() {}

    // The base class ignores the change.
    virtual void change_spawned_mindist_count(int32_t /*Change*/) {}

    virtual int32_t get_spawned_mindist_count() { return -1; }
};

// ----------------------------------------------------------------------------
// IVP_Collision -- base of every pairwise collision record filed in
// IVP_OV_Element::collision_fvector (IVP_Mindist_Base and IVP_OO_Watcher
// build on it).
//
// The constructor does not write IVP_Time_Event::EventQueueHandle; the
// IVP_Mindist_Base constructor sets it to 0xffff afterwards.
// ----------------------------------------------------------------------------
class IVP_Collision : public IVP_Time_Event
{
public:
    IVP_Collision_Delegator* delegator;
    int32_t IndexInElement0;             // index in one object's IVP_OV_Element::collision_fvector, -1 = none
    int32_t IndexInElement1;             // index in the other object's, -1 = none

    explicit IVP_Collision(IVP_Collision_Delegator* Delegator)
        : delegator(Delegator)
        , IndexInElement0(-1)
        , IndexInElement1(-1)
    {
    }

    // The library's CORE trap (null store) for an event nobody overrides,
    // through IVP_CoreTrap (ivp_utility/ivp_core_trap.h).
    void simulate_time_event(IVP_Environment* Environment) override;

    // Fills Out[0], Out[1] with the pair's two objects.
    virtual void get_objects(IVP_Real_Object* Out[2]) = 0;

    // Fills Out[0], Out[1] with the pair's two ledges.
    virtual void get_ledges(const IVP_Compact_Ledge* Out[2]) = 0;

    // `delete this`; the argument is not read.
    virtual void delegator_is_going_to_be_deleted_event(IVP_Collision_Delegator* Delegator);

    virtual ~IVP_Collision() {}
};

// ----------------------------------------------------------------------------
// IVP_Collision_Delegator_Root -- the interface IVP_Environment keeps in its
// list of root delegators. IVP_Mindist_Manager::RecheckOvElement calls
// delegate_collisions_for_object and the environment destructor calls
// environment_is_going_to_be_deleted_event.
// ----------------------------------------------------------------------------
class IVP_Collision_Delegator_Root : public IVP_Collision_Delegator
{
public:
    virtual void object_is_removed_from_collision_detection(IVP_Real_Object* Object) = 0;

    // Returns the new collision record (never null).
    virtual IVP_Collision* delegate_collisions_for_object(IVP_Real_Object* BaseObject,
                                                          IVP_Real_Object* CollidingElement) = 0;

    virtual void environment_is_going_to_be_deleted_event(IVP_Environment* Environment) = 0;
};

// ----------------------------------------------------------------------------
// IVP_Collision_Delegator_Root_Mindist -- the default root delegator, which
// creates mindists. IVP_Environment's constructor builds one when the creation
// parameters supply no delegator and appends it to its root-delegator list.
// Definitions: src/ThirdParty/IVP/ivp_physics/ivp_ov_element.cpp.
// ----------------------------------------------------------------------------
class IVP_Collision_Delegator_Root_Mindist : public IVP_Collision_Delegator_Root
{
public:
    void collision_is_going_to_be_deleted_event(IVP_Collision* Collision) override;

    ~IVP_Collision_Delegator_Root_Mindist() override {}

    void object_is_removed_from_collision_detection(IVP_Real_Object* Object) override;

    IVP_Collision* delegate_collisions_for_object(IVP_Real_Object* BaseObject,
                                                  IVP_Real_Object* CollidingElement) override;

    void environment_is_going_to_be_deleted_event(IVP_Environment* Environment) override;
};
