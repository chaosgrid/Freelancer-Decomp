// The client's IMEFocus: overrides the destructor, DrawRect and DrawTextW of the ImeUi DLL's
// IMEFocus so the IME UI draws with the game's renderer.
//
// Retail: freelancer.exe, the client's IMEFocus.

#pragma once

#include "IMEUI/IMEUI.h"

#include <stddef.h>

class CFontStringChild;

#pragma pack(push, 4)
struct CClientIMEFocus : public IMEFocus
{
    explicit CClientIMEFocus(HWND hwnd);
    ~CClientIMEFocus() override;

    void DrawRect(int x1, int y1, int x2, int y2, DWORD color) override;
    void DrawTextW(const wchar_t* text, unsigned color, IMEToolbarVertex* layout,
                   unsigned count) override;

private:
    CFontStringChild* m_ConfirmText; // the text DrawTextW paints
};
#pragma pack(pop)

// Construct the client IMEFocus singleton (once, from the pre-init tail).
IMEFocus* EnsureClientIMEFocus();

// Delete the singleton and zero it. Called at client
// shutdown, after StringShutdown and before CoUninitialize.
void ReleaseClientIMEFocus();

class IFont;

// "ConfirmPlayerText", fetched on first use at every site (CClientIMEFocus and
// CFLIMEInputBox ctors).
IFont* ClientConfirmPlayerFont();

// The CRCs of "IMEbkground" / "IMEtext".
unsigned long ClientIMEBackgroundKey();
unsigned long ClientIMETextKey();

// Swap the font atlas material key; the previous one goes to outPrev.
void ClientIMESwapFontMaterialKey(unsigned* outPrev, unsigned newKey);

// IME focus overlay pass: with a singleton that has input boxes, IMEFocus::Draw(0)
// under a 2D projection, point filtering, depth func ALWAYS / no depth write and no culling, then
// the "IMEbkground" and "IMEtext" screen-quad lists flushed.
void IMEFocusDrawPass();
