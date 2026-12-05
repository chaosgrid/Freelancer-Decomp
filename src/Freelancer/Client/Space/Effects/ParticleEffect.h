// Declarations of the particle effect family: CParticleEffect and its cruise, jump and tunnel
// variants, CCameraParticles, and the effect factories.
//
// Retail: freelancer.exe, Client\space\Effect.cpp and Client\Space\createeffect.h.

#pragma once

#include "BeamEffect.h"
#include "EffectBase.h" // CEffectBase (CCameraParticles head)
#include "Common/Graphics/VisEffectArch.h"
#include "X86Math/X86Math.h"

#include "Alchemy/Alchemy.h"
#include "Common/FLIDMaker.h"

#include <cstddef>

struct CGameLight; // GameLight.h
class CClientGameobj; // Objects/GameObj.h

// Retail ParticleEffect — RTTI / Effect.cpp. Vtable PTR_FUN_005d9ad4.
// Same 0x84 footprint as BeamEffect, but +0x04 = m_VisEffect*, +0x6c = IFxEffect*,
// +0x70 = FxNode*, +0x7c = Alchemy flags (bit2 created, bit3 ale loaded, bit4 start).

// CParticleEffect::m_ParticleFlags (+0x7c).
enum ParticleEffectFlag
{
    PARTICLE_FLAG_VISIBLE = 0x1,   // the result of UpdateVisibility
    PARTICLE_FLAG_FX_CREATED = 0x4, // the alchemy ale.eff exists (FxNode / FxEffect), made by FUN_004f8360
    PARTICLE_FLAG_ARCH_REF = 0x8,   // holds a reference on the m_VisEffect archetype; the destructor releases it
    PARTICLE_FLAG_STARTED = 0x10   // Start succeeded (the effect runs)
};

struct CParticleEffect : CEffectBase
{
    // FUN_004f8060; TypeId is the initial m_EffectTypeID (0 from the factory).
    explicit CParticleEffect(unsigned typeID);
    unsigned char Start(EffectArch* effectArch) override;
    void Kill() override;
    float GetWorldPos(Vector* out) override;
    void SetIntensity(float intensity) override;
    unsigned char IsAlive() override { return 1; }
    unsigned char UpdateVisibility(float dt, CSpaceCamera* cam) override;
    unsigned char TickDraw(float dt, CSpaceCamera* cam) override;
    unsigned char BuildGeometry(CSpaceCamera* cam) override;
    ~CParticleEffect() override;
    virtual void SetLOD(float lod);

    IFxEffect* m_FXEffect;           // +0x6C
    IDAComponent* m_FXNode;          // +0x70
    float m_Radius74;                // +0x74  from EffectTypeInfo.Radius
    float m_RunTime78;               // +0x78  from EffectTypeInfo.runTime
    unsigned char m_ParticleFlags;   // // +0x7C  bit2=ale.eff, bit3=ale loaded, bit4=start
    float m_LOD;                     // +0x80  = 1.0; the ALCHEMY_LOD level (FUN_0042dcd0), handed to SetLOD each tick

    // FUN_004f8110 — destroy and release the IFxEffect, detach and release the FxNode.
    void CleanupAlchemy();

    // FUN_004f8360 — CreateInstance FxNode + LoadALE + CreateEffect + AttachNode(root).
    unsigned char CreateAlchemyNodes();
};

static_assert(sizeof(CParticleEffect) == 0x84, "ParticleEffect 0x84");
static_assert(offsetof(CParticleEffect, m_Vis) == 0x04, "Vis @ +0x04");
static_assert(offsetof(CParticleEffect, m_FXEffect) == 0x6c, "FxEffect @ +0x6c");
static_assert(offsetof(CParticleEffect, m_FXNode) == 0x70, "FxNode @ +0x70");
static_assert(offsetof(CParticleEffect, m_ParticleFlags) == 0x7c, "ParticleFlags @ +0x7c");

// NPC cruise exhaust (made in FUN_00528980): ParticleEffect + float@+0x84. Retail allocates
// 0x90 bytes (the port keeps that size, ParticleEffectCreateCruise); nothing touches +0x88..+0x8f,
// so the port's class ends after the float (0x88).
// Vtable PTR_FUN_005dd144 — Start/ArmDeath shared with trail; destroy = FUN_00528cc0
// (frees 0x90); slots +0x08/+0x0c/+0x14 override radius/visibility for Scale@+0x84.
struct CParticleEffectCruise : CParticleEffect
{
    CParticleEffectCruise();
    float GetWorldPos(Vector* out) override;
    void SetIntensity(float scale) override;
    unsigned char UpdateVisibility(float dt, CSpaceCamera* cam) override;
    float m_CruiseScale;         // +0x84  = 1.0f at factory; FUN_004f92f0 setter
};

static_assert(sizeof(CParticleEffectCruise) == 0x88, "ParticleEffectCruise 0x88 (retail allocation 0x90)");
static_assert(offsetof(CParticleEffectCruise, m_CruiseScale) == 0x84, "CruiseScale @ +0x84");

struct CJumpParticleEffect : CParticleEffect
{
    CJumpParticleEffect() : CParticleEffect(0x25) {}
    unsigned char UpdateVisibility(float dt, CSpaceCamera* cam) override;
};

struct CParticleTunnel : CParticleEffect
{
    CParticleTunnel() : CParticleEffect(0) {}
    unsigned char UpdateVisibility(float dt, CSpaceCamera* cam) override;
    unsigned char TickDraw(float dt, CSpaceCamera* cam) override;
};

struct CSpaceCamera;

// LAB_004f6e70 — EffectAlloc(0x84) (Heap pool) + the constructor FUN_004f8060(0).
CParticleEffect* ParticleEffectCreate();

// FUN_00528980 NPC-cruise arm — EffectAlloc(0x90) (malloc) + FUN_004f8060(0) + m_CruiseScale=1 +
// PTR_FUN_005dd144. Destroy path: FUN_00528cc0 (slot +0x20: destruct; FreeMemory&1 →
// FUN_004f79c0(this, 0x90), i.e. free()).
CParticleEffect* ParticleEffectCreateCruise();

// LAB_005033a0 (slot 0 of the jump-effect factory, .rdata 005daab4) -- EffectAlloc(0x84) (the
// Heap pool), FUN_004f8060(0x25), then the jump particle's own vtable PTR_FUN_005daac4: the
// particle's table with slot +0x14 LAB_005033e0 (bit 0 of +0x7c raised, never culled) and slot
// +0x20 FUN_005033f0 (destruct, then FUN_004f79c0(this, 0x84)).
CParticleEffect* ParticleEffectCreateJump();

// LAB_00513440 (slot 0 of the tradelane factory DAT_006751cc, .rdata 005db760) -- EffectAlloc(0x84)
// (the Heap pool), then LAB_005134a0: FUN_004f8060(0) and the ParticleTunnel vtable
// PTR_FUN_005db770 (RTTI .?AUParticleTunnel@@): the particle's table with +0x14 FUN_005134c0 (bit 0
// of +0x7c = the drawing camera is a cockpit camera), +0x18 LAB_00513510 (follow the camera's
// position, then the particle tick) and +0x20 FUN_005033f0.
CParticleEffect* ParticleTunnelCreate();

// Retail CameraParticles (RTTI .?AUCameraParticles@@ at vtable PTR_LAB_005d9d84[-4], nine
// slots) -- the particle of the tradelane factory DAT_00674c5c. No Alchemy: it is a white
// screen flash. Start fades the screen out to white when the listener camera is near the effect;
// the draw tick counts the timer down, fades back in and kills the effect. 0x78 bytes: the
// Effect head (FUN_004f79f0's body inlined into the ctor FUN_004f8d00, type id 0x2c), then three
// fields of its own.
struct CCameraParticles : CEffectBase
{
    CCameraParticles(); // FUN_004f8d00
    unsigned char Start(EffectArch* arch) override;
    float GetWorldPos(Vector* out) override;
    unsigned char IsAlive() override { return 1; }
    unsigned char UpdateVisibility(float dt, CSpaceCamera* cam) override { return 1; }
    unsigned char TickDraw(float dt, CSpaceCamera* cam) override;
    unsigned char BuildGeometry(CSpaceCamera* cam) override { return 1; }
    float m_Timer;                   // +0x6c  ctor: 0.4f + 0.4f (.rdata 0x005d9a74 doubled)
    unsigned char m_StartOpaque;    // +0x70  ctor 1; Start: distance factor <= 0.0f
    CSpaceCamera* m_Camera;          // +0x74  ctor 0; Start: FUN_0040f130 (the listener camera)
};
static_assert(sizeof(CCameraParticles) == 0x78, "CameraParticles 0x78 (LAB_004f6e40)");
static_assert(offsetof(CCameraParticles, m_Timer) == 0x6c, "Timer @ +0x6c");
static_assert(offsetof(CCameraParticles, m_StartOpaque) == 0x70, "bStartOpaque @ +0x70");
static_assert(offsetof(CCameraParticles, m_Camera) == 0x74, "Camera @ +0x74");

// LAB_004f6e40 (slot 0 of the factory DAT_00674c5c, .rdata 005d99b8) -- FUN_004f79a0(0x78),
// which is malloc for any size but 0x84, then a tail jump into FUN_004f8d00; null memory returns
// null. The factory slot is the generic Effect* slot the one-shot creators read through the
// shared head only (+0x10, +0x4c, +0x58, vtable slots 0 and 8), so the object goes out as the
// slot's CParticleEffect* type; nothing reads a ParticleEffect-only field through it.
CEffectBase* CameraParticlesCreate();

// FUN_00503330 — companion alive? (particle m_EffectFlags bit1 clear / sound / light).
unsigned char CreateEffectCompanionAlive(EffectCompanion const* companion);

// FUN_00503070 — createeffect one-shot (particle, sound and light). A non-null ListOwner gets
// the companion inserted into its effect list (FUN_004fcea0 on ListOwner+0x28).
// This wrapper is FUN_00503070 on DAT_00674c60, the factory almost every caller passes.
unsigned char CliCreateEffectOneShot(EffectArch* effectArch, CClientGameobj* listOwner,
                                     int engineIndex, Transform const* localXform,
                                     EffectCompanion* companionOut);

struct CCliEffectFactory;

// The effect factories FUN_00503f40 / FUN_00503070 are called on: .data objects holding only
// a vptr, stamped by static initializers, whose three slots make the particle (+0), the sound
// (+4) and the light (+8):
//   DAT_00674c60 (LAB_004f6e20) -> .rdata 005d99a8 {LAB_004f6e70, LAB_00503420, LAB_00513480}
//   DAT_00674c5c (LAB_004f6e30) -> .rdata 005d99b8 {LAB_004f6e40, LAB_00513460, LAB_00513480}
//   DAT_00674c58 (LAB_004f6e60) -> .rdata 005d99c8 {LAB_004f6e70, LAB_004b5010, LAB_00513480}
//   DAT_00674fcc (LAB_00503390) -> .rdata 005daab4 {LAB_005033a0, LAB_00503420, LAB_00513480}
//   DAT_006751cc (LAB_00513430) -> .rdata 005db760 {LAB_00513440, LAB_00513460, LAB_00513480}
// All but DAT_00674c58 have a table here; nothing but its own static init touches that one (its
// sound slot LAB_004b5010 returns null). The particle slot is the
// generic Effect* slot: the one-shot creators touch the object only through the shared head
// and vtable slots 0 and 8, so a CameraParticles goes through it as well.
struct ISoundSource;
struct IDString; // FLIDMaker.h
struct CCliEffectFactory
{
    virtual CEffectBase* CreateParticle() const = 0;
    virtual ISoundSource* CreateSound() const = 0;
    virtual CGameLight* CreateLight() const = 0;

    // FUN_00503070 with its `this` factory explicit. Callers on another factory: FUN_00514750
    // (DAT_006751cc) and FUN_00514070, which forwards its own factory (DAT_006751cc or DAT_00674c60).
    unsigned char CreateEffectOneShotOn(EffectArch* effectArch, CClientGameobj* listOwner, int engineIndex,
                                        Transform const* localXform, EffectCompanion* companionOut) const;

    // FUN_00503f40 (on Factory) — world-space one-shot (no ListOwner attach).
    // Copies 0x30 LocalXform into particle+0x10 / light+0xf0 (or CEngineLight::SetTransform when
    // light EngIndex==-1); Pos3 → particle+0x4c / sound SetVelocity / GameLight+0x120.
    // CompanionOut may be null (tradelane player leave/approach). No FUN_004fcea0.
    unsigned char CreateEffectWorldOneShotOn(EffectArch* effectArch, Transform const* localXform,
                                             float const* pos3, EffectCompanion* companionOut) const;

    // FUN_00514070 -- an empty Id gives false, else FUN_00503070 on this factory with
    // FindEffectArch(Id).
    unsigned char CreateEffectFromID(IDString const* id, CClientGameobj* listOwner, int engineIndex,
                                     Transform const* xform, EffectCompanion* companionOut) const;
    // FUN_00515dd0 -- the world-space twin of CreateEffectFromID: FUN_00503f40 with
    // FindEffectArch(Id).
    unsigned char CreateWorldEffectFromID(IDString const* id, Transform const* xform,
                                          float const* pos3, EffectCompanion* companionOut) const;
};

struct CStandardCliEffectFactory : CCliEffectFactory
{
    CEffectBase* CreateParticle() const override;
    ISoundSource* CreateSound() const override;
    CGameLight* CreateLight() const override;
};

struct CJumpCliEffectFactory : CCliEffectFactory
{
    CEffectBase* CreateParticle() const override;
    ISoundSource* CreateSound() const override;
    CGameLight* CreateLight() const override;
};

struct CCameraCliEffectFactory : CCliEffectFactory
{
    CEffectBase* CreateParticle() const override;
    ISoundSource* CreateSound() const override;
    CGameLight* CreateLight() const override;
};

struct CTunnelCliEffectFactory : CCliEffectFactory
{
    CEffectBase* CreateParticle() const override;
    ISoundSource* CreateSound() const override;
    CGameLight* CreateLight() const override;
};

extern CStandardCliEffectFactory const CLI_EFFECT_FACTORY_C60;
extern CJumpCliEffectFactory const CLI_EFFECT_FACTORY_JUMP;
extern CCameraCliEffectFactory const CLI_EFFECT_FACTORY_CAMERA_PARTICLES;
extern CTunnelCliEffectFactory const CLI_EFFECT_FACTORY_TUNNEL;

// FUN_00503f40 on DAT_00674c60 (the explosion's factory, among others). The DAT_00674c5c
// callers go through CCliEffectFactory::CreateEffectWorldOneShotOn with CLI_EFFECT_FACTORY_CAMERA_PARTICLES.
unsigned char CliCreateEffectWorldOneShot(EffectArch* effectArch, Transform const* localXform,
                                          float const* pos3, EffectCompanion* companionOut);
