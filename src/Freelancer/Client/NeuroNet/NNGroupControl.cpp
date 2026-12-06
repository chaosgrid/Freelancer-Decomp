// The group and trade request window: its Create, update, request list and the handling of
// incoming invite and trade messages. See NNGroupControl.h.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class NN_GroupControl.

//   FUN_0045fd70 ctor            FUN_00460170 dtor (FUN_00460090 scalar deleting)
//   FUN_00460520 SetChannelTable FUN_00460550 Create
//   FUN_00462a30 ShowControl     FUN_00462a40 ProcessMessage
//   LAB_00462ab0 UpdateInactive  FUN_00462ba0 Update
//   LAB_00462bd0 SetProperty     FUN_00462e30 RefreshRequestDisplay
//   FUN_004632f0 AddTradeRequest FUN_00463630 HandleInviteMessage
//   DAT_0066d8f4 WINFACTORY<NN_GroupControl> (registrar FUN_0046bf90, create FUN_0046c000)

#include "Interface/Controls/NNButtonControl.h"
#include "NNGroupControl.h"

#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientObjDB.h"      // ClientObjDB_FindObject (FUN_005416c0)
#include "Space/HUD/HUD_Maneuvers.h"     // GetHUDManeuvers (DAT_00674a58), RequestManeuver (FUN_004d8e20)
#include "Common/Fonts/IDsRdl.h"
#include "Network/LoginMgr.h"         // g_Server (DAT_0067ecd0), g_ChatServer (DAT_0067ecd4)
#include "NNMainButton.h"    // NN_MainButton::SetGroupButtonAlert / SetGroupButtonMesh
#include "NNModal.h"          // g_NNMainButton (DAT_0066d3f0), NNMainButtonOnModalOpen
#include "Interface/Controls/UIPulse.h"       // g_HUDChromeColorRGBA (DAT_00679bb4)
#include "Space/PlayerBehavior.h"   // GetPlayerObjRW (FUN_0054baf0)
#include "Space/PlayerSpawn.h"      // GetPlayerConnectionID / GetPlayerCharacterID
#include "Interface/Controls/RichDisplay.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"     // RichTextWireButtonControl

#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Server/Pub.h"
#include "Server/GroupChat.h"   // BaseGroupMessage::Type (the group control messages)
#include "Server/IServer.h"
#include "DACOM/DACOM.h"
#include "Resources/StringIDs.h"

#include <ctime>

// DAT_0066d8f4 -- the static initializer runs FUN_0046bf90(&DAT_0066d8f4, "NN_GroupControl").
CWinfactory<CNNGroupControl> g_NNGroupControlFactory("NN_GroupControl");

// Types and helpers local to this file.
namespace
{
    const char g_NNChatCpp[] = "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_Chat.cpp";

    // The group channel's 8-byte record (FUN_00463630 reads [+0] and [+4]; LAB_00462bd0 builds
    // one on the stack for SubmitChat).
    struct NNGroupWireMessage
    {
        unsigned opcode;    // +0x0
        unsigned payload;   // +0x4 a player id (low word) or a connection id
    };

    // DAT_0066da5c -- m_BtnLeave's X. A .bss float nothing in the listing writes, so it is 0.0f;
    // retail reads it from memory where the other button coordinates are .data constants.
    float g_GroupBtnLeaveX = 0.0f;

    // The clock()/1000*1000 stamp (0x10624dd3 multiply, SAR 6, sign fix, IMUL 0x3e8).
    int GroupNowMsRounded()
    {
        int const ticks = (int)clock();
        return (ticks / 1000) * 1000;
    }

    void GroupNotice(int line, char const* message)
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_NNChatCpp, line, message);
    }

    // One text of FUN_00460550's table: an optional StyleNode clone pushed first, then the
    // FUN_0057da40 / FUN_0057eb40 / JustifyNode(1) + TextNode(debug) idiom.
    void LoadGroupText(RenderDisplayList& text, unsigned short style, unsigned ids,
                       wchar_t const* debugText)
    {
        if (style != 0)
        {
            CStyleNode styleCell(style);
            RdlAppendNode(text, styleCell.Clone());
        }
        LoadIDsTextIntoRdl(ids, text, debugText);
    }

    // The discard every FUN_00463630 exit that built nothing takes, and FUN_004632f0's no-name
    // exit.
    void DiscardEntry(ChatMessageEntry* entry)
    {
        if (g_ChatMessageStore != nullptr)
            g_ChatMessageStore->Discard(entry);
    }

    // RDLRef(Prefix) clone, then a clone of every node of Name (the FUN_0046c800 loop).
    void AppendPrefixAndName(ChatMessageEntry* entry, RenderDisplayList& prefix,
                             RenderDisplayList const* name)
    {
        CRDLRefNode ref(prefix);
        RdlAppendNode(entry->body, ref.Clone());
        if (name != nullptr)
            RdlAppendCopy(entry->body, *name);
    }

    // The FUN_0046cd50 lookup on DAT_0066da7c used by every "name" case: key {Id & 0xffff, 0, 0},
    // hit only when the node exists and its RDL pointer is non-null. Retail reads DAT_0066da7c
    // without a null test at each of these sites.
    RenderDisplayList* FindChatNameForWord(unsigned word)
    {
        return g_ChatChannelTable->FindName(ChatIDForPlayer(word & 0xffff));
    }
} // namespace

void NNGroupSendWireMessage(unsigned opcode, ChatID player)
{
    // FUN_0045e360 (cdecl).
    IChatServer* const chatServer = g_ChatServer;
    if (chatServer == nullptr)
        return;
    NNGroupWireMessage message;
    message.opcode = opcode;
    message.payload = player.m_ID & 0xffff;
    chatServer->SubmitChat(ChatID(GetPlayerConnectionID() & 0xffff), sizeof(message), &message,
                           CHAT_ID_GROUP_INVITE, -1);
}

// ---------------------------------------------------------------------------------------------

CNNGroupControl::CNNGroupControl()
    : m_ChannelTable(nullptr)
    , m_ChannelTableGeneration(0)
    , m_ShownFrom(CHAT_ID_NONE)
    , m_ShownShipID(0)
    , Field_0x33c(0)
    , m_BtnClose(nullptr)
    , m_BtnLeave(nullptr)
    , m_BtnAccept(nullptr)
    , m_BtnDecline(nullptr)
    , m_RequestDisplay(nullptr)
    , m_AttentionTitle(nullptr)
{
    // FUN_0045fd70: WinControl, +0x334 = {0}, the set (FUN_0046d100), the list (FUN_00489f40),
    // 25 empty RDLs, the six control pointers 0, then +0x338/+0x33c/+0x330/+0x32c = 0 and
    // +0x334 = DAT_0066da48.
}

CNNGroupControl::~CNNGroupControl()
{
    // FUN_00460170: DAT_0066da84 cleared when it is this; then the RDLs 0x480 .. 0x360, the list
    // and the set go (member destruction order), then WinControl's dtor.
    if (g_ChatGroupControl == this)
        g_ChatGroupControl = nullptr;
}

void CNNGroupControl::SetChannelTable(ChatChannelTable* table)
{
    // FUN_00460520
    m_ChannelTable = table;
    RefreshRequestDisplay();
}

void CNNGroupControl::ShowControl(CWin3D* control)
{
    // FUN_00462a30: OR byte [ECX+0x6c],3.
    control->ShowAndActivate();
}

bool CNNGroupControl::Create(CWin3D* newParent, void* data)
{
    // FUN_00460550 -- Win3D::Create FUN_004b5060(NewParent, 0); Data is not passed on.
    (void)data;
    if (!CWin3D::Create(newParent, nullptr))
        return false;

    m_Offset.x = 0.0f;
    m_Offset.y = 0.052f;     // 0x3d54fdf4
    m_Offset.z = 0.0f;
    SetMesh("Interface\\intro\\objects\\MULTI_attentionreq'd.cmp", 0);
    m_Field2d2 = 1;

    // The 25 texts, in retail's order.
    LoadGroupText(m_Texts[NN_GROUP_TEXT_INVITE_FROM], 0, IDS_RECEIVED_GROUP_INVITATION,
                  L"DEBUG - You have received a group invitation from:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_TRADE_FROM], 0, IDS_RECEIVED_TRADE_REQUEST,
                  L"DEBUG - You have received a trade request from:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_LEAVE_GROUP], TEXT_STYLE_BUTTON, IDS_LEAVE_GROUP, L"DEBUG - Leave Group");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_ACCEPT], TEXT_STYLE_BUTTON, IDS_ACCEPT_INVITATION, L"DEBUG - Accept");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_DECLINE], TEXT_STYLE_BUTTON, IDS_DECLINE_INVITATION, L"DEBUG - Decline");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_ACCEPT_TRADE], TEXT_STYLE_BUTTON, IDS_ACCEPT_REQUEST, L"DEBUG - Accept Trade");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_DECLINE_TRADE], TEXT_STYLE_BUTTON, IDS_DECLINE_REQUEST, L"DEBUG - Decline Trade");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_NO_INVITATIONS], TEXT_STYLE_BODY, IDS_THERE_NO_OUTSTANDING_TRADE_REQUESTS,
                  L"DEBUG - There are no outstanding group invitations.");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_INVITE_SENT], TEXT_STYLE_NOTICE, IDS_GROUP_INVITATION_SENT_TO,
                  L"DEBUG - Group invitation sent to:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_JOINED_GROUP], TEXT_STYLE_NOTICE, IDS_JOINED_INTO_GROUP,
                  L"DEBUG - You have joined into a group with:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_NEW_MEMBER], TEXT_STYLE_NOTICE, IDS_NEW_GROUP_MEMBER, L"DEBUG - New group member:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_LEFT_GROUP], TEXT_STYLE_NOTICE, IDS_LEFT_GROUP,
                  L"DEBUG - You have left your group.");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_MEMBER_LEFT], TEXT_STYLE_NOTICE, IDS_GROUP_MEMBER_LEFT,
                  L"DEBUG - A group member has left:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_ABORT_MISSION], TEXT_STYLE_NOTICE, IDS_MUST_ABORT_COMPLETE_CURRENT_MISSION,
                  L"DEBUG - You must abort or complete your mission.");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_JOIN_FAILED_MISSION], TEXT_STYLE_NOTICE, IDS_FOLLOWING_PLAYER_MISSION_CANNOT_INVITED,
                  L"DEBUG - A player failed to join your group due to already being involved "
                  L"in a mission: ");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_CANNOT_INVITE_SELF], TEXT_STYLE_NOTICE, IDS_CANNOT_INVITE_YOURSELF_JOIN_GROUP,
                  L"DEBUG - You cannot invite yourself to join a group.");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_GROUP_FULL], TEXT_STYLE_NOTICE, IDS_GROUP_FULL_CANNOT_INVITE_ANYONE, L"DEBUG - Your group is full.");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_ALREADY_IN_YOUR_GROUP], TEXT_STYLE_NOTICE, IDS_CANNOT_INVITE_PLAYER_ALREADY_GROUP,
                  L"DEBUG - You cannot invite a player already in your group.");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_CANNOT_JOIN_OWN_GROUP], TEXT_STYLE_NOTICE, IDS_CANNOT_JOIN_OWN_GROUP,
                  L"DEBUG - You cannot join your own group.");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_NOT_INVITED], TEXT_STYLE_NOTICE, IDS_NOT_RECEIVED_INVITATION,
                  L"DEBUG - You have not received an invitation to this group:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_ALREADY_MEMBER], TEXT_STYLE_NOTICE, IDS_ALREADY_MEMBER_GROUP,
                  L"DEBUG - You are already a member of this group:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_GROUP_NOW_FULL], TEXT_STYLE_NOTICE, IDS_SORRY_BUT_GROUP_NOW_FULL,
                  L"DEBUG - Sorry, but this group is now full:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_NOT_IN_GROUP], TEXT_STYLE_NOTICE, IDS_CANNOT_LEAVE_GROUP_SINCE_NOT,
                  L"DEBUG - You cannot leave your group because you are not in a group.");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_PLAYER_DIED], TEXT_STYLE_NOTICE, IDS_A_PLAYER_HAS_DIED, L"DEBUG - A player has died:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_ATTENTION_REQUIRED], 0, IDS_ATTENTION_REQUIRED,
                  L"DEBUG - ATTENTION REQUIRED");

    m_RequestDisplay = static_cast<CRichTextWin*>(
        WinFactoryCreate("RequestDisplay", "RichTextWin", this, nullptr));
    if (m_RequestDisplay != nullptr)
    {
        Vector const attachOffset = {-0.23f, 0.2f, 0.0f};    // DAT_005cef30 / DAT_005cef34
        m_RequestDisplay->SetAttachOffset(&attachOffset);
        m_RequestDisplay->SetNormSize(0.46f, 0.15f);             // DAT_005cef28 / DAT_005cef2c
        m_RequestDisplay->SetAutoScrollbar(true);
        m_RequestDisplay->SetFrameColor(
            reinterpret_cast<unsigned long const*>(g_HUDChromeColorRGBA));
        m_RequestDisplay->SetAlignMode(RICH_ALIGN_MIDDLE);
        m_RequestDisplay->GetToolTipHoverInfo()->m_IDsAlt = 0x1b83;
        m_RequestDisplay->SetToolTipEnabled(true);
    }

    // m_BtnAccept, DAT_0061157c.. = {0.089, 0.021} / {-0.11, -0.03}.
    {
        Vector const position = {-0.11f, -0.03f, 0.0f};
        Vector const half = {0.089f, 0.021f, 0.0f};
        m_BtnAccept = CreateRichTextWireButtonControl(
            "BtnAccept", "ui_select_item", &position, &half, 0, 0, IDS_TIP_GROUP_OFFER_ACCEPT, 0, 0, 0);
        CRDLRefNode ref(m_Texts[NN_GROUP_TEXT_ACCEPT]);
        (*m_BtnAccept->GetTextWinRef())->AppendNode(ref);
    }
    // m_BtnDecline, DAT_0061158c.. = {0.089, 0.021} / {0.12, -0.03}.
    {
        Vector const position = {0.12f, -0.03f, 0.0f};
        Vector const half = {0.089f, 0.021f, 0.0f};
        m_BtnDecline = CreateRichTextWireButtonControl(
            "BtnDecline", "ui_select_item", &position, &half, 0, 0, IDS_TIP_GROUP_OFFER_DECLINE, 0, 0, 0);
        CRDLRefNode ref(m_Texts[NN_GROUP_TEXT_DECLINE]);
        (*m_BtnDecline->GetTextWinRef())->AppendNode(ref);
    }
    // m_BtnLeave, DAT_0061159c.. = {0.089, 0.021} / {DAT_0066da5c, -0.1}.
    {
        Vector const position = {g_GroupBtnLeaveX, -0.1f, 0.0f};
        Vector const half = {0.089f, 0.021f, 0.0f};
        CRichTextWireButtonControl* const leave =
            CreateRichTextWireButtonControl(
                "BtnLeave", "ui_select_item", &position, &half, 0, 0, IDS_TIP_LEAVE_YOUR_CURRENT_GROUP, 0, 0, 0);
        m_BtnLeave = leave;
        CRDLRefNode ref(m_Texts[NN_GROUP_TEXT_LEAVE_GROUP]);
        (*leave->GetTextWinRef())->AppendNode(ref);
    }
    {
        Vector const position = {0.23f, 0.23f, 0.0f};    // 0x3e6b851f
        Vector const half = {0.02f, 0.02f, 0.0f};        // 0x3ca3d70a
        m_BtnClose = CreateButtonControl("BtnClose", "Interface\\NeuroNet\\Inventory\\X.3db",
                                       nullptr, "ui_select_item", nullptr, &position, nullptr,
                                       &half, 0, 0, 0, 0, IDS_TIP_CLOSE, 0, 0);
    }
    // m_AttentionTitle, 0.46 x 0.035 at {-0.23, 0.035 + 0.2, 0}.
    {
        Vector const attachOffset = {-0.23f, 0.035f + 0.2f, 0.0f};
        m_AttentionTitle = CreateRichTextWin("AttentionTitle", 0.46f, 0.035f, &attachOffset, false);
        CStyleNode style1(TEXT_STYLE_BODY);
        m_AttentionTitle->AppendNode(style1);
        CStyleNode style2(TEXT_STYLE_SCREEN_TITLE);
        m_AttentionTitle->AppendNode(style2);
        CRDLRefNode ref(m_Texts[NN_GROUP_TEXT_ATTENTION_REQUIRED]);
        m_AttentionTitle->AppendNode(ref);
    }

    m_BtnLeave->ShowAndActivate();
    m_BtnAccept->ShowAndActivate();
    ShowControl(m_BtnDecline);

    if (g_ChatChannelTable != nullptr)
        SetChannelTable(g_ChatChannelTable);

    RefreshRequestDisplay();
    m_ShownFrom = CHAT_ID_NONE;
    m_ShownShipID = 0;
    WinControlHalfExtentsFromMesh(&m_HalfExtents, &m_MeshHolder);
    return true;
}

bool CNNGroupControl::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // FUN_00462a40
    if (msg == WIN_MSG_SHOW)
    {
        if (m_Parent != nullptr)
            SetPosition(&m_Parent->GetPosition());
        RefreshRequestDisplay();
        return true;
    }
    if (msg == WIN_MSG_HIDE)
    {
        if (m_Parent != nullptr)
            CWin3D::Reparent(this, nullptr);
        HideAndDeactivate();
        RefreshRequestDisplay();
        return true;
    }
    return CWinControl::ProcessMessage(msg, a, b);
}

void CNNGroupControl::UpdateInactive()
{
    // LAB_00462ab0
    if (m_ChannelTable != nullptr && !HasFlag(WIN3D_VISIBLE))
    {
        bool changed = false;
        int const nowMs = GroupNowMsRounded();
        std::list<NNGroupRequest>::iterator it = m_Requests.begin();
        while (it != m_Requests.end())
        {
            // An unsigned age above 20000 ms expires the request.
            if ((unsigned)(nowMs - it->timestampMs) <= 0x4e20)
                break;
            if (it->from.m_ID != CHAT_ID_NONE.m_ID && it->shipID != 0)
                g_Server->StopTradeRequest(it->from.m_ID & 0xffff);    // IServer +0x158
            it = m_Requests.erase(it);
            changed = true;
        }
        // Refresh when the list ran out or stopped with a change.
        if (changed)
            RefreshRequestDisplay();
    }
    // Win3D's child walk, inlined.
    CWin3D::UpdateInactive();
}

void CNNGroupControl::Update()
{
    // FUN_00462ba0
    if (m_ChannelTable != nullptr && m_ChannelTableGeneration != m_ChannelTable->m_Generation)
    {
        m_ChannelTableGeneration = m_ChannelTable->m_Generation;
        RefreshRequestDisplay();
    }
    CWin3D::Update();    // tail jump FUN_005a17b0
}

intptr_t CNNGroupControl::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_00462bd0
    if (msg != WIN_NOTIFY_CLICK)
        return CWinControl::SetProperty(msg, a, b);

    CWinControl* const clicked = reinterpret_cast<CWinControl*>(a);
    if (clicked == m_BtnAccept)
    {
        if (m_ShownFrom.m_ID == CHAT_ID_NONE.m_ID)
            return 0;
        if (m_ShownShipID == 0)
        {
            // Accept the group invitation (opcode 2).
            IChatServer* const chatServer = g_ChatServer;
            if (chatServer != nullptr)
            {
                NNGroupWireMessage message;
                message.opcode = BaseGroupMessage::JOIN;
                message.payload = m_ShownFrom.m_ID & 0xffff;
                chatServer->SubmitChat(ChatID(GetPlayerConnectionID() & 0xffff),
                                       sizeof(message), &message, CHAT_ID_GROUP_INVITE, -1);
            }
        }
        else
        {
            // Accept the trade -- target the trader, then RequestTrade.
            CClientGameobj* const self = ClientObjDB_FindObject(GetPlayerCharacterID(), 1);
            CClientGameobj* const trader = ClientObjDB_FindObject(m_ShownShipID, 1);
            if (self != nullptr && trader != nullptr)
            {
                // The ship bucket's gameobj (null otherwise, used
                // anyway), its object via IObjInspect slot 84 (+0x150), narrowed by 0x503.
                CClientGameobj* const shipGo = (self->GetManagerKind() == ClientGameobjKind::SHIP) ? self : nullptr;
                CObject* const obj = const_cast<CObject*>(shipGo->Cobject());
                CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);
                ship->SetTarget(static_cast<IObjRW*>(trader));
                g_Server->RequestTrade(GetPlayerConnectionID(), m_ShownFrom.m_ID & 0xffff);
            }
        }
        m_Requests.erase(m_Requests.begin());
        RefreshRequestDisplay();
        if (m_Requests.empty())
            NNMainButtonOnModalOpen();
        return 0;
    }

    if (clicked == m_BtnDecline)
    {
        if (m_ShownFrom.m_ID == CHAT_ID_NONE.m_ID)
            return CWinControl::SetProperty(msg, a, b);
        if (m_ShownShipID != 0)
            g_Server->StopTradeRequest(m_ShownFrom.m_ID & 0xffff);
        m_Requests.erase(m_Requests.begin());
        RefreshRequestDisplay();
        if (m_Requests.empty())
            NNMainButtonOnModalOpen();
        return CWinControl::SetProperty(msg, a, b);
    }

    if (clicked == m_BtnLeave)
    {
        // Leave the group (opcode 1, own connection id).
        IChatServer* const chatServer = g_ChatServer;
        if (chatServer == nullptr)
            return 0;

        unsigned const connWord = GetPlayerConnectionID() & 0xffff;
        NNGroupWireMessage message;
        message.opcode = BaseGroupMessage::LEAVE;
        message.payload = connWord;
        chatServer->SubmitChat(ChatID(connWord), sizeof(message), &message,
                               CHAT_ID_GROUP_INVITE, -1);
        return 0;
    }

    if (clicked == m_BtnClose)
        NNMainButtonOnModalOpen();    // 0x00462e07
    return CWinControl::SetProperty(msg, a, b);
}

void CNNGroupControl::RefreshRequestDisplay()
{
    // FUN_00462e30
    m_ShownFrom = CHAT_ID_NONE;
    m_ShownShipID = 0;
    if (!m_Requests.empty())
    {
        m_ShownFrom = m_Requests.front().from;
        m_ShownShipID = m_Requests.front().shipID;
    }

    if (m_ShownFrom.m_ID == CHAT_ID_NONE.m_ID)
    {
        m_BtnAccept->ClearFlags(WIN3D_ACTIVE);
        m_BtnDecline->ClearFlags(WIN3D_ACTIVE);
        m_RequestDisplay->ClearContent();
        CJustifyNode justify(TEXT_JUSTIFY_CENTER);    // JustifyNode(1)
        m_RequestDisplay->AppendNode(justify);
        CStyleNode style(TEXT_STYLE_BODY);
        m_RequestDisplay->AppendNode(style);
        CRDLRefNode ref(m_Texts[NN_GROUP_TEXT_NO_INVITATIONS]);
        m_RequestDisplay->AppendNode(ref);

        // g_NNMainButton && !(Flags & 2) -> FUN_0045da10(0) and
        // FUN_0045da50(0) on it (the plain request icon, no alert colour).
        if (g_NNMainButton != nullptr && !HasFlag(WIN3D_VISIBLE))
        {
            g_NNMainButton->SetGroupButtonAlert(false);
            g_NNMainButton->SetGroupButtonMesh(GROUP_BUTTON_MESH_REQUEST);
        }
    }
    else
    {
        m_BtnAccept->SetFlags(WIN3D_ACTIVE);
        m_BtnDecline->SetFlags(WIN3D_ACTIVE);
        m_RequestDisplay->ClearContent();
        {
            CJustifyNode justify(TEXT_JUSTIFY_CENTER);    // JustifyNode(1)
            m_RequestDisplay->AppendNode(justify);
            CStyleNode style(TEXT_STYLE_BODY);
            m_RequestDisplay->AppendNode(style);
        }

        CRichTextWin* const acceptCaption = *m_BtnAccept->GetTextWinRef();
        CRichTextWin* const declineCaption = *m_BtnDecline->GetTextWinRef();
        if (m_ShownShipID == 0)
        {
            // A group invitation.
            CRDLRefNode what(m_Texts[NN_GROUP_TEXT_INVITE_FROM]);
            m_RequestDisplay->AppendNode(what);
            acceptCaption->ClearContent();
            CRDLRefNode acceptRef(m_Texts[NN_GROUP_TEXT_ACCEPT]);
            acceptCaption->AppendNode(acceptRef);
            declineCaption->ClearContent();
            CRDLRefNode declineRef(m_Texts[NN_GROUP_TEXT_DECLINE]);
            declineCaption->AppendNode(declineRef);
        }
        else
        {
            // A trade request.
            CRDLRefNode what(m_Texts[NN_GROUP_TEXT_TRADE_FROM]);
            m_RequestDisplay->AppendNode(what);
            acceptCaption->ClearContent();
            CRDLRefNode acceptRef(m_Texts[NN_GROUP_TEXT_ACCEPT_TRADE]);
            acceptCaption->AppendNode(acceptRef);
            declineCaption->ClearContent();
            CRDLRefNode declineRef(m_Texts[NN_GROUP_TEXT_DECLINE_TRADE]);
            declineCaption->AppendNode(declineRef);
        }

        {
            CParagraphNode para;
            m_RequestDisplay->AppendNode(para);
            CJustifyNode justify(TEXT_JUSTIFY_CENTER);    // JustifyNode(1)
            m_RequestDisplay->AppendNode(justify);
            CStyleNode style(0xd5ec);
            m_RequestDisplay->AppendNode(style);
        }

        // A non-null name list from the channel table goes in through FUN_0057b3e0.
        if (m_ChannelTable != nullptr)
        {
            RenderDisplayList* const name = m_ChannelTable->FindName(m_ShownFrom);
            if (name != nullptr)
                m_RequestDisplay->AppendContent(*name);
        }

        // g_NNMainButton && !(Flags & 2) -> FUN_0045da10(1) and
        // FUN_0045da50(ShipId == 0 ? 2 : 1) -- the group or the trade request icon.
        if (g_NNMainButton != nullptr && !HasFlag(WIN3D_VISIBLE))
        {
            g_NNMainButton->SetGroupButtonAlert(true);
            g_NNMainButton->SetGroupButtonMesh(m_ShownShipID == 0 ? GROUP_BUTTON_MESH_GROUP_REQUEST : GROUP_BUTTON_MESH_TRADE_REQUEST);
        }
    }

    // m_BtnLeave shows while the group has members.
    if (!m_GroupMembers.empty())
        m_BtnLeave->SetFlags(WIN3D_ACTIVE);
    else
        m_BtnLeave->ClearFlags(WIN3D_ACTIVE);
}

void CNNGroupControl::AddTradeRequest(unsigned shipID)
{
    // FUN_004632f0. A pending request from this ship already exists.
    for (std::list<NNGroupRequest>::iterator it = m_Requests.begin(); it != m_Requests.end(); ++it)
    {
        if (it->shipID != 0 && it->shipID == shipID)
            return;
    }

    // The sender is the ship's owning player when its object is a
    // CSimple (class bits 3), else FUN_0054bb00 (DAT_00673344); no object -> {0}.
    NNGroupRequest request;
    request.timestampMs = 0;
    request.from = CHAT_ID_NONE;
    request.shipID = shipID;
    CClientGameobj* const go = ClientObjDB_FindObject(shipID, 1);
    if (go != nullptr)
    {
        CObject* const obj = go->GetObject();
        unsigned owner;
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SIMPLE))
            owner = static_cast<CSimple*>(obj)->GetOwnerPlayer();
        else
            owner = GetPlayerConnectionID();
        request.from = ChatIDForPlayer(owner & 0xffff);
    }

    request.timestampMs = GroupNowMsRounded();
    m_Requests.push_back(request);
    RefreshRequestDisplay();

    // "Trade request from" + the sender's name, or the entry discarded.
    ChatMessageEntry* const entry = ChatAcquireEntry();
    RenderDisplayList* const name = g_ChatChannelTable->FindName(request.from);
    if (name == nullptr)
    {
        DiscardEntry(entry);
        return;
    }
    CStyleNode style(TEXT_STYLE_NOTICE);
    RdlAppendNode(entry->body, style.Clone());
    AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_TRADE_FROM], name);
    ChatCommitEntries();
}

void CNNGroupControl::RemoveTradeRequest(unsigned shipID)
{
    // Nothing found: no refresh.
    for (std::list<NNGroupRequest>::iterator it = m_Requests.begin(); it != m_Requests.end(); ++it)
    {
        if (it->shipID != 0 && it->shipID == shipID)
        {
            m_Requests.erase(it);
            RefreshRequestDisplay();
            return;
        }
    }
}

void CNNGroupControl::ClearMembersAndRequests()
{
    m_GroupMembers.clear();
    m_Requests.clear();
}

void CNNGroupControl::HandleInviteMessage(void const* buffer, unsigned sizeBytes)
{
    // FUN_00463630
    if (sizeBytes != 8)
    {
        GroupNotice(0x8df, "Received mis-sized invite message.\n");
        return;
    }

    ChatMessageEntry* const entry = ChatAcquireEntry();
    NNGroupWireMessage const* const message = static_cast<NNGroupWireMessage const*>(buffer);
    unsigned const payload = message->payload;
    ChatID const key = ChatIDForPlayer(payload & 0xffff);

    // Each case either appends to Entry and commits (LAB_00464b5b: FUN_004686e0 inlined, then
    // FUN_004684e0) or discards it (caseD_11 / caseD_13).
    RenderDisplayList* name = nullptr;
    switch (message->opcode)
    {
    case BaseGroupMessage::INVITE:
    case BaseGroupMessage::LEAVE:
    case BaseGroupMessage::JOIN:
        // Server-side opcodes.
        GroupNotice(0x8ef, "Received a group command on a client. This is illegal.\n");
        DiscardEntry(entry);
        return;

    case BaseGroupMessage::INVITE_SENT:
        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_INVITE_SENT], name);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::INVITE_RECEIVED:
    {
        // An identical pending invitation -> nothing.
        for (std::list<NNGroupRequest>::iterator it = m_Requests.begin(); it != m_Requests.end();
             ++it)
        {
            if (it->from.m_ID == key.m_ID && it->shipID == 0)
            {
                DiscardEntry(entry);
                return;
            }
        }
        NNGroupRequest request;
        request.timestampMs = GroupNowMsRounded();
        request.from = key;
        request.shipID = 0;
        m_Requests.push_back(request);
        RefreshRequestDisplay();

        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        CStyleNode style(TEXT_STYLE_NOTICE);
        RdlAppendNode(entry->body, style.Clone());
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_INVITE_FROM], name);
        ChatCommitEntries();
        return;
    }

    case BaseGroupMessage::JOINED_GROUP:
    {
        // Every pending invitation (ShipId 0, From set) is dropped.
        bool erased = false;
        std::list<NNGroupRequest>::iterator it = m_Requests.begin();
        while (it != m_Requests.end())
        {
            if (it->shipID == 0 && it->from.m_ID != CHAT_ID_NONE.m_ID)
            {
                it = m_Requests.erase(it);
                erased = true;
            }
            else
            {
                ++it;
            }
        }
        if (erased)
            RefreshRequestDisplay();
        m_GroupMembers.insert(key.m_ID);
        RefreshRequestDisplay();

        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_JOINED_GROUP], name);
        ChatCommitEntries();
        return;
    }

    case BaseGroupMessage::MEMBER_JOINED:
        // The invitation from this player, if pending, is dropped.
        if (key.m_ID != CHAT_ID_NONE.m_ID)
        {
            for (std::list<NNGroupRequest>::iterator it = m_Requests.begin();
                 it != m_Requests.end(); ++it)
            {
                if (it->shipID == 0 && it->from.m_ID == key.m_ID)
                {
                    m_Requests.erase(it);
                    RefreshRequestDisplay();
                    break;
                }
            }
        }
        m_GroupMembers.insert(key.m_ID);
        RefreshRequestDisplay();

        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_NEW_MEMBER], name);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::MEMBER_REMOVED_FROM_GROUP:
    {
        m_GroupMembers.clear();
        RefreshRequestDisplay();

        // A player ship flying behaviour 10 (formation) is switched to
        // maneuver 0x13.
        CHUD_Maneuvers* const hud = GetHUDManeuvers();
        if (hud != nullptr)
        {
            IObjRW* const playerRw = GetPlayerObjRW();
            if (playerRw != nullptr)
            {
                CClientGameobj* const playerGo =
                    static_cast<CClientGameobj*>(playerRw);
                CObject* const obj = playerGo->GetObject();
                if (obj != nullptr &&
                    IsObjectClass(obj, CObject::CLASS_SHIP))
                {
                    IBehaviorManager* const behavior =
                        static_cast<CEqObj*>(obj)->GetBehaviorInterface();
                    if (behavior != nullptr && behavior->GetCurrentBehaviorIndex() == BEHAVIOR_FORMATION)
                        hud->RequestManeuver(BEHAVIOR_FREE_FLIGHT, false);
                }
            }
        }

        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_LEFT_GROUP], nullptr);
        ChatCommitEntries();
        return;
    }

    case BaseGroupMessage::MEMBER_LEFT:
        m_GroupMembers.erase(key.m_ID);
        RefreshRequestDisplay();

        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_MEMBER_LEFT], name);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::CANNOT_INVITE_SELF:
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_CANNOT_INVITE_SELF], nullptr);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::GROUP_FULL:
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_GROUP_FULL], nullptr);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::ALREADY_IN_YOUR_GROUP:
        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_ALREADY_IN_YOUR_GROUP], name);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::CANNOT_JOIN_OWN_GROUP:
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_CANNOT_JOIN_OWN_GROUP], nullptr);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::NOT_INVITED:
        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_NOT_INVITED], name);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::ALREADY_MEMBER:
        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_ALREADY_MEMBER], name);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::JOIN_FAILED_MISSION:
        // The full payload dword against DAT_00673344.
        if (payload == GetPlayerConnectionID())
        {
            AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_ABORT_MISSION], nullptr);
            ChatCommitEntries();
            return;
        }
        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_JOIN_FAILED_MISSION], name);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::GROUP_NOW_FULL:
        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_GROUP_NOW_FULL], name);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::NOT_IN_GROUP:
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_NOT_IN_GROUP], nullptr);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::PLAYER_DIED:
        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_PLAYER_DIED], name);
        ChatCommitEntries();
        return;

    default:
        // 0x11, 0x13 and anything above 0x14.
        break;
    }

    // No name, or an opcode with nothing to say.
    DiscardEntry(entry);
}
