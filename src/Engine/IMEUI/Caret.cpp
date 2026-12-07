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
    Visible = false;
    BlinkTimestamp = 0; // Retail +4 stores blink timestamp, ignores HWnd.
    CaretState = false;
    NX = 0;
    NY = 0;
}

Caret::~Caret()
{
}

Caret& Caret::operator=(const Caret& other)
{
    memcpy(this, &other, sizeof(Caret));
    return *this;
}

void Caret::Show(bool value)
{
    Visible = value;
}

bool Caret::SetPos(int x, int y)
{
    NX = x;
    NY = y;
    IMEUI_SetCaretPosition(x, y);
    return true;
}

bool Caret::UpdateCaret()
{
    if (!IMEUI_IsCompositionEmpty() || !Visible) return false;
    if (!Blink)
        return CaretState;

    DWORD currentTime = GetTickCount();
    if (currentTime < BlinkTimestamp) BlinkTimestamp = 0;
    if (GetCaretBlinkTime() < currentTime - BlinkTimestamp)
    {
        BlinkTimestamp = currentTime;
        CaretState = !CaretState;
    }
    return CaretState;
}

void Caret::SetBlink(bool value)
{
    CaretState = true;
    Blink = value;
}
