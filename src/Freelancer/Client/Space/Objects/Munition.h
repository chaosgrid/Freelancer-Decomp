// Declarations of the projectile game objects (projectile, munition, beam, mine,
// countermeasure, guided) and the loot game object.
//
// Retail: freelancer.exe, Client\Space\Munition.cpp and Loot.cpp.

#pragma once

#include "GameObj.h"
#include "Space/Effects/EffectBase.h"

// ===========================================================================
// The projectile branch: CClientProjectileGameobj : CClientSimpleGameobj,
// CClientMunitionGameobj : CClientProjectileGameobj, CClientBeamGameobj : CClientMunitionGameobj.
// The mine and the countermeasure derive from the projectile, the guided missile from the
// munition. The three add no data and share the projectile's destructor body. Their IObjAffect
// is the simple game object's unchanged, except the guided missile's SetTarget.
// ===========================================================================

// A game object whose object is a projectile; it runs the const_effect of the projectile's
// archetype.
class CClientProjectileGameobj : public CClientSimpleGameobj
{
public:
    // CClientSimpleGameobj's constructor, m_ConstEffectDelay = -1.0f, the companion zeroed.
    explicit CClientProjectileGameobj(ClientGameobjKind kind);
    ~CClientProjectileGameobj() override;

    void Create(Archetype::CRootArchetype* arch) override = 0;
    // CClientGameobj::PostCreateInit, then the munition companion's const_effect -- started now
    // when its delay is 0, else the delay is armed.
    void PostCreateInit() override;
    // Unless done, CClientGameobj's update, then the armed delay counts down and, on reaching
    // 0, starts the const_effect.
    void Update(float dt) override;
    // Empty.
    void OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                 void const* d) override;
    // Drop the companion's node from the effect list, then CClientGameobj::Explode.
    void Explode(Vector const* pos) override;
    // *out = identity rotation, zero translation.
    virtual void GetConstEffectTransform(Transform* out);

protected:
    // The mine's, countermeasure's and guided missile's UpdateNebula: the nebula lookup, once
    // m_NebulaUpdateTimer is exactly zero.
    void ProjectileLazyNebula();

public:
    EffectCompanion const& GetOneShotCompanion() const { return m_OneShotCompanion; }

private:
    // The const_effect start shared by PostCreateInit and Update: the effect under the
    // companion's const_effect id, into m_OneShotCompanion. The id is tested for emptiness
    // first, as both callers do right before the call.
    void StartConstEffect(IDString const* effect, long engineIndex, Transform const& xform);

    float m_ConstEffectDelay;     // -1.0f = not armed
    EffectCompanion m_OneShotCompanion;  // {EffectArch, ISoundSource*, particle, light}
};

// A projectile that reports its hits to the server.
class CClientMunitionGameobj : public CClientProjectileGameobj
{
public:
    // CClientProjectileGameobj's constructor with the kind.
    explicit CClientMunitionGameobj(ClientGameobjKind kind);
    // The projectile's destructor body; nothing of its own.
    ~CClientMunitionGameobj() override;

    // other->OnMunitionHit(a, d, this), then this->ReportCollisionToServer(a, b, other, d).
    void OnCollision(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d) override;
};

struct CBeamEffect; // BeamEffect.h

// A beam shot (a gun's bolt) with its beam effect.
class CClientBeamGameobj : public CClientMunitionGameobj
{
public:
    // CClientMunitionGameobj's constructor with ClientGameobjKind::BEAM, the companion and
    // m_BeamAlloc zeroed.
    CClientBeamGameobj();
    ~CClientBeamGameobj() override;

    // CreateOfClass(CLASS_BEAM, arch), then the CBeam's Open(arch) with no null test.
    void Create(Archetype::CRootArchetype* arch) override;
    // Returns false.
    bool Find(unsigned const& id) override;
    // The projectile's update, the object's Update(dt, UPDATE_DEFAULT), then
    // MarkForRemoval(true) once the object's lifetime goes below 0 (unless IsExploding).
    void Update(float dt) override;
    // Unless IsExploding -- the pair (other->OnMunitionHit, this->ReportCollisionToServer), the
    // CBeam's velocity zeroed, the beam effect flagged hit (SetHitFlags(true, other == player))
    // and released, the companion's node dropped, then CClientProjectileGameobj::Explode at a.
    void OnCollision(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d) override;
    // Empty.
    void OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition) override;
    // The munition-collision report to the server, IServer::SPMunitionCollision -- in
    // multiplayer only for the player's own shots.
    void ReportCollisionToServer(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d) override;
    unsigned GetTypeBits() const override;

private:
    EffectCompanion m_Companion; // the effect list gets a copy
    CBeamEffect* m_BeamAlloc;   // ActivateEffects's beam effect

public:
    // The beam's activate: beam effect + light into m_Companion, insert it into the effect
    // list, then CClientProjectileGameobj::PostCreateInit called directly. Caller: the
    // CliLauncher fire.
    void ActivateEffects(Vector const* lookDir, unsigned char useLookDir);
};

// A mine (the original's Mine.cpp has no string of its own; the bodies sit beside Loot.cpp's).
class CClientMineGameobj : public CClientProjectileGameobj
{
public:
    // CClientProjectileGameobj's constructor with ClientGameobjKind::MINE.
    CClientMineGameobj();
    // The projectile's destructor body.
    ~CClientMineGameobj() override;

    // A destroyed mine (m_Flags bit 2) reports a zero velocity, any other asks
    // IObjInspectImpl::GetVelocity.
    Vector GetVelocity() const override;

    // CreateOfClass(CLASS_MINE, arch), then Open(arch) on the narrowed object (no null test).
    void Create(Archetype::CRootArchetype* arch) override;
    // CObject::Find(id, CLASS_MINE), Advise(true), m_Object != 0.
    bool Find(unsigned const& id) override;
    // The projectile's update, then the CMine's update -- UPDATE_DEFAULT when the object's
    // owner is this connection, UPDATE_DUMB in multiplayer.
    void Update(float dt) override;
    // Only a CBeam munition reaches CClientGameobj's munition-hit effect.
    void OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition) override;
    // While m_NebulaUpdateTimer is exactly 0, the nebula at the position into m_CurrentNebula /
    // its fog factor into m_NebulaFogFactor, and m_NebulaUpdateTimer = 1.0f.
    void UpdateNebula(float dt) override;
};

// A countermeasure.
class CClientCounterMeasureGameobj : public CClientProjectileGameobj
{
public:
    // CClientProjectileGameobj's constructor with ClientGameobjKind::COUNTER_MEASURE.
    CClientCounterMeasureGameobj();
    // The projectile's destructor body.
    ~CClientCounterMeasureGameobj() override;

    // CreateOfClass(CLASS_COUNTER_MEASURE, arch), Open on the narrowed object.
    void Create(Archetype::CRootArchetype* arch) override;
    // CObject::Find(id, CLASS_COUNTER_MEASURE), Advise(true), m_Object != 0.
    bool Find(unsigned const& id) override;
    // As the mine's with CLASS_COUNTER_MEASURE.
    void Update(float dt) override;
    // Empty.
    void OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition) override;
    // The mine's.
    void UpdateNebula(float dt) override;
};

// The guided missile (the original's Munition.cpp).
class CClientGuidedGameobj : public CClientMunitionGameobj
{
public:
    // CClientMunitionGameobj's constructor with ClientGameobjKind::GUIDED.
    CClientGuidedGameobj();
    // The projectile's destructor body.
    ~CClientGuidedGameobj() override;

    // CreateOfClass(CLASS_GUIDED, arch), Open on the narrowed object.
    void Create(Archetype::CRootArchetype* arch) override;
    // CObject::Find(id, CLASS_GUIDED), Advise(true), m_Object != 0.
    bool Find(unsigned const& id) override;
    // As the mine's with CLASS_GUIDED.
    void Update(float dt) override;
    // The mine's (CBeam munitions only).
    void OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition) override;
    // The munition-collision report to the server (IServer::SPMunitionCollision) -- in
    // multiplayer only when other belongs to this connection.
    void ReportCollisionToServer(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d) override;
    // The const_effect particle of m_OneShotCompanion is let go of this game object (no owner,
    // part -1 and the game object's frame), then CClientProjectileGameobj::Explode.
    void Explode(Vector const* pos) override;
    // The mine's.
    void UpdateNebula(float dt) override;
    unsigned GetTypeBits() const override;
    // The const_effect / trail frame -- the munition companion's HP_trail_parent hardpoint,
    // else the mesh's bounds on the renderer.
    void GetConstEffectTransform(Transform* out) override;

    // Re-target a seeking missile, and tell the server (IServer::SetTarget) when the request
    // came from this connection.
    int SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient) override;
};

// A loot crate (the original's Client\Space\Loot.cpp).
class CClientLootGameobj : public CClientSimpleGameobj
{
public:
    // CClientSimpleGameobj's constructor with ClientGameobjKind::LOOT,
    // m_TractoredExplosionArch = 0.
    CClientLootGameobj();
    ~CClientLootGameobj() override;

    // CreateOfClass(CLASS_LOOT, arch), Open on the narrowed object.
    void Create(Archetype::CRootArchetype* arch) override;
    // CObject::Find(id, CLASS_LOOT), Advise(true), m_Object != 0.
    bool Find(unsigned const& id) override;
    // CClientGameobj::PostCreateInit, the crate's tractored_explosion into
    // m_TractoredExplosionArch, then the nebula lookup into m_CurrentNebula /
    // m_NebulaFogFactor.
    void PostCreateInit() override;
    // CClientGameobj's update, then the CLoot's update.
    void Update(float dt) override;
    // Multiplayer only -- the root entry sets the hit points, any other entry the contents'
    // hit points (a unit lost when they ran out).
    void ApplyDamageList(DamageList const& damage) override;
    // DESTROY_TRACTORED (tractored in) explodes with the tractored_explosion; anything else
    // goes to CClientSimpleGameobj::Destroy.
    void Destroy(int destroyType) override;

private:
    Archetype::Explosion* m_TractoredExplosionArch; // PostCreateInit resolves; the destructor releases
};
