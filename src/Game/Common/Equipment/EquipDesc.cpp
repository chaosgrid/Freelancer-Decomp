// EquipDesc, EquipDescVector and EquipDescList: the description of one piece of equipment or
// cargo on an object, and the collections of them.
//
// Also EquipDesc::CARGO_BAY_HP_NAME and the exported std::list / std::vector<EquipDesc> and
// WeightedVector<unsigned int> instantiations. CARGO_BAY_HP_NAME is StringAlloc'd by a dynamic
// initialiser, so StringCache.cpp (GStringCacheOwner) must precede this file; among the
// goods files this one comes first (then Constants.cpp, Loadout.cpp,
// GoodList.cpp).
//
// Retail: Common.dll.

#include "Common/EquipmentArchetype.h"
#include "Common/GoodList.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DACOM/CallDacomStricmp.h"
#include "DACOM/DACOM.h"

#include <cstddef>
#include <list>
#include <new>
#include <set>
#include <vector>

// Variables local to this file.
namespace
{
    // The source file name this file's FDUMP lines carry.
    char const* const EQUIP_DESC_SOURCE = "EquipDesc.cpp";

    // The equipment ids GetCargoSpaceOccupied has reported as missing.
    std::set<unsigned> g_ReportedMissingCargoArchIDs;
} // namespace

// ---------------------------------------------------------------------------
// EquipDesc
// ---------------------------------------------------------------------------

// Allocated by a dynamic initialiser.
CacheString const EquipDesc::CARGO_BAY_HP_NAME = { StringAlloc("BAY", false) };

// Field offsets are asserted below.
// Retail: 0x06309ae0
EquipDesc::EquipDesc()
    : Cached(0)
    , ID(SUBOBJ_ID_NONE)
    , ArchID(0)
    , Hardpoint(CARGO_BAY_HP_NAME)
    , Equipped(false)
    , Health(1.0f)
    , Count(1)
    , Mission(false)
    , Owner(0)
{
}

// Retail: 0x06263c60
EquipDesc::EquipDesc(EquipDesc const& other)
{
    Cached = other.Cached;
    ID = other.ID;
    ArchID = other.ArchID;
    Hardpoint = other.Hardpoint;
    Equipped = other.Equipped;
    Health = other.Health;
    Count = other.Count;
    Mission = other.Mission;
    Owner = other.Owner;
}

// Retail: 0x06263b70
unsigned short EquipDesc::GetID() const
{
    return ID;
}

// Retail: 0x06263b80
CacheString const& EquipDesc::GetHardpoint() const
{
    return Hardpoint;
}

// Retail: 0x06263ba0
float EquipDesc::GetStatus() const
{
    return Health;
}

// Retail: 0x06309b20
void EquipDesc::SetID(unsigned short newID)
{
    ID = newID;
}

void EquipDesc::SetArchID(unsigned arch)
{
    ArchID = arch;
}

// Retail: 0x0633bad0
void EquipDesc::SetCount(int newCount)
{
    Count = newCount;
}

// Retail: 0x06309b40
void EquipDesc::SetHardpoint(CacheString const& hp)
{
    Hardpoint = hp;
}

void EquipDesc::SetEquipped(unsigned char on)
{
    Equipped = on;
}

void EquipDesc::SetStatus(float healthValue)
{
    Health = healthValue;
}

// Retail: 0x06309b80
void EquipDesc::MakeInternal()
{
    Hardpoint = CARGO_BAY_HP_NAME;
}

// Retail: 0x06309b60
bool EquipDesc::IsInternal() const
{
    return Hardpoint.Value == CARGO_BAY_HP_NAME.Value;
}

bool EquipDesc::GetTemporary() const
{
    return Mission;
}

// Retail: 0x06309ad0
unsigned EquipDesc::GetArchID() const
{
    return ArchID;
}

// Retail: 0x06263b90
unsigned char EquipDesc::IsEquipped() const
{
    return Equipped;
}

// Retail: 0x06263bb0
int EquipDesc::GetCount() const
{
    return Count;
}

// Retail: 0x06263bd0
void EquipDesc::SetTemporary(bool on)
{
    Mission = on;
}

// Retail: 0x062629e0
int EquipDesc::GetOwner() const
{
    return (int)Owner;
}

void EquipDesc::SetOwner(int newOwner)
{
    Owner = (unsigned)newOwner;
}

// Only cargo-bay items with a nonzero ArchID occupy space. The product is returned unrounded
// (hence double). An item whose equipment does not exist (from a save file or the network)
// occupies no space; the silent lookup keeps the log to one line per id.
// Retail: 0x06309b90
double EquipDesc::GetCargoSpaceOccupied() const
{
    if (Hardpoint.Value != CARGO_BAY_HP_NAME.Value || ArchID == 0)
        return 0.0;
    Archetype::CEquipmentArchetype* arch = Archetype::g_EquipmentDB.Find(ArchID);
    if (arch == nullptr)
    {
        if (g_ReportedMissingCargoArchIDs.insert(ArchID).second)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Equipment 0x%08x of a cargo item does not exist; the "
                  "item occupies no cargo space\n",
                  EQUIP_DESC_SOURCE, __LINE__, ArchID);
        }
        return 0.0;
    }
    return (double)Count * arch->Volume;
}

bool EquipDesc::IsSameStack(EquipDesc const& other) const
{
    return ArchID == other.ArchID && Mission == other.Mission && Owner == other.Owner &&
           CallDacomStricmp(Hardpoint.Value, other.Hardpoint.Value) == 0;
}

// A full-health stack (not below 1.0, which includes NaN) takes the incoming health. Two damaged
// stacks add their healths: from 1.0 up the counts add and the health is the part above 1.0;
// below 1.0 the two damaged units count as one.
void EquipDesc::AddToStack(EquipDesc const& added)
{
    if (!(Health < 1.0f))
    {
        Count += added.Count;
        Health = added.Health;
    }
    else if (!(added.Health < 1.0f))
    {
        Count += added.Count;
    }
    else
    {
        // The sum of two floats is exact in a double.
        double const sum = (double)Health + added.Health;
        int const total = added.Count + Count;
        if (!(sum < 1.0))
        {
            Count = total;
            Health = (float)(sum - 1.0);
        }
        else
        {
            Health = (float)sum;
            Count = total - 1;
        }
    }
}

// Retail: 0x06266310
EquipDescVector::EquipDescVector()
    : AllocPad(0)
    , Begin(nullptr)
    , End(nullptr)
    , Cap(nullptr)
{
}

// Allocates exactly other.size() elements, also when that is 0 (operator new(0)).
// Retail: 0x06263cf0
EquipDescVector::EquipDescVector(EquipDescVector const& other)
    : AllocPad(other.AllocPad)
    , Begin(nullptr)
    , End(nullptr)
    , Cap(nullptr)
{
    int count = (other.Begin != nullptr) ? (int)(other.End - other.Begin) : 0;
    if (count < 0) // the original allocator's own clamp
        count = 0;
    Begin = (EquipDesc*)::operator new(count * sizeof(EquipDesc));
    EquipDesc* dst = Begin;
    for (EquipDesc const* src = other.Begin; src != other.End; ++src, ++dst)
        new (dst) EquipDesc(*src);
    End = dst;
    Cap = dst;
}

// EquipDesc is trivially destructible; no element destructor runs.
// Retail: 0x06269110
EquipDescVector::~EquipDescVector()
{
    ::operator delete(Begin);
    Begin = nullptr;
    End = nullptr;
    Cap = nullptr;
}

// The original's vector assignment (unsigned size compares). AllocPad is never touched.
// Shrinking or equal assigns in place; within capacity assigns then copy-constructs the rest
// after End; otherwise reallocates to exactly other.size().
// Retail: 0x06263d90
EquipDescVector& EquipDescVector::operator=(EquipDescVector const& other)
{
    if (this == &other)
        return *this;

    unsigned otherCount = (other.Begin != nullptr) ? (unsigned)(other.End - other.Begin) : 0;
    unsigned ownCount = (Begin != nullptr) ? (unsigned)(End - Begin) : 0;
    if (otherCount <= ownCount)
    {
        EquipDesc* dst = Begin;
        for (EquipDesc const* src = other.Begin; src != other.End; ++src, ++dst)
            *dst = *src;
        End = Begin + ((other.Begin != nullptr) ? (other.End - other.Begin) : 0);
        return *this;
    }

    unsigned ownCapacity = (Begin != nullptr) ? (unsigned)(Cap - Begin) : 0;
    if (otherCount <= ownCapacity)
    {
        EquipDesc const* mid = other.Begin + ((Begin != nullptr) ? (End - Begin) : 0);
        EquipDesc* dst = Begin;
        for (EquipDesc const* src = other.Begin; src != mid; ++src, ++dst)
            *dst = *src;
        dst = End;
        for (EquipDesc const* src = mid; src != other.End; ++src, ++dst)
            new (dst) EquipDesc(*src);
        End = Begin + ((other.Begin != nullptr) ? (other.End - other.Begin) : 0);
        return *this;
    }

    ::operator delete(Begin);
    int newCount = (other.Begin != nullptr) ? (int)(other.End - other.Begin) : 0;
    if (newCount < 0) // the original allocator's own clamp
        newCount = 0;
    Begin = (EquipDesc*)::operator new(newCount * sizeof(EquipDesc));
    EquipDesc* dst = Begin;
    for (EquipDesc const* src = other.Begin; src != other.End; ++src, ++dst)
        new (dst) EquipDesc(*src);
    Cap = dst;
    End = dst;
    return *this;
}

// Growth helper for Append, the ctor from a list and AddEquipmentItem. The original roughly
// doubles the capacity; this grows to exactly the size needed.
void EquipDescVector::EnsureCapacity(unsigned extraCount)
{
    const unsigned oldCount = (unsigned)(End - Begin);
    const unsigned oldCap = (unsigned)(Cap - Begin);
    const unsigned newCount = oldCount + extraCount;
    if (oldCap >= newCount)
        return;

    EquipDesc* newBuf = (EquipDesc*)::operator new(newCount * sizeof(EquipDesc));
    for (unsigned index = 0; index < oldCount; ++index)
        new (&newBuf[index]) EquipDesc(Begin[index]);
    ::operator delete(Begin);
    Begin = newBuf;
    End = newBuf + oldCount;
    Cap = newBuf + newCount;
}

void EquipDescVector::PushBack(EquipDesc const& item)
{
    EnsureCapacity(1);
    new (End) EquipDesc(item);
    ++End;
}

// Retail: 0x06309e40
EquipDescVector::EquipDescVector(EquipDescList const& other)
    : AllocPad(0)
    , Begin(nullptr)
    , End(nullptr)
    , Cap(nullptr)
{
    const unsigned count = (unsigned)other.Count();
    if (count == 0)
        return;

    Begin = (EquipDesc*)::operator new(count * sizeof(EquipDesc));
    unsigned index = 0;
    for (std::list<EquipDesc>::const_iterator it = other.begin(); it != other.end();
         ++it, ++index)
        new (&Begin[index]) EquipDesc(*it);
    End = Begin + count;
    Cap = Begin + count;
}

// Retail: 0x06309be0
void EquipDescVector::Append(EquipDescVector const& other)
{
    const unsigned addCount = (unsigned)(other.End - other.Begin);
    if (addCount == 0)
        return;

    EnsureCapacity(addCount);
    for (unsigned index = 0; index < addCount; ++index)
        new (End + index) EquipDesc(other.Begin[index]);
    End += addCount;
}

// Retail: 0x0630a0b0
int EquipDescVector::AddEquipmentItem(EquipDesc const& desc, bool combinable)
{
    if (combinable)
    {
        // The original restarts the scan at Begin when the first entry with the archetype
        // differs in mission flag, owner or hardpoint (DACOM stricmp), finds it again and never
        // ends; here the scan goes on to the next entry with the archetype and appends when
        // none matches all three.
        for (EquipDesc* it = Begin; it != End; ++it)
        {
            if (!it->IsSameStack(desc))
                continue;
            it->AddToStack(desc);
            return 1;
        }
    }

    PushBack(desc);
    return 0;
}

// Retail: 0x0630a350
EquipDesc* EquipDescVector::TraverseEquipmentType(unsigned type, EquipDesc const* prev)
{
    for (EquipDesc* it = Begin; it != End; ++it)
    {
        if (it->ArchID != type)
            continue;

        if (prev == nullptr)
            return it;
        if (prev == it)
            prev = nullptr;
    }
    return nullptr;
}

static_assert(offsetof(EquipDesc, ID) == 2, "EquipDesc+2 id");
static_assert(offsetof(EquipDesc, ArchID) == 4, "EquipDesc+4 arch");
static_assert(offsetof(EquipDesc, Hardpoint) == 8, "EquipDesc+8 hp");
static_assert(offsetof(EquipDesc, Equipped) == 0x0C, "EquipDesc+0xC equipped");
static_assert(offsetof(EquipDesc, Health) == 0x10, "EquipDesc+0x10 health");
static_assert(offsetof(EquipDesc, Count) == 0x14, "EquipDesc+0x14 count");
static_assert(offsetof(EquipDesc, Mission) == 0x18, "EquipDesc+0x18 mission");
static_assert(offsetof(EquipDesc, Owner) == 0x1C, "EquipDesc+0x1C owner");

// ---------------------------------------------------------------------------
// EquipDescList. freelancer.exe holds one static instance.
// ---------------------------------------------------------------------------
EquipDescList::EquipDescList()
    : m_Items()
{
}

EquipDescList::~EquipDescList()
{
}

// Returns 0/1 and never assigns an ID; same health-aware merge as
// EquipDescVector::AddEquipmentItem.
// Retail: 0x0630a4d0
int EquipDescList::AddEquipmentItem(EquipDesc const& desc, bool combinable)
{
    if (combinable)
    {
        // The original restarts the scan at begin() when the first entry with the archetype
        // differs in mission flag, owner or hardpoint (DACOM stricmp), finds it again and
        // never ends; here the scan goes on to the next entry with the archetype and appends
        // when none matches all three.
        for (std::list<EquipDesc>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
        {
            if (!it->IsSameStack(desc))
                continue;
            it->AddToStack(desc);
            return 1;
        }
    }

    m_Items.push_back(desc);
    return 0;
}

// Retail: 0x0630a460
void EquipDescList::Append(EquipDescList const& other)
{
    for (std::list<EquipDesc>::const_iterator it = other.m_Items.begin(); it != other.m_Items.end(); ++it)
        m_Items.push_back(*it);
}

// Retail: 0x0630a380
EquipDescList::EquipDescList(EquipDescVector const& other)
    : m_Items()
{
    const unsigned count = (other.begin() != nullptr)
        ? (unsigned)(other.End - other.begin())
        : 0;
    for (unsigned index = 0; index < count; ++index)
        m_Items.push_back(other.begin()[index]);
}

// countToRemove -1 removes the whole stack; a partial removal resets Health to
// 1.0. Returns -1 if id is not found, 0 if the item was erased, 1 if some Count is left.
// Retail: 0x0630a660
int EquipDescList::RemoveEquipmentItem(unsigned short id, int countToRemove)
{
    for (std::list<EquipDesc>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
    {
        EquipDesc& item = *it;
        if (item.ID != id)
            continue;

        if (countToRemove == -1)
        {
            item.Count = 0;
        }
        else
        {
            item.Count -= countToRemove;
            item.Health = 1.0f;
        }

        if (item.Count == 0)
        {
            m_Items.erase(it);
            return 0;
        }
        return 1;
    }
    return -1;
}

EquipDesc* EquipDescList::FindEquipmentItem(unsigned short id)
{
    for (std::list<EquipDesc>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
    {
        if (it->ID == id)
            return &*it;
    }
    return nullptr;
}

EquipDesc const* EquipDescList::FindEquipmentItem(unsigned short id) const
{
    return const_cast<EquipDescList*>(this)->FindEquipmentItem(id);
}

// Matches by Hardpoint pointer identity.
// Retail: 0x0630a6e0
EquipDesc* EquipDescList::FindEquipmentItem(CacheString const& hp)
{
    for (std::list<EquipDesc>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
    {
        if (it->Hardpoint.Value == hp.Value)
            return &*it;
    }
    return nullptr;
}

// Retail: 0x0630a6e0
EquipDesc const* EquipDescList::FindEquipmentItem(CacheString const& hp) const
{
    return const_cast<EquipDescList*>(this)->FindEquipmentItem(hp);
}

// First match, or the next one after prev.
// Retail: 0x0630a710
EquipDesc* EquipDescList::TraverseEquipmentType(unsigned type, EquipDesc const* prev)
{
    for (std::list<EquipDesc>::iterator node = m_Items.begin(); node != m_Items.end(); ++node)
    {
        EquipDesc* it = &*node;
        if (it->ArchID != type)
            continue;

        if (prev == nullptr)
            return it;
        if (prev == it)
            prev = nullptr;
    }
    return nullptr;
}

// Retail: 0x0630a750
EquipDesc const* EquipDescList::TraverseEquipmentType(unsigned type, EquipDesc const* prev) const
{
    return const_cast<EquipDescList*>(this)->TraverseEquipmentType(type, prev);
}

// The original restarts the list scan on each rejected candidate; both branches here
// scan directly, with the same result (first eligible match, or the global best).
// Retail: 0x0630a790
EquipDesc const* EquipDescList::FindMatchingCargo(unsigned type, int needCount, float targetHealth) const
{
    if (ArchIsCombinable(type))
    {
        for (std::list<EquipDesc>::const_iterator it = m_Items.begin(); it != m_Items.end(); ++it)
        {
            EquipDesc const& item = *it;
            if (item.ArchID == type && !item.Mission && item.Count >= needCount)
                return &item;
        }
        return nullptr;
    }

    EquipDesc const* best = nullptr;
    float bestDiff = 2.0f; // nothing found yet
    for (std::list<EquipDesc>::const_iterator it = m_Items.begin(); it != m_Items.end(); ++it)
    {
        EquipDesc const& item = *it;
        if (item.ArchID != type || item.Mission || item.Equipped)
            continue;

        // The difference stays unrounded; unordered keeps the old best and
        // only the winner is rounded to float.
        double const diff = (double)targetHealth - item.Health;
        if (diff < bestDiff)
        {
            bestDiff = (float)diff;
            best = &item;
        }
    }
    return best;
}

// Each unrounded per-item product is added to the float total, rounded each step.
// Retail: 0x0630a8e0
float EquipDescList::GetCargoSpaceOccupied() const
{
    float total = 0.0f;
    for (std::list<EquipDesc>::const_iterator it = m_Items.begin(); it != m_Items.end(); ++it)
        total = (float)(it->GetCargoSpaceOccupied() + total);
    return total;
}

// ===========================================================================
// The original Common.dll exports every member of its std::list<EquipDesc> (55) and
// std::vector<EquipDesc> (47); FreeLancer.exe, Server.dll and rpclocal.dll import them by
// name. Here the current instantiations are exported; the importing declarations are in
// EquipDesc.h.
// ===========================================================================
template class COMMON_API std::list<EquipDesc>;
template class COMMON_API std::vector<EquipDesc>;

// WeightedVector<unsigned int>: the original exports nine members (three ctors, the dtor, two
// operator=, GetSumOfWeights and the const and non-const Pick).
template class COMMON_API WeightedVector<unsigned int>;
