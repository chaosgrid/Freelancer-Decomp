// The prompt box: building it for each mode, its blocking message loop and the button and text
// entry handling. See NNPrompt.h.
//
// Retail: freelancer.exe, class NN_Prompt.

#include "NNPrompt.h"

#include "Core/ClientState.h"       // CallClientStateUpdateSlot (DAT_0067ecac vftable[14])
#include "Common/CmnMisc.h"        // WaitForClientRunPermission / GiveServerRunPermission
#include "Server/Pub.h"
#include "Server/IServer.h"  // IServer
#include "Core/FrameTimer.h"         // PumpMessages, UpdateClientTiming, GetClientFrameTimeCapped
#include "Common/Fonts/IDsRdl.h"            // LoadIDsIntoRdl (FUN_0057da40), RdlAppendNode
#include "Common/Mouse.h"      // MouseSetCursor (FUN_0041dde0)
#include "Network/LoginMgr.h"          // g_Server (DAT_0067ecd0)
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DRenderables.h"  // Win3DFlushBeforeOverlayDraw (FUN_0045a9f0)
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/Chat/ChatInit.h"        // ChatTextStyle
#include "Interface/Controls/NNButtonControl.h"
#include "Resources/StringIDs.h"

#include <wchar.h>
#include <windows.h>

// Retail DAT_0066db44 -- WINFACTORY<NN_Prompt> static (LAB_004729d0 -> FUN_004749c0; Create
// FUN_00474a30; atexit LAB_004729f0 -> FUN_00579380).
CWinfactory<CNNPrompt> g_NNPromptFactory("NN_Prompt");

// Constants local to this file.
namespace
{
    char const g_PromptFrameMesh[] = "Interface\\NeuroNet\\errorexplanation.cmp";
    char const g_PromptExitMesh[] = "Interface\\NeuroNet\\Inventory\\X.3db"; // 005cf1f4
    wchar_t const g_PromptEditSeed[] = L" ";                                  // DAT_005d0514
} // namespace

CNNPrompt::CNNPrompt()
    : m_Byte330(0)
    , m_Byte331(0)
    , m_Result(nullptr)
    , m_EditText(nullptr)
    , m_Mode(PROMPT_MODE_TEXT_ENTRY)
    , m_PromptText(nullptr)
    , m_PromptEdit(nullptr)
    , m_PromptExit(nullptr)
    , m_PromptNo(nullptr)
    , m_PromptYes(nullptr)
{
    // Inlined into FUN_00474a30 (0x00474a68). Retail does not write +0x330; the port zeroes it.
    g_ModalCaptureCount = g_ModalCaptureCount + 1;
}

CNNPrompt::~CNNPrompt()
{
    // FUN_00472a20.
    g_ModalCaptureCount = g_ModalCaptureCount - 1;
    Win3DSetKeyFocus(nullptr);
}

bool CNNPrompt::Create(CWin3D* newParent, void* data)
{
    // FUN_00472ab0 (RET 8). Win3D's Create runs first, with a null payload.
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
        m_PromptEdit->SetPasswordMode(true);   // FUN_0057be00(1)
        m_PromptEdit->SetFixedStyle(true);     // FUN_0057bdd0(1)
        m_PromptEdit->SetIMEEnabled(false);    // FUN_0057be30(0)

        // Retail's clone-into-list idiom (FUN_0046c800 clones again; the first clone is
        // deleted), onto the +0x4fc fixed-style list.
        {
            CStyleNode const style(TEXT_STYLE_BODY);
            RdlAppendClone(m_PromptEdit->GetFixedStyle(), style);
        }

        // The +0x4dc prefix list.
        RdlClear(m_PromptEdit->GetPrefix());

        {
            CJustifyNode const justify(TEXT_JUSTIFY_CENTER);
            RdlAppendClone(m_PromptEdit->GetPrefix(), justify);
        }

        {
            CTextPtrNode const space(g_PromptEditSeed, -1);
            RdlAppendClone(m_PromptEdit->GetPrefix(), space);
        }

        m_PromptEdit->RebuildDisplay();        // FUN_0057d330
        m_PromptEdit->Activate();              // FUN_0057c750
    }

    // A non-zero payload[0] replaces the default OK / Yes tool tip.
    int yesToolTip = (m_Mode == PROMPT_MODE_TEXT_ENTRY) ? 0xd48 : 0;
    if (payload->YesToolTipIDs != 0)
        yesToolTip = payload->YesToolTipIDs;
    int const noToolTip = payload->NoToolTipIDs;

    // The boxes (FUN_005a1950), half extents {0.05, 0.017, 0}.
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
        unsigned const yesCaption = (m_Mode == PROMPT_MODE_YES_NO) ? 0x4dcu : 0u;
        m_PromptYes = CreateRichTextWireButtonControl(
            "PromptYes", "ui_select_item", &yesPosition, &buttonExtents, 0, 0, yesToolTip,
            yesCaption, 0, 0);

        Vector noPosition = {0.07f, -0.065f, -1.0f};
        unsigned const noCaption = (m_Mode == PROMPT_MODE_YES_NO) ? 0x4ddu : 0u;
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

void CNNPrompt::Draw()
{
    // FUN_00488960.
    Win3DFlushBeforeOverlayDraw(); // FUN_0045a9f0
    CWinControl::Draw();            // tail call FUN_005a0760
}

void CNNPrompt::CopyEditText()
{
    // Port-only helper for the copy retail inlines at six sites (e.g. 0x004730a4), in three
    // spellings that all make *m_EditText the buffer.
    if (m_PromptEdit == nullptr || m_EditText == nullptr)
        return;
    wchar_t buffer[0x400];
    m_PromptEdit->GetText(buffer, 0x400);
    m_EditText->assign(buffer, wcslen(buffer));
}

void CNNPrompt::Close()
{
    ReleaseMouse(); // slot 33 (+0x84)
    CWin3D::DeleteTree(this); // FUN_0043d2a0, inlined in retail
}

bool CNNPrompt::OnEvent(unsigned msgID)
{
    // LAB_00473070 (RET 4).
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

bool CNNPrompt::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // LAB_00473240 (RET 0xc).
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

intptr_t CNNPrompt::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_00473420 (RET 0xc): every path returns 0 and none reaches WinControl's switch.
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

    // Close's steps; here retail calls FUN_0043d2a0(this) rather than inlining it.
    ReleaseMouse();
    CWin3D::DeleteTree(this);
    return 0;
}

void CNNPrompt::SetPromptIDs(unsigned ids, unsigned short styleID)
{
    // FUN_00473770 (RET 8).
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

void CNNPrompt::SetPromptRdl(RenderDisplayList const* text, unsigned short styleID)
{
    // FUN_004738e0 (RET 8). Text is not null-tested.
    if (m_PromptText == nullptr)
        return;
    m_PromptText->ClearContent();      // FUN_0057b370
    CStyleNode style(styleID);
    m_PromptText->AppendNode(style);   // FUN_0057b470
    m_PromptText->AppendContent(*text); // FUN_0057b3e0
}

void CNNPrompt::SetButtonRdl(int which, RenderDisplayList const* caption)
{
    // FUN_00473970 (RET 8). Neither the box nor its caption window (*(box + 0x394)) is
    // null-tested.
    CRichTextWireButtonControl* button = nullptr;
    if (which == 0)
        button = m_PromptYes;
    else if (which == 1)
        button = m_PromptNo;
    else
        return;

    CRichTextWin* const captionWin = *button->GetTextWinRef();
    captionWin->ClearContent();                   // FUN_0057b370
    CStyleNode style(TEXT_STYLE_BUTTON);
    captionWin->AppendNode(style);                // FUN_0057b470
    CJustifyNode justify(TEXT_JUSTIFY_CENTER);       // JustifyNode(1)
    captionWin->AppendNode(justify);              // FUN_0057b470
    captionWin->AppendContent(*caption);          // FUN_0057b3e0
}

// Helpers local to this file.
namespace
{
    // Port-only helper for the head the three entry points inline (e.g. 0x00473f7c). A prompt
    // that is already up is reused as it is; the payload then goes nowhere.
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

    // Port-only helper for the modal pump the three entry points inline (e.g. 0x00474034).
    bool PumpWhilePromptUp(bool updateServer)
    {
        int exitCode = 0;
        if (Win3DFindByClassName("NN_Prompt") == nullptr)
            return true;
        do
        {
            Sleep(10);
            UpdateClientTiming(); // FUN_005b2360
            if (!PumpMessages(&exitCode))
                return false;
            if (updateServer)
                g_Server->Update(); // +0x2c, no null test
            else
                WaitForClientRunPermission();
            double const delta = GetClientFrameTimeCapped(); // FUN_0042d680
            Win3DUpdateAll(delta);                           // FUN_0059e080
            CallClientStateUpdateSlot((float)delta);
            if (!updateServer)
                GiveServerRunPermission();
        } while (Win3DFindByClassName("NN_Prompt") != nullptr);
        return true;
    }
} // namespace

bool CNNPrompt::RunTextEntry(unsigned ids, std::wstring* text, bool updateServer,
                             int okToolTipIDs)
{
    // FUN_00473f70.
    NNPromptPayload payload = {okToolTipIDs, 0, PROMPT_MODE_TEXT_ENTRY};
    CNNPrompt* const dialog = RaisePrompt(&payload);
    PromptAnswer result = PROMPT_ANSWER_CANCEL;
    if (dialog != nullptr)
    {
        CentrePrompt(dialog);
        dialog->SetPromptIDs(ids, 0x5c12); // FUN_00473770
        // Text is not null-tested.
        wchar_t const* const seed = text->c_str();
        if (dialog->GetPromptEdit() != nullptr)
            dialog->GetPromptEdit()->SetText(seed, nullptr);
        dialog->SetEditText(text);
        dialog->SetResult(&result);
        dialog->CaptureMouse(); // slot 32
    }

    if (!PumpWhilePromptUp(updateServer))
        return false;
    return result == PROMPT_ANSWER_YES;
}

bool CNNPrompt::RunYesNo(unsigned ids, unsigned short styleID, bool updateServer,
                         int yesToolTipIDs, int noToolTipIDs)
{
    // FUN_004740f0.
    NNPromptPayload payload = {yesToolTipIDs, noToolTipIDs, PROMPT_MODE_YES_NO};
    CNNPrompt* const dialog = RaisePrompt(&payload);
    PromptAnswer result = PROMPT_ANSWER_CANCEL;
    if (dialog != nullptr)
    {
        CentrePrompt(dialog);
        dialog->SetPromptIDs(ids, styleID); // FUN_00473770
        dialog->SetResult(&result);
        dialog->CaptureMouse();
    }

    if (!PumpWhilePromptUp(updateServer))
        return false;
    return result == PROMPT_ANSWER_YES;
}

bool CNNPrompt::RunChoice(RenderDisplayList const* text, unsigned short styleID,
                          RenderDisplayList const* yesCaption, RenderDisplayList const* noCaption,
                          int* outChoice, bool updateServer)
{
    // FUN_00474260.
    NNPromptPayload payload = {0, 0, PROMPT_MODE_CHOICE};
    CNNPrompt* const dialog = RaisePrompt(&payload);
    PromptAnswer result = PROMPT_ANSWER_CANCEL;
    if (dialog != nullptr)
    {
        CentrePrompt(dialog);
        dialog->SetPromptRdl(text, styleID);     // FUN_004738e0
        dialog->SetResult(&result);
        dialog->SetButtonRdl(0, yesCaption);     // FUN_00473970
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
