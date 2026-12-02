// The nav map's input: slot 19 MouseEvent, slot 42 SetProperty and the helpers only they reach
// (the object tools, the info card, the abort prompt, the known-bases list). See nn_navmap.h.
//
// Retail: freelancer.exe, Client\Interface\NeuroNet\NavMap.cpp, class NeuroNetNavMap.

#include "NeuroNet/NavMap/nn_navmap.h"
#include "NeuroNet/Chat/chat_init.h"                 // TEXT_STYLE_BODY / TEXT_STYLE_CARD_TITLE
#include "NeuroNet/Missions/best_path.h"               // g_BestPaths (DAT_00672950), BestPathGetFirst / HasText
#include "Core/player_state.h"  // GetPlayerStarSystemIDRetail, GetPlayerVisitFlagsRetail
#include "NeuroNet/Economy/commodity_by_base.h"       // IsCommodityByBaseListedName (FUN_004a2310)
#include "GameFlow/gameflow.h"                // RequestMissionBriefingContinue (FUN_0043d580)
#include "Interface/event_handler.h"    // SpaceCommand, SpaceSendCommand (FUN_0054bcb0)
#include "Space/HUD/hud_waypoint.h"            // HUDWaypointSelectPlayerWaypoint / BestPath
#include "Common/Fonts/ids_rdl.h"                 // AppendTextMaybeXMLRdl (FUN_0057e2c0), LoadIDsIntoRdl
#include "Common/Fonts/ids_strings.h"             // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "NeuroNet/Economy/infocard_map.h"            // InfocardMapFind (FUN_00458890)
#include "NeuroNet/nn_help.h"                 // NNHelpAppendBaseGoods (FUN_00476080)
#include "Common/mouse.h"           // GetClientSoftwareCursor (DAT_00616840 / DAT_00616844)
#include "Network/login_mgr.h"               // g_Server (DAT_0067ecd0)
#include "Interface/ui_sounds.h"            // PlayOrRewindUISoundSlot (FUN_005645c0)
#include "Common/misc_util.h"               // FmtStrSprintf (FUN_0041c970)
#include "NeuroNet/Economy/nn_inventory.h"            // IsPlayerDockedRetail (FUN_004c4810)
#include "NeuroNet/nn_modal.h"                // NNMainButtonOnModalOpen (FUN_0045a460)
#include "NeuroNet/Missions/nn_story_star.h"           // StoryStarReset (FUN_004b9bb0)
#include "NeuroNet/Controls/nn_text_scratch.h"         // DAT_0066dc60 / DAT_0066fc60 / DAT_006119f8
#include "NeuroNet/Controls/nn_tooltip.h"              // NNToolTipHideGlobal (FUN_004be390)
#include "Space/player_behavior.h"         // GetPlayerObjRW (FUN_0054baf0)
#include "Space/player_spawn.h"            // the player's waypoints, RequestBestPathRetail
#include "Interface/rich_text_win.h"
#include "Interface/UIPage/ui_scroll.h"
#include "common_cobject.h"          // CObject::beam_object
#include "common_iface.h"            // IObjRW, IObjInspectImpl
#include "common_id.h"               // CreateID
#include "common_misc.h"             // SUBOBJ_ID_NONE
#include "server_pub.h"           // IServer
#include "common_text.h"             // FmtStr, RenderDisplayList, StyleNode
#include "common_universe.h"
#include "dacom.h"                   // FDUMP

#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>                 // CharUpperW (FUN_005b74d9)

namespace
{
    // DAT_005d3dc8 (double) -- the map plane's depth in front of the camera (the same constant
    // FUN_00492410 uses; nn_navmap_update.cpp).
    double const NAV_MAP_PLANE_DEPTH = -0.55;
    // DAT_005d2edc -- a view switch's transition time.
    float const NAV_MAP_VIEW_SWITCH_SECONDS = 0.4f;
    // 0x3fc00000 -- a zoom-out's transition time.
    float const NAV_MAP_ZOOM_OUT_SECONDS = 1.5f;
    // DAT_005d3f18 -- the object tools' spacing around the cursor (FUN_0049ea50).
    float const NAV_MAP_TOOL_SPACING = 0.038f;
    // DAT_005d3f20 / DAT_005d3f1c -- FUN_0049ea50 opens no tools right of U 0.81 and above
    // V -0.0133 in filter modes 1 / 2.
    float const NAV_MAP_TOOLS_LEGEND_U = 0.81f;
    float const NAV_MAP_TOOLS_LEGEND_V = -0.0133f;
    // DAT_005d3f14 -- the smallest scaled marker size (System view) the select tool accepts.
    float const NAV_MAP_SELECT_MIN_SIZE = 700.0f;

    // Not a retail function: the tail SetProperty's waypoint buttons share (LAB_00493aad and
    // an inlined copy) -- "clear all" hidden while there is no waypoint or the
    // objectives follow the best path, then the objectives and the jump links again.
    void RefreshWaypointButtons(CNeuroNetNavMap& map)
    {
        uintptr_t hide = GetPlayerWaypointCountRetail() == 0 ? 1 : 0; // FUN_004c4690
        if (map.m_BestPathObjectives != 0)
            hide = 1;
        map.m_ClearAllWaypointsButton->SetProperty(WIN_PROP_HIDE, hide, 0);
        map.m_ClearAllWaypointsText->SetProperty(WIN_PROP_HIDE, hide, 0);
        map.RefreshObjectives(); // FUN_0049f7a0
        map.BuildJumpLinks();    // FUN_004975a0
    }

    // Not a retail function: the item half of the info request SetProperty and MouseEvent
    // inline -- refresh the item's visit
    // bits and shown flag from the visit map, then its card.
    void ShowItemInfoCard(CNeuroNetNavMap& map, NavMapItem* item)
    {
        if (item->id != 0)
        {
            unsigned char flags = 0;
            GetPlayerVisitFlagsRetail(item->id, &flags, 0, 0); // FUN_004c4da0
            item->visit = (unsigned char)(item->visit | flags);
            item->shown = (unsigned char)(item->visit & VISIT_SHOWN);
            if (map.m_DebugShowAll != 0)
                item->shown = 1;
        }
        int const idsName = item->stridName;
        int const idsInfo = item->idsInfo;
        unsigned char visit = 0;
        GetPlayerVisitFlagsRetail(item->id, &visit, 0, 0);
        visit = (unsigned char)(visit | item->visit);
        map.ShowInfoCard(idsName, idsInfo, visit, map.ObjectBaseID(item->id)); // FUN_004978c0
    }

    // Not a retail function: the zone half --
    // the named-info zone at the last click (m_ClickMapPos, unscaled), its card; false when none.
    bool ShowZoneInfoCard(CNeuroNetNavMap& map)
    {
        double const invScale = 1.0 / (double)map.m_SystemScale;
        Vector pos;
        pos.x = (float)(invScale * (double)map.m_ClickMapPos.x);
        pos.y = (float)(invScale * (double)map.m_ClickMapPos.y);
        pos.z = (float)(invScale * (double)map.m_ClickMapPos.z);
        Universe::IZone const* const zone =
            NavMapZoneAt(map.m_CurrentSystem, &pos.x, 0, 1, map.m_DebugShowAll); // FUN_004a1b50
        if (zone == nullptr)
            return false;
        unsigned char visit = 0;
        GetPlayerVisitFlagsRetail(zone->GetID(), &visit, 1, 0);
        visit = (unsigned char)(visit | zone->GetVisit());
        // The arguments are built right to left: 0, the visit bits, slot 0x88 (ids_info), then
        // slot 0x84 (ids_name).
        int const idsInfo = zone->GetIDsInfo();
        int const idsName = zone->GetName();
        map.ShowInfoCard(idsName, idsInfo, visit, 0);
        return true;
    }
}

// ----------------------------------------------------------------------------------------
// Slot 42 -- the children's notifications
// ----------------------------------------------------------------------------------------

intptr_t CNeuroNetNavMap::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_00493680. 0x26 click,
    // 0x2c / 0x2d hover, 0x3e scroll; everything else returns 0 -- without WinControl's body.
    if (msg == WIN_NOTIFY_HIGHLIGHT || msg == WIN_NOTIFY_UNHIGHLIGHT)
    {
        // Only the objective rows.
        for (int row = 0; row < 3; ++row)
        {
            if (a != reinterpret_cast<uintptr_t>(m_MissionObjective[row]))
                continue;
            if (msg == WIN_NOTIFY_HIGHLIGHT)
                m_HoveredObjective = row;
            else if (m_HoveredObjective == row)
                m_HoveredObjective = -1;
            return 0;
        }
        return 0;
    }
    if (msg == WIN_NOTIFY_SCROLL_VALUE)
    {
        // The two scroll bars; any other sender is a click.
        if (a == reinterpret_cast<uintptr_t>(m_ObjectiveScroll))
        {
            m_ObjectiveFirstRow = (int)b;
            RefreshObjectives(); // FUN_0049f7a0
            return 1;
        }
        if (a == reinterpret_cast<uintptr_t>(m_BaseListScroll))
        {
            m_BaseListFirstRow = (int)b;
            RefreshBaseList(); // FUN_004a2930
            return 1;
        }
    }
    else if (msg != WIN_NOTIFY_CLICK)
    {
        return 0;
    }

    // 0x26: nothing while the side panels slide (FUN_0055e280 on +0x330).
    if (CButtonMover::IsActive())
        return 0;

    // The universe button starts a view switch unless one runs.
    if (a == reinterpret_cast<uintptr_t>(m_UniverseButton))
    {
        if (m_Transition != 0)
            return 0;
        m_ViewSwitch = 1;
        m_Transition = 1;
        m_TransitionView = NAV_MAP_VIEW_UNIVERSE;
        m_TransitionTime = 0.0f;
        m_TransitionDuration = NAV_MAP_VIEW_SWITCH_SECONDS;
        PlayOrRewindUISoundSlot(UI_SOUND_NAV_MAP_FADE);
        return 0;
    }
    if (a == reinterpret_cast<uintptr_t>(m_AbortMissionButton))
    {
        AskAbortMission(); // FUN_0049f2e0
        return 0;
    }
    if (a == reinterpret_cast<uintptr_t>(m_AbortYesButton))
    {
        ConfirmAbortMission(); // FUN_0049f540
        return 0;
    }
    if (a == reinterpret_cast<uintptr_t>(m_AbortNoButton))
    {
        m_AbortYesButton->Hide();
        m_AbortYesText->Hide();
        m_AbortNoButton->Hide();
        m_AbortNoText->Hide();
        RefreshMissionInfo(); // FUN_0049a580
        return 0;
    }
    if (a == reinterpret_cast<uintptr_t>(m_CloseInfocardButton))
    {
        SetFilterMode(m_FilterModeBeforeInfoCard); // FUN_004a0220
        return 0;
    }
    if (a == reinterpret_cast<uintptr_t>(m_LabelButton))
    {
        g_NavMapShowLabels = g_NavMapShowLabels == 0 ? 1 : 0;
        m_LabelButton->SetProperty(WIN_PROP_LIT, g_NavMapShowLabels, 0);
        return 0;
    }
    if (a == reinterpret_cast<uintptr_t>(m_InfoButton))
    {
        // The item at the click (waypoint markers skipped), else the
        // zone there.
        NavMapItem* const item = ItemAt(&m_ClickMapPos, 1); // FUN_00496d40
        if (item != nullptr)
        {
            ShowItemInfoCard(*this, item);
            return 1;
        }
        ShowZoneInfoCard(*this);
        return 1;
    }
    if (a == reinterpret_cast<uintptr_t>(m_SetWaypointButton))
    {
        // Nothing while the best path shows its text; else a
        // waypoint at the clicked item (not a waypoint marker) or point.
        if (BestPathHasText()) // FUN_004c58e0
            return 1;
        NavMapItem* const item = ItemAt(&m_ClickMapPos, 0);
        if (item != nullptr && item->kind != NAV_MAP_ITEM_WAYPOINT && item->kind != NAV_MAP_ITEM_BEST_PATH)
        {
            m_ClickMapPos = item->position;
        }
        double const invScale = 1.0 / (double)m_SystemScale;
        Vector pos;
        pos.x = (float)((double)m_ClickMapPos.x * invScale);
        pos.y = (float)((double)m_ClickMapPos.y * invScale);
        pos.z = (float)((double)m_ClickMapPos.z * invScale);
        AddPlayerWaypointRetail(pos, m_CurrentSystem->GetID(), 0); // FUN_004c4780
        PlayOrRewindUISoundSlot(UI_SOUND_HUD_WAYPOINT);
        HideObjectTools(); // FUN_0049f0e0
        if (m_BestPathObjectives != 0)
        {
            m_BestPathObjectives = 0;
            m_ObjectiveFirstRow = 0;
        }
        RefreshWaypointButtons(*this);
        return 1;
    }
    if (a == reinterpret_cast<uintptr_t>(m_BestPathButton))
    {
        // Ask the server for a route from the player (in its own
        // system's scale) to the clicked item (its id as the tag) or point.
        NavMapItem* const item = ItemAt(&m_ClickMapPos, 0);
        unsigned targetID = 0;
        if (item != nullptr && item->kind != NAV_MAP_ITEM_WAYPOINT && item->kind != NAV_MAP_ITEM_BEST_PATH)
        {
            m_ClickMapPos = item->position;
            targetID = item->id;
        }
        float const savedScale = m_SystemScale;
        m_SystemScale = 1.0f;
        Universe::ISystem const* const playerSystem =
            Universe::GetSystem(GetPlayerStarSystemIDRetail()); // FUN_004c4830
        if (playerSystem != nullptr)
            m_SystemScale = playerSystem->GetNavMapScale();
        float const playerScale = m_SystemScale;
        Vector playerPos;
        float playerHeading = 0.0f;
        PlayerMapPosition(&playerPos, &playerHeading); // FUN_00491be0
        double const invSaved = 1.0 / (double)savedScale;
        m_SystemScale = savedScale;
        Vector to;
        to.x = (float)(invSaved * (double)m_ClickMapPos.x);
        to.y = (float)(invSaved * (double)m_ClickMapPos.y);
        to.z = (float)(invSaved * (double)m_ClickMapPos.z);
        double const invPlayer = 1.0 / (double)playerScale;
        Vector from;
        from.x = (float)((double)playerPos.x * invPlayer);
        from.y = (float)((double)playerPos.y * invPlayer);
        from.z = (float)((double)playerPos.z * invPlayer);
        RequestBestPathRetail(from, to, targetID, m_CurrentSystem->GetID()); // FUN_004c4eb0
        PlayOrRewindUISoundSlot(UI_SOUND_HUD_WAYPOINT);
        HideObjectTools();
        RefreshWaypointButtons(*this);
        return 1;
    }
    if (a == reinterpret_cast<uintptr_t>(m_ClearWaypointButton))
    {
        // Remove the clicked waypoint marker's waypoint.
        NavMapItem* const item = ItemAt(&m_ClickMapPos, 0);
        if (item != nullptr && item->kind == NAV_MAP_ITEM_WAYPOINT)
        {
            int const count = GetPlayerWaypointCountRetail();
            for (int index = 0; index < count; ++index)
            {
                if (m_WaypointItems[index] != item)
                    continue;
                if (index <= m_ObjectiveFirstRow)
                    m_ObjectiveFirstRow = 0;
                RemovePlayerWaypointRetail(index); // FUN_004c46e0
                PlayOrRewindUISoundSlot(UI_SOUND_HUD_WAYPOINT);
                break;
            }
        }
        HideObjectTools();
        if (GetPlayerWaypointCountRetail() == 0)
            m_BestPathObjectives = 1;
        RefreshWaypointButtons(*this);
        return 1;
    }
    if (a == reinterpret_cast<uintptr_t>(m_ClearAllWaypointsButton))
    {
        m_BestPathObjectives = 1;
        ResetPlayerWaypointsRetail(); // FUN_004c46c0
        RefreshWaypointButtons(*this);
        return 0;
    }
    if (a == reinterpret_cast<uintptr_t>(m_CloseButton))
    {
        NNMainButtonOnModalOpen(); // FUN_0045a460
        return 1;
    }
    if (a == reinterpret_cast<uintptr_t>(m_ContinueButton))
    {
        RequestMissionBriefingContinue(); // FUN_0043d580
        ProcessMessage(WIN_MSG_HIDE, 0, 0);
        return 1;
    }
    if (a == reinterpret_cast<uintptr_t>(m_ShipButton))
    {
        // The player's system, not null-tested.
        m_PendingSystem = Universe::GetSystem(GetPlayerStarSystemIDRetail());
        return 0;
    }
    if (a == reinterpret_cast<uintptr_t>(m_BaseListFilter))
    {
        BuildBaseList();   // FUN_004a2370
        RefreshBaseList(); // FUN_004a2930
        SetFilterMode(NAV_MAP_FILTER_BASE_LIST);
        return 0;
    }
    if (a == reinterpret_cast<uintptr_t>(m_LegendFilter))
    {
        SetFilterMode(NAV_MAP_FILTER_LEGEND);
        return 0;
    }
    if (a == reinterpret_cast<uintptr_t>(m_PhysicalFilter))
    {
        SetFilterMode(NAV_MAP_FILTER_PHYSICAL);
        return 0;
    }
    if (a == reinterpret_cast<uintptr_t>(m_PoliticalFilter))
    {
        SetFilterMode(NAV_MAP_FILTER_POLITICAL);
        return 0;
    }
    if (a == reinterpret_cast<uintptr_t>(m_PatrolFilter))
    {
        SetFilterMode(NAV_MAP_FILTER_PATROL);
        return 0;
    }
    if (a == reinterpret_cast<uintptr_t>(m_MissionFilter))
    {
        SetFilterMode(NAV_MAP_FILTER_MISSION);
        return 0;
    }
    if (a == reinterpret_cast<uintptr_t>(m_AllFilter) ||
        a == reinterpret_cast<uintptr_t>(m_HostileFilter) ||
        a == reinterpret_cast<uintptr_t>(m_FriendlyFilter))
    {
        // The zone filter, then the three check boxes (the first set
        // from the case, the other two re-read from DAT_006720a4).
        uintptr_t all = 0;
        if (a == reinterpret_cast<uintptr_t>(m_AllFilter))
        {
            g_NavMapZoneFilter = NAV_MAP_ZONE_FILTER_ALL;
            all = 1;
        }
        else if (a == reinterpret_cast<uintptr_t>(m_HostileFilter))
        {
            g_NavMapZoneFilter = NAV_MAP_ZONE_FILTER_HOSTILE;
        }
        else
        {
            g_NavMapZoneFilter = NAV_MAP_ZONE_FILTER_FRIENDLY;
        }
        m_AllFilter->SetProperty(WIN_PROP_LIT, all, 0);
        m_HostileFilter->SetProperty(WIN_PROP_LIT, g_NavMapZoneFilter == NAV_MAP_ZONE_FILTER_HOSTILE ? 1 : 0, 0);
        m_FriendlyFilter->SetProperty(WIN_PROP_LIT, g_NavMapZoneFilter == NAV_MAP_ZONE_FILTER_FRIENDLY ? 1 : 0, 0);
        return 0;
    }
    if (a == reinterpret_cast<uintptr_t>(m_MineableFilter))
    {
        SetFilterMode(NAV_MAP_FILTER_MINEABLE);
        return 0;
    }
    if (a == reinterpret_cast<uintptr_t>(m_SelectObjectButton))
    {
        // In a system view, target the clicked object (command 0x1c),
        // or select the first waypoint / best-path stop as the HUD waypoint.
        HideObjectTools();
        if (m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED)
            return 0;
        NavMapItem* const item = ItemAt(&m_ClickMapPos, 0);
        if (item == nullptr)
            return 0;
        if (item->kind == NAV_MAP_ITEM_WAYPOINT)
        {
            if (item->variant == 1)
                HUDWaypointSelectPlayerWaypoint(0); // FUN_004ceeb0
            return 1;
        }
        if (item->kind == NAV_MAP_ITEM_BEST_PATH)
        {
            if (item->variant == 1)
                HUDWaypointSelectBestPath(0); // FUN_004cef30
            return 1;
        }
        SpaceCommand command;
        memset(&command, 0, sizeof(command));
        command.id = USER_SET_TARGET;
        command.objectID = item->id;
        command.subObjectID = SUBOBJ_ID_NONE;
        command.byte26 = 1;
        SpaceSendCommand(&command); // FUN_0054bcb0
        return 1;
    }
    if (a == reinterpret_cast<uintptr_t>(m_JumpGateButton))
    {
        // In a system view, open the system the clicked item leads to
        // (a star's own, a waypoint's target object's, or the star under a best-path stop).
        HideObjectTools();
        if (m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED)
            return 0;
        NavMapItem* const item = ItemAt(&m_ClickMapPos, 0);
        if (item == nullptr)
            return 0;
        if (item->kind == NAV_MAP_ITEM_SOLAR && item->system != nullptr)
        {
            m_PendingSystem = item->system;
            return 1;
        }
        if (item->kind == NAV_MAP_ITEM_WAYPOINT)
        {
            PlayerWaypointRecord const* const record =
                GetPlayerWaypointRetail(item->ordinal - 1); // FUN_004c46a0
            if (record != nullptr && record->objectID != 0)
            {
                for (std::list<NavMapItem*>::iterator it = m_Items.begin(); it != m_Items.end();
                     ++it)
                {
                    NavMapItem* const target = *it;
                    if (target->shown == 0 || target->id != record->objectID)
                        continue;
                    // Found -- 1 whether or not it has a system.
                    if (target->system != nullptr)
                        m_PendingSystem = target->system;
                    return 1;
                }
            }
        }
        if (item->kind != NAV_MAP_ITEM_BEST_PATH)
            return 0;
        NavMapItem* const under = ItemAt(&m_ClickMapPos, 1);
        if (under == nullptr || under->kind != NAV_MAP_ITEM_SOLAR || under->system == nullptr)
            return 0;
        m_PendingSystem = under->system;
        return 1;
    }
    if (a == reinterpret_cast<uintptr_t>(m_InZoomButton) ||
        a == reinterpret_cast<uintptr_t>(m_OutZoomButton))
    {
        // LAB_004943e1: both zoom buttons, by the view.
        HideObjectTools();
        if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
        {
            // Into the clicked star's system.
            NavMapItem* const item = ItemAt(&m_ClickMapPos, 0);
            if (item == nullptr || (item->kind != NAV_MAP_ITEM_SOLAR && item->kind != 1))
                return 1;
            m_CurrentSystem = item->system;
            m_ViewSwitch = 1;
            m_Transition = 1;
            m_TransitionView = NAV_MAP_VIEW_SYSTEM;
            m_TransitionTime = 0.0f;
            m_TransitionDuration = NAV_MAP_VIEW_SWITCH_SECONDS;
            PlayOrRewindUISoundSlot(UI_SOUND_NAV_MAP_FADE);
            return 1;
        }
        if (m_ViewMode == NAV_MAP_VIEW_SYSTEM)
        {
            ZoomToClick(); // FUN_0049f1a0
            return 1;
        }
        if (m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED || m_Dragging != 0)
            return 1;

        // Zoomed in -- back out to the whole system over 1.5 s. Retail first stores
        // m_TransitionDelta z as -m_PanOffset z and then overwrites it.
        HideObjectTools();
        double const distance = (double)m_MapExtentX / (double)m_ZoomScale;
        m_TransitionStart = m_PanOffset;
        m_ZoomDistance = (float)distance;
        m_TransitionDelta.x = -m_PanOffset.x;
        m_TransitionDelta.y = -m_PanOffset.y;
        m_TransitionDelta.z = -m_PanOffset.z;
        m_Transition = 1;
        m_TransitionDelta.z = (float)((double)m_MapExtentX - distance);
        m_TransitionView = NAV_MAP_VIEW_SYSTEM;
        m_TransitionTime = 0.0f;
        m_TransitionDuration = NAV_MAP_ZOOM_OUT_SECONDS;
        NNToolTipHideGlobal(); // FUN_004be390
        PlayOrRewindUISoundSlot(UI_SOUND_HUD_ZOOM_OUT);
        return 1;
    }
    if (a == reinterpret_cast<uintptr_t>(m_BaseTitleText) ||
        a == reinterpret_cast<uintptr_t>(m_SystemTitleText))
    {
        // Sort by the clicked column.
        SortBaseList(a == reinterpret_cast<uintptr_t>(m_BaseTitleText) ? 1 : 0); // FUN_004a2760
        RefreshBaseList();
        return 1;
    }
    for (int row = 0; row < 3; ++row)
    {
        if (a != reinterpret_cast<uintptr_t>(m_MissionObjective[row]))
            continue;
        // LAB_00494226: open the system of the clicked objective.
        if (m_BestPathObjectives != 0)
        {
            m_PendingSystem = BestPathWaypointSystem(m_ObjectiveFirstRow + row); // FUN_0049a8f0
            return 1;
        }
        int const waypoint = m_ObjectiveFirstRow + row;
        if (waypoint >= 0 && waypoint < GetPlayerWaypointCountRetail())
        {
            m_PendingSystem = Universe::GetSystem(GetPlayerWaypointRetail(waypoint)->systemID);
        }
        return 1;
    }
    for (int row = 0; row < 15; ++row)
    {
        if (a != reinterpret_cast<uintptr_t>(m_BaseTexts[row]) &&
            a != reinterpret_cast<uintptr_t>(m_BaseSystemTexts[row]))
            continue;

        // LAB_00494290: the base row -- the physical filter, its system with its name (or the
        // generic ids 0x62a for the unnamed ones), then a zoom on the base. The row is read
        // through retail's unchecked pointer (rows past the list are hidden, RefreshBaseList).
        NavMapBaseEntry const* const entry = m_BaseEntries.data() + (m_BaseListFirstRow + row);
        SetFilterMode(NAV_MAP_FILTER_PHYSICAL);
        m_CurrentSystem = Universe::GetSystem(entry->systemID);
        if (m_CurrentSystem != nullptr && !IsSkippedSystem(m_CurrentSystem))
        {
            // Retail tests m_CurrentSystem again here.
            GetIDsStringWWithRawFallback((unsigned)m_CurrentSystem->GetStridName(),
                                         g_NNTextScratchB, g_NNTextScratchCapacity);
            CharUpperW(g_NNTextScratchB);
            m_SystemNameText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
        }
        else
        {
            m_SystemNameText->SetProperty(TEXT_PROP_SET_IDS, 0x62a, 0);
        }
        m_ZoomScale = 1.0f;
        m_ViewSwitch = 0;
        m_Transition = 0;
        EnterSystemView(); // FUN_0049e1d0

        // The base in map-frame fractions of the new system (x kept in
        // the FPU, z * scale stored as a float first).
        double const scale = (double)m_SystemScale;
        double const x = (double)entry->pos.x * scale;
        float const z = (float)((double)entry->pos.z * scale);
        m_ClickU = (float)((x + (double)m_MapExtentX) /
                                    ((double)m_MapExtentX +
                                     (double)m_MapExtentX));
        m_ClickV = (float)(((double)z + (double)m_MapExtentZ) /
                                    ((double)m_MapExtentZ +
                                     (double)m_MapExtentZ));
        ZoomToClick();
        return 1;
    }
    return 0;
}

// ----------------------------------------------------------------------------------------
// Slot 19 -- the mouse
// ----------------------------------------------------------------------------------------

bool CNeuroNetNavMap::MouseEvent(Win3DMouseEvent const* event)
{
    // LAB_00497d30 (RET 4). Only the -1 / -2 button records (FUN_0059d140).
    if (event->button != WIN3D_MOUSE_LEFT && event->button != WIN3D_MOUSE_RIGHT)
        return false;
    NNToolTipHideGlobal(); // FUN_004be390

    // Nothing in the legend, info card and base list modes.
    if (g_NavMapFilterMode == NAV_MAP_FILTER_LEGEND || g_NavMapFilterMode == NAV_MAP_FILTER_INFO_CARD || g_NavMapFilterMode == NAV_MAP_FILTER_BASE_LIST)
        return true;

    // The cursor inside ScreenRect (x kept in double, y rounded to float). x87: a negative (or
    // unordered) offset is rejected, as is one at or past the size.
    int mouseX = 0;
    int mouseY = 0;
    GetClientSoftwareCursor(&mouseX, &mouseY, nullptr); // DAT_00616840 / DAT_00616844
    double const dx = (double)mouseX - (double)m_ScreenRectMin.x;
    float const dy = (float)((double)mouseY -
                                        (double)m_ScreenRectMin.y);
    if (!(dx >= 0.0) || !(dy >= 0.0f))
        return true;
    if (!(dx < (double)m_ScreenRectSize.x) || !(dy < m_ScreenRectSize.y))
        return true;

    // A press while zoomed in arms a drag (Update moves the pan).
    if (event->action == WIN3D_MOUSE_PRESS && m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
    {
        m_MouseDown = 1;
        m_Dragging = 0;
        m_DragMouseX = mouseX;
        m_DragMouseY = mouseY;
    }

    if (event->action == WIN3D_MOUSE_DOUBLE_CLICK)
    {
        // The info card of the star under the cursor, else of the
        // zone at the LAST CLICK (retail reads m_ClickMapPos here, not the cursor's point).
        Vector mapPos;
        if (!MapPointUnderCursor(&mapPos)) // FUN_00492410
            return true;
        NavMapItem* const item = ItemAt(&mapPos, 0);
        if (item != nullptr)
        {
            if (item->kind != NAV_MAP_ITEM_SOLAR)
                return true;
            ShowItemInfoCard(*this, item);
            return true;
        }
        ShowZoneInfoCard(*this);
        return true;
    }
    if (event->action != WIN3D_MOUSE_RELEASE)
        return true;

    // LAB_00497fa7: a release, unless it ended a drag.
    if (m_Dragging != 0)
        return true;
    if (m_DebugTeleportMode == 0 || (m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED))
    {
        ShowObjectTools(); // FUN_0049ea50
        return true;
    }

    // The debug beam -- the player ship to the cursor's point.
    if (IsPlayerDockedRetail()) // FUN_004c4810
        return true;
    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE) // retail's own test
        return true;
    Vector mapPos;
    if (!MapPointUnderCursor(&mapPos))
        return true;
    IObjRW* const player = GetPlayerObjRW(); // FUN_0054baf0
    if (player == nullptr)
        return true;
    double const invScale = 1.0 / (double)m_SystemScale;
    Vector pos;
    pos.x = (float)((double)mapPos.x * invScale);
    pos.y = (float)((double)mapPos.y * invScale);
    pos.z = (float)((double)mapPos.z * invScale);
    // The IObjInspectImpl's CBase (+0xc) and its object, when that
    // object's class has bit 0; retail calls through it untested.
    CObject* object = nullptr;
    IObjInspectImpl* const impl = static_cast<IObjInspectImpl*>(player);
    CBase* const base = impl;
    if (base != nullptr)
    {
        CObject* const candidate = base->Cobject();
        if (candidate != nullptr && IsObjectClass(candidate, CObject::CLASS_OBJECT))
            object = candidate;
    }
    // CObject slot +0x7c beam_object(Pos, the player's orientation,
    // false). Retail takes the orientation through IObjInspect slot 3 (+0x0c, get_transform),
    // whose body 0x062bf1f0 is folded with slot 4 get_orientation.
    object->BeamObject(pos, player->GetOrientation(), false);
    m_DebugTeleportMode = 0;
    m_DebugText->Hide();
    return true;
}

bool CNeuroNetNavMap::CursorMapFraction(float* outU, float* outV)
{
    // FUN_004980d0. The ScreenRect test of FUN_00492410.
    int mouseX = 0;
    int mouseY = 0;
    GetClientSoftwareCursor(&mouseX, &mouseY, nullptr);
    float const screenX = (float)mouseX;
    float const screenY = (float)mouseY;
    double const dx = (double)mouseX - (double)m_ScreenRectMin.x;
    float const dy = (float)((double)mouseY -
                                        (double)m_ScreenRectMin.y);
    if (!(dx >= 0.0) || !(dy >= 0.0f))
        return false;
    if (!(dx < (double)m_ScreenRectSize.x) || !(dy < m_ScreenRectSize.y))
        return false;

    // The camera ray (slot 0x38) scaled to the map plane, as
    // fractions of the map frame: U = x / (m_MapSize x / 2), V = -y / (m_MapSize y / 2), each
    // then * 0.5 + 0.5.
    Vector ray;
    AsCamera(&m_Camera)->Unproject(&ray, screenX, screenY);
    double const k = NAV_MAP_PLANE_DEPTH / (double)ray.z;
    double const rayX = (double)ray.x * k;
    float const rayY = (float)((double)ray.y * k);
    *outU = (float)(rayX / ((double)m_MapSize.x * 0.5));
    *outV = (float)(-((double)rayY /
                                 ((double)m_MapSize.y * 0.5)));
    *outU = (float)((double)(*outU) * 0.5 + 0.5);
    *outV = (float)((double)(*outV) * 0.5 + 0.5);
    return true;
}

void CNeuroNetNavMap::ShowObjectTools()
{
    // FUN_0049ea50. Not during a transition; the cursor's map point,
    // ray point and frame fractions.
    if (m_Transition != 0)
        return;
    Vector mapPos;
    if (!MapPointUnderCursor(&mapPos)) // FUN_00492410
        return;
    Vector rayPos;
    if (!CursorRayPoint(&rayPos)) // FUN_0049e890
        return;
    float u = 0.0f;
    float v = 0.0f;
    if (!CursorMapFraction(&u, &v)) // FUN_004980d0
        return;

    // Filter modes 1 / 2 -- none in the corner right of U 0.81 and below V -0.0133 (x87
    // compares; unordered does not return).
    if ((g_NavMapFilterMode == NAV_MAP_FILTER_POLITICAL || g_NavMapFilterMode == NAV_MAP_FILTER_PATROL) && u > NAV_MAP_TOOLS_LEGEND_U &&
        v < NAV_MAP_TOOLS_LEGEND_V)
        return;

    // The tools around the ray point -- zoom / jump left, waypoint /
    // select right, info above, clear / best path below (property 6 = position).
    Vector pos;
    pos.x = (float)((double)rayPos.x -
                                (double)NAV_MAP_TOOL_SPACING);
    pos.y = rayPos.y;
    pos.z = rayPos.z;
    m_InZoomButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    m_OutZoomButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    m_JumpGateButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    pos.x = (float)((double)rayPos.x +
                                (double)NAV_MAP_TOOL_SPACING);
    pos.y = rayPos.y;
    pos.z = rayPos.z;
    m_SetWaypointButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    m_SelectObjectButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    pos.x = rayPos.x;
    pos.y = (float)((double)rayPos.y +
                                (double)NAV_MAP_TOOL_SPACING);
    pos.z = rayPos.z;
    m_InfoButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    pos.x = rayPos.x;
    pos.y = (float)((double)rayPos.y -
                                (double)NAV_MAP_TOOL_SPACING);
    pos.z = rayPos.z;
    m_ClearWaypointButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    m_BestPathButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);

    // What is under the cursor.
    unsigned char info = 0;
    unsigned char jump = 0;
    unsigned char waypointEnd = 0;
    unsigned char waypointMarker = 0;
    NavMapItem* const item = ItemAt(&mapPos, 0); // FUN_00496d40
    if (item != nullptr)
    {
        if (item->kind == NAV_MAP_ITEM_WAYPOINT)
        {
            // A waypoint marker. Its number (Variant) against the
            // smallest / largest autoID marks the route's ends; its record's target object
            // (ObjectId, +0x10), when shown and a star, allows the jump.
            waypointMarker = 1;
            int const count = GetPlayerWaypointCountRetail(); // FUN_004c4690
            int maxID = -1;
            int minID = 0x7fffffff;
            for (int index = 0; index < count; ++index)
            {
                int const id = GetPlayerWaypointRetail(index)->autoID; // FUN_004c46a0
                if (id > maxID)
                    maxID = id;
                if (id < minID)
                    minID = id;
            }
            if (item->variant == maxID || item->variant == minID)
                waypointEnd = 1;
            PlayerWaypointRecord const* const record = GetPlayerWaypointRetail(item->ordinal - 1);
            if (record != nullptr && record->objectID != 0)
            {
                for (std::list<NavMapItem*>::iterator it = m_Items.begin(); it != m_Items.end();
                     ++it)
                {
                    NavMapItem* const target = *it;
                    if (target->shown == 0 || target->id != record->objectID)
                        continue;
                    if (target->system != nullptr)
                        jump = 1;
                    break;
                }
            }
        }
        else if (item->kind == NAV_MAP_ITEM_BEST_PATH)
        {
            // A best-path stop over a star (in a system view).
            NavMapItem* const under = ItemAt(&mapPos, 1);
            if (under != nullptr && m_ViewMode != NAV_MAP_VIEW_UNIVERSE && under->system != nullptr)
            {
                info = 1;
                jump = 1;
            }
        }
        else if (item->kind == NAV_MAP_ITEM_SOLAR || item->kind == 1)
        {
            info = 1;
            if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE && item->system != nullptr)
                jump = 1;
        }

        // LAB_0049ed01: a waypoint marker or stop over a Kind 0 item has its info.
        if (item->kind == NAV_MAP_ITEM_WAYPOINT || item->kind == NAV_MAP_ITEM_BEST_PATH)
        {
            NavMapItem* const under = ItemAt(&mapPos, 1);
            if (under != nullptr && under->kind == NAV_MAP_ITEM_SOLAR)
                info = 1;
        }
    }

    // LAB_0049ed29: the universe view needs an item; else a named-info zone at the point.
    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE && info == 0)
        return;
    unsigned char zoneHit = 0;
    if (info == 0)
    {
        double const invScale = 1.0 / (double)m_SystemScale;
        Vector scaled;
        scaled.x = (float)((double)mapPos.x * invScale);
        scaled.y = (float)((double)mapPos.y * invScale);
        scaled.z = (float)(invScale * (double)mapPos.z);
        if (NavMapZoneAt(m_CurrentSystem, &scaled.x, 0, 1, m_DebugShowAll) != nullptr) // FUN_004a1b50
        {
            info = 1;
            zoneHit = 1;
        }
    }

    // LAB_0049eda3: remember the click, show the option bridge at the ray point
    // plus its attach position (RayPos moved in place).
    m_ClickMapPos = mapPos;
    m_ClickRayPos = rayPos;
    m_ClickV = v;
    m_ClickU = u;
    m_ObjectToolsShown = 1;
    m_OptionBridge->Show();
    rayPos.x = (float)((double)rayPos.x +
                                   (double)m_OptionBridge->m_AttachPosition.x);
    rayPos.y = (float)((double)rayPos.y +
                                   (double)m_OptionBridge->m_AttachPosition.y);
    rayPos.z = (float)((double)rayPos.z +
                                   (double)m_OptionBridge->m_AttachPosition.z);
    m_OptionBridge->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&rayPos), 0);

    // The zoom button of the view, hidden when the jump applies.
    CWinControl* const zoomButton = m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED ? m_OutZoomButton : m_InZoomButton;
    zoomButton->SetProperty(WIN_PROP_HIDE, jump, 0);

    // No more waypoints past autoID 99.
    unsigned char const waypointsFull = GetPlayerWaypointMaxIDRetail() >= 0x63 ? 1 : 0;

    // Select (in the player's system, undocked; in the unzoomed
    // system view only markers of scaled size >= 700; a route end only when it is waypoint 1)
    // and clear (a route end in a system view).
    unsigned char select = 0;
    uintptr_t hideClear = 1;
    if (info != 0 || waypointEnd != 0)
    {
        select = 1;
        if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE || IsPlayerDockedRetail())
            select = 0;
        if (m_CurrentSystem->GetID() != GetPlayerStarSystemIDRetail())
            select = 0;
        if (waypointEnd != 0)
        {
            // LAB_0049f022
            if (item->variant != 1)
                select = 0;
            if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE)
                hideClear = 0;
        }
        else if (m_ViewMode == NAV_MAP_VIEW_SYSTEM && item != nullptr)
        {
            // x87: kept on not-less (or unordered).
            if ((double)m_SystemScale * (double)item->size <
                (double)NAV_MAP_SELECT_MIN_SIZE)
                select = 0;
        }
    }
    m_ClearWaypointButton->SetProperty(WIN_PROP_HIDE, hideClear, 0);
    m_InfoButton->SetProperty(WIN_PROP_HIDE, info == 0 ? 1 : 0, 0);

    // A best path with text blocks a new one; a zone is neither
    // selectable nor a waypoint target.
    unsigned char bestPathLocked = 0;
    if (BestPathGetWaypointCount() > 0 && BestPathHasText()) // FUN_004c4fb0 / FUN_004c58e0
        bestPathLocked = 1;
    if (zoneHit != 0)
    {
        select = 0;
        info = 0;
    }

    // Set waypoint / best path, jump, select, then the sound.
    uintptr_t hideSetWaypoint = 0;
    uintptr_t hideBestPath = 0;
    if (waypointsFull != 0 || waypointEnd != 0 || m_ViewMode == NAV_MAP_VIEW_UNIVERSE || waypointMarker != 0 ||
        bestPathLocked != 0)
    {
        hideSetWaypoint = 1;
        hideBestPath = 1;
    }
    else if (info != 0)
    {
        hideSetWaypoint = 1;
    }
    m_SetWaypointButton->SetProperty(WIN_PROP_HIDE, hideSetWaypoint, 0);
    m_BestPathButton->SetProperty(WIN_PROP_HIDE, hideBestPath, 0);
    m_JumpGateButton->SetProperty(WIN_PROP_HIDE, jump == 0 ? 1 : 0, 0);
    m_SelectObjectButton->SetProperty(WIN_PROP_HIDE, select == 0 ? 1 : 0, 0);
    PlayOrRewindUISoundSlot(UI_SOUND_NAV_MAP_SUBMENU);
}

// ----------------------------------------------------------------------------------------
// The info card and the abort prompt
// ----------------------------------------------------------------------------------------

unsigned CNeuroNetNavMap::ObjectBaseID(unsigned objectID)
{
    // FUN_004978c0 (RET 4). m_CurrentSystem is used untested, as in retail.
    Universe::SystemObject object;
    unsigned const count = (unsigned)m_CurrentSystem->GetObjectCount();
    for (unsigned index = 0; index < count; ++index)
    {
        if (m_CurrentSystem->GetSystemObject(index, &object) && CreateID(object.nickname.data) == objectID)
            return object.baseID;
    }
    return 0;
}

void CNeuroNetNavMap::ShowInfoCard(int idsName, int idsInfo, unsigned char visit, unsigned baseID)
{
    // FUN_00497970 (RET 0x10).
    if (idsName == 0 && idsInfo == 0)
        return;

    // The title (upper case, a line break) in style 0xf64, then style
    // 0x9ca4 for the body.
    RenderDisplayList card;
    {
        CStyleNode style(TEXT_STYLE_CARD_TITLE);
        RdlAppendNode(card, style.Clone());
    }
    if (idsName != 0)
    {
        GetIDsStringWWithRawFallback((unsigned)idsName, g_NNTextScratchB,
                                     g_NNTextScratchCapacity);
        CharUpperW(g_NNTextScratchB);
        wcscat(g_NNTextScratchB, L"\n"); // DAT_005d0a08
        AppendTextMaybeXMLRdl(g_NNTextScratchB, (unsigned)wcslen(g_NNTextScratchB),
                              card, false);
    }
    {
        CStyleNode style(TEXT_STYLE_BODY);
        RdlAppendNode(card, style.Clone());
    }
    g_NNTextScratchB[0] = 0;

    // The info text, and from the InfocardMap the base sections (with a
    // base) and the extra ids (visit bit 1).
    if (idsInfo != 0)
    {
        LoadIDsIntoRdl((unsigned)idsInfo, card); // FUN_0057da40
        InfocardMapEntry const* entry = nullptr;
        if (InfocardMapFind((unsigned)idsInfo, &entry)) // FUN_00458890
        {
            if (baseID != 0)
            {
                unsigned char const section1 =
                    ((visit & VISIT_COMMODITIES) != 0 && entry->showCommodities != 0) ? 1 : 0;
                unsigned char const section2 =
                    ((visit & VISIT_EQUIPMENT) != 0 && entry->showEquipment != 0) ? 1 : 0;
                unsigned char const section3 =
                    ((visit & VISIT_SHIPS) != 0 && entry->showShips != 0) ? 1 : 0;
                // FUN_00476080(&card, base, commodities, equipment,
                // ships).
                NNHelpAppendBaseGoods(&card, baseID, section1, section2, section3);
            }
            if ((visit & VISIT_EXTRA_INFO) != 0 && entry->extraIDs != 0)
            {
                wcscpy(g_NNTextScratchB, L"<RDL><TEXT><PARA/></TEXT></RDL>");
                AppendTextMaybeXMLRdl(g_NNTextScratchB,
                                      (unsigned)wcslen(g_NNTextScratchB), card,
                                      false);
                LoadIDsIntoRdl((unsigned)entry->extraIDs, card);
            }
        }
    }

    // Show the card and its close button, filter mode 6 (the mode
    // before it kept), the faction labels and the object tools hidden.
    m_InfoCard->m_Flags = (unsigned char)(m_InfoCard->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    m_CloseInfocardButton->m_Flags = (unsigned char)(m_CloseInfocardButton->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    m_CloseInfocardText->m_Flags = (unsigned char)(m_CloseInfocardText->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    m_InfoCard->ClearContent();       // FUN_0057b370
    m_InfoCard->AppendContent(card);  // FUN_0057b3e0
    m_InfoCard->SetScrollOrigin(0, 0); // FUN_005798b0
    m_FilterModeBeforeInfoCard = g_NavMapFilterMode;
    SetFilterMode(NAV_MAP_FILTER_INFO_CARD);
    for (int index = 0; index < 4; ++index)
        m_FactionLabels[index]->Hide();
    HideObjectTools();
}

void CNeuroNetNavMap::AskAbortMission()
{
    // FUN_0049f2e0. The abort button goes; with a route its title and the question (ids 0x4db
    // in single player, 0x689 in multiplayer) replace the info text, with yes / no.
    m_AbortMissionButton->Hide();
    m_AbortMissionText->Hide();
    if (g_BestPaths.empty()) // DAT_00672950
        return;

    FmtStrSprintf(&g_BestPaths.begin()->second.title, g_NNTextScratchB, g_NNTextScratchCapacity);
    wcscat(g_NNTextScratchB, L"\n"); // DAT_005d0a08
    GetIDsStringWWithRawFallback(SinglePlayer() ? 0x4db : 0x689, g_NNTextScratchA,
                                 g_NNTextScratchCapacity);
    wcscat(g_NNTextScratchB, g_NNTextScratchA);
    m_InfoText->m_Flags = (unsigned char)(m_InfoText->m_Flags | WIN3D_VISIBLE);

    RenderDisplayList text;
    {
        CStyleNode style(TEXT_STYLE_BODY);
        RdlAppendNode(text, style.Clone());
    }
    AppendTextMaybeXMLRdl(g_NNTextScratchB, (unsigned)wcslen(g_NNTextScratchB),
                          text, false);
    m_InfoText->ClearContent();
    m_InfoText->AppendContent(text);
    m_InfoText->SetScrollOrigin(0, 0);

    m_AbortYesButton->Show();
    m_AbortYesText->Show();
    m_AbortNoButton->Show();
    m_AbortNoText->Show();
}

void CNeuroNetNavMap::ConfirmAbortMission()
{
    // FUN_0049f540. Yes / no hidden, the info text and the objective
    // rows blanked.
    m_AbortYesButton->Hide();
    m_AbortYesText->Hide();
    m_AbortNoButton->Hide();
    m_AbortNoText->Hide();
    g_NNTextScratchB[0] = 0;

    RenderDisplayList text;
    {
        CStyleNode style(TEXT_STYLE_BODY);
        RdlAppendNode(text, style.Clone());
    }
    AppendTextMaybeXMLRdl(g_NNTextScratchB, (unsigned)wcslen(g_NNTextScratchB),
                          text, false);
    m_InfoText->ClearContent();
    m_InfoText->AppendContent(text);
    m_InfoText->SetScrollOrigin(0, 0);
    m_InfoText->m_Flags = (unsigned char)(m_InfoText->m_Flags & ~WIN3D_VISIBLE);
    for (int row = 0; row < 3; ++row)
        m_ObjectiveText[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
    m_ObjectiveScroll->Disable();

    // Abort the first route's mission (not kinds 7 / 8), then leave
    // the briefing (continue + close) or the NeuroNet screen.
    BestPath const* const first = BestPathGetFirst(); // FUN_004c5040
    if (first == nullptr || first->missionType == 7 || first->missionType == 8)
        return;
    g_Server->AbortMission(GetPlayerConnectionID(), first->missionType); // IServer slot 68
    StoryStarReset(); // FUN_004b9bb0
    if (m_Briefing != 0)
    {
        RequestMissionBriefingContinue(); // FUN_0043d580
        ProcessMessage(WIN_MSG_HIDE, 0, 0);
    }
    else
    {
        NNMainButtonOnModalOpen(); // FUN_0045a460
    }
}

// ----------------------------------------------------------------------------------------
// The known-bases list
// ----------------------------------------------------------------------------------------

void CNeuroNetNavMap::BuildBaseList()
{
    // FUN_004a2370.
    if (m_BaseListBuilt != 0)
        return;
    m_BaseListBuilt = 1;
    m_BaseEntries.clear(); // FUN_004a2fd0
    m_BaseNames.clear();   // FUN_004a3240
    m_SystemNames.clear();

    int baseIndex = 0;
    int systemIndex = -1;
    for (Universe::ISystem* system = Universe::GetFirstSystem(); system != nullptr;
         system = Universe::GetNextSystem())
    {
        // Visited systems only (the visit map | the system's own).
        unsigned char systemVisit = 0;
        GetPlayerVisitFlagsRetail(system->GetID(), &systemVisit, 0, 0); // FUN_004c4da0
        systemVisit = (unsigned char)(systemVisit | system->GetVisit());
        if ((systemVisit & VISIT_SHOWN) == 0)
            continue;

        // The system's name, whether or not it has a listed base.
        GetIDsStringWWithRawFallback((unsigned)system->GetStridName(), g_NNTextScratchB,
                                     g_NNTextScratchCapacity);
        m_SystemNames.push_back(std::wstring(g_NNTextScratchB)); // FUN_00413df0 + FUN_004a3360
        ++systemIndex;

        // Every visited [Object] with a base and a listed name.
        Universe::SystemObject object;
        unsigned const count = (unsigned)system->GetObjectCount();
        for (unsigned index = 0; index < count; ++index)
        {
            if (!system->GetSystemObject(index, &object) || object.baseID == 0)
                continue;
            unsigned char objectVisit = 0;
            GetPlayerVisitFlagsRetail(CreateID(object.nickname.data), &objectVisit, 0, 0);
            objectVisit = (unsigned char)(objectVisit | object.visit);
            if ((objectVisit & VISIT_SHOWN) == 0)
                continue;
            // FUN_004a2310's eleven ids_name compares, inlined here in
            // the same order.
            if (!IsCommodityByBaseListedName(object.idsName))
                continue;

            NavMapBaseEntry entry;
            entry.systemID = system->GetID();
            entry.pos = object.pos;
            entry.baseIndex = baseIndex;
            entry.systemIndex = systemIndex;
            ++baseIndex;
            m_BaseEntries.push_back(entry); // FUN_004a3680

            // The base's name (FUN_004142a0 + wcsncpy + NUL).
            GetIDsStringWWithRawFallback((unsigned)object.idsName, g_NNTextScratchB,
                                         g_NNTextScratchCapacity);
            m_BaseNames.push_back(std::wstring(g_NNTextScratchB));
        }
    }
    SortBaseList(1);
}

void CNeuroNetNavMap::SortBaseList(unsigned char byBase)
{
    // FUN_004a2760 (RET 4) -- a bubble sort over the adjacent pairs until a pass swaps
    // nothing; _wcsicmp > 0 swaps. By base: the base names; else the system names, the base
    // names on a tie.
    m_BaseListByBase = byBase;
    int const last = (int)m_BaseEntries.size() - 1;
    bool sorted = false;
    do
    {
        sorted = true;
        if (last <= 0)
            return;
        for (int index = 0; index < last; ++index)
        {
            NavMapBaseEntry& first = m_BaseEntries[index];
            NavMapBaseEntry& second = m_BaseEntries[index + 1];
            int order = 0;
            if (byBase != 0)
            {
                order = _wcsicmp(m_BaseNames[first.baseIndex].c_str(),
                                 m_BaseNames[second.baseIndex].c_str());
            }
            else
            {
                order = _wcsicmp(m_SystemNames[first.systemIndex].c_str(),
                                 m_SystemNames[second.systemIndex].c_str());
                if (order == 0)
                {
                    order = _wcsicmp(m_BaseNames[first.baseIndex].c_str(),
                                     m_BaseNames[second.baseIndex].c_str());
                }
            }
            if (order <= 0)
                continue;

            NavMapBaseEntry const swap = first;
            first = second;
            second = swap;
            sorted = false;
        }
    } while (!sorted);
}

void CNeuroNetNavMap::RefreshBaseList()
{
    // FUN_004a2930. The fifteen rows from m_BaseListFirstRow (signed
    // test, as retail), shown with their base and system names or hidden past the end.
    int const count = (int)m_BaseEntries.size();
    for (int row = 0; row < 15; ++row)
    {
        int const index = m_BaseListFirstRow + row;
        CWinControl* const baseText = m_BaseTexts[row];
        CWinControl* const systemText = m_BaseSystemTexts[row];
        if (index >= count)
        {
            baseText->m_Flags = (unsigned char)(baseText->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
            systemText->m_Flags = (unsigned char)(systemText->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
            continue;
        }
        baseText->m_Flags = (unsigned char)(baseText->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        systemText->m_Flags = (unsigned char)(systemText->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        NavMapBaseEntry const* const entry = m_BaseEntries.data() + index;
        baseText->SetProperty(TEXT_PROP_SET_TEXT,
                              reinterpret_cast<uintptr_t>(m_BaseNames[entry->baseIndex].c_str()), 0);
        systemText->SetProperty(
            0x1d, reinterpret_cast<uintptr_t>(m_SystemNames[entry->systemIndex].c_str()), 0);
    }

    // The scroll bar only past fifteen rows (range + 2).
    CWinControl* const scroll = m_BaseListScroll;
    int const extra = count - 15;
    if (extra <= 0)
    {
        scroll->Disable();
        scroll->m_Flags = (unsigned char)(scroll->m_Flags & ~WIN3D_VISIBLE);
        return;
    }
    scroll->Enable();
    scroll->m_Flags = (unsigned char)(scroll->m_Flags | WIN3D_VISIBLE);
    scroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(extra + 2));
}
