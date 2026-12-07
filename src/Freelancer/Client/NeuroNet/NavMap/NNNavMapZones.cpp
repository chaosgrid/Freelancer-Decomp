// The nav map's zone layers, drawn by slot 13 Draw (NNNavMapDraw.cpp): the zone shading, the
// terrain patches and the trade lanes (each built into a pipeline vertex buffer when the view
// changes) and the zone outlines. See NNNavMap.h.
//
// Floating point: retail keeps intermediates on the x87 stack (extended precision) and rounds
// only where it stores a float. The port models the stack with double and rounds with
// static_cast<float> exactly where retail has an FSTP dword; each function's comments name the
// spots where retail's rounding differs between otherwise identical sequences.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#include "NNNavMap.h"
#include "NNNavMapInternal.h"
#include "NeuroNet/Missions/BestPath.h"              // BestPathGetWaypointCount (FUN_004c4fb0), FUN_004c5040 / 5490
#include "Core/Player.h" // GetPlayerStarSystemIDRetail (FUN_004c4830), visit flags
#include "Common/Graphics/MeshHolder.h"       // CClientMeshHolder::LoadFromPath, CMeshHolder::Render / Position
#include "Common/Fonts/FontAtlas.h"             // FontAtlasSetDrawColor (FUN_00417780)
#include "Common/Fonts/FontImp.h"               // FindMenuFontImp (FUN_004177b0)
#include "Common/Fonts/FontString.h"            // Font::String (FUN_004144b0 ...)
#include "Core/GameOptions.h"           // GetGameOption (FUN_005792b0)
#include "Core/RenderMgr.h"              // g_RenderSurfaceWidth / Height
#include "Core/FrameTimer.h"             // GetClientFrameTimeCapped
#include "Core/Widescreen.h"   // port-only (widescreen)
#include "Space/HUD/HUDTarget.h"             // HUDShipOfObjRw (FUN_00543320)
#include "Common/Fonts/IDsStrings.h"            // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/Mouse.h"          // GetClientSoftwareCursor (DAT_00616840 / 44)
#include "Interface/Controls/TextScratch.h"        // g_NNTextScratchB (DAT_0066fc60)
#include "Interface/Controls/UIPulse.h"            // NNUIPulseBlendARGB, NNReputationColorARGB, the palette
#include "Space/PlayerBehavior.h"        // GetPlayerObjRW (FUN_0054baf0)
#include "Space/PlayerSpawn.h"           // GetPlayerWaypointCountRetail (FUN_004c4690)
#include "Interface/Controls/RichDisplay.h"          // RichTextWin : WinControl
#include "Space/Cameras/SpaceCamera.h"           // CSpaceCamera, AsCamera
#include "Interface/Controls/TextWin.h"               // TextWinProjectExtent / TextWinProjectPoint
#include "Common/Graphics/ShapeDB.h"         // TextureRef::GetGPUHandle (FUN_00425640)
#include "Interface/UIPage/UIScroll.h"              // CUIScroll : WinControl
#include "Interface/Win3D.h"                  // WIN3D_VISIBLE, Win3DGetCamera
#include "Common/Graphics/OpenGL.h"        // Win3DBegin / Vertex / Color / Viewport ...
#include "Interface/Win3DRenderables.h"      // Win3DFlushBeforeOverlayDraw (FUN_0045a9f0)
#include "Interface/Controls/WireControls.h"          // CWireStaticControl::JoinColumn (FUN_005a4b50)
#include "X86Math/X86Math.h"                // Transform, Matrix, Vector, CI3DMathEngine
#include "Common/Object.h"
#include "Common/Csys.h"            // Acquire3DMathEngine (FUN_005b73e0), Transform
#include "Common/IObjInspectImpl.h"           // IObjRW
#include "Common/Reputation.h"      // Reputation::Vibe::GetGroupFeelingsTowards
#include "Common/CmnMisc.h"            // SinglePlayer
#include "Common/Universe.h"
#include "DALib/DALib.h"                  // DALib::g_Engine / g_Pipeline
#include "DACOM/DACOM.h"                  // FDUMP
#include "EngBase/EngBase.h"         // IEngine
#include "Common/Fonts/IFont.h"                   // IFont
#include "Render/IRenderPipeline.h"

#include <math.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>

// DAT_006720ac / b0 / b4 and the three buffer handles DAT_006720b8 / bc / c0 (NNNavMap.cpp).
extern IRPVertexBuffer* g_NavMapVertexBuffer;
extern IRPIndexBuffer* g_NavMapIndexBuffer;
extern IRPDraw* g_NavMapDraw;
extern void* g_NavMapBufferHandles[3];

// Types and helpers local to this file.
namespace
{
    // 0x3b23d70a -- the zone outlines' band half width (FUN_0049aa30).
    float const NAV_MAP_OUTLINE_WIDTH = 0.0024999999441206455f;
    // FUN_0049aa30 draws its triangle list and begins a new one once this many outline points
    // are in it.
    int const NAV_MAP_OUTLINE_BATCH_POINTS = 0x100;
    // DAT_005c75e8 (double).
    double const NAV_MAP_HALF_D = 0.5;
    // DAT_005d3d30 -- a trade lane animation frame lasts 1/15 s.
    float const NAV_MAP_TRADE_LANE_FRAME_TIME = 0.06666667014360428f; // 0x3d888889
    // DAT_005d3e98 / DAT_005d3e94 / DAT_005d3e90 -- the trade lane half width from the zoom.
    float const NAV_MAP_LANE_WIDTH_PER_ZOOM = 0.1315789520740509f;  // 0x3e06bca2
    float const NAV_MAP_LANE_WIDTH_SCALE = 0.0020000000949949026f; // 0x3b03126f
    float const NAV_MAP_LANE_WIDTH_BASE = 0.003000000026077032f;   // 0x3b449ba6
    // DAT_005d3f04 / DAT_005d3f00 -- pi/16 and pi/8 as floats (the zone outlines' steps).
    float const NAV_MAP_STEP32 = 0.19634954631328583f; // 0x3e490fdb
    float const NAV_MAP_STEP16 = 0.39269909262657166f; // 0x3ec90fdb
    // DAT_005d29b0 -- the terrain texture's scale per zoom.
    float const NAV_MAP_TERRAIN_UV_SCALE = 0.09000000357627869f; // 0x3db851ec
    // DAT_005d3f0c / DAT_005d3f08 -- the terrain alpha during a transition: 191 / zoom + 64.
    float const NAV_MAP_TERRAIN_ALPHA_SPAN = 191.0f;
    float const NAV_MAP_TERRAIN_ALPHA_BASE = 64.0f;
    // DAT_005ca220 -- the brightening of a 0x8000 zone's colour.
    float const NAV_MAP_ZONE_COLOUR_BOOST = 1.5f;
    // DAT_005d2e2c / DAT_005d2e30 -- the hostile / friendly bounds of the zone filter.
    float const NAV_MAP_HOSTILE_FEEL = -0.6000000238418579f; // 0xbf19999a
    float const NAV_MAP_FRIENDLY_FEEL = 0.6000000238418579f; // 0x3f19999a

    // The render-state and texture-stage tables at 0x005d2e34 / 0x005d2e4c / 0x005d2e5c /
    // 0x005d2e94 ({state, value} pairs up to a zero state).
    struct NavMapStatePair
    {
        int State;
        int Value;
    };
    NavMapStatePair const g_NavMapRsOn[] = {{0x8d, 1}, {0x91, 1}, {0, 0}};             // 5d2e34
    NavMapStatePair const g_NavMapRsOff[] = {{0x8d, 0}, {0, 0}};                        // 5d2e4c
    NavMapStatePair const g_NavMapTssTexture[] = {{1, 4}, {2, 2}, {3, 0}, {4, 4},
                                                  {5, 2}, {6, 0}, {0, 0}};              // 5d2e5c
    NavMapStatePair const g_NavMapTssDiffuse[] = {{1, 1}, {2, 2}, {3, 1}, {4, 1},
                                                  {5, 2}, {6, 1}, {0, 0}};              // 5d2e94

    void ApplyRenderStates(NavMapStatePair const* table)
    {
        IRenderPipeline* const pipeline = DALib::g_Pipeline;
        for (NavMapStatePair const* pair = table; pair->State != 0; ++pair)
            pipeline->SetRenderState((D3DRENDERSTATETYPE)pair->State, pair->Value); // +0xf0
    }

    void ApplyStageStates(int stage, NavMapStatePair const* table)
    {
        IRenderPipeline* const pipeline = DALib::g_Pipeline;
        for (NavMapStatePair const* pair = table; pair->State != 0; ++pair)
            pipeline->SetTextureStageState(stage, pair->State, pair->Value); // +0xf8
    }

    // The lighting (D3DRS_LIGHTING, 0x89) saver the three pipeline drawers hold on the stack
    // (its unwind funclet LAB_005bca5b / LAB_005bcadb restores it): the old value read, lighting
    // off, the old value put back on every way out.
    class NavMapLightingOff
    {
    public:
        NavMapLightingOff() : pipeline(DALib::g_Pipeline), state(0x89), saved(0)
        {
            pipeline->GetRenderState((D3DRENDERSTATETYPE)state, &saved); // +0xf4
            pipeline->SetRenderState((D3DRENDERSTATETYPE)state, 0);
        }
        ~NavMapLightingOff()
        {
            pipeline->SetRenderState((D3DRENDERSTATETYPE)state, saved);
        }

    private:
        NavMapLightingOff(NavMapLightingOff const&) = delete;
        NavMapLightingOff& operator=(NavMapLightingOff const&) = delete;

        IRenderPipeline* pipeline;
        int state;
        int saved;
    };

    // The vertex-buffer half the three pipeline drawers share (FUN_0049dcc0, FUN_0049c260,
    // FUN_004992b0):
    // keep the buffer when nothing was rebuilt and SelectVB takes it; otherwise destroy it,
    // create one for Count vertices of Fvf, copy Desc in (*OutOffset zeroed first, then the
    // copy's offset) and select it. False on any failure.
    bool NavMapUploadVertices(bool rebuilt, void** handle, unsigned fvf, int count,
                              RpVertexSrcDesc* desc, unsigned* outOffset)
    {
        IRPVertexBuffer* const vb = g_NavMapVertexBuffer;
        if (!rebuilt && vb->SelectVB(*handle) == 0) // +0x28
            return true;
        if (*handle != nullptr)
        {
            vb->DestroyVB(handle); // +0x10
            *handle = nullptr;
        }
        if (vb->CreateVB(fvf, (unsigned)count, reinterpret_cast<unsigned**>(handle),
                         0) != 0) // +0x0c
            return false;
        *outOffset = 0;
        if (vb->CopyVertices(*handle, outOffset, desc, 0, (unsigned int)count) != 0) // +0x18
            return false;
        return vb->SelectVB(*handle) == 0;
    }

    // The source descriptors (all dwords zeroed, then Flags 2, the streams and the FVF).
    RpVertexSrcDesc MakeColorDesc(NavMapColorVertex const* source, int count)
    {
        unsigned char const* const vertices = reinterpret_cast<unsigned char const*>(source);
        RpVertexSrcDesc desc;
        memset(&desc, 0, sizeof(desc));
        desc.Flags = 2;
        desc.Position.Base = vertices;
        desc.Position.ByteSize = 0xc;
        desc.Position.Stride = 0x10;
        desc.Diffuse.Base = vertices + 0xc;
        desc.Diffuse.ByteSize = 4;
        desc.Diffuse.Stride = 0x10;
        desc.SrcFvf = 0x42;
        desc.SrcCount = (unsigned)count;
        return desc;
    }
    RpVertexSrcDesc MakeTexDesc(NavMapTexVertex const* source, int count)
    {
        unsigned char const* const vertices = reinterpret_cast<unsigned char const*>(source);
        RpVertexSrcDesc desc;
        memset(&desc, 0, sizeof(desc));
        desc.Flags = 2;
        desc.Position.Base = vertices;
        desc.Position.ByteSize = 0xc;
        desc.Position.Stride = 0x18;
        desc.Diffuse.Base = vertices + 0xc;
        desc.Diffuse.ByteSize = 4;
        desc.Diffuse.Stride = 0x18;
        desc.Tex[0].Base = vertices + 0x10;
        desc.Tex[0].ByteSize = 8;
        desc.Tex[0].Stride = 0x18;
        desc.SrcFvf = 0x142;
        desc.SrcCount = (unsigned)count;
        return desc;
    }

    // BeginMapLines' line state followed by a triangle list, for the zone outlines
    // (FUN_0049aa30 at the start and after each flush), which bind their modelview
    // themselves.
    void BeginOutlineBatch()
    {
        Win3DDisable(WIN3D_LIGHTING_CAP); // FUN_00421ed0
        Win3DDisable(WIN3D_DEPTH_TEST);
        Win3DDisable(WIN3D_CULL_FACE);
        Win3DDisable(WIN3D_TEXTURE2D);
        Win3DEnable(WIN3D_BLEND);        // FUN_00421dd0
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA); // FUN_004220c0
        Win3DBegin(WIN3D_TRIANGLES);     // FUN_00421670(4)
    }

    // The map frame the zone / lane builders share (FUN_00498bd0, FUN_0049b600,
    // FUN_0049c740): the origin of
    // the map in map-frame units at the current pan / zoom, and m_MapSize scaled by the zoom. The
    // rounding of these three is the same and differs from FUN_004a1ce0 / FUN_00499c20:
    // Origin.x adds the UNROUNDED Pan.x * Zoom, Origin.y / .z the rounded ones, and the z term
    // HalfZ * (Zoom - 1) stays unrounded.
    struct NavMapFrame
    {
        Vector Origin;
        float Size[3];
    };

    NavMapFrame MakeZoneFrame(CNNNavMap const* map)
    {
        double const zoom = (double)map->GetZoomScale();
        float const half0 = map->GetMapSize().x * 0.5f; // exact
        float const half1 = map->GetMapSize().y * 0.5f;
        float const half2 = map->GetMapSize().z * 0.5f;
        float const zoomM1 = (float)(zoom - 1.0);
        float const term0 =
            (float)((double)half0 * (double)zoomM1);
        double const term1 = (double)half1 * (double)zoomM1;
        double const term2 = (double)half2 * (double)zoomM1;
        float const base0 =
            (float)((double)(-half0) - (double)term0);
        float const base1 = (float)((double)(-half1) - term1);
        double const base2 = (double)(-half2) - term2;
        double const pan0 = (double)map->GetPanOffset().x * zoom;
        float const pan1 = (float)((double)map->GetPanOffset().y * zoom);
        float const pan2 = (float)((double)map->GetPanOffset().z * zoom);
        NavMapFrame frame;
        frame.Origin.x = (float)(pan0 + (double)base0);
        frame.Origin.y = (float)((double)pan1 + (double)base1);
        frame.Origin.z = (float)((double)pan2 + base2);
        frame.Size[0] = (float)((double)map->GetMapSize().x * zoom);
        frame.Size[1] = (float)((double)map->GetMapSize().y * zoom);
        frame.Size[2] = (float)((double)map->GetMapSize().z * zoom);
        return frame;
    }

    // A point in map units to the map frame, in place (the builders' projection loops, e.g.
    // FUN_00498bd0): x from (EX + x) / 2EX, y from 1 - (EZ + z) / 2EZ,
    // z the frame's depth. 2EX / 2EZ are rounded to float here (they are not in FUN_004a1ce0).
    void ProjectToFrame(CNNNavMap const* map, NavMapFrame const& frame, Vector& point)
    {
        float const extentX = map->GetMapExtentX();
        float const extentZ = map->GetMapExtentZ();
        float const twoX = static_cast<float>(static_cast<double>(extentX) + static_cast<double>(extentX));
        float const twoZ = static_cast<float>(static_cast<double>(extentZ) + static_cast<double>(extentZ));
        double const x = (static_cast<double>(extentX) + static_cast<double>(point.x)) /
                        static_cast<double>(twoX) * static_cast<double>(frame.Size[0]);
        double const y = (NAV_MAP_ONE - (static_cast<double>(extentZ) + static_cast<double>(point.z)) /
                                          static_cast<double>(twoZ)) *
                        static_cast<double>(frame.Size[1]);
        point.x = static_cast<float>(static_cast<double>(frame.Origin.x) + x);
        point.y = static_cast<float>(static_cast<double>(frame.Origin.y) + y);
        point.z = static_cast<float>(static_cast<double>(frame.Size[2]) +
                                      static_cast<double>(frame.Origin.z));
    }

    // The zone's own visit byte (IZone slot 0x80) or'ed with the visit map's flags
    // (FUN_004c4da0), tested against Bit -- the inline sequence of FUN_0049b600 / FUN_0049c740.
    bool IsZoneVisited(Universe::IZone const* zone, unsigned char bit)
    {
        unsigned char flags = 0;
        GetPlayerVisitFlagsRetail(zone->GetID(), &flags, 1, 0); // FUN_004c4da0(id, &flags, 1, 0)
        unsigned char const own = zone->GetVisit();
        return ((flags | own) & bit) != 0;
    }

    // The zone qualifiers of FUN_0049c740's two walks by the filter mode: 1 populated zones without IZone slot 0x70,
    // 2 populated ones with it, 5 zones with visit bit 2, anything else populated zones among
    // the best path's mission zones.
    bool ShadeZoneQualifies(Universe::IZone const* zone, int population, int filterMode,
                            std::vector<unsigned> const& missionZoneIDs, int missionZoneCount)
    {
        if (filterMode == 1)
            return population != 0 && !zone->HasPathLabel();
        if (filterMode == NAV_MAP_FILTER_PATROL)
            return population != 0 && zone->HasPathLabel();
        if (filterMode == NAV_MAP_FILTER_MINEABLE)
            return IsZoneVisited(zone, 4);
        if (population == 0)
            return false;
        unsigned const id = zone->GetID();
        for (int index = 0; index < missionZoneCount; ++index)
        {
            if (missionZoneIDs[(size_t)index] == id)
                return true;
        }
        return false;
    }

    // The jitter FUN_0049b600 gives a terrain point unless the zone is a 0x30000 one
    // : from v = ftol(x), x += ((v & 0xff) - 0x80) << 5 and
    // y += ((v >> 3) & 0x1fe0) - 0x1000 (arithmetic shift).
    void JitterTerrainPoint(Vector& point)
    {
        int const whole = static_cast<int>(point.x); // ftol
       int const jitterX = ((whole & 0xff) - 0x80) << 5;
        point.x = static_cast<float>(static_cast<double>(jitterX) + static_cast<double>(point.x));
        int const jitterY = ((whole >> 3) & 0x1fe0) - 0x1000;
        point.y = static_cast<float>(static_cast<double>(jitterY) + static_cast<double>(point.y));
    }

    // A zone's transform as FUN_0049b600 / FUN_0049c740 use it: IZone slot 0x0c with the
    // position's x / z scaled by SystemScale and its y zeroed.
    Transform ZoneMapTransform(Universe::IZone const* zone, float systemScale)
    {
        Transform xform;
        xform = zone->GetTransform();
        xform.translation.x = static_cast<float>(static_cast<double>(xform.translation.x) *
                                                 static_cast<double>(systemScale));
        xform.translation.z = static_cast<float>(static_cast<double>(xform.translation.z) *
                                                 static_cast<double>(systemScale));
        xform.translation.y = 0.0f;
        return xform;
    }

    // IZone::GetSize scaled by SystemScale (each component rounded).
    Vector ZoneMapSize(Universe::IZone const* zone, float systemScale)
    {
        Vector size = zone->GetSize();
        size.x = static_cast<float>(static_cast<double>(size.x) * static_cast<double>(systemScale));
        size.y = static_cast<float>(static_cast<double>(size.y) * static_cast<double>(systemScale));
        size.z = static_cast<float>(static_cast<double>(size.z) * static_cast<double>(systemScale));
        return size;
    }

    // The ellipse point of the zone outlines (FUN_0049b600, FUN_0049c740): the direction (sin, 0, cos) of Angle through IZone slot 0x40,
    // times SystemScale, about the zone's scaled position.
    void ZoneEllipsePoint(Universe::IZone const* zone, float angle, float systemScale,
                          Transform const& xform, Vector& outPoint)
    {
        Vector dir;
        dir.x = static_cast<float>(sin(static_cast<double>(angle)));
        dir.y = 0.0f;
        dir.z = static_cast<float>(cos(static_cast<double>(angle)));
        double const radius = static_cast<double>(zone->GetRadiusAlong(dir)) * static_cast<double>(systemScale);
        float const mid = static_cast<float>(static_cast<double>(dir.y) * radius);
        float const farValue = static_cast<float>(static_cast<double>(dir.z) * radius);
        outPoint.x = static_cast<float>(static_cast<double>(dir.x) * radius +
                                        static_cast<double>(xform.translation.x));
        outPoint.y = static_cast<float>(static_cast<double>(mid) +
                                        static_cast<double>(xform.translation.y));
        outPoint.z = static_cast<float>(static_cast<double>(farValue) +
                                        static_cast<double>(xform.translation.z));
    }

    // TransformXform of a local point through Xform into OutPoint.
    void TransformPoint(Transform const& xform, float x, float y, float z, Vector& outPoint)
    {
        Vector local;
        local = {x, y, z};
        Vector world;
        NavMapMath()->TransformXform(world, xform, local); // slot 10 (+0x28)
        outPoint = world;
    }
} // namespace

// ----------------------------------------------------------------------------------------
// The zone shading
// ----------------------------------------------------------------------------------------

void CNNNavMap::DrawZoneShading()
{
    // FUN_0049dcc0: only in filter modes 1 / 2 / 3 / 5.
    int const mode = g_NavMapFilterMode;
    if (mode != NAV_MAP_FILTER_POLITICAL && mode != NAV_MAP_FILTER_PATROL && mode != NAV_MAP_FILTER_MISSION && mode != NAV_MAP_FILTER_MINEABLE)
        return;
    bool const rebuilt = BuildZoneShading(); // FUN_0049c740
    if (m_ShadeVertexCount == 0)
        return;

    // The modelview at the zone depth, the line state.
    BeginMapLines(this, NAV_MAP_ZONE_DEPTH);
    // The pipeline states, both stages on diffuse.
    ApplyRenderStates(g_NavMapRsOn);
    ApplyStageStates(0, g_NavMapTssDiffuse);
    ApplyStageStates(1, g_NavMapTssDiffuse);
    NavMapLightingOff lightingOff;

    // The vertices into handle DAT_006720bc.
    RpVertexSrcDesc desc = MakeColorDesc(m_ShadeVertices, m_ShadeVertexCount);
    if (!NavMapUploadVertices(rebuilt, &g_NavMapBufferHandles[1], 0x42, m_ShadeVertexCount, &desc,
                              &m_ShadeVBOffset))
        return;

    // The indices, then the triangle list.
    unsigned indexOffset = 0;
    if (g_NavMapIndexBuffer->CopyIndices(reinterpret_cast<void*>((intptr_t)(-1)),
                                         &indexOffset, m_ShadeIndices,
                                         (unsigned)m_ShadeIndexCount) != 0) // +0x18
        return;
    if (g_NavMapIndexBuffer->SelectIB(reinterpret_cast<void*>((intptr_t)(-1)),
                                      m_ShadeVBOffset, 0, 0) != 0) // +0x24
        return;
    g_NavMapDraw->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, (unsigned)m_ShadeVertexCount, indexOffset,
                                       (unsigned)m_ShadeIndexCount); // +0x0c

    // The state table 0x005d2e4c, twice.
    ApplyRenderStates(g_NavMapRsOff);
    ApplyRenderStates(g_NavMapRsOff);
}

bool CNNNavMap::BuildZoneShading()
{
    // FUN_0049c740.
    int const missionZoneCount = static_cast<int>(m_MissionZoneIDs.size());
    std::list<Universe::SystemZone> const* const zones = m_CurrentSystem->GetZones(); // ISystem +0x18
    BestPathGetFirst(); // FUN_004c5040 -- its answer is not used

    // Nothing moved -- once a second (DAT_005d2ed0) count the
    // qualifying zones, and rebuild only when that count changed.
    if (m_PanOffset.x == m_ShadeCachePan[0] && m_PanOffset.y == m_ShadeCachePan[1] &&
        m_PanOffset.z == m_ShadeCachePan[2] && m_ShadeCacheZoom == m_ZoomScale &&
        m_ShadeCacheSystem == m_CurrentSystem->GetID() &&
        m_ShadeCacheZoneFilter == g_NavMapZoneFilter && m_ShadeCacheFilterMode == g_NavMapFilterMode)
    {
        double const sum = GetClientFrameTimeCapped() + static_cast<double>(m_ShadeRecheckTimer);
        m_ShadeRecheckTimer = static_cast<float>(sum);
        if (sum < 1.0) // TEST AH,5 + JP: on only when not less
            return false;
        m_ShadeRecheckTimer = static_cast<float>(sum - 1.0);
        int count = 0;
        for (std::list<Universe::SystemZone>::const_iterator it = zones->begin(); it != zones->end();
             ++it)
        {
            Universe::IZone const* const zone = it->Zone;
            int const population = zone->GetPopulationCount();
            if (!ShadeZoneQualifies(zone, population, g_NavMapFilterMode, m_MissionZoneIDs,
                                    missionZoneCount))
                continue;
            if (m_DebugShowAll != 0 || IsZoneVisited(zone, VISIT_SHOWN))
                ++count;
        }
        if (count == m_ShadeZoneCount)
            return false;
        m_ShadeZoneCount = count;
    }

    // The view it is built for.
    m_ShadeCachePan[0] = m_PanOffset.x;
    m_ShadeCachePan[1] = m_PanOffset.y;
    m_ShadeCachePan[2] = m_PanOffset.z;
    m_ShadeCacheZoom = m_ZoomScale;
    m_ShadeCacheSystem = m_CurrentSystem->GetID();
    m_ShadeCacheZoneFilter = g_NavMapZoneFilter;
    m_ShadeCacheFilterMode = g_NavMapFilterMode;
    NavMapColorVertex* vertex = m_ShadeVertices;
    m_ShadeVertexCount = 0;
    m_ShadeIndexCount = 0;
    NavMapFrame const frame = MakeZoneFrame(this);
    int const playerVibe = GetPlayerRepVibeRetail(); // FUN_004c4670 (DAT_0061226c)

    for (std::list<Universe::SystemZone>::const_iterator it = zones->begin(); it != zones->end(); ++it)
    {
        Universe::IZone const* const zone = it->Zone;
        int const population = zone->GetPopulationCount();
        if (!ShadeZoneQualifies(zone, population, g_NavMapFilterMode, m_MissionZoneIDs,
                                missionZoneCount))
            continue;
        if (m_DebugShowAll == 0 && !IsZoneVisited(zone, VISIT_SHOWN))
            continue;

        // The population's feeling towards the player, weighted.
        float weightedFeel = 0.0f;
        float totalWeight = 0.0f;
        if (population > 0)
        {
            for (int index = 0; index < population; ++index)
            {
                unsigned group = 0;
                float weight = 0.0f;
                if (!zone->GetPopulationEntry(index, group, weight))
                    continue;
                float feel = 0.0f;
                if (Reputation::Vibe::GetGroupFeelingsTowards(playerVibe, group, feel) != 0)
                    continue;
                weightedFeel = static_cast<float>(static_cast<double>(feel) * static_cast<double>(weight) +
                                                  static_cast<double>(weightedFeel));
                totalWeight = static_cast<float>(static_cast<double>(weight) +
                                                 static_cast<double>(totalWeight));
            }
            if (totalWeight == 0.0f) // TEST AH,0x44 + JP: kept unless equal
                totalWeight = 1.0f;
        }
        else
        {
            totalWeight = 1.0f;
        }
        float const feel = static_cast<float>(static_cast<double>(weightedFeel) /
                                              static_cast<double>(totalWeight));

        // Filter modes 1 / 2 keep only the zone filter's band -- all
        // (0): neither hostile nor friendly; 1: at or below -0.6; 2: at or above 0.6.
        int const mode = g_NavMapFilterMode;
        if (mode == NAV_MAP_FILTER_POLITICAL || mode == NAV_MAP_FILTER_PATROL)
        {
            int const zoneFilter = g_NavMapZoneFilter;
            if (zoneFilter == NAV_MAP_ZONE_FILTER_ALL)
            {
                if (!(feel > NAV_MAP_HOSTILE_FEEL))
                    continue;
                if (!(feel < NAV_MAP_FRIENDLY_FEEL))
                    continue;
            }
            else if (zoneFilter == NAV_MAP_ZONE_FILTER_HOSTILE)
            {
                if (feel > NAV_MAP_HOSTILE_FEEL)
                    continue;
            }
            else if (zoneFilter == NAV_MAP_ZONE_FILTER_FRIENDLY)
            {
                if (feel < NAV_MAP_FRIENDLY_FEEL)
                    continue;
            }
        }

        // The colour by feeling (amber in mode 5), at half alpha outside
        // modes 1 / 2.
        unsigned long colourDword = 0;
        NNReputationColorARGB(&colourDword, feel); // FUN_0045a650
        if (mode == NAV_MAP_FILTER_MINEABLE)
            colourDword = g_NNPaletteAmber;
        unsigned char rgba[4];
        memcpy(rgba, &colourDword, sizeof(rgba));
        if (mode != NAV_MAP_FILTER_PATROL && mode != NAV_MAP_FILTER_POLITICAL)
            rgba[3] = static_cast<unsigned char>(
                static_cast<int>(static_cast<double>(rgba[3]) * static_cast<double>(NAV_MAP_HALF)));

        // The zone's size and transform in map units, its shape.
        Vector size = ZoneMapSize(zone, m_SystemScale);
        Transform const xform = ZoneMapTransform(zone, m_SystemScale);
        unsigned const shape = zone->GetShape();

        Vector points[38];
        int pointCount = 0;
        if (shape == Universe::ZONE_SHAPE_SPHERE)
        {
            // Sphere: 16 points round the sphere's equator, the centre.
            float angle = 0.0f;
            for (int index = 0; index < 16; ++index)
            {
                float const localX = static_cast<float>(sin(static_cast<double>(angle)) * static_cast<double>(size.x));
                float const localZ = static_cast<float>(cos(static_cast<double>(angle)) * static_cast<double>(size.x));
                TransformPoint(xform, localX, 0.0f, localZ, points[index]);
                angle = static_cast<float>(static_cast<double>(angle) + static_cast<double>(NAV_MAP_STEP16));
            }
            points[16] = xform.translation;
            pointCount = 17;
        }
        else if (shape == Universe::ZONE_SHAPE_ELLIPSOID)
        {
            // Ellipsoid: 16 points of the ellipsoid's outline, the centre.
            float angle = 0.0f;
            for (int index = 0; index < 16; ++index)
            {
                ZoneEllipsePoint(zone, angle, m_SystemScale, xform, points[index]);
                angle = static_cast<float>(static_cast<double>(angle) + static_cast<double>(NAV_MAP_STEP16));
            }
            points[16] = xform.translation;
            pointCount = 17;
        }
        else if (shape == Universe::ZONE_SHAPE_BOX)
        {
            // Box: the box's four top corners.
            float const halfX = static_cast<float>(static_cast<double>(size.x) * 0.5);
            float const halfY = static_cast<float>(static_cast<double>(size.y) * 0.5);
            float const halfZ = static_cast<float>(static_cast<double>(size.z) * 0.5);
            TransformPoint(xform, halfX, halfY, halfZ, points[0]);
            TransformPoint(xform, -halfX, halfY, halfZ, points[1]);
            TransformPoint(xform, -halfX, halfY, -halfZ, points[2]);
            TransformPoint(xform, halfX, halfY, -halfZ, points[3]);
            pointCount = 4;
        }
        else if (shape == Universe::ZONE_SHAPE_CYLINDER)
        {
            // The cylinder -- its side as a rectangle and both
            // caps as 16-point rings with their centres (38 points). In the zoomed view (or a
            // transition) the radius shrinks with the zoom.
            size.y = static_cast<float>(static_cast<double>(size.y) * 0.5);
            if (m_Transition != 0 || m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
            {
                double const shrink = (static_cast<double>(m_ZoomScale) - 1.0) *
                                      static_cast<double>(NAV_MAP_LANE_WIDTH_PER_ZOOM);
                size.x = static_cast<float>(static_cast<double>(size.x) / (shrink + shrink + 1.0));
            }
            float const radius = size.x;
            float const halfLen = size.y;
            TransformPoint(xform, radius, halfLen, 0.0f, points[0]);
            TransformPoint(xform, -radius, halfLen, 0.0f, points[1]);
            TransformPoint(xform, -radius, -halfLen, 0.0f, points[2]);
            TransformPoint(xform, radius, -halfLen, 0.0f, points[3]);

            // The caps' centres along the local y axis (column 1 of
            // the rotation) -- the x offset rounded, the y / z ones not -- with identity
            // rotations.
            float const offsetX = static_cast<float>(static_cast<double>(xform.rotation.e[0][1]) *
                                                     static_cast<double>(halfLen));
            double const offsetY = static_cast<double>(xform.rotation.e[1][1]) * static_cast<double>(halfLen);
            double const offsetZ = static_cast<double>(xform.rotation.e[2][1]) * static_cast<double>(halfLen);
            Transform top;
            Transform bottom;
            TransformSetIdentity(top);
            bottom = top;
            top.translation.x = static_cast<float>(static_cast<double>(offsetX) +
                                                   static_cast<double>(xform.translation.x));
            top.translation.y = static_cast<float>(offsetY + static_cast<double>(xform.translation.y));
            top.translation.z = static_cast<float>(static_cast<double>(xform.translation.z) + offsetZ);
            bottom.translation.x = static_cast<float>(static_cast<double>(xform.translation.x) -
                                                      static_cast<double>(offsetX));
            bottom.translation.y = static_cast<float>(static_cast<double>(xform.translation.y) - offsetY);
            bottom.translation.z = static_cast<float>(static_cast<double>(xform.translation.z) - offsetZ);

            // Both rings (sin / cos kept as doubles for the second).
            float angle = 0.0f;
            for (int index = 0; index < 16; ++index)
            {
                double const sinA = sin(static_cast<double>(angle));
                double const cosA = cos(static_cast<double>(angle));
                TransformPoint(top, static_cast<float>(sinA * static_cast<double>(radius)), 0.0f,
                               static_cast<float>(cosA * static_cast<double>(radius)), points[4 + index]);
                TransformPoint(bottom, static_cast<float>(static_cast<double>(radius) * sinA), 0.0f,
                               static_cast<float>(static_cast<double>(radius) * cosA), points[21 + index]);
                angle = static_cast<float>(static_cast<double>(angle) + static_cast<double>(NAV_MAP_STEP16));
            }
            points[20] = top.translation;
            points[37] = bottom.translation;
            pointCount = 38;
        }
        else
        {
            continue;
        }

        // To the map frame.
        for (int index = 0; index < pointCount; ++index)
            ProjectToFrame(this, frame, points[index]);

        // The ARGB dword; the 6000-vertex buffer ends the build.
        unsigned long const argb = (static_cast<unsigned long>(rgba[3]) << 24) |
                                   (static_cast<unsigned long>(rgba[0]) << 16) |
                                   (static_cast<unsigned long>(rgba[1]) << 8) |
                                   static_cast<unsigned long>(rgba[2]);
        if (m_ShadeVertexCount + pointCount >= 0x1770)
            return true;
        for (int index = 0; index < pointCount; ++index)
        {
            vertex->x = points[index].x;
            vertex->y = points[index].y;
            vertex->z = points[index].z;
            vertex->Diffuse = argb;
            ++vertex;
        }

        // The triangles -- a box as two, the cylinder as its side and
        // two fans, the rest as one fan round the last point.
        int const base = m_ShadeVertexCount;
        unsigned short* const index16 = m_ShadeIndices;
        if (pointCount == 4)
        {
            m_ShadeIndexCount += 6;
            int at = m_ShadeIndexCount - 6;
            index16[at++] = static_cast<unsigned short>(base);
            index16[at++] = static_cast<unsigned short>(base + 1);
            index16[at++] = static_cast<unsigned short>(base + 2);
            index16[at++] = static_cast<unsigned short>(base);
            index16[at++] = static_cast<unsigned short>(base + 2);
            index16[at++] = static_cast<unsigned short>(base + 3);
        }
        else if (shape == Universe::ZONE_SHAPE_CYLINDER)
        {
            int at = m_ShadeIndexCount;
            m_ShadeIndexCount += 6;
            index16[at++] = static_cast<unsigned short>(base);
            index16[at++] = static_cast<unsigned short>(base + 1);
            index16[at++] = static_cast<unsigned short>(base + 2);
            index16[at++] = static_cast<unsigned short>(base);
            index16[at++] = static_cast<unsigned short>(base + 2);
            index16[at++] = static_cast<unsigned short>(base + 3);
            m_ShadeIndexCount += 0x30;
            for (int ring = 4; ring < 0x13; ++ring)
            {
                index16[at++] = static_cast<unsigned short>(base + ring);
                index16[at++] = static_cast<unsigned short>(base + ring + 1);
                index16[at++] = static_cast<unsigned short>(base + 0x14);
            }
            index16[at++] = static_cast<unsigned short>(base + 0x13);
            index16[at++] = static_cast<unsigned short>(base + 4);
            index16[at++] = static_cast<unsigned short>(base + 0x14);
            m_ShadeIndexCount += 0x30;
            for (int ring = 0x15; ring < 0x24; ++ring)
            {
                index16[at++] = static_cast<unsigned short>(base + ring);
                index16[at++] = static_cast<unsigned short>(base + ring + 1);
                index16[at++] = static_cast<unsigned short>(base + 0x25);
            }
            index16[at++] = static_cast<unsigned short>(base + 0x24);
            index16[at++] = static_cast<unsigned short>(base + 0x15);
            index16[at++] = static_cast<unsigned short>(base + 0x25);
        }
        else
        {
            int at = m_ShadeIndexCount;
            m_ShadeIndexCount += pointCount * 3 - 3;
            for (int fan = 0; fan < pointCount - 2; ++fan)
            {
                index16[at++] = static_cast<unsigned short>(base + fan);
                index16[at++] = static_cast<unsigned short>(base + fan + 1);
                index16[at++] = static_cast<unsigned short>(base + pointCount - 1);
            }
            index16[at++] = static_cast<unsigned short>(base + pointCount - 2);
            index16[at++] = static_cast<unsigned short>(base);
            index16[at++] = static_cast<unsigned short>(base + pointCount - 1);
        }
        m_ShadeVertexCount += pointCount;
    }
    return true;
}

// ----------------------------------------------------------------------------------------
// The terrain patches
// ----------------------------------------------------------------------------------------

void CNNNavMap::DrawTerrainPatches()
{
    // FUN_0049c260.
    bool const rebuilt = BuildTerrainPatches(); // FUN_0049b600
    if (m_TerrainVertexCount == 0)
        return;

    // The modelview at the zone depth; depth test and culling off,
    // blending on (lighting and texturing are left as they are).
    BindMapModelview(this, NAV_MAP_ZONE_DEPTH);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    ApplyRenderStates(g_NavMapRsOn);
    NavMapLightingOff lightingOff;

    // The vertices into handle DAT_006720b8.
    RpVertexSrcDesc desc = MakeTexDesc(m_TerrainVertices, m_TerrainVertexCount);
    if (!NavMapUploadVertices(rebuilt, &g_NavMapBufferHandles[0], 0x142, m_TerrainVertexCount, &desc,
                              &m_TerrainVBOffset))
        return;

    // The indices.
    unsigned indexOffset = 0;
    if (g_NavMapIndexBuffer->CopyIndices(reinterpret_cast<void*>((intptr_t)(-1)),
                                         &indexOffset, m_TerrainIndices,
                                         (unsigned)m_TerrainIndexCount) != 0)
        return;
    if (g_NavMapIndexBuffer->SelectIB(reinterpret_cast<void*>((intptr_t)(-1)),
                                      m_TerrainVBOffset, 0, 0) != 0)
        return;

    // One draw per patch with its terrain texture on stage 0.
    IRenderPipeline* const pipeline = DALib::g_Pipeline;
    for (int patch = 0; patch < m_TerrainPatchCount; ++patch)
    {
        pipeline->SetTextureStageTexture(
            0, (m_TerrainShapes[m_TerrainPatchShape[patch]])->GetGPUHandle(0)); // +0x108
        pipeline->SetTextureStageState(0, 0xb, 0);
        ApplyStageStates(0, g_NavMapTssTexture);
        ApplyStageStates(1, g_NavMapTssDiffuse);
        g_NavMapDraw->DrawIndexedPrimitive(
            4, (unsigned)m_TerrainMinIndex[patch],
            (unsigned)m_TerrainNumVertices[patch],
            (unsigned)m_TerrainStartIndex[patch] + indexOffset,
            (unsigned)m_TerrainPatchIndexCount[patch]);
    }

    // The texture off, the state table 0x005d2e4c.
    pipeline->SetTextureStageTexture(0, nullptr);
    ApplyRenderStates(g_NavMapRsOff);
}

bool CNNNavMap::BuildTerrainPatches()
{
    // FUN_0049b600.
    int const zoneCount = static_cast<int>(m_MapZones.size());

    // Nothing moved -- once a second (DAT_005d2ecc) count the visited
    // terrain zones, and rebuild only when that count changed.
    if (m_PanOffset.x == m_TerrainCachePan[0] && m_PanOffset.y == m_TerrainCachePan[1] &&
        m_PanOffset.z == m_TerrainCachePan[2] && m_TerrainCacheZoom == m_ZoomScale &&
        m_TerrainCacheSystem == m_CurrentSystem->GetID())
    {
        double const sum = GetClientFrameTimeCapped() + static_cast<double>(m_TerrainRecheckTimer);
        m_TerrainRecheckTimer = static_cast<float>(sum);
        if (sum < 1.0) // TEST AH,5 + JP: on only when not less
            return false;
        m_TerrainRecheckTimer = static_cast<float>(sum - 1.0);
        int count = 0;
        for (int index = 0; index < zoneCount; ++index)
        {
            Universe::IZone const* const zone = m_MapZones[static_cast<size_t>(index)];
            if ((zone->GetProperties() & (Universe::ZONE_PROP_OBJECT_ZONE | Universe::ZONE_PROP_NEBULA | Universe::ZONE_PROP_EXCLUSION_ZONE)) == 0)
                continue;
            if (m_DebugShowAll != 0 || IsZoneVisited(zone, VISIT_SHOWN))
                ++count;
        }
        if (count == m_TerrainZoneCount)
            return false;
        m_TerrainZoneCount = count;
    }

    // The view it is built for, the frame, everything emptied.
    m_TerrainCachePan[0] = m_PanOffset.x;
    m_TerrainCachePan[1] = m_PanOffset.y;
    m_TerrainCachePan[2] = m_PanOffset.z;
    m_TerrainCacheZoom = m_ZoomScale;
    m_TerrainCacheSystem = m_CurrentSystem->GetID();
    NavMapFrame const frame = MakeZoneFrame(this);
    m_TerrainVertexCount = 0;
    m_TerrainIndexCount = 0;
    m_TerrainPatchCount = 0;
    int previousShape = -1;
    NavMapTexVertex* vertex = m_TerrainVertices;

    for (int zoneIndex = 0; zoneIndex < zoneCount; ++zoneIndex)
    {
        Universe::IZone const* const zone = m_MapZones[static_cast<size_t>(zoneIndex)];
        unsigned long const properties = zone->GetProperties();
        if ((properties & (Universe::ZONE_PROP_OBJECT_ZONE | Universe::ZONE_PROP_NEBULA | Universe::ZONE_PROP_EXCLUSION_ZONE)) == 0)
            continue;
        if (m_DebugShowAll == 0 && !IsZoneVisited(zone, VISIT_SHOWN))
            continue;

        // The terrain texture by the first property bit; a 0x8000
        // zone takes IZone slot 0x24's colour, brightened by 1.5 and clamped to 1.
        int shape = -1;
        bool noJitter = false;
        float colour[3] = {0.0f, 0.0f, 0.0f};
        if ((properties & 0x40) != 0)
            shape = 0;
        else if ((properties & 0x80) != 0)
            shape = 1;
        else if ((properties & 0x100) != 0)
            shape = 5;
        else if ((properties & 0x200) != 0)
            shape = 6;
        else if ((properties & 0x400) != 0)
            shape = 7;
        else if ((properties & 0x800) != 0)
            shape = 8;
        else if ((properties & 0x1000) != 0)
            shape = 3;
        else if ((properties & 0x2000) != 0)
            shape = 4;
        else if ((properties & Universe::ZONE_PROP_NEBULA) != 0)
        {
            shape = 2;
            Vector const& tint = zone->GetFogColor();
            colour[0] = static_cast<float>(static_cast<double>(tint.x) * static_cast<double>(NAV_MAP_ZONE_COLOUR_BOOST));
            colour[1] = static_cast<float>(static_cast<double>(tint.y) * static_cast<double>(NAV_MAP_ZONE_COLOUR_BOOST));
            colour[2] = static_cast<float>(static_cast<double>(tint.z) * static_cast<double>(NAV_MAP_ZONE_COLOUR_BOOST));
            for (int channel = 0; channel < 3; ++channel)
            {
                if (colour[channel] > 1.0f) // TEST AH,0x41 + JNZ: kept unless greater
                    colour[channel] = 1.0f;
            }
        }

        // 0x30000 zones are black, texture 2, unjittered; no texture
        // at all (or a missing shape) is no patch.
        if ((properties & Universe::ZONE_PROP_EXCLUSION_ZONE) != 0)
        {
            colour[0] = 0.0f;
            colour[1] = 0.0f;
            colour[2] = 0.0f;
            shape = 2;
            noJitter = true;
        }
        else if (shape == -1)
        {
            continue;
        }
        if (m_TerrainShapes[shape] == nullptr)
            continue;

        // Opaque, fading with the zoom during a transition, faint in
        // the zoomed view.
        int alpha = 0xff;
        if (m_Transition != 0)
            alpha = static_cast<int>(static_cast<double>(NAV_MAP_TERRAIN_ALPHA_SPAN) /
                                         static_cast<double>(m_ZoomScale) +
                                     static_cast<double>(NAV_MAP_TERRAIN_ALPHA_BASE)); // ftol
        else if (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
            alpha = 0x56;

        // A texture change opens a new patch.
        if (shape != previousShape)
        {
            int const patch = m_TerrainPatchCount;
            m_TerrainMinIndex[patch] = m_TerrainVertexCount;
            m_TerrainPatchShape[patch] = shape;
            m_TerrainNumVertices[patch] = 0;
            m_TerrainStartIndex[patch] = m_TerrainIndexCount;
            m_TerrainPatchIndexCount[patch] = 0;
            previousShape = shape;
            m_TerrainPatchCount = patch + 1;
        }

        // White at that alpha, or texture 2's colour.
        unsigned long argb = (static_cast<unsigned long>(alpha) << 24) | 0xffffff;
        if (shape == 2)
        {
            int const red = static_cast<int>(static_cast<double>(colour[0]) * static_cast<double>(NAV_MAP255));
            int const green = static_cast<int>(static_cast<double>(colour[1]) * static_cast<double>(NAV_MAP255));
            int const blue = static_cast<int>(static_cast<double>(colour[2]) * static_cast<double>(NAV_MAP255));
            unsigned long packed = (static_cast<unsigned long>(red) & 0xff) |
                                   (static_cast<unsigned long>(alpha) << 8);
            packed = (packed << 8) | (static_cast<unsigned long>(green) & 0xff);
            packed = (packed << 8) | (static_cast<unsigned long>(blue) & 0xff);
            argb = packed;
        }

        // The zone in map units; spheres and ellipsoids only.
        Vector const size = ZoneMapSize(zone, m_SystemScale);
        Transform const xform = ZoneMapTransform(zone, m_SystemScale);
        unsigned const zoneShape = zone->GetShape();
        Vector points[33];
        if (zoneShape == Universe::ZONE_SHAPE_SPHERE)
        {
            // 32 points round the sphere's equator.
            float angle = 0.0f;
            for (int index = 0; index < 32; ++index)
            {
                float const localX = static_cast<float>(sin(static_cast<double>(angle)) * static_cast<double>(size.x));
                float const localZ = static_cast<float>(cos(static_cast<double>(angle)) * static_cast<double>(size.x));
                TransformPoint(xform, localX, 0.0f, localZ, points[index]);
                angle = static_cast<float>(static_cast<double>(angle) + static_cast<double>(NAV_MAP_STEP32));
                if (!noJitter)
                    JitterTerrainPoint(points[index]);
            }
        }
        else if (zoneShape == Universe::ZONE_SHAPE_ELLIPSOID)
        {
            // 32 points of the ellipsoid's outline.
            float angle = 0.0f;
            for (int index = 0; index < 32; ++index)
            {
                ZoneEllipsePoint(zone, angle, m_SystemScale, xform, points[index]);
                if (!noJitter)
                    JitterTerrainPoint(points[index]);
                angle = static_cast<float>(static_cast<double>(angle) + static_cast<double>(NAV_MAP_STEP32));
            }
        }
        else
        {
            continue;
        }
        // The centre, jittered the same way.
        points[32] = xform.translation;
        if (!noJitter)
            JitterTerrainPoint(points[32]);

        // To the map frame.
        for (int index = 0; index < 33; ++index)
            ProjectToFrame(this, frame, points[index]);

        // The 33 vertices -- the texture spans 1 / (zoom * 0.09) map
        // units round the centre.
        int const base = m_TerrainVertexCount;
        m_TerrainVertexCount = base + 33;
        m_TerrainNumVertices[m_TerrainPatchCount - 1] += 33;
        double const uvScale = NAV_MAP_ONE / (static_cast<double>(m_ZoomScale) *
                                             static_cast<double>(NAV_MAP_TERRAIN_UV_SCALE));
        for (int index = 0; index < 32; ++index)
        {
            vertex->x = points[index].x;
            vertex->y = points[index].y;
            vertex->z = points[index].z;
            vertex->Diffuse = argb;
            vertex->u = static_cast<float>((static_cast<double>(points[index].x) -
                                            static_cast<double>(points[32].x)) * uvScale + NAV_MAP_HALF_D);
            vertex->v = static_cast<float>((static_cast<double>(points[index].y) -
                                            static_cast<double>(points[32].y)) * uvScale + NAV_MAP_HALF_D);
            ++vertex;
        }
        vertex->x = points[32].x;
        vertex->y = points[32].y;
        vertex->z = points[32].z;
        vertex->Diffuse = argb;
        vertex->u = 0.5f;
        vertex->v = 0.5f;
        ++vertex;

        // 32 triangles round the centre.
        m_TerrainPatchIndexCount[m_TerrainPatchCount - 1] += 0x60;
        unsigned short* const index16 = m_TerrainIndices;
        for (int fan = 0; fan < 31; ++fan)
        {
            index16[m_TerrainIndexCount++] = static_cast<unsigned short>(base + fan);
            index16[m_TerrainIndexCount++] = static_cast<unsigned short>(base + fan + 1);
            index16[m_TerrainIndexCount++] = static_cast<unsigned short>(base + 32);
        }
        index16[m_TerrainIndexCount++] = static_cast<unsigned short>(base + 31);
        index16[m_TerrainIndexCount++] = static_cast<unsigned short>(base);
        index16[m_TerrainIndexCount++] = static_cast<unsigned short>(base + 32);
    }
    return true;
}

// ----------------------------------------------------------------------------------------
// The trade lanes
// ----------------------------------------------------------------------------------------

void CNNNavMap::DrawTradeLanes()
{
    // FUN_004992b0. The animation frame, one step per 1/15 s.
    double const sum = GetClientFrameTimeCapped() + (double)m_TradeLaneFrameTimer;
    m_TradeLaneFrameTimer = (float)sum;
    if (sum > (double)NAV_MAP_TRADE_LANE_FRAME_TIME) // TEST AH,0x41 + JNZ: on only when greater
    {
        m_TradeLaneFrameTimer = (float)(sum - (double)NAV_MAP_TRADE_LANE_FRAME_TIME);
        int const frame = m_TradeLaneFrame + 1;
        m_TradeLaneFrame = frame;
        if (frame >= 0x10)
            m_TradeLaneFrame = 0;
    }

    bool const rebuilt = BuildTradeLanes(); // FUN_00498bd0
    if (m_TradeLaneVertexCount == 0)
        return;

    // The modelview at the zone depth, the line state.
    BeginMapLines(this, NAV_MAP_ZONE_DEPTH);
    // The frame's texture on stage 0, the stage and render tables.
    IRenderPipeline* const pipeline = DALib::g_Pipeline;
    pipeline->SetTextureStageTexture(0, m_TradeLaneShapes[m_TradeLaneFrame]->GetGPUHandle(0));
    pipeline->SetTextureStageState(0, 0xb, 0);
    ApplyStageStates(0, g_NavMapTssTexture);
    ApplyStageStates(1, g_NavMapTssDiffuse);
    ApplyRenderStates(g_NavMapRsOn);
    NavMapLightingOff lightingOff;

    // The vertices into handle DAT_006720c0.
    RpVertexSrcDesc desc = MakeTexDesc(m_TradeLaneVertices, m_TradeLaneVertexCount);
    if (!NavMapUploadVertices(rebuilt, &g_NavMapBufferHandles[2], 0x142, m_TradeLaneVertexCount,
                              &desc, &m_TradeLaneVBOffset))
        return;

    // The indices, the triangle list.
    unsigned indexOffset = 0;
    if (g_NavMapIndexBuffer->CopyIndices(reinterpret_cast<void*>((intptr_t)(-1)),
                                         &indexOffset, m_TradeLaneIndices,
                                         (unsigned)m_TradeLaneIndexCount) != 0)
        return;
    if (g_NavMapIndexBuffer->SelectIB(reinterpret_cast<void*>((intptr_t)(-1)),
                                      m_TradeLaneVBOffset, 0, 0) != 0)
        return;
    g_NavMapDraw->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, (unsigned)m_TradeLaneVertexCount, indexOffset,
                                       (unsigned)m_TradeLaneIndexCount);

    // The texture off, the state table 0x005d2e4c.
    pipeline->SetTextureStageTexture(0, nullptr);
    ApplyRenderStates(g_NavMapRsOff);
}

bool CNNNavMap::BuildTradeLanes()
{
    // FUN_00498bd0: rebuilt only when the pan, zoom, system or segment count changed.
    int const segmentCount = (int)m_LaneSegments.size();
    if (m_PanOffset.x == m_TradeLaneCachePan.x && m_PanOffset.y == m_TradeLaneCachePan.y &&
        m_PanOffset.z == m_TradeLaneCachePan.z && m_TradeLaneCacheZoom == m_ZoomScale &&
        m_TradeLaneCacheSystem == m_CurrentSystem->GetID() && m_TradeLaneCacheSegments == segmentCount)
        return false;

    // The view it is built for, everything emptied.
    m_TradeLaneCachePan = m_PanOffset;
    m_TradeLaneCacheZoom = m_ZoomScale;
    m_TradeLaneCacheSystem = m_CurrentSystem->GetID();
    m_TradeLaneCacheSegments = segmentCount;
    m_TradeLaneVertexCount = 0;
    m_TradeLaneIndexCount = 0;

    // The frame and the band's half width from the zoom.
    NavMapFrame const frame = MakeZoneFrame(this);
    float const zoomM1 = static_cast<float>(static_cast<double>(m_ZoomScale) - 1.0);
    float const halfWidth = static_cast<float>(static_cast<double>(zoomM1) *
                                                   static_cast<double>(NAV_MAP_LANE_WIDTH_PER_ZOOM) *
                                                   static_cast<double>(NAV_MAP_LANE_WIDTH_SCALE) +
                                               static_cast<double>(NAV_MAP_LANE_WIDTH_BASE));
    if (segmentCount <= 0)
        return true;

    NavMapTexVertex* vertex = m_TradeLaneVertices;
    unsigned short* const index16 = m_TradeLaneIndices;
    for (int segment = 0; segment < segmentCount; ++segment)
    {
        // Both ends to the map frame.
        NavMapSegment const& lane = m_LaneSegments[(size_t)segment];
        Vector from;
        Vector to;
        from = lane.Start;
        to = lane.End;
        ProjectToFrame(this, frame, from);
        ProjectToFrame(this, frame, to);

        // Six triangles' indices (two quads either side of the line).
        int const base = m_TradeLaneVertexCount;
        int at = m_TradeLaneIndexCount;
        m_TradeLaneIndexCount += 12;
        int const offsets[12] = {0, 1, 2, 2, 3, 1, 4, 5, 6, 6, 7, 5};
        for (int corner = 0; corner < 12; ++corner)
            index16[at++] = (unsigned short)(base + offsets[corner]);
        m_TradeLaneVertexCount = base + 8;

        // The side offset from atan2(dx, dy) + a quarter turn -- sin
        // times the half width unrounded; cos rounded, times the half width, used unrounded on
        // this side and rounded on the other.
        double const dx = static_cast<double>(to.x) - static_cast<double>(from.x);
        double const dy = static_cast<double>(to.y) - static_cast<double>(from.y);
        double const angle = atan2(dx, dy) + NAV_MAP_QUARTER_TURN;
        double const sideX = sin(angle) * static_cast<double>(halfWidth);
        float const cosF = static_cast<float>(cos(angle));
        double const sideY = static_cast<double>(cosF) * static_cast<double>(halfWidth);
        float const sideYF = static_cast<float>(sideY);
        float const nearPlusX = static_cast<float>(sideX + static_cast<double>(from.x));
        float const nearPlusY = static_cast<float>(static_cast<double>(from.y) + sideY);
        float const farPlusX = static_cast<float>(sideX + static_cast<double>(to.x));
        float const farPlusY = static_cast<float>(static_cast<double>(to.y) + sideY);
        float const nearMinusX = static_cast<float>(-sideX + static_cast<double>(from.x));
        float const nearMinusY = static_cast<float>(static_cast<double>(from.y) + static_cast<double>(-sideYF));
        float const farMinusX = static_cast<float>(-sideX + static_cast<double>(to.x));
        float const farMinusY = static_cast<float>(static_cast<double>(to.y) + static_cast<double>(-sideYF));

        // The eight vertices -- on the line opaque at u 0.5, at the
        // edges transparent at u 1; v 0 at From, 1 at To.
        NavMapTexVertex const band[8] = {
            {from.x, from.y, from.z, 0xffffffff, 0.5f, 0.0f},
            {nearPlusX, nearPlusY, from.z, 0x00ffffffu, 1.0f, 0.0f},
            {to.x, to.y, to.z, 0xffffffff, 0.5f, 1.0f},
            {farPlusX, farPlusY, to.z, 0x00ffffffu, 1.0f, 1.0f},
            {from.x, from.y, from.z, 0xffffffff, 0.5f, 0.0f},
            {nearMinusX, nearMinusY, from.z, 0x00ffffffu, 1.0f, 0.0f},
            {to.x, to.y, to.z, 0xffffffff, 0.5f, 1.0f},
            {farMinusX, farMinusY, to.z, 0x00ffffffu, 1.0f, 1.0f}};
        for (int corner = 0; corner < 8; ++corner)
        {
            *vertex = band[corner];
            ++vertex;
        }
    }
    return true;
}

// ----------------------------------------------------------------------------------------
// The zone outlines
// ----------------------------------------------------------------------------------------

void CNNNavMap::DrawZoneOutlines()
{
    // FUN_0049aa30: nothing unless m_DrawZoneOutlines (+0x898). Retail only ever stores zero to
    // it (the constructor, 0048e337), so the stock game never draws the outlines; the port's
    // constructor stores the freelancer.ini [Developer] switch nav_map_zone_outlines there.
    if (m_DrawZoneOutlines == 0)
        return;

    // The modelview: the map rotation moved to the zone depth and bound as it is (no
    // TransformXform, unlike BindMapModelview), the line state, one triangle list.
    Vector const depth = {0.0f, 0.0f, NAV_MAP_ZONE_DEPTH};
    Transform model;
    model.rotation = m_MapRotation;
    model.translation = depth;
    Win3DBindModelview(nullptr, &model); // FUN_00422690(0, &Model)
    BeginOutlineBatch();

    // The map frame at the current pan / zoom. MakeZoneFrame's sums, except that the pan term
    // is rounded per component and added by FUN_00423b30: the corner -m_MapSize / 2
    // (FUN_00423b60 from zero), moved out by half the size times (zoom - 1) (the x product
    // rounded, y / z not), plus the pan times the zoom; the size times the zoom.
    Vector half;
    half.x = m_MapSize.x * NAV_MAP_HALF;
    half.y = m_MapSize.y * NAV_MAP_HALF;
    half.z = m_MapSize.z * NAV_MAP_HALF;
    Vector const zero = {0.0f, 0.0f, 0.0f};
    Vector corner;
    Win3DVec3Sub(&corner, &zero, &half); // FUN_00423b60
    float const zoomM1 = static_cast<float>(static_cast<double>(m_ZoomScale) - 1.0);
    float const growX = static_cast<float>(static_cast<double>(m_MapSize.x * NAV_MAP_HALF) *
                                           static_cast<double>(zoomM1));
    Vector shifted;
    shifted.x = static_cast<float>(static_cast<double>(corner.x) - static_cast<double>(growX));
    shifted.y = static_cast<float>(static_cast<double>(corner.y) -
                                   static_cast<double>(m_MapSize.y * NAV_MAP_HALF) *
                                       static_cast<double>(zoomM1));
    shifted.z = static_cast<float>(static_cast<double>(corner.z) -
                                   static_cast<double>(m_MapSize.z * NAV_MAP_HALF) *
                                       static_cast<double>(zoomM1));
    Vector panZoom;
    panZoom.x = static_cast<float>(static_cast<double>(m_PanOffset.x) * static_cast<double>(m_ZoomScale));
    panZoom.y = static_cast<float>(static_cast<double>(m_PanOffset.y) * static_cast<double>(m_ZoomScale));
    panZoom.z = static_cast<float>(static_cast<double>(m_PanOffset.z) * static_cast<double>(m_ZoomScale));
    Vector origin;
    Win3DVec3Add(&origin, &shifted, &panZoom); // FUN_00423b30
    NavMapFrame frame;
    frame.Origin = origin;
    frame.Size[0] = static_cast<float>(static_cast<double>(m_MapSize.x) * static_cast<double>(m_ZoomScale));
    frame.Size[1] = static_cast<float>(static_cast<double>(m_MapSize.y) * static_cast<double>(m_ZoomScale));
    frame.Size[2] = static_cast<float>(static_cast<double>(m_MapSize.z) * static_cast<double>(m_ZoomScale));

    std::list<Universe::SystemZone> const* const zones = m_CurrentSystem->GetZones(); // ISystem +0x18
    int batchPoints = 0;
    for (std::list<Universe::SystemZone>::const_iterator it = zones->begin(); it != zones->end(); ++it)
    {
        // Retail copies the whole 0xc0c-byte entry to the stack (0049ad5b) and reads only its
        // zone pointer.
        Universe::IZone const* const zone = it->Zone;
        // m_OutlineObjectOrNebulaZonesOnly (+0xb48, also only ever zeroed) keeps the object and
        // nebula zones (0xffc0).
        if (m_OutlineObjectOrNebulaZonesOnly != 0 &&
            (zone->GetProperties() & (Universe::ZONE_PROP_OBJECT_ZONE | Universe::ZONE_PROP_NEBULA)) == 0)
            continue;

        // The zone's size and transform in map units, then its outline points by shape (jump
        // table 0x0049b5f0).
        Vector size = ZoneMapSize(zone, m_SystemScale);
        Transform const xform = ZoneMapTransform(zone, m_SystemScale);
        Vector points[16];
        int pointCount = 0;
        switch (zone->GetShape())
        {
        case Universe::ZONE_SHAPE_SPHERE:
        {
            // 16 points round the equator (the local XZ plane).
            pointCount = 16;
            float angle = 0.0f;
            for (int index = 0; index < 16; ++index)
            {
                float const localX = static_cast<float>(sin(static_cast<double>(angle)) * static_cast<double>(size.x));
                float const localZ = static_cast<float>(cos(static_cast<double>(angle)) * static_cast<double>(size.x));
                TransformPoint(xform, localX, 0.0f, localZ, points[index]);
                angle = static_cast<float>(static_cast<double>(angle) + static_cast<double>(NAV_MAP_STEP16));
            }
            break;
        }
        case Universe::ZONE_SHAPE_ELLIPSOID:
        {
            // 16 points of the outline in the world XZ plane: the surface distance along
            // (sin, 0, cos) through IZone slot 0x40, times SystemScale, about the centre (the
            // products unrounded; retail builds each point through FUN_00422b80).
            pointCount = 16;
            float angle = 0.0f;
            for (int index = 0; index < 16; ++index)
            {
                Vector dir;
                dir.y = 0.0f;
                dir.x = static_cast<float>(sin(static_cast<double>(angle)));
                dir.z = static_cast<float>(cos(static_cast<double>(angle)));
                double const radius = zone->GetRadiusAlong(dir) * static_cast<double>(m_SystemScale);
                points[index].x = static_cast<float>(static_cast<double>(dir.x) * radius +
                                                     static_cast<double>(xform.translation.x));
                points[index].y = static_cast<float>(static_cast<double>(dir.y) * radius +
                                                     static_cast<double>(xform.translation.y));
                points[index].z = static_cast<float>(static_cast<double>(dir.z) * radius +
                                                     static_cast<double>(xform.translation.z));
                angle = static_cast<float>(static_cast<double>(angle) + static_cast<double>(NAV_MAP_STEP16));
            }
            break;
        }
        case Universe::ZONE_SHAPE_BOX:
        {
            // The four top corners.
            size.x = size.x * NAV_MAP_HALF;
            pointCount = 4;
            size.y = size.y * NAV_MAP_HALF;
            size.z = size.z * NAV_MAP_HALF;
            TransformPoint(xform, size.x, size.y, size.z, points[0]);
            TransformPoint(xform, -size.x, size.y, size.z, points[1]);
            TransformPoint(xform, -size.x, size.y, -size.z, points[2]);
            TransformPoint(xform, size.x, size.y, -size.z, points[3]);
            break;
        }
        case Universe::ZONE_SHAPE_CYLINDER:
        {
            // The side through the axis: radius Size.x, half length Size.y / 2.
            size.y = size.y * NAV_MAP_HALF;
            pointCount = 4;
            TransformPoint(xform, size.x, size.y, 0.0f, points[0]);
            TransformPoint(xform, -size.x, size.y, 0.0f, points[1]);
            TransformPoint(xform, -size.x, -size.y, 0.0f, points[2]);
            TransformPoint(xform, size.x, -size.y, 0.0f, points[3]);
            break;
        }
        default:
            // Ring, mesh and invalid zones have no outline (retail's jump table goes straight
            // to the batch test, 0049b55e).
            break;
        }

        if (pointCount != 0)
        {
            // To the map frame, then a closed loop of red bands (opaque on the line, fading
            // to transparent at the edges).
            for (int index = 0; index < pointCount; ++index)
                ProjectToFrame(this, frame, points[index]);
            unsigned char const centre[4] = {0xff, 0x00, 0x00, 0xff};
            unsigned char const edge[4] = {0x1f, 0x00, 0x00, 0x00};
            // FUN_00498470 takes both ends by value: copies of the two points.
            for (int index = 0; index < pointCount - 1; ++index)
            {
                Vector from;
                from = points[index];
                Vector to;
                to = points[index + 1];
                NavMapDrawBand(&from.x, &to.x, centre, edge, NAV_MAP_OUTLINE_WIDTH); // FUN_00498470
            }
            Vector last;
            last = points[pointCount - 1];
            Vector first;
            first = points[0];
            NavMapDrawBand(&last.x, &first.x, centre, edge, NAV_MAP_OUTLINE_WIDTH);
            batchPoints += pointCount;
        }

        // Every 256 points the list is drawn and a new one begun under the same state (the
        // modelview stays bound).
        if (batchPoints >= NAV_MAP_OUTLINE_BATCH_POINTS)
        {
            batchPoints = 0;
            Win3DEnd(); // FUN_00421690
            BeginOutlineBatch();
        }
    }

    Win3DEnd(); // FUN_00421690 (tail jump)
}
