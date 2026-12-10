// CWin3D, the root of the client GUI, and its manager: the object tree, mouse capture and
// hover, name lookup, the per-frame update and draw passes, and shutdown. Declared in Win3D.h.
//
// Retail: freelancer.exe, Client\Interface\Win3D.cpp.

#include "Win3D.h"

#include "Common/CliArch.h"
#include "Common/Graphics/MeshHolder.h"
#include "Common/Graphics/EngineLight.h"
#include "ClientIMEFocus.h"
#include "EventHandler.h"
#include "Space/HUD/WidescreenHUDShiftScope.h"
#include "Common/Mouse.h"
#include "Interface/Controls/ButtonMontage.h"
#include "Interface/Controls/NNRolloverControl.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "Win3DEngineSubmit.h"
#include "Common/Graphics/OpenGL.h"
#include "Win3DRenderables.h"
#include "WinControl.h"

#include "Common/Csys.h"
#include "DALib/DALib.h"
#include "ReadFile/ReadFile.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "X86Math/X86Math.h"
#include "Math/VectorX87.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

// ---------------------------------------------------------------------------------------
// Manager state
// ---------------------------------------------------------------------------------------

// Types and helpers local to this file.
namespace
{
    // The manager's list: a count and a doubly linked chain of nodes.
    struct Win3DListNode
    {
        Win3DListNode* Prev;
        Win3DListNode* Next;
        void* Payload;
    };

    struct Win3DList
    {
        int Count;
        Win3DListNode* Head;
        Win3DListNode* Tail;

        // Append a node holding payload.
        bool PushBack(void* payload);

        // Run at exit. The payloads are not touched.
        ~Win3DList()
        {
            Win3DListNode* node = Head;
            while (node != nullptr)
            {
                Win3DListNode* const next = node->Next;
                operator delete(node);
                node = next;
            }
            Count = 0;
            Tail = nullptr;
            Head = nullptr;
        }
    };

    // The registry, payload = CWin3D*.
    Win3DList g_Registry = {0, nullptr, nullptr};
    // Nodes queued for removal, payload = registry node.
    Win3DList g_PendingRemove = {0, nullptr, nullptr};

    // Keyboard focus, capture stack head (linked through CaptureNext), object under the mouse.
    CWin3D* g_KeyFocus = nullptr;
    CWin3D* g_CaptureHead = nullptr;
    CWin3D* g_Hover = nullptr;

    // The mouse ray, seeded (0, 0, -1); written by the Win3D input handler on USER_MOVE.
    Vector g_MouseRay = {0.0f, 0.0f, -1.0f};

    // How many registry nodes the last Win3DUpdateAll walked.
    int g_UpdateNodeCount = 0;
    // Read by Win3DDrawAll (positive skips the whole draw). Nothing writes it, so it stays
    // zero.
    int g_DrawSuppressCount = 0;

    // A null allocation still runs the tail with node 0, as in the original.
    // Retail: 0x0059e810
    bool Win3DList::PushBack(void* payload)
    {
        Win3DListNode* node = static_cast<Win3DListNode*>(operator new(sizeof(Win3DListNode)));
        if (node != nullptr)
        {
            node->Next = nullptr;
            node->Prev = nullptr;
            node->Payload = payload;
        }
        if (Tail != nullptr)
            Tail->Next = node;
        else
            Head = node;
        node->Prev = Tail;
        Tail = node;
        node->Next = nullptr;
        Count = Count + 1;
        return true;
    }

    // The unlink-and-free of one registry node.
    void RegistryEraseNode(Win3DListNode* node)
    {
        Win3DListNode* const prev = node->Prev;
        Win3DListNode* const next = node->Next;
        node->Payload = nullptr;
        operator delete(node);
        if (prev != nullptr)
            prev->Next = next;
        else
            g_Registry.Head = next;
        if (next != nullptr)
            next->Prev = prev;
        else
            g_Registry.Tail = prev;
        g_Registry.Count = g_Registry.Count - 1;
    }

    // Erase every registry node the pending list names, free the pending nodes, then clear the
    // pending list header.
    void DrainPendingRemove()
    {
        for (Win3DListNode* pending = g_PendingRemove.Head; pending != nullptr;
             pending = pending->Next)
        {
            Win3DListNode* const node = static_cast<Win3DListNode*>(pending->Payload);
            if (node != nullptr)
                RegistryEraseNode(node);
        }
        Win3DListNode* pending = g_PendingRemove.Head;
        while (pending != nullptr)
        {
            Win3DListNode* const next = pending->Next;
            operator delete(pending);
            pending = next;
        }
        g_PendingRemove.Count = 0;
        g_PendingRemove.Tail = nullptr;
        g_PendingRemove.Head = nullptr;
    }

    // The sorted draw used for roots and children: zero layer draws at once, the rest go into a
    // 0x400-entry stack array ordered by the unsigned layer, then by Placement.translation.z
    // with an ordered-less compare, equal keys keeping insertion order.
    void InsertSorted(CWin3D** sorted, unsigned* count, CWin3D* object)
    {
        unsigned const layer = object->DrawLayer;
        unsigned const size = *count;
        if (size == 0 || layer > sorted[size - 1]->DrawLayer)
        {
            if (size >= 0x400)
                return;
            sorted[size] = object;
            *count = size + 1;
            return;
        }

        // The original bounds only the append above; its insertion has no capacity test and
        // overruns the 0x400-entry stack array. Here the object is left out when the array is
        // full, as the append does.
        if (size >= 0x400)
            return;
        unsigned insertAt = 0;
        while (insertAt < size)
        {
            CWin3D* const other = sorted[insertAt];
            if (layer < other->DrawLayer)
                break;
            if (layer == other->DrawLayer && object->Placement.translation.z < other->Placement.translation.z)
                break;
            insertAt = insertAt + 1;
        }
        if (size - insertAt != 0)
            memmove(&sorted[insertAt + 1], &sorted[insertAt], (size - insertAt) * sizeof(CWin3D*));
        sorted[insertAt] = object;
        *count = size + 1;
    }

    // Port-only (WidescreenHUDShiftScope.h): every draw, update, hit test and mouse call on an object
    // runs with the Win3D camera shifted for that object's HUD corner window (no-op for
    // everything else, and on a 4:3 surface). The original makes the plain calls: Draw(),
    // Update() or UpdateInactive() by the active flag, HitTest(ray), MouseEnter / MouseOver /
    // MouseLeave with the frame's mouse ray, MouseEvent, MouseWheelEvent.
    void DrawWidescreen(CWin3D* object)
    {
        WidescreenHUDShiftScope const scope(WidescreenHUDShiftPixelsFor(object), true);
        object->Draw();
    }

    void UpdateWidescreen(CWin3D* object)
    {
        WidescreenHUDShiftScope const scope(WidescreenHUDShiftPixelsFor(object), false);
        if (object->HasFlag(WIN3D_ACTIVE))
            object->Update();
        else
            object->UpdateInactive();
    }

    // ray is the frame's mouse ray; a shifted object is tested against the cursor's ray through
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

    // Body shared by CWin3D::DrawChildren and Win3DDrawChildrenOf.
    void DrawChildrenSorted(CWin3D* parent)
    {
        CWin3D* sorted[0x400];
        unsigned count = 0;
        for (CWin3D* child = parent->GetChildHead(); child != nullptr; child = child->GetNextSibling())
        {
            if (!child->HasFlag(WIN3D_VISIBLE))
                continue;
            if (child->DrawLayer == 0)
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
} // namespace

int g_Win3DLiveCount = 0;

int g_ModalCaptureCount = 0;

// ---------------------------------------------------------------------------------------
// CWin3D
// ---------------------------------------------------------------------------------------

// Retail: 0x004b6790
CWin3D::CWin3D()
{
    // Name[1..31] and the upper flag bits are left as allocated.
    m_ChildHead = nullptr;
    m_NextSibling = nullptr;
    m_Parent = nullptr;
    NameLength = 0;
    Name[0] = '\0';
    MatrixSetIdentity(Placement.rotation);
    Placement.translation.z = 0.0f;
    Placement.translation.y = 0.0f;
    Placement.translation.x = 0.0f;
    ClassName = nullptr;
    DrawLayer = 0;
    CaptureNext = nullptr;
    HitPriority = 0;
    DrawSubLayer = 0;
    Flags = (unsigned char)((Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE | WIN3D_UNREGISTERED)) | WIN3D_PICKABLE);
    g_Win3DLiveCount = g_Win3DLiveCount + 1;
}

// Retail: 0x004b4fd0
CWin3D::~CWin3D()
{
    // Children are destroyed, not deleted.
    g_Win3DLiveCount = g_Win3DLiveCount - 1;
    HideAndDeactivate();
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->Destroy();
    Unregister(this);
}

// Retail: 0x0043d8a0
bool CWin3D::Slot1(unsigned /*A*/, unsigned /*B*/)
{
    return false;
}

// Retail: 0x004b5010
CWinControl* CWin3D::AsWinControl()
{
    return nullptr;
}

// Retail: 0x0043d8b0
bool CWin3D::IsDescendantOf(CWin3D* ancestor)
{
    CWin3D* const up = m_Parent;
    if (up == ancestor)
        return true;
    if (up != nullptr)
        return up->IsDescendantOf(ancestor);
    return false;
}

// Retail: 0x0053f330
bool CWin3D::HitTest(Vector const* /*Ray*/)
{
    return false;
}

// Retail: 0x004b5020
void CWin3D::SetPosition(Vector const* newPosition)
{
    Placement.translation = *newPosition;
}

// Retail: 0x0043d8e0
bool CWin3D::IsPositionInViewport(unsigned /*A*/)
{
    return true;
}

// Retail: 0x004b5040
void CWin3D::SetOrientation(Matrix const* newOrientation)
{
    Placement.rotation = *newOrientation;
}

// Retail: 0x00595f70
void CWin3D::SetTransform(Transform const* newXform)
{
    // Both virtual calls.
    SetOrientation(&newXform->rotation);
    SetPosition(&newXform->translation);
}

// Retail: 0x004b5060
bool CWin3D::Create(CWin3D* newParent, void* /*Data*/)
{
    Reparent(this, newParent);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    return true;
}

// Retail: 0x004b5090
void CWin3D::Destroy()
{
    HideAndDeactivate();
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->Destroy();
    Unregister(this);
}

// Retail: 0x005a17b0
void CWin3D::Update()
{
    // The next sibling is read before each call.
    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->GetNextSibling();
        UpdateWidescreen(child);
        child = next;
    }
}

// Retail: 0x004682f0
void CWin3D::UpdateInactive()
{
    // The next sibling is read after each call.
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        if (child->HasFlag(WIN3D_ACTIVE))
            continue;

        UpdateWidescreen(child);
    }
}

// Retail: 0x0059e5c0
void CWin3D::Draw()
{
    DrawChildren();
}

// Retail: 0x0053e4a0
void CWin3D::MouseOver(Vector const* /*Ray*/)
{
}

// Retail: 0x0053e4a0
void CWin3D::MouseEnter(Vector const* /*Ray*/)
{
}

// Retail: 0x0053e4a0
void CWin3D::MouseLeave(Vector const* /*Ray*/)
{
}

// Retail: 0x00401e90
void CWin3D::Slot17()
{
}

// Retail: 0x0053f330
bool CWin3D::MouseWheelEvent(int /*Value*/)
{
    return false;
}

// Retail: 0x004b50c0
bool CWin3D::MouseEvent(Win3DMouseEvent const* event)
{
    CWin3D* const up = m_Parent;
    if (up != nullptr)
        return up->MouseEvent(event);
    return false;
}

// Retail: 0x0043d8a0
bool CWin3D::KeyEvent(unsigned /*Key*/, unsigned char* /*Modifiers*/)
{
    return false;
}

// Retail: 0x0043d8f0
bool CWin3D::Slot21(unsigned /*A*/, unsigned /*B*/, unsigned /*C*/, unsigned /*D*/)
{
    return false;
}

// Retail: 0x0043d8a0
bool CWin3D::CharEvent(unsigned /*A*/, unsigned /*B*/)
{
    return false;
}

// Retail: 0x004b50e0
bool CWin3D::ProcessMessage(unsigned /*Msg*/, unsigned /*A*/, unsigned /*B*/)
{
    return false;
}

// Retail: 0x0043d900
void CWin3D::Slot24(unsigned a)
{
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->Slot24(a);
}

// Retail: 0x0043d930
float CWin3D::Slot25()
{
    return 1.0f;
}

float CWin3D::Slot26()
{
    // The same body as Slot25.
    return 1.0f;
}

// Retail: 0x0043d940
int CWin3D::GetHitPriority()
{
    return HitPriority;
}

void CWin3D::SetName(char const* newName)
{
    if (newName == nullptr)
    {
        NameLength = 0;
        Name[0] = '\0';
        return;
    }
    unsigned length = (unsigned)strlen(newName);
    if (length >= 0x20)
        length = 0x1f;
    memcpy(Name, newName, length);
    Name[length] = '\0';
    NameLength = length;
}

// ---------------------------------------------------------------------------------------
// Manager
// ---------------------------------------------------------------------------------------

// Retail: 0x0059d8c0
void Win3DSetKeyFocus(CWin3D* focus)
{
    g_KeyFocus = focus;
}

// Retail: 0x0059d8d0
void CWin3D::PushCapture(CWin3D* object)
{
    // A non-null CaptureNext means the object may already be on the stack: it is moved to the
    // head. A null CaptureNext means it is the tail or absent -- either way it is pushed
    // without a search. As in the original, pushing the tail (or the only entry) again makes
    // the stack cyclic; that acts as a counted push (the first removal pops one occurrence). A
    // walk loops forever only for an unhandled button event or a removal of a window outside
    // the cycle.
    CWin3D* const oldNext = object->CaptureNext;
    if (oldNext == nullptr)
    {
        object->CaptureNext = g_CaptureHead;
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
                prev->CaptureNext = oldNext;
                object->CaptureNext = nullptr;
                object->CaptureNext = g_CaptureHead;
                g_CaptureHead = object;
                return;
            }
            g_CaptureHead = oldNext;
            object->CaptureNext = nullptr;
            object->CaptureNext = g_CaptureHead;
            g_CaptureHead = object;
            return;
        }
        prev = walk;
        walk = walk->CaptureNext;
    }
    object->CaptureNext = head;
    g_CaptureHead = object;
}

// Retail: 0x0059d960
void CWin3D::RemoveCapture(CWin3D* object)
{
    CWin3D* walk = g_CaptureHead;
    CWin3D* prev = nullptr;
    while (walk != nullptr)
    {
        if (walk == object)
        {
            if (prev != nullptr)
            {
                prev->CaptureNext = object->CaptureNext;
                object->CaptureNext = nullptr;
                return;
            }
            g_CaptureHead = object->CaptureNext;
            object->CaptureNext = nullptr;
            return;
        }
        prev = walk;
        walk = walk->CaptureNext;
    }
}

// Retail: 0x0059d9b0
CWin3D* Win3DGetCapture()
{
    return g_CaptureHead;
}

// Retail: 0x0059d9c0
CWin3D* Win3DFindByClassName(char const* className)
{
    // Nodes with a null payload or a null ClassName are skipped.
    for (Win3DListNode* node = g_Registry.Head; node != nullptr; node = node->Next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->Payload);
        if (object == nullptr || object->ClassName == nullptr)
            continue;
        if (_stricmp(object->ClassName, className) == 0)
            return object;
    }
    return nullptr;
}

// Retail: 0x0059da10
CWin3D* Win3DFindByName(char const* name)
{
    for (Win3DListNode* node = g_Registry.Head; node != nullptr; node = node->Next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->Payload);
        if (object == nullptr)
            continue;
        if (_stricmp(object->GetName(), name) == 0)
            return object;
    }
    return nullptr;
}

// Retail: 0x0059da50
CWin3D* Win3DGetFirstRegistered()
{
    if (g_Registry.Head != nullptr)
        return static_cast<CWin3D*>(g_Registry.Head->Payload);
    return nullptr;
}

// Retail: 0x0059da70
Vector* Win3DGetMouseRay(Vector* out)
{
    // Port-only: inside a shifted HUD window the ray comes through the shifted camera.
    if (WidescreenHUDCurrentShift() != 0.0f)
    {
        WidescreenHUDCursorRay(out);
        return out;
    }
    *out = g_MouseRay;
    return out;
}

void Win3DCursorRay(Vector* ray)
{
    CSpaceCamera* const cam = Win3DGetCamera();
    int cursorX = 0;
    int cursorY = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
    Vector local;
    local.x = (float)(((double)cursorX - cam->ScreenCenterX) / cam->XScale * cam->ZNear);
    local.y = (float)(((double)cursorY - cam->ScreenCenterY) / cam->YScale * cam->ZNear);
    local.z = -cam->ZNear;
    Matrix camOrientation;
    camOrientation = cam->WorldXform.rotation;
    Vector world;
    Win3DTransformByMatrix(world, camOrientation, local);
    double const inv =
        1.0 / sqrt((double)world.x * world.x +
                   (double)world.y * world.y +
                   (double)world.z * world.z);
    ray->x = (float)(world.x * inv);
    ray->y = (float)(world.y * inv);
    ray->z = (float)(world.z * inv);
}

void Win3DCursorRayThroughEngine(Vector* ray, CI3DMathEngine*& engine)
{
    CSpaceCamera* const cam = Win3DGetCamera();
    int cursorX = 0;
    int cursorY = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
    Vector local;
    local.x = (float)(((double)cursorX - cam->ScreenCenterX) / cam->XScale * cam->ZNear);
    local.y = (float)(((double)cursorY - cam->ScreenCenterY) / cam->YScale * cam->ZNear);
    local.z = -cam->ZNear;
    Matrix camOrientation;
    camOrientation = cam->WorldXform.rotation;
    if (engine == nullptr)
        engine = Acquire3DMathEngine();
    Vector world;
    engine->TransformMatrix(world, camOrientation, local);
    double const inv =
        1.0 / sqrt((double)world.x * world.x +
                   (double)world.y * world.y +
                   (double)world.z * world.z);
    ray->x = (float)(world.x * inv);
    ray->y = (float)(world.y * inv);
    ray->z = (float)(world.z * inv);
}

void Win3DCursorRayFromNearPlane(Vector* ray, CI3DMathEngine*& engine)
{
    CSpaceCamera* const cam = Win3DGetCamera();
    int cursorX = 0;
    int cursorY = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
    Vector local;
    cam->ScreenToNearPlane(local, (float)cursorX, (float)cursorY);
    Matrix camOrientation;
    camOrientation = cam->WorldXform.rotation;
    if (engine == nullptr)
        engine = Acquire3DMathEngine();
    Vector world;
    engine->TransformMatrix(world, camOrientation, local);
    double const inv =
        1.0 / sqrt((double)world.x * world.x +
                   (double)world.y * world.y +
                   (double)world.z * world.z);
    ray->x = (float)(world.x * inv);
    ray->y = (float)(world.y * inv);
    ray->z = (float)(world.z * inv);
}

// Retail: 0x0059da60
CSpaceCamera* Win3DGetCamera()
{
    // The camera's viewport is written only by Win3DSetViewportSize, with the
    // created surface size.
    return &g_Win3DSceneCamera;
}

// Retail: 0x0059dcc0
void Win3DSetViewportSize(int width, int height)
{
    // The second argument of 1 is dead in the callee.
    int viewRect[4];
    viewRect[0] = 0;
    viewRect[1] = 0;
    viewRect[2] = width - 1;
    viewRect[3] = height - 1;
    Win3DGetCamera()->SetViewportEx(viewRect, 1);
}

// Retail: 0x0059daa0
CWin3D* Win3DGetHover()
{
    return g_Hover;
}

// Retail: 0x0059dbf0
void Win3DRegister(CWin3D* object)
{
    g_Registry.PushBack(object);
}

// Retail: 0x0059dc00
bool CWin3D::Unregister(CWin3D* object)
{
    if (object->HasFlag(WIN3D_UNREGISTERED))
        return true;
    object->Flags |= WIN3D_UNREGISTERED;
    if (g_KeyFocus == object)
        g_KeyFocus = nullptr;
    // As in the original, the whole capture stack is dropped, not just its head popped.
    if (g_CaptureHead == object)
        g_CaptureHead = nullptr;
    if (g_Hover == object)
        g_Hover = nullptr;

    Win3DListNode* node = g_Registry.Head;
    while (node != nullptr && node->Payload != object)
        node = node->Next;
    if (node == nullptr || node->Payload == nullptr)
        return false;

    CWin3D* const up = object->GetParent();
    if (up != nullptr)
    {
        up->RemoveChild(object);
        object->SetParent(nullptr);
    }
    g_PendingRemove.PushBack(node);
    node->Payload = nullptr;
    return true;
}

// Retail: 0x0059dd00
void CWin3D::Reparent(CWin3D* child, CWin3D* newParent)
{
    if (child == nullptr)
        return;
    CWin3D* const oldParent = child->GetParent();
    if (oldParent == newParent)
        return;
    if (oldParent != nullptr)
        oldParent->RemoveChild(child);
    child->SetParent(newParent);
    if (newParent == nullptr)
        return;
    newParent->AppendChild(child);
}

// Unlink child from the sibling chain. Silently returns when it is not there.
// Retail: 0x0059e7d0
template <class T>
void LinkTree<T>::RemoveChild(T* child)
{
    T* walk = m_ChildHead;
    T* prev = nullptr;
    if (walk == nullptr)
        return;
    while (walk != child)
    {
        prev = walk;
        walk = walk->m_NextSibling;
        if (walk == nullptr)
            return;
    }
    if (prev != nullptr)
        prev->m_NextSibling = walk->m_NextSibling;
    else
        m_ChildHead = walk->m_NextSibling;
}

// The tail append of CWin3D::Reparent.
template <class T>
void LinkTree<T>::AppendChild(T* child)
{
    T* tail = m_ChildHead;
    if (tail == nullptr)
    {
        child->m_NextSibling = nullptr;
        m_ChildHead = child;
        return;
    }
    while (tail->m_NextSibling != nullptr)
        tail = tail->m_NextSibling;
    tail->m_NextSibling = child;
    child->m_NextSibling = nullptr;
}

template struct LinkTree<CWin3D>;

// Retail: 0x0059dfd0
bool Win3DDispatchKey(HUDCmdRecord const* record)
{
    // The original builds the modifier byte on top of the record pointer, so its bits 5..7 are
    // the low byte of that pointer; here it starts from zero. Only bits 0..4 are defined.
    unsigned char modifiers = 0;
    unsigned char const keyDown = record->KeyDown;
    modifiers = (unsigned char)(modifiers | ((keyDown & 1) << 1));
    if (keyDown == 0)
        modifiers = (unsigned char)(modifiers | WIN3D_KEY_RELEASED);
    unsigned const shift = record->Modifiers;
    if ((shift & 0x03) != 0)
        modifiers = (unsigned char)(modifiers | WIN3D_KEY_SHIFT);
    if ((shift & 0x0c) != 0)
        modifiers = (unsigned char)(modifiers | WIN3D_KEY_CONTROL);
    if ((shift & 0x30) != 0)
        modifiers = (unsigned char)(modifiers | WIN3D_KEY_ALT);
    unsigned const key = record->Key;

    // The focus object alone gets the key, and its answer is returned.
    if (g_KeyFocus != nullptr)
        return g_KeyFocus->KeyEvent(key, &modifiers);

    // Otherwise every registered object in order until one takes it.
    bool handled = false;
    for (Win3DListNode* node = g_Registry.Head; node != nullptr; node = node->Next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->Payload);
        if (object == nullptr)
            continue;
        handled = object->KeyEvent(key, &modifiers) || handled;
        if (handled)
            break;
    }
    return handled;
}

// Retail: 0x0059dd80
CWin3D* Win3DPick(Vector const* ray)
{
    CWin3D* best = nullptr;
    int bestDepth = -1;
    for (Win3DListNode* node = g_Registry.Head; node != nullptr; node = node->Next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->Payload);
        if (object == nullptr)
            continue;
        unsigned char const objectFlags = object->Flags;
        if ((objectFlags & WIN3D_ACTIVE) == 0 || (objectFlags & WIN3D_VISIBLE) == 0 ||
            (objectFlags & WIN3D_PICKABLE) == 0)
            continue;

        // Every ancestor (and the object itself) must be visible.
        bool visibleChain = true;
        for (CWin3D* walk = object; walk != nullptr; walk = walk->GetParent())
        {
            if (!walk->HasFlag(WIN3D_VISIBLE))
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
            for (CWin3D* walk = object; walk != nullptr; walk = walk->GetParent())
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
        // Only a strictly greater Placement.translation.z competes (NaN does not).
        if (!(object->Placement.translation.z > best->Placement.translation.z))
            continue;
        if (HitTestWidescreen(object, ray))
        {
            best = object;
            bestDepth = depth;
        }
    }
    return best;
}

// Retail: 0x0059de50
CWin3D* Win3DPickWithin(CWin3D* capture, Vector const* ray)
{
    // Unlike Win3DPick the ancestor-visibility walk runs only after the
    // depth comparison, and only on the "deeper" branch.
    CWin3D* best = nullptr;
    int bestDepth = -1;
    for (Win3DListNode* node = g_Registry.Head; node != nullptr; node = node->Next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->Payload);
        if (object == nullptr)
            continue;
        unsigned char const objectFlags = object->Flags;
        if ((objectFlags & WIN3D_ACTIVE) == 0 || (objectFlags & WIN3D_VISIBLE) == 0 ||
            (objectFlags & WIN3D_PICKABLE) == 0)
            continue;
        if (!object->IsDescendantOf(capture) && object != capture)
            continue;

        int depth = object->GetHitPriority();
        if (depth == 0)
        {
            for (CWin3D* walk = object; walk != nullptr; walk = walk->GetParent())
                depth = depth + 1;
        }
        if (depth > bestDepth)
        {
            bool visibleChain = true;
            for (CWin3D* walk = object; walk != nullptr; walk = walk->GetParent())
            {
                if (!walk->HasFlag(WIN3D_VISIBLE))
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
        if (!(object->Placement.translation.z > best->Placement.translation.z))
            continue;
        if (HitTestWidescreen(object, ray))
        {
            best = object;
            bestDepth = depth;
        }
    }
    return best;
}

// Retail: 0x0059df40
bool Win3DBroadcast(unsigned msg, unsigned a, unsigned b)
{
    bool handled = false;
    for (Win3DListNode* node = g_Registry.Head; node != nullptr; node = node->Next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->Payload);
        if (object == nullptr)
            continue;
        handled = handled || object->ProcessMessage(msg, a, b);
        if (handled)
            break;
    }
    return handled;
}

// Retail: 0x0059df80
void Win3DSetHover(CWin3D* object)
{
    // Leave/enter only on a change; MouseOver runs on every call with a non-null object.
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

// Retail: 0x0059e080
void Win3DUpdateAll(double deltaSeconds)
{
    // Port-only (WidescreenHUDShiftScope.h): a modal loop opened from a shifted MouseEvent re-enters here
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
            picked = Win3DPick(&g_MouseRay);
        }
        else
        {
            picked = Win3DPickWithin(g_CaptureHead, &g_MouseRay);
            if (picked == nullptr)
                picked = g_CaptureHead;
        }
    }

    // As Win3DSetHover, but MouseOver runs only on a change.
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
        for (Win3DListNode* node = g_Registry.Head; node != nullptr; node = node->Next)
        {
            CWin3D* const object = static_cast<CWin3D*>(node->Payload);
            if (object == nullptr)
                continue;
            CWinControl* const control = object->AsWinControl();
            if (control == nullptr || !control->IsCaptured())
                continue;
            UpdateWidescreen(object);
            DrainPendingRemove();
            return;
        }
    }

    // Every registered root, counting every node walked.
    for (Win3DListNode* node = g_Registry.Head; node != nullptr; node = node->Next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->Payload);
        if (object != nullptr && object->GetParent() == nullptr)
        {
            UpdateWidescreen(object);
        }
        g_UpdateNodeCount = g_UpdateNodeCount + 1;
    }
    DrainPendingRemove();
}

// Retail: 0x0059e500
void Win3DBeginDraw()
{
    Win3DDisable(WIN3D_LIGHTING_CAP);
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_FOG);
    ICamera* const camera = AsCamera(Win3DGetCamera());
    Win3DSetViewport(camera, g_Win3DSourceFile, 0x487);
    Win3DApplyCamera(camera);
    DALib::g_MaterialBatcher->SetBinOrder(1, -1);
    CEngineLight::ClearRegisteredList();
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    pipe->SetRenderState(D3DRS_AMBIENT, -1);
    pipe->SetRenderState(D3DRS_DITHERENABLE, 0);
}

// Retail: 0x0059e5a0
void Win3DEndDraw()
{
    DALib::g_MaterialBatcher->SetBinOrder(1, 1);
}

// Retail: 0x0059e300
void Win3DDrawAll()
{
    if (g_DrawSuppressCount > 0)
        return;

    // Port-only (WidescreenHUDShiftScope.h): reset any outer widescreen shift when re-entered from a modal loop.
    WidescreenHUDShiftScope const baseScope(0.0f, false);

    Win3DBeginDraw();
    Win3DImmedBatchReset();
    ButtonMontageEnsure();

    CWin3D* sorted[0x400];
    unsigned count = 0;
    for (Win3DListNode* node = g_Registry.Head; node != nullptr; node = node->Next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->Payload);
        if (object == nullptr || object->GetParent() != nullptr)
            continue;
        if (!object->HasFlag(WIN3D_VISIBLE))
            continue;
        if (object->DrawLayer == 0)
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
            if (sorted[index]->DrawSubLayer == subLayer)
                DrawWidescreen(sorted[index]);
        }
    }

    NNMontageFlushButtons();
    Win3DImmedBatchFlushAll();
    UIOverlayPrepPipeline();
    IMEFocusDrawPass();
    MouseFrameUpdate();
    DALib::g_MaterialBatcher->SetBinOrder(1, 1);
}

// Retail: 0x0059e5c0
void CWin3D::DrawChildren()
{
    DrawChildrenSorted(this);
}

// Retail: 0x0059e6e0
void Win3DDrawChildrenOf(CWin3D* parent)
{
    DrawChildrenSorted(parent);
}

// Retail: 0x0043d2a0
void CWin3D::DeleteTree(CWin3D* root)
{
    // The next sibling is read before the child's subtree goes.
    if (root == nullptr)
        return;
    CWin3D* child = root->GetChildHead();
    while (child != nullptr)
    {
        CWin3D* const next = child->GetNextSibling();
        DeleteTree(child);
        child = next;
    }
    root->Destroy();
    delete root;
}

// Retail: 0x0059e6a0
bool Win3DAnyCaptured()
{
    for (Win3DListNode* node = g_Registry.Head; node != nullptr; node = node->Next)
    {
        CWin3D* const object = static_cast<CWin3D*>(node->Payload);
        if (object == nullptr)
            continue;
        CWinControl* const control = object->AsWinControl();
        if (control != nullptr && control->IsCaptured())
            return true;
    }
    return false;
}

// The material-cache entry of interface\interface.generic.vms.
Archetype::CliMaterialEntry* g_InterfaceGenericMaterial = nullptr;

// Retail: 0x0059d5a0
void Win3DStartupManager(int width, int height)
{
    // Called with the options object's surface size.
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

    // A "FileSystem" for interface\interface.generic.vms under DALib::g_DataFileSystem, the description
    // filled like every other client call site.
    FileSystemDesc desc;
    desc.Init("interface\\interface.generic.vms", "FileSystem");
    IFileSystem* fsOut = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_DataFileSystem)->CreateInstance(&desc,
                                                               reinterpret_cast<void**>(&fsOut)) >= 0)
    {
        g_InterfaceGenericMaterial = Archetype::ResolveMaterialEntryFromFs(
            fsOut, desc.Path, true, 0xffffffff);
    }
    // Released whenever the out pointer is non-null, whatever the create returned.
    if (fsOut != nullptr)
        fsOut->Release();
}

// Retail: 0x0059d6d0
void CWin3D::ShutdownManager()
{
    g_KeyFocus = nullptr;
    g_CaptureHead = nullptr;

    // Erase whatever is already pending.
    for (Win3DListNode* pending = g_PendingRemove.Head; pending != nullptr;
         pending = pending->Next)
    {
        Win3DListNode* const node = static_cast<Win3DListNode*>(pending->Payload);
        if (node != nullptr)
            RegistryEraseNode(node);
    }
    Win3DListNode* pending = g_PendingRemove.Head;
    while (pending != nullptr)
    {
        Win3DListNode* const next = pending->Next;
        operator delete(pending);
        pending = next;
    }
    g_PendingRemove.Count = 0;
    g_PendingRemove.Tail = nullptr;
    g_PendingRemove.Head = nullptr;

    // CWin3D::Unregister's steps on every registered object (the next node is read first).
    Win3DListNode* node = g_Registry.Head;
    while (node != nullptr)
    {
        Win3DListNode* const next = node->Next;
        CWin3D* const object = static_cast<CWin3D*>(node->Payload);
        if (object != nullptr && !object->HasFlag(WIN3D_UNREGISTERED))
        {
            object->Flags |= WIN3D_UNREGISTERED;
            if (g_KeyFocus == object)
                g_KeyFocus = nullptr;
            if (g_CaptureHead == object)
                g_CaptureHead = nullptr;
            if (g_Hover == object)
                g_Hover = nullptr;
            Win3DListNode* found = g_Registry.Head;
            while (found != nullptr && found->Payload != object)
                found = found->Next;
            if (found != nullptr && found->Payload != nullptr)
            {
                CWin3D* const up = object->GetParent();
                if (up != nullptr)
                {
                    up->RemoveChild(object);
                    object->SetParent(nullptr);
                }
                g_PendingRemove.PushBack(found);
                found->Payload = nullptr;
            }
        }
        node = next;
    }

    // Erase the pending registry nodes, then free the pending list itself.
    for (Win3DListNode* drain = g_PendingRemove.Head; drain != nullptr; drain = drain->Next)
    {
        Win3DListNode* const erase = static_cast<Win3DListNode*>(drain->Payload);
        if (erase != nullptr)
            RegistryEraseNode(erase);
    }
    Win3DListNode* free = g_PendingRemove.Head;
    while (free != nullptr)
    {
        Win3DListNode* const next = free->Next;
        operator delete(free);
        free = next;
    }
    g_PendingRemove.Count = 0;
    g_PendingRemove.Tail = nullptr;
    g_PendingRemove.Head = nullptr;

    // Free whatever registry nodes remain and clear the header.
    Win3DListNode* rest = g_Registry.Head;
    while (rest != nullptr)
    {
        Win3DListNode* const next = rest->Next;
        operator delete(rest);
        rest = next;
    }
    g_Registry.Count = 0;
    g_Registry.Tail = nullptr;
    g_Registry.Head = nullptr;

    // The model cache.
    Win3DModelCacheClear();

    // The original's final call into the camera does nothing and is left out.
    Archetype::ReleaseMaterialEntrySlot(&g_InterfaceGenericMaterial);
    MouseShutdown();
    Win3DImmedBatchDestroyAll();
}

// ---------------------------------------------------------------------------------------
// Input router
// ---------------------------------------------------------------------------------------

// Types and helpers local to this file.
namespace
{
    // The CEventHandler that routes the mouse and keyboard command ids into the Win3D tree.
    class CWin3DInputHandler : public CEventHandler
    {
    public:
        CWin3DInputHandler();
        ~CWin3DInputHandler();

        bool OnEvent(unsigned msgID) override;

    };

    // Retail: 0x0059d080
    CWin3DInputHandler::CWin3DInputHandler()
    {
        // The twelve ids registered in this order.
        static unsigned const IDS[12] = {USER_MOVE,    USER_WHEEL,   USER_BUTTON0, USER_BUTTON1,
                                          USER_BUTTON2, USER_BUTTON3, USER_BUTTON4, USER_BUTTON5,
                                          USER_BUTTON6, USER_BUTTON7, USER_KEY,     USER_CHAR};
        for (unsigned index = 0; index < 12; ++index)
            RegisterEvent(IDS[index]);
    }

    // Retail: 0x0059d410
    CWin3DInputHandler::~CWin3DInputHandler()
    {
        // The CEventHandler base dtor repeats the erase, which finds nothing left.
        UnregisterAllEvents();
    }

    // Retail: 0x0059d140
    bool CWin3DInputHandler::OnEvent(unsigned msgID)
    {
        // Ids outside USER_KEY..USER_BUTTON7, and USER_BUTTON, are not handled.
        if (msgID - 1 > 12 || msgID == USER_BUTTON)
            return false;

        // Port-only (WidescreenHUDShiftScope.h): a modal pump opened from a shifted MouseEvent re-enters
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
            unsigned const b = HUDCommandRecord()->LParam;
            unsigned const a = HUDCommandRecord()->WParam;
            if (g_KeyFocus != nullptr)
                return g_KeyFocus->CharEvent(a, b);
            bool handled = false;
            for (Win3DListNode* node = g_Registry.Head; node != nullptr; node = node->Next)
            {
                CWin3D* const object = static_cast<CWin3D*>(node->Payload);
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
            // The wheel: the capture head alone, otherwise the picked object.
            if (g_CaptureHead != nullptr)
                return WheelWidescreen(g_CaptureHead, GetClientMouseWheel());
            CWin3D* const picked = Win3DPick(&g_MouseRay);
            if (picked == nullptr)
                return false;
            return WheelWidescreen(picked, GetClientMouseWheel());
        }

        if (msgID == USER_MOVE)
        {
            // Mouse move: the cursor pixel to the Win3D camera's
            // near plane, into world space through a copy of the camera's orientation, and
            // normalised into the stored ray.
            int cursorX = 0;
            int cursorY = 0;
            GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
            CSpaceCamera* const cam = Win3DGetCamera();
            Vector local;
            cam->ScreenToNearPlane(local, (float)cursorX, (float)cursorY);
            Matrix orientation;
            orientation = cam->WorldXform.rotation;
            Vector world;
            Win3DTransformByMatrix(world, orientation, local);
            NormalizeX87(world);
            g_MouseRay = world;

            // With a capture, the pick inside it, falling back to the capture head itself;
            // without one, the global pick. Consumed when there is a hover object.
            CWin3D* picked = nullptr;
            if (g_CaptureHead == nullptr)
            {
                picked = Win3DPick(&g_MouseRay);
            }
            else
            {
                picked = Win3DPickWithin(g_CaptureHead, &g_MouseRay);
                if (picked == nullptr)
                    picked = g_CaptureHead;
            }
            Win3DSetHover(picked);
            return picked != nullptr;
        }

        // USER_BUTTON0..7. The "else 0" arm is unreachable from these ids.
        Win3DMouseEvent event;
        unsigned const buttonIndex = msgID - 6;
        if (buttonIndex < 8)
            event.Button = -1 - (int)buttonIndex;
        else
            event.Button = 0;
        unsigned char const doubleClick = HUDCommandRecord()->DoubleClick;
        if (HUDCommandRecord()->KeyDown != 0)
            event.Action = WIN3D_MOUSE_PRESS + (doubleClick != 0 ? 1 : 0);
        else
            event.Action = WIN3D_MOUSE_RELEASE;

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
                CWin3D* const next = capture->CaptureNext;
                CWin3D* const hit = Win3DPickWithin(capture, &g_MouseRay);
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
        CWin3D* const picked = Win3DPick(&g_MouseRay);
        if (picked == nullptr)
            return handled;
        return MouseEventWidescreen(picked, &event);
    }

    CWin3DInputHandler g_Win3DInputHandler;
} // namespace
