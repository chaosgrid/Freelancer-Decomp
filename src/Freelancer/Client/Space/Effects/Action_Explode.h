// Action_Explode: the IAction a game object's action list runs while its [Explosion] archetype
// plays out (effects on their delays, the innards debris, the death, the shatter into Debris
// game objects), plus the impulse and camera flash it applies when it starts.
//
// Retail: freelancer.exe, Client\space\explosion.cpp (.text 0x005361e0-0x00537258).

#pragma once

//   Action_Explode : IAction   sizeof 0x28 (IAction::operator new(0x28) at 0x005361fc)
//   ??_7Action_Explode@@6B@ .rdata:005de584 = {LAB_005b7314 (IAction::get_id thunk),
//                                               FUN_00536460 update, FUN_00536430 dtor}
//
// ExplosionArchAddRef / ExplosionArchRelease (FUN_00536100 / FUN_00536170, the same file) live
// in GameObj.cpp.

#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/ActionDB.h"  // IAction
#include "Common/Csys.h"   // Vector

#include <vector>

class CClientGameobj;
struct CObject;
struct DebrisArch;
namespace Archetype { struct ExplosionDebrisType; }  // Explosion.h

class CAction_Explode : public IAction  // retail: Action_Explode
{
public:
    // FUN_005361e0: IAction::operator new(0x28), the fields, the lifetime roll, the
    // impulse on the player and on every Gameobj of ObjDB kinds 10 and 9, the damage flash on
    // the player's HUD, then update(0). Callers: GameObject slot 108 (0x0053a8c3), Debris
    // slot 108 (0x005305dd), EquippedObj FUN_00533d10 (0x00533dbb).
    static CAction_Explode* Create(Archetype::Explosion* arch, CClientGameobj* gameobj,
                                  Vector const* pos);

    // FUN_00536460. False once the explosion is over (the action list drops it).
    bool Update(float dt) override;
    // FUN_00536430: IAction's destructor, then IAction::operator delete when bit 0 is set.
    ~CAction_Explode() override;

private:
    // The constructor part of FUN_005361e0.
    CAction_Explode(Archetype::Explosion* inArch, CClientGameobj* inGameobj, Vector const& inPos);

    // The two tick tests FUN_00536460 spells out inline (see the .cpp): the lifetime ran out
    // during this tick; a delay (>= 0: from the start; < 0 or NaN: the lifetime running out)
    // was reached during this tick.
    bool LifetimeEndedThisTick() const;
    bool DelayReachedThisTick(float delay) const;

    // FUN_005366a0: push Target's CSimple away from Pos when its centre of mass is
    // inside the explosion radius.
    void ApplyImpulse(CClientGameobj* target);
    // FUN_00536800: split the Gameobj's engine instance tree into pieces and fly each one off
    // as a Debris gameobj (process = shatter).
    void Shatter();
    // FUN_00536c20: collect the pieces of Instance's subtree, at most MaxPieces.
    void CollectChildPieces(long instance, int maxPieces, std::vector<CObject*>& pieces);
    // FUN_00536fb0: throw innards_debris_num Debris gameobjs out of the Gameobj.
    void SpawnInnardsDebris();

    Archetype::Explosion* m_Arch;   // +0x08
    CClientGameobj* m_Gameobj;      // +0x0c
    Vector m_Pos;                   // +0x10
    float m_Lifetime;               // +0x1c  lerp(Arch->Lifetime, Arch->LifetimeMax, rand)
    float m_Elapsed;                // +0x20  -1.0f until the first update
    float m_PrevElapsed;            // +0x24  -1.0f until the second update
};

// FUN_00536b50 -- a debris_type drawn by weight (rand()/32768 against the running sum
// of the counts), looked up in the [Debris] table; the default record (FUN_00530a10) when the
// draw falls past the end or the name is not in the table (FDUMP warning). Callers: the
// shatter (0x0053688f) and the innards (0x005370bc).
DebrisArch* PickExplosionDebrisArch(std::vector<Archetype::ExplosionDebrisType> const* types);
