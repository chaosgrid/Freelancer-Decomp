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

    void DrawRect(int x1, int y1, int x2, int y2, DWORD color) override; // LAB_00563e70
    void DrawTextW(const wchar_t* text, unsigned color, void* layout,
                   unsigned count) override; // LAB_00563cf0

    CFontStringChild* m_ConfirmText; // retail wrapper +0x18
};
#pragma pack(pop)

static_assert(sizeof(IMEFocus) == 0x18, "IMEFocus base 0x18");
static_assert(offsetof(CClientIMEFocus, m_ConfirmText) == 0x18, "Confirm at +0x18");
static_assert(sizeof(CClientIMEFocus) == 0x1c, "client wrapper 0x1c");

// FUN_00564060 -- construct the client IMEFocus singleton (once, from the pre-init tail).
IMEFocus* EnsureClientIMEFocus();

// FUN_005641d0 (cdecl) -- delete the singleton (DAT_0067a4a4) and zero it. Called at client
// shutdown, after StringShutdown and before CoUninitialize.
void ReleaseClientIMEFocus();

class IFont;

// DAT_0067a4a0 -- "ConfirmPlayerText", fetched on first use at every site (CClientIMEFocus and
// FLImeInputBox ctors).
IFont* ClientConfirmPlayerFont();

// DAT_0067a480 / DAT_0067a484 -- the CRCs of "IMEbkground" / "IMEtext".
unsigned long ClientIMEBackgroundKey();
unsigned long ClientIMETextKey();

// FUN_00417790 -- swap the font atlas material key; the previous one goes to OutPrev.
void ClientIMESwapFontMaterialKey(unsigned* outPrev, unsigned newKey);

// FUN_00563af0 -- IME focus overlay pass: with a singleton that has input boxes, IMEFocus::Draw(0)
// under a 2D projection, point filtering, depth func ALWAYS / no depth write and no culling, then
// the "IMEbkground" and "IMEtext" screen-quad lists flushed.
void IMEFocusDrawPass();
