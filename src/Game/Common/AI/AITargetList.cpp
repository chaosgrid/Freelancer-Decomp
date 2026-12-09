// The AI's list of hostile candidate targets (building it from the scan list and finding the
// closest hostile or trailing ship in it) and AITarget, the AI's cached record of one target.
//
// The list functions are members of SystemManagerTimerTable (SystemManager+0x34) and
// AITargetVector; the class write-up is in AITargetList.h. AITarget (the 0x88-byte
// record) is declared in Common/SystemManager.h; its init, position and flag refresh, cached
// attitude range and effective radius are defined here.
//
// Retail: Common.dll.

#include "AITargetList.h"

#include "Common/AISteer.h"
#include "Common/SystemManager.h"   // SystemManager (Watcher at +0x08, owner AITarget at +0x14FC)
#include "Common/CmnMisc.h"
#include "AISteerInternal.h"

#include <cfloat>
#include <cstring>
#include <new>

// See AITargetList.h for the cluster writeup and per-function derivations.

// Sets +0x80 / +0x84 and clears the four guard bytes +0x7c..+0x7f (retail order
// 7d, 7c, 7e, 7f; no observable difference).
// Retail: 0x062d09b0
void AITarget::Init(IObjInspect const* newAttitudeRef, IObjInspect const* newIface)
{
    AttitudeRefIface = const_cast<IObjInspect*>(newAttitudeRef);
    Iface = const_cast<IObjInspect*>(newIface);
    AttitudeValid = 0;
    FlagsValid = 0;
    PosValid = 0;
    CornersValid = 0;
}

// Retail raises posValid before the vcall, unlike the get_type refresh below
// which raises it after -- reproduced as written, since a re-entrant call would see a
// different guard state. No null test on Iface.
// Retail: 0x062c47c0
void AITarget::RefreshPos()
{
    if (PosValid != 0)
        return;
    PosValid = 1;
    Iface->GetPhysicalRadius(CachedRadius, CachedPos);
}

// get_type is Iface slot 0x88. No null test.
// Retail: 0x062ca1b0
unsigned AITarget::GetFlags()
{
    if (FlagsValid == 0)
    {
        Iface->GetType(CachedFlags);
        FlagsValid = 1;
    }
    return CachedFlags;
}

// Catalogued with the IUStateGraph cluster (see AISteerInternal.h), but
// it is a lazily cached accessor on the same Elem record, so it lives with the other
// AITarget members.
// Retail: 0x062e6a80
void AITarget::GetCachedRange(float* outLow, float* outHigh)
{
    if (AttitudeValid == 0)
    {
        IObjInspect* const refIface = AttitudeRefIface;
        IObjInspect* const otherIface = Iface;

        CachedAttitude = 0.0f;
        CachedReverseAttitude = 0.0f;

        if (refIface != nullptr && otherIface != nullptr)
        {
            // Slot 27; 0 on success.
            int const result = refIface->GetAttitudeTowardsSymmetrical(
                CachedAttitude, otherIface, CachedReverseAttitude);
            if (result != 0)
            {
                // Retail re-zeroes both on failure (redundant, kept).
                CachedAttitude = 0.0f;
                CachedReverseAttitude = 0.0f;
            }
        }

        AttitudeValid = 1; // regardless of success/failure
    }

    *outLow = CachedAttitude;
    *outHigh = CachedReverseAttitude;
}

// Retail reuses its own incoming parameter slot as get_atmosphere_range's
// out-parameter. AITarget::RefreshPos is inlined.
// Retail: 0x062e6070
float GetAITargetEffectiveRadius(AITarget* target)
{
    target->RefreshPos();

    // Snapshotted before the second vtable call.
    float const radius = target->CachedRadius;

    // Pre-zeroed, so a failing get_atmosphere_range (Iface +0x140, no null test, return
    // ignored) yields 0.0f.
    float atmosphereRange = 0.0f;
    target->Iface->GetAtmosphereRange(atmosphereRange);

    // Equal and unordered return the radius.
    return (atmosphereRange > radius) ? atmosphereRange : radius;
}

// Helpers local to this file.
namespace
{
    // A BaseWatcher stores its target's Watchable sub-object; this is the object that holds it,
    // or null. Retail re-tests the downcast result against null as well, which only a target
    // address of 8 could fail, and no object lies there.
    IObjInspect* RecoverObjInspect(CWatchable const* watched)
    {
        return ObjRwFromWatchable(watched);
    }

    // SystemManager+0x14FC: the owner's own AITarget record (SystemManager::SelfTarget).
    AITarget* OwnerElementOf(SystemManager* sys)
    {
        return &sys->SelfTarget;
    }

    // Inlined identically in FUN_062e7820 and FUN_062e8280; FUN_062e6a80 (AITarget::GetCachedRange) is
    // the out-of-line variant that also hands the pair back. Slot +0x6C
    // (get_attitude_towards_symmetrical) returns 0 on success; on failure, or when either
    // interface is null, both cached values are 0.0f.
    void RefreshCachedAttitude(AITarget* elem)
    {
        if (elem->AttitudeValid != 0)
        {
            return;
        }

        IObjInspect* const refIface = elem->AttitudeRefIface;
        IObjInspect* const other = elem->Iface;

        elem->CachedAttitude = 0.0f;
        elem->CachedReverseAttitude = 0.0f;

        if (refIface != nullptr && other != nullptr)
        {
            int const result = refIface->GetAttitudeTowardsSymmetrical(
                elem->CachedAttitude, other, elem->CachedReverseAttitude);
            if (result != 0)
            {
                elem->CachedAttitude = 0.0f;
                elem->CachedReverseAttitude = 0.0f;
            }
        }
        else
        {
            elem->CachedAttitude = 0.0f;
            elem->CachedReverseAttitude = 0.0f;
        }

        elem->AttitudeValid = 1;
    }

    // .rdata:063a0790 == 0xBF19999A.
    float const HOSTILE_ATTITUDE_STRICT = -0.6f;
    // .rdata:063a0794 == 0xBE4CCCCD.
    float const HOSTILE_ATTITUDE_LOOSE = -0.2f;
    // The object-type mask SystemManagerTimerTable::BuildAITargetList scans and filters with
    // (0x7FFFFF minus bit 0x200).
    unsigned const SCAN_TYPE_MASK = OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK;
    // The narrower "ship-ish" mask both scan loops re-test each candidate against.
    unsigned const SHIP_TYPE_MASK = OBJ_SHIP_MASK;
    // .rdata:0x47C35000 -- SystemManagerTimerTable::FindClosestHostileTarget's seed distance.
    float const MAX_CONSIDERED_DISTANCE = 100000.0f;
} // namespace

AITargetList* GetAITargetList(SystemManager* sys)
{
    // Every retail call site spells this out as `ADD reg,0x34`; AITargetList is
    // SystemManagerTimerTable.
    return &sys->Timers;
}

// Retail: 0x062ed0d0
unsigned ElemVectorSize(AITargetVector const* vector)
{
    AITarget const* const begin = vector->Begin;
    if (begin == nullptr)
        return 0;

    return (unsigned)(vector->End - begin);
}

// Retail skips the copy for a null Dest but still advances both pointers; only
// matters if DestBegin starts null -- reproduced as-is.
// Retail: 0x062ed100
void CopyElemRange(void const* srcBegin, void const* srcEnd, void* destBegin)
{
    unsigned char const* src = static_cast<unsigned char const*>(srcBegin);
    unsigned char const* const end = static_cast<unsigned char const*>(srcEnd);
    unsigned char* dest = static_cast<unsigned char*>(destBegin);

    while (src != end)
    {
        if (dest != nullptr)
            std::memcpy(dest, src, g_ElemStride);
        src += g_ElemStride;
        dest += g_ElemStride; // unconditional in retail, even on the null-Dest iteration
    }
}

// The compiler-generated destroy-a-range helper (an ICF fold shared with
// `JustifyNode::Execute`). AITarget has no destructor, so it does nothing per
// element. Kept as a real call so the two sites that use it stay legible.
// Retail: 0x0628f050
void DestroyAITargetRange(AITargetVector* self, AITarget* first, AITarget* last)
{
    (void)self;
    (void)first;
    (void)last;
}

// The inlined `erase(begin(), end())` (in FUN_062e7580). Its `rep movsd` shift loop is dead:
// the source cursor is seeded from End (0x062e75a0) and compared against End. What survives
// is the destroy-range call and `End = Begin`.
void ClearAITargetVector(AITargetVector* self)
{
    AITarget* const first = self->Begin;
    DestroyAITargetRange(self, first, self->End);
    self->End = first;
}

// The same dead shift loop as above; unlike ClearAITargetVector, retail makes no
// DestroyAITargetRange call here.
// Retail: 0x062e77e0
void SystemManagerTimerTable::ResetAITargetList()
{
    m_Built = 0;
    m_Targets.End = m_Targets.Begin;
}

void SystemManagerTimerTable::ClearAITargetList()
{
    m_Built = 0;
    ClearAITargetVector(&m_Targets);
}

// MSVC 7.0's `std::vector<AITarget>::insert(Where, Count, Value)` /
// `_Insert_n`, all three branches.
//
// Every element move in retail is a 0x22-dword `rep movsd` guarded by the same null-Dest test
// CopyElemRange has. No branch here can reach a null cursor once the allocation succeeded, so
// the memcpy calls below are unconditional.
// Retail: 0x062ed140
void AITargetVector::InsertAITargets(AITarget* where, unsigned count, AITarget const& value)
{
    // Count is retail's size_type: every compare against it is unsigned.
    int const capacityRoom = (int)(Cap - End);

    if ((unsigned)capacityRoom < count)
    {
        // --- Branch 1 (0x062ed172): reallocate. ---
        unsigned size = 0;
        unsigned growth = count;
        if (Begin != nullptr)
        {
            size = (unsigned)(End - Begin);
            // max(Size, Count).
            if (count < size)
            {
                growth = size;
            }
        }

        int const newCapacity = (int)(size + growth);
        int const allocCount = (newCapacity >= 0) ? newCapacity : 0;
        AITarget* const newBuf = static_cast<AITarget*>(
            ::operator new((std::size_t)allocCount * g_ElemStride));

        // [Begin, Where) -> NewBuf
        AITarget* dest = newBuf;
        for (AITarget* src = Begin; src != where; ++src, ++dest)
        {
            *dest = *src;
        }
        // Count copies of Value
        for (unsigned filled = 0; filled < count; ++filled, ++dest)
        {
            *dest = value;
        }
        // [Where, End) -> after the inserted block
        for (AITarget* src = where; src != End; ++src, ++dest)
        {
            *dest = *src;
        }

        // Raw operator delete (0x06391d5a); retail does not call the destroy-range helper here.
        ::operator delete(Begin);

        Cap = newBuf + newCapacity;
        // Recomputed from the old Begin/End, still in place at this point.
        unsigned oldSize = 0;
        if (Begin != nullptr)
        {
            oldSize = (unsigned)(End - Begin);
        }
        Begin = newBuf;
        End = newBuf + (oldSize + count);
        return;
    }

    unsigned const tailLength = (unsigned)(End - where);

    if (tailLength < count)
    {
        // --- Branch 2 (0x062ed2d3): in place, but more new elements than
        // existing tail elements. ---
        AITarget* dest = where + count;
        for (AITarget* src = where; src != End; ++src, ++dest)
        {
            *dest = *src;
        }

        // Fill the (Count - TailLength) slots past the old End, then [Where, old End).
        AITarget* fill = End;
        for (unsigned extra = count - tailLength; extra != 0; --extra, ++fill)
        {
            *fill = value;
        }
        for (AITarget* slot = where; slot != End; ++slot)
        {
            *slot = value;
        }

        End += count;
        return;
    }

    // --- Branch 3 (0x062ed3ae): in place, enough existing tail elements. ---
    if (count == 0)
    {
        return;
    }

    // Move the last Count elements past End, then shift the remainder of the
    // tail right (backwards, to stay overlap-safe), then fill the hole.
    AITarget* dest = End;
    for (AITarget* src = End - count; src != End; ++src, ++dest)
    {
        *dest = *src;
    }

    AITarget* back = End;
    AITarget* src = End - count;
    while (src != where)
    {
        --src;
        --back;
        *back = *src;
    }

    for (AITarget* slot = where; slot != where + count; ++slot)
    {
        *slot = value;
    }

    End += count;
}

// See AITargetList.h.
// Retail: 0x062e7580
AITargetVector* SystemManagerTimerTable::BuildAITargetList()
{
    AITargetVector* const vec = &m_Targets;

    // A non-persistent list is thrown away before anything else.
    if (m_KeepCache == 0)
    {
        ClearAITargetVector(vec);
    }

    // A persistent list that has already been built stands.
    if (m_Built != 0 && m_KeepCache != 0)
    {
        return vec;
    }

    SystemManager* const sys = m_Owner;
    m_Built = 1;

    // Zeroed, then filled as get_scanlist's out-parameter (through a LEA'd address, so the
    // only direct access to the slot is the zeroing).
    ScanList const* list = nullptr;

    IObjInspect* const ownerObj = RecoverObjInspect(sys->Watcher.Target());
    if (ownerObj == nullptr)
    {
        return vec;
    }

    // Retail masks an uninitialised stack local (`Flags &= 0xF8`, `EquipFlags &= 0xE0000000`,
    // the inlined EquipStatus ctor clearing its bitfields). The only bit read here is 0x02,
    // which that mask clears, so a full zero-init is equivalent.
    EquipStatus status;
    status.Flags = 0;
    status.EquipFlags = 0;
    ownerObj->GetEquipmentStatus(status, m_ScannerEquipID);
    if ((status.Flags & EQUIP_STATUS_FLAG_DESTROYED) != 0)
    {
        return vec;
    }

    // Retail re-reads the watcher and, unlike the first read, calls get_scanlist through the
    // adjusted pointer without testing it.
    IObjInspect* const ownerObjAgain = RecoverObjInspect(sys->Watcher.Target());
    if (ownerObjAgain->GetScanlist(list, SCAN_TYPE_MASK, m_KeepCache != 0) != 0)
    {
        return vec;
    }

    // Reserve exactly List->Count elements when the capacity (not the size) falls short.
    // Hand-rolled, not a vector::reserve call.
    int const wanted = list->GetCount();
    int capacity = 0;
    if (vec->Begin != nullptr)
    {
        capacity = (int)(vec->Cap - vec->Begin);
    }
    // Unsigned compare.
    if ((unsigned)capacity < (unsigned)wanted)
    {
        int const allocCount = (wanted >= 0) ? wanted : 0;
        AITarget* const newBuf = static_cast<AITarget*>(
            ::operator new((std::size_t)allocCount * g_ElemStride));

        CopyElemRange(vec->Begin, vec->End, newBuf);
        DestroyAITargetRange(vec, vec->Begin, vec->End);
        ::operator delete(vec->Begin);

        vec->Cap = newBuf + wanted;
        // ElemVectorSize still sees the old Begin/End here.
        unsigned const oldSize = ElemVectorSize(vec);
        vec->End = newBuf + oldSize;
        vec->Begin = newBuf;
    }

    // One pass over the scanner's result table; List->Count is re-read every iteration, as
    // retail does.
    for (int index = 0; index < list->GetCount(); ++index)
    {
        IObjInspect* const candidate = RecoverObjInspect(list->GetEntries()[index].Target());
        if (candidate == nullptr)
        {
            continue;
        }

        // Retail builds this record on its own stack and leaves everything
        // except the six fields below indeterminate; the four guard bytes
        // make that harmless, but the port zero-fills to stay defined.
        AITarget local;
        std::memset(&local, 0, sizeof(local));
        local.AttitudeRefIface = RecoverObjInspect(m_Owner->Watcher.Target());
        local.Iface = candidate;
        local.AttitudeValid = 0;
        local.FlagsValid = 0;
        local.PosValid = 0;
        local.CornersValid = 0;

        candidate->GetType(local.CachedFlags);
        local.FlagsValid = 1;   // set before the filter branch in retail, not after
        if ((local.CachedFlags & SCAN_TYPE_MASK) == 0)
        {
            continue;
        }

        vec->InsertAITargets(vec->End, 1, local);
    }

    return vec;
}

// The body of IBehaviorManager::get_closest_trailing_ship.
// Retail: 0x062e7820
float SystemManagerTimerTable::GetClosestTrailingShipDistance()
{
    // Returned unchanged when nothing qualifies.
    float best = FLT_MAX;

    // The list is reached through the owner (Owner+0x34), not through `this`.
    AITargetVector* const vec = m_Owner->Timers.BuildAITargetList();
    SystemManager* const sys = m_Owner;
    AITarget* const ownerElem = OwnerElementOf(sys);

    for (AITarget* elem = vec->Begin; elem != vec->End; ++elem)
    {
        if ((elem->GetFlags() & SHIP_TYPE_MASK) == 0)
        {
            continue;
        }

        if (elem->Iface->IsPlayer())
        {
            continue;
        }

        // get_target (+0x074).
        IObjRW* candidateTarget = nullptr;
        elem->Iface->GetTarget(candidateTarget);
        if (candidateTarget == nullptr)
        {
            continue;
        }

        // Equal ids mean the candidate is currently targeting us.
        unsigned const ownerID = ownerElem->Iface->GetID();
        unsigned const candidateTargetID = candidateTarget->GetID();
        if (candidateTargetID != ownerID)
        {
            continue;
        }

        if (!IsTargetCoAlignedAndAhead(elem, ownerElem, 0.0f))
        {
            continue;
        }

        RefreshCachedAttitude(elem);
        if (!(elem->CachedAttitude <= HOSTILE_ATTITUDE_LOOSE))
        {
            continue;
        }

        // Retail's guard here is Sys+0x157A, OwnerElem->PosValid.
        ownerElem->RefreshPos();
        elem->RefreshPos();

        // Retail's inlined 0x5F3759DF Newton step: everything stays on the x87 stack except
        // the bit-hack input; 0.5f at DAT_0639c13c, 1.5f at DAT_0639e6d0.
        double const dx = (double)elem->CachedPos.x - ownerElem->CachedPos.x;
        double const dy = (double)elem->CachedPos.y - ownerElem->CachedPos.y;
        double const dz = (double)elem->CachedPos.z - ownerElem->CachedPos.z;
        double const distanceSq = (dz * dz + dy * dy) + dx * dx;
        double const distance = CmnAiSteer::InlineFastLength(distanceSq);

        // Only strictly less is taken.
        if (distance < best)
        {
            best = (float)distance;
        }
    }

    return best;
}

// A method of AITargetList itself: SystemManagerTimerTable::BuildAITargetList gets `this` unchanged, no
// +0x34 adjustment.
// Retail: 0x062e8280
IObjInspect* SystemManagerTimerTable::FindClosestHostileTarget(float maxClearance)
{
    IObjInspect* bestIface = nullptr;
    // Anything farther than 100000 is never returned.
    float bestDistance = MAX_CONSIDERED_DISTANCE;

    // The owner's own position is fetched before the list is (re)built.
    IObjInspect* const ownerObj = RecoverObjInspect(m_Owner->Watcher.Target());
    Vector ownerPosition;
    GetIfacePositionOrZero(&ownerPosition, ownerObj);

    AITargetVector* const vec = BuildAITargetList();
    AITarget* const ownerElem = OwnerElementOf(m_Owner);

    for (AITarget* elem = vec->Begin; elem != vec->End; ++elem)
    {
        if ((elem->GetFlags() & SHIP_TYPE_MASK) == 0)
        {
            continue;
        }

        RefreshCachedAttitude(elem);
        if (!(elem->CachedAttitude <= HOSTILE_ATTITUDE_STRICT))
        {
            continue;
        }

        // A negative MaxClearance skips the clearance gate ("nearest hostile at any range").
        if (!(maxClearance < 0.0f))
        {
            if (!(GetInterceptClearance(ownerElem, elem) < maxClearance))
            {
                continue;
            }
        }

        elem->RefreshPos();

        // Distance3 (FUN_062e4f20). The unrounded result is compared (strictly less) and
        // rounded to float only when taken.
        double const distance = Distance3(&ownerPosition, &elem->CachedPos);
        if (distance < bestDistance)
        {
            bestDistance = (float)distance;
            bestIface = elem->Iface;
        }
    }

    return bestIface;
}
