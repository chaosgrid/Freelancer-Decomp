// The projectile game objects (munition, beam, mine, countermeasure, guided), the loot game
// object and the watch list of game objects the HUD reads.
//
// The classes are declared in Objects/Munition.h; the base classes are in GameObj.cpp.
//
// Retail: freelancer.exe, Client\Space\Munition.cpp and Loot.cpp.

#include "Munition.h"
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "Port/BitCast.h"

#include "GameObjInternal.h"

#include "DALib/DALib.h"
#include "Space/Effects/CliLauncher.h"   // GameobjEffectListStorage::Clear / fire-host ports
#include "Common/CliArch.h"       // Archetype::CliShipBayDoorSound (CliShip +0x54 / +0x58, retail +0x58 / +0x5c)
#include "Debris.h"       // FindDebrisArch / CreateDebrisGameobjForObject (FUN_00533d10)
#include "Space/Effects/ClientEquipFX.h"     // CClientGameobj::RebuildEquipFX / CClientGameobj::ClearEquipFX
#include "Space/Effects/Action_Explode.h"    // Action_Explode (FUN_005361e0)
#include "Space/Effects/ClientFuse.h"         // FuseBurnNode
#include "ClientObjDB.h"        // GetClientObjDB (DAT_00678a2c)
#include "Common/Csys.h"         // Transform (the launch camera's Csys)
#include "Common/FLIDMaker.h"           // CreateID
#include "Common/INIReader.h"          // INI_Reader (Solar ReadINI, FUN_005485c0)
#include "Common/NewCharDB.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"      // DestroyType
#include "Common/CmnMisc.h"         // SinglePlayer, GetFileSysPath (Common exports)
#include "DACOM/DACOM.h"               // FDUMP
#include "Common/PhySys.h"       // Collision::CalcCollisionDamage
#include "Space/Effects/EffectTypes.h"    // EffectTypeWithinPerf (FUN_004fd570)
#include "EngBase/EngBase.h"
#include "Common/Graphics/FadeToBlack.h"       // SetFadeImmediate (FUN_00412070)
#include "Common/Graphics/EngineLight.h"        // m_EngineLight setters (FUN_00544230)
#include "Core/GameOptions.h"        // GetGameOption (FUN_005792b0)
#include "Common/Audio/ClientSoundArch.h"     // LookupClientSoundArch (FUN_0042ae40), Source3D factory
#include "NeuroNet/NNMessaging.h"        // NNVoiceEnqueue (FUN_00489e80)
#include "NeuroNet/NNModal.h"            // g_NNScreenUp (DAT_0067dcc8), NNArrivalTextShow (FUN_0045b310)
#include "Interface/EventHandler.h" // HUDPostCommand (FUN_005763b0)
#include "Space/HUD/HUD_DamageIndicator.h" // GetHUDDamageIndicator (DAT_00674a10), FUN_004d6d40 / 004d6cd0
#include "Space/HUD/HUD_Status.h"     // GetHUDStatus (DAT_00674aa0)
#include "Space/Effects/JumpEffect.h"         // JumpShipEffect (Ship +0x188, dtor FUN_00503a80)
#include "Space/Effects/GateTunnel.h"         // CGateTunnel::Light (+0x2a8, Ship slot 97 LAB_00546480)
#include "Common/Graphics/PartCache.h"          // CopyTransform12 (FUN_00406880)
#include "Render/IFLAppearance.h" // FUN_005462d0 / 00546380 / 00546400
#include "Space/HUD/HUD_Waypoint.h"        // GetHUDWaypoint (DAT_00674bc8), FUN_004f4d20 / 004f4ca0
#include "Common/Mouse.h"       // GetClientMouseCursorDrawFlag (FUN_0041dd90)
#include "Interface/Controls/UIPulse.h"         // g_NNPaletteViolet (DAT_00679b80)
#include "Interface/Win3DEngineSubmit.h" // FUN_00433f40 / FUN_00434630 (Solar waypoint marker)
#include "Space/ActionLand.h"  // Action_Land (FUN_00542b70)
#include "Space/Effects/ParticleEffect.h"     // CParticleEffect, CParticleEffect::Kill / Release
#include "Space/PlayerBehavior.h"     // GetPlayerObjRW (FUN_0054baf0)
#include "Space/PlayerSpawn.h"        // GetPlayerCharacterID (DAT_00673378), GetPlayerConnectionID
#include "RendComp/RendComp.h"     // IRenderer2 (Guided slot 112's extents / centre)
#include "Network/ServerConnect.h"      // GetLocalServerInterface (DAT_0067ecd0)
#include "SoundManager/SoundManager.h"        // ISoundSource
#include "Space/Cameras/SpaceCamera.h"        // SetDockingCameraTransform / RequestSpaceCameraMode
#include "Space/SceneObjDraw.h" // CClientGameobj::PickLOD (FUN_00539820)
#include "Space/SpaceApp.h"         // SetPendingLandBase (FUN_00548ef0)
#include "Space/Environment/StarSphere.h"         // CStarSphere (Solar +0xe4)
#include "Space/Environment/StarSys.h"            // StarSysSuppressPlayerCollisions, GetAttitudeClass
#include "Space/Environment/TexturePanels.h"      // TexturePanelsCreate / Load (Solar "ring", FUN_005485c0)
#include "Space/Effects/TradeLaneRingRuntime.h"        // TradeLaneShipGoHandler (the LAB_00546e90 tail)
#include "Common/Graphics/VisEffectArch.h"     // FindEffectArch / EffectArch::AddRef / EffectArch::Release
#include "Common/Graphics/GameLight.h"         // CGameLight::AttachLocalXform (ActivateEffects)

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <set>
#include <string>
#include <windows.h>

// ===========================================================================
// Projectile
// ===========================================================================

CClientProjectileGameobj::CClientProjectileGameobj(ClientGameobjKind kind)
    : CClientSimpleGameobj(kind)
{
    // FUN_00542550
    m_ConstEffectDelay = -1.0f;
    m_OneShotCompanion.m_EffectArch = nullptr;
    m_OneShotCompanion.m_Sound = nullptr;
    m_OneShotCompanion.m_Effect = nullptr;
    m_OneShotCompanion.m_Light = nullptr;
}

CClientProjectileGameobj::~CClientProjectileGameobj()
{
    // FUN_005425f0: retail releases the companion in the destructor body and again in the
    // member's own destructor.
    m_OneShotCompanion.Clear();
    m_OneShotCompanion.Clear();
}

// Helpers local to this file.
namespace
{
    // The const_effect start shared by Projectile slots 92 and 93: the effect under the
    // companion's +0x58 id, into m_OneShotCompanion. The id is tested for emptiness first, as
    // both slots do right before the call.
    void ProjectileStartConstEffect(CClientProjectileGameobj* self, IDString const* effect,
                                    long engineIndex, Transform const& xform)
    {
        if (effect->IsEmpty())
            return;
        CliCreateEffectOneShot(FindEffectArch(&effect->m_ID), self, engineIndex,
                               &xform,
                               &self->m_OneShotCompanion);
    }
} // namespace

void CClientProjectileGameobj::PostCreateInit()
{
    // FUN_005426e0
    CClientGameobj::PostCreateInit();
    // No null test on the narrowed object.
    Archetype::ICliObj* const companion = ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->m_Archetype->m_Companion;
    IDString const* const effect = Archetype::CliProjConstEffect(companion);
    if (effect->IsEmpty())
        return;
    // A delay other than exactly 0 (NaN included) is armed.
    float const delay = Archetype::CliProjConstEffectDelay(companion);
    if (!(delay == 0.0f))
    {
        m_ConstEffectDelay = delay;
        return;
    }
    Transform xform;
    GetConstEffectTransform(&xform);
    long const engineIndex = GetIndex();
    ProjectileStartConstEffect(this, effect, engineIndex, xform);
}

void CClientProjectileGameobj::Update(float dt)
{
    // FUN_00542790
    if (IsDead())
        return;
    CClientGameobj::Update(dt);
    // A delay below 0 (or NaN) is not armed.
    if (!(m_ConstEffectDelay >= 0.0f))
        return;
    // Go on only at or below 0 (not NaN).
    m_ConstEffectDelay = m_ConstEffectDelay - dt;
    if (!(m_ConstEffectDelay <= 0.0f))
        return;
    m_ConstEffectDelay = -1.0f;
    Transform xform;
    GetConstEffectTransform(&xform);
    // No null test on the narrowed object.
    Archetype::ICliObj* const companion = ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->m_Archetype->m_Companion;
    long const engineIndex = GetIndex();
    ProjectileStartConstEffect(this, Archetype::CliProjConstEffect(companion), engineIndex,
                               xform);
}

void CClientProjectileGameobj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b,
                                       CClientGameobj* other, void const* d)
{
    // FUN_0053d4f0: empty.
    (void)contact;
    (void)b;
    (void)other;
    (void)d;
}

void CClientProjectileGameobj::Explode(Vector const* pos)
{
    // FUN_00542870
    m_EffectList.Remove(&m_OneShotCompanion);
    CClientGameobj::Explode(pos);
}

void CClientProjectileGameobj::GetConstEffectTransform(Transform* out)
{
    // LAB_005428a0
    out->rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    out->translation = {0.0f, 0.0f, 0.0f};
}

// ===========================================================================
// Munition
// ===========================================================================

CClientMunitionGameobj::CClientMunitionGameobj(ClientGameobjKind kind)
    : CClientProjectileGameobj(kind)
{
    // FUN_0052e100
}

CClientMunitionGameobj::~CClientMunitionGameobj()
{
    // The thunk FUN_0053d470 -> FUN_005425f0: nothing of its own.
}

void CClientMunitionGameobj::OnCollision(ClientCollisionRecord const* a, void const* b, CClientGameobj* other,
                                     void const* d)
{
    // FUN_0053ed80
    other->OnMunitionHit(a, d, this);
    ReportCollisionToServer(a, b, other, d);
}

// ===========================================================================
// Beam
// ===========================================================================

CClientBeamGameobj::CClientBeamGameobj()
    : CClientMunitionGameobj(ClientGameobjKind::BEAM)
{
    // Inlined in FUN_0052dde0. FUN_005154a0 with four nulls.
    m_Companion.m_EffectArch = nullptr;
    m_Companion.m_Sound = nullptr;
    m_Companion.m_Effect = nullptr;
    m_Companion.m_Light = nullptr;
    m_BeamAlloc = nullptr;
}

CClientBeamGameobj::~CClientBeamGameobj()
{
    // FUN_0053f1e0: the companion is released, then the beam effect, then the companion again
    // by its member destructor.
    m_Companion.Clear();
    if (m_BeamAlloc != nullptr)
    {
        m_BeamAlloc->Release();
        m_BeamAlloc = nullptr;
    }
    m_Companion.Clear();
}

void CClientBeamGameobj::Create(Archetype::CRootArchetype* arch)
{
    // FUN_0053f2f0. No null test on the narrowed object.
    CreateOfClass(CObject::CLASS_BEAM, arch);
    ObjectCast<CObject>(m_Object, CObject::CLASS_BEAM)->Open(arch);
}

bool CClientBeamGameobj::Find(unsigned const& id)
{
    // FUN_0053f330
    (void)id;
    return false;
}

void CClientBeamGameobj::Update(float dt)
{
    // LAB_0053f610
    CClientProjectileGameobj::Update(dt);
    // No null test; result dropped.
    ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->Update(dt, CObject::UPDATE_DEFAULT);
    if (IsExploding())
        return;
    // A NaN life also expires the beam.
    CProjectile const* const projectile = ObjectCast<CProjectile>(m_Object, CObject::CLASS_PROJECTILE);
    if (!(projectile->m_Lifetime >= 0.0f))
        MarkForRemoval(true);
}

void CClientBeamGameobj::OnCollision(ClientCollisionRecord const* a, void const* b, CClientGameobj* other,
                                 void const* d)
{
    // LAB_0053f690
    if (IsExploding())
        return;
    other->OnMunitionHit(a, d, this);
    ReportCollisionToServer(a, b, other, d);
    bool const otherIsPlayer = static_cast<IObjRW*>(other) == GetPlayerObjRW();
    // The CBeam's velocity (+0xf8) zeroed -- no null test.
    CBeam* const beamObj = ObjectCast<CBeam>(m_Object, CObject::CLASS_BEAM);
    beamObj->m_Velocity = {0.0f, 0.0f, 0.0f};
    if (m_BeamAlloc != nullptr)
    {
        m_BeamAlloc->SetHitFlags(true, otherIsPlayer); // FUN_004fc8f0
        m_BeamAlloc->Release();
        m_BeamAlloc = nullptr;
    }
    m_EffectList.Remove(&m_Companion);
    CClientProjectileGameobj::Explode(&a->point);
}

void CClientBeamGameobj::OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition)
{
    // LAB_0053f780: empty.
    (void)a;
    (void)b;
    (void)munition;
}

void CClientBeamGameobj::ReportCollisionToServer(ClientCollisionRecord const* a, void const* b, CClientGameobj* other,
                                 void const* d)
{
    // LAB_0053f790. B is not read.
    (void)b;
    // In multiplayer only the player's own shots report (owner against DAT_00673378; no null
    // test on the narrowed object).
    if (!SinglePlayer())
    {
        CProjectile const* const shot = ObjectCast<CProjectile>(m_Object, CObject::CLASS_PROJECTILE);
        if (shot->m_OwnerID != GetPlayerCharacterID())
            return;
    }
    CObject* const obj = ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE);
    Vector const* const hitPos = &a->point;
    SPMunitionCollisionInfo info;
    info.projectileArchID = obj->m_Archetype->m_Nickname.m_ID;
    info.attackerID = static_cast<CProjectile const*>(obj)->m_OwnerID;
    info.objectID = other->GetID();
    // The low word of D, the sub-object that was hit. Retail never writes +0x0e.
    info.subObjID = (unsigned short)reinterpret_cast<uintptr_t>(d);
    info.Pad_0x0e = 0;
    info.hitPosX = BitCast<unsigned>(hitPos->x);
    info.hitPosY = BitCast<unsigned>(hitPos->y);
    info.hitPosZ = BitCast<unsigned>(hitPos->z);
    // IServer slot 53, no null test.
    GetLocalServerInterface()->SPMunitionCollision(info, GetPlayerConnectionID());
}

unsigned CClientBeamGameobj::GetTypeBits() const
{
    // LAB_0052e130
    return OBJ_BULLET;
}

// Helpers local to this file.
namespace
{
    // Each retail translation unit keeps its own lazily filled CI3DMathEngine cache.
    // CClientBeamGameobj::ActivateEffects reads IClientS.cpp's, DAT_00678a28 (no other reference).
    CI3DMathEngine* g_BeamActivateMath = nullptr; // DAT_00678a28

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
} // namespace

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
            Matrix const lookM = look;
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
            if (effectArch->m_VisBeam != nullptr && effectArch->m_VisBeam->m_Nickname[0] != '\0')
            {
                void* const mem = EffectAlloc(0x84);
                CBeamEffect* beam = nullptr;
                if (mem != nullptr)
                    beam = ::new (mem) CBeamEffect(0);
                m_BeamAlloc = beam;
                // m_BeamFlags bit 3 = bUseLookDir; no null test on the allocation.
                beam->m_BeamFlags = (unsigned char)(
                    (((useLookDir << 3) ^ beam->m_BeamFlags) & BEAM_FLAG_USE_LOOK_DIR) ^ beam->m_BeamFlags);
                this->m_Companion.m_Effect = m_BeamAlloc;
                m_BeamAlloc->AddRef();
            }

            int const engineIndex = (int)GetIndex();
            CBeamEffect* const liveBeam = static_cast<CBeamEffect*>(this->m_Companion.m_Effect);
            if (liveBeam != nullptr)
                liveBeam->Attach(this, engineIndex, &localXform);
            ISoundSource* const sound = this->m_Companion.m_Sound;
            if (sound != nullptr)
                sound->SetPose(engineIndex, &localXform);
            if (this->m_Companion.m_Light != nullptr)
                this->m_Companion.m_Light->AttachLocalXform(engineIndex, &localXform);

            // Start the beam; on success its progress from the CBeam's speed (class & 0x67, no
            // null test); on failure release it and clear Companion.Effect.
            if (this->m_Companion.m_Effect != nullptr)
            {
                CBeamEffect* const startBeam = static_cast<CBeamEffect*>(this->m_Companion.m_Effect);
                if (startBeam->CBeamEffect::Start(effectArch) != 0)
                {
                    float const speed = OwnerVelocityLength(ObjectCast<CObject>(m_Object, CObject::CLASS_BEAM));
                    m_BeamAlloc->SetProgressFromSpeed(speed);
                }
                else
                {
                    startBeam->Release();
                    this->m_Companion.m_Effect = nullptr;
                }
            }

            m_EffectList.Insert(&this->m_Companion);
        }
    }

    // Projectile's slot 92 FUN_005426e0, called directly.
    CClientProjectileGameobj::PostCreateInit();
}

// ===========================================================================
// Mine / CounterMeasure / Guided / Loot -- shared bodies
// ===========================================================================

// Helpers local to this file.
namespace
{
    // .rdata:005df7e0 / 005df858 -- the FDUMP file arguments of Loot slot 92 and Guided slot
    // 112.
    char const g_LootSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\Loot.cpp";
    char const g_MunitionSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\Munition.cpp";

    // The object-update tail of Loot / Mine / Guided / CounterMeasure slot 93. This
    // connection's own object runs UPDATE_DEFAULT; anyone else's runs UPDATE_DUMB, and only in
    // multiplayer. A failed owner narrow counts as this connection's. The Mask-narrowed object
    // is used with no null test.
    void GameobjOwnerUpdate(CClientGameobj* self, CObject::Class mask, float dt)
    {
        CObject* const owned = ObjectCast<CObject>(self->m_Object, CObject::CLASS_SIMPLE);
        unsigned const owner = (owned != nullptr) ? static_cast<CSimple const*>(owned)->m_OwnerPlayer
                                                  : GetPlayerConnectionID();
        if (owner == GetPlayerConnectionID())
        {
            ObjectCast<CObject>(self->m_Object, mask)->Update(dt, CObject::UPDATE_DEFAULT);
            return;
        }
        if (SinglePlayer())
            return;
        ObjectCast<CObject>(self->m_Object, mask)->Update(dt, CObject::UPDATE_DUMB);
    }

    // FUN_0053ea60 (Dt unread) -- Mine, CounterMeasure and Guided slot 110. Only an
    // exactly-zero +0x34 goes on (NaN does not).
    void ProjectileLazyNebula(CClientGameobj* self)
    {
        if (!(self->m_NebulaUpdateTimer == 0.0f))
            return;
        CNebulaEffect* const nebula = StarSysFindNebula(&self->GetPosition(), &self->m_NebulaFogFactor, nullptr);
        self->m_CurrentNebula = nebula;
        self->m_NebulaUpdateTimer = 1.0f;
    }

    // LAB_0053eaa0 -- Mine and Guided slot 105: only a munition whose object is a CBeam goes on
    // to GameObject's slot 105.
    bool IsBeamMunition(CClientGameobj const* munition)
    {
        if (munition == nullptr)
            return false;
        return ObjectCast<CObject>(munition->m_Object, CObject::CLASS_BEAM) != nullptr;
    }
} // namespace

// ---- Mine ------------------------------------------------------------------

CClientMineGameobj::CClientMineGameobj()
    : CClientProjectileGameobj(ClientGameobjKind::MINE)
{
    // Inlined in FUN_0053ca40.
}

CClientMineGameobj::~CClientMineGameobj()
{
    // FUN_0053d440: Projectile's body; nothing of Mine's own.
}

Vector CClientMineGameobj::GetVelocity() const
{
    // LAB_0053eae0: a destroyed mine (Flags bit 2) answers {0,0,0}.
    if ((m_Flags & 4) != 0)
    {
        Vector zero;
        zero = {0.0f, 0.0f, 0.0f};
        return zero;
    }
    return IObjInspectImpl::GetVelocity();
}

void CClientMineGameobj::Create(Archetype::CRootArchetype* arch)
{
    // FUN_0053e930
    CreateOfClass(CObject::CLASS_MINE, arch);
    ObjectCast<CObject>(m_Object, CObject::CLASS_MINE)->Open(arch);
}

bool CClientMineGameobj::Find(unsigned const& id)
{
    // FUN_0053e970
    m_Object = CObject::Find(id, CObject::CLASS_MINE);
    Advise(true);
    return m_Object != nullptr;
}

void CClientMineGameobj::Update(float dt)
{
    // FUN_0053e9a0
    CClientProjectileGameobj::Update(dt);
    GameobjOwnerUpdate(this, CObject::CLASS_MINE, dt);
}

void CClientMineGameobj::OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition)
{
    // LAB_0053eaa0
    if (!IsBeamMunition(munition))
        return;
    CClientGameobj::OnMunitionHit(a, b, munition);
}

void CClientMineGameobj::UpdateNebula(float dt)
{
    // FUN_0053ea60
    (void)dt;
    ProjectileLazyNebula(this);
}

// ---- CounterMeasure ----------------------------------------------------------

CClientCounterMeasureGameobj::CClientCounterMeasureGameobj()
    : CClientProjectileGameobj(ClientGameobjKind::COUNTER_MEASURE)
{
    // Inlined in FUN_0053cd70.
}

CClientCounterMeasureGameobj::~CClientCounterMeasureGameobj()
{
    // FUN_0053d440: Projectile's body.
}

void CClientCounterMeasureGameobj::Create(Archetype::CRootArchetype* arch)
{
    // FUN_0052ff90
    CreateOfClass(CObject::CLASS_COUNTER_MEASURE, arch);
    ObjectCast<CObject>(m_Object, CObject::CLASS_COUNTER_MEASURE)->Open(arch);
}

bool CClientCounterMeasureGameobj::Find(unsigned const& id)
{
    // FUN_0052ffd0
    m_Object = CObject::Find(id, CObject::CLASS_COUNTER_MEASURE);
    Advise(true);
    return m_Object != nullptr;
}

void CClientCounterMeasureGameobj::Update(float dt)
{
    // FUN_00530000
    CClientProjectileGameobj::Update(dt);
    GameobjOwnerUpdate(this, CObject::CLASS_COUNTER_MEASURE, dt);
}

void CClientCounterMeasureGameobj::OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition)
{
    // LAB_0053f780: empty.
    (void)a;
    (void)b;
    (void)munition;
}

void CClientCounterMeasureGameobj::UpdateNebula(float dt)
{
    // FUN_0053ea60
    (void)dt;
    ProjectileLazyNebula(this);
}

// ---- Guided ----------------------------------------------------------------

CClientGuidedGameobj::CClientGuidedGameobj()
    : CClientMunitionGameobj(ClientGameobjKind::GUIDED)
{
    // Inlined in FUN_0053d080: Projectile's ctor; Munition's ctor FUN_0052e100 adds only its
    // vtables, which Guided's overwrite at once.
}

CClientGuidedGameobj::~CClientGuidedGameobj()
{
    // FUN_0053d440: Projectile's body.
}

void CClientGuidedGameobj::Create(Archetype::CRootArchetype* arch)
{
    // FUN_0053ec30
    CreateOfClass(CObject::CLASS_GUIDED, arch);
    ObjectCast<CObject>(m_Object, CObject::CLASS_GUIDED)->Open(arch);
}

bool CClientGuidedGameobj::Find(unsigned const& id)
{
    // FUN_0053ec70
    m_Object = CObject::Find(id, CObject::CLASS_GUIDED);
    Advise(true);
    return m_Object != nullptr;
}

void CClientGuidedGameobj::Update(float dt)
{
    // FUN_0053ecb0
    CClientProjectileGameobj::Update(dt);
    GameobjOwnerUpdate(this, CObject::CLASS_GUIDED, dt);
}

void CClientGuidedGameobj::OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition)
{
    // LAB_0053eaa0 -- Mine's slot 105.
    if (!IsBeamMunition(munition))
        return;
    CClientGameobj::OnMunitionHit(a, b, munition);
}

void CClientGuidedGameobj::ReportCollisionToServer(ClientCollisionRecord const* a, void const* b, CClientGameobj* other,
                                   void const* d)
{
    // LAB_0053ee00. B is not read.
    (void)b;
    // In multiplayer only a collision with an object this connection owns reports.
    if (!SinglePlayer())
    {
        CObject* const otherObj = ObjectCast<CObject>(other->m_Object, CObject::CLASS_SIMPLE);
        unsigned const owner = (otherObj != nullptr)
                                   ? static_cast<CSimple const*>(otherObj)->m_OwnerPlayer
                                   : GetPlayerConnectionID();
        if (owner != GetPlayerConnectionID())
            return;
    }
    // No null test on the narrowed object.
    CObject* const obj = ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE);
    Vector const* const hitPos = &a->point;
    SPMunitionCollisionInfo info;
    info.attackerID = static_cast<CProjectile const*>(obj)->m_OwnerID;
    info.projectileArchID = obj->m_Archetype->m_Nickname.m_ID;
    info.objectID = other->GetID();
    info.subObjID = (unsigned short)reinterpret_cast<uintptr_t>(d);
    info.Pad_0x0e = 0; // retail never writes +0x0e
    info.hitPosX = BitCast<unsigned>(hitPos->x);
    info.hitPosY = BitCast<unsigned>(hitPos->y);
    info.hitPosZ = BitCast<unsigned>(hitPos->z);
    GetLocalServerInterface()->SPMunitionCollision(info, GetPlayerConnectionID());
}

void CClientGuidedGameobj::Explode(Vector const* pos)
{
    // FUN_0053edc0. The const_effect particle is let go (no owner, no part) at this gameobj's
    // frame. Slot 4 (get_orientation) is ICF-folded with slot 3 (get_transform) in retail
    // (both are Common 0x5F1F0), so the pointer it hands over is the object's whole Transform.
    CEffectBase* const particle = m_OneShotCompanion.m_Effect;
    if (particle != nullptr)
    {
        Transform const& frame = GetTransform();
        particle->Attach(nullptr, -1, &frame);
    }
    CClientProjectileGameobj::Explode(pos);
}

void CClientGuidedGameobj::UpdateNebula(float dt)
{
    // FUN_0053ea60
    (void)dt;
    ProjectileLazyNebula(this);
}

unsigned CClientGuidedGameobj::GetTypeBits() const
{
    // LAB_0053d430
    return OBJ_GUIDED;
}

void CClientGuidedGameobj::GetConstEffectTransform(Transform* out)
{
    // LAB_0053f030
    Transform local;
    local.rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    local.translation = {0.0f, 0.0f, 0.0f};

    // The CliMunition companion's HP_trail_parent (+0x60); no null test on the narrowed
    // object.
    char const* const trailParent =
        Archetype::CliMunitionHPTrailParent(ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->m_Archetype->m_Companion);
    if (trailParent[0] != '\0')
    {
        long handle = -1;
        HardpointInfo hp;
        if (FindHardpointPS(GetIndex(), trailParent, handle, hp))
        {
            // The renderer is not asked.
            local.translation = hp.position;
            local.rotation = hp.orient;
            *out = local;
            return;
        }
        // The text is read again for the error; then on to the renderer.
        char const* const trailParentAgain =
            Archetype::CliMunitionHPTrailParent(ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->m_Archetype->m_Companion);
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s: Missing HP_trail_parent(%s).",
              g_MunitionSourceFile, 0xe1, m_Object->GetArchetype()->m_Nickname.GetString(),
              trailParentAgain);
    }

    // The archetype mesh's bounds on the renderer: when both answer, the translation is
    // {centre x, centre y, extents[4]}.
    float extents[6];
    const ArchetypeIndex meshID =
        (m_Object->GetArchetype()->m_EngineIndex);
    if (DALib::g_Renderer->GetBounds(meshID, 1.0f, extents) != 0)
    {
        Vector center;
        const ArchetypeIndex meshIDAgain =
            (m_Object->GetArchetype()->m_EngineIndex);
        if (DALib::g_Renderer->GetCentroid(meshIDAgain, 1.0f, &center) != 0)
        {
            local.translation.x = center.x;
            local.translation.y = center.y;
            local.translation.z = extents[4];
        }
    }
    *out = local;
}

int CClientGuidedGameobj::SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient)
{
    // LAB_0053eed0 (`this` is the IObjAffect sub-object in retail). The narrowed object is
    // used with no null test.
    CGuided* const guided = ObjectCast<CGuided>(m_Object, CObject::CLASS_GUIDED);
    // A munition with no seeker (+0x90) answers -3.
    Archetype::CMunitionArchetype const* const munArch =
        static_cast<Archetype::CMunitionArchetype const*>(guided->m_Archetype);
    if (munArch->m_Seeker == 0)
        return -3;

    // The watcher (+0xf0) holds the target's Watchable, IObjRW + 8.
    CWatchable const* const watched = guided->m_TargetWatch.Target();
    IObjRW const* const current =
        (watched != nullptr)
            ? reinterpret_cast<IObjRW const*>(reinterpret_cast<unsigned char const*>(watched) - 8)
            : nullptr;
    if (current == target && guided->m_SubTarget == subTarget)
        return 0;

    bool const ownRequest =
        (sourceClient == -1) || ((unsigned)sourceClient == GetPlayerConnectionID());
    // In single player a foreign request changes nothing.
    if (SinglePlayer() && !ownRequest)
        return 0;

    // The seeker is re-read before each of the two stores.
    if (static_cast<Archetype::CMunitionArchetype const*>(guided->m_Archetype)->m_Seeker != 0)
    {
        CWatchable const* const newWatched =
            (target != nullptr) ? reinterpret_cast<CWatchable const*>(
                                      reinterpret_cast<unsigned char const*>(target) + 8)
                                : nullptr;
        guided->m_TargetWatch.Set(newWatched);
    }
    if (static_cast<Archetype::CMunitionArchetype const*>(guided->m_Archetype)->m_Seeker != 0)
        guided->m_SubTarget = subTarget;

    // This connection's request goes to the server (IServer slot 4). Retail never writes the
    // pad words.
    if (!ownRequest)
        return 0;

    SetTargetInfo info;
    info.objectID = GetID();
    info.subObjID = SUBOBJ_ID_NONE;
    info.Pad_0x06 = 0;
    info.targetObjectID = (target != nullptr) ? target->GetID() : 0;
    info.targetSubObjID = subTarget;
    info.Pad_0x0e = 0;
    GetLocalServerInterface()->SetTarget(GetPlayerConnectionID(), info);
    return 0;
}

// ---- Loot ------------------------------------------------------------------

CClientLootGameobj::CClientLootGameobj()
    : CClientSimpleGameobj(ClientGameobjKind::LOOT)
{
    // FUN_0053e470
    m_TractoredExplosionArch = nullptr;
}

CClientLootGameobj::~CClientLootGameobj()
{
    // FUN_0053e4e0 (ESI = this + 0xc).
    if (m_TractoredExplosionArch != nullptr)
        ExplosionArchRelease(m_TractoredExplosionArch);
}

void CClientLootGameobj::Create(Archetype::CRootArchetype* arch)
{
    // LAB_0053e550
    CreateOfClass(CObject::CLASS_LOOT, arch);
    ObjectCast<CObject>(m_Object, CObject::CLASS_LOOT)->Open(arch);
}

bool CClientLootGameobj::Find(unsigned const& id)
{
    // LAB_0053e5a0
    m_Object = CObject::Find(id, CObject::CLASS_LOOT);
    Advise(true);
    return m_Object != nullptr;
}

void CClientLootGameobj::PostCreateInit()
{
    // LAB_0053e5e0
    CClientGameobj::PostCreateInit();
    // The crate's +0x68 tractored_explosion; no null test on the narrowed object.
    Archetype::CEquipmentArchetype const* const crate =
        static_cast<Archetype::CEquipmentArchetype const*>(ObjectCast<CObject>(m_Object, CObject::CLASS_LOOT)->GetArchetype());
    IDString const* const explosionID = &crate->m_TractoredExplosion;
    if (!explosionID->IsEmpty())
    {
        m_TractoredExplosionArch = Archetype::GetExplosion(*explosionID);
        if (m_TractoredExplosionArch != nullptr)
        {
            ExplosionArchAddRef(m_TractoredExplosionArch);
        }
        else
        {
            // The id's string is fetched first.
            char const* const explName = explosionID->GetString();
            char const* const archName = m_Object->GetArchetype()->m_Nickname.GetString();
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Archtype(%s) tractored_explosion(%s) not found.",
                  g_LootSourceFile, 0x47, archName, explName);
        }
    }
    // FUN_005553b0
    CNebulaEffect* const nebula =
        StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, nullptr);
    m_CurrentNebula = nebula;
}

void CClientLootGameobj::Update(float dt)
{
    // FUN_0053e6a0
    CClientGameobj::Update(dt);
    GameobjOwnerUpdate(this, CObject::CLASS_LOOT, dt);
}

void CClientLootGameobj::ApplyDamageList(DamageList const& damage)
{
    // FUN_0053e770: multiplayer only.
    if (SinglePlayer())
        return;
    for (std::list<DamageEntry>::const_iterator it = damage.m_Entries.begin();
         it != damage.m_Entries.end(); ++it)
    {
        if (it->m_SubObjID == SUBOBJ_ID_ROOT)
        {
            ObjectCast<CSimple>(m_Object, CObject::CLASS_LOOT)->SetHitPts(it->m_HitPts);
            continue;
        }
        // Any other entry: only a value above 0 becomes the contents' hit points; 0, below and
        // NaN cost a unit and refill from the contents archetype's hit_pts.
        CLoot* const loot = ObjectCast<CLoot>(m_Object, CObject::CLASS_LOOT);
        if (it->m_HitPts > 0.0f)
        {
            loot->m_ContentsHitPts = it->m_HitPts;
        }
        else
        {
            loot->m_Units = loot->m_Units - 1;
            loot->m_ContentsHitPts = loot->m_ContentsArch->m_HitPts;
        }
    }
}

void CClientLootGameobj::Destroy(int destroyType)
{
    // LAB_0053e8a0
    if (destroyType != DESTROY_TRACTORED)
    {
        CClientSimpleGameobj::Destroy(destroyType);
        return;
    }
    // Tractored in.
    if (m_TractoredExplosionArch == nullptr)
    {
        MarkForRemoval(true);
        return;
    }
    m_Actions.Add(CAction_Explode::Create(m_TractoredExplosionArch, this, &GetPosition()));
}

// Helpers local to this file.
namespace
{
    // DAT_0066d33c / DAT_0066d340. The static initialiser LAB_0045a7e0 allocates the empty
    // list head and registers LAB_0045a820 with atexit, which destroys every node's watcher
    // (FUN_005154f0) and frees the head; a static std::list does both.
    std::list<BaseWatcher> g_GameobjWatchList;

    // FUN_0045aa10(out, first, last, &Obj): the first node from first up to last whose
    // watched object equals Obj. Retail builds a temporary BaseWatcher on Obj for every node
    // and compares the two targets minus eight; comparing against Obj itself is the same test.
    std::list<BaseWatcher>::iterator FindWatchedGameobj(IObjRW const* obj)
    {
        std::list<BaseWatcher>::iterator it = g_GameobjWatchList.begin();
        for (; it != g_GameobjWatchList.end(); ++it)
        {
            if (WatchedObject(*it) == obj)
                break;
        }
        return it;
    }
} // namespace

void GameobjWatchListAdd(IObjRW* obj)
{
    // FUN_0045a890: push_back unless already watched (FUN_0045aad0 is the node copy).
    if (FindWatchedGameobj(obj) != g_GameobjWatchList.end())
        return;
    // BaseWatcher(IObjRW*) is not a Common export, so the node is default-constructed and then
    // pointed at Obj+8 the way that constructor does it (set on an empty watcher is
    // set_pointer).
    g_GameobjWatchList.emplace_back();
    if (obj != nullptr)
    {
        CWatchable const* const target =
            reinterpret_cast<CWatchable const*>(reinterpret_cast<unsigned char const*>(obj) + 8);
        g_GameobjWatchList.back().Set(target);
    }
}

void GameobjWatchListRemove(IObjRW* obj)
{
    // FUN_0045a990 (watcher release FUN_005154f0).
    std::list<BaseWatcher>::iterator const it = FindWatchedGameobj(obj);
    if (it == g_GameobjWatchList.end())
        return;
    g_GameobjWatchList.erase(it);
}

std::list<BaseWatcher> const& GameobjWatchList()
{
    return g_GameobjWatchList;
}
