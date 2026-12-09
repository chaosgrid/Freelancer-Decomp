// FLImeInputBox: resizing, text write-back and composition drawing. Declared in
// FLIMEInputBox.h.
//
// Retail: freelancer.exe, class FLImeInputBox.

#include "FLIMEInputBox.h"

#include "ClientIMEFocus.h"   // ClientConfirmPlayerFont, ClientIme*Key, ClientIMESwapFontMaterialKey
#include "Common/Fonts/IFont.h"               // IFont::GetLogFont
#include "Common/Fonts/FontAtlas.h"         // FontAtlasSetDrawColor (FUN_00417780)
#include "Common/Fonts/FontString.h"        // CFontStringChild, FontStringDrawOrigin
#include "Interface/Controls/RichDisplay.h"      // RichTextEditWin::SetText
#include "Common/Graphics/ScreenQuadState.h"  // ScreenQuadFlush (FUN_00403ea0)

#include "DALib/DALib.h"              // DALib::g_Pipeline
#include "Render/IRenderPipeline.h"

CFLIMEInputBox::CFLIMEInputBox(CRichTextEditWin* inOwner)
    // FUN_00564280.
    : IMEInputBox(ClientConfirmPlayerFont()->GetLogFont())
    , m_Owner(inOwner)
    , m_TextString(nullptr)
    , m_CompositionString(nullptr)
{
    m_TextString = new CFontStringChild();
    m_TextString->BindFont(ClientConfirmPlayerFont());
    m_TextString->SetShadow(0);
    m_CompositionString = new CFontStringChild();
    m_CompositionString->BindFont(ClientConfirmPlayerFont());
    m_CompositionString->SetShadow(0);
}

CFLIMEInputBox::~CFLIMEInputBox()
{
    // FUN_005641f0.
    if (m_TextString != nullptr)
        m_TextString->Release();
    if (m_CompositionString != nullptr)
        m_CompositionString->Release();
}

void CFLIMEInputBox::Resize(const RECT* rect)
{
    // LAB_005643c0.
    RECT local;
    local.left = 0;
    local.top = 0;
    local.right = rect->right;
    local.bottom = rect->bottom;
    IMEInputBox::Resize(&local);
}

void CFLIMEInputBox::UpdatedText(const unsigned short* rawText)
{
    // LAB_00564390.
    wchar_t const* const text = reinterpret_cast<wchar_t const*>(rawText);
    m_Owner->SetText(text, nullptr);
    m_CompositionString->SetText(text);
}

void CFLIMEInputBox::Draw(void* /*pContext*/)
{
    // LAB_0053e4a0.
}

void CFLIMEInputBox::DrawString(int x, int y, unsigned color, const wchar_t* text)
{
    // FUN_005643f0 (RET 0x10).
    unsigned previousKey = 0;
    ClientIMESwapFontMaterialKey(&previousKey, (unsigned)ClientIMETextKey());

    // The composed text's width comes off X.
    int size[2];
    m_CompositionString->GetSize(size);
    int const left = x - size[0];

    // 0xAARRGGBB -> R, G, B, A in memory.
    unsigned char rgba[4];
    rgba[0] = (unsigned char)((color >> 16) & 0xff);
    rgba[1] = (unsigned char)((color >> 8) & 0xff);
    rgba[2] = (unsigned char)(color & 0xff);
    rgba[3] = (unsigned char)((color >> 24) & 0xff);
    unsigned packed = 0;
    packed |= (unsigned)rgba[0];
    packed |= (unsigned)rgba[1] << 8;
    packed |= (unsigned)rgba[2] << 16;
    packed |= (unsigned)rgba[3] << 24;
    FontAtlasSetDrawColor(packed);

    m_TextString->SetText(text);

    // The sums convert as unsigned 32-bit values. Retail's origin record tail is stack residue;
    // the port's Paint reads X and Y only, so the rest is zero.
    unsigned const sumX = (unsigned)GetMarginX() + (unsigned)left;
    unsigned const sumY = (unsigned)GetMarginY() + (unsigned)y;
    FontStringDrawOrigin origin;
    origin.x = (float)(double)sumX;
    origin.y = (float)(double)sumY;
    origin.Scale = 0.0f;
    origin.Height = 0.0f;
    origin.HorizontalAlign = FONT_ALIGN_START;
    origin.VerticalAlign = FONT_ALIGN_START;
    m_TextString->Paint(&origin, 0.0f, 0.0f);

    unsigned discard = 0;
    ClientIMESwapFontMaterialKey(&discard, previousKey);
    ScreenQuadFlush(DALib::g_Pipeline, ClientIMEBackgroundKey());
    ScreenQuadFlush(DALib::g_Pipeline, ClientIMETextKey());
}
