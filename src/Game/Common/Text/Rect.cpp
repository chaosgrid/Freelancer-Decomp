// Rect, and the conversions between Rect, ViewRect and the Windows RECT.
//
// Retail: Common.dll.

#include "Common/RichText.h"

#include <windows.h> // RECT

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
    Left = inLeft;
    Top = inTop;
    RectWidth = (inRight - inLeft) + 1;
    RectHeight = (inBottom - inTop) + 1;
}

int Rect::Rightmost() const
{
    return Left + RectWidth - 1;
}

int Rect::Bottommost() const
{
    return Top + RectHeight - 1;
}

int Rect::Area() const
{
    return RectWidth * RectHeight;
}

bool Rect::Null() const
{
    if (RectWidth != 0 && RectHeight != 0)
    {
        return false;
    }
    return true;
}

bool Rect::Nonnull() const
{
    if (RectWidth > 0 && RectHeight > 0)
    {
        return true;
    }
    return false;
}

int Rect::Leftmost() const
{
    return Left;
}

int Rect::Topmost() const
{
    return Top;
}

int Rect::Width() const
{
    return RectWidth;
}

int Rect::Height() const
{
    return RectHeight;
}

// Retail: 0x0631e2a0
void Rect::GetCenter(int* outX, int* outY) const
{
    // Truncating signed division of (2 * Left + RectWidth - 1); Left + RectWidth / 2 differs by
    // 1 for even sizes.
    if (outX)
    {
        *outX = (2 * Left + RectWidth - 1) / 2;
    }
    if (outY)
    {
        *outY = (2 * Top + RectHeight - 1) / 2;
    }
}

// Retail: 0x0631e2e0
bool Rect::PointIsInside(int x, int y) const
{
    if (x >= Left && x < Left + RectWidth && y >= Top && y < Top + RectHeight)
    {
        return true;
    }
    return false;
}

// Retail: 0x0631e320
bool operator==(Rect const& a, Rect const& b)
{
    // Two null rects compare equal regardless of their other fields.
    bool const fieldsEqual = (a.Left == b.Left) && (a.Top == b.Top) &&
                              (a.RectWidth == b.RectWidth) && (a.RectHeight == b.RectHeight);
    bool const bothNull = a.Null() && b.Null();
    return fieldsEqual || bothNull;
}

// Retail: 0x0631e390
bool operator!=(Rect const& a, Rect const& b)
{
    // Not !(a == b): the "non-empty" test here is > 0 where operator== uses != 0, which differs
    // for a negative RectWidth or RectHeight.
    bool const fieldsDiffer = (a.Left != b.Left) || (a.Top != b.Top) ||
                               (a.RectWidth != b.RectWidth) || (a.RectHeight != b.RectHeight);
    bool const aNonEmpty = (a.RectWidth > 0) && (a.RectHeight > 0);
    bool const bNonEmpty = (b.RectWidth > 0) && (b.RectHeight > 0);
    return fieldsDiffer && (aNonEmpty || bNonEmpty);
}

// Retail: 0x0631e5f0
ViewRect __cdecl RectToViewRect(Rect const& in)
{
    // Right/Bottom are inclusive.
    ViewRect out;
    out.Left = in.Left;
    out.Top = in.Top;
    out.Right = in.RectWidth + in.Left - 1;
    out.Bottom = in.RectHeight + in.Top - 1;
    return out;
}

// Retail: 0x0631e620
Rect __cdecl ViewRectToRect(ViewRect const& in)
{
    // The exact inverse.
    Rect out;
    out.Left = in.Left;
    out.Top = in.Top;
    out.RectWidth = in.Right - in.Left + 1;
    out.RectHeight = in.Bottom - in.Top + 1;
    return out;
}

// Retail: 0x0631e580
tagRECT __cdecl RectToRECT(Rect const& in)
{
    // -2, where RectToViewRect uses -1.
    tagRECT out;
    out.left = in.Left;
    out.top = in.Top;
    out.right = in.Left + in.RectWidth - 2;
    out.bottom = in.Top + in.RectHeight - 2;
    return out;
}

// Retail: 0x0631e5b0
Rect __cdecl RECTToRect(tagRECT const& in)
{
    // +2, the inverse of RectToRECT.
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
