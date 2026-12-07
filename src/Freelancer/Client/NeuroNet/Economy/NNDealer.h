// The equipment, commodity and ship dealer window: an NN_Inventory that lists what the base sells
// and buys. CNNDealer derives from CNNInventory and overrides slots 11, 42 and 45.
//
// It is opened next to an NN_Inventory (its +0x974), which points back at it through its own
// +0x360.
//
// Retail: freelancer.exe, class NN_Dealer.

#pragma once

// WINFACTORY<NN_Dealer> "NN_Dealer": static init FUN_004857f0, Create FUN_00485860.
//
// vftable 0x005d192c (47 slots), NN_Inventory's with slots 11, 42 and 45 overridden; scalar
// deleting dtor NN_Inventory's FUN_0047fd30 (NN_Dealer adds no destructor of its own).
//
// Retail layout (size 0xa00): NN_Inventory's 0x974 bytes, then the members below.

#include "NNInventory.h"

#include <list>

class CUIScroll;
class CWireButtonControl;
struct ClientMarketGood;

// One reputation entry of the REQUEST_PLAYER_STATS block (IClient slot 94, LAB_0053c3d0): the
// entries follow the block's first table, at +0x34 + [+0x20] * 8, and number [+0x30].
// FUN_00483f30 compares +0 with a Reputation::get_id result and copies +4 into NN_Dealer's
// float m_BaseFeeling.
struct PlayerStatsRepEntry
{
    unsigned GroupID; // +0x00
    float Feeling;    // +0x04
};
static_assert(sizeof(PlayerStatsRepEntry) == 8, "player-stats reputation entry is 8 bytes");

// Why the buy limit of GetMaxBuyCount / CNNDealer::Update is 0 (the *OutReason value; 0 = none).
enum BuyLimitReason
{
    BUY_REASON_NONE = 0,
    BUY_REASON_HOLD_FULL = 1,           // no cargo room
    BUY_REASON_NO_CREDITS = 2,
    BUY_REASON_NO_SHIP = 3,
    BUY_REASON_SHIP_HOLD_FULL = 4,       // the ship dealer: the selected item does not fit the hold
    BUY_REASON_RANK_TOO_LOW = 5,         // single player: the player's rank is below the good's
    BUY_REASON_FEELING_TOO_LOW = 6,      // the base's feeling is below the good's required feeling
    BUY_REASON_NO_HARDPOINT = 7,        // the partner's ship has no hardpoint for the good
    BUY_REASON_NO_FREE_HARDPOINT = 8,
    BUY_REASON_NANOBOT_LIMIT = 9,       // the ship's nanobot cap
    BUY_REASON_SHIELD_BATTERY_LIMIT = 10, // the ship's shield battery cap
    BUY_REASON_AMMO_LIMIT = 11          // MAX_PLAYER_AMMO
};

class CNNDealer : public CNNInventory
{
public:
    // FUN_0047fbe0 -- NN_Inventory's ctor (inlined), ResetFields again, the dealer fields, then
    // the player-stats request to the server.
    CNNDealer();

    // slot 45 FUN_00480d10 -- build the dealer's controls: the five item rows, the three-pane
    // info card, the welcome block, the buy / sell arrows, the partner's transfer panel
    // (+0x364..+0x380 of NN_Inventory), the quantity panel and, for the ship dealer, the
    // continue / back / price controls.
    void CreateControls() override;

    // slot 11 FUN_0047fef0 -- follow the partner's visibility and info card panes, update the
    // children, and while active refresh the list and lay out the buy / sell / quantity / ship
    // purchase controls from the two windows' selections.
    void Update() override;

    // slot 42 FUN_004822a0 -- a switch over 0x15..0x45: hardpoint picks and drops, the sliders,
    // the quantity edit and the clicks; 0x2c / 0x2d go to NN_Inventory's SetProperty, every other message returns 0 (WinControl's slot 42 is
    // never called).
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // FUN_0047fd50 (thiscall, RET 8) -- show m_ErrorHelp (+0x9d4) and hide the buy / sell and
    // quantity controls; the text is the ids itself when Arg is 0, otherwise the ids' string
    // used as a swprintf format with Arg.
    void ShowErrorText(unsigned ids, int arg);

    // FUN_00482120 (thiscall, RET 8) -- select a row of the dealer's list: quantity back to 1,
    // the row's item on the ship model, the partner inventory's filter / hardpoint hint, and
    // the partner's own selection cleared.
    void SelectDealerRow(int row, int unused);

    // FUN_00483ae0 -- the ship dealer's "continue": pay the difference between the new ship
    // package (+0x9f8) and the trade-in (+0x9fc, the resale of both loadouts), then send the
    // server the new loadout, collision groups, ship, hull and cash.
    void BuyShip();

    // FUN_00482a90 -- rebuild the commodity (1) / equipment (3) dealer's rows from the base
    // market, then the row count bookkeeping (scroll range, first row, selection) and the
    // selected good on the partner's ship view.
    void RefreshMarketList();

    // FUN_00482e00 (RET 4) -- whether the equipment dealer (trade mode 3) offers GoodId to this
    // player: the base's reputation and rank requirements and a free hardpoint / launcher for
    // it. Always true in the other trade modes; false when not docked or without a market.
    bool CanBuyGood(unsigned goodID);

    // FUN_00482f10 (RET 4) -- the market list order of every trade mode but 3: each entry's
    // CanBuyGood byte (+0x24) refreshed, then goods this player can buy first, each group by the
    // equipment's name (_wcsicmp); the list is relinked in that order.
    void SortMarketGoodsByName(std::list<ClientMarketGood const*>* goods);

    // FUN_00483230 (RET 4) -- the equipment dealer's (trade mode 3) order: CanBuyGood byte
    // (+0x24) first, then the archetype class, then the "special" flag (auto turret / guided
    // ammo / hp type 10 or 0x23 munition), then the package price; relinked in that order.
    void SortEquipmentMarketGoods(std::list<ClientMarketGood const*>* goods);

    // FUN_004837a0 (RET 8) -- how many of GoodId the player can buy now; *OutReason gets why
    // it is 0 (1 no room in the hold, 2 credits, 3 no ship, 9 / 10 nanobot / battery cap,
    // 11 ammo cap) or 0.
    int GetMaxBuyCount(unsigned goodID, int* outReason);

    // FUN_00482040 -- give the partner inventory the ship this dealer shows and reset the
    // continue / buy labels (the "back to your own ship" step of the ship dealer).
    void RestorePlayerShipView();

    // FUN_00483d40 (RET 4) -- ship dealer (trade mode 2): show the ship package GoodId -- its
    // hull and its first addon list -- in this window's ship view, remember the package
    // (+0x97c) and its price (+0x9f8).
    void ShowShipPackage(unsigned goodID);

    // FUN_00483580 -- the good id of the selected row of a commodity (1) or equipment (3)
    // dealer, read from the market of the base the player is docked at; 0 when nothing is
    // selected, in the other trade modes, or when no market is loaded.
    unsigned GetSelectedMarketGood();

    // FUN_00483df0 (cdecl) -- the feeling of the player's group towards the faction that runs
    // the base the player is docked at; 1.0 when it cannot be found.
    static float GetBaseFactionFeeling();

    // FUN_00483f30 (cdecl) -- the server's player-stats reply reached a client with no
    // NN_PlayerInfo open (FUN_004a8e40's fallback): when an NN_Dealer is registered and the
    // player's base has a docking object in the current system, the reputation entry of that
    // object's group is copied into m_BaseFeeling (+0x990). Table holds Count 8-byte entries.
    static void ApplyPlayerStatsFeeling(int count, PlayerStatsRepEntry const* table);

    CNNInventory* GetInventory() const { return m_Inventory; }
    void SetInventory(CNNInventory* value) { m_Inventory = value; }
    int GetTradeMode() const { return m_TradeMode; }
    void SetTradeMode(int value) { m_TradeMode = value; }
    void SetField980(int value) { m_Field980 = value; }
    int GetQuantity() const { return m_Quantity; }
    void SetQuantity(int value) { m_Quantity = value; }
    bool IsPreviewingShip() const { return m_PreviewingShip != 0; }
    CUIScroll* GetQuantitySlider() const { return m_QuantitySlider; }
    CWinControl* GetQuantityEdit() const { return m_QuantityEdit; }

private:
    // --- retail members (retail offsets) ---
    CNNInventory* m_Inventory;          // +0x974 -- the inventory this dealer sits next to
    int m_TradeMode;                   // +0x978 -- NNTradeMode; 1 (ctor); ProcessMessage 0xef02 resets it to 0
    int m_ShipPackageGoodID;                    // +0x97c
    int m_Field980;                    // +0x980 -- vestigial: ctor 1; NN_Inventory's SetProperty sets 1 with the trade
                                     // mode; never read
    unsigned char m_Field984;          // +0x984 -- vestigial: ctor 0; a click on a row's m_ItemButton clears it; never read
    int m_Quantity;                    // +0x988 -- 1
    unsigned char m_PreviewingShip;          // +0x98c -- 0; RestorePlayerShipView clears it
    float m_BaseFeeling;               // +0x990 -- GetBaseFactionFeeling() (ctor)
    CWinControl* m_WelcomeText;         // +0x994 "m_WelcomeText"
    CWinControl* m_WelcomeLine;         // +0x998 "m_WelcomeLine"
    CWinControl* m_WelcomeHelp;         // +0x99c "m_WelcomeHelp"
    // +0x994..+0x9f0: the controls CreateControls (FUN_00480d10) creates; the names are the retail
    // control names it passes to the factory.
    CWinControl* m_BuyText;             // +0x9a0 "m_BuyText"
    CWinControl* m_BuyArrow;            // +0x9a4 "m_BuyArrow"
    CWinControl* m_SellText;            // +0x9a8 "m_SellText"
    CWinControl* m_SellArrow;           // +0x9ac "m_SellArrow"
    CWireButtonControl* m_BuySellTradeButton; // +0x9b0 "m_BuySellTradeButton"
    CWinControl* m_QuantityPrompt;      // +0x9b4 "m_QuantityPrompt"
    CUIScroll* m_QuantitySlider;        // +0x9b8 "m_QuantitySlider" (UIScroll)
    CWinControl* m_QuantityText;        // +0x9bc "m_QuantityText"
    CWinControl* m_QuantityPrice;       // +0x9c0 "m_QuantityPrice"
    CWinControl* m_QuantityTotal;       // +0x9c4 "m_QuantityTotal"
    CWinControl* m_QuantityTotalText;   // +0x9c8 "m_QuantityTotalText"
    CWinControl* m_QuantityEdit;        // +0x9cc "m_QuantityEdit" (EditControl)
    CWinControl* m_TransferItemQuantity; // +0x9d0 "m_TransferItemQuantity"
    CWinControl* m_ErrorHelp;           // +0x9d4 "m_ErrorHelp"
    CWinControl* m_PlusMinus;           // +0x9d8 "m_PlusMinus"
    int m_Field9dc;                    // +0x9dc -- never accessed in retail (the port's ctor zero is its own)
    CWinControl* m_ContinueButton;      // +0x9e0 "m_ContinueButton" (ship dealer only)
    CWinControl* m_ContinueText;        // +0x9e4 "m_ContinueText" (ship dealer only)
    CWinControl* m_ShipBuyProblem;      // +0x9e8 "m_ShipBuyProblem" (ship dealer with a ship)
    CWinControl* m_BackToShipDealer;    // +0x9ec "m_BackToShipDealer" (ship dealer with a ship)
    CWinControl* m_ShipDealerShipPrice; // +0x9f0 "m_ShipDealerShipPrice" (ship dealer with a ship)
    unsigned char m_TransferPanelHidden;          // +0x9f4 -- 1
    int m_ShipHullPrice;                    // +0x9f8 -- 0
    int m_PlayerShipTradeInValue;                    // +0x9fc -- the partner ship's value (RestorePlayerShipView)

private:
    CNNDealer(CNNDealer const&) = delete;
    CNNDealer& operator=(CNNDealer const&) = delete;
};
