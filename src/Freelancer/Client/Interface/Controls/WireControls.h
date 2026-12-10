// CWireStaticControl, CWireButtonControl and CRichTextWireButtonControl: the NeuroNet "wire box"
// controls, a rectangle of thin lines around a hit box, optionally blinking, that dialogs use
// as buttons.
//
// Retail: freelancer.exe, the Wire control classes.

#pragma once

// CRichTextWireButtonControl overrides nothing, not even the destructor; it adds the caption
// CRichTextWin that its Init builds.
//
// m_SoundSlot is the UI sound slot of m_SoundName, -1 when the name is not a UI sound.
// m_CommandID is the KeyMap command a click posts; with none the parent hears WIN_NOTIFY_CLICK.

#include "RichDisplay.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <stdint.h>
#include <string>

// CWireStaticControl::m_WireState bits.
enum WireState
{
    WIRE_HOVERED = 0x01,
    WIRE_FOCUSED = 0x02,           // WIN_NOTIFY_HIGHLIGHT / WIN_NOTIFY_UNHIGHLIGHT
    WIRE_PRESSED = 0x04,
    WIRE_ALWAYS_WHITE = 0x08,       // Init
    WIRE_LIT = 0x10,               // WIN_PROP_LIT
    WIRE_LIT_WHILE_PRESSED = 0x20,   // ctor
    WIRE_PULSE_WHILE_HOVERED = 0x40, // ctor
    WIRE_DRAW_INACTIVE = 0x80,      // WIN_PROP_DRAW_INACTIVE
};

// CWireStaticControl::m_FlushFlags bits.
enum WireFlushFlags
{
    WIRE2_FLUSH_BATCHERS = 0x01,    // flush both line batchers at the end of Draw
};

// CWireStaticControl::m_EdgeMask bits: the box edges Draw outlines (Init turns zero into all four).
enum WireEdge
{
    WIRE_EDGE_TOP = 0x01,
    WIRE_EDGE_RIGHT = 0x02,
    WIRE_EDGE_BOTTOM = 0x04,
    WIRE_EDGE_LEFT = 0x08,
    WIRE_EDGE_ALL = 0x0f,
};

// CWireButtonControl::m_ButtonState bits.
enum WireButtonState
{
    WIRE_BUTTON_CAPTURED = 0x01,
    WIRE_BUTTON_DOUBLE_CLICK = 0x02,
    WIRE_BUTTON_ENABLED = 0x04,
};

class CWireStaticControl : public CWinControl  // retail: WireStaticControl
{
public:
    CWireStaticControl();
    ~CWireStaticControl() override;

    // CWin3D's pick: false
    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    void SetOrientation(Matrix const* newOrientation) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    void ShowToolTip() override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    void Init(Vector const* newOffset, Vector const* newHalfExtents, unsigned char alwaysWhite,
              unsigned char newNoZEnable, int newToolTipIDs, unsigned newEdgeMask);

    // Joins a column of wire controls: recomputes each one's m_EdgeMask from its own m_WireState,
    // its neighbours' and whether the next one is visible and active, so a hovered or focused
    // row and its lit neighbours share edges. Every element must be a wire control; as in the
    // original, none of them is tested for null. Callers: CNNInventory's Draw on the
    // m_ItemButton and m_ItemView columns.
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
    unsigned char m_FlushFlags;      // WireFlushFlags bits
    unsigned char m_Blink;
    unsigned char m_BlinkPhase;
    float m_BlinkTimer;
    int m_ToolTipAux;                // not written by any CWireStaticControl code
    std::string m_SoundName;
    unsigned char m_Colour[4];
    unsigned char m_UseColour;
    int m_SoundSlot;
    unsigned m_EdgeMask;

    // The blink half of both Update overrides (inlined in each in the original).
    void UpdateBlink();

private:
    CWireStaticControl(CWireStaticControl const&) = delete;
    CWireStaticControl& operator=(CWireStaticControl const&) = delete;
};

class CWireButtonControl : public CWireStaticControl  // retail: WireButtonControl
{
public:
    // Inlined in the factory Create functions in the original.
    CWireButtonControl();
    ~CWireButtonControl() override;

    // CWinControl's HitTest
    bool HitTest(Vector const* ray) override;
    void Update() override;
    void MouseEnter(Vector const* ray) override;
    void MouseLeave(Vector const* ray) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    void ShowToolTip() override;
    // BUTTON_PROP_GET_COMMAND reads the command id, the rest is CWireStaticControl's
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // A left click: post the command, else tell the parent WIN_NOTIFY_CLICK.
    virtual void Activate();

    void Init(char const* newSoundName, Vector const* newOffset, Vector const* newHalfExtents,
              unsigned char alwaysWhite, unsigned char newNoZEnable, int newToolTipIDs,
              int newCommandID, unsigned newEdgeMask);

    // Set / clear the given WireButtonState bits; AssignButtonState sets flag when on, clears it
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
    // Inlined in its factory Create in the original.
    CRichTextWireButtonControl();
    // The original has no destructor of its own. The caption window is a child and goes with
    // the tree.
    ~CRichTextWireButtonControl() override;

    void Init(char const* newSoundName, Vector const* newOffset, Vector const* newHalfExtents,
              unsigned char alwaysWhite, unsigned char newNoZEnable, int newToolTipIDs,
              unsigned captionIDs, int newCommandID, unsigned newEdgeMask);

    CRichTextWin** GetTextWinRef() const { return m_TextWinRef; }

private:
    CRichTextWin* m_TextWin;
    CRichTextWin** m_TextWinRef;      // &m_TextWin

private:
    CRichTextWireButtonControl(CRichTextWireButtonControl const&) = delete;
    CRichTextWireButtonControl& operator=(CRichTextWireButtonControl const&) = delete;
};
