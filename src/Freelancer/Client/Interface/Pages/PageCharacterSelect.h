// CPageCharacterSelect: the multiplayer character list (PAGE_CharacterSelect.page), a
// UIPage::CMasterWin. One static instance.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageCharacterSelect.

#pragma once

// MenuNavState::EnterState (MENU_STATE_CHARACTER_SELECT) loads the descriptor, calls
// Create(0, 0) and makes this the active page. MenuNavState::Update watches m_LoadRequested and
// m_IntroBaseLeft and moves to the state in m_Result with m_SelectedCharacter.
// MENU_STATE_MAIN_MENU and MENU_STATE_SERVER_SELECT reset m_CurrentCharacter to g_NoCharacterID.
//
// The rows are CLoginMgr's character roster, sorted with qsort by one of ten column comparators
// (five ascending, five descending); each row keeps a CCharacterRowData (the character's
// CharacterID) as the UIFastTable payload.

#include "Server/CharacterSet.h"
#include "Interface/UIPage/UIFastTable.h"
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

class CUIFastTable;
class CUIRichTextWin;
class CUIScroll;
class CUITextMsgButton;

// A static CharacterID only its static initializer writes (first byte 0): the "no character"
// value the page compares and resets against.
extern CharacterID g_NoCharacterID;

// The new character's pick: the CreateCharacterInfo IServer's CreateNewCharacter takes, then
// the index of the faction record it came from. Written by CPageCharacterSelect's leave toward
// character creation; CPageCharacterCreate gets its address at static init, shows it and
// writes the typed name into Info.Name.
struct CharacterCreateSelection
{
    CreateCharacterInfo Info;
    int FactionIndex;
};
extern CharacterCreateSelection g_CharacterCreateSelection;

// CPageCharacterSelect::m_LeaveDirection: where the page goes once its leave slide has run.
enum CharacterSelectLeave
{
    CHAR_SELECT_LEAVE_BACK = -2,       // shut the server connection, main menu state
    CHAR_SELECT_LEAVE_MAIN_MENU = -1,
    CHAR_SELECT_LEAVE_NONE = 0,
    CHAR_SELECT_LEAVE_LOAD = 1,        // m_LoadRequested
    CHAR_SELECT_LEAVE_NEW = 2          // the character create page
};

// The button commands CPageCharacterSelect::ProcessMessage receives with WIN_MSG_COMMAND; the
// leave direction each starts is in the comment.
enum CharacterSelectCommand
{
    CHAR_SELECT_CMD_MAIN_MENU = 0x3e9,   // CHAR_SELECT_LEAVE_MAIN_MENU
    CHAR_SELECT_CMD_BACK = 0x3ea,       // CHAR_SELECT_LEAVE_BACK
    CHAR_SELECT_CMD_NEW = 0x3001,       // CHAR_SELECT_LEAVE_NEW
    CHAR_SELECT_CMD_DELETE = 0x3002,    // opens the confirm box
    CHAR_SELECT_CMD_LOAD = 0x3003,      // CHAR_SELECT_LEAVE_LOAD
    CHAR_SELECT_CMD_CONFIRM_NO = 0xf003 // sent to itself when the delete confirm says no
};

// The multiplayer character list: a sortable table of the roster, the server's details and its
// message of the day.
class CPageCharacterSelect : public UIPage::CMasterWin  // retail: PageCharacterSelect
{
public:
    // A table row's payload: the character's id. Built by FillRow.
    class CCharacterRowData : public CUIFastTableRefCounter
    {
    public:
        explicit CCharacterRowData(CharacterID const& source);
        ~CCharacterRowData() override;

        CharacterID ID;
    };

    CPageCharacterSelect();
    ~CPageCharacterSelect() override;

    bool Create(CWin3D* newParent, void* payload) override;
    void Destroy() override;
    void Update() override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // USER_CANCEL reconnects to the server unless a leave runs.
    bool OnEvent(unsigned msgID) override;

    UIPageDesc const& GetDesc() const { return m_Desc; }
    UIPageDesc& GetDesc() { return m_Desc; }
    int GetResult() const { return m_Result; }
    void SetCurrentCharacter(CharacterID const& value) { m_CurrentCharacter = value; }
    CharacterID const& GetSelectedCharacter() const { return m_SelectedCharacter; }
    unsigned char GetLoadRequested() const { return m_LoadRequested; }
    void SetIntroBaseLeft(unsigned char value) { m_IntroBaseLeft = value; }

private:
    CharacterID m_CurrentCharacter;
    UIPageDesc m_Desc;                        // MENU_STATE_CHARACTER_SELECT loads it
    int m_Result;                              // the next CIntroFocus state
    CUIFastTable* m_CharacterTable;             // "CharacterTable"
    CUIScroll* m_CharacterScroll;               // "CharacterScroll"
    CUITextMsgButton* m_LoadCharacter;          // "LoadCharacter"
    CUITextMsgButton* m_NewCharacter;           // "NewCharacter"
    CUITextMsgButton* m_DeleteCharacter;        // "DeleteCharacter"
    CUITextMsgButton* m_Back;                   // "Back"
    CUITextMsgButton* m_MainMenu;               // "MainMenu"
    CWin3D* m_CharacterBox;                     // "CharacterBox"
    CWin3D* m_MotdBox;                          // "MOTDBox"
    CWin3D* m_ServerDetailsBox;                 // "ServerDetailsBox"
    CUIRichTextWin* m_Title;                    // "Title"
    CUIRichTextWin* m_ServerDetails;            // "ServerDetails"
    CUIRichTextWin* m_Motd;                     // "MOTD"
    int m_MotdVersion;                         // ChatGetServerMotdVersion at the last copy
    RenderDisplayList m_ColumnHeaders[5];      // g_ColumnHeaderIDs
    RenderDisplayList m_TitleText;             // IDS_SELECT_A_CHARACTER, trailing paragraph cut
    RenderDisplayList m_ServerNameText;        // IDS_SERVER_NAME "SERVER NAME"
    RenderDisplayList m_DetailsHeader;         // IDS_SERVER_DESCRIPTION
    // IDS_SERVER_REQUIRES_PASSWORD_CONNECT (the server's Password set)
    RenderDisplayList m_DetailsPassword;
    // IDS_ACCOUNT_CREATION_DISABLED_SERVER (the server's AllowNewPlayers clear)
    RenderDisplayList m_DetailsNoNewPlayers;
    RenderDisplayList m_DetailsRestricted;     // IDS_OTHER_INFORMATION, trailing paragraph cut
    RenderDisplayList m_MotdHeader;            // IDS_SERVER_NEWS, trailing paragraph cut
    // The original has text attributes here that the constructor sets to flags 0 and colour
    // 0x52eaf5; nothing reads them.
    CTextRenderContext::CTextImage* m_UpPip;         // interface\intro\images\uppip.bmp
    CTextRenderContext::CTextImage* m_DownPip;       // interface\intro\images\DownPip.bmp
    unsigned m_SortColumn;
    unsigned char m_Ascending[5];             // constructor 0, Create 1
    CharacterID m_SelectedCharacter;
    unsigned char m_CharacterChosen;          // set once the load sequence picked one
    int m_FirstVisible;                        // the scroll value at the last rebuild
    UIFastTableEdges m_Edges;                 // HKCU\...\CharacterTable "Columns"/"Rows"
    Vector m_CharacterBoxHome;               // m_CharacterBox's position after Create
    Vector m_MotdBoxHome;
    Vector m_DetailsBoxHome;
    double m_SlideT;                           // Create -1.0; 0..2 in, 0..-0.9 leaving
    unsigned char m_Leaving;
    int m_LeaveDirection;                      // a CharacterSelectLeave
    unsigned char m_LoadRequested;            // the MenuNavState::Update poll reads it
    unsigned char m_IntroBaseLeft;            // the MenuNavState::Update poll sets it

private:
    // The table's edges into the registry key
    // HKCU\Software\Microsoft\Microsoft Games\Freelancer\1.0\CharacterTable; true when saved.
    bool SaveEdges();
    // Content into the cell (row, column) behind a style (the header
    // row: the sort column's, with its sort arrow after the content) and a justification.
    void SetCell(unsigned row, unsigned column, RenderDisplayList const* content, bool enabled,
                 bool selected);
    // The sorted roster into the visible rows, the rest emptied.
    void RebuildTable();
    // One character into the five cells of row and the row payload.
    void FillRow(unsigned row, CharacterSet::CharacterInfo const* character);
    // The tool tips of the five buttons, m_ServerDetails and m_Motd off.
    void DisableToolTips();
    // Every cell of row emptied, its payload released.
    void ClearRow(unsigned row);
    // Load / Delete live only with a selection, New only under five characters.
    void UpdateButtons();
    // m_Motd re-filled when the server's message of the day changed.
    void RefreshMotd();
    // The leave sequence; the caller sets the direction.
    void BeginLeave();

    CPageCharacterSelect(CPageCharacterSelect const&) = delete;
    CPageCharacterSelect& operator=(CPageCharacterSelect const&) = delete;
};

CPageCharacterSelect& GetPageCharacterSelect();
