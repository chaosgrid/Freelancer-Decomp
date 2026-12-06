// PageServerSelect: the multiplayer server browser (filtered, sortable table of the login
// manager's servers). Declared in PageServerSelect.h.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageServerSelect.

#include "PageServerSelect.h"

#include "NeuroNet/Chat/ChatInit.h"         // TEXT_STYLE_* (the text style ids)
#include "Network/ConnectFlow.h"      // ConnectToServer (FUN_005a8770)
#include "DACOM/DACOM.h"             // FDUMP
#include "Common/Fonts/FontImp.h"          // FindMenuFontImp (FUN_004177b0)
#include "Core/Globals.h"           // g_Client (DAT_0067ecb8), g_Display
#include "Core/FrameTimer.h"        // GetClientFrameTimeCapped
#include "Common/Fonts/IDsRdl.h"           // LoadIDs, LoadIDsCut, LoadStyledIDs, PackTextAttributes, RdlAppendNode, ...
#include "Common/Fonts/IDsStrings.h"       // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/Mouse.h"     // MouseSetCursor (FUN_0041dde0)
#include "Interface/LoadingScreen.h"    // LoadingScreenStart (FUN_00579290)
#include "Network/LoginMgr.h"         // g_LoginMgr (DAT_0067e7b8), g_InternetServerList
#include "Interface/UISounds.h"      // PlayUISoundSlot (FUN_00564570), PlayOrRewindUISoundSlot
#include "NeuroNet/Dialogs/NNPrompt.h"         // NNPromptRunTextEntry (FUN_00473f70)
#include "Interface/Controls/NNTextControl.h"   // CNNTextControl (TextControl, FUN_0058a110)
#include "Interface/Controls/UIPulse.h"       // g_HUDChromeColorRGBA (DAT_00679bb4)
#include "Core/RegKeyStack.h"     // RegKeyStack
#include "Interface/ServerFilterDialog.h" // ServerFilterDialogRun (FUN_005637b0)
#include "Interface/Controls/ToolTipHoverInfo.h"     // ToolTipHoverInfo
#include "Interface/UIPage/UIFastTable.h"
#include "Interface/UIPage/UIRichTextWin.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/UIPage/UITextMsgButton.h"
#include "Common/Graphics/OpenGL.h"   // Win3DVec3Add (FUN_00423b30)
#include "Interface/WinFactory.h"       // WinFactoryCreate (FUN_0059db20)
#include "MenuNavState.h"

#include "Resources/StringIDs.h"

#include <stdint.h>
#include <stdlib.h>
#include <wchar.h>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

// Helpers local to this file.
namespace
{
    // DAT_0067ab20.
    CPageServerSelect g_PageServerSelect;

    char const g_IntroCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Interface\\Intro.cpp";

    char const g_ServerTableKey[] = "ServerTable"; // s_ 0x005e2c4c (also the widget name)

    // .rdata:005e2604 -- the column captions.
    unsigned const g_ColumnHeaderIDs[8] = {0x747, 0x745, 0x746, 0x748,
                                          0x749, 0x74a, 0x74b, 0x74c};
    // .rdata:005e2624 -- the header cells' tool tips.
    unsigned const g_ColumnHeaderTipIDs[8] = {0xac0, 0xabe, 0xabf, 0xac1,
                                             0xac2, 0xac3, 0xac4, 0xac5};
    // .rdata:005e2644 -- the column edges Create writes when the registry has none.
    float const g_DefaultColumnEdges[8] = {0.0f,         0.371596009f, 0.553894997f,
                                          0.664525986f, 0.756824017f, 0.875788987f,
                                          0.992121994f, 1.06441998f};

    // -----------------------------------------------------------------------------------------
    // The sixteen column comparators (cdecl, "A before B"). CLoginMgr::GetFilteredServers sorts
    // with one of them. Unsigned compares throughout.

    // LAB_00565e50 -- column 0.
    bool CompareNameAsc(ServerInfo const* a, ServerInfo const* b)
    {
        return _wcsicoll(a->name.c_str(), b->name.c_str()) < 0;
    }

    // FUN_00565db0 -- column 1, the address (+0x10).
    bool CompareAddressAsc(ServerInfo const* a, ServerInfo const* b)
    {
        return (unsigned)a->ipAddress < (unsigned)b->ipAddress;
    }

    // FUN_00565dd0 -- column 2: known logins first; two known -> the later login time first;
    // two unknown -> by name.
    bool CompareKnownAsc(ServerInfo const* a, ServerInfo const* b)
    {
        bool const knownA = g_LoginMgr.IsKnownLogin(*a);
        bool const knownB = g_LoginMgr.IsKnownLogin(*b);
        if (knownA)
        {
            if (!knownB)
                return true;
            unsigned const timeA = g_LoginMgr.GetLoginTime(*a);
            unsigned const timeB = g_LoginMgr.GetLoginTime(*b);
            return timeA > timeB;
        }
        if (knownB)
            return false;
        return a->name < b->name;
    }

    // FUN_00565e90 -- column 3 (unsigned, so pings -1 / -2 sort last).
    bool ComparePingAsc(ServerInfo const* a, ServerInfo const* b)
    {
        return (unsigned)a->ping < (unsigned)b->ping;
    }

    // FUN_00565eb0 -- column 4: players, then the maximum.
    bool ComparePlayersAsc(ServerInfo const* a, ServerInfo const* b)
    {
        if (a->playerCount != b->playerCount)
            return (unsigned)a->playerCount < (unsigned)b->playerCount;
        return (unsigned)a->maxPlayers < (unsigned)b->maxPlayers;
    }

    // FUN_00565ee0 -- column 5.
    bool CompareVersionAsc(ServerInfo const* a, ServerInfo const* b)
    {
        return a->version < b->version;
    }

    // FUN_00565f00 -- column 6: LAN (+0x3e) first; ties fall back to the pointers.
    bool CompareLanAsc(ServerInfo const* a, ServerInfo const* b)
    {
        if (a->lan != 0)
        {
            if (b->lan == 0)
                return true;
        }
        else if (b->lan != 0)
        {
            return false;
        }
        return std::less<ServerInfo const*>()(a, b);
    }

    // FUN_00565f30 -- column 7: password first, then PvP, then the pointers.
    bool CompareLockAsc(ServerInfo const* a, ServerInfo const* b)
    {
        if (a->password != 0)
        {
            if (b->password == 0)
                return true;
        }
        else if (b->password != 0)
        {
            return false;
        }
        if (a->allowPvp != 0)
        {
            if (b->allowPvp == 0)
                return true;
        }
        else if (b->allowPvp != 0)
        {
            return false;
        }
        return std::less<ServerInfo const*>()(a, b);
    }

    // LAB_00566030 -- the descending comparators mirror the ascending ones.
    bool CompareNameDesc(ServerInfo const* a, ServerInfo const* b)
    {
        return _wcsicoll(a->name.c_str(), b->name.c_str()) > 0;
    }

    // FUN_00565fa0.
    bool CompareAddressDesc(ServerInfo const* a, ServerInfo const* b)
    {
        return (unsigned)b->ipAddress < (unsigned)a->ipAddress;
    }

    // FUN_00565fc0.
    bool CompareKnownDesc(ServerInfo const* a, ServerInfo const* b)
    {
        bool const knownA = g_LoginMgr.IsKnownLogin(*a);
        bool const knownB = g_LoginMgr.IsKnownLogin(*b);
        if (knownA)
        {
            if (!knownB)
                return false;
            unsigned const timeA = g_LoginMgr.GetLoginTime(*a);
            unsigned const timeB = g_LoginMgr.GetLoginTime(*b);
            return timeA < timeB;
        }
        if (knownB)
            return true;
        return a->name > b->name;
    }

    // FUN_00566070.
    bool ComparePingDesc(ServerInfo const* a, ServerInfo const* b)
    {
        return (unsigned)b->ping < (unsigned)a->ping;
    }

    // FUN_00566090.
    bool ComparePlayersDesc(ServerInfo const* a, ServerInfo const* b)
    {
        if (b->playerCount != a->playerCount)
            return (unsigned)b->playerCount < (unsigned)a->playerCount;
        return (unsigned)b->maxPlayers < (unsigned)a->maxPlayers;
    }

    // FUN_005660c0.
    bool CompareVersionDesc(ServerInfo const* a, ServerInfo const* b)
    {
        return b->version < a->version;
    }

    // FUN_005660e0.
    bool CompareLanDesc(ServerInfo const* a, ServerInfo const* b)
    {
        if (a->lan != 0)
        {
            if (b->lan == 0)
                return false;
        }
        else if (b->lan != 0)
        {
            return true;
        }
        return std::less<ServerInfo const*>()(b, a);
    }

    // FUN_00566110.
    bool CompareLockDesc(ServerInfo const* a, ServerInfo const* b)
    {
        if (a->password != 0)
        {
            if (b->password == 0)
                return false;
        }
        else if (b->password != 0)
        {
            return true;
        }
        if (a->allowPvp != 0)
        {
            if (b->allowPvp == 0)
                return false;
        }
        else if (b->allowPvp != 0)
        {
            return true;
        }
        return std::less<ServerInfo const*>()(b, a);
    }

    // .data:00614aa0 / .data:00614ac0.
    ServerCompareFn const g_AscendingCompare[8] = {
        CompareNameAsc,    CompareAddressAsc, CompareKnownAsc,  ComparePingAsc,
        ComparePlayersAsc, CompareVersionAsc, CompareLanAsc, CompareLockAsc};
    ServerCompareFn const g_DescendingCompare[8] = {
        CompareNameDesc,    CompareAddressDesc, CompareKnownDesc,  ComparePingDesc,
        ComparePlayersDesc, CompareVersionDesc, CompareLanDesc, CompareLockDesc};

} // namespace

// ---------------------------------------------------------------------------------------------
// ServerRowData

CPageServerSelect::CServerRowData::CServerRowData(ServerInfo const& source)
{
    // Retail default-constructs Info inline, then assigns it memberwise.
    m_Info = source;
}

CPageServerSelect::CServerRowData::~CServerRowData()
{
}

// ---------------------------------------------------------------------------------------------

CPageServerSelect::CPageServerSelect()
    : UIPage::CMasterWin(m_Desc.GetPageData())
    , m_Result(0)
    , m_Connect(nullptr)
    , m_MainMenu(nullptr)
    , m_SetFilter(nullptr)
    , m_ServerTable(nullptr)
    , m_ServerScroll(nullptr)
    , m_ListServerStatus(nullptr)
    , m_ServerDetails(nullptr)
    , m_Refresh(nullptr)
    , m_Title(nullptr)
    , m_SubTitle(nullptr)
    , m_ServerInfoBox(nullptr)
    , m_ServerSelectBox(nullptr)
    , m_Legend(nullptr)
    , m_Version(nullptr)
    , m_InfoBoxHome{0.0f, 0.0f, 0.0f}
    , m_SelectBoxHome{0.0f, 0.0f, 0.0f}
    , m_SlideT(0.0)
    , m_Leaving(0)
    , m_LeaveDirection(SERVER_SELECT_LEAVE_NONE)
    , m_FirstVisible(0)
    , m_UpPip(nullptr)
    , m_DownPip(nullptr)
    , m_Locked(nullptr)
    , m_Skull(nullptr)
    , m_GrayLock(nullptr)
    , m_GraySkull(nullptr)
    , m_BlueLock(nullptr)
    , m_BlueSkull(nullptr)
    , m_ServerConnectImage(nullptr)
    , m_ServerNoConnectImage(nullptr)
    , m_ListRequested(0)
    , m_SortColumn(2)
    , m_Ascending{1, 1, 1, 1, 1, 1, 1, 1}
    , m_SelectedServerID(0xffffffff)
    , m_ListStatus(IGunConnection::STATUS_DISCONNECTED)
{
    // FUN_0056d510. Retail leaves +0xf0..+0x114 and the images unwritten; the static object
    // starts zeroed, which is what the initialisers above reproduce.
}

CPageServerSelect::~CPageServerSelect()
{
    // FUN_005723b0. The ServerFilter at +0x2a4 has no destructor.
}

bool CPageServerSelect::SaveEdges()
{
    // FUN_0056daa0: keys created with KEY_ALL_ACCESS (0x2001f); every key left on the stack is
    // closed at the end, HKCU included, as retail.
    bool saved = false;
    RegKeyStack keys;
    if (keys.Create(g_FreelancerRegKey, 0x2001f) == nullptr)
        return false;
    if (keys.Create(g_ServerTableKey, 0x2001f) == nullptr)
        return false;
    if (m_Edges.SaveToRegistry(&keys))
        saved = true;
    keys.PopClose();
    return saved;
}

void CPageServerSelect::Destroy()
{
    // FUN_0056d8f0.
    UnregisterEvent(USER_CANCEL);
    if (m_ServerTable != nullptr)
    {
        // The images are destroyed on the TRC they were made on, fetched each time.
        m_ServerTable->GetEdges(&m_Edges);
        SaveEdges();
        m_ServerTable->GetDeviceTRC()->DestroyImage(m_UpPip);
        m_ServerTable->GetDeviceTRC()->DestroyImage(m_DownPip);
        m_ServerTable->GetDeviceTRC()->DestroyImage(m_Locked);
        m_ServerTable->GetDeviceTRC()->DestroyImage(m_Skull);
        m_ServerTable->GetDeviceTRC()->DestroyImage(m_GrayLock);
        m_ServerTable->GetDeviceTRC()->DestroyImage(m_GraySkull);
        m_ServerTable->GetDeviceTRC()->DestroyImage(m_BlueLock);
        m_ServerTable->GetDeviceTRC()->DestroyImage(m_BlueSkull);
        m_Refresh->GetDeviceTRC()->DestroyImage(m_ServerConnectImage);
        m_Refresh->GetDeviceTRC()->DestroyImage(m_ServerNoConnectImage);
    }
    UIPage::CMasterWin::Destroy();

    if (m_Version != nullptr)
    {
        delete m_Version;
        m_Version = nullptr;
    }
    m_Connect = nullptr;
    m_MainMenu = nullptr;
    m_SetFilter = nullptr;
    m_ServerTable = nullptr;
    m_ServerScroll = nullptr;
    m_ServerDetails = nullptr;
    m_ListServerStatus = nullptr;
    m_Refresh = nullptr;
    m_Title = nullptr;
    m_ServerInfoBox = nullptr;
    m_ServerSelectBox = nullptr;
    m_SubTitle = nullptr;
    m_Legend = nullptr;
    MouseSetCursor("Arrow", true);
}

bool CPageServerSelect::Create(CWin3D* newParent, void* /*Payload*/)
{
    // FUN_0056dbf0. Unlike the other intro pages, a failed MasterWin::Create returns at once.
    if (!UIPage::CMasterWin::Create(newParent, nullptr))
        return false;

    m_ListRequested = 0;
    m_ListStatus = IGunConnection::STATUS_DISCONNECTED;
    m_Filter.SetVersionMin((unsigned)g_Client.packedVersion);
    m_Filter.SetVersionMax((unsigned)g_Client.packedVersion);
    m_SelectedServerID = 0xffffffff;
    m_Result = MENU_STATE_NONE;

    m_Connect = static_cast<CUITextMsgButton*>(FindWidget("Connect"));
    m_MainMenu = static_cast<CUITextMsgButton*>(FindWidget("MainMenu"));
    m_SetFilter = static_cast<CUITextMsgButton*>(FindWidget("SetFilter"));
    m_ServerTable = static_cast<CUIFastTable*>(FindWidget(g_ServerTableKey));
    m_ServerScroll = static_cast<CUIScroll*>(FindWidget("ServerScroll"));
    m_ServerDetails = static_cast<CUIRichTextWin*>(FindWidget("ServerDetails"));
    m_ListServerStatus = static_cast<CUIRichTextWin*>(FindWidget("ListServerStatus"));
    m_Refresh = static_cast<CUITextMsgButton*>(FindWidget("Refresh"));
    m_Title = static_cast<CUIRichTextWin*>(FindWidget("Title"));
    m_ServerInfoBox = FindWidget("ServerInfoBox");
    m_ServerSelectBox = FindWidget("ServerSelectBox");
    m_SubTitle = static_cast<CUIRichTextWin*>(FindWidget("SubTitle"));
    m_Legend = static_cast<CUIRichTextWin*>(FindWidget("Legend"));

    // The "Version" TextControl: the IDS 0x4f7 format with the version word's (DAT_0067ecba)
    // high then low byte as its text (property 0x1d); hidden.
    m_Version = WinFactoryCreate("Version", "TextControl", this, nullptr);
    if (m_Version != nullptr)
    {
        CNNTextControl* const versionText = static_cast<CNNTextControl*>(m_Version);
        IFont* const normalFont = FindMenuFontImp("Normal");
        float const height =
            (float)(unsigned)normalFont->GetLineHeight() * 0.002f;
        Vector const position = {0.319999993f, -0.349999994f, -1.0f};
        versionText->Init("Normal", &position, nullptr, 0.25f, height, 1.0f, 0, 1, 0, 0);
        wchar_t format[0x100];
        GetIDsStringWWithRawFallback(IDS_VERSION_FORMAT, format, 0x100);
        unsigned const versionWord =
            ((unsigned)g_Client.packedVersion >> 16) & 0xffff;
        wchar_t text[0x100];
        swprintf(text, 0x100, format, (versionWord >> 8) & 0xff, versionWord & 0xff);
        versionText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
        m_Version->HideAndDeactivate();
    }

    RegisterEvent(USER_CANCEL);

    // The last two images are made on Refresh's TRC.
    m_UpPip = m_ServerTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\uppip.bmp");
    m_DownPip = m_ServerTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\DownPip.bmp");
    m_Locked = m_ServerTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\Locked.bmp");
    m_Skull = m_ServerTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\Skull.bmp");
    m_GrayLock =
        m_ServerTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\GrayLocked.bmp");
    m_GraySkull =
        m_ServerTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\GraySkull.bmp");
    m_BlueLock =
        m_ServerTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\BlueLocked.bmp");
    m_BlueSkull =
        m_ServerTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\BlueSkull.bmp");
    m_ServerConnectImage =
        m_Refresh->GetDeviceTRC()->CreateImage("interface\\intro\\images\\MULTI_ServerConnect.bmp");
    m_ServerNoConnectImage = m_Refresh->GetDeviceTRC()->CreateImage(
        "interface\\intro\\images\\MULTI_ServerNoConnect.bmp");

    m_Connect->GetToolTipHoverInfo()->m_IDsAlt = 0xac7;
    m_MainMenu->GetToolTipHoverInfo()->m_IDsAlt = 0xac6;
    m_SetFilter->GetToolTipHoverInfo()->m_IDsAlt = 0xaf0;
    m_ServerDetails->GetToolTipHoverInfo()->m_IDsAlt = 0xac8;
    m_ListServerStatus->GetToolTipHoverInfo()->m_IDsAlt = 0xade;
    m_Refresh->GetToolTipHoverInfo()->m_IDsAlt = 0xac9;

    m_ServerTable->SetTipMode(TABLE_TIP_CELL);

    // In retail's order.
    LoadIDs(m_TextYes, IDS_SERVER_SELECT_YES);
    LoadIDs(m_TextNo, IDS_SERVER_SELECT_NO);
    RdlClear(m_PingUnknown);
    {
        CTextNode const node(L"????", -1); // .rdata 0x005e2c84
        RdlAppendClone(m_PingUnknown, node);
    }
    RdlClear(m_PingNone);
    {
        CTextNode const node(L"-", -1); // DAT_005e2c7c
        RdlAppendClone(m_PingNone, node);
    }
    LoadIDs(m_ServerNameText, IDS_SERVER_NAME);
    LoadIDs(m_DetailsHeader, IDS_SERVER_DESCRIPTION);
    LoadIDs(m_DetailsPassword, IDS_SERVER_REQUIRES_PASSWORD_CONNECT);
    LoadIDs(m_DetailsNoNewPlayers, IDS_ACCOUNT_CREATION_DISABLED_SERVER);
    LoadIDsCut(m_DetailsRestricted, IDS_OTHER_INFORMATION);
    LoadStyledIDs(m_SubTitleText, TEXT_STYLE_SCREEN_SUBTITLE, IDS_SELECT_A_SERVER);
    LoadStyledIDs(m_TitleText, TEXT_STYLE_SCREEN_TITLE, IDS_FREELANCER_SERVERS);
    LoadStyledIDs(m_StatusDisconnected, TEXT_STYLE_DISABLED, IDS_MP_GLOBAL_SERVER_DISCONNECTED);
    LoadStyledIDs(m_StatusConnecting, TEXT_STYLE_DISABLED, IDS_MP_GLOBAL_SERVER_CONNECTING);
    LoadStyledIDs(m_StatusConnected, TEXT_STYLE_BODY, IDS_MP_GLOBAL_SERVER_CONNECTED);
    LoadStyledIDs(m_StatusConnectFailed, TEXT_STYLE_DISABLED, IDS_MP_GLOBAL_SERVER_FAILED);
    LoadIDsCut(m_LegendSkullText, IDS_MP_LEGEND_PVP);
    LoadIDsCut(m_LegendLockText, IDS_MP_LEGEND_PASSWORD);
    LoadStyledIDs(m_EsrbNoticeText, 0x5724, IDS_MP_ESRB_NOTICE);
    LoadStyledIDs(m_SubTitleLan, 0xc9b7, IDS_LAN_GAMES_ONLY);
    LoadStyledIDs(m_SubTitleInternet, 0xc9b7, IDS_INTERNET_AND_LAN_GAMES);

    for (unsigned column = 0; column < 8; ++column)
    {
        LoadIDs(m_ColumnHeaders[column], g_ColumnHeaderIDs[column]);
        ToolTipHoverInfo* const tip = m_ServerTable->GetCellTip(0, column);
        if (tip != nullptr)
            tip->m_IDsAlt = g_ColumnHeaderTipIDs[column];
    }

    unsigned long const* const chromeColor =
        reinterpret_cast<unsigned long const*>(g_HUDChromeColorRGBA); // DAT_00679bb4
    m_ServerTable->SetFrameColor(chromeColor);
    m_ServerTable->SetGrabDistance(0.00400000019f);
    m_ServerTable->SetResizable(false, true);
    m_ServerTable->SetLayoutFlag(true);
    m_ServerTable->SetHeaderRows(1);
    m_ServerTable->SetBorders(false, false, false, true);
    m_ServerTable->SetRowHighlights(false);
    m_ServerTable->SetCellMargins(2, 2);

    // Range and page convert the row count as an unsigned dword.
    m_ServerScroll->SetArrowColors(chromeColor, chromeColor);
    m_ServerScroll->SetBarColors(chromeColor, chromeColor);
    m_ServerScroll->SetRange(
        0.0f, (float)(unsigned)(m_ServerTable->GetRowEdges().size() - 1));
    m_ServerScroll->SetPage(
        (float)(unsigned)(m_ServerTable->GetRowEdges().size() - 1));
    m_ServerScroll->SetStep(1.0f);
    m_ServerScroll->SetValue(0.0f);
    m_ServerScroll->HideAndDeactivate();
    m_ServerDetails->SetAutoScrollbar(true);

    // The saved edges from HKCU\...\m_ServerTable (KEY_READ).
    bool loaded = false;
    {
        RegKeyStack keys;
        if (keys.Open(g_FreelancerRegKey, 0x20019) != nullptr &&
            keys.Open(g_ServerTableKey, 0x20019) != nullptr)
        {
            if (m_Edges.LoadFromRegistry(&keys))
                loaded = true;
            keys.PopClose();
        }
        keys.PopClose();
    }
    // Nothing saved: the table's own edges with the default column edges written over the first
    // eight (no size check, as retail).
    if (!loaded)
    {
        m_ServerTable->GetEdges(&m_Edges);
        float* const cols = m_Edges.m_Cols.data();
        for (int index = 0; index < 8; ++index)
            cols[index] = g_DefaultColumnEdges[index];
    }
    m_ServerTable->SetEdges(&m_Edges);

    // With eight column edges the header row gets its captions and stops hovering.
    if (m_ServerTable->GetColEdges().size() == 8)
    {
        for (unsigned column = 0; column < 8; ++column)
            SetCell(0, column, &m_ColumnHeaders[column], false, false);
        m_ServerTable->GetRow(0)->hoverable = 0;
    }

    m_Title->ClearContent();
    {
        CJustifyNode const justify(TEXT_JUSTIFY_CENTER);
        m_Title->AppendNode(justify);
    }
    {
        CRDLRefNode const ref(m_TitleText);
        m_Title->AppendNode(ref);
    }
    m_SubTitle->ClearContent();
    {
        CJustifyNode const justify(TEXT_JUSTIFY_LEFT);
        m_SubTitle->AppendNode(justify);
    }
    {
        CRDLRefNode const ref(m_SubTitleText);
        m_SubTitle->AppendNode(ref);
    }
    {
        CParagraphNode const paragraph;
        m_SubTitle->AppendNode(paragraph);
    }
    m_SubTitle->AppendContent(g_InternetServerList != 0 ? m_SubTitleInternet : m_SubTitleLan);
    m_Refresh->SetInteractive(1);

    int const rowCount = (int)m_ServerTable->GetRowEdges().size();
    for (int row = 1; row < rowCount; ++row)
    {
        for (unsigned column = 0; column < m_ServerTable->GetColEdges().size(); ++column)
            m_ServerTable->ClearCell((unsigned)row, column);
        UIFastTableRow* const rowRecord = m_ServerTable->GetRow((unsigned)row);
        if (rowRecord != nullptr)
            rowRecord->payload.Assign(nullptr);
        m_ServerTable->GetRow((unsigned)row)->selectable = 0;
        m_ServerTable->GetRow((unsigned)row)->hoverable = 0;
    }

    RefreshDetailsText();

    m_ListServerStatus->SetAlignMode(RICH_ALIGN_MIDDLE);
    RefreshListStatus(); // inlined in retail

    m_Legend->ClearContent();
    {
        CStyleNode const style(0x76ec);
        m_Legend->AppendNode(style);
    }
    {
        CJustifyNode const justify(TEXT_JUSTIFY_CENTER);
        m_Legend->AppendNode(justify);
    }
    {
        CImageNode const image(m_BlueLock);
        m_Legend->AppendNode(image);
    }
    {
        CRDLRefNode const ref(m_LegendLockText);
        m_Legend->AppendNode(ref);
    }
    {
        CTextNode const space(L" ", -1); // .rdata 0x005e2c58
        m_Legend->AppendNode(space);
    }
    {
        CImageNode const image(m_BlueSkull);
        m_Legend->AppendNode(image);
    }
    {
        CRDLRefNode const ref(m_LegendSkullText);
        m_Legend->AppendNode(ref);
    }

    m_SlideT = -1.5;
    m_Leaving = 0;
    m_LeaveDirection = SERVER_SELECT_LEAVE_NONE;
    m_ServerTable->HideAndDeactivate();
    m_ServerScroll->HideAndDeactivate();
    m_Legend->HideAndDeactivate();
    m_ServerDetails->HideAndDeactivate();
    m_Title->HideAndDeactivate();
    m_SubTitle->HideAndDeactivate();
    m_ListServerStatus->HideAndDeactivate();
    m_Connect->SetSkipUpload(true);
    m_MainMenu->SetSkipUpload(true);
    m_SetFilter->SetSkipUpload(true);
    m_Refresh->SetSkipUpload(true);
    m_InfoBoxHome = m_ServerInfoBox->GetPosition();
    m_SelectBoxHome = m_ServerSelectBox->GetPosition();

    // Retail inlines RefreshDetailsText a second time here.
    RefreshDetailsText();
    return true;
}

void CPageServerSelect::SetCell(unsigned row, unsigned column, RenderDisplayList const* content,
                               bool versionMatch, bool selected)
{
    // FUN_0056f180.
    UIFastTableCell* cell = nullptr;
    if (!m_ServerTable->GetCell(row, column, &cell))
        return;
    RdlClear(cell->source);

    bool sortArrow = false;
    if (row == 0)
    {
        if (column == m_SortColumn)
        {
            CStyleNode const style(TEXT_STYLE_COLUMN_HEADER_SORTED);
            RdlAppendClone(cell->source, style);
            sortArrow = true;
        }
        else
        {
            CStyleNode const style(TEXT_STYLE_COLUMN_HEADER);
            RdlAppendClone(cell->source, style);
        }
        CJustifyNode const justify(TEXT_JUSTIFY_CENTER);
        RdlAppendClone(cell->source, justify);
    }
    else
    {
        unsigned short const styleID =
            !versionMatch ? TEXT_STYLE_DISABLED
                           : (selected ? TEXT_STYLE_ROW_SELECTED
                                        : TEXT_STYLE_ROW);
        {
            CStyleNode const style(styleID);
            RdlAppendClone(cell->source, style);
        }
        CJustifyNode const justify(column == 0 ? TEXT_JUSTIFY_LEFT : TEXT_JUSTIFY_CENTER);
        RdlAppendClone(cell->source, justify);
    }

    RdlAppendCopy(cell->source, *content);

    // m_DownPip while ascending, m_UpPip while descending.
    if (sortArrow)
    {
        CImageNode const arrow(m_Ascending[column] != 0 ? m_DownPip : m_UpPip);
        RdlAppendClone(cell->source, arrow);
    }
    m_ServerTable->InvalidateCell(row, column);
}

void CPageServerSelect::RefreshDetailsText()
{
    // FUN_0056f610.
    m_ServerDetails->ClearContent();
    {
        CStyleNode const style(TEXT_STYLE_LIST);
        m_ServerDetails->AppendNode(style);
    }
    {
        CRDLRefNode const ref(m_DetailsHeader);
        m_ServerDetails->AppendNode(ref);
    }
    CParagraphNode const paragraph;
    m_ServerDetails->AppendNode(paragraph);
}

void CPageServerSelect::RefreshListStatus()
{
    // FUN_0056fc90.
    m_Refresh->SetInteractive(1);
    m_ListServerStatus->ClearContent();
    {
        CJustifyNode const justify(TEXT_JUSTIFY_RIGHT);
        m_ListServerStatus->AppendNode(justify);
    }
    if (m_ListStatus == IGunConnection::STATUS_CONNECTING || m_ListStatus == IGunConnection::STATUS_FAILED)
    {
        CRDLRefNode const ref(m_StatusConnecting);
        m_ListServerStatus->AppendNode(ref);
    }
    else if (m_ListStatus == IGunConnection::STATUS_CONNECTED)
    {
        CRDLRefNode const ref(m_StatusConnected);
        m_ListServerStatus->AppendNode(ref);
        m_Refresh->SetInteractive(1); // redundant store, as retail
    }
    else
    {
        CRDLRefNode const ref(m_StatusDisconnected);
        m_ListServerStatus->AppendNode(ref);
    }
}

void CPageServerSelect::RebuildTable()
{
    // FUN_0056fdf0. The comparator for the sort column and direction (none past column 7).
    ServerCompareFn compare = nullptr;
    if (m_SortColumn < 8)
        compare = m_Ascending[m_SortColumn] != 0 ? g_AscendingCompare[m_SortColumn]
                                              : g_DescendingCompare[m_SortColumn];
    std::vector<ServerInfo*> servers;
    g_LoginMgr.GetFilteredServers(servers, compare, &m_Filter);
    m_ServerTable->ClearSelection();

    // The bar is shown (unless leaving) only when the list does not fit.
    int const serverCount = (int)servers.size();
    int const rowCount = (int)m_ServerTable->GetRowEdges().size();
    m_ServerScroll->SetRange(0.0f, (float)serverCount);
    int const visibleRows = rowCount - 1;
    m_ServerScroll->SetPage((float)visibleRows);
    m_ServerScroll->SetStep(1.0f);
    m_FirstVisible = (int)m_ServerScroll->GetValue();
    if (serverCount > visibleRows && m_Leaving == 0)
        m_ServerScroll->ShowAndActivate();
    else
        m_ServerScroll->HideAndDeactivate();

    int row = 1;
    for (int index = m_FirstVisible; index < serverCount; ++index, ++row)
    {
        if (row >= rowCount)
            return;
        FillRow((unsigned)row, servers[(size_t)index]);
        if (servers[(size_t)index]->id == m_SelectedServerID)
            m_ServerTable->SelectRow((unsigned)row);
    }

    // The rows left over are emptied (retail inlines ClearRow).
    for (; row < rowCount; ++row)
    {
        for (unsigned column = 0; column < m_ServerTable->GetColEdges().size(); ++column)
            m_ServerTable->ClearCell((unsigned)row, column);
        UIFastTableRow* const rowRecord = m_ServerTable->GetRow((unsigned)row);
        if (rowRecord != nullptr && rowRecord->payload.m_Object != nullptr)
            rowRecord->payload.Reset();
        m_ServerTable->GetRow((unsigned)row)->selectable = 0;
        m_ServerTable->GetRow((unsigned)row)->hoverable = 0;
    }
}

void CPageServerSelect::FillRow(unsigned row, ServerInfo const* server)
{
    // FUN_00570040. A server of another version is greyed and inert. Retail fills the columns
    // in the order 1, 3, 2, 0, 4, 5, 6, 7.
    bool const versionMatch =
        server->version == (unsigned)g_Client.packedVersion;
    bool const selected = server->id == m_SelectedServerID;

    {
        RenderDisplayList text;
        CTextNode const node(server->address.c_str(), -1);
        RdlAppendClone(text, node);
        SetCell(row, 1, &text, versionMatch, selected);
    }

    // The ping: "????" while pending, "-" without an answer (retail inlines SetCell for both).
    {
        int const ping = server->ping;
        if (ping == SERVER_PING_PENDING || ping == SERVER_PING_NO_ANSWER)
        {
            RenderDisplayList text;
            CRDLRefNode const ref(ping == SERVER_PING_PENDING ? m_PingUnknown : m_PingNone);
            RdlAppendClone(text, ref);
            SetCell(row, 3, &text, versionMatch, selected);
        }
        else
        {
            std::wstringstream stream;
            stream << (unsigned)ping << std::ends;
            std::wstring const pingText = stream.str();
            RenderDisplayList text;
            CTextNode const node(pingText.c_str(), -1);
            RdlAppendClone(text, node);
            SetCell(row, 3, &text, versionMatch, selected);
        }
    }

    SetCell(row, 2, g_LoginMgr.IsKnownLogin(*server) ? &m_TextYes : &m_TextNo, versionMatch,
            selected);

    {
        RenderDisplayList text;
        CTextNode const node(server->name.c_str(), -1);
        RdlAppendClone(text, node);
        SetCell(row, 0, &text, versionMatch, selected);
    }

    {
        std::wstringstream stream;
        stream << (unsigned)server->playerCount << L"/"
               << (unsigned)server->maxPlayers << std::ends;
        std::wstring const playersText = stream.str();
        RenderDisplayList text;
        CTextNode const node(playersText.c_str(), -1);
        RdlAppendClone(text, node);
        SetCell(row, 4, &text, versionMatch, selected);
    }

    // "major.minor", recoloured when it is not the client's version.
    {
        std::wstringstream stream;
        stream << (unsigned long)((server->version >> 24) & 0xff) << L"."
               << (unsigned long)((server->version >> 16) & 0xff) << std::ends;
        RenderDisplayList text;
        if (server->version != (unsigned)g_Client.packedVersion)
        {
            TextRenderAttributes const attrs = PackTextAttributes(0, 0, 0, 0, 0x1d1dbf);
            CTRANode const tra(attrs, 0xffffff00, 0);
            RdlAppendClone(text, tra);
        }
        std::wstring const versionText = stream.str();
        CTextNode const node(versionText.c_str(), -1);
        RdlAppendClone(text, node);
        SetCell(row, 5, &text, versionMatch, selected);
    }

    SetCell(row, 6, server->lan != 0 ? &m_TextYes : &m_TextNo, versionMatch, selected);

    // The lock and the skull: plain when selected, blue for this version, grey otherwise.
    {
        RenderDisplayList icons;
        if (server->password != 0)
        {
            CImageNode const image(selected ? m_Locked : (versionMatch ? m_BlueLock : m_GrayLock));
            RdlAppendClone(icons, image);
        }
        if (server->allowPvp != 0)
        {
            CImageNode const image(selected ? m_Skull : (versionMatch ? m_BlueSkull : m_GraySkull));
            RdlAppendClone(icons, image);
        }
        SetCell(row, 7, &icons, versionMatch, selected);
    }

    // Assign takes a reference; the creation reference is dropped. No null test on the row, as
    // retail.
    UIFastTableRow* const rowRecord = m_ServerTable->GetRow(row);
    rowRecord->selectable = versionMatch ? 1 : 0;
    rowRecord->hoverable = versionMatch ? 1 : 0;
    CServerRowData* const data = new CServerRowData(*server);
    rowRecord->payload.Assign(data);
    data->Release();
}

bool CPageServerSelect::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // FUN_005714d0.
    unsigned const tableID = (unsigned)reinterpret_cast<uintptr_t>(m_ServerTable);
    if (msg == WIN_MSG_COMMAND)
    {
        PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);
        if (a == SERVER_CMD_MAIN_MENU)
        {
            // "m_MainMenu".
            BeginLeave();
            m_LeaveDirection = SERVER_SELECT_LEAVE_BACK;
            return false;
        }
        if (a == SERVER_CMD_SET_FILTER)
        {
            // "m_SetFilter": a WM_QUIT inside the modal filter dialog quits the process.
            SetToolTipsEnabled(false);
            if (!ServerFilterDialogRun(this, &m_Filter))
                exit(0);
            SetToolTipsEnabled(true);
            RebuildTable();
            return false;
        }
        if (a == SERVER_CMD_REFRESH)
        {
            // "Refresh": only before the first list request (CLoginMgr +0x23c).
            if (g_LoginMgr.GetServerListPage() != 0)
                return false;
            int const rowCount = (int)m_ServerTable->GetRowEdges().size();
            for (int row = 1; row < rowCount; ++row)
            {
                ClearRow((unsigned)row);
                m_ServerTable->GetRow((unsigned)row)->selectable = 0;
                m_ServerTable->GetRow((unsigned)row)->hoverable = 0;
            }
            RefreshDetailsText();
            m_ServerDetails->SetScrollOrigin(0, 0);
            g_LoginMgr.ResetServerLists();
            g_LoginMgr.RequestServerList();
            return false;
        }
        if (a != SERVER_CMD_CONNECT)
            return false;

        // "Connect".
        ServerInfo const* const server = GetSelectedServer();
        if (server == nullptr)
            return true;
        if (!ConnectToServer(server))
            return true;
        BeginLeave();
        m_LeaveDirection = SERVER_SELECT_LEAVE_CONNECT;
        return true;
    }

    if (msg == WIN_MSG_PRESS)
    {
        // A header click: the same column flips its direction, another becomes the sort column.
        if (a != tableID || (b & 0xffff0000) != 0)
            return false;
        unsigned const column = b & 0xffff;
        if (column >= 8)
            return false;
        if (column == m_SortColumn)
            m_Ascending[m_SortColumn] = m_Ascending[m_SortColumn] == 0 ? 1 : 0;
        else
            m_SortColumn = column;
        for (unsigned index = 0; index < 8; ++index)
            SetCell(0, index, &m_ColumnHeaders[index], false, false);
        m_ServerTable->GetRow(0)->hoverable = 0;
        RebuildTable();
        return true;
    }

    if (msg == WIN_MSG_SELECTION_CHANGED)
    {
        // A row selected: its details (the vertical scroll reset for another server), the new
        // and the previous row redrawn.
        if (a != tableID)
            return false;
        RefreshDetailsText();
        unsigned const previousID = m_SelectedServerID;
        m_SelectedServerID = 0xffffffff;
        unsigned selectedRow = 0;
        if (!m_ServerTable->GetSelectedRow(&selectedRow))
            return true;
        CServerRowData* const data =
            static_cast<CServerRowData*>(m_ServerTable->GetRow(selectedRow)->payload.m_Object);
        if (data == nullptr)
            return true;
        ShowServerDetails(&data->m_Info, data->m_Info.id != previousID);
        m_SelectedServerID = data->m_Info.id;
        FillRow(selectedRow, &data->m_Info);
        for (unsigned row = 1; row < m_ServerTable->GetRowEdges().size(); ++row)
        {
            CServerRowData* const other =
                static_cast<CServerRowData*>(m_ServerTable->GetRow(row)->payload.m_Object);
            if (other != nullptr && other->m_Info.id == previousID)
            {
                FillRow(row, &other->m_Info);
                return true;
            }
        }
        return true;
    }

    if (msg == WIN_MSG_DOUBLE_CLICK)
    {
        // A double click on the table: connect and leave.
        if (a != tableID)
            return false;
        ServerInfo const* const server = GetSelectedServer();
        if (server == nullptr)
            return true;
        if (!ConnectToServer(server))
            return true;
        BeginLeave();
        m_LeaveDirection = SERVER_SELECT_LEAVE_CONNECT;
        return true;
    }

    if (msg == WIN_MSG_ESCAPE)
    {
        // Back to the main menu at once.
        m_Result = MENU_STATE_MAIN_MENU;
        MouseSetCursor("Arrow", true);
        return true;
    }

    if (msg == WIN_MSG_SCROLL)
    {
        // The scroll bar moved.
        RebuildTable();
        return true;
    }
    return false;
}

ServerInfo const* CPageServerSelect::GetSelectedServer()
{
    // Inlined twice in retail's ProcessMessage. A selected row without a payload gives nothing.
    unsigned selectedRow = 0;
    if (m_ServerTable->GetSelectedRow(&selectedRow))
    {
        CServerRowData* const data =
            static_cast<CServerRowData*>(m_ServerTable->GetRow(selectedRow)->payload.m_Object);
        if (data == nullptr)
            return nullptr;
        return &data->m_Info;
    }
    if (m_SelectedServerID == 0xffffffff)
        return nullptr;
    return g_LoginMgr.FindServer(m_SelectedServerID);
}

void CPageServerSelect::ClearRow(unsigned row)
{
    // FUN_00571b50. The column count is read again each pass.
    for (unsigned column = 0; column < m_ServerTable->GetColEdges().size(); ++column)
        m_ServerTable->ClearCell(row, column);
    UIFastTableRow* const rowRecord = m_ServerTable->GetRow(row);
    if (rowRecord != nullptr && rowRecord->payload.m_Object != nullptr)
        rowRecord->payload.Reset();
}

void CPageServerSelect::ShowServerDetails(ServerInfo const* server, bool newServer)
{
    // FUN_00571bd0.
    m_ServerDetails->ClearContent();
    if (newServer)
    {
        // Back to the top, the horizontal scroll kept.
        int scrollX = 0;
        int scrollY = 0;
        m_ServerDetails->GetScrollOrigin(&scrollX, &scrollY);
        m_ServerDetails->SetScrollOrigin(scrollX, 0);
    }

    {
        CStyleNode const style(TEXT_STYLE_LIST);
        m_ServerDetails->AppendNode(style);
    }
    {
        CRDLRefNode const ref(m_DetailsHeader);
        m_ServerDetails->AppendNode(ref);
    }
    {
        CParagraphNode const paragraph;
        m_ServerDetails->AppendNode(paragraph);
    }
    {
        CStyleNode const style(0x76ec);
        m_ServerDetails->AppendNode(style);
    }
    RenderDisplayList description;
    AppendTextAsRdl(server->description.c_str(), (unsigned)server->description.size(),
                    description, false);
    m_ServerDetails->AppendContent(description);
    {
        CParagraphNode const paragraph;
        m_ServerDetails->AppendNode(paragraph);
    }

    // The restrictions.
    if (server->allowNewPlayers != 0 && server->password == 0)
        return;
    {
        CStyleNode const style(TEXT_STYLE_LIST);
        m_ServerDetails->AppendNode(style);
    }
    {
        CRDLRefNode const ref(m_DetailsRestricted);
        m_ServerDetails->AppendNode(ref);
    }
    {
        CParagraphNode const paragraph;
        m_ServerDetails->AppendNode(paragraph);
    }
    {
        CStyleNode const style(0x76ec);
        m_ServerDetails->AppendNode(style);
    }
    if (server->allowNewPlayers == 0)
    {
        {
            CRDLRefNode const ref(m_DetailsNoNewPlayers);
            m_ServerDetails->AppendNode(ref);
        }
        CParagraphNode const paragraph;
        m_ServerDetails->AppendNode(paragraph);
    }
    if (server->password == 0)
        return;

    {
        CRDLRefNode const ref(m_DetailsPassword);
        m_ServerDetails->AppendNode(ref);
    }
    CParagraphNode const paragraph;
    m_ServerDetails->AppendNode(paragraph);
}

void CPageServerSelect::SetToolTipsEnabled(bool enabled)
{
    // FUN_00571f50: the Legend's tip is always switched off.
    m_ServerTable->SetToolTipEnabled(enabled);
    m_Connect->SetToolTipEnabled(enabled);
    m_MainMenu->SetToolTipEnabled(enabled);
    m_SetFilter->SetToolTipEnabled(enabled);
    m_ServerDetails->SetToolTipEnabled(enabled);
    m_Legend->SetToolTipEnabled(false);
    m_Refresh->SetToolTipEnabled(enabled);
    m_ListServerStatus->SetToolTipEnabled(enabled);
}

void CPageServerSelect::BeginLeave()
{
    // FUN_00571fc0.
    m_Leaving = 1;
    m_SlideT = 0.0;
    m_ServerTable->HideAndDeactivate();
    m_ServerScroll->HideAndDeactivate();
    m_Legend->HideAndDeactivate();
    m_ServerDetails->HideAndDeactivate();
    m_Title->HideAndDeactivate();
    m_SubTitle->HideAndDeactivate();
    m_ListServerStatus->HideAndDeactivate();
    m_Version->HideAndDeactivate();
    m_Connect->SetInteractive(0);
    m_MainMenu->SetInteractive(0);
    m_SetFilter->SetInteractive(0);
    m_Refresh->SetInteractive(0);
    m_Connect->SetSkipUpload(true);
    m_MainMenu->SetSkipUpload(true);
    m_SetFilter->SetSkipUpload(true);
    m_Refresh->SetSkipUpload(true);
    PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
    SetToolTipsEnabled(false); // inlined in retail
}

bool CPageServerSelect::ConnectToServer(ServerInfo const* server)
{
    // FUN_00572100.
    if (!g_LoginMgr.SetCurrentServer(*server))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_IntroCpp, 0x14cb,
              "Internal error: invalid server data.\n");
        return false;
    }

    // A locked server asks for a password (OK tool tip 0xd48); cancelling ends the connect.
    std::wstring password(L"");
    if (server->password != 0 && !NNPromptRunTextEntry(IDS_MP_PASSWORD_PROMPT, &password, false, IDS_TIP_ACCEPT_PASSWORD))
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_IntroCpp, 0x14b4,
              "Password cancelled.\n");
        return false;
    }

    // A failed connect recreates the Gun.
    g_LoginMgr.SetServerPassword(password);
    if (::ConnectToServer(g_Display.m_INIPath.CStr()))
        return true;
    g_LoginMgr.CreateGun();
    g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_IntroCpp, 0x14c5,
          "Failed to connect to the server.\n");
    return false;
}

void CPageServerSelect::Update()
{
    // FUN_0056f6e0. The list is asked for until CLoginMgr takes the request.
    if (m_ListRequested == 0)
        m_ListRequested = g_LoginMgr.RequestServerList() ? 1 : 0;

    // Once in (past 1.0 or unordered) or leaving, and not while a leave with a direction runs:
    // the list pumped, the status line kept current, Connect live only with a server.
    if ((!(m_SlideT <= 1.0) || m_Leaving != 0) && (m_Leaving == 0 || m_LeaveDirection == SERVER_SELECT_LEAVE_NONE))
    {
        if (g_LoginMgr.PumpServerList())
            RebuildTable();
        IGunConnection::ConnectStatus const status = g_LoginMgr.GetGunStatus();
        if (status != m_ListStatus)
        {
            m_ListStatus = status;
            RefreshListStatus();
        }
        unsigned selectedRow = 0;
        if (!m_ServerTable->GetSelectedRow(&selectedRow) && m_SelectedServerID == 0xffffffff)
        {
            m_Connect->ClearFlags(WIN3D_ACTIVE);
            m_Connect->SetInteractive(0);
        }
        else
        {
            m_Connect->SetFlags(WIN3D_ACTIVE);
            m_Connect->SetInteractive(1);
        }
    }

    // The slide in, unless past 1.0 (or unordered) or leaving.
    if (m_SlideT <= 1.0 && m_Leaving == 0)
    {
        // Frame time capped at 0.5, 1.5 per second.
        double dt = GetClientFrameTimeCapped();
        if (dt > 0.5)
            dt = 0.5;
        m_SlideT = dt * 1.5 + m_SlideT;

        // In place once past 0; an unordered m_SlideT also arrives.
        if (m_SlideT <= 0.0)
        {
            Vector right = {(float)m_SlideT, 0.0f, 0.0f};
            Vector left = {(float)(-m_SlideT), 0.0f, 0.0f};
            m_MainMenu->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&right), 0);
            m_SetFilter->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&right), 0);
            m_Connect->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&left), 0);
            m_Refresh->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&left), 0);
            Vector boxPosition;
            Win3DVec3Add(&boxPosition, &m_InfoBoxHome, &left);
            m_ServerInfoBox->SetPosition(&boxPosition);
            Win3DVec3Add(&boxPosition, &m_SelectBoxHome, &right);
            m_ServerSelectBox->SetPosition(&boxPosition);
        }
        else
        {
            // Everything in place, shown and live; m_SlideT parked at 2.0.
            Vector zeroOffset = {0.0f, 0.0f, 0.0f};
            m_MainMenu->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
            m_SetFilter->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
            m_Connect->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
            m_Refresh->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
            m_ServerInfoBox->SetPosition(&m_InfoBoxHome);
            m_ServerSelectBox->SetPosition(&m_SelectBoxHome);
            m_ServerTable->ShowAndActivate();
            m_Legend->ShowAndActivate();
            m_ServerDetails->ShowAndActivate();
            m_Title->ShowAndActivate();
            m_SubTitle->ShowAndActivate();
            m_ListServerStatus->ShowAndActivate();
            m_Version->ShowAndActivate();
            m_Connect->SetSkipUpload(false);
            m_MainMenu->SetSkipUpload(false);
            m_SetFilter->SetSkipUpload(false);
            m_Refresh->SetSkipUpload(false);
            m_ServerTable->SetToolTipEnabled(true);
            m_Connect->SetToolTipEnabled(true);
            m_MainMenu->SetToolTipEnabled(true);
            m_SetFilter->SetToolTipEnabled(true);
            m_ServerDetails->SetToolTipEnabled(true);
            m_Legend->SetToolTipEnabled(false);
            m_Refresh->SetToolTipEnabled(true);
            m_ListServerStatus->SetToolTipEnabled(true);
            m_SlideT = 2.0;
        }

        if (m_SlideT > -0.8 && m_SlideT < -0.1)
            PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
    }

    // Leaving with a direction: 1.5 per second, no frame-time cap.
    if (m_Leaving != 0 && m_LeaveDirection != SERVER_SELECT_LEAVE_NONE)
    {
        m_SlideT = m_SlideT - GetClientFrameTimeCapped() * 1.5;
        Vector right = {(float)m_SlideT, 0.0f, 0.0f};
        Vector left = {(float)(-m_SlideT), 0.0f, 0.0f};
        m_MainMenu->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&right), 0);
        m_SetFilter->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&right), 0);
        m_Connect->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&left), 0);
        m_Refresh->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&left), 0);
        Vector boxPosition;
        Win3DVec3Add(&boxPosition, &m_InfoBoxHome, &left);
        m_ServerInfoBox->SetPosition(&boxPosition);
        Win3DVec3Add(&boxPosition, &m_SelectBoxHome, &right);
        m_ServerSelectBox->SetPosition(&boxPosition);

        // -1.5 is DAT_005e2bb0.
        if (m_SlideT <= -1.5)
        {
            m_MainMenu->HideAndDeactivate();
            m_SetFilter->HideAndDeactivate();
            m_Connect->HideAndDeactivate();
            m_Refresh->HideAndDeactivate();
            m_ServerInfoBox->HideAndDeactivate();
            m_ServerSelectBox->HideAndDeactivate();
            m_Version->HideAndDeactivate();
            if (m_LeaveDirection == SERVER_SELECT_LEAVE_CONNECT)
            {
                m_Result = MENU_STATE_LOGIN;
                LoadingScreenStart();
            }
            else if (m_LeaveDirection == SERVER_SELECT_LEAVE_BACK)
            {
                m_Result = MENU_STATE_MAIN_MENU;
            }
            m_Leaving = 0;
        }
    }

    CWin3D::Update();
}

bool CPageServerSelect::OnEvent(unsigned msgID)
{
    // LAB_00572330 (this = the +0x80 face): event 0xf goes back to the main menu unless a leave
    // runs.
    if (msgID != USER_CANCEL)
        return UIPage::CMasterWin::OnEvent(msgID);
    if (m_Leaving == 0)
    {
        m_Result = MENU_STATE_MAIN_MENU;
        MouseSetCursor("Arrow", true);
    }
    return true;
}

CPageServerSelect& GetPageServerSelect()
{
    return g_PageServerSelect;
}
