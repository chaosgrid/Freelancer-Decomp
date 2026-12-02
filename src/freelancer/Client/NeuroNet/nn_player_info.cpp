// The player information sheet: Create, the statistics and faction rows, drawing and the
// click handling. See nn_player_info.h.
//
// Retail: freelancer.exe, class NN_PlayerInfo.

#include "NeuroNet/nn_player_info.h"

#include "Core/player_state.h" // GetPlayerRepVibeRetail (FUN_004c4670, the player's
                                    // vibe DAT_0061226c), GetPlayerVisitFlagsRetail
                                    // (FUN_004c4da0), SetPlayerVisitFlagsRetail (FUN_004c4e00)
#include "Core/game_options.h"           // GetGameOption (FUN_005792b0)
#include "Core/globals.h"                // GetClientFrameTimeCapped (FUN_0042d680)
#include "Space/HUD/hud_target.h"             // HUDReputationBand (FUN_0045a6e0)
#include "Common/Fonts/ids_rdl.h"                // LoadIDsIntoRdl (FUN_0057da40), RdlAppendNode
#include "Common/Fonts/ids_strings.h"            // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Network/login_mgr.h"              // g_Server (DAT_0067ecd0)
#include "Common/misc_util.h"              // FormatGroupedNumber (FUN_004779a0)
#include "NeuroNet/Economy/nn_dealer.h"              // CNNDealer::ApplyPlayerStatsFeeling (FUN_00483f30)
#include "NeuroNet/nn_modal.h"               // NNMainButtonOnModalOpen (FUN_0045a460)
#include "NeuroNet/Controls/nn_text_scratch.h"        // g_NNTextScratchB (DAT_0066fc60), g_NNTextScratchCapacity
#include "NeuroNet/Controls/nn_ui_pulse.h"            // g_HUDChromeColorRGBA (DAT_00679bb4),
                                    // NNReputationColorARGB (FUN_0045a650),
                                    // NNUIPulseBlendFromARGB (FUN_00561f20)
#include "Space/player_spawn.h"           // GetPlayerConnectionID (DAT_00673344)
#include "Interface/rich_text_win.h"
#include "Space/Environment/star_sphere.h"            // Win3DBindModelview (FUN_00422690)
#include "Interface/UIPage/ui_scroll.h"
#include "Interface/win3d.h"                  // Win3DReparent (FUN_0059dd00), Win3DDeleteTree
                                    // (FUN_0043d2a0), Win3DGetCamera (DAT_0067dbf8)
#include "Interface/win3d_immediate.h"        // Win3DBegin / Win3DVertex3f / Win3DEnd / ...
#include "Interface/wire_controls.h"          // WireControlsJoinColumn (FUN_005a4b50)
#include "NeuroNet/Chat/chat_init.h"        // ChatTextStyle
#include "NeuroNet/Controls/nn_button_control.h"
#include "NeuroNet/Controls/nn_static_control.h"
#include "NeuroNet/Controls/nn_text_control.h"

#include "DALib.h"
#include "render/IRenderPipeline.h"
#include "render/rendcomp.h"

#include "common_archetype.h"       // Archetype::GetShip
#include "common_reputation.h"      // Reputation::get_id / get_name / get_info_card /
                                    // IsStoryFaction, Reputation::Vibe::GetAffiliation
#include "server_pub.h"          // IServer::RequestPlayerStats
#include "common_misc.h"            // SinglePlayer
#include "common_text.h"            // RenderDisplayList, StyleNode
#include "common_tstring.h"         // TString
#include "string_ids.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

// Retail DAT_00672180 -- WINFACTORY<NN_PlayerInfo> static (LAB_004a7820 -> FUN_004a9090; Create
// FUN_004a9100; atexit LAB_004a7840 -> FUN_00579380).
CNNPlayerInfoFactory g_NNPlayerInfoFactory("NN_PlayerInfo");

// DAT_006721bc
CNNPlayerInfo* g_NNPlayerInfo = nullptr;

// DAT_006721b0 / DAT_006721ac (-0.6f / 0.6f, static inits LAB_004a7800 / LAB_004a7810) are this
// TU's copies of a header float constant that nothing reads; the port has no counterpart.

namespace
{
    char const g_InfoWindowMesh[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp"; // 0x005ce994
    char const g_CloseButtonMesh[] = "Interface\\NeuroNet\\Inventory\\x.3db";            // 0x005d01d0
    char const g_UnfriendlyBarMesh[] =
        "Interface\\NeuroNet\\Inventory\\PSTAT_grandienthate.3db"; // 0x005d48e0
    char const g_FriendlyBarMesh[] =
        "Interface\\NeuroNet\\Inventory\\PSTAT_grandientlove.3db"; // 0x005d4890

    wchar_t const g_IntFormat[] = L"%d";                  // PTR_DAT_005d0ec4
    wchar_t const g_TimeFormat[] = L"%.02d:%.02d:%.02d"; // 0x005d49b4

    // Create's heading table (a stack array at 0x004a7e5a): the ids of each statistic, 1 for a
    // gap of 0.015, 0 ends it.
    unsigned const g_HeadingIDs[16] = {0x61d, 0x61e, 0x61f, 1,     0x64b, 0x641, 0x646, 0x647,
                                      0x648, 0x649, 1,     0x64a, 0x64c, 0x64d, 0x64e, 0};

    // Port-only helpers for the "%d" line every statistic of FUN_004a8820 spells out.
    void SetScratchText(CWinControl* control)
    {
        control->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
    }

    void SetIntText(CWinControl* control, int value)
    {
        _swprintf(g_NNTextScratchB, g_IntFormat, value);
        SetScratchText(control);
    }

    // The player's affiliation as FUN_004a8750 (0x004a8758) and the Draw (0x004a821f) read it:
    // -1 in single player, else Vibe::GetAffiliation of the player's vibe (its result is not
    // tested; Out stays -1 when it writes nothing).
    unsigned PlayerAffiliation()
    {
        unsigned affiliation = NO_AFFILIATION;
        if (!SinglePlayer())
        {
            int const playerVibe = GetPlayerRepVibeRetail(); // FUN_004c4670
            Reputation::Vibe::GetAffiliation(playerVibe, affiliation, false);
        }
        return affiliation;
    }

    // The head of the quad block Draw inlines twice (0x004a83cc and 0x004a852d): Bar's frame
    // (Win3D +0x3c orientation, +0xa8 + +0x60 position); the caller then gives the four corners.
    void BindBarFrame(CWinControl const* bar)
    {
        float frame[12];
        float const* const barOrientation = &bar->m_Orientation.e[0][0];
        for (int index = 0; index < 9; ++index)
            frame[index] = barOrientation[index];
        frame[9] = bar->m_Offset.x + bar->m_Position.x;
        frame[10] = bar->m_Offset.y + bar->m_Position.y;
        frame[11] = bar->m_Offset.z + bar->m_Position.z;
        Win3DBindModelview(nullptr, reinterpret_cast<Transform const*>(frame)); // FUN_00422690(0, &Transform)
        Win3DDisable(WIN3D_TEXTURE2D);          // FUN_00421ed0(0xde1)
        Win3DEnable(WIN3D_BLEND);               // FUN_00421dd0(0xbe2)
        Win3DSetBlendFunc(2, 4);                // FUN_004220c0
        Win3DColor4Ub(0, 0, 0, 0x0a);           // FUN_00421b70
        Win3DBegin(WIN3D_QUADS);                // FUN_00421670(8)
    }
}

CWin3D* CNNPlayerInfoFactory::Create(CWin3D* parent, void* payload)
{
    // FUN_004a9100: operator_new(0x428), the ctor inlined.
    CNNPlayerInfo* const window =
        new CNNPlayerInfo((unsigned char)reinterpret_cast<uintptr_t>(payload));
    window->m_ClassName = m_ClassName;
    if (!window->Create(parent, payload))
    {
        delete window;
        return nullptr;
    }
    return window;
}

CNNPlayerInfo::CNNPlayerInfo(unsigned char payloadByte)
    : m_CloseButton(nullptr)
    , m_PlayerStatsTitle(nullptr)
    , m_Scroll(nullptr)
    , m_FactionInfoCard(nullptr)
    , m_CloseInfocardButton(nullptr)
    , m_CloseInfocardText(nullptr)
    , m_FactionsAllocator(payloadByte)
    , m_FactionCount(0)
    , m_FirstRow(0)
    , m_StatsRequestTimer(0.0f)
{
    // Inlined into FUN_004a9100 (0x004a9143). Retail leaves the control pointers, +0x41c and
    // +0x424 unwritten until Create; the port zeroes them.
    for (int row = 0; row < 6; ++row)
    {
        m_FactionFrames[row] = nullptr;
        m_FactionNames[row] = nullptr;
        m_UnfriendlyBars[row] = nullptr;
        m_FriendlyBars[row] = nullptr;
    }
    for (int stat = 0; stat < 13; ++stat)
    {
        m_StatValues[stat] = nullptr;
        m_StatHeadings[stat] = nullptr;
    }

    // The "li_p_grp" group gets visit flags 0x41, told to the server.
    FixedString<16> groupName;
    groupName = "li_p_grp"; // 0x005d4848
    SetPlayerVisitFlagsRetail(Reputation::GetID(groupName), 0x41, true); // FUN_004c4e00

    g_NNPlayerInfo = this;
}

CNNPlayerInfo::~CNNPlayerInfo()
{
    // FUN_004a7870.
    g_NNPlayerInfo = nullptr;
}

bool CNNPlayerInfo::Create(CWin3D* newParent, void* data)
{
    // FUN_004a78c0 (RET 8).
    SetMesh(g_InfoWindowMesh, 0);
    WinControlHalfExtentsFromMesh(&m_HalfExtents, &m_MeshHolder); // FUN_005a1340

    {
        Vector const position = {0.405f, 0.239f, 0.0f}; // 0x3ecf5c29, 0x3e74bc6a
        Vector const half = {0.018f, 0.018f, 0.0f};     // 0x3c9374bc
        m_CloseButton = CreateButtonControl("PlayerInfoCloseButton", g_CloseButtonMesh, nullptr,
                                          "ui_select_item", nullptr, &position, nullptr, &half, 0, 0,
                                          0, 0, IDS_TIP_CLOSE, 0, 0);
    }
    // ids 0x3a3 "PLAYER STATUS"
    {
        Vector const position = {-0.418f, 0.257f, 0.0f}; // 0xbed60419, 0x3e839581
        CreateTextControl("PlayerInfoMainTitle", "PageHeader", &position, nullptr, 0.839f, 0.03f,
                          1.65f, IDS_PLAYER_STATUS, 1, 0, 1);
    }
    // ids 0x632 "REPUTATION"
    {
        Vector const position = {-0.405f, 0.21f, 0.0f}; // 0xbecf5c29, 0x3e570a3d
        CreateTextControl("PlayerInfoTitle", "SubHeader", &position, nullptr, 0.35f, 0.03f, 1.65f,
                          IDS_REPUTATION, 1, 0, 1);
    }
    // ids 0x640 "STATS"
    {
        Vector const position = {0.009f, 0.21f, 0.0f}; // 0x3c1374bc
        m_PlayerStatsTitle = CreateTextControl("PlayerStatsTitle", "SubHeader", &position, nullptr,
                                             0.355f, 0.03f, 1.65f, IDS_STATS, 1, 0, 1);
    }
    // The infocard, created invisible.
    {
        Vector const position = {0.01f, 0.172f, 0.0f}; // 0x3c23d70a, 0x3e3020c5
        m_FactionInfoCard = CreateRichTextWin("FactionInfoCard", 0.384f, 0.34f, &position, true);
        m_FactionInfoCard->m_Flags = (unsigned char)(m_FactionInfoCard->m_Flags & ~WIN3D_VISIBLE);
    }
    // ids 0x32b "Close the Infocard."
    {
        Vector const position = {0.2f, -0.21f, 0.0f};   // 0x3e4ccccd, 0xbe570a3d
        Vector const half = {0.133f, 0.026f, 0.0f};     // 0x3e083127, 0x3cd4fdf4
        m_CloseInfocardButton = CreateWireButtonControl("NavMapCloseInfocardButton",
                                                      "ui_select_item", &position, &half, 0, 0,
                                                      IDS_TIP_CLOSE_THE_INFOCARD, 0, 0);
    }
    // ids 0x3a1 "CLOSE"; both hidden.
    {
        Vector const position = {0.07f, -0.19f, 0.0f}; // 0x3d8f5c29, 0xbe428f5c
        m_CloseInfocardText = CreateTextControl("NavMapCloseInfocardText", "ButtonText", &position,
                                              nullptr, 0.262f, 0.03f, 1.9f, IDS_CLOSE, 1, 0, 1);
    }
    m_CloseInfocardButton->m_Flags = (unsigned char)(m_CloseInfocardButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    m_CloseInfocardText->m_Flags = (unsigned char)(m_CloseInfocardText->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));

    // Six faction rows.
    char controlName[0x80];
    for (int row = 0; row < 6; ++row)
    {
        // The row's base Y (DAT_005d4958 / DAT_005d4954), kept extended for the frame and stored
        // as a float for the rest.
        double const rowY = (double)(-0.01f) -
                            (double)row * (double)0.068f;
        float const rowYf = (float)rowY;

        sprintf(controlName,"PlayerInfoFactionFrame%d", row);
        {
            Vector const position = {-0.231f,               
                                     (float)(rowY + (double)0.149f),
                                     0.0f}; // DAT_005d2c10
            Vector const half = {0.173f, 0.034f, 0.0f}; // 0x3e3126e9, 0x3d0b4396
            m_FactionFrames[row] = CreateWireButtonControl(controlName,"ui_item_select", &position, &half,
                                                         0, 0, 0, 0, 0);
        }

        sprintf(controlName,"PlayerInfoFactionName%d", row);
        {
            Vector const position = {
                NNFloatBits(0xbe666667),                        
                (float)((double)rowYf + (double)0.16f),
                0.0f}; // DAT_005d4938
            m_FactionNames[row] = CreateTextControl(controlName,"ItemName", &position, nullptr, 0.358f,
                                                  0.04f, 1.5f, 0, 1, 0, 0);
        }

        // Shared by both bars (0.134f is 0x005d4918).
        float const barY =
            (float)((double)rowYf + (double)0.134f);
        Vector const half = {0.061f, 0.014f, 0.0f}; // 0x3d79db23, 0x3c656042
        Vector const zero = {0.0f, 0.0f, 0.0f};

        sprintf(controlName,"PlayerInfoUnfriendlyBar%d", row);
        {
            Vector const position = {-0.292f, barY, 0.0f}; // 0xbe958106
            m_UnfriendlyBars[row] = CreateStaticControl(controlName,g_UnfriendlyBarMesh, &position, nullptr,
                                                      &half, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, &zero);
        }
        // The HUD chrome colour with a third of its alpha, as both of property 0x18's arguments.
        unsigned char colour[4];
        memcpy(colour, g_HUDChromeColorRGBA, sizeof(colour)); // DAT_00679bb4
        colour[3] = (unsigned char)(colour[3] / 3);
        m_UnfriendlyBars[row]->SetProperty(STATIC_PROP_COLOURS, reinterpret_cast<uintptr_t>(colour),
                                         reinterpret_cast<uintptr_t>(colour));

        sprintf(controlName,"PlayerInfofriendlyBar%d", row);
        {
            Vector const position = {NNFloatBits(0xbe2e7d57), barY, 0.0f}; // -0.1704 + 1 ulp
            m_FriendlyBars[row] = CreateStaticControl(controlName,g_FriendlyBarMesh, &position, nullptr,
                                                    &half, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, &zero);
        }
        m_FriendlyBars[row]->SetProperty(STATIC_PROP_COLOURS, reinterpret_cast<uintptr_t>(colour),
                                       reinterpret_cast<uintptr_t>(colour));
    }

    {
        Vector const position = {-0.045f, 0.176f, 0.0f}; // 0xbd3851ec, 0x3e343958
        m_Scroll = CreateUIScroll("PlayerInfoScroll", &position, 0.019f, 0.412f, 0, 5, 6, 0);
    }

    // The heading / value pairs, top down from 0.19. Outside single player the worth and
    // next-level pairs (table entries 1 and 2) are hidden and take no room.
    float y = 0.0f;
    int pair = 0;
    unsigned tableIndex = 0;
    unsigned ids = g_HeadingIDs[0];
    while (ids != 0)
    {
        if (ids == 1)
        {
            y = (float)((double)y + (double)0.015f);
        }
        else
        {
            // DAT_005d4248 / DAT_005d011c, stored once as a float.
            float const pairY = (float)(
                (double)0.19f - (double)y - (double)0.03f);

            sprintf(controlName,"PlayerInfoHeading%d", pair);
            Vector const headingPosition = {0.19f, pairY, 0.0f}; // 0x3e428f5c
            CWinControl* const heading = CreateTextControl(controlName,"ItemName", &headingPosition,
                                                          nullptr, 0.358f, 0.04f, 1.5f, ids, 0,
                                                          0, 0);
            m_StatHeadings[pair] = heading;

            sprintf(controlName,"PlayerInfoStat%d", pair);
            Vector const statPosition = {0.38f, pairY, 0.0f}; // 0x3ec28f5c
            m_StatValues[pair] = CreateTextControl(controlName,"ItemName", &statPosition, nullptr, 0.188f,
                                                 0.04f, 1.5f, 0, 0, 0, 0);

            if (!SinglePlayer() && (tableIndex == 1 || tableIndex == 2))
            {
                heading->m_Flags = (unsigned char)(heading->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
                m_StatValues[pair]->m_Flags = (unsigned char)(m_StatValues[pair]->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
            }
            else
            {
                y = (float)((double)y + (double)0.03f);
            }
            ++pair;
        }
        ++tableIndex;
        ids = g_HeadingIDs[tableIndex];
    }

    m_Scroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(-1));
    m_FactionCount = 0;
    SetOffset(0.0f, 0.0f, 0.0f); // slot 31
    SetPosition(&m_Position);       // slot 5
    m_StatsRequestTimer = 1.0f;
    return CWin3D::Create(newParent, data); // FUN_004b5060
}

intptr_t CNNPlayerInfo::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_004a80e0 (RET 0xc).
    if (msg == WIN_NOTIFY_SCROLL_VALUE)
    {
        if (a != reinterpret_cast<uintptr_t>(m_Scroll))
            return 0;
        m_FirstRow = (int)b;
        return 1;
    }
    if (msg != WIN_NOTIFY_CLICK)
        return 0;

    if (a == reinterpret_cast<uintptr_t>(m_CloseButton))
    {
        NNMainButtonOnModalOpen(); // FUN_0045a460
        return 1;
    }

    if (a == reinterpret_cast<uintptr_t>(m_CloseInfocardButton))
    {
        // Every statistic shown again (outside single player not the worth and next-level
        // pairs).
        m_FactionInfoCard->m_Flags = (unsigned char)(m_FactionInfoCard->m_Flags & ~WIN3D_VISIBLE);
        m_CloseInfocardButton->m_Flags = (unsigned char)(m_CloseInfocardButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_CloseInfocardText->m_Flags = (unsigned char)(m_CloseInfocardText->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        for (int stat = 0; stat < 13; ++stat)
        {
            if (SinglePlayer() || (stat != 1 && stat != 2))
            {
                m_StatValues[stat]->m_Flags = (unsigned char)(m_StatValues[stat]->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
                m_StatHeadings[stat]->m_Flags =
                    (unsigned char)(m_StatHeadings[stat]->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
            }
        }
        m_PlayerStatsTitle->SetProperty(TEXT_PROP_SET_IDS, 0x640, 0);
        return 1;
    }

    for (int row = 0; row < 6; ++row)
    {
        if (a == reinterpret_cast<uintptr_t>(m_FactionFrames[row]))
        {
            ShowFactionInfocard(m_FirstRow + row);
            return 1;
        }
    }
    return 0;
}

bool CNNPlayerInfo::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // LAB_00475430 (RET 0xc) -- the body NN_Help's slot 23 (nn_help.cpp) is folded with.
    if (msg != WIN_MSG_HIDE)
        return CWinControl::ProcessMessage(msg, a, b); // FUN_005a0840

    // No parent test.
    Win3DReparent(this, nullptr); // FUN_0059dd00
    Win3DDeleteTree(this); // FUN_0043d2a0, inlined in retail
    return true;
}

void CNNPlayerInfo::Draw()
{
    // LAB_004a8200 (slot 13).
    if (GetGameOption(GAME_OPT_HUD) == 0) // FUN_005792b0(10)
        return;

    unsigned const affiliation = PlayerAffiliation();

    for (int row = 0; row < 6; ++row)
    {
        int const index = m_FirstRow + row;
        if (index >= m_FactionCount)
        {
            m_FactionNames[row]->m_Flags = (unsigned char)(m_FactionNames[row]->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
            m_FactionFrames[row]->m_Flags =
                (unsigned char)(m_FactionFrames[row]->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
            m_UnfriendlyBars[row]->m_Flags =
                (unsigned char)(m_UnfriendlyBars[row]->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
            m_FriendlyBars[row]->m_Flags = (unsigned char)(m_FriendlyBars[row]->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
            continue;
        }
        m_FactionNames[row]->m_Flags = (unsigned char)(m_FactionNames[row]->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        m_FactionFrames[row]->m_Flags = (unsigned char)(m_FactionFrames[row]->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        m_UnfriendlyBars[row]->m_Flags = (unsigned char)(m_UnfriendlyBars[row]->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        m_FriendlyBars[row]->m_Flags = (unsigned char)(m_FriendlyBars[row]->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);

        NNPlayerInfoFaction const& faction = m_Factions.data()[index];

        m_FactionNames[row]->SetProperty(TEXT_PROP_SET_IDS, Reputation::GetName(faction.groupID), 0);

        // The colour by attitude, pulsed for the player's own group.
        unsigned long colour = 0;
        NNReputationColorARGB(&colour, faction.attitude); // FUN_0045a650
        if (affiliation == faction.groupID)
        {
            unsigned long pulsed = 0;
            NNUIPulseBlendFromARGB(&pulsed, colour); // FUN_00561f20
            colour = pulsed;
        }
        m_FactionNames[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);

        // The frame's caption: 0x634 "FRIENDLY", 0x636 "HOSTILE", 0x635 "NEUTRAL".
        int const band = HUDReputationBand(faction.attitude); // FUN_0045a6e0
        unsigned captionIDs = 0x635;
        if (band == 4)
            captionIDs = 0x634;
        else if (band == 0)
            captionIDs = 0x636;
        m_FactionFrames[row]->SetProperty(WIN_PROP_TOOL_TIP, captionIDs, 0);
    }

    WireControlsJoinColumn(m_FactionFrames, 6); // FUN_005a4b50
    CWinControl::Draw();                       // FUN_005a0760

    // Each visible row's bar is darkened past its attitude.
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    for (int row = 0; row < 6; ++row)
    {
        int const index = m_FirstRow + row;
        if (index >= m_FactionCount)
            continue;
        NNPlayerInfoFaction const& faction = m_Factions.data()[index];

        // The unfriendly bar only when the attitude is below 0.0f (DAT_005c7474); unordered
        // takes the friendly one.
        CWinControl* bar = nullptr;
        if (faction.attitude < 0.0f)
        {
            // The quad from X to the left end.
            bar = m_UnfriendlyBars[row];
            float const halfX = bar->m_HalfExtents.x;
            float const halfY = bar->m_HalfExtents.y;
            float const x = (float)(
                (double)halfX +
                (double)(halfX + halfX) * (double)faction.attitude);
            pipe->SetRenderState(D3DRS_ZENABLE, 1);
            pipe->SetRenderState(D3DRS_ZFUNC, 8);
            pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
            BindBarFrame(bar);
            Win3DVertex3f(x, halfY, 0.001f); // FUN_00421cc0
            Win3DVertex3f(x, -halfY, 0.001f);
            Win3DVertex3f(-halfX, -halfY, 0.001f);
            Win3DVertex3f(-halfX, halfY, 0.001f);
            Win3DEnd(); // FUN_00421690
        }
        else
        {
            // The quad from -X to the right end.
            bar = m_FriendlyBars[row];
            float const halfX = bar->m_HalfExtents.x;
            float const halfY = bar->m_HalfExtents.y;
            float const x = (float)(
                (double)halfX -
                (double)(halfX + halfX) * (double)faction.attitude);
            pipe->SetRenderState(D3DRS_ZENABLE, 1);
            pipe->SetRenderState(D3DRS_ZFUNC, 8);
            pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
            BindBarFrame(bar);
            Win3DVertex3f(-x, halfY, 0.001f);
            Win3DVertex3f(-x, -halfY, 0.001f);
            Win3DVertex3f(halfX, -halfY, 0.001f);
            Win3DVertex3f(halfX, halfY, 0.001f);
            Win3DEnd();
        }

        pipe->SetRenderState(D3DRS_ZFUNC, 4);
        DALib::g_Renderer->RenderInstance(Win3DGetCamera(), bar->m_MeshHolder.m_EngineInstance, 1.0f, 0,
                               nullptr, nullptr); // IRenderer2 +0x1c, &DAT_0067dbf8
    }

    // The sum is stored as a float but the compare uses the extended sum; once a second the
    // server is asked for the stats (IServer slot 73 with a zero dword).
    double const timer =
        GetClientFrameTimeCapped() + (double)m_StatsRequestTimer; // FUN_0042d680
    m_StatsRequestTimer = (float)timer;
    if (!(timer > 1.0))
        return;

    m_StatsRequestTimer = (float)(timer - 1.0);
    unsigned request = 0;
    g_Server->RequestPlayerStats(GetPlayerConnectionID(),
                                 reinterpret_cast<unsigned char*>(&request), 4);
}

void CNNPlayerInfo::SortFactions()
{
    // FUN_004a8750 (thiscall).
    unsigned const affiliation = PlayerAffiliation();

    // Bubble sort; the affiliation's key is 10.0f (DAT_005d49b0) higher, compared on the x87
    // stack. A pair swaps only when the first is greater (not when equal or unordered).
    bool sorted = false;
    while (!sorted)
    {
        sorted = true;
        for (int pair = 0; pair < m_FactionCount - 1; ++pair)
        {
            NNPlayerInfoFaction* const first = &m_Factions.data()[pair];
            NNPlayerInfoFaction* const second = &m_Factions.data()[pair + 1];
            double firstKey = (double)first->attitude;
            double secondKey = (double)second->attitude;
            if (first->groupID == affiliation)
                firstKey += (double)10.0f;
            if (second->groupID == affiliation)
                secondKey += (double)10.0f;
            if (!(firstKey > secondKey))
                continue;

            NNPlayerInfoFaction const saved = *first;
            *first = *second;
            *second = saved;
            sorted = false;
        }
    }
}

void CNNPlayerInfo::OnPlayerStats(NNPlayerStatsBlock const* stats,
                                 NNPlayerStatsShipKills const* shipKills,
                                 PlayerStatsRepEntry const* reputations)
{
    // FUN_004a8820 (thiscall, RET 0xc).
    SetIntText(m_StatValues[6], stats->systemsVisited);  // +0x3b0
    SetIntText(m_StatValues[7], stats->basesVisited);    // +0x3b4
    SetIntText(m_StatValues[8], stats->jumpHolesFound);  // +0x3b8

    {
        int const totalSeconds = (int)stats->totalTimeSeconds;
        int const seconds = totalSeconds % 60;
        int const totalMinutes = totalSeconds / 60;
        int const minutes = totalMinutes % 60;
        int const hours = totalMinutes / 60;
        _swprintf(g_NNTextScratchB, g_TimeFormat, hours, minutes, seconds);
        SetScratchText(m_StatValues[5]); // +0x3ac
    }

    // Kills by the ship's type bits (Archetype +0x10); a ship archetype that does not resolve
    // counts nowhere.
    int freighters = 0;
    int transports = 0;
    int battleships = 0;
    int fighters = 0;
    for (int entry = 0; entry < stats->shipKillCount; ++entry)
    {
        NNPlayerStatsShipKills const& kills = shipKills[entry];
        Archetype::CShipArchetype const* const shipArch = Archetype::GetShip(kills.shipArchID);
        if (shipArch == nullptr)
            continue;
        unsigned const type = shipArch->m_ObjectType;
        if ((type & OBJ_FREIGHTER) != 0)
            freighters += kills.count;
        else if ((type & OBJ_TRANSPORT) != 0)
            transports += kills.count;
        else if ((type & (OBJ_CRUISER | OBJ_CAPITAL)) != 0)
            battleships += kills.count;
        else
            fighters += kills.count;
    }

    SetIntText(m_StatValues[9], fighters);     // +0x3bc
    SetIntText(m_StatValues[10], freighters);  // +0x3c0
    SetIntText(m_StatValues[11], transports);  // +0x3c4
    SetIntText(m_StatValues[12], battleships); // +0x3c8
    SetIntText(m_StatValues[4], battleships + transports + freighters + fighters); // +0x3a8

    SetIntText(m_StatValues[3], stats->totalMissions); // +0x3a4
    SetIntText(m_StatValues[0], stats->level);         // +0x398
    FormatGroupedNumber(g_NNTextScratchB, stats->worth, -1); // FUN_004779a0
    SetScratchText(m_StatValues[1]);                   // +0x39c

    // ids 0x3e4 "Max Level" / 0x620 "Mission".
    int const requirement = stats->nextLevelRequirement;
    if (requirement == 0x7fffffff)
        GetIDsStringWWithRawFallback(IDS_MAX_LEVEL, g_NNTextScratchB, g_NNTextScratchCapacity);
    else if (requirement > 0)
        FormatGroupedNumber(g_NNTextScratchB, requirement, -1);
    else
        GetIDsStringWWithRawFallback(IDS_PLAYER_INFO_MISSION, g_NNTextScratchB, g_NNTextScratchCapacity);
    SetScratchText(m_StatValues[2]); // +0x3a0

    // The faction list: each visited group (visit flags bit 0) that is no story faction.
    m_Factions.clear();
    m_FactionCount = 0;
    for (int entry = 0; entry < stats->reputationCount; ++entry)
    {
        PlayerStatsRepEntry const& rep = reputations[entry];
        unsigned char visitFlags = 0;
        if (!GetPlayerVisitFlagsRetail(rep.groupID, &visitFlags, 0, 1))
            continue;
        if ((visitFlags & 1) == 0)
            continue;
        if (Reputation::IsStoryFaction(rep.groupID))
            continue;
        NNPlayerInfoFaction faction;
        faction.groupID = rep.groupID;
        faction.attitude = rep.feeling;
        m_Factions.push_back(faction); // FUN_004e5fc0
        ++m_FactionCount;
    }

    SortFactions();
    m_Scroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(m_FactionCount - 1));
}

void CNNPlayerInfo::ShowFactionInfocard(int row)
{
    // FUN_004a8e80 (thiscall, RET 4).
    if (m_Factions.empty())
        return;
    // Row is not tested against the count (0x004a8ec1).
    unsigned const groupID = m_Factions.data()[row].groupID;
    unsigned const infoCard = Reputation::GetInfoCard(groupID);
    if (infoCard == 0)
        return;

    m_PlayerStatsTitle->SetProperty(TEXT_PROP_SET_IDS, Reputation::GetName(groupID), 0);

    for (int stat = 0; stat < 13; ++stat)
    {
        m_StatValues[stat]->m_Flags = (unsigned char)(m_StatValues[stat]->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_StatHeadings[stat]->m_Flags = (unsigned char)(m_StatHeadings[stat]->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    }
    m_FactionInfoCard->m_Flags = (unsigned char)(m_FactionInfoCard->m_Flags | WIN3D_VISIBLE);
    m_CloseInfocardButton->m_Flags = (unsigned char)(m_CloseInfocardButton->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    m_CloseInfocardText->m_Flags = (unsigned char)(m_CloseInfocardText->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);

    RenderDisplayList card;
    {
        CStyleNode style(TEXT_STYLE_BODY);
        RdlAppendNode(card, style.Clone()); // vt+0x1c, FUN_0046ea00
    }
    LoadIDsIntoRdl(infoCard, card);        // FUN_0057da40
    m_FactionInfoCard->ClearContent();       // FUN_0057b370
    m_FactionInfoCard->AppendContent(card);  // FUN_0057b3e0
    m_FactionInfoCard->SetScrollOrigin(0, 0); // FUN_005798b0
}

void NNPlayerInfoOnPlayerStats(unsigned char const* stats, void const* shipKills,
                               void const* reputations)
{
    // FUN_004a8e40.
    NNPlayerStatsBlock const* const block = reinterpret_cast<NNPlayerStatsBlock const*>(stats);
    PlayerStatsRepEntry const* const repTable =
        static_cast<PlayerStatsRepEntry const*>(reputations);

    if (g_NNPlayerInfo != nullptr)
    {
        g_NNPlayerInfo->OnPlayerStats(block,
                                      static_cast<NNPlayerStatsShipKills const*>(shipKills),
                                      repTable);
        return;
    }
    // FUN_00483f30 with [Stats+0x30] and the reputation table.
    CNNDealer::ApplyPlayerStatsFeeling(block->reputationCount, repTable);
}
