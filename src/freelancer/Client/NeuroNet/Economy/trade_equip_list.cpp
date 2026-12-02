// The trade window's item rows and lists: creating the rows, scrolling and selecting, and filling
// them from an EquipDescList. Declared in trade_equip_list.h.
//
// Retail: freelancer.exe, classes CTradeEquipListLine and CTradeEquipList (NN_Trade).

#include "NeuroNet/Economy/trade_equip_list.h"

#include "Interface/cargo_bar_control.h"
#include "Core/player_state.h" // GetPlayerEquipDescListRetail (FUN_004c4060), credits (FUN_004c4ce0)
#include "Interface/scroll_control.h"
#include "Common/client_cliobj.h"          // Archetype::CliObjMaterialPaths (companion +0x20)
#include "NeuroNet/Controls/nn_button_control.h"
#include "NeuroNet/Controls/nn_static_control.h"
#include "NeuroNet/Controls/nn_text_control.h"
#include "Space/Environment/star_sphere.h"            // Win3DIdentityRotation3X3 (FUN_004215b0)
#include "Interface/win_factory.h"

#include <stdint.h>
#include <stdio.h>
#include <wchar.h>

char g_TradeWidgetName[0x400];       // DAT_006724b8
int g_TradeWidgetNameCounter = 0;    // DAT_006728b8 (.bss)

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

    // Retail walks the circular VC6 list: from the first node, Steps times to ->next, where the
    // head sentinel sits after the last item and before the first. Position Size is the head.
    size_t CircularListPosition(size_t size, int steps)
    {
        if (steps <= 0)
            return 0;
        return (size_t)steps % (size + 1);
    }

    // The node at a CircularListPosition result: Position forward steps from the first node.
    // Position Size is the head sentinel, end() here.
    std::list<EquipDesc>::iterator ListNodeAt(std::list<EquipDesc>& list, size_t position)
    {
        std::list<EquipDesc>::iterator it = list.begin();
        for (size_t step = 0; step < position; ++step)
            ++it;
        return it;
    }
}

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
    CGoodInfo const* const good = GoodList::FindByArchetype(item->m_ArchID);
    outMesh->Clear();
    outMaterial->Clear();

    if (good == nullptr)
    {
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(item->m_ArchID);
        if (arch == nullptr)
            return;
        outMesh->m_Value = arch->m_DAArchetype.m_Value;
        outMaterial->Clear();
        Archetype::ICliObj* const companion = arch->m_Companion;
        if (companion != nullptr)
        {
            Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> const* const paths =
                Archetype::CliObjMaterialPaths(companion);
            if (paths->begin != nullptr && paths->end - paths->begin != 0)
                outMaterial->m_Value = paths->begin->path;
        }
        *outIDsName = arch->m_IDsName;
        *outIDsInfo = arch->m_IDsInfo;
        return;
    }

    if (good->m_ItemIcon.m_Value != nullptr && !shopArchetype)
    {
        outMesh->m_Value = good->m_ItemIcon.m_Value;
    }
    else
    {
        outMesh->m_Value = good->m_ShopArchetype.m_Value;
        outMaterial->Clear();
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(item->m_ArchID);
        if (good->m_MaterialLibrary.m_Value != nullptr)
        {
            outMaterial->m_Value = good->m_MaterialLibrary.m_Value;
        }
        else if (arch != nullptr)
        {
            Archetype::ICliObj* const companion = arch->m_Companion;
            if (companion != nullptr)
            {
                Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> const* const paths =
                    Archetype::CliObjMaterialPaths(companion);
                if (paths->begin != nullptr && paths->end - paths->begin != 0)
                    outMaterial->m_Value = paths->begin->path;
            }
        }
    }

    *outIDsName = good->m_IDsName;
    *outIDsInfo = good->m_IDsInfo;
}

// ---------------------------------------------------------------------------------------------
// CTradeEquipListLine
// ---------------------------------------------------------------------------------------------

CTradeEquipListLine::CTradeEquipListLine(CTradeEquipList* newOwner)
    : m_Owner(newOwner)
    , m_Item(nullptr)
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

    if (m_Owner != nullptr && m_Owner->m_InfoCard != 0)
    {
        // The "?" button (offsets DAT_005d6128, DAT_005d612c), created hidden and above
        // everything else.
        at.x = base.x + 0.119f;
        at.y = base.y + 0.021f;
        at.z = position->z;
        zero = {0.0f, 0.0f, 0.0f};
        FormatTradeWidgetName("InfoCard");
        m_InfoCard = parent->CreateButtonControl(
            g_TradeWidgetName, g_QuestionMesh, g_QuestionMesh, nullptr, nullptr, &at, nullptr, &zero,
            0, 0, 0, 1, 0, 0, 0);
        m_InfoCard->m_OwnerData = PointerField(this);
        WinControlHalfExtentsFromMesh(&m_InfoCard->m_HalfExtents, &m_InfoCard->m_MeshHolder);
        m_InfoCard->SetHitPriority(1000);
        m_InfoCard->Hide();
    }
    else
    {
        m_InfoCard = nullptr;
    }

    zero = {0.0f, 0.0f, 0.0f};
    FormatTradeWidgetName("InfoFrame");
    m_InfoFrame = parent->CreateButtonControl(
        g_TradeWidgetName, g_ItemInfoMesh, g_ItemInfoMesh, nullptr, nullptr, &base, nullptr, &zero, 1,
        0, 0, 1, 0, 0, 0);
    m_InfoFrame->m_OwnerData = PointerField(this);
    WinControlHalfExtentsFromMesh(&m_InfoFrame->m_HalfExtents, &m_InfoFrame->m_MeshHolder);

    // The item frame (0.175 is the string "333>" read as a float, 0x005d60a4), always drawn
    // tinted (+0x337).
    at.x = base.x - 0.175f;
    at.y = base.y;
    at.z = base.z;
    zero = {0.0f, 0.0f, 0.0f};
    FormatTradeWidgetName("IconFrame");
    m_IconFrame = parent->CreateButtonControl(
        g_TradeWidgetName, g_ItemViewMesh, g_ItemViewMesh, nullptr, nullptr, &at, nullptr, &zero, 1,
        0, 0, 1, 0, 0, 0);
    m_IconFrame->m_OwnerData = PointerField(this);
    m_IconFrame->SetGlow(1);
    WinControlHalfExtentsFromMesh(&m_IconFrame->m_HalfExtents, &m_IconFrame->m_MeshHolder);

    // The icon at the same place, a StaticControl.
    Vector iconAt;
    iconAt.x = base.x - 0.175f;
    iconAt.y = base.y;
    iconAt.z = base.z;
    zero = {0.0f, 0.0f, 0.0f};
    at = {0.0f, 0.0f, 0.0f};
    FormatTradeWidgetName("IconMesh");
    m_IconMesh = parent->CreateStaticControl(g_TradeWidgetName, g_ItemViewMesh, &iconAt, nullptr, &at, 0,
                                           0, 0, 1, 0, 1, 1, 100, 0, 0, &zero);
    m_IconMesh->m_UserData = PointerField(m_IconMesh);
    m_IconMesh->m_OwnerData = PointerField(this);
    WinControlHalfExtentsFromMesh(&m_IconMesh->m_HalfExtents, &m_IconMesh->m_MeshHolder);
    m_InfoFrame->m_UserData = PointerField(m_IconMesh);

    // DAT_005c99c8.
    iconAt.x = base.x - 0.01f;
    iconAt.y = base.y;
    iconAt.z = base.z;
    FormatTradeWidgetName("ItemName");
    m_ItemName = parent->CreateTextControl(g_TradeWidgetName, "ItemName", &iconAt, nullptr, 0.23f,
                                         0.066f, 1.5f, 0, 0, 0, 0);

    // DAT_005d011c, DAT_005c99c8.
    iconAt.x = base.x + 0.03f;
    iconAt.y = base.y - 0.01f;
    iconAt.z = base.z;
    FormatTradeWidgetName("ItemCount");
    m_ItemCount = parent->CreateTextControl(g_TradeWidgetName, "ItemName", &iconAt, nullptr, 0.19f,
                                          0.025f, 1.5f, 0, 2, 0, 0);

    // The health bar straight from the factory (no Init, no null test); 0.176 is the string
    // "X94>" read as a float (0x005d6030), 0.0272 DAT_005d602c.
    FormatTradeWidgetName("CargoBar");
    m_HealthBar = static_cast<CCargoBarControl*>(
        WinFactoryCreate(g_TradeWidgetName, "CargoBarControl", parent, nullptr));
    m_HealthBar->m_HalfExtents = {0.0264f, 0.0032f, 0.0f};
    m_HealthBar->m_Horizontal = 1;
    m_HealthBar->m_Offset.x = base.x - 0.176f;
    m_HealthBar->m_Offset.y = base.y - 0.0272f;
    m_HealthBar->m_Offset.z = base.z;
    m_HealthBar->m_Capacity = 100.0f;
    m_HealthBar->m_Used = 100.0f;
    m_HealthBar->m_Color[0] = 0x00;
    m_HealthBar->m_Color[1] = 0xc8;
    m_HealthBar->m_Color[2] = 0x00;
    m_HealthBar->m_Color[3] = 0xff;
    m_HealthBar->SetProperty(WIN_PROP_RENDER_FLAGS, RENDER_ARG_NO_WIRE_RENDER, 0);
}

void CTradeEquipListLine::Hide()
{
    // FUN_004bed40.
    m_IconFrame->Hide();
    m_IconMesh->Hide();
    m_InfoFrame->Hide();
    m_HealthBar->Hide();
    m_ItemName->Hide();
    m_ItemCount->Hide();
    if (m_InfoCard != nullptr)
        m_InfoCard->Hide();
}

void CTradeEquipListLine::Show()
{
    // FUN_004bedc0. The info card is hidden, not shown.
    m_IconFrame->Show();
    m_IconFrame->Enable();
    m_IconMesh->Show();
    m_IconMesh->Enable();
    m_InfoFrame->Show();
    m_HealthBar->Show();
    m_ItemName->Show();
    m_ItemCount->Show();
    if (m_InfoCard != nullptr)
        m_InfoCard->Hide();
}

void CTradeEquipListLine::SetHighlight(unsigned char on)
{
    // FUN_004bee70.
    unsigned char const bit2 = (unsigned char)(on << 2);
    unsigned char const bit3 = (unsigned char)(on << 3);
    m_IconFrame->SetButtonBits2(MergeBits(m_IconFrame->GetButtonBits2(), bit2, 0x04));
    m_IconFrame->SetButtonBits2(MergeBits(m_IconFrame->GetButtonBits2(), bit3, 0x08));
    m_InfoFrame->SetButtonBits2(MergeBits(m_InfoFrame->GetButtonBits2(), bit2, 0x04));
    m_InfoFrame->SetButtonBits2(MergeBits(m_InfoFrame->GetButtonBits2(), bit3, 0x08));
}

void CTradeEquipListLine::SetItem(EquipDesc* newItem)
{
    // FUN_004bef00.
    Show();

    if (newItem->m_ArchID == 0)
    {
        // Credits.
        m_IconMesh->SetProperty(WIN_PROP_MESH, PointerArg(g_CreditsIconMesh), 0);
        m_ItemName->SetProperty(TEXT_PROP_SET_IDS, 0x476, 0);
        if (m_InfoCard != nullptr)
            m_InfoCard->Hide();
        m_HealthBar->m_Used = 0.0f;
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
        if (mesh.m_Value != nullptr)
            m_IconMesh->SetProperty(WIN_PROP_MESH, PointerArg(mesh.m_Value), PointerArg(material.m_Value));
        m_ItemName->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)idsName, 0);
        // Truncated to an int percentage (100.0 is the double DAT_005ca320).
        m_HealthBar->m_Used = (float)(
            (int)((double)newItem->m_Health * 100.0));
    }

    wchar_t countText[58];
    swprintf(countText, 58, g_CountFormat, newItem->m_Count);
    m_ItemCount->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(countText), 0);

    // Byte +0 of the entry is the trade selection: its bit 0 becomes
    // bit 6 of +0x330 on both frames; any non-zero value lifts the row to draw layer 2, else a
    // pressed (+0x330 bit 0) item frame lifts it to 1. The name text keeps its layer.
    m_Item = newItem;
    unsigned char const selection = (unsigned char)(newItem->m_Cached & 0xff);
    unsigned char const bit6 = (unsigned char)(selection << 6);
    m_IconFrame->SetButtonBits(MergeBits(m_IconFrame->GetButtonBits(), bit6, 0x40));
    m_InfoFrame->SetButtonBits(MergeBits(m_InfoFrame->GetButtonBits(), bit6, 0x40));

    unsigned layer;
    if (selection != 0)
        layer = 2;
    else if ((m_IconFrame->GetButtonBits() & BUTTON_HOVERED) != 0)
        layer = 1;
    else
        layer = 0;
    m_IconFrame->SetDrawLayer(layer);
    m_IconMesh->SetDrawLayer(layer);
    m_InfoFrame->SetDrawLayer(layer);
    m_HealthBar->SetDrawLayer(layer);
    m_ItemCount->SetDrawLayer(layer);
    if (m_InfoCard != nullptr)
        m_InfoCard->SetDrawLayer(layer);
    m_InUse = 1;
}

// ---------------------------------------------------------------------------------------------
// CTradeEquipList
// ---------------------------------------------------------------------------------------------

CTradeEquipList::CTradeEquipList(CWinControl* newParent, char const* rowsHP,
                                 char const* scrollBackHP, char const* scrollUpHP,
                                 char const* scrollDownHP, char const* thumbTopHP,
                                 char const* thumbBottomHP, int newVisibleRows,
                                 unsigned char newInfoCard, unsigned char newHighlight)
    : m_ScrollBar(nullptr)
    , m_Parent(newParent)
    , m_TopIndex(0)
    , m_VisibleRows(newVisibleRows)
    , m_SelectedItem(nullptr)
    , m_InfoCard(newInfoCard)
    , m_SelectMode(0)
    , m_Highlight(newHighlight)
    , m_CargoVolume(0.0)
{
    // FUN_004bf120. +0x04 and +0x34 are not written.
    m_CreditsTemplate.SetCount(0);

    // The first row at the translation of the parent's RowsHp hardpoint (an identity transform
    // when it has none).
    Transform xform;
    TransformSetIdentity(xform);
    m_Parent->GetHardpointTransform(rowsHP, &xform);
    Vector rowAt;
    rowAt = xform.translation;

    CTradeEquipListLine* line = new CTradeEquipListLine(this);
    line->Init(m_Parent, &rowAt);
    m_Lines.insert(m_Lines.end(), line); // FUN_00537260

    // The row pitch is the first info frame's full height.
    float rowHeight;
    if (line->m_InfoFrame != nullptr)
        rowHeight = line->m_InfoFrame->m_HalfExtents.y + line->m_InfoFrame->m_HalfExtents.y;
    else
        rowHeight = 0.0f;

    if (m_VisibleRows > 1)
    {
        for (int row = m_VisibleRows - 1; row != 0; --row)
        {
            rowAt.y = rowAt.y - rowHeight;
            line = new CTradeEquipListLine(this);
            line->Init(m_Parent, &rowAt);
            m_Lines.insert(m_Lines.end(), line);
        }
    }

    // Four rows is the transfer list's bar, anything else the inventory's.
    char const* const backMesh = (m_VisibleRows == 4) ? g_TransferScrollBarMesh : g_InventoryScrollBarMesh;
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
    m_ScrollBar = m_Parent->CreateScrollControl(
        g_TradeWidgetName, backMesh, &backOffset, scrollBackHP, &backMouse, true, g_DownArrowMesh,
        &nextOffset, scrollDownHP, &nextMouse, false, g_UpArrowMesh, &prevOffset, scrollUpHP,
        &prevMouse, false, g_ScrollHandleMesh, &thumbOffset0, &thumbOffset1, thumbTopHP,
        thumbBottomHP, &thumbMouse, false, 0, 0, m_VisibleRows, false, false);
    m_ScrollBar->m_OwnerData = PointerField(this);

    Refresh(-1);
}

CTradeEquipList::~CTradeEquipList()
{
    // FUN_004bf540.
    for (size_t index = 0; index < m_Lines.size(); ++index)
    {
        if (m_Lines[index] != nullptr)
            delete m_Lines[index];
    }
    m_Lines.clear();
}

int CTradeEquipList::SetMoney(int count)
{
    // FUN_004bf620.
    EquipDesc* credits = m_Items.TraverseEquipmentType(0, nullptr);
    if (credits != nullptr)
    {
        if (count == 0)
        {
            // Every entry with the credits entry's id goes. Retail keeps comparing against the
            // freed node; its id is read once here.
            unsigned short const creditsID = credits->m_ID;
            std::list<EquipDesc>::iterator it = m_Items.m_Items.begin();
            while (it != m_Items.m_Items.end())
            {
                if (it->m_ID == creditsID)
                    it = m_Items.m_Items.erase(it);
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
        m_Items.m_Items.push_back(m_CreditsTemplate); // FUN_004b7390
        credits = m_Items.TraverseEquipmentType(0, nullptr);
        if (credits != nullptr)
            credits->SetCount(count);
    }

    m_CreditsTemplate.SetCount(count);
    Refresh(-1);
    return count;
}

void CTradeEquipList::Rebuild()
{
    // FUN_004bf720.
    EquipDescList& playerList = GetPlayerEquipDescListRetail(); // FUN_004c4060
    m_Items.m_Items.clear(); // list::erase(begin, end)

    if (GetPlayerCreditsRetail() != 0) // FUN_004c4ce0
    {
        m_CreditsTemplate.SetCount((int)GetPlayerCreditsRetail());
        m_Items.m_Items.push_back(m_CreditsTemplate); // list::insert(end, template)
    }

    // Cargo only -- nothing mounted, nothing from a mission.
    for (std::list<EquipDesc>::const_iterator it = playerList.m_Items.begin();
         it != playerList.m_Items.end(); ++it)
    {
        EquipDesc const& desc = *it;
        if (desc.m_Equipped || desc.m_Mission)
            continue;
        m_Items.m_Items.push_back(desc);
    }

    Refresh(-1);

    int range = (int)m_Items.m_Items.size() - m_VisibleRows;
    if (range < 0)
        range = 0;
    m_ScrollBar->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)range);
}

void CTradeEquipList::Refresh(int index)
{
    // FUN_004bf850.
    size_t const size = m_Items.m_Items.size();

    if (index < 0)
    {
        std::list<EquipDesc>::iterator node =
            ListNodeAt(m_Items.m_Items, CircularListPosition(size, m_TopIndex));
        size_t row = 0;
        if (row == m_Lines.size())
            return;
        while (node != m_Items.m_Items.end())
        {
            CTradeEquipListLine* const line = m_Lines[row];
            line->SetItem(&*node);
            if (m_SelectMode != 0)
            {
                // Only the frame, icon and bar; credits greyed out.
                line->Hide();
                line->m_IconFrame->Show();
                line->m_IconMesh->Show();
                line->m_HealthBar->Show();
                if (line->m_Item != nullptr && line->m_Item->m_ArchID == 0)
                {
                    line->m_IconFrame->Disable();
                    line->m_IconMesh->Disable();
                }
                line->SetHighlight(1);
            }
            else
            {
                // FUN_004bee70 inlined.
                line->SetHighlight(m_Highlight);
            }
            ++node;
            ++row;
            if (row == m_Lines.size())
                break;
        }

        // The rows past the end of the list are blanked and hidden.
        for (; row < m_Lines.size(); ++row)
        {
            CTradeEquipListLine* const line = m_Lines[row];
            line->m_IconMesh->SetProperty(WIN_PROP_MESH, PointerArg(g_ItemViewMesh), 0);
            line->m_ItemName->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
            line->m_ItemCount->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
            line->m_InUse = 0;
            line->Hide();
        }
        return;
    }

    // One item, when its row is on screen. Every retail caller passes -1, so this path never
    // runs; an Index at or past the end would reach the list's head node in retail.
    int const row = index - m_TopIndex;
    if (row >= m_VisibleRows || row < 0)
        return;
    std::list<EquipDesc>::iterator const node =
        ListNodeAt(m_Items.m_Items, CircularListPosition(size, index));
    // FUN_004c38b0 is the vector's "invalid vector<T> subscript" throw -- at() here.
    m_Lines.at((size_t)row)->SetItem(&*node);
    if (m_SelectMode != 0)
    {
        CTradeEquipListLine* const line = m_Lines.at((size_t)row);
        line->Hide();
        line->m_IconFrame->Show();
        line->m_IconMesh->Show();
        line->m_HealthBar->Show();
        if (line->m_Item != nullptr && line->m_Item->m_ArchID == 0)
        {
            line->m_IconFrame->Disable();
            line->m_IconMesh->Disable();
        }
        line->SetHighlight(1);
        return;
    }
    m_Lines.at((size_t)row)->SetHighlight(m_Highlight);
}
