// The NeuroNet bar: Create, the per-frame update, the slide-out and panel opening, drawing and
// the property handlers. See nn_main_button.h.
//
// Retail: freelancer.exe, Client\nn\NN_MainButton.cpp, class NN_MainButton.

#include "NeuroNet/nn_main_button.h"

#include "Common/Graphics/client_mesh_load.h"    // CClientMeshHolder::ReleaseWithAnim (FUN_0059eee0), CClientMeshHolder::LoadFromPath (FUN_0059ec80)
#include "Core/globals.h"             // IsClientServerTickPaused (FUN_0042d730), GetClientFrameTimeCapped (FUN_0042d680)
#include "Interface/event_handler.h" // HUDPostCommand (FUN_005763b0), Hud{Push,Remove}CancelHandler
#include "Space/HUD/hud_target.h"          // HUDIsMousePickBlocked (FUN_0045a740)
#include "GameFlow/location_controller.h"  // IsClientLocationInTransition (DAT_00668761)
#include "Common/mouse.h"       // Get/SetClientMouseCursorDrawFlag (FUN_0041dd90 / FUN_0041dda0), MouseSetCursor
#include "Network/login_mgr.h"           // g_Server (DAT_0067ecd0)
#include "Interface/ui_sounds.h"        // PlayOrRewindUISoundSlot (FUN_005645c0)
#include "GameFlow/nav_bar.h"             // NavBarCloseService (FUN_004424f0)
#include "NeuroNet/nn_messaging.h"        // NNVoiceTick (FUN_00489e00)
#include "NeuroNet/nn_modal.h"            // g_NNMainButton, g_NNScreenUp, NNFloatBits
#include "NeuroNet/NavMap/nn_navmap.h"           // NavMapPostPendingOpen (FUN_004a2a80)
#include "NeuroNet/Controls/nn_button_control.h"
#include "NeuroNet/Controls/nn_static_control.h"
#include "NeuroNet/Missions/nn_story_star.h"       // StoryStarTick (FUN_004bc990), StoryStarRequeueLastObjective
#include "NeuroNet/Economy/nn_trade.h"            // g_NNTrade (DAT_006724b4)
#include "NeuroNet/Controls/nn_ui_pulse.h"         // g_NNPaletteRed (DAT_00679ba8)
#include "Space/player_spawn.h"        // GetPlayerConnectionID (DAT_00673344)
#include "Space/space_letterbox.h"     // SetLetterboxTarget (FUN_0041a0f0), IsLetterboxVisible (FUN_0041a3e0)
#include "Interface/win3d.h"               // Win3DFindByName, Win3DReparent, Win3DDeleteTree, Win3DDrawChildrenOf
#include "Interface/win_factory.h"         // WINFACTORY, WinFactoryCreate (FUN_0059db20)

#include "DALib.h"
#include "common_csys.h"         // Acquire3DMathEngine (FUN_005b73e0)
#include "server_pub.h"       // IServer
#include "common_misc.h"         // SinglePlayer
#include "engine/engbase.h"
#include "x86math.h"
#include "string_ids.h"

#include <string.h>
#include <windows.h>

unsigned char g_NNKeepPanelOpen = 0; // DAT_0066d359

// Retail DAT_0066d39c -- WINFACTORY<NN_MainButton> static (LAB_0045b6d0 -> FUN_0045dce0; Create
// FUN_0045dd50; atexit LAB_0045b6f0 -> FUN_00579380).
CWinfactory<CNNMainButton> g_NNMainButtonFactory("NN_MainButton");

namespace
{
    // DAT_0066d3ec -- MakeScaledBackground's lazily acquired 3DMathEngine (FUN_005b73e0).
    CI3DMathEngine* g_NNMainButtonMath = nullptr;

    // DAT_005cea10 -- 0.3f, the duration of every slide and scale.
    float const ANIM_SECONDS = 0.3f;

    // DAT_006114f8[7] -- the "m_ScaledBackground" mesh of each panel slot.
    char const* const g_ScaledBackgroundMeshes[7] = {
        "Interface\\NeuroNet\\NavMap\\NewNavMap\\navmap_background.cmp",
        "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp",
        "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp",
        "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp",
        "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp",
        "Interface\\NeuroNet\\Chat\\CHAT_background.cmp",
        "Interface\\intro\\objects\\MULTI_attentionreq'd.cmp"};

    // The panel id -> slot switch every method inlines (e.g. 0x0045c7a0, jump table 0x0045c800).
    int NNPanelSlot(int panelID)
    {
        switch (panelID)
        {
        case USER_INVENTORY:
            return 1;
        case USER_STORY_STAR:
            return 2;
        case USER_PLAYER_STATS:
            return 3;
        case USER_HELP:
            return 4;
        case USER_CHAT_WINDOW:
            return 5;
        case USER_GROUP_WINDOW:
            return 6;
        default:
            return 0;
        }
    }

    // The window class each panel id opens (inlined at 0x0045cfb7 and 0x0045d358); null makes
    // those paths return.
    char const* NNPanelWindowName(int panelID)
    {
        switch (panelID)
        {
        case USER_NAV_MAP:
            return "NeuroNetNavMap";
        case USER_INVENTORY:
            return "NN_Inventory";
        case USER_STORY_STAR:
            return "NeuroNetStoryStar";
        case USER_PLAYER_STATS:
            return "NN_PlayerInfo";
        case USER_HELP:
            return "NN_Help";
        case USER_CHAT_WINDOW:
            return "ChatControl";
        case USER_GROUP_WINDOW:
            return "NN_GroupControl";
        default:
            return nullptr;
        }
    }

    // A plain icon button and its "Root" twin, the pair Create builds five (seven in
    // multiplayer) times (e.g. 0x0045b9da): the plain button is hidden, with no tooltip or
    // command and its +0x2d4 rest offset at Position; the root carries the tooltip and the
    // command id. Neither result is null-tested.
    void NNMainButtonCreatePair(CNNMainButton* bar, char const* name, char const* rootName,
                                char const* meshPath, float x, int toolTipIDs, int commandID,
                                CWinControl** outButton, CWinControl** outRoot)
    {
        Vector const position = {x, NNFloatBits(0x3eeb020c), NNFloatBits(0xbfa00000)};
        Vector const halfExtents = {NNFloatBits(0x3c9374bc), NNFloatBits(0x3c9374bc), 0.0f};

        CWinControl* const button =
            bar->CreateButtonControl(name, meshPath, nullptr, "ui_select_item", nullptr, &position,
                                     nullptr, &halfExtents, 0, 0, 0, 0, 0, 0, 0);
        *outButton = button;
        button->m_HomeOffset = position;
        button->m_Flags = (unsigned char)(button->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));

        CWinControl* const root =
            bar->CreateButtonControl(rootName, meshPath, nullptr, "ui_select_item", nullptr,
                                     &position, nullptr, &halfExtents, 0, 0, 0, 0, toolTipIDs, 0,
                                     commandID);
        *outRoot = root;
        root->SetProperty(BUTTON_PROP_SPIN, 1, 0);
    }

    void NNSetVector(Vector* out, unsigned xBits, unsigned yBits, unsigned zBits)
    {
        out->x = NNFloatBits(xBits);
        out->y = NNFloatBits(yBits);
        out->z = NNFloatBits(zBits);
    }
}

CNNMainButton::CNNMainButton()
{
    // FUN_0045b700.
    m_ClosingStart = {0.0f, 0.0f, 0.0f};
    m_OpenButton = nullptr;
    m_ClosingButton = nullptr;
    m_OpenPanelID = 0;
    m_ClosingPanelID = 0;
    m_ScaledBackground = nullptr;
    m_QueuedButton = nullptr;
    m_InfoCardLayout = 0;
    m_InventoryAfterDealer = 0;
    m_InventoryWithDealer = 0;
    g_NNMainButton = this; // DAT_0066d3f0
    m_ForceMissionLog = 0;
}

CNNMainButton::~CNNMainButton()
{
    // FUN_0045b820.
    if (g_NNMainButton == this)
    {
        g_NNMainButton = nullptr;
    }
}

bool CNNMainButton::Create(CWin3D* newParent, void* data)
{
    // LAB_0045b8f0 (RET 8).
    // (0.403, 0.366, -1) in single player, (0.362, 0.366, -1) otherwise.
    Vector const zero = {0.0f, 0.0f, 0.0f};
    Vector const zero338 = {0.0f, 0.0f, 0.0f};
    if (SinglePlayer())
    {
        Vector const position = {NNFloatBits(0x3ece5604), NNFloatBits(0x3ebb645a),
                                 NNFloatBits(0xbf800000)};
        m_Background = CreateStaticControl("NNBackground", "Interface\\HUD\\HUD_nnbox5.cmp",
                                         &position, nullptr, &zero, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0,
                                         &zero338);
    }
    else
    {
        Vector const position = {NNFloatBits(0x3eb95810), NNFloatBits(0x3ebb645a),
                                 NNFloatBits(0xbf800000)};
        m_Background = CreateStaticControl("NNBackground", "Interface\\HUD\\HUD_nnbox7.cmp",
                                         &position, nullptr, &zero, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0,
                                         &zero338);
    }

    // The five common pairs: y 0.459, z -1.25, half size 0.018.
    NNMainButtonCreatePair(this, "NNNavmapButton", "NNNavmapButtonRoot",
                           "interface\\NeuroNet\\icons\\NN_Map.3db", NNFloatBits(0x3ee978d6),
                           IDS_TIP_NAV_MAP_MISSION_LOG, USER_NAV_MAP, &m_NavmapButton, &m_NavmapRoot);
    NNMainButtonCreatePair(this, "NNInventoryButton", "NNInventoryButtonRoot",
                           "interface\\NeuroNet\\icons\\NN_Inventory.3db",
                           NNFloatBits(0x3f010625), IDS_TIP_INVENTORY, USER_INVENTORY, &m_InventoryButton,
                           &m_InventoryRoot);
    NNMainButtonCreatePair(this, "NNMissionLogButton", "NNMissionLogButtonRoot",
                           "interface\\NeuroNet\\icons\\NN_storystar.3db",
                           NNFloatBits(0x3ed0e561), IDS_TIP_NEURAL_NET_LOG, USER_STORY_STAR, &m_MissionLogButton,
                           &m_MissionLogRoot);
    NNMainButtonCreatePair(this, "NNPlayerInfoButton", "NNPlayerInfoButtonRoot",
                           "interface\\NeuroNet\\icons\\NN_PlayerStatus.3db",
                           NNFloatBits(0x3f0d4fe0), IDS_TIP_NN_PLAYER_STATUS, USER_PLAYER_STATS, &m_PlayerInfoButton,
                           &m_PlayerInfoRoot);
    NNMainButtonCreatePair(this, "NNHelpButton", "NNHelpButtonRoot",
                           "interface\\NeuroNet\\icons\\NN_info.3db", NNFloatBits(0x3f19999a),
                           IDS_TIP_CURRENT_INFORMATION, USER_HELP, &m_HelpButton, &m_HelpRoot);

    // Multiplayer adds chat and group.
    if (!SinglePlayer())
    {
        NNMainButtonCreatePair(this, "NNChatButton", "NNChatButtonRoot",
                               "interface\\NeuroNet\\icons\\NN_Chat.3db", NNFloatBits(0x3eb851ec),
                               IDS_TIP_CHAT, USER_CHAT_WINDOW, &m_ChatButton, &m_ChatRoot);
        NNMainButtonCreatePair(this, "NNGroupButton", "NNGroupButtonRoot",
                               "interface\\NeuroNet\\icons\\NN_request.3db",
                               NNFloatBits(0x3e9fbe78), IDS_TIP_ATTENTION_REQUIRED, USER_GROUP_WINDOW, &m_GroupButton, &m_GroupRoot);
    }
    else
    {
        m_ChatButton = nullptr;
        m_GroupButton = nullptr;
        m_ChatRoot = nullptr;
        m_GroupRoot = nullptr;
    }

    // FUN_005760d0 on the Event::Handler face.
    unsigned const events[9] = {USER_NAV_MAP, USER_INVENTORY, USER_STORY_STAR, USER_PLAYER_STATS, USER_HELP,
                                  USER_CHAT_WINDOW, USER_GROUP_WINDOW, USER_DISPLAY_LAST_OBJECTIVE,
                                  USER_INVENTORY_CLOSE};
    for (int index = 0; index < 9; ++index)
    {
        RegisterEvent(events[index]);
    }

    m_Buttons[0] = m_NavmapButton;
    m_Buttons[1] = m_InventoryButton;
    m_Buttons[2] = m_MissionLogButton;
    m_Buttons[3] = m_PlayerInfoButton;
    m_Buttons[4] = m_HelpButton;
    m_Buttons[5] = m_ChatButton;
    m_Buttons[6] = m_GroupButton;
    m_Roots[0] = m_NavmapRoot;
    m_Roots[1] = m_InventoryRoot;
    m_Roots[2] = m_MissionLogRoot;
    m_Roots[3] = m_PlayerInfoRoot;
    m_Roots[4] = m_HelpRoot;
    m_Roots[5] = m_ChatRoot;
    m_Roots[6] = m_GroupRoot;

    // Where each button slides to when its panel opens.
    NNSetVector(&m_OpenTarget[0], 0x00000000, 0x3d75c28f, 0xbfa00000); // (0, 0.06, -1.25)
    NNSetVector(&m_OpenTarget[1], 0x00000000, 0x3d8f5c29, 0xbfa00000); // (0, 0.07, -1.25)
    NNSetVector(&m_OpenTarget[2], 0x00000000, 0x3d8f5c29, 0xbfa00000);
    NNSetVector(&m_OpenTarget[3], 0x00000000, 0x3da3d70a, 0xbfa00000); // (0, 0.08, -1.25)
    NNSetVector(&m_OpenTarget[4], 0x00000000, 0x3da3d70a, 0xbfa00000);
    NNSetVector(&m_OpenTarget[5], 0x00000000, 0x3d6147ae, 0xbf800000); // (0, 0.055, -1)
    NNSetVector(&m_OpenTarget[6], 0x00000000, 0x3d4ccccd, 0xbf800000); // (0, 0.05, -1)
    // Where the open button sits while its panel shows (FUN_0045c7a0 overrides them).
    NNSetVector(&m_PanelOrigin[0], 0xbf1eb852, 0x3e99999a, 0xbfa00000); // (-0.62, 0.3, -1.25)
    NNSetVector(&m_PanelOrigin[1], 0x00000000, 0x3d9ba5e3, 0xbfa4dd2f); // (0, 0.076, -1.288)
    NNSetVector(&m_PanelOrigin[2], 0x00000000, 0x3d9ba5e3, 0xbfa4dd2f);
    NNSetVector(&m_PanelOrigin[3], 0x00000000, 0x3d9ba5e3, 0xbfa4dd2f);
    NNSetVector(&m_PanelOrigin[4], 0x00000000, 0x3d9ba5e3, 0xbfa4dd2f);
    NNSetVector(&m_PanelOrigin[5], 0x00000000, 0x00000000, 0xbf800000); // (0, 0, -1)
    NNSetVector(&m_PanelOrigin[6], 0x00000000, 0x00000000, 0xbf800000);
    // "m_ScaledBackground" positions.
    NNSetVector(&m_BackgroundPosition[0], 0x00000000, 0x3d8f5c29, 0xbfbc28f6); // (0, 0.07, -1.47)
    NNSetVector(&m_BackgroundPosition[1], 0x00000000, 0x3d9ba5e3, 0xbfa4dd2f); // (0, 0.076, -1.288)
    NNSetVector(&m_BackgroundPosition[2], 0x00000000, 0x3d9ba5e3, 0xbfa4dd2f);
    NNSetVector(&m_BackgroundPosition[3], 0x00000000, 0x3d9ba5e3, 0xbfa4dd2f);
    NNSetVector(&m_BackgroundPosition[4], 0x00000000, 0x3d9ba5e3, 0xbfa4dd2f);
    NNSetVector(&m_BackgroundPosition[5], 0x00000000, 0x3d6147ae, 0xbf800000); // (0, 0.055, -1)
    NNSetVector(&m_BackgroundPosition[6], 0x00000000, 0x3d4ccccd, 0xbf800000); // (0, 0.05, -1)
    // The background's collapsed scale per slot.
    m_PanelScale[0] = NNFloatBits(0x3da3d70a); // 0.08
    m_PanelScale[1] = NNFloatBits(0x3d4ccccd); // 0.05
    m_PanelScale[2] = NNFloatBits(0x3d4ccccd);
    m_PanelScale[3] = NNFloatBits(0x3d4ccccd);
    m_PanelScale[4] = NNFloatBits(0x3d4ccccd);
    m_PanelScale[5] = NNFloatBits(0x3da3d70a);
    m_PanelScale[6] = NNFloatBits(0x3da3d70a);

    return CWin3D::Create(newParent, data); // FUN_004b5060
}

void CNNMainButton::Update()
{
    // LAB_0045c8c0.
    // Multiplayer with +0x52f set: open the mission log, with DAT_0067dcc8 lowered around the
    // call.
    if (!SinglePlayer() && m_ForceMissionLog != 0 && m_OpenButton == nullptr &&
        !IsClientServerTickPaused())
    {
        SetLetterboxTarget(0.0f, 3.0f);
        SetClientMouseCursorDrawFlag(1);
        MouseSetCursor("Arrow", false);
        g_NNScreenUp = false;
        OnEvent(USER_STORY_STAR);
        g_NNScreenUp = true;
    }

    CWin3D::Update();
    CButtonMover::Update();  // FUN_0055e170
    CButtonScaler::Update(); // FUN_0055e5e0

    // The story star's per-frame decision whether to show itself.
    StoryStarTick();

    NNVoiceTick((float)GetClientFrameTimeCapped());

    // The inventory re-opens once the dealer window has gone.
    if (m_InventoryAfterDealer != 0 && !HUDIsMousePickBlocked() &&
        Win3DFindByName("NN_Dealer") == nullptr && !CButtonMover::IsActive() &&
        !CButtonScaler::IsActive())
    {
        m_InventoryAfterDealer = 0;
        HUDPostCommand(USER_INVENTORY, 0);
    }

    // The same while the dealer window is still there.
    if (m_InventoryWithDealer != 0 && !HUDIsMousePickBlocked() &&
        Win3DFindByName("NN_Dealer") != nullptr && !CButtonMover::IsActive() &&
        !CButtonScaler::IsActive())
    {
        m_InventoryWithDealer = 0;
        HUDPostCommand(USER_INVENTORY, 0);
    }
}

void CNNMainButton::Draw()
{
    // LAB_0045ca00.
    // The HUD stopped picking (and no NeuroNet screen holds it): close the open panel unless
    // the mover runs or DAT_0066d359 holds it, and draw nothing.
    if (HUDIsMousePickBlocked() && !g_NNScreenUp)
    {
        if (m_OpenButton != nullptr && !CButtonMover::IsActive() && g_NNKeepPanelOpen == 0)
        {
            ClosePanel();
        }
        return;
    }

    if (IsLetterboxVisible() && m_ForceMissionLog == 0)
    {
        return;
    }
    if (g_NNScreenUp && m_OpenButton == nullptr)
    {
        return;
    }

    // The closing button is skipped while the background shrinks; the open button, once it has
    // arrived, draws only its children (FUN_0059e6e0, the panel window reparented under it).
    CWin3D* child = GetChildHead();
    while (child != nullptr)
    {
        if (child == m_ClosingButton && CButtonScaler::IsActive())
        {
        }
        else if (child == m_OpenButton && !CButtonMover::IsActive())
        {
            Win3DDrawChildrenOf(child);
        }
        else if ((child->m_Flags & WIN3D_VISIBLE) != 0)
        {
            child->Draw();
        }
        child = child->GetNextSibling();
    }

    NavMapPostPendingOpen(); // tail call FUN_004a2a80
}

intptr_t CNNMainButton::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_0045d550 (RET 0xc).
    if (msg == WIN_NOTIFY_TOOL_TIP && (CButtonScaler::IsActive() || CButtonMover::IsActive()))
    {
        return 1;
    }
    return CWinControl::SetProperty(msg, a, b);
}

bool CNNMainButton::OnEvent(unsigned msgID)
{
    // FUN_0045cae0 (RET 4; this = the +0x32c face).
    if (msgID == USER_STORY_STAR)
    {
        // The mission log is refused only by the screen/cursor/pause gates, not by the docked /
        // no-ship half of FUN_0045a740.
        if (g_NNScreenUp || GetClientMouseCursorDrawFlag() == 0 || IsClientServerTickPaused() ||
            IsClientLocationInTransition()) // DAT_00668761
        {
            return false;
        }
    }
    else if (HUDIsMousePickBlocked())
    {
        return false;
    }

    // Byte-indexed switch over MsgId - 0x10 (0x0045cc6c).
    switch (msgID)
    {
    case USER_DISPLAY_LAST_OBJECTIVE:
        // Queue the current mission objective (DAT_0067230c) on the story star's pending list.
        StoryStarRequeueLastObjective();
        return true;

    case USER_STACKABLE_CANCEL:
        // USER_CANCEL through the cancel stack.
        ClosePanel();
        return true;

    case USER_INVENTORY_CLOSE:
        // Toggle the inventory.
        if (m_OpenButton == m_Buttons[1])
        {
            ClosePanel();
            return true;
        }
        m_InventoryAfterDealer = 0;
        OpenPanel(m_Buttons[1], USER_INVENTORY);
        return true;

    case USER_NAV_MAP:
    case USER_PLAYER_STATS:
    case USER_INVENTORY:
    case USER_STORY_STAR:
    case USER_CHAT_WINDOW:
    case USER_GROUP_WINDOW:
    case USER_HELP:
    {
        CWinControl* const button = m_Buttons[NNPanelSlot((int)msgID)];
        if (m_OpenButton == button)
        {
            // Clicking the open button closes it; with the dealer up the inventory comes back
            // once the dealer goes.
            if (Win3DFindByName("NN_Dealer") != nullptr)
            {
                m_InventoryAfterDealer = 1;
            }
            ClosePanel();
            return true;
        }

        m_InventoryAfterDealer = 0;
        m_InventoryWithDealer = 0;
        if (Win3DFindByName("NN_Dealer") != nullptr &&
            (CButtonMover::IsActive() || CButtonScaler::IsActive()))
        {
            m_InventoryWithDealer = 1;
            return false;
        }

        OpenPanel(button, (int)msgID);
        return true;
    }

    default:
        return false;
    }
}

void CNNMainButton::OnMoveFinished()
{
    // LAB_0045d5a0 (this = the +0x330 face).
    // A scale still running is finished first.
    if (CButtonScaler::IsActive())
    {
        OnScaleFinished();
    }

    // A closing button is back home: hide it.
    if (m_ClosingButton != nullptr)
    {
        m_ClosingButton->m_Flags = (unsigned char)(m_ClosingButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_ClosingButton = nullptr;
        UpdateRootHighlights();
    }

    if (m_OpenButton != nullptr)
    {
        // The opening button arrived: grow the background from the slot's collapsed scale
        // (0.05 in the info-card layout) to 1.
        int const slot = NNPanelSlot(m_OpenPanelID);
        float scale = m_InfoCardLayout != 0 ? NNFloatBits(0x3d4ccccd) : m_PanelScale[slot];
        MakeScaledBackground(scale);
        CButtonScaler::Start(ANIM_SECONDS);
        scale = m_InfoCardLayout != 0 ? NNFloatBits(0x3d4ccccd) : m_PanelScale[slot];
        CButtonScaler::AddButton(m_ScaledBackground, scale, 1.0f);
        return;
    }

    if (m_ScaledBackground != nullptr)
    {
        Win3DDeleteTree(m_ScaledBackground);
        m_ScaledBackground = nullptr;
    }

    // A panel queued while another was closing opens now.
    if (m_QueuedButton != nullptr)
    {
        OpenPanel(m_QueuedButton, m_QueuedPanelID);
        m_QueuedButton = nullptr;
    }
}

void CNNMainButton::OnScaleFinished()
{
    // LAB_0045d210 (this = the +0x350 face).
    if (m_ClosingButton != nullptr)
    {
        // The background has shrunk: slide the closing button home, with its tooltip back.
        if (m_ScaledBackground != nullptr)
        {
            Win3DDeleteTree(m_ScaledBackground);
            m_ScaledBackground = nullptr;
        }
        if (!CButtonMover::IsActive())
        {
            CButtonMover::Start(ANIM_SECONDS);
        }
        Vector const zero = {0.0f, 0.0f, 0.0f};
        m_ClosingButton->SetPosition(&zero);
        CButtonMover::AddButton(m_ClosingButton, &m_ClosingStart, &m_ClosingButton->m_HomeOffset);
        m_ClosingButton->m_ToolTipIDs = m_ClosingToolTipIDs;
        RemoveCancelHandler(0);
        return;
    }

    if (m_OpenButton == nullptr)
    {
        return;
    }

    // The background has grown. It stays only for the inventory in the normal layout.
    if (m_OpenPanelID != USER_INVENTORY || m_InfoCardLayout != 0)
    {
        if (m_ScaledBackground != nullptr)
        {
            Win3DDeleteTree(m_ScaledBackground);
            m_ScaledBackground = nullptr;
        }
    }
    m_InfoCardLayout = 0;

    char const* const name = NNPanelWindowName(m_OpenPanelID);
    if (name == nullptr)
    {
        return;
    }

    // A NeuroNet screen took over meanwhile (and +0x52f is clear): drop the open button without
    // a window.
    if (m_ForceMissionLog == 0 && g_NNScreenUp)
    {
        m_OpenButton->m_Flags = (unsigned char)(m_OpenButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_OpenButton = nullptr;
        UpdateRootHighlights();
        return;
    }

    CWin3D* window = Win3DFindByName(name);
    if (window == nullptr)
    {
        window = WinFactoryCreate(name, name, m_OpenButton, nullptr);
    }
    else
    {
        Win3DReparent(window, m_OpenButton);
    }
    m_SavedToolTipIDs = m_OpenButton->m_ToolTipIDs;
    m_OpenButton->m_ToolTipIDs = 0;
    if (window == nullptr)
    {
        return;
    }

    m_OpenButton->SetPosition(&m_PanelOrigin[NNPanelSlot(m_OpenPanelID)]);
    window->ProcessMessage(WIN_MSG_SHOW, 0, 0);
    window->m_Flags = (unsigned char)(window->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    PlayOrRewindUISoundSlot(UI_SOUND_WINDOW_OPEN);
    PushCancelHandler(0);
    UpdateRootHighlights();
}

void CNNMainButton::SetPanelOrigin(int panelID, Vector const* origin)
{
    // FUN_0045c7a0 (RET 8).
    Vector* const out = &m_PanelOrigin[NNPanelSlot(panelID)];
    *out = *origin;
}

CWinControl* CNNMainButton::GetPanelButton(int panelID) const
{
    // FUN_0045c820 (RET 4).
    return m_Buttons[NNPanelSlot(panelID)];
}

void CNNMainButton::OpenPanel(CWinControl* button, int panelID)
{
    // FUN_0045ccf0 (RET 8).
    // A queued open goes ahead even while a NeuroNet screen is up.
    if (m_QueuedButton == nullptr && g_NNScreenUp)
    {
        return;
    }
    if (CButtonMover::IsActive() || CButtonScaler::IsActive())
    {
        return;
    }

    // An open trade ends (IServer slot 80, +0x140).
    if (g_NNTrade != nullptr)
    {
        g_Server->TerminateTrade(GetPlayerConnectionID(), 0);
        g_NNTrade->SetProperty(WIN_MSG_HIDE, 0, 0);
    }

    if (button == m_OpenButton)
    {
        return;
    }

    NavBarCloseService(true);

    // Another panel is open: queue this one and close that.
    if (m_OpenButton != nullptr)
    {
        m_QueuedPanelID = panelID;
        m_QueuedButton = button;
        ClosePanel();
        return;
    }

    // Slide the button from its rest offset to the slot's open target ({0, -0.075, -1.25} in
    // the info-card layout).
    PlayOrRewindUISoundSlot(UI_SOUND_MOTION_SWISH);
    button->m_Flags = (unsigned char)(button->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    CButtonMover::Start(ANIM_SECONDS);
    int const slot = NNPanelSlot(panelID);
    Vector target;
    if (m_InfoCardLayout != 0)
    {
        target.x = 0.0f;
        target.y = NNFloatBits(0xbd99999a);
        target.z = NNFloatBits(0xbfa00000);
    }
    else
    {
        target = m_OpenTarget[slot];
    }
    CButtonMover::AddButton(button, &button->m_HomeOffset, &target);
    m_OpenButton = button;
    m_OpenPanelID = panelID;
    PushCancelHandler(0);
    UpdateRootHighlights();
}

void CNNMainButton::ResetPanel()
{
    // FUN_0045cef0.
    if (m_OpenButton != nullptr)
    {
        m_OpenButton->m_Flags = (unsigned char)(m_OpenButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    }
    m_OpenButton = nullptr;
    if (m_ScaledBackground != nullptr)
    {
        Win3DDeleteTree(m_ScaledBackground);
        m_ScaledBackground = nullptr;
    }
    CButtonMover::Finish(); // tail call FUN_0055e290
}

void CNNMainButton::ClosePanel()
{
    // FUN_0045cf60.
    if (CButtonMover::IsActive() || CButtonScaler::IsActive() || m_OpenButton == nullptr)
    {
        return;
    }
    char const* const name = NNPanelWindowName(m_OpenPanelID);
    if (name == nullptr)
    {
        return;
    }

    PlayOrRewindUISoundSlot(UI_SOUND_MOTION_SWISH);
    m_ClosingButton = m_OpenButton;
    m_ClosingPanelID = m_OpenPanelID;
    m_ClosingToolTipIDs = m_SavedToolTipIDs;
    if (m_InfoCardLayout != 0)
    {
        m_ClosingStart.x = 0.0f;
        m_ClosingStart.y = NNFloatBits(0xbd99999a);
        m_ClosingStart.z = NNFloatBits(0xbfa00000);
    }
    else
    {
        int const slot = NNPanelSlot(m_OpenPanelID);
        m_ClosingStart = m_OpenTarget[slot];
    }

    CWin3D* const window = Win3DFindByName(name);
    if (window != nullptr)
    {
        window->ProcessMessage(WIN_MSG_HIDE, 0, 0);
    }

    // A full-size background shrinks to the slot's scale.
    MakeScaledBackground(1.0f);
    int const closingSlot = NNPanelSlot(m_ClosingPanelID);
    CButtonScaler::Start(ANIM_SECONDS);
    float const scale = m_InfoCardLayout != 0 ? NNFloatBits(0x3d4ccccd) : m_PanelScale[closingSlot];
    CButtonScaler::AddButton(m_ScaledBackground, 1.0f, scale);

    m_OpenButton = nullptr;
    UpdateRootHighlights();
}

void CNNMainButton::MakeScaledBackground(float scale)
{
    // FUN_0045d770 (RET 4).
    if (m_ScaledBackground != nullptr)
    {
        Win3DDeleteTree(m_ScaledBackground);
        m_ScaledBackground = nullptr;
    }

    // The info card at (0, -0.086, -1.288), or the slot's mesh at its m_BackgroundPosition.
    int const slot = NNPanelSlot(m_OpenPanelID);
    Vector const halfExtents = {0.0f, 0.0f, 0.0f};
    Vector const zero338 = {0.0f, 0.0f, 0.0f};
    if (m_InfoCardLayout != 0)
    {
        Vector const position = {0.0f, NNFloatBits(0xbdb020c5), NNFloatBits(0xbfa4dd2f)};
        m_ScaledBackground = CreateStaticControl(
            "ScaledBackground", "Interface\\NeuroNet\\Inventory\\INV_biginforcard_center.cmp",
            &position, nullptr, &halfExtents, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero338);
    }
    else
    {
        m_ScaledBackground = CreateStaticControl("ScaledBackground", g_ScaledBackgroundMeshes[slot],
                                               &m_BackgroundPosition[slot], nullptr, &halfExtents, 0,
                                               0, 0, 1, 0, 0, 1, 0, 0, 0, &zero338);
    }

    // The rotation becomes identity scaled by Scale, the translation is kept. No null or -1
    // test on the instance.
    const InstanceIndex instance = m_ScaledBackground->m_MeshHolder.m_EngineInstance;
    Transform xform;
    MatrixSetIdentity(xform.rotation);
    const Transform* const current = DALib::g_Engine->GetInstanceTransform(instance);
    xform.translation = current->translation;
    if (g_NNMainButtonMath == nullptr)
    {
        g_NNMainButtonMath = Acquire3DMathEngine();
    }
    g_NNMainButtonMath->Scale(xform.rotation, xform.rotation, scale);
    DALib::g_Engine->SetInstanceMatrix(instance, &xform);
    DALib::g_Engine->UpdateInstance(instance, 0, nullptr);
}

bool CNNMainButton::HasActivePanel() const
{
    // FUN_0045da00.
    return m_OpenButton != nullptr;
}

void CNNMainButton::SetGroupButtonAlert(bool alert)
{
    // FUN_0045da10 (RET 4). No null test (only the multiplayer group control calls it).
    uintptr_t const flag = alert ? 1u : 0u;
    m_GroupButton->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPaletteRed), flag);
    m_GroupRoot->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPaletteRed), flag);
}

void CNNMainButton::SetGroupButtonMesh(int mode)
{
    // FUN_0045da50 (RET 4).
    char const* path = nullptr;
    switch (mode)
    {
    case GROUP_BUTTON_MESH_REQUEST:
        path = "interface\\NeuroNet\\icons\\NN_request.3db"; // 0x005ceb1c
        break;
    case GROUP_BUTTON_MESH_TRADE_REQUEST:
        path = "interface\\NeuroNet\\icons\\NN_traderequest.3db"; // 0x005cedd8
        break;
    case GROUP_BUTTON_MESH_GROUP_REQUEST:
        path = "interface\\NeuroNet\\icons\\NN_grouprequest.3db"; // 0x005cee08
        break;
    default:
        return;
    }

    // One transform buffer for both controls: identity with zero translation, overwritten by a
    // bound instance's current transform (12 dwords) before the mesh is swapped and put back
    // after. The root reuses whatever the button left in it.
    Transform saved;
    TransformSetIdentity(saved);

    CWinControl* const controls[2] = {m_GroupButton, m_GroupRoot};
    for (int index = 0; index < 2; ++index)
    {
        CWinControl* const control = controls[index];
        if (control->m_MeshHolder.m_EngineInstance != INVALID_INSTANCE_INDEX)
        {
            saved = *DALib::g_Engine->GetInstanceTransform(control->m_MeshHolder.m_EngineInstance);
        }
        strcpy(control->m_MeshPath, path);
        control->m_MeshHolder.ReleaseWithAnim();
        control->m_MeshHolder.LoadFromPath(path, 0, false);
        const InstanceIndex instance = control->m_MeshHolder.m_EngineInstance;
        if (instance != INVALID_INSTANCE_INDEX)
        {
            DALib::g_Engine->SetInstanceMatrix(instance, &saved);
            DALib::g_Engine->UpdateInstance(instance, 0, nullptr);
        }
    }
}

void CNNMainButton::FreeScaledBackground()
{
    // FUN_0045dc60.
    if (m_ScaledBackground != nullptr)
    {
        Win3DDeleteTree(m_ScaledBackground);
        m_ScaledBackground = nullptr;
    }
}

void CNNMainButton::SetInfoCardLayout()
{
    // FUN_0045dcb0.
    m_InfoCardLayout = 1;
}

void CNNMainButton::SetForceMissionLog(bool force)
{
    // FUN_0045dcc0 (RET 4).
    m_ForceMissionLog = force ? 1 : 0;
}

bool CNNMainButton::GetForceMissionLog() const
{
    // FUN_0045dcd0.
    return m_ForceMissionLog != 0;
}

void CNNMainButton::UpdateRootHighlights()
{
    for (int index = 0; index < 7; ++index)
    {
        CWinControl* const root = m_Roots[index];
        if (root == nullptr)
        {
            continue;
        }
        bool const lit = m_Buttons[index] == m_OpenButton || m_Buttons[index] == m_ClosingButton;
        root->SetProperty(WIN_PROP_LIT, lit ? 1u : 0u, 0);
    }
}
