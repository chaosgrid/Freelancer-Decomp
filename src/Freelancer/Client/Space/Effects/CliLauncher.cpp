// Client side of the launcher-family equipment: guns, mine droppers and countermeasure droppers.
//
// The classes are declared in CliLauncher.h. CCliLauncherFX::FireProjectiles and its
// siblings play the muzzle effect, light, sound and animation when a launcher fires.
//
// Retail: freelancer.exe, Client\Space\CliLauncher.cpp.

#include "CliLauncher.h"
#include "Common/Projectile.h"

// Before anything that could instantiate std::vector<unsigned short>: Common.dll exports that
// instantiation (extern template in Fuse.h); FireBarrelAim's shot-id vector must import it,
// not define its members here (LNK2005 against Common.lib otherwise).
#include "Common/Fuse.h"

#include "Space/Objects/ClientShipGameobj.h"
#include "Space/Objects/Munition.h"
#include "Space/Objects/ClientObjDB.h"
#include "EffectBase.h"          // EffectAlloc (FUN_004f79a0)
#include "EffectVertexBatch.h"
#include "Common/CliArch.h"
#include "Common/Graphics/GameLight.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Common/Audio/ClientSoundArch.h"
#include "NeuroNet/NNMessaging.h"         // NNVoiceEnqueue (FUN_00489e80) -- launcher-family notifies
#include "ParticleEffect.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Network/ServerConnect.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Environment/StarSys.h"             // StarSysNoteTargetChange (FUN_005532d0) -- launcher fire
#include "Core/Player.h" // FUN_004c45d0 / FUN_004c4320 -- launcher ammo
#include "Common/Graphics/VisEffectArch.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Common/Archetype.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/AnimDB.h"
#include "Server/Pub.h"
#include "Server/IServer.h"    // IServer (DAT_0067ecd0) -- FireBarrelAim
#include "Server/IServerTypes.h"
#include "EngBase/EngBase.h"
#include "SoundManager/SoundManager.h"

#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <vector>

// Constants local to this file.
namespace
{
    // .rdata 0x005dd484, the FDUMP file argument.
    char const g_CliLauncherCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\CliLauncher.cpp";
} // namespace

void CCliLauncherFX::FireProjectiles(Vector const* target)
{
    // FUN_0052dde0. No null test on the launcher equipment.
    CELauncher* const launch = LaunchEquip();
    std::vector<ProjLaunchInfo> infos;
    launch->ComputeLaunchInfo(infos, *target);
    unsigned const barrelCount = (unsigned)infos.size();

    for (unsigned barrel = 0; barrel < barrelCount; ++barrel)
    {
        ProjLaunchInfo const& info = infos[barrel];
        // operator new(0xd4).
        CClientBeamGameobj* const beam = new CClientBeamGameobj();

        Archetype::CEquipmentArchetype* const projArch = launch->GetProjectile();
        projArch->Load();
        beam->Create(projArch);
        projArch->Release();

        // The CBeam (class & 0x67) is initialised with the barrel's position, orientation and
        // velocity and the owner's CSimple id.
        CProjectile* const beamObj = ObjectCast<CProjectile>(beam->GetObject(), CObject::CLASS_BEAM);
        CProjectile::CreateParms parms;
        parms.id = 0;
        parms.objDB = GetClientObjDB();
        parms.ownerPlayer = GetPlayerConnectionID();
        parms.pos = info.pos;
        parms.orient = info.orient;
        parms.velocity = info.velocity;
        parms.ownerID = static_cast<CSimple*>(launch->GetOwner())->GetID();
        beamObj->Init(parms);

        // The player's own launcher looks along ComputeProjectilePosAndVelocity_OneBarrel's
        // velocity; any other along the launch velocity.
        Vector lookDir = info.velocity;
        unsigned char useLook = 0;
        if (static_cast<IObjRW*>(m_Host) == GetPlayerObjRW())
        {
            Vector pos;
            useLook = 1;
            launch->ComputeProjectilePosAndVelocityOneBarrel(pos, lookDir,
                                                              (int)barrel, *target);
        }

        beam->ActivateEffects(&lookDir, useLook);

        projArch->m_Companion->Load(1);
        ClientObjDB_RegisterGameobj(beam, false);
    }
}

unsigned char CCliLauncherFX::TryFire(Vector const* target)
{
    // FUN_0052d410 -- slot 3 of the launcher / mine / CM tables; the gun's slot 3 calls it
    // directly. No test of the equipment.
    CELauncher* const launch = LaunchEquip();
    FireResult const result = launch->Fire(*target);
    if (result == FIRE_OK)
    {
        PlayMuzzleFX();
        launch->ConsumeFireResources();
        // The player's ship firing a munition that requires ammo takes the per-fire rounds out
        // of its inventory item (count > per-fire is a signed compare).
        if (IsPlayerShipID(m_Host->GetID()))
        {
            Archetype::CProjectileArchetype const* const munition =
                launch->ProjectileArch();
            if (munition->m_RequiresAmmo)
            {
                EquipDesc* const item = FindPlayerNonMissionEquipRetail(munition->GetID());
                if (item != nullptr)
                {
                    int const perFire = (int)launch->GetProjectilesPerFire();
                    unsigned char const moreThanOneShot = (item->GetCount() > perFire) ? 1 : 0;
                    RemovePlayerEquipRetail(moreThanOneShot, item->GetID(), perFire);
                }
            }
        }
        StarSysNoteTargetChange(m_Host->GetID());
        return 1;
    }
    if (result == FIRE_NO_AMMO)
    {
        // The player's own launcher seen from the first-person camera plays its dry-fire sound.
        if (static_cast<IObjRW*>(m_Host) == GetPlayerObjRW() &&
            IsFirstPersonCameraCurrent())
        {
            PlayClientSoundArch(m_DryFireSoundArch, nullptr, nullptr, 0);
        }
        return 0;
    }
    if (result > FIRE_MUZZLE_CONE && result <= FIRE_CLOAK_ACTIVE)
    {
        // Cruise / tradelane / cloak-active (6..8) on the player's own host -> its slot 0x1d0
        // (the ship's LAB_00545cc0).
        if (static_cast<IObjRW*>(m_Host) == GetPlayerObjRW())
            static_cast<CClientShipGameobj*>(m_Host)->PlayFireFailedSound();
    }
    return 0;
}

unsigned char CCliGunFX::TryFire(Vector const* target)
{
    // FUN_0052dd00 -- slot 3 of the gun table PTR_LAB_005dd5d8.
    unsigned char const fired = CCliLauncherFX::TryFire(target);
    if (fired != 0)
    {
        // The Seeker is read without a null test on the munition; unguided -> launch.
        CEGun const* const gun = static_cast<CEGun const*>(m_Equip);
        if (gun->MunitionArch()->m_Seeker == 0)
            FireProjectiles(target);
    }
    return fired;
}

void CCliLauncherFX::FireDirect(Vector const* target)
{
    // FUN_0052d510 -- slot 5 of the launcher / mine / CM tables. Target is not read.
    (void)target;
    if (m_Equip == nullptr)
        return;
    // Resources are consumed only outside single player.
    PlayMuzzleFX();
    if (!SinglePlayer())
        LaunchEquip()->ConsumeFireResources();
    StarSysNoteTargetChange(m_Host->GetID());
}

void CCliGunFX::FireDirect(Vector const* target)
{
    // FUN_0052dd40 -- slot 5 of the gun table; FUN_0052d510's body inlined.
    if (m_Equip == nullptr)
        return;
    PlayMuzzleFX();
    if (!SinglePlayer())
        LaunchEquip()->ConsumeFireResources();
    StarSysNoteTargetChange(m_Host->GetID());

    // The host object's owner (class & 3: CSimple +0xb4, else DAT_00673344); a non-zero one
    // sets the gun's target point.
    unsigned owner = 0;
    CObject* const object = m_Host->GetObject();
    if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE))
        owner = static_cast<CSimple*>(object)->GetOwnerPlayer();
    else
        owner = GetPlayerConnectionID();
    CEGun* const gun = static_cast<CEGun*>(m_Equip);
    if (owner != 0)
        gun->SetTargetPoint(*target);
    if (gun->MunitionArch()->m_Seeker == 0)
        FireProjectiles(target);
}

unsigned char CCliLauncherFX::FireBarrelAim()
{
    // FUN_0052d280 -- slot 4 of every table.
    CELauncher* const launch = LaunchEquip();
    Vector const pos = launch->GetAvgBarrelPosWS();
    Vector dir = launch->GetAvgBarrelDirWS();
    // 1e10 (DAT_005dd55c) over the length in double, no zero test.
    double const length = std::sqrt(((double)dir.y * dir.y +
                                     (double)dir.z * dir.z) +
                                    (double)dir.x * dir.x);
    double const scale = 1.0e10 / length;
    dir.x = (float)(dir.x * scale);
    dir.y = (float)(dir.y * scale);
    dir.z = (float)(dir.z * scale);
    Vector aim;
    aim.x = pos.x + dir.x;
    aim.y = pos.y + dir.y;
    aim.z = pos.z + dir.z;
    // Slot 3 (virtual) on it.
    unsigned char const fired = TryFire(&aim);
    if (fired == 0)
        return fired;

    // One shot record with this equipment's id to the server.
    FireWeaponInfo info;
    info.objectID = m_Host->GetID();
    info.hardpoints.insert(info.hardpoints.end(), 1u, m_Equip->GetID());
    info.targetPos = aim;
    GetLocalServerInterface()
        ->FireWeapon(GetPlayerConnectionID(), info);
    return fired;
}

IDString CCliLauncherFX::OneShotSoundID() const
{
    // FUN_0052cf80.
    IDString cleared;
    cleared.Clear();
    IDString result = cleared;
    // With a one-shot sound, its lod link's nickname id (slot 12); else the cleared one.
    if (m_OneShotSoundArch != nullptr)
    {
        Archetype::ISound* const linked = GetClientSoundArchLinked(m_OneShotSoundArch);
        if (linked != nullptr)
            result.m_ID = GetClientSoundArchID(linked);
    }
    return result;
}

void CCliLauncherFX::PlayFireSound(Vector const* pos, int shotCount)
{
    // FUN_0052ced0. Nothing without a one-shot sound (+0x18).
    if (m_OneShotSoundArch == nullptr)
        return;
    // The fire voice (a Source3D) is made on first use, not tested afterwards.
    if (m_FireVoice == nullptr)
        m_FireVoice = CreateClientSoundSource3D();
    m_FireVoice->SetPosition(const_cast<Vector*>(pos));
    // Integer attenuation -(arch attenuation * (ShotCount - 1)).
    Archetype::ISound* const arch = m_OneShotSoundArch;
    int const attenuation = -(arch->GetAttenuation() * (shotCount - 1));
    m_FireVoice->SetAttenuation((float)attenuation);
    m_FireVoice->SetPitch(arch->GetRandomPitch());
    // An idle voice starts, a playing one is rewound.
    if (!m_FireVoice->IsActive())
        m_FireVoice->Start(m_OneShotSoundArch, 0);
    else
        m_FireVoice->SetStartOffset(0);
}

// Helpers local to this file.
namespace
{
    CObject* ResolvePlayerShipObject()
    {
        IObjRW* const playerRw = GetPlayerObjRW();
        CBase* const base = static_cast<IObjInspectImpl*>(playerRw);
        if (base == nullptr)
            return nullptr;
        CObject* nested = base->Cobject();
        if (nested == nullptr ||
            (!IsObjectClass(nested, CObject::CLASS_SHIP)))
            return nullptr;
        return nested;
    }

    // The launcher's client archetype (Archetype::CliEQLauncher, the base of CliEQGun).
    Archetype::CCliLauncherArchetype* GunCompanionFX(CELauncher* launch)
    {
        if (launch == nullptr || launch->EquipArch() == nullptr)
            return nullptr;
        Archetype::CRootArchetype* root = launch->GetArch();
        if (root->m_Companion == nullptr)
            return nullptr;
        return static_cast<Archetype::CCliLauncherArchetype*>(root->m_Companion);
    }
} // namespace

void CCliLauncherFX::PlayMuzzleFX()
{
    // FUN_0052cfd0. Callers: the fire slots FUN_0052d410, FUN_0052d510, FUN_0052dd40.
    CELauncher* const launch = LaunchEquip();

    // Zero when the launcher or its archetype is null.
    Archetype::CCliLauncherArchetype* const companion = GunCompanionFX(launch);

    // The barrel position is taken before the launcher is tested.
    Vector const barrelWs = launch->GetBarrelPosWS(0);
    if (launch == nullptr || launch->IsDestroyed())
        return;

    // The use-animation, when there is one.
    if (m_AnimJointIndex.value != -1)
    {
        DALib::g_Anim->EvalPlayback(
            (unsigned long)m_AnimJointIndex.value, 0, 0.0f, 1.0f, nullptr,
            AsOpaqueDword(1.0f), AsOpaqueDword(1.0f), nullptr);
        AnimDB::Add(m_AnimJointIndex.value);
    }

    // From the cockpit camera, on the player's own ship: a muzzle light instead of a particle.
    if (IsFirstPersonCameraCurrent() && ResolvePlayerShipObject() == launch->GetOwner())
    {
        if (companion->GetLightAnimLength() == 0)
            return;

        Light::CAnimationArch* const anim = GameLightFindAnimByName(companion->GetLightAnim());
        if (anim == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: light animation (%s) is not defined\n",
                  g_CliLauncherCpp, 0x140, companion->GetLightAnim());
            return;
        }

        // A white point light at the barrel with the flash radius.
        Vector pos3;
        pos3 = barrelWs;
        unsigned char const rgba[4] = {0xff, 0xff, 0xff, 0xff};
        CGameLight* const light = CGameLight::CreatePoint(&pos3, rgba, companion->GetFlashRadius());
        if (light == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Light creation for gun failed: %s\n",
                  g_CliLauncherCpp, 0x13b, launch->EquipArch()->m_Nickname.GetString());
            return;
        }

        // The light drifts with the host.
        Vector const hostVelocity = m_Host->GetVelocity();
        light->SetFreeMotionOffset(&hostVelocity.x);

        // A failed attach disables the light; the creation reference is dropped either way.
        if (!light->AttachAnim(anim, 1.0f, 1.0f, 0.0f))
        {
            light->Disable();
        }
        light->Release();
        return;
    }

    if (companion->GetFlashParticle().IsEmpty())
        return;

    // The previous muzzle effect goes.
    if (m_MuzzleEffect != nullptr)
    {
        CParticleEffect* const prior = m_MuzzleEffect;
        prior->CleanupAlchemy();
        prior->Kill();
        prior->Release();
        m_MuzzleEffect = nullptr;
    }

    // Barrel info not tested; no engine part -> done.
    CELauncher::Barrel const* const barrel = launch->GetBarrelInfo(0);
    if (barrel->engineIndex == -1)
        return;

    // The arch is not tested; the effect is null when the pool is empty.
    EffectArch* const effectArch = FindEffectArch(&companion->GetFlashParticle().m_ID);
    CParticleEffect* const effect = ParticleEffectCreate();
    m_MuzzleEffect = effect;

    // The barrel's frame as the local transform, on the barrel's part.
    Transform barrelXform;
    barrelXform.rotation = barrel->orient;
    barrelXform.translation = barrel->position;
    effect->Attach(m_Host, barrel->engineIndex, &barrelXform);

    if (effect->Start(effectArch) == 0)
    {
        effect->Release();
        m_MuzzleEffect = nullptr;
    }
}

FLauncherAnimHandle::~FLauncherAnimHandle()
{
    // FUN_0052ca50 (on +0x10). Reached from the ctor/dtor unwind funclets and inlined at the end
    // of FUN_0052caa0.
    if (value == -1)
        return;

    DALib::g_Anim->StopPlayback((unsigned long)value);        // vt+0x38
    DALib::g_Anim->DestroyScript(reinterpret_cast<void*>(
        (uintptr_t)(unsigned long)value));    // vt+0x28
    value = -1;
}

FLauncherEffectCompanion::~FLauncherEffectCompanion()
{
    // FUN_00502d90 on +0x30 (Unwind@005c0443 / Unwind@005c0473, and the second pass inlined in
    // FUN_0052caa0).
    Clear();
}

CCliLauncherFX::CCliLauncherFX()
    : m_DryFireSoundArch(nullptr)
    , m_OneShotSoundArch(nullptr)
    , m_FireVoice(nullptr)
    , m_ConstEffectArch(nullptr)
    , m_MunitionExplosion(nullptr)
    , m_MuzzleEffect(nullptr)
    , m_DefaultEffectArch(nullptr)
{
    m_AnimJointIndex.value = -1;
    m_Companion.m_EffectArch = nullptr;
    m_Companion.m_Sound = nullptr;
    m_Companion.m_Effect = nullptr;
    m_Companion.m_Light = nullptr;
}

// Helpers local to this file.
namespace
{
    // The NN voice lines the launcher family's notifies queue when the player's own equipment
    // is destroyed (static initializers LAB_0052d6c0, 0x0052d860, LAB_0052e170 / LAB_0052e190 /
    // LAB_0052e1b0).
    unsigned const MINE_DROPPER_DESTROYED_ID = CreateID("mine_dropper_destroyed");      // 00675444
    unsigned const CM_DROPPER_DESTROYED_ID =
        CreateID("countermeasure_dropper_destroyed");                                   // 00675440
    unsigned const GUN_DESTROYED_ID = CreateID("gun_destroyed");                       // 00675434
    unsigned const LAUNCHER_DESTROYED_ID = CreateID("launcher_destroyed");             // 00675438
    unsigned const TURRET_DESTROYED_ID = CreateID("turret_destroyed");                 // 0067543c

    // The block every family notify opens its code-0xa arm with: the host is the player's (a
    // pointer compare), not reaped, and its CSimple (class 0x103, else null -- get_hit_pts is
    // called on it regardless) still has hit points strictly above 0 (NaN fails).
    bool IsLivePlayerHost(CClientGameobj* host)
    {
        if (static_cast<IObjRW*>(host) != GetPlayerObjRW())
            return false;
        if (host->IsDead())
            return false;
        CSimple* simple = nullptr;
        if (host != nullptr && host->GetObject() != nullptr &&
            IsObjectClass(host->GetObject(), CObject::CLASS_EQ_OBJ))
        {
            simple = static_cast<CSimple*>(host->GetObject());
        }
        return simple->GetHitPts() > 0.0f;
    }

    // An identity Transform.
    Transform IdentityTransform()
    {
        Transform xform;
        TransformSetIdentity(xform);
        return xform;
    }

    // The companion "still running" test the launcher Update inlines twice (FUN_00503330's
    // predicate): a live particle, an active sound, or a light without anim keys (+0xd4).
    bool LauncherCompanionAlive(EffectCompanion const* companion)
    {
        CEffectBase const* const effect = companion->m_Effect;
        if (effect != nullptr && (effect->GetEffectFlags() & EFFECT_FLAG_DEACTIVATED) == 0)
            return true;
        ISoundSource* const sound = companion->m_Sound;
        if (sound != nullptr && sound->IsActive() != 0)
            return true;
        CGameLight const* const light = companion->m_Light;
        return light != nullptr && light->GetAnim().m_Keys == nullptr;
    }
} // namespace

CCliLauncherFX::~CCliLauncherFX()
{
    // FUN_0052caa0. The ClientEquip part (FUN_00531af0: disconnect, separation explosion) is
    // ~CClientEquip, which runs after this body.
    if (m_FireVoice != nullptr)
    {
        m_FireVoice->Stop();
        m_FireVoice->Release();
        m_FireVoice = nullptr;
    }
    // The muzzle effect re-attached to nothing, killed, released.
    if (m_MuzzleEffect != nullptr)
    {
        CEffectBase* const effect = m_MuzzleEffect;
        Transform const identity = IdentityTransform();
        effect->Attach(nullptr, -1, &identity);
        effect->Kill();
        effect->Release();
        m_MuzzleEffect = nullptr;
    }
    // Each only when set; none of the pointers is cleared.
    if (m_MunitionExplosion != nullptr)
        ExplosionArchRelease(m_MunitionExplosion);
    if (m_ConstEffectArch != nullptr)
        m_ConstEffectArch->Release();
    if (m_OneShotSoundArch != nullptr)
        ReleaseClientSoundArch(m_OneShotSoundArch);
    if (m_DryFireSoundArch != nullptr)
        ReleaseClientSoundArch(m_DryFireSoundArch);
    // AnimDB::Rem is called even with a -1 handle.
    AnimDB::Rem(m_AnimJointIndex.value);
    if (m_AnimJointIndex.value != -1)
    {
        DALib::g_Anim->StopPlayback((unsigned long)m_AnimJointIndex.value);
        DALib::g_Anim->DestroyScript(reinterpret_cast<void*>(
            (uintptr_t)(unsigned long)m_AnimJointIndex.value));
        m_AnimJointIndex.value = -1;
    }
    // The multi_sparks02 arch.
    if (m_DefaultEffectArch != nullptr)
        m_DefaultEffectArch->Release();
    // The +0x30 companion released by hand; the member destructors then run (the companion's
    // second pass finds it null, the +0x10 handle's finds -1).
    m_Companion.Clear();
}

void CCliLauncherFX::DropOnDestroying()
{
    // AnimDB::Rem is called even with a -1 handle.
    AnimDB::Rem(m_AnimJointIndex.value);
    if (m_AnimJointIndex.value != -1)
    {
        DALib::g_Anim->StopPlayback((unsigned long)m_AnimJointIndex.value);
        DALib::g_Anim->DestroyScript(reinterpret_cast<void*>(
            (uintptr_t)(unsigned long)m_AnimJointIndex.value));
        m_AnimJointIndex.value = -1;
    }
    m_Host->RemoveEffect(&m_Companion);
    if (m_MuzzleEffect == nullptr)
        return;

    CEffectBase* const effect = m_MuzzleEffect;
    effect->Kill();
    effect->Release();
    m_MuzzleEffect = nullptr;
}

void CCliLauncherFX::Notify(Event code, void* param)
{
    // LAB_0052ccb0.
    if (code == EQUIP_DESTROYING)
        DropOnDestroying();
    CClientEquip::Notify(code, param);
}

bool CCliLauncherFX::Update(float dt)
{
    // FUN_0052cd40. The spark arm needs a connected, disabled launcher.
    if (!SinglePlayer() && m_Equip != nullptr)
    {
        CELauncher* const launch = LaunchEquip();
        if (launch->IsConnected() && launch->IsDisabled())
        {
            // Nothing while the companion still runs.
            if (!LauncherCompanionAlive(&m_Companion))
            {
                IDString sparksID;
                sparksID.m_ID = CreateID("multi_sparks02");
                Transform const local = IdentityTransform();
                long const part = static_cast<CAttachedEquip*>(launch)->GetRootIndex();
                // One-shot effect on DAT_00674c60 (FUN_00503070).
                if (!sparksID.IsEmpty())
                {
                    CliCreateEffectOneShot(FindEffectArch(&sparksID.m_ID), m_Host,
                                           (int)part, &local, &m_Companion);
                }
            }
        }
        else
        {
            // A companion still running leaves the host's effect list.
            if (LauncherCompanionAlive(&m_Companion))
                m_Host->RemoveEffect(&m_Companion);
        }
    }
    return CClientEquip::Update(dt);
}

void CCliMineDropperFX::Notify(Event code, void* param)
{
    // FUN_0052d5c0: code 0xa -- the player's live ship queues "mine_dropper_destroyed" -- then
    // LAB_0052ccb0's body.
    if (code == EQUIP_DESTROYING)
    {
        if (IsLivePlayerHost(m_Host))
            NNVoiceEnqueue(MINE_DROPPER_DESTROYED_ID, 0);
        DropOnDestroying();
    }
    CClientEquip::Notify(code, param);
}

void CCliCmDropperFX::Notify(Event code, void* param)
{
    // FUN_0052d700.
    if (code == EQUIP_DESTROYING)
    {
        if (IsLivePlayerHost(m_Host))
            NNVoiceEnqueue(CM_DROPPER_DESTROYED_ID, 0);
        DropOnDestroying();
    }
    else if (code == INCOMING_MISSILE_DETECTED)
    {
        // When the host object's owner is this client, fire this one equipment (no target).
        unsigned owner = 0;
        CObject* const object = m_Host->GetObject();
        if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE))
            owner = static_cast<CSimple*>(object)->GetOwnerPlayer();
        else
            owner = GetPlayerConnectionID();
        if (owner == GetPlayerConnectionID())
        {
            unsigned short const equipID = m_Equip->GetID();
            static_cast<IObjAffect*>(m_Host)->FireWeapons(&equipID, 1, nullptr,
                                                    (int)GetPlayerConnectionID());
        }
    }
    CClientEquip::Notify(code, param);
}

void CCliGunFX::Notify(Event code, void* param)
{
    // LAB_0052da00.
    if (code == EQUIP_DESTROYING)
    {
        // "turret_destroyed" for an auto_turret gun, else "launcher_destroyed" for a seeking
        // munition, else "gun_destroyed".
        if (IsLivePlayerHost(m_Host))
        {
            CEGun const* const gun = static_cast<CEGun const*>(m_Equip);
            unsigned msgID = 0;
            if (gun->GunArch()->m_AutoTurret)
                msgID = TURRET_DESTROYED_ID;
            else if (gun->MunitionArch()->m_Seeker != 0)
                msgID = LAUNCHER_DESTROYED_ID;
            else
                msgID = GUN_DESTROYED_ID;
            NNVoiceEnqueue(msgID, 0);
        }

        // The turret voice stopped and re-posed on no attachment.
        ISoundSource* const voice = m_TurretVoice;
        if (voice != nullptr)
        {
            voice->Stop();
            Transform const identity = IdentityTransform();
            voice->SetPose(-1, &identity);
        }
        // With a voice, the gun companion's +0x84 sound archetype is unloaded.
        if (m_TurretVoice != nullptr)
        {
            IDString const* const motionSound =
                &static_cast<Archetype::CCliGunArchetype const*>(m_Equip->EquipArch()->m_Companion)->GetTurretSound();
            if (!motionSound->IsEmpty())
                UnloadClientSoundArch(motionSound);
        }
        DropOnDestroying();
    }
    CClientEquip::Notify(code, param);
}

bool CCliGunFX::Update(float dt)
{
    // FUN_0052dbf0.
    if (m_Equip != nullptr && m_TurretVoice != nullptr)
    {
        CEGun const* const gun = static_cast<CEGun const*>(m_Equip);
        if (gun->IsJointInMotion())
        {
            // The voice (tested again) starts the companion's +0x84 sound.
            ISoundSource* const voice = m_TurretVoice;
            if (voice != nullptr)
            {
                IDString const* const motionSound =
                    &static_cast<Archetype::CCliGunArchetype const*>(m_Equip->EquipArch()->m_Companion)->GetTurretSound();
                voice->Start(LookupClientSoundArch(motionSound), 0);
            }
        }
        else if (!gun->IsJointInMotion())
        {
            // Retail asks IsJointInMotion again; at rest the voice is stopped and re-posed.
            ISoundSource* const voice = m_TurretVoice;
            if (voice != nullptr)
            {
                voice->Stop();
                Transform const identity = IdentityTransform();
                voice->SetPose(-1, &identity);
            }
        }
    }
    return CCliLauncherFX::Update(dt);
}

// Constants local to this file.
namespace
{
    // DAT_00675448, seeded by the static initializer LAB_0052d550.
    unsigned const MULTI_SPARKS02_ID = CreateID("multi_sparks02");

} // namespace

// FUN_0052c830 after the object's allocation; the port's default constructor has already
// zeroed +0x10..+0x3c and set +0x10 to -1.
void CCliLauncherFX::Fill(CEquip* equip, CClientGameobj* host)
{
    // FUN_00531a30 (connect, separation explosion).
    BaseFill(equip, host);

    // A non-empty use_animation (arch +0x9c, no null test) plays on the equipment's root
    // into +0x10.
    CELauncher* const launch = LaunchEquip();
    Archetype::CLauncherArchetype const* const launchArch =
        static_cast<Archetype::CLauncherArchetype const*>(launch->EquipArch());
    char const* const useAnimation = launchArch->m_UseAnimation.m_Value;
    if (useAnimation[0] != '\0')
    {
        int const scriptIndex = launchArch->m_AnimIndex;
        long const rootIndex = launch->GetRootIndex();
        m_AnimJointIndex.value = (int)DALib::g_Anim->PlayScript(
            AsOpaqueDword(scriptIndex), rootIndex,
            useAnimation, nullptr, nullptr);
    }

    // The launcher companion's dry_fire_sound (+0x80) into +0x14, acquired when found.
    // Retail's companion accessor null-tests Equip and its arch, but both were already
    // dereferenced above.
    Archetype::CCliLauncherArchetype const* const launcherComp =
        static_cast<Archetype::CCliLauncherArchetype const*>(launch->EquipArch()->m_Companion);
    IDString const* const dryFireSound = &launcherComp->GetDryFireSound();
    if (!dryFireSound->IsEmpty())
    {
        m_DryFireSoundArch = LookupClientSoundArch(dryFireSound);
        if (m_DryFireSoundArch != nullptr)
            AcquireClientSoundArch(m_DryFireSoundArch);
    }

    // The munition companion's one_shot_sound (+0x5c) the same way into +0x18. The munition
    // and its companion are not tested.
    Archetype::CEquipmentArchetype* const munition = launch->GetProjectile();
    Archetype::CCliProjArchetype const* const munitionComp =
        static_cast<Archetype::CCliProjArchetype const*>(munition->m_Companion);
    IDString const* const oneShotSound = &munitionComp->GetOneShotSound();
    if (!oneShotSound->IsEmpty())
    {
        m_OneShotSoundArch = LookupClientSoundArch(oneShotSound);
        if (m_OneShotSoundArch != nullptr)
            AcquireClientSoundArch(m_OneShotSoundArch);
    }

    // Its const_effect (+0x58) into +0x20, referenced when found, else an FDUMP.
    IDString const* const constEffect = &munitionComp->GetConstEffect();
    if (!constEffect->IsEmpty())
    {
        m_ConstEffectArch = FindEffectArch(&constEffect->m_ID);
        if (m_ConstEffectArch != nullptr)
        {
            m_ConstEffectArch->AddRef(1);
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: [Effect] const_effect_name %s is missing from "
                  "effects.ini.",
                  "E:\\FL\\Scratch\\Source\\Client\\Space\\CliLauncher.cpp", 0x51,
                  munition->m_Nickname.GetString(), constEffect->GetString());
        }
    }

    // The munition's explosion_arch into +0x24, referenced when found.
    if (!munition->m_ExplosionArch.IsEmpty())
    {
        m_MunitionExplosion = Archetype::GetExplosion(munition->m_ExplosionArch);
        if (m_MunitionExplosion != nullptr)
            ExplosionArchAddRef(m_MunitionExplosion);
    }

    // multi_sparks02 into +0x2c, referenced when found.
    m_DefaultEffectArch = FindEffectArch(&MULTI_SPARKS02_ID);
    if (m_DefaultEffectArch != nullptr)
        m_DefaultEffectArch->AddRef(1);
}

CCliLauncherFX* CliMineEquipFXConstruct(CEquip* equip, CClientGameobj* host)
{
    // FUN_0052d570 — FUN_0052c830, then the mine vtable PTR_FUN_005dd564 (no extra fields).
    CCliLauncherFX* wrapper = new CCliMineDropperFX();
    wrapper->Fill(equip, host);
    return wrapper;
}

CCliLauncherFX* CliCmEquipFXConstruct(CEquip* equip, CClientGameobj* host)
{
    // FUN_0052d6e0 — FUN_0052c830, then the CM vtable PTR_FUN_005dd598.
    CCliLauncherFX* wrapper = new CCliCmDropperFX();
    wrapper->Fill(equip, host);
    return wrapper;
}

CCliLauncherFX* CliGunEquipFXConstruct(CEquip* equip, CClientGameobj* host)
{
    // FUN_0052d880: FUN_0052c830, +0x40 = 0, the gun vtable PTR_LAB_005dd5d8.
    CCliGunFX* const wrapper = new CCliGunFX();
    wrapper->Fill(equip, host);
    wrapper->SetTurretVoice(nullptr);
    // The gun companion's turret sound (+0x84, companion not tested) must be non-empty and
    // DALib::g_Sound live.
    IDString const* const turretSound =
        &static_cast<Archetype::CCliGunArchetype const*>(wrapper->GetEquip()->EquipArch()->m_Companion)->GetTurretSound();
    if (turretSound->IsEmpty() || DALib::g_Sound == nullptr)
        return wrapper;

    // Look up and Acquire; the result is not read.
    PreloadClientSoundArch(turretSound);
    // A Source3D (operator new(0x64), vtable 005c9efc), not tested afterwards.
    wrapper->SetTurretVoice(CreateClientSoundSource3D());
    // Looping, posed on the equipment's root with an identity frame.
    wrapper->GetTurretVoice()->SetLooping(1);
    long const rootIndex = wrapper->LaunchEquip()->GetRootIndex();
    Transform const identity = IdentityTransform();
    wrapper->GetTurretVoice()->SetPose((int)rootIndex,
                                  &identity);
    return wrapper;
}

