// The text caret of an input box: visibility, blink state and position.
//
// Declared in src/include/IMEUI/IMEUI.h. UpdateCaret tells the box whether to draw the caret now.
//
// Retail: imeui.dll, class CCaret.

#include "IMEUI/IMEUI.h"
#include "IMEUICore.h"
#include <cstring>

Caret::Caret(HWND hWnd)
{
    m_Show = false;
    m_BlinkTimestamp = 0; // Retail +4 stores blink timestamp, ignores HWnd.
    m_CaretState = false;
    m_NX = 0;
    m_NY = 0;
}

Caret::~Caret()
{
}

Caret& Caret::operator=(const Caret& other)
{
    memcpy(this, &other, sizeof(Caret));
    return *this;
}

void Caret::Show(bool show)
{
    m_Show = show;
}

bool Caret::SetPos(int x, int y)
{
    m_NX = x;
    m_NY = y;
    IMEUI_SetCaretPosition(x, y);
    return true;
}

bool Caret::UpdateCaret()
{
    if (!IMEUI_IsCompositionEmpty() || !m_Show) return false;
    if (!m_Blink)
        return m_CaretState;

    DWORD currentTime = GetTickCount();
    if (currentTime < m_BlinkTimestamp) m_BlinkTimestamp = 0;
    if (GetCaretBlinkTime() < currentTime - m_BlinkTimestamp)
    {
        m_BlinkTimestamp = currentTime;
        m_CaretState = !m_CaretState;
    }
    return m_CaretState;
}

void Caret::SetBlink(bool blink)
{
    m_CaretState = true;
    m_Blink = blink;
}
