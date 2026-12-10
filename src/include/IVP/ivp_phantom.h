// Declarations of the IVP phantoms: IVP_Template_Phantom, IVP_Listener_Phantom and
// IVP_Controller_Phantom, which track the objects and mindists inside a volume.
//
// Public header: Common.dll's PhySys::CPhyCollisionStateManager
// (Common/PhyCollisionStateManager.h) derives from IVP_Listener_Phantom, so the phantom
// classes are part of the exported class layout.
//
// Retail: Common.dll (Ipion physics), IVP_Controller_Phantom.

#pragma once

#include <cstddef>
#include <cstdint>

#include "../../ThirdParty/IVP/ivp_utility/ivp_u_vector.h"
#include "../../ThirdParty/IVP/ivp_utility/ivp_u_set_active.h"
#include "../../ThirdParty/IVP/ivp_utility/ivp_vhash.h"

// ============================================================================
// IVP phantoms: IVP_Template_Phantom, IVP_Listener_Phantom and
// IVP_Controller_Phantom. Names are the IVP SDK's, as in the original.
//
// A phantom is the volume controller an IVP_Real_Object gets from
// convert_to_phantom; it is stored in the object's controller_phantom. The
// mindist manager hands it every mindist that enters or leaves the object
// (IVP_AddMindistToPhantoms / IVP_RemoveMindistFromPhantoms); it keeps the
// set of those mindists and, on request, reference-counted sets of the
// intruding objects and cores, and tells its listeners.
//
// IVP_Mindist_Base is the mindist base layer of the port's
// IVP_Ledge_Mindist (ivp_mindist.h, Ipion's IVP_Mindist); it is only forward-
// declared here and the phantom upcasts the IVP_Ledge_Mindist* it is handed
// where a listener or the mindist set needs it.
// ============================================================================

class IVP_Real_Object;
class IVP_Core;
class IVP_Mindist_Base;
class IVP_Ledge_Mindist;
class IVP_Controller_Phantom;

// ----------------------------------------------------------------------------
// IVP_Template_Phantom: the ctor zeroes it, then sets
// exit_policy_extra_radius = Field_0x10 = 0.5f. Built on the stack by
// PhySys::CPhyCollisionStateManager::EnableCollisions and the
// three PhySys::CreatePhantom bodies.
// ----------------------------------------------------------------------------
class IVP_Template_Phantom
{
public:
    int32_t manage_intruding_objects;   // nonzero -> the phantom builds its object set/store
    int32_t manage_intruding_cores;     // nonzero -> core set/store
    int32_t dont_check_for_unmoveables; // zero -> an unmoveable owner is re-filed
    float exit_policy_extra_radius;     // copied to the phantom's exit_policy_extra_radius
    float Field_0x10;                   // 0.5f from the ctor; nothing reads it.
    void* client_data;                  // copied to the phantom's client_data

    IVP_Template_Phantom()
        : manage_intruding_objects(0)
        , manage_intruding_cores(0)
        , dont_check_for_unmoveables(0)
        , exit_policy_extra_radius(0.5f)
        , Field_0x10(0.5f)
        , client_data(nullptr)
    {
    }
};

// ----------------------------------------------------------------------------
// IVP_Listener_Phantom: three pure methods and no virtual destructor.
// PhySys::CPhyCollisionStateManager implements it and registers itself
// through add_listener_phantom.
// ----------------------------------------------------------------------------
class IVP_Listener_Phantom
{
public:
    virtual void mindist_entered_volume(IVP_Controller_Phantom* Controller, IVP_Mindist_Base* Mindist) = 0;
    virtual void mindist_left_volume(IVP_Controller_Phantom* Controller, IVP_Mindist_Base* Mindist) = 0;
    virtual void phantom_is_going_to_be_deleted_event(IVP_Controller_Phantom* Controller) = 0;
};

// ----------------------------------------------------------------------------
// IVP_Controller_Phantom: no vtable. Defined in
// src/ThirdParty/IVP/ivp_physics/ivp_phantom.cpp.
// ----------------------------------------------------------------------------
class IVP_Controller_Phantom
{
public:
    IVP_Real_Object* object;
    float exit_policy_extra_radius;
    IVP_U_Vector<IVP_Listener_Phantom> listeners;
    IVP_U_Set_Active<IVP_Mindist_Base> mindist_set;
    IVP_U_Set_Active<IVP_Real_Object>* set_of_objects;   // null unless manage_intruding_objects
    IVP_VHash_Store* object_store;                       // object -> mindist count, paired with set_of_objects
    IVP_VHash_Store* core_store;                         // core -> mindist count, paired with set_of_cores
    IVP_U_Set_Active<IVP_Core>* set_of_cores;            // null unless manage_intruding_cores
    uint32_t Field_0x38;                                 // not written by the ctor; no access is known.
    uint32_t Field_0x3c;                                 // not written by the ctor; no access is known.
    void* client_data;

    IVP_Controller_Phantom(IVP_Real_Object* Object, const IVP_Template_Phantom* Template);
    ~IVP_Controller_Phantom();

    // Called by IVP_AddMindistToPhantoms.
    void mindist_entered_volume(IVP_Ledge_Mindist* Mindist);
    // Called by IVP_RemoveMindistFromPhantoms.
    void mindist_left_volume(IVP_Ledge_Mindist* Mindist);

    void add_listener_phantom(IVP_Listener_Phantom* Listener);
    void remove_listener_phantom(IVP_Listener_Phantom* Listener);
};
