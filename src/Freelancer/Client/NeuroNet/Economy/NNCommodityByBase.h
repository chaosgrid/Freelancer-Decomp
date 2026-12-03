// The "NN_CommodityByBase" window of the NeuroNet inventory: a sortable table of the bases that
// trade a commodity, with their system and price, and the trade report of the inventory info card.
//
// NN_Inventory opens the window from its trade-routes button; a row click closes it and hands the
// base to the nav map.
//
// Retail: freelancer.exe, class NN_CommodityByBase.

#pragma once

// The window is WINFACTORY DAT_0066dacc (ctor FUN_0046ef80); the info card's trade report is
// FUN_004704d0. Both read the same three tables:
//
//   DAT_0066dabc  std::vector of 0xc-byte rows (static init LAB_0046eda0, dtor LAB_0046edd0)
//   DAT_0066daa4  std::map space-object id -> base name   (static init LAB_0046ee10 via
//                 FUN_004706b0, dtor LAB_0046ee40)
//   DAT_0066da90  std::map space-object id -> system name (static init LAB_0046ef30 via
//                 FUN_004706b0, dtor LAB_0046ef60)
//
// The rows are keyed by the base's space object (Universe::IBase::SpaceObjectId, retail BASE
// vt+0x5c), the id the player's visit map is keyed by too. Retail's map value is a two-dword
// wide string {wchar_t* Ptr; unsigned Capacity} assigned with FUN_00413df0 (malloc / realloc
// + wcsncpy) and freed with free() (FUN_0046fa50); the port keeps std::wstring.
//
// NN_Inventory opens the window with the selected commodity's archetype (its "trade routes"
// button); a row click closes it and hands the row's space object to the nav map
// (FUN_004a2aa0).

#include "Common/RenderDisplayList.h" // RenderDisplayList
#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <map>
#include <stddef.h>
#include <string>
#include <vector>

class CUIScroll;

// One row of DAT_0066dabc (0xc bytes).
struct CommodityByBaseRow
{
    unsigned spaceObjectID; // +0x00 the base's space object (IBase vt+0x5c)
    int price;              // +0x04 ftol of the market price, or of GoodInfo::Price
    bool baseSells;        // +0x08 ids 0x3e5 " - Base Sells this Item"
};

extern std::vector<CommodityByBaseRow> g_CommodityByBaseRows;         // DAT_0066dabc
extern std::map<unsigned, std::wstring> g_CommodityByBaseBaseNames;    // DAT_0066daa4
extern std::map<unsigned, std::wstring> g_CommodityByBaseSystemNames;  // DAT_0066da90

// FUN_004a2310 (cdecl) -- false for ids 0 and for the ten base-name ids 0x3fc27, 0x3fc2e,
// 0x3fc28, 0xeb41, 0xeb3f, 0x300ea, 0x30052, 0x3009c, 0x3009d, 0x300bf; true otherwise.
bool IsCommodityByBaseListedName(int ids);

// FUN_0046f6d0 (cdecl) -- empty the three tables, then one row for every base whose space
// object the player knows (visit flag 4), with the price of ArchId's good there.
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

// FUN_00470040 (cdecl) -- bubble-sort the rows by Column: 1 price (high first) then base
// name, 2 base name, 3 system name then price then base name, 4 base-sells first then price;
// any other value leaves the rows as they are.
void SortCommodityByBaseRows(int column);

// FUN_004704d0 (cdecl) -- the info card's trade report for ArchId: rebuild the rows, sort
// them by price, and append one "\n<price> <base>, <system>[ sells][ best]" line per row.
void AppendCommodityTradeReport(RenderDisplayList* card, unsigned archID);

// One visible line of the window: four TextControls ("m_ItemName" style), 0x10 bytes.
struct CommodityByBaseRowControls
{
    CWinControl* price;   // +0x0 "CommodityByBasePrice%d"
    CWinControl* buySell; // +0x4 "CommodityByBuySellPrice%d"
    CWinControl* base;    // +0x8 "CommodityByBaseBase%d"
    CWinControl* system;  // +0xc "CommodityByBaseSystem%d"
};

// Retail NN_CommodityByBase (RTTI .?AVNN_CommodityByBase@@ : WinControl, Event::Handler).
//
// WINFACTORY<NN_CommodityByBase> DAT_0066dacc: static init LAB_0046ed70, Create FUN_00470790
// (operator_new(0x424)).
//
// vftable 0x005d027c (45 slots), scalar deleting dtor FUN_00470850. IDataViewOwner face +0x7c
// vftable 0x005d026c; Event::Handler face +0x32c vftable 0x005d0264.
class CNNCommodityByBase : public CWinControl, public CEventHandler
{
public:
    // Inlined into FUN_00470790; no member is written before Create.
    CNNCommodityByBase();
    // FUN_00470870 -- only the base destructors.
    ~CNNCommodityByBase() override;

    // slot 9 FUN_0046ef80 (RET 8) -- build the table for the archetype in Data.
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 LAB_0046fd20 -- close when the window may not stand, else update the children
    // and colour the column titles and the rows under the mouse.
    void Update() override;
    // slot 42 LAB_0046f550 (RET 0xc) -- the scroll bar (0x3e) and the clicks (0x26 / 0x3e).
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Event::Handler face FUN_0046ffe0 (RET 4) -- event 0xf closes the window.
    bool OnEvent(unsigned msgID) override;

    // FUN_0046fa80 -- fill the 13 visible lines from m_FirstRow and set up the scroll bar.
    void RefreshRows();

    unsigned m_ArchID;                      // +0x330 Create's Data
    CWinControl* m_CloseButton;              // +0x334 "CommodityByBaseCloseButton"
    CWinControl* m_PriceTitle;               // +0x338 "CommodityByBasePriceTitle"   (column 1)
    CWinControl* m_BaseTitle;                // +0x33c "CommodityByBaseBaseTitle"    (column 2)
    CWinControl* m_SystemTitle;              // +0x340 "CommodityByBaseSystemTitle"  (column 3)
    CWinControl* m_BuySellTitle;             // +0x344 "CommodityByBaseBuySellTitle" (column 4)
    CUIScroll* m_Scroll;                     // +0x348 "CommodityByBaseScroll"
    int m_SortColumn;                       // +0x34c
    int m_FirstRow;                         // +0x350
    CommodityByBaseRowControls m_Rows[13]; // +0x354

private:
    // The close sequence of the close button, a row click, Update and OnEvent: every child tree
    // (FUN_0043d2a0), slot 10 Destroy, then the scalar deleting destructor.
    void Close();

    CNNCommodityByBase(CNNCommodityByBase const&) = delete;
    CNNCommodityByBase& operator=(CNNCommodityByBase const&) = delete;
};

static_assert(sizeof(CNNCommodityByBase) == 0x424,
              "retail NN_CommodityByBase is 0x424 bytes (operator_new 0x004707a8)");
static_assert(offsetof(CNNCommodityByBase, m_ArchID) == 0x330, "NN_CommodityByBase +0x330");
static_assert(offsetof(CNNCommodityByBase, m_Scroll) == 0x348, "NN_CommodityByBase +0x348");
static_assert(offsetof(CNNCommodityByBase, m_Rows) == 0x354, "NN_CommodityByBase +0x354");
