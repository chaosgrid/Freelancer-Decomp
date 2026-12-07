// Rect, and the conversions between Rect, ViewRect and the Windows RECT.
//
// Retail: Common.dll.

#include "Common/RichText.h"

Rect::Rect()
{
    Left = 0;
    Top = 0;
    RectWidth = 0;
    RectHeight = 0;
}

Rect::Rect(int inLeft, int inTop, int inWidth, int inHeight)
{
    Left = inLeft;
    Top = inTop;
    RectWidth = inWidth;
    RectHeight = inHeight;
}

void Rect::Clear()
{
    Left = 0;
    Top = 0;
    RectWidth = 0;
    RectHeight = 0;
}

void Rect::Init(int inLeft, int inTop, int inWidth, int inHeight)
{
    Left = inLeft;
    Top = inTop;
    RectWidth = inWidth;
    RectHeight = inHeight;
}

void Rect::InitFromLtrb(int inLeft, int inTop, int inRight, int inBottom)
{
    // RVA 0x81590
    Left = inLeft;
    Top = inTop;
    RectWidth = (inRight - inLeft) + 1;
    RectHeight = (inBottom - inTop) + 1;
}

int Rect::Rightmost() const
{
    // RVA 0x815C0
    return Left + RectWidth - 1;
}

int Rect::Bottommost() const
{
    // RVA 0x815D0
    return Top + RectHeight - 1;
}

int Rect::Area() const
{
    // RVA 0x815E0
    return RectWidth * RectHeight;
}

bool Rect::Null() const
{
    // RVA 0x815F0
    if (RectWidth != 0 && RectHeight != 0)
    {
        return false;
    }
    return true;
}

bool Rect::Nonnull() const
{
    // RVA 0x81610
    if (RectWidth > 0 && RectHeight > 0)
    {
        return true;
    }
    return false;
}

int Rect::Leftmost() const
{
    // RVA 0x01D90
    return Left;
}

int Rect::Topmost() const
{
    // RVA 0x71AD0
    return Top;
}

int Rect::Width() const
{
    // RVA 0x466A0
    return RectWidth;
}

int Rect::Height() const
{
    // RVA 0x3FB90
    return RectHeight;
}

void Rect::GetCenter(int* outX, int* outY) const
{
    // RVA 0xBE2A0. Truncating signed division of (2*Left + Width - 1), NOT Left + Width / 2:
    // they differ by 1 for even sizes.
    if (outX)
    {
        *outX = (2 * Left + RectWidth - 1) / 2;
    }
    if (outY)
    {
        *outY = (2 * Top + RectHeight - 1) / 2;
    }
}

bool Rect::PointIsInside(int x, int y) const
{
    // RVA 0xBE2E0
    if (x >= Left && x < Left + RectWidth && y >= Top && y < Top + RectHeight)
    {
        return true;
    }
    return false;
}

bool operator==(Rect const& a, Rect const& b)
{
    // RVA 0xBE320. Two null rects compare equal regardless of their other fields.
    bool const fieldsEqual = (a.Left == b.Left) && (a.Top == b.Top) &&
                              (a.RectWidth == b.RectWidth) && (a.RectHeight == b.RectHeight);
    bool const bothNull = a.Null() && b.Null();
    return fieldsEqual || bothNull;
}

bool operator!=(Rect const& a, Rect const& b)
{
    // RVA 0xBE390. Not !(A==B): the "non-empty" test here is > 0 where operator== uses != 0,
    // which differs for a negative Width or Height.
    bool const fieldsDiffer = (a.Left != b.Left) || (a.Top != b.Top) ||
                               (a.RectWidth != b.RectWidth) || (a.RectHeight != b.RectHeight);
    bool const aNonEmpty = (a.RectWidth > 0) && (a.RectHeight > 0);
    bool const bNonEmpty = (b.RectWidth > 0) && (b.RectHeight > 0);
    return fieldsDiffer && (aNonEmpty || bNonEmpty);
}

ViewRect __cdecl RectToViewRect(Rect const& in)
{
    // 0631e5f0. Right/Bottom are inclusive.
    ViewRect out;
    out.Left = in.Left;
    out.Top = in.Top;
    out.Right = in.RectWidth + in.Left - 1;
    out.Bottom = in.RectHeight + in.Top - 1;
    return out;
}

Rect __cdecl ViewRectToRect(ViewRect const& in)
{
    // 0631e620, the exact inverse.
    Rect out;
    out.Left = in.Left;
    out.Top = in.Top;
    out.RectWidth = in.Right - in.Left + 1;
    out.RectHeight = in.Bottom - in.Top + 1;
    return out;
}

tagRECT __cdecl RectToRECT(Rect const& in)
{
    // 0631e580. Retail: -2, not the -1 of Rect_to_ViewRect.
    tagRECT out;
    out.left = in.Left;
    out.top = in.Top;
    out.right = in.Left + in.RectWidth - 2;
    out.bottom = in.Top + in.RectHeight - 2;
    return out;
}

Rect __cdecl RECTToRect(tagRECT const& in)
{
    // 0631e5b0. Retail: +2, the inverse of Rect_to_RECT.
    Rect out;
    out.Left = in.left;
    out.Top = in.top;
    out.RectWidth = in.right - in.left + 2;
    out.RectHeight = in.bottom - in.top + 2;
    return out;
}

COMMON_API Rect __cdecl RectIntersect(Rect const& a, Rect const& b)
{
    int aLeft = a.Left;
    int bLeft = b.Left;
    int aRight = aLeft - 1 + a.RectWidth;
    int bRight = bLeft - 1 + b.RectWidth;

    int outLeft = (aLeft >= bLeft) ? aLeft : bLeft;
    int outRight = (aRight <= bRight) ? aRight : bRight;

    if (outLeft <= outRight)
    {
        int aTop = a.Top;
        int bTop = b.Top;
        int aBottom = aTop - 1 + a.RectHeight;
        int bBottom = bTop - 1 + b.RectHeight;

        int outTop = (aTop >= bTop) ? aTop : bTop;
        int outBottom = (aBottom <= bBottom) ? aBottom : bBottom;

        if (outTop <= outBottom)
        {
            Rect out;
            out.Left = outLeft;
            out.Top = outTop;
            out.RectWidth = outRight - outLeft + 1;
            out.RectHeight = outBottom - outTop + 1;
            return out;
        }
    }

    Rect out;
    out.Left = 0;
    out.Top = 0;
    out.RectWidth = 0;
    out.RectHeight = 0;
    return out;
}

COMMON_API Rect __cdecl RectUnion(Rect const& a, Rect const& b)
{
    if (a.RectWidth == 0 || a.RectHeight == 0)
    {
        return b;
    }

    if (b.RectWidth != 0 && b.RectHeight != 0)
    {
        int aLeft = a.Left;
        int aRight = aLeft - 1 + a.RectWidth;
        int aTop = a.Top;
        int aBottom = aTop - 1 + a.RectHeight;

        int bLeft = b.Left;
        int bRight = bLeft - 1 + b.RectWidth;
        int bTop = b.Top;
        int bBottom = bTop - 1 + b.RectHeight;

        int outLeft = (aLeft < bLeft) ? aLeft : bLeft;
        int outRight = (aRight > bRight) ? aRight : bRight;
        int outTop = (aTop < bTop) ? aTop : bTop;
        int outBottom = (aBottom > bBottom) ? aBottom : bBottom;

        Rect out;
        out.Left = outLeft;
        out.Top = outTop;
        out.RectWidth = outRight - outLeft + 1;
        out.RectHeight = outBottom - outTop + 1;
        return out;
    }

    return a;
}
