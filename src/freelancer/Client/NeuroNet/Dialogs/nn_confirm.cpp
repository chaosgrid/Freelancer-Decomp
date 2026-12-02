// The confirmation box: building its frame, text and Yes / No buttons, and posting the answer to
// the parent. See nn_confirm.h.
//
// Retail: freelancer.exe, Client\nn\NN_LoadSave.cpp, class NN_Confirm.

#include "NeuroNet/Dialogs/nn_confirm.h"

#include "Common/Fonts/font_string.h"        // FontString (+0x28 m_LayoutGen, +0x30 m_MultiLine)
#include "Common/Fonts/ids_strings.h"        // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "NeuroNet/nn_modal.h"           // NNFloatBits
#include "NeuroNet/Controls/nn_static_control.h"
#include "NeuroNet/Controls/nn_text_control.h"
#include "Interface/win3d.h"
#include "Interface/win3d_renderables.h"  // Win3DFlushBeforeOverlayDraw (FUN_0045a9f0)
#include "Interface/win_factory.h"
#include "Interface/wire_controls.h"

#include "dacom.h"              // FDUMP
#include "string_ids.h"

#include <stdio.h>
#include <wchar.h>

// Retail DAT_00671ee8 -- WINFACTORY<NN_Confirm> static (LAB_004882d0 -> FUN_00488db0; Create
// FUN_00488e20; atexit LAB_004882f0 -> FUN_00579380).
CWinfactory<CNNConfirm> g_NNConfirmFactory("NN_Confirm");

namespace
{
    char const g_ConfirmFrameMesh[] = "Interface\\NeuroNet\\Options\\alt-f4window.cmp"; // 005d04a8
    char const g_NNLoadSaveCpp[] = "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_LoadSave.cpp"; // 005d1e40
}

CNNConfirm::CNNConfirm()
    : m_Frame(nullptr)
    , m_Text(nullptr)
    , m_YesBox(nullptr)
    , m_NoBox(nullptr)
    , m_YesText(nullptr)
    , m_NoText(nullptr)
{
    // Inlined in FUN_00488e20; Create writes every field before anything reads it (the port
    // zeroes them above).
}

CNNConfirm::~CNNConfirm()
{
    // FUN_00488320. No FUN_00577c30 here -- Create pushed no input focus.
    g_ModalCaptureCount = g_ModalCaptureCount - 1;
    Win3DSetKeyFocus(nullptr);
}

bool CNNConfirm::Create(CWin3D* newParent, void* data)
{
    // FUN_004883b0.
    NNConfirmPayload const* const payload = static_cast<NNConfirmPayload const*>(data);
    wchar_t const* const question = payload->text;

    // FUN_00423b30: the frame position, component-wise sum.
    float const base[3] = {NNFloatBits(0xbc9374bc), 0.0f, -1.0f};
    float const delta[3] = {NNFloatBits(0x3ca3d70a), NNFloatBits(0x3c75c28f), 0.0f};
    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector const framePosition = {base[0] + delta[0], base[1] + delta[1], base[2] + delta[2]};
    m_Frame = CreateStaticControl("Confirm_deleteBox", g_ConfirmFrameMesh, &framePosition, nullptr,
                                &zero, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &zero);

    float const ROW_OFFSET_Y = NNFloatBits(0x3d4ccccd);  // DAT_005cb88c 0.05
    float const TEXT_OFFSET_X = NNFloatBits(0x3ccccccd); // DAT_005d15b4 0.025
    float const YES_OFFSET_X = NNFloatBits(0x3dae147b);  // DAT_005d1f84 0.085
    float const NO_OFFSET_X = NNFloatBits(0x3e051eb8);   // DAT_005d0434 0.13

    Vector const textPosition = {base[0] + TEXT_OFFSET_X, base[1] + ROW_OFFSET_Y, base[2]};
    m_Text = CreateTextControl("Confirm_delTxt", payload->style, &textPosition, nullptr,
                             NNFloatBits(0x3ecccccd), NNFloatBits(0x3df5c28f), 1.0f, IDS_ACCEPT, 1, 0,
                             0);

    // The text's Font::String goes multi-line (re-laid out) unless it already is. No null test
    // on the text.
    FontString* const font = m_Text->GetFontString();
    if (font->m_MultiLine != 1)
    {
        font->m_MultiLine = 1;
        font->m_LayoutGen = 0;
    }
    m_Text->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(question), 0);

    Vector const buttonExtents = {NNFloatBits(0x3db851ec), NNFloatBits(0x3cac0831), 0.0f};
    Vector const yesPosition = {base[0] - YES_OFFSET_X, base[1] - ROW_OFFSET_Y, base[2]};
    m_YesBox = CreateWireButtonControl("Confirm_delBtnYes", nullptr, &yesPosition, &buttonExtents, 0,
                                     0, 0, 0, 0);

    Vector const noPosition = {base[0] + NO_OFFSET_X, base[1] - ROW_OFFSET_Y, base[2]};
    m_NoBox = CreateWireButtonControl("Confirm_delBtnNo", nullptr, &noPosition, &buttonExtents, 0, 0,
                                    0, 0, 0);

    // The captions on the boxes' positions.
    m_YesText = CreateTextControl("Confirm_delBtnYesText", "ButtonText", &yesPosition, nullptr,
                                NNFloatBits(0x3e8a3d71), NNFloatBits(0x3cf5c28f), 1.0f, IDS_YES, 1,
                                0, 0);
    m_NoText = CreateTextControl("Confirm_delBtnNoText", "ButtonText", &noPosition, nullptr,
                               NNFloatBits(0x3e8a3d71), NNFloatBits(0x3cf5c28f), 1.0f, IDS_NO, 1, 0,
                               0);

    m_DrawLayer = 0x6e;
    m_DrawSubLayer = 7;
    RegisterEvent(USER_YES);
    RegisterEvent(USER_NO);
    RegisterEvent(USER_CANCEL);
    RegisterEvent(USER_ENTER);
    Win3DSetKeyFocus(this);                        // FUN_0059d8c0
    g_ModalCaptureCount = g_ModalCaptureCount + 1; // DAT_0067dccc

    return CWin3D::Create(newParent, data); // FUN_004b5060
}

void CNNConfirm::Answer(unsigned yes)
{
    if (parent != nullptr)
        parent->ProcessMessage(WIN_MSG_CONFIRM_ANSWER, yes, 0);
    ReleaseMouse();
    CWin3D* child = childHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->nextSibling;
        Win3DDeleteTree(child);
        child = next;
    }
    Destroy();
    delete this;
}

void CNNConfirm::Draw()
{
    // FUN_00488960.
    Win3DFlushBeforeOverlayDraw(); // FUN_0045a9f0
    CWinControl::Draw();            // FUN_005a0760
}

bool CNNConfirm::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // LAB_004887d0: 0xf003 / 0xf004 go on to slot 42 with A and B; always false.
    if (msg == WIN_MSG_ESCAPE || msg == WIN_MSG_ENTER)
        SetProperty((int)msg, a, b);
    return false;
}

intptr_t CNNConfirm::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_00488800. Every path returns 0; nothing reaches WinControl's switch.
    (void)b;
    if (msg == WIN_NOTIFY_CLICK)
    {
        if (a == reinterpret_cast<uintptr_t>(m_YesBox))
        {
            Answer(1);
            return 0;
        }
        if (a == reinterpret_cast<uintptr_t>(m_NoBox))
        {
            Answer(0);
            return 0;
        }
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_NNLoadSaveCpp, 0x5af,
              "Invalid button in confirmation dialog\n");
        return 0;
    }
    if (msg == WIN_PROP_PLACE_AT_OFFSET)
    {
        float const* const offset3 = reinterpret_cast<float const*>(a);
        SetOffset(offset3[0], offset3[1], offset3[2]);
        SetPosition(&m_Position);
        return 0;
    }
    if (msg == WIN_MSG_ESCAPE)
    {
        // The Event::Handler face's slot 0 with 0xf -- "no".
        OnEvent(0xf);
        return 0;
    }
    return 0;
}

bool CNNConfirm::OnEvent(unsigned msgID)
{
    // LAB_00488700.
    switch (msgID)
    {
    case USER_CANCEL:
    case USER_NO:
        Answer(0);
        return true;
    case USER_ENTER:
    case USER_YES:
        Answer(1);
        return true;
    default:
        return false;
    }
}

namespace
{
    // The tail FUN_004889e0 and FUN_00488a80 share.
    CWin3D* RaiseConfirm(CWin3D* parent, NNConfirmPayload* payload)
    {
        if (Win3DFindByClassName("NN_Confirm") != nullptr) // FUN_0059d9c0
            return nullptr;
        CWin3D* const created = WinFactoryCreate("NN_Confirm", "NN_Confirm", parent, payload);
        if (created == nullptr)
            return nullptr;
        CNNConfirm* const dialog = static_cast<CNNConfirm*>(created);
        Vector const zero = {0.0f, 0.0f, 0.0f};
        dialog->SetProperty(WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(&zero), 0);
        dialog->CaptureMouse(); // slot 32
        return created;
    }
}

CWin3D* NNConfirmOpen(CWin3D* parent, wchar_t const* text, char const* style)
{
    // FUN_004889e0.
    NNConfirmPayload payload;
    payload.text = text;
    payload.style = style;
    if (style == nullptr)
        payload.style = "ConfirmText"; // 005d2254
    return RaiseConfirm(parent, &payload);
}

void NNConfirmOpenFormatted(CWin3D* parent, wchar_t const* name, char const* style)
{
    // FUN_00488a80.
    wchar_t format[0x400];
    wchar_t formatted[0x400];
    GetIDsStringWWithRawFallback(IDS_CONFIRM_DELETE_FORMAT, format, 0x400); // FUN_004347e0
    swprintf(formatted, 0x400, format, name);

    // A null Style becomes "ConfirmPlayerText" (DAT_00611aec); retail's following
    // "null -> ConfirmText" test can no longer hold.
    NNConfirmPayload payload;
    payload.text = formatted;
    payload.style = style;
    if (payload.style == nullptr)
        payload.style = "ConfirmPlayerText";
    RaiseConfirm(parent, &payload);
}
