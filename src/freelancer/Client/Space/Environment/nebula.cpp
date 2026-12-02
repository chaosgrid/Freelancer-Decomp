// The client nebula: ini loading of nebula and exclusion zones, cloud puffs and lightning,
// zone shells, fog and ambient light, and the nebula draw.
//
// The class is declared in nebula.h.
//
// Retail: freelancer.exe, Client\Space\Nebula.cpp.

#include "Space/Environment/nebula.h"
#include "bit_cast.h"
#include "color_rgb.h"

#include "Space/Effects/cli_launcher.h" // CliEffectCompanionArmStop / CliEffectCompanionClear (+0xe4)
#include "Common/Graphics/client_mesh_load.h"
#include "common_csys.h"
#include "common_id.h"
#include "common_ini.h"
#include "common_misc.h"
#include "common_net.h"
#include "common_universe.h"
#include "Space/Effects/effect_base.h"    // CEffectBase (the effect at Nebula +0xec)
#include "Common/Graphics/engine_light.h"
#include "Common/Graphics/pixel_format.h"   // PixelFormatFromD3D / PixelFormatGetDesc (FUN_005b7010 / 005b7030)
#include "Space/Cameras/space_camera.h"
#include "Space/Environment/star_sys.h"
#include "Space/Environment/texture_panels.h"
#include "Common/Graphics/texture_shapes.h"
#include "Interface/win3d_immediate.h"
#include "Interface/win3d_render.h"

#include "DALib.h"
#include "engine/engbase.h"
#include "render/IRenderPipeline.h"
#include "render/rendcomp.h"
#include "render/shading.h"
#include "render/slots.h"      // Render::DeviceAbility
#include "x86math.h"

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

CI3DMathEngine* g_CloudsMath = nullptr; // DAT_00679860 (nebula.h)

// The zone_shell mesh an [Exclusion Zones] section loads (operator new(0x38)).
// +0x00 the ObjectHandle (FUN_00420d40); the seven floats +0x10..+0x28 start at 1.0f;
// +0x10 is handed to the engine as the instance's user data, and the exclusion-shell draw
// copies the tint into +0x10..+0x18 and the faded alpha into +0x20. +0x24 shell_scalar
// (raised to 1), +0x28 max_alpha (capped at 1), +0x2c..+0x34 exclusion_tint (each capped at
// 1) -- the tint is never initialised when the key is absent, as in retail.
struct NebulaZoneShell
{
    CMeshHolder handle;   // +0x00
    float userData[5];    // +0x10 colour r, g, b; +0x1c; +0x20 alpha
    float shellScalar;    // +0x24
    float maxAlpha;       // +0x28
    ColorRGB tint;        // +0x2c
};
static_assert(sizeof(NebulaZoneShell) == 0x38, "zone_shell mesh is 0x38");
static_assert(offsetof(NebulaZoneShell, shellScalar) == 0x24, "zone_shell +0x24");
static_assert(offsetof(NebulaZoneShell, tint) == 0x2c, "zone_shell +0x2c");

namespace
{
    // .data defaults.
    float g_NebulaDetail = 1.0f;         // DAT_006132dc
    float g_NebulaDetailEase = 0.707f;   // DAT_006132e0
    float g_NebulaDetailMix = 0.35f;     // DAT_006132e4
    float g_NebulaDetailFog = 0.5f;      // DAT_006132e8

    // The "color" keys of FUN_00504e60 and FUN_00550240: three values, each * 1/255 (float
    // 0x005c7f68) and stored as float, into Out[0..2].
    void ReadColor255(INIReader& reader, float* out)
    {
        float const r = reader.GetValueFloat(0);
        float const g = reader.GetValueFloat(1);
        float const bl = reader.GetValueFloat(2);
        out[0] = r * (1.0f / 255.0f);
        out[1] = g * (1.0f / 255.0f);
        out[2] = bl * (1.0f / 255.0f);
    }

    CI3DMathEngine* AcquireNebulaMath()
    {
        // DAT_00675000 — lazy 3DMathEngine (FUN_005b73e0).
        static CI3DMathEngine* gNebulaMath = nullptr;
        if (gNebulaMath == nullptr)
            gNebulaMath = Acquire3DMathEngine();
        return gNebulaMath;
    }

    // The two-step find every reader inlines: lower_bound, then end unless !(Key < node key).
    NebulaZoneShellMap::iterator NebulaFindZoneShell(NebulaZoneShellMap& map, unsigned key)
    {
        NebulaZoneShellMap::iterator it = map.lower_bound(key);
        if (it == map.end() || key < it->first)
            return map.end();
        return it;
    }

    // FUN_00506eb0 -- the zone_shell's destructor: FUN_00420f70 (instance and both material
    // slots released), then ~ObjectHandle FUN_00420d10 (vptr reset only). The caller frees the
    // memory.
    void NebulaZoneShellDestroy(NebulaZoneShell* shell)
    {
        shell->handle.Release();
    }

    // DAT_0067505c/60/64 is the TexturePanels instance list, not a nebula list; it and its
    // walks (FUN_00509f30 / FUN_00509f60) live in texture_panels.cpp.

    int ClampByte255(int v)
    {
        if (v < 0)
            return 0;
        if (v > 255)
            return 255;
        return v;
    }

} // namespace

// FUN_00422440 (cdecl). Each colour channel * 255.0f (DAT_005c75d8), truncated and clamped
// to [0,0xff]; the float*float product is exact in double, as in the x87 register. No null
// tests: retail dereferences Rgb3 and DALib::g_Pipeline directly.
void FogApplyColorAndRange(float const* rgb3, float fogStart, float fogEnd)
{
    int r = (int)((double)rgb3[0] * 255.0);
    if (r < 0)
        r = 0;
    else if (r > 0xff)
        r = 0xff;
    int g = (int)((double)rgb3[1] * 255.0);
    if (g < 0)
        g = 0;
    else if (g > 0xff)
        g = 0xff;
    int b = (int)((double)rgb3[2] * 255.0);
    if (b < 0)
        b = 0;
    else if (b > 0xff)
        b = 0xff;

    // Pipeline vt+0x20 queries device ability 0xd (W-fog), preset to 0. (GetPipelineState,
    // vt+0x18, reads an unrelated setting.)
    unsigned long wFogAbility = 0;
    DALib::g_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_FOG_W, &wFogAbility);
    if (wFogAbility == 0)
    {
        DALib::g_Pipeline->SetRenderState(D3DRS_FOGTABLEMODE, D3DFOG_NONE);
        DALib::g_Pipeline->SetRenderState(D3DRS_FOGVERTEXMODE, D3DFOG_LINEAR);
    }
    else
    {
        DALib::g_Pipeline->SetRenderState(D3DRS_FOGTABLEMODE, D3DFOG_LINEAR);
        DALib::g_Pipeline->SetRenderState(D3DRS_FOGVERTEXMODE, D3DFOG_NONE);
        DALib::g_Pipeline->SetRenderState(D3DRS_RANGEFOGENABLE, 0);
    }

    unsigned packed = (unsigned)r | 0xffffff00;
    packed = (packed << 8) | (unsigned)g;
    packed = (packed << 8) | (unsigned)b;
    DALib::g_Pipeline->SetRenderState(D3DRS_FOGCOLOR, (int)packed);

    DALib::g_Pipeline->SetRenderState(D3DRS_FOGSTART, BitCast<int>(fogStart));
    DALib::g_Pipeline->SetRenderState(D3DRS_FOGEND, BitCast<int>(fogEnd));
    DALib::g_Pipeline->SetRenderState(D3DRS_FOGENABLE, 1);
}

namespace
{

    // DALib::g_MaterialBatcher slot +0x20. Retail calls through the import with no null test.
    void SetMaterialBatchBinOrder(unsigned long index, long key)
    {
        DALib::g_MaterialBatcher->SetBinOrder(index, key);
    }

} // namespace

// FUN_005097c0 — ambient GameLight at +0x270: SetPosition, flicker accum, colour/enable.
// Called from CNebulaEffect::Update. No test of `this` or of the position pointer.
void CNebulaEffect::AmbientTick(Vector const* camPos3)
{
    // The light at +0x270 is the one pointer retail tests.
    CGameLight* const gLight = m_DynamicLight;
    if (gLight == nullptr)
        return;
    CEngineLight* const light = gLight;
    // Return when the period is <= 0; a NaN period goes on.
    float const period = m_DynLightningDuration;
    if (period <= 0.0f)
        return;

    light->SetPosition(camPos3);

    // The sum is stored as float but the unrounded value is compared below.
    float const dt = m_FrameDelta;
    float const accPrev = m_DynLightningTimer;
    double const acc = (double)dt + accPrev;
    m_DynLightningTimer = (float)acc;

    // An old value not above 0 returns unless the new sum is above 0.
    if (!(accPrev > 0.0f))
    {
        if (!(acc > 0.0))
            return;
    }
    // Only a sum strictly above the period re-arms; anything else takes the colour path.
    else if (acc > period)
    {
        int const rArm = rand();
        m_DynLightningTimer = (float)(
            ((double)rArm * 3.0517578125e-05f * (double)0.7f - 1.5) *
            m_DynLightningGap);

        double const first = (double)rand() * 3.0517578125e-05f;
        double const second = (double)rand() * 3.0517578125e-05f;
        double const third = (double)rand() * 3.0517578125e-05f;
        double const z = (third + third) - 1.0;
        double const y = (second + second) - 1.0;
        double const x = (first + first) - 1.0;
        // No zero-length test.
        float const inv = (float)(1.0f / sqrt(x * x + y * y + z * z));
        // The THIRD rand lands in [0], the first in [2].
        Vector dir;
        dir.x = (float)(z * inv);
        dir.y = (float)(y * inv);
        dir.z = (float)((float)x * (double)inv);
        light->SetDirection(&dir);
        // Lit (+0xb4 bit 3) -> GameLight vt+8 (disable).
        if ((light->m_Flags & LIGHT_FLAG_ENABLED) != 0)
            GameLightVirtualDisable(gLight);
        return;
    }

    float intensity = m_DynAmbientIntensity;
    if (m_BackLightningFlash != 0)
        intensity = intensity + m_DynIntensityIncrease;

    // Flick stays unrounded (x87).
    float const u0 = (float)((double)rand() * 3.0517578125e-05f);
    int const rFlick = rand();
    double const flick =
        (double)rFlick * u0 * intensity * 3.0517578125e-05f;
    // Red and green are stored as float, blue stays on the FPU.
    float cr = (float)(flick * m_DynLightningColor.r);
    float cg = (float)(flick * m_DynLightningColor.g);
    double cb = flick * m_DynLightningColor.b;
    // Keep only a value below 1.0; anything else (>=, NaN) becomes 1.0.
    if (!(cr < 1.0f))
        cr = 1.0f;
    if (!(cg < 1.0f))
        cg = 1.0f;
    if (!(cb < 1.0))
        cb = 1.0;

    // Red and green * 255.0f are rounded to float before truncation; blue is truncated
    // from the FPU.
    float const red255 = cr * 255.0f;
    float const green255 = cg * 255.0f;
    int const blue = ClampByte255((int)(cb * 255.0f));
    int const green = ClampByte255((int)green255);
    int const red = ClampByte255((int)red255);

    unsigned char rgba[4];
    rgba[0] = (unsigned char)red;
    rgba[1] = (unsigned char)green;
    rgba[2] = (unsigned char)blue;
    rgba[3] = 0xff;
    light->SetColorBytes(rgba);
    // Not lit -> GameLight vt+4 (enable).
    if ((light->m_Flags & LIGHT_FLAG_ENABLED) == 0)
        static_cast<CGameLight*>(light)->CGameLight::Enable();
}

namespace
{

    float const CLOUDS_RAND_SCALE = 3.0517578125e-05f; // DAT_005caeec = 1/32768

    // FUN_00550180: only these fields; the rest of the 0x12c block keeps what operator new
    // left there until the [Clouds] parse.
    void LocalNebulaCloudsConstruct(NebulaClouds* clouds)
    {
        clouds->m_DetailCountScale = 1.0f;
        clouds->m_DetailRadiusScale = 1.0f;
        clouds->m_Centre[0] = 0.0f;
        clouds->m_Centre[1] = 0.0f;
        clouds->m_Centre[2] = 0.0f;
        clouds->m_PuffTable = nullptr;
        clouds->m_PuffCountINI = 0;
        clouds->m_PuffCount = 0;
        clouds->m_Owner = nullptr;
        clouds->m_Loaded = 0;
        clouds->m_DisableBatcher = 0;
    }

    // The detail pair both FUN_00552530 and FUN_005524a0 compute, on the FPU: a = 1.0f - d;
    // +0x08 = float(0.5f * a + d); +0xac = float((1.0f - e) * 0.707f + e), e = 1.0f - a * a
    // (0.707f is DAT_005e0e10).
    void CloudsDetailFactors(NebulaClouds* clouds, float detail)
    {
        double const a = 1.0f - (double)detail;
        clouds->m_DetailCountScale = (float)(0.5f * a + detail);
        double const ease = 1.0f - a * a;
        clouds->m_DetailRadiusScale = (float)((1.0f - ease) * 0.707f + ease);
    }

    // FUN_00552530. No test of `this`.
    void LocalNebulaCloudsSetDetail(NebulaClouds* clouds, float detail)
    {
        CloudsDetailFactors(clouds, detail);
    }

    // FUN_00550cf0: free every non-null puff of the table (+0x00, count +0x0c re-read each
    // step) and null its slot, then free the table. No test of the table pointer; +0x04 /
    // +0xec are left alone.
    void LocalNebulaCloudsFreePuffTable(NebulaClouds* clouds)
    {
        for (int i = 0; i < clouds->m_PuffCount; ++i)
        {
            if (clouds->m_PuffTable[i] != nullptr)
                operator delete(clouds->m_PuffTable[i]);
            clouds->m_PuffTable[i] = nullptr;
        }
        operator delete(clouds->m_PuffTable);
        clouds->m_PuffTable = nullptr;
    }

    // FUN_005501e0
    void LocalNebulaCloudsReleaseBits(NebulaClouds* clouds)
    {
        if (clouds->m_Loaded == 0)
            return;
        LocalNebulaCloudsFreePuffTable(clouds);
        clouds->m_PuffCountINI = 0;
        clouds->m_Loaded = 0;
    }

    // FUN_00550040 (thiscall on the puff).
    void LocalNebulaCloudsFillPuff(NebulaCloudPuff* puff, Vector const& sample, float scale,
                                   Vector const& minCorner, Vector const& maxCorner,
                                   float const* weights, int weightCount)
    {
        puff->position = sample;

        // Constants: double 0x005e0bd8, double(0.8f) 0x005e0bd0.
        int const rSize = rand();
        puff->size = (float)(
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
        puff->color.r = (float)(dx * t + minCorner.x);
        puff->color.g = py + minCorner.y;
        puff->color.b = pz + minCorner.z;

        int const rIndex = rand();
        puff->shapeIndex = (rIndex * weightCount) / 32768;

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
                puff->shapeIndex = i;
                break;
            }
        }

        puff->viewDepth = 0.0f;
        puff->lightningTimer = -1.0f;
    }

    // FUN_00550b60: rebuild the puff table while +0xec is set.
    void LocalNebulaCloudsRebuildBits(NebulaClouds* clouds)
    {
        if (clouds->m_Loaded == 0)
            return;

        // The table is the one pointer tested here.
        if (clouds->m_PuffTable != nullptr)
            LocalNebulaCloudsFreePuffTable(clouds);

        // The new table is not tested for null.
        int const count = (int)(
            (double)clouds->m_PuffCountINI * clouds->m_DetailCountScale +
            0.5f);
        clouds->m_PuffCount = count;
        NebulaCloudPuff** const table =
            static_cast<NebulaCloudPuff**>(operator new((unsigned)count << 2));
        clouds->m_PuffTable = table;

        for (int i = 0; i < clouds->m_PuffCount; ++i)
        {
            NebulaCloudPuff* puff = static_cast<NebulaCloudPuff*>(operator new(sizeof(NebulaCloudPuff)));
            if (puff != nullptr)
            {
                puff->active = 0;
                puff->hidden = 0;
            }
            table[i] = puff;

            // Box +0x78 / +0x84, weights +0x48, count +0x68.
            Vector const sample = RandomInsideSphere(clouds->m_CloudRadius);
            float const scale = clouds->m_PuffRadius * clouds->m_DetailRadiusScale;
            LocalNebulaCloudsFillPuff(puff, sample, scale,
                                      clouds->m_PuffColorA,
                                      clouds->m_PuffColorB,
                                      clouds->m_PuffWeights, clouds->m_PuffShapeCount);

            Vector const drift = RandomInsideSphere(clouds->m_PuffDrift);
            puff->velocity[0] = drift.x;
            puff->velocity[1] = drift.y;
            puff->velocity[2] = drift.z;

            // A lightning duration <= 0 or unordered gives timer -1.0f. Constants 0x005e0df8 /
            // 0x005db0b8.
            if (!(clouds->m_LightningDuration > 0.0f))
            {
                puff->lightningTimer = -1.0f;
            }
            else
            {
                int const rPhase = rand();
                puff->lightningTimer = (float)(
                    (-0.800000011920929 -
                     (double)rPhase * CLOUDS_RAND_SCALE * 0.699999988079071) *
                    clouds->m_LightningGap);
            }
            puff->active = 1;
        }
    }

    // FUN_005524a0: frees the table without the +0xec test, then the FUN_00552530 factors and
    // FUN_00550b60 (which tests +0xec itself). No test of `this`.
    void LocalNebulaCloudsApplyDetail(NebulaClouds* clouds, float detail)
    {
        LocalNebulaCloudsFreePuffTable(clouds);
        CloudsDetailFactors(clouds, detail);
        LocalNebulaCloudsRebuildBits(clouds);
    }

    // DAT_006140b0 (.data, initialised 1, read only by FUN_00550d40): puff sort direction.
    // Non-zero sorts the table by descending +0x54, zero by ascending.
    int g_CloudsSortDescending = 1;

    // g_CloudsMath (DAT_00679860), see nebula.h.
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

    // FUN_00550d40. Callers: the nebula update (visibility = nebula +0x294, manager = nebula
    // +0x34) and the TexturePanels update (visibility = panels +0x70, manager = null).
    // Each puff drifts by its velocity; its lightning timer runs while lightning_duration is
    // positive (NebulaCloudPuff).
    void LocalNebulaCloudsUpdate(NebulaClouds* clouds, ICamera* camera, float dt, float visibility,
                                 Exclusion::CNebulaExclusionZoneMgr* exclusionMgr)
    {
        if (clouds->m_Loaded == 0)
            return;

        int const puffCount = clouds->m_PuffCount;
        int budget = (int)((double)visibility /
                                      (double)clouds->m_BudgetVisibility *
                                      (double)puffCount);
        clouds->m_PuffBudget = budget;
        if (budget < 0)
            clouds->m_PuffBudget = 0;
        else if (budget > puffCount)
            clouds->m_PuffBudget = puffCount;

        // Fade: an ordered visibility <= 0 gives 0.0; everything else below the full value
        // (including unordered) divides.
        float const fullVisibility = clouds->m_FullVisibility;
        if (visibility > fullVisibility)
            clouds->m_Fade = 1.0f;
        else if (visibility <= 0.0f)
            clouds->m_Fade = 0.0f;
        else
            clouds->m_Fade = visibility / fullVisibility;

        ICamera* const cam = camera;
        float const radius = clouds->m_CloudRadius;
        float const ahead = clouds->m_NearFadeReach + radius;
        clouds->m_CentreAhead = ahead;
        float cullDistSq = (float)((double)radius * radius *
                                              (double)CLOUDS_CULL_SLACK);
        Vector aheadLocal;
        aheadLocal = {0.0f, 0.0f, -ahead};

        // Cloud centre +0xf4 = the camera transform applied to that vector.
        Transform const* const camXf = reinterpret_cast<Transform const*>(cam->GetOrientation());
        Vector centre;
        AcquireCloudsMath()->TransformXform(centre, *camXf, aheadLocal);
        clouds->m_Centre[0] = centre.x;
        clouds->m_Centre[1] = centre.y;
        clouds->m_Centre[2] = centre.z;

        NebulaCloudPuff** const table = clouds->m_PuffTable;

        // Pass 1: cull.
        int active = 0;
        for (int i = 0; i < clouds->m_PuffCount; ++i)
        {
            NebulaCloudPuff* const puff = table[i];
            // An ordered fade <= 0 deactivates every puff.
            if (clouds->m_Fade <= 0.0f)
            {
                puff->active = 0;
                puff->hidden = 1;
            }
            if (puff->active == 0)
                continue;
            // <= and unordered distances stay active.
            double const dx = (double)clouds->m_Centre[0] - puff->position.x;
            double const dy = (double)clouds->m_Centre[1] - puff->position.y;
            double const dz = (double)clouds->m_Centre[2] - puff->position.z;
            double const distSq = dz * dz + dy * dy + dx * dx;
            if (distSq > cullDistSq)
            {
                puff->active = 0;
                puff->hidden = 1;
            }
            else
                ++active;
        }

        // The second pass lowers this to the nearest lightning anchor distance; nothing reads
        // the result.
        float nearestDistSq = (float)((double)clouds->m_LLightRange *
                                                 clouds->m_LLightRange);

        // Bubble sort by +0x54 until a pass makes no swap; unordered pairs never swap.
        for (;;)
        {
            if (clouds->m_PuffCount <= 1)
                break;
            int swaps = 0;
            for (int j = 1; j < clouds->m_PuffCount; ++j)
            {
                NebulaCloudPuff* const left = table[j - 1];
                NebulaCloudPuff* const right = table[j];
                float const l = left->viewDepth;
                float const r = right->viewDepth;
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
        for (int i = 0; i < clouds->m_PuffCount; ++i)
        {
            // An inactive puff respawns while fewer than the budget are active.
            if (table[i]->active == 0 && active < clouds->m_PuffBudget)
            {
                // On the sphere of radius R around the centre.
                float const spawnRadius = clouds->m_CloudRadius;
                Vector const onSphere = RandomOnUnitSphere();
                float const sz = (float)((double)spawnRadius * onSphere.z);
                float* const pos = &table[i]->position.x;
                pos[0] = (float)((double)spawnRadius * onSphere.x +
                                            clouds->m_Centre[0]);
                pos[1] = (float)((double)spawnRadius * onSphere.y +
                                            clouds->m_Centre[1]);
                pos[2] = (float)((double)sz + clouds->m_Centre[2]);

                Vector const vel = RandomInsideSphere(clouds->m_PuffDrift);
                table[i]->velocity[0] = vel.x;
                table[i]->velocity[1] = vel.y;
                table[i]->velocity[2] = vel.z;

                // Visibility not below +0x10c accepts outright; otherwise the owner zone
                // (+0xc4, null rejects) must report a density above 0 at the new position.
                bool accept = true;
                if (!(visibility >= clouds->m_AcceptVisibility))
                {
                    Universe::IZoneImmersion const* const owner = clouds->m_Owner;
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
                    table[i]->active = 1;
                    table[i]->hidden = 0;
                    if (exclusionMgr != nullptr)
                    {
                        Exclusion::NebulaExclusionZone* hitZone;
                        float depth = -1.0f;
                        if (exclusionMgr->IsInExclusionZone(
                                table[i]->position, &hitZone, &depth,
                                true) &&
                            depth > CLOUDS_EXCLUSION_DEPTH)
                            table[i]->hidden = 1;
                    }
                }
            }

            // Only active, visible puffs flash and move.
            NebulaCloudPuff* const puff = table[i];
            if (puff->active == 0 || puff->hidden != 0)
                continue;

            float* const timer = &puff->lightningTimer;
            float const period = clouds->m_LightningDuration;
            if (period > 0.0f)
            {
                // The branch is taken on the OLD timer value; < 0 and unordered go to the
                // zero-crossing test.
                float const oldTimer = *timer;
                *timer = (float)((double)dt + oldTimer);
                if (oldTimer >= 0.0f)
                {
                    // Lightning anchor +0x20.
                    if (clouds->m_LLightRange > 0.0f)
                    {
                        const float* const camPos = (const float*)cam->GetPosition();
                        double const ax = (double)puff->lightningAnchor[0] - camPos[0];
                        double const ay = (double)puff->lightningAnchor[1] - camPos[1];
                        double const az = (double)puff->lightningAnchor[2] - camPos[2];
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
                            clouds->m_LightningGap);
                    }
                }
                else if (*timer >= 0.0f)
                {
                    // The timer just crossed zero: anchor = position; the lightning direction is
                    // a random in-plane direction of LookMatrix(anchor - camera), length 5.0.
                    puff->lightningAnchor[0] = puff->position.x;
                    puff->lightningAnchor[1] = puff->position.y;
                    puff->lightningAnchor[2] = puff->position.z;
                    const Vector* const camPos = cam->GetPosition();
                    Vector toAnchor;
                    toAnchor.x = puff->lightningAnchor[0] - camPos->x;
                    toAnchor.y = puff->lightningAnchor[1] - camPos->y;
                    toAnchor.z = puff->lightningAnchor[2] - camPos->z;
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
                    float* const driftDir = puff->lightningDir;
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
                    puff->lightningPhase =
                        (float)((double)rPhase * CLOUDS_RAND_SCALE);
                }

                // < 0 and unordered skip.
                if (*timer >= 0.0f)
                {
                    int const RA = rand();
                    float const a = (float)((double)RA * CLOUDS_RAND_SCALE);
                    int const RB = rand();
                    puff->lightningFlash = (float)(
                        (double)RB * a * CLOUDS_RAND_SCALE);
                }
            }

            float* const pos = &puff->position.x;
            float const stepZ = (float)((double)dt * puff->velocity[2]);
            pos[0] = (float)((double)dt * puff->velocity[0] + pos[0]);
            pos[1] = (float)((double)dt * puff->velocity[1] + pos[1]);
            pos[2] = (float)((double)stepZ + pos[2]);
        }

        clouds->m_ActiveCount = active;
    }

    // FUN_005513b0 (arg the nebula's exclusion manager): re-seed every puff of the table
    // around the clouds centre (+0xf4..+0xfc). No test of `this`, the table or a puff.
    void LocalNebulaCloudsRegenExcluded(NebulaClouds* clouds, void* exclusionCtx)
    {
        Exclusion::CNebulaExclusionZoneMgr* const exclMgr =
            static_cast<Exclusion::CNebulaExclusionZoneMgr*>(exclusionCtx);
        for (int i = 0; i < clouds->m_PuffCount; ++i)
        {
            NebulaCloudPuff* const puff = clouds->m_PuffTable[i];
            // Past the budget (+0x10) -> hidden.
            if (i >= clouds->m_PuffBudget)
            {
                puff->active = 0;
                puff->hidden = 1;
                continue;
            }

            Vector const sample = RandomInsideSphere(clouds->m_CloudRadius);
            puff->position.x = clouds->m_Centre[0] + sample.x;
            puff->position.y = clouds->m_Centre[1] + sample.y;
            puff->position.z = clouds->m_Centre[2] + sample.z;
            Vector const drift = RandomInsideSphere(clouds->m_PuffDrift);
            puff->velocity[0] = drift.x;
            puff->velocity[1] = drift.y;
            puff->velocity[2] = drift.z;

            // A null zone (+0xc4) counts as outside; only an immersion strictly above 0 is in.
            Universe::IZoneImmersion const* const zone = clouds->m_Owner;
            if (zone == nullptr ||
                !(zone->GetImmersion(puff->position) > 0.0))
            {
                puff->active = 0;
                puff->hidden = 1;
                continue;
            }

            // An exclusion hit deeper than 0.9f (0x005e0e00) hides it again.
            puff->active = 1;
            puff->hidden = 0;
            if (exclMgr == nullptr)
                continue;

            Exclusion::NebulaExclusionZone* hitZone = nullptr;
            float hitDist = -1.0f;
            if (exclMgr->IsInExclusionZone(puff->position, &hitZone,
                                              &hitDist, true) &&
                hitDist > 0.9f)
            {
                puff->hidden = 1;
            }
        }
    }

    // FUN_00506f00. No test of `this`.
    void LocalNebulaCloudsDestroy(NebulaClouds* clouds, unsigned char flags)
    {
        LocalNebulaCloudsReleaseBits(clouds);
        if ((flags & 1) != 0)
            operator delete(clouds);
    }

    // FUN_00550240 -- the [Clouds] section. Shapes is the owner's ShapeDB (nebula or
    // TexturePanels +0x04). No test of `this`.
    void LocalNebulaCloudsParseINI(NebulaClouds* clouds, INIReader& reader, ShapeDB* shapes)
    {
        if (clouds->m_Loaded != 0)
        {
            LocalNebulaCloudsFreePuffTable(clouds);
            clouds->m_PuffCountINI = 0;
            clouds->m_Loaded = 0;
        }

        // Defaults; +0x11c, +0x128, +0x90..+0x98 and +0x18..+0x44 are left as they are.
        clouds->m_ZWriteClouds = 0;
        clouds->m_NoCloudBlend = 0;
        clouds->m_DisableLightningFlash = 0;
        clouds->m_DisableLightningBolts = 0;
        clouds->m_DisableClouds = 0;
        clouds->m_Up.z = 0.0f;
        clouds->m_Up.x = 1.0f;
        clouds->m_Up.y = 1.0f;
        {
            // Normalised on the FPU, no zero test.
            float* const n = &clouds->m_Up.x;
            double const inv = 1.0f / sqrt(((double)n[0] * n[0] +
                                            (double)n[1] * n[1]) +
                                           (double)n[2] * n[2]);
            n[0] = (float)(inv * n[0]);
            n[1] = (float)(inv * n[1]);
            n[2] = (float)(inv * n[2]);
        }
        clouds->m_LightningSize = 1.0f;
        clouds->m_LightningIntensity = 1.0f;
        clouds->m_PuffRadius = 50.0f;
        clouds->m_PuffMaxAlpha = 0.75f;
        clouds->m_LightningDuration = 0.0f;
        clouds->m_PuffDrift = 0.0f;
        clouds->m_MaxDistance = 1500.0f;
        clouds->m_LLightRange = 0.0f;
        clouds->m_PuffShapeCount = 0;
        for (int i = 0; i < 8; ++i)
            clouds->m_PuffWeights[i] = 1.0f;
        clouds->m_NearFadeStart = 50.0f;
        clouds->m_NearFadeEnd = 100.0f;
        clouds->m_FullVisibility = BitCast<float>(0x3dcccccdu);
        clouds->m_BudgetVisibility = BitCast<float>(0x3e99999au);
        clouds->m_AcceptVisibility = BitCast<float>(0x3e99999au);
        clouds->Unknown_0xf0 = 0;

        // How many puff_colora / puff_colorb keys were taken (at most two).
        int colorCount = 0;
        while (reader.ReadValue())
        {
            if (reader.IsValue("puff_count"))
            {
                clouds->m_PuffCountINI = (int)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("puff_radius"))
            {
                clouds->m_PuffRadius = reader.GetValueFloat(0);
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
                    float* const dest = colorCount == 0 ? &clouds->m_PuffColorA.x : &clouds->m_PuffColorB.x;
                    dest[0] = color.r;
                    dest[1] = color.g;
                    dest[2] = color.b;
                    if (colorCount == 0)
                    {
                        float* const second = &clouds->m_PuffColorB.x;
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
                if (clouds->m_PuffShapeCount < 8)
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
                    clouds->m_PuffShapes[clouds->m_PuffShapeCount] = shape;
                    ++clouds->m_PuffShapeCount;
                }
            }
            else if (reader.IsValue("puff_weights"))
            {
                for (int i = 0; i < clouds->m_PuffShapeCount; ++i)
                    clouds->m_PuffWeights[i] = reader.GetValueFloat(i);
            }
            else if (reader.IsValue("puff_opacity"))
            {
                // Recognised and ignored.
            }
            else if (reader.IsValue("puff_max_alpha"))
            {
                clouds->m_PuffMaxAlpha = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("puff_drift"))
            {
                clouds->m_PuffDrift = reader.GetValueFloat(0);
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
                    clouds->m_LightningShapes[i] = shapes->Find(buf);
                }
            }
            else if (reader.IsValue("lightning_color"))
            {
                ReadColor255(reader, &clouds->m_LightningColor.r);
            }
            else if (reader.IsValue("lightning_gap"))
            {
                clouds->m_LightningGap = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("lightning_duration"))
            {
                clouds->m_LightningDuration = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("lightning_size"))
            {
                clouds->m_LightningSize = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("llight_range"))
            {
                clouds->m_LLightRange = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("llight_color"))
            {
                ReadColor255(reader, &clouds->m_LLightColor.r);
            }
            else if (reader.IsValue("lightning_intensity"))
            {
                clouds->m_LightningIntensity = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("max_distance"))
            {
                clouds->m_MaxDistance = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("near_fade_distance"))
            {
                // A second value strictly below the first warns and swaps the two.
                clouds->m_NearFadeStart = reader.GetValueFloat(0);
                clouds->m_NearFadeEnd = reader.GetValueFloat(1);
                if (clouds->m_NearFadeEnd < clouds->m_NearFadeStart)
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                          "E:\\FL\\Scratch\\Source\\Client\\Space\\SpaceTerrainRenderComp.cpp",
                          0x555, "near_fade_distances are flipped");
                    float const farValue = clouds->m_NearFadeEnd;
                    clouds->m_NearFadeEnd = clouds->m_NearFadeStart;
                    clouds->m_NearFadeStart = farValue;
                }
            }
            else if (reader.IsValue("no_cloud_blend"))
            {
                clouds->m_NoCloudBlend = (int)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("zwrite_clouds"))
            {
                clouds->m_ZWriteClouds = (int)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("disable_clouds"))
            {
                clouds->m_DisableClouds = (int)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("disable_wisps"))
            {
                clouds->m_DisableWisps = (int)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("disable_lightning_flash"))
            {
                clouds->m_DisableLightningFlash = (int)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("disable_lightning_bolts"))
            {
                clouds->m_DisableLightningBolts = (int)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("disable_batcher"))
            {
                clouds->m_DisableBatcher = (int)reader.GetValueFloat(0);
            }
        }

        // Weights normalised; the sum stays on the FPU, no zero test.
        clouds->m_Loaded = 1;
        {
            float* const weights = clouds->m_PuffWeights;
            int const weightCount = clouds->m_PuffShapeCount;
            double sum = 0.0f;
            for (int i = 0; i < weightCount; ++i)
                sum += weights[i];
            if (weightCount > 0)
            {
                double const invSum = 1.0f / sum;
                for (int i = 0; i < clouds->m_PuffShapeCount; ++i)
                    weights[i] = (float)(invSum * weights[i]);
            }
        }

        clouds->m_PuffCount = clouds->m_PuffCountINI;
        clouds->m_PuffBudget = clouds->m_PuffCountINI;
        clouds->m_CloudRadius =
            (float)((double)clouds->m_MaxDistance * 0.5f + clouds->m_PuffRadius);
        LocalNebulaCloudsRebuildBits(clouds);

        // +0xbc, the near-fade reach; only a +0xe4 strictly above 0 computes it.
        float const nearFade = clouds->m_NearFadeStart;
        if (!(nearFade > 0.0f))
        {
            clouds->m_NearFadeReach = 0.0f;
            return;
        }
        // Tangent constant: double 0x005e0be0. A is rounded to float, BReach stays on the FPU.
        double const tanValue = tan(0.6108652551968893);
        double const reach = clouds->m_CloudRadius;
        float const a = (float)(reach * 0.8f / tanValue - nearFade);
        double const bReach =
            (tanValue * nearFade + (double)clouds->m_PuffRadius * 1.2f) * 1.25f;
        double x;
        if (bReach > reach)
            x = a;
        else
            x = sqrt(reach * reach - bReach * bReach);
        if (x > a)
            x = a;
        // Only an ordered "less" becomes 0.
        double const result = (x + nearFade) - reach;
        clouds->m_NearFadeReach = (float)result;
        if (result < 0.0)
            clouds->m_NearFadeReach = 0.0f;
    }

} // namespace

// FUN_00504e60's clouds-list insert (node FUN_0042a7e0, value FUN_005999b0): push_back
// before the sentinel (+0xf8). No tests.
void CNebulaEffect::PushClouds(NebulaClouds* clouds)
{
    NebulaCloudsListNode* const sentinel = this->m_Clouds.sentinel;
    NebulaCloudsListNode* const node =
        static_cast<NebulaCloudsListNode*>(operator new(sizeof(NebulaCloudsListNode)));
    node->next = sentinel;
    node->prev = sentinel->prev;
    sentinel->prev = node;
    node->prev->next = node;
    node->clouds = clouds;
    ++this->m_Clouds.count;
}

// FUN_00504e60's [Exterior] section.
void CNebulaEffect::ParseExteriorSection(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (reader.IsValue("bit_radius"))
        {
            m_BitRadius = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("color"))
        {
            ReadColor255(reader, &m_ExteriorColor.r);
        }
        else if (reader.IsValue("shape"))
        {
            // At most eight shapes (+0x60[+0xa0]); a miss warns and stores null, the count
            // goes up either way.
            if (m_ExteriorShapeCount < 8)
            {
                char const* const name = reader.GetValueString();
                TexShape* const shape = m_Shapes.Find(name);
                m_ExteriorShapes[m_ExteriorShapeCount] =
                    shape;
                ++m_ExteriorShapeCount;
            }
        }
        else if (reader.IsValue("shape_weights"))
        {
            // One weight per shape read so far.
            for (int i = 0; i < m_ExteriorShapeCount; ++i)
                m_ExteriorShapeWeights[i] = reader.GetValueFloat(i);
        }
        else if (reader.IsValue("fill_shape"))
        {
            char const* const name = reader.GetValueString();
            m_FillShape = m_Shapes.Find(name);
        }
        else if (reader.IsValue("plane_slices"))
        {
            m_PlaneSlices = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("min_bits"))
        {
            m_MinBits = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("max_bits"))
        {
            m_MaxBits = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("bit_radius_random_variation"))
        {
            // Compared against double 0.9999 (0x005dafa8), clamped to float 0.9999f
            // (0x005dafa4); a NaN passes both clamps.
            float v = reader.GetValueFloat(0);
            if ((double)v > 0.9999)
                v = 0.9999f;
            if ((double)v < 0.0)
                v = 0.0f;
            m_BitRadiusMin = 1.0f - v;
            m_BitRadiusMax = v + 1.0f;
        }
        else if (reader.IsValue("equator_bias"))
        {
            m_EquatorBias =
                (float)(1.0 - (double)reader.GetValueFloat(0));
        }
        else if (reader.IsValue("move_bit_percent"))
        {
            m_MoveBitPercent = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("opacity"))
        {
            float const v = reader.GetValueFloat(0);
            m_Opacity = v;
            m_BitAlpha = v;
        }
    }
}

// FUN_00504e60's [Fog] section.
void CNebulaEffect::ParseFogSection(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (reader.IsValue("distance"))
        {
            m_FogDistance = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("near"))
        {
            m_FogNear = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("color"))
        {
            // Only a value below 1.0 is kept; anything else (>=, NaN) becomes 1.0f.
            float* const color = &m_FogColor.r;
            ReadColor255(reader, color);
            for (int i = 0; i < 3; ++i)
                color[i] = (color[i] < 1.0f) ? color[i] : 1.0f;
        }
    }
}

// FUN_00504e60's [BackgroundLightning] section.
void CNebulaEffect::ParseBackgroundLightningSection(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (reader.IsValue("gap"))
        {
            float const gap = reader.GetValueFloat(0);
            m_BackLightningGap = gap;
            m_BackLightningTimer = -gap;
        }
        else if (reader.IsValue("duration"))
        {
            m_BackLightningDuration = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("color"))
        {
            ReadColor255(reader, &m_BackLightningColor.r);
        }
        else if (reader.IsValue("intensity"))
        {
            m_BackLightningIntensity = reader.GetValueFloat(0);
        }
    }
}

// FUN_00504e60's [DynamicLightning] section.
void CNebulaEffect::ParseDynamicLightningSection(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (reader.IsValue("gap"))
            m_DynLightningGap = reader.GetValueFloat(0);
        else if (reader.IsValue("duration"))
            m_DynLightningDuration = reader.GetValueFloat(0);
        else if (reader.IsValue("color"))
            ReadColor255(reader, &m_DynLightningColor.r);
        else if (reader.IsValue("ambient_intensity"))
            m_DynAmbientIntensity = reader.GetValueFloat(0);
        else if (reader.IsValue("intensity_increase"))
            m_DynIntensityIncrease = reader.GetValueFloat(0);
    }
}

// FUN_00504e60's [NebulaLight] section.
void CNebulaEffect::ParseNebulaLightSection(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (reader.IsValue("ambient"))
        {
            m_HasAmbient = 1;
            m_Ambient[0] = (unsigned char)(int)reader.GetValueFloat(0);
            m_Ambient[1] = (unsigned char)(int)reader.GetValueFloat(1);
            m_Ambient[2] = (unsigned char)(int)reader.GetValueFloat(2);
        }
        else if (reader.IsValue("sun_burnthrough_intensity"))
        {
            m_SunBurnthroughIntensity = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("sun_burnthrough_scaler"))
        {
            m_SunBurnthroughScaler = reader.GetValueFloat(0);
        }
    }
}

// FUN_00504e60's [Exclusion Zones] section. Two locals carry across the keys: the number of
// zones this section added gates every key but "exclusion", and the current zone_shell
// receives shell_scalar / max_alpha / exclusion_tint.
void CNebulaEffect::ParseExclusionZonesSection(INIReader& reader, unsigned systemID)
{
    // The manager is created once per nebula.
    if (m_ExclusionMgr == nullptr)
        m_ExclusionMgr = new Exclusion::CNebulaExclusionZoneMgr();

    int zonesAdded = 0;
    NebulaZoneShell* shell = nullptr;
    while (reader.ReadValue())
    {
        if (reader.IsValue("exclusion"))
        {
            // An unknown zone is an FDUMP and nothing else.
            char const* const nick = reader.GetValueString();
            Universe::IZone const* const z = Universe::GetZone(systemID, nick);
            if (z == nullptr)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: AsteroidField linked to missing Exclusion Zone (%s)",
                      "E:\\FL\\Scratch\\Source\\Client\\Space\\Nebula.cpp", 0x2b2, nick);
                continue;
            }
            m_ExclusionMgr->push_back(z, m_Zone);
            ++zonesAdded;
        }
        else if (reader.IsValue("fog_far"))
        {
            if (zonesAdded == 0)
                continue;
            Exclusion::NebulaExclusionZone* const back = m_ExclusionMgr->back();
            back->m_FogFar = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("zone_shell"))
        {
            // The current shell is dropped first, whatever follows.
            shell = nullptr;
            if (zonesAdded == 0)
                continue;
            Exclusion::NebulaExclusionZone* const back = m_ExclusionMgr->back();
            char const* const name = reader.GetValueString();
            back->SetZoneShellName(name);
            unsigned const key = CreateID(name);

            // A mesh this nebula already loaded is reused.
            NebulaZoneShellMap& shells = m_ZoneShells;
            NebulaZoneShellMap::iterator const found = NebulaFindZoneShell(shells, key);
            if (found != shells.end())
            {
                shell = found->second;
                continue;
            }

            NebulaZoneShell* const newShell = new NebulaZoneShell;
            for (int i = 0; i < 5; ++i)
                newShell->userData[i] = 1.0f;
            newShell->shellScalar = 1.0f;
            newShell->maxAlpha = 1.0f;

            // FUN_00420dd0; on failure there is no current shell.
            if (!newShell->handle.Load(name, nullptr))
            {
                NebulaZoneShellDestroy(newShell);
                delete newShell;
                continue;
            }

            // The first three floats are set to 1.0f again after the user-data hand-off.
            DALib::g_Engine->SetInstanceUserData(newShell->handle.m_EngineInstance,
                                               &newShell->userData[0]);
            newShell->userData[0] = 1.0f;
            newShell->userData[1] = 1.0f;
            newShell->userData[2] = 1.0f;

            // Unique insert keyed by the zone's shell id (the same CreateID), result
            // discarded.
            shells.insert(NebulaZoneShellMap::value_type(back->m_ZoneShellName.m_ID, newShell));
            shell = newShell;
        }
        else if (reader.IsValue("shell_scalar"))
        {
            // Raised to 1.0 only on an ordered "less".
            if (zonesAdded == 0 || shell == nullptr)
                continue;
            shell->shellScalar = reader.GetValueFloat(0);
            if (shell->shellScalar < 1.0f)
                shell->shellScalar = 1.0f;
        }
        else if (reader.IsValue("max_alpha"))
        {
            // Capped only when strictly greater.
            if (zonesAdded == 0 || shell == nullptr)
                continue;
            shell->maxAlpha = reader.GetValueFloat(0);
            if (shell->maxAlpha > 1.0f)
                shell->maxAlpha = 1.0f;
        }
        else if (reader.IsValue("exclusion_tint"))
        {
            // / 255 (DAT_005c7f68); each is kept only on an ordered "less" than 1.0,
            // anything else is 1.0.
            if (zonesAdded == 0 || shell == nullptr)
                continue;
            float const r = reader.GetValueFloat(0);
            float const g = reader.GetValueFloat(1);
            float const bl = reader.GetValueFloat(2);
            float const scaledB = (float)(bl * (1.0f / 255.0f));
            float const scaledG = (float)(g * (1.0f / 255.0f));
            float const scaledR = (float)(r * (1.0f / 255.0f));
            shell->tint.r = (scaledR < 1.0f) ? scaledR : 1.0f;
            shell->tint.g = (scaledG < 1.0f) ? scaledG : 1.0f;
            shell->tint.b = (scaledB < 1.0f) ? scaledB : 1.0f;
        }
    }
}

namespace
{

    // FUN_00552570 — [Lightning] INI into the member at Nebula+0x100; no test of `this`.
    void LightningLoadINI(NebulaLightning* lightning, INIReader& reader)
    {
        if (lightning->active != 0)
            lightning->active = 0;
        lightning->zone = nullptr;
        while (reader.ReadValue())
        {
            if (reader.IsValue("gap"))
                lightning->gap = reader.GetValueFloat(0);
            else if (reader.IsValue("color"))
            {
                lightning->color.r = reader.GetValueFloat(0) * (1.0f / 255.0f);
                lightning->color.g = reader.GetValueFloat(1) * (1.0f / 255.0f);
                lightning->color.b = reader.GetValueFloat(2) * (1.0f / 255.0f);
            }
            else if (reader.IsValue("size"))
                lightning->size = reader.GetValueFloat(0);
            else if (reader.IsValue("duration"))
                lightning->duration = reader.GetValueFloat(0);
        }
        lightning->Unknown_0x18 = 0.0f;
        lightning->texture = nullptr;
        lightning->Unknown_0x3c[0] = 0.0f;
        lightning->Unknown_0x3c[1] = 0.0f;
        lightning->Unknown_0x3c[2] = 0.0f;
        // The first flash is a negative countdown (DAT_005e0df8 = double(-0.8f),
        // DAT_005db0b8 = double(0.7f)). This is the only write of +0x00 in Freelancer.exe, so
        // the draw's "+0x00 >= 0" test keeps a lightning with a positive gap dark for good.
        int const r = rand();
        lightning->active = 1;
        lightning->timer = (float)(
            ((double)(-0.8f) -
             (double)r * 3.0517578125e-05f * (double)0.7f) *
            lightning->gap);
    }

    // FUN_005526d0 — clear the lightning's active flag (+0x14c).
    void LightningDisable(NebulaLightning* lightning)
    {
        if (lightning->active != 0)
            lightning->active = 0;
    }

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

    // FUN_005529b0 — the lightning flash draw.
    void LightningDraw(NebulaLightning* lightning, ICamera* camera)
    {
        // Nothing unless active (+0x14c) and the countdown +0x00 is not below zero (only an
        // ordered "less" returns). Retail FUN_005529b0 tests only these two. Nothing in
        // Freelancer.exe loads the texture (+0x38, zeroed by the load), builds the segments
        // or advances the countdown, so with gap <= 0, NaN or no gap key retail goes on and
        // faults reading the null texture in FUN_00425640 (0x00425640). The port also
        // returns while the texture is null, before any render state is touched.
        if (lightning->active == 0 || lightning->timer < 0.0f || lightning->texture == nullptr)
            return;

        Win3DDisable(WIN3D_CULL_FACE);
        Win3DEnable(WIN3D_BLEND);
        Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_ONE);
        Win3DSetDepthWrite(0);

        // The red product stays on the FPU between the two multiplies; green and blue are
        // rounded to float after the first.
        double const jitter = (double)rand() * 3.0517578125e-05f;
        float const intensity = lightning->intensity;
        float const red =
            (float)((double)lightning->color.r * jitter * intensity);
        float const green = (float)(
            (double)(float)(lightning->color.g * jitter) * intensity);
        float const blue = (float)(
            (double)(float)(lightning->color.b * jitter) * intensity);

        Win3DApplyCamera(camera);

        Win3DBindTexture(lightning->texture->GetGPUHandle(0));

        Win3DColor3f(red, green, blue);
        Win3DBegin(WIN3D_QUADS);

        // Each of the eight segments draws while its age is below 3; the eye is re-read per
        // segment.
        for (int i = 0; i < 8; ++i)
        {
            if (lightning->segmentAge[i] < 3)
                LightningDrawSegment(&lightning->segments[i], (const float*)camera->GetPosition());
        }

        Win3DEnd();
        Win3DSetDepthWrite(1);
        Win3DDisable(WIN3D_BLEND);
        Win3DEnable(WIN3D_CULL_FACE);
    }

} // anonymous namespace

void NebulaClouds::Construct()
{
    LocalNebulaCloudsConstruct(this);
}

void NebulaClouds::ApplyDetail(float detail)
{
    LocalNebulaCloudsApplyDetail(this, detail);
}

void NebulaClouds::ReleaseBits()
{
    LocalNebulaCloudsReleaseBits(this);
}

void NebulaClouds::RegenExcluded(void* exclusionCtx)
{
    LocalNebulaCloudsRegenExcluded(this, exclusionCtx);
}

void NebulaClouds::Update(ICamera* camera, float dt, float visibility,
                           Exclusion::CNebulaExclusionZoneMgr* exclusionMgr)
{
    LocalNebulaCloudsUpdate(this, camera, dt, visibility, exclusionMgr);
}

void NebulaClouds::ParseINI(INIReader& reader, ShapeDB* shapes)
{
    LocalNebulaCloudsParseINI(this, reader, shapes);
}

// FUN_00504e60 -- vt+0x00. Caller: StarSysLoadINI's [Nebula] block. No test of `this` or of
// either string.
void CNebulaEffect::Load(char const* filePath, char const* zoneName)
{
    if (m_FlagLoaded != 0)
        Shutdown();
    m_ReachPending = 1;

    // A missing zone is an FDUMP error and nothing else -- the zone's GetShape is called
    // regardless.
    unsigned const systemID = StarSysGetActiveSystemID();
    m_Zone = const_cast<Universe::IZone*>(Universe::GetZone(systemID, zoneName));
    if (m_Zone == nullptr)
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Nebula linked to missing Zone (%s)",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\Nebula.cpp", 0x1ee, zoneName);
    (void)m_Zone->GetShape();

    m_BitAlpha = 0.75f;
    m_Opacity = 0.75f;
    m_ExteriorShapeCount = 0;
    for (int i = 0; i < 8; ++i)
        m_ExteriorShapeWeights[i] = 1.0f;
    m_FogDistance = 10000.0f;
    m_FogNear = 0.0f;
    m_ActiveExclusionZone = nullptr;
    m_ExclusionImmersion = 0.0f;
    m_HasExclusionShell = 0;
    m_ActiveExclusionShell = nullptr;
    m_BackLightningTimer = -1.0f;
    m_PlaneSlices = 1;

    INIReader reader;
    char fullPath[MAX_PATH];
    GetFileSysPath(fullPath, filePath, DALib::g_Data);
    if (!reader.Open(fullPath, false))
    {
        // An error, then the rebuild and the light as usual.
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: unable to open nebula file %s",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\Nebula.cpp", 0x312, fullPath);
    }
    else
    {
        // A header nobody names is skipped.
        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Exterior"))
            {
                ParseExteriorSection(reader);
            }
            else if (reader.IsHeader("Clouds"))
            {
                // Only the ctor is guarded by the null test.
                void* const mem = operator new(sizeof(NebulaClouds));
                NebulaClouds* clouds = nullptr;
                if (mem != nullptr)
                {
                    clouds = static_cast<NebulaClouds*>(mem);
                    LocalNebulaCloudsConstruct(clouds);
                }
                LocalNebulaCloudsSetDetail(clouds, g_NebulaDetail);
                LocalNebulaCloudsParseINI(clouds, reader, &m_Shapes);
                clouds->m_Owner = m_Zone;
                PushClouds(clouds);
            }
            else if (reader.IsHeader("ObjectFog"))
            {
                // Recognised and skipped -- its keys are never read.
            }
            else if (reader.IsHeader("Fog"))
            {
                ParseFogSection(reader);
            }
            else if (reader.IsHeader("TexturePanels"))
            {
                // FUN_00425b30 with no base directory.
                while (reader.ReadValue())
                {
                    if (reader.IsValue("file"))
                        m_Shapes.Load(GetFullFilename(reader.GetValueString()), nullptr);
                }
            }
            else if (reader.IsHeader("Lightning"))
            {
                LightningLoadINI(&m_Lightning, reader);
                m_Lightning.zone = m_Zone;
            }
            else if (reader.IsHeader("BackgroundLightning"))
            {
                ParseBackgroundLightningSection(reader);
            }
            else if (reader.IsHeader("DynamicLightning"))
            {
                ParseDynamicLightningSection(reader);
            }
            else if (reader.IsHeader("NebulaLight"))
            {
                ParseNebulaLightSection(reader);
            }
            else if (reader.IsHeader("Exclusion Zones"))
            {
                ParseExclusionZonesSection(reader, systemID);
            }
        }
    }

    Rebuild();

    // Ambient GameLight.
    {
        // Only a strictly positive period builds the light. There is no else: +0x270 keeps
        // whatever it held (null from the ctor, or the pointer the last Shutdown released --
        // retail never clears it there).
        float const period = m_DynLightningDuration;
        if (period > 0.0f)
        {
            // FUN_00537a90(0x12c); the result is used with no null test.
            void* mem = GameLightHeapAlloc(sizeof(CGameLight));
            CGameLight* light = nullptr;
            if (mem != nullptr)
                light = GameLightConstruct(static_cast<CGameLight*>(mem));
            m_DynamicLight = light;
            // Type 3 = directional.
            light->SetType(LIGHT_DIRECTIONAL, false);
            Vector zero = {0.0f, 0.0f, 0.0f};
            light->SetPosition(&zero);
            unsigned char white[3] = {0xff, 0xff, 0xff};
            light->SetColorBytesAlt(white);
            light->SetRangeRaw(500000.0f);
            // Success turns it straight off again when its flag bit 3 is set (FUN_005097c0's
            // flicker enables it).
            if (!light->CGameLight::Enable())
            {
                light->Release();
                // Retail passes the double 500000.0 to a "%d".
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Could not create nebula light of range %d",
                      "E:\\FL\\Scratch\\Source\\Client\\Space\\Nebula.cpp", 0x32a, 500000.0);
                m_DynamicLight = nullptr;
            }
            else if ((light->m_Flags & LIGHT_FLAG_ENABLED) != 0)
            {
                GameLightVirtualDisable(light);
            }
        }
    }

    m_FlagLoaded = 1;
}

// LAB_00508b00 — screen fog fade overlay, then the lightning (+0x100). No test of `this` or
// Camera.
void CNebulaEffect::DrawFogOverlay(CSpaceCamera* camera)
{
    if (m_FlagLoaded == 0)
        return;
    ICamera* const cam = camera;

    // Both are called and their results dropped.
    (void)m_Zone->GetPos();
    (void)cam->GetOrientation();

    float const* const fadePtr = &m_InsideFade;
    bool drawOverlay = true;
    // Only an ordered "less" clears +0x2b8.
    if (*fadePtr < 1.0f)
        m_FullOverlayDrawn = 0;
    // Otherwise a set +0x2b8 goes straight to the lightning.
    if (!(*fadePtr < 1.0f) && m_FullOverlayDrawn != 0)
        drawOverlay = false;
    // <= 0 or unordered skips to the lightning.
    else if (!(*fadePtr > 0.0f))
        drawOverlay = false;

    if (drawOverlay)
    {
        if (*fadePtr >= 1.0f)
            m_FullOverlayDrawn = 1;
    }

    if (drawOverlay)
    {
        // Copied before the state calls.
        float const alpha = *fadePtr;
        Win3DSetOrtho2DForCamera(camera);
        Win3DDisable(WIN3D_LIGHTING_CAP);
        Win3DSetDepthWrite(0);
        Win3DDisable(WIN3D_DEPTH_TEST);
        Win3DDisable(WIN3D_TEXTURE2D); // GL_TEXTURE_2D
        Win3DEnable(WIN3D_BLEND);
        Win3DDisable(WIN3D_CULL_FACE);
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
        Win3DBegin(WIN3D_QUADS);
        ColorRGB const* rgb = &m_FogColor;
        Win3DColor4f(rgb->r, rgb->g, rgb->b, alpha);
        // The viewport rect is used with no null test.
        int const* const vp = cam->GetViewport();
        Win3DVertex3f(0.0f, 0.0f, 0.0f);
        Win3DVertex3f((float)(vp[2] - vp[0]), 0.0f, 0.0f);
        Win3DVertex3f((float)(vp[2] - vp[0]), (float)(vp[3] - vp[1]),
                      0.0f);
        Win3DVertex3f(0.0f, (float)(vp[3] - vp[1]), 0.0f);
        Win3DEnd();
        Win3DSetDepthWrite(1);
        Win3DEnable(WIN3D_DEPTH_TEST);
        Win3DDisable(WIN3D_BLEND);
        Win3DEnable(WIN3D_CULL_FACE);
        Win3DApplyCameraPerspective(cam);
    }

    // +0x294 is re-read; only a value strictly above 0 draws the lightning.
    if (*fadePtr > 0.0f)
        LightningDraw(&m_Lightning, camera);
}

// LAB_00508cf0 — fog shell (fill sheets) under the g_MaterialBatcher / depth gate. No test of
// `this`, Camera, the g_MaterialBatcher or the Pipeline.
void CNebulaEffect::DrawFogShell(CSpaceCamera* camera)
{
    if (m_FlagLoaded == 0)
        return;
    // Only an ordered "less" goes on.
    float const fade = m_InsideFade;
    if (!(fade < 1.0f))
        return;

    SetMaterialBatchBinOrder(1, -1);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);
    Win3DSetDepthWrite(0);
    Win3DDisable(WIN3D_DEPTH_TEST);
    EngineLightClearRegisteredList();
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, -1);

    // 12 dwords: the 3x3 axes and, at +0x24, the position.
    ICamera* const cam = camera;
    Transform xform;
    memcpy(&xform, cam->GetOrientation(), sizeof(xform));
    // The passed camera, not the active space camera.
    Win3DApplyCamera(cam);
    DrawFillSheets(xform.translation.x, xform.translation.y, xform.translation.z);

    SetMaterialBatchBinOrder(1, 1);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 1);
    Win3DSetDepthWrite(1);
    Win3DEnable(WIN3D_DEPTH_TEST);
}

// FUN_00508e00 — fog render states + CNebulaEffect::DrawExteriorBits under the g_MaterialBatcher / depth gate.
// No null tests on `this`, the Pipeline or the g_MaterialBatcher, and no guard on a zero +0x298
// (retail divides straight through).
void CNebulaEffect::DrawExteriorBitsPass(CSpaceCamera* camera)
{
    if (m_FlagLoaded == 0)
        return;
    float const farZ = m_FogStart;
    float const nearValue = m_FogNear;
    float const fogDist = m_FogDistance;
    double t = ((double)farZ - nearValue) * 20.0 / fogDist;
    if (t < 0.0)
        t = 0.0;
    float const fogEnd = (float)((t + 1.0) * fogDist + farZ);
    FogApplyColorAndRange(&m_FogColor.r, farZ, fogEnd);

    SetMaterialBatchBinOrder(1, -1);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);
    Win3DSetDepthWrite(0);
    Win3DDisable(WIN3D_DEPTH_TEST);
    EngineLightClearRegisteredList();
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, -1);

    DrawExteriorBits(camera);

    SetMaterialBatchBinOrder(1, 1);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 1);
    Win3DSetDepthWrite(1);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_FOG); // GL_FOG
}

// LAB_00508f20 — exclusion-shell mesh draw, only while Update found a shell for the current
// exclusion zone (+0x2c / +0x30).
void CNebulaEffect::DrawExclusionShell(CSpaceCamera* camera)
{
    if (m_FlagLoaded == 0)
        return;
    if (m_HasExclusionShell == 0)
        return;

    // Depth test and culling are left alone.
    SetMaterialBatchBinOrder(1, -1);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);
    EngineLightClearRegisteredList();
    int savedRs8b = 0;
    DALib::g_Pipeline->GetRenderState(D3DRS_AMBIENT, &savedRs8b);
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, -1);
    Win3DSetDepthWrite(0);
    Win3DDisable(WIN3D_FOG);

    // Kept on the FPU.
    double alpha = ((double)m_ExclusionImmersion - 0.2f) * 1.25f;
    if (alpha < 0.0)
        alpha = 0.0f;
    else if (alpha > 1.0)
        alpha = 1.0f;

    NebulaZoneShell* const shell = m_ActiveExclusionShell;
    shell->userData[0] = shell->tint.r;
    shell->userData[1] = shell->tint.g;
    shell->userData[2] = shell->tint.b;
    shell->userData[4] = (float)(alpha * shell->maxAlpha);

    Exclusion::NebulaExclusionZone* const excl = m_ActiveExclusionZone;
    Universe::IZone const& zone = *excl->m_ZonePtr;
    float const scale = (float)(
        (double)zone.GetRadius() * shell->shellScalar * 0.001f);
    Transform scaleXf;
    memset(&scaleXf, 0, sizeof(scaleXf));
    scaleXf.rotation.e[0][0] = scale;
    scaleXf.rotation.e[1][1] = scale;
    scaleXf.rotation.e[2][2] = scale;

    Transform const& zoneXf = zone.GetTransform();
    Transform scaled;
    AcquireNebulaMath()->MulTransform(scaled, zoneXf, scaleXf);
    DALib::g_Engine->SetInstanceMatrix(shell->handle.m_EngineInstance, &scaled);

    if (shell->handle.m_EngineInstance != INVALID_INSTANCE_INDEX)
    {
        DALib::g_Renderer->RenderInstance(camera, shell->handle.m_EngineInstance, 1.0f, DRAW_NO_CULL | DRAW_PICK_SWITCH, nullptr,
                              nullptr);
    }

    SetMaterialBatchBinOrder(1, 1);
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 1);
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, savedRs8b);
    Win3DSetDepthWrite(1);
}

// LAB_00509340 — exterior distance factor against the zone (+0x20, not the exclusion +0x24).
float CNebulaEffect::ZoneExteriorFactor(float const* camPos3)
{
    Universe::IZone const& zone = *this->m_Zone;
    Vector const& zonePos = zone.GetPos();
    Vector dir;
    dir.x = camPos3[0] - zonePos.x;
    dir.y = camPos3[1] - zonePos.y;
    dir.z = camPos3[2] - zonePos.z;

    // The squared distance is rounded to float, the squared radius is not; <= or unordered
    // goes on.
    double const radius = zone.GetRadius();
    float const distSq = (float)(
        ((double)dir.x * dir.x + (double)dir.z * dir.z) +
        (double)dir.y * dir.y);
    if (distSq > radius * radius)
        return 0.0f;

    // double .rdata:005c7720; >= or unordered goes on.
    if (distSq < 0.1)
        return 1.0f;

    double const dist = sqrt((double)distSq);
    float const distF = (float)dist;
    double const inv = 1.0 / dist;
    dir.x = (float)(dir.x * inv);
    dir.y = (float)(dir.y * inv);
    dir.z = (float)(dir.z * inv);

    // The unrounded edge is tested, the float edge divided.
    double const edge = (double)zone.GetRadiusAlong(dir) - distF;
    float const edgeF = (float)edge;
    if (edge < 0.0)
        return 0.0f;

    float const fogDist = m_FogDistance;
    if (edgeF > fogDist)
        return 1.0f;
    return edgeF / fogDist;
}

// LAB_00504bf0 / LAB_00504c00 / LAB_00509470 / LAB_00509660 / LAB_00509670: plain float
// getters, no test of `this`.
float CNebulaEffect::GetInsideFade()
{
    return m_InsideFade;
}

float CNebulaEffect::GetSunBurnthroughIntensity()
{
    return m_SunBurnthroughIntensity;
}

float CNebulaEffect::GetSunBurnthroughScaler()
{
    return m_SunBurnthroughScaler;
}

// LAB_00509480 — copy the fog RGB (+0x2a0); no tests. Returns Out, which the space scene's
// lighting pass uses.
float* CNebulaEffect::CopyFogRGB(float* outRGB3)
{
    ColorRGB const* src = &m_FogColor;
    outRGB3[0] = src->r;
    outRGB3[1] = src->g;
    outRGB3[2] = src->b;
    return outRGB3;
}

// LAB_005094b0 — fog RGB with the background-lightning flicker (or a plain copy of +0x2a0
// when idle). No test of `this` or of the out pointer; every exit returns Out.
ColorRGB* CNebulaEffect::FillFogRGB(ColorRGB* outRGB3)
{
    // Copy when the period is <= 0; a NaN period goes on.
    float const period = m_BackLightningDuration;
    if (period <= 0.0f)
    {
        ColorRGB const* src = &m_FogColor;
        outRGB3->r = src->r;
        outRGB3->g = src->g;
        outRGB3->b = src->b;
        return outRGB3;
    }

    // The sum is stored as float; the unrounded value is compared below.
    float const accPrev = m_BackLightningTimer;
    m_BackLightningFlash = 0;
    float const dt = m_FrameDelta;
    double const acc = (double)dt + accPrev;
    m_BackLightningTimer = (float)acc;

    if (accPrev > 0.0f)
    {
        // A sum strictly above the period re-arms the countdown.
        m_BackLightningFlash = 1;
        if (acc > period)
        {
            int const r = rand();
            m_BackLightningTimer = (float)(
                ((double)r * 3.0517578125e-05f * (double)0.7f - 1.5) *
                m_BackLightningGap);
        }
    }
    else if (acc > 0.0)
    {
        m_BackLightningFlash = 1;
    }

    if (m_BackLightningFlash == 0)
    {
        ColorRGB const* src = &m_FogColor;
        outRGB3->r = src->r;
        outRGB3->g = src->g;
        outRGB3->b = src->b;
        return outRGB3;
    }

    // Scale stays on the FPU.
    float const u0 = (float)((double)rand() * 3.0517578125e-05f);
    int const rand2 = rand();
    double const scale = (double)rand2 * m_BackLightningIntensity * u0 *
                         3.0517578125e-05f;
    // The green and blue products are stored as float before the base is added; the red
    // product stays on the FPU. (Retail compares green's unrounded sum below, which clamps
    // to the same value.)
    float const greenProduct = (float)(scale * m_BackLightningColor.g);
    float const blueProduct = (float)(scale * m_BackLightningColor.b);
    float r = (float)(scale * m_BackLightningColor.r + m_FogColor.r);
    float g = greenProduct + m_FogColor.g;
    float bv = blueProduct + m_FogColor.b;
    // Keep only a value below 1.0; anything else (>=, NaN) becomes 1.0f.
    if (!(r < 1.0f))
        r = 1.0f;
    if (!(g < 1.0f))
        g = 1.0f;
    if (!(bv < 1.0f))
        bv = 1.0f;
    outRGB3->r = r;
    outRGB3->g = g;
    outRGB3->b = bv;
    return outRGB3;
}

float CNebulaEffect::GetFogStart()
{
    return m_FogStart;
}

// FUN_00509680 — fog factor; +0x24 is the active NebulaExclusionZone*.
float CNebulaEffect::FogFactor(float const* camPos3)
{
    float const farZ = m_FogEnd;
    Exclusion::NebulaExclusionZone* const excl = m_ActiveExclusionZone;
    if (excl != nullptr)
    {
        // Blended between FarZ and m_FogNear + m_FogDistance by the immersion.
        double const inside = excl->m_ZonePtr->GetImmersion(*reinterpret_cast<Vector const*>(camPos3));
        float const span = m_FogNear + m_FogDistance;
        return (float)((1.0f - inside) * span + inside * farZ);
    }

    // FarZ when F >= 1 or unordered.
    double f = ZoneExteriorFactor(camPos3);
    if (!(f < 1.0f))
        return farZ;
    f = f * f;
    if (f < 0.0001f)
        f = 0.0001f;
    return (float)(farZ / f);
}

float CNebulaEffect::GetFogEnd()
{
    return m_FogEnd;
}

// LAB_00509710. The one stack argument is never read; the draw pass pushes DAT_006164d4
// there. No test of `this` in retail.
float CNebulaEffect::FogFarClamp(float unused)
{
    (void)unused;
    // 500.0f is .rdata 0x005d9668. The compare below uses the unrounded sum.
    const double sum = (double)GetFogEnd() + 500.0f;
    float v = (float)sum;
    // An unordered sum is kept.
    const float floorValue = m_FogFarMin;
    if (sum < floorValue)
        v = floorValue;
    // Only the exclusion pointer is tested; 500.0 is double .rdata 0x005db0c0. V <= R or
    // unordered returns R.
    Exclusion::NebulaExclusionZone* const excl = m_ActiveExclusionZone;
    if (excl == nullptr)
        return v;

    const double radius = (double)excl->m_ZonePtr->GetRadius();
    const double r = (radius + radius) + 500.0;
    if (!(v > r))
        return (float)r;
    return v;
}

// LAB_00509770 — the [NebulaLight] ambient bytes (+0x2cd..+0x2cf) when their flag +0x2cc is
// set, else null; no test of `this`. Reader: the space scene's ambient lerp.
unsigned char const* CNebulaEffect::GetAmbientBytes()
{
    if (m_HasAmbient == 0)
        return nullptr;
    return m_Ambient;
}

// FUN_00504880, shared with the JumpShipEffect colour getter (JumpShipEffectColor,
// space_scene_obj_draw.cpp). No test of `this`.
Universe::IZone* CNebulaEffect::GetZone()
{
    return m_Zone;
}

// FUN_00509790. No tests of `this`, the out pointer or the zone.
float CNebulaEffect::GetZoneCenterRadius(float* outPos3)
{
    Vector const& pos = m_Zone->GetPos();
    outPos3[0] = pos.x;
    outPos3[1] = pos.y;
    outPos3[2] = pos.z;
    return m_Zone->GetRadius();
}

NebulaEffectCompanion::NebulaEffectCompanion()
{
    effectArch = nullptr;
    sound = nullptr;
    effect = nullptr;
    light = nullptr;
}

NebulaEffectCompanion::~NebulaEffectCompanion()
{
    CliEffectCompanionClear(this);
}

NebulaCloudsListStorage::NebulaCloudsListStorage()
{
    NebulaCloudsListNode* listSent = static_cast<NebulaCloudsListNode*>(operator new(0xc));
    listSent->next = listSent;
    listSent->prev = listSent;
    sentinel = listSent;
    count = 0;
}

NebulaCloudsListStorage::~NebulaCloudsListStorage()
{
    NebulaCloudsListNode* node = sentinel->next;
    while (node != sentinel)
    {
        NebulaCloudsListNode* const next = node->next;
        operator delete(node);
        node = next;
    }
    operator delete(sentinel);
    sentinel = nullptr;
    count = 0;
}

CNebulaEffect::CNebulaEffect()
    : m_ActiveExclusionZone(nullptr), m_ExclusionImmersion(0), m_HasExclusionShell(0),
      m_ActiveExclusionShell(nullptr)
{
    // FUN_00504970. Bytes not stored below are deliberately left untouched.
    m_Lightning.active = 0;

    m_ExteriorShapeCount = 0;
    m_ExteriorBitCount = 0;
    m_ExteriorBits = nullptr;
    m_Zone = nullptr;
    m_FlagLoaded = 0;
    m_HasAmbient = 0;
    m_EquatorBias = 0.0f;
    m_InsideFade = 0.0f;
    m_MaxCloudsReach = 0.0f;
    m_FillShape = nullptr;
    m_ExclusionMgr = nullptr;

    // Retail erases the (empty) zone_shell map here (FUN_00509d60).
    m_ZoneShells.clear();

    m_BackLightningFlash = 0;
    m_DynamicLight = nullptr;
    m_FrameDelta = 0.0f;

    m_MinBits = 4;
    m_MaxBits = 8;
    m_BitRadiusMin = 1.0f;
    m_BitRadiusMax = 1.0f;
    m_MoveBitPercent = 0.75f; // 0x3f400000
    m_CullBackBits = 1;

    m_ExclusionSortTimer = 0.1f;   // 0x3dcccccd
    m_ExteriorSortTimer = 10.0f;   // 0x41200000
    m_ExteriorOrientTimer = 0.2f;  // 0x3e4ccccd

    m_BackLightningGap = 10.0f;      // 0x41200000
    m_BackLightningDuration = 0.5f;  // 0x3f000000
    m_BackLightningTimer = -1.0f;    // 0xbf800000
    m_BackLightningColor.r = 0.25f; // 0x3e800000
    m_BackLightningColor.g = 0.25f;
    m_BackLightningColor.b = 0.25f;
    m_BackLightningIntensity = 1.0f;

    m_DynLightningGap = 3.0f;       // 0x40400000
    m_DynLightningDuration = 0.5f;  // 0x3f000000
    m_DynLightningTimer = -1.0f;    // 0xbf800000
    m_DynLightningColor.r = 1.0f;
    m_DynLightningColor.g = 1.0f;
    m_DynLightningColor.b = 1.0f;
    m_DynAmbientIntensity = 0.25f;  // 0x3e800000
    m_DynIntensityIncrease = 0.75f; // 0x3f400000

    m_SunBurnthroughIntensity = 0.5f; // 0x3f000000
    m_SunBurnthroughScaler = 1.75f;   // 0x3fe00000
    m_FogFarMin = 5000.0f;            // 0x459c4000
}

CNebulaEffect* NebulaCreate()
{
    CNebulaEffect* const nebula = new CNebulaEffect;
    nebula->Detail(g_NebulaDetail);
    return nebula;
}

void NebulaDestroy(CNebulaEffect* nebula)
{
    // FUN_00509b70: a non-null nebula gets the deleting dtor (vt+0x58).
    if (nebula == nullptr)
        return;
    delete nebula;
}

void CNebulaEffect::Detail(float detail)
{
    // LAB_00509ac0 -- vt+0x54. The global detail is not written here (the options callback
    // FUN_00509b80 does that); no test of `this` or of a node.
    NebulaCloudsListNode* const sentinel = m_Clouds.sentinel;
    for (NebulaCloudsListNode* n = sentinel->next; n != sentinel; n = n->next)
        LocalNebulaCloudsApplyDetail(n->clouds, detail);
    Rebuild();
}

void NebulaApplyGlobalDetail(float detail)
{
    // FUN_00509b80 — PerfOptions Nebula callback.
    RaiseActiveSpaceCameraCut(); // FUN_0054bd50, before the store
    g_NebulaDetail = detail;
    std::list<CNebulaEffect*>& nebulae = StarSysNebulaList();
    for (std::list<CNebulaEffect*>::iterator it = nebulae.begin(); it != nebulae.end(); ++it)
    {
        CNebulaEffect* const nebula = *it;
        nebula->Detail(detail);

    }
    TexturePanelsApplyDetailAll(detail); // FUN_00509f60
}

void CNebulaEffect::OrientExteriorBits(float tx, float ty, float tz)
{
    // FUN_00507340: re-aim each exterior bit's axis (+0x14..+0x1c) square to the direction from
    // the bit to the target. No test of `this`, the zone or the buffer; no zero-length test.
    Vector const zonePos = m_Zone->GetPos();
    float const relX = tx - zonePos.x;
    float const relY = ty - zonePos.y;
    float const relZ = tz - zonePos.z;

    for (int i = 0; i < m_ExteriorBitCount; ++i)
    {
        NebulaExteriorBit* const bit = &m_ExteriorBits[i];
        // D = normalize(Rel - anchor). The z difference is squared as unrounded * float. Dx and
        // Dz are stored as floats, Dy stays on the FPU; the dot below uses the unrounded Dz, the
        // cross the stored one.
        double const a = static_cast<double>(relX) - bit->offset.x;
        double const bv = static_cast<double>(relY) - bit->offset.y;
        double const c = static_cast<double>(relZ) - bit->offset.z;
        float const CF = static_cast<float>(c);
        float const inv = static_cast<float>(1.0f / sqrt((c * CF + bv * bv) + a * a));
        float const dx = static_cast<float>(a * inv);
        double const dy = bv * inv;
        double const dzExt = static_cast<double>(CF) * inv;
        float const dzF = static_cast<float>(dzExt);

        // Only strictly above 0.25 re-aims.
        double const dot =
            fabs((dzExt * bit->axis.z + dy * bit->axis.y) + static_cast<double>(dx) * bit->axis.x);
        if (!(dot > 0.25))
            continue;

        // N = D x O, on the FPU.
        double const cx = dy * bit->axis.z - static_cast<double>(dzF) * bit->axis.y;
        double const cy = static_cast<double>(dzF) * bit->axis.x - static_cast<double>(dx) * bit->axis.z;
        double const cz = static_cast<double>(dx) * bit->axis.y - dy * bit->axis.x;
        float const czF = static_cast<float>(cz);
        float const cInv = static_cast<float>(1.0f / sqrt((cz * czF + cy * cy) + cx * cx));
        float const ncx = static_cast<float>(cx * cInv);
        double const ncy = cy * cInv;
        double const ncz = static_cast<double>(czF) * cInv;
        // O = N x D.
        bit->axis.x = static_cast<float>(ncy * dzF - ncz * dy);
        bit->axis.y = static_cast<float>(ncz * dx - static_cast<double>(dzF) * ncx);
        bit->axis.z = static_cast<float>(dy * ncx - ncy * dx);
    }
}

namespace
{
    // FUN_00506600's projection step (rings and the two caps).
    void NebulaBitProject(Universe::IZone* zone, Vector const& point, Vector const& zonePos,
                          NebulaExteriorBit* bit)
    {
        Vector const surface = zone->GetSurfacePoint(point);
        bit->offset.x = surface.x - zonePos.x;
        bit->offset.y = surface.y - zonePos.y;
        bit->offset.z = surface.z - zonePos.z;
    }

} // namespace

// FUN_00506600's pull-in step: the factor on the FPU, no zero test. Len is the caller's
// sqrt; the sites differ in their summation order.
void CNebulaEffect::BitShrink(NebulaExteriorBit* bit, double len)
{
    double const margin = (double)m_MoveBitPercent * m_BitRadius;
    double const shrink = (len - margin) / len;
    bit->offset.x = (float)(shrink * bit->offset.x);
    bit->offset.y = (float)(shrink * bit->offset.y);
    bit->offset.z = (float)(shrink * bit->offset.z);
}

void CNebulaEffect::Rebuild()
{
    // FUN_00506600: the exterior bits (+0xe0, count +0xdc) rebuilt on the zone's surface. No
    // test of `this`.
    operator delete(m_ExteriorBits);
    m_ExteriorBits = nullptr;
    m_ExteriorBitCount = 0;

    // double 0.05 (0x005d5b58); only an ordered "less" returns. The zone is the one pointer
    // tested.
    if ((double)g_NebulaDetail < 0.05 || m_Zone == nullptr)
        return;

    Vector const zonePos = m_Zone->GetPos();

    // Intermediates stay on the FPU.
    double const oneMinusDetail = 1.0 - (double)g_NebulaDetail;
    double const ease = 1.0f - oneMinusDetail * oneMinusDetail;
    double const oneMinusEase = 1.0f - ease;
    float const scale = (float)((g_NebulaDetailEase * oneMinusEase + ease) *
                                           m_BitRadius);
    float const density = (float)(
        (1.0 - (double)g_NebulaDetail) * g_NebulaDetailMix + g_NebulaDetail);
    m_BitAlpha =
        (float)((oneMinusEase * g_NebulaDetailFog + ease) * m_Opacity);

    // Per-slice bit counts: max_bits at the middle slice, min_bits at the ends.
    int const midCount = (int)((double)m_MaxBits * density + 0.5f);
    int const endCount = (int)((double)m_MinBits * density + 0.5f);

    int const planeSlices = this->m_PlaneSlices;
    if (planeSlices <= 0)
        return;

    // Shape weights normalised; the sum on the FPU, no zero test.
    {
        float* const weights = m_ExteriorShapeWeights;
        int const weightCount = m_ExteriorShapeCount;
        double sum = 0.0f;
        for (int i = 0; i < weightCount; ++i)
            sum += weights[i];
        if (weightCount > 0)
        {
            double const invSum = 1.0f / sum;
            for (int i = 0; i < m_ExteriorShapeCount; ++i)
                weights[i] = (float)(invSum * weights[i]);
        }
    }

    // Total bit count: W rises to the middle slice and falls after it. This pass multiplies by
    // a float 1.0f / Mid; the ring pass below divides by Mid.
    float const mid = (float)((double)(planeSlices - 1) * 0.5);
    int bitTotal = 0;
    if (planeSlices == 1)
    {
        bitTotal = midCount;
    }
    else
    {
        float const invMid = (float)(1.0f / (double)mid);
        double const endCountD = endCount;
        float const midCountF = (float)midCount;
        for (int i = 0; i < planeSlices; ++i)
        {
            double const t = i;
            double w;
            if (t > mid)
                w = 1.0f - (t - mid) * invMid;
            else
                w = t * invMid;
            bitTotal += (int)floor((1.0 - w) * endCountD + midCountF * w + 0.5);
        }
    }

    // + 2 for the two polar caps; the buffer is neither tested nor cleared.
    int const bitCount = bitTotal + 2;
    m_ExteriorBitCount = bitCount;
    NebulaExteriorBit* const bits =
        static_cast<NebulaExteriorBit*>(operator new((unsigned)bitCount << 5));
    m_ExteriorBits = bits;

    // Per bit: a random radius, the axis sin/cos of a random angle and 0, a weighted random
    // shape.

    for (int i = 0; i < m_ExteriorBitCount; ++i)
    {
        NebulaExteriorBit* const bit = &bits[i];
        float const radiusLo = m_BitRadiusMin;
        float const radiusHi = m_BitRadiusMax;
        int const rRadius = rand();
        bit->radius = (float)(
            ((double)rRadius * 3.0517578125e-05f *
                 ((double)radiusHi - radiusLo) +
             radiusLo) *
            scale);
        // 2pi is double 0x005c97f8.
        int const rAngle = rand();
        double const angle =
            (double)rAngle * 3.0517578125e-05f * 6.2831854820251465;
        bit->axis.x = (float)sin(angle);
        bit->axis.y = (float)cos(angle);
        bit->axis.z = 0.0f;
        // The weights accumulate on the FPU. No match leaves +0x10 as it was.
        int const rPick = rand();
        float const pick = (float)((double)rPick * 3.0517578125e-05f);
        int const weightCount = m_ExteriorShapeCount;
        double running = 0.0f;
        for (int j = 0; j < weightCount; ++j)
        {
            running += m_ExteriorShapeWeights[j];
            if (pick < running)
            {
                bit->shape = m_ExteriorShapes[j];
                break;
            }
        }
    }

    // The latitude rings. The phase carries over between slices.
    NebulaExteriorBit* bit = bits;
    float phase = 0.0f;
    for (int slice = 0; slice < this->m_PlaneSlices; ++slice)
    {
        int const slices = this->m_PlaneSlices;
        int sliceBits;
        if (slices == 1)
        {
            sliceBits = midCount;
        }
        else
        {
            // Past the middle the phase becomes pi (0x005c8a5c) / SliceBits, no zero test.
            float const t = (float)slice;
            double w;
            if (t > mid)
                w = 1.0f - ((double)t - mid) / mid;
            else
                w = (double)t / mid;
            sliceBits = (int)(
                floor((1.0 - w) * endCount + (double)midCount * w + 0.5));
            if (t > mid)
                phase = (float)(3.1415927f / (double)sliceBits);
        }

        double const lat =
            acos(((((double)slice + 1.0f) / ((double)slices + 1.0f)) *
                      2.0 -
                  1.0f) *
                 m_EquatorBias);

        if (sliceBits <= 0)
            continue;

        // cos(Lat) is stored as float, sin(Lat) stays double.
        double const bitsD = sliceBits;
        float const cosLat = (float)cos(lat);
        double const sinLat = sin(lat);
        float const pointY = zonePos.y + cosLat;
        for (int bitIndex = 0; bitIndex < sliceBits; ++bitIndex)
        {
            // x is kept unrounded for the point; the offset is overwritten by the projection.
            bit->offset.y = cosLat;
            double const angle =
                (double)bitIndex * 6.2831854820251465 / bitsD + phase;
            double const dirX = cos(angle) * sinLat;
            bit->offset.x = (float)dirX;
            float const dirZ = (float)(sin(angle) * sinLat);
            bit->offset.z = dirZ;
            Vector point;
            point.x = (float)(zonePos.x + dirX);
            point.y = pointY;
            point.z = zonePos.z + dirZ;
            NebulaBitProject(m_Zone, point, zonePos, bit);
            double const len = sqrt(((double)bit->offset.z * bit->offset.z +
                                     (double)bit->offset.y * bit->offset.y) +
                                    (double)bit->offset.x * bit->offset.x);
            BitShrink(bit, len);
            ++bit;
        }
    }

    // The +Y cap; same length order.
    Vector point;
    point.x = zonePos.x;
    point.y = zonePos.y + 1.0f;
    point.z = zonePos.z;
    NebulaBitProject(m_Zone, point, zonePos, bit);
    double const topLen = sqrt(((double)bit->offset.z * bit->offset.z +
                                (double)bit->offset.y * bit->offset.y) +
                               (double)bit->offset.x * bit->offset.x);
    BitShrink(bit, topLen);
    ++bit;

    // The -Y cap; this length sums (x^2 + y^2) + z^2.
    point.y = zonePos.y - 1.0f;
    NebulaBitProject(m_Zone, point, zonePos, bit);
    double const bottomLen = sqrt(((double)bit->offset.x * bit->offset.x +
                                   (double)bit->offset.y * bit->offset.y) +
                                  (double)bit->offset.z * bit->offset.z);
    BitShrink(bit, bottomLen);
}

void CNebulaEffect::Update(CSpaceCamera* camera, float dt)
{
    // LAB_00506f20 — vtable +0x08.
    m_FrameDelta = dt;

    // After a (re)load (+0x4c), +0x2b4 = the largest clouds reach. Retail inlines
    // NebulaExclusionZoneMgr::set_max_distance (Common .text:06242b70).
    if (m_ReachPending != 0)
    {
        m_MaxCloudsReach = 0.0f;
        NebulaCloudsListNode* const sentinel = this->m_Clouds.sentinel;
        for (NebulaCloudsListNode* n = sentinel->next; n != sentinel; n = n->next)
        {
            NebulaClouds const* const clouds = n->clouds;
            double const reach =
                (double)clouds->m_MaxDistance * 0.5f + clouds->m_PuffRadius;
            if (reach > m_MaxCloudsReach)
                m_MaxCloudsReach = (float)reach;
        }
        if (m_ExclusionMgr != nullptr)
            m_ExclusionMgr->SetMaxDistance(m_MaxCloudsReach);
        m_ReachPending = 0;
    }

    ICamera* const cam = camera;
    const Vector* const camPosPtr = cam->GetPosition();
    Vector camPos;
    camPos = *camPosPtr;
    // The camera's cut flag, byte +0xbc of the camera object (CSpaceCamera::m_Cut, raised by
    // FUN_0054bd50 when the view jumps); retail reads it raw.
    unsigned char const cameraCut = camera->m_Cut;

    // Not yet fully inside (>= and unordered skip): re-orient the exterior bits when the +0x58
    // timer is above 1.0 or the camera cut, then restart that timer.
    if (m_InsideFade < 1.0)
    {
        if (m_ExteriorOrientTimer > 1.0f || cameraCut != 0)
        {
            OrientExteriorBits(camPos.x, camPos.y, camPos.z);
            m_ExteriorOrientTimer = 0.0f;
        }
    }

    // Partly inside: the exclusion manager is sorted around the camera on a camera cut, or
    // when +0x50 is above 0.25 and +0x58 is not zero (only an ordered equal skips).
    if (m_InsideFade > 0.0)
    {
        bool sort = cameraCut != 0;
        if (!sort)
            sort = m_InsideFade > 0.0 && m_ExclusionSortTimer > 0.25f &&
                    !(m_ExteriorOrientTimer == 0.0f);
        if (sort && m_ExclusionMgr != nullptr)
            m_ExclusionMgr->Sort(&camPos);
    }

    // Depth into the zone: D = |camera - zone| minus the surface distance along that
    // direction, positive outside. GetRadius is called and its result dropped. <= and
    // unordered divide.
    Universe::IZone const* const zone = this->m_Zone;
    Vector const& zonePos = zone->GetPos();
    Vector dir;
    dir.x = camPos.x - zonePos.x;
    dir.y = camPos.y - zonePos.y;
    dir.z = camPos.z - zonePos.z;
    (void)zone->GetRadius();
    float const len = (float)sqrt((double)dir.y * dir.y +
                                              (double)dir.z * dir.z +
                                              (double)dir.x * dir.x);
    float const fogSpan = m_FogDistance + m_FogNear;
    double const invLen = 1.0 / len;
    dir.x = (float)(dir.x * invLen);
    dir.y = (float)(dir.y * invLen);
    dir.z = (float)(dir.z * invLen);
    float const depth = (float)((double)len - zone->GetRadiusAlong(dir));
    if (depth > 0.0f)
        m_InsideFade = 0.0f;
    else
    {
        double const inside = -(double)depth;
        if (inside > fogSpan)
            m_InsideFade = 1.0f;
        else
            m_InsideFade = (float)(inside / fogSpan);
    }

    if (m_InsideFade > 0.0)
    {
        m_FogEnd = m_FogDistance + m_FogNear;
        m_FogStart = m_FogNear;

        // The current exclusion zone (+0x24) is dropped when the camera's immersion falls below
        // 1e-4 (>= and unordered keep it); +0x28 keeps that immersion.
        Exclusion::NebulaExclusionZone** const exclSlot = &m_ActiveExclusionZone;
        if (*exclSlot != nullptr)
        {
            float const immersion = (*exclSlot)->m_ZonePtr->GetImmersion(camPos);
            m_ExclusionImmersion = immersion;
            if (immersion < 9.999999747378752e-05f) // DAT_005db098
            {
                *exclSlot = nullptr;
                m_ExclusionImmersion = 0.0f;
                m_HasExclusionShell = 0;
                m_ActiveExclusionShell = nullptr;
            }
        }

        // With none, ask the manager straight into +0x24/+0x28 (its bool is ignored); a zone
        // found there looks its shell up in the +0x38 map.
        if (*exclSlot == nullptr && m_ExclusionMgr != nullptr)
        {
            m_ExclusionMgr->IsInExclusionZone(
                camPos, exclSlot, &m_ExclusionImmersion, true);
            if (*exclSlot != nullptr)
            {
                unsigned const key = (*exclSlot)->m_ZoneShellName.m_ID;
                NebulaZoneShellMap& shells = m_ZoneShells;
                NebulaZoneShellMap::iterator const found = NebulaFindZoneShell(shells, key);
                if (found != shells.end())
                {
                    m_HasExclusionShell = 1;
                    m_ActiveExclusionShell = found->second;
                }
            }
        }

        // Inside a zone whose fog_far is beyond the near value, the far distance blends toward
        // it by the immersion.
        Exclusion::NebulaExclusionZone* const excl = *exclSlot;
        if (excl != nullptr && m_ExclusionImmersion > 0.0f)
        {
            float const fogFar = excl->m_FogFar;
            if (fogFar > m_FogStart)
            {
                float const f = m_ExclusionImmersion;
                m_FogEnd = (float)(
                    (1.0f - (double)f) * m_FogEnd +
                    (double)fogFar * f);
            }
        }
    }
    else
    {
        // Outside, the fog range follows the depth; an enabled ambient light is switched off
        // (GameLight vt+0x08, FUN_005376f0).
        double const nearValue = (double)depth + m_FogNear;
        m_FogStart = (float)nearValue;
        m_FogEnd = (float)(nearValue + m_FogDistance);
        CGameLight* const light = m_DynamicLight;
        if (light != nullptr && (light->m_Flags & LIGHT_FLAG_ENABLED) != 0)
            GameLightVirtualDisable(light);
    }

    // Within 300 of the surface (>= and unordered skip).
    if (depth < 300.0)
    {
        NebulaCloudsListNode* const cloudSent = this->m_Clouds.sentinel;
        for (NebulaCloudsListNode* n = cloudSent->next; n != cloudSent; n = n->next)
            n->clouds->Update(camera, dt, m_InsideFade, m_ExclusionMgr);

    }

    // Fully inside (< and unordered skip).
    if (m_InsideFade >= 1.0f)
    {
        Vector const camCopy = {camPos.x, camPos.y, camPos.z};
        AmbientTick(&camCopy);
    }

    m_ExteriorOrientTimer = dt + m_ExteriorOrientTimer;
    m_ExclusionSortTimer = dt + m_ExclusionSortTimer;
    m_ExteriorSortTimer = dt + m_ExteriorSortTimer;
}

namespace
{
    // FUN_00507e70: fast inverse square root, one Newton step, returned on the FPU.
    // FUN_005074e0 also inlines the same sequence twice.
    double NebulaInvSqrt(float x)
    {
        int xBits = BitCast<int>(x);
        int const yBits = 0x5f3759df - (xBits >> 1);
        float y = BitCast<float>(yBits);
        return (1.5f - (double)y * y * x * 0.5f) * y;
    }

    // FUN_00507ea0 (thiscall on the vector).
    void NebulaScaleVec3(Vector* v, float s)
    {
        v->x = s * v->x;
        v->y = s * v->y;
        v->z = s * v->z;
    }

    // The FUN_005074e0 fog-sheet edge: normalize, then scale to the zone's reach * 1.15f
    // (Vec3Length is FUN_00410190); both factors on the FPU.
    void NebulaSheetEdge(Universe::IZone* zone, Vector* edge)
    {
        float const lenSq = (float)(
            ((double)edge->x * edge->x + (double)edge->z * edge->z) +
            (double)edge->y * edge->y);
        double const inv = NebulaInvSqrt(lenSq);
        edge->x = (float)(edge->x * inv);
        edge->y = (float)(edge->y * inv);
        edge->z = (float)(edge->z * inv);
        Vector dir;
        dir = *edge;
        float const reach = zone->GetRadiusAlong(dir) * 1.15f;
        double const scale = reach / Vec3Length(edge);
        edge->x = (float)(edge->x * scale);
        edge->y = (float)(edge->y * scale);
        edge->z = (float)(edge->z * scale);
    }
}

void CNebulaEffect::DrawFillSheets(float camX, float camY, float camZ)
{
    // FUN_005074e0: two crossing fog sheets through the zone, textured with the fill shape
    // (+0x5c). Only +0x5c is tested; the arguments are the camera position.

    TexShape* const shape = m_FillShape;
    if (shape == nullptr)
        return;

    Universe::IZone* const zone = this->m_Zone;
    Vector const size = zone->GetSize();
    Vector const zonePos = zone->GetPos();
    Matrix const orient = zone->GetOrientation();
    Vector col0 = {orient.e[0][0], orient.e[1][0], orient.e[2][0]};
    Vector col1 = {orient.e[0][1], orient.e[1][1], orient.e[2][1]};
    Vector col2 = {orient.e[0][2], orient.e[1][2], orient.e[2][2]};

    // The longer of columns 0 / 2 is axis A; the other is B, used only for the second sheet's
    // fade.
    Vector axisA;
    Vector axisB;
    float extA;
    if (size.x > size.z)
    {
        axisA = col0;
        extA = size.x;
        axisB = col2;
    }
    else
    {
        axisA = col2;
        extA = size.z;
        axisB = col0;
    }

    Vector look;
    look.x = camX - zonePos.x;
    look.y = camY - zonePos.y;
    look.z = camZ - zonePos.z;
    float const lookLenSq = (float)(
        ((double)look.y * look.y + (double)look.x * look.x) +
        (double)look.z * look.z);
    double const lookInv = NebulaInvSqrt(lookLenSq);
    look.x = (float)(look.x * lookInv);
    look.y = (float)(look.y * lookInv);
    look.z = (float)(look.z * lookInv);

    // The upper clamp tests the unrounded value, the lower one the stored float.
    double const dotA = fabs(((double)axisA.y * look.y +
                              (double)axisA.x * look.x) +
                             (double)axisA.z * look.z);
    double const faceARaw = ((1.0 - dotA) - (double)0.0001f) * 204.08163f;
    float faceA = (float)faceARaw;
    if (faceARaw > 1.0)
        faceA = 1.0f;
    else if (faceA < 0.0)
        faceA = 0.0f;

    Vector edgeA;
    edgeA.x = (float)((double)axisA.z * look.y -
                                  (double)look.z * axisA.y);
    edgeA.y = (float)((double)look.z * axisA.x -
                                  (double)axisA.z * look.x);
    edgeA.z = (float)((double)axisA.y * look.x -
                                  (double)look.y * axisA.x);
    NebulaSheetEdge(zone, &edgeA);

    double const axisScale = (double)extA * 1.15f;
    axisA.x = (float)(axisA.x * axisScale);
    axisA.y = (float)(axisA.y * axisScale);
    axisA.z = (float)(axisA.z * axisScale);

    // FaceB from column 1, the same two clamps.
    double const dotY = fabs(((double)col1.y * look.y +
                              (double)col1.x * look.x) +
                             (double)col1.z * look.z);
    double const faceBRaw = ((1.0 - dotY) - (double)0.2f) * 5.0f;
    float faceB = (float)faceBRaw;
    if (faceBRaw > 1.0)
        faceB = 1.0f;
    else if (faceB < 0.0)
        faceB = 0.0f;
    // Refined by axis B; the unrounded value is clamped at 0.
    if (faceB > 0.0)
    {
        double const dotB = fabs(((double)axisB.y * look.y +
                                  (double)axisB.x * look.x) +
                                 (double)axisB.z * look.z);
        double const refined = ((1.0 - dotB) - (double)0.2f) * faceB * 5.0f;
        faceB = (float)refined;
        if (refined < 0.0)
            faceB = 0.0f;
    }

    Vector edgeB;
    edgeB.x = (float)((double)col1.z * look.y -
                                  (double)col1.y * look.z);
    edgeB.y = (float)((double)look.z * col1.x -
                                  (double)col1.z * look.x);
    edgeB.z = (float)((double)col1.y * look.x -
                                  (double)look.y * col1.x);
    NebulaSheetEdge(zone, &edgeB);
    NebulaScaleVec3(&col1, size.y * 1.15f);

    Win3DDisable(WIN3D_LIGHTING_CAP);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DSetDepthWrite(0);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DEnable(WIN3D_BLEND);
    Win3DBindTexture(shape->GetGPUHandle(0));
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    Win3DBegin(WIN3D_QUADS);

    ColorRGB const* const fog = &m_FogColor;
    Vector v;
    Vector t;

    // Sheet A.
    if (faceA > 0.0)
    {
        Win3DColor4f(fog->r, fog->g, fog->b, faceA);
        Win3DTexCoord2f(shape->m_U0, shape->m_V0);
        t.x = zonePos.x + edgeA.x;
        t.y = zonePos.y + edgeA.y;
        t.z = zonePos.z + edgeA.z;
        Win3DVertex3f(t.x - axisA.x, t.y - axisA.y, t.z - axisA.z);
        Win3DTexCoord2f(shape->m_U1, shape->m_V0);
        Win3DVertex3f(t.x + axisA.x, t.y + axisA.y, t.z + axisA.z);
        Win3DTexCoord2f(shape->m_U1, shape->m_V1);
        t.x = zonePos.x - edgeA.x;
        t.y = zonePos.y - edgeA.y;
        t.z = zonePos.z - edgeA.z;
        Win3DVertex3f(t.x + axisA.x, t.y + axisA.y, t.z + axisA.z);
        Win3DTexCoord2f(shape->m_U0, shape->m_V1);
        Win3DVertex3f(t.x - axisA.x, t.y - axisA.y, t.z - axisA.z);
    }

    // Sheet B. The last corner keeps x and y on the FPU across both subtractions; its z is
    // rounded in between.
    if (faceB > 0.0)
    {
        Win3DColor4f(fog->r, fog->g, fog->b, faceB);
        Win3DTexCoord2f(shape->m_U0, shape->m_V0);
        t.x = zonePos.x + edgeB.x;
        t.y = edgeB.y + zonePos.y;
        t.z = edgeB.z + zonePos.z;
        Win3DVertex3f(t.x - col1.x, t.y - col1.y, t.z - col1.z);
        Win3DTexCoord2f(shape->m_U1, shape->m_V0);
        Win3DVertex3f(t.x + col1.x, t.y + col1.y, t.z + col1.z);
        Win3DTexCoord2f(shape->m_U1, shape->m_V1);
        t.x = zonePos.x - edgeB.x;
        t.y = zonePos.y - edgeB.y;
        t.z = zonePos.z - edgeB.z;
        v.x = t.x + col1.x;
        v.y = t.y + col1.y;
        v.z = t.z + col1.z;
        Win3DVertex3f(v.x, v.y, v.z);
        Win3DTexCoord2f(shape->m_U0, shape->m_V1);
        v.x = (float)(
            ((double)zonePos.x - edgeB.x) - (double)col1.x);
        v.y = (float)(
            ((double)zonePos.y - edgeB.y) - (double)col1.y);
        v.z = (zonePos.z - edgeB.z) - col1.z;
        Win3DVertex3f(v.x, v.y, v.z);
    }

    // Lighting is left off.
    Win3DEnd();
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(1);
    Win3DDisable(WIN3D_BLEND);
    Win3DEnable(WIN3D_CULL_FACE);
}

void CNebulaEffect::DrawExteriorBits(CSpaceCamera* camera)
{
    // FUN_00507ed0 — the exterior bit billboards. Nothing once +0x294 is not below 1.0
    // (unordered also exits).
    if (m_ExteriorBitCount <= 0)
        return;
    if (!(m_InsideFade < 1.0))
        return;

    ICamera* const cam = camera;
    Transform view;
    memcpy(&view, cam->GetOrientation(), sizeof(view));
    Vector const camPos = { view.translation.x, view.translation.y, view.translation.z };
    Vector const zonePos = m_Zone->GetPos();

    // Zone sphere in view space; a ClassifySphere result below 3 draws nothing.
    {
        Vector zoneWorld;
        zoneWorld = zonePos;
        Vector zoneView = {};
        AcquireNebulaMath()->InverseTransform(zoneView, view, zoneWorld);
        float const center[3] = { zoneView.x, zoneView.y, zoneView.z };
        float const zoneRadius = m_Zone->GetRadius();
        if ((unsigned short)cam->ClassifySphere(reinterpret_cast<const Vector*>(center), zoneRadius) < SPHERE_STRADDLING)
            return;
    }

    // Back-to-front bubble sort while +0x54 is above 1.15f, by squared distance to the camera.
    // A pair swaps only when the later one is farther by more than 10. The previous distance
    // is cached only right after a swap -- the swapped-down record keeps its value; a pair left
    // alone inside the 10 band keeps the flag as it was (retail quirk, kept). +0x54 is zeroed
    // after the sort, including when there is only one bit.
    if (m_ExteriorSortTimer > 1.15f)
    {
        int swapped = 0;
        do
        {
            swapped = 0;
            if (m_ExteriorBitCount <= 1)
                break;
            bool prevCached = false;
            double prevDistSq = 0.0;
            for (int i = 1; i < m_ExteriorBitCount; ++i)
            {
                NebulaExteriorBit* const prev = &m_ExteriorBits[i - 1];
                NebulaExteriorBit* const cur = &m_ExteriorBits[i];
                if (!prevCached)
                {
                    float const dx = (zonePos.x + prev->offset.x) - camPos.x;
                    float const dy = (zonePos.y + prev->offset.y) - camPos.y;
                    float const dz = (zonePos.z + prev->offset.z) - camPos.z;
                    prevDistSq = (double)dx * dx + (double)dy * dy +
                                 (double)dz * dz;
                }
                float const cx = (zonePos.x + cur->offset.x) - camPos.x;
                float const cy = (zonePos.y + cur->offset.y) - camPos.y;
                float const cz = (zonePos.z + cur->offset.z) - camPos.z;
                double const curDistSq = (double)cx * cx +
                                         (double)cy * cy +
                                         (double)cz * cz;
                if (!(prevDistSq < curDistSq))
                {
                    prevCached = false;
                    continue;
                }
                if (!(fabs(prevDistSq - curDistSq) > 10.0))
                    continue;
                ++swapped;
                NebulaExteriorBit const tmp = *prev;
                *prev = *cur;
                *cur = tmp;

                prevCached = true;
            }
        } while (swapped > 0);
        m_ExteriorSortTimer = 0.0f;
    }

    Win3DDisable(WIN3D_LIGHTING_CAP);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DSetDepthWrite(0);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DEnable(WIN3D_BLEND);
    Win3DApplyCamera(cam);
    // The first shape (+0x60) is bound for every bit.
    TexShape* const boundShape = m_ExteriorShapes[0];
    Win3DBindTexture(boundShape->GetGPUHandle(0));
    // The shape's alpha cache (+0x04) is probed while negative (FUN_00552420 inline): format
    // ids 10..14 have alpha, any other id takes its descriptor's +0x48 byte.
    if (boundShape->m_AlphaCache < 0)
    {
        int format = PixelFormatFromD3D(0);
        DALib::g_TextureLib->GetGroupPixelFormat(boundShape->m_Texture, nullptr, &format);
        unsigned char hasAlpha = 1;
        if (format < 10 || format > 14)
            hasAlpha = (unsigned char)(PixelFormatGetDesc(format)->hasAlpha & 0xff);
        boundShape->m_AlphaCache = hasAlpha;
    }
    // Also picks the colour call per bit below.
    bool const hasAlpha = boundShape->m_AlphaCache != 0;
    if (hasAlpha)
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    else
        Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_ONE);

    // No null test on the Pipeline.
    int savedRs18 = 0;
    DALib::g_Pipeline->GetRenderState(D3DRS_ALPHAREF, &savedRs18);
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHAREF, 4);

    // Base alpha +0xb8, faded out over the second half of +0x294.
    float const fade = m_InsideFade;
    float baseAlpha = m_BitAlpha;
    if (fade > 0.5f)
        baseAlpha = (float)((1.0 - (((double)fade - 0.5) +
                                               ((double)fade - 0.5))) * baseAlpha);

    // Edge fade: a +0x294 above zero (or unordered) gives 0; only a non-positive one gets the
    // span ramp (below 7000 -> 0, from 10000 up -> 1, linear in between).
    float edgeFade = 1.0f;
    if (!(fade <= 0.0f))
        edgeFade = 0.0f;
    else
    {
        float const span = m_FogStart - m_FogNear;
        if (span < 7000.0f)
            edgeFade = 0.0f;
        else if (span < 10000.0f)
            edgeFade = (float)(1.0 - (10000.0f - span) * 0.00033333333f);
    }

    Win3DBegin(WIN3D_QUADS);

    Vector toCam = { camPos.x - zonePos.x, camPos.y - zonePos.y, camPos.z - zonePos.z };
    {
        float const invLen =
            1.0f / sqrtf(toCam.x * toCam.x + toCam.z * toCam.z + toCam.y * toCam.y);
        toCam.x *= invLen;
        toCam.y *= invLen;
        toCam.z *= invLen;
    }

    // The count is re-read per iteration.
    NebulaExteriorBit* bit = m_ExteriorBits;
    for (int i = 0; i < m_ExteriorBitCount; ++i, ++bit)
    {
        float a = baseAlpha;

        float const p[3] = {zonePos.x + bit->offset.x, zonePos.y + bit->offset.y,
                            zonePos.z + bit->offset.z};
        float const v[3] = { p[0] - camPos.x, p[1] - camPos.y, p[2] - camPos.z };

        // A point on or behind the eye plane is skipped.
        Vector pWorld;
        pWorld = {p[0], p[1], p[2]};
        Vector pView = {};
        AcquireNebulaMath()->InverseTransform(pView, view, pWorld);
        float const depth = -pView.z;
        if (depth <= 0.0f)
            continue;

        // Facing fade. Dot uses the bit's offset from the zone centre, not its axis.

        int const mode = m_CullBackBits;
        if (mode != 0 || edgeFade < 1.0f)
        {
            float const sx = bit->offset.x;
            float const sy = bit->offset.y;
            float const sz = bit->offset.z;
            float const inv = 1.0f / sqrtf(sx * sx + sz * sz + sy * sy);
            float const dot = toCam.x * (sx * inv) + toCam.z * (sz * inv) + toCam.y * (sy * inv);
            if (mode == 0)
            {
                if (dot < 0.1f)
                    a = edgeFade * baseAlpha;
            }
            else
            {
                if (dot < 0.0f)
                    continue;
                if (dot < 0.05)
                    a = (float)(dot * baseAlpha * 20.0);
            }
        }

        // Q = V x axis and H = Q x V, each scaled to the radius.
        float const r = bit->radius;
        Vector const* const axis = &bit->axis;
        float qx = v[1] * axis->z - v[2] * axis->y;
        float qy = v[2] * axis->x - v[0] * axis->z;
        float qz = v[0] * axis->y - v[1] * axis->x;
        float const qScale = r / sqrtf(qx * qx + qz * qz + qy * qy);
        qx *= qScale;
        qy *= qScale;
        qz *= qScale;
        float hx = qy * v[2] - qz * v[1];
        float hy = qz * v[0] - v[2] * qx;
        float hz = v[1] * qx - qy * v[0];
        float const hScale = r / sqrtf(hz * hz + hy * hy + hx * hx);
        hx *= hScale;
        hy *= hScale;
        hz *= hScale;

        if (depth < r)
            a = (depth / r) * a;
        if (a < 0.01)
            continue;

        // The additive path premultiplies the colour.
        float const cr = m_ExteriorColor.r;
        float const cg = m_ExteriorColor.g;
        float const cb = m_ExteriorColor.b;
        if (hasAlpha)
            Win3DColor4f(cr, cg, cb, a);
        else
            Win3DColor3f(cr * a, cg * a, cb * a);

        TexShape const* const shape = bit->shape;

        Win3DTexCoord2f(shape->m_U0, shape->m_V0);
        Win3DVertex3f((p[0] + qx) + hx, (p[1] + qy) + hy, (p[2] + qz) + hz);
        Win3DTexCoord2f(shape->m_U1, shape->m_V0);
        Win3DVertex3f((p[0] + qx) - hx, (p[1] + qy) - hy, (p[2] + qz) - hz);
        Win3DTexCoord2f(shape->m_U1, shape->m_V1);
        Win3DVertex3f((p[0] - qx) - hx, (p[1] - qy) - hy, (p[2] - qz) - hz);
        Win3DTexCoord2f(shape->m_U0, shape->m_V1);
        Win3DVertex3f((p[0] - qx) + hx, (p[1] - qy) + hy, (p[2] - qz) + hz);
    }

    Win3DEnd();
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHAREF, savedRs18);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(1);
    Win3DDisable(WIN3D_BLEND);
    Win3DEnable(WIN3D_CULL_FACE);

    // The effect at +0xec (the companion's, released by Shutdown).
    CEffectBase* const effect = m_Companion.effect;
    if (effect != nullptr)
    {
        effect->SetIntensity((float)(1.0 - m_InsideFade));
    }
}

void CNebulaEffect::Shutdown()
{
    // FUN_00506cc0
    if (m_FlagLoaded == 0)
        return;

    m_ExteriorShapeCount = 0;

    if (m_ExteriorBits != nullptr)
        operator delete(m_ExteriorBits);

    m_ExteriorBits = nullptr;
    m_ExteriorBitCount = 0;

    // Every Clouds is destroyed, then the list is cleared (FUN_00535980).
    NebulaCloudsListNode* const sentinel = m_Clouds.sentinel;
    NebulaCloudsListNode* n = sentinel->next;
    while (n != sentinel)
    {
        if (n->clouds != nullptr)
            LocalNebulaCloudsDestroy(n->clouds, 1);
        n = n->next;
    }
    n = sentinel->next;
    while (n != sentinel)
    {
        NebulaCloudsListNode* const next = n->next;
        n->prev->next = n->next;
        n->next->prev = n->prev;
        operator delete(n);
        --m_Clouds.count;
        n = next;
    }

    if (m_ExclusionMgr != nullptr)
    {
        delete m_ExclusionMgr;
        m_ExclusionMgr = nullptr;
    }

    {
        NebulaZoneShellMap& shells = m_ZoneShells;
        for (NebulaZoneShellMap::iterator it = shells.begin(); it != shells.end(); ++it)
        {
            NebulaZoneShell* const shell = it->second;
            if (shell != nullptr)
            {
                NebulaZoneShellDestroy(shell);
                delete shell;
            }
        }
        shells.clear();
    }

    LightningDisable(&m_Lightning);

    // The effect / sound / light companion at +0xe4 is stopped (FUN_004fcef0 prelude inlined)
    // and released (FUN_00502d90 inlined). Nothing in Nebula.cpp ever fills it.
    CliEffectCompanionArmStop(&m_Companion);
    CliEffectCompanionClear(&m_Companion);

    // +0x270 is NOT cleared -- only a later Load with a positive period rewrites it.
    CGameLight* const ambient = m_DynamicLight;
    if (ambient != nullptr)
    {
        if ((ambient->m_Flags & LIGHT_FLAG_ENABLED) != 0)
            GameLightVirtualDisable(ambient);
        m_DynamicLight->Release();
    }

    m_Shapes.Clear();
    m_Zone = nullptr;
    m_FlagLoaded = 0;
}

CNebulaEffect::~CNebulaEffect()
{
    // FUN_00504cf0
    CNebulaEffect::Shutdown();

    // ~lightning (+0x100) is FUN_005526d0.
    LightningDisable(&m_Lightning);

    // Clouds, companion, zone-shell map and ShapeDB unwind in reverse member order.
}

void NebulaDestruct(CNebulaEffect* nebula)
{
    nebula->CNebulaEffect::~CNebulaEffect();
}
