// CPageServerSelect: the multiplayer server browser (PAGE_ServerSelect.page), a
// UIPage::CMasterWin. One static instance.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageServerSelect.

#pragma once

// MenuNavState::EnterState (MENU_STATE_SERVER_SELECT) resets the server lists, creates the Gun,
// loads the page descriptor, calls Create(0, 0) and makes this the active page.
// MenuNavState::Update moves to the state in Result and clears it; CIntroFocus::Destroy calls
// Destroy.
//
// The rows are CLoginMgr's servers filtered by m_Filter and sorted by one of the sixteen column
// comparators (eight ascending, eight descending); each row keeps a CServerRowData copy of its
// server as the UIFastTable payload.

#include "Network/LoginMgr.h"
#include "Interface/ServerFilter.h"
#include "Interface/UIPage/UIFastTable.h"
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

class CUIFastTable;
class CUIRichTextWin;
class CUIScroll;
class CUITextMsgButton;

// The button commands CPageServerSelect::ProcessMessage receives with WIN_MSG_COMMAND.
enum ServerSelectCommand
{
    SERVER_CMD_MAIN_MENU = 0x3e9,
    SERVER_CMD_SET_FILTER = 0x3ea,
    SERVER_CMD_REFRESH = 0x3eb,
    SERVER_CMD_CONNECT = 0x3003
};

// CPageServerSelect::m_LeaveDirection: where the page goes once its leave slide has run.
enum ServerSelectLeave : int
{
    SERVER_SELECT_LEAVE_BACK = -1,     // the main menu
    SERVER_SELECT_LEAVE_NONE = 0,
    SERVER_SELECT_LEAVE_CONNECT = 1,   // the login
};

// The multiplayer server browser: a filtered, sortable server table, the selected server's
// details and the list server's status.
class CPageServerSelect : public UIPage::CMasterWin  // retail: PageServerSelect
{
public:
    // A table row's payload: a copy of the row's server. FillRow makes one per row;
    // ProcessMessage reads the copy back through the row payload.
    class CServerRowData : public CUIFastTableRefCounter  // retail: ServerRowData
    {
    public:
        explicit CServerRowData(ServerInfo const& source);
        ~CServerRowData() override;

        ServerInfo Info;
    };

    CPageServerSelect();
    ~CPageServerSelect() override;

    bool Create(CWin3D* newParent, void* payload) override;
    void Destroy() override;
    // The list pump, the slide in / out, then Win3D's child walk.
    void Update() override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // USER_CANCEL goes back to the main menu unless a leave runs.
    bool OnEvent(unsigned msgID) override;

    UIPageDesc const& GetDesc() const { return m_Desc; }
    UIPageDesc& GetDesc() { return m_Desc; }

private:
    UIPageDesc m_Desc;                       // MENU_STATE_SERVER_SELECT loads it
public:
    int Result;                              // the next CIntroFocus state
private:
    CUITextMsgButton* m_Connect;                // "Connect"
    CUITextMsgButton* m_MainMenu;               // "MainMenu"
    CUITextMsgButton* m_SetFilter;              // "SetFilter"
    CUIFastTable* m_ServerTable;                // "ServerTable"
    CUIScroll* m_ServerScroll;                  // "ServerScroll"
    CUIRichTextWin* m_ListServerStatus;         // "ListServerStatus"
    CUIRichTextWin* m_ServerDetails;            // "ServerDetails"
    CUITextMsgButton* m_Refresh;                // "Refresh"
    CUIRichTextWin* m_Title;                    // "Title"
    CUIRichTextWin* m_SubTitle;                 // "SubTitle"
    CWin3D* m_ServerInfoBox;                    // "ServerInfoBox"
    CWin3D* m_ServerSelectBox;                  // "ServerSelectBox"
    CUIRichTextWin* m_Legend;                   // "Legend"
    CWin3D* m_Version;                          // a TextControl this page creates
    Vector m_InfoBoxHome;                    // m_ServerInfoBox's position after Create
    Vector m_SelectBoxHome;                  // m_ServerSelectBox's position after Create
    double m_SlideT;                           // Create -1.5; 0..2 in, 0..-1.5 leaving
    unsigned char m_Leaving;
    ServerSelectLeave m_LeaveDirection;
    int m_FirstVisible;                        // the scroll value at the last rebuild
    RenderDisplayList m_ColumnHeaders[8];      // g_ColumnHeaderIDs
    RenderDisplayList m_ServerNameText;        // IDS_SERVER_NAME "SERVER NAME"; no reader
    RenderDisplayList m_DetailsHeader;         // IDS_SERVER_DESCRIPTION
    RenderDisplayList m_DetailsRestricted;     // IDS_OTHER_INFORMATION, trailing paragraph cut
    RenderDisplayList m_PingUnknown;           // "????" (SERVER_PING_PENDING)
    RenderDisplayList m_PingNone;              // "-" (SERVER_PING_NO_ANSWER)
    RenderDisplayList m_TextYes;               // IDS_SERVER_SELECT_YES
    RenderDisplayList m_TextNo;                // IDS_SERVER_SELECT_NO
    // IDS_SERVER_REQUIRES_PASSWORD_CONNECT (the server's Password set)
    RenderDisplayList m_DetailsPassword;
    // IDS_ACCOUNT_CREATION_DISABLED_SERVER (the server's AllowNewPlayers clear)
    RenderDisplayList m_DetailsNoNewPlayers;
    RenderDisplayList m_TitleText;             // TEXT_STYLE_SCREEN_TITLE + IDS_FREELANCER_SERVERS
    RenderDisplayList m_SubTitleText;          // TEXT_STYLE_SCREEN_SUBTITLE + IDS_SELECT_A_SERVER
    RenderDisplayList m_LegendSkullText;       // IDS_MP_LEGEND_PVP
    RenderDisplayList m_LegendLockText;        // IDS_MP_LEGEND_PASSWORD
    // TEXT_STYLE_DISABLED + IDS_MP_GLOBAL_SERVER_DISCONNECTED (any other status)
    RenderDisplayList m_StatusDisconnected;
    // TEXT_STYLE_DISABLED + IDS_MP_GLOBAL_SERVER_CONNECTING (STATUS_CONNECTING / STATUS_FAILED)
    RenderDisplayList m_StatusConnecting;
    // TEXT_STYLE_BODY + IDS_MP_GLOBAL_SERVER_CONNECTED (STATUS_CONNECTED)
    RenderDisplayList m_StatusConnected;
    // TEXT_STYLE_DISABLED + IDS_MP_GLOBAL_SERVER_FAILED. Loaded by Create and never shown:
    // RefreshListStatus shows m_StatusConnecting for STATUS_FAILED.
    RenderDisplayList m_StatusConnectFailed;
    // TEXT_STYLE_PAGE_LABEL + IDS_MP_ESRB_NOTICE. Loaded by Create and never shown; the notice
    // the player sees is the type select's prompt.
    RenderDisplayList m_EsrbNoticeText;
    RenderDisplayList m_SubTitleLan;           // TEXT_STYLE_PAGE_PROMPT + IDS_LAN_GAMES_ONLY
    RenderDisplayList m_SubTitleInternet;      // TEXT_STYLE_PAGE_PROMPT + IDS_INTERNET_AND_LAN_GAMES
    CTextRenderContext::CTextImage* m_UpPip;         // interface\intro\images\uppip.bmp
    CTextRenderContext::CTextImage* m_DownPip;       // DownPip.bmp
    CTextRenderContext::CTextImage* m_Locked;        // Locked.bmp
    CTextRenderContext::CTextImage* m_Skull;         // Skull.bmp
    CTextRenderContext::CTextImage* m_GrayLock;      // GrayLocked.bmp
    CTextRenderContext::CTextImage* m_GraySkull;     // GraySkull.bmp
    CTextRenderContext::CTextImage* m_BlueLock;      // BlueLocked.bmp
    CTextRenderContext::CTextImage* m_BlueSkull;     // BlueSkull.bmp
    // Created and destroyed on m_Refresh's TRC; nothing draws them.
    CTextRenderContext::CTextImage* m_ServerConnectImage;   // MULTI_ServerConnect.bmp
    CTextRenderContext::CTextImage* m_ServerNoConnectImage; // MULTI_ServerNoConnect.bmp
    unsigned char m_ListRequested;            // CLoginMgr::RequestServerList answered
    unsigned m_SortColumn;
    unsigned char m_Ascending[8];             // all 1
    CServerFilter m_Filter;
    unsigned m_SelectedServerID;               // -1: none
    // CLoginMgr::GetGunStatus, disconnected at Create
    IGunConnection::ConnectStatus m_ListStatus;
    UIFastTableEdges m_Edges;                 // HKCU\...\ServerTable "Columns" / "Rows"

    // The table's edges into the registry key
    // HKCU\Software\Microsoft\Microsoft Games\Freelancer\1.0\ServerTable; true when saved.
    bool SaveEdges();
    // Content into the cell (row, column) behind a style (the header
    // row: the sort column's, with its sort arrow after the content) and a justification.
    void SetCell(unsigned row, unsigned column, RenderDisplayList const* content,
                 bool versionMatch, bool selected);
    // m_ServerDetails shows only the details caption.
    void RefreshDetailsText();
    // m_ListServerStatus shows the text for m_ListStatus.
    void RefreshListStatus();
    // The filtered, sorted list into the visible rows, the rest emptied.
    void RebuildTable();
    // One server into the eight cells of row and the row payload.
    void FillRow(unsigned row, ServerInfo const* server);
    // Every cell of row emptied, its payload released.
    void ClearRow(unsigned row);
    // m_ServerDetails shows the server's description and restrictions;
    // newServer resets the vertical scroll.
    void ShowServerDetails(ServerInfo const* server, bool newServer);
    // The tool tips on or off (m_Legend's always off).
    void SetToolTipsEnabled(bool enabled);
    // The leave sequence; the caller sets the direction.
    void BeginLeave();
    // The connect: current server, the password prompt, then the global
    // ConnectToServer on the ini path. False when any step fails.
    bool ConnectToServer(ServerInfo const* server);
    // The server the Connect command and a double click act on: the selected row's payload,
    // else the remembered id through CLoginMgr::FindServer; null when there is neither.
    ServerInfo const* GetSelectedServer();

    CPageServerSelect(CPageServerSelect const&) = delete;
    CPageServerSelect& operator=(CPageServerSelect const&) = delete;
};

CPageServerSelect& GetPageServerSelect();
