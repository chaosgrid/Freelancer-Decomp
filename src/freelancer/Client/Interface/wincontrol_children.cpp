// The WinControl::Create* functions that build child controls (button, wire button, static,
// text, scroll, cycle, rich text, text edit and so on). The class is declared in
// wincontrol_base.h.
//
// Retail: freelancer.exe, class WinControl.

#include "Interface/wincontrol_base.h"

#include "NeuroNet/Controls/nn_button_control.h"
#include "NeuroNet/Controls/nn_static_control.h"
#include "NeuroNet/Controls/nn_text_control.h"
#include "Interface/rich_text_win.h"
#include "Interface/UIPage/ui_page_desc.h"
#include "Interface/UIPage/ui_scroll.h"
#include "Interface/win_factory.h"
#include "Interface/wire_controls.h"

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

CWireButtonControl* CWinControl::CreateWireButtonControl(char const* name, char const* soundName,
                                                       Vector const* position, Vector const* halfExtents,
                                                       unsigned char alwaysWhite, unsigned char noZEnable,
                                                       int toolTipIDs, int commandID, int edgeMask)
{
    // FUN_005a0d00.
    CWin3D* const created = WinFactoryCreate(name, "WireButtonControl", this, nullptr);
    if (created != nullptr)
    {
        CWireButtonControl* const wire = static_cast<CWireButtonControl*>(created);
        wire->Init(soundName, position, halfExtents, alwaysWhite, noZEnable, toolTipIDs, commandID,
                   (unsigned)edgeMask); // FUN_005a3ee0
    }
    return static_cast<CWireButtonControl*>(created);
}

CWireStaticControl* CWinControl::CreateWireStaticControl(char const* name, Vector const* position,
                                                       Vector const* halfExtents, unsigned char alwaysWhite,
                                                       unsigned char noZEnable, int toolTipIDs,
                                                       int edgeMask)
{
    // FUN_005a0d60.
    CWin3D* const created = WinFactoryCreate(name, "WireStaticControl", this, nullptr);
    if (created != nullptr)
    {
        CWireStaticControl* const wire = static_cast<CWireStaticControl*>(created);
        wire->Init(position, halfExtents, alwaysWhite, noZEnable, toolTipIDs,
                   (unsigned)edgeMask); // FUN_005a3360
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

CUIScroll* CWinControl::CreateUIScroll(char const* name, Vector const* position, float width,
                                     float height, int minimum, int maximum, int page,
                                     unsigned char horizontal)
{
    // FUN_005a17e0.
    UIPayloadScrollCycle payload;
    payload.right = width;
    payload.bottom = height;
    payload.extra0 = (float)minimum;
    payload.extra1 = (float)maximum;
    payload.extra2 = (float)page;
    payload.extra3 = 1.0f;
    payload.flag = horizontal;
    CUIScroll* const scroll = static_cast<CUIScroll*>(WinFactoryCreate(name, "UIScroll", this,
                                                                      &payload));
    if (scroll != nullptr)
    {
        scroll->SetScrollOffset(position);   // FUN_005972d0
        scroll->SetValue(0.0f);              // FUN_00595db0
        scroll->SetHorizontal(horizontal != 0); // FUN_00597550
    }
    return scroll;
}

CUIScroll* CWinControl::CreateUICycle(char const* name, Vector const* position, float width,
                                    float height, int minimum, int maximum, int page,
                                    unsigned char horizontal)
{
    // FUN_005a1870: FUN_005a17e0 with the factory name "UICycle".
    UIPayloadScrollCycle payload;
    payload.right = width;
    payload.bottom = height;
    payload.extra0 = (float)minimum;
    payload.extra1 = (float)maximum;
    payload.extra2 = (float)page;
    payload.extra3 = 1.0f;
    payload.flag = horizontal;
    CUIScroll* const cycle = static_cast<CUIScroll*>(WinFactoryCreate(name, "UICycle", this,
                                                                     &payload));
    if (cycle != nullptr)
    {
        cycle->SetScrollOffset(position);   // FUN_005972d0
        cycle->SetValue(0.0f);              // FUN_00595db0
        cycle->SetHorizontal(horizontal != 0); // FUN_00597550
    }
    return cycle;
}

CRichTextWin* CWinControl::CreateRichTextWin(char const* name, float width, float height,
                                           Vector const* attachOffset, bool autoScrollbar)
{
    // FUN_005a10e0: retail does not test the factory's result for null.
    CRichTextWin* const text =
        static_cast<CRichTextWin*>(WinFactoryCreate(name, "RichTextWin", this, nullptr));
    text->SetNormSize(width, height);          // FUN_00579cc0
    text->SetAttachOffset(attachOffset);       // FUN_00579c40
    text->SetAutoScrollbar(autoScrollbar);    // FUN_005799f0
    return text;
}

CRichTextEditWin* CWinControl::CreateUITextEdit(char const* name, Vector const* attachOffset,
                                              float width, float height, wchar_t* caption)
{
    // FUN_005a1900.
    UIPayloadText payload;
    payload.right = width;
    payload.bottom = height;
    payload.captionUTF16 = caption;
    CRichTextEditWin* const edit =
        static_cast<CRichTextEditWin*>(WinFactoryCreate(name, "UITextEdit", this, &payload));
    if (edit != nullptr)
        edit->SetAttachOffset(attachOffset);
    return edit;
}

CRichTextWireButtonControl* CWinControl::CreateRichTextWireButtonControl(char const* name, char const* soundName,
                                                                       Vector const* position,
                                                                       Vector const* halfExtents,
                                                                       unsigned char alwaysWhite,
                                                                       unsigned char noZEnable, int toolTipIDs,
                                                                       unsigned captionIDs, int commandID,
                                                                       int edgeMask)
{
    // FUN_005a1950.
    CWin3D* const created = WinFactoryCreate(name, "RichTextWireButtonControl", this, nullptr);
    if (created != nullptr)
    {
        CRichTextWireButtonControl* const wire = static_cast<CRichTextWireButtonControl*>(created);
        wire->Init(soundName, position, halfExtents, alwaysWhite, noZEnable, toolTipIDs, captionIDs,
                   commandID, (unsigned)edgeMask); // FUN_005a4810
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
                   0); // FUN_0058a110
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

bool WinControlHalfExtentsFromMesh(Vector* halfExtents, CClientMeshHolder* holder)
{
    // FUN_005a1340.
    ClientMeshAABB box;
    if (!holder->QueryAABB(&box))
        return false;
    *halfExtents = {box.values[0], box.values[2], 0.0f};
    return true;
}
