// Implementation of IVP_Real_Object (declared in src/include/IVP/ivp_real_object.h): object
// construction and teardown, transformation matrices, enabling collision detection, phantom
// conversion, the narrow-phase cache and the default surface manager.
//
// IVP_Priority_Pool and IVP_Hull_Manager are in ivp_hull_manager.cpp.
//
// Retail: Common.dll (Ipion physics), IVP_Real_Object.

#include "ivp_real_object.h"
#include "ivp_real_object_internal.h"
#include "ivp_core.h"
#include "ivp_environment.h"
#include "../ivp_collision/ivp_mindist.h"
#include "IVP/ivp_phantom.h"
#include "ivp_ov_element.h"
#include "ivp_calc_next_psi_solver.h"
#include "ivp_simulation_unit.h"
#include "ivp_controller.h"
#include "Common/PhySys.h" // PhySys::BeamBodyToWorldPose (core merge)
#include "ivp_cluster_manager.h"
#include <new>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <cstddef>
#include <cmath>
#include <cassert>
#include "../ivp_utility/ivp_core_trap.h"
#include "../ivp_utility/ivp_malloc.h"
#include "../ivp_utility/ivp_u_bigvector.h" // IVP_SurfaceManager_OutList::grow

// Helpers local to this file.
namespace
{
    // Anchor teardown notification; the unused outer argument is retained.
    void IVP_Anchor_ObjectDeletedEvent(IVP_Anchor* Anchor, IVP_Real_Object* /*Outer, unused*/)
    {
        Anchor->l_actuator->AnchorWillBeDeleted(Anchor);
    }
} // namespace

// ============================================================================
// IVP_Object / IVP_Cluster
// ============================================================================
// Helpers local to this file.
namespace
{
    // IVP's strdup: null for a null string, else malloc of strlen + 1 and a
    // copy.
    // Retail: 0x06356920
    char* IvpStrdup(const char* Source)
    {
        if (Source == nullptr)
        {
            return nullptr;
        }
        const size_t Length = std::strlen(Source) + 1;
        char* const Copy = static_cast<char*>(std::malloc(Length));
        std::memcpy(Copy, Source, Length);
        return Copy;
    }
} // namespace

// Father and Template are dereferenced unconditionally.
// Retail: 0x06345610
IVP_Object::IVP_Object(IVP_Cluster* Father, const IVP_RealObjectConstructionTemplate* Template)
{
    init_object_core(Father->environment);
    Father->add_object(this);
    object_name = IvpStrdup(Template->LongNamePtr);
}

// Retail: 0x06345670
IVP_Object::IVP_Object(IVP_Environment* Environment)
{
    init_object_core(Environment);
}

// Retail: 0x06345690
void IVP_Object::init_object_core(IVP_Environment* Environment)
{
    parent = nullptr;
    prev_object = nullptr;
    next_object = nullptr;
    environment = Environment;
    object_name = nullptr;
    object_type = 0;
}

// Retail: 0x063456b0
IVP_Object::~IVP_Object()
{
    if (parent != nullptr)
    {
        parent->remove_object(this);
    }
    if (object_name != nullptr)
    {
        std::free(object_name);
        object_name = nullptr;
    }
    environment = nullptr;
}

// Retail: 0x06345760
IVP_Cluster::IVP_Cluster(IVP_Environment* Environment)
    : IVP_Object(Environment)
{
    first_object = nullptr;
    object_type = IVP_CLUSTER;
}

// Deletes first_object until it reads null.
// Retail: 0x06345790
IVP_Cluster::~IVP_Cluster()
{
    while (first_object != nullptr)
    {
        delete first_object;
    }
}

// Retail: 0x063457f0
void IVP_Cluster::add_object(IVP_Object* Object)
{
    Object->next_object = first_object;
    Object->prev_object = nullptr;
    if (first_object != nullptr)
    {
        first_object->prev_object = Object;
    }
    first_object = Object;
    Object->parent = this;
}

// Retail: 0x06345820
void IVP_Cluster::remove_object(IVP_Object* Object)
{
    if (Object->prev_object == nullptr)
    {
        first_object = Object->next_object;
    }
    else
    {
        Object->prev_object->next_object = Object->next_object;
    }
    if (Object->next_object != nullptr)
    {
        Object->next_object->prev_object = Object->prev_object;
    }
}

// Inlined into the IVP_Real_Object constructor in the original:
// IVP_Object(Father, Template), then the hull manager member.
IVP_Real_Object_Fast_Static::IVP_Real_Object_Fast_Static(IVP_Cluster* Father, const IVP_RealObjectConstructionTemplate* Template)
    : IVP_Object(Father, Template)
{
}

// ============================================================================
// IVP_Real_Object::IVP_Real_Object. Parms supplies the long name, short name,
// core flags, material and client data; a null orientation becomes a stack
// identity quaternion; the position goes to the IVP_Core constructor.
// ============================================================================
// Retail: 0x06345100
IVP_Real_Object::IVP_Real_Object(IVP_Cluster* Father, IVP_SurfaceManager* SurfaceManager,
                                  const IVP_RealObjectConstructionTemplate* Parms,
                                  const IVP_U_Quat* InitialOrientationOrNull,
                                  const IVP_U_Point* InitialPosition)
    : IVP_Real_Object_Fast_Static(Father, Parms)
{
    // Only the IVP_Core ctor below reads the orientation.
    IVP_U_Quat IdentityOrientation;
    const IVP_U_Quat* Orientation = InitialOrientationOrNull;
    if (Orientation == nullptr)
    {
        IdentityOrientation.x = 0.0f;
        IdentityOrientation.y = 0.0f;
        IdentityOrientation.z = 0.0f;
        IdentityOrientation.w = 1.0f;
        Orientation = &IdentityOrientation;
    }

    // In retail's store order.
    synapse_list_head = nullptr;
    invalid_synapse_list_head = nullptr;
    mindist_list = nullptr;
    surface_manager = SurfaceManager;
    anchors = nullptr;
    ov_element = nullptr;
    flags = 0;
    q_core_f_object = nullptr;
    shift_core_f_object.x = 0.0f;
    shift_core_f_object.y = 0.0f;
    shift_core_f_object.z = 0.0f;
    cache_object = nullptr;
    controller_phantom = nullptr;

    std::strncpy(name, Parms->ShortNameTag, sizeof(name));

    // The new core goes to core, friction_core and original_core.
    IVP_Core* const NewCore = new IVP_Core(this, Orientation, InitialPosition, Parms->FlagsHi, Parms->FlagsLo);
    core = NewCore;
    friction_core = NewCore;
    original_core = NewCore;

    // Applied to whatever flags holds after the core ctor.
    if (Parms->FlagsHi != 0)
    {
        flags = WithMovementState(flags, IVP_MT_STATIC);
    }
    else
    {
        flags = WithMovementState(flags, IVP_MT_NOT_SIM);
    }

    material = Parms->Material;

    // No null tests.
    NewCore->Environment->cluster_manager->add_object(this);

    client_data = Parms->ClientData;
}

// ============================================================================
// Narrow-phase per-object cache slots (IVP_Cache_Object_Manager;
// IVP_NarrowPhaseCacheSlot is in ivp_real_object.h). get_cache_object claims a
// slot, ResolveNarrowPhaseCacheSlot resolves it lazily (refcount + conditional
// refresh), refresh() refreshes it. The consumers are the
// IVP_Mindist_Minimize_Solver handlers (ivp_collision/ivp_mindist_minimize.cpp).
// ============================================================================

// The slot's transform extrapolated to the environment's
// current time. DTime = ((now.base - psi.base) + now.offset) - psi.offset on
// the x87 stack. DTime equal to 0 or unordered copies the core's quaternion and
// position; otherwise the quaternion is interpolated with Alpha =
// float(DTime * IDeltaTime) and the position extrapolated with the unrounded
// DTime. Both WorldTransform.vv and Secondary get the position.
// Tails: (a) unless shift_core_f_object is zero, vv = M * shift_core_f_object + vv
// (Secondary keeps the core position); (b) with q_core_f_object, Quat =
// Quat * q_core_f_object inlined in retail's summation order, then the rows
// are rebuilt.
// Retail: 0x0634d640
void IVP_NarrowPhaseCacheSlot::refresh()
{
    IVP_Real_Object* Owner = this->Owner;
    IVP_Environment* Env = Owner->environment;
    IVP_Core* Core = Owner->core;

    const double DTime = (((double)(Env->current_time.time_base) - Core->TimeOfLastPsi.time_base)
                          + Env->current_time.time_offset) - Core->TimeOfLastPsi.time_offset;

    LastRefreshTick = Env->sim_step_count;

    if (DTime == 0.0 || std::isnan(DTime)) // equal or unordered
    {
        Quat = Core->QWorldFCore;

        WorldTransform.vv.x = Core->PosWorldFCore.x;
        WorldTransform.vv.y = Core->PosWorldFCore.y;
        WorldTransform.vv.z = Core->PosWorldFCore.z;
    }
    else
    {
        const float Alpha = (float)(DTime * Core->IDeltaTime);
        Quat.set_interpolate_quat(&Core->QWorldFCore, &Core->QWorldFCoreNext, Alpha);

        WorldTransform.vv.x = (float)(DTime * Core->DeltaWorldFCore.x + Core->PosWorldFCore.x);
        WorldTransform.vv.y = (float)(DTime * Core->DeltaWorldFCore.y + Core->PosWorldFCore.y);
        WorldTransform.vv.z = (float)(DTime * Core->DeltaWorldFCore.z + Core->PosWorldFCore.z);
    }

    Secondary.x = WorldTransform.vv.x;
    Secondary.y = WorldTransform.vv.y;
    Secondary.z = WorldTransform.vv.z;

    Quat.set_matrix(&WorldTransform);

    if ((Owner->flags & IVP_Real_Object::SHIFT_CORE_IS_ZERO_MASK) == 0) // (a)
        WorldTransform.vmult4(&Owner->shift_core_f_object, &WorldTransform.vv);

    if (Owner->q_core_f_object == nullptr) // (b)
        return;

    // Every term is read before the first store; y and x stay on the
    // FPU, z and w are spilled as floats; stores go z, w, x, y.
    IVP_U_Quat& Q = Quat;
    const IVP_U_Quat* R = Owner->q_core_f_object;
    const double Y = (((double)Q.y * R->w + (double)R->y * Q.w) + (double)Q.z * R->x) - (double)Q.x * R->z;
    const float Z = (float)((((double)R->y * Q.x + (double)Q.z * R->w) + (double)Q.w * R->z) - (double)Q.y * R->x);
    const float W = (float)((((double)Q.w * R->w - (double)Q.x * R->x) - (double)Q.y * R->y) - (double)Q.z * R->z);
    const double X = (((double)Q.x * R->w + (double)Q.y * R->z) + (double)Q.w * R->x) - (double)R->y * Q.z;
    Q.z = Z;
    Q.w = W;
    Q.x = (float)X;
    Q.y = (float)Y;
    Q.set_matrix(&WorldTransform);
}

// Advances the round-robin cursor past busy slots (RefCount != 0), evicts the
// slot's previous owner (IVP_Real_Object_Free_Cache_Object), claims it, and
// refreshes it when the owner's signed low flag byte is >= 8.
// Retail: 0x0634d530
IVP_NarrowPhaseCacheSlot* IVP_Cache_Object_Manager::get_cache_object(IVP_Real_Object* Owner)
{
    int32_t Index = next_free_index;
    IVP_NarrowPhaseCacheSlot* Slot = &cache_objects[Index];

    if (Slot->RefCount != 0)
    {
        const int32_t Mask = number_of_cache_objects - 1;
        do
        {
            Index = (Index + 1) & Mask;
            next_free_index = Index; // retail stores the cursor every iteration
            Slot = &cache_objects[Index];
        } while (Slot->RefCount != 0);
    }

    // Advance the cursor one past the slot just claimed.
    next_free_index = (number_of_cache_objects - 1) & (Index + 1);

    if (Slot->Owner != nullptr)
        IVP_Real_Object_Free_Cache_Object(Slot->Owner);

    Slot->Owner = Owner;
    Owner->cache_object = Slot;
    Slot->LastRefreshTick = 0;

    if (int8_t(Owner->flags & 0xff) >= IVP_MT_NOT_SIM)
        Slot->refresh();

    return Slot;
}

// Retail: 0x06353510
IVP_NarrowPhaseCacheSlot* IVP_Real_Object::ResolveNarrowPhaseCacheSlot()
{
    if (cache_object == nullptr)
        cache_object = environment->cache_object_manager->get_cache_object(this);

    IVP_NarrowPhaseCacheSlot* Slot = cache_object;
    ++Slot->RefCount;

    if (int8_t(flags & 0xff) < IVP_MT_NOT_SIM && environment->sim_step_count > Slot->LastRefreshTick)
        Slot->refresh();

    return Slot;
}

// get_cache_object_no_lock, inlined in IVP_Create_Exact_Mindists in the
// original: as ResolveNarrowPhaseCacheSlot without the refcount.
IVP_NarrowPhaseCacheSlot* IVP_Real_Object::get_cache_object_no_lock()
{
    if (cache_object == nullptr)
        cache_object = environment->cache_object_manager->get_cache_object(this);

    IVP_NarrowPhaseCacheSlot* Slot = cache_object;
    if (int8_t(flags & 0xff) < IVP_MT_NOT_SIM && environment->sim_step_count > Slot->LastRefreshTick)
        Slot->refresh();

    return Slot;
}

// The matching decrement for ResolveNarrowPhaseCacheSlot. The original has no
// function for it: the narrow-phase handlers decrement inline at their end,
// and ivp_mindist_minimize.cpp writes it inline too.
void IVP_Real_Object::ReleaseNarrowPhaseCacheSlot(IVP_NarrowPhaseCacheSlot* Slot)
{
    --Slot->RefCount;
}

// The four slot transforms below are the original's own out-of-line copies of
// the IVP_U_Matrix operations (vimult4, vmult4, vimult, vmult) on the slot's
// WorldTransform, the same x87 sequence.

// Out = M^T * (in - vv).
// Retail: 0x0634d860
void IVP_NarrowPhaseCacheSlot::transform_world_to_slot_space(const IVP_U_Point* WorldPos,
                                                             IVP_U_Point* OutLocalPos)
{
    WorldTransform.vimult4(WorldPos, OutLocalPos);
}

// Out = M * in. Alias-safe; Leave_PK calls it in place.
// Retail: 0x0634d9d0
void IVP_NarrowPhaseCacheSlot::rotate_slot_to_world_space(const IVP_U_Point* LocalDir,
                                                          IVP_U_Point* OutWorldDir)
{
    WorldTransform.vmult(LocalDir, OutWorldDir);
}

// Out = M^T * in. Alias-safe (called in place).
// Retail: 0x0634d970
void IVP_NarrowPhaseCacheSlot::rotate_world_to_slot_space(const IVP_U_Point* WorldDir,
                                                          IVP_U_Point* OutLocalDir)
{
    WorldTransform.vimult(WorldDir, OutLocalDir);
}

// Out = M * in + vv.
// Retail: 0x0634d8d0
void IVP_NarrowPhaseCacheSlot::transform_slot_to_world_space(const IVP_U_Point* LocalPos,
                                                             IVP_U_Point* OutWorldPos)
{
    WorldTransform.vmult4(LocalPos, OutWorldPos);
}

// Sets the core's movement state to 0x21 (low bits) around a
// RecheckOvElement, then puts the old low byte back under the current upper
// bits. The core calls it per object.
// Retail: 0x063454e0
void IVP_Real_Object::recheck_ov_element_as_moving()
{
    IVP_Core* const CoreBefore = core;
    const uint32_t OldState = CoreBefore->MovementState;
    CoreBefore->MovementState = (OldState & 0xFFFFFF21u) | 0x21u;
    core->Environment->mindist_manager->RecheckOvElement(this);
    IVP_Core* const CoreAfter = core;
    const uint32_t CurrentState = CoreAfter->MovementState;
    CoreAfter->MovementState = ((CurrentState ^ OldState) & 0xFFu) ^ CurrentState;
}

// ============================================================================
// Contact points, collision detection and phantoms.
// ============================================================================

// mindist_list heads this object's contact-point records, threaded through
// the record's per-object node (Synapse1 or Synapse2); each node holds the
// int16 distance back to its record. The head is re-read each pass because
// RemoveDistFromSystem unlinks the record.
// Retail: 0x06345550
void IVP_Real_Object::unlink_contact_points(bool bSilently)
{
    for (;;)
    {
        IVP_Synapse_Friction* const Node = mindist_list;
        if (Node == nullptr)
        {
            break;
        }
        IVP_Contact_Point* const Record = Node->get_contact_point();
        IVP_ListManager* const FrictionSystem = Record->ListManagerOwner;
        IVP_Core* const Core2 = Record->Synapse2.l_obj->friction_core;

        // Not silent: wake both cores, Synapse1.l_obj's first.
        if (!bSilently)
        {
            Record->Synapse1.l_obj->friction_core->wake_or_ensure_simulation();
            Core2->wake_or_ensure_simulation();
        }

        FrictionSystem->RemoveDistFromSystem(Record);

        // An emptied friction system is deleted.
        if (FrictionSystem->CtxListCount == 0)
        {
            delete FrictionSystem;
        }
    }
}

// Retail: 0x06344d50
void IVP_Real_Object::enable_collision_detection(bool bEnable)
{
    if (bEnable)
    {
        if ((flags & COLLISION_DETECTION_MASK) != 0)
        {
            return;
        }
        environment->mindist_manager->RebuildOvElement(this);
        flags = (flags & ~COLLISION_DETECTION_MASK) | COLLISION_DETECTION_TRUE; // re-read after the call
        return;
    }

    // Off: the OV element goes, collision_detection_enabled is cleared, the
    // pointer is nulled and the contact points are unlinked silently.
    if ((flags & COLLISION_DETECTION_MASK) == 0)
    {
        return;
    }
    if (ov_element != nullptr)
    {
        delete ov_element;
    }
    flags &= ~COLLISION_DETECTION_MASK;
    ov_element = nullptr;
    unlink_contact_points(true);
}

// The old phantom goes first and controller_phantom is nulled before the new
// phantom is allocated; a failed allocation stores null.
// Retail: 0x06345f10
IVP_Controller_Phantom* IVP_Real_Object::convert_to_phantom(const IVP_Template_Phantom* Template)
{
    delete controller_phantom;
    controller_phantom = nullptr;
    IVP_Controller_Phantom* const Phantom = new IVP_Controller_Phantom(this, Template);
    controller_phantom = Phantom;
    return Phantom;
}

// Retail: 0x06345eb0
int32_t IVP_Real_Object::convert_phantom_to_object()
{
    // collision_detection_enabled taken first, sign-extended: 0x100 -> 1, 0x200 -> -2, 0x300 -> -1.
    const int32_t CollisionBits = static_cast<int32_t>(flags << 22) >> 30;

    enable_collision_detection(false);

    delete controller_phantom;
    controller_phantom = nullptr;

    if (static_cast<uint8_t>(flags) == IVP_MT_STATIC_PHANTOM)
    {
        flags = WithMovementState(flags, IVP_MT_STATIC);
    }

    // Only the exact value 1 re-enables.
    if (CollisionBits == 1)
    {
        enable_collision_detection(true);
    }
    return 1;
}

// The mindist manager is read once; each next link is read
// before the call.
// Retail: 0x063454b0
void IVP_Real_Object::recalc_exact_mindists()
{
    IVP_Mindist_Manager* const MindistManager = environment->mindist_manager;
    IVP_Synapse_Real* Synapse = synapse_list_head;
    while (Synapse != nullptr)
    {
        IVP_Synapse_Real* const Next = Synapse->next;
        MindistManager->recalc_exact_mindist(Synapse->get_mindist());
        Synapse = Next;
    }
}

// Next link read before the calls; the mindist manager is
// re-read for every mindist that moves.
// Retail: 0x06345460
void IVP_Real_Object::recalc_invalid_mindists()
{
    IVP_Synapse_Real* Synapse = invalid_synapse_list_head;
    while (Synapse != nullptr)
    {
        IVP_Synapse_Real* const Next = Synapse->next;
        IVP_Ledge_Mindist* const Mindist = Synapse->get_mindist();
        Mindist->recalc_mindist(); // result unused
        if ((Mindist->StateFlags & IVP_Mindist_Base::RECALC_RESULT_MASK) != IVP_Mindist_Base::RECALC_RESULT_INTRUSION)
        {
            IVP_Mindist_Manager* const MindistManager = environment->mindist_manager;
            MindistManager->remove_invalid_mindist(Mindist);
            MindistManager->insert_exact_mindist_no_recalc(Mindist);
        }
        Synapse = Next;
    }
}

// Sole caller: ~IVP_Real_Object.
// Retail: 0x063455c0
void IVP_Real_Object::TeardownMindistListenersAndCandidates()
{
    // Drain the anchors. Each anchor's handler is expected to unlink itself;
    // a head that did not change hits IVP_CoreTrap, after which the loop goes
    // on.
    {
        IVP_Anchor* PreviousHead = nullptr;
        for (;;)
        {
            IVP_Anchor* Head = anchors;
            if (Head == nullptr)
                break;

            IVP_Anchor_ObjectDeletedEvent(Head, this);

            if (Head == PreviousHead)
            {
                IVP_CoreTrap();
            }
            PreviousHead = Head;
        }
    }

    unlink_contact_points(true);

    // Delete the head synapse's mindist until the synapse list is empty; its
    // destructor unlinks both synapses. A zero mindist address loops back.
    for (;;)
    {
        IVP_Synapse_Real* const Head = synapse_list_head;
        if (Head == nullptr)
            break;

        IVP_Ledge_Mindist* const Mindist = Head->get_mindist();
        if (Mindist == nullptr)
            continue;

        delete Mindist;
    }
}

// The hull manager destructor and ~IVP_Object follow.
// Retail: 0x06345300
IVP_Real_Object::~IVP_Real_Object()
{
    // The phantom.
    IVP_Controller_Phantom* const Phantom = controller_phantom;
    if (Phantom != nullptr)
    {
        delete Phantom;
    }
    controller_phantom = nullptr;

    hull_manager.WalkActiveEntries();

    TeardownMindistListenersAndCandidates();

    // The object listeners, with a stack {environment, this}.
    {
        IVP_Environment_Object_Notify_Event Event;
        Event.Env = environment;
        Event.Object = this;
        environment->fire_event_object_deleted(&Event);
    }

    if ((flags & COLLISION_LISTENER_EXISTS) != 0)
    {
        environment->cluster_manager->fire_event_collision_object_deleted(this);
    }

    // A fresh stack {environment, this}.
    if ((flags & OBJECT_LISTENER_EXISTS) != 0)
    {
        IVP_Environment_Object_Notify_Event Event;
        Event.Env = environment;
        Event.Object = this;
        environment->cluster_manager->fire_event_object_deleted(&Event);
    }

    core->Environment->cluster_manager->remove_object(this);

    if (cache_object != nullptr)
    {
        IVP_Real_Object_Free_Cache_Object(this);
    }

    // remove_object on core, then on original_core unless it is core, then on
    // friction_core unless it is either. No null tests.
    core->remove_object(this);
    if (original_core != core)
    {
        original_core->remove_object(this);
    }
    if (friction_core != original_core && friction_core != core)
    {
        friction_core->remove_object(this);
    }

    ::operator delete(q_core_f_object);
    q_core_f_object = nullptr;
}

// ============================================================================
// IVP_Real_Object::get_m_world_f_object_at_transform
// ============================================================================
// Retail: 0x06345850
void IVP_Real_Object::get_m_world_f_object_at_transform(IVP_Time Time, IVP_U_Matrix* OutMatrix)
{
    IVP_Core* CorePtr = core;

    // DTime stays on the FPU; only Alpha = DTime * IDeltaTime is rounded.
    const float Alpha = (float)(((((double)Time.time_base - CorePtr->TimeOfLastPsi.time_base) + Time.time_offset) -
                                 CorePtr->TimeOfLastPsi.time_offset) * CorePtr->IDeltaTime);
    IVP_U_Quat InterpQuat;
    InterpQuat.set_interpolate_quat(&CorePtr->QWorldFCore, &CorePtr->QWorldFCoreNext, Alpha);

    // DTime recomputed; each vv component rounded once; stores go z, x, y.
    const double DTime = (((double)Time.time_base - CorePtr->TimeOfLastPsi.time_base) + Time.time_offset) -
                         CorePtr->TimeOfLastPsi.time_offset;
    const double PosY = DTime * CorePtr->DeltaWorldFCore.y + CorePtr->PosWorldFCore.y;
    const float PosZ = (float)(DTime * CorePtr->DeltaWorldFCore.z + CorePtr->PosWorldFCore.z);
    const double PosX = DTime * CorePtr->DeltaWorldFCore.x + CorePtr->PosWorldFCore.x;
    OutMatrix->vv.z = PosZ;
    OutMatrix->vv.x = (float)PosX;
    OutMatrix->vv.y = (float)PosY;

    InterpQuat.set_matrix(OutMatrix);

    if ((flags & SHIFT_CORE_IS_ZERO_MASK) == 0)
    {
        OutMatrix->vmult4(&shift_core_f_object, &OutMatrix->vv);
    }

    // InterpQuat * q_core_f_object inlined with its own summation order (not
    // set_mult_quat's); y and x stay on the FPU, z and w are spilled;
    // stores go z, w, x, y; then the rows are rebuilt.
    if (q_core_f_object == nullptr)
        return;

    const IVP_U_Quat* Q2 = q_core_f_object;
    const double Ry = (((double)InterpQuat.z * Q2->x + (double)InterpQuat.y * Q2->w) +
                       (double)InterpQuat.w * Q2->y) -
                      (double)InterpQuat.x * Q2->z;
    const float Rz = (float)((((double)InterpQuat.w * Q2->z + (double)InterpQuat.z * Q2->w) +
                              (double)InterpQuat.x * Q2->y) -
                             (double)InterpQuat.y * Q2->x);
    const float Rw = (float)((((double)InterpQuat.w * Q2->w - (double)InterpQuat.x * Q2->x) -
                              (double)InterpQuat.y * Q2->y) -
                             (double)InterpQuat.z * Q2->z);
    const double Rx = (((double)InterpQuat.y * Q2->z + (double)InterpQuat.w * Q2->x) +
                       (double)InterpQuat.x * Q2->w) -
                      (double)InterpQuat.z * Q2->y;
    InterpQuat.z = Rz;
    InterpQuat.w = Rw;
    InterpQuat.x = (float)Rx;
    InterpQuat.y = (float)Ry;
    InterpQuat.set_matrix(OutMatrix);
}

// ============================================================================
// get_m_world_f_object_at_transform at the environment's
// current time. environment is read without a test.
// ============================================================================
// Retail: 0x063456f0
void IVP_Real_Object::get_m_world_f_object_AT(IVP_U_Matrix* OutMatrix)
{
    get_m_world_f_object_at_transform(environment->current_time, OutMatrix);
}

// ============================================================================
// IVP_Real_Object::calc_at_time. The same interpolation as
// get_m_world_f_object_at_transform, with orientation and position returned
// separately.
// ============================================================================
// Retail: 0x063459c0
void IVP_Real_Object::calc_at_time(IVP_Time Time, IVP_U_Quat* OutQuat, IVP_U_Point* OutPosition)
{
    IVP_Core* CorePtr = core;

    const float Alpha = (float)(((((double)Time.time_base - CorePtr->TimeOfLastPsi.time_base) + Time.time_offset) -
                                 CorePtr->TimeOfLastPsi.time_offset) * CorePtr->IDeltaTime);
    OutQuat->set_interpolate_quat(&CorePtr->QWorldFCore, &CorePtr->QWorldFCoreNext, Alpha);

    // Stores go z, x, y.
    const double DTime = (((double)Time.time_base - CorePtr->TimeOfLastPsi.time_base) + Time.time_offset) -
                         CorePtr->TimeOfLastPsi.time_offset;
    const double PosY = DTime * CorePtr->DeltaWorldFCore.y + CorePtr->PosWorldFCore.y;
    const float PosZ = (float)(DTime * CorePtr->DeltaWorldFCore.z + CorePtr->PosWorldFCore.z);
    const double PosX = DTime * CorePtr->DeltaWorldFCore.x + CorePtr->PosWorldFCore.x;
    OutPosition->z = PosZ;
    OutPosition->x = (float)PosX;
    OutPosition->y = (float)PosY;

    // A stack matrix (rows from OutQuat, vv = the position just written) maps
    // shift_core_f_object into OutPosition.
    if ((flags & SHIFT_CORE_IS_ZERO_MASK) == 0)
    {
        IVP_U_Matrix TempMatrix;
        OutQuat->set_matrix(&TempMatrix);
        TempMatrix.vv.set(OutPosition);
        TempMatrix.vmult4(&shift_core_f_object, OutPosition);
    }

    // OutQuat * q_core_f_object inlined with its own summation order; every
    // read precedes the first store; stores go z, w, x, y.
    if (q_core_f_object == nullptr)
        return;

    const IVP_U_Quat* Q2 = q_core_f_object;
    const double Ry = (((double)OutQuat->w * Q2->y + (double)OutQuat->z * Q2->x) +
                       (double)OutQuat->y * Q2->w) -
                      (double)OutQuat->x * Q2->z;
    const float Rz = (float)((((double)OutQuat->w * Q2->z + (double)Q2->w * OutQuat->z) +
                              (double)Q2->y * OutQuat->x) -
                             (double)OutQuat->y * Q2->x);
    const float Rw = (float)((((double)OutQuat->w * Q2->w - (double)OutQuat->x * Q2->x) -
                              (double)Q2->y * OutQuat->y) -
                             (double)OutQuat->z * Q2->z);
    const double Rx = (((double)OutQuat->x * Q2->w + (double)OutQuat->y * Q2->z) +
                       (double)OutQuat->w * Q2->x) -
                      (double)Q2->y * OutQuat->z;
    OutQuat->z = Rz;
    OutQuat->w = Rw;
    OutQuat->x = (float)Rx;
    OutQuat->y = (float)Ry;
}

// ============================================================================
// calc_at_time at the environment's current time. environment
// is read without a test.
// ============================================================================
// Retail: 0x06345710
void IVP_Real_Object::calc_at_time_AT(IVP_U_Quat* OutQuat, IVP_U_Point* OutPosition)
{
    calc_at_time(environment->current_time, OutQuat, OutPosition);
}

// ============================================================================
// IVP_Real_Object::EnsureInSimulation. Movement byte 8 enqueues friction_core
// (add_revive_core); anything else updates core's time of last motion. No
// pointer is tested. Callers: the three async_ methods below, PhySys and the
// core.
// ============================================================================
// Retail: 0x06346170
void IVP_Real_Object::EnsureInSimulation()
{
    if (static_cast<uint8_t>(flags) == 8)
    {
        environment->add_revive_core(friction_core);
        return;
    }
    core->update_time_of_last_motion();
}

// ============================================================================
// The IVP_Real_Object methods PhySys calls. None tests a pointer, as in retail.
// ============================================================================

// Retail: 0x06344d30
void IVP_Real_Object::change_mass(float NewMass)
{
    core->set_mass(NewMass);
}

// Uses the CORE's environment, not this->environment.
// Retail: 0x06345530
void IVP_Real_Object::recheck_collision_filter()
{
    if (ov_element == nullptr)
    {
        return;
    }
    core->Environment->mindist_manager->RecheckOvElement(this);
}

// Plain float copies of core->MWorldFCore.vv; Out->hesse is not
// written.
// Retail: 0x06345e60
void IVP_Real_Object::get_core_position_ws(IVP_U_Point* Out) const
{
    const IVP_U_Point& Position = core->MWorldFCore.vv;
    Out->k[0] = Position.k[0];
    Out->k[1] = Position.k[1];
    Out->k[2] = Position.k[2];
}

// Retail: 0x06345ea0
float IVP_Real_Object::get_upper_limit_radius() const
{
    return core->UpperLimitRadius;
}

// Core is re-read after EnsureInSimulation; stores go z, x, y.
// Retail: 0x06346080
void IVP_Real_Object::async_add_speed_object_ws(const IVP_U_Point* SpeedWs)
{
    EnsureInSimulation();
    IVP_Core* const Core = core;
    float const Y = SpeedWs->k[1] + Core->SpeedChange.y;
    float const Z = SpeedWs->k[2] + Core->SpeedChange.z;
    float const X = Core->SpeedChange.x + SpeedWs->k[0];
    Core->SpeedChange.z = Z;
    Core->SpeedChange.x = X;
    Core->SpeedChange.y = Y;
}

// The same shape on core->RotSpeedChange.
// Retail: 0x063460c0
void IVP_Real_Object::async_add_rot_speed_object_cs(const IVP_U_Point* RotSpeedCs)
{
    EnsureInSimulation();
    IVP_Core* const Core = core;
    float const Y = RotSpeedCs->k[1] + Core->RotSpeedChange.y;
    float const Z = RotSpeedCs->k[2] + Core->RotSpeedChange.z;
    float const X = Core->RotSpeedChange.x + RotSpeedCs->k[0];
    Core->RotSpeedChange.z = Z;
    Core->RotSpeedChange.x = X;
    Core->RotSpeedChange.y = Y;
}

// The core's transform at the current time (calc_interpolated_transform),
// position and impulse into core space (vimult4 / IVP_U_Matrix3::vimult), then
// apply_impulse_at_point.
// Retail: 0x06346100
void IVP_Real_Object::async_push_object_ws(const IVP_U_Point* PositionWs, const IVP_U_Point* ImpulseWs)
{
    EnsureInSimulation();
    IVP_Core* const Core = core;

    IVP_U_Matrix Matrix;
    Core->calc_interpolated_transform(environment->current_time.time_base,
                                      environment->current_time.time_offset, &Matrix);

    IVP_U_Point PositionCs;
    Matrix.vimult4(PositionWs, &PositionCs);

    IVP_U_Point ImpulseCs;
    Matrix.vimult(ImpulseWs, &ImpulseCs);

    Core->apply_impulse_at_point(reinterpret_cast<const Vector*>(&PositionCs),
                                 reinterpret_cast<const Vector*>(&ImpulseCs),
                                 reinterpret_cast<const Vector*>(ImpulseWs));
}

// Movement byte 8 calls IVP_Simulation_Unit::revive_if_sleeping on
// friction_core's sim unit with its environment, which
// IVP_Core::revive_sleeping_core models. Callers: ensure_in_simulation,
// IVP_Merge_Object_Into_Core.
// Retail: 0x063450e0
void IVP_Real_Object::ReviveFrictionCoreIfSleeping()
{
    if ((flags & 0xFF) == IVP_MT_NOT_SIM)
    {
        friction_core->revive_sleeping_core();
    }
}

// ============================================================================
// IVP_Real_Object::ApplyLocalCsys. NewLocalCsys is the object's frame
// expressed in its core's frame (an IVP_U_Matrix). Its inverse ("core from
// object") gives shift_core_f_object (translation) and q_core_f_object
// (rotation). The original tests the pre-inversion diagonal for the identity
// fast path; the transpose of an exact identity is identical, so that is
// equivalent.
// ============================================================================
// Retail: 0x06344de0
void IVP_Real_Object::ApplyLocalCsys(const IVP_U_Matrix* NewLocalCsys)
{
    // Retail runs the (empty) Csys ctor over this stack area first; it is
    // only scratch for set_inverse.
    IVP_U_Matrix CoreFObject; // inverse(NewLocalCsys)
    CoreFObject.set_inverse(NewLocalCsys);

    // Every anchor's core-space point is rebuilt from its object-space point.
    for (IVP_Anchor* Anchor = anchors; Anchor != nullptr; Anchor = Anchor->anchor_next_in_object)
    {
        CoreFObject.vmult4(&Anchor->object_pos, &Anchor->core_pos);
    }

    // shift_core_f_object = CoreFObject.vv, or exactly zero (plus
    // SHIFT_CORE_IS_ZERO_TRUE) when its squared length is below 9e-6f or NaN.
    const float ShiftEpsilon = BitsToFloat(0x3716feb5);
    const double ShiftQuadLen = ((double)CoreFObject.vv.k[2] * CoreFObject.vv.k[2]
                               + (double)CoreFObject.vv.k[1] * CoreFObject.vv.k[1])
                              + (double)CoreFObject.vv.k[0] * CoreFObject.vv.k[0];
    if (!(ShiftQuadLen >= ShiftEpsilon))
    {
        flags = (flags & ~SHIFT_CORE_IS_ZERO_MASK) | SHIFT_CORE_IS_ZERO_TRUE;
        shift_core_f_object.x = 0.0f;
        shift_core_f_object.y = 0.0f;
        shift_core_f_object.z = 0.0f;
    }
    else
    {
        shift_core_f_object.x = CoreFObject.vv.k[0];
        shift_core_f_object.y = CoreFObject.vv.k[1];
        shift_core_f_object.z = CoreFObject.vv.k[2];
        flags &= ~SHIFT_CORE_IS_ZERO_MASK;
    }

    // q_core_f_object is freed when the diagonal is exactly 1.0f (each test
    // passes on equal OR unordered, so a NaN diagonal counts as identity);
    // otherwise rebuilt from the inverse's rotation and normalized.
    const float IdentitySentinel = BitsToFloat(0x3f800000); // exact 1.0f
    if (!(NewLocalCsys->rows[0].k[0] < IdentitySentinel) && !(NewLocalCsys->rows[0].k[0] > IdentitySentinel) &&
        !(NewLocalCsys->rows[1].k[1] < IdentitySentinel) && !(NewLocalCsys->rows[1].k[1] > IdentitySentinel) &&
        !(NewLocalCsys->rows[2].k[2] < IdentitySentinel) && !(NewLocalCsys->rows[2].k[2] > IdentitySentinel))
    {
        ::operator delete(q_core_f_object);
        q_core_f_object = nullptr;
    }
    else
    {
        if (q_core_f_object == nullptr)
            q_core_f_object = static_cast<IVP_U_Quat*>(::operator new(sizeof(IVP_U_Quat)));
        q_core_f_object->set_from_matrix(&CoreFObject); // the inverse's rotation
        q_core_f_object->normize();
    }

    // Invalidate the narrow-phase cache slot, if any.
    if (cache_object != nullptr)
    {
        IVP_Real_Object_Free_Cache_Object(this);
    }
}

// Retail: 0x06344f10
void IVP_Real_Object::SetLocalCsysFromQuatAndPosition(const IVP_U_Quat* Orientation, const IVP_U_Point* Position)
{
    IVP_U_Matrix LocalCsys;
    Orientation->set_matrix(&LocalCsys); // rows only

    LocalCsys.vv.x = Position->x;
    LocalCsys.vv.y = Position->y;
    LocalCsys.vv.z = Position->z;

    ApplyLocalCsys(&LocalCsys);
}

// ============================================================================
// IVP_SurfaceManager / IVP_SurfaceManager_Default (see
// ivp_surface_manager.h). Bodies where the original crashes on purpose call
// IVP_CoreTrap.
// ============================================================================

// Helpers local to this file.
namespace
{
    // The append get_all_ledges_within_radius and get_all_terminal_ledges
    // open-code: count >= capacity (signed) grows through grow(), then
    // elems[count++] = Element. No null tests.
    void IVP_SurfaceManagerOutListAppend(IVP_SurfaceManager_OutList* OutList, IVP_Compact_Ledge* Element)
    {
        if (OutList->Count >= OutList->Capacity)
            OutList->grow();

        OutList->Elems[OutList->Count] = Element;
        ++OutList->Count;
    }
} // namespace

// Only reinstalls the base vptr.
// Retail: 0x0635d440
IVP_SurfaceManager::~IVP_SurfaceManager()
{
}

// add_reference_to_ledge and remove_reference_to_ledge: empty base defaults
// the derived class inherits. The original's linker folds both, with every
// other empty one-argument member function, into one bare "ret 4".
// Retail: 0x062ed730
void IVP_SurfaceManager::add_reference_to_ledge(IVP_Compact_Ledge* /*Param1*/)
{
}

// Retail: 0x062ed730
void IVP_SurfaceManager::remove_reference_to_ledge(IVP_Compact_Ledge* /*Param1*/)
{
}

// Allocates the 0x20-byte block 16-byte aligned (ivp_malloc_aligned) and
// zero-fills it, with no null test.
// Retail: 0x06362370
IVP_SurfaceManager_Default::IVP_SurfaceManager_Default()
{
    GeometryBlock = ivp_malloc_aligned(kIVPSurfaceManagerGeometryBlockSize,
                                       kIVPSurfaceManagerGeometryBlockAlign);
    std::memset(GeometryBlock, 0, kIVPSurfaceManagerGeometryBlockSize);
}

// Retail: 0x063624e0
IVP_SurfaceManager_Default::~IVP_SurfaceManager_Default()
{
    if (GeometryBlock != nullptr)
    {
        ivp_free_aligned(GeometryBlock);
        GeometryBlock = nullptr;
    }
}

// Returns the dword at this+4; the original's linker folds it with every
// other getter of that shape.
// Retail: 0x062d1ad0
IVP_Compact_Ledge* IVP_SurfaceManager_Default::get_single_convex()
{
    return static_cast<IVP_Compact_Ledge*>(GeometryBlock);
}

// Zeroes three floats and returns the pointer. Used by
// IVP_Real_Object::init_core_rest_state_and_damping when there is no centre-of-mass override.
// Retail: 0x063623d0
float* IVP_SurfaceManager_Default::get_mass_center(float* OutVec3)
{
    OutVec3[0] = 0.0f;
    OutVec3[1] = 0.0f;
    OutVec3[2] = 0.0f;
    return OutVec3;
}

// Traps.
// Retail: 0x063623f0
void IVP_SurfaceManager_Default::get_radius_and_radius_dev_to_given_center(void* /*Param1*/, float* /*Param2*/, float* /*Param3*/)
{
    IVP_CoreTrap();
}

// Traps; the original shares this body with several unrelated classes.
// Retail: 0x0634dc00
void IVP_SurfaceManager_Default::get_rotation_inertia(void* /*Param1*/)
{
    IVP_CoreTrap();
}

// Both squares stay on the x87 stack; the append is
// skipped on less OR unordered. The element appended is this manager's own
// GeometryBlock.
// Retail: 0x06362400
void IVP_SurfaceManager_Default::get_all_ledges_within_radius(const float* Center3, float Radius,
                                                           void* /*Param3*/, void* /*Param4*/,
                                                           void* /*Param5*/,
                                                           IVP_SurfaceManager_OutList* OutList)
{
    const double DistanceSq = ((double)(Center3[0]) * Center3[0] +
                               (double)(Center3[1]) * Center3[1]) +
                              (double)(Center3[2]) * Center3[2];
    const double RadiusSq = (double)(Radius) * Radius;
    if (!(RadiusSq >= DistanceSq))
        return;

    IVP_SurfaceManagerOutListAppend(OutList, static_cast<IVP_Compact_Ledge*>(GeometryBlock));
}

// The original traps first and then still appends, so the method is
// effectively dead. Both halves are kept, in order.
// Retail: 0x06362460
void IVP_SurfaceManager_Default::get_all_terminal_ledges(IVP_SurfaceManager_OutList* OutList)
{
    IVP_CoreTrap();
    IVP_SurfaceManagerOutListAppend(OutList, static_cast<IVP_Compact_Ledge*>(GeometryBlock));
}

// Traps.
// Retail: 0x063624a0
void IVP_SurfaceManager_Default::insert_all_ledges_hitting_ray(IVP_Ray_Solver* /*Param1*/, IVP_Real_Object* /*Param2*/)
{
    IVP_CoreTrap();
}

// Retail: 0x063624b0
int32_t IVP_SurfaceManager_Default::get_type()
{
    return 1;
}

// The module's single default surface manager, built by a static initializer
// and destroyed at exit, as in the original. See ivp_surface_manager.h for the
// class and its owned block.
IVP_SurfaceManager_Default g_IVP_DefaultSurfaceManager;

// ============================================================================
// The two IVP_Real_Object leaves, IVP_Polygon (IVP_POLYGON) and IVP_Ball
// (IVP_BALL); see ivp_real_object.h. Both constructors: base constructor,
// object_type, extra_radius, then
// IVP_Real_Object::init_core_rest_state_and_damping with
// (Father->environment, Parms), then fire_event_object_created with a stack
// IVP_Environment_Object_Notify_Event {Core->Environment, this}. No null
// tests.
// ============================================================================

// Retail: 0x06362280
IVP_Polygon::IVP_Polygon(IVP_Cluster* Father, IVP_SurfaceManager* SurfaceManager,
                         const IVP_RealObjectConstructionTemplate* Parms,
                         const IVP_U_Quat* InitialOrientationOrNull,
                         const IVP_U_Point* InitialPosition)
    : IVP_Real_Object(Father, SurfaceManager, Parms, InitialOrientationOrNull, InitialPosition)
{
    object_type = IVP_POLYGON;

    // A plain dword copy (IVP_Ball adds its radius).
    extra_radius = Parms->ExtraRadius;

    init_core_rest_state_and_damping(Father->environment, Parms);

    IVP_Environment_Object_Notify_Event Event;
    Event.Env = core->Environment;
    Event.Object = this;
    core->Environment->fire_event_object_created(&Event);
}

// Retail: 0x06362570
IVP_Ball::IVP_Ball(IVP_Cluster* Father, const float* Radius,
                   const IVP_RealObjectConstructionTemplate* Parms,
                   const IVP_U_Quat* InitialOrientationOrNull,
                   const IVP_U_Point* InitialPosition)
    // Retail passes a null surface manager to the base ctor and overwrites the
    // field below.
    : IVP_Real_Object(Father, nullptr, Parms, InitialOrientationOrNull, InitialPosition)
{
    object_type = IVP_BALL;

    // The only user of the module's default surface manager in Common.dll.
    surface_manager = &g_IVP_DefaultSurfaceManager;

    // A real float addition (IVP_Polygon copies).
    extra_radius = Parms->ExtraRadius + *Radius;

    init_core_rest_state_and_damping(Father->environment, Parms);

    IVP_Environment_Object_Notify_Event Event;
    Event.Env = core->Environment;
    Event.Object = this;
    core->Environment->fire_event_object_created(&Event);
}

// ============================================================================
// The mass-properties and rest-state step of real-object construction.
// Callers: IVP_Polygon, IVP_Ball and IVP_Split_Object_From_Core; each passes
// the object's environment and the construction template.
//
// object_type (IVP_POLYGON or IVP_BALL, anything else traps) selects:
//   * UpperLimitRadius / MaxSurfaceDeviation addends: 0 / 0 for a ball; for a
//     polygon, surface_manager->get_radius_and_radius_dev_to_given_center with
//     &LocalCsys.vv as the centre (so LocalCsys must be built first, as in the
//     original).
//   * the scaled rotation inertia: a polygon's
//     surface_manager->get_rotation_inertia, or a ball's isotropic r*r*0.4f
//     (the solid-sphere 2/5) with r the radius just stored as
//     UpperLimitRadius. object_type is read once for both switches.
// ============================================================================
// Retail: 0x06345b20
void IVP_Real_Object::init_core_rest_state_and_damping(IVP_Environment* Environment,
                                                       const IVP_RealObjectConstructionTemplate* Template)
{
    IVP_U_Matrix LocalCsys;
    const int32_t ObjectType = object_type;

    // Rotation: identity, applied by set_matrix after the translation is
    // fetched. set_matrix writes the three rows only.
    IVP_U_Quat IdentityLocalQuat{0.0f, 0.0f, 0.0f, 1.0f};

    // Translation: Template->OptionalComOverride's vv triple when present,
    // else surface_manager->get_mass_center (three floats).
    if (Template->OptionalComOverride != nullptr)
    {
        const IVP_U_Point* Override = &Template->OptionalComOverride->vv;
        LocalCsys.vv.x = Override->k[0];
        LocalCsys.vv.y = Override->k[1];
        LocalCsys.vv.z = Override->k[2];
    }
    else
    {
        surface_manager->get_mass_center(&LocalCsys.vv.k[0]);
    }
    IdentityLocalQuat.set_matrix(&LocalCsys);

    ApplyLocalCsys(&LocalCsys);

    IVP_Core* const Core = core; // loaded after the call

    // UpperLimitRadius / MaxSurfaceDeviation addends (SetRadius below).
    float SurfaceRadius = 0.0f;
    float MaxSurfaceDeviationValue = 0.0f;
    if (ObjectType == IVP_BALL)
    {
        // Both 0.0f.
    }
    else if (ObjectType == IVP_POLYGON)
    {
        // D = |Inner.center - centre|; writes D + Inner.radius to the first
        // output and D + kind * radius * 0.004f to the second. No null test on
        // surface_manager.
        surface_manager->get_radius_and_radius_dev_to_given_center(
            const_cast<IVP_U_Point*>(&LocalCsys.vv), &SurfaceRadius, &MaxSurfaceDeviationValue);
    }
    else
    {
        IVP_CoreTrap(); // then the shared tail
    }

    // The sum is rounded to float and reused below as the sphere radius.
    const float Radius = extra_radius + SurfaceRadius;
    Core->SetRadius(Radius, MaxSurfaceDeviationValue);

    // ---- mass and rotation inertia ----
    {
        // Mass below 0.003f or NaN becomes 1.0f.
        const float MassEpsilon = BitsToFloat(0x3b449ba6);
        const float MassValue = !(Template->MassInput >= MassEpsilon) ? 1.0f : Template->MassInput;

        // Both scaled shapes fill a scratch and share one tail, where x and y keep s*T unrounded before the mass multiply while z is
        // stored as a float first.
        float ScaleScratch[3];
        bool bScaled = true;
        if (Template->AutoCheckRotInertia == 0)
        {
            // Direct, unscaled copy.
            Core->RotInertia.x = Template->InertiaBoxVector.x;
            Core->RotInertia.y = Template->InertiaBoxVector.y;
            Core->RotInertia.z = Template->InertiaBoxVector.z;
            bScaled = false;
        }
        else if (ObjectType == IVP_POLYGON)
        {
            // No null test on surface_manager.
            IVP_U_Point Scratch;
            surface_manager->get_rotation_inertia(&Scratch);
            ScaleScratch[0] = Scratch.x;
            ScaleScratch[1] = Scratch.y;
            ScaleScratch[2] = Scratch.z;
        }
        else if (ObjectType == IVP_BALL)
        {
            // r*r*0.4f as one x87 product, stored to all three slots.
            const float SphereCoefficient = BitsToFloat(0x3ecccccd); // 0.4f
            const float Scratch = (float)((double)(Radius) * Radius * SphereCoefficient);
            ScaleScratch[0] = Scratch;
            ScaleScratch[1] = Scratch;
            ScaleScratch[2] = Scratch;
        }
        else
        {
            // Traps; the original then runs the tail on uninitialised values,
            // here they are zero.
            IVP_CoreTrap();
            ScaleScratch[0] = ScaleScratch[1] = ScaleScratch[2] = 0.0f;
        }

        if (bScaled)
        {
            const float ScaledZ = (float)((double)(ScaleScratch[2]) * Template->InertiaBoxVector.z);
            Core->RotInertia.x = (float)((double)(ScaleScratch[0]) * Template->InertiaBoxVector.x * MassValue);
            Core->RotInertia.y = (float)((double)(ScaleScratch[1]) * Template->InertiaBoxVector.y * MassValue);
            Core->RotInertia.z = (float)((double)(ScaledZ) * MassValue);
        }

        // A clamp factor of 0 (or NaN) skips the inertia floor.
        if (Template->RotInertiaClampFactor < 0.0f || Template->RotInertiaClampFactor > 0.0f)
        {
            // |RotInertia| times the factor stays on the FPU;
            // each component below it (ordered) is raised to it.
            const double X = Core->RotInertia.x;
            const double Y = Core->RotInertia.y;
            const double Z = Core->RotInertia.z;
            const double Threshold = std::sqrt((X * X + Y * Y) + Z * Z) * Template->RotInertiaClampFactor;

            if (Threshold > Core->RotInertia.x) Core->RotInertia.x = (float)(Threshold);
            if (Threshold > Core->RotInertia.y) Core->RotInertia.y = (float)(Threshold);
            if (Threshold > Core->RotInertia.z) Core->RotInertia.z = (float)(Threshold);
        }

        Core->Mass = MassValue;
    }

    Core->SpeedDamp = Template->SpeedDampInput;
    Core->RotSpeedDamp.x = Template->RotSpeedDampInputX;
    Core->RotSpeedDamp.y = Template->RotSpeedDampInputY;
    Core->RotSpeedDamp.z = Template->RotSpeedDampInputZ;

    // The original also inverts LocalCsys into a matrix nothing reads; no
    // other effect.

    // A freshly built body starts at rest.
    Core->RotSpeed.x = Core->RotSpeed.y = Core->RotSpeed.z = 0.0f;
    Core->Speed.x = Core->Speed.y = Core->Speed.z = 0.0f;

    // InvRotInertia / InvMass / isotropy bits / DAngularLimitFactor.
    Core->RecomputeInverseInertia();

    // With the same (pre-inversion) LocalCsys.
    Core->init_world_transform_from_local_csys(&LocalCsys);

    // ------------------------------------------------------------------
    // Time tail on the Environment argument. Alpha (next PSI minus now) stays
    // on the FPU; only Alpha > 1e-10f (ordered) uses
    // {float(Alpha), float(1.0f / Alpha)} with the unrounded Alpha, else
    // {delta_time, inv_delta_time}.
    // ------------------------------------------------------------------
    {
        float DeltaTime;
        float InvDeltaTime;
        const double Alpha = (((double)(Environment->next_psi_time_base) - Environment->current_time.time_base) +
                              Environment->next_psi_time_offset) - Environment->current_time.time_offset;
        if (Alpha > (double)(1.0e-10f))
        {
            DeltaTime = (float)(Alpha);
            InvDeltaTime = (float)(1.0 / Alpha);
        }
        else
        {
            DeltaTime = Environment->delta_time;
            InvDeltaTime = Environment->inv_delta_time;
        }

        Core->synchronize_simulation_time_snapshot(DeltaTime, InvDeltaTime);
    }
}

// ============================================================================
// IVP_RealObjectConstructionTemplate members
// ============================================================================

// Zero-fills the template, then stores the defaults in the original's order,
// _unknown_0x14 last.
// Retail: 0x063486c0
IVP_RealObjectConstructionTemplate::IVP_RealObjectConstructionTemplate()
{
    std::memset(this, 0, sizeof(IVP_RealObjectConstructionTemplate));
    MassInput = 1.0f;
    AutoCheckRotInertia = 1;
    InertiaBoxVector.x = 1.0f;
    InertiaBoxVector.y = 1.0f;
    InertiaBoxVector.z = 1.0f;
    SpeedDampInput = BitsToFloat(0x3c23d70a);
    RotInertiaClampFactor = BitsToFloat(0x3cf5c28f);
    RotSpeedDampInputX = BitsToFloat(0x3c23d70a);
    RotSpeedDampInputY = BitsToFloat(0x3c23d70a);
    RotSpeedDampInputZ = BitsToFloat(0x3c23d70a);
    std::memset(_unknown_0x14, 0, sizeof(_unknown_0x14)); // second zeroing
}

// Retail: 0x06348670
IVP_RealObjectConstructionTemplate::~IVP_RealObjectConstructionTemplate()
{
    if (LongNamePtr != nullptr)
    {
        std::free(LongNamePtr);
        LongNamePtr = nullptr;
    }
}

// A null Name stores 0 into ShortNameTag[0]. A name longer than 8 hits
// IVP_CoreTrap, as in the original; strncpy does not terminate an
// 8-character name.
// Retail: 0x06348720
void IVP_RealObjectConstructionTemplate::set_short_name(const char* Name)
{
    if (Name == nullptr)
    {
        ShortNameTag[0] = 0;
        return;
    }
    if (std::strlen(Name) > 8)
    {
        IVP_CoreTrap();
    }
    std::strncpy(ShortNameTag, Name, 8);
}

// IVP's strdup returns null for a null Name.
// Retail: 0x06348690
void IVP_RealObjectConstructionTemplate::set_long_name(const char* Name)
{
    if (LongNamePtr != nullptr)
    {
        std::free(LongNamePtr);
        LongNamePtr = nullptr;
    }
    LongNamePtr = (Name != nullptr) ? _strdup(Name) : nullptr;
}

// ============================================================================
// ensure_in_simulation, disable_simulation, recheck_mindists_of_other_cores,
// beam_object_to_new_position, core merge, core split.
// ============================================================================

// Calls ReviveFrictionCoreIfSleeping when core's movement byte is 8.
// Retail: 0x06344dc0
void IVP_Real_Object::ensure_in_simulation()
{
    if (static_cast<uint8_t>(core->MovementState & 0xffu) == IVP_MT_NOT_SIM)
        ReviveFrictionCoreIfSleeping();
}

// A fixed core returns at once; a queued core is dequeued (dequeue_core); a
// sleeping one (signed movement byte >= 8) returns. Otherwise every object's
// contact points are unlinked, the last-motion snapshot (QLastMotion /
// PosLastMotion) is taken, and TimeOfLastMotion = now - 20.0f, split by
// truncation. Then the sim unit runs rebalance_and_clear_topology_flag and
// update_motion_and_maybe_sleep(Environment).
// Retail: 0x06344fb0
void IVP_Real_Object::disable_simulation()
{
    IVP_Core* const Core = core;
    if ((Core->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0)
        return;
    if ((Core->Flags & IVP_CORE_IS_IN_WAKEUP_VEC) != 0)
        Core->Environment->dequeue_core(Core);
    if (static_cast<int8_t>(Core->MovementState & 0xffu) >= IVP_MT_NOT_SIM)
        return;

    for (int32_t Index = static_cast<int32_t>(Core->Objects.n_elems) - 1; Index >= 0; --Index)
        Core->Objects.elems[Index]->unlink_contact_points(true);

    Core->QLastMotion = Core->QWorldFCoreNext;
    Core->PosLastMotion.x = Core->PosWorldFCore.x;
    Core->PosLastMotion.y = Core->PosWorldFCore.y;
    Core->PosLastMotion.z = Core->PosWorldFCore.z;

    const IVP_Environment* const Env = Core->Environment;
    const double Now = ((double)(Env->current_time.time_base) - 20.0f) + Env->current_time.time_offset;
    const int32_t Base = static_cast<int32_t>(Now);
    Core->TimeOfLastMotion.time_base = (float)(Base);
    Core->TimeOfLastMotion.time_offset = (float)(Now - (double)(Base));

    Core->OwningSimUnit->rebalance_and_clear_topology_flag();
    Core->OwningSimUnit->update_motion_and_maybe_sleep(Core->Environment);
}

// The next synapse is read before the mindist is touched.
// Retail: 0x06344f50
void IVP_Real_Object::recheck_mindists_of_other_cores()
{
    IVP_Synapse_Real* Synapse = synapse_list_head;
    while (Synapse != nullptr)
    {
        IVP_Ledge_Mindist* const Mindist = Synapse->get_mindist();
        IVP_Synapse_Real* const Next = Synapse->next;
        if (Mindist->synapse[0].l_obj->core->MindistEventStamp != Mindist->synapse[1].l_obj->core->MindistEventStamp)
        {
            Mindist->DispatchNarrowPhaseSolve();
            if ((Mindist->StateFlags & IVP_Mindist_Base::RECALC_RESULT_MASK) == 0)
                Mindist->RescheduleCollisionEvent(0, 2);
        }
        Synapse = Next;
    }
}

// The core's pose from the object's: unless shift_core_f_object is zero,
// PosWorldFCore = M(RotationWs, PositionWs) * -shift_core_f_object; with
// q_core_f_object, QWorldFCore = RotationWs * inverse(q_core_f_object)
// (set_mult_inv_quat, in the original's term order). Then
// set_transformation.
// Retail: 0x06345f90
void IVP_Real_Object::beam_object_to_new_position(const IVP_U_Quat* RotationWs, const IVP_U_Point* PositionWs, int32_t bOptimizeForRepeatedCalls)
{
    IVP_Core* const Core = core;
    IVP_U_Quat QWorldFCore = *RotationWs;
    IVP_U_Point PosWorldFCore = *PositionWs;

    if ((flags & SHIFT_CORE_IS_ZERO_MASK) == 0)
    {
        IVP_U_Matrix MWorldFObject;
        RotationWs->set_matrix(&MWorldFObject);
        MWorldFObject.vv.x = PositionWs->x;
        MWorldFObject.vv.y = PositionWs->y;
        MWorldFObject.vv.z = PositionWs->z;
        IVP_U_Point ShiftObjectFCore;
        ShiftObjectFCore.x = -shift_core_f_object.x;
        ShiftObjectFCore.y = -shift_core_f_object.y;
        ShiftObjectFCore.z = -shift_core_f_object.z;
        MWorldFObject.vmult4(&ShiftObjectFCore, &PosWorldFCore);
    }

    if (q_core_f_object != nullptr)
        QWorldFCore.set_mult_inv_quat(RotationWs, static_cast<const IVP_U_Quat*>(q_core_f_object));

    IVP_Calc_Next_PSI_Solver Solver(Core);
    Solver.set_transformation(&QWorldFCore, &PosWorldFCore, bOptimizeForRepeatedCalls);
}

// A negative (or NaN) Distance is measured: both cores' positions
// extrapolated to the host environment's time (dt rounded to float),
// Distance = float(sqrt((dz*dz + dy*dy) + dx*dx)). When exactly one object is
// asleep it is revived. The object's pose comes from its cache slot. The host
// core's UpperLimitRadius and MaxSurfaceDeviation grow to Distance + the old
// core's value when strictly greater. Then the object moves to the host core,
// takes the host's movement byte, and is beamed to its pose
// (PhySys::BeamBodyToWorldPose).
// Retail: 0x06343700
void IVP_Merge_Object_Into_Core(IVP_Real_Object* Host, IVP_Real_Object* Object, float Distance)
{
    if (!(Distance >= 0.0f))
    {
        const IVP_Environment* const Env = Host->environment;
        const float NowBase = Env->current_time.time_base;
        const float NowOffset = Env->current_time.time_offset;

        double Position[2][3];
        IVP_Real_Object* const Objects[2] = { Host, Object };
        for (int32_t Side = 0; Side < 2; ++Side)
        {
            const IVP_Core* const Core = Objects[Side]->core;
            const float Dt = (float)((((double)(NowBase) - Core->TimeOfLastPsi.time_base) + NowOffset) - Core->TimeOfLastPsi.time_offset);
            Position[Side][0] = (float)((double)(Core->PosWorldFCore.x) + (double)(Core->DeltaWorldFCore.x) * Dt);
            Position[Side][1] = (float)((double)(Core->PosWorldFCore.y) + (double)(Core->DeltaWorldFCore.y) * Dt);
            Position[Side][2] = (float)((double)(Core->PosWorldFCore.z) + (double)(Core->DeltaWorldFCore.z) * Dt);
        }
        const double Dx = Position[0][0] - Position[1][0];
        const double Dy = Position[0][1] - Position[1][1];
        const double Dz = Position[0][2] - Position[1][2];
        Distance = (float)(std::sqrt((Dz * Dz + Dy * Dy) + Dx * Dx));
    }

    const bool bHostSimulated = static_cast<int8_t>(Host->flags & 0xffu) < IVP_MT_NOT_SIM;
    const bool bObjectSimulated = static_cast<int8_t>(Object->flags & 0xffu) < IVP_MT_NOT_SIM;
    if (bHostSimulated && !bObjectSimulated)
        Object->ReviveFrictionCoreIfSleeping();
    else if (!bHostSimulated && bObjectSimulated)
        Host->ReviveFrictionCoreIfSleeping();

    IVP_Core* const OldCore = Object->core;
    const IVP_NarrowPhaseCacheSlot* const Slot = Object->get_cache_object_no_lock();
    const IVP_U_Quat Quat = Slot->Quat;
    Vector Position;
    Position.x = Slot->WorldTransform.vv.x;
    Position.y = Slot->WorldTransform.vv.y;
    Position.z = Slot->WorldTransform.vv.z;

    IVP_Core* const NewCore = Host->core;
    const double Radius = (double)(Distance) + OldCore->UpperLimitRadius;
    if (Radius > NewCore->UpperLimitRadius)
        NewCore->UpperLimitRadius = (float)(Radius);
    const double Limit = (double)(Distance) + OldCore->MaxSurfaceDeviation;
    if (Limit > NewCore->MaxSurfaceDeviation)
        NewCore->MaxSurfaceDeviation = (float)(Limit);

    Object->unlink_contact_points(true);
    OldCore->remove_object(Object);
    Object->core = NewCore;
    Object->friction_core = NewCore;
    Object->original_core = NewCore;
    NewCore->add_object(Object);

    Object->flags = (Object->flags & ~0xffu) | (Host->flags & 0xffu);

    PhySys::BeamBodyToWorldPose(nullptr, Object, &Quat, Position);
    NewCore->refresh_contact_points();
}

// The object leaves its core (which is deleted when it held only this object)
// for a new core at its cached pose, keeping the old surface speed and
// rotation speed, then gets a fresh PSI matrix and its mindists rechecked.
// The hull manager's gradients are zeroed and AccumulatedDeltaA /
// OuterValueAtLastEdit grow by |shift_core_f_object|. DeltaPsi > 1e-10f
// (ordered) picks {DeltaPsi, 1/DeltaPsi}, else the environment's step.
// Retail: 0x06343940
void IVP_Split_Object_From_Core(IVP_Real_Object* Object, const IVP_RealObjectConstructionTemplate* Template)
{
    Object->unlink_contact_points(true);
    IVP_Environment* const Env = Object->environment;
    IVP_Core* OldCore = Object->core;

    const IVP_NarrowPhaseCacheSlot* const Slot = Object->get_cache_object_no_lock();
    IVP_U_Quat Quat = Slot->Quat;
    IVP_U_Point Position = {};
    Position.x = Slot->WorldTransform.vv.x;
    Position.y = Slot->WorldTransform.vv.y;
    Position.z = Slot->WorldTransform.vv.z;

    IVP_U_Point SurfaceSpeed = {};
    OldCore->get_surface_speed(&Position, &SurfaceSpeed);
    const float OldRotSpeedX = OldCore->RotSpeed.x;
    const float OldRotSpeedY = OldCore->RotSpeed.y;
    const float OldRotSpeedZ = OldCore->RotSpeed.z;
    const float ShiftLength = (float)(std::sqrt(
        (double)(Object->shift_core_f_object.x) * Object->shift_core_f_object.x
        + (double)(Object->shift_core_f_object.y) * Object->shift_core_f_object.y
        + (double)(Object->shift_core_f_object.z) * Object->shift_core_f_object.z));

    if (Template->ShortNameTag[0] != 0)
        std::strncpy(Object->name, Template->ShortNameTag, 8);

    // A count of at most 1 (signed) means the old core was deleted. Its movement byte is read
    // while it is still alive (see below).
    const int32_t OldObjectCount = OldCore->Objects.n_elems;
    const int8_t DeletedCoreMovement =
        OldObjectCount <= 1 ? static_cast<int8_t>(OldCore->MovementState & 0xffu) : 0;
    OldCore->remove_object(Object);
    if (OldObjectCount <= 1)
        OldCore = nullptr;
    else if (OldCore != nullptr)
        OldCore->refresh_contact_points();

    Object->flags = IVP_Real_Object::WithMovementState(Object->flags, IVP_MT_NOT_SIM);
    IVP_Core* NewCore = new IVP_Core(Object, &Quat, &Position, 0, Template->FlagsLo);
    Object->core = NewCore;
    Object->friction_core = NewCore;
    Object->original_core = NewCore;
    if (Template->Material != nullptr)
        Object->material = Template->Material;
    if (Template->ClientData != nullptr)
        Object->client_data = Template->ClientData;
    Object->extra_radius = Template->ExtraRadius;
    Object->init_core_rest_state_and_damping(Env, Template);

    // OldCore is null here when the old core held only this object; the original still
    // reads its movement byte (an access violation). Here the byte read before the core
    // was deleted is used.
    const int8_t OldMovement = OldCore != nullptr
        ? static_cast<int8_t>(OldCore->MovementState & 0xffu)
        : DeletedCoreMovement;
    if (OldMovement >= IVP_MT_NOT_SIM)
        return;

    // Object->core is re-read each time, as in retail.
    Object->core->fire_event_object_frozen();
    Object->ensure_in_simulation();
    IVP_Core* SpeedCore = Object->core;
    SpeedCore->Speed.x = SurfaceSpeed.x;
    SpeedCore->Speed.y = SurfaceSpeed.y;
    SpeedCore->Speed.z = SurfaceSpeed.z;
    SpeedCore = Object->core;
    SpeedCore->RotSpeed.x = OldRotSpeedX;
    SpeedCore->RotSpeed.y = OldRotSpeedY;
    SpeedCore->RotSpeed.z = OldRotSpeedZ;

    const float DeltaPsi = (float)((((double)(Env->next_psi_time_base) - Env->current_time.time_base) + Env->next_psi_time_offset) - Env->current_time.time_offset);
    IVP_U_Vector_Fixed<IVP_Hull_Manager, 0x80> ActiveHullManagers;

    NewCore = Object->core;
    if ((NewCore->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0)
        return;

    IVP_Hull_Manager& Hull = Object->hull_manager;
    Hull.OuterGradient = 0.0f;
    Hull.InnerGradient = 0.0f;
    const float Value = (float)((double)(ShiftLength) + Hull.AccumulatedDeltaA);
    Hull.AccumulatedDeltaA = Value;
    Hull.OuterValueAtLastEdit = Value;

    IVP_Event_Sim EventSim;
    if (DeltaPsi > 1e-10f)
    {
        EventSim.delta_time = DeltaPsi;
        EventSim.i_delta_time = (float)(1.0 / (double)(DeltaPsi));
    }
    else
    {
        EventSim.delta_time = Env->delta_time;
        EventSim.i_delta_time = Env->inv_delta_time;
    }
    EventSim.environment = Env;
    // sim_unit is not written, as in the original; calc_next_PSI_matrix reads
    // only delta_time and i_delta_time.

    IVP_Calc_Next_PSI_Solver Solver(NewCore);
    Solver.calc_next_PSI_matrix(&EventSim, &ActiveHullManagers);
    NewCore->OldSyncInfo = nullptr;
    IVP_Calc_Next_PSI_Solver::commit_all_hull_managers(Env, &ActiveHullManagers);
    Object->recalc_exact_mindists();
    Object->recheck_mindists_of_other_cores();
}
