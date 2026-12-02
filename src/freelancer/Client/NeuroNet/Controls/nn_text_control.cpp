// The text label and edit box: construction, Init and Create, text and font setting, drawing,
// mouse and key input and the properties. Declared in nn_text_control.h.
//
// Retail: freelancer.exe, classes TextControl and EditControl.

#include "NeuroNet/Controls/nn_text_control.h"
#include "Space/HUD/hud_widescreen.h"   // port-only (widescreen)

#include "Common/Fonts/font_imp.h"
#include "Common/Fonts/font_atlas.h"
#include "Common/Fonts/font_string.h"
#include "Core/game_options.h"
#include "Core/globals.h"                // GetClientFrameTimeCapped (FUN_0042d680)
#include "Common/Fonts/ids_strings.h"
#include "Common/mouse.h"          // GetClientSoftwareCursor (DAT_00616840 / DAT_00616844)
#include "Interface/ui_sounds.h"
#include "NeuroNet/Controls/nn_ui_pulse.h"
#include "Space/Cameras/space_camera.h"           // CSpaceCamera (DAT_0067dbf8 fields)
#include "Interface/text_win.h"
#include "Interface/tooltip_hover.h"          // ToolTipHoverInfo, NNToolTipFeedHover (FUN_004be370)
#include "Interface/win3d.h"
#include "Interface/win3d_engine_submit.h"    // Win3DRayHitsAABBHalfExtents (FUN_005a1130)
#include "Interface/win3d_immediate.h"
#include "Interface/win_factory.h"

#include "common_csys.h"      // Acquire3DMathEngine (FUN_005b73e0)
#include "common_ini.h"
#include "x86math.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <string>

// Retail DAT_0067d88c -- WINFACTORY<TextControl> (static init LAB_00589af0: FUN_0058c0b0
// "TextControl" + atexit LAB_00589b10 -> FUN_00579380). Its Create FUN_0058c120 (vftable
// 0x005e50d8) is the template's, operator_new(0x3a0).
CWinfactory<CNNTextControl> g_TextControlFactory("TextControl");

namespace
{
    // DAT_0067d8c8 -- how many TextControls hold a typewriter run (+0x389). The ctor clamps it
    // to 0 from below; the dtor and property 0x50 decrement it and stop UI sound slot 0xb when
    // it reaches zero.
    int g_TextControlTypingCount = 0;

    // DAT_0067d8c4 -- TextControl's cached 3D math engine (FUN_005b73e0 on first use).
    CI3DMathEngine* g_TextControlMath = nullptr;

    // The second argument every Font::String scale call (FUN_004145d0) of this class gets.
    float TextDepth(CNNTextControl const* self)
    {
        return self->m_Offset.z + self->position.z;
    }

    // Property 0x23 carries the two trim values as float bits in its dword arguments.
    void TrimFromBits(float* trim, uintptr_t bits)
    {
        *reinterpret_cast<unsigned*>(trim) = (unsigned)bits;
    }
}

CNNTextControl::CNNTextControl()
{
    // FUN_00589ba0.
    m_OverrideColour[0] = 0;
    m_OverrideColour[1] = 0;
    m_OverrideColour[2] = 0;
    m_OverrideColour[3] = 0;
    m_PendingText = nullptr;
    m_PendingCapacity = 0;
    for (int index = 0; index < 4; ++index)
    {
        m_BlinkColourOn[index] = 0;
        m_BlinkColourOff[index] = 0;
    }
    m_Width = 0.0f;
    m_Height = 0.0f;
    m_Highlighted = 0;
    m_Justification = 0;
    // DAT_00679bb0 at full alpha.
    m_TextColour = (g_NNPaletteCyan & 0x00ffffffUL) | 0xff000000UL;
    m_Field338 = -1;
    m_Field33c = -1;
    m_LineCount = 0;
    TrimFromBits(&m_TrimLeft, 0);
    TrimFromBits(&m_TrimRight, 0);
    m_TextToolTipIDs = 0;
    m_Clickable = 0;
    m_ColourOverride = 0;
    m_Typewriter = 0;
    m_TypedCount = 1;
    m_TypeElapsed = 0.0f;
    m_TypeInterval = 0.05f;
    m_TopLeftAnchor = 0;
    m_Blink = 0;
    m_BlinkPhase = 0;
    m_BlinkElapsed = 0.0f;
    m_HoverPulse = 1;
    m_Typing = 0;
    if (g_TextControlTypingCount < 0)
        g_TextControlTypingCount = 0;

    // operator_new(0x34) + FUN_004144b0.
    m_FontString = static_cast<FontString*>(::operator new(sizeof(FontString)));
    m_FontString->Construct();
    m_CachedPlacementValid = 0;
    m_UseCachedPlacement = 0;
    m_InCaptureList = 0;
}

CNNTextControl::~CNNTextControl()
{
    // FUN_00589d50.
    if (m_Typing != 0)
    {
        // End the typewriter run; the full pending text goes into the Font::String.
        m_Typing = 0;
        g_TextControlTypingCount = g_TextControlTypingCount - 1;
        if (g_TextControlTypingCount <= 0)
            StopUISoundSlot(UI_SOUND_TYPING_CHARACTERS);   // FUN_005646e0(0xb)
        wchar_t* const text = m_PendingText;
        m_FontString->SetScale(m_Width, TextDepth(this));
        m_FontString->SetText(text);
    }
    m_FontString->ClearContents(); // FUN_004144f0

    // The Font::String's own destructor inlined (FUN_004144f0 again; the clear left no child).
    FontString* const string = m_FontString;
    if (string != nullptr)
    {
        string->ClearContents();
        operator delete[](string->m_ChildBegin);
        string->m_ChildBegin = nullptr;
        string->m_ChildEnd = nullptr;
        string->m_ChildCap = nullptr;
        ::operator delete(string);
    }
    m_FontString = nullptr;

    if (m_InCaptureList != 0)
        Win3DRemoveCapture(this);   // FUN_0059d960

    if (m_PendingText != nullptr)
    {
        free(m_PendingText);
        m_PendingText = nullptr;
        m_PendingCapacity = 0;
    }
}

void CNNTextControl::Init(char const* styleName, Vector const* inPosition, char const* hardpoint,
                         float inWidth, float inHeight, float fontScale, unsigned ids, int inJustification,
                         int inTextToolTipIDs, unsigned char inTopLeftAnchor)
{
    // FUN_0058a110. FontScale has no read in the body.
    (void)fontScale;
    m_TopLeftAnchor = inTopLeftAnchor;

    if (styleName != nullptr)
    {
        // FUN_0058a740's body, inlined in retail.
        IFont* const font = FindMenuFontImp(styleName);
        if (font != nullptr)
            SetFont(font);
    }

    m_Offset = *inPosition;

    if (hardpoint != nullptr)
    {
        strcpy(m_HardpointName, hardpoint);
        MatrixSetIdentity(attachOrientation);
        attachPosition.z = 0.0f;
        attachPosition.y = 0.0f;
        attachPosition.x = 0.0f;
        // The current parent resolves the hardpoint; the result is not looked at.
        CWin3D* const parentWin = GetParent();
        if (parentWin != nullptr)
        {
            CWinControl* const parentControl = parentWin->AsWinControl();
            if (parentControl != nullptr)
                parentControl->GetHardpointTransform(hardpoint, &attachXform);
        }
    }

    m_Height = inHeight;
    m_Width = inWidth;
    SetIDs(ids);                    // FUN_0058a5f0
    m_Justification = inJustification;
    m_TextToolTipIDs = inTextToolTipIDs;
}

bool CNNTextControl::Create(CWin3D* newParent, void* data)
{
    // FUN_00589ed0 (RET 8). Win3D's Create FUN_004b5060 is inlined in retail.
    CWin3D::Create(newParent, nullptr);

    INIReader* const ini = static_cast<INIReader*>(data);
    if (ini != nullptr && ini->ReadValue())
    {
        do
        {
            if (ini->IsValue("font"))
            {
                // Through FUN_004ea670, not SetFont FUN_0058a740.
                IFont* const font = FindMenuFontImp(ini->GetValueString());
                if (font != nullptr)
                    m_FontString->SetFont(font);
            }
            else if (ini->IsValue("offset"))
            {
                // The values are read in the order 1, 0, 2.
                float const y = (float)ini->GetValueFloat(1);
                float const x = ini->GetValueFloat(0);
                float const z = ini->GetValueFloat(2);
                m_Offset = {x, y, z};
            }
            else if (ini->IsValue("hardpoint"))
            {
                // Unlike Init, the name is NOT copied to +0x1d0.
                MatrixSetIdentity(attachOrientation);
                attachPosition.z = 0.0f;
                attachPosition.y = 0.0f;
                attachPosition.x = 0.0f;
                // The NEW parent (the argument, not +0x04) resolves it; the result is not
                // looked at.
                if (newParent != nullptr)
                {
                    CWinControl* const parentControl = newParent->AsWinControl();
                    if (parentControl != nullptr)
                        parentControl->GetHardpointTransform(ini->GetValueString(),
                                                             &attachXform);
                }
            }
            else if (ini->IsValue("width"))
            {
                m_Width = ini->GetValueFloat(0);
            }
            else if (ini->IsValue("height"))
            {
                m_Height = ini->GetValueFloat(0);
            }
            else if (ini->IsValue("font_scale"))
            {
                // Matched and skipped, no read.
            }
            else if (ini->IsValue("stringID"))
            {
                SetIDs((unsigned)(long)ini->GetValueFloat(0));
            }
            else if (ini->IsValue("justification"))
            {
                m_Justification = (long)ini->GetValueFloat(0);
            }
            else if (ini->IsValue("tooltip"))
            {
                m_TextToolTipIDs = (long)ini->GetValueFloat(0);
            }
        } while (ini->ReadValue());
    }

    // The parent is re-placed at its own position, which positions this control with it.
    CWin3D* const parentWin = GetParent();
    if (parentWin != nullptr)
        parentWin->SetPosition(&parentWin->position);
    return true;
}

bool CNNTextControl::HitTest(Vector const* ray)
{
    // LAB_0058a230 (RET 4).
    if (m_TextToolTipIDs == 0 && m_Clickable == 0)
        return false;

    // The sums Position + Offset stay at full precision; each half extent is rounded to a float
    // first.
    double const sumX = (double)position.x + (double)m_Offset.x;
    double const sumY = (double)position.y + (double)m_Offset.y;
    float const centreZ =
        (float)((double)position.z + (double)m_Offset.z);
    float const halfWidth = m_Width * 0.5f;   // DAT_005c75e0
    float const halfHeight = m_Height * 0.5f;
    float const centreX = (float)(sumX + (double)halfWidth);
    float const centreY = (float)(sumY - (double)halfHeight);

    Vector const halfExtents = {halfWidth, halfHeight, 0.0f};
    Transform xform = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                       {centreX, centreY, centreZ}};
    if (!Win3DRayHitsAABBHalfExtents(&halfExtents, &xform, ray)) // FUN_005a1130
        return false;

    if (m_TextToolTipIDs != 0)
    {
        ToolTipHoverInfo info;
        info.m_AuxField = 0;                              // +0x44
        info.m_IDs = m_TextToolTipIDs;
        info.m_IDsAlt = m_TextToolTipIDs;
        info.m_Live = 1;
        info.m_WorldPos[0] = centreX;
        info.m_WorldPos[1] = centreY;
        info.m_WorldPos[2] = centreZ;
        info.m_HalfExtents[0] = halfWidth;
        info.m_HalfExtents[1] = halfHeight;
        info.m_HalfExtents[2] = 0.0f;
        NNToolTipFeedHover(&info);                      // FUN_004be370
    }

    CWin3D* const parentWin = GetParent();
    if (parentWin != nullptr)
    {
        CWinControl* const parentControl = parentWin->AsWinControl();
        if (parentControl != nullptr)
            parentControl->SetProperty(WIN_NOTIFY_TEXT_HOVER, reinterpret_cast<uintptr_t>(AsWinControl()), 0);
    }
    return true;
}

bool CNNTextControl::MouseEvent(Win3DMouseEvent const* event)
{
    // FUN_0058ad90 (RET 4).
    if (m_Clickable == 0)
        return false;

    if (event->button == WIN3D_MOUSE_LEFT && event->action == WIN3D_MOUSE_DOUBLE_CLICK &&
        parent != nullptr)
    {
        CWinControl* const parentControl = parent->AsWinControl();
        if (parentControl != nullptr)
            parentControl->SetProperty(WIN_NOTIFY_DOUBLE_CLICK, reinterpret_cast<uintptr_t>(AsWinControl()), 0);
    }

    if (m_InCaptureList != 0)
    {
        m_InCaptureList = 0;
        Win3DRemoveCapture(this);
        if (event->button != WIN3D_MOUSE_LEFT)
            return false;
        if (event->action == WIN3D_MOUSE_RELEASE)
        {
            // True with or without a parent.
            if (parent == nullptr)
                return true;

            CWinControl* const parentControl = parent->AsWinControl();
            if (parentControl != nullptr)
                parentControl->SetProperty(WIN_NOTIFY_CLICK, reinterpret_cast<uintptr_t>(AsWinControl()),
                                           0);
            return true;
        }
    }

    // Onto the capture stack (FUN_0059d8d0).
    if (event->button != WIN3D_MOUSE_LEFT || event->action == WIN3D_MOUSE_RELEASE)
        return false;
    m_InCaptureList = 1;
    Win3DPushCapture(this);
    return true;
}

void CNNTextControl::SetOrientation(Matrix const* newOrientation)
{
    // LAB_0058af70 (RET 4).
    m_Attached = 1;
    Matrix attach;
    GetAttachOrientation(&attach);   // slot 40
    if (g_TextControlMath == nullptr)
        g_TextControlMath = Acquire3DMathEngine();
    Matrix product;
    g_TextControlMath->MulMatrix(product, *newOrientation,
                                 attach);
    orientation = product; // +0x3c
}

void CNNTextControl::UpdateInactive()
{
    // LAB_0058afd0. Slot 12 on every inactive child.
    for (CWin3D* child = childHead; child != nullptr; child = child->nextSibling)
    {
        if ((child->m_Flags & WIN3D_ACTIVE) == 0)
            child->UpdateInactive();
    }
    // The typewriter stops: the same flush as property 0x50.
    if (m_Typing == 0)
        return;

    m_Typing = 0;
    g_TextControlTypingCount = g_TextControlTypingCount - 1;
    if (g_TextControlTypingCount <= 0)
        StopUISoundSlot(UI_SOUND_TYPING_CHARACTERS);           // FUN_005646e0(0xb)
    m_FontString->SetScale(m_Width, TextDepth(this));
    m_FontString->SetText(m_PendingText);             // FUN_00415860
}

void CNNTextControl::Update()
{
    // FUN_0058b060.
    CWin3D::Update(); // FUN_005a17b0

    // The typewriter runs while +0x362 is set, the Font::String has a child slot (read inline,
    // no layout rebuild), the control is visible and the local server tick is not held
    // (FUN_0042d740).
    bool const hasChildren =
        m_FontString->m_ChildBegin != nullptr && (m_FontString->m_ChildEnd - m_FontString->m_ChildBegin) != 0;
    if (m_Typewriter != 0 && hasChildren && (m_Flags & WIN3D_VISIBLE) != 0 && !ShouldSkipLocalServerTick())
    {
        // An empty pending text takes a copy of the Font::String's text; with no text there, a
        // non-empty pending text is emptied.
        if (m_PendingText == nullptr || m_PendingText[0] == L'\0')
        {
            wchar_t const* const source = m_FontString->m_Text;
            if (source != nullptr)
            {
                unsigned const len = (unsigned)wcslen(source);
                HUDWideText pending = {m_PendingText, m_PendingCapacity};
                pending.Reserve(len + 1);
                m_PendingText = pending.m_Text;
                m_PendingCapacity = pending.m_Capacity;
                wcsncpy(m_PendingText, source, len);
                m_PendingText[len] = L'\0';
            }
            else if (m_PendingText != nullptr && m_PendingText[0] != L'\0')
            {
                m_PendingText[0] = L'\0';
            }
        }
        // Still nothing to type: on to the blink.
        if (m_PendingText != nullptr && m_PendingText[0] != L'\0')
        {
            // An elapsed time of exactly 0 (DAT_005c7474) starts the run (FUN_00564650(0xb)),
            // which takes a typing reference once.
            if (m_TypeElapsed == 0.0f)
            {
                PlayUISoundSlotFlag1(0xb);
                if (m_Typing == 0)
                {
                    m_Typing = 1;
                    g_TextControlTypingCount = g_TextControlTypingCount + 1;
                }
            }
            m_TypeElapsed = (float)(GetClientFrameTimeCapped() +
                                             (double)m_TypeElapsed);
            int const length =
                m_PendingText != nullptr ? (int)wcslen(m_PendingText) : 0;
            while (m_TypeElapsed > m_TypeInterval)
            {
                m_TypeElapsed = m_TypeElapsed - m_TypeInterval;
                m_TypedCount = m_TypedCount + 1;
                if (m_TypedCount < length)
                    continue;

                m_Typewriter = 0; // before the +0x389 test
                if (m_Typing == 0)
                    continue;

                m_Typing = 0;
                g_TextControlTypingCount = g_TextControlTypingCount - 1;
                if (g_TextControlTypingCount <= 0)
                    StopUISoundSlot(UI_SOUND_TYPING_CHARACTERS);
                m_FontString->SetScale(m_Width, TextDepth(this));
                m_FontString->SetText(m_PendingText);
            }
        }
    }
    else if (m_Typing != 0)
    {
        // A run in progress ends when the control is hidden or its Font::String has no child
        // slot.
        if ((m_Flags & WIN3D_VISIBLE) == 0 || !hasChildren)
        {
            m_Typing = 0;
            g_TextControlTypingCount = g_TextControlTypingCount - 1;
            if (g_TextControlTypingCount <= 0)
                StopUISoundSlot(UI_SOUND_TYPING_CHARACTERS);
            m_FontString->SetScale(m_Width, TextDepth(this));
            m_FontString->SetText(m_PendingText);
        }
    }

    // The colour blink. The sum is stored as a float but compared (with 1.0f, DAT_005c75dc) at
    // full precision.
    if (m_Blink == 0)
        return;
    double sum = GetClientFrameTimeCapped() + (double)m_BlinkElapsed;
    m_BlinkElapsed = (float)sum;
    if (sum > 1.0)
    {
        // Whole seconds subtracted, the phase toggling each time.
        unsigned char phase = m_BlinkPhase;
        do
        {
            sum = sum - 1.0;
            phase = (unsigned char)(phase == 0);
        } while (sum > 1.0);
        m_BlinkElapsed = (float)sum;
        m_BlinkPhase = phase;
    }
    if (m_BlinkPhase != 0)
        memcpy(m_OverrideColour, m_BlinkColourOn, sizeof(m_OverrideColour));
    else
        memcpy(m_OverrideColour, m_BlinkColourOff, sizeof(m_OverrideColour));
}

void CNNTextControl::SetIDs(unsigned ids)
{
    // FUN_0058a5f0.
    if (ids != 0)
    {
        wchar_t buffer[0x1000];
        unsigned const count = GetIDsStringWWithRawFallback(ids, buffer, 0x1000); // FUN_004347e0
        // "IDS?" when the lookup copied nothing.
        std::wstring temp;
        if (count == 0)
            temp.assign(L"IDS?");
        else
            temp.assign(buffer, count);
        m_FontString->SetScale(m_Width, TextDepth(this)); // FUN_004145d0
        m_FontString->SetText(temp.c_str());            // FUN_00415860
        return;
    }
    // DAT_005c8ce0.
    m_FontString->SetScale(m_Width, TextDepth(this));
    m_FontString->SetText(L"");
}

void CNNTextControl::SetText(wchar_t const* text)
{
    // FUN_0058a530.
    m_FontString->SetScale(m_Width, TextDepth(this));
    m_FontString->SetText(text);
}

void CNNTextControl::SetNumberText(char const* format)
{
    // FUN_0058a580.
    m_FontString->SetScale(m_Width, TextDepth(this));
    FontStringSetNumberText(m_FontString, format);
}

void CNNTextControl::SetFont(IFont* font)
{
    // FUN_0058a740. The kind byte of a child slot is not looked at: every child gets its vt+8.
    if (m_FontString->m_FontIface == font)
        return;
    m_FontString->m_FontIface = font;
    for (unsigned index = 0;
         m_FontString->m_ChildBegin != nullptr &&
         index < (unsigned)(m_FontString->m_ChildEnd - m_FontString->m_ChildBegin);
         ++index)
    {
        // The argument is re-read from +0x1c each pass; no null test.
        m_FontString->m_ChildBegin[index].child->BindFont(m_FontString->m_FontIface);
    }
    m_FontString->m_LayoutGen = 0;
}

void CNNTextControl::SetFontByName(char const* styleName)
{
    // FUN_0058a790; the rest is FUN_0058a740's body, inlined in retail.
    IFont* const font = FindMenuFontImp(styleName);
    if (font == nullptr)
        return;
    SetFont(font);
}

void CNNTextControl::SetWidth(float newWidth)
{
    // FUN_0058b730.
    m_Width = newWidth;
    m_FontString->SetScale(m_Width, TextDepth(this));
}

void CNNTextControl::SetCachedDraw(unsigned char cached, unsigned char invalidate)
{
    // FUN_0058ad70.
    m_UseCachedPlacement = cached;
    if (invalidate != 0)
        m_CachedPlacementValid = 0;
}

void CNNTextControl::SetPosition(Vector const* newPosition)
{
    // LAB_0058ae70. Keep the requested anchor separately; the base WinControl position is
    // the rectangle's upper-left corner when m_TopLeftAnchor is clear.
    m_RequestedPosition = *newPosition;
    m_Attached = 1;
    Vector attach;
    GetAttachPosition(&attach);
    if (m_TopLeftAnchor == 0)
    {
        attach.x -= m_Width * 0.5f;
        attach.y += m_Height * 0.5f;
    }

    Vector placed = {newPosition->x, newPosition->y, newPosition->z};
    if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
    {
        placed.x += attach.x;
        placed.y += attach.y;
        placed.z += attach.z;
    }
    CWinControl::SetPosition(&placed); // a direct base call
    if (m_Width > 0.0f)
        m_FontString->SetScale(m_Width, TextDepth(this));
}

void CNNTextControl::Draw()
{
    // Port-only: owners that walk their children themselves (CHUDTargetBase, NN_MainButton)
    // reach this without the Win3D draw walk, so the control sets its own HUD shift.
    WidescreenHUDShiftScope const widescreenScope(WidescreenHUDShiftPixelsFor(this), true);
    // LAB_0058a7f0: options 6, 9 and 0x13 gate the draw before the child walk.
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_NEURONET) == 0)
        return;
    if (GetGameOption(GAME_OPT_DRAW_TEXT_CONTROLS) == 0)
        return;

    // FUN_0059e5c0: the children first (no visibility test of its own).
    DrawChildren();

    if (m_Typewriter != 0)
    {
        // An empty pending text takes the Font::String's text.
        if (m_PendingText == nullptr || m_PendingText[0] == L'\0')
        {
            HUDWideText pending = {m_PendingText, m_PendingCapacity};
            pending.Assign(m_FontString->m_Text, 0xffffffff);
            m_PendingText = pending.m_Text;
            m_PendingCapacity = pending.m_Capacity;
        }
        if (m_PendingText != nullptr && m_PendingText[0] != L'\0')
        {
            // Past 0x3ff characters (unsigned) the run is cut there: the typewriter goes off
            // and a live run shows the whole text.
            if ((unsigned)m_TypedCount > 0x3ff)
            {
                m_TypedCount = 0x3ff;
                m_Typewriter = 0;            // before the +0x389 test
                if (m_Typing != 0)
                {
                    m_Typing = 0;
                    g_TextControlTypingCount = g_TextControlTypingCount - 1;
                    if (g_TextControlTypingCount <= 0)
                        StopUISoundSlot(UI_SOUND_TYPING_CHARACTERS);
                    wchar_t* const whole = m_PendingText;
                    Vector sum;
                    Win3DVec3Add(&sum, &position, &m_Offset); // FUN_00423b30
                    m_FontString->SetScale(m_Width, sum.z);
                    m_FontString->SetText(whole);
                }
            }
            // The first m_TypedCount characters become the text shown.
            wchar_t typed[0x400];
            wcsncpy(typed, m_PendingText, (size_t)m_TypedCount);
            typed[m_TypedCount] = L'\0';
            float const typedDepth = position.z + m_Offset.z; // FUN_00422b80
            m_FontString->SetScale(m_Width, typedDepth);
            m_FontString->SetText(typed);
        }
    }

    // Each sum rounded to a float (FUN_00422b80).
    Vector const world = {position.x + m_Offset.x, position.y + m_Offset.y,
                          position.z + m_Offset.z};
    m_FontString->SetScale(m_Width, world.z);
    // No line: nothing more, and no depth-test call.
    if (m_FontString->ChildCount() == 0) // FUN_004145a0
        return;
    // No font: "Normal", through FUN_004ea670's body inline.
    if (m_FontString->m_FontIface == nullptr)
        m_FontString->SetFont(FindMenuFontImp("Normal"));
    if (m_FontString->m_FontIface == nullptr)
    {
        Win3DDisable(WIN3D_DEPTH_TEST);
        return;
    }
    // -z against 0.001 (DAT_005c75f8, a double): below returns without the depth-test call;
    // equal or unordered go on.
    if (-(double)world.z < 0.001)
        return;

    // The colour (FUN_00417780).
    if (m_ColourOverride != 0)
    {
        unsigned long packedOverride;
        memcpy(&packedOverride, m_OverrideColour, sizeof(packedOverride));
        FontAtlasSetDrawColor((unsigned)packedOverride);
    }
    else if (m_Highlighted != 0)
    {
        FontAtlasSetDrawColor((unsigned)g_NNPaletteAmber);
    }
    else if ((m_Flags & WIN3D_ACTIVE) == 0)
    {
        FontAtlasSetDrawColor(0xff808080); // bytes 80 80 80 ff
    }
    else
    {
        FontAtlasSetDrawColor((unsigned)m_TextColour); // +0x348
        if (m_Clickable != 0)
        {
            // The cursor (DAT_00616840 / DAT_00616844) onto the near plane of the Win3D camera
            // DAT_0067dbf8, inline.
            CSpaceCamera* const cam = Win3DGetCamera();
            int cursorX = 0;
            int cursorY = 0;
            GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
            Vector nearObject;
            nearObject.x = (float)(
                ((double)cursorX - (double)cam->m_ScreenCenterX) /
                (double)cam->m_XScale * (double)cam->m_ZNear);
            nearObject.y = (float)(
                ((double)cursorY - (double)cam->m_ScreenCenterY) /
                (double)cam->m_YScale * (double)cam->m_ZNear);
            nearObject.z = -cam->m_ZNear;
            // Through a copy of the camera orientation (DAT_0067dbfc, FUN_00423b90), then
            // normalised inline.
            Matrix camOrientation;
            camOrientation = cam->world;
            Vector dir;
            Win3DTransformByMatrix(dir, camOrientation, nearObject);
            double const inv = 1.0 / sqrt((double)dir.x * dir.x +
                                          (double)dir.y * dir.y +
                                          (double)dir.z * dir.z);
            Vector ray;
            ray.x = (float)(dir.x * inv);
            ray.y = (float)(dir.y * inv);
            ray.z = (float)(dir.z * inv);
            // A hit with m_HoverPulse set draws in the pulse colour (FUN_00561da0).
            if (HitTest(&ray) && m_HoverPulse != 0)
            {
                unsigned long pulse = 0;
                NNUIPulseBlendARGB(&pulse);
                FontAtlasSetDrawColor((unsigned)pulse);
            }
        }
    }

    m_LineCount = m_FontString->ChildCount(); // the line count
    // Scale / Height from FUN_004176c0.
    FontStringDrawOrigin origin;
    origin.m_X = 0.0f;
    origin.m_Y = 0.0f;
    origin.m_HAlign = 0;
    origin.m_VAlign = 0;
    float screenWidth = 0.0f;
    float screenHeight = 0.0f;
    TextWinProjectExtent(m_Width, m_Height, world.z, &screenWidth, &screenHeight);
    origin.m_Scale = screenWidth;
    origin.m_Height = screenHeight;
    if (m_UseCachedPlacement != 0)
    {
        // A different surface width drops the cache.
        if (m_CachedSurfaceWidth != g_RenderSurfaceWidth)
            m_CachedPlacementValid = 0;
        if (m_CachedPlacementValid == 0)
        {
            // x moves right by half of (box width - text width); the text width (FUN_00414570)
            // is widened as unsigned.
            m_CachedPlacementValid = 1;
            TextWinProjectPoint(&world, &m_CachedX, &m_CachedY);
            int extent[2] = {0, 0};
            int const* const textExtent = m_FontString->GetExtent(extent);
            double const textWidth =
                (double)(unsigned)textExtent[0];
            m_CachedX = (float)(
                ((double)screenWidth - textWidth) * 0.5 +
                (double)m_CachedX);
            m_CachedSurfaceWidth = g_RenderSurfaceWidth;
        }
        // Left-aligned at the cached point.
        origin.m_HAlign = 0;
        origin.m_X = m_CachedX;
        origin.m_Y = m_CachedY;
    }
    else
    {
        // Aligned by Justification at FUN_00417730(World).
        origin.m_HAlign = (unsigned)m_Justification;
        TextWinProjectPoint(&world, &origin.m_X, &origin.m_Y);
    }
    origin.DrawChildren(m_FontString, m_TrimLeft, m_TrimRight);
    Win3DDisable(WIN3D_DEPTH_TEST);
}

intptr_t CNNTextControl::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // FUN_0058b360.
    switch (msg)
    {
    case WIN_PROP_OFFSET:
    {
        float const* const newOffset = reinterpret_cast<float const*>(a);
        m_Offset = {newOffset[0], newOffset[1], newOffset[2]};
        if (m_MeshHolder.m_EngineInstance == INVALID_INSTANCE_INDEX)
            return 0;
        Vector local;
        GetAttachPosition(&local);   // vt+0xa4
        if (m_TopLeftAnchor == 0)
        {
            local.x = local.x - m_Width * 0.5f; // DAT_005c75e0
            local.y = m_Height * 0.5f + local.y;
        }
        // Without +0x2f4 bit 0 retail copies the Offset itself, not Local (as here).
        Vector sum;
        Vector const* source = &m_Offset;
        if ((m_PositionFlags & WIN_POSITION_ADD_OFFSET) != 0)
        {
            sum.x = local.x + m_Offset.x;
            sum.y = local.y + m_Offset.y;
            sum.z = local.z + m_Offset.z;
            source = &sum;
        }
        Vector copy = {source->x, source->y, source->z};
        CWinControl::SetPosition(&copy); // FUN_005a0880, a direct call
        return 0;
    }
    case WIN_PROP_LIT:
        m_Highlighted = (unsigned char)(a != 0 ? 1 : 0);
        return 0;
    case TEXT_PROP_SET_TEXT:
        m_FontString->SetScale(m_Width, TextDepth(this));
        m_FontString->SetText(reinterpret_cast<wchar_t const*>(a));
        break;
    case TEXT_PROP_SET_IDS:
        SetIDs((unsigned)a);
        break;
    case TEXT_PROP_GET_TEXT:
        return reinterpret_cast<intptr_t>(m_FontString->m_Text);
    case TEXT_PROP_GET_LENGTH:
        if (m_FontString->m_Text == nullptr)
            return 0;
        return (intptr_t)wcslen(m_FontString->m_Text);
    case TEXT_PROP_GET_LINE_COUNT:
        return m_LineCount;
    case 0x22:
        m_Field33c = (int)b;
        m_Field338 = (int)a;
        return 0;
    case 0x23:
        TrimFromBits(&m_TrimLeft, a);
        TrimFromBits(&m_TrimRight, b);
        return 0;
    case TEXT_PROP_CLICKABLE:
        m_Clickable = (unsigned char)(a != 0 ? 1 : 0);
        return 0;
    case WIN_PROP_COLOUR:
        // The override flag is B == 1; the colour is the dword A points at.
        m_ColourOverride = (unsigned char)(b == 1 ? 1 : 0);
        memcpy(m_OverrideColour, reinterpret_cast<void const*>(a), sizeof(m_OverrideColour));
        return 0;
    case TEXT_PROP_TYPEWRITER:
    {
        if (m_Typing != 0)
        {
            m_Typing = 0;
            g_TextControlTypingCount = g_TextControlTypingCount - 1;
            if (g_TextControlTypingCount <= 0)
                StopUISoundSlot(UI_SOUND_TYPING_CHARACTERS);
            // The pending text goes in whole; the depth is the z of FUN_00423b30.
            wchar_t* const text = m_PendingText;
            float const depth = position.z + m_Offset.z;
            m_FontString->SetScale(m_Width, depth);
            m_FontString->SetText(text);
        }
        m_Typewriter = 0;
        m_TypedCount = 1;
        m_TypeElapsed = 0.0f;
        if (m_PendingText != nullptr && m_PendingText[0] != L'\0')
            m_PendingText[0] = L'\0';
        // A == 1 turns the typewriter on with B (unsigned) milliseconds per step (0.001f,
        // DAT_005d1494).
        if (a == 1)
        {
            m_Typewriter = 1;
            m_TypeInterval = (float)((double)(unsigned)b *
                                              (double)0.001f);
        }
        return 0;
    }
    case WIN_PROP_BLINK:
        m_Blink = 0;
        if (a != 0)
        {
            m_Blink = 1;
            m_ColourOverride = 1;
        }
        return 0;
    default:
        return CWinControl::SetProperty(msg, a, b); // FUN_005a13c0
    }

    // Cases 0x1d and 0x1e: a non-empty pending text is emptied.
    if (m_PendingText != nullptr && m_PendingText[0] != L'\0')
        m_PendingText[0] = L'\0';
    return 0;
}

// ---------------------------------------------------------------------------
// EditControl (vftable 0x005e501c)
// ---------------------------------------------------------------------------

// Retail DAT_0067d860 -- WINFACTORY<EditControl> (static init LAB_00589b20: FUN_0058c1c0
// "EditControl" + atexit LAB_00589b40 -> FUN_00579380). Its Create FUN_0058c230 (vftable
// 0x005e50e0) is the template's, operator_new(0x3b0).
CWinfactory<CNNEditControl> g_EditControlFactory("EditControl");

namespace
{
    wchar_t const g_EditCursor[] = L"|"; // DAT_005e50d0
    float const EDIT_BLINK_SECONDS = 0.5f; // DAT_005c75e0

    // FUN_00413df0 with Len -1: EditControl copies the Font::String's text this way before
    // every change (e.g. 0x0058b80b, 0x0058bf3f).
    void EditCopyText(HUDWideText* copy, wchar_t const* source)
    {
        if (source == nullptr)
        {
            copy->Clear();
            return;
        }
        unsigned const len = (unsigned)wcslen(source);
        copy->Reserve(len + 1);
        wcsncpy(copy->m_Text, source, len);
        copy->m_Text[len] = L'\0';
    }
}

CNNEditControl::CNNEditControl()
    : m_CursorTimer(0.0f)
    , m_CursorShown(0)
    , m_MaxLength(-1)
    , m_Editable(1)
    , m_DigitsOnly(0)
{
    // Inlined into FUN_0058c230 (0x0058c26f).
    Pad3a5[0] = Pad3a5[1] = Pad3a5[2] = 0;
    Pad3ae[0] = Pad3ae[1] = 0;
}

void CNNEditControl::RemoveCursor()
{
    // FUN_0058bcb0 (thiscall). Nothing without the cursor.
    if (m_CursorShown == 0)
        return;

    // A non-empty copy of the text loses its last character and goes back in (FUN_0058a530's
    // two calls, inlined).
    HUDWideText copy = {nullptr, 0};
    EditCopyText(&copy, m_FontString->m_Text);
    if (copy.m_Text != nullptr)
    {
        size_t const len = wcslen(copy.m_Text);
        if ((int)len > 0)
        {
            if (copy.m_Capacity > (unsigned)(len - 1))
                copy.m_Text[len - 1] = L'\0';
            SetText(copy.m_Text);
        }
    }
    m_CursorShown = 0;
    copy.Free();
}

void CNNEditControl::Update()
{
    // LAB_0058bdb0 (slot 11). Not editable: straight out, without TextControl's Update.
    if (m_Editable == 0)
        return;

    // The timer is stored as a float but compared at full precision; less or unordered skips.
    double const sum = GetClientFrameTimeCapped() + (double)m_CursorTimer;
    m_CursorTimer = (float)sum;
    if (sum >= (double)EDIT_BLINK_SECONDS)
    {
        // One toggle per 0.5 s owed.
        do
        {
            m_CursorTimer = (float)((double)m_CursorTimer -
                                             (double)EDIT_BLINK_SECONDS);
            if (m_CursorShown == 0)
            {
                // The text plus '|' (a null text gives just the cursor).
                HUDWideText copy = {nullptr, 0};
                EditCopyText(&copy, m_FontString->m_Text);
                unsigned const len =
                    copy.m_Text != nullptr ? (unsigned)wcslen(copy.m_Text) : 0;
                copy.Reserve(len + 2);
                wcsncpy(&copy.m_Text[len], g_EditCursor, 1);
                copy.m_Text[len + 1] = L'\0';
                SetText(copy.m_Text);
                m_CursorShown = 1;
                copy.Free();
            }
            else
            {
                // FUN_0058bcb0's body, inlined in retail.
                RemoveCursor();
            }
        } while (m_CursorTimer >= EDIT_BLINK_SECONDS);
    }

    CNNTextControl::Update(); // FUN_0058b060
}

bool CNNEditControl::KeyEvent(unsigned key, unsigned char* modifiers)
{
    // LAB_0058b7a0 (slot 20, RET 8). Only an active (Flags bit 0), editable control.
    if ((m_Flags & WIN3D_ACTIVE) == 0 || m_Editable == 0)
        return false;

    if (key == VK_RETURN && (*modifiers & WIN3D_KEY_RELEASED) != 0)
    {
        // Enter. Without a parent nothing happens (but it is taken).
        if (parent == nullptr)
            return true;
        RemoveCursor(); // inline in retail
        m_CursorTimer = 0.0f;
        CWinControl* const owner = parent->AsWinControl(); // slot 2
        if (owner != nullptr)
            owner->SetProperty(WIN_NOTIFY_EDIT_CHANGED, reinterpret_cast<uintptr_t>(m_FontString->m_Text), 1);
        return true;
    }

    if (key == VK_BACK)
    {
        // Backspace.
        if ((*modifiers & WIN3D_KEY_PRESSED) != 0)
            return true;
        RemoveCursor(); // inline in retail
        m_CursorTimer = 0.0f;

        HUDWideText copy = {nullptr, 0};
        EditCopyText(&copy, m_FontString->m_Text); // FUN_00413df0(text, -1)
        int len = 0;
        if (copy.m_Text != nullptr)
        {
            len = (int)wcslen(copy.m_Text);
            if (len > 0)
            {
                if (copy.m_Capacity > (unsigned)(len - 1))
                    copy.m_Text[len - 1] = L'\0';
                SetText(copy.m_Text);
            }
        }
        // Retail (0x0058b9b7) calls Parent->AsWinControl() without testing Parent, unlike Enter;
        // the port treats a missing parent like a parent that is no WinControl: the text is
        // edited and nobody is notified.
        CWinControl* const owner = parent != nullptr ? parent->AsWinControl() : nullptr;
        if (len - 1 > 0)
        {
            if (owner != nullptr)
                owner->SetProperty(WIN_NOTIFY_EDIT_CHANGED, reinterpret_cast<uintptr_t>(m_FontString->m_Text), 0);
        }
        else if (owner != nullptr)
        {
            owner->SetProperty(WIN_NOTIFY_EDIT_CHANGED, 0, 0);
        }
        copy.Free();
        return true;
    }

    // The numeric keypad (0x60..0x69) types '0'..'9'. Enter without modifier bit 0 comes here
    // too, as the character 0x0d.
    if (key != VK_RETURN && key >= VK_NUMPAD0 && key <= VK_NUMPAD9)
        key -= 0x30;

    if (m_DigitsOnly != 0 && (key < '0' || key > '9'))
        return false;
    if ((*modifiers & WIN3D_KEY_PRESSED) != 0)
        return true;

    // With a maximum, a text already that long takes nothing more (the copy is measured
    // without a null test, as retail does).
    if (m_MaxLength > 0)
    {
        HUDWideText copy = {nullptr, 0};
        EditCopyText(&copy, m_FontString->m_Text);
        int const len = (int)wcslen(copy.m_Text);
        copy.Free();
        if (len + 1 > m_MaxLength)
            return true;
    }

    // The key's low byte as a one-byte UTF-8 string (FUN_005b7548, the MSLU thunk of
    // MultiByteToWideChar).
    char narrow[2] = {(char)(key & 0xff), '\0'};
    wchar_t wide[2] = {L'\0', L'\0'};
    if (MultiByteToWideChar(CP_UTF8, 0, narrow, (int)strlen(narrow), wide, 2) <= 0)
        return true;

    RemoveCursor();
    m_CursorTimer = 0.0f;

    HUDWideText copy = {nullptr, 0};
    EditCopyText(&copy, m_FontString->m_Text);
    unsigned const len = copy.m_Text != nullptr ? (unsigned)wcslen(copy.m_Text) : 0;
    copy.Reserve(len + 2);
    wcsncpy(&copy.m_Text[len], wide, 1);
    copy.m_Text[len + 1] = L'\0';

    // Retail (0x0058bc5b) does not test Parent here either; the port handles a missing parent
    // as in the Backspace path.
    SetText(copy.m_Text);
    CWinControl* const owner = parent != nullptr ? parent->AsWinControl() : nullptr;
    if (owner != nullptr)
        owner->SetProperty(WIN_NOTIFY_EDIT_CHANGED, reinterpret_cast<uintptr_t>(m_FontString->m_Text), 0);
    copy.Free();
    return true;
}

intptr_t CNNEditControl::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_0058c030 (slot 42, RET 0xc).
    switch (msg)
    {
    case TEXT_PROP_SET_TEXT:
        // The new text carries no cursor.
        m_CursorShown = 0;
        return CNNTextControl::SetProperty(msg, a, b); // FUN_0058b360
    case EDIT_PROP_EDITABLE:
        if (a == 0)
        {
            m_Editable = 0;
            RemoveCursor(); // FUN_0058bcb0
            return 1;
        }
        m_Editable = 1;
        if (b != 0) // unsigned: only zero keeps the old maximum
            m_MaxLength = (int)b;
        return 1;
    case EDIT_PROP_DIGITS_ONLY:
        m_DigitsOnly = (a & 1) != 0 ? 1 : 0;
        return 1;
    default:
        return CNNTextControl::SetProperty(msg, a, b); // FUN_0058b360
    }
}
