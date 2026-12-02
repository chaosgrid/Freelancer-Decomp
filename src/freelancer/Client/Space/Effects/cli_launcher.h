// Declarations of the launcher-family equipment effect wrappers (gun, mine dropper,
// countermeasure dropper) and of the effect companion list helpers.
//
// CCliLauncherFX derives from CClientEquip (client_equip_fx.h); the three concrete wrappers
// differ in their vtable and, for the gun, a turret-motion voice. Implemented in
// cli_launcher.cpp.
//
// Retail: freelancer.exe, Client\Space\CliLauncher.cpp.

#pragma once

#include "Space/Effects/beam_effect.h"
#include "Space/Effects/effect_base.h"       // EffectCompanion
#include "Space/Effects/client_equip_fx.h" // CClientEquip
#include "Common/Graphics/vis_effect_arch.h"
#include "x86math.h"

#include "common_cequip.h"
#include "common_csys.h"
#include "common_cobject.h"
#include "common_id.h"
#include "Common/Graphics/engine_light.h"

#include <cstddef>

class CClientGameobj;     // client_gameobj.h
struct GameobjEffectListStorage; // client_gameobj.h
struct IObjAffect; // common_iface.h
class CClientBeamGameobj; // client_gameobj.h -- retail Beam (0xd4, FUN_0052dde0 alloc)
struct CParticleEffect;   // particle_effect.h
struct ISoundSource;      // soundmanager.h

// CliLauncher fire host — retail CliLauncher.cpp (FUN_0052c830 / FUN_0052d880).
// A ClientEquip (client_equip_fx.h): Equip +0x04 is the CELauncher, Host +0x08 the ship's
// gameobj, SeparationExplosion +0x0c. sizeof 0x40 for the launcher / mine / CM (operator
// new(0x40); FUN_0052c830 zeroes through +0x3c) and 0x44 for the gun (its +0x40 lives in
// CCliGunFX). Retail never builds a
// plain launcher: FUN_0052c830's only callers are the mine / CM / gun constructors.
//
// Retail vtables (six slots each; slots 3..5 are the fire hooks TryFire / FireBarrelAim /
// FireDirect):
//   launcher PTR_LAB_005dd4bc {LAB_0052ccb0, FUN_0052ca80, FUN_0052cd40, FUN_0052d410,
//                              FUN_0052d280, FUN_0052d510}
//   mine     PTR_FUN_005dd564 {FUN_0052d5c0, FUN_0052d590, FUN_0052cd40, ...same 3..5}
//   CM       PTR_FUN_005dd598 {FUN_0052d700, FUN_0052d590, FUN_0052cd40, ...same 3..5}
//   gun      PTR_LAB_005dd5d8 {LAB_0052da00, FUN_0052d590, FUN_0052dbf0, FUN_0052dd00,
//                              FUN_0052d280, FUN_0052dd40}
// (FUN_0052d590 is the scalar deleting destructor over the same body FUN_0052caa0.)
//
// FUN_0052c830 / FUN_0052caa0's unwind maps (FuncInfo 005fa4dc / 005fa510) name two member
// objects with destructors after the ClientEquip base (FUN_00531af0): the +0x10 use-animation
// handle (FUN_0052ca50) and the +0x30 effect companion (FUN_00502d90). Constructed in that
// order, destroyed in reverse after the class body.

// The +0x10 use-animation playback handle, -1 for none.
struct FLauncherAnimHandle
{
    int value; // IAnimation PlayScript handle
    // FUN_0052ca50: a handle other than -1 -> IAnimation vtable +0x38 (StopPlayback) and +0x28
    // (DestroyScript) on it, then -1. No AnimDB::Rem (unlike the class body's release).
    ~FLauncherAnimHandle();
};

// The +0x30 0x10-byte effect companion {arch, ISoundSource*, effect, CGameLight*}.
struct FLauncherEffectCompanion : EffectCompanion
{
    // FUN_00502d90 (CliEffectCompanionClear).
    ~FLauncherEffectCompanion();
};

struct CCliLauncherFX : CClientEquip
{
    // The +0x04 equipment as the launcher it always is here (FUN_0052c830's argument).
    CELauncher* LaunchEquip() const { return static_cast<CELauncher*>(m_Equip); }

    // Fields as FUN_0052c830 fills them and FUN_0052caa0 releases them.
    FLauncherAnimHandle m_AnimJointIndex;        // +0x10  use_animation PlayScript handle, -1 none
    Archetype::ISound* m_DryFireSoundArch;       // +0x14  launcher companion +0x80, Acquired
    Archetype::ISound* m_OneShotSoundArch;       // +0x18  munition companion +0x5c, Acquired
    ISoundSource* m_FireVoice;                   // +0x1c  made on first shot by FUN_0052ced0
    EffectArch* m_ConstEffectArch;              // +0x20  munition companion +0x58, AddRef'd
    Archetype::Explosion* m_MunitionExplosion;   // +0x24  munition explosion_arch, AddRef'd
    CParticleEffect* m_MuzzleEffect;             // +0x28  live particle (PlayMuzzleFX)
    EffectArch* m_DefaultEffectArch;            // +0x2c  "multi_sparks02" (DAT_00675448)
    // +0x30 the 0x10-byte effect companion {arch, ISoundSource*, effect, CGameLight*} the
    // Update fills with "multi_sparks02" (FUN_00503070).
    FLauncherEffectCompanion m_Companion;

    CCliLauncherFX();
    // FUN_0052caa0 (the body of the scalar deleting FUN_0052ca80 / FUN_0052d590).
    ~CCliLauncherFX() override;

    // LAB_0052ccb0: code 0xa -- the use-animation dropped, the companion out of the host's
    // effect list, the muzzle effect killed and released -- then FUN_00531b20.
    void Notify(Event code, void* param) override;
    // FUN_0052cd40.
    bool Update(float dt) override;

    // The three fire slots every launcher-family table adds after Update (see the tables
    // above). Retail names are unknown; these names say what each does.
    // Slot 3 -- FUN_0052d410: CELauncher::Fire at Target; FIRE_OK plays
    // the muzzle, consumes, updates the player's ammo and battle music (true); the refusals
    // play the dry-fire sound or notify the player's ship (false). Gun: FUN_0052dd00.
    virtual unsigned char TryFire(Vector const* target);
    // Slot 4 -- FUN_0052d280 (no args): aim 1e10 along the averaged barrel direction, slot 3
    // on it, and on success IServer::FireWeapon (DAT_0067ecd0 slot 0). Shared by every table.
    virtual unsigned char FireBarrelAim();
    // Slot 5 -- FUN_0052d510 (Target unread): with an equipment, the muzzle, the
    // multiplayer resource consumption and the battle-music note. Gun: FUN_0052dd40.
    virtual void FireDirect(Vector const* target);

    // FUN_0052cf80 (returns through a hidden ID_String): the one-shot sound's linked
    // archetype (slot 12) nickname id (+0x04), or a cleared id -- the key FUN_00534870 groups
    // the launchers that fired together by.
    IDString OneShotSoundID() const;
    // FUN_0052ced0: with a one-shot sound (+0x18), the fire voice (+0x1c, made on first
    // use) goes to Pos, attenuated by the archetype's attenuation times (ShotCount - 1),
    // negated, pitched by its random pitch, and started (idle) or rewound (playing).
    void PlayFireSound(Vector const* pos, int shotCount);

protected:
    // The code-0xa body LAB_0052ccb0 shares with the mine / CM / gun notifies (each inlines it
    // after its own player voice line).
    void DropOnDestroying();

public:
    // FUN_0052dde0 — CliLauncher fire → new Beam → create/init → activate → register.
    void FireProjectiles(Vector const* target);

    // FUN_0052cfd0 — muzzle: AnimDB / player gamelit / ParticleEffect(004f8060+004f8160).
    void PlayMuzzleFX();
};
static_assert(sizeof(CCliLauncherFX) == 0x40, "CliLauncherFx 0x40");
static_assert(offsetof(CCliLauncherFX, m_AnimJointIndex) == 0x10, "AnimJoint @ +0x10");
static_assert(offsetof(CCliLauncherFX, m_FireVoice) == 0x1c, "FireVoice @ +0x1c");
static_assert(offsetof(CCliLauncherFX, m_MuzzleEffect) == 0x28, "MuzzleEffect @ +0x28");
static_assert(offsetof(CCliLauncherFX, m_DefaultEffectArch) == 0x2c, "sparks arch @ +0x2c");
static_assert(offsetof(CCliLauncherFX, m_Companion) == 0x30, "companion @ +0x30");

// FUN_0052d570: the mine dropper -- the launcher with vtable PTR_FUN_005dd564.
struct CCliMineDropperFX : CCliLauncherFX
{
    // FUN_0052d5c0.
    void Notify(Event code, void* param) override;
};

// FUN_0052d6e0: the countermeasure dropper -- vtable PTR_FUN_005dd598.
struct CCliCmDropperFX : CCliLauncherFX
{
    // FUN_0052d700.
    void Notify(Event code, void* param) override;
};

// FUN_0052d880: the gun -- vtable PTR_LAB_005dd5d8, +0x40 its turret-motion voice.
struct CCliGunFX : CCliLauncherFX
{
    // LAB_0052da00.
    void Notify(Event code, void* param) override;
    // FUN_0052dbf0.
    bool Update(float dt) override;
    // Slot 3 -- FUN_0052dd00: FUN_0052d410 (non-virtual), then an unguided munition
    // (Seeker +0x90 == 0) launches its projectiles (FUN_0052dde0).
    unsigned char TryFire(Vector const* target) override;
    // Slot 5 -- FUN_0052dd40: FUN_0052d510's body, then the target point for an owned
    // host and the projectiles of an unguided munition.
    void FireDirect(Vector const* target) override;

    // +0x40 the looping turret-motion voice (FUN_0052d880). No destructor of the gun releases
    // it: the gun's scalar deleting destructor FUN_0052d590 runs only FUN_0052caa0.
    ISoundSource* m_TurretVoice;
};
static_assert(sizeof(CCliGunFX) == 0x44, "CliGunFx 0x44");

// FUN_0052d570 — MineDropper (base + Mine vtable stamp).
CCliLauncherFX* CliMineEquipFXConstruct(CEquip* equip, CClientGameobj* host);
// FUN_0052d6e0 — CmDropper.
CCliLauncherFX* CliCmEquipFXConstruct(CEquip* equip, CClientGameobj* host);
// FUN_0052d880 — Gun arm (m_TurretVoice Source3D via CreateClientSoundSource3D).
CCliLauncherFX* CliGunEquipFXConstruct(CEquip* equip, CClientGameobj* host);

// Gun archetype Companion (ICliObj) — muzzle fields used by FUN_0052cfd0.
// Retail Gun::ReadUnknown: flash_particle_name@+0x54, flash_radius@+0x58,
// light_anim name@+0x60 (char buf) with length@+0x5c (0 = no anim).
struct CliGunFXCompanion
{
    unsigned char Pad00[0x54];
    IDString oneShotEffect; // +0x54  flash_particle_name
    float flashRadius;       // +0x58  FUN_00537af0 Range
    unsigned lightAnimLen;   // +0x5c  0 → skip player-light arm
    char lightAnimName[32];  // +0x60  FUN_00538e80 (NOT ID_String)
};
static_assert(offsetof(CliGunFXCompanion, oneShotEffect) == 0x54, "gun fx @ +0x54");
static_assert(offsetof(CliGunFXCompanion, flashRadius) == 0x58, "flash radius @ +0x58");
static_assert(offsetof(CliGunFXCompanion, lightAnimLen) == 0x5c, "anim len @ +0x5c");
static_assert(offsetof(CliGunFXCompanion, lightAnimName) == 0x60, "anim name @ +0x60");

class CClientEquippedObj; // client_gameobj.h

// CliEquipFirePacket::activateSubOp for the activate-item command (FUN_00534460).
enum ActivateSubOp
{
    ACTIVATE_SUB_OP_DEACTIVATE = 0, // the hardpoint's equipment off
    ACTIVATE_SUB_OP_ACTIVATE = 1,   // on
    ACTIVATE_SUB_OP_TOGGLE = 2,
    ACTIVATE_SUB_OP_EXCLUSIVE = 3,  // on, and every other of the same type off (next / previous item)
    ACTIVATE_SUB_OP_SYNC_TYPE = 4    // every equipment of the type takes this one's active state
};

// Client equip-update packet (10 dwords) — FUN_00534460 / FUN_00544d70 / FUN_00544e70.
struct CliEquipFirePacket
{
    int op;                      // +0x00  the command record's USER_* id (SpaceCommand::Id): use
                                 //        item / activate / next|prev item -> activate / set
                                 //        target / fire forward
    unsigned char opaque04[0xc];
    union
    {
        struct
        {
            unsigned short hardpointID;  // +0x10  0 → null ids / count 0
            unsigned short Pad12;
        };
        unsigned objectID;       // +0x10  USER_SET_TARGET: the target's object id
                                 //        (SpaceCommand::ObjectId)
    };
    int activateSubOp;         // +0x14  0x19 cases 0..4; rewritten by FUN_00544e70 to 3
    Vector targetPos;            // +0x18  also 0x1c payload dword pair with +0x14
    unsigned char Pad24[4];      // +0x24  tenth dword of the 10-dword copy
};
static_assert(offsetof(CliEquipFirePacket, hardpointID) == 0x10, "fire pkt hp @ +0x10");
static_assert(offsetof(CliEquipFirePacket, objectID) == 0x10, "fire pkt object id @ +0x10");
static_assert(offsetof(CliEquipFirePacket, activateSubOp) == 0x14, "activate sub @ +0x14");
static_assert(offsetof(CliEquipFirePacket, targetPos) == 0x18, "fire pkt tgt @ +0x18");
static_assert(sizeof(CliEquipFirePacket) == 0x28, "fire pkt 0x28 (10 dwords)");

// FUN_005154a0 (on the 0x10 companion) -- +0x00 Arch, +0x04 Sound,
// +0x08 Particle, +0x0c Light (retail argument order: Arch, Particle, Sound, Light), AddRef
// each non-null one. Callers: Beam activate FUN_0053f340 (Beam +0xc0) and the effect paths.
void CliEffectCompanionInit(EffectCompanion* companion, EffectArch* arch, CEffectBase* particle,
                            ISoundSource* sound, CGameLight* light);

// FUN_004fcea0 — insert payload (0x10) into intrusive list at ListOwner+0x28.
// Payload layout matches FUN_004fd480: [0] arch/slot0, [1] sound, [2] particle/beam, [3] light.
void CliEffectListInsert(GameobjEffectListStorage* list, void const* payload);

// FUN_004fcef0 — find matching payload in list at ListOwner+0x28, ArmDeath/stop/release,
// clear companion (FUN_00502d90), return 1 if found.
unsigned char CliEffectListRemove(GameobjEffectListStorage* list, EffectCompanion* payload);

// FUN_00502d90 — release particle(+8)/sound(+4)/light(+0xc) and zero 0x10 companion.
void CliEffectCompanionClear(EffectCompanion* companion);

// The inline stop sequence that precedes a companion clear (FUN_004fcef0, FUN_005139d0,
// FUN_005137c0, FUN_00503a80): particle ArmDeath, sound SetPose(-1, identity) and Stop, light
// FUN_005379b0 then disable.
void CliEffectCompanionArmStop(EffectCompanion* companion);

// FUN_004fd0d0 (on the list at ListOwner+0x28) — stop and release every node's companion (or,
// with a non-zero EffectType, only the nodes whose slot 0 is non-null and whose effect arch has
// that EFT_* type in its first dword), then erase EVERY node. Callers: GameObject's dtor, the
// list's own dtor FUN_005393e0 and slot 108.
void CliEffectListClear(GameobjEffectListStorage* list, int effectType);

// FUN_004fd230 (on the list at ListOwner+0x28) — every node whose engine
// instance is PartIndex or a descendant leaves the list: with NewOwner, a still-alive one is
// moved to the end of NewOwner's list (FUN_004fd420 + FUN_004f7d80); the rest are stopped and
// released. Callers: EquippedObj notify 5/6/7/8, FUN_00533d10.
void CliEffectListDetachPart(GameobjEffectListStorage* list, long partIndex, CClientGameobj* newOwner);

// FUN_004fd480 — copy 4 pointers + AddRef particle(+8) / sound(+4) / light(+0xc).
void CliEffectListCopyPayload(EffectCompanion* dst, EffectCompanion const* src);

// FUN_005377c0 — explosion FX local transform (when SlotExplosionFx non-null).
void CliExplosionAttachLocalXform(CGameLight* explosionFX, int engineIndex, Transform const* localXform);

// The fire hooks FUN_0052d410 / FUN_0052d280 / FUN_0052d510 / FUN_0052dd00 / FUN_0052dd40 are
// the CCliLauncherFX / CCliGunFX virtuals TryFire / FireBarrelAim / FireDirect above.

// FUN_00534870 — the EquippedObj IObjAffect slot 13 (+0x34) fire dispatcher; AdjustorThis is
// the host's IObjAffect sub-object (Host+4). Local shots take the wrappers' slot 3 / 4 and send
// IServer::FireWeapon, another player's take slot 5 (multiplayer: sub-target re-aim and the
// target-relative point turned into world space); then shared one-shot sounds play once.
// Returns 0.
unsigned CliShipFireWeapons(IObjAffect* adjustorThis, unsigned short const* hardpointIDs,
                            unsigned hardpointCount, Vector const* targetPos, int playerID);

// LAB_00535330 — EquippedObj adjustor vt+0x4c ActivateEquip(id*, bOn, playerId). Returns 0 on
// every path.
int CliShipActivateEquip(IObjAffect* adjustorThis, unsigned short const* hardpointID,
                         unsigned char on, int playerID);

// LAB_005468e0 — CShip IObjAffect vt+0x48 set_target(target, sub, player).
// AdjustorThis = Host+4.
int CliShipSetTarget(IObjAffect* adjustorThis, IObjRW* target, unsigned short subID, int playerID);

// FUN_005351d0 — EquippedObj IObjAffect vt+0x44 (hp*, target, sub, player).
// AdjustorThis = Host+4.
int CliEquippedObjSetGunTarget(IObjAffect* adjustorThis, unsigned short const* hardpointID,
                               IObjRW* target, unsigned short subID, int playerID);
