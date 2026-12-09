// TextWin: a Win3D that draws one Font::String at its position. Base of Rollover, ToolTip,
// TextMsgButton and StaticText. RTTI .?AUTextWin@@ : Win3D.
//
// Retail: freelancer.exe, class TextWin.

#pragma once

// Base of Rollover (0x005d5454), ToolTip (0x005d5f7c), TextMsgButton (0x005e2844) and
// StaticText -> UIStaticText (0x005e5a64).
//
// vftable 0x005d54cc (29 slots): Win3D's 28 with these overrides --
//   0 FUN_004b5240 scalar deleting dtor around FUN_005a1af0,
//   4 FUN_004b51d0 HitTest (the ray's point at this object's depth inside the text box),
//   9 FUN_004b5180 Create, 10 FUN_005a1c10 Destroy, 13 FUN_005a1d40 Draw
// -- and one slot of its own, 28 LAB_005a1cb0 SetText.
//
// The TextWin constructor has no body of its own in the exe: every derived constructor
// inlines it (the Win3D part, the Font::String, the five colours zeroed); the rest is left for
// Create's InitTextDefaults.

#include "Common/Fonts/FontString.h"
#include "Interface/Win3D.h"

#include <stddef.h>

class CTextWin : public CWin3D  // retail: TextWin
{
public:
    CTextWin();
    ~CTextWin() override;

    bool HitTest(Vector const* ray) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Destroy() override;
    void Draw() override;

    virtual void SetText(wchar_t const* newText);

    // The text defaults Create installs.
    void InitTextDefaults();

    // A new font is handed to every child and resets the
    // layout generation; m_TextScale = Scale on both paths.
    void SetFont(char const* fontName, float scale);

    void SetEnabled(unsigned char value) { m_Enabled = value; }
    void SetHorizontalAlign(unsigned value) { m_HorizontalAlign = value; }

protected:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    FontString m_Text;
    float m_TextScale;
    float m_Width;                    // +0x0b4 -- the text box, in world units at this depth
    float m_Height;
    float m_Bounds[4];                // +0x0bc -- {0, 0, width, -height}, rebuilt by Draw
    unsigned long m_ColorIdle;
    unsigned long m_ColorPulse;       // +0x0d0 -- pulse base, DAT_00679ba4
    // The original has a colour dword here (+0x0d4) that the constructor zeroes and the tool tip's
    // ApplyHover() sets; nothing reads it.
    unsigned long m_BackgroundColor;  // +0x0d8 -- the box Rollover / ToolTip Draw fill
    unsigned long m_ColorInactive;

    // The original has a byte here (+0x0e0) that InitTextDefaults() and the rollover's Create()
    // zero and the tool tip's ApplyHover() sets to 1; nothing reads it.
    unsigned char m_DrawBackground;  // +0x0e1 -- Rollover / ToolTip Draw: the filled, outlined box
    // The original has a byte here (+0x0e2) that InitTextDefaults() sets to 1; nothing reads it.
    // The original has a byte here (+0x0e3) that InitTextDefaults() zeroes and the main menu
    // buttons set to 1; nothing reads it.
    // The original has two bytes here (+0x0e4, +0x0e5) that the main menu buttons set to 1;
    // nothing reads them.
    unsigned char m_Enabled;         // +0x0e6 -- Draw: idle / pulse colour, else m_ColorInactive
    unsigned m_HorizontalAlign;       // +0x0e8 -- FontAlign of the Font::String draw origin

private:
    CTextWin(CTextWin const&) = delete;
    CTextWin& operator=(CTextWin const&) = delete;
};

// FUN_004176c0 (cdecl, 8-byte return in EAX:EDX) -- a width/height at depth Z in world units
// to screen units through the Win3D camera.
void TextWinProjectExtent(float width, float height, float z, float* outWidth,
                          float* outHeight);

// FUN_00417730 (cdecl, 8-byte return) -- a world point to its screen position through the
// Win3D camera; {0, 0} when it is behind the near plane.
void TextWinProjectPoint(Vector const* world, float* outX, float* outY);
