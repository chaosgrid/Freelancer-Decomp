// The NeuroNet inventory window: the player's ship in a ShipViewControl, the five-row item list
// (name, view, price, quantity, button, mesh, "good deal" flag, damage, equip toggle, mission
// text), the filter buttons, the info card and the jettison button.
//
// CNNDealer (nn_dealer.h) and CNNScanner (nn_scanner.h) derive from it.
//
// Retail: freelancer.exe, class NN_Inventory.

#pragma once

// WINFACTORY<NN_Inventory> "NN_Inventory": static init FUN_00485670 (WinFactory head) with
// vftable 0x005d1d20; Create FUN_004856e0 (operator_new(0x974), the ctor inlined, then slot 9).
//
// vftable 0x005d0eec (47 slots) -- WinControl's 45 with these overrides:
//    0 FUN_0047fd30 scalar deleting dtor (dtor FUN_00477da0)
//    5 FUN_0047fbb0 SetPosition     9 FUN_0047b3e0 Create       11 FUN_0047b310 Update
//   13 FUN_00479700 Draw           23 FUN_0047ade0 ProcessMessage       42 FUN_00479d10 SetProperty
// and two slots of its own:
//   45 (+0xb4) FUN_00478100 -- builds the window's controls (called by BindControls on the
//      first Update after Create); NN_Dealer overrides it with FUN_00480d10
//   46 (+0xb8) FUN_0044fd00 -- returns false; NN_Scanner overrides it with FUN_004b6c50
//      (true). Read at 0x0047f6bf.
// IDataViewOwner face +0x7c vftable 0x005d0ee0 (LAB_0053aaa0 / FUN_0053e4a0, as WinControl).
//
// Retail layout (size 0x974). The port keeps the members in retail order; the std::list
// members are modern containers, so offsets past +0x3a8 no longer match retail and only the
// WinControl base is asserted. The comments give retail offsets.

#include "Interface/wincontrol_base.h"

#include "common_goods.h"

#include <stddef.h>
#include <stdint.h>

class CShipViewControl;
class CNNDealer;
class CRichTextWin;

// The inventory filter (NN_Inventory +0x32c, NNItemFilterMode FUN_0047e460): one per filter
// button (FUN_0047e590 highlights the button of the current one), and 5 for an item none shows.
enum NNItemFilter
{
    NN_FILTER_WEAPONS = 0,   // "Weapons" filter button
    NN_FILTER_AMMO = 1,
    NN_FILTER_EQUIPMENT = 2,
    NN_FILTER_CARGO_BAY = 3,
    NN_FILTER_COMMODITY = 4,
    NN_FILTER_NONE = 5,
};

// The member at NN_Inventory+0x330 (ctor FUN_004c6140, dtor FUN_004c6200). No vftable and no
// RTTI; its methods sit at 0x004c6140..0x004c6f70. It pairs the ShipViewControl that shows the
// ship with the ship archetype and the loadout being shown (the player's, copied in by
// FUN_004c62b0), and the five ship-view labels BindControls looks up.
//
// Retail layout (0x2c):
//   +0x00 ShipViewControl* ("ShipView_Control")
//   +0x04 "ShipView_Name"  +0x08 "ShipView_DamageBar"  +0x0c "Shipview_Frame"
//   +0x10 "ShipView_Toggle"  +0x14 "ShipView_Info"      (all WinControl*)
//   +0x18 ship archetype id
//   +0x1c EquipDescList (VC6 std::list<EquipDesc>: allocator byte, head, size)
//   +0x28 byte -- FUN_004c62b0's second argument
struct InventoryShipModel
{
    // FUN_004c6140
    InventoryShipModel();
    // FUN_004c6200 (the list clear + node free; the byte and the view are left alone)
    ~InventoryShipModel();

    // FUN_004c6250 -- empty the loadout, +0x28 = 0, and clear the view's selection.
    void Clear();
    // FUN_004c62b0 (RET 8) -- show the ship ShipArchId with Source's loadout: reset the view,
    // store m_DPConnect, load the hull and Source into the view, rebuild the loadout sorted, stamp
    // each good's owner, refresh the name label and the damage bar.
    void LoadShip(EquipDescList const* source, unsigned char newDPConnect);
    // FUN_004c63e0 (RET 8) -- the ship's hold size and the space the loadout occupies.
    void GetCargoCapacityAndUsed(float* outCapacity, float* outUsed) const;
    // FUN_004c6430 (RET 8) -- take Count (0: all) of the loadout item Desc points at; false
    // when Desc is not an item of the loadout.
    bool RemoveItem(EquipDesc const* desc, int count);
    // FUN_004c64b0 (RET 0xc) -- add Count (0: Desc's) of Desc to the loadout, unequipped.
    bool AddItem(EquipDesc* desc, int count, bool playSound);
    // FUN_004c6530 (RET 0x10) -- mount Count (0: Desc's) of Desc on Hardpoint (the cargo bay or
    // one of the ship's hardpoints); false when it does not fit or the hardpoint is unknown.
    bool MountItem(EquipDesc* desc, CacheString const* hardpoint, int count, bool playSound);
    // FUN_004c6860 (RET 4, this unused) -- the UI sound of an equipment class.
    static void PlayMountSound(unsigned archID);
    // FUN_004c6910 (RET 8) -- move the loadout item Desc to the hardpoint named Hardpoint.
    void SetItemHardpoint(EquipDesc* desc, char const* hardpoint);
    // FUN_004c6a50 (RET 0xc) -- point the view at Item (null clears it). An internal item is
    // shown by its hardpoint class when Mode is 0 or 2, otherwise by good; a mounted one by its
    // archetype and the instance on its hardpoint. bFlag goes to the view's select calls.
    bool ShowItem(EquipDesc const* item, bool flag, int mode);
    // FUN_004c6b80 (RET 4) -- replace the loadout with Source's items in display order.
    void SortFrom(EquipDescList const* source);
    // FUN_004c6e70 -- hand the loadout to the view again.
    void RefreshView();
    CShipViewControl* m_ShipView;  // +0x00
    CWinControl* m_NameText;       // +0x04
    CWinControl* m_DamageBar;      // +0x08
    CWinControl* m_Frame;          // +0x0c
    CWinControl* m_Toggle;         // +0x10
    CWinControl* m_InfoText;       // +0x14
    unsigned m_ShipArchID;        // +0x18
    EquipDescList m_Loadout;      // +0x1c
    unsigned char m_DPConnect;   // +0x28 -- LoadShip's flag for the view's LoadShip

private:
    InventoryShipModel(InventoryShipModel const&) = delete;
    InventoryShipModel& operator=(InventoryShipModel const&) = delete;
};

// Result callback at +0x500 (cdecl): called by ProcessMessage 0xef02 with (byte +0x4e5, +0x504).
typedef void (*NNInventoryResultFn)(unsigned char result, void* arg);

// Number of item rows the window shows at once (every per-row array below is [5]).
enum
{
    NN_INVENTORY_ROWS = 5
};

// The property ids the inventory windows add (CNNInventory FUN_00479d10 passes them to its
// CNNDealer; CNNScanner adds the last).
enum NNInventoryProperty
{
    INV_PROP_SHOW_SHIP_PACKAGE = 0x13,   // A = the ship package id
    INV_PROP_SET_TRADE_MODE = 0x47,      // A = an NNTradeMode
    INV_PROP_OPEN = 0x48,              // A, B = the result callback's argument and function
    INV_SCANNER_PROP_SET_CARGO = 0x49,      // CNNScanner: A -> the scanned EquipDescList, B = ship arch id
};

class CNNInventory : public CWinControl
{
public:
    // FUN_00477cf0
    CNNInventory();
    // FUN_00477da0
    ~CNNInventory() override;

    // --- Win3D / WinControl overrides ---
    // slot 5 FUN_0047fbb0
    void SetPosition(Vector const* newPosition) override;
    // slot 9 FUN_0047b3e0
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 FUN_0047b310
    void Update() override;
    // slot 13 FUN_00479700
    void Draw() override;
    // slot 23 FUN_0047ade0 -- 0xef02 closes the window, 0xef01 shows it
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // slot 42 FUN_00479d10
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // --- NN_Inventory's own slots ---
    // slot 45 (+0xb4) FUN_00478100 -- build the controls
    virtual void CreateControls();
    // slot 46 (+0xb8) FUN_0044fd00 -- false
    virtual bool IsScanner();

    // FUN_00477ee0 -- the field reset every ctor runs (NN_Dealer's twice).
    void ResetFields();
    // FUN_0047ad20 -- close the window: hide the partner dealer (trade mode 0), show the
    // player's loadout again, run the result callback once, then unlink, delete the subtree,
    // Destroy and delete this. ProcessMessage 0xef02 runs the same body (inlined in retail); NN_Scanner
    // calls it at 0x004b719a / 0x004b71ef.
    void Close();
    // FUN_0047b410 -- first Update after Create: slot 45, then look every control up by name.
    void BindControls();
    // FUN_004795f0 (RET 4) -- show (bShow) or hide the eight +0x91c..+0x938 controls and hide
    // (bShow) or show the info card pair +0x4bc / +0x944.
    void ShowQuantityControls(bool show);
    // Port-only helper for the sequence retail inlines after list changes: no selection, the
    // ship view cleared, the quantity controls hidden, the dealer's +0x4e8 / +0x4ec = 0.
    void ClearSelection();
    // FUN_0047e590 -- check the filter button of the current mode.
    void UpdateFilterButtons();
    // FUN_0047f240 (RET 8) -- switch the list filter: 0 weapons, 1 ammo, 2 equipment,
    // 3 cargo bay, 4 commodity.
    void SetMode(int newMode, bool propagate);
    // FUN_0047d2f0 -- rebuild the item rows from List.
    void RefreshItemList(EquipDescList const* list, int arg2, unsigned char resync);
    // FUN_0047af30 -- after a ship purchase: load the player's list into the dealer's model,
    // then move each of its items (most valuable first) onto this window's ship, as many as
    // fit; clear both windows' selection.
    void TransferEquipmentFromDealer();
    // FUN_0047e920 -- ship dealer: move the dealer's selected item (the dealer's +0x988 of it)
    // onto this window's ship model -- on the hardpoint the ship view offers, else the cargo
    // bay -- and remove it from the dealer's model when it fitted; both selections reset.
    void TakeDealerSelection();
    // FUN_0047eab0 (RET 4) -- buy Count of the dealer's selected market good (with its ammo
    // package), then remember the good (+0x3bc) and flag the list for refresh.
    void BuyFromDealer(int count);
    // FUN_0047eea0 (RET 4) -- sell Count of the selected item to the base market, then the
    // NavBar refresh FUN_004427e0(0).
    void SellSelected(int count);
    // FUN_0047f040 (RET 4) -- the market price of GoodId plus, for a gun with an ammo package
    // (GoodInfo +0xb8 / +0xbc), the price of the ammo that would come with it; 0 without a
    // market at the current base.
    int GetMarketPackagePrice(unsigned goodID);
    // FUN_0047fb40 (RET 4) -- whether the ship model holds an equipped item of ArchId's class.
    bool HasEquippedOfClass(unsigned archID) const;
    // FUN_0047e790 -- the loadout item the selected row (+0x3a4) shows, cached in +0x4f4; null
    // when nothing is selected. Own window: the ship view's hardpoint rows of the current mode
    // first, then the unmounted items of the mode; a dealer in trade mode 2 counts every mode.
    EquipDesc* GetSelectedItem();
    // FUN_0047e0e0 (RET 8) -- select row Row of the page (-1: rewind the list to its top and
    // select nothing), point the ship view at the row's item and reset the partner window's
    // selection. The second argument is never read (every caller pushes 1).
    void SelectRow(int row, int unused);
    // FUN_0047e270 (RET 4) -- select the list row whose item sits on hardpoint Name, switching
    // to the filter mode of that hardpoint's type first; the previous selection is restored
    // when no row matches.
    void SelectHardpoint(char const* name);
    // FUN_0047e650 -- the jettison button: drop the selected unmounted item at once when it is a
    // single one, otherwise open the quantity controls.
    void JettisonSelected();
    // FUN_0047f720 (RET 8) -- an equip toggle clicked on Item. State is the toggle's state
    // (slot 42 0x2f): for items on hardpoints (weapons / equipment) nonzero moves the item into
    // the cargo bay, zero mounts it on a free hardpoint; for the rest nonzero unequips it and
    // zero equips it, unequipping every other item of its class.
    void ToggleEquip(EquipDesc* item, int state);
    // FUN_0047e440 (RET 4, this unused) -- NNItemFilterMode of Desc's archetype, 5 for no Desc.
    static int GetItemFilterMode(EquipDesc const* desc);
    // FUN_0047e9e0 -- empty the info card: this window's +0x4bc (only on a dealer), the partner
    // dealer's +0x4bc and the three dealer panes +0x398..+0x3a0 go back to the top and lose
    // their text; +0x4e8 here and on the partner dealer = 0.
    void ClearInfoCard();
    // FUN_0047ba90 (RET 8) -- show archetype ArchId in the info card: the name label (+0x4b8),
    // then a ship's three info texts in the dealer panes, or an item's info with its stat table
    // (two columns for weapons / ammo / shields / thrusters etc.) or trade text. ArchId 0 shows
    // the plain text Ids instead (0: nothing). Nothing happens while the quantity controls show.
    void ShowInfoCard(unsigned archID, unsigned ids);
    // FUN_0047f3e0 (RET 4) -- show or hide each row's controls for a list of Count entries (the
    // price / good-deal columns only on a dealer that trades them), and the trade-route pair.
    void UpdateRowVisibility(int count);
    // FUN_0047c740 (RET 0x34) -- list entry *Counter of RefreshItemList: skipped (false, no
    // count) when FilterMode is neither the window's mode nor -1; otherwise, when the entry
    // falls on the page, fill that row's name / quantity / price / mission / damage / toggle /
    // good-deal / view / mesh / colours (and the dealer's transfer panel for the selected
    // entry), then ++*Counter and return whether the entry is the selected one. EmptyIds is the
    // caption of an empty hardpoint row (ArchId 0); HpClass is never read.
    bool FillItemRow(int* counter, unsigned archID, int filterMode, int count, int price,
                     int health, unsigned char showToggle, unsigned char equipped,
                     unsigned char mission, unsigned char usable, int emptyIDs, int hpClass,
                     unsigned char alwaysShowCount);

    // --- retail members, in order (retail offsets) ---
    int m_Mode;                         // +0x32c -- the NNItemFilter shown (Draw, 0x0047f6a4)
    InventoryShipModel m_Ship;         // +0x330
    unsigned char m_DealerMode;        // +0x35c -- NN_Dealer's ctor sets 1
    unsigned char Pad35d[3];
    CNNDealer* m_Dealer;                 // +0x360 -- the dealer window this inventory sits next to
    // +0x364..+0x37c: the dealer's "transfer item" panel -- NN_Dealer's slot 45 FUN_00480d10
    // builds them; SetProperty 0x48 copies the dealer's pointers into the partner inventory;
    // FUN_0047c740 fills them for the selected row when +0x36c..+0x37c are all set.
    CWinControl* m_TransferItemButton;   // +0x364 "m_TransferItemButton"
    CWinControl* m_TransferItemView;     // +0x368 "m_TransferItemView"
    CWinControl* m_TransferItemMesh;     // +0x36c "m_TransferItemMesh"
    CWinControl* m_TransferItemName;     // +0x370 "m_TransferItemName"
    CWinControl* m_TransferItemDamage;   // +0x374 "m_TransferItemDamage" (cargo bar)
    CWinControl* m_TransferItemPrice;    // +0x378 "m_TransferItemPrice"
    CWinControl* m_TransferItemGoodDeal; // +0x37c "m_TransferItemGoodDeal"
    CWinControl* m_TransferPriceText;    // +0x380 "m_TransferPriceText" -- NN_Dealer's slot 45 stores
                                      // it on the dealer (0x00481cc0); not written by the ctor
    CWinControl* m_PlayerTitle;          // +0x384 "m_PlayerTitle"
    int m_TransferItemUnitPrice;                     // +0x388
    int m_TransferItemMaxCount;                     // +0x38c
    unsigned m_TransferItemArchID;                // +0x390 -- an archetype id (Draw 0x00479871)
    CacheString m_PendingMountHardpoint;             // +0x394
    // +0x398..+0x3a0: the dealer's three-pane info card -- NN_Dealer's slot 45 creates them
    // hidden (FUN_005a10e0); NN_Dealer's Update copies them into the partner inventory
    // (0x0047ff1c).
    CRichTextWin* m_InfoCardFacts;       // +0x398 "InfoCard_Facts"
    CRichTextWin* m_InfoCardStats;       // +0x39c "InfoCard_Stats"
    CRichTextWin* m_InfoCardValues;      // +0x3a0 "InfoCard_Values"
    int m_SelectedIndex;                // +0x3a4 -- -1 = none
    EquipDescList m_SavedLoadout;       // +0x3a8 -- EquipDescList (VC6 list: +0x3ac head, +0x3b0
                                      // size); SetProperty 0x0047a697 assigns the player's list
    CWinControl* m_PlayerCash;           // +0x3b4 "m_PlayerCash"
    unsigned char m_TradePending;           // +0x3b8
    unsigned char m_CheckHardpointAfterBuy;           // +0x3b9
    unsigned char Pad3ba[2];
    unsigned m_PendingBuyGoodID;                // +0x3bc -- a good id (written by FUN_0047eab0 0x0047ee67,
                                      // not by the ctor); RefreshItemList reads it after +0x3b9
    unsigned char m_CheckStockAfterBuy;           // +0x3c0
    unsigned char m_DeselectBoughtGoodIfEmpty;           // +0x3c1
    unsigned char Pad3c2[2];
    int m_FirstRow;                     // +0x3c4 -- list index shown in row 0
    int m_LastRowCount;                     // +0x3c8 -- -1
    int m_HoverIndex;                   // +0x3cc -- -1 = none
    CWinControl* m_InventoryScroll;      // +0x3d0 "Inventory_Scroll"
    CWinControl* m_FilterWeapons;        // +0x3d4 "Filter_Weapons"
    CWinControl* m_FilterCargoBay;       // +0x3d8 "Filter_CargoBay"
    CWinControl* m_FilterEquipment;      // +0x3dc "Filter_Equipment"
    CWinControl* m_FilterCommodity;      // +0x3e0 "Filter_Commodity"
    CWinControl* m_FilterAmmo;           // +0x3e4 "Filter_Ammo"
    CWinControl* m_ItemName[NN_INVENTORY_ROWS];      // +0x3e8 "ItemName0%d"
    CWinControl* m_ItemView[NN_INVENTORY_ROWS];      // +0x3fc "ItemView0%d"
    CWinControl* m_ItemPrice[NN_INVENTORY_ROWS];     // +0x410 "ItemPrice0%d"
    CWinControl* m_ItemQuantity[NN_INVENTORY_ROWS];  // +0x424 "ItemQuantity0%d"
    CWinControl* m_ItemButton[NN_INVENTORY_ROWS];    // +0x438 "m_ItemButton%d"
    CWinControl* m_ItemMesh[NN_INVENTORY_ROWS];      // +0x44c "m_ItemMesh%d"
    CWinControl* m_ItemGoodDeal[NN_INVENTORY_ROWS];  // +0x460 "ItemGoodDeal0%d"
    CWinControl* m_ItemDamage[NN_INVENTORY_ROWS];    // +0x474 "m_ItemDamage%d"
    CWinControl* m_EquipToggle[NN_INVENTORY_ROWS];   // +0x488 "m_EquipToggle%d"
    CWinControl* m_CargoMissionText[NN_INVENTORY_ROWS]; // +0x49c "m_CargoMissionText%d" (slot 45 stores it)
    CWinControl* m_JettisonButton;       // +0x4b0 "m_JettisonButton"
    CWinControl* m_InfoCardBackground;   // +0x4b4 "InfoCard_Background"
    CWinControl* m_InfoCardName;         // +0x4b8 "InfoCard_Name"
    CRichTextWin* m_InfoCardInfo;        // +0x4bc "InfoCard_Info"
    CWinControl* m_InfoCardClose;        // +0x4c0 "InfoCard_Close"
    CWinControl* m_InfoCardView;         // +0x4c4 "InfoCard_View"
    CWinControl* m_InfoCardScroll;       // +0x4c8 "InfoCard_Scroll"
    CWinControl* m_EmptyCargoBar;             // +0x4cc "Empty_Cargobar" -- Draw's bar controls (+0x84 instance)
    CWinControl* m_FullCargoBar;             // +0x4d0 "Full_Cargobar"
    CWinControl* m_SelectedCargoBar;             // +0x4d4 "SelectedCargobar"
    CWinControl* m_CloseButton;          // +0x4d8 "Inventory_Close" (slot 45)
    CWinControl* m_CargoLabel;           // +0x4dc "m_CargoLabel" (slot 45 stores it)
    unsigned char m_ShowShipInfoCard;           // +0x4e0
    unsigned char m_Field4e1;           // +0x4e1 -- vestigial: only zeroed (ResetFields, ShowInfoCard); RefreshItemList
                                      // hands it to the empty 0x0053e4a0
    unsigned char m_Field4e2;           // +0x4e2 -- vestigial: only zeroed (ResetFields, dealer refreshes); passed to the
                                      // empty 0x0053e4a0
    unsigned char m_JettisonLocked;    // +0x4e3 -- jettison refused while set; cleared by ResetFields and Close, never
                                      // set to 1 in retail
    unsigned char m_Field4e4;           // +0x4e4 -- vestigial: ResetFields 0; SetProperty 0x48 (open) sets 1 when a
                                      // dealer is attached; never read
    unsigned char m_NoTransaction;     // +0x4e5 -- 1 on open (0x48), 0 after a buy or sale; the
                                      // result callback's first argument
    unsigned char m_SelectedSellable;           // +0x4e6
    unsigned char m_NeedBind;          // +0x4e7 -- Create sets it; BindControls clears it
    unsigned m_ShownInfoArchID;                // +0x4e8
    unsigned m_ShownInfoIDs;                // +0x4ec
    int m_Field4f0;                     // +0x4f0 -- vestigial (only zeroed in ResetFields)
    EquipDesc* m_SelectedItem;          // +0x4f4 -- GetSelectedItem's cache (FUN_0047e790)
    int m_Field4f8;                     // +0x4f8 -- unreferenced in retail (not even by the ctor)
    int m_Field4fc;                     // +0x4fc -- unreferenced in retail (not even by the ctor)
    NNInventoryResultFn m_ResultFn;    // +0x500
    void* m_ResultArg;                  // +0x504
    wchar_t m_ToolTipText[0xff];        // +0x508 -- SetProperty 0x4f swprintf target
    wchar_t m_ToolTipFormat[0xff];      // +0x706 -- IDS 0x49b
    int m_Field904;                     // +0x904 -- vestigial (only zeroed in ResetFields)
    int m_LastEquipRevision;                     // +0x908 -- -1
    int m_LastCollisionRevision;                     // +0x90c -- -1
    int m_HoveredCargoVolume;                     // +0x910
    float m_JettisonCooldown;                   // +0x914 -- counted down by Update
    int m_Field918;                     // +0x918 -- vestigial (only zeroed in ResetFields)
    CWinControl* m_QuantityControl[8];   // +0x91c..+0x938 -- ShowQuantityControls
    int m_JettisonQuantity;                     // +0x93c -- 1
    int m_JettisonMaxQuantity;                     // +0x940 -- 1 (slot 45: 100)
    CWinControl* m_InfoCardTitle;             // +0x944 "Infocard_Title" -- paired with m_InfoCardInfo in
                                      // ShowQuantityControls
    unsigned short m_FocusEquipID;          // +0x948 -- SUBOBJ_ID_NONE
    unsigned char Pad94a[2];
    EquipDesc m_EmptyAmmoStandIn;               // +0x94c
    CWinControl* m_TradeRouteText;       // +0x96c "m_TradeRouteText" (slot 45 stores it)
    CWinControl* m_TradeRouteButton;     // +0x970 "m_TradeRouteButton" (slot 45 stores it)

private:
    CNNInventory(CNNInventory const&) = delete;
    CNNInventory& operator=(CNNInventory const&) = delete;
};

static_assert(offsetof(CNNInventory, m_Mode) == 0x32c, "NN_Inventory members start at +0x32c");

// DAT_00671ce4 -- the filter mode the player's own inventory last used (SetMode / BindControls).
extern int g_NNInventoryLastMode;

// DAT_0067339c -- CreateID("insufficient_cargo_space") (static init LAB_004c6120).
extern unsigned g_NNInsufficientCargoSpaceID;

// DAT_00674a8c -- CreateID("ge_s_repair_01"), the nanobot archetype (static init LAB_004da100).
// DAT_00674a88 -- CreateID("ge_s_battery_01"), the shield battery (static init LAB_004da120).
// Both initializers sit in the HUD status file's range; the readers are the dealer / trade
// code and the HUD status bars.
extern unsigned g_NanobotArchID;
extern unsigned g_ShieldBatteryArchID;

// The NeuroNet voice line ids of the inventory and dealer windows (static initializers
// LAB_004778c0 .. LAB_00477980), for the voice queue FUN_00489e80 (NNVoiceEnqueue).
extern unsigned g_NNVoiceInsufficientCargoSpaceID; // DAT_00671c78 "insufficient_cargo_space"
extern unsigned g_NNVoiceNotEnoughMoneyID;         // DAT_00671c74 "not_enough_money"
extern unsigned g_NNVoiceMountedID;                // DAT_00671c70 "mounted"
extern unsigned g_NNVoiceLoadedIntoCargoHoldID;    // DAT_00671c6c "loaded_into_cargo_hold"
extern unsigned g_NNVoiceNoPlaceToMountID;         // DAT_00671c68 "no_place_to_mount"
extern unsigned g_NNVoiceCargoJettisonedID;        // DAT_00671c64 "cargo_jettisoned"
extern unsigned g_NNVoiceShipPurchaseCompleteID;   // DAT_00671c60 "ship_purchase_complete"

// --- The player's loadout requests at 0x004c4xxx ------------------------------------------
// Retail places them among the player-state accessors in player_state.cpp
// (FUN_004c43d0 / FUN_004c4f90 / FUN_004c4fa0 are there, next to the counters they touch).

// FUN_004c4810 (cdecl) -- the player is docked: (DAT_00673358 & 0x3fffffff) != 0.
bool IsPlayerDockedRetail();
// FUN_004c4040 (cdecl) -- g_Server->ReqEquipment(*List, DAT_00673344).
void ReqPlayerEquipmentRetail(EquipDescList const* list);
// FUN_004c4540 (cdecl) -- g_Server->ReqModifyItem with the same arguments, then
// ModifyPlayerEquipRetail (FUN_004c43d0), whose result it returns.
bool ReqModifyPlayerEquipRetail(unsigned short id, CacheString const* hardpoint, int count,
                                float health, unsigned char equipped);
// FUN_004c3df0 (cdecl) -- g_Server->ReqShipArch(ArchId, DAT_00673344) (slot 25, +0x64).
void ReqPlayerShipArchRetail(unsigned archID);
// FUN_004c4f50 (cdecl) -- g_Server->ReqHullStatus(Health, DAT_00673344) (slot 26, +0x68).
void ReqPlayerHullStatusRetail(float health);
// FUN_004c3f10 (cdecl) -- g_Server->ReqCollisionGroups(*Groups, DAT_00673344) (slot 27, +0x6c).
void ReqPlayerCollisionGroupsRetail(std::list<CollisionGroupDesc> const* groups);
// FUN_004c4cc0 (cdecl) -- g_Server->ReqSetCash(Cash, DAT_00673344) (slot 33, +0x84).
void ReqPlayerCashRetail(int cash);
// FUN_004c4d50 (cdecl) -- g_Server->ReqChangeCash(-Amount, DAT_00673344) (slot 34, +0x88).
// Callers: NN_Repair 0x004b413b, the dealer purchase 0x0047ecd8 (BuyFromDealer).
void ReqPlayerSpendCashRetail(int amount);
// FUN_004c4d30 (cdecl) -- g_Server->ReqChangeCash(Amount, DAT_00673344) (slot 34, +0x88).
// Caller: the sale 0x0047efc4 (SellSelected).
void ReqPlayerGainCashRetail(int amount);
// FUN_004c41d0 (cdecl) -- g_Server->ReqAddItem(ArchId, Hardpoint->Value, 1, Health, true,
// DAT_00673344) (slot 30, +0x78): one item mounted on Hardpoint.
void ReqAddPlayerItemOnHardpointRetail(unsigned archID, CacheString const* hardpoint, float health);
// FUN_004c4200 (cdecl) -- ReqAddItem(ArchId, EquipDesc::CARGO_BAY_HP_NAME, 1, Health, true,
// DAT_00673344): one item into the cargo bay, mounted.
void ReqAddPlayerMountedCargoRetail(unsigned archID, float health);
// FUN_004c4230 (cdecl) -- ReqAddItem(ArchId, EquipDesc::CARGO_BAY_HP_NAME, Count, Health, false,
// DAT_00673344): Count into the cargo bay, not mounted.
void ReqAddPlayerCargoRetail(unsigned archID, int count, float health);
// FUN_004c4260 (cdecl) -- g_Server->ReqRemoveItem(Id, Count, DAT_00673344) (slot 31, +0x7c), then
// the local removal FUN_004c4320 (inlined in retail; RemovePlayerEquipRetail here).
bool ReqRemovePlayerEquipRetail(unsigned short id, int count);

// FUN_004c6f70 (cdecl) -- what the base market pays for the items of List (only those whose
// owner +0x24 is Owner, when Owner is set); 0 when the player is not docked or the base has
// no market. Saved is the loadout that decides the used-goods discount.
int NNLoadoutResaleValue(EquipDescList const* list, InventoryShipModel const* owner,
                         EquipDescList* saved);
// FUN_004c6e90 (cdecl) -- what the base market pays for ShipArchId's hull: ftol(price); with
// bApplyCondition, ftol(ftol(price * mean collision-group health * hull scale) * 0.8). 0 when
// there is no ship, the player is not docked or the ship has no good.
int NNShipResaleValue(unsigned shipArchID, bool applyCondition);

// FUN_0047e460 (cdecl) -- the inventory filter (NNItemFilter) an equipment archetype belongs to.
int NNItemFilterMode(unsigned archID);

// FUN_00482d80 (cdecl) -- whether List holds a gun / mine dropper / countermeasure dropper
// whose projectile archetype is AmmoArchId.
bool NNListHasLauncherFor(EquipDescList const* list, unsigned ammoArchID);

// NN_Dealer's TradeMode (+0x978), NNInventoryOpenDealer's first argument: what the dealer
// trades, from its callers (NavBar 0x0044107a commodity, 0x00441235 equipment, FUN_00477bf0 ship).
enum NNTradeMode : int
{
    TRADE_MODE_NONE = 0,       // the dealer window closed (ProcessMessage WIN_MSG_HIDE)
    TRADE_MODE_COMMODITY = 1,
    TRADE_MODE_SHIP = 2,
    TRADE_MODE_EQUIPMENT = 3,
};

// FUN_00477ab0 (cdecl) -- open the dealer: nothing while an NN_Dealer window exists; else the
// NN_Inventory window (made under NN_MainButton panel 0x66's button when missing or flagged 4)
// and an NN_Dealer beside it, then the inventory's slot 42 with 0x47 (TradeMode), 0x48
// (ResultArg, ResultFn) and 0x13 (ShipPackage). Callers: NavBar 0x0044107a (1, commodity) /
// 0x00441235 (3, equipment) and FUN_00477bf0 (2, ship).
void NNInventoryOpenDealer(int tradeMode, NNInventoryResultFn resultFn, void* resultArg,
                           unsigned shipPackage);

// FUN_00477bf0 (cdecl) -- open the ship dealer on the Index-th ship package the current base's
// market sells (market category 3; the first one when Index is out of range; nothing when the
// market sells none). Caller: NavBarOpenDealer FUN_004421a0 (0x004421f0).
void NNInventoryOpenShipDealer(int index, NNInventoryResultFn resultFn, void* resultArg);
