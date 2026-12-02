// Client side of the launcher-family equipment: guns, mine droppers and countermeasure droppers,
// the effect companion lists a game object keeps, and the beam game object's effect activation.
//
// The classes are declared in cli_launcher.h. CCliLauncherFX::FireProjectiles and its
// siblings play the muzzle effect, light, sound and animation when a launcher fires.
//
// Retail: freelancer.exe, Client\Space\CliLauncher.cpp.

#include "Space/Effects/cli_launcher.h"

// Before anything that could instantiate std::vector<unsigned short>: Common.dll exports that
// instantiation (extern template in common_fuses.h); CliShipFireWeapons' shot-id vector must
// import it, not define its members here (LNK2005 against Common.lib otherwise).
#include "common_fuses.h"

#include "Space/client_gameobj.h"
#include "Space/client_objdb.h"
#include "Space/Effects/effect_base.h"          // EffectAlloc (FUN_004f79a0)
#include "Space/Effects/effect_vertex_batch.h"
#include "Common/client_cliobj.h"
#include "Common/Graphics/engine_light.h"
#include "Core/globals.h"
#include "Interface/event_handler.h"
#include "Common/Audio/sound_arch.h"
#include "NeuroNet/nn_messaging.h"         // NNVoiceEnqueue (FUN_00489e80) -- launcher-family notifies
#include "Space/Effects/particle_effect.h"
#include "Space/player_behavior.h"
#include "Space/player_spawn.h"
#include "Network/server_connect.h"
#include "Space/Cameras/space_camera.h"
#include "Space/Environment/star_sys.h"             // StarSysNoteTargetChange (FUN_005532d0) -- launcher fire
#include "Core/player_state.h" // FUN_004c45d0 / FUN_004c4320 -- launcher ammo
#include "Common/Graphics/vis_effect_arch.h"

#include "DALib.h"
#include "dacom.h"
#include "common_archetype.h"
#include "common_csys.h"
#include "common_iface.h"
#include "common_misc.h"
#include "common_animdb.h"
#include "server_pub.h"        // IServer (DAT_0067ecd0) -- CliShipActivateEquip
#include "server_types.h"
#include "engine/engbase.h"
#include "soundmanager.h"

#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <vector>

namespace
{
    constexpr float PROGRESS_LENGTH_PAD = 7.5f; // DAT_005d9e0c
    constexpr float PROGRESS_FALLBACK = 50.0f; // DAT_005d440c

    // Each retail translation unit keeps its own lazily filled CI3DMathEngine cache.
    // CClientBeamGameobj::ActivateEffects reads IClientS.cpp's, DAT_00678a28 (no other reference);
    // CliExplosionAttachLocalXform shares the game light unit's DAT_006789c0 (g_GameLightMath,
    // engine_light.h).
    CI3DMathEngine* g_BeamActivateMath = nullptr; // DAT_00678a28

    // .rdata 0x005dd484, the FDUMP file argument.
    char const g_CliLauncherCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\CliLauncher.cpp";

    void MatrixStore9(Matrix* dst, float a0, float a1, float a2, float a3, float a4, float a5,
                      float a6, float a7, float a8)
    {
        dst->e[0][0] = a0;
        dst->e[0][1] = a1;
        dst->e[0][2] = a2;
        dst->e[1][0] = a3;
        dst->e[1][1] = a4;
        dst->e[1][2] = a5;
        dst->e[2][0] = a6;
        dst->e[2][1] = a7;
        dst->e[2][2] = a8;
    }

    void MatrixCopyFromCommon(Matrix* dst, Matrix const& src)
    {
        for (int row = 0; row < 3; ++row)
        {
            for (int col = 0; col < 3; ++col)
                dst->e[row][col] = src.e[row][col];
        }
    }

    void CopyOwnerOrientation(Matrix* out, CObject* ownerObj)
    {
        *out = ownerObj->m_Orientation;
    }

    float OwnerVelocityLength(CObject* ownerObj)
    {
        // Retail: vtable+0x54 GetVelocity.
        Vector vel = ownerObj->GetVelocity();
        return sqrtf(vel.x * vel.x + vel.y * vel.y + vel.z * vel.z);
    }

}

void CBeamEffect::SetProgressFromSpeed(float speed)
{
    BeamEffectArch* arch = this->m_Arch;
    if (arch != nullptr)
    {
        m_ExtendTime =
            (arch->radiusMid + arch->radius1 + PROGRESS_LENGTH_PAD) / speed;
        return;
    }
    m_ExtendTime = PROGRESS_FALLBACK / speed;
}

void CBeamEffect::SetHitFlags(bool hit, bool hitPlayer)
{
    // FUN_004fc8f0: ((arg1 << 1) ^ f) & 2 ^ f, then ((arg2 << 2) ^ that) & 4 ^ that.
    unsigned char flags = m_BeamFlags;
    flags = (unsigned char)(((((hit ? 1u : 0u) << 1) ^ flags) & BEAM_FLAG_HIT) ^ flags);
    flags = (unsigned char)(((((hitPlayer ? 1u : 0u) << 2) ^ flags) & BEAM_FLAG_HIT_PLAYER) ^ flags);
    m_BeamFlags = flags;
}

void CliEffectCompanionInit(EffectCompanion* companion, EffectArch* arch, CEffectBase* particle,
                            ISoundSource* sound, CGameLight* light)
{
    // FUN_005154a0: +0x00 = Arch, +0x04 = Sound (third argument), +0x08 = Particle (second),
    // +0x0c = Light; then AddRef each non-null one.
    companion->sound = sound;
    companion->effectArch = arch;
    companion->effect = particle;
    companion->light = light;
    if (particle != nullptr)
        particle->AddRef();
    if (sound != nullptr)
        sound->AddRef();
    if (light != nullptr)
        light->AddRef();
}

void CliEffectListCopyPayload(EffectCompanion* dstSlots, EffectCompanion const* srcSlots)
{
    // FUN_004fd480: the companion copy constructor run as a placement new. Only the destination
    // is tested (the placement-new null test); the source is read unconditionally.
    if (dstSlots == nullptr)
        return;

    void** dst = reinterpret_cast<void**>(dstSlots);
    void* const* src = reinterpret_cast<void* const*>(srcSlots);
    dst[0] = src[0];
    dst[1] = src[1];
    dst[2] = src[2];
    dst[3] = src[3];

    if (dst[2] != nullptr)
    {
        static_cast<CEffectBase*>(dst[2])->AddRef();
    }
    if (dst[1] != nullptr)
    {
        // The sound's IDAComponent::AddRef; no test of the vtable.
        static_cast<ISoundSource*>(dst[1])->AddRef();
    }
    if (dst[3] != nullptr)
        static_cast<CGameLight*>(dst[3])->AddRef();
}

void CGameLight::SetFreeMotionOffset(float const* offset3)
{
    // FUN_005377a0: Light+0x120, the free-motion velocity FUN_00537860 integrates. No null
    // tests.
    m_VelocityX = offset3[0];
    m_VelocityY = offset3[1];
    m_VelocityZ = offset3[2];
}

void CliEffectListInsert(GameobjEffectListStorage* list, void const* payload)
{
    // FUN_004fcea0, on the list base (+0 allocator byte, +4 head, +8 count). No null tests: the
    // owner's constructor allocates the head (GameobjEffectListStorage).
    int& countRef = list->m_Count;

    EffectListNode* head = list->m_Head;
    EffectListNode* oldPrev = head->prev;
    EffectListNode* node =
        static_cast<EffectListNode*>(::operator new(sizeof(EffectListNode)));
    node->next = head;
    if (oldPrev == nullptr)
        oldPrev = node;
    node->prev = oldPrev;
    head->prev = node;
    node->prev->next = node;

    CliEffectListCopyPayload(&node->companion, static_cast<EffectCompanion const*>(payload));
    countRef = countRef + 1;
}

void CliEffectCompanionClear(EffectCompanion* companion)
{
    // FUN_00502d90. No test of the companion pointer; every caller passes an embedded member.
    if (companion->effect != nullptr)
    {
        companion->effect->Release();
        companion->effect = nullptr;
    }
    if (companion->sound != nullptr)
    {
        ISoundSource* const sound = companion->sound;
        sound->Release();
        companion->sound = nullptr;
    }
    if (companion->light != nullptr)
    {
        companion->light->Release();
        companion->light = nullptr;
    }
    companion->effectArch = nullptr;
}

void CliEffectCompanionArmStop(EffectCompanion* companion)
{
    // Prelude shared by FUN_004fcef0 / FUN_005139d0 / FUN_005137c0 before clear; the
    // JumpShipEffect dtor FUN_00503a80 inlines it three times. No copy tests the companion
    // pointer itself.
    // The effect's own slot 1 (dispatched): the slot holds a particle, a beam or a
    // CliEquipLight, whose slot 1 is FUN_004f7bd0 (CEffectBase::Kill).
    if (companion->effect != nullptr)
    {
        companion->effect->Kill();
    }
    if (companion->sound != nullptr)
    {
        ISoundSource* const sound = companion->sound;
        float ident[12];
        ident[0] = 1.0f;
        ident[1] = 0.0f;
        ident[2] = 0.0f;
        ident[3] = 0.0f;
        ident[4] = 1.0f;
        ident[5] = 0.0f;
        ident[6] = 0.0f;
        ident[7] = 0.0f;
        ident[8] = 1.0f;
        ident[9] = 0.0f;
        ident[10] = 0.0f;
        ident[11] = 0.0f;
        sound->SetPose(-1, reinterpret_cast<const Transform*>(ident));
        companion->sound->Stop();
    }
    // FUN_005379b0, then the light's own vtable slot 2 -- FUN_005376f0 on a GameLight and on the
    // CliEquipLight table PTR_FUN_005da424 alike, but dispatched.
    if (companion->light != nullptr)
    {
        CGameLight* const light = companion->light;
        light->AnimDetach();
        GameLightVirtualDisable(companion->light);
    }
}

unsigned char CliEffectListRemove(GameobjEffectListStorage* list, EffectCompanion* payload)
{
    // FUN_004fcef0 (list base, companion). No test of the list, its head or the companion. The
    // node is not unlinked.
    EffectListNode* const head = list->m_Head;

    for (EffectListNode* cursor = head->next; cursor != head; cursor = cursor->next)
    {
        if (cursor->companion.effect != payload->effect || cursor->companion.sound != payload->sound ||
            cursor->companion.light != payload->light)
            continue;

        // Clear node-owned copies first.
        EffectCompanion nodeSlots = {cursor->companion.effectArch, cursor->companion.sound,
                                      cursor->companion.effect, cursor->companion.light};
        if (nodeSlots.effect != nullptr)
        {
            nodeSlots.effect->Release();
            cursor->companion.effect = nullptr;
        }
        if (nodeSlots.sound != nullptr)
        {
            nodeSlots.sound->Release();
            cursor->companion.sound = nullptr;
        }
        if (nodeSlots.light != nullptr)
        {
            nodeSlots.light->Release();
            cursor->companion.light = nullptr;
        }
        cursor->companion.effectArch = nullptr;

        CliEffectCompanionArmStop(payload);
        CliEffectCompanionClear(payload);
        return 1;
    }
    return 0;
}

void CliEffectListClear(GameobjEffectListStorage* list, int effectType)
{
    // FUN_004fd0d0. No null tests: the owner's ctor allocates the head.
    EffectListNode* const head = list->m_Head;
    int& countRef = list->m_Count;

    // Pass 1. With a filter (EffectType != 0), a node whose slot 0 is null or whose arch has
    // another EffectType is skipped. Every other node is stopped and released (both sequences
    // inlined in retail).
    for (EffectListNode* node = head->next; node != head; node = node->next)
    {
        if (effectType != 0)
        {
            if (node->companion.effectArch == nullptr ||
                node->companion.effectArch->m_EffectType != effectType)
                continue;
        }
        CliEffectCompanionArmStop(&node->companion);
        CliEffectCompanionClear(&node->companion);
    }

    // Pass 2: erase every node, filtered or not (the clear is a no-op for those pass 1 cleared).
    EffectListNode* node = head->next;
    while (node != head)
    {
        EffectListNode* const next = node->next;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        CliEffectCompanionClear(&node->companion);
        ::operator delete(node);
        countRef = countRef - 1;
        node = next;
    }
}

namespace
{
    // FUN_004fd420: a new 0x18 node linked in before Where, the payload copied in with its
    // references taken, ++count. A node with a null Prev links to itself.
    EffectListNode* EffectListInsertBefore(GameobjEffectListStorage* list, EffectListNode* where,
                                            EffectCompanion const* payload)
    {
        int& countRef = list->m_Count;
        EffectListNode* const node =
            static_cast<EffectListNode*>(::operator new(sizeof(EffectListNode)));
        node->next = where;
        EffectListNode* prev = where->prev;
        if (prev == nullptr)
            prev = node;
        node->prev = prev;
        where->prev = node;
        node->prev->next = node;
        CliEffectListCopyPayload(&node->companion, payload);
        countRef = countRef + 1;
        return node;
    }
}

void CliEffectListDetachPart(GameobjEffectListStorage* list, long partIndex, CClientGameobj* newOwner)
{
    // FUN_004fd230 (on the list). Every effect node attached to PartIndex or
    // one of its descendants leaves this list: with NewOwner, one that is still alive moves to
    // the end of NewOwner's list; everything else is stopped and released.
    EffectListNode* const* const headSlot = &list->m_Head;
    int& countRef = list->m_Count;

    EffectListNode* next = (*headSlot)->next;
    while (next != *headSlot)
    {
        EffectListNode* const node = next;
        next = node->next;
        EffectCompanion* const companion = &node->companion;
        CEffectBase* const particle = companion->effect;
        ISoundSource* const sound = companion->sound;

        // The node's engine instance: the particle's (+0x40), else the sound's attach handle
        // (slot 39). A node with neither, or with instance -1, stays. Retail (0x004fd27f) reads
        // the particle's +0x40 through null for a node that holds only a light and faults; the
        // port leaves such a node where it is, as one with nothing.
        long instIndex = 0;
        if (particle != nullptr)
            instIndex = particle->m_EngineIndex;
        else if (sound != nullptr)
            instIndex = sound->GetAttachHandle();
        else
            continue;
        if (instIndex == -1)
            continue;

        if (!IsDescendant(partIndex, instIndex))
            continue;

        bool moved = false;
        if (newOwner != nullptr)
        {
            // Still alive: a particle without the dead bit (m_EffectFlags & 2), else an active sound,
            // else a light with no animation keys (+0xd4).
            bool alive = false;
            if (particle != nullptr && (particle->m_EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
                alive = true;
            else if (sound != nullptr && sound->IsActive() != 0)
                alive = true;
            else if (companion->light != nullptr &&
                     companion->light->m_Anim.m_Keys == nullptr)
                alive = true;

            if (alive)
            {
                // At the end of NewOwner's list, then the particle's owner watcher.
                EffectListInsertBefore(&newOwner->m_EffectList, newOwner->m_EffectList.m_Head, companion);
                if (particle != nullptr)
                    particle->SetOwner(newOwner);
                moved = true;
            }
        }

        if (!moved)
        {
            CliEffectCompanionArmStop(companion);
            CliEffectCompanionClear(companion);
        }

        // Unlink; the clear drops this node's references after a move.
        node->prev->next = node->next;
        node->next->prev = node->prev;
        CliEffectCompanionClear(companion);
        ::operator delete(node);
        countRef = countRef - 1;
    }
}

void CliExplosionAttachLocalXform(CGameLight* explosionFX, int engineIndex, Transform const* localXform)
{
    // FUN_005377c0 (on the game light). No null test inside: all eight retail call sites test
    // the light first.
    explosionFX->m_EngineIndex = engineIndex;
    explosionFX->m_LocalXform = *localXform;

    const float* const instRaw = (const float*)
        DALib::g_Engine->GetInstanceTransform(engineIndex);

    // DAT_006789c0.
    if (g_GameLightMath == nullptr)
        g_GameLightMath = Acquire3DMathEngine();

    Transform world;
    g_GameLightMath->MulTransform(world, *reinterpret_cast<Transform const*>(instRaw),
                                  explosionFX->m_LocalXform);

    // Copied to a second local first, as retail does (FUN_00410fe0).
    Transform const copy = world;
    EngineLightSetTransform(explosionFX, &copy.rotation.e[0][0],
                            &copy.translation);

    // The free-motion velocity = 0.
    explosionFX->m_VelocityX = 0.0f;
    explosionFX->m_VelocityY = 0.0f;
    explosionFX->m_VelocityZ = 0.0f;
}

void CClientBeamGameobj::ActivateEffects(Vector const* lookDir, unsigned char useLookDir)
{
    // FUN_0053f340 (on the Beam gameobj). The class & 7 object's archetype companion (no null
    // test on the object); a null companion goes straight to Projectile's slot 92.
    Archetype::ICliObj* const companion = ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->m_Archetype->m_Companion;
    if (companion != nullptr)
    {
        Transform localXform;
        if (useLookDir == 0)
        {
            MatrixSetIdentity(localXform.rotation);
        }
        else
        {
            // transpose(CBeam orientation, class & 0x67, no null test) x LookMatrix(*LookDir).
            Matrix const look = LookMatrix(*lookDir);
            Matrix ownerOri;
            CopyOwnerOrientation(&ownerOri, ObjectCast<CObject>(m_Object, CObject::CLASS_BEAM));
            Matrix ownerT;
            MatrixStore9(&ownerT, ownerOri.e[0][0], ownerOri.e[1][0], ownerOri.e[2][0],
                         ownerOri.e[0][1], ownerOri.e[1][1], ownerOri.e[2][1], ownerOri.e[0][2],
                         ownerOri.e[1][2], ownerOri.e[2][2]);
            Matrix lookM;
            MatrixCopyFromCommon(&lookM, look);
            if (g_BeamActivateMath == nullptr)
                g_BeamActivateMath = Acquire3DMathEngine();
            Matrix combined;
            g_BeamActivateMath->MulMatrix(combined, ownerT, lookM);
            localXform.rotation = combined;
        }
        localXform.translation = {0.0f, 0.0f, 0.0f};

        // The companion's +0x58 const_effect; empty -> slot 92 only.
        IDString const* const constEffect = Archetype::CliProjConstEffect(companion);
        if (!constEffect->IsEmpty())
        {
            // No null test on the found arch.
            EffectArch* const effectArch = FindEffectArch(&constEffect->m_ID);
            if (effectArch->m_VisBeam != nullptr && effectArch->m_VisBeam->nickname[0] != '\0')
            {
                void* const mem = EffectAlloc(0x84);
                CBeamEffect* beam = nullptr;
                if (mem != nullptr)
                    beam = ::new (mem) CBeamEffect(0);
                m_BeamAlloc = beam;
                // m_BeamFlags bit 3 = bUseLookDir; no null test on the allocation.
                beam->m_BeamFlags = (unsigned char)(
                    (((useLookDir << 3) ^ beam->m_BeamFlags) & BEAM_FLAG_USE_LOOK_DIR) ^ beam->m_BeamFlags);
                this->m_Companion.effect = m_BeamAlloc;
                m_BeamAlloc->AddRef();
            }

            int const engineIndex = (int)GetIndex();
            CBeamEffect* const liveBeam = static_cast<CBeamEffect*>(this->m_Companion.effect);
            if (liveBeam != nullptr)
                liveBeam->Attach(this, engineIndex, &localXform);
            ISoundSource* const sound = this->m_Companion.sound;
            if (sound != nullptr)
                sound->SetPose(engineIndex, &localXform);
            if (this->m_Companion.light != nullptr)
                CliExplosionAttachLocalXform(this->m_Companion.light, engineIndex, &localXform);

            // Start the beam; on success its progress from the CBeam's speed (class & 0x67, no
            // null test); on failure release it and clear Companion.Effect.
            if (this->m_Companion.effect != nullptr)
            {
                CBeamEffect* const startBeam = static_cast<CBeamEffect*>(this->m_Companion.effect);
                if (startBeam->CBeamEffect::Start(effectArch) != 0)
                {
                    float const speed = OwnerVelocityLength(ObjectCast<CObject>(m_Object, CObject::CLASS_BEAM));
                    m_BeamAlloc->SetProgressFromSpeed(speed);
                }
                else
                {
                    startBeam->Release();
                    this->m_Companion.effect = nullptr;
                }
            }

            CliEffectListInsert(&m_EffectList, &this->m_Companion);
        }
    }

    // Projectile's slot 92 FUN_005426e0, called directly.
    CClientProjectileGameobj::PostCreateInit();
}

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

        Archetype::CEquipmentArchetype* const projArch = launch->m_Projectile;
        projArch->Load();
        beam->Create(projArch);
        projArch->Release();

        // The CBeam (class & 0x67) is initialised with the barrel's position, orientation and
        // velocity and the owner's CSimple id.
        CProjectile* const beamObj = ObjectCast<CProjectile>(beam->m_Object, CObject::CLASS_BEAM);
        CProjectile::CreateParms parms;
        parms.id = 0;
        parms.objDB = GetClientObjDB();
        parms.ownerPlayer = GetPlayerConnectionID();
        parms.pos = info.pos;
        parms.orient = info.orient;
        parms.velocity = info.velocity;
        parms.ownerID = static_cast<CSimple*>(launch->m_Owner)->m_ID;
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
                static_cast<Archetype::CProjectileArchetype const*>(launch->m_Projectile);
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
    CObject* const object = m_Host->m_Object;
    if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE))
        owner = static_cast<CSimple*>(object)->m_OwnerPlayer;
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

namespace
{
    CEqObj* ResolveEqObjFromHost(CClientEquippedObj* host)
    {
        if (host == nullptr || host->m_Object == nullptr)
            return nullptr;
        CObject* obj = host->m_Object;
        if (!IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            return nullptr;
        return static_cast<CEqObj*>(obj);
    }

    // DAT_00675540 -- the fire dispatcher's 3DMathEngine, acquired on first use.
    CI3DMathEngine* g_FireLeadMath = nullptr;

    CObject* ResolvePlayerShipObject()
    {
        IObjRW* const playerRw = GetPlayerObjRW();
        if (playerRw == nullptr || playerRw == reinterpret_cast<IObjRW*>((intptr_t)(-0xc)))
            return nullptr;
        CObject* nested = static_cast<IObjInspectImpl*>(playerRw)->m_Object;
        if (nested == nullptr ||
            (!IsObjectClass(nested, CObject::CLASS_SHIP)))
            return nullptr;
        return nested;
    }

    CliGunFXCompanion* GunCompanionFX(CELauncher* launch)
    {
        if (launch == nullptr || launch->m_Arch == nullptr)
            return nullptr;
        Archetype::CRootArchetype* root = launch->m_Arch;
        if (root->m_Companion == nullptr)
            return nullptr;
        return reinterpret_cast<CliGunFXCompanion*>(root->m_Companion);
    }

    unsigned HostObjectID(CClientEquippedObj* host)
    {
        // The host's IObjInspect get_id, nothing else.
        IObjInspect* inspect = host;
        return inspect->GetID();
    }

    unsigned TargetObjectID(IObjRW* target)
    {
        if (target == nullptr)
            return 0;
        return target->GetID();
    }

    void InvokeServerSetTarget(SetTargetInfo const& info)
    {
        // DAT_0067ecd0 vt+0x10 -- IServer::SetTarget(DAT_00673344, &info), no tests.
        GetLocalServerInterface()->SetTarget(GetPlayerConnectionID(), info);
    }
} // namespace

    // LAB_005468e0 — CShip Host+4 vt+0x48 (target, sub, player). Public: the Ship
    // gameobj's IObjAffect set_target (client_gameobj.cpp) forwards here.
    int CliShipSetTarget(IObjAffect* adjustorThis, IObjRW* target, unsigned short subID, int playerID)
    {
        // Nothing is null-tested except the CShip narrowing's own chain, whose result is used
        // untested.
        int const localID = (int)GetPlayerConnectionID(); // FUN_0054bb00
        unsigned char local = 0;
        if (playerID == -1 || playerID == localID)
            local = 1;

        CClientEquippedObj* host =
            static_cast<CClientEquippedObj*>(adjustorThis);
        CEqObj* eqObj = ResolveEqObjFromHost(host);
        CShip* ship = nullptr;
        if (eqObj != nullptr &&
            IsObjectClass(eqObj, CObject::CLASS_SHIP))
            ship = static_cast<CShip*>(eqObj);

        unsigned short effectiveSub = subID;
        if (local != 0)
        {
            if (target != nullptr)
                HUDPostCommand(0xcc, 0);
            IObjRW* current = ship->GetTarget();
            if (current != target)
                effectiveSub = SUBOBJ_ID_NONE;
        }

        if (SinglePlayer() && local == 0)
            return 0;

        // get_sub_target is only asked when the target is unchanged.
        if (ship->GetTarget() == target && ship->GetSubTarget() == effectiveSub)
            return 0;

        ship->SetTarget(target);
        ship->SetSubTarget(effectiveSub);

        if (local == 0)
            return 0;

        SetTargetInfo info;
        std::memset(&info, 0, sizeof(info));
        info.objectID = HostObjectID(host);
        info.subObjID = SUBOBJ_ID_NONE;
        info.targetObjectID = TargetObjectID(target);
        info.targetSubObjID = effectiveSub;
        InvokeServerSetTarget(info);
        return 0;
    }

    // FUN_005351d0 — EquippedObj/CShip Host+4 vt+0x44 (hp*, target, sub, player).
    int CliEquippedObjSetGunTarget(IObjAffect* adjustorThis, unsigned short const* hardpointID,
                                   IObjRW* target, unsigned short subID, int playerID)
    {
        // Neither the adjustor nor the hardpoint pointer is tested; FindByID runs on the class
        // & 0x103 narrowing's result untested.
        int const localID = (int)GetPlayerConnectionID(); // FUN_0054bb00
        unsigned char local = 0;
        if (playerID == -1 || playerID == localID)
            local = 1;

        if (SinglePlayer() && local == 0)
            return 0;

        CClientEquippedObj* const owner =
            static_cast<CClientEquippedObj*>(adjustorThis);
        CObject* const obj0 = owner->m_Object;
        CEqObj* const eqObj = ObjectCast<CEqObj>(obj0, CObject::CLASS_EQ_OBJ);

        CEquip* equip = eqObj->m_EquipManager.FindByID(*hardpointID);
        if (equip == nullptr || equip->IsDestroyed())
            return (int)0xfffffffe;

        CEGun* gun = CEGun::Cast(equip);
        if (gun == nullptr)
            return (int)0xfffffffd;

        CSimple* targetSimple = nullptr;
        if (target != nullptr)
        {
            CObject const* obj = target->Cobject();
            if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SIMPLE))
                targetSimple = const_cast<CSimple*>(static_cast<CSimple const*>(obj));
        }

        bool const changed = gun->SetTarget(targetSimple, subID);
        if (!changed || local == 0)
            return 0;

        CClientEquippedObj* host =
            static_cast<CClientEquippedObj*>(adjustorThis);
        SetTargetInfo info;
        std::memset(&info, 0, sizeof(info));
        info.objectID = HostObjectID(host);
        info.subObjID = *hardpointID;
        info.targetObjectID = TargetObjectID(target);
        info.targetSubObjID = subID;
        InvokeServerSetTarget(info);
        return 0;
    }

void CCliLauncherFX::PlayMuzzleFX()
{
    // FUN_0052cfd0. Callers: the fire slots FUN_0052d410, FUN_0052d510, FUN_0052dd40.
    CELauncher* const launch = LaunchEquip();

    // Zero when the launcher or its archetype is null.
    CliGunFXCompanion* const companion = GunCompanionFX(launch);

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
    if (IsFirstPersonCameraCurrent() && ResolvePlayerShipObject() == launch->m_Owner)
    {
        if (companion->lightAnimLen == 0)
            return;

        Light::CAnimationArch* const anim = GameLightFindAnimByName(companion->lightAnimName);
        if (anim == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: light animation (%s) is not defined\n",
                  g_CliLauncherCpp, 0x140, companion->lightAnimName);
            return;
        }

        // A white point light at the barrel with the flash radius.
        Vector pos3;
        pos3 = barrelWs;
        unsigned char const rgba[4] = {0xff, 0xff, 0xff, 0xff};
        CGameLight* const light = GameLightCreatePoint(&pos3, rgba, companion->flashRadius);
        if (light == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Light creation for gun failed: %s\n",
                  g_CliLauncherCpp, 0x13b, launch->m_Arch->m_Nickname.GetString());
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

    if (companion->oneShotEffect.IsEmpty())
        return;

    // The previous muzzle effect goes.
    if (m_MuzzleEffect != nullptr)
    {
        CParticleEffect* const prior = m_MuzzleEffect;
        prior->CleanupAlchemy();
        prior->CParticleEffect::Kill();
        prior->Release();
        m_MuzzleEffect = nullptr;
    }

    // Barrel info not tested; no engine part -> done.
    CELauncher::Barrel const* const barrel = launch->GetBarrelInfo(0);
    if (barrel->engineIndex == -1)
        return;

    // The arch is not tested; the effect is null when the pool is empty.
    EffectArch* const effectArch = FindEffectArch(&companion->oneShotEffect.m_ID);
    CParticleEffect* const effect = ParticleEffectCreate();
    m_MuzzleEffect = effect;

    // The barrel's frame as the local transform, on the barrel's part.
    Transform barrelXform;
    MatrixCopyFromCommon(&barrelXform.rotation, barrel->orient);
    barrelXform.translation = barrel->position;
    effect->Attach(m_Host, barrel->engineIndex, &barrelXform);

    if (effect->CParticleEffect::Start(effectArch) == 0)
    {
        effect->Release();
        m_MuzzleEffect = nullptr;
    }
}

int CliShipActivateEquip(IObjAffect* adjustorThis, unsigned short const* hardpointID,
                         unsigned char on, int playerID)
{
    // LAB_00535330 -- EquippedObj IObjAffect vt+0x4c, this = the gameobj + 4. Every path
    // returns 0.
    unsigned char local = 1;
    if (playerID != -1)
        local = ((unsigned)playerID == GetPlayerConnectionID()) ? 1 : 0;
    // In single player only local requests go on.
    if (SinglePlayer() && local == 0)
        return 0;

    // The object narrowed by 0x103, null when the narrow fails -- read through below with no
    // test, as retail does.
    CClientGameobj* const self =
        static_cast<CClientGameobj*>(adjustorThis);
    CObject* const obj = self->m_Object;
    CEqObj* const eqObj = ObjectCast<CEqObj>(obj, CObject::CLASS_EQ_OBJ);

    CEquip* const equip = eqObj->m_EquipManager.FindByID(*hardpointID);
    if (equip == nullptr || equip->IsDestroyed())
        return 0;

    // Switching an engine off is refused while the ship strafes or has a thruster on (the
    // object narrowed by 0x503, no null test).
    if (on == 0 && equip->m_Type == (unsigned)EQUIP_TYPE_ENGINE)
    {
        CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);
        if (ship->GetStrafeDir() != 0)
            return 0;
        if (ship->AnyThrustersOn())
            return 0;
    }

    // A byte compare.
    unsigned char const active = equip->IsActive() ? 1 : 0;
    if (active == on)
        return 0;
    equip->Activate(on != 0);

    // A local request goes to the server (no null test). Retail never writes +7; the port
    // zeroes it.
    if (local == 0)
        return 0;

    ActivateEquipInfo info;
    info.objectID = self->GetID();
    info.equipID = *hardpointID;
    info.activate = on != 0;
    info.Pad_0x07 = 0;
    GetLocalServerInterface()->ActivateEquip(GetPlayerConnectionID(),
                                             info);
    return 0;
}

unsigned CliShipFireWeapons(IObjAffect* adjustorThis, unsigned short const* hardpointIDs,
                            unsigned hardpointCount, Vector const* targetPos, int playerID)
{
    // FUN_00534870 (on the IObjAffect sub-object). Every launcher that fired is remembered (at most ten, retail's
    // stack array at +0x84); afterwards the ones sharing a one-shot sound play it once together.
    CClientEquippedObj* const host =
        static_cast<CClientEquippedObj*>(adjustorThis);
    EquipFXListNode* const head = static_cast<EquipFXListNode*>(host->m_EquipFX.head);
    // Retail's inlined CEqObj cast of the host object (class & 0x103); a null result would
    // fault at +0xe4 in CEquipManager::FindByID, and an equipped object's object always is one.
    CEqObj* const ship = static_cast<CEqObj*>(host->m_Object);

    CCliLauncherFX* fired[10];
    unsigned firedCount = 0;

    if (playerID == -1 || playerID == (int)GetPlayerConnectionID())
    {
        // The shot record (id 0, target FLT_MAX x3, empty vector), the host id, the target when
        // one is given; the ids that fire go straight into the record's own vector.
        FireWeaponInfo info;
        info.objectID = host->GetID();
        if (targetPos != nullptr)
            info.targetPos = *targetPos;

        if (hardpointCount != 0)
        {
            // Each requested id -> its CEquip -> the equip-FX wrapper holding it (+0xb8 list); a
            // launcher with a target and no force_gun_ori takes slot 3 and, when it fires, adds
            // the id to the record; otherwise slot 4. No IsActive test on this path.
            for (unsigned i = 0; i < hardpointCount; ++i)
            {
                CEquip* const equip = ship->m_EquipManager.FindByID(hardpointIDs[i]);
                EquipFXListNode* node = head->next;
                while (node != head && node->wrapper->m_Equip != equip)
                    node = node->next;
                if (node == head)
                    continue;
                CCliLauncherFX* const launcher = static_cast<CCliLauncherFX*>(node->wrapper);
                if (launcher == nullptr || launcher->m_Equip == nullptr)
                    continue;
                CELauncher* const launch = CELauncher::Cast(launcher->m_Equip);
                // Retail reads the cast's result untested (005349b7, 005349cb) and calls slot 3 /
                // 4 on any wrapper; a FIREWEAPON from the server takes this branch while the
                // connection id is 0. The port fires launchers only.
                if (launch == nullptr)
                    continue;
                unsigned char firedFlag = 0;
                if (targetPos != nullptr &&
                    !static_cast<Archetype::CProjectileArchetype const*>(launch->m_Projectile)->m_ForceGunOri)
                {
                    firedFlag = launcher->TryFire(targetPos);
                    if (firedFlag != 0)
                        info.hardpoints.insert(info.hardpoints.end(), 1u, hardpointIDs[i]);
                }
                else
                {
                    firedFlag = launcher->FireBarrelAim();
                }
                if (firedFlag != 0 && firedCount < 10)
                {
                    fired[firedCount] = launcher;
                    firedCount = firedCount + 1;
                }
            }
        }
        else
        {
            // No ids: every wrapper whose equipment is an active launcher, the same slot 3 /
            // slot 4 choice, the launcher's own id recorded.
            for (EquipFXListNode* node = head->next; node != head; node = node->next)
            {
                CELauncher* const launch = CELauncher::Cast(node->wrapper->m_Equip);
                if (launch == nullptr || !launch->IsActive())
                    continue;
                CCliLauncherFX* const launcher = static_cast<CCliLauncherFX*>(node->wrapper);
                unsigned char firedFlag = 0;
                if (targetPos != nullptr &&
                    !static_cast<Archetype::CProjectileArchetype const*>(launch->m_Projectile)->m_ForceGunOri)
                {
                    firedFlag = launcher->TryFire(targetPos);
                    if (firedFlag != 0)
                        info.hardpoints.insert(info.hardpoints.end(), 1u, launch->GetID());
                }
                else
                {
                    firedFlag = launcher->FireBarrelAim();
                }
                if (firedFlag != 0 && firedCount < 10)
                {
                    fired[firedCount] = launcher;
                    firedCount = firedCount + 1;
                }
            }
        }

        // A non-empty record goes to the server.
        if (!info.hardpoints.empty())
        {
            GetLocalServerInterface()
                ->FireWeapon(GetPlayerConnectionID(), info);
        }
    }
    else
    {
        // Another player's shot. The target is copied without a test; each id's wrapper takes
        // slot 5.
        Vector aim = *targetPos;
        bool leadAimed = false;
        for (unsigned i = 0; i < hardpointCount; ++i)
        {
            CEquip* const equip = ship->m_EquipManager.FindByID(hardpointIDs[i]);
            EquipFXListNode* node = head->next;
            while (node != head && node->wrapper->m_Equip != equip)
                node = node->next;
            if (node == head)
                continue;
            CCliLauncherFX* const launcher = static_cast<CCliLauncherFX*>(node->wrapper);
            if (launcher == nullptr || launcher->m_Equip == nullptr)
                continue;
            // Retail calls slot 5 (FireDirect) on the wrapper of whatever equipment the id names
            // (00534c9c..00534cd1); the port fires launchers only.
            if (CELauncher::Cast(launcher->m_Equip) == nullptr)
                continue;
            if (SinglePlayer())
            {
                // The lead-aimed point once there is one, else the target as sent.
                launcher->FireDirect(leadAimed ? &aim : targetPos);
            }
            else
            {
                // FUN_005357f0: re-aim at the target the host's sub-target map holds.
                static_cast<CClientEquippedObj*>(launcher->m_Host)
                    ->ApplySubTarget(launcher->m_Equip->GetID());
                if (leadAimed)
                {
                    launcher->FireDirect(&aim);
                }
                else
                {
                    // An unguided gun turns the sent point into world space through its
                    // target's transform (math engine DAT_00675540); every later launcher
                    // reuses it.
                    CEGun* const gun = CEGun::Cast(launcher->m_Equip);
                    if (gun != nullptr && gun->MunitionArch()->m_Seeker == 0)
                    {
                        CSimple* target = nullptr;
                        unsigned short targetSubObj = 0;
                        gun->GetTarget(target, targetSubObj);
                        if (target != nullptr)
                        {
                            Transform targetXform;
                            targetXform = target->GetTransform();
                            if (g_FireLeadMath == nullptr)
                                g_FireLeadMath = Acquire3DMathEngine();
                            Vector world;
                            g_FireLeadMath->TransformXform(
                                world, targetXform, *targetPos);
                            aim = world;
                        }
                        leadAimed = true;
                        launcher->FireDirect(&aim);
                    }
                    else
                    {
                        launcher->FireDirect(targetPos);
                    }
                }
            }
            if (firedCount < 10)
            {
                fired[firedCount] = launcher;
                firedCount = firedCount + 1;
            }
        }
    }

    // Every remembered launcher, in order, gathers the later ones that share its one-shot
    // sound: projectiles-per-fire and barrel-0 positions add up and they drop out; the summed
    // position times 1.0 (DAT_005c75dc) / the summed count is where the sound plays once.
    for (unsigned i = 0; i < firedCount; ++i)
    {
        CCliLauncherFX* const launcher = fired[i];
        if (launcher == nullptr)
            continue;
        CELauncher* const launch = launcher->LaunchEquip();
        int shotCount = (int)launch->GetProjectilesPerFire();
        Vector pos = launch->GetBarrelPosWS(0);
        IDString const soundID = launcher->OneShotSoundID();
        for (unsigned j = i + 1; j < firedCount; ++j)
        {
            CCliLauncherFX* const other = fired[j];
            if (other == nullptr || other->OneShotSoundID().m_ID != soundID.m_ID)
                continue;
            CELauncher* const otherLaunch = other->LaunchEquip();
            shotCount = shotCount + (int)otherLaunch->GetProjectilesPerFire();
            Vector const otherPos = otherLaunch->GetBarrelPosWS(0);
            fired[j] = nullptr;
            pos.x = pos.x + otherPos.x;
            pos.y = pos.y + otherPos.y;
            pos.z = pos.z + otherPos.z;
        }
        double const scale = 1.0 / (double)shotCount;
        pos.x = (float)(pos.x * scale);
        pos.y = (float)(pos.y * scale);
        pos.z = (float)(pos.z * scale);
        launcher->PlayFireSound(&pos, shotCount);
    }
    return 0;
}

// FUN_00534460 -- ported as CClientEquippedObj::HandleEquipMsg (cli_launcher.cpp), which reads
unsigned char CClientEquippedObj::HandleEquipMsg(CliEquipFirePacket const* packet)
{
    // FUN_00534460. Neither `this` nor the packet is tested at entry.
    if (packet->op == USER_USE_ITEM)
    {
        // The whole +0x10 dword is tested; the id pushed is its low word.
        unsigned short hp = packet->hardpointID;
        unsigned short const* ids = nullptr;
        unsigned count = 0;
        if (packet->hardpointID != 0 || packet->Pad12 != 0)
        {
            ids = &hp;
            count = 1;
        }
        Vector target = packet->targetPos;
        int const playerID = (int)GetPlayerConnectionID();
        CliShipFireWeapons(static_cast<IObjAffect*>(this), ids, count, &target, playerID);
        return 1;
    }

    if (packet->op != USER_ACTIVATE_ITEM)
        return 0;

    // ActivateEquip arm, cases 0..4 (all return 0). FindByID is called with no test of the
    // class & 0x103 narrowing's result.
    CEqObj* ship = ResolveEqObjFromHost(this);

    CEquip* equip = ship->m_EquipManager.FindByID(packet->hardpointID);
    if (equip == nullptr || equip->IsDestroyed())
        return 0;

    int const playerID = (int)GetPlayerConnectionID();
    unsigned short hpID = equip->m_ID;
    int const sub = packet->activateSubOp;

    switch (sub)
    {
    case ACTIVATE_SUB_OP_DEACTIVATE:
        CliShipActivateEquip(static_cast<IObjAffect*>(this), &hpID, 0, playerID);
        return 0;
    case ACTIVATE_SUB_OP_ACTIVATE:
        CliShipActivateEquip(static_cast<IObjAffect*>(this), &hpID, 1, playerID);
        return 0;
    case ACTIVATE_SUB_OP_TOGGLE:
    {
        unsigned char const active = equip->IsActive() ? 1 : 0;
        CliShipActivateEquip(static_cast<IObjAffect*>(this), &hpID, (unsigned char)(1 - active),
                             playerID);
        return 0;
    }
    case ACTIVATE_SUB_OP_EXCLUSIVE:
    {
        // Mute group: activate this, deactivate others of same Type mask.
        EquipTraverser trav((int)equip->m_Type);
        CEquip* walk = ship->m_EquipManager.Traverse(trav);
        while (walk != nullptr)
        {
            unsigned short walkID = walk->m_ID;
            if (walk == equip)
            {
                if (!walk->IsActive())
                    CliShipActivateEquip(static_cast<IObjAffect*>(this), &walkID, 1, playerID);
            }
            else if (walk->IsActive())
            {
                CliShipActivateEquip(static_cast<IObjAffect*>(this), &walkID, 0, playerID);
            }
            walk = ship->m_EquipManager.Traverse(trav);
        }
        return 0;
    }
    case ACTIVATE_SUB_OP_SYNC_TYPE:
    {
        // Sync all of Type to this equip's IsActive state.
        unsigned char const want = equip->IsActive() ? 1 : 0;
        EquipTraverser trav((int)equip->m_Type);
        CEquip* walk = ship->m_EquipManager.Traverse(trav);
        while (walk != nullptr)
        {
            unsigned char const cur = walk->IsActive() ? 1 : 0;
            if (cur != want)
            {
                unsigned short walkID = walk->m_ID;
                CliShipActivateEquip(static_cast<IObjAffect*>(this), &walkID, want, playerID);
            }
            walk = ship->m_EquipManager.Traverse(trav);
        }
        return 0;
    }
    default:
        return 0;
    }
}

void CClientEquippedObj::ShipPreprocessEquipUpdate(CliEquipFirePacket* packet)
{
    // FUN_00544e70. Ops 0x1a / 0x1b -> 0x19 + the next launcher. `this`, its +0xc face and the
    // object are tested; the packet is not. Retail's Op == 1 test (byte +0x25 AND 0x700 ==
    // 0x200) can never be true, so it is not ported.
    if (this == nullptr)
        return;

    CEqObj* ship = nullptr;
    if (m_Object != nullptr &&
        (IsObjectClass(m_Object, CObject::CLASS_SHIP)))
        ship = static_cast<CEqObj*>(m_Object);
    if (ship == nullptr)
        return;

    // The launcher family (gun, mine and countermeasure droppers, shields, thrusters, ...).
    constexpr int LAUNCHER_MASK = EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN | EQUIP_TYPE_SHIELD |
                                  EQUIP_TYPE_SHIELD_GEN | EQUIP_TYPE_THRUSTER | EQUIP_TYPE_CARGO_POD | EQUIP_TYPE_CLOAK;

    if (packet->op == USER_NEXT_ITEM)
    {
        packet->op = USER_ACTIVATE_ITEM;
        EquipTraverser trav(LAUNCHER_MASK);
        EquipManager* mgr = &ship->m_EquipManager;
        CEquip* first = mgr->Traverse(trav);
        while (first != nullptr)
        {
            CELauncher* asLaunch = CELauncher::Cast(first);
            if (asLaunch != nullptr && first->IsActive())
                break;
            first = mgr->Traverse(trav);
        }
        CEquip* next = mgr->Traverse(trav);
        if (next == nullptr)
            next = mgr->Traverse(trav);
        unsigned short hp = SUBOBJ_ID_NONE;
        if (next != nullptr && next != first)
            hp = next->m_ID;
        // +0x14 = 3, the id zero-extended into the +0x10 dword.
        packet->activateSubOp = ACTIVATE_SUB_OP_EXCLUSIVE;
        packet->hardpointID = hp;
        packet->Pad12 = 0;
        return;
    }

    if (packet->op != USER_PREV_ITEM)
        return;

    packet->op = USER_ACTIVATE_ITEM;
    EquipTraverser trav(LAUNCHER_MASK);
    EquipManager* mgr = &ship->m_EquipManager;
    CEquip* first = mgr->ReverseTraverse(trav);
    while (first != nullptr)
    {
        CELauncher* asLaunch = CELauncher::Cast(first);
        if (asLaunch != nullptr && first->IsActive())
            break;
        first = mgr->ReverseTraverse(trav);
    }
    CEquip* next = mgr->ReverseTraverse(trav);
    if (next == nullptr)
        next = mgr->ReverseTraverse(trav);
    unsigned short hp = SUBOBJ_ID_NONE;
    if (next != nullptr && next != first)
        hp = next->m_ID;
    // +0x14 = 3, the id zero-extended into the +0x10 dword.
    packet->activateSubOp = ACTIVATE_SUB_OP_EXCLUSIVE;
    packet->hardpointID = hp;
    packet->Pad12 = 0;
}

void CClientEquippedObj::ShipLeadAimFire()
{
    // FUN_00544880. Nothing is null-tested except the CShip narrowing's own chain, whose result
    // is used untested.
    IObjInspect const* const inspect = static_cast<IObjInspect const*>(this);

    // The nose (minus column 2).
    Transform const& xform = inspect->GetTransform();
    float dirX = -xform.rotation.e[0][2];
    float dirY = -xform.rotation.e[1][2];
    float dirZ = -xform.rotation.e[2][2];

    // Normalised, no zero test.
    double const invLen =
        1.0 / std::sqrt((static_cast<double>(dirY) * dirY + static_cast<double>(dirZ) * dirZ) +
                        static_cast<double>(dirX) * dirX);
    dirX = static_cast<float>(dirX * invLen);
    dirY = static_cast<float>(dirY * invLen);
    dirZ = static_cast<float>(dirZ * invLen);

    // get_tgt_lead_fire_pos on the CShip narrowing, untested.
    CObject* const obj = m_Object;
    CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);
    Vector lead;
    if (ship->GetTgtLeadFirePos(lead))
    {
        // Scaled to the distance to the lead point.
        Vector const& pos = inspect->GetPosition();
        double const dx = static_cast<double>(lead.x) - pos.x;
        double const dy = static_cast<double>(lead.y) - pos.y;
        double const dz = static_cast<double>(lead.z) - pos.z;
        double const dist = std::sqrt((dz * dz + dy * dy) + dx * dx);
        dirX = static_cast<float>(dirX * dist);
        dirY = static_cast<float>(dirY * dist);
        dirZ = static_cast<float>(dirZ * dist);
    }
    else
    {
        // DAT_005dd55c.
        dirX = static_cast<float>(static_cast<double>(dirX) * static_cast<double>(1e10f));
        dirY = static_cast<float>(static_cast<double>(dirY) * static_cast<double>(1e10f));
        dirZ = static_cast<float>(static_cast<double>(dirZ) * static_cast<double>(1e10f));
    }

    // Fire everything (Host+4 slot 0x34, no hardpoints) at dir + position.
    Vector const& pos = inspect->GetPosition();
    Vector aim;
    aim.z = static_cast<float>(static_cast<double>(dirZ) + pos.z);
    aim.y = static_cast<float>(static_cast<double>(dirY) + pos.y);
    aim.x = static_cast<float>(static_cast<double>(dirX) + pos.x);
    int const playerID = (int)GetPlayerConnectionID();
    CliShipFireWeapons(static_cast<IObjAffect*>(this), nullptr, 0, &aim, playerID);
}

unsigned char CClientEquippedObj::ShipHandleEquipUpdate(CliEquipFirePacket const* packet)
{
    // FUN_00544d70. Neither `this` nor the packet is tested.
    if (ShouldSkipLocalServerTick())
        return 1;

    CliEquipFirePacket local = *packet;
    ShipPreprocessEquipUpdate(&local);
    unsigned char const handled = CClientEquippedObj::HandleEquipMsg(&local);
    if (handled != 0)
        return 1;

    if (local.op == USER_SET_TARGET)
    {
        // +0x14 = sub id.
        unsigned const targetID = local.objectID;
        unsigned short const subID = (unsigned short)local.activateSubOp;
        CClientGameobj* targetGo = ClientObjDB_FindObject(targetID, 0);
        if (targetGo != nullptr)
        {
            IObjRW* targetRw = static_cast<IObjRW*>(targetGo);
            int const playerID = (int)GetPlayerConnectionID();

            // Host+4 vt+0x48 = LAB_005468e0 (CShip set_target + net).
            CliShipSetTarget(static_cast<IObjAffect*>(this), targetRw, subID, playerID);

            // Every gun gets the target too; each pass re-narrows the object (class & 0x503)
            // and walks its manager with no test of the result.
            EquipTraverser trav(EQUIP_TYPE_GUN);
            while (true)
            {
                CObject* const obj = m_Object;
                CEqObj* const ship = ObjectCast<CEqObj>(obj, CObject::CLASS_SHIP);
                CEquip* const equip = ship->m_EquipManager.Traverse(trav);
                if (equip == nullptr)
                    break;
                unsigned short hpID = equip->m_ID;
                CliEquippedObjSetGunTarget(static_cast<IObjAffect*>(this), &hpID, targetRw, subID, playerID);
            }
        }
    }
    else if (local.op == USER_FIRE_FORWARD)
    {
        ShipLeadAimFire();
    }
    return 1;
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
    CliEffectCompanionClear(this);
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
    m_Companion.effectArch = nullptr;
    m_Companion.sound = nullptr;
    m_Companion.effect = nullptr;
    m_Companion.light = nullptr;
}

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
        if (host != nullptr && host->m_Object != nullptr &&
            IsObjectClass(host->m_Object, CObject::CLASS_EQ_OBJ))
        {
            simple = static_cast<CSimple*>(host->m_Object);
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
        CEffectBase const* const effect = companion->effect;
        if (effect != nullptr && (effect->m_EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
            return true;
        ISoundSource* const sound = companion->sound;
        if (sound != nullptr && sound->IsActive() != 0)
            return true;
        CGameLight const* const light = companion->light;
        return light != nullptr && light->m_Anim.m_Keys == nullptr;
    }
}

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
    CliEffectCompanionClear(&m_Companion);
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
    CliEffectListRemove(&m_Host->m_EffectList, &m_Companion);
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
                CliEffectListRemove(&m_Host->m_EffectList, &m_Companion);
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
        CObject* const object = m_Host->m_Object;
        if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE))
            owner = static_cast<CSimple*>(object)->m_OwnerPlayer;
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
                &static_cast<Archetype::CCliGunArchetype const*>(m_Equip->m_Arch->m_Companion)->m_TurretSound;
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
                    &static_cast<Archetype::CCliGunArchetype const*>(m_Equip->m_Arch->m_Companion)->m_TurretSound;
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

namespace
{
    // DAT_00675448, seeded by the static initializer LAB_0052d550.
    unsigned const MULTI_SPARKS02_ID = CreateID("multi_sparks02");

    // FUN_0052c830 after the object's allocation; the port's default constructor has already
    // zeroed +0x10..+0x3c and set +0x10 to -1.
    void CliLauncherFXBaseFill(CCliLauncherFX* wrapper, CEquip* equip, CClientGameobj* host)
    {
        // FUN_00531a30 (connect, separation explosion).
        wrapper->BaseFill(equip, host);

        // A non-empty use_animation (arch +0x9c, no null test) plays on the equipment's root
        // into +0x10.
        CELauncher* const launch = wrapper->LaunchEquip();
        Archetype::CLauncherArchetype const* const launchArch =
            static_cast<Archetype::CLauncherArchetype const*>(launch->EquipArch());
        char const* const useAnimation = launchArch->m_UseAnimation.m_Value;
        if (useAnimation[0] != '\0')
        {
            int const scriptIndex = launchArch->m_AnimIndex;
            long const rootIndex = launch->GetRootIndex();
            wrapper->m_AnimJointIndex.value = (int)DALib::g_Anim->PlayScript(
                AsOpaqueDword(scriptIndex), rootIndex,
                useAnimation, nullptr, nullptr);
        }

        // The launcher companion's dry_fire_sound (+0x80) into +0x14, acquired when found.
        // Retail's companion accessor null-tests Equip and its arch, but both were already
        // dereferenced above.
        Archetype::CCliLauncherArchetype const* const launcherComp =
            static_cast<Archetype::CCliLauncherArchetype const*>(launch->m_Arch->m_Companion);
        IDString const* const dryFireSound = &launcherComp->m_DryFireSound;
        if (!dryFireSound->IsEmpty())
        {
            wrapper->m_DryFireSoundArch = LookupClientSoundArch(dryFireSound);
            if (wrapper->m_DryFireSoundArch != nullptr)
                AcquireClientSoundArch(wrapper->m_DryFireSoundArch);
        }

        // The munition companion's one_shot_sound (+0x5c) the same way into +0x18. The munition
        // and its companion are not tested.
        Archetype::CEquipmentArchetype* const munition = launch->m_Projectile;
        Archetype::CCliProjArchetype const* const munitionComp =
            static_cast<Archetype::CCliProjArchetype const*>(munition->m_Companion);
        IDString const* const oneShotSound = &munitionComp->m_OneShotSound;
        if (!oneShotSound->IsEmpty())
        {
            wrapper->m_OneShotSoundArch = LookupClientSoundArch(oneShotSound);
            if (wrapper->m_OneShotSoundArch != nullptr)
                AcquireClientSoundArch(wrapper->m_OneShotSoundArch);
        }

        // Its const_effect (+0x58) into +0x20, referenced when found, else an FDUMP.
        IDString const* const constEffect = &munitionComp->m_ConstEffect;
        if (!constEffect->IsEmpty())
        {
            wrapper->m_ConstEffectArch = FindEffectArch(&constEffect->m_ID);
            if (wrapper->m_ConstEffectArch != nullptr)
            {
                wrapper->m_ConstEffectArch->AddRef(1);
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
            wrapper->m_MunitionExplosion = Archetype::GetExplosion(munition->m_ExplosionArch);
            if (wrapper->m_MunitionExplosion != nullptr)
                ExplosionArchAddRef(wrapper->m_MunitionExplosion);
        }

        // multi_sparks02 into +0x2c, referenced when found.
        wrapper->m_DefaultEffectArch = FindEffectArch(&MULTI_SPARKS02_ID);
        if (wrapper->m_DefaultEffectArch != nullptr)
            wrapper->m_DefaultEffectArch->AddRef(1);
    }
}

CCliLauncherFX* CliMineEquipFXConstruct(CEquip* equip, CClientGameobj* host)
{
    // FUN_0052d570 — FUN_0052c830, then the mine vtable PTR_FUN_005dd564 (no extra fields).
    CCliLauncherFX* wrapper = new CCliMineDropperFX();
    CliLauncherFXBaseFill(wrapper, equip, host);
    return wrapper;
}

CCliLauncherFX* CliCmEquipFXConstruct(CEquip* equip, CClientGameobj* host)
{
    // FUN_0052d6e0 — FUN_0052c830, then the CM vtable PTR_FUN_005dd598.
    CCliLauncherFX* wrapper = new CCliCmDropperFX();
    CliLauncherFXBaseFill(wrapper, equip, host);
    return wrapper;
}

CCliLauncherFX* CliGunEquipFXConstruct(CEquip* equip, CClientGameobj* host)
{
    // FUN_0052d880: FUN_0052c830, +0x40 = 0, the gun vtable PTR_LAB_005dd5d8.
    CCliGunFX* const wrapper = new CCliGunFX();
    CliLauncherFXBaseFill(wrapper, equip, host);
    wrapper->m_TurretVoice = nullptr;
    // The gun companion's turret sound (+0x84, companion not tested) must be non-empty and
    // DALib::g_Sound live.
    IDString const* const turretSound =
        &static_cast<Archetype::CCliGunArchetype const*>(wrapper->m_Equip->m_Arch->m_Companion)->m_TurretSound;
    if (turretSound->IsEmpty() || DALib::g_Sound == nullptr)
        return wrapper;

    // Look up and Acquire; the result is not read.
    PreloadClientSoundArch(turretSound);
    // A Source3D (operator new(0x64), vtable 005c9efc), not tested afterwards.
    wrapper->m_TurretVoice = CreateClientSoundSource3D();
    // Looping, posed on the equipment's root with an identity frame.
    wrapper->m_TurretVoice->SetLooping(1);
    long const rootIndex = wrapper->LaunchEquip()->GetRootIndex();
    Transform const identity = IdentityTransform();
    wrapper->m_TurretVoice->SetPose((int)rootIndex,
                                  &identity);
    return wrapper;
}

