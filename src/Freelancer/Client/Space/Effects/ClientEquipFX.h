// The equipment effect wrapper base (CClientEquip) and the entry points the other effect files
// use to reach the per-type wrappers. See docs/re/equip_fx_factory.md.
//
// Retail: freelancer.exe, Client\Space\EquippedObj.cpp (factory) and FlashLight.cpp (light arm).

#pragma once

#include "Common/Equip.h"
#include "Common/Explosion.h"

class CClientGameobj;
struct ClientCollisionRecord; // Objects/GameObj.h

// The base of every equip-FX wrapper in the equipped object's EquipFX list. The equipped
// object's update calls Update with dt and deletes the wrapper when that returns false.
struct CClientEquip : INotify
{
    CClientEquip();
    // A non-null m_Equip is told to drop this notify, a non-null m_SeparationExplosion is
    // released (ExplosionArchRelease).
    virtual ~CClientEquip();
    // `return m_Equip != nullptr`. Overridden by the engine, launcher (also mine and
    // countermeasure dropper), gun, attached-FX and trade lane wrappers.
    virtual bool Update(float dt);
    // EQUIP_DESTROYING -> CEquip::NotifyDisconnecting(this) (no test), m_Equip = 0.
    void Notify(Event code, void* param) override;

    CClientEquip(CClientEquip const&) = delete;
    CClientEquip& operator=(CClientEquip const&) = delete;

protected:
    CEquip* m_Equip;
    CClientGameobj* m_Host;
    Archetype::Explosion* m_SeparationExplosion;

public:
    CEquip* GetEquip() const { return m_Equip; }
    CClientGameobj* GetHost() const { return m_Host; }

    // The CClientEquip constructor body every type constructor runs first: the fields, CEquip::ConnectClientEquip, the attached
    // equipment's separation explosion.
    void BaseFill(CEquip* equip, CClientGameobj* host);
};

// One node of the equipped object's EquipFX list: a std::list node in the original, whose
// sentinel is EquipFX.Head and whose size is EquipFX.Count.
struct EquipFXListNode
{
    EquipFXListNode* Next;
    EquipFXListNode* Prev;
    CClientEquip* Wrapper;
};

// IFLAppearance from DALib::g_Engine, RemoveInstanceValue(key) when the query succeeded,
// released either way; answers whether the removal succeeded. Callers: the cloak notify, the
// equipped object's LOD pick; the cloak destructor does the same.
bool RemoveAppearanceInstanceValue(int key);

// The ITEMTRACTORED handler's second step. wrapper must be the tractor's (looked up by the
// tractor's equipment id). An intact tractor whose arm holds lootID drops it
// (CETractor::RemoveTarget) unless the loot keeps more than units units; outside the player's
// own host that happens only in multiplayer.
void CliTractorEquipFXDropLoot(CClientEquip* wrapper, unsigned lootID, int units);

// The shield wrapper's OnCollisionHit and OnMunitionHit, virtual calls on wrapper. wrapper
// must be a shield's (the equipped object's hit handlers look it up and require a shield
// equipment). hitInfo gives the hit point and the surface normal.
// Collision: the hit effect by other's mass * COLLISION_DAMAGE_FACTOR * closing speed; unused
// is not read.
void CliShieldEquipFXCollisionHit(CClientEquip* wrapper, ClientCollisionRecord const* hitInfo,
                                  CClientGameobj* other, void const* unused);
// Munition: the hit effect by hull_damage * ShieldEquipConsts::HULL_DAMAGE_FACTOR +
// energy_damage, then the munition's splash effect.
void CliShieldEquipFXMunitionHit(CClientEquip* wrapper, ClientCollisionRecord const* hitInfo,
                                 CClientGameobj* munition);

// The trade lane ring wrapper as the solar's lane switch uses it. wrapper must be that type
// (the lane switch picks it with CETradeLaneEquip::cast on wrapper->m_Equip).
// The ships using the lane, stepped +/-1 by the lane switch.
int CliTradeLaneEquipFXShipCount(CClientEquip* wrapper);
// The ship count stepped -1 when shipLeft, else +1.
void CliTradeLaneEquipFXStepShipCount(CClientEquip* wrapper, bool shipLeft);
// The lane / shield one-shot effects on the ring's hardpoints.
void CliTradeLaneEquipFXAttachLaneEffects(CClientEquip* wrapper);

// The CCliEquipLight flares have no entry point of their own: the lights run through the
// EFT_FLASHLIGHT effect type bucket (the owner's effect list sweep, then the bucket walk), as
// in the original.
