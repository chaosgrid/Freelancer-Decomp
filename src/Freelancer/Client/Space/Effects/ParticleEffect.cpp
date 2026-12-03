// The particle effect family: alchemy particle effects, cruise, jump and tunnel variants, camera
// particles, and the factories that create them.
//
// The classes are declared in ParticleEffect.h.
//
// Retail: freelancer.exe, Client\space\Effect.cpp and Client\Space\createeffect.h.

#include "ParticleEffect.h"

#include "Common/Graphics/AlchemyFloatForward.h"

#include "CliLauncher.h"
#include "Space/Objects/GameObj.h"
#include "EffectBase.h"
#include "EffectTypes.h"
#include "EffectTypeBucket.h"
#include "EffectVertexBatch.h" // g_EffectMathEngine (DAT_00674f50)
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "Common/Graphics/FadeToBlack.h"       // FadeOutColoured / FadeInColoured / IsFadeOpaque (CameraParticles)
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"          // ShouldSkipLocalServerTick (FUN_0042d740)
#include "Common/Audio/ClientSoundArch.h"
#include "Core/PerfOptions.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Cameras/GameCam.h" // CGameCamera: the first/third/turret cameras
#include "Space/SceneObjDraw.h" // the field controller DAT_00675244 / 0067524c / 00675248

#include "DALib/DALib.h"
#include "Common/Object.h"
#include "Common/Csys.h"          // Acquire3DMathEngine (FUN_005b73e0)
#include "DACOM/DACOM.h"
#include "SoundManager/SoundManager.h"
#include "Port/BitCast.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <new>

namespace
{
    // DAT_00674f50, filled by FUN_005b73e0 on first use at each site.
    CI3DMathEngine* ParticleMath()
    {
        if (g_EffectMathEngine == nullptr)
            g_EffectMathEngine = Acquire3DMathEngine();
        return g_EffectMathEngine;
    }

    // These setters retain the original DWORD after their ordered comparisons.
    constexpr float EFFECT_FLOAT_ZERO = 0.0f;
    constexpr float EFFECT_FLOAT_ONE = 1.0f;

    const char g_EffectCpp[] = "E:\\FL\\Scratch\\Source\\Client\\space\\Effect.cpp";
} // namespace

unsigned char CJumpParticleEffect::UpdateVisibility(float /*Dt*/, CSpaceCamera* /*Cam*/)
{
    // LAB_005033e0: +0x7c |= 1, and that bit is the result. Neither argument is read.
    m_ParticleFlags = (unsigned char)(m_ParticleFlags | PARTICLE_FLAG_VISIBLE);
    return (unsigned char)(m_ParticleFlags & PARTICLE_FLAG_VISIBLE);
}

unsigned char CParticleTunnel::UpdateVisibility(float /*Dt*/, CSpaceCamera* cam)
{
    // FUN_005134c0: bit 0 of +0x7c = Cam is the first-person, third-person or turret camera
    // (tested in that order); that bit is the result. Dt is not read.
    unsigned char cockpitView = 0;
    if (cam == GetFirstPersonSpaceCamera() || cam == GetThirdPersonSpaceCamera() ||
        cam == GetTurretSpaceCamera())
    {
        cockpitView = 1;
    }
    m_ParticleFlags = (unsigned char)(((m_ParticleFlags ^ cockpitView) & 1u) ^
                                               m_ParticleFlags);
    return (unsigned char)(m_ParticleFlags & PARTICLE_FLAG_VISIBLE);
}

unsigned char CParticleTunnel::TickDraw(float dt, CSpaceCamera* cam)
{
    // LAB_00513510: the world orientation with the camera's position becomes the local
    // transform; then the particle's own tick, whose answer is returned.
    Transform world;
    GetWorldTransform(&world);
    const Vector* const camPos = AsCamera(cam)->GetPosition();
    Transform local;
    local.rotation = world.rotation;
    local.translation = *camPos;
    m_LocalXform = local;
// FUN_004f8a20 — vtable[+0x18]: run-time countdown / ale-finished test (dead on either), then
// FUN_004f8360 and, with an IFxEffect, SetLOD(+0x80), transform, update and tick by Dt.
    return CParticleEffect::TickDraw(dt, cam);
}

CParticleEffect::CParticleEffect(unsigned typeID) : CEffectBase(typeID)
{
    m_FXEffect = nullptr;
    m_FXNode = nullptr;
    m_ParticleFlags = 0;
    m_RunTime78 = -1.0f;
    m_LOD = 1.0f;
}

CParticleEffectCruise::CParticleEffectCruise() : CParticleEffect(0)
{
    m_CruiseScale = 1.0f;
}

float CParticleEffect::GetWorldPos(Vector* out)
{
    Transform world;
    GetWorldTransform(&world);
    *out = world.translation;
    return m_Radius74;
}


void CParticleEffect::CleanupAlchemy()
{
    // FUN_004f8110. No test of DALib::g_Alchemy.
    if (m_FXEffect != nullptr)
    {
        m_FXEffect->DestroyNodes(reinterpret_cast<void*>(7));
        static_cast<IDAComponent*>(m_FXEffect)->Release();
        m_FXEffect = nullptr;
    }
    if (m_FXNode != nullptr)
    {
        DALib::g_Alchemy->DetachNode(m_FXNode);
        m_FXNode->Release();
        m_FXNode = nullptr;
    }
}

unsigned char CParticleEffect::CreateAlchemyNodes()
{
    // FUN_004f8360. No null tests on `this`, the DALib globals or the m_VisEffect.
    // Already created -> 1; not started (bit 4 clear) -> 0.
    if ((m_ParticleFlags & PARTICLE_FLAG_FX_CREATED) != 0)
        return 1;
    if ((m_ParticleFlags & PARTICLE_FLAG_STARTED) == 0)
        return 0;

    Aggdesc desc = {8, "FxNode"};
    Genresult const nodeHr = DALib::g_Dacom->CreateInstance(
        &desc, reinterpret_cast<void**>(&m_FXNode));
    if (nodeHr != GR_OK)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: ParticleEffect::start_effect: couldnt create ale.tree "
              "for %s",
              "E:\\FL\\Scratch\\Source\\Client\\space\\Effect.cpp", 0x3dc, m_Vis->m_Nickname);
        m_ParticleFlags = (unsigned char)(m_ParticleFlags & ~PARTICLE_FLAG_STARTED);
        return 0;
    }

    // FUN_0042e080's answer is not read. Bit 3 records that this effect holds a reference
    // (released by the destructor).
    m_Vis->AddRef();
    m_ParticleFlags = (unsigned char)(m_ParticleFlags | PARTICLE_FLAG_ARCH_REF);

    // The out pointer is the member itself.
    unsigned long const key = m_Vis->m_EffectCRC;
    Genresult const hr = DALib::g_FxEffectLibrary->CreateEffect(
        m_FXNode, reinterpret_cast<void*>(key), &m_FXEffect);
    if (hr != GR_OK)
    {
        if (hr == (Genresult)(-8))
        {
            // No flag change.
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: could not find alchemy effect (%s) in file (%s)",
                  "E:\\FL\\Scratch\\Source\\Client\\space\\Effect.cpp", 0x3eb, m_Vis->m_Nickname,
                  m_Vis->m_AlchemyPath);
            return 0;
        }
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: ParticleEffect::start_effect: couldnt create ale.eff "
              "(%s) in file (%s) ... Effect is most likely corrupted",
              "E:\\FL\\Scratch\\Source\\Client\\space\\Effect.cpp", 0x3f0,
              m_Vis->m_Nickname, m_Vis->m_AlchemyPath);
        m_ParticleFlags = (unsigned char)(m_ParticleFlags & ~PARTICLE_FLAG_STARTED);
        return 0;
    }

    // No null test on the root.
    IDAComponent* rootRaw = nullptr;
    DALib::g_Alchemy->GetRootNode(&rootRaw);
    DALib::g_Alchemy->AttachNode(rootRaw, m_FXNode);
    rootRaw->Release();

    m_ParticleFlags = (unsigned char)(m_ParticleFlags | PARTICLE_FLAG_FX_CREATED);
    return (unsigned char)((m_ParticleFlags >> 2) & 1);
}

unsigned char CParticleEffect::Start(EffectArch* effectArch)
{
    // FUN_004f8160. No null test on `this`. Every failure calls the object's own slot +4
    // (dispatched).
    m_EffectFlags = (unsigned char)(m_EffectFlags | EFFECT_FLAG_DEACTIVATED);
    m_ParticleFlags = (unsigned char)(m_ParticleFlags & ~PARTICLE_FLAG_STARTED);

    if (effectArch == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_EffectCpp, 0x37c,
              "ParticleEffect::start_effect: archetype invalid (null archetype passed "
              "specified)");
        Kill();
        return 0;
    }

    if (GetGameOption(GAME_OPT_PARTICLES) == 0)
    {
        Kill();
        return 0;
    }
    if (DALib::g_Alchemy == nullptr)
    {
        Kill();
        return 0;
    }

    // Signed: a positive id is kept, zero or negative takes the arch's.
    if ((int)m_EffectTypeID <= 0)
        m_EffectTypeID = (unsigned)effectArch->m_EffectType;

    // FUN_004fd560 is called twice; the first result only seeds the priority.
    EffectTypeInfo const* const firstInfo =
        EffectTypeInfoByIndex((int)m_EffectTypeID);
    if (firstInfo != nullptr)
        m_Priority = firstInfo->priority;

    EffectTypeInfo const* const typeInfo =
        EffectTypeInfoByIndex((int)m_EffectTypeID);
    if (typeInfo == nullptr)
    {
        // The name comes from the m_VisEffect already at +0x04, not from the arch.
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: no type info specified for %s", g_EffectCpp,
              0x395, m_Vis->m_Nickname);
        Kill();
        return 0;
    }

    // The full effect unless the priority is strictly (ordered) below the perf level
    // (DAT_006129c8) and the generic priority reaches it (ordered); the generic one only if the
    // arch has one.
    float const perf = GetPerfGenericEffectPerf();
    if (!(typeInfo->priority < perf) || !(typeInfo->genericPriority >= perf) ||
        effectArch->m_VisGeneric == nullptr)
    {
        m_Vis = effectArch->m_VisEffect;                 // +0x08
        m_Priority = typeInfo->priority;
    }
    else
    {
        m_Vis = effectArch->m_VisGeneric;                // +0x10
        m_Priority = typeInfo->genericPriority;
    }

    if (m_Vis == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_EffectCpp, 0x3b0,
              "ParticleEffect::start_effect: archetype invalid (no visarch specified)");
        Kill();
        return 0;
    }

    m_ParticleFlags = (unsigned char)(m_ParticleFlags | PARTICLE_FLAG_STARTED);
    m_EffectFlags = (unsigned char)(m_EffectFlags & ~EFFECT_FLAG_DEACTIVATED);
    m_RunTime78 = typeInfo->runTime;                   // +0x18
    m_Radius74 = typeInfo->radius;                     // +0x10

    // FUN_004f7af0 inlined (where the one RefCount increment happens).
    if (IsAlive() != 0)
        LinkToTypeList();

    return (unsigned char)((m_ParticleFlags >> 4) & 1);
}

void CParticleEffect::Kill()
{
    // LAB_004f84d0 -- slot +4 of both particle tables (.rdata 0x005d9ad8, 0x005dd148).
    if (m_FXEffect == nullptr)
    {
        LinkToTypeList();
        FreezeToWorld();
        m_EffectFlags = (unsigned char)(m_EffectFlags | EFFECT_FLAG_DEACTIVATED);
        return;
    }

    LinkToTypeList();

    if (m_EngineIndex != -1)
    {
        if (WatchedObject() == nullptr)
        {
            // The watched object is gone: dead, then on to the fade-out below. (The link is a
            // no-op by now.)
            LinkToTypeList();
            FreezeToWorld();
            m_EffectFlags = (unsigned char)(m_EffectFlags | EFFECT_FLAG_DEACTIVATED);
        }
        else
        {
            // Not marked dead: it keeps drawing while the alchemy effect winds down.
            FreezeToWorld();
        }
    }

    // The remaining run time outside [0, 1] is pinned to 1.0; a NaN is left alone.
    if (m_RunTime78 < 0.0f || m_RunTime78 > 1.0f)
        m_RunTime78 = 1.0f;

    // Stop emitting, let the live particles finish.
    m_FXEffect->DestroyNodes(reinterpret_cast<void*>(1));
}

void CParticleEffect::SetIntensity(float intensity)
{
    // LAB_004f8c20. Nothing without the IFxEffect; otherwise the value is clamped to [0, 1]
    // (NaN passes through) and handed on as the raw float dword.
    IFxEffect* const fx = m_FXEffect;
    if (fx == nullptr)
        return;
    float value;
    value = intensity;
    if (value < 0.0f)
        value = EFFECT_FLOAT_ZERO;
    else if (value > 1.0f)
        value = EFFECT_FLOAT_ONE;
    ForwardAlchemyEffectFloat(fx, &IFxEffect::SetOuterTime, value);
}

unsigned char CParticleEffect::UpdateVisibility(float dt, CSpaceCamera* cam)
{
    // FUN_004f86c0. Dt is not read.
    if (GetGameOption(GAME_OPT_PARTICLES) == 0)
        return 0;

    ICamera* const camIface = AsCamera(cam);

    // A watched gameobj of m_ManagerKind 1 or 2.
    CClientGameobj* const watched = static_cast<CClientGameobj*>(WatchedObject());
    if (watched != nullptr && (watched->m_ManagerKind == ClientGameobjKind::SHIP || watched->m_ManagerKind == ClientGameobjKind::SOLAR))
    {
        // A fully cloaked equipped object hides the effect (NaN does not).
        CObject const* const obj = watched->Cobject();
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ) &&
            static_cast<CEqObj const*>(obj)->m_CloakPercent >= 1.0f)
            return 0;

        // Only with a field controller (DAT_00675244).
        CNebulaEffect* const field = GetSpaceFieldController();
        if (field != nullptr)
        {
            float drawStateB = 0.0f;
            unsigned const drawStateA = watched->GetNebula(&drawStateB);
            if (drawStateA == 0)
            {
                // Outside every field while the camera is fully inside one.
                if (GetSpaceFieldEnclosure() == FIELD_ENCLOSURE_INSIDE)
                    return 0;
            }
            else
            {
                // Inside another field than the camera's.
                if (drawStateA != (unsigned)reinterpret_cast<uintptr_t>(field))
                    return 0;

                Transform world;
                GetWorldTransform(&world);
                const Vector* const camPos = camIface->GetPosition();

                // Each difference is rounded to a float, the sum is unrounded; only strictly
                // beyond the radius (DAT_00675248) hides the effect.
                float const dx = world.translation.x - camPos->x;
                float const dy = world.translation.y - camPos->y;
                float const dz = world.translation.z - camPos->z;
                double const distSq = ((double)dz * dz + (double)dy * dy) +
                                      (double)dx * dx;
                if (distSq > (double)GetSpaceFieldRadiusSq())
                    return 0;
            }
        }
    }

    // Below the perf level (or unordered) returns the visibility bit untouched.
    if (!(m_Priority >= GetPerfGenericEffectPerf()))
        return (unsigned char)(m_ParticleFlags & PARTICLE_FLAG_VISIBLE);

    Vector worldPos;
    float const radius = GetWorldPos(&worldPos);

    Transform const* const viewXform =
        camIface->GetViewTransform();
    Vector viewPos;
    ParticleMath()->TransformXform(viewPos, *viewXform, worldPos);

    // On only when ZNear is strictly (ordered) below the far edge.
    float const negZ = -viewPos.z;
    float const farEdge = negZ + radius;
    if (!(camIface->GetZNear() < farEdge))
        return (unsigned char)(m_ParticleFlags & PARTICLE_FLAG_VISIBLE);

    // No null test on the type info here. The pbubble threshold, unrounded, must be strictly
    // greater than the near distance.
    EffectTypeInfo const* const typeInfo =
        EffectTypeInfoByIndex((int)m_EffectTypeID);
    double const nearDistance = (double)negZ - radius;
    double const threshold =
        ((double)typeInfo->pbubbleFar - typeInfo->pbubbleNear) *
            (1.0 - (double)GetPerfGenericEffectPerf()) +
        typeInfo->pbubbleNear;
    if (!(threshold > nearDistance))
        return (unsigned char)(m_ParticleFlags & PARTICLE_FLAG_VISIBLE);

    // ALCHEMY_LOD: a false LOD blend zeroes +0x80 and leaves the visibility bit as it is.
    if (GetGameOption(GAME_OPT_ALCHEMY_LOD) != 0)
    {
        if (!EffectTypeLODBlend((int)m_EffectTypeID, camIface, negZ,
                                &m_LOD))
        {
            m_LOD = 0.0f;
            return (unsigned char)(m_ParticleFlags & PARTICLE_FLAG_VISIBLE);
        }
    }

    // The two side planes against the radius; inside only when the distance is below or equal.
    double const distX = std::fabs((double)viewPos.x) * cam->m_PlaneX.x +
                         (double)viewPos.z * cam->m_PlaneX.z;
    unsigned char inside = 0;
    if (distX <= radius)
    {
        double const distY = std::fabs((double)viewPos.y) * cam->m_PlaneY.y +
                             (double)viewPos.z * cam->m_PlaneY.z;
        if (distY <= radius)
            inside = 1;
    }
    m_ParticleFlags = (unsigned char)((m_ParticleFlags & ~PARTICLE_FLAG_VISIBLE) | inside);
    return (unsigned char)(m_ParticleFlags & PARTICLE_FLAG_VISIBLE);
}

unsigned char CParticleEffect::TickDraw(float dt, CSpaceCamera* cam)
{
    // FUN_004f8a20. Cam is not read.
    if (GetGameOption(GAME_OPT_PARTICLES) == 0)
        return 0;

    if (ShouldSkipLocalServerTick())
        return 1;

    // +0x7c is read once. Without the start bit (0x10) the effect is finished.
    unsigned char const flags = m_ParticleFlags;
    bool finished = true;
    if ((flags & PARTICLE_FLAG_STARTED) != 0)
    {
        finished = false;
        // A run time above zero counts down by Dt; the unrounded result at or below zero
        // finishes the effect.
        if (m_RunTime78 > 0.0f)
        {
            double const left = (double)m_RunTime78 - dt;
            m_RunTime78 = (float)left;
            if (left <= 0.0)
                finished = true;
        }
        // With the ale bit (4), a finished IFxEffect also finishes it.
        if (!finished && (flags & PARTICLE_FLAG_FX_CREATED) != 0 &&
            (unsigned char)m_FXEffect->IsFinished(reinterpret_cast<void*>(4)) != 0)
            finished = true;
    }
    if (finished)
    {
        LinkToTypeList();
        FreezeToWorld();
        m_EffectFlags = (unsigned char)(m_EffectFlags | EFFECT_FLAG_DEACTIVATED);
        return 0;
    }

    EffectTypeInfo const* const typeInfo =
        EffectTypeInfoByIndex((int)m_EffectTypeID);
    if (typeInfo == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_EffectCpp, 0x4c8,
              "effect shouldnt have gotten created w/o type info");
        return 0;
    }

    // Neither UPDATE_OFFSCREEN nor visible (+0x7c re-read) -> 0.
    if (typeInfo->updateOffscreen == 0 && (m_ParticleFlags & PARTICLE_FLAG_VISIBLE) == 0)
        return 0;

    if (CreateAlchemyNodes() == 0)
    {
        Kill();
        return 0;
    }

    if (m_FXEffect == nullptr)
        return 1;

    Transform world;
    GetWorldTransform(&world);
    SetLOD(m_LOD);
    IFxEffect* const fx = m_FXEffect;
    fx->SetTransform(0, &world);
    fx->ComposeTransforms(nullptr);
    // IFxEffect slots take their float argument as the raw dword.
    fx->Update(BitCast<void*>(dt));
    return 1;
}

unsigned char CParticleEffect::BuildGeometry(CSpaceCamera* cam)
{
    // FUN_004f8be0: the visibility bit is cleared first, before the option test.
    m_ParticleFlags = (unsigned char)(m_ParticleFlags & ~PARTICLE_FLAG_VISIBLE);
    if (GetGameOption(GAME_OPT_PARTICLES) == 0)
        return 0;
    if (m_FXEffect != nullptr)
        m_FXEffect->Draw(cam);
    return 1;
}

void CParticleEffect::SetLOD(float lod)
{
    // LAB_004f8c80: the same [0, 1] clamp as SetIntensity (NaN passes through).
    IFxEffect* const fx = m_FXEffect;
    if (fx == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_EffectCpp, 0x511,
              "Trying to set LOD on effect that does not exist - ADO");
        return;
    }
    float value;
    value = lod;
    if (value < 0.0f)
        value = EFFECT_FLOAT_ZERO;
    else if (value > 1.0f)
        value = EFFECT_FLOAT_ONE;
    ForwardAlchemyEffectFloat(fx, &IFxEffect::SetLODInput, value);
}

float CParticleEffectCruise::GetWorldPos(Vector* out)
{
    // FUN_004f91c0. The unrounded product strictly below 10.0 becomes 10.0f.
    double const product = (double)m_CruiseScale * m_Radius74;
    float radius = (float)product;
    if (product < 10.0)
        radius = 10.0f;

    Transform world;
    GetWorldTransform(&world);
    *out = world.translation;
    return radius;
}

void CParticleEffectCruise::SetIntensity(float scale)
{
    // FUN_004f92f0: the scale is stored unclamped; the effect gets SetIntensity's clamp.
    m_CruiseScale = scale;
    IFxEffect* const fx = m_FXEffect;
    if (fx == nullptr)
        return;
    float value;
    value = scale;
    if (value < 0.0f)
        value = EFFECT_FLOAT_ZERO;
    else if (value > 1.0f)
        value = EFFECT_FLOAT_ONE;
    ForwardAlchemyEffectFloat(fx, &IFxEffect::SetOuterTime, value);
}

unsigned char CParticleEffectCruise::UpdateVisibility(float dt, CSpaceCamera* cam)
{
    // FUN_004f9270: +0x80 saved first, then the base visibility (a direct call). A hidden
    // effect whose saved +0x80 was above zero stays visible while +0x80 fades out, clamped at 0.
    float const savedLOD = m_LOD;
    unsigned char const visible = CParticleEffect::UpdateVisibility(dt, cam);
    m_ParticleFlags = (unsigned char)((m_ParticleFlags & ~PARTICLE_FLAG_VISIBLE) | (visible & 1u));
    if (!((m_ParticleFlags & PARTICLE_FLAG_VISIBLE) == 0 && savedLOD > 0.0f))
        return (unsigned char)(m_ParticleFlags & PARTICLE_FLAG_VISIBLE);

    double faded = (double)savedLOD - (double)dt * 0.5;
    if (faded < 0.0)
        faded = 0.0;
    m_LOD = (float)faded;
    m_ParticleFlags = (unsigned char)(m_ParticleFlags | PARTICLE_FLAG_VISIBLE);
    return (unsigned char)(m_ParticleFlags & PARTICLE_FLAG_VISIBLE);
}

CParticleEffect::~CParticleEffect()
{
    if ((m_ParticleFlags & PARTICLE_FLAG_FX_CREATED) != 0)
        CleanupAlchemy();
    if ((m_ParticleFlags & PARTICLE_FLAG_ARCH_REF) != 0 && m_Vis != nullptr)
        m_Vis->Release();
}

CParticleEffect* ParticleEffectCreate()
{
    // LAB_004f6e70: FUN_004f79a0(0x84) (the Heap pool), then FUN_004f8060(0).
    void* const mem = EffectAlloc(0x84);
    if (mem == nullptr)
        return nullptr;
    return ::new (mem) CParticleEffect(0);
}

CParticleEffect* ParticleEffectCreateCruise()
{
    // Inlined in FUN_00528980: FUN_004f79a0(0x90), vptr PTR_FUN_005dd144. The retail size goes
    // to malloc; the sized delete passes sizeof (not 0x84), so it goes to free.
    static_assert(sizeof(CParticleEffectCruise) <= 0x90 && sizeof(CParticleEffectCruise) != 0x84,
                  "the cruise effect fits the retail allocation and is freed with free()");
    void* const mem = EffectAlloc(0x90);
    if (mem == nullptr)
        return nullptr;
    CParticleEffectCruise* effect = static_cast<CParticleEffectCruise*>(mem);
    ::new (effect) CParticleEffectCruise();
    return effect;
}

CParticleEffect* ParticleEffectCreateJump()
{
    // LAB_005033a0: FUN_004f79a0(0x84), FUN_004f8060(0x25), vptr PTR_FUN_005daac4.
    void* const mem = EffectAlloc(0x84);
    if (mem == nullptr)
        return nullptr;
    CParticleEffect* const effect = static_cast<CParticleEffect*>(mem);
    ::new (effect) CJumpParticleEffect();
    return effect;
}

CParticleEffect* ParticleTunnelCreate()
{
    // LAB_00513440 / LAB_005134a0: FUN_004f79a0(0x84), FUN_004f8060(0), vptr PTR_FUN_005db770.
    void* const mem = EffectAlloc(0x84);
    if (mem == nullptr)
        return nullptr;
    CParticleEffect* const effect = static_cast<CParticleEffect*>(mem);
    ::new (effect) CParticleTunnel();
    return effect;
}

namespace
{
    // .rdata 0x005d9a74 (0.4f): the fade duration both halves pass, and the timer's seed twice.
    constexpr float CAMERA_PARTICLES_FADE_TIME = 0.4f;
    // .rdata 0x005d9a7c / 0x005d9a78: the near and far distances of Start's fade factor.
    constexpr float CAMERA_PARTICLES_NEAR_DISTANCE = 2000.0f;
    constexpr float CAMERA_PARTICLES_FAR_DISTANCE = 3000.0f;
    // The colour both fades are given.
    float const g_CameraParticlesWhite[3] = {1.0f, 1.0f, 1.0f};


} // namespace

unsigned char CCameraParticles::Start(EffectArch* arch)
{
    // LAB_004f8e10.
    Transform world;
    GetWorldTransform(&world);

    // Stored before the test.
    CSpaceCamera* const camera = static_cast<CSpaceCamera*>(GetClientSoundListenerObject());
    this->m_Camera = camera;
    if (camera != nullptr)
    {
        const Vector* const camPos =
            AsCamera(camera)->GetPosition();
        float const dx = camPos->x - world.translation.x;
        float const dy = camPos->y - world.translation.y;
        float const dz = camPos->z - world.translation.z;
        float const distance = std::sqrt(dz * dz + dx * dx + dy * dy);
        float const factor = (distance - CAMERA_PARTICLES_NEAR_DISTANCE) /
                             (CAMERA_PARTICLES_FAR_DISTANCE - CAMERA_PARTICLES_NEAR_DISTANCE);

        // A NaN factor gives 0.
        m_StartOpaque = (unsigned char)((factor <= 0.0f) ? 1 : 0);
        if (m_StartOpaque == 0)
        {
            // Strictly greater returns 0 before anything is linked or faded.
            if (factor > 1.0f)
                return 0;
            m_Timer = factor * m_Timer;
        }
    }

    LinkToTypeList();

    FadeOutColoured(g_CameraParticlesWhite, CAMERA_PARTICLES_FADE_TIME);

    // LAB_004f7ab0's body inlined; returns 1.
    return CEffectBase::Start(arch);
}

float CCameraParticles::GetWorldPos(Vector* out)
{
    // LAB_004f8df0.
    *out = {0.0f, 0.0f, 0.0f};
    return 100.0f;
}

unsigned char CCameraParticles::TickDraw(float dt, CSpaceCamera* cam)
{
    // LAB_004f8fd0. A Start camera that is not the one drawing re-seeds the timer.
    if (m_Camera != nullptr && m_Camera != cam)
        m_Timer = CAMERA_PARTICLES_FADE_TIME + CAMERA_PARTICLES_FADE_TIME;

    // Every return is the negation of the opaque test. An opaque fade goes straight to the
    // fade-in and the kill.
    if (!IsFadeOpaque())
    {
        // A timer that is not above zero (or NaN) keeps the effect alive and does nothing.
        if (!(m_Timer > 0.0f))
            return 1;
        // NaN also returns 1.
        m_Timer = m_Timer - dt;
        if (!(m_Timer <= 0.0f))
            return 1;
    }

    FadeInColoured(g_CameraParticlesWhite, CAMERA_PARTICLES_FADE_TIME, m_StartOpaque != 0);

    // FUN_004f7bd0's body inlined.
    CEffectBase::Kill();
    return 0;
}

CCameraParticles::CCameraParticles() : CEffectBase(EFT_CODE_PROJ_EFFECT)
{
    m_Camera = nullptr;
    m_StartOpaque = 1;
    m_Timer = CAMERA_PARTICLES_FADE_TIME + CAMERA_PARTICLES_FADE_TIME;
}


CEffectBase* CameraParticlesCreate()
{
    // LAB_004f6e40: FUN_004f79a0(0x78), then FUN_004f8d00.
    void* const mem = EffectAlloc(sizeof(CCameraParticles));
    if (mem == nullptr)
        return nullptr;
    return ::new (mem) CCameraParticles();
}

namespace
{
    CGameLight* CreateEffectGameLight()
    {
        // LAB_00513480 (slot 2 of every factory).
        void* const mem = GameLightHeapAlloc(0x12c);
        if (mem == nullptr)
            return nullptr;
        return GameLightConstruct(static_cast<CGameLight*>(mem));
    }
}

CEffectBase* CStandardCliEffectFactory::CreateParticle() const { return ParticleEffectCreate(); }
ISoundSource* CStandardCliEffectFactory::CreateSound() const { return CreateClientSoundSource3D(); }
CGameLight* CStandardCliEffectFactory::CreateLight() const { return CreateEffectGameLight(); }
CEffectBase* CJumpCliEffectFactory::CreateParticle() const { return ParticleEffectCreateJump(); }
CEffectBase* CCameraCliEffectFactory::CreateParticle() const { return CameraParticlesCreate(); }
ISoundSource* CCameraCliEffectFactory::CreateSound() const { return CreateClientSoundSource(); }
CEffectBase* CTunnelCliEffectFactory::CreateParticle() const { return ParticleTunnelCreate(); }

ISoundSource* CJumpCliEffectFactory::CreateSound() const { return CreateClientSoundSource3D(); }
CGameLight* CJumpCliEffectFactory::CreateLight() const { return CreateEffectGameLight(); }
CGameLight* CCameraCliEffectFactory::CreateLight() const { return CreateEffectGameLight(); }
ISoundSource* CTunnelCliEffectFactory::CreateSound() const { return CreateClientSoundSource(); }
CGameLight* CTunnelCliEffectFactory::CreateLight() const { return CreateEffectGameLight(); }

CStandardCliEffectFactory const CLI_EFFECT_FACTORY_C60;
CJumpCliEffectFactory const CLI_EFFECT_FACTORY_JUMP;
CCameraCliEffectFactory const CLI_EFFECT_FACTORY_CAMERA_PARTICLES;
CTunnelCliEffectFactory const CLI_EFFECT_FACTORY_TUNNEL;

unsigned char CreateEffectCompanionAlive(void* companionLocal)
{
    // FUN_00503330 — this = &{arch, sound, particle, light}. No test of `this`; every caller
    // passes an embedded companion's address.
    EffectCompanion const* const companion = static_cast<EffectCompanion const*>(companionLocal);
    CEffectBase* particle = companion->m_Effect;
    if (particle != nullptr && (particle->m_EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
        return 1;
    ISoundSource* sound = companion->m_Sound;
    if (sound != nullptr && sound->IsActive() != 0)
        return 1;
    CGameLight* light = companion->m_Light;
    if (light != nullptr)
    {
        // No animation keys → alive.
        if (light->m_Anim.m_Keys == nullptr)
            return 1;
    }
    return 0;
}

unsigned char CliCreateEffectOneShot(EffectArch* effectArch, CClientGameobj* listOwner,
                                     int engineIndex, Transform const* localXform,
                                     EffectCompanion* companionOut)
{
    return CLI_EFFECT_FACTORY_C60.CreateEffectOneShotOn(effectArch, listOwner, engineIndex,
                                                       localXform, companionOut);
}

unsigned char CCliEffectFactory::CreateEffectOneShotOn(EffectArch* effectArch, CClientGameobj* listOwner,
                                                       int engineIndex, Transform const* localXform,
                                                       EffectCompanion* companionOut) const
{
    // FUN_00503070 (on the factory).
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0 || effectArch == nullptr)
        return 0;

    CEffectBase* particle = nullptr;
    ISoundSource* sound = nullptr;
    CGameLight* light = nullptr;

    if (GetGameOption(GAME_OPT_PARTICLES) != 0 && effectArch->m_VisEffect != nullptr &&
        effectArch->m_VisEffect->m_Nickname[0] != '\0')
    {
        particle = CreateParticle();
    }
    if (effectArch->m_SndEffect != nullptr)
        sound = CreateSound();
    if (effectArch->m_LgtRadius > 0.0f)
        light = CreateLight();

    // ListOwner is a CliProjectile or a Gameobj.
    if (particle != nullptr)
        particle->Attach(listOwner, engineIndex, localXform);
    if (sound != nullptr && localXform != nullptr)
        sound->SetPose(engineIndex, localXform);
    if (light != nullptr && localXform != nullptr)
        light->AttachLocalXform(engineIndex, localXform);

    if (particle != nullptr)
    {
        if (particle->Start(effectArch) == 0)
        {
            particle->Release();
            particle = nullptr;
        }
    }
    if (sound != nullptr)
    {
        sound->SetLooping((unsigned char)(effectArch->m_Flags & 1));
        if (effectArch->m_SndEffect == nullptr ||
            sound->Start(effectArch->m_SndEffect, 0) == 0)
        {
            sound->Release();
            sound = nullptr;
        }
    }
    if (light != nullptr)
    {
        light->SetType(LIGHT_POINT, true);
        unsigned char const rgb[3] = {effectArch->m_LgtColorR, effectArch->m_LgtColorG,
                                      effectArch->m_LgtColorB};
        light->SetColorBytesAlt(rgb);
        light->SetRadius(effectArch->m_LgtRadius);
        if (!light->CGameLight::Enable())
        {
            light->Release();
            light = nullptr;
        }
        else if (effectArch->m_LgtEffectLen != 0)
        {
            Light::CAnimationArch* anim = GameLightFindAnimByName(effectArch->m_LgtEffect);
            if (anim != nullptr)
                light->AttachAnim(anim, effectArch->m_LgtRangeScale,
                                  effectArch->m_LgtTimeScale, 0.0f);
        }
    }

    unsigned char localCompanionBytes[0x10];
    EffectCompanion* const localCompanion = reinterpret_cast<EffectCompanion*>(localCompanionBytes);
    std::memset(localCompanionBytes, 0, sizeof(localCompanionBytes));
    localCompanion->m_EffectArch = effectArch;
    localCompanion->m_Sound = sound;
    localCompanion->m_Effect = particle;
    localCompanion->m_Light = light;

    if (CreateEffectCompanionAlive(localCompanion) == 0)
    {
        if (particle != nullptr)
            particle->Release();
        if (sound != nullptr)
            sound->Release();
        if (light != nullptr)
            light->Release();
        return 0;
    }

    if (companionOut != nullptr)
    {
        // FUN_00502d90.
        std::memset(companionOut, 0, sizeof(*companionOut));
        companionOut->m_EffectArch = effectArch;
        companionOut->m_Sound = sound;
        companionOut->m_Effect = particle;
        companionOut->m_Light = light;
        if (particle != nullptr)
            particle->AddRef();
        if (sound != nullptr)
            sound->AddRef();
        if (light != nullptr)
            light->AddRef();
    }

    if (listOwner != nullptr)
        listOwner->m_EffectList.Insert(localCompanion);

    if (particle != nullptr)
        particle->Release();
    if (sound != nullptr)
        sound->Release();
    if (light != nullptr)
        light->Release();
    return 1;
}

unsigned char CliCreateEffectWorldOneShot(EffectArch* effectArch, Transform const* localXform,
                                          float const* pos3, EffectCompanion* companionOut)
{
    return CLI_EFFECT_FACTORY_C60.CreateEffectWorldOneShotOn(effectArch, localXform, pos3,
                                                            companionOut);
}

unsigned char CCliEffectFactory::CreateEffectWorldOneShotOn(EffectArch* effectArch,
                                                            Transform const* localXform,
                                                            float const* pos3,
                                                            EffectCompanion* companionOut) const
{
    // FUN_00503f40. The effects option off and a null EffectArch return 0; neither pointer
    // argument is tested.
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0 || effectArch == nullptr)
        return 0;

    CEffectBase* particle = nullptr;
    ISoundSource* sound = nullptr;
    CGameLight* light = nullptr;

    if (GetGameOption(GAME_OPT_PARTICLES) != 0 && effectArch->m_VisEffect != nullptr &&
        effectArch->m_VisEffect->m_Nickname[0] != '\0')
    {
        particle = CreateParticle();
    }
    if (effectArch->m_SndEffect != nullptr)
        sound = CreateSound();
    if (effectArch->m_LgtRadius > 0.0f)
        light = CreateLight();

    if (particle != nullptr)
        particle->m_LocalXform = *localXform;

    // A plain (non-3D) Source from DAT_00674c5c's factory ignores the position.
    if (sound != nullptr)
    {
        sound->SetPosition(const_cast<float*>(&localXform->translation.x));
        sound->SetVelocity(reinterpret_cast<const Vector*>(pos3));
    }

    if (light != nullptr)
    {
        if ((int)light->m_EngineIndex == -1)
        {
            light->SetTransform(&localXform->rotation.e[0][0], &localXform->translation);
        }
        else
        {
            light->m_LocalXform = *localXform;
        }
        light->SetFreeMotionOffset(pos3);
    }

    // Pos3 is the particle's frozen velocity.
    if (particle != nullptr)
    {
        Vector* const velocity = &particle->m_FrozenVelocity;
        *velocity = {pos3[0], pos3[1], pos3[2]};
    }

    // The factory's class decides (CameraParticles for DAT_00674c5c).
    if (particle != nullptr)
    {
        if (particle->Start(effectArch) == 0)
        {
            particle->Release();
            particle = nullptr;
        }
    }
    if (sound != nullptr)
    {
        sound->SetLooping((unsigned char)(effectArch->m_Flags & 1));
        if (effectArch->m_SndEffect == nullptr ||
            sound->Start(effectArch->m_SndEffect, 0) == 0)
        {
            sound->Release();
            sound = nullptr;
        }
    }
    if (light != nullptr)
    {
        light->SetType(LIGHT_POINT, true);
        unsigned char const rgb[3] = {effectArch->m_LgtColorR, effectArch->m_LgtColorG,
                                      effectArch->m_LgtColorB};
        light->SetColorBytesAlt(rgb);
        light->SetRadius(effectArch->m_LgtRadius);
        if (!light->CGameLight::Enable())
        {
            light->Release();
            light = nullptr;
        }
        else if (effectArch->m_LgtEffectLen != 0)
        {
            Light::CAnimationArch* anim = GameLightFindAnimByName(effectArch->m_LgtEffect);
            if (anim != nullptr)
                light->AttachAnim(anim, effectArch->m_LgtRangeScale,
                                  effectArch->m_LgtTimeScale, 0.0f);
        }
    }

    unsigned char localCompanionBytes[0x10];
    EffectCompanion* const localCompanion = reinterpret_cast<EffectCompanion*>(localCompanionBytes);
    std::memset(localCompanionBytes, 0, sizeof(localCompanionBytes));
    localCompanion->m_EffectArch = effectArch;
    localCompanion->m_Sound = sound;
    localCompanion->m_Effect = particle;
    localCompanion->m_Light = light;

    if (CreateEffectCompanionAlive(localCompanion) == 0)
    {
        if (particle != nullptr)
            particle->Release();
        if (sound != nullptr)
            sound->Release();
        if (light != nullptr)
            light->Release();
        return 0;
    }

    if (companionOut != nullptr)
    {
        std::memset(companionOut, 0, sizeof(*companionOut));
        companionOut->m_EffectArch = effectArch;
        companionOut->m_Sound = sound;
        companionOut->m_Effect = particle;
        companionOut->m_Light = light;
        if (particle != nullptr)
            particle->AddRef();
        if (sound != nullptr)
            sound->AddRef();
        if (light != nullptr)
            light->AddRef();
    }

    // No list insert (unlike FUN_00503070).
    if (particle != nullptr)
        particle->Release();
    if (sound != nullptr)
        sound->Release();
    if (light != nullptr)
        light->Release();
    return 1;
}

// FUN_00514070 (on the factory) -- an empty id gives false; else
// FUN_00503070 on the same factory with FindEffectArch(Id).
unsigned char CCliEffectFactory::CreateEffectFromID(IDString const* id, CClientGameobj* listOwner,
                                                     int engineIndex, Transform const* xform,
                                                     EffectCompanion* companionOut) const
{
    if (id->IsEmpty())
        return 0;
    return CreateEffectOneShotOn(FindEffectArch(&id->m_ID), listOwner, engineIndex, xform,
                                 companionOut);
}

// FUN_00515dd0 (on the factory) -- the world-space twin of FUN_00514070:
// an empty id gives false, else FUN_00503f40 with FindEffectArch(Id).
unsigned char CCliEffectFactory::CreateWorldEffectFromID(IDString const* id, Transform const* xform,
                                                          float const* pos3,
                                                          EffectCompanion* companionOut) const
{
    if (id->IsEmpty())
        return 0;
    return CreateEffectWorldOneShotOn(FindEffectArch(&id->m_ID), xform, pos3, companionOut);
}
