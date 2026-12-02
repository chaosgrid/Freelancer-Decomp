// The nav map's side panels (objectives, mission info, filters) and the universe view's jump
// links. See nn_navmap.h.
//
// Retail: freelancer.exe, Client\Interface\NeuroNet\NavMap.cpp, class NeuroNetNavMap.

#include "NeuroNet/NavMap/nn_navmap.h"
#include "NeuroNet/Chat/chat_init.h"                 // TEXT_STYLE_BODY
#include "NeuroNet/Missions/best_path.h"               // BestPathGetWaypointCount / BestPathGetWaypoint / First
#include "Core/player_state.h"  // GetPlayerStarSystemIDRetail, GetPlayerVisitFlagsRetail
#include "Space/HUD/hud_target.h"              // NavMapSectorName (FUN_0048dc10)
#include "Common/Fonts/ids_rdl.h"                 // AppendTextMaybeXMLRdl (FUN_0057e2c0)
#include "Common/Fonts/ids_strings.h"             // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/misc_util.h"               // FmtStrSprintf (FUN_0041c970)
#include "NeuroNet/Controls/nn_text_scratch.h"         // DAT_0066dc60 / DAT_0066fc60 / DAT_006119f8
#include "NeuroNet/Controls/nn_ui_pulse.h"             // g_NNPaletteCyan
#include "Space/player_spawn.h"            // GetPlayerWaypointCountRetail / GetPlayerWaypointRetail
#include "Interface/rich_text_win.h"
#include "Interface/UIPage/ui_scroll.h"
#include "common_text.h"             // FmtStr, RenderDisplayList, StyleNode
#include "common_universe.h"
#include "string_ids.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

namespace
{
    // DAT_00611c84 -- the filter title per mode (FUN_004a0220).
    unsigned const g_NavMapFilterTitleIDs[8] = {0x53a, 0x53b, 0x53c, 0x53d,
                                               0x550, 0x551, 0x1,   0x3c8};
}

// ----------------------------------------------------------------------------------------
// Jump links (universe view)
// ----------------------------------------------------------------------------------------

void CNeuroNetNavMap::BuildJumpLinks()
{
    // FUN_004975a0.
    if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE)
        return;

    // FUN_004a2f80 erases every node; the records are NOT freed (retail
    // leaks them here -- only the destructor frees what is left).
    m_JumpLinks.clear();

    for (std::list<NavMapItem*>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
    {
        NavMapItem* const from = *it;
        if (from->shown == 0 || (from->type & OBJ_SUN) == 0)
            continue;

        Universe::ISystem const* const system = from->system;
        int const connectionCount = system->GetConnectionCount();
        for (int index = 0; index < connectionCount; ++index)
        {
            // The connection, its object's visit flags OR'd with its own.
            Universe::SystemConnection connection;
            system->GetConnection((unsigned)index, &connection);
            unsigned char visitFlags = 0;
            GetPlayerVisitFlagsRetail(connection.objectID, &visitFlags, 0, 0); // FUN_004c4da0
            unsigned char const flags = (unsigned char)(visitFlags | connection.visit);
            if ((flags & 1) == 0)
                continue;

            // Every shown system item the connection leads to.
            for (std::list<NavMapItem*>::iterator toIt = m_Items.begin(); toIt != m_Items.end();
                 ++toIt)
            {
                NavMapItem* const to = *toIt;
                if (to->shown == 0 || (to->type & OBJ_SUN) == 0)
                    continue;
                if (to->system->GetID() == connection.gotoSystemID)
                    AddJumpLink(from, to);
            }
        }
    }
}

void CNeuroNetNavMap::AddJumpLink(NavMapItem* from, NavMapItem* to)
{
    // FUN_004976e0.
    // The same pair is ignored; the reverse pair becomes two-way.
    for (std::list<NavMapJumpLink*>::iterator it = m_JumpLinks.begin(); it != m_JumpLinks.end();
         ++it)
    {
        NavMapJumpLink* const existing = *it;
        if (existing->from == from && existing->to == to)
            return;
        if (existing->from == to && existing->to == from)
        {
            existing->bothWays = 1;
            return;
        }
    }

    NavMapJumpLink* const link = static_cast<NavMapJumpLink*>(operator new(0x10));
    link->from = from;
    link->to = to;
    link->Field_0x08 = 1;
    link->bothWays = 0;
    link->kind = NAV_MAP_LINK_PLAIN;

    // Both ends on the best path (a best-path waypoint's system, or the
    // player's own system) -> kind 2.
    bool fromOnPath = GetPlayerStarSystemIDRetail() == from->system->GetID();
    if (!fromOnPath)
    {
        int const count = BestPathGetWaypointCount();
        for (int index = 0; index < count; ++index)
        {
            if (BestPathWaypointSystem(index) == from->system)
            {
                fromOnPath = true;
                break;
            }
        }
    }
    bool kindSet = false;
    if (fromOnPath)
    {
        bool toOnPath = GetPlayerStarSystemIDRetail() == to->system->GetID();
        if (!toOnPath)
        {
            int const count = BestPathGetWaypointCount();
            for (int index = 0; index < count; ++index)
            {
                if (BestPathWaypointSystem(index) == to->system)
                {
                    toOnPath = true;
                    break;
                }
            }
        }
        if (toOnPath)
        {
            link->kind = NAV_MAP_LINK_BEST_PATH;
            kindSet = true;
        }
    }

    // Otherwise both ends on the player's waypoint route (a waypoint in
    // the system, or the player's own system) -> kind 1.
    if (!kindSet)
    {
        bool fromOnRoute = GetPlayerStarSystemIDRetail() == from->system->GetID();
        if (!fromOnRoute)
        {
            int const count = GetPlayerWaypointCountRetail();
            for (int index = 0; index < count; ++index)
            {
                PlayerWaypointRecord const* const record = GetPlayerWaypointRetail(index);
                if (record->systemID == from->system->GetID())
                {
                    fromOnRoute = true;
                    break;
                }
            }
        }
        if (fromOnRoute)
        {
            bool toOnRoute = GetPlayerStarSystemIDRetail() == to->system->GetID();
            if (!toOnRoute)
            {
                int const count = GetPlayerWaypointCountRetail();
                for (int index = 0; index < count; ++index)
                {
                    PlayerWaypointRecord const* const record = GetPlayerWaypointRetail(index);
                    if (record->systemID == to->system->GetID())
                    {
                        toOnRoute = true;
                        break;
                    }
                }
            }
            if (toOnRoute)
                link->kind = NAV_MAP_LINK_WAYPOINT;
        }
    }

    m_JumpLinks.push_back(link);
}

Universe::ISystem const* CNeuroNetNavMap::BestPathWaypointSystem(int index)
{
    // FUN_0049a8f0. The record is dereferenced without a null test, as in retail (every
    // caller stays below BestPathGetWaypointCount).
    FmtStr::Val const* token = BestPathGetWaypoint(index)->m_Marker.m_Head;
    while (token != nullptr)
    {
        unsigned short const tag = token->m_TypeTag;
        if (tag == FmtStr::TAG_BASE)
        {
            // 'B' -- the system one of whose objects docks with the base.
            unsigned const baseID = token->value;
            for (Universe::ISystem* system = Universe::GetFirstSystem(); system != nullptr;
                 system = Universe::GetNextSystem())
            {
                Universe::SystemObject object;
                unsigned const count = (unsigned)system->GetObjectCount();
                for (unsigned objectIndex = 0; objectIndex < count; ++objectIndex)
                {
                    if (system->GetSystemObject(objectIndex, &object) && object.dockWith == baseID)
                        return system;
                }
            }
        }
        else if (tag == FmtStr::TAG_NAV_MARKER)
        {
            // 'N' -- the data block's system.
            return Universe::GetSystem(token->marker->systemID);
        }
        else if (tag == FmtStr::TAG_SYSTEM)
        {
            // 'S' -- the id itself.
            return Universe::GetSystem(token->value);
        }
        token = token->m_Next;
    }
    return nullptr;
}

// ----------------------------------------------------------------------------------------
// Panels
// ----------------------------------------------------------------------------------------

void CNeuroNetNavMap::RefreshMissionInfo()
{
    // FUN_0049a580.
    BestPath* const path = g_BestPaths.empty() ? nullptr : &g_BestPaths.begin()->second;
    if (path == nullptr)
    {
        // No route -- no abort button, a blank title and text.
        m_AbortMissionButton->Hide();
        m_AbortMissionText->Hide();
        wcscpy(g_NNTextScratchB, L" ");
        m_InfoTitle->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
        m_InfoText->m_Flags = (unsigned char)(m_InfoText->m_Flags & ~WIN3D_VISIBLE);

        RenderDisplayList text;
        {
            CStyleNode style(TEXT_STYLE_BODY);
            RdlAppendNode(text, style.Clone());
        }
        AppendTextMaybeXMLRdl(g_NNTextScratchB,
                              (unsigned)wcslen(g_NNTextScratchB), text, false);
        m_InfoText->ClearContent();
        m_InfoText->AppendContent(text);
        m_InfoText->SetScrollOrigin(0, 0);
        return;
    }

    // The route's title and text (node +0x20 / +0x38).
    FmtStrSprintf(&path->title, g_NNTextScratchB, g_NNTextScratchCapacity);
    m_InfoTitle->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
    FmtStrSprintf(&path->text, g_NNTextScratchB, g_NNTextScratchCapacity);
    m_InfoText->m_Flags = (unsigned char)(m_InfoText->m_Flags | WIN3D_VISIBLE);

    {
        RenderDisplayList text;
        {
            CStyleNode style(TEXT_STYLE_BODY);
            RdlAppendNode(text, style.Clone());
        }
        AppendTextMaybeXMLRdl(g_NNTextScratchB,
                              (unsigned)wcslen(g_NNTextScratchB), text, false);
        m_InfoText->ClearContent();
        m_InfoText->AppendContent(text);
        m_InfoText->SetScrollOrigin(0, 0);
    }

    // The abort button is hidden for routes of kind 7 and 8.
    unsigned char hideAbort = 1;
    BestPath const* const first = BestPathGetFirst(); // FUN_004c5040
    if (first != nullptr && first->missionType != 7 && first->missionType != 8)
        hideAbort = 0;
    m_AbortMissionButton->SetProperty(WIN_PROP_HIDE, hideAbort, 0);
    m_AbortMissionText->SetProperty(WIN_PROP_HIDE, hideAbort, 0);
}

void CNeuroNetNavMap::HideObjectTools()
{
    // FUN_0049f0e0.
    m_InZoomButton->Hide();
    m_OutZoomButton->Hide();
    m_InfoButton->Hide();
    m_SetWaypointButton->Hide();
    m_BestPathButton->Hide();
    m_JumpGateButton->Hide();
    m_SelectObjectButton->Hide();
    m_ClearWaypointButton->Hide();
    m_OptionBridge->Hide();
    m_ObjectToolsShown = 0;
}

void CNeuroNetNavMap::RefreshObjectives()
{
    // FUN_0049f7a0.
    g_NavMapRouteChanged = 0;
    int row = 0;

    if (m_BestPathObjectives == 0)
    {
        // The player's waypoints -- the scroll range, and the first row
        // back to 0 when it ran past the end.
        int const count = GetPlayerWaypointCountRetail();
        int firstScroll = count - 3;
        if (firstScroll < 0)
            firstScroll = 0;
        m_ObjectiveScroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(count - 1));
        if (firstScroll == 0)
            m_ObjectiveScroll->Disable();
        else
            m_ObjectiveScroll->Enable();
        if (m_ObjectiveFirstRow >= count)
            m_ObjectiveFirstRow = 0;

        // Up to three rows from m_ObjectiveFirstRow.
        for (int index = m_ObjectiveFirstRow; index < count; ++index)
        {
            g_NNTextScratchB[0] = L'\0';
            PlayerWaypointRecord const* const record = GetPlayerWaypointRetail(index);
            if (record != nullptr)
            {
                // "Waypoint %d", the system line ("\n" + ids 0x54c formatted with the system
                // name) and the sector ("\n" + FUN_0048dc10).
                GetIDsStringWWithRawFallback(IDS_NAVMAP_PLAYER_WAYPOINT_N, g_NNTextScratchA, g_NNTextScratchCapacity);
                _swprintf(g_NNTextScratchB, g_NNTextScratchA, record->autoID);
                wchar_t sector[0x100];
                NavMapSectorName(&record->pos, sector);
                Universe::ISystem const* const system =
                    Universe::GetSystem(record->systemID);
                if (system != nullptr)
                {
                    GetIDsStringWWithRawFallback(IDS_SYSTEM_NAME_FORMAT, g_NNTextScratchA,
                                                 g_NNTextScratchCapacity);
                    wcscat(g_NNTextScratchB, L"\n");
                    wchar_t systemName[0x100];
                    GetIDsStringWWithRawFallback((unsigned)system->GetStridName(),
                                                 systemName, 0x100);
                    _swprintf(g_NNTextScratchB + wcslen(g_NNTextScratchB), g_NNTextScratchA,
                              systemName);
                }
                wcscat(g_NNTextScratchB, L"\n");
                wcscat(g_NNTextScratchB, sector);
            }

            // The row's text in the idle colour, both shown.
            m_ObjectiveText[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB),
                                            0);
            m_ObjectiveText[row]->SetProperty(WIN_PROP_COLOUR,
                                            reinterpret_cast<uintptr_t>(&g_NNPaletteCyan),
                                            1);
            m_ObjectiveText[row]->Show();
            m_MissionObjective[row]->Show();
            ++row;
            if (row >= 3)
                return;
        }

        // The rows left, hidden.
        for (; row < 3; ++row)
        {
            m_ObjectiveText[row]->Hide();
            m_MissionObjective[row]->Hide();
        }
        return;
    }

    // The best path. The loop runs over five times the waypoint count
    // (retail's bound; the records past the end are null and skipped). Kind 9 is not listed
    // and not counted; the rows before m_ObjectiveFirstRow only advance the stop number.
    int const total = BestPathGetWaypointCount() * 5;
    int listed = 0;
    int stopNumber = 1;
    for (int index = 0; index < total; ++index)
    {
        BestPathWaypoint* const waypoint = BestPathGetWaypoint(index);
        if (waypoint == nullptr)
            continue;
        unsigned const kind = waypoint->m_ObjectiveState & OBJECTIVE_STATE_MASK;
        if (kind != OBJECTIVE_STATE_NO_NUMBER)
            ++listed;
        if (index < m_ObjectiveFirstRow)
        {
            if (kind == OBJECTIVE_STATE_NUMBERED)
                ++stopNumber;
            continue;
        }
        if (kind == OBJECTIVE_STATE_NO_NUMBER || row >= 3)
            continue;

        if (kind == OBJECTIVE_STATE_NUMBERED)
        {
            GetIDsStringWWithRawFallback(IDS_OBJECTIVE_N, g_NNTextScratchA, g_NNTextScratchCapacity);
            _swprintf(g_NNTextScratchB, g_NNTextScratchA, stopNumber);
            ++stopNumber;
        }
        else
        {
            GetIDsStringWWithRawFallback(0x331c, g_NNTextScratchB, g_NNTextScratchCapacity);
        }
        FmtStrSprintf(&waypoint->m_Marker, g_NNTextScratchA, g_NNTextScratchCapacity);
        wcscat(g_NNTextScratchB, g_NNTextScratchA);
        m_ObjectiveText[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
        m_ObjectiveText[row]->Show();
        m_MissionObjective[row]->Show();
        ++row;
    }

    for (; row < 3; ++row)
    {
        m_ObjectiveText[row]->Hide();
        m_MissionObjective[row]->Hide();
    }

    // The scroll range over the listed records.
    int firstScroll = listed - 3;
    if (firstScroll < 0)
        firstScroll = 0;
    m_ObjectiveScroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(listed - 1));
    if (firstScroll == 0)
        m_ObjectiveScroll->Disable();
    else
        m_ObjectiveScroll->Enable();
    if (m_ObjectiveFirstRow >= listed)
        m_ObjectiveFirstRow = 0;
}

void CNeuroNetNavMap::SetFilterMode(int mode)
{
    // FUN_004a0220.
    // The known-base rows (and their titles) take property 0x24 = mode 7.
    uintptr_t const baseList = mode == NAV_MAP_FILTER_BASE_LIST ? 1 : 0;
    for (int index = 0; index < 15; ++index)
    {
        m_BaseTexts[index]->SetProperty(TEXT_PROP_CLICKABLE, baseList, 0);
        m_BaseSystemTexts[index]->SetProperty(TEXT_PROP_CLICKABLE, baseList, 0);
    }
    m_BaseTitleText->SetProperty(TEXT_PROP_CLICKABLE, baseList, 0);
    m_SystemTitleText->SetProperty(TEXT_PROP_CLICKABLE, baseList, 0);

    // Leaving an info-card mode (6 / 7) closes the card and brings back
    // what it covered.
    if (g_NavMapFilterMode == NAV_MAP_FILTER_INFO_CARD || g_NavMapFilterMode == NAV_MAP_FILTER_BASE_LIST)
    {
        m_InfoCard->m_Flags = (unsigned char)(m_InfoCard->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_CloseInfocardButton->m_Flags = (unsigned char)(m_CloseInfocardButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_CloseInfocardText->m_Flags = (unsigned char)(m_CloseInfocardText->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
        {
            for (int index = 0; index < 4; ++index)
                m_FactionLabels[index]->Show();
        }
        else
        {
            m_PhysicalFilter->m_Flags = (unsigned char)(m_PhysicalFilter->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
            m_PoliticalFilter->m_Flags = (unsigned char)(m_PoliticalFilter->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
            m_PatrolFilter->m_Flags = (unsigned char)(m_PatrolFilter->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
            m_LegendFilter->m_Flags = (unsigned char)(m_LegendFilter->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
            m_BaseListFilter->m_Flags = (unsigned char)(m_BaseListFilter->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
            m_MineableFilter->m_Flags = (unsigned char)(m_MineableFilter->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
            m_LabelButton->m_Flags = (unsigned char)(m_LabelButton->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
            if (!m_MissionZoneIDs.empty())
                m_MissionFilter->m_Flags = (unsigned char)(m_MissionFilter->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        }
    }

    // The new mode and the toggles' pressed state.
    g_NavMapFilterMode = mode;
    m_PhysicalFilter->SetProperty(WIN_PROP_LIT, g_NavMapFilterMode == NAV_MAP_FILTER_PHYSICAL ? 1 : 0, 0);
    m_PoliticalFilter->SetProperty(WIN_PROP_LIT, g_NavMapFilterMode == NAV_MAP_FILTER_POLITICAL ? 1 : 0, 0);
    m_PatrolFilter->SetProperty(WIN_PROP_LIT, g_NavMapFilterMode == NAV_MAP_FILTER_PATROL ? 1 : 0, 0);
    m_MissionFilter->SetProperty(WIN_PROP_LIT, g_NavMapFilterMode == NAV_MAP_FILTER_MISSION ? 1 : 0, 0);
    m_LegendFilter->SetProperty(WIN_PROP_LIT, g_NavMapFilterMode == NAV_MAP_FILTER_LEGEND ? 1 : 0, 0);
    m_BaseListFilter->SetProperty(WIN_PROP_LIT, g_NavMapFilterMode == NAV_MAP_FILTER_BASE_LIST ? 1 : 0, 0);
    m_MineableFilter->SetProperty(WIN_PROP_LIT, g_NavMapFilterMode == NAV_MAP_FILTER_MINEABLE ? 1 : 0, 0);

    // The zone filters only in the political / patrol modes.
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

    // Mode 6 (the info card) hides the filter row.
    if (g_NavMapFilterMode == NAV_MAP_FILTER_INFO_CARD)
    {
        m_PhysicalFilter->m_Flags = (unsigned char)(m_PhysicalFilter->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_PoliticalFilter->m_Flags = (unsigned char)(m_PoliticalFilter->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_PatrolFilter->m_Flags = (unsigned char)(m_PatrolFilter->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_MissionFilter->m_Flags = (unsigned char)(m_MissionFilter->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_LegendFilter->m_Flags = (unsigned char)(m_LegendFilter->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_BaseListFilter->m_Flags = (unsigned char)(m_BaseListFilter->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_MineableFilter->m_Flags = (unsigned char)(m_MineableFilter->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_LabelButton->m_Flags = (unsigned char)(m_LabelButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    }

    // The title (the mode indexes DAT_00611c84 unchecked, as in retail).
    m_FilterTitle->SetProperty(TEXT_PROP_SET_IDS, g_NavMapFilterTitleIDs[g_NavMapFilterMode], 0);
}

void CNeuroNetNavMap::RefreshMissionZones()
{
    // FUN_004a0580.
    m_ShadeRecheckTimer = 1.0f; // DAT_005d2ed0

    m_MissionZoneIDs.clear();

    // Every 'Z' token of every best-path waypoint, appended. The record is
    // dereferenced without a null test (the index stays below the count).
    int const count = BestPathGetWaypointCount();
    for (int index = 0; index < count; ++index)
    {
        for (FmtStr::Val const* token = BestPathGetWaypoint(index)->m_Marker.m_Head;
             token != nullptr; token = token->m_Next)
        {
            if (token->m_TypeTag == FmtStr::TAG_ZONE_ID)
                m_MissionZoneIDs.push_back(token->value);
        }
    }

    // In the system view (and with no transition running) the mission
    // filter shows only with zones; the mission mode falls back to physical without them.
    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE || m_Transition != 0)
        return;

    unsigned char const noZones = m_MissionZoneIDs.empty() ? 1 : 0;
    m_MissionFilter->SetProperty(WIN_PROP_HIDE, noZones, 0);
    if (noZones != 0 && g_NavMapFilterMode == NAV_MAP_FILTER_MISSION)
        SetFilterMode(NAV_MAP_FILTER_PHYSICAL);
}
