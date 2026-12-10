// Implementation of CImeUiFont: creating the GDI font from a LOGFONT, measuring text, and drawing
// through the owning input box.
//
// IMEUI_GetTextExtent picks the wide or the multi-byte GDI call by Windows platform, as retail
// does.
//
// Retail: imeui.dll, class CImeUiFont.

#include "IMEUIFont.h"
#include <cstring>
#include <cwchar>
#include <vector>

// Caret prefixes use an explicit count, not NUL termination.
// Retail: 0x067120f0
BOOL IMEUI_GetTextExtent(HDC dc, const wchar_t* text, int count, SIZE* size)
{
    static bool checked = false;
    static bool windowsNt = false;
    if (!checked)
    {
        checked = true;
        OSVERSIONINFOW version;
        version.dwOSVersionInfoSize = sizeof(version);
        #pragma warning(suppress: 4996) // Retail platform branch uses GetVersionExW.
        GetVersionExW(&version);
        windowsNt = version.dwPlatformId == VER_PLATFORM_WIN32_NT;
    }
    if (windowsNt)
        return GetTextExtentPoint32W(dc, text, count, size);
    int const byteCount = WideCharToMultiByte(CP_ACP, 0, text, count, nullptr, 0, nullptr, nullptr);
    if (byteCount == 0)
    {
        if (text == nullptr || *text != 0)
            return FALSE;
        return GetTextExtentPoint32A(dc, "", 0, size);
    }
    std::vector<char> buffer(byteCount);
    WideCharToMultiByte(CP_ACP, 0, text, count, buffer.data(), byteCount, nullptr, nullptr);
    return GetTextExtentPoint32A(dc, buffer.data(), byteCount, size);
}

CImeUiFont::CImeUiFont(IMEInputBox* owner)
    : m_HDC(nullptr), m_Font(nullptr), m_Dirty(false), m_Color(0), m_X(0), m_Y(0), m_Owner(owner)
{
    memset(&m_LogFont, 0, sizeof(m_LogFont));
}

// DeleteObject is called for the DC too, as in the original.
// Retail: 0x06712440
CImeUiFont::~CImeUiFont()
{
    if (m_HDC != nullptr)
        SelectObject(m_HDC, nullptr);
    if (m_Font != nullptr)
        DeleteObject(m_Font);
    if (m_HDC != nullptr)
        DeleteObject(m_HDC);
}

// The old DC goes to DeleteObject as well, as in the original.
void CImeUiFont::UpdateFont()
{
    if (!m_Dirty)
        return;

    if (m_Font != nullptr)
        DeleteObject(m_Font);
    if (m_HDC != nullptr)
        DeleteObject(m_HDC);
    m_HDC = CreateCompatibleDC(nullptr);
    m_Font = CreateFontIndirectA(&m_LogFont);
    SelectObject(m_HDC, m_Font);
    m_Dirty = false;
}

void CImeUiFont::SetLogFont(const LOGFONTA* font)
{
    if (memcmp(&m_LogFont, font, sizeof(m_LogFont)) != 0)
    {
        m_LogFont = *font;
        m_Dirty = true;
    }
}

void CImeUiFont::SetHeight(int height)
{
    int const negativeHeight = -height;
    if (m_LogFont.lfHeight != negativeHeight)
    {
        m_LogFont.lfHeight = negativeHeight;
        m_Dirty = true;
    }
}

void CImeUiFont::SetColor(unsigned inColor)
{
    m_Color = inColor;
}

void CImeUiFont::SetPosition(int inX, int inY)
{
    m_X = inX;
    m_Y = inY;
}

void CImeUiFont::GetTextExtent(const wchar_t* text, int* width, int* height)
{
    *width = 0;
    *height = 0;
    if (text == nullptr || *text == 0)
        return;
    UpdateFont();
    if (m_HDC == nullptr || m_Font == nullptr)
        return;

    SIZE size;
    if (IMEUI_GetTextExtent(m_HDC, text, lstrlenW(text), &size))
    {
        *width = size.cx;
        *height = size.cy;
    }
}

void CImeUiFont::Draw(const wchar_t* text)
{
    UpdateFont();
    m_Owner->DrawString(m_X, m_Y, m_Color, text);
}

HFONT CImeUiFont::GetHFont()
{
    UpdateFont();
    return m_Font;
}

const LOGFONTA* CImeUiFont::GetLogFont() const
{
    return &m_LogFont;
}
