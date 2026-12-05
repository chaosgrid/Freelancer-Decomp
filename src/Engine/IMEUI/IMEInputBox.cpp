// The IME-aware input box: a CInputBox that registers with IMEFocus, owns a CImeUiFont, and
// switches the IME on and off with its focus.
//
// Declared in src/include/IMEUI/IMEUI.h; freelancer.exe derives its own box from it.
//
// Retail: imeui.dll, class IMEInputBox.

#include "IMEUI/IMEUI.h"
#include "IMEUIFont.h"
#include "IMEUICore.h"

IMEInputBox::IMEInputBox(const LOGFONTA* font)
    : CInputBox()
{
    m_Font = new CImeUiFont(this);
    IMEFocus* focus = IMEFocus::GetSingleton();
    if (focus)
    {
        UpdateAppearance();
        focus->RegisterInputBox(this);
    }
    if (font) SetFont(const_cast<LOGFONTA*>(font));
}

IMEInputBox::IMEInputBox(const IMEInputBox& other)
    : CInputBox(other), m_Font(other.m_Font)
{
}

IMEInputBox::~IMEInputBox()
{
    IMEFocus* focus = IMEFocus::GetSingleton();
    if (focus) focus->RemoveInputBox(this);
    delete m_Font;
    m_Font = NULL;
}

IMEInputBox& IMEInputBox::operator=(const IMEInputBox& other)
{
    CInputBox::operator=(other);
    m_Font = other.m_Font;
    return *this;
}

void IMEInputBox::OnSetFocus()
{
    IMEUI_SetState(true);
    CInputBox::OnSetFocus();
    UpdateAppearance();
}

void IMEInputBox::OnKillFocus()
{
    CInputBox::OnKillFocus();
    IMEUI_FinalizeString(true);
    IMEUI_SetState(false);
}

void IMEInputBox::Resize(const RECT* rect)
{
    CInputBox::Resize(rect);
    UpdateAppearance();
}

void IMEInputBox::IMEShowToolbar(bool show)
{
    // Empty in retail (FUN_06711110, folded with UpdatedText).
}

void IMEInputBox::ToggleInsertMode()
{
    CInputBox::ToggleInsertMode();
    IMEUI_SetInsertMode(IsInsertMode());
    GetCaret()->SetBlink(IsInsertMode());
}

bool IMEInputBox::CalcCaretPos(POINT* position)
{
    if (!m_Font || !GetBuffer() || GetBuffer()[0] == 0) return false;
    m_Font->UpdateFont();
    // The extent starts as the old position, so a call that writes nothing leaves it unchanged.
    SIZE extent = {position->x, position->y};
    const BOOL found = IMEUI_GetTextExtent(m_Font->GetHDC(), reinterpret_cast<wchar_t*>(GetBuffer()),
                                           (int)GetCaretPos(), &extent);
    position->x = extent.cx;
    position->y = extent.cy;
    return found != 0;
}

void IMEInputBox::UpdateAppearance()
{
    if (HasFocus())
    {
        IMEFocus* focus = IMEFocus::GetSingleton();
        if (focus) IMEUI_SetAppearance(focus->GetDefaultAppearance());
        IMEUI_SetFontAppearance(m_Font, 0, GetRect());
    }
}

HFONT IMEInputBox::GetHFont()
{
    return m_Font ? m_Font->GetHFont() : NULL;
}

const LOGFONTA* IMEInputBox::GetFont()
{
    return m_Font ? m_Font->GetLogFont() : NULL;
}

bool IMEInputBox::IsIMEOn() const
{
    return HasFocus() && IMEUI_GetState() == IME_STATE_ON;
}

void IMEInputBox::SetFont(LOGFONTA* font)
{
    if (m_Font) m_Font->SetLogFont(font);
    UpdateAppearance();
    ResetCaret();
}
