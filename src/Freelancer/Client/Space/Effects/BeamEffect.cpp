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
#include "Space/HUD/HUDTarget.h"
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
    constexpr float HALF = 0.5f;
    constexpr float ONE = 1.0f;
    constexpr float UV_CORE = 0.75f;
    constexpr float UV_MID = 0.25f;
    constexpr float UV_U_ALT0 = 0.55f;
    constexpr float UV_U_ALT1 = 0.45f;
    constexpr double BYTE_SCALE = 255.0;
    constexpr float LIFETIME_INTENSITY_CAP = 0.3f;
    constexpr float PROGRESS_LENGTH_PAD = 7.5f;
    constexpr float PROGRESS_FALLBACK = 50.0f;

    bool BeamGeometryOptionEnabled()
    {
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
} // namespace

void EffectVertexBatch::SetColorScaled(float scale, float r, float g, float b)
{
    m_ColorR = ColorByte(r, scale);
    m_ColorG = ColorByte(g, scale);
    m_ColorB = ColorByte(b, scale);
    m_ColorA = 0xff;
}

// Retail: 0x004f9540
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


// Retail: 0x004f9510
CBeamEffect::~CBeamEffect()
{
    g_BeamEffectLiveCount = g_BeamEffectLiveCount - 1;
}


// Retail: 0x004f9600
unsigned char CBeamEffect::Start(EffectArch* effectArch)
{
    // No null test on the arch.
    BeamEffectArch* const beamArch = effectArch->VisBeam;
    m_Arch = beamArch;
    if (beamArch == nullptr)
        return 0;

    // The original hardcodes EFT_CODE_PROJ_EFFECT for the beam bucket.
    constexpr unsigned BEAM_EFFECT_TYPE_ID = EFT_CODE_PROJ_EFFECT;
    EffectTypeID = BEAM_EFFECT_TYPE_ID;
    EffectTypeInfo* typeInfo = EffectTypeInfoByIndex((int)BEAM_EFFECT_TYPE_ID);
    if (typeInfo != nullptr)
        Priority = typeInfo->Priority;

    EffectFlags &= ~EFFECT_FLAG_DEACTIVATED;
    LinkToTypeList();

    // Already resolved once.
    if (g_BeamEffectTexture != nullptr)
        return 1;

    // "code_beam" from the effect ShapeDB; a miss is FDUMPed by Find.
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
    EffectFlags |= EFFECT_FLAG_DEACTIVATED;
    return 0;
}

// Beams are created by the launcher code in CliLauncher.cpp.

// The world translation out, m_CullRadius back. The original shares this body with the
// particle effect.
// Retail: 0x004f9480
float CBeamEffect::GetWorldPos(Vector* out)
{
    Transform world;
    GetWorldTransform(&world);
    *out = world.translation;
    return m_CullRadius;
}

// Retail: 0x004f97a0
void CBeamEffect::Kill()
{
    if ((m_BeamFlags & BEAM_FLAG_HIT) != 0)
    {
        LinkToTypeList();
        FreezeToWorld();
        EffectFlags |= EFFECT_FLAG_DEACTIVATED;
        return;
    }

    LinkToTypeList();
    if (EngineIndex != -1)
    {
        if (WatchedObject() == nullptr)
        {
            LinkToTypeList();
            FreezeToWorld();
            EffectFlags |= EFFECT_FLAG_DEACTIVATED;
        }
        else
        {
            // Frozen but not marked dead.
            FreezeToWorld();
        }
    }

    // Below 0.0 or above the cap becomes the cap; exactly 0.0 and NaN are left
    // alone.
    if (m_FadeTimeLeft < 0.0f || m_FadeTimeLeft > LIFETIME_INTENSITY_CAP)
        m_FadeTimeLeft = LIFETIME_INTENSITY_CAP;
}

// Retail: 0x004f9980
unsigned char CBeamEffect::UpdateVisibility(float dt, CSpaceCamera* cam)
{
    // No code_beam texture: the visibility bit as it stands.
    if (g_BeamEffectTexture == nullptr)
        return (unsigned char)(m_BeamFlags & BEAM_FLAG_VISIBLE);

    // Below the perf level (or unordered) the beam is killed with the base kill: link if
    // needed, freeze to the world, then mark it deactivated.
    float const perf = GetPerfGenericEffectPerf();
    if (!(Priority >= perf))
    {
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
        EffectTypeInfoByIndex((int)EffectTypeID);
    float const nearDistance = negZ - radius;
    float const threshold = (typeInfo->PbubbleFar - typeInfo->PbubbleNear) *
                                (float)(1.0 - (double)perf) +
                            typeInfo->PbubbleNear;
    if (!(threshold > nearDistance))
        return (unsigned char)(m_BeamFlags & BEAM_FLAG_VISIBLE);

    // The two side planes (cam->PlaneX and cam->PlaneY): outside when the plane distance
    // is greater than the radius or NaN.
    float const distX = fabsf(viewPos.x) * cam->PlaneX.x + viewPos.z * cam->PlaneX.z;
    float const distY = fabsf(viewPos.y) * cam->PlaneY.y + viewPos.z * cam->PlaneY.z;
    if (!(distX <= radius) || !(distY <= radius))
    {
        m_BeamFlags = (unsigned char)(m_BeamFlags & ~BEAM_FLAG_VISIBLE);
        return (unsigned char)(m_BeamFlags & BEAM_FLAG_VISIBLE);
    }

    m_BeamFlags = (unsigned char)(m_BeamFlags | BEAM_FLAG_VISIBLE);
    return (unsigned char)(m_BeamFlags & BEAM_FLAG_VISIBLE);
}

// Retail: 0x004f9c20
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

    // The base kill, then the deactivated bit set again as in the original (the kill already
    // set it).
    CEffectBase::Kill();
    EffectFlags |= EFFECT_FLAG_DEACTIVATED;
    return 0;
}

// Retail: 0x004fa0a0
unsigned char CBeamEffect::BuildGeometry(CSpaceCamera* cam)
{
    m_BeamFlags = (unsigned char)(m_BeamFlags & ~BEAM_FLAG_VISIBLE);
    if (!BeamGeometryOptionEnabled())
        return 0;

    Transform stackXform;
    Transform* useXform = &LocalXform;

    // With a watched object and an engine instance (EngineIndex != -1): instance transform x
    // local; otherwise LocalXform.
    if (WatchedObject() != nullptr && EngineIndex != -1)
    {
        Transform const* const instanceXform = DALib::g_Engine->GetInstanceTransform(
            EngineIndex);
        EffectMath()->MulTransform(stackXform, *instanceXform, LocalXform);
        useXform = &stackXform;
    }

    // t = m_Age / m_ExtendTime only when m_Age is strictly below m_ExtendTime (ordered), else 1.
    float t = 1.0f;
    if (m_Age < m_ExtendTime)
        t = m_Age / m_ExtendTime;

    // With m_FadeTimeLeft above 0, intensity = m_FadeTimeLeft / 0.3f; the unrounded quotient at
    // or below 0 returns 0.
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

    if (arch->SegmentMode == BeamEffectArch::SEGMENT_SPEAR)
        BuildSingleSegment(useXform, t, intensity);
    else if (arch->SegmentMode == BeamEffectArch::SEGMENT_BOLT)
        BuildMultiSegment(useXform, t, intensity);
    return 1;
}

// Returns 1.
// Retail: 0x004fa270
int CBeamEffect::BuildSingleSegment(Transform const* worldXform, float t, float intensity)
{
    BeamEffectArch* const arch = this->m_Arch;
    EffectVertexBatch* const batch = &g_EffectVertexBatch;

    float nearR = arch->RadiusNear;
    if (t == 0.0f && (m_BeamFlags & BEAM_FLAG_USE_LOOK_DIR) != 0)
    {
        if (!IsFirstPersonCameraCurrent())
            nearR = arch->RadiusNearAlt;
    }

    float tipR = arch->RadiusTip;
    if (tipR < nearR)
        tipR = nearR;

    // No clamps here (unlike BuildMultiSegment). The Z sums round once at the store.
    float const delta0 = arch->Radius0 - nearR;
    float const delta1 = arch->Radius1 - nearR;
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
    Vector xfEnd;
    Vector xfStart;
    Vector tmp;

    // The nearR axes and their negations go through HUDTransformPoint...
    HUDTransformPoint(worldXform, &xfPosX, &vx);
    SetVec(&tmp, -vx.x, -vx.y, -vx.z);
    HUDTransformPoint(worldXform, &xfNegX, &tmp);
    HUDTransformPoint(worldXform, &xfPosY, &vy);
    SetVec(&tmp, -vy.x, -vy.y, -vy.z);
    HUDTransformPoint(worldXform, &xfNegY, &tmp);

    // ...the rest through TransformXform on the effect math engine (re-acquired before each).
    EffectMath()->TransformXform(xfTipPosX, *worldXform, tipX);
    SetVec(&tmp, -tipX.x, -tipX.y, -tipX.z);
    EffectMath()->TransformXform(xfTipNegX, *worldXform, tmp);
    EffectMath()->TransformXform(xfTipPosY, *worldXform, tipY);
    SetVec(&tmp, -tipY.x, -tipY.y, -tipY.z);
    EffectMath()->TransformXform(xfTipNegY, *worldXform, tmp);
    EffectMath()->TransformXform(xfStart, *worldXform, startZ);
    EffectMath()->TransformXform(xfEnd, *worldXform, endZ);

    // UV endpoints from UVModeV / UVModeU.
    float uvV0;
    float uvV1;
    if (arch->UVModeV == 1)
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
    if (arch->UVModeU == 1)
    {
        uvU0 = 0.0f;
        uvU1 = UV_U_ALT1; // 0.45
    }
    else
    {
        uvU0 = UV_U_ALT0; // 0.55
        uvU1 = ONE;
    }

    float const scale0 = intensity * arch->IntensityScale0;
    float const scale1 = intensity * arch->IntensityScale1;

    // Tip cross: V0 WorldT, V1 tip+X, V2 tip+Y, V3 tip-X, V4 tip-Y.
    // Fan: (0,1,2)(0,3,2)(0,3,4)(0,1,4).
    batch->SetColorScaled(scale0, arch->ColorOuterR, arch->ColorOuterG, arch->ColorOuterB);
    batch->SetU(UV_CORE);
    batch->SetV(uvVMid);
    unsigned short const i0 =
        (unsigned short)batch->Append(worldT.x, worldT.y, worldT.z);

    batch->SetColorScaled(scale0, arch->ColorTipR, arch->ColorTipG, arch->ColorTipB);
    batch->SetU(HALF);
    batch->SetV(uvV0);
    unsigned short const i1 = (unsigned short)(
        batch->Append(xfTipPosX.x, xfTipPosX.y, xfTipPosX.z));

    batch->SetV(uvV1);
    unsigned short const i2 = (unsigned short)(
        batch->Append(xfTipPosY.x, xfTipPosY.y, xfTipPosY.z));

    batch->SetU(ONE);
    batch->SetV(uvV1);
    unsigned short const i3 = (unsigned short)(
        batch->Append(xfTipNegX.x, xfTipNegX.y, xfTipNegX.z));

    batch->SetV(uvV0);
    unsigned short const i4 = (unsigned short)(
        batch->Append(xfTipNegY.x, xfTipNegY.y, xfTipNegY.z));

    // Second structure (NOT a tip-radius mirror): nearR XY arms + local-Z start/end, scale1,
    // UVs from UVModeU. The tip fan's indices are pushed AFTER these vertices.
    // A0 WorldT outer U=0 V=UvU0
    // A1 XfStart core  U=0.25 V=UvU1
    // A2 XfEnd   mid   U=0.25 V=UvU1
    // A3 XfPosX  tip   U=0.25 V=UvU0
    // A4 XfNegX / A5 XfPosY / A6 XfNegY (reuse tip colour/UV)
    batch->SetColorScaled(scale1, arch->ColorOuterR, arch->ColorOuterG, arch->ColorOuterB);
    batch->SetU(0.0f);
    batch->SetV(uvU0);
    unsigned short const a0 =
        (unsigned short)batch->Append(worldT.x, worldT.y, worldT.z);

    batch->SetColorScaled(scale1, arch->ColorCoreR, arch->ColorCoreG, arch->ColorCoreB);
    batch->SetU(UV_MID);
    batch->SetV(uvU1);
    unsigned short const a1 = (unsigned short)(
        batch->Append(xfStart.x, xfStart.y, xfStart.z));

    batch->SetColorScaled(scale1, arch->ColorMidR, arch->ColorMidG, arch->ColorMidB);
    batch->SetU(UV_MID);
    batch->SetV(uvU1);
    unsigned short const a2 = (unsigned short)(
        batch->Append(xfEnd.x, xfEnd.y, xfEnd.z));

    batch->SetColorScaled(scale1, arch->ColorTipR, arch->ColorTipG, arch->ColorTipB);
    batch->SetU(UV_MID);
    batch->SetV(uvU0);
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
    batch->PushIndex(i0);
    batch->PushIndex(i1);
    batch->PushIndex(i2);
    batch->PushTriangle(i0, i3, i2);
    batch->PushTriangle(i0, i3, i4);
    batch->PushTriangle(i0, i1, i4);

    batch->PushTriangle(a0, a1, a3);
    batch->PushTriangle(a0, a1, a4);
    batch->PushTriangle(a0, a1, a5);
    batch->PushTriangle(a0, a1, a6);
    batch->PushTriangle(a0, a2, a3);
    batch->PushTriangle(a0, a2, a4);
    // The third index is a5 where a0 would be expected, as in the original.
    batch->PushTriangle(a0, a2, a5);
    batch->PushTriangle(a0, a2, a6);
    return 1;
}

// Helpers local to this file.
namespace
{
    // Out = A + B, per component.
    // Retail: 0x00423b30
    void VecAdd(Vector* out, Vector const* a, Vector const* b)
    {
        out->x = a->x + b->x;
        out->y = a->y + b->y;
        out->z = a->z + b->z;
    }

    // Out = -In.
    // Retail: 0x00411350
    void VecNegate(Vector* out, Vector const* in)
    {
        out->x = -in->x;
        out->y = -in->y;
        out->z = -in->z;
    }
} // namespace

// The SEGMENT_BOLT ("BeamBolt") builder; returns 1. A tip cross (tipR) fanned from the
// origin, then a tube: origin -> start behind it, the nearR ring around the origin, the ring
// pushed forward to mid, and mid -> mid+end in front.
// Retail: 0x004fb1e0
int CBeamEffect::BuildMultiSegment(Transform const* worldXform, float t, float intensity)
{
    BeamEffectArch* const arch = this->m_Arch;
    EffectVertexBatch* const batch = &g_EffectVertexBatch;

    // nearR = core_width, or flash_size when t == 0; tipR = head_width, raised to nearR.
    float nearR = arch->RadiusNear;
    if (t == 0.0f)
        nearR = arch->RadiusNearAlt;
    float tipR = arch->RadiusTip;
    if (tipR < nearR)
        tipR = nearR;

    // The two lengths less nearR and core_length, each zeroed when strictly below 0.
    float delta0 = arch->Radius0 - nearR;
    float delta1 = arch->Radius1 - nearR;
    float midR = arch->RadiusMid;
    if (delta0 < 0.0f)
        delta0 = 0.0f;
    if (delta1 < 0.0f)
        delta1 = 0.0f;
    if (midR < 0.0f)
        midR = 0.0f;

    // The local vectors. The Z sums round once at the store.
    Vector nearX;
    SetVec(&nearX, nearR, 0.0f, 0.0f);
    Vector nearY;
    SetVec(&nearY, 0.0f, nearR, 0.0f);
    Vector tipX;
    SetVec(&tipX, tipR, 0.0f, 0.0f);
    Vector tipY;
    SetVec(&tipY, 0.0f, tipR, 0.0f);
    Vector worldT;
    worldT = worldXform->translation;
    Vector midLocal;
    SetVec(&midLocal, 0.0f, 0.0f, midR * t);
    Vector startLocal;
    SetVec(&startLocal, 0.0f, 0.0f,
           (float)(-((double)delta0 * t + nearR)));
    Vector endLocal;
    SetVec(&endLocal, 0.0f, 0.0f, (float)((double)delta1 * t + nearR));

    // Nine HUDTransformPoint calls: each axis, its negation, then the start point.
    Vector tmp;
    Vector xfNearPosX;
    Vector xfNearNegX;
    Vector xfNearPosY;
    Vector xfNearNegY;
    Vector xfTipPosX;
    Vector xfTipNegX;
    Vector xfTipPosY;
    Vector xfTipNegY;
    Vector xfStart;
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

    // Six TransformXform calls on the effect math engine (re-acquired before each).
    Vector sum;
    Vector xfEndMid;
    Vector xfMid;
    Vector xfNearPosXMid;
    Vector xfNearNegXMid;
    Vector xfNearPosYMid;
    Vector xfNearNegYMid;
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

    // head_texture == 1 -> V {0, 0.5}, else {0.5, 1}, and the midpoint (in double);
    // trail_texture == 1 -> {0, 0.45}, else {0.55, 1}.
    float uvV0;
    float uvV1;
    if (arch->UVModeV == 1)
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

    float uvU0;
    float uvU1;
    if (arch->UVModeU == 1)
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
    float const scale0 = intensity * arch->IntensityScale0;
    float const scale1 = intensity * arch->IntensityScale1;

    // Tip cross, head_brightness.
    batch->SetColorScaled(scale0, arch->ColorOuterR, arch->ColorOuterG, arch->ColorOuterB);
    batch->SetU(UV_CORE);
    batch->SetV(uvVMid);
    unsigned short const i0 =
        (unsigned short)batch->Append(worldT.x, worldT.y, worldT.z);

    batch->SetColorScaled(scale0, arch->ColorTipR, arch->ColorTipG, arch->ColorTipB);
    batch->SetU(HALF);
    batch->SetV(uvV0);
    unsigned short const i1 = (unsigned short)(
        batch->Append(xfTipPosX.x, xfTipPosX.y, xfTipPosX.z));
    // V stays uvV0 here, as in the original.
    batch->SetU(ONE);
    batch->SetV(uvV0);
    unsigned short const i2 = (unsigned short)(
        batch->Append(xfTipPosY.x, xfTipPosY.y, xfTipPosY.z));
    batch->SetU(ONE);
    batch->SetV(uvV1);
    unsigned short const i3 = (unsigned short)(
        batch->Append(xfTipNegX.x, xfTipNegX.y, xfTipNegX.z));
    batch->SetU(HALF);
    batch->SetV(uvV1);
    unsigned short const i4 = (unsigned short)(
        batch->Append(xfTipNegY.x, xfTipNegY.y, xfTipNegY.z));

    // Tube, trail_brightness.
    batch->SetColorScaled(scale1, arch->ColorOuterR, arch->ColorOuterG, arch->ColorOuterB);
    batch->SetU(0.0f);
    batch->SetV(uvU1);
    unsigned short const a0 =
        (unsigned short)batch->Append(worldT.x, worldT.y, worldT.z);

    batch->SetColorScaled(scale1, arch->ColorCoreR, arch->ColorCoreG, arch->ColorCoreB);
    batch->SetU(UV_MID);
    batch->SetV(uvU0);
    unsigned short const a1 = (unsigned short)(
        batch->Append(xfStart.x, xfStart.y, xfStart.z));

    // outter_color, U 0.25, the second trail V: the nearR ring.
    batch->SetColorScaled(scale1, arch->ColorTipR, arch->ColorTipG, arch->ColorTipB);
    batch->SetU(UV_MID);
    batch->SetV(uvU1);
    unsigned short const a2 = (unsigned short)(
        batch->Append(xfNearPosX.x, xfNearPosX.y, xfNearPosX.z));
    unsigned short const b0 = (unsigned short)(
        batch->Append(xfNearNegX.x, xfNearNegX.y, xfNearNegX.z));
    unsigned short const b1 = (unsigned short)(
        batch->Append(xfNearPosY.x, xfNearPosY.y, xfNearPosY.z));
    unsigned short const b2 = (unsigned short)(
        batch->Append(xfNearNegY.x, xfNearNegY.y, xfNearNegY.z));

    // sec_core_color, U 0, the first trail V: mid.
    batch->SetColorScaled(scale1, arch->ColorBand1R, arch->ColorBand1G, arch->ColorBand1B);
    batch->SetU(0.0f);
    batch->SetV(uvU0);
    unsigned short const b3 = (unsigned short)(
        batch->Append(xfMid.x, xfMid.y, xfMid.z));

    // tail_color, U 0.25, the second trail V: mid + end.
    batch->SetColorScaled(scale1, arch->ColorMidR, arch->ColorMidG, arch->ColorMidB);
    batch->SetU(UV_MID);
    batch->SetV(uvU1);
    unsigned short const b4 = (unsigned short)(
        batch->Append(xfEndMid.x, xfEndMid.y, xfEndMid.z));

    // SetColor with the float-rounded products trail_brightness * sec_outter_color, U 0.25,
    // the first trail V: the ring pushed forward to mid.
    batch->SetColor(scale1 * arch->ColorBand2R, scale1 * arch->ColorBand2G,
                    scale1 * arch->ColorBand2B);
    batch->SetV(uvU0);
    batch->SetU(UV_MID);
    unsigned short const c0 = (unsigned short)(
        batch->Append(xfNearPosXMid.x, xfNearPosXMid.y, xfNearPosXMid.z));
    unsigned short const c1 = (unsigned short)(
        batch->Append(xfNearNegXMid.x, xfNearNegXMid.y, xfNearNegXMid.z));
    unsigned short const c2 = (unsigned short)(
        batch->Append(xfNearPosYMid.x, xfNearPosYMid.y, xfNearPosYMid.z));
    unsigned short const c3 = (unsigned short)(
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

// Retail: 0x004fc8b0
void CBeamEffect::SetProgressFromSpeed(float speed)
{
    BeamEffectArch* arch = this->m_Arch;
    if (arch != nullptr)
    {
        m_ExtendTime =
            (arch->RadiusMid + arch->Radius1 + PROGRESS_LENGTH_PAD) / speed;
        return;
    }
    m_ExtendTime = PROGRESS_FALLBACK / speed;
}

// Retail: 0x004fc8f0
void CBeamEffect::SetHitFlags(bool hit, bool hitPlayer)
{
    // ((hit << 1) ^ f) & 2 ^ f, then ((hitPlayer << 2) ^ that) & 4 ^ that.
    unsigned char flags = m_BeamFlags;
    flags = (unsigned char)(((((hit ? 1u : 0u) << 1) ^ flags) & BEAM_FLAG_HIT) ^ flags);
    flags = (unsigned char)(((((hitPlayer ? 1u : 0u) << 2) ^ flags) & BEAM_FLAG_HIT_PLAYER) ^ flags);
    m_BeamFlags = flags;
}
