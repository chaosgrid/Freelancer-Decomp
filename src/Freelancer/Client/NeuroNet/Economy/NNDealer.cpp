// The dealer window: building its controls, the update, the market list with its sorting, the
// buy limits and the ship purchase. See NNDealer.h.
//
// Retail: freelancer.exe, class NN_Dealer.

#include "NNDealer.h"

#include "BaseMarket.h"     // GetClientLocationBaseMarket (FUN_0043a510), the market
#include "Interface/Controls/NNButtonControl.h"
                                    // queries FUN_00438060 / 00438160 / 004381c0 / 00438220
#include "Interface/Controls/CargoBarControl.h"
#include "Core/Player.h" // GetPlayerStarSystemIDRetail (FUN_004c4830),
                                    // GetPlayerBaseIDRetail (DAT_00673358 via FUN_004c4900),
                                    // GetPlayerRepVibeRetail (FUN_004c4670)
#include "Interface/EventHandler.h"   // HUDPostCommand (FUN_005763b0)
#include "Space/HUD/WeaponGroups.h"      // g_WeaponGroups (DAT_00674c0c)
#include "Common/Fonts/IDsStrings.h"            // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Network/LoginMgr.h"              // g_Server (DAT_0067ecd0)
#include "GameFlow/LocationController.h"     // GetClientLocationCurrentBase (DAT_0066873c)
#include "Common/MiscUtil.h"              // FormatGroupedNumber (FUN_004779a0)
#include "GameFlow/NavBar.h"                // NavBarOpenButton (FUN_00442200), NavBarRefreshRepairTab (FUN_004427e0)
#include "NeuroNet/NNMessaging.h"           // NNVoiceEnqueue (FUN_00489e80)
#include "NeuroNet/NNModal.h"               // NNMainButtonOnModalOpen
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/TextScratch.h"        // DAT_0066dc60 / DAT_0066fc60 / DAT_006119f8
#include "Interface/Controls/NNTextControl.h"        // CNNTextControl::GetFontString (Font::String +0x334)
#include "Interface/Controls/UIPulse.h"            // g_NNPaletteGreen (DAT_00679bac)
#include "Space/PlayerSpawn.h"           // GetPlayerConnectionID (DAT_00673344)
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"                  // Win3DFindByName (FUN_0059da10)
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"          // WireStaticControl::m_SoundSlot (+0x380)

#include "Common/Archetype.h"       // Archetype::Gun / Munition (the equipment sort)
#include "Common/Constants.h"
#include "Common/EqObjArchetype.h"
#include "Common/GoodList.h"           // Good2Arch / Arch2Good / GoodList
#include "Common/INIReader.h"             // StringAlloc
#include "Common/Reputation.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/CmnMisc.h"            // SinglePlayer
#include "Common/FixedString.h"
#include "Common/Universe.h"
#include "Resources/StringIDs.h"

#include <climits>
#include <list>
#include <stdio.h>
#include <vector>
#include <wchar.h>
#include <windows.h> // CharUpperW (FUN_005b74d9)

// Retail WINFACTORY<NN_Dealer> "NN_Dealer" (static init FUN_004857f0, vftable 0x005d1d28,
// Create FUN_00485860).
CWinfactory<CNNDealer> g_NNDealerFactory("NN_Dealer");

CNNDealer::CNNDealer()
    : CNNInventory()
{
    // FUN_0047fbe0 (NN_Inventory's ctor inlined); FUN_00477ee0 runs a second time.
    ResetFields();

    // The control pointers +0x994..+0x9f0, +0x97c and +0x9fc are not
    // written here in retail (operator_new memory); the port starts them at zero.
    m_ShipPackageGoodID = 0;
    m_WelcomeText = nullptr;
    m_WelcomeLine = nullptr;
    m_WelcomeHelp = nullptr;
    m_BuyText = nullptr;
    m_BuyArrow = nullptr;
    m_SellText = nullptr;
    m_SellArrow = nullptr;
    m_BuySellTradeButton = nullptr;
    m_QuantityPrompt = nullptr;
    m_QuantitySlider = nullptr;
    m_QuantityText = nullptr;
    m_QuantityPrice = nullptr;
    m_QuantityTotal = nullptr;
    m_QuantityTotalText = nullptr;
    m_QuantityEdit = nullptr;
    m_TransferItemQuantity = nullptr;
    m_ErrorHelp = nullptr;
    m_PlusMinus = nullptr;
    m_Field9dc = 0;
    m_ContinueButton = nullptr;
    m_ContinueText = nullptr;
    m_ShipBuyProblem = nullptr;
    m_BackToShipDealer = nullptr;
    m_ShipDealerShipPrice = nullptr;
    m_PlayerShipTradeInValue = 0;

    m_TradeMode = TRADE_MODE_COMMODITY;      // +0x978
    m_DealerMode = 1;    // +0x35c
    m_Inventory = nullptr; // +0x974
    m_Field980 = 1;
    m_Field984 = 0;
    m_Quantity = 1;
    m_TransferPanelHidden = 1;
    m_PreviewingShip = 0;
    m_ShipHullPrice = 0;
    m_ShownInfoArchID = 0;

    m_BaseFeeling = GetBaseFactionFeeling(); // FUN_00483df0

    // Single player asks for the rank level (FUN_004c55f0), multiplayer
    // for the player stats (IServer slot 73, +0x124) with a zeroed 4-byte block.
    if (SinglePlayer())
    {
        HUDMessageQueueRequestRankRefresh();
        return;
    }
    unsigned char data[4] = {0, 0, 0, 0};
    g_Server->RequestPlayerStats(GetPlayerConnectionID(), data, 4);
}

// Helpers local to this file.
namespace
{
    // The TextControl idiom retail inlines after several creations: the label's Font::String (+0x334) goes
    // multi-line and drops its layout, unless it already is. The factory's result is not tested.
    void NNDealerMakeMultiLine(CWinControl* control)
    {
        FontString* const text = static_cast<CNNTextControl*>(control)->GetFontString();
        if (text->m_MultiLine != 1)
        {
            text->m_MultiLine = 1; // +0x30
            text->m_LayoutGen = 0;  // +0x28
        }
    }
} // namespace

void CNNDealer::CreateControls()
{
    // FUN_00480d10 -- every position is absolute (the dealer half of the screen); where x87 keeps
    // an intermediate at extended precision across two operations, the port carries it in
    // double. The results of the row controls are not kept: NN_Inventory's BindControls finds
    // them by name.
    float priceColumn = 0.025f; // [ESP+0x2c] (0x3ccccccd)
    if (m_TradeMode == TRADE_MODE_COMMODITY)         // +0x978
        priceColumn = 0.0f;

    // "m_PlayerTitle"; the result is not kept.
    {
        Vector const titlePosition = {1.0550001f, -0.039f, 0.0f}; // one ulp above 1.055f
        CreateTextControl("PlayerTitle", "PageHeader", &titlePosition, nullptr, 0.394f, 0.03f,
                          1.65f, IDS_DEALER, FONT_ALIGN_CENTER, 0, 0); // FUN_005a0e30
    }

    // The price column's x.
    float const priceX = priceColumn + 1.1290001f; // DAT_005d1cec, one ulp above 1.129f

    // The five item rows. Names count from 1, the row offset from 0.
    char name[0x100];
    for (int row = 0; row < 5; ++row)
    {
        int const number = row + 1;

        // "m_ItemButton%d". The product is exact in double; x87 subtracts the
        // double 0.131 (DAT_005d1538) from it before the float stores.
        sprintf(name, "ItemButton%d", number);
        double const rowOffset = (double)row * (double)(-0.068f); // DAT_005d1540
        float const rowY = (float)rowOffset;
        float const buttonY = (float)(rowOffset - 0.131); // [ESP+0x3c] / [ESP+0x70]
        {
            Vector const buttonPosition = {0.903f, buttonY, 0.0f};
            Vector const buttonHalfExtents = {0.035f, 0.0335f, 0.0f};
            CreateWireButtonControl(name, "ui_item_select", &buttonPosition, &buttonHalfExtents, 0,
                                    0, 0, 0, 0); // FUN_005a0d00
        }

        sprintf(name, "ItemView0%d", number);
        {
            Vector const viewPosition = {1.084f, buttonY, 0.0f};
            Vector const viewHalfExtents = {0.138f, 0.034f, 0.0f};
            CreateWireButtonControl(name, "ui_item_select", &viewPosition, &viewHalfExtents, 0, 0,
                                    0, 0, 0); // FUN_005a0d00
        }

        // "m_ItemMesh%d" -- a static mesh placeholder.
        sprintf(name, "ItemMesh%d", number);
        {
            Vector const meshPosition = {
                0.903f,
                (float)((double)rowY - (double)0.131f),                 
                0.0f};
            Vector const meshHalfExtents = {0.036f, 0.041f, 0.0f};
            Vector const meshVector338 = {0.0f, 0.0f, 0.0f};
            CreateStaticControl(name, "equipment\\models\\weapons\\li_rad_launcher.cmp",
                                &meshPosition, nullptr, &meshHalfExtents, 0, 0, 0, 1, 1, 1, 1, 0x50,
                                0, 0, &meshVector338); // FUN_005a0db0
        }

        sprintf(name, "ItemName0%d", number);
        {
            Vector const namePosition = {
                1.092f,
                (float)((double)rowY - (double)0.118f),                 
                0.0f};
            CreateTextControl(name, "ItemName", &namePosition, nullptr, 0.27f, 0.04f, 1.5f, 0, FONT_ALIGN_START, 0,
                              0); // FUN_005a0e30
        }

        // "ItemQuantity0%d". Its y is kept for the "good deal" marker
        // ([ESP+0x3c]).
        sprintf(name, "ItemQuantity0%d", number);
        float const quantityY =
            (float)((double)rowY - (double)0.148f); // DAT_005d14b0
        {
            Vector const quantityPosition = {1.01f, quantityY, 0.0f};
            CreateTextControl(name, "ItemName", &quantityPosition, nullptr, 0.1f, 0.04f, 1.5f, 0, FONT_ALIGN_START,
                              IDS_TIP_QUANTITY, 0); // FUN_005a0e30
        }

        sprintf(name, "ItemPrice0%d", number);
        {
            Vector const pricePosition = {
                priceX,
                (float)((double)rowY - (double)0.152f),                 
                0.0f};
            CreateTextControl(name, "ItemName", &pricePosition, nullptr, 0.12f, 0.04f, 1.5f, IDS_UNIT_SELL_PRICE, FONT_ALIGN_END,
                              IDS_UNIT_SELL_PRICE, 0); // FUN_005a0e30
        }

        // "ItemGoodDeal0%d" -- the commodity dealer (trade mode 1) only.
        if (m_TradeMode != TRADE_MODE_COMMODITY)
            continue;

        sprintf(name, "ItemGoodDeal0%d", number);
        Vector const dealPosition = {1.201f, quantityY, 0.0001f}; // 0x38d1b717
        Vector const dealHalfExtents = {0.012f, 0.012f, 0.0f};
        Vector const dealVector338 = {0.0f, 0.0f, 0.0f};
        CreateStaticControl(name, "Interface\\NeuroNet\\Inventory\\INV_green_square.3db",
                            &dealPosition, nullptr, &dealHalfExtents, 0, 0, 0, 1, 0, 0, 1, 0, 0,
                            0, &dealVector338); // FUN_005a0db0
    }

    // The info card (FUN_005a10e0). "InfoCard_Info" is not kept; the three
    // panes start hidden (flags bits 0..1 cleared). FUN_005a10e0's result is not tested.
    {
        Vector const infoOffset = {0.09f, -0.537f, 0.0f};
        CreateRichTextWin("InfoCard_Info", 1.09f, 0.255f, &infoOffset, true);
        m_InfoCardFacts = CreateRichTextWin("InfoCard_Facts", 0.5f, 0.265f, &infoOffset, true); // +0x398
        m_InfoCardFacts->HideAndDeactivate();
        Vector const statsOffset = {0.69f, -0.537f, 0.0f};
        m_InfoCardStats = CreateRichTextWin("InfoCard_Stats", 0.29f, 0.265f, &statsOffset, true); // +0x39c
        m_InfoCardStats->HideAndDeactivate();
        Vector const valuesOffset = {0.99f, -0.537f, 0.0f};
        m_InfoCardValues = CreateRichTextWin("InfoCard_Values", 0.17f, 0.265f, &valuesOffset, true); // +0x3a0
        m_InfoCardValues->HideAndDeactivate();
    }

    // "Inventory_Scroll" (FUN_005a17e0); the result is not kept.
    {
        Vector const scrollPosition = {1.2349f, -0.099f, 0.0f};
        CreateUIScroll("Inventory_Scroll", &scrollPosition, 0.019f, 0.335f, 0, 5, 5, 0);
    }

    // "Inventory_Close" (FUN_005a0c90) -> +0x4d8.
    {
        Vector const closePosition = {1.251f, -0.04f, 0.0f};
        Vector const closeHalfExtents = {0.02f, 0.02f, 0.0f};
        m_CloseButton = CreateButtonControl("Inventory_Close", "Interface\\NeuroNet\\Inventory\\x.3db",
                                          nullptr, "ui_select_item", nullptr, &closePosition,
                                          nullptr, &closeHalfExtents, 0, 1, 0, 0, IDS_TIP_CLOSE, 0, 0);
    }

    // "m_WelcomeText" -> +0x994, multi-line.
    {
        Vector const welcomePosition = {0.645f, -0.05f, 0.0f};
        m_WelcomeText = CreateTextControl("WelcomeText", "SubHeader", &welcomePosition, nullptr,
                                        0.37f, 0.06f, 1.8f, 0, FONT_ALIGN_CENTER, 0, 0);
        NNDealerMakeMultiLine(m_WelcomeText);
    }

    // The ship dealer's welcome block sits higher.
    float helpY = -0.2f;   // [ESP+0x24] (0xbe4ccccd)
    float lineY = -0.143f; // DAT_005d1cac
    if (m_TradeMode == TRADE_MODE_SHIP)
    {
        helpY = -0.131f;   // 0xbe0624dd
        lineY = -0.072f;   // DAT_005d1ca8
    }

    // "m_WelcomeLine" -> +0x998.
    {
        Vector const linePosition = {0.643f, lineY, 0.0f};
        Vector const lineHalfExtents = {0.0f, 0.0f, 0.0f};
        Vector const lineVector338 = {0.0f, 0.0f, 0.0f};
        m_WelcomeLine = CreateStaticControl("WelcomeLine",
                                          "Interface\\NeuroNet\\Inventory\\partitionline.3db",
                                          &linePosition, nullptr, &lineHalfExtents, 0, 0, 0, 1, 0, 0,
                                          1, 0, 0, 0, &lineVector338); // FUN_005a0db0
    }

    // The dealer's title (64 wchars) and the help ids.
    // FUN_004347e0 failures leave an empty title.
    wchar_t title[0x40]; // [ESP+0xc0]
    title[0] = 0;
    unsigned helpIDs = 0;
    if (m_TradeMode == TRADE_MODE_COMMODITY)
    {
        if (GetIDsStringWWithRawFallback(IDS_COMMODITY_TRADER, title, 0x40) == 0)
            title[0] = 0;
        helpIDs = 0x478;
    }
    else if (m_TradeMode == TRADE_MODE_SHIP)
    {
        if (GetIDsStringWWithRawFallback(IDS_CARGO_TRANSFER, title, 0x40) == 0)
            title[0] = 0;
        helpIDs = GetPlayerShipArchetypeIDRetail() != 0 ? 0x489 : 0x499; // FUN_004c3e10
    }
    else if (m_TradeMode == TRADE_MODE_EQUIPMENT)
    {
        if (GetIDsStringWWithRawFallback(IDS_EQUIPMENT_DEALER, title, 0x40) == 0)
            title[0] = 0;
        helpIDs = 0x47d;
    }

    // "m_WelcomeHelp" -> +0x99c, multi-line.
    {
        Vector const helpPosition = {0.657f, helpY, 0.0f};
        m_WelcomeHelp = CreateTextControl("WelcomeHelp", "Normal", &helpPosition, nullptr, 0.35f,
                                        0.06f, 1.4f, helpIDs, FONT_ALIGN_START, 0, 0);
        NNDealerMakeMultiLine(m_WelcomeHelp);
    }

    // FUN_0043bbe0 on DAT_00668708 -- the strid_name of the base the player is docked at; zero
    // skips the block. With one, m_WelcomeText's text (property
    // 0x1d, vt+0xa8) is the title alone for the ship dealer (m_TradeMode 2, EBP); otherwise the
    // base name (64 wchars, empty when FUN_004347e0 fails) and the title go through ids 0x477
    // (63 wchars, the result not tested) with swprintf into [ESP+0x344] (256 wchars), upper-cased
    // by FUN_005b74d9 (the delay-loaded CharUpperW).
    {
        int const baseIDs = GetClientCurrentBaseStridName();
        if (baseIDs != 0)
        {
            wchar_t const* welcomeString = title;
            wchar_t baseName[0x40];      // [ESP+0x244]
            wchar_t format[0x3f];        // [ESP+0x2c4]
            wchar_t welcome[0x100];      // [ESP+0x344]
            if (m_TradeMode != TRADE_MODE_SHIP)
            {
                if (GetIDsStringWWithRawFallback((unsigned)baseIDs, baseName, 0x40) ==
                    0)
                    baseName[0] = 0;
                GetIDsStringWWithRawFallback(IDS_WELCOME_TO_THE_BASE, format, 0x3f);
                _swprintf(welcome, format, baseName, title);
                CharUpperW(welcome);
                welcomeString = welcome;
            }
            m_WelcomeText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(welcomeString), 0);
        }
    }

    Vector const zeroVector = {0.0f, 0.0f, 0.0f};
    {
        Vector const buyTextPosition = {0.683f, -0.081f, 0.0f};
        m_BuyText = CreateTextControl("BuyText", "ButtonText", &buyTextPosition, nullptr, 0.164f,
                                    0.06f, 2.0f, IDS_BUY, FONT_ALIGN_CENTER, 0, 0);
    }

    {
        Vector const arrowPosition = {0.563f, -0.074f, 0.0f};
        m_BuyArrow = CreateStaticControl("BuyArrow", "Interface\\NeuroNet\\Inventory\\INV_buyarrow.3db",
                                       &arrowPosition, nullptr, &zeroVector, 0, 0, 0, 1, 0, 0, 1, 0,
                                       0, 0, &zeroVector); // FUN_005a0db0
    }

    {
        Vector const sellTextPosition = {0.601f, -0.081f, 0.0f};
        m_SellText = CreateTextControl("SellText", "ButtonText", &sellTextPosition, nullptr, 0.164f,
                                     0.06f, 2.0f, IDS_SELL, FONT_ALIGN_CENTER, 0, 0);
    }

    {
        Vector const arrowPosition = {0.726f, -0.073f, 0.0f};
        m_SellArrow = CreateStaticControl("SellArrow",
                                        "Interface\\NeuroNet\\Inventory\\INV_sellarrow.3db",
                                        &arrowPosition, nullptr, &zeroVector, 0, 0, 0, 1, 0, 0, 1, 0,
                                        0, 0, &zeroVector); // FUN_005a0db0
    }

    {
        Vector const buttonPosition = {0.645f, -0.073f, 0.0f};
        Vector const buttonHalfExtents = {0.134f, 0.026f, 0.0f};
        m_BuySellTradeButton = CreateWireButtonControl("BuySellTradeButton", "ui_item_select",
                                                     &buttonPosition, &buttonHalfExtents, 0, 0,
                                                     IDS_BUY, 0, 0); // FUN_005a0d00
    }

    // The partner inventory's transfer panel, kept on this window
    // (+0x364..+0x37c); NN_Inventory's SetProperty 0x48 copies them to the partner.
    {
        Vector const buttonPosition = {0.502f, -0.171f, 0.0f};
        Vector const buttonHalfExtents = {0.035f, 0.0335f, 0.0f};
        m_TransferItemButton = CreateWireStaticControl("TransferItemButton", &buttonPosition,
                                                     &buttonHalfExtents, 0, 0, 0, 0); // FUN_005a0d60
    }
    {
        Vector const viewPosition = {0.683f, -0.171f, 0.0f};
        Vector const viewHalfExtents = {0.138f, 0.034f, 0.0f};
        m_TransferItemView = CreateWireStaticControl("TransferItemView", &viewPosition,
                                                   &viewHalfExtents, 0, 0, 0, 0); // FUN_005a0d60
    }
    {
        Vector const meshPosition = {0.502f, -0.171f, 0.0f};
        Vector const meshHalfExtents = {0.036f, 0.041f, 0.0f};
        m_TransferItemMesh = CreateStaticControl("TransferItemMesh",
                                               "equipment\\models\\weapons\\li_rad_launcher.cmp",
                                               &meshPosition, nullptr, &meshHalfExtents, 0, 0, 0, 1,
                                               1, 1, 1, 0x50, 0, 0, &zeroVector); // FUN_005a0db0
    }
    {
        Vector const namePosition = {0.691f, -0.15799999f, 0.0f}; // one ulp above -0.158f
        m_TransferItemName = CreateTextControl("TransferItemName", "ItemName", &namePosition, nullptr,
                                             0.27f, 0.04f, 1.5f, 0, FONT_ALIGN_START, 0, 0);
    }
    {
        Vector const quantityPosition = {0.60899997f, -0.188f, 0.0f}; // one ulp below 0.609f
        m_TransferItemQuantity = CreateTextControl("TransferItemQuantity", "ItemName",
                                                 &quantityPosition, nullptr, 0.1f, 0.04f, 1.5f, 0,
                                                 FONT_ALIGN_START, IDS_TIP_QUANTITY, 0); // +0x9d0
    }
    {
        // A horizontal cargo bar with the empty mesh path DAT_005c865c and the
        // colour DAT_00679bac for both states, then property 0x19 (0x10000, 0).
        Vector const damagePosition = {0.502f, -0.19800001f, 0.001f}; // one ulp below -0.198f
        Vector const damageHalfExtents = {0.03f, 0.003f, 0.0f};
        m_TransferItemDamage = CreateCargoBarControl("TransferItemDamage", "", &damagePosition,
                                                   nullptr, &damageHalfExtents, 1, IDS_TIP_ITEM_HEALTH,
                                                   g_NNPaletteGreen,
                                                   g_NNPaletteGreen); // FUN_005a1080
        m_TransferItemDamage->SetProperty(WIN_PROP_RENDER_FLAGS, RENDER_ARG_NO_WIRE_RENDER, 0);
    }
    {
        // x = the price column + 0.728 (the float at 0x005d1b40).
        Vector const pricePosition = {priceColumn + 0.72800004f, -0.192f, 0.0f};
        m_TransferItemPrice = CreateTextControl("TransferItemPrice", "ItemName", &pricePosition,
                                              nullptr, 0.12f, 0.04f, 1.5f, IDS_UNIT_SELL_PRICE, FONT_ALIGN_END, IDS_UNIT_SELL_PRICE, 0);
    }
    {
        Vector const dealPosition = {0.8f, -0.188f, 0.001f};
        Vector const dealHalfExtents = {0.012f, 0.012f, 0.0f};
        m_TransferItemGoodDeal = CreateStaticControl(
            "TransferItemGoodDeal", "Interface\\NeuroNet\\Inventory\\INV_green_square.3db",
            &dealPosition, nullptr, &dealHalfExtents, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0,
            &zeroVector); // FUN_005a0db0
        m_TransferItemGoodDeal->SetHitPriority(100); // +0x74, no null test
    }

    // The quantity panel's rows; the ship dealer's sit higher.
    float promptY = -0.26f; // DAT_005d1b10
    float totalY = -0.461f;                  // [ESP+0x28]
    float textY = -0.359f;                   // [ESP+0x24]
    float sliderY = -0.28f;                  // [ESP+0x3c]
    float priceY = -0.41f;                   // [ESP+0x2c]
    if (m_TradeMode == TRADE_MODE_SHIP)
    {
        totalY = -0.424f;
        promptY = -0.247f; // DAT_005d1b0c
        textY = -0.337f;
        sliderY = -0.263f;
        priceY = -0.382f;
    }

    {
        Vector const promptPosition = {0.648f, promptY, 0.0f};
        m_QuantityPrompt = CreateTextControl("QuantityPrompt", "Normal", &promptPosition, nullptr,
                                           0.384f, 0.06f, 1.8f, IDS_SELECT_QUANTITY, FONT_ALIGN_CENTER, 0, 0);
    }

    // "m_QuantitySlider" -> +0x9b8 (no null test before the two stores).
    {
        Vector const sliderPosition = {0.494f, sliderY, 0.0f};
        m_QuantitySlider = CreateUIScroll("QuantitySlider", &sliderPosition, 0.314f, 0.019f, 0, 5, 1,
                                        1);
        m_QuantitySlider->SetStepMode(true);  // +0x3b4 = 1
        m_QuantitySlider->SetPageField(1.0f); // +0x3cc = 1.0f
    }

    // "m_QuantityText" +0x9bc, "m_QuantityPrice" +0x9c0, "m_QuantityTotal" +0x9c4.
    {
        Vector const textPosition = {0.706f, textY, 0.0f};
        m_QuantityText = CreateTextControl("QuantityText", "Normal", &textPosition, nullptr, 0.384f,
                                         0.06f, 1.6f, IDS_QUANTITY, FONT_ALIGN_START, 0, 0);
        Vector const pricePosition = {0.706f, priceY, 0.0f};
        m_QuantityPrice = CreateTextControl("QuantityPrice", "Normal", &pricePosition, nullptr,
                                          0.384f, 0.06f, 1.6f, IDS_PRICE, FONT_ALIGN_START, 0, 0);
        Vector const totalPosition = {0.706f, totalY, 0.0f};
        m_QuantityTotal = CreateTextControl("QuantityTotal", "Normal", &totalPosition, nullptr,
                                          0.384f, 0.06f, 1.6f, IDS_TOTAL, FONT_ALIGN_START, 0, 0);
    }

    // "m_TransferPriceText" (+0x380) and "m_QuantityTotalText" (+0x9c8).
    {
        Vector const pricePosition = {0.864f, priceY, 0.0f};
        m_TransferPriceText = CreateTextControl("TransferPriceText", "Normal", &pricePosition,
                                              nullptr, 0.384f, 0.06f, 1.6f, 0, FONT_ALIGN_START, 0, 0);
        Vector const totalPosition = {0.864f, totalY, 0.0f};
        m_QuantityTotalText = CreateTextControl("QuantityTotalText", "Normal", &totalPosition,
                                              nullptr, 0.384f, 0.06f, 1.6f, 0, FONT_ALIGN_START, 0, 0);
    }

    // "m_ErrorHelp" -> +0x9d4, multi-line, then property 0x33 with the colour
    // {0xff, 0xff, 0xff, 0xff} ([ESP+0x40]) and 1.
    unsigned char white[4] = {0xff, 0xff, 0xff, 0xff}; // [ESP+0x40]
    {
        Vector const errorPosition = {0.645f, -0.072f, 0.0f};
        m_ErrorHelp = CreateTextControl("ErrorHelp", "Normal", &errorPosition, nullptr, 0.352f,
                                      0.06f, 1.4f, 0, FONT_ALIGN_START, 0, 0);
        NNDealerMakeMultiLine(m_ErrorHelp);
        m_ErrorHelp->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(white), 1);
    }

    {
        Vector const plusMinusPosition = {0.677f, totalY, 0.0f};
        m_PlusMinus = CreateTextControl("PlusMinus", "Normal", &plusMinusPosition, nullptr, 0.05f,
                                      0.06f, 1.8f, IDS_PLUS_SIGN, FONT_ALIGN_START, 0, 0);
    }

    // "m_QuantityEdit" (FUN_005a0e90) -> +0x9cc, then properties 0x43 (1, 8)
    // and 0x44 (1, 0).
    {
        Vector const editPosition = {0.864f, textY, 0.0f};
        m_QuantityEdit = CreateEditControl("QuantityEdit", "Normal", &editPosition, nullptr, 0.384f,
                                         0.06f, 1.6f, 0, FONT_ALIGN_START, 0);
        m_QuantityEdit->SetProperty(EDIT_PROP_EDITABLE, 1, 8);
        m_QuantityEdit->SetProperty(EDIT_PROP_DIGITS_ONLY, 1, 0);
    }

    m_ContinueButton = nullptr;   // +0x9e0
    m_ContinueText = nullptr;     // +0x9e4
    m_ShipBuyProblem = nullptr;   // +0x9e8
    m_BackToShipDealer = nullptr; // +0x9ec
    if (m_TradeMode != TRADE_MODE_SHIP)
        return;

    // The ship dealer's continue button.
    m_PreviewingShip = 1;
    {
        Vector const buttonPosition = {0.645f, -0.473f, 0.0f};
        Vector const buttonHalfExtents = {0.134f, 0.026f, 0.0f};
        m_ContinueButton = CreateWireButtonControl("ContinueButton", "ui_item_select",
                                                 &buttonPosition, &buttonHalfExtents, 0, 0, IDS_TIP_PROCEED_EQUIPMENT_TRANSFER, 0,
                                                 0); // FUN_005a0d00
        Vector const textPosition = {0.643f, -0.4816f, 0.0f};
        m_ContinueText = CreateTextControl("ContinueText", "ButtonText", &textPosition, nullptr,
                                         0.265f, 0.06f, 1.8f, IDS_DEALER_CONTINUE, FONT_ALIGN_CENTER, 0, 0);
    }

    // The rest only when the player owns a ship.
    if (GetPlayerShipArchetypeIDRetail() == 0) // FUN_004c3e10
        return;

    // "m_BackToShipDealer" (FUN_005a0c90) -> +0x9ec.
    {
        Vector const backPosition = {1.21f, -0.04f, 0.0f};
        Vector const backHalfExtents = {0.02f, 0.02f, 0.0f};
        m_BackToShipDealer = CreateButtonControl(
            "BackToShipDealer", "Interface\\neuronet\\inventory\\INV_goback.3db", nullptr,
            "ui_select_item", nullptr, &backPosition, nullptr, &backHalfExtents, 0, 1, 0, 0, IDS_TIP_GO_BACK_SELECT_SHIP_SCREEN, 0,
            0);
    }

    {
        Vector const pricePosition = {1.051f, -0.072f, 0.0f};
        m_ShipDealerShipPrice = CreateTextControl("ShipDealerShipPrice", "SubHeader", &pricePosition,
                                                nullptr, 0.403f, 0.03f, 1.4f, IDS_SHIP_PRICE, FONT_ALIGN_CENTER, 0, 0);
    }

    // "m_ShipBuyProblem" -> +0x9e8, multi-line, property 0x33 with the same
    // white colour.
    {
        Vector const problemPosition = {0.474f, -0.431f, 0.0f};
        m_ShipBuyProblem = CreateTextControl("ShipBuyProblem", "SubHeader", &problemPosition, nullptr,
                                           0.36f, 0.06f, 1.6f, 0, FONT_ALIGN_START, 0, 1);
        NNDealerMakeMultiLine(m_ShipBuyProblem);
        m_ShipBuyProblem->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(white), 1);
    }
}

void CNNDealer::Update()
{
    // FUN_0047fef0 (slot 11). The partner's visibility bit (flags bit 1) and,
    // while it has none, this window's three info card panes.
    if (m_Inventory != nullptr)
    {
        m_Flags = (unsigned char)((m_Flags & ~WIN3D_VISIBLE) | (m_Inventory->GetFlags() & WIN3D_VISIBLE));
        if (m_Inventory->m_InfoCardFacts == nullptr)
        {
            m_Inventory->m_InfoCardFacts = m_InfoCardFacts;   // +0x398
            m_Inventory->m_InfoCardStats = m_InfoCardStats;   // +0x39c
            m_Inventory->m_InfoCardValues = m_InfoCardValues; // +0x3a0
        }
    }

    // Every child -- bit0 ? slot 11 : slot 12, the next sibling read before
    // the call.
    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->GetNextSibling();
        if (child->HasFlag(WIN3D_ACTIVE))
            child->Update();
        else
            child->UpdateInactive();
        child = next;
    }

    // The rest only while active.
    if (!HasFlag(WIN3D_ACTIVE))
        return;

    if (m_TradeMode == TRADE_MODE_COMMODITY || m_TradeMode == TRADE_MODE_EQUIPMENT)
    {
        RefreshMarketList(); // FUN_00482a90
    }
    else if (m_TradeMode == TRADE_MODE_SHIP)
    {
        RefreshItemList(&m_Ship.m_Loadout, 0, 0); // FUN_0047d2f0
        EquipDesc* const item = GetSelectedItem();
        if (item != nullptr)
            ShowInfoCard(item->m_ArchID, 0); // FUN_0047ba90
        m_Field4e2 = 0;
    }

    m_ErrorHelp->Hide();
    m_Field4e2 = 0;

    // A selection here and on the partner; a
    // window in dealer mode (+0x35c) tests its row, otherwise its item. The partner is not
    // null-tested. The ship purchase step (+0x98c) counts as no selection.
    bool const ownSelection =
        m_DealerMode != 0 ? m_SelectedIndex != -1 : GetSelectedItem() != nullptr;
    bool partnerSelection = m_Inventory->m_DealerMode != 0 ? m_Inventory->m_SelectedIndex != -1
                                                         : m_Inventory->GetSelectedItem() != nullptr;
    bool anySelection = ownSelection || partnerSelection; // BL
    if (m_PreviewingShip != 0)
    {
        anySelection = false;
        partnerSelection = false;
    }

    // Property 1 (hide) on the welcome block with a selection, on the buy
    // side without one here, on the sell side without one on the partner, on the transfer panel
    // without any.
    uintptr_t const hideWelcome = anySelection ? 1 : 0;
    uintptr_t const hideBuy = ownSelection ? 0 : 1;
    uintptr_t const hideSell = partnerSelection ? 0 : 1;
    uintptr_t const hideTransfer = anySelection ? 0 : 1;
    m_WelcomeText->SetProperty(WIN_PROP_HIDE, hideWelcome, 0);
    m_WelcomeLine->SetProperty(WIN_PROP_HIDE, hideWelcome, 0);
    m_WelcomeHelp->SetProperty(WIN_PROP_HIDE, hideWelcome, 0);
    m_BuyText->SetProperty(WIN_PROP_HIDE, hideBuy, 0);
    m_BuyArrow->SetProperty(WIN_PROP_HIDE, hideBuy, 0);
    m_SellText->SetProperty(WIN_PROP_HIDE, hideSell, 0);
    m_SellArrow->SetProperty(WIN_PROP_HIDE, hideSell, 0);
    m_BuySellTradeButton->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_TransferItemButton->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);   // +0x364
    m_TransferItemView->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);     // +0x368
    m_TransferItemMesh->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);     // +0x36c
    m_TransferItemName->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);     // +0x370
    m_TransferItemQuantity->SetProperty(WIN_PROP_HIDE, hideTransfer, 0); // +0x9d0
    m_TransferItemDamage->SetProperty(WIN_PROP_HIDE, hideSell, 0);       // +0x374
    m_TransferItemPrice->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);    // +0x378

    // The good-deal marker only for the commodity dealer, whose trade button
    // plays UI sound 0x25 on a buy (WireStaticControl +0x380).
    if (m_TradeMode != TRADE_MODE_COMMODITY)
    {
        m_TransferItemGoodDeal->HideAndDeactivate();
    }
    else
    {
        m_TransferItemGoodDeal->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
        m_BuySellTradeButton->m_SoundSlot = ownSelection ? 0x25 : 0;
    }

    m_QuantityPrompt->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_QuantitySlider->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_QuantityText->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_QuantityPrice->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_QuantityTotal->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_TransferPriceText->SetProperty(WIN_PROP_HIDE, hideTransfer, 0); // +0x380
    m_QuantityTotalText->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_QuantityEdit->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_PlusMinus->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);

    // The button's caption (property 3) and the plus / minus sign.
    if (m_TradeMode == TRADE_MODE_SHIP)
        m_BuySellTradeButton->SetProperty(WIN_PROP_TOOL_TIP, 0x32d, 0);
    else
        m_BuySellTradeButton->SetProperty(WIN_PROP_TOOL_TIP, ownSelection ? 0x32e : 0x32f, 0);
    m_PlusMinus->SetProperty(TEXT_PROP_SET_IDS, ownSelection ? 0x482 : 0x481, 0);

    // The transfer panel appeared or went -- the quantity starts at the
    // partner's selected stack (1 without one). The partner is not null-tested.
    if (m_TransferPanelHidden != (unsigned char)hideTransfer)
    {
        m_TransferPanelHidden = (unsigned char)hideTransfer;
        m_Quantity = 1;
        EquipDesc* const partnerItem = m_Inventory->GetSelectedItem();
        if (partnerItem != nullptr)
            m_Quantity = partnerItem->m_Count;
        m_QuantitySlider->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)m_Quantity, 0);
        swprintf(m_ToolTipText, 0xff, L"%d", m_Quantity); // PTR_DAT_005d0ec4
        m_QuantityEdit->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
    }

    int maxCount = 0; // [ESP+0x14]
    if (anySelection)
    {
        // The unit price, and a quantity of at least 1.
        FormatGroupedNumber(m_ToolTipText, m_TransferItemUnitPrice, -1); // FUN_004779a0
        m_TransferPriceText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
        if (m_Quantity == 0)
        {
            m_Quantity = 1;
            swprintf(m_ToolTipText, 0xff, L"%d", 1);
            m_QuantityEdit->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
        }

        if (m_SelectedIndex != -1)
        {
            // How many can be bought / taken.
            maxCount = m_TransferItemMaxCount;
            float rankRequired = 0.0f; // [ESP+0x1c]
            // [ESP+0x18]: GetMaxBuyCount writes it; on the ship dealer's path retail leaves it
            // uninitialised unless a cap below sets it -- the port starts it at 0 (no message).
            int reason = 0;
            if (m_TradeMode != TRADE_MODE_SHIP)
            {
                unsigned const goodID = GetSelectedMarketGood(); // FUN_00483580
                maxCount = GetMaxBuyCount(goodID, &reason);      // FUN_004837a0
                if (reason == BUY_REASON_NONE || reason == BUY_REASON_NO_CREDITS)
                {
                    // Docked (DAT_0066873c, unsigned) at a base with a market
                    // (FUN_0043a510 on DAT_00668708, null-tested).
                    unsigned const baseID = GetClientLocationCurrentBase();
                    ClientMarket* const market =
                        baseID != 0 ? GetClientLocationBaseMarket(baseID) : nullptr;
                    if (market != nullptr)
                    {
                        // The good's required rank, the
                        // player's rank, the good's required feeling ([ESP+0x24]).
                        rankRequired = ClientMarketGetMinLevel(market, goodID); // FUN_00438160
                        int const rank = GetPlayerRankLevelRetail();            // FUN_004c55d0
                        float const feelingRequired = ClientMarketGetMinRep(market, goodID); // FUN_004381c0

                        // In single player, a rank in 0..0x3e6 below the requirement (x87:
                        // only "less" is taken) --
                        // reason 5; otherwise the base's feeling (+0x990) below the good's --
                        // reason 6. Either leaves nothing to buy.
                        if (SinglePlayer() && rank >= 0 && rank < 0x3e7 &&
                            (double)rank < (double)rankRequired)
                        {
                            reason = BUY_REASON_RANK_TOO_LOW;
                            maxCount = 0;
                        }
                        else if ((double)m_BaseFeeling <
                                 (double)feelingRequired)
                        {
                            reason = BUY_REASON_FEELING_TOO_LOW;
                            maxCount = 0;
                        }

                        // The partner's weapons / equipment filters (+0x32c
                        // 0 or 2; the partner is not null-tested): no hardpoint for the good at
                        // all (FUN_00585f20(GoodId, 1)) -- reason 7; with something to buy, no
                        // free one (FUN_00585f20(GoodId, 0)) -- reason 8.
                        int const filter = m_Inventory->m_Mode;
                        if (filter == NN_FILTER_WEAPONS || filter == NN_FILTER_EQUIPMENT)
                        {
                            CShipViewControl* const view = m_Inventory->m_Ship.m_ShipView; // +0x330
                            if (view->FindHardpointForGood(goodID, true) == nullptr)
                            {
                                maxCount = 0;
                                reason = BUY_REASON_NO_HARDPOINT;
                            }
                            else if (maxCount > 0 &&
                                     view->FindHardpointForGood(goodID, false) == nullptr)
                            {
                                maxCount = 0;
                                reason = BUY_REASON_NO_FREE_HARDPOINT;
                            }
                        }
                    }
                }
            }
            else
            {
                // The ship dealer -- the selected item fits the partner's
                // hold, and nanobots / shield batteries the new ship's limits.
                EquipDesc* const item = GetSelectedItem();
                if (item != nullptr && m_Inventory != nullptr)
                {
                    if (item->m_ArchID != 0)
                    {
                        Archetype::CEquipmentArchetype* const equipment = Archetype::GetEquipment(item->m_ArchID);
                        if (equipment != nullptr)
                        {
                            float const volume = equipment->m_Volume; // +0x5c
                            if (volume > 0.0f)
                            {
                                float capacity = 0.0f;
                                float used = 0.0f;     // [ESP+0x28]
                                m_Inventory->m_Ship.GetCargoCapacityAndUsed(&capacity, &used); // FUN_004c63e0
                                int const fit = (int)(
                                    ((double)capacity - (double)used) /
                                    (double)volume); // ftol
                                if (maxCount >= fit)
                                    maxCount = fit;
                                if (maxCount == 0)
                                    reason = BUY_REASON_SHIP_HOLD_FULL;
                            }
                        }
                    }

                    unsigned const archID = item->m_ArchID;
                    if (archID == g_NanobotArchID || archID == g_ShieldBatteryArchID)
                    {
                        Archetype::CShipArchetype const* const shipArch =
                            Archetype::GetShip(m_Inventory->m_Ship.m_ShipArchID); // +0x348
                        if (shipArch != nullptr)
                        {
                            bool const nanobots = archID == g_NanobotArchID;
                            EquipDesc const* const carried =
                                m_Inventory->m_Ship.m_Loadout.FindMatchingCargo(archID, 0, 1.0f);
                            int const carriedCount = carried != nullptr ? carried->m_Count : 0;
                            int const limit = nanobots ? shipArch->m_NanobotLimit       // +0x140
                                                        : shipArch->m_ShieldBatteryLimit; // +0x144
                            int const room = limit - carriedCount;
                            if (maxCount > room && limit >= 0)
                                maxCount = room;
                            if (maxCount <= 0)
                            {
                                maxCount = 0;
                                reason = nanobots ? BUY_REASON_NANOBOT_LIMIT : BUY_REASON_SHIELD_BATTERY_LIMIT;
                            }
                        }
                    }
                }
            }

            if (maxCount != 0)
            {
                // The slider's range, and the quantity capped by it.
                m_QuantitySlider->SetProperty(SCROLL_PROP_SET_RANGE, 1, (uintptr_t)maxCount);
                if (m_Quantity > maxCount)
                {
                    m_Quantity = maxCount;
                    m_QuantitySlider->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)maxCount, 0);
                    swprintf(m_ToolTipText, 0xff, L"%d", m_Quantity);
                    m_QuantityEdit->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
                }
            }
            else
            {
                // Why nothing can be bought.
                switch (reason)
                {
                case BUY_REASON_HOLD_FULL: ShowErrorText(IDS_ERR_NO_CARGO_SPACE_TO_BUY, 0); break;
                case BUY_REASON_NO_CREDITS: ShowErrorText(IDS_ERR_NO_CREDITS_TO_BUY, 0); break;
                case BUY_REASON_NO_SHIP: ShowErrorText(IDS_ERR_MUST_OWN_SHIP_TO_BUY, 0); break;
                case BUY_REASON_SHIP_HOLD_FULL: ShowErrorText(IDS_ERR_NO_CARGO_SPACE_TO_MOVE, 0); break;
                case BUY_REASON_RANK_TOO_LOW: ShowErrorText(IDS_ERR_LEVEL_TOO_LOW_TO_BUY, (int)rankRequired); break; // ftol
                case BUY_REASON_FEELING_TOO_LOW: ShowErrorText(IDS_ERR_REPUTATION_TOO_LOW_TO_BUY, 0); break;
                case BUY_REASON_NO_HARDPOINT: ShowErrorText(IDS_ERR_NO_CAPABLE_HARD_POINT, 0); break;
                case BUY_REASON_NO_FREE_HARDPOINT: ShowErrorText(IDS_ERR_NO_FREE_HARD_POINT, 0); break;
                case BUY_REASON_NANOBOT_LIMIT: ShowErrorText(IDS_ERR_NANOBOTS_FULL, 0); break;
                case BUY_REASON_SHIELD_BATTERY_LIMIT: ShowErrorText(IDS_ERR_SHIELD_BATTERIES_FULL, 0); break;
                case BUY_REASON_AMMO_LIMIT: ShowErrorText(IDS_ERR_AMMO_FULL, 0); break;
                default: break;
                }
            }

            // The maximum, the edit box's limit, the prompt, and an engine
            // cannot be traded in at the ship dealer.
            swprintf(m_ToolTipText, 0xff, L"%d", maxCount);
            m_TransferItemQuantity->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
            if (maxCount > 1)
            {
                m_QuantityEdit->SetProperty(EDIT_PROP_EDITABLE, 1, 8);
                m_QuantityPrompt->Show();
            }
            else
            {
                m_QuantityEdit->SetProperty(EDIT_PROP_EDITABLE, 0, 0);
                m_QuantityPrompt->Hide();
            }
            Archetype::CEquipmentArchetype* const shown = Archetype::GetEquipment(m_TransferItemArchID);
            if (shown != nullptr && shown->GetClassType() == Archetype::A_CLASS_ENGINE &&
                m_TradeMode == TRADE_MODE_SHIP)
                ShowErrorText(IDS_ERR_ENGINES_NOT_TRANSFERABLE, 0);
        }
        else
        {
            // The partner's item is sold -- up to its whole stack.
            m_QuantitySlider->SetProperty(SCROLL_PROP_SET_RANGE, 1, (uintptr_t)m_TransferItemMaxCount);
            if ((m_TradeMode == TRADE_MODE_COMMODITY || m_TradeMode == TRADE_MODE_EQUIPMENT) && m_Inventory != nullptr)
            {
                EquipDesc* const partnerItem = m_Inventory->GetSelectedItem();
                if (partnerItem != nullptr && partnerItem->m_Mission) // +0x18
                    ShowErrorText(IDS_ERR_MISSION_CARGO_NOT_SELLABLE, 0);
            }
            Archetype::CEquipmentArchetype* const shown = Archetype::GetEquipment(m_TransferItemArchID);
            if (shown != nullptr && shown->GetClassType() == Archetype::A_CLASS_ENGINE)
                ShowErrorText(m_TradeMode == TRADE_MODE_SHIP ? 0x52d : 0x52c, 0);
            swprintf(m_ToolTipText, 0xff, L"%d", m_TransferItemMaxCount);
            m_TransferItemQuantity->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
            if (m_TransferItemMaxCount > 1)
                m_QuantityEdit->SetProperty(EDIT_PROP_EDITABLE, 1, 8);
            else
                m_QuantityEdit->SetProperty(EDIT_PROP_EDITABLE, 0, 0);
        }

        FormatGroupedNumber(m_ToolTipText, m_Quantity * m_TransferItemUnitPrice, -1);
        m_QuantityTotalText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
    }

    // The ship dealer's help, price and "not enough credits" line. The
    // partner, +0x9f0 and (on the second path) +0x9e8 are not null-tested.
    if (m_TradeMode == TRADE_MODE_SHIP)
    {
        if (m_SelectedIndex == -1 && m_Inventory->m_SelectedIndex == -1)
            m_WelcomeHelp->ShowAndActivate();
        else
            m_WelcomeHelp->HideAndDeactivate();

        int const ownResale = NNLoadoutResaleValue(&m_Ship.m_Loadout, &m_Ship,
                                                   &m_Inventory->m_SavedLoadout); // FUN_004c6f70
        int const partnerResale = NNLoadoutResaleValue(&m_Inventory->m_Ship.m_Loadout, &m_Inventory->m_Ship,
                                                       &m_Inventory->m_SavedLoadout);
        int shipPrice = m_ShipHullPrice - ownResale + partnerResale;
        if (shipPrice < 0) // JNS
            shipPrice = 0;
        FormatGroupedNumber(m_ToolTipText, shipPrice, IDS_SHIP_PRICE);
        m_ShipDealerShipPrice->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);

        int const cost = m_ShipHullPrice - m_PlayerShipTradeInValue - ownResale + partnerResale;
        if (m_ShipBuyProblem != nullptr && cost > (int)GetPlayerCreditsRetail()) // JLE
        {
            m_ContinueButton->Hide();
            m_ContinueText->Hide();
            FormatGroupedNumber(m_ToolTipText, cost - (int)GetPlayerCreditsRetail(), -1);
            GetIDsStringWWithRawFallback(IDS_ERR_NEED_MORE_CREDITS_FOR_SHIP, g_NNTextScratchA, g_NNTextScratchCapacity);
            swprintf(g_NNTextScratchB, 0x1000, g_NNTextScratchA, m_ToolTipText);
            m_ShipBuyProblem->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
        }
        else
        {
            m_ContinueButton->Show();
            m_ContinueText->Show();
            m_ShipBuyProblem->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
        }
    }

    // The partner just traded (+0x3b8) -- the buy / sell controls hide.
    if (m_Inventory->m_TradePending != 0)
    {
        m_BuySellTradeButton->Hide();
        m_BuyText->Hide();
        m_BuyArrow->Hide();
        m_SellText->Hide();
        m_SellArrow->Hide();
    }

    if (m_Inventory->m_CheckStockAfterBuy != 0 || m_Inventory->m_CheckHardpointAfterBuy != 0)
        m_ErrorHelp->SetProperty(TEXT_PROP_SET_IDS, 0, 0);

    // The partner's pending good no longer fits -- drop the selection when
    // it is the one selected here and nothing can be bought.
    if (m_Inventory->m_DeselectBoughtGoodIfEmpty == 0)
        return;
    m_Inventory->m_DeselectBoughtGoodIfEmpty = 0;
    if (m_SelectedIndex == -1 || m_TradeMode == TRADE_MODE_SHIP)
        return;
    unsigned const selectedGood = GetSelectedMarketGood(); // FUN_00483580
    if (maxCount != 0 || selectedGood != m_Inventory->m_PendingBuyGoodID)
        return;
    ClearSelection();
    m_ErrorHelp->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
}

intptr_t CNNDealer::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // FUN_004822a0 (RET 0xc).
    switch (msg)
    {
    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
        // The row hover goes to NN_Inventory (FUN_00479d10).
        return CNNInventory::SetProperty(msg, a, b);

    case WIN_NOTIFY_SHIP_VIEW_PICK:
        // The ship view picked an instance -- select the row of its hardpoint.
        SelectHardpoint(m_Ship.m_ShipView->GetHardpointOfInstance((long)a)); // FUN_00585e20, FUN_0047e270
        return 0;

    case WIN_NOTIFY_SHIP_VIEW_DROP:
    {
        // An item dropped on hardpoint A. The name goes into the argument's slot.
        CacheString hardpoint;
        hardpoint.m_Value = StringAlloc(reinterpret_cast<char const*>(a), false);
        if (m_Inventory != nullptr && m_Inventory->GetSelectedItem() != nullptr)
        {
            // The partner's selected item, mounted on this window's ship.
            EquipDesc* const item = m_Inventory->GetSelectedItem();
            if (item == nullptr)
                return 0;
            m_Ship.m_ShipView->CollectHPTypes(hardpoint.m_Value); // FUN_00586560
            int const filter = NNItemFilterMode(item->m_ArchID); // FUN_0047e460
            int group = 0;
            if (filter == NN_FILTER_WEAPONS)
                group = 0;
            else if (filter == NN_FILTER_EQUIPMENT)
                group = 1;
            else
                return 0;
            if (!m_Ship.m_ShipView->HasHPTypeGroup(group)) // FUN_00586800
                return 0;
            if (m_Ship.MountItem(item, &hardpoint, 0, true)) // FUN_004c6530
                m_Inventory->m_Ship.RemoveItem(item, 0);       // FUN_004c6430
            ClearSelection();
            m_Inventory->ClearSelection();
            return 0;
        }

        // This window's selected item moves to the hardpoint.
        if (GetSelectedItem() == nullptr)
            return 0;
        EquipDesc* const item = GetSelectedItem();
        if (item == nullptr)
            return 0;
        m_Ship.m_ShipView->CollectHPTypes(hardpoint.m_Value); // FUN_00586560
        int const filter = NNItemFilterMode(item->m_ArchID);
        int group = 0;
        if (filter == NN_FILTER_WEAPONS)
            group = 0;
        else if (filter == NN_FILTER_EQUIPMENT)
            group = 1;
        else
            return 0;
        if (!m_Ship.m_ShipView->HasHPTypeGroup(group)) // FUN_00586800
            return 0;
        m_Ship.SetItemHardpoint(item, hardpoint.m_Value); // FUN_004c6910
        ClearSelection();
        if (m_Inventory == nullptr)
            return 0;
        m_Inventory->ClearSelection();
        return 0;
    }

    case WIN_NOTIFY_SCROLL_VALUE:
    {
        // A slider moved -- the list scroll or the quantity slider.
        CWinControl* const slider = reinterpret_cast<CWinControl*>(a);
        if (slider == m_InventoryScroll) // +0x3d0
        {
            m_FirstRow = (int)b;
            return 0;
        }
        if (slider != m_QuantitySlider) // +0x9b8
            return 0;
        m_Quantity = (int)b;
        if (m_Quantity < 0)
            m_Quantity = 0;
        swprintf(m_ToolTipText, 0xff, L"%d", m_Quantity); // PTR_DAT_005d0ec4
        m_QuantityEdit->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
        return 0;
    }

    case WIN_NOTIFY_EDIT_CHANGED:
    {
        // The quantity edit's text changed.
        wchar_t const* const text = reinterpret_cast<wchar_t const*>(a);
        if (text == nullptr)
        {
            m_QuantitySlider->SetProperty(SCROLL_PROP_SET_VALUE, 1, 0);
            return 0;
        }
        int value = 1; // the argument's slot, 1 before swscanf
        swscanf(text, L"%d", &value);
        if (value < 1)
            m_Quantity = 1;
        else if (value > m_TransferItemMaxCount)
            m_Quantity = m_TransferItemMaxCount;
        else
            m_Quantity = value;
        swprintf(m_ToolTipText, 0xff, L"%d", m_Quantity);
        if (_wcsicmp(text, m_ToolTipText) != 0)
            m_QuantityEdit->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
        m_QuantitySlider->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)m_Quantity, 0);
        return 0;
    }

    case WIN_NOTIFY_STATIC_CLICK:
    case WIN_NOTIFY_CLICK:
    {
        CWinControl* const control = reinterpret_cast<CWinControl*>(a);
        if (control == m_CloseButton) // +0x4d8
        {
            NNMainButtonOnModalOpen(); // FUN_0045a460
            return 1;
        }
        if (control == m_BackToShipDealer) // +0x9ec
        {
            NNMainButtonOnModalOpen(); // FUN_0045a460
            // FUN_00442200(7) -- the NavBar activates its ship dealer tab.
            NavBarOpenButton(7);
            return 1;
        }
        if (control == m_ContinueButton && m_Inventory != nullptr) // +0x9e0
        {
            if (GetPlayerShipArchetypeIDRetail() == 0) // FUN_004c3e10
            {
                NNMainButtonOnModalOpen();
                return 1;
            }
            if (m_PreviewingShip != 0)
                return 1;
            BuyShip(); // FUN_00483ae0
            return 1;
        }
        if (control == m_BuySellTradeButton) // +0x9b0
        {
            if (m_TradeMode == TRADE_MODE_SHIP)
            {
                if (m_SelectedIndex != -1)
                {
                    // The partner is not null-tested.
                    m_Inventory->TakeDealerSelection(); // FUN_0047e920
                }
                else
                {
                    // The partner's selected item goes back into this
                    // (the partner's dealer's) model.
                    CNNInventory* const partner = m_Inventory;
                    EquipDesc* const item = partner->GetSelectedItem();
                    if (item != nullptr && partner->m_Dealer != nullptr &&
                        partner->m_Dealer->m_Quantity != 0)
                    {
                        int const count = partner->m_Dealer->m_Quantity;
                        item->SetEquipped(false);
                        if (partner->m_Dealer->m_Ship.AddItem(item, count, true)) // FUN_004c64b0
                            partner->m_Ship.RemoveItem(item, count);             // FUN_004c6430
                        partner->ClearSelection();
                        partner->m_SelectedItem = nullptr;         // +0x4f4
                        partner->m_Dealer->m_SelectedItem = nullptr; // dealer +0x4f4
                    }
                }
            }
            else if (m_SelectedIndex != -1)
            {
                m_Inventory->BuyFromDealer(m_Quantity); // FUN_0047eab0
                m_Inventory->m_PendingMountHardpoint.Clear();
            }
            else
            {
                m_Inventory->SellSelected(m_Quantity); // FUN_0047eea0
            }

            // The quantity goes back to 1.
            m_Quantity = 1;
            m_QuantitySlider->SetProperty(SCROLL_PROP_SET_VALUE, 1, 0);
            swprintf(m_ToolTipText, 0xff, L"%d", m_Quantity);
            m_QuantityEdit->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
            return 1;
        }

        // A control of a row (every row is tested; retail does not stop at
        // the first match). A click on the row's button also clears +0x984.
        for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
        {
            if (control != m_ItemButton[row] && control != m_ItemView[row] &&
                control != m_ItemGoodDeal[row])
                continue;
            if (control == m_ItemButton[row])
                m_Field984 = 0;
            SelectDealerRow(row, 1); // FUN_00482120
            m_ShowShipInfoCard = 0;
            if (m_Inventory != nullptr)
                m_Inventory->ClearSelection();
        }

        // The filter buttons (the partner follows this window's mode) and
        // the ship view's info button.
        int newMode = -1;
        if (control == m_FilterCargoBay)
            newMode = NN_FILTER_CARGO_BAY;
        else if (control == m_FilterWeapons)
            newMode = NN_FILTER_WEAPONS;
        else if (control == m_FilterEquipment)
            newMode = NN_FILTER_EQUIPMENT;
        else if (control == m_FilterCommodity)
            newMode = NN_FILTER_COMMODITY;
        else if (control == m_FilterAmmo)
            newMode = NN_FILTER_AMMO;
        if (newMode != -1)
        {
            SetMode(newMode, true); // FUN_0047f240
            if (m_Inventory != nullptr)
                m_Inventory->SetMode(m_Mode, true);
            return 0;
        }
        if (control == m_Ship.m_InfoText) // +0x344 "ShipView_Info"
        {
            SelectDealerRow(-1, 1);
            m_ShowShipInfoCard = 1;
        }
        return 0;
    }

    default:
        return 0;
    }
}

void CNNDealer::ShowErrorText(unsigned ids, int arg)
{
    // FUN_0047fd50 (RET 8). No control pointer is null-tested.
    m_ErrorHelp->Show(); // +0x9d4 shown

    // Hide the rest (property 1, 1).
    m_BuyText->Hide();            // +0x9a0
    m_BuyArrow->Hide();           // +0x9a4
    m_SellText->Hide();           // +0x9a8
    m_SellArrow->Hide();          // +0x9ac
    m_BuySellTradeButton->Hide(); // +0x9b0
    m_QuantityPrompt->Hide();     // +0x9b4
    m_QuantitySlider->Hide();     // +0x9b8
    m_QuantityText->Hide();       // +0x9bc
    m_QuantityPrice->Hide();      // +0x9c0
    m_QuantityTotal->Hide();      // +0x9c4
    m_TransferPriceText->Hide();  // +0x380
    m_QuantityTotalText->Hide();  // +0x9c8
    m_QuantityEdit->Hide();       // +0x9cc
    m_PlusMinus->Hide();          // +0x9d8

    // No argument -- the ids goes to the control as is (property 0x1e).
    if (arg == 0)
    {
        m_ErrorHelp->SetProperty(TEXT_PROP_SET_IDS, ids, 0);
        return;
    }

    // The ids' string (FUN_004347e0, DAT_006119f8 wchars into
    // DAT_0066dc60) is the format of swprintf into DAT_0066fc60 (property 0x1d).
    GetIDsStringWWithRawFallback(ids, g_NNTextScratchA, g_NNTextScratchCapacity);
    swprintf(g_NNTextScratchB, 0x1000, g_NNTextScratchA, arg);
    m_ErrorHelp->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
}

void CNNDealer::SelectDealerRow(int row, int /*Unused*/)
{
    // FUN_00482120 (RET 8). The second argument is never read.
    SelectRow(row, 1); // FUN_0047e0e0

    // Quantity 1 on the slider and the edit box.
    m_Quantity = 1;
    m_QuantitySlider->SetProperty(SCROLL_PROP_SET_VALUE, 1, 0);
    swprintf(m_ToolTipText, 0xff, L"%d", m_Quantity); // PTR_DAT_005d0ec4, into +0x508
    m_QuantityEdit->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);

    // The row's item on the ship model; the flag byte reuses the first
    // argument's slot ([ESP+0x10]).
    bool const flag = m_TradeMode == TRADE_MODE_SHIP || m_TradeMode == TRADE_MODE_EQUIPMENT;
    EquipDesc* const item = GetSelectedItem(); // FUN_0047e790
    m_Ship.ShowItem(item, flag, item != nullptr ? NNItemFilterMode(item->m_ArchID) : NN_FILTER_NONE); // FUN_004c6a50

    // A commodity dealer puts its partner on the cargo filter.
    if (m_Inventory != nullptr && m_TradeMode == TRADE_MODE_COMMODITY && m_Inventory->m_Mode != NN_FILTER_COMMODITY)
        m_Inventory->SetMode(NN_FILTER_COMMODITY, false); // FUN_0047f240

    // The partner's +0x394 names the hardpoint the selected good would go
    // on (this dealer's weapons / equipment filters).
    if (m_Inventory != nullptr)
    {
        m_Inventory->m_PendingMountHardpoint.Clear();
        unsigned const goodID = GetSelectedMarketGood(); // FUN_00483580
        if (goodID != 0 && (m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT))
        {
            char const* const hardpoint =
                m_Inventory->m_Ship.m_ShipView->FindHardpointForGood(goodID, false); // FUN_00585f20
            if (hardpoint != nullptr)
                m_Inventory->m_PendingMountHardpoint.m_Value = StringAlloc(hardpoint, false);
        }
    }

    // The partner's selection is cleared (the inlined sequence, including
    // its dealer's +0x4e8 / +0x4ec).
    if (m_Inventory != nullptr)
        m_Inventory->ClearSelection();
}

void CNNDealer::BuyShip()
{
    // Retail reads the partner window (+0x974) here and below without a test; the port leaves
    // without a purchase when there is none, as RestorePlayerShipView does.
    if (m_Inventory == nullptr)
        return;

    // FUN_00483ae0. The cost: the package's price less the old ship's trade-in, less what the
    // market pays for this window's loadout, plus what it pays for the partner's.
    int const ownResale = NNLoadoutResaleValue(&m_Ship.m_Loadout, &m_Ship,
                                               &m_Inventory->m_SavedLoadout); // FUN_004c6f70
    int const partnerResale = NNLoadoutResaleValue(&m_Inventory->m_Ship.m_Loadout, &m_Inventory->m_Ship,
                                                   &m_Inventory->m_SavedLoadout);
    int const cost = m_ShipHullPrice - m_PlayerShipTradeInValue - ownResale + partnerResale;
    if ((int)GetPlayerCreditsRetail() < cost) // FUN_004c4ce0, signed (JGE)
    {
        // FUN_00489e80(DAT_00671c74, 0) -- the "not_enough_money" voice.
        NNVoiceEnqueue(g_NNVoiceNotEnoughMoneyID, 0);
        return;
    }

    // FUN_0043a510(DAT_0066873c) on DAT_00668708 (not null-tested), then
    // FUN_00438220(base, +0x97c, 1) -- the server is asked to sell the player the package.
    {
        unsigned const baseID = GetClientLocationCurrentBase();
        ClientMarketRequestBuy(GetClientLocationBaseMarket(baseID), baseID,
                               (unsigned)m_ShipPackageGoodID, 1);
    }

    // The new loadout is the partner's (it shows the new ship); the ship
    // archetype is this window's.
    EquipDescList newLoadout = m_Inventory->m_Ship.m_Loadout; // std::list copy ctor
    unsigned const shipArchID = m_Ship.m_ShipArchID;      // +0x348

    // The player's collision groups, every one at full health.
    std::list<CollisionGroupDesc> groups;
    std::list<CollisionGroupDesc> const& playerGroups = GetPlayerCollisionGroupListRetail(); // FUN_004c3f00
    groups.insert(groups.begin(), playerGroups.begin(), playerGroups.end());
    for (std::list<CollisionGroupDesc>::iterator it = groups.begin(); it != groups.end(); ++it)
        it->health = 1.0f; // +0xc of the node
    ReqPlayerCollisionGroupsRetail(&groups); // FUN_004c3f10

    m_Ship.Clear();             // FUN_004c6250
    m_Inventory->m_Ship.Clear();

    ReqPlayerCashRetail((int)GetPlayerCreditsRetail() - cost); // FUN_004c4cc0
    ReqPlayerEquipmentRetail(&newLoadout);  // FUN_004c4040
    ReqPlayerShipArchRetail(shipArchID);    // FUN_004c3df0
    ReqPlayerHullStatusRetail(1.0f);        // FUN_004c4f50

    // FUN_004427e0(1) -- the NavBar's repair tab disabled (the new ship
    // is undamaged).
    NavBarRefreshRepairTab(true);

    g_WeaponGroups.Clear(); // FUN_004f6190
    HUDPostCommand(USER_INVENTORY_CLOSE, 0); // FUN_005763b0

    // FUN_00489e80(DAT_00671c60, 0) -- the "ship_purchase_complete" voice.
    NNVoiceEnqueue(g_NNVoiceShipPurchaseCompleteID, 0);
}

void CNNDealer::RefreshMarketList()
{
    // FUN_00482a90. FUN_0043a510(DAT_0066873c) on DAT_00668708 (not
    // null-tested: FUN_00437f70 runs on it as it is).
    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());

    // The commodity dealer lists the cargo filter and collects category 0, the equipment dealer
    // category 1. Any other mode passes an uninitialised local in retail; the only callers are
    // Update (trade modes 1 and 3 only) and this function itself (same mode), so that path is
    // never taken.
    unsigned category = 0;
    if (m_TradeMode == TRADE_MODE_COMMODITY)
        m_Mode = 4; // +0x32c
    else if (m_TradeMode == TRADE_MODE_EQUIPMENT)
        category = 1;

    // The market's goods of that category (FUN_00437f70) into a local list,
    // then FUN_00483230 (mode 3) or FUN_00482f10 orders it.
    std::list<ClientMarketGood const*> goods;
    ClientMarketCollectCategory(market, &goods, category);
    if (m_TradeMode == TRADE_MODE_EQUIPMENT)
        SortEquipmentMarketGoods(&goods); // FUN_00483230
    else
        SortMarketGoodsByName(&goods);    // FUN_00482f10

    // One row per entry in stock (+0x1c > 0; the signed clamp
    // is then always taken).
    int counter = 0;                           // [ESP+0x14]
    ClientMarketGood const* selected = nullptr; // [ESP+0x1c]
    for (std::list<ClientMarketGood const*>::iterator it = goods.begin(); it != goods.end(); ++it)
    {
        ClientMarketGood const* const entry = *it;
        if (entry->stock <= 0)
            continue;
        int const stock = entry->stock;

        // The filter -- the archetype's own in mode 3, otherwise 4, or 5
        // while docked at a base whose market prices the good at exactly 0.0 (FCOMP 0, TEST
        // AH,0x44 + JP: only "equal" falls through to the 5).
        unsigned const archID = Good2Arch(entry->info.goodID);
        int filter = NN_FILTER_COMMODITY;
        if (m_TradeMode == TRADE_MODE_EQUIPMENT)
            filter = NNItemFilterMode(archID); // FUN_0047e460
        else
        {
            unsigned const baseID = GetClientLocationCurrentBase();
            if (baseID != 0)
            {
                ClientMarket* const baseMarket = GetClientLocationBaseMarket(baseID);
                if (baseMarket != nullptr &&
                    (double)ClientMarketGetPrice(baseMarket, Arch2Good(archID)) ==
                        0.0)
                    filter = NN_FILTER_NONE;
            }
        }

        // FillItemRow(&Counter, arch, filter, stock, package price, 0, 0,
        // 0, 0, the CanBuyGood byte, 0, 0, 0).
        int const price = GetMarketPackagePrice(entry->info.goodID); // FUN_0047f040
        unsigned char const canBuy = (unsigned char)(entry->canBuyFlags & 0xff);
        bool const rowSelected =
            FillItemRow(&counter, archID, filter, stock, price, 0, 0, 0, 0, canBuy, 0, 0, 0);

        // The first entry FillItemRow reports as the selected row.
        if (selected == nullptr && rowSelected)
            selected = entry;
    }

    // That entry's archetype on the info card.
    if (selected != nullptr)
        ShowInfoCard(Good2Arch(selected->info.goodID), 0); // FUN_0047ba90

    m_Field4e2 = 0;
    UpdateRowVisibility(counter); // FUN_0047f3e0

    // The row count changed -- rescale the scroll bar, keep no gap below the
    // last row, build the list again.
    if (counter != m_LastRowCount)
    {
        if (m_InventoryScroll != nullptr)
            m_InventoryScroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(counter - 1));
        if (m_FirstRow != 0 &&
            (unsigned)(m_FirstRow + 5) > (unsigned)counter)
        {
            if ((unsigned)counter > 5)
                m_FirstRow = counter - 5;
            else
                m_FirstRow = 0;
            if (m_InventoryScroll != nullptr)
                m_InventoryScroll->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)m_FirstRow, 0);
        }
        m_LastRowCount = counter;
        RefreshMarketList();
    }

    // Unsigned compare.
    if (counter == 0)
        m_SelectedIndex = -1;
    if ((unsigned)m_SelectedIndex >= (unsigned)counter)
        m_SelectedIndex = -1;

    // The equipment dealer points the partner's ship view at the good.
    if (m_TradeMode == TRADE_MODE_EQUIPMENT)
    {
        unsigned const goodID = GetSelectedMarketGood(); // FUN_00483580
        if (goodID != 0 && m_Inventory != nullptr)
            m_Inventory->m_Ship.m_ShipView->SelectGood(goodID, true); // FUN_00585d90
    }
}

bool CNNDealer::CanBuyGood(unsigned goodID)
{
    // FUN_00482e00. Callers: the market list sorts FUN_00482f10 and FUN_00483230.
    if (m_TradeMode != TRADE_MODE_EQUIPMENT) // +0x978
        return true;

    // Not docked (DAT_0066873c), or no market (FUN_0043a510 on
    // DAT_00668708, null-tested) -- false.
    unsigned const baseID = GetClientLocationCurrentBase();
    if (baseID == 0)
        return false;
    ClientMarket* const market = GetClientLocationBaseMarket(baseID);
    if (market == nullptr)
        return false;

    // The good's required rank, the player's rank, then the required feeling against +0x990:
    // x87 goes on when the requirement is below or equal (or unordered); above the base's
    // feeling -- false.
    float const rankRequired = ClientMarketGetMinLevel(market, goodID); // FUN_00438160
    int const rank = GetPlayerRankLevelRetail();                        // FUN_004c55d0
    float const feelingRequired = ClientMarketGetMinRep(market, goodID); // FUN_004381c0
    if ((double)feelingRequired > (double)m_BaseFeeling)
        return false;

    // A rank in 0..0x3e6 below the requirement (x87: only "less"), in single player (tested
    // last) -- false.
    if (rank >= 0 && rank < 0x3e7 &&
        (double)rank < (double)rankRequired && SinglePlayer())
        return false;

    // The partner's weapons / equipment filters (+0x32c 0 or 2): no hardpoint for the good at
    // all (FUN_00585f20(GoodId, 1)) -- false. Retail (0x00482ea1) reads the partner untested;
    // the port treats a missing partner as one with no filter.
    int const filter = (m_Inventory != nullptr) ? m_Inventory->m_Mode : NN_FILTER_NONE;
    if (filter == NN_FILTER_WEAPONS || filter == NN_FILTER_EQUIPMENT)
    {
        if (m_Inventory->m_Ship.m_ShipView->FindHardpointForGood(goodID, true) == nullptr)
            return false;
    }

    // The ammo filter needs a launcher for it in the partner's loadout
    // (FUN_00482d80 on +0x34c with Good2Arch(GoodId)); every other case -- true.
    if (m_Inventory != nullptr && m_Inventory->m_Mode == 1)
        return NNListHasLauncherFor(&m_Inventory->m_Ship.m_Loadout, Good2Arch(goodID));
    return true;
}

// Helpers local to this file.
namespace
{
    // The CanBuyGood byte the two sorts keep in the low byte of the market entry's +0x24. Retail
    // writes through the list's entry pointer into the market itself; the port's list holds const
    // pointers (ClientMarketCollectCategory), so the store casts the const away.
    void NNDealerSetCanBuyByte(ClientMarketGood const* entry, bool canBuy)
    {
        ClientMarketGood* const writable = const_cast<ClientMarketGood*>(entry);
        writable->canBuyFlags = (writable->canBuyFlags & ~0xffu) | (canBuy ? 1u : 0u);
    }

    unsigned char NNDealerCanBuyByte(ClientMarketGood const* entry)
    {
        return (unsigned char)(entry->canBuyFlags & 0xff);
    }
} // namespace

// FUN_00482f10's 8-byte record: the entry and its index into the name buffer.
struct NNDealerNameSortRecord
{
    ClientMarketGood const* entry; // +0
    int nameIndex;                  // +4
};

void CNNDealer::SortMarketGoodsByName(std::list<ClientMarketGood const*>* goods)
{
    // FUN_00482f10.
    int const count = (int)goods->size();
    std::vector<NNDealerNameSortRecord> records((size_t)count);
    std::vector<wchar_t> names((size_t)count * 0x40);

    // Per node, in list order: the record {entry, i}, the entry's CanBuyGood
    // byte (FUN_00482e00), and the name -- FUN_004347e0(DAT_0067eca8, Equipment +0x14, name,
    // 0x40) of GetEquipment(Good2Arch(good)), or an empty string without one.
    int index = 0;
    for (std::list<ClientMarketGood const*>::iterator it = goods->begin(); it != goods->end();
         ++it, ++index)
    {
        ClientMarketGood const* const entry = *it;
        records[index].entry = entry;
        records[index].nameIndex = index;
        NNDealerSetCanBuyByte(entry, CanBuyGood(entry->info.goodID));
        Archetype::CEquipmentArchetype const* const equip =
            Archetype::GetEquipment(Good2Arch(entry->info.goodID));
        wchar_t* const name = &names[(size_t)index * 0x40];
        if (equip == nullptr)
            name[0] = L'\0';
        else
            GetIDsStringWWithRawFallback((unsigned)equip->m_IDsName, name, 0x40);
    }

    // Bubble passes until one makes no swap. A pair swaps when the first cannot be bought and
    // the second can, or both bytes are equal and _wcsicmp(first name, second name) > 0.
    bool sorted = false;
    while (!sorted)
    {
        sorted = true;
        for (int pair = 0; pair < count - 1; ++pair)
        {
            NNDealerNameSortRecord& a = records[pair];
            NNDealerNameSortRecord& b = records[pair + 1];
            unsigned char const canBuyA = NNDealerCanBuyByte(a.entry);
            unsigned char const canBuyB = NNDealerCanBuyByte(b.entry);
            bool swap = false;
            if (canBuyA == 0 && canBuyB != 0)
                swap = true;
            else if (canBuyA == canBuyB &&
                     _wcsicmp(&names[(size_t)a.nameIndex * 0x40],
                              &names[(size_t)b.nameIndex * 0x40]) > 0)
                swap = true;
            if (!swap)
                continue;

            NNDealerNameSortRecord const saved = a;
            a = b;
            b = saved;
            sorted = false;
        }
    }

    // Every node erased (FUN_00516f70), then one node per record appended
    // in order; the two buffers freed.
    goods->clear();
    for (int out = 0; out < count; ++out)
        goods->push_back(records[out].entry);
}

// FUN_00483230's 0x10-byte record.
struct NNDealerEquipSortRecord
{
    ClientMarketGood const* entry; // +0x0
    int classValue;                      // +0x4 Equipment vt+0x10 (get_class_type), 0 without one
    int special;                   // +0x8 the byte flag, zero-extended
    float price;                    // +0xc
};

void CNNDealer::SortEquipmentMarketGoods(std::list<ClientMarketGood const*>* goods)
{
    // FUN_00483230.
    int const count = (int)goods->size();
    std::vector<NNDealerEquipSortRecord> records((size_t)count);

    // Per node, in list order.
    int index = 0;
    for (std::list<ClientMarketGood const*>::iterator it = goods->begin(); it != goods->end();
         ++it, ++index)
    {
        ClientMarketGood const* const entry = *it;
        bool special = false;
        int classValue = 0;

        // The price as an unsigned 32-bit value, rounded to float.
        int const packagePrice = GetMarketPackagePrice(entry->info.goodID); // FUN_0047f040
        float const price = (float)(unsigned)packagePrice;

        NNDealerSetCanBuyByte(entry, CanBuyGood(entry->info.goodID));

        // The class and the flag.
        Archetype::CEquipmentArchetype const* const equip =
            Archetype::GetEquipment(Good2Arch(entry->info.goodID));
        if (equip != nullptr)
        {
            classValue = (int)equip->GetClassType(); // vt+0x10
            if (classValue == Archetype::A_CLASS_GUN) // 0x11
            {
                // A gun is special when it is an auto turret (+0xba), or when its projectile
                // (+0x98, not IsEmpty, GetEquipmentByName) is a munition (0x1f) with a seeker
                // (+0x90 != 0).
                Archetype::CGunArchetype const* const gun = static_cast<Archetype::CGunArchetype const*>(equip);
                if (gun->IsAutoTurret())
                    special = true;
                else if (!gun->m_ProjectileArchetype.IsEmpty())
                {
                    Archetype::CEquipmentArchetype const* const projectile =
                        Archetype::GetEquipmentByName(gun->m_ProjectileArchetype);
                    if (projectile != nullptr &&
                        projectile->GetClassType() == Archetype::A_CLASS_MUNITION &&
                        static_cast<Archetype::CMunitionArchetype const*>(projectile)->m_Seeker != 0)
                        special = true;
                }
            }
            else if (classValue == Archetype::A_CLASS_MUNITION) // 0x1f
            {
                // A munition is special when its hp type (+0xa8) is 0xa or 0x23.
                unsigned const hpType = static_cast<Archetype::CMunitionArchetype const*>(equip)->m_HPType;
                if (hpType == HP_TYPE_TORPEDO || hpType == HP_TYPE_TORPEDO_SPECIAL2)
                    special = true;
            }
        }

        records[index].entry = entry;
        records[index].classValue = classValue;
        records[index].special = special ? 1 : 0;
        records[index].price = price;
    }

    // Bubble passes until one makes no swap. A pair swaps when the first cannot be bought and the second can; with equal bytes,
    // when the first's class is greater (JG), or with equal classes its flag is greater (JG),
    // or with equal flags its price is greater (x87: less, equal and unordered keep the order).
    bool sorted = false;
    while (!sorted)
    {
        sorted = true;
        for (int pair = 0; pair < count - 1; ++pair)
        {
            NNDealerEquipSortRecord& a = records[pair];
            NNDealerEquipSortRecord& b = records[pair + 1];
            unsigned char const canBuyA = NNDealerCanBuyByte(a.entry);
            unsigned char const canBuyB = NNDealerCanBuyByte(b.entry);
            bool swap = false;
            if (canBuyA == 0 && canBuyB != 0)
                swap = true;
            else if (canBuyA == canBuyB)
            {
                if (a.classValue > b.classValue)
                    swap = true;
                else if (a.classValue == b.classValue)
                {
                    if (a.special > b.special)
                        swap = true;
                    else if (a.special == b.special &&
                             (double)a.price > (double)b.price)
                        swap = true;
                }
            }
            if (!swap)
                continue;

            NNDealerEquipSortRecord const saved = a;
            a = b;
            b = saved;
            sorted = false;
        }
    }

    // Every node unlinked and freed, one node per record appended in order;
    // the record buffer freed.
    goods->clear();
    for (int out = 0; out < count; ++out)
        goods->push_back(records[out].entry);
}

int CNNDealer::GetMaxBuyCount(unsigned goodID, int* outReason)
{
    // FUN_004837a0. Caller: Update.
    *outReason = BUY_REASON_NONE;
    if (GetPlayerShipArchetypeIDRetail() == 0) // FUN_004c3e10
    {
        *outReason = BUY_REASON_NO_SHIP;
        return 0;
    }
    if (goodID == 0)
        return 0;

    // FUN_0043a510(DAT_0066873c) on DAT_00668708 (not null-tested) and its
    // entry FUN_00437d90(GoodId); no entry, or none in stock (+0x1c <= 0) -- 0.
    ClientMarketGood const* const entry =
        ClientMarketFindEntry(GetClientLocationBaseMarket(GetClientLocationCurrentBase()), goodID);
    if (entry == nullptr || entry->stock <= 0)
        return 0;

    // n = credits / the package price (unsigned); n <= 0 (signed) -- reason 2. Retail divides
    // without a zero test (0048381a, a divide error for a package price of 0); the port reads
    // a price of 0 as "no credit limit" (INT_MAX), so the hold, the stock and the other caps
    // below decide.
    unsigned const packagePrice =
        (unsigned)GetMarketPackagePrice(entry->info.goodID); // FUN_0047f040
    int count = packagePrice != 0
                    ? (int)(GetPlayerCreditsRetail() / packagePrice) // FUN_004c4ce0
                    : INT_MAX;
    if (count <= 0)
    {
        *outReason = BUY_REASON_NO_CREDITS;
        return 0;
    }

    // With a partner, refresh its hardpoint hint (+0x394) when it is empty:
    // clear it, then for this window's weapons / equipment filters (+0x32c 0 or 2) the
    // hardpoint FUN_00585f20(selected good, 0) finds. A named hardpoint means one at a time:
    // min(n, min(stock, 1)).
    if (m_Inventory != nullptr)
    {
        if (m_Inventory->m_PendingMountHardpoint.m_Value[0] == '\0')
        {
            m_Inventory->m_PendingMountHardpoint.Clear();
            unsigned const selected = GetSelectedMarketGood(); // FUN_00483580
            if (selected != 0 && (m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT))
            {
                char const* const hardpoint =
                    m_Inventory->m_Ship.m_ShipView->FindHardpointForGood(selected, false);
                if (hardpoint != nullptr)
                    m_Inventory->m_PendingMountHardpoint.m_Value = StringAlloc(hardpoint, false);
            }
        }
        if (m_Inventory->m_PendingMountHardpoint.m_Value[0] != '\0')
        {
            int cap = entry->stock;
            if (cap > 1)
                cap = 1;
            return count >= cap ? cap : count;
        }
    }

    // The hold cap -- (hold size FUN_004c4610 - used FUN_004c4640) / the good's volume
    // (Equipment +0x5c) when Good2Arch and GetEquipment answer and the volume is not 0.0 (x87:
    // only "equal" takes the stock branch); otherwise the stock. ftol either way.
    unsigned const archID = Good2Arch(entry->info.goodID);
    double holdValue = (double)entry->stock;
    if (archID != 0)
    {
        Archetype::CEquipmentArchetype const* const equip = Archetype::GetEquipment(archID);
        if (equip != nullptr && (double)equip->m_Volume != 0.0)
        {
            float const holdSize = GetPlayerShipHoldSizeRetail(); // FUN_004c4610
            float const used =
                GetPlayerEquipDescListRetail().GetCargoSpaceOccupied(); // FUN_004c4640
            holdValue = ((double)holdSize - (double)used) /
                        (double)equip->m_Volume;
        }
    }
    int const holdCap = (int)holdValue; // ftol, [ESP+0x14]

    // n = min(n, hold cap, stock), at least 0.
    if (count >= holdCap)
        count = holdCap;
    if (count >= entry->stock)
        count = entry->stock;
    if (count < 0)
        count = 0;

    // The partner's weapons / equipment / cargo filters (+0x32c 0, 2, 3) take one at a time (a
    // missing partner caps nothing; retail reads it untested), except the
    // nanobots (DAT_00674a8c) and shield batteries (DAT_00674a88) under the cargo filter, which
    // are capped by the player ship's limit (Ship +0x140 / +0x144, a negative limit caps
    // nothing) less the count already carried (find_matching_cargo(arch, 0, 1.0f) on the
    // partner's loadout); none left -- reason 9 / 10 and n = 0.
    int const partnerMode = (m_Inventory != nullptr) ? m_Inventory->m_Mode : NN_FILTER_NONE;
    if (partnerMode == NN_FILTER_WEAPONS || partnerMode == NN_FILTER_EQUIPMENT || partnerMode == NN_FILTER_CARGO_BAY)
    {
        bool const packedGood =
            partnerMode == NN_FILTER_CARGO_BAY && (archID == g_NanobotArchID || archID == g_ShieldBatteryArchID);
        if (!packedGood && count > 1)
            count = 1;

        if (packedGood)
        {
            Archetype::CShipArchetype const* const playerShipArch =
                Archetype::GetShip(GetPlayerShipArchetypeIDRetail()); // FUN_004c3e10
            if (playerShipArch != nullptr)
            {
                if (archID == g_NanobotArchID)
                {
                    EquipDesc const* const carried =
                        m_Inventory->m_Ship.m_Loadout.FindMatchingCargo(g_NanobotArchID, 0, 1.0f);
                    int const carriedCount = carried != nullptr ? carried->m_Count : 0;
                    int const limit = playerShipArch->m_NanobotLimit; // retail +0x140
                    int const room = limit - carriedCount;
                    if (count > room && limit >= 0)
                        count = room;
                    if (count <= 0)
                    {
                        *outReason = BUY_REASON_NANOBOT_LIMIT;
                        count = 0;
                    }
                }
                else if (archID == g_ShieldBatteryArchID)
                {
                    EquipDesc const* const carried =
                        m_Inventory->m_Ship.m_Loadout.FindMatchingCargo(g_ShieldBatteryArchID, 0, 1.0f);
                    int const carriedCount = carried != nullptr ? carried->m_Count : 0;
                    int const limit = playerShipArch->m_ShieldBatteryLimit; // retail +0x144
                    int const room = limit - carriedCount;
                    if (count > room && limit >= 0)
                        count = room;
                    if (count <= 0)
                    {
                        *outReason = BUY_REASON_SHIELD_BATTERY_LIMIT;
                        count = 0;
                    }
                }
            }
        }
    }

    // The ammo filter (partner +0x32c == 1), with no reason yet: capped by
    // MAX_PLAYER_AMMO less the count carried; none left -- reason 11, 0. A reason already set
    // returns n as it stands.
    if (m_Inventory != nullptr && m_Inventory->m_Mode == 1)
    {
        if (*outReason != BUY_REASON_NONE)
            return count;
        int room = g_MaxPlayerAmmo;
        EquipDesc const* const carried = m_Inventory->m_Ship.m_Loadout.FindMatchingCargo(archID, 0, 1.0f);
        if (carried != nullptr)
            room -= carried->m_Count;
        if (count > room)
            count = room;
        if (count <= 0)
        {
            *outReason = BUY_REASON_AMMO_LIMIT;
            return 0;
        }
    }

    // A reason, or a positive hold cap, returns n; otherwise reason 1, 0.
    if (*outReason != BUY_REASON_NONE)
        return count;
    if (holdCap > 0)
        return count;
    *outReason = BUY_REASON_HOLD_FULL;
    return 0;
}

void CNNDealer::RestorePlayerShipView()
{
    // FUN_00482040.
    m_PreviewingShip = 0;
    if (m_Inventory == nullptr)
        return;

    m_ContinueText->SetProperty(TEXT_PROP_SET_IDS, 0x461, 0);
    m_ContinueButton->SetProperty(WIN_PROP_TOOL_TIP, 0x330, 0);
    m_BuyText->SetProperty(TEXT_PROP_SET_IDS, 0x48a, 0);
    m_SellText->SetProperty(TEXT_PROP_SET_IDS, 0x48a, 0); // +0x9a8

    // +0x9fc = FUN_004c6e90(partner ship arch (+0x348), 1), the value of
    // the partner's ship at this base.
    m_PlayerShipTradeInValue = NNShipResaleValue(m_Inventory->m_Ship.m_ShipArchID, true);

    // The partner shows this dealer's ship and loadout.
    m_Inventory->m_Ship.m_ShipArchID = m_Ship.m_ShipArchID;
    m_Inventory->m_Ship.LoadShip(&m_Ship.m_Loadout, 1);
    m_Inventory->m_Ship.m_ShipView->BuildHardpointList(); // FUN_00586b70

    // Tail jump to FUN_0047af30 on the partner.
    m_Inventory->TransferEquipmentFromDealer();
}

void CNNDealer::ShowShipPackage(unsigned goodID)
{
    // FUN_00483d40 (RET 4). Only the ship dealer (trade mode 2) shows packages.
    if (m_TradeMode != TRADE_MODE_SHIP)
        return;

    // No ship until the package resolves; the partner's filter mode.
    m_Ship.m_ShipArchID = 0;
    m_Mode = m_Inventory->m_Mode;
    CGoodInfo const* const package = GoodList::FindByID(goodID);
    if (package == nullptr)
        return;

    // Remember the package, show its hull (the hull good is not
    // null-tested) with the package's first addon list (GoodInfo +0x94).
    m_ShipPackageGoodID = (int)package->m_ID;
    CGoodInfo const* const hull = GoodList::FindByID(package->m_HullGoodID);
    m_Ship.m_ShipArchID = hull->m_ShipArchID;
    // Retail hands the GoodInfo's list itself to FUN_004c62b0; the port's GoodInfo keeps the
    // addons in a vector (GoodList.h), so they are copied into an EquipDescList first.
    EquipDescList addons;
    addons.m_Items.assign(package->m_AddonLow.begin(), package->m_AddonLow.end());
    m_Ship.LoadShip(&addons, 0);

    // +0x9f8 = ftol(the hull's price in the market of the base the player
    // is at): FUN_0043a510(DAT_0066873c) on DAT_00668708 (null-tested), then
    // FUN_00438060(Hull->Id).
    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    if (market != nullptr)
        m_ShipHullPrice = (int)ClientMarketGetPrice(market, hull->m_ID);
}

unsigned CNNDealer::GetSelectedMarketGood()
{
    // FUN_00483580. A selection, and a commodity or equipment dealer.
    if (m_SelectedIndex == -1)
        return 0;
    if (m_TradeMode != TRADE_MODE_COMMODITY && m_TradeMode != TRADE_MODE_EQUIPMENT)
        return 0;

    // No room loaded (DAT_00668740) -- 0.
    if (GetClientLocationCurrentRoom() == 0)
        return 0;

    // FUN_0043a510(DAT_0066873c) on DAT_00668708 (not null-tested); its
    // goods of category m_TradeMode == TRADE_MODE_EQUIPMENT (FUN_00437f70) into a local list, ordered by
    // FUN_00483230 (trade mode 3) or FUN_00482f10 -- the same list RefreshMarketList shows.
    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    std::list<ClientMarketGood const*> goods;
    ClientMarketCollectCategory(market, &goods, m_TradeMode == TRADE_MODE_EQUIPMENT ? 1u : 0u);
    if (m_TradeMode == TRADE_MODE_EQUIPMENT)
        SortEquipmentMarketGoods(&goods); // FUN_00483230
    else
        SortMarketGoodsByName(&goods);    // FUN_00482f10

    // Count the entries in stock (+0x1c > 0) -- in trade mode 3 only those whose
    // NNItemFilterMode(Good2Arch(good)) is this window's filter (+0x32c) -- and return the good
    // id of the m_SelectedIndex-th; 0 when the list runs out.
    int row = 0;
    for (std::list<ClientMarketGood const*>::iterator it = goods.begin(); it != goods.end(); ++it)
    {
        ClientMarketGood const* const entry = *it;
        if (entry->stock <= 0)
            continue;
        if (m_TradeMode == TRADE_MODE_EQUIPMENT && NNItemFilterMode(Good2Arch(entry->info.goodID)) != m_Mode)
            continue;
        if (row == m_SelectedIndex)
            return entry->info.goodID;
        ++row;
    }
    return 0;
}

float CNNDealer::GetBaseFactionFeeling()
{
    // FUN_00483df0 (cdecl).
    Universe::ISystem const* const system =
        Universe::GetSystem(GetPlayerStarSystemIDRetail()); // FUN_004c4830
    if (system == nullptr)
        return 1.0f; // DAT_005c75dc

    // The system object the player's base docks with.
    unsigned const baseID = GetPlayerBaseIDRetail(); // *FUN_004c4900 = DAT_00673358
    Universe::SystemObject object;
    unsigned const count = (unsigned)system->GetObjectCount(); // vt+0x3c
    for (unsigned index = 0; index < count; ++index)
    {
        if (!system->GetSystemObject(index, &object)) // vt+0x40
            continue;
        if (object.dockWith != baseID)
            continue;

        // The feeling of the player's group towards the object's
        // reputation group; a non-zero result means none, 1.0.
        int const playerGroup = GetPlayerRepVibeRetail(); // FUN_004c4670, DAT_0061226c
        FixedString<16> groupName;
        groupName = object.reputation.data;
        unsigned const group = Reputation::GetID(groupName);
        float feeling = 0.0f;
        if (Reputation::Vibe::GetGroupFeelingsTowards(playerGroup, group, feeling) != 0)
            return 1.0f;
        return feeling;
    }
    return 1.0f;
}

void CNNDealer::ApplyPlayerStatsFeeling(int count, PlayerStatsRepEntry const* table)
{
    // FUN_00483f30 (cdecl; the only caller is FUN_004a8e40).
    CNNDealer* const dealer = static_cast<CNNDealer*>(Win3DFindByName("NN_Dealer"));
    if (dealer == nullptr)
        return;
    Universe::ISystem const* const system =
        Universe::GetSystem(GetPlayerStarSystemIDRetail()); // FUN_004c4830
    if (system == nullptr)
        return;

    // The first system object whose dock_with (+0x80) is the player's base; an index Slot16
    // refuses is passed over. The count is unsigned.
    unsigned const baseID = GetPlayerBaseIDRetail(); // *FUN_004c4900
    Universe::SystemObject object;
    unsigned const objectCount = (unsigned)system->GetObjectCount(); // vt+0x3c
    unsigned index = 0;
    for (;;)
    {
        if (index >= objectCount)
            return;
        if (system->GetSystemObject(index, &object) && object.dockWith == baseID) // vt+0x40
            break;
        ++index;
    }

    // Retail calls FUN_004c4670 and drops its result; it only reads DAT_0061226c, so the call
    // has no effect and is not ported. The nickname's length is clamped to 15.
    FixedString<16> groupName;
    groupName = object.reputation.data;
    // -1 ends the call.
    unsigned const group = Reputation::GetID(groupName);
    if (group == 0xffffffff)
        return;

    // The first entry with that group id (signed count) hands
    // its value to the dealer's +0x990.
    for (int entry = 0; entry < count; ++entry)
    {
        if (table[entry].groupID == group)
        {
            dealer->m_BaseFeeling = table[entry].feeling;
            return;
        }
    }
}
