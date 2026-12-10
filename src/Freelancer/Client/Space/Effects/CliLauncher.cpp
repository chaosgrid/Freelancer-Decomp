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
#include "EffectBase.h"
#include "EffectVertexBatch.h"
#include "Common/CliArch.h"
#include "Common/Graphics/GameLight.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Common/Audio/ClientSoundArch.h"
#include "NeuroNet/NNMessaging.h"
#include "ParticleEffect.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Network/ServerConnect.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Environment/StarSys.h"
#include "Core/Player.h"
#include "Common/Graphics/VisEffectArch.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Common/Archetype.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/AnimDB.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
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
    // The FDUMP file argument.
    char const g_CliLauncherCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\CliLauncher.cpp";
} // namespace

// Retail: 0x0052dde0
void CCliLauncherFX::FireProjectiles(Vector const* target)
{
    // No null test on the launcher equipment.
    CELauncher* const launch = LaunchEquip();
    std::vector<ProjLaunchInfo> infos;
    launch->ComputeLaunchInfo(infos, *target);
    unsigned const barrelCount = (unsigned)infos.size();

    for (unsigned barrel = 0; barrel < barrelCount; ++barrel)
    {
        ProjLaunchInfo const& info = infos[barrel];
        CClientBeamGameobj* const beam = new CClientBeamGameobj();

        Archetype::CEquipmentArchetype* const projArch = launch->GetProjectile();
        projArch->Load();
        beam->Create(projArch);
        projArch->Release();

        // The CProjectile is initialised with the barrel's position, orientation and velocity
        // and the owner's CSimple id.
        CProjectile* const beamObj = ObjectCast<CProjectile>(beam->GetObject(), CObject::CLASS_BEAM);
        CProjectile::CreateParms parms;
        parms.ID = 0;
        parms.ObjDB = GetClientObjDB();
        parms.OwnerPlayer = GetPlayerConnectionID();
        parms.Pos = info.Pos;
        parms.Orient = info.Orient;
        parms.Velocity = info.Velocity;
        parms.OwnerID = static_cast<CSimple*>(launch->GetOwner())->GetID();
        beamObj->Init(parms);

        // The player's own launcher looks along ComputeProjectilePosAndVelocityOneBarrel's
        // velocity; any other along the launch velocity.
        Vector lookDir = info.Velocity;
        unsigned char useLook = 0;
        if (static_cast<IObjRW*>(m_Host) == GetPlayerObjRW())
        {
            Vector pos;
            useLook = 1;
            launch->ComputeProjectilePosAndVelocityOneBarrel(pos, lookDir,
                                                              (int)barrel, *target);
        }

        beam->ActivateEffects(&lookDir, useLook);

        projArch->Companion->Load(1);
        ClientObjDB_RegisterGameobj(beam, false);
    }
}

// Retail: 0x0052d410
unsigned char CCliLauncherFX::TryFire(Vector const* target)
{
    // The gun's TryFire calls it directly. No test of the equipment.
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
            if (munition->RequiresAmmo)
            {
                EquipDesc* const item = FindPlayerNonMissionEquip(munition->GetID());
                if (item != nullptr)
                {
                    int const perFire = (int)launch->GetProjectilesPerFire();
                    unsigned char const moreThanOneShot = (item->GetCount() > perFire) ? 1 : 0;
                    RemovePlayerEquip(moreThanOneShot, item->GetID(), perFire);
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
        // Cruise, tradelane and cloak-active refusals on the player's own host play its
        // fire-failed sound.
        if (static_cast<IObjRW*>(m_Host) == GetPlayerObjRW())
            static_cast<CClientShipGameobj*>(m_Host)->PlayFireFailedSound();
    }
    return 0;
}

// Retail: 0x0052dd00
unsigned char CCliGunFX::TryFire(Vector const* target)
{
    unsigned char const fired = CCliLauncherFX::TryFire(target);
    if (fired != 0)
    {
        // The Seeker is read without a null test on the munition; unguided -> launch.
        CEGun const* const gun = static_cast<CEGun const*>(m_Equip);
        if (gun->MunitionArch()->Seeker == 0)
            FireProjectiles(target);
    }
    return fired;
}

// Retail: 0x0052d510
void CCliLauncherFX::FireDirect(Vector const* target)
{
    // target is not read.
    (void)target;
    if (m_Equip == nullptr)
        return;
    // Resources are consumed only outside single player.
    PlayMuzzleFX();
    if (!SinglePlayer())
        LaunchEquip()->ConsumeFireResources();
    StarSysNoteTargetChange(m_Host->GetID());
}

// Retail: 0x0052dd40
void CCliGunFX::FireDirect(Vector const* target)
{
    // CCliLauncherFX::FireDirect's body, repeated.
    if (m_Equip == nullptr)
        return;
    PlayMuzzleFX();
    if (!SinglePlayer())
        LaunchEquip()->ConsumeFireResources();
    StarSysNoteTargetChange(m_Host->GetID());

    // The host object's owner (a CSimple's owner player, else this client's connection id);
    // a non-zero one sets the gun's target point.
    unsigned owner = 0;
    CObject* const object = m_Host->GetObject();
    if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE))
        owner = static_cast<CSimple*>(object)->GetOwnerPlayer();
    else
        owner = GetPlayerConnectionID();
    CEGun* const gun = static_cast<CEGun*>(m_Equip);
    if (owner != 0)
        gun->SetTargetPoint(*target);
    if (gun->MunitionArch()->Seeker == 0)
        FireProjectiles(target);
}

// Retail: 0x0052d280
unsigned char CCliLauncherFX::FireBarrelAim()
{
    CELauncher* const launch = LaunchEquip();
    Vector const pos = launch->GetAvgBarrelPosWS();
    Vector dir = launch->GetAvgBarrelDirWS();
    // 1e10 over the length in double, no zero test.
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
    // TryFire (virtual) on it.
    unsigned char const fired = TryFire(&aim);
    if (fired == 0)
        return fired;

    // One shot record with this equipment's id to the server. With the server connection shut
    // down there is no one to tell.
    IServer* const server = GetLocalServerInterface();
    if (server == nullptr)
        return fired;
    FireWeaponInfo info;
    info.ObjectID = m_Host->GetID();
    info.Hardpoints.insert(info.Hardpoints.end(), 1u, m_Equip->GetID());
    info.TargetPos = aim;
    server->FireWeapon(GetPlayerConnectionID(), info);
    return fired;
}

// Retail: 0x0052cf80
IDString CCliLauncherFX::OneShotSoundID() const
{
    IDString cleared;
    cleared.Clear();
    IDString result = cleared;
    // With a one-shot sound, its lod link's nickname id; else the cleared one.
    if (m_OneShotSoundArch != nullptr)
    {
        Archetype::ISound* const linked = GetClientSoundArchLinked(m_OneShotSoundArch);
        if (linked != nullptr)
            result.ID = GetClientSoundArchID(linked);
    }
    return result;
}

// Retail: 0x0052ced0
void CCliLauncherFX::PlayFireSound(Vector const* pos, int shotCount)
{
    // Nothing without a one-shot sound.
    if (m_OneShotSoundArch == nullptr)
        return;
    // The fire voice (a Source3D) is made on first use, not tested afterwards.
    if (m_FireVoice == nullptr)
        m_FireVoice = CreateClientSoundSource3D();
    m_FireVoice->SetPosition(const_cast<Vector*>(pos));
    // Integer attenuation -(arch attenuation * (shotCount - 1)).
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

    // The launcher's client archetype (CCliLauncherArchetype, the base of CCliGunArchetype).
    Archetype::CCliLauncherArchetype* GunCompanionFX(CELauncher* launch)
    {
        if (launch == nullptr || launch->EquipArch() == nullptr)
            return nullptr;
        Archetype::CRootArchetype* root = launch->GetArch();
        if (root->Companion == nullptr)
            return nullptr;
        return static_cast<Archetype::CCliLauncherArchetype*>(root->Companion);
    }
} // namespace

// Retail: 0x0052cfd0
void CCliLauncherFX::PlayMuzzleFX()
{
    // Callers: CCliLauncherFX::TryFire and both FireDirect.
    CELauncher* const launch = LaunchEquip();

    // Zero when the launcher or its archetype is null.
    Archetype::CCliLauncherArchetype* const companion = GunCompanionFX(launch);

    // The barrel position is taken before the launcher is tested.
    Vector const barrelWs = launch->GetBarrelPosWS(0);
    if (launch == nullptr || launch->IsDestroyed() || companion == nullptr)
        return;

    // The use-animation, when there is one.
    if (m_AnimJointIndex.Value != -1)
    {
        DALib::g_Anim->EvalPlayback(
            (unsigned long)m_AnimJointIndex.Value, 0, 0.0f, 1.0f, nullptr,
            AsOpaqueDword(1.0f), AsOpaqueDword(1.0f), nullptr);
        AnimDB::Add(m_AnimJointIndex.Value);
    }

    // From the cockpit camera, on the player's own ship: a muzzle light instead of a particle.
    if (IsFirstPersonCameraCurrent() && ResolvePlayerShipObject() == launch->GetOwner())
    {
        if (companion->LightAnimLength == 0)
            return;

        Light::CAnimationArch* const anim = GameLightFindAnimByName(companion->LightAnim);
        if (anim == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: light animation (%s) is not defined\n",
                  g_CliLauncherCpp, 0x140, companion->LightAnim);
            return;
        }

        // A white point light at the barrel with the flash radius.
        Vector pos3;
        pos3 = barrelWs;
        unsigned char const rgba[4] = {0xff, 0xff, 0xff, 0xff};
        CGameLight* const light = CGameLight::CreatePoint(&pos3, rgba, companion->FlashRadius);
        if (light == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Light creation for gun failed: %s\n",
                  g_CliLauncherCpp, 0x13b, launch->EquipArch()->Nickname.GetString());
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

    if (companion->FlashParticle.IsEmpty())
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

    // No first barrel (a launcher model without the HpFire01 hardpoint, which CELauncher::Connect
    // logs) or no engine part -> done.
    CELauncher::Barrel const* const barrel = launch->GetBarrelInfo(0);
    if (barrel == nullptr || barrel->EngineIndex == -1)
        return;

    // Start logs and refuses a null arch. The effect pool falls back to malloc when its free list
    // is empty.
    EffectArch* const effectArch = FindEffectArch(&companion->FlashParticle.ID);
    CParticleEffect* const effect = ParticleEffectCreate();
    m_MuzzleEffect = effect;

    // The barrel's frame as the local transform, on the barrel's part.
    Transform barrelXform;
    barrelXform.rotation = barrel->Orient;
    barrelXform.translation = barrel->Position;
    effect->Attach(m_Host, barrel->EngineIndex, &barrelXform);

    if (effect->Start(effectArch) == 0)
    {
        effect->Release();
        m_MuzzleEffect = nullptr;
    }
}

// Retail: 0x0052ca50
FLauncherAnimHandle::~FLauncherAnimHandle()
{
    // Reached from the constructor and destructor unwinding, and repeated at the end of
    // ~CCliLauncherFX.
    if (Value == -1)
        return;

    DALib::g_Anim->StopPlayback((unsigned long)Value);
    DALib::g_Anim->DestroyScript(reinterpret_cast<void*>(
        (uintptr_t)(unsigned long)Value));
    Value = -1;
}

FLauncherEffectCompanion::~FLauncherEffectCompanion()
{
    // EffectCompanion::Clear, reached from the constructor and destructor unwinding, and a
    // second time at the end of ~CCliLauncherFX.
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
    m_AnimJointIndex.Value = -1;
    m_Companion.EffectArchetype = nullptr;
    m_Companion.Sound = nullptr;
    m_Companion.Effect = nullptr;
    m_Companion.Light = nullptr;
}

// Helpers local to this file.
namespace
{
    // The NN voice lines the launcher family's notifies queue when the player's own equipment
    // is destroyed.
    unsigned const MINE_DROPPER_DESTROYED_ID = CreateID("mine_dropper_destroyed");
    unsigned const CM_DROPPER_DESTROYED_ID =
        CreateID("countermeasure_dropper_destroyed");
    unsigned const GUN_DESTROYED_ID = CreateID("gun_destroyed");
    unsigned const LAUNCHER_DESTROYED_ID = CreateID("launcher_destroyed");
    unsigned const TURRET_DESTROYED_ID = CreateID("turret_destroyed");

    // The block every family notify opens its EQUIP_DESTROYING arm with: the host is the
    // player's (a pointer compare), not reaped, and its CSimple (CLASS_EQ_OBJ, else null;
    // GetHitPts is called on it regardless) still has hit points strictly above 0 (NaN fails).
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

    // The companion "still running" test the launcher Update makes twice: a live particle, an
    // active sound, or a light without anim keys.
    bool LauncherCompanionAlive(EffectCompanion const* companion)
    {
        CEffectBase const* const effect = companion->Effect;
        if (effect != nullptr && (effect->EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
            return true;
        ISoundSource* const sound = companion->Sound;
        if (sound != nullptr && sound->IsActive() != 0)
            return true;
        CGameLight const* const light = companion->Light;
        return light != nullptr && light->GetAnim().Keys == nullptr;
    }
} // namespace

// Retail: 0x0052caa0
CCliLauncherFX::~CCliLauncherFX()
{
    // The CClientEquip part (disconnect, separation explosion) is ~CClientEquip, which runs
    // after this body.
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
    AnimDB::Rem(m_AnimJointIndex.Value);
    if (m_AnimJointIndex.Value != -1)
    {
        DALib::g_Anim->StopPlayback((unsigned long)m_AnimJointIndex.Value);
        DALib::g_Anim->DestroyScript(reinterpret_cast<void*>(
            (uintptr_t)(unsigned long)m_AnimJointIndex.Value));
        m_AnimJointIndex.Value = -1;
    }
    // The multi_sparks02 arch.
    if (m_DefaultEffectArch != nullptr)
        m_DefaultEffectArch->Release();
    // The companion released by hand; the member destructors then run (the companion's
    // second pass finds it empty, the animation handle's finds -1).
    m_Companion.Clear();
}

void CCliLauncherFX::DropOnDestroying()
{
    // AnimDB::Rem is called even with a -1 handle.
    AnimDB::Rem(m_AnimJointIndex.Value);
    if (m_AnimJointIndex.Value != -1)
    {
        DALib::g_Anim->StopPlayback((unsigned long)m_AnimJointIndex.Value);
        DALib::g_Anim->DestroyScript(reinterpret_cast<void*>(
            (uintptr_t)(unsigned long)m_AnimJointIndex.Value));
        m_AnimJointIndex.Value = -1;
    }
    m_Host->RemoveEffect(&m_Companion);
    if (m_MuzzleEffect == nullptr)
        return;

    CEffectBase* const effect = m_MuzzleEffect;
    effect->Kill();
    effect->Release();
    m_MuzzleEffect = nullptr;
}

// Retail: 0x0052ccb0
void CCliLauncherFX::Notify(Event code, void* param)
{
    if (code == EQUIP_DESTROYING)
        DropOnDestroying();
    CClientEquip::Notify(code, param);
}

// Retail: 0x0052cd40
bool CCliLauncherFX::Update(float dt)
{
    // The spark arm needs a connected, disabled launcher.
    if (!SinglePlayer() && m_Equip != nullptr)
    {
        CELauncher* const launch = LaunchEquip();
        if (launch->IsConnected() && launch->IsDisabled())
        {
            // Nothing while the companion still runs.
            if (!LauncherCompanionAlive(&m_Companion))
            {
                IDString sparksID;
                sparksID.ID = CreateID("multi_sparks02");
                Transform const local = IdentityTransform();
                long const part = static_cast<CAttachedEquip*>(launch)->GetRootIndex();
                // One-shot effect into the companion.
                if (!sparksID.IsEmpty())
                {
                    CliCreateEffectOneShot(FindEffectArch(&sparksID.ID), m_Host,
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

// Retail: 0x0052d5c0
void CCliMineDropperFX::Notify(Event code, void* param)
{
    // EQUIP_DESTROYING: the player's live ship queues "mine_dropper_destroyed", then the
    // shared drop.
    if (code == EQUIP_DESTROYING)
    {
        if (IsLivePlayerHost(m_Host))
            NNVoiceEnqueue(MINE_DROPPER_DESTROYED_ID, 0);
        DropOnDestroying();
    }
    CClientEquip::Notify(code, param);
}

// Retail: 0x0052d700
void CCliCmDropperFX::Notify(Event code, void* param)
{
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

// Retail: 0x0052da00
void CCliGunFX::Notify(Event code, void* param)
{
    if (code == EQUIP_DESTROYING)
    {
        // "turret_destroyed" for an auto_turret gun, else "launcher_destroyed" for a seeking
        // munition, else "gun_destroyed".
        if (IsLivePlayerHost(m_Host))
        {
            CEGun const* const gun = static_cast<CEGun const*>(m_Equip);
            unsigned msgID = 0;
            if (gun->GunArch()->AutoTurret)
                msgID = TURRET_DESTROYED_ID;
            else if (gun->MunitionArch()->Seeker != 0)
                msgID = LAUNCHER_DESTROYED_ID;
            else
                msgID = GUN_DESTROYED_ID;
            NNVoiceEnqueue(msgID, 0);
        }

        // The turret voice stopped and re-posed on no attachment.
        ISoundSource* const voice = TurretVoice;
        if (voice != nullptr)
        {
            voice->Stop();
            Transform const identity = IdentityTransform();
            voice->SetPose(-1, &identity);
        }
        // With a voice, the gun companion's turret sound archetype is unloaded.
        if (TurretVoice != nullptr)
        {
            IDString const* const motionSound =
                &static_cast<Archetype::CCliGunArchetype const*>(m_Equip->EquipArch()->Companion)->GetTurretSound();
            if (!motionSound->IsEmpty())
                UnloadClientSoundArch(motionSound);
        }
        DropOnDestroying();
    }
    CClientEquip::Notify(code, param);
}

// Retail: 0x0052dbf0
bool CCliGunFX::Update(float dt)
{
    if (m_Equip != nullptr && TurretVoice != nullptr)
    {
        CEGun const* const gun = static_cast<CEGun const*>(m_Equip);
        if (gun->IsJointInMotion())
        {
            // The voice (tested again) starts the companion's turret sound.
            ISoundSource* const voice = TurretVoice;
            if (voice != nullptr)
            {
                IDString const* const motionSound =
                    &static_cast<Archetype::CCliGunArchetype const*>(m_Equip->EquipArch()->Companion)->GetTurretSound();
                voice->Start(LookupClientSoundArch(motionSound), 0);
            }
        }
        else if (!gun->IsJointInMotion())
        {
            // IsJointInMotion is asked again, as in the original; at rest the voice is stopped
            // and re-posed.
            ISoundSource* const voice = TurretVoice;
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
    unsigned const MULTI_SPARKS02_ID = CreateID("multi_sparks02");

} // namespace

// The original constructor's work after the object's allocation; the default constructor
// has already cleared the members and set the animation handle to -1.
// Retail: 0x0052c830
void CCliLauncherFX::Fill(CEquip* equip, CClientGameobj* host)
{
    // Connect, separation explosion.
    BaseFill(equip, host);

    // A non-empty use_animation (no null test of the arch) plays on the equipment's root into
    // m_AnimJointIndex.
    CELauncher* const launch = LaunchEquip();
    Archetype::CLauncherArchetype const* const launchArch =
        static_cast<Archetype::CLauncherArchetype const*>(launch->EquipArch());
    char const* const useAnimation = launchArch->UseAnimation.Value;
    if (useAnimation[0] != '\0')
    {
        int const scriptIndex = launchArch->AnimIndex;
        long const rootIndex = launch->GetRootIndex();
        m_AnimJointIndex.Value = (int)DALib::g_Anim->PlayScript(
            AsOpaqueDword(scriptIndex), rootIndex,
            useAnimation, nullptr, nullptr);
    }

    // The launcher companion's dry_fire_sound into m_DryFireSoundArch, acquired when found.
    // The original's companion accessor null-tests the equipment and its arch, but both were
    // already dereferenced above.
    Archetype::CCliLauncherArchetype const* const launcherComp =
        static_cast<Archetype::CCliLauncherArchetype const*>(launch->EquipArch()->Companion);
    IDString const* const dryFireSound = &launcherComp->DryFireSound;
    if (!dryFireSound->IsEmpty())
    {
        m_DryFireSoundArch = LookupClientSoundArch(dryFireSound);
        if (m_DryFireSoundArch != nullptr)
            AcquireClientSoundArch(m_DryFireSoundArch);
    }

    // The munition companion's one_shot_sound the same way into m_OneShotSoundArch. The
    // munition and its companion are not tested.
    Archetype::CEquipmentArchetype* const munition = launch->GetProjectile();
    Archetype::CCliProjArchetype const* const munitionComp =
        static_cast<Archetype::CCliProjArchetype const*>(munition->Companion);
    IDString const* const oneShotSound = &munitionComp->GetOneShotSound();
    if (!oneShotSound->IsEmpty())
    {
        m_OneShotSoundArch = LookupClientSoundArch(oneShotSound);
        if (m_OneShotSoundArch != nullptr)
            AcquireClientSoundArch(m_OneShotSoundArch);
    }

    // Its const_effect into m_ConstEffectArch, referenced when found, else an FDUMP.
    IDString const* const constEffect = &munitionComp->GetConstEffect();
    if (!constEffect->IsEmpty())
    {
        m_ConstEffectArch = FindEffectArch(&constEffect->ID);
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
                  munition->Nickname.GetString(), constEffect->GetString());
        }
    }

    // The munition's explosion_arch into m_MunitionExplosion, referenced when found.
    if (!munition->ExplosionArch.IsEmpty())
    {
        m_MunitionExplosion = Archetype::GetExplosion(munition->ExplosionArch);
        if (m_MunitionExplosion != nullptr)
            ExplosionArchAddRef(m_MunitionExplosion);
    }

    // multi_sparks02 into m_DefaultEffectArch, referenced when found.
    m_DefaultEffectArch = FindEffectArch(&MULTI_SPARKS02_ID);
    if (m_DefaultEffectArch != nullptr)
        m_DefaultEffectArch->AddRef(1);
}

// Retail: 0x0052d570
CCliLauncherFX* CliMineEquipFXConstruct(CEquip* equip, CClientGameobj* host)
{
    CCliLauncherFX* wrapper = new CCliMineDropperFX();
    wrapper->Fill(equip, host);
    return wrapper;
}

// Retail: 0x0052d6e0
CCliLauncherFX* CliCmEquipFXConstruct(CEquip* equip, CClientGameobj* host)
{
    CCliLauncherFX* wrapper = new CCliCmDropperFX();
    wrapper->Fill(equip, host);
    return wrapper;
}

// Retail: 0x0052d880
CCliLauncherFX* CliGunEquipFXConstruct(CEquip* equip, CClientGameobj* host)
{
    CCliGunFX* const wrapper = new CCliGunFX();
    wrapper->Fill(equip, host);
    wrapper->TurretVoice = nullptr;
    // The gun companion's turret sound (companion not tested) must be non-empty and
    // DALib::g_Sound live.
    IDString const* const turretSound =
        &static_cast<Archetype::CCliGunArchetype const*>(wrapper->GetEquip()->EquipArch()->Companion)->GetTurretSound();
    if (turretSound->IsEmpty() || DALib::g_Sound == nullptr)
        return wrapper;

    // Look up and Acquire; the result is not read.
    PreloadClientSoundArch(turretSound);
    // A Source3D, not tested afterwards.
    wrapper->TurretVoice = CreateClientSoundSource3D();
    // Looping, posed on the equipment's root with an identity frame.
    wrapper->TurretVoice->SetLooping(1);
    long const rootIndex = wrapper->LaunchEquip()->GetRootIndex();
    Transform const identity = IdentityTransform();
    wrapper->TurretVoice->SetPose((int)rootIndex,
                                  &identity);
    return wrapper;
}

