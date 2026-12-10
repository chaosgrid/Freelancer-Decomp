// Action_Explode: the IAction a game object's action list runs while its [Explosion] archetype
// plays out (effects on their delays, the innards debris, the death, the shatter into Debris
// game objects), plus the impulse and camera flash it applies when it starts.
//
// Retail: freelancer.exe, Client\space\explosion.cpp.

#pragma once

// ExplosionArchAddRef / ExplosionArchRelease, from the same original source file, live in
// GameObj.cpp.

#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/ActionDB.h"
#include "Common/Csys.h"

#include <vector>

class CClientGameobj;
struct CObject;
struct DebrisArch;
namespace Archetype { struct ExplosionDebrisType; }  // Explosion.h

class CAction_Explode : public IAction  // retail: Action_Explode
{
public:
    // A new action: the fields, the lifetime roll, the impulse on the player and on every
    // Debris and dynamic asteroid Gameobj, the damage flash on the player's HUD, then
    // Update(0). Called by the explode code of game objects, debris and equipped objects.
    static CAction_Explode* Create(Archetype::Explosion* arch, CClientGameobj* gameobj,
                                  Vector const* pos);

    // False once the explosion is over (the action list drops it).
    bool Update(float dt) override;
    // Nothing beyond IAction's destructor.
    ~CAction_Explode() override;

private:
    // The fields and the lifetime roll of Create().
    CAction_Explode(Archetype::Explosion* inArch, CClientGameobj* inGameobj, Vector const& inPos);

    // The two tick tests Update() uses (see the .cpp): the lifetime ran out
    // during this tick; a delay (>= 0: from the start; < 0 or NaN: the lifetime running out)
    // was reached during this tick.
    bool LifetimeEndedThisTick() const;
    bool DelayReachedThisTick(float delay) const;

    // Push the target's object away from m_Pos when its centre of mass is
    // inside the explosion radius.
    void ApplyImpulse(CClientGameobj* target);
    // Split the Gameobj's engine instance tree into pieces and fly each one off
    // as a Debris gameobj (PROCESS_SHATTER).
    void Shatter();
    // Collect the pieces of instance's subtree, at most maxPieces.
    void CollectChildPieces(long instance, int maxPieces, std::vector<CObject*>& pieces);
    // Throw innards_debris_num Debris gameobjs out of the Gameobj.
    void SpawnInnardsDebris();

    Archetype::Explosion* m_Arch;
    CClientGameobj* m_Gameobj;
    Vector m_Pos;
    // A random value between m_Arch->Lifetime and m_Arch->LifetimeMax.
    float m_Lifetime;
    float m_Elapsed;                // -1.0f until the first update
    float m_PrevElapsed;            // -1.0f until the second update
};

// A debris_type drawn by weight (rand()/32768 against the running sum of the counts), looked
// up in the [Debris] table; the default record (GetDefaultDebrisArch) when the draw falls past
// the end or the name is not in the table (FDUMP warning). Callers: Shatter() and
// SpawnInnardsDebris().
DebrisArch* PickExplosionDebrisArch(std::vector<Archetype::ExplosionDebrisType> const* types);
