// FLImeInputBox: the IME input box a RichTextEditWin builds while an IMEFocus singleton exists.
// It takes keys and characters, writes the composed text back into its owner and draws the
// composition. RTTI .?AUFLImeInputBox@@ : IMEInputBox : CInputBox.
//
// Retail: freelancer.exe, class FLImeInputBox.

#pragma once

// vftable slots not overridden here stay IMEInputBox's / CInputBox's; slot 0 is FUN_00564260
// (scalar deleting dtor).

#include "imeui.h"

class FontStringChild;
class RichTextEditWin;

// Retail vftable 0x005e2250, operator new(0xa0).
struct FLImeInputBox : public IMEInputBox
{
public:
    // FUN_00564280 (RET 4)
    explicit FLImeInputBox(RichTextEditWin* InOwner);
    // FUN_005641f0
    ~FLImeInputBox() override;

    // slot 3 LAB_005643c0 (RET 4) -- IMEInputBox::Resize with {0, 0, right, bottom}.
    void Resize(const RECT* pRect) override;
    // slot 6 LAB_00564390 (RET 4).
    void UpdatedText(const unsigned short* pText) override;
    // slot 11 LAB_0053e4a0 -- empty.
    void Draw(void* pContext) override;
    // slot 12 FUN_005643f0 (RET 0x10)
    void DrawString(int X, int Y, unsigned Color, const wchar_t* Text) override;

    RichTextEditWin* Owner;             // +0x94
    FontStringChild* TextString;        // +0x98 -- the text DrawString paints
    FontStringChild* CompositionString; // +0x9c -- the composed text, measured for the X offset

private:
    FLImeInputBox(FLImeInputBox const&) = delete;
    FLImeInputBox& operator=(FLImeInputBox const&) = delete;
};
