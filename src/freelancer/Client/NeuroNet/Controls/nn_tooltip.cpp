// The tool tip window and its factory: applying a hover, the delay timers, the cursor-anchored
// placement and drawing. See nn_tooltip.h.
//
// Retail: freelancer.exe, class ToolTip.

#include "NeuroNet/Controls/nn_tooltip.h"

#include "Common/Fonts/font_atlas.h"
#include "Common/Fonts/font_imp.h"
#include "Core/game_options.h"
#include "Core/globals.h"
#include "Common/Fonts/ids_strings.h"
#include "Common/mouse.h"
#include "Common/Fonts/rich_fonts.h"
#include "Interface/keymap.h"
#include "NeuroNet/Controls/nn_rollover.h"   // NNRolloverFeedHoverGlobal (FUN_004b62b0)
#include "NeuroNet/Controls/nn_ui_pulse.h"
#include "Core/perf_options.h"
#include "Space/Cameras/space_camera.h"
#include "Space/space_letterbox.h"
#include "Interface/win3d.h"              // Win3DGetMouseRay / Win3DTransformByMatrix
#include "Interface/win3d_engine_submit.h"

#include "common_csys.h"        // Acquire3DMathEngine (FUN_005b73e0)
#include "x86math.h"            // CI3DMathEngine, Vector, Matrix
#include "Interface/win3d_immediate.h"
#include "Interface/win3d_renderables.h"

#include <cmath>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

namespace
{
    CNNToolTipControl* g_ToolTipSingleton = nullptr; // DAT_0067244c
    int g_TipCursorX = 0;                           // DAT_00672450
    int g_TipCursorY = 0;                           // DAT_00672454

    // DAT_00672448 -- this file's 3DMathEngine, FUN_005b73e0 on first use.
    CI3DMathEngine* g_ToolTipMath = nullptr;

    struct ProjectedPoint
    {
        float x;
        float y;
    };

    ProjectedPoint ProjectUIPoint(Vector const* position)
    {
        ProjectedPoint point;
        float depth;
        int const result = AsCamera(GetWin3DSceneCamera())->Project(
            &point.x, &point.y, &depth, (const Vector*)position);
        if ((unsigned char)result == 0)
        {
            point.x = 0.0f;
            point.y = 0.0f;
        }
        return point;
    }
}

CNNToolTipControl::CNNToolTipControl()
    : m_Built(0)
    , m_HasText(0)
    , m_FedThisFrame(0)
    , m_DelayRemain(0.0f)
    , m_DelayAccum(0.0f)
    , m_DelayThreshold(0.25f)
    , m_OffsetX(4.0f)
    , m_OffsetY(-42.0f)
{
    // Inlined into FUN_004be420 (the +0xf4 record at 0x004be4cc: FUN_004963a0's body). Retail
    // leaves the world position and half extents as operator new returned them; the port
    // zeroes them.
    m_Hover.Reset();
    InitToolTipDefaults();
}

CNNToolTipControl::~CNNToolTipControl()
{
    // FUN_004bd690; the member and base destructors do the rest.
    if (g_ToolTipSingleton == this)
        g_ToolTipSingleton = nullptr;
}

void CNNToolTipControl::InitToolTipDefaults()
{
    // FUN_004bd770. The flags &= 0xfd after it belongs to the factory FUN_004be420.
    m_DrawLayer = 10;
    m_DelayRemain = 0.0f;
    m_DelayAccum = 0.0f;
    m_Built = 0;
    m_HasText = 0;
    m_FedThisFrame = 0;
    m_DelayThreshold = 0.25f;
    m_OffsetX = 4.0f;
    m_OffsetY = -42.0f;

    // The Font::String was just constructed, so retail's child notify loop walks nothing.
    IFont* const tipFont = FindMenuFontImp("ToolTip");
    if (m_Text.m_FontIface != tipFont)
    {
        m_Text.m_FontIface = tipFont;
        m_Text.m_LayoutGen = 0;
    }
    if (m_Text.m_MultiLine != 1)
    {
        m_Text.m_MultiLine = 1;
        m_Text.m_LayoutGen = 0;
    }
}

bool CNNToolTipControl::HitTest(Vector const* /*Ray*/)
{
    // slot 4 FUN_0053f330.
    return false;
}

bool CNNToolTipControl::Create(CWin3D* newParent, void* /*Data*/)
{
    // FUN_004bd830 (RET 8).
    Win3DReparent(this, newParent);
    Win3DRegister(this);
    m_Flags = (unsigned char)((m_Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    InitTextDefaults(); // FUN_005a1c50
    m_Width = 0.1f;
    m_Height = 0.1f;
    m_Flags = (unsigned char)(m_Flags & ~WIN3D_VISIBLE);
    m_DrawSubLayer = 7;
    return true;
}

void CNNToolTipControl::RepositionAfterCaption(ToolTipHoverInfo const* info)
{
    // FUN_004bda70 (thiscall, RET 4). Every camera read is off the Win3D scene camera
    // DAT_0067dbf8.
    CSpaceCamera* const cam = GetWin3DSceneCamera();

    // The viewport's top-left corner on the near plane (FUN_004bdd40).
    Vector topLeftLocal;
    cam->ScreenToNearPlane(topLeftLocal, (float)cam->m_Viewport[0],
                           (float)cam->m_Viewport[1]);

    // Through this file's own engine (DAT_00672448).
    Matrix orientation;
    orientation = cam->m_World;
    if (g_ToolTipMath == nullptr)
        g_ToolTipMath = Acquire3DMathEngine();
    Vector topLeft;
    g_ToolTipMath->TransformMatrix(topLeft, orientation, topLeftLocal);

    // The bottom-right corner, inlined with the other operation order, then FUN_00423b90.
    Vector bottomRightLocal;
    bottomRightLocal.x = (float)(
        ((double)cam->m_Viewport[2] - cam->m_ScreenCenterX) / cam->m_XScale * cam->m_ZNear);
    bottomRightLocal.y = (float)(
        ((double)cam->m_Viewport[3] - cam->m_ScreenCenterY) / cam->m_YScale * cam->m_ZNear);
    bottomRightLocal.z = -cam->m_ZNear;
    orientation = cam->m_World;
    Vector bottomRight;
    Win3DTransformByMatrix(bottomRight, orientation, bottomRightLocal);

    Vector ray;
    Win3DGetMouseRay(&ray); // FUN_0059da70

    // The ray scaled onto z = -1; the reciprocal stays unrounded for all three products.
    double const rayScale = -1.0 / (double)ray.z;
    float posX = (float)((double)ray.x * rayScale);
    float posY = (float)((double)ray.y * rayScale);
    float posZ = (float)(rayScale * (double)ray.z);

    // Only the left edge of the top-left corner and the right / bottom of the bottom-right
    // corner are projected.
    float const boundLeft =
        (float)((double)topLeft.x * (-1.0 / (double)topLeft.z));
    double const boundScale = -1.0 / (double)bottomRight.z;
    float const boundRight = (float)((double)bottomRight.x * boundScale);
    float const boundVert = (float)((double)bottomRight.y * boundScale);

    // A live hover anchors at its world box's corner instead. The reciprocal rounded to a float
    // scales Y and Z; X uses the unrounded one.
    if (info->m_Live != 0)
    {
        double const scale = -1.0 / info->m_WorldPos[2];
        float const storedScale = (float)scale;
        posX = (float)(((double)info->m_WorldPos[0] - info->m_HalfExtents[0]) * scale);
        posY = (float)(((double)info->m_WorldPos[1] - info->m_HalfExtents[1]) * storedScale);
        posZ = (float)((double)info->m_WorldPos[2] * storedScale);
        posX = (float)((double)posX + 0.004f);
        posY = (float)((double)posY - 0.03f);
    }

    // The caption's font scale at the CURRENT depth, then its extent.
    m_Text.SetScale(0.35f, m_Position.z);
    int extent[2] = {0, 0};
    m_Text.GetExtent(extent);

    // (width + 4), widened as unsigned, over (near/near)*xscale.
    double const extentW = (unsigned)extent[0] + 4;
    double const width = extentW / (((double)cam->m_ZNear / cam->m_ZNear) * cam->m_XScale);
    // The clamps are ordered compares: unordered values pass.
    if (posX + width > boundRight)
        posX = (float)(boundRight - width);
    if (posX < boundLeft)
        posX = (float)((double)boundLeft + 0.004f);

    double const vertBias = (double)m_OffsetY * m_TextScale;
    if (posY + vertBias < boundVert)
        posY = (float)(posY - vertBias * 1.5f);

    Vector const newPosition = {posX, posY, posZ};
    SetPosition(&newPosition);
}

void CNNToolTipControl::Draw()
{
    // LAB_004bdfe0.
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
    {
        return;
    }
    if (GetGameOption(GAME_OPT_DRAW_TEXT_CONTROLS) == 0)
    {
        return;
    }
    if ((m_Flags & WIN3D_VISIBLE) == 0)
    {
        return;
    }
    if (IsLetterboxVisible()) // FUN_0041a3e0
    {
        return;
    }

    Win3DFlushBeforeOverlayDraw(); // FUN_0045a9f0

    Win3DSetDepthWrite(0);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);

    m_Text.SetScale(0.35f, m_Position.z);
    m_Bounds[3] = -m_Height;
    m_Bounds[2] = m_Width;
    m_Bounds[0] = 0.0f;
    m_Bounds[1] = 0.0f;
    int extent[2];
    m_Text.GetExtent(extent);
    m_Width = (float)(unsigned)extent[0];
    m_Height = (float)(unsigned)extent[1];

    ProjectedPoint const screen = ProjectUIPoint(&m_Position);
    if (m_DrawBackground != 0)
    {
        float const padW = m_Width + 3.0f;
        float const padH = m_Height + 2.0f;
        float const x0 = (float)std::floor((double)screen.x);
        float const y0 = (float)std::floor((double)screen.y);
        float const x1 = x0 + padW;
        float const y1 = y0 + padH;

        Win3DPushProjection();
        Win3DSetOrtho2D();

        unsigned char fillRGBA[4] = {
            (unsigned char)(m_BackgroundColor & 0xff),
            (unsigned char)((m_BackgroundColor >> 8) & 0xff),
            (unsigned char)((m_BackgroundColor >> 16) & 0xff),
            (unsigned char)((m_BackgroundColor >> 24) & 0xff)};
        Win3DColor4Ubv(fillRGBA);
        Win3DDisable(WIN3D_TEXTURE2D);
        Win3DBegin(WIN3D_QUADS);
        Win3DVertex3f(x0, y0, 0.0f);
        Win3DVertex3f(x1, y0, 0.0f);
        Win3DVertex3f(x1, y1, 0.0f);
        Win3DVertex3f(x0, y1, 0.0f);
        Win3DEnd();

        // The outline in DAT_00679bb4.
        Win3DColor4Ubv(g_HUDChromeColorRGBA);
        Win3DBegin(WIN3D_LINE_LOOP);
        Win3DVertex3f(x0, y0, 0.0f);
        Win3DVertex3f(x1, y0, 0.0f);
        Win3DVertex3f(x1, y1, 0.0f);
        Win3DVertex3f(x0, y1, 0.0f);
        Win3DEnd();

        Win3DPopProjection();
    }

    FontAtlasSetDrawColor(m_ColorIdle); // FUN_00417780

    FontStringDrawOrigin origin;
    origin.m_X = screen.x + 1.0f;
    origin.m_Y = screen.y;
    origin.m_Scale = m_Width;
    origin.m_Height = m_Height;
    origin.m_HAlign = 1;
    origin.m_VAlign = 0;
    origin.DrawChildren(&m_Text, 0.0f, 0.0f);

    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(1);
}

void CNNToolTipControl::ApplyHover(ToolTipHoverInfo const* info)
{
    // FUN_004bd880 (thiscall, RET 4). No test of Info. Only the record's live fields; the
    // caption, Font::String and m_AuxField of Hover_ stay untouched.
    m_Hover.m_IDs = info->m_IDs;
    m_Hover.m_IDsAlt = info->m_IDsAlt;
    m_Hover.m_WorldPos[0] = info->m_WorldPos[0];
    m_Hover.m_WorldPos[1] = info->m_WorldPos[1];
    m_Hover.m_WorldPos[2] = info->m_WorldPos[2];
    m_Hover.m_HalfExtents[0] = info->m_HalfExtents[0];
    m_Hover.m_HalfExtents[1] = info->m_HalfExtents[1];
    m_Hover.m_HalfExtents[2] = info->m_HalfExtents[2];
    m_Hover.m_Live = info->m_Live;

    // 0x004bd8dc..0x004bd949: three byte-built colour dwords into +0xd8 / +0xd4 / +0xcc, the
    // two flag bytes +0xe1 / +0xe0 = 1 and the text scale +0xb0.
    m_BackgroundColor = 0xFF706143; // bytes 43 61 70 ff
    m_ColorD4 = 0x19e0c387; // bytes 87 c3 e0 19
    m_ColorIdle = 0xFFFFF7B9; // bytes b9 f7 ff ff
    m_TextScale = 0.0011f;
    m_FlagE0 = 1;
    m_DrawBackground = 1;

    wchar_t scratch[0x100];
    wchar_t resolved[0x800];
    if (info->m_CaptionW == nullptr)
    {
        // The stored m_IDsAlt with a capacity of 0x80; on a miss the scratch is emptied, not
        // blanked.
        unsigned const n =
            GetIDsStringWWithRawFallback((unsigned)m_Hover.m_IDsAlt, scratch, 0x80);
        if (n == 0)
            scratch[0] = L'\0';
        wcscpy(resolved, scratch);
    }
    else
    {
        wcscpy(resolved, info->m_CaptionW);
    }

    // A caption of exactly " " (DAT_005cef90) hides the tip.
    if (_wcsicmp(resolved, L" ") == 0)
    {
        m_HasText = 0;
        m_Flags = (unsigned char)(m_Flags & ~WIN3D_VISIBLE);
        return;
    }

    // m_AuxField is a KeyCmd NicknameId: FUN_00577dd0 finds the binding, FUN_00577f50 formats
    // it, and " (" / name / ")" (DAT_005d5ff4 / DAT_005d5ff0) are appended.
    if (info->m_AuxField != 0)
    {
        KeyBindingLookup lookup = {};
        if (KeyMapFindActiveBinding((unsigned)info->m_AuxField, &lookup)
            && lookup.virtualKey != 0)
        {
            KeyMapFormatBindingName(&lookup, scratch, 0x100);
            wcscat(resolved, L" (");
            wcscat(resolved, scratch);
            wcscat(resolved, L")");
        }
    }

    SetText(resolved);            // TextWin slot 28
    RepositionAfterCaption(info); // FUN_004bda70
}

void CNNToolTipControl::UpdateFromHover(ToolTipHoverInfo const* info)
{
    // FUN_004bdea0. No null test on Info (the rollover's FUN_004b5ca0 reads it first).
    m_FedThisFrame = 1;
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        m_HasText = 0;
        m_Flags = (unsigned char)(m_Flags & ~WIN3D_VISIBLE);
        return;
    }

    NNRolloverFeedHoverGlobal(info); // FUN_004b62b0

    // The applied value of "enable_tooltips" against 0.999 (DAT_005c8b68, a double): only a
    // value below it bails. No null test.
    PerfOption* opt = FindPerfOption("enable_tooltips");
    if ((double)opt->applied < 0.999)
        return;

    if (m_HasText != 0)
    {
        bool const sameIDs = (m_Hover.m_IDs == info->m_IDs);
        bool const sameLive = (m_Hover.m_Live == info->m_Live);
        bool samePos = true;
        if (m_Hover.m_Live != 0)
            samePos = (m_Hover.m_WorldPos[0] == info->m_WorldPos[0]
                        && m_Hover.m_WorldPos[1] == info->m_WorldPos[1]);
        if (sameIDs && sameLive && samePos)
        {
            m_Flags = (unsigned char)(m_Flags & ~WIN3D_VISIBLE);
            return;
        }
        m_HasText = 0;
        m_DelayRemain = 0.0f;
        m_DelayAccum = 0.0f;
    }

    bool const needRebuild =
        (m_Hover.m_IDs != info->m_IDs) || (m_Hover.m_Live != info->m_Live)
        || (m_Hover.m_Live != 0
            && (m_Hover.m_WorldPos[0] != info->m_WorldPos[0]
                || m_Hover.m_WorldPos[1] != info->m_WorldPos[1]))
        || (m_Built == 0);
    if (needRebuild)
    {
        if (m_DelayRemain <= 0.0f && m_DelayAccum < m_DelayThreshold)
            return;
        ApplyHover(info);
    }
    m_Flags = (unsigned char)(m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
}

void CNNToolTipControl::TickToolTip(double deltaSeconds)
{
    // FUN_004bdda0.
    if (m_FedThisFrame == 0)
    {
        m_Flags = (unsigned char)(m_Flags & ~WIN3D_VISIBLE);
        m_HasText = 0;
    }
    m_FedThisFrame = 0;

    if (GetClientMouseCursorDrawFlag() == 0)
    {
        m_HasText = 0;
        m_Flags = (unsigned char)(m_Flags & ~WIN3D_VISIBLE);
        return;
    }

    unsigned char flagsByte = m_Flags;
    if ((flagsByte & 0x02) == 0)
    {
        m_Flags = (unsigned char)(flagsByte & 0xfe);
        if (m_DelayRemain > 0.0f)
        {
            m_DelayRemain = (float)(m_DelayRemain - deltaSeconds);
            if (m_DelayRemain < 0.0f)
                m_DelayRemain = 0.0f;
        }
    }
    else
    {
        m_DelayRemain = m_DelayThreshold;
    }

    m_Built = (unsigned char)((m_Flags >> 1) & 1);
    m_Flags = (unsigned char)(m_Flags & ~WIN3D_VISIBLE);

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    if (g_TipCursorX == cursorX && g_TipCursorY == cursorY)
        m_DelayAccum += deltaSeconds;
    else
    {
        g_TipCursorX = cursorX;
        g_TipCursorY = cursorY;
        m_DelayAccum = 0.0f;
    }

    // With a mouse button down (DAT_00616850 & 3) the +0x159 latch goes up, so FUN_004bdea0
    // keeps the tip hidden for the hover it was clicked on.
    if ((GetClientMouseButtons() & 3) != 0)
        m_HasText = 1;
}

void CNNToolTipControl::HideNow()
{
    // FUN_004be390.
    m_Flags = (unsigned char)(m_Flags & ~WIN3D_VISIBLE);
    m_HasText = 0;
}

void NNToolTipFeedHover(ToolTipHoverInfo const* info)
{
    // FUN_004be370: only the singleton is tested; Info is passed on as is.
    if (g_ToolTipSingleton == nullptr)
        return;
    g_ToolTipSingleton->UpdateFromHover(info);
}

void CNNToolTipControl::ReadHover(ToolTipHoverInfo* out) const
{
    // FUN_004be2f0's body (0x004be2f9).
    out->m_IDs = m_Hover.m_IDs;
    out->m_IDsAlt = m_Hover.m_IDsAlt;
    out->m_WorldPos[0] = m_Hover.m_WorldPos[0];
    out->m_WorldPos[1] = m_Hover.m_WorldPos[1];
    out->m_WorldPos[2] = m_Hover.m_WorldPos[2];
    out->m_HalfExtents[0] = m_Hover.m_HalfExtents[0];
    out->m_HalfExtents[1] = m_Hover.m_HalfExtents[1];
    out->m_HalfExtents[2] = m_Hover.m_HalfExtents[2];
    out->m_Live = m_Hover.m_Live;
}

bool NNToolTipReadHover(ToolTipHoverInfo* out)
{
    // FUN_004be2f0.
    if (g_ToolTipSingleton == nullptr)
        return false;
    g_ToolTipSingleton->ReadHover(out);
    return true;
}

void ToolTipHoverInfo::Reset()
{
    // FUN_004963a0. No null test on Info.
    m_IDsAlt = 0;
    m_IDs = -1;
    m_AuxField = 0;
    if (m_CaptionW != nullptr && m_CaptionW[0] != L'\0')
        m_CaptionW[0] = L'\0';
    m_Live = 0;
}

void NNToolTipTickGlobal(double deltaSeconds)
{
    // FUN_004be2b0.
    if (g_ToolTipSingleton == nullptr)
        return;
    g_ToolTipSingleton->TickToolTip(deltaSeconds);
}

void NNToolTipHideGlobal()
{
    if (g_ToolTipSingleton == nullptr)
        return;
    g_ToolTipSingleton->HideNow();
}

bool NNToolTipWasFedThisFrame()
{
    // FUN_004be2d0: the singleton's +0x164 byte, false without one.
    if (g_ToolTipSingleton == nullptr)
        return false;
    return g_ToolTipSingleton->BFedThisFrame() != 0;
}

CNNToolTipControl* GetNNToolTipSingleton()
{
    return g_ToolTipSingleton;
}

// DAT_00672410 -- WINFACTORY<ToolTip>, static init LAB_004be280 (FUN_004be3b0("ToolTip")).
CToolTipFactory g_ToolTipFactory("ToolTip");

CWin3D* CToolTipFactory::Create(CWin3D* parent, void* payload)
{
    // FUN_004be420 (RET 8): operator new(0x170); the singleton is DAT_0067244c.
    CNNToolTipControl* const tip = new CNNToolTipControl();
    tip->m_Flags = (unsigned char)(tip->m_Flags & ~WIN3D_VISIBLE);
    g_ToolTipSingleton = tip;
    tip->m_ClassName = m_ClassName;
    if (!tip->Create(parent, payload))
    {
        delete tip;
        return nullptr;
    }
    return tip;
}
