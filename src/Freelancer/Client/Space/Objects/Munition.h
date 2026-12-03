// Declarations of the projectile game objects (projectile, munition, beam, mine,
// countermeasure, guided) and the loot game object.
//
// Retail: freelancer.exe, Client\space\Munition.cpp and Loot.cpp.

#pragma once

#include "Space/client_gameobj.h"     // CClientSimpleGameobj, ClientCollisionRecord
#include "Space/Effects/EffectBase.h" // EffectCompanion (+0xb0, Beam +0xc0)

// ===========================================================================
// The projectile branch: Projectile : Simple, Munition : Projectile, Beam : Munition.
//   Projectile  ctor FUN_00542550(kind)  0xc0  IObjRW 005df95c, IObjAffect 005df8dc,
//                                             CBase 005df8d0 -> FUN_005425c0
//   Munition    ctor FUN_0052e100(kind)  0xc0  IObjRW 005dd8cc, IObjAffect 005dd84c,
//                                             CBase 005dd844 -> FUN_0053d440
//   Beam        ctor inlined in FUN_0052dde0
//                                       0xd4  IObjRW 005dd67c, IObjAffect 005dd5fc,
//                                             CBase 005dd5f4 -> FUN_0052e140
//   Mine        ctor inlined in FUN_0053ca40: FUN_00542550(5)
//                                       0xc0  IObjRW 005dedcc, IObjAffect 005ded4c,
//                                             CBase 005ded44 -> FUN_0053d440
//   CounterMeasure  inlined in FUN_0053cd70: FUN_00542550(6)
//                                       0xc0  IObjRW 005df01c, IObjAffect 005def9c,
//                                             CBase 005def94 -> FUN_0053d440
//   Guided      inlined in FUN_0053d080: FUN_00542550(4)
//                                       0xc0  IObjRW 005df26c, IObjAffect 005df1ec,
//                                             CBase 005df1e4 -> FUN_0053d440
// RTTI (COL at vftable[-4]): Mine 005eef54 and CounterMeasure 005eefe4 are Projectile's
// children, Guided 005ef074 is Munition's. The three add no data (operator new(0xc0), the
// Projectile size) and share the deleting destructor FUN_0053d440 (Projectile's body). IObjAffect
// is Simple's table unchanged in all of them except Guided's slot 18 (LAB_0053eed0).
// ===========================================================================

class CClientProjectileGameobj : public CClientSimpleGameobj
{
public:
    // FUN_00542550: Simple's ctor, m_ConstEffectDelay = -1.0f, the companion zeroed.
    explicit CClientProjectileGameobj(ClientGameobjKind kind);
    // FUN_005425f0 (this = the CBase sub-object); deleting wrapper FUN_005425c0.
    ~CClientProjectileGameobj() override;

    // 90 +0x168: pure.
    void Create(Archetype::CRootArchetype* arch) override = 0;
    // 92 +0x170 FUN_005426e0: GameObject's slot 92, then the munition companion's const_effect
    // -- started now through FUN_00503070 when its delay is 0, else the delay is armed.
    void PostCreateInit() override;
    // 93 +0x174 FUN_00542790: unless done, GameObject's update, then the armed delay counts
    // down and, on reaching 0, starts the const_effect.
    void Update(float dt) override;
    // 104 +0x1a0 FUN_0053d4f0: empty.
    void OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                 void const* d) override;
    // 108 +0x1b0 FUN_00542870: drop the companion's node from the effect list (FUN_004fcef0),
    // then GameObject's slot 108.
    void Explode(Vector const* pos) override;
    // 112 +0x1c0 LAB_005428a0: *Out = identity rotation, zero translation.
    virtual void GetConstEffectTransform(Transform* out);

    float m_ConstEffectDelay;     // +0xac  -1.0f = not armed
    EffectCompanion m_OneShotCompanion;  // +0xb0  {EffectArch, ISoundSource*, particle, light}
};
static_assert(offsetof(CClientProjectileGameobj, m_ConstEffectDelay) == 0xac, "Projectile +0xac");
static_assert(offsetof(CClientProjectileGameobj, m_OneShotCompanion) == 0xb0, "Projectile +0xb0");
static_assert(sizeof(CClientProjectileGameobj) == 0xc0, "Projectile sizeof 0xc0");

class CClientMunitionGameobj : public CClientProjectileGameobj
{
public:
    // FUN_0052e100: Projectile's ctor with the kind, then Munition's vtables.
    explicit CClientMunitionGameobj(ClientGameobjKind kind);
    // Projectile's body (the thunk FUN_0053d470); deleting wrapper FUN_0053d440.
    ~CClientMunitionGameobj() override;

    // 101 +0x194 FUN_0053ed80: Other->OnMunitionHit(A, D, this), then
    // this->ReportCollisionToServer(A, B, Other, D).
    void OnCollision(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d) override;
};
static_assert(sizeof(CClientMunitionGameobj) == 0xc0, "Munition sizeof 0xc0");

struct CBeamEffect; // BeamEffect.h

class CClientBeamGameobj : public CClientMunitionGameobj
{
public:
    // Inlined in FUN_0052dde0: Munition's ctor with kind 3, FUN_005154a0 on +0xc0 with four
    // nulls, +0xd0 = 0.
    CClientBeamGameobj();
    // FUN_0053f1e0 (this = the CBase sub-object); deleting wrapper FUN_0052e140.
    ~CClientBeamGameobj() override;

    // 90 +0x168 FUN_0053f2f0: FUN_00539bc0(0x67, Arch), then the CBeam's open(Arch) with no
    // null test.
    void Create(Archetype::CRootArchetype* arch) override;
    // 91 +0x16c FUN_0053f330: returns false.
    bool Find(unsigned const& id) override;
    // 93 +0x174 LAB_0053f610: Projectile's update, the object's update(Dt, UPDATE_DEFAULT),
    // then MarkForRemoval(true) once the object's +0xe8 life goes below 0 (unless IsExploding).
    void Update(float dt) override;
    // 101 +0x194 LAB_0053f690: unless IsExploding -- the pair (Other->OnMunitionHit,
    // this->ReportCollisionToServer), the CBeam's +0xf8 velocity zeroed, the beam effect flagged hit
    // (FUN_004fc8f0(1, Other == player)) and released, the companion's node dropped, then
    // Projectile's slot 108 at A.
    void OnCollision(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d) override;
    // 105 +0x1a4 LAB_0053f780: empty.
    void OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition) override;
    // 107 +0x1ac LAB_0053f790: the munition-collision report to the server,
    // IServer::SPMunitionCollision (slot 53, +0xd4) -- in multiplayer only for the player's
    // own shots.
    void ReportCollisionToServer(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d) override;
    // 111 +0x1bc LAB_0052e130: 0x2000000.
    unsigned GetTypeBits() const override;

    EffectCompanion m_Companion; // +0xc0  FUN_005154a0; the effect list gets a copy
    CBeamEffect* m_BeamAlloc;   // +0xd0  FUN_0053f340's beam effect

    // FUN_0053f340 (on the Beam, non-virtual) -- the Beam's activate: beam effect
    // + light into the +0xc0 companion, insert it into the effect list, then Projectile slot 92
    // FUN_005426e0 called directly. Caller: CliLauncher fire FUN_0052dde0.
    void ActivateEffects(Vector const* lookDir, unsigned char useLookDir);
};
static_assert(offsetof(CClientBeamGameobj, m_Companion) == 0xc0, "Beam +0xc0");
static_assert(offsetof(CClientBeamGameobj, m_BeamAlloc) == 0xd0, "Beam +0xd0");
static_assert(sizeof(CClientBeamGameobj) == 0xd4, "Beam sizeof 0xd4");

// Mine : Projectile (retail Mine.cpp has no string of its own; the bodies sit beside
// Loot.cpp's).
class CClientMineGameobj : public CClientProjectileGameobj
{
public:
    // Inlined in FUN_0053ca40: FUN_00542550(5), then Mine's three vtables.
    CClientMineGameobj();
    // FUN_0053d440 -> thunk_FUN_005425f0: Projectile's body.
    ~CClientMineGameobj() override;

    // IObjInspect slot 1 (+0x04) LAB_0053eae0: a destroyed mine (Flags bit 2) reports a zero
    // velocity, any other asks IObjInspectImpl::get_velocity.
    Vector GetVelocity() const override;

    // 90 +0x168 FUN_0053e930: FUN_00539bc0(0xf, Arch), then open(Arch) on the object narrowed
    // by class & 0xf (no null test).
    void Create(Archetype::CRootArchetype* arch) override;
    // 91 +0x16c FUN_0053e970: CObject::Find(Id, 0xf), advise(true), Object != 0.
    bool Find(unsigned const& id) override;
    // 93 +0x174 FUN_0053e9a0: Projectile's update, then the CMine's update -- UPDATE_DEFAULT
    // when the object's owner is this connection, UPDATE_DUMB in multiplayer.
    void Update(float dt) override;
    // 105 +0x1a4 LAB_0053eaa0: only a CBeam (class & 0x67) munition reaches GameObject's
    // munition-hit effect (FUN_00539d80).
    void OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition) override;
    // 110 +0x1b8 FUN_0053ea60: while m_NebulaUpdateTimer is exactly 0, the nebula at the position
    // into m_CurrentNebula / its fog factor into m_NebulaFogFactor, and m_NebulaUpdateTimer = 1.0f.
    void UpdateNebula(float dt) override;
};
static_assert(sizeof(CClientMineGameobj) == 0xc0, "Mine sizeof 0xc0 (operator new(0xc0))");

// CounterMeasure : Projectile.
class CClientCounterMeasureGameobj : public CClientProjectileGameobj
{
public:
    // Inlined in FUN_0053cd70: FUN_00542550(6), then CounterMeasure's three vtables.
    CClientCounterMeasureGameobj();
    // FUN_0053d440 -> thunk_FUN_005425f0: Projectile's body.
    ~CClientCounterMeasureGameobj() override;

    // 90 +0x168 FUN_0052ff90: FUN_00539bc0(0x17, Arch), open on class & 0x17.
    void Create(Archetype::CRootArchetype* arch) override;
    // 91 +0x16c FUN_0052ffd0: CObject::Find(Id, 0x17), advise(true), Object != 0.
    bool Find(unsigned const& id) override;
    // 93 +0x174 FUN_00530000: as Mine's with class & 0x17.
    void Update(float dt) override;
    // 105 +0x1a4 LAB_0053f780: empty.
    void OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition) override;
    // 110 +0x1b8 FUN_0053ea60: Mine's.
    void UpdateNebula(float dt) override;
};
static_assert(sizeof(CClientCounterMeasureGameobj) == 0xc0, "CounterMeasure sizeof 0xc0");

// Guided : Munition -- the missile (retail Munition.cpp, .rdata 005df858).
class CClientGuidedGameobj : public CClientMunitionGameobj
{
public:
    // Inlined in FUN_0053d080: FUN_00542550(4), then Guided's three vtables.
    CClientGuidedGameobj();
    // FUN_0053d440 -> thunk_FUN_005425f0: Projectile's body.
    ~CClientGuidedGameobj() override;

    // 90 +0x168 FUN_0053ec30: FUN_00539bc0(0xa7, Arch), open on class & 0xa7.
    void Create(Archetype::CRootArchetype* arch) override;
    // 91 +0x16c FUN_0053ec70: CObject::Find(Id, 0xa7), advise(true), Object != 0.
    bool Find(unsigned const& id) override;
    // 93 +0x174 FUN_0053ecb0: as Mine's with class & 0xa7.
    void Update(float dt) override;
    // 105 +0x1a4 LAB_0053eaa0: Mine's (CBeam munitions only).
    void OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition) override;
    // 107 +0x1ac LAB_0053ee00: the munition-collision report to the server
    // (IServer::SPMunitionCollision, slot 53) -- in multiplayer only when Other belongs to this
    // connection.
    void ReportCollisionToServer(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d) override;
    // 108 +0x1b0 FUN_0053edc0: the const_effect particle (m_OneShotCompanion +8) is let go of this
    // gameobj (FUN_004f7d20 with no owner, part -1 and the gameobj's frame), then Projectile's
    // slot 108.
    void Explode(Vector const* pos) override;
    // 110 +0x1b8 FUN_0053ea60: Mine's.
    void UpdateNebula(float dt) override;
    // 111 +0x1bc LAB_0053d430: 0x1000000.
    unsigned GetTypeBits() const override;
    // 112 +0x1c0 LAB_0053f030: the const_effect / trail frame -- the munition companion's
    // HP_trail_parent hardpoint, else the mesh's bounds on the renderer.
    void GetConstEffectTransform(Transform* out) override;

    // IObjAffect slot 18 (+0x48) LAB_0053eed0: re-target a seeking missile, and tell
    // the server (IServer::SetTarget) when the request came from this connection.
    int SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient) override;
};
static_assert(sizeof(CClientGuidedGameobj) == 0xc0, "Guided sizeof 0xc0");

// Loot : Simple (retail E:\FL\Scratch\Source\Client\Space\Loot.cpp, .rdata 005df7e0).
//   ctor FUN_0053e470  0xb0  IObjRW 005df5d4, IObjAffect 005df554, CBase 005df548 -> FUN_0053e4b0
class CClientLootGameobj : public CClientSimpleGameobj
{
public:
    // FUN_0053e470: FUN_00547440(7), +0xac = 0, Loot's three vtables.
    CClientLootGameobj();
    // FUN_0053e4e0 (this = the CBase sub-object); deleting wrapper FUN_0053e4b0.
    ~CClientLootGameobj() override;

    // 90 +0x168 LAB_0053e550: FUN_00539bc0(0x803, Arch), open on class & 0x803.
    void Create(Archetype::CRootArchetype* arch) override;
    // 91 +0x16c LAB_0053e5a0: CObject::Find(Id, 0x803), advise(true), Object != 0.
    bool Find(unsigned const& id) override;
    // 92 +0x170 LAB_0053e5e0: GameObject's slot 92, the crate's tractored_explosion into +0xac,
    // then the nebula lookup (FUN_005553b0) into m_CurrentNebula / m_NebulaFogFactor.
    void PostCreateInit() override;
    // 93 +0x174 FUN_0053e6a0: GameObject's update, then the CLoot's update.
    void Update(float dt) override;
    // 102 +0x198 FUN_0053e770: multiplayer only -- the root entry sets the hit points, any
    // other entry the contents' hit points (a unit lost when they ran out).
    void ApplyDamageList(DamageList const& damage) override;
    // 103 +0x19c LAB_0053e8a0: DestroyType 2 (tractored in) explodes with the
    // tractored_explosion; anything else goes to Simple's slot 103.
    void Destroy(int destroyType) override;

    Archetype::Explosion* m_TractoredExplosionArch; // +0xac  slot 92 resolves; the dtor releases
};
static_assert(offsetof(CClientLootGameobj, m_TractoredExplosionArch) == 0xac, "Loot +0xac");
static_assert(sizeof(CClientLootGameobj) == 0xb0, "Loot sizeof 0xb0 (operator new(0xb0))");
