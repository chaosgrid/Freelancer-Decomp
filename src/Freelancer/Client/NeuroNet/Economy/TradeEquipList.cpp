// The trade window's item rows and lists: creating the rows, scrolling and selecting, and filling
// them from an EquipDescList. Declared in TradeEquipList.h.
//
// Retail: freelancer.exe, classes CTradeEquipListLine and CTradeEquipList (NN_Trade).

#include "TradeEquipList.h"
#include "Common/EquipmentArchetype.h"
#include "Common/GoodList.h"

#include "Interface/Controls/CargoBarControl.h"
#include "Core/Player.h" // GetPlayerEquipDescList (FUN_004c4060), credits (FUN_004c4ce0)
#include "Interface/Controls/ScrollControl.h"
#include "Common/CliArch.h"          // Archetype::CliObjMaterialPaths (companion +0x20)
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/WinFactory.h"

#include <stdint.h>
#include <stdio.h>
#include <wchar.h>

char g_TradeWidgetName[0x400];       // DAT_006724b8
int g_TradeWidgetNameCounter = 0;    // DAT_006728b8 (.bss)

// Helpers local to this file.
namespace
{
    // PTR_DAT_005d0ec4 -- L"%d".
    wchar_t const* const g_CountFormat = L"%d";

    // s_equipment\models\commodities\nn_icons\COMMOD_credits.3db_005d6134.
    char const* const g_CreditsIconMesh = "equipment\\models\\commodities\\nn_icons\\COMMOD_credits.3db";
    // s_interface\multiplayer\trade\TRADE_item_view.3db_005d6068.
    char const* const g_ItemViewMesh = "interface\\multiplayer\\trade\\TRADE_item_view.3db";
    // s_..._TRADE_plyr_item_info.3db_005d60a8.
    char const* const g_ItemInfoMesh = "interface\\multiplayer\\trade\\TRADE_plyr_item_info.3db";
    // s_..._TRADE_question.3db_005d60ec.
    char const* const g_QuestionMesh = "interface\\multiplayer\\trade\\TRADE_question.3db";
    // s_..._TRADE_down_arrow.3db_005d6170 / _up_arrow_005d61a4 / _scrollhandle_005d61d4.
    char const* const g_DownArrowMesh = "interface\\multiplayer\\trade\\TRADE_down_arrow.3db";
    char const* const g_UpArrowMesh = "interface\\multiplayer\\trade\\TRADE_up_arrow.3db";
    char const* const g_ScrollHandleMesh = "interface\\multiplayer\\trade\\TRADE_scrollhandle.3db";
    // s_..._TRADE_inventoryscrollbar.3db_005d6214 / _transscrollbar.3db_005d6250.
    char const* const g_InventoryScrollBarMesh =
        "interface\\multiplayer\\trade\\TRADE_inventoryscrollbar.3db";
    char const* const g_TransferScrollBarMesh =
        "interface\\multiplayer\\trade\\TRADE_transscrollbar.3db";

    // The "merge one bit" idiom retail uses on the ButtonControl flag bytes:
    // ((Bits ^ Old) & Mask) ^ Old.
    unsigned char MergeBits(unsigned char old, unsigned char bits, unsigned char mask)
    {
        return (unsigned char)(((bits ^ old) & mask) ^ old);
    }

    uintptr_t PointerArg(void const* pointer)
    {
        return reinterpret_cast<uintptr_t>(pointer);
    }

    int PointerField(void const* pointer)
    {
        return (int)reinterpret_cast<intptr_t>(pointer);
    }

    // Retail walks the circular VC6 list: from the first node, Steps times to ->Next, where the
    // head sentinel sits after the last item and before the first. Position Size is the head.
    size_t CircularListPosition(size_t size, int steps)
    {
        if (steps <= 0)
            return 0;
        return (size_t)steps % (size + 1);
    }

    // The node at a CircularListPosition result: Position forward steps from the first node.
    // Position Size is the head sentinel, end() here.
    std::list<EquipDesc>::iterator ListNodeAt(EquipDescList& list, size_t position)
    {
        std::list<EquipDesc>::iterator it = list.begin();
        for (size_t step = 0; step < position; ++step)
            ++it;
        return it;
    }
} // namespace

void FormatTradeWidgetName(char const* base)
{
    // s_%s-%06d_005d601c, inlined at every widget of the trade window.
    sprintf(g_TradeWidgetName, "%s-%06d", base, g_TradeWidgetNameCounter);
    ++g_TradeWidgetNameCounter;
}

void GetTradeItemVisuals(EquipDesc const* item, CacheString* outMesh, CacheString* outMaterial,
                         int* outIDsName, int* outIDsInfo, bool shopArchetype)
{
    // FUN_004be6c0 (cdecl).
    CGoodInfo const* const good = GoodList::FindByArchetype(item->ArchID);
    outMesh->Clear();
    outMaterial->Clear();

    if (good == nullptr)
    {
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(item->ArchID);
        if (arch == nullptr)
            return;
        outMesh->Value = arch->DAArchetype.Value;
        outMaterial->Clear();
        Archetype::ICliObj* const companion = arch->Companion;
        if (companion != nullptr)
        {
            Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> const* const paths =
                Archetype::CliObjMaterialPaths(companion);
            if (paths->Begin != nullptr && paths->End - paths->Begin != 0)
                outMaterial->Value = paths->Begin->Path;
        }
        *outIDsName = arch->IDsName;
        *outIDsInfo = arch->IDsInfo;
        return;
    }

    if (good->ItemIcon.Value != nullptr && !shopArchetype)
    {
        outMesh->Value = good->ItemIcon.Value;
    }
    else
    {
        outMesh->Value = good->ShopArchetype.Value;
        outMaterial->Clear();
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(item->ArchID);
        if (good->MaterialLibrary.Value != nullptr)
        {
            outMaterial->Value = good->MaterialLibrary.Value;
        }
        else if (arch != nullptr)
        {
            Archetype::ICliObj* const companion = arch->Companion;
            if (companion != nullptr)
            {
                Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> const* const paths =
                    Archetype::CliObjMaterialPaths(companion);
                if (paths->Begin != nullptr && paths->End - paths->Begin != 0)
                    outMaterial->Value = paths->Begin->Path;
            }
        }
    }

    *outIDsName = good->IDsName;
    *outIDsInfo = good->IDsInfo;
}

// ---------------------------------------------------------------------------------------------
// CTradeEquipListLine
// ---------------------------------------------------------------------------------------------

CTradeEquipListLine::CTradeEquipListLine(CTradeEquipList* newOwner)
    : Owner(newOwner)
    , Item(nullptr)
{
    // Inlined at each allocation site. The widget pointers are set by Init; +0x28 is left as
    // allocated.
}

CTradeEquipListLine::~CTradeEquipListLine()
{
    // LAB_004be7c0. The widgets are children of the parent control and are not touched.
}

void CTradeEquipListLine::Init(CWinControl* parent, Vector const* position)
{
    // FUN_004be7e0. Base = Position moved 0.029 right (DAT_005d6130).
    Vector base;
    base.x = position->x + 0.029f;
    base.y = position->y;
    base.z = position->z;
    Vector zero;
    Vector at;

    if (Owner != nullptr && Owner->HasInfoCard() != 0)
    {
        // The "?" button (offsets DAT_005d6128, DAT_005d612c), created hidden and above
        // everything else.
        at.x = base.x + 0.119f;
        at.y = base.y + 0.021f;
        at.z = position->z;
        zero = {0.0f, 0.0f, 0.0f};
        FormatTradeWidgetName("InfoCard");
        InfoCard = parent->CreateButtonControl(
            g_TradeWidgetName, g_QuestionMesh, g_QuestionMesh, nullptr, nullptr, &at, nullptr, &zero,
            0, 0, 0, 1, 0, 0, 0);
        InfoCard->SetOwnerData(this);
        InfoCard->HalfExtentsFromMesh();
        InfoCard->HitPriority = 1000;
        InfoCard->Hide();
    }
    else
    {
        InfoCard = nullptr;
    }

    zero = {0.0f, 0.0f, 0.0f};
    FormatTradeWidgetName("InfoFrame");
    InfoFrame = parent->CreateButtonControl(
        g_TradeWidgetName, g_ItemInfoMesh, g_ItemInfoMesh, nullptr, nullptr, &base, nullptr, &zero, 1,
        0, 0, 1, 0, 0, 0);
    InfoFrame->SetOwnerData(this);
    InfoFrame->HalfExtentsFromMesh();

    // The item frame (0.175 is the string "333>" read as a float, 0x005d60a4), always drawn
    // tinted (+0x337).
    at.x = base.x - 0.175f;
    at.y = base.y;
    at.z = base.z;
    zero = {0.0f, 0.0f, 0.0f};
    FormatTradeWidgetName("IconFrame");
    IconFrame = parent->CreateButtonControl(
        g_TradeWidgetName, g_ItemViewMesh, g_ItemViewMesh, nullptr, nullptr, &at, nullptr, &zero, 1,
        0, 0, 1, 0, 0, 0);
    IconFrame->SetOwnerData(this);
    IconFrame->SetGlow(1);
    IconFrame->HalfExtentsFromMesh();

    // The icon at the same place, a StaticControl.
    Vector iconAt;
    iconAt.x = base.x - 0.175f;
    iconAt.y = base.y;
    iconAt.z = base.z;
    zero = {0.0f, 0.0f, 0.0f};
    at = {0.0f, 0.0f, 0.0f};
    FormatTradeWidgetName("IconMesh");
    IconMesh = parent->CreateStaticControl(g_TradeWidgetName, g_ItemViewMesh, &iconAt, nullptr, &at, 0,
                                           0, 0, 1, 0, 1, 1, 100, 0, 0, &zero);
    IconMesh->SetUserData(PointerField(IconMesh));
    IconMesh->SetOwnerData(this);
    IconMesh->HalfExtentsFromMesh();
    InfoFrame->SetUserData(PointerField(IconMesh));

    // DAT_005c99c8.
    iconAt.x = base.x - 0.01f;
    iconAt.y = base.y;
    iconAt.z = base.z;
    FormatTradeWidgetName("ItemName");
    ItemName = parent->CreateTextControl(g_TradeWidgetName, "ItemName", &iconAt, nullptr, 0.23f,
                                         0.066f, 1.5f, 0, FONT_ALIGN_START, 0, 0);

    // DAT_005d011c, DAT_005c99c8.
    iconAt.x = base.x + 0.03f;
    iconAt.y = base.y - 0.01f;
    iconAt.z = base.z;
    FormatTradeWidgetName("ItemCount");
    ItemCount = parent->CreateTextControl(g_TradeWidgetName, "ItemName", &iconAt, nullptr, 0.19f,
                                          0.025f, 1.5f, 0, FONT_ALIGN_END, 0, 0);

    // The health bar straight from the factory (no Init, no null test); 0.176 is the string
    // "X94>" read as a float (0x005d6030), 0.0272 DAT_005d602c.
    FormatTradeWidgetName("CargoBar");
    HealthBar = static_cast<CCargoBarControl*>(
        WinFactoryCreate(g_TradeWidgetName, "CargoBarControl", parent, nullptr));
    HealthBar->HalfExtents = {0.0264f, 0.0032f, 0.0f};
    HealthBar->SetHorizontal(1);
    HealthBar->Offset = {base.x - 0.176f, base.y - 0.0272f, base.z};
    HealthBar->SetCapacity(100.0f);
    HealthBar->SetUsed(100.0f);
    HealthBar->SetColor(0x00, 0xc8, 0x00, 0xff);
    HealthBar->SetProperty(WIN_PROP_RENDER_FLAGS, RENDER_ARG_NO_WIRE_RENDER, 0);
}

void CTradeEquipListLine::Hide()
{
    // FUN_004bed40.
    IconFrame->Hide();
    IconMesh->Hide();
    InfoFrame->Hide();
    HealthBar->Hide();
    ItemName->Hide();
    ItemCount->Hide();
    if (InfoCard != nullptr)
        InfoCard->Hide();
}

void CTradeEquipListLine::Show()
{
    // FUN_004bedc0. The info card is hidden, not shown.
    IconFrame->Show();
    IconFrame->Enable();
    IconMesh->Show();
    IconMesh->Enable();
    InfoFrame->Show();
    HealthBar->Show();
    ItemName->Show();
    ItemCount->Show();
    if (InfoCard != nullptr)
        InfoCard->Hide();
}

void CTradeEquipListLine::SetHighlight(unsigned char on)
{
    // FUN_004bee70.
    unsigned char const bit2 = (unsigned char)(on << 2);
    unsigned char const bit3 = (unsigned char)(on << 3);
    IconFrame->SetButtonOptionBits(MergeBits(IconFrame->GetButtonOptionBits(), bit2, 0x04));
    IconFrame->SetButtonOptionBits(MergeBits(IconFrame->GetButtonOptionBits(), bit3, 0x08));
    InfoFrame->SetButtonOptionBits(MergeBits(InfoFrame->GetButtonOptionBits(), bit2, 0x04));
    InfoFrame->SetButtonOptionBits(MergeBits(InfoFrame->GetButtonOptionBits(), bit3, 0x08));
}

void CTradeEquipListLine::SetItem(EquipDesc* newItem)
{
    // FUN_004bef00.
    Show();

    if (newItem->ArchID == 0)
    {
        // Credits.
        IconMesh->SetProperty(WIN_PROP_MESH, PointerArg(g_CreditsIconMesh), 0);
        ItemName->SetProperty(TEXT_PROP_SET_IDS, 0x476, 0);
        if (InfoCard != nullptr)
            InfoCard->Hide();
        HealthBar->SetUsed(0.0f);
    }
    else
    {
        CacheString mesh;
        CacheString material;
        mesh.Clear();
        material.Clear();
        int idsName = 0;
        int idsInfo;
        GetTradeItemVisuals(newItem, &mesh, &material, &idsName, &idsInfo, false);
        if (mesh.Value != nullptr)
            IconMesh->SetProperty(WIN_PROP_MESH, PointerArg(mesh.Value), PointerArg(material.Value));
        ItemName->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)idsName, 0);
        // Truncated to an int percentage (100.0 is the double DAT_005ca320).
        HealthBar->SetUsed((float)(
            (int)((double)newItem->Health * 100.0)));
    }

    wchar_t countText[58];
    swprintf(countText, 58, g_CountFormat, newItem->Count);
    ItemCount->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(countText), 0);

    // Byte +0 of the entry is the trade selection: its bit 0 becomes
    // bit 6 of +0x330 on both frames; any non-zero value lifts the row to draw layer 2, else a
    // pressed (+0x330 bit 0) item frame lifts it to 1. The name text keeps its layer.
    Item = newItem;
    unsigned char const selection = (unsigned char)(newItem->Cached & 0xff);
    unsigned char const bit6 = (unsigned char)(selection << 6);
    IconFrame->SetButtonBits(MergeBits(IconFrame->GetButtonBits(), bit6, 0x40));
    InfoFrame->SetButtonBits(MergeBits(InfoFrame->GetButtonBits(), bit6, 0x40));

    unsigned layer;
    if (selection != 0)
        layer = 2;
    else if ((IconFrame->GetButtonBits() & BUTTON_HOVERED) != 0)
        layer = 1;
    else
        layer = 0;
    IconFrame->DrawLayer = layer;
    IconMesh->DrawLayer = layer;
    InfoFrame->DrawLayer = layer;
    HealthBar->DrawLayer = layer;
    ItemCount->DrawLayer = layer;
    if (InfoCard != nullptr)
        InfoCard->DrawLayer = layer;
    InUse = 1;
}

// ---------------------------------------------------------------------------------------------
// CTradeEquipList
// ---------------------------------------------------------------------------------------------

CTradeEquipList::CTradeEquipList(CWinControl* newParent, char const* rowsHP,
                                 char const* scrollBackHP, char const* scrollUpHP,
                                 char const* scrollDownHP, char const* thumbTopHP,
                                 char const* thumbBottomHP, int newVisibleRows,
                                 unsigned char newInfoCard, unsigned char newHighlight)
    : ScrollBar(nullptr)
    , Parent(newParent)
    , TopIndex(0)
    , VisibleRows(newVisibleRows)
    , SelectedItem(nullptr)
    , InfoCard(newInfoCard)
    , SelectMode(0)
    , Highlight(newHighlight)
    , CargoVolume(0.0)
{
    // FUN_004bf120. +0x04 and +0x34 are not written.
    CreditsTemplate.SetCount(0);

    // The first row at the translation of the parent's RowsHp hardpoint (an identity transform
    // when it has none).
    Transform xform;
    TransformSetIdentity(xform);
    Parent->GetHardpointTransform(rowsHP, &xform);
    Vector rowAt;
    rowAt = xform.translation;

    CTradeEquipListLine* line = new CTradeEquipListLine(this);
    line->Init(Parent, &rowAt);
    Lines.insert(Lines.end(), line); // FUN_00537260

    // The row pitch is the first info frame's full height.
    float rowHeight;
    if (line->InfoFrame != nullptr)
        rowHeight = line->InfoFrame->HalfExtents.y + line->InfoFrame->HalfExtents.y;
    else
        rowHeight = 0.0f;

    if (VisibleRows > 1)
    {
        for (int row = VisibleRows - 1; row != 0; --row)
        {
            rowAt.y = rowAt.y - rowHeight;
            line = new CTradeEquipListLine(this);
            line->Init(Parent, &rowAt);
            Lines.insert(Lines.end(), line);
        }
    }

    // Four rows is the transfer list's bar, anything else the inventory's.
    char const* const backMesh = (VisibleRows == 4) ? g_TransferScrollBarMesh : g_InventoryScrollBarMesh;
    Vector thumbMouse = {0.01f, 0.018f, 0.0f};
    Vector thumbOffset1 = {0.0f, 0.0f, 0.0f};
    Vector thumbOffset0 = {0.0f, 0.0f, 0.0f};
    Vector prevMouse = {0.012f, 0.009f, 0.0f};
    Vector prevOffset = {0.0f, 0.0f, 0.0f};
    Vector nextMouse = {0.012f, 0.009f, 0.0f};
    Vector nextOffset = {0.0f, 0.0f, 0.0f};
    Vector backMouse = {0.01f, 0.14f, 0.0f};
    Vector backOffset = {0.0f, 0.0f, 0.0f};
    FormatTradeWidgetName("ScrollBar");
    ScrollBar = Parent->CreateScrollControl(
        g_TradeWidgetName, backMesh, &backOffset, scrollBackHP, &backMouse, true, g_DownArrowMesh,
        &nextOffset, scrollDownHP, &nextMouse, false, g_UpArrowMesh, &prevOffset, scrollUpHP,
        &prevMouse, false, g_ScrollHandleMesh, &thumbOffset0, &thumbOffset1, thumbTopHP,
        thumbBottomHP, &thumbMouse, false, 0, 0, VisibleRows, false, false);
    ScrollBar->SetOwnerData(this);

    Refresh(-1);
}

CTradeEquipList::~CTradeEquipList()
{
    // FUN_004bf540.
    for (size_t index = 0; index < Lines.size(); ++index)
    {
        if (Lines[index] != nullptr)
            delete Lines[index];
    }
    Lines.clear();
}

int CTradeEquipList::SetMoney(int count)
{
    // FUN_004bf620.
    EquipDesc* credits = Items.TraverseEquipmentType(0, nullptr);
    if (credits != nullptr)
    {
        if (count == 0)
        {
            // Every entry with the credits entry's id goes. Retail keeps comparing against the
            // freed node; its id is read once here.
            unsigned short const creditsID = credits->ID;
            std::list<EquipDesc>::iterator it = Items.begin();
            while (it != Items.end())
            {
                if (it->ID == creditsID)
                    it = Items.Erase(it);
                else
                    ++it;
            }
        }
        else
        {
            credits->SetCount(count);
        }
    }
    else if (count != 0)
    {
        Items.Add(CreditsTemplate); // FUN_004b7390
        credits = Items.TraverseEquipmentType(0, nullptr);
        if (credits != nullptr)
            credits->SetCount(count);
    }

    CreditsTemplate.SetCount(count);
    Refresh(-1);
    return count;
}

void CTradeEquipList::Rebuild()
{
    // FUN_004bf720.
    EquipDescList& playerList = GetPlayerEquipDescList(); // FUN_004c4060
    Items.Clear(); // list::erase(begin, end)

    if (GetPlayerCredits() != 0) // FUN_004c4ce0
    {
        CreditsTemplate.SetCount((int)GetPlayerCredits());
        Items.Add(CreditsTemplate); // list::insert(end, template)
    }

    // Cargo only -- nothing mounted, nothing from a mission.
    for (std::list<EquipDesc>::const_iterator it = playerList.begin();
         it != playerList.end(); ++it)
    {
        EquipDesc const& desc = *it;
        if (desc.Equipped || desc.Mission)
            continue;
        Items.Add(desc);
    }

    Refresh(-1);

    int range = (int)Items.Count() - VisibleRows;
    if (range < 0)
        range = 0;
    ScrollBar->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)range);
}

void CTradeEquipList::Refresh(int index)
{
    // FUN_004bf850.
    size_t const size = Items.Count();

    if (index < 0)
    {
        std::list<EquipDesc>::iterator node =
            ListNodeAt(Items, CircularListPosition(size, TopIndex));
        size_t row = 0;
        if (row == Lines.size())
            return;
        while (node != Items.end())
        {
            CTradeEquipListLine* const line = Lines[row];
            line->SetItem(&*node);
            if (SelectMode != 0)
            {
                // Only the frame, icon and bar; credits greyed out.
                line->Hide();
                line->IconFrame->Show();
                line->IconMesh->Show();
                line->HealthBar->Show();
                if (line->Item != nullptr && line->Item->ArchID == 0)
                {
                    line->IconFrame->Disable();
                    line->IconMesh->Disable();
                }
                line->SetHighlight(1);
            }
            else
            {
                // FUN_004bee70 inlined.
                line->SetHighlight(Highlight);
            }
            ++node;
            ++row;
            if (row == Lines.size())
                break;
        }

        // The rows past the end of the list are blanked and hidden.
        for (; row < Lines.size(); ++row)
        {
            CTradeEquipListLine* const line = Lines[row];
            line->IconMesh->SetProperty(WIN_PROP_MESH, PointerArg(g_ItemViewMesh), 0);
            line->ItemName->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
            line->ItemCount->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
            line->InUse = 0;
            line->Hide();
        }
        return;
    }

    // One item, when its row is on screen. Every retail caller passes -1, so this path never
    // runs; an Index at or past the end would reach the list's head node in retail.
    int const row = index - TopIndex;
    if (row >= VisibleRows || row < 0)
        return;
    std::list<EquipDesc>::iterator const node =
        ListNodeAt(Items, CircularListPosition(size, index));
    // FUN_004c38b0 is the vector's "invalid vector<T> subscript" throw -- at() here.
    Lines.at((size_t)row)->SetItem(&*node);
    if (SelectMode != 0)
    {
        CTradeEquipListLine* const line = Lines.at((size_t)row);
        line->Hide();
        line->IconFrame->Show();
        line->IconMesh->Show();
        line->HealthBar->Show();
        if (line->Item != nullptr && line->Item->ArchID == 0)
        {
            line->IconFrame->Disable();
            line->IconMesh->Disable();
        }
        line->SetHighlight(1);
        return;
    }
    Lines.at((size_t)row)->SetHighlight(Highlight);
}
