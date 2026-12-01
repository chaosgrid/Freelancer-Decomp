// FLImeInputBox: resizing, text write-back and composition drawing. Declared in
// fl_ime_input_box.h.
//
// Retail: freelancer.exe, class FLImeInputBox.

#include "Interface/fl_ime_input_box.h"

#include "Interface/client_ime_focus.h"   // ClientConfirmPlayerFont, ClientIme*Key, ClientImeSwapFontMaterialKey
#include "Common/Fonts/font.h"               // IFont::GetLogFont
#include "Common/Fonts/font_atlas.h"         // FontAtlasSetDrawColor (FUN_00417780)
#include "Common/Fonts/font_string.h"        // FontStringChild, FFontStringDrawOrigin
#include "Interface/rich_text_win.h"      // RichTextEditWin::SetText
#include "Common/Graphics/screen_quad_state.h"  // ScreenQuadFlush (FUN_00403ea0)

#include "DALib.h"              // DALib::g_Pipeline

FLImeInputBox::FLImeInputBox(RichTextEditWin* InOwner)
    // FUN_00564280.
    : IMEInputBox(ClientConfirmPlayerFont()->GetLogFont())
    , Owner(InOwner)
    , TextString(nullptr)
    , CompositionString(nullptr)
{
    TextString = new FontStringChild();
    TextString->BindFont(ClientConfirmPlayerFont());
    TextString->SetShadow(0);
    CompositionString = new FontStringChild();
    CompositionString->BindFont(ClientConfirmPlayerFont());
    CompositionString->SetShadow(0);
}

FLImeInputBox::~FLImeInputBox()
{
    // FUN_005641f0.
    if (TextString != nullptr)
        TextString->Release();
    if (CompositionString != nullptr)
        CompositionString->Release();
}

void FLImeInputBox::Resize(const RECT* pRect)
{
    // LAB_005643c0.
    RECT Local;
    Local.left = 0;
    Local.top = 0;
    Local.right = pRect->right;
    Local.bottom = pRect->bottom;
    IMEInputBox::Resize(&Local);
}

void FLImeInputBox::UpdatedText(const unsigned short* pText)
{
    // LAB_00564390.
    wchar_t const* const Text = reinterpret_cast<wchar_t const*>(pText);
    Owner->SetText(Text, nullptr);
    CompositionString->SetText(Text);
}

void FLImeInputBox::Draw(void* /*pContext*/)
{
    // LAB_0053e4a0.
}

void FLImeInputBox::DrawString(int X, int Y, unsigned Color, const wchar_t* Text)
{
    // FUN_005643f0 (RET 0x10).
    unsigned PreviousKey = 0;
    ClientImeSwapFontMaterialKey(&PreviousKey, (unsigned)ClientImeTextKey());

    // The composed text's width comes off X.
    int Size[2];
    CompositionString->GetSize(Size);
    int const Left = X - Size[0];

    // 0xAARRGGBB -> R, G, B, A in memory.
    unsigned char Rgba[4];
    Rgba[0] = (unsigned char)((Color >> 16) & 0xff);
    Rgba[1] = (unsigned char)((Color >> 8) & 0xff);
    Rgba[2] = (unsigned char)(Color & 0xff);
    Rgba[3] = (unsigned char)((Color >> 24) & 0xff);
    unsigned Packed = 0;
    Packed |= (unsigned)Rgba[0];
    Packed |= (unsigned)Rgba[1] << 8;
    Packed |= (unsigned)Rgba[2] << 16;
    Packed |= (unsigned)Rgba[3] << 24;
    FontAtlasSetDrawColor(Packed);

    TextString->SetText(Text);

    // The sums convert as unsigned 32-bit values. Retail's origin record tail is stack residue;
    // the port's Paint reads X and Y only, so the rest is zero.
    unsigned const SumX = (unsigned)m_dwMarginX + (unsigned)Left;
    unsigned const SumY = (unsigned)m_dwMarginY + (unsigned)Y;
    FFontStringDrawOrigin Origin;
    Origin.X = (float)(double)SumX;
    Origin.Y = (float)(double)SumY;
    Origin.Scale = 0.0f;
    Origin.Height = 0.0f;
    Origin.HAlign = 0;
    Origin.VAlign = 0;
    TextString->Paint(&Origin, 0.0f, 0.0f);

    unsigned Discard = 0;
    ClientImeSwapFontMaterialKey(&Discard, PreviousKey);
    ScreenQuadFlush(DALib::g_Pipeline, ClientImeBackgroundKey());
    ScreenQuadFlush(DALib::g_Pipeline, ClientImeTextKey());
}
