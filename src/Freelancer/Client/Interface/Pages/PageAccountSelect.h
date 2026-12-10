// CPageAccountSelect: the multiplayer "enter your CD key" page (PAGE_AccountSelect.page), a
// UIPage::CMasterWin. One static instance.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageAccountSelect.

#pragma once

// MenuNavState::EnterState (MENU_STATE_ACCOUNT_SELECT) loads the page descriptor, calls
// Create(0, 0) and makes this the active page; MenuNavState::Update moves to the state in
// Result and clears it; CIntroFocus::Destroy calls Destroy.

#include "Common/RenderDisplayList.h"
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

class CUIRichTextWin;
class CUITextEdit;
class CUITextMsgButton;

// The button commands CPageAccountSelect::ProcessMessage receives with WIN_MSG_COMMAND.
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

// The CD key page: the key field, its explanation, and the Back and SelectServer buttons that
// slide in and out.
class CPageAccountSelect : public UIPage::CMasterWin  // retail: PageAccountSelect
{
public:
    CPageAccountSelect();
    ~CPageAccountSelect() override;

    bool Create(CWin3D* newParent, void* payload) override;
    void Destroy() override;
    // The slide in / out, then Win3D's child walk.
    void Update() override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // USER_CANCEL leaves back to the main menu.
    bool OnEvent(unsigned msgID) override;

    // Turns the ToolTips of m_AccountID, m_SelectServer and m_Back on or off.
    void SetToolTipsEnabled(bool enabled);

    UIPageDesc const& GetDesc() const { return m_Desc; }
    UIPageDesc& GetDesc() { return m_Desc; }

private:
    UIPageDesc m_Desc;              // MENU_STATE_ACCOUNT_SELECT loads it
public:
    int Result;                    // the next CIntroFocus state
private:
    double m_SlideT;                 // Create -1.5; 0..2 while in, 0..-0.9 while leaving
    unsigned char m_Leaving;
    AccountSelectLeave m_LeaveDirection;
    Vector m_BoxHome;                // AccountBoxShort's position after Create
    CUITextEdit* m_AccountID;         // "AccountID"
    CUITextMsgButton* m_SelectServer; // "SelectServer"
    CUITextMsgButton* m_Back;         // "Back"
    CUIRichTextWin* m_Explain;        // "Explain"
    CWin3D* m_AccountBox;             // "AccountBoxShort" (UIWinObject)
    RenderDisplayList m_ExplainText; // TEXT_STYLE_BODY + IDS_MP_ACCOUNT_ID_HELP
    // TEXT_STYLE_BODY + IDS_MP_ESRB_NOTICE (the ESRB online-play notice); no reader here
    RenderDisplayList m_EsrbNoticeText;

    // The leave sequence of ProcessMessage and OnEvent: leaving from m_SlideT 0, both buttons
    // inert and their surfaces frozen, the edit field and the explanation hidden, the slide
    // sound, the three ToolTips off, then the direction.
    void BeginLeave(AccountSelectLeave direction);
    // The key check of the SelectServer command and the Enter key: the typed key lower-cased
    // and narrowed into CPlayerAccount::SetTextKey; refused -> the IDS_ERR_ACCOUNT_ID_NOT_VALID
    // error and no direction, accepted -> leave towards the server page. Always true.
    bool SubmitTypedKey();

    CPageAccountSelect(CPageAccountSelect const&) = delete;
    CPageAccountSelect& operator=(CPageAccountSelect const&) = delete;
};

CPageAccountSelect& GetPageAccountSelect();
