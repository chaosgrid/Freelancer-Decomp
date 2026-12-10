// CWinControl: the mesh-backed CWin3D every NeuroNet control, CUIScroll, CBaseRichTextWin /
// CRichTextWin and most HUD panels derive from.
//
// Retail: freelancer.exe, class WinControl.

#pragma once

#include "Common/Graphics/MeshHolder.h"
#include "Common/Fonts/IFont.h"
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

// The property ids CWinControl's own SetProperty handles. Subclasses add their own ids above 11
// and pass these down.
enum WinControlProperty
{
    WIN_PROP_HIDE = 1,            // A == 1 clears Flags bits 0..1, anything else sets them
    WIN_PROP_DISABLE = 2,         // Flags bit 0 = (A == 0)
    WIN_PROP_TOOL_TIP = 3,         // m_ToolTipIDs = A
    WIN_PROP_MESH = 4,            // SetMesh(A, B)
    WIN_PROP_POSITION = 5,        // SetPosition(A)
    WIN_PROP_OFFSET = 6,          // Offset = *A, the instance re-placed
    WIN_PROP_GET_OFFSET = 7,       // *A = Offset
    WIN_PROP_ORIENTATION = 8,     // the instance's rotation from A (9 floats)
    WIN_PROP_FLAG2D2 = 9,         // A != 0: the original keeps it in a byte nothing reads
    WIN_PROP_GET_INSTANCE = 10,    // returns the mesh instance
    WIN_PROP_GET_MESH_PATH = 11,    // strncpy(A, m_MeshPath, B)
};

// The text property ids only CNNTextControl's SetProperty (NNTextControl.cpp) and
// CNNEditControl's handle; every other control passes them to CWinControl, which ignores them.
enum WinTextProperty
{
    TEXT_PROP_SET_TEXT = 0x1d,      // A = the wide text
    TEXT_PROP_SET_IDS = 0x1e,       // A = an IDS string id
    TEXT_PROP_GET_TEXT = 0x1f,      // returns the text pointer
    TEXT_PROP_GET_LENGTH = 0x20,    // returns wcslen of the text (0 without one)
    TEXT_PROP_GET_LINE_COUNT = 0x21,
    TEXT_PROP_UNKNOWN_22 = 0x22,   // A, B: the original keeps them in two members nothing reads
    TEXT_PROP_TRIM = 0x23,         // A, B = the left and right trim, as float bits
    TEXT_PROP_CLICKABLE = 0x24,    // A != 0
    TEXT_PROP_TYPEWRITER = 0x50,   // A == 1: on, B milliseconds per character; else off
};

// CNNEditControl's own ids; both answer 1.
enum WinEditProperty
{
    // A != 0: editable, a non-zero B is the new maximum length; A == 0: read-only, the cursor
    // removed.
    EDIT_PROP_EDITABLE = 0x43,
    EDIT_PROP_DIGITS_ONLY = 0x44,   // A bit 0
};

// CNNStaticControl's own ids.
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

// The button ids: CNNButtonControl, CWireButtonControl and CNNToggleButtonControl.
enum WinButtonProperty
{
    BUTTON_PROP_GET_COMMAND = 0x2e,     // *A = the button's command id
    BUTTON_TOGGLE_PROP_GET_STATE = 0x2f,       // *A = the toggle state
    BUTTON_TOGGLE_PROP_SET_STATE = 0x30,       // state = (A == 0) ? 1 : 0
    BUTTON_TOGGLE_PROP_SOUNDS = 0x31,         // A, B = the sound names of the two states (null keeps)
    BUTTON_PROP_NO_MESH_RENDER = 0x32,   // A != 0 sets, 0 clears BUTTON_NO_MESH_RENDER
    BUTTON_PROP_GLOW = 0x35,           // A != 0
    BUTTON_PROP_SPIN = 0x36,           // A == 1
};

// CCargoBarControl's own ids.
enum WinCargoBarProperty
{
    BAR_PROP_COLOUR = 0x3f,            // A = the colour dword itself
    BAR_PROP_FILL = 0x40,              // A = capacity, B = used
    BAR_PROP_SEGMENTS = 0x41,          // A = tail segment, B = head segment
};

// CShipViewControl's own id.
enum WinShipViewProperty
{
    SHIP_VIEW_PROP_MODE = 0x4c,         // A = the view mode
};

// The scroll bar property ids (CScrollControl and CUIScroll, the only handlers).
enum WinScrollProperty
{
    SCROLL_PROP_SET_RANGE = 0x37,   // A = minimum, B = maximum
    SCROLL_PROP_SET_VALUE = 0x38,   // A
    SCROLL_PROP_GET_MAX = 0x39,     // CScrollControl only
    SCROLL_PROP_GET_MIN = 0x3a,     // CScrollControl only
    SCROLL_PROP_GET_VALUE = 0x3b,
    SCROLL_PROP_SET_PAGE = 0x3c,    // A = page size, B = button step (0 = 1); CScrollControl only
    SCROLL_PROP_GET_PAGE = 0x3d,    // CScrollControl only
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

// Property ids CNNTextControl, CNNButtonControl and CWireStaticControl handle alike.
enum WinSharedProperty
{
    // A != 0 shows the control in its lit (selected) state: CNNStaticControl's lit flag,
    // CNNButtonControl m_ButtonBits 0x40, CWireStaticControl WIRE_LIT, CNNTextControl
    // m_Highlighted.
    WIN_PROP_LIT = 0x0c,
    // Two flags per word, low word first: A = (no_mesh_render, no_wire_render), B =
    // (no_z_enable, no_coloring). CNNStaticControl takes all four; CCargoBarControl draws its
    // border unless A's high word is set; CShipViewControl keeps A's low word as m_ViewFlags 8.
    WIN_PROP_RENDER_FLAGS = 0x19,
    WIN_PROP_COLOUR = 0x33,        // A -> the colour dword; B == 1 turns the colour override on
    // A != 0: CNNButtonControl m_ButtonOptionBits 0x10, CWireStaticControl WIRE_DRAW_INACTIVE.
    WIN_PROP_DRAW_INACTIVE = 0x34,
    // The NeuroNet panels (CNNNews, CNNRepair, CNNMissionVendor, CNNShipTrader): closed from
    // outside (CNavBar), so without their close callback.
    WIN_PROP_CLOSE_FROM_OUTSIDE = 0x4e,
    WIN_PROP_BLINK = 0x51,         // A != 0 blinks
    // The NeuroNet dialogs (CNNConfirm, CNNError, CNNExit, CNNLoadSave, CNNPause, CNNPrompt,
    // CNNNews, CNNRepair, ...): SetOffset(*A) and SetPosition at their current position.
    WIN_PROP_PLACE_AT_OFFSET = 0x42,
};

// The ids a control sends to its parent's SetProperty about itself (A = the sending control).
enum WinControlNotify
{
    WIN_NOTIFY_SHIP_VIEW_PICK = 0x15,   // CShipViewControl: A = the engine instance picked
    WIN_NOTIFY_SHIP_VIEW_DROP = 0x16,   // CShipViewControl: an item dropped on hardpoint A (its name)
    WIN_NOTIFY_STATIC_CLICK = 0x1a,     // CNNStaticControl: a left-button event other than a double click
    WIN_NOTIFY_STATIC_DOUBLE_CLICK = 0x1b, // CNNStaticControl: a left double click
    WIN_NOTIFY_HOVER = 0x25,          // CWinControl::HitTest / CUIScroll: a hit
    WIN_NOTIFY_CLICK = 0x26,          // a button's Activate, CNNTextControl's release on it
    // A double click (CWireButtonControl: a non-zero answer suppresses the WIN_NOTIFY_CLICK that
    // follows).
    WIN_NOTIFY_DOUBLE_CLICK = 0x27,
    WIN_NOTIFY_PRESS = 0x28,          // a left press on a button
    // A release that is no click (CNNButtonControl: off the button; CUIScroll: every release).
    WIN_NOTIFY_RELEASE = 0x29,
    WIN_NOTIFY_CAPTURED_LEAVE = 0x2a,  // a pressed button: the cursor moved off it
    WIN_NOTIFY_CAPTURED_ENTER = 0x2b,  // a pressed button: the cursor came back
    WIN_NOTIFY_HIGHLIGHT = 0x2c,      // MouseEnter, a press, the captured cursor back on
    WIN_NOTIFY_UNHIGHLIGHT = 0x2d,    // MouseLeave, the captured cursor off
    // CNNToggleButtonControl: B = its new state (the number is also the toggle's own
    // BUTTON_TOGGLE_PROP_SET_STATE).
    WIN_NOTIFY_TOGGLED = 0x30,
    WIN_NOTIFY_SCROLL_VALUE = 0x3e,    // CScrollControl / CUIScroll: B = the new value
    WIN_NOTIFY_EDIT_CHANGED = 0x45,    // CNNEditControl: A = the text (null when emptied)
    WIN_NOTIFY_TEXT_HOVER = 0x46,      // CNNTextControl's hit: handled like WIN_NOTIFY_HOVER
    // HitTest asks before the child's tooltip; non-zero suppresses it.
    WIN_NOTIFY_TOOL_TIP = 0x4f,
};

// Two pure virtuals; CWinControl and its subclasses fill them with no-ops, and nothing
// registers the interface, so their names are not known.
struct IDataViewOwner
{
    virtual void DataViewSlot0(unsigned a, unsigned b) = 0;
    virtual void DataViewSlot1(unsigned a) = 0;
};

// The mesh's box (WinControlChildren.cpp); on success halfExtents = {box[0], box[2], 0}.
// Callers pass a control's HalfExtents and its mesh holder (CNNInventory and nine other
// windows).
bool WinControlHalfExtentsFromMesh(Vector* halfExtents, CClientMeshHolder* holder);

// The bits of CWinControl::m_PositionFlags.
enum WinPositionFlag
{
    WIN_POSITION_ADD_OFFSET = 0x1,   // the instance is placed at position + Offset (the ctor sets it)
};

class CWinControl : public CWin3D, public IDataViewOwner  // retail: WinControl
{
public:
    CWinControl();
    ~CWinControl() override;

    // --- CWin3D overrides ---
    // Returns this
    CWinControl* AsWinControl() override;
    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    void SetOrientation(Matrix const* newOrientation) override;
    void Destroy() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // WIN_MSG_SHOW / WIN_MSG_HIDE
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;

    // --- IDataViewOwner ---
    // No-op
    void DataViewSlot0(unsigned a, unsigned b) override;
    // No-op
    void DataViewSlot1(unsigned a) override;

    // --- CWinControl's own virtuals ---
    // Read the [BaseFrame] ini at path, then build every other section's class_name through
    // the factory with this as the parent.
    virtual void LoadINI(char const* path);
    // No-ops. SaveINI's argument is a FILE*: the one override seen, CNavBar's, fprintf's its
    // [NavBar] section into it (the counterpart of LoadINI). Slot30 is a no-op in every
    // CWinControl and no caller is known: its purpose is not known.
    virtual void SaveINI(FILE* file);
    virtual void Slot30(unsigned a);
    virtual void SetOffset(float x, float y, float z);
    virtual void CaptureMouse();
    virtual void ReleaseMouse();
    // Feed the tooltip with this control's tooltip id.
    virtual void ShowToolTip();
    virtual void RefreshAttachment();
    virtual bool GetHardpointTransform(char const* name, Transform* outXform);
    virtual CWinControl* FindChild(char const* name);
    // materialPath goes on to the mesh holder's load.
    virtual void SetMesh(char const* path, char const* materialPath);
    // No-op in every CWinControl; every Draw ends by calling it.
    virtual void PostDraw();
    virtual void GetAttachOrientation(Matrix* outOrientation);
    virtual void GetAttachPosition(Vector* outPosition);
    // Property switch 1..11 (see WinControl.cpp). a and b are an int, a flag or a pointer
    // depending on msg.
    virtual intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b);

    // WIN_PROP_HIDE / WIN_PROP_DISABLE with A = 1 or 0 and B = 0, through SetProperty; the
    // result is not used. A caller that passes a variable for A keeps SetProperty: CWinControl's
    // own case shows the control for any A other than 1, not only for 0.
    void Hide() { SetProperty(WIN_PROP_HIDE, 1, 0); }
    void Show() { SetProperty(WIN_PROP_HIDE, 0, 0); }
    void Disable() { SetProperty(WIN_PROP_DISABLE, 1, 0); }
    void Enable() { SetProperty(WIN_PROP_DISABLE, 0, 0); }

    virtual void AddAttachOffset(Vector const* delta);
    virtual bool NameEquals(char const* otherName);

    // With "DRAW STATIC CONTROLS" on and an instance bound, submit the mesh instance with depth
    // test off, tinted by the HUD chrome colour. The head of Draw; CBaseRichTextWin::Draw and
    // two HUD draws call it directly.
    void DrawStaticMesh();

    // Every child that answers AsWinControl gets SetProperty(WIN_PROP_HIDE, hide, 0); then this
    // control's own Flags: hide clears bits 0..1, otherwise sets them. Caller: CHUDTarget.
    void SetHiddenWithChildren(bool hide);

    // --- Child construction (WinControlChildren.cpp) ---
    // Each asks the factory for name with its class name and this as the parent, then -- when
    // the factory returned an object -- calls that control's Init with the remaining arguments
    // in order. The return value is the factory's result (null when the factory failed).
    //
    // "ButtonControl" + CNNButtonControl::Init.
    CNNButtonControl* CreateButtonControl(char const* name, char const* meshPath, char const* mesh2,
                                         char const* soundName, char const* keyCommandName,
                                         Vector const* position, char const* hardpoint,
                                         Vector const* halfExtents, unsigned char noMeshRender,
                                         unsigned char actionButton, unsigned char noColorChange,
                                         unsigned char noZEnable, int toolTipIDs, int toolTip2IDs,
                                         int commandID);
    // "WireButtonControl" + CWireButtonControl::Init.
    CWireButtonControl* CreateWireButtonControl(char const* name, char const* soundName,
                                               Vector const* position, Vector const* halfExtents,
                                               unsigned char alwaysWhite, unsigned char noZEnable,
                                               int toolTipIDs, int commandID, int edgeMask);
    // "WireStaticControl" + CWireStaticControl::Init.
    CWireStaticControl* CreateWireStaticControl(char const* name, Vector const* position,
                                               Vector const* halfExtents, unsigned char alwaysWhite,
                                               unsigned char noZEnable, int toolTipIDs, int edgeMask);
    // "UIScroll" with the UIPayloadScrollCycle {width, height, float(minimum), float(maximum),
    // float(page), 1.0f, horizontal}; on a non-null result SetScrollOffset(position), SetValue(0)
    // and SetHorizontal. Caller: CHUD_Status's Create ("WeaponListScroll").
    CUIScroll* CreateUIScroll(char const* name, Vector const* position, float width, float height,
                             int minimum, int maximum, int page, unsigned char horizontal);
    // CreateUIScroll with the class name "UICycle". Caller: CNNPreferences's Create
    // ("video_mode_cycle").
    CUIScroll* CreateUICycle(char const* name, Vector const* position, float width, float height,
                            int minimum, int maximum, int page, unsigned char horizontal);
    // "RichTextWin", then SetNormSize, SetAttachOffset and SetAutoScrollbar. Unlike the others it
    // does not test the factory's result before configuring it.
    CRichTextWin* CreateRichTextWin(char const* name, float width, float height,
                                   Vector const* attachOffset, bool autoScrollbar);
    // "UITextEdit" with the UIPayloadText {width, height, caption}; on a non-null result
    // SetAttachOffset. Caller: CNNLoadSave's Create ("LoadSave_Edit2").
    CRichTextEditWin* CreateUITextEdit(char const* name, Vector const* attachOffset, float width,
                                      float height, wchar_t* caption);
    // "RichTextWireButtonControl" + CRichTextWireButtonControl::Init.
    CRichTextWireButtonControl* CreateRichTextWireButtonControl(char const* name, char const* soundName,
                                                               Vector const* position, Vector const* halfExtents,
                                                               unsigned char alwaysWhite, unsigned char noZEnable,
                                                               int toolTipIDs, unsigned captionIDs,
                                                               int commandID, int edgeMask);
    // "StaticControl" + CNNStaticControl::Init.
    CNNStaticControl* CreateStaticControl(char const* name, char const* meshPath, Vector const* position,
                                         char const* hardpoint, Vector const* halfExtents,
                                         unsigned char noZEnable, unsigned char zClear,
                                         unsigned char noMeshRender, unsigned char noWireRender,
                                         unsigned char noColoring, unsigned char renderToWindow,
                                         unsigned char noClearRender, int forceRadius,
                                         int rotationSpeed, unsigned char enableRotation,
                                         Vector const* startYpr);
    // "TextControl" + CNNTextControl::Init. The arguments follow the text control's ini keys
    // (font, offset, hardpoint, width, height, font_scale, stringID, justification, tooltip);
    // fontScale is never read. topLeftAnchor set: position is the text rectangle's upper-left
    // corner; clear: its centre.
    CNNTextControl* CreateTextControl(char const* name, char const* styleName, Vector const* position,
                                     char const* hardpoint, float width, float height,
                                     float fontScale, unsigned ids, int justification,
                                     int textToolTipIDs, unsigned char topLeftAnchor);
    // "CargoBarControl" + CCargoBarControl::Init (CargoBarControl.cpp). color / highlightColor
    // are RGBA byte quads in a dword.
    CCargoBarControl* CreateCargoBarControl(char const* name, char const* meshPath,
                                           Vector const* newOffset, char const* hardpoint,
                                           Vector const* newHalfExtents, unsigned char horizontal,
                                           int toolTip2IDs, unsigned color, unsigned highlightColor);
    // "ShipViewControl" + CShipViewControl::Init (ShipViewControl.cpp). rectColor / wireColor
    // point at RGBA byte quads.
    CShipViewControl* CreateShipViewControl(char const* name, Vector const* rotSpeed,
                                           Vector const* newOffset, Vector const* ypr,
                                           Vector const* newViewSize, char const* hardpoint,
                                           bool showRect, bool showWire, unsigned const* rectColor,
                                           unsigned const* wireColor);
    // "EditControl" + CNNTextControl::Init with the helper's arguments 2..10 and a trailing 0
    // for Init's last (topLeftAnchor) argument.
    CNNEditControl* CreateEditControl(char const* name, char const* styleName, Vector const* position,
                                     char const* hardpoint, float width, float height,
                                     float fontScale, unsigned ids, int justification,
                                     int textToolTipIDs);
    // "ToggleButtonControl" + CNNToggleButtonControl::Init with arguments 2..14. That Init marks
    // the button as a toggle, runs CNNButtonControl::Init(meshPath, altMeshPath, soundName,
    // keyCommandName, position, hardpoint, halfExtents, noMeshRender, actionButton,
    // noColorChange, noZEnable, toolTipIDs, toolTip2IDs, 0) and loads altMeshPath into a
    // second mesh holder.
    CNNToggleButtonControl* CreateToggleButtonControl(char const* name, char const* meshPath,
                                                     char const* altMeshPath, char const* soundName,
                                                     char const* keyCommandName, Vector const* position,
                                                     char const* hardpoint, Vector const* halfExtents,
                                                     unsigned char noMeshRender, unsigned char actionButton,
                                                     unsigned char noColorChange, unsigned char noZEnable,
                                                     int toolTipIDs, int toolTip2IDs);
    // "ScrollControl" + CScrollControl::Init (ScrollControl.cpp) with the other 27 arguments.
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
    // The offset back at the rest offset the HUD panels park in m_HomeOffset.
    void RestoreHomeOffset() { Offset = m_HomeOffset; }
    // The half extents taken from the mesh's box (WinControlHalfExtentsFromMesh).
    void HalfExtentsFromMesh() { WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder); }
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
    // The stored hardpoint position itself (the virtual GetAttachPosition answers zero when
    // not attached).
    Vector const& GetStoredAttachPosition() const { return m_AttachXform.translation; }

protected:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    CClientMeshHolder m_MeshHolder;   // +0x080
public:
    Vector Offset;                  // +0x0a8
    Vector HalfExtents;             // +0x0b4
protected:
    Vector m_HitOffset;               // +0x0c0
    int m_ToolTipIDs;                 // +0x0cc
    char m_MeshPath[0x100];           // +0x0d0
    char m_HardpointName[0x100];      // +0x1d0
    unsigned char m_Captured;        // +0x2d0
    unsigned char m_NoZEnable;       // +0x2d1
    // The original has a byte here (+0x2d2) that the constructor zeroes and WIN_PROP_FLAG2D2 and
    // several subclasses set; nothing reads it.
    unsigned char m_IdentityHitOrientation; // +0x2d3
    // +0x2d4 -- not written by the ctor and never read by CWinControl itself: the HUD panels
    // park a child's rest Offset here (CHUDTarget, CHUD_ContactList) and hand it to
    // CButtonMover as the slide start.
    Vector m_HomeOffset;

    // +0x2e0 -- ctor {0, 0, 10000.0f}; the CNNButtonControl, CNNStaticControl, CNNTextControl
    // and CWireStaticControl SetPosition overrides store their newPosition here. Nothing reads
    // it.
    Vector m_RequestedPosition;
    int m_UserData;                   // +0x2ec -- ctor 0
    void* m_OwnerData;                 // +0x2f0 -- ctor 0
    unsigned char m_PositionFlags;   // +0x2f4 -- WinPositionFlag bits
    // +0x2f8: the orientation and position of the hardpoint this control is attached to, as
    // GetHardpointTransform fills them.
    Transform m_AttachXform;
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
    static_assert(offsetof(CWinControl, Offset) == 0xa8, "CWinControl +0xa8 offset");
    static_assert(offsetof(CWinControl, HalfExtents) == 0xb4, "CWinControl +0xb4 half extents");
    static_assert(offsetof(CWinControl, m_HitOffset) == 0xc0, "CWinControl +0xc0 hit offset");
    static_assert(offsetof(CWinControl, m_ToolTipIDs) == 0xcc, "CWinControl +0xcc tooltip");
    static_assert(offsetof(CWinControl, m_MeshPath) == 0xd0, "CWinControl +0xd0 mesh path");
    static_assert(offsetof(CWinControl, m_HardpointName) == 0x1d0, "CWinControl +0x1d0 hardpoint");
    static_assert(offsetof(CWinControl, m_Captured) == 0x2d0, "CWinControl +0x2d0 captured");
    static_assert(offsetof(CWinControl, m_RequestedPosition) == 0x2e0, "CWinControl +0x2e0");
    static_assert(offsetof(CWinControl, m_PositionFlags) == 0x2f4, "CWinControl +0x2f4 flags");
    static_assert(offsetof(CWinControl, m_AttachXform) == 0x2f8, "CWinControl +0x2f8 attach");
    static_assert(offsetof(CWinControl, m_Attached) == 0x328, "CWinControl +0x328 attached");
};
