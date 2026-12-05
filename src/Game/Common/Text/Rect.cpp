// Rect, and the conversions between Rect, ViewRect and the Windows RECT.
//
// Retail: Common.dll.

#include "Common/RichText.h"

Rect::Rect()
{
    m_Left = 0;
    m_Top = 0;
    m_Width = 0;
    m_Height = 0;
}

Rect::Rect(int inLeft, int inTop, int inWidth, int inHeight)
{
    m_Left = inLeft;
    m_Top = inTop;
    m_Width = inWidth;
    m_Height = inHeight;
}

void Rect::Clear()
{
    m_Left = 0;
    m_Top = 0;
    m_Width = 0;
    m_Height = 0;
}

void Rect::Init(int inLeft, int inTop, int inWidth, int inHeight)
{
    m_Left = inLeft;
    m_Top = inTop;
    m_Width = inWidth;
    m_Height = inHeight;
}

void Rect::InitFromLtrb(int inLeft, int inTop, int inRight, int inBottom)
{
    // RVA 0x81590
    m_Left = inLeft;
    m_Top = inTop;
    m_Width = (inRight - inLeft) + 1;
    m_Height = (inBottom - inTop) + 1;
}

int Rect::Rightmost() const
{
    // RVA 0x815C0
    return m_Left + m_Width - 1;
}

int Rect::Bottommost() const
{
    // RVA 0x815D0
    return m_Top + m_Height - 1;
}

int Rect::Area() const
{
    // RVA 0x815E0
    return m_Width * m_Height;
}

bool Rect::Null() const
{
    // RVA 0x815F0
    if (m_Width != 0 && m_Height != 0)
    {
        return false;
    }
    return true;
}

bool Rect::Nonnull() const
{
    // RVA 0x81610
    if (m_Width > 0 && m_Height > 0)
    {
        return true;
    }
    return false;
}

int Rect::Leftmost() const
{
    // RVA 0x01D90
    return m_Left;
}

int Rect::Topmost() const
{
    // RVA 0x71AD0
    return m_Top;
}

int Rect::Width() const
{
    // RVA 0x466A0
    return m_Width;
}

int Rect::Height() const
{
    // RVA 0x3FB90
    return m_Height;
}

void Rect::GetCenter(int* outX, int* outY) const
{
    // RVA 0xBE2A0. Truncating signed division of (2*Left + Width - 1), NOT Left + Width / 2:
    // they differ by 1 for even sizes.
    if (outX)
    {
        *outX = (2 * m_Left + m_Width - 1) / 2;
    }
    if (outY)
    {
        *outY = (2 * m_Top + m_Height - 1) / 2;
    }
}

bool Rect::PointIsInside(int x, int y) const
{
    // RVA 0xBE2E0
    if (x >= m_Left && x < m_Left + m_Width && y >= m_Top && y < m_Top + m_Height)
    {
        return true;
    }
    return false;
}

bool operator==(Rect const& a, Rect const& b)
{
    // RVA 0xBE320. Two null rects compare equal regardless of their other fields.
    bool const fieldsEqual = (a.m_Left == b.m_Left) && (a.m_Top == b.m_Top) &&
                              (a.m_Width == b.m_Width) && (a.m_Height == b.m_Height);
    bool const bothNull = a.Null() && b.Null();
    return fieldsEqual || bothNull;
}

bool operator!=(Rect const& a, Rect const& b)
{
    // RVA 0xBE390. Not !(A==B): the "non-empty" test here is > 0 where operator== uses != 0,
    // which differs for a negative Width or Height.
    bool const fieldsDiffer = (a.m_Left != b.m_Left) || (a.m_Top != b.m_Top) ||
                               (a.m_Width != b.m_Width) || (a.m_Height != b.m_Height);
    bool const aNonEmpty = (a.m_Width > 0) && (a.m_Height > 0);
    bool const bNonEmpty = (b.m_Width > 0) && (b.m_Height > 0);
    return fieldsDiffer && (aNonEmpty || bNonEmpty);
}

ViewRect __cdecl RectToViewRect(Rect const& in)
{
    // 0631e5f0. Right/Bottom are inclusive.
    ViewRect out;
    out.left = in.m_Left;
    out.top = in.m_Top;
    out.right = in.m_Width + in.m_Left - 1;
    out.bottom = in.m_Height + in.m_Top - 1;
    return out;
}

Rect __cdecl ViewRectToRect(ViewRect const& in)
{
    // 0631e620, the exact inverse.
    Rect out;
    out.m_Left = in.left;
    out.m_Top = in.top;
    out.m_Width = in.right - in.left + 1;
    out.m_Height = in.bottom - in.top + 1;
    return out;
}

tagRECT __cdecl RectToRECT(Rect const& in)
{
    // 0631e580. Retail: -2, not the -1 of Rect_to_ViewRect.
    tagRECT out;
    out.left = in.m_Left;
    out.top = in.m_Top;
    out.right = in.m_Left + in.m_Width - 2;
    out.bottom = in.m_Top + in.m_Height - 2;
    return out;
}

Rect __cdecl RECTToRect(tagRECT const& in)
{
    // 0631e5b0. Retail: +2, the inverse of Rect_to_RECT.
    Rect out;
    out.m_Left = in.left;
    out.m_Top = in.top;
    out.m_Width = in.right - in.left + 2;
    out.m_Height = in.bottom - in.top + 2;
    return out;
}

COMMON_API Rect __cdecl RectIntersect(Rect const& a, Rect const& b)
{
    int aLeft = a.m_Left;
    int bLeft = b.m_Left;
    int aRight = aLeft - 1 + a.m_Width;
    int bRight = bLeft - 1 + b.m_Width;

    int outLeft = (aLeft >= bLeft) ? aLeft : bLeft;
    int outRight = (aRight <= bRight) ? aRight : bRight;

    if (outLeft <= outRight)
    {
        int aTop = a.m_Top;
        int bTop = b.m_Top;
        int aBottom = aTop - 1 + a.m_Height;
        int bBottom = bTop - 1 + b.m_Height;

        int outTop = (aTop >= bTop) ? aTop : bTop;
        int outBottom = (aBottom <= bBottom) ? aBottom : bBottom;

        if (outTop <= outBottom)
        {
            Rect out;
            out.m_Left = outLeft;
            out.m_Top = outTop;
            out.m_Width = outRight - outLeft + 1;
            out.m_Height = outBottom - outTop + 1;
            return out;
        }
    }

    Rect out;
    out.m_Left = 0;
    out.m_Top = 0;
    out.m_Width = 0;
    out.m_Height = 0;
    return out;
}

COMMON_API Rect __cdecl RectUnion(Rect const& a, Rect const& b)
{
    if (a.m_Width == 0 || a.m_Height == 0)
    {
        return b;
    }

    if (b.m_Width != 0 && b.m_Height != 0)
    {
        int aLeft = a.m_Left;
        int aRight = aLeft - 1 + a.m_Width;
        int aTop = a.m_Top;
        int aBottom = aTop - 1 + a.m_Height;

        int bLeft = b.m_Left;
        int bRight = bLeft - 1 + b.m_Width;
        int bTop = b.m_Top;
        int bBottom = bTop - 1 + b.m_Height;

        int outLeft = (aLeft < bLeft) ? aLeft : bLeft;
        int outRight = (aRight > bRight) ? aRight : bRight;
        int outTop = (aTop < bTop) ? aTop : bTop;
        int outBottom = (aBottom > bBottom) ? aBottom : bBottom;

        Rect out;
        out.m_Left = outLeft;
        out.m_Top = outTop;
        out.m_Width = outRight - outLeft + 1;
        out.m_Height = outBottom - outTop + 1;
        return out;
    }

    return a;
}
