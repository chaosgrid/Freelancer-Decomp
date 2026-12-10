// Implementation of IVP_OO_Watcher and IVP_Synapse_OO (ivp_oo_watcher.h): the collision record
// that watches an object pair's hulls and rebuilds its exact mindists when they come close.
//
// Retail: Common.dll (Ipion physics), IVP_OO_Watcher.

#include "ivp_oo_watcher.h"

#include "ivp_mindist_create.h"
#include "../ivp_physics/ivp_real_object.h"
#include "../ivp_physics/ivp_environment.h"
#include "../ivp_physics/ivp_core.h"

#include <cstddef>
#include <cstdlib>

// Helpers local to this file.
namespace
{
    // The library's P_FLOAT_MAX (1e20f). Added
    // to the first key so a freshly initialised synapse never fires before
    // the constructor's own hull_limit_exceeded_event re-keys it.
    constexpr float GSynapseOOInitialKeyBias = 1.0e20f;

    // The hull key every insert below builds; the only rounding is the final
    // store.
    float HullKeyAtTime(const IVP_Hull_Manager& Hull, float TimeHi, float TimeLo, float Bias)
    {
        const double Elapsed = (((double)(TimeHi) - Hull.LastEditTimeHi) + TimeLo) - Hull.LastEditTimeLo;
        return (float)(Elapsed * Hull.OuterGradient + Hull.OuterValueAtLastEdit + Bias);
    }
} // namespace

// ============================================================================
// IVP_Synapse_OO
// ============================================================================

// Retail: 0x06369b70
void IVP_Synapse_OO::init_synapse_oo(IVP_OO_Watcher* Watcher, IVP_Real_Object* Object)
{
    object = Object;
    const IVP_Environment* Environment = Object->environment;
    const float TimeHi = Environment->current_time.time_base;
    const float TimeLo = Environment->current_time.time_offset;
    // Inserts this listener into the object's hull pool.
    const float Key = HullKeyAtTime(Object->hull_manager, TimeHi, TimeLo, GSynapseOOInitialKeyBias);
    HullPoolSlot = Object->hull_manager.PoolInsert(this, Key);
    watcher = Watcher;
}

// Removes the stored slot from the object's hull pool.
// Retail: 0x06369b30
IVP_Synapse_OO::~IVP_Synapse_OO()
{
    object->hull_manager.PoolRemove(static_cast<uint16_t>(HullPoolSlot));
}

// Retail: 0x06369a00
void IVP_Synapse_OO::hull_limit_exceeded_event(IVP_Hull_Manager* /*HullManager*/, float /*HullIntrusionValue*/)
{
    watcher->hull_limit_exceeded_event();
}

// Deletes the watcher when there is one.
// Retail: 0x06369b20
void IVP_Synapse_OO::hull_manager_is_going_to_be_deleted_event(IVP_Hull_Manager* /*HullManager*/)
{
    if (watcher != nullptr)
        delete watcher;
}

// ============================================================================
// IVP_OO_Watcher
// ============================================================================

// Builds the IVP_Collision base, the synapse array (fields unset), the
// vector (memsize 8, malloc'd buffer), runs init_synapse_oo on both
// synapses, and finally hull_limit_exceeded_event.
// Retail: 0x06369be0
IVP_OO_Watcher::IVP_OO_Watcher(IVP_Collision_Delegator* Delegator, IVP_Real_Object* Object0, IVP_Real_Object* Object1)
    : IVP_Collision(Delegator)
    , IVP_Collision_Delegator()
    , mindists(static_cast<IVP_Collision**>(std::malloc(8 * sizeof(IVP_Collision*))), 8)
{
    synapses[0].init_synapse_oo(this, Object0);
    synapses[1].init_synapse_oo(this, Object1);
    hull_limit_exceeded_event();
}

// Deletes every mindist from the top down (null entries skipped; each
// deletion calls back into collision_is_going_to_be_deleted_event and
// shrinks the vector, so elems is re-read), then reports this record to its
// own delegator. The vector and the synapses go with the member teardown.
// Retail: 0x06369ce0
IVP_OO_Watcher::~IVP_OO_Watcher()
{
    for (int32_t I = static_cast<int32_t>(mindists.n_elems) - 1; I >= 0; --I)
    {
        IVP_Collision* Mindist = mindists.elems[I];
        if (Mindist != nullptr)
            delete Mindist;
    }
    delegator->collision_is_going_to_be_deleted_event(this);
}

// Retail: 0x06369a10
void IVP_OO_Watcher::hull_limit_exceeded_event()
{
    IVP_Real_Object* Object0 = synapses[0].object;
    IVP_Environment* Environment = Object0->environment;
    IVP_Real_Object* Object1 = synapses[1].object;

    ++Environment->range_intra_exceeded;

    float Range0;
    float Range1;
    Environment->range_manager->get_coll_range_intra_objects(Object0, Object1, &Range0, &Range1);

    // The watcher is the new mindists' delegator.
    const float ScanRadius = (float)((double)(Range0) + Range1);
    IVP_Create_Exact_Mindists(Object0, Object1, ScanRadius, &mindists,
                              nullptr, nullptr, nullptr, nullptr,
                              static_cast<IVP_Collision_Delegator*>(this));

    // The time pair is read once, from obj0's environment, for both sides.
    const float TimeHi = Environment->current_time.time_base;
    const float TimeLo = Environment->current_time.time_offset;

    Object0->hull_manager.PoolRemove(static_cast<uint16_t>(synapses[0].HullPoolSlot));
    synapses[0].HullPoolSlot = Object0->hull_manager.PoolInsert(
        &synapses[0], HullKeyAtTime(Object0->hull_manager, TimeHi, TimeLo, Range0));

    Object1->hull_manager.PoolRemove(static_cast<uint16_t>(synapses[1].HullPoolSlot));
    synapses[1].HullPoolSlot = Object1->hull_manager.PoolInsert(
        &synapses[1], HullKeyAtTime(Object1->hull_manager, TimeHi, TimeLo, Range1));
}

// Retail: 0x06369e20
void IVP_OO_Watcher::get_objects(IVP_Real_Object* Out[2])
{
    Out[0] = synapses[0].object;
    Out[1] = synapses[1].object;
}

// Retail: 0x06369e40
void IVP_OO_Watcher::get_ledges(const IVP_Compact_Ledge* Out[2])
{
    Out[0] = nullptr;
    Out[1] = nullptr;
}

// Swap-with-last removal through the collision's two back-indices, as in
// IVP_OV_Element::remove_oo_collision.
// Retail: 0x06369db0
void IVP_OO_Watcher::collision_is_going_to_be_deleted_event(IVP_Collision* Collision)
{
    // IndexInElement0 is trusted only when in range (signed) and pointing back.
    int32_t Index = Collision->IndexInElement0;
    if (Index < 0 || Index >= static_cast<int32_t>(mindists.n_elems) || mindists.elems[Index] != Collision)
        Index = Collision->IndexInElement1;

    --mindists.n_elems;
    const int32_t Last = static_cast<int32_t>(mindists.n_elems);
    if (Last > Index)
    {
        IVP_Collision* Moved = mindists.elems[Last];
        mindists.elems[Index] = Moved;
        if (Moved->IndexInElement0 == Last)
            Moved->IndexInElement0 = Index;
        else
            Moved->IndexInElement1 = Index;
    }
    if (Collision->IndexInElement0 == Index)
        Collision->IndexInElement0 = -1;
    else
        Collision->IndexInElement1 = -1;
}
