// The argument records of the GameObject / EqObj extension slots of Server.dll. Retail passes
// each of them by pointer; the layouts are read off the base bodies that consume them and the
// call sites that build them (cited per field). Content's mission and space code builds
// some of them too.
//
// Retail: Server.dll.

#pragma once

#include <cstddef>
#include <list>
#include <vector>

#include "Common/Equip.h"
#include "Common/Explosion.h"
#include "Common/Archetype.h"
// Common.dll's instantiation of std::vector<unsigned short> (extern template): without it a
// user of these records outside Server would instantiate its own copy.
#include "Common/Fuse.h"

class CSrvGameObject;

// +0x194 SetInvincible's command, 0x0c bytes -- the node value of the
// GameObject+0x2c list (node 0x14 = 8 + 0x0c). .text:06cef0f0 reads +0 (the key,
// compared per node at .text:06cef118), +4/+5 (bytes, copied into +0x38/+0x39)
// and +8 (float, into +0x3c, reduced with a minimum at .text:06cef14e).
// Ship FUN_06d01110 (.text:06d01143) passes {Type 1, protect 1, fromPlayers 1,
// MaxHpLoss 0.0f} (.text:06d0112c / 06d01130 / 06d01134 / 06d0113b).
struct Invincibility
{
    unsigned int Type;          // +0x00  list key, InvincibilityReason
    unsigned char Protect;     // +0x04  blocks non-player damage   -> GameObject+0x38
    unsigned char FromPlayers; // +0x05  blocks player damage too    -> GameObject+0x39
    float MaxHPLoss;            // +0x08  fraction of max hp that may still be lost -> +0x3c
};

// +0x17c DamageSubObj's record. Built by StarSystem FUN_06d0d730
// (.text:06d0d7ad..06d0d7ca): +0 = the inflictor's id, +4 = the damaged
// sub-object, +8 = the damage.
// Read by .text:06ceeb04 (+4) / .text:06ceeb23 (+8) and EqObj .text:06ce926c /
// .text:06ce92bc.
struct SubObjDamage
{
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    unsigned int InflictorID;   // +0x00
    unsigned short SubObjID;    // +0x04
    float Damage;               // +0x08
    // The original has a byte here (+0x0c) that the builder sets to the low byte of its
    // record pointer; nothing reads it.
};

// +0x180 MunitionHit's record. .text:06ceeb44 reads the sub-object at +8 and
// .text:06ceeb5f/06ceeb66 the munition archetype at +4 (its +0x80 hullDamage).
struct MunitionImpact
{
    unsigned int ShooterID;                  // +0x00
    Archetype::CMunitionArchetype const* Munition;     // +0x04
    unsigned short SubObjID;                 // +0x08
    Vector HitPos;                           // +0x0c
};

// +0x184 ExplosionHit's record (and +0x1fc..+0x208). .text:06ceeb80 reads the
// position at +0xc and the Explosion archetype at +0x18 (Radius +4, hullDamage
// +0xc); EqObj's bodies read the inflictor at +4 and the cause at +8.
struct ExplosionDamageEvent
{
    unsigned int ExplodingObjID;             // +0x00
    unsigned int InflictorID;                // +0x04
    DamageCause Cause;                       // +0x08
    Vector Position;                         // +0x0c
    Archetype::Explosion const* ExplosionArch;   // +0x18
    // +0x1c -- a collision-group name the blast skips. StarSystem's explosion
    // (FUN_06d0b260) reads it per candidate: .text:06d0b36a `MOV ECX,[ESP+0x188]`
    // (the record) / .text:06d0b371 `MOV ECX,[ECX+0x1c]`, and when both it and
    // PhySys::GetCollisionGroup(candidate) are non-null and DACOM stricmp says
    // equal (.text:06d0b381), the candidate is not collected. The MedMine blast
    // stores 0 here (.text:06d04eaa `MOV [ESP+0x40],EDI`, record base S+0x24).
    char const* SkipCollisionGroup;          // +0x1c
};

// +0x1a4 OnCollision's record, 0x30 bytes, built twice per PhySys collision by
// the system collision pass (.text:06ce35a2..06ce3610 for side A,
// .text:06ce3616..06ce36cc for side B): each side gets its own sub-object, the
// other side's wrapper and sub-object, the shared contact point, and the two
// vectors at +0x18/+0x24 NEGATED for side B (FCHS at .text:06ce3618..06ce367b).
struct CollisionEvent
{
    unsigned short SubObjID;                 // +0x00
    CSrvGameObject* Other;                       // +0x04
    unsigned short OtherSubObjID;            // +0x08
    Vector Point;                            // +0x0c  same for both sides
    Vector SurfaceNormal;                    // +0x18  negated for side B
    Vector RelativeVelocity;                 // +0x24  negated for side B
};

// One loot object to create, 0x6c bytes -- the element of the std::vector that
// EqObj::BuildLoot (+0x244, .text:06cebe80) / BuildEquipLoot (+0x248,
// .text:06cec260) fill and StarSystem FUN_06d08a40 consumes (the callers divide
// the byte span by 0x6c: `MOV EAX,0x4bda12f7 / IMUL / SAR EDX,5`).
// Field sources: .text:06cec284..06cec4b7 and .text:06cebeb0..06cec219.
struct FLootRecord
{
    unsigned int ID;                                 // +0x00  CFLIDMaker id & 0x3fffffff
    Archetype::CEquipmentArchetype const* Arch;                // +0x04  the loot object's archetype
    float HitPts;                                    // +0x08
    Archetype::CEquipmentArchetype const* ContentsArch;        // +0x0c  what it carries (itself unless a cargo pod)
    float ContentsHitPts;                            // +0x10
    int Count;                                       // +0x14
    unsigned int MarkForPlayer;                      // +0x18  optional player id to mark loot for (0 = none; 0x06cf85c0 / MarkForPlayer)
    unsigned int NameID;                         // +0x1c  -> CLoot::CreateParms +0x60 (CLoot+0xe8 IDS override; CreateLoot); LootInfo +0x08, else 0
    Vector Velocity;                                 // +0x20
    Vector Position;                                 // +0x2c
    Matrix Orientation;                              // +0x38  (9 dwords, copied with REP MOVSD ECX=9)
    Vector AngularVelocity;                          // +0x5c
    unsigned char CanAITractor;                        // +0x68  BuildLoot stores 1 (.text:06cebecf)
    unsigned char Mission;                          // +0x69  EquipDesc+0x18 / CEquip vt+0x14
};

// OBJECT_DESTROYED (0x39) (FUN_06d43650, the port's Server_ControllerDispatch
// broadcast): "this object was destroyed". Built on the stack by EqObj::destroy
// (.text:06ce8291-06ce8339), Loot::destroy (.text:06cf2684-06cf26fc) and
// Server_DestroyInTransit (only the object id set); the dispatcher only forwards the pointer.
// SpaceSupport may rewrite the dropped equipment; EqObj::destroy drops the list it is left with.
struct ObjectDestroyedMessage
{
    unsigned int ObjID;                      // +0x00  get_id()
    unsigned int KillerID;                   // +0x04  destroy()'s second argument
    unsigned int SystemID;                   // +0x08  FUN_06d06cd0(m_OwnerSystem); 0 in transit
    unsigned int OwnerPlayer;                // +0x0c  EqObj: CSimple+0xb4; Loot: 0
    int Kind;                                // +0x10  destroy()'s first argument
    Vector Position;                         // +0x14  get_position()
    // +0x20 (VC6 vector: allocator byte, first/last/end). EqObj fills it through
    // CollectDroppableEquip (+0x1f4) when Kind == 1; Loot leaves it empty.
    std::vector<EquipDesc> DroppedEquip;
};

// OBJECT_DAMAGED (0x0d) (FUN_06d43650): "a sub-object's hit points were
// applied". Built on the stack by EqObj's four apply_*_entry slots
// (root .text:06ceb576..06ceb603, equip .text:06ceb895..06ceb940, power
// .text:06cebd66..06cebdf3, group .text:06cebae5..06cebb9b): nine dwords
// zeroed, then filled per field below. Solar::MunitionHit and ExplosionHitHull send it for an
// indestructible solar's root with no damage and relative health 1.
// Retail size 0x24.
struct ObjectDamagedMessage
{
    unsigned int ObjID;                      // +0x00  get_id()
    unsigned int SystemID;                   // +0x04  FUN_06d06cd0(m_OwnerSystem)
    unsigned int InflictorID;                // +0x08  DamageList+0x14
    EquipType DamagedEquipType;                    // +0x0c  CEquip+0x14 (equip), EQUIP_TYPE_POWER (power), EQUIP_TYPE_NONE otherwise
    Archetype::CollisionGroup::GroupType CollisionGroupType;
                                             // +0x10  CArchGroup::GetCollisionGroupType (group), GROUP_TYPE_NONE otherwise
    DamageCause Cause;                       // +0x14  DamageList+0x10
    float Damage;                            // +0x18  hit points before - Entry.HitPts
    float RelativeDamage;                    // +0x1c  Damage / max hit points
    float RelativeHealth;                    // +0x20  Entry.HitPts / max hit points
};

// EQUIP_DROP_LOOT (0x13) (FUN_06d43650): "this equipment is about to be
// dropped as loot". Built by EqObj::DestroyEquip (.text:06cea0b2..06cea109)
// and EqObj::DestroyCargo (.text:06ce9d55..06ce9da2) for fate 4 only: the four
// dwords, then CEquip vt+0x28 GetEquipDesc into Desc. After the dispatch retail
// copies Desc back out (REP MOVSD, 8 dwords) and loots THAT copy, so a handler
// may rewrite it.
// Retail size 0x30.
struct EquipDropLootMessage
{
    unsigned int SystemID;                   // +0x00
    unsigned int InflictorID;                // +0x04
    unsigned int ObjID;                      // +0x08
    DamageCause Cause;                       // +0x0c
    EquipDesc Desc;                          // +0x10
};

// DEATH_FUSE_LIT (0x38) (FUN_06d43650), raised the first time a death fuse is
// lit: by EqObj::LightFuse (.text:06cec62c..06cec66a) and EqObj::destroy
// (.text:06ce80e4..06ce812a). The handler may write a lifetime into +0x0c; the
// caller reads it back after the dispatch.
// Retail size 0x10.
struct DeathFuseLitMessage
{
    unsigned int SystemID;                   // +0x00
    unsigned int ObjID;                      // +0x04
    unsigned int ObjType;                    // +0x08  IObjInspect slot 34 get_type
    float Lifetime;                          // +0x0c  zeroed before the dispatch
};

// LOOT_ACQUIRED (0x18), built on the stack by StarSystem's TractorLoot after
// AddCargo (StarSystemEvents.cpp). The word at +0x0a is never written. Content's mission script
// copies subObjID into its loot record.
// Retail size 0x14.
struct LootAcquiredMessage
{
    unsigned int LootID;          // +0x00
    unsigned int ShipID;          // +0x04
    unsigned short SubObjID;      // +0x08  AddCargo's result
    unsigned short Field_0x0a;    // +0x0a
    unsigned int GoodID;          // +0x0c
    unsigned int Count;           // +0x10  Take
};
