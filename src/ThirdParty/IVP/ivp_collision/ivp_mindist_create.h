// Declaration of IVP_Create_Exact_Mindists: brings an object pair's list of exact mindists up to
// date with the ledge pairs that are now close to each other.
//
// Existing IVP_Collision records whose ledge pair is still wanted are kept, the others deleted,
// and a new IVP_Ledge_Mindist or IVP_Complex_Mindist is created for every new pair. Callers are
// the OO watcher and IVP_Complex_Mindist.
//
// Retail: Common.dll (Ipion physics), IVP_Mindist_Manager::create_exact_mindists.

#pragma once

#include <cstdint>

#include "../ivp_utility/ivp_u_vector.h"

class IVP_Real_Object;
class IVP_Compact_Ledge;
class IVP_Collision;
class IVP_Collision_Delegator;

// ============================================================================
// The library's static IVP_Mindist_Manager::create_exact_mindists, kept a free
// function.
//
// Re-synchronises `Mindists` (an IVP_U_Vector of IVP_Collision records whose
// two back-indices IndexInElement0/1 are kept in step, the "fvector"
// convention) with the set of ledge pairs that are now within `ScanRadius` of
// each other: existing records whose ledge pair is still wanted are kept
// (compacted to the front), the rest are deleted, and a new IVP_Ledge_Mindist
// or IVP_Complex_Mindist is created for every new pair, with `Delegator` as
// its delegator.
//
// Ledge sources per side: the side's single ledge if given (SingleLedge0/1),
// otherwise the object's surface manager's get_all_ledges_within_radius
// around the OTHER object's predicted core position, in the object's own space,
// with RootLedge0/1 as the root and the other side's single ledge as the
// reference ledge.
//
// Callers: the OO watcher (its own mindist list, no single or root ledges,
// itself as delegator) and IVP_Complex_Mindist.
// ============================================================================
void IVP_Create_Exact_Mindists(IVP_Real_Object* Object0, IVP_Real_Object* Object1, float ScanRadius,
                               IVP_U_Vector<IVP_Collision>* Mindists,
                               const IVP_Compact_Ledge* SingleLedge0, const IVP_Compact_Ledge* SingleLedge1,
                               const IVP_Compact_Ledge* RootLedge0, const IVP_Compact_Ledge* RootLedge1,
                               IVP_Collision_Delegator* Delegator);

// The {table, mask, heap flag} open-addressing table of int16 record indices
// both IVP_Create_Exact_Mindists and IVP_Mindist_Manager::RecheckOvElement
// keep on the stack. Its destructor frees the table only when it was heap
// allocated and is non-null, then nulls it. Name is this port's own.
struct FCollisionIndexTable
{
    int16_t* Table = nullptr;
    int32_t Mask = 0;
    int32_t bHeap = 0;

    ~FCollisionIndexTable();
};

// Swap two slots of a collision fvector and repair each moved record's
// back-index (IndexInElement0 if it equals the old slot, else
// IndexInElement1). Callers: IVP_Create_Exact_Mindists and
// IVP_Mindist_Manager::RecheckOvElement.
void IVP_SwapCollisionSlots(IVP_U_Vector<IVP_Collision>* Vector, int32_t IndexA, int32_t IndexB);
