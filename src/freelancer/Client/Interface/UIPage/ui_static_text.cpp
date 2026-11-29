// UIStaticText: creation, transform and drawing of the PAGE_*.txt caption widget. Declared in
// ui_static_text.h.
//
// Retail: freelancer.exe, class UIStaticText.

#include "Interface/UIPage/ui_static_text.h"

#include "Interface/UIPage/ui_page.h"
#include "Interface/UIPage/ui_page_desc.h"
#include "Interface/win_factory.h"

UiStaticText::UiStaticText()
    : LocalWidth(0.0f)
    , LocalHeight(0.0f)
{
    // Inlined into FUN_0059c3d0. Retail leaves +0xec / +0xf0 to Create.
}

UiStaticText::~UiStaticText()
{
    // FUN_0059cda0.
}

bool UiStaticText::Create(Win3D* NewParent, void* Payload)
{
    // FUN_00599ac0 (RET 8).
    Win3DReparent(this, NewParent);
    Win3DRegister(this);
    Flags = static_cast<unsigned char>((Flags & ~kWin3DUnregistered) | kWin3DActive | kWin3DVisible);

    InitTextDefaults();

    Flags = static_cast<unsigned char>(Flags & ~kWin3DActive);
    Width = 0.1f;
    Height = 0.1f;
    bDrawBackground = 0;
    SetText(L"StaticText");

    if (Payload != nullptr)
    {
        FUiPayloadText const* TextPayload = static_cast<FUiPayloadText const*>(Payload);
        LocalWidth = TextPayload->Right;
        Width = TextPayload->Right;
        LocalHeight = TextPayload->Bottom;
        Height = TextPayload->Bottom;
        SetText(TextPayload->CaptionUtf16);
        BackgroundColor = 0xff000000u;
    }
    return true;
}

void UiStaticText::SetTransform(Transform const* NewXform)
{
    // LAB_00599b70 (RET 4). Unlike the other UI* widgets, the projection's matrix is the
    // argument block itself, not this+0x3c.
    SetOrientation(&NewXform->Rotation);
    SetPosition(&NewXform->Translation);
    UiWidgetProjectExtent(&NewXform->Rotation, NewXform->Translation.z, LocalWidth, LocalHeight,
                          &Width, &Height);
}

void UiStaticText::Draw()
{
    // 0x00599ce0: the layout frame (0, 0)..(LocalWidth, -LocalHeight) at the placement while
    // DAT_0067dbc4 is set, then TextWin's Draw (a tail jump to 0x005a1d40).
    if (G_bUiPageLayoutFrames != 0)
        UiPageDrawLayoutFrame(&Placement, 0.0f, 0.0f, LocalWidth, -LocalHeight);
    TextWin::Draw();
}

// DAT_0067db70.
WINFACTORY<UiStaticText> G_UIStaticTextFactory("UIStaticText");
