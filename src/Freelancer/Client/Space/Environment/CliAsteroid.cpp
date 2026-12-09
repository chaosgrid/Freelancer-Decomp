// The client asteroid field: ini loading of the field and its bands and billboards, the cube
// map that places real asteroids around the camera, per-frame tick, ambient lighting and draw.
//
// The class is declared in CliAsteroid.h; the per-asteroid game objects are in
// CliAsteroidMed.cpp and CliDynamicAsteroidGameobj.cpp, the billboards in AsteroidBillboardBatch.cpp.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp (billboard part in
// SpaceTerrainRenderComp.cpp).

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
#include "Space/SpaceApp.h"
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

// The inlined AsteroidExclusionZoneMgr::set_max_cliasteroid_exclusion_distance of FUN_00524880
// and FUN_00520850: the unrounded distance is squared and rounded to float once. Befriended by
// the class (ExclusionZoneMgr.h).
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

// Helpers local to this file.
namespace
{
    // Graphics/detail scalar (default 1.0f in .data).
    // Retail: 0x00613844
    float& AsteroidDetailScalar()
    {
        static float detail = 1.0f;
        return detail;
    }

    // DAT_006753c0 / c4 / c8 — a VC6 std::list<CliAsteroid*> (allocator byte, head node, size):
    // XC LAB_0051fe10 (initializer slot .data:0060fa74) builds the self-linked head
    // (operator new(0xc)) with size 0 and registers LAB_0051fe50 with atexit to free the nodes.
    // Fields are appended at the tail and walked head->Next forward.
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
} // namespace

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

// Inlined in FUN_00520850: every non-null exclusion band freed, then the vector erased
// (end = begin). The storage is kept.
void CliAsteroid::ClearExclusionBands()
{
    if (m_ExclusionBands.Begin == nullptr || m_ExclusionBands.End - m_ExclusionBands.Begin <= 0)
        return;

    for (AsteroidBand** it = m_ExclusionBands.Begin; it != m_ExclusionBands.End; ++it)
    {
        AsteroidBand* const band = *it;
        if (band != nullptr)
        {
            band->FreeRingMesh();
            operator delete(band);
        }
    }
    m_ExclusionBands.End = m_ExclusionBands.Begin;
}

void CliAsteroid::PushExclusionBand(AsteroidBand* band)
{
    size_t count = 0;
    size_t cap = 0;
    if (m_ExclusionBands.Begin != nullptr)
    {
        count = (size_t)(m_ExclusionBands.End - m_ExclusionBands.Begin);
        cap = (size_t)(m_ExclusionBands.Capacity - m_ExclusionBands.Begin);
    }
    if (count + 1 > cap)
    {
        size_t newCap = cap == 0 ? 4 : cap * 2;
        AsteroidBand** newBuf =
            static_cast<AsteroidBand**>(operator new(sizeof(AsteroidBand*) * newCap));
        if (m_ExclusionBands.Begin != nullptr && count != 0)
            memcpy(newBuf, m_ExclusionBands.Begin, count * sizeof(AsteroidBand*));
        operator delete(m_ExclusionBands.Begin);
        m_ExclusionBands.Begin = newBuf;
        m_ExclusionBands.End = newBuf + count;
        m_ExclusionBands.Capacity = newBuf + newCap;
    }
    *m_ExclusionBands.End = band;
    ++m_ExclusionBands.End;
}

// ---- FCliDynamicAsteroid vector (the manager itself is in CliDynamicAsteroidGameobj.cpp) ----

void CliAsteroid::PushDynamicAsteroid(CliDynamicAsteroid* dyn)
{
    size_t count = 0;
    size_t cap = 0;
    if (m_DynamicAsteroids.Begin != nullptr)
    {
        count = (size_t)(m_DynamicAsteroids.End - m_DynamicAsteroids.Begin);
        cap = (size_t)(m_DynamicAsteroids.Capacity - m_DynamicAsteroids.Begin);
    }
    if (count + 1 > cap)
    {
        size_t newCap = cap == 0 ? 4 : cap * 2;
        void** newBuf = static_cast<void**>(operator new(sizeof(void*) * newCap));
        if (m_DynamicAsteroids.Begin != nullptr && count != 0)
            memcpy(newBuf, m_DynamicAsteroids.Begin, count * sizeof(void*));
        operator delete(m_DynamicAsteroids.Begin);
        m_DynamicAsteroids.Begin = newBuf;
        m_DynamicAsteroids.End = newBuf + count;
        m_DynamicAsteroids.Capacity = newBuf + newCap;
    }
    *m_DynamicAsteroids.End = dyn;
    ++m_DynamicAsteroids.End;
}

// Inlined in FUN_00520850: every non-null dynamic asteroid manager destroyed and freed,
// then the vector erased (end = begin). The storage is kept.
void CliAsteroid::ClearDynamicAsteroids()
{
    if (m_DynamicAsteroids.Begin == nullptr || m_DynamicAsteroids.End - m_DynamicAsteroids.Begin <= 0)
        return;

    for (void** it = m_DynamicAsteroids.Begin; it != m_DynamicAsteroids.End; ++it)
    {
        void* const dyn = *it;
        if (dyn != nullptr)
        {
            (static_cast<CliDynamicAsteroid*>(dyn))->Destroy();
            operator delete(dyn);
        }
    }
    m_DynamicAsteroids.End = m_DynamicAsteroids.Begin;
}

// Helpers local to this file.
namespace
{
    void ScaleRGB255(ColorRGB* out, float r, float g, float b)
    {
        out->r = r * (1.0f / 255.0f);
        out->g = g * (1.0f / 255.0f);
        out->b = b * (1.0f / 255.0f);
    }
} // namespace

// Always writes m_FillDetailScale; the rest only for a loaded field (m_Loaded). No null
// test of `this`, as retail.
// Retail: 0x00524880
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
    if (m_DynamicAsteroids.Begin == m_DynamicAsteroids.End)
        return;
    // Each rounded to float before the next step.
    float const dynDetail = (float)(
        (double)oneMinusDetailF * (double)0.5f +
        (double)detail);
    float const invDyn = (float)(1.0 / (double)dynDetail);
    for (void** it = m_DynamicAsteroids.Begin; it != m_DynamicAsteroids.End; ++it)
    {
        CliDynamicAsteroid* const dyn = static_cast<CliDynamicAsteroid*>(*it);
        dyn->ReleaseSlots();
        dyn->ResizeSlots(dynDetail, invDyn);
    }
}

void CliDynamicAsteroid::ResizeSlots(float detailScale, float invDetailScale)
{
    operator delete(m_SlotPtrs);
    m_DetailScale = detailScale;
    m_SlotPtrs = nullptr;
    InvDetailScale = invDetailScale;
    m_SlotCount =
        (int)((double)m_CountINI * detailScale + 0.5f);
    m_SlotPtrs = static_cast<CCliDynamicAsteroidGameobj**>(operator new(
        (unsigned)m_SlotCount * sizeof(CCliDynamicAsteroidGameobj*)));
    for (int i = 0; i < m_SlotCount; ++i)
        m_SlotPtrs[i] = nullptr;
}

// No null test of `this`: its one caller (CliAsteroidCreateAndLoad) tests
// operator new's result. Stores in retail order. Retail writes no byte of +0x00 (m_TestPlacement),
// +0x30..+0x9f (m_MeshDesc), +0xb0 (m_PrimitiveType) or the padding bytes here. The three members
// are written before they are read: m_TestPlacement by the field-ini load (= 0 before the section
// loop), m_MeshDesc and m_PrimitiveType by the mesh build inside the same load.
// Retail: 0x005201e0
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

    m_ExclusionBands.Begin = nullptr;
    m_ExclusionBands.End = nullptr;
    m_ExclusionBands.Capacity = nullptr;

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
    m_Billboard.m_CountScale = 1.0f;
    m_Billboard.m_StartDistScale = 1.0f;
    m_Billboard.m_Parsed = 0;

    m_DynamicAsteroids.Begin = nullptr;
    m_DynamicAsteroids.End = nullptr;
    m_DynamicAsteroids.Capacity = nullptr;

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
    m_FogNebula = nullptr;
    m_ExclusionSortTimer = 100.0f;

    // Retail also clears the (empty) band and dynamic vectors here.
    m_ExclusionPieceCount = 0;

    Zone = nullptr;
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

// Retail: 0x00520850
void CliAsteroid::LoadFieldINI(char const* fieldINIRel)
{
    // No entry null test of `this` or the file name, as retail.
    INIReader reader;

    char fieldINIPath[MAX_PATH] = {};
    GetFileSysPath(fieldINIPath, fieldINIRel, DALib::g_DataFileSystem);

    m_CubeSize = 0xfa;
    m_EmptyCubeFreq = 0.0f;
    int lod = 0;
    m_MaxAlpha = 1.0f;
    m_HasBand = 0;
    m_HasBillboards = 0;
    m_HasExclusionBands = 0;
    m_TestPlacement = 0;

    // A field with no zone is reported and loading goes on.
    if (Zone == nullptr)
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
                AsteroidBand* const last = m_ExclusionBands.End[-1];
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
                        last->SetZone(const_cast<Universe::IZone*>(z));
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

                // InvDetailScale divides by the unrounded value; no zero guard.
                double const detail = AsteroidDetailScalar();
                double const detailScale = (1.0 - detail) * 0.5 + detail;
                dyn->SetDetailScale((float)detailScale);
                dyn->InvDetailScale = (float)(1.0 / detailScale);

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
                            dyn->SetZone(z);
                            zoneSet = 1;
                        }
                    } while (reader.ReadValue());
                }
                if (zoneSet == 0 && Zone != nullptr)
                    dyn->SetZone(Zone);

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
            m_ExclusionMgr = m_CmnField->GetExclusionMgr();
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
        this->m_Band.SetZone(Zone);
        this->m_Band.BuildExclusionRings();
        pieceCursor = this->m_Band.GetRenderParts();
    }
    // Every exclusion band gets the tints, the ambient increase, its rings and its first piece
    // index, and adds its piece count to m_ExclusionPieceCount. No null test of the band, as
    // retail.
    m_ExclusionPieceCount = 0;
    if (m_ExclusionBands.Begin != nullptr && m_ExclusionBands.End != m_ExclusionBands.Begin)
    {
        m_HasExclusionBands = 1;
        for (AsteroidBand** it = m_ExclusionBands.Begin; it != m_ExclusionBands.End; ++it)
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
            band->FirstPiece = pieceCursor;
            int const pieceCount = band->GetRenderParts();
            pieceCursor += pieceCount;
            m_ExclusionPieceCount += (unsigned)pieceCount;
        }
    }

    // FillScaled is rounded to float before the add.
    if (m_HasBillboards != 0)
    {
        m_Billboard.m_ZoneRef = Zone;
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

    obj->Zone = zone;
    if (obj->GetCmnField() != nullptr)
        obj->GetCmnField()->SetZone(zone);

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

// Retail: 0x005200b0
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

// Retail: 0x005205d0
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
    for (AsteroidBand** it = m_ExclusionBands.Begin; it != m_ExclusionBands.End; ++it)
    {
        AsteroidBand* const band = *it;
        if (band != nullptr)
        {
            band->FreeRingMesh();
            operator delete(band);
        }
    }
    m_ExclusionBands.End = m_ExclusionBands.Begin;
    for (void** it = m_DynamicAsteroids.Begin; it != m_DynamicAsteroids.End; ++it)
    {
        CliDynamicAsteroid* const dyn = static_cast<CliDynamicAsteroid*>(*it);
        if (dyn != nullptr)
        {
            dyn->Destroy();
            operator delete(dyn);
        }
    }
    m_DynamicAsteroids.End = m_DynamicAsteroids.Begin;
    m_ExclusionMgr = nullptr;
    operator delete(m_DynamicAsteroids.Begin);
    m_DynamicAsteroids.Begin = nullptr;
    m_DynamicAsteroids.End = nullptr;
    m_DynamicAsteroids.Capacity = nullptr;
    // The Rocks pointer itself is left as it was.
    operator delete(m_Billboard.m_Rocks);
    m_Billboard.m_Count = 0;
    m_Billboard.m_ZoneRef = nullptr;
    operator delete(m_ExclusionBands.Begin);
    m_ExclusionBands.Begin = nullptr;
    m_ExclusionBands.End = nullptr;
    m_ExclusionBands.Capacity = nullptr;
    this->m_Band.FreeRingMesh();
    ShapeDBDestructAt(m_ShapeDBStorage);
    CubeMapDestruct();
}

// Retail: 0x00521fa0
void CliAsteroidClampColorToOne(float* rgb)
{
    for (int index = 0; index < 3; ++index)
    {
        if (!(rgb[index] < 1.0f))
            rgb[index] = 1.0f;
    }
}

// Retail: 0x00522000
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
    CSpaceApp::RaiseActiveCameraCut(); // the camera's +0xbc flag re-scatters the billboards
    for (std::list<CliAsteroid*>::iterator it = Registry().begin(); it != Registry().end(); ++it)
        (*it)->ApplyDetail(detail);
}

// Retail: 0x00524730
int CliAsteroid::PieceCount()
{
    // No null test, as retail.
    return m_Band.GetRenderParts() + (int)m_ExclusionPieceCount;
}

void CliAsteroid::Update(CSpaceCamera* cam, float dt)
{
    // Once (m_NebulaLookupPending, set by the constructor), with a zone: the nebula at the zone's position
    // into +0xd4. The flag is cleared either way.
    if (m_NebulaLookupPending != 0 && Zone != nullptr)
    {
        m_FogNebula = StarSysFindNebula(&Zone->GetPos(), nullptr, nullptr);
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
    if (m_ExclusionSortTimer > 0.5f || cam->Cut != 0)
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
             event != nullptr; event = event->Next)
        {
            CliAsteroidCubeMap::iterator it = cubes.find(event->CubeID);
            if (it == cubes.end())
            {
                it = cubes.insert(std::pair<unsigned long const, CliAsteroidCube>(
                                      event->CubeID, CliAsteroidCube()))
                         .first;
                CliAsteroidCube& value = it->second;
                // The common cube copied in (looked up by value).
                CmnAsteroid::AsteroidCube* const cube = m_CmnField->FindCube(event->CubeID);
                if (cube != nullptr)
                {
                    value.Cube = cube;
                    value.CubeID = cube->GetID();
                    value.Orient = cube->Orient;
                    value.Pos = cube->Pos;
                    value.CubeSize = m_CubeSize;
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
            if (cubeIt->second.Asteroids.size() == 0)
                cubeIt = cubes.erase(cubeIt);
            else
                ++cubeIt;
        }

        // The exclusion manager is re-read per manager.
        for (void** dynIt = m_DynamicAsteroids.Begin; dynIt != m_DynamicAsteroids.End; ++dynIt)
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
    for (AsteroidBand** it = m_ExclusionBands.Begin; it != m_ExclusionBands.End; ++it)
    {
        (*it)->SetMaxAlpha(fraction);
        (*it)->Update(&camPos);
    }
}

// Retail: 0x00524740
float* CliAsteroid::GetPiecePos(int pieceIndex, float* outXYZ)
{
    // A piece in [0, band count +0x154) comes from the field's own band.
    int const primary = this->m_Band.GetRenderParts();
    if (pieceIndex < primary && pieceIndex >= 0)
        return this->m_Band.GetPiecePos(pieceIndex, outXYZ);

    // Otherwise the first exclusion band with FirstPiece <= piece < FirstPiece + RenderParts;
    // entries are read unchecked.
    for (AsteroidBand** it = m_ExclusionBands.Begin; it != m_ExclusionBands.End; ++it)
    {
        AsteroidBand* const band = *it;
        int const base = band->FirstPiece;
        if (pieceIndex >= base && pieceIndex < base + band->GetRenderParts())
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

// Retail: 0x005247f0
float CliAsteroid::GetPieceRadius(int pieceIndex)
{
    // Same band lookup as FCliAsteroid::GetPiecePos.
    int const primary = this->m_Band.GetRenderParts();
    if (pieceIndex < primary && pieceIndex >= 0)
        return this->m_Band.GetPieceRadius(pieceIndex);

    for (AsteroidBand** it = m_ExclusionBands.Begin; it != m_ExclusionBands.End; ++it)
    {
        AsteroidBand* const band = *it;
        int const base = band->FirstPiece;
        if (pieceIndex >= base && pieceIndex < base + band->GetRenderParts())
            return band->GetPieceRadius(pieceIndex);
    }

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
          "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", 0x6ad,
          "bad piece number supplied to get_piece_radius in asteroid field");
    return 1.0f;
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
    cam->ZNear = savedNear;
    cam->ZFar = 250000.0f;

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
        int const primaryCount = m_Band.GetRenderParts();
        int const primaryBase = m_Band.FirstPiece;
        if (pieceIndex < primaryCount + primaryBase)
        {
            m_Band.DrawPiece(pieceIndex);
        }
        else
        {
            for (AsteroidBand** it = m_ExclusionBands.Begin; it != m_ExclusionBands.End; ++it)
            {
                AsteroidBand* const exBand = *it;
                int const exBase = exBand->FirstPiece;
                if (pieceIndex >= exBase && pieceIndex < exBase + exBand->GetRenderParts())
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

    cam->ZNear = savedNear;
    cam->ZFar = savedFar;
    Win3DApplyCamera(camera);
}

// Constants local to this file.
namespace
{
    constexpr float AMBIENT_SCALE_ARG = 100.0f;     // pushed into FUN_00522700
} // namespace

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
            m_FogNebula = controller;
            fogFactor = controller->GetInsideFade();
        }
        else
        {
            m_FogNebula = nullptr;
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

// Types and helpers local to this file.
namespace
{
    // No null test of Desc or Verts, as retail.
    // Retail: 0x0051feb0
    void CliAsteroidFillMeshDesc(RpVertexSrcDesc* desc, void* verts, unsigned short vertCount)
    {
        unsigned char* const base = static_cast<unsigned char*>(verts);
        unsigned int const count = (unsigned int)vertCount;
        desc->Flags = RP_VERTEX_SRC_INTERLEAVED;
        desc->Position.Base = base;
        desc->Position.ByteSize = 0xC;
        desc->Position.Stride = 0x2C;
        desc->Position.IndexArray = nullptr;
        desc->Position.Count = count;
        desc->Normal.Base = base + 0xC;
        desc->Normal.ByteSize = 0xC;
        desc->Normal.Stride = 0x2C;
        desc->Normal.IndexArray = nullptr;
        desc->Normal.Count = count;
        desc->Diffuse.Base = base + 0x18;
        desc->Diffuse.ByteSize = 4;
        desc->Diffuse.Stride = 0x2C;
        desc->Diffuse.IndexArray = nullptr;
        desc->Diffuse.Count = count;
        desc->Tex[0].Base = base + 0x1C;
        desc->Tex[0].ByteSize = 8;
        desc->Tex[0].Stride = 0x2C;
        desc->Tex[0].IndexArray = nullptr;
        desc->Tex[0].Count = count;
        desc->Tex[1].Base = base + 0x24;
        desc->Tex[1].ByteSize = 8;
        desc->Tex[1].Stride = 0x2C;
        desc->Tex[1].IndexArray = nullptr;
        desc->Tex[1].Count = count;
        desc->SrcFvf = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2;
        desc->SrcCount = count;
    }

    // Stride-0x2C merged cube vertex (FVF 0x252): pos/nrm/diff/two uv sets.
    static unsigned const CUBE_VERT_STRIDE = 0x2C;

    // One vertex of that format, as IRenderableMesh::CopyVertexData writes it for
    // D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2 and FUN_0051feb0 describes it.
    struct AsteroidCubeVertex
    {
        Vector Position;     // +0x00
        Vector Normal;       // +0x0c
        unsigned Diffuse;    // +0x18
        float Tex[2][2];     // +0x1c, +0x24 the two texture coordinate sets
    };
    static_assert(offsetof(AsteroidCubeVertex, Normal) == 0x0c, "cube vertex normal +0x0c");
    static_assert(offsetof(AsteroidCubeVertex, Diffuse) == 0x18, "cube vertex diffuse +0x18");
    static_assert(offsetof(AsteroidCubeVertex, Tex) == 0x1c, "cube vertex tex +0x1c");
    static_assert(sizeof(AsteroidCubeVertex) == CUBE_VERT_STRIDE, "cube vertex stride 0x2c");

    // FUN_00520850's local std::list element (node+0x08..+0x14, node 0x18 bytes): the
    // vertices and indices of one asteroid archetype. Retail pushes an all-zero temporary
    // (copied with FUN_0045a080, four dwords); both the temporary and every node at the end
    // free the two buffers, so the element owns them. Built in place here, never copied.
    struct AsteroidMergeChunk
    {
        AsteroidCubeVertex* Verts; // node+0x08
        int VertCount;           // node+0x0c
        unsigned short* Indices; // node+0x10
        int IndexCount;          // node+0x14

        AsteroidMergeChunk()
            : Verts(nullptr)
            , VertCount(0)
            , Indices(nullptr)
            , IndexCount(0)
        {
        }
        AsteroidMergeChunk(AsteroidMergeChunk const&) = delete;
        AsteroidMergeChunk& operator=(AsteroidMergeChunk const&) = delete;
        ~AsteroidMergeChunk()
        {
            operator delete(Verts);
            operator delete(Indices);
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
            m_CmnField->ArchList;

        // A material from an earlier load is released and the pointer is left as it was
        // (so it is not queried again below).
        if (m_Material != nullptr)
            static_cast<IDAComponent*>(m_Material)->Release();

        for (std::list<CmnAsteroid::AsteroidCubeArchEntry>::const_iterator entryIt = archList.begin();
             entryIt != archList.end(); ++entryIt)
        {
            CmnAsteroid::AsteroidCubeArchEntry const& entry = *entryIt;
            Archetype::CAsteroidArchetype* const arch = entry.Arch;
            IMesh* mesh = nullptr;
            IRenderableMesh* rMesh = nullptr;

            int const engineIndex = (int)arch->EngineIndex;
            if (DALib::g_Engine->QueryEngineComponent(engineIndex, Iids::g_Mesh,
                                                    reinterpret_cast<void**>(&mesh)) < 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: IMesh query failed, on asteroid arch (%s)",
                      "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", 0x28e,
                      arch->Nickname.GetString());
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
                          arch->Nickname.GetString());
                }

                if (rMesh != nullptr)
                {
                    chunks.emplace_back();
                    AsteroidMergeChunk& chunk = chunks.back();

                    // Retail's per-vertex texcoord constructors (FUN_0043d950) write nothing.
                    rMesh->GetVertexCount(&chunk.VertCount);
                    chunk.Verts = static_cast<AsteroidCubeVertex*>(
                        operator new((unsigned)chunk.VertCount * CUBE_VERT_STRIDE));
                    totalVerts += chunk.VertCount;
                    rMesh->CopyVertexData(chunk.Verts, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2, 0, chunk.VertCount);

                    rMesh->GetIndexCount(&chunk.IndexCount);
                    chunk.Indices = static_cast<unsigned short*>(
                        operator new((unsigned)chunk.IndexCount * 2));
                    rMesh->CopyIndices(&chunk.Indices, chunk.IndexCount);
                    totalIdx += chunk.IndexCount;

                    // Position and normal rotated by the node's orientation (node+0x18),
                    // then the node's offset (node+0x0c) added to the position.
                    for (unsigned vi = 0; vi < (unsigned)chunk.VertCount; ++vi)
                    {
                        AsteroidCubeVertex* const vert = &chunk.Verts[vi];
                        Vector outPos;
                        CliAsteroidMathEngine()->TransformMatrix(
                            outPos, entry.Orient, vert->Position);
                        vert->Position = outPos;
                        Vector outNrm;
                        CliAsteroidMathEngine()->TransformMatrix(
                            outNrm, entry.Orient, vert->Normal);
                        vert->Normal = outNrm;
                        vert->Position.x = entry.Extent.x + vert->Position.x;
                        vert->Position.y = vert->Position.y + entry.Extent.y;
                        vert->Position.z = vert->Position.z + entry.Extent.z;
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
               chunk.Verts, (unsigned)chunk.VertCount * CUBE_VERT_STRIDE);
        unsigned short* const dst = static_cast<unsigned short*>(m_MeshIndices);
        for (unsigned ii = 0; ii < (unsigned)chunk.IndexCount; ++ii)
        {
            dst[(unsigned)idxBase + ii] = (unsigned short)(
                chunk.Indices[ii] + (unsigned short)vertBase);
        }
        idxBase += chunk.IndexCount;
        vertBase += chunk.VertCount;
    }

    CliAsteroidFillMeshDesc(&m_MeshDesc, m_MeshVerts,
                            (unsigned short)totalVerts);
    m_MeshIndexCount = (unsigned)totalIdx;
}

// Helpers local to this file.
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
    // and opaque tables are shared with the dynamic asteroids (CliAsteroid.h).
    unsigned const g_RsAsteroidCull[] = {D3DRS_COLORVERTEX, 0, 0};
    // The inlined {state, value} walk is BillboardApplyRenderStates (AsteroidBillboardBatch.h).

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

// MSVCRT _ftol (FUN_005b7ec0): truncation toward zero; the callers keep the low dword.
int AsteroidFtol(double x)
{
    return (int)(long long)x;
}

// The one upload of the field mesh, inlined twice in the near-field draw (first cube, and the
// camera's own cube). A lock failure FDUMPs with the caller's line (0x524 / 0x580) and the
// caller returns without the render-state restore. max_alpha (+0xcc) below 1.0 (NaN not)
// picks the blend states.
bool CliAsteroid::UploadMesh(VertexMemoryLock* desc, int line)
{
    IVertexBufferManager* const vbMgr = DALib::g_VertexBuffer;
    if (vbMgr->LockVertexMemory(m_MeshDesc.SrcFvf, m_MeshDesc.SrcCount, desc) < 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp", line,
              "Vertex buffer copy in asteroid field failed");
        return false;
    }
    vbMgr->CopyVertexData(desc->Vertices, desc->Listing.Fvf, &m_MeshDesc, 0, m_MeshDesc.SrcCount);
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

// Helpers local to this file.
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
void CliAsteroid::DrawCube(D3DMATERIAL8 const* material, unsigned char* blendState, const VertexMemoryLock* desc)
{
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    if (g_AsteroidAlphaSwitch != 0)
    {
        if (material->Diffuse.a < 1.0)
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
    pipe->SetMaterial(material);
    if (g_AsteroidSkipDraw != 0)
        return;

    pipe->DrawIndexedPrimitiveVB(m_PrimitiveType, desc->Listing.VertexBuffer,
                                 (unsigned int)desc->Listing.BaseVertex,
                                 m_MeshDesc.SrcCount, m_MeshIndices,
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
        CEngineLight::ClearRegisteredList();
        unsigned char const white[3] = {0xff, 0xff, 0xff};
        EngineLightSetAmbientRGBBytes(white);
    }

    // The material. Without LIGHTING, or when fading, the ambient is the diffuse, alpha
    // included (still 0 here).
    D3DMATERIAL8 material;
    memset(&material, 0, sizeof(material));
    material.Diffuse.r = m_DiffuseColor0;
    material.Diffuse.g = m_DiffuseColor1;
    material.Diffuse.b = m_DiffuseColor2;
    if (GetGameOption(GAME_OPT_LIGHTING) != 0 && fading == 0)
    {
        material.Ambient.r = m_AmbientColor0;
        material.Ambient.g = m_AmbientColor1;
        material.Ambient.b = m_AmbientColor2;
    }
    else
    {
        material.Ambient.r = material.Diffuse.r;
        material.Ambient.g = material.Diffuse.g;
        material.Ambient.b = material.Diffuse.b;
        material.Ambient.a = material.Diffuse.a;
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

                if (!(Zone->GetImmersion(cubePos) > 0.001f))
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
                if (!CmnAsteroid::ComputeCubeOrientation(cubeID, &orient, cmn->GetRotations(),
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
                    material.Diffuse.a = (float)alpha;
                    if (alpha <= 0.001f)
                        continue;
                }
                else
                {
                    material.Diffuse.a = m_MaxAlpha;
                }

                DrawCube(&material, &blendState, &desc);
                ++drawn;
            }
        }
    }

    // When the walk never met the camera's own (non-zero) cube, that cube is drawn on its own
    // with the same tests and the full max_alpha (no fade).
    if (playerCubeSeen == 0 && playerCubeID != 0)
    {
        Vector const playerPos = cmn->ClosestCubePos(camPos);
        if (Zone->GetImmersion(playerPos) > 0.001f)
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
                CmnAsteroid::ComputeCubeOrientation(playerCubeID, &orient, cmn->GetRotations(),
                                                      freq))
            {
                if (first != 0 && !UploadMesh(&desc, 0x580))
                    return;
                Transform cubeXform;
                cubeXform.rotation = orient;
                cubeXform.translation = playerPos;
                AsteroidBindCubeTransform(cubeXform, viewXform);
                material.Diffuse.a = m_MaxAlpha;
                DrawCube(&material, &blendState, &desc);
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

    for (void** it = m_DynamicAsteroids.Begin; it != m_DynamicAsteroids.End; ++it)
        (static_cast<CliDynamicAsteroid*>(*it))->Draw(cam, &ambientDone,
                                                       this);
}

// Retail: 0x0051feb0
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
