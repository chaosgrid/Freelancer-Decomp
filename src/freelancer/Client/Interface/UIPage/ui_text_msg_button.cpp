// UITextMsgButton: creation, caption layout, mouse handling and drawing of the PAGE_*.txt text
// button. Declared in ui_text_msg_button.h.
//
// Retail: freelancer.exe, class UITextMsgButton.

#include "Interface/UIPage/ui_text_msg_button.h"

#include "Common/Graphics/client_mesh_load.h"
#include "Common/Fonts/ids_rdl.h"
#include "Interface/ui_sounds.h"
#include "NeuroNet/Controls/nn_ui_pulse.h"
#include "Interface/UIPage/ui_page.h"
#include "Interface/UIPage/ui_page_desc.h"
#include "Interface/win_factory.h"
#include "NeuroNet/Chat/chat_init.h"        // EChatTextStyle

#include "DALib.h"
#include "common_csys.h"
#include "engine/engbase.h"
#include "x86math.h"

#include <string.h>

namespace
{
    // DAT_0067dbac (static init LAB_00599da0) -- the idle caption attributes (the hover colour
    // is computed per frame).
    TextRenderAttributes const UI_TEXT_MSG_BUTTON_IDLE_ATTRS = {0xe0c38708ul};

    // DAT_0067dba4 (LAB_00599dc0) -- the caption of a non-interactive button.
    TextRenderAttributes const UI_TEXT_MSG_BUTTON_INACTIVE_ATTRS = {0x80808008ul};

    // .rdata 0x005d4f58, the "<default>" style mesh.
    char const g_UITextMsgButtonDefaultStyle[] = "Interface\\NeuroNet\\Inventory\\FRONT_button.cmp";

}

CUITextMsgButton::CUITextMsgButton()
    : m_Interactive(0)
    , m_LocalWidth(0.0f)
    , m_LocalHeight(0.0f)
    , m_MessageArg(0)
    , m_Field4c4(0)
{
    // Inlined into FUN_0059c580. Retail leaves +0x498..+0x4a4 and +0x4c0 to Create.
    m_CaptionAttrs.packed = 0;
    Pad499[0] = 0;
    Pad499[1] = 0;
    Pad499[2] = 0;
}

CUITextMsgButton::~CUITextMsgButton()
{
    // FUN_0059ce50.
}

void CUITextMsgButton::SetPosition(Vector const* newPosition)
{
    // LAB_00599eb0 (RET 4). The style mesh sits at the button's centre: half the payload size
    // along the control's axes, scaled onto the z = -1 plane and written straight into the
    // WinControl offset +0xa8..+0xb0.
    CI3DMathEngine* const math = UIWidgetMathEngine();
    Vector half;
    half.x = m_LocalWidth * 0.5f;
    half.y = m_LocalHeight * -0.5f;
    half.z = 0.0f;
    Vector centre;
    math->TransformMatrix(centre, m_Orientation, half);
    double const sumX = (double)centre.x + newPosition->x;
    double const sumY = (double)centre.y + newPosition->y;
    double const scale = -1.0 / newPosition->z;
    m_Offset.x = (float)(sumX * scale - newPosition->x);
    m_Offset.y = (float)(sumY * scale - newPosition->y);
    m_Offset.z = -1.0f - newPosition->z;
    CBaseRichTextWin::SetPosition(newPosition);
}

void CUITextMsgButton::SetOrientation(Matrix const* newOrientation)
{
    // LAB_00599e00 (RET 4): with a style mesh bound, the instance is reset to the identity
    // orientation and updated.
    CWinControl::SetOrientation(newOrientation);
    if (!m_MeshHolder.HasInstance())
        return;
    Matrix identity;
    MatrixSetIdentity(identity);
    DALib::g_Engine->SetInstanceOrientation(m_MeshHolder.m_EngineInstance, &identity);
    DALib::g_Engine->UpdateInstance(m_MeshHolder.m_EngineInstance, 0, nullptr);
}

void CUITextMsgButton::ApplyCaptionLayout()
{
    // FUN_0059a110.
    ClearContent();

    CJustifyNode justify(TEXT_JUSTIFY_CENTER);
    AppendNode(justify);

    CRDLRefNode captionRef(m_CaptionBodyList);
    AppendNode(captionRef);

    CStyleNode style(TEXT_STYLE_BUTTON);
    AppendNode(style);

    CTRANode tra(m_CaptionAttrs, 0xffffff00, 0);
    AppendNode(tra);

    CRDLRefNode textRef(m_TextBodyList);
    AppendNode(textRef);
}

bool CUITextMsgButton::Create(CWin3D* newParent, void* data)
{
    // FUN_00599f60 (RET 8).
    bool const result = CRichTextWin::Create(newParent, nullptr);
    m_Interactive = 1;
    m_CaptionAttrs = UI_TEXT_MSG_BUTTON_IDLE_ATTRS;

    UIPayloadTextMsgButton const* const payload =
        static_cast<UIPayloadTextMsgButton const*>(data);
    if (payload != nullptr)
    {
        m_LocalWidth = payload->right;
        m_NormWidth = payload->right;
        m_LocalHeight = payload->bottom;
        m_NormHeight = payload->bottom;

        if (payload->extraID != 0)
        {
            // Appends, with no trailing-paragraph trim here.
            LoadIDsIntoRdl((unsigned)payload->extraID, m_TextBodyList);
        }
        else
        {
            CTextNode text(payload->captionUTF16, -1);
            RdlAppendNode(m_TextBodyList, text.Clone());
        }
        m_MessageArg = payload->extraInt;
    }

    SetAlignMode(RICH_ALIGN_MIDDLE);

    // Retail (0x0059a098 `mov eax,[edi+14h]`) reads the style name from the payload even when
    // it skipped the null payload above (0x00599fa6). The port reads it only with a payload;
    // without one the button gets no mesh, as for the style "<none>".
    char const* const styleName = (payload != nullptr) ? payload->styleName : nullptr;
    if (styleName != nullptr && strcmp(styleName, "<none>") != 0)
    {
        if (strcmp(styleName, "<default>") == 0)
            SetMesh(g_UITextMsgButtonDefaultStyle, 0);
        else
            SetMesh(styleName, 0);
        m_Field2d2 = 1;
    }

    ApplyCaptionLayout();
    return result;
}

void CUITextMsgButton::Draw()
{
    // LAB_0059a260. The caption follows three states: hovered (the pulse around the amber),
    // idle and non-interactive. Only the colour bytes +0x4c1..+0x4c3 are compared; a change
    // rebuilds the content.
    bool const hovered = Win3DGetHover() == this;
    unsigned long pulseARGB = 0;
    NNUIPulseBlendFromARGB(&pulseARGB, g_NNPaletteAmber);
    unsigned char* const attrs = reinterpret_cast<unsigned char*>(&m_CaptionAttrs.packed);

    bool relayout = false;
    if (m_Interactive != 0)
    {
        if (hovered)
        {
            unsigned char const r = (unsigned char)(pulseARGB & 0xff);
            unsigned char const g = (unsigned char)((pulseARGB >> 8) & 0xff);
            unsigned char const b = (unsigned char)((pulseARGB >> 16) & 0xff);
            if (attrs[1] != r || attrs[2] != g || attrs[3] != b)
            {
                attrs[1] = r;
                attrs[2] = g;
                attrs[3] = b;
                relayout = true;
            }
        }
        else if (((m_CaptionAttrs.packed ^ UI_TEXT_MSG_BUTTON_IDLE_ATTRS.packed) & 0xffffff00) != 0)
        {
            m_CaptionAttrs = UI_TEXT_MSG_BUTTON_IDLE_ATTRS;
            relayout = true;
        }
    }
    else if (((m_CaptionAttrs.packed ^ UI_TEXT_MSG_BUTTON_INACTIVE_ATTRS.packed) & 0xffffff00) != 0)
    {
        m_CaptionAttrs = UI_TEXT_MSG_BUTTON_INACTIVE_ATTRS;
        relayout = true;
    }
    if (relayout)
        ApplyCaptionLayout();

    // 0x0059a310: the layout frame (0, 0)..(m_LocalWidth, -m_LocalHeight) at the placement while
    // DAT_0067dbc4 is set.
    if (g_UIPageLayoutFrames != 0)
        UIPageDrawLayoutFrame(&m_Placement, 0.0f, 0.0f, m_LocalWidth, -m_LocalHeight);

    CBaseRichTextWin::Draw();
}

void CUITextMsgButton::MouseEnter(Vector const* /*Ray*/)
{
    // LAB_0059a240 (RET 4).
    if (m_Interactive != 0)
        PlayUIRolloverSound();
}

bool CUITextMsgButton::MouseEvent(Win3DMouseEvent const* event)
{
    // LAB_0059a3d0 (RET 4): a single left press on an interactive button tells the parent and
    // is consumed.
    if (event->action != WIN3D_MOUSE_PRESS)
        return false;
    if (event->button != WIN3D_MOUSE_LEFT)
        return false;
    if (m_Interactive == 0)
        return false;
    if (parent != nullptr)
        parent->ProcessMessage(WIN_MSG_COMMAND, (unsigned)m_MessageArg, 0);
    return true;
}

// DAT_0067db44.
CWinfactory<CUITextMsgButton> g_UITextMsgButtonFactory("UITextMsgButton");
