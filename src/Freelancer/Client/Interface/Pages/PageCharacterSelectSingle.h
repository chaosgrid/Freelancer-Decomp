// PageCharacterSelectSingle: the single-player "Load Game" list (PAGE_CharSelectSingle.page).
// RTTI .?AVPageCharacterSelectSingle@@ : UIPage::MasterWin. One static instance.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageCharacterSelectSingle.

#pragma once

// COL 0x005f0220. One static instance, DAT_0067ae10 (static init LAB_0056b030 -> ctor
// FUN_0056b050, atexit LAB_0056d4e0 -> dtor FUN_0056d360). vftables: main 0x005e2a84 (slot 0
// FUN_0056d340 scalar deleting dtor), IUIPage face (+0x7c) 0x00575ce0, Event::Handler face
// (+0x80) 0x0056d310.
//
// m_CharSelDesc / m_CharSelTime are UIListBox (WINFACTORY<UIListBox> FUN_0059c810 builds ListBox
// FUN_005a2100, vftable 0x005e5cb4), so the page's raw +0x88c..+0x8ac writes are ListBox fields
// (UIListBoxBase.h).
//
// IntroFocus EnterState case 18 builds the five StaticControls under the page (+0xf4..+0x104),
// loads the descriptor (+0x8c) and calls Create(0, 0). IntroFocus::Update watches +0x368 /
// +0x369 and moves to the state in +0xb4 with the CHARACTER_ID at +0x118. IntroFocus Exit inlines
// Destroy.
//
// Member offsets are retail's (MasterWin is +0x00..+0x8b). The port's MasterWin has no retail
// byte layout (see PageOptions.h), so the members keep only the order.

#include "Common/RenderDisplayList.h"         // RenderDisplayList
#include "Server/CharacterSet.h" // CHARACTER_ID, CharacterSet::CharacterInfo
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

#include <string>
#include <vector>

class CUIListBox;
class CUIRichTextWin;
class CUIScroll;
class CUITextMsgButton;

// One row of the page's list (0x24 bytes in retail; constructor FUN_0056d4b0, destructor
// FUN_00487c30, folded for every {dword, wstring, wstring} record).
struct CharSelectSingleEntry
{
    CharacterSet::CharacterInfo* Info; // +0x00 -- the g_LoginMgr record (FUN_005aaca0)
    std::wstring Name;                  // +0x04 -- NNLoadSaveEntryText(Info) (FUN_00488b70)
    std::wstring Time;                  // +0x14 -- filetime_to_wstring(Info +0x228)
};

// The button commands PageCharacterSelectSingle::ProcessMessage receives with WIN_MSG_COMMAND.
enum CharSelectSingleCommand
{
    CHAR_SELECT_SINGLE_CMD_DELETE = 0x3002,
    CHAR_SELECT_SINGLE_CMD_LOAD = 0x3003,
    CHAR_SELECT_SINGLE_CMD_MAIN_MENU = 0x300c
};

// CPageCharacterSelectSingle::m_LeaveDirection: where the page goes once its leave slide has
// run.
enum CharacterSelectSingleLeave : int
{
    CHAR_SELECT_SINGLE_LEAVE_NONE = -1,
    CHAR_SELECT_SINGLE_LEAVE_MAIN_MENU = 0,
    CHAR_SELECT_SINGLE_LEAVE_LOAD = 1,      // m_LoadRequested
};

class CPageCharacterSelectSingle : public UIPage::CMasterWin  // retail: PageCharacterSelectSingle
{
public:
    // FUN_0056b050.
    CPageCharacterSelectSingle();
    // FUN_0056d360.
    ~CPageCharacterSelectSingle() override;

    // slot 9 LAB_0056b330 (RET 8).
    bool Create(CWin3D* newParent, void* payload) override;
    // slot 10 LAB_0056b240.
    void Destroy() override;
    // slot 11 FUN_0056ce30.
    void Update() override;
    // slot 23 LAB_0056c360 (RET 0xc).
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // Event::Handler face (+0x80) slot 0 LAB_0056d310 (RET 4).
    bool OnEvent(unsigned msgID) override;

    UIPageDesc const& GetDesc() const { return m_Desc; }
    UIPageDesc& GetDesc() { return m_Desc; }
    int GetResult() const { return m_Result; }
    CharacterID const& GetSelectedCharacter() const { return m_SelectedCharacter; }
    unsigned char GetLoadRequested() const { return m_LoadRequested; }
    void SetIntroBaseLeft(unsigned char value) { m_IntroBaseLeft = value; }
    void SetSlideT(double value) { m_SlideT = value; }
    // The five chrome statics created as children and stored in their slots.
    void BuildStatics();

private:
    UIPageDesc m_Desc;                     // +0x8c  -- DAT_0067ae9c, EnterState case 18 loads it
    int m_Result;                           // +0xb4  -- DAT_0067aec4: the next IntroFocus state
    CUIRichTextWin* m_CharacterMoney;        // +0xb8  -- "m_CharacterMoney"
    CUIRichTextWin* m_CharacterRank;         // +0xbc  -- "m_CharacterRank"
    CUIRichTextWin* m_CharacterLocation;     // +0xc0  -- "m_CharacterLocation"
    CUIRichTextWin* m_CharacterShip;         // +0xc4  -- "m_CharacterShip"
    CUITextMsgButton* m_LoadCharacter;       // +0xc8  -- "m_LoadCharacter" (command 0x3003)
    CUITextMsgButton* m_DeleteCharacter;     // +0xcc  -- "DeleteCharacter" (command 0x3002)
    CUITextMsgButton* m_MainMenu;            // +0xd0  -- "m_MainMenu" (command 0x300c)
    CUIScroll* m_CharScroll;                 // +0xd4  -- "m_CharScroll"
    CUIListBox* m_CharSelDesc;               // +0xd8  -- "m_CharSelDesc"
    CUIListBox* m_CharSelTime;               // +0xdc  -- "m_CharSelTime"
    CUIRichTextWin* m_MoneyLabel;            // +0xe0  -- "m_MoneyLabel"
    CUIRichTextWin* m_RankLabel;             // +0xe4  -- "m_RankLabel"
    CUIRichTextWin* m_LocationLabel;         // +0xe8  -- "m_LocationLabel"
    CUIRichTextWin* m_ShipLabel;             // +0xec  -- "m_ShipLabel"
    CUIRichTextWin* m_ScreenTitle;           // +0xf0  -- "m_ScreenTitle"
    // +0xf4..+0x104 -- the five StaticControls EnterState case 18 builds under the page
    // (DAT_0067af04..DAT_0067af14): three "bImg" FRONT_button.cmp, "bigBox" and "smallBox".
    // The constructor does not write them (the static object starts zeroed).
    CWin3D* m_ButtonImages[3];               // +0xf4
    CWin3D* m_BigBox;                        // +0x100
    CWin3D* m_SmallBox;                      // +0x104
    double m_SlideT;                        // +0x108 -- ctor 1.0, Create -2.0; 0..2 in, 0..-0.5 out
    unsigned char m_Leaving;               // +0x110
    CharacterSelectSingleLeave m_LeaveDirection; // +0x114
    CharacterID m_SelectedCharacter;       // +0x118 -- DAT_0067af28: poll 8 hands it on
    unsigned char m_DeletePending;         // +0x318 -- the delete confirm box is open
    unsigned char m_CharacterChosen;       // +0x319 -- the load sequence picked one
    RenderDisplayList m_MoneyLabelText;     // +0x31c -- IDS 0x594
    RenderDisplayList m_RankLabelText;      // +0x328 -- IDS 0x5ec
    RenderDisplayList m_LocationLabelText;  // +0x334 -- IDS 0x593
    RenderDisplayList m_ShipLabelText;      // +0x340 -- IDS 0x591
    RenderDisplayList m_TitleText;          // +0x34c -- IDS 0x4f5
    std::vector<CharSelectSingleEntry> m_Entries; // +0x358
    unsigned char m_LoadRequested;         // +0x368 -- DAT_0067b178: IntroFocus poll 8 reads it
    unsigned char m_IntroBaseLeft;         // +0x369 -- DAT_0067b179: IntroFocus poll 8 sets it

private:
    // FUN_0056bd10 -- the scroll bar only when m_CharSelDesc holds more than 20 rows.
    void UpdateScrollVisibility();
    // FUN_0056bd40 (RET 4) -- the four value windows from Info, or "-" with Load / Delete off.
    void ShowDetails(CharacterSet::CharacterInfo const* info);
    // FUN_0056cb40 -- the roster (all but the restart save) into Entries and both lists.
    void RefillLists();
    // The leave sequence retail inlines three times in ProcessMessage.
    void BeginLeave(CharacterSelectSingleLeave direction);
    // Index 0..2 the button images, 3 the big box, any other the small box.
    CWin3D*& StaticSlot(int index);

    CPageCharacterSelectSingle(CPageCharacterSelectSingle const&) = delete;
    CPageCharacterSelectSingle& operator=(CPageCharacterSelectSingle const&) = delete;
};

// DAT_0067ae10.
CPageCharacterSelectSingle& GetPageCharacterSelectSingle();
