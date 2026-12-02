// ScanList and CEScanner: the scanner equipment and the list of objects it has in range.
//
// Declared in common_cequip.h; shared helpers are in common_cequip_internal.h.
//
// Retail: Common.dll, class CEScanner.

#include "Common/Equip.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/IObjDB.h"   // IObjDB::GetBucket / GetNext (ScanList::add_in_range)
#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"  // ISpatialPartition (ScanList::add_in_range bucket query)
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
#include "Equipment/common_cequip_internal.h"

using namespace CmnCequip;

// ============================================================
// CEScanner -- scanner equipment
// ============================================================

namespace
{
    const float SCANNER_ONE = 1.0f;

    // IObjRW's Watchable base lives at +8; every ScanList member converts null-preservingly.
    CWatchable const* ScannerWatchableOf(IObjRW* obj)
    {
        return obj;   // the IObjRW -> Watchable base conversion keeps null as null
    }
}

// ============================================================
// ScanList
// ============================================================

// FUN_062c2610 (entries by FUN_062c2920(0)).
ScanList::ScanList()
    : m_Count(0)
    , m_Capacity(0x100)
{
}

// FUN_062948b0: the BaseWatcher copy ctor inlined per entry. A target of 8 (a null IObjRW
// + 8) counts as none.
ScanList::ScanList(ScanList const& other)
    : m_Count(other.m_Count)
    , m_Capacity(other.m_Capacity)
{
    for (int index = 0; index < 256; ++index)
    {
        CWatchable const* srcWatched = other.m_Entries[index].Target();
        if (srcWatched != nullptr && srcWatched != reinterpret_cast<CWatchable const*>(8))
            m_Entries[index].Set(srcWatched);
    }
}

// FUN_06294960. Not BaseWatcher::operator= (0x06280ee0, a raw two-dword copy with no chain
// maintenance), which retail does not call here.
ScanList& ScanList::operator=(ScanList const& other)
{
    for (int index = 0; index < 256; ++index)
    {
        CWatchable const* srcWatched = other.m_Entries[index].Target();
        if (srcWatched == reinterpret_cast<CWatchable const*>(8))
            srcWatched = nullptr;
        m_Entries[index].Set(srcWatched);
    }
    m_Count = other.m_Count;
    m_Capacity = other.m_Capacity;
    return *this;
}

// FUN_062c2660: only the bookkeeping; the entries keep their watch links until overwritten.
void ScanList::Reset()
{
    m_Count = 0;
    m_Capacity = 0x100;
}

// FUN_062c2680
bool ScanList::Add(IObjRW* obj)
{
    if (m_Count >= m_Capacity)
        return false;
    int index = m_Count;
    ++m_Count;
    m_Entries[index].Set(ScannerWatchableOf(obj));
    return true;
}

// FUN_062c26c0: erase-remove compaction over [0, Count); entries beyond keep their old links.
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
            // Rebuilt from the owner, so a watcher on 8 (owner null) is written back as null.
            m_Entries[writeIndex].Set(ScannerWatchableOf(watchedOwner));
            ++writeIndex;
        }
    }
    m_Count = writeIndex;
}

// FUN_062c2720 (follows the listing; Ghidra's output is wrecked by the __chkstk probe of the
// 0x2030-byte frame). Two phases, each candidate gated through Filt->add_obj (no null check on
// Filt): a spatial-bucket sphere query of up to 0x800 hits for the 0xfdff types, then a
// get-next walk for the 0xffff0200 types tested strictly closer than Range. A full list ends
// phase 1 but returns from phase 2. Returns the number appended.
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
            query.capacity = 0x800;
            query.count = 0;

            int result = bucket->QuerySphere(&sphere, &query);
            if (result != 0 && query.count != 0)
            {
                for (unsigned index = 0; index < query.count; ++index)
                {
                    IObjRW* candidate = static_cast<IObjRW*>(query.items[index]);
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

    struct IterState
    {
        unsigned unused0;
        unsigned unused1;
        unsigned mask;
    } iterState = { 0, 0, typeMask & ~OBJ_SOLAR_NO_WAYPOINT_MASK };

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

namespace
{
    // Inlined twice: a static CSolar gets the restricted mask.
    bool OwnerIsStaticSolar(CEqObj const* owner)
    {
        if (owner == nullptr)
            return false;
        if (!IsObjectClass(owner, CObject::CLASS_SOLAR))
            return false;
        return !static_cast<CSolar const*>(owner)->m_Dynamic;
    }
}

// FUN_0629f4e0
CEScanner::CEScanner(CEqObj* ownerObj, unsigned short equipID, Archetype::CScannerArchetype const* archObj,
                     bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_SCANNER, ownerObj, equipID, archObj, missionFlag)
{
    this->m_MissionFlag = missionFlag;
    m_CargoVecBegin = nullptr;
    m_CargoVecEnd = nullptr;
    m_CargoVecCapacityEnd = nullptr;
    m_CachedTypeMask = 0;
    CEquip::Activate(true);
}

// FUN_06294be0
CEScanner::CEScanner(CEScanner const& other)
    : CInternalEquip(other)
    , ScanList::CFilter(other)
    , m_Scans(other.m_Scans)
    , m_MissionFlag(other.m_MissionFlag)
{
    // The VC6 vector<EquipDesc> copy: exact-fit, allocated even for an empty source.
    int srcSize = (other.m_CargoVecBegin == nullptr) ? 0 : (int)(other.m_CargoVecEnd - other.m_CargoVecBegin);
    if (srcSize < 0)
        srcSize = 0;
    m_CargoVecBegin = new EquipDesc[(unsigned)srcSize];
    EquipDesc* dest = m_CargoVecBegin;
    for (EquipDesc const* src = other.m_CargoVecBegin; src != other.m_CargoVecEnd; ++src, ++dest)
        *dest = *src;
    m_CargoVecEnd = dest;
    m_CargoVecCapacityEnd = dest;

    m_CachedTypeMask = other.m_CachedTypeMask;
}

// RVA 0x3f590
CEScanner::~CEScanner()
{
    CEquip::Destroy();

    delete[] m_CargoVecBegin;
    m_CargoVecBegin = nullptr;
    m_CargoVecEnd = nullptr;
    m_CargoVecCapacityEnd = nullptr;
}

// FUN_0629f630
void CEScanner::ScanForTypes(unsigned typeMask)
{
    if (!IsFunctioning())
        return;
    if (m_Owner->m_ObjectDB == nullptr)
        return;

    unsigned effectiveMask = typeMask;
    if (OwnerIsStaticSolar(m_Owner))
        effectiveMask = typeMask & ~OBJ_SOLAR_NO_WAYPOINT_MASK & ~OBJ_ASTEROID;

    unsigned const newTypes = effectiveMask & ~m_CachedTypeMask;

    // Unrounded until the float range. Even a zero type mask queries Db.
    double const interference = m_Owner->GetScannerInterference();
    float const range = (float)((SCANNER_ONE - interference) * ScannerArch()->m_RadarRange);

    Vector const& ownerPos = m_Owner->m_WorldPosition;

    m_Scans.AddInRange(ownerPos, range, m_Owner->m_ObjectDB, newTypes, this);

    m_CachedTypeMask |= newTypes;
}

// FUN_0629f6d0
void CEScanner::ClearCache()
{
    m_Scans.Reset();
    m_CachedTypeMask = 0;
}

// RVA 0x3f6f0: the scan is redone every tick; Flags & CObject::NO_SCANNER skips it. Retail loads
// the bit from the exported constant (0629f719 `test [0639e52ch],ecx`); the volatile read keeps
// the load, which link-time optimisation would otherwise replace by the constant's value.
// IsFunctioning is tested twice, as in retail.
bool CEScanner::Update(float dt, unsigned flags)
{
    m_Scans.Reset();
    m_CachedTypeMask = 0;

    if (!IsFunctioning())
        goto Done;

    if ((flags & *reinterpret_cast<unsigned int const volatile*>(&CObject::NO_SCANNER)) != 0)
        goto Done;

    if (!IsFunctioning())
        goto Done;

    if (m_Owner->m_ObjectDB == nullptr)
        goto Done;

    {
        unsigned effectiveMask = 0x357ffdff;
        if (OwnerIsStaticSolar(m_Owner))
            effectiveMask = 0x157f0000;

        unsigned newTypes = effectiveMask & ~m_CachedTypeMask;

        double const interference = m_Owner->GetScannerInterference();
        float const range = (float)((SCANNER_ONE - interference) * ScannerArch()->m_RadarRange);

        Vector const& ownerPos = m_Owner->m_WorldPosition;

        m_Scans.AddInRange(ownerPos, range, m_Owner->m_ObjectDB, newTypes, this);

        m_CachedTypeMask |= newTypes;
    }

Done:
    return CEquip::Update(dt, flags);
}

// FUN_0629f7c0 (the Filter base at +0x20). Distance is re-checked only when the target has
// stronger interference than the owner.
bool CEScanner::AddObj(IObjRW* obj)
{
    if (obj->GetID() == m_Owner->m_ID)
        return false;
    if (!obj->IsTargetable())
        return false;

    float const targetInterference = obj->GetScannerInterference();
    double const ownerInterference = m_Owner->GetScannerInterference();
    // NaN accepts; add_in_range already applied the owner's range.
    if (!(ownerInterference < targetInterference))
        return true;

    float const range = (float)(((double)(SCANNER_ONE) - targetInterference) *
                                          ScannerArch()->m_RadarRange);
    Vector const& objPos = obj->GetPosition();
    Vector const& ownerPos = m_Owner->m_WorldPosition;
    double const dx = (double)(objPos.x) - ownerPos.x;
    double const dy = (double)(objPos.y) - ownerPos.y;
    double const dz = (double)(objPos.z) - ownerPos.z;
    double const distSq = (dx * dx + dz * dz) + dy * dy;
    // NaN accepts.
    return !((double)(range) * range < distSq);
}

// FUN_0629f880
float CEScanner::GetRadarRange() const
{
    double const interference = m_Owner->GetScannerInterference();
    return (float)((SCANNER_ONE - interference) * ScannerArch()->m_RadarRange);
}

// FUN_0629f8a0
float CEScanner::GetCargoScanRange() const
{
    double const interference = m_Owner->GetScannerInterference();
    return (float)((SCANNER_ONE - interference) * ScannerArch()->m_CargoScanRange);
}

// FUN_0629f8c0: the target's equipment descriptors, verbatim.
CEScanner::ScanResult CEScanner::ScanCargo(CEqObj* target)
{
    // The previous result is cleared first; capacity is kept even on failure.
    m_CargoVecEnd = m_CargoVecBegin;
    if (target == nullptr)
        return SCAN_NO_TARGET;

    // The stronger interference wins (the target's rounded to float, the owner's not).
    float const targetInterference = target->GetScannerInterference();
    double interference = (double)(m_Owner->GetScannerInterference());
    if (targetInterference > interference)
        interference = targetInterference;

    Archetype::CScannerArchetype const* const scanner = ScannerArch();
    double const range = (SCANNER_ONE - interference) * scanner->m_CargoScanRange;
    Vector const& targetPos = target->m_WorldPosition;
    Vector const& ownerPos = m_Owner->m_WorldPosition;
    double const dx = (double)(targetPos.x) - ownerPos.x;
    double const dy = (double)(targetPos.y) - ownerPos.y;
    double const dz = (double)(targetPos.z) - ownerPos.z;
    double const distSq = (dy * dy + dz * dz) + dx * dx;
    // NaN continues.
    if (range * range < distSq)
        return SCAN_TOO_FAR;

    // NaN fails.
    float const threshold = scanner->m_PowerThreshold;
    if (!(threshold <= m_Owner->m_Power))
        return SCAN_NOT_ENOUGH_POWER;
    m_Owner->m_Power = (float)((double)(m_Owner->m_Power) - threshold);

    EquipTraverser walk(-1);
    CEquip* equip = target->m_EquipManager.Traverse(walk);
    while (equip != nullptr)
    {
        EquipDesc desc;
        if (!equip->GetEquipDesc(desc))
        {
            equip = target->m_EquipManager.Traverse(walk);
            continue;
        }

        // The inlined VC6 vector insert at End; growth is size + max(size, 1).
        if (m_CargoVecEnd == m_CargoVecCapacityEnd)
        {
            unsigned const curSize = m_CargoVecBegin == nullptr ? 0 :
                (unsigned)(m_CargoVecEnd - m_CargoVecBegin);
            unsigned const newCapacity = curSize + (curSize > 1 ? curSize : 1);
            EquipDesc* const newBuf = new EquipDesc[newCapacity];
            for (unsigned index = 0; index < curSize; ++index)
                newBuf[index] = m_CargoVecBegin[index];
            newBuf[curSize] = desc;
            delete[] m_CargoVecBegin;
            m_CargoVecBegin = newBuf;
            m_CargoVecEnd = newBuf + curSize + 1;
            m_CargoVecCapacityEnd = newBuf + newCapacity;
        }
        else
        {
            *m_CargoVecEnd = desc;
            ++m_CargoVecEnd;
        }

        equip = target->m_EquipManager.Traverse(walk);
    }

    return SCAN_COMPLETE;
}

// RVA 0x3fb90 (ICF-shared).
Archetype::CScannerArchetype const* CEScanner::ScannerArch() const
{
    return static_cast<Archetype::CScannerArchetype const*>(m_Arch);
}

// RVA 0x3fba0, shared by both overloads.
CEScanner* __cdecl CEScanner::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_SCANNER)
        return nullptr;
    return static_cast<CEScanner*>(equip);
}

CEScanner const* __cdecl CEScanner::Cast(CEquip const* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_SCANNER)
        return nullptr;
    return static_cast<CEScanner const*>(equip);
}
