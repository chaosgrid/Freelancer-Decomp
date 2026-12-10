// The NeuroNet inventory window: the player's ship in a ShipViewControl, the five-row item list
// (name, view, price, quantity, button, mesh, "good deal" flag, damage, equip toggle, mission
// text), the filter buttons, the info card and the jettison button.
//
// CNNDealer (NNDealer.h) and CNNScanner (NNScanner.h) derive from it.
//
// Retail: freelancer.exe, class NN_Inventory.

#pragma once

#include "Interface/WinControl.h"
#include "InventoryShipModel.h"

#include <stddef.h>
#include <stdint.h>

class CShipViewControl;
class CNNDealer;
class CRichTextWin;

// The inventory filter (CNNInventory::m_Mode, NNItemFilterMode): one per filter button
// (UpdateFilterButtons highlights the button of the current one), and NN_FILTER_NONE for an
// item none shows.
enum NNItemFilter
{
    NN_FILTER_WEAPONS = 0,   // "Weapons" filter button
    NN_FILTER_AMMO = 1,
    NN_FILTER_EQUIPMENT = 2,
    NN_FILTER_CARGO_BAY = 3,
    NN_FILTER_COMMODITY = 4,
    NN_FILTER_NONE = 5,
};

// The result callback (m_ResultFn): Close calls it with (m_NoTransaction, m_ResultArg).
typedef void (*NNInventoryResultFn)(unsigned char result, void* arg);

// Number of item rows the window shows at once (every per-row array below is [5]).
enum
{
    NN_INVENTORY_ROWS = 5
};

// The property ids the inventory windows add (CNNInventory::SetProperty passes them to its
// CNNDealer; CNNScanner adds the last).
enum NNInventoryProperty
{
    INV_PROP_SHOW_SHIP_PACKAGE = 0x13,   // A = the ship package id
    INV_PROP_SET_TRADE_MODE = 0x47,      // A = an NNTradeMode
    INV_PROP_OPEN = 0x48,              // A, B = the result callback's argument and function
    INV_SCANNER_PROP_SET_CARGO = 0x49,      // CNNScanner: A -> the scanned EquipDescList, B = ship arch id
    INV_SCANNER_PROP_SHOW = 0x4a,          // CNNScanner: show and activate
    INV_PROP_LOCATION_LEFT = 0x4b,         // the player left the location (LocationController)
};

class CNNInventory : public CWinControl
{
public:
    CNNInventory();
    ~CNNInventory() override;

    // --- Win3D / WinControl overrides ---
    void SetPosition(Vector const* newPosition) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    // WIN_MSG_HIDE closes the window, WIN_MSG_SHOW shows it
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // --- CNNInventory's own virtuals ---
    // Build the controls; CNNDealer overrides it.
    virtual void CreateControls();
    // False; CNNScanner overrides it to return true.
    virtual bool IsScanner();

    // The field reset every ctor runs (CNNDealer's twice).
    void ResetFields();
    // Close the window: hide the partner dealer (TRADE_MODE_NONE), show the player's loadout
    // again, run the result callback once, then unlink, delete the subtree, Destroy and delete
    // this. ProcessMessage WIN_MSG_HIDE runs the same body; CNNScanner calls it too.
    void Close();
    // First Update after Create: CreateControls, then look every control up by name.
    void BindControls();
    // Show (show) or hide the eight m_QuantityControl controls and hide (show) or show the
    // info card pair m_InfoCardInfo / m_InfoCardTitle.
    void ShowQuantityControls(bool show);
    // The steps several list changes share: no selection, the ship view cleared, the quantity
    // controls hidden, the dealer's m_ShownInfoArchID / m_ShownInfoIDs = 0.
    void ClearSelection();
    // Check the filter button of the current mode.
    void UpdateFilterButtons();
    // Switch the list filter (an NNItemFilter).
    void SetMode(int newMode, bool propagate);
    // Rebuild the item rows from list.
    void RefreshItemList(EquipDescList const* list, int arg2, unsigned char resync);
    // After a ship purchase: load the player's list into the dealer's model,
    // then move each of its items (most valuable first) onto this window's ship, as many as
    // fit; clear both windows' selection.
    void TransferEquipmentFromDealer();
    // Ship dealer: move the dealer's selected item (Dealer->Quantity of it) onto this window's
    // ship model -- on the hardpoint the ship view offers, else the cargo bay -- and remove it
    // from the dealer's model when it fitted; both selections reset.
    void TakeDealerSelection();
    // Buy count of the dealer's selected market good (with its ammo package), then remember
    // the good (m_PendingBuyGoodID) and flag the list for refresh.
    void BuyFromDealer(int count);
    // Sell count of the selected item to the base market, then refresh the NavBar.
    void SellSelected(int count);
    // The market price of goodID plus, for a gun with an ammo package (FreeAmmoArchID /
    // FreeAmmoCount), the price of the ammo that would come with it; 0 without a market at the
    // current base.
    int GetMarketPackagePrice(unsigned goodID);
    // Whether the ship model holds an equipped item of archID's class.
    bool HasEquippedOfClass(unsigned archID) const;
    // The loadout item the selected row (m_SelectedIndex) shows, cached in m_SelectedItem; null
    // when nothing is selected. Own window: the ship view's hardpoint rows of the current mode
    // first, then the unmounted items of the mode; a dealer in TRADE_MODE_SHIP counts every
    // mode.
    EquipDesc* GetSelectedItem();
    // Select row row of the page (-1: rewind the list to its top and
    // select nothing), point the ship view at the row's item and reset the partner window's
    // selection. The original takes a second argument (always 1) and never reads it.
    void SelectRow(int row);
    // Select the list row whose item sits on hardpoint name, switching
    // to the filter mode of that hardpoint's type first; the previous selection is restored
    // when no row matches.
    void SelectHardpoint(char const* name);
    // The jettison button: drop the selected unmounted item at once when it is a
    // single one, otherwise open the quantity controls.
    void JettisonSelected();
    // An equip toggle clicked on item. state is the toggle's state
    // (BUTTON_TOGGLE_PROP_GET_STATE): for items on hardpoints (weapons / equipment) nonzero
    // moves the item into the cargo bay, zero mounts it on a free hardpoint; for the rest
    // nonzero unequips it and zero equips it, unequipping every other item of its class.
    void ToggleEquip(EquipDesc* item, int state);
    // NNItemFilterMode of desc's archetype, NN_FILTER_NONE for no desc.
    static int GetItemFilterMode(EquipDesc const* desc);
    // Empty the info card: this window's m_InfoCardInfo (only on a dealer), the partner
    // dealer's m_InfoCardInfo and the three dealer panes go back to the top and lose their
    // text; m_ShownInfoArchID here and on the partner dealer = 0.
    void ClearInfoCard();
    // Show archetype archID in the info card: the name label (m_InfoCardName),
    // then a ship's three info texts in the dealer panes, or an item's info with its stat table
    // (two columns for weapons / ammo / shields / thrusters etc.) or trade text. archID 0 shows
    // the plain text ids instead (0: nothing). Nothing happens while the quantity controls show.
    void ShowInfoCard(unsigned archID, unsigned ids);
    // Show or hide each row's controls for a list of count entries (the
    // price / good-deal columns only on a dealer that trades them), and the trade-route pair.
    void UpdateRowVisibility(int count);
    // List entry *counter of RefreshItemList: skipped (false, no
    // count) when filterMode is neither the window's mode nor -1; otherwise, when the entry
    // falls on the page, fill that row's name / quantity / price / mission / damage / toggle /
    // good-deal / view / mesh / colours (and the dealer's transfer panel for the selected
    // entry), then ++*counter and return whether the entry is the selected one. emptyIDs is the
    // caption of an empty hardpoint row (archID 0). The original also takes the hardpoint's
    // class and never reads it.
    bool FillItemRow(int* counter, unsigned archID, int filterMode, int count, int price,
                     int health, unsigned char showToggle, unsigned char equipped,
                     unsigned char mission, unsigned char usable, int emptyIDs,
                     unsigned char alwaysShowCount);

    int GetMode() const { return m_Mode; }
    InventoryShipModel const& GetShip() const { return m_Ship; }
    InventoryShipModel& GetShip() { return m_Ship; }
    unsigned char GetDealerMode() const { return m_DealerMode; }
    CacheString const& GetPendingMountHardpoint() const { return m_PendingMountHardpoint; }
    void ClearPendingMountHardpoint() { m_PendingMountHardpoint.Clear(); }
    void SetPendingMountHardpointValue(char const* value) { m_PendingMountHardpoint.Value = value; }
    CRichTextWin* GetInfoCardFacts() const { return m_InfoCardFacts; }
    // The three info card panes stored together.
    void SetInfoCardPanes(CRichTextWin* facts, CRichTextWin* stats, CRichTextWin* values);
    int GetSelectedIndex() const { return m_SelectedIndex; }
    EquipDescList const& GetSavedLoadout() const { return m_SavedLoadout; }
    EquipDescList& GetSavedLoadout() { return m_SavedLoadout; }
    unsigned char GetTradePending() const { return m_TradePending; }
    unsigned char GetCheckHardpointAfterBuy() const { return m_CheckHardpointAfterBuy; }
    unsigned GetPendingBuyGoodID() const { return m_PendingBuyGoodID; }
    unsigned char GetCheckStockAfterBuy() const { return m_CheckStockAfterBuy; }
    unsigned char GetDeselectBoughtGoodIfEmpty() const { return m_DeselectBoughtGoodIfEmpty; }
    void SetDeselectBoughtGoodIfEmpty(unsigned char value) { m_DeselectBoughtGoodIfEmpty = value; }
    void ClearSelectedItem() { m_SelectedItem = nullptr; }

protected:
    // The original's members in order; the unused ones are left out as noted below.
    int m_Mode;                        // the NNItemFilter shown
    InventoryShipModel m_Ship;
    unsigned char m_DealerMode;        // CNNDealer's ctor sets 1

public:
    CNNDealer* Dealer;                 // the dealer window this inventory sits next to

protected:
    // The dealer's "transfer item" panel: CNNDealer's CreateControls builds it; SetProperty
    // INV_PROP_OPEN copies the dealer's pointers into the partner inventory; FillItemRow fills
    // it for the selected row when m_TransferItemMesh..m_TransferItemGoodDeal are all set.
    CWinControl* m_TransferItemButton;   // "TransferItemButton"
    CWinControl* m_TransferItemView;     // "TransferItemView"
    CWinControl* m_TransferItemMesh;     // "TransferItemMesh"
    CWinControl* m_TransferItemName;     // "TransferItemName"
    CWinControl* m_TransferItemDamage;   // "TransferItemDamage" (cargo bar)
    CWinControl* m_TransferItemPrice;    // "TransferItemPrice"
    CWinControl* m_TransferItemGoodDeal; // "TransferItemGoodDeal"
    // "TransferPriceText": CNNDealer's CreateControls stores it on the dealer; not written
    // by the ctor.
    CWinControl* m_TransferPriceText;
    CWinControl* m_PlayerTitle;          // "PlayerTitle"
    int m_TransferItemUnitPrice;
    int m_TransferItemMaxCount;
    unsigned m_TransferItemArchID;       // an archetype id
    CacheString m_PendingMountHardpoint;

    // The dealer's three-pane info card: CNNDealer's CreateControls creates the panes hidden;
    // CNNDealer's Update copies them into the partner inventory.
    CRichTextWin* m_InfoCardFacts;       // "InfoCard_Facts"
    CRichTextWin* m_InfoCardStats;       // "InfoCard_Stats"
    CRichTextWin* m_InfoCardValues;      // "InfoCard_Values"
    int m_SelectedIndex;                // -1 = none
    EquipDescList m_SavedLoadout;       // SetProperty INV_PROP_OPEN assigns the player's list
    CWinControl* m_PlayerCash;           // "PlayerCash"
    unsigned char m_TradePending;
    unsigned char m_CheckHardpointAfterBuy;
    // A good id: written by BuyFromDealer, not by the ctor; RefreshItemList reads it when
    // m_CheckHardpointAfterBuy is set.
    unsigned m_PendingBuyGoodID;
    unsigned char m_CheckStockAfterBuy;
    unsigned char m_DeselectBoughtGoodIfEmpty;
    int m_FirstRow;                     // list index shown in row 0
    int m_LastRowCount;
    int m_HoverIndex;                   // -1 = none
    CWinControl* m_InventoryScroll;      // "Inventory_Scroll"
    CWinControl* m_FilterWeapons;        // "Filter_Weapons"
    CWinControl* m_FilterCargoBay;       // "Filter_CargoBay"
    CWinControl* m_FilterEquipment;      // "Filter_Equipment"
    CWinControl* m_FilterCommodity;      // "Filter_Commodity"
    CWinControl* m_FilterAmmo;           // "Filter_Ammo"
    CWinControl* m_ItemName[NN_INVENTORY_ROWS];      // "ItemName0%d"
    CWinControl* m_ItemView[NN_INVENTORY_ROWS];      // "ItemView0%d"
    CWinControl* m_ItemPrice[NN_INVENTORY_ROWS];     // "ItemPrice0%d"
    CWinControl* m_ItemQuantity[NN_INVENTORY_ROWS];  // "ItemQuantity0%d"
    CWinControl* m_ItemButton[NN_INVENTORY_ROWS];    // "ItemButton%d"
    CWinControl* m_ItemMesh[NN_INVENTORY_ROWS];      // "ItemMesh%d"
    CWinControl* m_ItemGoodDeal[NN_INVENTORY_ROWS];  // "ItemGoodDeal0%d"
    CWinControl* m_ItemDamage[NN_INVENTORY_ROWS];    // "ItemDamage%d"
    CWinControl* m_EquipToggle[NN_INVENTORY_ROWS];   // "EquipToggle%d"
    CWinControl* m_CargoMissionText[NN_INVENTORY_ROWS]; // "CargoMissionText%d" (CreateControls stores it)
    CWinControl* m_JettisonButton;       // "JettisonButton"
    CWinControl* m_InfoCardBackground;   // "InfoCard_Background"
    CWinControl* m_InfoCardName;         // "InfoCard_Name"
    CRichTextWin* m_InfoCardInfo;        // "InfoCard_Info"
    CWinControl* m_InfoCardClose;        // "InfoCard_Close"
    CWinControl* m_InfoCardView;         // "InfoCard_View"
    CWinControl* m_InfoCardScroll;       // "InfoCard_Scroll"
    CWinControl* m_EmptyCargoBar;        // "Empty_Cargobar" -- Draw's bar controls
    CWinControl* m_FullCargoBar;         // "Full_Cargobar"
    CWinControl* m_SelectedCargoBar;     // "SelectedCargobar"
    CWinControl* m_CloseButton;          // "Inventory_Close" (CreateControls)
    CWinControl* m_CargoLabel;           // "CargoLabel" (CreateControls stores it)
    unsigned char m_ShowShipInfoCard;
    // The original has a byte here that ResetFields() and ShowInfoCard() zero; nothing reads
    // it.
    // The original has a byte here that ResetFields() and the dealer's refreshes zero; nothing
    // reads it.
    // The original has a byte here that ResetFields() and Close() zero and nothing sets; the
    // jettison paths refuse while it is set, which never happens.
    // The original has a byte here that ResetFields() zeroes and opening the window with a
    // dealer sets to 1; nothing reads it.
    // 1 on open (INV_PROP_OPEN), 0 after a buy or sale; the result callback's first argument.
    unsigned char m_NoTransaction;
    unsigned char m_SelectedSellable;
    unsigned char m_NeedBind;          // Create sets it; BindControls clears it
    unsigned m_ShownInfoArchID;
    unsigned m_ShownInfoIDs;
    // The original has an int here that ResetFields() zeroes; nothing reads it.
    EquipDesc* m_SelectedItem;          // GetSelectedItem's cache
    // The original has two ints here that nothing writes or reads.
    NNInventoryResultFn m_ResultFn;
    void* m_ResultArg;
    // The text of the number, price and cargo-space controls, built here before it is passed on.
    wchar_t m_TextScratch[0xff];
    wchar_t m_ToolTipFormat[0xff];      // IDS_CARGO_SPACE_AVAILABLE_FORMAT
    // The original has an int here that ResetFields() zeroes; nothing reads it.
    int m_LastEquipRevision;
    int m_LastCollisionRevision;
    int m_HoveredCargoVolume;
    float m_JettisonCooldown;           // counted down by Update
    // The original has an int here that ResetFields() zeroes; nothing reads it.
    CWinControl* m_QuantityControl[8];   // ShowQuantityControls
    int m_JettisonQuantity;
    int m_JettisonMaxQuantity;
    // "Infocard_Title": paired with m_InfoCardInfo in ShowQuantityControls.
    CWinControl* m_InfoCardTitle;
    unsigned short m_FocusEquipID;      // SUBOBJ_ID_NONE when unset
    EquipDesc m_EmptyAmmoStandIn;
    CWinControl* m_TradeRouteText;       // "TradeRouteText" (CreateControls stores it)
    CWinControl* m_TradeRouteButton;     // "TradeRouteButton" (CreateControls stores it)

private:
    CNNInventory(CNNInventory const&) = delete;
    CNNInventory& operator=(CNNInventory const&) = delete;
};

// The filter mode the player's own inventory last used (SetMode / BindControls).
extern int g_NNInventoryLastMode;

// CreateID("ge_s_repair_01"), the nanobot archetype, and CreateID("ge_s_battery_01"), the
// shield battery. The readers are the dealer / trade code and the HUD status bars.
extern unsigned g_NanobotArchID;
extern unsigned g_ShieldBatteryArchID;

// The NeuroNet voice line ids of the inventory and dealer windows, for NNVoiceEnqueue.
extern unsigned g_NNVoiceInsufficientCargoSpaceID; // "insufficient_cargo_space"
extern unsigned g_NNVoiceNotEnoughMoneyID;         // "not_enough_money"
extern unsigned g_NNVoiceMountedID;                // "mounted"
extern unsigned g_NNVoiceLoadedIntoCargoHoldID;    // "loaded_into_cargo_hold"
extern unsigned g_NNVoiceNoPlaceToMountID;         // "no_place_to_mount"
extern unsigned g_NNVoiceCargoJettisonedID;        // "cargo_jettisoned"
extern unsigned g_NNVoiceShipPurchaseCompleteID;   // "ship_purchase_complete"

// The inventory filter (NNItemFilter) an equipment archetype belongs to.
int NNItemFilterMode(unsigned archID);

// Whether list holds a gun / mine dropper / countermeasure dropper
// whose projectile archetype is ammoArchID.
bool NNListHasLauncherFor(EquipDescList const* list, unsigned ammoArchID);

// CNNDealer::TradeMode, NNInventoryOpenDealer's first argument: what the dealer trades, from
// its callers (the NavBar for commodity and equipment, NNInventoryOpenShipDealer for ship).
enum NNTradeMode : int
{
    TRADE_MODE_NONE = 0,       // the dealer window closed (ProcessMessage WIN_MSG_HIDE)
    TRADE_MODE_COMMODITY = 1,
    TRADE_MODE_SHIP = 2,
    TRADE_MODE_EQUIPMENT = 3,
};

// Open the dealer: nothing while an "NN_Dealer" window exists; else the "NN_Inventory" window
// (made under the USER_INVENTORY panel button when missing or WIN3D_UNREGISTERED) and an
// "NN_Dealer" beside it, then the inventory's SetProperty with INV_PROP_SET_TRADE_MODE
// (tradeMode), INV_PROP_OPEN (resultArg, resultFn) and INV_PROP_SHOW_SHIP_PACKAGE
// (shipPackage). Callers: the NavBar (commodity / equipment) and NNInventoryOpenShipDealer
// (ship).
void NNInventoryOpenDealer(int tradeMode, NNInventoryResultFn resultFn, void* resultArg,
                           unsigned shipPackage);

// Open the ship dealer on the index-th ship package the current base's market sells (market
// category 3; the first one when index is out of range; nothing when the market sells none).
// Caller: CNavBar::OpenDealer.
void NNInventoryOpenShipDealer(int index, NNInventoryResultFn resultFn, void* resultArg);
