// Space dust: the particle effects that follow the camera, their static init, per-frame update
// and zone switching.
//
// The state is declared in SpaceDust.h.
//
// Retail: freelancer.exe, Client\Space\SpaceDust.cpp.

#include "SpaceDust.h"

#include "Space/Effects/EffectTypeBucket.h"
#include "Core/GameOptions.h"
#include "Space/Effects/ParticleEffect.h"
#include "Core/PerfOptions.h"
#include "Common/Graphics/OpenGL.h"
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
    float const DUST_DETAIL_THRESHOLD = 0.75f;
    float const DUST_INTENSITY_PER_PARTICLE = 0.002f;
    float const ONE_F = 1.0f;
    double const FADE_CUTOFF = 1e-5;
    double const ONE_D = 1.0;
    double const SYSTEM_DUST_INTENSITY_SCALE = 0.002;
    int const DEFAULT_ZONE_DUST_PARTICLES = 0x32;
    unsigned const PROP_DUST_ZONE_MASK = Universe::ZONE_PROP_SPACEDUST;

    // The dust frame sits this far along the camera's Z axis.
    int const SPACE_DUST_OFFSET_Z = -60;

    CacheString MakeClearedCacheString()
    {
        CacheString result;
        result.Clear();
        return result;
    }

    // Both names start cleared.
    CacheString g_SystemDust = MakeClearedCacheString();
    CacheString g_ZoneDust = MakeClearedCacheString();

    CI3DMathEngine* g_SpaceDustMath = nullptr; // ComposeDustXform's lazily acquired engine

    int g_SystemDustAtFullDetail = 0;         // 0x50 after [Dust]
    int g_SystemDustAtZeroDetail = 0;         // 0x1e after [Dust]
    int g_ZoneDustParticles = 0;
    int g_FadingDustParticles = 0;
    CParticleEffect* g_SystemDustEffect = nullptr;
    CParticleEffect* g_ZoneDustEffect = nullptr;
    CParticleEffect* g_FadingDustEffect = nullptr; // the previous zone's, fading out

    // Retail: 0x0054bdc0
    void ReleaseDustEffect(CParticleEffect** slot)
    {
        if (*slot != nullptr)
        {
            (*slot)->Kill();
            (*slot)->Release();
            *slot = nullptr;
        }
    }

    // out = camXform * offset through the file's own lazily acquired 3DMathEngine.
    // Retail: 0x0054c320
    void ComposeDustXform(Transform const* camXform, Transform* out, Transform const* offset)
    {
        if (g_SpaceDustMath == nullptr)
            g_SpaceDustMath = Acquire3DMathEngine();
        Transform local;
        g_SpaceDustMath->MulTransform(local, *camXform, *offset);
        *out = local;
    }

    // Inlined twice in SpaceDustUpdate: allocate, then start it on the archetype named name,
    // or log an error.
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

    // Inlined three times in SpaceDustUpdate: place the effect on the dust frame, set its
    // intensity, set bit 0 of its EffectFlags and link it into its type list.
    void PlaceDustEffect(CParticleEffect* effect, Transform const& dustXform, float intensity)
    {
        effect->LocalXform = dustXform;
        effect->SetIntensity(intensity);
        effect->EffectFlags |= 1;
        effect->LinkToTypeList();
    }
} // namespace

// Retail: 0x0054bde0
void SpaceDustSetSystemDust(CacheString const* dust)
{
    g_SystemDust.Value = dust->Value;
    g_SystemDustAtFullDetail = 0x50;
    g_SystemDustAtZeroDetail = 0x1e;
    g_ZoneDust.Clear();
    g_ZoneDustParticles = 0;
    g_FadingDustParticles = 0;
}

// Retail: 0x0054be20
void SpaceDustShutdown()
{
    // The same release sequence as ReleaseDustEffect, inlined.
    ReleaseDustEffect(&g_FadingDustEffect);
    ReleaseDustEffect(&g_ZoneDustEffect);
    g_ZoneDust.Clear();
    g_ZoneDustParticles = 0;
    g_FadingDustParticles = 0;
    ReleaseDustEffect(&g_SystemDustEffect);
    g_SystemDust.Clear();
    g_SystemDustAtFullDetail = 0;
}

// Retail: 0x0054beb0
void SpaceDustUpdate(Universe::ISystem const* system, ICamera* camera)
{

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
    Win3DIdentityRotation3X3(&offset.rotation);
    offset.translation = {0.0f, 0.0f, (float)SPACE_DUST_OFFSET_Z};
    Transform const camXform = camera->GetTransform();
    Transform dustXform;
    ComposeDustXform(&camXform, &dustXform, &offset);
    Vector const& dustPos = dustXform.translation;

    // The zone dust runs only when detail > 0.75 (not when unordered).
    if (GetPerfSpaceDustDetail() > DUST_DETAIL_THRESHOLD)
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
                if (!zone->GetSpacedust(name.Value, particles))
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
        if (name.Value != g_ZoneDust.Value)
        {
            g_ZoneDust.Value = name.Value;
            if (g_FadingDustEffect != nullptr)
            {
                g_FadingDustEffect->Kill();
                g_FadingDustEffect->Release();
            }
            g_FadingDustEffect = g_ZoneDustEffect;
            g_FadingDustParticles = g_ZoneDustParticles;
            g_ZoneDustEffect = nullptr;
            if (name.Value[0] != '\0')
                CreateDustEffect(&g_ZoneDustEffect, name.Value);
        }

        // The fading effect dies once its level reaches 1e-5.
        g_ZoneDustParticles = particles;
        if (g_FadingDustEffect != nullptr)
        {
            double const fade =
                ((double)g_FadingDustParticles *
                 (double)DUST_INTENSITY_PER_PARTICLE) *
                ((double)ONE_F - (double)blend);
            // It stays when fade > 1e-5 or unordered.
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
        double const detail = (double)GetPerfSpaceDustDetail();
        float const level = (float)(
            ((ONE_D - detail) * (double)g_SystemDustAtZeroDetail +
             (double)g_SystemDustAtFullDetail * detail) *
            SYSTEM_DUST_INTENSITY_SCALE);
        PlaceDustEffect(g_SystemDustEffect, dustXform, level);
        return;
    }
    if (g_SystemDust.Value[0] != '\0')
        CreateDustEffect(&g_SystemDustEffect, g_SystemDust.Value);
}
