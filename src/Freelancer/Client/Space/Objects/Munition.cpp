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
#include "Space/Effects/CliLauncher.h"
#include "Common/CliArch.h"
#include "Debris.h"
#include "Space/Effects/ClientEquipFX.h"
#include "Space/Effects/Action_Explode.h"
#include "Space/Effects/ClientFuse.h"
#include "ClientObjDB.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/NewCharDB.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Common/PhySys.h"
#include "Space/Effects/EffectTypes.h"
#include "EngBase/EngBase.h"
#include "Common/Graphics/FadeToBlack.h"
#include "Common/Graphics/EngineLight.h"
#include "Core/GameOptions.h"
#include "Common/Audio/ClientSoundArch.h"
#include "NeuroNet/NNMessaging.h"
#include "NeuroNet/NNModal.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/HUD_DamageIndicator.h"
#include "Space/HUD/HUD_Status.h"
#include "Space/Effects/JumpEffect.h"
#include "Space/Effects/GateTunnel.h"
#include "Common/Graphics/PartCache.h"
#include "Render/IFLAppearance.h"
#include "Space/HUD/HUD_Waypoint.h"
#include "Common/Mouse.h"
#include "Interface/Controls/UIPulse.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Space/ActionLand.h"
#include "Space/Effects/ParticleEffect.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "RendComp/RendComp.h"
#include "Network/ServerConnect.h"
#include "SoundManager/SoundManager.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "Space/SpaceApp.h"
#include "Space/Environment/StarSphere.h"
#include "Space/Environment/StarSys.h"
#include "Space/Environment/TexturePanels.h"
#include "Space/Effects/TradeLaneRingRuntime.h"
#include "Common/Graphics/VisEffectArch.h"
#include "Common/Graphics/GameLight.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <set>
#include <string>
#include <windows.h>

// ===========================================================================
// CClientProjectileGameobj
// ===========================================================================

// Retail: 0x00542550
CClientProjectileGameobj::CClientProjectileGameobj(ClientGameobjKind kind)
    : CClientSimpleGameobj(kind)
{
    m_ConstEffectDelay = -1.0f;
    m_OneShotCompanion.EffectArchetype = nullptr;
    m_OneShotCompanion.Sound = nullptr;
    m_OneShotCompanion.Effect = nullptr;
    m_OneShotCompanion.Light = nullptr;
}

// Retail: 0x005425f0
CClientProjectileGameobj::~CClientProjectileGameobj()
{
    // The companion is released in the destructor body and again in the member's own
    // destructor, as in the original.
    m_OneShotCompanion.Clear();
    m_OneShotCompanion.Clear();
}

void CClientProjectileGameobj::StartConstEffect(IDString const* effect, long engineIndex,
                                                Transform const& xform)
{
    if (effect->IsEmpty())
        return;
    CliCreateEffectOneShot(FindEffectArch(&effect->ID), this, engineIndex,
                           &xform,
                           &m_OneShotCompanion);
}

// Retail: 0x005426e0
void CClientProjectileGameobj::PostCreateInit()
{
    CClientGameobj::PostCreateInit();
    // No null test on the narrowed object.
    Archetype::ICliObj* const companion = ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->GetArchetype()->Companion;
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
    StartConstEffect(effect, engineIndex, xform);
}

// Retail: 0x00542790
void CClientProjectileGameobj::Update(float dt)
{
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
    Archetype::ICliObj* const companion = ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->GetArchetype()->Companion;
    long const engineIndex = GetIndex();
    StartConstEffect(Archetype::CliProjConstEffect(companion), engineIndex, xform);
}

// Retail: 0x0053d4f0
void CClientProjectileGameobj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b,
                                       CClientGameobj* other, void const* d)
{
    // Empty.
    (void)contact;
    (void)b;
    (void)other;
    (void)d;
}

// Retail: 0x00542870
void CClientProjectileGameobj::Explode(Vector const* pos)
{
    m_EffectList.Remove(&m_OneShotCompanion);
    CClientGameobj::Explode(pos);
}

// Retail: 0x005428a0
void CClientProjectileGameobj::GetConstEffectTransform(Transform* out)
{
    out->rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    out->translation = {0.0f, 0.0f, 0.0f};
}

// ===========================================================================
// CClientMunitionGameobj
// ===========================================================================

// Retail: 0x0052e100
CClientMunitionGameobj::CClientMunitionGameobj(ClientGameobjKind kind)
    : CClientProjectileGameobj(kind)
{
}

// Retail: 0x0053d470
CClientMunitionGameobj::~CClientMunitionGameobj()
{
    // Nothing of its own; the projectile's destructor runs.
}

// Retail: 0x0053ed80
void CClientMunitionGameobj::OnCollision(ClientCollisionRecord const* a, void const* b, CClientGameobj* other,
                                     void const* d)
{
    other->OnMunitionHit(a, d, this);
    ReportCollisionToServer(a, b, other, d);
}

// ===========================================================================
// CClientBeamGameobj
// ===========================================================================

CClientBeamGameobj::CClientBeamGameobj()
    : CClientMunitionGameobj(ClientGameobjKind::BEAM)
{
    // The companion with four nulls.
    m_Companion.EffectArchetype = nullptr;
    m_Companion.Sound = nullptr;
    m_Companion.Effect = nullptr;
    m_Companion.Light = nullptr;
    m_BeamAlloc = nullptr;
}

// Retail: 0x0053f1e0
CClientBeamGameobj::~CClientBeamGameobj()
{
    // The companion is released, then the beam effect, then the companion again by its
    // member destructor.
    m_Companion.Clear();
    if (m_BeamAlloc != nullptr)
    {
        m_BeamAlloc->Release();
        m_BeamAlloc = nullptr;
    }
    m_Companion.Clear();
}

// Retail: 0x0053f2f0
void CClientBeamGameobj::Create(Archetype::CRootArchetype* arch)
{
    // No null test on the narrowed object.
    CreateOfClass(CObject::CLASS_BEAM, arch);
    ObjectCast<CObject>(m_Object, CObject::CLASS_BEAM)->Open(arch);
}

// Retail: 0x0053f330
bool CClientBeamGameobj::Find(unsigned const& id)
{
    (void)id;
    return false;
}

// Retail: 0x0053f610
void CClientBeamGameobj::Update(float dt)
{
    CClientProjectileGameobj::Update(dt);
    // No null test; result dropped.
    ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->Update(dt, CObject::UPDATE_DEFAULT);
    if (IsExploding())
        return;
    // A NaN life also expires the beam.
    CProjectile const* const projectile = ObjectCast<CProjectile>(m_Object, CObject::CLASS_PROJECTILE);
    if (!(projectile->GetLifetime() >= 0.0f))
        MarkForRemoval(true);
}

// Retail: 0x0053f690
void CClientBeamGameobj::OnCollision(ClientCollisionRecord const* a, void const* b, CClientGameobj* other,
                                 void const* d)
{
    if (IsExploding())
        return;
    other->OnMunitionHit(a, d, this);
    ReportCollisionToServer(a, b, other, d);
    bool const otherIsPlayer = static_cast<IObjRW*>(other) == GetPlayerObjRW();
    // The CBeam's velocity zeroed -- no null test.
    CBeam* const beamObj = ObjectCast<CBeam>(m_Object, CObject::CLASS_BEAM);
    beamObj->SetVelocity({0.0f, 0.0f, 0.0f});
    if (m_BeamAlloc != nullptr)
    {
        m_BeamAlloc->SetHitFlags(true, otherIsPlayer);
        m_BeamAlloc->Release();
        m_BeamAlloc = nullptr;
    }
    m_EffectList.Remove(&m_Companion);
    CClientProjectileGameobj::Explode(&a->Point);
}

// Retail: 0x0053f780
void CClientBeamGameobj::OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition)
{
    // Empty.
    (void)a;
    (void)b;
    (void)munition;
}

// Retail: 0x0053f790
void CClientBeamGameobj::ReportCollisionToServer(ClientCollisionRecord const* a, void const* b, CClientGameobj* other,
                                 void const* d)
{
    // b is not read.
    (void)b;
    // In multiplayer only the player's own shots report (owner against the player's character
    // id; no null test on the narrowed object).
    if (!SinglePlayer())
    {
        CProjectile const* const shot = ObjectCast<CProjectile>(m_Object, CObject::CLASS_PROJECTILE);
        if (shot->GetOwner() != GetPlayerCharacterID())
            return;
    }
    CObject* const obj = ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE);
    Vector const* const hitPos = &a->Point;
    SPMunitionCollisionInfo info;
    info.ProjectileArchID = obj->GetArchetype()->Nickname.ID;
    info.AttackerID = static_cast<CProjectile const*>(obj)->GetOwner();
    info.ObjectID = other->GetID();
    // The low word of d, the sub-object that was hit. The original never writes the pad.
    info.SubObjID = (unsigned short)reinterpret_cast<uintptr_t>(d);
    info.Pad_0x0e = 0;
    info.HitPosX = BitCast<unsigned>(hitPos->x);
    info.HitPosY = BitCast<unsigned>(hitPos->y);
    info.HitPosZ = BitCast<unsigned>(hitPos->z);
    // No null test on the server interface.
    GetLocalServerInterface()->SPMunitionCollision(info, GetPlayerConnectionID());
}

// Retail: 0x0052e130
unsigned CClientBeamGameobj::GetTypeBits() const
{
    return OBJ_BULLET;
}

// Helpers local to this file.
namespace
{
    // Each source file keeps its own lazily filled CI3DMathEngine cache.
    // CClientBeamGameobj::ActivateEffects uses IClientS.cpp's (no other reference).
    CI3DMathEngine* g_BeamActivateMath = nullptr;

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
        *out = ownerObj->GetOrientation();
    }

    float OwnerVelocityLength(CObject* ownerObj)
    {
        Vector vel = ownerObj->GetVelocity();
        return sqrtf(vel.x * vel.x + vel.y * vel.y + vel.z * vel.z);
    }

    // The const_effect ids LogMissingBeamEffect has reported.
    std::set<unsigned> g_ReportedBeamEffects;

    // Logs a beam munition whose const_effect is in no effects file, once per effect nickname.
    void LogMissingBeamEffect(unsigned munitionID, unsigned effectID)
    {
        if (!g_ReportedBeamEffects.insert(effectID).second)
            return;
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Munition 0x%08x names const_effect 0x%08x, which is in no "
              "effects file; its shots have no effect\n",
              "Munition.cpp", __LINE__, munitionID, effectID);
    }
} // namespace

// Retail: 0x0053f340
void CClientBeamGameobj::ActivateEffects(Vector const* lookDir, unsigned char useLookDir)
{
    // The projectile object's archetype companion (no null test on the object); a null
    // companion goes straight to CClientProjectileGameobj::PostCreateInit.
    Archetype::CRootArchetype const* const projectileArch =
        ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->GetArchetype();
    Archetype::ICliObj* const companion = projectileArch->Companion;
    if (companion != nullptr)
    {
        Transform localXform;
        if (useLookDir == 0)
        {
            MatrixSetIdentity(localXform.rotation);
        }
        else
        {
            // transpose(CBeam orientation, no null test) x LookMatrix(*lookDir).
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

        // The companion's const_effect; empty -> PostCreateInit only. One that is in no effects
        // file counts as empty and is logged.
        IDString const* const constEffect = Archetype::CliProjConstEffect(companion);
        EffectArch* effectArch = nullptr;
        if (!constEffect->IsEmpty())
        {
            effectArch = FindEffectArch(&constEffect->ID);
            if (effectArch == nullptr)
                LogMissingBeamEffect(projectileArch->Nickname.ID, constEffect->ID);
        }
        if (effectArch != nullptr)
        {
            if (effectArch->VisBeam != nullptr && effectArch->VisBeam->Nickname[0] != '\0')
            {
                void* const mem = EffectAlloc(sizeof(CBeamEffect));
                CBeamEffect* beam = nullptr;
                if (mem != nullptr)
                    beam = ::new (mem) CBeamEffect(0);
                m_BeamAlloc = beam;
                // The beam's use-look-direction flag; no null test on the allocation.
                beam->SetUseLookDir(useLookDir);
                this->m_Companion.Effect = m_BeamAlloc;
                m_BeamAlloc->AddRef();
            }

            int const engineIndex = (int)GetIndex();
            CBeamEffect* const liveBeam = static_cast<CBeamEffect*>(this->m_Companion.Effect);
            if (liveBeam != nullptr)
                liveBeam->Attach(this, engineIndex, &localXform);
            ISoundSource* const sound = this->m_Companion.Sound;
            if (sound != nullptr)
                sound->SetPose(engineIndex, &localXform);
            if (this->m_Companion.Light != nullptr)
                this->m_Companion.Light->AttachLocalXform(engineIndex, &localXform);

            // Start the beam; on success its progress from the CBeam's speed (no null test); on
            // failure release it and clear m_Companion.Effect.
            if (this->m_Companion.Effect != nullptr)
            {
                CBeamEffect* const startBeam = static_cast<CBeamEffect*>(this->m_Companion.Effect);
                if (startBeam->Start(effectArch) != 0)
                {
                    float const speed = OwnerVelocityLength(ObjectCast<CObject>(m_Object, CObject::CLASS_BEAM));
                    m_BeamAlloc->SetProgressFromSpeed(speed);
                }
                else
                {
                    startBeam->Release();
                    this->m_Companion.Effect = nullptr;
                }
            }

            m_EffectList.Insert(&this->m_Companion);
        }
    }

    // CClientProjectileGameobj::PostCreateInit, called directly.
    CClientProjectileGameobj::PostCreateInit();
}

// ===========================================================================
// Mine / CounterMeasure / Guided / Loot -- shared bodies
// ===========================================================================

// Helpers local to this file.
namespace
{
    // The FDUMP file arguments of the loot's PostCreateInit and the guided missile's
    // GetConstEffectTransform.
    char const g_LootSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\Loot.cpp";
    char const g_MunitionSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\Munition.cpp";

    // The object-update tail of the loot's, mine's, guided missile's and countermeasure's
    // Update. This connection's own object runs UPDATE_DEFAULT; anyone else's runs
    // UPDATE_DUMB, and only in multiplayer. A failed owner narrow counts as this connection's.
    // The mask-narrowed object is used with no null test.
    void GameobjOwnerUpdate(CClientGameobj* self, CObject::Class mask, float dt)
    {
        CObject* const owned = ObjectCast<CObject>(self->GetObject(), CObject::CLASS_SIMPLE);
        unsigned const owner = (owned != nullptr) ? static_cast<CSimple const*>(owned)->GetOwnerPlayer()
                                                  : GetPlayerConnectionID();
        if (owner == GetPlayerConnectionID())
        {
            ObjectCast<CObject>(self->GetObject(), mask)->Update(dt, CObject::UPDATE_DEFAULT);
            return;
        }
        if (SinglePlayer())
            return;
        ObjectCast<CObject>(self->GetObject(), mask)->Update(dt, CObject::UPDATE_DUMB);
    }

    // The mine's and guided missile's OnMunitionHit: only a munition whose object is a CBeam
    // goes on to CClientGameobj::OnMunitionHit.
    bool IsBeamMunition(CClientGameobj const* munition)
    {
        if (munition == nullptr)
            return false;
        return ObjectCast<CObject>(munition->GetObject(), CObject::CLASS_BEAM) != nullptr;
    }
} // namespace

// The body of the mine's, countermeasure's and guided missile's UpdateNebula (dt unread). Only
// an exactly-zero m_NebulaUpdateTimer goes on (NaN does not).
void CClientProjectileGameobj::ProjectileLazyNebula()
{
    if (!(m_NebulaUpdateTimer == 0.0f))
        return;
    CNebulaEffect* const nebula = StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, nullptr);
    m_CurrentNebula = nebula;
    m_NebulaUpdateTimer = 1.0f;
}

// ---- CClientMineGameobj ----------------------------------------------------

CClientMineGameobj::CClientMineGameobj()
    : CClientProjectileGameobj(ClientGameobjKind::MINE)
{
}

CClientMineGameobj::~CClientMineGameobj()
{
    // The projectile's body; nothing of the mine's own.
}

// Retail: 0x0053eae0
Vector CClientMineGameobj::GetVelocity() const
{
    // A destroyed mine (m_Flags bit 2) answers {0,0,0}.
    if ((m_Flags & 4) != 0)
    {
        Vector zero;
        zero = {0.0f, 0.0f, 0.0f};
        return zero;
    }
    return IObjInspectImpl::GetVelocity();
}

// Retail: 0x0053e930
void CClientMineGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOfClass(CObject::CLASS_MINE, arch);
    ObjectCast<CObject>(m_Object, CObject::CLASS_MINE)->Open(arch);
}

// Retail: 0x0053e970
bool CClientMineGameobj::Find(unsigned const& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_MINE);
    Advise(true);
    return m_Object != nullptr;
}

// Retail: 0x0053e9a0
void CClientMineGameobj::Update(float dt)
{
    CClientProjectileGameobj::Update(dt);
    GameobjOwnerUpdate(this, CObject::CLASS_MINE, dt);
}

// Retail: 0x0053eaa0
void CClientMineGameobj::OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition)
{
    if (!IsBeamMunition(munition))
        return;
    CClientGameobj::OnMunitionHit(a, b, munition);
}

// Retail: 0x0053ea60
void CClientMineGameobj::UpdateNebula(float dt)
{
    (void)dt;
    ProjectileLazyNebula();
}

// ---- CClientCounterMeasureGameobj --------------------------------------------

CClientCounterMeasureGameobj::CClientCounterMeasureGameobj()
    : CClientProjectileGameobj(ClientGameobjKind::COUNTER_MEASURE)
{
}

CClientCounterMeasureGameobj::~CClientCounterMeasureGameobj()
{
    // The projectile's body.
}

// Retail: 0x0052ff90
void CClientCounterMeasureGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOfClass(CObject::CLASS_COUNTER_MEASURE, arch);
    ObjectCast<CObject>(m_Object, CObject::CLASS_COUNTER_MEASURE)->Open(arch);
}

// Retail: 0x0052ffd0
bool CClientCounterMeasureGameobj::Find(unsigned const& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_COUNTER_MEASURE);
    Advise(true);
    return m_Object != nullptr;
}

// Retail: 0x00530000
void CClientCounterMeasureGameobj::Update(float dt)
{
    CClientProjectileGameobj::Update(dt);
    GameobjOwnerUpdate(this, CObject::CLASS_COUNTER_MEASURE, dt);
}

// Retail: 0x0053f780
void CClientCounterMeasureGameobj::OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition)
{
    // Empty.
    (void)a;
    (void)b;
    (void)munition;
}

// Retail: 0x0053ea60
void CClientCounterMeasureGameobj::UpdateNebula(float dt)
{
    (void)dt;
    ProjectileLazyNebula();
}

// ---- CClientGuidedGameobj --------------------------------------------------

CClientGuidedGameobj::CClientGuidedGameobj()
    : CClientMunitionGameobj(ClientGameobjKind::GUIDED)
{
    // The projectile's constructor; the munition's adds nothing.
}

CClientGuidedGameobj::~CClientGuidedGameobj()
{
    // The projectile's body.
}

// Retail: 0x0053ec30
void CClientGuidedGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOfClass(CObject::CLASS_GUIDED, arch);
    ObjectCast<CObject>(m_Object, CObject::CLASS_GUIDED)->Open(arch);
}

// Retail: 0x0053ec70
bool CClientGuidedGameobj::Find(unsigned const& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_GUIDED);
    Advise(true);
    return m_Object != nullptr;
}

// Retail: 0x0053ecb0
void CClientGuidedGameobj::Update(float dt)
{
    CClientProjectileGameobj::Update(dt);
    GameobjOwnerUpdate(this, CObject::CLASS_GUIDED, dt);
}

// Retail: 0x0053eaa0
void CClientGuidedGameobj::OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition)
{
    // The mine's OnMunitionHit.
    if (!IsBeamMunition(munition))
        return;
    CClientGameobj::OnMunitionHit(a, b, munition);
}

// Retail: 0x0053ee00
void CClientGuidedGameobj::ReportCollisionToServer(ClientCollisionRecord const* a, void const* b, CClientGameobj* other,
                                   void const* d)
{
    // b is not read.
    (void)b;
    // In multiplayer only a collision with an object this connection owns reports.
    if (!SinglePlayer())
    {
        CObject* const otherObj = ObjectCast<CObject>(other->GetObject(), CObject::CLASS_SIMPLE);
        unsigned const owner = (otherObj != nullptr)
                                   ? static_cast<CSimple const*>(otherObj)->GetOwnerPlayer()
                                   : GetPlayerConnectionID();
        if (owner != GetPlayerConnectionID())
            return;
    }
    // No null test on the narrowed object.
    CObject* const obj = ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE);
    Vector const* const hitPos = &a->Point;
    SPMunitionCollisionInfo info;
    info.AttackerID = static_cast<CProjectile const*>(obj)->GetOwner();
    info.ProjectileArchID = obj->GetArchetype()->Nickname.ID;
    info.ObjectID = other->GetID();
    info.SubObjID = (unsigned short)reinterpret_cast<uintptr_t>(d);
    info.Pad_0x0e = 0; // the original never writes the pad
    info.HitPosX = BitCast<unsigned>(hitPos->x);
    info.HitPosY = BitCast<unsigned>(hitPos->y);
    info.HitPosZ = BitCast<unsigned>(hitPos->z);
    GetLocalServerInterface()->SPMunitionCollision(info, GetPlayerConnectionID());
}

// Retail: 0x0053edc0
void CClientGuidedGameobj::Explode(Vector const* pos)
{
    // The const_effect particle is let go (no owner, no part) at this game object's frame: the
    // object's whole Transform, as the original's GetOrientation call hands over.
    CEffectBase* const particle = GetOneShotCompanion().Effect;
    if (particle != nullptr)
    {
        Transform const& frame = GetTransform();
        particle->Attach(nullptr, -1, &frame);
    }
    CClientProjectileGameobj::Explode(pos);
}

// Retail: 0x0053ea60
void CClientGuidedGameobj::UpdateNebula(float dt)
{
    (void)dt;
    ProjectileLazyNebula();
}

// Retail: 0x0053d430
unsigned CClientGuidedGameobj::GetTypeBits() const
{
    return OBJ_GUIDED;
}

// Retail: 0x0053f030
void CClientGuidedGameobj::GetConstEffectTransform(Transform* out)
{
    Transform local;
    local.rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    local.translation = {0.0f, 0.0f, 0.0f};

    // The CliMunition companion's HP_trail_parent; no null test on the narrowed object.
    char const* const trailParent =
        Archetype::CliMunitionHPTrailParent(ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->GetArchetype()->Companion);
    if (trailParent[0] != '\0')
    {
        long handle = -1;
        HardpointInfo hp;
        if (FindHardpointPS(GetIndex(), trailParent, handle, hp))
        {
            // The renderer is not asked.
            local.translation = hp.Position;
            local.rotation = hp.Orient;
            *out = local;
            return;
        }
        // The text is read again for the error; then on to the renderer.
        char const* const trailParentAgain =
            Archetype::CliMunitionHPTrailParent(ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->GetArchetype()->Companion);
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s: Missing HP_trail_parent(%s).",
              g_MunitionSourceFile, 0xe1, m_Object->GetArchetype()->Nickname.GetString(),
              trailParentAgain);
    }

    // The archetype mesh's bounds on the renderer: when both answer, the translation is
    // {centre x, centre y, extents[4]}.
    float extents[6];
    const ArchetypeIndex meshID =
        (m_Object->GetArchetype()->EngineIndex);
    if (DALib::g_Renderer->GetBounds(meshID, 1.0f, extents) != 0)
    {
        Vector center;
        const ArchetypeIndex meshIDAgain =
            (m_Object->GetArchetype()->EngineIndex);
        if (DALib::g_Renderer->GetCentroid(meshIDAgain, 1.0f, &center) != 0)
        {
            local.translation.x = center.x;
            local.translation.y = center.y;
            local.translation.z = extents[4];
        }
    }
    *out = local;
}

// Retail: 0x0053eed0
int CClientGuidedGameobj::SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient)
{
    // The narrowed object is used with no null test.
    CGuided* const guided = ObjectCast<CGuided>(m_Object, CObject::CLASS_GUIDED);
    // A munition with no seeker answers -3.
    Archetype::CMunitionArchetype const* const munArch =
        static_cast<Archetype::CMunitionArchetype const*>(guided->GetArchetype());
    if (munArch->Seeker == 0)
        return -3;

    // The target watcher holds the target's Watchable.
    IObjRW const* const current = WatchedObject(guided->GetTargetWatch());
    if (current == target && guided->GetSubTarget() == subTarget)
        return 0;

    bool const ownRequest =
        (sourceClient == -1) || ((unsigned)sourceClient == GetPlayerConnectionID());
    // In single player a foreign request changes nothing.
    if (SinglePlayer() && !ownRequest)
        return 0;

    // The seeker is re-read before each of the two stores.
    if (static_cast<Archetype::CMunitionArchetype const*>(guided->GetArchetype())->Seeker != 0)
    {
        guided->WatchTarget(target);
    }
    if (static_cast<Archetype::CMunitionArchetype const*>(guided->GetArchetype())->Seeker != 0)
        guided->StoreSubTarget(subTarget);

    // This connection's request goes to the server. The original never writes the pad words.
    if (!ownRequest)
        return 0;

    SetTargetInfo info;
    info.ObjectID = GetID();
    info.SubObjID = SUBOBJ_ID_NONE;
    info.Pad_0x06 = 0;
    info.TargetObjectID = (target != nullptr) ? target->GetID() : 0;
    info.TargetSubObjID = subTarget;
    info.Pad_0x0e = 0;
    GetLocalServerInterface()->SetTarget(GetPlayerConnectionID(), info);
    return 0;
}

// ---- CClientLootGameobj ----------------------------------------------------

// Retail: 0x0053e470
CClientLootGameobj::CClientLootGameobj()
    : CClientSimpleGameobj(ClientGameobjKind::LOOT)
{
    m_TractoredExplosionArch = nullptr;
}

// Retail: 0x0053e4e0
CClientLootGameobj::~CClientLootGameobj()
{
    if (m_TractoredExplosionArch != nullptr)
        ExplosionArchRelease(m_TractoredExplosionArch);
}

// Retail: 0x0053e550
void CClientLootGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOfClass(CObject::CLASS_LOOT, arch);
    ObjectCast<CObject>(m_Object, CObject::CLASS_LOOT)->Open(arch);
}

// Retail: 0x0053e5a0
bool CClientLootGameobj::Find(unsigned const& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_LOOT);
    Advise(true);
    return m_Object != nullptr;
}

// Retail: 0x0053e5e0
void CClientLootGameobj::PostCreateInit()
{
    CClientGameobj::PostCreateInit();
    // The crate's tractored_explosion; no null test on the narrowed object.
    Archetype::CEquipmentArchetype const* const crate =
        static_cast<Archetype::CEquipmentArchetype const*>(ObjectCast<CObject>(m_Object, CObject::CLASS_LOOT)->GetArchetype());
    IDString const* const explosionID = &crate->TractoredExplosion;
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
            char const* const archName = m_Object->GetArchetype()->Nickname.GetString();
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Archtype(%s) tractored_explosion(%s) not found.",
                  g_LootSourceFile, 0x47, archName, explName);
        }
    }
    CNebulaEffect* const nebula =
        StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, nullptr);
    m_CurrentNebula = nebula;
}

// Retail: 0x0053e6a0
void CClientLootGameobj::Update(float dt)
{
    CClientGameobj::Update(dt);
    GameobjOwnerUpdate(this, CObject::CLASS_LOOT, dt);
}

// Retail: 0x0053e770
void CClientLootGameobj::ApplyDamageList(DamageList const& damage)
{
    // Multiplayer only.
    if (SinglePlayer())
        return;
    for (std::list<DamageEntry>::const_iterator it = damage.Entries.begin();
         it != damage.Entries.end(); ++it)
    {
        if (it->SubObjID == SUBOBJ_ID_ROOT)
        {
            ObjectCast<CSimple>(m_Object, CObject::CLASS_LOOT)->SetHitPts(it->HitPts);
            continue;
        }
        // Any other entry: only a value above 0 becomes the contents' hit points; 0, below and
        // NaN cost a unit and refill from the contents archetype's hit_pts.
        CLoot* const loot = ObjectCast<CLoot>(m_Object, CObject::CLASS_LOOT);
        if (it->HitPts > 0.0f)
        {
            loot->SetContentsHitPts(it->HitPts);
        }
        else
        {
            loot->RemoveUnits(1);
            loot->SetContentsHitPts(loot->ContentsArch()->HitPts);
        }
    }
}

// Retail: 0x0053e8a0
void CClientLootGameobj::Destroy(int destroyType)
{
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
    // The watched game objects; a static std::list destroys every node's watcher at exit.
    std::list<BaseWatcher> g_GameobjWatchList;

    // The first node whose watched object equals obj. Comparing against obj itself is the same
    // test as the original's temporary watcher on obj for every node.
    // Retail: 0x0045aa10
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

// Retail: 0x0045a890
void GameobjWatchListAdd(IObjRW* obj)
{
    // push_back unless already watched.
    if (FindWatchedGameobj(obj) != g_GameobjWatchList.end())
        return;
    // BaseWatcher(IObjRW*) is not a Common export, so the node is default-constructed and then
    // pointed at obj's Watchable the way that constructor does it (Set on an empty watcher is
    // SetPointer).
    g_GameobjWatchList.emplace_back();
    if (obj != nullptr)
        g_GameobjWatchList.back().Set(static_cast<CWatchable const*>(obj));
}

// Retail: 0x0045a990
void GameobjWatchListRemove(IObjRW* obj)
{
    std::list<BaseWatcher>::iterator const it = FindWatchedGameobj(obj);
    if (it == g_GameobjWatchList.end())
        return;
    g_GameobjWatchList.erase(it);
}

std::list<BaseWatcher> const& GameobjWatchList()
{
    return g_GameobjWatchList;
}
