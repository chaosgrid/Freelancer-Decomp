// The AI's list of hostile candidate targets (building it from the scan list and finding the
// closest hostile or trailing ship in it) and AITarget, the AI's cached record of one target.
//
// The list functions are members of SystemManagerTimerTable and AITargetVector; the class
// write-up is in AITargetList.h. AITarget is declared in Common/SystemManager.h; its init, position and flag refresh, cached
// attitude range and effective radius are defined here.
//
// Retail: Common.dll.

#include "AITargetList.h"

#include "Common/AISteer.h"
#include "Common/SystemManager.h"
#include "Common/CmnMisc.h"
#include "AISteerInternal.h"

#include <cfloat>
#include <cstring>
#include <new>

// Sets the attitude reference and the target interface and clears the four cache guards.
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

// Raises PosValid before the call, unlike GetFlags, which raises FlagsValid after it, as in
// the original: a re-entrant call would see a different guard state. No null test on Iface.
// Retail: 0x062c47c0
void AITarget::RefreshPos()
{
    if (PosValid != 0)
        return;
    PosValid = 1;
    Iface->GetPhysicalRadius(CachedRadius, CachedPos);
}

// No null test on Iface.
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

// The attitude pair towards the target (CachedAttitude, CachedReverseAttitude), queried on
// first use and cached.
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
            // 0 on success.
            int const result = refIface->GetAttitudeTowardsSymmetrical(
                CachedAttitude, otherIface, CachedReverseAttitude);
            if (result != 0)
            {
                // Both are zeroed again on failure, as in the original (redundant).
                CachedAttitude = 0.0f;
                CachedReverseAttitude = 0.0f;
            }
        }

        AttitudeValid = 1; // regardless of success/failure
    }

    *outLow = CachedAttitude;
    *outHigh = CachedReverseAttitude;
}

// The larger of the target's physical radius and its atmosphere range.
// Retail: 0x062e6070
float GetAITargetEffectiveRadius(AITarget* target)
{
    target->RefreshPos();

    // Read before the atmosphere range query.
    float const radius = target->CachedRadius;

    // Pre-zeroed, so a failing GetAtmosphereRange (no null test, result ignored) yields 0.0f.
    float atmosphereRange = 0.0f;
    target->Iface->GetAtmosphereRange(atmosphereRange);

    // Equal and unordered return the radius.
    return (atmosphereRange > radius) ? atmosphereRange : radius;
}

// Helpers local to this file.
namespace
{
    // A BaseWatcher stores its target's CWatchable sub-object; this is the object that holds it,
    // or null. The original also tests the downcast result for null, which only an object at
    // address 8 could fail, and no object lies there.
    IObjInspect* RecoverObjInspect(CWatchable const* watched)
    {
        return ObjRwFromWatchable(watched);
    }

    // The owner's own AITarget record (SystemManager::SelfTarget).
    AITarget* OwnerElementOf(SystemManager* sys)
    {
        return &sys->SelfTarget;
    }

    // The cache refresh of AITarget::GetCachedRange without handing the pair back, used by
    // GetClosestTrailingShipDistance and FindClosestHostileTarget.
    // GetAttitudeTowardsSymmetrical returns 0 on success; on failure, or when either interface
    // is null, both cached values are 0.0f.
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

    float const HOSTILE_ATTITUDE_STRICT = -0.6f;
    float const HOSTILE_ATTITUDE_LOOSE = -0.2f;
    // The object-type mask SystemManagerTimerTable::BuildAITargetList scans and filters with
    // (0x7FFFFF minus bit 0x200).
    unsigned const SCAN_TYPE_MASK = OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK;
    // The narrower "ship-ish" mask both scan loops re-test each candidate against.
    unsigned const SHIP_TYPE_MASK = OBJ_SHIP_MASK;
    // SystemManagerTimerTable::FindClosestHostileTarget's seed distance.
    float const MAX_CONSIDERED_DISTANCE = 100000.0f;
} // namespace

AITargetList* GetAITargetList(SystemManager* sys)
{
    // AITargetList is the owner's SystemManagerTimerTable.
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

// Skips the copy for a null destination but still advances both pointers, as in the
// original; this matters only when destBegin starts null.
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

// The vector's destroy-a-range step. AITarget has no destructor, so it does nothing per
// element. Kept as a real call so the two sites that use it stay legible.
// Retail: 0x0628f050
void DestroyAITargetRange(AITargetVector* self, AITarget* first, AITarget* last)
{
    (void)self;
    (void)first;
    (void)last;
}

// The `erase(begin(), end())` at the start of BuildAITargetList. The original's element shift
// loop starts and ends at End and never runs; what remains is the destroy-range call and
// `End = Begin`.
void ClearAITargetVector(AITargetVector* self)
{
    AITarget* const first = self->Begin;
    DestroyAITargetRange(self, first, self->End);
    self->End = first;
}

// Empties the list like ClearAITargetVector, but without the DestroyAITargetRange call, as
// in the original.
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

// The original standard library's `std::vector<AITarget>::insert(where, count, value)`, all
// three branches.
//
// The original guards every element copy with the same null-destination test CopyElemRange
// has. No branch here can reach a null cursor once the allocation succeeded, so the copies
// below are unconditional.
// Retail: 0x062ed140
void AITargetVector::InsertAITargets(AITarget* where, unsigned count, AITarget const& value)
{
    // count is a size_type: every compare against it is unsigned.
    int const capacityRoom = (int)(Cap - End);

    if ((unsigned)capacityRoom < count)
    {
        // --- Branch 1: reallocate. ---
        unsigned size = 0;
        unsigned growth = count;
        if (Begin != nullptr)
        {
            size = (unsigned)(End - Begin);
            // max(size, count).
            if (count < size)
            {
                growth = size;
            }
        }

        int const newCapacity = (int)(size + growth);
        int const allocCount = (newCapacity >= 0) ? newCapacity : 0;
        AITarget* const newBuf = static_cast<AITarget*>(
            ::operator new((std::size_t)allocCount * g_ElemStride));

        // [Begin, where) -> newBuf
        AITarget* dest = newBuf;
        for (AITarget* src = Begin; src != where; ++src, ++dest)
        {
            *dest = *src;
        }
        // count copies of value
        for (unsigned filled = 0; filled < count; ++filled, ++dest)
        {
            *dest = value;
        }
        // [where, End) -> after the inserted block
        for (AITarget* src = where; src != End; ++src, ++dest)
        {
            *dest = *src;
        }

        // Raw operator delete; the original does not call the destroy-range helper here.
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
        // --- Branch 2: in place, but more new elements than
        // existing tail elements. ---
        AITarget* dest = where + count;
        for (AITarget* src = where; src != End; ++src, ++dest)
        {
            *dest = *src;
        }

        // Fill the (count - tailLength) slots past the old End, then [where, old End).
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

    // --- Branch 3: in place, enough existing tail elements. ---
    if (count == 0)
    {
        return;
    }

    // Move the last count elements past End, then shift the remainder of the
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

// Builds the list of hostile candidates from the owner's scan list and returns it. A list
// kept between calls (m_KeepCache) is built once; any other list is rebuilt on every call.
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

    // Zeroed, then filled by GetScanlist.
    ScanList const* list = nullptr;

    IObjInspect* const ownerObj = RecoverObjInspect(sys->Watcher.Target());
    if (ownerObj == nullptr)
    {
        return vec;
    }

    // The original's EquipStatus constructor clears only its bitfields and leaves the rest
    // unset. The only bit read here, EQUIP_STATUS_FLAG_DESTROYED, is among the cleared ones,
    // so a full zero-init is equivalent.
    EquipStatus status;
    status.Flags = 0;
    status.EquipFlags = 0;
    ownerObj->GetEquipmentStatus(status, m_ScannerEquipID);
    if ((status.Flags & EQUIP_STATUS_FLAG_DESTROYED) != 0)
    {
        return vec;
    }

    // The watcher is read again and, unlike the first read, GetScanlist is called without a
    // null test, as in the original.
    IObjInspect* const ownerObjAgain = RecoverObjInspect(sys->Watcher.Target());
    if (ownerObjAgain->GetScanlist(list, SCAN_TYPE_MASK, m_KeepCache != 0) != 0)
    {
        return vec;
    }

    // Reserve exactly list->GetCount() elements when the capacity (not the size) falls short.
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

    // One pass over the scanner's result table; the count is re-read every iteration, as in
    // the original.
    for (int index = 0; index < list->GetCount(); ++index)
    {
        IObjInspect* const candidate = RecoverObjInspect(list->GetEntries()[index].Target());
        if (candidate == nullptr)
        {
            continue;
        }

        // The original leaves everything except the six fields below unset; the four guards
        // make that harmless, but here the record is zero-filled to stay defined.
        AITarget local;
        std::memset(&local, 0, sizeof(local));
        local.AttitudeRefIface = RecoverObjInspect(m_Owner->Watcher.Target());
        local.Iface = candidate;
        local.AttitudeValid = 0;
        local.FlagsValid = 0;
        local.PosValid = 0;
        local.CornersValid = 0;

        candidate->GetType(local.CachedFlags);
        local.FlagsValid = 1;   // set before the filter test, as in the original
        if ((local.CachedFlags & SCAN_TYPE_MASK) == 0)
        {
            continue;
        }

        vec->InsertAITargets(vec->End, 1, local);
    }

    return vec;
}

// The body of IBehaviorManager::GetClosestTrailingShip.
// Retail: 0x062e7820
float SystemManagerTimerTable::GetClosestTrailingShipDistance()
{
    // Returned unchanged when nothing qualifies.
    float best = FLT_MAX;

    // The list is reached through the owner, not through `this`.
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

        ownerElem->RefreshPos();
        elem->RefreshPos();

        // The fast inverse square root with one Newton step, as in the original: everything
        // stays in x87 precision except the input to the bit trick.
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

// Builds the list through `this`, unlike GetClosestTrailingShipDistance.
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

        // A negative maxClearance skips the clearance gate ("nearest hostile at any range").
        if (!(maxClearance < 0.0f))
        {
            if (!(GetInterceptClearance(ownerElem, elem) < maxClearance))
            {
                continue;
            }
        }

        elem->RefreshPos();

        // The unrounded result of Distance3 is compared (strictly less) and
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
