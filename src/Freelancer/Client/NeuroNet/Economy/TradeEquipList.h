// The item lists of the multiplayer trade window: CTradeEquipListLine (one row with icon, name,
// count and health bar) and CTradeEquipList (a scrolled set of rows over an EquipDescList).
//
// CNNTrade builds three lists and drives them.
//
// Retail: freelancer.exe, classes CTradeEquipListLine and CTradeEquipList (NN_Trade).

#pragma once

#include "Interface/WinControl.h"

#include "Common/Archetype.h"
#include "Common/EquipDesc.h"

#include <stddef.h>
#include <vector>

class CTradeEquipList;
class CCargoBarControl;
class CNNButtonControl;

// The "%s-%06d" widget-name buffer and the counter that makes each name unique. Shared by
// CTradeEquipListLine::Init, the CTradeEquipList constructor ("ScrollBar") and CNNTrade::Create.
extern char g_TradeWidgetName[0x400];
extern int g_TradeWidgetNameCounter;

// sprintf(g_TradeWidgetName, "%s-%06d", base, g_TradeWidgetNameCounter++), which names every
// widget of the trade window.
void FormatTradeWidgetName(char const* base);

// The icon mesh, its material library and the two resource ids of an
// item. Both strings are cleared first. With a good (GoodList::FindByArchetype):
//   mesh = ItemIcon when it is set and shopArchetype is false, and then the material string is
//   left cleared; otherwise mesh = ShopArchetype and material = MaterialLibrary, or when that is
//   null the first material path of the equipment's client companion; ids = the good's
//   IDsName / IDsInfo.
// Without a good: the equipment archetype's DAArchetype, the companion's first material path
// and the archetype's ids -- or nothing at all (not even the ids) when there is no archetype.
// Callers: CTradeEquipListLine::SetItem (shopArchetype false) and CNNTrade.
void GetTradeItemVisuals(EquipDesc const* item, CacheString* outMesh, CacheString* outMaterial,
                         int* outIDsName, int* outIDsInfo, bool shopArchetype);

// One row: an item-view frame with its icon mesh, an info frame, an optional "?" info-card
// button, the item's name and count texts and a health bar. The widgets belong to the parent's
// window tree and are not destroyed with the row.
class CTradeEquipListLine
{
public:
    explicit CTradeEquipListLine(CTradeEquipList* newOwner);
    // Does nothing.
    virtual ~CTradeEquipListLine();

    // Build the row's widgets under parent around position.
    void Init(CWinControl* parent, Vector const* position);
    // Hide every widget; the info card when it exists.
    void Hide();
    // Show and enable the frame and icon, show the other widgets, hide the card.
    void Show();
    // Bits 2 and 3 of both frames' button option bits = on.
    void SetHighlight(unsigned char on);
    // Show Item in this row (a null archetype is the credits entry).
    void SetItem(EquipDesc* newItem);

    bool IsInUse() const { return InUse != 0; }

    CTradeEquipList* Owner;
    CNNButtonControl* IconFrame;   // "IconFrame" -- TRADE_item_view
    CNNButtonControl* InfoFrame;   // "InfoFrame" -- TRADE_plyr_item_info
    CNNButtonControl* InfoCard;    // "InfoCard" -- TRADE_question; null unless the owner has one
    CWinControl* IconMesh;         // "IconMesh" -- StaticControl
    CWinControl* ItemName;         // "ItemName" -- TextControl
    CWinControl* ItemCount;        // "ItemCount" -- TextControl
    CCargoBarControl* HealthBar;   // "CargoBar" -- CargoBarControl, factory-built, no Init
    EquipDesc* Item;
    unsigned char InUse;         // SetItem sets it, Refresh clears it; not set by the constructor

private:
    CTradeEquipListLine(CTradeEquipListLine const&) = delete;
    CTradeEquipListLine& operator=(CTradeEquipListLine const&) = delete;
};

// A fixed number of rows over an EquipDescList, scrolled by a scroll control. CNNTrade builds
// three of them and drives the scroll position, the selected item, the select mode and the
// cargo volume. Items is a std::list, so element addresses never move: the rows and CNNTrade's
// selection keep raw pointers into it across inserts of other items; only erasing the element
// itself invalidates such a pointer.
class CTradeEquipList
{
public:
    // rowsHP is the parent hardpoint of the first row; the others step
    // down by the info frame's height. The five scroll-bar hardpoints go to CreateScrollControl
    // as the back plate, the up (prev) and down (next) arrows and the thumb's two ends.
    CTradeEquipList(CWinControl* newParent, char const* rowsHP, char const* scrollBackHP,
                    char const* scrollUpHP, char const* scrollDownHP, char const* thumbTopHP,
                    char const* thumbBottomHP, int newVisibleRows, unsigned char newInfoCard,
                    unsigned char newHighlight);
    virtual ~CTradeEquipList();

    // The credits entry (the item with archetype 0) takes count; with
    // count 0 it is removed, with no entry one is added from CreditsTemplate. Returns count.
    int SetMoney(int count);
    // The list becomes the player's credits (when non-zero) and every item of
    // the player's EquipDescList that is neither mounted nor a mission item; the scroll range
    // follows.
    void Rebuild();
    // index < 0: every row from TopIndex on, unused
    // rows blanked; otherwise only the row showing list item index (when it is on screen).
    void Refresh(int index);

    bool HasInfoCard() const { return InfoCard != 0; }

    // The original has a dword here that nothing writes or reads.
    CWinControl* ScrollBar;       // "ScrollBar" -- ScrollControl owned by this list
    CWinControl* Parent;
    std::vector<CTradeEquipListLine*> Lines;
    EquipDescList Items;
    int TopIndex;                 // the first list item shown; CNNTrade sets it
    int VisibleRows;
    // The original has a dword here that nothing writes or reads.
    EquipDesc CreditsTemplate;    // the credits entry SetMoney adds (count = credits)
    EquipDesc* SelectedItem;      // CNNTrade's selection (it clears the item's selection byte)
    unsigned char InfoCard;      // rows get an InfoCard button
    unsigned char SelectMode;    // CNNTrade sets it; Refresh shows only frame/icon/bar
    unsigned char Highlight;     // SetHighlight value for every row outside select mode
    double CargoVolume;           // CNNTrade (GetCargoSpaceOccupied)

private:
    CTradeEquipList(CTradeEquipList const&) = delete;
    CTradeEquipList& operator=(CTradeEquipList const&) = delete;
};
