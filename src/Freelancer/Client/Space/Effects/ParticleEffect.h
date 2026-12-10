// Declarations of the particle effect family: CParticleEffect and its cruise, jump and tunnel
// variants, CCameraParticles, and the effect factories.
//
// Retail: freelancer.exe, Client\space\Effect.cpp and Client\Space\createeffect.h.

#pragma once

#include "BeamEffect.h"
#include "EffectBase.h"
#include "Common/Graphics/VisEffectArch.h"
#include "X86Math/X86Math.h"

#include "Alchemy/Alchemy.h"
#include "Common/FLIDMaker.h"

#include <cstddef>

struct CGameLight; // GameLight.h
class CClientGameobj; // Objects/GameObj.h

// The bits of CParticleEffect::m_ParticleFlags.
enum ParticleEffectFlag
{
    PARTICLE_FLAG_VISIBLE = 0x1,   // the result of UpdateVisibility
    // The alchemy effect exists (FxNode / FxEffect), made by CreateAlchemyNodes.
    PARTICLE_FLAG_FX_CREATED = 0x4,
    PARTICLE_FLAG_ARCH_REF = 0x8,   // holds a reference on the VisEffect archetype; the destructor releases it
    PARTICLE_FLAG_STARTED = 0x10   // Start succeeded (the effect runs)
};

// An alchemy particle effect: an FxNode with its IFxEffect, run for the type's run time and
// culled by distance, field and level of detail.
struct CParticleEffect : CEffectBase
{
    // typeID is the initial EffectTypeID (0 from the factory).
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

    float GetRunTime() const { return m_RunTime; }

protected:
    IFxEffect* m_FXEffect;

private:
    IDAComponent* m_FXNode;

protected:
    float m_Radius74;                // from EffectTypeInfo.Radius

private:
    float m_RunTime;               // from EffectTypeInfo.RunTime

protected:
    unsigned char m_ParticleFlags;   // ParticleEffectFlag bits
    // 1.0 at construction; the ALCHEMY_LOD level (EffectTypeLODBlend), handed to SetLOD each tick.
    float m_LOD;

public:
    // Destroy and release the IFxEffect, detach and release the FxNode.
    void CleanupAlchemy();

    // CreateInstance FxNode + LoadALE + CreateEffect + AttachNode(root).
    unsigned char CreateAlchemyNodes();
};

// NPC cruise exhaust: a particle effect with a scale of its own. ParticleEffectCreateCruise
// allocates 0x90 bytes, as in the original, so the delete goes to free(). The radius,
// intensity and visibility overrides use the scale.
struct CParticleEffectCruise : CParticleEffect
{
    CParticleEffectCruise();
    float GetWorldPos(Vector* out) override;
    void SetIntensity(float scale) override;
    unsigned char UpdateVisibility(float dt, CSpaceCamera* cam) override;

private:
    float m_CruiseScale;         // 1.0f at construction; SetIntensity stores it
};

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

// A particle effect from the effect pool, built with type 0.
CParticleEffect* ParticleEffectCreate();

// The NPC cruise exhaust: EffectAlloc(0x90) (malloc), built with type 0 and scale 1. Its delete
// goes to free().
CParticleEffect* ParticleEffectCreateCruise();

// The particle of the jump-effect factory: a CJumpParticleEffect (type 0x25) from the effect
// pool, which raises its visibility bit and is never culled.
CParticleEffect* ParticleEffectCreateJump();

// The particle of the tunnel factory: a CParticleTunnel from the effect pool, visible only to a
// cockpit camera, which follows the camera's position before the particle tick.
CParticleEffect* ParticleTunnelCreate();

// The particle of the camera-particles factory. No Alchemy: it is a white screen flash. Start
// fades the screen out to white when the listener camera is near the effect; the draw tick
// counts the timer down, fades back in and kills the effect.
struct CCameraParticles : CEffectBase
{
    CCameraParticles();
    unsigned char Start(EffectArch* arch) override;
    float GetWorldPos(Vector* out) override;
    unsigned char IsAlive() override { return 1; }
    unsigned char UpdateVisibility(float dt, CSpaceCamera* cam) override { return 1; }
    unsigned char TickDraw(float dt, CSpaceCamera* cam) override;
    unsigned char BuildGeometry(CSpaceCamera* cam) override { return 1; }

private:
    float m_Timer;                   // constructor: twice the fade time (0.4f + 0.4f)
    unsigned char m_StartOpaque;    // constructor 1; Start: distance factor <= 0.0f
    CSpaceCamera* m_Camera;          // constructor null; Start: the listener camera
};

// EffectAlloc, which is malloc for any size but the particle's, then the constructor; null
// memory returns null. The factory slot is the generic CEffectBase* slot the one-shot creators
// use through the shared head only, so nothing reads a CParticleEffect-only field through it.
CEffectBase* CameraParticlesCreate();

// Whether the companion is alive: a particle not deactivated, an active sound, or a light
// without animation keys.
unsigned char CreateEffectCompanionAlive(EffectCompanion const* companion);

// The createeffect one-shot (particle, sound and light) on CLI_EFFECT_FACTORY_C60, the factory
// almost every caller passes. A non-null listOwner gets the companion inserted into its effect
// list.
unsigned char CliCreateEffectOneShot(EffectArch* effectArch, CClientGameobj* listOwner,
                                     int engineIndex, Transform const* localXform,
                                     EffectCompanion* companionOut);

struct CCliEffectFactory;

// The effect factories the one-shot creators are called on: objects holding only a vtable,
// whose three slots make the particle, the sound and the light. The original has a fifth
// factory that nothing but its own static initializer touches (its sound slot returns null);
// it is left out here. The particle slot is the generic CEffectBase* slot: the one-shot
// creators touch the object only through the shared head, so a CCameraParticles goes through
// it as well.
struct ISoundSource;
struct IDString; // FLIDMaker.h
struct CCliEffectFactory
{
    virtual CEffectBase* CreateParticle() const = 0;
    virtual ISoundSource* CreateSound() const = 0;
    virtual CGameLight* CreateLight() const = 0;

    // CliCreateEffectOneShot with its factory explicit. Callers on another factory: the
    // tradelane code (CLI_EFFECT_FACTORY_TUNNEL) and CreateEffectFromID, which forwards its own
    // factory (CLI_EFFECT_FACTORY_TUNNEL or CLI_EFFECT_FACTORY_C60).
    unsigned char CreateEffectOneShotOn(EffectArch* effectArch, CClientGameobj* listOwner, int engineIndex,
                                        Transform const* localXform, EffectCompanion* companionOut) const;

    // The world-space one-shot (no list owner, no list insert). Copies localXform into the
    // particle's LocalXform and the light's local transform (or CEngineLight::SetTransform when
    // the light has no engine index); velocity goes to the particle's FrozenVelocity, the
    // sound's SetVelocity and the light's free-motion offset. companionOut may be null
    // (tradelane player leave/approach).
    unsigned char CreateEffectWorldOneShotOn(EffectArch* effectArch, Transform const* localXform,
                                             Vector const* velocity, EffectCompanion* companionOut) const;

    // An empty id gives false, else CreateEffectOneShotOn on this factory with
    // FindEffectArch(id).
    unsigned char CreateEffectFromID(IDString const* id, CClientGameobj* listOwner, int engineIndex,
                                     Transform const* xform, EffectCompanion* companionOut) const;
    // The world-space twin of CreateEffectFromID: CreateEffectWorldOneShotOn with
    // FindEffectArch(id).
    unsigned char CreateWorldEffectFromID(IDString const* id, Transform const* xform,
                                          Vector const* velocity, EffectCompanion* companionOut) const;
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

// CreateEffectWorldOneShotOn on CLI_EFFECT_FACTORY_C60 (the explosion's factory, among others).
// The camera-particles callers go through CCliEffectFactory::CreateEffectWorldOneShotOn with
// CLI_EFFECT_FACTORY_CAMERA_PARTICLES.
unsigned char CliCreateEffectWorldOneShot(EffectArch* effectArch, Transform const* localXform,
                                          Vector const* velocity, EffectCompanion* companionOut);
