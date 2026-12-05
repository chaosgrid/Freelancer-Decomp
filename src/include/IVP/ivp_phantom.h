// Declarations of the IVP phantoms: IVP_Template_Phantom, IVP_Listener_Phantom and
// IVP_Controller_Phantom, which track the objects and mindists inside a volume.
//
// The naming evidence is in the block below.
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
// IVP_Controller_Phantom. Names are the IVP SDK's; Common.dll exports
// PhySys::PhyCollisionStateManager methods whose mangled names spell
// IVP_Controller_Phantom / IVP_Mindist_Base, and the RTTI type descriptor
// ".?AVIVP_Listener_Phantom@@" sits at .data:063ead78.
//
// A phantom is the volume controller an IVP_Real_Object gets from
// convert_to_phantom (06345f10); it is stored in the object's IVP_Object
// +0x1c slot (controller_phantom). The mindist manager hands it every mindist that
// enters or leaves the object (06350310 / 06350350 -> 06344400 / 06344580);
// it keeps the set of those mindists and, on request, reference-counted sets
// of the intruding objects and cores, and tells its listeners.
//
// IVP_Mindist_Base is the mindist base layer (vtable 063a55a4) of the port's
// IVP_Ledge_Mindist (ivp_mindist.h, retail IVP_Mindist); it is only forward-
// declared here and the phantom upcasts the IVP_Ledge_Mindist* it is handed
// where a listener or the mindist set needs it.
// ============================================================================

class IVP_Real_Object;
class IVP_Core;
class IVP_Mindist_Base;
class IVP_Ledge_Mindist;
class IVP_Controller_Phantom;

// ----------------------------------------------------------------------------
// IVP_Template_Phantom: 0x18 bytes. Ctor FUN_06344210 zeroes it, then sets
// +0x0c = +0x10 = 0.5f. Built on the stack by
// PhySys::PhyCollisionStateManager::enable_collisions (06281594) and the
// three PhySys::CreatePhantom bodies (0628af8d, 0628b16f, 0628b373).
// ----------------------------------------------------------------------------
class IVP_Template_Phantom
{
public:
    int32_t manage_intruding_objects;   // +0x00: nonzero -> the phantom builds its object set/store
    int32_t manage_intruding_cores;     // +0x04: nonzero -> core set/store
    int32_t dont_check_for_unmoveables; // +0x08: zero -> an unmoveable owner is re-filed
    float exit_policy_extra_radius;     // +0x0c: copied to the phantom's +0x04
    float Field_0x10;                   // +0x10: 0.5f from the ctor; no reader found.
    void* client_data;                  // +0x14: copied to the phantom's +0x40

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
static_assert(sizeof(IVP_Template_Phantom) == 0x18, "IVP_Template_Phantom is 0x18 bytes (FUN_06344210 REP STOSD 6)");
static_assert(offsetof(IVP_Template_Phantom, exit_policy_extra_radius) == 0x0C, "IVP_Template_Phantom+0x0c");
static_assert(offsetof(IVP_Template_Phantom, client_data) == 0x14, "IVP_Template_Phantom+0x14");

// ----------------------------------------------------------------------------
// IVP_Listener_Phantom: vtable .rdata:0639b874, three _purecall slots and no
// destructor slot (the next COL pointer follows at 0639b880).
// PhySys::PhyCollisionStateManager (vtable 0639b864) implements it and
// registers itself through add_listener_phantom (062815bb).
// ----------------------------------------------------------------------------
class IVP_Listener_Phantom
{
public:
    virtual void mindist_entered_volume(IVP_Controller_Phantom* Controller, IVP_Mindist_Base* Mindist) = 0;
    virtual void mindist_left_volume(IVP_Controller_Phantom* Controller, IVP_Mindist_Base* Mindist) = 0;
    virtual void phantom_is_going_to_be_deleted_event(IVP_Controller_Phantom* Controller) = 0;
};

// ----------------------------------------------------------------------------
// IVP_Controller_Phantom: 0x44 bytes, no vtable (operator new(0x44) at
// 06345f41; destroyed with FUN_063442c0 + operator delete at 06345ece /
// 06345f33 / 06345337). Defined in src/ThirdParty/IVP/ivp_physics/ivp_phantom.cpp.
// ----------------------------------------------------------------------------
class IVP_Controller_Phantom
{
public:
    IVP_Real_Object* object;                             // +0x00
    float exit_policy_extra_radius;                      // +0x04
    IVP_U_Vector<IVP_Listener_Phantom> listeners;        // +0x08 (n_elems +0x0a, elems +0x0c)
    IVP_U_Set_Active<IVP_Mindist_Base> mindist_set;      // +0x10 (0x18 bytes)
    IVP_U_Set_Active<IVP_Real_Object>* set_of_objects;   // +0x28: null unless manage_intruding_objects
    IVP_VHash_Store* object_store;                       // +0x2c: object -> mindist count, paired with +0x28
    IVP_VHash_Store* core_store;                         // +0x30: core -> mindist count, paired with +0x34
    IVP_U_Set_Active<IVP_Core>* set_of_cores;            // +0x34: null unless manage_intruding_cores
    uint32_t Field_0x38;                                 // +0x38: not written by the ctor; no access found.
    uint32_t Field_0x3c;                                 // +0x3c: not written by the ctor; no access found.
    void* client_data;                                   // +0x40

    // FUN_06344710
    IVP_Controller_Phantom(IVP_Real_Object* Object, const IVP_Template_Phantom* Template);
    // FUN_063442c0
    ~IVP_Controller_Phantom();

    // FUN_06344400. Called by IVP_AddMindistToPhantoms (06350310).
    void mindist_entered_volume(IVP_Ledge_Mindist* Mindist);
    // FUN_06344580. Called by IVP_RemoveMindistFromPhantoms (06350350).
    void mindist_left_volume(IVP_Ledge_Mindist* Mindist);

    // FUN_06344230
    void add_listener_phantom(IVP_Listener_Phantom* Listener);
    // FUN_06344260
    void remove_listener_phantom(IVP_Listener_Phantom* Listener);
};
static_assert(sizeof(IVP_U_Set_Active<IVP_Mindist_Base>) == 0x18, "IVP_U_Set_Active is 0x18 bytes");
static_assert(offsetof(IVP_Controller_Phantom, listeners) == 0x08, "IVP_Controller_Phantom+0x08");
static_assert(offsetof(IVP_Controller_Phantom, mindist_set) == 0x10, "IVP_Controller_Phantom+0x10");
static_assert(offsetof(IVP_Controller_Phantom, set_of_objects) == 0x28, "IVP_Controller_Phantom+0x28");
static_assert(offsetof(IVP_Controller_Phantom, set_of_cores) == 0x34, "IVP_Controller_Phantom+0x34");
static_assert(offsetof(IVP_Controller_Phantom, client_data) == 0x40, "IVP_Controller_Phantom+0x40");
static_assert(sizeof(IVP_Controller_Phantom) == 0x44, "IVP_Controller_Phantom is 0x44 bytes (operator new(0x44), 06345f41)");
