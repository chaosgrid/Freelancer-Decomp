// Space dust: the particle effects that follow the camera, their static init, per-frame update
// and zone switching.
//
// The state is declared in SpaceDust.h.
//
// Retail: freelancer.exe, Client\Space\SpaceDust.cpp (0x0054bda0..0x0054c361).

#include "SpaceDust.h"

#include "Space/Effects/EffectTypeBucket.h"
#include "Core/GameOptions.h"
#include "Space/Effects/ParticleEffect.h"
#include "Core/PerfOptions.h"
#include "Common/Graphics/OpenGL.h"      // Win3DIdentityRotation3X3 (FUN_004215b0)
#include "Common/Graphics/VisEffectArch.h"

#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "X86Math/X86Math.h"

// Helpers local to this file.
namespace
{
    char const g_SpaceDustCppPath[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\SpaceDust.cpp";

    // Retail constants.
    float const DUST_DETAIL_THRESHOLD = 0.75f;           // DAT_005c8930
    float const DUST_INTENSITY_PER_PARTICLE = 0.002f;     // DAT_005d3e94
    float const ONE_F = 1.0f;                           // DAT_005c75dc
    double const FADE_CUTOFF = 1e-5;                    // DAT_005c75f0
    double const ONE_D = 1.0;                           // DAT_005c89b8
    double const SYSTEM_DUST_INTENSITY_SCALE = 0.002;     // DAT_005e08f8
    int const DEFAULT_ZONE_DUST_PARTICLES = 0x32;
    unsigned const PROP_DUST_ZONE_MASK = Universe::ZONE_PROP_SPACEDUST;

    // DAT_00614084 (.data, read only by FUN_0054beb0): the dust frame sits this far along the
    // camera's Z axis.
    int const SPACE_DUST_OFFSET_Z = -60;

    CacheString MakeClearedCacheString()
    {
        CacheString result;
        result.Clear();
        return result;
    }

    // LAB_0054bda0 / LAB_0054bdb0 -- static init: CacheString::clear on each name.
    CacheString g_SystemDust = MakeClearedCacheString(); // DAT_00679794
    CacheString g_ZoneDust = MakeClearedCacheString();   // DAT_00679790

    CI3DMathEngine* g_SpaceDustMath = nullptr; // DAT_006797a4 -- FUN_0054c320's lazy engine

    int g_SystemDustAtFullDetail = 0;         // DAT_006797a8 (0x50 after [Dust])
    int g_SystemDustAtZeroDetail = 0;         // DAT_006797ac (0x1e after [Dust])
    int g_ZoneDustParticles = 0;              // DAT_006797b0
    int g_FadingDustParticles = 0;            // DAT_006797b4
    CParticleEffect* g_SystemDustEffect = nullptr; // DAT_006797b8
    CParticleEffect* g_ZoneDustEffect = nullptr;   // DAT_006797bc
    CParticleEffect* g_FadingDustEffect = nullptr; // DAT_006797c0 -- previous zone's, fading

    // ParticleEffect vtable slots called here (PTR_FUN_005d9ad4): +0x00 Start, +0x04 the
    // death arm (LAB_004f84d0), +0x0c SetIntensity (LAB_004f8c20). Retail calls them
    // virtually; so does the port.

    // FUN_0054bdc0
    void ReleaseDustEffect(CParticleEffect** slot)
    {
        if (*slot != nullptr)
        {
            (*slot)->Kill();
            (*slot)->Release(); // FUN_004f7a90
            *slot = nullptr;
        }
    }

    // FUN_0054c320 (thiscall on the camera transform): Out = CamXform * Offset through the
    // file's own lazily acquired 3DMathEngine.
    void ComposeDustXform(Transform const* camXform, Transform* out, Transform const* offset)
    {
        if (g_SpaceDustMath == nullptr)
            g_SpaceDustMath = Acquire3DMathEngine();
        Transform local;
        g_SpaceDustMath->MulTransform(local, *camXform, *offset);
        *out = local;
    }

    // Inlined twice in FUN_0054beb0: allocate, then start it on the archetype named Name, or
    // FDUMP.
    void CreateDustEffect(CParticleEffect** slot, char const* name)
    {
        *slot = ParticleEffectCreate();
        unsigned const nicknameID = CreateID(name);
        EffectArch* const arch = FindEffectArch(&nicknameID);
        if (arch != nullptr)
        {
            (*slot)->Start(arch);
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: no archetype found for effect named \"%s\" in space dust",
                  g_SpaceDustCppPath, 0x49, name);
        }
    }

    // Inlined three times in FUN_0054beb0: place the effect on the dust frame, set its
    // intensity, mark it (+0x08 |= 1) and link it (FUN_004f7af0).
    void PlaceDustEffect(CParticleEffect* effect, Transform const& dustXform, float intensity)
    {
        effect->m_LocalXform = dustXform;
        effect->SetIntensity(intensity);
        effect->m_EffectFlags = (unsigned char)(effect->m_EffectFlags | 1);
        effect->LinkToTypeList();
    }
} // namespace

void SpaceDustSetSystemDust(CacheString const* dust)
{
    // FUN_0054bde0
    g_SystemDust.m_Value = dust->m_Value;
    g_SystemDustAtFullDetail = 0x50;
    g_SystemDustAtZeroDetail = 0x1e;
    g_ZoneDust.Clear();
    g_ZoneDustParticles = 0;
    g_FadingDustParticles = 0;
}

void SpaceDustShutdown()
{
    // FUN_0054be20 -- the same release sequence as FUN_0054bdc0, inlined.
    ReleaseDustEffect(&g_FadingDustEffect);
    ReleaseDustEffect(&g_ZoneDustEffect);
    g_ZoneDust.Clear();
    g_ZoneDustParticles = 0;
    g_FadingDustParticles = 0;
    ReleaseDustEffect(&g_SystemDustEffect);
    g_SystemDust.Clear();
    g_SystemDustAtFullDetail = 0;
}

void SpaceDustUpdate(Universe::ISystem const* system, ICamera* camera)
{
    // FUN_0054beb0

    // Background option off -- drop every dust effect (no early return).
    if (GetGameOption(GAME_OPT_BACKGROUND_GROUP) == 0 &&
        (g_SystemDustEffect != nullptr || g_ZoneDustEffect != nullptr ||
         g_FadingDustEffect != nullptr))
    {
        ReleaseDustEffect(&g_FadingDustEffect);
        ReleaseDustEffect(&g_ZoneDustEffect);
        g_ZoneDust.Clear();
        g_ZoneDustParticles = 0;
        g_FadingDustParticles = 0;
        ReleaseDustEffect(&g_SystemDustEffect);
    }

    Transform offset;
    Win3DIdentityRotation3X3(&offset.rotation); // FUN_004215b0
    offset.translation = {0.0f, 0.0f, (float)SPACE_DUST_OFFSET_Z};
    Transform const* const camXform =
        reinterpret_cast<Transform const*>(camera->GetOrientation());
    Transform dustXform;
    ComposeDustXform(camXform, &dustXform, &offset);
    Vector const& dustPos = dustXform.translation;

    // The zone dust runs only when detail > 0.75 (not when unordered).
    if (GetPerfSpaceDustDetail() > DUST_DETAIL_THRESHOLD) // DAT_00614080
    {
        CacheString name;
        name.Clear();
        name.Clear();
        int particles = 0;
        float blend = 1.0f;
        if (system != nullptr)
        {
            Universe::IZone const* const zone = system->GetSmallestZoneWithPropertiesAt(&dustPos, PROP_DUST_ZONE_MASK);
            if (zone != nullptr)
            {
                if (!zone->GetSpacedust(name.m_Value, particles))
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_SpaceDustCppPath, 0xa8,
                          "zone flagged as PROP_DUST_ZONE but has no dust");
                }
                if (particles == 0)
                    particles = DEFAULT_ZONE_DUST_PARTICLES;
                blend = zone->GetImmersion(dustPos);
            }
        }

        // A different zone dust name (pointer compare, as retail) moves the current zone effect
        // to the fading slot and starts the new one.
        if (name.m_Value != g_ZoneDust.m_Value)
        {
            g_ZoneDust.m_Value = name.m_Value;
            if (g_FadingDustEffect != nullptr)
            {
                g_FadingDustEffect->Kill();
                g_FadingDustEffect->Release();
            }
            g_FadingDustEffect = g_ZoneDustEffect;
            g_FadingDustParticles = g_ZoneDustParticles;
            g_ZoneDustEffect = nullptr;
            if (name.m_Value[0] != '\0')
                CreateDustEffect(&g_ZoneDustEffect, name.m_Value);
        }

        // The fading effect dies once its level reaches 1e-5.
        g_ZoneDustParticles = particles;
        if (g_FadingDustEffect != nullptr)
        {
            double const fade =
                ((double)g_FadingDustParticles *
                 (double)DUST_INTENSITY_PER_PARTICLE) *
                ((double)ONE_F - (double)blend);
            // It stays when Fade > 1e-5 or unordered.
            if (!(fade <= FADE_CUTOFF))
            {
                PlaceDustEffect(g_FadingDustEffect, dustXform, (float)fade);
            }
            else
            {
                g_FadingDustEffect->Kill();
                g_FadingDustEffect->Release();
                g_FadingDustEffect = nullptr;
            }
        }

        if (g_ZoneDustEffect != nullptr)
        {
            float const level = (float)(
                ((double)g_ZoneDustParticles *
                 (double)DUST_INTENSITY_PER_PARTICLE) *
                (double)blend);
            PlaceDustEffect(g_ZoneDustEffect, dustXform, level);
        }
    }
    else
    {
        ReleaseDustEffect(&g_FadingDustEffect);
        ReleaseDustEffect(&g_ZoneDustEffect);
        g_ZoneDust.Clear();
        g_ZoneDustParticles = 0;
        g_FadingDustParticles = 0;
    }

    // The system's own dust.
    if (g_SystemDustEffect != nullptr)
    {
        double const detail = (double)GetPerfSpaceDustDetail(); // DAT_00614080
        float const level = (float)(
            ((ONE_D - detail) * (double)g_SystemDustAtZeroDetail +
             (double)g_SystemDustAtFullDetail * detail) *
            SYSTEM_DUST_INTENSITY_SCALE);
        PlaceDustEffect(g_SystemDustEffect, dustXform, level);
        return;
    }
    if (g_SystemDust.m_Value[0] != '\0')
        CreateDustEffect(&g_SystemDustEffect, g_SystemDust.m_Value);
}
