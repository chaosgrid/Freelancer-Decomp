// The offer box: building its text and buttons and posting the answer to the owner. See
// NNOfferDialog.h.
//
// Retail: freelancer.exe, class NN_OfferDialog.

#include "NNOfferDialog.h"

#include "Common/Fonts/IDsRdl.h"         // RdlAppendNode, AppendTextMaybeXMLRdl (FUN_0057e2c0)
#include "NeuroNet/Missions/KnowledgeMap.h"   // KnowledgeMapRevealFmtStr (FUN_00459950)
#include "Common/MiscUtil.h"
#include "NeuroNet/NNModal.h"        // g_NNScreenUp (DAT_0067dcc8)
#include "Interface/Controls/TextScratch.h" // g_NNTextScratchB (DAT_0066fc60), g_NNTextScratchCapacity
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/Chat/ChatInit.h"        // ChatTextStyle
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNTextControl.h"

#include "Resources/StringIDs.h"

#include <stdint.h>
#include <wchar.h>

// Retail DAT_00672108 -- WINFACTORY<NN_OfferDialog> static (LAB_004a60f0 -> FUN_004a6960; Create
// FUN_004a69d0; atexit LAB_004a6110 -> FUN_00579380).
CWinfactory<CNNOfferDialog> g_NNOfferDialogFactory("NN_OfferDialog");

// Constants local to this file.
namespace
{
    char const g_OfferDialogBackgroundMesh[] =
        "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp";            // 0x005ce994
    char const g_OfferDialogCloseMesh[] = "Interface\\TextOffer\\x.3db";   // 0x005d4584
    char const g_OfferDialogSelectSound[] = "ui_select_item";              // 0x005ced30
} // namespace

CNNOfferDialog::CNNOfferDialog()
    : m_Callback(nullptr)
    , m_Context(nullptr)
    , m_SingleButton(0)
    , m_AcceptButton(nullptr)
    , m_AcceptText(nullptr)
    , m_CloseButton(nullptr)
    , m_Title(nullptr)
    , m_OfferText(nullptr)
    , Field_0x350(0)
    , m_DeclineButton(nullptr)
    , m_DeclineText(nullptr)
    , m_Close2Button(nullptr)
    , m_CloseText(nullptr)
{
    // Inlined into FUN_004a69d0 (0x004a6a09). Retail leaves the other members to Create / Open,
    // which write them before anything reads them; the port zeroes them here.
    g_NNScreenUp = true;
}

CNNOfferDialog::~CNNOfferDialog()
{
    // FUN_004a6140.
    g_NNScreenUp = false;
}

bool CNNOfferDialog::Create(CWin3D* newParent, void* data)
{
    // FUN_004a61b0 (RET 8). NewParent is not read: Win3D::Create gets the window's own +0x04.
    (void)newParent;
    Vector const zero = {0.0f, 0.0f, 0.0f};

    CreateStaticControl("OfferDialogBackground", g_OfferDialogBackgroundMesh, &zero, nullptr, &zero,
                        0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero);

    // {-0.418, 0.253, 0}, 0.839 x 0.06, 1.2.
    Vector const titlePosition = {-0.418f, 0.253f, 0.0f};
    m_Title = CreateTextControl("OfferDialogTitle", "PageHeader", &titlePosition, nullptr,
                              0.839f, 0.06f,
                              1.2f, IDS_NEURAL_NET_PROPERTIES, FONT_ALIGN_CENTER, 0, 1);

    // 0.785 x 0.34 at {-0.4, 0.181, 0}.
    Vector const textOffset = {-0.4f, 0.181f, 0.0f};
    m_OfferText = CreateRichTextWin("OfferDialogOfferText", 0.785f,
                                  0.34f, &textOffset, true);

    // {-0.142, -0.21, 0}, half extents {0.09, 0.026, 0}.
    Vector const buttonExtents = {0.09f, 0.026f, 0.0f};
    Vector const acceptPosition = {-0.142f, -0.21f, 0.0f};
    m_AcceptButton = CreateWireButtonControl("OfferDialogAcceptButton", g_OfferDialogSelectSound,
                                           &acceptPosition, &buttonExtents, 0, 0, IDS_TIP_OFFER_ACCEPT, 0, 0);

    // {0.397, 0.231, 0}, half extents {0.018, 0.018, 0}.
    Vector const closePosition = {0.397f, 0.231f, 0.0f};
    Vector const closeExtents = {0.018f, 0.018f, 0.0f};
    m_CloseButton = CreateButtonControl("OfferDialogCloseButton", g_OfferDialogCloseMesh, nullptr,
                                      g_OfferDialogSelectSound, nullptr, &closePosition, nullptr,
                                      &closeExtents, 0, 0, 0, 0, IDS_TIP_CLOSE, 0, 0);

    // {0.13, -0.21, 0}
    Vector const declinePosition = {0.13f, -0.21f, 0.0f};
    m_DeclineButton = CreateWireButtonControl("OfferDialogDeclineButton", g_OfferDialogSelectSound,
                                            &declinePosition, &buttonExtents, 0, 0, IDS_TIP_OFFER_DECLINE, 0, 0);

    // {-0.23, -0.188, 0}, 0.172 x 0.06, 1.5.
    Vector const acceptTextPosition = {-0.23f, -0.188f, 0.0f};
    m_AcceptText = CreateTextControl("OfferDialogAcceptText", "ButtonText", &acceptTextPosition,
                                   nullptr, 0.172f, 0.06f,
                                   1.5f, IDS_ACCEPT, FONT_ALIGN_CENTER, 0, 1);

    // {0.041, -0.188, 0}, 0.177 x 0.06.
    Vector const declineTextPosition = {0.041f, -0.188f,
                                        0.0f};
    m_DeclineText = CreateTextControl("OfferDialogDeclineText", "ButtonText", &declineTextPosition,
                                    nullptr, 0.177f, 0.06f,
                                    1.5f, IDS_DECLINE, FONT_ALIGN_CENTER, 0, 1);

    Vector const close2Position = {0.0f, -0.21f, 0.0f};
    m_Close2Button = CreateWireButtonControl("OfferDialogClose2Button", g_OfferDialogSelectSound,
                                           &close2Position, &buttonExtents, 0, 0, IDS_TIP_CLOSE_THE_WINDOW, 0, 0);

    // {-0.09, -0.19, 0}, 0.179 x 0.06.
    Vector const closeTextPosition = {-0.09f, -0.19f, 0.0f};
    m_CloseText = CreateTextControl("OfferDialogCloseText", "ButtonText", &closeTextPosition,
                                  nullptr, 0.179f, 0.06f,
                                  1.5f, IDS_CLOSE, FONT_ALIGN_CENTER, 0, 1);

    // {0, 0, -1.288}
    Vector const windowPosition = {0.0f, 0.0f, -1.288f};
    SetPosition(&windowPosition);

    RegisterEvent(USER_CANCEL);

    // FUN_004b5060 with the window's own +0x04 parent.
    return CWin3D::Create(m_Parent, data);
}

intptr_t CNNOfferDialog::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_004a6590 (RET 0xc). Nothing reaches WinControl's switch.
    (void)b;
    if (msg != WIN_NOTIFY_CLICK)
        return 0;
    if (a == reinterpret_cast<uintptr_t>(m_CloseButton) ||
        a == reinterpret_cast<uintptr_t>(m_DeclineButton) ||
        a == reinterpret_cast<uintptr_t>(m_Close2Button))
    {
        if (m_Callback != nullptr)
            m_Callback(m_Context, 1);
        return 1;
    }
    if (a != reinterpret_cast<uintptr_t>(m_AcceptButton))
        return 0;
    if (m_Callback != nullptr)
        m_Callback(m_Context, 0);
    return 1;
}

bool CNNOfferDialog::OnEvent(unsigned msgID)
{
    // LAB_004a6600 (RET 4).
    if (msgID != USER_CANCEL)
        return false;
    if (m_SingleButton != 0)
        return false;
    if (m_Callback != nullptr)
        m_Callback(m_Context, 1);
    return true;
}

void CNNOfferDialog::Open(OfferDialogType type, FmtStr const* text, bool inSingleButton,
                         NNOfferDialogCallback inCallback, void* inContext)
{
    // FUN_004a6630 (thiscall, RET 0x14).
    // Every offer type but 1 marks the text's places known.
    if (type != 1)
        KnowledgeMapRevealFmtStr(text);
    m_Context = inContext;
    m_Callback = inCallback;

    // Retail's clone-into-list idiom: the list takes a clone of a clone, the first is deleted.
    text->Sprintf(g_NNTextScratchB, g_NNTextScratchCapacity);
    RenderDisplayList body;
    {
        CStyleNode const style(TEXT_STYLE_BODY);
        RdlAppendClone(body, style);
    }
    AppendTextMaybeXMLRdl(g_NNTextScratchB, (unsigned)wcslen(g_NNTextScratchB),
                          body, false);
    m_OfferText->SetScrollOrigin(0, 0); // FUN_005798b0
    m_OfferText->ClearContent();        // FUN_0057b370
    m_OfferText->AppendContent(body);   // FUN_0057b3e0

    // A stack table; Type is not range-checked.
    unsigned const titleIDs[5] = {0x546, 0x650, 0x547, 0x651, 0x651};
    m_Title->SetProperty(TEXT_PROP_SET_IDS, titleIDs[type], 0);

    // Any other type leaves the buttons alone.
    if (type == OFFER_DIALOG_MISSION || type == OFFER_DIALOG_INFO_OFFER || type == OFFER_DIALOG_BRIBE)
    {
        m_Close2Button->HideAndDeactivate();
        m_CloseText->HideAndDeactivate();
        m_AcceptButton->ShowAndActivate();
        m_AcceptText->ShowAndActivate();
        m_DeclineButton->ShowAndActivate();
        m_DeclineText->ShowAndActivate();
    }
    else if (type == OFFER_DIALOG_RUMOR || type == OFFER_DIALOG_INFO)
    {
        m_AcceptButton->HideAndDeactivate();
        m_AcceptText->HideAndDeactivate();
        m_DeclineButton->HideAndDeactivate();
        m_DeclineText->HideAndDeactivate();
        m_Close2Button->ShowAndActivate();
        m_CloseText->ShowAndActivate();
    }

    // A single button: Accept moves to {0, -0.21, 0} (property 7 reads the old offset, 6 sets
    // the new) and its text by the same amount. Each difference and sum is stored as a float.
    if (!inSingleButton)
        return;

    m_DeclineButton->HideAndDeactivate();
    m_DeclineText->HideAndDeactivate();
    m_CloseButton->HideAndDeactivate();
    m_SingleButton = 1;

    Vector acceptOld;
    m_AcceptButton->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&acceptOld), 0);
    Vector const acceptNew = {0.0f, -0.21f, 0.0f};
    m_AcceptButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&acceptNew), 0);
    float const deltaZ = acceptNew.z - acceptOld.z;
    float const deltaY = acceptNew.y - acceptOld.y;
    float const deltaX = acceptNew.x - acceptOld.x;

    Vector textOld;
    m_AcceptText->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&textOld), 0);
    Vector const textNew = {deltaX + textOld.x, textOld.y + deltaY, textOld.z + deltaZ};
    m_AcceptText->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&textNew), 0);
}
