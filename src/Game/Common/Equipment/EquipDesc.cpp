// EquipDesc, EquipDescVector and EquipDescList: the description of one piece of equipment or
// cargo on an object, and the collections of them.
//
// Also EquipDesc::CARGO_BAY_HP_NAME and the exported std::list / std::vector<EquipDesc> and
// weighted_vector<unsigned int> instantiations. CARGO_BAY_HP_NAME is StringAlloc'd by a dynamic
// initialiser, so StringCache.cpp (GStringCacheOwner) must precede this file; among the
// goods files this one comes first (then Constants.cpp, Loadout.cpp,
// GoodList.cpp).
//
// Retail: Common.dll.

#include "Common/EquipmentArchetype.h"
#include "Common/GoodList.h"
#include "Common/INIReader.h"  // StringAlloc
#include "Common/CmnMisc.h" // SUBOBJ_ID_NONE
#include "DACOM/CallDacomStricmp.h"

#include <cstddef>
#include <list>
#include <new>
#include <vector>

// ---------------------------------------------------------------------------
// EquipDesc
// ---------------------------------------------------------------------------

// Dynamic initialiser FUN_06309bc0 (static-init table entry .data:063ea484).
CacheString const EquipDesc::CARGO_BAY_HP_NAME = { StringAlloc("BAY", false) };

// FUN_06309ae0. Field offsets are asserted below.
EquipDesc::EquipDesc()
    : m_Cached(0)
    , m_ID(SUBOBJ_ID_NONE)
    , m_ArchID(0)
    , m_Hardpoint(CARGO_BAY_HP_NAME.m_Value)
    , m_Equipped(false)
    , m_Health(1.0f)
    , m_Count(1)
    , m_Mission(false)
    , m_Owner(0)
{
}

// FUN_06263c60
EquipDesc::EquipDesc(EquipDesc const& other)
{
    m_Cached = other.m_Cached;
    m_ID = other.m_ID;
    m_ArchID = other.m_ArchID;
    m_Hardpoint = other.m_Hardpoint;
    m_Equipped = other.m_Equipped;
    m_Health = other.m_Health;
    m_Count = other.m_Count;
    m_Mission = other.m_Mission;
    m_Owner = other.m_Owner;
}

// get_id FUN_06263b70, get_hardpoint FUN_06263b80, get_status FUN_06263ba0.
unsigned short EquipDesc::GetID() const
{
    return m_ID;
}

CacheString const& EquipDesc::GetHardpoint() const
{
    // Retail returns the field's address: a CacheString is exactly the one char const* there.
    return *reinterpret_cast<CacheString const*>(&m_Hardpoint);
}

float EquipDesc::GetStatus() const
{
    return m_Health;
}

void EquipDesc::SetID(unsigned short newID)
{
    m_ID = newID;
}

void EquipDesc::SetArchID(unsigned arch)
{
    m_ArchID = arch;
}

void EquipDesc::SetCount(int newCount)
{
    // FUN_0633bad0
    m_Count = newCount;
}

void EquipDesc::SetHardpoint(CacheString const& hp)
{
    m_Hardpoint = hp.m_Value;
}

void EquipDesc::SetEquipped(unsigned char on)
{
    m_Equipped = on;
}

void EquipDesc::SetStatus(float healthValue)
{
    m_Health = healthValue;
}

// FUN_06309b80
void EquipDesc::MakeInternal()
{
    m_Hardpoint = CARGO_BAY_HP_NAME.m_Value;
}

bool EquipDesc::IsInternal() const
{
    return m_Hardpoint == CARGO_BAY_HP_NAME.m_Value;
}

bool EquipDesc::GetTemporary() const
{
    return m_Mission;
}

unsigned EquipDesc::GetArchID() const
{
    return m_ArchID;
}

unsigned char EquipDesc::IsEquipped() const
{
    return m_Equipped;
}

int EquipDesc::GetCount() const
{
    return m_Count;
}

void EquipDesc::SetTemporary(bool on)
{
    m_Mission = on;
}

int EquipDesc::GetOwner() const
{
    return (int)m_Owner;
}

void EquipDesc::SetOwner(int newOwner)
{
    m_Owner = (unsigned)newOwner;
}

// FUN_06309b90. Only cargo-bay items with a nonzero m_ArchID occupy space. The product is left
// in ST0 (hence double); GetEquipment's result is not tested.
double EquipDesc::GetCargoSpaceOccupied() const
{
    if (m_Hardpoint != CARGO_BAY_HP_NAME.m_Value || m_ArchID == 0)
        return 0.0;
    Archetype::CEquipmentArchetype* arch = Archetype::GetEquipment(m_ArchID);
    return (double)m_Count * arch->m_Volume;
}

// FUN_06266310, ICF-folded with weighted_vector<unsigned int>'s default ctor.
EquipDescVector::EquipDescVector()
    : m_AllocPad(0)
    , m_Begin(nullptr)
    , m_End(nullptr)
    , m_Cap(nullptr)
{
}

// FUN_06263cf0. Allocates exactly Other.size() elements, also when that is 0 (operator new(0)).
EquipDescVector::EquipDescVector(EquipDescVector const& other)
    : m_AllocPad(other.m_AllocPad)
    , m_Begin(nullptr)
    , m_End(nullptr)
    , m_Cap(nullptr)
{
    int count = (other.m_Begin != nullptr) ? (int)(other.m_End - other.m_Begin) : 0;
    if (count < 0) // the VC6 allocator's own clamp
        count = 0;
    m_Begin = (EquipDesc*)::operator new(count * sizeof(EquipDesc));
    EquipDesc* dst = m_Begin;
    for (EquipDesc const* src = other.m_Begin; src != other.m_End; ++src, ++dst)
        new (dst) EquipDesc(*src);
    m_End = dst;
    m_Cap = dst;
}

// FUN_06269110. EquipDesc is trivially destructible; retail runs no element destructor.
EquipDescVector::~EquipDescVector()
{
    ::operator delete(m_Begin);
    m_Begin = nullptr;
    m_End = nullptr;
    m_Cap = nullptr;
}

// FUN_06263d90, the VC6 vector assignment (unsigned size compares). m_AllocPad is never touched.
// Shrinking or equal assigns in place; within capacity assigns then copy-constructs the rest
// after End (FUN_0626c1e0); otherwise reallocates to exactly Other.size().
EquipDescVector& EquipDescVector::operator=(EquipDescVector const& other)
{
    if (this == &other)
        return *this;

    unsigned otherCount = (other.m_Begin != nullptr) ? (unsigned)(other.m_End - other.m_Begin) : 0;
    unsigned ownCount = (m_Begin != nullptr) ? (unsigned)(m_End - m_Begin) : 0;
    if (otherCount <= ownCount)
    {
        EquipDesc* dst = m_Begin;
        for (EquipDesc const* src = other.m_Begin; src != other.m_End; ++src, ++dst)
            *dst = *src;
        m_End = m_Begin + ((other.m_Begin != nullptr) ? (other.m_End - other.m_Begin) : 0);
        return *this;
    }

    unsigned ownCapacity = (m_Begin != nullptr) ? (unsigned)(m_Cap - m_Begin) : 0;
    if (otherCount <= ownCapacity)
    {
        EquipDesc const* mid = other.m_Begin + ((m_Begin != nullptr) ? (m_End - m_Begin) : 0);
        EquipDesc* dst = m_Begin;
        for (EquipDesc const* src = other.m_Begin; src != mid; ++src, ++dst)
            *dst = *src;
        dst = m_End;
        for (EquipDesc const* src = mid; src != other.m_End; ++src, ++dst)
            new (dst) EquipDesc(*src);
        m_End = m_Begin + ((other.m_Begin != nullptr) ? (other.m_End - other.m_Begin) : 0);
        return *this;
    }

    ::operator delete(m_Begin);
    int newCount = (other.m_Begin != nullptr) ? (int)(other.m_End - other.m_Begin) : 0;
    if (newCount < 0) // the VC6 allocator's own clamp
        newCount = 0;
    m_Begin = (EquipDesc*)::operator new(newCount * sizeof(EquipDesc));
    EquipDesc* dst = m_Begin;
    for (EquipDesc const* src = other.m_Begin; src != other.m_End; ++src, ++dst)
        new (dst) EquipDesc(*src);
    m_Cap = dst;
    m_End = dst;
    return *this;
}

// Helpers local to this file.
namespace
{
    // Growth helper for append / ctor-from-list / add_equipment_item. Retail roughly doubles
    // the capacity; the helper grows to exactly the size needed. No capacity() accessor
    // exists, so the capacity is not observable.
    void EnsureEquipCapacity(EquipDescVector& vec, unsigned extraCount)
    {
        const unsigned oldCount = (unsigned)(vec.m_End - vec.m_Begin);
        const unsigned oldCap = (unsigned)(vec.m_Cap - vec.m_Begin);
        const unsigned newCount = oldCount + extraCount;
        if (oldCap >= newCount)
            return;

        EquipDesc* newBuf = (EquipDesc*)::operator new(newCount * sizeof(EquipDesc));
        for (unsigned index = 0; index < oldCount; ++index)
            new (&newBuf[index]) EquipDesc(vec.m_Begin[index]);
        ::operator delete(vec.m_Begin);
        vec.m_Begin = newBuf;
        vec.m_End = newBuf + oldCount;
        vec.m_Cap = newBuf + newCount;
    }

    void EquipVectorPushBack(EquipDescVector& vec, EquipDesc const& item)
    {
        EnsureEquipCapacity(vec, 1);
        new (vec.m_End) EquipDesc(item);
        ++vec.m_End;
    }
} // namespace

// FUN_06309e40
EquipDescVector::EquipDescVector(EquipDescList const& other)
    : m_AllocPad(0)
    , m_Begin(nullptr)
    , m_End(nullptr)
    , m_Cap(nullptr)
{
    const unsigned count = (unsigned)other.m_Items.size();
    if (count == 0)
        return;

    m_Begin = (EquipDesc*)::operator new(count * sizeof(EquipDesc));
    unsigned index = 0;
    for (std::list<EquipDesc>::const_iterator it = other.m_Items.begin(); it != other.m_Items.end();
         ++it, ++index)
        new (&m_Begin[index]) EquipDesc(*it);
    m_End = m_Begin + count;
    m_Cap = m_Begin + count;
}

// FUN_06309be0
void EquipDescVector::Append(EquipDescVector const& other)
{
    const unsigned addCount = (unsigned)(other.m_End - other.m_Begin);
    if (addCount == 0)
        return;

    EnsureEquipCapacity(*this, addCount);
    for (unsigned index = 0; index < addCount; ++index)
        new (m_End + index) EquipDesc(other.m_Begin[index]);
    m_End += addCount;
}

// FUN_0630a0b0
int EquipDescVector::AddEquipmentItem(EquipDesc const& desc, bool combinable)
{
    if (combinable)
    {
        // Retail (0630a109..0630a122) restarts the scan at Begin when the first entry with the
        // archetype differs in mission flag, owner or hardpoint (DACOM stricmp), finds it again
        // and never ends; the port goes on to the next entry with the archetype and appends when
        // none matches all three. "Not below 1.0" includes NaN.
        for (EquipDesc* it = m_Begin; it != m_End; ++it)
        {
            if (it->m_ArchID != desc.m_ArchID)
                continue;
            EquipDesc* const match = it;
            if (match->m_Mission != desc.m_Mission || match->m_Owner != desc.m_Owner ||
                CallDacomStricmp(match->m_Hardpoint, desc.m_Hardpoint) != 0)
                continue;

            if (!(match->m_Health < 1.0f))
            {
                // Full-health stack takes the incoming health (overwritten, not summed).
                match->m_Count += desc.m_Count;
                match->m_Health = desc.m_Health;
            }
            else if (!(desc.m_Health < 1.0f))
            {
                match->m_Count += desc.m_Count;
            }
            else
            {
                // The sum stays on the x87 stack (exact in a double).
                double const newHealth = (double)match->m_Health + desc.m_Health;
                const int newCount = desc.m_Count + match->m_Count;
                if (!(newHealth < 1.0))
                {
                    match->m_Count = newCount;
                    match->m_Health = (float)(newHealth - 1.0);
                }
                else
                {
                    match->m_Health = (float)newHealth;
                    match->m_Count = newCount - 1;
                }
            }
            return 1;
        }
    }

    EquipVectorPushBack(*this, desc);
    return 0;
}

// FUN_0630a350
EquipDesc* EquipDescVector::TraverseEquipmentType(unsigned type, EquipDesc const* prev)
{
    for (EquipDesc* it = m_Begin; it != m_End; ++it)
    {
        if (it->m_ArchID != type)
            continue;

        if (prev == nullptr)
            return it;
        if (prev == it)
            prev = nullptr;
    }
    return nullptr;
}

static_assert(offsetof(EquipDesc, m_ID) == 2, "EquipDesc+2 id");
static_assert(offsetof(EquipDesc, m_ArchID) == 4, "EquipDesc+4 arch");
static_assert(offsetof(EquipDesc, m_Hardpoint) == 8, "EquipDesc+8 hp");
static_assert(offsetof(EquipDesc, m_Equipped) == 0x0C, "EquipDesc+0xC equipped");
static_assert(offsetof(EquipDesc, m_Health) == 0x10, "EquipDesc+0x10 health");
static_assert(offsetof(EquipDesc, m_Count) == 0x14, "EquipDesc+0x14 count");
static_assert(offsetof(EquipDesc, m_Mission) == 0x18, "EquipDesc+0x18 mission");
static_assert(offsetof(EquipDesc, m_Owner) == 0x1C, "EquipDesc+0x1C owner");

// ---------------------------------------------------------------------------
// EquipDescList. freelancer.exe holds one static instance (DAT_00672960).
// ---------------------------------------------------------------------------
EquipDescList::EquipDescList()
    : m_Items()
{
}

EquipDescList::~EquipDescList()
{
}

// FUN_0630a4d0. Returns 0/1 and never assigns an Id; same health-aware merge as
// EquipDescVector::add_equipment_item.
int EquipDescList::AddEquipmentItem(EquipDesc const& desc, bool combinable)
{
    if (combinable)
    {
        // Retail (0630a4e6) restarts the scan at begin() when the first entry with the
        // archetype differs in mission flag, owner or hardpoint (DACOM stricmp), finds it
        // again and never ends; the port goes on to the next entry with the archetype and
        // appends when none matches all three.
        for (std::list<EquipDesc>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
        {
            if (it->m_ArchID != desc.m_ArchID)
                continue;
            EquipDesc* const match = &*it;
            if (match->m_Mission != desc.m_Mission || match->m_Owner != desc.m_Owner ||
                CallDacomStricmp(match->m_Hardpoint, desc.m_Hardpoint) != 0)
                continue;

            if (!(match->m_Health < 1.0f))
            {
                match->m_Count += desc.m_Count;
                match->m_Health = desc.m_Health;
            }
            else if (!(desc.m_Health < 1.0f))
            {
                match->m_Count += desc.m_Count;
            }
            else
            {
                double const newHealth = (double)desc.m_Health + match->m_Health;
                const int newCount = desc.m_Count + match->m_Count;
                if (!(newHealth < 1.0))
                {
                    match->m_Count = newCount;
                    match->m_Health = (float)(newHealth - 1.0);
                }
                else
                {
                    match->m_Health = (float)newHealth;
                    match->m_Count = newCount - 1;
                }
            }
            return 1;
        }
    }

    m_Items.push_back(desc);
    return 0;
}

// FUN_0630a460
void EquipDescList::Append(EquipDescList const& other)
{
    for (std::list<EquipDesc>::const_iterator it = other.m_Items.begin(); it != other.m_Items.end(); ++it)
        m_Items.push_back(*it);
}

// FUN_0630a380
EquipDescList::EquipDescList(EquipDescVector const& other)
    : m_Items()
{
    const unsigned count = (other.m_Begin != nullptr)
        ? (unsigned)(other.m_End - other.m_Begin)
        : 0;
    for (unsigned index = 0; index < count; ++index)
        m_Items.push_back(other.m_Begin[index]);
}

// FUN_0630a660. CountToRemove -1 removes the whole stack; a partial removal resets Health to
// 1.0. Returns -1 if Id is not found, 0 if the item was erased, 1 if some Count is left.
int EquipDescList::RemoveEquipmentItem(unsigned short id, int countToRemove)
{
    for (std::list<EquipDesc>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
    {
        EquipDesc& item = *it;
        if (item.m_ID != id)
            continue;

        if (countToRemove == -1)
        {
            item.m_Count = 0;
        }
        else
        {
            item.m_Count -= countToRemove;
            item.m_Health = 1.0f;
        }

        if (item.m_Count == 0)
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
        if (it->m_ID == id)
            return &*it;
    }
    return nullptr;
}

EquipDesc const* EquipDescList::FindEquipmentItem(unsigned short id) const
{
    return const_cast<EquipDescList*>(this)->FindEquipmentItem(id);
}

// FUN_0630a6e0. Matches by Hardpoint pointer identity.
EquipDesc* EquipDescList::FindEquipmentItem(CacheString const& hp)
{
    for (std::list<EquipDesc>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
    {
        if (it->m_Hardpoint == hp.m_Value)
            return &*it;
    }
    return nullptr;
}

EquipDesc const* EquipDescList::FindEquipmentItem(CacheString const& hp) const
{
    return const_cast<EquipDescList*>(this)->FindEquipmentItem(hp);
}

// FUN_0630a710 / FUN_0630a750. First match, or the next one after Prev.
EquipDesc* EquipDescList::TraverseEquipmentType(unsigned type, EquipDesc const* prev)
{
    for (std::list<EquipDesc>::iterator node = m_Items.begin(); node != m_Items.end(); ++node)
    {
        EquipDesc* it = &*node;
        if (it->m_ArchID != type)
            continue;

        if (prev == nullptr)
            return it;
        if (prev == it)
            prev = nullptr;
    }
    return nullptr;
}

EquipDesc const* EquipDescList::TraverseEquipmentType(unsigned type, EquipDesc const* prev) const
{
    return const_cast<EquipDescList*>(this)->TraverseEquipmentType(type, prev);
}

// FUN_0630a790. Retail restarts the list scan on each rejected candidate; both branches here
// scan directly, with the same result (first eligible match, or the global best).
EquipDesc const* EquipDescList::FindMatchingCargo(unsigned type, int needCount, float targetHealth) const
{
    if (ArchIsCombinable(type))
    {
        for (std::list<EquipDesc>::const_iterator it = m_Items.begin(); it != m_Items.end(); ++it)
        {
            EquipDesc const& item = *it;
            if (item.m_ArchID == type && !item.m_Mission && item.m_Count >= needCount)
                return &item;
        }
        return nullptr;
    }

    EquipDesc const* best = nullptr;
    float bestDiff = 2.0f; // bit pattern 0x40000000
    for (std::list<EquipDesc>::const_iterator it = m_Items.begin(); it != m_Items.end(); ++it)
    {
        EquipDesc const& item = *it;
        if (item.m_ArchID != type || item.m_Mission || item.m_Equipped)
            continue;

        // The difference stays unrounded on the x87 stack; unordered keeps the old best and
        // only the winner is rounded to float.
        double const diff = (double)targetHealth - item.m_Health;
        if (diff < bestDiff)
        {
            bestDiff = (float)diff;
            best = &item;
        }
    }
    return best;
}

// FUN_0630a8e0. Each unrounded per-item product is added to the float total, rounded each step.
float EquipDescList::GetCargoSpaceOccupied() const
{
    float total = 0.0f;
    for (std::list<EquipDesc>::const_iterator it = m_Items.begin(); it != m_Items.end(); ++it)
        total = (float)(it->GetCargoSpaceOccupied() + total);
    return total;
}

// ===========================================================================
// Retail Common.dll exports every member of its VC6 std::list<EquipDesc> (55) and
// std::vector<EquipDesc> (47); FreeLancer.exe, Server.dll and rpclocal.dll import them by
// name. The port exports the modern instantiations; importing declarations are in EquipDesc.h.
// ===========================================================================
template class COMMON_API std::list<EquipDesc>;
template class COMMON_API std::vector<EquipDesc>;

// weighted_vector<unsigned int>: retail exports nine members (ctors 06266310 / 06261100 /
// 06266330, dtor 06269110, operator= 062665c0 / 06266490, GetSumOfWeights 062666e0, Pick
// const/non-const 06266700).
template class COMMON_API WeightedVector<unsigned int>;
