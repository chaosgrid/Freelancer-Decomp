// The star: the sun effect (glow, corona, lens flare and spines) a star solar carries, the
// star archetype ini, and the list of live star spheres.
//
// The classes are declared in star_sphere.h.
//
// Retail: freelancer.exe, SunEffect / m_StarSphere (PTR_FUN_005db658).

#include "Space/Environment/star_sphere.h"

#include "DALib.h"
#include "Space/Environment/cli_asteroid.h"
#include "Space/Environment/nebula.h"
#include "Space/client_objdb.h"
#include "common_cobject.h"
#include "common_csys.h"
#include "common_iface.h" // IObjRW::is_using_tradelane (FUN_00511b90)
#include "common_ini.h"
#include "common_misc.h" // ICamera
#include "common_physys.h"
#include "common_universe.h"
#include "dacom.h"
#include "Common/Graphics/engine_light.h"
#include "Core/game_options.h"
#include "Core/globals.h"
#include "Space/HUD/hud_widescreen.h"   // port-only (widescreen)
#include "Common/Graphics/pixel_format.h" // PixelFormatFromD3D / PixelFormatGetDesc (FUN_005b7010 / 005b7030)
#include "Space/player_behavior.h"
#include "render/IRenderPipeline.h"
#include "render/RenderPipeline.h"
#include "render/shading.h"
#include "render/slots.h"      // Render::PipelineState
#include "Space/Cameras/space_camera.h"
#include "Space/space_scene_obj_draw.h"
#include "Space/Environment/star_sys.h"
#include "Common/Graphics/texture_shapes.h"
#include "Interface/win3d_immediate.h"
#include "Interface/win3d_render.h"
#include "x86math.h"
#include "optional_fixes.h" // FL_FIX_STAR_ZONE_FADE_KEYS

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <new>

constexpr int PIPELINE_STATE_VIEWSPACE = Render::PIPELINE_STATE_VIEWSPACE_LIGHTS;
constexpr float PI = 3.14159274f; // 0x40490fdb
constexpr float TINY_FADE = 1.0e-7f; // 0x33d6bf95 — Load clamp for zero fades
constexpr float HALF = 0.5f;       // DAT_00613458
constexpr float SPINE_BLEND = 0.8f; // DAT_0061346c
constexpr int CORONA_RING_COUNT = 13; // DAT_0061345c
constexpr int CORONA_OUTER_COUNT = 12; // DAT_00613460
constexpr int CORONA_OUTER_FAN_ENABLE = 1; // DAT_00613464
constexpr int CORONA_OUTER_FAN_COUNT = 12; // DAT_00613468

// DAT_0067509c — written by LAB_00510bf0 (SunEffect perf apply).
float g_SunEffectQuality = 0.0f; // .data past raw size -> zero-initialised in the PE

// DAT_00613470 / 00613471 / 00613472 / 00613473 — enable gates (PE defaults 1).
static unsigned char g_StarBillboardEnabled = 1;
static unsigned char g_StarSpinesEnabled = 1;
static unsigned char g_StarCoronaDrawEnabled = 1;
static unsigned char g_StarLensFlareEnabled = 1;

// DAT_0067519c — corona "draw without blending" byte: FUN_0050e6f0 turns GL_BLEND (0xbe2) off
// before the corona and back on after it when set. BSS, and nothing in the image writes it,
// so it stays 0.
static unsigned char g_SunCoronaNoBlend = 0;

// DAT_006751a0 — LOD≥3 outer-ring walk start index (PE default 0).
static int g_CoronaLOD3Start = 0;

// DAT_00675198 — FUN_0050c750 call counter; zeroed by the Draw, read nowhere.
static unsigned g_SunRayQueryCount = 0;

// DAT_006750b8 — FUN_0050c750's static 6-entry RayHit buffer (once-init guard DAT_00675178,
// trivial atexit destructor).
static PhySys::RayHit g_SunRayHits[6];

// DAT_00675194 — lazy 3DMathEngine (FUN_005b73e0) shared by FUN_0050c750 and the Draw.
static CI3DMathEngine* g_SunRayMath = nullptr;

// FUN_00511b90 nebula arm: walk the StarSys nebula list; each nebula's
// slot 19 (+0x4c, GetZone) gives its zone, and the zone's +0x4c Intersect(cam, sun, &hit)
// decides. Stops at the first hit.
static bool StarSysNebulaSegmentHits(Vector const* from3, Vector const* to3)
{
    Vector start{};
    start = *from3;
    Vector end{};
    end = *to3;
    Vector hit{};

    std::list<CNebulaEffect*>& nebulae = StarSysNebulaList();
    for (std::list<CNebulaEffect*>::iterator it = nebulae.begin(); it != nebulae.end(); ++it)
    {
        CNebulaEffect* const nebula = *it;
        Universe::IZone* const zone = nebula->GetZone();
        if (zone->Intersect(start, end, hit))
            return true;
    }
    return false;
}

// The star_glow / star_center record's inline constructor, as the m_StarSphere ctor and Load's
// star_center arm both write it (the empty name through FUN_00420750 / FUN_00417c50). The name
// bytes after the terminator and +0x4d..+0x4f are not written.
void StarGlowDesc::InitDefaults(unsigned char ownerTag)
    {
        (void)ownerTag;
        m_ShapeLen = 0;
        m_ShapeName[0] = 0;
        m_InnerColor.r = 1.0f;
        m_InnerColor.g = 1.0f;
        m_InnerColor.b = 1.0f;
        m_OuterColor.r = 1.0f;
        m_OuterColor.g = 1.0f;
        m_OuterColor.b = 1.0f;
        m_Scale = 1.0f;
        m_Alpha = 1.0f;
        m_Field44 = 0;
        m_ShapeAlpha = 0;
        m_Shape = nullptr;
    }

// The lens-flare / spines 0x40 shell, inlined twice in the m_StarSphere ctor. The allocator byte
// +0x00 is a stack byte in retail; +0x10 and the name byte +0x14 are written twice. The rest of
// the inline name (+0x15..+0x33) is not written.
static StarFXChild40* AllocChild40(float minRadius, float maxRadius)
    {
        StarFXChild40* child = static_cast<StarFXChild40*>(operator new(0x40));
        if (child == nullptr)
            return nullptr;
        child->m_AllocatorByte = 0;
        child->beadBegin = nullptr;
        child->beadEnd = nullptr;
        child->beadCapacity = nullptr;
        child->m_ShapeLen = 0;
        child->m_ShapeName[0] = 0;
        child->m_Shape = nullptr;
        child->m_MinRadius = minRadius;
        child->m_MaxRadius = maxRadius;
        return child;
    }

    // ------------------------------------------------------------------ helpers

    void* ResolveShapeTextureHandle(TexShape const* shape)
    {
        // FUN_00425640 — Slot22(Shape->Texture, frame, out); return out[0] GPU handle.
        return shape->GetGPUHandle(0);
    }

    // The alpha flag both probe sites write (FUN_0050e6f0 into +0x2e4, LAB_00511690 into the
    // glow desc +0x4c): cleared, the id seeded with FUN_005b7010(0); with a shape, Pipeline
    // GetTextureFormat on its FUN_00425640 handle, and only a 0 result sets the flag -- ids
    // 10..14 have alpha, any other id takes FUN_005b7030(id)'s +0x48 byte.
    unsigned char ProbeShapeAlpha(TexShape const* shape)
    {
        unsigned char hasAlpha = 0;
        int format = PixelFormatFromD3D(0);
        if (shape == nullptr)
            return hasAlpha;

        IRenderPipeline* const pipe = DALib::g_Pipeline;
        if (pipe->GetTextureFormat(ResolveShapeTextureHandle(shape), &format) == 0)
        {
            if (format >= 10 && format <= 14)
                hasAlpha = 1;
            else
                hasAlpha = (unsigned char)(PixelFormatGetDesc(format)->hasAlpha & 0xff);
        }
        return hasAlpha;
    }

    TexShape const* ResolveNamedShape(char const* name, TexShape const** cacheSlot,
                                       unsigned char* alphaFlagSlot)
    {
        // ShapeDB path used by UpdateIntensity / FUN_0050e6f0 / FUN_0050f850 / FUN_00510160:
        // every site tests only the cache slot, then keys the find on the owner's inline name
        // buffer as it is -- no null or empty-name test, so an empty name still reaches the
        // ShapeDB.h:0xf2 miss warning.
        // g_StarSphereShapeDB.Find(Name) → record; probe format alpha into *AlphaFlagSlot.
        if (*cacheSlot != nullptr)
            return *cacheSlot;
        TexShape const* const shape = g_StarSphereShapeDB.Find(name); // DAT_006750a0
        *cacheSlot = shape;
        if (alphaFlagSlot != nullptr)
            *alphaFlagSlot = ProbeShapeAlpha(shape);
        return shape;
    }

    void ResolveGlowDescShape(StarGlowDesc* desc)
    {
        // LAB_00511690 mid-body, once per descriptor: when +0x48 is still 0, look +0x04 up,
        // store the shape at +0x48 and the alpha probe at +0x4c. The caller decides which
        // descriptors get here (m_StarGlow untested, m_StarCenter behind a null test).
        ResolveNamedShape(desc->m_ShapeName, &desc->m_Shape, &desc->m_ShapeAlpha);
    }

    float ApproachFloat(float current, float target, float stepUp, float stepDown)
    {
        // Shared approach used by UpdateIntensity / Draw m_ZoneOcclusion / FUN_00512460.
        if (target > current)
        {
            current += stepUp;
            if (current > target)
                current = target;
        }
        else if (target < current)
        {
            current -= stepDown;
            if (current < target)
                current = target;
        }
        return current;
    }

    // FUN_00512460 — per-corona-slot alpha approach toward (1-param1)*param4.
    void CoronaSlotApproachAlpha(SunCoronaSlot* slot, float param1, float stepUp, float stepDown,
                                 float param4)
    {
        slot->touched = 1;
        float* const alpha = &slot->alpha;
        float target = (1.0f - param1) * param4;
        *alpha = ApproachFloat(*alpha, target, stepUp, stepDown);
        if (*alpha < 0.0f)
            *alpha = 0.0f;
        if (*alpha > 1.0f)
            *alpha = 1.0f;
    }

    // The Draw's inlined corona-slot fade toward 0 (twice in LAB_00511ca0): 13 slots from
    // Body+0, then 12 from Body+0x138. Per
    // slot the flag byte +0x14 is set, the alpha +0x10 steps toward 0 (StepUp while below,
    // StepDown while above) and snaps to 0 on overshoot; otherwise it is clamped to [0, 1].
    // The steps stay on the FPU (double) except where the caller spilled one to a float.
    void CoronaSlotFadeToZero(SunCoronaSlot* slot, double stepUp, double stepDown)
    {
        slot->touched = 1;
        float* const alpha = &slot->alpha;
        // 0 > alpha (ordered).
        if (0.0f > *alpha)
        {
            // The clamp when the sum <= 0 or unordered, otherwise the slot becomes 0 and skips
            // it.
            double const next = stepUp + *alpha;
            *alpha = (float)next;
            if (next > 0.0)
            {
                *alpha = 0.0f;
                return;
            }
        }
        // Only on an ordered 0 < alpha.
        else if (0.0f < *alpha)
        {
            // The clamp unless the difference < 0, which makes the slot 0 and skips it.
            double const next = *alpha - stepDown;
            *alpha = (float)next;
            if (next < 0.0)
            {
                *alpha = 0.0f;
                return;
            }
        }
        // Unordered passes both clamps.
        if (*alpha < 0.0f)
        {
            *alpha = 0.0f;
            return;
        }
        if (*alpha > 1.0f)
            *alpha = 1.0f;
    }

    void FadeCoronaSlotsToZero(SunEffectBody* body, double stepUp, double stepDown)
    {
        for (int i = 0; i < 13; ++i)
            CoronaSlotFadeToZero(&body->m_Slots[i], stepUp, stepDown);
        for (int i = 0; i < 12; ++i)
            CoronaSlotFadeToZero(&body->m_InteriorSlots[i], stepUp, stepDown);
    }

    // FUN_0050f2a0 — weighted corona alpha → Draw stores 1−result at m_CoronaOcclusion.
    float SunBodyComputeCoronaFactor(SunEffectBody* body)
    {
        if (body == nullptr)
            return 0.0f;
        int const lod = body->m_LOD;
        float const center = body->m_Slots[0].alpha;
        if (lod == 0)
            return center;
        float sum = 0.0f;
        for (int i = 1; i < 13; ++i)
            sum += body->m_Slots[i].alpha;
        if (lod < 3)
            return center * 0.2f + sum * (1.0f / 12.0f) * 0.8f;
        for (int i = 0; i < 12; ++i)
            sum += body->m_InteriorSlots[i].alpha;
        return
 center * 0.1f + sum * (1.0f / 24.0f) * 0.9f;
    }

    // FUN_00512620 is CStarSphere::MaxGlowScale below (public; its caller is the Solar slot 94).

    float const* OwnerGetWorldPos(IObjInspect* owner);

// FUN_00511b90 (caller the Draw) — zone occlusion factor, 0 or 1. The player's tradelane
// state first, then the segment camera -> sun against every nebula zone and every asteroid
// field zone; the first hit gives 1. Retail tests nothing for null but the player object.
float CStarSphere::ZoneOcclusionFactor(void* cam)
{
    // A player using a tradelane returns 1.0f (DAT_005c75dc).
    IObjRW* const playerRw = GetPlayerObjRW();
    if (playerRw != nullptr)
    {
        bool usingTradelane = false;
        playerRw->IsUsingTradelane(&usingTradelane);
        if (usingTradelane)
            return 1.0f;
    }

    // Camera position copied.
    const float* const camPosPtr = (const float*)((ICamera*)cam)->GetPosition();
    Vector camPos = {camPosPtr[0], camPosPtr[1], camPosPtr[2]};

    // Owner position copied.
    float const* const sunPosPtr = (float const*)&m_Owner->GetPosition();
    Vector sunPos = {sunPosPtr[0], sunPosPtr[1], sunPosPtr[2]};

    // The nebula arm; a hit skips the asteroid arm.
    if (StarSysNebulaSegmentHits(&camPos, &sunPos))
        return 1.0f;

    // FUN_005201d0's field list; each field's zone Intersect(cam, sun, &hit), read
    // unchecked. The walk stops at the first hit.
    struct AsteroidHitCtx
    {
        float const* from;
        float const* to;
        bool hit;
    };
    AsteroidHitCtx ctx = {&camPos.x, &sunPos.x, false};
    CliAsteroidForEach(
        [](CliAsteroid* field, void* raw) {
            AsteroidHitCtx* hitCtx = static_cast<AsteroidHitCtx*>(raw);
            if (hitCtx->hit)
                return;
            Vector start{};
            start = {hitCtx->from[0], hitCtx->from[1], hitCtx->from[2]};
            Vector end{};
            end = {hitCtx->to[0], hitCtx->to[1], hitCtx->to[2]};
            Vector hit{};
            if (field->m_Zone->Intersect(start, end, hit))
                hitCtx->hit = true;
        },
        &ctx);
    if (ctx.hit)
        return 1.0f;
    return 0.0f;
}

    void AddVec3Local(Vector* out, Vector const* a, Vector const* b)
    {
        out->x = a->x + b->x;
        out->y = a->y + b->y;
        out->z = a->z + b->z;
    }

    void SubVec3Local(Vector* out, Vector const* a, Vector const* b)
    {
        out->x = a->x - b->x;
        out->y = a->y - b->y;
        out->z = a->z - b->z;
    }

    float const* OwnerGetWorldPos(IObjInspect* owner)
    {
        // The owner's slot 0 returns its position. Retail tests neither the owner nor its
        // vtable nor the result.
        return (float const*)&owner->GetPosition();
    }

    // The CObject an owner record exposes through +0x0c -> +0x04 (inlined twice in
    // FUN_0050c750).
    CObject* SunRayOwnerObject(void* record)
    {
        if (record == nullptr)
            return nullptr;
        return static_cast<IObjInspectImpl*>(record)->m_Object;
    }

    // FUN_0050c750 — is the ray From -> To blocked by something big enough on screen?
    // Three callers, all in FUN_0050da20.
    unsigned char SunRayIsOccluded(CStarSphere* sphere, Vector const* from, Vector const* to,
                                   ICamera* cam)
    {
        // DAT_00675198++ (reset by the Draw, never read).
        ++g_SunRayQueryCount;

        // The sun's own solar is excluded when its class carries every
        // bit of 0x303 (CLASS_SOLAR).
        CObject* excludeOwn = nullptr;
        {
            CObject* const own = SunRayOwnerObject(sphere->m_Owner);
            if (own != nullptr && IsObjectClass(own, CObject::CLASS_SOLAR))
                excludeOwn = own;
        }

        // From the cockpit (FUN_0054bc80) the player's ship is excluded too, when its class has
        // bit 0 set.
        CObject* excludePlayer = nullptr;
        if (IsFirstPersonCameraCurrent())
        {
            CObject* const player = SunRayOwnerObject(GetPlayerObjRW());
            if (player != nullptr && IsObjectClass(player, CObject::CLASS_OBJECT))
                excludePlayer = player;
        }

        // FindRayCollisions into DAT_006750b8.
        int const count =
            PhySys::FindRayCollisions(StarSysGetActiveSystemID(), *from, *to, g_SunRayHits, 6);

        // 0.65f is DAT_005db53c.
        float const threshold = sphere->m_PixelScale * 0.65f;

        for (int index = 0; index < count; ++index)
        {
            PhySys::RayHit const& hit = g_SunRayHits[index];
            CObject* const obj = hit.object;

            // Skip a hit on a shield part. The hit's +0x1c is the part id
            // (compared to m_PartMap[0] in 12-byte entries, byte +8 = is_shield_part) -- the
            // same scan CObject::is_shield_part does, inlined in retail.
            unsigned const partID = hit.partID;
            if (obj->IsShieldPart(partID))
                continue;

            if (obj == excludeOwn || obj == excludePlayer)
                continue;

            // The object's centre into view space through the lazily acquired math engine
            // DAT_00675194.
            float const radius = obj->m_Radius;
            ICamera* const camera = cam;
            Transform const* const view = camera->GetViewTransform();
            if (g_SunRayMath == nullptr)
                g_SunRayMath = Acquire3DMathEngine();
            Vector viewPos;
            g_SunRayMath->TransformXform(viewPos, *view,
                                         obj->m_WorldPosition);

            // z <= -0.1f (DAT_005db538), or unordered, is kept.
            float z = viewPos.z;
            if (z > -0.1f)
                z = -0.1f;

            // Occluded only on an ordered size > threshold.
            float const term2c = (float)camera->GetXScaleOverNear();
            float const term20 = camera->GetZNear();
            float const size = term20 * term2c * (-1.0f / z) * radius;
            if (size > threshold)
                return 1;
        }
        return 0;
    }

    void ApproachSlotAlpha(float* alpha, unsigned char* flag, float target, float stepUp,
                           float stepDown)
    {
        *flag = 1;
        *alpha = ApproachFloat(*alpha, target, stepUp, stepDown);
        if (*alpha < 0.0f)
            *alpha = 0.0f;
        if (*alpha > 1.0f)
            *alpha = 1.0f;
    }

    // FUN_0050da20's four-test screen box (inlined four times): the sample is on screen when
    // X > -R, W + R > X, Y > -R and H + R > Y, each an ordered "greater". W and H are ints.
    bool SunSampleOnScreen(float sx, float sy, float margin, float negMargin, int width,
                           int height)
    {
        return sx > negMargin && (double)width + margin > sx && sy > negMargin &&
               (double)height + margin > sy;
    }

    // FUN_0050da20's per-sample ray (inlined three times): camera Unproject, the direction
    // normalised in place (no zero test) and spilled to floats, To = cam + dir * dist (the z
    // product spilled to a float first), then FUN_0050c750.
    unsigned char SunSampleRayBlocked(CStarSphere* sphere, ICamera* camera, Vector const& camPos,
                                      float dist, float sx, float sy)
    {
        Vector dir;
        camera->Unproject(&dir, sx, sy);
        double const inv =
            1.0 / std::sqrt((double)dir.x * dir.x +
                            (double)dir.y * dir.y +
                            (double)dir.z * dir.z);
        dir.x = (float)(dir.x * inv);
        dir.y = (float)(dir.y * inv);
        dir.z = (float)(dir.z * inv);
        float const zReach = (float)((double)dir.z * dist);
        Vector to{};
        to.x = (float)((double)dir.x * dist + camPos.x);
        to.y = (float)((double)dir.y * dist + camPos.y);
        to.z = (float)((double)zReach + camPos.z);
        return SunRayIsOccluded(sphere, &camPos, &to, camera);
    }

    // FUN_0050da20's 0.3/0.7 pair blend (inlined twice): own <= neighbour or unordered puts 0.3
    // on the neighbour and 0.7 on its own value, an ordered own > neighbour the other way round
    // (DAT_005c9858 = 0.3, DAT_005cf0f8 = 0.7, both double).
    float CoronaBlendPair(float own, float neighbour)
    {
        if (!(own > neighbour))
            return (float)(neighbour * 0.3 + own * 0.7);
        return (float)(neighbour * 0.7 + own * 0.3);
    }

    // FUN_0050da20 (thiscall on the lens-glow body; its only caller the Draw): per-frame
    // occlusion of the corona samples. Retail tests nothing for null.
    // The centre slot 0 and the rim ring 1..12 are Slots, the interior ring 0..11 m_InteriorSlots.
    void SunBodyUpdateOcclusion(SunEffectBody* body, ICamera* cam, CStarSphere* sphere, float dt)
    {
        ICamera* const camera = cam;

        // Both steps spilled to floats.
        float const stepUp = dt / body->m_GlowFadeIn;
        float const stepDown = dt / body->m_GlowFadeOut;

        // Viewport W = r - l + 1, H = b - t + 1.
        int const* const vp = camera->GetViewport();
        int const width = vp[2] - vp[0] + 1;
        int const height = vp[3] - vp[1] + 1;
        float const screenX = sphere->m_ScreenX;
        float const screenY = sphere->m_ScreenY;
        float const pixelScale = sphere->m_PixelScale;

        // Touched flags cleared -- rim and interior slot i for i = 0..11, then rim slot 12.
        for (int i = 0; i < 12; ++i)
        {
            body->m_Slots[i].touched = 0;
            body->m_InteriorSlots[i].touched = 0;
        }
        body->m_Slots[12].touched = 0;

        // LOD = the first k whose int threshold (+0x2f8 + 4k) is an ordered "greater" than the
        // pixel scale, else 5.
        int const* const thresholds = body->m_LODPixelThresholds;
        int lod = 5;
        if ((double)thresholds[0] > pixelScale)
            lod = 0;
        else if ((double)thresholds[1] > pixelScale)
            lod = 1;
        else if ((double)thresholds[2] > pixelScale)
            lod = 2;
        else if ((double)thresholds[3] > pixelScale)
            lod = 3;
        else if ((double)thresholds[4] > pixelScale)
            lod = 4;
        // Minus +0x2b8 (0 when below it, signed), capped at +0x2b4.
        int* const lodSlot = &body->m_LOD;
        int const lodMin = body->m_LODReduction;
        *lodSlot = (lod >= lodMin) ? lod - lodMin : 0;
        int const lodCap = body->m_MaxLOD;
        if (*lodSlot > lodCap)
            *lodSlot = lodCap;

        // Margin R stored as float; the unrounded value against 50.0f (DAT_005d440c), only an
        // ordered R < 50 becomes 50.
        double const marginExt = (double)pixelScale * body->m_RadiusScale;
        float margin = (float)marginExt;
        if (marginExt < 50.0)
            margin = 50.0f;

        // Distance stored as float.
        const Vector* const camPosPtr = camera->GetPosition();
        Vector camPos{};
        camPos = *camPosPtr;
        float const* const sunPtr = OwnerGetWorldPos(sphere->m_Owner);
        double const dx = (double)sunPtr[0] - camPos.x;
        double const dy = (double)sunPtr[1] - camPos.y;
        double const dz = (double)sunPtr[2] - camPos.z;
        float const dist = (float)std::sqrt((dx * dx + dz * dz) + dy * dy);

        // The main sample at (+0x88 * slot[0] + X, +0x88 * slot[4] + Y).
        float const negMargin = -margin;
        SunCoronaSlot* const main = &body->m_Slots[0];
        float* const mainAlpha = &main->alpha;
        {
            float const sx =
                (float)((double)pixelScale * main->x + screenX);
            float const sy =
                (float)((double)pixelScale * main->y + screenY);
            if (SunSampleOnScreen(sx, sy, margin, negMargin, width, height))
            {
                // Target 1 - (blocked ? 1 : 0), approached with the two steps, then the [0, 1]
                // clamp.
                unsigned char const blocked =
                    SunSampleRayBlocked(sphere, camera, camPos, dist, sx, sy);
                float const target = 1.0f - (blocked != 0 ? 1.0f : 0.0f);
                ApproachSlotAlpha(mainAlpha, &main->touched, target, stepUp, stepDown);
            }
            else
            {
                // The same approach toward 0, then the clamp.
                ApproachSlotAlpha(mainAlpha, &main->touched, 0.0f, stepUp, stepDown);
            }
        }

        // Sample strides by LOD; both default to 14.
        int const lodNow = *lodSlot;
        int strideInner = 14;
        int strideOuter = 14;
        switch (lodNow)
        {
        case 1:
            strideInner = 4;
            break;
        case 2:
            strideInner = 2;
            break;
        case 3:
            strideInner = 2;
            strideOuter = 2;
            break;
        case 4:
            strideInner = 1;
            strideOuter = 2;
            break;
        case 5:
            strideInner = 1;
            strideOuter = 1;
            break;
        default:
            break;
        }

        // LOD > 2 -- the interior ring from slot 0, every StrideOuter-th,
        // placed at (+0x88 * slot[0] * +0x2f4 + X, ...); the target is float((main + 1) * 0.5)
        // times (1 - blocked), or times 0.0f off screen (so a non-finite factor stays NaN).
        if (lodNow > 2)
        {
            float const mul = (float)(((double)(*mainAlpha) + 1.0) * 0.5);
            float const spread = body->m_InteriorRayTween;
            SunCoronaSlot* slot = &body->m_InteriorSlots[0];
            for (int i = 0; i < 12; i += strideOuter)
            {
                float const sx = (float)(
                    (double)pixelScale * slot->x * spread + screenX);
                float const sy = (float)(
                    (double)pixelScale * slot->y * spread + screenY);
                float* const alpha = &slot->alpha;
                if (SunSampleOnScreen(sx, sy, margin, negMargin, width, height))
                {
                    unsigned char const blocked =
                        SunSampleRayBlocked(sphere, camera, camPos, dist, sx, sy);
                    float const target = (1.0f - (blocked != 0 ? 1.0f : 0.0f)) * mul;
                    ApproachSlotAlpha(alpha, &slot->touched, target, stepUp, stepDown);
                }
                else
                {
                    ApproachSlotAlpha(alpha, &slot->touched, mul * 0.0f, stepUp, stepDown);
                }
                slot += strideOuter;
            }
        }

        // LOD > 0 -- the rim ring from slot 1, every StrideInner-th,
        // at (+0x88 * slot[0] + X, ...). The factor starts as float((main + 1) * 0.5); at
        // LOD > 2 each sample replaces it with float((interior[i-1] alpha + 1) * 0.5) (+0x120
        // from the rim alpha), and the replacement persists.
        if (*lodSlot > 0)
        {
            float mul = (float)(((double)(*mainAlpha) + 1.0) * 0.5);
            for (int i = 1; i < 13; i += strideInner)
            {
                SunCoronaSlot* const slot = &body->m_Slots[i];
                float const sx =
                    (float)((double)pixelScale * slot->x + screenX);
                if (*lodSlot > 2)
                    mul = (float)(
                        ((double)body->m_InteriorSlots[i - 1].alpha + 1.0) * 0.5);
                float const sy =
                    (float)((double)pixelScale * slot->y + screenY);
                float* const alpha = &slot->alpha;
                if (SunSampleOnScreen(sx, sy, margin, negMargin, width, height))
                {
                    unsigned char const blocked =
                        SunSampleRayBlocked(sphere, camera, camPos, dist, sx, sy);
                    float const target = (1.0f - (blocked != 0 ? 1.0f : 0.0f)) * mul;
                    ApproachSlotAlpha(alpha, &slot->touched, target, stepUp, stepDown);
                }
                else
                {
                    ApproachSlotAlpha(alpha, &slot->touched, mul * 0.0f, stepUp, stepDown);
                }
            }
        }

        // LOD 0 copies the main alpha into all 12 rim
        // slots and returns; a LOD outside 1..4 returns.
        int const lodPost = *lodSlot;
        if (lodPost == 0)
        {
            float const mainValue = *mainAlpha;
            for (int i = 1; i < 13; ++i)
                body->m_Slots[i].alpha = mainValue;
            return;
        }
        if (lodPost < 0 || lodPost > 4)
            return;

        // While the rim stride > 1, the skipped rim samples are
        // filled halfway: dst slot I + half (half = ftol(stride * 0.5f)), src slot I, the
        // neighbour slot I + stride wrapped past 12; the stride then halves.
        if (strideInner > 1)
        {
            int stride = strideInner;
            do
            {
                int const half = (int)((double)stride * 0.5);
                for (int i = 1; i < 13;)
                {
                    int const next = i + stride;
                    int const neighbourSlot = next > 12 ? next - 12 : next;
                    float const neighbour = body->m_Slots[neighbourSlot].alpha;
                    body->m_Slots[i + half].alpha = CoronaBlendPair(body->m_Slots[i].alpha, neighbour);
                    i = next;
                }
                stride = half;
            } while (stride > 1);
        }

        // LOD 2 -- interior[2j] = float((rim[2j+1] + main) * 0.5) for
        // j = 0..5. (Retail's wrap test on 2j+1 > 12 cannot fire: 2j+1 <= 11.)
        if (*lodSlot == 2)
        {
            for (int j = 0; j < 12; j += 2)
            {
                float const rim = body->m_Slots[j + 1].alpha;
                body->m_InteriorSlots[j].alpha =
                    (float)(((double)rim + *mainAlpha) * 0.5);
            }
        }

        // Only LOD 3/4 with an interior stride > 1 go on; the interior ring's
        // skipped samples are filled like the rim ones, from slot 0, wrap past 11.
        if (*lodSlot <= 2)
            return;
        if (strideOuter <= 1)
            return;
        int stride = strideOuter;
        do
        {
            int const half = (int)((double)stride * 0.5);
            for (int i = 0; i < 12;)
            {
                int const next = i + stride;
                int const neighbourSlot = next > 11 ? next - 12 : next;
                float const neighbour = body->m_InteriorSlots[neighbourSlot].alpha;
                body->m_InteriorSlots[i + half].alpha =
                    CoronaBlendPair(body->m_InteriorSlots[i].alpha, neighbour);
                i = next;
            }
            stride = half;
        } while (stride > 1);
    }

    int CoronaAlphaSignBand(float v)
    {
        if (v > 0.999f)
            return 1;
        if (v < 0.001f)
            return -1;
        return 0;
    }

    // FUN_0050f230 (thiscall on one corona slot {x, y, u, v, alpha}; the flag byte argument is
    // never read). Each product and sum stays on the FPU and is rounded once. FUN_0050e6f0
    // inlines the same sequence for every other corona vertex, so it uses this too.
    void CoronaEmitVertex(SunCoronaSlot const* slot, float sx, float sy, float scale,
                          ColorRGB const* rgb, float intensityMul)
    {
        Win3DColor4f(rgb->r, rgb->g, rgb->b,
                     (float)((double)HALF * slot->alpha * intensityMul));
        Win3DTexCoord2f(slot->u, slot->v);
        float const y = (float)((double)scale * slot->y + sy);
        float const x = (float)((double)scale * slot->x + sx);
        Win3DVertex3f(x, y, 0.0f);
    }

    // FUN_0050e6f0 — corona/glow via Win3D. LOD<3 fan + LOD≥3 triangle adjacency + outer fan.
    void SunBodyDrawCorona(SunEffectBody* body, CStarSphere* sphere, float intensityMul)
    {
        // Retail tests neither `this` nor the sphere.
        TexShape const** shapeSlot = &body->m_Shape;
        unsigned char* alphaFlag = &body->m_ShapeAlpha;
        char const* shapeName = body->m_ShapeName;
        TexShape const* shape = ResolveNamedShape(shapeName, shapeSlot, alphaFlag);
        if (shape == nullptr)
            return;

        int const blendSrc = (*alphaFlag == 0) ? 2 : 5;
        Win3DSetBlendFunc(blendSrc, WIN3D_BLEND_ONE);
        // FUN_00421ed0(0xbe2) -- glDisable(GL_BLEND).
        if (g_SunCoronaNoBlend != 0)
            Win3DDisable(WIN3D_BLEND);

        // The scale is rounded to a float.
        float const scale =
            (float)((double)body->m_RadiusScale * sphere->m_PixelScale);
        float const cx = sphere->m_ScreenX;
        float const cy = sphere->m_ScreenY;
        int const lod = body->m_LOD;
        ColorRGB const* const centerRGB = &body->m_InnerColor;
        ColorRGB const* const midRGB = &body->m_InteriorColor;
        ColorRGB const* const outerRGB = &body->m_OuterColor;
        // The centre is Slots[0], the ring slots k = 1..12 Slots[k], the mid ring slots
        // i = 0..11 m_InteriorSlots[i].
        SunCoronaSlot const* const centre = &body->m_Slots[0];

        if (lod < 3)
        {
            // The shape's texture bound, a fan (Begin 6): the centre in
            // the centre colour, ring slots 1 .. DAT_0061345c - 1 (the count re-read each pass)
            // and slot 1 again in the outer colour; End at LAB_0050f201.
            Win3DBindTexture(ResolveShapeTextureHandle(shape));
            Win3DBegin(WIN3D_TRIANGLE_FAN);
            CoronaEmitVertex(centre, cx, cy, scale, centerRGB, intensityMul);
            for (int index = 1; index < CORONA_RING_COUNT; ++index)
                CoronaEmitVertex(&body->m_Slots[index], cx, cy, scale, outerRGB, intensityMul);
            CoronaEmitVertex(&body->m_Slots[1], cx, cy, scale, outerRGB, intensityMul);
            Win3DEnd();
        }
        else
        {
            // The shape's texture bound, triangles (Begin 4) from the
            // DAT_006751a0 start slot while below DAT_00613460 (re-read each pass). For mid slot
            // i: A = i + 1 (0 past 11) in the mid ring, B = i + 1 and C = i + 2 (1 past 12) in the
            // outer ring; the edge flag +0x258[i] picks the diagonal.
            Win3DBindTexture(ResolveShapeTextureHandle(shape));
            Win3DBegin(WIN3D_TRIANGLES);
            int index = g_CoronaLOD3Start;
            while (index < CORONA_OUTER_COUNT)
            {
                int const local = index + 1;
                int const slotA = (local <= 11) ? local : local - 12;
                int const slotB = (local <= 12) ? local : local - 12;
                int const slotC = (local + 1 <= 12) ? local + 1 : local + 1 - 12;
                SunCoronaSlot const* const mid = &body->m_InteriorSlots[index];
                SunCoronaSlot const* const midA = &body->m_InteriorSlots[slotA];
                SunCoronaSlot const* const ringB = &body->m_Slots[slotB];
                SunCoronaSlot const* const ringC = &body->m_Slots[slotC];
                int* const edgeFlag = &body->m_EdgeFlags[index];

                // Alpha bands (above 0.999f -> 1; below 0.001f -> -1; else and unordered 0) of
                // mid i and mid A;
                // equal -> the bands of ring B and ring C decide instead. Where they differ:
                // the first +1 -> 0, the first -1 -> 1, the second +1 -> 1, the second -1 -> 0,
                // stored in the flag; equal pairs keep the flag.
                int const bandMid = CoronaAlphaSignBand(mid->alpha);
                int const bandMidA = CoronaAlphaSignBand(midA->alpha);
                int first = bandMid;
                int second = bandMidA;
                if (bandMid == bandMidA)
                {
                    first = CoronaAlphaSignBand(ringB->alpha);
                    second = CoronaAlphaSignBand(ringC->alpha);
                }
                if (first != second)
                {
                    if (first == 1)
                        *edgeFlag = 0;
                    else if (first == -1)
                        *edgeFlag = 1;
                    else if (second == 1)
                        *edgeFlag = 1;
                    else if (second == -1)
                        *edgeFlag = 0;
                }

                // Flag 0 -> (mid A, mid i, ring B) (mid A, ring B,
                // ring C); otherwise (mid A, mid i, ring C) (mid i, ring B, ring C). Mid slots
                // in the mid colour, ring slots in the outer colour.
                if (*edgeFlag == 0)
                {
                    CoronaEmitVertex(midA, cx, cy, scale, midRGB, intensityMul);
                    CoronaEmitVertex(mid, cx, cy, scale, midRGB, intensityMul);
                    CoronaEmitVertex(ringB, cx, cy, scale, outerRGB, intensityMul);
                    CoronaEmitVertex(midA, cx, cy, scale, midRGB, intensityMul);
                    CoronaEmitVertex(ringB, cx, cy, scale, outerRGB, intensityMul);
                    CoronaEmitVertex(ringC, cx, cy, scale, outerRGB, intensityMul);
                }
                else
                {
                    CoronaEmitVertex(midA, cx, cy, scale, midRGB, intensityMul);
                    CoronaEmitVertex(mid, cx, cy, scale, midRGB, intensityMul);
                    CoronaEmitVertex(ringC, cx, cy, scale, outerRGB, intensityMul);
                    CoronaEmitVertex(mid, cx, cy, scale, midRGB, intensityMul);
                    CoronaEmitVertex(ringB, cx, cy, scale, outerRGB, intensityMul);
                    CoronaEmitVertex(ringC, cx, cy, scale, outerRGB, intensityMul);
                }
                ++index;
            }
            // FUN_00421690
            Win3DEnd();

            // With DAT_00613464 the texture bound again and a fan
            // (Begin 6): the centre in the centre colour, mid slots 0 .. DAT_00613468 - 1 (the
            // count re-read each pass) in the mid colour, then FUN_0050f230 on mid slot 0
            // (this + 0x138) with the mid colour; End at LAB_0050f201.
            if (CORONA_OUTER_FAN_ENABLE != 0)
            {
                Win3DBindTexture(ResolveShapeTextureHandle(*shapeSlot));
                Win3DBegin(WIN3D_TRIANGLE_FAN);
                CoronaEmitVertex(centre, cx, cy, scale, centerRGB, intensityMul);
                for (int fan = 0; fan < CORONA_OUTER_FAN_COUNT; ++fan)
                    CoronaEmitVertex(&body->m_InteriorSlots[fan], cx, cy, scale, midRGB,
                                     intensityMul);
                CoronaEmitVertex(&body->m_InteriorSlots[0], cx, cy, scale, midRGB, intensityMul);
                Win3DEnd();
            }
        }
        // FUN_00421dd0(0xbe2): re-enable blending if we turned it off
        // (DAT_0067519c).
        if (g_SunCoronaNoBlend != 0)
            Win3DEnable(WIN3D_BLEND);
    }

    // FUN_0050f850 (thiscall on the lens-flare child) -- the lens-flare quads in Win3D mode 8.
    // NOT ScreenQuadEnqueueFlare. No argument is tested.
    void LensFlareDraw(StarFXChild40* flare, ICamera* cam, CStarSphere* sphere, float intensityMul)
    {
        // The shape cached at +0x34; a miss looks the inline name at
        // +0x14 up in DAT_006750a0 as it is (ShapeDB.h:0xf2 warning and 0 when absent).
        TexShape const** const shapeSlot
 = &flare->m_Shape;
        ResolveNamedShape(flare->m_ShapeName, shapeSlot, nullptr);

        // The viewport middle (0.5 is the double DAT_005c75e8), the vertical one through a
        // float.
        int const* const rect = cam->GetViewport();
        float const sunX = sphere->m_ScreenX;
        float const sunY = sphere->m_ScreenY;
        float const sunZ = sphere->m_ScreenZFlat;
        double const midX = (double)(rect[0] + rect[2]) * 0.5;
        float const midY = (float)((double)(rect[3] + rect[1]) * 0.5);

        // Brightness 1 - (1 - intensity)^2 (1.0 is the double DAT_005c89b8).
        double const oneMinusIntensity = 1.0 - (double)sphere->m_Intensity;
        double const brightness = 1.0 - oneMinusIntensity * oneMinusIntensity;

        // The pixel scale clamped to [+0x38, +0x3c]; unordered passes both.
        float scale = sphere->m_PixelScale;
        if (scale > flare->m_MaxRadius)
            scale = flare->m_MaxRadius;
        else if (scale < flare->m_MinRadius)
            scale = flare->m_MinRadius;

        // The half-size base scale * brightness * intensity argument,
        // through a float.
        float const halfBase = (float)((double)scale * brightness *
                                                  (double)intensityMul);

        // Fade 1; with the squared length of (mid - sun, -z) below ((r - l) * 0.1)^2 (double
        // DAT_005c7720, the limit through a float) it is length / limit; unordered keeps 1.
        double const dx = midX - (double)sunX;
        double const dy = (double)midY - (double)sunY;
        double const dz = -(double)sunZ;
        double const tenth = (double)(rect[2] - rect[0]) * 0.1;
        float const limit = (float)(tenth * tenth);
        double const distSq = (dz * dz + dy * dy) + dx * dx;
        float fade = 1.0f;
        if (distSq < (double)limit)
            fade = (float)(distSq / (double)limit);

        // The flare axis (mid - sun) * 3 (DAT_005d4f28), as floats.
        float const axisX = (float)(dx * (double)3.0f);
        float const axisY = (float)(dy * (double)3.0f);

        // No shape -> nothing drawn.
        if (*shapeSlot == nullptr)
            return;

        // The shape's texture (FUN_00425640, frame 0) bound
        // (FUN_004220a0), Begin(8).
        Win3DBindTexture(ResolveShapeTextureHandle(*shapeSlot));
        Win3DBegin(WIN3D_QUADS);

        // Every element pointer in [+4, +8) (the end re-read each pass):
        // colour (+8, +0xc, +0x10, fade * +0x14); centre sun + axis * +0 (the y product through
        // a float first); half size base * +4; the quad (u,v) (0,0) (1,0) (1,1) (0,1) at
        // (x-h,y-h) (x+h,y-h) (x+h,y+h) (x-h,y+h), z 0.
        float** it = flare->beadBegin;
        while (it != flare->beadEnd)
        {
            float const* const elem = *it;
            Win3DColor4f(elem[2], elem[3], elem[4],
                         (float)((double)fade * elem[5]));
            double const along = (double)elem[0];
            float const alongY = (float)((double)axisY * along);
            float const cx =
                (float)((double)axisX * along + (double)sunX);
            float const cy =
                (float)((double)alongY + (double)sunY);
            float const half =
                (float)((double)halfBase * (double)elem[1]);
            float const y0 = (float)((double)cy - half);
            float const x0 = (float)((double)cx - half);
            Win3DTexCoord2f(0.0f, 0.0f);
            Win3DVertex3f(x0, y0, 0.0f);
            Win3DTexCoord2f(1.0f, 0.0f);
            float const x1 = (float)((double)cx + half);
            Win3DVertex3f(x1, y0, 0.0f);
            Win3DTexCoord2f(1.0f, 1.0f);
            float const y1 = (float)((double)cy + half);
            Win3DVertex3f(x1, y1, 0.0f);
            Win3DTexCoord2f(0.0f, 1.0f);
            Win3DVertex3f(x0, y1, 0.0f);
            ++it;
        }

        // FUN_00421690
        Win3DEnd();
    }

    // The two per-slot values FUN_00510990 averages: SunEffect body rim slot i (+0x10) and
    // interior slot i (+0x148), read as floats onto the FPU.
    double CoronaSlotOuter(SunEffectBody const* body, int slot)
    {
        return (double)body->m_Slots[slot].alpha;
    }
    double CoronaSlotInner(SunEffectBody const* body, int slot)
    {
        return (double)body->m_InteriorSlots[slot].alpha;
    }

    // FUN_00510990 (the third argument is never read) -- the spine's intensity, a weighted
    // average of the SunEffect body (sphere +0x14) slots around the spine, left on the FPU.
    // Counts other than 2, 4, 6 and 12 give 0. The
    // wrap tests are retail's own, including the ones that let an index reach 12. No argument
    // is tested.
    double SpineIntensityFromCorona(int spineIndex, int spineCount, float /*Unused*/,
                                    CStarSphere* sphere)
    {
        switch (spineCount)
        {
        case 12:
        {
            // Slot idx + 1 (wrapped only above 12); with the body's lod
            // (+0x2b0) above 2 also the inner value of slot idx, over 2; otherwise over 1.
            int next = spineIndex + 1;
            if (next > 12)
                next -= 12;
            SunEffectBody const* const body = sphere->m_SunBody;
            double const sum = CoronaSlotOuter(body, next);
            if (body->m_LOD <= 2)
                return sum / 1;
            return (sum + CoronaSlotInner(body, spineIndex)) / 2;
        }
        case 4:
        case 6:
        {
            // The base slot ftol(idx * 2) for 6, ftol(idx * 3.0) (double DAT_005db638) for 4.
            double const scaled = (spineCount == 6)
                                      ? (double)spineIndex + spineIndex
                                      : (double)spineIndex * 3.0;
            int const base = (int)scaled;
            // (2 * outer(b+1) + outer(b)) + outer(b+2), b+1 and b+2
            // wrapped only above 12.
            int plus1 = base + 1;
            if (plus1 > 12)
                plus1 -= 12;
            int plus2 = base + 2;
            if (plus2 > 12)
                plus2 -= 12;
            SunEffectBody const* const body = sphere->m_SunBody;
            double sum = CoronaSlotOuter(body, plus1);
            sum = sum + sum;
            sum = sum + CoronaSlotOuter(body, base);
            sum = sum + CoronaSlotOuter(body, plus2);
            // Lod not above 2 -> over 4.
            if (body->m_LOD <= 2)
                return sum / 4;
            // + inner(b-1) (wrapped below 0) + 3 * inner(b) (double
            // DAT_005db638) + inner(b+1) (wrapped above 11), over 9.
            int minus1 = base - 1;
            if (minus1 < 0)
                minus1 += 12;
            int plus1Inner = base + 1;
            if (plus1Inner > 11)
                plus1Inner -= 12;
            sum = sum + CoronaSlotInner(body, minus1);
            sum = sum + CoronaSlotInner(body, base) * 3.0;
            sum = sum + CoronaSlotInner(body, plus1Inner);
            return sum / 9;
        }
        case 2:
        {
            // The base slot ftol(idx * 6.0) (double DAT_005db630).
            int const base = (int)((double)spineIndex * 6.0);
            // b-1 wrapped below 1, b+1 and b+2 wrapped above 12 (the
            // unwrapped b-1 and b+1 are kept for the inner sum).
            int const minus1Raw = base - 1;
            int minus1 = minus1Raw;
            if (minus1 < 1)
                minus1 += 12;
            int const plus1Raw = base + 1;
            int plus1 = plus1Raw;
            if (plus1 > 12)
                plus1 -= 12;
            int const plus2Raw = base + 2;
            int plus2 = plus2Raw;
            if (plus2 > 12)
                plus2 -= 12;
            // ((outer(b-1) + 2 * outer(b)) + 4 * outer(b+1) (double
            // DAT_005db628)) + 2 * outer(b+2), + outer(b+2).
            SunEffectBody const* const body = sphere->m_SunBody;
            double const twice = CoronaSlotOuter(body, base) + CoronaSlotOuter(body, base);
            double sum = CoronaSlotOuter(body, minus1) + twice;
            sum = sum + CoronaSlotOuter(body, plus1) * 4.0;
            sum = sum + (CoronaSlotOuter(body, plus2) + CoronaSlotOuter(body, plus2));
            sum = sum + CoronaSlotOuter(body, plus2);
            // Lod not above 2 -> over 10.
            if (body->m_LOD <= 2)
                return sum / 10;
            // + inner(b-2) (wrapped below 0) + 3 * inner(b-1) (the raw
            // one, wrapped below 0) + 6 * inner(b) + 3 * inner(b+1) (raw, wrapped above 11) +
            // inner(b+2) (wrapped above 11), over 24.
            int minus2 = base - 2;
            if (minus2 < 0)
                minus2 += 12;
            int minus1Inner = minus1Raw;
            if (minus1Inner < 0)
                minus1Inner += 12;
            int plus1Inner = plus1Raw;
            if (plus1Inner > 11)
                plus1Inner -= 12;
            int plus2Inner = plus2Raw;
            if (plus2Inner > 11)
                plus2Inner -= 12;
            sum = sum + CoronaSlotInner(body, minus2);
            sum = sum + CoronaSlotInner(body, minus1Inner) * 3.0;
            sum = sum + CoronaSlotInner(body, base) * 6.0;
            sum = sum + CoronaSlotInner(body, plus1Inner) * 3.0;
            sum = sum + CoronaSlotInner(body, plus2Inner);
            return sum / 24;
        }
        default:
            // 0.0 (DAT_005c7474).
            return 0.0;
        }
    }

    // FUN_00510160 (thiscall on the spines child; the camera is never read) -- the spine strips
    // in Win3D mode 8.
    void SpinesDraw(StarFXChild40* spines, void* /*Cam*/, CStarSphere* sphere, float intensityMul)
    {
        // The blend func is set first, before the shape is resolved, so it is applied even when
        // the shape is missing. No argument test (Sphere->m_SunBody is read as it is).
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_ONE);

        // FUN_00512660 (the out-of-line copy of the same cached find); a null shape leaves.
        TexShape const** shapeSlot = &spines->m_Shape;
        char const* const name = spines->m_ShapeName;
        TexShape const* shape = ResolveNamedShape(name, shapeSlot, nullptr);
        if (shape == nullptr)
            return;

        // The pixel scale clamped to [+0x38, +0x3c]; unordered passes both.
        float scale = sphere->m_PixelScale;
        if (scale > spines->m_MaxRadius)
            scale = spines->m_MaxRadius;
        else if (scale < spines->m_MinRadius)
            scale = spines->m_MinRadius;

        // From the SunEffect body: the inner and outer radius as floats (1.0 / 0.5 are the
        // doubles DAT_005c89b8 / DAT_005c75e8), and the slot-0 alpha.
        float const sunX = sphere->m_ScreenX;
        float const sunY = sphere->m_ScreenY;
        SunEffectBody const* const body = sphere->m_SunBody;
        double const tween = static_cast<double>(body->m_InteriorTween);
        double const bodyScale = static_cast<double>(body->m_RadiusScale);
        float const innerR = static_cast<float>(tween * bodyScale * scale);
        float const outerR =
            static_cast<float>(static_cast<double>(scale) * bodyScale * (tween + 1.0) * 0.5);
        float const alpha0 = body->m_Slots[0].alpha;

        // Element count (+8 - +4) / 0x2c, 0 when +4 is null.
        int count = 0;
        if (spines->spineBegin != nullptr)
            count = (int)(spines->spineEnd - spines->spineBegin) / 0x2c;

        // The shape's texture (FUN_00425640, frame 0) bound, Begin(8) --
        // before the count test, so End always follows.
        Win3DBindTexture(ResolveShapeTextureHandle(shape));
        Win3DBegin(WIN3D_QUADS);

        // Per 0x2c element (cos, sin, length, width, inner rgb, outer rgb,
        // alpha), the base pointer +4 re-read each pass: three quads along the spine -- base ->
        // inner radius -> outer radius -> tip.
        for (int index = 0; index < count; ++index)
        {
            StarSpine const* const elem =
                reinterpret_cast<StarSpine const*>(spines->spineBegin + index * 0x2c);
            double const cos = static_cast<double>(elem->cos);
            double const sin = static_cast<double>(elem->sin);

            // Length and half width on the FPU (-half width also as three
            // float copies), 1 / length unguarded (DAT_005c75dc), the inner / outer fractions as
            // floats.
            double const length = static_cast<double>(scale) * elem->length;
            double const halfW = static_cast<double>(scale) * elem->width * 0.5;
            double const negHalfW = -halfW;
            double const negHalfWF = static_cast<double>(static_cast<float>(negHalfW));
            double const invLength = 1.0 / length;
            float const t0 = static_cast<float>(static_cast<double>(innerR) * invLength);
            float const t1 = static_cast<float>(invLength * static_cast<double>(outerR));

            // The -w edge: base (cos, sin) * 0 terms, inner, outer, tip.
            double const cosZero = static_cast<double>(static_cast<float>(cos * 0.0f));
            float const baseNegX = static_cast<float>((sin * negHalfW + sunX) + cosZero);
            double const sinZero = static_cast<double>(static_cast<float>(sin * 0.0f));
            float const baseNegY = static_cast<float>((negHalfW * cos - sinZero) + sunY);
            double const cosInner = static_cast<double>(static_cast<float>(cos * innerR));
            float const innerNegX = static_cast<float>((negHalfWF * sin + sunX) + cosInner);
            double const sinInner = static_cast<double>(static_cast<float>(sin * innerR));
            float const innerNegY = static_cast<float>((negHalfWF * cos - sinInner) + sunY);
            double const cosOuter = static_cast<double>(static_cast<float>(cos * outerR));
            float const outerNegX = static_cast<float>((negHalfWF * sin + sunX) + cosOuter);
            double const sinOuter = static_cast<double>(static_cast<float>(sin * outerR));
            float const outerNegY = static_cast<float>((negHalfWF * cos - sinOuter) + sunY);
            double const cosTip = static_cast<double>(static_cast<float>(cos * length));
            float const tipNegX = static_cast<float>((negHalfWF * sin + cosTip) + sunX);
            double const sinTip = static_cast<double>(static_cast<float>(sin * length));
            float const tipNegY = static_cast<float>((negHalfWF * cos - sinTip) + sunY);

            // The +w edge; sin * w is used unrounded once, then as
            // a float; cos * w stays on the FPU.
            double const sinHalfW = sin * halfW;
            double const sinHalfWF = static_cast<double>(static_cast<float>(sinHalfW));
            double const cosHalfW = cos * halfW;
            float const basePosX = static_cast<float>((sinHalfW + sunX) + cosZero);
            float const basePosY = static_cast<float>((cosHalfW - sinZero) + sunY);
            float const innerPosX = static_cast<float>((sinHalfWF + sunX) + cosInner);
            float const innerPosY = static_cast<float>((cosHalfW - sinInner) + sunY);
            float const outerPosX = static_cast<float>((sinHalfWF + sunX) + cosOuter);
            float const outerPosY = static_cast<float>((cosHalfW - sinOuter) + sunY);
            float const tipPosX = static_cast<float>((sinHalfWF + cosTip) + sunX);
            float const tipPosY = static_cast<float>((cosHalfW - sinTip) + sunY);

            // alpha = ((1 - blend) * intensity + spine * blend) * Alpha
            // * the intensity argument (DAT_0061346c blend; the spine value from FUN_00510990 on
            // the FPU), as a float.
            double const spine = SpineIntensityFromCorona(index, count, alpha0, sphere);
            double const blend = static_cast<double>(SPINE_BLEND);
            float const alpha = static_cast<float>(
                ((1.0 - blend) * sphere->m_Intensity + spine * blend) * elem->alpha * intensityMul);

            // The texture u at the inner / outer fraction,
            // t * u1 + u0 * (1 - t), as floats.
            double const oneMinusT0 = 1.0 - static_cast<double>(t0);
            float const uInner = static_cast<float>(static_cast<double>(t0) * shape->m_U1 +
                                                    static_cast<double>(shape->m_U0) * oneMinusT0);
            double const oneMinusT1 = 1.0 - static_cast<double>(t1);
            float const uOuter = static_cast<float>(static_cast<double>(t1) * shape->m_U1 +
                                                    static_cast<double>(shape->m_U0) * oneMinusT1);

            // The colour lerps inner -> outer at the two fractions, with
            // retail's float roundings.
            double const t0Outer0 = static_cast<double>(t0) * elem->outerColor.r;
            double const t0Outer1 = static_cast<double>(t0) * elem->outerColor.g;
            double const t0Outer2F = static_cast<double>(static_cast<float>(
                static_cast<double>(t0) * elem->outerColor.b));
            float const innerColR = static_cast<float>(oneMinusT0 * elem->innerColor.r + t0Outer0);
            float const innerColG = static_cast<float>(
                static_cast<double>(static_cast<float>(oneMinusT0 * elem->innerColor.g)) + t0Outer1);
            float const innerColB = static_cast<float>(
                static_cast<double>(static_cast<float>(oneMinusT0 * elem->innerColor.b)) + t0Outer2F);
            double const t1Outer0F = static_cast<double>(static_cast<float>(
                static_cast<double>(t1) * elem->outerColor.r));
            double const t1Outer1F = static_cast<double>(static_cast<float>(
                static_cast<double>(t1) * elem->outerColor.g));
            double const t1Outer2F = static_cast<double>(static_cast<float>(
                static_cast<double>(t1) * elem->outerColor.b));
            float const outerColR = static_cast<float>(oneMinusT1 * elem->innerColor.r + t1Outer0F);
            float const outerColG = static_cast<float>(
                static_cast<double>(static_cast<float>(oneMinusT1 * elem->innerColor.g)) + t1Outer1F);
            float const outerColB = static_cast<float>(
                static_cast<double>(static_cast<float>(oneMinusT1 * elem->innerColor.b)) + t1Outer2F);
            float const innerAlpha =
                static_cast<float>(static_cast<double>(alpha) * static_cast<double>(alpha0));

            // Quad 1, base -> inner radius (base colour at alpha 0).
            Win3DTexCoord2f(shape->m_U0, shape->m_V0);
            Win3DColor4f(elem->innerColor.r, elem->innerColor.g, elem->innerColor.b, 0.0f);
            Win3DVertex3f(baseNegX, baseNegY, 0.0f);
            Win3DTexCoord2f(uInner, shape->m_V0);
            Win3DColor4f(innerColR, innerColG, innerColB, innerAlpha);
            Win3DVertex3f(innerNegX, innerNegY, 0.0f);
            Win3DTexCoord2f(uInner, shape->m_V1);
            Win3DColor4f(innerColR, innerColG, innerColB, innerAlpha);
            Win3DVertex3f(innerPosX, innerPosY, 0.0f);
            Win3DTexCoord2f(shape->m_U0, shape->m_V1);
            Win3DColor4f(elem->innerColor.r, elem->innerColor.g, elem->innerColor.b, 0.0f);
            Win3DVertex3f(basePosX, basePosY, 0.0f);

            // Quad 2, inner -> outer radius.
            Win3DTexCoord2f(uInner, shape->m_V0);
            Win3DColor4f(innerColR, innerColG, innerColB, innerAlpha);
            Win3DVertex3f(innerNegX, innerNegY, 0.0f);
            Win3DTexCoord2f(uOuter, shape->m_V0);
            Win3DColor4f(outerColR, outerColG, outerColB, alpha);
            Win3DVertex3f(outerNegX, outerNegY, 0.0f);
            Win3DTexCoord2f(uOuter, shape->m_V1);
            Win3DColor4f(outerColR, outerColG, outerColB, alpha);
            Win3DVertex3f(outerPosX, outerPosY, 0.0f);
            Win3DTexCoord2f(uInner, shape->m_V1);
            Win3DColor4f(innerColR, innerColG, innerColB, innerAlpha);
            Win3DVertex3f(innerPosX, innerPosY, 0.0f);

            // Quad 3, outer radius -> tip (outer colour).
            Win3DTexCoord2f(uOuter, shape->m_V0);
            Win3DColor4f(outerColR, outerColG, outerColB, alpha);
            Win3DVertex3f(outerNegX, outerNegY, 0.0f);
            Win3DTexCoord2f(shape->m_U1, shape->m_V0);
            Win3DColor4f(elem->outerColor.r, elem->outerColor.g, elem->outerColor.b, alpha);
            Win3DVertex3f(tipNegX, tipNegY, 0.0f);
            Win3DTexCoord2f(shape->m_U1, shape->m_V1);
            Win3DColor4f(elem->outerColor.r, elem->outerColor.g, elem->outerColor.b, alpha);
            Win3DVertex3f(tipPosX, tipPosY, 0.0f);
            Win3DTexCoord2f(uOuter, shape->m_V1);
            Win3DColor4f(outerColR, outerColG, outerColB, alpha);
            Win3DVertex3f(outerPosX, outerPosY, 0.0f);
        }

        // FUN_00421690
        Win3DEnd();
    }

    // FUN_0050cd50 — Cam-basis oriented star_glow / star_center triangle fan (world verts).
    void StarGlowDrawBillboard(StarGlowDesc* desc, Vector const* pos, float scale,
                               Vector const* right, Vector const* up, float alpha)
    {
        // The only test is the shape (+0x48); no null tests on the
        // arguments and no shape lookup here (UpdateIntensity LAB_00511690 resolves it).
        TexShape const* shape = desc->m_Shape;
        if (shape == nullptr)
            return;

        Win3DEnable(WIN3D_BLEND);
        if (desc->m_ShapeAlpha == 0)
            Win3DSetBlendFunc(WIN3D_BLEND_ONE, D3DBLEND_INVSRCCOLOR);
        else
            Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
        void* const tex = ResolveShapeTextureHandle(shape);
        Win3DBindTexture(tex);

        Vector rightHalf;
        Vector upHalf;
        Vector tmp;
        ScaleVec3(&tmp.x, &right->x, scale);
        ScaleVec3(&rightHalf.x, &tmp.x, desc->m_Scale);
        ScaleVec3(&tmp.x, &up->x, scale);
        ScaleVec3(&upHalf.x, &tmp.x, desc->m_Scale);

        // Corners (FUN_00423b30 = add, FUN_00423b60 = subtract):
        // C0 = (Pos - R) + U, C1 = (Pos + R) + U, C2 = (Pos + R) - U, C3 = (Pos - R) - U.
        Vector c0;
        Vector c1;
        Vector c2;
        Vector c3;
        SubVec3Local(&tmp, pos, &rightHalf);
        AddVec3Local(&c0, &tmp, &upHalf);
        AddVec3Local(&tmp, pos, &rightHalf);
        AddVec3Local(&c1, &tmp, &upHalf);
        AddVec3Local(&tmp, pos, &rightHalf);
        SubVec3Local(&c2, &tmp, &upHalf);
        SubVec3Local(&tmp, pos, &rightHalf);
        SubVec3Local(&c3, &tmp, &upHalf);

        // Centre = (((C0 + C1) + C2) + C3) * 0.25; the edge midpoints
        // are (C1 + C0), (C2 + C1), (C3 + C2), (C3 + C0), each * 0.5.
        Vector center;
        Vector edge01;
        Vector edge12;
        Vector edge23;
        Vector edge30;
        AddVec3Local(&tmp, &c0, &c1);
        AddVec3Local(&tmp, &tmp, &c2);
        AddVec3Local(&tmp, &tmp, &c3);
        center.x = tmp.x * 0.25f;
        center.y = tmp.y * 0.25f;
        center.z = tmp.z * 0.25f;
        AddVec3Local(&tmp, &c1, &c0);
        edge01.x = tmp.x * 0.5f;
        edge01.y = tmp.y * 0.5f;
        edge01.z = tmp.z * 0.5f;
        AddVec3Local(&tmp, &c2, &c1);
        edge12.x = tmp.x * 0.5f;
        edge12.y = tmp.y * 0.5f;
        edge12.z = tmp.z * 0.5f;
        AddVec3Local(&tmp, &c3, &c2);
        edge23.x = tmp.x * 0.5f;
        edge23.y = tmp.y * 0.5f;
        edge23.z = tmp.z * 0.5f;
        AddVec3Local(&tmp, &c3, &c0);
        edge30.x = tmp.x * 0.5f;
        edge30.y = tmp.y * 0.5f;
        edge30.z = tmp.z * 0.5f;

        float const u0 = shape->m_U0;
        float const v0 = shape->m_V0;
        float const u1 = shape->m_U1;
        float const v1 = shape->m_V1;
        float const um = (u0 + u1) * 0.5f;
        float const vm = (v0 + v1) * 0.5f;

        Win3DBegin(WIN3D_TRIANGLE_FAN);
        Win3DColor4f(desc->m_InnerColor.r, desc->m_InnerColor.g, desc->m_InnerColor.b, alpha);
        Win3DTexCoord2f(um, vm);
        Win3DVertex3f(center.x, center.y, center.z);

        Win3DColor4f(desc->m_OuterColor.r, desc->m_OuterColor.g, desc->m_OuterColor.b, alpha);
        Win3DTexCoord2f(u0, v0);
        Win3DVertex3f(c0.x, c0.y, c0.z);
        Win3DTexCoord2f(um, v0);
        Win3DVertex3f(edge01.x, edge01.y, edge01.z);
        Win3DTexCoord2f(u1, v0);
        Win3DVertex3f(c1.x, c1.y, c1.z);
        Win3DTexCoord2f(u1, vm);
        Win3DVertex3f(edge12.x, edge12.y, edge12.z);
        Win3DTexCoord2f(u1, v1);
        Win3DVertex3f(c2.x, c2.y, c2.z);
        Win3DTexCoord2f(um, v1);
        Win3DVertex3f(edge23.x, edge23.y, edge23.z);
        Win3DTexCoord2f(u0, v1);
        Win3DVertex3f(c3.x, c3.y, c3.z);
        Win3DTexCoord2f(u0, vm);
        Win3DVertex3f(edge30.x, edge30.y, edge30.z);
        Win3DTexCoord2f(u0, v0);
        Win3DVertex3f(c0.x, c0.y, c0.z);
        Win3DEnd();
    }

    int CStarSphere::Load(char const* iniPath, char const* nickname)
    {
        // LAB_00511020. Nothing is null-tested. The result starts at 2 (no matching [star]),
        // becomes 1 when the ini does not open and 0 once the nickname matches.
        int result = 2;
        unsigned char lensFlare = 0;
        unsigned char lensGlow = 0;
        unsigned char starGlow = 0;
        unsigned char spines = 0;

        INIReader reader;
        if (!reader.Open(iniPath, false))
        {
            // The failed open still falls through to FUN_0050d930.
            result = 1;
        }
        else
        {
            // Headers until a "star" (DAT_005caa54) whose values hold a
            // "nickname" equal (DACOM stricmp) to ours; a different nickname goes back to the
            // headers, and so does running out of values.
            bool found = false;
            while (!found && reader.ReadHeader())
            {
                if (!reader.IsHeader("star"))
                    continue;
                while (reader.ReadValue())
                {
                    if (!reader.IsValue("nickname"))
                        continue;
                    found = (_stricmp(nickname, reader.GetValueString()) == 0);
                    break;
                }
            }

            if (found)
            {
                // Result 0, then every value of that section.
                result = 0;
                while (reader.ReadValue())
                {
                    if (reader.IsValue("radius"))
                    {
                        m_Radius = reader.GetValueFloat(0);
                    }
                    else if (starGlow == 0 && reader.IsValue("star_glow"))
                    {
                        // FUN_0050c950; loaded when it returns 0.
                        starGlow = (unsigned char)(
                            m_StarGlow->LoadFromINI(iniPath, reader.GetValueString()) == 0);
                    }
                    else if (reader.IsValue("star_center"))
                    {
                        // The old +0x0c freed when set, a new 0x50 record
                        // (the inline ctor, or 0 when new fails) into +0x0c, FUN_0050c950 on
                        // whatever +0x0c holds; a non-zero result frees it and zeroes +0x0c.
                        if (m_StarCenter != nullptr)
                            operator delete(m_StarCenter);
                        StarGlowDesc* center = static_cast<StarGlowDesc*>(operator new(0x50));
                        if (center != nullptr)
                            center->InitDefaults(0);
                        m_StarCenter = center;
                        if (m_StarCenter->LoadFromINI(iniPath, reader.GetValueString()) != 0)
                        {
                            operator delete(m_StarCenter);
                            m_StarCenter = nullptr;
                        }
                    }
                    else if (lensFlare == 0 && reader.IsValue("lens_flare"))
                    {
                        // FUN_0050f3a0
                        lensFlare = (unsigned char)(
                            m_LensFlare->LensFlareLoadFromINI(iniPath, reader.GetValueString()) == 0);
                    }
                    else if (lensGlow == 0 && reader.IsValue("lens_glow"))
                    {
                        // FUN_0050d420
                        lensGlow = (unsigned char)(
                            m_SunBody->LensGlowLoadFromINI(iniPath, reader.GetValueString()) == 0);
                    }
                    else if (spines == 0 && reader.IsValue("spines"))
                    {
                        // FUN_0050fba0
                        spines = (unsigned char)(
                            m_Spines->SpinesLoadFromINI(iniPath, reader.GetValueString()) == 0);
                    }
                    else if (reader.IsValue("intensity_fade_in"))
                    {
                        // Exactly 0.0 (DAT_005c8ba8) -> 1e-7f.
                        m_IntensityFadeIn = reader.GetValueFloat(0);
                        if (m_IntensityFadeIn == 0.0f)
                            m_IntensityFadeIn = TINY_FADE;
                    }
                    else if (reader.IsValue("intensity_fade_out"))
                    {
                        // The same on +0x24.
                        m_IntensityFadeOut = reader.GetValueFloat(0);
                        if (m_IntensityFadeOut == 0.0f)
                            m_IntensityFadeOut = TINY_FADE;
                    }
                    else if (reader.IsValue("zone_occlusion_fade_in"))
                    {
#if FL_FIX_STAR_ZONE_FADE_KEYS
                        // Retail stores this value into +0x20 (the intensity fade-in,
                        // 0x00511381) and only tests +0x28; the port stores it into +0x28, which
                        // the test and the zone fade read.
                        this->ZoneOcclusionFadeIn = Reader.get_value_float(0);
                        if (this->ZoneOcclusionFadeIn == 0.0f)
                            this->ZoneOcclusionFadeIn = kTinyFade;
#else
                        // Retail quirk: the value goes into +0x20 (the intensity fade-in), then
                        // +0x28 is tested for 0 and only then gets 1e-7f.
                        m_IntensityFadeIn = reader.GetValueFloat(0);
                        if (m_ZoneOcclusionFadeIn == 0.0f)
                            m_ZoneOcclusionFadeIn = TINY_FADE;
#endif
                    }
                    else if (reader.IsValue("zone_occlusion_fade_out"))
                    {
#if FL_FIX_STAR_ZONE_FADE_KEYS
                        // Likewise: retail stores into +0x24 (0x005113b7), the port into +0x2c.
                        this->ZoneOcclusionFadeOut = Reader.get_value_float(0);
                        if (this->ZoneOcclusionFadeOut == 0.0f)
                            this->ZoneOcclusionFadeOut = kTinyFade;
#else
                        // Likewise into +0x24, testing +0x2c.
                        m_IntensityFadeOut = reader.GetValueFloat(0);
                        if (m_ZoneOcclusionFadeOut == 0.0f)
                            m_ZoneOcclusionFadeOut = TINY_FADE;
#endif
                    }
                }
            }
        }

        // FUN_0050d930 on every path.
        m_SunBody->BakeCorona();
        return result;
    }

    void CStarSphere::UpdateIntensity(float dt)
    {
        // LAB_00511690 — Dt is stored at +0x60. No `this` test.
        this->m_Dt = dt;
        float const target = 1.0f - m_CoronaOcclusion;
        m_Intensity = ApproachFloat(m_Intensity, target, dt / m_IntensityFadeIn,
                                        dt / m_IntensityFadeOut);
        // m_StarGlow, read without a null test (FUN_00512660).
        ResolveGlowDescShape(m_StarGlow);
        // Then m_StarCenter, only when it exists (the inlined FUN_00420690 / FUN_004206c0 find on
        // the same DB).
        if (m_StarCenter != nullptr)
            ResolveGlowDescShape(m_StarCenter);
    }

    void CStarSphere::DrawBillboard(CSpaceCamera* cam, float a, float b)
    {
        // LAB_005118d0. No option gates and no null tests in
        // retail: only the DAT_00613470 byte.
        if (g_StarBillboardEnabled == 0)
            return;

        Win3DDisable(WIN3D_CULL_FACE);  // FUN_00421ed0(0xb44)
        Win3DDisable(WIN3D_DEPTH_TEST); // FUN_00421ed0(0xb71)
        Win3DSetDepthWrite(0);         // FUN_00422190(0)

        // The far plane pushed to 250000 (FUN_0040fb60 with DAT_00610534) and the camera
        // applied (FUN_00422950).
        CSpaceCamera* const spaceCam = cam;
        ICamera* const camera = AsCamera(spaceCam);
        float const savedNear = camera->GetZNear();
        float const savedFar = camera->GetZFar();
        spaceCam->m_ZNear = savedNear;
        spaceCam->m_ZFar = 250000.0f;
        Win3DApplyCamera(camera);

        // The owner's position.
        float const* const ownerPos = (float const*)&m_Owner->GetPosition();
        Vector pos = {ownerPos[0], ownerPos[1], ownerPos[2]};

        // The unit direction from the camera. The z difference is stored as a float and squared
        // against its stored copy; the others
        // stay on the FPU.
        const Vector* const camPos = camera->GetPosition();
        double const dx = (double)pos.x - camPos->x;
        double const dy = (double)pos.y - camPos->y;
        double const dzExt = (double)pos.z - camPos->z;
        float const dzF = (float)dzExt;
        double const sumSq = dzExt * dzF + dy * dy + dx * dx;
        float const invLen = (float)(1.0 / sqrt(sumSq));
        float const dirX = (float)(dx * invLen);
        float const dirY = (float)(dy * invLen);
        float const dirZ = (float)((double)dzF * invLen);

        // R = Dir x (m[1], m[4], m[7]) of the camera orientation,
        // normalised; the z term stays on the FPU through the length.
        const Matrix* const m = camera->GetOrientation();
        double const m1 = m->e[0][1];
        double const m4 = m->e[1][1];
        double const m7 = m->e[2][1];
        float const rxRaw = (float)(dirY * m7 - m4 * dirZ);
        float const ryRaw = (float)(dirZ * m1 - m7 * dirX);
        double const rzExt = m4 * dirX - dirY * m1;
        double const sumR = rzExt * rzExt + (double)ryRaw * ryRaw +
                            (double)rxRaw * rxRaw;
        double const invR = 1.0 / sqrt(sumR);
        Vector right;
        right.x = (float)(rxRaw * invR);
        right.y = (float)(ryRaw * invR);
        right.z = (float)(rzExt * invR);

        // U = R x Dir.
        Vector up;
        up.x = (float)((double)right.y * dirZ -
                                   (double)right.z * dirY);
        up.y = (float)((double)right.z * dirX -
                                   (double)dirZ * right.x);
        up.z = (float)((double)dirY * right.x -
                                   (double)right.y * dirX);

        // The quad scale is Radius * B.
        float const scale = (float)((double)m_Radius * b);

        // FUN_0050cd50 on the star_glow -- U is its 2nd vector argument, R its 3rd, which is the
        // port's (Right = R, Up = U) naming. No null test on the star_glow.
        StarGlowDrawBillboard(m_StarGlow, &pos, scale, &right, &up, a);
        // The star_center when present, with A * A.
        if (m_StarCenter != nullptr)
        {
            float const alphaSq = (float)((double)a * a);
            StarGlowDrawBillboard(m_StarCenter, &pos, scale, &right, &up, alphaSq);
        }

        // Near / far back, the camera applied, then the states back.
        spaceCam->m_ZNear = savedNear;
        spaceCam->m_ZFar = savedFar;
        Win3DApplyCamera(camera);
        Win3DSetDepthWrite(1);        // FUN_00422190(1)
        Win3DEnable(WIN3D_DEPTH_TEST); // FUN_00421dd0(0xb71)
        Win3DEnable(WIN3D_CULL_FACE);  // FUN_00421dd0(0xb44)
    }

    void CStarSphere::DrawSimple(CSpaceCamera* cam)
    {
        // LAB_00511b70: no tests.
        DrawBillboard(cam, 1.0f, 1.0f);
    }

    // LAB_00511ca0 (vtable slot 4). Retail tests neither the sphere, the camera, the owner,
    // m_SunBody nor Spines. The
    // step it uses is the Dt stored at +0x60 by UpdateIntensity; its own second stack argument
    // (declared here as Dt) is never read.
    void CStarSphere::Draw(CSpaceCamera* cam, float dt)
    {
        (void)dt;
        ICamera* const camera = cam;

        // [EFFECTS], SUN and SUN_EFFECTS, in that order; any zero returns.
        if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
            return;
        if (GetGameOption(GAME_OPT_SUN) == 0)
            return;
        if (GetGameOption(GAME_OPT_SUN_EFFECTS) == 0)
            return;
        // DAT_0067509c less than or equal to 0 returns; greater or unordered go on.
        if (g_SunEffectQuality <= 0.0f)
            return;

        // Zone occlusion +0x34 approaches FUN_00511b90's factor. Up (target > current) steps
        // Dt/+0x2c and clamps when the sum > target; down (only an ordered target < current)
        // steps Dt/+0x28 and clamps when the difference < target. The sum is compared
        // unrounded.
        double const zoneTarget = ZoneOcclusionFactor(cam);
        if (zoneTarget > m_ZoneOcclusion)
        {
            double const next =
                (double)this->m_Dt / m_ZoneOcclusionFadeOut + m_ZoneOcclusion;
            m_ZoneOcclusion = (float)next;
            if (next > zoneTarget)
                m_ZoneOcclusion = (float)zoneTarget;
        }
        else if (zoneTarget < m_ZoneOcclusion)
        {
            double const next =
                m_ZoneOcclusion - (double)this->m_Dt / m_ZoneOcclusionFadeIn;
            m_ZoneOcclusion = (float)next;
            if (next < zoneTarget)
                m_ZoneOcclusion = (float)zoneTarget;
        }
        // Only an ordered +0x34 < 1 goes on.
        if (!(m_ZoneOcclusion < 1.0f))
            return;

        // DAT_00675198 = 0.
        float const* const ownerPos = OwnerGetWorldPos(m_Owner);
        Vector localPos;
        localPos = {ownerPos[0], ownerPos[1], ownerPos[2]};
        float const radius = this->m_Radius;
        g_SunRayQueryCount = 0;

        // +0x68 = the position in view space through the lazily acquired math engine
        // DAT_00675194.
        Transform const* const view =
            camera->GetViewTransform();
        if (g_SunRayMath == nullptr)
            g_SunRayMath = Acquire3DMathEngine();
        Vector viewPos;
        g_SunRayMath->TransformXform(viewPos, *view, localPos);
        m_WorldPos = viewPos;

        // 1.0 is the double DAT_005c89b8.
        m_CoronaOcclusion =
            (float)(1.0 - (double)SunBodyComputeCoronaFactor(m_SunBody));

        // Project takes the untransformed position, not +0x68.
        SunEffectBody* const body = m_SunBody;
        if ((unsigned char)camera->Project(&this->m_ScreenX, &this->m_ScreenY,
                                                       &m_ScreenDepth, &localPos) == 0)
        {
            // Off screen. Only an ordered +0x38 < 1 goes on; then every
            // corona slot goes through FUN_00512460(1.0, Dt/+0x2e8, Dt/+0x2ec, 1.0), both steps
            // spilled to float, and the Draw returns.
            if (!(m_CoronaOcclusion < 1.0f))
                return;
            float const stepUp = this->m_Dt / body->m_GlowFadeIn;
            float const stepDown = this->m_Dt / body->m_GlowFadeOut;
            for (int i = 0; i < 13; ++i)
                CoronaSlotApproachAlpha(&body->m_Slots[i], 1.0f, stepUp, stepDown, 1.0f);
            for (int i = 0; i < 12; ++i)
                CoronaSlotApproachAlpha(&body->m_InteriorSlots[i], 1.0f, stepUp, stepDown, 1.0f);
            return;
        }

        // Depth < 0.1f (DAT_005d3ee0; ordered) becomes 0.1f.
        m_ScreenZFlat = 0.0f;
        if (m_ScreenDepth < 0.1f)
            m_ScreenDepth = 0.1f;

        // XScaleOverNear is called first and rounded to a float.
        float const xScale = (float)camera->GetXScaleOverNear();
        double const zNear = camera->GetZNear();
        m_PixelScale = (float)(
            (zNear * xScale) * ((double)radius / m_ScreenDepth));

        // Viewport W = r - l + 1, H = b - t + 1; FUN_004221f0(l, r, b, t, -1.0f, 0.0f).
        int const* const vp = camera->GetViewport();
        int const width = vp[2] - vp[0] + 1;
        int const height = vp[3] - vp[1] + 1;
        Win3DSetProjection((float)vp[0], (float)vp[2],
                           (float)vp[3], (float)vp[1], -1.0f, 0.0f);

        // View z >= 0 returns; less or unordered go on.
        if (m_WorldPos.z >= 0.0f)
            return;

        float const screenX = this->m_ScreenX;
        float const screenY = this->m_ScreenY;

        // The body's box. R is stored as float; the compare against 50.0f (DAT_005d440c) uses
        // the unrounded value, and only an ordered R < 50 becomes 50. On screen = X > -R,
        // W + R > X, Y > -R, H + R > Y, each an ordered "greater".
        double const bodyExtent =
            (double)body->m_RadiusScale * m_PixelScale * 2.0;
        float bodyR = (float)bodyExtent;
        if (bodyExtent < 50.0)
            bodyR = 50.0f;
        float const bodyNegR = -bodyR;
        bool const bodyOnScreen = screenX > bodyNegR &&
                                   (double)width + bodyR > screenX &&
                                   screenY > bodyNegR &&
                                   (double)height + bodyR > screenY;

        // The largest Length over the Spines (+0x1c) element array
        // (begin +0x04, end +0x08, stride 0x2c), walked while begin is non-null and the index
        // is below the element count. A new value replaces the running maximum unless the
        // maximum is strictly greater, so NaN replaces it.
        double spinesMax
 = 0.0;
        for (unsigned index = 0;; ++index)
        {
            unsigned char* const begin = m_Spines->spineBegin;
            if (begin == nullptr)
                break;
            unsigned char* const end = m_Spines->spineEnd;
            int const count = (int)((end - begin) / 0x2c);
            if (index >= (unsigned)count)
                break;
            double const value = reinterpret_cast<StarSpine*>(begin + index * 0x2c)->length;
            if (!(spinesMax > value))
                spinesMax = value;
        }

        // The same four tests with R2 = float(max * +0x88).
        float const spinesR = (float)(spinesMax * m_PixelScale);
        float const spinesNegR = -spinesR;
        bool const spinesOnScreen = screenX > spinesNegR &&
                                     (double)width + spinesR > screenX &&
                                     screenY > spinesNegR &&
                                     (double)height + spinesR > screenY;

        if (bodyOnScreen)
        {
            // FUN_0050da20
            SunBodyUpdateOcclusion(body, cam, this, this->m_Dt);
        }
        else if (!spinesOnScreen)
        {
            // Neither on screen. Only an ordered +0x38 < 1 goes on;
            // the corona slots fade toward 0 with 5.0f (DAT_005d8464) / +0x2e8 up and
            // 5.0f / +0x2ec down, both kept on the FPU, and the Draw returns without drawing.
            if (!(m_CoronaOcclusion < 1.0f))
                return;
            double const stepUp = 5.0 / body->m_GlowFadeIn;
            double const stepDown = 5.0 / body->m_GlowFadeOut;
            FadeCoronaSlotsToZero(body, stepUp, stepDown);
            return;
        }
        else
        {
            // Only the spines on screen. When +0x38 < 1 (ordered) the same fade with Dt/+0x2e8
            // (spilled to float) up and Dt/+0x2ec
            // (kept on the FPU) down; then the draw.
            if (m_CoronaOcclusion < 1.0f)
            {
                float const stepUp = this->m_Dt / body->m_GlowFadeIn;
                double const stepDown =
                    (double)this->m_Dt / body->m_GlowFadeOut;
                FadeCoronaSlotsToZero(body, stepUp, stepDown);
            }
        }

        // FUN_00421dd0(0xbe2), FUN_00421ed0(0xb44), FUN_00421ed0(0xb71).
        Win3DEnable(WIN3D_BLEND);
        Win3DDisable(WIN3D_CULL_FACE);
        Win3DDisable(WIN3D_DEPTH_TEST);

        // Spines on screen and DAT_00613471 -> FUN_00510160(Cam, this,
        // 1 - +0x34).
        if (spinesOnScreen && g_StarSpinesEnabled != 0)
            SpinesDraw(m_Spines, cam, this, 1.0f - m_ZoneOcclusion);
        // Body on screen and DAT_00613472 -> FUN_0050e6f0(Cam, this,
        // 1 - +0x34). The port's SunBodyDrawCorona takes no camera argument.
        if (bodyOnScreen && g_StarCoronaDrawEnabled != 0)
            SunBodyDrawCorona(body, this, 1.0f - m_ZoneOcclusion);

        // FUN_00421dd0(0xb71), FUN_00421dd0(0xb44),
        // FUN_00421ed0(0xbe2), FUN_00422950(Cam).
        Win3DEnable(WIN3D_DEPTH_TEST);
        Win3DEnable(WIN3D_CULL_FACE);
        Win3DDisable(WIN3D_BLEND);
        Win3DApplyCamera(camera);
    }

    void CStarSphere::DrawFlare(CSpaceCamera* cam, float dt)
    {
        // LAB_005124f0 -- quality and occlusion gates, then the Win3D ortho box and
        // FUN_0050f850. No test of `this`, the camera or the flare child.
        // DAT_0067509c <= 0 returns (a NaN quality goes on).
        if (g_SunEffectQuality <= 0.0f)
            return;
        // The dt argument becomes float((1.0 - +0x34) * dt); only a product with +0x64 strictly
        // above 0 goes on. The stored value
        // (without +0x64) is what the flare receives.
        double const fadedExt = (1.0 - m_ZoneOcclusion) * dt;
        float const faded = (float)fadedExt;
        if (!(fadedExt * m_Intensity > 0.0))
            return;
        // Only an ordered +0x70 < 0 goes on.
        if (!(m_WorldPos.z < 0.0f))
            return;

        // Enable 0xbe2, blend (5, 2), Disable 0xb44, Disable 0xb71.
        Win3DEnable(WIN3D_BLEND);
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_ONE);
        Win3DDisable(WIN3D_CULL_FACE);
        Win3DDisable(WIN3D_DEPTH_TEST);

        // The camera's viewport rect into FUN_004221f0(left,
        // right, bottom, top, -1.0f, 0).
        ICamera* const camera = cam;
        int const* const vp = camera->GetViewport();
        Win3DSetProjection((float)vp[0], (float)vp[2],
                           (float)vp[3], (float)vp[1], -1.0f, 0.0f);

        // DAT_00613473 -> FUN_0050f850 on the lens flare.
        if (g_StarLensFlareEnabled != 0)
            LensFlareDraw(m_LensFlare, camera, this, faded);

        // Enable 0xb71, Enable 0xb44, Disable 0xbe2, FUN_00422950(camera).
        Win3DEnable(WIN3D_DEPTH_TEST);
        Win3DEnable(WIN3D_CULL_FACE);
        Win3DDisable(WIN3D_BLEND);
        Win3DApplyCamera(camera);
    }

// -------------------------------------------------------------------- FUN_004215b0

void Win3DIdentityRotation3X3(Matrix* out)
{
    if (out == nullptr)
        return;
    MatrixSetIdentity(*out);
}

// -------------------------------------------------------------------- FUN_00422690

namespace
{
    // DAT_00664988 -- FUN_00422690's own lazily acquired 3DMathEngine (FUN_005b73e0).
    CI3DMathEngine* g_Win3DModelviewMath = nullptr;
}

void Win3DBindModelview(ICamera* objectOrNull, Transform const* xform)
{
    // FUN_00422690. ObjectOrNull is a camera-shaped object: its vt+0x40 is the view transform
    // getter.

    Transform local;
    Transform const* src = xform;
    // Port-only: without a camera the matrix is the modelview as it stands (the Win3D camera
    // is the identity), so a shifted HUD window's shear goes onto it here (retail passes Xform
    // through unchanged).
    Transform sheared;
    if (objectOrNull == nullptr &&
        WidescreenHUDShearModelview(xform, &sheared))
        src = &sheared;
    if (objectOrNull != nullptr)
    {
        // Local = MulTransform(view, Xform).
        Transform const* const view =
            (objectOrNull)->GetViewTransform();
        if (g_Win3DModelviewMath == nullptr)
            g_Win3DModelviewMath = Acquire3DMathEngine();
        g_Win3DModelviewMath->MulTransform(local, *view, *xform);
        src = &local;
    }

    // Into DAT_006648dc.
    g_Win3DModelview = *src;

    // GetPipelineState(7), out preset 1.
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int viewspace = 1;
    pipe->GetPipelineState(PIPELINE_STATE_VIEWSPACE, &viewspace);
    if (viewspace != 0)
    {
        pipe->SetModelview(&g_Win3DModelview);
        return;
    }

    if (objectOrNull != nullptr)
    {
        // SetView with a second view-transform call.
        Transform const* const view =
            (objectOrNull)->GetViewTransform();
        pipe->SetView(view);
    }
    else
    {
        // Identity rotation, zero translation.
        Transform ident;
        TransformSetIdentity(ident);
        pipe->SetView(&ident);
    }
    // SetWorld with the caller's Xform, not the product.
    pipe->SetWorld(objectOrNull == nullptr ? src : xform);
}

// -------------------------------------------------------------------- FUN_0050d300

SunEffectBody* SunEffectBody::Init()
{
    // The 13 rim slots (retail walks a pointer at +8 of each), then the 12 interior slots:
    // position and UV 0, alpha 1.0f; the touched bytes are left alone.
    for (int i = 0; i < 13; ++i)
    {
        SunCoronaSlot* const slot = &m_Slots[i];
        slot->v = 0.0f;
        slot->u = 0.0f;
        slot->y = 0.0f;
        slot->x = 0.0f;
        slot->alpha = 1.0f;
    }
    for (int i = 0; i < 12; ++i)
    {
        SunCoronaSlot* const slot = &m_InteriorSlots[i];
        slot->v = 0.0f;
        slot->u = 0.0f;
        slot->y = 0.0f;
        slot->x = 0.0f;
        slot->alpha = 1.0f;
    }
    for (int i = 0; i < 12; ++i)
        m_EdgeFlags[i] = 1;
    m_ShapeLen = 0;
    m_ShapeName[0] = 0;
    m_InnerColor.r = 1.0f;
    m_InnerColor.g = 1.0f;
    m_InnerColor.b = 1.0f;
    m_InteriorColor.r = 1.0f;
    m_InteriorColor.g = 1.0f;
    m_InteriorColor.b = 1.0f;
    m_OuterColor.r = 1.0f;
    m_OuterColor.g = 1.0f;
    m_OuterColor.b = 1.0f;
    m_InteriorRayTween = 1.0f;
    m_GlowFadeIn = 0.25f; // 0x3e800000
    m_GlowFadeOut = 0.25f;
    m_ShapeAlpha = 0;
    m_Shape = nullptr;
    m_LOD = 0;
    m_LODReduction = 0;
    m_InteriorTween = 0.5f; // 0x3f000000
    m_RadiusScale = 2.0f;  // 0x40000000
    m_MaxLOD = 5;
    m_LODPixelThresholds[0] = 8;
    m_LODPixelThresholds[1] = 15;
    m_LODPixelThresholds[2] = 25;
    m_LODPixelThresholds[3] = 40;
    m_LODPixelThresholds[4] = 60;

    return this;
}

// -------------------------------------------------------------------- FUN_0050c950

int StarGlowDesc::LoadFromINI(char const* iniPath, char const* nickname)
{
    if (iniPath == nullptr || nickname == nullptr)
        return 1;

    INIReader reader;
    if (!reader.Open(iniPath, false))
        return 1;

    bool found = false;
    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("star_glow"))
            continue;
        bool nickFlag = false;
        while (reader.ReadValue())
        {
            if (!reader.IsValue("nickname"))
                continue;
            char const* nick = reader.GetValueString();
            if (nick != nullptr && _stricmp(nick, nickname) == 0)
                nickFlag = true;
            break;
        }
        if (!nickFlag)
            continue;
        found = true;
        while (reader.ReadValue())
        {
            if (reader.IsValue("shape"))
            {
                char const* shape = reader.GetValueString();
                if (shape == nullptr)
                {
                    m_ShapeLen = 0;
                    m_ShapeName[0] = '\0';
                }
                else
                {
                    m_ShapeLen = CopyBoundedString(m_ShapeName, 0x20, shape);
                }
            }
            else if (reader.IsValue("scale"))
            {
                m_Scale = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("inner_color"))
            {
                float const g = reader.GetValueFloat(1);
                float const r = reader.GetValueFloat(0);
                float const b = reader.GetValueFloat(2);
                m_InnerColor.r = r;
                m_InnerColor.g = g;
                m_InnerColor.b = b;
            }
            else if (reader.IsValue("outer_color"))
            {
                float const g = reader.GetValueFloat(1);
                float const r = reader.GetValueFloat(0);
                float const b = reader.GetValueFloat(2);
                m_OuterColor.r = r;
                m_OuterColor.g = g;
                m_OuterColor.b = b;
            }
            else if (reader.IsValue("alpha"))
            {
                m_Alpha = reader.GetValueFloat(0);
            }
        }
        break;
    }
    reader.Close();
    return found ? 0 : 1;
}

// -------------------------------------------------------------------- FUN_0050d420

int SunEffectBody::LensGlowLoadFromINI(char const* iniPath, char const* nickname)
{
    if (iniPath == nullptr || nickname == nullptr)
        return 1;

    INIReader reader;
    if (!reader.Open(iniPath, false))
        return 1;

    bool found = false;
    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("lens_glow"))
            continue;
        bool nickFlag = false;
        while (reader.ReadValue())
        {
            if (!reader.IsValue("nickname"))
                continue;
            char const* nick = reader.GetValueString();
            if (nick != nullptr && _stricmp(nick, nickname) == 0)
                nickFlag = true;
            break;
        }
        if (!nickFlag)
            continue;
        found = true;
        while (reader.ReadValue())
        {
            if (reader.IsValue("shape"))
            {
                char const* shape = reader.GetValueString();
                if (shape == nullptr)
                {
                    m_ShapeLen = 0;
                    m_ShapeName[0] = 0;
                }
                else
                {
                    // FUN_00417c50 into +0x2c0; length at +0x2bc.
                    unsigned const len =
                        CopyBoundedString(m_ShapeName, 0x20, shape);
                    m_ShapeLen = len;
                }
            }
            else if (reader.IsValue("radius_scale"))
            {
                m_RadiusScale = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("inner_color"))
            {
                float const g = reader.GetValueFloat(1);
                float const r = reader.GetValueFloat(0);
                float const b = reader.GetValueFloat(2);
                m_InnerColor.r = r;
                m_InnerColor.g = g;
                m_InnerColor.b = b;
            }
            else if (reader.IsValue("outer_color"))
            {
                float const g = reader.GetValueFloat(1);
                float const r = reader.GetValueFloat(0);
                float const b = reader.GetValueFloat(2);
                m_OuterColor.r = r;
                m_OuterColor.g = g;
                m_OuterColor.b = b;
            }
            else if (reader.IsValue("glow_fade_in_seconds"))
            {
                m_GlowFadeIn = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("glow_fade_out_seconds"))
            {
                m_GlowFadeOut = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("interior_tween"))
            {
                m_InteriorTween = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("interior_ray_tween"))
            {
                m_InteriorRayTween = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("max_LOD"))
            {
                m_MaxLOD =
                    (unsigned)reader.GetValueFloat(0);
            }
        }
        break;
    }
    reader.Close();

    if (found)
    {
        // Post-parse lerp of blended colour at +0x294..+0x29c.
        float const t = m_InteriorTween;
        float const oneMinus = 1.0f - t;
        m_InteriorColor.r =
            oneMinus * m_InnerColor.r +
            t * m_OuterColor.r;
        m_InteriorColor.g =
            oneMinus * m_InnerColor.g +
            t * m_OuterColor.g;
        m_InteriorColor.b =
            oneMinus * m_InnerColor.b +
            t * m_OuterColor.b;
    }
    return found ? 0 : 1;
}

// -------------------------------------------------------------------- FUN_0050f340 / 0050fb50

void StarFXChild40::LensFlareFree()
{
    // FUN_0050f340 — free bead pointers then the pointer array.
    float** begin = beadBegin;
    float** end = beadEnd;
    if (begin != nullptr)
    {
        for (float** it = begin; it != end; ++it)
        {
            if (*it != nullptr)
                operator delete(*it);
        }
        operator delete(begin);
    }
    beadBegin = nullptr;
    beadEnd = nullptr;
    beadCapacity = nullptr;
    m_Shape = nullptr;
}

void StarFXChild40::SpinesFree()
{
    // FUN_0050fb50 — contiguous 0x2c array; reset end=begin, clear shape.
    spineEnd = spineBegin;
    m_Shape = nullptr;
    m_ShapeLen = 0;
    m_ShapeName[0] = 0;
    void* const begin = spineBegin;
    if (begin != nullptr)
        operator delete(begin);
    spineBegin = nullptr;
    spineEnd = nullptr;
    spineCapacity = nullptr;
}

static void FlarePushBead(StarFXChild40* flare, float const values[6])
{
    // FUN_00537260 — push float[6]* into [+4,+8) pointer vector.
    float** begin = flare->beadBegin;
    float** end = flare->beadEnd;
    float** cap = flare->beadCapacity;
    if (end == cap)
    {
        int const oldCount = (begin != nullptr) ? (int)(end - begin) : 0;
        int const newCap = oldCount > 0 ? oldCount * 2 : 4;
        float** newBegin = static_cast<float**>(operator new(sizeof(float*) * newCap));
        if (newBegin == nullptr)
            return;
        for (int i = 0; i < oldCount; ++i)
            newBegin[i] = begin[i];
        if (begin != nullptr)
            operator delete(begin);
        begin = newBegin;
        end = begin + oldCount;
        cap = begin + newCap;
        flare->beadBegin = begin;
        flare->beadCapacity = cap;
    }
    float* elem = static_cast<float*>(operator new(sizeof(float) * 6));
    if (elem == nullptr)
        return;
    for (int i = 0; i < 6; ++i)
        elem[i] = values[i];
    *end = elem;
    ++end;
    flare->beadEnd = end;
}

static void SpinesPushElem(StarFXChild40* spines, float const elem[11])
{
    // FUN_005126f0 — append one 0x2c record.
    unsigned char* begin = spines->spineBegin;
    unsigned char* end = spines->spineEnd;
    unsigned char* cap = spines->spineCapacity;
    int const stride = 0x2c;
    if (end == cap)
    {
        int const oldBytes = (begin != nullptr) ? (int)(end - begin) : 0;
        int const oldCount = oldBytes / stride;
        int const newCap = oldCount > 0 ? oldCount * 2 : 4;
        unsigned char* newBegin =
            static_cast<unsigned char*>(operator new((size_t)(newCap * stride)));
        if (newBegin == nullptr)
            return;
        if (begin != nullptr && oldBytes > 0)
            memcpy(newBegin, begin, (size_t)oldBytes);
        if (begin != nullptr)
            operator delete(begin);
        begin = newBegin;
        end = begin + oldCount * stride;
        cap = begin + newCap * stride;
        spines->spineBegin = begin;
        spines->spineCapacity = cap;
    }
    memcpy(end, elem, stride);
    end += stride;
    spines->spineEnd = end;
}

// -------------------------------------------------------------------- FUN_0050f3a0

int StarFXChild40::LensFlareLoadFromINI(char const* iniPath, char const* nickname)
{
    if (iniPath == nullptr || nickname == nullptr)
        return 1;

    LensFlareFree();

    INIReader reader;
    if (!reader.Open(iniPath, false))
        return 1;

    bool found = false;
    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("lens_flare"))
            continue;
        bool nickFlag = false;
        while (reader.ReadValue())
        {
            if (!reader.IsValue("nickname"))
                continue;
            char const* nick = reader.GetValueString();
            if (nick != nullptr && _stricmp(nick, nickname) == 0)
                nickFlag = true;
            break;
        }
        if (!nickFlag)
            continue;
        found = true;
        while (reader.ReadValue())
        {
            if (reader.IsValue("bead"))
            {
                float values[6];
                for (int i = 0; i < 6; ++i)
                    values[i] = reader.GetValueFloat(i);
                FlarePushBead(this, values);
            }
            else if (reader.IsValue("min_radius"))
            {
                m_MinRadius = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("max_radius"))
            {
                m_MaxRadius = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("shape"))
            {
                char const* shape = reader.GetValueString();
                if (shape == nullptr)
                {
                    m_ShapeLen = 0;
                    m_ShapeName[0] = 0;
                }
                else
                {
                    // FUN_0050f3a0 inlines FUN_00417c50 here - same semantics.
                    unsigned const len =
                        CopyBoundedString(m_ShapeName, 0x20, shape);
                    m_ShapeLen = len;
                }
            }
        }
        break;
    }
    reader.Close();
    // FUN_00512b00 / 00512a40 / 00512b70 — sort bead pointer vector by pointer address
    // (MSVC insertion/introsort on uint*). Count ≤16 → insertion; else introsort-equivalent.
    {
        float** begin = beadBegin;
        float** end = beadEnd;
        if (begin != nullptr && end != nullptr && end > begin)
        {
            int const count = (int)(end - begin);
            if (count > 1)
            {
                std::sort(begin, end, [](float* a, float* b) -> bool {
                    return reinterpret_cast<uintptr_t>(a) < reinterpret_cast<uintptr_t>(b);
                });
            }
        }
    }
    return found ? 0 : 1;
}

// -------------------------------------------------------------------- FUN_0050fba0

int StarFXChild40::SpinesLoadFromINI(char const* iniPath, char const* nickname)
{
    if (iniPath == nullptr || nickname == nullptr)
        return 1;

    SpinesFree();
    float radiusScale = 1.0f;

    INIReader reader;
    if (!reader.Open(iniPath, false))
        return 1;

    bool found = false;
    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("spines"))
            continue;
        bool nickFlag = false;
        while (reader.ReadValue())
        {
            if (!reader.IsValue("nickname"))
                continue;
            char const* nick = reader.GetValueString();
            if (nick != nullptr && _stricmp(nick, nickname) == 0)
                nickFlag = true;
            break;
        }
        if (!nickFlag)
            continue;
        found = true;
        while (reader.ReadValue())
        {
            if (reader.IsValue("radius_scale"))
            {
                radiusScale = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("shape"))
            {
                char const* shape = reader.GetValueString();
                if (shape == nullptr)
                {
                    m_ShapeLen = 0;
                    m_ShapeName[0] = 0;
                }
                else
                {
                    // FUN_00417c50(this+0x14, 0x20, value).
                    unsigned const len =
                        CopyBoundedString(m_ShapeName, 0x20, shape);
                    m_ShapeLen = len;
                }
            }
            else if (reader.IsValue("min_radius"))
            {
                m_MinRadius = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("max_radius"))
            {
                m_MaxRadius = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("spine"))
            {
                // 9 floats → offsets +8..+0x28; +0/+4 filled with cos/sin below.
                float elem[11];
                memset(elem, 0, sizeof(elem));
                for (int i = 0; i < 9; ++i)
                    elem[2 + i] = reader.GetValueFloat(i);
                SpinesPushElem(this, elem);
            }
        }
        break;
    }
    reader.Close();

    unsigned char* begin = spineBegin;
    unsigned char* end = spineEnd;
    int count = 0;
    if (begin != nullptr)
        count = (int)(end - begin) / 0x2c;
    if (count > 0)
    {
        float const step = (PI * 2.0f) / (float)count;
        float angle = 0.0f;
        for (int i = 0; i < count; ++i)
        {
            StarSpine* const e = reinterpret_cast<StarSpine*>(begin + i * 0x2c);
            e->cos = cosf(angle);
            e->sin = sinf(angle);
            angle += step;
        }
        for (int i = 0; i < count; ++i)
        {
            StarSpine* const e = reinterpret_cast<StarSpine*>(begin + i * 0x2c);
            e->length *= radiusScale;
            e->width *= radiusScale;
        }
    }
    return found ? 0 : 1;
}

// -------------------------------------------------------------------- FUN_0050d930

int SunEffectBody::BakeCorona()
{
    if (this == nullptr)
        return 0;
    SunCoronaSlot* const centre = &m_Slots[0];
    centre->u = 0.5f;
    centre->v = 0.5f;
    centre->x = 0.0f;
    centre->y = 0.0f;
    for (int i = 1; i < 13; ++i)
    {
        float const angle = (float)(i - 1) * 0.5235987901687622f; // pi/6
        float const c = cosf(angle);
        float const s = sinf(angle);
        SunCoronaSlot* const rim = &m_Slots[i];
        rim->x = c;
        rim->y = -s;
        rim->u = (c + 1.0f) * 0.5f;
        rim->v = 0.5f - s * 0.5f;
    }
    // Each interior slot sits interior_tween of the way from the centre to rim slot I + 1.
    float const tween = m_InteriorTween;
    float const oneMinus = 1.0f - tween;
    for (int i = 0; i < 12; ++i)
    {
        SunCoronaSlot* const interior = &m_InteriorSlots[i];
        SunCoronaSlot const* const rim = &m_Slots[i + 1];
        interior->x = oneMinus * centre->x + tween * rim->x;
        interior->y = oneMinus * centre->y + tween * rim->y;
        interior->u = oneMinus * centre->u + tween * rim->u;
        interior->v = oneMinus * centre->v + tween * rim->v;
    }
    return 1;

}

// -------------------------------------------------------------------- FUN_00510f90

void LoadSolarStarArchINI()
{
    // FUN_00510f90 — GetFileSysPath + Pipeline state-4 sandwich around FUN_00425b30 on the
    // star sphere's ShapeDB (DAT_006750a0), with no base filesystem.
    char fullPath[260];
    GetFileSysPath(fullPath, "solar\\StarArch.ini", DALib::g_Data);
    if (DALib::g_Pipeline == nullptr)
        return;
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int saved = 0;
    pipe->GetPipelineState(Render::PIPELINE_STATE_TEXTURE_ALLOW32_BIT, &saved);
    pipe->SetPipelineState(Render::PIPELINE_STATE_TEXTURE_ALLOW32_BIT, 1);
    g_StarSphereShapeDB.Load(fullPath, nullptr);
    pipe->SetPipelineState(Render::PIPELINE_STATE_TEXTURE_ALLOW32_BIT, saved);
}

// -------------------------------------------------------------------- FUN_00511010

void ClearSolarStarArchShapes()
{
    // FUN_00511010 — FUN_00425a20 on DAT_006750a0. Its one caller is the space teardown
    // FUN_0054aec0.
    g_StarSphereShapeDB.Clear();
}

// -------------------------------------------------------------------- FUN_00510d10 / 00510f10

CStarSphere::CStarSphere(IObjInspect* inOwner)
{
    // FUN_00510d10. No test of `this`
    // (its callers construct only a non-null block). Retail writes only the fields below and
    // leaves +0x3c..+0x60 and +0x68..+0x88 as operator new left them; so does the port. The
    // readers: +0x60 (Dt) is read by Draw and written only by UpdateIntensity (the solar's
    // update), so it depends on the frame running an update first, in retail as here;
    // +0x3c..+0x5c has no reader; +0x68..+0x80 are written by Draw (+0x68..+0x70 always, +0x78..+0x80 by the
    // camera's Project) before DrawFlare reads +0x70. One retail read precedes every write:
    // when the very first Draw's Project fails with the star in front (+0x70 < 0), DrawFlare's
    // FUN_0050f850 reads +0x84 / +0x88 that only a successful Project path writes.
    m_Owner = inOwner;
    m_Radius = 1000.0f; // 0x447a0000

    SunEffectBody* body = static_cast<SunEffectBody*>(operator new(0x30c));
    if (body != nullptr)
        body->Init();
    m_SunBody = body;

    // Ctor allocates two 0x40 children (lens_flare defaults 5/800, spines 1/1000).
    m_LensFlare = AllocChild40(5.0f, 800.0f);   // 0x40a00000 / 0x44480000
    m_Spines = AllocChild40(1.0f, 1000.0f);     // 1.0 / 0x447a0000

    m_IntensityFadeIn = 1.0f;
    m_IntensityFadeOut = 1.0f;
    m_ZoneOcclusionFadeIn = 2.0f;
    m_ZoneOcclusionFadeOut = 2.0f;
    m_Field30 = PI;

    StarGlowDesc* glow = static_cast<StarGlowDesc*>(operator new(0x50));
    if (glow != nullptr)
        glow->InitDefaults(0);
    // In retail's order.
    m_StarGlow = glow;
    m_StarCenter = nullptr;
    m_CoronaOcclusion = 0.0f;
    m_ZoneOcclusion = 0.0f;
    m_Intensity = 1.0f;

    // m_SunBody+0x2b8 = ftol((1.0f - DAT_0067509c) * m_SunBody+0x2b4 + 0.5f), all unrounded.
    // m_SunBody is read back with no null check.
    {
        int const maxLOD = m_SunBody->m_MaxLOD;
        double const scaled =
            (1.0 - (double)g_SunEffectQuality) * (double)maxLOD + 0.5;
        m_SunBody->m_LODReduction = (int)scaled;
    }
}

CStarSphere::~CStarSphere()
{
    // FUN_00510f10: no test of `this`; every owned pointer
    // is tested, freed and zeroed in retail's order (+0x10, +0x0c, +0x14, +0x18 via FUN_0050f340,
    // +0x1c via FUN_0050fb50).
    if (m_StarGlow != nullptr)
    {
        operator delete(m_StarGlow);
        m_StarGlow = nullptr;
    }
    if (m_StarCenter != nullptr)
    {
        operator delete(m_StarCenter);
        m_StarCenter = nullptr;
    }
    if (m_SunBody != nullptr)
    {
        operator delete(m_SunBody);
        m_SunBody = nullptr;
    }
    if (m_LensFlare != nullptr)
    {
        m_LensFlare->LensFlareFree(); // FUN_0050f340
        operator delete(m_LensFlare);
        m_LensFlare = nullptr;
    }
    if (m_Spines != nullptr)
    {
        m_Spines->SpinesFree(); // FUN_0050fb50
        operator delete(m_Spines);
        m_Spines = nullptr;
    }
}

// ------------------------------------------------ the star list DAT_0067517c (FUN_0050c580..6e0)

static_assert(sizeof(CStarSphere) == 0x8c, "FUN_0050c630 allocates 0x8c");
static_assert(sizeof(StarSphereListNode) == 0xc, "std::list node 0xc");

namespace
{
    // FUN_0050c580 (static initializer): the self-linked sentinel from operator new(0xc), size
    // 0, then atexit(LAB_0050c5c0). The allocator byte is whatever the initializer's own
    // argument byte held; it is never read.
    // LAB_0050c5c0 (atexit): every node unlinked and freed with the size counting down, then
    // the sentinel freed and both globals zeroed. The spheres themselves are not touched.
    struct StarSphereListOwner
    {
        StarSphereList list;

        StarSphereListOwner()
        {
            list.allocatorByte = 0;
            list.Pad01[0] = 0;
            list.Pad01[1] = 0;
            list.Pad01[2] = 0;
            StarSphereListNode* const sentinel =
                static_cast<StarSphereListNode*>(operator new(sizeof(StarSphereListNode)));
            sentinel->next = sentinel;
            sentinel->prev = sentinel;
            list.sentinel = sentinel;
            list.count = 0;
        }

        ~StarSphereListOwner()
        {
            StarSphereListNode* const sentinel = list.sentinel;
            StarSphereListNode* node = sentinel->next;
            while (node != sentinel)
            {
                StarSphereListNode* const next = node->next;
                node->prev->next = node->next;
                node->next->prev = node->prev;
                operator delete(node);
                list.count -= 1;
                node = next;
            }
            operator delete(sentinel);
            list.sentinel = nullptr;
            list.count = 0;
        }
    };

    StarSphereListOwner g_StarSphereListOwner;
} // namespace

StarSphereList* GetStarSphereList()
{
    // FUN_0050c620
    return &g_StarSphereListOwner.list;
}

Vector* CStarSphere::GetOwnerPosition(Vector* out) const
{
    // FUN_005125f0
    Vector const& pos = static_cast<IObjInspect const*>(m_Owner)->GetPosition();
    *out = pos;
    return out;
}

float CStarSphere::MaxGlowScale() const
{
    // FUN_00512620: the glow's scale (+0x10 -> +0x24, no test of the glow); the centre's scale
    // (+0x0c -> +0x24) or 0 without a centre; the centre's when it is strictly greater; times
    // the radius (+0x08).
    float const glow = m_StarGlow->m_Scale;
    float center = 0.0f;
    if (m_StarCenter != nullptr)
        center = m_StarCenter->m_Scale;
    float const scale = (center > glow) ? center : glow;
    return scale * m_Radius;
}

CStarSphere* StarSphereCreateListed(IObjInspect* owner)
{
    // operator new(0x8c), FUN_00510d10(Owner) on it.
    CStarSphere* const sphere = new CStarSphere(owner);

    // push_back -- the new node's Next is the sentinel, its Prev the old
    // tail (the node itself if the sentinel's Prev were null), the sentinel's Prev and the old
    // tail's Next become the node; the value is stored and the size bumped.
    StarSphereList* const list = &g_StarSphereListOwner.list;
    StarSphereListNode* const sentinel = list->sentinel;
    StarSphereListNode* const node =
        static_cast<StarSphereListNode*>(operator new(sizeof(StarSphereListNode)));
    node->next = sentinel;
    node->prev = sentinel->prev != nullptr ? sentinel->prev : node;
    sentinel->prev = node;
    node->prev->next = node;
    node->sphere = sphere;
    list->count += 1;

    // Returns back() -- the value of the sentinel's Prev.
    return list->sentinel->prev->sphere;
}

void StarSphereDestroyAll()
{
    // Slot 0 with 1 (the deleting destructor) on every non-null element.
    StarSphereList* const list = &g_StarSphereListOwner.list;
    StarSphereListNode* const sentinel = list->sentinel;
    for (StarSphereListNode* node = sentinel->next; node != sentinel; node = node->next)
    {
        if (node->sphere != nullptr)
        {
            delete node->sphere;
        }
    }

    // Every node unlinked and freed, the size counting down.
    StarSphereListNode* node = list->sentinel->next;
    while (node != list->sentinel)
    {
        StarSphereListNode* const next = node->next;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        operator delete(node);
        list->count -= 1;
        node = next;
    }
}
