// CPageCharacterSelectSingle: the single-player "Load Game" list (PAGE_CharSelectSingle.page), a
// UIPage::CMasterWin. One static instance.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageCharacterSelectSingle.

#pragma once

// m_CharSelDesc and m_CharSelTime are CUIListBox; the page writes their CUIListBoxBase fields
// directly.
//
// MenuNavState::EnterState (MENU_STATE_SINGLE_CHARACTER_SELECT) builds the five StaticControls
// under the page (BuildStatics), loads the descriptor and calls Create(0, 0).
// MenuNavState::Update watches m_LoadRequested and m_IntroBaseLeft and moves to the state in
// m_Result with m_SelectedCharacter. CIntroFocus::Destroy calls Destroy.

#include "Common/RenderDisplayList.h"
#include "Server/CharacterSet.h"
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

#include <string>
#include <vector>

class CUIListBox;
class CUIRichTextWin;
class CUIScroll;
class CUITextMsgButton;

// One row of the page's list.
struct CharSelectSingleEntry
{
    CharacterSet::CharacterInfo* Info; // the g_LoginMgr record
    std::wstring Name;                  // NNLoadSaveEntryText(Info)
    std::wstring Time;                  // FiletimeToWstring of the record's timestamp
};

// The button commands CPageCharacterSelectSingle::ProcessMessage receives with WIN_MSG_COMMAND.
enum CharSelectSingleCommand
{
    CHAR_SELECT_SINGLE_CMD_DELETE = 0x3002,
    CHAR_SELECT_SINGLE_CMD_LOAD = 0x3003,
    CHAR_SELECT_SINGLE_CMD_MAIN_MENU = 0x300c,
    // Sent to itself when the delete confirm says no.
    CHAR_SELECT_SINGLE_CMD_CONFIRM_NO = 0xf003
};

// CPageCharacterSelectSingle::m_LeaveDirection: where the page goes once its leave slide has
// run.
enum CharacterSelectSingleLeave : int
{
    CHAR_SELECT_SINGLE_LEAVE_NONE = -1,
    CHAR_SELECT_SINGLE_LEAVE_MAIN_MENU = 0,
    CHAR_SELECT_SINGLE_LEAVE_LOAD = 1,      // m_LoadRequested
};

// The single-player Load Game page: the save list, the selected save's details, and the Load,
// Delete and Main Menu buttons.
class CPageCharacterSelectSingle : public UIPage::CMasterWin  // retail: PageCharacterSelectSingle
{
public:
    CPageCharacterSelectSingle();
    ~CPageCharacterSelectSingle() override;

    bool Create(CWin3D* newParent, void* payload) override;
    void Destroy() override;
    void Update() override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // USER_CANCEL returns to the main menu unless a leave runs.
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
    UIPageDesc m_Desc;                     // MENU_STATE_SINGLE_CHARACTER_SELECT loads it
    int m_Result;                           // the next CIntroFocus state
    CUIRichTextWin* m_CharacterMoney;        // "CharacterMoney"
    CUIRichTextWin* m_CharacterRank;         // "CharacterRank"
    CUIRichTextWin* m_CharacterLocation;     // "CharacterLocation"
    CUIRichTextWin* m_CharacterShip;         // "CharacterShip"
    CUITextMsgButton* m_LoadCharacter;       // "LoadCharacter" (CHAR_SELECT_SINGLE_CMD_LOAD)
    CUITextMsgButton* m_DeleteCharacter;     // "DeleteCharacter" (CHAR_SELECT_SINGLE_CMD_DELETE)
    CUITextMsgButton* m_MainMenu;            // "MainMenu" (CHAR_SELECT_SINGLE_CMD_MAIN_MENU)
    CUIScroll* m_CharScroll;                 // "CharScroll"
    CUIListBox* m_CharSelDesc;               // "CharSelDesc"
    CUIListBox* m_CharSelTime;               // "CharSelTime"
    CUIRichTextWin* m_MoneyLabel;            // "MoneyLabel"
    CUIRichTextWin* m_RankLabel;             // "RankLabel"
    CUIRichTextWin* m_LocationLabel;         // "LocationLabel"
    CUIRichTextWin* m_ShipLabel;             // "ShipLabel"
    CUIRichTextWin* m_ScreenTitle;           // "ScreenTitle"
    // The five StaticControls BuildStatics creates under the page: three "bImg"
    // FRONT_button.cmp, "bigBox" and "smallBox". The original's constructor does not write them
    // (the static object starts zeroed).
    CWin3D* m_ButtonImages[3];
    CWin3D* m_BigBox;
    CWin3D* m_SmallBox;
    double m_SlideT;                        // ctor 1.0, Create -2.0; 0..2 in, 0..-0.5 out
    unsigned char m_Leaving;
    CharacterSelectSingleLeave m_LeaveDirection;
    CharacterID m_SelectedCharacter;       // the MenuNavState::Update poll hands it on
    unsigned char m_DeletePending;         // the delete confirm box is open
    unsigned char m_CharacterChosen;       // the load sequence picked one
    RenderDisplayList m_MoneyLabelText;     // IDS_CREDITS_COLON
    RenderDisplayList m_RankLabelText;      // IDS_CHARACTER_LEVEL
    RenderDisplayList m_LocationLabelText;  // IDS_LOCATION
    RenderDisplayList m_ShipLabelText;      // IDS_SHIP_COLON
    RenderDisplayList m_TitleText;          // IDS_LOAD_GAME
    std::vector<CharSelectSingleEntry> m_Entries;
    unsigned char m_LoadRequested;         // the MenuNavState::Update poll reads it
    unsigned char m_IntroBaseLeft;         // the MenuNavState::Update poll sets it

private:
    // The scroll bar only when m_CharSelDesc holds more than 20 rows.
    void UpdateScrollVisibility();
    // The four value windows from info, or "-" with Load / Delete off.
    void ShowDetails(CharacterSet::CharacterInfo const* info);
    // The roster (all but the restart save) into m_Entries and both lists.
    void RefillLists();
    // The leave sequence of ProcessMessage.
    void BeginLeave(CharacterSelectSingleLeave direction);
    // Index 0..2 the button images, 3 the big box, any other the small box.
    CWin3D*& StaticSlot(int index);

    CPageCharacterSelectSingle(CPageCharacterSelectSingle const&) = delete;
    CPageCharacterSelectSingle& operator=(CPageCharacterSelectSingle const&) = delete;
};

CPageCharacterSelectSingle& GetPageCharacterSelectSingle();
