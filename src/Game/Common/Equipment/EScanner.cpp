// ScanList and CEScanner: the scanner equipment and the list of objects it has in range.
//
// Declared in UtilityEquip.h; shared helpers are in EquipInternal.h.
//
// Retail: Common.dll, class CEScanner.

#include "Common/Equip.h"
#include "Common/Geometry.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Solar.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"

#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "EquipInternal.h"

using namespace CmnCequip;

// ============================================================
// CEScanner -- scanner equipment
// ============================================================

// Helpers local to this file.
namespace
{
    const float SCANNER_ONE = 1.0f;

    // The object types a scanner lists: solars (no waypoints), ships, guided missiles, mines,
    // loot and asteroids. A scanner on a static solar leaves out the solars and asteroids.
    constexpr unsigned SCAN_TYPES = OBJ_SOLAR_NO_WAYPOINT_MASK | OBJ_SHIP_MASK | OBJ_GUIDED |
                                    OBJ_MINE | OBJ_LOOT | OBJ_ASTEROID;
    constexpr unsigned STATIC_SOLAR_SCAN_TYPES = OBJ_SHIP_MASK | OBJ_GUIDED | OBJ_MINE | OBJ_LOOT;

    // Every ScanList member converts an IObjRW to its CWatchable base, keeping null as null.
    CWatchable const* ScannerWatchableOf(IObjRW* obj)
    {
        return obj;   // the IObjRW -> CWatchable base conversion keeps null as null
    }
} // namespace

// ============================================================
// ScanList
// ============================================================

// Retail: 0x062c2610
ScanList::ScanList()
    : m_Count(0)
    , m_Capacity(0x100)
{
}

// The BaseWatcher copy constructor, per entry. A target that names no object
// counts as none.
// Retail: 0x062948b0
ScanList::ScanList(ScanList const& other)
    : m_Count(other.m_Count)
    , m_Capacity(other.m_Capacity)
{
    for (int index = 0; index < 256; ++index)
    {
        CWatchable const* srcWatched = other.m_Entries[index].Target();
        if (IsLiveWatchable(srcWatched))
            m_Entries[index].Set(srcWatched);
    }
}

// Not BaseWatcher::operator=, which is a raw copy with no chain maintenance.
// Retail: 0x06294960
ScanList& ScanList::operator=(ScanList const& other)
{
    for (int index = 0; index < 256; ++index)
    {
        // The source's object, converted back to its Watchable; a target that names no object
        // gives null.
        m_Entries[index].Set(ObjRwFromWatchable(other.m_Entries[index].Target()));
    }
    m_Count = other.m_Count;
    m_Capacity = other.m_Capacity;
    return *this;
}

// Only the bookkeeping; the entries keep their watch links until overwritten.
// Retail: 0x062c2660
void ScanList::Reset()
{
    m_Count = 0;
    m_Capacity = 0x100;
}

// Retail: 0x062c2680
bool ScanList::Add(IObjRW* obj)
{
    if (m_Count >= m_Capacity)
        return false;
    int index = m_Count;
    ++m_Count;
    m_Entries[index].Set(ScannerWatchableOf(obj));
    return true;
}

// Erase-remove compaction over [0, m_Count); entries beyond keep their old links.
// Retail: 0x062c26c0
void ScanList::Remove(IObjRW* obj)
{
    int writeIndex = 0;
    for (int readIndex = 0; readIndex < m_Count; ++readIndex)
    {
        CWatchable const* watched = m_Entries[readIndex].Target();
        IObjRW* watchedOwner = (watched != nullptr)
            ? const_cast<IObjRW*>(static_cast<IObjRW const*>(watched))
            : nullptr;
        if (watchedOwner != obj)
        {
            // Rebuilt from the owner, so a watcher whose owner is null is written back as null.
            m_Entries[writeIndex].Set(ScannerWatchableOf(watchedOwner));
            ++writeIndex;
        }
    }
    m_Count = writeIndex;
}

// Two phases, each candidate gated through filt->AddObj (no null check on filt): a
// spatial-bucket sphere query of up to 0x800 hits for the OBJ_SOLAR_NO_WAYPOINT_MASK types, then
// a GetNext walk for the other types tested strictly closer than range. A full list ends
// phase 1 but returns from phase 2. Returns the number appended.
// Retail: 0x062c2720
int ScanList::AddInRange(Vector const& pos, float range, IObjDB* db, unsigned typeMask,
                           CFilter* filt)
{
    float rangeSq = range * range;
    int added = 0;

    if (typeMask & OBJ_SOLAR_NO_WAYPOINT_MASK)
    {
        ISpatialPartition* bucket = db->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
        if (bucket != nullptr)
        {
            Geometry::Sphere sphere;
            sphere.center = pos;
            sphere.radius = range;
            SpatialQueryResult query;
            query.Capacity = 0x800;
            query.Count = 0;

            int result = bucket->QuerySphere(&sphere, &query);
            if (result != 0 && query.Count != 0)
            {
                for (unsigned index = 0; index < query.Count; ++index)
                {
                    IObjRW* candidate = static_cast<IObjRW*>(query.Items[index]);
                    if (m_Count >= m_Capacity)
                        break;
                    if (filt->AddObj(candidate))
                    {
                        Add(candidate);
                        ++added;
                    }
                }
            }
        }
    }

    ObjDBCursor iterState(typeMask & ~OBJ_SOLAR_NO_WAYPOINT_MASK);

    IObjRW* candidate = db->GetNext(&iterState);
    while (candidate != nullptr)
    {
        Vector const* candPos = &candidate->GetPosition();

        // Unrounded, summed (x^2 + y^2) + z^2; NaN is skipped.
        double dx = (double)candPos->x - pos.x;
        double dy = (double)candPos->y - pos.y;
        double dz = (double)candPos->z - pos.z;
        double distSq = (dx * dx + dy * dy) + dz * dz;
        if (distSq < rangeSq)
        {
            if (m_Count >= m_Capacity)
                return added;
            if (filt->AddObj(candidate))
            {
                Add(candidate);
                ++added;
            }
        }

        candidate = db->GetNext(&iterState);
    }

    return added;
}

// Helpers local to this file.
namespace
{
    // A static CSolar gets the restricted mask.
    bool OwnerIsStaticSolar(CEqObj const* owner)
    {
        if (owner == nullptr)
            return false;
        if (!IsObjectClass(owner, CObject::CLASS_SOLAR))
            return false;
        return !static_cast<CSolar const*>(owner)->IsDynamic();
    }
} // namespace

// Retail: 0x0629f4e0
CEScanner::CEScanner(CEqObj* ownerObj, unsigned short equipID, Archetype::CScannerArchetype const* archObj,
                     bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_SCANNER, ownerObj, equipID, archObj, missionFlag)
{
    this->MissionFlag = missionFlag;
    CargoVecBegin = nullptr;
    CargoVecEnd = nullptr;
    CargoVecCapacityEnd = nullptr;
    CachedTypeMask = 0;
    CEquip::Activate(true);
}

// Retail: 0x06294be0
CEScanner::CEScanner(CEScanner const& other)
    : CInternalEquip(other)
    , ScanList::CFilter(other)
    , Scans(other.Scans)
    , MissionFlag(other.MissionFlag)
{
    // The vector<EquipDesc> copy: exact fit, allocated even for an empty source.
    int srcSize = (other.CargoVecBegin == nullptr) ? 0 : (int)(other.CargoVecEnd - other.CargoVecBegin);
    if (srcSize < 0)
        srcSize = 0;
    CargoVecBegin = new EquipDesc[(unsigned)srcSize];
    EquipDesc* dest = CargoVecBegin;
    for (EquipDesc const* src = other.CargoVecBegin; src != other.CargoVecEnd; ++src, ++dest)
        *dest = *src;
    CargoVecEnd = dest;
    CargoVecCapacityEnd = dest;

    CachedTypeMask = other.CachedTypeMask;
}

// Retail: 0x0629f590
CEScanner::~CEScanner()
{
    CEquip::Destroy();

    delete[] CargoVecBegin;
    CargoVecBegin = nullptr;
    CargoVecEnd = nullptr;
    CargoVecCapacityEnd = nullptr;
}

// Retail: 0x0629f630
void CEScanner::ScanForTypes(unsigned typeMask)
{
    if (!IsFunctioning())
        return;
    if (m_Owner->GetObjectDatabase() == nullptr)
        return;

    unsigned effectiveMask = typeMask;
    if (OwnerIsStaticSolar(m_Owner))
        effectiveMask = typeMask & ~OBJ_SOLAR_NO_WAYPOINT_MASK & ~OBJ_ASTEROID;

    unsigned const newTypes = effectiveMask & ~CachedTypeMask;

    // Unrounded until the float range. Even a zero type mask queries the database.
    double const interference = m_Owner->GetScannerInterference();
    float const range = (float)((SCANNER_ONE - interference) * ScannerArch()->RadarRange);

    Vector const& ownerPos = m_Owner->GetPosition();

    Scans.AddInRange(ownerPos, range, m_Owner->GetObjectDatabase(), newTypes, this);

    CachedTypeMask |= newTypes;
}

// Retail: 0x0629f6d0
void CEScanner::ClearCache()
{
    Scans.Reset();
    CachedTypeMask = 0;
}

// The scan is redone every tick; flags & CObject::NO_SCANNER skips it. As in the original, the
// bit is loaded from the exported constant; the volatile read keeps the load, which link-time
// optimisation would otherwise replace by the constant's value. IsFunctioning is tested twice,
// as in the original.
// Retail: 0x0629f6f0
bool CEScanner::Update(float dt, unsigned flags)
{
    Scans.Reset();
    CachedTypeMask = 0;

    if (!IsFunctioning())
        goto Done;

    if ((flags & *reinterpret_cast<unsigned int const volatile*>(&CObject::NO_SCANNER)) != 0)
        goto Done;

    if (!IsFunctioning())
        goto Done;

    if (m_Owner->GetObjectDatabase() == nullptr)
        goto Done;

    {
        unsigned effectiveMask = SCAN_TYPES;
        if (OwnerIsStaticSolar(m_Owner))
            effectiveMask = STATIC_SOLAR_SCAN_TYPES;

        unsigned newTypes = effectiveMask & ~CachedTypeMask;

        double const interference = m_Owner->GetScannerInterference();
        float const range = (float)((SCANNER_ONE - interference) * ScannerArch()->RadarRange);

        Vector const& ownerPos = m_Owner->GetPosition();

        Scans.AddInRange(ownerPos, range, m_Owner->GetObjectDatabase(), newTypes, this);

        CachedTypeMask |= newTypes;
    }

Done:
    return CEquip::Update(dt, flags);
}

// Distance is re-checked only when the target has stronger interference than the owner.
// Retail: 0x0629f7c0
bool CEScanner::AddObj(IObjRW* obj)
{
    if (obj->GetID() == m_Owner->GetID())
        return false;
    if (!obj->IsTargetable())
        return false;

    float const targetInterference = obj->GetScannerInterference();
    double const ownerInterference = m_Owner->GetScannerInterference();
    // NaN accepts; AddInRange already applied the owner's range.
    if (!(ownerInterference < targetInterference))
        return true;

    float const range = (float)(((double)(SCANNER_ONE) - targetInterference) *
                                          ScannerArch()->RadarRange);
    Vector const& objPos = obj->GetPosition();
    Vector const& ownerPos = m_Owner->GetPosition();
    double const dx = (double)(objPos.x) - ownerPos.x;
    double const dy = (double)(objPos.y) - ownerPos.y;
    double const dz = (double)(objPos.z) - ownerPos.z;
    double const distSq = (dx * dx + dz * dz) + dy * dy;
    // NaN accepts.
    return !((double)(range) * range < distSq);
}

// Retail: 0x0629f880
float CEScanner::GetRadarRange() const
{
    double const interference = m_Owner->GetScannerInterference();
    return (float)((SCANNER_ONE - interference) * ScannerArch()->RadarRange);
}

// Retail: 0x0629f8a0
float CEScanner::GetCargoScanRange() const
{
    double const interference = m_Owner->GetScannerInterference();
    return (float)((SCANNER_ONE - interference) * ScannerArch()->CargoScanRange);
}

// The target's equipment descriptors, verbatim.
// Retail: 0x0629f8c0
CEScanner::ScanResult CEScanner::ScanCargo(CEqObj* target)
{
    // The previous result is cleared first; capacity is kept even on failure.
    CargoVecEnd = CargoVecBegin;
    if (target == nullptr)
        return SCAN_NO_TARGET;

    // The stronger interference wins (the target's rounded to float, the owner's not).
    float const targetInterference = target->GetScannerInterference();
    double interference = (double)(m_Owner->GetScannerInterference());
    if (targetInterference > interference)
        interference = targetInterference;

    Archetype::CScannerArchetype const* const scanner = ScannerArch();
    double const range = (SCANNER_ONE - interference) * scanner->CargoScanRange;
    Vector const& targetPos = target->GetPosition();
    Vector const& ownerPos = m_Owner->GetPosition();
    double const dx = (double)(targetPos.x) - ownerPos.x;
    double const dy = (double)(targetPos.y) - ownerPos.y;
    double const dz = (double)(targetPos.z) - ownerPos.z;
    double const distSq = (dy * dy + dz * dz) + dx * dx;
    // NaN continues.
    if (range * range < distSq)
        return SCAN_TOO_FAR;

    // NaN fails.
    float const threshold = scanner->PowerThreshold;
    if (!(threshold <= m_Owner->GetPower()))
        return SCAN_NOT_ENOUGH_POWER;
    m_Owner->SetPower((float)((double)(m_Owner->GetPower()) - threshold));

    EquipTraverser walk(-1);
    CEquip* equip = target->GetEquipManager().Traverse(walk);
    while (equip != nullptr)
    {
        EquipDesc desc;
        if (!equip->GetEquipDesc(desc))
        {
            equip = target->GetEquipManager().Traverse(walk);
            continue;
        }

        // A vector insert at CargoVecEnd; growth is size + max(size, 1).
        if (CargoVecEnd == CargoVecCapacityEnd)
        {
            unsigned const curSize = CargoVecBegin == nullptr ? 0 :
                (unsigned)(CargoVecEnd - CargoVecBegin);
            unsigned const newCapacity = curSize + (curSize > 1 ? curSize : 1);
            EquipDesc* const newBuf = new EquipDesc[newCapacity];
            for (unsigned index = 0; index < curSize; ++index)
                newBuf[index] = CargoVecBegin[index];
            newBuf[curSize] = desc;
            delete[] CargoVecBegin;
            CargoVecBegin = newBuf;
            CargoVecEnd = newBuf + curSize + 1;
            CargoVecCapacityEnd = newBuf + newCapacity;
        }
        else
        {
            *CargoVecEnd = desc;
            ++CargoVecEnd;
        }

        equip = target->GetEquipManager().Traverse(walk);
    }

    return SCAN_COMPLETE;
}

Archetype::CScannerArchetype const* CEScanner::ScannerArch() const
{
    return static_cast<Archetype::CScannerArchetype const*>(m_Arch);
}

// Retail: 0x0629fba0
CEScanner* __cdecl CEScanner::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_SCANNER)
        return nullptr;
    return static_cast<CEScanner*>(equip);
}

// Retail: 0x0629fba0
CEScanner const* __cdecl CEScanner::Cast(CEquip const* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_SCANNER)
        return nullptr;
    return static_cast<CEScanner const*>(equip);
}
