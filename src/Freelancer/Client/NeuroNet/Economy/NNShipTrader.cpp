// The ship dealer window: Create, the ship rows and info panes, the update, drawing, key input
// and property handling. See NNShipTrader.h.
//
// Retail: freelancer.exe, class NN_ShipTrader.

#include "NNShipTrader.h"

#include "Core/Player.h" // GetPlayerShipArchetypeIDRetail, GetPlayerCreditsRetail,
                                    // GetPlayerEquipDescListRetail, GetPlayerRankLevelRetail
#include "BaseMarket.h"     // GetClientLocationBaseMarket (FUN_0043a510) and the market
#include "Interface/EventHandler.h"   // CEventHandler::PushCancelHandler (FUN_00576360)
#include "Common/Fonts/IDsRdl.h"                // LoadIDsIntoRdl (FUN_0057da40), RdlAppendNode
#include "Common/Fonts/IDsStrings.h"            // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/Mouse.h"          // GetClientMouseButtons (DAT_00616850)
#include "GameFlow/LocationController.h"     // GetClientLocationCurrentBase (DAT_0066873c),
                                    // GetClientCurrentBaseStridName (FUN_0043bbe0)
#include "Common/MiscUtil.h"              // FormatGroupedNumber (FUN_004779a0)
#include "NNDealer.h"              // CNNDealer::GetBaseFactionFeeling (FUN_00483df0)
#include "GameFlow/NavBar.h"                // NavBarCloseService (FUN_004424f0), NavBarShowDealerTab
                                    // (FUN_00442850), NavBarOpenDealer (FUN_004421a0)
#include "NNInventory.h"           // resale values
#include "Interface/Controls/NNTextControl.h"        // CNNTextControl::GetFontString (+0x334)
#include "Interface/Controls/TextScratch.h"        // DAT_0066dc60 / DAT_0066fc60 / DAT_006119f8
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Interface/Win3D.h"                  // Win3DFindByName, CWin3D::DeleteTree, Win3DGetMouseRay
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"          // WireControlsJoinColumn (FUN_005a4b50)
#include "NeuroNet/Chat/ChatInit.h"        // ChatTextStyle
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNStaticControl.h"

#include "Common/Archetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/GoodList.h"
#include "Common/CmnMisc.h"            // SinglePlayer
#include "Resources/StringIDs.h"

#include <list>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

// Retail DAT_006722d0 -- WINFACTORY<NN_ShipTrader> static (LAB_004b7410 -> FUN_004b96b0; Create
// FUN_004b9720; atexit LAB_004b7430 -> FUN_00579380).
CWinfactory<CNNShipTrader> g_NNShipTraderFactory("NN_ShipTrader");

// Helpers local to this file.
namespace
{
    char const g_ShipTraderMesh[] = "Interface\\NeuroNet\\Inventory\\INV_biginforcard.cmp";
    char const g_ShipTraderCloseMesh[] = "Interface\\NeuroNet\\Inventory\\X.3db";
    char const g_WelcomeLineMesh[] = "Interface\\NeuroNet\\Inventory\\partitionline.3db";

    // DAT_00611f78 -- the class captions of Archetype::Ship::ShipClass 0..3 (read only by this
    // window: 0x004b79ca, 0x004b808d, 0x004b8be7, 0x004b8fd2, 0x004b95b1).
    int g_ShipTraderClassIDs[4] = {0x39b, 0x39c, 0x39d, 0x39e};

    uintptr_t PointerArg(void const* pointer)
    {
        return reinterpret_cast<uintptr_t>(pointer);
    }

    // The TextControl idiom after m_WelcomeText / m_WelcomeHelp / m_ErrorHelp (0x004b8208, 0x004b82ee,
    // 0x004b8430): the label's Font::String (+0x334) goes multi-line and drops its layout, unless
    // it already is.
    void MakeMultiLine(CWinControl* control)
    {
        FontString* const text = static_cast<CNNTextControl*>(control)->GetFontString();
        if (text->m_MultiLine != 1)
        {
            text->m_MultiLine = 1; // +0x30
            text->m_LayoutGen = 0;  // +0x28
        }
    }

    // A style node (0x9ca4) and the ids text -- the three info panes of SelectRow.
    void BuildInfoText(RenderDisplayList& text, int ids)
    {
        {
            CStyleNode style(TEXT_STYLE_BODY);
            RdlAppendNode(text, style.Clone());
        }
        LoadIDsIntoRdl((unsigned)ids, text); // result not read
    }
} // namespace

CNNShipTrader::CNNShipTrader()
{
    // Inlined into FUN_004b9720 (0x004b9759). Nothing else is written before Create.
}

CNNShipTrader::~CNNShipTrader()
{
    // FUN_004b9800; the base destructors do all of it.
}

int CNNShipTrader::RowDword(size_t arrayOffset, int index) const
{
    int value = 0;
    unsigned char const* const bytes = reinterpret_cast<unsigned char const*>(this);
    memcpy(&value, bytes + arrayOffset + (ptrdiff_t)index * 4, sizeof(value));
    return value;
}

bool CNNShipTrader::Create(CWin3D* newParent, void* data)
{
    // FUN_004b7440 (RET 8). The ships (category 3) of the player's base market.
    ClientMarket const* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    std::list<ClientMarketGood const*> ships;
    m_RowCount = ClientMarketCollectCategory(market, &ships, 3);
    if (m_RowCount == 0)
        return false;

    m_Hovered = -1;
    m_Selected = -1;
    m_DragStart = 1;
    SetMesh(g_ShipTraderMesh, 0); // slot 38
    m_HalfExtents.x = 0.66f;      // +0xb4
    m_HalfExtents.y = 0.64f;
    m_HalfExtents.z = 0.0f;
    m_HitOffset.x = 0.64f;        // +0xc0
    m_HitOffset.y = -0.27f;
    m_HitOffset.z = 0.0f;

    {
        Vector const position = {1.25f, -0.04f, 0.0f};
        Vector const half = {0.02f, 0.02f, 0.0f};
        m_CancelButton = CreateButtonControl("ShipTraderCancelButton", g_ShipTraderCloseMesh, nullptr,
                                           "ui_select_item", nullptr, &position, nullptr, &half, 0,
                                           0, 0, 0, IDS_DIALOG_CANCEL, 0, 0);
    }

    // At most three rows.
    if (m_RowCount > 3)
        m_RowCount = 3;

    char name[64];
    wchar_t priceText[0x100];
    std::list<ClientMarketGood const*>::const_iterator node = ships.begin();
    for (int row = 0; row < m_RowCount; ++row)
    {
        int nameIDs = 0;   // [ESP+0x24]
        int price = 0;     // [ESP+0x20]
        unsigned const goodID = (*node)->info.goodID; // the entry's +0x00
        m_RowGoodIDs[row] = goodID;
        CGoodInfo const* const package = GoodList::FindByID(goodID);
        m_RowPackages[row] = package;
        m_RowShipClasses[row] = 0;
        if (package != nullptr)
        {
            // Neither the hull good nor its ship is null-tested, as in retail.
            CGoodInfo const* const hull = GoodList::FindByID(package->m_HullGoodID); // +0x90
            Archetype::CShipArchetype const* const ship = Archetype::GetShip(hull->m_ShipArchID); // +0x54
            m_RowShipClasses[row] = ship->m_ShipClass; // +0xf8
            if (m_RowShipClasses[row] < 0 || m_RowShipClasses[row] >= 4)
                m_RowShipClasses[row] = 0;

            nameIDs = ship->m_IDsName; // +0x14
            price = (int)ClientMarketGetPrice(market, hull->m_ID);

            // Plus every addon of the package (GoodInfo +0x94) that is a good:
            // ftol(price * health) * count.
            for (std::vector<EquipDesc>::const_iterator it = package->m_AddonLow.begin();
                 it != package->m_AddonLow.end(); ++it)
            {
                unsigned const addonGood = Arch2Good(it->m_ArchID);
                if ((addonGood & 0x3fffffff) == 0)
                    continue;
                int const unit = (int)(
                    (double)ClientMarketGetPrice(market, addonGood) *
                    (double)it->m_Health);
                price += it->m_Count * unit;
            }

            GoodInfoList const* const goods = GoodListGet();
            CGoodInfo const* shipGood = nullptr;
            if (goods != nullptr)
                shipGood = goods->FindByShipArch(hull->m_ShipArchID);
            if (shipGood != nullptr)
            {
                sprintf(name, "ShipTraderShipMesh%d", row);
                Vector const position = {
                    0.277f,
                    (float)(0.13f - (double)row * 0.068f),                            
                    -1.288f};
                Vector const half = {0.036f, 0.041f, 0.0f};
                Vector const zero = {0.0f, 0.0f, 0.0f};
                m_ShipMeshes[row] = CreateStaticControl(name, shipGood->m_ItemIcon.m_Value, &position, nullptr,
                                                      &half, 0, 0, 0, 1, 1, 1, 1, 0x50, 0, 0, &zero);
                m_ShipMeshes[row]->ClearFlags(WIN3D_PICKABLE);
                m_RowMeshPaths[row] = shipGood->m_ItemIcon.m_Value; // +0x78
            }
        }

        // The row offset is stored as a float first.
        float const rowStep = (float)((double)row * 0.068f);
        float const frameY = (float)(-0.2f - (double)rowStep); // DAT_005d58c8
        {
            sprintf(name, "ShipTraderShipNameIconFrame%d", row);
            Vector const position = {0.916f, frameY, 0.0f};
            Vector const half = {0.035f, 0.0335f, 0.0f};
            m_NameIconFrames[row] = CreateWireButtonControl(name, "ui_select_item", &position, &half, 0,
                                                          0, 0, 0, 0);
        }

        {
            sprintf(name, "ShipTraderShipNameFrame%d", row);
            Vector const position = {1.098f, frameY, 0.0f};
            Vector const half = {0.138f, 0.034f, 0.0f};
            m_NameFrames[row] = CreateWireButtonControl(name, "ui_select_item", &position, &half, 0, 0,
                                                      0, 0, 0);
        }

        {
            sprintf(name, "ShipTraderShipName%d", row);
            Vector const position = {
                0.97f, (float)(-0.167f - (double)rowStep), 0.0f}; // DAT_005d5890
            m_ShipNames[row] = CreateTextControl(name, "ItemName", &position, nullptr, 0.264f, 0.03f,
                                               1.6f, (unsigned)nameIDs, FONT_ALIGN_START, 0, 1);
            m_RowNameIDs[row] = nameIDs;
        }

        // The class; its y is kept for the price.
        float const classY = (float)(-0.195f - (double)rowStep); // DAT_005d5874
        {
            sprintf(name, "ShipTraderShipClass%d", row);
            Vector const position = {0.97f, classY, 0.0f};
            m_RowClassTexts[row] = CreateTextControl(
                name, "ItemName", &position, nullptr, 0.15f, 0.03f, 1.6f,
                (unsigned)g_ShipTraderClassIDs[m_RowShipClasses[row]], FONT_ALIGN_START, 0, 1);
        }

        // The price is created with the name's ids (as in retail), then given the formatted price.
        {
            sprintf(name, "ShipTraderShipPrice%d", row);
            Vector const position = {1.078f, classY, 0.0f};
            m_ShipPrices[row] = CreateTextControl(name, "ItemName", &position, nullptr, 0.153f, 0.03f,
                                                1.6f, (unsigned)nameIDs, FONT_ALIGN_END, 0, 1);
            FormatGroupedNumber(priceText, price, -1); // FUN_004779a0
            m_ShipPrices[row]->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(priceText), 0);
        }

        m_RowPrices[row] = price;
        ++node;
    }

    // The 3D view.
    {
        Vector const rotSpeed = {0.0f, 0.0f, 0.0f};
        Vector const viewOffset = {0.005f, 0.078f, -1.288f};
        Vector const ypr = {0.0f, 0.0f, 0.0f};
        Vector const viewSize = {0.18f, -0.162f, 0.0f};
        unsigned const rectColor = 0xffffdc0c; // bytes 0c dc ff ff
        unsigned const wireColor = 0xffffffff;
        m_ShipView = CreateShipViewControl(
            "ShipTrader3DShip", &rotSpeed, &viewOffset, &ypr, &viewSize, nullptr, false, false,
            &rectColor, &wireColor);
    }

    {
        Vector const position = {0.647f, -0.031f, 0.0f};
        m_ViewName = CreateTextControl("ShipTraderViewName", "PageHeader", &position, nullptr, 0.367f,
                                     0.03f, 1.6f, 0, FONT_ALIGN_CENTER, 0, 0);
    }
    {
        Vector const position = {0.647f, -0.07f, 0.0f};
        m_ViewClass = CreateTextControl("ShipTraderViewClass", "SubHeader", &position, nullptr,
                                      0.367f, 0.03f, 1.6f, 0, FONT_ALIGN_CENTER, 0, 0);
    }

    {
        Vector const position = {0.642f, -0.472f, 0.0f};
        Vector const half = {0.15f, 0.026f, 0.0f};
        m_BuyButton = CreateWireButtonControl("ShipTraderBuyButton", "ui_select_item", &position, &half,
                                            0, 0, IDS_TIP_SELECT_SHIP_PURCHASE_PROCEED_EQUIPMENT, 0, 0);
    }
    {
        Vector const position = {0.64f, -0.465f, 0.0f};
        m_BuyText = CreateTextControl("ShipTraderBuytext", "ButtonText", &position, nullptr, 0.198f,
                                    0.03f, 1.6f, IDS_SELECT_SHIP, FONT_ALIGN_CENTER, 0, 0);
    }

    {
        Vector const offset = {-0.42f, -0.164f, -1.0f};
        m_InfoFacts = CreateRichTextWin("ShipInfoCard_Facts", 0.4f, 0.2f, &offset, true);
    }
    {
        Vector const offset = {0.01f, -0.164f, -1.0f};
        m_InfoStats = CreateRichTextWin("ShipInfoCard_Stats", 0.24f, 0.2f, &offset, true);
    }
    {
        Vector const offset = {0.27f, -0.164f, -1.0f};
        m_InfoValues = CreateRichTextWin("ShipInfoCard_Values", 0.14f, 0.2f, &offset, true);
    }

    {
        Vector const position = {0.23f, -0.137f, 0.0f};
        m_PlayerCash = CreateTextControl("PlayerCash", "Normal", &position, nullptr, 0.413f, 0.03f,
                                       1.6f, 0, FONT_ALIGN_CENTER, 0, 0);
        wchar_t cashText[0x100];
        FormatGroupedNumber(cashText, (int)GetPlayerCreditsRetail(), IDS_CREDITS_DOLLAR); // FUN_004c4ce0
        m_PlayerCash->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(cashText), 0);
    }

    // The title (not kept).
    {
        Vector const position = {1.07f, -0.085f, 0.0f};
        CreateTextControl("ShipTraderTitle", "PageHeader", &position, nullptr, 0.422f, 0.03f, 1.6f,
                          IDS_DEALER_SHIPS, FONT_ALIGN_CENTER, 0, 0);
    }

    // The player's current ship.
    m_CurrentShipButton = nullptr;
    m_CurrentShipFrame = nullptr;
    unsigned const playerShipArchID = GetPlayerShipArchetypeIDRetail(); // FUN_004c3e10
    if (playerShipArchID != 0)
    {
        {
            Vector const position = {0.235f, -0.085f, 0.0f};
            CreateTextControl("ShipTraderCurrentShipText", "PageHeader", &position, nullptr, 0.41f,
                              0.03f, 1.6f, IDS_PLAYER_SHIP, FONT_ALIGN_CENTER, 0, 0);
        }
        Archetype::CShipArchetype const* const ship = Archetype::GetShip(playerShipArchID);
        if (ship != nullptr)
        {
            GoodInfoList const* const goods = GoodListGet();
            if (goods != nullptr)
            {
                CGoodInfo const* const shipGood = goods->FindByShipArch(playerShipArchID);
                if (shipGood != nullptr)
                {
                    Vector const position = {-0.557f, 0.13f, -1.288f};
                    Vector const half = {0.035f, 0.041f, 0.0f};
                    Vector const zero = {0.0f, 0.0f, 0.0f};
                    m_CurrentShipMesh = CreateStaticControl("ShipTraderCurrentShipMesh",
                                                          shipGood->m_ItemIcon.m_Value, &position, nullptr,
                                                          &half, 0, 0, 0, 1, 1, 1, 1, 0x50, 0, 0,
                                                          &zero);
                    m_CurrentShipMesh->ClearFlags(WIN3D_PICKABLE);
                }
            }

            {
                Vector const position = {0.082f, -0.2f, 0.0f};
                Vector const half = {0.035f, 0.0335f, 0.0f};
                m_CurrentShipButton = CreateWireButtonControl("ShipTraderCurrentShip",
                                                            "ui_item_select", &position, &half, 0, 0,
                                                            0, 0, 0);
            }
            {
                Vector const position = {0.264f, -0.2f, 0.0f};
                Vector const half = {0.138f, 0.034f, 0.0f};
                m_CurrentShipFrame = CreateWireButtonControl("ShipTraderCurrentShipFrame",
                                                           "ui_item_select", &position, &half, 0, 0,
                                                           0, 0, 0);
            }

            // The name (not kept).
            {
                Vector const position = {0.135f, -0.167f, 0.0f};
                CreateTextControl("ShipTraderCurrentShipName", "ItemName", &position, nullptr, 0.26f,
                                  0.03f, 1.6f, (unsigned)ship->m_IDsName, FONT_ALIGN_START, 0, 1);
            }

            // The class (not kept).
            m_CurrentShipClass = ship->m_ShipClass; // +0xf8
            if (m_CurrentShipClass < 0 || m_CurrentShipClass >= 4)
                m_CurrentShipClass = 0;
            {
                Vector const position = {0.135f, -0.198f, 0.0f};
                CreateTextControl("ShipTraderCurrentShipClass", "ItemName", &position, nullptr,
                                  0.146f, 0.03f, 1.6f,
                                  (unsigned)g_ShipTraderClassIDs[m_CurrentShipClass], FONT_ALIGN_START,
                                  0, 1);
            }

            // What the market pays for it (FUN_004c6e90(arch, 1)).
            int const shipValue = NNShipResaleValue(playerShipArchID, true);
            Vector const position = {0.258f, -0.198f, 0.0f};
            CWinControl* const priceControl = CreateTextControl(
                "ShipTraderCurrentShipPrice", "ItemName", &position, nullptr, 0.14f, 0.03f, 1.6f, IDS_BLANK,
                FONT_ALIGN_END, 0, 1);
            wchar_t valueText[0x100];
            FormatGroupedNumber(valueText, shipValue, -1);
            priceControl->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(valueText), 0);
        }
    }

    // The view and the buy controls start hidden. Retail's FUN_0053e4a0 (a bare `RET 4`) on the
    // view is not ported.
    m_ShipView->Hide();
    m_BuyButton->Hide();
    m_BuyText->Hide();
    m_ViewName->Hide();
    m_ViewClass->Hide();

    {
        Vector const position = {0.645f, -0.061f, 0.0f};
        m_WelcomeText = CreateTextControl("WelcomeText", "SubHeader", &position, nullptr, 0.37f,
                                        0.06f, 1.6f, 0, FONT_ALIGN_CENTER, 0, 0);
        MakeMultiLine(m_WelcomeText);
    }

    {
        Vector const position = {0.0f, 0.159f, -1.288f};
        Vector const zero = {0.0f, 0.0f, 0.0f};
        m_WelcomeLine = CreateStaticControl("WelcomeLine", g_WelcomeLineMesh, &position, nullptr, &zero,
                                          0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero);
    }

    {
        Vector const position = {0.657f, -0.217f, 0.0f};
        m_WelcomeHelp = CreateTextControl("WelcomeHelp", "Normal", &position, nullptr, 0.35f, 0.06f,
                                        1.4f, IDS_SHIP_DEALER_BROWSE_HELP, FONT_ALIGN_START, 0, 0);
        MakeMultiLine(m_WelcomeHelp);
    }

    // With a base name, the title is swprintf(ids 0x477, base name, ids 0x48d) upper-cased
    // (FUN_005b74d9, the delay-loaded CharUpperW).
    int const baseNameIDs = GetClientCurrentBaseStridName(); // FUN_0043bbe0
    if (baseNameIDs != 0)
    {
        wchar_t dealer[0x40];     // [ESP+0x240]
        wchar_t baseName[0x40];   // [ESP+0x1c0]
        wchar_t format[0x40] = {}; // [ESP+0x2c0] -- retail does not test this load
        wchar_t title[0x100];     // [ESP+0x340]
        if (GetIDsStringWWithRawFallback(IDS_SHIP_DEALER, dealer, 0x40) == 0)
            dealer[0] = 0;
        if (GetIDsStringWWithRawFallback((unsigned)baseNameIDs, baseName, 0x40) == 0)
            baseName[0] = 0;
        GetIDsStringWWithRawFallback(IDS_WELCOME_TO_THE_BASE, format, 0x3f);
        swprintf(title, 0x100, format, baseName, dealer);
        CharUpperW(title);
        m_WelcomeText->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(title), 0);
    }

    {
        Vector const position = {0.657f, -0.438f, 0.0f};
        m_ErrorHelp = CreateTextControl("ErrorHelp", "Normal", &position, nullptr, 0.37f, 0.06f, 1.4f,
                                      IDS_ERR_TRADE_IN_VALUE_TOO_LOW, FONT_ALIGN_START, 0, 0);
        m_ErrorHelp->Hide();
        MakeMultiLine(m_ErrorHelp);
        unsigned char const white[4] = {0xff, 0xff, 0xff, 0xff};
        m_ErrorHelp->SetProperty(WIN_PROP_COLOUR, PointerArg(white), 1);
    }

    // What the player is worth: cash, loadout and ship at this market.
    m_PlayerWorth = (int)GetPlayerCreditsRetail();
    m_PlayerWorth += NNLoadoutResaleValue(&GetPlayerEquipDescListRetail(), nullptr, nullptr); // FUN_004c6f70
    m_PlayerWorth += NNShipResaleValue(GetPlayerShipArchetypeIDRetail(), true);              // FUN_004c6e90

    m_DrawLayer = 100;
    SetOffset(-0.64f, 0.33f, -1.288f);
    SetPosition(&m_Position);

    m_BaseFeeling = CNNDealer::GetBaseFactionFeeling(); // FUN_00483df0
    if (SinglePlayer())
        HUDMessageQueueRequestRankRefresh(); // FUN_004c55f0
    RefreshRows();

    // The ship list goes either way.
    PushCancelHandler(0); // FUN_00576360
    return CWin3D::Create(newParent, data);      // FUN_004b5060
}

void CNNShipTrader::RefreshRows()
{
    // FUN_004b93f0.
    int const level = GetPlayerRankLevelRetail(); // FUN_004c55d0
    m_RankLevel = level;
    ClientMarket const* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());

    for (int row = 0; row < m_RowCount; ++row)
    {
        unsigned const goodID = m_RowGoodIDs[row];
        m_RowIndices[row] = row;
        m_RowStatus[row] = SHIP_ROW_BUYABLE;
        float const minLevel = ClientMarketGetMinLevel(market, goodID); // FUN_00438160
        float const minRep = ClientMarketGetMinRep(market, goodID);     // FUN_004381c0
        m_RowRequiredLevels[row] = (int)minLevel;

        // A known level (0..0x3e6) below the requirement (unordered counts as below): in single
        // player the row is locked by rank and the reputation test is skipped.
        if (level >= 0 && level < 0x3e7 && (double)level < (double)minLevel)
        {
            if (SinglePlayer())
                m_RowStatus[row] = SHIP_ROW_RANK_TOO_LOW;
            continue;
        }

        // A requirement above the base feeling locks the row by reputation.
        if (minRep > m_BaseFeeling)
            m_RowStatus[row] = SHIP_ROW_REPUTATION_TOO_LOW;
    }

    // Bubble sort by status.
    bool sorted = false;
    while (!sorted)
    {
        sorted = true;
        for (int row = 0; row < m_RowCount - 1; ++row)
        {
            if (m_RowStatus[row] <= m_RowStatus[row + 1])
                continue;
            int const statusTemp = m_RowStatus[row];
            m_RowStatus[row] = m_RowStatus[row + 1];
            m_RowStatus[row + 1] = statusTemp;
            int const levelTemp = m_RowRequiredLevels[row];
            m_RowRequiredLevels[row] = m_RowRequiredLevels[row + 1];
            m_RowRequiredLevels[row + 1] = levelTemp;
            int const classTemp = m_RowShipClasses[row];
            m_RowShipClasses[row] = m_RowShipClasses[row + 1];
            m_RowShipClasses[row + 1] = classTemp;
            int const priceTemp = m_RowPrices[row];
            m_RowPrices[row] = m_RowPrices[row + 1];
            m_RowPrices[row + 1] = priceTemp;
            CGoodInfo const* const packageTemp = m_RowPackages[row];
            m_RowPackages[row] = m_RowPackages[row + 1];
            m_RowPackages[row + 1] = packageTemp;
            unsigned const goodTemp = m_RowGoodIDs[row];
            m_RowGoodIDs[row] = m_RowGoodIDs[row + 1];
            m_RowGoodIDs[row + 1] = goodTemp;
            char const* const meshTemp = m_RowMeshPaths[row];
            m_RowMeshPaths[row] = m_RowMeshPaths[row + 1];
            m_RowMeshPaths[row + 1] = meshTemp;
            int const nameTemp = m_RowNameIDs[row];
            m_RowNameIDs[row] = m_RowNameIDs[row + 1];
            m_RowNameIDs[row + 1] = nameTemp;
            int const indexTemp = m_RowIndices[row];
            m_RowIndices[row] = m_RowIndices[row + 1];
            m_RowIndices[row + 1] = indexTemp;
            sorted = false;
        }
    }

    // A locked row is drawn dimmed (property 0x33's B).
    wchar_t priceText[0x100]; // [ESP+0x1c]
    for (int row = 0; row < m_RowCount; ++row)
    {
        m_ShipMeshes[row]->SetProperty(WIN_PROP_MESH, PointerArg(m_RowMeshPaths[row]), 0);
        m_ShipNames[row]->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)m_RowNameIDs[row], 0);
        m_RowClassTexts[row]->SetProperty(
            0x1e, (uintptr_t)g_ShipTraderClassIDs[m_RowShipClasses[row]], 0);
        FormatGroupedNumber(priceText, m_RowPrices[row], -1); // FUN_004779a0
        m_ShipPrices[row]->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(priceText), 0);

        uintptr_t const locked = m_RowStatus[row] != SHIP_ROW_BUYABLE ? 1 : 0;
        unsigned char const frameColor[4] = {0x80, 0x80, 0x80, 0xff};
        m_NameFrames[row]->SetProperty(WIN_PROP_COLOUR, PointerArg(frameColor), locked);
        m_NameIconFrames[row]->SetProperty(WIN_PROP_COLOUR, PointerArg(frameColor), locked);
        unsigned char const textColor[4] = {0xc0, 0xc0, 0xc0, 0xff};
        m_ShipNames[row]->SetProperty(WIN_PROP_COLOUR, PointerArg(textColor), locked);
        m_RowClassTexts[row]->SetProperty(WIN_PROP_COLOUR, PointerArg(textColor), locked);
        m_ShipPrices[row]->SetProperty(WIN_PROP_COLOUR, PointerArg(textColor), locked);
    }
}

void CNNShipTrader::Update()
{
    // FUN_004b93d0: the children (FUN_005a17b0), then a refresh when the rank level moved.
    CWin3D::Update();
    if (GetPlayerRankLevelRetail() != m_RankLevel) // FUN_004c55d0
        RefreshRows();
}

void CNNShipTrader::Draw()
{
    // LAB_004b9260. Every child's layer: 1 for the hovered row's frames, 2 for the selected
    // row's (the second test wins), 0 otherwise.
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        child->SetDrawLayer(0);
        if (m_Hovered >= 0)
        {
            CWinControl* const control = child->AsWinControl(); // slot 2
            if (control == m_NameFrames[m_Hovered] || control == m_NameIconFrames[m_Hovered])
                child->SetDrawLayer(1);
        }
        if (m_Selected >= 0)
        {
            CWinControl* const control = child->AsWinControl();
            if (control == m_NameFrames[m_Selected] || control == m_NameIconFrames[m_Selected])
                child->SetDrawLayer(2);
        }
    }

    WireControlsJoinColumn(m_NameFrames, m_RowCount);     // FUN_005a4b50
    WireControlsJoinColumn(m_NameIconFrames, m_RowCount);
    CWinControl::Draw(); // FUN_005a0760

    // Under the mouse, a held button (DAT_00616850 & 3) drags the ship round; otherwise the next
    // drag starts afresh.
    Vector ray;
    if (!m_ShipView->HitTest(Win3DGetMouseRay(&ray))) // FUN_0059da70, slot 4
        return;

    if ((GetClientMouseButtons() & 3) != 0)
    {
        m_ShipView->DragRotate(m_DragStart != 0); // FUN_00584c80
        m_DragStart = 0;
    }
    else
    {
        m_DragStart = 1;
    }
}

bool CNNShipTrader::KeyEvent(unsigned key, unsigned char* modifiers)
{
    // LAB_004b89a0 (RET 8): a key press (bit 1) of Escape closes the window. Retail tests `this`
    // first.
    if ((*modifiers & WIN3D_KEY_PRESSED) != 0 && key == VK_ESCAPE)
    {
        NavBarCloseService(false); // FUN_004424f0(0)
        NavBarShowDealerTab();     // FUN_00442850
        CWin3D::DeleteTree(this);
    }
    return false;
}

intptr_t CNNShipTrader::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_004b85f0 (RET 0xc). B is not read; nothing goes to WinControl's SetProperty.
    (void)b;
    CWinControl* const sender = reinterpret_cast<CWinControl*>(a);
    switch (msg)
    {
    case WIN_NOTIFY_CLICK:
    {
        // caseD_26: a click.
        if (sender == m_CancelButton)
        {
            NavBarCloseService(false);
            NavBarShowDealerTab();
            CWin3D::DeleteTree(this);
            return 1;
        }
        if (sender == m_BuyButton)
        {
            // The window closes and the NavBar opens the dealer with the selected row's order.
            int const index = m_RowIndices[m_Selected];
            CWin3D::DeleteTree(this);
            NavBarOpenDealer(index); // FUN_004421a0
            return 1;
        }
        for (int row = 0; row < m_RowCount; ++row)
        {
            if (m_NameFrames[row] == sender || m_NameIconFrames[row] == sender)
            {
                SelectRow(row);
                return 1;
            }
        }
        if (sender == m_CurrentShipButton || sender == m_CurrentShipFrame)
        {
            SelectRow(-2);
            return 1;
        }
        return 0;
    }
    case WIN_NOTIFY_DOUBLE_CLICK:
    {
        // caseD_27: a double click buys a row the player can afford and is not locked out of.
        int row = 0;
        for (; row < m_RowCount; ++row)
        {
            if (m_NameFrames[row] == sender || m_NameIconFrames[row] == sender)
                break;
        }
        if (row >= m_RowCount)
            return 0;
        if (m_RowPrices[row] > m_PlayerWorth)
            return 0;
        if (m_RowStatus[row] != SHIP_ROW_BUYABLE)
            return 0;
        int const index = m_RowIndices[row];
        NavBarCloseService(false);
        NavBarShowDealerTab();
        CWin3D::DeleteTree(this);
        NavBarOpenDealer(index);
        return 1;
    }
    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
    {
        // caseD_2c / caseD_2d: hover in / out. The row's other frame (or the current ship's
        // other frame) gets the same message; a row updates Hovered (row / -1).
        int const property = msg;
        if (sender == m_CurrentShipButton)
        {
            m_CurrentShipFrame->SetProperty(property, 0, 0);
            return 0;
        }
        if (sender == m_CurrentShipFrame)
        {
            m_CurrentShipButton->SetProperty(property, 0, 0);
            return 0;
        }
        for (int row = 0; row < m_RowCount; ++row)
        {
            CWinControl* const frame = m_NameFrames[row];
            if (sender != frame && sender != m_NameIconFrames[row])
                continue;
            if (sender != frame)
                frame->SetProperty(property, 0, 0);
            if (sender != m_NameIconFrames[row])
                m_NameIconFrames[row]->SetProperty(property, 0, 0);
            m_Hovered = msg == WIN_NOTIFY_HIGHLIGHT ? row : -1;
        }
        return 0;
    }
    case WIN_PROP_CLOSE_FROM_OUTSIDE:
        // caseD_4e: close. Retail tests `this` first.
        NavBarCloseService(false);
        NavBarShowDealerTab();
        CWin3D::DeleteTree(this);
        return 0;
    default:
        return 0;
    }
}

bool CNNShipTrader::OnEvent(unsigned msgID)
{
    // LAB_004b9370 (RET 4), the Event::Handler face (this - 0x32c): USER_CANCEL closes the window.
    if (msgID != USER_STACKABLE_CANCEL)
        return false;
    NavBarCloseService(false);
    NavBarShowDealerTab();
    CWin3D::DeleteTree(this);
    return true;
}

void CNNShipTrader::SelectRow(int row)
{
    // FUN_004b8a00 (RET 4).
    m_Selected = row;

    // Only Row's frames are checked (property 0xc).
    for (int index = 0; index < m_RowCount; ++index)
    {
        uintptr_t const checked = index == row ? 1 : 0;
        m_NameFrames[index]->SetProperty(WIN_PROP_LIT, checked, 0);
        m_NameIconFrames[index]->SetProperty(WIN_PROP_LIT, checked, 0);
    }

    // The current ship's frames (not tested for null on -2).
    if (m_Selected == -2)
    {
        m_CurrentShipButton->SetProperty(WIN_PROP_LIT, 1, 0);
        m_CurrentShipFrame->SetProperty(WIN_PROP_LIT, 1, 0);
    }
    else if (m_CurrentShipButton != nullptr)
    {
        m_CurrentShipButton->SetProperty(WIN_PROP_LIT, 0, 0);
        m_CurrentShipFrame->SetProperty(WIN_PROP_LIT, 0, 0);
    }

    m_ShipView->Show();
    m_BuyButton->Show();
    m_BuyText->Show();
    m_ViewName->Show();
    m_ViewClass->Show();
    m_WelcomeText->Hide();
    m_WelcomeLine->Hide();
    m_WelcomeHelp->Hide();

    // The ship in the view and its three info ids.
    int factsIDs = 0;  // EBP
    int statsIDs = 0;  // [ESP+0x10]
    int valuesIDs = 0; // [ESP+0x14]
    if (m_Selected != -2)
    {
        CGoodInfo const* const package = m_RowPackages[row];
        if (package != nullptr)
        {
            CGoodInfo const* const hull = GoodList::FindByID(package->m_HullGoodID); // +0x90
            Archetype::CShipArchetype const* const ship = Archetype::GetShip(hull->m_ShipArchID);
            m_ShipView->LoadShip(&ship->m_Nickname, true, false); // FUN_00585a90(ship + 8, 1, 0)
            // FUN_005850f0(package + 0x94): the port's GoodInfo keeps the addons in a vector
            // (GoodList.h), so they go through an EquipDescList; LoadEquipment copies it.
            EquipDescList addons;
            addons.m_Items.assign(package->m_AddonLow.begin(), package->m_AddonLow.end());
            m_ShipView->LoadEquipment(&addons);
            m_ViewName->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)ship->m_IDsName, 0);
            m_ViewClass->SetProperty(
                0x1e, (uintptr_t)g_ShipTraderClassIDs[m_RowShipClasses[row]], 0);
            factsIDs = ship->m_IDsInfo1;  // +0xec
            statsIDs = ship->m_IDsInfo2;  // +0xf0
            valuesIDs = ship->m_IDsInfo3; // +0xf4
        }
    }
    else
    {
        Archetype::CShipArchetype const* const ship = Archetype::GetShip(GetPlayerShipArchetypeIDRetail());
        m_ShipView->LoadShip(&ship->m_Nickname, true, false);
        m_ShipView->LoadEquipment(&GetPlayerEquipDescListRetail()); // FUN_004c4060
        m_ViewName->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)ship->m_IDsName, 0);
        m_ViewClass->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)g_ShipTraderClassIDs[m_CurrentShipClass],
                               0);
        factsIDs = ship->m_IDsInfo1;
        statsIDs = ship->m_IDsInfo2;
        valuesIDs = ship->m_IDsInfo3;
    }

    {
        RenderDisplayList text;
        BuildInfoText(text, factsIDs);
        m_InfoFacts->SetScrollOrigin(0, 0); // FUN_005798b0
        m_InfoFacts->ClearContent();        // FUN_0057b370
        m_InfoFacts->AppendContent(text);   // FUN_0057b3e0
    }
    {
        RenderDisplayList text;
        BuildInfoText(text, statsIDs);
        m_InfoStats->SetScrollOrigin(0, 0);
        m_InfoStats->ClearContent();
        m_InfoStats->AppendContent(text);
        m_InfoStats->SetAutoScrollbar(false); // FUN_005799f0(0)
    }
    {
        RenderDisplayList text;
        BuildInfoText(text, valuesIDs);
        m_InfoValues->SetScrollOrigin(0, 0);
        m_InfoValues->ClearContent();
        m_InfoValues->AppendContent(text);
        m_InfoValues->SetAutoScrollbar(false);
    }

    {
        Vector const ypr = {162.581f, -71.6442f, 0.0f};
        m_ShipView->SetObjectYpr(&ypr); // FUN_00586900
        m_ShipView->SetDragYpr(&ypr);   // FUN_00585070
    }

    // Why the row cannot be bought, or the buy controls. Retail indexes the row arrays with
    // Selected even when it is -2 (the dwords 8 bytes before each array); the -2 case hides
    // everything again below.
    int const status = RowDword(offsetof(CNNShipTrader, m_RowStatus), m_Selected);
    if (status == SHIP_ROW_RANK_TOO_LOW)
    {
        // Ids 0x61b with the required rank level.
        GetIDsStringWWithRawFallback(IDS_ERR_LEVEL_TOO_LOW_TO_BUY, g_NNTextScratchA, g_NNTextScratchCapacity); // FUN_004347e0
        swprintf(g_NNTextScratchB, 0x1000, g_NNTextScratchA,
                 RowDword(offsetof(CNNShipTrader, m_RowRequiredLevels), m_Selected));
        m_ErrorHelp->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(g_NNTextScratchB), 0);
        m_ErrorHelp->Show();
        m_BuyButton->Hide();
        m_BuyText->Hide();
    }
    else if (status == SHIP_ROW_REPUTATION_TOO_LOW)
    {
        // Reputation (ids 0x61c).
        m_ErrorHelp->SetProperty(TEXT_PROP_SET_IDS, 0x61c, 0);
        m_ErrorHelp->Show();
        m_BuyButton->Hide();
        m_BuyText->Hide();
    }
    else if (RowDword(offsetof(CNNShipTrader, m_RowPrices), m_Selected) > m_PlayerWorth)
    {
        // Too expensive (ids 0x49a).
        m_ErrorHelp->SetProperty(TEXT_PROP_SET_IDS, 0x49a, 0);
        m_ErrorHelp->Show();
        m_BuyButton->Hide();
        m_BuyText->Hide();
    }
    else
    {
        // Buyable.
        m_ErrorHelp->Hide();
        m_BuyButton->Show();
        m_BuyText->Show();
    }

    // The current ship cannot be bought.
    if (m_Selected == -2)
    {
        m_BuyButton->Hide();
        m_BuyText->Hide();
        m_ErrorHelp->Hide();
    }
}
