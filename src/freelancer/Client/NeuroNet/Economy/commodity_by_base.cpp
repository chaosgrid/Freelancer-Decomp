// The commodity-by-base window and its data: building and sorting the base rows for a commodity,
// the info card's trade report, and the window's creation, update and events. Declared in
// commodity_by_base.h.
//
// Retail: freelancer.exe, class NN_CommodityByBase.

#include "NeuroNet/Economy/commodity_by_base.h"

#include "Core/player_state.h" // GetPlayerVisitFlagsRetail (FUN_004c4da0)
#include "Core/globals.h"                // IsClientServerTickPaused (FUN_0042d730)
#include "Interface/event_handler.h"   // HUDPostCommand (FUN_005763b0)
#include "Space/HUD/hud_target.h"             // HUDIsMousePickBlocked (FUN_0045a740)
#include "Common/Fonts/ids_rdl.h"                // AppendTextMaybeXMLRdl (FUN_0057e2c0)
#include "Common/Fonts/ids_strings.h"            // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/mouse.h"          // GetClientSoftwareCursor, GetClientMouseCursorDrawFlag
#include "Common/misc_util.h"              // FormatGroupedNumber (FUN_004779a0)
#include "GameFlow/nav_bar.h"                // NavBarHasServiceWindow (FUN_00442720), NavBarIsAnimating (FUN_00442790)
#include "NeuroNet/Economy/nn_inventory.h"           // IsPlayerDockedRetail (FUN_004c4810)
#include "NeuroNet/nn_modal.h"               // NNFloatBits, NNMainButtonHasActivePanel, g_NNScreenUp
#include "NeuroNet/NavMap/nn_navmap.h"              // NavMapRequestFocus (FUN_004a2aa0)
#include "NeuroNet/Controls/nn_button_control.h"
#include "NeuroNet/Controls/nn_text_control.h"
#include "NeuroNet/Controls/nn_text_scratch.h"        // DAT_0066dc60 / DAT_0066fc60 / DAT_006119f8
#include "NeuroNet/Controls/nn_ui_pulse.h"            // NNUIPulseBlendARGB (FUN_00561da0), palette colours
#include "Space/player_behavior.h"        // GetPlayerObjRW (FUN_0054baf0)
#include "Space/Cameras/space_camera.h"           // CSpaceCamera
#include "Space/space_letterbox.h"        // IsLetterboxVisible (FUN_0041a3e0)
#include "Interface/UIPage/ui_scroll.h"
#include "Interface/win3d.h"                  // Win3DFindByName, Win3DDeleteTree, Win3DGetCamera
#include "Interface/win_factory.h"

#include "common_archetype.h"
#include "common_csys.h"            // Acquire3DMathEngine (FUN_005b73e0)
#include "common_goods.h"
#include "common_universe.h"
#include "x86math.h"
#include "string_ids.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

std::vector<CommodityByBaseRow> g_CommodityByBaseRows;
std::map<unsigned, std::wstring> g_CommodityByBaseBaseNames;
std::map<unsigned, std::wstring> g_CommodityByBaseSystemNames;

// Retail DAT_0066dacc -- WINFACTORY<NN_CommodityByBase> static (LAB_0046ed70).
CWinfactory<CNNCommodityByBase> g_NNCommodityByBaseFactory("NN_CommodityByBase");

namespace
{
    // DAT_0066db04 -- this TU's 3DMathEngine, acquired on first use by Update.
    CI3DMathEngine* g_CommodityByBaseMath = nullptr;

    char const g_CommodityByBaseMesh[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp"; // 005ce994
    char const g_CommodityByBaseCloseMesh[] = "Interface\\NeuroNet\\Inventory\\x.3db";           // 005d01d0

    // The column layout Create pushes as immediates: each column's x (shared by its title and
    // its 13 line texts), the title row's y, and the texts' widths, height and font scale.
    float const CBB_PRICE_X = NNFloatBits(0xbec7ae14);      // -0.39
    float const CBB_BUY_SELL_X = NNFloatBits(0xbe8b4396);    // -0.272
    float const CBB_BASE_X = NNFloatBits(0xbdcac083);       // -0.099
    float const CBB_SYSTEM_X = NNFloatBits(0x3e343958);     // 0.176
    float const CBB_TITLE_Y = NNFloatBits(0x3e428f5c);      // 0.19
    float const CBB_PRICE_WIDTH = NNFloatBits(0x3dcccccd);  // 0.1 (the buy / sell column too)
    float const CBB_BASE_WIDTH = NNFloatBits(0x3e851eb8);   // 0.26
    float const CBB_SYSTEM_WIDTH = NNFloatBits(0x3e4ccccd); // 0.2
    float const CBB_TEXT_HEIGHT = NNFloatBits(0x3cf5c28f);  // 0.03
    float const CBB_FONT_SCALE = NNFloatBits(0x3ff33333);   // 1.9

    // FUN_0046fc90 -- true when the window may not stay open: docked with a base-service window
    // or a moving NavBar, in space without a player ship, a "NeuroNetMissionMessage",
    // "NN_Trade" or "NN_Scanner" window, an NN_MainButton panel, a NeuroNet screen, a held
    // server tick, the letterbox, or the software cursor hidden.
    bool CommodityByBaseMustClose()
    {
        if (IsPlayerDockedRetail()) // FUN_004c4810
        {
            if (NavBarHasServiceWindow()) // FUN_00442720
                return true;
            if (NavBarIsAnimating()) // FUN_00442790
                return true;
        }
        else if (GetPlayerObjRW() == nullptr) // FUN_0054baf0
        {
            return true;
        }
        if (Win3DFindByName("NeuroNetMissionMessage") != nullptr)
            return true;
        if (Win3DFindByName("NN_Trade") != nullptr)
            return true;
        if (Win3DFindByName("NN_Scanner") != nullptr)
            return true;
        if (NNMainButtonHasActivePanel()) // FUN_0045a470
            return true;
        if (g_NNScreenUp) // DAT_0067dcc8
            return true;
        if (IsClientServerTickPaused()) // FUN_0042d730
            return true;
        if (IsLetterboxVisible()) // FUN_0041a3e0
            return true;
        if (GetClientMouseCursorDrawFlag() == 0) // FUN_0041dd90
            return true;
        return false;
    }

    // DAT_005d0214 L"???" -- what every name lookup below falls back to on a miss.
    wchar_t const g_CommodityUnknownName[] = L"???";

    // The inlined `find(key)` + `== end ? L"???" : node+0x10` of FUN_00470040 / FUN_004704d0.
    wchar_t const* CommodityByBaseName(std::map<unsigned, std::wstring> const& names,
                                       unsigned spaceObjectID)
    {
        std::map<unsigned, std::wstring>::const_iterator found = names.find(spaceObjectID);
        if (found == names.end())
            return g_CommodityUnknownName;
        return found->second.c_str();
    }

    void SwapCommodityByBaseRows(CommodityByBaseRow& a, CommodityByBaseRow& b)
    {
        CommodityByBaseRow const temp = a;
        a = b;
        b = temp;
    }
}

bool IsCommodityByBaseListedName(int ids)
{
    // FUN_004a2310, compares in retail's order.
    if (ids == 0x3fc27 || ids == 0x3fc2e || ids == 0x3fc28 || ids == 0xeb41 || ids == 0 ||
        ids == 0xeb3f || ids == 0x300ea || ids == 0x30052 || ids == 0x3009c ||
        ids == 0x3009d || ids == 0x300bf)
        return false;
    return true;
}

void BuildCommodityByBaseRows(unsigned archID)
{
    // FUN_0046f6d0.
    g_CommodityByBaseRows.clear();
    g_CommodityByBaseBaseNames.clear();
    g_CommodityByBaseSystemNames.clear();

    for (Universe::IBase* base = Universe::GetFirstBase(); base != nullptr;
         base = Universe::GetNextBase())
    {
        unsigned const spaceObjectID = base->m_SpaceObjectID;
        Universe::ISystem const* system = Universe::GetSystem(base->m_SystemID);
        if (system == nullptr || spaceObjectID == 0)
            continue;

        if (!IsCommodityByBaseListedName(base->m_StridName))
            continue;

        // The player's visit flags (nothing written on a miss) OR the object's own visit byte;
        // bit 4 (known) is required.
        unsigned char visitFlags = 0;
        GetPlayerVisitFlagsRetail(spaceObjectID, &visitFlags, 0, 0);
        visitFlags = (unsigned char)(visitFlags | base->m_SpaceObjectVisit);
        if ((visitFlags & VISIT_COMMODITIES) == 0)
            continue;

        if (g_CommodityByBaseSystemNames.find(spaceObjectID) == g_CommodityByBaseSystemNames.end())
        {
            GetIDsStringWWithRawFallback((unsigned)system->GetStridName(),
                                         g_NNTextScratchB, g_NNTextScratchCapacity);
            g_CommodityByBaseSystemNames.insert(
                std::pair<unsigned const, std::wstring>(spaceObjectID, g_NNTextScratchB));
        }

        if (g_CommodityByBaseBaseNames.find(spaceObjectID) == g_CommodityByBaseBaseNames.end())
        {
            GetIDsStringWWithRawFallback((unsigned)base->m_StridName,
                                         g_NNTextScratchB, g_NNTextScratchCapacity);
            g_CommodityByBaseBaseNames.insert(
                std::pair<unsigned const, std::wstring>(spaceObjectID, g_NNTextScratchB));
        }

        BaseData* data = BaseDataListGet()->GetBaseData(base->m_NicknameID);
        if (data == nullptr)
            continue;
        std::map<unsigned, MarketGoodInfo> const* market = &data->m_Market;

        // Without a market entry the good list's price is used and "sells" is false -- unless
        // the archetype has no good at all, which leaves price 0 and "sells" true.
        unsigned const goodID = Arch2Good(archID);
        int price = 0;
        bool baseSells = true;
        std::map<unsigned, MarketGoodInfo>::const_iterator entry = market->find(goodID);
        if (entry != market->end())
        {
            price = (int)entry->second.price;
            if (entry->second.maxInventory == 0)
                baseSells = false;
        }
        else
        {
            CGoodInfo const* good = GoodList::FindByArchetype(archID);
            if (good != nullptr)
            {
                price = (int)good->m_Price;
                baseSells = false;
            }
        }

        CommodityByBaseRow row;
        row.spaceObjectID = spaceObjectID;
        row.price = price;
        row.baseSells = baseSells;
        g_CommodityByBaseRows.push_back(row);
    }
}

void SortCommodityByBaseRows(int column)
{
    // FUN_00470040 -- a bubble sort until a pass swaps nothing.
    int const count = (int)g_CommodityByBaseRows.size();
    int const last = count - 1;
    if (column != COMMODITY_COLUMN_PRICE && column != COMMODITY_COLUMN_BASE && column != COMMODITY_COLUMN_SYSTEM &&
        column != COMMODITY_COLUMN_BUY_SELL)
        return;
    if (last <= 0)
        return;

    bool sorted = false;
    while (!sorted)
    {
        sorted = true;
        for (int index = 0; index < last; ++index)
        {
            CommodityByBaseRow& a = g_CommodityByBaseRows[index];
            CommodityByBaseRow& b = g_CommodityByBaseRows[index + 1];
            bool swap = false;

            if (column == COMMODITY_COLUMN_BASE)
            {
                wchar_t const* nameB = CommodityByBaseName(g_CommodityByBaseBaseNames, b.spaceObjectID);
                wchar_t const* nameA = CommodityByBaseName(g_CommodityByBaseBaseNames, a.spaceObjectID);
                if (_wcsicmp(nameA, nameB) > 0)
                    swap = true;
            }
            else if (column == 1)
            {
                if (a.price > b.price)
                {
                    swap = false;
                }
                else if (a.price < b.price)
                {
                    swap = true;
                }
                else
                {
                    wchar_t const* nameB = CommodityByBaseName(g_CommodityByBaseBaseNames, b.spaceObjectID);
                    wchar_t const* nameA = CommodityByBaseName(g_CommodityByBaseBaseNames, a.spaceObjectID);
                    if (_wcsicmp(nameA, nameB) > 0)
                        swap = true;
                }
            }
            else if (column == COMMODITY_COLUMN_SYSTEM)
            {
                wchar_t const* systemB = CommodityByBaseName(g_CommodityByBaseSystemNames, b.spaceObjectID);
                wchar_t const* systemA = CommodityByBaseName(g_CommodityByBaseSystemNames, a.spaceObjectID);
                int const systemOrder = _wcsicmp(systemA, systemB);
                if (systemOrder != 0)
                {
                    if (systemOrder > 0)
                        swap = true;
                }
                else if (a.price > b.price)
                {
                    swap = false;
                }
                else if (a.price < b.price)
                {
                    swap = true;
                }
                else
                {
                    wchar_t const* nameB = CommodityByBaseName(g_CommodityByBaseBaseNames, b.spaceObjectID);
                    wchar_t const* nameA = CommodityByBaseName(g_CommodityByBaseBaseNames, a.spaceObjectID);
                    if (_wcsicmp(nameA, nameB) > 0)
                        swap = true;
                }
            }
            else
            {
                if (a.baseSells && !b.baseSells)
                    swap = false;
                else if (!a.baseSells && b.baseSells)
                    swap = true;
                else if (a.price < b.price)
                    swap = true;
            }

            if (swap)
            {
                SwapCommodityByBaseRows(a, b);
                sorted = false;
            }
        }
    }
}

void AppendCommodityTradeReport(RenderDisplayList* card, unsigned archID)
{
    // FUN_004704d0.
    BuildCommodityByBaseRows(archID);
    SortCommodityByBaseRows(COMMODITY_COLUMN_PRICE);

    // One line per row, built in DAT_0066fc60 with DAT_0066dc60 as scratch.
    int const count = (int)g_CommodityByBaseRows.size();
    for (int index = 0; index < count; ++index)
    {
        CommodityByBaseRow const& row = g_CommodityByBaseRows[index];

        // FUN_004779a0 prefixes ids 0x2140.
        wcscpy(g_NNTextScratchB, L"\n");
        FormatGroupedNumber(g_NNTextScratchA, row.price, -1);
        wcscat(g_NNTextScratchB, g_NNTextScratchA);
        wcscat(g_NNTextScratchB, L" ");

        wcscat(g_NNTextScratchB,
               CommodityByBaseName(g_CommodityByBaseBaseNames, row.spaceObjectID));
        wcscat(g_NNTextScratchB, L", ");

        wcscat(g_NNTextScratchB,
               CommodityByBaseName(g_CommodityByBaseSystemNames, row.spaceObjectID));

        if (row.baseSells)
        {
            GetIDsStringWWithRawFallback(IDS_BASE_SELLS_ITEM_SUFFIX, g_NNTextScratchA, g_NNTextScratchCapacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
        }

        // ids 0x3dd (" (Best Known Price)") on the first row.
        if (index == 0)
        {
            GetIDsStringWWithRawFallback(IDS_BEST_KNOWN_PRICE_SUFFIX, g_NNTextScratchA, g_NNTextScratchCapacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
        }

        AppendTextMaybeXMLRdl(g_NNTextScratchB, (unsigned)wcslen(g_NNTextScratchB),
                              *card, false);
    }
}

CNNCommodityByBase::CNNCommodityByBase()
{
    // Inlined in FUN_00470790.
}

CNNCommodityByBase::~CNNCommodityByBase()
{
    // FUN_00470870.
}

void CNNCommodityByBase::Close()
{
    // Inlined at each close site.
    CWin3D* child = childHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->nextSibling;
        Win3DDeleteTree(child);
        child = next;
    }
    Destroy();
    delete this;
}

bool CNNCommodityByBase::Create(CWin3D* /*NewParent*/, void* data)
{
    // FUN_0046ef80.
    m_ArchID = (unsigned)reinterpret_cast<uintptr_t>(data);
    m_FirstRow = 0;
    m_SortColumn = 0;

    SetMesh(g_CommodityByBaseMesh, 0);
    WinControlHalfExtentsFromMesh(&m_HalfExtents, &m_MeshHolder);

    Vector const titlePosition = {NNFloatBits(0xbed58106), NNFloatBits(0x3e841893), 0.0f};
    CWinControl* const title = CreateTextControl(
        "CommodityByBaseTitle", "PageHeader", &titlePosition, nullptr, NNFloatBits(0x3f5645a2),
        NNFloatBits(0x3d75c28f), NNFloatBits(0x3fc00000), 0, 1, 0, 1);

    // ids 0x3d5, then " - " and the equipment's name when the archetype is equipment.
    GetIDsStringWWithRawFallback(IDS_TRADE_ROUTE_INFORMATION, g_NNTextScratchB, g_NNTextScratchCapacity);
    if (m_ArchID != 0)
    {
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(m_ArchID);
        if (equip != nullptr)
        {
            wcscat(g_NNTextScratchB, L" - ");
            GetIDsStringWWithRawFallback((unsigned)equip->m_IDsName, g_NNTextScratchA,
                                         g_NNTextScratchCapacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
        }
    }

    // CharUpperW is delay-loaded in retail (FUN_005b74d9); the title is not null-tested.
    CharUpperW(g_NNTextScratchB);
    title->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);

    {
        Vector const position = {NNFloatBits(0x3ecd4fdf), NNFloatBits(0x3e72b021), 0.0f};
        Vector const extents = {NNFloatBits(0x3c9374bc), NNFloatBits(0x3c9374bc), 0.0f};
        m_CloseButton = CreateButtonControl("CommodityByBaseCloseButton", g_CommodityByBaseCloseMesh,
                                          nullptr, "ui_select_item", nullptr, &position, nullptr,
                                          &extents, 0, 0, 0, 0, IDS_TIP_CLOSE, 0, 0);
    }

    // The four column titles; SetProperty is called without a null test.
    {
        Vector const position = {CBB_PRICE_X, CBB_TITLE_Y, 0.0f};
        m_PriceTitle = CreateTextControl("CommodityByBasePriceTitle", "SubHeader", &position, nullptr,
                                       CBB_PRICE_WIDTH, CBB_TEXT_HEIGHT,
                                       CBB_FONT_SCALE, IDS_PRICES, 0, 0, 1);
        m_PriceTitle->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }
    {
        Vector const position = {CBB_BASE_X, CBB_TITLE_Y, 0.0f};
        m_BaseTitle = CreateTextControl("CommodityByBaseBaseTitle", "SubHeader", &position, nullptr,
                                      CBB_BASE_WIDTH, CBB_TEXT_HEIGHT,
                                      CBB_FONT_SCALE, IDS_BASE_NAMES, 0, 0, 1);
        m_BaseTitle->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }
    {
        Vector const position = {CBB_SYSTEM_X, CBB_TITLE_Y, 0.0f};
        m_SystemTitle = CreateTextControl("CommodityByBaseSystemTitle", "SubHeader", &position,
                                        nullptr, CBB_SYSTEM_WIDTH, CBB_TEXT_HEIGHT,
                                        CBB_FONT_SCALE, IDS_SYSTEM_NAMES, 0, 0, 1);
        m_SystemTitle->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }
    {
        Vector const position = {CBB_BUY_SELL_X, CBB_TITLE_Y, 0.0f};
        m_BuySellTitle = CreateTextControl("CommodityByBaseBuySellTitle", "SubHeader", &position,
                                         nullptr, CBB_PRICE_WIDTH, CBB_TEXT_HEIGHT,
                                         CBB_FONT_SCALE, IDS_BASE_SELLS, 0, 0, 1);
        m_BuySellTitle->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }

    // 13 lines. Retail computes Y on x87 with one rounding at the store; the product and the
    // difference are exact in double, so the port's one rounding gives the same float.
    float const lineTop = NNFloatBits(0x3e1cac08);   // DAT_005d0118 0.153
    float const lineStep = NNFloatBits(0x3cf5c28f);  // DAT_005d011c 0.03
    for (int line = 0; line < 13; ++line)
    {
        float const y = (float)((double)lineTop -
                                           (double)line *
                                               (double)lineStep);
        char name[0xf0];
        CommodityByBaseRowControls& controls = m_Rows[line];

        sprintf(name, "CommodityByBasePrice%d", line);
        Vector const pricePosition = {CBB_PRICE_X, y, 0.0f};
        controls.price = CreateTextControl(name, "ItemName", &pricePosition, nullptr,
                                           CBB_PRICE_WIDTH, CBB_TEXT_HEIGHT,
                                           CBB_FONT_SCALE, 0, 0, 0, 1);
        controls.price->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        sprintf(name, "CommodityByBuySellPrice%d", line);
        Vector const buySellPosition = {CBB_BUY_SELL_X, y, 0.0f};
        controls.buySell = CreateTextControl(name, "ItemName", &buySellPosition, nullptr,
                                             CBB_PRICE_WIDTH, CBB_TEXT_HEIGHT,
                                             CBB_FONT_SCALE, 0, 0, 0, 1);
        controls.buySell->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        sprintf(name, "CommodityByBaseBase%d", line);
        Vector const basePosition = {CBB_BASE_X, y, 0.0f};
        controls.base = CreateTextControl(name, "ItemName", &basePosition, nullptr,
                                          CBB_BASE_WIDTH, CBB_TEXT_HEIGHT,
                                          CBB_FONT_SCALE, 0, 0, 0, 1);
        controls.base->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        sprintf(name, "CommodityByBaseSystem%d", line);
        Vector const systemPosition = {CBB_SYSTEM_X, y, 0.0f};
        controls.system = CreateTextControl(name, "ItemName", &systemPosition, nullptr,
                                            CBB_SYSTEM_WIDTH, CBB_TEXT_HEIGHT,
                                            CBB_FONT_SCALE, 0, 0, 0, 1);
        controls.system->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }

    {
        Vector const position = {NNFloatBits(0x3ec83127), NNFloatBits(0x3e6d9168),
                                 NNFloatBits(0xbfa4dd2f)};
        m_Scroll = CreateUIScroll("CommodityByBaseScroll", &position, NNFloatBits(0x3c9ba5e3),
                                NNFloatBits(0x3ecfdf3b), 0, 5, 3, 0);
    }

    BuildCommodityByBaseRows(m_ArchID);
    if (m_SortColumn != COMMODITY_COLUMN_PRICE)
    {
        m_SortColumn = COMMODITY_COLUMN_PRICE;
        SortCommodityByBaseRows(COMMODITY_COLUMN_PRICE);
    }
    RefreshRows();

    RegisterEvent(USER_CANCEL);
    SetOffset(0.0f, NNFloatBits(0x3d9ba5e3), NNFloatBits(0xbfa4dd2f));
    SetPosition(&m_Position);

    // FUN_004b5060 with the window's current parent and no data, not Create's arguments.
    return CWin3D::Create(parent, nullptr);
}

void CNNCommodityByBase::RefreshRows()
{
    // FUN_0046fa80.
    int const count = (int)g_CommodityByBaseRows.size();

    // Line i shows row m_FirstRow + i (signed compare with the count).
    int row = m_FirstRow;
    for (int line = 0; line < 13; ++line, ++row)
    {
        CommodityByBaseRowControls& controls = m_Rows[line];
        if (row >= count)
        {
            controls.base->m_Flags = (unsigned char)(controls.base->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
            controls.price->m_Flags = (unsigned char)(controls.price->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
            controls.system->m_Flags = (unsigned char)(controls.system->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
            controls.buySell->m_Flags = (unsigned char)(controls.buySell->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
            continue;
        }

        controls.base->m_Flags = (unsigned char)(controls.base->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        controls.price->m_Flags = (unsigned char)(controls.price->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        controls.system->m_Flags = (unsigned char)(controls.system->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        controls.buySell->m_Flags = (unsigned char)(controls.buySell->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);

        CommodityByBaseRow const& data = g_CommodityByBaseRows[row];

        FormatGroupedNumber(g_NNTextScratchB, data.price, -1);
        controls.price->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);

        unsigned const sellsIDs = data.baseSells ? 0x3d9u : 0x3dau;
        controls.buySell->SetProperty(TEXT_PROP_SET_IDS, sellsIDs, 0);

        controls.base->SetProperty(
            0x1d,
            reinterpret_cast<uintptr_t>(
                CommodityByBaseName(g_CommodityByBaseBaseNames, data.spaceObjectID)),
            0);

        controls.system->SetProperty(
            0x1d,
            reinterpret_cast<uintptr_t>(
                CommodityByBaseName(g_CommodityByBaseSystemNames, data.spaceObjectID)),
            0);
    }

    // The scroll bar is hidden while the rows fit.
    int const extra = count - 13;
    if (extra <= 0)
    {
        m_Scroll->Disable();
        m_Scroll->m_Flags = (unsigned char)(m_Scroll->m_Flags & ~WIN3D_VISIBLE);
        return;
    }
    m_Scroll->Enable();
    m_Scroll->m_Flags = (unsigned char)(m_Scroll->m_Flags | WIN3D_VISIBLE);
    m_Scroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(extra + 2));
}

intptr_t CNNCommodityByBase::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_0046f550. 0x3e from the scroll bar moves the first row; 0x3e from anything else and
    // 0x26 are clicks.
    if (msg != WIN_NOTIFY_CLICK)
    {
        if (msg != WIN_NOTIFY_SCROLL_VALUE)
            return 0;
        if (a == reinterpret_cast<uintptr_t>(m_Scroll))
        {
            m_FirstRow = (int)b;
            RefreshRows();
            return 1;
        }
    }

    if (a == reinterpret_cast<uintptr_t>(m_CloseButton))
    {
        Close();
        HUDPostCommand(USER_INVENTORY, 0);
        return 1;
    }

    // A column title click returns 0.
    int column = 0;
    if (a == reinterpret_cast<uintptr_t>(m_PriceTitle))
        column = COMMODITY_COLUMN_PRICE;
    else if (a == reinterpret_cast<uintptr_t>(m_BaseTitle))
        column = COMMODITY_COLUMN_BASE;
    else if (a == reinterpret_cast<uintptr_t>(m_SystemTitle))
        column = COMMODITY_COLUMN_SYSTEM;
    else if (a == reinterpret_cast<uintptr_t>(m_BuySellTitle))
        column = COMMODITY_COLUMN_BUY_SELL;
    if (column != 0)
    {
        if (m_SortColumn != column)
        {
            m_SortColumn = column;
            SortCommodityByBaseRows(column);
        }
        RefreshRows();
        return 0;
    }

    for (int line = 0; line < 13; ++line)
    {
        CommodityByBaseRowControls const& controls = m_Rows[line];
        if (a != reinterpret_cast<uintptr_t>(controls.base) &&
            a != reinterpret_cast<uintptr_t>(controls.price) &&
            a != reinterpret_cast<uintptr_t>(controls.system) &&
            a != reinterpret_cast<uintptr_t>(controls.buySell))
            continue;

        // Read before the close; no bounds test, as in retail.
        unsigned const id = g_CommodityByBaseRows[m_FirstRow + line].spaceObjectID;
        Close();
        NavMapRequestFocus(id, 0); // FUN_004a2aa0
        return 1;
    }
    return 0;
}

void CNNCommodityByBase::Update()
{
    // LAB_0046fd20.
    if (CommodityByBaseMustClose())
    {
        Close();
        return;
    }

    CWin3D::Update();

    // The cursor ray through the Win3D camera DAT_0067dbf8.
    CSpaceCamera* const cam = Win3DGetCamera();
    int cursorX = 0;
    int cursorY = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, nullptr); // DAT_00616840 / DAT_00616844
    Vector local;
    local.x = (float)(((double)cursorX - cam->m_ScreenCenterX) /
                                 cam->m_XScale * cam->m_ZNear);
    local.y = (float)(((double)cursorY - cam->m_ScreenCenterY) /
                                 cam->m_YScale * cam->m_ZNear);
    local.z = -cam->m_ZNear;
    Matrix orientation;
    orientation = cam->m_World;
    if (g_CommodityByBaseMath == nullptr)
        g_CommodityByBaseMath = Acquire3DMathEngine(); // FUN_005b73e0
    Vector world;
    g_CommodityByBaseMath->TransformMatrix(world, orientation, local);
    double const inv = 1.0 / sqrt((double)world.x * world.x +
                                  (double)world.y * world.y +
                                  (double)world.z * world.z);
    Vector ray;
    ray.x = (float)(world.x * inv);
    ray.y = (float)(world.y * inv);
    ray.z = (float)(world.z * inv);

    // Column titles: the sorted column is amber (DAT_00679ba4), one under the mouse pulses.
    CWinControl* const titles[5] = {nullptr, m_PriceTitle, m_BaseTitle, m_SystemTitle, m_BuySellTitle};
    for (int column = 1; column < 5; ++column)
    {
        CWinControl* const title = titles[column];
        if (title == nullptr || (title->m_Flags & WIN3D_VISIBLE) == 0)
            continue;
        unsigned long color = g_NNPaletteCyan;
        if (m_SortColumn == column)
        {
            color = g_NNPaletteAmber;
        }
        else if (title->HitTest(&ray))
        {
            unsigned long pulse = 0;
            NNUIPulseBlendARGB(&pulse);
            color = pulse;
        }
        title->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);
    }

    // A visible line (tested on its base name) pulses when the mouse is over any of its four
    // controls.
    for (int line = 0; line < 13; ++line)
    {
        CommodityByBaseRowControls const& controls = m_Rows[line];
        if (controls.base == nullptr || (controls.base->m_Flags & WIN3D_VISIBLE) == 0)
            continue;
        unsigned long color = g_NNPaletteCyan;
        if (controls.base->HitTest(&ray) || controls.buySell->HitTest(&ray) ||
            controls.price->HitTest(&ray) || controls.system->HitTest(&ray))
        {
            unsigned long pulse = 0;
            NNUIPulseBlendARGB(&pulse);
            color = pulse;
        }
        controls.base->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);
        controls.buySell->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);
        controls.price->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);
        controls.system->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);
    }
}

bool CNNCommodityByBase::OnEvent(unsigned msgID)
{
    // FUN_0046ffe0 on the +0x32c face.
    if (HUDIsMousePickBlocked()) // FUN_0045a740
        return false;
    if (msgID != USER_CANCEL)
        return false;
    Close();
    return true;
}
