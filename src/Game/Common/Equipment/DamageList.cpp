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

// Retail: 0x062bbb90
bool DamageEntry::operator<(DamageEntry const& other) const
{
    // As in the original, operator< and operator> are swapped (this one is "greater than").
    return other.SubObjID < SubObjID;
}

// Retail: 0x062bbbb0
bool DamageEntry::operator>(DamageEntry const& other) const
{
    // Swapped with operator<, see above.
    return SubObjID < other.SubObjID;
}

// Retail: 0x062bbce0
char const* DamageEntry::FateToString(SubObjFate value)
{
    // Returns "???" for every value.
    (void)value;
    return "???";
}

// ============================================================================
// DamageList
// ============================================================================

// Retail: 0x06280f70
DamageList::DamageList()
    : Count(0)
    , Destroyed(false)
    , Cause(DamageCause::UNKNOWN)
    , InflictorID(0)
    , InflictorOwner(0)
{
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
    // std::list's own destructor frees the nodes.
}

// Retail: 0x062bbc00
void DamageList::AddDamageEntry(unsigned short subObjID, float hitPts, DamageEntry::SubObjFate fate)
{
    // One entry per SubObjID, unbounded list. An existing entry keeps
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

    // SubObjID 1 is the root/hull: hull at or below zero marks the object destroyed.
    if (subObjID == 1 && hitPts <= 0.0f)
        Destroyed = true;
}

// Retail: 0x062bbbd0
float DamageList::GetHitPtsLeft(unsigned short subObjID) const
{
    // -1.0f (DamageEntry's default) when there is no entry.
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

// Retail: 0x06332f50
void DamageList::SetCause(DamageCause newCause)
{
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

// Retail: 0x062bbce0
char const* DamageList::DmgCauseToString(DamageCause value)
{
    // Returns "???" for every value; Common.dll has no per-value strings.
    (void)value;
    return "???";
}

// ===========================================================================
// Common.dll exports its std::list<DamageEntry> instantiation. The importing declaration is in
// DamageList.h.
// ===========================================================================
template class COMMON_API std::list<DamageEntry>;
