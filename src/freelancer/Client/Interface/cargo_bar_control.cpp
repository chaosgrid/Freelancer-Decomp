// CargoBarControl: drawing and properties of the hold bar. Declared in cargo_bar_control.h.
//
// Retail: freelancer.exe, class CargoBarControl.

#include "Interface/cargo_bar_control.h"

#include "Common/Fonts/ids_strings.h"      // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "NeuroNet/Controls/nn_ui_pulse.h"      // g_HUDChromeColorRGBA (DAT_00679bb4)
#include "Space/Environment/star_sphere.h"      // Win3DBindModelview (FUN_00422690)
#include "Interface/tooltip_hover.h"    // ToolTipHoverInfo, NNToolTipFeedHover (FUN_004be370)
#include "Interface/win3d_engine_submit.h" // Win3DRayHitsAABBHalfExtents (FUN_005a1130)
#include "Interface/win3d_immediate.h"
#include "Interface/win_factory.h"

#include "common_csys.h"      // Acquire3DMathEngine (FUN_005b73e0)
#include "common_ini.h"
#include "x86math.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

CWinfactory<CCargoBarControl> g_CargoBarControlFactory("CargoBarControl");

namespace
{
    // DAT_00679b4c -- SetOrientation's lazily acquired 3DMathEngine.
    CI3DMathEngine* g_CargoBarMath = nullptr;

    void SetIdentity9(Matrix* m)
    {
        MatrixSetIdentity(*m);
    }
} // namespace

// The start values after the ToolTipHoverInfo constructor. Retail leaves +0x48..+0x5f as
// stack garbage; the port's constructor zeroes them.
void ToolTipHoverInit(ToolTipHoverInfo* info)
{
    info->m_IDs = -1;
    info->m_IDsAlt = 0;
    info->m_AuxField = 0;
    info->m_Live = 0;
}

// FUN_004142a0(Length + 1) then wcsncpy + NUL.
void ToolTipHoverSetCaption(ToolTipHoverInfo* info, wchar_t const* text)
{
    unsigned const length = (unsigned)wcslen(text);
    unsigned const need = length + 1;
    if (need > info->m_CaptionCapacity)
    {
        if (info->m_CaptionW != nullptr)
        {
            info->m_CaptionW = static_cast<wchar_t*>(realloc(info->m_CaptionW, need * sizeof(wchar_t)));
        }
        else
        {
            info->m_CaptionW = static_cast<wchar_t*>(malloc(need * sizeof(wchar_t)));
            info->m_CaptionW[0] = L'\0';
        }
        info->m_CaptionCapacity = need;
    }
    wcsncpy(info->m_CaptionW, text, length);
    info->m_CaptionW[length] = L'\0';
}

// FUN_00444ee0, the record's destructor: the Font::String at +0x10, then the caption buffer at
// +0x08. Runs as ~ToolTipHoverInfo, so the stack records below need no teardown call.
void ToolTipHoverInfo::Destroy()
{
    m_Text.Destroy();
    if (m_CaptionW != nullptr)
    {
        free(m_CaptionW);
        m_CaptionW = nullptr;
        m_CaptionCapacity = 0;
    }
}

namespace
{

    // One filled quad in the current colour, z = 0, in the vertex order of every quad in Draw.
    void DrawBarQuad(float x0, float y0, float width, float height)
    {
        Win3DBegin(WIN3D_QUADS);
        float const x1 = x0 + width;
        float const y1 = y0 + height;
        Win3DVertex3f(x0, y0, 0.0f);
        Win3DVertex3f(x1, y0, 0.0f);
        Win3DVertex3f(x1, y1, 0.0f);
        Win3DVertex3f(x0, y1, 0.0f);
        Win3DEnd();
    }
}

CCargoBarControl::CCargoBarControl()
{
    // FUN_0055e930, in store order.
    m_Color[3] = 0;
    m_Color[2] = 0;
    m_Color[1] = 0;
    m_Color[0] = 0;
    m_HighlightColor[3] = 0;
    m_HighlightColor[2] = 0;
    m_HighlightColor[1] = 0;
    m_HighlightColor[0] = 0;
    m_Capacity = 0.0f;
    m_Used = 0.0f;
    m_TailSegment = 0.0f;
    m_HeadSegment = 0.0f;
    m_Horizontal = 0;
    m_Hovered = 0;
    m_Field34b = 0;
    m_ToolTip = 0;
    m_ToolTip2IDs = 0;
    m_Border = 1;
    m_Show = 1;
    // After the vptrs the segment colour becomes 0xff,0xff,0,0xff.
    m_HighlightColor[2] = 0;
    m_HighlightColor[0] = 0xff;
    m_HighlightColor[1] = 0xff;
    m_HighlightColor[3] = 0xff;
    Pad34e[0] = 0;
    Pad34e[1] = 0;
}

int CCargoBarControl::GetHitPriority()
{
    // LAB_0055e9e0.
    return 0x64;
}

void CCargoBarControl::RefreshAttachment()
{
    // FUN_00401e90 (empty): the bar does not re-attach to a hardpoint.
}

void CCargoBarControl::GetAttachOrientation(Matrix* outOrientation)
{
    // LAB_0055ea20 (RET 4). Retail also returns the out pointer; the port's slot is void.
    Matrix identity;
    SetIdentity9(&identity);
    Matrix const* source = &identity;
    if (parent != nullptr && parent->AsWinControl() != nullptr)
        source = &m_AttachOrientation;
    *outOrientation = *source;
}

void CCargoBarControl::GetAttachPosition(Vector* outPosition)
{
    // FUN_0055eaf0 (RET 4).
    if (parent != nullptr && parent->AsWinControl() != nullptr)
    {
        *outPosition = m_AttachPosition;
        return;
    }
    *outPosition = {0.0f, 0.0f, 0.0f};
}

bool CCargoBarControl::Create(CWin3D* newParent, void* data)
{
    // LAB_0055eb40 (RET 8): Win3D's Create, then the INI keys.
    bool const result = CWin3D::Create(newParent, nullptr);
    INIReader* const ini = static_cast<INIReader*>(data);
    if (ini == nullptr || !result)
        return result;

    while (ini->ReadValue())
    {
        if (ini->IsValue("mesh"))
        {
            SetMesh(ini->GetValueString(), 0);
        }
        // "offset" is tested even after "mesh" matched.
        if (ini->IsValue("offset"))
        {
            float const y = (float)ini->GetValueFloat(1);
            float const x = (float)ini->GetValueFloat(0);
            float const z = (float)ini->GetValueFloat(2);
            m_Offset = {x, y, z};
            continue;
        }
        if (ini->IsValue("hardpoint"))
        {
            // The NEW parent's hardpoint; neither +0x1d0 nor +0x328 is written.
            SetIdentity9(&m_AttachOrientation);
            m_AttachPosition.z = 0.0f;
            m_AttachPosition.y = 0.0f;
            m_AttachPosition.x = 0.0f;
            if (newParent == nullptr)
                continue;
            CWinControl* const parentControl = newParent->AsWinControl();
            if (parentControl == nullptr)
                continue;
            parentControl->GetHardpointTransform(ini->GetValueString(), &m_AttachXform);
            continue;
        }
        if (ini->IsValue("mouse_size"))
        {
            float const y = (float)ini->GetValueFloat(1);
            float const x = (float)ini->GetValueFloat(0);
            float const z = (float)ini->GetValueFloat(2);
            m_HalfExtents = {x, y, z};
            continue;
        }
        if (ini->IsValue("horizontal"))
        {
            m_Horizontal = (ini->GetValueFloat(0) != 0.0) ? 1 : 0;
            continue;
        }
        if (ini->IsValue("tooltip"))
        {
            m_ToolTip = (ini->GetValueFloat(0) != 0.0) ? 1 : 0;
            continue;
        }
        if (ini->IsValue("tooltip2"))
        {
            m_ToolTip2IDs = (int)ini->GetValueFloat(0);
            m_ToolTip = 1;
            continue;
        }
        if (ini->IsValue("color"))
        {
            // Components 2, 1, 0 are read first, then 3.
            double const v2 = ini->GetValueFloat(2);
            double const v1 = ini->GetValueFloat(1);
            double const v0 = ini->GetValueFloat(0);
            unsigned char rgba[4];
            rgba[0] = (unsigned char)(int)v0;
            rgba[1] = (unsigned char)(int)v1;
            rgba[2] = (unsigned char)(int)v2;
            rgba[3] = (unsigned char)(int)ini->GetValueFloat(3);
            memcpy(m_Color, rgba, sizeof(m_Color));
            continue;
        }
        if (!ini->IsValue("color_highlight"))
            continue;

        double const v2 = ini->GetValueFloat(2);
        double const v1 = ini->GetValueFloat(1);
        double const v0 = ini->GetValueFloat(0);
        unsigned char rgba[4];
        rgba[0] = (unsigned char)(int)v0;
        rgba[1] = (unsigned char)(int)v1;
        rgba[2] = (unsigned char)(int)v2;
        rgba[3] = (unsigned char)(int)ini->GetValueFloat(3);
        memcpy(m_HighlightColor, rgba, sizeof(m_HighlightColor));
    }
    return result;
}

void CCargoBarControl::Init(char const* meshPath, Vector const* newOffset, char const* hardpoint,
                           Vector const* newHalfExtents, unsigned char newHorizontal,
                           int newToolTip2IDs, unsigned newColor, unsigned newHighlightColor)
{
    // FUN_0055ee80 (RET 0x20).
    SetMesh(meshPath, 0);
    m_Offset = *newOffset;
    if (hardpoint != nullptr)
    {
        SetIdentity9(&m_AttachOrientation);
        m_AttachPosition.z = 0.0f;
        m_AttachPosition.y = 0.0f;
        m_AttachPosition.x = 0.0f;
        if (parent != nullptr)
        {
            CWinControl* const parentControl = parent->AsWinControl();
            if (parentControl != nullptr)
                parentControl->GetHardpointTransform(hardpoint, &m_AttachXform);
        }
    }
    m_HalfExtents = *newHalfExtents;
    m_Horizontal = newHorizontal;
    m_ToolTip2IDs = newToolTip2IDs;
    m_ToolTip = (newToolTip2IDs != 0) ? 1 : 0;
    memcpy(m_Color, &newColor, sizeof(m_Color));
    memcpy(m_HighlightColor, &newHighlightColor, sizeof(m_HighlightColor));
}

void CCargoBarControl::Draw()
{
    // LAB_0055ef60.
    if (m_Show == 0)
        return;

    CWinControl::Draw();

    Transform matrix;
    matrix.rotation = m_Orientation;
    matrix.translation.x = m_Position.x + m_Offset.x;
    matrix.translation.y = m_Position.y + m_Offset.y;
    matrix.translation.z = m_Position.z + m_Offset.z;
    Win3DBindModelview(nullptr, &matrix);
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DDisable(WIN3D_DEPTH_TEST);

    unsigned char chrome[4];
    memcpy(chrome, g_HUDChromeColorRGBA, sizeof(chrome));
    unsigned char segment[4];
    memcpy(segment, m_HighlightColor, sizeof(segment));

    // Nothing but the border when Capacity == 0.
    if (m_Capacity != 0.0f)
    {
        float const width2 = m_HalfExtents.x + m_HalfExtents.x;
        float const height2 = m_HalfExtents.y + m_HalfExtents.y;

        if (m_Horizontal != 0)
        {
            if (width2 != 0.0f)
            {
                // The head segment from the left edge.
                float headLength = 0.0f;
                if (m_HeadSegment != 0.0f)
                {
                    headLength = m_HeadSegment / m_Capacity * width2;
                    Win3DColor4Ub(segment[0], segment[1], segment[2], 0xff);
                    DrawBarQuad(-m_HalfExtents.x, -m_HalfExtents.y, headLength, height2);
                }

                // The tail segment ends at Used. Unlike the head, it scales through a double
                // reciprocal, as retail.
                double const inverse = 1.0 / m_Capacity;
                float const usedLength = (float)(inverse * m_Used * width2);
                float tailLength = 0.0f;
                if (m_TailSegment != 0.0f)
                {
                    tailLength = (float)(inverse * m_TailSegment * width2);
                    Win3DColor4Ub(segment[0], segment[1], segment[2], 0xff);
                    float const tailStart = usedLength - m_HalfExtents.x - tailLength;
                    DrawBarQuad(tailStart, -m_HalfExtents.y, tailLength, height2);
                }

                float const fillLength = usedLength - headLength - tailLength;
                Win3DColor4Ub(m_Color[0], m_Color[1], m_Color[2], m_Color[3]);
                DrawBarQuad(headLength - m_HalfExtents.x, -m_HalfExtents.y, fillLength, height2);
            }
        }
        else if (height2 != 0.0f)
        {
            // The same bottom-up along y, full width across.
            float headLength = 0.0f;
            if (m_HeadSegment != 0.0f)
            {
                headLength = m_HeadSegment / m_Capacity * height2;
                Win3DColor4Ub(segment[0], segment[1], segment[2], 0xff);
                DrawBarQuad(-m_HalfExtents.x, -m_HalfExtents.y, width2, headLength);
            }

            double const inverse = 1.0 / m_Capacity;
            float const usedLength = (float)(inverse * m_Used * height2);
            float tailLength = 0.0f;
            if (m_TailSegment != 0.0f)
            {
                tailLength = (float)(inverse * m_TailSegment * height2);
                Win3DColor4Ub(segment[0], segment[1], segment[2], 0xff);
                float const tailStart = usedLength - m_HalfExtents.y - tailLength;
                DrawBarQuad(-m_HalfExtents.x, tailStart, width2, tailLength);
            }

            float const fillLength = usedLength - headLength - tailLength;
            Win3DColor4Ub(m_Color[0], m_Color[1], m_Color[2], m_Color[3]);
            DrawBarQuad(-m_HalfExtents.x, headLength - m_HalfExtents.y, width2, fillLength);
        }
    }

    if (m_Border != 0)
    {
        Win3DColor4Ub(chrome[0], chrome[1], chrome[2], chrome[3]);
        Win3DBegin(WIN3D_LINE_LOOP);
        Win3DVertex3f(-m_HalfExtents.x, -m_HalfExtents.y, 0.0f);
        Win3DVertex3f(m_HalfExtents.x, -m_HalfExtents.y, 0.0f);
        Win3DVertex3f(m_HalfExtents.x, m_HalfExtents.y, 0.0f);
        Win3DVertex3f(-m_HalfExtents.x, m_HalfExtents.y, 0.0f);
        Win3DEnd();
    }

    PostDraw();
}

void CCargoBarControl::SetPosition(Vector const* newPosition)
{
    // LAB_0055f5a0 (RET 4): WinControl's with the attach position added.
    Vector attach;
    GetAttachPosition(&attach);
    Vector placed;
    placed.x = attach.x + newPosition->x;
    placed.y = attach.y + newPosition->y;
    placed.z = attach.z + newPosition->z;
    CWinControl::SetPosition(&placed);
}

void CCargoBarControl::SetOrientation(Matrix const* newOrientation)
{
    // LAB_0055f5f0 (RET 4): WinControl's on NewOrientation * the attach orientation.
    Matrix attach;
    GetAttachOrientation(&attach);
    if (g_CargoBarMath == nullptr)
        g_CargoBarMath = Acquire3DMathEngine();
    Matrix product;
    g_CargoBarMath->MulMatrix(product, *newOrientation, attach);
    Matrix copy;
    copy = product;
    CWinControl::SetOrientation(&copy);
}

void CCargoBarControl::Update()
{
    // LAB_0055f660.
    if (m_ToolTip != 0 && m_Hovered != 0)
    {
        if (m_ToolTip2IDs != 0)
        {
            // "<IDS> used/capacity", keyed by this control.
            int const usedCount = (int)m_Used;
            int const capacityCount = (int)m_Capacity;
            wchar_t name[0x100];
            GetIDsStringWWithRawFallback((unsigned)m_ToolTip2IDs, name, 0xff);
            wchar_t text[0x100];
            swprintf(text, 0x100, L"%s %d/%d", name, usedCount, capacityCount);
            ToolTipHoverInfo info;
            ToolTipHoverInit(&info);
            ToolTipHoverSetCaption(&info, text);
            info.m_IDs = (int)reinterpret_cast<intptr_t>(this);
            info.m_IDsAlt = 0;
            NNToolTipFeedHover(&info);
        }
        else if (m_ToolTipIDs != 0)
        {
            // The plain tooltip id, which is also the record's key.
            ToolTipHoverInfo info;
            ToolTipHoverInit(&info);
            info.m_IDsAlt = m_ToolTipIDs;
            info.m_IDs = m_ToolTipIDs;
            NNToolTipFeedHover(&info);
        }
        else
        {
            // "used/capacity", keyed by this control.
            int const usedCount = (int)m_Used;
            int const capacityCount = (int)m_Capacity;
            wchar_t text[0x100];
            swprintf(text, 0x100, L"%d/%d", usedCount, capacityCount);
            ToolTipHoverInfo info;
            ToolTipHoverInit(&info);
            ToolTipHoverSetCaption(&info, text);
            info.m_IDs = (int)reinterpret_cast<intptr_t>(this);
            info.m_IDsAlt = 0;
            NNToolTipFeedHover(&info);
        }
    }

    CWin3D::Update();
}

void CCargoBarControl::MouseEnter(Vector const* ray)
{
    // FUN_0055fa00 (RET 4): the parent WinControl hears 0x2c with this.
    (void)ray;
    m_Hovered = 1;
    if (parent == nullptr)
        return;
    CWinControl* const parentControl = parent->AsWinControl();
    if (parentControl == nullptr)
        return;
    parentControl->SetProperty(WIN_NOTIFY_HIGHLIGHT, reinterpret_cast<uintptr_t>(AsWinControl()), 0);
}

void CCargoBarControl::MouseLeave(Vector const* ray)
{
    // FUN_0055fa40 (RET 4).
    (void)ray;
    m_Hovered = 0;
    if (parent == nullptr)
        return;
    CWinControl* const parentControl = parent->AsWinControl();
    if (parentControl == nullptr)
        return;
    parentControl->SetProperty(WIN_NOTIFY_UNHIGHLIGHT, reinterpret_cast<uintptr_t>(AsWinControl()), 0);
}

bool CCargoBarControl::HitTest(Vector const* ray)
{
    // LAB_0055fa80 (RET 4). Unlike WinControl's there is no instance transform, no hit offset
    // and no parent notification.
    Transform xform;
    xform.rotation = m_Orientation;
    xform.translation.x = m_Position.x + m_Offset.x;
    xform.translation.y = m_Position.y + m_Offset.y;
    xform.translation.z = m_Position.z + m_Offset.z;
    return Win3DRayHitsAABBHalfExtents(&m_HalfExtents, &xform, ray);
}

intptr_t CCargoBarControl::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_0055fb00 (RET 0xc): every case returns 0; nothing is forwarded to WinControl.
    switch (msg)
    {
    case WIN_PROP_HIDE:
        if (a != 0)
            m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        else
            m_Flags = (unsigned char)(m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        break;
    case WIN_PROP_DISABLE:
        m_Show = (a == 0) ? 1 : 0;
        break;
    case WIN_PROP_TOOL_TIP:
        m_ToolTipIDs = (int)a;
        m_ToolTip = (a != 0) ? 1 : 0;
        break;
    case WIN_PROP_RENDER_FLAGS:
        m_Border = ((a & 0xffff0000) != 0) ? 0 : 1;
        break;
    case WIN_NOTIFY_HIGHLIGHT:
        m_Field34b = 1;
        break;
    case WIN_NOTIFY_UNHIGHLIGHT:
        m_Field34b = 0;
        break;
    case BAR_PROP_COLOUR:
        memcpy(m_Color, &a, sizeof(m_Color));
        break;
    case BAR_PROP_FILL:
        // The arguments convert as unsigned.
        m_Capacity = (float)(unsigned)a;
        m_Used = (float)(unsigned)b;
        break;
    case BAR_PROP_SEGMENTS:
        m_TailSegment = (float)(unsigned)a;
        m_HeadSegment = (float)(unsigned)b;
        break;
    default:
        break;
    }
    return 0;
}

CCargoBarControl* CWinControl::CreateCargoBarControl(char const* name, char const* meshPath,
                                                   Vector const* newOffset, char const* hardpoint,
                                                   Vector const* newHalfExtents,
                                                   unsigned char horizontal, int toolTip2IDs,
                                                   unsigned color, unsigned highlightColor)
{
    // FUN_005a1080 (RET 0x24).
    CWin3D* const created = WinFactoryCreate(name, "CargoBarControl", this, nullptr);
    if (created != nullptr)
    {
        static_cast<CCargoBarControl*>(created)->Init(meshPath, newOffset, hardpoint,
                                                     newHalfExtents, horizontal, toolTip2IDs,
                                                     color, highlightColor);
    }
    return static_cast<CCargoBarControl*>(created);
}
