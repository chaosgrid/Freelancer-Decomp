// Declarations of the launcher-family equipment effect wrappers (gun, mine dropper,
// countermeasure dropper) and of the effect companion list helpers.
//
// CCliLauncherFX derives from CClientEquip (ClientEquipFX.h); the three concrete wrappers
// differ in their Notify and, for the gun, a turret-motion voice. Implemented in
// CliLauncher.cpp; the effect companion list helpers are in EffectCompanion.cpp.
//
// Retail: freelancer.exe, Client\Space\CliLauncher.cpp.

#pragma once

#include "BeamEffect.h"
#include "EffectBase.h"
#include "ClientEquipFX.h"
#include "Common/ELauncher.h"
#include "Common/Graphics/VisEffectArch.h"
#include "X86Math/X86Math.h"

#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/Object.h"
#include "Common/FLIDMaker.h"
#include "Common/Graphics/EngineLight.h"

#include <cstddef>

class CClientGameobj;     // Objects/GameObj.h
struct GameobjEffectListStorage; // Objects/GameObj.h
struct IObjAffect; // IObjInspectImpl.h
class CClientBeamGameobj; // Objects/Munition.h
struct CParticleEffect;   // ParticleEffect.h
struct ISoundSource;      // SoundManager.h

// The fire host of the launcher family: a CClientEquip whose m_Equip is the CELauncher. The
// original never builds a plain launcher; only the mine, countermeasure and gun factories do.
//
// The use-animation handle and the effect companion are member objects with destructors,
// constructed in that order after the CClientEquip base and destroyed in reverse after the
// class body.

// The use-animation playback handle, -1 for none.
struct FLauncherAnimHandle
{
    int Value; // IAnimation PlayScript handle
    // A handle other than -1 is stopped (StopPlayback) and destroyed (DestroyScript), then set
    // to -1. No AnimDB::Rem, unlike the class body's release.
    ~FLauncherAnimHandle();
};

// The launcher's effect companion {arch, sound source, effect, light}.
struct FLauncherEffectCompanion : EffectCompanion
{
    // EffectCompanion::Clear.
    ~FLauncherEffectCompanion();
};

struct CCliLauncherFX : CClientEquip
{
    // m_Equip as the launcher it always is here.
    CELauncher* LaunchEquip() const { return static_cast<CELauncher*>(m_Equip); }

private:
    // Fields as Fill sets them and the destructor releases them.
    FLauncherAnimHandle m_AnimJointIndex;        // use_animation PlayScript handle, -1 none
    Archetype::ISound* m_DryFireSoundArch;       // launcher companion's dry-fire sound, acquired
    Archetype::ISound* m_OneShotSoundArch;       // munition companion's one-shot sound, acquired
    ISoundSource* m_FireVoice;                   // made on first shot by PlayFireSound
    EffectArch* m_ConstEffectArch;              // munition companion's const effect, AddRef'd
    Archetype::Explosion* m_MunitionExplosion;   // munition explosion_arch, AddRef'd
    CParticleEffect* m_MuzzleEffect;             // live particle (PlayMuzzleFX)
    EffectArch* m_DefaultEffectArch;            // "multi_sparks02"
    // The effect companion {arch, sound source, effect, light} the Update fills with
    // "multi_sparks02" (CliCreateEffectOneShot).
    FLauncherEffectCompanion m_Companion;

public:
    CCliLauncherFX();
    ~CCliLauncherFX() override;

    // The original constructor's work after the allocation (the default constructor has
    // cleared the members and set the animation handle to -1): the CClientEquip fill, the use
    // animation, the sounds, the effect and explosion archs. Called by the mine,
    // countermeasure and gun factories.
    void Fill(CEquip* equip, CClientGameobj* host);

    // EQUIP_DESTROYING: the use animation dropped, the companion out of the host's effect
    // list, the muzzle effect killed and released; then CClientEquip::Notify.
    void Notify(Event code, void* param) override;
    bool Update(float dt) override;

    // The three fire hooks every launcher-family class adds after Update. The original names
    // are not known; these names say what each does.
    // CELauncher::Fire at target; FIRE_OK plays the muzzle, consumes, updates the player's
    // ammo and battle music (true); the refusals play the dry-fire sound or notify the
    // player's ship (false).
    virtual unsigned char TryFire(Vector const* target);
    // Aims 1e10 along the averaged barrel direction, calls TryFire on that point and on
    // success sends IServer::FireWeapon. Shared by every class of the family.
    virtual unsigned char FireBarrelAim();
    // target is not read: with an equipment, the muzzle, the multiplayer resource
    // consumption and the battle-music note.
    virtual void FireDirect(Vector const* target);

    // The one-shot sound's linked archetype nickname id, or a cleared id: the key by which
    // CClientEquippedObj groups the launchers that fired together.
    IDString OneShotSoundID() const;
    // With a one-shot sound, the fire voice (made on first use) goes to pos, attenuated by
    // the archetype's attenuation times (shotCount - 1), negated, pitched by its random
    // pitch, and started (idle) or rewound (playing).
    void PlayFireSound(Vector const* pos, int shotCount);

protected:
    // The EQUIP_DESTROYING body CCliLauncherFX::Notify shares with the mine, countermeasure
    // and gun notifies (each runs it after its own player voice line).
    void DropOnDestroying();

public:
    // One projectile per barrel: a new CClientBeamGameobj is created, initialised,
    // activated and registered.
    void FireProjectiles(Vector const* target);

    // The muzzle: the use animation, then a light from the player's cockpit or a particle
    // effect at the barrel.
    void PlayMuzzleFX();
};

// The mine dropper.
struct CCliMineDropperFX : CCliLauncherFX
{
    void Notify(Event code, void* param) override;
};

// The countermeasure dropper.
struct CCliCmDropperFX : CCliLauncherFX
{
    void Notify(Event code, void* param) override;
};

// The gun, with its turret-motion voice.
struct CCliGunFX : CCliLauncherFX
{
    void Notify(Event code, void* param) override;
    bool Update(float dt) override;
    // CCliLauncherFX::TryFire (non-virtual), then an unguided munition (Seeker == 0)
    // launches its projectiles (FireProjectiles).
    unsigned char TryFire(Vector const* target) override;
    // CCliLauncherFX::FireDirect's body, then the target point for an owned host and the
    // projectiles of an unguided munition.
    void FireDirect(Vector const* target) override;


    // The looping turret-motion voice. No destructor of the gun releases it: the gun's
    // destructor runs only ~CCliLauncherFX.
    ISoundSource* TurretVoice;
};

// Builds the mine dropper.
CCliLauncherFX* CliMineEquipFXConstruct(CEquip* equip, CClientGameobj* host);
// Builds the countermeasure dropper.
CCliLauncherFX* CliCmEquipFXConstruct(CEquip* equip, CClientGameobj* host);
// Builds the gun and its turret voice (a Source3D from CreateClientSoundSource3D).
CCliLauncherFX* CliGunEquipFXConstruct(CEquip* equip, CClientGameobj* host);

class CClientEquippedObj; // Objects/EquippedObj.h

// The stop sequence that precedes a companion clear: particle Kill, sound SetPose(-1,
// identity) and Stop, light AnimDetach then disable.
void CliEffectCompanionArmStop(EffectCompanion* companion);

// Copies the four pointers and adds a reference to the effect, the sound and the light.
void CliEffectListCopyPayload(EffectCompanion* dst, EffectCompanion const* src);
