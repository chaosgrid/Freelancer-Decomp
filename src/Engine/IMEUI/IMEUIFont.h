// Declaration of CImeUiFont, the GDI font that the IME user interface measures and draws text
// with.
//
// CImeUiFont implements the CImeUiFont_Base contract from src/include/IMEUI/IMEUI.h; IMEUI_GetTextExtent
// is the text-extent helper it uses.
//
// Retail: imeui.dll, class CImeUiFont.

#pragma once
#include "IMEUI/IMEUI.h"

BOOL IMEUI_GetTextExtent(HDC dc, const wchar_t* text, int count, SIZE* size);

class CImeUiFont : public CImeUiFont_Base
{
public:
    CImeUiFont(IMEInputBox* owner = nullptr);
    ~CImeUiFont();
    void SetHeight(int height) override;
    void SetColor(unsigned color) override;
    void SetPosition(int x, int y) override;
    void GetTextExtent(const wchar_t* text, int* width, int* height) override;
    void Draw(const wchar_t* text) override;
    void SetLogFont(const LOGFONTA* font);
    void UpdateFont();
    HFONT GetHFont();
    const LOGFONTA* GetLogFont() const;
    HDC GetHDC() const { return m_HDC; }

private:
    HDC m_HDC;
    HFONT m_Font;
    LOGFONTA m_LogFont;
    bool m_Dirty;
    unsigned m_Color;
    int m_X;
    int m_Y;
    IMEInputBox* m_Owner;
};
