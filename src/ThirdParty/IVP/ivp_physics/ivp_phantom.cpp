// Implementation of IVP_Controller_Phantom (ivp_phantom.h): the phantom's object, core and
// mindist sets and the listener hooks that feed them.
//
// Layout and the listener and set contracts are in ivp_phantom.h and ivp_u_set_active.h.
//
// Retail: Common.dll (Ipion physics), IVP_Controller_Phantom.

#include "IVP/ivp_phantom.h"

#include "ivp_real_object.h"
#include "ivp_environment.h"
#include "../ivp_collision/ivp_mindist.h"
#include "ivp_ov_element.h" // IVP_Mindist_Manager::RecheckOvElement

// Helpers local to this file.
namespace
{
    // The mindist set holds IVP_Mindist_Base, IVP_Ledge_Mindist's base class;
    // the upcast keeps the address.
    IVP_Mindist_Base* IVP_Phantom_AsMindistBase(IVP_Ledge_Mindist* Mindist)
    {
        return Mindist;
    }

    // The intruder of a mindist as retail selects it inline: synapse[0]'s
    // object, or synapse[1]'s when synapse[0]'s is the phantom's own object.
    IVP_Real_Object* IVP_Phantom_OtherObject(IVP_Ledge_Mindist* Mindist, IVP_Real_Object* PhantomObject)
    {
        IVP_Real_Object* Other = Mindist->synapse[0].l_obj;
        if (Other == PhantomObject)
        {
            Other = Mindist->synapse[1].l_obj;
        }
        return Other;
    }
} // namespace

// Retail: 0x06344710
IVP_Controller_Phantom::IVP_Controller_Phantom(IVP_Real_Object* Object, const IVP_Template_Phantom* Template)
    : listeners()
    , mindist_set(0x10)     // IVP_VHash(0x10), listener vector(0)
{
    object = Object;

    // The set pointer is stored before the store is allocated.
    if (Template->manage_intruding_objects != 0)
    {
        set_of_objects = new IVP_U_Set_Active<IVP_Real_Object>(0x10);
        object_store = new IVP_VHash_Store(0x10);
    }
    else
    {
        set_of_objects = nullptr;
        object_store = nullptr;
    }

    // The same for cores (set_of_cores before core_store).
    if (Template->manage_intruding_cores != 0)
    {
        set_of_cores = new IVP_U_Set_Active<IVP_Core>(0x10);
        core_store = new IVP_VHash_Store(0x10);
    }
    else
    {
        set_of_cores = nullptr;
        core_store = nullptr;
    }

    // A static owner becomes IVP_MT_STATIC_PHANTOM and is re-checked by the
    // mindist manager, unless the template forbids it.
    if (Template->dont_check_for_unmoveables == 0 && static_cast<uint8_t>(object->flags) == IVP_MT_STATIC)
    {
        object->flags = IVP_Real_Object::WithMovementState(object->flags, IVP_MT_STATIC_PHANTOM);
        object->environment->mindist_manager->RecheckOvElement(object);
    }

    exit_policy_extra_radius = Template->exit_policy_extra_radius;
    client_data = Template->client_data;

    // Every invalid mindist of the owner enters: mindist_function set to
    // FUNCTION_PHANTOM before the call, is_in_phantom_set after it (re-read).
    // The next link is read after the call.
    for (IVP_Synapse_Real* Synapse = object->invalid_synapse_list_head; Synapse != nullptr; Synapse = Synapse->next)
    {
        IVP_Ledge_Mindist* const Mindist = Synapse->get_mindist();
        Mindist->StateFlags = (Mindist->StateFlags & ~IVP_Mindist_Base::FUNCTION_MASK) | IVP_Mindist_Base::FUNCTION_PHANTOM;
        mindist_entered_volume(Mindist);
        Mindist->StateFlags = (Mindist->StateFlags & ~IVP_Mindist_Base::PHANTOM_SET_MASK) | IVP_Mindist_Base::PHANTOM_SET_TRUE;
    }

    // Every exact mindist of the owner: a gap below 0 (or NaN) enters;
    // otherwise the precomputed flags are stored with is_in_phantom_set
    // cleared, without re-reading.
    for (IVP_Synapse_Real* Synapse = object->synapse_list_head; Synapse != nullptr; Synapse = Synapse->next)
    {
        IVP_Ledge_Mindist* const Mindist = Synapse->get_mindist();
        const uint32_t Flags = (Mindist->StateFlags & ~IVP_Mindist_Base::FUNCTION_MASK) | IVP_Mindist_Base::FUNCTION_PHANTOM;
        Mindist->StateFlags = Flags;
        if (!(Mindist->SeparationGap >= 0.0f))
        {
            mindist_entered_volume(Mindist);
            Mindist->StateFlags = (Mindist->StateFlags & ~IVP_Mindist_Base::PHANTOM_SET_MASK) | IVP_Mindist_Base::PHANTOM_SET_TRUE;
        }
        else
        {
            Mindist->StateFlags = Flags & ~IVP_Mindist_Base::PHANTOM_SET_MASK;
        }
    }

    // Walk the owner's hull-manager pool from PoolLiveIndex. A null
    // payload ends the walk; a listener with get_type() == 0 is a synapse, and
    // its mindist gets FUNCTION_PHANTOM unless it already has a mindist_function.
    IVP_Priority_Pool& Pool = object->hull_manager.Pool;
    uint32_t Index = Pool.PoolLiveIndex;
    while (Index != 0xffffu)
    {
        IVP_Priority_Pool::Entry* const Entry = &Pool.PoolEntries[Index];
        IVP_Listener_Hull* const Listener = static_cast<IVP_Listener_Hull*>(Entry->Payload);
        Index = Entry->Next;
        if (Listener == nullptr)
        {
            break;
        }
        if (Listener->get_type() != 0)
        {
            continue;
        }
        IVP_Ledge_Mindist* const Mindist = static_cast<IVP_Synapse_Real*>(Listener)->get_mindist();
        if ((Mindist->StateFlags & IVP_Mindist_Base::FUNCTION_MASK) != 0)
        {
            continue;
        }
        Mindist->StateFlags = (Mindist->StateFlags & ~IVP_Mindist_Base::FUNCTION_MASK) | IVP_Mindist_Base::FUNCTION_PHANTOM;
    }

    // Field_0x38 / Field_0x3c are not written (left as allocated).
}

// Retail: 0x063442c0
IVP_Controller_Phantom::~IVP_Controller_Phantom()
{
    // Every listener, last first.
    for (int32_t I = static_cast<int32_t>(listeners.n_elems) - 1; I >= 0; --I)
    {
        listeners.elems[I]->phantom_is_going_to_be_deleted_event(this);
    }

    object->controller_phantom = nullptr;

    // In this order: core_store, object_store, set_of_objects,
    // set_of_cores. Each pointer is nulled after its test.
    delete core_store;
    core_store = nullptr;
    delete object_store;
    object_store = nullptr;
    delete set_of_objects;
    set_of_objects = nullptr;
    delete set_of_cores;
    set_of_cores = nullptr;

    // mindist_set and the listener vector follow as
    // member destructors.
}

// Retail: 0x06344400
void IVP_Controller_Phantom::mindist_entered_volume(IVP_Ledge_Mindist* Mindist)
{
    IVP_Mindist_Base* const MindistBase = IVP_Phantom_AsMindistBase(Mindist);

    mindist_set.add_element(MindistBase);

    // The store counts this phantom's mindists touching the object; only the
    // first adds it to the set.
    if (set_of_objects != nullptr)
    {
        IVP_Real_Object* const Other = IVP_Phantom_OtherObject(Mindist, object);
        const int32_t Count = static_cast<int32_t>(reinterpret_cast<intptr_t>(object_store->FindElem(Other)));
        if (Count != 0)
        {
            object_store->ChangeElem(Other, reinterpret_cast<void*>(static_cast<intptr_t>(Count + 1)));
        }
        else
        {
            object_store->AddElem(Other, reinterpret_cast<void*>(static_cast<intptr_t>(1)));
            set_of_objects->add_element(Other);
        }
    }

    // The same for the object's core.
    if (set_of_cores != nullptr)
    {
        IVP_Core* const Core = IVP_Phantom_OtherObject(Mindist, object)->core;
        const int32_t Count = static_cast<int32_t>(reinterpret_cast<intptr_t>(core_store->FindElem(Core)));
        if (Count != 0)
        {
            core_store->ChangeElem(Core, reinterpret_cast<void*>(static_cast<intptr_t>(Count + 1)));
        }
        else
        {
            core_store->AddElem(Core, reinterpret_cast<void*>(static_cast<intptr_t>(1)));
            set_of_cores->add_element(Core);
        }
    }

    // Every listener, last first.
    for (int32_t I = static_cast<int32_t>(listeners.n_elems) - 1; I >= 0; --I)
    {
        listeners.elems[I]->mindist_entered_volume(this, MindistBase);
    }
}

// The mirror of mindist_entered_volume.
// Retail: 0x06344580
void IVP_Controller_Phantom::mindist_left_volume(IVP_Ledge_Mindist* Mindist)
{
    IVP_Mindist_Base* const MindistBase = IVP_Phantom_AsMindistBase(Mindist);

    mindist_set.remove_element(MindistBase);

    // Signed compare: a count above 1 is decremented, anything else removes.
    if (set_of_objects != nullptr)
    {
        IVP_Real_Object* const Other = IVP_Phantom_OtherObject(Mindist, object);
        const int32_t Count = static_cast<int32_t>(reinterpret_cast<intptr_t>(object_store->FindElem(Other)));
        if (Count > 1)
        {
            object_store->ChangeElem(Other, reinterpret_cast<void*>(static_cast<intptr_t>(Count - 1)));
        }
        else
        {
            object_store->RemoveElem(Other);
            set_of_objects->remove_element(Other);
        }
    }

    if (set_of_cores != nullptr)
    {
        IVP_Core* const Core = IVP_Phantom_OtherObject(Mindist, object)->core;
        const int32_t Count = static_cast<int32_t>(reinterpret_cast<intptr_t>(core_store->FindElem(Core)));
        if (Count > 1)
        {
            core_store->ChangeElem(Core, reinterpret_cast<void*>(static_cast<intptr_t>(Count - 1)));
        }
        else
        {
            core_store->RemoveElem(Core);
            set_of_cores->remove_element(Core);
        }
    }

    // Every listener, last first.
    for (int32_t I = static_cast<int32_t>(listeners.n_elems) - 1; I >= 0; --I)
    {
        listeners.elems[I]->mindist_left_volume(this, MindistBase);
    }
}

// Retail: 0x06344230
void IVP_Controller_Phantom::add_listener_phantom(IVP_Listener_Phantom* Listener)
{
    listeners.Add(Listener);
}

// An ordered remove (backward search, then shift down).
// Retail: 0x06344260
void IVP_Controller_Phantom::remove_listener_phantom(IVP_Listener_Phantom* Listener)
{
    // Index ends at -1 when Listener is absent or the vector is empty.
    int32_t Index = static_cast<int32_t>(listeners.n_elems) - 1;
    while (Index >= 0)
    {
        if (listeners.elems[Index] == Listener)
        {
            break;
        }
        --Index;
    }

    // The original has no not-found test: the count drops regardless (an empty vector
    // wraps to 0xffff) and the shift starts at -1, so an absent listener writes
    // elems[-1] = elems[0] and shifts everything down; on an empty vector it walks 0x10000
    // slots of foreign memory. The port leaves the vector alone when Listener is not in it.
    if (Index < 0)
    {
        return;
    }

    // The bound re-reads the 16-bit count each pass.
    listeners.n_elems = static_cast<unsigned short>(listeners.n_elems - 1);
    for (int32_t I = Index; I < static_cast<int32_t>(listeners.n_elems); ++I)
    {
        listeners.elems[I] = listeners.elems[I + 1];
    }
}
