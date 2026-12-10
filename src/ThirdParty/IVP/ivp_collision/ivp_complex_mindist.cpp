// IVP_Complex_Mindist: the recursive mindist that tracks a pair of ledge trees and spawns child
// mindists, its constructor, destructor, do_impact and the collision delegator callbacks.
//
// Declared in ivp_mindist.h.
//
// Retail: Common.dll (Ipion physics), IVP_Complex_Mindist.

#include "ivp_mindist.h"
#include "ivp_mindist_internal.h"
#include "../ivp_physics/ivp_mindist_settings.h"
#include "../ivp_physics/ivp_environment.h"
#include "../ivp_physics/ivp_ov_element.h" // IVP_Mindist_Manager
#include "../ivp_physics/ivp_material.h"
#include "ivp_listmanager_topology.h"
#include "../ivp_utility/ivp_core_trap.h"
#include "../ivp_utility/ivp_signed_byte.h"
#include "Common/PhySys.h"
#include "ivp_ledge_sweep_solver.h"
#include "ivp_mindist_create.h" // IVP_Create_Exact_Mindists (SpawnOrDeferChild)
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

// Helpers local to this file.
namespace
{

    // The radius of a ledge's ledgetree node, read through the ledge's
    // self-relative LedgetreeNodeOffset.
    inline float LedgetreeNodeRadius(const IVP_Compact_Ledge* Ledge)
    {
        const char* Base = reinterpret_cast<const char*>(Ledge);
        const IVP_Compact_Ledgetree_Node* const Node =
            reinterpret_cast<const IVP_Compact_Ledgetree_Node*>(Base + Ledge->LedgetreeNodeOffset);
        return Node->radius;
    }

    // The "does FeatureA or FeatureB win" decision shared by RecalcWinnerLedgePair and
    // exact_mindist_went_invalid: A flagged (SizeAndFlags & 3) and B not -> B (0); both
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

    // Used by IVP_Complex_Mindist::do_impact: bit 31 of the
    // OWNING TRIANGLE's TriInfo (the edge pointer masked to its triangle) --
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
// The hull pool is the IVP_Priority_Pool inside each object's hull manager
// (ivp_real_object.h).

// Retail: 0x06362ab0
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

// Children's own destructor clears the vector a second time; the
// IVP_Collision_Delegator and IVP_Ledge_Mindist base destructors do the rest
// of the teardown.
// Retail: 0x06362b50
IVP_Complex_Mindist::~IVP_Complex_Mindist()
{
    ClearChildren();
}

// The caller insert_lazy_mindist passes the manager; it is not read. Over the
// spawn cap -> return; else WinnerFlag, the intra-object collision range
// (get_coll_range_intra_objects), StateFlags = (x & 0xffd3ffff) | 0x100000,
// SpawnOrDeferChild(R0 + R1). No DetachMindist and no insert_hull_mindist here
// (unlike do_impact / exact_mindist_went_invalid).
// Retail: 0x06362840
void IVP_Complex_Mindist::RecalcWinnerLedgePair(IVP_Mindist_Manager* /*Manager*/)
{
    // PhySys world init copies PhySys::g_MaxSpawnedMindistCount into
    // max_spawned_mindist_count; the PhySys global is not read here.
    if (get_spawned_mindist_count() > G_IVP_MindistSettings.max_spawned_mindist_count) return;

    WinnerFlag = RecalcWinnerFlag(synapse[0].edge, synapse[1].edge);

    IVP_Real_Object* const Object0 = synapse[0].l_obj;
    float Range0;
    float Range1;
    Object0->environment->range_manager->get_coll_range_intra_objects(Object0, synapse[1].l_obj, &Range0, &Range1);
    StateFlags = (StateFlags & 0xffd3ffffu) | 0x100000u;
    SpawnOrDeferChild((float)((double)(Range0) + Range1));
}

// This class's do_impact override, dispatched by UpdatePerTick. A and B are
// ShapeTypeA and ShapeTypeB.
//   Over the spawn cap -> hand-off.
//   "Hand-off" = a direct call of the base IVP_Ledge_Mindist::do_impact,
//     skipping the epilogue.
//   A outside IVP_SYNAPSE_POINT..IVP_SYNAPSE_BALL -> null-store trap -> epilogue.
//   A = IVP_SYNAPSE_POINT / IVP_SYNAPSE_BALL: B out of range -> trap;
//     B = IVP_SYNAPSE_POINT / IVP_SYNAPSE_BALL -> hand-off;
//     B = IVP_SYNAPSE_EDGE FeatureB's own bit 31 (unmasked), B = IVP_SYNAPSE_POLY
//     FeatureB's triangle bit 31 (masked): set -> WinnerFlag 1, clear ->
//     hand-off.
//   A = IVP_SYNAPSE_EDGE: B = IVP_SYNAPSE_POINT / IVP_SYNAPSE_BALL FeatureA's
//     triangle bit 31: set -> 0, clear -> hand-off. B = IVP_SYNAPSE_EDGE: own
//     bits of B then A:
//     B clear & A set -> 0, both clear -> hand-off, B set & A clear -> 1,
//     both set -> radius(ledgeA) <= radius(ledgeB) or unordered -> 1,
//     A > B -> 0.
//     Any other B -> null-store trap -> epilogue.
//   A = IVP_SYNAPSE_POLY: FeatureA's triangle bit 31: set -> 0, clear -> hand-off.
//   Epilogue: DetachMindist (env's manager), the intra-object
//     range, insert_hull_mindist(R0 + R1), StateFlags = (x & 0xffd3ffff) |
//     0x100000, SpawnOrDeferChild(R0 + R1).
// Retail: 0x06362650
void IVP_Complex_Mindist::do_impact()
{
    if (get_spawned_mindist_count() > G_IVP_MindistSettings.max_spawned_mindist_count)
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
            // Any other ShapeTypeB: the same null-store trap.
            IVP_CoreTrap();
        }
    }

    // Shared epilogue.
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

// Over the spawn cap -> detach and insert_invalid_mindist; else
// RecalcWinnerFlag and the do_impact epilogue, with DetachMindist on the
// ARGUMENT rather than the environment's manager.
// Retail: 0x06362920
void IVP_Complex_Mindist::exact_mindist_went_invalid(IVP_Mindist_Manager* Manager)
{
    if (get_spawned_mindist_count() > G_IVP_MindistSettings.max_spawned_mindist_count)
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

// With w = WinnerFlag: the losing side's ledge
// is the single ledge, the winning side's the root, and IVP_Create_Exact_Mindists
// re-synchronises Children with this object's IVP_Collision_Delegator base as
// delegator; the change in count goes to change_spawned_mindist_count. As in the
// original, w is not range-checked (the recalc family writes 0 / 1 before calling).
// Retail: 0x06362c70
void IVP_Complex_Mindist::SpawnOrDeferChild(float Radius)
{
    IVP_Real_Object* const Object1 = synapse[1].l_obj; // read before the cap test
    IVP_Real_Object* const Object0 = synapse[0].l_obj;
    if (get_spawned_mindist_count() > G_IVP_MindistSettings.max_spawned_mindist_count) return;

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

// Drop back out of complex/recursive tracking, then clear bits
// 12/13 of StateFlags.
// Retail: 0x06362d60
void IVP_Complex_Mindist::DeactivateToSimple()
{
    ClearChildren();
    IVP_Mindist_Manager* const Manager = synapse[0].l_obj->environment->mindist_manager;
    Manager->remove_hull_mindist(this);
    Manager->insert_exact_mindist_no_recalc(this);
    StateFlags &= 0xffffcfffu;
}

// The library's rec_hull_limit_exceeded_event, reached from
// IVP_Ledge_Mindist::hull_limit_exceeded_event when
// (StateFlags & 0x3c0000) == 0x100000. A valid mindist whose SeparationGap
// exceeds G_IVP_MindistSettings.friction_dist (<= or unordered skips) drops back to
// simple tracking; otherwise ++env->range_intra_exceeded, respawn the
// children, and re-key both hull pool entries by the intra-object ranges
// (`now` read once; each key unrounded until stored).
// Retail: 0x06362d90
void IVP_Complex_Mindist::RecalcAndMaybeDeactivate()
{
    recalc_mindist(); // result unused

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

// Delete every child from the top down (null entries skipped,
// elems re-read), report -n (n = the count on entry) through
// change_spawned_mindist_count, then clear the vector (elems is freed unless
// it is the vector's inline storage).
// Retail: 0x06362a30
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

// The IVP_Collision_Delegator callback. The same O(1) swap-with-last removal
// as IVP_OV_Element::remove_oo_collision, on Children.
// Retail: 0x06362c00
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

// As in the original, the owning delegator is asked TWICE when the first
// answer is positive.
// Retail: 0x06362ec0
int32_t IVP_Complex_Mindist::get_spawned_mindist_count()
{
    if (delegator->get_spawned_mindist_count() > 0)
        return delegator->get_spawned_mindist_count();
    return SpawnedMindistCount;
}

// Retail: 0x06362ea0
void IVP_Complex_Mindist::change_spawned_mindist_count(int32_t Change)
{
    SpawnedMindistCount += Change;
    delegator->change_spawned_mindist_count(Change);
}
