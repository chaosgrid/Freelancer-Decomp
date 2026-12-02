// The blinking light a light equipment item carries: update, shine and bulb draw, and the set
// of lights on an object.
//
// The classes are declared in flash_light.h.
//
// Retail: freelancer.exe, Client\supt\LightsCamera.cpp (neighbourhood).

#include "Space/Effects/flash_light.h"
#include "Port/BitCast.h"

#include "Common/Graphics/engine_light.h"   // ScaleVec3 (FUN_00411d60)
#include "Core/game_options.h"
#include "Common/misc_util.h"      // MiscUtilLoadTextureLibrary (FUN_0041c7e0)
#include "Interface/win3d_immediate.h"
#include "Interface/win3d_render.h"   // Win3DApplyCamera (FUN_00422950)

#include "Common/Goods.h"
#include "Common/CmnMisc.h"    // ICamera
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"          // DACOM_CRC::GetCRC32
#include "Shading/Shading.h" // ITextureLibrary2

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "../../Common/ColorRGB.h"

// DAT_006799c0 / DAT_006799c4 -- the "bulb" and "shine" textures of fx\efx.txm, the
// ITextureLibrary2 records slot 12 hands out. Written by FUN_00557550 / FUN_005575e0, read by
// the flare passes of FUN_00558000.
void* g_FlashlightBulbTexture = nullptr;
void* g_FlashlightShineTexture = nullptr;

namespace
{
    // The {name, CRC32} query TextureLib slot +0x30 reads (Query+4 = CRC).
    struct FlareTextureQuery
    {
        char const* name;  // +0
        unsigned long crc; // +4
    };

    // DAT_006799c8 -- set by FUN_00558580 when a set holds more than 0x20 lights.
    bool g_FlashlightBatchOverflow = false;

    // DAT_005caeec (1 / 32768), DAT_005da4c0 (0.2), DAT_005da4b8 (0.9).
    float const RAND_SCALE = 3.0517578125e-05f;
    double const JITTER_SPAN = 0.20000004768371582;
    double const JITTER_BASE = 0.8999999761581421;

    float CompanionFloat(Archetype::ICliObj* companion, unsigned offset)
    {
        return *reinterpret_cast<float const*>(reinterpret_cast<unsigned char const*>(companion) +
                                               offset);
    }

    Vector CompanionVector(Archetype::ICliObj* companion, unsigned offset)
    {
        return *reinterpret_cast<Vector const*>(reinterpret_cast<unsigned char const*>(companion) +
                                                offset);
    }

    char const* const g_LightsCameraCpp = "E:\\FL\\Scratch\\Source\\Client\\supt\\LightsCamera.cpp";

    // FUN_00557d00 -- normalise in place with the 0x5f3759df inverse square root and one Newton
    // step (1.5f DAT_005ca220, 0.5f DAT_005c75e0); LenSq is rounded to float, the factor kept
    // double.
    void FlashLightNormalizeFast(Vector* v)
    {
        float const lenSq = (float)(
            ((double)v->x * v->x + (double)v->y * v->y) +
            (double)v->z * v->z);
        int bits = BitCast<int>(lenSq);
        int const guessBits = 0x5f3759df - (bits >> 1);
        float guess = BitCast<float>(guessBits);
        double const scale =
            (1.5 - (double)guess * guess * lenSq * 0.5) * (double)guess;
        v->x = (float)(scale * v->x);
        v->y = (float)(scale * v->y);
        v->z = (float)(scale * v->z);
    }

    // The quad both flare passes emit (inlined identically in FUN_005579b0 and FUN_00557d70).
    // Corners Center - R + U, Center + R + U, Center + R - U, Center - R - U at texture (0,0),
    // (1,0), (1,1), (0,1), rounded as retail rounds them.
    void EmitFlareQuad(Vector const* center, Vector const* r, Vector const* u)
    {
        Win3DTexCoord2f(0.0f, 0.0f);
        Vector left;
        Win3DVec3Sub(&left, center, r);
        Vector corner;
        Win3DVec3Add(&corner, &left, u);
        Win3DVertex3f(corner.x, corner.y, corner.z);

        Win3DTexCoord2f(1.0f, 0.0f);
        Vector rightEdge = {center->x + r->x, center->y + r->y, center->z + r->z};
        corner.x = u->x + rightEdge.x;
        corner.y = u->y + rightEdge.y;
        corner.z = u->z + rightEdge.z;
        Win3DVertex3f(corner.x, corner.y, corner.z);

        // Center + R is recomputed.
        Win3DTexCoord2f(1.0f, 1.0f);
        rightEdge.x = center->x + r->x;
        rightEdge.y = center->y + r->y;
        rightEdge.z = center->z + r->z;
        corner.x = rightEdge.x - u->x;
        corner.y = rightEdge.y - u->y;
        corner.z = rightEdge.z - u->z;
        Win3DVertex3f(corner.x, corner.y, corner.z);

        // Center - R - U: x and y keep Center - R unrounded, z rounds it to float first.
        Win3DTexCoord2f(0.0f, 1.0f);
        float const leftZ = center->z - r->z;
        corner.x = (float)(
            ((double)center->x - (double)r->x) - (double)u->x);
        corner.y = (float)(
            ((double)center->y - (double)r->y) - (double)u->y);
        corner.z = leftZ - u->z;
        Win3DVertex3f(corner.x, corner.y, corner.z);
    }
}

FlashLight::FlashLight(Archetype::ICliObj* companion)
{
    // FUN_00557700.
    MatrixSetIdentity(m_Orient);
    m_Pos = {0.0f, 0.0f, 0.0f};

    // The CliEQLight companion's colours, sizes and cone.
    m_Color = CompanionVector(companion, 0x54);
    m_MinColor = CompanionVector(companion, 0x6c);
    m_BulbSize = CompanionFloat(companion, 0x78);
    m_GlowSize = CompanionFloat(companion, 0x7c);
    m_FlareConeOuterCos = CompanionFloat(companion, 0x8c);
    m_FlareConeInnerCos = CompanionFloat(companion, 0x90);
    m_Rate = 0.0f;
    m_BlinkFraction = 1.0f;

    // The period: avg_delay (+0x80) jittered to 0.9 .. 1.1 of itself.
    double const period =
        ((double)((float)rand() * RAND_SCALE) * JITTER_SPAN + JITTER_BASE) *
        CompanionFloat(companion, 0x80);
    float const periodF = (float)period;
    // Only a positive period sets the rate and the lit fraction (blink_duration at +0x84).
    if (period > 0.0)
    {
        double const inverse = 1.0 / (double)periodF;
        m_Rate = (float)inverse;
        float const blinkDuration = CompanionFloat(companion, 0x84);
        float const lit = blinkDuration <= periodF ? blinkDuration : periodF;
        m_BlinkFraction = (float)(inverse * lit);
    }

    m_Phase = (float)rand() * RAND_SCALE;

    // +0x18 / +0x24 (m_BlendColor / m_GlowColor) are not written by the constructor; FUN_00557860
    // sets both before anything reads them.
}

FlashLight::FlashLight(Vector const* inColor, Vector const* inMinColor, float period,
                         float inPhase, float blinkDuration, float inBulbSize, float inGlowSize)
{
    // FUN_00557630.
    MatrixSetIdentity(m_Orient);
    m_Pos = {0.0f, 0.0f, 0.0f};

    m_Color = *inColor;
    m_MinColor = *inMinColor;
    m_Phase = inPhase;
    m_BulbSize = inBulbSize;
    m_GlowSize = inGlowSize;
    m_FlareConeInnerCos = 0.0f;
    m_FlareConeOuterCos = 0.0f;
    m_Rate = 0.0f;
    m_BlinkFraction = 1.0f;

    // Only a positive period (not NaN) goes on.
    if (!(period > 0.0f))
        return;

    // The quotient is kept unrounded for the lit fraction.
    double const inverse = 1.0 / (double)period;
    m_Rate = (float)inverse;
    // Unordered takes BlinkDuration.
    float const lit = period < blinkDuration ? period : blinkDuration;
    m_BlinkFraction = (float)(inverse * (double)lit);

    // +0x18 / +0x24 (m_BlendColor / m_GlowColor) are not written, as in FUN_00557700.
}

void FlashLight::SetFrame(Csys const& frame)
{
    // FUN_00557810.
    m_Orient = frame.m_Orient;
    m_Pos = frame.m_Pos;
}

void FlashLight::Update(float delta)
{
    // FUN_00557860.
    m_BlendColor = m_Color;
    m_GlowColor = m_Color;
    if (m_Rate == 0.0f)
        return;

    // Phase wraps by its floor once it reaches 1.
    double const advanced = static_cast<double>(delta) * m_Rate + m_Phase;
    if (advanced < 1.0)
        m_Phase = static_cast<float>(advanced);
    else
        m_Phase = static_cast<float>(advanced - floor(advanced));

    // A triangle over the lit fraction of the period, 0 outside it.
    float level = 0.0f;
    if (m_Phase <= m_BlinkFraction)
    {
        level = m_Phase * (2.0f / m_BlinkFraction);
        if (level > 1.0f)
            level = 2.0f - level;
    }

    m_GlowColor.x = level * m_Color.x;
    m_GlowColor.y = level * m_Color.y;
    m_GlowColor.z = level * m_Color.z;
    m_BlendColor.x = (m_Color.x - m_MinColor.x) * level + m_MinColor.x;
    m_BlendColor.y = (m_Color.y - m_MinColor.y) * level + m_MinColor.y;
    m_BlendColor.z = (m_Color.z - m_MinColor.z) * level + m_MinColor.z;
}

void FlashLight::DrawShine(ICamera* camera)
{
    // FUN_005579b0. (Retail also copies the orientation to the stack and never reads it.)
    Vector const center = {m_Pos.x, m_Pos.y, m_Pos.z};

    // Nothing for a black m_GlowColor (any NaN component draws).
    if (m_GlowColor.x == 0.0f && m_GlowColor.y == 0.0f && m_GlowColor.z == 0.0f)
        return;

    double level = 1.0;
    if (m_FlareConeOuterCos > m_FlareConeInnerCos)
    {
        Vector dir;
        Win3DVec3Sub(&dir, &m_Pos, camera->GetPosition());
        FlashLightNormalizeFast(&dir);
        // The light's third axis; the dot (z + y) + x stays unrounded.
        float const axis[3] = {m_Orient.e[0][2], m_Orient.e[1][2], m_Orient.e[2][2]};
        double const dotWide =
            (static_cast<double>(dir.z) * axis[2] + static_cast<double>(dir.y) * axis[1]) +
            static_cast<double>(dir.x) * axis[0];
        // The first compare uses the unrounded dot, the second the rounded copy.
        float const dot = static_cast<float>(dotWide);
        if (dotWide < static_cast<double>(m_FlareConeInnerCos))
        {
            level = 0.0;
        }
        else if (dot < m_FlareConeOuterCos)
        {
            level = (static_cast<double>(dot) - static_cast<double>(m_FlareConeInnerCos)) /
                    (static_cast<double>(m_FlareConeOuterCos) -
                     static_cast<double>(m_FlareConeInnerCos));
        }
    }

    ColorRGB shade;
    ScaleVec3(&shade.r, &m_GlowColor.x, static_cast<float>(level));
    Win3DColor3f(shade.r, shade.g, shade.b);

    // The camera's first two columns (orientation read twice), scaled by m_GlowSize.
    const float* view = (const float*)camera->GetOrientation();
    float const right[3] = {view[0], view[3], view[6]};
    view = (const float*)camera->GetOrientation();
    float const up[3] = {view[1], view[4], view[7]};
    Vector r;
    ScaleVec3(&r.x, right, m_GlowSize);
    Vector u;
    ScaleVec3(&u.x, up, m_GlowSize);

    EmitFlareQuad(&center, &r, &u);
}

void FlashLight::DrawBulb(ICamera* camera)
{
    // FUN_00557d70. (Retail also copies the orientation to the stack and never reads it.)
    Vector const center = {m_Pos.x, m_Pos.y, m_Pos.z};

    // Nothing for a black m_BlendColor.
    if (m_BlendColor.x == 0.0f && m_BlendColor.y == 0.0f && m_BlendColor.z == 0.0f)
        return;

    Win3DColor3f(m_BlendColor.x, m_BlendColor.y, m_BlendColor.z);

    // The camera's first two columns, scaled by m_BulbSize.
    const float* view = (const float*)camera->GetOrientation();
    float const right[3] = {view[0], view[3], view[6]};
    view = (const float*)camera->GetOrientation();
    float const up[3] = {view[1], view[4], view[7]};
    Vector r;
    ScaleVec3(&r.x, right, m_BulbSize);
    Vector u;
    ScaleVec3(&u.x, up, m_BulbSize);

    EmitFlareQuad(&center, &r, &u);
}

FlashLightSet::FlashLightSet()
{
    // FUN_00558180.
}

FlashLightSet::~FlashLightSet()
{
    // FUN_005581b0.
    std::list<FlashLightEntry*>::iterator it = m_Entries.begin();
    for (; it != m_Entries.end(); ++it)
    {
        FlashLightEntry* entry = *it;
        if (entry == nullptr)
            continue;
        if (entry->light != nullptr)
            delete entry->light;
        delete entry;
    }
}

void FlashLightSet::Clear()
{
    // FUN_005582a0.
    std::list<FlashLightEntry*>::iterator it = m_Entries.begin();
    for (; it != m_Entries.end(); ++it)
    {
        FlashLightEntry* entry = *it;
        if (entry == nullptr)
            continue;
        if (entry->light != nullptr)
            delete entry->light;
        delete entry;
    }
    m_Entries.clear();
}

void FlashLightSet::Add(Archetype::ICliObj* companion, int hardpointIndex)
{
    // FUN_00558310.
    FlashLightEntry* entry = new FlashLightEntry;
    FlashLight* light = new FlashLight(companion);
    // An identity frame copied in again (the constructor already left the same values there).
    Matrix identity;
    MatrixSetIdentity(identity);
    light->m_Orient = identity;
    light->m_Pos = {0.0f, 0.0f, 0.0f};
    entry->light = light;
    entry->hardpointIndex = hardpointIndex;
    m_Entries.push_back(entry);
}

void FlashLightSet::Update(CHardpointSummary const* hardpoints, float delta)
{
    // FUN_00558470.
    std::list<FlashLightEntry*>::iterator it = m_Entries.begin();
    for (; it != m_Entries.end(); ++it)
    {
        FlashLightEntry* entry = *it;
        Csys const world = DALibEngineGetCsys(hardpoints->GetInstance(entry->hardpointIndex));
        // Retail reads get_info twice.
        Csys local;
        local.m_Pos = hardpoints->GetInfo(entry->hardpointIndex).position;
        local.m_Orient = hardpoints->GetInfo(entry->hardpointIndex).orient;
        Csys const placed = world.TransFromFrame(local);
        entry->light->m_Orient = placed.m_Orient;
        entry->light->m_Pos = placed.m_Pos;
        entry->light->Update(delta);
    }
}

void FlashLightSet::Draw(ICamera* camera)
{
    // FUN_00558580: at most 0x20 lights on the stack; one more raises DAT_006799c8.
    FlashLight* batch[0x20];
    int count = 0;
    std::list<FlashLightEntry*>::iterator it = m_Entries.begin();
    for (; it != m_Entries.end(); ++it)
    {
        if (count >= 0x20)
        {
            g_FlashlightBatchOverflow = true;
            break;
        }
        batch[count] = (*it)->light;
        ++count;
    }
    if (count > 0)
        DrawFlashlightFlares(batch, count, camera);
}

void DrawFlashlightFlares(FlashLight* const* lights, int count, ICamera* camera)
{
    // FUN_00558000.
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_FLASHLIGHTS) == 0)
        return;
    if (count == 0)
        return;

    Win3DSetViewport(camera, g_LightsCameraCpp, 0x339);
    Win3DApplyCamera(camera);
    // Additive, depth-tested (LESSEQUAL) without depth write, no culling, no fog.
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_ONE);
    Win3DSetDepthWrite(0);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthFunc(D3DCMP_LESSEQUAL);
    Win3DDisable(WIN3D_FOG);

    // The "shine" frame is bound without testing the result. Deviation: retail's out buffer is
    // uninitialised stack; the port zeroes it.
    unsigned long shineFrame[5] = {0, 0, 0, 0, 0};
    DALib::g_TextureLib->GetTextureFrame(g_FlashlightShineTexture, 0, shineFrame);
    Win3DBindTexture(reinterpret_cast<void*>(shineFrame[0]));
    Win3DBegin(WIN3D_QUADS);
    int index = 0;
    for (index = 0; index < count; ++index)
        lights[index]->DrawShine(camera);
    Win3DEnd();

    unsigned long bulbFrame[5] = {0, 0, 0, 0, 0};
    DALib::g_TextureLib->GetTextureFrame(g_FlashlightBulbTexture, 0, bulbFrame);
    Win3DBindTexture(reinterpret_cast<void*>(bulbFrame[0]));
    Win3DBegin(WIN3D_QUADS);
    for (index = 0; index < count; ++index)
        lights[index]->DrawBulb(camera);
    Win3DEnd();

    Win3DSetDepthFunc(D3DCMP_LESS);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(1);
    Win3DEnable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
}

void LoadFlashlightTextures()
{
    // FUN_00557550. The texture group is loaded, the two records taken by {name, CRC} through
    // TextureLib slot 12 (+0x30), and the group released straight away with slot 7 (+0x1c).
    int const group = MiscUtilLoadTextureLibrary("fx\\efx.txm");

    FlareTextureQuery query;
    // .rdata 0x005db6f8.
    query.name = "bulb";
    query.crc = DACOM_CRC::GetCRC32("bulb");
    DALib::g_TextureLib->FindTextureByCRC(&query, &g_FlashlightBulbTexture);

    query.name = "shine";
    query.crc = DACOM_CRC::GetCRC32("shine");
    DALib::g_TextureLib->FindTextureByCRC(&query, &g_FlashlightShineTexture);

    DALib::g_TextureLib->GarbageCollect(group);
}

void ReleaseFlashlightTextures()
{
    // FUN_005575e0. TextureLib slot 14 (+0x38) on each record that is set, then clear it.
    if (g_FlashlightBulbTexture != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(g_FlashlightBulbTexture);
        g_FlashlightBulbTexture = nullptr;
    }
    if (g_FlashlightShineTexture != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(g_FlashlightShineTexture);
        g_FlashlightShineTexture = nullptr;
    }
}
