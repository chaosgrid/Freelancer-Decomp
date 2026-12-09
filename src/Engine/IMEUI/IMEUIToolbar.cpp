// Draws the IME on/off symbol: a circle built from sixteen screen-space vertices and the symbol
// glyph, placed according to the appearance's symbol position.
//
// IMEUI_RenderToolbar is called by IMEUI_Render in IMEUICore.cpp.
//
// Retail: imeui.dll.

#include "IMEUICore.h"
#include <cmath>

// Variables local to this file.
namespace
{
    double g_ToolbarLastTick = 0.0; // written only by IMEUI_RenderToolbar
    unsigned g_ToolbarPhase = 0;
} // namespace

void IMEUI_RenderToolbar(const IMEUIAPPEARANCE& appearance, const RECT& bounding,
                        int screenWidth, int screenHeight, const IMEState& state,
                        const DWORD& language, const wchar_t* const& symbol)
{
    const bool active = state != 0;
    const float diameter = (float)appearance.SymbolHeight;
    const double radius = (double)diameter * 0.5;
    IMEToolbarVertex vertices[16] = {};
    // The screen dimensions are converted as unsigned, as in the original.
    const double width = (unsigned)screenWidth;
    const double height = (unsigned)screenHeight;
    switch (appearance.SymbolPosition)
    {
    case IME_SYMBOL_BESIDE_INPUT:
        // Right side on greater/equal; less or unordered takes the left.
        if (width >= (double)diameter + bounding.right + 4.0)
            vertices[0].x = (float)(((double)bounding.right - radius) + diameter + 4.0);
        else
            vertices[0].x = (float)((double)diameter * -0.5 + bounding.left - 4.0);
        vertices[0].y = (float)((double)bounding.bottom - (appearance.SymbolHeight >> 1));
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
    vertices[0].Rhw = 1.0f;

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

    const float angleStep = 0.4487989246845245361328125f; // 2*pi/14
    unsigned step = active ? g_ToolbarPhase : 0;
    for (unsigned index = 1; index < 16; ++index, ++step)
    {
        const double angle = (double)step * angleStep;
        // Radius and angle stay double; each final coordinate is rounded to float once.
        vertices[index].x = (float)(radius * std::cos(angle) + vertices[0].x);
        vertices[index].y = (float)(radius * std::sin(angle) + vertices[0].y);
        vertices[index].Rhw = 1.0f;
    }
    const unsigned alpha = (unsigned)appearance.SymbolAlpha << 24;
    vertices[0].Color = alpha + 0xffffff;
    const unsigned rainbow[15] = {
        0xff0000, 0xff3000, 0xff6000, 0xff9000, 0xffc000,
        0xffff00, 0xc0ff00, 0x90ff00, 0x60ff00, 0x30c0ff,
        0x00a0ff, 0x3090ff, 0x6060ff, 0x9030ff, 0xc000ff
    };
    for (unsigned index = 1; index < 16; ++index)
    {
        unsigned color;
        if (appearance.SymbolOnColor == 0 && active) color = rainbow[index - 1];
        else color = active ? appearance.SymbolOnColor : appearance.SymbolOffColor;
        vertices[index].Color = alpha + color;
    }
    g_DrawFan(vertices, 16);

    // SymbolHeight is read again after the callback; the Korean test uses the primary language
    // id (language & 0x3ff).
    double fontHeight = (double)appearance.SymbolHeight * 0.625f;
    if ((language & 0x3ff) == LANG_KOREAN && active) fontHeight *= 0.800000011920928955078125f;
    CImeUiFont_Base* font = appearance.SymbolFont;
    if (!font) return;
    fontHeight *= 1.33333337306976318359375f;
    font->SetHeight((int)fontHeight); // truncates
    appearance.SymbolFont->SetColor(((unsigned)appearance.SymbolAlpha << 24) | appearance.SymbolBackgroundColor);
    const wchar_t* text = state == IME_STATE_ON ? symbol : L"A";
    int textWidth;
    int textHeight;
    appearance.SymbolFont->GetTextExtent(text, &textWidth, &textHeight);
    // The extents are halved as unsigned; each center coordinate is truncated to int before the
    // half extent is subtracted.
    const int x = (int)vertices[0].x - ((unsigned)textWidth >> 1);
    const int y = (int)vertices[0].y - ((unsigned)textHeight >> 1);
    appearance.SymbolFont->SetPosition(x, y);
    appearance.SymbolFont->Draw(text);
}
