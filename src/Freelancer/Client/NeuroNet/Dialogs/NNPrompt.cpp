// The prompt box: building it for each mode, its blocking message loop and the button and text
// entry handling. See NNPrompt.h.
//
// Retail: freelancer.exe, class NN_Prompt.

#include "NNPrompt.h"

#include "Core/ClientState.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Core/FrameTimer.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Mouse.h"
#include "Network/LoginMgr.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DRenderables.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/Chat/ChatInit.h"        // ChatTextStyle
#include "Interface/Controls/NNButtonControl.h"
#include "Resources/StringIDs.h"

#include <wchar.h>
#include <windows.h>

CWinfactory<CNNPrompt> g_NNPromptFactory("NN_Prompt");

// Constants local to this file.
namespace
{
    char const g_PromptFrameMesh[] = "Interface\\NeuroNet\\errorexplanation.cmp";
    char const g_PromptExitMesh[] = "Interface\\NeuroNet\\Inventory\\X.3db";
    wchar_t const g_PromptEditSeed[] = L" ";

    // The text style of the text-entry prompt's question.
    constexpr unsigned short TEXT_STYLE_PROMPT_ENTRY = 0x5c12;
} // namespace

CNNPrompt::CNNPrompt()
    : m_Result(nullptr)
    , m_EditText(nullptr)
    , m_Mode(PROMPT_MODE_TEXT_ENTRY)
    , m_PromptText(nullptr)
    , m_PromptEdit(nullptr)
    , m_PromptExit(nullptr)
    , m_PromptNo(nullptr)
    , m_PromptYes(nullptr)
{
    g_ModalCaptureCount = g_ModalCaptureCount + 1;
}

// Retail: 0x00472a20
CNNPrompt::~CNNPrompt()
{
    g_ModalCaptureCount = g_ModalCaptureCount - 1;
    Win3DSetKeyFocus(nullptr);
}

// Retail: 0x00472ab0
bool CNNPrompt::Create(CWin3D* newParent, void* data)
{
    // CWin3D::Create runs first, with a null payload.
    if (!CWin3D::Create(newParent, nullptr))
        return false;

    MouseSetCursor("Arrow", false);

    NNPromptPayload const* const payload = static_cast<NNPromptPayload const*>(data);
    // The payload is not null-tested.
    m_Mode = payload->Mode;

    // (0, 0, -1.7), NN_Error's frame mesh and argument list.
    Vector const zero = {0.0f, 0.0f, 0.0f};
    Vector framePosition = {0.0f, 0.0f, -1.7f};
    CreateStaticControl("PromptFrame", g_PromptFrameMesh, &framePosition, nullptr, &zero, 0, 0, 0, 1,
                        1, 0, 1, 0, 0, 0, &zero);

    // 0.7 x 0.15 at {-0.35, 0.12, -1}.
    Vector textOffset = {-0.35f, 0.12f, -1.0f};
    m_PromptText = CreateRichTextWin("PromptText", 0.7f,
                                   0.15f, &textOffset, true);

    if (m_Mode == PROMPT_MODE_TEXT_ENTRY)
        m_PromptEdit = static_cast<CRichTextEditWin*>(
            WinFactoryCreate("PromptEdit", "RichTextEditWin", this, nullptr));
    else
        m_PromptEdit = nullptr;

    if (m_PromptEdit != nullptr)
    {
        // Offset {-0.3, -0.015, -1}.
        m_PromptEdit->SetNormSize(0.6f, 0.03f);
        Vector editOffset = {-0.3f, -0.015f, -1.0f};
        m_PromptEdit->SetAttachOffset(&editOffset);
        m_PromptEdit->SetDrawFrame(false);
        m_PromptEdit->SetPasswordMode(true);
        m_PromptEdit->SetFixedStyle(true);
        m_PromptEdit->SetIMEEnabled(false);

        // The original's clone-into-list idiom (the clone is cloned again and the first one
        // deleted), onto the fixed-style list.
        {
            CStyleNode const style(TEXT_STYLE_BODY);
            RdlAppendClone(m_PromptEdit->GetFixedStyle(), style);
        }

        // The prefix list.
        RdlClear(m_PromptEdit->GetPrefix());

        {
            CJustifyNode const justify(TEXT_JUSTIFY_CENTER);
            RdlAppendClone(m_PromptEdit->GetPrefix(), justify);
        }

        {
            CTextPtrNode const space(g_PromptEditSeed, -1);
            RdlAppendClone(m_PromptEdit->GetPrefix(), space);
        }

        m_PromptEdit->RebuildDisplay();
        m_PromptEdit->Activate();
    }

    // A non-zero YesToolTipIDs replaces the default OK / Yes tool tip.
    int yesToolTip = (m_Mode == PROMPT_MODE_TEXT_ENTRY) ? IDS_TIP_ACCEPT_PASSWORD : 0;
    if (payload->YesToolTipIDs != 0)
        yesToolTip = payload->YesToolTipIDs;
    int const noToolTip = payload->NoToolTipIDs;

    // The boxes, half extents {0.05, 0.017, 0}.
    Vector const buttonExtents = {0.05f, 0.017f, 0.0f};
    if (m_Mode == PROMPT_MODE_TEXT_ENTRY)
    {
        Vector okPosition = {0.0f, -0.065f, -1.0f};
        m_PromptYes = CreateRichTextWireButtonControl(
            "PromptOk", "ui_select_item", &okPosition, &buttonExtents, 0, 0, yesToolTip, IDS_OK, 0,
            0);
    }
    else if (m_Mode == PROMPT_MODE_YES_NO || m_Mode == PROMPT_MODE_CHOICE)
    {
        Vector yesPosition = {-0.07f, -0.065f, -1.0f};
        unsigned const yesCaption = (m_Mode == PROMPT_MODE_YES_NO) ? IDS_YES : 0u;
        m_PromptYes = CreateRichTextWireButtonControl(
            "PromptYes", "ui_select_item", &yesPosition, &buttonExtents, 0, 0, yesToolTip,
            yesCaption, 0, 0);

        Vector noPosition = {0.07f, -0.065f, -1.0f};
        unsigned const noCaption = (m_Mode == PROMPT_MODE_YES_NO) ? IDS_NO : 0u;
        m_PromptNo = CreateRichTextWireButtonControl(
            "PromptNo", "ui_select_item", &noPosition, &buttonExtents, 0, 0, noToolTip, noCaption,
            0, 0);
    }

    // (0.345, 0.105, -1), half extents (0.02, 0.02, 0).
    Vector exitPosition = {0.345f, 0.105f, -1.0f};
    Vector exitExtents = {0.02f, 0.02f, 0.0f};
    m_PromptExit = CreateButtonControl("PromptExit", g_PromptExitMesh, nullptr, "ui_select_item",
                                     nullptr, &exitPosition, nullptr, &exitExtents, 0, 0, 0, 0, 0,
                                     0, 0);

    DrawLayer = 0x6e;
    DrawSubLayer = 6;

    if (m_Mode == PROMPT_MODE_YES_NO)
    {
        RegisterEvent(USER_YES);
        RegisterEvent(USER_NO);
        RegisterEvent(USER_CANCEL);
    }
    else if (m_Mode == PROMPT_MODE_CHOICE)
    {
        RegisterEvent(USER_CANCEL);
    }

    Win3DSetKeyFocus(this);
    return true;
}

// Retail: 0x00488960
void CNNPrompt::Draw()
{
    Win3DFlushBeforeOverlayDraw();
    CWinControl::Draw();
}

void CNNPrompt::CopyEditText()
{
    // The copy every close path makes: *m_EditText becomes the edit's text.
    if (m_PromptEdit == nullptr || m_EditText == nullptr)
        return;
    wchar_t buffer[0x400];
    m_PromptEdit->GetText(buffer, 0x400);
    m_EditText->assign(buffer, wcslen(buffer));
}

void CNNPrompt::Close()
{
    ReleaseMouse();
    CWin3D::DeleteTree(this);
}

// Retail: 0x00473070
bool CNNPrompt::OnEvent(unsigned msgID)
{
    PromptAnswer answer = PROMPT_ANSWER_CANCEL;
    if (msgID == USER_YES)
        answer = PROMPT_ANSWER_YES;
    else if (msgID != USER_CANCEL && msgID != USER_NO)
        return false;

    CopyEditText();
    if (m_Result != nullptr)
        *m_Result = answer;
    Close();
    return true;
}

// Retail: 0x00473240
bool CNNPrompt::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    PromptAnswer answer = PROMPT_ANSWER_CANCEL;
    if (msg == WIN_MSG_ENTER)
        answer = PROMPT_ANSWER_YES;
    else if (msg != WIN_MSG_ESCAPE)
        return CWinControl::ProcessMessage(msg, a, b);

    CopyEditText();
    if (m_Result != nullptr)
        *m_Result = answer;
    Close();
    return true;
}

// Retail: 0x00473420
intptr_t CNNPrompt::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // Every path returns 0 and none reaches WinControl's switch.
    (void)b;
    if (msg == WIN_PROP_PLACE_AT_OFFSET)
    {
        float const* const offset3 = reinterpret_cast<float const*>(a);
        SetOffset(offset3[0], offset3[1], offset3[2]);
        SetPosition(&Placement.translation);
        return 0;
    }
    if (msg != WIN_NOTIFY_CLICK)
        return 0;

    if (a == reinterpret_cast<uintptr_t>(m_PromptExit))
    {
        CopyEditText();
        if (m_Result != nullptr)
            *m_Result = PROMPT_ANSWER_CANCEL;
        Close();
        return 0;
    }

    if (a == reinterpret_cast<uintptr_t>(m_PromptNo))
    {
        CopyEditText();
        if (m_Result != nullptr)
            *m_Result = (m_Mode == PROMPT_MODE_CHOICE) ? PROMPT_ANSWER_SECOND_CHOICE : PROMPT_ANSWER_CANCEL;
    }
    else if (a == reinterpret_cast<uintptr_t>(m_PromptYes))
    {
        // In a choice prompt Yes closes like the X box.
        CopyEditText();
        if (m_Mode == PROMPT_MODE_CHOICE)
        {
            if (m_Result != nullptr)
                *m_Result = PROMPT_ANSWER_FIRST_CHOICE;
            Close();
            return 0;
        }
        if (m_Result != nullptr)
            *m_Result = PROMPT_ANSWER_YES;
    }
    else
    {
        return 0;
    }

    // Close's steps.
    ReleaseMouse();
    CWin3D::DeleteTree(this);
    return 0;
}

// Retail: 0x00473770
void CNNPrompt::SetPromptIDs(unsigned ids, unsigned short styleID)
{
    if (m_PromptText == nullptr || ids == 0)
        return;

    RenderDisplayList text;
    CStyleNode style(styleID);
    RdlAppendNode(text, style.Clone());

    // No trailing-paragraph trim.
    if (LoadIDsIntoRdl(ids, text))
    {
        m_PromptText->ClearContent();
        m_PromptText->AppendContent(text);
    }
}

// Retail: 0x004738e0
void CNNPrompt::SetPromptRdl(RenderDisplayList const* text, unsigned short styleID)
{
    // text is not null-tested.
    if (m_PromptText == nullptr)
        return;
    m_PromptText->ClearContent();
    CStyleNode style(styleID);
    m_PromptText->AppendNode(style);
    m_PromptText->AppendContent(*text);
}

// Retail: 0x00473970
void CNNPrompt::SetButtonRdl(int which, RenderDisplayList const* caption)
{
    // Neither the box nor its caption window is null-tested.
    CRichTextWireButtonControl* button = nullptr;
    if (which == 0)
        button = m_PromptYes;
    else if (which == 1)
        button = m_PromptNo;
    else
        return;

    CRichTextWin* const captionWin = *button->GetTextWinRef();
    captionWin->ClearContent();
    CStyleNode style(TEXT_STYLE_BUTTON);
    captionWin->AppendNode(style);
    CJustifyNode justify(TEXT_JUSTIFY_CENTER);
    captionWin->AppendNode(justify);
    captionWin->AppendContent(*caption);
}

// Helpers local to this file.
namespace
{
    // The head the three entry points share. A prompt that is already up is reused as it is;
    // the payload then goes nowhere.
    CNNPrompt* RaisePrompt(NNPromptPayload* payload)
    {
        CWin3D* found = Win3DFindByClassName("NN_Prompt");
        if (found == nullptr)
            found = WinFactoryCreate("NN_Prompt", "NN_Prompt", nullptr, payload);
        return static_cast<CNNPrompt*>(found);
    }

    void CentrePrompt(CNNPrompt* dialog)
    {
        Vector const zero = {0.0f, 0.0f, 0.0f};
        dialog->SetProperty(WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(&zero), 0);
    }

    // The modal pump the three entry points share.
    bool PumpWhilePromptUp(bool updateServer)
    {
        int exitCode = 0;
        if (Win3DFindByClassName("NN_Prompt") == nullptr)
            return true;
        do
        {
            Sleep(10);
            UpdateClientTiming();
            if (!PumpMessages(&exitCode))
                return false;
            if (updateServer)
                g_Server->Update(); // no null test
            else
                WaitForClientRunPermission();
            double const delta = GetClientFrameTimeCapped();
            Win3DUpdateAll(delta);
            CallClientStateUpdateSlot((float)delta);
            if (!updateServer)
                GiveServerRunPermission();
        } while (Win3DFindByClassName("NN_Prompt") != nullptr);
        return true;
    }
} // namespace

// Retail: 0x00473f70
bool CNNPrompt::RunTextEntry(unsigned ids, std::wstring* text, bool updateServer,
                             int okToolTipIDs)
{
    NNPromptPayload payload = {okToolTipIDs, 0, PROMPT_MODE_TEXT_ENTRY};
    CNNPrompt* const dialog = RaisePrompt(&payload);
    PromptAnswer result = PROMPT_ANSWER_CANCEL;
    if (dialog != nullptr)
    {
        CentrePrompt(dialog);
        dialog->SetPromptIDs(ids, TEXT_STYLE_PROMPT_ENTRY);
        // Text is not null-tested.
        wchar_t const* const seed = text->c_str();
        if (dialog->GetPromptEdit() != nullptr)
            dialog->GetPromptEdit()->SetText(seed, nullptr);
        dialog->SetEditText(text);
        dialog->SetResult(&result);
        dialog->CaptureMouse();
    }

    if (!PumpWhilePromptUp(updateServer))
        return false;
    return result == PROMPT_ANSWER_YES;
}

// Retail: 0x004740f0
bool CNNPrompt::RunYesNo(unsigned ids, unsigned short styleID, bool updateServer,
                         int yesToolTipIDs, int noToolTipIDs)
{
    NNPromptPayload payload = {yesToolTipIDs, noToolTipIDs, PROMPT_MODE_YES_NO};
    CNNPrompt* const dialog = RaisePrompt(&payload);
    PromptAnswer result = PROMPT_ANSWER_CANCEL;
    if (dialog != nullptr)
    {
        CentrePrompt(dialog);
        dialog->SetPromptIDs(ids, styleID);
        dialog->SetResult(&result);
        dialog->CaptureMouse();
    }

    if (!PumpWhilePromptUp(updateServer))
        return false;
    return result == PROMPT_ANSWER_YES;
}

// Retail: 0x00474260
bool CNNPrompt::RunChoice(RenderDisplayList const* text, unsigned short styleID,
                          RenderDisplayList const* yesCaption, RenderDisplayList const* noCaption,
                          int* outChoice, bool updateServer)
{
    NNPromptPayload payload = {0, 0, PROMPT_MODE_CHOICE};
    CNNPrompt* const dialog = RaisePrompt(&payload);
    PromptAnswer result = PROMPT_ANSWER_CANCEL;
    if (dialog != nullptr)
    {
        CentrePrompt(dialog);
        dialog->SetPromptRdl(text, styleID);
        dialog->SetResult(&result);
        dialog->SetButtonRdl(0, yesCaption);
        dialog->SetButtonRdl(1, noCaption);
        dialog->CaptureMouse();
    }

    if (!PumpWhilePromptUp(updateServer))
        return false;

    if (result == PROMPT_ANSWER_CANCEL)
        return false;
    if (result == PROMPT_ANSWER_FIRST_CHOICE)
    {
        *outChoice = 0;
        return true;
    }
    if (result == PROMPT_ANSWER_SECOND_CHOICE)
        *outChoice = 1;
    return true;
}
