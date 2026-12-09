// The WinControl::Create* functions that build child controls (button, wire button, static,
// text, scroll, cycle, rich text, text edit and so on). The class is declared in
// WinControl.h.
//
// Retail: freelancer.exe, class WinControl.

#include "WinControl.h"

#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/UIPage/UIPageDesc.h"
#include "Interface/UIPage/UIScroll.h"
#include "WinFactory.h"
#include "Interface/Controls/WireControls.h"

// Retail WinControl's child-construction helpers (0x005a0c90..0x005a0ee5, 0x005a10e0,
// 0x005a1950). Each is FUN_0059db20(Name, <class name>, this, 0), then on a non-null result a
// direct call to that class's Init with the remaining arguments in order.

CNNButtonControl* CWinControl::CreateButtonControl(char const* name, char const* meshPath,
                                                 char const* mesh2, char const* soundName,
                                                 char const* keyCommandName, Vector const* position,
                                                 char const* hardpoint, Vector const* halfExtents,
                                                 unsigned char noMeshRender, unsigned char actionButton,
                                                 unsigned char noColorChange, unsigned char noZEnable,
                                                 int toolTipIDs, int toolTip2IDs, int commandID)
{
    // FUN_005a0c90 (ButtonControl::Init FUN_0055ac30).
    CWin3D* const created = WinFactoryCreate(name, "ButtonControl", this, nullptr);
    if (created == nullptr)
        return static_cast<CNNButtonControl*>(created);

    CNNButtonControl* const button = static_cast<CNNButtonControl*>(created);
    button->Init(meshPath, mesh2, soundName, keyCommandName, position, hardpoint,
                 halfExtents, noMeshRender, actionButton, noColorChange, noZEnable, toolTipIDs,
                 toolTip2IDs, commandID);
    return static_cast<CNNButtonControl*>(created);
}

// Retail: 0x005a0d00
CWireButtonControl* CWinControl::CreateWireButtonControl(char const* name, char const* soundName,
                                                       Vector const* position, Vector const* halfExtents,
                                                       unsigned char alwaysWhite, unsigned char noZEnable,
                                                       int toolTipIDs, int commandID, int edgeMask)
{
    CWin3D* const created = WinFactoryCreate(name, "WireButtonControl", this, nullptr);
    if (created != nullptr)
    {
        CWireButtonControl* const wire = static_cast<CWireButtonControl*>(created);
        wire->Init(soundName, position, halfExtents, alwaysWhite, noZEnable, toolTipIDs, commandID,
                   (unsigned)edgeMask);
    }
    return static_cast<CWireButtonControl*>(created);
}

// Retail: 0x005a0d60
CWireStaticControl* CWinControl::CreateWireStaticControl(char const* name, Vector const* position,
                                                       Vector const* halfExtents, unsigned char alwaysWhite,
                                                       unsigned char noZEnable, int toolTipIDs,
                                                       int edgeMask)
{
    CWin3D* const created = WinFactoryCreate(name, "WireStaticControl", this, nullptr);
    if (created != nullptr)
    {
        CWireStaticControl* const wire = static_cast<CWireStaticControl*>(created);
        wire->Init(position, halfExtents, alwaysWhite, noZEnable, toolTipIDs,
                   (unsigned)edgeMask);
    }
    return static_cast<CWireStaticControl*>(created);
}

CNNStaticControl* CWinControl::CreateStaticControl(char const* name, char const* meshPath,
                                                 Vector const* position, char const* hardpoint,
                                                 Vector const* halfExtents, unsigned char noZEnable,
                                                 unsigned char zClear, unsigned char noMeshRender,
                                                 unsigned char noWireRender, unsigned char noColoring,
                                                 unsigned char renderToWindow, unsigned char noClearRender,
                                                 int forceRadius, int rotationSpeed, unsigned char enableRotation,
                                                 Vector const* startYpr)
{
    // FUN_005a0db0 (StaticControl::Init FUN_00588540).
    CNNStaticControl* const nnStaticControl =
        static_cast<CNNStaticControl*>(WinFactoryCreate(name, "StaticControl", this, nullptr));
    if (nnStaticControl != nullptr)
    {
        nnStaticControl->Init(meshPath, position, hardpoint, halfExtents, noZEnable, zClear, noMeshRender,
                     noWireRender, noColoring, renderToWindow, noClearRender, forceRadius, rotationSpeed, enableRotation, startYpr);
    }
    return nnStaticControl;
}

CNNTextControl* CWinControl::CreateTextControl(char const* name, char const* styleName,
                                             Vector const* position, char const* hardpoint,
                                             float width, float height, float fontScale, unsigned ids,
                                             int justification, int textToolTipIDs, unsigned char topLeftAnchor)
{
    // FUN_005a0e30 (TextControl::Init FUN_0058a110).
    CNNTextControl* const text =
        static_cast<CNNTextControl*>(WinFactoryCreate(name, "TextControl", this, nullptr));
    if (text != nullptr)
    {
        text->Init(styleName, position, hardpoint, width, height, fontScale, ids, justification, textToolTipIDs,
                   topLeftAnchor);
    }
    return text;
}

// Retail: 0x005a17e0
CUIScroll* CWinControl::CreateUIScroll(char const* name, Vector const* position, float width,
                                     float height, int minimum, int maximum, int page,
                                     unsigned char horizontal)
{
    UIPayloadScrollCycle payload;
    payload.Right = width;
    payload.Bottom = height;
    payload.RangeMin = (float)minimum;
    payload.RangeMax = (float)maximum;
    payload.Page = (float)page;
    payload.Step = 1.0f;
    payload.Horizontal = horizontal;
    CUIScroll* const scroll = static_cast<CUIScroll*>(WinFactoryCreate(name, "UIScroll", this,
                                                                      &payload));
    if (scroll != nullptr)
    {
        scroll->SetScrollOffset(position);
        scroll->SetValue(0.0f);
        scroll->SetHorizontal(horizontal != 0);
    }
    return scroll;
}

CUIScroll* CWinControl::CreateUICycle(char const* name, Vector const* position, float width,
                                    float height, int minimum, int maximum, int page,
                                    unsigned char horizontal)
{
    // FUN_005a1870: FUN_005a17e0 with the factory name "UICycle".
    UIPayloadScrollCycle payload;
    payload.Right = width;
    payload.Bottom = height;
    payload.RangeMin = (float)minimum;
    payload.RangeMax = (float)maximum;
    payload.Page = (float)page;
    payload.Step = 1.0f;
    payload.Horizontal = horizontal;
    CUIScroll* const cycle = static_cast<CUIScroll*>(WinFactoryCreate(name, "UICycle", this,
                                                                     &payload));
    if (cycle != nullptr)
    {
        cycle->SetScrollOffset(position);
        cycle->SetValue(0.0f);
        cycle->SetHorizontal(horizontal != 0);
    }
    return cycle;
}

CRichTextWin* CWinControl::CreateRichTextWin(char const* name, float width, float height,
                                           Vector const* attachOffset, bool autoScrollbar)
{
    // FUN_005a10e0: retail does not test the factory's result for null.
    CRichTextWin* const text =
        static_cast<CRichTextWin*>(WinFactoryCreate(name, "RichTextWin", this, nullptr));
    text->SetNormSize(width, height);
    text->SetAttachOffset(attachOffset);
    text->SetAutoScrollbar(autoScrollbar);
    return text;
}

// Retail: 0x005a1900
CRichTextEditWin* CWinControl::CreateUITextEdit(char const* name, Vector const* attachOffset,
                                              float width, float height, wchar_t* caption)
{
    UIPayloadText payload;
    payload.Right = width;
    payload.Bottom = height;
    payload.CaptionUTF16 = caption;
    CRichTextEditWin* const edit =
        static_cast<CRichTextEditWin*>(WinFactoryCreate(name, "UITextEdit", this, &payload));
    if (edit != nullptr)
        edit->SetAttachOffset(attachOffset);
    return edit;
}

// Retail: 0x005a1950
CRichTextWireButtonControl* CWinControl::CreateRichTextWireButtonControl(char const* name, char const* soundName,
                                                                       Vector const* position,
                                                                       Vector const* halfExtents,
                                                                       unsigned char alwaysWhite,
                                                                       unsigned char noZEnable, int toolTipIDs,
                                                                       unsigned captionIDs, int commandID,
                                                                       int edgeMask)
{
    CWin3D* const created = WinFactoryCreate(name, "RichTextWireButtonControl", this, nullptr);
    if (created != nullptr)
    {
        CRichTextWireButtonControl* const wire = static_cast<CRichTextWireButtonControl*>(created);
        wire->Init(soundName, position, halfExtents, alwaysWhite, noZEnable, toolTipIDs, captionIDs,
                   commandID, (unsigned)edgeMask);
    }
    return static_cast<CRichTextWireButtonControl*>(created);
}

CNNEditControl* CWinControl::CreateEditControl(char const* name, char const* styleName,
                                             Vector const* position, char const* hardpoint,
                                             float width, float height, float fontScale, unsigned ids,
                                             int justification, int textToolTipIDs)
{
    // FUN_005a0e90 (factory DAT_0067d860; TextControl::Init with a trailing 0).
    CWin3D* const created = WinFactoryCreate(name, "EditControl", this, nullptr);
    if (created != nullptr)
    {
        CNNEditControl* const edit = static_cast<CNNEditControl*>(created);
        edit->Init(styleName, position, hardpoint, width, height, fontScale, ids, justification, textToolTipIDs,
                   0);
    }
    return static_cast<CNNEditControl*>(created);
}

CNNToggleButtonControl* CWinControl::CreateToggleButtonControl(char const* name, char const* meshPath,
                                                             char const* altMeshPath, char const* soundName,
                                                             char const* keyCommandName,
                                                             Vector const* position, char const* hardpoint,
                                                             Vector const* halfExtents,
                                                             unsigned char noMeshRender,
                                                             unsigned char actionButton,
                                                             unsigned char noColorChange,
                                                             unsigned char noZEnable, int toolTipIDs,
                                                             int toolTip2IDs)
{
    // FUN_005a0fb0 (factory DAT_00679a80; ToggleButtonControl::Init FUN_0055c1c0).
    CWin3D* const created = WinFactoryCreate(name, "ToggleButtonControl", this, nullptr);
    if (created != nullptr)
    {
        static_cast<CNNToggleButtonControl*>(created)->Init(
            meshPath, altMeshPath, soundName, keyCommandName, position, hardpoint, halfExtents,
            noMeshRender, actionButton, noColorChange, noZEnable, toolTipIDs, toolTip2IDs);
    }
    return static_cast<CNNToggleButtonControl*>(created);
}

// Retail: 0x005a1340
bool WinControlHalfExtentsFromMesh(Vector* halfExtents, CClientMeshHolder* holder)
{
    ClientMeshAABB box;
    if (!holder->QueryAABB(&box))
        return false;
    *halfExtents = {box.Values[0], box.Values[2], 0.0f};
    return true;
}
