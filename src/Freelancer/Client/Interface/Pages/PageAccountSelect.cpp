// PageAccountSelect: the multiplayer "enter your CD key" page. Declared in
// PageAccountSelect.h.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageAccountSelect.

#include "PageAccountSelect.h"

#include "Core/FrameTimer.h"       // GetClientFrameTimeCapped (FUN_0042d680)
#include "Interface/UISounds.h"     // PlayUISoundSlot (FUN_00564570), PlayOrRewindUISoundSlot
#include "NeuroNet/Dialogs/NNError.h"         // NNErrorRunModal (FUN_00473cb0)
#include "Interface/Controls/UIPulse.h"      // g_HUDChromeColorRGBA (DAT_00679bb4)
#include "Interface/Controls/ToolTipHoverInfo.h"    // ToolTipHoverInfo
#include "Interface/UIPage/UIRichTextWin.h"
#include "Interface/UIPage/UITextEdit.h"
#include "Interface/UIPage/UITextMsgButton.h"
#include "Common/Graphics/OpenGL.h"  // Win3DVec3Add (FUN_00423b30)
#include "MenuNavState.h"
#include "NeuroNet/Chat/ChatInit.h"        // EChatTextStyle

#include "Common/PlayerAccount.h"       // CPlayerAccount
#include "Resources/StringIDs.h"
#include "Common/Fonts/IDsRdl.h"           // RdlAppendClone, LoadStyledIDs

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <vector>

// Helpers local to this file.
namespace
{
    // DAT_0067aa10.
    CPageAccountSelect g_PageAccountSelect;

    // u"0123456789-ABCDEF" (0x00614c74), handed to FUN_0057c860 with a count of 0x12 -- the
    // seventeen characters and the terminator.
    wchar_t const g_AccountIDChars[] = L"0123456789-ABCDEF";
} // namespace

CPageAccountSelect::CPageAccountSelect()
    : UIPage::CMasterWin(m_Desc.GetPageData())
    , m_Result(0)
    , m_SlideT(0.0)
    , m_Leaving(0)
    , m_LeaveDirection(ACCOUNT_SELECT_LEAVE_NONE)
    , m_BoxHome{0.0f, 0.0f, 0.0f}
    , m_AccountID(nullptr)
    , m_SelectServer(nullptr)
    , m_Back(nullptr)
    , m_Explain(nullptr)
    , m_AccountBox(nullptr)
{
    // FUN_005726c0. The page data pointer is taken before the descriptor (+0x8c, FUN_00591e30)
    // is built, as here. +0xb8..+0xdc are not written; the static object starts zeroed, which
    // is what the initialisers above reproduce.
}

CPageAccountSelect::~CPageAccountSelect()
{
    // FUN_00573470.
}

bool CPageAccountSelect::Create(CWin3D* newParent, void* /*Payload*/)
{
    // FUN_005727f0. MasterWin::Create (FUN_00591cd0) with no payload.
    if (!UIPage::CMasterWin::Create(newParent, nullptr))
        return false;
    m_Result = MENU_STATE_NONE;

    // Through the IUIPage face (slot 4).
    m_AccountID = static_cast<CUITextEdit*>(FindWidget("AccountID"));
    m_SelectServer = static_cast<CUITextMsgButton*>(FindWidget("SelectServer"));
    m_Back = static_cast<CUITextMsgButton*>(FindWidget("Back"));
    m_Explain = static_cast<CUIRichTextWin*>(FindWidget("Explain"));
    m_AccountBox = FindWidget("AccountBoxShort");

    // Widget slot 46; m_IDsAlt is +4 of the record it returns.
    m_AccountID->GetToolTipHoverInfo()->m_IDsAlt = 0xaca;
    m_SelectServer->GetToolTipHoverInfo()->m_IDsAlt = 0xace;
    m_Back->GetToolTipHoverInfo()->m_IDsAlt = 0xac6;

    RegisterEvent(USER_CANCEL); // FUN_005760d0 on the Event::Handler face

    // Inlined twice (the list clear FUN_0046c860, StyleNode 0x9ca4, FUN_0057da40, the cut).
    LoadStyledIDs(m_ExplainText, TEXT_STYLE_BODY, IDS_MP_ACCOUNT_ID_HELP);
    LoadStyledIDs(m_EsrbNoticeText, TEXT_STYLE_BODY, IDS_MP_ESRB_NOTICE);

    // The key field: the hex-and-dash allow list shown upper case, '-' for anything refused.
    m_AccountID->SetFixedStyle(true);   // FUN_0057bdd0(1)
    m_AccountID->SetIMEEnabled(false);  // FUN_0057be30(0)
    {
        CStyleNode const style(TEXT_STYLE_BODY);
        RdlAppendClone(m_AccountID->GetFixedStyle(), style); // +0x4fc
    }
    {
        CJustifyNode const justify(TEXT_JUSTIFY_CENTER);  // JustifyNode(1)
        RdlAppendClone(m_AccountID->GetPrefix(), justify);    // +0x4dc
    }
    {
        CTextNode const space(L" ", -1);                  // DAT_005cef90
        RdlAppendClone(m_AccountID->GetPrefix(), space);
    }
    m_AccountID->SetMaxLength(0x28);                                                    // FUN_0057bdb0
    m_AccountID->SetDrawFrame(true);                                                    // FUN_00579860
    m_AccountID->SetFrameColor(reinterpret_cast<unsigned long const*>(g_HUDChromeColorRGBA)); // FUN_00579870
    m_AccountID->SetAlignMode(RICH_ALIGN_MIDDLE);                                                       // FUN_00579a60
    m_AccountID->AddFilterChars(g_AccountIDChars, 0x12);                                 // FUN_0057c860
    m_AccountID->SetReplacementChar(L'-');                                              // FUN_0057c920
    m_AccountID->SetCaseMode(RICH_CASE_UPPER);                                                        // FUN_0057c840
    m_AccountID->SetFilterIsAllowList(true);                                            // FUN_0057c850

    // The explanation shows the +0xf4 list by reference.
    m_Explain->ClearContent(); // FUN_0057b370
    {
        CRDLRefNode ref(m_ExplainText);
        m_Explain->AppendNode(ref); // FUN_0057b470
    }
    m_Explain->SetAutoScrollbar(true); // FUN_005799f0(1)

    // Retail's wide buffer is _alloca'd. DEVIATION: retail's frame slot for the key is 0x28
    // bytes, so a key of 0x28 characters puts its terminator in the next local; the port's
    // array holds it.
    char textKey[0x28 + 1];
    if (CPlayerAccount::GenerateTextKey(textKey))
    {
        size_t const count = strlen(textKey) + 1;
        std::vector<wchar_t> wide(count);
        mbstowcs(wide.data(), textKey, count);
        m_AccountID->SetText(wide.data(), nullptr); // FUN_0057c0e0(text, 0)
    }
    m_AccountID->Activate(); // FUN_0057c750

    m_SlideT = -1.5;
    m_Leaving = 0;
    m_LeaveDirection = ACCOUNT_SELECT_LEAVE_NONE;
    m_Back->SetSkipUpload(true);          // FUN_00579a90(1)
    m_SelectServer->SetSkipUpload(true);
    m_AccountID->HideAndDeactivate();
    m_Explain->HideAndDeactivate();
    m_BoxHome = m_AccountBox->GetPosition();
    return true;
}

void CPageAccountSelect::Destroy()
{
    // FUN_005727b0. FUN_005760f0 on the Event::Handler face, MasterWin::Destroy FUN_00591de0.
    UnregisterEvent(USER_CANCEL);
    UIPage::CMasterWin::Destroy();
    m_AccountID = nullptr;
    m_SelectServer = nullptr;
    m_Back = nullptr;
    m_Explain = nullptr;
    m_AccountBox = nullptr;
}

void CPageAccountSelect::Update()
{
    // LAB_00572cc0. A NaN m_SlideT still runs the slide-in.
    if (!(m_SlideT > 1.0) && m_Leaving == 0)
    {
        double dt = GetClientFrameTimeCapped();
        if (dt > 0.5)
            dt = 0.5;
        m_SlideT = dt * 1.5 + m_SlideT;

        if (m_SlideT < 0.0)
        {
            // Slot 42 property 6 on the buttons, slot 5 on the box.
            float const t = (float)m_SlideT;
            Vector backOffset = {t, 0.0f, 0.0f};
            Vector serverOffset = {(float)(-m_SlideT), 0.0f, 0.0f};
            Vector const lift = {0.0f, t, 0.0f};
            m_Back->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&backOffset), 0);
            m_SelectServer->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&serverOffset), 0);
            Vector boxPosition;
            Win3DVec3Add(&boxPosition, &m_BoxHome, &lift);
            m_AccountBox->SetPosition(&boxPosition);
        }
        else
        {
            Vector zeroOffset = {0.0f, 0.0f, 0.0f};
            m_Back->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
            m_SelectServer->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
            m_AccountBox->SetPosition(&m_BoxHome);
            m_Explain->ShowAndActivate();
            m_AccountID->ShowAndActivate();
            m_Back->SetSkipUpload(false);
            m_SelectServer->SetSkipUpload(false);
            m_AccountID->SetToolTipEnabled(true); // FUN_00579890(1)
            m_SelectServer->SetToolTipEnabled(true);
            m_Back->SetToolTipEnabled(true);
            m_SlideT = 2.0;
        }

        if (m_SlideT > -0.8 && m_SlideT < -0.1)
            PlayUISoundSlot(UI_SOUND_MOTION_SWISH); // FUN_00564570(0x1b)
    }

    // Leaving: the frame time is not capped here.
    if (m_Leaving != 0 && m_LeaveDirection != ACCOUNT_SELECT_LEAVE_NONE)
    {
        m_SlideT = m_SlideT - GetClientFrameTimeCapped() * 1.5;
        float const t = (float)m_SlideT;
        Vector backOffset = {t, 0.0f, 0.0f};
        Vector serverOffset = {(float)(-m_SlideT), 0.0f, 0.0f};
        m_Back->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&backOffset), 0);
        m_SelectServer->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&serverOffset), 0);
        Vector boxPosition = {m_BoxHome.x, t + m_BoxHome.y, m_BoxHome.z}; // FUN_00422b80
        m_AccountBox->SetPosition(&boxPosition);

        if (m_SlideT <= -0.9)
        {
            m_Back->HideAndDeactivate();
            m_Explain->HideAndDeactivate();
            m_SelectServer->HideAndDeactivate();
            m_AccountID->HideAndDeactivate();
            m_AccountBox->HideAndDeactivate();
            if (m_LeaveDirection == ACCOUNT_SELECT_LEAVE_SERVER_SELECT)
                m_Result = MENU_STATE_SERVER_SELECT;
            else if (m_LeaveDirection == ACCOUNT_SELECT_LEAVE_BACK)
                m_Result = MENU_STATE_MAIN_MENU;
            m_Leaving = 0;
        }
    }

    // Win3D's child walk (FUN_005a17b0 inlined).
    CWin3D::Update();
}

bool CPageAccountSelect::ProcessMessage(unsigned msg, unsigned a, unsigned /*B*/)
{
    // FUN_00573010.
    if (msg == WIN_MSG_COMMAND)
    {
        PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM); // FUN_005645c0(0)
        if (a == ACCOUNT_CMD_BACK)
        {
            BeginLeave(ACCOUNT_SELECT_LEAVE_BACK);
            return true;
        }
        if (a != ACCOUNT_CMD_SELECT_SERVER)
            return false;
        return SubmitTypedKey();
    }
    if (msg == WIN_MSG_ESCAPE)
    {
        BeginLeave(ACCOUNT_SELECT_LEAVE_BACK);
        return true;
    }
    if (msg == WIN_MSG_ENTER)
        return SubmitTypedKey();
    return false;
}

bool CPageAccountSelect::SubmitTypedKey()
{
    // Inlined at both of FUN_00573010's submit paths; retail's narrow buffer is _alloca'd.
    wchar_t typed[0x2a];
    m_AccountID->GetText(typed, 0x29); // FUN_0057c2c0
    for (wchar_t* ch = typed; *ch != 0; ++ch)
        *ch = (wchar_t)towlower(*ch);
    size_t const count = wcslen(typed) + 1;
    std::vector<char> narrow(count);
    wcstombs(narrow.data(), typed, count);
    if (!CPlayerAccount::SetTextKey(narrow.data()))
    {
        // The "invalid key" error, run modally; the page stays.
        NNErrorRunModal(IDS_ERR_ACCOUNT_ID_NOT_VALID, false, nullptr); // FUN_00473cb0
        m_LeaveDirection = ACCOUNT_SELECT_LEAVE_NONE;
        return true;
    }
    BeginLeave(ACCOUNT_SELECT_LEAVE_SERVER_SELECT);
    return true;
}

bool CPageAccountSelect::OnEvent(unsigned msgID)
{
    // LAB_005733b0 (this = the +0x80 face): event 0xf leaves back to the main menu; anything
    // else is FUN_0053f330 (false).
    if (msgID != USER_CANCEL)
        return UIPage::CMasterWin::OnEvent(msgID);
    BeginLeave(ACCOUNT_SELECT_LEAVE_BACK);
    return true;
}

void CPageAccountSelect::SetToolTipsEnabled(bool enabled)
{
    // FUN_00573370.
    m_AccountID->SetToolTipEnabled(enabled);
    m_SelectServer->SetToolTipEnabled(enabled);
    m_Back->SetToolTipEnabled(enabled);
}

void CPageAccountSelect::BeginLeave(AccountSelectLeave direction)
{
    m_Leaving = 1;
    m_SlideT = 0.0;
    m_Back->m_Interactive = 0;          // +0x498
    m_SelectServer->m_Interactive = 0;
    m_Back->SetSkipUpload(true);       // FUN_00579a90(1)
    m_SelectServer->SetSkipUpload(true);
    m_AccountID->HideAndDeactivate();
    m_Explain->HideAndDeactivate();
    PlayUISoundSlot(UI_SOUND_MOTION_SWISH);           // FUN_00564570(0x1b)
    SetToolTipsEnabled(false);       // FUN_00573370(0)
    m_LeaveDirection = direction;
}

CPageAccountSelect& GetPageAccountSelect()
{
    return g_PageAccountSelect;
}
