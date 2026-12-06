// The asteroid field's bands and exclusion bands (AsteroidBand): the [Band] / [ExclusionBand]
// keys, the ring mesh and its pieces, the baked lighting, the per-frame fade and the piece draw.
// The field that owns them is in CliAsteroid.cpp.
//
// The class is declared in CliAsteroid.h.
//
// Retail: freelancer.exe, Client\Space\AsteroidBand (FUN_0054c630..FUN_0054d920 and neighbours).

#include "CliAsteroid.h"
#include "CliAsteroidInternal.h"
#include "AsteroidBillboardBatch.h"
#include "CliDynamicAsteroidGameobj.h"
#include "CliAsteroidMed.h"
#include "NebulaEffect.h" // g_CloudsMath (DAT_00679860), read by the band rings (FUN_0054c8b0)
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/Archetype.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "DACOM/IIDs.h"
#include "Common/Graphics/EngineLight.h"
#include "Core/GameOptions.h"
#include "Render/RenderPipeline.h"
#include "Render/IMesh.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"
#include "Render/Slots.h"      // Render::PipelineState
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "StarSys.h"
#include "Common/Graphics/OpenGL.h"
#include "X86Math/X86Math.h"

#include <list>
#include <math.h>
#include <new>
#include <stdio.h>
#include <string.h>
#include <vector>
#include <windows.h>

// Helpers local to this file.
namespace
{
    // DAT_006140a4 — two-sided band light soft threshold.
    constexpr float BAND_LIGHT_SOFT = 0.75f;
    // DAT_005c7f68 (0x3b808081), 1/255 as a float.
    constexpr float BAND_INV255 = 0.003921569f;
    // MSVC's signed `n % 2 == 0` idiom, as in FUN_0054c8b0: mask 0x80000001, and for a
    // negative value dec / or 0xfffffffe / inc.
    bool BandDiffIsEven(int diff)
    {
        unsigned u = (unsigned)diff & 0x80000001;
        if ((int)u < 0)
            u = ((u - 1) | 0xfffffffe) + 1u;
        return u == 0;
    }
} // namespace

// FUN_0054c580 (thiscall on the band), in retail store order. It writes nothing else:
// m_AmbientIntensity, m_Lit, m_UpdateCount and the pad bytes after m_OffsetPercent keep whatever
// the storage held -- ParseINI sets m_AmbientIntensity / RenderParts / m_Lit / m_UpdateCount
// when a section is read.
void AsteroidBand::Init()
{
    m_TintedDiffuse[0] = 1.0f;
    m_TintedDiffuse[1] = 1.0f;
    m_TintedDiffuse[2] = 1.0f;
    m_TintedAmbient.r = 1.0f;
    m_TintedAmbient.g = 1.0f;
    m_TintedAmbient.b = 1.0f;
    m_ColorShift.r = 1.0f;
    m_ColorShift.g = 1.0f;
    m_ColorShift.b = 1.0f;
    m_AmbientIncrease.r = 0.0f;
    m_AmbientIncrease.g = 0.0f;
    m_AmbientIncrease.b = 0.0f;
    m_Shape = nullptr;
    m_Zone = nullptr;
    m_Particles = nullptr;
    m_ParticleCount = 0;
    m_Height = 1000.0f;
    m_FadeDist[0] = 1500.0f;
    m_FadeDist[1] = 2500.0f;
    m_FadeDist[2] = 100000.0f;
    m_FadeDist[3] = 130000.0f;
    m_Offset = 0.0f;
    m_OffsetPercent = 0;
    m_TextureAspect = 1.0f;
    m_VertIncrease = 1;
    m_Pieces = nullptr;
    m_RenderParts = 0;
    m_CullMode = ASTEROID_BAND_CULL_NONE;
    m_FirstPiece = 0;
    m_MaxAlpha = 1.0f;
}

// FUN_0054d970(band, diffuse_tint, ambient_tint)
void AsteroidBand::ApplyTints(ColorRGB const* diffuse, ColorRGB const* ambient)
{
    ColorRGB const* const cs = &m_ColorShift;
    m_TintedDiffuse[0] = ClampTintUpper(cs->r * diffuse->r);
    m_TintedDiffuse[1] = ClampTintUpper(cs->g * diffuse->g);
    m_TintedDiffuse[2] = ClampTintUpper(cs->b * diffuse->b);
    m_TintedAmbient.r = ClampTintUpper(cs->r * ambient->r);
    m_TintedAmbient.g = ClampTintUpper(cs->g * ambient->g);
    m_TintedAmbient.b = ClampTintUpper(cs->b * ambient->b);
}

// FUN_0054dab0
void AsteroidBand::SetAmbientIncrease(ColorRGB const* rgb)
{
    m_AmbientIncrease.r = rgb->r;
    m_AmbientIncrease.g = rgb->g;
    m_AmbientIncrease.b = rgb->b;
}

// FUN_0054c630 — [Band] / ExclusionBand value keys into the band; `shape` is looked up in
// the field's own ShapeDB through FUN_00512660 (cmn\ShapeDB.h:0xf2 on a miss).
void AsteroidBand::ParseINI(INIReader& reader, ShapeDB* shapes)
{
    m_Lit = 0; // the pad bytes after it untouched
    m_UpdateCount = 0;
    m_AmbientIntensity = 1.0f;
    m_RenderParts = 1;

    if (!reader.ReadValue())
        return;

    do
    {
        if (reader.IsValue("shape"))
        {
            char const* name = reader.GetValueString();
            m_Shape = shapes->Find(name);
        }
        else if (reader.IsValue("texture_aspect"))
        {
            // 1.15 as a double (DAT_005e0ac0), rounded to float once.
            m_TextureAspect =
                (float)((double)reader.GetValueFloat(0) * 1.15);
        }
        else if (reader.IsValue("height"))
        {
            m_Height = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("offset_dist"))
        {
            m_OffsetPercent = 0;
            m_Offset = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("offset_percent"))
        {
            m_OffsetPercent = 1;
            m_Offset = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("color_shift"))
        {
            m_ColorShift.r = reader.GetValueFloat(0);
            m_ColorShift.g = reader.GetValueFloat(1);
            m_ColorShift.b = reader.GetValueFloat(2);
        }
        else if (reader.IsValue("fade"))
        {
            m_FadeDist[0] = reader.GetValueFloat(0);
            m_FadeDist[1] = reader.GetValueFloat(1);
            m_FadeDist[2] = reader.GetValueFloat(2);
            m_FadeDist[3] = reader.GetValueFloat(3);
        }
        else if (reader.IsValue("vert_increase"))
        {
            int v = FloatToIntTrunc(reader.GetValueFloat(0));
            if (v < 1)
                v = 1;
            m_VertIncrease = v;
        }
        else if (reader.IsValue("render_parts"))
        {
            int v = FloatToIntTrunc(reader.GetValueFloat(0));
            if (v < 1)
                v = 1;
            m_RenderParts = v;
        }
        else if (reader.IsValue("cull_mode"))
        {
            m_CullMode = FloatToIntTrunc(reader.GetValueFloat(0));
        }
        else if (reader.IsValue("ambient_intensity"))
        {
            m_AmbientIntensity = reader.GetValueFloat(0);
        }
    } while (reader.ReadValue());
}

// FUN_0054c600 -- free the band's particles and pieces; both pointers and both counts
// cleared. No null test of the band, as retail: the callers (the field destructor and
// ClearExclusionBands after a null test, and the embedded +0xfc band) never pass null.
void AsteroidBand::FreeRingMesh()
{
    operator delete(m_Particles);
    m_Particles = nullptr;
    m_ParticleCount = 0;
    operator delete(m_Pieces);
    m_Pieces = nullptr;
    m_RenderParts = 0;
}

// FUN_0054d920 (thiscall on the band) — a piece's centre. Index - m_FirstPiece, a negative
// result clamped to 0; nothing is tested for null.
float* AsteroidBand::GetPiecePos(int pieceIndex, float* outXYZ)
{
    int rel = pieceIndex - m_FirstPiece;
    if (rel < 0)
        rel = 0;
    Vector const* const center = &m_Pieces[rel].center;
    outXYZ[0] = center->x;
    outXYZ[1] = center->y;
    outXYZ[2] = center->z;
    return outXYZ;
}

// FUN_0054d950 (thiscall on the band) — a piece's radius, same index clamp, no null test.
float AsteroidBand::GetPieceRadius(int pieceIndex)
{
    int rel = pieceIndex - m_FirstPiece;
    if (rel < 0)
        rel = 0;
    return m_Pieces[rel].radius;
}

// FUN_0054cfb0 (thiscall on the band) — bake each particle's two lit colours from up to four
// directional lights near the zone. Retail tests nothing for null (the port tests only the
// zone, below); with no light at all m_Lit stays clear. x87 intermediates are modelled as
// doubles where retail keeps them unrounded.
void AsteroidBand::BakeLighting()
{
    // Retail has no test: an exclusion band whose zone was not found (logged at load) has
    // no ring and nothing to light; the port returns.
    if (m_Zone == nullptr)
        return;

    Vector const& zoneVec = m_Zone->GetPos();
    Vector zonePos = {zoneVec.x, zoneVec.y, zoneVec.z};
    CEngineLight* lightSlots[16];
    int const lightCount = SpaceCollectNearbyLights(lightSlots, 16, &zonePos.x, 100.0f, 0);
    if (lightCount == 0)
        return;

    // (system ambient / 255 + ambient_increase) * the tinted ambient. Red is rounded to float
    // at every step; green keeps the scaled byte and the sum unrounded, blue the sum.
    unsigned char const* const ambientBytes = StarSysAmbientColor();
    double const green255 = static_cast<double>(ambientBytes[1]) * BAND_INV255;
    float const blue255 = static_cast<float>(ambientBytes[2]) * BAND_INV255;
    ColorRGB ambient;
    ambient.r = (static_cast<float>(ambientBytes[0]) * BAND_INV255 + m_AmbientIncrease.r) *
                 m_TintedAmbient.r;
    ambient.g = static_cast<float>((green255 + m_AmbientIncrease.g) *
                                    m_TintedAmbient.g);
    ambient.b = static_cast<float>(
        (static_cast<double>(blue255) + m_AmbientIncrease.b) * m_TintedAmbient.b);

    // Type 3 lights only, at most four: direction (normalised, no zero guard) then colour.
    // The sample's result is not read, and every sample adds to Ambient.
    float lights[4][6];
    int dirCount = 0;
    for (int i = 0; i < lightCount && dirCount < 4; ++i)
    {
        CEngineLight* const light = lightSlots[i];
        if (light->GetType() != LIGHT_DIRECTIONAL)
            continue;
        float* const dir = lights[dirCount];
        light->Sample(&zonePos.x, dir, &ambient.r, dir + 3);
        ++dirCount;
        double const inv =
            1.0 / sqrt((static_cast<double>(dir[0]) * dir[0] + static_cast<double>(dir[1]) * dir[1]) +
                       static_cast<double>(dir[2]) * dir[2]);
        dir[0] = static_cast<float>(dir[0] * inv);
        dir[1] = static_cast<float>(dir[1] * inv);
        dir[2] = static_cast<float>(dir[2] * inv);
    }

    float const scale = m_AmbientIntensity;
    ambient.r = ambient.r * scale;
    ambient.g = ambient.g * scale;
    ambient.b = ambient.b * scale;

    double const softDenom = static_cast<double>(BAND_LIGHT_SOFT) + 1.0f;
    for (int p = 0; p < m_ParticleCount; ++p)
    {
        AsteroidBandParticle* const part = &m_Particles[p];
        float front[3] = {ambient.r, ambient.g, ambient.b};
        float back[3] = {ambient.r, ambient.g, ambient.b};
        for (int l = 0; l < dirCount; ++l)
        {
            float const* const dir = lights[l];
            float const* const color = lights[l] + 3;
            Vector const* const n = &part->m_Normal;
            // Summed x, z, then y. The first test reads the unrounded dot, everything after
            // it the float copy.
            double const dot = (static_cast<double>(dir[0]) * n->x + static_cast<double>(dir[2]) * n->z) +
                               static_cast<double>(dir[1]) * n->y;
            float const dotF = static_cast<float>(dot);
            if (-BAND_LIGHT_SOFT < dot)
            {
                double const t = (static_cast<double>(BAND_LIGHT_SOFT) + dotF) / softDenom;
                for (int c = 0; c < 3; ++c)
                    back[c] = back[c] + static_cast<float>(
                                            static_cast<double>(color[c]) * m_TintedDiffuse[c] * t);
            }
            if (!(-BAND_LIGHT_SOFT < -dotF))
                continue;

            double const t = (static_cast<double>(-dotF) + BAND_LIGHT_SOFT) / softDenom;
            for (int c = 0; c < 3; ++c)
                front[c] = front[c] + static_cast<float>(
                                          static_cast<double>(color[c]) * m_TintedDiffuse[c] * t);
        }
        // Capped from above only; 1.0 and NaN become 1.0.
        for (int c = 0; c < 3; ++c)
        {
            part->m_ColorFront[c] = ClampTintUpper(front[c]);
            part->m_ColorBack[c] = ClampTintUpper(back[c]);
        }
    }
    m_Lit = 1;
}

// FUN_0054c420 (thiscall on one particle) -- the particle's fade and facing flag from the
// camera position and the band's four squared fade distances. No null tests.
void AsteroidBandParticle::UpdateFade(Vector const* camPos, float innerSq, float nearSq, float farSq, float outerSq)
{
    float* const fade = &this->m_Fade;

    // Only the offsets are rounded to float; the squared length (x*x + z*z, then + y*y)
    // stays unrounded.
    float const dx = camPos->x - m_Pos.x;
    float const dy = camPos->y - m_Pos.y;
    float const dz = camPos->z - m_Pos.z;
    double const distSq = (static_cast<double>(dx) * dx + static_cast<double>(dz) * dz) +
                          static_cast<double>(dy) * dy;

    // bInside is set only by the inner branch. Each compare is ordered (NaN takes the
    // "else" way).
    bool inside = false;
    if (distSq > nearSq)
    {
        if (distSq < farSq)
        {
            *fade = 1.0f;
        }
        else if (distSq > outerSq)
        {
            *fade = 0.0f;
        }
        else
        {
            *fade = static_cast<float>((outerSq - distSq) / (outerSq - farSq));
        }
    }
    else if (distSq < innerSq)
    {
        *fade = 0.0f;
        inside = true;
    }
    else
    {
        *fade = static_cast<float>((distSq - innerSq) / (nearSq - innerSq));
    }

    if (!(*fade > 0.0f) && !inside)
        return;

    // The unit offset dotted with the normal, summed z, y, then x.
    Vector const* const n = &m_Normal;
    double const inv = 1.0 / sqrt(distSq);
    double const dot = (dz * inv * n->z + dy * inv * n->y) + dx * inv * n->x;
    m_Facing = (dot > 0.0) ? 1 : 0;
    // |Dot| rounded to float; 0.3 at DAT_005d3e08, 0.5 at DAT_005c75e0, 5 at DAT_005e0a60.
    float const absDot = static_cast<float>(fabs(dot));
    if (absDot < 0.3f)
    {
        *fade = 0.0f;
        return;
    }
    if (absDot < 0.5f)
        *fade = (absDot - 0.3f) * *fade * 5.0f;
}

// FUN_0054d410 (thiscall on the band) -- the band's per-frame update from FCliAsteroid::Update:
// the lighting baked on the second call (m_UpdateCount counts up while m_Lit is clear), then,
// unless MaxAlpha is below 0.001 (DAT_005c75f8), every particle's fade against the squares
// of the four fade distances.
void AsteroidBand::Update(Vector const* camPos)
{
    if (m_Lit == 0)
    {
        m_UpdateCount = m_UpdateCount + 1;
        if (m_UpdateCount > 1)
            BakeLighting();
    }

    if (m_MaxAlpha < 0.001)
        return;

    float const a = m_FadeDist[0];
    float const b = m_FadeDist[1];
    float const c = m_FadeDist[2];
    float const d = m_FadeDist[3];
    float const aSq = a * a;
    float const bSq = b * b;
    float const cSq = c * c;
    float const dSq = d * d;
    int const particleCount = this->m_ParticleCount;
    AsteroidBandParticle* const particles = this->m_Particles;
    for (int index = 0; index < particleCount; ++index)
        particles[index].UpdateFade(camPos, aSq, bSq, cSq, dSq);
}

// FUN_0054d4e0 (thiscall on the band) — Win3D triangle-pair quads for one piece index.
// Retail's first stack argument (the camera position FCliAsteroid::DrawFarPiece passes) is
// never read, so the port drops it. Nothing is tested for null.
void AsteroidBand::DrawPiece(int pieceIndex)
{
    if (m_Lit == 0)
        BakeLighting();

    // Rel = piece - m_FirstPiece; >= RenderParts or < 0 -> 0.
    int rel = pieceIndex - m_FirstPiece;
    int const renderParts = this->m_RenderParts;
    if (rel >= renderParts || rel < 0)
        rel = 0;

    // 0.01f at DAT_005c99c8; NaN goes on.
    float const maxAlpha = this->m_MaxAlpha;
    if (maxAlpha < 0.01f)
        return;

    int const vertInc = m_VertIncrease;
    float const invVertInc = (float)(1.0 / (double)vertInc);
    int const pointCount = m_ParticleCount;
    int const cullMode = this->m_CullMode;
    AsteroidBandParticle* const particles = this->m_Particles;

    // A shape binds its frame-0 handle, null included.
    TexShape const* shape = this->m_Shape;
    if (shape != nullptr)
        Win3DBindTexture(shape->GetGPUHandle(0));

    int const endIdx = m_Pieces[rel].endParticle;
    int const startIdx = m_Pieces[rel].firstParticle;
    int uCursor = 0;
    int uNext = 1;
    Win3DBegin(WIN3D_TRIANGLES);

    for (int pass = 0; pass < 2; ++pass)
    {
        // ASTEROID_BAND_CULL_BACK drops pass 0, ASTEROID_BAND_CULL_FRONT pass 1.
        if (pass + 1 == cullMode)
            continue;
        if (startIdx >= endIdx)
            continue;

        // A walks the piece's particles unwrapped; B is the next one, wrapped.
        int idx = startIdx;
        int remaining = endIdx - startIdx;
        int aIdx = idx;
        do
        {
            ++idx;
            if (uNext > vertInc)
            {
                uCursor -= vertInc;
                uNext -= vertInc;
            }
            int wrapIdx = idx;
            if (wrapIdx >= pointCount)
                wrapIdx -= pointCount;

            AsteroidBandParticle* const partA = &particles[aIdx];
            AsteroidBandParticle* const partB = &particles[wrapIdx];
            unsigned char const flagA = partA->m_Facing;
            unsigned char const flagB = partB->m_Facing;

            bool draw = false;
            if (pass == 0)
            {
                if (flagA == 0 || flagB == 0)
                    draw = true;
            }
            else if (pass != 1 || (flagA != 0 && flagB != 0))
            {
                draw = true;
            }

            if (draw)
            {
                float alphaA = partA->m_Fade;
                float alphaB = partB->m_Fade;
                float* colorA = nullptr;
                float* colorB = nullptr;
                if (flagA == 0)
                {
                    if (cullMode == ASTEROID_BAND_CULL_BACK)
                        alphaA = 0.0f;
                    colorA = partA->m_ColorBack;
                }
                else
                {
                    if (cullMode == ASTEROID_BAND_CULL_FRONT)
                        alphaA = 0.0f;
                    colorA = partA->m_ColorFront;
                }
                if (flagB == 0)
                {
                    if (cullMode == ASTEROID_BAND_CULL_BACK)
                        alphaB = 0.0f;
                    colorB = partB->m_ColorBack;
                }
                else
                {
                    if (cullMode == ASTEROID_BAND_CULL_FRONT)
                        alphaB = 0.0f;
                    colorB = partB->m_ColorFront;
                }

                // Skipped only when both alphas are strictly below 0.01f (NaN draws).
                if (!(alphaA < 0.01f) || !(alphaB < 0.01f))
                {
                    if (maxAlpha < alphaA)
                        alphaA = maxAlpha;
                    if (maxAlpha < alphaB)
                        alphaB = maxAlpha;

                    float const u0 = (float)uCursor * invVertInc;
                    float const u1 = (float)uNext * invVertInc;
                    float const halfH = partA->m_HalfHeight;
                    float const ax = partA->m_Pos.x;
                    float const ay = partA->m_Pos.y;
                    float const az = partA->m_Pos.z;
                    float const bx = partB->m_Pos.x;
                    float const by = partB->m_Pos.y;
                    float const bz = partB->m_Pos.z;

                    Win3DColor4f(colorA[0], colorA[1], colorA[2], alphaA);
                    Win3DTexCoord2f(u0, 1.0f);
                    Win3DVertex3f(ax, ay + halfH, az);
                    Win3DTexCoord2f(u0, 0.0f);
                    Win3DVertex3f(ax, ay - halfH, az);

                    Win3DColor4f(colorB[0], colorB[1], colorB[2], alphaB);
                    Win3DTexCoord2f(u1, 0.0f);
                    Win3DVertex3f(bx, by - halfH, bz);
                    Win3DTexCoord2f(u1, 0.0f);
                    Win3DVertex3f(bx, by - halfH, bz);
                    Win3DTexCoord2f(u1, 1.0f);
                    Win3DVertex3f(bx, by + halfH, bz);

                    Win3DColor4f(colorA[0], colorA[1], colorA[2], alphaA);
                    Win3DTexCoord2f(u0, 1.0f);
                    Win3DVertex3f(ax, ay + halfH, az);
                }
            }

            ++aIdx;
            ++uCursor;
            ++uNext;
            --remaining;
        } while (remaining != 0);
    }
    Win3DEnd();
}

// FUN_0054c8b0 (thiscall on the band) — builds the particle ring around the zone: the count
// from zone size * pi / (texture_aspect * height), positions on an ellipse in the zone's XZ
// plane rotated by its orientation, per-particle normals, then render_parts pieces. Retail
// tests nothing for null; the port tests the zone and the particle allocation (below). x87
// intermediates are modelled as doubles where retail keeps them unrounded. Both allocations
// use the nothrow form: VC6's operator new returns null on failure (a negative count)
// instead of throwing.
void AsteroidBand::BuildExclusionRings()
{
    if (this->m_Particles != nullptr)
        operator delete(this->m_Particles);

    m_Lit = 0;
    m_UpdateCount = 0;

    // Retail has no test (it faults at Zone->GetSize()): an exclusion band whose zone was
    // not found (logged at load) gets no ring: no particles and no pieces.
    if (this->m_Zone == nullptr)
    {
        this->m_Particles = nullptr;
        m_ParticleCount = 0;
        m_RenderParts = 0;
        return;
    }

    Universe::IZone* const zone = this->m_Zone;
    Vector size = zone->GetSize();
    // A z extent below 0.1 (NaN not) takes the x extent.
    if (size.z < 0.1f)
        size.z = size.x;

    // ((x + z) * pi) / (aspect * height) + 0.5, truncated, times vert_increase.
    double const countD = ((double)size.x + size.z) * 3.14159274f /
                              ((double)m_TextureAspect * m_Height) +
                          0.5f;
    int const pointCount = AsteroidFtol(countD) * m_VertIncrease;
    m_ParticleCount = pointCount;

    AsteroidBandParticle* const particles = static_cast<AsteroidBandParticle*>(
        operator new((unsigned)pointCount * sizeof(AsteroidBandParticle), std::nothrow));
    if (particles != nullptr)
    {
        for (int i = 0; i < pointCount; ++i)
        {
            AsteroidBandParticle* const part = &particles[i];
            // Two FUN_00422b80 vectors, then three single stores.
            part->m_ColorFront[0] = 1.0f;
            part->m_ColorFront[1] = 1.0f;
            part->m_ColorFront[2] = 1.0f;
            part->m_ColorBack[0] = 0.2f;
            part->m_ColorBack[1] = 0.2f;
            part->m_ColorBack[2] = 0.2f;
            part->m_Fade = 1.0f;
            part->m_HalfHeight = 1000.0f;
            part->m_Facing = 1;
        }
    }
    this->m_Particles = particles;

    // Retail has no test (it writes Part->Pos through the null pointer below): a failed
    // allocation (an absurd count from the band's data) leaves the band without a ring.
    if (particles == nullptr)
    {
        m_ParticleCount = 0;
        m_RenderParts = 0;
        return;
    }

    // The fade distances scale with the full height, then the height is halved.
    m_FadeDist[0] = m_FadeDist[0] * m_Height;
    m_FadeDist[1] = m_FadeDist[1] * m_Height;
    m_FadeDist[2] = m_FadeDist[2] * m_Height;
    m_FadeDist[3] = m_FadeDist[3] * m_Height;
    m_Height = m_Height * 0.5f;

    // GetSize again, then the orientation and the position.
    size = zone->GetSize();
    Matrix const& orient = zone->GetOrientation();
    Matrix mathOrient;
    for (int r = 0; r < 3; ++r)
    {
        for (int c = 0; c < 3; ++c)
            mathOrient.e[r][c] = orient.e[r][c];
    }
    Vector const zonePos = zone->GetPos();
    if (size.z < 0.1f)
        size.z = size.x;

    // The ring radii, each rounded to float. Retail also computes the y radius and never
    // reads it.
    float const offset = this->m_Offset;
    float radiusX = 0.0f;
    float radiusZ = 0.0f;
    if (m_OffsetPercent != 0)
    {
        radiusX = size.x * offset;
        radiusZ = offset * size.z;
    }
    else
    {
        radiusX = size.x - offset;
        radiusZ = size.z - offset;
    }

    // The count is re-read from the band on every pass.
    AsteroidBandParticle* part = particles;
    for (int i = 0; i < m_ParticleCount; ++i, ++part)
    {
        // (I / count) * 2pi, unrounded; cos and sin of the same angle (6.2831855f at
        // DAT_005da774).
        double const angle =
            ((double)i / m_ParticleCount) * 6.28318548f;
        Vector local;
        local.x = (float)(cos(angle) * radiusX);
        local.y = 0.0f;
        local.z = (float)(sin(angle) * radiusZ);
        part->m_Pos = local;
        // Retail tests DAT_00679860 inside the loop and acquires it when still null.
        if (g_CloudsMath == nullptr)
            g_CloudsMath = Acquire3DMathEngine();
        Vector world;
        g_CloudsMath->TransformMatrix(world, mathOrient, local);
        part->m_Pos.x = world.x + zonePos.x;
        part->m_Pos.y = world.y + zonePos.y;
        part->m_Pos.z = world.z + zonePos.z;
        part->m_HalfHeight = m_Height;
    }

    // Each normal: up x (next - this) plus up x (this - previous), each normalised, then the
    // sum normalised (no zero guards). Retail keeps the products with its 0.0 constant
    // (DAT_005c7474), so a NaN offset stays NaN; the roundings follow its stores.
    for (int i = 1; i <= m_ParticleCount; ++i)
    {
        int const count = m_ParticleCount;
        int prev = i - 2;
        if (prev < 0)
            prev += count;
        int next = i;
        if (next >= count)
            next -= count;

        AsteroidBandParticle* const cur = &this->m_Particles[i - 1];
        Vector const* const nextPos = &this->m_Particles[next].m_Pos;
        Vector const* const prevPos = &this->m_Particles[prev].m_Pos;

        double const dxN = (double)nextPos->x - cur->m_Pos.x;
        double const dyN = (double)nextPos->y - cur->m_Pos.y;
        double const dzN = (double)nextPos->z - cur->m_Pos.z;
        float const dxP = cur->m_Pos.x - prevPos->x;
        float const dyP = cur->m_Pos.y - prevPos->y;
        float const dzP = cur->m_Pos.z - prevPos->z;

        double const zeroN = dyN * 0.0;
        float const n1X = (float)(dzN - zeroN);
        double const n1Y = dxN * 0.0 - dzN * 0.0;
        float const n1Z = (float)((double)(float)zeroN - dxN);
        float const inv1 = (float)(
            1.0 / sqrt(((double)n1X * n1X + (double)n1Z * n1Z) +
                       n1Y * n1Y));
        float const n1XU = n1X * inv1;
        double const n1YU = n1Y * inv1;
        double const n1ZU = (double)n1Z * inv1;

        double const zeroP = (double)dyP * 0.0;
        double const n2X = (double)dzP - zeroP;
        float const n2Y =
            (float)((double)dxP * 0.0 - (double)dzP * 0.0);
        float const n2Z = (float)(zeroP - dxP);
        float const inv2 = (float)(
            1.0 / sqrt((n2X * n2X + (double)n2Z * n2Z) +
                       (double)n2Y * n2Y));
        double const n2XU = n2X * inv2;
        double const n2YU = (double)n2Y * inv2;
        float const n2ZU = (float)((double)n2Z * inv2);

        float const sx = (float)(n2XU + n1XU);
        float const sy = (float)(n2YU + n1YU);
        double const sz = (double)n2ZU + n1ZU;
        double const invN =
            1.0 / sqrt(((double)sx * sx + sz * sz) + (double)sy * sy);
        cur->m_Normal.x = (float)(sx * invN);
        cur->m_Normal.y = (float)(sy * invN);
        cur->m_Normal.z = (float)(sz * invN);
    }

    // render_parts capped at half the particle count: an unrounded compare (NaN and equal
    // keep it), truncated.
    double const half = (double)m_ParticleCount * 0.5f;
    if ((double)m_RenderParts > half)
        m_RenderParts = AsteroidFtol(half);

    m_Pieces = static_cast<AsteroidBandPiece*>(operator new(
        (unsigned)m_RenderParts * sizeof(AsteroidBandPiece), std::nothrow));

    // Even pieces: count / render_parts rounded to float once (no zero test), the running sum
    // unrounded; each end is the sum + 0.0001f (DAT_005db098), truncated.
    float const step =
        (float)((double)m_ParticleCount / m_RenderParts);
    double acc = 0.0;
    int start = 0;
    for (int i = 0; i < m_RenderParts; ++i)
    {
        acc += step;
        m_Pieces[i].firstParticle = start;
        start = AsteroidFtol(acc + 0.0001f);
        m_Pieces[i].endParticle = start;
    }

    // Each piece's centre and radius.
    for (int i = 0; i < m_RenderParts; ++i)
    {
        AsteroidBandPiece* const piece = &m_Pieces[i];
        int first = piece->firstParticle;
        int end = piece->endParticle;
        int const diff = end - first;
        int mid = first - AsteroidFtol((double)diff * -0.5f);
        int const count = m_ParticleCount;
        if (mid >= count)
            mid -= count;

        if (BandDiffIsEven(diff))
        {
            // The two middle particles, summed then halved, each step rounded to float.
            Vector const* const a = &this->m_Particles[mid].m_Pos;
            int mid2 = mid + 1;
            if (mid2 >= count)
                mid2 -= count;
            Vector const* const b = &this->m_Particles[mid2].m_Pos;
            piece->center.x = a->x + b->x;
            piece->center.y = a->y + b->y;
            piece->center.z = a->z + b->z;
            piece->center.x = piece->center.x * 0.5f;
            piece->center.y = piece->center.y * 0.5f;
            piece->center.z = piece->center.z * 0.5f;
        }
        else
        {
            Vector const* const a = &this->m_Particles[mid].m_Pos;
            piece->center = *a;
        }

        if (first >= count)
            first -= count;
        if (end >= count)
            end -= count;

        // The distances to the two end particles, (z*z + y*y) + x*x, unrounded; the larger
        // one is kept (the first on a tie or NaN).
        Vector const* const p0 = &this->m_Particles[first].m_Pos;
        Vector const* const p1 = &this->m_Particles[end].m_Pos;
        double const d0X = (double)piece->center.x - p0->x;
        double const d0Y = (double)piece->center.y - p0->y;
        double const d0Z = (double)piece->center.z - p0->z;
        double const dist0 = sqrt((d0Z * d0Z + d0Y * d0Y) + d0X * d0X);
        double const d1X = (double)piece->center.x - p1->x;
        double const d1Y = (double)piece->center.y - p1->y;
        double const d1Z = (double)piece->center.z - p1->z;
        double const dist1 = sqrt((d1Z * d1Z + d1Y * d1Y) + d1X * d1X);
        piece->radius = (float)(dist1 > dist0 ? dist1 : dist0);
    }
}
