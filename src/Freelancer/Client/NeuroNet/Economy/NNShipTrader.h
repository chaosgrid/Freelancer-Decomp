// The ship dealer of a base: up to three ships the base market sells, each with its icon, name,
// class and price, and the player's current ship; picking one shows it in the 3D view with its
// three info panes.
//
// Retail: freelancer.exe, class NN_ShipTrader.

#pragma once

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
    SHIP_ROW_RANK_TOO_LOW = 1,        // single player only (IDS_ERR_LEVEL_TOO_LOW_TO_BUY with the level)
    SHIP_ROW_REPUTATION_TOO_LOW = 2   // IDS 0x61c
};

// Every member is set by Create.
class CNNShipTrader : public CWinControl, public CEventHandler
{
public:
    CNNShipTrader();
    ~CNNShipTrader() override;

    // The market's ships and every control; Win3D's Create last.
    bool Create(CWin3D* newParent, void* data) override;
    // The children, then RefreshRows when the player's rank level moved.
    void Update() override;
    // The row frames' layers, the two frame columns, WinControl's Draw and
    // the drag rotation of the 3D ship.
    void Draw() override;
    // Escape closes the window; returns false.
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    // Clicks and double clicks, hover, close (WIN_PROP_CLOSE_FROM_OUTSIDE).
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // USER_STACKABLE_CANCEL closes the window.
    bool OnEvent(unsigned msgID) override;

    // Select a row (0..m_RowCount-1), -2 for the current ship.
    void SelectRow(int row);
    // Every row's rank / reputation status, the rows sorted by status, the row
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
    int m_CurrentShipClass;            // +0x3e8 Archetype::CShipArchetype::ShipClass, 0..3
    int m_RowShipClasses[3];           // +0x3ec
    float m_BaseFeeling;               // +0x3f8 CNNDealer::GetBaseFactionFeeling
    int m_RowStatus[3];                // +0x3fc a ShipTraderRowStatus
    int m_RowRequiredLevels[3];        // +0x408 the market's minimum level, as int
    int m_RowIndices[3];               // +0x414 the row's market order
    int m_RankLevel;                   // +0x420 the rank level RefreshRows used
    char const* m_RowMeshPaths[3];     // +0x424 the ship good's ItemIcon
    int m_RowNameIDs[3];               // +0x430 Archetype::CShipArchetype::IDsName
    CWinControl* m_RowClassTexts[3];    // +0x43c "ShipTraderShipClass%d"

private:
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
