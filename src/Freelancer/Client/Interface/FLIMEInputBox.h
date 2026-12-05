// FLImeInputBox: the IME input box a RichTextEditWin builds while an IMEFocus singleton exists.
// It takes keys and characters, writes the composed text back into its owner and draws the
// composition. RTTI .?AUFLImeInputBox@@ : IMEInputBox : CInputBox.
//
// Retail: freelancer.exe, class FLImeInputBox.

#pragma once

// vftable slots not overridden here stay IMEInputBox's / CInputBox's; slot 0 is FUN_00564260
// (scalar deleting dtor).

#include "IMEUI/IMEUI.h"

class CFontStringChild;
class CRichTextEditWin;

// Retail vftable 0x005e2250, operator new(0xa0).
struct CFLIMEInputBox : public IMEInputBox  // retail: FLImeInputBox
{
public:
    // FUN_00564280 (RET 4)
    explicit CFLIMEInputBox(CRichTextEditWin* inOwner);
    // FUN_005641f0
    ~CFLIMEInputBox() override;

    // slot 3 LAB_005643c0 (RET 4) -- IMEInputBox::Resize with {0, 0, right, bottom}.
    void Resize(const RECT* rect) override;
    // slot 6 LAB_00564390 (RET 4).
    void UpdatedText(const unsigned short* text) override;
    // slot 11 LAB_0053e4a0 -- empty.
    void Draw(void* context) override;
    // slot 12 FUN_005643f0 (RET 0x10)
    void DrawString(int x, int y, unsigned color, const wchar_t* text) override;

    CFontStringChild* GetCompositionString() const { return m_CompositionString; }

private:
    CRichTextEditWin* m_Owner;             // +0x94
    CFontStringChild* m_TextString;        // +0x98 -- the text DrawString paints
    CFontStringChild* m_CompositionString; // +0x9c -- the composed text, measured for the X offset

    CFLIMEInputBox(CFLIMEInputBox const&) = delete;
    CFLIMEInputBox& operator=(CFLIMEInputBox const&) = delete;
};
