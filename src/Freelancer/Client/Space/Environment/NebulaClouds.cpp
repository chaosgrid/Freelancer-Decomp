// The nebula's cloud puffs (NebulaClouds: the [Clouds] section, the per-frame update, the puff
// table and its draw) and the lightning flashes (NebulaLightning). The nebula (NebulaEffect.cpp)
// and the planetary ring (TexturePanels.cpp) each own cloud layers.
//
// The classes are declared in NebulaEffect.h.
//
// Retail: freelancer.exe, Client\Space\SpaceTerrainRenderComp.cpp (FUN_00550040..FUN_005529b0).

#include "NebulaEffect.h"
#include "NebulaEffectInternal.h"
#include "Port/BitCast.h"
#include "Common/ColorRGB.h"
#include "Space/Effects/CliLauncher.h" // CliEffectCompanionArmStop / EffectCompanion::Clear (+0xe4)
#include "Common/Graphics/MeshHolder.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Space/Effects/EffectBase.h"    // CEffectBase (the effect at Nebula +0xec)
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "Common/ClientMath.h"
#include "Render/PixelFormat.h"   // PixelFormatFromD3D / PixelFormatGetDesc (FUN_005b7010 / 005b7030)
#include "Space/Cameras/SpaceCamera.h"
#include "StarSys.h"
#include "Common/Graphics/ShapeDB.h"
#include "Common/Graphics/OpenGL.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Render/IRenderPipeline.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"
#include "Render/Slots.h"      // Render::DeviceAbility
#include "X86Math/X86Math.h"
#include "AsteroidBillboardBatch.h" // BillboardVertexCursor ({pointer, stride}, dtor FUN_00552b20)
#include "Space/Effects/EffectVertexBatch.h" // EffectVertexBatch::Destroy (FUN_0046e9c0), the atexit LAB_0050a020
#include "Common/Graphics/PartCache.h"    // FvfTexcoordBlockBytes (FUN_004061a0)
#include "Core/PerfOptions.h"
#include "Render/RenderPipeline.h"
#include "Resources/StringIDs.h"

#include <list>
#include <map>
#include <math.h>
#include <new>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <cmath>
#include <cstddef>
#include <cstring>

CI3DMathEngine* g_CloudsMath = nullptr; // DAT_00679860 (NebulaEffect.h)

// Constants local to this file.
namespace
{

    float const CLOUDS_RAND_SCALE = 3.0517578125e-05f; // DAT_005caeec = 1/32768

} // namespace

// FUN_00550180: only these fields; the rest of the 0x12c block keeps what operator new
// left there until the [Clouds] parse.
void NebulaClouds::Construct()
{
    m_DetailCountScale = 1.0f;
    m_DetailRadiusScale = 1.0f;
    m_Centre[0] = 0.0f;
    m_Centre[1] = 0.0f;
    m_Centre[2] = 0.0f;
    m_PuffTable = nullptr;
    m_PuffCountINI = 0;
    m_PuffCount = 0;
    m_Owner = nullptr;
    m_Loaded = 0;
    m_DisableBatcher = 0;
}

// FUN_00552530 (FUN_005524a0 inlines it), on the FPU: a = 1.0f - d;
// +0x08 = float(0.5f * a + d); +0xac = float((1.0f - e) * 0.707f + e), e = 1.0f - a * a
// (0.707f is DAT_005e0e10). No test of `this`.
void NebulaClouds::SetDetail(float detail)
{
    double const a = 1.0f - (double)detail;
    m_DetailCountScale = (float)(0.5f * a + detail);
    double const ease = 1.0f - a * a;
    m_DetailRadiusScale = (float)((1.0f - ease) * 0.707f + ease);
}

// FUN_00550cf0: free every non-null puff of the table (+0x00, count +0x0c re-read each
// step) and null its slot, then free the table. No test of the table pointer; +0x04 /
// +0xec are left alone.
void NebulaClouds::FreePuffTable()
{
    for (int i = 0; i < m_PuffCount; ++i)
    {
        if (m_PuffTable[i] != nullptr)
            operator delete(m_PuffTable[i]);
        m_PuffTable[i] = nullptr;
    }
    operator delete(m_PuffTable);
    m_PuffTable = nullptr;
}

// FUN_005501e0
void NebulaClouds::ReleaseBits()
{
    if (m_Loaded == 0)
        return;
    FreePuffTable();
    m_PuffCountINI = 0;
    m_Loaded = 0;
}

// FUN_00550040 (thiscall on the puff).
void NebulaCloudPuff::Fill(Vector const& sample, float scale, Vector const& minCorner,
                           Vector const& maxCorner, float const* weights, int weightCount)
{
    m_Position = sample;

    // Constants: double 0x005e0bd8, double(0.8f) 0x005e0bd0.
    int const rSize = rand();
    m_Size = (float)(
        ((double)rSize * CLOUDS_RAND_SCALE * 0.40000003576278687 +
         0.800000011920929) *
        scale);

    // x is rounded once after the add; y and z add Min to the rounded product.
    float const dx = maxCorner.x - minCorner.x;
    float const dy = maxCorner.y - minCorner.y;
    float const dz = maxCorner.z - minCorner.z;
    int const rTint = rand();
    double const t = (double)rTint * CLOUDS_RAND_SCALE;
    float const py = (float)(dy * t);
    float const pz = (float)(dz * t);
    m_Color.r = (float)(dx * t + minCorner.x);
    m_Color.g = py + minCorner.y;
    m_Color.b = pz + minCorner.z;

    int const rIndex = rand();
    m_ShapeIndex = (rIndex * weightCount) / 32768;

    // The weights accumulate on the FPU; the first running sum strictly above the pick
    // replaces +0x1c.
    int const rPick = rand();
    float const pick = (float)((double)rPick * CLOUDS_RAND_SCALE);
    double running = 0.0f;
    for (int i = 0; i < weightCount; ++i)
    {
        running += weights[i];
        if (pick < running)
        {
            m_ShapeIndex = i;
            break;
        }
    }

    m_ViewDepth = 0.0f;
    m_LightningTimer = -1.0f;
}

// FUN_00550b60: rebuild the puff table while +0xec is set.
void NebulaClouds::RebuildBits()
{
    if (m_Loaded == 0)
        return;

    // The table is the one pointer tested here.
    if (m_PuffTable != nullptr)
        FreePuffTable();

    // The new table is not tested for null.
    int const count = (int)(
        (double)m_PuffCountINI * m_DetailCountScale +
        0.5f);
    m_PuffCount = count;
    NebulaCloudPuff** const table =
        static_cast<NebulaCloudPuff**>(operator new((unsigned)count << 2));
    m_PuffTable = table;

    for (int i = 0; i < m_PuffCount; ++i)
    {
        NebulaCloudPuff* puff = static_cast<NebulaCloudPuff*>(operator new(sizeof(NebulaCloudPuff)));
        if (puff != nullptr)
        {
            puff->m_Active = 0;
            puff->m_Hidden = 0;
        }
        table[i] = puff;

        // Box +0x78 / +0x84, weights +0x48, count +0x68.
        Vector const sample = RandomInsideSphere(m_CloudRadius);
        float const scale = m_PuffRadius * m_DetailRadiusScale;
        puff->Fill(sample, scale,
                   m_PuffColorA,
                   m_PuffColorB,
                   m_PuffWeights, m_PuffShapeCount);

        Vector const drift = RandomInsideSphere(m_PuffDrift);
        puff->m_Velocity[0] = drift.x;
        puff->m_Velocity[1] = drift.y;
        puff->m_Velocity[2] = drift.z;

        // A lightning duration <= 0 or unordered gives timer -1.0f. Constants 0x005e0df8 /
        // 0x005db0b8.
        if (!(m_LightningDuration > 0.0f))
        {
            puff->m_LightningTimer = -1.0f;
        }
        else
        {
            int const rPhase = rand();
            puff->m_LightningTimer = (float)(
                (-0.800000011920929 -
                 (double)rPhase * CLOUDS_RAND_SCALE * 0.699999988079071) *
                m_LightningGap);
        }
        puff->m_Active = 1;
    }
}

// FUN_005524a0: frees the table without the +0xec test, then the FUN_00552530 factors and
// FUN_00550b60 (which tests +0xec itself). No test of `this`.
void NebulaClouds::ApplyDetail(float detail)
{
    FreePuffTable();
    SetDetail(detail);
    RebuildBits();
}

// Helpers local to this file.
namespace
{

    // DAT_006140b0 (.data, initialised 1, read only by FUN_00550d40): puff sort direction.
    // Non-zero sorts the table by descending +0x54, zero by ascending.
    int g_CloudsSortDescending = 1;

    // g_CloudsMath (DAT_00679860), see NebulaEffect.h.
    CI3DMathEngine* AcquireCloudsMath()
    {
        if (g_CloudsMath == nullptr)
            g_CloudsMath = Acquire3DMathEngine();
        return g_CloudsMath;
    }

    // .rdata constants read by FUN_00550d40.
    float const CLOUDS_CULL_SLACK = 1.0199999809265137f;    // DAT_005e0e04
    float const CLOUDS_EXCLUSION_DEPTH = 0.8999999761581421f; // DAT_005e0e00
    double const CLOUDS_DRIFT_SPAN = 0.699999988079071;     // DAT_005db0b8
    double const CLOUDS_DRIFT_BASE = -0.800000011920929;    // DAT_005e0df8
    double const CLOUDS_TWO_PI = 6.2831854820251465;        // DAT_005c97f8
    float const CLOUDS_DRIFT_SPEED = 5.0f;                  // DAT_005d8464

} // namespace

// FUN_00550d40. Callers: the nebula update (visibility = nebula +0x294, manager = nebula
// +0x34) and the TexturePanels update (visibility = panels +0x70, manager = null).
// Each puff drifts by its velocity; its lightning timer runs while lightning_duration is
// positive (NebulaCloudPuff).
void NebulaClouds::Update(ICamera* camera, float dt, float visibility,
                          Exclusion::CNebulaExclusionZoneMgr* exclusionMgr)
{
    if (m_Loaded == 0)
        return;

    int const puffCount = m_PuffCount;
    int budget = (int)((double)visibility /
                                  (double)m_BudgetVisibility *
                                  (double)puffCount);
    m_PuffBudget = budget;
    if (budget < 0)
        m_PuffBudget = 0;
    else if (budget > puffCount)
        m_PuffBudget = puffCount;

    // Fade: an ordered visibility <= 0 gives 0.0; everything else below the full value
    // (including unordered) divides.
    float const fullVisibility = m_FullVisibility;
    if (visibility > fullVisibility)
        m_Fade = 1.0f;
    else if (visibility <= 0.0f)
        m_Fade = 0.0f;
    else
        m_Fade = visibility / fullVisibility;

    ICamera* const cam = camera;
    float const radius = m_CloudRadius;
    float const ahead = m_NearFadeReach + radius;
    m_CentreAhead = ahead;
    float cullDistSq = (float)((double)radius * radius *
                                          (double)CLOUDS_CULL_SLACK);
    Vector aheadLocal;
    aheadLocal = {0.0f, 0.0f, -ahead};

    // Cloud centre +0xf4 = the camera transform applied to that vector.
    Transform const* const camXf = reinterpret_cast<Transform const*>(cam->GetOrientation());
    Vector centre;
    AcquireCloudsMath()->TransformXform(centre, *camXf, aheadLocal);
    m_Centre[0] = centre.x;
    m_Centre[1] = centre.y;
    m_Centre[2] = centre.z;

    NebulaCloudPuff** const table = m_PuffTable;

    // Pass 1: cull.
    int active = 0;
    for (int i = 0; i < m_PuffCount; ++i)
    {
        NebulaCloudPuff* const puff = table[i];
        // An ordered fade <= 0 deactivates every puff.
        if (m_Fade <= 0.0f)
        {
            puff->m_Active = 0;
            puff->m_Hidden = 1;
        }
        if (puff->m_Active == 0)
            continue;
        // <= and unordered distances stay active.
        double const dx = (double)m_Centre[0] - puff->m_Position.x;
        double const dy = (double)m_Centre[1] - puff->m_Position.y;
        double const dz = (double)m_Centre[2] - puff->m_Position.z;
        double const distSq = dz * dz + dy * dy + dx * dx;
        if (distSq > cullDistSq)
        {
            puff->m_Active = 0;
            puff->m_Hidden = 1;
        }
        else
            ++active;
    }

    // The second pass lowers this to the nearest lightning anchor distance; nothing reads
    // the result.
    float nearestDistSq = (float)((double)m_LLightRange *
                                             m_LLightRange);

    // Bubble sort by +0x54 until a pass makes no swap; unordered pairs never swap.
    for (;;)
    {
        if (m_PuffCount <= 1)
            break;
        int swaps = 0;
        for (int j = 1; j < m_PuffCount; ++j)
        {
            NebulaCloudPuff* const left = table[j - 1];
            NebulaCloudPuff* const right = table[j];
            float const l = left->m_ViewDepth;
            float const r = right->m_ViewDepth;
            bool const swap = g_CloudsSortDescending != 0 ? (l < r) : (l > r);
            if (swap)
            {
                table[j - 1] = right;
                ++swaps;
                table[j] = left;
            }
        }
        if (swaps <= 0)
            break;
    }

    // Pass 2: respawn, lightning, move.
    for (int i = 0; i < m_PuffCount; ++i)
    {
        // An inactive puff respawns while fewer than the budget are active.
        if (table[i]->m_Active == 0 && active < m_PuffBudget)
        {
            // On the sphere of radius R around the centre.
            float const spawnRadius = m_CloudRadius;
            Vector const onSphere = RandomOnUnitSphere();
            float const sz = (float)((double)spawnRadius * onSphere.z);
            float* const pos = &table[i]->m_Position.x;
            pos[0] = (float)((double)spawnRadius * onSphere.x +
                                        m_Centre[0]);
            pos[1] = (float)((double)spawnRadius * onSphere.y +
                                        m_Centre[1]);
            pos[2] = (float)((double)sz + m_Centre[2]);

            Vector const vel = RandomInsideSphere(m_PuffDrift);
            table[i]->m_Velocity[0] = vel.x;
            table[i]->m_Velocity[1] = vel.y;
            table[i]->m_Velocity[2] = vel.z;

            // Visibility not below +0x10c accepts outright; otherwise the owner zone
            // (+0xc4, null rejects) must report a density above 0 at the new position.
            bool accept = true;
            if (!(visibility >= m_AcceptVisibility))
            {
                Universe::IZoneImmersion const* const owner = m_Owner;
                if (owner == nullptr)
                    accept = false;
                else
                {
                    float const density =
                        (float)owner->GetImmersion(*reinterpret_cast<Vector const*>(pos));
                    if (!((double)density > 0.0))
                        accept = false;
                }
            }

            if (accept)
            {
                // Inside an exclusion zone deeper than 0.9 it stays hidden.
                ++active;
                table[i]->m_Active = 1;
                table[i]->m_Hidden = 0;
                if (exclusionMgr != nullptr)
                {
                    Exclusion::NebulaExclusionZone* hitZone;
                    float depth = -1.0f;
                    if (exclusionMgr->IsInExclusionZone(
                            table[i]->m_Position, &hitZone, &depth,
                            true) &&
                        depth > CLOUDS_EXCLUSION_DEPTH)
                        table[i]->m_Hidden = 1;
                }
            }
        }

        // Only active, visible puffs flash and move.
        NebulaCloudPuff* const puff = table[i];
        if (puff->m_Active == 0 || puff->m_Hidden != 0)
            continue;

        float* const timer = &puff->m_LightningTimer;
        float const period = m_LightningDuration;
        if (period > 0.0f)
        {
            // The branch is taken on the OLD timer value; < 0 and unordered go to the
            // zero-crossing test.
            float const oldTimer = *timer;
            *timer = (float)((double)dt + oldTimer);
            if (oldTimer >= 0.0f)
            {
                // Lightning anchor +0x20.
                if (m_LLightRange > 0.0f)
                {
                    const float* const camPos = (const float*)cam->GetPosition();
                    double const ax = (double)puff->m_LightningAnchor[0] - camPos[0];
                    double const ay = (double)puff->m_LightningAnchor[1] - camPos[1];
                    double const az = (double)puff->m_LightningAnchor[2] - camPos[2];
                    double const anchorDistSq = az * az + ay * ay + ax * ax;
                    if (anchorDistSq < nearestDistSq)
                        nearestDistSq = (float)anchorDistSq;
                }
                // Past the period the timer restarts negative.
                if (*timer > period)
                {
                    int const r = rand();
                    *timer = (float)(
                        (CLOUDS_DRIFT_BASE -
                         (double)r * CLOUDS_RAND_SCALE * CLOUDS_DRIFT_SPAN) *
                        m_LightningGap);
                }
            }
            else if (*timer >= 0.0f)
            {
                // The timer just crossed zero: anchor = position; the lightning direction is
                // a random in-plane direction of LookMatrix(anchor - camera), length 5.0.
                puff->m_LightningAnchor[0] = puff->m_Position.x;
                puff->m_LightningAnchor[1] = puff->m_Position.y;
                puff->m_LightningAnchor[2] = puff->m_Position.z;
                const Vector* const camPos = cam->GetPosition();
                Vector toAnchor;
                toAnchor.x = puff->m_LightningAnchor[0] - camPos->x;
                toAnchor.y = puff->m_LightningAnchor[1] - camPos->y;
                toAnchor.z = puff->m_LightningAnchor[2] - camPos->z;
                Matrix const look = LookMatrix(toAnchor);

                int const rAngle = rand();
                double const angle = (double)rAngle * CLOUDS_RAND_SCALE * CLOUDS_TWO_PI;
                Vector inPlane;
                inPlane.x = (float)cos(angle);
                inPlane.y = (float)sin(angle);
                inPlane.z = 0.0f;
                Vector dir;
                AcquireCloudsMath()->TransformMatrix(
                    dir, look, inPlane);
                float* const driftDir = puff->m_LightningDir;
                driftDir[0] = dir.x;
                driftDir[1] = dir.y;
                driftDir[2] = dir.z;
                double const len = sqrt((double)driftDir[0] * driftDir[0] +
                                        (double)driftDir[1] * driftDir[1] +
                                        (double)driftDir[2] * driftDir[2]);
                double const scale = (double)CLOUDS_DRIFT_SPEED / len;
                driftDir[0] = (float)(scale * driftDir[0]);
                driftDir[1] = (float)(scale * driftDir[1]);
                driftDir[2] = (float)(scale * driftDir[2]);

                int const rPhase = rand();
                puff->m_LightningPhase =
                    (float)((double)rPhase * CLOUDS_RAND_SCALE);
            }

            // < 0 and unordered skip.
            if (*timer >= 0.0f)
            {
                int const RA = rand();
                float const a = (float)((double)RA * CLOUDS_RAND_SCALE);
                int const RB = rand();
                puff->m_LightningFlash = (float)(
                    (double)RB * a * CLOUDS_RAND_SCALE);
            }
        }

        float* const pos = &puff->m_Position.x;
        float const stepZ = (float)((double)dt * puff->m_Velocity[2]);
        pos[0] = (float)((double)dt * puff->m_Velocity[0] + pos[0]);
        pos[1] = (float)((double)dt * puff->m_Velocity[1] + pos[1]);
        pos[2] = (float)((double)stepZ + pos[2]);
    }

    m_ActiveCount = active;
}

// FUN_005513b0 (arg the nebula's exclusion manager): re-seed every puff of the table
// around the clouds centre (+0xf4..+0xfc). No test of `this`, the table or a puff.
void NebulaClouds::RegenExcluded(void* exclusionCtx)
{
    Exclusion::CNebulaExclusionZoneMgr* const exclMgr =
        static_cast<Exclusion::CNebulaExclusionZoneMgr*>(exclusionCtx);
    for (int i = 0; i < m_PuffCount; ++i)
    {
        NebulaCloudPuff* const puff = m_PuffTable[i];
        // Past the budget (+0x10) -> hidden.
        if (i >= m_PuffBudget)
        {
            puff->m_Active = 0;
            puff->m_Hidden = 1;
            continue;
        }

        Vector const sample = RandomInsideSphere(m_CloudRadius);
        puff->m_Position.x = m_Centre[0] + sample.x;
        puff->m_Position.y = m_Centre[1] + sample.y;
        puff->m_Position.z = m_Centre[2] + sample.z;
        Vector const drift = RandomInsideSphere(m_PuffDrift);
        puff->m_Velocity[0] = drift.x;
        puff->m_Velocity[1] = drift.y;
        puff->m_Velocity[2] = drift.z;

        // A null zone (+0xc4) counts as outside; only an immersion strictly above 0 is in.
        Universe::IZoneImmersion const* const zone = m_Owner;
        if (zone == nullptr ||
            !(zone->GetImmersion(puff->m_Position) > 0.0))
        {
            puff->m_Active = 0;
            puff->m_Hidden = 1;
            continue;
        }

        // An exclusion hit deeper than 0.9f (0x005e0e00) hides it again.
        puff->m_Active = 1;
        puff->m_Hidden = 0;
        if (exclMgr == nullptr)
            continue;

        Exclusion::NebulaExclusionZone* hitZone = nullptr;
        float hitDist = -1.0f;
        if (exclMgr->IsInExclusionZone(puff->m_Position, &hitZone,
                                          &hitDist, true) &&
            hitDist > 0.9f)
        {
            puff->m_Hidden = 1;
        }
    }
}

// FUN_00506f00. No test of `this`.
void NebulaClouds::Destroy(unsigned char flags)
{
    ReleaseBits();
    if ((flags & 1) != 0)
        operator delete(this);
}

// FUN_00550240 -- the [Clouds] section. Shapes is the owner's ShapeDB (nebula or
// TexturePanels +0x04). No test of `this`.
void NebulaClouds::ParseINI(INIReader& reader, ShapeDB* shapes)
{
    if (m_Loaded != 0)
    {
        FreePuffTable();
        m_PuffCountINI = 0;
        m_Loaded = 0;
    }

    // Defaults; +0x11c, +0x128, +0x90..+0x98 and +0x18..+0x44 are left as they are.
    m_ZWriteClouds = 0;
    m_NoCloudBlend = 0;
    m_DisableLightningFlash = 0;
    m_DisableLightningBolts = 0;
    m_DisableClouds = 0;
    m_Up.z = 0.0f;
    m_Up.x = 1.0f;
    m_Up.y = 1.0f;
    {
        // Normalised on the FPU, no zero test.
        float* const n = &m_Up.x;
        double const inv = 1.0f / sqrt(((double)n[0] * n[0] +
                                        (double)n[1] * n[1]) +
                                       (double)n[2] * n[2]);
        n[0] = (float)(inv * n[0]);
        n[1] = (float)(inv * n[1]);
        n[2] = (float)(inv * n[2]);
    }
    m_LightningSize = 1.0f;
    m_LightningIntensity = 1.0f;
    m_PuffRadius = 50.0f;
    m_PuffMaxAlpha = 0.75f;
    m_LightningDuration = 0.0f;
    m_PuffDrift = 0.0f;
    m_MaxDistance = 1500.0f;
    m_LLightRange = 0.0f;
    m_PuffShapeCount = 0;
    for (int i = 0; i < 8; ++i)
        m_PuffWeights[i] = 1.0f;
    m_NearFadeStart = 50.0f;
    m_NearFadeEnd = 100.0f;
    m_FullVisibility = BitCast<float>(0x3dcccccdu);
    m_BudgetVisibility = BitCast<float>(0x3e99999au);
    m_AcceptVisibility = BitCast<float>(0x3e99999au);
    Unknown_0xf0 = 0;

    // How many puff_colora / puff_colorb keys were taken (at most two).
    int colorCount = 0;
    while (reader.ReadValue())
    {
        if (reader.IsValue("puff_count"))
        {
            m_PuffCountINI = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("puff_radius"))
        {
            m_PuffRadius = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("puff_colora") || reader.IsValue("puff_colorb"))
        {
            // Either name fills the next of the two colour slots (+0x78, +0x84) in the
            // order the keys come; the first one also seeds the second slot. A third is
            // ignored.
            if (colorCount < 2)
            {
                ColorRGB color;
                ReadColor255(reader, &color.r);
                float* const dest = colorCount == 0 ? &m_PuffColorA.x : &m_PuffColorB.x;
                dest[0] = color.r;
                dest[1] = color.g;
                dest[2] = color.b;
                if (colorCount == 0)
                {
                    float* const second = &m_PuffColorB.x;
                    second[0] = dest[0];
                    second[1] = dest[1];
                    second[2] = dest[2];
                }
                ++colorCount;
            }
        }
        else if (reader.IsValue("puff_shape"))
        {
            // At most eight (+0x68). A miss is the ShapeDB warning and then this file's own
            // error; the null shape is stored anyway.
            if (m_PuffShapeCount < 8)
            {
                char const* const name = reader.GetValueString();
                TexShape* const shape = shapes->Find(name);
                if (shape == nullptr)
                {
                    char const* const file = reader.GetFileName();
                    g_Fdump(FDUMP_ERROR,
                          "%s(%d) : *** ERROR: Texture Shape (%s) not found for [Clouds] in "
                          "file (%s)",
                          "E:\\FL\\Scratch\\Source\\Client\\Space\\SpaceTerrainRenderComp.cpp",
                          0x523, reader.GetValueString(), file);
                }
                m_PuffShapes[m_PuffShapeCount] = shape;
                ++m_PuffShapeCount;
            }
        }
        else if (reader.IsValue("puff_weights"))
        {
            for (int i = 0; i < m_PuffShapeCount; ++i)
                m_PuffWeights[i] = reader.GetValueFloat(i);
        }
        else if (reader.IsValue("puff_opacity"))
        {
            // Recognised and ignored.
        }
        else if (reader.IsValue("puff_max_alpha"))
        {
            m_PuffMaxAlpha = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("puff_drift"))
        {
            m_PuffDrift = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("lightning_shape"))
        {
            // Four shapes (+0x18..+0x24); each value is copied into a 32-byte buffer
            // (FUN_00417c50, at most 31 characters) before the find; a miss stores null.
            for (int i = 0; i < 4; ++i)
            {
                char buf[0x20];
                buf[0] = '\0';
                char const* const src = reader.GetValueString((unsigned)i);
                if (src != nullptr)
                {
                    size_t len = strlen(src);
                    if (len >= sizeof(buf))
                        len = sizeof(buf) - 1;
                    memcpy(buf, src, len);
                    buf[len] = '\0';
                }
                m_LightningShapes[i] = shapes->Find(buf);
            }
        }
        else if (reader.IsValue("lightning_color"))
        {
            ReadColor255(reader, &m_LightningColor.r);
        }
        else if (reader.IsValue("lightning_gap"))
        {
            m_LightningGap = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("lightning_duration"))
        {
            m_LightningDuration = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("lightning_size"))
        {
            m_LightningSize = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("llight_range"))
        {
            m_LLightRange = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("llight_color"))
        {
            ReadColor255(reader, &m_LLightColor.r);
        }
        else if (reader.IsValue("lightning_intensity"))
        {
            m_LightningIntensity = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("max_distance"))
        {
            m_MaxDistance = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("near_fade_distance"))
        {
            // A second value strictly below the first warns and swaps the two.
            m_NearFadeStart = reader.GetValueFloat(0);
            m_NearFadeEnd = reader.GetValueFloat(1);
            if (m_NearFadeEnd < m_NearFadeStart)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                      "E:\\FL\\Scratch\\Source\\Client\\Space\\SpaceTerrainRenderComp.cpp",
                      0x555, "near_fade_distances are flipped");
                float const farValue = m_NearFadeEnd;
                m_NearFadeEnd = m_NearFadeStart;
                m_NearFadeStart = farValue;
            }
        }
        else if (reader.IsValue("no_cloud_blend"))
        {
            m_NoCloudBlend = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("zwrite_clouds"))
        {
            m_ZWriteClouds = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("disable_clouds"))
        {
            m_DisableClouds = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("disable_wisps"))
        {
            m_DisableWisps = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("disable_lightning_flash"))
        {
            m_DisableLightningFlash = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("disable_lightning_bolts"))
        {
            m_DisableLightningBolts = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("disable_batcher"))
        {
            m_DisableBatcher = (int)reader.GetValueFloat(0);
        }
    }

    // Weights normalised; the sum stays on the FPU, no zero test.
    m_Loaded = 1;
    {
        float* const weights = m_PuffWeights;
        int const weightCount = m_PuffShapeCount;
        double sum = 0.0f;
        for (int i = 0; i < weightCount; ++i)
            sum += weights[i];
        if (weightCount > 0)
        {
            double const invSum = 1.0f / sum;
            for (int i = 0; i < m_PuffShapeCount; ++i)
                weights[i] = (float)(invSum * weights[i]);
        }
    }

    m_PuffCount = m_PuffCountINI;
    m_PuffBudget = m_PuffCountINI;
    m_CloudRadius =
        (float)((double)m_MaxDistance * 0.5f + m_PuffRadius);
    RebuildBits();

    // +0xbc, the near-fade reach; only a +0xe4 strictly above 0 computes it.
    float const nearFade = m_NearFadeStart;
    if (!(nearFade > 0.0f))
    {
        m_NearFadeReach = 0.0f;
        return;
    }
    // Tangent constant: double 0x005e0be0. A is rounded to float, BReach stays on the FPU.
    double const tanValue = tan(0.6108652551968893);
    double const reach = m_CloudRadius;
    float const a = (float)(reach * 0.8f / tanValue - nearFade);
    double const bReach =
        (tanValue * nearFade + (double)m_PuffRadius * 1.2f) * 1.25f;
    double x;
    if (bReach > reach)
        x = a;
    else
        x = sqrt(reach * reach - bReach * bReach);
    if (x > a)
        x = a;
    // Only an ordered "less" becomes 0.
    double const result = (x + nearFade) - reach;
    m_NearFadeReach = (float)result;
    if (result < 0.0)
        m_NearFadeReach = 0.0f;
}

// -------------------------------------------------------------------- FUN_00551500

// Helpers local to this file.
namespace
{
    // DAT_005e09c8 used by FUN_00551500
    unsigned long const g_RsCloudsDraw[] = {D3DRS_COLORVERTEX, 1,
                                           D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1, 0};
    // DAT_005e09e0 -- restore after DrawClouds: only 0x8d (the table is {0x8d, 0, 0}).
    unsigned long const g_RsCloudsRestore[] = {D3DRS_COLORVERTEX, 0, 0};
    // DAT_005e09f0 / DAT_005e0a28 -- TSS stage0/1 tables used by FUN_00551500
    unsigned long const g_TssClouds0[] = {D3DTSS_COLOROP, D3DTOP_MODULATE,
                                         D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                         D3DTSS_COLORARG2, D3DTA_DIFFUSE,
                                         D3DTSS_ALPHAOP, D3DTOP_MODULATE,
                                         D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
                                         D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0};
    unsigned long const g_TssClouds1[] = {D3DTSS_COLOROP, D3DTOP_DISABLE,
                                         D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                         D3DTSS_COLORARG2, D3DTA_CURRENT,
                                         D3DTSS_ALPHAOP, D3DTOP_DISABLE,
                                         D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
                                         D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};

    // DAT_00679864 -- incremented once per written puff; nothing in retail reads it back.
    int g_CloudsPuffsDrawn = 0;

    // DAT_00679860 through the lazy test retail repeats inline at each of its three reads.
    CI3DMathEngine* CloudsMath()
    {
        if (g_CloudsMath == nullptr)
            g_CloudsMath = Acquire3DMathEngine();
        return g_CloudsMath;
    }

    // FUN_00507e70 (cdecl): one Newton step, returned on the FPU (same body as NebulaEffect.cpp's
    // NebulaInvSqrt, which lives in that file's anonymous namespace).
    double CloudsInvSqrt(float x)
    {
        int xBits = BitCast<int>(x);
        int const yBits = 0x5f3759df - (xBits >> 1);
        float y = BitCast<float>(yBits);
        return (1.5f - static_cast<double>(y) * y * x * 0.5f) * y;
    }

    // MSVCRT _ftol (FUN_005b7ec0): truncation toward zero into EDX:EAX; the callers here keep EAX.
    unsigned CloudsFtol(double x)
    {
        return (unsigned)static_cast<long long>(x);
    }

    void LockPuffVertices(int vertTotal, VertexMemoryLock& desc, BillboardVertexCursor& posCursor,
                          BillboardVertexCursor& diffCursor, BillboardVertexCursor& uvCursor)
    {
        // DrawClouds' vertex lock: on success the three cursors point into the locked memory.
        if (DALib::g_VertexBuffer->LockVertexMemory(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, (unsigned int)vertTotal,
                                                   &desc) == GR_OK)
        {
            unsigned const fvf = (unsigned)desc.listing.fvf;
            unsigned char* const base = (unsigned char*)desc.vertices;
            int const normalBytes = (fvf & D3DFVF_NORMAL) != 0 ? 0xc : 0;
            int const diffBytes = FvfDiffuseNormalBytes((unsigned char)fvf);
            int const posBytes = FvfPositionBytes((unsigned char)fvf) + normalBytes;
            int const stride = FvfTexcoordBlockBytes(fvf) + (posBytes + diffBytes);
            posCursor.m_Ptr = base;
            posCursor.m_Stride = stride;
            diffCursor.m_Ptr = base + (FvfPositionBytes((unsigned char)fvf) + normalBytes);
            diffCursor.m_Stride = stride;
            uvCursor.m_Ptr = base + (FvfPositionBytes((unsigned char)fvf) +
                                   (normalBytes + FvfDiffuseNormalBytes((unsigned char)fvf)));
            uvCursor.m_Stride = stride;
        }
    }
} // namespace

// FUN_00551500 (__thiscall, RET 8): this = the clouds object, arg2 = the exclusion manager
// handed to FUN_005513b0. No null tests anywhere: not on the camera, its orientation, the
// pipeline, the vertex-buffer manager, the puff table or a puff.
void NebulaClouds::DrawClouds(CSpaceCamera* camera, void* exclusionCtx)
{
    ICamera* const cam = camera;

    // CSpaceCamera::m_Cut (+0xbc): the view jumped this frame.
    if (camera->m_Cut != 0)
        RegenExcluded(exclusionCtx);

    // m_Loaded +0xec, the active count +0x14 and the first shape +0x28.
    if (m_Loaded == 0)
        return;
    if (m_ActiveCount == 0)
        return;
    if (m_PuffShapes[0] == nullptr)
        return;

    // Twelve dwords copied from camera slot 4.
    Transform camXform;
    memcpy(&camXform, cam->GetOrientation(), sizeof(camXform));
    Vector unitZ = {0.0f, 0.0f, 1.0f};

    Vector w;
    CloudsMath()->Rotate(w, camXform, unitZ);

    // Up made square to W.
    AlignUp(w);
    float* const n = &m_Up.x;

    // DAT_005d8d40 = 0.8f, DAT_005d8e80 = 0.7f.
    float const radius = m_CloudRadius;
    float const aheadThreshold =
        static_cast<float>(static_cast<double>(m_CentreAhead) * 0.8f);
    int const vertTotal = m_PuffCount * 6;
    float const innerRadius = static_cast<float>(static_cast<double>(radius) * 0.7f);
    int vertCount = 0;

    // Three {pointer, stride} cursors, EH states 0, 1, 2 (unwound through FUN_00552b20).
    BillboardVertexCursor posCursor(0xc);
    BillboardVertexCursor diffCursor(4);
    BillboardVertexCursor uvCursor(8);
    unsigned char locked = 0;

    // The first shape's alpha probe, cached in its +0x04 while negative (the format query's
    // result is untested).
    TexShape* const shape0 = m_PuffShapes[0];
    if (shape0->m_AlphaCache < 0)
    {
        int fmt = PixelFormatFromD3D(0);
        DALib::g_TextureLib->GetGroupPixelFormat(shape0->m_Texture, nullptr, &fmt);
        shape0->m_AlphaCache = (int)TextureFormatHasAlpha(fmt);
    }
    unsigned char const alphaFlag = (unsigned char)(shape0->m_AlphaCache != 0);

    IRenderPipeline* const pipe = DALib::g_Pipeline;

    // DAT_005e09c8.
    for (unsigned long const* pair = g_RsCloudsDraw; pair[0] != 0; pair += 2)
        pipe->SetRenderState((D3DRENDERSTATETYPE)pair[0], (int)pair[1]);

    int saved89 = 0;
    pipe->GetRenderState(D3DRS_LIGHTING, &saved89);
    pipe->SetRenderState(D3DRS_LIGHTING, 0);
    int saved16 = 0;
    pipe->GetRenderState(D3DRS_CULLMODE, &saved16);
    pipe->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    pipe->SetRenderState(D3DRS_ZENABLE, 1);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);
    pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, 1);

    // FUN_004215b0, FUN_00422690(0, &m).
    {
        Transform ident;
        TransformSetIdentity(ident);
        Win3DBindModelview(nullptr, &ident);
    }

    // Retail quirk: without alpha both stores name SRCBLEND (0x13); DESTBLEND is never set.
    if (alphaFlag != 0)
    {
        pipe->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        pipe->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    }
    else
    {
        pipe->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
        pipe->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_INVSRCCOLOR);
    }

    pipe->SetTextureStageTexture(0, shape0->GetGPUHandle(0));

    // DAT_005e09f0 on stage 0, DAT_005e0a28 on stage 1.
    for (unsigned long const* pair = g_TssClouds0; pair[0] != 0; pair += 2)
        pipe->SetTextureStageState(0, (int)pair[0], (int)pair[1]);
    for (unsigned long const* pair = g_TssClouds1; pair[0] != 0; pair += 2)
        pipe->SetTextureStageState(1, (int)pair[0], (int)pair[1]);

    int saved18 = 0;
    pipe->GetRenderState(D3DRS_ALPHAREF, &saved18);
    pipe->SetRenderState(D3DRS_ALPHAREF, 5);

    Vector v;
    CloudsMath()->InverseRotate(v, camXform, *reinterpret_cast<Vector*>(n));

    // P = V projected onto the view XY plane and normalised. P.z is float(Inv * 0); the FPU
    // keeps that product and multiplies it by 0 again for the cross product below.
    float p[3];
    double pzZero = 0.0;
    {
        double const inv = CloudsInvSqrt(static_cast<float>(
            static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y));
        p[0] = static_cast<float>(v.x * inv);
        p[1] = static_cast<float>(v.y * inv);
        double const pz = inv * 0.0f;
        p[2] = static_cast<float>(pz);
        pzZero = pz * 0.0f;
    }

    // Q = P x (0, 0, 1) with the zero terms kept (FUN_00422b80).
    float q[3];
    q[0] = static_cast<float>(p[1] - pzZero);
    q[1] = static_cast<float>(pzZero - p[0]);
    q[2] = static_cast<float>(static_cast<double>(p[0]) * 0.0f - static_cast<double>(p[1]) * 0.0f);

    // Q normalised, in retail's summation order.
    {
        float const lenSq = static_cast<float>(
            (static_cast<double>(q[1]) * q[1] + static_cast<double>(q[2]) * q[2]) +
            static_cast<double>(q[0]) * q[0]);
        double const inv = CloudsInvSqrt(lenSq);
        q[0] = static_cast<float>(q[0] * inv);
        q[1] = static_cast<float>(q[1] * inv);
        q[2] = static_cast<float>(q[2] * inv);
    }

    // DAT_005c75dc = 1.0f.
    float const radiusSq = static_cast<float>(static_cast<double>(radius) * radius);
    float const innerSq = static_cast<float>(static_cast<double>(innerRadius) * innerRadius);
    float const invRing =
        static_cast<float>(1.0f / (static_cast<double>(radiusSq) - innerSq));
    float const nearLo = m_NearFadeStart;
    float const nearHi = m_NearFadeEnd;
    float const invNear = static_cast<float>(1.0f / (static_cast<double>(nearHi) - nearLo));

    VertexMemoryLock desc = {};
    NebulaCloudPuff** const table = m_PuffTable;
    // The count +0xc is re-read at every iteration's test; the table pointer is read once.
    for (int i = 0; i < m_PuffCount; ++i)
    {
        // The puff must be active (+0x50) and not hidden (+0x51).
        float alpha = static_cast<float>(static_cast<double>(m_PuffMaxAlpha) * m_Fade);
        NebulaCloudPuff* const puff = table[i];
        if (puff->m_Active == 0 || puff->m_Hidden != 0)
            continue;

        Vector vp;
        CloudsMath()->InverseTransform(vp, camXform, puff->m_Position);
        double const depth = -static_cast<double>(vp.z);
        puff->m_ViewDepth = static_cast<float>(depth);

        // The ordered/unordered outcome of every compare below is retail's.
        if (depth < nearLo)
            continue;
        if (depth > aheadThreshold)
        {
            // The squared length is kept on the FPU and also stored as a float.
            Vector t;
            t = {0.0f, 0.0f, -m_CentreAhead};
            Vector d;
            Win3DVec3Sub(&d, &t, &vp);
            double const dist2 = (static_cast<double>(d.z) * d.z + static_cast<double>(d.y) * d.y) +
                                 static_cast<double>(d.x) * d.x;
            float const dist2f = static_cast<float>(dist2);
            if (dist2 > radiusSq)
                continue;
            if (dist2f > innerSq)
                alpha = static_cast<float>(((static_cast<double>(radiusSq) - dist2f) * alpha) * invRing);
        }
        // DAT_005e0e08 (double 0.02).
        if (alpha < 0.02)
            continue;

        // FUN_00411d60 twice.
        float wisp1[3];
        ScaleVec3(wisp1, &m_LightningColor.r, puff->m_LightningFlash);
        float wisp2[3];
        ScaleVec3(wisp2, wisp1, m_LightningIntensity);

        // The stored float depth is tested again here.
        float const size = puff->m_Size;
        float alpha2 = alpha;
        float const puffDepth = puff->m_ViewDepth;
        if (puffDepth <= nearLo)
            continue;
        if (puffDepth < nearHi)
            alpha2 = static_cast<float>(((static_cast<double>(puffDepth) - nearLo) * alpha) * invNear);
        if (alpha2 < 0.02)
            continue;

        unsigned const diffuse = PuffDiffuse(puff, wisp2, alpha2, alphaFlag);

        // The first puff that gets here locks the vertex buffer. The flag is set before the
        // call, so a failed lock is never retried and the cursors keep their null pointers (and
        // the writes below go through them).
        if (locked == 0)
        {
            locked = 1;
            LockPuffVertices(vertTotal, desc, posCursor, diffCursor, uvCursor);
        }

        TexShape const* const shape = m_PuffShapes[puff->m_ShapeIndex];
        if (shape == nullptr)
            continue;

        // FUN_00411d60, FUN_00423b60 / FUN_00423b30.
        Vector sp;
        ScaleVec3(&sp.x, p, size);
        Vector sq;
        ScaleVec3(&sq.x, q, size);
        Vector tmp;
        Vector c0;
        Win3DVec3Sub(&tmp, &vp, &sq);
        Win3DVec3Sub(&c0, &tmp, &sp);
        Vector cc1;
        Win3DVec3Add(&tmp, &vp, &sq);
        Win3DVec3Sub(&cc1, &tmp, &sp);
        Vector cc2;
        Win3DVec3Add(&tmp, &vp, &sq);
        Win3DVec3Add(&cc2, &tmp, &sp);
        Vector cc3;
        Win3DVec3Sub(&tmp, &vp, &sq);
        Win3DVec3Add(&cc3, &tmp, &sp);

        // Two triangles, one diffuse word.
        Vector const* const pos[6] = {&c0, &cc1, &cc2, &cc2, &cc3, &c0};
        float const us[6] = {shape->m_U0, shape->m_U1, shape->m_U1, shape->m_U1, shape->m_U0, shape->m_U0};
        float const vs[6] = {shape->m_V0, shape->m_V0, shape->m_V1, shape->m_V1, shape->m_V1, shape->m_V0};
        for (int vert = 0; vert < 6; ++vert)
        {
            float* const outPos = reinterpret_cast<float*>(posCursor.m_Ptr);
            outPos[0] = pos[vert]->x;
            outPos[1] = pos[vert]->y;
            outPos[2] = pos[vert]->z;
            *reinterpret_cast<unsigned*>(diffCursor.m_Ptr) = diffuse;
            float* const outUV = reinterpret_cast<float*>(uvCursor.m_Ptr);
            outUV[0] = us[vert];
            outUV[1] = vs[vert];
            posCursor.m_Ptr += posCursor.m_Stride;
            diffCursor.m_Ptr += diffCursor.m_Stride;
            uvCursor.m_Ptr += uvCursor.m_Stride;
        }

        ++g_CloudsPuffsDrawn;
        vertCount += 6;
    }

    // After a lock (even a failed one) the buffer is unlocked and drawn.
    if (locked != 0)
    {
        DALib::g_VertexBuffer->UnlockVertexMemory(&desc);
        pipe->DrawPrimitiveVB(4, desc.listing.vertexBuffer, (unsigned int)desc.listing.baseVertex,
                              (unsigned int)vertCount, nullptr);
    }

    pipe->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    pipe->SetRenderState(D3DRS_ALPHAREF, saved18);
    pipe->SetRenderState(D3DRS_LIGHTING, saved89);
    pipe->SetRenderState(D3DRS_CULLMODE, saved16);
    for (unsigned long const* pair = g_RsCloudsRestore; pair[0] != 0; pair += 2)
        pipe->SetRenderState((D3DRENDERSTATETYPE)pair[0], (int)pair[1]);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
    pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
}

void NebulaClouds::AlignUp(Vector const& w)
{
    // C1 = N x W (N = Up, +0x6c) through FUN_00422b80, each component stored as a float.
    float* const n = &m_Up.x;
    float c1[3];
    c1[0] = static_cast<float>(static_cast<double>(w.z) * n[1] - static_cast<double>(w.y) * n[2]);
    c1[1] = static_cast<float>(static_cast<double>(w.x) * n[2] - static_cast<double>(w.z) * n[0]);
    c1[2] = static_cast<float>(static_cast<double>(w.y) * n[0] - static_cast<double>(w.x) * n[1]);

    // C2 = W x C1, copied to N.
    float c2[3];
    c2[0] = static_cast<float>(static_cast<double>(w.y) * c1[2] - static_cast<double>(w.z) * c1[1]);
    c2[1] = static_cast<float>(static_cast<double>(w.z) * c1[0] - static_cast<double>(w.x) * c1[2]);
    c2[2] = static_cast<float>(static_cast<double>(w.x) * c1[1] - static_cast<double>(w.y) * c1[0]);
    n[0] = c2[0];
    n[1] = c2[1];
    n[2] = c2[2];

    // N normalised through FUN_00507e70.
    {
        float const lenSq = static_cast<float>(
            (static_cast<double>(n[0]) * n[0] + static_cast<double>(n[1]) * n[1]) +
            static_cast<double>(n[2]) * n[2]);
        double const inv = CloudsInvSqrt(lenSq);
        n[0] = static_cast<float>(inv * n[0]);
        n[1] = static_cast<float>(inv * n[1]);
        n[2] = static_cast<float>(inv * n[2]);
    }
}

unsigned NebulaClouds::PuffDiffuse(NebulaCloudPuff const* puff, float const* wisp2, float alpha2,
                                    unsigned char alphaFlag)
{
    // The puff's diffuse word: its colour, the lightning wisp added, and Alpha2.
    float col[3];
    col[0] = puff->m_Color.r;
    col[1] = puff->m_Color.g;
    col[2] = puff->m_Color.b;

    // The wisp is added (FUN_004d7270) and each channel not ordered-less than 1 is set to 1.0f.
    if (m_DisableLightningFlash == 0 && m_LightningIntensity > 0.0f &&
        puff->m_LightningTimer >= 0.0f)
    {
        Vec3AddInPlace(col, wisp2);
        if (!(col[0] < 1.0f))
            col[0] = 1.0f;
        if (!(col[1] < 1.0f))
            col[1] = 1.0f;
        if (!(col[2] < 1.0f))
            col[2] = 1.0f;
    }

    // The diffuse word through _ftol (DAT_005c75d8 = 255.0f). Without alpha A = 0xff and each
    // channel is colour * alpha2. Only the low byte of each _ftol survives.
    unsigned diffuse = 0;
    if (alphaFlag != 0)
    {
        unsigned const r = CloudsFtol(static_cast<double>(col[0]) * 255.0f);
        unsigned const a = CloudsFtol(static_cast<double>(alpha2) * 255.0f);
        unsigned word = ((r & 0xff) | (a << 8)) << 8;
        unsigned const g = CloudsFtol(static_cast<double>(col[1]) * 255.0f);
        word = (word | (g & 0xff)) << 8;
        unsigned const bl = CloudsFtol(static_cast<double>(col[2]) * 255.0f);
        diffuse = word | (bl & 0xff);
    }
    else
    {
        unsigned const r = CloudsFtol((static_cast<double>(col[0]) * alpha2) * 255.0f);
        unsigned word = (r | 0xffffff00) << 8;
        unsigned const g = CloudsFtol((static_cast<double>(col[1]) * alpha2) * 255.0f);
        word = (word | (g & 0xff)) << 8;
        unsigned const bl = CloudsFtol((static_cast<double>(col[2]) * alpha2) * 255.0f);
        diffuse = word | (bl & 0xff);
    }
    return diffuse;
}

// FUN_00552420 (thiscall on the format id) — ids 10..14 (the DXT formats) have alpha.
unsigned char TextureFormatHasAlpha(int formatID)
{
    if (formatID >= 10 && formatID <= 14)
        return 1;
    return (unsigned char)(PixelFormatGetDesc(formatID)->hasAlpha & 0xff);
}

// FUN_00552440 — XYZ/XYZRHW size from FVF low byte.
int FvfPositionBytes(unsigned char fvfLow)
{
    if ((fvfLow & D3DFVF_XYZB4) == D3DFVF_XYZB4)
        return 0x1c;
    if ((fvfLow & D3DFVF_XYZRHW) == D3DFVF_XYZRHW)
        return 0x10;
    if ((fvfLow & D3DFVF_XYZ) == D3DFVF_XYZ)
        return 0xc;
    return 0;
}

// FUN_00552480 — diffuse (+normal) size from FVF low byte.
int FvfDiffuseNormalBytes(unsigned char fvfLow)
{
    int bytes = 0;
    if ((fvfLow & D3DFVF_DIFFUSE) != 0)
        bytes = 4;
    if ((char)fvfLow < 0)
        bytes += 4;
    return bytes;
}

// FUN_00552570 — [Lightning] INI into the member at Nebula+0x100; no test of `this`.
void NebulaLightning::LoadINI(INIReader& reader)
{
    if (m_Active != 0)
        m_Active = 0;
    m_Zone = nullptr;
    while (reader.ReadValue())
    {
        if (reader.IsValue("gap"))
            m_Gap = reader.GetValueFloat(0);
        else if (reader.IsValue("color"))
        {
            m_Color.r = reader.GetValueFloat(0) * (1.0f / 255.0f);
            m_Color.g = reader.GetValueFloat(1) * (1.0f / 255.0f);
            m_Color.b = reader.GetValueFloat(2) * (1.0f / 255.0f);
        }
        else if (reader.IsValue("size"))
            m_Size = reader.GetValueFloat(0);
        else if (reader.IsValue("duration"))
            m_Duration = reader.GetValueFloat(0);
    }
    Unknown_0x18 = 0.0f;
    m_Texture = nullptr;
    Unknown_0x3c[0] = 0.0f;
    Unknown_0x3c[1] = 0.0f;
    Unknown_0x3c[2] = 0.0f;
    // The first flash is a negative countdown (DAT_005e0df8 = double(-0.8f),
    // DAT_005db0b8 = double(0.7f)). This is the only write of +0x00 in Freelancer.exe, so
    // the draw's "+0x00 >= 0" test keeps a lightning with a positive gap dark for good.
    int const r = rand();
    m_Active = 1;
    m_Timer = (float)(
        ((double)(-0.8f) -
         (double)r * 3.0517578125e-05f * (double)0.7f) *
        m_Gap);
}

// FUN_005526d0 — clear the lightning's active flag (+0x14c).
void NebulaLightning::Disable()
{
    if (m_Active != 0)
        m_Active = 0;
}

// Helpers local to this file.
namespace
{

    // FUN_005526f0 (stdcall) — one lightning bolt segment as a camera-facing quad. The
    // inlined vector helpers (FUN_00423b60, FUN_00423b30, FUN_00411d60) each store float.
    void LightningDrawSegment(NebulaLightningSegment const* seg, float const* eye)
    {
        Vector const* const a = &seg->a;
        Vector const* const b = &seg->b;

        Vector eyeMinusA;
        eyeMinusA.x = eye[0] - a->x;
        eyeMinusA.y = eye[1] - a->y;
        eyeMinusA.z = eye[2] - a->z;

        Vector ba;
        ba.x = b->x - a->x;
        ba.y = b->y - a->y;
        ba.z = b->z - a->z;

        // Both products and the difference stay on the FPU, one float store (a float*float
        // product is exact in double).
        Vector cross;
        cross.x = (float)((double)eyeMinusA.z * ba.y -
                                      (double)ba.z * eyeMinusA.y);
        cross.y = (float)((double)ba.z * eyeMinusA.x -
                                      (double)eyeMinusA.z * ba.x);
        cross.z = (float)((double)eyeMinusA.y * ba.x -
                                      (double)ba.y * eyeMinusA.x);

        // The sum is stored to float first.
        Vector mid;
        mid.x = (a->x + b->x) * 0.5f;
        mid.y = (a->y + b->y) * 0.5f;
        mid.z = (a->z + b->z) * 0.5f;

        Vector halfChord;
        halfChord.x = mid.x - a->x;
        halfChord.y = mid.y - a->y;
        halfChord.z = mid.z - a->z;

        // Both lengths and the quotient stay on the FPU; no zero test in retail.
        double const lenHalf = sqrt((double)halfChord.x * halfChord.x +
                                    (double)halfChord.y * halfChord.y +
                                    (double)halfChord.z * halfChord.z);
        double const lenCross = sqrt((double)cross.x * cross.x +
                                     (double)cross.y * cross.y +
                                     (double)cross.z * cross.z);
        double const scale = lenHalf / lenCross;
        cross.x = (float)(cross.x * scale);
        cross.y = (float)(cross.y * scale);
        cross.z = (float)(cross.z * scale);

        float const k = 1.15f; // DAT_005db09c
        Vector edge;
        edge.x = a->x - mid.x;
        edge.y = a->y - mid.y;
        edge.z = a->z - mid.z;
        edge.x *= k;
        edge.y *= k;
        edge.z *= k;
        cross.x *= k;
        cross.y *= k;
        cross.z *= k;

        // The UV block (+0x18) is read without a null test.
        float const* const uvBase = seg->uvs;

        Win3DTexCoord2f(uvBase[2], uvBase[3]); // +8, +0xc
        Win3DVertex3f(mid.x + edge.x, mid.y + edge.y, mid.z + edge.z);
        Win3DTexCoord2f(uvBase[4], uvBase[3]); // +0x10, +0xc
        Win3DVertex3f(mid.x + cross.x, mid.y + cross.y, mid.z + cross.z);
        Win3DTexCoord2f(uvBase[4], uvBase[5]); // +0x10, +0x14
        Win3DVertex3f(mid.x - edge.x, mid.y - edge.y, mid.z - edge.z);
        Win3DTexCoord2f(uvBase[2], uvBase[5]); // +8, +0x14
        Win3DVertex3f(mid.x - cross.x, mid.y - cross.y, mid.z - cross.z);
    }

} // namespace

// FUN_005529b0 — the lightning flash draw.
void NebulaLightning::Draw(ICamera* camera)
{
    // Nothing unless active (+0x14c) and the countdown +0x00 is not below zero (only an
    // ordered "less" returns). Retail FUN_005529b0 tests only these two. Nothing in
    // Freelancer.exe loads the texture (+0x38, zeroed by the load), builds the segments
    // or advances the countdown, so with gap <= 0, NaN or no gap key retail goes on and
    // faults reading the null texture in FUN_00425640 (0x00425640). The port also
    // returns while the texture is null, before any render state is touched.
    if (m_Active == 0 || m_Timer < 0.0f || m_Texture == nullptr)
        return;

    Win3DDisable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_ONE);
    Win3DSetDepthWrite(0);

    // The red product stays on the FPU between the two multiplies; green and blue are
    // rounded to float after the first.
    double const jitter = (double)rand() * 3.0517578125e-05f;
    float const flashIntensity = m_Intensity;
    float const red =
        (float)((double)m_Color.r * jitter * flashIntensity);
    float const green = (float)(
        (double)(float)(m_Color.g * jitter) * flashIntensity);
    float const blue = (float)(
        (double)(float)(m_Color.b * jitter) * flashIntensity);

    Win3DApplyCamera(camera);

    Win3DBindTexture(m_Texture->GetGPUHandle(0));

    Win3DColor3f(red, green, blue);
    Win3DBegin(WIN3D_QUADS);

    // Each of the eight segments draws while its age is below 3; the eye is re-read per
    // segment.
    for (int i = 0; i < 8; ++i)
    {
        if (m_SegmentAge[i] < 3)
            LightningDrawSegment(&m_Segments[i], (const float*)camera->GetPosition());
    }

    Win3DEnd();
    Win3DSetDepthWrite(1);
    Win3DDisable(WIN3D_BLEND);
    Win3DEnable(WIN3D_CULL_FACE);
}
