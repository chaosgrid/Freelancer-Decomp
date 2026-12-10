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
    SHIP_ROW_REPUTATION_TOO_LOW = 2   // IDS_ERR_REPUTATION_TOO_LOW_TO_BUY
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
    CWinControl* m_CancelButton;        // "ShipTraderCancelButton"
    CWinControl* m_NameFrames[3];       // "ShipTraderShipNameFrame%d"
    CWinControl* m_NameIconFrames[3];   // "ShipTraderShipNameIconFrame%d"
    CWinControl* m_ShipMeshes[3];       // "ShipTraderShipMesh%d" (only with a ship good)
    CWinControl* m_ShipNames[3];        // "ShipTraderShipName%d"
    CWinControl* m_ShipPrices[3];       // "ShipTraderShipPrice%d"
    CShipViewControl* m_ShipView;       // "ShipTrader3DShip"
    CRichTextWin* m_InfoFacts;          // "ShipInfoCard_Facts"
    CRichTextWin* m_InfoStats;          // "ShipInfoCard_Stats"
    CRichTextWin* m_InfoValues;         // "ShipInfoCard_Values"
    CWinControl* m_BuyButton;           // "ShipTraderBuyButton"
    CWinControl* m_ViewName;            // "ShipTraderViewName"
    CWinControl* m_ViewClass;           // "ShipTraderViewClass"
    CWinControl* m_BuyText;             // "ShipTraderBuytext"
    CWinControl* m_PlayerCash;          // "PlayerCash"
    CWinControl* m_WelcomeText;         // "WelcomeText"
    CWinControl* m_WelcomeLine;         // "WelcomeLine"
    CWinControl* m_WelcomeHelp;         // "WelcomeHelp"
    CWinControl* m_ErrorHelp;           // "ErrorHelp"
    int m_PlayerWorth;                  // credits + loadout resale + ship resale
    int m_RowPrices[3];                 // hull price + addon prices
    CGoodInfo const* m_RowPackages[3];  // the package good (null when unknown)
    unsigned m_RowGoodIDs[3];           // the market entry's good id
    int m_RowCount;                     // market ships, at most 3
    int m_Selected;                     // -1 none, -2 the current ship
    int m_Hovered;                      // -1 none
    CWinControl* m_CurrentShipButton;   // "ShipTraderCurrentShip" (null without a ship)
    CWinControl* m_CurrentShipFrame;    // "ShipTraderCurrentShipFrame"
    CWinControl* m_CurrentShipMesh;     // "ShipTraderCurrentShipMesh"
    unsigned char m_DragStart;          // the next drag starts a rotation
    int m_CurrentShipClass;             // Archetype::CShipArchetype::ShipClass, 0..3
    int m_RowShipClasses[3];
    float m_BaseFeeling;                // CNNDealer::GetBaseFactionFeeling
    int m_RowStatus[3];                 // a ShipTraderRowStatus
    int m_RowRequiredLevels[3];         // the market's minimum level, as int
    int m_RowIndices[3];                // the row's market order
    int m_RankLevel;                    // the rank level RefreshRows used
    char const* m_RowMeshPaths[3];      // the ship good's ItemIcon
    int m_RowNameIDs[3];                // Archetype::CShipArchetype::IDsName
    CWinControl* m_RowClassTexts[3];    // "ShipTraderShipClass%d"

private:
    CNNShipTrader(CNNShipTrader const&) = delete;
    CNNShipTrader& operator=(CNNShipTrader const&) = delete;
};
