// UIWinObject: creation, transform and drawing of the PAGE_*.txt mesh widget. Declared in
// ui_win_object.h.
//
// Retail: freelancer.exe, class UIWinObject.

#include "Interface/UIPage/ui_win_object.h"

#include "Interface/UIPage/ui_page.h"
#include "Interface/UIPage/ui_page_desc.h"
#include "Interface/win_factory.h"

#include "x86math.h"

#include <string.h>

UiWinObject::UiWinObject()
    : Width_(0.0f)
    , Height_(0.0f)
    , Depth_(0.0f)
{
    // Inlined into FUN_0059c940: +0xb8 an identity transform. Retail leaves +0xac..+0xb4 and
    // +0xe8..+0xfc unwritten.
    PageBlock_[0] = 1.0f;
    PageBlock_[1] = 0.0f;
    PageBlock_[2] = 0.0f;
    PageBlock_[3] = 0.0f;
    PageBlock_[4] = 1.0f;
    PageBlock_[5] = 0.0f;
    PageBlock_[6] = 0.0f;
    PageBlock_[7] = 0.0f;
    PageBlock_[8] = 1.0f;
    PageBlock_[9] = 0.0f;
    PageBlock_[10] = 0.0f;
    PageBlock_[11] = 0.0f;

    for (int Index = 0; Index < 3; ++Index)
    {
        Origin_[Index] = 0.0f;
        Corner_[Index] = 0.0f;
    }
}

UiWinObject::~UiWinObject()
{
    // FUN_0059cf70.
}

void UiWinObject::SetPosition(Vector const* NewPosition)
{
    // LAB_0059ab10 (RET 4).
    WinObject::SetPosition(NewPosition);
    MeshHolder.Update();
}

void UiWinObject::SetTransform(Transform const* NewXform)
{
    // LAB_0059a900 (RET 4).
    Transform const& Block = *NewXform;

    // Keep the page placement at +0xb8.
    memcpy(PageBlock_, NewXform, sizeof(PageBlock_));

    Vector const Translation = Block.Translation;

    // The half extent rotated by the block, plus the block translation.
    Vector HalfExtent;
    HalfExtent.x = Width_ * 0.5f;
    HalfExtent.y = Height_ * -0.5f;
    HalfExtent.z = 0.0f;
    Vector Rotated;
    UiWidgetMathEngine()->TransformMatrix(Rotated, Block.Rotation, HalfExtent);
    Vector Center;
    Center.x = Rotated.x + Translation.x;
    Center.y = Rotated.y + Translation.y;
    Center.z = Rotated.z + Translation.z;

    // x87: the quotient stays double for both products.
    double const Scale = static_cast<double>(Depth_) / static_cast<double>(Translation.z);
    Vector Position;
    Position.x = static_cast<float>(static_cast<double>(Center.x) * Scale);
    Position.y = static_cast<float>(static_cast<double>(Center.y) * Scale);
    Position.z = Depth_;

    Vector Zero;
    Zero.x = 0.0f;
    Zero.y = 0.0f;
    Zero.z = 0.0f;
    Vector OriginOut;
    UiWidgetMathEngine()->TransformXform(OriginOut, Block, Zero);
    Origin_[0] = OriginOut.x;
    Origin_[1] = OriginOut.y;
    Origin_[2] = OriginOut.z;

    Vector CornerIn;
    CornerIn.x = Width_;
    CornerIn.y = -Height_;
    CornerIn.z = 0.0f;
    Vector CornerOut;
    UiWidgetMathEngine()->TransformXform(CornerOut, Block, CornerIn);
    Corner_[0] = CornerOut.x;
    Corner_[1] = CornerOut.y;
    Corner_[2] = CornerOut.z;

    // Both through the vftable, so SetPosition is this class's override.
    Matrix Identity;
    Identity.E[0][0] = 1.0f;
    Identity.E[0][1] = 0.0f;
    Identity.E[0][2] = 0.0f;
    Identity.E[1][0] = 0.0f;
    Identity.E[1][1] = 1.0f;
    Identity.E[1][2] = 0.0f;
    Identity.E[2][0] = 0.0f;
    Identity.E[2][1] = 0.0f;
    Identity.E[2][2] = 1.0f;
    SetOrientation(&Identity);
    SetPosition(&Position);
}

bool UiWinObject::Create(Win3D* NewParent, void* Payload)
{
    // FUN_0059a760 (RET 8).
    if (Payload == nullptr)
        return false;

    FUiPayloadWinObject const* ObjPayload = static_cast<FUiPayloadWinObject const*>(Payload);
    Width_ = ObjPayload->Right;
    Height_ = ObjPayload->Bottom;
    Depth_ = ObjPayload->ExtraFloat;

    // Retail goes through a std::string copy; the loader always stores a non-null path.
    char const* MeshPath = ObjPayload->ExtraName;

    if (!MeshHolder.LoadFromPath(MeshPath, 0, false))
        return false;

    Win3DReparent(this, NewParent);
    Win3DRegister(this);
    Flags = static_cast<unsigned char>((Flags & ~kWin3DUnregistered) | kWin3DActive | kWin3DVisible);
    return true;
}

void UiWinObject::Draw()
{
    // 0x0059ab50: while DAT_0067dbc4 is set, the layout frame from the page corners SetTransform
    // keeps, through a model of identity rotation and translation (0, 0, Origin_[2]); then
    // WinObject's Draw (0x0059f120). Retail fills the model before its gate test.
    if (G_bUiPageLayoutFrames != 0)
    {
        Transform Model;
        Model.Rotation.E[0][0] = 1.0f;
        Model.Rotation.E[0][1] = 0.0f;
        Model.Rotation.E[0][2] = 0.0f;
        Model.Rotation.E[1][0] = 0.0f;
        Model.Rotation.E[1][1] = 1.0f;
        Model.Rotation.E[1][2] = 0.0f;
        Model.Rotation.E[2][0] = 0.0f;
        Model.Rotation.E[2][1] = 0.0f;
        Model.Rotation.E[2][2] = 1.0f;
        Model.Translation.x = 0.0f;
        Model.Translation.y = 0.0f;
        Model.Translation.z = Origin_[2];
        // x87: (Corner.x - Origin.x) + Origin.x and Origin.y - (Origin.y - Corner.y), each
        // stored once as a float (0x0059abd9..0x0059ac0a).
        float const Right = static_cast<float>(
            (static_cast<double>(Corner_[0]) - static_cast<double>(Origin_[0])) +
            static_cast<double>(Origin_[0]));
        float const Bottom = static_cast<float>(
            static_cast<double>(Origin_[1]) -
            (static_cast<double>(Origin_[1]) - static_cast<double>(Corner_[1])));
        UiPageDrawLayoutFrame(&Model, Origin_[0], Origin_[1], Right, Bottom);
    }
    WinObject::Draw();
}

// DAT_0067dac0.
WINFACTORY<UiWinObject> G_UIWinObjectFactory("UIWinObject");
