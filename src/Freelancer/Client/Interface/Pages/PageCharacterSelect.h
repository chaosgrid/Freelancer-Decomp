// PageCharacterSelect: the multiplayer character list (PAGE_CharacterSelect.page).
// RTTI .?AVPageCharacterSelect@@ : UIPage::MasterWin. One static instance.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageCharacterSelect.

#pragma once

// One static instance, DAT_0067b180 (static init LAB_00567000 -> ctor FUN_00567020, atexit
// LAB_0056b020 -> dtor FUN_0056aeb0). vftables: main 0x005e2934 (slot 0 FUN_0056ae90 scalar
// deleting dtor), IUIPage face (+0x7c) 0x00575d10, Event::Handler face (+0x80) 0x0056a300.
//
// IntroFocus EnterState case 9 loads the descriptor (+0x28c), calls Create(0, 0) and makes this
// the active page. IntroFocus::Update watches +0x5f8 / +0x5f9 and moves to the state in +0x2b4
// with the CHARACTER_ID at +0x399. EnterState cases 1 and 5 reset +0x8c from DAT_0067bd40.
//
// The rows are CLoginMgr's character roster (FUN_005aaca0 by index, DAT_0067e96c), sorted with
// qsort by one of ten column comparators (.data:00614b84 descending / 00614b98 ascending); each
// row keeps a CCharacterRowData (the character's CHARACTER_ID) as the UIFastTable payload.
//
// Member offsets are retail's (MasterWin is +0x00..+0x8b). The port's MasterWin has no retail
// byte layout (see PageOptions.h), so the members keep only the order.

#include "Server/CharacterSet.h" // CHARACTER_ID, CharacterSet::CharacterInfo
#include "Interface/UIPage/UIFastTable.h" // CUIFastTableRefCounter, UIFastTableEdges
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

class CUIFastTable;
class CUIRichTextWin;
class CUIScroll;
class CUITextMsgButton;

// DAT_0067bd40 -- a static CHARACTER_ID only its static initializer writes (first byte 0): the
// "no character" value the page compares and resets against.
extern CharacterID g_NoCharacterID;

// DAT_0067bcf8 (0x44 bytes) -- the new character's pick: the SCreateCharacterInfo IServer's
// CreateNewCharacter takes, then the index of the faction record it came from (DAT_0067bd38).
// Written by PageCharacterSelect's leave toward character creation; CPageCharacterCreate
// (PageCharacterCreate.h) gets its address at static init, shows it and writes the typed name
// into Info.Name.
struct CharacterCreateSelection
{
    CreateCharacterInfo info; // +0x00 .. +0x3f
    int factionIndex;          // +0x40 DAT_0067bd38
};
extern CharacterCreateSelection g_CharacterCreateSelection;

// PageCharacterSelect::m_LeaveDirection: where the page goes once its leave slide has run.
enum CharacterSelectLeave
{
    CHAR_SELECT_LEAVE_BACK = -2,       // shut the server connection, main menu state
    CHAR_SELECT_LEAVE_MAIN_MENU = -1,
    CHAR_SELECT_LEAVE_NONE = 0,
    CHAR_SELECT_LEAVE_LOAD = 1,        // m_LoadRequested
    CHAR_SELECT_LEAVE_NEW = 2          // the character create page
};

// The button commands PageCharacterSelect::ProcessMessage receives with WIN_MSG_COMMAND; the
// leave direction each starts is in the comment.
enum CharacterSelectCommand
{
    CHAR_SELECT_CMD_MAIN_MENU = 0x3e9,   // m_LeaveDirection -1
    CHAR_SELECT_CMD_BACK = 0x3ea,       // -2
    CHAR_SELECT_CMD_NEW = 0x3001,       // 2
    CHAR_SELECT_CMD_DELETE = 0x3002,    // opens the confirm box
    CHAR_SELECT_CMD_LOAD = 0x3003       // 1
};

class CPageCharacterSelect : public UIPage::CMasterWin  // retail: PageCharacterSelect
{
public:
    // RTTI row record at vftable 0x005e2a48 : UIFastTable::RefCounter (slot 0 the scalar
    // deleting destructor FUN_0056ae70). 0x208 bytes. Built inline by FillRow.
    class CCharacterRowData : public CUIFastTableRefCounter
    {
    public:
        explicit CCharacterRowData(CharacterID const& source);
        ~CCharacterRowData() override;

        CharacterID m_ID; // +0x08
    };

    // FUN_00567020.
    CPageCharacterSelect();
    // FUN_0056aeb0.
    ~CPageCharacterSelect() override;

    // slot 9 LAB_005674a0 (RET 8).
    bool Create(CWin3D* newParent, void* payload) override;
    // slot 10 FUN_00567290.
    void Destroy() override;
    // slot 11 LAB_0056a360.
    void Update() override;
    // slot 23 FUN_00569670 (RET 0xc).
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // Event::Handler face (+0x80) slot 0 LAB_0056a300 (RET 4).
    bool OnEvent(unsigned msgID) override;

    UIPageDesc const& GetDesc() const { return m_Desc; }
    UIPageDesc& GetDesc() { return m_Desc; }
    int GetResult() const { return m_Result; }
    void SetCurrentCharacter(CharacterID const& value) { m_CurrentCharacter = value; }
    CharacterID const& GetSelectedCharacter() const { return m_SelectedCharacter; }
    unsigned char GetLoadRequested() const { return m_LoadRequested; }
    void SetIntroBaseLeft(unsigned char value) { m_IntroBaseLeft = value; }

private:
    CharacterID m_CurrentCharacter;          // +0x8c  -- DAT_0067b20c
    UIPageDesc m_Desc;                        // +0x28c -- DAT_0067b40c, EnterState case 9 loads it
    int m_Result;                              // +0x2b4 -- DAT_0067b434: the next IntroFocus state
    CUIFastTable* m_CharacterTable;             // +0x2b8 -- "m_CharacterTable"
    CUIScroll* m_CharacterScroll;               // +0x2bc -- "m_CharacterScroll"
    CUITextMsgButton* m_LoadCharacter;          // +0x2c0 -- "m_LoadCharacter"
    CUITextMsgButton* m_NewCharacter;           // +0x2c4 -- "m_NewCharacter"
    CUITextMsgButton* m_DeleteCharacter;        // +0x2c8 -- "DeleteCharacter"
    CUITextMsgButton* m_Back;                   // +0x2cc -- "Back" (DAT_005e1afc)
    CUITextMsgButton* m_MainMenu;               // +0x2d0 -- "m_MainMenu"
    CWin3D* m_CharacterBox;                     // +0x2d4 -- "m_CharacterBox"
    CWin3D* m_MotdBox;                          // +0x2d8 -- "MOTDBox"
    CWin3D* m_ServerDetailsBox;                 // +0x2dc -- "m_ServerDetailsBox"
    CUIRichTextWin* m_Title;                    // +0x2e0 -- "Title"
    CUIRichTextWin* m_ServerDetails;            // +0x2e4 -- "m_ServerDetails"
    CUIRichTextWin* m_Motd;                     // +0x2e8 -- "MOTD" (DAT_005e29b4)
    int m_MotdVersion;                         // +0x2ec -- ChatGetServerMotdVersion at the last copy
    RenderDisplayList m_ColumnHeaders[5];      // +0x2f0 -- IDS table 0x005e25c8
    RenderDisplayList m_TitleText;             // +0x32c -- IDS 0x6004e, trailing paragraph cut
    RenderDisplayList m_ServerNameText;        // +0x338 -- IDS 0x729 "SERVER NAME"
    RenderDisplayList m_DetailsHeader;         // +0x344 -- IDS 0x744
    RenderDisplayList m_DetailsPassword;       // +0x350 -- IDS 0x750 (server +0x94 set)
    RenderDisplayList m_DetailsNoNewPlayers;   // +0x35c -- IDS 0x74f (server +0x95 clear)
    RenderDisplayList m_DetailsRestricted;     // +0x368 -- IDS 0x6007c, trailing paragraph cut
    RenderDisplayList m_MotdHeader;            // +0x374 -- IDS 0x60007, trailing paragraph cut
    // +0x380 (5 bytes): the constructor writes flags 0 and colour 0x52eaf5; nothing in the page
    // reads it; no reader identified.
    TextRenderAttributes Field_0x380; // +0x380 the ctor's attributes (flags 0, colour 0x52eaf5); no reader in the page
    CTextRenderContext::CTextImage* m_UpPip;         // +0x388 -- interface\intro\images\uppip.bmp
    CTextRenderContext::CTextImage* m_DownPip;       // +0x38c -- m_DownPip.bmp
    unsigned m_SortColumn;                     // +0x390 -- 0
    unsigned char m_Ascending[5];             // +0x394 -- constructor 0, Create 1
    CharacterID m_SelectedCharacter;          // +0x399 -- DAT_0067b519
    unsigned char m_CharacterChosen;          // +0x599 -- set once the load sequence picked one
    int m_FirstVisible;                        // +0x59c -- ftol(scroll value) at the last rebuild
    UIFastTableEdges m_Edges;                 // +0x5a0 -- HKCU\...\m_CharacterTable "Columns"/"Rows"
    Vector m_CharacterBoxHome;               // +0x5c0 -- m_CharacterBox's position after Create
    Vector m_MotdBoxHome;                    // +0x5cc
    Vector m_DetailsBoxHome;                 // +0x5d8
    double m_SlideT;                           // +0x5e8 -- Create -1.0; 0..2 in, 0..-0.9 leaving
    unsigned char m_Leaving;                  // +0x5f0
    int m_LeaveDirection;                      // +0x5f4 -- 1 load, 2 new, -1 main menu, -2 back
    unsigned char m_LoadRequested;            // +0x5f8 -- DAT_0067b778: IntroFocus poll 3 reads it
    unsigned char m_IntroBaseLeft;            // +0x5f9 -- DAT_0067b779: IntroFocus poll 3 sets it

private:
    // FUN_00567350 -- the table's edges into HKCU\Software\Microsoft\Microsoft Games\
    // Freelancer\1.0\m_CharacterTable (FUN_0058c370); true when saved.
    bool SaveEdges();
    // FUN_00568880 (RET 0x14) -- Content into the cell (Row, Column) behind a style (the header
    // row: the sort column's, with its sort arrow after the content) and a justification.
    void SetCell(unsigned row, unsigned column, RenderDisplayList const* content, bool enabled,
                 bool selected);
    // FUN_00568d10 -- the sorted roster into the visible rows, the rest emptied.
    void RebuildTable();
    // FUN_00569170 (RET 8) -- one character into the five cells of Row and the row payload.
    void FillRow(unsigned row, CharacterSet::CharacterInfo const* character);
    // FUN_0056a150 -- the tool tips of the five buttons, m_ServerDetails and MOTD off.
    void DisableToolTips();
    // FUN_0056a1b0 (RET 4) -- every cell of Row emptied, its payload released.
    void ClearRow(unsigned row);
    // FUN_0056a230 -- Load / Delete live only with a selection, New only under five characters.
    void UpdateButtons();
    // FUN_0056abb0 -- MOTD re-filled when the server's message of the day changed.
    void RefreshMotd();
    // FUN_0056ad40 -- the leave sequence (no direction); ProcessMessage spells it inline four times.
    void BeginLeave();

    CPageCharacterSelect(CPageCharacterSelect const&) = delete;
    CPageCharacterSelect& operator=(CPageCharacterSelect const&) = delete;
};

// DAT_0067b180.
CPageCharacterSelect& GetPageCharacterSelect();
