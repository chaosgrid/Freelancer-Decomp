// ListBox: row storage, drawing and selection. Declared in UIListBoxBase.h.
//
// Retail: freelancer.exe, class ListBox.

#include "UIListBoxBase.h"

#include "Common/Fonts/FontAtlas.h"
#include "Common/Fonts/FontImp.h"
#include "Core/FrameTimer.h"
#include "Common/Mouse.h"
#include "UIPulse.h"
#include "TextWin.h"
#include "Common/Graphics/OpenGL.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

unsigned char g_ListBoxShadeRGBA[4] = {0x37u, 0x49u, 0x5au, 0xffu}; // LAB_005a1e70
unsigned char g_ListBoxLightRGBA[4] = {0x9bu, 0xcdu, 0xffu, 0xffu}; // LAB_005a1e90

// Constants local to this file.
namespace
{
    unsigned const ROW_CAPACITY = 0x100;
} // namespace

CUIListBoxBase::CUIListBoxBase()
{
    // FUN_005a2100. The item data at +0x8c and +0x898..+0x8b4 are not written.
    for (unsigned index = 0; index < ROW_CAPACITY; ++index)
        m_Items[index] = nullptr;
    m_Timer890 = 0.0f;
    m_Timer894 = 0.0f;
    m_SelectedIndex = -1;
    m_HoverIndex = -1;
    m_HighlightIndex = -1;
    m_ItemCount = 0;
    m_VisibleRows = 0x10;
    m_FirstVisible = 0;
    m_DrawFrame = 1;
    m_DrawRowRules = 0;
    m_Selectable = 1;
    m_Font = FindMenuFontImp("ListText");
    m_TextScale = 0.002f;                 // DAT_005e5f88
}

CUIListBoxBase::~CUIListBoxBase()
{
    // FUN_005a1fe0: the rows released from the last to the first.
    for (unsigned index = ROW_CAPACITY; index != 0; --index)
    {
        CFontStringChild*& row = m_Items[index - 1];
        if (row != nullptr)
        {
            row->Release();
            row = nullptr;
        }
    }
}

bool CUIListBoxBase::HitTest(Vector const* ray)
{
    // FUN_005a26a0: the ray's point at this object's depth inside [x, x + width] and
    // [y - height, y]. The y product is rounded to float; the x difference stays double.
    double const t = (double)m_Placement.translation.z / ray->z;
    float const pointY = (float)(t * ray->y);
    double const deltaX = t * ray->x - m_Placement.translation.x;
    if (!(deltaX >= 0.0))
        return false;
    if (!(deltaX <= m_Width))
        return false;
    double const deltaY = (double)m_Placement.translation.y - pointY;
    if (!(deltaY >= 0.0))
        return false;
    if (!(deltaY <= m_Height))
        return false;
    return true;
}

bool CUIListBoxBase::Create(CWin3D* newParent, void* /*Data*/)
{
    // LAB_005a2070 (RET 8).
    m_SelectedIndex = -1;
    m_HoverIndex = -1;
    m_HighlightIndex = -1;
    m_ItemCount = 0;
    m_FirstVisible = 0;
    m_DrawRowRules = 0;
    m_VisibleRows = 0x10;
    m_DrawFrame = 1;
    m_Selectable = 1;
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    m_Flags = (unsigned char)((m_Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    return true;
}

void CUIListBoxBase::Update()
{
    // LAB_005a2230.
    CWin3D::Update();

    double const delta = GetClientFrameTimeCapped();
    m_Timer890 = (float)(delta + m_Timer890);
    m_Timer894 = (float)(delta + m_Timer894);

    float screenX = 0.0f;
    float screenY = 0.0f;
    TextWinProjectPoint(&m_Placement.translation, &screenX, &screenY);
    float screenWidth = 0.0f;
    float screenHeight = 0.0f;
    TextWinProjectExtent(m_Width, m_Height, m_Placement.translation.z, &screenWidth, &screenHeight);

    m_HoverIndex = -1;

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    double const pointX = (double)cursorX;
    if (pointX < screenX)
        return;
    if (!(pointX <= (double)screenWidth + screenX))
        return;
    double const pointY = (double)cursorY;
    if (pointY < screenY)
        return;
    if (!(pointY <= (double)screenHeight + screenY))
        return;

    int const lineHeight = m_Font->GetLineHeight();
    int const row = (int)((pointY - screenY) / lineHeight);
    if (row < 0)
        return;
    // Retail tests the visible row against the item count (005A233C `cmp eax,[edi+8A4h]`), so
    // a scrolled list hovers rows past its last item; the port tests the item index.
    if (m_FirstVisible + row >= m_ItemCount)
        return;
    m_HoverIndex = m_FirstVisible + row;
}

void CUIListBoxBase::Draw()
{
    // LAB_005a2360.
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_TEXTURE2D);

    float screenX = 0.0f;
    float screenY = 0.0f;
    TextWinProjectPoint(&m_Placement.translation, &screenX, &screenY);
    float screenWidth = 0.0f;
    float screenHeight = 0.0f;
    TextWinProjectExtent(m_Width, m_Height, m_Placement.translation.z, &screenWidth, &screenHeight);
    int const boxWidth = (int)floor((double)screenWidth);

    // The row origin lives on the stack as {x, y, x, y}; Paint reads the first two, and y
    // advances by the line height per row.
    float origin[4] = {screenX, screenY, screenX, screenY};

    int index = m_FirstVisible;
    int end = m_FirstVisible + m_VisibleRows;
    if (end > m_ItemCount)
        end = m_ItemCount;
    for (; index < end; ++index)
    {
        // Selected, pulsing highlight, else the HUD chrome colour.
        unsigned long color = 0;
        if (m_SelectedIndex == index)
        {
            color = g_NNPaletteAmber;
        }
        else if (m_HighlightIndex == index)
        {
            unsigned long pulsed = 0;
            NNUIPulseBlendARGB(&pulsed);
            color = pulsed;
        }
        else
        {
            memcpy(&color, g_HUDChromeColorRGBA, sizeof(color));
        }
        FontAtlasSetDrawColor((unsigned)color);

        CFontStringChild* const row = m_Items[index];
        if (row != nullptr)
        {
            wchar_t const* const text = row->GetTextBuffer();
            if (text != nullptr)
            {
                int textExtent[2] = {0, 0};
                m_Font->MeasureString(textExtent, text, -1);
                int overflow = 0;
                if (textExtent[0] > boxWidth)
                    overflow = textExtent[0] - boxWidth;
                // Paint takes the overflow as its right trim.
                float const overflowF = (float)overflow;
                row->Paint(origin, 0.0f, overflowF);
            }
        }

        // The line height converts as unsigned here.
        unsigned const lineHeight = (unsigned)m_Font->GetLineHeight();
        origin[1] = (float)((double)lineHeight + origin[1]);
    }
    origin[0] = origin[2];
    origin[1] = origin[3];

    // Retail's glMatrixMode(0x1701) calls here are an empty stub.
    Win3DPushProjection();
    Win3DSetOrtho2D();

    float frameWidth = 0.0f;
    float frameHeight = 0.0f;
    TextWinProjectExtent(m_Width, m_Height, m_Placement.translation.z, &frameWidth, &frameHeight);
    float const left = origin[0];
    float const top = origin[1];
    float const right = (float)((double)frameWidth + left);
    float bottom = (float)((double)frameHeight + top);

    if (m_DrawFrame != 0)
    {
        // Top and left edges in the dark shade, right and bottom in the light one; alpha is
        // forced to 0xff (glColor3ubv).
        Win3DBegin(WIN3D_LINES);
        Win3DColor3Ub(g_ListBoxShadeRGBA[0], g_ListBoxShadeRGBA[1], g_ListBoxShadeRGBA[2]);
        Win3DVertex3f(left, top, 0.0f);
        Win3DVertex3f(right, top, 0.0f);
        Win3DVertex3f(left, top, 0.0f);
        Win3DVertex3f(left, bottom, 0.0f);
        Win3DColor3Ub(g_ListBoxLightRGBA[0], g_ListBoxLightRGBA[1], g_ListBoxLightRGBA[2]);
        Win3DVertex3f(right, top, 0.0f);
        Win3DVertex3f(right, bottom, 0.0f);
        Win3DVertex3f(left, bottom, 0.0f);
        Win3DVertex3f(right, bottom, 0.0f);
        Win3DEnd();
    }

    if (m_DrawRowRules != 0)
    {
        // m_VisibleRows + 1 rules, one line height apart from the top.
        int const lineHeight = m_Font->GetLineHeight();
        Win3DColor3Ub(g_ListBoxLightRGBA[0], g_ListBoxLightRGBA[1], g_ListBoxLightRGBA[2]);
        Win3DBegin(WIN3D_LINES);
        if (m_VisibleRows >= 0)
        {
            int offset = 0;
            int rule = 0;
            do
            {
                bottom = (float)((double)offset + top);
                Win3DVertex3f(left, bottom, 0.0f);
                Win3DVertex3f(right, bottom, 0.0f);
                ++rule;
                offset += lineHeight;
            } while (rule <= m_VisibleRows);
        }
        Win3DEnd();
    }

    Win3DPopProjection();
    DrawChildren();
}

void CUIListBoxBase::MouseOver(Vector const* /*Ray*/)
{
    // LAB_0059c8b0 (RET 4).
    m_Timer894 = 10.0f;
    m_Timer890 = 10.0f;
}

bool CUIListBoxBase::MouseEvent(Win3DMouseEvent const* event)
{
    // FUN_005a2710 (RET 4): a button event (-1) that is not kind 1 selects the hovered row and
    // tells the parent -- 0xf001 for kind 2, 0xf002 for kind 3 -- with the row's text and index.
    if (m_Selectable == 0)
        return false;
    if (event->Action == WIN3D_MOUSE_RELEASE)
        return false;
    if (event->Button != WIN3D_MOUSE_LEFT)
        return false;

    m_SelectedIndex = m_HoverIndex;
    if (m_HoverIndex >= m_ItemCount)
        m_SelectedIndex = -1;
    if (m_Parent == nullptr)
        return false;

    wchar_t const* text = nullptr;
    int const selected = m_SelectedIndex;
    if (selected >= 0 && selected < m_ItemCount && selected < 0x100 && m_Items[selected] != nullptr)
        text = m_Items[selected]->GetTextBuffer();

    unsigned const textArg = (unsigned)reinterpret_cast<uintptr_t>(text);
    if (event->Action == WIN3D_MOUSE_PRESS)
    {
        m_Parent->ProcessMessage(WIN_MSG_PRESS, textArg, (unsigned)m_SelectedIndex);
        return true;
    }
    if (event->Action == WIN3D_MOUSE_DOUBLE_CLICK)
    {
        m_Parent->ProcessMessage(WIN_MSG_DOUBLE_CLICK, textArg, (unsigned)m_SelectedIndex);
        return true;
    }
    return false;
}

void CUIListBoxBase::SetRowText(int index, wchar_t const* text)
{
    if (m_Items[index] == nullptr)
        m_Items[index] = new CFontStringChild();
    CFontStringChild* const row = m_Items[index];
    if (row == nullptr)
        return;
    row->BindFont(m_Font);
    row->SetText(text);
}

bool CUIListBoxBase::SetItemText(int index, wchar_t const* text)
{
    // FUN_005a1eb0 (RET 8).
    if (index >= m_ItemCount)
        return false;
    if (index >= 0x100)
        return false;
    SetRowText(index, text);
    return true;
}

int CUIListBoxBase::GetItemData(int index)
{
    // FUN_005a1f20 (RET 4).
    if (index == -1)
        return 0;
    if (index >= m_ItemCount)
        return 0;
    if (index >= 0x100)
        return 0;
    return m_ItemData[index];
}

int CUIListBoxBase::AddItem(wchar_t const* text, int data)
{
    // FUN_005a1f50 (RET 8).
    int const index = m_ItemCount;
    if (index >= 0x100)
        return -1;
    m_ItemCount = index + 1;
    if (index < m_ItemCount && index < 0x100)
        SetRowText(index, text);
    if (index < m_ItemCount && index < 0x100)
        m_ItemData[index] = data;
    return index;
}
