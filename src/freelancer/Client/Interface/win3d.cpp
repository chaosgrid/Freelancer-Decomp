// Win3D, the root of the client GUI, and its manager: the object tree, mouse capture and
// hover, name lookup, the per-frame update and draw passes, and shutdown. Declared in win3d.h.
//
// Retail: freelancer.exe, Client\Interface\Win3D.cpp.

#include "Interface/win3d.h"

#include "Common/client_cliobj.h"
#include "Common/Graphics/client_mesh_load.h"
#include "Common/Graphics/engine_light.h"
#include "Interface/event_handler.h"
#include "Space/HUD/hud_widescreen.h"    // port-only (widescreen)
#include "Common/mouse.h"
#include "NeuroNet/Controls/nn_rollover.h"
#include "NeuroNet/Controls/nn_tooltip.h"
#include "NeuroNet/Controls/nn_ui_pulse.h"
#include "Space/Cameras/space_camera.h"
#include "Space/space_scene_obj_draw.h"
#include "Interface/win3d_engine_submit.h"
#include "Interface/win3d_immediate.h"
#include "Interface/win3d_render.h"
#include "Interface/win3d_renderables.h"
#include "Interface/wincontrol_base.h"

#include "common_csys.h"
#include "DALib.h"
#include "readfile.h"
#include "render/IRenderPipeline.h"
#include "render/shading.h"
#include "x86math.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

// ---------------------------------------------------------------------------------------
// Manager state (Win3D.cpp .data / .bss)
// ---------------------------------------------------------------------------------------

namespace
{
    // FUN_0059e810's list: a count and a doubly linked chain of 0xc-byte nodes
    // { prev +0, next +4, payload +8 }.
    struct Win3DListNode
    {
        Win3DListNode* prev;
        Win3DListNode* next;
        void* payload;
    };

    struct Win3DList
    {
        int m_Count;            // +0
        Win3DListNode* m_Head; // +4
        Win3DListNode* m_Tail; // +8

        // FUN_0059e810 (thiscall, RET 4) -- append a node holding Payload.
        bool PushBack(void* payload);

        // The atexit bodies LAB_0059d480 / LAB_0059d4f0. The payloads are not touched.
        ~Win3DList()
        {
            Win3DListNode* node = m_Head;
            while (node != nullptr)
            {
                Win3DListNode* const next = node->next;
                operator delete(node);
                node = next;
            }
            m_Count = 0;
            m_Tail = nullptr;
            m_Head = nullptr;
        }
    };

    // DAT_0067dbe4 -- the registry, payload = Win3D*.
    Win3DList g_Registry = {0, nullptr, nullptr};
    // DAT_0067dbd8 -- nodes queued for removal, payload = registry node.
    Win3DList g_PendingRemove = {0, nullptr, nullptr};

    // DAT_0067dcdc keyboard focus, DAT_0067dce0 capture stack head (link at +0x38),
    // DAT_0067dcd8 object under the mouse.
    CWin3D* g_KeyFocus = nullptr;
    CWin3D* g_CaptureHead = nullptr;
    CWin3D* g_Hover = nullptr;

    // DAT_0067dbcc -- the mouse ray, seeded (0, 0, -1); written by the Win3D input handler
    // FUN_0059d140 case 2. A plain array: every caller of Win3DPick / Win3DPickWithin passes it,
    // and the compiled code only folds it into them (and into HitTestWidescreen) as an array.
    float g_MouseRay[3] = {0.0f, 0.0f, -1.0f};

    // DAT_0067dcd0 -- how many registry nodes the last Win3DUpdateAll walked.
    int g_UpdateNodeCount = 0;
    // DAT_0067dcf0 -- read by Win3DDrawAll (positive skips the whole draw). No writer exists in
    // the binary, so it stays zero.
    int g_DrawSuppressCount = 0;

    // FUN_0059e810 (thiscall on the list, RET 4). A null allocation still runs the tail with
    // node 0, as retail does.
    bool Win3DList::PushBack(void* payload)
    {
        Win3DListNode* node = static_cast<Win3DListNode*>(operator new(sizeof(Win3DListNode)));
        if (node != nullptr)
        {
            node->next = nullptr;
            node->prev = nullptr;
            node->payload = payload;
        }
        if (m_Tail != nullptr)
            m_Tail->next = node;
        else
            m_Head = node;
        node->prev = m_Tail;
        m_Tail = node;
        node->next = nullptr;
        m_Count = m_Count + 1;
        return true;
    }

    // FUN_0059e7d0 (thiscall on a LinkTree's child-head field, RET 4): unlink Child from the
    // sibling chain starting at *ChildHeadField. Silently returns when it is not there.
    void LinkTreeRemoveChild(CWin3D** childHeadField, CWin3D* child)
    {
        CWin3D* walk = *childHeadField;
        CWin3D* prev = nullptr;
        if (walk == nullptr)
            return;
        while (walk != child)
        {
            prev = walk;
            walk = walk->nextSibling;
            if (walk == nullptr)
                return;
        }
        if (prev != nullptr)
            prev->nextSibling = walk->nextSibling;
        else
            *childHeadField = walk->nextSibling;
    }

    // The unlink-and-free of one registry node, repeated inline four times in retail.
    void RegistryEraseNode(Win3DListNode* node)
    {
        Win3DListNode* const prev = node->prev;
        Win3DListNode* const next = node->next;
        node->payload = nullptr;
        operator delete(node);
        if (prev != nullptr)
            prev->next = next;
        else
            g_Registry.m_Head = next;
        if (next != nullptr)
            next->prev = prev;
        else
            g_Registry.m_Tail = prev;
        g_Registry.m_Count = g_Registry.m_Count - 1;
    }

    // Erase every registry node the pending list names, free the pending nodes, then clear the
    // pending list header (inlined twice in Win3DUpdateAll).
    void DrainPendingRemove()
    {
        for (Win3DListNode* pending = g_PendingRemove.m_Head; pending != nullptr;
             pending = pending->next)
        {
            Win3DListNode* const node = static_cast<Win3DListNode*>(pending->payload);
            if (node != nullptr)
                RegistryEraseNode(node);
        }
        Win3DListNode* pending = g_PendingRemove.m_Head;
        while (pending != nullptr)
        {
            Win3DListNode* const next = pending->next;
            operator delete(pending);
            pending = next;
        }
        g_PendingRemove.m_Count = 0;
        g_PendingRemove.m_Tail = nullptr;
        g_PendingRemove.m_Head = nullptr;
    }

    // The sorted draw used for roots and children: zero layer draws at once, the rest go into a
    // 0x400-entry stack array ordered by the unsigned layer, then by +0x68 with an ordered-less
    // compare, equal keys keeping insertion order.
    void InsertSorted(CWin3D** sorted, unsigned* count, CWin3D* object)
    {
        unsigned const layer = object->m_DrawLayer;
        unsigned const size = *count;
        if (size == 0 || layer > sorted[size - 1]->m_DrawLayer)
        {
            if (size >= 0x400)
                return;
            sorted[size] = object;
            *count = size + 1;
            return;
        }

        // Retail (FUN_0059e5c0 0059e656, FUN_0059e300 0059e479 `cmp edx,400h`) bounds only the
        // append above; this insertion has no capacity test and overruns the 0x400-entry stack
        // array. The port leaves the object out when the array is full, as the append does.
        if (size >= 0x400)
            return;
        unsigned insertAt = 0;
        while (insertAt < size)
        {
            CWin3D* const other = sorted[insertAt];
            if (layer < other->m_DrawLayer)
                break;
            if (layer == other->m_DrawLayer && object->m_Position.z < other->m_Position.z)
                break;
            insertAt = insertAt + 1;
        }
        if (size - insertAt != 0)
            memmove(&sorted[insertAt + 1], &sorted[insertAt], (size - insertAt) * sizeof(CWin3D*));
        sorted[insertAt] = object;
        *count = size + 1;
    }

    // Port-only (hud_widescreen.h): every draw, update, hit test and mouse call on an object
    // runs with the Win3D camera shifted for that object's HUD corner window (no-op for
    // everything else, and on a 4:3 surface). Retail makes the plain calls: Draw(), Update() or
    // UpdateInactive() by the active flag, HitTest(Ray), MouseEnter / MouseOver / MouseLeave
    // with the frame's mouse ray, MouseEvent, MouseWheelEvent.
    void DrawWidescreen(CWin3D* object)
    {
        WidescreenHUDShiftScope const scope(WidescreenHUDShiftPixelsFor(object), true);
        object->Draw();
    }

    void UpdateWidescreen(CWin3D* object)
    {
        WidescreenHUDShiftScope const scope(WidescreenHUDShiftPixelsFor(object), false);
        if ((object->m_Flags & WIN3D_ACTIVE) != 0)
            object->Update();
        else
            object->UpdateInactive();
    }

    // Ray is the frame's mouse ray; a shifted object is tested against the cursor's ray through
    // the shifted camera instead.
    bool HitTestWidescreen(CWin3D* object, Vector const* ray)
    {
        float const shift = WidescreenHUDShiftPixelsFor(object);
        if (shift == WidescreenHUDCurrentShift())
            return object->HitTest(ray);
        WidescreenHUDShiftScope const scope(shift, false);
        Vector shifted;
        return object->HitTest(Win3DGetMouseRay(&shifted));
    }

    enum class MouseCall
    {
        ENTER,
        OVER,
        LEAVE
    };

    void MouseCallWidescreen(CWin3D* object, MouseCall call)
    {
        WidescreenHUDShiftScope const scope(WidescreenHUDShiftPixelsFor(object), false);
        Vector ray;
        Win3DGetMouseRay(&ray);
        if (call == MouseCall::ENTER)
            object->MouseEnter(&ray);
        else if (call == MouseCall::OVER)
            object->MouseOver(&ray);
        else
            object->MouseLeave(&ray);
    }

    bool MouseEventWidescreen(CWin3D* object, Win3DMouseEvent const* event)
    {
        WidescreenHUDShiftScope const scope(WidescreenHUDShiftPixelsFor(object), false);
        return object->MouseEvent(event);
    }

    bool WheelWidescreen(CWin3D* object, int wheel)
    {
        WidescreenHUDShiftScope const scope(WidescreenHUDShiftPixelsFor(object), false);
        return object->MouseWheelEvent(wheel);
    }

    // Body shared by FUN_0059e5c0 and FUN_0059e6e0.
    void DrawChildrenSorted(CWin3D* parent)
    {
        CWin3D* sorted[0x400];
        unsigned count = 0;
        for (CWin3D* child = parent->childHead; child != nullptr; child = child->nextSibling)
        {
            if ((child->m_Flags & WIN3D_VISIBLE) == 0)
                continue;
            if (child->m_DrawLayer == 0)
            {
                DrawWidescreen(child);
                continue;
            }
            InsertSorted(sorted, &count, child);
        }
        for (unsigned index = 0; index < count; ++index)
            DrawWidescreen(sorted[index]);
    }

    char const* const g_Win3DSourceFile = "E:\\FL\\Scratch\\Source\\Client\\Interface\\Win3D.cpp";
}

int g_Win3DLiveCount = 0;

// DAT_0067dccc (win3d.h).
int g_ModalCaptureCount = 0;

// ---------------------------------------------------------------------------------------
// Win3D
// ---------------------------------------------------------------------------------------

CWin3D::CWin3D()
{
    // FUN_004b6790. Name[1..31], Pad6d and the upper flag bits are left as allocated.
    childHead = nullptr;
    nextSibling = nullptr;
    parent = nullptr;
    m_NameLength = 0;
    m_Name[0] = '\0';
    MatrixSetIdentity(m_Orientation);
    m_Position.z = 0.0f;
    m_Position.y = 0.0f;
    m_Position.x = 0.0f;
    m_ClassName = nullptr;
    m_DrawLayer = 0;
    m_CaptureNext = nullptr;
    m_HitPriority = 0;
    m_DrawSubLayer = 0;
    m_Flags = (unsigned char)((m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE | WIN3D_UNREGISTERED)) | WIN3D_PICKABLE);
    g_Win3DLiveCount = g_Win3DLiveCount + 1;
}

CWin3D::~CWin3D()
{
    // FUN_004b4fd0. Children are destroyed, not deleted.
    g_Win3DLiveCount = g_Win3DLiveCount - 1;
    m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    for (CWin3D* child = childHead; child != nullptr; child = child->nextSibling)
        child->Destroy();
    Win3DUnregister(this);
}

bool CWin3D::Slot1(unsigned /*A*/, unsigned /*B*/)
{
    // LAB_0043d8a0.
    return false;
}

CWinControl* CWin3D::AsWinControl()
{
    // FUN_004b5010.
    return nullptr;
}

bool CWin3D::IsDescendantOf(CWin3D* ancestor)
{
    // LAB_0043d8b0.
    CWin3D* const up = parent;
    if (up == ancestor)
        return true;
    if (up != nullptr)
        return up->IsDescendantOf(ancestor);
    return false;
}

bool CWin3D::HitTest(Vector const* /*Ray*/)
{
    // FUN_0053f330.
    return false;
}

void CWin3D::SetPosition(Vector const* newPosition)
{
    // LAB_004b5020.
    m_Position = *newPosition;
}

bool CWin3D::IsPositionInViewport(unsigned /*A*/)
{
    // LAB_0043d8e0.
    return true;
}

void CWin3D::SetOrientation(Matrix const* newOrientation)
{
    // FUN_004b5040.
    m_Orientation = *newOrientation;
}

void CWin3D::SetTransform(Transform const* newXform)
{
    // LAB_00595f70: both virtual calls.
    SetOrientation(&newXform->rotation);
    SetPosition(&newXform->translation);
}

bool CWin3D::Create(CWin3D* newParent, void* /*Data*/)
{
    // FUN_004b5060 (RET 8).
    Win3DReparent(this, newParent);
    Win3DRegister(this);
    m_Flags = (unsigned char)((m_Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    return true;
}

void CWin3D::Destroy()
{
    // FUN_004b5090.
    m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    for (CWin3D* child = childHead; child != nullptr; child = child->nextSibling)
        child->Destroy();
    Win3DUnregister(this);
}

void CWin3D::Update()
{
    // FUN_005a17b0: the next sibling is read before each call.
    CWin3D* child = childHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->nextSibling;
        UpdateWidescreen(child);
        child = next;
    }
}

void CWin3D::UpdateInactive()
{
    // LAB_004682f0: the next sibling is read after each call.
    for (CWin3D* child = childHead; child != nullptr; child = child->nextSibling)
    {
        if ((child->m_Flags & WIN3D_ACTIVE) != 0)
            continue;

        UpdateWidescreen(child);
    }
}

void CWin3D::Draw()
{
    // FUN_0059e5c0.
    DrawChildren();
}

void CWin3D::MouseOver(Vector const* /*Ray*/)
{
    // FUN_0053e4a0.
}

void CWin3D::MouseEnter(Vector const* /*Ray*/)
{
    // FUN_0053e4a0.
}

void CWin3D::MouseLeave(Vector const* /*Ray*/)
{
    // FUN_0053e4a0.
}

void CWin3D::Slot17()
{
    // FUN_00401e90.
}

bool CWin3D::MouseWheelEvent(int /*Value*/)
{
    // FUN_0053f330.
    return false;
}

bool CWin3D::MouseEvent(Win3DMouseEvent const* event)
{
    // LAB_004b50c0.
    CWin3D* const up = parent;
    if (up != nullptr)
        return up->MouseEvent(event);
    return false;
}

bool CWin3D::KeyEvent(unsigned /*Key*/, unsigned char* /*Modifiers*/)
{
    // LAB_0043d8a0.
    return false;
}

bool CWin3D::Slot21(unsigned /*A*/, unsigned /*B*/, unsigned /*C*/, unsigned /*D*/)
{
    // LAB_0043d8f0.
    return false;
}

bool CWin3D::CharEvent(unsigned /*A*/, unsigned /*B*/)
{
    // LAB_0043d8a0.
    return false;
}

bool CWin3D::ProcessMessage(unsigned /*Msg*/, unsigned /*A*/, unsigned /*B*/)
{
    // LAB_004b50e0.
    return false;
}

void CWin3D::Slot24(unsigned a)
{
    // LAB_0043d900.
    for (CWin3D* child = childHead; child != nullptr; child = child->nextSibling)
        child->Slot24(a);
}

float CWin3D::Slot25()
{
    // LAB_0043d930.
    return 1.0f;
}

float CWin3D::Slot26()
{
    // LAB_0043d930 (the same body).
    return 1.0f;
}

int CWin3D::GetHitPriority()
{
    // FUN_0043d940.
    return m_HitPriority;
}

void CWin3D::SetName(char const* newName)
{
    // Inlined in WinFactoryCreate.
    if (newName == nullptr)
    {
        m_NameLength = 0;
        m_Name[0] = '\0';
        return;
    }
    unsigned length = (unsigned)strlen(newName);
    if (length >= 0x20)
        length = 0x1f;
    memcpy(m_Name, newName, length);
    m_Name[length] = '\0';
    m_NameLength = length;
}

// ---------------------------------------------------------------------------------------
// Manager
// ---------------------------------------------------------------------------------------

void Win3DSetKeyFocus(CWin3D* focus)
{
    // FUN_0059d8c0.
    g_KeyFocus = focus;
}

void Win3DPushCapture(CWin3D* object)
{
    // FUN_0059d8d0. A non-zero +0x38 means the object may already be on the stack: it is moved
    // to the head. A zero +0x38 means it is the tail or absent -- either way it is pushed
    // without a search. Retail: pushing the tail (or the only entry) again makes the stack
    // cyclic; that acts as a counted push (the first removal pops one occurrence). A walk
    // loops forever only for an unhandled button event or a removal of a window outside the
    // cycle.
    CWin3D* const oldNext = object->m_CaptureNext;
    if (oldNext == nullptr)
    {
        object->m_CaptureNext = g_CaptureHead;
        g_CaptureHead = object;
        return;
    }

    CWin3D* const head = g_CaptureHead;
    CWin3D* walk = head;
    CWin3D* prev = nullptr;
    while (walk != nullptr)
    {
        if (walk == object)
        {
            if (prev != nullptr)
            {
                prev->m_CaptureNext = oldNext;
                object->m_CaptureNext = nullptr;
                object->m_CaptureNext = g_CaptureHead;
                g_CaptureHead = object;
                return;
            }
            g_CaptureHead = oldNext;
            object->m_CaptureNext = nullptr;
            object->m_CaptureNext = g_CaptureHead;
            g_CaptureHead = object;
            return;
        }
        prev = walk;
        walk = walk->m_CaptureNext;
    }
    object->m_CaptureNext = head;
    g_CaptureHead = object;
}

void Win3DRemoveCapture(CWin3D* object)
{
    // FUN_0059d960.
    CWin3D* walk = g_CaptureHead;
    CWin3D* prev = nullptr;
    while (walk != nullptr)
    {
        if (walk == object)
        {
            if (prev != nullptr)
            {
                prev->m_CaptureNext = object->m_CaptureNext;
                object->m_CaptureNext = nullptr;
                return;
            }
            g_CaptureHead = object->m_CaptureNext;
            object->m_CaptureNext = nullptr;
            return;
        }
        prev = walk;
        walk = walk->m_CaptureNext;
    }
}

CWin3D* Win3DGetCapture()
{
    // FUN_0059d9b0.
    return g_CaptureHead;
}

CWin3D* Win3DFindByClassName(char const* className)
{
    // FUN_0059d9c0: nodes with a null payload or a null +0x10 are skipped.
    for (Win3DListNode* node = g_Registry.m_Head; node != nullptr; node = node->next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->payload);
        if (object == nullptr || object->m_ClassName == nullptr)
            continue;
        if (_stricmp(object->m_ClassName, className) == 0)
            return object;
    }
    return nullptr;
}

CWin3D* Win3DFindByName(char const* name)
{
    // FUN_0059da10.
    for (Win3DListNode* node = g_Registry.m_Head; node != nullptr; node = node->next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->payload);
        if (object == nullptr)
            continue;
        if (_stricmp(object->m_Name, name) == 0)
            return object;
    }
    return nullptr;
}

CWin3D* Win3DGetFirstRegistered()
{
    // FUN_0059da50.
    if (g_Registry.m_Head != nullptr)
        return static_cast<CWin3D*>(g_Registry.m_Head->payload);
    return nullptr;
}

Vector* Win3DGetMouseRay(Vector* out)
{
    // FUN_0059da70.
    // Port-only: inside a shifted HUD window the ray comes through the shifted camera.
    if (WidescreenHUDCurrentShift() != 0.0f)
    {
        WidescreenHUDCursorRay(out);
        return out;
    }
    *out = {g_MouseRay[0], g_MouseRay[1], g_MouseRay[2]};
    return out;
}

CSpaceCamera* Win3DGetCamera()
{
    // FUN_0059da60 (g_Win3DSceneCamera, win3d_engine_submit.cpp).
    return GetWin3DSceneCamera();
}

void Win3DSetViewportSize(int width, int height)
{
    // FUN_0059dcc0 (cdecl). The second argument of 1 is dead in the callee.
    int viewRect[4];
    viewRect[0] = 0;
    viewRect[1] = 0;
    viewRect[2] = width - 1;
    viewRect[3] = height - 1;
    Win3DGetCamera()->SetViewportEx(viewRect, 1);
}

CWin3D* Win3DGetHover()
{
    // FUN_0059daa0.
    return g_Hover;
}

void Win3DRegister(CWin3D* object)
{
    // FUN_0059dbf0.
    g_Registry.PushBack(object);
}

bool Win3DUnregister(CWin3D* object)
{
    // FUN_0059dc00.
    if ((object->m_Flags & WIN3D_UNREGISTERED) != 0)
        return true;
    object->m_Flags = (unsigned char)(object->m_Flags | WIN3D_UNREGISTERED);
    if (g_KeyFocus == object)
        g_KeyFocus = nullptr;
    // Retail: the whole capture stack is dropped, not just its head popped.
    if (g_CaptureHead == object)
        g_CaptureHead = nullptr;
    if (g_Hover == object)
        g_Hover = nullptr;

    Win3DListNode* node = g_Registry.m_Head;
    while (node != nullptr && node->payload != object)
        node = node->next;
    if (node == nullptr || node->payload == nullptr)
        return false;

    CWin3D* const up = object->parent;
    if (up != nullptr)
    {
        LinkTreeRemoveChild(&up->childHead, object);
        object->parent = nullptr;
    }
    g_PendingRemove.PushBack(node);
    node->payload = nullptr;
    return true;
}

void Win3DReparent(CWin3D* child, CWin3D* newParent)
{
    // FUN_0059dd00 (cdecl).
    if (child == nullptr)
        return;
    CWin3D* const oldParent = child->parent;
    if (oldParent == newParent)
        return;
    if (oldParent != nullptr)
        LinkTreeRemoveChild(&oldParent->childHead, child);
    child->parent = newParent;
    if (newParent == nullptr)
        return;
    CWin3D* tail = newParent->childHead;
    if (tail == nullptr)
    {
        child->nextSibling = nullptr;
        newParent->childHead = child;
        return;
    }
    while (tail->nextSibling != nullptr)
        tail = tail->nextSibling;
    tail->nextSibling = child;
    child->nextSibling = nullptr;
}

bool Win3DDispatchKey(HUDCmdRecord const* record)
{
    // FUN_0059dfd0 (cdecl). Retail builds the modifier byte in the argument's own stack slot
    // (0059DFD3 `mov al,[esp+10h]; and al,0E0h`), so its bits 5..7 are the low byte of the
    // Record pointer; the port starts from zero. Only bits 0..4 are defined.
    unsigned char modifiers = 0;
    unsigned char const keyDown = record->keyDown;
    modifiers = (unsigned char)(modifiers | ((keyDown & 1) << 1));
    if (keyDown == 0)
        modifiers = (unsigned char)(modifiers | WIN3D_KEY_RELEASED);
    unsigned const shift = record->modifiers;
    if ((shift & 0x03) != 0)
        modifiers = (unsigned char)(modifiers | WIN3D_KEY_SHIFT);
    if ((shift & 0x0c) != 0)
        modifiers = (unsigned char)(modifiers | WIN3D_KEY_CONTROL);
    if ((shift & 0x30) != 0)
        modifiers = (unsigned char)(modifiers | WIN3D_KEY_ALT);
    unsigned const key = record->key;

    // The focus object alone gets the key, and its answer is returned.
    if (g_KeyFocus != nullptr)
        return g_KeyFocus->KeyEvent(key, &modifiers);

    // Otherwise every registered object in order until one takes it.
    bool handled = false;
    for (Win3DListNode* node = g_Registry.m_Head; node != nullptr; node = node->next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->payload);
        if (object == nullptr)
            continue;
        handled = object->KeyEvent(key, &modifiers) || handled;
        if (handled)
            break;
    }
    return handled;
}

CWin3D* Win3DPick(Vector const* ray)
{
    // FUN_0059dd80.
    CWin3D* best = nullptr;
    int bestDepth = -1;
    for (Win3DListNode* node = g_Registry.m_Head; node != nullptr; node = node->next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->payload);
        if (object == nullptr)
            continue;
        unsigned char const objectFlags = object->m_Flags;
        if ((objectFlags & WIN3D_ACTIVE) == 0 || (objectFlags & WIN3D_VISIBLE) == 0 ||
            (objectFlags & WIN3D_PICKABLE) == 0)
            continue;

        // Every ancestor (and the object itself) must be visible.
        bool visibleChain = true;
        for (CWin3D* walk = object; walk != nullptr; walk = walk->parent)
        {
            if ((walk->m_Flags & WIN3D_VISIBLE) == 0)
            {
                visibleChain = false;
                break;
            }
        }
        if (!visibleChain)
            continue;

        int depth = object->GetHitPriority();
        if (depth == 0)
        {
            for (CWin3D* walk = object; walk != nullptr; walk = walk->parent)
                depth = depth + 1;
        }
        if (depth > bestDepth)
        {
            if (HitTestWidescreen(object, ray))
            {
                best = object;
                bestDepth = depth;
            }
            continue;
        }
        if (depth != bestDepth)
            continue;
        // Only a strictly greater +0x68 competes (unordered does not).
        if (!(object->m_Position.z > best->m_Position.z))
            continue;
        if (HitTestWidescreen(object, ray))
        {
            best = object;
            bestDepth = depth;
        }
    }
    return best;
}

CWin3D* Win3DPickWithin(CWin3D* capture, Vector const* ray)
{
    // FUN_0059de50 (cdecl). Unlike Win3DPick the ancestor-visibility walk runs only after the
    // depth comparison, and only on the "deeper" branch.
    CWin3D* best = nullptr;
    int bestDepth = -1;
    for (Win3DListNode* node = g_Registry.m_Head; node != nullptr; node = node->next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->payload);
        if (object == nullptr)
            continue;
        unsigned char const objectFlags = object->m_Flags;
        if ((objectFlags & WIN3D_ACTIVE) == 0 || (objectFlags & WIN3D_VISIBLE) == 0 ||
            (objectFlags & WIN3D_PICKABLE) == 0)
            continue;
        if (!object->IsDescendantOf(capture) && object != capture)
            continue;

        int depth = object->GetHitPriority();
        if (depth == 0)
        {
            for (CWin3D* walk = object; walk != nullptr; walk = walk->parent)
                depth = depth + 1;
        }
        if (depth > bestDepth)
        {
            bool visibleChain = true;
            for (CWin3D* walk = object; walk != nullptr; walk = walk->parent)
            {
                if ((walk->m_Flags & WIN3D_VISIBLE) == 0)
                {
                    visibleChain = false;
                    break;
                }
            }
            if (!visibleChain)
                continue;
            if (HitTestWidescreen(object, ray))
            {
                best = object;
                bestDepth = depth;
            }
            continue;
        }
        if (depth != bestDepth)
            continue;
        if (!(object->m_Position.z > best->m_Position.z))
            continue;
        if (HitTestWidescreen(object, ray))
        {
            best = object;
            bestDepth = depth;
        }
    }
    return best;
}

bool Win3DBroadcast(unsigned msg, unsigned a, unsigned b)
{
    // FUN_0059df40.
    bool handled = false;
    for (Win3DListNode* node = g_Registry.m_Head; node != nullptr; node = node->next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->payload);
        if (object == nullptr)
            continue;
        handled = handled || object->ProcessMessage(msg, a, b);
        if (handled)
            break;
    }
    return handled;
}

void Win3DSetHover(CWin3D* object)
{
    // FUN_0059df80. Leave/enter only on a change; slot 14 runs on every call with a
    // non-null Object.
    if (g_Hover != object)
    {
        if (g_Hover != nullptr)
            MouseCallWidescreen(g_Hover, MouseCall::LEAVE);
        g_Hover = object;
        if (object != nullptr)
            MouseCallWidescreen(object, MouseCall::ENTER);
    }
    if (object != nullptr)
        MouseCallWidescreen(object, MouseCall::OVER);
}

void Win3DUpdateAll(double deltaSeconds)
{
    // FUN_0059e080 (cdecl, double dt).
    // Port-only (hud_widescreen.h): a modal loop opened from a shifted MouseEvent re-enters here
    // with the outer shift still on the camera; reset to the unshifted baseline for this frame.
    WidescreenHUDShiftScope const baseScope(0.0f, false);
    NNUIPulseAdvance(deltaSeconds);
    NNToolTipTickGlobal(deltaSeconds);
    NNRolloverTickGlobal(deltaSeconds);

    // Picking only while the software cursor is drawn.
    CWin3D* picked = nullptr;
    if (GetClientMouseCursorDrawFlag() != 0)
    {
        if (g_CaptureHead == nullptr)
        {
            picked = Win3DPick(reinterpret_cast<Vector const*>(g_MouseRay));
        }
        else
        {
            picked = Win3DPickWithin(g_CaptureHead, reinterpret_cast<Vector const*>(g_MouseRay));
            if (picked == nullptr)
                picked = g_CaptureHead;
        }
    }

    // Win3DSetHover inlined, but MouseOver runs only on a change.
    if (g_Hover != picked)
    {
        if (g_Hover != nullptr)
            MouseCallWidescreen(g_Hover, MouseCall::LEAVE);
        g_Hover = picked;
        if (picked != nullptr)
        {
            MouseCallWidescreen(picked, MouseCall::ENTER);
            MouseCallWidescreen(picked, MouseCall::OVER);
        }
    }

    g_UpdateNodeCount = 0;
    if (g_ModalCaptureCount != 0)
    {
        // The first registered WinControl holding the mouse gets the only update of the frame,
        // then the pending list is drained.
        for (Win3DListNode* node = g_Registry.m_Head; node != nullptr; node = node->next)
        {
            CWin3D* const object = static_cast<CWin3D*>(node->payload);
            if (object == nullptr)
                continue;
            CWinControl* const control = object->AsWinControl();
            if (control == nullptr || control->m_Captured == 0)
                continue;
            UpdateWidescreen(object);
            DrainPendingRemove();
            return;
        }
    }

    // Every registered root, counting every node walked.
    for (Win3DListNode* node = g_Registry.m_Head; node != nullptr; node = node->next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->payload);
        if (object != nullptr && object->parent == nullptr)
        {
            UpdateWidescreen(object);
        }
        g_UpdateNodeCount = g_UpdateNodeCount + 1;
    }
    DrainPendingRemove();
}

void Win3DBeginDraw()
{
    // FUN_0059e500.
    Win3DDisable(WIN3D_LIGHTING_CAP);
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_FOG);
    ICamera* const camera = AsCamera(Win3DGetCamera());
    Win3DSetViewport(camera, g_Win3DSourceFile, 0x487);
    Win3DApplyCamera(camera);
    DALib::g_MaterialBatcher->SetBinOrder(1, -1);
    EngineLightClearRegisteredList();
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    pipe->SetRenderState(D3DRS_AMBIENT, -1);
    pipe->SetRenderState(D3DRS_DITHERENABLE, 0);
}

void Win3DEndDraw()
{
    // FUN_0059e5a0.
    DALib::g_MaterialBatcher->SetBinOrder(1, 1);
}

void Win3DDrawAll()
{
    // FUN_0059e300.
    if (g_DrawSuppressCount > 0)
        return;

    // Port-only (hud_widescreen.h): reset any outer widescreen shift when re-entered from a modal loop.
    WidescreenHUDShiftScope const baseScope(0.0f, false);

    Win3DBeginDraw();          // inlined in retail
    Win3DImmedBatchReset();
    ButtonMontageEnsure();

    CWin3D* sorted[0x400];
    unsigned count = 0;
    for (Win3DListNode* node = g_Registry.m_Head; node != nullptr; node = node->next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->payload);
        if (object == nullptr || object->parent != nullptr)
            continue;
        if ((object->m_Flags & WIN3D_VISIBLE) == 0)
            continue;
        if (object->m_DrawLayer == 0)
        {
            DrawWidescreen(object);
            continue;
        }
        InsertSorted(sorted, &count, object);
    }

    for (int subLayer = 0; subLayer < 8; ++subLayer)
    {
        for (unsigned index = 0; index < count; ++index)
        {
            if (sorted[index]->m_DrawSubLayer == subLayer)
                DrawWidescreen(sorted[index]);
        }
    }

    ButtonMontageFlushBatch();
    Win3DImmedBatchFlushAll();
    UIOverlayPrepPipeline();
    IMEFocusDrawPass();
    MouseFrameUpdate();
    DALib::g_MaterialBatcher->SetBinOrder(1, 1);
}

void CWin3D::DrawChildren()
{
    // FUN_0059e5c0.
    DrawChildrenSorted(this);
}

void Win3DDrawChildrenOf(CWin3D* parent)
{
    // FUN_0059e6e0.
    DrawChildrenSorted(parent);
}

void Win3DDeleteTree(CWin3D* root)
{
    // FUN_0043d2a0 (cdecl). The next sibling is read before the child's subtree goes.
    if (root == nullptr)
        return;
    CWin3D* child = root->childHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->nextSibling;
        Win3DDeleteTree(child);
        child = next;
    }
    root->Destroy();
    delete root;
}

bool Win3DAnyCaptured()
{
    // FUN_0059e6a0.
    for (Win3DListNode* node = g_Registry.m_Head; node != nullptr; node = node->next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->payload);
        if (object == nullptr)
            continue;
        CWinControl* const control = object->AsWinControl();
        if (control != nullptr && control->m_Captured != 0)
            return true;
    }
    return false;
}

// DAT_0067dbc8 -- the material-cache entry of interface\interface.generic.vms.
Archetype::CliMaterialEntry* g_InterfaceGenericMaterial = nullptr;

void Win3DStartupManager(int width, int height)
{
    // FUN_0059d5a0 (cdecl), with the options object's size (DAT_00679bc8 / DAT_00679bcc).
    CSpaceCamera* const winCamera = Win3DGetCamera();

    int viewRect[4];
    viewRect[0] = 0;
    viewRect[1] = 0;
    viewRect[2] = width - 1;
    viewRect[3] = height - 1;
    winCamera->SetViewport(viewRect);
    winCamera->SetNearFar(0.1f, 1000.0f);
    winCamera->SetHalfFovX(27.216f);
    // mouse.ini shapes and cursors.
    MouseInitCursors();
    Win3DImmedBatchCreateAll();

    // A "FileSystem" for interface\interface.generic.vms under DALib::g_Data, the description
    // filled like every other client call site.
    FileSystemAggDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.size = 0x34;
    desc.componentName = "FileSystem";
    desc.dataPath = "interface\\interface.generic.vms";
    desc.access = GENERIC_READ;
    desc.shareMode = FILE_SHARE_READ;
    desc.creation = OPEN_EXISTING;
    desc.flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    desc.findHandle = 0xffffffff;
    IFileSystem* fsOut = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_Data)->CreateInstance(reinterpret_cast<Aggdesc*>(&desc),
                                                               reinterpret_cast<void**>(&fsOut)) >= 0)
    {
        g_InterfaceGenericMaterial = Archetype::ResolveMaterialEntryFromFs(
            fsOut, desc.dataPath, true, 0xffffffff);
    }
    // Released whenever the out pointer is non-null, whatever the create returned.
    if (fsOut != nullptr)
        fsOut->Release();
}

void Win3DShutdownManager()
{
    // FUN_0059d6d0.
    g_KeyFocus = nullptr;
    g_CaptureHead = nullptr;

    // Erase whatever is already pending.
    for (Win3DListNode* pending = g_PendingRemove.m_Head; pending != nullptr;
         pending = pending->next)
    {
        Win3DListNode* const node = static_cast<Win3DListNode*>(pending->payload);
        if (node != nullptr)
            RegistryEraseNode(node);
    }
    Win3DListNode* pending = g_PendingRemove.m_Head;
    while (pending != nullptr)
    {
        Win3DListNode* const next = pending->next;
        operator delete(pending);
        pending = next;
    }
    g_PendingRemove.m_Count = 0;
    g_PendingRemove.m_Tail = nullptr;
    g_PendingRemove.m_Head = nullptr;

    // Win3DUnregister inlined on every registered object (the next node is read first).
    Win3DListNode* node = g_Registry.m_Head;
    while (node != nullptr)
    {
        Win3DListNode* const next = node->next;
        CWin3D* const object = static_cast<CWin3D*>(node->payload);
        if (object != nullptr && (object->m_Flags & WIN3D_UNREGISTERED) == 0)
        {
            object->m_Flags = (unsigned char)(object->m_Flags | WIN3D_UNREGISTERED);
            if (g_KeyFocus == object)
                g_KeyFocus = nullptr;
            if (g_CaptureHead == object)
                g_CaptureHead = nullptr;
            if (g_Hover == object)
                g_Hover = nullptr;
            Win3DListNode* found = g_Registry.m_Head;
            while (found != nullptr && found->payload != object)
                found = found->next;
            if (found != nullptr && found->payload != nullptr)
            {
                CWin3D* const up = object->parent;
                if (up != nullptr)
                {
                    LinkTreeRemoveChild(&up->childHead, object);
                    object->parent = nullptr;
                }
                g_PendingRemove.PushBack(found);
                found->payload = nullptr;
            }
        }
        node = next;
    }

    // Erase the pending registry nodes, then free the pending list itself.
    for (Win3DListNode* drain = g_PendingRemove.m_Head; drain != nullptr; drain = drain->next)
    {
        Win3DListNode* const erase = static_cast<Win3DListNode*>(drain->payload);
        if (erase != nullptr)
            RegistryEraseNode(erase);
    }
    Win3DListNode* free = g_PendingRemove.m_Head;
    while (free != nullptr)
    {
        Win3DListNode* const next = free->next;
        operator delete(free);
        free = next;
    }
    g_PendingRemove.m_Count = 0;
    g_PendingRemove.m_Tail = nullptr;
    g_PendingRemove.m_Head = nullptr;

    // Free whatever registry nodes remain and clear the header.
    Win3DListNode* rest = g_Registry.m_Head;
    while (rest != nullptr)
    {
        Win3DListNode* const next = rest->next;
        operator delete(rest);
        rest = next;
    }
    g_Registry.m_Count = 0;
    g_Registry.m_Tail = nullptr;
    g_Registry.m_Head = nullptr;

    // The model cache DAT_0067dcf4.
    Win3DModelCacheClear();

    // Retail's tail jump to the camera's empty LAB_00401e90 does nothing.
    Archetype::ReleaseMaterialEntrySlot(&g_InterfaceGenericMaterial);
    MouseShutdown();
    Win3DImmedBatchDestroyAll();
}

// ---------------------------------------------------------------------------------------
// Input router DAT_0067dbf0
// ---------------------------------------------------------------------------------------

namespace
{
    // DAT_006679d8 -- FUN_00423b90's lazily acquired 3DMathEngine.
    CI3DMathEngine* g_TransformMathEngine = nullptr;

    // FUN_00423b90
    void TransformByMatrix(Vector& out, Matrix const& mat, Vector const& source)
    {
        if (g_TransformMathEngine == nullptr)
            g_TransformMathEngine = Acquire3DMathEngine();
        Vector result;
        g_TransformMathEngine->TransformMatrix(result, mat, source);
        out = result;
    }

    // FUN_0041a390 (thiscall on the vector): scale by 1 / |v|. There is no zero test: a zero
    // vector divides by zero exactly as retail does.
    void NormalizeInPlace(Vector& v)
    {
        double const x = v.x;
        double const y = v.y;
        double const z = v.z;
        double const inv = 1.0 / sqrt(x * x + y * y + z * z);
        v.x = (float)(inv * v.x);
        v.y = (float)(inv * v.y);
        v.z = (float)(inv * v.z);
    }

    // The handler object at DAT_0067dbf0 (vftable 0x005e5dcc, one slot: the CHUDCmdHandler
    // shape the event dispatch calls through).
    class CWin3DInputHandler : public CEventHandler
    {
    public:
        CWin3DInputHandler();
        ~CWin3DInputHandler();

        // FUN_0059d140 (thiscall, RET 4).
        bool OnEvent(unsigned msgID) override;

    };

    CWin3DInputHandler::CWin3DInputHandler()
    {
        // FUN_0059d080: the twelve ids registered in this order.
        static unsigned const IDS[12] = {USER_MOVE,    USER_WHEEL,   USER_BUTTON0, USER_BUTTON1,
                                          USER_BUTTON2, USER_BUTTON3, USER_BUTTON4, USER_BUTTON5,
                                          USER_BUTTON6, USER_BUTTON7, USER_KEY,     USER_CHAR};
        for (unsigned index = 0; index < 12; ++index)
            RegisterEvent(IDS[index]);
    }

    CWin3DInputHandler::~CWin3DInputHandler()
    {
        // FUN_0059d410. The CEventHandler base dtor repeats the erase, which finds nothing left.
        UnregisterAllEvents();
    }

    bool CWin3DInputHandler::OnEvent(unsigned msgID)
    {
        // FUN_0059d140. Ids outside 1..13, and 3, are not handled.
        if (msgID - 1 > 12 || msgID == USER_BUTTON)
            return false;

        // Port-only (hud_widescreen.h): a modal pump opened from a shifted MouseEvent re-enters
        // here with the outer shift still on the camera; keep g_MouseRay and picking unshifted.
        WidescreenHUDShiftScope const baseScope(0.0f, false);

        if (msgID == USER_KEY)
        {
            return Win3DDispatchKey(HUDCommandRecord());
        }

        if (msgID == USER_CHAR)
        {
            // CharEvent to the focus object and its answer returned; without a focus, to every
            // registered object until one returns true.
            unsigned const b = HUDCommandRecord()->arg14;
            unsigned const a = HUDCommandRecord()->arg10;
            if (g_KeyFocus != nullptr)
                return g_KeyFocus->CharEvent(a, b);
            bool handled = false;
            for (Win3DListNode* node = g_Registry.m_Head; node != nullptr; node = node->next)
            {
                CWin3D* const object = static_cast<CWin3D*>(node->payload);
                if (object == nullptr)
                    continue;
                handled = object->CharEvent(a, b) || handled;
                if (handled)
                    break;
            }
            return handled;
        }

        if (msgID == USER_WHEEL)
        {
            // The wheel (DAT_0061684c): the capture head alone, otherwise the picked object.
            if (g_CaptureHead != nullptr)
                return WheelWidescreen(g_CaptureHead, GetClientMouseWheel());
            CWin3D* const picked = Win3DPick(reinterpret_cast<Vector const*>(g_MouseRay));
            if (picked == nullptr)
                return false;
            return WheelWidescreen(picked, GetClientMouseWheel());
        }

        if (msgID == USER_MOVE)
        {
            // Mouse move: the cursor pixel (DAT_00616840 / DAT_00616844) to the Win3D camera's
            // near plane, into world space through a copy of the camera's orientation, and
            // normalised into the stored ray.
            int cursorX = 0;
            int cursorY = 0;
            GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
            CSpaceCamera* const cam = Win3DGetCamera();
            Vector local;
            cam->ScreenToNearPlane(local, (float)cursorX, (float)cursorY);
            Matrix orientation;
            orientation = cam->m_World;
            Vector world;
            TransformByMatrix(world, orientation, local);
            NormalizeInPlace(world);
            g_MouseRay[0] = world.x;
            g_MouseRay[1] = world.y;
            g_MouseRay[2] = world.z;

            // With a capture, the pick inside it, falling back to the capture head itself;
            // without one, the global pick. Consumed when there is a hover object.
            CWin3D* picked = nullptr;
            if (g_CaptureHead == nullptr)
            {
                picked = Win3DPick(reinterpret_cast<Vector const*>(g_MouseRay));
            }
            else
            {
                picked = Win3DPickWithin(g_CaptureHead, reinterpret_cast<Vector const*>(g_MouseRay));
                if (picked == nullptr)
                    picked = g_CaptureHead;
            }
            Win3DSetHover(picked);
            return picked != nullptr;
        }

        // Mouse buttons 6..13. The "else 0" arm is unreachable from these ids.
        Win3DMouseEvent event;
        unsigned const buttonIndex = msgID - 6;
        if (buttonIndex < 8)
            event.button = -1 - (int)buttonIndex;
        else
            event.button = 0;
        unsigned char const doubleClick = HUDCommandRecord()->doubleClick;
        if (HUDCommandRecord()->keyDown != 0)
            event.action = WIN3D_MOUSE_PRESS + (doubleClick != 0 ? 1 : 0);
        else
            event.action = WIN3D_MOUSE_RELEASE;

        // Walk the capture chain. For each capture object the pick inside it gets the event
        // first; the capture object itself gets it when the pick missed or
        // declined, unless the pick WAS the capture object. The walk stops once handled.
        bool handled = false;
        CWin3D* capture = g_CaptureHead;
        if (capture != nullptr)
        {
            do
            {
                if (handled)
                    return handled;
                CWin3D* const next = capture->m_CaptureNext;
                CWin3D* const hit = Win3DPickWithin(capture, reinterpret_cast<Vector const*>(g_MouseRay));
                if (hit != nullptr)
                    handled = MouseEventWidescreen(hit, &event);
                if (!handled && hit != capture)
                    handled = MouseEventWidescreen(capture, &event);
                capture = next;
            } while (capture != nullptr);
            if (handled)
                return handled;
        }

        // Nothing in the capture chain took it; the global pick gets it.
        CWin3D* const picked = Win3DPick(reinterpret_cast<Vector const*>(g_MouseRay));
        if (picked == nullptr)
            return handled;
        return MouseEventWidescreen(picked, &event);
    }

    // DAT_0067dbf0 (static init LAB_0059d060).
    CWin3DInputHandler g_Win3DInputHandler;
}

void Win3DTransformByMatrix(Vector& out, Matrix const& mat, Vector const& source)
{
    // FUN_00423b90
    TransformByMatrix(out, mat, source);
}

CI3DMathEngine* Win3DTransformMathEngine()
{
    if (g_TransformMathEngine == nullptr)
        g_TransformMathEngine = Acquire3DMathEngine();
    return g_TransformMathEngine;
}

void CSpaceCamera::ScreenToNearPlane(Vector& out, float screenX, float screenY) const
{
    // FUN_004bdd40 (thiscall on the camera). Each product is rounded to float.
    double const nearValue = (double)m_ZNear;
    out.x = (float)(((double)screenX - m_ScreenCenterX) * (nearValue / m_XScale));
    out.y = (float)(((double)screenY - m_ScreenCenterY) * (nearValue / m_YScale));
    out.z = (float)(-nearValue);
}
