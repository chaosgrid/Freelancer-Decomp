// DamageCause, DamageEntry and DamageList, the damage a hit or an explosion applies.
//
// Retail: Common.dll, classes DamageEntry and DamageList.

#pragma once

#include "Common/Exports.h"

// ============================================================================
// DamageEntry — single damage record
// ============================================================================

// Retail has no names for these values: DamageList::DmgCauseToString (.text:062bbce0)
// returns the string "???" (.rdata:0639ed24); DamageList::set_cause (.text:06332f50) is
// ICF-folded with EquipDesc::set_status and others, and its six Common.dll call sites all
// belong to those; get_cause (.text:06263a70) is a folded one-liner. Server.dll writes 0x19
// into +0x10 of a stack DamageList at .text:06cf61d2 / 06d07f8a.
// DamageCause values, from Server.dll, Common.dll, FLSDK and FLHook:
//   0    = Unknown (default)
//   1    = Collision (StarSystem::CollisionDamage 0x06d0d730 & non-bullet/non-guided fallback)
//   2    = Gun (m_ObjectType 0x2000000 BULLET munition hit, 0x06d0d604)
//   3    = GUIDED_HIT (m_ObjectType 0x1000000 GUIDED direct hit, 0x06d0d61d)
//   4    = Explosion (countermeasure / fuse / loot blast)
//   5    = MISSILE_TORPEDO (guided splash blast, m_CruiseDisruptor == 0)
//   6    = CRUISE_DISRUPTER (guided splash blast, m_CruiseDisruptor != 0; drops cruise)
//   7    = Mine (mine explosion blast)
//   8    = ZONE_DAMAGE (Ship::TickZoneDamage 0x06d01250; FLHook: Suicide)
//   0x11 = RepairDroid (SrvRepairDroid::update's repair list)
//   0x12 = RepairKit (EqObj::UseRepairKits)
//   0x13 = ShieldBattery (EqObj::UseShieldBatteries; a cause-0x13 list boosts the shield)
//   0x14 = LOOT_DECAY (loot expiration / equipment removal notify, 0x062abb06)
//   0x15 = Fuse (fuse damage / disruptor)
//   0x16 = CARGO_POD_JETTISON (cargo pod jettison destruction)
//   0x17 = DrainShields (pub::SpaceObj::DrainShields, 0x06cf89d6)
//   0x18 = Pending (GameObject::m_PendingDamage default / Admin, 0x06cee452)
//   0x19 = INITIAL_SYNC (StarSystem::AddPlayer / initial damage-state sync, 0x06cf61d2, 0x06d07f8a)
//   0x1a = WEAPON_RECOVERY (EqObj::update restores a weapons-offline hull and the disabled launchers after 60 s)
// The causes below 0x10 are the combat ones: they are what a lit death fuse and
// GameObject::IsDamageBlocked test (`< 0x10` / `>= 0x10`).
//   0xC0 = DUMMY_DISRUPTER (FLSDK sentinel)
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

// Retail is 0xC bytes: {ushort SubObjId; float HitPts; SubObjFate Fate;} -- confirmed via
// DamageEntry::DamageEntry (Common.dll.c 0x20f00: zeroes a ushort at +0, sets a float at +4
// to -1.0f, zeroes a dword at +8) and DamageEntry::operator= (Common.dll.c 0x20f20: copies
// exactly 3 dwords). operator== (0x5bb20) compares all 3 fields; operator</> (0x5bb90/0x5bbb0)
// compare only SubObjId. A previous port revision fabricated extra InflictorId/Time/Cause/
// m_InflictorOwner fields (0x18 sizeof) that don't exist on this type in retail -- those fields
// actually belong to DamageList itself (see below), not to each per-subobject entry.
struct COMMON_API DamageEntry
{
    enum class SubObjFate : int
    {
        NONE = 0,
        DESTROYED = 1,
        SEPARATED = 2,
        HEALTH_PROXY = 3,
        LOOT = 4,
    };

    DamageEntry();
    // Retail exports operator= (0x06280f20) but no copy ctor; the implicit trivial copy
    // ctor is not exported. The user-declared operator= also keeps move members away.
    DamageEntry& operator=(DamageEntry const&) = default;

    bool operator==(DamageEntry const& other) const;
    bool operator!=(DamageEntry const& other) const;
    bool operator<(DamageEntry const& other) const;
    bool operator>(DamageEntry const& other) const;

    static char const* FateToString(SubObjFate fate);

    unsigned short m_SubObjID;   // +0x00
    float m_HitPts;              // +0x04  default -1.0f
    SubObjFate m_Fate;           // +0x08  default None
};

static_assert(sizeof(DamageEntry) == 0xC, "DamageEntry sizeof 0xC (retail, see comment above)");

// Retail Common.dll exports every member of this STL instantiation (VC6 std::list, 55
// members, imported by name by FreeLancer.exe, Server.dll and rpclocal.dll). The port
// exports the modern MSVC instantiation instead: the definition is in DamageList.cpp; other modules
// import it through this declaration. It must precede the first use that would implicitly
// instantiate the class, which is why it sits directly after the element type.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::list<DamageEntry>;
#endif

// ============================================================================
// DamageList — list of damage entries for an object
// ============================================================================

// Retail is a real (unbounded) std::list<DamageEntry>, not a fixed 8-slot array: ctor
// (Common.dll.c 0x20f70) allocates a VC6 std::list sentinel/proxy node pair at +0x00/+0x04,
// zeroes an int Count at +0x08, a bool bDestroyed at +0x0c, and three more dwords at
// +0x10/+0x14/+0x18 identified via their accessors' ICF-shared bodies: get_cause reads
// +0x10 (DamageList@@get_cause ICF'd with IObjInspectImpl::cobject-family @ Common.dll.c
// 0x3a70), get_inflictor_id reads +0x14 (ICF'd with CEquip::GetType-family @ 0x3bb0),
// get_inflictor_owner_player / is_inflictor_a_player read +0x18 (ICF'd with
// CArchGroup::GetFate-family @ 0x40160). Total retail sizeof is 0x1C, matching the ctor's
// last write at +0x18. add_damage_entry (0x5bc00) dedups by SubObjId instead of appending
// unconditionally: an existing entry gets HitPts replaced by min(old, new) and Fate replaced
// by max(old, new) (i.e. keep the more severe fate); only a genuinely new SubObjId gets a new
// list node, with no 8-entry cap. It also auto-sets bDestroyed when SubObjId==1 (the
// root/hull entry) reaches HitPts<=0. get_hit_pts_left (0x5bbd0) returns the first (only)
// matching entry's HitPts, or -1.0f (not 0) if the SubObjId isn't present. Per this
// codebase's "no retail ABI" convention (see Net.h CDPMsgList, EngineCharacter.h) the list is
// ported as std::list<DamageEntry> rather than reproducing the VC6 node layout.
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
    // Retail: ?get_inflictor_id@DamageList@@QBEIXZ, ?set_inflictor_id@DamageList@@QAEXI@Z and
    // the owner-player pair alike -- unsigned int (I), not unsigned long.
    unsigned int GetInflictorID() const;  // retail: get_inflictor_id
    void SetInflictorID(unsigned int id);  // retail: set_inflictor_id
    unsigned int GetInflictorOwnerPlayer() const;  // retail: get_inflictor_owner_player
    void SetInflictorOwnerPlayer(unsigned int player);  // retail: set_inflictor_owner_player
    bool IsDestroyed() const;  // retail: is_destroyed
    void SetDestroyed(bool destroyed);  // retail: set_destroyed
    bool IsInflictorAPlayer() const;  // retail: is_inflictor_a_player

    static char const* DmgCauseToString(DamageCause cause);

    std::list<DamageEntry> m_Entries;   // +0x00/+0x04  retail VC6 std::list head+proxy
    int m_Count;                        // +0x08
    bool m_Destroyed;                  // +0x0c
    DamageCause m_Cause;                 // +0x10
    unsigned int m_InflictorID;          // +0x14
    unsigned int m_InflictorOwner;       // +0x18
};
