// WinControl: the mesh-backed Win3D every NeuroNet control, UIScroll, BaseRichTextWin /
// RichTextWin and most HUD panels derive from. RTTI .?AUWinControl@@ : Win3D, IDataViewOwner.
//
// Retail: freelancer.exe, class WinControl.

#pragma once

// Constructed by FUN_0059f860, destroyed by FUN_0059fa50 (scalar deleting FUN_0059fa30), built
// by WINFACTORY<WinControl>::Create FUN_005a1a20 (operator_new(0x32c)).
//
// vftable 0x005e5e44 (45 slots): slots 0..27 are Win3D's (Win3D.h), 28..44 WinControl's own.
// The IDataViewOwner face sits at +0x7c (vftable 0x005e5e38).
//
// Layout (FUN_0059f860):
//   +0x000 Win3D (0x7c)
//   +0x07c IDataViewOwner vptr
//   +0x080 CClientMeshHolder (0x28): holder ctor FUN_00420d40, +0x90 anim = -1,
//          +0x94..+0xa4 = 1.0f; the holder's own vftable 0x005d2efc is not modelled
//   +0x0a8 offset[3]            ("offset" in the BaseFrame ini; added to +0x60 for the mesh)
//   +0x0b4 half extents[3]      ("mouse_size"; the box FUN_005a1130 tests the ray against)
//   +0x0c0 hit offset[3]        (added to the hit box position by FUN_005a0340)
//   +0x0cc tooltip id           ("tooltip"; slot 34 / FUN_005a0340)
//   +0x0d0 char[0x100] mesh path (slot 38)
//   +0x1d0 char[0x100] hardpoint name (slot 35 attaches to the parent's hardpoint of this name)
//   +0x2d0 m_Captured, +0x2d1 no_z_enable, +0x2d2 (property 9), +0x2d3 identity hit orientation
//   +0x2e0 requested position {0, 0, 10000.0f}; +0x2ec 0, +0x2f0 0 -- written by the ctor,
//          read by subclasses
//   +0x2f4 flag byte: bit0 = add +0xa8 to the instance position (ctor sets it)
//   +0x2f8 attach orientation[9], +0x31c attach position[3], +0x328 m_Attached
//   size 0x32c

#include "Common/Graphics/MeshHolder.h"
#include "Common/Fonts/IFont.h" // FontAlign, the justification of text controls
#include "Win3D.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

class CRichTextWin;
class CRichTextEditWin;
class CUIScroll;
class CCargoBarControl;
class CNNButtonControl;
class CNNEditControl;
class CNNStaticControl;
class CNNTextControl;
class CNNToggleButtonControl;
class CRichTextWireButtonControl;
class CScrollControl;
class CShipViewControl;
class CWireButtonControl;
class CWireStaticControl;

// The property ids WinControl's own SetProperty (slot 42, FUN_005a13c0) handles. Subclasses add
// their own ids above 11 and pass these down.
enum WinControlProperty
{
    WIN_PROP_HIDE = 1,            // A == 1 clears Flags bits 0..1, anything else sets them
    WIN_PROP_DISABLE = 2,         // Flags bit 0 = (A == 0)
    WIN_PROP_TOOL_TIP = 3,         // ToolTipIds = A
    WIN_PROP_MESH = 4,            // SetMesh(A, B)
    WIN_PROP_POSITION = 5,        // SetPosition(A)
    WIN_PROP_OFFSET = 6,          // Offset = *A, the instance re-placed
    WIN_PROP_GET_OFFSET = 7,       // *A = Offset
    WIN_PROP_ORIENTATION = 8,     // the instance's rotation from A (9 floats)
    WIN_PROP_FLAG2D2 = 9,         // +0x2d2 = (A != 0); nothing reads it
    WIN_PROP_GET_INSTANCE = 10,    // returns the mesh instance
    WIN_PROP_GET_MESH_PATH = 11,    // strncpy(A, MeshPath, B)
};

// The text property ids only CNNTextControl's SetProperty (FUN_0058b360, NNTextControl.cpp) and
// CNNEditControl's handle; every other control passes them to WinControl, which ignores them.
enum WinTextProperty
{
    TEXT_PROP_SET_TEXT = 0x1d,      // A = the wide text
    TEXT_PROP_SET_IDS = 0x1e,       // A = an IDS string id
    TEXT_PROP_GET_TEXT = 0x1f,      // returns the text pointer
    TEXT_PROP_GET_LENGTH = 0x20,    // returns wcslen of the text (0 without one)
    TEXT_PROP_GET_LINE_COUNT = 0x21,
    TEXT_PROP_UNKNOWN_22 = 0x22,   // A, B kept in two members nothing reads
    TEXT_PROP_TRIM = 0x23,         // A, B = the left and right trim, as float bits
    TEXT_PROP_CLICKABLE = 0x24,    // A != 0
    TEXT_PROP_TYPEWRITER = 0x50,   // A == 1: on, B milliseconds per character; else off
};

// CNNEditControl's own ids (LAB_0058c030); both answer 1.
enum WinEditProperty
{
    EDIT_PROP_EDITABLE = 0x43,     // A != 0: editable, a non-zero B is the new maximum length;
                                  // A == 0: read-only, the cursor removed
    EDIT_PROP_DIGITS_ONLY = 0x44,   // A bit 0
};

// CNNStaticControl's own ids (LAB_00589050).
enum WinStaticProperty
{
    STATIC_PROP_SET_ROLL = 0x0d,        // A = the float's bits; also the start roll
    STATIC_PROP_GET_ROLL = 0x0e,
    STATIC_PROP_SET_PITCH = 0x0f,
    STATIC_PROP_GET_PITCH = 0x10,
    STATIC_PROP_SET_YAW = 0x11,
    STATIC_PROP_GET_YAW = 0x12,
    STATIC_PROP_SET_INSTANCE = 0x17,    // A = a new engine instance; the angles reset
    STATIC_PROP_COLOURS = 0x18,        // A -> the mesh colour, B -> the wire colour
    STATIC_PROP_ENABLE_ROTATION = 0x1c, // A == 1; anything else also resets the orientation
    STATIC_PROP_FORCE_RADIUS = 0x4d,    // A, converted as unsigned
};

// The button ids: CNNButtonControl (FUN_0055bc30), WireButtonControl (LAB_005a4690) and
// CNNToggleButtonControl.
enum WinButtonProperty
{
    BUTTON_PROP_GET_COMMAND = 0x2e,     // *A = the button's command id
    BUTTON_TOGGLE_PROP_GET_STATE = 0x2f,       // *A = the toggle state
    BUTTON_TOGGLE_PROP_SET_STATE = 0x30,       // state = (A == 0) ? 1 : 0
    BUTTON_TOGGLE_PROP_SOUNDS = 0x31,         // A, B = the sound names of the two states (null keeps)
    BUTTON_PROP_NO_MESH_RENDER = 0x32,   // A != 0 sets, 0 clears ButtonBits2 kButtonNoMeshRender
    BUTTON_PROP_GLOW = 0x35,           // A != 0
    BUTTON_PROP_SPIN = 0x36,           // A == 1
};

// CargoBarControl's own ids.
enum WinCargoBarProperty
{
    BAR_PROP_COLOUR = 0x3f,            // A = the colour dword itself
    BAR_PROP_FILL = 0x40,              // A = capacity, B = used
    BAR_PROP_SEGMENTS = 0x41,          // A = tail segment, B = head segment
};

// ShipViewControl's own id (LAB_005864c0).
enum WinShipViewProperty
{
    SHIP_VIEW_PROP_MODE = 0x4c,         // A = the view mode
};

// The scroll bar property ids (ScrollControl FUN_005831b0 and CUIScroll LAB_00597350, the only
// handlers).
enum WinScrollProperty
{
    SCROLL_PROP_SET_RANGE = 0x37,   // A = minimum, B = maximum
    SCROLL_PROP_SET_VALUE = 0x38,   // A
    SCROLL_PROP_GET_MAX = 0x39,     // ScrollControl only
    SCROLL_PROP_GET_MIN = 0x3a,     // ScrollControl only
    SCROLL_PROP_GET_VALUE = 0x3b,
    SCROLL_PROP_SET_PAGE = 0x3c,    // A = page size, B = button step (0 = 1); ScrollControl only
    SCROLL_PROP_GET_PAGE = 0x3d,    // ScrollControl only
};

// The words of the A / B arguments of WIN_PROP_RENDER_FLAGS: a flag is set by any non-zero value
// in its 16-bit word.
enum WinRenderFlagsArg
{
    RENDER_ARG_NO_MESH_RENDER = 0x1,       // A, low word
    RENDER_ARG_NO_WIRE_RENDER = 0x10000,   // A, high word
    RENDER_ARG_NO_Z_ENABLE = 0x1,          // B, low word
    RENDER_ARG_NO_COLORING = 0x10000,     // B, high word
};

// Property ids CNNTextControl, CNNButtonControl and WireStaticControl handle alike.
enum WinSharedProperty
{
    // A != 0 shows the control in its lit (selected) state: CNNStaticControl +0x347,
    // CNNButtonControl ButtonBits 0x40, WireStaticControl WIRE_LIT, CNNTextControl bHighlighted.
    WIN_PROP_LIT = 0x0c,
    // Two flags per word, low word first: A = (no_mesh_render, no_wire_render), B =
    // (no_z_enable, no_coloring). CNNStaticControl takes all four; CargoBarControl draws its
    // border unless A's high word is set; ShipViewControl keeps A's low word as m_ViewFlags 8.
    WIN_PROP_RENDER_FLAGS = 0x19,
    WIN_PROP_COLOUR = 0x33,        // A -> the colour dword; B == 1 turns the colour override on
    WIN_PROP_DRAW_INACTIVE = 0x34,  // A != 0: CNNButtonControl ButtonBits2 0x10, WireStaticControl
                                  // WIRE_DRAW_INACTIVE
    // The NeuroNet panels (NN_News, NN_Repair, NN_MissionVendor, NN_ShipTrader): closed from
    // outside (the NavBar, FUN_0043e600), so without their close callback.
    WIN_PROP_CLOSE_FROM_OUTSIDE = 0x4e,
    WIN_PROP_BLINK = 0x51,         // A != 0 blinks
    // The NeuroNet dialogs (NN_Confirm, NN_Error, NN_Exit, NN_LoadSave, NN_Pause, NN_Prompt,
    // NN_News, NN_Repair, ...): SetOffset(*A) and SetPosition(Position).
    WIN_PROP_PLACE_AT_OFFSET = 0x42,
};

// The ids a control sends to its parent's SetProperty about itself (A = the sending control).
enum WinControlNotify
{
    WIN_NOTIFY_SHIP_VIEW_PICK = 0x15,   // ShipViewControl: A = the engine instance picked
    WIN_NOTIFY_SHIP_VIEW_DROP = 0x16,   // ShipViewControl: an item dropped on hardpoint A (its name)
    WIN_NOTIFY_STATIC_CLICK = 0x1a,     // CNNStaticControl: a left-button event other than a double click
    WIN_NOTIFY_STATIC_DOUBLE_CLICK = 0x1b, // CNNStaticControl: a left double click
    WIN_NOTIFY_HOVER = 0x25,          // WinControl::HitTest (FUN_005a0340) / CUIScroll: a hit
    WIN_NOTIFY_CLICK = 0x26,          // a button's Activate, CNNTextControl's release on it
    WIN_NOTIFY_DOUBLE_CLICK = 0x27,    // a double click (WireButtonControl: non-zero answer
                                     // suppresses the 0x26 that follows)
    WIN_NOTIFY_PRESS = 0x28,          // a left press on a button
    WIN_NOTIFY_RELEASE = 0x29,        // a release that is no click (CNNButtonControl: off the
                                     // button; CUIScroll: every release)
    WIN_NOTIFY_CAPTURED_LEAVE = 0x2a,  // a pressed button: the cursor moved off it
    WIN_NOTIFY_CAPTURED_ENTER = 0x2b,  // a pressed button: the cursor came back
    WIN_NOTIFY_HIGHLIGHT = 0x2c,      // MouseEnter, a press, the captured cursor back on
    WIN_NOTIFY_UNHIGHLIGHT = 0x2d,    // MouseLeave, the captured cursor off
    WIN_NOTIFY_TOGGLED = 0x30,        // CNNToggleButtonControl: B = its new state (the number
                                     // is also the toggle's own BUTTON_TOGGLE_PROP_SET_STATE)
    WIN_NOTIFY_SCROLL_VALUE = 0x3e,    // ScrollControl / CUIScroll: B = the new value
    WIN_NOTIFY_EDIT_CHANGED = 0x45,    // CNNEditControl: A = the text (null when emptied)
    WIN_NOTIFY_TEXT_HOVER = 0x46,      // CNNTextControl's hit: handled like WIN_NOTIFY_HOVER
    WIN_NOTIFY_TOOL_TIP = 0x4f,        // HitTest asks before the child's tooltip; non-zero
                                     // suppresses it
};

// RTTI .?AUIDataViewOwner@@. The base vftable 0x005e5efc holds two _purecall entries; every
// derived face (WinControl 0x005e5e38 and its subclasses) fills them with LAB_0053aaa0 (RET 8)
// and FUN_0053e4a0 (RET 4), and nothing in the exe registers the face: names unknown.
struct IDataViewOwner
{
    virtual void DataViewSlot0(unsigned a, unsigned b) = 0; // +0x00
    virtual void DataViewSlot1(unsigned a) = 0;             // +0x04
};

// FUN_005a1340 (thiscall on HalfExtents, RET 4; WinControlChildren.cpp) -- the mesh's box via
// FUN_0059f0d0; on success HalfExtents = {box[0], box[2], 0}. Callers pass a control's +0xb4
// and its +0x80 holder (NN_Inventory 0x004782b1 and nine other windows).
bool WinControlHalfExtentsFromMesh(Vector* halfExtents, CClientMeshHolder* holder);

// The bits of WinControl::m_PositionFlags.
enum WinPositionFlag
{
    WIN_POSITION_ADD_OFFSET = 0x1,   // the instance is placed at Position + Offset (the ctor sets it)
};

class CWinControl : public CWin3D, public IDataViewOwner  // retail: WinControl
{
public:
    // FUN_0059f860
    CWinControl();
    // FUN_0059fa50
    ~CWinControl() override;

    // --- Win3D overrides ---
    // slot 2 FUN_0043d950 -- returns this
    CWinControl* AsWinControl() override;
    // slot 4 FUN_005a0340
    bool HitTest(Vector const* ray) override;
    // slot 5 FUN_005a0880
    void SetPosition(Vector const* newPosition) override;
    // slot 7 FUN_005a0950
    void SetOrientation(Matrix const* newOrientation) override;
    // slot 10 FUN_0059fb60
    void Destroy() override;
    // slot 13 FUN_005a0760
    void Draw() override;
    // slot 19 FUN_005a0650
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // slot 23 FUN_005a0840 -- 0xef01 show / 0xef02 hide
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;

    // --- IDataViewOwner (vftable 0x005e5e38) ---
    // LAB_0053aaa0 -- no-op
    void DataViewSlot0(unsigned a, unsigned b) override;
    // FUN_0053e4a0 -- no-op
    void DataViewSlot1(unsigned a) override;

    // --- WinControl slots 28..44 ---
    // slot 28 (+0x70) LAB_0059fd10 -- read the [BaseFrame] ini at Path, then build every other
    // section's class_name through the factory with this as the parent
    virtual void LoadINI(char const* path);
    // slots 29 / 30 (+0x74 / +0x78) FUN_0053e4a0 -- no-op. Slot 29's argument is a FILE*: the
    // one override seen, NavBar's FUN_0043efd0, fprintf's its [NavBar] section into it (the
    // counterpart of slot 28 LoadINI). Slot 30 is the no-op in every WinControl vftable and no
    // caller is known: its purpose is unknown.
    virtual void SaveINI(FILE* file);
    virtual void Slot30(unsigned a);
    // slot 31 (+0x7c) FUN_005a0250
    virtual void SetOffset(float x, float y, float z);
    // slot 32 (+0x80) FUN_005a0300
    virtual void CaptureMouse();
    // slot 33 (+0x84) FUN_005a0320
    virtual void ReleaseMouse();
    // slot 34 (+0x88) FUN_005a0530 -- feed the ToolTip with this control's tooltip id
    virtual void ShowToolTip();
    // slot 35 (+0x8c) FUN_005a09d0
    virtual void RefreshAttachment();
    // slot 36 (+0x90) FUN_005a0a70
    virtual bool GetHardpointTransform(char const* name, Transform* outXform);
    // slot 37 (+0x94) FUN_005a0bc0
    virtual CWinControl* FindChild(char const* name);
    // slot 38 (+0x98) FUN_0059fbd0 -- MaterialPath is FUN_0059ec80's second argument.
    virtual void SetMesh(char const* path, char const* materialPath);
    // slot 39 (+0x9c) FUN_00401e90 -- no-op in every WinControl vftable; every Draw ends by
    // calling it
    virtual void PostDraw();
    // slot 40 (+0xa0) FUN_005a1670
    virtual void GetAttachOrientation(Matrix* outOrientation);
    // slot 41 (+0xa4) FUN_005a1750
    virtual void GetAttachPosition(Vector* outPosition);
    // slot 42 (+0xa8) FUN_005a13c0 -- property switch 1..11 (see WinControl.cpp). A and B
    // are dwords that are an int, a flag or a pointer depending on Msg.
    virtual intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b);

    // WIN_PROP_HIDE / WIN_PROP_DISABLE with A = 1 or 0 and B = 0, through slot 42 as above; the
    // result is not used. A caller that passes a variable for A keeps SetProperty: WinControl's
    // own case shows the control for any A other than 1, not only for 0.
    void Hide() { SetProperty(WIN_PROP_HIDE, 1, 0); }
    void Show() { SetProperty(WIN_PROP_HIDE, 0, 0); }
    void Disable() { SetProperty(WIN_PROP_DISABLE, 1, 0); }
    void Enable() { SetProperty(WIN_PROP_DISABLE, 0, 0); }

    // slot 43 (+0xac) FUN_005a1380
    virtual void AddAttachOffset(Vector const* delta);
    // slot 44 (+0xb0) FUN_00585090
    virtual bool NameEquals(char const* otherName);

    // FUN_005a06a0 (thiscall) -- with "DRAW STATIC CONTROLS" on and an instance bound, submit
    // the +0x80 instance with depth test off, tinted by DAT_00679bb4. The head of Draw
    // (FUN_005a0760 inlines it); BaseRichTextWin::Draw (0x0057ae1f) and two HUD draws
    // (0x00492a2c, 0x004d573e) call it directly.
    void DrawStaticMesh();

    // FUN_005a0c30 (thiscall, RET 4) -- every child that answers AsWinControl (slot 2) gets
    // SetProperty(1, bHide, 0); then this control's own Flags: bHide clears bits 0..1, otherwise
    // sets them. Callers: HUD_Target 0x004e2062 / 0x004e3621.
    void SetHiddenWithChildren(bool hide);

    // --- Child construction (WinControlChildren.cpp) ---
    // Each is thiscall on the parent: FUN_0059db20(Name, <class>, this, 0), then -- when the
    // factory returned an object -- that control's Init with the remaining arguments in order.
    // The return value is FUN_0059db20's result (null when the factory failed).
    //
    // FUN_005a0c90 (RET 0x3c) -- "ButtonControl" + ButtonControl::Init FUN_0055ac30. The Init
    // arguments land at +0xd0 (mesh), +0x350 (string), +0x360 (sound, slot at +0x374), the
    // FUN_0055a490 key lookup (+0x34c / +0xcc), +0xa8 (position), +0x1d0 (hardpoint), +0xb4
    // (half extents), +0x331 bit 0, +0x330 bits 3 and 5, +0x2d1, +0xcc, +0x32c and +0x34c.
    CNNButtonControl* CreateButtonControl(char const* name, char const* meshPath, char const* mesh2,
                                         char const* soundName, char const* keyCommandName,
                                         Vector const* position, char const* hardpoint,
                                         Vector const* halfExtents, unsigned char noMeshRender,
                                         unsigned char actionButton, unsigned char noColorChange,
                                         unsigned char noZEnable, int toolTipIDs, int toolTip2IDs,
                                         int commandID);
    // FUN_005a0d00 (RET 0x24) -- "WireButtonControl" + WireButtonControl::Init FUN_005a3ee0.
    CWireButtonControl* CreateWireButtonControl(char const* name, char const* soundName,
                                               Vector const* position, Vector const* halfExtents,
                                               unsigned char alwaysWhite, unsigned char noZEnable,
                                               int toolTipIDs, int commandID, int edgeMask);
    // FUN_005a0d60 (RET 0x1c) -- "WireStaticControl" + WireStaticControl::Init FUN_005a3360.
    CWireStaticControl* CreateWireStaticControl(char const* name, Vector const* position,
                                               Vector const* halfExtents, unsigned char alwaysWhite,
                                               unsigned char noZEnable, int toolTipIDs, int edgeMask);
    // FUN_005a17e0 (RET 0x20) -- "UIScroll" with the UIPayloadScrollCycle {Width, Height,
    // float(Min), float(Max), float(Page), 1.0f, bHorizontal}; on a non-null result
    // SetScrollOffset(Position) FUN_005972d0, SetValue(0) FUN_00595db0 and SetHorizontal
    // FUN_00597550. Caller: HUD_Status::Create 0x004daf10 ("WeaponListScroll").
    CUIScroll* CreateUIScroll(char const* name, Vector const* position, float width, float height,
                             int minimum, int maximum, int page, unsigned char horizontal);
    // FUN_005a1870 (RET 0x20) -- FUN_005a17e0 with the class name "UICycle" (0x005e53f4).
    // Caller: NN_Preferences::Create 0x004aa7ab ("video_mode_cycle").
    CUIScroll* CreateUICycle(char const* name, Vector const* position, float width, float height,
                            int minimum, int maximum, int page, unsigned char horizontal);
    // FUN_005a10e0 (RET 0x14) -- "RichTextWin", then SetNormSize (FUN_00579cc0), SetAttachOffset
    // (FUN_00579c40) and SetAutoScrollbar (FUN_005799f0). Unlike the others it does not test
    // the factory's result before configuring it.
    CRichTextWin* CreateRichTextWin(char const* name, float width, float height,
                                   Vector const* attachOffset, bool autoScrollbar);
    // FUN_005a1900 (RET 0x14) -- "UITextEdit" with the UIPayloadText {Width, Height, Caption};
    // on a non-null result SetAttachOffset (FUN_00579c40). Caller: NN_LoadSave::Create
    // 0x00486739 ("LoadSave_Edit2").
    CRichTextEditWin* CreateUITextEdit(char const* name, Vector const* attachOffset, float width,
                                      float height, wchar_t* caption);
    // FUN_005a1950 (RET 0x28) -- "RichTextWireButtonControl" + FUN_005a4810.
    CRichTextWireButtonControl* CreateRichTextWireButtonControl(char const* name, char const* soundName,
                                                               Vector const* position, Vector const* halfExtents,
                                                               unsigned char alwaysWhite, unsigned char noZEnable,
                                                               int toolTipIDs, unsigned captionIDs,
                                                               int commandID, int edgeMask);
    // FUN_005a0db0 (RET 0x40) -- "StaticControl" + StaticControl::Init FUN_00588540.
    CNNStaticControl* CreateStaticControl(char const* name, char const* meshPath, Vector const* position,
                                         char const* hardpoint, Vector const* halfExtents,
                                         unsigned char noZEnable, unsigned char zClear,
                                         unsigned char noMeshRender, unsigned char noWireRender,
                                         unsigned char noColoring, unsigned char renderToWindow,
                                         unsigned char noClearRender, int forceRadius,
                                         int rotationSpeed, unsigned char enableRotation,
                                         Vector const* startYpr);
    // FUN_005a0e30 (RET 0x2c) -- "TextControl" + TextControl::Init FUN_0058a110. The arguments
    // follow TextControl's ini keys (font, offset, hardpoint, width, height, font_scale,
    // stringID, justification, tooltip); FontScale is never read. bTopLeftAnchor (+0x378) set:
    // Position is the text rectangle's upper-left corner; clear: its centre.
    CNNTextControl* CreateTextControl(char const* name, char const* styleName, Vector const* position,
                                     char const* hardpoint, float width, float height,
                                     float fontScale, unsigned ids, int justification,
                                     int textToolTipIDs, unsigned char topLeftAnchor);
    // FUN_005a1080 (RET 0x24) -- "CargoBarControl" + CargoBarControl::Init FUN_0055ee80
    // (CargoBarControl.cpp). Color / HighlightColor are RGBA byte quads in a dword.
    CCargoBarControl* CreateCargoBarControl(char const* name, char const* meshPath,
                                           Vector const* newOffset, char const* hardpoint,
                                           Vector const* newHalfExtents, unsigned char horizontal,
                                           int toolTip2IDs, unsigned color, unsigned highlightColor);
    // FUN_005a1020 (RET 0x28) -- "ShipViewControl" + ShipViewControl::Init FUN_005842a0
    // (ShipViewControl.cpp). RectColor / WireColor point at RGBA byte quads.
    CShipViewControl* CreateShipViewControl(char const* name, Vector const* rotSpeed,
                                           Vector const* newOffset, Vector const* ypr,
                                           Vector const* newViewSize, char const* hardpoint,
                                           bool showRect, bool showWire, unsigned const* rectColor,
                                           unsigned const* wireColor);
    // FUN_005a0e90 (RET 0x28) -- "EditControl" + FUN_0058a110 (TextControl::Init) with the
    // helper's arguments 2..10 and a trailing 0 for Init's last (byte +0x378) argument.
    CNNEditControl* CreateEditControl(char const* name, char const* styleName, Vector const* position,
                                     char const* hardpoint, float width, float height,
                                     float fontScale, unsigned ids, int justification,
                                     int textToolTipIDs);
    // FUN_005a0fb0 (RET 0x38) -- "ToggleButtonControl" + ToggleButtonControl::Init FUN_0055c1c0
    // with arguments 2..14. That Init sets byte +0x335 = 1, runs ButtonControl::Init
    // FUN_0055ac30(MeshPath, AltMeshPath, SoundName, KeyCommandName, Position, Hardpoint,
    // HalfExtents, bNoMeshRender, bActionButton, bNoColorChange, bNoZEnable, ToolTipIds,
    // ToolTip2Ids, 0) and loads AltMeshPath into a second mesh holder at +0x378.
    CNNToggleButtonControl* CreateToggleButtonControl(char const* name, char const* meshPath,
                                                     char const* altMeshPath, char const* soundName,
                                                     char const* keyCommandName, Vector const* position,
                                                     char const* hardpoint, Vector const* halfExtents,
                                                     unsigned char noMeshRender, unsigned char actionButton,
                                                     unsigned char noColorChange, unsigned char noZEnable,
                                                     int toolTipIDs, int toolTip2IDs);
    // FUN_005a0ef0 (RET 0x70) -- "ScrollControl" + ScrollControl::Init FUN_00582120
    // (ScrollControl.cpp) with the other 27 arguments. Callers: 0x004bf4ec, 0x004c1093.
    CScrollControl* CreateScrollControl(
        char const* name, char const* backMesh, Vector const* backOffset, char const* backHP,
        Vector const* backMouse, bool backNoMeshRender, char const* nextMesh,
        Vector const* nextOffset, char const* nextHP, Vector const* nextMouse,
        bool nextNoMeshRender, char const* prevMesh, Vector const* prevOffset,
        char const* prevHP, Vector const* prevMouse, bool prevNoMeshRender,
        char const* thumbMesh, Vector const* thumbOffset0, Vector const* thumbOffset1,
        char const* thumbHP0, char const* thumbHP1, Vector const* thumbMouse,
        bool thumbNoMeshRender, int minRange, int maxRange, int pageSize,
        bool sliderBehavior, bool noZEnableArg);

    CClientMeshHolder const& GetMeshHolder() const { return m_MeshHolder; }
    CClientMeshHolder& GetMeshHolder() { return m_MeshHolder; }
    // The offset member itself; the virtual SetOffset also re-places the instance.
    Vector const& GetOffset() const { return m_Offset; }
    void StoreOffset(Vector const& value) { m_Offset = value; }
    // The offset back at the rest offset the HUD panels park in m_HomeOffset.
    void RestoreHomeOffset() { m_Offset = m_HomeOffset; }
    void SetOffsetY(float value) { m_Offset.y = value; }
    Vector const& GetHalfExtents() const { return m_HalfExtents; }
    void SetHalfExtents(Vector const& value) { m_HalfExtents = value; }
    // The half extents taken from the mesh's box (WinControlHalfExtentsFromMesh).
    void HalfExtentsFromMesh() { WinControlHalfExtentsFromMesh(&m_HalfExtents, &m_MeshHolder); }
    Vector const& GetHitOffset() const { return m_HitOffset; }
    int GetToolTipIDs() const { return m_ToolTipIDs; }
    void SetToolTipIDs(int value) { m_ToolTipIDs = value; }
    // Copies path into the mesh path without loading it.
    void SetMeshPath(char const* path) { strcpy(m_MeshPath, path); }
    bool IsCaptured() const { return m_Captured != 0; }
    Vector const& GetHomeOffset() const { return m_HomeOffset; }
    void SetHomeOffset(Vector const& value) { m_HomeOffset = value; }
    int GetUserData() const { return m_UserData; }
    void SetUserData(int value) { m_UserData = value; }
    void* GetOwnerData() const { return m_OwnerData; }
    void SetOwnerData(void* value) { m_OwnerData = value; }
    // The stored hardpoint position itself (the virtual GetAttachPosition is slot 41).
    Vector const& GetStoredAttachPosition() const { return m_AttachPosition; }

protected:
    CClientMeshHolder m_MeshHolder;   // +0x080
    Vector m_Offset;                  // +0x0a8
    Vector m_HalfExtents;             // +0x0b4
    Vector m_HitOffset;               // +0x0c0
    int m_ToolTipIDs;                 // +0x0cc
    char m_MeshPath[0x100];           // +0x0d0
    char m_HardpointName[0x100];      // +0x1d0

private:
    unsigned char m_Captured;        // +0x2d0

protected:
    unsigned char m_NoZEnable;       // +0x2d1
    unsigned char m_Field2d2;         // +0x2d2 -- property 9 (FUN_005a13c0) and 1 by several subclasses; never read in
                                    // the exe

private:
    unsigned char m_IdentityHitOrientation; // +0x2d3
    // +0x2d4 -- not written by the ctor and never read by WinControl itself: the HUD panels park
    // a child's rest Offset here (HUD_Target 0x004e0ee0.., HUD_ContactList 0x004d38e7) and hand
    // it to ButtonMover as the slide start (0x0045ce55, 0x004e4188).
    Vector m_HomeOffset;

protected:
    // +0x2e0 -- ctor {0, 0, 10000.0f}; the ButtonControl, StaticControl, TextControl and
    // WireStaticControl SetPosition overrides store their NewPosition here. No reader found.
    Vector m_RequestedPosition;

private:
    int m_UserData;                   // +0x2ec -- ctor 0
    void* m_OwnerData;                 // +0x2f0 -- ctor 0

protected:
    unsigned char m_PositionFlags;   // +0x2f4 -- bit0: instance position includes +0xa8
    // +0x2f8: the orientation, then the position of the hardpoint this control is attached to
    // -- together the Transform GetHardpointTransform fills.
    union
    {
        struct
        {
            Matrix m_AttachOrientation;   // +0x2f8
            Vector m_AttachPosition;      // +0x31c
        };
        Transform m_AttachXform;          // +0x2f8
    };
    unsigned char m_Attached;        // +0x328

private:
    struct LayoutCheck;
    CWinControl(CWinControl const&) = delete;
    CWinControl& operator=(CWinControl const&) = delete;
};

static_assert(sizeof(CWinControl) == 0x32c, "retail CWinControl is 0x32c bytes");

struct CWinControl::LayoutCheck
{
    static_assert(offsetof(CWinControl, m_MeshHolder) == 0x80, "CWinControl +0x80 mesh holder");
    static_assert(offsetof(CWinControl, m_Offset) == 0xa8, "CWinControl +0xa8 offset");
    static_assert(offsetof(CWinControl, m_HalfExtents) == 0xb4, "CWinControl +0xb4 half extents");
    static_assert(offsetof(CWinControl, m_HitOffset) == 0xc0, "CWinControl +0xc0 hit offset");
    static_assert(offsetof(CWinControl, m_ToolTipIDs) == 0xcc, "CWinControl +0xcc tooltip");
    static_assert(offsetof(CWinControl, m_MeshPath) == 0xd0, "CWinControl +0xd0 mesh path");
    static_assert(offsetof(CWinControl, m_HardpointName) == 0x1d0, "CWinControl +0x1d0 hardpoint");
    static_assert(offsetof(CWinControl, m_Captured) == 0x2d0, "CWinControl +0x2d0 captured");
    static_assert(offsetof(CWinControl, m_RequestedPosition) == 0x2e0, "CWinControl +0x2e0");
    static_assert(offsetof(CWinControl, m_PositionFlags) == 0x2f4, "CWinControl +0x2f4 flags");
    static_assert(offsetof(CWinControl, m_AttachOrientation) == 0x2f8, "CWinControl +0x2f8 attach");
    static_assert(offsetof(CWinControl, m_AttachPosition) == 0x31c, "CWinControl +0x31c attach pos");
    static_assert(offsetof(CWinControl, m_Attached) == 0x328, "CWinControl +0x328 attached");
};
