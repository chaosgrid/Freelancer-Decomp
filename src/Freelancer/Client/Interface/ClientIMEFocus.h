// The client's IMEFocus: retail installs its own vftable over the ImeUi DLL's, and the port
// overrides the same three slots (destructor, DrawRect, DrawTextW).
//
// Retail: freelancer.exe, the client's IMEFocus vftable.

#pragma once

#include "IMEUI/IMEUI.h"

#include <stddef.h>

class CFontStringChild;

#pragma pack(push, 4)
// Retail vftable PTR_FUN_005e2210 (dtor FUN_00564150, DrawRect, DrawTextW).
// Retail operator new(0x1c).
struct CClientIMEFocus : public IMEFocus
{
    explicit CClientIMEFocus(HWND hwnd);
    ~CClientIMEFocus() override;

    void DrawRect(int x1, int y1, int x2, int y2, DWORD color) override;
    void DrawTextW(const wchar_t* text, unsigned color, IMEToolbarVertex* layout,
                   unsigned count) override;

private:
    CFontStringChild* m_ConfirmText; // retail wrapper +0x18
};
#pragma pack(pop)

// Construct the client IMEFocus singleton (once, from the pre-init tail).
IMEFocus* EnsureClientIMEFocus();

// FUN_005641d0 (cdecl) -- delete the singleton (DAT_0067a4a4) and zero it. Called at client
// shutdown, after StringShutdown and before CoUninitialize.
void ReleaseClientIMEFocus();

class IFont;

// "ConfirmPlayerText", fetched on first use at every site (CClientIMEFocus and
// FLImeInputBox ctors).
IFont* ClientConfirmPlayerFont();

// DAT_0067a480 / DAT_0067a484 -- the CRCs of "IMEbkground" / "IMEtext".
unsigned long ClientIMEBackgroundKey();
unsigned long ClientIMETextKey();

// Swap the font atlas material key; the previous one goes to OutPrev.
void ClientIMESwapFontMaterialKey(unsigned* outPrev, unsigned newKey);

// IME focus overlay pass: with a singleton that has input boxes, IMEFocus::Draw(0)
// under a 2D projection, point filtering, depth func ALWAYS / no depth write and no culling, then
// the "IMEbkground" and "IMEtext" screen-quad lists flushed.
void IMEFocusDrawPass();
