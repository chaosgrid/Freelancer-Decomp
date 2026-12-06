// The equipment effect wrapper base (CClientEquip) and the entry points the other effect files
// use to reach the per-type wrappers. See docs/re/equip_fx_factory.md.
//
// Retail: freelancer.exe, Client\Space\EquippedObj.cpp (factory) and FlashLight.cpp (light arm).

#pragma once

#include "Common/Equip.h" // INotify, CEquip
#include "Common/Explosion.h"  // Archetype::Explosion

class CClientGameobj;
struct ClientCollisionRecord; // Objects/GameObj.h

// Retail ClientEquip: the base of every equip-FX wrapper on EquippedObj +0xb8 (vtable
// PTR_FUN_005de13c). The slot order is retail's -- 0 notify (FUN_00531b20), 1 scalar deleting
// destructor (FUN_00531ab0, body FUN_00531af0), 2 Update (FUN_00532000) -- which is what the
// equipped object's update FUN_00534010 calls: slot 2 with Dt, and slot 1 with 1 when that
// returns false. Every derived wrapper's own table keeps the same three slots.
// Retail size 0x10.
struct CClientEquip : INotify
{
    CClientEquip();
    // FUN_00531af0: a non-null Equip is told to drop this notify, a non-null
    // SeparationExplosion is released (FUN_00536170).
    virtual ~CClientEquip();
    // FUN_00532000: `return Equip != nullptr`. Overridden by CliEngine (FUN_00528020),
    // CliLauncher / MineDropper / CounterMeasureDropper (FUN_0052cd40), CliGun (FUN_0052dbf0),
    // CliAttachedFX (FUN_00532490) and CliTradeLaneEquip (FUN_00516ea0).
    virtual bool Update(float dt);
    // FUN_00531b20: code 0xa -> CEquip::NotifyDisconnecting(this) (no test), Equip = 0.
    void Notify(Event code, void* param) override;

    CClientEquip(CClientEquip const&) = delete;
    CClientEquip& operator=(CClientEquip const&) = delete;

protected:
    CEquip* m_Equip;                              // +0x04
    CClientGameobj* m_Host;                       // +0x08
    Archetype::Explosion* m_SeparationExplosion;  // +0x0c

public:
    CEquip* GetEquip() const { return m_Equip; }
    CClientGameobj* GetHost() const { return m_Host; }

    // FUN_00531a30 -- the ClientEquip constructor body every type constructor runs first (called by
    // FUN_0052c830, inlined into most others): the fields, CEquip::ConnectClientEquip, the attached
    // equipment's separation explosion.
    void BaseFill(CEquip* equip, CClientGameobj* host);
};

// One node of the EquippedObj +0xb8 list (operator new(0xc), FUN_0042a7e0): a VC6 std::list
// node whose sentinel is at +0xb8 and whose size is at +0xbc.
struct EquipFXListNode
{
    EquipFXListNode* next;   // +0x00
    EquipFXListNode* prev;   // +0x04
    CClientEquip* wrapper;    // +0x08
};

// FUN_00532170 -- IFLAppearance from DALib::g_Engine, RemoveInstanceValue(Key) when the query
// succeeded, released either way; answers whether the removal succeeded. Callers: the cloak
// notify, the equipped object's LOD pick; the cloak destructor FUN_00531f30 inlines the same body.
bool RemoveAppearanceInstanceValue(int key);

// FUN_0052f9a0 (on the CliTractor wrapper) -- the ITEMTRACTORED handler's (FUN_0053c5d0) second
// step. Wrapper must be the tractor's (FUN_00533100 with the
// tractor's equipment id). An intact tractor whose arm holds LootId drops it
// (CETractor::RemoveTarget) unless the loot keeps more than Units units; outside the player's
// own host that happens only in multiplayer.
void CliTractorEquipFXDropLoot(CClientEquip* wrapper, unsigned lootID, int units);

// The shield wrapper's own slots +0x14 (LAB_0052e760) and +0x18 (FUN_0052e8c0), virtual calls on
// Wrapper. Wrapper must be a shield's (the equipped object's hit slots
// FUN_005340b0 / FUN_00534190 pick it with FUN_00533100 and require CEquip type 0x100).
// HitInfo is the hit point (+0) and the surface normal (+0xc).
// Collision: the hit effect by Other's mass * COLLISION_DAMAGE_FACTOR * closing speed; Unused
// is not read.
void CliShieldEquipFXCollisionHit(CClientEquip* wrapper, ClientCollisionRecord const* hitInfo,
                                  CClientGameobj* other, void const* unused);
// Munition: the hit effect by hull_damage * ShieldEquipConsts::HULL_DAMAGE_FACTOR +
// energy_damage, then the munition's splash effect.
void CliShieldEquipFXMunitionHit(CClientEquip* wrapper, ClientCollisionRecord const* hitInfo,
                                 CClientGameobj* munition);

// The CliTradeLaneEquip wrapper (FUN_00516c30, EquipType 0x800000) as the solar's lane switch
// FUN_00516910 uses it. Wrapper must be that type (FUN_00516910 picks it with
// CETradeLaneEquip::cast on Wrapper->Equip).
// +0x30 -- ships using the lane, stepped +/-1 by FUN_00516910.
int CliTradeLaneEquipFXShipCount(CClientEquip* wrapper);
// The ship count stepped -1 when ShipLeft, else +1.
void CliTradeLaneEquipFXStepShipCount(CClientEquip* wrapper, bool shipLeft);
// FUN_00516d10 -- the lane / shield one-shot effects on the ring's hardpoints.
void CliTradeLaneEquipFXAttachLaneEffects(CClientEquip* wrapper);

// The CliEquipLight flares have no entry point of their own: the lights run through the effect
// type bucket 0x2e (FUN_004fd040 sweep + FUN_004f7810 walk), as in retail.
