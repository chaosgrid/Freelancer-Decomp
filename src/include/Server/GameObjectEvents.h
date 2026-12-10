// The argument records of the CSrvGameObject / CSrvEqObj virtual methods of Server.dll, each
// passed by pointer, and the payload records of the object events Server.dll sends to the
// controllers. Content's mission and space code builds some of them too.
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

// SetInvincible's command, the element of CSrvGameObject::m_Invincibilities. SetInvincible
// keys the list by Type and reduces the commands into m_Invincible, m_InvincibleFlag and
// m_MaxHPLoss (the smallest MaxHPLoss). CSrvShip::ApplyLaunchInvincibility passes
// {Type 1, Protect 1, FromPlayers 1, MaxHPLoss 0.0f}.
struct Invincibility
{
    unsigned int Type;          // list key, InvincibilityReason
    unsigned char Protect;     // blocks non-player damage   -> m_Invincible
    unsigned char FromPlayers; // blocks player damage too    -> m_InvincibleFlag
    float MaxHPLoss;            // fraction of max hp that may still be lost -> m_MaxHPLoss
};

// DamageSubObj's record, built by CStarSystem: the inflictor's id, the damaged
// sub-object and the damage.
struct SubObjDamage
{
    unsigned int InflictorID;
    unsigned short SubObjID;
    float Damage;
    // The original has a byte here that the builder sets to the low byte of its
    // record pointer; nothing reads it.
};

// MunitionHit's record. The base body reads the sub-object and the munition
// archetype's hull damage.
struct MunitionImpact
{
    unsigned int ShooterID;
    Archetype::CMunitionArchetype const* Munition;
    unsigned short SubObjID;
    Vector HitPos;
};

// ExplosionHit's record, also passed to CSrvEqObj's four explosion passes. The base
// body reads the position and the Explosion archetype (its radius and hull damage);
// CSrvEqObj's bodies read the inflictor and the cause.
struct ExplosionDamageEvent
{
    unsigned int ExplodingObjID;
    unsigned int InflictorID;
    DamageCause Cause;
    Vector Position;
    Archetype::Explosion const* ExplosionArch;
    // A collision-group name the blast skips. CStarSystem's explosion reads it per
    // candidate, and when both it and PhySys::GetCollisionGroup(candidate) are
    // non-null and DACOM stricmp says equal, the candidate is not collected. The
    // CSrvMedMine blast stores 0 here.
    char const* SkipCollisionGroup;
};

// OnCollision's record, built twice per PhySys collision by the system collision
// pass: each side gets its own sub-object, the other side's wrapper and
// sub-object, the shared contact point, and SurfaceNormal and RelativeVelocity
// negated for side B.
struct CollisionEvent
{
    unsigned short SubObjID;
    CSrvGameObject* Other;
    unsigned short OtherSubObjID;
    Vector Point;                            // same for both sides
    Vector SurfaceNormal;                    // negated for side B
    Vector RelativeVelocity;                 // negated for side B
};

// One loot object to create: the element of the std::vector that
// CSrvEqObj::BuildLoot / BuildEquipLoot fill and CStarSystem::CreateLoot consumes.
struct FLootRecord
{
    unsigned int ID;                                 // CFLIDMaker id & FLIDMaker::ID_VALUE_MASK
    Archetype::CEquipmentArchetype const* Arch;                // the loot object's archetype
    float HitPts;
    Archetype::CEquipmentArchetype const* ContentsArch;        // what it carries (itself unless a cargo pod)
    float ContentsHitPts;
    int Count;
    unsigned int MarkForPlayer;                      // optional player id to mark loot for (0 = none)
    // The loot's name IDS override, which CreateLoot passes to the loot's create
    // parameters; from the LootInfo, else 0.
    unsigned int NameID;
    Vector Velocity;
    Vector Position;
    Matrix Orientation;
    Vector AngularVelocity;
    unsigned char CanAITractor;                        // BuildLoot stores 1
    unsigned char Mission;                          // EquipDesc::Mission / the CEquip's mission flag
};

// OBJECT_DESTROYED (0x39), sent through Server_ControllerDispatch: "this object
// was destroyed". Built on the stack by CSrvEqObj::Destroy, CSrvLoot::Destroy and
// Server_DestroyInTransit (only the object id set); the dispatcher only forwards the pointer.
// SpaceSupport may rewrite the dropped equipment; CSrvEqObj::Destroy drops the list it is left with.
struct ObjectDestroyedMessage
{
    unsigned int ObjID;                      // GetID()
    unsigned int KillerID;                   // Destroy's objID argument
    unsigned int SystemID;                   // the id of m_OwnerSystem; 0 in transit
    unsigned int OwnerPlayer;                // CSrvEqObj: CSimple::m_OwnerPlayer; CSrvLoot: 0
    int Kind;                                // Destroy's kind argument
    Vector Position;                         // GetPosition()
    // CSrvEqObj fills it through CollectDroppableEquip when Kind == DESTROY_FUSE;
    // CSrvLoot leaves it empty.
    std::vector<EquipDesc> DroppedEquip;
};

// OBJECT_DAMAGED (0x0d): "a sub-object's hit points were applied". Built on the
// stack by CSrvEqObj's ApplyRootEntry, ApplyEquipEntry, ApplyPowerEntry and
// ApplyGroupEntry: zeroed, then filled per member below. CSrvSolar::MunitionHit and
// ExplosionHitHull send it for an indestructible solar's root with no damage and
// relative health 1.
struct ObjectDamagedMessage
{
    unsigned int ObjID;                      // GetID()
    unsigned int SystemID;                   // the id of m_OwnerSystem
    unsigned int InflictorID;                // the DamageList's inflictor
    EquipType DamagedEquipType;                    // the CEquip's type (equip), EQUIP_TYPE_POWER (power), EQUIP_TYPE_NONE otherwise
    // ArchGroup::GetCollisionGroupType (group), GROUP_TYPE_NONE otherwise.
    Archetype::CollisionGroup::GroupType CollisionGroupType;
    DamageCause Cause;                       // the DamageList's cause
    float Damage;                            // hit points before - Entry.HitPts
    float RelativeDamage;                    // Damage / max hit points
    float RelativeHealth;                    // Entry.HitPts / max hit points
};

// EQUIP_DROP_LOOT (0x13): "this equipment is about to be dropped as loot". Built
// by CSrvEqObj::DestroyEquip and DestroyCargo for SubObjFate::LOOT only: the four
// ids, then the CEquip's GetEquipDesc into Desc. After the dispatch the original
// copies Desc back out and loots that copy, so a handler may rewrite it.
struct EquipDropLootMessage
{
    unsigned int SystemID;
    unsigned int InflictorID;
    unsigned int ObjID;
    DamageCause Cause;
    EquipDesc Desc;
};

// DEATH_FUSE_LIT (0x38), raised the first time a death fuse is lit: by
// CSrvEqObj::LightFuse and CSrvEqObj::Destroy. The handler may write Lifetime;
// the caller reads it back after the dispatch.
struct DeathFuseLitMessage
{
    unsigned int SystemID;
    unsigned int ObjID;
    unsigned int ObjType;                    // the object's GetType()
    float Lifetime;                          // zeroed before the dispatch
};

// LOOT_ACQUIRED (0x18), built on the stack by CStarSystem's TractorLoot after
// AddCargo (StarSystemEvents.cpp). Field_0x0a is never written. Content's mission script
// copies SubObjID into its loot record.
struct LootAcquiredMessage
{
    unsigned int LootID;
    unsigned int ShipID;
    unsigned short SubObjID;      // AddCargo's result
    unsigned short Field_0x0a;
    unsigned int GoodID;
    unsigned int Count;           // the amount taken
};
