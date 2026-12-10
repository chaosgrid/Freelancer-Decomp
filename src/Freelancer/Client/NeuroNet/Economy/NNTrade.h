// The multiplayer player-to-player trade window: the other player's offer, the middle list and
// the player's own inventory (CTradeEquipList), the quantity panel with its keypad, the accepted
// texts of both sides and the two players' info cards.
//
// Retail: freelancer.exe, Client\NeuroNet\NN_Trade.cpp, class NN_Trade.

#pragma once

#include "Interface/EventHandler.h"
#include "TradeEquipList.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <stdint.h>

class CShip;
class CNNStaticControl;
class CNNTextControl;
class CRichTextWin;
class CScrollControl;
class CShipViewControl;

// CNNTrade::m_Mode / SetMode's argument: which panel the middle of the window shows.
enum NNTradePanel
{
    TRADE_PANEL_LISTS_ONLY = 1,       // everything but the two lists hidden
    TRADE_PANEL_OFFERS = 2,          // the arrow, the title, the offer list and "accept trade"
    TRADE_PANEL_QUANTITY = 3,        // the quantity panel replaces the offer list
    TRADE_PANEL_QUANTITY_RECHECK = 4  // SetMode argument only: the quantity panel again, its limits re-checked (stored as 3)
};

// The window sits between the two players' cargo lists. m_PlayerList is the local player's
// cargo (Rebuild from the player's EquipDescList), m_CenterList the offer the local player puts
// up (sent with IServer::AddTradeEquip / DelTradeEquip / SetTradeMoney), m_TargetList the other
// player's offer (filled from the IClient trade calls through SetTargetMoney / AddTargetItem /
// RemoveTargetItem). Picking an item of m_PlayerList or m_CenterList opens the quantity panel.
// m_SelectedItem and CTradeEquipList::SelectedItem point into the lists' std::list<EquipDesc>
// nodes and stay valid across inserts.
class CNNTrade : public CWinControl, public CEventHandler
{
public:
    // Every member 0, m_TargetObjectID -1. The original leaves m_PlayerShip and m_TargetShip
    // unset; here they start null.
    CNNTrade();
    // The three lists deleted.
    ~CNNTrade() override;

    // Build the whole window.
    bool Create(CWin3D* newParent, void* data) override;
    // The children, the caret of the quantity text and the two cargo
    // fill quads.
    void Draw() override;
    // The quantity keypad (mode 3 only).
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    // WinControl's lookup, with this window's Offset added and the
    // z translation forced to 0; a miss is the identity with no translation at all.
    bool GetHardpointTransform(char const* name, Transform* outXform) override;
    // Hover, clicks, scroll bars and the close (WIN_MSG_HIDE). Every message returns 0; nothing
    // is passed to WinControl.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Returns true.
    bool OnEvent(unsigned msgID) override;

    // Clamp to the quantity bar's range, format with thousands commas
    // into the quantity text, store in m_Quantity.
    void SetQuantity(int newQuantity);
    // An NNTradePanel; TRADE_PANEL_QUANTITY_RECHECK is the quantity panel re-entered after the
    // other side changed its offer (the "insufficient cargo space" line when the chosen quantity
    // no longer fits).
    void SetMode(int newMode);
    // The other player offered item.
    void AddTargetItem(EquipDesc const* item);
    // The other player took item back.
    void RemoveTargetItem(EquipDesc const* item);
    // The other player's ship.
    void SetTarget(unsigned objectID);
    // The other player's "accepted" text: ids 0x759 green / 0x75a red.
    void SetTargetAccepted(unsigned char accepted);
    // The same for the local player's text (m_PlayerAcceptedText).
    void SetPlayerAccepted(unsigned char accepted);
    // CTradeEquipList::SetMoney on the other player's list, without its return value.
    void SetTargetMoney(int money);
    // Open or close list's info card (m_PlayerList or m_TargetList); list's select mode follows
    // show.
    void ShowInfoCard(CTradeEquipList* list, unsigned char show);

private:
    CTradeEquipList* m_TargetList;      // "hp_target_inventory_list" (5 rows, card, no hl)
    CTradeEquipList* m_CenterList;       // "hp_center_inventory_list" (5 rows, no card, hl)
    CTradeEquipList* m_PlayerList;       // "hp_player_inventory_list" (5 rows, card, hl)
    CTradeEquipListLine* m_QuantityLine; // the item row of the quantity panel (no owner)
    CWinControl* m_TradeClose;            // "m_TradeClose" -- TRADE_closeinterfacex, hp_tradecancel
    // The original has a dword here that the constructor zeroes; nothing reads it.
    CWinControl* m_QuantityTitle;         // "QuantTitTxt"
    CScrollControl* m_QuantityBar;        // "QuantScrollBar"
    CWinControl* m_QuantityFrame;         // "QuantFrame"
    CWinControl* m_QuantityAccept;        // "QuantAccept"
    CWinControl* m_QuantityReject;        // "QuantReject"
    CNNTextControl* m_QuantityText;       // "QuantText"
    unsigned char m_QuantityTyped;      // a digit was typed since the panel opened
    int m_Quantity;
    CWinControl* m_PlayerCardFrame;       // "PICFrame"
    CWinControl* m_PlayerCardClose;       // "PICClose"
    CShipViewControl* m_PlayerCardModel;  // "PICModel"
    CWinControl* m_PlayerCardTitle;       // "PICTitle"
    CRichTextWin* m_PlayerCardInfo;       // "PICInfo"
    CWinControl* m_TargetCardFrame;       // "TICFrame"
    CWinControl* m_TargetCardClose;       // "TICClose"
    CShipViewControl* m_TargetCardModel;  // "TICModel"
    CWinControl* m_TargetCardTitle;       // "TICTitle"
    CRichTextWin* m_TargetCardInfo;       // "TICInfo"
    int m_Mode;
    // The original has a dword here that nothing writes or reads.
    CWinControl* m_PlayerName;            // "m_PlayerName"
    CWinControl* m_TargetName;            // "m_TargetName"
    CWinControl* m_TitleFrame;            // "m_TitleFrame"
    CWinControl* m_TitleArrow;            // "m_TitleArrow"
    CWinControl* m_TitleText;             // "m_TitleText"
    // The original has two dwords here that the constructor zeroes; nothing reads them.
    CWinControl* m_PlayerCargoText;       // "m_PlayerCargoText"
    CNNStaticControl* m_PlayerCargoFull;  // "PlayerCargoBarFull" -- TRADE_cargofull
    CWinControl* m_PlayerCargoEmpty;      // second "PlayerCargoBarFull" -- TRADE_cargoempty
    double m_PlayerCargoUsed;
    int m_PlayerNanobots;
    int m_PlayerNanobotLimit;
    int m_PlayerBatteries;
    int m_PlayerBatteryLimit;
    CWinControl* m_TargetCargoText;       // "m_TargetCargoText"
    CNNStaticControl* m_TargetCargoFull;  // "TargetCargoBarFull" -- TRADE_cargofull
    CWinControl* m_TargetCargoEmpty;      // second "TargetCargoBarFull" -- TRADE_cargoempty
    // The original has a dword here, the alignment gap before the double; nothing writes or
    // reads it.
    double m_TargetCargoUsed;
    double m_TargetHoldSize;
    int m_TargetNanobots;
    int m_TargetNanobotLimit;
    int m_TargetBatteries;
    int m_TargetBatteryLimit;
    int m_NanobotsOffered;
    int m_BatteriesOffered;
    CNNTextControl* m_PlayerAcceptedText; // "m_PlayerAcceptedText"
    CNNTextControl* m_TargetAcceptedText; // "m_TargetAcceptedText"
    // The original has two bytes here that the constructor zeroes; nothing reads them.
    CWinControl* m_AcceptTradeFrame;      // "m_AcceptTradeFrame"
    CWinControl* m_AcceptTradeText;       // "m_AcceptTradeText"
    CTradeEquipListLine* m_SelectedLine; // the row the quantity panel was opened from
    EquipDesc* m_SelectedItem;           // its item (a node of that row's list)
    unsigned m_TargetObjectID;           // -1 until SetTarget
    unsigned m_TargetOwnerPlayer;        // the other ship's GetOwnerPlayer()
    unsigned char m_HUDTargetWasExpanded; // the HUD target panel was expanded when the window opened
    unsigned char m_HUDStatusWasExpanded; // the HUD status panel was expanded when the window opened
    CShip* m_PlayerShip;                 // set by Create; SetMode looks it up again
    CShip* m_TargetShip;                 // set by SetTarget; SetMode looks it up again

private:
    CNNTrade(CNNTrade const&) = delete;
    CNNTrade& operator=(CNNTrade const&) = delete;
};

// The open trade window: set by the constructor, cleared by the destructor. Read by the HUD
// target panel and by the IClient trade calls.
extern CNNTrade* g_NNTrade;

bool NNTradeIsOpen();
