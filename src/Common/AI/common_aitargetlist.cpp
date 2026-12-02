// The AI's list of hostile candidate targets (building it from the scan list and finding the
// closest hostile or trailing ship in it) and AITarget, the AI's cached record of one target.
//
// The list functions are members of SystemManagerTimerTable (SystemManager+0x34) and
// AITargetVector; the class write-up is in common_aitargetlist.h. AITarget (the 0x88-byte
// record) is declared in common_aisteer.h; its init, position and flag refresh, cached
// attitude range and effective radius are defined here.
//
// Retail: Common.dll.

#include "AI/common_aitargetlist.h"

#include "common_aisteer.h"
#include "common_systemmanager.h"   // SystemManager (Watcher at +0x08, owner AITarget at +0x14FC)
#include "common_misc.h"
#include "AI/common_aisteer_internal.h" // CmnAiSteer::InlineFastLength
#include "common_net.h"             // Watchable

#include <cfloat>
#include <cstring>
#include <new>

// See common_aitargetlist.h for the cluster writeup and per-function derivations.

// FUN_062d09b0. Sets +0x80 / +0x84 and clears the four guard bytes +0x7c..+0x7f (retail order
// 7d, 7c, 7e, 7f; no observable difference).
void AITarget::Init(IObjInspect const* newAttitudeRef, IObjInspect const* newIface)
{
    m_AttitudeRefIface = const_cast<IObjInspect*>(newAttitudeRef);
    m_Iface = const_cast<IObjInspect*>(newIface);
    m_AttitudeValid = 0;
    m_FlagsValid = 0;
    m_PosValid = 0;
    m_CornersValid = 0;
}

// FUN_062c47c0. Retail raises m_PosValid before the vcall, unlike the get_type refresh below
// which raises it after -- reproduced as written, since a re-entrant call would see a
// different guard state. No null test on Iface.
void AITarget::RefreshPos()
{
    if (m_PosValid != 0)
        return;
    m_PosValid = 1;
    m_Iface->GetPhysicalRadius(m_CachedRadius, m_CachedPos);
}

// FUN_062ca1b0. get_type is Iface slot 0x88. No null test.
unsigned AITarget::GetFlags()
{
    if (m_FlagsValid == 0)
    {
        m_Iface->GetType(m_CachedFlags);
        m_FlagsValid = 1;
    }
    return m_CachedFlags;
}

// FUN_062e6a80. Catalogued with the IUStateGraph cluster (see common_aisteer.h), but
// it is a lazily cached accessor on the same Elem record, so it lives with the other
// AITarget members.
void AITarget::GetCachedRange(float* outLow, float* outHigh)
{
    if (m_AttitudeValid == 0)
    {
        IObjInspect* const refIface = m_AttitudeRefIface;
        IObjInspect* const otherIface = m_Iface;

        m_CachedAttitude = 0.0f;
        m_CachedReverseAttitude = 0.0f;

        if (refIface != nullptr && otherIface != nullptr)
        {
            // Slot 27; 0 on success.
            int const result = refIface->GetAttitudeTowardsSymmetrical(
                m_CachedAttitude, otherIface, m_CachedReverseAttitude);
            if (result != 0)
            {
                // Retail re-zeroes both on failure (redundant, kept).
                m_CachedAttitude = 0.0f;
                m_CachedReverseAttitude = 0.0f;
            }
        }

        m_AttitudeValid = 1; // regardless of success/failure
    }

    *outLow = m_CachedAttitude;
    *outHigh = m_CachedReverseAttitude;
}

// FUN_062e6070. Retail reuses its own incoming parameter slot as get_atmosphere_range's
// out-parameter (Ghidra's unaff_ESI/unaff_retaddr). AITarget::RefreshPos is inlined.
float GetAITargetEffectiveRadius(AITarget* target)
{
    target->RefreshPos();

    // Snapshotted before the second vtable call.
    float const radius = target->m_CachedRadius;

    // Pre-zeroed, so a failing get_atmosphere_range (Iface +0x140, no null test, return
    // ignored) yields 0.0f.
    float atmosphereRange = 0.0f;
    target->m_Iface->GetAtmosphereRange(atmosphereRange);

    // Equal and unordered return the radius.
    return (atmosphereRange > radius) ? atmosphereRange : radius;
}

namespace
{
    // The "-8 Watchable adjustment": a BaseWatcher stores its target's Watchable sub-object,
    // which IObjRW places at +0x08, so subtracting 8 recovers the object (and its primary
    // IObjInspect vtable). Retail spells it `if (p) p - 8 else 0` and re-tests the result
    // against 0, which only a literal 0x8 sentinel can fail.
    IObjInspect* RecoverObjInspect(CWatchable const* watched)
    {
        if (watched == nullptr)
        {
            return nullptr;
        }
        unsigned char* const raw = reinterpret_cast<unsigned char*>(const_cast<CWatchable*>(watched)) - 8;
        if (raw == nullptr)
        {
            return nullptr;
        }
        return reinterpret_cast<IObjRW*>(raw);
    }

    // SystemManager+0x14FC: the owner's own AITarget record (SystemManager::m_SelfTarget).
    AITarget* OwnerElementOf(SystemManager* sys)
    {
        return &sys->m_SelfTarget;
    }

    // Inlined identically in FUN_062e7820 and FUN_062e8280; FUN_062e6a80 (AITarget::GetCachedRange) is
    // the out-of-line variant that also hands the pair back. Slot +0x6C
    // (get_attitude_towards_symmetrical) returns 0 on success; on failure, or when either
    // interface is null, both cached values are 0.0f.
    void RefreshCachedAttitude(AITarget* elem)
    {
        if (elem->m_AttitudeValid != 0)
        {
            return;
        }

        IObjInspect* const refIface = elem->m_AttitudeRefIface;
        IObjInspect* const other = elem->m_Iface;

        elem->m_CachedAttitude = 0.0f;
        elem->m_CachedReverseAttitude = 0.0f;

        if (refIface != nullptr && other != nullptr)
        {
            int const result = refIface->GetAttitudeTowardsSymmetrical(
                elem->m_CachedAttitude, other, elem->m_CachedReverseAttitude);
            if (result != 0)
            {
                elem->m_CachedAttitude = 0.0f;
                elem->m_CachedReverseAttitude = 0.0f;
            }
        }
        else
        {
            elem->m_CachedAttitude = 0.0f;
            elem->m_CachedReverseAttitude = 0.0f;
        }

        elem->m_AttitudeValid = 1;
    }

    // The cached-position idiom, guarded by m_PosValid. One get_physical_radius call fills both
    // m_CachedRadius (+0x18) and m_CachedPos (+0x0C).
    void RefreshCachedPosition(AITarget* elem)
    {
        if (elem->m_PosValid == 0)
        {
            elem->m_PosValid = 1;
            elem->m_Iface->GetPhysicalRadius(elem->m_CachedRadius, elem->m_CachedPos);
        }
    }

    // The cached object-type flags, guarded by m_FlagsValid. Slot +0x88.
    void RefreshCachedFlags(AITarget* elem)
    {
        if (elem->m_FlagsValid == 0)
        {
            elem->m_Iface->GetType(elem->m_CachedFlags);
            elem->m_FlagsValid = 1;
        }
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
}

AITargetList* GetAITargetList(SystemManager* sys)
{
    // Every retail call site spells this out as `ADD reg,0x34`; AITargetList is
    // SystemManagerTimerTable.
    return &sys->m_Timers;
}

// FUN_062ed0d0.
unsigned ElemVectorSize(AITargetVector const* vector)
{
    AITarget const* const begin = vector->m_Begin;
    if (begin == nullptr)
        return 0;

    return (unsigned)(vector->m_End - begin);
}

// FUN_062ed100. Retail skips the copy for a null Dest but still advances both pointers; only
// matters if DestBegin starts null -- reproduced as-is.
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

// 0x0628f050, the compiler-generated destroy-a-range helper Ghidra labels
// `JustifyNode::Execute` (an ICF fold). AITarget has no destructor, so it does nothing per
// element. Kept as a real call so the two sites that use it stay legible.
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
    AITarget* const first = self->m_Begin;
    DestroyAITargetRange(self, first, self->m_End);
    self->m_End = first;
}

// FUN_062e77e0. The same dead shift loop as above; unlike ClearAITargetVector, retail makes no
// DestroyAITargetRange call here.
void SystemManagerTimerTable::ResetAITargetList()
{
    m_Built = 0;
    m_Targets.m_End = m_Targets.m_Begin;
}

// FUN_062ed140: MSVC 7.0's `std::vector<AITarget>::insert(Where, Count, Value)` /
// `_Insert_n`, all three branches.
//
// Every element move in retail is a 0x22-dword `rep movsd` guarded by the same null-Dest test
// CopyElemRange has. No branch here can reach a null cursor once the allocation succeeded, so
// the memcpy calls below are unconditional.
void AITargetVector::InsertAITargets(AITarget* where, unsigned count, AITarget const& value)
{
    // Count is retail's size_type: every compare against it is unsigned.
    int const capacityRoom = (int)(m_Cap - m_End);

    if ((unsigned)capacityRoom < count)
    {
        // --- Branch 1 (0x062ed172): reallocate. ---
        unsigned size = 0;
        unsigned growth = count;
        if (m_Begin != nullptr)
        {
            size = (unsigned)(m_End - m_Begin);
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
        for (AITarget* src = m_Begin; src != where; ++src, ++dest)
        {
            *dest = *src;
        }
        // Count copies of Value
        for (unsigned filled = 0; filled < count; ++filled, ++dest)
        {
            *dest = value;
        }
        // [Where, End) -> after the inserted block
        for (AITarget* src = where; src != m_End; ++src, ++dest)
        {
            *dest = *src;
        }

        // Raw operator delete (0x06391d5a); retail does not call the destroy-range helper here.
        ::operator delete(m_Begin);

        m_Cap = newBuf + newCapacity;
        // Recomputed from the old Begin/End, still in place at this point.
        unsigned oldSize = 0;
        if (m_Begin != nullptr)
        {
            oldSize = (unsigned)(m_End - m_Begin);
        }
        m_Begin = newBuf;
        m_End = newBuf + (oldSize + count);
        return;
    }

    unsigned const tailLength = (unsigned)(m_End - where);

    if (tailLength < count)
    {
        // --- Branch 2 (0x062ed2d3): in place, but more new elements than
        // existing tail elements. ---
        AITarget* dest = where + count;
        for (AITarget* src = where; src != m_End; ++src, ++dest)
        {
            *dest = *src;
        }

        // Fill the (Count - TailLength) slots past the old End, then [Where, old End).
        AITarget* fill = m_End;
        for (unsigned extra = count - tailLength; extra != 0; --extra, ++fill)
        {
            *fill = value;
        }
        for (AITarget* slot = where; slot != m_End; ++slot)
        {
            *slot = value;
        }

        m_End += count;
        return;
    }

    // --- Branch 3 (0x062ed3ae): in place, enough existing tail elements. ---
    if (count == 0)
    {
        return;
    }

    // Move the last Count elements past End, then shift the remainder of the
    // tail right (backwards, to stay overlap-safe), then fill the hole.
    AITarget* dest = m_End;
    for (AITarget* src = m_End - count; src != m_End; ++src, ++dest)
    {
        *dest = *src;
    }

    AITarget* back = m_End;
    AITarget* src = m_End - count;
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

    m_End += count;
}

// FUN_062e7580. See common_aitargetlist.h.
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

    // Zeroed, then filled as get_scanlist's out-parameter (through a LEA'd address, which is
    // why Ghidra's XREFs show only the zeroing).
    ScanList const* list = nullptr;

    IObjInspect* const ownerObj = RecoverObjInspect(sys->m_Watcher.Target());
    if (ownerObj == nullptr)
    {
        return vec;
    }

    // Retail masks an uninitialised stack local (`Flags &= 0xF8`, `EquipFlags &= 0xE0000000`,
    // the inlined EquipStatus ctor clearing its bitfields). The only bit read here is 0x02,
    // which that mask clears, so a full zero-init is equivalent.
    EquipStatus status;
    status.flags = 0;
    status.Pad01 = 0;
    status.Pad02 = 0;
    status.Pad03 = 0;
    status.equipFlags = 0;
    ownerObj->GetEquipmentStatus(status, m_ScannerEquipID);
    if ((status.flags & EQUIP_STATUS_FLAG_DESTROYED) != 0)
    {
        return vec;
    }

    // Retail re-reads the watcher and, unlike the first read, calls get_scanlist through the
    // adjusted pointer without testing it.
    IObjInspect* const ownerObjAgain = RecoverObjInspect(sys->m_Watcher.Target());
    if (ownerObjAgain->GetScanlist(list, SCAN_TYPE_MASK, m_KeepCache != 0) != 0)
    {
        return vec;
    }

    // Reserve exactly List->Count elements when the capacity (not the size) falls short.
    // Hand-rolled, not a vector::reserve call.
    int const wanted = list->m_Count;
    int capacity = 0;
    if (vec->m_Begin != nullptr)
    {
        capacity = (int)(vec->m_Cap - vec->m_Begin);
    }
    // Unsigned compare.
    if ((unsigned)capacity < (unsigned)wanted)
    {
        int const allocCount = (wanted >= 0) ? wanted : 0;
        AITarget* const newBuf = static_cast<AITarget*>(
            ::operator new((std::size_t)allocCount * g_ElemStride));

        CopyElemRange(vec->m_Begin, vec->m_End, newBuf);
        DestroyAITargetRange(vec, vec->m_Begin, vec->m_End);
        ::operator delete(vec->m_Begin);

        vec->m_Cap = newBuf + wanted;
        // ElemVectorSize still sees the old Begin/End here.
        unsigned const oldSize = ElemVectorSize(vec);
        vec->m_End = newBuf + oldSize;
        vec->m_Begin = newBuf;
    }

    // One pass over the scanner's result table; List->Count is re-read every iteration, as
    // retail does.
    for (int index = 0; index < list->m_Count; ++index)
    {
        IObjInspect* const candidate = RecoverObjInspect(list->m_Entries[index].Target());
        if (candidate == nullptr)
        {
            continue;
        }

        // Retail builds this record on its own stack and leaves everything
        // except the six fields below indeterminate; the four guard bytes
        // make that harmless, but the port zero-fills to stay defined.
        AITarget local;
        std::memset(&local, 0, sizeof(local));
        local.m_AttitudeRefIface = RecoverObjInspect(m_Owner->m_Watcher.Target());
        local.m_Iface = candidate;
        local.m_AttitudeValid = 0;
        local.m_FlagsValid = 0;
        local.m_PosValid = 0;
        local.m_CornersValid = 0;

        candidate->GetType(local.m_CachedFlags);
        local.m_FlagsValid = 1;   // set before the filter branch in retail, not after
        if ((local.m_CachedFlags & SCAN_TYPE_MASK) == 0)
        {
            continue;
        }

        vec->InsertAITargets(vec->m_End, 1, local);
    }

    return vec;
}

// FUN_062e7820, the body of IBehaviorManager::get_closest_trailing_ship.
float SystemManagerTimerTable::GetClosestTrailingShipDistance()
{
    // Returned unchanged when nothing qualifies.
    float best = FLT_MAX;

    // The list is reached through the owner (Owner+0x34), not through `this`.
    AITargetVector* const vec = m_Owner->m_Timers.BuildAITargetList();
    SystemManager* const sys = m_Owner;
    AITarget* const ownerElem = OwnerElementOf(sys);

    for (AITarget* elem = vec->m_Begin; elem != vec->m_End; ++elem)
    {
        RefreshCachedFlags(elem);
        if ((elem->m_CachedFlags & SHIP_TYPE_MASK) == 0)
        {
            continue;
        }

        if (elem->m_Iface->IsPlayer())
        {
            continue;
        }

        // get_target (+0x074).
        IObjRW* candidateTarget = nullptr;
        elem->m_Iface->GetTarget(candidateTarget);
        if (candidateTarget == nullptr)
        {
            continue;
        }

        // Equal ids mean the candidate is currently targeting us.
        unsigned const ownerID = ownerElem->m_Iface->GetID();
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
        if (!(elem->m_CachedAttitude <= HOSTILE_ATTITUDE_LOOSE))
        {
            continue;
        }

        // Retail's guard here is Sys+0x157A, OwnerElem->m_PosValid.
        RefreshCachedPosition(ownerElem);
        RefreshCachedPosition(elem);

        // Retail's inlined 0x5F3759DF Newton step: everything stays on the x87 stack except
        // the bit-hack input; 0.5f at DAT_0639c13c, 1.5f at DAT_0639e6d0.
        double const dx = (double)elem->m_CachedPos.x - ownerElem->m_CachedPos.x;
        double const dy = (double)elem->m_CachedPos.y - ownerElem->m_CachedPos.y;
        double const dz = (double)elem->m_CachedPos.z - ownerElem->m_CachedPos.z;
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

// FUN_062e8280. A method of AITargetList itself: SystemManagerTimerTable::BuildAITargetList gets `this` unchanged, no
// +0x34 adjustment.
IObjInspect* SystemManagerTimerTable::FindClosestHostileTarget(float maxClearance)
{
    IObjInspect* bestIface = nullptr;
    // Anything farther than 100000 is never returned.
    float bestDistance = MAX_CONSIDERED_DISTANCE;

    // The owner's own position is fetched before the list is (re)built.
    IObjInspect* const ownerObj = RecoverObjInspect(m_Owner->m_Watcher.Target());
    Vector ownerPosition;
    GetIfacePositionOrZero(&ownerPosition, ownerObj);

    AITargetVector* const vec = BuildAITargetList();
    AITarget* const ownerElem = OwnerElementOf(m_Owner);

    for (AITarget* elem = vec->m_Begin; elem != vec->m_End; ++elem)
    {
        RefreshCachedFlags(elem);
        if ((elem->m_CachedFlags & SHIP_TYPE_MASK) == 0)
        {
            continue;
        }

        RefreshCachedAttitude(elem);
        if (!(elem->m_CachedAttitude <= HOSTILE_ATTITUDE_STRICT))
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

        RefreshCachedPosition(elem);

        // Distance3 (FUN_062e4f20). The unrounded result is compared (strictly less) and
        // rounded to float only when taken.
        double const distance = Distance3(&ownerPosition, &elem->m_CachedPos);
        if (distance < bestDistance)
        {
            bestDistance = (float)distance;
            bestIface = elem->m_Iface;
        }
    }

    return bestIface;
}
