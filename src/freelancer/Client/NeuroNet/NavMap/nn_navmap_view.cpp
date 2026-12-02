// The nav map's view switches and the parts of the frame that follow the view: pan and zoom of
// the map meshes, grid labels, the zoom on a click, the universe and system rebuilds and the
// sliding of the side panels. See nn_navmap.h.
//
// Retail: freelancer.exe, Client\Interface\NeuroNet\NavMap.cpp, class NeuroNetNavMap.

#include "NeuroNet/NavMap/nn_navmap.h"
#include "Core/player_state.h" // GetPlayerStarSystemIDRetail (FUN_004c4830)
#include "DALib.h"                  // DALib::g_Engine
#include "engine/engbase.h"         // IEngine
#include "Interface/ui_sounds.h"           // PlayOrRewindUISoundSlot (FUN_005645c0)
#include "Interface/rich_text_win.h"          // RichTextWin : WinControl
#include "Interface/UIPage/ui_scroll.h"              // CUIScroll : WinControl
#include "Interface/win3d.h"                  // WIN3D_VISIBLE
#include "common_universe.h"
#include "x86math.h"                // Transform

#include <string.h>

namespace
{
    // DAT_005c7f68 -- 1/255 as the float 0x3b808081.
    float const NAV_MAP_INV255 = 0.003921568859368563f;

    // The product is kept in double and rounded to float once.
    float NavMapByteToUnit(unsigned char value)
    {
        return (float)((double)value * NAV_MAP_INV255);
    }

    // The alpha FUN_004963d0 gives a map mesh: ftol(Alpha * 255.0f) (DAT_005c75d8), its low
    // byte, back to a float through DAT_005c7f68.
    float NavMapAlphaByte(float alpha)
    {
        int const whole = (int)((double)alpha * 255.0);
        return NavMapByteToUnit((unsigned char)whole);
    }

    // DAT_005d3e48 -- the zoomed map mesh's scale per unit of zoom (0x3dee23b8, 5/43).
    float const NAV_MAP_ZOOMED_MESH_SCALE = 0.11627906560897827f;
    // DAT_005ca220.
    float const NAV_MAP_FLAT_MESH_SCALE = 1.5f;

    // FUN_0049fbf0's constants: DAT_005d3f48 / DAT_005d3f40 / DAT_005d3f44 the grid's offset
    // from the pan, DAT_005d3168 the label step, DAT_005d3164 / DAT_005d314c the first label,
    // DAT_005d3f3c / DAT_005d3f38 and DAT_005d3f34 / DAT_005d3f30 the frame's edges, the two
    // fixed rows / columns -0.294 / -0.309, and the zoomed scale 8.6.
    float const NAV_MAP_GRID_OFFSET_X = 0.027000000700354576f;   // 0x3cdd2f1b
    float const NAV_MAP_GRID_OFFSET_Y = 0.011500000022351742f;   // 0x3c3c6a7f
    float const NAV_MAP_GRID_OFFSET_NEG_Y = -0.011500000022351742f; // 0xbc3c6a7f
    float const NAV_MAP_GRID_STEP = 0.07000000029802322f;       // 0x3d8f5c29
    float const NAV_MAP_GRID_FIRST_LETTER = 0.27900001406669617f; // 0x3e8ed917
    float const NAV_MAP_GRID_FIRST_NUMBER = 0.25200000405311584f; // 0x3e810625
    float const NAV_MAP_GRID_LETTER_MAX = 0.23000000417232513f;  // 0x3e6b851f
    float const NAV_MAP_GRID_LETTER_MIN = -0.3100000023841858f;  // 0xbe9eb852
    float const NAV_MAP_GRID_NUMBER_MAX = 0.27399998903274536f;  // 0x3e8c49ba
    float const NAV_MAP_GRID_NUMBER_MIN = -0.25699999928474426f; // 0xbe839581
    float const NAV_MAP_GRID_LETTER_ROW = -0.29399999976158142f; // 0xbe96872b
    float const NAV_MAP_GRID_NUMBER_COLUMN = -0.30899998545646667f; // 0xbe9e353f
    float const NAV_MAP_ZOOMED_SCALE = 8.6000003814697266f;     // 0x4109999a

    // FUN_0049f1a0: DAT_005d3f28 (double) -- the zoomed-in distance per unit of m_MapExtentX.
    double const NAV_MAP_ZOOMED_DISTANCE = 0.11627906976744186;
    // 0x3fc00000 -- the zoom's duration.
    float const NAV_MAP_ZOOM_SECONDS = 1.5f;

    // DAT_005d2ed4 / DAT_005d2ed8 -- the two bases Create adds its right-panel offsets to (the
    // same constants as nn_navmap.cpp's; FUN_004a0a70 derives the panels' off-screen x from
    // them).
    float const NAV_MAP_PANEL_BASE_A = -0.434f; // 0xbede353f
    float const NAV_MAP_PANEL_BASE_B = 0.421f;  // 0x3ed78d50

    // One control FUN_004a0a70 slides: off-screen x (the panel base plus an offset, computed
    // in the FPU and stored as a float), on-screen x, and the y both share (z 0).
    struct NavMapSlide
    {
        CWinControl* control;
        float offX;
        float onX;
        float y;
    };

    // The FPU sum FUN_004a0a70 stores as a panel control's off-screen x.
    float NavMapPanelX(float base, double offset)
    {
        return (float)((double)base + offset);
    }
}

// ----------------------------------------------------------------------------------------
// The map meshes and the grid
// ----------------------------------------------------------------------------------------

void CNeuroNetNavMap::SetMapMeshTransform(int view, float alpha)
{
    // FUN_004963d0.
    IEngine* const engine = DALib::g_Engine;
    double const zoom = (double)m_ZoomScale;
    double const panX = (double)m_PanOffset.x * zoom;
    double const panY = (double)m_PanOffset.y * zoom;

    if (view == NAV_MAP_VIEW_SYSTEM_ZOOMED)
    {
        // The zoomed mesh (+0x378), placed at +0x828 plus the scaled pan,
        // its rotation's [0][0] / [1][1] = m_ZoomScale * 5/43 (the rest of the rotation kept).
        float const scale = (float)(zoom * (double)NAV_MAP_ZOOMED_MESH_SCALE);
        Transform xform;
        xform = *engine->GetInstanceTransform(m_ZoomedMapMesh2.m_EngineInstance);
        xform.rotation.e[0][0] = scale;
        xform.rotation.e[1][1] = scale;
        xform.translation.x = (float)((double)m_ZoomedMeshPosition.x + panX);
        xform.translation.y = (float)((double)m_ZoomedMeshPosition.y + panY);
        xform.translation.z = m_ZoomedMeshPosition.z;
        engine->SetInstanceMatrix(m_ZoomedMapMesh2.m_EngineInstance, &xform);

        // White, the alpha through a byte.
        m_ZoomedMapMesh2.m_UserFloats[0] = 1.0f;
        m_ZoomedMapMesh2.m_UserFloats[1] = 1.0f;
        m_ZoomedMapMesh2.m_UserFloats[2] = 1.0f;
        m_ZoomedMapMesh2.m_UserFloats[4] = NavMapAlphaByte(alpha);
        return;
    }

    // The flat mesh (+0x350) at m_MeshPosition plus the scaled pan, scale
    // m_ZoomScale * 1.5.
    float const scale = (float)(zoom * (double)NAV_MAP_FLAT_MESH_SCALE);
    Transform xform;
    xform = *engine->GetInstanceTransform(m_ZoomedMapMesh.m_EngineInstance);
    xform.rotation.e[0][0] = scale;
    xform.rotation.e[1][1] = scale;
    xform.translation.x = (float)((double)m_MeshPosition.x + panX);
    xform.translation.y = (float)((double)m_MeshPosition.y + panY);
    xform.translation.z = m_MeshPosition.z;
    engine->SetInstanceMatrix(m_ZoomedMapMesh.m_EngineInstance, &xform);

    m_ZoomedMapMesh.m_UserFloats[0] = 1.0f;
    m_ZoomedMapMesh.m_UserFloats[1] = 1.0f;
    m_ZoomedMapMesh.m_UserFloats[2] = 1.0f;
    m_ZoomedMapMesh.m_UserFloats[4] = NavMapAlphaByte(alpha);
}

void CNeuroNetNavMap::PlaceGridLabels()
{
    // FUN_0049fbf0. A label's place is From + (To - From) * Ease, each end = (the grid's
    // offset + the label's step) * the end's scale.
    float scaleFrom = 1.0f;
    float scaleTo = 1.0f;
    float ease = 0.0f;
    float fromX = 0.0f;
    float fromY = 0.0f;
    float toX = 0.0f;
    float toY = 0.0f;

    if (m_Transition != 0)
    {
        ease = m_TransitionEase;
        if (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
        {
            // Zooming out of view 2.
            fromX = (float)((double)NAV_MAP_GRID_OFFSET_X -
                                       (double)m_TransitionDelta.x);
            scaleTo = 1.0f;
            fromY = (float)((double)NAV_MAP_GRID_OFFSET_NEG_Y -
                                       (double)m_TransitionDelta.y);
            scaleFrom = NAV_MAP_ZOOMED_SCALE;
        }
        else
        {
            // Zooming in.
            scaleFrom = 1.0f;
            scaleTo = NAV_MAP_ZOOMED_SCALE;
            toX = (float)((double)m_TransitionDelta.x +
                                     (double)NAV_MAP_GRID_OFFSET_X);
            fromX = NAV_MAP_GRID_OFFSET_X;
            fromY = NAV_MAP_GRID_OFFSET_NEG_Y;
            toY = (float)((double)m_TransitionDelta.y -
                                     (double)NAV_MAP_GRID_OFFSET_Y);
        }
    }
    else if (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
    {
        // Zoomed in, following the pan.
        scaleTo = NAV_MAP_ZOOMED_SCALE;
        fromX = (float)((double)m_PanOffset.x +
                                   (double)NAV_MAP_GRID_OFFSET_X);
        fromY = (float)((double)m_PanOffset.y -
                                   (double)NAV_MAP_GRID_OFFSET_Y);
        scaleFrom = NAV_MAP_ZOOMED_SCALE;
    }

    // The letters A..H along the bottom: x87 compares hide one right of 0.23 or left of -0.31
    // (an unordered x stays shown).
    for (int index = 0; index < 8; ++index)
    {
        double const step = (double)index * (double)NAV_MAP_GRID_STEP;
        double const a = (((double)fromX + step) -
                          (double)NAV_MAP_GRID_FIRST_LETTER) *
                         (double)scaleFrom;
        double const b = ((step + (double)toX) -
                          (double)NAV_MAP_GRID_FIRST_LETTER) *
                         (double)scaleTo;
        float const x = (float)((b - a) * (double)ease + a);
        CWinControl* const label = m_GridLetters[index];
        if (x > NAV_MAP_GRID_LETTER_MAX || x < NAV_MAP_GRID_LETTER_MIN)
        {
            label->Hide();
            continue;
        }
        label->Show();
        Vector const pos = {x, NAV_MAP_GRID_LETTER_ROW, 0.0f};
        label->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    }

    // The numbers 1..8 down the left side.
    for (int index = 0; index < 8; ++index)
    {
        double const step = (double)NAV_MAP_GRID_FIRST_NUMBER -
                            (double)index * (double)NAV_MAP_GRID_STEP;
        double const a = ((double)fromY + step) * (double)scaleFrom;
        double const b = (step + (double)toY) * (double)scaleTo;
        float const y = (float)((b - a) * (double)ease + a);
        CWinControl* const label = m_GridNumbers[index];
        if (y > NAV_MAP_GRID_NUMBER_MAX || y < NAV_MAP_GRID_NUMBER_MIN)
        {
            label->Hide();
            continue;
        }
        label->Show();
        Vector const pos = {NAV_MAP_GRID_NUMBER_COLUMN, y, 0.0f};
        label->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    }
}

void CNeuroNetNavMap::ZoomToClick()
{
    // FUN_0049f1a0.
    HideObjectTools(); // FUN_0049f0e0

    // The pan that puts the click at the centre, less the current pan.
    double const halfX = (double)m_MapSize.x * 0.5;
    double const halfY = (double)m_MapSize.y * 0.5;
    m_TransitionDelta.z = 0.0f;
    m_TransitionDelta.x = (float)(
        halfX - (double)m_ClickU * (double)m_MapSize.x);
    m_TransitionDelta.y = (float)(
        halfY - (1.0 - (double)m_ClickV) * (double)m_MapSize.y);
    m_TransitionDelta.x = (float)((double)m_TransitionDelta.x -
                                            (double)m_PanOffset.x);
    m_TransitionDelta.y = (float)((double)m_TransitionDelta.y -
                                            (double)m_PanOffset.y);
    m_TransitionDelta.z = (float)((double)m_TransitionDelta.z -
                                            (double)m_PanOffset.z);

    // A 1.5 s view-2 transition from the current pan; the distance goes
    // from m_MapExtentX / m_ZoomScale to m_MapExtentX * 5/43.
    m_TransitionTime = 0.0f;
    m_TransitionStart.x = m_PanOffset.x;
    m_TransitionStart.y = m_PanOffset.y;
    m_Transition = 1;
    m_TransitionView = NAV_MAP_VIEW_SYSTEM_ZOOMED;
    m_TransitionDuration = NAV_MAP_ZOOM_SECONDS;
    m_TransitionStart.z = m_PanOffset.z;
    double const distance = (double)m_MapExtentX / (double)m_ZoomScale;
    m_TransitionDelta.z = (float)(
        (double)m_MapExtentX * NAV_MAP_ZOOMED_DISTANCE - distance);
    m_ZoomDistance = (float)distance;

    PlayOrRewindUISoundSlot(UI_SOUND_HUD_ZOOM_IN); // FUN_005645c0(6)
}

// ----------------------------------------------------------------------------------------
// View rebuilds
// ----------------------------------------------------------------------------------------

void CNeuroNetNavMap::EnterSystemView()
{
    // FUN_0049e1d0.
    if (g_NavMapFilterMode == NAV_MAP_FILTER_INFO_CARD)
        SetFilterMode(m_FilterModeBeforeInfoCard);
    m_ViewMode = NAV_MAP_VIEW_SYSTEM;
    m_CachedObjectID = 0xffffffff;

    // The jump links, their records freed (FUN_0053e430 / FUN_00516f70).
    while (!m_JumpLinks.empty())
    {
        NavMapJumpLink* const link = m_JumpLinks.front();
        operator delete(link);
        m_JumpLinks.pop_front();
    }

    // Every item (FUN_0048dd40 + operator delete on a non-null one).
    while (!m_Items.empty())
    {
        NavMapItem* const item = m_Items.front();
        if (item != nullptr)
            delete item;
        m_Items.pop_front();
    }

    for (int index = 0; index < 0x63; ++index)
        m_WaypointItems[index] = nullptr;
    for (int index = 0; index < 0x63; ++index)
        m_BestPathItems[index] = nullptr;

    BuildSystemItems(); // FUN_004917c0
    AddPlayerMarker();  // FUN_00491410
    m_UniverseButton->Show();

    // The row hides with no system or one of the four hidden ones.
    unsigned char hidden = 1;
    if (m_CurrentSystem != nullptr)
    {
        unsigned const id = m_CurrentSystem->GetID();
        hidden = 0;
        for (int index = 0; index < 4; ++index)
        {
            if (m_SkipSystemIDs[index] == id)
            {
                hidden = 1;
                break;
            }
        }
    }

    m_LabelButton->SetProperty(WIN_PROP_HIDE, hidden, 0);
    m_PhysicalFilter->SetProperty(WIN_PROP_HIDE, hidden, 0);
    m_PoliticalFilter->SetProperty(WIN_PROP_HIDE, hidden, 0);
    m_PatrolFilter->SetProperty(WIN_PROP_HIDE, hidden, 0);
    m_MineableFilter->SetProperty(WIN_PROP_HIDE, hidden, 0);

    // The mission filter needs mission zones (a null vector counts as
    // none).
    unsigned const noMission = (m_MissionZoneIDs.empty() || hidden != 0) ? 1u : 0u;
    m_MissionFilter->SetProperty(WIN_PROP_HIDE, noMission, 0);

    // The political sub-filters only in modes 1 / 2.
    if (g_NavMapFilterMode == NAV_MAP_FILTER_POLITICAL || g_NavMapFilterMode == NAV_MAP_FILTER_PATROL)
    {
        m_AllFilter->SetProperty(WIN_PROP_HIDE, hidden, 0);
        m_HostileFilter->SetProperty(WIN_PROP_HIDE, hidden, 0);
        m_FriendlyFilter->SetProperty(WIN_PROP_HIDE, hidden, 0);
    }
    else
    {
        m_AllFilter->Hide();
        m_HostileFilter->Hide();
        m_FriendlyFilter->Hide();
    }

    m_FilterTitle->SetProperty(WIN_PROP_HIDE, hidden, 0);
    m_LegendFilter->SetProperty(WIN_PROP_HIDE, hidden, 0);
    m_BaseListFilter->SetProperty(WIN_PROP_HIDE, hidden, 0);
    for (int index = 0; index < 4; ++index)
        m_FactionLabels[index]->Hide();

    // No pan, the flat mesh at full alpha, the items and the grid placed,
    // then every grid label shown.
    m_PanOffset = {0.0f, 0.0f, 0.0f};
    SetMapMeshTransform(m_ViewMode, 1.0f); // FUN_004963d0
    PlaceItems();                        // FUN_00496600
    PlaceGridLabels();                   // FUN_0049fbf0
    for (int index = 0; index < 8; ++index)
        m_GridLetters[index]->Show();
    for (int index = 0; index < 8; ++index)
        m_GridNumbers[index]->Show();
}

void CNeuroNetNavMap::EnterUniverseView()
{
    // FUN_0049e550.
    m_ViewMode = NAV_MAP_VIEW_UNIVERSE;
    if (g_NavMapFilterMode == NAV_MAP_FILTER_LEGEND || g_NavMapFilterMode == NAV_MAP_FILTER_BASE_LIST)
        SetFilterMode(NAV_MAP_FILTER_PHYSICAL);
    else if (g_NavMapFilterMode == NAV_MAP_FILTER_INFO_CARD)
        SetFilterMode(m_FilterModeBeforeInfoCard);

    // The jump links (records freed) and the items.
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
        m_WaypointItems[index] = nullptr;
    for (int index = 0; index < 0x63; ++index)
        m_BestPathItems[index] = nullptr;

    BuildUniverseItems(); // FUN_004915b0
    AddPlayerMarker();    // FUN_00491410

    // The player marker onto the player's system's star (no null test of
    // m_PlayerItem or of the star's system, as in retail).
    unsigned const playerSystem = GetPlayerStarSystemIDRetail();
    for (std::list<NavMapItem*>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
    {
        NavMapItem* const item = *it;
        if (item->kind != NAV_MAP_ITEM_SOLAR)
            continue;
        if (item->system->GetID() != playerSystem)
            continue;
        m_PlayerItem->position = item->position;
        break;
    }

    // The filter row hidden, the faction labels shown.
    m_LabelButton->Hide();
    m_UniverseButton->Hide();
    m_PhysicalFilter->Hide();
    m_PoliticalFilter->Hide();
    m_PatrolFilter->Hide();
    m_MissionFilter->Hide();
    m_MineableFilter->Hide();
    m_LegendFilter->Hide();
    m_BaseListFilter->Hide();
    m_AllFilter->Hide();
    m_HostileFilter->Hide();
    m_FriendlyFilter->Hide();
    m_FilterTitle->Hide();
    for (int index = 0; index < 4; ++index)
        m_FactionLabels[index]->Show();

    // No pan, the items placed, the grid hidden, the title "Universe"
    // (ids 0x505).
    m_PanOffset = {0.0f, 0.0f, 0.0f};
    PlaceItems(); // FUN_00496600
    for (int index = 0; index < 8; ++index)
        m_GridLetters[index]->Hide();
    for (int index = 0; index < 8; ++index)
        m_GridNumbers[index]->Hide();
    m_SystemNameText->SetProperty(TEXT_PROP_SET_IDS, 0x505, 0);
}

// ----------------------------------------------------------------------------------------
// Side panels
// ----------------------------------------------------------------------------------------

void CNeuroNetNavMap::SyncSidePanels()
{
    // FUN_004a1620 -- not while a slide runs.
    if (CButtonMover::IsActive()) // FUN_0055e280
        return;

    // The eight waypoint / abort controls, scanned up to the first null.
    CWinControl* const controls[9] = {m_ClearAllWaypointsButton, m_ClearAllWaypointsText,
                                     m_AbortMissionButton,      m_AbortMissionText,
                                     m_AbortYesButton,          m_AbortYesText,
                                     m_AbortNoButton,           m_AbortNoText,
                                     nullptr};
    unsigned char anyShown = 0;
    for (int index = 0; controls[index] != nullptr; ++index)
    {
        if ((controls[index]->m_Flags & WIN3D_VISIBLE) != 0)
        {
            anyShown = 1;
            break;
        }
    }

    // The objective rows (each null-tested), then the info text (not).
    if (anyShown == 0)
    {
        for (int index = 0; index < 3; ++index)
        {
            CWinControl* const objective = m_MissionObjective[index];
            if (objective != nullptr && (objective->m_Flags & WIN3D_VISIBLE) != 0)
            {
                anyShown = 1;
                break;
            }
            CWinControl* const text = m_ObjectiveText[index];
            if (text != nullptr && (text->m_Flags & WIN3D_VISIBLE) != 0)
            {
                anyShown = 1;
                break;
            }
        }
    }
    if (anyShown == 0 && (m_InfoText->m_Flags & WIN3D_VISIBLE) != 0)
        anyShown = 1;

    if (anyShown != m_SidePanelsOpen)
        SlideSidePanels(anyShown); // FUN_004a0a70
}

void CNeuroNetNavMap::SlideSidePanels(unsigned char open)
{
    // FUN_004a0a70.
    if (open == m_SidePanelsOpen)
        return;
    PlayOrRewindUISoundSlot(UI_SOUND_NAV_MAP_EXPAND);         // FUN_005645c0(5)
    CButtonMover::Start(0.4f);           // FUN_0055e120(0.4)
    m_SidePanelsOpen = open;

    // The two side windows (z -0.22). Opening, the
    // left one comes in from 1.045 to 0.657 and the right one goes out from 0.19 to 0.585;
    // closing reverses both.
    Vector const leftOut = {1.045f, -0.23f, -0.22f};
    Vector const leftIn = {0.657f, -0.23f, -0.22f};
    Vector const rightIn = {0.19f, -0.23f, -0.22f};
    Vector const rightOut = {0.585f, -0.23f, -0.22f};
    if (open != 0)
    {
        CButtonMover::AddButton(m_LeftWindow, &leftOut, &leftIn);
        CButtonMover::AddButton(m_RightWindow, &rightIn, &rightOut);
    }
    else
    {
        CButtonMover::AddButton(m_LeftWindow, &leftIn, &leftOut);
        CButtonMover::AddButton(m_RightWindow, &rightOut, &rightIn);
    }

    // Every panel control, in this
    // order, between its off-screen x (a panel base plus an offset, rounded to a float) and its
    // place; opening moves it in, closing out.
    // The offsets are the float constants FSUB / FADD read: DAT_005d33dc, DAT_005d33b8,
    // DAT_005d3410, DAT_005d2ac0, DAT_005d3398, DAT_005d3378, DAT_005d335c, DAT_005d3340,
    // DAT_005d3328, DAT_005d3310, DAT_005d32ac, DAT_005d3260, DAT_005d323c.
    // The on-screen places are MOV immediates; six of them are one ulp away from the nearest
    // float to their decimal (0x3ea76c8c, 0x3efe76c8, 0x3eba5e36, 0x3eb22d0f, 0x3e808313,
    // 0xbc9ba5e4), so those are spelled with their exact value.
    NavMapSlide const slides[17] = {
        {m_ClearAllWaypointsButton, NavMapPanelX(NAV_MAP_PANEL_BASE_B, -(double)0.516f),
         -0.516f, -0.237f},
        {m_ClearAllWaypointsText, NavMapPanelX(NAV_MAP_PANEL_BASE_B, -(double)0.659f),
         -0.659f, -0.209f},
        {m_InfoText, NavMapPanelX(NAV_MAP_PANEL_BASE_A, (double)0.93f), 0.897f, -0.06f},
        {m_InfoTitle, NavMapPanelX(NAV_MAP_PANEL_BASE_A, (double)0.36f),
         0.3270000219345093f, 0.256f},
        {m_AbortMissionButton, NavMapPanelX(NAV_MAP_PANEL_BASE_A, (double)0.53f),
         0.49699997901916504f, -0.23f},
        {m_AbortMissionText, NavMapPanelX(NAV_MAP_PANEL_BASE_A, (double)0.397f),
         0.36400002241134644f, -0.206f},
        {m_AbortYesButton, NavMapPanelX(NAV_MAP_PANEL_BASE_A, (double)0.447f), 0.414f,
         -0.23f},
        {m_AbortYesText, NavMapPanelX(NAV_MAP_PANEL_BASE_A, (double)0.381f),
         0.34800001978874207f, -0.206f},
        {m_AbortNoButton, NavMapPanelX(NAV_MAP_PANEL_BASE_A, (double)0.617f), 0.584f,
         -0.23f},
        {m_AbortNoText, NavMapPanelX(NAV_MAP_PANEL_BASE_A, (double)0.55f), 0.517f,
         -0.206f},
        {m_MissionObjective[0], NavMapPanelX(NAV_MAP_PANEL_BASE_B, -(double)0.547f),
         -0.517f, 0.181f},
        {m_MissionObjective[1], NavMapPanelX(NAV_MAP_PANEL_BASE_B, -(double)0.547f),
         -0.517f, 0.046f},
        {m_MissionObjective[2], NavMapPanelX(NAV_MAP_PANEL_BASE_B, -(double)0.547f),
         -0.517f, -0.089f},
        {m_ObjectiveScroll, NavMapPanelX(NAV_MAP_PANEL_BASE_B, (double)0.3261f), 0.3261f,
         -0.058f},
        {m_ObjectiveText[0], NavMapPanelX(NAV_MAP_PANEL_BASE_B, -(double)0.686f),
         -0.656f, 0.2510000169277191f},
        {m_ObjectiveText[1], NavMapPanelX(NAV_MAP_PANEL_BASE_B, -(double)0.686f),
         -0.656f, 0.116f},
        {m_ObjectiveText[2], NavMapPanelX(NAV_MAP_PANEL_BASE_B, -(double)0.686f),
         -0.656f, -0.01900000125169754f},
    };

    for (int index = 0; index < 17; ++index)
    {
        NavMapSlide const& slide = slides[index];
        Vector const off = {slide.offX, slide.y, 0.0f};
        Vector const on = {slide.onX, slide.y, 0.0f};
        if (open != 0)
            CButtonMover::AddButton(slide.control, &off, &on);
        else
            CButtonMover::AddButton(slide.control, &on, &off);
    }
}
