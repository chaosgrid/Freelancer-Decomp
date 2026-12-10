// The NeuroNet and HUD button: a mesh or ButtonMontage-icon button with hover, focus, press,
// blink and spin states that posts a KeyMap command when activated, with its toggle and rich-text
// variants.
//
// CNNToggleButtonControl and CNNRichTextButtonControl derive from CNNButtonControl here.
//
// Retail: freelancer.exe, class ButtonControl.

#pragma once

// Built by the "ButtonControl" WinFactory and directly by CWinControl::CreateButtonControl.

#include "Interface/WinControl.h"

#include <windows.h>

#include <stddef.h>
#include <stdint.h>
#include <string>

struct ButtonMontageTile;

// Bits of CNNButtonControl::m_ButtonBits.
enum ButtonBits : unsigned char
{
    BUTTON_HOVERED = 0x01,          // MouseEnter / MouseLeave
    BUTTON_FOCUSED = 0x02,          // WIN_NOTIFY_HIGHLIGHT / WIN_NOTIFY_UNHIGHLIGHT
    BUTTON_LIT_WHILE_PRESSED = 0x04,  // set while the press this button holds is over it
    BUTTON_ACTION = 0x08,           // INI "action_button"
    BUTTON_CAPTURED = 0x10,         // the button holds the press (the capture stack)
    BUTTON_NO_COLOR_CHANGE = 0x20,    // INI "no_color_change": draw white
    BUTTON_SELECTED = 0x40,         // WIN_PROP_LIT
    BUTTON_DOUBLE_CLICK = 0x80       // the press was a double click
};

// Bits of CNNButtonControl::m_ButtonOptionBits.
enum ButtonOptionBits : unsigned char
{
    BUTTON_NO_MESH_RENDER = 0x01,      // INI "no_mesh_render"
    BUTTON_ENABLED = 0x02,
    BUTTON_LIGHT_WHILE_PRESSED = 0x04, // lit (yellow) while pressed and hovered
    BUTTON_PULSE_WHEN_HOVERED = 0x08,
    BUTTON_DRAW_WHILE_INACTIVE = 0x10  // WIN_PROP_DRAW_INACTIVE
};

class CNNButtonControl : public CWinControl
{
public:
    CNNButtonControl();
    ~CNNButtonControl() override;

    void SetPosition(Vector const* newPosition) override;
    void SetOrientation(Matrix const* newOrientation) override;
    // data is the INIReader positioned on this control's section
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    void MouseEnter(Vector const* ray) override;
    void MouseLeave(Vector const* ray) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    void ShowToolTip() override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Posts m_CommandID, else tells the parent WIN_NOTIFY_CLICK.
    virtual void Activate();

    // Callers: CWinControl::CreateButtonControl, CHUD_Receiver's constructor,
    // CNNToggleButtonControl::Init.
    void Init(char const* newMeshPath, char const* newMesh2, char const* newSoundName,
              char const* keyCommandName, Vector const* newOffset, char const* hardpoint,
              Vector const* newHalfExtents, unsigned char noMeshRender,
              unsigned char actionButton, unsigned char noColorChange,
              unsigned char newNoZEnable, int newToolTipIDs, int newToolTip2IDs,
              int newCommandID);

    // Callers: CNNLoadSave and CNNPreferences.
    void SetMontageMode(unsigned char mode) { m_MontageMode = mode; }

    // For owners that write a button's state directly rather than through SetProperty
    // (CTradeEquipListLine, CNNTrade).
    unsigned char GetButtonBits() const { return m_ButtonBits; }
    void SetButtonBits(unsigned char value) { m_ButtonBits = value; }
    unsigned char GetButtonOptionBits() const { return m_ButtonOptionBits; }
    void SetButtonOptionBits(unsigned char value) { m_ButtonOptionBits = value; }
    void SetGlow(unsigned char value) { m_Glow = value; }
    void SetUseColour(unsigned char value) { m_UseColour = value; }
    // Copies the four RGBA bytes at rgba into the colour.
    void SetColour(void const* rgba) { memcpy(m_Colour, rgba, sizeof(m_Colour)); }

protected:
    int m_ToolTip2IDs;               // "tooltip2"; only CNNToggleButtonControl's Update reads it
    unsigned char m_ButtonBits;      // ButtonBits
    unsigned char m_ButtonOptionBits; // ButtonOptionBits
    unsigned char m_Spin;            // BUTTON_PROP_SPIN
    unsigned char m_Blink;           // WIN_PROP_BLINK
    unsigned char m_BlinkPhase;
    unsigned char m_MontageMode;     // handed to the body draw, which does not read it
    unsigned char m_UseColour;       // draw in m_Colour (WIN_PROP_COLOUR)
    unsigned char m_Glow;            // draw the glow pass (BUTTON_PROP_GLOW)
public:
    ButtonMontageTile* MontageTile;  // looked up by the mesh path in Init / Create
protected:
    float m_SpinAngle;
    float m_SpinSpeed;               // ctor 180
    float m_BlinkTimer;
    unsigned long m_GlowARGB;        // the packed ARGB of the last glow pass (Draw)
    int m_CommandID;                 // KeyMap command posted by Activate ("event" or Init)
    std::string m_Mesh2;             // "mesh2"
    std::string m_SoundName;         // "button_sound"
    unsigned char m_Colour[4];       // RGBA (WIN_PROP_COLOUR)
    int m_UISoundSlot;               // UI sound slot of m_SoundName; ctor 0

private:
    CNNButtonControl(CNNButtonControl const&) = delete;
    CNNButtonControl& operator=(CNNButtonControl const&) = delete;
};

// A button with a second state: its own mesh ("mesh2", drawn while the state is 1), its own
// tooltip (m_ToolTip2IDs while the state is 1) and a button sound per state. Built by the
// "ToggleButtonControl" WinFactory and by CWinControl::CreateToggleButtonControl.
//
// Retail: freelancer.exe, class ToggleButtonControl.
class CNNToggleButtonControl : public CNNButtonControl
{
public:
    CNNToggleButtonControl();
    ~CNNToggleButtonControl() override;

    void SetPosition(Vector const* newPosition) override;
    void SetOrientation(Matrix const* newOrientation) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;
    void Activate() override;

    // Caller: CWinControl::CreateToggleButtonControl. CNNButtonControl::Init with these
    // thirteen arguments and command 0, then newMesh2 (when not null) into m_ToggleMesh.
    void Init(char const* newMeshPath, char const* newMesh2, char const* newSoundName,
              char const* keyCommandName, Vector const* newOffset, char const* hardpoint,
              Vector const* newHalfExtents, unsigned char noMeshRender,
              unsigned char actionButton, unsigned char noColorChange,
              unsigned char newNoZEnable, int newToolTipIDs, int newToolTip2IDs);

    CClientMeshHolder const& GetToggleMesh() const { return m_ToggleMesh; }
    CClientMeshHolder& GetToggleMesh() { return m_ToggleMesh; }

private:
    // The state-1 mesh; torn down after the two strings declared behind it, the original's
    // order.
    CClientMeshHolder m_ToggleMesh;
    int m_ToggleState;               // 0 / 1; Create / Init zero it
    std::string m_SoundState0;       // button sound of state 0
    std::string m_SoundState1;       // button sound of state 1
    int m_UISoundSlotState0;
    int m_UISoundSlotState1;

private:
    // The placement Create, Init and Update share after loading m_ToggleMesh: with an instance,
    // the instance at Placement.translation + Offset and, with a main instance too, the main
    // instance's orientation; then RefreshAttachment either way.
    void PlaceToggleMesh();

    CNNToggleButtonControl(CNNToggleButtonControl const&) = delete;
    CNNToggleButtonControl& operator=(CNNToggleButtonControl const&) = delete;
};

// A button built by the "RichTextButtonControl" WinFactory. It overrides nothing, so it adds no
// behaviour.
//
// Retail: freelancer.exe, class RichTextButtonControl.
class CNNRichTextButtonControl : public CNNButtonControl
{
public:
    CNNRichTextButtonControl() {}

    // The original has a pointer here that the constructor sets to null; nothing reads it.
    // The original has a second pointer here that the constructor sets to the address of the
    // first; nothing reads it.

private:
    CNNRichTextButtonControl(CNNRichTextButtonControl const&) = delete;
    CNNRichTextButtonControl& operator=(CNNRichTextButtonControl const&) = delete;
};

// Both outputs zeroed, then "tractor" 0x8b / 0xbc2, "next" 0x1d / 0xbb9,
// "prev" 0x1e / 0xbba, "next_subtarget" 0x21 / 0x41f, "prev_subtarget" 0x22 / 0x420 (stricmp,
// first match wins). Callers: Create's "event" and Init.
void ButtonKeyCommandLookup(char const* keyName, int* outCommandID, int* outToolTipIDs);
