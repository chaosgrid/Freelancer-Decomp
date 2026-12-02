// ServerFilterDialog: building, drawing and message handling of the server filter box. Declared
// in server_filter_dialog.h.
//
// Retail: freelancer.exe, class ServerFilterDialog.

#include "Interface/server_filter_dialog.h"
#include "msvcrt_compat.h" // MsvcrtWtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "Core/client_state.h"     // CallClientStateUpdateSlot
#include "Core/globals.h"          // PumpMessages, GetClientFrameTimeCapped
#include "Common/Fonts/ids_rdl.h"          // LoadIDsIntoRdl, RdlAppendNode
#include "NeuroNet/Controls/nn_ui_pulse.h"      // g_HUDChromeColorRGBA
#include "Interface/rich_text_win.h"
#include "Interface/tooltip_hover.h"    // ToolTipHoverInfo
#include "Interface/win3d.h"
#include "Interface/win_factory.h"
#include "Interface/wire_controls.h"
#include "NeuroNet/Chat/chat_init.h"        // EChatTextStyle
#include "NeuroNet/Controls/nn_button_control.h"

#include "common_text.h"
#include "string_ids.h"

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

// DAT_0067a444 (static init LAB_005626e0, atexit LAB_00562700).
CWinfactory<CServerFilterDialog> g_ServerFilterDialogFactory("ServerFilterDialog");

namespace
{
    // DAT_0067a440 (static init LAB_00562710): -0.2f + 0.03f, the exact sum rounded once, as
    // the x87 does.
    float const FILTER_LABEL_X =
        (float)((double)(-0.200000003f) + (double)0.0299999993f);

    // DAT_0067a43c (static init LAB_00562730). Both sums are exact in double, so the one
    // rounding to float matches the x87's.
    float const FILTER_DATA_X = (float)((double)0.280000001f +
                                                   (double)FILTER_LABEL_X +
                                                   (double)0.0299999993f);

    // DAT_00614828. Row 0's Y and dataX (0.12f) are linked data; every other field is a store
    // of the static initializer LAB_00562750.
    ServerFilterRowDesc const g_ServerFilterRows[5] = {
        {0.119999997f, 0.0f, -0.200000003f, FILTER_LABEL_X, 0.119999997f, 1, 0x60078, 0x1b58},
        {0.0599999987f, 0.0f, -0.200000003f, FILTER_LABEL_X, FILTER_DATA_X, 0, 0x60074, 0x1b59},
        {0.0f, 0.0f, -0.200000003f, FILTER_LABEL_X, FILTER_DATA_X, 0, 0x60073, 0x1b5a},
        {-0.0599999987f, 0.0f, -0.200000003f, FILTER_LABEL_X, FILTER_DATA_X, 0, 0x60077, 0x1b5c},
        {-0.119999997f, 0.0f, -0.200000003f, FILTER_LABEL_X, FILTER_DATA_X, 0, 0x60075, 0x1b5d},
    };

    // DAT_006148c8 -- the number in the rows' names ("FilterCheck%d" ...), linked as 1 and
    // raised by every BuildRow; nothing resets it, so each dialog gets fresh names.
    int g_ServerFilterRowCounter = 1;

    // PTR_s_ServerFilterDialog_006148cc.
    char const* const g_ServerFilterDialogClass = "ServerFilterDialog";

    char const g_CheckMesh[] = "Interface\\NeuroNet\\Inventory\\check.3db";                 // 005d4e20
    char const g_CheckAltMesh[] = "Interface\\NeuroNet\\Inventory\\repairblackbox.3db";     // 005cb0d0
    char const g_CheckSound[] = "ui_shipview_select";                                      // 005d4e48
    char const g_BackPlaneMesh[] = "Interface\\NeuroNet\\MISC_bigblackplane.3db";          // 005d21b0
    char const g_BackgroundMesh[] = "Interface\\intro\\objects\\MULTI_attentionreq'd.cmp"; // 005ce934
    char const g_CancelMesh[] = "Interface\\NeuroNet\\Inventory\\X.3db";                   // 005cf1f4
    char const g_SelectSound[] = "ui_select_item";                                         // 005ced30

    // The clone-into-list idiom Build uses for the edit box's two lists.
    void AppendNodeClone(RenderDisplayList& rdl, CRDLNode const& node)
    {
        CRDLNode* const temp = node.Clone();
        RdlAppendNode(rdl, temp->Clone());
        delete temp;
    }
}

CServerFilterDialog::CServerFilterDialog()
    : m_OkButton(nullptr)
    , m_CancelButton(nullptr)
    , m_Title(nullptr)
    , m_Target(nullptr)
{
    // Inlined into FUN_00563900.
}

CServerFilterDialog::~CServerFilterDialog()
{
    // FUN_00562f60. The ServerFilter at +0x378 has no destructor.
}

void ServerFilterDialogRow::Build(CWinControl* dialog, ServerFilterRowDesc const& desc)
{
    // FUN_00562a60. The names go through a 0x2000-byte _vsnprintf buffer.
    char name[0x2000];
    Vector const* const dialogOffset = &dialog->m_Offset; // +0xa8

    // The row's tool tip twice, then property 0x35 = 1.
    Vector const checkOffset = {desc.x, desc.y, desc.z};
    Vector const checkHalfExtents = {0.0120000001f, 0.0120000001f, 0.0f};
    _snprintf(name, 0x2000, "FilterCheck%d", g_ServerFilterRowCounter);
    m_Check = dialog->CreateToggleButtonControl(name, g_CheckMesh, g_CheckAltMesh, g_CheckSound,
                                              nullptr, &checkOffset, nullptr, &checkHalfExtents,
                                              0, 0, 0, 0, desc.toolTipIDs,
                                              desc.toolTipIDs);
    m_Check->SetProperty(BUTTON_PROP_GLOW, 1, 0);

    _snprintf(name, 0x2000, "FilterLabel%d", g_ServerFilterRowCounter);
    m_Label = static_cast<CRichTextWin*>(WinFactoryCreate(name, "RichTextWin", dialog, nullptr));
    {
        RenderDisplayList text;
        LoadIDsIntoRdl(desc.labelIDs, text); // result ignored
        m_Label->ClearContent();
        {
            CStyleNode const style(0x5724);
            m_Label->AppendNode(style);
        }
        m_Label->AppendContent(text);
    }

    // Summed in double in this order and rounded to float.
    Vector const labelOffset = {
        (float)((double)desc.labelX +
                           (double)dialogOffset->x),
        (float)((0.0299999993f * 0.5 + (double)desc.y) +
                           (double)dialogOffset->y),
        (float)((double)desc.z + (double)dialogOffset->z)};
    m_Label->SetAttachOffset(&labelOffset);

    m_Label->SetNormSize(desc.hasData != 0 ? 0.280000001f : 0.379999995f, 0.0299999993f);

    m_Label->GetToolTipHoverInfo()->m_IDsAlt = desc.toolTipIDs;
    m_Label->SetToolTipEnabled(true);
    m_Label->SetAlignMode(RICH_ALIGN_MIDDLE);

    if (desc.hasData == 0)
    {
        m_Data = nullptr;
    }
    else
    {
        // The edit box: fixed style 0x9ca4, no IME, a centred one-space prefix, four characters.
        _snprintf(name, 0x2000, "FilterData%d", g_ServerFilterRowCounter);
        m_Data = static_cast<CRichTextEditWin*>(
            WinFactoryCreate(name, "RichTextEditWin", dialog, nullptr));
        Vector const dataOffset = {
            (float)((double)desc.dataX +
                               (double)dialogOffset->x),
            (float)((0.0299999993f * 0.5 + (double)desc.y) +
                               (double)dialogOffset->y),
            (float)((double)desc.z +
                               (double)dialogOffset->z)};
        m_Data->SetAttachOffset(&dataOffset);
        m_Data->SetNormSize(0.100000001f, 0.0299999993f);
        m_Data->SetFixedStyle(true);
        m_Data->SetIMEEnabled(false);
        {
            CStyleNode const style(TEXT_STYLE_BODY);
            AppendNodeClone(m_Data->m_FixedStyle, style);
        }
        {
            CJustifyNode const justify(TEXT_JUSTIFY_CENTER);
            AppendNodeClone(m_Data->m_Prefix, justify);
        }
        {
            CTextNode const space(L" ", -1);                   // DAT_005cef90
            AppendNodeClone(m_Data->m_Prefix, space);
        }
        m_Data->SetMaxLength(4);
        m_Data->SetDrawFrame(true);
        m_Data->SetFrameColor(
            reinterpret_cast<unsigned long const*>(g_HUDChromeColorRGBA));
        m_Data->SetAlignMode(RICH_ALIGN_MIDDLE);
    }

    g_ServerFilterRowCounter = g_ServerFilterRowCounter + 1;
}

void CServerFilterDialog::ReadControls()
{
    // FUN_00562fd0. Toggle state 0 is "on" (property 0x2f reads it; SETZ). Retail: the five rows
    // write +0x04 / +0x05 / +0x06 / +0x08 / +0x09; m_FilterAllowNewPlayers (+0x07) is never
    // edited by the dialog (nor shown by WriteControls).
    if (m_Target == nullptr)
        return;
    int state = 0;
    m_Rows[0].m_Check->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
    m_Target->m_FilterPing = (unsigned char)(state == 0);
    m_Rows[1].m_Check->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
    m_Target->m_FilterKnown = (unsigned char)(state == 0);
    m_Rows[2].m_Check->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
    m_Target->m_FilterVersion = (unsigned char)(state == 0);
    m_Rows[3].m_Check->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
    m_Target->m_FilterPassword = (unsigned char)(state == 0);
    m_Rows[4].m_Check->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
    m_Target->m_FilterLan = (unsigned char)(state == 0);

    // The ping box's first 15 characters into the maximum; the minimum back to 0.
    wchar_t text[0x10];
    m_Rows[0].m_Data->GetText(text, 0x10);
    m_Target->m_PingMax = (unsigned)MsvcrtWtoi(text);
    m_Target->m_PingMin = 0;
}

void CServerFilterDialog::WriteControls()
{
    // FUN_005630f0. Property 0x30 with the enable byte (the toggle turns a zero into state 1).
    if (m_Target == nullptr)
        return;
    m_Rows[0].m_Check->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, m_Target->m_FilterPing, 0);
    m_Rows[1].m_Check->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, m_Target->m_FilterKnown, 0);
    m_Rows[2].m_Check->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, m_Target->m_FilterVersion, 0);
    m_Rows[3].m_Check->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, m_Target->m_FilterPassword, 0);
    m_Rows[4].m_Check->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, m_Target->m_FilterLan, 0);

    wchar_t text[0x10];
    _ultow(m_Target->m_PingMax, text, 10);
    m_Rows[0].m_Data->SetText(text, nullptr);
}

void CServerFilterDialog::Close()
{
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

bool CServerFilterDialog::Create(CWin3D* newParent, void* data)
{
    // FUN_005631c0.
    if (!CWin3D::Create(newParent, nullptr))
        return false;

    m_Offset.z = -1.0f;
    SetMesh(g_BackPlaneMesh, nullptr);

    // "Filter_BG" 0.01 behind the plane; not kept.
    Vector const backgroundOffset = {m_Offset.x, m_Offset.y, m_Offset.z + 0.00999999978f};
    Vector const zeroHalfExtents = {0.0f, 0.0f, 0.0f};
    Vector const zeroVector338 = {0.0f, 0.0f, 0.0f};
    CreateStaticControl("Filter_BG", g_BackgroundMesh, &backgroundOffset, nullptr, &zeroHalfExtents,
                        0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &zeroVector338);

    m_Target = static_cast<CServerFilter*>(data);
    m_Backup = *m_Target;

    m_Title = static_cast<CRichTextWin*>(WinFactoryCreate("FilterTitle", "RichTextWin", this, nullptr));
    Vector const titleOffset = {m_Offset.x + -0.150000006f, m_Offset.y + 0.189999998f, m_Offset.z};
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
    if (m_Rows[0].m_Data != nullptr)
        m_Rows[0].m_Data->Activate();
    return true;
}

bool CServerFilterDialog::MouseEvent(Win3DMouseEvent const* event)
{
    // FUN_005635a0. On a button-down the edit boxes are dropped one by one until the mouse is
    // over one of them or its label, which then takes the focus. Every mouse event is taken.
    if (event->action != WIN3D_MOUSE_PRESS)
        return true;

    bool focused = false;
    for (int index = 0; index < 5; ++index)
    {
        if (focused)
            continue;
        CRichTextEditWin* const data = m_Rows[index].m_Data;
        if (data == nullptr)
            continue;
        data->Deactivate(false);
        Vector ray;
        if (data->HitTest(Win3DGetMouseRay(&ray)) ||
            m_Rows[index].m_Label->HitTest(Win3DGetMouseRay(&ray)))
        {
            data->Activate();
            focused = true;
        }
    }
    return true;
}

bool CServerFilterDialog::KeyEvent(unsigned key, unsigned char* modifiers)
{
    // FUN_00563530. Escape (on its release, not the press) cancels: the copy back, then the close.
    if ((*modifiers & WIN3D_KEY_PRESSED) != 0 || key != VK_ESCAPE)
        return false;
    *m_Target = m_Backup;
    Close();
    return true;
}

bool CServerFilterDialog::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // FUN_00563630.
    if (msg == WIN_MSG_ENTER)
    {
        // The ping box finished.
        CRichTextEditWin* const data = m_Rows[0].m_Data;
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

intptr_t CServerFilterDialog::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // FUN_005636d0.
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

bool ServerFilterDialogRun(CWin3D* parent, CServerFilter* filter)
{
    // FUN_005637b0.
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
