// The item lists of the multiplayer trade window: CTradeEquipListLine (one row with icon, name,
// count and health bar) and CTradeEquipList (a scrolled set of rows over an EquipDescList).
//
// NN_Trade builds three lists and drives them.
//
// Retail: freelancer.exe, classes CTradeEquipListLine and CTradeEquipList (NN_Trade).

#pragma once

// The lists belong to NN_Trade (0x004bfb60..).
//
// CTradeEquipListLine (RTTI .?AVCTradeEquipListLine@@, no base; operator_new(0x2c)) -- one row:
// an item-view frame with its icon mesh, an info frame, an optional "?" info-card button, the
// item's name and count texts and a health bar. vftable 0x005d6028 holds only the scalar
// deleting destructor LAB_004be7c0 (the widgets belong to the parent's Win3D tree and are not
// destroyed with the row). The constructor is inlined at every allocation site (two here, one
// in NN_Trade).
//
// CTradeEquipList (RTTI .?AVCTradeEquipList@@, no base; operator_new(0x68)) -- a fixed number
// of rows over an EquipDescList, scrolled by a ScrollControl. vftable 0x005d628c holds only the
// scalar deleting destructor FUN_004bf520. NN_Trade's Create builds three of them (+0x330 /
// +0x334 / +0x338) and drives everything else: the scroll value (+0x2c), the selected item
// +0x58, the select mode +0x5d and the cargo volume +0x60.
//
// Container note: +0x20 is an EquipDescList, a std::list<EquipDesc> as in retail, so element
// addresses never move. The rows (+0x24) and NN_Trade's selection (+0x58, NN_Trade +0x428) keep
// raw pointers into it across inserts of other items, exactly as retail does; only erasing the
// element itself invalidates such a pointer.

#include "Interface/WinControl.h"

#include "Common/Archetype.h"
#include "Common/EquipDesc.h"

#include <stddef.h>
#include <vector>

class CTradeEquipList;
class CCargoBarControl;
class CNNButtonControl;

// DAT_006724b8 -- the "%s-%06d" widget-name buffer (0x400 bytes) and DAT_006728b8, the counter
// that makes each name unique. Shared by CTradeEquipListLine::Init, the CTradeEquipList ctor
// ("m_ScrollBar") and NN_Trade's Create.
extern char g_TradeWidgetName[0x400];
extern int g_TradeWidgetNameCounter;

// The inlined sprintf(g_TradeWidgetName, "%s-%06d", Base, g_TradeWidgetNameCounter++) that
// names every widget of the trade window (s_%s-%06d_005d601c).
void FormatTradeWidgetName(char const* base);

// FUN_004be6c0 (cdecl) -- the icon mesh, its material library and the two resource ids of an
// item. Both strings are cleared first. With a good (GoodList::find_by_archetype):
//   mesh = item_icon (+0x78) when it is set and bShopArchetype is false, and then the material
//   string is left cleared; otherwise mesh = shop_archetype (+0x74) and material =
//   material_library (+0x7c), or when that is null the first material path of the equipment's
//   client companion; ids = the good's ids_name / ids_info (+0x88 / +0x8c).
// Without a good: the equipment archetype's DA archetype, the companion's first material path
// and the archetype's ids -- or nothing at all (not even the ids) when there is no archetype.
// Callers: CTradeEquipListLine::SetItem (bShopArchetype 0) and NN_Trade.
void GetTradeItemVisuals(EquipDesc const* item, CacheString* outMesh, CacheString* outMaterial,
                         int* outIDsName, int* outIDsInfo, bool shopArchetype);

class CTradeEquipListLine
{
public:
    explicit CTradeEquipListLine(CTradeEquipList* newOwner);
    // LAB_004be7c0 -- nothing beyond the vftable reset.
    virtual ~CTradeEquipListLine();

    // FUN_004be7e0 (RET 8) -- build the row's widgets under Parent around Position.
    void Init(CWinControl* parent, Vector const* position);
    // FUN_004bed40 -- SetProperty(1, 1, 0) (hide) on every widget; the info card when it exists.
    void Hide();
    // FUN_004bedc0 -- show and enable the frame and icon, show the other widgets, hide the card.
    void Show();
    // FUN_004bee70 (RET 4) -- bits 2 and 3 of +0x331 of both frames = bOn.
    void SetHighlight(unsigned char on);
    // FUN_004bef00 (RET 4) -- show Item in this row (a null archetype is the credits entry).
    void SetItem(EquipDesc* newItem);

    CTradeEquipList* GetOwner() const { return m_Owner; }
    CNNButtonControl* GetIconFrame() const { return m_IconFrame; }
    CNNButtonControl* GetInfoFrame() const { return m_InfoFrame; }
    CNNButtonControl* GetInfoCard() const { return m_InfoCard; }
    CWinControl* GetIconMesh() const { return m_IconMesh; }
    CWinControl* GetItemName() const { return m_ItemName; }
    CWinControl* GetItemCount() const { return m_ItemCount; }
    CCargoBarControl* GetHealthBar() const { return m_HealthBar; }
    EquipDesc* GetItem() const { return m_Item; }
    bool IsInUse() const { return m_InUse != 0; }
    void SetInUse(unsigned char inUse) { m_InUse = inUse; }

private:
    CTradeEquipList* m_Owner;       // +0x04
    CNNButtonControl* m_IconFrame;   // +0x08 "m_IconFrame" -- TRADE_item_view
    CNNButtonControl* m_InfoFrame;   // +0x0c "m_InfoFrame" -- TRADE_plyr_item_info
    CNNButtonControl* m_InfoCard;    // +0x10 "m_InfoCard" -- TRADE_question; null unless the owner has one
    CWinControl* m_IconMesh;         // +0x14 "IconMesh" -- StaticControl
    CWinControl* m_ItemName;         // +0x18 "m_ItemName" -- TextControl
    CWinControl* m_ItemCount;        // +0x1c "m_ItemCount" -- TextControl
    CCargoBarControl* m_HealthBar;   // +0x20 "CargoBar" -- CargoBarControl, factory-built, no Init
    EquipDesc* m_Item;              // +0x24
    unsigned char m_InUse;         // +0x28 SetItem sets it, Refresh clears it; not set by the ctor

private:
    CTradeEquipListLine(CTradeEquipListLine const&) = delete;
    CTradeEquipListLine& operator=(CTradeEquipListLine const&) = delete;
};

class CTradeEquipList
{
public:
    // FUN_004bf120 (RET 0x28). RowsHp is the parent hardpoint of the first row; the others step
    // down by the info frame's height. The five scroll-bar hardpoints go to CreateScrollControl
    // as the back plate, the up (prev) and down (next) arrows and the thumb's two ends.
    CTradeEquipList(CWinControl* newParent, char const* rowsHP, char const* scrollBackHP,
                    char const* scrollUpHP, char const* scrollDownHP, char const* thumbTopHP,
                    char const* thumbBottomHP, int newVisibleRows, unsigned char newInfoCard,
                    unsigned char newHighlight);
    // FUN_004bf540 (scalar deleting FUN_004bf520).
    virtual ~CTradeEquipList();

    // FUN_004bf620 (RET 4) -- the credits entry (the item with archetype 0) takes Count; with
    // Count 0 it is removed, with no entry one is added from m_CreditsTemplate. Returns Count.
    int SetMoney(int count);
    // FUN_004bf720 -- the list becomes the player's credits (when non-zero) and every item of
    // the player's EquipDescList that is neither mounted nor a mission item; the scroll range
    // follows.
    void Rebuild();
    // FUN_004bf850 (RET 4) -- Index < 0: every row from the scroll position (+0x2c) on, unused
    // rows blanked; otherwise only the row showing list item Index (when it is on screen).
    void Refresh(int index);

    CWinControl* GetScrollBar() const { return m_ScrollBar; }
    std::vector<CTradeEquipListLine*> const& GetLines() const { return m_Lines; }
    EquipDescList const& GetItems() const { return m_Items; }
    // NN_Trade adds, removes and moves offer items in the list in place.
    EquipDescList& GetMutableItems() { return m_Items; }
    int GetTopIndex() const { return m_TopIndex; }
    void SetTopIndex(int topIndex) { m_TopIndex = topIndex; }
    int GetVisibleRows() const { return m_VisibleRows; }
    EquipDesc const& GetCreditsTemplate() const { return m_CreditsTemplate; }
    EquipDesc* GetSelectedItem() const { return m_SelectedItem; }
    void SetSelectedItem(EquipDesc* selectedItem) { m_SelectedItem = selectedItem; }
    bool HasInfoCard() const { return m_InfoCard != 0; }
    unsigned char GetSelectMode() const { return m_SelectMode; }
    void SetSelectMode(unsigned char selectMode) { m_SelectMode = selectMode; }
    double GetCargoVolume() const { return m_CargoVolume; }
    void SetCargoVolume(double cargoVolume) { m_CargoVolume = cargoVolume; }

private:
    unsigned m_Field04;             // +0x04 -- not written by the ctor; no access in CTradeEquipList's code
                                  // (004bf120..004bfb5f)
    CWinControl* m_ScrollBar;        // +0x08 "m_ScrollBar" -- ScrollControl, its +0x2f0 = this
    CWinControl* m_Parent;           // +0x0c
    std::vector<CTradeEquipListLine*> m_Lines; // +0x10 VC6 vector (allocator byte + 3 pointers)
    EquipDescList m_Items;          // +0x20 std::list<EquipDesc> (see note above)
    int m_TopIndex;                 // +0x2c -- the first list item shown; NN_Trade sets it
    int m_VisibleRows;              // +0x30
    unsigned m_Field34;             // +0x34 -- not written by the ctor; no access in CTradeEquipList's code
                                  // (004bf120..004bfb5f)
    EquipDesc m_CreditsTemplate;    // +0x38 -- the credits entry SetMoney adds (count = credits)
    EquipDesc* m_SelectedItem;      // +0x58 -- NN_Trade's selection (it clears the byte at +0)
    unsigned char m_InfoCard;      // +0x5c -- rows get an m_InfoCard button
    unsigned char m_SelectMode;    // +0x5d -- NN_Trade sets it; Refresh shows only frame/icon/bar
    unsigned char m_Highlight;     // +0x5e -- SetHighlight value for every row outside select mode
    double m_CargoVolume;           // +0x60 -- NN_Trade (get_cargo_space_occupied)

private:
    CTradeEquipList(CTradeEquipList const&) = delete;
    CTradeEquipList& operator=(CTradeEquipList const&) = delete;
};
