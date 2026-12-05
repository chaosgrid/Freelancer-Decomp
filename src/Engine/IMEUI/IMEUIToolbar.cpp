// Draws the IME on/off symbol: a circle built from sixteen screen-space vertices and the symbol
// glyph, placed according to the appearance's symbol position.
//
// IMEUI_RenderToolbar is called by IMEUI_Render in IMEUICore.cpp.
//
// Retail: imeui.dll.

#include "IMEUICore.h"
#include <cmath>

// FUN_06715600: sixteen 0x20-byte XYZRHW/color vertices, then the symbol font.
struct IMEToolbarVertex
{
    float x;
    float y;
    float z;
    float rhw;
    unsigned color;
    unsigned Reserved[3];
};
static_assert(sizeof(IMEToolbarVertex) == 0x20, "IME draw-fan vertex stride");

// Variables local to this file.
namespace
{
    double g_ToolbarLastTick = 0.0; // DAT_0671cee0; written only by this function.
    unsigned g_ToolbarPhase = 0;   // DAT_0671cfc0; zero-initialized retail .data.
} // namespace

void IMEUI_RenderToolbar(const IMEUIAPPEARANCE& appearance, const RECT& bounding,
                        int screenWidth, int screenHeight, const DWORD& state,
                        const DWORD& language, const wchar_t* const& symbol)
{
    const bool active = state != 0;
    const float diameter = (float)appearance.symbolHeight;
    const double radius = (double)diameter * 0.5;
    IMEToolbarVertex vertices[16] = {};
    // Retail loads the screen dimensions as unsigned (zero-extended qword FILD).
    const double width = (unsigned)screenWidth;
    const double height = (unsigned)screenHeight;
    switch (appearance.symbolPosition)
    {
    case IME_SYMBOL_BESIDE_INPUT:
        // Right side on greater/equal; less or unordered takes the left.
        if (width >= (double)diameter + bounding.right + 4.0)
            vertices[0].x = (float)(((double)bounding.right - radius) + diameter + 4.0);
        else
            vertices[0].x = (float)((double)diameter * -0.5 + bounding.left - 4.0);
        vertices[0].y = (float)((double)bounding.bottom - (appearance.symbolHeight >> 1));
        break;
    case IME_SYMBOL_TOP_LEFT:
        vertices[0].x = (float)(radius + 4.0);
        vertices[0].y = (float)(radius + 4.0);
        break;
    case IME_SYMBOL_TOP_RIGHT:
        vertices[0].x = (float)(width - (radius + 4.0));
        vertices[0].y = (float)(radius + 4.0);
        break;
    case IME_SYMBOL_BOTTOM_RIGHT:
        vertices[0].x = (float)(width - (radius + 4.0));
        vertices[0].y = (float)(height - (radius + 4.0));
        break;
    case IME_SYMBOL_BOTTOM_LEFT:
        vertices[0].x = (float)(radius + 4.0);
        vertices[0].y = (float)(height - (radius + 4.0));
        break;
    }
    vertices[0].rhw = 1.0f;

    if (active)
    {
        // <= or unordered skips; greater advances exactly once, without catch-up.
        if ((double)GetTickCount() - g_ToolbarLastTick > 250.0)
        {
            ++g_ToolbarPhase;
            g_ToolbarLastTick = (double)GetTickCount();
            if (g_ToolbarPhase > 13) g_ToolbarPhase = 0;
        }
    }
    else g_ToolbarPhase = 0;

    const float angleStep = 0.4487989246845245361328125f; // PE 0x3ee5c8f9
    unsigned step = active ? g_ToolbarPhase : 0;
    for (unsigned index = 1; index < 16; ++index, ++step)
    {
        const double angle = (double)step * angleStep;
        // Radius/angle stay double; FSTP dword rounds each final coordinate.
        vertices[index].x = (float)(radius * std::cos(angle) + vertices[0].x);
        vertices[index].y = (float)(radius * std::sin(angle) + vertices[0].y);
        vertices[index].rhw = 1.0f;
    }
    const unsigned alpha = (unsigned)appearance.symbolAlpha << 24;
    vertices[0].color = alpha + 0xffffff;
    const unsigned rainbow[15] = {
        0xff0000, 0xff3000, 0xff6000, 0xff9000, 0xffc000,
        0xffff00, 0xc0ff00, 0x90ff00, 0x60ff00, 0x30c0ff,
        0x00a0ff, 0x3090ff, 0x6060ff, 0x9030ff, 0xc000ff
    };
    for (unsigned index = 1; index < 16; ++index)
    {
        unsigned color;
        if (appearance.symbolOnColor == 0 && active) color = rainbow[index - 1];
        else color = active ? appearance.symbolOnColor : appearance.symbolOffColor;
        vertices[index].color = alpha + color;
    }
    g_DrawFan(vertices, 16);

    // Retail rereads symbolHeight after the callback, and uses Language&3ff.
    double fontHeight = (double)appearance.symbolHeight * 0.625f;
    if ((language & 0x3ff) == LANG_KOREAN && active) fontHeight *= 0.800000011920928955078125f;
    CImeUiFont_Base* font = appearance.symbolFont;
    if (!font) return;
    fontHeight *= 1.33333337306976318359375f;
    font->SetHeight((int)fontHeight); // retail ftol truncates.
    appearance.symbolFont->SetColor(((unsigned)appearance.symbolAlpha << 24) | appearance.symbolBackgroundColor);
    const wchar_t* text = state == 1 ? symbol : L"A";
    int textWidth;
    int textHeight;
    appearance.symbolFont->GetTextExtent(text, &textWidth, &textHeight);
    // SHR on extents is unsigned; each center coordinate goes through ftol
    // before subtracting the half extent (not rounding the difference).
    const int x = (int)vertices[0].x - ((unsigned)textWidth >> 1);
    const int y = (int)vertices[0].y - ((unsigned)textHeight >> 1);
    appearance.symbolFont->SetPosition(x, y);
    appearance.symbolFont->Draw(text);
}
