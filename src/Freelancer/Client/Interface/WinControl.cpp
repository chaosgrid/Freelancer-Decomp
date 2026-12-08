// WinControl: the mesh-backed Win3D every NeuroNet control derives from. Construction,
// position, mesh and hardpoint attachment, drawing, mouse events and properties. Declared in
// WinControl.h.
//
// Retail: freelancer.exe, class WinControl.

#include "WinControl.h"
#include "Space/HUD/WidescreenHUDShiftScope.h"   // port-only (widescreen)

#include "Common/INIReader.h"
#include "Core/GameOptions.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Win3DEngineSubmit.h"
#include "Common/Graphics/OpenGL.h"
#include "WinFactory.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"

#include <string.h>

// Helpers local to this file.
namespace
{
    // DAT_005c7f68 -- 1/255 (0x3b808081).
    float const INV255 = 1.0f / 255.0f;

    void SetIdentity3X3(Matrix* m)
    {
        MatrixSetIdentity(*m);
    }

    // DALib::g_Engine vt+0x8c SetInstancePosition then vt+0x6c UpdateInstance(inst, 0, 0), the
    // pair every WinControl slot below issues after moving its instance.
    void SetInstancePositionAndUpdate(InstanceIndex instance, Vector* position)
    {
        DALib::g_Engine->SetInstancePosition(instance, position);
        DALib::g_Engine->UpdateInstance(instance, 0, nullptr);
    }

    bool HasInstance(CWinControl const* control)
    {
        // Several slots inline this test instead of calling FUN_00420d60.
        return control->GetMeshHolder().GetEngineInstance() !=
               INVALID_INSTANCE_INDEX;
    }
} // namespace

CWinControl::CWinControl()
{
    // FUN_0059f860 (Win3D base ctor FUN_004b6790; holder ctor FUN_00420d40). Retail interleaves
    // the field stores.
    m_MeshHolder.Construct();
    m_MeshHolder.SetUserFloat(3, 1.0f);
    m_MeshHolder.SetUserFloat(2, 1.0f);
    m_MeshHolder.SetUserFloat(1, 1.0f);
    m_MeshHolder.SetUserFloat(0, 1.0f);
    m_MeshHolder.SetUserFloat(4, 1.0f);
    m_MeshHolder.SetAnimOrArchIndex(-1);

    SetIdentity3X3(&m_AttachXform.rotation);
    m_AttachXform.translation.z = 0.0f;
    m_AttachXform.translation.y = 0.0f;
    m_AttachXform.translation.x = 0.0f;

    m_Offset = {0.0f, 0.0f, 0.0f};
    m_HalfExtents = {0.0f, 0.0f, 0.0f};

    m_Captured = 0;
    m_NoZEnable = 0;
    m_ToolTipIDs = 0;
    m_UserData = 0;
    m_OwnerData = nullptr;
    m_PositionFlags = (unsigned char)(m_PositionFlags | WIN_POSITION_ADD_OFFSET);
    m_IdentityHitOrientation = 1;
    m_HitOffset = {0.0f, 0.0f, 0.0f};
    m_RequestedPosition.x = 0.0f;
    m_RequestedPosition.y = 0.0f;
    m_RequestedPosition.z = 10000.0f; // 0x461c4000
    m_Attached = 0;
    m_MeshPath[0] = '\0';
    m_HardpointName[0] = '\0';
    m_Field2d2 = 0;
}

CWinControl::~CWinControl()
{
    // FUN_0059fa50.
    if (m_Captured != 0)
    {
        m_Captured = 0;
        CWin3D::RemoveCapture(this);
    }
    m_MeshHolder.ReleaseWithAnim();

    // Retail also dynamic_casts each child to WinControl here and discards the result.
    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        child->Destroy();
        delete child;
        child = m_ChildHead;
    }

    HideAndDeactivate();
    for (CWin3D* rest = m_ChildHead; rest != nullptr; rest = rest->GetNextSibling())
        rest->Destroy();
    CWin3D::Unregister(this);

    // Then ~CClientMeshHolder (FUN_0059ef20) and the Win3D dtor FUN_004b4fd0.
}

CWinControl* CWinControl::AsWinControl()
{
    // FUN_0043d950.
    return this;
}

bool CWinControl::HitTest(Vector const* ray)
{
    // FUN_005a0340.
    Transform xform;
    SetIdentity3X3(&xform.rotation);
    xform.translation = {0.0f, 0.0f, 0.0f};
    if (m_MeshHolder.HasInstance())
    {
        xform = *DALib::g_Engine->GetInstanceTransform(m_MeshHolder.GetEngineInstance());
    }
    else
    {
        xform.translation.x = m_Placement.translation.x + m_Offset.x;
        xform.translation.y = m_Placement.translation.y + m_Offset.y;
        xform.translation.z = m_Placement.translation.z + m_Offset.z;
    }
    xform.translation.x = xform.translation.x + m_HitOffset.x;
    xform.translation.y = xform.translation.y + m_HitOffset.y;
    xform.translation.z = xform.translation.z + m_HitOffset.z;
    if (m_IdentityHitOrientation != 0)
        SetIdentity3X3(&xform.rotation);

    bool const hit = Win3DRayHitsAABBHalfExtents(&m_HalfExtents, &xform, ray);
    if (!hit)
        return hit;

    // The parent hears property 0x25, then 0x4f when a tooltip id is set; a non-zero answer to
    // 0x4f suppresses this control's own tooltip.
    if (m_Parent != nullptr)
    {
        CWinControl* const parentControl = m_Parent->AsWinControl();
        if (parentControl != nullptr)
        {
            parentControl->SetProperty(WIN_NOTIFY_HOVER, reinterpret_cast<uintptr_t>(AsWinControl()), 0);
            if (m_ToolTipIDs == 0)
                return hit;
            if (parentControl->SetProperty(WIN_NOTIFY_TOOL_TIP, reinterpret_cast<uintptr_t>(AsWinControl()),
                                           0) != 0)
                return hit;
        }
    }

    if (m_ToolTipIDs != 0 && HasFlag(WIN3D_ACTIVE) && HasFlag(WIN3D_VISIBLE))
        ShowToolTip();
    return hit;
}

void CWinControl::SetPosition(Vector const* newPosition)
{
    // FUN_005a0880.
    m_Placement.translation = *newPosition;
    if (HasInstance(this))
    {
        Vector placed;
        if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
        {
            placed.x = m_Offset.x + m_Placement.translation.x;
            placed.y = m_Placement.translation.y + m_Offset.y;
            placed.z = m_Placement.translation.z + m_Offset.z;
        }
        else
        {
            placed = m_Placement.translation;
        }
        SetInstancePositionAndUpdate(m_MeshHolder.GetEngineInstance(), &placed);
    }

    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->SetPosition(&m_Placement.translation);
}

void CWinControl::SetOrientation(Matrix const* newOrientation)
{
    // FUN_005a0950.
    m_Placement.rotation = *newOrientation;
    if (m_MeshHolder.HasInstance())
    {
        DALib::g_Engine->SetInstanceOrientation(m_MeshHolder.GetEngineInstance(),
                                              const_cast<Matrix*>(newOrientation));
        DALib::g_Engine->UpdateInstance(m_MeshHolder.GetEngineInstance(), 0, nullptr);
    }
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->SetOrientation(newOrientation);
}

void CWinControl::Destroy()
{
    // FUN_0059fb60.
    m_MeshHolder.ReleaseWithAnim();
    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        child->Destroy();
        delete child;
        child = m_ChildHead;
    }
    HideAndDeactivate();
    for (CWin3D* rest = m_ChildHead; rest != nullptr; rest = rest->GetNextSibling())
        rest->Destroy();
    CWin3D::Unregister(this);
}

void CWinControl::Draw()
{
    // Port-only: owners that walk their children themselves (CHUDTargetBase, NN_MainButton)
    // reach this without the Win3D draw walk, so the control sets its own HUD shift.
    WidescreenHUDShiftScope const widescreenScope(WidescreenHUDShiftPixelsFor(this), true);
    // FUN_005a0760 (FUN_005a06a0 inlined).
    DrawStaticMesh();
    DrawChildren();
    PostDraw();
}

void CWinControl::DrawStaticMesh()
{
    // FUN_005a06a0. The tint is the HUD chrome colour DAT_00679bb4.
    if (GetGameOption(GAME_OPT_DRAW_STATIC_CONTROLS) == 0 || !m_MeshHolder.HasInstance())
        return;

    Win3DDisable(WIN3D_DEPTH_TEST);
    m_MeshHolder.SetUserFloat(0,
        (float)((double)g_HUDChromeColorRGBA[0] * INV255));
    m_MeshHolder.SetUserFloat(1,
        (float)((double)g_HUDChromeColorRGBA[1] * INV255));
    m_MeshHolder.SetUserFloat(2,
        (float)((double)g_HUDChromeColorRGBA[2] * INV255));
    m_MeshHolder.SetUserFloat(4,
        (float)((double)g_HUDChromeColorRGBA[3] * INV255));
    m_MeshHolder.SubmitWin3DEngineInstance(Win3DGetCamera(), 0, 1.0f, 0);
    Win3DDisable(WIN3D_DEPTH_TEST);
}

void CWinControl::SetHiddenWithChildren(bool hide)
{
    // FUN_005a0c30.
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        CWinControl* const asControl = child->AsWinControl();
        if (asControl != nullptr)
        {
            asControl->SetProperty(WIN_PROP_HIDE, hide ? 1u : 0u, 0);
        }
    }
    if (hide)
        HideAndDeactivate();
    else
        ShowAndActivate();
}

bool CWinControl::MouseEvent(Win3DMouseEvent const* event)
{
    // FUN_005a0650: a capturing control takes every left-button event; otherwise the event
    // is taken when the cached mouse ray hits this control.
    if (m_Captured != 0 && event->Button == WIN3D_MOUSE_LEFT)
        return true;
    Vector ray;
    return HitTest(Win3DGetMouseRay(&ray));
}

bool CWinControl::ProcessMessage(unsigned msg, unsigned /*A*/, unsigned /*B*/)
{
    // FUN_005a0840.
    if (msg == WIN_MSG_SHOW)
    {
        if (m_Parent != nullptr)
            SetPosition(&m_Parent->GetPosition());
        ShowAndActivate();
        return true;
    }
    if (msg == WIN_MSG_HIDE)
    {
        HideAndDeactivate();
        return true;
    }
    return false;
}

void CWinControl::DataViewSlot0(unsigned /*A*/, unsigned /*B*/)
{
    // LAB_0053aaa0.
}

void CWinControl::DataViewSlot1(unsigned /*A*/)
{
    // FUN_0053e4a0.
}

void CWinControl::LoadINI(char const* path)
{
    // LAB_0059fd10.
    INIReader ini;
    if (!ini.Open(path, false) || !ini.FindHeader("BaseFrame") || !ini.IsHeader("BaseFrame"))
        return;

    while (ini.ReadValue())
    {
        if (ini.IsValue("behavior"))
            continue;
        if (ini.IsValue("mesh"))
        {
            SetMesh(ini.GetValueString(), 0);
            continue;
        }
        if (ini.IsValue("offset"))
        {
            float const y = ini.GetValueFloat(1);
            float const x = ini.GetValueFloat(0);
            float const z = ini.GetValueFloat(2);
            m_Offset = {x, y, z};
            if (!m_MeshHolder.HasInstance())
                continue;

            Vector placed;
            placed.z = m_Offset.z + m_Placement.translation.z;
            placed.y = m_Offset.y + m_Placement.translation.y;
            placed.x = m_Offset.x + m_Placement.translation.x;
            SetInstancePositionAndUpdate(m_MeshHolder.GetEngineInstance(), &placed);
            continue;
        }
        if (ini.IsValue("subcontrol"))
            continue;
        if (ini.IsValue("mouse_size"))
        {
            float const y = ini.GetValueFloat(1);
            float const x = ini.GetValueFloat(0);
            float const z = ini.GetValueFloat(2);
            m_HalfExtents = {x, y, z};
            continue;
        }
        if (ini.IsValue("no_z_enable"))
        {
            m_NoZEnable = (ini.GetValueFloat(0) != 0.0) ? 1 : 0;
            continue;
        }
        if (ini.IsValue("z_order"))
        {
            m_DrawLayer = (unsigned)(int)ini.GetValueFloat(0);
            continue;
        }
        if (ini.IsValue("tooltip"))
            m_ToolTipIDs = (int)ini.GetValueFloat(0);
    }

    // Every further section names a child; its class_name value picks the factory.
    while (ini.ReadHeader())
    {
        char sectionName[0x100];
        strcpy(sectionName, ini.GetHeaderPtr());
        while (ini.ReadValue())
        {
            if (ini.IsValue("class_name"))
            {
                WinFactoryCreate(sectionName, ini.GetValueString(), this, &ini);
                break;
            }
        }
    }
}

void CWinControl::SaveINI(FILE* /*File*/)
{
    // FUN_0053e4a0.
}

void CWinControl::Slot30(unsigned /*A*/)
{
    // FUN_0053e4a0.
}

void CWinControl::SetOffset(float x, float y, float z)
{
    // FUN_005a0250.
    Vector delta;
    delta.x = x - m_Offset.x;
    delta.y = y - m_Offset.y;
    delta.z = z - m_Offset.z;
    m_Offset = {x, y, z};
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        CWinControl* const childControl = child->AsWinControl();
        if (childControl != nullptr)
            childControl->AddAttachOffset(&delta);
    }
    if (m_Parent != nullptr)
        SetPosition(&m_Parent->GetPosition());
    else
        SetPosition(&m_Placement.translation);
}

void CWinControl::CaptureMouse()
{
    // FUN_005a0300.
    if (m_Captured != 0)
        return;
    m_Captured = 1;
    CWin3D::PushCapture(this);
}

void CWinControl::ReleaseMouse()
{
    // FUN_005a0320.
    if (m_Captured == 0)
        return;
    m_Captured = 0;
    CWin3D::RemoveCapture(this);
}

void CWinControl::ShowToolTip()
{
    // FUN_005a0530: the hover record's key (+0x00, compared by FUN_004bdea0 against the
    // ToolTip's +0xf4) is this control. Retail leaves the world position / half extents
    // (+0x48..+0x5f) as stack garbage; the port zeroes them.
    ToolTipHoverInfo info;
    info.AuxField = 0;                // +0x44
    info.Live = 0;                   // +0x60
    info.IDs = (int)reinterpret_cast<intptr_t>(this); // +0x00
    info.IDsAlt = m_ToolTipIDs;         // +0x04 <- +0xcc
    NNToolTipFeedHover(&info);        // FUN_004be370
}

void CWinControl::RefreshAttachment()
{
    // FUN_005a09d0: last, the PARENT (not this) is re-placed at its own position, which moves
    // this control along with its siblings.
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        CWinControl* const childControl = child->AsWinControl();
        if (childControl != nullptr)
            childControl->RefreshAttachment();
    }
    if (m_Parent != nullptr)
    {
        SetIdentity3X3(&m_AttachXform.rotation);
        m_AttachXform.translation.z = 0.0f;
        m_AttachXform.translation.y = 0.0f;
        m_AttachXform.translation.x = 0.0f;
        CWinControl* const parentControl = m_Parent->AsWinControl();
        if (parentControl != nullptr)
            m_Attached = parentControl->GetHardpointTransform(m_HardpointName, &m_AttachXform)
                            ? 1
                            : 0;
    }
    if (m_Parent != nullptr)
        m_Parent->SetPosition(&m_Parent->GetPosition());
}

bool CWinControl::GetHardpointTransform(char const* name, Transform* outXform)
{
    // FUN_005a0a70 (RET 8). *OutXform is 3x3 orientation then position; the position always has
    // +0xa8 added.
    if (m_MeshHolder.HasInstance())
    {
        const ArchetypeIndex archetype = DALib::g_Engine->GetInstanceArchetype(m_MeshHolder.GetEngineInstance());
        DALib::g_Engine->ReleaseHandle(archetype);
        NameKey key;
        key.Name = name;
        key.CRC = DACOM_CRC::GetCRC32(name);
        HardpointInfo hardpoint;
        if ((unsigned char)DALib::g_Hardpoint->GetHardpoint(archetype, &key, &hardpoint) != 0)
        {
            Transform local;
            local.rotation = hardpoint.Orient;
            local.translation = hardpoint.Position;
            *outXform = local;
            outXform->translation.x = m_Offset.x + outXform->translation.x;
            outXform->translation.y = m_Offset.y + outXform->translation.y;
            outXform->translation.z = m_Offset.z + outXform->translation.z;
            return true;
        }
    }
    SetIdentity3X3(&outXform->rotation);
    outXform->translation.z = 0.0f;
    outXform->translation.y = 0.0f;
    outXform->translation.x = 0.0f;
    outXform->translation.x = m_Offset.x + outXform->translation.x;
    outXform->translation.y = m_Offset.y + outXform->translation.y;
    outXform->translation.z = m_Offset.z + outXform->translation.z;
    return false;
}

CWinControl* CWinControl::FindChild(char const* childName)
{
    // FUN_005a0bc0.
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        if (strcmp(child->GetName(), childName) == 0)
            return child->AsWinControl();
    }
    return nullptr;
}

void CWinControl::SetMesh(char const* path, char const* materialPath)
{
    // FUN_0059fbd0 (RET 8). A bound instance of the same path (stricmp) is left alone.
    if (HasInstance(this) && _stricmp(m_MeshPath, path) == 0)
        return;
    strcpy(m_MeshPath, path);
    m_MeshHolder.ReleaseWithAnim();
    if (path[0] != '\0')
        m_MeshHolder.LoadFromPath(path, materialPath, false);
    if (HasInstance(this))
    {
        Transform xform;
        SetIdentity3X3(&xform.rotation);
        xform.translation.x = m_Offset.x + m_Placement.translation.x;
        xform.translation.y = m_Offset.y + m_Placement.translation.y;
        xform.translation.z = m_Offset.z + m_Placement.translation.z;
        DALib::g_Engine->SetInstanceMatrix(m_MeshHolder.GetEngineInstance(), &xform);
        DALib::g_Engine->UpdateInstance(m_MeshHolder.GetEngineInstance(), 0, nullptr);
    }
    RefreshAttachment();
}

void CWinControl::PostDraw()
{
    // FUN_00401e90.
}

void CWinControl::GetAttachOrientation(Matrix* outOrientation)
{
    // FUN_005a1670.
    if (m_Parent != nullptr && m_Attached != 0 && m_Parent->AsWinControl() != nullptr)
    {
        *outOrientation = m_AttachXform.rotation;
        return;
    }
    Matrix identity;
    SetIdentity3X3(&identity);
    *outOrientation = identity;
}

void CWinControl::GetAttachPosition(Vector* outPosition)
{
    // FUN_005a1750.
    if (m_Parent != nullptr && m_Attached != 0 && m_Parent->AsWinControl() != nullptr)
    {
        *outPosition = m_AttachXform.translation;
        return;
    }
    *outPosition = {0.0f, 0.0f, 0.0f};
}

intptr_t CWinControl::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // FUN_005a13c0 (RET 0xc), jump table 0x005a1638 over Msg - 1.
    switch (msg)
    {
    case WIN_PROP_HIDE:
        if (a == 1)
            HideAndDeactivate();
        else
            ShowAndActivate();
        return 1;
    case WIN_PROP_DISABLE:
        m_Flags = (unsigned char)((m_Flags & ~WIN3D_ACTIVE) | (a == 0 ? 1 : 0));
        return 1;
    case WIN_PROP_TOOL_TIP:
        m_ToolTipIDs = (int)a;
        return 1;
    case WIN_PROP_MESH:
        SetMesh(reinterpret_cast<char const*>(a), reinterpret_cast<char const*>(b));
        return 1;
    case WIN_PROP_POSITION:
        SetPosition(reinterpret_cast<Vector const*>(a));
        return 1;
    case WIN_PROP_OFFSET:
    {
        float const* const newOffset = reinterpret_cast<float const*>(a);
        m_Offset = {newOffset[0], newOffset[1], newOffset[2]};
        if (!HasInstance(this))
            return 0;

        Vector placed;
        if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
        {
            placed.x = m_Offset.x + m_Placement.translation.x;
            placed.y = m_Offset.y + m_Placement.translation.y;
            placed.z = m_Offset.z + m_Placement.translation.z;
        }
        else
        {
            placed = m_Placement.translation;
        }
        SetInstancePositionAndUpdate(m_MeshHolder.GetEngineInstance(), &placed);
        return 0;
    }
    case WIN_PROP_GET_OFFSET:
    {
        float* const out = reinterpret_cast<float*>(a);
        out[0] = m_Offset.x;
        out[1] = m_Offset.y;
        out[2] = m_Offset.z;
        return 0;
    }
    case WIN_PROP_ORIENTATION:
        if (HasInstance(this))
        {
            Transform xform;
            xform.rotation = *reinterpret_cast<Matrix const*>(a);
            xform.translation.x = m_Placement.translation.x + m_Offset.x;
            xform.translation.y = m_Placement.translation.y + m_Offset.y;
            xform.translation.z = m_Placement.translation.z + m_Offset.z;
            DALib::g_Engine->SetInstanceMatrix(m_MeshHolder.GetEngineInstance(), &xform);
            DALib::g_Engine->UpdateInstance(m_MeshHolder.GetEngineInstance(), 0, nullptr);
        }
        return 1;
    case WIN_PROP_FLAG2D2:
        m_Field2d2 = (a != 0) ? 1 : 0;
        return 1;
    case WIN_PROP_GET_INSTANCE:
        return (intptr_t)m_MeshHolder.GetEngineInstance();
    case WIN_PROP_GET_MESH_PATH:
        strncpy(reinterpret_cast<char*>(a), m_MeshPath, (size_t)b);
        return 0;
    default:
        return 0;
    }
}

void CWinControl::AddAttachOffset(Vector const* delta)
{
    // FUN_005a1380.
    m_AttachXform.translation.x = m_AttachXform.translation.x + delta->x;
    m_AttachXform.translation.y = delta->y + m_AttachXform.translation.y;
    m_AttachXform.translation.z = delta->z + m_AttachXform.translation.z;
}

bool CWinControl::NameEquals(char const* otherName)
{
    // FUN_00585090.
    return strcmp(GetName(), otherName) == 0;
}

// Retail DAT_0067dd14 -- WINFACTORY<WinControl> static (initializer LAB_0059f830, atexit
// LAB_0059f850; Create FUN_005a1a20).
CWinfactory<CWinControl> g_WinControlFactory("WinControl");
