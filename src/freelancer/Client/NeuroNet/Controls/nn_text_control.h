// The NeuroNet text label (CNNTextControl) and its edit-box variant (CNNEditControl): a WinControl
// that shows an ids string or a text in a style from the font table, with justification, width
// and tooltip.
//
// EditControl derives from TextControl and adds its edit state.
//
// Retail: freelancer.exe, classes TextControl and EditControl.

#pragma once

// RTTI .?AVTextControl@@ : WinControl.
// WINFACTORY<TextControl>::Create allocates 0x3a0 (operator_new at 0x0058c138); ctor
// FUN_00589ba0, dtor FUN_00589d50, vftable 0x005e4f24. EditControl (ctor at 0x0058c26a) derives
// from it and adds +0x3a0..+0x3ad.
//
// Init FUN_0058a110 is called by CreateTextControl FUN_005a0e30 and CreateEditControl
// FUN_005a0e90.

#include "Common/Fonts/font_string.h"
#include "Interface/wincontrol_base.h"

#include <stddef.h>

class CNNTextControl : public CWinControl
{
public:
    // FUN_00589ba0.
    CNNTextControl();
    // FUN_00589d50.
    ~CNNTextControl() override;

    // FUN_0058a110 (thiscall, RET 0x28). FontScale is never read by the retail body.
    void Init(char const* styleName, Vector const* inPosition, char const* hardpoint,
              float inWidth, float inHeight, float fontScale, unsigned ids, int inJustification,
              int inTextToolTipIDs, unsigned char inTopLeftAnchor);

    // FUN_0058a5f0 (thiscall, RET 4) -- the ids' string (FUN_004347e0, "IDS?" when it is
    // missing; an empty string for ids 0) into the Font::String, after FUN_004145d0.
    void SetIDs(unsigned ids);

    // FUN_0058a530 (thiscall, RET 4) -- FUN_004145d0(Width, Offset.z + Position.z) and
    // FUN_00415860(Text) on the Font::String. Caller: HUD_Comm's caption, FUN_004cb250
    // 0x004cb9e5.
    void SetText(wchar_t const* text);

    // FUN_0058a580 (thiscall, RET 4) -- the same FUN_004145d0, then FUN_004159a0(0, Format):
    // Format (a printf format, narrow) goes to the Font::String's NumberString child. Callers:
    // 0x004d2c26, 0x004d2c87, 0x004d59ba, 0x004d5a49, 0x004ddfb0, 0x004ddfec, 0x004eeffa.
    void SetNumberText(char const* format);

    // FUN_0058a740 (thiscall, RET 4) -- a different font is stored in the Font::String (+0x1c),
    // every child slot gets vt+8 with it, and +0x28 = 0. Init inlines the same body.
    void SetFont(IFont* font);

    // FUN_0058ad70 (thiscall, RET 8) -- +0x395 = bCached; a non-zero bInvalidate clears +0x394
    // (the "cached placement valid" byte Draw tests and sets).
    // Callers: HUD_CruiseProgress::Draw 0x004d5fb6 / 0x004d6058.
    void SetCachedDraw(unsigned char cached, unsigned char invalidate);

    // FUN_0058a790 (thiscall, RET 4) -- FUN_004177b0(StyleName); a non-null font that differs
    // from the Font::String's gets FUN_0058a740's body (inlined there). Callers:
    // NN_Preferences::RefreshRows 0x004b097e / 0x004b135d.
    void SetFontByName(char const* styleName);
    // FUN_0058b730 (thiscall, RET 4) -- +0x32c = NewWidth, then FUN_004145d0(NewWidth,
    // +0xb0 + +0x68). Callers: NN_Preferences::RefreshRows 0x004b098e / 0x004b1350.
    void SetWidth(float newWidth);

    // LAB_0058ae70: anchor text to the centre of the requested rectangle.
    void SetPosition(Vector const* newPosition) override;

    // slot 9 FUN_00589ed0 (RET 8) -- Win3D's Create body inlined (reparent, register, flags),
    // then the INI_Reader payload's keys: font, offset, hardpoint, width, height, font_scale
    // (accepted, ignored), stringID, justification (+0x358), tooltip (+0x344). Last, the
    // parent's slot 5 with its own position. Always true.
    bool Create(CWin3D* newParent, void* data) override;

    // slot 4 LAB_0058a230 (RET 4) -- only with a tooltip (+0x344) or +0x35c: the Width x Height
    // text rectangle (identity orientation, centre = Position + Offset + {W/2, -H/2, 0}) against
    // the ray (FUN_005a1130). A hit feeds the tooltip (FUN_004be370) when +0x344 is set and tells
    // the parent's WinControl face property 0x46 with this control; true.
    bool HitTest(Vector const* ray) override;

    // slot 19 FUN_0058ad90 (RET 4) -- only with +0x35c: a {-1, 3} event tells the parent
    // property 0x27; a captured control leaves the capture stack and on {-1, 1} tells the
    // parent 0x26 (true); any other {-1, n != 1} event pushes it on the capture stack (true).
    bool MouseEvent(Win3DMouseEvent const* event) override;

    // slot 7 LAB_0058af70 (RET 4) -- +0x328 = 1; Orientation(+0x3c) = NewOrientation times the
    // attach orientation (slot 40) through the math engine's MulMatrix (DAT_0067d8c4). Unlike
    // WinControl's FUN_005a0950, no mesh update and no child walk.
    void SetOrientation(Matrix const* newOrientation) override;

    // slot 12 LAB_0058afd0 -- slot 12 on every inactive child; a running typewriter (+0x389) is
    // stopped and the whole pending text (+0x370) shown.
    void UpdateInactive() override;

    // slot 11 FUN_0058b060 -- Win3D's Update (FUN_005a17b0), then the typewriter: +0x368 gathers
    // frame time and every +0x36c seconds one more character (+0x364) is revealed; the run ends
    // (sound slot 0xb stopped, whole text shown) at the pending text's length or when the
    // control stops being drawable. Last, the +0x379 blink swaps +0x35e between the colours at
    // +0x381 and +0x385 every second.
    void Update() override;

    virtual void Draw() override;

    // slot 42 FUN_0058b360 -- properties 6..0x51; every other id goes to WinControl
    // FUN_005a13c0.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    FontString* GetFontString() const { return m_FontString; }

    // FUN_0058b770 (thiscall, RET 4) -- the Font::String's +0x08 (sentinel 0x7fff from
    // FUN_004144b0; meaning not recovered) = Value. Caller: HUD_ContactList::Create 0x004cf850
    // (Value 1 on every name text).
    void SetMaxLines(int value) { m_FontString->m_MaxLines = value; }

    float m_Width;                    // +0x32c
    float m_Height;                   // +0x330
    FontString* m_FontString;        // +0x334 -- operator_new(0x34) + FUN_004144b0 in the ctor
    int m_Field338;                   // +0x338 -- ctor -1; property 0x22 A (callers pass 0); never read
    int m_Field33c;                   // +0x33c -- ctor -1; property 0x22 B (nav map objectives 5, card titles / news
                                    // ticker 1); never read
    int m_LineCount;                  // +0x340 -- ctor 0; Draw stores the line count; property 0x21
    int m_TextToolTipIDs;             // +0x344 -- Init's 9th argument, INI "tooltip"; HitTest feeds it
    unsigned long m_TextColour;       // +0x348 -- ctor DAT_00679bb0 with the top byte forced 0xff
    float m_TrimLeft;                 // +0x34c -- property 0x23 A (the float's bits): left trim of the text box; Draw passes it
                                    // to the glyph paint
    float m_TrimRight;                // +0x350 -- property 0x23 B (the float's bits): right trim of the text box; Draw passes
                                    // it to the glyph paint
    unsigned char m_Highlighted;     // +0x354 -- property 0xc (A != 0); Draw uses the amber colour
    unsigned char Pad355[3];
    int m_Justification;              // +0x358 -- Init's 8th argument, INI "justification"; HAlign
    unsigned char m_Clickable;       // +0x35c -- property 0x24 (A != 0); hit test, 0x26 / 0x27
    unsigned char m_ColourOverride;  // +0x35d -- property 0x33 (B == 1); property 0x51 sets it
    unsigned char m_OverrideColour[4]; // +0x35e -- property 0x33: *(DWORD*)A (unaligned dword)
    unsigned char m_Typewriter;      // +0x362 -- property 0x50 (A == 1)
    unsigned char Pad363;
    int m_TypedCount;                 // +0x364 -- ctor 1; property 0x50 resets it to 1; Update
                                    //   adds one per m_TypeInterval
    float m_TypeElapsed;              // +0x368 -- ctor 0; property 0x50 resets it to 0
    float m_TypeInterval;             // +0x36c -- ctor 0.05f; property 0x50: B * 0.001f
    wchar_t* m_PendingText;           // +0x370 -- the typewriter's full text (free()d)
    unsigned m_PendingCapacity;       // +0x374
    unsigned char m_TopLeftAnchor;   // +0x378 -- Init's last argument; 0 = property 6 re-centres
    unsigned char m_Blink;           // +0x379 -- property 0x51; Update's colour blink runs
    unsigned char m_BlinkPhase;       // +0x37a -- toggled once per whole second of blink time
    unsigned char Pad37b;
    float m_BlinkElapsed;             // +0x37c -- ctor 0
    unsigned char m_HoverPulse;      // +0x380 -- ctor 1; a hovered clickable text pulses
    unsigned char m_BlinkColourOn[4]; // +0x381 -- ctor 0; copied to +0x35e while m_BlinkPhase != 0
    unsigned char m_BlinkColourOff[4]; // +0x385 -- ctor 0; copied to +0x35e while m_BlinkPhase == 0
    unsigned char m_Typing;          // +0x389 -- a typewriter run holds DAT_0067d8c8
    unsigned char Pad38a[2];
    float m_CachedX;                  // +0x38c -- Draw's cached screen x
    float m_CachedY;                  // +0x390 -- Draw's cached screen y
    unsigned char m_CachedPlacementValid; // +0x394 -- ctor 0
    unsigned char m_UseCachedPlacement;   // +0x395 -- ctor 0; Draw uses m_CachedX / m_CachedY
    unsigned char Pad396[2];
    unsigned m_CachedSurfaceWidth;    // +0x398 -- DAT_00610850 when the cache was filled
    unsigned char m_InCaptureList;   // +0x39c -- dtor unlinks through FUN_0059d960 when set
    unsigned char Pad39d[3];
};

static_assert(offsetof(CNNTextControl, m_Width) == 0x32c, "TextControl +0x32c width");
static_assert(offsetof(CNNTextControl, m_FontString) == 0x334, "TextControl +0x334 Font::String");
static_assert(offsetof(CNNTextControl, m_TextColour) == 0x348, "TextControl +0x348 colour");
static_assert(offsetof(CNNTextControl, m_Justification) == 0x358, "TextControl +0x358");
static_assert(offsetof(CNNTextControl, m_ColourOverride) == 0x35d, "TextControl +0x35d");
static_assert(offsetof(CNNTextControl, m_OverrideColour) == 0x35e, "TextControl +0x35e");
static_assert(offsetof(CNNTextControl, m_Typewriter) == 0x362, "TextControl +0x362");
static_assert(offsetof(CNNTextControl, m_TypeInterval) == 0x36c, "TextControl +0x36c");
static_assert(offsetof(CNNTextControl, m_PendingText) == 0x370, "TextControl +0x370");
static_assert(offsetof(CNNTextControl, m_TopLeftAnchor) == 0x378, "TextControl +0x378");
static_assert(offsetof(CNNTextControl, m_TypedCount) == 0x364, "TextControl +0x364");
static_assert(offsetof(CNNTextControl, m_TypeElapsed) == 0x368, "TextControl +0x368");
static_assert(offsetof(CNNTextControl, m_Blink) == 0x379, "TextControl +0x379");
static_assert(offsetof(CNNTextControl, m_BlinkElapsed) == 0x37c, "TextControl +0x37c");
static_assert(offsetof(CNNTextControl, m_BlinkColourOn) == 0x381, "TextControl +0x381");
static_assert(offsetof(CNNTextControl, m_BlinkColourOff) == 0x385, "TextControl +0x385");
static_assert(offsetof(CNNTextControl, m_Typing) == 0x389, "TextControl +0x389");
static_assert(offsetof(CNNTextControl, m_CachedX) == 0x38c, "TextControl +0x38c");
static_assert(offsetof(CNNTextControl, m_CachedPlacementValid) == 0x394, "TextControl +0x394");
static_assert(offsetof(CNNTextControl, m_CachedSurfaceWidth) == 0x398, "TextControl +0x398");
static_assert(offsetof(CNNTextControl, m_InCaptureList) == 0x39c, "TextControl +0x39c");
static_assert(sizeof(CNNTextControl) == 0x3a0, "retail TextControl is 0x3a0 bytes");

// "TextControl" is the WINFACTORY<CNNTextControl> static g_TextControlFactory (nn_text_control.cpp,
// retail DAT_0067d88c, Create FUN_0058c120).

// EditControl -- a TextControl the player types into (RTTI .?AVEditControl@@ : TextControl),
// built by CreateEditControl FUN_005a0e90 (NN_Inventory's jettison quantity 0x00479402, the
// dealer's m_QuantityEdit 0x00481dfe). WINFACTORY<EditControl> DAT_0067d860 "EditControl":
// static init LAB_00589b20 (ctor FUN_0058c1c0, atexit LAB_00589b40 -> FUN_00579380); its Create
// FUN_0058c230 is the template's with the ctor inlined: operator_new(0x3b0), TextControl's
// FUN_00589ba0, vftable 0x005e501c / face +0x7c 0x005e500c, then the five fields below.
// vftable 0x005e501c is TextControl's 0x005e4f24 with three overrides: 11
// LAB_0058bdb0 Update, 20 LAB_0058b7a0 KeyEvent, 42 LAB_0058c030 SetProperty. Slot 0 is
// TextControl's FUN_0058b780: EditControl adds no destructor body.
//
// The typed text lives in the Font::String itself; a blinking '|' (DAT_005e50d0) is appended to
// it and removed again every 0.5 s (DAT_005c75e0), so the text read back through the Font::String
// may end in the cursor. Every edit tells the parent's WinControl face (slot 2) through
// SetProperty(0x45, text, bEnter).
class CNNEditControl : public CNNTextControl
{
public:
    // The ctor FUN_0058c230 inlines (0x0058c26a).
    CNNEditControl();

    // slot 11 LAB_0058bdb0 -- while editable: the blink timer runs (FUN_0042d680) and every
    // 0.5 s the cursor is appended or removed; then TextControl's Update FUN_0058b060. Not
    // editable: nothing at all (not even TextControl's Update).
    void Update() override;
    // slot 20 LAB_0058b7a0 (RET 8) -- Enter, Backspace and characters (numpad digits folded
    // onto '0'..'9', UTF-8 byte -> wide char) while active and editable.
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    // slot 42 LAB_0058c030 (RET 0xc) -- 0x1d drops the cursor flag before TextControl's text
    // property; 0x43 editable on/off (+ the maximum length); 0x44 digits only; everything else
    // is TextControl's FUN_0058b360.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // FUN_0058bcb0 (thiscall) -- with the cursor shown: the text without its last character back
    // into the Font::String (FUN_0058a530's two calls), the flag cleared. Caller: SetProperty
    // 0x43 with 0 (0x0058c06f); KeyEvent and Update inline the same removal.
    void RemoveCursor();

    float m_CursorTimer;          // +0x3a0 -- ctor 0; reset by every key that edits
    unsigned char m_CursorShown; // +0x3a4 -- the text currently ends in '|'
    unsigned char Pad3a5[3];
    int m_MaxLength;              // +0x3a8 -- ctor -1; > 0 caps wcslen(text) + 1 (property 0x43 B)
    unsigned char m_Editable;    // +0x3ac -- ctor 1; property 0x43 A
    unsigned char m_DigitsOnly;  // +0x3ad -- ctor 0; property 0x44 A & 1
    unsigned char Pad3ae[2];

private:
    CNNEditControl(CNNEditControl const&) = delete;
    CNNEditControl& operator=(CNNEditControl const&) = delete;
};

static_assert(offsetof(CNNEditControl, m_CursorTimer) == 0x3a0, "EditControl +0x3a0");
static_assert(offsetof(CNNEditControl, m_CursorShown) == 0x3a4, "EditControl +0x3a4");
static_assert(offsetof(CNNEditControl, m_MaxLength) == 0x3a8, "EditControl +0x3a8");
static_assert(offsetof(CNNEditControl, m_Editable) == 0x3ac, "EditControl +0x3ac");
static_assert(offsetof(CNNEditControl, m_DigitsOnly) == 0x3ad, "EditControl +0x3ad");
static_assert(sizeof(CNNEditControl) == 0x3b0, "retail EditControl is 0x3b0 bytes");
