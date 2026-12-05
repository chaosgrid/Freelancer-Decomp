// IVP_Mindist_Manager members for the mindists: detach, the insert and remove family for the
// exact, lazy and invalid lists, recalc_exact_mindist and the recalc_all family.
//
// The manager class is declared in ivp_physics/ivp_ov_element.h; its constructor, destructor and
// the object-volume re-check are in ivp_physics/ivp_ov_element.cpp.
//
// Retail: Common.dll (Ipion physics), IVP_Mindist_Manager (0634e8a0..06350500).

#include "ivp_mindist.h"
#include "ivp_mindist_internal.h"
#include "../ivp_physics/ivp_mindist_settings.h" // G_IVP_MindistSettings
#include "../ivp_physics/ivp_environment.h"
#include "../ivp_physics/ivp_ov_element.h" // IVP_Mindist_Manager (IVP_Environment::mindist_manager, +0x10) -- DetachMindist is defined in this file.
#include "../ivp_physics/ivp_material.h"
#include "ivp_listmanager_topology.h" // declarations of the functions defined here (FUN_06355c10, FUN_063562d0)
#include "../ivp_utility/ivp_core_trap.h" // IVP_CoreTrap (retail's `MOV dword ptr [0],0`)
#include "../ivp_utility/ivp_signed_byte.h" // IVP_SignedLowByte (insert_exact_mindist)
#include "Common/PhySys.h"
#include "ivp_ledge_sweep_solver.h" // the collision-time estimator dispatch layer and its drivers
#include "ivp_mindist_create.h" // IVP_Create_Exact_Mindists (FUN_0634e0b0), called by SpawnOrDeferChild (06362c70)
#include "IVP/ivp_phantom.h" // IVP_Controller_Phantom (06350310 / 06350350)
#include "ivp_mindist_minimize.h" // IVP_Mindist_Minimize_Solver: 06352cf0 / 06352b90 build it on the stack
#include "ivp_compact_ledge_solver.h" // IVP_Compact_Ledge_Solver: the contact-frame leaves 06359850 / 06359ae0 and 0635a1e0
#include "../ivp_physics/ivp_impact.h" // IVP_Mindist_Do_Impact (FUN_06358680), called by 06358cb0
#include "ivp_compact_surface.h" // IVP_Compact_Ledgetree_Node (LedgetreeNodeRadius)
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cassert>
#include <new>
#include <type_traits>

// ---------------------------------------------------------------------------
// FUN_0634fec0 -- IVP_Mindist_Manager::DetachMindist (port name)
// ---------------------------------------------------------------------------
// The manager's full detach (RET 4): cancel the mindist's queued collision
// event, unlink it from the manager's list and both synapses from their
// objects' lists, and remove it from ActiveMindists. (At :0634f3fe it is
// followed by IVP_DistributeHullSlack, which is what arms the hull wakeup.)
// Retail dereferences unconditionally.
void IVP_Mindist_Manager::DetachMindist(IVP_Ledge_Mindist* Mindist)
{
    // Through this manager's environment (+0x04) -> sim_unit_manager (+0x04).
    if (Mindist->EventQueueHandle != 0xffff)
    {
        environment->sim_unit_manager->CancelEvent(Mindist->EventQueueHandle); // FUN_063609f0
        Mindist->EventQueueHandle = 0xffff;
    }

    // Only a node whose Prev is null rewrites the head, which fixes +0x74 as
    // next and +0x78 as prev.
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
// IVP_Mindist_Manager::insert_exact_mindist -- FUN_0634e9f0, RET 4.
// ---------------------------------------------------------------------------
// Helpers local to this file.
namespace
{
    // Pushes a synapse onto the head of an object's synapse list (exact list
    // object+0x20, invalid list object+0x24; inlined in retail).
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
        return &Mindist->synapse[0]; // mindist+0x18
    }

    IVP_Synapse_Real* IVP_SynapseSlotB(IVP_Ledge_Mindist* Mindist)
    {
        return &Mindist->synapse[1]; // mindist+0x34
    }
} // namespace

void IVP_Mindist_Manager::insert_exact_mindist(IVP_Ledge_Mindist* Mindist)
{
    // Clear bits 20/21, set bits 18/19.
    Mindist->StateFlags = (Mindist->StateFlags & 0xffcfffffu) | 0xc0000u;

    Mindist->ManagerNext = ActiveMindistHead;
    Mindist->ManagerPrev = nullptr;
    if (Mindist->ManagerNext != nullptr)
        Mindist->ManagerNext->ManagerPrev = Mindist;

    IVP_PushSynapseNode(IVP_SynapseSlotA(Mindist), &Mindist->synapse[0].l_obj->synapse_list_head);
    IVP_PushSynapseNode(IVP_SynapseSlotB(Mindist), &Mindist->synapse[1].l_obj->synapse_list_head);

    ActiveMindistHead = Mindist;
    Mindist->DispatchNarrowPhaseSolve(); // FUN_06352cf0

    // Either core has an AxisLock (+0x10) -> also keep it in ActiveMindists.
    if (Mindist->synapse[0].l_obj->core->AxisLock != nullptr || Mindist->synapse[1].l_obj->core->AxisLock != nullptr)
        ActiveMindists.Add(Mindist);

    if ((Mindist->StateFlags & 0xc000u) != 0)
    {
        Mindist->exact_mindist_went_invalid(this); // slot 7
        return;
    }
    // Retail: (coreB->MovementState | coreA->MovementState) << 24, signed
    // `< 0x21000000` -- the signed low byte of the OR (ivp_signed_byte.h).
    const int32_t Movement = IVP_SignedLowByte(
        Mindist->synapse[1].l_obj->core->MovementState | Mindist->synapse[0].l_obj->core->MovementState);
    Mindist->RescheduleCollisionEvent((Movement < 0x21) ? 1 : 0, 0);
}

// ---------------------------------------------------------------------------
// IVP_Mindist_Manager::insert_lazy_mindist -- FUN_0634eb00, RET 4.
//   recalc_mindist (result unused); unless invalid (flags & 0xc000), a
//   strictly positive SeparationGap goes straight to the exact list
//   (leaving the phantoms first) and reschedules with (1, 2). Otherwise
//   slack = -SeparationGap (or CombinedRadius when invalid), widened by the
//   first existing phantom's exit_policy_extra_radius (+0x4), and
//   insert_hull_mindist. A phantom client_data (+0x40) of 1 sends a recursive
//   mindist to 06362840; otherwise the mindist is added to the phantoms unless
//   it already is.
// ---------------------------------------------------------------------------
void IVP_Mindist_Manager::insert_lazy_mindist(IVP_Ledge_Mindist* Mindist)
{
    Mindist->recalc_mindist(); // FUN_06352b90

    float Slack;
    if ((Mindist->StateFlags & 0xc000u) == 0)
    {
        if (Mindist->SeparationGap > 0.0f) // not-greater or unordered falls through
        {
            if ((Mindist->StateFlags & 0xc00u) != 0)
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

    IVP_InsertHullMindist(Mindist, Slack); // FUN_06350250

    if (PhantomFlag == 1)
    {
        if (Mindist->is_recursive() != 0)
        {
            static_cast<IVP_Complex_Mindist*>(Mindist)->RecalcWinnerLedgePair(this); // FUN_06362840
            return;
        }
    }
    else if ((Mindist->StateFlags & 0xc00u) != 0)
    {
        return;
    }
    IVP_AddMindistToPhantoms(Mindist);
}

// ---------------------------------------------------------------------------
// IVP_Mindist_Manager::insert_invalid_mindist -- FUN_0634e960, RET 4.
// ---------------------------------------------------------------------------
void IVP_Mindist_Manager::insert_invalid_mindist(IVP_Ledge_Mindist* Mindist)
{
    // Clear bits 18/20/21, set bit 19.
    Mindist->StateFlags = (Mindist->StateFlags & 0xffcbffffu) | 0x80000u;

    // The invalid list (+0x14).
    Mindist->ManagerNext = InvalidMindistHead;
    Mindist->ManagerPrev = nullptr;
    if (InvalidMindistHead != nullptr)
        InvalidMindistHead->ManagerPrev = Mindist;
    InvalidMindistHead = Mindist;

    IVP_PushSynapseNode(IVP_SynapseSlotA(Mindist), &Mindist->synapse[0].l_obj->invalid_synapse_list_head);
    IVP_PushSynapseNode(IVP_SynapseSlotB(Mindist), &Mindist->synapse[1].l_obj->invalid_synapse_list_head);
}

// ---------------------------------------------------------------------------
// FUN_0634e8a0, RET 4. The linking half of insert_exact_mindist (0634e9f0)
// without its narrow-phase pass and event scheduling. Callers: 0634549d,
// insert_lazy_mindist (0634eb38) and the recursive mindist (06362d7d).
// ---------------------------------------------------------------------------
void IVP_Mindist_Manager::insert_exact_mindist_no_recalc(IVP_Ledge_Mindist* Mindist)
{
    Mindist->StateFlags = (Mindist->StateFlags & 0xffcfffffu) | 0xc0000u;

    // The head is written before the synapses here (0634e9f0 writes it after).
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
// FUN_0634ffa0, RET 4. The inverse of insert_invalid_mindist (0634e960).
// Callers: 06345495 and 0634dddd.
// ---------------------------------------------------------------------------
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
// FUN_06350020, RET 4 -- remove_hull_mindist: FUN_06363280 on each object's
// hull pool (object+0x64 = hull_manager (+0x44) + 0x20) with the synapse's
// pool slot.
// ---------------------------------------------------------------------------
void IVP_Mindist_Manager::remove_hull_mindist(IVP_Ledge_Mindist* Mindist)
{
    Mindist->synapse[0].l_obj->hull_manager.PoolRemove(static_cast<uint16_t>(Mindist->synapse[0].HullPoolSlot));
    Mindist->synapse[1].l_obj->hull_manager.PoolRemove(static_cast<uint16_t>(Mindist->synapse[1].HullPoolSlot));
}

// ---------------------------------------------------------------------------
// FUN_06350460, RET 4 -- the library's recalc_exact_mindist.
//   After the narrow phase: no 0x3000 state -> invalidate when 0xc000, done.
//   Otherwise value = CombinedRadius when invalid, else a strictly positive
//   SeparationGap leaves the phantoms and returns, else value = -Gap.
//   Phantom: object 0's; if both objects have one, return; when object 0's is
//   null, object 1's is taken (retail does not test it, :063504de; the port returns
//   when it is null).
//   A recursive mindist with phantom client_data 1 is invalidated; otherwise
//   (unless already in the phantoms) add to phantoms, DetachMindist and
//   insert_hull_mindist(value + exit_policy_extra_radius).
// Callers: 063454cb, recalc_all_exact_wheel_mindist 0634f259,
// recalc_all_exact_mindists 0634f311.
// ---------------------------------------------------------------------------
void IVP_Mindist_Manager::recalc_exact_mindist(IVP_Ledge_Mindist* Mindist)
{
    Mindist->DispatchNarrowPhaseSolve();

    const uint32_t Flags = Mindist->StateFlags; // read once
    if ((Flags & 0x3000u) == 0)
    {
        if ((Flags & 0xc000u) != 0)
            Mindist->exact_mindist_went_invalid(this);
        return;
    }

    float Value;
    if ((Flags & 0xc000u) != 0)
    {
        Value = Mindist->CombinedRadius;
    }
    else if (Mindist->SeparationGap > 0.0f)
    {
        if ((Flags & 0xc00u) != 0)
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
        // Retail reads object 1's phantom without a null test (063504de) and faults when neither
        // object has one; the port leaves such a mindist alone, as it does when both have one.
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

    if ((Mindist->StateFlags & 0xc00u) != 0) // re-read
        return;
    IVP_AddMindistToPhantoms(Mindist);
    DetachMindist(Mindist);
    IVP_InsertHullMindist(Mindist, Slack);
}

// ---------------------------------------------------------------------------
// FUN_0634f300 -- the library's recalc_all_exact_mindists: next (+0x74) is
// read before recalc_exact_mindist may unlink the node.
// ---------------------------------------------------------------------------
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
    // FUN_0634fd10 (thiscall on the mindist, RET 8), Ipion
    // IVP_Mindist::create_cp_in_advance_pretension. With no contact point on
    // the object it returns before the arena bracket. Old is the object's
    // first contact point, read before 06356bc0 runs; its time stamp is set to
    // now for its frame update (0635a1e0) and then restored. The new point
    // inherits Old's pressure (Old's is zeroed), stamp and Gap, and Old's
    // friction span carried through world space onto the new tangent axes
    // (mixed float/unrounded intermediates as below).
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
            Old->UpdateContactFrame(); // FUN_0635a1e0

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
        Arena->reset_chunks(); // FUN_06344070
    }
} // namespace

// ---------------------------------------------------------------------------
// FUN_0634f230 -- the library's recalc_all_exact_wheel_mindist, backward over
// ActiveMindists (element re-read by index each round). The sorted synapses
// are swapped unless synapse 0 is the ball. A ball-vs-poly pair with a new
// poly edge (vs +0x7c), SeparationGap < DAT_0658ab2c (max_distance_for_friction;
// unordered proceeds) and a plain poly ledge gets a pretension contact point
// (FUN_0634fd10).
// ---------------------------------------------------------------------------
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

        IVP_Create_Cp_In_Advance_Pretension(Mindist, Ball->l_obj, Gap); // FUN_0634fd10
        Mindist->LastPretensionEdge = Other->edge;
    }
}

// ---------------------------------------------------------------------------
// FUN_0634f210: FUN_0634f320(1, 1) over the exact list, next read first.
// ---------------------------------------------------------------------------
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
