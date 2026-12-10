// The exclusion zones: AsteroidExclusionZone, NebulaExclusionZone and their managers.
//
// An exclusion zone ties a universe zone to an asteroid field or a nebula and changes how the
// field is filled inside it (billboards, dynamic asteroids, empty cube frequency; for a nebula,
// its shell zone). The managers keep the zones and update their distance to the observer, and
// include VC6 vector helpers.
//
// Retail: Common.dll, Common\ExclusionZoneMgr.cpp.

#include "Common/ExclusionZoneMgr.h"
#include "Common/FLIDMaker.h"

#include "DACOM/DACOM.h"
#include "Port/Vc6Sort.h"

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

// Retail: 0x062bc480
AsteroidExclusionZone::AsteroidExclusionZone()
    : ZonePtr(nullptr)
    // "Far away" until the first UpdateDist call.
    , MaxDistSq(10000000.0f)
    , ExcludeBillboards(0)
    , ExcludeDynamicAsteroids(0)
    , EmptyCubeFrequency(-1.0f)
    , BillboardCount(-1.0f)
{
}

// Retail: 0x062bc4a0
void AsteroidExclusionZone::UpdateDist(const Vector& pos)
{
    if (ZonePtr == nullptr)
        return;

    unsigned const shape = ZonePtr->GetShape();
    Vector const zonePos = ZonePtr->GetPos();

    float const dx = pos.x - zonePos.x;
    float const dy = pos.y - zonePos.y;
    float const dz = pos.z - zonePos.z;
    float len = 0.0f;
    double radius = 0.0;

    if (shape == Universe::ZONE_SHAPE_SPHERE)
    {
        // Summed in (z, y, x) order, as in the original.
        len = (float)(sqrt(((double)(dz) * dz + (double)(dy) * dy) +
                                      (double)(dx) * dx));
        radius = ZonePtr->GetRadius();
    }
    else if (shape == Universe::ZONE_SHAPE_ELLIPSOID)
    {
        // Summed in (z, x, y) order, unlike the sphere case, as in the original. No
        // zero-length test.
        len = (float)(sqrt(((double)(dz) * dz + (double)(dx) * dx) +
                                      (double)(dy) * dy));
        double const inv = 1.0f / (double)(len);
        Vector dir;
        dir.x = (float)(dx * inv);
        dir.y = (float)(dy * inv);
        dir.z = (float)(dz * inv);
        radius = ZonePtr->GetRadiusAlong(dir);
    }
    else
    {
        MaxDistSq = 0.0f;
        return;
    }

    // Unordered (NaN) takes the square branch, as in the original.
    double const dist = len - radius;
    if (dist < 0.0)
        MaxDistSq = 0.0f;
    else
        MaxDistSq = (float)(dist * dist);
}

// Retail: 0x062a8920
AsteroidExclusionZone::~AsteroidExclusionZone()
{
}

// Retail: 0x06261d90
Universe::IZone const* AsteroidExclusionZone::GetZone()
{
    return ZonePtr;
}

// Retail: 0x062bc620
bool AsteroidExclusionZone::SetZone(Universe::IZone const* zone, Universe::IZone const* parent)
{
    // parent is not tested; an unordered immersion compares false.
    ZonePtr = zone;
    if (zone == nullptr)
        return false;
    return parent->GetImmersion(zone->GetPos()) > 0.0f;
}

// --- NebulaExclusionZone ---

// Retail: 0x062bcbc0
NebulaExclusionZone::NebulaExclusionZone()
    : ZonePtr(nullptr)
    // The same "far away" value as AsteroidExclusionZone's.
    , MaxDistSq(10000000.0f)
    , FogFar(-1.0f)
{
    // The original clears ZoneShellName twice (before and after the stores).
    ZoneShellName.Clear();
}

// Retail: 0x062a8920
NebulaExclusionZone::~NebulaExclusionZone()
{
}

// Retail: 0x06261d90
Universe::IZone const* NebulaExclusionZone::GetZone()
{
    return ZonePtr;
}

// Retail: 0x06261da0
float NebulaExclusionZone::GetFogFar()
{
    return FogFar;
}

// Retail: 0x0631d940
void NebulaExclusionZone::SetFogFar(float farValue)
{
    FogFar = farValue;
}

// Retail: 0x062bcbf0
void NebulaExclusionZone::UpdateDist(const Vector& pos)
{
    // The deltas stay in double; only the length is rounded to float.
    // Unordered takes the square branch.
    if (ZonePtr == nullptr)
        return;

    Vector const zonePos = ZonePtr->GetPos();
    double const dx = (double)(pos.x) - zonePos.x;
    double const dy = (double)(pos.y) - zonePos.y;
    double const dz = (double)(pos.z) - zonePos.z;
    float const length = (float)(sqrt((dz * dz + dx * dx) + dy * dy));
    double const dist = length - (double)(ZonePtr->GetRadius());
    if (dist < 0.0)
        MaxDistSq = 0.0f;
    else
        MaxDistSq = (float)(dist * dist);
}

// Retail: 0x062bcc90
bool NebulaExclusionZone::SetZone(Universe::IZone const* zone, Universe::IZone const* parent)
{
    // Neither zone is null-checked.
    ZonePtr = zone;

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

    // The original passes the two zone ids (uints) for the two %s, which is undefined
    // behaviour; here the same ids are printed as IDString text ("0x...").
    IDString parentID;
    parentID.ID = parent->GetID();
    IDString zoneID;
    zoneID.ID = zone->GetID();
    char const* const parentText = parentID.GetString();
    char const* const zoneText = zoneID.GetString();
    g_Fdump(FDUMP_ERROR,
        "%s(%d) : *** ERROR: DATA ERROR: nebula exclusion zone (%s) is not fully inside nebula zone (%s)\n",
        "E:\\FL\\Scratch\\Source\\Common\\ExclusionZoneMgr.cpp", 0x1f5, zoneText, parentText);

    return inside > 0.0f;
}

// Retail: 0x062a2db0
IDString NebulaExclusionZone::GetZoneShellName()
{
    return ZoneShellName;
}

// Retail: 0x062bcd50
void NebulaExclusionZone::SetZoneShellName(const char* name)
{
    ZoneShellName.ID = CreateID(name);
}

// --- The managers' zone arrays ---
//
// Both managers hold a VC6-style vector of zone pointers (m_Begin, m_End, m_CapacityEnd). The
// helpers below are the vector members the original calls or inlines, on operator new /
// operator delete as VC6's allocator does.
namespace
{
    // vector<T*>::insert(last, 1, value), shared by every pointer vector, as both push_back
    // members call it. Growth is size + max(size, 1) slots.
    // Retail: 0x0628e250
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

    // The VC6 vector<T*> copy constructor both manager copy constructors inline. An empty
    // source still allocates.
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

    // The VC6 vector<T*>::operator= both manager assignments inline. Self-assignment skips it. Only the pointers are copied; the zones are shared.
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

    // The body of both managers' destructors.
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

    // The comparison of the zone sort: the closer zone goes first (unordered compares false).
    struct ZoneCloser
    {
        template <typename ZoneType>
        bool operator()(ZoneType const* a, ZoneType const* b) const
        {
            return a->MaxDistSq < b->MaxDistSq;
        }
    };
} // namespace

// --- CAsteroidExclusionZoneMgr ---

CAsteroidExclusionZoneMgr::CAsteroidExclusionZoneMgr()
    : m_ZonesAllocator(0)
    , m_Begin(nullptr)
    , m_End(nullptr)
    , m_CapacityEnd(nullptr)
    // Squared distances (2000^2, 500^2); the setters square their argument.
    , m_MaxCliDist(4000000.0f)
    , m_MaxDynDist(250000.0f)
{
}

// Retail: 0x062a2b90
CAsteroidExclusionZoneMgr::CAsteroidExclusionZoneMgr(const CAsteroidExclusionZoneMgr& other)
    : m_ZonesAllocator(other.m_ZonesAllocator)
{
    // The zone pointers are shared.
    ZoneArrayCopyConstruct(m_Begin, m_End, m_CapacityEnd, other.m_Begin, other.m_End);
    m_MaxCliDist = other.m_MaxCliDist;
    m_MaxDynDist = other.m_MaxDynDist;
}

// Retail: 0x062a2c20
CAsteroidExclusionZoneMgr& CAsteroidExclusionZoneMgr::operator=(const CAsteroidExclusionZoneMgr& other)
{
    // The zones are shared, not copied, and the old ones are not freed.
    if (&m_ZonesAllocator != &other.m_ZonesAllocator)
        ZoneArrayAssign(m_Begin, m_End, m_CapacityEnd, other.m_Begin, other.m_End);
    m_MaxCliDist = other.m_MaxCliDist;
    m_MaxDynDist = other.m_MaxDynDist;
    return *this;
}

// Retail: 0x062bbd70
CAsteroidExclusionZoneMgr::~CAsteroidExclusionZoneMgr()
{
    ZoneArrayDestroy(m_Begin, m_End, m_CapacityEnd);
}

// Retail: 0x062bbe70
bool CAsteroidExclusionZoneMgr::IsExcluded(const Vector& pos, ExcludeObjectType type, float* outValue)
{
    // The original inlines the EOT_CLI_ASTEROID, EOT_CMN_ASTEROID and EOT_DYNAMIC_ASTEROID
    // cases and calls IsBillboardExcluded for EOT_BILLBOARD.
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

// Retail: 0x062bbde0
void CAsteroidExclusionZoneMgr::push_back(Universe::IZone const* zone, Universe::IZone const* parent)
{
    // The result of SetZone is dropped.
    AsteroidExclusionZone* const newZone = new AsteroidExclusionZone();
    ZoneArrayPushBack(m_Begin, m_End, m_CapacityEnd, newZone);
    back()->SetZone(zone, parent);
}

// Retail: 0x062bbfe0
void CAsteroidExclusionZoneMgr::Sort(Vector const* observer)
{
    // No null tests.
    for (AsteroidExclusionZone** it = m_Begin; it != m_End; ++it)
        (*it)->UpdateDist(*observer);
    Vc6Sort::Sort(m_Begin, m_End, ZoneCloser());
}

// Retail: 0x062bbe60
AsteroidExclusionZone* CAsteroidExclusionZoneMgr::back()
{
    // No empty test.
    return *(m_End - 1);
}

// Retail: 0x062bc3d0
int CAsteroidExclusionZoneMgr::GetMaxBillboardCount()
{
    // -1 when none is above 0.
    int maxCount = -1;
    for (AsteroidExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        int const count = (int)((long long)((*it)->BillboardCount));
        if ((float)(count) > 0.0f && count > maxCount)
            maxCount = count;
    }
    return maxCount;
}

// Retail: 0x062bc420
void CAsteroidExclusionZoneMgr::NormalizeBillboardDensity(int totalCount)
{
    // No zero test of totalCount; the count is truncated before scaling.
    float const inverse = (float)(1.0 / (double)(totalCount));
    for (AsteroidExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        AsteroidExclusionZone* const zone = *it;
        int const count = (int)((long long)(zone->BillboardCount));
        if ((double)(count) > 0.0)
            zone->BillboardCount = (float)((double)(count) * inverse);
    }
}

// Retail: 0x062a2b70
void CAsteroidExclusionZoneMgr::SetMaxCliasteroidExclusionDistance(float dist)
{
    // Squared: compared directly against AsteroidExclusionZone::MaxDistSq.
    m_MaxCliDist = dist * dist;
}

// Retail: 0x062a2b80
void CAsteroidExclusionZoneMgr::SetMaxDynamicasteroidExclusionDistance(float dist)
{
    // Squared, as in SetMaxCliasteroidExclusionDistance.
    m_MaxDynDist = dist * dist;
}

// Retail: 0x062bc200
bool CAsteroidExclusionZoneMgr::IsCliasteroidExcluded(const Vector& pos, float* outFrequency)
{
    // No null tests. The zones are sorted by distance, so the scan stops at the first one
    // beyond m_MaxCliDist. A negative or unordered EmptyCubeFrequency excludes
    // outright; otherwise the last containing zone's value is reported.
    *outFrequency = -1.0f;
    for (AsteroidExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        AsteroidExclusionZone* const zone = *it;
        if (zone->MaxDistSq > m_MaxCliDist)
            return false;
        if (zone->ZonePtr->GetImmersion(pos) != 0.0f)
        {
            if (!(zone->EmptyCubeFrequency >= 0.0f))
                return true;
            *outFrequency = zone->EmptyCubeFrequency;
        }
    }
    return false;
}

// Retail: 0x062bc270
bool CAsteroidExclusionZoneMgr::IsCmnasteroidExcluded(const Vector& pos, float* outFrequency)
{
    // As IsCliasteroidExcluded without the distance cut-off.
    *outFrequency = -1.0f;
    for (AsteroidExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        AsteroidExclusionZone* const zone = *it;
        if (zone->ZonePtr->GetImmersion(pos) != 0.0f)
        {
            if (!(zone->EmptyCubeFrequency >= 0.0f))
                return true;
            *outFrequency = zone->EmptyCubeFrequency;
        }
    }
    return false;
}

// Retail: 0x062bc2d0
bool CAsteroidExclusionZoneMgr::IsBillboardExcluded(const Vector& pos, float* outDensity)
{
    // The end of the scan returns false in every case; the found flag only stops further
    // writes to *outDensity.
    bool found = false;
    for (AsteroidExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        AsteroidExclusionZone* const zone = *it;
        if (zone->ExcludeBillboards)
        {
            if (zone->ZonePtr->GetImmersion(pos) != 0.0f)
                return true;
            continue;
        }
        float const density = zone->BillboardCount;
        if (found || !(density > 0.0f))
            continue;
        if (zone->ZonePtr->GetImmersion(pos) != 0.0f)
        {
            found = true;
            *outDensity = density;
        }
    }
    return false;
}

// Retail: 0x062bc370
bool CAsteroidExclusionZoneMgr::IsDynamicAsteroidExcluded(const Vector& pos)
{
    for (AsteroidExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        AsteroidExclusionZone* const zone = *it;
        if (zone->MaxDistSq > m_MaxDynDist)
            return false;
        if (zone->ExcludeDynamicAsteroids && zone->ZonePtr->GetImmersion(pos) != 0.0f)
            return true;
    }
    return false;
}

// --- CNebulaExclusionZoneMgr ---

// Retail: 0x062bc660
CNebulaExclusionZoneMgr::CNebulaExclusionZoneMgr()
    : m_ZonesAllocator(0)
    , m_Begin(nullptr)
    , m_End(nullptr)
    , m_CapacityEnd(nullptr)
    // The original leaves m_MaxDist unset until SetMaxDistance; here it starts at zero.
    , m_MaxDist(0.0f)
{
    // The original copies m_ZonesAllocator from an uninitialised stack byte; the value is
    // never read.
}

// Retail: 0x062a2dc0
CNebulaExclusionZoneMgr::CNebulaExclusionZoneMgr(const CNebulaExclusionZoneMgr& other)
    : m_ZonesAllocator(other.m_ZonesAllocator)
{
    // The zone pointers are shared.
    ZoneArrayCopyConstruct(m_Begin, m_End, m_CapacityEnd, other.m_Begin, other.m_End);
    m_MaxDist = other.m_MaxDist;
}

// Retail: 0x062a2e40
CNebulaExclusionZoneMgr& CNebulaExclusionZoneMgr::operator=(const CNebulaExclusionZoneMgr& other)
{
    // The zones are shared, not copied, and the old ones are not freed.
    if (&m_ZonesAllocator != &other.m_ZonesAllocator)
        ZoneArrayAssign(m_Begin, m_End, m_CapacityEnd, other.m_Begin, other.m_End);
    m_MaxDist = other.m_MaxDist;
    return *this;
}

// Retail: 0x062bc6b0
CNebulaExclusionZoneMgr::~CNebulaExclusionZoneMgr()
{
    ZoneArrayDestroy(m_Begin, m_End, m_CapacityEnd);
}

// Retail: 0x062bc840
bool CNebulaExclusionZoneMgr::IsExcluded(const Vector& pos, ExcludeObjectType type, float* outValue)
{
    // outValue is not touched; no null tests.
    (void)outValue;
    if (type != EOT_NEBULA)
        return false;
    for (NebulaExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        if ((*it)->ZonePtr->GetImmersion(pos) != 0.0f)
            return true;
    }
    return false;
}

// Retail: 0x062bc720
void CNebulaExclusionZoneMgr::push_back(Universe::IZone const* zone, Universe::IZone const* parent)
{
    // An unordered edge fraction reports too.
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

// Retail: 0x062bc890
void CNebulaExclusionZoneMgr::Sort(Vector const* observer)
{
    // NebulaExclusionZone::UpdateDist inlined with two differences: the deltas are rounded to
    // float and summed in (y, z, x) order. observer is not tested.
    Vector const& observerPos = *observer;
    for (NebulaExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        NebulaExclusionZone* const zone = *it;
        if (zone->ZonePtr == nullptr)
            continue;
        Vector const zonePos = zone->ZonePtr->GetPos();
        float const dx = observerPos.x - zonePos.x;
        float const dy = observerPos.y - zonePos.y;
        float const dz = observerPos.z - zonePos.z;
        float const length = (float)(sqrt(((double)(dy) * dy + (double)(dz) * dz) +
                                                     (double)(dx) * dx));
        double const dist = length - (double)(zone->ZonePtr->GetRadius());
        if (dist < 0.0)
            zone->MaxDistSq = 0.0f;
        else
            zone->MaxDistSq = (float)(dist * dist);
    }
    Vc6Sort::Sort(m_Begin, m_End, ZoneCloser());
}

// Retail: 0x062bbe60
NebulaExclusionZone* CNebulaExclusionZoneMgr::back()
{
    // No empty test.
    return *(m_End - 1);
}

// Retail: 0x062bcb40
bool CNebulaExclusionZoneMgr::IsInExclusionZone(const Vector& pos,
                                                NebulaExclusionZone** outZone,
                                                float* outImmersion, bool nearOnly)
{
    // No null tests. With nearOnly the scan stops at the first zone beyond 10.0f; the
    // immersion threshold is 1e-5f.
    *outZone = nullptr;
    *outImmersion = 0.0f;
    for (NebulaExclusionZone** it = m_Begin; it != m_End; ++it)
    {
        NebulaExclusionZone* const zone = *it;
        if (nearOnly && zone->MaxDistSq > 10.0f)
            return false;
        // Compared unrounded.
        double const inside = zone->ZonePtr->GetImmersion(pos);
        if (inside > 9.99999975e-06f)
        {
            *outZone = zone;
            *outImmersion = (float)inside;
            return true;
        }
    }
    return false;
}

// Retail: 0x062a2b70
void CNebulaExclusionZoneMgr::SetMaxDistance(float dist)
{
    // Squared, as in SetMaxCliasteroidExclusionDistance.
    m_MaxDist = dist * dist;
}

} // namespace Exclusion
