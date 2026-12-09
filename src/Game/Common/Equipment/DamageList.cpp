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

// Retail: 0x06280f00
DamageEntry::DamageEntry()
    : SubObjID(0)
    , HitPts(-1.0f)
    , Fate(SubObjFate::NONE)
{
}

// Retail: 0x062bbb20
bool DamageEntry::operator==(DamageEntry const& other) const
{
    return SubObjID == other.SubObjID
        && HitPts == other.HitPts
        && Fate == other.Fate;
}

// Retail: 0x062bbb50
bool DamageEntry::operator!=(DamageEntry const& other) const
{
    return !(*this == other);
}

bool DamageEntry::operator<(DamageEntry const& other) const
{
    // FUN_062bbb90. Retail quirk kept: operator< and operator> are swapped (this one is
    // "greater than").
    return other.SubObjID < SubObjID;
}

bool DamageEntry::operator>(DamageEntry const& other) const
{
    // FUN_062bbbb0. Swapped with operator<, see above.
    return SubObjID < other.SubObjID;
}

char const* DamageEntry::FateToString(SubObjFate value)
{
    // FUN_062bbce0, ICF-folded with DamageList::DmgCauseToString: returns .rdata:0639ed24 "???"
    // for every value.
    (void)value;
    return "???";
}

// ============================================================================
// DamageList
// ============================================================================

DamageList::DamageList()
    : Count(0)
    , Destroyed(false)
    , Cause(DamageCause::UNKNOWN)
    , InflictorID(0)
    , InflictorOwner(0)
{
    // FUN_06280f70. Retail allocates the VC6 std::list sentinel node here. Count/m_Destroyed/
    // Cause/InflictorId/inflictorOwner are +0x08/+0x0c/+0x10/+0x14/+0x18.
}

// Retail: 0x06280fc0
DamageList::DamageList(DamageList const& other)
    : Entries(other.Entries)
    , Count(other.Count)
    , Destroyed(other.Destroyed)
    , Cause(other.Cause)
    , InflictorID(other.InflictorID)
    , InflictorOwner(other.InflictorOwner)
{
}

// Retail: 0x06281070
DamageList& DamageList::operator=(DamageList const& other)
{
    if (this != &other)
    {
        Entries = other.Entries;
        Count = other.Count;
        Destroyed = other.Destroyed;
        Cause = other.Cause;
        InflictorID = other.InflictorID;
        InflictorOwner = other.InflictorOwner;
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
    for (DamageEntry& entry : Entries)
    {
        if (entry.SubObjID != subObjID)
            continue;

        // The old value is kept only when strictly less; equal or unordered stores the new.
        entry.HitPts = (entry.HitPts < hitPts) ? entry.HitPts : hitPts;
        if ((int)fate > (int)entry.Fate)
            entry.Fate = fate;
        found = true;
        break;
    }
    if (!found)
    {
        DamageEntry newEntry;
        newEntry.SubObjID = subObjID;
        newEntry.HitPts = hitPts;
        newEntry.Fate = fate;
        Entries.push_back(newEntry);
        ++Count;
    }

    // SubObjId 1 is the root/hull: hull at or below zero marks the object destroyed.
    if (subObjID == 1 && hitPts <= 0.0f)
        Destroyed = true;
}

float DamageList::GetHitPtsLeft(unsigned short subObjID) const
{
    // FUN_062bbbd0. -1.0f (DamageEntry's default) when there is no entry.
    for (DamageEntry const& entry : Entries)
    {
        if (entry.SubObjID == subObjID)
            return entry.HitPts;
    }
    return -1.0f;
}

// Retail: 0x06263a70
DamageCause DamageList::GetCause() const
{
    return Cause;
}

void DamageList::SetCause(DamageCause newCause)
{
    // FUN_06332f50 (ICF-folded with TRANode::set_default_mask,
    // StateMachineMessage::set_delivery_state, EquipDesc::set_status)
    Cause = newCause;
}

unsigned int DamageList::GetInflictorID() const
{
    return InflictorID;
}

// Retail: 0x0633bad0
void DamageList::SetInflictorID(unsigned int id)
{
    InflictorID = id;
}

unsigned int DamageList::GetInflictorOwnerPlayer() const
{
    return InflictorOwner;
}

// Retail: 0x0629afd0
void DamageList::SetInflictorOwnerPlayer(unsigned int player)
{
    InflictorOwner = player;
}

bool DamageList::IsDestroyed() const
{
    return Destroyed;
}

// Retail: 0x06309b50
void DamageList::SetDestroyed(bool value)
{
    Destroyed = value;
}

// Retail: 0x06280fb0
bool DamageList::IsInflictorAPlayer() const
{
    return InflictorOwner != 0;
}

char const* DamageList::DmgCauseToString(DamageCause value)
{
    // FUN_062bbce0, ICF-folded with DamageEntry::FateToString: returns .rdata:0639ed24 "???"
    // for every value; Common.dll has no per-value strings.
    (void)value;
    return "???";
}

// ===========================================================================
// Retail Common.dll exports all 55 members of its VC6 std::list<DamageEntry>; the port exports
// the modern instantiation. The importing declaration is in DamageList.h.
// ===========================================================================
template class COMMON_API std::list<DamageEntry>;
