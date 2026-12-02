// TextWin: creation, hit test, drawing and text setting of a single Font::String window.
// Declared in text_win.h.
//
// Retail: freelancer.exe, class TextWin.

#include "Interface/text_win.h"

#include "common_misc.h"
#include "Common/Fonts/font_atlas.h"
#include "Common/Fonts/font_imp.h"
#include "Core/game_options.h"
#include "NeuroNet/Controls/nn_ui_pulse.h"
#include "Space/Cameras/space_camera.h"

#include <math.h>
#include <string.h>

CTextWin::CTextWin()
{
    // Inlined into every derived ctor in retail.
    m_ColorIdle = 0;
    m_ColorPulse = 0;
    m_ColorD4 = 0;
    m_BackgroundColor = 0;
    m_ColorInactive = 0;
}

CTextWin::~CTextWin()
{
    // FUN_005a1af0: the text cleared and the Win3D Destroy body inlined.
    m_Text.ClearContents();
    m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    for (CWin3D* child = childHead; child != nullptr; child = child->nextSibling)
        child->Destroy();
    Win3DUnregister(this);
}

bool CTextWin::HitTest(Vector const* ray)
{
    // FUN_004b51d0: the ray's point at this object's depth must sit inside [x, x + width] and
    // [y - height, y]. The y product is rounded to float; the x difference stays double.
    double const t = (double)m_Position.z / ray->z;
    float const pointY = (float)(t * ray->y);
    double const deltaX = t * ray->x - m_Position.x;
    if (deltaX < 0.0)
        return false;
    if (!(deltaX <= m_Width))
        return false;
    double const deltaY = (double)m_Position.y - pointY;
    if (deltaY < 0.0)
        return false;
    if (!(deltaY <= m_Height))
        return false;
    return true;
}

bool CTextWin::Create(CWin3D* newParent, void* /*Data*/)
{
    // FUN_004b5180 (RET 8).
    Win3DReparent(this, newParent);
    Win3DRegister(this);
    m_Flags = (unsigned char)((m_Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    InitTextDefaults();
    m_Width = 0.1f;
    m_Height = 0.1f;
    return true;
}

void CTextWin::Destroy()
{
    // FUN_005a1c10.
    m_Text.ClearContents();
    m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    for (CWin3D* child = childHead; child != nullptr; child = child->nextSibling)
        child->Destroy();
    Win3DUnregister(this);
}

void CTextWin::Draw()
{
    // FUN_005a1d40.
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if ((m_Flags & WIN3D_VISIBLE) == 0)
        return;

    m_Bounds[3] = -m_Height;
    m_Bounds[0] = 0.0f;
    m_Bounds[2] = m_Width;
    m_Bounds[1] = 0.0f;

    // Under the mouse the pulse built around m_ColorPulse; otherwise the idle colour, or the
    // inactive colour when +0xe6 is clear. The pulse is computed either way.
    bool const hover = Win3DGetHover() == this;
    unsigned long pulsed = 0;
    NNUIPulseBlendFromARGB(&pulsed, m_ColorPulse);
    unsigned long const* color = &m_ColorInactive;
    if (m_Enabled != 0)
        color = hover ? &pulsed : &m_ColorIdle;
    FontAtlasSetDrawColor((unsigned)(*color));

    float screenWidth = 0.0f;
    float screenHeight = 0.0f;
    TextWinProjectExtent(m_Width, m_Height, m_Position.z, &screenWidth, &screenHeight);
    float screenX = 0.0f;
    float screenY = 0.0f;
    TextWinProjectPoint(&m_Position, &screenX, &screenY);

    FontStringDrawOrigin origin;
    origin.m_X = screenX;
    origin.m_Y = screenY;
    origin.m_Scale = screenWidth;
    origin.m_Height = screenHeight;
    origin.m_HAlign = m_HAlign;
    origin.m_VAlign = 0;
    origin.DrawChildren(&m_Text, 0.0f, 0.0f);
}

void CTextWin::SetText(wchar_t const* newText)
{
    // LAB_005a1cb0.
    m_Text.SetText(newText);
}

void CTextWin::InitTextDefaults()
{
    // FUN_005a1c50.
    m_FlagE0 = 0;
    m_FlagE3 = 0;
    m_DrawBackground = 0;
    m_FlagE2 = 1;
    m_Enabled = 1;
    m_HAlign = 0;
    m_TextScale = 0.002f; // DAT_005e5f88
    m_ColorIdle = g_NNPaletteCyan;
    m_ColorPulse = g_NNPaletteAmber;
    m_ColorInactive = g_NNPaletteGrey;
}

void CTextWin::SetFont(char const* fontName, float scale)
{
    // FUN_005a1cc0.
    IFont* const font = FindMenuFontImp(fontName);
    if (m_Text.m_FontIface != font)
    {
        // The call does not look at the child slot's kind byte: a m_FontString child binds the
        // font (LAB_004148b0), a NumberString child takes it as its face key (FUN_00414fb0);
        // both are slot +8.
        m_Text.m_FontIface = font;
        for (unsigned index = 0;
             m_Text.m_ChildBegin != nullptr &&
             index < (unsigned)(m_Text.m_ChildEnd - m_Text.m_ChildBegin);
             ++index)
        {
            m_Text.m_ChildBegin[index].child->BindFont(m_Text.m_FontIface);
        }
        m_Text.m_LayoutGen = 0;
    }
    m_TextScale = scale;
}

void TextWinProjectExtent(float width, float height, float z, float* outWidth,
                          float* outHeight)
{
    // FUN_004176c0. A depth closer than 0.001 (DAT_005c75f8) is taken as 1.0.
    CSpaceCamera const* const cam = Win3DGetCamera();
    double depth = fabs(static_cast<double>(z));
    if (depth < 0.001)
        depth = 1.0;
    double const nearOverDepth = static_cast<double>(cam->m_ZNear) / depth;
    double const invNear = 1.0 / static_cast<double>(cam->m_ZNear);
    *outWidth = static_cast<float>(static_cast<double>(cam->m_XScale) * invNear * nearOverDepth *
                                   width);
    *outHeight = static_cast<float>(-(invNear * cam->m_YScale * nearOverDepth * height));
}

void TextWinProjectPoint(Vector const* world, float* outX, float* outY)
{
    // FUN_00417730.
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    if (AsCamera(Win3DGetCamera())->Project(&x, &y, &z, world) == 0)
    {
        x = 0.0f;
        y = 0.0f;
    }
    *outX = x;
    *outY = y;
}
