// The nav map's drawing: slot 13 Draw and the helpers only it reaches (the map meshes, the jump
// links and routes, the labels and the group markers). The zone shading, the terrain
// patches, the trade lanes and the zone outlines are in NNNavMapZones.cpp. See NNNavMap.h.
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

// Types and helpers local to this file.
namespace
{
    // s_E:\FL\Scratch\Source\Client\nn\NN_NavMap.cpp -- the source file retail's viewport calls
    // name.
    char const g_NavMapCpp[] = "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_NavMap.cpp";
    char const g_NavMapLegendMesh[] = "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_legend.3db";
    char const g_NavMapGroupMarkerMesh[] =
        "Interface\\NeuroNet\\NavMap\\NewNavMap\\SpaceObjects\\NAV_playership.3db";

    // DAT_005c7f68 -- 1/255 as the float 0x3b808081.
    float const NAV_MAP_INV255 = 0.003921568859368563f;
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
    // DAT_005d3c50 / DAT_005d3c48 (doubles) -- the legend mesh's stretch.
    double const NAV_MAP_LEGEND_SCALE_X = 1.175;
    double const NAV_MAP_LEGEND_SCALE_Y = 1.5;
    // 0x3ba3d70a / 0x3b656042 -- the band half-widths.
    float const NAV_MAP_LINK_WIDTH = 0.004999999888241291f;
    float const NAV_MAP_ROUTE_WIDTH = 0.003500000108033419f;
    // DAT_005c89c0 (double).
    double const NAV_MAP_BYTE_MAX = 255.0;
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
} // namespace

CI3DMathEngine* NavMapMath()
{
    if (g_NavMapMath == nullptr)
        g_NavMapMath = Acquire3DMathEngine(); // FUN_005b73e0
    return g_NavMapMath;
}

void BindMapModelview(CNNNavMap const* map, float depth)
{
    Transform offset;
    offset.rotation = map->GetMapRotation();
    offset.translation = {0.0f, 0.0f, depth};
    Transform model;
    model.rotation = map->GetMapRotation();
    Vector zero;
    zero = {0.0f, 0.0f, 0.0f};
    CI3DMathEngine* const math = NavMapMath();
    math->TransformXform(model.translation, offset, zero);
    Win3DBindModelview(nullptr, &model); // FUN_00422690
}

void BeginMapLines(CNNNavMap const* map, float depth)
{
    BindMapModelview(map, depth);
    Win3DDisable(WIN3D_LIGHTING_CAP); // FUN_00421ed0
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DEnable(WIN3D_BLEND);        // FUN_00421dd0
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA); // FUN_004220c0
}

// FUN_00498470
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

// ----------------------------------------------------------------------------------------
// Draw (slot 13)
// ----------------------------------------------------------------------------------------

void CNNNavMap::Draw()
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
    CWireStaticControl::JoinColumn(m_MissionObjective, 3); // FUN_005a4b50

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
                            item->mesh.GetEngineInstance()); // IEngine slot 36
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
                    engine->GetInstanceTransform(item->mesh.GetEngineInstance()); // IEngine slot 40
                    DrawHolder(&item->mesh, &m_Camera, 0x308);
                    continue;
                }

                if (number == 0)
                {
                    // No number -- drawn at 0.4 of its size, the
                    // transform put back after.
                    Transform saved;
                    saved = *engine->GetInstanceTransform(item->mesh.GetEngineInstance());
                    Transform scaled = saved;
                    NavMapMath()->Scale(scaled.rotation, scaled.rotation,
                                        NAV_MAP_PLAIN_MARKER_SCALE); // slot 4
                    engine->SetInstanceMatrix(item->mesh.GetEngineInstance(), &scaled); // slot 39
                    engine->UpdateInstance(item->mesh.GetEngineInstance(), 0, nullptr); // slot 27
                    DrawHolder(&item->mesh, &m_Camera, 0x308);
                    engine->SetInstanceMatrix(item->mesh.GetEngineInstance(), &saved);
                    engine->UpdateInstance(item->mesh.GetEngineInstance(), 0, nullptr);
                    continue;
                }

                // The marker, then its number from the digit meshes
                // at the marker's position -- one digit, or two either side.
                DrawHolder(&item->mesh, &m_Camera, 0x308);
                Vector pos;
                pos = *engine->GetInstancePosition(item->mesh.GetEngineInstance());
                if (number < 10)
                {
                    CClientMeshHolder* const digit = &m_DigitMeshes[number];
                    engine->SetInstancePosition(digit->GetEngineInstance(), &pos);       // slot 35
                    engine->UpdateInstance(digit->GetEngineInstance(), 0, nullptr);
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
                engine->SetInstancePosition(tensDigit->GetEngineInstance(), &left3);
                engine->UpdateInstance(tensDigit->GetEngineInstance(), 0, nullptr);
                DrawHolder(tensDigit, &m_Camera, 0x308);
                Vector right3;
                right3.x = (float)((double)pos.x +
                                               (double)NAV_MAP_DIGIT_HALF_GAP);
                right3.y = pos.y;
                right3.z = pos.z;
                CClientMeshHolder* const onesDigit = &m_DigitMeshes[ones];
                engine->SetInstancePosition(onesDigit->GetEngineInstance(), &right3);
                engine->UpdateInstance(onesDigit->GetEngineInstance(), 0, nullptr);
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
        saved = *engine->GetInstanceTransform(m_ZoomedMapMesh.GetEngineInstance());
        Transform flat;
        MatrixSetIdentity(flat.rotation);
        flat.translation = {0.0f, 0.0f, NAV_MAP_FLAT_DEPTH};
        engine->SetInstanceMatrix(m_ZoomedMapMesh.GetEngineInstance(), &flat);
        engine->UpdateInstance(m_ZoomedMapMesh.GetEngineInstance(), 0, nullptr);
        DrawHolder(&m_ZoomedMapMesh, &m_Camera, 0x300);
        engine->SetInstanceMatrix(m_ZoomedMapMesh.GetEngineInstance(), &saved);
        engine->UpdateInstance(m_ZoomedMapMesh.GetEngineInstance(), 0, nullptr);

        // The legend (mode 4), loaded on first use and stretched.
        if (g_NavMapFilterMode == NAV_MAP_FILTER_LEGEND)
        {
            if (m_LegendMesh.GetEngineInstance() == INVALID_INSTANCE_INDEX)
            {
                m_LegendMesh.LoadFromPath(g_NavMapLegendMesh, 0, false); // FUN_0059ec80
                engine->SetInstancePosition(m_LegendMesh.GetEngineInstance(), &m_MeshPosition);
                Transform legend;
                legend = *engine->GetInstanceTransform(m_LegendMesh.GetEngineInstance());
                legend.rotation.e[0][0] = (float)(
                    (double)legend.rotation.e[0][0] * NAV_MAP_LEGEND_SCALE_X);
                legend.rotation.e[1][1] = (float)(
                    (double)legend.rotation.e[1][1] * NAV_MAP_LEGEND_SCALE_Y);
                engine->SetInstanceMatrix(m_LegendMesh.GetEngineInstance(), &legend);
                engine->UpdateInstance(m_LegendMesh.GetEngineInstance(), 0, nullptr);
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
        m_ZoomedMapMesh.SetUserFloat(0, 1.0f);
        m_ZoomedMapMesh.SetUserFloat(1, 1.0f);
        m_ZoomedMapMesh.SetUserFloat(2, 1.0f);
        m_ZoomedMapMesh.SetUserFloat(4, (float)((double)alpha *
                                                         (double)NAV_MAP_INV255));
        DrawHolder(&m_ZoomedMapMesh, &m_Camera, 0x300);
        m_ZoomedMapMesh.SetUserFloat(0, 1.0f);
        m_ZoomedMapMesh.SetUserFloat(1, 1.0f);
        m_ZoomedMapMesh.SetUserFloat(2, 1.0f);
        m_ZoomedMapMesh.SetUserFloat(4, 1.0f);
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
                                     (double)winCamera->GetScreenCenterX()) /
                                    (double)winCamera->GetXScale() *
                                    (double)winCamera->GetStoredZNear());
        nearObject.y = (float)(((double)cursorY -
                                     (double)winCamera->GetScreenCenterY()) /
                                    (double)winCamera->GetYScale() *
                                    (double)winCamera->GetStoredZNear());
        nearObject.z = -winCamera->GetStoredZNear();
        Matrix cameraRotation;
        cameraRotation = winCamera->GetWorld(); // DAT_0067dbfc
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

void CNNNavMap::DrawJumpLinks()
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

void CNNNavMap::DrawRouteLines()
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

void CNNNavMap::DrawLabels()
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

void CNNNavMap::EnsureItemLabel(IFont* font, NavMapItem* item)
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

void CNNNavMap::DrawItemLabel(IFont* font, NavMapItem* item)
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
    origin.m_HAlign = FONT_ALIGN_START;
    origin.m_VAlign = FONT_ALIGN_START;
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

bool CNNNavMap::PlaceLabel(float* x, float* y, float w, float h, NavMapItem* item)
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

bool CNNNavMap::LabelRectFits(float x, float y, float w, float h)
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

void CNNNavMap::DrawGroupMarkers()
{
    // FUN_004a1ce0: not on the universe view, not in single player, not without members.
    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE || SinglePlayer() || g_NavMapGroupPositions.empty())
        return;

    // The marker mesh on first use, tinted with the palette's
    // DAT_00679bac bytes / 255.
    if (m_GroupMarkerMesh.GetEngineInstance() == INVALID_INSTANCE_INDEX)
    {
        m_GroupMarkerMesh.LoadFromPath(g_NavMapGroupMarkerMesh, 0, false); // FUN_0059ec80
        unsigned char const* const tint = reinterpret_cast<unsigned char const*>(&g_NNPaletteGreen);
        m_GroupMarkerMesh.SetUserFloat(0, (float)((double)tint[0] * (double)NAV_MAP_INV255));
        m_GroupMarkerMesh.SetUserFloat(1, (float)((double)tint[1] * (double)NAV_MAP_INV255));
        m_GroupMarkerMesh.SetUserFloat(2, (float)((double)tint[2] * (double)NAV_MAP_INV255));
        m_GroupMarkerMesh.SetUserFloat(4, (float)((double)tint[3] * (double)NAV_MAP_INV255));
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
        engine->SetInstanceMatrix(m_GroupMarkerMesh.GetEngineInstance(), &marker); // +0x9c
        engine->UpdateInstance(m_GroupMarkerMesh.GetEngineInstance(), 0, nullptr); // +0x6c
        DrawHolder(&m_GroupMarkerMesh, &m_Camera, 0x308);
    }
}
