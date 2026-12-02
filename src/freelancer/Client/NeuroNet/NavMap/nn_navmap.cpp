// The nav map's lifecycle: construction, Create, destruction and the WinControl overrides that
// are not input, update or draw. See nn_navmap.h.
//
// Retail: freelancer.exe, Client\Interface\NeuroNet\NavMap.cpp, class NeuroNetNavMap.

#include "NeuroNet/NavMap/nn_navmap.h"
#include "NeuroNet/Missions/best_path.h"               // BestPathGetWaypointCount (FUN_004c4fb0)
#include "NeuroNet/Controls/nn_button_control.h"
#include "Core/player_state.h"  // GetPlayerStarSystemIDRetail, GetPlayerVisitFlagsRetail
#include "Common/Fonts/font_string.h"             // FontString (the item label's dtor)
#include "GameFlow/gameflow.h"                // IsMissionBriefingNavMapUp / RequestMissionBriefingContinue
#include "Interface/event_handler.h"    // HUDPostCommand (FUN_005763b0)
#include "Common/Fonts/ids_strings.h"             // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Network/login_mgr.h"               // g_Server (DAT_0067ecd0)
#include "NeuroNet/nn_modal.h"                // NNFloatBits
#include "NeuroNet/Controls/nn_static_control.h"
#include "NeuroNet/Controls/nn_text_control.h"         // CNNTextControl (+0x334 Font::String)
#include "NeuroNet/Controls/nn_text_scratch.h"         // DAT_0066dc60 / DAT_0066fc60 / DAT_006119f8
#include "NeuroNet/Controls/nn_ui_pulse.h"             // palette colours DAT_00679ba4 / DAT_00679bb0
#include "Space/player_spawn.h"            // GetPlayerConnectionID, GetPlayerWaypointCountRetail
#include "Interface/rich_text_win.h"
#include "Interface/UIPage/ui_scroll.h"
#include "Interface/win3d.h"                   // Win3DReparent, Win3DDeleteTree
#include "Interface/win3d_engine_submit.h"     // Win3DRayHitsAABBHalfExtents (FUN_005a1130)
#include "Interface/win_factory.h"
#include "Interface/wire_controls.h"
#include "x86math.h"                 // Transform, CI3DMathEngine
#include "common_csys.h"             // Acquire3DMathEngine (FUN_005b73e0)
#include "common_id.h"               // CreateID
#include "server_pub.h"           // IServer
#include "common_misc.h"             // SinglePlayer, GetFileSysPath
#include "common_universe.h"
#include "dacom.h"
#include "DALib.h"                   // DALib::g_Engine / g_Pipeline / g_Data
#include "engine/engbase.h"          // IEngine
#include "render/IRenderPipeline.h" // IRPVertexBuffer / IRPIndexBuffer / IRPDraw
#include "string_ids.h"

#include <io.h>                      // _access
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>                 // CharUpperW (FUN_005b74d9)

#include "Core/developer_switches.h" // g_DevNavMapTeleport, g_DevNavMapZoneOutlines (port-only)

// --- Globals (retail NavMap.cpp .bss / .data) ---
int g_NavMapFilterMode = NAV_MAP_FILTER_PHYSICAL;               // DAT_006720a0
int g_NavMapZoneFilter = NAV_MAP_ZONE_FILTER_ALL;               // DAT_006720a4
unsigned char g_NavMapNoBestPath = 0;    // DAT_006720a8
// DAT_00672048 -- LAB_0048d730 constructs it empty and registers LAB_0048d760 (free) with atexit.
std::vector<NavMapGroupMember> g_NavMapGroupPositions;
unsigned g_NavMapRequestedSystem = 0;     // DAT_006720c4
Vector g_NavMapRequestedPos = {0.0f, 0.0f, 0.0f}; // DAT_00672084..8c
unsigned char g_NavMapRequestedPosFlag = 0;  // DAT_006720c8
// DAT_0067203c..44 -- the XC-table initializer LAB_00494900 stores 0.005f / 0.048f / 0.
float g_NavMapScreenRectOffset[3] = {0.005f, 0.048f, 0.0f};
unsigned char g_NavMapRouteChanged = 0;  // DAT_006720c9
unsigned char g_NavMapShowLabels = 1;    // DAT_00611c5c

// DAT_0067209c -- the lazily acquired CI3DMathEngine (FUN_005b73e0), shared by every function
// of the file.
CI3DMathEngine* g_NavMapMath = nullptr;
// DAT_006720ac / DAT_006720b0 / DAT_006720b4 -- the pipeline interfaces the ctor queries once.
IRPVertexBuffer* g_NavMapVertexBuffer = nullptr;
IRPIndexBuffer* g_NavMapIndexBuffer = nullptr;
IRPDraw* g_NavMapDraw = nullptr;
// DAT_006720b8 / DAT_006720bc / DAT_006720c0 -- the vertex buffers of the terrain patches
// (FUN_0049c260), the zone shading (FUN_0049dcc0) and the trade lanes (FUN_004992b0); the dtor
// destroys all three through g_NavMapVertexBuffer's DestroyVB. The index data goes through the
// index buffer's shared scratch (handle -1), which owns no handle here.
void* g_NavMapBufferHandles[3] = {nullptr, nullptr, nullptr};

void NavMapScaleMeshRotation(CMeshHolder* holder, float factor)
{
    // Inlined in retail. No test of the instance handle.
    IEngine* const engine = DALib::g_Engine;
    Transform xform;
    xform = *engine->GetInstanceTransform(holder->m_EngineInstance);
    if (g_NavMapMath == nullptr)
        g_NavMapMath = Acquire3DMathEngine();
    g_NavMapMath->Scale(xform.rotation, xform.rotation, factor);
    engine->SetInstanceMatrix(holder->m_EngineInstance, &xform);
}

namespace
{
    // WINFACTORY<NeuroNetNavMap> (static initializer LAB_0048d700; Create FUN_004a2e40).
    CWinfactory<CNeuroNetNavMap> g_NeuroNetNavMapFactory("NeuroNetNavMap");

    // DAT_005d2ed4 / DAT_005d2ed8 -- the two bases Create adds its right-panel offsets to.
    float const NAV_MAP_PANEL_BASE_A = -0.434f; // 0xbede353f
    float const NAV_MAP_PANEL_BASE_B = 0.421f;  // 0x3ed78d50

    char const g_NavMapSpaceObjectsDir[] = "Interface\\NeuroNet\\NavMap\\NewNavMap\\SpaceObjects\\";
    char const g_NavMapSpaceObjectsMat[] =
        "Interface\\NeuroNet\\NavMap\\NewNavMap\\SpaceObjects\\spaceobjects.mat";

    // DAT_00611c60 -- the terrain shape names (the last entry repeats nav_terrain_ice).
    char const* const g_NavMapTerrainShapeNames[9] = {
        "asteroidtest",         "nav_terrain_debris", "dustcloud",
        "nav_terrain_mines",    "nav_terrain_badlands", "nav_terrain_ice",
        "nav_terrain_lava",     "nav_terrain_nomadast", "nav_terrain_ice"};

    // Inlined for each of the seven tool buttons. The button is not null-tested (neither is it
    // in retail).
    void ScaleToolButtonMesh(CWinControl* button)
    {
        NavMapScaleMeshRotation(&button->m_MeshHolder, 1.7f);
    }

    // Inlined three times in Create: the objective line's Font::String goes multi-line,
    // dropping its layout when it changes.
    void SetObjectiveTextMultiLine(CWinControl* text)
    {
        FontString* const font = static_cast<CNNTextControl*>(text)->GetFontString();
        if (font->m_MultiLine != 1)
        {
            font->m_MultiLine = 1;
            font->m_LayoutGen = 0;
        }
    }
}

// ----------------------------------------------------------------------------------------
// NavMapItem
// ----------------------------------------------------------------------------------------

NavMapItem::NavMapItem()
    : system(nullptr)
    , label(nullptr)
    , labelStarred(0)
    , labelCrowded(0)
{
    // Inlined in FUN_00491f90. +0x64 is written by AddItem right after; it is initialised here.
}

NavMapItem::~NavMapItem()
{
    // FUN_0048dd40.
    if (label != nullptr)
    {
        // EnsureItemLabel allocates it with new.
        delete label;
        label = nullptr;
    }
    tooltipText.clear();
}

// ----------------------------------------------------------------------------------------
// NeuroNetNavMap -- construction / destruction
// ----------------------------------------------------------------------------------------

CNeuroNetNavMap::CNeuroNetNavMap()
{
    // FUN_0048de20. Retail stores are interleaved; the order here follows them roughly.
    m_Camera.Construct();   // FUN_0040f150

    m_ShipMarkerSize = 5000.0f;
    m_WaypointMarkerSize = 4500.0f;

    m_MapLabelOrigin = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_MapRotation);

    // Retail re-stores the holders' instance slot (already -1).
    m_ZoomedMapMesh.m_EngineInstance = INVALID_INSTANCE_INDEX;
    m_ZoomedMapMesh2.m_EngineInstance = -1;
    m_PrettyMapMesh.m_EngineInstance = (intptr_t)(-1);
    m_CachedObjectID = 0xffffffff;
    m_HoveredObjective = -1;

    m_ZoomScale = 1.0f;
    m_InitialShowDone = 0;
    m_PlayerItem = nullptr;
    m_ViewMode = NAV_MAP_VIEW_SYSTEM;
    m_MouseDown = 0;
    m_Dragging = 0;
    m_DebugTeleportMode = 0;
    m_Transition = 0;
    m_PendingSystem = nullptr;
    m_SystemViewPending = 0;
    m_DrawnOnce = 0;
    m_CurrentSystem = nullptr;
    m_ObjectToolsShown = 0;
    m_ObjectiveFirstRow = 0;

    for (int index = 0; index < 0x63; ++index)
    {
        m_WaypointItems[index] = nullptr;
        m_BestPathItems[index] = nullptr;
    }

    m_MeshPosition = {0.0f, 0.0f, -0.71f};
    m_ZoomedMeshPosition = {0.0f, 0.0f, -0.55f};
    m_CachedWaypointHash = 0;

    m_ScreenRectSize = {1.0f, 1.0f, 0.0f};
    m_ScreenRectMin = {0.0f, 0.0f, 0.0f};
    m_MapOrigin[0] = -0.234f;
    m_MapOrigin[1] = -0.234f;
    m_MapOrigin[2] = 0.0f;
    m_MapSize = {0.468f, 0.468f, 0.0f};

    m_MapExtentX = 112000.0f;
    m_MapExtentZ = 112000.0f;
    m_BlinkTimer = 0.0f;
    m_Blink = 0;
    m_SolarTypeMask = 0x2020bdff;
    m_ResourcesLoaded = 0;
    m_DebugShowAll = 0;
    // Retail stores 0 (0x0048e337); the port stores freelancer.ini [Developer]
    // nav_map_zone_outlines (0 when absent).
    m_DrawZoneOutlines = g_DevNavMapZoneOutlines;
    m_GroupMarkerMesh.m_EngineInstance = INVALID_INSTANCE_INDEX;
    Field_0x8c4 = 0;
    m_ViewSwitch = 0;
    m_OutlineObjectOrNebulaZonesOnly = 0;
    m_SidePanelsOpen = 0;
    m_PulseTimer = 0;
    m_PulseIndex = -1;
    m_ZoomDistance = 1.0f;
    m_BestPathObjectives = 1;
    m_LegendMesh.m_EngineInstance = INVALID_INSTANCE_INDEX;
    m_ItemClamped = 0;

    g_NavMapNoBestPath = 0;

    m_TradeLaneCachePan = {0.0f, 0.0f, 0.0f};
    m_NoBestPathTimer = 0.0f;
    m_GroupPollTimer = 0.0f;
    m_TradeLaneFrame = 0;
    m_TradeLaneFrameTimer = 0.0f;
    m_LastWaypointCount = -1;
    m_TradeLaneCacheZoom = -1.0f;
    m_TradeLaneCacheSystem = 0;
    m_TradeLaneCacheSegments = 0;
    m_TerrainCachePan[0] = 0.0f;
    m_TerrainCachePan[1] = 0.0f;
    m_TerrainCachePan[2] = 0.0f;
    m_ShadeCachePan[0] = 0.0f;
    m_ShadeCachePan[1] = 0.0f;
    m_TerrainCacheZoom = -1.0f;
    m_TerrainCacheSystem = 0;
    m_ShadeCachePan[2] = 0.0f;
    m_ShadeCacheZoom = -1.0f;
    m_ShadeCacheSystem = 0;
    m_ShadeCacheZoneFilter = -1;
    m_ShadeCacheFilterMode = -1;
    m_Briefing = 0;

    // In multiplayer ask the server for the group positions (IServer slot 75).
    if (!SinglePlayer())
    {
        unsigned zero = 0;
        g_Server->RequestGroupPositions(GetPlayerConnectionID(),
                                        reinterpret_cast<unsigned char*>(&zero), 4);
    }

    m_TradeLaneVertices = static_cast<NavMapTexVertex*>(operator new(0x6000));
    m_TradeLaneIndices = static_cast<unsigned short*>(operator new(0x1800));
    m_TradeLaneVertexCount = 0;
    m_TradeLaneIndexCount = 0;
    m_TerrainVertices = static_cast<NavMapTexVertex*>(operator new(0x9000));
    m_TerrainIndices = static_cast<unsigned short*>(operator new(0x2400));
    m_TerrainVertexCount = 0;
    m_TerrainIndexCount = 0;
    m_TerrainZoneCount = 0;
    m_ShadeZoneCount = 0;
    m_TerrainRecheckTimer = 1.0f; // DAT_005d2ecc
    m_ShadeVertices = static_cast<NavMapColorVertex*>(operator new(0x17700));
    m_ShadeIndices = static_cast<unsigned short*>(operator new(0x8ca0));
    m_ShadeVertexCount = 0;
    m_ShadeIndexCount = 0;
    m_ShadeRecheckTimer = 1.0f; // DAT_005d2ed0

    // The pipeline interfaces, once per process.
    if (g_NavMapVertexBuffer == nullptr)
        DALib::g_Pipeline->QueryInterface(Iids::g_RPVertexBuffer,
                                        reinterpret_cast<void**>(&g_NavMapVertexBuffer));
    if (g_NavMapIndexBuffer == nullptr)
        DALib::g_Pipeline->QueryInterface(Iids::g_RPIndexBuffer,
                                        reinterpret_cast<void**>(&g_NavMapIndexBuffer));
    if (g_NavMapDraw == nullptr)
        DALib::g_Pipeline->QueryInterface(Iids::g_RPDraw, reinterpret_cast<void**>(&g_NavMapDraw));

    // The systems the nav map never shows a name for.
    m_SkipSystemIDs[0] = Universe::GetSystemID("St02");
    m_SkipSystemIDs[1] = Universe::GetSystemID("St03");
    m_SkipSystemIDs[2] = Universe::GetSystemID("St03b");
    m_SkipSystemIDs[3] = Universe::GetSystemID("St02c");

    m_FilterModeBeforeInfoCard = 0;
    m_SystemScale = 1.0f;
    g_NavMapRouteChanged = 0;
    m_BaseListBuilt = 0;
    m_BaseListFirstRow = 0;
    m_BaseListByBase = 1;
}

CNeuroNetNavMap::~CNeuroNetNavMap()
{
    // FUN_0048e650.
    operator delete(m_TerrainVertices);
    m_TerrainVertices = nullptr;
    operator delete(m_TerrainIndices);
    m_TerrainIndices = nullptr;
    operator delete(m_ShadeVertices);
    m_ShadeVertices = nullptr;
    operator delete(m_ShadeIndices);
    m_ShadeIndices = nullptr;
    operator delete(m_TradeLaneVertices);
    m_TradeLaneVertices = nullptr;
    operator delete(m_TradeLaneIndices);
    m_TradeLaneIndices = nullptr;

    if (m_ZoomedMapMesh.m_EngineInstance != INVALID_INSTANCE_INDEX)
        m_ZoomedMapMesh.ReleaseWithAnim();
    if (m_ZoomedMapMesh2.m_EngineInstance != INVALID_INSTANCE_INDEX)
        m_ZoomedMapMesh2.ReleaseWithAnim();
    if (m_PrettyMapMesh.m_EngineInstance != INVALID_INSTANCE_INDEX)
        m_PrettyMapMesh.ReleaseWithAnim();
    if (m_GroupMarkerMesh.m_EngineInstance != INVALID_INSTANCE_INDEX)
        m_GroupMarkerMesh.ReleaseWithAnim();
    if (m_LegendMesh.m_EngineInstance != INVALID_INSTANCE_INDEX)
        m_LegendMesh.ReleaseWithAnim();

    // The digit holders are released unconditionally.
    for (int index = 0; index < 10; ++index)
        m_DigitMeshes[index].ReleaseWithAnim();

    // Here (and only here) the jump link records are freed.
    while (!m_JumpLinks.empty())
    {
        NavMapJumpLink* const link = m_JumpLinks.front();
        operator delete(link);
        m_JumpLinks.pop_front();
    }

    while (!m_Items.empty())
    {
        NavMapItem* const item = m_Items.front();
        if (item != nullptr)
            delete item;
        m_Items.pop_front();
    }

    for (int index = 0; index < 0x63; ++index)
    {
        m_WaypointItems[index] = nullptr;
        m_BestPathItems[index] = nullptr;
    }

    m_Shapes.Clear(); // FUN_00425a20

    if (g_NavMapVertexBuffer != nullptr)
    {
        for (int index = 0; index < 3; ++index)
        {
            if (g_NavMapBufferHandles[index] != nullptr)
            {
                g_NavMapVertexBuffer->DestroyVB(&g_NavMapBufferHandles[index]);
                g_NavMapBufferHandles[index] = nullptr;
            }
        }
        g_NavMapVertexBuffer->Release();
        g_NavMapVertexBuffer = nullptr;
    }
    if (g_NavMapIndexBuffer != nullptr)
    {
        g_NavMapIndexBuffer->Release();
        g_NavMapIndexBuffer = nullptr;
    }
    if (g_NavMapDraw != nullptr)
    {
        g_NavMapDraw->Release();
        g_NavMapDraw = nullptr;
    }
}

// ----------------------------------------------------------------------------------------
// WinControl overrides
// ----------------------------------------------------------------------------------------

bool CNeuroNetNavMap::HitTest(Vector const* ray)
{
    // LAB_00492270.
    if (CWinControl::HitTest(ray)) // FUN_005a0340
        return true;
    if (m_SidePanelsOpen == 0)
        return false;

    Transform xform = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f), {0.0f, 0.0f, 0.0f}};
    if (m_MeshHolder.HasInstance())
        xform = *DALib::g_Engine->GetInstanceTransform(m_MeshHolder.m_EngineInstance);

    // The side panels' boxes.
    Vector const halfExtents = {0.19f, 0.28f, 0.0f};
    Transform box;
    box = xform;
    box.translation.x = xform.translation.x + 0.54f;
    if (Win3DRayHitsAABBHalfExtents(&halfExtents, &box, ray))
        return true;

    // DAT_005d3dc0.
    box = xform;
    box.translation.x = xform.translation.x - 0.536f;
    return Win3DRayHitsAABBHalfExtents(&halfExtents, &box, ray);
}

void CNeuroNetNavMap::SetPosition(Vector const* newPosition)
{
    // LAB_004948a0.
    CWinControl::SetPosition(newPosition);
    m_MapLabelOrigin.x = newPosition->x + 0.2f;
    m_MapLabelOrigin.y = newPosition->y - 0.25f;
    m_MapLabelOrigin.z = newPosition->z;
}

bool CNeuroNetNavMap::Create(CWin3D* newParent, void* data)
{
    // LAB_0048eba0.
    m_Briefing = IsMissionBriefingNavMapUp(); // FUN_0043d570
    SetMesh("Interface\\NeuroNet\\NavMap\\NewNavMap\\navmap_background.cmp", 0);

    Vector const zero3 = {0.0f, 0.0f, 0.0f};
    Vector const zero3b = {0.0f, 0.0f, 0.0f};

    {
        Vector const position = {0.19f, -0.23f, -0.22f};
        m_RightWindow = CreateStaticControl(
            "NavMapRightWindow", "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_navmap_right.cmp",
            &position, nullptr, &zero3, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero3b);
    }
    {
        Vector const position = {1.045f, -0.23f, -0.22f};
        m_LeftWindow = CreateStaticControl(
            "NavMapLeftWindow", "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_navmap_left.cmp",
            &position, nullptr, &zero3, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero3b);
    }

    // The map's own pick box. Without it WinControl::HitTest never hits the map area, Win3DPick
    // never returns the map and the click falls through to the space pick.
    m_HalfExtents = {0.35f, 0.33f, 0.0f};

    // The frame buttons: 0.018 half extents on the top edge (y 0.295).
    Vector const smallHalf = {0.018f, 0.018f, 0.0f};
    {
        Vector const position = {-0.26f, 0.295f, 0.0f};
        m_UniverseButton = CreateButtonControl(
            "NavMapUniverseButton", "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_universebutton.3db",
            nullptr, "ui_select_item", nullptr, &position, nullptr, &smallHalf, 0, 0, 0, 0, IDS_TIP_UNIVERSE_MAP, 0,
            0);
    }
    {
        Vector const position = {-0.214f, 0.295f, 0.0f};
        m_LabelButton = CreateButtonControl(
            "NavMapLabelButton", "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_labels.3db", nullptr,
            "ui_select_item", nullptr, &position, nullptr, &smallHalf, 0, 0, 0, 0, IDS_TIP_TOGGLE_LABELS, 0, 0);
    }
    {
        Vector const position = {0.258f, 0.295f, 0.0f};
        m_CloseButton = CreateButtonControl(
            "NavMapCloseButton", "Interface\\NeuroNet\\Inventory\\x.3db", nullptr,
            "ui_select_item", nullptr, &position, nullptr, &smallHalf, 0, 0, 0, 0, IDS_TIP_CLOSE, 0, 0);
    }

    // Briefing only -- no close button, the briefing text and the
    // continue button, and the 0xf event.
    if (m_Briefing != 0)
    {
        m_CloseButton->m_Flags = (unsigned char)(m_CloseButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        {
            Vector const position = {-0.76f, 0.47f, 0.0f};
            m_MissionBriefingText = CreateTextControl("MissionBriefingText", "MissionObjective",
                                                    &position, nullptr, 1.48f, 0.06f, 4.0f, IDS_MISSION_BRIEFING,
                                                    1, 0, 1);
        }
        {
            Vector const halfExtents = {0.153f, 0.036f, 0.0f};
            Vector const position = {-0.004f, -0.443f, 0.0f};
            m_ContinueButton = CreateWireButtonControl("NavMapContinueButton", "ui_select_item",
                                                     &position, &halfExtents, 0, 0, IDS_TIP_CONTINUE_WITH_YOUR_MISSION, 0, 0);
        }
        {
            Vector const position = {-0.76f, -0.418f, 0.0f};
            m_ContinueText = CreateTextControl("NavMapContinueText", "ButtonText", &position,
                                             nullptr, 1.51f, 0.03f, 3.0f, IDS_DEALER_CONTINUE, 1, 0, 1);
        }
        RegisterEvent(USER_CANCEL); // FUN_005760d0
    }

    {
        Vector const position = {0.212f, 0.295f, 0.0f};
        m_ShipButton = CreateButtonControl(
            "NavMapShipButton", "Interface\\neuronet\\inventory\\gotoship.3db", nullptr,
            "ui_select_item", nullptr, &position, nullptr, &smallHalf, 0, 0, 0, 0, IDS_TIP_PLAYER_LOCATION, 0, 0);
    }
    {
        Vector const position = {-0.274f, -0.252f, 0.0f};
        m_SystemNameText = CreateTextControl("NavMapSystemName", "SubHeader", &position, nullptr,
                                           0.549f, 0.06f, 2.2f, 0, 1, 0, 1);
    }
    {
        Vector const position = {-0.314f, -0.222f, 0.0f};
        m_DebugText = CreateTextControl("NavMapDebugText", "Normal", &position, nullptr, 0.64f,
                                      0.06f, 2.2f, IDS_TELEPORT_TO, 1, 0, 1);
    }
    m_DebugText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPaletteAmber), 1);
    {
        Vector const position = {-0.314f, -0.222f, 0.0f};
        m_NoBestPathText = CreateTextControl("NavMapNoBestPathText", "Normal", &position, nullptr,
                                           0.64f, 0.06f, 2.2f, IDS_NO_BEST_PATH, 1, 0, 1);
    }
    m_NoBestPathText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPaletteAmber), 1);

    // The filter toggles along the top edge.
    {
        Vector const position = {0.092f, 0.295f, 0.0f};
        m_LegendFilter = CreateButtonControl(
            "NavMapLegendFilter", "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_legendtoggle.3db",
            nullptr, "ui_filter_select", nullptr, &position, nullptr, &smallHalf, 0, 0, 0, 0, IDS_TIP_LEGEND,
            0, 0);
    }
    {
        Vector const position = {0.138f, 0.295f, 0.0f};
        m_BaseListFilter = CreateButtonControl(
            "NavMapBaseListFilter", "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_knownbases.3db",
            nullptr, "ui_filter_select", nullptr, &position, nullptr, &smallHalf, 0, 0, 0, 0, IDS_TIP_BASE_LIST,
            0, 0);
    }
    {
        Vector const position = {-0.092f, 0.295f, 0.0f};
        m_PhysicalFilter = CreateButtonControl(
            "NavMapPhysicalFilter",
            "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_filter_physical.3db", nullptr,
            "ui_filter_select", nullptr, &position, nullptr, &smallHalf, 0, 0, 0, 0, IDS_TIP_PHYSICAL_MAP, 0, 0);
    }
    m_PhysicalFilter->SetProperty(WIN_PROP_LIT, 1, 0);
    {
        Vector const position = {-0.046f, 0.295f, 0.0f};
        m_PoliticalFilter = CreateButtonControl(
            "NavMapPoliticalFilter",
            "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_filter_political.3db", nullptr,
            "ui_filter_select", nullptr, &position, nullptr, &smallHalf, 0, 0, 0, 0, IDS_TIP_POLITICAL_MAP, 0, 0);
    }
    {
        Vector const position = {0.0f, 0.295f, 0.0f};
        m_PatrolFilter = CreateButtonControl(
            "NavMapPatrolFilter", "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_patrol.3db",
            nullptr, "ui_filter_select", nullptr, &position, nullptr, &smallHalf, 0, 0, 0, 0, IDS_TIP_PATROL_PATH_MAP,
            0, 0);
    }
    {
        Vector const position = {0.046f, 0.295f, 0.0f};
        m_MineableFilter = CreateButtonControl(
            "NavMapmineableFilter",
            "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_minablezonefilter.3db", nullptr,
            "ui_filter_select", nullptr, &position, nullptr, &smallHalf, 0, 0, 0, 0, IDS_TIP_MINEABLE_ZONES_MAP, 0, 0);
    }
    {
        Vector const position = {-0.018f, 0.295f, 0.0f};
        m_MissionFilter = CreateButtonControl(
            "NavMapMissionFilter",
            "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_filter_missions.3db", nullptr,
            "ui_filter_select", nullptr, &position, nullptr, &smallHalf, 0, 0, 0, 0, IDS_TIP_MISSION_ZONES, 0, 0);
    }
    {
        Vector const position = {0.161f, 0.246f, 0.0f};
        m_AllFilter = CreateButtonControl(
            "NavMapAllFilter", "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_allzonefilter.3db",
            nullptr, "ui_filter_select", nullptr, &position, nullptr, &smallHalf, 0, 0, 0, 0, IDS_TIP_NEUTRAL,
            0, 0);
    }
    m_AllFilter->Hide();
    {
        Vector const position = {0.207f, 0.246f, 0.0f};
        m_HostileFilter = CreateButtonControl(
            "NavMapHostileFilter",
            "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_hostilezonefilter.3db", nullptr,
            "ui_filter_select", nullptr, &position, nullptr, &smallHalf, 0, 0, 0, 0, IDS_TIP_HOSTILE, 0, 0);
    }
    m_HostileFilter->Hide();
    {
        Vector const position = {0.253f, 0.246f, 0.0f};
        m_FriendlyFilter = CreateButtonControl(
            "NavMapFriendlyFilter",
            "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_friendlyzonefilter.3db", nullptr,
            "ui_filter_select", nullptr, &position, nullptr, &smallHalf, 0, 0, 0, 0, IDS_TIP_FRIENDLY, 0, 0);
    }
    m_FriendlyFilter->Hide();

    // The object tools, each mesh scaled by 1.7.
    Vector const toolHalf = {0.02f, 0.02f, 0.0f};
    Vector const zoomPosition = {0.25f, 0.298f, 0.0f};
    Vector const waypointPosition = {-0.68f, 0.228f, 0.0f};
    m_InZoomButton = CreateButtonControl(
        "NavMapInZoom", "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_zoomin.cmp", nullptr,
        "ui_select_item", nullptr, &zoomPosition, nullptr, &toolHalf, 0, 0, 0, 0, IDS_TIP_ZOOM_IN, 0, 0);
    ScaleToolButtonMesh(m_InZoomButton);
    m_OutZoomButton = CreateButtonControl(
        "NavMapOutZoom", "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_zoomout.cmp", nullptr,
        "ui_select_item", nullptr, &zoomPosition, nullptr, &toolHalf, 0, 0, 0, 0, IDS_TIP_ZOOM_OUT, 0, 0);
    ScaleToolButtonMesh(m_OutZoomButton);
    m_SetWaypointButton = CreateButtonControl(
        "NavMapSetWaypointButton", "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_addwaypoint.cmp",
        nullptr, "ui_select_item", nullptr, &waypointPosition, nullptr, &toolHalf, 0, 0, 0, 0,
        IDS_TIP_SET_WAYPOINT, 0, 0);
    ScaleToolButtonMesh(m_SetWaypointButton);
    m_BestPathButton = CreateButtonControl(
        "NavMapBestPathButton", "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_shortestpath.cmp",
        nullptr, "ui_select_item", nullptr, &waypointPosition, nullptr, &toolHalf, 0, 0, 0, 0,
        IDS_TIP_SET_BEST_PATH, 0, 0);
    ScaleToolButtonMesh(m_BestPathButton);
    m_JumpGateButton = CreateButtonControl(
        "NavMapJumpGateButton", "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_jumptosystem.cmp",
        nullptr, "ui_select_item", nullptr, &waypointPosition, nullptr, &toolHalf, 0, 0, 0, 0,
        IDS_TIP_SWITCH_TO_SYSTEM_MAP, 0, 0);
    ScaleToolButtonMesh(m_JumpGateButton);
    m_SelectObjectButton = CreateButtonControl(
        "NavMapSelectObjectButton",
        "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_selectorhand.cmp", nullptr, "ui_select_item",
        nullptr, &waypointPosition, nullptr, &toolHalf, 0, 0, 0, 0, IDS_TIP_TARGET_OBJECT, 0, 0);
    ScaleToolButtonMesh(m_SelectObjectButton);
    m_InfoButton = CreateButtonControl(
        "NavMapInfo", "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_info.cmp", nullptr,
        "ui_select_item", nullptr, &zoomPosition, nullptr, &toolHalf, 0, 0, 0, 0, IDS_TIP_INFORMATION, 0, 0);
    ScaleToolButtonMesh(m_InfoButton);
    m_ClearWaypointButton = CreateButtonControl(
        "NavMapClearWaypointButton",
        "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_subtractwaypoint.cmp", nullptr,
        "ui_select_item", nullptr, &waypointPosition, nullptr, &toolHalf, 0, 0, 0, 0, IDS_TIP_CLEAR_WAYPOINT, 0, 0);
    ScaleToolButtonMesh(m_ClearWaypointButton);

    // The info text and the info card (both lose +0x6c bit 1).
    {
        Vector const attachOffset = {NAV_MAP_PANEL_BASE_A + 0.93f, -0.06f, 0.0f};
        m_InfoText = CreateRichTextWin("NavMapInfoText", 0.27f, 0.33f, &attachOffset, true);
    }
    m_InfoText->m_Flags = (unsigned char)(m_InfoText->m_Flags & ~WIN3D_VISIBLE);
    {
        Vector const attachOffset = {0.4f, -0.02f, 0.0f};
        m_InfoCard = CreateRichTextWin("NavMapInfoCard", 0.43f, 0.41f, &attachOffset, true);
    }
    m_InfoCard->m_Flags = (unsigned char)(m_InfoCard->m_Flags & ~WIN3D_VISIBLE);
    {
        Vector const position = {NAV_MAP_PANEL_BASE_A + 0.36f, 0.256f, 0.0f};
        m_InfoTitle = CreateTextControl("NavMapInfoTitle", "Normal", &position, nullptr, 0.32f,
                                      0.03f, 2.1f, 0, 1, 0, 1);
    }

    // The waypoint / mission buttons under the info text.
    {
        Vector const halfExtents = {0.146f, 0.026f, 0.0f};
        Vector const position = {NAV_MAP_PANEL_BASE_B - 0.516f, -0.237f, 0.0f};
        m_ClearAllWaypointsButton = CreateWireButtonControl(
            "NavMapClearAllWaypointsButton", "ui_select_item", &position, &halfExtents, 0, 0, IDS_TIP_CLEAR_ALL_PLAYER_WAYPOINTS,
            0, 0);
    }
    {
        Vector const position = {NAV_MAP_PANEL_BASE_B - 0.659f, -0.209f, 0.0f};
        m_ClearAllWaypointsText = CreateTextControl("NavMapClearAllWaypointsText", "ButtonText",
                                                  &position, nullptr, 0.288f, 0.03f, 1.9f,
                                                  IDS_CLEAR_ALL_WAYPOINTS, 1, 0, 1);
    }
    {
        Vector const halfExtents = {0.133f, 0.026f, 0.0f};
        Vector const position = {NAV_MAP_PANEL_BASE_A + 0.53f, -0.23f, 0.0f};
        m_AbortMissionButton = CreateWireButtonControl(
            "NavMapAbortMissionButton", "ui_select_item", &position, &halfExtents, 0, 0, IDS_TIP_ABORT_THE_CURRENT_MISSION, 0,
            0);
    }
    {
        Vector const position = {NAV_MAP_PANEL_BASE_A + 0.397f, -0.206f, 0.0f};
        m_AbortMissionText = CreateTextControl("NavMapAbortMissionText", "ButtonText", &position,
                                             nullptr, 0.266f, 0.03f, 1.9f, IDS_ABORT_MISSION, 1, 0, 1);
    }
    m_AbortMissionButton->Hide();
    m_AbortMissionText->Hide();
    {
        Vector const halfExtents = {0.067f, 0.026f, 0.0f};
        Vector const position = {NAV_MAP_PANEL_BASE_A + 0.447f, -0.23f, 0.0f};
        m_AbortYesButton = CreateWireButtonControl("NavMapAbortYesButton", "ui_select_item",
                                                 &position, &halfExtents, 0, 0, IDS_TIP_ABORT_THE_MISSION, 0, 0);
    }
    {
        Vector const position = {NAV_MAP_PANEL_BASE_A + 0.381f, -0.206f, 0.0f};
        m_AbortYesText = CreateTextControl("NavMapAbortYesText", "ButtonText", &position, nullptr,
                                         0.132f, 0.03f, 1.9f, IDS_YES, 1, 0, 1);
    }
    {
        Vector const halfExtents = {0.067f, 0.026f, 0.0f};
        Vector const position = {NAV_MAP_PANEL_BASE_A + 0.617f, -0.23f, 0.0f};
        m_AbortNoButton = CreateWireButtonControl("NavMapAbortNoButton", "ui_select_item",
                                                &position, &halfExtents, 0, 0, IDS_TIP_DONT_ABORT_THE_MISSION, 0, 0);
    }
    {
        Vector const position = {NAV_MAP_PANEL_BASE_A + 0.55f, -0.206f, 0.0f};
        m_AbortNoText = CreateTextControl("NavMapAbortNoText", "ButtonText", &position, nullptr,
                                        0.132f, 0.03f, 1.9f, IDS_NO, 1, 0, 1);
    }
    m_AbortYesButton->Hide();
    m_AbortYesText->Hide();
    m_AbortNoButton->Hide();
    m_AbortNoText->Hide();

    m_OptionBridge = CreateStaticControl("NavMapOptionBridge",
                                       "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_selector.3db",
                                       &zero3, nullptr, &zero3, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0,
                                       &zero3b);
    m_OptionBridge->Hide();

    // The three objective boxes, their scroll bar and texts.
    {
        Vector const halfExtents = {0.146f, 0.068f, 0.0f};
        float const x = NAV_MAP_PANEL_BASE_B - 0.547f;
        Vector const position1 = {x, 0.181f, 0.0f};
        m_MissionObjective[0] = CreateWireStaticControl("NavMapMissionObjective1", &position1,
                                                      &halfExtents, 0, 0, 0, 0);
        Vector const position2 = {x, 0.046f, 0.0f};
        m_MissionObjective[1] = CreateWireStaticControl("NavMapMissionObjective2", &position2,
                                                      &halfExtents, 0, 0, 0, 0);
        Vector const position3 = {x, -0.089f, 0.0f};
        m_MissionObjective[2] = CreateWireStaticControl("NavMapMissionObjective3", &position3,
                                                      &halfExtents, 0, 0, 0, 0);
    }
    {
        Vector const position = {NAV_MAP_PANEL_BASE_B + 0.3261f, -0.058f, 0.0f};
        m_ObjectiveScroll = CreateUIScroll("NavMapMissionObjectiveScroll", &position, 0.019f,
                                         0.285f, 0, 5, 3, 0);
    }
    {
        float const x = NAV_MAP_PANEL_BASE_B - 0.686f;
        Vector const position1 = {x, NNFloatBits(0x3e808313), 0.0f}; // 0.251 (listing bits)
        m_ObjectiveText[0] = CreateTextControl("NavMapMissionObjectiveText1", "NewsMission",
                                             &position1, nullptr, 0.285f, 0.03f, 1.4f, 0, 0, 0, 1);
        m_ObjectiveText[0]->SetProperty(0x22, 0, 5);
        SetObjectiveTextMultiLine(m_ObjectiveText[0]);
        Vector const position2 = {x, 0.116f, 0.0f};
        m_ObjectiveText[1] = CreateTextControl("NavMapMissionObjectiveText2", "NewsMission",
                                             &position2, nullptr, 0.285f, 0.03f, 1.4f, 0, 0, 0, 1);
        m_ObjectiveText[1]->SetProperty(0x22, 0, 5);
        SetObjectiveTextMultiLine(m_ObjectiveText[1]);
        Vector const position3 = {x, NNFloatBits(0xbc9ba5e4), 0.0f}; // -0.019 (DAT bits)
        m_ObjectiveText[2] = CreateTextControl("NavMapMissionObjectiveText3", "NewsMission",
                                             &position3, nullptr, 0.285f, 0.03f, 1.4f, 0, 0, 0, 1);
        m_ObjectiveText[2]->SetProperty(0x22, 0, 5);
        SetObjectiveTextMultiLine(m_ObjectiveText[2]);
    }

    // The four faction labels of the universe view, hidden.
    {
        Vector const position = {-0.055f, -0.09f, 0.0f};
        m_FactionLabels[0] = CreateTextControl("NavMapLibertyLabel", "SubHeader", &position,
                                             nullptr, 0.132f, 0.03f, 1.9f, IDS_LIBERTY, 0, 0, 1);
    }
    m_FactionLabels[0]->Hide();
    {
        Vector const position = {-0.245f, -0.123f, 0.0f};
        m_FactionLabels[1] = CreateTextControl("NavMapBretoniaLabel", "SubHeader", &position,
                                             nullptr, 0.132f, 0.03f, 1.9f, IDS_BRETONIA, 0, 0, 1);
    }
    m_FactionLabels[1]->Hide();
    {
        Vector const position = {0.005f, 0.121f, 0.0f};
        m_FactionLabels[2] = CreateTextControl("NavMapKusariLabel", "SubHeader", &position,
                                             nullptr, 0.132f, 0.03f, 1.9f, IDS_KUSARI, 0, 0, 1);
    }
    m_FactionLabels[2]->Hide();
    {
        Vector const position = {0.065f, -0.15f, 0.0f};
        m_FactionLabels[3] = CreateTextControl("NavMapRheinlandLabel", "SubHeader", &position,
                                             nullptr, 0.132f, 0.03f, 1.9f, IDS_RHEINLAND, 0, 0, 1);
    }
    m_FactionLabels[3]->Hide();

    {
        Vector const position = {-0.274f, 0.266f, 0.0f};
        m_FilterTitle = CreateTextControl("NavMapFilterTitle", "Normal", &position, nullptr, 0.547f,
                                        0.03f, 1.5f, 0, 1, 0, 1);
    }

    // The grid letters A..H (ids 0x506 + i), x = i * 0.07 - 0.279.
    char name[0x40];
    for (int index = 0; index < 8; ++index)
    {
        sprintf(name, "NavMapGridLetter%c", 'A' + index);
        Vector const position = {
            (float)((double)index * 0.07f - 0.279f), -0.294f, 0.0f};
        m_GridLetters[index] =
            CreateTextControl(name, "Normal", &position, nullptr, 0.08f, 0.03f, 1.9f,
                              (unsigned)(index + 0x506), 1, 0, 1);
    }
    // The grid numbers 1..8 (ids 0x515 + i), y = 0.252 - i * 0.07.
    for (int index = 0; index < 8; ++index)
    {
        sprintf(name, "NavMapGridNumber%d", index + 1);
        Vector const position = {
            -0.309f, (float)(0.252f - (double)index * 0.07f), 0.0f};
        m_GridNumbers[index] =
            CreateTextControl(name, "Normal", &position, nullptr, 0.032f, 0.03f, 1.9f,
                              (unsigned)(index + 0x515), 1, 0, 1);
    }

    // The legend labels, hidden, in the idle palette colour (one stack
    // copy of DAT_00679bb0 handed to all five).
    unsigned long legendColor = g_NNPaletteCyan;
    static float const LEGEND_Y[5] = {0.194f, 0.09f, 0.14f, -0.047f, -0.198f};
    static char const* const LEGEND_NAMES[5] = {"NavMapHostileLabel", "NavMapFriendlyLabel",
                                                "NavMapNeutralLabel", "NavMapPlayerShipLabel",
                                                "NavMapMissionWaypointsLabel"};
    static unsigned const LEGEND_IDS[5] = {0x553, 0x555, 0x556, 0x557, 0x3af};
    for (int index = 0; index < 5; ++index)
    {
        Vector const position = {-0.159f, LEGEND_Y[index], 0.0f};
        m_LegendLabels[index] = CreateTextControl(LEGEND_NAMES[index], "Normal", &position, nullptr,
                                                0.53f, 0.03f, 2.2f, LEGEND_IDS[index], 0, 0, 1);
        m_LegendLabels[index]->Hide();
        m_LegendLabels[index]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&legendColor), 1);
    }

    // The info card's close button and caption, hidden.
    {
        Vector const halfExtents = {0.133f, 0.026f, 0.0f};
        Vector const position = {0.0f, -0.254f, 0.0f};
        m_CloseInfocardButton = CreateWireButtonControl("NavMapCloseInfocardButton",
                                                      "ui_select_item", &position, &halfExtents, 0,
                                                      0, IDS_TIP_CLOSE_THE_INFOCARD, 0, 0);
    }
    {
        Vector const position = {-0.133f, -0.229f, 0.0f};
        m_CloseInfocardText = CreateTextControl("NavMapCloseInfocardText", "ButtonText", &position,
                                              nullptr, 0.266f, 0.03f, 1.9f, IDS_CLOSE, 1, 0, 1);
    }
    m_CloseInfocardButton->m_Flags = (unsigned char)(m_CloseInfocardButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    m_CloseInfocardText->m_Flags = (unsigned char)(m_CloseInfocardText->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));

    // The fifteen known-base rows, y = 0.171 - i * 0.03.
    for (int index = 0; index < 15; ++index)
    {
        sprintf(name, "NavMapBaseText%d", index);
        float const y = (float)(0.171f - (double)index * 0.03f);
        Vector const basePosition = {-0.259f, y, 0.0f};
        m_BaseTexts[index] = CreateTextControl(name, "ItemName", &basePosition, nullptr, 0.39f,
                                             0.03f, 1.9f, 0, 0, 0, 1);
        sprintf(name, "NavMapBaseSystemText%d", index);
        Vector const systemPosition = {0.019f, y, 0.0f};
        m_BaseSystemTexts[index] = CreateTextControl(name, "ItemName", &systemPosition, nullptr,
                                                   0.21f, 0.03f, 1.9f, 0, 0, 0, 1);
    }
    {
        Vector const position = {0.829f, -0.058f, 0.0f};
        m_BaseListScroll = CreateUIScroll("NavMapBaseListScroll", &position, 0.019f, 0.406f, 0, 5,
                                        3, 0);
    }
    {
        Vector const position = {-0.261f, 0.219f, 0.0f};
        m_BaseTitleText = CreateTextControl("NavMapBaseTitleText", "SubHeader", &position, nullptr,
                                          0.279f, 0.03f, 1.9f, IDS_BASE_NAMES, 0, 0, 1);
    }
    {
        Vector const position = {0.016f, 0.219f, 0.0f};
        m_SystemTitleText = CreateTextControl("NavMapSystemTitleText", "SubHeader", &position,
                                            nullptr, 0.219f, 0.03f, 1.9f, IDS_SYSTEM_NAMES, 0, 0, 1);
    }

    // "Clear all waypoints" is hidden with no waypoints or in best-path mode.
    unsigned char hideClearAll = GetPlayerWaypointCountRetail() == 0 ? 1 : 0;
    if (m_BestPathObjectives != 0)
        hideClearAll = 1;
    m_ClearAllWaypointsButton->SetProperty(WIN_PROP_HIDE, hideClearAll, 0);
    m_ClearAllWaypointsText->SetProperty(WIN_PROP_HIDE, hideClearAll, 0);

    RefreshObjectives();
    BuildJumpLinks();
    HideObjectTools();
    RefreshMissionInfo();
    RefreshObjectives();

    // A best path forces the mission filter; the info-card modes do not
    // survive a reopen.
    if (BestPathGetWaypointCount() > 0)
        g_NavMapFilterMode = NAV_MAP_FILTER_MISSION;
    else if (g_NavMapFilterMode == NAV_MAP_FILTER_INFO_CARD || g_NavMapFilterMode == NAV_MAP_FILTER_BASE_LIST)
        g_NavMapFilterMode = NAV_MAP_FILTER_PHYSICAL;

    m_LabelButton->SetProperty(WIN_PROP_LIT, g_NavMapShowLabels, 0);
    SetFilterMode(g_NavMapFilterMode);
    m_AllFilter->SetProperty(WIN_PROP_LIT, g_NavMapZoneFilter == NAV_MAP_ZONE_FILTER_ALL ? 1 : 0, 0);
    m_HostileFilter->SetProperty(WIN_PROP_LIT, g_NavMapZoneFilter == NAV_MAP_ZONE_FILTER_HOSTILE ? 1 : 0, 0);
    m_FriendlyFilter->SetProperty(WIN_PROP_LIT, g_NavMapZoneFilter == NAV_MAP_ZONE_FILTER_FRIENDLY ? 1 : 0, 0);

    // Hidden until shown (0xef01), the frame offset, the position again
    // (through slot 5), then FUN_004b5060.
    m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    SetOffset(0.624f, -0.23f, -0.22f);
    SetPosition(&m_Position);
    return CWin3D::Create(newParent, data);
}

bool CNeuroNetNavMap::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // LAB_004945e0.
    (void)a;
    (void)b;
    if (msg == WIN_MSG_SHOW)
    {
        if (GetParent() != nullptr)
            SetPosition(&GetParent()->m_Position);
        InitialShow();
        m_TransitionTime = m_TransitionDuration;
        m_Flags = (unsigned char)(m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        // Retail stores 0 to the teleport mode at every show (0x00494627) and nothing stores 1;
        // the port stores freelancer.ini [Developer] nav_map_teleport (0 when absent).
        m_DebugTeleportMode = g_DevNavMapTeleport;

        // The system view's filter row.
        if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE)
        {
            m_UniverseButton->Show();
            m_LabelButton->Show();
            m_PhysicalFilter->Show();
            m_PoliticalFilter->Show();
            m_PatrolFilter->Show();
            m_FilterTitle->Show();
            m_LegendFilter->Show();
            m_BaseListFilter->Show();
            m_MineableFilter->Show();

            unsigned char const noZones = m_MissionZoneIDs.empty() ? 1 : 0;
            m_MissionFilter->SetProperty(WIN_PROP_HIDE, noZones, 0);
            if (noZones != 0 && g_NavMapFilterMode == NAV_MAP_FILTER_MISSION)
                SetFilterMode(NAV_MAP_FILTER_PHYSICAL);

            if (g_NavMapFilterMode == NAV_MAP_FILTER_POLITICAL || g_NavMapFilterMode == NAV_MAP_FILTER_PATROL)
            {
                m_AllFilter->Show();
                m_HostileFilter->Show();
                m_FriendlyFilter->Show();
            }
            else
            {
                m_AllFilter->Hide();
                m_HostileFilter->Hide();
                m_FriendlyFilter->Hide();
            }

            for (int index = 0; index < 4; ++index)
                m_FactionLabels[index]->Hide();
        }

        m_DebugText->SetProperty(WIN_PROP_HIDE, m_DebugTeleportMode == 0 ? 1 : 0, 0);
        m_NoBestPathText->Hide();
        return false;
    }

    if (msg != WIN_MSG_HIDE)
        return false;

    m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    Win3DReparent(this, nullptr);
    CWin3D* child = GetChildHead();
    while (child != nullptr)
    {
        CWin3D* const next = child->GetNextSibling();
        Win3DDeleteTree(child);
        child = next;
    }
    Destroy();
    delete this;
    return true;
}

bool CNeuroNetNavMap::OnEvent(unsigned msgID)
{
    // LAB_0049e190.
    if (msgID == USER_CANCEL && m_Briefing != 0)
    {
        RequestMissionBriefingContinue(); // FUN_0043d580
        ProcessMessage(WIN_MSG_HIDE, 0, 0);
        return true;
    }
    return false;
}

// ----------------------------------------------------------------------------------------
// Resources and the first show
// ----------------------------------------------------------------------------------------

void CNeuroNetNavMap::LoadMapResources()
{
    // FUN_00490cd0.
    if (m_ResourcesLoaded != 0)
        return;
    m_ResourcesLoaded = 1;

    m_ZoomedMapMesh.LoadFromPath("Interface\\NeuroNet\\NavMap\\NewNavMap\\zoomedmap_liberty.3db", 0,
                               true);
    m_ZoomedMapMesh2.LoadFromPath("Interface\\NeuroNet\\NavMap\\NewNavMap\\zoomedmap_liberty.3db", 0,
                                true);
    m_PrettyMapMesh.LoadFromPath("Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_prettymap.3db", 0, true);

    IEngine* const engine = DALib::g_Engine;
    ::Transform transform;

    // The first zoomed map at m_MeshPosition, its rotation scaled by 1.5.
    engine->SetInstancePosition(m_ZoomedMapMesh.m_EngineInstance, &m_MeshPosition);
    transform = *engine->GetInstanceTransform(m_ZoomedMapMesh.m_EngineInstance);
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            transform.rotation.e[row][column] = transform.rotation.e[row][column] * 1.5f; // DAT_005ca220
    engine->SetInstanceMatrix(m_ZoomedMapMesh.m_EngineInstance, &transform);
    engine->UpdateInstance(m_ZoomedMapMesh.m_EngineInstance, 0, nullptr);

    // The second one only positioned.
    engine->SetInstancePosition(m_ZoomedMapMesh2.m_EngineInstance, &m_MeshPosition);
    engine->UpdateInstance(m_ZoomedMapMesh2.m_EngineInstance, 0, nullptr);

    // The pretty map, E[0][0] * 1.175 and E[1][1] * 1.5 (double constants
    // DAT_005d3c50 / DAT_005d3c48).
    engine->SetInstancePosition(m_PrettyMapMesh.m_EngineInstance, &m_MeshPosition);
    transform = *engine->GetInstanceTransform(m_PrettyMapMesh.m_EngineInstance);
    transform.rotation.e[0][0] =
        (float)((double)transform.rotation.e[0][0] * 1.175);
    transform.rotation.e[1][1] =
        (float)((double)transform.rotation.e[1][1] * 1.5);
    engine->SetInstanceMatrix(m_PrettyMapMesh.m_EngineInstance, &transform);
    engine->UpdateInstance(m_PrettyMapMesh.m_EngineInstance, 0, nullptr);

    // The shapes (the inline ShapeDB.h:0xf2 find, "cmn\shapedb.h").
    m_Shapes.Load("Interface\\NeuroNet\\NavMap\\NewNavMap\\NavMapTextures.ini", DALib::g_Data);
    for (int index = 0; index < 9; ++index)
        m_TerrainShapes[index] = m_Shapes.Find(g_NavMapTerrainShapeNames[index], g_ShapeDBHeaderLower);
    m_WaypathShape = m_Shapes.Find("nav_waypathtexture", g_ShapeDBHeaderLower);
    char name[0x20];
    for (int index = 1; index < 0x11; ++index)
    {
        sprintf(name, "TLRanimated_%.2d", index);
        m_TradeLaneShapes[index - 1] = m_Shapes.Find(name, g_ShapeDBHeaderLower);
    }
}

void CNeuroNetNavMap::InitialShow()
{
    // FUN_00491100.
    if (m_InitialShowDone != 0)
        return;
    m_InitialShowDone = 1;

    LoadMapResources();
    m_PanOffset = {0.0f, 0.0f, 0.0f};

    if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE)
    {
        // The requested system (consumed), else the player's.
        if (g_NavMapRequestedSystem != 0)
        {
            m_CurrentSystem = Universe::GetSystem(g_NavMapRequestedSystem);
            g_NavMapRequestedSystem = 0;
        }
        else
        {
            m_CurrentSystem = Universe::GetSystem(GetPlayerStarSystemIDRetail());
        }
        m_DrawnOnce = 0;
        m_SystemViewPending = 1;

        // The system name, unless there is no system or it is one of the
        // four hidden ones (then ids 0x62a).
        bool nameHidden = m_CurrentSystem == nullptr;
        if (!nameHidden)
        {
            unsigned const id = m_CurrentSystem->GetID();
            for (int index = 0; index < 4; ++index)
            {
                if (m_SkipSystemIDs[index] == id)
                {
                    nameHidden = true;
                    break;
                }
            }
        }
        if (nameHidden)
        {
            m_SystemNameText->SetProperty(TEXT_PROP_SET_IDS, 0x62a, 0);
        }
        else
        {
            GetIDsStringWWithRawFallback((unsigned)m_CurrentSystem->GetStridName(),
                                         g_NNTextScratchB, g_NNTextScratchCapacity);
            CharUpperW(g_NNTextScratchB); // FUN_005b74d9
            m_SystemNameText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
        }
    }
    else
    {
        BuildUniverseItems();
    }

    // The map's four corners.
    for (int axis = 0; axis < 3; ++axis)
    {
        m_MapCorner0[axis] = m_MapOrigin[axis];
        m_MapCorner1[axis] = m_MapOrigin[axis];
    }
    m_MapCorner1[0] = m_MapCorner1[0] + m_MapSize.x;
    m_MapCorner2[0] = m_MapSize.x + m_MapOrigin[0];
    m_MapCorner2[1] = m_MapOrigin[1] + m_MapSize.y;
    m_MapCorner2[2] = m_MapOrigin[2] + m_MapSize.z;
    for (int axis = 0; axis < 3; ++axis)
        m_MapCorner3[axis] = m_MapOrigin[axis];
    m_MapCorner3[1] = m_MapSize.y + m_MapCorner3[1];

    // Everything on the filter row hidden.
    m_UniverseButton->Hide();
    m_LabelButton->Hide();
    m_PhysicalFilter->Hide();
    m_PoliticalFilter->Hide();
    m_PatrolFilter->Hide();
    m_MissionFilter->Hide();
    m_MineableFilter->Hide();
    m_FilterTitle->Hide();
    m_LegendFilter->Hide();
    m_BaseListFilter->Hide();
    m_AllFilter->Hide();
    m_HostileFilter->Hide();
    m_FriendlyFilter->Hide();

    // Tail call through slot 11 (virtual; ButtonMover::Update shares the
    // name, so the Win3D face is named explicitly).
    static_cast<CWin3D*>(this)->Update();
}

// ----------------------------------------------------------------------------------------
// Items
// ----------------------------------------------------------------------------------------

void CNeuroNetNavMap::BuildUniverseItems()
{
    // FUN_004915b0.
    m_SystemScale = 1.0f;
    m_MapExtentX = 112000.0f;
    m_MapExtentZ = 112000.0f;

    for (Universe::ISystem* system = Universe::GetFirstSystem(); system != nullptr;
         system = Universe::GetNextSystem())
    {
        // Kept as a float.
        int const random = rand() * 0x7d0 / 0x8000 + 0xbb8;
        float const randomRadius = (float)random;

        // The [system] pos scaled to the map (1/15 * 200000 - 100000; z
        // is rounded to float after the first product and shifted by 5000).
        Vector const* const pos = system->GetPos();
        float const posX = pos->x;
        float const posY = pos->y;
        float const scaleK = NNFloatBits(0x3d888889); // DAT_005d3d30, 1/15
        float const scaledY = posY * scaleK;
        float const x =
            (float)((double)posX * scaleK * 200000.0f - 100000.0f);
        float const z = (float)(
            (double)scaledY * 200000.0f - 100000.0f + 5000.0f);

        // Id (slot 0), visit (slot 18), ids_info (slot 4), strid (slot 3),
        // in retail's call order.
        unsigned const id = system->GetID();
        unsigned char const visit = system->GetVisit();
        int const idsInfo = system->GetIDsInfo();
        int const stridName = system->GetStridName();
        NavMapItem* const item = AddItem(NAV_MAP_ITEM_SOLAR, OBJ_SUN, x, 0.0f, z, randomRadius, "NAV_star", stridName,
                                          idsInfo, 0, id, visit);

        // The item is used without a null test, as in retail.
        item->system = system;
        item->variant = rand() * 7 / 0x8000;
        int const twinkle = rand() * 0x384 / 0x8000 + 0x64;
        item->pulsePhase = (float)((double)twinkle * 0.001f);
        int const pulse = rand() * 0x64 / 0x8000 + 1;
        item->restSize = randomRadius;
        item->pulseRate = (float)((double)pulse * 0.01f);

        // The visit map's flags for the system join the item's; bit 0
        // shows it (or +0x87e forces every one).
        if (item->id == 0)
            continue;

        unsigned char visitFlags = 0;
        GetPlayerVisitFlagsRetail(item->id, &visitFlags, 0, 0); // FUN_004c4da0
        item->visit = (unsigned char)(item->visit | visitFlags);
        item->shown = (unsigned char)(item->visit & VISIT_SHOWN);
        if (m_DebugShowAll != 0)
            item->shown = 1;
    }

    BuildJumpLinks();
}

NavMapItem* CNeuroNetNavMap::AddItem(int kind, int type, float x, float y, float z, float arg6,
                                     char const* meshName, int stridName, int idsInfo,
                                     float heading, unsigned id, unsigned char visit)
{
    // FUN_00491f90.
    NavMapItem* const item = new NavMapItem();

    item->position = {x, y, z};
    item->type = type;
    item->size = arg6;
    item->kind = kind;
    item->stridName = stridName;
    item->heading = heading;
    item->idsInfo = idsInfo;
    item->id = id;
    item->shown = 1;
    item->system = nullptr;
    item->variant = 0;
    item->ordinal = 0;
    item->restSize = arg6;
    item->visit = visit;

    char path[0x104];
    strcpy(path, g_NavMapSpaceObjectsDir);
    strcat(path, meshName);
    strcat(path, ".3db");

    char fullPath[0x104];
    GetFileSysPath(fullPath, path, DALib::g_Data);
    if (_access(fullPath, 0) == -1)
    {
        delete item;
        return nullptr;
    }

    // The material path goes to FUN_00420f30 (holder +0x0c) on a FindArchetype miss.
    item->mesh.LoadFromPath(path, g_NavMapSpaceObjectsMat, true);

    m_Items.push_back(item);
    return item;
}

// ----------------------------------------------------------------------------------------
// Pending focus (free functions)
// ----------------------------------------------------------------------------------------

void NavMapPostPendingOpen()
{
    // FUN_004a2a80.
    if (g_NavMapRequestedSystem != 0)
        HUDPostCommand(USER_NAV_MAP, 0); // FUN_005763b0(0x63, 0)
}

void NavMapRequestFocus(unsigned id, unsigned char zoneFlag)
{
    // FUN_004a2aa0.
    if (zoneFlag != 0)
    {
        // Every system's zone list (slot 6). Retail copies each 0xc0c record to the stack and
        // reads only the zone pointer from the copy.
        for (Universe::ISystem* system = Universe::GetFirstSystem(); system != nullptr;
             system = Universe::GetNextSystem())
        {
            std::list<Universe::SystemZone> const* const zones = system->GetZones();
            for (std::list<Universe::SystemZone>::const_iterator it = zones->begin();
                 it != zones->end(); ++it)
            {
                Universe::IZone const* const zone = it->zone;
                if (zone->GetID() != id)
                    continue;
                Vector const& pos = zone->GetPos();
                float const x = pos.x;
                float const y = pos.y;
                float const z = pos.z;
                unsigned const systemID = system->GetID();
                g_NavMapRequestedPos = {x, y, z};
                g_NavMapRequestedPosFlag = 1;
                g_NavMapRequestedSystem = systemID;
                return;
            }
        }
        return;
    }

    // A system with that id; else one of its [Object]s by nickname hash.
    for (Universe::ISystem* system = Universe::GetFirstSystem(); system != nullptr;
         system = Universe::GetNextSystem())
    {
        if (system->GetID() == id)
        {
            // Slot 0 called again for the stored id; no position.
            g_NavMapRequestedSystem = system->GetID();
            return;
        }

        // The record's four TStrings emptied (length 0, first char 0).
        Universe::SystemObject object;
        object.nickname.length = 0;
        object.nickname.data[0] = '\0';
        object.reputation.length = 0;
        object.reputation.data[0] = '\0';
        object.nextRing.length = 0;
        object.nextRing.data[0] = '\0';
        object.prevRing.length = 0;
        object.prevRing.data[0] = '\0';
        unsigned const count = (unsigned)system->GetObjectCount();
        for (unsigned index = 0; index < count; ++index)
        {
            if (!system->GetSystemObject(index, &object))
                continue;
            if (CreateID(object.nickname.data) != id)
                continue;
            float const x = object.pos.x;
            float const y = object.pos.y;
            float const z = object.pos.z;
            unsigned const systemID = system->GetID();
            g_NavMapRequestedPos = {x, y, z};
            g_NavMapRequestedPosFlag = 1;
            g_NavMapRequestedSystem = systemID;
            return;
        }
    }
}
