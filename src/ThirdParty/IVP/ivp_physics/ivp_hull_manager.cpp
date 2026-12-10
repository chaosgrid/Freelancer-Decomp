// IVP_Priority_Pool and IVP_Hull_Manager: the priority pool of the hull listeners, its insert,
// remove and shift, and the manager that walks and drains the active entries.
//
// Both classes are declared in src/include/IVP/ivp_real_object.h.
//
// Retail: Common.dll (Ipion physics), IVP_Hull_Manager.

#include "ivp_real_object.h"
#include "ivp_real_object_internal.h"
#include "ivp_environment.h"
#include "ivp_mindist_settings.h"
#include "../ivp_collision/ivp_mindist.h"

#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <cmath>

// ============================================================================
// IVP_Hull_Manager and its priority pool (see ivp_real_object.h).
// ============================================================================

// ----------------------------------------------------------------------------
// The shared pool ctor, run on IVP_Hull_Manager::Pool with capacity 8 and on
// the event pool of IVP_SimUnitManager_Construct with capacity 0x10.
// ----------------------------------------------------------------------------
// Retail: 0x06362ef0
void IVP_Priority_Pool::Init(uint16_t InitialCapacity)
{
    PoolCapacity = InitialCapacity;
    PoolEntries = static_cast<Entry*>(std::malloc(sizeof(Entry) * PoolCapacity));
    PoolCount = 0;    // done before the alloc in the original
    PoolFreeHead = 0; // set unconditionally, even for a zero-capacity pool, as in the original
    // Thread the free list through every slot (no null test on the
    // allocation), then terminate it at the last slot. Both callers pass a
    // non-zero capacity.
    for (uint32_t I = 0; I < PoolCapacity; ++I)
        PoolEntries[I].Next = static_cast<uint16_t>(I + 1);
    PoolEntries[PoolCapacity - 1].Next = 0xffff;
    PoolMinKey = BitsToFloat(0x501502f9); // the +1e10f "empty" sentinel
    PoolLiveIndex = 0xffff;
    PoolSortedHead = 0xffff;
}

// Retail: 0x06362f70
void IVP_Priority_Pool::Destroy()
{
    if (PoolEntries != nullptr)
    {
        std::free(PoolEntries);
        PoolEntries = nullptr;
    }
}

// The members before Pool are zeroed by the default member initializers,
// then the pool is built with capacity 8.
// Retail: 0x06352150
IVP_Hull_Manager::IVP_Hull_Manager()
    : Pool(static_cast<uint16_t>(8))
{
}

// The pool's destructor frees its entries.
// Retail: 0x063521b0
IVP_Hull_Manager::~IVP_Hull_Manager()
{
}

// No null test on the entries pointer, as in the original.
// Retail: 0x063521f0
void IVP_Hull_Manager::WalkActiveEntries()
{
    while (Pool.PoolCount > 0)
    {
        IVP_Listener_Hull* Listener = static_cast<IVP_Listener_Hull*>(Pool.PoolEntries[Pool.PoolLiveIndex].Payload);
        Listener->hull_manager_is_going_to_be_deleted_event(this);
    }
}

// Rebases the whole hull-value coordinate system to zero.
// Retail: 0x06352220
void IVP_Hull_Manager::DrainAndShift()
{
    const float NegDeltaA = -OuterValueAtLastEdit;
    const float NegDeltaB = -InnerValueAtLastEdit;

    uint16_t Index = Pool.PoolLiveIndex;
    while (Index != 0xffff)
    {
        // The original's null test on &Entries[Index] follows the read of its
        // Payload, so it can never stop the loop; not reproduced.
        Entry& E = Pool.PoolEntries[Index];
        void* Payload = E.Payload;
        const uint16_t NextIndex = E.Next; // read before E.Key changes, as in the original

        E.Key += NegDeltaA;

        static_cast<IVP_Listener_Hull*>(Payload)->hull_manager_is_reset(NegDeltaA, NegDeltaB);

        Index = NextIndex;
    }

    Pool.PoolMinKey += NegDeltaA;
    OuterValueAtLastEdit = 0.0f;
    InnerValueAtLastEdit = 0.0f;
    AccumulatedDeltaA += NegDeltaA;
}

// ----------------------------------------------------------------------------
// Every live entry sits on one ascending-by-Key doubly linked
// list (Next/Prev, head PoolLiveIndex, so the minimum is O(1)); some entries
// are also promoted onto an "express" list (ExpressNext/ExpressPrev, head
// PoolSortedHead) that the insert walk uses as a skip list. PoolMinKey
// caches the head's key.
// ----------------------------------------------------------------------------
// Retail: 0x06362f90
uint16_t IVP_Priority_Pool::Insert(void* Payload, float Key)
{
    ++PoolCount; // bumped before it is known whether the pool has to grow

    uint32_t NewIndex = 0;
    Entry* NewEntry = nullptr;

    if (PoolFreeHead != 0xffff)
    {
        // Pop the head of the free chain.
        NewIndex = PoolFreeHead;
        NewEntry = &PoolEntries[NewIndex];
        PoolFreeHead = NewEntry->Next;
    }
    else
    {
        // Grow. Allocates (Capacity+1)*2 entries but publishes a
        // capacity of Capacity*2+1, leaving one spare entry past the end.
        const uint16_t OldCapacity = PoolCapacity;
        Entry* NewEntries = static_cast<Entry*>(std::malloc(sizeof(Entry) * 2u * (static_cast<size_t>(OldCapacity) + 1u)));

        for (uint16_t I = 0; I < OldCapacity; ++I)
            NewEntries[I] = PoolEntries[I];

        PoolCapacity = static_cast<uint16_t>(OldCapacity * 2 + 1);
        if (PoolEntries != nullptr)
        {
            std::free(PoolEntries);
            PoolEntries = nullptr;
        }

        NewIndex = OldCapacity;               // the first brand-new slot is handed out
        NewEntry = &NewEntries[OldCapacity];
        PoolEntries = NewEntries;
        PoolFreeHead = static_cast<uint16_t>(OldCapacity + 1);

        for (uint32_t I = static_cast<uint32_t>(OldCapacity) + 1u; I < static_cast<uint32_t>(PoolCapacity); ++I)
            NewEntries[I].Next = static_cast<uint16_t>(I + 1);

        // The last declared slot terminates the free chain; unconditional, as
        // in the original, even when OldCapacity == 0 and it is the entry just
        // handed out.
        NewEntries[PoolCapacity - 1].Next = 0xffff;
    }

    // 0xfffe tags "not on the express list".
    NewEntry->Key = Key;
    NewEntry->Payload = Payload;
    NewEntry->ExpressNext = 0xfffe;

    // Key <= PoolMinKey (or NaN) makes the entry the new head. In an empty pool the entry is
    // the head whatever the key: the sorted insert below needs a live entry to start from.
    if (!(Key > PoolMinKey) || PoolLiveIndex == 0xffff)
    {
        PoolMinKey = Key;
        NewEntry->Next = PoolLiveIndex;
        if (PoolLiveIndex != 0xffff)
            PoolEntries[PoolLiveIndex].Prev = static_cast<uint16_t>(NewIndex);
        PoolLiveIndex = static_cast<uint16_t>(NewIndex);
        NewEntry->Prev = 0xffff;
        return static_cast<uint16_t>(NewIndex);
    }

    // ---- sorted-insert path ------------------------------------------------
    // Hop along the express list while its keys are below the new key (or
    // unordered), remembering the last express node (Anchor). StepBudget
    // starts at 3 and grows per hop; it is how many ascending-list hops count
    // as cheap enough not to promote a new express node.
    uint32_t ExpressCur = PoolSortedHead;
    uint32_t Anchor = PoolLiveIndex;
    int32_t StepBudget = 3;

    while (ExpressCur != 0xffff)
    {
        if (PoolEntries[ExpressCur].Key >= Key)
            break;
        ++StepBudget;
        Anchor = ExpressCur;
        ExpressCur = PoolEntries[ExpressCur].ExpressNext;
    }

    // Then walk the ascending list from Anchor.
    uint32_t Prev = Anchor;
    uint32_t Cur = PoolEntries[Anchor].Next;
    int32_t Hops = 0;
    bool FoundPosition = false;

    while (Cur != 0xffff)
    {
        ++Hops; // incremented before the comparison, as in the original
        // Key <= Entries[cur].Key (or unordered) is the insertion point.
        if (!(Key > PoolEntries[Cur].Key))
        {
            FoundPosition = true;
            break;
        }
        Prev = Cur;
        Cur = PoolEntries[Cur].Next;
    }

    if (FoundPosition)
    {
        // Splice between Prev and Cur.
        NewEntry->Next = PoolEntries[Prev].Next;                      // == Cur
        PoolEntries[Cur].Prev = static_cast<uint16_t>(NewIndex);
        NewEntry->Prev = static_cast<uint16_t>(Prev);
        PoolEntries[Prev].Next = static_cast<uint16_t>(NewIndex);
    }
    else
    {
        // Ran off the tail.
        NewEntry->Next = 0xffff;
        NewEntry->Prev = static_cast<uint16_t>(Prev);
        PoolEntries[Prev].Next = static_cast<uint16_t>(NewIndex);
    }

    // A walk longer than the budget promotes one node onto the express list.
    if (Hops <= StepBudget)
        return static_cast<uint16_t>(NewIndex);

    uint32_t Promote = Anchor;
    if (StepBudget > 2)
    {
        int32_t Remaining = StepBudget - 2;
        do
        {
            Promote = PoolEntries[Promote].Next;
            --Remaining;
        } while (Remaining != 0);
    }

    const uint16_t AnchorExpressNext = PoolEntries[Anchor].ExpressNext;
    Entry& PromotedEntry = PoolEntries[Promote];

    if (AnchorExpressNext == 0xfffe) // the anchor is not itself an express node
    {
        // Push the promoted node onto the front of the express list.
        PromotedEntry.ExpressNext = PoolSortedHead;
        PromotedEntry.ExpressPrev = 0xffff;
        if (PoolSortedHead != 0xffff)
            PoolEntries[PoolSortedHead].ExpressPrev = static_cast<uint16_t>(Promote);
        PoolSortedHead = static_cast<uint16_t>(Promote);
    }
    else
    {
        // Splice it in right after the anchor.
        PromotedEntry.ExpressNext = AnchorExpressNext;
        PromotedEntry.ExpressPrev = static_cast<uint16_t>(Anchor);
        if (AnchorExpressNext != 0xffff)
            PoolEntries[AnchorExpressNext].ExpressPrev = static_cast<uint16_t>(Promote);
        PoolEntries[Anchor].ExpressNext = static_cast<uint16_t>(Promote);
    }

    return static_cast<uint16_t>(NewIndex);
}

// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// Retail: 0x06363280
void IVP_Priority_Pool::Remove(uint16_t Slot)
{
    Entry& E = PoolEntries[Slot];

    const uint16_t PrevIndex = E.Prev;
    const uint16_t NextIndex = E.Next;

    if (PrevIndex != 0xffff)
    {
        PoolEntries[PrevIndex].Next = NextIndex;
        if (NextIndex != 0xffff)
            PoolEntries[NextIndex].Prev = PrevIndex;
    }
    else
    {
        // The head was removed: refresh the cached minimum from the new head.
        PoolLiveIndex = NextIndex;
        if (NextIndex != 0xffff)
        {
            PoolEntries[NextIndex].Prev = 0xffff;
            PoolMinKey = PoolEntries[NextIndex].Key;
        }
        else
        {
            // Empty pool: back to the ctor's +1e10f sentinel.
            PoolMinKey = BitsToFloat(0x501502f9);
        }
    }

    // Unlink from the express list unless never promoted (0xfffe).
    const uint16_t ExpressNext = E.ExpressNext;
    if (ExpressNext != 0xfffe)
    {
        const uint16_t ExpressPrev = E.ExpressPrev;
        if (ExpressNext != 0xffff)
            PoolEntries[ExpressNext].ExpressPrev = ExpressPrev;
        if (ExpressPrev == 0xffff)
            PoolSortedHead = ExpressNext;
        else
            PoolEntries[ExpressPrev].ExpressNext = ExpressNext;
    }

    // Back onto the free chain.
    E.Next = PoolFreeHead;
    --PoolCount;
    PoolFreeHead = Slot;
}
