// The "NN_CommodityByBase" window of the NeuroNet inventory: a sortable table of the bases that
// trade a commodity, with their system and price, and the trade report of the inventory info card.
//
// NN_Inventory opens the window from its trade-routes button; a row click closes it and hands the
// base to the nav map.
//
// Retail: freelancer.exe, class NN_CommodityByBase.

#pragma once

// The window and the info card's trade report read the same three tables: the rows, and the
// base and system names keyed by space-object id.
//
// The rows are keyed by the base's space object (Universe::IBase::SpaceObjectID), the id the
// player's visit map is keyed by too. The original's map value is a malloc'd wide string; here
// it is a std::wstring.

#include "Common/RenderDisplayList.h"
#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <map>
#include <stddef.h>
#include <string>
#include <vector>

class CUIScroll;

// One row of g_CommodityByBaseRows.
struct CommodityByBaseRow
{
    unsigned SpaceObjectID; // the base's space object
    int Price;              // ftol of the market price, or of CGoodInfo::Price
    bool BaseSells;        // the report appends " - Base Sells this Item"
};

extern std::vector<CommodityByBaseRow> g_CommodityByBaseRows;
extern std::map<unsigned, std::wstring> g_CommodityByBaseBaseNames;
extern std::map<unsigned, std::wstring> g_CommodityByBaseSystemNames;

// False for ids 0 and for the ten base-name ids 0x3fc27, 0x3fc2e,
// 0x3fc28, 0xeb41, 0xeb3f, 0x300ea, 0x30052, 0x3009c, 0x3009d, 0x300bf; true otherwise.
bool IsCommodityByBaseListedName(int ids);

// Empty the three tables, then one row for every base whose space
// object the player knows (VISIT_COMMODITIES), with the price of archID's good there.
void BuildCommodityByBaseRows(unsigned archID);

// The sort columns of the commodity-by-base list (CNNCommodityByBase::m_SortColumn, the column
// title buttons m_PriceTitle / m_BaseTitle / m_SystemTitle / m_BuySellTitle).
enum CommodityByBaseColumn
{
    COMMODITY_COLUMN_PRICE = 1,
    COMMODITY_COLUMN_BASE = 2,
    COMMODITY_COLUMN_SYSTEM = 3,
    COMMODITY_COLUMN_BUY_SELL = 4
};

// Bubble-sort the rows by column: COMMODITY_COLUMN_PRICE price (high first) then base name,
// COMMODITY_COLUMN_BASE base name, COMMODITY_COLUMN_SYSTEM system name then price then base
// name, COMMODITY_COLUMN_BUY_SELL base-sells first then price; any other value leaves the rows
// as they are.
void SortCommodityByBaseRows(int column);

// The info card's trade report for archID: rebuild the rows, sort
// them by price, and append one "\n<price> <base>, <system>[ sells][ best]" line per row.
void AppendCommodityTradeReport(RenderDisplayList* card, unsigned archID);

// One visible line of the window: four text controls ("ItemName" style).
struct CommodityByBaseRowControls
{
    CWinControl* Price;   // "CommodityByBasePrice%d"
    CWinControl* BuySell; // "CommodityByBuySellPrice%d"
    CWinControl* Base;    // "CommodityByBaseBase%d"
    CWinControl* System;  // "CommodityByBaseSystem%d"
};

// The commodity-by-base window: a control that also handles the cancel event.
class CNNCommodityByBase : public CWinControl, public CEventHandler
{
public:
    // No member is written before Create.
    CNNCommodityByBase();
    // Only the base destructors.
    ~CNNCommodityByBase() override;

    // Build the table for the archetype in data.
    bool Create(CWin3D* newParent, void* data) override;
    // Close when the window may not stand, else update the children
    // and colour the column titles and the rows under the mouse.
    void Update() override;
    // The scroll bar value and the clicks.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // USER_CANCEL closes the window.
    bool OnEvent(unsigned msgID) override;

    // Fill the 13 visible lines from m_FirstRow and set up the scroll bar.
    void RefreshRows();

private:
    unsigned m_ArchID;                      // Create's data
    CWinControl* m_CloseButton;              // "CommodityByBaseCloseButton"
    CWinControl* m_PriceTitle;               // "CommodityByBasePriceTitle"   (COMMODITY_COLUMN_PRICE)
    CWinControl* m_BaseTitle;                // "CommodityByBaseBaseTitle"    (COMMODITY_COLUMN_BASE)
    CWinControl* m_SystemTitle;              // "CommodityByBaseSystemTitle"  (COMMODITY_COLUMN_SYSTEM)
    CWinControl* m_BuySellTitle;             // "CommodityByBaseBuySellTitle" (COMMODITY_COLUMN_BUY_SELL)
    CUIScroll* m_Scroll;                     // "CommodityByBaseScroll"
    int m_SortColumn;
    int m_FirstRow;
    CommodityByBaseRowControls m_Rows[13];

private:
    // The close sequence of the close button, a row click, Update and OnEvent:
    // CWin3D::DeleteTree, which destroys every child tree and then the window.
    void Close();

    CNNCommodityByBase(CNNCommodityByBase const&) = delete;
    CNNCommodityByBase& operator=(CNNCommodityByBase const&) = delete;
};
