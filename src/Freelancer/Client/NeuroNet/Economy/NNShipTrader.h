// The ship dealer of a base: up to three ships the base market sells, each with its icon, name,
// class and price, and the player's current ship; picking one shows it in the 3D view with its
// three info panes.
//
// RTTI NN_ShipTrader : WinControl, Event::Handler.
//
// Retail: freelancer.exe, class NN_ShipTrader (004b7440..004b9850).

#pragma once

// RTTI .?AVNN_ShipTrader@@ : WinControl, Event::Handler (COL 0x005ebd9c; the IDataViewOwner face
// at +0x7c has COL 0x005ebdb0). operator_new(0x448) (0x004b9738).
// WINFACTORY<NN_ShipTrader> DAT_006722d0 "NN_ShipTrader": static init LAB_004b7410 (ctor
// FUN_004b96b0, atexit LAB_004b7430 -> FUN_00579380); Create FUN_004b9720 (the ctor inlined).
//
// vftable 0x005d593c -- WinControl's with these overrides:
//   0 FUN_004b97e0 scalar deleting dtor (FUN_004b9800), 9 FUN_004b7440 Create, 11 FUN_004b93d0
//   Update, 13 LAB_004b9260 Draw, 20 LAB_004b89a0 KeyEvent, 42 LAB_004b85f0 SetProperty.
// IDataViewOwner face +0x7c: vftable 0x005d5930 (WinControl's LAB_0053aaa0 / FUN_0053e4a0).
// Event::Handler face +0x32c: vftable 0x005d5928, slot 0 LAB_004b9370.
//
// The window lists at most three ships the base market sells (market category 3, ship
// packages), each with its icon, name, class and price, and the player's current ship; picking
// one shows it in the 3D view with its three info panes. Every member is set by Create.

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <stdint.h>

struct CGoodInfo;
class CRichTextWin;
class CShipViewControl;

// CNNShipTrader::m_RowStatus values.
enum ShipTraderRowStatus
{
    SHIP_ROW_BUYABLE = 0,
    SHIP_ROW_RANK_TOO_LOW = 1,        // single player only (IDS 0x61b with the level)
    SHIP_ROW_REPUTATION_TOO_LOW = 2   // IDS 0x61c
};

class CNNShipTrader : public CWinControl, public CEventHandler
{
public:
    // Inlined into FUN_004b9720.
    CNNShipTrader();
    // FUN_004b9800.
    ~CNNShipTrader() override;

    // slot 9 FUN_004b7440 (RET 8) -- the market's ships and every control; Win3D's Create last.
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 FUN_004b93d0 -- the children, then RefreshRows when the player's rank level moved.
    void Update() override;
    // slot 13 LAB_004b9260 -- the row frames' layers, the two frame columns, WinControl's Draw and
    // the drag rotation of the 3D ship.
    void Draw() override;
    // slot 20 LAB_004b89a0 (RET 8) -- Escape closes the window; returns false.
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    // slot 42 LAB_004b85f0 (RET 0xc) -- clicks (0x26 / 0x27), hover (0x2c / 0x2d), close (0x4e).
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Event::Handler face LAB_004b9370 (RET 4) -- USER_STACKABLE_CANCEL (0x10) closes the window.
    bool OnEvent(unsigned msgID) override;

    // FUN_004b8a00 (RET 4) -- select a row (0..RowCount-1), -2 for the current ship.
    void SelectRow(int row);
    // FUN_004b93f0 -- every row's rank / reputation status, the rows sorted by status, the row
    // controls refilled.
    void RefreshRows();

private:
    CWinControl* m_CancelButton;        // +0x330 "ShipTraderCancelButton"
    CWinControl* m_NameFrames[3];       // +0x334 "ShipTraderShipNameFrame%d"
    CWinControl* m_NameIconFrames[3];   // +0x340 "ShipTraderShipNameIconFrame%d"
    CWinControl* m_ShipMeshes[3];       // +0x34c "ShipTraderShipMesh%d" (only with a ship good)
    CWinControl* m_ShipNames[3];        // +0x358 "ShipTraderShipName%d"
    CWinControl* m_ShipPrices[3];       // +0x364 "ShipTraderShipPrice%d"
    CShipViewControl* m_ShipView;       // +0x370 "ShipTrader3DShip"
    CRichTextWin* m_InfoFacts;          // +0x374 "ShipInfoCard_Facts"
    CRichTextWin* m_InfoStats;          // +0x378 "ShipInfoCard_Stats"
    CRichTextWin* m_InfoValues;         // +0x37c "ShipInfoCard_Values"
    CWinControl* m_BuyButton;           // +0x380 "ShipTraderBuyButton"
    CWinControl* m_ViewName;            // +0x384 "ShipTraderViewName"
    CWinControl* m_ViewClass;           // +0x388 "ShipTraderViewClass"
    CWinControl* m_BuyText;             // +0x38c "ShipTraderBuytext"
    CWinControl* m_PlayerCash;          // +0x390 "m_PlayerCash"
    CWinControl* m_WelcomeText;         // +0x394 "m_WelcomeText"
    CWinControl* m_WelcomeLine;         // +0x398 "m_WelcomeLine"
    CWinControl* m_WelcomeHelp;         // +0x39c "m_WelcomeHelp"
    CWinControl* m_ErrorHelp;           // +0x3a0 "m_ErrorHelp"
    int m_PlayerWorth;                 // +0x3a4 credits + loadout resale + ship resale
    int m_RowPrices[3];                // +0x3a8 hull price + addon prices
    CGoodInfo const* m_RowPackages[3];  // +0x3b4 the package good (null when unknown)
    unsigned m_RowGoodIDs[3];          // +0x3c0 the market entry's good id
    int m_RowCount;                    // +0x3cc market ships, at most 3
    int m_Selected;                    // +0x3d0 -1 none, -2 the current ship
    int m_Hovered;                     // +0x3d4 -1 none
    CWinControl* m_CurrentShipButton;   // +0x3d8 "ShipTraderCurrentShip" (null without a ship)
    CWinControl* m_CurrentShipFrame;    // +0x3dc "ShipTraderCurrentShipFrame"
    CWinControl* m_CurrentShipMesh;     // +0x3e0 "ShipTraderCurrentShipMesh"
    unsigned char m_DragStart;        // +0x3e4 the next drag starts a rotation
    int m_CurrentShipClass;            // +0x3e8 Archetype::Ship::ShipClass, 0..3
    int m_RowShipClasses[3];           // +0x3ec
    float m_BaseFeeling;               // +0x3f8 CNNDealer::GetBaseFactionFeeling
    int m_RowStatus[3];                // +0x3fc 0 buyable, 1 rank too low (single player), 2 rep
    int m_RowRequiredLevels[3];        // +0x408 ftol(market minLevel)
    int m_RowIndices[3];               // +0x414 the row's market order
    int m_RankLevel;                   // +0x420 the rank level RefreshRows used
    char const* m_RowMeshPaths[3];     // +0x424 the ship good's m_ItemIcon
    int m_RowNameIDs[3];               // +0x430 Archetype::Ship::IdsName
    CWinControl* m_RowClassTexts[3];    // +0x43c "ShipTraderShipClass%d"

private:
    // Retail indexes the row arrays with Selected == -2 in SelectRow (0x004b8f29) and so reads
    // the dwords 8 bytes before the array; with retail's layout this reads the same fields.
    int RowDword(size_t arrayOffset, int index) const;

    struct LayoutCheck;

    CNNShipTrader(CNNShipTrader const&) = delete;
    CNNShipTrader& operator=(CNNShipTrader const&) = delete;
};

static_assert(sizeof(CNNShipTrader) == 0x448, "retail NN_ShipTrader is 0x448 bytes (operator_new 0x004b9738)");
struct CNNShipTrader::LayoutCheck
{
    static_assert(offsetof(CNNShipTrader, m_CancelButton) == 0x330, "NN_ShipTrader +0x330");
    static_assert(offsetof(CNNShipTrader, m_ShipView) == 0x370, "NN_ShipTrader +0x370");
    static_assert(offsetof(CNNShipTrader, m_PlayerWorth) == 0x3a4, "NN_ShipTrader +0x3a4");
    static_assert(offsetof(CNNShipTrader, m_RowCount) == 0x3cc, "NN_ShipTrader +0x3cc");
    static_assert(offsetof(CNNShipTrader, m_DragStart) == 0x3e4, "NN_ShipTrader +0x3e4");
    static_assert(offsetof(CNNShipTrader, m_BaseFeeling) == 0x3f8, "NN_ShipTrader +0x3f8");
    static_assert(offsetof(CNNShipTrader, m_RankLevel) == 0x420, "NN_ShipTrader +0x420");
    static_assert(offsetof(CNNShipTrader, m_RowClassTexts) == 0x43c, "NN_ShipTrader +0x43c");
};
