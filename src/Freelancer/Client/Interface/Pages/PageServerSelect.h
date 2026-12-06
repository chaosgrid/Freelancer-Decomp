// PageServerSelect: the multiplayer server browser (PAGE_ServerSelect.page).
// RTTI .?AVPageServerSelect@@ : UIPage::MasterWin. One static instance.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageServerSelect.

#pragma once

// One static instance, DAT_0067ab20 (static init LAB_0056d4f0 -> ctor FUN_0056d510, atexit
// LAB_00572690 -> dtor FUN_005723b0). vftables: main 0x005e2bdc, IUIPage face (+0x7c)
// 0x00575d00, Event::Handler face (+0x80) 0x00572330.
//
// IntroFocus EnterState case 5 resets the server lists, creates the Gun, loads the page
// descriptor (+0x8c), calls Create(0, 0) and makes this the active page (+0x228).
// IntroFocus::Update moves to the state in +0xb4 (DAT_0067abd4) and clears it; IntroFocus Exit
// calls Destroy.
//
// The rows are CLoginMgr's servers (FUN_005aca40) filtered by +0x2a4 and sorted by one of the
// sixteen column comparators (.data:00614aa0 ascending / 00614ac0 descending); each row keeps a
// ServerRowData copy of its server as the UIFastTable payload.
//
// Member offsets are retail's (MasterWin is +0x00..+0x8b). The port's MasterWin has no retail
// byte layout (see PageOptions.h), so the members keep only the order.

#include "Network/LoginMgr.h"     // ServerInfo
#include "Interface/ServerFilter.h"
#include "Interface/UIPage/UIFastTable.h" // CUIFastTableRefCounter, UIFastTableEdges
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

class CUIFastTable;
class CUIRichTextWin;
class CUIScroll;
class CUITextMsgButton;

// The button commands PageServerSelect::ProcessMessage receives with WIN_MSG_COMMAND.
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

class CPageServerSelect : public UIPage::CMasterWin  // retail: PageServerSelect
{
public:
    // RTTI .?AVServerRowData@PageServerSelect@@ : UIFastTable::RefCounter, vftable 0x005e2e64
    // (slot 0 the scalar deleting destructor FUN_00572370). 0xa4 bytes. FillRow makes one per
    // row; ProcessMessage reads the copy back through the row payload.
    class CServerRowData : public CUIFastTableRefCounter  // retail: ServerRowData
    {
    public:
        // FUN_00571280 (RET 4).
        explicit CServerRowData(ServerInfo const& source);
        // FUN_005725e0.
        ~CServerRowData() override;

        ServerInfo m_Info; // +0x08
    };

    // FUN_0056d510.
    CPageServerSelect();
    // FUN_005723b0.
    ~CPageServerSelect() override;

    // slot 9 FUN_0056dbf0 (RET 8).
    bool Create(CWin3D* newParent, void* payload) override;
    // slot 10 FUN_0056d8f0.
    void Destroy() override;
    // slot 11 FUN_0056f6e0 -- the list pump, the slide in / out, then Win3D's child walk.
    void Update() override;
    // slot 23 FUN_005714d0 (RET 0xc).
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // Event::Handler face (+0x80) slot 0 LAB_00572330 (RET 4).
    bool OnEvent(unsigned msgID) override;

    UIPageDesc const& GetDesc() const { return m_Desc; }
    UIPageDesc& GetDesc() { return m_Desc; }
    int GetResult() const { return m_Result; }
    void SetResult(int value) { m_Result = value; }

private:
    UIPageDesc m_Desc;                       // +0x8c -- EnterState case 5 loads it (DAT_0067abac)
    int m_Result;                              // +0xb4 -- DAT_0067abd4: the next IntroFocus state
    CUITextMsgButton* m_Connect;                // +0xb8 -- "Connect"
    CUITextMsgButton* m_MainMenu;               // +0xbc -- "m_MainMenu"
    CUITextMsgButton* m_SetFilter;              // +0xc0 -- "m_SetFilter"
    CUIFastTable* m_ServerTable;                // +0xc4 -- "m_ServerTable"
    CUIScroll* m_ServerScroll;                  // +0xc8 -- "m_ServerScroll"
    CUIRichTextWin* m_ListServerStatus;         // +0xcc -- "m_ListServerStatus"
    CUIRichTextWin* m_ServerDetails;            // +0xd0 -- "m_ServerDetails"
    CUITextMsgButton* m_Refresh;                // +0xd4 -- "Refresh"
    CUIRichTextWin* m_Title;                    // +0xd8 -- "Title"
    CUIRichTextWin* m_SubTitle;                 // +0xdc -- "m_SubTitle"
    CWin3D* m_ServerInfoBox;                    // +0xe0 -- "m_ServerInfoBox"
    CWin3D* m_ServerSelectBox;                  // +0xe4 -- "m_ServerSelectBox"
    CUIRichTextWin* m_Legend;                   // +0xe8 -- "Legend"
    CWin3D* m_Version;                          // +0xec -- a TextControl this page creates
    Vector m_InfoBoxHome;                    // +0xf0 -- m_ServerInfoBox's position after Create
    Vector m_SelectBoxHome;                  // +0xfc -- m_ServerSelectBox's position after Create
    double m_SlideT;                           // +0x108 -- Create -1.5; 0..2 in, 0..-1.5 leaving
    unsigned char m_Leaving;                  // +0x110
    ServerSelectLeave m_LeaveDirection;        // +0x114
    int m_FirstVisible;                        // +0x118 -- ftol(scroll value) at the last rebuild
    RenderDisplayList m_ColumnHeaders[8];      // +0x11c -- IDS table 0x005e2604 (0x747..0x74c)
    RenderDisplayList m_ServerNameText;        // +0x17c -- IDS 0x729 "SERVER NAME"; no reader
    RenderDisplayList m_DetailsHeader;         // +0x188 -- IDS 0x744
    RenderDisplayList m_DetailsRestricted;     // +0x194 -- IDS 0x6007c, trailing paragraph cut
    RenderDisplayList m_PingUnknown;           // +0x1a0 -- TextNode u"????" (ping -2)
    RenderDisplayList m_PingNone;              // +0x1ac -- TextNode u"-" (ping -1)
    RenderDisplayList m_TextYes;               // +0x1b8 -- IDS 0x727
    RenderDisplayList m_TextNo;                // +0x1c4 -- IDS 0x728
    RenderDisplayList m_DetailsPassword;       // +0x1d0 -- IDS 0x750 (server +0x94 set)
    RenderDisplayList m_DetailsNoNewPlayers;   // +0x1dc -- IDS 0x74f (server +0x95 clear)
    RenderDisplayList m_TitleText;             // +0x1e8 -- style 0x1df5 + IDS 0x60072
    RenderDisplayList m_SubTitleText;          // +0x1f4 -- style 0x43e0 + IDS 0x6007d
    RenderDisplayList m_LegendSkullText;       // +0x200 -- IDS 0x6007b
    RenderDisplayList m_LegendLockText;        // +0x20c -- IDS 0x6007a
    RenderDisplayList m_StatusDisconnected;    // +0x218 -- style 0xbb80 + IDS 0x60058 (other)
    RenderDisplayList m_StatusConnecting;      // +0x224 -- style 0xbb80 + IDS 0x60057 (1 / 4)
    RenderDisplayList m_StatusConnected;       // +0x230 -- style 0x9ca4 + IDS 0x60055 (2)
    RenderDisplayList m_StatusConnectFailed;   // +0x23c -- style 0xbb80 + IDS 0x60056. TODO: reader
    RenderDisplayList m_EsrbNoticeText;        // +0x248 -- style 0x5724 + IDS 0x601eb. TODO: reader
    RenderDisplayList m_SubTitleLan;           // +0x254 -- style 0xc9b7 + IDS 0x601ef
    RenderDisplayList m_SubTitleInternet;      // +0x260 -- style 0xc9b7 + IDS 0x601ee
    CTextRenderContext::CTextImage* m_UpPip;         // +0x26c -- interface\intro\images\uppip.bmp
    CTextRenderContext::CTextImage* m_DownPip;       // +0x270 -- m_DownPip.bmp
    CTextRenderContext::CTextImage* m_Locked;        // +0x274 -- Locked.bmp
    CTextRenderContext::CTextImage* m_Skull;         // +0x278 -- Skull.bmp
    CTextRenderContext::CTextImage* m_GrayLock;      // +0x27c -- GrayLocked.bmp
    CTextRenderContext::CTextImage* m_GraySkull;     // +0x280 -- m_GraySkull.bmp
    CTextRenderContext::CTextImage* m_BlueLock;      // +0x284 -- BlueLocked.bmp
    CTextRenderContext::CTextImage* m_BlueSkull;     // +0x288 -- m_BlueSkull.bmp
    // Created and destroyed on Refresh's TRC; nothing in the exe draws them.
    CTextRenderContext::CTextImage* m_ServerConnectImage;   // +0x28c -- MULTI_ServerConnect.bmp
    CTextRenderContext::CTextImage* m_ServerNoConnectImage; // +0x290 -- MULTI_ServerNoConnect.bmp
    unsigned char m_ListRequested;            // +0x294 -- CLoginMgr::RequestServerList answered
    unsigned m_SortColumn;                     // +0x298 -- 2
    unsigned char m_Ascending[8];             // +0x29c -- all 1
    CServerFilter m_Filter;                     // +0x2a4
    unsigned m_SelectedServerID;               // +0x2c8 -- -1: none
    IGunConnection::ConnectStatus m_ListStatus; // +0x2cc -- CLoginMgr::GetGunStatus, disconnected at Create
    UIFastTableEdges m_Edges;                 // +0x2d0 -- HKCU\...\m_ServerTable "Columns" / "Rows"

private:
    // FUN_0056daa0 -- the table's edges into HKCU\Software\Microsoft\Microsoft Games\
    // Freelancer\1.0\m_ServerTable (FUN_0058c370); true when saved.
    bool SaveEdges();
    // FUN_0056f180 (RET 0x14) -- Content into the cell (Row, Column) behind a style (the header
    // row: the sort column's, with its sort arrow after the content) and a justification.
    void SetCell(unsigned row, unsigned column, RenderDisplayList const* content,
                 bool versionMatch, bool selected);
    // FUN_0056f610 -- m_ServerDetails shows only the details caption.
    void RefreshDetailsText();
    // FUN_0056fc90 -- m_ListServerStatus shows the text for m_ListStatus.
    void RefreshListStatus();
    // FUN_0056fdf0 -- the filtered, sorted list into the visible rows, the rest emptied.
    void RebuildTable();
    // FUN_00570040 (RET 8) -- one server into the eight cells of Row and the row payload.
    void FillRow(unsigned row, ServerInfo const* server);
    // FUN_00571b50 (RET 4) -- every cell of Row emptied, its payload released.
    void ClearRow(unsigned row);
    // FUN_00571bd0 (RET 8) -- m_ServerDetails shows Server's description and restrictions;
    // bNewServer resets the vertical scroll.
    void ShowServerDetails(ServerInfo const* server, bool newServer);
    // FUN_00571f50 (RET 4) -- the tool tips on or off (Legend's always off).
    void SetToolTipsEnabled(bool enabled);
    // FUN_00571fc0 -- the leave sequence (no direction); retail also inlines it twice in
    // ProcessMessage.
    void BeginLeave();
    // FUN_00572100 (RET 4) -- the connect: current server, the password prompt, then the global
    // ConnectToServer on the ini path. False when any step fails.
    bool ConnectToServer(ServerInfo const* server);
    // The server ProcessMessage's 0x3003 and 0xf002 act on: the selected row's payload, else the
    // remembered id through CLoginMgr::FindServer; null when there is neither.
    ServerInfo const* GetSelectedServer();

    CPageServerSelect(CPageServerSelect const&) = delete;
    CPageServerSelect& operator=(CPageServerSelect const&) = delete;
};

// DAT_0067ab20.
CPageServerSelect& GetPageServerSelect();
