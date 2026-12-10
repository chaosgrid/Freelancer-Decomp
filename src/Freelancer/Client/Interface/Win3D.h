// CWin3D: the root of every client GUI object (CWinControl, CTextWin, CWinObject,
// CUIListBoxBase, UIPage::CMasterWin, CTypeSelect, CUITable, CUIWinDeform, CHUD_Receiver), and
// the manager functions that update and draw the tree.
//
// Retail: freelancer.exe, Client\Interface\Win3D.cpp.

#pragma once

// Where the GUI class hierarchy lives:
//   - Win3D.{h,cpp}             -- CWin3D, the root, and the Win3D manager
//   - WinControl.{h,cpp}        -- CWinControl : CWin3D, IDataViewOwner
//   - Controls/{TextWin,WinObject,UIListBoxBase}.{h,cpp} -- CTextWin, CWinObject,
//     CUIListBoxBase : CWin3D
//   - Controls/RichDisplay.{h,cpp} -- CBaseRichTextWin : CWinControl, CRichTextWin,
//     CRichTextEditWin
//   - UIPage/UI*.{h,cpp}        -- the PAGE_*.txt UI* widgets on those bases
//   - UIPage/UIPage.{h,cpp}     -- UIPage::CPage / CMasterWin : CWin3D, IUIPage
//   - WinFactory.{h,cpp}        -- CWinfactory<T> / WinFactoryCreate
// The Options Video/Audio/Credits screens are NeuroNet sub-panels, not CWinControls.

#include <stddef.h>

#include "Math/Math3D.h"

struct CWin3D;
class CWinControl;
struct CSpaceCamera;
struct CI3DMathEngine;

// The tree links of a CWin3D (parent, next sibling, first child); not polymorphic.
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
    // Unlink child from the children; nothing when it is not one (Win3D.cpp).
    void RemoveChild(T* child);
    // Append child as the last child (CWin3D::Reparent's tail, Win3D.cpp).
    void AppendChild(T* child);

    T* m_Parent;      // +0x04 of the CWin3D
    T* m_NextSibling;
    T* m_ChildHead;
};

// The two values MouseEvent receives (the Win3D input handler builds them for USER_BUTTON0..7)
// from the queued mouse event that KeyMapRouteMouseEvent copies into the input record: the
// record's KeyDown is the DirectInput button-down bit, DoubleClick the double-click test (same
// button within the double-click time and 5 pixels).
//   Button -- -1 - (event - USER_BUTTON0) for USER_BUTTON0..7 (DirectInput button index), else 0
//   Action -- WIN3D_MOUSE_RELEASE; WIN3D_MOUSE_PRESS, WIN3D_MOUSE_DOUBLE_CLICK when that press
//             is a double click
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

// The modifier byte Win3DDispatchKey builds and passes to KeyEvent as its second argument;
// bits 5..7 are zero (the original leaves bits of the record pointer there).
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
    int Button;
    int Action;
};

// The message ids ProcessMessage carries between windows. Several panels relay them unchanged
// into their SetProperty, which then switches on the same ids.
enum Win3DMessage : unsigned
{
    // A button's click: a = its command (CUITextMsgButton, CTypeSelect).
    WIN_MSG_COMMAND = 0x3004,
    WIN_MSG_CONFIRM_ANSWER = 0x3006,    // CNNConfirm's answer (a 1 yes / 0 no), CNNError's close
    WIN_MSG_SELECTION_CHANGED = 0x300d, // CUIFastTable: another row selected (a table, b row)
    WIN_MSG_PRESS = 0xf001,            // CUIListBoxBase row / CUIFastTable cell press
    WIN_MSG_DOUBLE_CLICK = 0xf002,      // CUIListBoxBase row / CUIFastTable row double click
    WIN_MSG_ESCAPE = 0xf003,           // CRichTextEditWin: Escape
    WIN_MSG_ENTER = 0xf004,            // CRichTextEditWin: Enter
    WIN_MSG_SCROLL = 0xf005,           // CUIScroll: its value changed (a = the scroll bar)
    WIN_MSG_SHOW = 0xef01,             // CWinControl: shown at the parent's position
    WIN_MSG_HIDE = 0xef02,             // CWinControl: hidden; the NeuroNet panels close on it
};

// Flag bits of CWin3D::Flags (+0x6c).
enum Win3DFlags : unsigned char
{
    WIN3D_ACTIVE = 0x01,
    WIN3D_VISIBLE = 0x02,
    WIN3D_UNREGISTERED = 0x04,
    WIN3D_PICKABLE = 0x08
};

struct CWin3D : public LinkTree<CWin3D>  // retail: Win3D
{
    CWin3D();
    virtual ~CWin3D();

    // False.
    virtual bool Slot1(unsigned a, unsigned b);
    // Null here; CWinControl returns this.
    virtual CWinControl* AsWinControl();
    // Parent == ancestor, else ask the parent.
    virtual bool IsDescendantOf(CWin3D* ancestor);
    // Ray pick; false here.
    virtual bool HitTest(Vector const* ray);
    // Copy into Placement.translation.
    virtual void SetPosition(Vector const* newPosition);
    // True.
    virtual bool IsPositionInViewport(unsigned a);
    // Copy into Placement.rotation.
    virtual void SetOrientation(Matrix const* newOrientation);
    // SetOrientation, then SetPosition, both virtual.
    virtual void SetTransform(Transform const* newXform);
    // Reparent, register, clear WIN3D_UNREGISTERED and set WIN3D_ACTIVE | WIN3D_VISIBLE; true.
    virtual bool Create(CWin3D* newParent, void* data);
    // Clear active and visible, Destroy every child, then Unregister(this).
    virtual void Destroy();
    // Per child: Update when active, else UpdateInactive.
    virtual void Update();
    // UpdateInactive on every child that is not active.
    virtual void UpdateInactive();
    // Draw the visible children, sorted.
    virtual void Draw();
    // Nothing here. Win3DSetHover calls MouseLeave on the old hover object, MouseEnter then
    // MouseOver on the new one, each with the mouse ray.
    virtual void MouseOver(Vector const* ray);
    virtual void MouseEnter(Vector const* ray);
    virtual void MouseLeave(Vector const* ray);
    // Nothing.
    virtual void Slot17();
    // False here. The input handler passes the mouse wheel value for USER_WHEEL.
    virtual bool MouseWheelEvent(int value);
    // Bubble to the parent's MouseEvent; false at the root.
    virtual bool MouseEvent(Win3DMouseEvent const* event);
    // False here. Win3DDispatchKey passes (key, &modifier byte).
    virtual bool KeyEvent(unsigned key, unsigned char* modifiers);
    // False.
    virtual bool Slot21(unsigned a, unsigned b, unsigned c, unsigned d);
    // False here. The input handler passes the record's WParam / LParam for USER_CHAR.
    virtual bool CharEvent(unsigned a, unsigned b);
    // False here. Broadcast by Win3DBroadcast.
    virtual bool ProcessMessage(unsigned msg, unsigned a, unsigned b);
    // Slot24 on every child.
    virtual void Slot24(unsigned a);
    // 1.0f.
    virtual float Slot25();
    virtual float Slot26();
    virtual int GetHitPriority();

    // Draw this object's visible children sorted by DrawLayer, then Placement.translation.z.
    void DrawChildren();

    // The manager functions that change the tree links and the capture stack (Win3D.cpp).
    // The original has them as free functions that take the object as an argument.
    // Put object at the head of the capture stack (moving it there if present).
    static void PushCapture(CWin3D* object);
    // Unlink object from the capture stack.
    static void RemoveCapture(CWin3D* object);
    // Latch WIN3D_UNREGISTERED, drop focus/capture/hover references, unlink from the parent
    // and move the registry node to the pending-remove list. False when it was not registered.
    static bool Unregister(CWin3D* object);
    // Unlink child from its parent and append it as newParent's last child.
    static void Reparent(CWin3D* child, CWin3D* newParent);
    // Post-order delete of root's subtree: every child subtree, then Destroy and delete on
    // root. Null does nothing.
    static void DeleteTree(CWin3D* root);
    // Drop focus / capture, unregister everything, free both lists, give back the
    // interface material, release the cursors and the line batchers.
    static void ShutdownManager();

private:
    struct LayoutCheck;
    CWin3D(CWin3D const&) = delete;
    CWin3D& operator=(CWin3D const&) = delete;

public:
    // WinFactoryCreate's inline name copy: <= 31 chars + length, or empty.
    void SetName(char const* newName);
    char const* GetName() const { return Name; }
    bool HasFlag(Win3DFlags flag) const { return (Flags & flag) != 0; }
    // The active and visible bits set or cleared together in one write of the flags byte, the
    // way the original writes it inline. CWinControl::Show / Hide go through
    // SetProperty(WIN_PROP_HIDE) instead.
    void ShowAndActivate() { Flags = (unsigned char)(Flags | WIN3D_ACTIVE | WIN3D_VISIBLE); }
    void HideAndDeactivate() { Flags = (unsigned char)(Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE)); }
    // Sets flag when on, clears it otherwise.
    void AssignFlag(Win3DFlags flag, bool on) { Flags = (unsigned char)((Flags & ~flag) | (on ? flag : 0)); }

    char const* ClassName;      // +0x10 the class name of the factory that built it

    unsigned NameLength;        // +0x14
    char Name[32];              // +0x18 at most 31 characters
    CWin3D* CaptureNext;        // +0x38 next link of the mouse-capture stack

    // The orientation (identity at construction) and the position.
    Transform Placement;        // +0x3c
    unsigned char Flags;        // +0x6c (Win3DFlags)
    unsigned DrawLayer;         // +0x70 0 = draw at once, else the sort key

    int HitPriority;            // +0x74

    int DrawSubLayer;           // +0x78 0..7
};

static_assert(sizeof(CWin3D) == 0x7c, "retail CWin3D is 0x7c bytes");

struct CWin3D::LayoutCheck
{
    static_assert(offsetof(CWin3D, m_Parent) == 0x04, "CWin3D +0x04 parent");
    static_assert(offsetof(CWin3D, m_NextSibling) == 0x08, "CWin3D +0x08 next sibling");
    static_assert(offsetof(CWin3D, m_ChildHead) == 0x0c, "CWin3D +0x0c first child");
    static_assert(offsetof(CWin3D, ClassName) == 0x10, "CWin3D +0x10 class name");
    static_assert(offsetof(CWin3D, Name) == 0x18, "CWin3D +0x18 name");
    static_assert(offsetof(CWin3D, CaptureNext) == 0x38, "CWin3D +0x38 capture link");
    static_assert(offsetof(CWin3D, Placement) == 0x3c, "CWin3D +0x3c orientation, +0x60 position");
    static_assert(offsetof(CWin3D, Flags) == 0x6c, "CWin3D +0x6c flags");
    static_assert(offsetof(CWin3D, DrawLayer) == 0x70, "CWin3D +0x70 draw layer");
    static_assert(offsetof(CWin3D, HitPriority) == 0x74, "CWin3D +0x74 hit priority");
    static_assert(offsetof(CWin3D, DrawSubLayer) == 0x78, "CWin3D +0x78 sub-layer");
};

// ---------------------------------------------------------------------------------------
// Win3D manager (the rest of Win3D.cpp).
// ---------------------------------------------------------------------------------------

// Live CWin3D count (raised in the ctor, lowered in the dtor).
extern int g_Win3DLiveCount;

// Set the keyboard focus (Win3DDispatchKey sends keys to it first).
void Win3DSetKeyFocus(CWin3D* focus);
// Head of the capture stack.
CWin3D* Win3DGetCapture();
// First registered object whose ClassName stricmp-equals className.
CWin3D* Win3DFindByClassName(char const* className);
// First registered object whose Name stricmp-equals name.
CWin3D* Win3DFindByName(char const* name);
// First registered object, or 0.
CWin3D* Win3DGetFirstRegistered();
// Copy the cached mouse ray into out; returns out.
Vector* Win3DGetMouseRay(Vector* out);
// The software cursor's ray through the Win3D camera, built fresh: the cursor pixel onto the
// near plane ((pixel - centre) / scale * ZNear, z = -ZNear), turned by a copy of the camera
// orientation through Win3DTransformByMatrix, normalised by 1 / sqrt in double.
void Win3DCursorRay(Vector* ray);
// The same ray turned by engine's TransformMatrix in place of Win3DTransformByMatrix. engine is
// the caller's own math engine, created on first use (after the orientation copy) when null.
void Win3DCursorRayThroughEngine(Vector* ray, CI3DMathEngine*& engine);
// As Win3DCursorRayThroughEngine, with the near-plane point from CSpaceCamera::ScreenToNearPlane
// ((pixel - centre) * (ZNear / scale)).
void Win3DCursorRayFromNearPlane(Vector* ray, CI3DMathEngine*& engine);
// The Win3D scene camera (g_Win3DSceneCamera).
CSpaceCamera* Win3DGetCamera();
// That camera's viewport = {0, 0, width - 1, height - 1}.
void Win3DSetViewportSize(int width, int height);
// The object under the mouse.
CWin3D* Win3DGetHover();
// Append object to the registry.
void Win3DRegister(CWin3D* object);
// Key to the focus object (KeyEvent), else to every registered object until one returns true.
// record is the event record (EventHandler.h).
struct HUDCmdRecord;
bool Win3DDispatchKey(HUDCmdRecord const* record);
// The topmost pickable root-visible registered object ray hits.
CWin3D* Win3DPick(Vector const* ray);
// The same pick restricted to capture and its descendants.
CWin3D* Win3DPickWithin(CWin3D* capture, Vector const* ray);
// ProcessMessage on every registered object until one returns true.
bool Win3DBroadcast(unsigned msg, unsigned a, unsigned b);
// Change the hover object (MouseLeave on the old one, MouseEnter and MouseOver on the new one).
void Win3DSetHover(CWin3D* object);
// Per-frame update of every registered root (see Win3D.cpp).
void Win3DUpdateAll(double deltaSeconds);
// Draw every registered visible root, sorted by layer / depth / sub-layer.
void Win3DDrawAll();
// The render-state preamble of Win3DDrawAll on its own.
void Win3DBeginDraw();
// g_MaterialBatcher->SetBinOrder(1, 1), the epilogue of Win3DDrawAll.
void Win3DEndDraw();
// CWin3D::DrawChildren as a free function taking the parent.
void Win3DDrawChildrenOf(CWin3D* parent);
// Raised by the modal NN dialogs' ctors, lowered by their dtors; while it is non-zero
// Win3DUpdateAll updates only the CWinControl holding the mouse.
extern int g_ModalCaptureCount;
// True while any registered CWinControl holds the mouse (m_Captured).
bool Win3DAnyCaptured();
// The Win3D camera's viewport / near-far / field of view, the cursors, both line batchers, and
// interface\interface.generic.vms through the material cache. Caller: InitializeEngine.
void Win3DStartupManager(int width, int height);

