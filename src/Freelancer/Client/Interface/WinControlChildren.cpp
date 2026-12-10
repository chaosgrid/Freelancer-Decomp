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

// CWinControl's child-construction helpers. Each asks the factory for name with the class
// name and this as the parent, then on a non-null result calls that class's Init with the
// remaining arguments in order.

// Retail: 0x005a0c90
CNNButtonControl* CWinControl::CreateButtonControl(char const* name, char const* meshPath,
                                                 char const* mesh2, char const* soundName,
                                                 char const* keyCommandName, Vector const* position,
                                                 char const* hardpoint, Vector const* halfExtents,
                                                 unsigned char noMeshRender, unsigned char actionButton,
                                                 unsigned char noColorChange, unsigned char noZEnable,
                                                 int toolTipIDs, int toolTip2IDs, int commandID)
{
    // CNNButtonControl::Init on success.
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

// Retail: 0x005a0db0
CNNStaticControl* CWinControl::CreateStaticControl(char const* name, char const* meshPath,
                                                 Vector const* position, char const* hardpoint,
                                                 Vector const* halfExtents, unsigned char noZEnable,
                                                 unsigned char zClear, unsigned char noMeshRender,
                                                 unsigned char noWireRender, unsigned char noColoring,
                                                 unsigned char renderToWindow, unsigned char noClearRender,
                                                 int forceRadius, int rotationSpeed, unsigned char enableRotation,
                                                 Vector const* startYpr)
{
    // CNNStaticControl::Init on success.
    CNNStaticControl* const nnStaticControl =
        static_cast<CNNStaticControl*>(WinFactoryCreate(name, "StaticControl", this, nullptr));
    if (nnStaticControl != nullptr)
    {
        nnStaticControl->Init(meshPath, position, hardpoint, halfExtents, noZEnable, zClear, noMeshRender,
                     noWireRender, noColoring, renderToWindow, noClearRender, forceRadius, rotationSpeed, enableRotation, startYpr);
    }
    return nnStaticControl;
}

// Retail: 0x005a0e30
CNNTextControl* CWinControl::CreateTextControl(char const* name, char const* styleName,
                                             Vector const* position, char const* hardpoint,
                                             float width, float height, float fontScale, unsigned ids,
                                             int justification, int textToolTipIDs, unsigned char topLeftAnchor)
{
    // CNNTextControl::Init on success.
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

// Retail: 0x005a1870
CUIScroll* CWinControl::CreateUICycle(char const* name, Vector const* position, float width,
                                    float height, int minimum, int maximum, int page,
                                    unsigned char horizontal)
{
    // CreateUIScroll with the factory name "UICycle".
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

// Retail: 0x005a10e0
CRichTextWin* CWinControl::CreateRichTextWin(char const* name, float width, float height,
                                           Vector const* attachOffset, bool autoScrollbar)
{
    // As in the original, the factory's result is not tested for null.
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

// Retail: 0x005a0e90
CNNEditControl* CWinControl::CreateEditControl(char const* name, char const* styleName,
                                             Vector const* position, char const* hardpoint,
                                             float width, float height, float fontScale, unsigned ids,
                                             int justification, int textToolTipIDs)
{
    // CNNTextControl::Init with a trailing 0 on success.
    CWin3D* const created = WinFactoryCreate(name, "EditControl", this, nullptr);
    if (created != nullptr)
    {
        CNNEditControl* const edit = static_cast<CNNEditControl*>(created);
        edit->Init(styleName, position, hardpoint, width, height, fontScale, ids, justification, textToolTipIDs,
                   0);
    }
    return static_cast<CNNEditControl*>(created);
}

// Retail: 0x005a0fb0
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
    // CNNToggleButtonControl::Init on success.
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
