// CServerFilterDialog: building, drawing and message handling of the server filter box. Declared
// in ServerFilterDialog.h.
//
// Retail: freelancer.exe, class ServerFilterDialog.

#include "ServerFilterDialog.h"
#include "Port/MsvcrtCompat.h" // MsvcrtWtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "Core/ClientState.h"
#include "Core/FrameTimer.h"
#include "Common/Fonts/IDsRdl.h"
#include "Interface/Controls/UIPulse.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Win3D.h"
#include "WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Interface/Controls/NNButtonControl.h"

#include "Resources/StringIDs.h"

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

CWinfactory<CServerFilterDialog> g_ServerFilterDialogFactory("ServerFilterDialog");

// Helpers local to this file.
namespace
{
    // -0.2f + 0.03f, the exact sum rounded once, as the x87 does.
    float const FILTER_LABEL_X =
        (float)((double)(-0.200000003f) + (double)0.0299999993f);

    // Both sums are exact in double, so the one rounding to float matches the x87's.
    float const FILTER_DATA_X = (float)((double)0.280000001f +
                                                   (double)FILTER_LABEL_X +
                                                   (double)0.0299999993f);

    // The rows' label and tool tip string ids, one pair per CServerFilter flag.
    constexpr unsigned IDS_FILTER_PING = 0x60078;
    constexpr unsigned IDS_FILTER_KNOWN = 0x60074;
    constexpr unsigned IDS_FILTER_VERSION = 0x60073;
    constexpr unsigned IDS_FILTER_PASSWORD = 0x60077;
    constexpr unsigned IDS_FILTER_LAN = 0x60075;
    constexpr unsigned IDS_TIP_FILTER_PING = 0x1b58;
    constexpr unsigned IDS_TIP_FILTER_KNOWN = 0x1b59;
    constexpr unsigned IDS_TIP_FILTER_VERSION = 0x1b5a;
    constexpr unsigned IDS_TIP_FILTER_PASSWORD = 0x1b5c;
    constexpr unsigned IDS_TIP_FILTER_LAN = 0x1b5d;

    // In the original, row 0's y and DataX (0.12f) are constant data and every other field is
    // set by a static initializer. The rows are, in order, FilterPing, FilterKnown,
    // FilterVersion, FilterPassword and FilterLan.
    ServerFilterRowDesc const g_ServerFilterRows[5] = {
        {0.119999997f, 0.0f, -0.200000003f, FILTER_LABEL_X, 0.119999997f, 1, IDS_FILTER_PING,
         IDS_TIP_FILTER_PING},
        {0.0599999987f, 0.0f, -0.200000003f, FILTER_LABEL_X, FILTER_DATA_X, 0, IDS_FILTER_KNOWN,
         IDS_TIP_FILTER_KNOWN},
        {0.0f, 0.0f, -0.200000003f, FILTER_LABEL_X, FILTER_DATA_X, 0, IDS_FILTER_VERSION,
         IDS_TIP_FILTER_VERSION},
        {-0.0599999987f, 0.0f, -0.200000003f, FILTER_LABEL_X, FILTER_DATA_X, 0, IDS_FILTER_PASSWORD,
         IDS_TIP_FILTER_PASSWORD},
        {-0.119999997f, 0.0f, -0.200000003f, FILTER_LABEL_X, FILTER_DATA_X, 0, IDS_FILTER_LAN,
         IDS_TIP_FILTER_LAN},
    };

    // The number in the rows' names ("FilterCheck%d" ...), starts at 1 and is raised by every
    // Build; nothing resets it, so each dialog gets fresh names.
    int g_ServerFilterRowCounter = 1;

    char const* const g_ServerFilterDialogClass = "ServerFilterDialog";

    char const g_CheckMesh[] = "Interface\\NeuroNet\\Inventory\\check.3db";
    char const g_CheckAltMesh[] = "Interface\\NeuroNet\\Inventory\\repairblackbox.3db";
    char const g_CheckSound[] = "ui_shipview_select";
    char const g_BackPlaneMesh[] = "Interface\\NeuroNet\\MISC_bigblackplane.3db";
    char const g_BackgroundMesh[] = "Interface\\intro\\objects\\MULTI_attentionreq'd.cmp";
    char const g_CancelMesh[] = "Interface\\NeuroNet\\Inventory\\X.3db";
    char const g_SelectSound[] = "ui_select_item";
} // namespace

CServerFilterDialog::CServerFilterDialog()
    : m_OkButton(nullptr)
    , m_CancelButton(nullptr)
    , m_Title(nullptr)
    , m_Target(nullptr)
{
}

// Retail: 0x00562f60
CServerFilterDialog::~CServerFilterDialog()
{
    // m_Backup has no destructor.
}

// Retail: 0x00562a60
void ServerFilterDialogRow::Build(CWinControl* dialog, ServerFilterRowDesc const& desc)
{
    // The names go through a 0x2000-byte buffer.
    char name[0x2000];
    Vector const* const dialogOffset = &dialog->Offset;

    // The row's tool tip twice, then BUTTON_PROP_GLOW = 1.
    Vector const checkOffset = {desc.x, desc.y, desc.z};
    Vector const checkHalfExtents = {0.0120000001f, 0.0120000001f, 0.0f};
    _snprintf(name, 0x2000, "FilterCheck%d", g_ServerFilterRowCounter);
    Check = dialog->CreateToggleButtonControl(name, g_CheckMesh, g_CheckAltMesh, g_CheckSound,
                                              nullptr, &checkOffset, nullptr, &checkHalfExtents,
                                              0, 0, 0, 0, desc.ToolTipIDs,
                                              desc.ToolTipIDs);
    Check->SetProperty(BUTTON_PROP_GLOW, 1, 0);

    _snprintf(name, 0x2000, "FilterLabel%d", g_ServerFilterRowCounter);
    Label = static_cast<CRichTextWin*>(WinFactoryCreate(name, "RichTextWin", dialog, nullptr));
    {
        RenderDisplayList text;
        LoadIDsIntoRdl(desc.LabelIDs, text); // result ignored
        Label->ClearContent();
        {
            CStyleNode const style(TEXT_STYLE_PAGE_LABEL);
            Label->AppendNode(style);
        }
        Label->AppendContent(text);
    }

    // Summed in double in this order and rounded to float.
    Vector const labelOffset = {
        (float)((double)desc.LabelX +
                           (double)dialogOffset->x),
        (float)((0.0299999993f * 0.5 + (double)desc.y) +
                           (double)dialogOffset->y),
        (float)((double)desc.z + (double)dialogOffset->z)};
    Label->SetAttachOffset(&labelOffset);

    Label->SetNormSize(desc.HasData != 0 ? 0.280000001f : 0.379999995f, 0.0299999993f);

    Label->GetToolTipHoverInfo()->IDsAlt = desc.ToolTipIDs;
    Label->SetToolTipEnabled(true);
    Label->SetAlignMode(RICH_ALIGN_MIDDLE);

    if (desc.HasData == 0)
    {
        Edit = nullptr;
    }
    else
    {
        // The edit box: fixed style TEXT_STYLE_BODY, no IME, a centred one-space prefix, four characters.
        _snprintf(name, 0x2000, "FilterData%d", g_ServerFilterRowCounter);
        Edit = static_cast<CRichTextEditWin*>(
            WinFactoryCreate(name, "RichTextEditWin", dialog, nullptr));
        Vector const dataOffset = {
            (float)((double)desc.DataX +
                               (double)dialogOffset->x),
            (float)((0.0299999993f * 0.5 + (double)desc.y) +
                               (double)dialogOffset->y),
            (float)((double)desc.z +
                               (double)dialogOffset->z)};
        Edit->SetAttachOffset(&dataOffset);
        Edit->SetNormSize(0.100000001f, 0.0299999993f);
        Edit->SetFixedStyle(true);
        Edit->SetIMEEnabled(false);
        {
            CStyleNode const style(TEXT_STYLE_BODY);
            RdlAppendClone(Edit->GetFixedStyle(), style);
        }
        {
            CJustifyNode const justify(TEXT_JUSTIFY_CENTER);
            RdlAppendClone(Edit->GetPrefix(), justify);
        }
        {
            CTextNode const space(L" ", -1);
            RdlAppendClone(Edit->GetPrefix(), space);
        }
        Edit->SetMaxLength(4);
        Edit->SetDrawFrame(true);
        Edit->SetFrameColor(
            reinterpret_cast<unsigned long const*>(g_HUDChromeColorRGBA));
        Edit->SetAlignMode(RICH_ALIGN_MIDDLE);
    }

    g_ServerFilterRowCounter = g_ServerFilterRowCounter + 1;
}

// Retail: 0x00562fd0
void CServerFilterDialog::ReadControls()
{
    // Toggle state 0 is "on" (BUTTON_TOGGLE_PROP_GET_STATE reads it). The five rows write
    // FilterPing, FilterKnown, FilterVersion, FilterPassword and FilterLan;
    // FilterAllowNewPlayers is never edited by the dialog (nor shown by WriteControls).
    if (m_Target == nullptr)
        return;
    int state = 0;
    m_Rows[0].Check->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
    m_Target->FilterPing = (unsigned char)(state == 0);
    m_Rows[1].Check->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
    m_Target->FilterKnown = (unsigned char)(state == 0);
    m_Rows[2].Check->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
    m_Target->FilterVersion = (unsigned char)(state == 0);
    m_Rows[3].Check->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
    m_Target->FilterPassword = (unsigned char)(state == 0);
    m_Rows[4].Check->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
    m_Target->FilterLan = (unsigned char)(state == 0);

    // The ping box's first 15 characters into the maximum; the minimum back to 0.
    wchar_t text[0x10];
    m_Rows[0].Edit->GetText(text, 0x10);
    m_Target->PingMax = (unsigned)MsvcrtWtoi(text);
    m_Target->PingMin = 0;
}

// Retail: 0x005630f0
void CServerFilterDialog::WriteControls()
{
    // BUTTON_TOGGLE_PROP_SET_STATE with the enable flag (the toggle turns a zero into state 1).
    if (m_Target == nullptr)
        return;
    m_Rows[0].Check->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, m_Target->FilterPing, 0);
    m_Rows[1].Check->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, m_Target->FilterKnown, 0);
    m_Rows[2].Check->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, m_Target->FilterVersion, 0);
    m_Rows[3].Check->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, m_Target->FilterPassword, 0);
    m_Rows[4].Check->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, m_Target->FilterLan, 0);

    wchar_t text[0x10];
    _ultow(m_Target->PingMax, text, 10);
    m_Rows[0].Edit->SetText(text, nullptr);
}

void CServerFilterDialog::Close()
{
    ReleaseMouse();
    CWin3D::DeleteTree(this);
}

// Retail: 0x005631c0
bool CServerFilterDialog::Create(CWin3D* newParent, void* data)
{
    if (!CWin3D::Create(newParent, nullptr))
        return false;

    Offset.z = -1.0f;
    SetMesh(g_BackPlaneMesh, nullptr);

    // "Filter_BG" 0.01 behind the plane; not kept.
    Vector const backgroundOffset = {Offset.x, Offset.y, Offset.z + 0.00999999978f};
    Vector const zeroHalfExtents = {0.0f, 0.0f, 0.0f};
    Vector const zeroVector338 = {0.0f, 0.0f, 0.0f};
    CreateStaticControl("Filter_BG", g_BackgroundMesh, &backgroundOffset, nullptr, &zeroHalfExtents,
                        0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &zeroVector338);

    m_Target = static_cast<CServerFilter*>(data);
    m_Backup = *m_Target;

    m_Title = static_cast<CRichTextWin*>(WinFactoryCreate("FilterTitle", "RichTextWin", this, nullptr));
    Vector const titleOffset = {Offset.x + -0.150000006f, Offset.y + 0.189999998f, Offset.z};
    m_Title->SetAttachOffset(&titleOffset);
    m_Title->SetNormSize(0.300000012f, 0.0399999991f);
    {
        RenderDisplayList text;
        LoadIDsIntoRdl(IDS_SELECT_FILTER_OPTIONS, text); // result ignored
        m_Title->ClearContent();
        {
            CStyleNode const style(TEXT_STYLE_BODY);
            m_Title->AppendNode(style);
        }
        {
            CStyleNode const style(TEXT_STYLE_SCREEN_TITLE);
            m_Title->AppendNode(style);
        }
        m_Title->AppendContent(text);
    }

    Vector const cancelOffset = {0.224999994f, 0.174999997f, -1.0f};
    Vector const cancelHalfExtents = {0.0199999996f, 0.0199999996f, 0.0f};
    m_CancelButton = CreateButtonControl("FilterCancel", g_CancelMesh, nullptr, g_SelectSound, nullptr,
                                       &cancelOffset, nullptr, &cancelHalfExtents, 0, 0, 0, 0,
                                       IDS_TIP_CLOSE, 0, 0);

    Vector const okOffset = {0.0f, -0.170000002f, -1.0f};
    Vector const okHalfExtents = {0.0500000007f, 0.0170000009f, 0.0f};
    m_OkButton = CreateRichTextWireButtonControl("FilterOk", g_SelectSound, &okOffset, &okHalfExtents,
                                               0, 0, IDS_TIP_ACCEPT, IDS_OK, 0, 0);

    for (int index = 0; index < 5; ++index)
        m_Rows[index].Build(this, g_ServerFilterRows[index]);

    WriteControls();
    CaptureMouse();
    if (m_Rows[0].Edit != nullptr)
        m_Rows[0].Edit->Activate();
    return true;
}

// Retail: 0x005635a0
bool CServerFilterDialog::MouseEvent(Win3DMouseEvent const* event)
{
    // On a button-down the edit boxes are dropped one by one until the mouse is
    // over one of them or its label, which then takes the focus. Every mouse event is taken.
    if (event->Action != WIN3D_MOUSE_PRESS)
        return true;

    bool focused = false;
    for (int index = 0; index < 5; ++index)
    {
        if (focused)
            continue;
        CRichTextEditWin* const data = m_Rows[index].Edit;
        if (data == nullptr)
            continue;
        data->Deactivate(false);
        Vector ray;
        if (data->HitTest(Win3DGetMouseRay(&ray)) ||
            m_Rows[index].Label->HitTest(Win3DGetMouseRay(&ray)))
        {
            data->Activate();
            focused = true;
        }
    }
    return true;
}

// Retail: 0x00563530
bool CServerFilterDialog::KeyEvent(unsigned key, unsigned char* modifiers)
{
    // Escape (on its release, not the press) cancels: the copy back, then the close.
    if ((*modifiers & WIN3D_KEY_PRESSED) != 0 || key != VK_ESCAPE)
        return false;
    *m_Target = m_Backup;
    Close();
    return true;
}

// Retail: 0x00563630
bool CServerFilterDialog::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    if (msg == WIN_MSG_ENTER)
    {
        // The ping box finished.
        CRichTextEditWin* const data = m_Rows[0].Edit;
        if (reinterpret_cast<uintptr_t>(data) == (uintptr_t)a)
        {
            if (data != nullptr)
                data->Deactivate(false);
            ReadControls();
            return true;
        }
    }
    else if (msg == WIN_MSG_ESCAPE)
    {
        *m_Target = m_Backup;
        Close();
        return true;
    }
    return CWinControl::ProcessMessage(msg, a, b);
}

// Retail: 0x005636d0
intptr_t CServerFilterDialog::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    if (msg == WIN_NOTIFY_CLICK)
    {
        if (a == reinterpret_cast<uintptr_t>(m_OkButton))
        {
            ReadControls();
            Close();
            return 0;
        }
        if (a == reinterpret_cast<uintptr_t>(m_CancelButton))
        {
            *m_Target = m_Backup;
            Close();
            return 0;
        }
    }
    else if (msg == WIN_NOTIFY_TOGGLED)
    {
        // A toggle changed.
        ReadControls();
        return 0;
    }
    return CWinControl::SetProperty(msg, a, b);
}

// Retail: 0x005637b0
bool ServerFilterDialogRun(CWin3D* parent, CServerFilter* filter)
{
    CWin3D* const created =
        WinFactoryCreate(g_ServerFilterDialogClass, g_ServerFilterDialogClass, parent, filter);
    if (created == nullptr)
        return true;
    CServerFilterDialog* const dialog = static_cast<CServerFilterDialog*>(created);
    Vector const zero = {0.0f, 0.0f, 0.0f};
    dialog->SetProperty(WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(&zero), 0);
    dialog->CaptureMouse();

    int exitCode = 0;
    while (Win3DFindByClassName(g_ServerFilterDialogClass) != nullptr)
    {
        if (!PumpMessages(&exitCode))
            return false;
        double const delta = GetClientFrameTimeCapped();
        Win3DUpdateAll(delta);
        CallClientStateUpdateSlot((float)delta);
    }
    return true;
}
