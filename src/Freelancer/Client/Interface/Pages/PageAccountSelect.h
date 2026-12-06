// PageAccountSelect: the multiplayer "enter your CD key" page (PAGE_AccountSelect.page).
// RTTI .?AVPageAccountSelect@@ : UIPage::MasterWin. One static instance.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageAccountSelect.

#pragma once

// One static instance, DAT_0067aa10 (static init LAB_005726a0 -> ctor FUN_005726c0, atexit
// LAB_00573570 -> dtor FUN_00573470). vftables: main 0x005e2ef4, IUIPage face (+0x7c)
// 0x005e2ed8, Event::Handler face (+0x80) 0x005e2ed0 (slot 0 LAB_005733b0).
//
// IntroFocus EnterState case 6 loads the page descriptor (+0x8c), calls Create(0, 0) and makes
// this the active page (+0x228); IntroFocus::Update moves to the state in +0xb4 (DAT_0067aac4)
// and clears it; IntroFocus Exit calls Destroy.
//
// The offsets below are retail's (MasterWin is +0x00..+0x8b). The port's MasterWin has no
// retail byte layout (see PageOptions.h), so the members keep only the order.

#include "Common/RenderDisplayList.h" // RenderDisplayList
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

class CUIRichTextWin;
class CUITextEdit;
class CUITextMsgButton;

// The button commands PageAccountSelect::ProcessMessage receives with WIN_MSG_COMMAND.
enum AccountSelectCommand
{
    ACCOUNT_CMD_BACK = 0x3e9,
    ACCOUNT_CMD_SELECT_SERVER = 0x3ea
};

// CPageAccountSelect::m_LeaveDirection: where the page goes once its leave slide has run.
enum AccountSelectLeave : int
{
    ACCOUNT_SELECT_LEAVE_BACK = -1,          // the main menu
    ACCOUNT_SELECT_LEAVE_NONE = 0,
    ACCOUNT_SELECT_LEAVE_SERVER_SELECT = 1,
};

class CPageAccountSelect : public UIPage::CMasterWin  // retail: PageAccountSelect
{
public:
    // FUN_005726c0.
    CPageAccountSelect();
    // FUN_00573470.
    ~CPageAccountSelect() override;

    // slot 9 FUN_005727f0 (RET 8).
    bool Create(CWin3D* newParent, void* payload) override;
    // slot 10 FUN_005727b0.
    void Destroy() override;
    // slot 11 LAB_00572cc0 -- the slide in / out, then Win3D's child walk.
    void Update() override;
    // slot 23 FUN_00573010 (RET 0xc).
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // Event::Handler face (+0x80) slot 0 LAB_005733b0 (RET 4).
    bool OnEvent(unsigned msgID) override;

    // FUN_00573370 (RET 4) -- FUN_00579890(bEnabled) on AccountID, m_SelectServer and Back.
    void SetToolTipsEnabled(bool enabled);

    UIPageDesc const& GetDesc() const { return m_Desc; }
    UIPageDesc& GetDesc() { return m_Desc; }
    int GetResult() const { return m_Result; }
    void SetResult(int value) { m_Result = value; }

private:
    UIPageDesc m_Desc;              // +0x8c -- EnterState case 6 loads it (DAT_0067aa9c)
    int m_Result;                    // +0xb4 -- DAT_0067aac4: the next IntroFocus state
    double m_SlideT;                 // +0xb8 -- Create -1.5; 0..2 while in, 0..-0.9 while leaving
    unsigned char m_Leaving;        // +0xc0
    AccountSelectLeave m_LeaveDirection; // +0xc4
    Vector m_BoxHome;                // +0xd4 -- AccountBoxShort's position after Create
    CUITextEdit* m_AccountID;         // +0xe0 -- "AccountID"
    CUITextMsgButton* m_SelectServer; // +0xe4 -- "m_SelectServer"
    CUITextMsgButton* m_Back;         // +0xe8 -- "Back"
    CUIRichTextWin* m_Explain;        // +0xec -- "Explain"
    CWin3D* m_AccountBox;             // +0xf0 -- "AccountBoxShort" (UIWinObject)
    RenderDisplayList m_ExplainText; // +0xf4 -- StyleNode 0x9ca4 + IDS 0x60005
    // +0x100 -- StyleNode 0x9ca4 + IDS 0x601eb (the ESRB online-play notice); no reader here
    RenderDisplayList m_EsrbNoticeText;

private:
    // The leave sequence retail inlines at four sites in ProcessMessage and OnEvent: leaving from
    // m_SlideT 0, both buttons inert and their surfaces frozen, the edit field and the explanation
    // hidden, the slide sound, the three ToolTips off, then the direction.
    void BeginLeave(AccountSelectLeave direction);
    // The key check both "m_SelectServer" (0x3004 / 0x3ea) and 0xf004 spell out: the typed key
    // lower-cased and narrowed into CPlayerAccount::SetTextKey; refused -> the 0x76a error and
    // no direction, accepted -> leave towards ServerSelect. Always true.
    bool SubmitTypedKey();

    CPageAccountSelect(CPageAccountSelect const&) = delete;
    CPageAccountSelect& operator=(CPageAccountSelect const&) = delete;
};

// DAT_0067aa10.
CPageAccountSelect& GetPageAccountSelect();
