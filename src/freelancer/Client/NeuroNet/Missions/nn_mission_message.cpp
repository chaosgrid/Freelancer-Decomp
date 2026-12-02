// The scan notice and mission pop-up window: Create, update, draw and the button handling. See
// nn_mission_message.h.
//
// Retail: freelancer.exe, Client\nn\NN_Messaging.cpp, class NeuroNetMissionMessage.

#include "NeuroNet/Missions/nn_mission_message.h"

#include "Core/player_state.h" // GetPlayerEquipDescListRetail (FUN_004c4060),
                                    // FindPlayerNonMissionEquipRetail (FUN_004c45d0)
#include "Space/client_gameobj.h"         // CClientGameobj
#include "Space/client_objdb.h"           // ClientObjDB_FindObject (FUN_005416c0)
#include "Core/globals.h"                // GetClientFrameTimeCapped (FUN_0042d680)
#include "Space/HUD/hud_target.h"             // GetShipPilotName (FUN_005472d0), HUDWideText
#include "Common/Fonts/ids_rdl.h"                // RdlAppendNode, AppendTextMaybeXMLRdl (FUN_0057e2c0)
#include "Common/mouse.h"          // Get/SetClientMouseCursorDrawFlag, MouseSetCursor
#include "Network/login_mgr.h"              // g_Server (DAT_0067ecd0)
#include "Core/main_command_handler.h"   // SetClientQuitRequested (FUN_005b2c50)
#include "Common/misc_util.h"              // FmtStrSprintf (FUN_0041c970)
#include "GameFlow/nav_bar.h"                // NavBarCloseService (FUN_004424f0), NavBarHasServiceWindow (FUN_00442720)
#include "NeuroNet/Economy/nn_inventory.h"           // IsPlayerDockedRetail (FUN_004c4810)
#include "NeuroNet/nn_main_button.h"         // NN_MainButton::ResetPanel (FUN_0045cef0)
#include "NeuroNet/nn_modal.h"               // g_NNMissionMessage, NNMissionMessageDestroy, g_NNScreenUp,
                                    // NNModalPauseGame / ResumeGame, NNMainButtonOnModalOpen,
                                    // NNMainButtonHasActivePanel, NNFloatBits
#include "NeuroNet/Controls/nn_text_scratch.h"        // g_NNTextScratchB (DAT_0066fc60), DAT_006119f8
#include "Space/player_behavior.h"        // GetPlayerObjRW (FUN_0054baf0)
#include "Space/player_spawn.h"           // GetPlayerConnectionID (DAT_00673344)
#include "Interface/rich_text_win.h"
#include "server_pub.h"             // PopUpButton
#include "Space/Environment/star_sys.h"               // GetAttitudeClass (FUN_0045a490)
#include "Interface/win3d.h"
#include "Interface/win_factory.h"
#include "Interface/wire_controls.h"
#include "NeuroNet/Chat/chat_init.h"        // ChatTextStyle
#include "NeuroNet/Controls/nn_button_control.h"
#include "NeuroNet/Controls/nn_text_control.h"

#include "common_cobject.h"         // CObject::m_ObjectClass
#include "common_goods.h"           // Arch2Good / Good2Arch, EquipDesc, CBase
#include "common_iface.h"           // IObjRW, IObjAffect::slot_38
#include "server_pub.h"          // IServer::PopUpDialog (slot 74)
#include "string_ids.h"

#include <list>
#include <stdint.h>
#include <stdlib.h>
#include <wchar.h>
#include <windows.h>                // CharUpperW (FUN_005b74d9)

// ---------------------------------------------------------------------------------------------
// The builders' state. Only retail NN_Messaging.cpp references these.

namespace
{
    unsigned g_NNMissionMessageGood = 0;      // DAT_00671f74 -- the scanned good (kind 4)
    unsigned g_NNMissionMessageScanner = 0;   // DAT_00671f78 -- the scanning object's id
    unsigned g_NNMissionMessageButtons = 0;   // DAT_00671f7c -- kind 6: bit 0 yes, 1 no,
                                              // 2 later, 3 ok
    int g_NNMissionMessageKind = 0;           // DAT_00671ff8 -- 4 or 6, read by Create

    // DAT_00671f80 (static init LAB_0048a0c0, atexit LAB_0048a120 ~FmtStr) -- kind 6's title.
    FmtStr g_NNMissionMessageTitle;
    // DAT_00671f98 (static init LAB_0048a050, atexit LAB_0048a0b0 ~FmtStr) -- the text.
    FmtStr g_NNMissionMessageText;

    int const KIND_SCAN_NOTICE = 4;
    int const KIND_POP_UP = 6;

    char const g_FrameMesh[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp"; // 005ce994
    char const g_CloseMesh[] = "Interface\\NeuroNet\\Inventory\\x.3db";              // 005d01d0
    char const g_SelectSound[] = "ui_select_item";                                   // 005ced30
    char const g_ButtonTextStyle[] = "ButtonText";                                   // 005d0410
}

// LAB_00489fe0 -> FUN_0048b150 ("NeuroNetMissionMessage"); atexit LAB_0048a000 -> FUN_00579380.
CWinfactory<CNeuroNetMissionMessage> g_NeuroNetMissionMessageFactory("NeuroNetMissionMessage"); // DAT_00671fb8

// ---------------------------------------------------------------------------------------------
// The builders.

void NNMissionMessageShowScanNotice(unsigned scannerID, unsigned goodID)
{
    // FUN_0048a180 (cdecl).
    g_NNMissionMessageScanner = scannerID;
    g_NNMissionMessageGood = goodID;

    FmtStr notice;
    int count = 0;

    // Retail searches a copy of the player's equipment list, kept to the end of the function.
    std::list<EquipDesc> const cargo(GetPlayerEquipDescListRetail().m_Items); // FUN_004c4060
    for (std::list<EquipDesc>::const_iterator it = cargo.begin(); it != cargo.end(); ++it)
    {
        if (Arch2Good(it->m_ArchID) == goodID)
        {
            count = it->m_Count;
            break;
        }
    }

    // The good goes in by reference to DAT_00671f74 itself.
    notice.BeginMadLib(0x51e);
    notice.AppendGood(g_NNMissionMessageGood);
    notice.AppendString(0x3ca);
    notice.AppendInt((unsigned)count);
    notice.AppendString(0x3cb);
    notice.EndMadLib();

    // FUN_0048a130's body, inlined in retail.
    NNMissionMessageDestroy();

    g_NNMissionMessageText = notice;
    g_NNMissionMessageKind = KIND_SCAN_NOTICE;
    WinFactoryCreate("NeuroNetMissionMessage", "NeuroNetMissionMessage", nullptr, nullptr);
}

void NNMissionMessagePopUp(FmtStr const* title, FmtStr const* text, unsigned buttons)
{
    // FUN_0048a380 (cdecl).
    g_NNMissionMessageTitle = *title;
    g_NNMissionMessageButtons = buttons;
    if (g_NNMainButton != nullptr)
        g_NNMainButton->ResetPanel(); // FUN_0045cef0
    // FUN_0048a130's body, inlined in retail.
    NNMissionMessageDestroy();
    g_NNMissionMessageText = *text;
    g_NNMissionMessageKind = KIND_POP_UP;
    WinFactoryCreate("NeuroNetMissionMessage", "NeuroNetMissionMessage", nullptr, nullptr);
}

// ---------------------------------------------------------------------------------------------
// NeuroNetMissionMessage

CNeuroNetMissionMessage::CNeuroNetMissionMessage()
    : m_SavedCursorDrawFlag(0)
    , m_CloseButton(nullptr)
    , m_Title(nullptr)
    , m_Text(nullptr)
    , Field_0x33c(0)
    , m_DropCargoButton(nullptr)
    , m_DropCargoText(nullptr)
    , m_CancelButton(nullptr)
    , m_CancelText(nullptr)
    , m_YesButton(nullptr)
    , m_NoButton(nullptr)
    , m_LaterButton(nullptr)
    , m_OkButton(nullptr)
    , m_Kind(0)
    , m_Elapsed(0.0f)
    , m_PausedGame(0)
{
    // Inlined into FUN_0048b1c0 (0x0048b1f9). Port-only: every field is zeroed -- retail sets
    // only +0x364 / +0x368 and leaves +0x32c..+0x360 as operator_new left them, though Create
    // writes only the controls its kind uses and SetProperty compares against all of them.
    Pad32d[0] = 0;
    Pad32d[1] = 0;
    Pad32d[2] = 0;
    Pad369[0] = 0;
    Pad369[1] = 0;
    Pad369[2] = 0;
    g_NNMissionMessage = this;
}

CNeuroNetMissionMessage::~CNeuroNetMissionMessage()
{
    // FUN_0048a440.
    g_NNMissionMessage = nullptr;
    if (m_PausedGame != 0)
    {
        m_PausedGame = 0;
        NNModalResumeGame(m_SavedCursorDrawFlag); // FUN_004a7690
    }
}

bool CNeuroNetMissionMessage::Create(CWin3D* newParent, void* data)
{
    // FUN_0048a4c0 (RET 8).
    (void)newParent;

    m_Kind = g_NNMissionMessageKind;
    SetMesh(g_FrameMesh, 0);
    WinControlHalfExtentsFromMesh(&m_HalfExtents, &m_MeshHolder);

    // The pop-up needs the cursor. In space the game also pauses (undone by the dtor).
    if (m_Kind == KIND_POP_UP)
    {
        if (!IsPlayerDockedRetail()) // FUN_004c4810
        {
            m_SavedCursorDrawFlag = NNModalPauseGame(); // FUN_004a7670
            m_PausedGame = 1;
        }
        g_NNScreenUp = true;                  // DAT_0067dcc8
        SetClientMouseCursorDrawFlag(1);       // FUN_0041dda0(1)
        MouseSetCursor("Arrow", false);        // FUN_0041dde0("Arrow", 0)
    }

    m_DrawSubLayer = 6;
    m_DrawLayer = 1;

    // Every kind but the pop-up has the close box.
    Vector const closePosition = {NNFloatBits(0x3ecd4fdf), NNFloatBits(0x3e72b021), 0.0f};
    Vector const closeExtents = {NNFloatBits(0x3c9374bc), NNFloatBits(0x3c9374bc), 0.0f};
    if (m_Kind != KIND_POP_UP)
    {
        m_CloseButton = CreateButtonControl("MissionCloseButton", g_CloseMesh, nullptr, g_SelectSound,
                                          nullptr, &closePosition, nullptr, &closeExtents, 0, 0, 0,
                                          0, IDS_TIP_CLOSE, 0, 0);
    }

    unsigned titleIDs = 0x412;
    if (m_Kind == 3 || m_Kind == 1)
        titleIDs = 0x4cf;
    if (m_Kind == KIND_SCAN_NOTICE)
        titleIDs = 0;
    Vector const titlePosition = {NNFloatBits(0xbed58106), NNFloatBits(0x3e841893), 0.0f};
    m_Title = CreateTextControl("MissionMessageTitle", "PageHeader", &titlePosition, nullptr,
                              NNFloatBits(0x3f5645a2), NNFloatBits(0x3d75c28f), 1.5f, titleIDs,
                              1, 0, 1);

    // The answer buttons share one size; each caption sits below its button.
    Vector const answerExtents = {NNFloatBits(0x3dcccccd), NNFloatBits(0x3cd4fdf4), 0.0f};
    float const captionHeight = NNFloatBits(0x3cf5c28f);
    float const captionArg6 = NNFloatBits(0x3ff33333);

    if (m_Kind == KIND_POP_UP)
    {
        // The server's title, upper-cased (the delay-loaded CharUpperW, PTR_FUN_00616420).
        FmtStrSprintf(&g_NNMissionMessageTitle, g_NNTextScratchB, g_NNTextScratchCapacity);
        CharUpperW(g_NNTextScratchB);
        m_Title->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);

        if ((g_NNMissionMessageButtons & POP_UP_BUTTON_YES) != 0)
        {
            Vector const yesPosition = {NNFloatBits(0xbe6b851f), NNFloatBits(0xbe560419), 0.0f};
            m_YesButton = CreateWireButtonControl("MMYesButton", g_SelectSound, &yesPosition,
                                                &answerExtents, 0, 0, IDS_TIP_MISSION_OFFER_ACCEPT, 0, 0);
            Vector const captionPosition = {NNFloatBits(0xbea8f5c3), NNFloatBits(0xbe3f7cee), 0.0f};
            CreateTextControl("MMYesText", g_ButtonTextStyle, &captionPosition, nullptr,
                              NNFloatBits(0x3e4ac083), captionHeight, captionArg6, IDS_YES, 1, 0, 1);
        }
        if ((g_NNMissionMessageButtons & POP_UP_BUTTON_NO) != 0)
        {
            Vector const noPosition = {0.0f, NNFloatBits(0xbe560419), 0.0f};
            m_NoButton = CreateWireButtonControl("MMNoButton", g_SelectSound, &noPosition, &answerExtents,
                                               0, 0, IDS_TIP_MISSION_OFFER_DECLINE, 0, 0);
            Vector const captionPosition = {NNFloatBits(0xbdc8b439), NNFloatBits(0xbe3f7cee), 0.0f};
            CreateTextControl("MMNoText", g_ButtonTextStyle, &captionPosition, nullptr,
                              NNFloatBits(0x3e4ac083), captionHeight, captionArg6, IDS_NO, 1, 0, 1);
        }
        if ((g_NNMissionMessageButtons & POP_UP_BUTTON_LATER) != 0)
        {
            Vector const laterPosition = {NNFloatBits(0x3e6b851f), NNFloatBits(0xbe560419), 0.0f};
            m_LaterButton = CreateWireButtonControl("MMLaterButton", g_SelectSound, &laterPosition,
                                                  &answerExtents, 0, 0, IDS_TIP_MISSION_OFFER_POSTPONE, 0, 0);
            Vector const captionPosition = {NNFloatBits(0x3e072b02), NNFloatBits(0xbe3f7cee), 0.0f};
            CreateTextControl("MMLaterText", g_ButtonTextStyle, &captionPosition, nullptr,
                              NNFloatBits(0x3e4ac083), captionHeight, captionArg6, IDS_LATER, 1, 0,
                              1);
        }
        // Ok comes with the close box after all.
        if ((g_NNMissionMessageButtons & POP_UP_BUTTON_CLOSE) != 0)
        {
            m_CloseButton = CreateButtonControl("MissionCloseButton", g_CloseMesh, nullptr,
                                              g_SelectSound, nullptr, &closePosition, nullptr,
                                              &closeExtents, 0, 0, 0, 0, IDS_TIP_CLOSE, 0, 0);
            Vector const okPosition = {NNFloatBits(0xbc449ba6), NNFloatBits(0xbe560419), 0.0f};
            m_OkButton = CreateWireButtonControl("MMOkButton", g_SelectSound, &okPosition, &answerExtents,
                                               0, 0, 0, 0, 0);
            Vector const captionPosition = {NNFloatBits(0xbddf3b64), NNFloatBits(0xbe3f7cee), 0.0f};
            CreateTextControl("MMOkText", g_ButtonTextStyle, &captionPosition, nullptr,
                              NNFloatBits(0x3e47ae14), captionHeight, captionArg6, IDS_OK, 1, 0, 1);
        }
    }

    if (m_Kind == KIND_SCAN_NOTICE)
    {
        Vector const extents = {NNFloatBits(0x3e083127), NNFloatBits(0x3cd4fdf4), 0.0f};
        Vector const dropPosition = {NNFloatBits(0xbe3c6a7f), NNFloatBits(0xbe560419), 0.0f};
        m_DropCargoButton = CreateWireButtonControl("DropCargoButton", g_SelectSound, &dropPosition,
                                                  &extents, 0, 0, IDS_TIP_DROP_THE_REQUESTED_CARGO, 0, 0);
        Vector const dropTextPosition = {NNFloatBits(0xbea04189), NNFloatBits(0xbe3f7cee), 0.0f};
        m_DropCargoText = CreateTextControl("DropCargoText", g_ButtonTextStyle, &dropTextPosition,
                                          nullptr, NNFloatBits(0x3e851eb8), captionHeight,
                                          captionArg6, IDS_DROP_CARGO, 1, 0, 1);
        Vector const cancelPosition = {NNFloatBits(0x3e3851ec), NNFloatBits(0xbe560419), 0.0f};
        m_CancelButton = CreateWireButtonControl("DCCancelButton", g_SelectSound, &cancelPosition,
                                               &extents, 0, 0, IDS_TIP_DONT_DROP_REQUESTED_CARGO, 0, 0);
        Vector const cancelTextPosition = {NNFloatBits(0x3d4ccccd), NNFloatBits(0xbe3f7cee), 0.0f};
        m_CancelText = CreateTextControl("DCCancelText", g_ButtonTextStyle, &cancelTextPosition,
                                       nullptr, NNFloatBits(0x3e851eb8), captionHeight,
                                       captionArg6, IDS_CANCEL, 1, 0, 1);

        // A scanner that is still there and ship-class ((class & 3) == 3) gives its pilot name
        // as the title.
        CClientGameobj* const scanner = ClientObjDB_FindObject(g_NNMissionMessageScanner, 0);
        if (scanner != nullptr)
        {
            CBase const* const base = scanner;
            CObject const* const object = base->m_Object;
            if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE))
            {
                // An EH-tracked local in retail: its buffer is freed on the way out and by the
                // unwind funclet.
                struct PilotName
                {
                    HUDWideText name;
                    ~PilotName()
                    {
                        if (name.m_Text != nullptr)
                            free(name.m_Text);
                    }
                };
                PilotName pilot = {{nullptr, 0}};
                GetShipPilotName(object, &pilot.name); // FUN_005472d0
                if (pilot.name.m_Text != nullptr && pilot.name.m_Text[0] != 0)
                {
                    wcscpy(g_NNTextScratchB, pilot.name.m_Text);
                    m_Title->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
                }
            }
        }
    }

    Vector const textOffset = {NNFloatBits(0xbec7ae14), NNFloatBits(0x3e8d4fdf),
                               NNFloatBits(0xbfa4dd2f)};
    m_Text = CreateRichTextWin("MissionMessageText", NNFloatBits(0x3f451eb8),
                             NNFloatBits(0x3ebd70a4), &textOffset, true);

    // Retail's clone-into-list idiom: the list takes a clone of a clone, the first is deleted.
    FmtStrSprintf(&g_NNMissionMessageText, g_NNTextScratchB, g_NNTextScratchCapacity);
    RenderDisplayList body;
    {
        CStyleNode const style(TEXT_STYLE_BODY);
        CRDLNode* const temp = style.Clone();
        RdlAppendNode(body, temp->Clone());
        delete temp;
    }
    AppendTextMaybeXMLRdl(g_NNTextScratchB, (unsigned)wcslen(g_NNTextScratchB),
                          body, false);

    m_Text->SetScrollOrigin(0, 0); // FUN_005798b0
    m_Text->ClearContent();        // FUN_0057b370
    m_Text->AppendContent(body);   // FUN_0057b3e0

    // (0, 0.076, -1.288)
    SetOffset(0.0f, NNFloatBits(0x3d9ba5e3), NNFloatBits(0xbfa4dd2f));
    SetPosition(&m_Position);

    NNMainButtonOnModalOpen();
    NavBarCloseService(true);

    // FUN_004b5060 with the window's OWN +0x04 parent, not the one Create was given (the
    // factory is always called with null, so it is a root window).
    return CWin3D::Create(parent, data);
}

void CNeuroNetMissionMessage::Update()
{
    // FUN_0048adf0.
    CWin3D::Update();

    // Unless this window paused the game, another NeuroNet panel or a base-service window takes
    // it down; a pop-up answers "later" (4) first.
    if (m_PausedGame == 0 &&
        (NNMainButtonHasActivePanel() || NavBarHasServiceWindow())) // FUN_0045a470 / FUN_00442720
    {
        if (m_Kind == KIND_POP_UP)
            g_Server->PopUpDialog(GetPlayerConnectionID(), 4);
        Win3DDeleteTree(this); // children, slot 10, slot 0 with 1
        return;
    }

    // The scan notice counts its 20 seconds. A scanner that is gone, not ship-class, or hostile
    // (FUN_0045a490 == -1) sets the count to 20 at once, so any running frame time closes it.
    if (m_Kind != KIND_SCAN_NOTICE)
        return;
    IObjRW const* const player = GetPlayerObjRW(); // FUN_0054baf0
    CClientGameobj* const scanner = ClientObjDB_FindObject(g_NNMissionMessageScanner, 0);
    bool scannerOk = false;
    if (scanner != nullptr && player != nullptr)
    {
        CBase const* const base = scanner;
        CObject const* const object = base->m_Object;
        if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE) &&
            GetAttitudeClass(player, scanner) != -1)
        {
            scannerOk = true;
        }
    }
    if (!scannerOk)
        m_Elapsed = 20.0f; // 0x41a00000

    // Retail compares the double sum, before rounding, against 20.0f (DAT_005d2688).
    double const sum = GetClientFrameTimeCapped() + (double)m_Elapsed;
    m_Elapsed = (float)sum;
    if (sum > 20.0)
        Win3DDeleteTree(this);
}

void CNeuroNetMissionMessage::Draw()
{
    // FUN_0048af10: drawn only while the cursor is drawn (FUN_0041dd90).
    if (GetClientMouseCursorDrawFlag() != 0)
        CWinControl::Draw(); // tail call FUN_005a0760
}

intptr_t CNeuroNetMissionMessage::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_0048af30 (RET 0xc). Nothing reaches WinControl's slot 42.
    (void)b;
    if (msg != WIN_NOTIFY_CLICK)
        return 0;

    CWinControl* const clicked = reinterpret_cast<CWinControl*>(a);
    if (clicked == m_DropCargoButton)
    {
        // Jettison all of the player's first non-mission, unmounted item of the scanned good
        // (IObjAffect slot 14, +0x38).
        unsigned const arch = Good2Arch(g_NNMissionMessageGood);
        if (arch != 0)
        {
            EquipDesc* const desc = FindPlayerNonMissionEquipRetail(arch); // FUN_004c45d0
            IObjRW* const player = GetPlayerObjRW(); // FUN_0054baf0
            if (desc != nullptr && !desc->m_Equipped && player != nullptr)
            {
                IObjAffect* const affect = player;
                affect->JettisonCargo(desc->m_ID, desc->m_Count, (int)GetPlayerConnectionID());
            }
        }
    }
    else if (clicked == m_CancelButton)
    {
        // Just close.
    }
    else if (clicked == m_YesButton)
    {
        g_Server->PopUpDialog(GetPlayerConnectionID(), 1);
        g_NNScreenUp = false;
    }
    else if (clicked == m_NoButton)
    {
        g_Server->PopUpDialog(GetPlayerConnectionID(), 2);
        g_NNScreenUp = false;
    }
    else if (clicked == m_LaterButton)
    {
        g_Server->PopUpDialog(GetPlayerConnectionID(), 4);
        g_NNScreenUp = false;
    }
    else if (clicked == m_CloseButton || clicked == m_OkButton)
    {
        // The kind is read from DAT_00671ff8, not +0x360. A pop-up answers "close" (8); kinds 0
        // and 5 (no builder sets either) end the game loop.
        int const currentKind = g_NNMissionMessageKind;
        g_NNScreenUp = false;
        if (currentKind == KIND_POP_UP)
        {
            g_Server->PopUpDialog(GetPlayerConnectionID(), 8);
            g_NNScreenUp = false;
        }
        else if (currentKind == 0 || currentKind == 5)
        {
            SetClientQuitRequested(true); // FUN_005b2c50: DAT_0067ecbd = 1
        }
    }
    else
    {
        return 0;
    }

    Win3DDeleteTree(this);
    return 1;
}
