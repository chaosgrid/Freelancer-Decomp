// Win3D: the root of every client GUI object (WinControl, TextWin, WinObject, ListBox,
// UIPage::MasterWin, TypeSelect, UITable, UIWinDeform, HUD_Receiver), and the manager
// functions that update and draw the tree. RTTI .?AUWin3D@@.
//
// Retail: freelancer.exe, Client\Interface\Win3D.cpp.

#pragma once

// Where the retail GUI class hierarchy lives in the port:
//   - Win3D.{h,cpp}             -- Win3D (0x7c), the root, and the Win3D manager
//   - WinControl.{h,cpp}        -- WinControl : Win3D, IDataViewOwner (0x32c)
//   - Controls/{TextWin,WinObject,UIListBoxBase}.{h,cpp} -- TextWin, WinObject, ListBox : Win3D
//   - Controls/RichDisplay.{h,cpp} -- BaseRichTextWin : WinControl, RichTextWin, RichTextEditWin
//   - UIPage/UI*.{h,cpp}        -- the PAGE_*.txt UI* widgets on those bases
//   - UIPage/UIPage.{h,cpp}     -- UIPage::Page / MasterWin : Win3D, IUIPage
//   - WinFactory.{h,cpp}        -- WINFACTORY<T> / FUN_0059db20
// The Options Video/Audio/Credits screens are NeuroNet sub-panels (FUN_004a9790), not
// WinControls.

// Layout (ctor FUN_004b6790, inlined into every derived ctor):
//   +0x00 vftable 0x005d5544 (28 slots)
//   +0x04 LinkTree<Win3D>: parent +0x04, next sibling +0x08, first child +0x0c
//   +0x10 class name -- &WINFACTORY<T>::ClassName of the factory that built it
//   +0x14 name length, +0x18 char name[32] (FUN_0059db20 copies <= 31 chars)
//   +0x38 next link of the mouse-capture stack (DAT_0067dce0, FUN_0059d8d0 / FUN_0059d960)
//   +0x3c 3x3 orientation (identity), +0x60 position[3]
//   +0x6c flags byte: bit0 active (Update vs UpdateInactive), bit1 visible, bit2 unregistered
//         latch (FUN_0059dc00), bit3 pickable (FUN_0059dd80 / FUN_0059de50)
//   +0x70 draw layer (0 = draw at once; FUN_0059e300 / FUN_0059e5c0 sort key)
//   +0x74 hit priority (slot 27), +0x78 draw sub-layer 0..7 (FUN_0059e300)
//   size 0x7c
//
// DAT_0067dcd4 counts live Win3D objects (++ in the ctor, -- in the dtor FUN_004b4fd0).

#include <stddef.h>

#include "Math/Math3D.h"

struct CWin3D;
class CWinControl;
struct CSpaceCamera;

// Retail LinkTree<Win3D> (RTTI .?AU?$LinkTree@UWin3D@@@@), non-polymorphic, at Win3D+4.
template <class T>
struct LinkTree
{
public:
    T* GetParent() const { return m_Parent; }
    T* GetNextSibling() const { return m_NextSibling; }
    T* GetChildHead() const { return m_ChildHead; }

protected:
    // The links change only through the tree operations of CWin3D (Reparent, Unregister,
    // ShutdownManager), which keep the parent and the sibling chain in step.
    void SetParent(T* value) { m_Parent = value; }
    // FUN_0059e7d0: unlink child from the children; nothing when it is not one (Win3D.cpp).
    void RemoveChild(T* child);
    // Append child as the last child (CWin3D::Reparent's tail, Win3D.cpp).
    void AppendChild(T* child);

    T* m_Parent;      // +0x04 of the Win3D
    T* m_NextSibling; // +0x08
    T* m_ChildHead;   // +0x0c
};

// The two dwords slot 19 receives (FUN_0059d140 cases 6..13 build it on the stack) from the
// queued mouse event that FUN_0041fd90 polls and FUN_00577680 copies into the input record:
// record +0x18 is the DirectInput button-down bit, +0x1a the double-click test (same button
// within the double-click time and 5 pixels).
//   Button -- -1 - (event - 6) for mouse button events 6..13 (DirectInput button index), else 0
//   Action -- 1 release; 2 press, 3 when that press is a double click
enum Win3DMouseButton : int
{
    WIN3D_MOUSE_LEFT = -1,
    WIN3D_MOUSE_RIGHT = -2
};

enum Win3DMouseAction : int
{
    WIN3D_MOUSE_RELEASE = 1,
    WIN3D_MOUSE_PRESS = 2,
    WIN3D_MOUSE_DOUBLE_CLICK = 3
};

// The modifier byte Win3DDispatchKey (FUN_0059dfd0) builds and passes to KeyEvent as its second
// argument; bits 5..7 are zero (retail leaves bits of the record pointer there).
enum Win3DKeyState : unsigned char
{
    WIN3D_KEY_RELEASED = 0x01,   // a key-up event
    WIN3D_KEY_PRESSED = 0x02,    // a key-down event
    WIN3D_KEY_SHIFT = 0x04,      // a Shift key is held
    WIN3D_KEY_CONTROL = 0x08,    // a Control key is held
    WIN3D_KEY_ALT = 0x10         // an Alt key is held
};

struct Win3DMouseEvent
{
    int button;
    int action;
};

// The message ids slot 23 (ProcessMessage) carries between windows. Several panels relay them
// unchanged into their slot 42 (SetProperty), which then switches on the same ids.
enum Win3DMessage : unsigned
{
    WIN_MSG_COMMAND = 0x3004,          // a button's click: A = its command (CUITextMsgButton
                                      // LAB_0059a3d0, TypeSelect)
    WIN_MSG_CONFIRM_ANSWER = 0x3006,    // NN_Confirm's answer (A 1 yes / 0 no), NN_Error's close
    WIN_MSG_SELECTION_CHANGED = 0x300d, // CUIFastTable: another row selected (A table, B row)
    WIN_MSG_PRESS = 0xf001,            // ListBox row / CUIFastTable cell press
    WIN_MSG_DOUBLE_CLICK = 0xf002,      // ListBox row / CUIFastTable row double click
    WIN_MSG_ESCAPE = 0xf003,           // RichTextEditWin: Escape (FUN_0057c9b0)
    WIN_MSG_ENTER = 0xf004,            // RichTextEditWin: Enter (FUN_0057c9b0)
    WIN_MSG_SCROLL = 0xf005,           // CUIScroll: its value changed (A = the scroll bar)
    WIN_MSG_SHOW = 0xef01,             // WinControl FUN_005a0840: shown at the parent's position
    WIN_MSG_HIDE = 0xef02,             // WinControl: hidden; the NeuroNet panels close on it
};

// Flag bits of CWin3D::m_Flags (+0x6c).
enum Win3DFlags : unsigned char
{
    WIN3D_ACTIVE = 0x01,
    WIN3D_VISIBLE = 0x02,
    WIN3D_UNREGISTERED = 0x04,
    WIN3D_PICKABLE = 0x08
};

struct CWin3D : public LinkTree<CWin3D>  // retail: Win3D
{
    // FUN_004b6790
    CWin3D();
    // slot 0 -- FUN_004b50f0 scalar deleting dtor around FUN_004b4fd0
    virtual ~CWin3D();

    // slot 1 (+0x04) LAB_0043d8a0 -- false
    virtual bool Slot1(unsigned a, unsigned b);
    // slot 2 (+0x08) FUN_004b5010 -- returns 0; WinControl FUN_0043d950 returns this
    virtual CWinControl* AsWinControl();
    // slot 3 (+0x0c) LAB_0043d8b0 -- parent == Ancestor, else ask the parent
    virtual bool IsDescendantOf(CWin3D* ancestor);
    // slot 4 (+0x10) FUN_0053f330 -- ray pick; false
    virtual bool HitTest(Vector const* ray);
    // slot 5 (+0x14) LAB_004b5020 -- copy three dwords to +0x60
    virtual void SetPosition(Vector const* newPosition);
    // slot 6 (+0x18) LAB_0043d8e0 -- true
    virtual bool IsPositionInViewport(unsigned a);
    // slot 7 (+0x1c) FUN_004b5040 -- copy nine dwords to +0x3c
    virtual void SetOrientation(Matrix const* newOrientation);
    // slot 8 (+0x20) LAB_00595f70 -- slot 7 (Transform), then slot 5 (Transform + 9)
    virtual void SetTransform(Transform const* newXform);
    // slot 9 (+0x24) FUN_004b5060 -- reparent, register, flags = (flags & 0xfb) | 3, true
    virtual bool Create(CWin3D* newParent, void* data);
    // slot 10 (+0x28) FUN_004b5090 -- flags &= 0xfc, children slot 10, FUN_0059dc00(this)
    virtual void Destroy();
    // slot 11 (+0x2c) FUN_005a17b0 -- per child: bit0 ? slot 11 : slot 12
    virtual void Update();
    // slot 12 (+0x30) LAB_004682f0 -- slot 12 on every child whose bit0 is clear
    virtual void UpdateInactive();
    // slot 13 (+0x34) FUN_0059e5c0 -- draw the visible children, sorted
    virtual void Draw();
    // slots 14 / 15 / 16 (+0x38 / +0x3c / +0x40) FUN_0053e4a0 -- nothing. Win3DSetHover calls
    // 16 on the old hover object, 15 then 14 on the new one, each with the mouse ray.
    virtual void MouseOver(Vector const* ray);
    virtual void MouseEnter(Vector const* ray);
    virtual void MouseLeave(Vector const* ray);
    // slot 17 (+0x44) FUN_00401e90 -- nothing
    virtual void Slot17();
    // slot 18 (+0x48) FUN_0053f330 -- false. The input dispatch's case 4 passes DAT_0061684c.
    virtual bool MouseWheelEvent(int value);
    // slot 19 (+0x4c) LAB_004b50c0 -- bubble to the parent's slot 19, false at the root
    virtual bool MouseEvent(Win3DMouseEvent const* event);
    // slot 20 (+0x50) LAB_0043d8a0 -- false. Win3DDispatchKey passes (key, &modifier byte).
    virtual bool KeyEvent(unsigned key, unsigned char* modifiers);
    // slot 21 (+0x54) LAB_0043d8f0 -- false
    virtual bool Slot21(unsigned a, unsigned b, unsigned c, unsigned d);
    // slot 22 (+0x58) LAB_0043d8a0 -- false. The input dispatch's event 2 passes record
    // +0x10/+0x14.
    virtual bool CharEvent(unsigned a, unsigned b);
    // slot 23 (+0x5c) LAB_004b50e0 -- false. Broadcast by Win3DBroadcast.
    virtual bool ProcessMessage(unsigned msg, unsigned a, unsigned b);
    // slot 24 (+0x60) LAB_0043d900 -- slot 24 on every child
    virtual void Slot24(unsigned a);
    // slots 25 / 26 (+0x64 / +0x68) LAB_0043d930 -- 1.0f
    virtual float Slot25();
    virtual float Slot26();
    // slot 27 (+0x6c) FUN_0043d940 -- +0x74
    virtual int GetHitPriority();

    // FUN_0059e5c0 (thiscall on Parent) -- draw Parent's visible children sorted by +0x70/+0x68.
    void DrawChildren();

    // The manager functions that change the tree links and the capture stack (Win3D.cpp).
    // Retail has them as cdecl functions that take the object as an argument.
    // FUN_0059d8d0 -- put object at the head of the capture stack (moving it there if present).
    static void PushCapture(CWin3D* object);
    // FUN_0059d960 -- unlink object from the capture stack.
    static void RemoveCapture(CWin3D* object);
    // FUN_0059dc00 -- latch bit2, drop focus/capture/hover references, unlink from the parent and
    // move the registry node to the pending-remove list. False when it was not registered.
    static bool Unregister(CWin3D* object);
    // FUN_0059dd00 -- unlink child from its parent and append it as newParent's last child.
    static void Reparent(CWin3D* child, CWin3D* newParent);
    // FUN_0043d2a0 -- post-order delete of root's subtree: every child subtree, then slot 10
    // Destroy and the scalar deleting dtor on root. Null does nothing.
    static void DeleteTree(CWin3D* root);
    // FUN_0059d6d0 -- drop focus / capture, unregister everything, free both lists, give back the
    // interface material, release the cursors and the line batchers.
    static void ShutdownManager();

private:
    struct LayoutCheck;
    CWin3D(CWin3D const&) = delete;
    CWin3D& operator=(CWin3D const&) = delete;
    void SetCaptureNext(CWin3D* value) { m_CaptureNext = value; }

public:
    // WinFactoryCreate's inline name copy: <= 31 chars + length, or empty.
    void SetName(char const* newName);
    char const* GetName() const { return m_Name; }
    char const* GetWinClassName() const { return m_ClassName; }
    void SetWinClassName(char const* value) { m_ClassName = value; }
    CWin3D* GetCaptureNext() const { return m_CaptureNext; }
    Matrix const& GetOrientation() const { return m_Orientation; }
    Vector const& GetPosition() const { return m_Position; }
    unsigned char GetFlags() const { return m_Flags; }
    bool HasFlag(Win3DFlags flag) const { return (m_Flags & flag) != 0; }
    // Sets / clears the given Win3DFlags bits (any combination).
    void SetFlags(unsigned char flags) { m_Flags = (unsigned char)(m_Flags | flags); }
    void ClearFlags(unsigned char flags) { m_Flags = (unsigned char)(m_Flags & ~flags); }
    // The active and visible bits set or cleared together in one write of the flags byte, the
    // way the original writes it inline. CWinControl::Show / Hide go through
    // SetProperty(WIN_PROP_HIDE) instead.
    void ShowAndActivate() { m_Flags = (unsigned char)(m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE); }
    void HideAndDeactivate() { m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE)); }
    // Sets flag when on, clears it otherwise.
    void AssignFlag(Win3DFlags flag, bool on) { m_Flags = (unsigned char)((m_Flags & ~flag) | (on ? flag : 0)); }
    unsigned GetDrawLayer() const { return m_DrawLayer; }
    void SetDrawLayer(unsigned value) { m_DrawLayer = value; }
    void SetHitPriority(int value) { m_HitPriority = value; }
    int GetDrawSubLayer() const { return m_DrawSubLayer; }

protected:
    char const* m_ClassName;      // +0x10

private:
    unsigned m_NameLength;        // +0x14
    char m_Name[32];              // +0x18
    CWin3D* m_CaptureNext;        // +0x38

protected:
    // +0x3c: the orientation, then the position -- together a Transform (FUN_00422690 and the
    // layout code take the 12 floats at this+0x3c as one).
    union
    {
        struct
        {
            Matrix m_Orientation;     // +0x3c
            Vector m_Position;        // +0x60
        };
        Transform m_Placement;        // +0x3c
    };
    unsigned char m_Flags;        // +0x6c (Win3DFlags)
    unsigned m_DrawLayer;         // +0x70

private:
    int m_HitPriority;            // +0x74

protected:
    int m_DrawSubLayer;           // +0x78
};

static_assert(sizeof(CWin3D) == 0x7c, "retail CWin3D is 0x7c bytes");

struct CWin3D::LayoutCheck
{
    static_assert(offsetof(CWin3D, m_Parent) == 0x04, "CWin3D +0x04 parent");
    static_assert(offsetof(CWin3D, m_NextSibling) == 0x08, "CWin3D +0x08 next sibling");
    static_assert(offsetof(CWin3D, m_ChildHead) == 0x0c, "CWin3D +0x0c first child");
    static_assert(offsetof(CWin3D, m_ClassName) == 0x10, "CWin3D +0x10 class name");
    static_assert(offsetof(CWin3D, m_Name) == 0x18, "CWin3D +0x18 name");
    static_assert(offsetof(CWin3D, m_CaptureNext) == 0x38, "CWin3D +0x38 capture link");
    static_assert(offsetof(CWin3D, m_Orientation) == 0x3c, "CWin3D +0x3c orientation");
    static_assert(offsetof(CWin3D, m_Position) == 0x60, "CWin3D +0x60 position");
    static_assert(offsetof(CWin3D, m_Flags) == 0x6c, "CWin3D +0x6c flags");
    static_assert(offsetof(CWin3D, m_DrawLayer) == 0x70, "CWin3D +0x70 draw layer");
    static_assert(offsetof(CWin3D, m_HitPriority) == 0x74, "CWin3D +0x74 hit priority");
    static_assert(offsetof(CWin3D, m_DrawSubLayer) == 0x78, "CWin3D +0x78 sub-layer");
};

// ---------------------------------------------------------------------------------------
// Win3D manager (the rest of Win3D.cpp).
// ---------------------------------------------------------------------------------------

// DAT_0067dcd4 -- live Win3D count.
extern int g_Win3DLiveCount;

// FUN_0059d8c0 -- DAT_0067dcdc = Focus (keyboard focus; FUN_0059dfd0 sends keys to it first).
void Win3DSetKeyFocus(CWin3D* focus);
// FUN_0059d9b0 -- head of the capture stack (DAT_0067dce0).
CWin3D* Win3DGetCapture();
// FUN_0059d9c0 -- first registered object whose +0x10 class name stricmp-equals ClassName.
CWin3D* Win3DFindByClassName(char const* className);
// FUN_0059da10 -- first registered object whose +0x18 name stricmp-equals Name.
CWin3D* Win3DFindByName(char const* name);
// FUN_0059da50 -- first registered object, or 0.
CWin3D* Win3DGetFirstRegistered();
// FUN_0059da70 -- copy the cached mouse ray DAT_0067dbcc/d0/d4 into Out; returns Out.
Vector* Win3DGetMouseRay(Vector* out);
// FUN_0059da60 -- &DAT_0067dbf8, the Win3D scene camera.
CSpaceCamera* Win3DGetCamera();
// FUN_0059dcc0 -- that camera's viewport = {0, 0, Width - 1, Height - 1} (FUN_0040fb80).
void Win3DSetViewportSize(int width, int height);
// FUN_0059daa0 -- the object under the mouse (DAT_0067dcd8).
CWin3D* Win3DGetHover();
// FUN_0059dbf0 -- append Object to the registry (DAT_0067dbe4, FUN_0059e810).
void Win3DRegister(CWin3D* object);
// FUN_0059dfd0 -- key to the focus object (slot 20), else to every registered object until one
// returns true. Record is the event record DAT_0067c278 (EventHandler.h).
struct HUDCmdRecord;
bool Win3DDispatchKey(HUDCmdRecord const* record);
// FUN_0059dd80 -- the topmost pickable root-visible registered object Ray hits.
CWin3D* Win3DPick(Vector const* ray);
// FUN_0059de50 -- the same pick restricted to Capture and its descendants.
CWin3D* Win3DPickWithin(CWin3D* capture, Vector const* ray);
// FUN_0059df40 -- slot 23 on every registered object until one returns true.
bool Win3DBroadcast(unsigned msg, unsigned a, unsigned b);
// FUN_0059df80 -- change the hover object (slot 16 on the old one, 15 and 14 on the new one).
void Win3DSetHover(CWin3D* object);
// FUN_0059e080 -- per-frame update of every registered root (see Win3D.cpp).
void Win3DUpdateAll(double deltaSeconds);
// FUN_0059e300 -- draw every registered visible root, sorted by layer / depth / sub-layer.
void Win3DDrawAll();
// FUN_0059e500 -- the render-state preamble of FUN_0059e300 on its own.
void Win3DBeginDraw();
// FUN_0059e5a0 -- g_MaterialBatcher slot 8 (1, 1), the epilogue of FUN_0059e300.
void Win3DEndDraw();
// FUN_0059e6e0 (cdecl) -- the same body for callers that pass the parent on the stack.
void Win3DDrawChildrenOf(CWin3D* parent);
// DAT_0067dccc -- raised by the modal NN dialogs' ctors, lowered by their dtors; while it is
// non-zero FUN_0059e080 updates only the WinControl holding the mouse.
extern int g_ModalCaptureCount;
// FUN_0059e6a0 -- true while any registered WinControl holds the mouse (+0x2d0).
bool Win3DAnyCaptured();
// FUN_0059d5a0 -- the Win3D camera's viewport / near-far / field of view, the cursors, both
// line batchers, and interface\interface.generic.vms through the material cache
// (DAT_0067dbc8). Caller: InitializeEngine.
void Win3DStartupManager(int width, int height);

class Vector;
class Matrix;
// FUN_00423b90 (cdecl Out, Matrix, Source) -- TransformMatrix through the engine cached in
// DAT_006679d8, into a local that is then copied to Out.
void Win3DTransformByMatrix(Vector& out, Matrix const& mat, Vector const& source);
// DAT_006679d8 itself, acquired when still null -- the test-and-fill the OpenGL.cpp sites repeat
// inline before calling the engine directly.
struct CI3DMathEngine;
CI3DMathEngine* Win3DTransformMathEngine();
