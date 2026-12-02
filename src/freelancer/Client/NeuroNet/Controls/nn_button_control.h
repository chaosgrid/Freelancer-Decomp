// The NeuroNet and HUD button: a mesh or ButtonMontage-icon button with hover, focus, press,
// blink and spin states that posts a KeyMap command when activated, with its toggle and rich-text
// variants.
//
// CNNToggleButtonControl and CNNRichTextButtonControl derive from CNNButtonControl here.
//
// Retail: freelancer.exe, class ButtonControl.

#pragma once

// vftable 0x005e15f4 (46 slots); slot 4 stays WinControl's FUN_005a0340.
// WINFACTORY<ButtonControl> DAT_00679aac: static init LAB_005597a0, Create FUN_0055d2b0
// (operator_new(0x378)).
//
// Layout (ctor FUN_0055a560 after FUN_0059f860):
//   +0x000 WinControl (0x32c)
//   +0x32c "tooltip2" id (Create) / Init argument 13; ctor 0. ButtonControl's own slots never
//          read it; ToggleButtonControl's Update does.
//   +0x330 state bits (ctor: & 0x80): 0 hovered (MouseEnter / MouseLeave), 1 focused (0x2c /
//          0x2d), 2 lit while pressed (MouseEvent / Update), 3 "action_button", 4 captured
//          (the press this button holds), 5 "no_color_change" (draw white), 6 selected (0xc),
//          7 the press was a double click
//   +0x331 state bits (ctor: (old & 0xee) | 0xe): 0 "no_mesh_render" (0x32), 1 enabled,
//          2 light while pressed, 3 pulse while hovered, 4 draw while inactive (0x34)
//   +0x332 spin (0x36), +0x333 blink (0x51), +0x334 blink phase, +0x335 montage mode
//          (FUN_0055bfc0; Draw hands it to FUN_00559aa0, which does not read it),
//   +0x336 use the +0x370 colour (0x33), +0x337 draw the glow pass (0x35)
//   +0x338 ButtonMontageTile* (Init / Create look it up by the mesh path; not set by the ctor)
//   +0x33c spin angle, +0x340 spin speed (ctor 180.0f), +0x344 blink timer
//   +0x348 the packed ARGB of the last glow pass (Draw)
//   +0x34c KeyMap command posted by Activate ("event" / FUN_0055a490 / Init argument 14)
//   +0x350 "mesh2" (VC6 std::string), +0x360 "button_sound" (VC6 std::string)
//   +0x370 RGBA colour (0x33), +0x374 UI sound slot (FUN_00564610; ctor 0)
//   size 0x378
//
// PORT: the two strings are the port's std::string, not VC6's, so every field from +0x350 on
// sits at a different offset than retail. Nothing outside this class reaches those fields by
// offset; the static_asserts below stop at +0x34c.

#include "Interface/wincontrol_base.h"

#include <windows.h>

#include <stddef.h>
#include <stdint.h>
#include <string>

struct ButtonMontageTile;

// Bits of CNNButtonControl::m_ButtonBits (+0x330); see the layout above.
enum ButtonBits : unsigned char
{
    BUTTON_HOVERED = 0x01,          // MouseEnter / MouseLeave
    BUTTON_FOCUSED = 0x02,          // properties 0x2c / 0x2d (highlight / unhighlight)
    BUTTON_LIT_WHILE_PRESSED = 0x04,  // set while the press this button holds is over it
    BUTTON_ACTION = 0x08,           // INI "action_button"
    BUTTON_CAPTURED = 0x10,         // the button holds the press (the capture stack)
    BUTTON_NO_COLOR_CHANGE = 0x20,    // INI "no_color_change": draw white
    BUTTON_SELECTED = 0x40,         // property 0xc
    BUTTON_DOUBLE_CLICK = 0x80       // the press was a double click
};

// Bits of CNNButtonControl::m_ButtonBits2 (+0x331).
enum ButtonBits2 : unsigned char
{
    BUTTON_NO_MESH_RENDER = 0x01,      // INI "no_mesh_render"
    BUTTON_ENABLED = 0x02,
    BUTTON_LIGHT_WHILE_PRESSED = 0x04, // lit (yellow) while pressed and hovered
    BUTTON_PULSE_WHEN_HOVERED = 0x08,
    BUTTON_DRAW_WHILE_INACTIVE = 0x10  // property 0x34
};

class CNNButtonControl : public CWinControl
{
public:
    // FUN_0055a560
    CNNButtonControl();
    // FUN_0055d610 (slot 0 FUN_0055a640 is its scalar deleting wrapper)
    ~CNNButtonControl() override;

    // slot 5 FUN_0055b4a0 (RET 4)
    void SetPosition(Vector const* newPosition) override;
    // slot 7 LAB_0055b5c0 (RET 4)
    void SetOrientation(Matrix const* newOrientation) override;
    // slot 9 FUN_0055a6b0 (RET 8) -- Data is the INI_Reader positioned on this control's section
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 LAB_0055b660
    void Update() override;
    // slot 13 FUN_0055af90
    void Draw() override;
    // slot 15 FUN_0055b8a0 (RET 4)
    void MouseEnter(Vector const* ray) override;
    // slot 16 FUN_0055b900 (RET 4)
    void MouseLeave(Vector const* ray) override;
    // slot 19 FUN_0055b950 (RET 4)
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // slot 34 FUN_0055bde0
    void ShowToolTip() override;
    // slot 42 FUN_0055bc30 (RET 0xc)
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // slot 45 (+0xb4) FUN_0055a660 -- post the command, else tell the parent 0x26
    virtual void Activate();

    // FUN_0055ac30 (RET 0x38). Callers: WinControl::CreateButtonControl FUN_005a0c90,
    // HUD_Receiver's ctor, ToggleButtonControl::Init.
    void Init(char const* newMeshPath, char const* newMesh2, char const* newSoundName,
              char const* keyCommandName, Vector const* newOffset, char const* hardpoint,
              Vector const* newHalfExtents, unsigned char noMeshRender,
              unsigned char actionButton, unsigned char noColorChange,
              unsigned char newNoZEnable, int newToolTipIDs, int newToolTip2IDs,
              int newCommandID);

    // FUN_0055bfc0 (RET 4) -- +0x335. Callers: NN_LoadSave and NN_Preferences.
    void SetMontageMode(unsigned char mode) { m_MontageMode = mode; }

    // Retail +0x330 / +0x331 / +0x337, for owners that write a button's state directly rather
    // than through SetProperty (CTradeEquipListLine, NN_Trade).
    unsigned char GetButtonBits() const { return m_ButtonBits; }
    void SetButtonBits(unsigned char value) { m_ButtonBits = value; }
    unsigned char GetButtonBits2() const { return m_ButtonBits2; }
    void SetButtonBits2(unsigned char value) { m_ButtonBits2 = value; }
    void SetGlow(unsigned char value) { m_Glow = value; }

    int m_ToolTip2IDs;               // +0x32c
    unsigned char m_ButtonBits;      // +0x330
    unsigned char m_ButtonBits2;     // +0x331
    unsigned char m_Spin;           // +0x332
    unsigned char m_Blink;          // +0x333
    unsigned char m_BlinkPhase;     // +0x334
    unsigned char m_MontageMode;     // +0x335
    unsigned char m_UseColour;      // +0x336
    unsigned char m_Glow;           // +0x337
    ButtonMontageTile* m_MontageTile; // +0x338
    float m_SpinAngle;               // +0x33c
    float m_SpinSpeed;               // +0x340
    float m_BlinkTimer;              // +0x344
    unsigned long m_GlowARGB;        // +0x348
    int m_CommandID;                 // +0x34c
    std::string m_Mesh2;             // retail +0x350 (VC6 std::string)
    std::string m_SoundName;         // retail +0x360 (VC6 std::string)
    unsigned char m_Colour[4];       // retail +0x370
    int m_UISoundSlot;               // retail +0x374

private:
    CNNButtonControl(CNNButtonControl const&) = delete;
    CNNButtonControl& operator=(CNNButtonControl const&) = delete;
};

static_assert(offsetof(CNNButtonControl, m_ToolTip2IDs) == 0x32c, "ButtonControl +0x32c");
static_assert(offsetof(CNNButtonControl, m_ButtonBits) == 0x330, "ButtonControl +0x330");
static_assert(offsetof(CNNButtonControl, m_Glow) == 0x337, "ButtonControl +0x337");
static_assert(offsetof(CNNButtonControl, m_MontageTile) == 0x338, "ButtonControl +0x338");
static_assert(offsetof(CNNButtonControl, m_SpinSpeed) == 0x340, "ButtonControl +0x340");
static_assert(offsetof(CNNButtonControl, m_GlowARGB) == 0x348, "ButtonControl +0x348");
static_assert(offsetof(CNNButtonControl, m_CommandID) == 0x34c, "ButtonControl +0x34c");

// Retail ToggleButtonControl (RTTI .?AUToggleButtonControl@@ : ButtonControl) -- a
// ButtonControl with a second state: its own mesh ("mesh2", drawn while the state is 1), its
// own tooltip (+0x32c while the state is 1) and a button sound per state.
//
// vftable 0x005e1764 (46 slots), scalar deleting dtor FUN_0055d6f0; slots not overridden below
// are ButtonControl's (0x005e15f4).
// WINFACTORY<ToggleButtonControl> DAT_00679a80: static init LAB_005597d0, Create FUN_0055d3c0
// (operator_new(0x3cc)).
//
// Layout past ButtonControl (retail offsets; the port's strings move everything from +0x350 on):
//   +0x378 CClientMeshHolder (0x28) -- the state-1 mesh, instance at +0x37c
//   +0x3a0 the state (0 / 1); not written by the ctor (Create / Init zero it)
//   +0x3a4 button sound of state 0, +0x3b4 of state 1 (VC6 std::string)
//   +0x3c4 / +0x3c8 their UI sound slots (FUN_00564610); not written by the ctor
//   size 0x3cc
class CNNToggleButtonControl : public CNNButtonControl
{
public:
    CNNToggleButtonControl();
    // FUN_0055d710 (slot 0 FUN_0055d6f0 is its scalar deleting wrapper)
    ~CNNToggleButtonControl() override;

    // slot 5 LAB_0055c510 (RET 4)
    void SetPosition(Vector const* newPosition) override;
    // slot 7 LAB_0055c5a0 (RET 4)
    void SetOrientation(Matrix const* newOrientation) override;
    // slot 9 FUN_0055bfd0 (RET 8)
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 LAB_0055c690
    void Update() override;
    // slot 13 LAB_0055c3b0
    void Draw() override;
    // slot 19 LAB_0055cd20 (RET 4)
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // slot 42 LAB_0055cf90 (RET 0xc)
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;
    // slot 45 FUN_0055cc90
    void Activate() override;

    // FUN_0055c1c0 (RET 0x34). Caller: WinControl::CreateToggleButtonControl FUN_005a0fb0.
    // ButtonControl::Init with these thirteen arguments and command 0, then
    // NewMesh2 (when not null) into the +0x378 holder.
    void Init(char const* newMeshPath, char const* newMesh2, char const* newSoundName,
              char const* keyCommandName, Vector const* newOffset, char const* hardpoint,
              Vector const* newHalfExtents, unsigned char noMeshRender,
              unsigned char actionButton, unsigned char noColorChange,
              unsigned char newNoZEnable, int newToolTipIDs, int newToolTip2IDs);

    // retail +0x378: torn down after the two strings declared behind it -- the retail order of
    // FUN_0055d710.
    CClientMeshHolder m_ToggleMesh;
    int m_ToggleState;               // retail +0x3a0
    std::string m_SoundState0;       // retail +0x3a4 (VC6 std::string)
    std::string m_SoundState1;       // retail +0x3b4 (VC6 std::string)
    int m_UISoundSlotState0;         // retail +0x3c4
    int m_UISoundSlotState1;         // retail +0x3c8

private:
    // The block Create, Init and Update inline after loading the +0x378 holder: with an instance, the
    // instance at +0x60 + +0xa8 and, with a main instance too, the main instance's transform
    // as its orientation; then slot 35 either way.
    void PlaceToggleMesh();

    CNNToggleButtonControl(CNNToggleButtonControl const&) = delete;
    CNNToggleButtonControl& operator=(CNNToggleButtonControl const&) = delete;
};

// Retail RichTextButtonControl (RTTI .?AVRichTextButtonControl@@ : ButtonControl).
// WINFACTORY<RichTextButtonControl> DAT_00679a54: static init LAB_00559800; its Create
// FUN_0055d550 inlines the ctor (operator_new(0x380), +0x37c = &+0x378, +0x378 = 0). vftable
// 0x005e1834 is ButtonControl's slot for slot, so the class adds only those two fields (no
// retail code reads them) and no behaviour. PORT: the empty class omits the two fields.
class CNNRichTextButtonControl : public CNNButtonControl
{
public:
    CNNRichTextButtonControl()
        : Field_0x378(nullptr)
        , Field_0x37c(&Field_0x378)
    {
    }

    // TODO: meaning not recovered -- a null head (+0x378) and a pointer to it (+0x37c), the
    // shape of an empty singly linked queue; nothing in the exe reads either field.
    void* Field_0x378;          // retail +0x378
    void** Field_0x37c;         // retail +0x37c

private:
    CNNRichTextButtonControl(CNNRichTextButtonControl const&) = delete;
    CNNRichTextButtonControl& operator=(CNNRichTextButtonControl const&) = delete;
};

// FUN_0055a490 (cdecl) -- both outputs zeroed, then "tractor" 0x8b / 0xbc2, "next" 0x1d / 0xbb9,
// "prev" 0x1e / 0xbba, "next_subtarget" 0x21 / 0x41f, "prev_subtarget" 0x22 / 0x420 (stricmp,
// first match wins). Callers: Create's "event" and Init.
void ButtonKeyCommandLookup(char const* keyName, int* outCommandID, int* outToolTipIDs);
