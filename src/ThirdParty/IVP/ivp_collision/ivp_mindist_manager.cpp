// IVP_Mindist_Manager members for the mindists: detach, the insert and remove family for the
// exact, lazy and invalid lists, recalc_exact_mindist and the recalc_all family.
//
// The manager class is declared in ivp_physics/ivp_ov_element.h; its constructor, destructor and
// the object-volume re-check are in ivp_physics/ivp_ov_element.cpp.
//
// Retail: Common.dll (Ipion physics), IVP_Mindist_Manager.

#include "ivp_mindist.h"
#include "ivp_mindist_internal.h"
#include "../ivp_physics/ivp_mindist_settings.h"
#include "../ivp_physics/ivp_environment.h"
#include "../ivp_physics/ivp_ov_element.h"
#include "../ivp_physics/ivp_material.h"
#include "ivp_listmanager_topology.h"
#include "../ivp_utility/ivp_core_trap.h"
#include "../ivp_utility/ivp_signed_byte.h"
#include "Common/PhySys.h"
#include "ivp_ledge_sweep_solver.h" // the collision-time estimator dispatch layer and its drivers
#include "ivp_mindist_create.h"
#include "IVP/ivp_phantom.h"
#include "ivp_mindist_minimize.h"
#include "ivp_compact_ledge_solver.h"
#include "../ivp_physics/ivp_impact.h"
#include "ivp_compact_surface.h"
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cassert>
#include <new>
#include <type_traits>

// ---------------------------------------------------------------------------
// IVP_Mindist_Manager::DetachMindist (port name)
// ---------------------------------------------------------------------------
// The manager's full detach: cancel the mindist's queued collision
// event, unlink it from the manager's list and both synapses from their
// objects' lists, and remove it from ActiveMindists. (In
// RescheduleCollisionEvent it is followed by IVP_DistributeHullSlack, which is
// what arms the hull wakeup.) No null tests, as in the original.
// Retail: 0x0634fec0
void IVP_Mindist_Manager::DetachMindist(IVP_Ledge_Mindist* Mindist)
{
    if (Mindist->EventQueueHandle != 0xffff)
    {
        environment->sim_unit_manager->CancelEvent(Mindist->EventQueueHandle);
        Mindist->EventQueueHandle = 0xffff;
    }

    // Only a node whose ManagerPrev is null rewrites the head.
    if (Mindist->ManagerNext != nullptr)
        Mindist->ManagerNext->ManagerPrev = Mindist->ManagerPrev;
    if (Mindist->ManagerPrev != nullptr)
        Mindist->ManagerPrev->ManagerNext = Mindist->ManagerNext;
    else
        ActiveMindistHead = Mindist->ManagerNext;

    // The null-prev branch writes the head of the slot's own object.
    for (int32_t I = 0; I < 2; ++I)
    {
        IVP_Synapse_Real* const Syn = &Mindist->synapse[I];
        if (Syn->next != nullptr)
            Syn->next->prev = Syn->prev;
        if (Syn->prev != nullptr)
            Syn->prev->next = Syn->next;
        else
            Syn->l_obj->synapse_list_head = Syn->next;
    }

    // Backward scan, first (highest-index) match only, swap-with-last removal
    // (RemoveAtAndAllowSort, not RemoveElement's shift).
    for (int Index = static_cast<int>(ActiveMindists.n_elems) - 1; Index >= 0; --Index)
    {
        if (ActiveMindists.elems[Index] == Mindist)
        {
            ActiveMindists.RemoveAtAndAllowSort(Index);
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// IVP_Mindist_Manager::insert_exact_mindist
// ---------------------------------------------------------------------------
// Helpers local to this file.
namespace
{
    // Pushes a synapse onto the head of an object's synapse list
    // (synapse_list_head or invalid_synapse_list_head).
    void IVP_PushSynapseNode(IVP_Synapse_Real* Slot, IVP_Synapse_Real** Head)
    {
        IVP_Synapse_Real* OldHead = *Head;
        Slot->next = OldHead;
        if (OldHead != nullptr)
            OldHead->prev = Slot;
        Slot->prev = nullptr;
        *Head = Slot;
    }

    IVP_Synapse_Real* IVP_SynapseSlotA(IVP_Ledge_Mindist* Mindist)
    {
        return &Mindist->synapse[0];
    }

    IVP_Synapse_Real* IVP_SynapseSlotB(IVP_Ledge_Mindist* Mindist)
    {
        return &Mindist->synapse[1];
    }
} // namespace

// Retail: 0x0634e9f0
void IVP_Mindist_Manager::insert_exact_mindist(IVP_Ledge_Mindist* Mindist)
{
    Mindist->StateFlags = (Mindist->StateFlags & ~IVP_Mindist_Base::STATUS_MASK) | IVP_Mindist_Base::STATUS_EXACT;

    Mindist->ManagerNext = ActiveMindistHead;
    Mindist->ManagerPrev = nullptr;
    if (Mindist->ManagerNext != nullptr)
        Mindist->ManagerNext->ManagerPrev = Mindist;

    IVP_PushSynapseNode(IVP_SynapseSlotA(Mindist), &Mindist->synapse[0].l_obj->synapse_list_head);
    IVP_PushSynapseNode(IVP_SynapseSlotB(Mindist), &Mindist->synapse[1].l_obj->synapse_list_head);

    ActiveMindistHead = Mindist;
    Mindist->DispatchNarrowPhaseSolve();

    // Either core has an AxisLock -> also keep it in ActiveMindists.
    if (Mindist->synapse[0].l_obj->core->AxisLock != nullptr || Mindist->synapse[1].l_obj->core->AxisLock != nullptr)
        ActiveMindists.Add(Mindist);

    if ((Mindist->StateFlags & IVP_Mindist_Base::RECALC_RESULT_MASK) != 0)
    {
        Mindist->exact_mindist_went_invalid(this);
        return;
    }
    // The signed low byte of (coreB->MovementState | coreA->MovementState)
    // (ivp_signed_byte.h).
    const int32_t Movement = IVP_SignedLowByte(
        Mindist->synapse[1].l_obj->core->MovementState | Mindist->synapse[0].l_obj->core->MovementState);
    Mindist->RescheduleCollisionEvent((Movement < 0x21) ? 1 : 0, 0);
}

// ---------------------------------------------------------------------------
// IVP_Mindist_Manager::insert_lazy_mindist
//   recalc_mindist (result unused); unless invalid (any recalc_result), a
//   strictly positive SeparationGap goes straight to the exact list
//   (leaving the phantoms first) and reschedules with (1, 2). Otherwise
//   slack = -SeparationGap (or CombinedRadius when invalid), widened by the
//   first existing phantom's exit_policy_extra_radius, and
//   insert_hull_mindist. A phantom client_data of 1 sends a recursive
//   mindist to IVP_Complex_Mindist::RecalcWinnerLedgePair; otherwise the
//   mindist is added to the phantoms unless it already is.
// ---------------------------------------------------------------------------
// Retail: 0x0634eb00
void IVP_Mindist_Manager::insert_lazy_mindist(IVP_Ledge_Mindist* Mindist)
{
    Mindist->recalc_mindist();

    float Slack;
    if ((Mindist->StateFlags & IVP_Mindist_Base::RECALC_RESULT_MASK) == 0)
    {
        if (Mindist->SeparationGap > 0.0f) // not-greater or unordered falls through
        {
            if ((Mindist->StateFlags & IVP_Mindist_Base::PHANTOM_SET_MASK) != 0)
                IVP_RemoveMindistFromPhantoms(Mindist);
            insert_exact_mindist_no_recalc(Mindist);
            Mindist->RescheduleCollisionEvent(1, 2);
            return;
        }
        Slack = -Mindist->SeparationGap;
    }
    else
    {
        Slack = Mindist->CombinedRadius;
    }

    int32_t PhantomFlag = 0;
    const IVP_Controller_Phantom* Phantom = Mindist->synapse[0].l_obj->controller_phantom;
    if (Phantom == nullptr)
        Phantom = Mindist->synapse[1].l_obj->controller_phantom;
    if (Phantom != nullptr)
    {
        PhantomFlag = static_cast<int32_t>(reinterpret_cast<intptr_t>(Phantom->client_data));
        Slack = (float)((double)(Slack) + Phantom->exit_policy_extra_radius);
    }

    IVP_InsertHullMindist(Mindist, Slack);

    if (PhantomFlag == 1)
    {
        if (Mindist->is_recursive() != 0)
        {
            static_cast<IVP_Complex_Mindist*>(Mindist)->RecalcWinnerLedgePair(this);
            return;
        }
    }
    else if ((Mindist->StateFlags & IVP_Mindist_Base::PHANTOM_SET_MASK) != 0)
    {
        return;
    }
    IVP_AddMindistToPhantoms(Mindist);
}

// ---------------------------------------------------------------------------
// IVP_Mindist_Manager::insert_invalid_mindist
// ---------------------------------------------------------------------------
// Retail: 0x0634e960
void IVP_Mindist_Manager::insert_invalid_mindist(IVP_Ledge_Mindist* Mindist)
{
    Mindist->StateFlags = (Mindist->StateFlags & ~IVP_Mindist_Base::STATUS_MASK) | IVP_Mindist_Base::STATUS_INVALID;

    // The invalid list.
    Mindist->ManagerNext = InvalidMindistHead;
    Mindist->ManagerPrev = nullptr;
    if (InvalidMindistHead != nullptr)
        InvalidMindistHead->ManagerPrev = Mindist;
    InvalidMindistHead = Mindist;

    IVP_PushSynapseNode(IVP_SynapseSlotA(Mindist), &Mindist->synapse[0].l_obj->invalid_synapse_list_head);
    IVP_PushSynapseNode(IVP_SynapseSlotB(Mindist), &Mindist->synapse[1].l_obj->invalid_synapse_list_head);
}

// ---------------------------------------------------------------------------
// The linking half of insert_exact_mindist without its narrow-phase pass and
// event scheduling. Callers: insert_lazy_mindist, the recursive mindist and
// one other.
// ---------------------------------------------------------------------------
// Retail: 0x0634e8a0
void IVP_Mindist_Manager::insert_exact_mindist_no_recalc(IVP_Ledge_Mindist* Mindist)
{
    Mindist->StateFlags = (Mindist->StateFlags & ~IVP_Mindist_Base::STATUS_MASK) | IVP_Mindist_Base::STATUS_EXACT;

    // The head is written before the synapses here (insert_exact_mindist
    // writes it after).
    Mindist->ManagerNext = ActiveMindistHead;
    Mindist->ManagerPrev = nullptr;
    if (ActiveMindistHead != nullptr)
        ActiveMindistHead->ManagerPrev = Mindist;
    ActiveMindistHead = Mindist;

    IVP_PushSynapseNode(IVP_SynapseSlotA(Mindist), &Mindist->synapse[0].l_obj->synapse_list_head);
    IVP_PushSynapseNode(IVP_SynapseSlotB(Mindist), &Mindist->synapse[1].l_obj->synapse_list_head);

    if (Mindist->synapse[0].l_obj->core->AxisLock != nullptr || Mindist->synapse[1].l_obj->core->AxisLock != nullptr)
        ActiveMindists.Add(Mindist);
}

// ---------------------------------------------------------------------------
// The inverse of insert_invalid_mindist. Callers: the IVP_Ledge_Mindist
// destructor and one other.
// ---------------------------------------------------------------------------
// Retail: 0x0634ffa0
void IVP_Mindist_Manager::remove_invalid_mindist(IVP_Ledge_Mindist* Mindist)
{
    if (Mindist->ManagerNext != nullptr)
        Mindist->ManagerNext->ManagerPrev = Mindist->ManagerPrev;
    if (Mindist->ManagerPrev != nullptr)
        Mindist->ManagerPrev->ManagerNext = Mindist->ManagerNext;
    else
        InvalidMindistHead = Mindist->ManagerNext;

    for (int32_t I = 0; I < 2; ++I)
    {
        IVP_Synapse_Real* const Slot = &Mindist->synapse[I];
        if (Slot->next != nullptr)
            Slot->next->prev = Slot->prev;
        if (Slot->prev != nullptr)
            Slot->prev->next = Slot->next;
        else
            Slot->l_obj->invalid_synapse_list_head = Slot->next;
    }
}

// ---------------------------------------------------------------------------
// remove_hull_mindist: IVP_Priority_Pool::Remove on each object's hull pool
// with the synapse's pool slot.
// ---------------------------------------------------------------------------
// Retail: 0x06350020
void IVP_Mindist_Manager::remove_hull_mindist(IVP_Ledge_Mindist* Mindist)
{
    Mindist->synapse[0].l_obj->hull_manager.PoolRemove(static_cast<uint16_t>(Mindist->synapse[0].HullPoolSlot));
    Mindist->synapse[1].l_obj->hull_manager.PoolRemove(static_cast<uint16_t>(Mindist->synapse[1].HullPoolSlot));
}

// ---------------------------------------------------------------------------
// The library's recalc_exact_mindist.
//   After the narrow phase: no mindist_function -> invalidate on a
//   recalc_result, done.
//   Otherwise value = CombinedRadius when invalid, else a strictly positive
//   SeparationGap leaves the phantoms and returns, else value = -Gap.
//   Phantom: object 0's; if both objects have one, return; when object 0's is
//   null, object 1's is taken (the original does not test it; here the call
//   returns when it is null).
//   A recursive mindist with phantom client_data 1 is invalidated; otherwise
//   (unless already in the phantoms) add to phantoms, DetachMindist and
//   insert_hull_mindist(value + exit_policy_extra_radius).
// Callers: recalc_all_exact_wheel_mindist, recalc_all_exact_mindists and one
// other.
// ---------------------------------------------------------------------------
// Retail: 0x06350460
void IVP_Mindist_Manager::recalc_exact_mindist(IVP_Ledge_Mindist* Mindist)
{
    Mindist->DispatchNarrowPhaseSolve();

    const uint32_t Flags = Mindist->StateFlags; // read once
    if ((Flags & IVP_Mindist_Base::FUNCTION_MASK) == 0)
    {
        if ((Flags & IVP_Mindist_Base::RECALC_RESULT_MASK) != 0)
            Mindist->exact_mindist_went_invalid(this);
        return;
    }

    float Value;
    if ((Flags & IVP_Mindist_Base::RECALC_RESULT_MASK) != 0)
    {
        Value = Mindist->CombinedRadius;
    }
    else if (Mindist->SeparationGap > 0.0f)
    {
        if ((Flags & IVP_Mindist_Base::PHANTOM_SET_MASK) != 0)
            IVP_RemoveMindistFromPhantoms(Mindist);
        return;
    }
    else
    {
        Value = -Mindist->SeparationGap;
    }

    const IVP_Controller_Phantom* const Phantom0 = Mindist->synapse[0].l_obj->controller_phantom;
    const IVP_Controller_Phantom* Phantom = Phantom0;
    if (Phantom0 != nullptr)
    {
        if (Mindist->synapse[1].l_obj->controller_phantom != nullptr)
            return;
    }
    else
    {
        // The original reads object 1's phantom without a null test and faults when neither
        // object has one; here such a mindist is left alone, as when both have one.
        Phantom = Mindist->synapse[1].l_obj->controller_phantom;
        if (Phantom == nullptr)
            return;
    }

    const float Slack = (float)((double)(Value) + Phantom->exit_policy_extra_radius);
    const int32_t PhantomFlag = static_cast<int32_t>(reinterpret_cast<intptr_t>(Phantom->client_data));

    if (Mindist->is_recursive() != 0 && PhantomFlag == 1)
    {
        Mindist->exact_mindist_went_invalid(this);
        return;
    }

    if ((Mindist->StateFlags & IVP_Mindist_Base::PHANTOM_SET_MASK) != 0) // re-read
        return;
    IVP_AddMindistToPhantoms(Mindist);
    DetachMindist(Mindist);
    IVP_InsertHullMindist(Mindist, Slack);
}

// ---------------------------------------------------------------------------
// The library's recalc_all_exact_mindists: ManagerNext is
// read before recalc_exact_mindist may unlink the node.
// ---------------------------------------------------------------------------
// Retail: 0x0634f300
void IVP_Mindist_Manager::recalc_all_exact_mindists()
{
    IVP_Ledge_Mindist* Mindist = ActiveMindistHead;
    while (Mindist != nullptr)
    {
        IVP_Ledge_Mindist* const Next = Mindist->ManagerNext;
        recalc_exact_mindist(Mindist);
        Mindist = Next;
    }
}

// Helpers local to this file.
namespace
{
    // Ipion's IVP_Mindist::create_cp_in_advance_pretension. With no contact
    // point on the object it returns before the arena bracket. Old is the
    // object's first contact point, read before try_to_generate_managed_friction
    // runs; its time stamp is set to now for its frame update
    // (UpdateContactFrame) and then restored. The new point inherits Old's
    // pressure (Old's is zeroed), stamp and Gap, and Old's friction span
    // carried through world space onto the new tangent axes (mixed
    // float/unrounded intermediates as below).
    // Retail: 0x0634fd10
    void IVP_Create_Cp_In_Advance_Pretension(IVP_Ledge_Mindist* Mindist, IVP_Real_Object* Object, float Gap)
    {
        IVP_Synapse_Friction* const Node = Object->mindist_list;
        if (Node == nullptr)
        {
            return;
        }

        ++Object->environment->sim_unit_mem->State;
        IVP_ListManager* FrictionSystem = nullptr;
        int32_t HavingNew = 0;
        IVP_Contact_Point* const Cp =
            Mindist->try_to_generate_managed_friction(&FrictionSystem, &HavingNew, nullptr, 1);
        if (HavingNew == 1)
        {
            IVP_Contact_Point* const Old = Node->get_contact_point();
            const float SavedRecalcTimeBase = Old->LastRecalcTimeBase;
            const float SavedRecalcTimeOffset = Old->LastRecalcTimeOffset;
            IVP_Environment* const Env = Object->environment;
            std::memcpy(&Old->LastRecalcTimeBase, &Env->current_time.time_base, sizeof(float));   // raw dword copy
            std::memcpy(&Old->LastRecalcTimeOffset, &Env->current_time.time_offset, sizeof(float));
            Old->UpdateContactFrame();

            Cp->NowFrictionPressure = Old->NowFrictionPressure;
            Old->NowFrictionPressure = 0.0f;
            Cp->LastRecalcTimeBase = SavedRecalcTimeBase;
            Cp->GapDistance = Gap;
            Cp->LastRecalcTimeOffset = SavedRecalcTimeOffset;

            const IVP_Impact_Solver_Long_Term* const OldOwner = Old->Owner;
            const double S0 = (double)(Old->SpanFrictionS[0]);
            const double S1 = (double)(Old->SpanFrictionS[1]);
            Old->LastRecalcTimeBase = SavedRecalcTimeBase;
            Old->LastRecalcTimeOffset = SavedRecalcTimeOffset;

            const float X0 = (float)(S0 * OldOwner->TangentAxis0.x);
            const float Y0 = (float)(S0 * OldOwner->TangentAxis0.y);
            const double Z = S0 * OldOwner->TangentAxis0.z + S1 * OldOwner->TangentAxis1.z;
            const float Y = (float)(S1 * OldOwner->TangentAxis1.y + (double)(Y0));
            const float X = (float)(S1 * OldOwner->TangentAxis1.x + (double)(X0));

            const IVP_Impact_Solver_Long_Term* const NewOwner = Cp->Owner;
            const double Span1 = (Z * NewOwner->TangentAxis1.z + (double)(Y) * NewOwner->TangentAxis1.y) +
                                 (double)(X) * NewOwner->TangentAxis1.x;
            const double Span0 = (Z * NewOwner->TangentAxis0.z + (double)(Y) * NewOwner->TangentAxis0.y) +
                                 (double)(X) * NewOwner->TangentAxis0.x;
            Cp->SpanFrictionS[0] = (float)(Span0);
            Cp->SpanFrictionS[1] = (float)(Span1);
        }

        IVP_U_Memory* const Arena = Object->environment->sim_unit_mem;
        --Arena->State;
        Arena->reset_chunks();
    }
} // namespace

// ---------------------------------------------------------------------------
// The library's recalc_all_exact_wheel_mindist, backward over
// ActiveMindists (element re-read by index each round). The sorted synapses
// are swapped unless synapse 0 is the ball. A ball-vs-poly pair with a new
// poly edge (vs LastPretensionEdge), SeparationGap < max_distance_for_friction
// (unordered proceeds) and a plain poly ledge gets a pretension contact point
// (IVP_Create_Cp_In_Advance_Pretension).
// ---------------------------------------------------------------------------
// Retail: 0x0634f230
void IVP_Mindist_Manager::recalc_all_exact_wheel_mindist()
{
    for (int32_t Index = static_cast<int32_t>(ActiveMindists.n_elems) - 1; Index >= 0; --Index)
    {
        IVP_Ledge_Mindist* const Mindist = ActiveMindists.elems[Index];
        recalc_exact_mindist(Mindist);

        IVP_Synapse_Real* Ball = Mindist->get_sorted_synapse(0);
        IVP_Synapse_Real* Other = Mindist->get_sorted_synapse(1);
        if (Ball->status != IVP_SYNAPSE_BALL)
        {
            IVP_Synapse_Real* const Tmp = Ball;
            Ball = Other;
            Other = Tmp;
        }

        if (Other->edge == Mindist->LastPretensionEdge)
            continue;
        if (Other->status != IVP_SYNAPSE_POLY)
            continue;
        if (Ball->status != IVP_SYNAPSE_BALL)
            continue;
        const float Gap = Mindist->SeparationGap;
        if (Gap >= G_IVP_MindistSettings.max_distance_for_friction)
            continue;
        if ((Other->get_ledge()->SizeAndFlags & IVP_Compact_Ledge::kHasChildrenMask) != 0)
            continue;

        IVP_Create_Cp_In_Advance_Pretension(Mindist, Ball->l_obj, Gap);
        Mindist->LastPretensionEdge = Other->edge;
    }
}

// ---------------------------------------------------------------------------
// RescheduleCollisionEvent(1, 1) over the exact list, next read first.
// ---------------------------------------------------------------------------
// Retail: 0x0634f210
void IVP_Mindist_Manager::recalc_all_exact_mindists_events()
{
    IVP_Ledge_Mindist* Mindist = ActiveMindistHead;
    while (Mindist != nullptr)
    {
        IVP_Ledge_Mindist* Next = Mindist->ManagerNext;
        Mindist->RescheduleCollisionEvent(1, 1);
        Mindist = Next;
    }
}
