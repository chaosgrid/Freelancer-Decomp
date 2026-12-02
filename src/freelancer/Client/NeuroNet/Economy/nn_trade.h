// The multiplayer player-to-player trade window: the other player's offer, the middle list and
// the player's own inventory (CTradeEquipList), the quantity panel with its keypad, the accepted
// texts of both sides and the two players' info cards.
//
// RTTI NN_Trade : WinControl, Event::Handler.
//
// Retail: freelancer.exe, Client\NeuroNet\NN_Trade.cpp, class NN_Trade.

#pragma once

// RTTI .?AVNN_Trade@@ : WinControl, Event::Handler. operator_new(0x440) (0x004c381c).
// WINFACTORY<NN_Trade> DAT_0067245c "NN_Trade": static init LAB_004be670 (ctor FUN_004c37a0,
// atexit LAB_004be690 -> FUN_00579380); Create FUN_004c3810 (operator_new, then FUN_004bfb60).
//
// vftable 0x005d62ac -- WinControl's with these overrides:
//   0 FUN_004bfd20 scalar deleting dtor (FUN_004bfd40), 9 LAB_004c04f0 Create, 13 LAB_004c0120
//   Draw, 20 FUN_004c2c70 KeyEvent, 36 LAB_004bfe00 GetHardpointTransform, 42 FUN_004c2d50
//   SetProperty.
// IDataViewOwner face +0x7c: vftable of WinControl (PTR_OnReceive 0x0053aaa0).
// Event::Handler face +0x32c: vftable 0x005d6294, slot 0 LAB_0043d8e0.
//
// The window sits between the two players' cargo lists. +0x338 is the local player's cargo
// (Rebuild from the player's EquipDescList), +0x334 the offer the local player puts up (sent
// with IServer::AddTradeEquip / DelTradeEquip / SetTradeMoney), +0x330 the other player's offer
// (filled from IClient slots 104..106 through SetTargetMoney / AddTargetItem /
// RemoveTargetItem). Picking an item of +0x338 or +0x334 opens the quantity panel (mode 3).
//
// The list items +0x428 / CTradeEquipList::m_SelectedItem point into the lists'
// std::list<EquipDesc> nodes and stay valid across inserts, as in retail.

#include "Interface/event_handler.h"
#include "NeuroNet/Economy/trade_equip_list.h"
#include "Interface/wincontrol_base.h"

#include <stddef.h>
#include <stdint.h>

class CShip;
class CNNStaticControl;
class CNNTextControl;
class CRichTextWin;
class CScrollControl;
class CShipViewControl;

// CNNTrade::Mode / SetMode's argument (+0x390): which panel the middle of the window shows.
enum NNTradePanel
{
    TRADE_PANEL_LISTS_ONLY = 1,       // everything but the two lists hidden
    TRADE_PANEL_OFFERS = 2,          // the arrow, the title, the offer list and "accept trade"
    TRADE_PANEL_QUANTITY = 3,        // the quantity panel replaces the offer list
    TRADE_PANEL_QUANTITY_RECHECK = 4  // SetMode argument only: the quantity panel again, its limits re-checked (stored as 3)
};

class CNNTrade : public CWinControl, public CEventHandler
{
public:
    // FUN_004bfb60 -- every member below 0 (+0x42c = -1); +0x394, +0x3e4, +0x438 and +0x43c are
    // not written (the port sets +0x438 and +0x43c to null).
    CNNTrade();
    // FUN_004bfd40 -- the three lists through their deleting destructors.
    ~CNNTrade() override;

    // slot 9 LAB_004c04f0 (RET 8) -- build the whole window.
    bool Create(CWin3D* newParent, void* data) override;
    // slot 13 LAB_004c0120 -- the children, the caret of the quantity text and the two cargo
    // fill quads.
    void Draw() override;
    // slot 20 FUN_004c2c70 (RET 8) -- the quantity keypad (mode 3 only).
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    // slot 36 LAB_004bfe00 (RET 8) -- WinControl's lookup, with this window's +0xa8 added and the
    // z translation forced to 0; a miss is the identity with no translation at all.
    bool GetHardpointTransform(char const* name, Transform* outXform) override;
    // slot 42 FUN_004c2d50 (RET 0xc) -- hover (0x2c / 0x2d), clicks (0x26), scroll bars (0x3e)
    // and the close (0xef02). Every message returns 0; nothing is passed to WinControl.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Event::Handler face LAB_0043d8e0 -- true.
    bool OnEvent(unsigned msgID) override;

    // FUN_004c1a10 (RET 4) -- clamp to the quantity bar's range, format with thousands commas
    // into the quantity text, store in +0x364.
    void SetQuantity(int newQuantity);
    // FUN_004c1ae0 (RET 4) -- 1 closed, 2 browsing, 3 quantity panel; 4 is 3 re-entered after the
    // other side changed its offer (the "insufficient cargo space" line when the chosen quantity
    // no longer fits).
    void SetMode(int newMode);
    // FUN_004c2220 (RET 4) -- IClient slot 105: the other player offered Item.
    void AddTargetItem(EquipDesc const* item);
    // FUN_004c2380 (RET 4) -- IClient slot 106: the other player took Item back.
    void RemoveTargetItem(EquipDesc const* item);
    // FUN_004c2510 (RET 4) -- IClient slot 101: the other player's ship.
    void SetTarget(unsigned objectID);
    // FUN_004c2620 (RET 4) -- the other player's "accepted" text: ids 0x759 green / 0x75a red.
    void SetTargetAccepted(unsigned char accepted);
    // FUN_004c2690 (RET 4) -- the same for the local player's text (+0x410).
    void SetPlayerAccepted(unsigned char accepted);
    // FUN_004c2700 (RET 4) -- IClient slot 104: CTradeEquipList::SetMoney (FUN_004bf620) inlined
    // on the other player's list, without its return value.
    void SetTargetMoney(int money);
    // FUN_004c2800 (RET 8) -- open or close List's info card (the player's +0x338 or the other
    // player's +0x330); List's select mode follows bShow.
    void ShowInfoCard(CTradeEquipList* list, unsigned char show);

    CTradeEquipList* m_TargetList;       // +0x330 "hp_target_inventory_list" (5 rows, card, no hl)
    CTradeEquipList* m_CenterList;       // +0x334 "hp_center_inventory_list" (5 rows, no card, hl)
    CTradeEquipList* m_PlayerList;       // +0x338 "hp_player_inventory_list" (5 rows, card, hl)
    CTradeEquipListLine* m_QuantityLine; // +0x33c the item row of the quantity panel (no owner)
    CWinControl* m_TradeClose;            // +0x340 "m_TradeClose" -- TRADE_closeinterfacex, hp_tradecancel
    unsigned m_Field344;                 // +0x344 ctor 0 (FUN_004bfb60); no other access in 004bfb60..004c3908
    CWinControl* m_QuantityTitle;         // +0x348 "QuantTitTxt"
    CScrollControl* m_QuantityBar;        // +0x34c "QuantScrollBar"
    CWinControl* m_QuantityFrame;         // +0x350 "QuantFrame"
    CWinControl* m_QuantityAccept;        // +0x354 "QuantAccept"
    CWinControl* m_QuantityReject;        // +0x358 "QuantReject"
    CNNTextControl* m_QuantityText;       // +0x35c "QuantText"
    unsigned char m_QuantityTyped;      // +0x360 a digit was typed since the panel opened
    unsigned char Pad361[3];
    int m_Quantity;                      // +0x364
    CWinControl* m_PlayerCardFrame;       // +0x368 "PICFrame"
    CWinControl* m_PlayerCardClose;       // +0x36c "PICClose"
    CShipViewControl* m_PlayerCardModel;  // +0x370 "PICModel"
    CWinControl* m_PlayerCardTitle;       // +0x374 "PICTitle"
    CRichTextWin* m_PlayerCardInfo;       // +0x378 "PICInfo"
    CWinControl* m_TargetCardFrame;       // +0x37c "TICFrame"
    CWinControl* m_TargetCardClose;       // +0x380 "TICClose"
    CShipViewControl* m_TargetCardModel;  // +0x384 "TICModel"
    CWinControl* m_TargetCardTitle;       // +0x388 "TICTitle"
    CRichTextWin* m_TargetCardInfo;       // +0x38c "TICInfo"
    int m_Mode;                          // +0x390
    unsigned m_Field394;                 // +0x394 never accessed in 004bfb60..004c3908 (not even by the ctor)
    CWinControl* m_PlayerName;            // +0x398 "m_PlayerName"
    CWinControl* m_TargetName;            // +0x39c "m_TargetName"
    CWinControl* m_TitleFrame;            // +0x3a0 "m_TitleFrame"
    CWinControl* m_TitleArrow;            // +0x3a4 "m_TitleArrow"
    CWinControl* m_TitleText;             // +0x3a8 "m_TitleText"
    unsigned m_Field3ac;                 // +0x3ac ctor 0 (FUN_004bfb60); no other access
    unsigned m_Field3b0;                 // +0x3b0 ctor 0 (FUN_004bfb60); no other access
    CWinControl* m_PlayerCargoText;       // +0x3b4 "m_PlayerCargoText"
    CNNStaticControl* m_PlayerCargoFull;  // +0x3b8 "PlayerCargoBarFull" -- TRADE_cargofull
    CWinControl* m_PlayerCargoEmpty;      // +0x3bc second "PlayerCargoBarFull" -- TRADE_cargoempty
    double m_PlayerCargoUsed;            // +0x3c0
    int m_PlayerNanobots;                // +0x3c8
    int m_PlayerNanobotLimit;            // +0x3cc (-1 -> 50000000)
    int m_PlayerBatteries;               // +0x3d0
    int m_PlayerBatteryLimit;            // +0x3d4 (-1 -> 50000000)
    CWinControl* m_TargetCargoText;       // +0x3d8 "m_TargetCargoText"
    CNNStaticControl* m_TargetCargoFull;  // +0x3dc "TargetCargoBarFull" -- TRADE_cargofull
    CWinControl* m_TargetCargoEmpty;      // +0x3e0 second "TargetCargoBarFull" -- TRADE_cargoempty
    unsigned m_Field3e4;                 // +0x3e4 never accessed: alignment gap before the double at +0x3e8
    double m_TargetCargoUsed;            // +0x3e8
    double m_TargetHoldSize;             // +0x3f0
    int m_TargetNanobots;                // +0x3f8
    int m_TargetNanobotLimit;            // +0x3fc (-1 -> 50000000)
    int m_TargetBatteries;               // +0x400
    int m_TargetBatteryLimit;            // +0x404 (-1 -> 50000000)
    int m_NanobotsOffered;               // +0x408
    int m_BatteriesOffered;              // +0x40c
    CNNTextControl* m_PlayerAcceptedText; // +0x410 "m_PlayerAcceptedText"
    CNNTextControl* m_TargetAcceptedText; // +0x414 "m_TargetAcceptedText"
    unsigned char m_Byte418;             // +0x418 ctor 0 (FUN_004bfb60); no other access
    unsigned char m_Byte419;             // +0x419 ctor 0 (FUN_004bfb60); no other access
    unsigned char Pad41a[2];
    CWinControl* m_AcceptTradeFrame;      // +0x41c "m_AcceptTradeFrame"
    CWinControl* m_AcceptTradeText;       // +0x420 "m_AcceptTradeText"
    CTradeEquipListLine* m_SelectedLine; // +0x424 the row the quantity panel was opened from
    EquipDesc* m_SelectedItem;           // +0x428 its item (a node of that row's list)
    unsigned m_TargetObjectID;           // +0x42c ctor -1
    unsigned m_TargetOwnerPlayer;        // +0x430 the other ship's CSimple +0xb4
    unsigned char m_HUDTargetWasExpanded; // +0x434 DAT_00674b04 +0x4d0 when the window opened
    unsigned char m_HUDStatusWasExpanded; // +0x435 DAT_00674aa0 +0x4d0 when the window opened
    unsigned char Pad436[2];
    CShip* m_PlayerShip;                 // +0x438 set by Create; the port looks it up again in SetMode
    CShip* m_TargetShip;                 // +0x43c set by SetTarget; the port looks it up again in SetMode

private:
    CNNTrade(CNNTrade const&) = delete;
    CNNTrade& operator=(CNNTrade const&) = delete;
};

static_assert(sizeof(CNNTrade) == 0x440, "retail NN_Trade is 0x440 bytes (operator_new 0x004c381c)");
static_assert(offsetof(CNNTrade, m_TargetList) == 0x330, "NN_Trade +0x330");
static_assert(offsetof(CNNTrade, m_Quantity) == 0x364, "NN_Trade +0x364");
static_assert(offsetof(CNNTrade, m_Mode) == 0x390, "NN_Trade +0x390");
static_assert(offsetof(CNNTrade, m_PlayerCargoUsed) == 0x3c0, "NN_Trade +0x3c0");
static_assert(offsetof(CNNTrade, m_TargetCargoUsed) == 0x3e8, "NN_Trade +0x3e8");
static_assert(offsetof(CNNTrade, m_PlayerAcceptedText) == 0x410, "NN_Trade +0x410");
static_assert(offsetof(CNNTrade, m_SelectedItem) == 0x428, "NN_Trade +0x428");
static_assert(offsetof(CNNTrade, m_TargetShip) == 0x43c, "NN_Trade +0x43c");

// DAT_006724b4 -- the open trade window: set by the ctor, cleared by the dtor. Read at
// 0x0045a15f, 0x0045cd37/0x0045cd57, 0x004e28ce/0x004e2914/0x004e497d (HUD_Target) and by the
// IClient trade slots 0x005a5fdc..0x005a61ad.
extern CNNTrade* g_NNTrade;

// DAT_006724b4 != 0.
bool NNTradeIsOpen();
