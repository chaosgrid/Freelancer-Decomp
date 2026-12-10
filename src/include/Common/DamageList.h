// DamageCause, DamageEntry and DamageList, the damage a hit or an explosion applies.
//
// Retail: Common.dll, classes DamageEntry and DamageList.

#pragma once

#include "Common/Exports.h"

// ============================================================================
// DamageEntry — single damage record
// ============================================================================

// The cause recorded in a DamageList. Common.dll has no names for these values
// (DamageList::DmgCauseToString returns "???"); the names and uses come from Server.dll,
// Common.dll, FLSDK and FLHook:
//   UNKNOWN             the default
//   COLLISION           CStarSystem collision damage, and hits that are neither bullet nor guided
//   GUN                 a bullet munition hit
//   GUIDED_HIT          a direct guided-munition hit
//   EXPLOSION           countermeasure, fuse or loot blast
//   MISSILE_TORPEDO     guided splash blast without a cruise disruptor
//   CRUISE_DISRUPTER    guided splash blast of a cruise disruptor; drops cruise
//   MINE                mine explosion blast
//   ZONE_DAMAGE         CSrvShip::TickZoneDamage (FLHook: Suicide)
//   REPAIR_DROID        CSrvRepairDroid's repair list
//   REPAIR_KIT          CSrvEqObj::UseRepairKits
//   SHIELD_BATTERY      CSrvEqObj::UseShieldBatteries; such a list boosts the shield
//   LOOT_DECAY          loot expiration, equipment removal notify
//   FUSE                fuse damage, disruptor
//   CARGO_POD_JETTISON  cargo pod jettison destruction
//   DRAIN_SHIELDS       pub::SpaceObj::DrainShields
//   PENDING             the default of CSrvGameObject::m_PendingDamage; Admin
//   INITIAL_SYNC        a player joining a system, the initial damage-state sync
//   WEAPON_RECOVERY     CSrvEqObj restores a weapons-offline hull and the disabled launchers
//                       after 60 s
//   DUMMY_DISRUPTER     FLSDK sentinel
// The causes below 0x10 are the combat ones: a lit death fuse and
// CSrvGameObject::IsDamageBlocked test against 0x10.
enum class DamageCause : int
{
    UNKNOWN = 0,
    COLLISION = 1,
    GUN = 2,
    GUIDED_HIT = 3,
    EXPLOSION = 4,
    MISSILE_TORPEDO = 5,
    CRUISE_DISRUPTER = 6,
    MINE = 7,
    ZONE_DAMAGE = 8,
    REPAIR_DROID = 0x11,
    REPAIR_KIT = 0x12,
    SHIELD_BATTERY = 0x13,
    LOOT_DECAY = 0x14,
    FUSE = 0x15,
    CARGO_POD_JETTISON = 0x16,
    DRAIN_SHIELDS = 0x17,
    PENDING = 0x18,
    INITIAL_SYNC = 0x19,
    WEAPON_RECOVERY = 0x1a,
    DUMMY_DISRUPTER = 0xC0,
};

// The damage of one sub-object: its id, the hit points left and its fate. operator== compares
// all three fields; operator< and operator> compare only SubObjID.
struct COMMON_API DamageEntry
{
    enum class SubObjFate : int
    {
        NONE = 0,
        DESTROYED = 1,
        SEPARATED = 2,
        DISAPPEAR = 3,
        LOOT = 4,
        // Loot from a destroy_hp_attachment fuse ("fate = loot"): dropped like LOOT, but
        // without the controller's EQUIP_DROP_LOOT message.
        FUSE_LOOT = 5,
    };

    DamageEntry();
    // Common.dll exports operator= but no copy constructor; the implicit trivial copy
    // constructor is not exported. The user-declared operator= also keeps move members away.
    DamageEntry& operator=(DamageEntry const&) = default;

    bool operator==(DamageEntry const& other) const;
    bool operator!=(DamageEntry const& other) const;
    bool operator<(DamageEntry const& other) const;
    bool operator>(DamageEntry const& other) const;

    static char const* FateToString(SubObjFate fate);

    unsigned short SubObjID;
    float HitPts;              // default -1.0f
    SubObjFate Fate;           // default SubObjFate::NONE
};

// Common.dll exports every member of this STL instantiation (imported by name by
// FreeLancer.exe, Server.dll and rpclocal.dll). Here the current instantiation
// is exported: the definition is in DamageList.cpp; other modules
// import it through this declaration. It must precede the first use that would implicitly
// instantiate the class, which is why it sits directly after the element type.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::list<DamageEntry>;
#endif

// ============================================================================
// DamageList — list of damage entries for an object
// ============================================================================

// The damage of one hit or explosion: an unbounded list with one DamageEntry per sub-object id,
// the cause, the inflictor and its owning player, and whether the hull (sub-object 1) reached
// zero hit points. AddDamageEntry keeps the lower hit points and the more severe fate.
struct COMMON_API DamageList
{
    DamageList();
    DamageList(DamageList const&);
    DamageList& operator=(DamageList const&);
    ~DamageList();

    // retail: add_damage_entry
    void AddDamageEntry(unsigned short subObjID, float hitPts, DamageEntry::SubObjFate fate);
    float GetHitPtsLeft(unsigned short subObjID) const;  // retail: get_hit_pts_left
    DamageCause GetCause() const;  // retail: get_cause
    void SetCause(DamageCause cause);  // retail: set_cause
    // The inflictor id and owner player are unsigned int, as in Common.dll's exports.
    unsigned int GetInflictorID() const;  // retail: get_inflictor_id
    void SetInflictorID(unsigned int id);  // retail: set_inflictor_id
    unsigned int GetInflictorOwnerPlayer() const;  // retail: get_inflictor_owner_player
    void SetInflictorOwnerPlayer(unsigned int player);  // retail: set_inflictor_owner_player
    bool IsDestroyed() const;  // retail: is_destroyed
    void SetDestroyed(bool destroyed);  // retail: set_destroyed
    bool IsInflictorAPlayer() const;  // retail: is_inflictor_a_player

    static char const* DmgCauseToString(DamageCause cause);

    std::list<DamageEntry> Entries;
    int Count;
    bool Destroyed;
    DamageCause Cause;
    unsigned int InflictorID;
    unsigned int InflictorOwner;
};
