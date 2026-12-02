// The client asteroid field: ini loading of the field and its bands and billboards, the cube
// map that places real asteroids around the camera, per-frame tick, ambient lighting and draw.
//
// The class is declared in cli_asteroid.h; the per-asteroid game objects are in
// cli_asteroid_med.cpp and cli_asteroid_dynamic.cpp, the billboards in asteroid_billboard.cpp.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp (billboard part in
// SpaceTerrainRenderComp.cpp).

#include "Space/Environment/cli_asteroid.h"

#include "Space/Environment/asteroid_billboard.h"
#include "Space/Environment/cli_asteroid_dynamic.h"
#include "Space/Environment/cli_asteroid_med.h"
#include "Space/Environment/nebula.h" // g_CloudsMath (DAT_00679860), read by the band rings (FUN_0054c8b0)
#include "DALib/DALib.h"
#include "Common/Archetype.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/CmnMisc.h"
#include "Common/Net.h"
#include "Common/Universe.h"
#include "DACOM/IIDs.h"
#include "Common/Graphics/engine_light.h"
#include "Core/game_options.h"
#include "Render/RenderPipeline.h"
#include "Render/IMesh.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"
#include "Render/Slots.h"      // Render::PipelineState
#include "Space/Cameras/space_camera.h"
#include "Space/space_scene_obj_draw.h"
#include "Space/Environment/star_sys.h"
#include "Interface/win3d_immediate.h"
#include "Interface/win3d_render.h"
#include "X86Math/X86Math.h"

#include <list>
#include <math.h>
#include <new>
#include <stdio.h>
#include <string.h>
#include <vector>
#include <windows.h>

// The inlined AsteroidExclusionZoneMgr::set_max_cliasteroid_exclusion_distance of FUN_00524880
// and FUN_00520850: the unrounded distance is squared and rounded to float once. Befriended by
// the class (common_net.h).
struct CliAsteroidExclusionInline
{
    static void SetMaxCliDist(Exclusion::CAsteroidExclusionZoneMgr* mgr, double dist)
    {
        mgr->m_MaxCliDist = (float)(dist * dist);
    }

};

// DAT_005dc374 / DAT_005dc394, copied from the PE.
unsigned const g_RsAsteroidOpaque[7] = {D3DRS_LIGHTING, 1, D3DRS_SPECULARENABLE, 0, D3DRS_ALPHABLENDENABLE, 0, 0};
unsigned const g_RsAsteroidBlend[11] = {D3DRS_LIGHTING, 1, D3DRS_SPECULARENABLE, 0, D3DRS_ALPHABLENDENABLE, 1,
                                       D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0};

namespace
{
    // Retail DAT_00613844 — graphics/detail scalar (default 1.0f in .data).
    float& AsteroidDetailScalar()
    {
        static float detail = 1.0f;
        return detail;
    }

    // DAT_006753c0 / c4 / c8 — a VC6 std::list<CliAsteroid*> (allocator byte, head node, size):
    // XC LAB_0051fe10 (initializer slot .data:0060fa74) builds the self-linked head
    // (operator new(0xc)) with size 0 and registers LAB_0051fe50 with atexit to free the nodes.
    // Fields are appended at the tail and walked head->next forward.
    //
    // LIFETIME. The list is a namespace-scope static on purpose, not a function-local one: it
    // is constructed during CRT start-up, like the XC initializer, so its destructor is
    // registered with atexit before WinMain registers ClientAtExitTeardown (LAB_005b2190).
    // atexit runs in reverse order, so the teardown's SpaceApp::Shutdown -> StarSysLeave ->
    // CliAsteroidDestroyAll still sees a live list. A function-local static would be
    // constructed in game, after that registration, and so destroyed before the teardown.
    std::list<CliAsteroid*> g_CliAsteroidFields;

    std::list<CliAsteroid*>& Registry()
    {
        return g_CliAsteroidFields;
    }

    void CliAsteroidFillMeshDesc(RpVertexSrcDesc* desc, void* verts, unsigned short vertCount);

    // The tint clamp FUN_0054d970 / FUN_0054fee0 inline six times (1.0f at DAT_005c75dc): only
    // "less" keeps V; greater, equal and NaN store 1.0. There is no lower bound.
    float ClampTintUpper(float v)
    {
        if (v < 1.0f)
            return v;
        return 1.0f;
    }

    int FloatToIntTrunc(float v)
    {
        return static_cast<int>(v);
    }

    // ---- Band (FUN_0054c580 / 0054c630 / 0054d970 / 0054dab0) ----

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
    m_CullMode = 0;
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

// Inlined in FUN_00520850: every non-null exclusion band freed, then the vector erased
// (end = begin). The storage is kept.
void CliAsteroid::ClearExclusionBands()
{
    if (m_ExclusionBands.begin == nullptr || m_ExclusionBands.end - m_ExclusionBands.begin <= 0)
        return;

    for (AsteroidBand** it = m_ExclusionBands.begin; it != m_ExclusionBands.end; ++it)
    {
        AsteroidBand* const band = *it;
        if (band != nullptr)
        {
            band->FreeRingMesh();
            operator delete(band);
        }
    }
    m_ExclusionBands.end = m_ExclusionBands.begin;
}

void CliAsteroid::PushExclusionBand(AsteroidBand* band)
{
    size_t count = 0;
    size_t cap = 0;
    if (m_ExclusionBands.begin != nullptr)
    {
        count = (size_t)(m_ExclusionBands.end - m_ExclusionBands.begin);
        cap = (size_t)(m_ExclusionBands.capacity - m_ExclusionBands.begin);
    }
    if (count + 1 > cap)
    {
        size_t newCap = cap == 0 ? 4 : cap * 2;
        AsteroidBand** newBuf =
            static_cast<AsteroidBand**>(operator new(sizeof(AsteroidBand*) * newCap));
        if (m_ExclusionBands.begin != nullptr && count != 0)
            memcpy(newBuf, m_ExclusionBands.begin, count * sizeof(AsteroidBand*));
        operator delete(m_ExclusionBands.begin);
        m_ExclusionBands.begin = newBuf;
        m_ExclusionBands.end = newBuf + count;
        m_ExclusionBands.capacity = newBuf + newCap;
    }
    *m_ExclusionBands.end = band;
    ++m_ExclusionBands.end;
}

// ---- FCliDynamicAsteroid vector (the manager itself is in cli_asteroid_dynamic.cpp) ----

void CliAsteroid::PushDynamicAsteroid(CliDynamicAsteroid* dyn)
{
    size_t count = 0;
    size_t cap = 0;
    if (m_DynamicAsteroids.begin != nullptr)
    {
        count = (size_t)(m_DynamicAsteroids.end - m_DynamicAsteroids.begin);
        cap = (size_t)(m_DynamicAsteroids.capacity - m_DynamicAsteroids.begin);
    }
    if (count + 1 > cap)
    {
        size_t newCap = cap == 0 ? 4 : cap * 2;
        void** newBuf = static_cast<void**>(operator new(sizeof(void*) * newCap));
        if (m_DynamicAsteroids.begin != nullptr && count != 0)
            memcpy(newBuf, m_DynamicAsteroids.begin, count * sizeof(void*));
        operator delete(m_DynamicAsteroids.begin);
        m_DynamicAsteroids.begin = newBuf;
        m_DynamicAsteroids.end = newBuf + count;
        m_DynamicAsteroids.capacity = newBuf + newCap;
    }
    *m_DynamicAsteroids.end = dyn;
    ++m_DynamicAsteroids.end;
}

// Inlined in FUN_00520850: every non-null dynamic asteroid manager destroyed and freed,
// then the vector erased (end = begin). The storage is kept.
void CliAsteroid::ClearDynamicAsteroids()
{
    if (m_DynamicAsteroids.begin == nullptr || m_DynamicAsteroids.end - m_DynamicAsteroids.begin <= 0)
        return;

    for (void** it = m_DynamicAsteroids.begin; it != m_DynamicAsteroids.end; ++it)
    {
        void* const dyn = *it;
        if (dyn != nullptr)
        {
            (static_cast<CliDynamicAsteroid*>(dyn))->Destroy();
            operator delete(dyn);
        }
    }
    m_DynamicAsteroids.end = m_DynamicAsteroids.begin;
}

// Inlined in FUN_00520850: a new manager's tints from the field's -- diffuse (+0xbc) =
// color_shift * the field's diffuse (+0xb4), ambient (+0xc8) = color_shift * the field's
// ambient (+0xc0), both clamped to 1.0 from above only.
void CliDynamicAsteroid::ApplyParentTints(CliAsteroid* parent)
{
    ColorRGB diffuse;
    diffuse.r = parent->m_DiffuseColor0 * m_ColorShift0;
    diffuse.g = m_ColorShift1 * parent->m_DiffuseColor1;
    diffuse.b = m_ColorShift2 * parent->m_DiffuseColor2;
    m_TintedDiffuse0 = diffuse.r;
    m_TintedDiffuse1 = diffuse.g;
    m_TintedDiffuse2 = diffuse.b;

    ColorRGB ambient;
    CliAsteroidMulColor(&ambient, &m_ColorShift0, &parent->m_AmbientColor0);
    m_TintedAmbient0 = ambient.r;
    m_TintedAmbient1 = ambient.g;
    m_TintedAmbient2 = ambient.b;

    CliAsteroidClampColorToOne(&m_TintedDiffuse0);
    CliAsteroidClampColorToOne(&m_TintedAmbient0);
}

namespace
{

    // ---- Billboard block ----

} // namespace

// FUN_00550000 — the two quality scalars, then EnsureRocks, which rebuilds the rock
// array at the new m_QualityA / m_QualityB. Called from the [AsteroidBillboards] header (before
// ParseINI, m_Parsed still 0, so the rebuild only frees) and from the detail slider
// (FCliAsteroid::ApplyDetail).
void AsteroidBillboardBlock::SetQuality(float detail)
{
    // 0.25 at DAT_005c94f8.
    m_QualityA = (1.0f - detail) * 0.25f + detail;
    // d*d stays unrounded; 0.75 at DAT_005c8930.
    double const detailSq = (double)detail * detail;
    m_QualityB = (float)((1.0 - detailSq) * 0.75 + detailSq);
    EnsureRocks();
}

// FUN_0054feb0 — m_NearFadeEnd = max(A, B), m_NearFadeStart = min(A, B). Both callers (the field-ini load
// and FCliAsteroid::ApplyDetail) pass A = m_FillDist*m_FillDetailScale, B = m_CubeSize*1.25 + A.
void AsteroidBillboardBlock::SetFadePlanes(float a, float b)
{
    if (a < b)
    {
        m_NearFadeStart = a;
        m_NearFadeEnd = b;
    }
    else
    {
        m_NearFadeEnd = a;
        m_NearFadeStart = b;
    }
}

// FUN_0054fee0(&m_DiffuseColor0, &m_AmbientColor0) on the billboard block.
void AsteroidBillboardBlock::ApplyTints(ColorRGB const* diffuse, ColorRGB const* ambient)
{
    m_TintedDiffuse0 = ClampTintUpper(m_ColorShift0 * diffuse->r);
    m_TintedDiffuse1 = ClampTintUpper(m_ColorShift1 * diffuse->g);
    m_TintedDiffuse2 = ClampTintUpper(m_ColorShift2 * diffuse->b);
    m_TintedAmbient0 = ClampTintUpper(ambient->r);
    m_TintedAmbient1 = ClampTintUpper(ambient->g);
    m_TintedAmbient2 = ClampTintUpper(ambient->b);
}

// FUN_0054dbe0 — [AsteroidBillboards] values into the +0x19C block; `shape` is found in the
// field's ShapeDB passed as the second argument (retail inlines the find).
void AsteroidBillboardBlock::ParseINI(INIReader& reader, ShapeDB* shapes)
{
    m_FadeDistPercent = 0.3f;
    m_Parsed = 1;

    if (!reader.ReadValue())
        return;

    do
    {
        if (reader.IsValue("shape"))
        {
            char const* name = reader.GetValueString();
            TexShape const* shape = shapes->Find(name);
            this->m_Shape = shape;
        }
        else if (reader.IsValue("count"))
        {
            m_Count = FloatToIntTrunc(reader.GetValueFloat(0));
        }
        else if (reader.IsValue("size"))
        {
            float a = reader.GetValueFloat(0);
            float b = reader.GetValueFloat(1);
            if (b < a)
            {
                float t = a;
                a = b;
                b = t;
            }
            m_SizeMin = a;
            m_SizeMax = b;
        }
        else if (reader.IsValue("start_dist"))
        {
            m_StartDist = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("fade_dist_percent"))
        {
            float v = reader.GetValueFloat(0);
            if (v > 1.0f)
                v = 1.0f;
            else if (v < 0.0f)
                v = 0.0f;
            m_FadeDistPercent = v;
        }
        else if (reader.IsValue("ambient_intensity"))
        {
            m_AmbientIntensity = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("color_shift"))
        {
            m_ColorShift0 = reader.GetValueFloat(0);
            m_ColorShift1 = reader.GetValueFloat(1);
            m_ColorShift2 = reader.GetValueFloat(2);
        }
    } while (reader.ReadValue());
}

namespace
{

    // Retail rand() returns 0..0x7fff; DAT_005caeec is 1/32768. 1 only when strictly above 0.5.
    unsigned char BillboardRandomBool()
    {
        double const unit = (double)rand() * 3.0517578125e-05;
        return unit > 0.5 ? 1 : 0;
    }

} // namespace

// FUN_0054de10 (thiscall on the billboard block) — rebuild the rock array.
void AsteroidBillboardBlock::EnsureRocks()
{
    // The pointer is not cleared, as retail (it is overwritten below, or left alone when
    // m_Parsed is clear).
    if (m_Rocks != nullptr)
        operator delete(m_Rocks);

    if (m_Parsed == 0)
        return;

    m_RockCount = (int)((double)m_Count * m_QualityA);
    if (m_RockCount <= 0)
    {
        // An error, not a return -- the allocation still happens.
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\SpaceTerrainRenderComp.cpp", 0x297,
              "Billboard rock count is not > 0  If we have no rocks to draw, this instance "
              "should not exist");
    }

    // 1.0 at DAT_005c89b8 is a double.
    m_Rocks = static_cast<AsteroidBillboardRock*>(
        operator new((unsigned)m_RockCount << 5));
    float const range = m_SizeMax - m_SizeMin;
    float const invCount = (float)(1.0 / (double)m_RockCount);

    int index = 0;
    for (index = 0; index < m_RockCount; ++index)
    {
        AsteroidBillboardRock* const rock = &m_Rocks[index];
        rock->pos = {0.0f, 0.0f, 0.0f};
        // One unrounded chain, rounded to float once.
        rock->halfSize = (float)(
            ((double)rand() * range * 3.0517578125e-05 + m_SizeMin) * 0.5);
        rock->alpha = 1.0f;
        rock->visible = 1;
        // Four rand() draws, in field order.
        rock->flipU = BillboardRandomBool();
        rock->flipV = BillboardRandomBool();
        rock->swapAxes = BillboardRandomBool();
        rock->negateApex = BillboardRandomBool();
        rock->phase = (float)((double)index * invCount);
    }

    // Only for start_dist > 0 (NaN skips). T = tan(35 degrees, DAT_005e0b00).
    if (m_StartDist > 0.0f)
    {
        double const a = (double)m_QualityB * m_StartDist;
        double const t = tan(0.6108652353286743);
        double const r = a * t / (1.0 - t);
        m_SphereRadius = (float)r;
        m_SphereAhead = (float)(r + a);
        m_SphereFadeWidth = (float)(r * m_FadeDistPercent);
    }

    // A shape whose frame-0 handle IsTexture rejects (non-zero) is dropped.
    if (m_Shape != nullptr)
    {
        void* const handle = m_Shape->GetGPUHandle(0);
        if (DALib::g_Pipeline->IsTexture(handle) != 0)
            m_Shape = nullptr;
    }
}

namespace
{

    void ScaleRGB255(ColorRGB* out, float r, float g, float b)
    {
        out->r = r * (1.0f / 255.0f);
        out->g = g * (1.0f / 255.0f);
        out->b = b * (1.0f / 255.0f);
    }

} // namespace

// FUN_00524880 — always writes m_FillDetailScale; the rest only for a loaded field (m_Loaded). No null
// test of `this`, as retail.
void CliAsteroid::ApplyDetail(float detail)
{
    // (1 - d) is kept as a float for the dynamic block below, while m_FillDetailScale uses the
    // unrounded value; 0.65f at DAT_005db53c.
    double const oneMinusDetail = 1.0 - (double)detail;
    float const oneMinusDetailF = (float)oneMinusDetail;
    m_FillDetailScale = (float)(
        oneMinusDetail * (double)0.65f + (double)detail);
    if (m_Loaded == 0 || m_CmnField == nullptr)
        return;

    int const syncedFill = (int)(
        (double)m_FillDist * (double)m_FillDetailScale);
    m_CmnField->SetFillDist(syncedFill);

    if (m_HasBillboards != 0)
    {
        // FillScaled is rounded to float before the add; 1.25f at DAT_005c9804.
        float const fillScaled = (float)(
            (double)m_FillDist * (double)m_FillDetailScale);
        float const fadeFar = (float)(
            (double)m_CubeSize * (double)1.25f +
            (double)fillScaled);
        m_Billboard.SetFadePlanes(fillScaled, fadeFar);
        m_Billboard.SetQuality(detail);
    }

    if (m_ExclusionMgr != nullptr)
    {
        // Retail inlines the setter; the distance is squared unrounded.
        double const cliDist = (double)m_FillDist *
                               (double)m_FillDetailScale *
                               (double)1.25f;
        CliAsteroidExclusionInline::SetMaxCliDist(m_ExclusionMgr, cliDist);
    }

    // Every dynamic asteroid manager: DetailScale and its inverse (no zero guard) computed
    // once, then per manager the slots released (FUN_005267b0's loop, inlined), the array
    // freed and a new zeroed one allocated (operator new even for 0 slots).
    if (m_DynamicAsteroids.begin == m_DynamicAsteroids.end)
        return;
    // Each rounded to float before the next step.
    float const dynDetail = (float)(
        (double)oneMinusDetailF * (double)0.5f +
        (double)detail);
    float const invDyn = (float)(1.0 / (double)dynDetail);
    for (void** it = m_DynamicAsteroids.begin; it != m_DynamicAsteroids.end; ++it)
    {
        CliDynamicAsteroid* const dyn = static_cast<CliDynamicAsteroid*>(*it);
        dyn->ReleaseSlots();
        operator delete(dyn->m_SlotPtrs);
        dyn->m_DetailScale = dynDetail;
        dyn->m_SlotPtrs = nullptr;
        dyn->m_InvDetailScale = invDyn;
        dyn->m_SlotCount =
            (int)((double)dyn->m_CountINI * dynDetail + 0.5f);
        dyn->m_SlotPtrs = static_cast<CCliDynamicAsteroidGameobj**>(operator new(
            (unsigned)dyn->m_SlotCount * sizeof(CCliDynamicAsteroidGameobj*)));
        for (int i = 0; i < dyn->m_SlotCount; ++i)
            dyn->m_SlotPtrs[i] = nullptr;
    }
}

// FUN_005201e0. No null test of `this`: its one caller (CliAsteroidCreateAndLoad) tests
// operator new's result. Stores in retail order. Retail writes no byte of +0x00 (m_TestPlacement),
// +0x30..+0x9f (m_MeshDesc), +0xb0 (m_PrimitiveType) or the padding bytes here. The three members
// are written before they are read: m_TestPlacement by the field-ini load (= 0 before the section
// loop), m_MeshDesc and m_PrimitiveType by the mesh build inside the same load.
CliAsteroid::CliAsteroid()
{
    // The cube map at +0x08 (allocator bytes +0x08 / +0x09, byte +0x14, FUN_005274a0).
    CubeMapConstruct();

    m_DiffuseColor0 = 1.0f;
    m_DiffuseColor1 = 1.0f;
    m_DiffuseColor2 = 1.0f;
    m_AmbientColor0 = 1.0f;
    m_AmbientColor1 = 1.0f;
    m_AmbientColor2 = 1.0f;

    // FUN_004a2f10 -- the field's ShapeDB at +0xE0 (its tail store +0xf4 = +0xe4 is part
    // of the container's own construction).
    ShapeDBConstructAt(m_ShapeDBStorage);

    m_Band.Init();

    m_ExclusionBands.begin = nullptr;
    m_ExclusionBands.end = nullptr;
    m_ExclusionBands.capacity = nullptr;

    m_Billboard.m_Up[0] = 0.0f;
    m_Billboard.m_Up[1] = 1.0f;
    m_Billboard.m_Up[2] = 0.0f;
    m_Billboard.m_MaxLights = 4;

    m_Billboard.m_TintedDiffuse0 = 1.0f;
    m_Billboard.m_TintedDiffuse1 = 1.0f;
    m_Billboard.m_TintedDiffuse2 = 1.0f;
    m_Billboard.m_TintedAmbient0 = 1.0f;
    m_Billboard.m_TintedAmbient1 = 1.0f;
    m_Billboard.m_TintedAmbient2 = 1.0f;
    m_Billboard.m_ColorShift0 = 1.0f;
    m_Billboard.m_ColorShift1 = 1.0f;
    m_Billboard.m_ColorShift2 = 1.0f;

    m_Billboard.m_SphereRadius = 2500.0f;
    m_Billboard.m_StartDist = 1500.0f;
    m_Billboard.m_SphereAhead = 4000.0f;
    m_Billboard.m_Rocks = nullptr;
    m_Billboard.m_Count = 100;
    m_Billboard.m_RockCount = 100;
    m_Billboard.m_ZoneRef = nullptr;
    m_Billboard.m_DensityScale = 1.0f;
    m_Billboard.m_Shape = nullptr;
    m_Billboard.m_SizeMin = 500.0f;
    m_Billboard.m_SizeMax = 100.0f;
    m_Billboard.m_SphereFadeWidth = 700.0f;
    m_Billboard.m_FadeDistPercent = 0.3f;
    m_Billboard.m_NearFadeEnd = 2000.0f;
    m_Billboard.m_NearFadeStart = 1500.0f;
    m_Billboard.m_AmbientIntensity = 1.0f;
    m_Billboard.m_QualityA = 1.0f;
    m_Billboard.m_QualityB = 1.0f;
    m_Billboard.m_Parsed = 0;

    m_DynamicAsteroids.begin = nullptr;
    m_DynamicAsteroids.end = nullptr;
    m_DynamicAsteroids.capacity = nullptr;

    CmnAsteroid::AsteroidField* field =
        CmnAsteroid::CreateAsteroidField(StarSysGetActiveSystemID());
    m_CmnField = field;
    if (field != nullptr)
    {
        field->AddRef();
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", 0x11e,
              "NO cmn field created for client asteroid field");
    }

    m_CubeSize = 0x190;
    m_FillDist = 0x4b0;
    m_MaxAlpha = 1.0f;
    m_FillDetailScale = 1.0f;
    m_Loaded = 0;
    m_ContainsFogZone = 0;
    m_EmptyCubeFreq = 0.0f;
    m_AmbientIncrease0 = 0;
    m_AmbientIncrease1 = 0;
    m_AmbientIncrease2 = 0;

    // Retail then erases the just-built (empty) cube map; nothing to port.
    m_ExclusionMgr = nullptr;
    m_Material = nullptr;
    m_MeshVerts = nullptr;
    m_MeshIndices = nullptr;
    m_MeshIndexCount = 0;
    m_FogNebula = 0;
    m_ExclusionSortTimer = 100.0f;

    // Retail also clears the (empty) band and dynamic vectors here.
    m_ExclusionPieceCount = 0;

    m_Zone = nullptr;
    m_HasBand = 0;
    m_HasExclusionBands = 0;
    m_HasBillboards = 0;
    m_DrawFarBands = 1;
    m_NebulaLookupPending = 1;
}

// FUN_00520850's [Field] section. Lod is a local of the caller.
void CliAsteroid::ParseFieldSection(INIReader& reader, int& lod)
{
    if (!reader.ReadValue())
        return;

    float const kInv255 = 1.0f / 255.0f;

    do
    {
        if (reader.IsValue("cube_size"))
        {
            m_CubeSize = FloatToIntTrunc(reader.GetValueFloat(0));
        }
        else if (reader.IsValue("fill_dist"))
        {
            m_FillDist = FloatToIntTrunc(reader.GetValueFloat(0));
        }
        else if (reader.IsValue("LOD"))
        {
            // The mesh merge clamps it and hands it to the renderer.
            lod = FloatToIntTrunc(reader.GetValueFloat(0));
        }
        else if (reader.IsValue("tint_field"))
        {
            float r = reader.GetValueFloat(0) * kInv255;
            float g = reader.GetValueFloat(1) * kInv255;
            float b = reader.GetValueFloat(2) * kInv255;
            m_DiffuseColor0 = r;
            m_DiffuseColor1 = g;
            m_DiffuseColor2 = b;
            m_AmbientColor0 = r;
            m_AmbientColor1 = g;
            m_AmbientColor2 = b;
        }
        else if (reader.IsValue("diffuse_color"))
        {
            m_DiffuseColor0 = reader.GetValueFloat(0) * kInv255;
            m_DiffuseColor1 = reader.GetValueFloat(1) * kInv255;
            m_DiffuseColor2 = reader.GetValueFloat(2) * kInv255;
        }
        else if (reader.IsValue("ambient_color"))
        {
            m_AmbientColor0 = reader.GetValueFloat(0) * kInv255;
            m_AmbientColor1 = reader.GetValueFloat(1) * kInv255;
            m_AmbientColor2 = reader.GetValueFloat(2) * kInv255;
        }
        else if (reader.IsValue("ambient_increase"))
        {
            m_AmbientIncrease0 = (unsigned char)FloatToIntTrunc(reader.GetValueFloat(0));
            m_AmbientIncrease1 = (unsigned char)FloatToIntTrunc(reader.GetValueFloat(1));
            m_AmbientIncrease2 = (unsigned char)FloatToIntTrunc(reader.GetValueFloat(2));
        }
        else if (reader.IsValue("empty_cube_frequency"))
        {
            m_EmptyCubeFreq = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("max_alpha"))
        {
            m_MaxAlpha = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("test_asteroid_placement"))
        {
            m_TestPlacement = 1;
        }
        else if (reader.IsValue("contains_fog_zone"))
        {
            m_ContainsFogZone = 1;
        }
    } while (reader.ReadValue());
}

void CliAsteroid::LoadFieldINI(char const* fieldINIRel)
{
    // No entry null test of `this` or the file name, as retail.
    INIReader reader;

    char fieldINIPath[MAX_PATH] = {};
    GetFileSysPath(fieldINIPath, fieldINIRel, DALib::g_Data);

    m_CubeSize = 0xfa;
    m_EmptyCubeFreq = 0.0f;
    int lod = 0;
    m_MaxAlpha = 1.0f;
    m_HasBand = 0;
    m_HasBillboards = 0;
    m_HasExclusionBands = 0;
    m_TestPlacement = 0;

    // A field with no zone is reported and loading goes on.
    if (m_Zone == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Asteroid field (%s) must be hooked up to a zone",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", 0x187, fieldINIRel);
    }

    ClearExclusionBands();
    ClearDynamicAsteroids();

    // An open failure is reported and still runs the band/billboard/mesh tail.
    if (!reader.Open(fieldINIPath, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: asteroid field ini file (%s) could not be opened",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", 0x247, fieldINIRel);
    }
    else
    {
        // The reader's state is saved for the common field.
        m_Loaded = 1;

        INIReader::State saved;
        reader.GetState(saved);

        while (reader.ReadHeader())
        {
            if (reader.IsHeader("TexturePanels"))
            {
                while (reader.ReadValue())
                {
                    if (!reader.IsValue("file"))
                        continue;
                    char const* rel = reader.GetValueString();
                    char const* full = GetFullFilename(rel);
                    ShapeDBAt(m_ShapeDBStorage)->Load(full, nullptr);
                }
            }
            else if (reader.IsHeader("Field"))
            {
                ParseFieldSection(reader, lod);
            }
            else if (reader.IsHeader("Band"))
            {
                // The field's own band (+0xfc).
                m_HasBand = 1;
                this->m_Band.ParseINI(reader, ShapeDBAt(m_ShapeDBStorage));
                ColorRGB diffuse = {m_DiffuseColor0, m_DiffuseColor1, m_DiffuseColor2};
                ColorRGB ambient = {m_AmbientColor0, m_AmbientColor1, m_AmbientColor2};
                this->m_Band.ApplyTints(&diffuse, &ambient);
                ColorRGB inc;
                ScaleRGB255(&inc, (float)m_AmbientIncrease0,
                            (float)m_AmbientIncrease1,
                            (float)m_AmbientIncrease2);
                this->m_Band.SetAmbientIncrease(&inc);
            }
            else if (reader.IsHeader("ExclusionBand"))
            {
                INIReader::State exState;
                reader.GetState(exState);

                AsteroidBand* band =
                    static_cast<AsteroidBand*>(operator new(sizeof(AsteroidBand)));
                if (band != nullptr)
                    band->Init();
                PushExclusionBand(band);

                // The vector's last element, no null test, as retail.
                AsteroidBand* const last = m_ExclusionBands.end[-1];
                last->ParseINI(reader, ShapeDBAt(m_ShapeDBStorage));

                // The section again: every "zone" into the band's Zone.
                reader.SetState(exState);
                while (reader.ReadValue())
                {
                    if (!reader.IsValue("zone"))
                        continue;
                    char const* nick = reader.GetValueString();
                    Universe::IZone const* z =
                        Universe::GetZone(StarSysGetActiveSystemID(), nick);
                    if (z == nullptr)
                    {
                        g_Fdump(FDUMP_ERROR,
                              "%s(%d) : *** ERROR: Exband (exclusion zone band) linked to "
                              "missing Zone (%s)",
                              "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", 0x1ea,
                              nick);
                    }
                    else
                    {
                        last->m_Zone = const_cast<Universe::IZone*>(z);
                    }
                }
            }
            else if (reader.IsHeader("AsteroidBillboards"))
            {
                m_HasBillboards = 1;
                m_Billboard.SetQuality(AsteroidDetailScalar());
                m_Billboard.ParseINI(reader, ShapeDBAt(m_ShapeDBStorage));
                ColorRGB diffuse = {m_DiffuseColor0, m_DiffuseColor1, m_DiffuseColor2};
                ColorRGB ambient = {m_AmbientColor0, m_AmbientColor1, m_AmbientColor2};
                m_Billboard.ApplyTints(&diffuse, &ambient);
            }
            else if (reader.IsHeader("DynamicAsteroids"))
            {
                INIReader::State savedDyn;
                reader.GetState(savedDyn);

                CliDynamicAsteroid* const dyn = (static_cast<CliDynamicAsteroid*>(operator new(sizeof(CliDynamicAsteroid))))->Construct(m_CmnField);
                PushDynamicAsteroid(dyn);

                // m_InvDetailScale divides by the unrounded value; no zero guard.
                double const detail = AsteroidDetailScalar();
                double const detailScale = (1.0 - detail) * 0.5 + detail;
                dyn->m_DetailScale = (float)detailScale;
                dyn->m_InvDetailScale = (float)(1.0 / detailScale);

                dyn->ParseINI(reader);

                // The section again: every "zone" into +0; no zone found -> the field's zone,
                // when it has one.
                reader.SetState(savedDyn);
                unsigned char zoneSet = 0;
                if (reader.ReadValue())
                {
                    do
                    {
                        if (!reader.IsValue("zone"))
                            continue;

                        char const* nick = reader.GetValueString();
                        Universe::IZone* z = const_cast<Universe::IZone*>(
                            Universe::GetZone(StarSysGetActiveSystemID(), nick));
                        if (z == nullptr)
                        {
                            g_Fdump(FDUMP_ERROR,
                                  "%s(%d) : *** ERROR: DynamicAsteroids, linked to missing "
                                  "Zone (%s)",
                                  "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp",
                                  0x212, nick);
                        }
                        else
                        {
                            dyn->m_Zone = z;
                            zoneSet = 1;
                        }
                    } while (reader.ReadValue());
                }
                if (zoneSet == 0 && m_Zone != nullptr)
                    dyn->m_Zone = m_Zone;

                dyn->ApplyParentTints(this);
            }
        }

        // The common field loads from the saved state; the fill distance is truncated from the
        // unrounded product.
        if (m_CmnField != nullptr)
        {
            reader.SetState(saved);
            m_CmnField->Load(reader, m_CubeSize);
            m_CmnField->SetFillDist((int)(
                (double)m_FillDist * (double)m_FillDetailScale));
            m_CmnField->SetEmptyFreq(m_EmptyCubeFreq);
            m_ExclusionMgr = m_CmnField->m_ExclusionMgr;
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: client asteroid field (%s) must be connected to common "
                  "asteroid field before calling load",
                  "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", 0x22f, fieldINIRel);
        }

        // With billboards, the count raised to the exclusion manager's maximum and
        // m_DensityScale = old count / new count (no zero test).
        if (m_HasBillboards != 0)
        {
            int use = m_Billboard.m_Count;
            if (m_ExclusionMgr != nullptr)
            {
                int const maxBb = m_ExclusionMgr->GetMaxBillboardCount();
                if (use < maxBb)
                    use = maxBb;
                int const oldCount = m_Billboard.m_Count;
                m_Billboard.m_Count = use;
                m_Billboard.m_DensityScale = (float)(
                    (double)oldCount / (double)use);
                m_ExclusionMgr->NormalizeBillboardDensity(use);
            }
            else
            {
                m_Billboard.m_DensityScale = 1.0f;
            }
        }
    }

    // The field's own band gets the zone (+0x100) and its rings; the piece cursor starts at its
    // piece count (+0x154).
    int pieceCursor = 0;
    if (m_HasBand != 0)
    {
        this->m_Band.m_Zone = m_Zone;
        this->m_Band.BuildExclusionRings();
        pieceCursor = this->m_Band.m_RenderParts;
    }
    // Every exclusion band gets the tints, the ambient increase, its rings and its first piece
    // index, and adds its piece count to m_ExclusionPieceCount. No null test of the band, as
    // retail.
    m_ExclusionPieceCount = 0;
    if (m_ExclusionBands.begin != nullptr && m_ExclusionBands.end != m_ExclusionBands.begin)
    {
        m_HasExclusionBands = 1;
        for (AsteroidBand** it = m_ExclusionBands.begin; it != m_ExclusionBands.end; ++it)
        {
            AsteroidBand* const band = *it;
            ColorRGB diffuse = {m_DiffuseColor0, m_DiffuseColor1, m_DiffuseColor2};
            ColorRGB ambient = {m_AmbientColor0, m_AmbientColor1, m_AmbientColor2};
            band->ApplyTints(&diffuse, &ambient);
            ColorRGB inc;
            ScaleRGB255(&inc, (float)m_AmbientIncrease0,
                        (float)m_AmbientIncrease1,
                        (float)m_AmbientIncrease2);
            band->SetAmbientIncrease(&inc);
            band->BuildExclusionRings();
            band->m_FirstPiece = pieceCursor;
            int const pieceCount = band->m_RenderParts;
            pieceCursor += pieceCount;
            m_ExclusionPieceCount += (unsigned)pieceCount;
        }
    }

    // FillScaled is rounded to float before the add.
    if (m_HasBillboards != 0)
    {
        m_Billboard.m_ZoneRef = m_Zone;
        m_Billboard.EnsureRocks();
        float const fillScaled = (float)(
            (double)m_FillDist * (double)m_FillDetailScale);
        float const fadeFar = (float)(
            (double)m_CubeSize * 1.25 + (double)fillScaled);
        m_Billboard.SetFadePlanes(fillScaled, fadeFar);
    }

    // Retail inlines the two setters: the CliAsteroid distance squared unrounded into +0x14, and
    // the constant 10000.0f into +0x18 (what the exported setter stores for 100).
    if (m_ExclusionMgr != nullptr)
    {
        CliAsteroidExclusionInline::SetMaxCliDist(
            m_ExclusionMgr, (double)m_FillDist *
                                    (double)m_FillDetailScale *
                                    (double)1.25f);
        m_ExclusionMgr->SetMaxDynamicasteroidExclusionDistance(100.0f);
    }

    // The archetype mesh merge into +0xa0..+0xac and the vertex source.
    MergeCubeMesh(lod, fieldINIRel);
}

bool CliAsteroidCreateAndLoad(char const* fieldINIRel, char const* zoneNickname)
{
    // Pushed onto the registry before anything can fail -- a field whose zone is missing stays
    // on the list.
    CliAsteroid* obj = static_cast<CliAsteroid*>(operator new(sizeof(CliAsteroid)));
    if (obj != nullptr)
        new (obj) CliAsteroid;
    Registry().push_back(obj);

    Universe::IZone* zone = Universe::GetNonConstZone(StarSysGetActiveSystemID(), zoneNickname);
    if (zone == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: AsteroidField (%s) linked to missing Zone (%s)",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", 0xc8, fieldINIRel,
              zoneNickname);
        return false;
    }

    // Any other zone shape only warns.
    unsigned const shape = zone->GetShape();
    if (shape != Universe::ZONE_SHAPE_SPHERE && shape != Universe::ZONE_SHAPE_ELLIPSOID)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Asteroid field (%s) hooked up to zone (%s) which is not a "
              "valid shape",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", 0xd1, fieldINIRel,
              zoneNickname);
    }

    obj->m_Zone = zone;
    if (obj->m_CmnField != nullptr)
        obj->m_CmnField->SetZone(zone);

    obj->ApplyDetail(AsteroidDetailScalar());
    obj->LoadFieldINI(fieldINIRel);
    return true;
}

unsigned CliAsteroidRegistryCount()
{
    // FUN_005201c0: the list count (DAT_006753c8).
    return (unsigned)Registry().size();
}

void CliAsteroidUpdateFields(CSpaceCamera* camera, float dt)
{
    // No null test of the field, as retail.
    if (GetGameOption(GAME_OPT_ASTEROIDS) == 0)
        return;
    std::list<CliAsteroid*>& list = Registry();
    for (std::list<CliAsteroid*>::iterator it = list.begin(); it != list.end(); ++it)
        (*it)->Update(camera, dt);
}

void CliAsteroidDestroyAll()
{
    // Retail returns 1, which no caller reads.
    std::list<CliAsteroid*>& list = Registry();
    for (std::list<CliAsteroid*>::iterator it = list.begin(); it != list.end(); ++it)
    {
        CliAsteroid* const field = *it;
        if (field != nullptr)
        {
            field->Destruct();
            operator delete(field);
        }
    }
    list.clear();
}

void CliAsteroid::Destruct()
{
    // Explicit releases in retail order, then the inlined member destructors.
    if (m_CmnField != nullptr)
    {
        m_CmnField->Release();
        m_CmnField = nullptr;
    }
    if (m_Material != nullptr)
    {
        static_cast<IDAComponent*>(m_Material)->Release();
        m_Material = nullptr;
    }
    operator delete(m_MeshVerts);
    m_MeshVerts = nullptr;
    operator delete(m_MeshIndices);
    m_MeshIndices = nullptr;
    ShapeDBAt(m_ShapeDBStorage)->Clear();
    for (AsteroidBand** it = m_ExclusionBands.begin; it != m_ExclusionBands.end; ++it)
    {
        AsteroidBand* const band = *it;
        if (band != nullptr)
        {
            band->FreeRingMesh();
            operator delete(band);
        }
    }
    m_ExclusionBands.end = m_ExclusionBands.begin;
    for (void** it = m_DynamicAsteroids.begin; it != m_DynamicAsteroids.end; ++it)
    {
        CliDynamicAsteroid* const dyn = static_cast<CliDynamicAsteroid*>(*it);
        if (dyn != nullptr)
        {
            dyn->Destroy();
            operator delete(dyn);
        }
    }
    m_DynamicAsteroids.end = m_DynamicAsteroids.begin;
    m_ExclusionMgr = nullptr;
    operator delete(m_DynamicAsteroids.begin);
    m_DynamicAsteroids.begin = nullptr;
    m_DynamicAsteroids.end = nullptr;
    m_DynamicAsteroids.capacity = nullptr;
    // The Rocks pointer itself is left as it was.
    operator delete(m_Billboard.m_Rocks);
    m_Billboard.m_Count = 0;
    m_Billboard.m_ZoneRef = nullptr;
    operator delete(m_ExclusionBands.begin);
    m_ExclusionBands.begin = nullptr;
    m_ExclusionBands.end = nullptr;
    m_ExclusionBands.capacity = nullptr;
    this->m_Band.FreeRingMesh();
    ShapeDBDestructAt(m_ShapeDBStorage);
    CubeMapDestruct();
}

void CliAsteroidClampColorToOne(float* rgb)
{
    for (int index = 0; index < 3; ++index)
    {
        if (!(rgb[index] < 1.0f))
            rgb[index] = 1.0f;
    }
}

ColorRGB* CliAsteroidMulColor(ColorRGB* out, float const* a, float const* b)
{
    // Products computed z, y, x, stored x, y, z.
    float const z = a[2] * b[2];
    float const y = a[1] * b[1];
    float const x = a[0] * b[0];
    out->r = x;
    out->g = y;
    out->b = z;
    return out;
}

CI3DMathEngine* CliAsteroidMathEngine()
{
    // Retail tests DAT_006753d8 and fills it at each of its five use sites.
    static CI3DMathEngine* math = nullptr;
    if (math == nullptr)
        math = Acquire3DMathEngine();
    return math;
}

void CliAsteroidApplyGlobalDetail(float detail)
{
    AsteroidDetailScalar() = detail;
    RaiseActiveSpaceCameraCut(); // the camera's +0xbc flag re-scatters the billboards
    for (std::list<CliAsteroid*>::iterator it = Registry().begin(); it != Registry().end(); ++it)
        (*it)->ApplyDetail(detail);
}

int CliAsteroid::PieceCount()
{
    // No null test, as retail.
    return m_Band.m_RenderParts + (int)m_ExclusionPieceCount;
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

namespace
{
    // DAT_006140a4 — two-sided band light soft threshold.
    constexpr float BAND_LIGHT_SOFT = 0.75f;
    // DAT_005c7f68 (0x3b808081), 1/255 as a float.
    constexpr float BAND_INV255 = 0.003921569f;

} // namespace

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
        if (light->m_Type != LIGHT_DIRECTIONAL)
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
        // Cull mode 1 drops pass 0, mode 2 drops pass 1.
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
                    if (cullMode == 1)
                        alphaA = 0.0f;
                    colorA = partA->m_ColorBack;
                }
                else
                {
                    if (cullMode == 2)
                        alphaA = 0.0f;
                    colorA = partA->m_ColorFront;
                }
                if (flagB == 0)
                {
                    if (cullMode == 1)
                        alphaB = 0.0f;
                    colorB = partB->m_ColorBack;
                }
                else
                {
                    if (cullMode == 2)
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

void CliAsteroid::Update(CSpaceCamera* cam, float dt)
{
    // Once (m_NebulaLookupPending, set by the constructor), with a zone: the nebula at the zone's position
    // into +0xd4. The flag is cleared either way.
    if (m_NebulaLookupPending != 0 && m_Zone != nullptr)
    {
        m_FogNebula = (unsigned)reinterpret_cast<uintptr_t>(
            StarSysFindNebula(&m_Zone->GetPos(), nullptr, nullptr));
    }
    m_NebulaLookupPending = 0;

    const Vector* const pos3 = AsCamera(cam)->GetPosition();
    Vector camPos;
    camPos = *pos3;

    if (GetGameOption(GAME_OPT_ASTEROIDS) == 0)
        return;

    // The exclusion timer (+0xd8): above 0.5 (DAT_00613848) or on a camera cut (the camera's
    // +0xbc byte), the exclusion manager is re-sorted around the camera.
    m_ExclusionSortTimer += dt;
    if (m_ExclusionSortTimer > 0.5f || cam->m_Cut != 0)
    {
        m_ExclusionSortTimer = 0.0f;
        if (m_ExclusionMgr != nullptr)
            m_ExclusionMgr->Sort(&camPos);
    }

    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0 && m_CmnField != nullptr)
    {
        CliAsteroidCubeMap& cubes = CubeMap();

        // Every change event of the common field, in list order.
        for (CmnAsteroid::AsteroidMarker* event = m_CmnField->GetChanges();
             event != nullptr; event = event->next)
        {
            CliAsteroidCubeMap::iterator it = cubes.find(event->cubeID);
            if (it == cubes.end())
            {
                it = cubes.insert(std::pair<unsigned long const, CliAsteroidCube>(
                                      event->cubeID, CliAsteroidCube()))
                         .first;
                CliAsteroidCube& value = it->second;
                // The common cube copied in (looked up by value).
                CmnAsteroid::AsteroidCube* const cube = m_CmnField->FindCube(event->cubeID);
                if (cube != nullptr)
                {
                    value.m_Cube = cube;
                    value.m_CubeID = cube->GetID();
                    value.m_Orient = cube->m_Orient;
                    value.m_Pos = cube->m_Pos;
                    value.m_CubeSize = m_CubeSize;
                }
                else
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                          "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", 0x31d,
                          "no cmn cube found");
                }
            }
            it->second.ApplyEvent(event);
        }

        // Cubes with no asteroid left are erased.
        CliAsteroidCubeMap::iterator cubeIt = cubes.begin();
        while (cubeIt != cubes.end())
        {
            if (cubeIt->second.m_Asteroids.size() == 0)
                cubeIt = cubes.erase(cubeIt);
            else
                ++cubeIt;
        }

        // The exclusion manager is re-read per manager.
        for (void** dynIt = m_DynamicAsteroids.begin; dynIt != m_DynamicAsteroids.end; ++dynIt)
        {
            (static_cast<CliDynamicAsteroid*>(*dynIt))->Update(cam, dt,
                                                                m_ExclusionMgr);
        }
    }

    // [EFFECTS], the common field, ASTEROID_EXT in (0, 3) (signed compares).
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0 || m_CmnField == nullptr)
        return;
    if (GetGameOption(GAME_OPT_ASTEROID_EXT) <= 0)
        return;
    if (GetGameOption(GAME_OPT_ASTEROID_EXT) >= 3)
        return;

    if (m_HasBand != 0)
        m_Band.Update(&camPos);

    // Exclusion bands: one near-field fraction into every band's MaxAlpha.
    if (m_HasExclusionBands == 0)
        return;
    float const fraction = m_CmnField->NearFieldFraction(camPos, 1000.0f);
    for (AsteroidBand** it = m_ExclusionBands.begin; it != m_ExclusionBands.end; ++it)
    {
        (*it)->m_MaxAlpha = fraction;
        (*it)->Update(&camPos);
    }
}

float* CliAsteroid::GetPiecePos(int pieceIndex, float* outXYZ)
{
    // A piece in [0, band count +0x154) comes from the field's own band.
    int const primary = this->m_Band.m_RenderParts;
    if (pieceIndex < primary && pieceIndex >= 0)
        return this->m_Band.GetPiecePos(pieceIndex, outXYZ);

    // Otherwise the first exclusion band with m_FirstPiece <= piece < m_FirstPiece + RenderParts;
    // entries are read unchecked.
    for (AsteroidBand** it = m_ExclusionBands.begin; it != m_ExclusionBands.end; ++it)
    {
        AsteroidBand* const band = *it;
        int const base = band->m_FirstPiece;
        if (pieceIndex >= base && pieceIndex < base + band->m_RenderParts)
            return band->GetPiecePos(pieceIndex, outXYZ);
    }

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
          "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", 0x699,
          "bad piece number supplied to get_piece_pos in asteroid field");
    outXYZ[0] = 0.0f;
    outXYZ[1] = 0.0f;
    outXYZ[2] = 0.0f;
    return outXYZ;
}

float CliAsteroid::GetPieceRadius(int pieceIndex)
{
    // Same band lookup as FCliAsteroid::GetPiecePos.
    int const primary = this->m_Band.m_RenderParts;
    if (pieceIndex < primary && pieceIndex >= 0)
        return this->m_Band.GetPieceRadius(pieceIndex);

    for (AsteroidBand** it = m_ExclusionBands.begin; it != m_ExclusionBands.end; ++it)
    {
        AsteroidBand* const band = *it;
        int const base = band->m_FirstPiece;
        if (pieceIndex >= base && pieceIndex < base + band->m_RenderParts)
            return band->GetPieceRadius(pieceIndex);
    }

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
          "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", 0x6ad,
          "bad piece number supplied to get_piece_radius in asteroid field");
    return 1.0f; // DAT_005c75dc
}

void CliAsteroidForEach(CliAsteroidVisitFn fn, void* ctx)
{
    // The list walk FUN_0051ba20 and FUN_00511b90 inline; both read the entry unchecked.
    // Entries come only from CliAsteroidCreateAndLoad's operator new.
    std::list<CliAsteroid*>& list = Registry();
    for (std::list<CliAsteroid*>::iterator it = list.begin(); it != list.end(); ++it)
        fn(*it, ctx);
}

void CliAsteroid::DrawFarPiece(CSpaceCamera* cam, int pieceIndex)
{
    // Nothing is tested for null.
    if (m_HasBand == 0 && m_HasExclusionBands == 0)
        return;
    if (GetGameOption(GAME_OPT_ASTEROID_EXT) == 0)
        return;
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_ASTEROID_EXT) >= 3)
        return;
    if (m_DrawFarBands == 0)
        return;

    // Retail also fetches the camera orientation and position and the zone position; they are
    // const getters whose results nothing reads (the position is only AsteroidBand::DrawPiece's unread
    // first argument), so the port does not make the calls.
    // FUN_0040fb60(near, 250000.0f DAT_00610534): the two stores at camera +0xa4 / +0xa8.
    ICamera* const camera = AsCamera(cam);
    float const savedNear = camera->GetZNear();
    float const savedFar = camera->GetZFar();
    cam->m_ZNear = savedNear;
    cam->m_ZFar = 250000.0f;

    // DAT_00613850: .data 1, read here only, no writer.
    static unsigned long bandDrawEnable = 1;
    if (bandDrawEnable != 0)
    {
        Win3DDisable(WIN3D_LIGHTING_CAP);
        Win3DDisable(WIN3D_CULL_FACE);
        Win3DSetDepthWrite(0);
        Win3DDisable(WIN3D_DEPTH_TEST);
        Win3DEnable(WIN3D_BLEND);
        Win3DApplyCamera(camera);
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);

        int savedRs18 = 0;
        DALib::g_Pipeline->GetRenderState(D3DRS_ALPHAREF, &savedRs18);
        DALib::g_Pipeline->SetRenderState(D3DRS_ALPHAREF, 5);

        // The own band when piece < count (+0x154) + base (+0x158); otherwise the first
        // exclusion band that holds it, read unchecked. No band -- nothing drawn.
        int const primaryCount = m_Band.m_RenderParts;
        int const primaryBase = m_Band.m_FirstPiece;
        if (pieceIndex < primaryCount + primaryBase)
        {
            m_Band.DrawPiece(pieceIndex);
        }
        else
        {
            for (AsteroidBand** it = m_ExclusionBands.begin; it != m_ExclusionBands.end; ++it)
            {
                AsteroidBand* const exBand = *it;
                int const exBase = exBand->m_FirstPiece;
                if (pieceIndex >= exBase && pieceIndex < exBase + exBand->m_RenderParts)
                {
                    exBand->DrawPiece(pieceIndex);
                    break;
                }
            }
        }

        Win3DDisable(WIN3D_BLEND);
        Win3DEnable(WIN3D_DEPTH_TEST);
        Win3DSetDepthWrite(1);
        Win3DEnable(WIN3D_CULL_FACE);
        DALib::g_Pipeline->SetRenderState(D3DRS_ALPHAREF, savedRs18);
    }

    cam->m_ZNear = savedNear;
    cam->m_ZFar = savedFar;
    Win3DApplyCamera(camera);
}

namespace
{
    constexpr float BILLBOARD_MARGIN_SCALE = 1.25f; // DAT_005c9804
    constexpr float AMBIENT_SCALE_ARG = 100.0f;     // pushed into FUN_00522700

} // namespace

// FUN_0054e040 — zone-proximity gate for the billboard draw. The block is never tested.
bool AsteroidBillboardBlock::NearCamera(Vector const& camPos)
{
    Universe::IZone* zone = m_ZoneRef;
    if (zone == nullptr)
        return true;

    // Stored as a float.
    float const margin = (m_SphereAhead + m_SphereRadius) * BILLBOARD_MARGIN_SCALE;

    Vector const& zonePos = zone->GetPos();
    Vector dir;
    dir.x = camPos.x - zonePos.x;
    dir.y = camPos.y - zonePos.y;
    dir.z = camPos.z - zonePos.z;

    // Reach and the squared distance are compared unrounded; the float copy of the
    // distance feeds the sqrt below.
    double const reach = (double)zone->GetRadius() + margin;
    double const distSq = ((double)dir.x * dir.x + (double)dir.z * dir.z) +
                          (double)dir.y * dir.y;
    float const distSqF = (float)distSq;
    if (distSq > reach * reach)
        return false;

    // No zero test.
    float const dist = (float)sqrt((double)distSqF);
    double const inv = 1.0f / (double)dist;
    dir.x = (float)(dir.x * inv);
    dir.y = (float)(dir.y * inv);
    dir.z = (float)(dir.z * inv);

    // NaN -> false.
    return ((double)dist - zone->GetRadiusAlong(dir)) <= margin;
}

// FUN_00522700 (thiscall on the field) -- light the field around a point Scale along the
// camera's view axis: StarSys object lighting at that point with radius 250, then the
// ambient read back, raised by ambient_increase (+0xd0..+0xd2, each channel capped at 0xff)
// and written again.
void CliAsteroid::LightAround(CSpaceCamera* cam, float scale)
{
    ICamera* const camera = AsCamera(cam);

    // The orientation's third column times Scale, each product stored as a float.
    const float* const orient = (const float*)camera->GetOrientation();
    float const axisX = orient[2] * scale;
    float const axisY = orient[5] * scale;
    float const axisZ = orient[8] * scale;

    // With contains_fog_zone (+0xd3): a field controller (DAT_00675244) with the camera
    // inside it (DAT_0067524c) becomes +0xd4 and its value the fog factor; otherwise
    // +0xd4 = 0. Without the flag +0xd4 is left as it is.
    float fogFactor = 1.0f;
    if (m_ContainsFogZone != 0)
    {
        CNebulaEffect* const controller = GetSpaceFieldController();
        if (controller != nullptr && GetSpaceFieldEnclosure() != FIELD_ENCLOSURE_NONE)
        {
            m_FogNebula = (unsigned)reinterpret_cast<uintptr_t>(controller);
            fogFactor = controller->GetInsideFade();
        }
        else
        {
            m_FogNebula = 0;
        }
    }

    const float* const camPos = (const float*)camera->GetPosition();
    Vector point;
    point.x = axisX + camPos[0];
    point.y = axisY + camPos[1];
    point.z = axisZ + camPos[2];
    SpaceApplyObjectLighting(&point, 250.0f, cam, m_FogNebula, fogFactor, 1);

    unsigned char ambient[3];
    EngineLightGetAmbientRGBBytes(ambient);
    int r = (int)m_AmbientIncrease0 + (int)ambient[0];
    int g = (int)m_AmbientIncrease1 + (int)ambient[1];
    int b = (int)m_AmbientIncrease2 + (int)ambient[2];
    if (r > 0xff)
        r = 0xff;
    if (g > 0xff)
        g = 0xff;
    if (b > 0xff)
        b = 0xff;
    unsigned char raised[3];
    raised[0] = (unsigned char)r;
    raised[1] = (unsigned char)g;
    raised[2] = (unsigned char)b;
    EngineLightSetAmbientRGBBytes(raised);
}

namespace
{

    // FUN_0051feb0 — no null test of Desc or Verts, as retail.
    void CliAsteroidFillMeshDesc(RpVertexSrcDesc* desc, void* verts, unsigned short vertCount)
    {
        unsigned char* const base = static_cast<unsigned char*>(verts);
        unsigned int const count = (unsigned int)vertCount;
        desc->flags = RP_VERTEX_SRC_INTERLEAVED;
        desc->position.base = base;
        desc->position.byteSize = 0xC;
        desc->position.stride = 0x2C;
        desc->position.indexArray = nullptr;
        desc->position.count = count;
        desc->normal.base = base + 0xC;
        desc->normal.byteSize = 0xC;
        desc->normal.stride = 0x2C;
        desc->normal.indexArray = nullptr;
        desc->normal.count = count;
        desc->diffuse.base = base + 0x18;
        desc->diffuse.byteSize = 4;
        desc->diffuse.stride = 0x2C;
        desc->diffuse.indexArray = nullptr;
        desc->diffuse.count = count;
        desc->tex[0].base = base + 0x1C;
        desc->tex[0].byteSize = 8;
        desc->tex[0].stride = 0x2C;
        desc->tex[0].indexArray = nullptr;
        desc->tex[0].count = count;
        desc->tex[1].base = base + 0x24;
        desc->tex[1].byteSize = 8;
        desc->tex[1].stride = 0x2C;
        desc->tex[1].indexArray = nullptr;
        desc->tex[1].count = count;
        desc->srcFvf = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2;
        desc->srcCount = count;
    }

    // Stride-0x2C merged cube vertex (FVF 0x252): pos/nrm/diff/two uv sets.
    static unsigned const CUBE_VERT_STRIDE = 0x2C;

    // One vertex of that format, as IRenderableMesh::CopyVertexData writes it for
    // D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2 and FUN_0051feb0 describes it.
    struct AsteroidCubeVertex
    {
        Vector position;     // +0x00
        Vector normal;       // +0x0c
        unsigned diffuse;    // +0x18
        float tex[2][2];     // +0x1c, +0x24 the two texture coordinate sets
    };
    static_assert(offsetof(AsteroidCubeVertex, normal) == 0x0c, "cube vertex normal +0x0c");
    static_assert(offsetof(AsteroidCubeVertex, diffuse) == 0x18, "cube vertex diffuse +0x18");
    static_assert(offsetof(AsteroidCubeVertex, tex) == 0x1c, "cube vertex tex +0x1c");
    static_assert(sizeof(AsteroidCubeVertex) == CUBE_VERT_STRIDE, "cube vertex stride 0x2c");

    // FUN_00520850's local std::list element (node+0x08..+0x14, node 0x18 bytes): the
    // vertices and indices of one asteroid archetype. Retail pushes an all-zero temporary
    // (copied with FUN_0045a080, four dwords); both the temporary and every node at the end
    // free the two buffers, so the element owns them. Built in place here, never copied.
    struct AsteroidMergeChunk
    {
        AsteroidCubeVertex* verts; // node+0x08
        int vertCount;           // node+0x0c
        unsigned short* indices; // node+0x10
        int indexCount;          // node+0x14

        AsteroidMergeChunk()
            : verts(nullptr)
            , vertCount(0)
            , indices(nullptr)
            , indexCount(0)
        {
        }
        AsteroidMergeChunk(AsteroidMergeChunk const&) = delete;
        AsteroidMergeChunk& operator=(AsteroidMergeChunk const&) = delete;
        ~AsteroidMergeChunk()
        {
            operator delete(verts);
            operator delete(indices);
        }
    };

} // namespace

// The tail of FUN_00520850 (inline in retail, split out here). Lod is the caller's local
// (the [Field] "LOD" key, 0 when absent); FieldIniRel is its file argument, named by the
// WARNING FDUMP.
void CliAsteroid::MergeCubeMesh(int lod, char const* fieldINIRel)
{
    std::list<AsteroidMergeChunk> chunks;
    int totalVerts = 0;
    int totalIdx = 0;

    if (m_CmnField != nullptr)
    {
        std::list<CmnAsteroid::AsteroidCubeArchEntry> const& archList =
            m_CmnField->archList;

        // A material from an earlier load is released and the pointer is left as it was
        // (so it is not queried again below).
        if (m_Material != nullptr)
            static_cast<IDAComponent*>(m_Material)->Release();

        for (std::list<CmnAsteroid::AsteroidCubeArchEntry>::const_iterator entryIt = archList.begin();
             entryIt != archList.end(); ++entryIt)
        {
            CmnAsteroid::AsteroidCubeArchEntry const& entry = *entryIt;
            Archetype::CAsteroidArchetype* const arch = entry.arch;
            IMesh* mesh = nullptr;
            IRenderableMesh* rMesh = nullptr;

            int const engineIndex = (int)arch->m_EngineIndex;
            if (DALib::g_Engine->QueryEngineComponent(engineIndex, Iids::g_Mesh,
                                                    reinterpret_cast<void**>(&mesh)) < 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: IMesh query failed, on asteroid arch (%s)",
                      "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", 0x28e,
                      arch->m_Nickname.GetString());
            }

            // No mesh -> straight to the releases.
            if (mesh != nullptr)
            {
                mesh->OpenFaceGroup(0, MESH_OPEN_READ);
                if (m_Material == nullptr)
                    mesh->GetFaceGroupMaterial(&m_Material);
                mesh->GetFaceGroupPrimitiveType(&m_PrimitiveType);
                mesh->CloseFaceGroup();

                // The LOD clamped to [0, count - 1] and kept for the next archetype.
                int lodCount = 0;
                DALib::g_Renderer->GetArchetypeLODCount(
                    (intptr_t)engineIndex, &lodCount);
                if (lod + 1 > lodCount)
                    lod = lodCount - 1;
                if (lod < 0)
                    lod = 0;
                DALib::g_Renderer->SetArchetypeLOD(
                    (intptr_t)engineIndex, lod);

                if (DALib::g_Engine->QueryEngineComponent(
                        engineIndex, Iids::g_RenderableMesh,
                        reinterpret_cast<void**>(&rMesh)) < 0)
                {
                    g_Fdump(FDUMP_ERROR,
                          "%s(%d) : *** ERROR: IRenderableMesh query failed, on asteroid arch "
                          "(%s)",
                          "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", 0x2a7,
                          arch->m_Nickname.GetString());
                }

                if (rMesh != nullptr)
                {
                    chunks.emplace_back();
                    AsteroidMergeChunk& chunk = chunks.back();

                    // Retail's per-vertex texcoord constructors (FUN_0043d950) write nothing.
                    rMesh->GetVertexCount(&chunk.vertCount);
                    chunk.verts = static_cast<AsteroidCubeVertex*>(
                        operator new((unsigned)chunk.vertCount * CUBE_VERT_STRIDE));
                    totalVerts += chunk.vertCount;
                    rMesh->CopyVertexData(chunk.verts, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2, 0, chunk.vertCount);

                    rMesh->GetIndexCount(&chunk.indexCount);
                    chunk.indices = static_cast<unsigned short*>(
                        operator new((unsigned)chunk.indexCount * 2));
                    rMesh->CopyIndices(&chunk.indices, chunk.indexCount);
                    totalIdx += chunk.indexCount;

                    // Position and normal rotated by the node's orientation (node+0x18),
                    // then the node's offset (node+0x0c) added to the position.
                    for (unsigned vi = 0; vi < (unsigned)chunk.vertCount; ++vi)
                    {
                        AsteroidCubeVertex* const vert = &chunk.verts[vi];
                        Vector outPos;
                        CliAsteroidMathEngine()->TransformMatrix(
                            outPos, entry.orient, vert->position);
                        vert->position = outPos;
                        Vector outNrm;
                        CliAsteroidMathEngine()->TransformMatrix(
                            outNrm, entry.orient, vert->normal);
                        vert->normal = outNrm;
                        vert->position.x = entry.extent.x + vert->position.x;
                        vert->position.y = vert->position.y + entry.extent.y;
                        vert->position.z = vert->position.z + entry.extent.z;
                    }
                }
            }

            if (rMesh != nullptr)
                rMesh->Release();
            if (mesh != nullptr)
                mesh->Release();
        }
    }

    if (m_Material == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: no material found for asteroids in field (%s)",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", 0x2ca, fieldINIRel);
    }

    // Whatever the two pointers held before is not freed, as retail.
    m_MeshVerts = operator new((unsigned)totalVerts * CUBE_VERT_STRIDE);
    m_MeshIndices = operator new((unsigned)totalIdx * 2);

    // Each chunk's indices rebased by the vertices before it (16-bit add).
    int vertBase = 0;
    int idxBase = 0;
    for (std::list<AsteroidMergeChunk>::const_iterator it = chunks.begin(); it != chunks.end();
         ++it)
    {
        AsteroidMergeChunk const& chunk = *it;
        memcpy(static_cast<unsigned char*>(m_MeshVerts) +
                   (unsigned)vertBase * CUBE_VERT_STRIDE,
               chunk.verts, (unsigned)chunk.vertCount * CUBE_VERT_STRIDE);
        unsigned short* const dst = static_cast<unsigned short*>(m_MeshIndices);
        for (unsigned ii = 0; ii < (unsigned)chunk.indexCount; ++ii)
        {
            dst[(unsigned)idxBase + ii] = (unsigned short)(
                chunk.indices[ii] + (unsigned short)vertBase);
        }
        idxBase += chunk.indexCount;
        vertBase += chunk.vertCount;
    }

    CliAsteroidFillMeshDesc(&m_MeshDesc, m_MeshVerts,
                            (unsigned short)totalVerts);
    m_MeshIndexCount = (unsigned)totalIdx;
}

namespace
{

    // DAT_00613854 / DAT_00613855 -- .data bytes, initial 1, read only by the near-field draw
    // and written nowhere in the image: the per-cube plane test and the per-cube blend switch
    // both always run.
    unsigned char g_AsteroidPlaneTest = 1;
    unsigned char g_AsteroidAlphaSwitch = 1;
    // DAT_006753e0 / DAT_006753e4 -- .bss dwords read only by the near-field draw and written
    // nowhere: the orientation cache is filled but never read back, and no draw is skipped.
    int g_AsteroidUseOrientCache = 0;
    int g_AsteroidSkipDraw = 0;
    // DAT_006753b4 / DAT_006753b8 / DAT_006753bc -- zeroed by CliAsteroidTickFields and
    // accumulated at the end of the near-field draw: triangles drawn, cubes visited, cubes
    // drawn. Nothing reads the totals.
    unsigned g_AsteroidTrianglesDrawn = 0;
    unsigned g_AsteroidCubesVisited = 0;
    unsigned g_AsteroidCubesDrawn = 0;

    // DAT_005dc3c4 -- a {state, value} table, copied from the PE: COLORVERTEX 0. The blend
    // and opaque tables are shared with the dynamic asteroids (cli_asteroid.h).
    unsigned const g_RsAsteroidCull[] = {D3DRS_COLORVERTEX, 0, 0};
    // The inlined {state, value} walk is BillboardApplyRenderStates (asteroid_billboard.h).

    // MSVCRT _ftol (FUN_005b7ec0): truncation toward zero; the callers keep the low dword.
    int AsteroidFtol(double x)
    {
        return (int)(long long)x;
    }

    // Inlined fifteen times: a snapped coordinate strictly greater than 0 gets + 0.1f
    // (DAT_005d3ee0), anything else (NaN included) - 0.1f, unrounded, then _ftol.
    int AsteroidCubeCoord(float v)
    {
        if (v > 0.0f)
            return AsteroidFtol((double)v + 0.1f);
        return AsteroidFtol((double)v - 0.1f);
    }

    // The bound update after every later seed: else-if, as retail.
    void AsteroidExtend(int v, int* minimum, int* maximum)
    {
        if (v < *minimum)
            *minimum = v;
        else if (v > *maximum)
            *maximum = v;
    }

    Vector AsteroidVec(float x, float y, float z)
    {
        Vector v;
        v = {x, y, z};
        return v;
    }

    // FUN_00422b80 fed with three products, each rounded to float.
    Vector AsteroidScale(Vector const& v, double s)
    {
        return AsteroidVec((float)(v.x * s), (float)(v.y * s),
                           (float)(v.z * s));
    }

    // FUN_00423b30 (Out = A + B) and FUN_00423b60 (Out = A - B), per component.
    Vector AsteroidAdd(Vector const& a, Vector const& b)
    {
        return AsteroidVec(a.x + b.x, a.y + b.y, a.z + b.z);
    }

    Vector AsteroidSub(Vector const& a, Vector const& b)
    {
        return AsteroidVec(a.x - b.x, a.y - b.y, a.z - b.z);
    }

    // The side-plane dot product in retail's order: (d.x*v.x + d.z*v.z) + d.y*v.y.
    double AsteroidPlaneDot(Vector const& d, Vector const& v)
    {
        return ((double)d.x * v.x + (double)d.z * v.z) +
               (double)d.y * v.y;
    }

} // namespace

// The one upload of the field mesh, inlined twice in the near-field draw (first cube, and the
// camera's own cube). A lock failure FDUMPs with the caller's line (0x524 / 0x580) and the
// caller returns without the render-state restore. max_alpha (+0xcc) below 1.0 (NaN not)
// picks the blend states.
bool CliAsteroid::UploadMesh(VertexMemoryLock* desc, int line)
{
    IVertexBufferManager* const vbMgr = DALib::g_VertexBuffer;
    if (vbMgr->LockVertexMemory(m_MeshDesc.srcFvf, m_MeshDesc.srcCount, desc) < 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", line,
              "Vertex buffer copy in asteroid field failed");
        return false;
    }
    vbMgr->CopyVertexData(desc->vertices, desc->listing.fvf, &m_MeshDesc, 0, m_MeshDesc.srcCount);
    vbMgr->UnlockVertexMemory(desc);
    if (m_Material != nullptr)
    {
        m_Material->Bind(nullptr);
    }
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    BillboardApplyRenderStates(pipe, g_RsAsteroidCull);
    if (m_MaxAlpha < 1.0f)
    {
        BillboardApplyRenderStates(pipe, g_RsAsteroidBlend);
        pipe->SetRenderState(D3DRS_ALPHAREF, 5);
    }
    else
    {
        BillboardApplyRenderStates(pipe, g_RsAsteroidOpaque);
        pipe->SetRenderState(D3DRS_ALPHAREF, 0x7f);
    }
    return true;
}

namespace
{

    // Inlined twice in the near-field draw: pipeline state 7 (read into a local seeded with 1)
    // picks the combined view * cube transform through SetModelview; otherwise SetWorld then
    // SetView.
    void AsteroidBindCubeTransform(Transform const& cubeXform, Transform const& viewXform)
    {
        IRenderPipeline* const pipe = DALib::g_Pipeline;
        int combined = 1;
        pipe->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &combined);
        if (combined != 0)
        {
            Transform product;
            CliAsteroidMathEngine()->MulTransform(product, viewXform, cubeXform);
            Transform const copy = product;
            pipe->SetModelview(&copy);
        }
        else
        {
            pipe->SetWorld(&cubeXform);
            pipe->SetView(&viewXform);
        }
    }

} // namespace

// Inlined twice in the near-field draw: a material alpha below 1.0 (NaN not) applies the
// blend states once (the state byte); anything else applies the opaque states every time
// and clears the byte.
void CliAsteroid::DrawCube(float const* material, unsigned char* blendState, const VertexMemoryLock* desc)
{
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    if (g_AsteroidAlphaSwitch != 0)
    {
        if (material[3] < 1.0)
        {
            if (*blendState == 0)
            {
                BillboardApplyRenderStates(pipe, g_RsAsteroidBlend);
                pipe->SetRenderState(D3DRS_ALPHAREF, 5);
                *blendState = 1;
            }
        }
        else
        {
            BillboardApplyRenderStates(pipe, g_RsAsteroidOpaque);
            pipe->SetRenderState(D3DRS_ALPHAREF, 0x7f);
            *blendState = 0;
        }
    }
    pipe->SetMaterial((const D3DMATERIAL8*)material);
    if (g_AsteroidSkipDraw != 0)
        return;

    pipe->DrawIndexedPrimitiveVB(m_PrimitiveType, desc->listing.vertexBuffer,
                                 (unsigned int)desc->listing.baseVertex,
                                 m_MeshDesc.srcCount, m_MeshIndices,
                                 m_MeshIndexCount, 0);
}

// FUN_00522a60 (thiscall on the field). Two tests only -- the common field (+0x04) and the
// byte +0x00; nothing on the camera, the zone, the pipeline or the vertex-buffer manager.
void CliAsteroid::DrawNearField(CSpaceCamera* cam)
{
    if (m_CmnField == nullptr)
        return;
    if (m_TestPlacement != 0)
        return;
    ICamera* const camera = AsCamera(cam);
    CmnAsteroid::AsteroidField* const cmn = m_CmnField;

    Transform viewXform;
    viewXform = *camera->GetViewTransform();

    // DAT_006753b0 bits 0 and 1 guard two function-local statics whose atexit destructors
    // (LAB_00524720 / LAB_00524710) are empty: the cached eye position DAT_00675380 and
    // orientation DAT_0067538c.
    static Vector cachedPos;
    static Matrix cachedOrient;

    // The two angles in radians (DAT_005c77f4), stored as floats; sine and cosine of pi/2
    // (DAT_005dc88c) minus each.
    float const fovY =
        (float)((double)camera->GetFovYDeg() * 0.017453292f);
    // Port-only Hor+: slot 6 keeps the 4:3 angle, but the side planes of this cull cone must
    // match the frustum, whose horizontal tangent is tan(fovy) * aspect (retail: slot 6's
    // angle in degrees times 0.017453292f).
    float const halfFovX = (float)(
        atan(tan((double)fovY) * (double)camera->GetAspect()));
    double const angleX = (double)1.5707964f - halfFovX;
    double const angleY = (double)1.5707964f - fovY;
    float const sinX = (float)sin(angleX);
    float const cosX = (float)cos(angleX);
    float const sinY = (float)sin(angleY);
    float const cosY = (float)cos(angleY);

    // Retail calls GetHalfFovXDeg once more and discards the result.
    Matrix orient9;
    orient9 = *camera->GetOrientation();
    const float* const pos3 = (const float*)camera->GetPosition();
    Vector const camPos = AsteroidVec(pos3[0], pos3[1], pos3[2]);
    camera->GetHalfFovXDeg();

    // From the cache while DAT_006753e0 is set (never), otherwise from the camera, refilling
    // the cache.
    Vector col0;
    Vector col1;
    Vector col2;
    Vector eye;
    if (g_AsteroidUseOrientCache != 0)
    {
        col0 = AsteroidVec(cachedOrient.e[0][0], cachedOrient.e[1][0], cachedOrient.e[2][0]);
        col1 = AsteroidVec(cachedOrient.e[0][1], cachedOrient.e[1][1], cachedOrient.e[2][1]);
        col2 = AsteroidVec(cachedOrient.e[0][2], cachedOrient.e[1][2], cachedOrient.e[2][2]);
        eye = AsteroidVec(cachedPos.x, cachedPos.y, cachedPos.z);
    }
    else
    {
        col0 = AsteroidVec(orient9.e[0][0], orient9.e[1][0], orient9.e[2][0]);
        col1 = AsteroidVec(orient9.e[0][1], orient9.e[1][1], orient9.e[2][1]);
        col2 = AsteroidVec(orient9.e[0][2], orient9.e[1][2], orient9.e[2][2]);
        cachedOrient = orient9;
        cachedPos = camPos;
        eye = camPos;
    }

    // The four side-plane directions.
    Vector const backX = AsteroidScale(col2, cosX);
    Vector const d0 = AsteroidSub(AsteroidScale(col0, -sinX), backX);
    Vector const d1 = AsteroidSub(AsteroidScale(col0, sinX), backX);
    Vector const backY = AsteroidScale(col2, cosY);
    Vector const d2 = AsteroidSub(AsteroidScale(col1, -sinY), backY);
    Vector const d3 = AsteroidSub(AsteroidScale(col1, sinY), backY);

    // 1.25f at DAT_005c9804.
    float const margin = (float)((double)m_CubeSize * 1.25f);
    Vector const nearPt = AsteroidAdd(eye, AsteroidScale(col2, margin));

    // The tangents are rounded to float, the fill stays unrounded.
    float const tanX = (float)tan((double)halfFovX);
    float const tanY = (float)tan((double)fovY);
    double const fill = (double)m_FillDist * m_FillDetailScale;
    int const extX = AsteroidFtol(tanX * fill);
    int const extY = AsteroidFtol(tanY * fill);

    // The first seed sets both bounds on every axis.
    int minX = 0;
    int maxX = 0;
    int minY = 0;
    int maxY = 0;
    int minZ = 0;
    int maxZ = 0;
    {
        Vector const seed =
            cmn->ClosestCubePos(AsteroidAdd(AsteroidScale(col2, m_CubeSize), eye));
        minX = maxX = AsteroidCubeCoord(seed.x);
        minY = maxY = AsteroidCubeCoord(seed.y);
        minZ = maxZ = AsteroidCubeCoord(seed.z);
    }

    // NegZ is kept for the depth test.
    Vector const negZ = AsteroidVec(-col2.x, -col2.y, -col2.z);
    Vector const farCentre = AsteroidAdd(AsteroidScale(negZ, fill), eye);
    Vector const latX = AsteroidScale(col0, extX);
    Vector const latY = AsteroidScale(col1, extY);

    // Four more seeds at the far corners, in retail order.
    {
        Vector const farXp = AsteroidAdd(farCentre, latX);
        Vector const farXm = AsteroidSub(farCentre, latX);
        Vector seeds[4];
        seeds[0] = AsteroidAdd(farXp, latY);
        seeds[1] = AsteroidSub(farXp, latY);
        seeds[2] = AsteroidSub(farXm, latY);
        seeds[3] = AsteroidAdd(farXm, latY);
        for (int i = 0; i < 4; ++i)
        {
            Vector const snapped = cmn->ClosestCubePos(seeds[i]);
            AsteroidExtend(AsteroidCubeCoord(snapped.x), &minX, &maxX);
            AsteroidExtend(AsteroidCubeCoord(snapped.y), &minY, &maxY);
            AsteroidExtend(AsteroidCubeCoord(snapped.z), &minZ, &maxZ);
        }
    }

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int saved18 = 0;
    pipe->GetRenderState(D3DRS_ALPHAREF, &saved18);
    unsigned drawn = 0;
    unsigned visited = 0;

    // max_alpha (+0xcc) below 1.0f (NaN not) sets both bytes.
    unsigned char blendState = m_MaxAlpha < 1.0f ? 1 : 0;
    unsigned char fading = m_MaxAlpha < 1.0f ? 1 : 0;

    // A fading field turns z-writes off, clears the registered lights and sets a white
    // ambient.
    int savedE = 0;
    pipe->GetRenderState(D3DRS_ZWRITEENABLE, &savedE);
    if (fading != 0)
    {
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);
        EngineLightClearRegisteredList();
        unsigned char const white[3] = {0xff, 0xff, 0xff};
        EngineLightSetAmbientRGBBytes(white);
    }

    // The 0x44-byte material. Without LIGHTING, or when fading, the ambient is the diffuse,
    // alpha included (still 0 here).
    float material[17];
    memset(material, 0, sizeof(material));
    material[0] = m_DiffuseColor0;
    material[1] = m_DiffuseColor1;
    material[2] = m_DiffuseColor2;
    if (GetGameOption(GAME_OPT_LIGHTING) != 0 && fading == 0)
    {
        material[4] = m_AmbientColor0;
        material[5] = m_AmbientColor1;
        material[6] = m_AmbientColor2;
    }
    else
    {
        material[4] = material[0];
        material[5] = material[1];
        material[6] = material[2];
        material[7] = material[3];
    }

    // 0.5f at DAT_005c75e0. The reach sum is unrounded until stored; the fade start is taken
    // from the unrounded reach.
    float const halfCube = (float)((double)m_CubeSize * 0.5f);
    double const reachD =
        (double)m_FillDist * m_FillDetailScale + margin;
    float const reach = (float)reachD;
    float const fadeStart = (float)(reachD - halfCube);

    // The camera's own cube id (from the camera position, not the cached eye).
    unsigned long const playerCubeID =
        CmnAsteroid::ComputeCubeID(cmn->ClosestCubePos(camPos));
    unsigned char playerCubeSeen = 0;
    unsigned char first = 1;
    VertexMemoryLock desc = {};
    // The plane test's depth, read by the fade. DAT_00613854 is never cleared, so the test
    // always writes it first.
    double depth = 0.0;

    // Steps of m_CubeSize, re-read at every step; signed compares.
    for (int x = minX; x <= maxX; x += m_CubeSize)
    {
        for (int y = minY; y <= maxY; y += m_CubeSize)
        {
            for (int z = minZ; z <= maxZ; z += m_CubeSize)
            {
                Vector const cubePos = cmn->ClosestCubePos(AsteroidVec(
                    (float)x, (float)y, (float)z));
                Vector const delta = AsteroidSub(cubePos, nearPt);
                ++visited;

                if (g_AsteroidPlaneTest != 0)
                {
                    // Kept unrounded; beyond the reach (strictly) -> next cube.
                    depth = fabs(AsteroidPlaneDot(negZ, delta));
                    if (depth > reach)
                        continue;
                    double const inv = 1.0 / depth;

                    // Only a slope not within TanX (NaN included) tests a side plane: D0 for
                    // a positive slope, D1 otherwise; a dot ordered-less than 0 -> next cube.
                    double const slopeX = AsteroidPlaneDot(delta, col0) * inv;
                    if (!(tanX >= fabs(slopeX)))
                    {
                        if (slopeX > 0.0)
                        {
                            if (AsteroidPlaneDot(d0, delta) < 0.0)
                                continue;
                        }
                        else if (AsteroidPlaneDot(d1, delta) < 0.0)
                            continue;
                    }

                    double const slopeY = AsteroidPlaneDot(delta, col1) * inv;
                    if (!(tanY >= fabs(slopeY)))
                    {
                        if (slopeY > 0.0)
                        {
                            if (AsteroidPlaneDot(d2, delta) < 0.0)
                                continue;
                        }
                        else if (AsteroidPlaneDot(d3, delta) < 0.0)
                            continue;
                    }
                }

                if (!(m_Zone->GetImmersion(cubePos) > 0.001f)) // DAT_005d1494
                    continue;

                // An exclusion distance not below 0 replaces the frequency when not
                // excluded.
                float freq = m_EmptyCubeFreq;
                unsigned char notExcluded = 1;
                if (m_ExclusionMgr != nullptr)
                {
                    float dist = -1.0f;
                    notExcluded = m_ExclusionMgr->IsExcluded(
                                       cubePos, Exclusion::EOT_CLI_ASTEROID, &dist)
                                       ? 0
                                       : 1;
                    if (notExcluded != 0 && dist >= 0.0f)
                        freq = dist;
                }

                unsigned long const cubeID = CmnAsteroid::ComputeCubeID(cubePos);
                if (cubeID == 0)
                    continue;
                if (notExcluded == 0)
                    continue;
                if (cubeID == playerCubeID)
                    playerCubeSeen = 1;

                Matrix orient(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
                if (!CmnAsteroid::ComputeCubeOrientation(cubeID, &orient, cmn->m_Rotations,
                                                           freq))
                    continue;

                // The first cube uploads the mesh (byte cleared before the lock); a failed
                // lock returns.
                if (first != 0)
                {
                    first = 0;
                    if (!UploadMesh(&desc, 0x524))
                        return;
                }

                Transform cubeXform;
                cubeXform.rotation = orient;
                cubeXform.translation = cubePos;
                AsteroidBindCubeTransform(cubeXform, viewXform);

                // Past the fade start (ordered less) the alpha fades over half a cube; at or
                // under 0.001f -> next cube.
                if (fadeStart < depth)
                {
                    double alpha =
                        (((double)reach - depth) / halfCube) * m_MaxAlpha;
                    if (alpha > m_MaxAlpha)
                        alpha = m_MaxAlpha;
                    else if (alpha < 0.0)
                        alpha = 0.0f;
                    material[3] = (float)alpha;
                    if (alpha <= 0.001f)
                        continue;
                }
                else
                {
                    material[3] = m_MaxAlpha;
                }

                DrawCube(material, &blendState, &desc);
                ++drawn;
            }
        }
    }

    // When the walk never met the camera's own (non-zero) cube, that cube is drawn on its own
    // with the same tests and the full max_alpha (no fade).
    if (playerCubeSeen == 0 && playerCubeID != 0)
    {
        Vector const playerPos = cmn->ClosestCubePos(camPos);
        if (m_Zone->GetImmersion(playerPos) > 0.001f)
        {
            float freq = m_EmptyCubeFreq;
            unsigned char notExcluded = 1;
            if (m_ExclusionMgr != nullptr)
            {
                float dist = -1.0f;
                notExcluded = m_ExclusionMgr->IsExcluded(
                                   playerPos, Exclusion::EOT_CLI_ASTEROID, &dist)
                                   ? 0
                                   : 1;
                if (notExcluded != 0 && dist >= 0.0f)
                    freq = dist;
            }
            Matrix orient(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
            if (notExcluded != 0 &&
                CmnAsteroid::ComputeCubeOrientation(playerCubeID, &orient, cmn->m_Rotations,
                                                      freq))
            {
                if (first != 0 && !UploadMesh(&desc, 0x580))
                    return;
                Transform cubeXform;
                cubeXform.rotation = orient;
                cubeXform.translation = playerPos;
                AsteroidBindCubeTransform(cubeXform, viewXform);
                material[3] = m_MaxAlpha;
                DrawCube(material, &blendState, &desc);
                ++drawn;
            }
        }
    }

    pipe->SetRenderState(D3DRS_ALPHAREF, saved18);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, savedE);
    g_AsteroidCubesDrawn += drawn;
    g_AsteroidCubesVisited += visited;
    g_AsteroidTrianglesDrawn += (m_MeshIndexCount / 3) * drawn;
}

// FUN_005225d0 (thiscall on the field). No null test of the field or the camera.
void CliAsteroid::Tick(CSpaceCamera* cam)
{
    unsigned char ambientDone = 0;
    const Vector* const pos3 = AsCamera(cam)->GetPosition();
    Vector camPos;
    camPos = *pos3;

    // Each gate is read only when the one before passed; ASTEROID_EXT is a signed compare.
    if (m_HasBillboards != 0 && GetGameOption(GAME_OPT_ASTEROID_EXT) > 1 &&
        GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0 &&
        m_Billboard.NearCamera(camPos))
    {
        LightAround(cam, AMBIENT_SCALE_ARG);
        ambientDone = 1;
        m_Billboard.Draw(cam, m_ExclusionMgr, 2);
    }

    // After the near-field draw the ambient byte is cleared again when max_alpha (+0xcc) is
    // strictly below 1.0f (DAT_005c75dc; NaN does not clear).
    if (GetGameOption(GAME_OPT_ASTEROIDS) != 0 && GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0 &&
        m_CmnField != nullptr &&
        m_CmnField->NearField(camPos))
    {
        if (ambientDone == 0)
        {
            LightAround(cam, AMBIENT_SCALE_ARG);
            ambientDone = 1;
        }
        DrawNearField(cam);
        if (m_MaxAlpha < 1.0f)
            ambientDone = 0;
    }

    for (void** it = m_DynamicAsteroids.begin; it != m_DynamicAsteroids.end; ++it)
        (static_cast<CliDynamicAsteroid*>(*it))->Draw(cam, &ambientDone,
                                                       this);
}

void CliAsteroidFillVertexSource(RpVertexSrcDesc* desc, void* verts, unsigned short vertCount)
{
    CliAsteroidFillMeshDesc(desc, verts, vertCount);
}

void CliAsteroidTickFields(CSpaceCamera* cam)
{
    // No null test of the camera.
    if (GetGameOption(GAME_OPT_ASTEROIDS) == 0)
        return;
    g_AsteroidTrianglesDrawn = 0;
    g_AsteroidCubesVisited = 0;
    g_AsteroidCubesDrawn = 0;

    std::list<CliAsteroid*>& list = Registry();
    for (std::list<CliAsteroid*>::iterator it = list.begin(); it != list.end(); ++it)
        (*it)->Tick(cam);
}

namespace
{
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
        operator new((size_t)((unsigned)pointCount * 0x3c),
                     std::nothrow));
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
        (size_t)((unsigned)m_RenderParts * 0x18), std::nothrow));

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

