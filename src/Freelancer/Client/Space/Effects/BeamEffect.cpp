// The beam effect: ctor, start/kill, visibility and per-frame update, and the camera-facing
// billboard geometry it builds for a laser beam.
//
// The class and its archetype blob are declared in BeamEffect.h; the equipment code that drives
// beams (launchers, guns) is in CliLauncher.cpp.
//
// Retail: freelancer.exe, Client\space\Effect.cpp (class BeamEffect).

#include "BeamEffect.h"

#include "EffectBase.h"
#include "EffectTypes.h"
#include "EffectTypeBucket.h"
#include "EffectVertexBatch.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUDTarget.h"     // HUDTransformPoint (FUN_004e7090)
#include "Core/PerfOptions.h"
#include "Common/Graphics/ShapeDB.h"
#include "Common/Graphics/VisEffectArch.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Common/Csys.h"
#include "EngBase/EngBase.h"
#include "Space/Cameras/SpaceCamera.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <new>

int g_BeamEffectLiveCount = 0;
void* g_BeamEffectTexture = nullptr;

// Helpers local to this file.
namespace
{
    constexpr float ZERO = 0.0f;
    constexpr float HALF = 0.5f;
    constexpr float ONE = 1.0f;
    constexpr float UV_CORE = 0.75f;     // 0x3f400000
    constexpr float UV_MID = 0.25f;      // 0x3e800000
    constexpr float UV_U_ALT0 = 0.55f;    // 0x3f0ccccd
    constexpr float UV_U_ALT1 = 0.45f;    // 0x3ee66666
    constexpr double BYTE_SCALE = 255.0; // DAT_005c89c0
    constexpr float LIFETIME_INTENSITY_CAP = 0.3f; // DAT_006129cc
    constexpr float PROGRESS_LENGTH_PAD = 7.5f; // DAT_005d9e0c
    constexpr float PROGRESS_FALLBACK = 50.0f; // DAT_005d440c

    bool BeamGeometryOptionEnabled()
    {
        // FUN_005792b0(0x26) == GAME_OPT_PARTICLES.
        return GetGameOption(GAME_OPT_PARTICLES) != 0;
    }

    CI3DMathEngine* EffectMath()
    {
        if (g_EffectMathEngine == nullptr)
            g_EffectMathEngine = Acquire3DMathEngine();
        return g_EffectMathEngine;
    }

    void SetVec(Vector* out, float x, float y, float z)
    {
        *out = {x, y, z};
    }

    // The builders' inline colour: Scale * colour * 255.0 in double, truncated, and only the
    // low byte stored -- no clamp.
    unsigned char ColorByte(float component, float scale)
    {
        double const v = (double)scale * (double)component * BYTE_SCALE;
        return (unsigned char)(long)v;
    }

    void SetBatchColorRGB(EffectVertexBatch* batch, float scale, float r, float g, float b)
    {
        // DAT_00674cac..DAT_00674caf.
        batch->m_ColorR = ColorByte(r, scale);
        batch->m_ColorG = ColorByte(g, scale);
        batch->m_ColorB = ColorByte(b, scale);
        batch->m_ColorA = 0xff;
    }
} // namespace

// FUN_004f9540
CBeamEffect::CBeamEffect(unsigned typeID) : CEffectBase(typeID)
{
    m_Arch = nullptr;
    m_BeamFlags = 0;
    m_CullRadius = 50.0f;
    m_Age = -1.0f;
    m_FadeTimeLeft = -1.0f;
    m_ExtendTime = 0.1f;
    g_BeamEffectLiveCount = g_BeamEffectLiveCount + 1;
}


// FUN_004f9510 (slot +0x20) around FUN_004f9450.
CBeamEffect::~CBeamEffect()
{
    g_BeamEffectLiveCount = g_BeamEffectLiveCount - 1;
}


// LAB_004f9600 — vtable[0] start(EffectArch*).
unsigned char CBeamEffect::Start(EffectArch* effectArch)
{
    // No null test on the arch.
    BeamEffectArch* const beamArch = effectArch->m_VisBeam;
    m_Arch = beamArch;
    if (beamArch == nullptr)
        return 0;

    // Retail hardcodes EFT_CODE_PROJ_EFFECT (0x2c) for the beam bucket.
    constexpr unsigned BEAM_EFFECT_TYPE_ID = EFT_CODE_PROJ_EFFECT;
    m_EffectTypeID = BEAM_EFFECT_TYPE_ID;
    EffectTypeInfo* typeInfo = EffectTypeInfoByIndex((int)BEAM_EFFECT_TYPE_ID);
    if (typeInfo != nullptr)
        m_Priority = typeInfo->priority;

    m_EffectFlags = (unsigned char)(m_EffectFlags & ~EFFECT_FLAG_DEACTIVATED);
    // Inlined FUN_004f7af0.
    LinkToTypeList();

    // Already resolved once (DAT_00674f54).
    if (g_BeamEffectTexture != nullptr)
        return 1;

    // "code_beam" from the effect ShapeDB (DAT_00674f24); a miss is FDUMPed by Find.
    TexShape const* shape = g_EffectShapeDB.Find("code_beam", g_ShapeDBHeaderLower);
    g_BeamEffectTexture = shape != nullptr ? static_cast<void*>(const_cast<TexShape*>(shape))
                                           : nullptr;

    if (g_BeamEffectTexture != nullptr)
        return 1;

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
          "E:\\FL\\Scratch\\Source\\Client\\space\\Effect.cpp", 0x5df,
          "texture ( code_beam ) for BeamEffect not found");

    // Texture miss: frozen and marked dead.
    LinkToTypeList();
    FreezeToWorld();
    m_EffectFlags = (unsigned char)(m_EffectFlags | EFFECT_FLAG_DEACTIVATED);
    return 0;
}

// Beams are created by FUN_0053f340 (CliLauncher.cpp) through FUN_004f79a0(0x84).

// LAB_004f9480 — slot +8, shared with ParticleEffect: the world translation out, returns +0x74.
// Retail inlines FUN_004f7ef0's body.
float CBeamEffect::GetWorldPos(Vector* out)
{
    Transform world;
    GetWorldTransform(&world);
    *out = world.translation;
    return m_CullRadius;
}

// LAB_004f97a0 — vtable[+0x04].
void CBeamEffect::Kill()
{
    if ((m_BeamFlags & BEAM_FLAG_HIT) != 0)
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
            LinkToTypeList();
            FreezeToWorld();
            m_EffectFlags = (unsigned char)(m_EffectFlags | EFFECT_FLAG_DEACTIVATED);
        }
        else
        {
            // FUN_004f7db0's body inlined; not marked dead.
            FreezeToWorld();
        }
    }

    // Below 0.0 or above the cap (DAT_006129cc) becomes the cap; exactly 0.0 and NaN are left
    // alone.
    if (m_FadeTimeLeft < 0.0f || m_FadeTimeLeft > LIFETIME_INTENSITY_CAP)
        m_FadeTimeLeft = LIFETIME_INTENSITY_CAP;
}

// LAB_004f9980 — vtable[+0x14].
unsigned char CBeamEffect::UpdateVisibility(float dt, CSpaceCamera* cam)
{
    // No code_beam texture: the visibility bit as it stands.
    if (g_BeamEffectTexture == nullptr)
        return (unsigned char)(m_BeamFlags & BEAM_FLAG_VISIBLE);

    // Below the perf level (or unordered) the beam is killed (FUN_004f7bd0 inlined).
    float const perf = GetPerfGenericEffectPerf();
    if (!(m_Priority >= perf))
    {
// FUN_004f7bd0 — Effect's own vtable slot +4 (kill / stop), shared by the base table
// 0x005d9aac, 0x005d9d84 and 0x005da3f8. Link if needed, then the FUN_004f7db0 body inlined
// (except that the empty-watcher branch calls FUN_004f7bd0 itself), then m_EffectFlags |= 2.
        CEffectBase::Kill();
        return (unsigned char)(m_BeamFlags & BEAM_FLAG_VISIBLE);
    }

    Vector worldPos;
    float const radius = GetWorldPos(&worldPos);

    ICamera* const camIface = AsCamera(cam);
    Transform const* const viewXform =
        camIface->GetViewTransform();
    Vector viewPos;
    EffectMath()->TransformXform(viewPos, *viewXform, worldPos);

    // The sphere's far edge must lie strictly beyond the near plane.
    float const negZ = -viewPos.z;
    float const farEdge = negZ + radius;
    if (!(camIface->GetZNear() < farEdge))
        return (unsigned char)(m_BeamFlags & BEAM_FLAG_VISIBLE);

    // The pbubble test: NegZ - Radius must be strictly inside Near + (Far - Near) * (1 - perf)
    // (NaN leaves).
    EffectTypeInfo const* const typeInfo =
        EffectTypeInfoByIndex((int)m_EffectTypeID);
    float const nearDistance = negZ - radius;
    float const threshold = (typeInfo->pbubbleFar - typeInfo->pbubbleNear) *
                                (float)(1.0 - (double)perf) +
                            typeInfo->pbubbleNear;
    if (!(threshold > nearDistance))
        return (unsigned char)(m_BeamFlags & BEAM_FLAG_VISIBLE);

    // The two side planes (camera +0x80/+0x88 and +0x90/+0x94): outside when the plane distance
    // is greater than the radius or NaN.
    float const distX = fabsf(viewPos.x) * cam->m_PlaneX.x + viewPos.z * cam->m_PlaneX.z;
    float const distY = fabsf(viewPos.y) * cam->m_PlaneY.y + viewPos.z * cam->m_PlaneY.z;
    if (!(distX <= radius) || !(distY <= radius))
    {
        m_BeamFlags = (unsigned char)(m_BeamFlags & ~BEAM_FLAG_VISIBLE);
        return (unsigned char)(m_BeamFlags & BEAM_FLAG_VISIBLE);
    }

    m_BeamFlags = (unsigned char)(m_BeamFlags | BEAM_FLAG_VISIBLE);
    return (unsigned char)(m_BeamFlags & BEAM_FLAG_VISIBLE);
}

// LAB_004f9c20 — vtable[+0x18].
unsigned char CBeamEffect::TickDraw(float dt, CSpaceCamera* cam)
{
    if (GetGameOption(GAME_OPT_PARTICLES) == 0)
        return 0;

    if (ShouldSkipLocalServerTick())
        return 1;

    // Below zero (or NaN) restarts at 0, else accumulates.
    if (!(m_Age >= 0.0f))
        m_Age = 0.0f;
    else
        m_Age = m_Age + dt;

    // No lifetime (<= 0 or NaN): keep drawing.
    if (!(m_FadeTimeLeft > 0.0f))
        return 1;

    // Still above zero (or NaN) after the tick: keep drawing.
    m_FadeTimeLeft = m_FadeTimeLeft - dt;
    if (!(m_FadeTimeLeft <= 0.0f))
        return 1;

    // FUN_004f7bd0 inlined, then the dead bit retail sets again (already set by the kill).
    CEffectBase::Kill();
    m_EffectFlags = (unsigned char)(m_EffectFlags | EFFECT_FLAG_DEACTIVATED);
    return 0;
}

// LAB_004fa0a0.
unsigned char CBeamEffect::BuildGeometry(CSpaceCamera* cam)
{
    m_BeamFlags = (unsigned char)(m_BeamFlags & ~BEAM_FLAG_VISIBLE);
    if (!BeamGeometryOptionEnabled())
        return 0;

    Transform stackXform;
    Transform* useXform = &m_LocalXform;

    // With a watched object (+0x44, and that minus eight, non-null) and an engine instance
    // (+0x40 != -1): instance transform x local; otherwise the local transform at +0x10.
    CWatchable const* const watched = m_Watcher.Target();
    if (watched != nullptr && reinterpret_cast<uintptr_t>(watched) - 8 != 0 &&
        m_EngineIndex != -1)
    {
        const float* const instanceRaw = (const float*)DALib::g_Engine->GetInstanceTransform(
            m_EngineIndex);
        EffectMath()->MulTransform(stackXform, *reinterpret_cast<Transform const*>(instanceRaw),
                                   m_LocalXform);
        useXform = &stackXform;
    }

    // T = +0x78 / +0x80 only when strictly below (ordered), else 1.
    float t = 1.0f;
    if (m_Age < m_ExtendTime)
        t = m_Age / m_ExtendTime;

    // With +0x7c above 0, intensity = +0x7c / 0.3f; the unrounded quotient at or below 0
    // returns 0.
    float intensity = 1.0f;
    if (m_FadeTimeLeft > 0.0f)
    {
        double const quotient = (double)m_FadeTimeLeft / 0.3f;
        intensity = (float)quotient;
        if (quotient <= 0.0)
            return 0;
    }

    BeamEffectArch* const arch = this->m_Arch;

    if ((m_BeamFlags & BEAM_FLAG_HIT) != 0)
    {
        BuildSingleSegment(useXform, 0.0f, intensity);
        return 1;
    }
    if (t == 0.0f)
    {
        BuildSingleSegment(useXform, 0.0f, intensity);
        return 1;
    }

    if (arch->m_SegmentMode == 0)
        BuildSingleSegment(useXform, t, intensity);
    else if (arch->m_SegmentMode == 1)
        BuildMultiSegment(useXform, t, intensity);
    return 1;
}

// FUN_004fa270 (returns 1).
int CBeamEffect::BuildSingleSegment(Transform const* worldXform, float t, float intensity)
{
    BeamEffectArch* const arch = this->m_Arch;
    EffectVertexBatch* const batch = &g_EffectVertexBatch;

    float nearR = arch->m_RadiusNear;
    if (t == 0.0f && (m_BeamFlags & BEAM_FLAG_USE_LOOK_DIR) != 0)
    {
        if (!IsFirstPersonCameraCurrent())
            nearR = arch->m_RadiusNearAlt;
    }

    float tipR = arch->m_RadiusTip;
    if (tipR < nearR)
        tipR = nearR;

    // No clamps here (unlike FUN_004fb1e0). The Z sums round once at the store.
    float const delta0 = arch->m_Radius0 - nearR;
    float const delta1 = arch->m_Radius1 - nearR;
    float const endR = (float)((double)delta1 * t + nearR);
    float const startRNeg = (float)(-((double)delta0 * t + nearR));

    Vector worldT;
    worldT = worldXform->translation;

    // Local axis samples: cross arms in local XY, beam extent along local Z.
    Vector vx;
    SetVec(&vx, nearR, 0.0f, 0.0f);
    Vector vy;
    SetVec(&vy, 0.0f, nearR, 0.0f);
    Vector tipX;
    SetVec(&tipX, tipR, 0.0f, 0.0f);
    Vector tipY;
    SetVec(&tipY, 0.0f, tipR, 0.0f);
    Vector endZ;
    SetVec(&endZ, 0.0f, 0.0f, endR);
    Vector startZ;
    SetVec(&startZ, 0.0f, 0.0f, startRNeg);

    Vector xfPosX;
    Vector xfNegX;
    Vector xfPosY;
    Vector xfNegY;
    Vector xfTipPosX;
    Vector xfTipNegX;
    Vector xfTipPosY;
    Vector xfTipNegY;
    Vector xfEnd;   // stack +0x30 after transforms
    Vector xfStart; // stack +0x90
    Vector tmp;

    // The NearR axes and their negations go through HUDTransformPoint (FUN_004e7090)...
    HUDTransformPoint(worldXform, &xfPosX, &vx);
    SetVec(&tmp, -vx.x, -vx.y, -vx.z);
    HUDTransformPoint(worldXform, &xfNegX, &tmp);
    HUDTransformPoint(worldXform, &xfPosY, &vy);
    SetVec(&tmp, -vy.x, -vy.y, -vy.z);
    HUDTransformPoint(worldXform, &xfNegY, &tmp);

    // ...the rest through inlined TransformXform on DAT_00674f50 (re-acquired before each).
    EffectMath()->TransformXform(xfTipPosX, *worldXform, tipX);
    SetVec(&tmp, -tipX.x, -tipX.y, -tipX.z);
    EffectMath()->TransformXform(xfTipNegX, *worldXform, tmp);
    EffectMath()->TransformXform(xfTipPosY, *worldXform, tipY);
    SetVec(&tmp, -tipY.x, -tipY.y, -tipY.z);
    EffectMath()->TransformXform(xfTipNegY, *worldXform, tmp);
    EffectMath()->TransformXform(xfStart, *worldXform, startZ);
    EffectMath()->TransformXform(xfEnd, *worldXform, endZ);

    // UV endpoints from Arch+0x8 / +0xc.
    float uvV0;
    float uvV1;
    if (arch->m_UVModeV == 1)
    {
        uvV0 = 0.0f;
        uvV1 = HALF;
    }
    else
    {
        uvV0 = HALF;
        uvV1 = ONE;
    }
    float const uvVMid = (uvV0 + uvV1) * (float)HALF; // *0.5 double

    float uvU0;
    float uvU1;
    if (arch->m_UVModeU == 1)
    {
        uvU0 = 0.0f;
        uvU1 = UV_U_ALT1; // 0.45
    }
    else
    {
        uvU0 = UV_U_ALT0; // 0.55
        uvU1 = ONE;
    }

    float const scale0 = intensity * arch->m_IntensityScale0;
    float const scale1 = intensity * arch->m_IntensityScale1;

    // Tip cross: V0 WorldT, V1 tip+X, V2 tip+Y, V3 tip-X, V4 tip-Y.
    // Fan: (0,1,2)(0,3,2)(0,3,4)(0,1,4).
    SetBatchColorRGB(batch, scale0, arch->m_ColorOuterR, arch->m_ColorOuterG, arch->m_ColorOuterB);
    batch->m_U = UV_CORE;
    batch->m_V = uvVMid;
    unsigned short const i0 =
        (unsigned short)batch->Append(worldT.x, worldT.y, worldT.z);

    SetBatchColorRGB(batch, scale0, arch->m_ColorTipR, arch->m_ColorTipG, arch->m_ColorTipB);
    batch->m_U = HALF;
    batch->m_V = uvV0;
    unsigned short const i1 = (unsigned short)(
        batch->Append(xfTipPosX.x, xfTipPosX.y, xfTipPosX.z));

    batch->m_V = uvV1;
    unsigned short const i2 = (unsigned short)(
        batch->Append(xfTipPosY.x, xfTipPosY.y, xfTipPosY.z));

    batch->m_U = ONE;
    batch->m_V = uvV1;
    unsigned short const i3 = (unsigned short)(
        batch->Append(xfTipNegX.x, xfTipNegX.y, xfTipNegX.z));

    batch->m_V = uvV0;
    unsigned short const i4 = (unsigned short)(
        batch->Append(xfTipNegY.x, xfTipNegY.y, xfTipNegY.z));

    // Second structure (NOT a tip-radius mirror): NearR XY arms + local-Z Start/End, Scale1,
    // UVs from Arch+0xc. The tip fan's indices are pushed AFTER these vertices.
    // A0 WorldT outer U=0 V=UvU0
    // A1 XfStart core  U=0.25 V=UvU1
    // A2 XfEnd   mid   U=0.25 V=UvU1
    // A3 XfPosX  tip   U=0.25 V=UvU0
    // A4 XfNegX / A5 XfPosY / A6 XfNegY (reuse tip colour/UV)
    SetBatchColorRGB(batch, scale1, arch->m_ColorOuterR, arch->m_ColorOuterG, arch->m_ColorOuterB);
    batch->m_U = 0.0f;
    batch->m_V = uvU0;
    unsigned short const a0 =
        (unsigned short)batch->Append(worldT.x, worldT.y, worldT.z);

    SetBatchColorRGB(batch, scale1, arch->m_ColorCoreR, arch->m_ColorCoreG, arch->m_ColorCoreB);
    batch->m_U = UV_MID;
    batch->m_V = uvU1;
    unsigned short const a1 = (unsigned short)(
        batch->Append(xfStart.x, xfStart.y, xfStart.z));

    SetBatchColorRGB(batch, scale1, arch->m_ColorMidR, arch->m_ColorMidG, arch->m_ColorMidB);
    batch->m_U = UV_MID;
    batch->m_V = uvU1;
    unsigned short const a2 = (unsigned short)(
        batch->Append(xfEnd.x, xfEnd.y, xfEnd.z));

    SetBatchColorRGB(batch, scale1, arch->m_ColorTipR, arch->m_ColorTipG, arch->m_ColorTipB);
    batch->m_U = UV_MID;
    batch->m_V = uvU0;
    unsigned short const a3 = (unsigned short)(
        batch->Append(xfPosX.x, xfPosX.y, xfPosX.z));

    unsigned short const a4 = (unsigned short)(
        batch->Append(xfNegX.x, xfNegX.y, xfNegX.z));
    unsigned short const a5 = (unsigned short)(
        batch->Append(xfPosY.x, xfPosY.y, xfPosY.z));
    unsigned short const a6 = (unsigned short)(
        batch->Append(xfNegY.x, xfNegY.y, xfNegY.z));

    // All indices (tip, then second).
    batch->EnsureIndices(3);
    batch->m_Indices[batch->m_IndexCount] = i0;
    batch->m_IndexCount = batch->m_IndexCount + 1;
    batch->m_Indices[batch->m_IndexCount] = i1;
    batch->m_IndexCount = batch->m_IndexCount + 1;
    batch->m_Indices[batch->m_IndexCount] = i2;
    batch->m_IndexCount = batch->m_IndexCount + 1;
    batch->PushTriangle(i0, i3, i2);
    batch->PushTriangle(i0, i3, i4);
    batch->PushTriangle(i0, i1, i4);

    batch->PushTriangle(a0, a1, a3);
    batch->PushTriangle(a0, a1, a4);
    batch->PushTriangle(a0, a1, a5);
    batch->PushTriangle(a0, a1, a6);
    batch->PushTriangle(a0, a2, a3);
    batch->PushTriangle(a0, a2, a4);
    // Third index A5, as retail: 0x004fb1ae reads frame +0x3c, A0's slot until 0x004fb16d
    // stored the MOVZX'd A5 over it (MOV [ESP+0x48],EAX with three arguments pushed); A0
    // itself stays in ESI.
    batch->PushTriangle(a0, a2, a5);
    batch->PushTriangle(a0, a2, a6);
    return 1;
}

// Helpers local to this file.
namespace
{
    // FUN_00423b30: Out = A + B, per component.
    void VecAdd(Vector* out, Vector const* a, Vector const* b)
    {
        out->x = a->x + b->x;
        out->y = a->y + b->y;
        out->z = a->z + b->z;
    }

    // FUN_00411350: Out = -In.
    void VecNegate(Vector* out, Vector const* in)
    {
        out->x = -in->x;
        out->y = -in->y;
        out->z = -in->z;
    }
} // namespace

// FUN_004fb1e0 (returns 1) -- the m_SegmentMode 1 ("BeamBolt") builder. A tip cross (TipR)
// fanned from the origin, then a tube: origin -> Start behind it, the NearR ring around the
// origin, the ring pushed forward to Mid, and Mid -> Mid+End in front. The trailing `+0x..`
// comments on locals are retail's ESP-relative frame slots.
int CBeamEffect::BuildMultiSegment(Transform const* worldXform, float t, float intensity)
{
    BeamEffectArch* const arch = this->m_Arch;
    EffectVertexBatch* const batch = &g_EffectVertexBatch;

    // NearR = +0x6c, or flash_size +0x78 when T == 0; TipR = +0x74, raised to NearR.
    float nearR = arch->m_RadiusNear;
    if (t == 0.0f)
        nearR = arch->m_RadiusNearAlt;
    float tipR = arch->m_RadiusTip;
    if (tipR < nearR)
        tipR = nearR;

    // The two lengths less NearR and core_length, each zeroed when strictly below 0.
    float delta0 = arch->m_Radius0 - nearR;   // +0x28
    float delta1 = arch->m_Radius1 - nearR;   // +0x20
    float midR = arch->m_RadiusMid;           // +0x14
    if (delta0 < 0.0f)
        delta0 = 0.0f;
    if (delta1 < 0.0f)
        delta1 = 0.0f;
    if (midR < 0.0f)
        midR = 0.0f;

    // The local vectors. The Z sums round once at the store.
    Vector nearX;                                         // +0x60
    SetVec(&nearX, nearR, 0.0f, 0.0f);
    Vector nearY;                                         // +0x3c
    SetVec(&nearY, 0.0f, nearR, 0.0f);
    Vector tipX;                                          // +0x6c
    SetVec(&tipX, tipR, 0.0f, 0.0f);
    Vector tipY;                                          // +0x78
    SetVec(&tipY, 0.0f, tipR, 0.0f);
    Vector worldT;                                        // +0x48
    worldT = worldXform->translation;
    Vector midLocal;                                      // +0x54
    SetVec(&midLocal, 0.0f, 0.0f, midR * t);
    Vector startLocal;                                    // +0x14c
    SetVec(&startLocal, 0.0f, 0.0f,
           (float)(-((double)delta0 * t + nearR)));
    Vector endLocal;                                      // +0x128
    SetVec(&endLocal, 0.0f, 0.0f, (float)((double)delta1 * t + nearR));

    // Nine HUDTransformPoint calls: each axis, its negation, then the Start point.
    Vector tmp;                                           // +0x30
    Vector xfNearPosX;                                    // +0x134
    Vector xfNearNegX;                                    // +0x104
    Vector xfNearPosY;                                    // +0x158
    Vector xfNearNegY;                                    // +0xbc
    Vector xfTipPosX;                                     // +0x140
    Vector xfTipNegX;                                     // +0xd4
    Vector xfTipPosY;                                     // +0x11c
    Vector xfTipNegY;                                     // +0xb0
    Vector xfStart;                                       // +0xec
    HUDTransformPoint(worldXform, &xfNearPosX, &nearX);
    VecNegate(&tmp, &nearX);
    HUDTransformPoint(worldXform, &xfNearNegX, &tmp);
    HUDTransformPoint(worldXform, &xfNearPosY, &nearY);
    VecNegate(&tmp, &nearY);
    HUDTransformPoint(worldXform, &xfNearNegY, &tmp);
    HUDTransformPoint(worldXform, &xfTipPosX, &tipX);
    VecNegate(&tmp, &tipX);
    HUDTransformPoint(worldXform, &xfTipNegX, &tmp);
    HUDTransformPoint(worldXform, &xfTipPosY, &tipY);
    VecNegate(&tmp, &tipY);
    HUDTransformPoint(worldXform, &xfTipNegY, &tmp);
    HUDTransformPoint(worldXform, &xfStart, &startLocal);

    // Six inlined TransformXform calls through DAT_00674f50 (re-acquired before each).
    Vector sum;
    Vector xfEndMid;                                      // +0xe0
    Vector xfMid;                                         // +0xc8
    Vector xfNearPosXMid;                                 // +0xf8
    Vector xfNearNegXMid;                                 // +0x110
    Vector xfNearPosYMid;                                 // +0xa4
    Vector xfNearNegYMid;                                 // +0x30
    VecAdd(&sum, &endLocal, &midLocal);
    EffectMath()->TransformXform(xfEndMid, *worldXform, sum);
    EffectMath()->TransformXform(xfMid, *worldXform, midLocal);
    VecAdd(&sum, &nearX, &midLocal);
    EffectMath()->TransformXform(xfNearPosXMid, *worldXform, sum);
    VecNegate(&tmp, &nearX);
    VecAdd(&sum, &tmp, &midLocal);
    EffectMath()->TransformXform(xfNearNegXMid, *worldXform, sum);
    VecAdd(&sum, &nearY, &midLocal);
    EffectMath()->TransformXform(xfNearPosYMid, *worldXform, sum);
    VecNegate(&tmp, &nearY);
    VecAdd(&sum, &tmp, &midLocal);
    EffectMath()->TransformXform(xfNearNegYMid, *worldXform, sum);

    // head_texture (+0x08) == 1 -> V {0, 0.5}, else {0.5, 1}, and the midpoint (in double);
    // trail_texture (+0x0c) == 1 -> {0, 0.45}, else {0.55, 1}.
    float uvV0;                                            // +0x24
    float uvV1;                                            // +0x14
    if (arch->m_UVModeV == 1)
    {
        uvV0 = 0.0f;
        uvV1 = HALF;
    }
    else
    {
        uvV0 = HALF;
        uvV1 = ONE;
    }
    float const uvVMid = (float)(((double)uvV0 + uvV1) * 0.5);

    float uvU0;                                            // +0x20
    float uvU1;                                            // +0x28
    if (arch->m_UVModeU == 1)
    {
        uvU0 = 0.0f;
        uvU1 = UV_U_ALT1;
    }
    else
    {
        uvU0 = UV_U_ALT0;
        uvU1 = ONE;
    }

    // head_brightness and trail_brightness times the intensity.
    float const scale0 = intensity * arch->m_IntensityScale0;   // +0x2c
    float const scale1 = intensity * arch->m_IntensityScale1;   // +0x10

    // Tip cross, head_brightness. Retail inlines the first eight appends (FUN_0046eab0).
    SetBatchColorRGB(batch, scale0, arch->m_ColorOuterR, arch->m_ColorOuterG, arch->m_ColorOuterB);
    batch->m_U = UV_CORE;
    batch->m_V = uvVMid;
    unsigned short const i0 =                              // +0x90
        (unsigned short)batch->Append(worldT.x, worldT.y, worldT.z);

    SetBatchColorRGB(batch, scale0, arch->m_ColorTipR, arch->m_ColorTipG, arch->m_ColorTipB);
    batch->m_U = HALF;
    batch->m_V = uvV0;
    unsigned short const i1 = (unsigned short)( // +0x98
        batch->Append(xfTipPosX.x, xfTipPosX.y, xfTipPosX.z));
    // V is read from +0x24 before that slot is reused for the position -- still V0.
    batch->m_U = ONE;
    batch->m_V = uvV0;
    unsigned short const i2 = (unsigned short)( // +0x2c
        batch->Append(xfTipPosY.x, xfTipPosY.y, xfTipPosY.z));
    batch->m_U = ONE;
    batch->m_V = uvV1;
    unsigned short const i3 = (unsigned short)( // EBP
        batch->Append(xfTipNegX.x, xfTipNegX.y, xfTipNegX.z));
    batch->m_U = HALF;
    batch->m_V = uvV1;
    unsigned short const i4 = (unsigned short)( // +0x84
        batch->Append(xfTipNegY.x, xfTipNegY.y, xfTipNegY.z));

    // Tube, trail_brightness.
    SetBatchColorRGB(batch, scale1, arch->m_ColorOuterR, arch->m_ColorOuterG, arch->m_ColorOuterB);
    batch->m_U = 0.0f;
    batch->m_V = uvU1;
    unsigned short const a0 =                              // +0x8c
        (unsigned short)batch->Append(worldT.x, worldT.y, worldT.z);

    SetBatchColorRGB(batch, scale1, arch->m_ColorCoreR, arch->m_ColorCoreG, arch->m_ColorCoreB);
    batch->m_U = UV_MID;
    batch->m_V = uvU0;
    unsigned short const a1 = (unsigned short)( // +0x88
        batch->Append(xfStart.x, xfStart.y, xfStart.z));

    // outter_color, U 0.25, the second trail V: the NearR ring.
    SetBatchColorRGB(batch, scale1, arch->m_ColorTipR, arch->m_ColorTipG, arch->m_ColorTipB);
    batch->m_U = UV_MID;
    batch->m_V = uvU1;
    unsigned short const a2 = (unsigned short)( // +0x1c
        batch->Append(xfNearPosX.x, xfNearPosX.y, xfNearPosX.z));
    unsigned short const b0 = (unsigned short)( // +0x18
        batch->Append(xfNearNegX.x, xfNearNegX.y, xfNearNegX.z));
    unsigned short const b1 = (unsigned short)( // +0x14
        batch->Append(xfNearPosY.x, xfNearPosY.y, xfNearPosY.z));
    unsigned short const b2 = (unsigned short)( // +0x24
        batch->Append(xfNearNegY.x, xfNearNegY.y, xfNearNegY.z));

    // sec_core_color, U 0, the first trail V: Mid.
    SetBatchColorRGB(batch, scale1, arch->m_ColorBand1R, arch->m_ColorBand1G, arch->m_ColorBand1B);
    batch->m_U = 0.0f;
    batch->m_V = uvU0;
    unsigned short const b3 = (unsigned short)( // +0xa0
        batch->Append(xfMid.x, xfMid.y, xfMid.z));

    // tail_color, U 0.25, the second trail V: Mid + End.
    SetBatchColorRGB(batch, scale1, arch->m_ColorMidR, arch->m_ColorMidG, arch->m_ColorMidB);
    batch->m_U = UV_MID;
    batch->m_V = uvU1;
    unsigned short const b4 = (unsigned short)( // +0x94 (stored after SUB ESP,0xc)
        batch->Append(xfEndMid.x, xfEndMid.y, xfEndMid.z));

    // FUN_004fc950 with the float-rounded products trail_brightness * sec_outter_color, U 0.25,
    // the first trail V: the ring pushed forward to Mid.
    batch->SetColor(scale1 * arch->m_ColorBand2R, scale1 * arch->m_ColorBand2G,
                    scale1 * arch->m_ColorBand2B);
    batch->m_V = uvU0;
    batch->m_U = UV_MID;
    unsigned short const c0 = (unsigned short)( // +0x20
        batch->Append(xfNearPosXMid.x, xfNearPosXMid.y, xfNearPosXMid.z));
    unsigned short const c1 = (unsigned short)( // +0x10
        batch->Append(xfNearNegXMid.x, xfNearNegXMid.y, xfNearNegXMid.z));
    unsigned short const c2 = (unsigned short)( // +0x9c
        batch->Append(xfNearPosYMid.x, xfNearPosYMid.y, xfNearPosYMid.z));
    unsigned short const c3 = (unsigned short)( // +0x28 (stored after three PUSHes)
        batch->Append(xfNearNegYMid.x, xfNearNegYMid.y, xfNearNegYMid.z));

    batch->PushTriangle(i0, i1, i2);
    batch->PushTriangle(i0, i3, i2);
    batch->PushTriangle(i0, i3, i4);
    batch->PushTriangle(i0, i1, i4);

    batch->PushTriangle(a0, a1, a2);
    batch->PushTriangle(a0, a1, b0);
    batch->PushTriangle(a0, a1, b1);
    batch->PushTriangle(a0, a1, b2);

    batch->PushQuad(a0, b3, c0, a2);
    batch->PushQuad(a0, b3, c1, b0);
    batch->PushQuad(a0, b3, c2, b1);
    batch->PushQuad(a0, b3, c3, b2);

    batch->PushTriangle(b3, b4, c0);
    batch->PushTriangle(b3, b4, c1);
    batch->PushTriangle(b3, b4, c2);
    batch->PushTriangle(b3, b4, c3);
    return 1;
}

void CBeamEffect::SetProgressFromSpeed(float speed)
{
    BeamEffectArch* arch = this->m_Arch;
    if (arch != nullptr)
    {
        m_ExtendTime =
            (arch->m_RadiusMid + arch->m_Radius1 + PROGRESS_LENGTH_PAD) / speed;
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
