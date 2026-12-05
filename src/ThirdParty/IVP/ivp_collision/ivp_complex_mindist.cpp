// IVP_Complex_Mindist: the recursive mindist that tracks a pair of ledge trees and spawns child
// mindists, its constructor, destructor, do_impact and the collision delegator callbacks.
//
// Declared in ivp_mindist.h.
//
// Retail: Common.dll (Ipion physics), IVP_Complex_Mindist (06362620..063632b0).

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

// Helpers local to this file.
namespace
{

    // The radius of a ledge's ledgetree node, as FUN_06362840 / LAB_06362920
    // read it through the ledge's self-relative LedgetreeNodeOffset.
    inline float LedgetreeNodeRadius(const IVP_Compact_Ledge* Ledge)
    {
        const char* Base = reinterpret_cast<const char*>(Ledge);
        const IVP_Compact_Ledgetree_Node* const Node =
            reinterpret_cast<const IVP_Compact_Ledgetree_Node*>(Base + Ledge->LedgetreeNodeOffset);
        return Node->radius;
    }

    // The "does FeatureA or FeatureB win" decision shared by FUN_06362840 and
    // LAB_06362920: A flagged (SizeAndFlags & 3) and B not -> B (0); both
    // flagged -> the larger ledgetree-node radius (ties to A); else A (1).
    int32_t RecalcWinnerFlag(const IVP_Compact_Edge* FeatureA, const IVP_Compact_Edge* FeatureB)
    {
        const IVP_Compact_Ledge* LedgeA = FeatureA->GetCompactLedge();
        const IVP_Compact_Ledge* LedgeB = FeatureB->GetCompactLedge();
        if ((LedgeA->SizeAndFlags & IVP_Compact_Ledge::kHasChildrenMask) != 0)
        {
            if ((LedgeB->SizeAndFlags & IVP_Compact_Ledge::kHasChildrenMask) == 0) return 0;
            if (LedgetreeNodeRadius(LedgeB) < LedgetreeNodeRadius(LedgeA)) return 0;
        }
        return 1;
    }

    // Used by IVP_Complex_Mindist::do_impact (LAB_06362650): bit 31 of the
    // OWNING TRIANGLE's TriInfo (retail masks the edge pointer, :0636278c) --
    // a different bit from IVP_Compact_Edge::IsPiercing() (the edge's own
    // word); do_impact uses both in different branches.
    inline bool TriangleFlagBit31Set(const IVP_Compact_Edge* Feature)
    {
        return (Feature->GetCompactTriangle()->TriInfo & 0x80000000u) != 0;
    }
} // namespace

// ---------------------------------------------------------------------------
// IVP_Complex_Mindist
// ---------------------------------------------------------------------------
// The hull pool (FUN_06362ef0/f70/f90/06363280) is IVP_Priority_Pool inside
// each object's hull manager (ivp_real_object.h).

// FUN_06362ab0, RET 8: base FUN_0634dd10, the +0x80 IVP_Collision_Delegator
// sub-object, an empty Children vector (+0x88), SpawnedMindistCount (+0x90) = 0,
// WinnerFlag (+0x84) = -1.
IVP_Complex_Mindist::IVP_Complex_Mindist(IVP_Environment* Environment, IVP_Collision_Delegator* Delegator)
    : IVP_Ledge_Mindist(Environment, Delegator)
    , IVP_Collision_Delegator()
{
    Children.memsize = 0;
    Children.n_elems = 0;
    Children.elems = nullptr;
    SpawnedMindistCount = 0;
    WinnerFlag = -1;
}

// FUN_06362b50 (deleting wrapper FUN_06362b30). Retail's second vector clear
// after FUN_06362a30 is Children's own destructor here; the delegator
// sub-object's dtor (vptr := 063a5750) is the IVP_Collision_Delegator base
// dtor; FUN_0634dd60's base teardown is ~IVP_Ledge_Mindist.
IVP_Complex_Mindist::~IVP_Complex_Mindist()
{
    ClearChildren();
}

// FUN_06362840, RET 4. Caller insert_lazy_mindist (:0634eba6) pushes the
// manager; retail never reads it. Over the spawn cap -> return; else
// WinnerFlag, the intra-object collision range (range_manager slot 0),
// StateFlags = (x & 0xffd3ffff) | 0x100000, SpawnOrDeferChild(R0 + R1). No
// DetachMindist and no insert_hull_mindist here (unlike 06362650/06362920).
void IVP_Complex_Mindist::RecalcWinnerLedgePair(IVP_Mindist_Manager* /*Manager*/)
{
    // DAT_0658ab3c is IVP_Mindist_Settings+0x12c, which PhySys world init
    // copies from PhySys::MAX_SPAWNED_MINDIST_COUNT (:0628c997); retail does
    // not read the PhySys global here.
    if (get_spawned_mindist_count() > G_IVP_MindistSettings.max_spawned_mindist_count) return;

    WinnerFlag = RecalcWinnerFlag(synapse[0].edge, synapse[1].edge);

    IVP_Real_Object* const Object0 = synapse[0].l_obj;
    float Range0;
    float Range1;
    Object0->environment->range_manager->get_coll_range_intra_objects(Object0, synapse[1].l_obj, &Range0, &Range1);
    StateFlags = (StateFlags & 0xffd3ffffu) | 0x100000u;
    SpawnOrDeferChild((float)((double)(Range0) + Range1));
}

// LAB_06362650, vtable 063a5878 slot 8 (063a5898): this class's do_impact
// override, dispatched by UpdatePerTick. Two jump tables
// (switchdataD_0636281c on ShapeTypeA, switchdataD_0636282c on ShapeTypeB).
//   Over the spawn cap -> hand-off.
//   "Hand-off" = a direct call of the base IVP_Ledge_Mindist::do_impact
//     (FUN_06358cb0, :06362797), skipping the epilogue.
//   A outside 0..3 (unsigned JA) -> null-store trap (:063627b1) -> epilogue.
//   A = 0 / 3 (:0636268d): B outside 0..3 -> trap; B = 0 / 3 -> hand-off;
//     B = 1 (:063626a1) FeatureB's own bit 31 (unmasked), B = 2 (:063626ac)
//     FeatureB's triangle bit 31 (masked): set -> WinnerFlag 1, clear ->
//     hand-off.
//   A = 1 (:063626cd): B = 0 / 3 (:06362773) FeatureA's triangle bit 31:
//     set -> 0, clear -> hand-off. B = 1 (:063626f2): own bits of B then A:
//     B clear & A set -> 0, both clear -> hand-off, B set & A clear -> 1,
//     both set -> radius(ledgeA) <= radius(ledgeB) or unordered -> 1,
//     A > B -> 0.
//     Any other B -> :063626e7 null-store trap (EDX = 0) -> epilogue.
//   A = 2 (:06362789): FeatureA's triangle bit 31: set -> 0, clear -> hand-off.
//   Epilogue LAB_063627bb: DetachMindist (env's manager), the intra-object
//     range, insert_hull_mindist(R0 + R1), StateFlags = (x & 0xffd3ffff) |
//     0x100000, SpawnOrDeferChild(R0 + R1).
void IVP_Complex_Mindist::do_impact()
{
    if (get_spawned_mindist_count() > G_IVP_MindistSettings.max_spawned_mindist_count) // DAT_0658ab3c
    {
        IVP_Ledge_Mindist::do_impact();
        return;
    }

    const int16_t ShapeTypeA = synapse[0].status;
    const int16_t ShapeTypeB = synapse[1].status;
    IVP_Compact_Edge* const FeatureA = synapse[0].edge;
    IVP_Compact_Edge* const FeatureB = synapse[1].edge;

    if (ShapeTypeA < IVP_SYNAPSE_POINT || ShapeTypeA > IVP_SYNAPSE_BALL)
    {
        // Retail's release IVP_ASSERT: a deliberate store to address zero.
        IVP_CoreTrap();
    }
    else if (ShapeTypeA == IVP_SYNAPSE_POLY)
    {
        if (TriangleFlagBit31Set(FeatureA)) WinnerFlag = 0;
        else { IVP_Ledge_Mindist::do_impact(); return; }
    }
    else if (ShapeTypeA == IVP_SYNAPSE_POINT || ShapeTypeA == IVP_SYNAPSE_BALL)
    {
        if (ShapeTypeB < IVP_SYNAPSE_POINT || ShapeTypeB > IVP_SYNAPSE_BALL)
        {
            IVP_CoreTrap();
        }
        else if (ShapeTypeB == IVP_SYNAPSE_POINT || ShapeTypeB == IVP_SYNAPSE_BALL)
        {
            IVP_Ledge_Mindist::do_impact();
            return;
        }
        else if (ShapeTypeB == IVP_SYNAPSE_EDGE)
        {
            if (FeatureB->IsPiercing()) WinnerFlag = 1;
            else { IVP_Ledge_Mindist::do_impact(); return; }
        }
        else // ShapeTypeB == IVP_SYNAPSE_POLY
        {
            if (TriangleFlagBit31Set(FeatureB)) WinnerFlag = 1;
            else { IVP_Ledge_Mindist::do_impact(); return; }
        }
    }
    else // ShapeTypeA == IVP_SYNAPSE_EDGE
    {
        if (ShapeTypeB == IVP_SYNAPSE_POINT || ShapeTypeB == IVP_SYNAPSE_BALL)
        {
            if (TriangleFlagBit31Set(FeatureA)) WinnerFlag = 0;
            else { IVP_Ledge_Mindist::do_impact(); return; }
        }
        else if (ShapeTypeB == IVP_SYNAPSE_EDGE)
        {
            if (!FeatureB->IsPiercing())
            {
                if (FeatureA->IsPiercing()) WinnerFlag = 0;
                else { IVP_Ledge_Mindist::do_impact(); return; }
            }
            else if (!FeatureA->IsPiercing())
            {
                WinnerFlag = 1;
            }
            else
            {
                const float RadiusA = LedgetreeNodeRadius(FeatureA->GetCompactLedge());
                const float RadiusB = LedgetreeNodeRadius(FeatureB->GetCompactLedge());
                WinnerFlag = (RadiusA > RadiusB) ? 0 : 1;
            }
        }
        else
        {
            // Any other ShapeTypeB: the same null-store trap (:063626e7).
            IVP_CoreTrap();
        }
    }

    // LAB_063627bb shared epilogue.
    IVP_Real_Object* const Object0 = synapse[0].l_obj;
    IVP_Environment* const Env = Object0->environment;
    Env->mindist_manager->DetachMindist(this);
    float Range0;
    float Range1;
    Env->range_manager->get_coll_range_intra_objects(Object0, synapse[1].l_obj, &Range0, &Range1);
    IVP_InsertHullMindist(this, (float)((double)(Range0) + Range1));
    StateFlags = (StateFlags & 0xffd3ffffu) | 0x100000u;
    SpawnOrDeferChild((float)((double)(Range0) + Range1));
}

// LAB_06362920, vtable 063a5878 slot 7, RET 4 (argument = the mindist
// manager). Over the spawn cap -> detach and insert_invalid_mindist; else the
// RecalcWinnerFlag and 06362650-style epilogue, with DetachMindist on the
// ARGUMENT rather than the environment's manager.
void IVP_Complex_Mindist::exact_mindist_went_invalid(IVP_Mindist_Manager* Manager)
{
    if (get_spawned_mindist_count() > G_IVP_MindistSettings.max_spawned_mindist_count) // DAT_0658ab3c
    {
        Manager->DetachMindist(this);
        Manager->insert_invalid_mindist(this);
        return;
    }

    WinnerFlag = RecalcWinnerFlag(synapse[0].edge, synapse[1].edge);

    Manager->DetachMindist(this);
    IVP_Real_Object* const Object0 = synapse[0].l_obj;
    float Range0;
    float Range1;
    Object0->environment->range_manager->get_coll_range_intra_objects(Object0, synapse[1].l_obj, &Range0, &Range1);
    IVP_InsertHullMindist(this, (float)((double)(Range0) + Range1));
    StateFlags = (StateFlags & 0xffd3ffffu) | 0x100000u;
    SpawnOrDeferChild((float)((double)(Range0) + Range1));
}

// FUN_06362c70, thiscall, RET 4. With w = WinnerFlag: the losing side's ledge
// is the single ledge, the winning side's the root, and FUN_0634e0b0
// re-synchronises Children with this+0x80 as delegator; the change in count
// goes to change_spawned_mindist_count. Retail does no range check on w (the
// recalc family writes 0 / 1 before calling).
void IVP_Complex_Mindist::SpawnOrDeferChild(float Radius)
{
    IVP_Real_Object* const Object1 = synapse[1].l_obj; // read before the cap test
    IVP_Real_Object* const Object0 = synapse[0].l_obj;
    if (get_spawned_mindist_count() > G_IVP_MindistSettings.max_spawned_mindist_count) return; // DAT_0658ab3c

    const int32_t W = WinnerFlag;
    const IVP_Compact_Ledge* Single[2] = { nullptr, nullptr };
    const IVP_Compact_Ledge* Root[2] = { nullptr, nullptr };
    Single[1 - W] = synapse[1 - W].edge->GetCompactLedge();
    Root[W] = synapse[W].edge->GetCompactLedge();

    const int32_t OldCount = static_cast<int32_t>(Children.n_elems);
    IVP_Create_Exact_Mindists(Object0, Object1, Radius, &Children,
                              Single[0], Single[1], Root[0], Root[1],
                              static_cast<IVP_Collision_Delegator*>(this));
    change_spawned_mindist_count(static_cast<int32_t>(Children.n_elems) - OldCount);
}

// FUN_06362d60: drop back out of complex/recursive tracking, then clear bits
// 12/13 of StateFlags.
void IVP_Complex_Mindist::DeactivateToSimple()
{
    ClearChildren();
    IVP_Mindist_Manager* const Manager = synapse[0].l_obj->environment->mindist_manager;
    Manager->remove_hull_mindist(this);
    Manager->insert_exact_mindist_no_recalc(this);
    StateFlags &= 0xffffcfffu;
}

// FUN_06362d90 -- the library's rec_hull_limit_exceeded_event, reached from
// IVP_Ledge_Mindist::hull_limit_exceeded_event (0634fa40) when
// (StateFlags & 0x3c0000) == 0x100000. A valid mindist whose SeparationGap
// exceeds DAT_0658ab1c (friction_dist; <= or unordered skips) drops back to
// simple tracking; otherwise ++env->range_intra_exceeded (+0x78), respawn the
// children, and re-key both hull pool entries by the intra-object ranges
// (`now` read once; each key unrounded until stored).
void IVP_Complex_Mindist::RecalcAndMaybeDeactivate()
{
    recalc_mindist(); // FUN_06352b90, result unused

    if (((StateFlags & 0xc000u) == 0) && (SeparationGap > G_IVP_MindistSettings.friction_dist))
    {
        DeactivateToSimple();
        return;
    }

    IVP_Real_Object* const Object1 = synapse[1].l_obj;
    IVP_Real_Object* const Object0 = synapse[0].l_obj;
    IVP_Environment* const Env = Object0->environment;
    float Range0;
    float Range1;
    Env->range_manager->get_coll_range_intra_objects(Object0, Object1, &Range0, &Range1);
    ++Env->range_intra_exceeded;

    SpawnOrDeferChild((float)((double)(Range0) + Range1));

    const float NowBase = Env->current_time.time_base;
    const float NowOffset = Env->current_time.time_offset;
    for (int32_t I = 0; I < 2; ++I)
    {
        IVP_Synapse_Real* const Syn = &synapse[I];
        IVP_Hull_Manager& Hull = Syn->l_obj->hull_manager;
        Hull.PoolRemove(static_cast<uint16_t>(Syn->HullPoolSlot));
        const float Key = (float)(
            (((((double)(NowBase) - Hull.LastEditTimeHi) + NowOffset) - Hull.LastEditTimeLo)
             * Hull.OuterGradient + Hull.OuterValueAtLastEdit)
            + ((I == 0) ? Range0 : Range1));
        Syn->HullPoolSlot = Hull.PoolInsert(static_cast<IVP_Listener_Hull*>(Syn), Key);
    }
}

// FUN_06362a30. Delete every child from the top down (null entries skipped,
// elems re-read), report -n (n = the count on entry) through
// change_spawned_mindist_count, then clear the vector (elems is freed unless
// it is the inline this+0x90).
void IVP_Complex_Mindist::ClearChildren()
{
    const int32_t OldCount = static_cast<int32_t>(Children.n_elems);
    for (int32_t I = OldCount - 1; I >= 0; --I)
    {
        IVP_Collision* Child = Children.elems[I];
        if (Child != nullptr)
            delete Child;
    }
    change_spawned_mindist_count(-OldCount);
    Children.Clear();
}

// LAB_06362c00, RET 4: slot 0 of the +0x80 delegator sub-object. The same
// O(1) swap-with-last removal as IVP_OV_Element::remove_oo_collision
// (FUN_0635c250), on Children.
void IVP_Complex_Mindist::collision_is_going_to_be_deleted_event(IVP_Collision* Collision)
{
    // IndexInElement0 is trusted only if in range and pointing back here.
    int32_t Index = Collision->IndexInElement0;
    if (Index < 0 || Index >= static_cast<int32_t>(Children.n_elems) || Children.elems[Index] != Collision)
        Index = Collision->IndexInElement1;

    --Children.n_elems;
    const int32_t Last = static_cast<int32_t>(Children.n_elems);
    if (Last > Index) // signed
    {
        IVP_Collision* Moved = Children.elems[Last];
        Children.elems[Index] = Moved;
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

// FUN_06362ec0, slot 3 of the +0x80 sub-object. Retail asks the owning
// delegator TWICE when the first answer is positive.
int32_t IVP_Complex_Mindist::get_spawned_mindist_count()
{
    if (delegator->get_spawned_mindist_count() > 0)
        return delegator->get_spawned_mindist_count();
    return SpawnedMindistCount; // this+0x90
}

// LAB_06362ea0, RET 4, slot 2 of the +0x80 sub-object.
void IVP_Complex_Mindist::change_spawned_mindist_count(int32_t Change)
{
    SpawnedMindistCount += Change;
    delegator->change_spawned_mindist_count(Change);
}
