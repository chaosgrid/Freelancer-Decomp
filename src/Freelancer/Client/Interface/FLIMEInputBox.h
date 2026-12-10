// CFLIMEInputBox: the IME input box a CRichTextEditWin builds while an IMEFocus singleton
// exists. It takes keys and characters, writes the composed text back into its owner and draws
// the composition.
//
// Retail: freelancer.exe, class FLImeInputBox.

#pragma once

#include "IMEUI/IMEUI.h"

class CFontStringChild;
class CRichTextEditWin;

struct CFLIMEInputBox : public IMEInputBox  // retail: FLImeInputBox
{
public:
    explicit CFLIMEInputBox(CRichTextEditWin* inOwner);
    ~CFLIMEInputBox() override;

    // IMEInputBox::Resize with {0, 0, right, bottom}.
    void Resize(const RECT* rect) override;
    void UpdatedText(const unsigned short* text) override;
    // Empty.
    void Draw(void* context) override;
    void DrawString(int x, int y, unsigned color, const wchar_t* text) override;

    CFontStringChild* GetCompositionString() const { return m_CompositionString; }

private:
    CRichTextEditWin* m_Owner;
    CFontStringChild* m_TextString;        // the text DrawString paints
    CFontStringChild* m_CompositionString; // the composed text, measured for the X offset

    CFLIMEInputBox(CFLIMEInputBox const&) = delete;
    CFLIMEInputBox& operator=(CFLIMEInputBox const&) = delete;
};
