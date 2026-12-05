// The exclusion zones: AsteroidExclusionZone, NebulaExclusionZone and their managers.
//
// An exclusion zone ties a universe zone to an asteroid field or a nebula and changes how the
// field is filled inside it (billboards, dynamic asteroids, empty cube frequency; for a nebula,
// its shell zone). The managers keep the zones and update their distance to the observer, and
// include VC6 vector and sort helpers.
//
// Retail: Common.dll, Common\ExclusionZoneMgr.cpp.

#include "Common/ExclusionZoneMgr.h"
#include "Common/FLIDMaker.h" // CreateID for NebulaExclusionZone::set_zone_shell_name

#include "DACOM/DACOM.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <new>

// ===========================================================================
// Exclusion namespace
// ===========================================================================

namespace Exclusion
{

// --- AsteroidExclusionZone ---

AsteroidExclusionZone::AsteroidExclusionZone()
    : m_ZonePtr(nullptr)
    , m_MaxDistSq(10000000.0f)   // 0x4b189680 == 1e7
    , m_ExcludeBillboards(0)
    , m_ExcludeDynamicAsteroids(0)
    , m_EmptyCubeFrequency(-1.0f)       // 0xbf800000
    , m_BillboardCount(-1.0f)
{
}

void AsteroidExclusionZone::UpdateDist(const Vector& pos)
{
    // .text:062bc4a0.
    if (m_ZonePtr == nullptr)
        return;

    unsigned const shape = m_ZonePtr->GetShape();
    Vector const zonePos = m_ZonePtr->GetPos();

    float const dx = pos.x - zonePos.x;
    float const dy = pos.y - zonePos.y;
    float const dz = pos.z - zonePos.z;
    float len = 0.0f;
    double radius = 0.0;

    if (shape == Universe::ZONE_SHAPE_SPHERE)
    {
        // Summation order (z, y, x) as retail.
        len = (float)(sqrt(((double)(dz) * dz + (double)(dy) * dy) +
                                      (double)(dx) * dx));
        radius = m_ZonePtr->GetRadius();
    }
    else if (shape == Universe::ZONE_SHAPE_ELLIPSOID)
    {
        // Summation order (z, x, y) differs from the sphere case, as retail. No zero-length
        // test.
        len = (float)(sqrt(((double)(dz) * dz + (double)(dx) * dx) +
                                      (double)(dy) * dy));
        double const inv = 1.0f / (double)(len);
        Vector dir;
        dir.x = (float)(dx * inv);
        dir.y = (float)(dy * inv);
        dir.z = (float)(dz * inv);
        radius = m_ZonePtr->GetRadiusAlong(dir);
    }
    else
    {
        m_MaxDistSq = 0.0f;
        return;
    }

    // Unordered (NaN) takes the square branch, as retail.
    double const dist = len - radius;
    if (dist < 0.0)
        m_MaxDistSq = 0.0f;
    else
        m_MaxDistSq = (float)(dist * dist);
}

AsteroidExclusionZone::~AsteroidExclusionZone()
{
    // .text:062a8920 (empty)
}

Universe::IZone const* AsteroidExclusionZone::GetZone()
{
    // .text:06261d90
    return m_ZonePtr;
}

bool AsteroidExclusionZone::SetZone(Universe::IZone const* zone, Universe::IZone const* parent)
{
    // .text:062bc620. Parent is not tested; unordered compares false.
    m_ZonePtr = zone;
    if (zone == nullptr)
        return false;
    return parent->GetImmersion(zone->GetPos()) > 0.0f;
}

// --- NebulaExclusionZone ---

NebulaExclusionZone::NebulaExclusionZone()
    : m_ZonePtr(nullptr)
    // .text:062bcbc0: +0x04, the same 1e7 "far away" sentinel as AsteroidExclusionZone's.
    , m_MaxDistSq(10000000.0f)
    , m_FogFar(-1.0f)          // +0x08
{
    // Retail calls ID_String::clear on +0x0c twice (before and after the stores).
    m_ZoneShellName.Clear();
}

NebulaExclusionZone::~NebulaExclusionZone()
{
    // .text:062a8920 (empty)
}

Universe::IZone const* NebulaExclusionZone::GetZone()
{
    // .text:06261d90
    return m_ZonePtr;
}

float NebulaExclusionZone::GetFogFar()
{
    // .text:06261da0
    return m_FogFar;
}

void NebulaExclusionZone::SetFogFar(float farValue)
{
    // .text:0631d940
    m_FogFar = farValue;
}

void NebulaExclusionZone::UpdateDist(const Vector& pos)
{
    // .text:062bcbf0. The deltas stay in double; only the length is rounded to float.
    // Unordered takes the square branch.
    if (m_ZonePtr == nullptr)
        return;

    Vector const zonePos = m_ZonePtr->GetPos();
    double const dx = (double)(pos.x) - zonePos.x;
    double const dy = (double)(pos.y) - zonePos.y;
    double const dz = (double)(pos.z) - zonePos.z;
    float const length = (float)(sqrt((dz * dz + dx * dx) + dy * dy));
    double const dist = length - (double)(m_ZonePtr->GetRadius());
    if (dist < 0.0)
        m_MaxDistSq = 0.0f;
    else
        m_MaxDistSq = (float)(dist * dist);
}

bool NebulaExclusionZone::SetZone(Universe::IZone const* zone, Universe::IZone const* parent)
{
    // 062bcc90. Neither zone is null-checked.
    m_ZonePtr = zone;

    if (zone->GetShape() != Universe::ZONE_SHAPE_SPHERE)
    {
        g_Fdump(FDUMP_ERROR,
            "%s(%d) : *** ERROR: DATA ERROR: nebula exclusion zones may only be SPHERE shaped\n %u is not a sphere zone",
            "E:\\FL\\Scratch\\Source\\Common\\ExclusionZoneMgr.cpp", 0x1e9, zone->GetID());
    }

    // A float copy is kept for the return test; the 1.0 test runs on the unrounded x87 value.
    double const immersion = parent->GetImmersion(zone->GetPos());
    float const inside = (float)immersion;

    // 1.0 and above returns at once; below 1.0 or unordered reports first.
    if (immersion >= 1.0)
        return inside > 0.0f;

    // Retail passes the two zone ids (uints) for the two %s -- undefined behaviour. The port
    // prints the same ids as ID_String text ("0x...") instead.
    IDString parentID;
    parentID.m_ID = parent->GetID();
    IDString zoneID;
    zoneID.m_ID = zone->GetID();
    char const* const parentText = parentID.GetString();
    char const* const zoneText = zoneID.GetString();
    g_Fdump(FDUMP_ERROR,
        "%s(%d) : *** ERROR: DATA ERROR: nebula exclusion zone (%s) is not fully inside nebula zone (%s)\n",
        "E:\\FL\\Scratch\\Source\\Common\\ExclusionZoneMgr.cpp", 0x1f5, zoneText, parentText);

    return inside > 0.0f;
}

IDString NebulaExclusionZone::GetZoneShellName()
{
    // .text:062a2db0 (+0x0C)
    return m_ZoneShellName;
}

void NebulaExclusionZone::SetZoneShellName(const char* name)
{
    // .text:062bcd50
    m_ZoneShellName.m_ID = CreateID(name);
}

// --- The managers' zone arrays ---
//
// Both managers hold a VC6 std::vector<Zone*> at +0x04 (allocator byte +0x04, first +0x08,
// last +0x0c, end +0x10). The helpers below are the vector members retail calls or inlines,
// on operator new / operator delete as VC6's allocator does.
// Helpers local to this file.
namespace
{
    // vector<T*>::insert(last, 1, value) at .text:0628e250 (ICF-shared by every pointer vector),
    // as both push_back members call it. Growth is size + max(size, 1) slots.
    template <typename ZoneType>
    void ZoneArrayPushBack(ZoneType**& first, ZoneType**& last, ZoneType**& end, ZoneType* value)
    {
        if ((unsigned)(end - last) < 1)
        {
            unsigned const size = (first == nullptr) ? 0 : (unsigned)(last - first);
            unsigned const grow = (first == nullptr || !(1 < size)) ? 1 : size;
            int capacity = (int)(size + grow);
            if (capacity < 0)
                capacity = 0;
            ZoneType** const block = static_cast<ZoneType**>((operator new((size_t)(capacity) * sizeof(ZoneType*))));
            ZoneType** out = block;
            for (ZoneType** in = first; in != last; ++in, ++out)
                *out = *in;
            *out = value;
            operator delete(first);
            end = block + capacity;
            last = block + (size + 1);
            first = block;
            return;
        }
        *last = value;
        ++last;
    }

    // The VC6 vector<T*> copy constructor both manager copy constructors inline (.text:062a2b9e
    // / 062a2dce). An empty source still allocates.
    template <typename ZoneType>
    void ZoneArrayCopyConstruct(ZoneType**& first, ZoneType**& last, ZoneType**& end, ZoneType** otherFirst, ZoneType** otherLast)
    {
        int count = (otherFirst == nullptr) ? 0 : (int)(otherLast - otherFirst);
        if (count < 0)
            count = 0;
        first = static_cast<ZoneType**>((operator new((size_t)(count) * sizeof(ZoneType*))));
        ZoneType** out = first;
        for (ZoneType** in = otherFirst; in != otherLast; ++in, ++out)
            *out = *in;
        last = out;
        end = out;
    }

    // The VC6 vector<T*>::operator= both manager assignments inline (.text:062a2c2b /
    // 062a2e4b). Self-assignment skips it. Only the pointers are copied; the zones are shared.
    template <typename ZoneType>
    void ZoneArrayAssign(ZoneType**& first, ZoneType**& last, ZoneType**& end, ZoneType** otherFirst, ZoneType** otherLast)
    {
        unsigned const otherSize = (otherFirst == nullptr) ? 0 : (unsigned)(otherLast - otherFirst);
        unsigned const size = (first == nullptr) ? 0 : (unsigned)(last - first);
        if (!(otherSize > size))
        {
            ZoneType** out = first;
            for (ZoneType** in = otherFirst; in != otherLast; ++in, ++out)
                *out = *in;
            last = first + otherSize;
            return;
        }

        unsigned const capacity = (first == nullptr) ? 0 : (unsigned)(end - first);
        if (!(otherSize > capacity))
        {
            ZoneType** out = first;
            ZoneType** in = otherFirst;
            for (unsigned index = 0; index < size; ++index, ++in, ++out)
                *out = *in;
            for (; in != otherLast; ++in, ++out)
                *out = *in;
            last = first + otherSize;
            return;
        }

        operator delete(first);
        int count = (otherFirst == nullptr) ? 0 : (int)(otherLast - otherFirst);
        if (count < 0)
            count = 0;
        first = static_cast<ZoneType**>((operator new((size_t)(count) * sizeof(ZoneType*))));
        ZoneType** out = first;
        for (ZoneType** in = otherFirst; in != otherLast; ++in, ++out)
            *out = *in;
        last = out;
        end = out;
    }

    // The managers' destructors (.text:062bbd70 / 062bc6b0).
    template <typename ZoneType>
    void ZoneArrayDestroy(ZoneType**& first, ZoneType**& last, ZoneType**& end)
    {
        for (ZoneType** it = first; it != last; ++it)
        {
            if (*it != nullptr)
                delete *it;
        }
        last = first;
        operator delete(first);
        first = nullptr;
        last = nullptr;
        end = nullptr;
    }

    // The comparison every sort step makes (unordered compares false).
    template <typename ZoneType>
    bool ZoneCloser(ZoneType const* a, ZoneType const* b)
    {
        return a->m_MaxDistSq < b->m_MaxDistSq;
    }

    // VC6 std::sort on the zone arrays, inlined into both sort members with these out-of-line
    // pieces: _Unguarded_insert FUN_062bcf70, _Unguarded_partition FUN_062bcfa0 and the
    // recursive _Sort FUN_062bcd70 / FUN_062bce70 (one per zone type).
    template <typename ZoneType>
    void ZoneUnguardedInsert(ZoneType** last, ZoneType* value)
    {
        // FUN_062bcf70: shift right while Value sorts before the previous element.
        for (ZoneType** prev = last; ZoneCloser(value, *--prev); last = prev)
            *last = *prev;
        *last = value;
    }

    template <typename ZoneType>
    void ZoneInsertionSort(ZoneType** first, ZoneType** last)
    {
        if (first == last)
            return;
        for (ZoneType** it = first; ++it != last;)
        {
            ZoneType* const value = *it;
            if (ZoneCloser(value, *first))
            {
                for (ZoneType** move = it; move != first; --move)
                    *move = *(move - 1);
                *first = value;
            }
            else
            {
                ZoneUnguardedInsert(it, value);
            }
        }
    }

    template <typename ZoneType>
    ZoneType* ZoneMedian(ZoneType* x, ZoneType* y, ZoneType* z)
    {
        if (ZoneCloser(x, y))
            return ZoneCloser(y, z) ? y : (ZoneCloser(x, z) ? z : x);
        return ZoneCloser(x, z) ? x : (ZoneCloser(y, z) ? z : y);
    }

    template <typename ZoneType>
    ZoneType** ZoneUnguardedPartition(ZoneType** first, ZoneType** last, ZoneType* pivot)
    {
        // FUN_062bcfa0.
        for (;; ++first)
        {
            for (; ZoneCloser(*first, pivot); ++first)
            {
            }
            for (; ZoneCloser(pivot, *--last);)
            {
            }
            if (!(last > first))
                return first;
            ZoneType* const swap = *first;
            *first = *last;
            *last = swap;
        }
    }

    template <typename ZoneType>
    void ZoneSortRange(ZoneType** first, ZoneType** last)
    {
        // FUN_062bcd70 / FUN_062bce70: recurse into the side that is not longer.
        while ((last - first) > 16)
        {
            ZoneType** const mid = ZoneUnguardedPartition(
                first, last, ZoneMedian(*first, *(first + (last - first) / 2), *(last - 1)));
            if ((last - mid) <= (mid - first))
            {
                ZoneSortRange(mid, last);
                last = mid;
            }
            else
            {
                ZoneSortRange(first, mid);
                first = mid;
            }
        }
    }

    template <typename ZoneType>
    void ZoneSort(ZoneType** first, ZoneType** last)
    {
        if ((last - first) <= 16)
        {
            ZoneInsertionSort(first, last);
            return;
        }
        ZoneSortRange(first, last);
        ZoneInsertionSort(first, first + 16);
        for (ZoneType** it = first + 16; it != last; ++it)
            ZoneUnguardedInsert(it, *it);
    }
} // namespace

// --- AsteroidExclusionZoneMgr ---

CAsteroidExclusionZoneMgr::CAsteroidExclusionZoneMgr()
    : m_ZonesAllocator(0)
    , m_Begin(nullptr)
    , m_End(nullptr)
    , m_CapacityEnd(nullptr)
    // +0x14 / +0x18 hold SQUARED distances (2000^2, 500^2); the setters square their argument.
    , m_MaxCliDist(4000000.0f)
    , m_MaxDynDist(250000.0f)
{
}

CAsteroidExclusionZoneMgr::CAsteroidExclusionZoneMgr(const CAsteroidExclusionZoneMgr& other)
    : m_ZonesAllocator(other.m_ZonesAllocator)
{
    // .text:062a2b90 (base vftable 0639dcf0). The zone pointers are shared.
    ZoneArrayCopyConstruct(m_Begin, m_End, m_CapacityEnd, other.m_Begin, other.m_End);
    m_MaxCliDist = other.m_MaxCliDist;
    m_MaxDynDist = other.m_MaxDynDist;
}

CAsteroidExclusionZoneMgr& CAsteroidExclusionZoneMgr::operator=(const CAsteroidExclusionZoneMgr& other)
{
    // .text:062a2c20. The zones are shared, not copied, and the old ones are not freed.
    if (&m_ZonesAllocator != &other.m_ZonesAllocator)
        ZoneArrayAssign(m_Begin, m_End, m_CapacityEnd, other.m_Begin, other.m_End);
    m_MaxCliDist = other.m_MaxCliDist;
    m_MaxDynDist = other.m_MaxDynDist;
    return *this;
}

CAsteroidExclusionZoneMgr::~CAsteroidExclusionZoneMgr()
{
    // .text:062bbd70.
    ZoneArrayDestroy(m_Begin, m_End, m_CapacityEnd);
}

bool CAsteroidExclusionZoneMgr::IsExcluded(const Vector& pos, ExcludeObjectType type, float* outValue)
{
    // .text:062bbe70. Cases 0, 1 and 3 are inlined copies of the matching members in retail;
    // case 2 calls is_billboard_excluded.
    switch ((unsigned)(type))
    {
    case EOT_CLI_ASTEROID:
        return IsCliasteroidExcluded(pos, outValue);
    case EOT_CMN_ASTEROID:
        return IsCmnasteroidExcluded(pos, outValue);
    case EOT_BILLBOARD:
        return IsBillboardExcluded(pos, outValue);
    case EOT_DYNAMIC_ASTEROID:
        return IsDynamicAsteroidExcluded(pos);
    default:
        return false;
    }
}

void CAsteroidExclusionZoneMgr::push_back(Universe::IZone const* zone, Universe::IZone const* parent)
{
    // .text:062bbde0: operator new(0x14). set_zone's result is dropped.
    AsteroidExclusionZone* const newZone = new AsteroidExclusionZone();
    ZoneArrayPushBack(m_Begin, m_End, m_CapacityEnd, newZone);
    back()->SetZone(zone, parent);
}

void CAsteroidExclusionZoneMgr::Sort(Vector const* observer)
{
    // .text:062bbfe0. No null tests.
    for (AsteroidExclusionZone** it = m_Begin; it != m_End; ++it)
        (*it)->UpdateDist(*observer);
    ZoneSort(m_Begin, m_End);
}

AsteroidExclusionZone* CAsteroidExclusionZoneMgr::back()
{
    // .text:062bbe60 (shared with NebulaExclusionZoneMgr::back). No empty test.
    return *(m_End - 1);
}

int CAsteroidExclusionZoneMgr::GetMaxBillboardCount()
{
    // .text:062bc3d0. -1 when none is above 0.
    int maxCount = -1;
    for (AsteroidExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        int const count = (int)((long long)((*it)->m_BillboardCount));
        if ((float)(count) > 0.0f && count > maxCount)
            maxCount = count;
    }
    return maxCount;
}

void CAsteroidExclusionZoneMgr::NormalizeBillboardDensity(int totalCount)
{
    // .text:062bc420. No zero test of TotalCount; the count is truncated before scaling.
    float const inverse = (float)(1.0 / (double)(totalCount));
    for (AsteroidExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        AsteroidExclusionZone* const zone = *it;
        int const count = (int)((long long)(zone->m_BillboardCount));
        if ((double)(count) > 0.0)
            zone->m_BillboardCount = (float)((double)(count) * inverse);
    }
}

void CAsteroidExclusionZoneMgr::SetMaxCliasteroidExclusionDistance(float dist)
{
    // RVA 0x42b70. Squared: compared directly against Zone->MaxDistSq.
    m_MaxCliDist = dist * dist;
}

void CAsteroidExclusionZoneMgr::SetMaxDynamicasteroidExclusionDistance(float dist)
{
    // Squared, as set_max_cliasteroid_exclusion_distance.
    m_MaxDynDist = dist * dist;
}

bool CAsteroidExclusionZoneMgr::IsCliasteroidExcluded(const Vector& pos, float* outFrequency)
{
    // .text:062bc200. No null tests. The zones are sorted by distance, so the scan stops at the
    // first one beyond m_MaxCliDist. A negative or unordered m_EmptyCubeFrequency excludes
    // outright; otherwise the last containing zone's value is reported.
    *outFrequency = -1.0f;
    for (AsteroidExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        AsteroidExclusionZone* const zone = *it;
        if (zone->m_MaxDistSq > m_MaxCliDist)
            return false;
        if (zone->m_ZonePtr->GetImmersion(pos) != 0.0f)
        {
            if (!(zone->m_EmptyCubeFrequency >= 0.0f))
                return true;
            *outFrequency = zone->m_EmptyCubeFrequency;
        }
    }
    return false;
}

bool CAsteroidExclusionZoneMgr::IsCmnasteroidExcluded(const Vector& pos, float* outFrequency)
{
    // .text:062bc270. As is_cliasteroid_excluded without the distance cut-off.
    *outFrequency = -1.0f;
    for (AsteroidExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        AsteroidExclusionZone* const zone = *it;
        if (zone->m_ZonePtr->GetImmersion(pos) != 0.0f)
        {
            if (!(zone->m_EmptyCubeFrequency >= 0.0f))
                return true;
            *outFrequency = zone->m_EmptyCubeFrequency;
        }
    }
    return false;
}

bool CAsteroidExclusionZoneMgr::IsBillboardExcluded(const Vector& pos, float* outDensity)
{
    // .text:062bc2d0. The end of the scan returns false in every case; the found flag only
    // stops further writes to *OutDensity.
    bool found = false;
    for (AsteroidExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        AsteroidExclusionZone* const zone = *it;
        if (zone->m_ExcludeBillboards)
        {
            if (zone->m_ZonePtr->GetImmersion(pos) != 0.0f)
                return true;
            continue;
        }
        float const density = zone->m_BillboardCount;
        if (found || !(density > 0.0f))
            continue;
        if (zone->m_ZonePtr->GetImmersion(pos) != 0.0f)
        {
            found = true;
            *outDensity = density;
        }
    }
    return false;
}

bool CAsteroidExclusionZoneMgr::IsDynamicAsteroidExcluded(const Vector& pos)
{
    // .text:062bc370
    for (AsteroidExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        AsteroidExclusionZone* const zone = *it;
        if (zone->m_MaxDistSq > m_MaxDynDist)
            return false;
        if (zone->m_ExcludeDynamicAsteroids && zone->m_ZonePtr->GetImmersion(pos) != 0.0f)
            return true;
    }
    return false;
}

// --- NebulaExclusionZoneMgr ---

CNebulaExclusionZoneMgr::CNebulaExclusionZoneMgr()
    : m_ZonesAllocator(0)
    , m_Begin(nullptr)
    , m_End(nullptr)
    , m_CapacityEnd(nullptr)
    // .text:062bc660 never writes +0x14: retail leaves m_MaxDist indeterminate until
    // set_max_distance (UB); the port zeroes it.
    , m_MaxDist(0.0f)
{
    // The allocator byte at +0x04 is copied from an uninitialised stack byte in retail; the
    // value is never read.
}

CNebulaExclusionZoneMgr::CNebulaExclusionZoneMgr(const CNebulaExclusionZoneMgr& other)
    : m_ZonesAllocator(other.m_ZonesAllocator)
{
    // .text:062a2dc0. The zone pointers are shared.
    ZoneArrayCopyConstruct(m_Begin, m_End, m_CapacityEnd, other.m_Begin, other.m_End);
    m_MaxDist = other.m_MaxDist;
}

CNebulaExclusionZoneMgr& CNebulaExclusionZoneMgr::operator=(const CNebulaExclusionZoneMgr& other)
{
    // .text:062a2e40. The zones are shared, not copied, and the old ones are not freed.
    if (&m_ZonesAllocator != &other.m_ZonesAllocator)
        ZoneArrayAssign(m_Begin, m_End, m_CapacityEnd, other.m_Begin, other.m_End);
    m_MaxDist = other.m_MaxDist;
    return *this;
}

CNebulaExclusionZoneMgr::~CNebulaExclusionZoneMgr()
{
    // .text:062bc6b0.
    ZoneArrayDestroy(m_Begin, m_End, m_CapacityEnd);
}

bool CNebulaExclusionZoneMgr::IsExcluded(const Vector& pos, ExcludeObjectType type, float* outValue)
{
    // .text:062bc840. OutValue is not touched; no null tests.
    (void)outValue;
    if ((int)(type) != 4)
        return false;
    for (NebulaExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        if ((*it)->m_ZonePtr->GetImmersion(pos) != 0.0f)
            return true;
    }
    return false;
}

void CNebulaExclusionZoneMgr::push_back(Universe::IZone const* zone, Universe::IZone const* parent)
{
    // .text:062bc720: operator new(0x10). An unordered edge fraction reports too.
    NebulaExclusionZone* const newZone = new NebulaExclusionZone();
    ZoneArrayPushBack(m_Begin, m_End, m_CapacityEnd, newZone);
    bool const inside = back()->SetZone(zone, parent);
    if (!(zone->GetEdgeFraction() > 0.0f))
    {
        g_Fdump(FDUMP_ERROR,
            "%s(%d) : *** ERROR: DATA ERROR: edge fraction must be added to exclusion zone %u inorder for transitions to work",
            "E:\\FL\\Scratch\\Source\\Common\\ExclusionZoneMgr.cpp", 0x170, zone->GetID());
    }
    if (!inside)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: DATA ERROR: exclusion zone %u not inside nebula",
            "E:\\FL\\Scratch\\Source\\Common\\ExclusionZoneMgr.cpp", 0x176, zone->GetID());
    }
}

void CNebulaExclusionZoneMgr::Sort(Vector const* observer)
{
    // .text:062bc890. update_dist is inlined but NOT identical: the deltas are rounded to float
    // (Vector ctor FUN_0628b030) and summed in (y, z, x) order. Observer is not tested.
    Vector const& observerPos = *observer;
    for (NebulaExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        NebulaExclusionZone* const zone = *it;
        if (zone->m_ZonePtr == nullptr)
            continue;
        Vector const zonePos = zone->m_ZonePtr->GetPos();
        float const dx = observerPos.x - zonePos.x;
        float const dy = observerPos.y - zonePos.y;
        float const dz = observerPos.z - zonePos.z;
        float const length = (float)(sqrt(((double)(dy) * dy + (double)(dz) * dz) +
                                                     (double)(dx) * dx));
        double const dist = length - (double)(zone->m_ZonePtr->GetRadius());
        if (dist < 0.0)
            zone->m_MaxDistSq = 0.0f;
        else
            zone->m_MaxDistSq = (float)(dist * dist);
    }
    ZoneSort(m_Begin, m_End);
}

NebulaExclusionZone* CNebulaExclusionZoneMgr::back()
{
    // .text:062bbe60 (shared with AsteroidExclusionZoneMgr::back): no empty test.
    return *(m_End - 1);
}

bool CNebulaExclusionZoneMgr::IsInExclusionZone(const Vector& pos,
                                                NebulaExclusionZone** outZone,
                                                float* outImmersion, bool nearOnly)
{
    // .text:062bcb40. No null tests. With bNearOnly the scan stops at the first zone beyond 10.0f
    // (float 0639e884); the threshold 1e-5f is float 0639b984.
    *outZone = nullptr;
    *outImmersion = 0.0f;
    for (NebulaExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        NebulaExclusionZone* const zone = *it;
        if (nearOnly && zone->m_MaxDistSq > 10.0f)
            return false;
        // Compared unrounded.
        double const inside = zone->m_ZonePtr->GetImmersion(pos);
        if (inside > 9.99999975e-06f)
        {
            *outZone = zone;
            *outImmersion = (float)inside;
            return true;
        }
    }
    return false;
}

void CNebulaExclusionZoneMgr::SetMaxDistance(float dist)
{
    // RVA 0x42b70, ICF-shared with set_max_cliasteroid_exclusion_distance: squared.
    m_MaxDist = dist * dist;
}

} // namespace Exclusion
