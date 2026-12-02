// The nav map's drawing: slot 13 Draw and the helpers only it reaches (the map meshes, the jump
// links and routes, the zone shading, the terrain patches, the trade lanes, the labels and the
// group markers). See nn_navmap.h.
//
// Floating point: retail keeps intermediates on the x87 stack (extended precision) and rounds
// only where it stores a float. The port models the stack with double and rounds with
// static_cast<float> exactly where retail has an FSTP dword; each function's comments name the
// spots where retail's rounding differs between otherwise identical sequences.
//
// Retail: freelancer.exe, Client\Interface\NeuroNet\NavMap.cpp, class NeuroNetNavMap.

#include "NeuroNet/NavMap/nn_navmap.h"
#include "NeuroNet/Missions/best_path.h"              // BestPathGetWaypointCount (FUN_004c4fb0), FUN_004c5040 / 5490
#include "Core/player_state.h" // GetPlayerStarSystemIDRetail (FUN_004c4830), visit flags
#include "Common/Graphics/client_mesh_load.h"       // CClientMeshHolder::LoadFromPath, CMeshHolder::Render / Position
#include "Common/Fonts/font_atlas.h"             // FontAtlasSetDrawColor (FUN_00417780)
#include "Common/Fonts/font_imp.h"               // FindMenuFontImp (FUN_004177b0)
#include "Common/Fonts/font_string.h"            // Font::String (FUN_004144b0 ...)
#include "Core/game_options.h"           // GetGameOption (FUN_005792b0)
#include "Core/globals.h"                // g_RenderSurfaceWidth / Height, GetClientFrameTimeCapped
#include "Core/widescreen.h"   // port-only (widescreen)
#include "Space/HUD/hud_target.h"             // HUDShipOfObjRw (FUN_00543320)
#include "Common/Fonts/ids_strings.h"            // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/mouse.h"          // GetClientSoftwareCursor (DAT_00616840 / 44)
#include "NeuroNet/Economy/nn_inventory.h"           // IsPlayerDockedRetail (FUN_004c4810)
#include "NeuroNet/Controls/nn_text_scratch.h"        // g_NNTextScratchB (DAT_0066fc60)
#include "NeuroNet/Controls/nn_ui_pulse.h"            // NNUIPulseBlendARGB, NNReputationColorARGB, the palette
#include "Space/player_behavior.h"        // GetPlayerObjRW (FUN_0054baf0)
#include "Space/player_spawn.h"           // GetPlayerWaypointCountRetail (FUN_004c4690)
#include "Interface/rich_text_win.h"          // RichTextWin : WinControl
#include "Space/Cameras/space_camera.h"           // CSpaceCamera, AsCamera
#include "Space/Environment/star_sphere.h"            // Win3DBindModelview (FUN_00422690)
#include "Interface/text_win.h"               // TextWinProjectExtent / TextWinProjectPoint
#include "Common/Graphics/texture_shapes.h"         // TextureRef::GetGPUHandle (FUN_00425640)
#include "Interface/UIPage/ui_scroll.h"              // CUIScroll : WinControl
#include "Interface/win3d.h"                  // WIN3D_VISIBLE, Win3DGetCamera
#include "Interface/win3d_immediate.h"        // Win3DBegin / Vertex / Color / Viewport ...
#include "Interface/win3d_render.h"           // Win3DApplyCamera (FUN_00422950)
#include "Interface/win3d_renderables.h"      // Win3DFlushBeforeOverlayDraw (FUN_0045a9f0)
#include "Interface/wire_controls.h"          // WireControlsJoinColumn (FUN_005a4b50)
#include "X86Math/X86Math.h"                // Transform, Matrix, Vector, CI3DMathEngine
#include "Common/Object.h"         // CShip::get_target
#include "Common/Csys.h"            // Acquire3DMathEngine (FUN_005b73e0), Transform
#include "Common/IObjInspectImpl.h"           // IObjRW
#include "Common/Reputation.h"      // Reputation::Vibe::GetGroupFeelingsTowards
#include "Common/CmnMisc.h"            // SinglePlayer
#include "Common/Universe.h"
#include "DALib/DALib.h"                  // DALib::g_Engine / g_Pipeline
#include "DACOM/DACOM.h"                  // FDUMP
#include "EngBase/EngBase.h"         // IEngine
#include "Common/Fonts/font.h"                   // IFont
#include "Render/IRenderPipeline.h"

#include <math.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>

// DAT_006720ac / b0 / b4 and the three buffer handles DAT_006720b8 / bc / c0 (nn_navmap.cpp).
extern IRPVertexBuffer* g_NavMapVertexBuffer;
extern IRPIndexBuffer* g_NavMapIndexBuffer;
extern IRPDraw* g_NavMapDraw;
extern void* g_NavMapBufferHandles[3];

namespace
{
    // s_E:\FL\Scratch\Source\Client\nn\NN_NavMap.cpp -- the source file retail's viewport calls
    // name.
    char const g_NavMapCpp[] = "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_NavMap.cpp";
    char const g_NavMapLegendMesh[] = "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_legend.3db";
    char const g_NavMapGroupMarkerMesh[] =
        "Interface\\NeuroNet\\NavMap\\NewNavMap\\SpaceObjects\\NAV_playership.3db";

    // DAT_005c7f68 -- 1/255 as the float 0x3b808081; DAT_005c75d8 -- 255.0f.
    float const NAV_MAP_INV255 = 0.003921568859368563f;
    float const NAV_MAP255 = 255.0f;
    // DAT_005d3e0c -- a system-view item is drawn only from this size on (Size * SystemScale).
    float const NAV_MAP_MIN_DRAW_SIZE = 550.0f;
    // DAT_005d3e08 -- the zoomed view draws an item only within this (squared) of the pan.
    float const NAV_MAP_ZOOM_DRAW_DIST2 = 0.30000001192092896f; // 0x3e99999a
    // DAT_005d3e04 -- the half gap between a two-digit waypoint number's digits.
    float const NAV_MAP_DIGIT_HALF_GAP = 0.00800000037997961f; // 0x3c03126f
    // 0x3ecccccd -- a numberless waypoint marker is drawn at 0.4 of its size.
    float const NAV_MAP_PLAIN_MARKER_SCALE = 0.4000000059604645f;
    // 0xbf35c28f -- the flat map's depth in the info-card / legend / base-list modes.
    float const NAV_MAP_FLAT_DEPTH = -0.7099999785423279f;
    // 0xbf0ccccc -- the depth of the zone shading, terrain, trade lanes and group markers (one
    // ulp above -0.55f).
    float const NAV_MAP_ZONE_DEPTH = -0.5499999523162842f;
    // DAT_005d3c50 / DAT_005d3c48 (doubles) -- the legend mesh's stretch.
    double const NAV_MAP_LEGEND_SCALE_X = 1.175;
    double const NAV_MAP_LEGEND_SCALE_Y = 1.5;
    // DAT_005d3e88 (double) -- a quarter turn as retail spells it (not the nearest double to
    // pi/2: 0x3ff921fb54411744).
    double const NAV_MAP_QUARTER_TURN = 1.57079632675;
    // 0x3ba3d70a / 0x3b656042 -- the band half-widths.
    float const NAV_MAP_LINK_WIDTH = 0.004999999888241291f;
    float const NAV_MAP_ROUTE_WIDTH = 0.003500000108033419f;
    // 0x3b23d70a -- the zone outlines' band half width (FUN_0049aa30).
    float const NAV_MAP_OUTLINE_WIDTH = 0.0024999999441206455f;
    // FUN_0049aa30 draws its triangle list and begins a new one once this many outline points
    // are in it.
    int const NAV_MAP_OUTLINE_BATCH_POINTS = 0x100;
    // 0x3f000000 -- the texture's centre line.
    float const NAV_MAP_HALF = 0.5f;
    // DAT_005c89b8 / DAT_005c89c0 / DAT_005c75e8 (doubles).
    double const NAV_MAP_ONE = 1.0;
    double const NAV_MAP_BYTE_MAX = 255.0;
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
    // DAT_005d3e4c -- the group markers' size factor.
    float const NAV_MAP_GROUP_MARKER_FACTOR = 60.0f;
    // DAT_005d3eec / DAT_005d3ee8 -- a label's height from the font's fixed height.
    float const NAV_MAP_LABEL_HEIGHT_SCALE = 33.333335876464844f;   // 0x42055556
    float const NAV_MAP_LABEL_HEIGHT_FACTOR = 0.017999999225139618f; // 0x3c9374bc
    // DAT_005d043c / DAT_005d3ee4 -- the label frame's half extents.
    float const NAV_MAP_LABEL_FRAME_X = 0.20000000298023224f; // 0x3e4ccccd
    float const NAV_MAP_LABEL_FRAME_Y = 0.18000000715255737f; // 0x3e3851ec
    // DAT_005cb88c / DAT_005d3ee0 / 0x3cf5c28f -- the label's lift, the second projection's
    // depth offset and the projected box's height.
    float const NAV_MAP_LABEL_LIFT = 0.05000000074505806f;  // 0x3d4ccccd
    float const NAV_MAP_LABEL_BACK = 0.10000000149011612f;  // 0x3dcccccd
    float const NAV_MAP_LABEL_BOX_H = 0.029999999329447746f; // 0x3cf5c28f
    // DAT_005d3ed8 / DAT_005d3ed0 (doubles) -- the rect test shrinks X by 0.9 and widens W by 1.2.
    double const NAV_MAP_LABEL_RECT_X = 0.9;
    double const NAV_MAP_LABEL_RECT_W = 1.2;
    // DAT_005d2ee8 -- a placed label reserves 1.4 times its size.
    float const NAV_MAP_LABEL_RESERVE = 1.399999976158142f; // 0x3fb33333
    // DAT_005d3efc / DAT_005d3ef8 / DAT_005d3ef4 / DAT_005d3ef0 -- the label frame's bounds.
    float const NAV_MAP_LABEL_MAX_RIGHT = 0.20999999344348907f; // 0x3e570a3d
    float const NAV_MAP_LABEL_MIN_LEFT = -0.20999999344348907f; // 0xbe570a3d
    float const NAV_MAP_LABEL_MAX_DROP = 0.19200000166893005f;  // 0x3e449ba6
    float const NAV_MAP_LABEL_MIN_TOP = -0.1979999989271164f;   // 0xbe4ac083

    // The render-state and texture-stage tables at 0x005d2e34 / 0x005d2e4c / 0x005d2e5c /
    // 0x005d2e94 ({state, value} pairs up to a zero state).
    struct NavMapStatePair
    {
        int state;
        int value;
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
        for (NavMapStatePair const* pair = table; pair->state != 0; ++pair)
            pipeline->SetRenderState((D3DRENDERSTATETYPE)pair->state, pair->value); // +0xf0
    }

    void ApplyStageStates(int stage, NavMapStatePair const* table)
    {
        IRenderPipeline* const pipeline = DALib::g_Pipeline;
        for (NavMapStatePair const* pair = table; pair->state != 0; ++pair)
            pipeline->SetTextureStageState(stage, pair->state, pair->value); // +0xf8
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
        desc.flags = 2;
        desc.position.base = vertices;
        desc.position.byteSize = 0xc;
        desc.position.stride = 0x10;
        desc.diffuse.base = vertices + 0xc;
        desc.diffuse.byteSize = 4;
        desc.diffuse.stride = 0x10;
        desc.srcFvf = 0x42;
        desc.srcCount = (unsigned)count;
        return desc;
    }
    RpVertexSrcDesc MakeTexDesc(NavMapTexVertex const* source, int count)
    {
        unsigned char const* const vertices = reinterpret_cast<unsigned char const*>(source);
        RpVertexSrcDesc desc;
        memset(&desc, 0, sizeof(desc));
        desc.flags = 2;
        desc.position.base = vertices;
        desc.position.byteSize = 0xc;
        desc.position.stride = 0x18;
        desc.diffuse.base = vertices + 0xc;
        desc.diffuse.byteSize = 4;
        desc.diffuse.stride = 0x18;
        desc.tex[0].base = vertices + 0x10;
        desc.tex[0].byteSize = 8;
        desc.tex[0].stride = 0x18;
        desc.srcFvf = 0x142;
        desc.srcCount = (unsigned)count;
        return desc;
    }

    CI3DMathEngine* NavMapMath()
    {
        if (g_NavMapMath == nullptr)
            g_NavMapMath = Acquire3DMathEngine(); // FUN_005b73e0
        return g_NavMapMath;
    }

    // The modelview every map drawer binds (inlined in FUN_00497360 and the others): the rotation +0x3d4 with the offset (0, 0, Depth), pushed through
    // CI3DMathEngine::TransformXform (slot 10) of the zero vector, bound with FUN_00422690(0, ...).
    void BindMapModelview(CNeuroNetNavMap const* map, float depth)
    {
        Transform offset;
        offset.rotation = map->m_MapRotation;
        offset.translation = {0.0f, 0.0f, depth};
        Transform model;
        model.rotation = map->m_MapRotation;
        Vector zero;
        zero = {0.0f, 0.0f, 0.0f};
        CI3DMathEngine* const math = NavMapMath();
        math->TransformXform(model.translation, offset, zero);
        Win3DBindModelview(nullptr, &model); // FUN_00422690
    }

    // BindMapModelview, then lighting, depth test, culling and texturing off, blending on at
    // SRCALPHA / INVSRCALPHA.
    void BeginMapLines(CNeuroNetNavMap const* map, float depth)
    {
        BindMapModelview(map, depth);
        Win3DDisable(WIN3D_LIGHTING_CAP); // FUN_00421ed0
        Win3DDisable(WIN3D_DEPTH_TEST);
        Win3DDisable(WIN3D_CULL_FACE);
        Win3DDisable(WIN3D_TEXTURE2D);
        Win3DEnable(WIN3D_BLEND);        // FUN_00421dd0
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA); // FUN_004220c0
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
        Vector origin;
        float size[3];
    };

    NavMapFrame MakeZoneFrame(CNeuroNetNavMap const* map)
    {
        double const zoom = (double)map->m_ZoomScale;
        float const half0 = map->m_MapSize.x * 0.5f; // exact
        float const half1 = map->m_MapSize.y * 0.5f;
        float const half2 = map->m_MapSize.z * 0.5f;
        float const zoomM1 = (float)(zoom - 1.0);
        float const term0 =
            (float)((double)half0 * (double)zoomM1);
        double const term1 = (double)half1 * (double)zoomM1;
        double const term2 = (double)half2 * (double)zoomM1;
        float const base0 =
            (float)((double)(-half0) - (double)term0);
        float const base1 = (float)((double)(-half1) - term1);
        double const base2 = (double)(-half2) - term2;
        double const pan0 = (double)map->m_PanOffset.x * zoom;
        float const pan1 = (float)((double)map->m_PanOffset.y * zoom);
        float const pan2 = (float)((double)map->m_PanOffset.z * zoom);
        NavMapFrame frame;
        frame.origin.x = (float)(pan0 + (double)base0);
        frame.origin.y = (float)((double)pan1 + (double)base1);
        frame.origin.z = (float)((double)pan2 + base2);
        frame.size[0] = (float)((double)map->m_MapSize.x * zoom);
        frame.size[1] = (float)((double)map->m_MapSize.y * zoom);
        frame.size[2] = (float)((double)map->m_MapSize.z * zoom);
        return frame;
    }

    // A point in map units to the map frame, in place (the builders' projection loops, e.g.
    // FUN_00498bd0): x from (EX + x) / 2EX, y from 1 - (EZ + z) / 2EZ,
    // z the frame's depth. 2EX / 2EZ are rounded to float here (they are not in FUN_004a1ce0).
    void ProjectToFrame(CNeuroNetNavMap const* map, NavMapFrame const& frame, Vector& point)
    {
        float const extentX = map->m_MapExtentX;
        float const extentZ = map->m_MapExtentZ;
        float const twoX = static_cast<float>(static_cast<double>(extentX) + static_cast<double>(extentX));
        float const twoZ = static_cast<float>(static_cast<double>(extentZ) + static_cast<double>(extentZ));
        double const x = (static_cast<double>(extentX) + static_cast<double>(point.x)) /
                        static_cast<double>(twoX) * static_cast<double>(frame.size[0]);
        double const y = (NAV_MAP_ONE - (static_cast<double>(extentZ) + static_cast<double>(point.z)) /
                                          static_cast<double>(twoZ)) *
                        static_cast<double>(frame.size[1]);
        point.x = static_cast<float>(static_cast<double>(frame.origin.x) + x);
        point.y = static_cast<float>(static_cast<double>(frame.origin.y) + y);
        point.z = static_cast<float>(static_cast<double>(frame.size[2]) +
                                      static_cast<double>(frame.origin.z));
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

    // Win3DColor4Ub with the four bytes of an RGBA quad (every FUN_00421b70 call of the band
    // drawers loads them from memory as R, G, B, A).
    void BandColor(unsigned char const* rgba)
    {
        Win3DColor4Ub(rgba[0], rgba[1], rgba[2], rgba[3]); // FUN_00421b70
    }

    // The corners FUN_00498470 / FUN_00498730 compute from the segment From -> To and the
    // half width: the side offset from the angle atan2(dx, dy) + a quarter turn, with retail's
    // mixed rounding (the x offset is used unrounded once, the y offset is float(float(cos) * W)).
    struct NavMapBand
    {
        float near1[2]; // From + side (x unrounded side, y rounded)
        float far1[2];  // To + side (both rounded)
        float near2[2]; // From - side
        float far2[2];  // To - side
    };

    NavMapBand MakeBand(float const* from, float const* to, float width)
    {
        // atan2 of (To.x - From.x, To.y - From.y) plus the constant, sin / cos of it; cos is
        // rounded to float before its multiply, sin is not.
        double const dx = (double)to[0] - (double)from[0];
        double const dy = (double)to[1] - (double)from[1];
        double const angle = atan2(dx, dy) + NAV_MAP_QUARTER_TURN;
        float const cosF = (float)cos(angle);
        double const sideX = sin(angle) * (double)width;
        float const sideXF = (float)sideX;
        float const sideYF =
            (float)((double)cosF * (double)width);
        NavMapBand band;
        band.near1[0] = (float)(sideX + (double)from[0]);
        band.near1[1] = (float)((double)sideYF + (double)from[1]);
        band.far1[0] = (float)((double)sideXF + (double)to[0]);
        band.far1[1] = (float)((double)sideYF + (double)to[1]);
        // The other side, from the rounded
        // offsets.
        band.near2[0] = (float)((double)from[0] - (double)sideXF);
        band.near2[1] = (float)((double)from[1] - (double)sideYF);
        band.far2[0] = (float)((double)to[0] - (double)sideXF);
        band.far2[1] = (float)((double)to[1] - (double)sideYF);
        return band;
    }

    // FUN_00498470 (cdecl From, To by value, CenterRgba, EdgeRgba, Width) -- a band of two
    // triangle pairs either side of From -> To, CenterRgba on the line, EdgeRgba at the edges
    // (the caller's Win3DBegin(4) triangle list).
    void NavMapDrawBand(float const* from, float const* to, unsigned char const* centerRGBA,
                        unsigned char const* edgeRGBA, float width)
    {
        NavMapBand const band = MakeBand(from, to, width);
        BandColor(centerRGBA);
        Win3DVertex3f(from[0], from[1], from[2]); // FUN_00421cc0
        BandColor(edgeRGBA);
        Win3DVertex3f(band.near1[0], band.near1[1], from[2]);
        BandColor(centerRGBA);
        Win3DVertex3f(to[0], to[1], to[2]);
        Win3DVertex3f(to[0], to[1], to[2]);
        BandColor(edgeRGBA);
        Win3DVertex3f(band.far1[0], band.far1[1], to[2]);
        Win3DVertex3f(band.near1[0], band.near1[1], from[2]);

        BandColor(centerRGBA);
        Win3DVertex3f(from[0], from[1], from[2]);
        BandColor(edgeRGBA);
        Win3DVertex3f(band.near2[0], band.near2[1], from[2]);
        BandColor(centerRGBA);
        Win3DVertex3f(to[0], to[1], to[2]);
        Win3DVertex3f(to[0], to[1], to[2]);
        BandColor(edgeRGBA);
        Win3DVertex3f(band.far2[0], band.far2[1], to[2]);
        Win3DVertex3f(band.near2[0], band.near2[1], from[2]);
    }

    // FUN_00498730 -- FUN_00498470 with texture coordinates (FUN_00421ca0): u 0.5 on the line,
    // 1 at the edges; v 0 at From, 1 at To.
    void NavMapDrawTexturedBand(float const* from, float const* to,
                                unsigned char const* centerRGBA, unsigned char const* edgeRGBA,
                                float width)
    {
        NavMapBand const band = MakeBand(from, to, width);
        BandColor(centerRGBA);
        Win3DTexCoord2f(NAV_MAP_HALF, 0.0f);
        Win3DVertex3f(from[0], from[1], from[2]);
        BandColor(edgeRGBA);
        Win3DTexCoord2f(1.0f, 0.0f);
        Win3DVertex3f(band.near1[0], band.near1[1], from[2]);
        BandColor(centerRGBA);
        Win3DTexCoord2f(NAV_MAP_HALF, 1.0f);
        Win3DVertex3f(to[0], to[1], to[2]);
        Win3DTexCoord2f(NAV_MAP_HALF, 1.0f);
        Win3DVertex3f(to[0], to[1], to[2]);
        BandColor(edgeRGBA);
        Win3DTexCoord2f(1.0f, 1.0f);
        Win3DVertex3f(band.far1[0], band.far1[1], to[2]);
        Win3DTexCoord2f(1.0f, 0.0f);
        Win3DVertex3f(band.near1[0], band.near1[1], from[2]);

        BandColor(centerRGBA);
        Win3DTexCoord2f(NAV_MAP_HALF, 0.0f);
        Win3DVertex3f(from[0], from[1], from[2]);
        BandColor(edgeRGBA);
        Win3DTexCoord2f(1.0f, 0.0f);
        Win3DVertex3f(band.near2[0], band.near2[1], from[2]);
        BandColor(centerRGBA);
        Win3DTexCoord2f(NAV_MAP_HALF, 1.0f);
        Win3DVertex3f(to[0], to[1], to[2]);
        Win3DTexCoord2f(NAV_MAP_HALF, 1.0f);
        Win3DVertex3f(to[0], to[1], to[2]);
        BandColor(edgeRGBA);
        Win3DTexCoord2f(1.0f, 1.0f);
        Win3DVertex3f(band.far2[0], band.far2[1], to[2]);
        Win3DTexCoord2f(1.0f, 0.0f);
        Win3DVertex3f(band.near2[0], band.near2[1], from[2]);
    }

    // The mesh draw every map piece goes through: IRenderer2 slot 7 (Camera, instance, 1.0f,
    // Flags, 0, 0) -- FUN_00421120's body, inlined at each retail site.
    void DrawHolder(CMeshHolder* holder, CSpaceCamera* camera, unsigned long flags)
    {
        holder->Render(camera, flags);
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
}

// ----------------------------------------------------------------------------------------
// Draw (slot 13)
// ----------------------------------------------------------------------------------------

void CNeuroNetNavMap::Draw()
{
    // LAB_004926d0. The frame's controls as two null-terminated lists on
    // the stack, taken at entry (the first ends at the zero stored at +0xbc).
    CWinControl* const panels[14] = {m_RightWindow,
                                    m_LeftWindow,
                                    m_InfoTitle,
                                    m_InfoText,
                                    m_ClearAllWaypointsButton,
                                    m_ClearAllWaypointsText,
                                    m_AbortMissionButton,
                                    m_AbortMissionText,
                                    m_AbortYesButton,
                                    m_AbortYesText,
                                    m_AbortNoButton,
                                    m_AbortNoText,
                                    m_ObjectiveScroll,
                                    nullptr};
    CWinControl* const tools[34] = {m_UniverseButton,   m_LabelButton,       m_ShipButton,
                                   m_CloseButton,      m_DebugText,         m_NoBestPathText,
                                   m_PhysicalFilter,   m_LegendFilter,      m_BaseListFilter,
                                   m_PoliticalFilter,  m_FactionLabels[0],  m_FactionLabels[1],
                                   m_FactionLabels[2], m_FactionLabels[3],  m_PatrolFilter,
                                   m_MissionFilter,    m_MineableFilter,    m_FilterTitle,
                                   m_AllFilter,        m_HostileFilter,     m_FriendlyFilter,
                                   m_InZoomButton,     m_OutZoomButton,     m_InfoButton,
                                   m_ClearWaypointButton, m_OptionBridge,   m_SetWaypointButton,
                                   m_BestPathButton,   m_JumpGateButton,    m_SelectObjectButton,
                                   m_InfoCard,
                                   m_CloseInfocardButton, m_CloseInfocardText, nullptr};

    // The side panels' controls first (slot 13 on the visible ones).
    for (int index = 0; panels[index] != nullptr; ++index)
    {
        if (panels[index]->HasFlag(WIN3D_VISIBLE))
            panels[index]->Draw();
    }

    // The briefing's three, untested.
    if (m_Briefing != 0)
    {
        m_MissionBriefingText->Draw();
        m_ContinueButton->Draw();
        m_ContinueText->Draw();
    }

    // The objective rows (the hovered one, m_HoveredObjective, last, over
    // the rest), then their wire joins (FUN_005a4b50).
    for (int index = 0; index < 3; ++index)
    {
        CWinControl* const objective = m_MissionObjective[index];
        if (objective != nullptr && objective->HasFlag(WIN3D_VISIBLE) && index != m_HoveredObjective)
            objective->Draw();
        CWinControl* const text = m_ObjectiveText[index];
        if (text != nullptr && text->HasFlag(WIN3D_VISIBLE))
            text->Draw();
    }
    for (int index = 0; index < 3; ++index)
    {
        CWinControl* const objective = m_MissionObjective[index];
        if (objective != nullptr && objective->HasFlag(WIN3D_VISIBLE) && index == m_HoveredObjective)
            objective->Draw();
    }
    WireControlsJoinColumn(m_MissionObjective, 3); // FUN_005a4b50

    // Flush the overlay batches while the panels slide, or while they
    // are shut with the clear-all button up.
    if (CButtonMover::IsActive() ||
        (m_SidePanelsOpen == 0 && m_ClearAllWaypointsButton->HasFlag(WIN3D_VISIBLE))) // FUN_0055e280
        Win3DFlushBeforeOverlayDraw(); // FUN_0045a9f0

    CWinControl::DrawStaticMesh(); // FUN_005a06a0

    // The viewport cut to the map frame (clipped to the surface), the
    // map camera in; the old viewport kept.
    int savedViewport[4];
    Win3DGetViewport(0xba2, savedViewport); // FUN_00422390
    int width = (int)m_ScreenRectSize.x;  // ftol
    int height = (int)m_ScreenRectSize.y;
    int top = (int)m_ScreenRectMin.y;
    int left = (int)m_ScreenRectMin.x;
    int const surfaceHeight = (int)g_RenderSurfaceHeight; // DAT_00610854
    if (top + height > surfaceHeight)
        height = surfaceHeight - top;
    if (left + width > (int)g_RenderSurfaceWidth) // DAT_00610850
        width = (int)g_RenderSurfaceWidth - left;
    if (top < 0)
        top = 0;
    if (left < 0)
        left = 0;
    Win3DSetViewportRect(left, surfaceHeight - top - height, width, height, g_NavMapCpp,
                         0x838);                  // FUN_00421620
    Win3DApplyCamera(AsCamera(&m_Camera));          // FUN_00422950

    int const filterMode = g_NavMapFilterMode; // DAT_006720a0
    if (filterMode != NAV_MAP_FILTER_INFO_CARD && filterMode != NAV_MAP_FILTER_BASE_LIST && filterMode != NAV_MAP_FILTER_LEGEND)
    {
        // The map meshes by view -- the flat one on the universe view,
        // the zoomed ones in a system (and while a transition heads for them).
        if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
            DrawHolder(&m_PrettyMapMesh, &m_Camera, 0x300);
        if (m_ViewMode == NAV_MAP_VIEW_SYSTEM || (m_TransitionView == NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_UNIVERSE))
            DrawHolder(&m_ZoomedMapMesh, &m_Camera, 0x300);
        if (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED || m_TransitionView == NAV_MAP_VIEW_SYSTEM_ZOOMED)
            DrawHolder(&m_ZoomedMapMesh2, &m_Camera, 0x300);

        // The lines under the markers.
        if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
        {
            DrawJumpLinks(); // FUN_00497360
        }
        else
        {
            DrawZoneShading();    // FUN_0049dcc0
            DrawTerrainPatches(); // FUN_0049c260
            DrawTradeLanes();     // FUN_004992b0
            DrawZoneOutlines();   // FUN_0049aa30
        }
        DrawRouteLines();       // FUN_0049fe70
        BestPathFirstWaypointNotKind3(); // FUN_004c5490 -- its answer is not used

        // The player ship's target (its id), unless docked.
        unsigned targetID = 0;
        if (!IsPlayerDockedRetail()) // FUN_004c4810
        {
            IObjRW* const player = GetPlayerObjRW(); // FUN_0054baf0
            if (player != nullptr)
            {
                // FUN_00543320's CShip is handed to get_target untested, as retail does.
                IObjRW* const target = HUDShipOfObjRw(player)->GetTarget();
                if (target != nullptr)
                    targetID = target->GetID(); // IObjInspect slot 8 (+0x20)
            }
        }

        // The markers, with the map-marker option (0x1b) on.
        if (GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0) // FUN_005792b0
        {
            IEngine* const engine = DALib::g_Engine;
            for (std::list<NavMapItem*>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
            {
                NavMapItem* const item = *it;
                if (item->shown == 0)
                    continue;

                // Out of a transition, the system view drops the small
                // ones and the zoomed view the ones away from the pan.
                if (m_Transition == 0)
                {
                    if (m_ViewMode == NAV_MAP_VIEW_SYSTEM)
                    {
                        // DAT_005d3e0c: skipped when less (unordered is drawn).
                        if ((double)item->size * (double)m_SystemScale <
                            (double)NAV_MAP_MIN_DRAW_SIZE)
                            continue;
                    }
                    else if (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
                    {
                        const float* const pos = (const float*)engine->GetInstancePosition(
                            item->mesh.m_EngineInstance); // IEngine slot 36
                        double const dx = (double)pos[0] -
                                          (double)m_PanOffset.x;
                        double const dy = (double)pos[1] -
                                          (double)m_PanOffset.y;
                        // DAT_005d3e08: skipped when greater.
                        if (dy * dy + dx * dx > (double)NAV_MAP_ZOOM_DRAW_DIST2)
                            continue;
                    }
                }

                // Once drawn, the blink hides the player marker
                // (Kind 2) and the targeted star (Kind 0 with the target's id).
                if (m_DrawnOnce != 0)
                {
                    if (item->kind == NAV_MAP_ITEM_PLAYER && m_Blink != 0)
                        continue;
                    if (item->kind == NAV_MAP_ITEM_SOLAR && m_Blink != 0 && item->id == targetID)
                        continue;
                }

                // The waypoint markers (Kind 3 / 4) are drawn with
                // their numbers once drawn; a best-path stop without a number (-1) not at all.
                int const number = item->variant;
                if (m_DrawnOnce != 0 && item->kind == NAV_MAP_ITEM_BEST_PATH && number == -1)
                    continue;
                if (m_DrawnOnce == 0 || (item->kind != NAV_MAP_ITEM_WAYPOINT && item->kind != NAV_MAP_ITEM_BEST_PATH))
                {
                    // The transform is read (unused), then the draw.
                    engine->GetInstanceTransform(item->mesh.m_EngineInstance); // IEngine slot 40
                    DrawHolder(&item->mesh, &m_Camera, 0x308);
                    continue;
                }

                if (number == 0)
                {
                    // No number -- drawn at 0.4 of its size, the
                    // transform put back after.
                    Transform saved;
                    saved = *engine->GetInstanceTransform(item->mesh.m_EngineInstance);
                    Transform scaled = saved;
                    NavMapMath()->Scale(scaled.rotation, scaled.rotation,
                                        NAV_MAP_PLAIN_MARKER_SCALE); // slot 4
                    engine->SetInstanceMatrix(item->mesh.m_EngineInstance, &scaled); // slot 39
                    engine->UpdateInstance(item->mesh.m_EngineInstance, 0, nullptr); // slot 27
                    DrawHolder(&item->mesh, &m_Camera, 0x308);
                    engine->SetInstanceMatrix(item->mesh.m_EngineInstance, &saved);
                    engine->UpdateInstance(item->mesh.m_EngineInstance, 0, nullptr);
                    continue;
                }

                // The marker, then its number from the digit meshes
                // at the marker's position -- one digit, or two either side.
                DrawHolder(&item->mesh, &m_Camera, 0x308);
                Vector pos;
                pos = *engine->GetInstancePosition(item->mesh.m_EngineInstance);
                if (number < 10)
                {
                    CClientMeshHolder* const digit = &m_DigitMeshes[number];
                    engine->SetInstancePosition(digit->m_EngineInstance, &pos);       // slot 35
                    engine->UpdateInstance(digit->m_EngineInstance, 0, nullptr);
                    DrawHolder(digit, &m_Camera, 0x308);
                    continue;
                }
                int const tens = number / 10; // IDIV 10
                int const ones = number % 10;
                Vector left3;
                left3.x = (float)((double)pos.x -
                                              (double)NAV_MAP_DIGIT_HALF_GAP);
                left3.y = pos.y;
                left3.z = pos.z;
                CClientMeshHolder* const tensDigit = &m_DigitMeshes[tens];
                engine->SetInstancePosition(tensDigit->m_EngineInstance, &left3);
                engine->UpdateInstance(tensDigit->m_EngineInstance, 0, nullptr);
                DrawHolder(tensDigit, &m_Camera, 0x308);
                Vector right3;
                right3.x = (float)((double)pos.x +
                                               (double)NAV_MAP_DIGIT_HALF_GAP);
                right3.y = pos.y;
                right3.z = pos.z;
                CClientMeshHolder* const onesDigit = &m_DigitMeshes[ones];
                engine->SetInstancePosition(onesDigit->m_EngineInstance, &right3);
                engine->UpdateInstance(onesDigit->m_EngineInstance, 0, nullptr);
                DrawHolder(onesDigit, &m_Camera, 0x308);
            }
        }
        DrawGroupMarkers(); // FUN_004a1ce0
    }
    else
    {
        // The info-card / legend / base-list modes -- the zoomed map
        // flat at depth -0.71 (identity rotation), its transform put back after.
        IEngine* const engine = DALib::g_Engine;
        Transform saved;
        saved = *engine->GetInstanceTransform(m_ZoomedMapMesh.m_EngineInstance);
        Transform flat;
        MatrixSetIdentity(flat.rotation);
        flat.translation = {0.0f, 0.0f, NAV_MAP_FLAT_DEPTH};
        engine->SetInstanceMatrix(m_ZoomedMapMesh.m_EngineInstance, &flat);
        engine->UpdateInstance(m_ZoomedMapMesh.m_EngineInstance, 0, nullptr);
        DrawHolder(&m_ZoomedMapMesh, &m_Camera, 0x300);
        engine->SetInstanceMatrix(m_ZoomedMapMesh.m_EngineInstance, &saved);
        engine->UpdateInstance(m_ZoomedMapMesh.m_EngineInstance, 0, nullptr);

        // The legend (mode 4), loaded on first use and stretched.
        if (g_NavMapFilterMode == NAV_MAP_FILTER_LEGEND)
        {
            if (m_LegendMesh.m_EngineInstance == INVALID_INSTANCE_INDEX)
            {
                m_LegendMesh.LoadFromPath(g_NavMapLegendMesh, 0, false); // FUN_0059ec80
                engine->SetInstancePosition(m_LegendMesh.m_EngineInstance, &m_MeshPosition);
                Transform legend;
                legend = *engine->GetInstanceTransform(m_LegendMesh.m_EngineInstance);
                legend.rotation.e[0][0] = (float)(
                    (double)legend.rotation.e[0][0] * NAV_MAP_LEGEND_SCALE_X);
                legend.rotation.e[1][1] = (float)(
                    (double)legend.rotation.e[1][1] * NAV_MAP_LEGEND_SCALE_Y);
                engine->SetInstanceMatrix(m_LegendMesh.m_EngineInstance, &legend);
                engine->UpdateInstance(m_LegendMesh.m_EngineInstance, 0, nullptr);
            }
            DrawHolder(&m_LegendMesh, &m_Camera, 0x300);
        }
    }

    // A view switch fades the zoomed map in (its alpha from the
    // transition's ease), the tint put back to white after.
    if (m_ViewSwitch != 0)
    {
        int const whole = (int)((double)m_TransitionEase *
                                           (double)NAV_MAP255); // ftol
        unsigned char const alpha = (unsigned char)whole;
        m_ZoomedMapMesh.m_UserFloats[0] = 1.0f;
        m_ZoomedMapMesh.m_UserFloats[1] = 1.0f;
        m_ZoomedMapMesh.m_UserFloats[2] = 1.0f;
        m_ZoomedMapMesh.m_UserFloats[4] = (float)((double)alpha *
                                                         (double)NAV_MAP_INV255);
        DrawHolder(&m_ZoomedMapMesh, &m_Camera, 0x300);
        m_ZoomedMapMesh.m_UserFloats[0] = 1.0f;
        m_ZoomedMapMesh.m_UserFloats[1] = 1.0f;
        m_ZoomedMapMesh.m_UserFloats[2] = 1.0f;
        m_ZoomedMapMesh.m_UserFloats[4] = 1.0f;
    }

    // The old viewport and the Win3D camera back.
    Win3DSetViewportRect(savedViewport[0], savedViewport[1], savedViewport[2], savedViewport[3],
                         g_NavMapCpp, 0x934);            // FUN_00421620
    Win3DApplyCamera(AsCamera(Win3DGetCamera()));      // FUN_00422950(&DAT_0067dbf8)

    // The labels (not on the universe view, with the label toggle on),
    // then a flush when the option bridge shows.
    if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE && g_NavMapShowLabels != 0) // DAT_00611c5c
        DrawLabels(); // FUN_004999d0
    if (m_OptionBridge->HasFlag(WIN3D_VISIBLE))
        Win3DFlushBeforeOverlayDraw(); // FUN_0045a9f0

    // The first drawn frame -- Update may now build the pending system view.
    m_DrawnOnce = 1;

    // The tool controls, then the grid letters and numbers.
    for (int index = 0; tools[index] != nullptr; ++index)
    {
        if (tools[index]->HasFlag(WIN3D_VISIBLE))
            tools[index]->Draw();
    }
    for (int index = 0; index < 8; ++index)
    {
        CWinControl* const letter = m_GridLetters[index];
        if (letter != nullptr && letter->HasFlag(WIN3D_VISIBLE))
            letter->Draw();
    }
    for (int index = 0; index < 8; ++index)
    {
        CWinControl* const number = m_GridNumbers[index];
        if (number != nullptr && number->HasFlag(WIN3D_VISIBLE))
            number->Draw();
    }

    // The base list (mode 7) -- each row lit by the cursor ray.
    if (g_NavMapFilterMode == NAV_MAP_FILTER_BASE_LIST)
    {
        // The cursor's ray through the Win3D camera: the screen point
        // to the near plane, rotated by the camera (CI3DMathEngine slot 11), normalised.
        CSpaceCamera* const winCamera = Win3DGetCamera(); // DAT_0067dbf8
        int cursorX = 0;
        int cursorY = 0;
        int cursorZ = 0;
        GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ); // DAT_00616840 / 44
        Vector nearObject;
        nearObject.x = (float)(((double)cursorX -
                                     (double)winCamera->m_ScreenCenterX) /
                                    (double)winCamera->m_XScale *
                                    (double)winCamera->m_ZNear);
        nearObject.y = (float)(((double)cursorY -
                                     (double)winCamera->m_ScreenCenterY) /
                                    (double)winCamera->m_YScale *
                                    (double)winCamera->m_ZNear);
        nearObject.z = -winCamera->m_ZNear;
        Matrix cameraRotation;
        cameraRotation = winCamera->m_World; // DAT_0067dbfc
        Vector rotated;
        NavMapMath()->TransformMatrix(rotated, cameraRotation, nearObject); // slot 11 (+0x2c)
        double const length = sqrt((double)rotated.x * (double)rotated.x +
                                   (double)rotated.y * (double)rotated.y +
                                   (double)rotated.z * (double)rotated.z);
        double const invLength = 1.0 / length; // FDIVR DAT_005c75dc
        Vector ray;
        ray.x = (float)((double)rotated.x * invLength);
        ray.y = (float)((double)rotated.y * invLength);
        ray.z = (float)((double)rotated.z * invLength);

        // The fifteen base rows -- both halves shown, pulsed when the
        // ray hits either (slot 4), coloured through SetProperty(0x33, &colour, 1), drawn.
        for (int index = 0; index < 15; ++index)
        {
            CWinControl* const baseText = m_BaseTexts[index];
            if (baseText == nullptr || !baseText->HasFlag(WIN3D_VISIBLE))
                continue;
            CWinControl* const systemText = m_BaseSystemTexts[index];
            if (systemText == nullptr || !systemText->HasFlag(WIN3D_VISIBLE))
                continue;
            unsigned long colour = g_NNPaletteCyan;
            if (baseText->HitTest(&ray) || systemText->HitTest(&ray))
            {
                unsigned long pulsed = 0;
                NNUIPulseBlendARGB(&pulsed); // FUN_00561da0
                colour = pulsed;
            }
            baseText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
            systemText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
            baseText->Draw();
            systemText->Draw();
        }

        // The list's scroll bar.
        CWinControl* const scroll = m_BaseListScroll;
        if (scroll != nullptr && scroll->HasFlag(WIN3D_VISIBLE))
            scroll->Draw();

        // The two column titles -- the sorted one amber (m_BaseListByBase
        // 1: bases), the other pulsed under the ray.
        if (m_BaseTitleText != nullptr && m_BaseTitleText->HasFlag(WIN3D_VISIBLE))
        {
            unsigned long colour = g_NNPaletteCyan;
            if (m_BaseListByBase != 0)
            {
                colour = g_NNPaletteAmber;
            }
            else if (m_BaseTitleText->HitTest(&ray))
            {
                unsigned long pulsed = 0;
                NNUIPulseBlendARGB(&pulsed);
                colour = pulsed;
            }
            m_BaseTitleText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
            m_BaseTitleText->Draw();
        }
        if (m_SystemTitleText != nullptr && m_SystemTitleText->HasFlag(WIN3D_VISIBLE))
        {
            unsigned long colour = g_NNPaletteCyan;
            if (m_BaseListByBase == 0)
            {
                colour = g_NNPaletteAmber;
            }
            else if (m_SystemTitleText->HitTest(&ray))
            {
                unsigned long pulsed = 0;
                NNUIPulseBlendARGB(&pulsed);
                colour = pulsed;
            }
            m_SystemTitleText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
            m_SystemTitleText->Draw();
        }
    }

    // The legend's five labels (mode 4, untested), else the system's
    // name outside the info-card / base-list modes.
    int const modeNow = g_NavMapFilterMode;
    if (modeNow == NAV_MAP_FILTER_LEGEND)
    {
        for (int index = 0; index < 5; ++index)
            m_LegendLabels[index]->Draw();
    }
    else if (modeNow != NAV_MAP_FILTER_INFO_CARD && modeNow != NAV_MAP_FILTER_BASE_LIST && m_SystemNameText != nullptr && m_SystemNameText->HasFlag(WIN3D_VISIBLE))
    {
        m_SystemNameText->Draw();
    }

    // Slot 39, WinControl's no-op tail.
    PostDraw();
}

// ----------------------------------------------------------------------------------------
// The lines: jump links, routes
// ----------------------------------------------------------------------------------------

void CNeuroNetNavMap::DrawJumpLinks()
{
    // FUN_00497360: the modelview at depth 0 and the line state, one triangle list.
    BeginMapLines(this, 0.0f);
    Win3DBegin(WIN3D_TRIANGLES); // FUN_00421670(4)

    for (std::list<NavMapJumpLink*>::iterator it = m_JumpLinks.begin(); it != m_JumpLinks.end(); ++it)
    {
        NavMapJumpLink* const link = *it;
        // Both ends' instance positions (FUN_00420fb0), From copied
        // before To is read.
        Vector from;
        from = *link->from->mesh.GetPosition();
        Vector to;
        to = *link->to->mesh.GetPosition();
        if (link->kind == NAV_MAP_LINK_PLAIN)
        {
            // A plain link, blue {00,40,80,ff} fading to {00,10,20,00}.
            unsigned char const center[4] = {0x00, 0x40, 0x80, 0xff};
            unsigned char const edge[4] = {0x00, 0x10, 0x20, 0x00};
            NavMapDrawBand(&from.x, &to.x, center, edge, NAV_MAP_LINK_WIDTH); // FUN_00498470
        }
        else if (link->kind == NAV_MAP_LINK_BEST_PATH || link->kind == NAV_MAP_LINK_WAYPOINT)
        {
            // A route link in the palette colour DAT_00679b80, its
            // alpha byte cleared for the edges.
            unsigned char edge[4];
            memcpy(edge, &g_NNPaletteViolet, sizeof(edge));
            edge[3] = 0;
            NavMapDrawBand(&from.x, &to.x, reinterpret_cast<unsigned char const*>(&g_NNPaletteViolet),
                           edge, NAV_MAP_LINK_WIDTH);
        }
    }

    Win3DEnd(); // FUN_00421690 (tail jump)
}

void CNeuroNetNavMap::DrawRouteLines()
{
    // FUN_0049fe70: only once Draw has run and not on the universe view.
    if (m_DrawnOnce == 0 || m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
        return;

    // The line state, the waypath texture bound, white, one list.
    BeginMapLines(this, 0.0f);
    Win3DBindTexture(m_WaypathShape->GetGPUHandle(0)); // FUN_004220a0(FUN_00425640)
    Win3DColor3Ub(0xff, 0xff, 0xff);                         // FUN_00421a70
    Win3DBegin(WIN3D_TRIANGLES);

    unsigned char edge[4];

    // The player's waypoints, from the player's marker to the first
    // (index -1, only when the first is shown and the map shows the player's system), then
    // between neighbours when both exist and are shown.
    int const waypointLast = GetPlayerWaypointCountRetail() - 1; // FUN_004c4690
    for (int index = -1; index < waypointLast; ++index)
    {
        NavMapItem* from = nullptr;
        NavMapItem* to = nullptr;
        if (index == -1 && m_WaypointItems[0] != nullptr)
        {
            if (m_WaypointItems[0]->shown == 0)
                continue;
            unsigned const systemID = m_CurrentSystem->GetID();
            if (GetPlayerStarSystemIDRetail() != systemID) // FUN_004c4830
                continue;
            from = m_PlayerItem;
            to = m_WaypointItems[0];
        }
        else
        {
            // [+0x4b8 + 4 * Index] -- for Index -1 (no first waypoint) that is
            // +0x4b4, the player's marker, and its partner m_WaypointItems[0] is null.
            from = (index == -1) ? m_PlayerItem : m_WaypointItems[index];
            if (from == nullptr)
                continue;
            to = m_WaypointItems[index + 1];
            if (to == nullptr || from->shown == 0 || to->shown == 0)
                continue;
        }
        Vector fromPos;
        fromPos = *from->mesh.GetPosition();
        Vector toPos;
        toPos = *to->mesh.GetPosition();
        memcpy(edge, &g_NNPaletteViolet, sizeof(edge));
        edge[3] = 0;
        NavMapDrawTexturedBand(&fromPos.x, &toPos.x,
                               reinterpret_cast<unsigned char const*>(&g_NNPaletteViolet),
                               edge, NAV_MAP_ROUTE_WIDTH); // FUN_00498730
    }

    // The best path the same way over m_BestPathItems, the first leg
    // from the player's marker without the system test, at the link width.
    int const bestPathLast = BestPathGetWaypointCount() - 1; // FUN_004c4fb0
    for (int index = -1; index < bestPathLast; ++index)
    {
        NavMapItem* from = nullptr;
        NavMapItem* to = nullptr;
        if (index == -1 && m_BestPathItems[0] != nullptr)
        {
            if (m_BestPathItems[0]->shown == 0)
                continue;
            from = m_PlayerItem;
            to = m_BestPathItems[0];
        }
        else
        {
            // For Index -1 the slot before m_BestPathItems[0] is m_WaypointItems[0x62],
            // and the partner m_BestPathItems[0] is null.
            from = (index == -1) ? m_WaypointItems[0x62] : m_BestPathItems[index];
            if (from == nullptr)
                continue;
            to = m_BestPathItems[index + 1];
            if (to == nullptr || from->shown == 0 || to->shown == 0)
                continue;
        }
        Vector fromPos;
        fromPos = *from->mesh.GetPosition();
        Vector toPos;
        toPos = *to->mesh.GetPosition();
        memcpy(edge, &g_NNPaletteViolet, sizeof(edge));
        edge[3] = 0;
        NavMapDrawTexturedBand(&fromPos.x, &toPos.x,
                               reinterpret_cast<unsigned char const*>(&g_NNPaletteViolet),
                               edge, NAV_MAP_LINK_WIDTH);
    }

    Win3DEnd(); // FUN_00421690 (tail jump)
}

// ----------------------------------------------------------------------------------------
// The labels
// ----------------------------------------------------------------------------------------

void CNeuroNetNavMap::DrawLabels()
{
    // FUN_004999d0: not in the info-card / legend / base-list modes.
    int const mode = g_NavMapFilterMode;
    if (mode == NAV_MAP_FILTER_LEGEND || mode == NAV_MAP_FILTER_INFO_CARD || mode == NAV_MAP_FILTER_BASE_LIST)
        return;

    // Last frame's rects dropped (FUN_004a3bf0 erase), lighting and
    // the depth test off.
    m_LabelRects.clear();
    Win3DDisable(WIN3D_LIGHTING_CAP);
    Win3DDisable(WIN3D_DEPTH_TEST);

    // The label font by the surface width (compared signed).
    // Port-only Hor+: retail knows only its five 4:3 widths. The map is interface, so the font
    // follows the width of a 4:3 surface of this height, by range rather than exact match.
    // Retail, on the surface width itself: >= 1600 "NavMap1600", == 1024 "NavMap1024",
    // == 1280 or 1152 "NavMap1280", otherwise "NavMap800".
    int const surfaceWidth = (int)(WidescreenEquivalentSurfaceWidth() + 0.5);
    char const* fontName = "NavMap800";
    if (surfaceWidth >= 1600)
        fontName = "NavMap1600";
    else if (surfaceWidth >= 1152)
        fontName = "NavMap1280";
    else if (surfaceWidth >= 1024)
        fontName = "NavMap1024";
    IFont* const font = FindMenuFontImp(fontName); // FUN_004177b0

    // The idle colour; while a transition runs into this view (or into
    // the universe view) its alpha byte fades out with the ease.
    unsigned char colour[4];
    memcpy(colour, &g_NNPaletteCyan, sizeof(colour));
    if (m_Transition != 0 && (m_TransitionView == NAV_MAP_VIEW_UNIVERSE || m_ViewMode == m_TransitionView))
    {
        double const fade = (NAV_MAP_ONE - (double)m_TransitionEase) * NAV_MAP_BYTE_MAX;
        colour[3] = (unsigned char)(int)fade; // ftol, low byte
    }
    unsigned packed = 0;
    memcpy(&packed, colour, sizeof(packed));
    FontAtlasSetDrawColor(packed); // FUN_00417780(&colour)

    // The zoomed view (or a transition into it) starts every label
    // uncrowded.
    if ((m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_UNIVERSE) || (m_Transition != 0 && m_TransitionView == NAV_MAP_VIEW_SYSTEM_ZOOMED))
    {
        for (std::list<NavMapItem*>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
            (*it)->labelCrowded = 0;
    }

    // Three passes over the named, shown objects (Kind 0) by type --
    // 2 first, then 0xc40, then 0x200101 -- so the earlier ones claim their spots first.
    unsigned const passMasks[3] = {2u, 0xc40u, 0x200101u};
    for (int pass = 0; pass < 3; ++pass)
    {
        for (std::list<NavMapItem*>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
        {
            NavMapItem* const item = *it;
            if (item->stridName == 0 || item->shown == 0 || item->kind != NAV_MAP_ITEM_SOLAR ||
                ((unsigned)item->type & passMasks[pass]) == 0)
                continue;
            EnsureItemLabel(font, item); // FUN_004997d0
            DrawItemLabel(font, item);   // FUN_00499c20
        }
    }
}

void CNeuroNetNavMap::EnsureItemLabel(IFont* font, NavMapItem* item)
{
    // FUN_004997d0.
    wchar_t name[0x80];
    if (item->label == nullptr)
    {
        // A new Font::String in Font, scaled (1, the label depth).
        FontString* const label = new FontString; // operator_new(0x34) + FUN_004144b0
        item->label = label;
        label->SetFont(font); // FUN_004ea670, inlined in retail
        label->SetScale(1.0f, m_MapLabelOrigin.z); // FUN_004145d0

        // The name (empty when the ids is missing), its width cached.
        if (GetIDsStringWWithRawFallback((unsigned)item->stridName, name, 0x80) == 0)
            name[0] = 0;
        label->SetText(name); // FUN_00415860
        int extent[2] = {0, 0};
        font->MeasureString(extent, name, -1); // IFont slot 8
        item->labelWidth = (float)(unsigned)extent[0]; // FILD qword
        return;
    }

    // The crowded flag changed -- the name again, with a "*" in front
    // while crowded (built in g_NNTextScratchB), and its width.
    if (item->labelCrowded == item->labelStarred)
        return;
    item->labelStarred = item->labelCrowded;
    if (GetIDsStringWWithRawFallback((unsigned)item->stridName, name, 0x80) == 0)
        name[0] = 0;
    if (item->labelStarred != 0)
    {
        wcscpy(g_NNTextScratchB, L"*"); // DAT_005d3e9c
        wcscat(g_NNTextScratchB, name);
    }
    else
    {
        wcscpy(g_NNTextScratchB, name);
    }
    item->label->SetText(g_NNTextScratchB);
    int extent[2] = {0, 0};
    font->MeasureString(extent, g_NNTextScratchB, -1);
    item->labelWidth = (float)(unsigned)extent[0];
}

void CNeuroNetNavMap::DrawItemLabel(IFont* font, NavMapItem* item)
{
    // FUN_00499c20: the label's height from the font's fixed height (IFont slot 2).
    float const height = static_cast<float>(static_cast<double>(font->GetFixedHeight()) *
                                            static_cast<double>(NAV_MAP_LABEL_HEIGHT_SCALE) *
                                            static_cast<double>(NAV_MAP_LABEL_HEIGHT_FACTOR));
    // Port-only Hor+: pixels to map units through the width of a 4:3 surface of this height
    // (retail: the surface width, DAT_00610850).
    double const widthExt =
        static_cast<double>(item->labelWidth) / WidescreenEquivalentSurfaceWidth();
    float const width = static_cast<float>(widthExt);
    float const depth = m_MapLabelOrigin.z;

    bool const zoomed = (m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_UNIVERSE) ||
                         (m_Transition != 0 && m_TransitionView == NAV_MAP_VIEW_SYSTEM_ZOOMED);
    float x = 0.0f;
    float y = 0.0f;
    if (zoomed)
    {
        // The map's origin at the current pan / zoom. Here the x term
        // multiplies the UNROUNDED Zoom - 1 (the y / z terms use it rounded), and the pan
        // products are rounded before they are added.
        double const zoom = static_cast<double>(m_ZoomScale);
        float const half0 = m_MapSize.x * 0.5f;
        float const half1 = m_MapSize.y * 0.5f;
        float const half2 = m_MapSize.z * 0.5f;
        double const zoomM1 = zoom - 1.0;
        float const zoomM1F = static_cast<float>(zoomM1);
        float const term0 = static_cast<float>(zoomM1 * static_cast<double>(half0));
        double const term1 = static_cast<double>(zoomM1F) * static_cast<double>(half1);
        double const term2 = static_cast<double>(half2) * static_cast<double>(zoomM1F);
        float const base0 = static_cast<float>(static_cast<double>(-half0) - static_cast<double>(term0));
        float const base1 = static_cast<float>(static_cast<double>(-half1) - term1);
        double const base2 = static_cast<double>(-half2) - term2;
        float const pan0 = static_cast<float>(static_cast<double>(m_PanOffset.x) * zoom);
        float const pan1 = static_cast<float>(static_cast<double>(m_PanOffset.y) * zoom);
        float const originX = static_cast<float>(static_cast<double>(pan0) + static_cast<double>(base0));
        float const originY = static_cast<float>(static_cast<double>(pan1) + static_cast<double>(base1));
        // OriginZ (Zoom * Pan.z + Base2) is built too and not read.
        static_cast<void>(base2);

        // The item's point in the frame (2EX / 2EZ unrounded here).
        float const sizeX = static_cast<float>(static_cast<double>(m_MapSize.x) * zoom);
        float const sizeY = static_cast<float>(static_cast<double>(m_MapSize.y) * zoom);
        double const extentX = static_cast<double>(m_MapExtentX);
        double const extentZ = static_cast<double>(m_MapExtentZ);
        double const frameX = (static_cast<double>(item->position.x) + extentX) / (extentX + extentX) *
                              static_cast<double>(sizeX);
        double const frameY =
            (NAV_MAP_ONE - (static_cast<double>(item->position.z) + extentZ) / (extentZ + extentZ)) *
            static_cast<double>(sizeY);
        float const pointX = static_cast<float>(static_cast<double>(originX) + frameX);
        double const pointY = static_cast<double>(originY) + frameY;

        // To the label frame (+-0.2 wide, +-0.18 high), centred.
        double const screenX =
            static_cast<double>(pointX) / static_cast<double>(m_MapSize.x * 0.5f);
        float const half1F = m_MapSize.y * 0.5f;
        float const frameYF = static_cast<float>(-(pointY / static_cast<double>(half1F)));
        x = static_cast<float>(screenX * static_cast<double>(NAV_MAP_LABEL_FRAME_X) - widthExt * 0.5);
        y = static_cast<float>(-(static_cast<double>(frameYF) * static_cast<double>(NAV_MAP_LABEL_FRAME_Y)));
    }
    else
    {
        // The system view -- straight from the extents.
        float const x0 = static_cast<float>(static_cast<double>(item->position.x) /
                                            static_cast<double>(m_MapExtentX) *
                                            static_cast<double>(NAV_MAP_LABEL_FRAME_X));
        double const y0 = static_cast<double>(item->position.z) / static_cast<double>(m_MapExtentZ) *
                          static_cast<double>(NAV_MAP_LABEL_FRAME_Y);
        x = static_cast<float>(static_cast<double>(x0) - widthExt * 0.5);
        y = static_cast<float>(-y0);
    }

    if (!PlaceLabel(&x, &y, width, height, item)) // FUN_0049a2f0
    {
        if (zoomed)
            return;
        // The system view marks every placed label this one would
        // have overlapped (X * 0.9, W * 1.2) as crowded.
        float const rectX = static_cast<float>(static_cast<double>(x) * NAV_MAP_LABEL_RECT_X);
        float const rectW = static_cast<float>(static_cast<double>(width) * NAV_MAP_LABEL_RECT_W);
        int const count = (int)m_LabelRects.size();
        for (int index = 0; index < count; ++index)
        {
            NavMapLabelRect const& rect = m_LabelRects[(size_t)index];
            if (static_cast<double>(rect.w) + static_cast<double>(rect.x) < static_cast<double>(rectX))
                continue;
            if (static_cast<double>(rectX) + static_cast<double>(rectW) < static_cast<double>(rect.x))
                continue;
            if (static_cast<double>(rect.h) + static_cast<double>(rect.y) < static_cast<double>(y))
                continue;
            if (static_cast<double>(y) + static_cast<double>(height) < static_cast<double>(rect.y))
                continue;
            if (rect.item != nullptr)
                rect.item->labelCrowded = 1;
        }
        return;
    }

    // The box (1 x 0.03 at the label depth)
    // and its corner projected through the Win3D camera; the zoomed view takes x from a point
    // just in front and y from one behind.
    FontStringDrawOrigin origin;
    origin.m_HAlign = 0;
    origin.m_VAlign = 0;
    TextWinProjectExtent(1.0f, NAV_MAP_LABEL_BOX_H, depth, &origin.m_Scale, &origin.m_Height); // FUN_004176c0
    float const liftedY = static_cast<float>(static_cast<double>(y) + static_cast<double>(NAV_MAP_LABEL_LIFT));
    if (zoomed)
    {
        Vector front;
        front.x = x;
        front.y = liftedY;
        front.z = static_cast<float>(static_cast<double>(depth) - static_cast<double>(NAV_MAP_LABEL_LIFT));
        float frontX = 0.0f;
        float frontY = 0.0f;
        TextWinProjectPoint(&front, &frontX, &frontY); // FUN_00417730
        Vector back;
        back.x = x;
        back.y = liftedY;
        back.z = static_cast<float>(static_cast<double>(depth) + static_cast<double>(NAV_MAP_LABEL_BACK));
        float backX = 0.0f;
        float backY = 0.0f;
        TextWinProjectPoint(&back, &backX, &backY);
        origin.m_X = frontX;
        origin.m_Y = backY;
    }
    else
    {
        Vector point;
        point = {x, liftedY, depth};
        float pointX = 0.0f;
        float pointY = 0.0f;
        TextWinProjectPoint(&point, &pointX, &pointY);
        origin.m_X = pointX;
        origin.m_Y = pointY;
    }
    origin.DrawChildren(item->label, 0.0f, 0.0f); // FUN_004143c0
}

bool CNeuroNetNavMap::PlaceLabel(float* x, float* y, float w, float h, NavMapItem* item)
{
    // FUN_0049a2f0: where it is, or nudged by Step pixels (Step 0..14) up, down, right, left
    // and along the four diagonals, the first spot LabelRectFits takes.
    bool placed = LabelRectFits(*x, *y, w, h);
    if (!placed)
    {
        // Port-only Hor+: as the label width above (retail: 1 / the surface width).
        float const invWidth = static_cast<float>(NAV_MAP_ONE / WidescreenEquivalentSurfaceWidth());
        float const invHeight = static_cast<float>(
            NAV_MAP_ONE / static_cast<double>((int)g_RenderSurfaceHeight));
        for (int step = 0; step < 15 && !placed; ++step)
        {
            float const dy = static_cast<float>(static_cast<double>(invHeight) * static_cast<double>(step));
            float const dx = static_cast<float>(static_cast<double>(step) * static_cast<double>(invWidth));
            float const up = static_cast<float>(static_cast<double>(dy) + static_cast<double>(*y));
            float const down = static_cast<float>(static_cast<double>(*y) - static_cast<double>(dy));
            float const right = static_cast<float>(static_cast<double>(dx) + static_cast<double>(*x));
            float const leftX = static_cast<float>(static_cast<double>(*x) - static_cast<double>(dx));
            if (LabelRectFits(*x, up, w, h))
            {
                *y = up;
                placed = true;
            }
            else if (LabelRectFits(*x, down, w, h))
            {
                *y = down;
                placed = true;
            }
            else if (LabelRectFits(right, *y, w, h))
            {
                *x = right;
                placed = true;
            }
            else if (LabelRectFits(leftX, *y, w, h))
            {
                *x = leftX;
                placed = true;
            }
            else if (LabelRectFits(right, up, w, h))
            {
                *x = right;
                *y = up;
                placed = true;
            }
            else if (LabelRectFits(leftX, down, w, h))
            {
                *x = leftX;
                *y = down;
                placed = true;
            }
            else if (LabelRectFits(right, down, w, h))
            {
                *x = right;
                *y = down;
                placed = true;
            }
            else if (LabelRectFits(leftX, up, w, h))
            {
                *x = leftX;
                *y = up;
                placed = true;
            }
        }
        if (!placed)
            return false;
    }

    // The spot reserved at 1.4 times the size (FUN_00477510 insert at
    // the end).
    NavMapLabelRect rect;
    rect.x = *x;
    rect.y = *y;
    rect.w = static_cast<float>(static_cast<double>(w) * static_cast<double>(NAV_MAP_LABEL_RESERVE));
    rect.h = static_cast<float>(static_cast<double>(h) * static_cast<double>(NAV_MAP_LABEL_RESERVE));
    rect.item = item;
    m_LabelRects.push_back(rect);
    return true;
}

bool CNeuroNetNavMap::LabelRectFits(float x, float y, float w, float h)
{
    // FUN_0049a1e0: the rect (X * 0.9 .. + W * 1.2, Y, H) inside the frame...
    float const left = (float)((double)x * NAV_MAP_LABEL_RECT_X);
    float const right = (float)((double)left +
                                           (double)w * NAV_MAP_LABEL_RECT_W);
    if (right > NAV_MAP_LABEL_MAX_RIGHT)                                            // JZ: greater
        return false;
    if (left < NAV_MAP_LABEL_MIN_LEFT)                                              // JNP: less
        return false;
    if ((double)h - (double)y > (double)NAV_MAP_LABEL_MAX_DROP)
        return false;
    if (-(double)y < (double)NAV_MAP_LABEL_MIN_TOP)
        return false;

    // ...and clear of every recorded one. A rect left of it, right of
    // it or above it is skipped; one it does not end above (Y + H not less than its Y) fails.
    int const count = (int)m_LabelRects.size();
    for (int index = 0; index < count; ++index)
    {
        NavMapLabelRect const& rect = m_LabelRects[(size_t)index];
        if ((double)rect.w + (double)rect.x < (double)left)
            continue;
        if (rect.x > right)
            continue;
        if ((double)rect.y + (double)rect.h < (double)y)
            continue;
        // x87: fails unless Y + H is less than the rect's Y (unordered fails too).
        if (!((double)y + (double)h < (double)rect.y))
            return false;
    }
    return true;
}

// ----------------------------------------------------------------------------------------
// The group markers
// ----------------------------------------------------------------------------------------

void CNeuroNetNavMap::DrawGroupMarkers()
{
    // FUN_004a1ce0: not on the universe view, not in single player, not without members.
    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE || SinglePlayer() || g_NavMapGroupPositions.empty())
        return;

    // The marker mesh on first use, tinted with the palette's
    // DAT_00679bac bytes / 255.
    if (m_GroupMarkerMesh.m_EngineInstance == INVALID_INSTANCE_INDEX)
    {
        m_GroupMarkerMesh.LoadFromPath(g_NavMapGroupMarkerMesh, 0, false); // FUN_0059ec80
        unsigned char const* const tint = reinterpret_cast<unsigned char const*>(&g_NNPaletteGreen);
        m_GroupMarkerMesh.m_UserFloats[0] = (float)((double)tint[0] * (double)NAV_MAP_INV255);
        m_GroupMarkerMesh.m_UserFloats[1] = (float)((double)tint[1] * (double)NAV_MAP_INV255);
        m_GroupMarkerMesh.m_UserFloats[2] = (float)((double)tint[2] * (double)NAV_MAP_INV255);
        m_GroupMarkerMesh.m_UserFloats[4] = (float)((double)tint[3] * (double)NAV_MAP_INV255);
    }

    // The map's origin -- every Zoom - 1 term with the rounded value,
    // the x / y pan products rounded before they are added, the z one not.
    double const zoom = (double)m_ZoomScale;
    float const half0 = m_MapSize.x * 0.5f;
    float const half1 = m_MapSize.y * 0.5f;
    float const half2 = m_MapSize.z * 0.5f;
    float const zoomM1 = (float)(zoom - 1.0);
    float const term0 = (float)((double)half0 * (double)zoomM1);
    double const term1 = (double)half1 * (double)zoomM1;
    double const term2 = (double)half2 * (double)zoomM1;
    float const base0 = (float)((double)(-half0) - (double)term0);
    float const base1 = (float)((double)(-half1) - term1);
    double const base2 = (double)(-half2) - term2;
    float const pan0 = (float)((double)m_PanOffset.x * zoom);
    float const pan1 = (float)((double)m_PanOffset.y * zoom);
    float const originX = (float)((double)pan0 + (double)base0);
    float const originY = (float)((double)pan1 + (double)base1);
    // OriginZ is built and only feeds the z the loop overwrites.
    float const originZ = (float)(zoom * (double)m_PanOffset.z + base2);
    float const sizeX = (float)((double)m_MapSize.x * zoom);
    float const sizeY = (float)((double)m_MapSize.y * zoom);
    float const sizeZ = (float)((double)m_MapSize.z * zoom);

    // The marker size -- m_ShipMarkerSize over max(zoom / 2, 1), or during
    // a transition the ease between the start and end distances' values.
    double const ship = (double)m_ShipMarkerSize;
    double size = 0.0;
    if (m_Transition != 0)
    {
        double startDiv = (double)m_MapExtentX / (double)m_ZoomDistance * 0.5;
        if (startDiv < 1.0)
            startDiv = 1.0;
        double const startSize = ship / startDiv;
        double endDiv = (double)m_MapExtentX /
                        ((double)m_TransitionDelta.z + (double)m_ZoomDistance) * 0.5;
        if (endDiv < 1.0)
            endDiv = 1.0;
        size = (ship / endDiv - startSize) * (double)m_TransitionEase + startSize;
    }
    else
    {
        double div = zoom * 0.5;
        if (div < 1.0)
            div = 1.0;
        size = ship / div;
    }
    // To the frame (2EZ unrounded), times 60.
    double const extentX = (double)m_MapExtentX;
    double const extentZ = (double)m_MapExtentZ;
    float const markerScale = (float)(size / (extentZ + extentZ) *
                                                 (double)sizeX *
                                                 (double)NAV_MAP_GROUP_MARKER_FACTOR);

    // Each member in the current system -- the marker at its point,
    // unrotated (cos / sin of 0), scaled, at the zone depth.
    IEngine* const engine = DALib::g_Engine;
    for (size_t index = 0; index < g_NavMapGroupPositions.size(); ++index)
    {
        NavMapGroupMember const& member = g_NavMapGroupPositions[index];
        if (member.systemID != m_CurrentSystem->GetID())
            continue;
        double const scale = (double)m_SystemScale;
        double const memberX = scale * (double)member.pos.x;
        float const memberZ = (float)(scale * (double)member.pos.z);
        double const frameX = (memberX + extentX) / (extentX + extentX) * (double)sizeX;
        double const frameY = (NAV_MAP_ONE - ((double)memberZ + extentZ) / (extentZ + extentZ)) *
                              (double)sizeY;
        float const pointX = (float)((double)originX + frameX);
        float const pointY = (float)((double)originY + frameY);
        // Pz = OriginZ + SizeZ is computed and replaced by the depth.
        (void)(float)((double)originZ + (double)sizeZ);

        double const angle = 0.0; // DAT_005c8ba8
        float const cosValue = (float)cos(angle);
        float const sinValue = (float)sin(angle);
        Transform marker;
        marker.rotation.e[0][0] = cosValue;
        marker.rotation.e[0][1] = -sinValue;
        marker.rotation.e[0][2] = 0.0f;
        marker.rotation.e[1][0] = sinValue;
        marker.rotation.e[1][1] = cosValue;
        marker.rotation.e[1][2] = 0.0f;
        marker.rotation.e[2][0] = 0.0f;
        marker.rotation.e[2][1] = 0.0f;
        marker.rotation.e[2][2] = 1.0f;
        NavMapMath()->Scale(marker.rotation, marker.rotation, markerScale); // slot 4 (+0x10)
        marker.translation = {pointX, pointY, NAV_MAP_ZONE_DEPTH};
        engine->SetInstanceMatrix(m_GroupMarkerMesh.m_EngineInstance, &marker); // +0x9c
        engine->UpdateInstance(m_GroupMarkerMesh.m_EngineInstance, 0, nullptr); // +0x6c
        DrawHolder(&m_GroupMarkerMesh, &m_Camera, 0x308);
    }
}

// ----------------------------------------------------------------------------------------
// The zone shading
// ----------------------------------------------------------------------------------------

void CNeuroNetNavMap::DrawZoneShading()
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

bool CNeuroNetNavMap::BuildZoneShading()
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
            Universe::IZone const* const zone = it->zone;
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
        Universe::IZone const* const zone = it->zone;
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
        if (shape == 1)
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
        else if (shape == 2)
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
        else if (shape == 3)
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
        else if (shape == 4)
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
            vertex->diffuse = argb;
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
        else if (shape == 4)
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

void CNeuroNetNavMap::DrawTerrainPatches()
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

bool CNeuroNetNavMap::BuildTerrainPatches()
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
            vertex->diffuse = argb;
            vertex->u = static_cast<float>((static_cast<double>(points[index].x) -
                                            static_cast<double>(points[32].x)) * uvScale + NAV_MAP_HALF_D);
            vertex->v = static_cast<float>((static_cast<double>(points[index].y) -
                                            static_cast<double>(points[32].y)) * uvScale + NAV_MAP_HALF_D);
            ++vertex;
        }
        vertex->x = points[32].x;
        vertex->y = points[32].y;
        vertex->z = points[32].z;
        vertex->diffuse = argb;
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

void CNeuroNetNavMap::DrawTradeLanes()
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

bool CNeuroNetNavMap::BuildTradeLanes()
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
        from = lane.start;
        to = lane.end;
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

void CNeuroNetNavMap::DrawZoneOutlines()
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
    frame.origin = origin;
    frame.size[0] = static_cast<float>(static_cast<double>(m_MapSize.x) * static_cast<double>(m_ZoomScale));
    frame.size[1] = static_cast<float>(static_cast<double>(m_MapSize.y) * static_cast<double>(m_ZoomScale));
    frame.size[2] = static_cast<float>(static_cast<double>(m_MapSize.z) * static_cast<double>(m_ZoomScale));

    std::list<Universe::SystemZone> const* const zones = m_CurrentSystem->GetZones(); // ISystem +0x18
    int batchPoints = 0;
    for (std::list<Universe::SystemZone>::const_iterator it = zones->begin(); it != zones->end(); ++it)
    {
        // Retail copies the whole 0xc0c-byte entry to the stack (0049ad5b) and reads only its
        // zone pointer.
        Universe::IZone const* const zone = it->zone;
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
