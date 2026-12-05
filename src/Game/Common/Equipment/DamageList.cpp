// DamageEntry and DamageList: the record of damage dealt to the sub-objects of an object.
//
// A DamageList holds the hit points left per sub-object id with the fate of each, the cause of
// the damage, the inflictor and its owning player, and whether the object was destroyed.
//
// Retail: Common.dll.

#include "Common/CmnMisc.h"
#include "Common/DamageList.h"

// ============================================================================
// DamageEntry
// ============================================================================

DamageEntry::DamageEntry()
    : m_SubObjID(0)
    , m_HitPts(-1.0f)
    , m_Fate(SubObjFate::NONE)
{
    // FUN_06280f00
}

bool DamageEntry::operator==(DamageEntry const& other) const
{
    // FUN_062bbb20
    return m_SubObjID == other.m_SubObjID
        && m_HitPts == other.m_HitPts
        && m_Fate == other.m_Fate;
}

bool DamageEntry::operator!=(DamageEntry const& other) const
{
    // FUN_062bbb50
    return !(*this == other);
}

bool DamageEntry::operator<(DamageEntry const& other) const
{
    // FUN_062bbb90. Retail quirk kept: operator< and operator> are swapped (this one is
    // "greater than").
    return other.m_SubObjID < m_SubObjID;
}

bool DamageEntry::operator>(DamageEntry const& other) const
{
    // FUN_062bbbb0. Swapped with operator<, see above.
    return m_SubObjID < other.m_SubObjID;
}

char const* DamageEntry::FateToString(SubObjFate fate)
{
    // FUN_062bbce0, ICF-folded with DamageList::DmgCauseToString: returns .rdata:0639ed24 "???"
    // for every value.
    (void)fate;
    return "???";
}

// ============================================================================
// DamageList
// ============================================================================

DamageList::DamageList()
    : m_Count(0)
    , m_Destroyed(false)
    , m_Cause(DamageCause::UNKNOWN)
    , m_InflictorID(0)
    , m_InflictorOwner(0)
{
    // FUN_06280f70. Retail allocates the VC6 std::list sentinel node here. Count/m_Destroyed/
    // Cause/InflictorId/m_InflictorOwner are +0x08/+0x0c/+0x10/+0x14/+0x18.
}

DamageList::DamageList(DamageList const& other)
    : m_Entries(other.m_Entries)
    , m_Count(other.m_Count)
    , m_Destroyed(other.m_Destroyed)
    , m_Cause(other.m_Cause)
    , m_InflictorID(other.m_InflictorID)
    , m_InflictorOwner(other.m_InflictorOwner)
{
    // FUN_06280fc0
}

DamageList& DamageList::operator=(DamageList const& other)
{
    // FUN_06281070
    if (this != &other)
    {
        m_Entries = other.m_Entries;
        m_Count = other.m_Count;
        m_Destroyed = other.m_Destroyed;
        m_Cause = other.m_Cause;
        m_InflictorID = other.m_InflictorID;
        m_InflictorOwner = other.m_InflictorOwner;
    }
    return *this;
}

DamageList::~DamageList()
{
    // Retail frees the list nodes; std::list's own destructor does that here.
}

void DamageList::AddDamageEntry(unsigned short subObjID, float hitPts, DamageEntry::SubObjFate fate)
{
    // FUN_062bbc00. One entry per SubObjId, unbounded list. An existing entry keeps
    // min(HitPts) and the more severe (higher) Fate.
    bool found = false;
    for (DamageEntry& entry : m_Entries)
    {
        if (entry.m_SubObjID != subObjID)
            continue;

        // The old value is kept only when strictly less; equal or unordered stores the new.
        entry.m_HitPts = (entry.m_HitPts < hitPts) ? entry.m_HitPts : hitPts;
        if ((int)fate > (int)entry.m_Fate)
            entry.m_Fate = fate;
        found = true;
        break;
    }
    if (!found)
    {
        DamageEntry newEntry;
        newEntry.m_SubObjID = subObjID;
        newEntry.m_HitPts = hitPts;
        newEntry.m_Fate = fate;
        m_Entries.push_back(newEntry);
        ++m_Count;
    }

    // SubObjId 1 is the root/hull: hull at or below zero marks the object destroyed.
    if (subObjID == 1 && hitPts <= 0.0f)
        m_Destroyed = true;
}

float DamageList::GetHitPtsLeft(unsigned short subObjID) const
{
    // FUN_062bbbd0. -1.0f (DamageEntry's default) when there is no entry.
    for (DamageEntry const& entry : m_Entries)
    {
        if (entry.m_SubObjID == subObjID)
            return entry.m_HitPts;
    }
    return -1.0f;
}

DamageCause DamageList::GetCause() const
{
    // FUN_06263a70 (ICF-folded)
    return m_Cause;
}

void DamageList::SetCause(DamageCause newCause)
{
    // FUN_06332f50 (ICF-folded with TRANode::set_default_mask,
    // StateMachineMessage::set_delivery_state, EquipDesc::set_status)
    m_Cause = newCause;
}

unsigned int DamageList::GetInflictorID() const
{
    return m_InflictorID;
}

void DamageList::SetInflictorID(unsigned int id)
{
    // FUN_0633bad0
    m_InflictorID = id;
}

unsigned int DamageList::GetInflictorOwnerPlayer() const
{
    return m_InflictorOwner;
}

void DamageList::SetInflictorOwnerPlayer(unsigned int player)
{
    // FUN_0629afd0
    m_InflictorOwner = player;
}

bool DamageList::IsDestroyed() const
{
    return m_Destroyed;
}

void DamageList::SetDestroyed(bool destroyed)
{
    // FUN_06309b50
    m_Destroyed = destroyed;
}

bool DamageList::IsInflictorAPlayer() const
{
    // FUN_06280fb0
    return m_InflictorOwner != 0;
}

char const* DamageList::DmgCauseToString(DamageCause cause)
{
    // FUN_062bbce0, ICF-folded with DamageEntry::FateToString: returns .rdata:0639ed24 "???"
    // for every value; Common.dll has no per-value strings.
    (void)cause;
    return "???";
}

// ===========================================================================
// Retail Common.dll exports all 55 members of its VC6 std::list<DamageEntry>; the port exports
// the modern instantiation. The importing declaration is in DamageList.h.
// ===========================================================================
template class COMMON_API std::list<DamageEntry>;
