// WireStaticControl, WireButtonControl and RichTextWireButtonControl: the NeuroNet "wire box"
// controls, a rectangle of thin lines around a hit box, optionally blinking, that dialogs use
// as buttons. RTTI .?AVRichTextWireButtonControl@@ : WireButtonControl : WireStaticControl :
// WinControl.
//
// Retail: freelancer.exe, the Wire control classes.

#pragma once

// RTTI: .?AVRichTextWireButtonControl@@ : WireButtonControl : WireStaticControl : WinControl.
// Every class keeps WinControl's IDataViewOwner face (LAB_0053aaa0 / FUN_0053e4a0).
//
// WireStaticControl -- vftable 0x005e6084 (45 slots), scalar deleting dtor FUN_005a32f0.
// WINFACTORY<WireStaticControl> DAT_0067de10, Create FUN_005a4d00 (operator_new(0x388)).
//
// WireButtonControl -- vftable 0x005e614c (46 slots), scalar deleting dtor FUN_005a3d90.
// WINFACTORY<WireButtonControl> DAT_0067dde4, Create FUN_005a4e10 (operator_new(0x390)).
//
// RichTextWireButtonControl -- vftable 0x005e622c is WireButtonControl's slot for slot: no
// override of its own, not even the destructor.
// WINFACTORY<RichTextWireButtonControl> DAT_0067ddb8, Create FUN_005a4f40 (operator_new(0x398)).
//
// Layout (FUN_005a3210 + the factory Creates):
//   +0x000 WinControl (0x32c)
//   +0x32c orientation[9] (ctor identity; SetOrientation copies the attached result here too)
//   +0x350 wire centre[3]  (ctor 0; Init / SetPosition / Draw: position + offset)
//   +0x35c state bits (ctor 0x60): 0 hovered, 1 focused (0x2c / 0x2d), 2 pressed, 3 always
//          white (Init), 4 lit (0xc), 5 lit while pressed (ctor), 6 pulse while hovered (ctor),
//          7 draw while inactive (0x34)
//   +0x35d bit0 flush both line batchers at the end of Draw (ctor clears bit 0 only)
//   +0x35e blink on (0x51), +0x35f blink phase, +0x360 blink timer
//   +0x364 dword the ToolTip record's +0x44 takes; nothing in the class writes it
//   +0x368 sound name (VC6 std::string, 16 bytes), +0x378 RGBA override (0x33) and +0x37c its
//          switch, +0x380 UI sound slot (FUN_00564610, -1 when not a UI sound), +0x384 edge mask
//          (bit 0 top, 1 right, 2 bottom, 3 left; Init: 0xf when zero)
//   size 0x388
// WireButtonControl adds +0x388 button bits (factory: bit 0 cleared, bit 2 set) -- 0 captured,
// 1 double click, 2 enabled -- and +0x38c the KeyMap command posted on a click (0: the parent
// hears 0x26); size 0x390.
// RichTextWireButtonControl adds +0x390 the caption RichTextWin (built by Init) and +0x394 a
// pointer to +0x390; size 0x398.
//
// PORT: the sound name is the port's std::string, not the VC6 one, so every field from +0x368
// on sits at a different offset than retail. Nothing outside these
// classes reaches those fields by offset.

#include "RichDisplay.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <stdint.h>
#include <string>

// WireStaticControl::m_WireState (+0x35c) bits.
enum WireState
{
    WIRE_HOVERED = 0x01,
    WIRE_FOCUSED = 0x02,           // properties 0x2c / 0x2d
    WIRE_PRESSED = 0x04,
    WIRE_ALWAYS_WHITE = 0x08,       // Init
    WIRE_LIT = 0x10,               // property 0xc
    WIRE_LIT_WHILE_PRESSED = 0x20,   // ctor
    WIRE_PULSE_WHILE_HOVERED = 0x40, // ctor
    WIRE_DRAW_INACTIVE = 0x80,      // property 0x34
};

// WireStaticControl::m_FlushFlags (+0x35d) bits.
enum WireFlushFlags
{
    WIRE2_FLUSH_BATCHERS = 0x01,    // flush both line batchers at the end of Draw
};

// WireStaticControl::m_EdgeMask (+0x384) bits: the box edges Draw outlines (zero means all four).
enum WireEdge
{
    WIRE_EDGE_TOP = 0x01,
    WIRE_EDGE_RIGHT = 0x02,
    WIRE_EDGE_BOTTOM = 0x04,
    WIRE_EDGE_LEFT = 0x08,
    WIRE_EDGE_ALL = 0x0f,
};

// WireButtonControl::m_ButtonState (+0x388) bits.
enum WireButtonState
{
    WIRE_BUTTON_CAPTURED = 0x01,
    WIRE_BUTTON_DOUBLE_CLICK = 0x02,
    WIRE_BUTTON_ENABLED = 0x04,
};

class CWireStaticControl : public CWinControl  // retail: WireStaticControl
{
public:
    // FUN_005a3210
    CWireStaticControl();
    ~CWireStaticControl() override;

    // Win3D's pick: false
    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    // slot 7 LAB_005a3a30
    void SetOrientation(Matrix const* newOrientation) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    void ShowToolTip() override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    void Init(Vector const* newOffset, Vector const* newHalfExtents, unsigned char alwaysWhite,
              unsigned char newNoZEnable, int newToolTipIDs, unsigned newEdgeMask);

    // FUN_005a4b50 (cdecl Controls, Count) -- join a column of wire controls: recompute each one's
    // edge mask (+0x384) from its own state bits (+0x35c), its neighbours' and whether the next one
    // is visible (Flags bits 0 and 1), so a hovered or focused row and its lit neighbours share
    // edges. Every element must be a wire control; retail tests none of them for null. Callers:
    // NN_Inventory's Draw (0x0047980e / 0x0047981c) on the ItemButton and ItemView columns.
    static void JoinColumn(CWinControl* const* controls, int count);

    Vector const& GetWireCenter() const { return m_WireCenter; }
    unsigned char GetWireState() const { return m_WireState; }
    // Clears the given WireState bits.
    void ClearWireState(unsigned char flags) { m_WireState = (unsigned char)(m_WireState & ~flags); }
    // Sets the given WireFlushFlags bits.
    void SetFlushFlags(unsigned char flags) { m_FlushFlags = (unsigned char)(m_FlushFlags | flags); }
    // Copies the four RGBA bytes at rgba into the colour.
    void SetColour(void const* rgba) { memcpy(m_Colour, rgba, sizeof(m_Colour)); }
    void SetUseColour(unsigned char value) { m_UseColour = value; }
    void SetSoundSlot(int value) { m_SoundSlot = value; }
    void SetEdgeMask(unsigned value) { m_EdgeMask = value; }

protected:
    // A non-empty name replaces the sound name and its UI sound slot is looked up.
    void StoreSoundName(char const* newSoundName);

    Matrix m_WireOrientation;
    Vector m_WireCenter;
    unsigned char m_WireState;
    unsigned char m_FlushFlags;      // +0x35d WireFlushFlags bits
    unsigned char m_Blink;
    unsigned char m_BlinkPhase;
    float m_BlinkTimer;
    int m_ToolTipAux;                // +0x364 -- not written by any WireStaticControl code
    std::string m_SoundName;         // retail +0x368 (VC6 std::string)
    unsigned char m_Colour[4];
    unsigned char m_UseColour;
    int m_SoundSlot;
    unsigned m_EdgeMask;

    // The blink half of both slot 11 overrides (inlined in each in retail).
    void UpdateBlink();

private:
    CWireStaticControl(CWireStaticControl const&) = delete;
    CWireStaticControl& operator=(CWireStaticControl const&) = delete;
};

class CWireButtonControl : public CWireStaticControl  // retail: WireButtonControl
{
public:
    // Inlined in the factory Creates FUN_005a4e10 / FUN_005a4f40.
    CWireButtonControl();
    ~CWireButtonControl() override;

    // slot 4 LAB_005a42c0 -- WinControl's HitTest FUN_005a0340
    bool HitTest(Vector const* ray) override;
    void Update() override;
    void MouseEnter(Vector const* ray) override;
    void MouseLeave(Vector const* ray) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    void ShowToolTip() override;
    // 0x2e reads the command id, the rest is WireStatic's
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // slot 45 (+0xb4) FUN_005a3e50 -- a left click: post the command, else tell the parent 0x26
    virtual void Activate();

    // FUN_005a3ee0 (RET 0x20)
    void Init(char const* newSoundName, Vector const* newOffset, Vector const* newHalfExtents,
              unsigned char alwaysWhite, unsigned char newNoZEnable, int newToolTipIDs,
              int newCommandID, unsigned newEdgeMask);

    // Set / clear the given ButtonState bits; AssignButtonState sets flag when on, clears it
    // otherwise.
    void SetButtonState(unsigned char flags) { m_ButtonState = (unsigned char)(m_ButtonState | flags); }
    void ClearButtonState(unsigned char flags) { m_ButtonState = (unsigned char)(m_ButtonState & ~flags); }
    void AssignButtonState(unsigned char flag, bool on)
    {
        m_ButtonState = (unsigned char)((m_ButtonState & ~flag) | (on ? flag : 0));
    }

private:
    unsigned char m_ButtonState;

protected:
    int m_CommandID;

private:
    CWireButtonControl(CWireButtonControl const&) = delete;
    CWireButtonControl& operator=(CWireButtonControl const&) = delete;
};

class CRichTextWireButtonControl : public CWireButtonControl  // retail: RichTextWireButtonControl
{
public:
    // Inlined in the factory Create FUN_005a4f40.
    CRichTextWireButtonControl();
    // No destructor of its own: slot 0 is WireButtonControl's FUN_005a3d90. The caption window
    // is a child and goes with the tree.
    ~CRichTextWireButtonControl() override;

    void Init(char const* newSoundName, Vector const* newOffset, Vector const* newHalfExtents,
              unsigned char alwaysWhite, unsigned char newNoZEnable, int newToolTipIDs,
              unsigned captionIDs, int newCommandID, unsigned newEdgeMask);

    CRichTextWin** GetTextWinRef() const { return m_TextWinRef; }

private:
    CRichTextWin* m_TextWin;
    CRichTextWin** m_TextWinRef;      // retail +0x394 -- &TextWin

private:
    CRichTextWireButtonControl(CRichTextWireButtonControl const&) = delete;
    CRichTextWireButtonControl& operator=(CRichTextWireButtonControl const&) = delete;
};
