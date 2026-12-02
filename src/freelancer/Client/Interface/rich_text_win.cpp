// BaseRichTextWin, RichTextWin and RichTextEditWin: laying a RenderDisplayList out into a GDI
// memory DC, uploading it as an image, drawing it, and the edit window's keys and caret.
// Declared in rich_text_win.h.
//
// Retail: freelancer.exe, Client\...\RichDisplay.cpp.

#include "Interface/rich_text_win.h"

#include "Interface/fl_ime_input_box.h"
#include "Core/globals.h"
#include "Interface/event_handler.h"
#include "Common/Fonts/ids_rdl.h"
#include "Common/Graphics/pixel_format.h"   // PixelFormatFromD3D / PixelFormatFind
#include "Common/Graphics/screen_quad_state.h"   // ScreenQuadDrawBigImageTile
#include "Space/Environment/star_sphere.h"
#include "Interface/UIPage/ui_page_desc.h"
#include "Interface/UIPage/ui_scroll.h"
#include "Interface/win3d_immediate.h"
#include "Interface/win_factory.h"

#include "DALib.h"
#include "common_csys.h"
#include "dacom.h"
#include "dacom_iids.h"
#include "ximage.h"
#include "render/IRenderPipeline.h"
#include "x86math.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>

namespace
{
    // .rdata 0x005e46a8.
    char const* const g_RichDisplayCpp = "E:\\FL\\Scratch\\Source\\Client\\Interface\\RichDisplay.cpp";

    // DAT_0067c480 -- the lazily acquired 3DMathEngine every RichDisplay function tests and
    // fills in place.
    CI3DMathEngine* g_RichTextMathEngine = nullptr;

    CI3DMathEngine* RichTextMathEngine()
    {
        if (g_RichTextMathEngine == nullptr)
            g_RichTextMathEngine = Acquire3DMathEngine();
        return g_RichTextMathEngine;
    }

    // DAT_00615174 -- "ScrollV_%d" serial, .data initial value 1.
    int g_ScrollVSerial = 1;

    // FUN_00579390 (thiscall on +0x3d4). The dtor and EnsureSurface inline the same body.
    void ReleaseRichTextSurface(RichTextSurface* surface)
    {
        if (surface->dc != nullptr)
        {
            if (surface->previousObject != nullptr)
                SelectObject(surface->dc, surface->previousObject);
            if (surface->bitmap != nullptr)
                DeleteObject(surface->bitmap);
            DeleteDC(surface->dc);
        }
        surface->height = -1;
        surface->width = -1;
        surface->previousObject = nullptr;
        surface->bitmap = nullptr;
        surface->dc = nullptr;
    }

    // Inlined twice in EnsureSurface (width, then height): a negative size becomes 1, zero stays
    // 0, a power of two stays itself, anything else rounds up to the next one.
    int RoundSurfaceSize(int size)
    {
        if (size < 0)
            return 1;
        int result = 1;
        int rest = size;
        if ((size & (size - 1)) == 0)
        {
            while (rest != 0)
            {
                rest >>= 1;
                result <<= 1;
            }
            return result >> 1;
        }
        while (rest != 0)
        {
            rest >>= 1;
            result <<= 1;
        }
        return result;
    }
}

// ---------------------------------------------------------------------------------------------
// BaseRichTextWin
// ---------------------------------------------------------------------------------------------

CBaseRichTextWin::CBaseRichTextWin()
{
    // FUN_005793e0.
    m_Surface.height = -1;
    m_Surface.width = -1;
    m_Surface.dc = nullptr;
    m_Surface.bitmap = nullptr;
    m_Surface.previousObject = nullptr;
    m_Image = nullptr;

    // The hover record is set up twice, as retail.
    m_HoverInfo.m_IDsAlt = 0;
    m_HoverInfo.m_IDs = -1;
    m_HoverInfo.m_AuxField = 0;
    m_HoverInfo.m_Live = 0;

    m_DebugWin = nullptr;
    m_DrawFrame = 0;
    m_SkipUpload = 0;
    // DAT_00615170: 00 ff 00 ff.
    m_FrameColor[0] = 0x00;
    m_FrameColor[1] = 0xff;
    m_FrameColor[2] = 0x00;
    m_FrameColor[3] = 0xff;
    m_ScrollY = 0;
    m_ScrollX = 0;
    m_Trc.SetOriginV(0);
    m_Trc.SetOriginH(0);
    m_ScrollBarH = nullptr;
    m_ScrollBarV = nullptr;
    m_AutoScrollbar = 0;
    m_ScrollBarWidth = 0.02f;
    m_ScrollBarGap = 0.002f;
    m_LayoutHeight = 0;
    m_Pitch = 0;
    m_AlignMode = RICH_ALIGN_SCROLL;
    m_NeverHit = 0;
    m_ToolTipEnabled = 0;

    // The second time the key ends as this control.
    m_HoverInfo.m_IDsAlt = 0;
    m_HoverInfo.m_IDs = -1;
    m_HoverInfo.m_AuxField = 0;
    if (m_HoverInfo.m_CaptionW != nullptr && m_HoverInfo.m_CaptionW[0] != L'\0')
        m_HoverInfo.m_CaptionW[0] = L'\0';
    m_HoverInfo.m_Live = 0;
    m_HoverInfo.m_IDs = (int)reinterpret_cast<intptr_t>(this);
    m_HoverInfo.m_IDsAlt = 0;

    m_KeepScrolledToEnd = 0;
    m_NormHeight = 0.0f;
    m_NormWidth = 0.0f;
    m_WorldRect[3] = 0.0f;
    m_WorldRect[2] = 0.0f;
    m_WorldRect[1] = 0.0f;
    m_WorldRect[0] = 0.0f;
    m_PixelHeight = 0;
    m_PixelWidth = 0;
    m_ScreenRect[3] = 0;
    m_ScreenRect[1] = 0;
    m_ScreenRect[2] = 0;
    m_ScreenRect[0] = 0;
    m_Alpha = 1.0f;
    m_AttachOffset.z = 0.0f;
    m_AttachOffset.y = 0.0f;
    m_AttachOffset.x = 0.0f;
    m_LayoutDirty = 1;
    m_SurfaceDirty = 1;
}

CBaseRichTextWin::~CBaseRichTextWin()
{
    // FUN_00579620. The DebugWindow branch (DestroyWindow, delete) is not ported: +0x32c is only
    // ever written null (see the header), so it never runs.

    // The hover record goes first in retail; it is torn down here because the port releases
    // the members below it by hand in this body. ~ToolTipHoverInfo then finds it empty.
    m_HoverInfo.Destroy();

    if (m_Image != nullptr)
    {
        m_Image->Release();
        m_Image = nullptr;
    }

    ReleaseRichTextSurface(&m_Surface);
}

bool CBaseRichTextWin::HitTest(Vector const* ray)
{
    // LAB_0057aa80 (RET 4). The y of the ray's point is rounded to float; the x difference
    // stays double.
    if (m_NeverHit != 0)
        return false;
    double const t = (double)position.z / ray->z;
    float const pointY = (float)(t * ray->y);
    double const deltaX = t * ray->x - position.x;
    if (deltaX < 0.0)
        return false;
    if (!(deltaX <= (double)m_WorldRect[2] - m_WorldRect[0]))
        return false;
    double const deltaY = (double)position.y - pointY;
    if (deltaY < 0.0)
        return false;
    if (!(deltaY <= (double)m_WorldRect[1] - m_WorldRect[3]))
        return false;
    return true;
}

void CBaseRichTextWin::SetPosition(Vector const* newPosition)
{
    // FUN_0057b0a0 (RET 4).
    Vector moved;
    moved.x = m_AttachOffset.x + newPosition->x;
    moved.y = m_AttachOffset.y + newPosition->y;
    moved.z = m_AttachOffset.z + newPosition->z;
    CWinControl::SetPosition(&moved);
}

bool CBaseRichTextWin::Create(CWin3D* newParent, void* /*Data*/)
{
    // FUN_0057a810 (RET 8). Win3D's Create always gets a null payload.
    bool const result = CWin3D::Create(newParent, nullptr);
    m_WorldRect[3] = 0.0f;
    m_WorldRect[2] = 0.0f;
    m_WorldRect[1] = 0.0f;
    m_WorldRect[0] = 0.0f;
    m_PixelHeight = 0;
    m_PixelWidth = 0;
    m_ScreenRect[3] = 0;
    m_ScreenRect[1] = 0;
    m_ScreenRect[2] = 0;
    m_ScreenRect[0] = 0;
    m_AttachOffset.z = 0.0f;
    m_AttachOffset.y = 0.0f;
    m_AttachOffset.x = 0.0f;
    m_LayoutDirty = 1;
    m_SurfaceDirty = 1;
    m_NormWidth = 0.4f;
    m_NormHeight = 0.3f;
    EnsureSurface();
    // Retail's DebugWindow window creation (class "RichDisplayDebugWindow", wndproc
    // LAB_0057a9c0) here is dead and not ported: +0x32c is always null.
    return result;
}

void CBaseRichTextWin::FeedToolTipIfHovered()
{
    // Inlined in three Update bodies in retail.
    if (m_ToolTipEnabled == 0)
        return;
    ToolTipHoverInfo* const info = GetToolTipHoverInfo();
    if (info == nullptr)
        return;
    Vector ray;
    Win3DGetMouseRay(&ray);
    if (HitTest(&ray))
        NNToolTipFeedHover(info);
}

void CBaseRichTextWin::Update()
{
    // FUN_0057b0e0.
    FeedToolTipIfHovered();
    CWin3D::Update();
}

void CBaseRichTextWin::UpdateInactive()
{
    // LAB_0057b140. The next sibling is read after the call.
    FeedToolTipIfHovered();
    CWin3D* child = childHead;
    while (child != nullptr)
    {
        if ((child->m_Flags & WIN3D_ACTIVE) == 0)
            child->UpdateInactive();
        child = child->nextSibling;
    }
}

void CBaseRichTextWin::Draw()
{
    // FUN_0057ab10.
    if ((m_Flags & WIN3D_VISIBLE) == 0)
        return;

    EnsureSurface();

    if ((m_SurfaceDirty != 0 || m_LayoutDirty != 0) && m_PixelWidth > 0 && m_PixelHeight > 0)
    {
        SelectClipRgn(m_Surface.dc, nullptr);
        RECT fill;
        fill.left = 0;
        fill.top = 0;
        fill.right = m_Surface.width;
        fill.bottom = m_Surface.height;
        HBRUSH const brush = CreateSolidBrush(0);
        FillRect(m_Surface.dc, &fill, brush);
        if (brush != nullptr)
            DeleteObject(brush);

        if (m_ScrollBarV != nullptr)
        {
            m_ScrollBarV->SetPage((float)m_PixelHeight);
            m_ScrollBarV->SetStep((float)(m_PixelHeight / 10));
        }

        RebuildLayoutIfDirty();

        switch (m_AlignMode)
        {
        case RICH_ALIGN_TOP:
            m_Trc.SetOriginV(0);
            m_Trc.SetOriginH(-m_ScrollX);
            break;
        case RICH_ALIGN_MIDDLE:
            m_Trc.SetOriginV((m_PixelHeight - m_LayoutHeight) / 2);
            m_Trc.SetOriginH(-m_ScrollX);
            break;
        case RICH_ALIGN_BOTTOM:
            m_Trc.SetOriginV(m_PixelHeight - m_LayoutHeight);
            m_Trc.SetOriginH(-m_ScrollX);
            break;
        default:
            break;
        }

        m_Trc.ResetToDefault();
        m_Trc.SetPosV(0);
        m_Trc.SetPosH(0);
        m_LayoutList.Execute(m_Trc, true);

        // Read the 16-bit DIB back out of the bitmap: deselect it, GetDIBits, reselect it.
        unsigned int const bufferBytes = (unsigned int)(m_Pitch * m_Surface.height);
        unsigned char* const buffer = static_cast<unsigned char*>(operator new(bufferBytes));
        struct DibInfo
        {
            BITMAPINFOHEADER header;
            RGBQUAD colors[1];
        };
        DibInfo info;
        memset(&info, 0, sizeof(info));
        info.header.biSize = 0x28;
        info.header.biWidth = m_Surface.width;
        info.header.biHeight = -m_Surface.height;
        info.header.biPlanes = 1;
        info.header.biBitCount = 0x10;
        info.header.biSizeImage = bufferBytes;
        SelectObject(m_Surface.dc, m_Surface.previousObject);
        int const lines = GetDIBits(m_Surface.dc, m_Surface.bitmap, 0,
                                    (UINT)m_Surface.height, buffer,
                                    reinterpret_cast<BITMAPINFO*>(&info), 0);
        SelectObject(m_Surface.dc, m_Surface.bitmap);

        // Every drawn (non-black) pixel gets the A1 bit.
        if (lines != 0)
        {
            unsigned char* row = buffer;
            for (int y = 0; y < m_Surface.height; ++y)
            {
                unsigned short* const pixels = reinterpret_cast<unsigned short*>(row);
                for (int x = 0; x < m_Surface.width; ++x)
                {
                    if (pixels[x] != 0)
                        pixels[x] = (unsigned short)(pixels[x] | 0x8000);
                }
                row += m_Pitch;
            }
        }

        if (m_SkipUpload == 0 && m_Image != nullptr)
        {
            // A1R5G5B5; the lookup's result is not tested.
            unsigned long format = (unsigned long)PixelFormatFromD3D(0);
            PixelFormatFind(&format, 0x10, 5, 5, 5, 1);
            Genresult const result = m_Image->SetFromBuffer(
                buffer, &format, (unsigned long)m_Surface.width,
                (unsigned long)m_Surface.height, (unsigned long)m_Pitch);
            if (result == 0)
                m_SurfaceDirty = 0;
            else
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_RichDisplayCpp, 0x5a1,
                      "Failed to set BigImage from a buffer.\n");
        }
        operator delete(buffer);
    }

    DrawStaticMesh();

    if (m_Image != nullptr)
    {
        m_Image->SetAlpha(m_Alpha);
        float const white[3] = {1.0f, 1.0f, 1.0f};
        m_Image->SetColor(white);
        RECT src;
        src.left = 0;
        src.top = 0;
        src.right = m_ScreenRect[2] - m_ScreenRect[0] + 1;
        src.bottom = m_ScreenRect[3] - m_ScreenRect[1] + 1;
        RECT dest;
        dest.left = m_ScreenRect[0];
        dest.top = m_ScreenRect[1];
        dest.right = m_ScreenRect[2] + 1;
        dest.bottom = m_ScreenRect[3] + 1;
        m_Image->Draw(&src, &dest);

        if (m_DrawFrame != 0)
        {
            Win3DDisable(WIN3D_DEPTH_TEST);
            Win3DDisable(WIN3D_CULL_FACE);
            DALib::g_Pipeline->SetRenderState(D3DRS_ZENABLE, 0);
            DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 0);
            DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
            Win3DBindModelview(nullptr, &placement);
            Win3DColor4Ubv(m_FrameColor);
            Win3DDisable(WIN3D_TEXTURE2D);
            Win3DBegin(WIN3D_LINE_LOOP);
            Win3DVertex3f(0.0f, 0.0f, 0.0f);
            Win3DVertex3f(m_NormWidth, 0.0f, 0.0f);
            Win3DVertex3f(m_NormWidth, -m_NormHeight, 0.0f);
            Win3DVertex3f(0.0f, -m_NormHeight, 0.0f);
            Win3DEnd();
            Win3DEnable(WIN3D_DEPTH_TEST);
            Win3DSetDepthWrite(1);
        }
    }

    DrawChildren();
    PostDraw();
}

bool CBaseRichTextWin::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // FUN_0057afd0 (RET 0xc). 0xf005 is a scrollbar's value change; A is the sender.
    if (msg == WIN_MSG_SCROLL)
    {
        if (a == (unsigned)reinterpret_cast<uintptr_t>(m_ScrollBarV))
        {
            int const originX = m_ScrollX;
            SetScrollOrigin(originX, (int)m_ScrollBarV->GetValue());
            return true;
        }
        if (a == (unsigned)reinterpret_cast<uintptr_t>(m_ScrollBarH))
        {
            int originY;
            switch (m_AlignMode)
            {
            case RICH_ALIGN_SCROLL:
                originY = m_ScrollY;
                break;
            case RICH_ALIGN_TOP:
                originY = 0;
                break;
            case RICH_ALIGN_MIDDLE:
                originY = -((m_PixelHeight - m_LayoutHeight) / 2);
                break;
            case RICH_ALIGN_BOTTOM:
                originY = m_LayoutHeight - m_PixelHeight;
                break;
            default:
                // Retail passes the message id itself here.
                originY = (int)msg;
                break;
            }
            SetScrollOrigin((int)m_ScrollBarH->GetValue(), originY);
            return true;
        }
    }
    return CWinControl::ProcessMessage(msg, a, b);
}

intptr_t CBaseRichTextWin::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_0057ebb0 (RET 0xc): property 6 is SetAttachOffset inlined.
    if (msg != WIN_PROP_OFFSET)
        return CWinControl::SetProperty(msg, a, b);
    SetAttachOffset(reinterpret_cast<Vector const*>(a));
    return 1;
}

bool CBaseRichTextWin::Relayout()
{
    // FUN_004b6c50.
    return true;
}

ToolTipHoverInfo* CBaseRichTextWin::GetToolTipHoverInfo()
{
    // LAB_005798a0.
    return &m_HoverInfo;
}

void CBaseRichTextWin::SetDrawFrame(bool draw)
{
    m_DrawFrame = draw ? 1 : 0;
}

void CBaseRichTextWin::SetFrameColor(unsigned long const* rgba)
{
    memcpy(m_FrameColor, rgba, sizeof(m_FrameColor));
}

void CBaseRichTextWin::SetNeverHit(bool never)
{
    m_NeverHit = never ? 1 : 0;
}

void CBaseRichTextWin::SetToolTipEnabled(bool enabled)
{
    m_ToolTipEnabled = enabled ? 1 : 0;
}

void CBaseRichTextWin::SetScrollOrigin(int newScrollX, int newScrollY)
{
    // FUN_005798b0 (RET 8): a coordinate moves only to a new, non-negative value.
    bool changed = false;
    if (newScrollX != m_ScrollX && newScrollX >= 0)
    {
        m_ScrollX = newScrollX;
        changed = true;
    }
    if (newScrollY != m_ScrollY && newScrollY >= 0)
        m_ScrollY = newScrollY;
    else if (!changed)
        return;

    m_Trc.SetOriginV(-m_ScrollY);
    m_Trc.SetOriginH(-m_ScrollX);
    m_LayoutDirty = m_LayoutDirty != 0 ? 1 : 0;
    m_SurfaceDirty = 1;
    if (m_ScrollBarV != nullptr)
        m_ScrollBarV->SetValue((float)m_ScrollY);
    if (m_ScrollBarH != nullptr)
        m_ScrollBarH->SetValue((float)m_ScrollX);
}

void CBaseRichTextWin::GetScrollOrigin(int* outScrollX, int* outScrollY)
{
    // FUN_00579970 (RET 8): y as the alignment reports it; mode > 3 leaves it untouched.
    *outScrollX = m_ScrollX;
    switch (m_AlignMode)
    {
    case RICH_ALIGN_SCROLL:
        *outScrollY = m_ScrollY;
        break;
    case RICH_ALIGN_TOP:
        *outScrollY = 0;
        break;
    case RICH_ALIGN_MIDDLE:
        *outScrollY = -((m_PixelHeight - m_LayoutHeight) / 2);
        break;
    case RICH_ALIGN_BOTTOM:
        *outScrollY = m_LayoutHeight - m_PixelHeight;
        break;
    default:
        break;
    }
}

void CBaseRichTextWin::SetAutoScrollbar(bool autoFlag)
{
    // FUN_005799f0.
    m_AutoScrollbar = autoFlag ? 1 : 0;
    m_LayoutDirty = 1;
    m_SurfaceDirty = 1;
}

void CBaseRichTextWin::ScrollToEnd()
{
    // FUN_00579a10.
    if (m_LayoutHeight > m_PixelHeight)
        SetScrollOrigin(m_ScrollX, m_LayoutHeight - m_PixelHeight);
    else
        SetScrollOrigin(m_ScrollX, 0);
}

void CBaseRichTextWin::ScrollToTop()
{
    // FUN_00579a40.
    SetScrollOrigin(m_ScrollX, 0);
}

void CBaseRichTextWin::SetKeepScrolledToEnd(bool keep)
{
    // FUN_00579a50.
    m_KeepScrolledToEnd = keep ? 1 : 0;
}

void CBaseRichTextWin::SetAlignMode(int mode)
{
    // FUN_00579a60: the layout flag is only normalised, the surface flag raised.
    m_AlignMode = mode;
    m_LayoutDirty = m_LayoutDirty != 0 ? 1 : 0;
    m_SurfaceDirty = 1;
}

void CBaseRichTextWin::SetSkipUpload(bool skip)
{
    // FUN_00579a90.
    m_SkipUpload = skip ? 1 : 0;
}

CUIScroll* CBaseRichTextWin::CreateScrollBarV()
{
    // FUN_00579aa0. The payload is the UIScroll descriptor (width, height, min, max, page, step,
    // horizontal flag).
    UIPayloadScrollCycle payload;
    payload.right = m_ScrollBarWidth;
    payload.bottom = m_NormHeight;
    payload.extra0 = 0.0f;
    int const range = m_LayoutHeight > m_PixelHeight ? m_LayoutHeight : m_PixelHeight;
    payload.extra1 = (float)range;
    payload.extra2 = (float)m_PixelHeight;
    payload.extra3 = (float)(m_PixelHeight / 10);
    payload.flag = 0;

    char name[0x2000];
    int const serial = g_ScrollVSerial;
    g_ScrollVSerial = serial + 1;
    sprintf(name, "ScrollV_%d", serial);

    CUIScroll* const created =
        static_cast<CUIScroll*>(WinFactoryCreate(name, "UIScroll", this, &payload));
    if (created == nullptr)
        return created;

    // Beside the text: the gap plus the width along the control's x axis.
    Vector along;
    along.x = m_ScrollBarGap + m_NormWidth;
    along.y = 0.0f;
    along.z = 0.0f;
    Vector offset;
    RichTextMathEngine()->TransformMatrix(offset, orientation,
                                          along);
    created->SetOffset(offset.x, offset.y, offset.z);
    created->SetTransform(&placement);
    return created;
}

void CBaseRichTextWin::ShowScrollBarV(bool show)
{
    // FUN_00579bd0 (RET 4).
    if (show)
    {
        if (m_ScrollBarV != nullptr)
            return;
        m_ScrollBarV = CreateScrollBarV();
        if (m_ScrollBarV != nullptr)
            m_ScrollBarV->SetValue((float)m_ScrollY);
        return;
    }
    if (m_ScrollBarV != nullptr)
    {
        delete m_ScrollBarV;
        m_ScrollBarV = nullptr;
    }
}

float CBaseRichTextWin::GetScrollBarGap()
{
    // FUN_00579c30.
    return m_ScrollBarGap;
}

void CBaseRichTextWin::SetAttachOffset(Vector const* newOffset)
{
    // FUN_00579c40 (RET 4): move by the change of the offset. x and y stay double between the
    // subtraction and the addition; z is rounded to float in between.
    float const old[3] = {m_AttachOffset.x, m_AttachOffset.y, m_AttachOffset.z};
    m_AttachOffset = *newOffset;
    Vector moved;
    float const deltaZ = position.z - old[2];
    moved.x = (float)((double)position.x - old[0] + m_AttachOffset.x);
    moved.y = (float)((double)position.y - old[1] + m_AttachOffset.y);
    moved.z = deltaZ + m_AttachOffset.z;
    CWinControl::SetPosition(&moved);
}

void CBaseRichTextWin::SetNormSize(float width, float height)
{
    // FUN_00579cc0 (RET 8). No dirty flags: the next Draw's EnsureSurface notices the new size.
    m_NormHeight = height;
    m_NormWidth = width;
    if (m_ScrollBarV != nullptr)
    {
        m_ScrollBarV->SetSize(m_ScrollBarWidth, height);
        Transform beside;
        TransformSetIdentity(beside);
        beside.translation.x = m_NormWidth;
        Transform placed;
        RichTextMathEngine()->MulTransform(placed, placement,
                                           beside);
        m_ScrollBarV->SetTransform(&placed);
    }
    if (m_ScrollBarH == nullptr)
        return;

    m_ScrollBarH->SetSize(m_NormWidth, m_ScrollBarWidth);
    Transform below;
    TransformSetIdentity(below);
    below.translation.y = m_NormHeight;
    Transform placed;
    RichTextMathEngine()->MulTransform(placed, placement,
                                       below);
    m_ScrollBarH->SetTransform(&placed);
}

void CBaseRichTextWin::EnsureSurface()
{
    // FUN_00579e90.
    int viewX = 0;
    int viewY = 0;
    int viewW = 0;
    int viewH = 0;
    DALib::g_Pipeline->GetViewportRect(&viewX, &viewY, &viewW, &viewH);
    float m[16];
    DALib::g_Pipeline->GetProjection(m);

    Transform const& xform = placement;

    // The top-left corner (0, 0, 0) into world space, then through the projection; each row sums
    // z, y, x, then the constant, as retail.
    Vector corner0;
    corner0 = {0.0f, 0.0f, 0.0f};
    Vector world0;
    RichTextMathEngine()->TransformXform(world0, xform, corner0);
    float clip0[4];
    for (int row = 0; row < 4; ++row)
    {
        double sum = static_cast<double>(m[row * 4 + 2]) * world0.z;
        sum += static_cast<double>(m[row * 4 + 1]) * world0.y;
        sum += static_cast<double>(m[row * 4 + 0]) * world0.x;
        sum += m[row * 4 + 3];
        clip0[row] = static_cast<float>(sum);
    }
    if (clip0[3] == 0.0f)
        return;
    double const invW0 = 1.0 / clip0[3];
    float const ndcX0 = static_cast<float>(clip0[0] * invW0);
    float const ndcY0 = static_cast<float>(invW0 * clip0[1]);

    // The bottom-right corner (w, -h, 0). The w row sums y, x, z here; the other rows z, y, x.
    Vector corner1;
    corner1 = {m_NormWidth, -m_NormHeight, 0.0f};
    Vector world1;
    RichTextMathEngine()->TransformXform(world1, xform, corner1);
    float clip1[4];
    for (int row = 0; row < 3; ++row)
    {
        double sum = static_cast<double>(m[row * 4 + 2]) * world1.z;
        sum += static_cast<double>(m[row * 4 + 1]) * world1.y;
        sum += static_cast<double>(m[row * 4 + 0]) * world1.x;
        sum += m[row * 4 + 3];
        clip1[row] = static_cast<float>(sum);
    }
    {
        double sum = static_cast<double>(m[13]) * world1.y;
        sum += static_cast<double>(m[12]) * world1.x;
        sum += static_cast<double>(m[14]) * world1.z;
        sum += m[15];
        clip1[3] = static_cast<float>(sum);
    }
    if (clip1[3] == 0.0f)
        return;
    double const invW1 = 1.0 / clip1[3];

    m_WorldRect[0] = world0.x;
    m_WorldRect[1] = world0.y;
    m_WorldRect[2] = world1.x;
    m_WorldRect[3] = world1.y;

    double const ndcX1 = clip1[0] * invW1;
    float const ndcY1 = static_cast<float>(invW1 * clip1[1]);

    // DAT_005c75dc = 1.0f, DAT_005c75e0 = 0.5f; the conversions truncate.
    double const widthD = static_cast<double>(viewW);
    double const XD = static_cast<double>(viewX);
    float const heightF = static_cast<float>(viewH);
    float const YF = static_cast<float>(viewY);
    int const left = static_cast<int>((1.0 - ndcX0) * widthD * 0.5 + XD);
    m_ScreenRect[0] = left;
    int const top = static_cast<int>((static_cast<double>(ndcY0) + 1.0) * heightF * 0.5 + YF);
    m_ScreenRect[1] = top;
    int const right = static_cast<int>((1.0 - ndcX1) * widthD * 0.5 + XD);
    m_ScreenRect[2] = right;
    int const bottom = static_cast<int>((static_cast<double>(ndcY1) + 1.0) * heightF * 0.5 + YF);

    int const oldPixelWidth = m_PixelWidth;
    int const oldPixelHeight = m_PixelHeight;
    m_ScreenRect[3] = bottom;
    m_PixelWidth = right - left;
    m_PixelHeight = bottom - top;

    int const surfaceW = RoundSurfaceSize(m_PixelWidth);
    int const surfaceH = RoundSurfaceSize(m_PixelHeight);
    if (surfaceH > 0 && surfaceW > 0 && (m_Surface.height != surfaceH || m_Surface.width != surfaceW))
    {
        // The release inline, then the release again once the size differs from the -1 it just
        // wrote (always, since both sizes are positive), as retail.
        ReleaseRichTextSurface(&m_Surface);
        if (surfaceW != -1 || surfaceH != -1)
        {
            ReleaseRichTextSurface(&m_Surface);
            m_Surface.width = surfaceW;
            m_Surface.height = surfaceH;
            HDC const screenDc = GetDC(nullptr);
            m_Surface.dc = CreateCompatibleDC(screenDc);
            if (m_Surface.dc != nullptr)
            {
                m_Surface.bitmap = CreateCompatibleBitmap(screenDc, m_Surface.width, m_Surface.height);
                if (m_Surface.bitmap != nullptr)
                    m_Surface.previousObject = SelectObject(m_Surface.dc, m_Surface.bitmap);
            }
            ReleaseDC(nullptr, screenDc);
        }

        m_Pitch = m_Surface.width * 2;
        m_SurfaceDirty = 1;
        if ((m_Pitch & 3) != 0)
            m_Pitch = m_Pitch - (m_Pitch & 3) + 4;

        unsigned int const bufferBytes = (unsigned int)(m_Pitch * m_Surface.height);
        unsigned char* const buffer = static_cast<unsigned char*>(operator new(bufferBytes));
        memset(buffer, 0, bufferBytes);

        // Both A1R5G5B5; results not tested.
        unsigned long dstFormat = (unsigned long)PixelFormatFromD3D(0);
        unsigned long srcFormat = (unsigned long)PixelFormatFromD3D(0);
        PixelFormatFind(&dstFormat, 0x10, 5, 5, 5, 1);
        PixelFormatFind(&srcFormat, 0x10, 5, 5, 5, 1);
        BigImageDesc desc;
        desc.size = 0x2c;
        desc.name = "BigImage";
        desc.pipeline = DALib::g_Pipeline;
        desc.imageSource = nullptr;
        desc.srcFormat = &srcFormat;
        desc.dstFormat = &dstFormat;
        desc.pixels = buffer;
        desc.width = (unsigned long)m_Surface.width;
        desc.height = (unsigned long)m_Surface.height;
        desc.pitch = (unsigned long)m_Pitch;
        desc.drawTile = &ScreenQuadDrawBigImageTile;

        IDAComponent* instance = nullptr;
        if (DALib::g_Dacom->CreateInstance(reinterpret_cast<Aggdesc*>(&desc),
                                         reinterpret_cast<void**>(&instance)) == 0)
        {
            if (m_Image != nullptr)
            {
                m_Image->Release();
                m_Image = nullptr;
            }
            if (instance->QueryInterface(
                    Iids::g_BigImage2, reinterpret_cast<void**>(&m_Image)) != 0)
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_RichDisplayCpp, 0x3c7,
                      "Failed to query IBigImage2 interface.\n");
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_RichDisplayCpp, 0x3cc,
                  "Failed to create BigImage instance.\n");
        }
        operator delete(buffer);
        if (instance != nullptr)
        {
            instance->Release();
            instance = nullptr;
        }
    }

    if (oldPixelWidth != m_PixelWidth || oldPixelHeight != m_PixelHeight)
    {
        m_LayoutDirty = 1;
        m_SurfaceDirty = 1;
    }
    m_Trc.BindToDc(m_Surface.dc);
}

CDeviceTRC* CBaseRichTextWin::GetDeviceTRC()
{
    // FUN_0057a610.
    return &m_Trc;
}

void CBaseRichTextWin::MarkDirty(bool surface, bool layout)
{
    // FUN_0057a620 (RET 8): a dirty layout always dirties the surface.
    m_LayoutDirty = (m_LayoutDirty != 0 || layout) ? 1 : 0;
    if (m_LayoutDirty != 0)
    {
        m_SurfaceDirty = 1;
        return;
    }
    m_SurfaceDirty = (m_SurfaceDirty != 0 || surface) ? 1 : 0;
}

void CBaseRichTextWin::RebuildLayoutIfDirty()
{
    // FUN_0057a680.
    if (m_Surface.dc == nullptr || m_LayoutDirty == 0)
        return;

    m_Trc.ResetToDefault();
    m_Trc.SetPosV(0);
    m_Trc.SetPosH(0);
    RdlClear(m_LayoutList);
    m_LayoutHeight = m_PixelHeight;
    Relayout();

    if (m_AutoScrollbar != 0)
    {
        if (m_ScrollBarV != nullptr)
        {
            if (m_LayoutHeight <= m_PixelHeight)
            {
                delete m_ScrollBarV;
                m_ScrollBarV = nullptr;
            }
        }
        else if (m_LayoutHeight > m_PixelHeight)
        {
            m_ScrollBarV = CreateScrollBarV();
            if (m_ScrollBarV != nullptr)
                m_ScrollBarV->SetValue((float)m_ScrollY);
        }
    }

    if (m_ScrollBarV != nullptr)
    {
        int const range = m_LayoutHeight > m_PixelHeight ? m_LayoutHeight : m_PixelHeight;
        m_ScrollBarV->SetRange(0.0f, (float)range);
    }

    if (m_KeepScrolledToEnd != 0)
    {
        // DAT_005d3e4c = 60.0f: follow the end while the view is within 60 pixels of it.
        int const overflow = m_LayoutHeight - m_PixelHeight;
        if ((double)overflow - m_ScrollY <= 60.0)
        {
            if (m_LayoutHeight > m_PixelHeight)
                SetScrollOrigin(m_ScrollX, overflow);
            else
                SetScrollOrigin(m_ScrollX, 0);
        }
    }

    m_LayoutDirty = 0;
}

// ---------------------------------------------------------------------------------------------
// RichTextWin
// ---------------------------------------------------------------------------------------------

CRichTextWin::CRichTextWin()
{
    // FUN_0057b1b0.
    m_SurfaceDirty = 0;
    m_LayoutDirty = 0;
    m_LayoutFlag = 1;
}

CRichTextWin::~CRichTextWin()
{
    // FUN_0057b260.
}

bool CRichTextWin::Create(CWin3D* newParent, void* /*Data*/)
{
    // FUN_0057b5a0 (RET 8): BaseRichTextWin::Create inlined, then the Content emptied without
    // touching the dirty flags.
    bool const result = CWin3D::Create(newParent, nullptr);
    m_WorldRect[3] = 0.0f;
    m_WorldRect[2] = 0.0f;
    m_WorldRect[1] = 0.0f;
    m_WorldRect[0] = 0.0f;
    m_PixelHeight = 0;
    m_PixelWidth = 0;
    m_ScreenRect[3] = 0;
    m_ScreenRect[1] = 0;
    m_ScreenRect[2] = 0;
    m_ScreenRect[0] = 0;
    m_AttachOffset.z = 0.0f;
    m_AttachOffset.y = 0.0f;
    m_AttachOffset.x = 0.0f;
    m_LayoutDirty = 1;
    m_SurfaceDirty = 1;
    m_NormWidth = 0.4f;
    m_NormHeight = 0.3f;
    EnsureSurface();
    // The dead DebugWindow creation (FUN_0057b700 registers its class) is not ported.
    RdlClear(m_Content);
    return result;
}

void CRichTextWin::Update()
{
    // FUN_0057b530: the source list animated by the capped frame time rounded to float.
    m_Content.Update((float)GetClientFrameTimeCapped());
    FeedToolTipIfHovered();
    CWin3D::Update();
}

bool CRichTextWin::Relayout()
{
    // LAB_0057b320.
    LayoutRichText(m_Trc, m_Content, m_PixelWidth - 4, m_LayoutList, 2, 0, false, &m_LayoutHeight,
                   m_LayoutFlag != 0);
    return true;
}

void CRichTextWin::CreateWithText(CWin3D* newParent, wchar_t const* text, float width,
                                 float height)
{
    // FUN_0057b7b0 (RET 0x10). No dirty flags beyond what Create sets.
    Create(newParent, nullptr);
    m_NormWidth = width;
    m_NormHeight = height;
    CTextNode empty;
    CRDLNode* const clone = empty.Clone();
    RdlAppendNode(m_Content, clone->Clone());
    delete clone;
    // The tail cell's node (sentinel[1][2]) gets the text.
    void** const sentinel = reinterpret_cast<void**>(m_Content.m_NodeList);
    CRDLNode* const back = static_cast<CRDLNode*>(static_cast<void**>(sentinel[1])[2]);
    static_cast<CTextNode*>(back)->SetText(text, -1);
}

void CRichTextWin::ClearContent()
{
    // FUN_0057b370: only a non-empty list raises the dirty flags.
    if (m_Content.m_Count == 0)
        return;
    RdlClear(m_Content);
    m_LayoutDirty = 1;
    m_SurfaceDirty = 1;
}

void CRichTextWin::AppendContent(RenderDisplayList const& source)
{
    // FUN_0057b3e0 (RET 4).
    if (source.m_Count == 0)
        return;
    void** const sentinel = reinterpret_cast<void**>(source.m_NodeList);
    for (void** cell = static_cast<void**>(sentinel[0]); cell != sentinel;
         cell = static_cast<void**>(cell[0]))
    {
        RdlAppendNode(m_Content, static_cast<CRDLNode*>(cell[2])->Clone());
    }
    m_LayoutDirty = 1;
    m_SurfaceDirty = 1;
}

void CRichTextWin::AppendNode(CRDLNode const& node)
{
    // FUN_0057b470 (RET 4): the clone is cloned again into the new element, the first clone
    // deleted.
    CRDLNode* const temp = node.Clone();
    RdlAppendNode(m_Content, temp->Clone());
    delete temp;
    m_LayoutDirty = 1;
    m_SurfaceDirty = 1;
}

void CRichTextWin::SetLayoutFlag(bool flag)
{
    // FUN_0057b520.
    m_LayoutFlag = flag ? 1 : 0;
}

// ---------------------------------------------------------------------------------------------
// RichTextEditWin
// ---------------------------------------------------------------------------------------------

namespace
{
    // DAT_0067c40c -- the default text attributes (static initializer LAB_0057b8b0: byte 0 = 0,
    // bytes 1..3 = 0xff).
    TextRenderAttributes const RICH_EDIT_DEFAULT_ATTR = {0xffffff00};

    // The clone-into-list idiom every RDL append here uses (FUN_0046c800 / FUN_0046bb00, or the
    // same steps inline).
    void AppendNodeClone(RenderDisplayList& list, CRDLNode const& node)
    {
        CRDLNode* const temp = node.Clone();
        RdlAppendNode(list, temp->Clone());
        delete temp;
    }
}

CRichTextEditWin::CRichTextEditWin()
    // FUN_0057b8d0.
    : m_Caret(0)
    , m_SelectionStart(0)
    , m_SelectionEnd(0)
    , Field_0x4a8(4)
    , m_CaretVisible(1)
    , m_CaretTimer(0.5f)                       // DAT_005e4564
    , m_CaretPeriod(0.5f)                      // DAT_005e4564
    , m_CaretHeightScale(1.0f)                 // DAT_005e4568
    , m_Editable(1)
    , m_CurrentAttr(RICH_EDIT_DEFAULT_ATTR)
    , m_FormatMask(-1)
    , m_FixedStyleFlag(0)
    , m_PasswordMode(0)
    , m_CaseMode(RICH_CASE_KEEP)
    , m_MaxLength(0)
    , m_ReplacementChar(L'_')
    , m_FilterIsAllowList(0)
    , m_IMEEnabled(1)
    , m_IMEBox(nullptr)
{
    m_CaretColor[0] = 0xff;
    m_CaretColor[1] = 0xff;
    m_CaretColor[2] = 0xff;
    m_CaretColor[3] = 0xff;

    // An IME box only while an IMEFocus singleton exists.
    if (IMEFocus::GetSingleton() != nullptr)
        m_IMEBox = new CFLIMEInputBox(this);
}

CRichTextEditWin::~CRichTextEditWin()
{
    // FUN_0057bbf0.
    if (m_IMEBox != nullptr)
        delete m_IMEBox;
}

void CRichTextEditWin::Update()
{
    // FUN_0057c360.
    m_Content.Update((float)GetClientFrameTimeCapped());
    FeedToolTipIfHovered();
    CWin3D::Update();

    // The caret blink, on a second read of the frame time. The double value is tested before
    // it is rounded: only <= 0 goes on (unordered leaves); then the shown flag flips and a value
    // still below zero gets the period added until it is not.
    double remaining = (double)m_CaretTimer - GetClientFrameTimeCapped();
    m_CaretTimer = (float)remaining;
    if (!(remaining <= 0.0))
        return;
    m_CaretVisible = (m_CaretVisible == 0) ? 1 : 0;
    if (!(remaining < 0.0))
        return;
    double const period = (double)m_CaretPeriod;
    do
    {
        remaining += period;
    } while (remaining < 0.0);
    m_CaretTimer = (float)remaining;
}

void CRichTextEditWin::Draw()
{
    // FUN_0057c440.
    CBaseRichTextWin::Draw();

    // The IME box gets the input size (the max length, or 0x50 when it is not positive) and the
    // screen rectangle.
    if (m_IMEBox != nullptr)
    {
        RECT rect;
        rect.left = m_ScreenRect[0];
        rect.top = m_ScreenRect[1];
        rect.right = m_ScreenRect[2];
        rect.bottom = m_ScreenRect[3];
        int bufferSize = m_MaxLength;
        if (!(bufferSize > 0))
            bufferSize = 0x50;
        m_IMEBox->SetInputBufferSize((DWORD)bufferSize);
        m_IMEBox->Resize(&rect);
    }

    // The caret only while shown, holding the input focus and in its visible blink phase.
    if ((m_Flags & WIN3D_VISIBLE) == 0)
        return;
    if (HUDGetInputFocus() != AsHUDCmdHandler())
        return;
    if (m_CaretVisible == 0)
        return;

    // Retail's glMatrixMode(0x1701) here is an empty stub.
    Win3DSetDepthWrite(0);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_BLEND);
    Win3DPushProjection();
    Win3DSetOrtho2D();

    // The laid-out position of the element after the prefix list and Caret characters.
    m_Trc.ResetToDefault();
    m_Trc.SetPosV(0);
    m_Trc.SetPosH(0);
    float posH = 0.0f;
    float posV = 0.0f;
    float depth = 0.0f;
    int const index = m_Prefix.GetElementCount() + m_Caret;
    if (m_LayoutList.GetElementPos(m_Trc, index, posH, posV, depth))
    {
        // Deviation: for a mode above 3 retail reads an unwritten stack local (SetAlignMode does
        // not range-check); the port reads 0.
        int offsetV = 0;
        switch (m_AlignMode)
        {
        case RICH_ALIGN_SCROLL:
            offsetV = m_ScrollY;
            break;
        case RICH_ALIGN_TOP:
            offsetV = 0;
            break;
        case RICH_ALIGN_MIDDLE:
            offsetV = -((m_PixelHeight - m_LayoutHeight) / 2);
            break;
        case RICH_ALIGN_BOTTOM:
            offsetV = m_LayoutHeight - m_PixelHeight;
            break;
        default:
            break;
        }

        // Retail subtracts 2.0 twice from the scaled height. Each is stored back as float.
        posH = (float)((double)posH - (double)m_ScrollX);
        depth = (float)((double)depth * (double)m_CaretHeightScale -
                                   (2.0 + 2.0));
        posV = (float)((double)posV - (double)offsetV + 2.0);

        // Inside the window; every unordered compare skips.
        float const heightF = (float)m_PixelHeight;
        if (posH >= 0.0f && (double)m_PixelWidth > (double)posH &&
            posV < heightF && -depth < posV)
        {
            // Clip the line to the window.
            if (posV < 0.0f)
            {
                depth = (float)((double)posV + (double)depth);
                posV = 0.0f;
            }
            else if (!((double)posV + (double)depth < (double)heightF))
            {
                depth = (float)((double)heightF - (double)posV);
            }

            posH = (float)((double)m_ScreenRect[0] + (double)posH);
            posV = (float)((double)m_ScreenRect[1] + (double)posV);

            Win3DColor4Ubv(m_CaretColor);
            Win3DDisable(WIN3D_TEXTURE2D);
            Win3DBegin(WIN3D_LINES);
            Win3DVertex3f(posH, posV, 0.0f);
            Win3DVertex3f(posH, (float)((double)posV + (double)depth),
                          0.0f);
            Win3DEnd();
        }
    }

    Win3DPopProjection();
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(1);
}

bool CRichTextEditWin::MouseEvent(Win3DMouseEvent const* event)
{
    // LAB_0057d1d0.
    CWin3D* const up = parent;
    if (up != nullptr)
        return up->MouseEvent(event);
    return CWinControl::MouseEvent(event);
}

void CRichTextEditWin::CreateSized(CWin3D* newParent, float width, float height)
{
    // FUN_0057c330 (RET 0xc).
    Create(newParent, nullptr);
    m_NormWidth = width;
    m_NormHeight = height;
}

bool CRichTextEditWin::OnKeyDown(HUDCmdRecord const* record)
{
    // FUN_0057c9b0 (RET 4).
    if ((m_Flags & WIN3D_ACTIVE) == 0)
        return false;

    // A key-up leaves at once, without the IME forward.
    bool result = false;
    if (record->keyDown == 0)
        return result;

    // Nothing is edited unless +0x4a0 == +0x4a4.
    if (m_SelectionStart == m_SelectionEnd)
    {
        unsigned const key = record->key;
        result = true;
        switch (key)
        {
        case VK_BACK:
            // Backspace: one to the left, then the cell there erased.
            if (m_Caret > 0)
            {
                SetCaret(m_Caret - 1);
                int const at = ClampedCellIndex(m_Caret);
                m_Cells.erase(m_Cells.begin() + at);
                RebuildDisplay();
            }
            break;
        case VK_TAB:
        case VK_INSERT:
            // Tab / Insert: false; with an IME box it returns before the forward.
            if (m_IMEBox != nullptr)
                return false;
            result = false;
            break;
        case VK_RETURN:
            // Enter: the IME box sees the key, the parent gets 0xf004.
            if (m_IMEBox != nullptr)
                m_IMEBox->HandleKey(key);
            if (parent != nullptr)
                parent->ProcessMessage(WIN_MSG_ENTER, (unsigned)reinterpret_cast<uintptr_t>(this), 0);
            return true;
        case VK_ESCAPE:
            // Escape: the same with 0xf003.
            if (m_IMEBox != nullptr)
                m_IMEBox->HandleKey(key);
            if (parent != nullptr)
                parent->ProcessMessage(WIN_MSG_ESCAPE, (unsigned)reinterpret_cast<uintptr_t>(this), 0);
            return true;
        case VK_END:
            // End.
            if (m_IMEBox != nullptr)
                return false;
            SetCaret((int)m_Cells.size());
            break;
        case VK_HOME:
            // Home.
            if (m_IMEBox != nullptr)
                return false;
            SetCaret(0);
            break;
        case VK_LEFT:
            // Left.
            if (m_IMEBox != nullptr)
                return false;
            SetCaret(m_Caret - 1);
            break;
        case VK_RIGHT:
            // Right.
            if (m_IMEBox != nullptr)
                return false;
            SetCaret(m_Caret + 1);
            break;
        case VK_DELETE:
            // Delete: the cell at the caret erased, the caret re-applied.
            if (!m_Cells.empty())
            {
                int const at = ClampedCellIndex(m_Caret);
                if (at != (int)m_Cells.size())
                {
                    m_Cells.erase(m_Cells.begin() + at);
                    SetCaret(m_Caret);
                    RebuildDisplay();
                }
            }
            break;
        case 'B':
            // Ctrl+B: bit 0 of the attributes toggled when allowed.
            if (m_FixedStyleFlag == 0 && (m_FormatMask & TEXT_ATTR_BOLD) != 0 && (record->modifiers & 0xc) != 0)
                m_CurrentAttr.packed ^= TEXT_ATTR_BOLD;
            else
                result = false;
            break;
        case 'I':
            // Ctrl+I: bit 1.
            if (m_FixedStyleFlag == 0 && (m_FormatMask & TEXT_ATTR_ITALIC) != 0 && (record->modifiers & 0xc) != 0)
                m_CurrentAttr.packed ^= TEXT_ATTR_ITALIC;
            else
                result = false;
            break;
        case 'U':
            // Ctrl+U: bit 2.
            if (m_FixedStyleFlag == 0 && (m_FormatMask & TEXT_ATTR_UNDERLINE) != 0 && (record->modifiers & 0xc) != 0)
                m_CurrentAttr.packed ^= TEXT_ATTR_UNDERLINE;
            else
                result = false;
            break;
        case VK_ADD:
            // Ctrl+numpad plus: the size field (bits 3..7) up one, capped at 0xf8.
            if (m_FixedStyleFlag == 0 && (m_FormatMask & TEXT_ATTR_FONT_MASK) != 0 && (record->modifiers & 0xc) != 0)
            {
                unsigned char const low = (unsigned char)(m_CurrentAttr.packed & 0xff);
                if ((low & TEXT_ATTR_FONT_MASK) < TEXT_ATTR_FONT_MASK)
                {
                    unsigned char const newLow =
                        (unsigned char)((((low & TEXT_ATTR_FONT_MASK) + 8) & 0xffu) ^ (low & TEXT_ATTR_STYLE_MASK));
                    m_CurrentAttr.packed = (m_CurrentAttr.packed & ~0xffu) | newLow;
                }
            }
            else
            {
                result = false;
            }
            break;
        case VK_SUBTRACT:
            // Ctrl+numpad minus: the size field down, stopping at 0. Retail's arithmetic (minus
            // 1, xor with the inverted low bits) is kept as is.
            if (m_FixedStyleFlag == 0 && (m_FormatMask & TEXT_ATTR_FONT_MASK) != 0 && (record->modifiers & 0xc) != 0)
            {
                unsigned char const low = (unsigned char)(m_CurrentAttr.packed & 0xff);
                if ((low & TEXT_ATTR_FONT_MASK) != 0)
                {
                    unsigned char const newLow = (unsigned char)(
                        (((low & TEXT_ATTR_FONT_MASK) - 1) & 0xffu) ^ ((unsigned)(~low) & TEXT_ATTR_STYLE_MASK));
                    m_CurrentAttr.packed = (m_CurrentAttr.packed & ~0xffu) | newLow;
                }
            }
            else
            {
                result = false;
            }
            break;
        default:
            result = false;
            break;
        }
    }

    // The IME box sees every key-down that reaches here.
    if (m_IMEBox != nullptr)
        m_IMEBox->HandleKey(record->key);
    return result;
}

bool CRichTextEditWin::OnChar(HUDCmdRecord const* record)
{
    // LAB_0057ceb0 (RET 4).
    if ((m_Flags & WIN3D_ACTIVE) == 0)
        return false;

    // The character is the record's wParam word; a control character is consumed and nothing
    // else happens.
    unsigned ch = (unsigned short)record->arg10;
    if (iswcntrl((wint_t)ch))
        return true;

    if (m_CaseMode == RICH_CASE_UPPER)
        ch = towupper((wint_t)ch);
    else if (m_CaseMode == RICH_CASE_LOWER)
        ch = towlower((wint_t)ch);

    // An allow list replaces what it does not hold, a deny list what it does. Only the low word
    // is replaced.
    wchar_t const lookup = (wchar_t)(ch & 0xffff);
    bool const inSet = m_FilterChars.find(lookup) != m_FilterChars.end();
    if (m_FilterIsAllowList != 0 ? !inSet : inSet)
        ch = (ch & 0xffff0000) | (unsigned short)m_ReplacementChar;

    // Inserted at the caret with the current attributes, unless +0x4a0 != +0x4a4 or the text is
    // at its (non-zero) maximum length.
    if (m_SelectionStart == m_SelectionEnd &&
        !(m_MaxLength != 0 && (unsigned)m_Cells.size() >= (unsigned)m_MaxLength))
    {
        RichEditCell cell;
        cell.ch = (wchar_t)(ch & 0xffff);
        cell.attr = m_CurrentAttr;
        int const at = ClampedCellIndex(m_Caret);
        m_Cells.insert(m_Cells.begin() + at, cell);
        SetCaret(m_Caret + 1);
        RebuildDisplay();
    }

    // The IME box sees only the character's low byte.
    if (m_IMEBox != nullptr)
        m_IMEBox->HandleMultiByteChar((char)(ch & 0xff));
    return true;
}

void CRichTextEditWin::OnActivated()
{
    // FUN_00401e90.
}

void CRichTextEditWin::OnDeactivating()
{
    // FUN_00401e90.
}

bool CRichTextEditWin::OnEvent(unsigned msgID)
{
    // FUN_0057c930 (RET 4, this = the +0x498 face).
    if (msgID == USER_KEY)
        return OnKeyDown(HUDCommandRecord());
    if (msgID == USER_CHAR)
        return OnChar(HUDCommandRecord());
    if (msgID == USER_CANCEL)
    {
        // With a raw window message in the record, USER_CANCEL is posted again and the event
        // consumed.
        if (HUDCommandRecord()->windowMessage != 0)
        {
            HUDPostCommand(USER_CANCEL, 0);
            return true;
        }
    }
    return false;
}

void CRichTextEditWin::SetMaxLength(int maxChars)
{
    // FUN_0057bdb0 (RET 4)
    if (maxChars >= 0)
        m_MaxLength = maxChars;
}

void CRichTextEditWin::SetFixedStyle(bool fixed)
{
    // FUN_0057bdd0 (RET 4)
    unsigned char const value = fixed ? 1 : 0;
    bool const changed = value != m_FixedStyleFlag;
    m_FixedStyleFlag = value;
    if (changed)
        RebuildDisplay();
}

void CRichTextEditWin::SetPasswordMode(bool password)
{
    // FUN_0057be00 (RET 4)
    unsigned char const value = password ? 1 : 0;
    bool const changed = value != m_PasswordMode;
    m_PasswordMode = value;
    if (changed)
        RebuildDisplay();
}

void CRichTextEditWin::SetIMEEnabled(bool enabled)
{
    // FUN_0057be30 (RET 4).
    m_IMEEnabled = enabled ? 1 : 0;
    if (enabled)
    {
        // A box only when there is none and an IMEFocus singleton exists; then ClearText's body
        // inline, which rebuilds the box once more.
        if (m_IMEBox != nullptr)
            return;
        if (IMEFocus::GetSingleton() == nullptr)
            return;
        m_IMEBox = new CFLIMEInputBox(this);
        ClearText();
        return;
    }
    if (m_IMEBox != nullptr)
    {
        delete m_IMEBox;
        m_IMEBox = nullptr;
    }
}

void CRichTextEditWin::SetEditable(bool newEditable)
{
    // FUN_0057bfa0 (RET 4). The 0xf (USER_CANCEL) registration follows only while this box is
    // the input focus.
    unsigned char const value = newEditable ? 1 : 0;
    if (m_Editable == value)
        return;
    m_Editable = value;
    if (HUDGetInputFocus() != AsHUDCmdHandler())
        return;
    if (m_Editable != 0)
        UnregisterEvent(USER_CANCEL);
    else
        RegisterEvent(USER_CANCEL);
}

void CRichTextEditWin::ClearText()
{
    // FUN_0057bff0. An existing IME box is deleted and built again.
    m_Cells.clear();
    m_SelectionEnd = 0;
    m_SelectionStart = 0;
    m_Caret = 0;
    RebuildDisplay();
    if (m_IMEBox != nullptr)
    {
        delete m_IMEBox;
        m_IMEBox = new CFLIMEInputBox(this);
    }
}

void CRichTextEditWin::SetText(wchar_t const* text, TextRenderAttributes const* attr)
{
    // FUN_0057c0e0 (RET 8).
    m_Cells.clear();
    TextRenderAttributes const runAttr = (attr != nullptr) ? *attr : m_CurrentAttr;

    // With a non-zero maximum, stop when the count reaches it (unsigned compare). Unlike OnChar,
    // any case mode other than 0 and 1 lower-cases.
    wchar_t const* p = text;
    while (*p != L'\0')
    {
        if (m_MaxLength != 0 && (unsigned)m_Cells.size() >= (unsigned)m_MaxLength)
            break;
        wchar_t ch;
        if (m_CaseMode == RICH_CASE_KEEP)
            ch = *p;
        else if (m_CaseMode == RICH_CASE_UPPER)
            ch = (wchar_t)towupper((wint_t)(*p));
        else
            ch = (wchar_t)towlower((wint_t)(*p));
        bool const inSet = m_FilterChars.find(ch) != m_FilterChars.end();
        if (m_FilterIsAllowList != 0 ? !inSet : inSet)
            ch = m_ReplacementChar;
        RichEditCell cell;
        cell.ch = ch;
        cell.attr = runAttr;
        m_Cells.push_back(cell);
        ++p;
    }

    int const count = (int)m_Cells.size();
    m_SelectionEnd = count;
    m_SelectionStart = count;
    m_Caret = count;
    RebuildDisplay();
}

int CRichTextEditWin::GetText(wchar_t* buffer, int maxChars)
{
    // FUN_0057c2c0 (RET 8).
    int const count = (int)m_Cells.size();

    if (maxChars <= 0)
        return count;

    int limit = count;
    if (limit > maxChars - 1)
        limit = maxChars - 1;
    int index = 0;
    while (index < limit)
    {
        buffer[index] = m_Cells[index].ch;
        ++index;
    }
    buffer[index] = L'\0';
    return index + 1;
}

void CRichTextEditWin::Activate()
{
    // FUN_0057c750.
    m_Flags = (unsigned char)(m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    HUDPushInputFocus(AsHUDCmdHandler());
    RegisterEvent(USER_KEY);
    RegisterEvent(USER_CHAR);
    if (m_Editable != 0)
        UnregisterEvent(USER_CANCEL);
    else
        RegisterEvent(USER_CANCEL);
    if (m_IMEBox != nullptr)
    {
        IMEFocus* const focus = IMEFocus::GetSingleton();
        if (focus != nullptr)
            focus->SetFocus(m_IMEBox, false);
    }
    OnActivated();
}

void CRichTextEditWin::Deactivate(bool hide)
{
    // FUN_0057c7d0 (RET 4). The IME focus is cleared only while the IME is enabled.
    OnDeactivating();
    UnregisterEvent(USER_KEY);
    UnregisterEvent(USER_CHAR);
    UnregisterEvent(USER_CANCEL);
    HUDPopInputFocus(AsHUDCmdHandler());
    if (hide)
        m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    if (m_IMEEnabled != 0)
    {
        IMEFocus* const focus = IMEFocus::GetSingleton();
        if (focus != nullptr)
            focus->SetFocus(nullptr, false);
    }
}

void CRichTextEditWin::SetCaseMode(int mode)
{
    // FUN_0057c840 (RET 4)
    m_CaseMode = mode;
}

void CRichTextEditWin::SetFilterIsAllowList(bool allowList)
{
    // FUN_0057c850 (RET 4)
    m_FilterIsAllowList = allowList ? 1 : 0;
}

void CRichTextEditWin::AddFilterChars(wchar_t const* chars, int count)
{
    // FUN_0057c860 (RET 8): from the last character back.
    if (chars == nullptr || count == 0)
        return;
    wchar_t const* p = chars + count;
    int remaining = count;
    do
    {
        --p;
        m_FilterChars.insert(*p);
        --remaining;
    } while (remaining != 0);
}

void CRichTextEditWin::SetReplacementChar(wchar_t ch)
{
    // FUN_0057c920 (RET 4)
    m_ReplacementChar = ch;
}

void CRichTextEditWin::RebuildDisplay()
{
    // FUN_0057d330.
    if (m_Content.m_Count != 0)
    {
        RdlClear(m_Content);
        MarkDirty(true, true);
    }

    {
        CRDLRefNode const ref(m_Prefix);
        AppendNodeClone(m_Content, ref);
        MarkDirty(true, true);
    }
    {
        CRDLRefNode const ref(m_TextDisplay);
        AppendNodeClone(m_Content, ref);
        MarkDirty(true, true);
    }

    RdlClear(m_TextDisplay);
    if (m_Cells.empty())
        return;

    // The first cell's attributes open the run, as a reference to the fixed-style list or as a
    // TRANode.
    TextRenderAttributes runAttr = m_Cells[0].attr;
    if (m_FixedStyleFlag != 0)
    {
        CRDLRefNode const ref(m_FixedStyle);
        AppendNodeClone(m_TextDisplay, ref);
    }
    else
    {
        CTRANode const node(runAttr, 0xffffffff, 0);
        AppendNodeClone(m_TextDisplay, node);
    }

    // Without a fixed style, every change of attributes closes the run before it and opens a
    // new TRANode. The count is re-read every pass.
    int start = 0;
    if (m_FixedStyleFlag == 0)
    {
        int index = 0;
        while (!m_Cells.empty() && (unsigned)index < (unsigned)m_Cells.size())
        {
            if (m_Cells[index].attr.packed != runAttr.packed)
            {
                AppendTextRun(start, index - start);
                runAttr = m_Cells[index].attr;
                CTRANode const node(runAttr, 0xffffffff, 0);
                AppendNodeClone(m_TextDisplay, node);
                start = index;
            }
            ++index;
        }
    }

    if (!m_Cells.empty() && (unsigned)start < (unsigned)m_Cells.size())
        AppendTextRun(start, (int)m_Cells.size() - start);
}

void CRichTextEditWin::SetCaret(int position)
{
    // FUN_0057d6a0 (RET 4).
    m_Caret = position;
    if (position < 0)
    {
        m_Caret = 0;
    }
    else if ((unsigned)position > (unsigned)m_Cells.size())
    {
        m_Caret = (int)m_Cells.size();
    }

    // The current attributes follow the cell before the caret; at 0, the first cell.
    if (m_Cells.empty())
        return;
    int const count = (int)m_Cells.size();
    if (m_Caret == count)
        m_CurrentAttr = m_Cells[count - 1].attr;
    else if (m_Caret > 0)
        m_CurrentAttr = m_Cells[m_Caret - 1].attr;
    else
        m_CurrentAttr = m_Cells[0].attr;
}

void CRichTextEditWin::AppendTextRun(int start, int count)
{
    // FUN_0057d1f0 (RET 8). Retail uses an _alloca buffer.
    if (count <= 0)
        return;
    std::vector<wchar_t> buffer((size_t)count + 1);
    if (m_PasswordMode != 0)
    {
        int index = 0;
        while (index < count)
        {
            buffer[index] = L'*';
            ++index;
        }
    }
    else
    {
        int index = 0;
        while (index < count)
        {
            buffer[index] = m_Cells[start + index].ch;
            ++index;
        }
    }
    buffer[count] = L'\0';
    CTextNode const node(buffer.data(), -1);
    AppendNodeClone(m_TextDisplay, node);
}

int CRichTextEditWin::ClampedCellIndex(int position) const
{
    // begin() advanced while (it != end && n > 0).
    int const count = (int)m_Cells.size();
    int index = 0;
    int remaining = position;
    while (index != count && remaining > 0)
    {
        ++index;
        --remaining;
    }
    return index;
}

// DAT_0067c440 (static init LAB_00579320, atexit LAB_00579340); Create FUN_0057ecc0,
// operator new(0x498).
CWinfactory<CRichTextWin> g_RichTextWinFactory("RichTextWin");

// DAT_0067c414 (static init LAB_00579350, atexit LAB_00579370); Create FUN_0057ee20,
// operator new(0x530).
CWinfactory<CRichTextEditWin> g_RichTextEditWinFactory("RichTextEditWin");
