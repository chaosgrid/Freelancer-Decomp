// The equipment, commodity and ship dealer window: an NN_Inventory that lists what the base sells
// and buys. CNNDealer derives from CNNInventory and overrides Update, SetProperty and
// CreateControls; it adds no destructor of its own.
//
// It is opened next to a CNNInventory (its Inventory), which points back at it through its own
// Dealer.
//
// Retail: freelancer.exe, class NN_Dealer.

#pragma once

#include "NNInventory.h"

#include <list>

class CUIScroll;
class CWireButtonControl;
struct ClientMarketGood;

// One reputation entry of the REQUEST_PLAYER_STATS block: the entries follow the block's first
// table, at +0x34 + [+0x20] * 8, and number [+0x30]. CNNDealer::ApplyPlayerStatsFeeling compares
// GroupID with a Reputation::GetID result and copies Feeling into m_BaseFeeling.
struct PlayerStatsRepEntry
{
    unsigned GroupID; // +0x00
    float Feeling;    // +0x04
};
static_assert(sizeof(PlayerStatsRepEntry) == 8, "player-stats reputation entry is 8 bytes");

// Why the buy limit of GetMaxBuyCount / CNNDealer::Update is 0 (the *outReason value).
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
    // CNNInventory's constructor, ResetFields again, the dealer fields, then the player-stats
    // request to the server.
    CNNDealer();

    // Build the dealer's controls: the five item rows, the three-pane
    // info card, the welcome block, the buy / sell arrows, the partner's transfer panel
    // (CNNInventory's transfer controls), the quantity panel and, for the ship dealer, the
    // continue / back / price controls.
    void CreateControls() override;

    // Follow the partner's visibility and info card panes, update the
    // children, and while active refresh the list and lay out the buy / sell / quantity / ship
    // purchase controls from the two windows' selections.
    void Update() override;

    // A switch over the notifications: hardpoint picks and drops, the sliders, the quantity
    // edit and the clicks; WIN_NOTIFY_HIGHLIGHT / WIN_NOTIFY_UNHIGHLIGHT go to
    // CNNInventory::SetProperty, every other message returns 0 (CWinControl::SetProperty is never
    // called).
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Show m_ErrorHelp and hide the buy / sell and
    // quantity controls; the text is the ids itself when arg is 0, otherwise the ids' string
    // used as a swprintf format with arg.
    void ShowErrorText(unsigned ids, int arg);

    // Select a row of the dealer's list: quantity back to 1,
    // the row's item on the ship model, the partner inventory's filter / hardpoint hint, and
    // the partner's own selection cleared.
    void SelectDealerRow(int row, int unused);

    // The ship dealer's "continue": pay the difference between the new ship
    // package (m_ShipHullPrice) and the trade-in (m_PlayerShipTradeInValue, the resale of both
    // loadouts), then send the server the new loadout, collision groups, ship, hull and cash.
    void BuyShip();

    // Rebuild the commodity / equipment dealer's rows from the base
    // market, then the row count bookkeeping (scroll range, first row, selection) and the
    // selected good on the partner's ship view.
    void RefreshMarketList();

    // Whether the equipment dealer (TRADE_MODE_EQUIPMENT) offers goodID to this
    // player: the base's reputation and rank requirements and a free hardpoint / launcher for
    // it. Always true in the other trade modes; false when not docked or without a market.
    bool CanBuyGood(unsigned goodID);

    // The market list order of every trade mode but TRADE_MODE_EQUIPMENT: each entry's
    // CanBuyGood byte (CanBuyFlags) refreshed, then goods this player can buy first, each group
    // by the equipment's name (_wcsicmp); the list is relinked in that order.
    void SortMarketGoodsByName(std::list<ClientMarketGood const*>* goods);

    // The equipment dealer's (TRADE_MODE_EQUIPMENT) order: CanBuyGood byte (CanBuyFlags) first,
    // then the archetype class, then the "special" flag (auto turret / guided ammo /
    // HP_TYPE_TORPEDO or HP_TYPE_TORPEDO_SPECIAL2 munition), then the package price; relinked in
    // that order.
    void SortEquipmentMarketGoods(std::list<ClientMarketGood const*>* goods);

    // How many of goodID the player can buy now; *outReason gets the BuyLimitReason when it is
    // 0, otherwise BUY_REASON_NONE.
    int GetMaxBuyCount(unsigned goodID, int* outReason);

    // Give the partner inventory the ship this dealer shows and reset the
    // continue / buy labels (the "back to your own ship" step of the ship dealer).
    void RestorePlayerShipView();

    // Ship dealer (TRADE_MODE_SHIP): show the ship package goodID -- its
    // hull and its first addon list -- in this window's ship view, remember the package
    // (m_ShipPackageGoodID) and its price (m_ShipHullPrice).
    void ShowShipPackage(unsigned goodID);

    // The good id of the selected row of a commodity or equipment
    // dealer, read from the market of the base the player is docked at; 0 when nothing is
    // selected, in the other trade modes, or when no market is loaded.
    unsigned GetSelectedMarketGood();

    // The feeling of the player's group towards the faction that runs
    // the base the player is docked at; 1.0 when it cannot be found.
    static float GetBaseFactionFeeling();

    // The server's player-stats reply reached a client with no
    // NN_PlayerInfo open: when an NN_Dealer window is open and the
    // player's base has a docking object in the current system, the reputation entry of that
    // object's group is copied into m_BaseFeeling. table holds count entries.
    static void ApplyPlayerStatsFeeling(int count, PlayerStatsRepEntry const* table);

    bool IsPreviewingShip() const { return m_PreviewingShip != 0; }
    CUIScroll* GetQuantitySlider() const { return m_QuantitySlider; }
    CWinControl* GetQuantityEdit() const { return m_QuantityEdit; }

    // The original's members that nothing uses are left out; notes mark where they sat.
    CNNInventory* Inventory;         // the inventory this dealer sits next to
    // NNTradeMode; TRADE_MODE_COMMODITY at construction; ProcessMessage 0xef02 resets it to
    // TRADE_MODE_NONE.
    int TradeMode;
private:
    int m_ShipPackageGoodID;
    // The original has an int here that the constructor and the inventory's trade mode
    // property set to 1; nothing reads it.
    // The original has a byte here that the constructor and a click on a row's item
    // button zero; nothing reads it.
public:
    int Quantity;
private:
    unsigned char m_PreviewingShip;          // 0 at construction; RestorePlayerShipView clears it
    float m_BaseFeeling;               // GetBaseFactionFeeling() at construction
    // The controls CreateControls creates. The original names each control after its member
    // ("m_WelcomeText").
    CWinControl* m_WelcomeText;
    CWinControl* m_WelcomeLine;
    CWinControl* m_WelcomeHelp;
    CWinControl* m_BuyText;
    CWinControl* m_BuyArrow;
    CWinControl* m_SellText;
    CWinControl* m_SellArrow;
    CWireButtonControl* m_BuySellTradeButton;
    CWinControl* m_QuantityPrompt;
    CUIScroll* m_QuantitySlider;
    CWinControl* m_QuantityText;
    CWinControl* m_QuantityPrice;
    CWinControl* m_QuantityTotal;
    CWinControl* m_QuantityTotalText;
    CWinControl* m_QuantityEdit;        // an edit control
    CWinControl* m_TransferItemQuantity;
    CWinControl* m_ErrorHelp;
    CWinControl* m_PlusMinus;
    // The original has an int here that nothing writes or reads.
    CWinControl* m_ContinueButton;      // ship dealer only
    CWinControl* m_ContinueText;        // ship dealer only
    CWinControl* m_ShipBuyProblem;      // ship dealer with a ship
    CWinControl* m_BackToShipDealer;    // ship dealer with a ship
    CWinControl* m_ShipDealerShipPrice; // ship dealer with a ship
    unsigned char m_TransferPanelHidden;
    int m_ShipHullPrice;
    int m_PlayerShipTradeInValue;                    // the partner ship's value (RestorePlayerShipView)

    CNNDealer(CNNDealer const&) = delete;
    CNNDealer& operator=(CNNDealer const&) = delete;
};
