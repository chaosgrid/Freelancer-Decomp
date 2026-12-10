// The NeuroNet text label (CNNTextControl) and its edit-box variant (CNNEditControl): a WinControl
// that shows an ids string or a text in a style from the font table, with justification, width
// and tooltip.
//
// CNNEditControl derives from CNNTextControl and adds its edit state.
//
// Retail: freelancer.exe, classes TextControl and EditControl.

#pragma once

#include "Common/Fonts/FontString.h"
#include "Interface/WinControl.h"

#include <stddef.h>

class CNNTextControl : public CWinControl
{
public:
    CNNTextControl();
    ~CNNTextControl() override;

    // fontScale is never read. Callers: CWinControl::CreateTextControl and
    // CWinControl::CreateEditControl.
    void Init(char const* styleName, Vector const* inPosition, char const* hardpoint,
              float inWidth, float inHeight, float fontScale, unsigned ids, int inJustification,
              int inTextToolTipIDs, unsigned char inTopLeftAnchor);

    // The ids' string ("IDS?" when it is missing; an empty string for ids 0) into the
    // FontString, after setting its scale.
    void SetIDs(unsigned ids);

    // Sets the FontString's scale (m_Width, Offset.z + Placement.translation.z) and its text.
    // Caller: the HUD comm window's caption.
    void SetText(wchar_t const* text);

    // The same scale, then format (a printf format, narrow) goes to the FontString's
    // NumberString child. Callers: several HUD gauges.
    void SetNumberText(char const* format);

    // A different font is stored in the FontString and every child slot gets it. Init uses the
    // same body.
    void SetFont(IFont* font);

    // m_UseCachedPlacement = cached; a non-zero invalidate clears m_CachedPlacementValid (the
    // "cached placement valid" byte Draw tests and sets). Caller: the HUD cruise progress
    // bar's Draw.
    void SetCachedDraw(unsigned char cached, unsigned char invalidate);

    // The menu font of that style; a non-null font goes through SetFont. Caller:
    // CNNPreferences::RefreshRows.
    void SetFontByName(char const* styleName);
    // m_Width = newWidth, then the FontString's scale. Caller: CNNPreferences::RefreshRows.
    void SetWidth(float newWidth);

    // Anchor text to the centre of the requested rectangle.
    void SetPosition(Vector const* newPosition) override;

    // CWin3D's Create body (reparent, register, flags), then the INIReader payload's keys:
    // font, offset, hardpoint, width, height, font_scale (accepted, ignored), stringID,
    // justification (m_Justification), tooltip (m_TextToolTipIDs). Last, the parent's
    // SetPosition with its own position. Always true.
    bool Create(CWin3D* newParent, void* data) override;

    // Only with a tooltip (m_TextToolTipIDs) or m_Clickable: the m_Width x m_Height text
    // rectangle (identity orientation, centre = Placement.translation + Offset + {W/2, -H/2, 0})
    // against the ray. A hit feeds the tooltip when m_TextToolTipIDs is set and tells the
    // parent's WinControl face WIN_NOTIFY_TEXT_HOVER with this control; true.
    bool HitTest(Vector const* ray) override;

    // Only with m_Clickable: a left double click tells the parent WIN_NOTIFY_DOUBLE_CLICK; a
    // captured control leaves the capture stack and on a left release tells the parent
    // WIN_NOTIFY_CLICK (true); any other left event that is no release pushes it on the
    // capture stack (true).
    bool MouseEvent(Win3DMouseEvent const* event) override;

    // m_Attached = 1; Placement.rotation = newOrientation times the attach orientation through
    // the math engine's MulMatrix. Unlike CWinControl's, no mesh update and no child walk.
    void SetOrientation(Matrix const* newOrientation) override;

    // UpdateInactive on every inactive child; a running typewriter (m_Typing) is stopped and
    // the whole pending text (m_PendingText) shown.
    void UpdateInactive() override;

    // CWin3D's Update, then the typewriter: m_TypeElapsed gathers frame time and every
    // m_TypeInterval seconds one more character (m_TypedCount) is revealed; the run ends
    // (UI_SOUND_TYPING_CHARACTERS stopped, whole text shown) at the pending text's length or
    // when the control stops being drawable. Last, the m_Blink blink swaps m_OverrideColour
    // between m_BlinkColourOn and m_BlinkColourOff every second.
    void Update() override;

    virtual void Draw() override;

    // WIN_PROP_OFFSET up to WIN_PROP_BLINK; every other id goes to CWinControl's.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    FontString* GetFontString() const { return m_FontString; }
    void SetFontString(FontString* value) { m_FontString = value; }
    void SetTextColour(unsigned long value) { m_TextColour = value; }
    bool IsTypewriter() const { return m_Typewriter != 0; }
    void SetHoverPulse(unsigned char value) { m_HoverPulse = value; }
    // Copy the four RGBA bytes at rgba into the blink colour of the on / off phase.
    void SetBlinkColourOn(void const* rgba) { memcpy(m_BlinkColourOn, rgba, sizeof(m_BlinkColourOn)); }
    void SetBlinkColourOff(void const* rgba) { memcpy(m_BlinkColourOff, rgba, sizeof(m_BlinkColourOff)); }

    // The most lines the FontString's word wrap produces for a multi-line text (0x7fff from its
    // constructor; the wrap caps it at 0x400). Caller: the HUD contact list's Create (1 on every
    // name text).
    void SetMaxLines(int value) { m_FontString->SetMaxLines(value); }

private:
    float m_Width;
    float m_Height;

protected:
    FontString* m_FontString;        // allocated and constructed by the ctor

private:
    // The original has an int here that the constructor sets to -1 and TEXT_PROP_UNKNOWN_22 to
    // a; nothing reads it.
    // The original has an int here that the constructor sets to -1 and TEXT_PROP_UNKNOWN_22 to
    // b; nothing reads it.
    int m_LineCount;                  // ctor 0; Draw stores the line count; TEXT_PROP_GET_LINE_COUNT
    int m_TextToolTipIDs;             // Init's 9th argument, INI "tooltip"; HitTest feeds it
    unsigned long m_TextColour;       // ctor the palette cyan with the top byte forced 0xff
    // TEXT_PROP_TRIM a (the float's bits): left trim of the text box; Draw passes it to the
    // glyph paint.
    float m_TrimLeft;
    // TEXT_PROP_TRIM b (the float's bits): right trim of the text box; Draw passes it to the
    // glyph paint.
    float m_TrimRight;
    unsigned char m_Highlighted;     // WIN_PROP_LIT (a != 0); Draw uses the amber colour
    int m_Justification;              // Init's 8th argument, INI "justification"; HorizontalAlign
    // TEXT_PROP_CLICKABLE (a != 0); hit test, WIN_NOTIFY_CLICK / WIN_NOTIFY_DOUBLE_CLICK
    unsigned char m_Clickable;
    unsigned char m_ColourOverride;  // WIN_PROP_COLOUR (b == 1); WIN_PROP_BLINK sets it
    unsigned char m_OverrideColour[4]; // WIN_PROP_COLOUR: the four bytes a points at
    unsigned char m_Typewriter;      // TEXT_PROP_TYPEWRITER (a == 1)
    // ctor 1; TEXT_PROP_TYPEWRITER resets it to 1; Update adds one per m_TypeInterval
    int m_TypedCount;
    float m_TypeElapsed;              // ctor 0; TEXT_PROP_TYPEWRITER resets it to 0
    float m_TypeInterval;             // ctor 0.05f; TEXT_PROP_TYPEWRITER: b * 0.001f
    wchar_t* m_PendingText;           // the typewriter's full text (free()d)
    unsigned m_PendingCapacity;
    unsigned char m_TopLeftAnchor;   // Init's last argument; 0 = WIN_PROP_OFFSET re-centres
    unsigned char m_Blink;           // WIN_PROP_BLINK; Update's colour blink runs
    unsigned char m_BlinkPhase;       // toggled once per whole second of blink time
    float m_BlinkElapsed;             // ctor 0
    unsigned char m_HoverPulse;      // ctor 1; a hovered clickable text pulses
    // ctor 0; copied to m_OverrideColour while m_BlinkPhase != 0
    unsigned char m_BlinkColourOn[4];
    // ctor 0; copied to m_OverrideColour while m_BlinkPhase == 0
    unsigned char m_BlinkColourOff[4];
    unsigned char m_Typing;          // a typewriter run, counted in the file's typing count
    float m_CachedX;                  // Draw's cached screen x
    float m_CachedY;                  // Draw's cached screen y
    unsigned char m_CachedPlacementValid; // ctor 0
    unsigned char m_UseCachedPlacement;   // ctor 0; Draw uses m_CachedX / m_CachedY
    unsigned m_CachedSurfaceWidth;    // g_RenderSurfaceWidth when the cache was filled
    unsigned char m_InCaptureList;   // the dtor leaves the capture stack when set
};

// "TextControl" is the WinFactory g_TextControlFactory in NNTextControl.cpp.

// A CNNTextControl the player types into, built by CWinControl::CreateEditControl (the
// inventory's jettison quantity, the dealer's m_QuantityEdit) and by the "EditControl"
// WinFactory. It overrides Update, KeyEvent and SetProperty and adds no destructor body.
//
// The typed text lives in the FontString itself; a blinking '|' is appended to it and removed
// again every 0.5 s, so the text read back through the FontString may end in the cursor. Every
// edit tells the parent's WinControl face through SetProperty(WIN_NOTIFY_EDIT_CHANGED, text,
// enter).
class CNNEditControl : public CNNTextControl
{
public:
    CNNEditControl();

    // While editable: the blink timer runs and every 0.5 s the cursor is appended or removed;
    // then CNNTextControl's Update. Not editable: nothing at all (not even CNNTextControl's
    // Update).
    void Update() override;
    // Enter, Backspace and characters (numpad digits mapped onto '0'..'9', UTF-8 byte -> wide
    // char) while active and editable.
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    // TEXT_PROP_SET_TEXT drops the cursor flag before CNNTextControl's text property;
    // EDIT_PROP_EDITABLE editable on/off (+ the maximum length); EDIT_PROP_DIGITS_ONLY digits
    // only; everything else is CNNTextControl's.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // With the cursor shown: the text without its last character back into the FontString
    // (through SetText), the flag cleared. Caller: SetProperty EDIT_PROP_EDITABLE with 0;
    // KeyEvent and Update use the same removal.
    void RemoveCursor();

private:
    float m_CursorTimer;          // ctor 0; reset by every key that edits
    unsigned char m_CursorShown; // the text currently ends in '|'
    int m_MaxLength;              // ctor -1; > 0 caps wcslen(text) + 1 (EDIT_PROP_EDITABLE b)
    unsigned char m_Editable;    // ctor 1; EDIT_PROP_EDITABLE a
    unsigned char m_DigitsOnly;  // ctor 0; EDIT_PROP_DIGITS_ONLY a & 1

private:
    CNNEditControl(CNNEditControl const&) = delete;
    CNNEditControl& operator=(CNNEditControl const&) = delete;
};
