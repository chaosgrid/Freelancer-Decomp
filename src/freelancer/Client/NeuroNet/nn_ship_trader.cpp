// Freelancer Decomp: a reimplementation of the Freelancer (2003) game client and engine,
// faithful to the behaviour of the original game.
// This file was reconstructed by reverse engineering the binaries of Freelancer 1.1,
// developed by Digital Anvil.
// Author: Giperion.

#include "NeuroNet/nn_ship_trader.h"

#include "Interface/Pages/character_select_equip.h" // GetPlayerShipArchetypeIdRetail, GetPlayerCreditsRetail,
                                    // GetPlayerEquipDescListRetail, GetPlayerRankLevelRetail
#include "NeuroNet/Economy/client_base_market.h"     // GetClientLocationBaseMarket (FUN_0043a510) and the market
#include "Space/HUD/hud_command_dispatch.h"   // EventHandler::PushCancelHandler (FUN_00576360)
#include "Common/Fonts/ids_rdl.h"                // LoadIdsIntoRdl (FUN_0057da40), RdlAppendNode
#include "Common/Fonts/ids_strings.h"            // GetIdsStringWWithRawFallback (FUN_004347e0)
#include "Common/input_manager.h"          // GetClientMouseButtons (DAT_00616850)
#include "Interface/menu_ui_widgets.h"        // HudMessageQueueRequestRankRefresh (FUN_004c55f0)
#include "GameFlow/menu_universe_base.h"     // GetClientLocationCurrentBase (DAT_0066873c),
                                    // GetClientCurrentBaseStridName (FUN_0043bbe0)
#include "Common/misc_util.h"              // FormatGroupedNumber (FUN_004779a0)
#include "NeuroNet/nn_dealer.h"              // NnDealer::GetBaseFactionFeeling (FUN_00483df0)
#include "GameFlow/nav_bar.h"                // NavBarCloseService (FUN_004424f0), NavBarShowDealerTab
                                    // (FUN_00442850), NavBarOpenDealer (FUN_004421a0)
#include "NeuroNet/nn_inventory.h"           // resale values
#include "NeuroNet/nn_text_control.h"        // NnTextControl::GetFontString (+0x334)
#include "NeuroNet/nn_text_scratch.h"        // DAT_0066dc60 / DAT_0066fc60 / DAT_006119f8
#include "Interface/rich_text_win.h"
#include "Interface/ship_view_control.h"
#include "Interface/win3d.h"                  // Win3DFindByName, Win3DDeleteTree, Win3DGetMouseRay
#include "Interface/win_factory.h"
#include "Interface/wire_controls.h"          // WireControlsJoinColumn (FUN_005a4b50)
#include "NeuroNet/Chat/chat_init.h"        // EChatTextStyle
#include "NeuroNet/nn_button_control.h"
#include "NeuroNet/nn_static_control.h"

#include "common_archetype.h"
#include "common_goods.h"
#include "common_misc.h"            // SinglePlayer
#include "common_text.h"            // RenderDisplayList, StyleNode

#include <list>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

// Retail DAT_006722d0 -- WINFACTORY<NN_ShipTrader> static (LAB_004b7410 -> FUN_004b96b0; Create
// FUN_004b9720; atexit LAB_004b7430 -> FUN_00579380).
WINFACTORY<NnShipTrader> G_NnShipTraderFactory("NN_ShipTrader");

namespace
{
    char const kShipTraderMesh[] = "Interface\\NeuroNet\\Inventory\\INV_biginforcard.cmp";
    char const kShipTraderCloseMesh[] = "Interface\\NeuroNet\\Inventory\\X.3db";
    char const kWelcomeLineMesh[] = "Interface\\NeuroNet\\Inventory\\partitionline.3db";

    // DAT_00611f78 -- the class captions of Archetype::Ship::ShipClass 0..3 (read only by this
    // window: 0x004b79ca, 0x004b808d, 0x004b8be7, 0x004b8fd2, 0x004b95b1).
    int G_ShipTraderClassIds[4] = {0x39b, 0x39c, 0x39d, 0x39e};

    uintptr_t PointerArg(void const* Pointer)
    {
        return reinterpret_cast<uintptr_t>(Pointer);
    }

    // The TextControl idiom after WelcomeText / WelcomeHelp / ErrorHelp (0x004b8208, 0x004b82ee,
    // 0x004b8430): the label's Font::String (+0x334) goes multi-line and drops its layout, unless
    // it already is.
    void MakeMultiLine(WinControl* Control)
    {
        FFontString* const Text = static_cast<NnTextControl*>(Control)->GetFontString();
        if (Text->bMultiLine != 1)
        {
            Text->bMultiLine = 1; // +0x30
            Text->LayoutGen = 0;  // +0x28
        }
    }

    // A style node (0x9ca4) and the ids text -- the three info panes of SelectRow.
    void BuildInfoText(RenderDisplayList& Text, int Ids)
    {
        {
            StyleNode Style(kTextStyleBody);
            RdlAppendNode(Text, Style.Clone());
        }
        LoadIdsIntoRdl(static_cast<unsigned>(Ids), Text); // result not read
    }
}

NnShipTrader::NnShipTrader()
{
    // Inlined into FUN_004b9720 (0x004b9759). Nothing else is written before Create.
}

NnShipTrader::~NnShipTrader()
{
    // FUN_004b9800; the base destructors do all of it.
}

int NnShipTrader::RowDword(size_t ArrayOffset, int Index) const
{
    int Value = 0;
    unsigned char const* const Bytes = reinterpret_cast<unsigned char const*>(this);
    memcpy(&Value, Bytes + ArrayOffset + static_cast<ptrdiff_t>(Index) * 4, sizeof(Value));
    return Value;
}

bool NnShipTrader::Create(Win3D* NewParent, void* Data)
{
    // FUN_004b7440 (RET 8). The ships (category 3) of the player's base market.
    FClientMarket const* const Market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    std::list<FClientMarketGood const*> Ships;
    RowCount = ClientMarketCollectCategory(Market, &Ships, 3);
    if (RowCount == 0)
        return false;

    Hovered = -1;
    Selected = -1;
    bDragStart = 1;
    SetMesh(kShipTraderMesh, 0); // slot 38
    HalfExtents.x = 0.66f;      // +0xb4
    HalfExtents.y = 0.64f;
    HalfExtents.z = 0.0f;
    HitOffset.x = 0.64f;        // +0xc0
    HitOffset.y = -0.27f;
    HitOffset.z = 0.0f;

    {
        Vector const Position = {1.25f, -0.04f, 0.0f};
        Vector const Half = {0.02f, 0.02f, 0.0f};
        CancelButton = CreateButtonControl("ShipTraderCancelButton", kShipTraderCloseMesh, nullptr,
                                           "ui_select_item", nullptr, &Position, nullptr, &Half, 0,
                                           0, 0, 0, 0x2148, 0, 0); // "CANCEL"
    }

    // At most three rows.
    if (RowCount > 3)
        RowCount = 3;

    char Name[64];
    wchar_t PriceText[0x100];
    std::list<FClientMarketGood const*>::const_iterator Node = Ships.begin();
    for (int Row = 0; Row < RowCount; ++Row)
    {
        int NameIds = 0;   // [ESP+0x24]
        int Price = 0;     // [ESP+0x20]
        unsigned const GoodId = (*Node)->Info.GoodId; // the entry's +0x00
        RowGoodIds[Row] = GoodId;
        GoodInfo const* const Package = GoodList::find_by_id(GoodId);
        RowPackages[Row] = Package;
        RowShipClasses[Row] = 0;
        if (Package != nullptr)
        {
            // Neither the hull good nor its ship is null-tested, as in retail.
            GoodInfo const* const Hull = GoodList::find_by_id(Package->HullGoodId); // +0x90
            Archetype::Ship const* const Ship = Archetype::GetShip(Hull->ShipArchId); // +0x54
            RowShipClasses[Row] = Ship->ShipClass; // +0xf8
            if (RowShipClasses[Row] < 0 || RowShipClasses[Row] >= 4)
                RowShipClasses[Row] = 0;

            NameIds = Ship->IdsName; // +0x14
            Price = static_cast<int>(ClientMarketGetPrice(Market, Hull->Id));

            // Plus every addon of the package (GoodInfo +0x94) that is a good:
            // ftol(price * health) * count.
            for (std::vector<EquipDesc>::const_iterator It = Package->AddonLow.begin();
                 It != Package->AddonLow.end(); ++It)
            {
                unsigned const AddonGood = Arch2Good(It->ArchId);
                if ((AddonGood & 0x3fffffffu) == 0)
                    continue;
                int const Unit = static_cast<int>(
                    static_cast<double>(ClientMarketGetPrice(Market, AddonGood)) *
                    static_cast<double>(It->Health));
                Price += It->Count * Unit;
            }

            GoodInfoList const* const Goods = GoodList_get();
            GoodInfo const* ShipGood = nullptr;
            if (Goods != nullptr)
                ShipGood = Goods->find_by_ship_arch(Hull->ShipArchId);
            if (ShipGood != nullptr)
            {
                sprintf(Name, "ShipTraderShipMesh%d", Row);
                Vector const Position = {
                    0.277f,
                    static_cast<float>(0.13f - static_cast<double>(Row) * 0.068f),                            
                    -1.288f};
                Vector const Half = {0.036f, 0.041f, 0.0f};
                Vector const Zero = {0.0f, 0.0f, 0.0f};
                ShipMeshes[Row] = CreateStaticControl(Name, ShipGood->ItemIcon.Value, &Position, nullptr,
                                                      &Half, 0, 0, 0, 1, 1, 1, 1, 0x50, 0, 0, &Zero);
                ShipMeshes[Row]->Flags = static_cast<unsigned char>(ShipMeshes[Row]->Flags & ~kWin3DPickable);
                RowMeshPaths[Row] = ShipGood->ItemIcon.Value; // +0x78
            }
        }

        // The row offset is stored as a float first.
        float const RowStep = static_cast<float>(static_cast<double>(Row) * 0.068f);
        float const FrameY = static_cast<float>(-0.2f - static_cast<double>(RowStep)); // DAT_005d58c8
        {
            sprintf(Name, "ShipTraderShipNameIconFrame%d", Row);
            Vector const Position = {0.916f, FrameY, 0.0f};
            Vector const Half = {0.035f, 0.0335f, 0.0f};
            NameIconFrames[Row] = CreateWireButtonControl(Name, "ui_select_item", &Position, &Half, 0,
                                                          0, 0, 0, 0);
        }

        {
            sprintf(Name, "ShipTraderShipNameFrame%d", Row);
            Vector const Position = {1.098f, FrameY, 0.0f};
            Vector const Half = {0.138f, 0.034f, 0.0f};
            NameFrames[Row] = CreateWireButtonControl(Name, "ui_select_item", &Position, &Half, 0, 0,
                                                      0, 0, 0);
        }

        {
            sprintf(Name, "ShipTraderShipName%d", Row);
            Vector const Position = {
                0.97f, static_cast<float>(-0.167f - static_cast<double>(RowStep)), 0.0f}; // DAT_005d5890
            ShipNames[Row] = CreateTextControl(Name, "ItemName", &Position, nullptr, 0.264f, 0.03f,
                                               1.6f, static_cast<unsigned>(NameIds), 0, 0, 1);
            RowNameIds[Row] = NameIds;
        }

        // The class; its y is kept for the price.
        float const ClassY = static_cast<float>(-0.195f - static_cast<double>(RowStep)); // DAT_005d5874
        {
            sprintf(Name, "ShipTraderShipClass%d", Row);
            Vector const Position = {0.97f, ClassY, 0.0f};
            RowClassTexts[Row] = CreateTextControl(
                Name, "ItemName", &Position, nullptr, 0.15f, 0.03f, 1.6f,
                static_cast<unsigned>(G_ShipTraderClassIds[RowShipClasses[Row]]), 0, 0, 1);
        }

        // The price is created with the name's ids (as in retail), then given the formatted price.
        {
            sprintf(Name, "ShipTraderShipPrice%d", Row);
            Vector const Position = {1.078f, ClassY, 0.0f};
            ShipPrices[Row] = CreateTextControl(Name, "ItemName", &Position, nullptr, 0.153f, 0.03f,
                                                1.6f, static_cast<unsigned>(NameIds), 2, 0, 1);
            FormatGroupedNumber(PriceText, Price, -1); // FUN_004779a0
            ShipPrices[Row]->SetProperty(kTextPropSetText, PointerArg(PriceText), 0);
        }

        RowPrices[Row] = Price;
        ++Node;
    }

    // The 3D view.
    {
        Vector const RotSpeed = {0.0f, 0.0f, 0.0f};
        Vector const ViewOffset = {0.005f, 0.078f, -1.288f};
        Vector const Ypr = {0.0f, 0.0f, 0.0f};
        Vector const ViewSize = {0.18f, -0.162f, 0.0f};
        unsigned const RectColor = 0xffffdc0cu; // bytes 0c dc ff ff
        unsigned const WireColor = 0xffffffffu;
        ShipView = CreateShipViewControl(
            "ShipTrader3DShip", &RotSpeed, &ViewOffset, &Ypr, &ViewSize, nullptr, false, false,
            &RectColor, &WireColor);
    }

    {
        Vector const Position = {0.647f, -0.031f, 0.0f};
        ViewName = CreateTextControl("ShipTraderViewName", "PageHeader", &Position, nullptr, 0.367f,
                                     0.03f, 1.6f, 0, 1, 0, 0);
    }
    {
        Vector const Position = {0.647f, -0.07f, 0.0f};
        ViewClass = CreateTextControl("ShipTraderViewClass", "SubHeader", &Position, nullptr,
                                      0.367f, 0.03f, 1.6f, 0, 1, 0, 0);
    }

    {
        Vector const Position = {0.642f, -0.472f, 0.0f};
        Vector const Half = {0.15f, 0.026f, 0.0f};
        BuyButton = CreateWireButtonControl("ShipTraderBuyButton", "ui_select_item", &Position, &Half,
                                            // 0x325: "Select this ship for purchase and proceed to equipment transfer."
                                            0, 0, 0x325, 0, 0);
    }
    {
        Vector const Position = {0.64f, -0.465f, 0.0f};
        BuyText = CreateTextControl("ShipTraderBuytext", "ButtonText", &Position, nullptr, 0.198f,
                                    0.03f, 1.6f, 0x39a, 1, 0, 0); // "SELECT SHIP"
    }

    {
        Vector const Offset = {-0.42f, -0.164f, -1.0f};
        InfoFacts = CreateRichTextWin("ShipInfoCard_Facts", 0.4f, 0.2f, &Offset, true);
    }
    {
        Vector const Offset = {0.01f, -0.164f, -1.0f};
        InfoStats = CreateRichTextWin("ShipInfoCard_Stats", 0.24f, 0.2f, &Offset, true);
    }
    {
        Vector const Offset = {0.27f, -0.164f, -1.0f};
        InfoValues = CreateRichTextWin("ShipInfoCard_Values", 0.14f, 0.2f, &Offset, true);
    }

    {
        Vector const Position = {0.23f, -0.137f, 0.0f};
        PlayerCash = CreateTextControl("PlayerCash", "Normal", &Position, nullptr, 0.413f, 0.03f,
                                       1.6f, 0, 1, 0, 0);
        wchar_t CashText[0x100];
        // 0x476: "CREDITS $"
        FormatGroupedNumber(CashText, static_cast<int>(GetPlayerCreditsRetail()), 0x476); // FUN_004c4ce0
        PlayerCash->SetProperty(kTextPropSetText, PointerArg(CashText), 0);
    }

    // The title (not kept).
    {
        Vector const Position = {1.07f, -0.085f, 0.0f};
        CreateTextControl("ShipTraderTitle", "PageHeader", &Position, nullptr, 0.422f, 0.03f, 1.6f,
                          0x460, 1, 0, 0); // "DEALER SHIPS"
    }

    // The player's current ship.
    CurrentShipButton = nullptr;
    CurrentShipFrame = nullptr;
    unsigned const PlayerShipArchId = GetPlayerShipArchetypeIdRetail(); // FUN_004c3e10
    if (PlayerShipArchId != 0)
    {
        {
            Vector const Position = {0.235f, -0.085f, 0.0f};
            CreateTextControl("ShipTraderCurrentShipText", "PageHeader", &Position, nullptr, 0.41f,
                              0.03f, 1.6f, 0x62e, 1, 0, 0); // "PLAYER SHIP"
        }
        Archetype::Ship const* const Ship = Archetype::GetShip(PlayerShipArchId);
        if (Ship != nullptr)
        {
            GoodInfoList const* const Goods = GoodList_get();
            if (Goods != nullptr)
            {
                GoodInfo const* const ShipGood = Goods->find_by_ship_arch(PlayerShipArchId);
                if (ShipGood != nullptr)
                {
                    Vector const Position = {-0.557f, 0.13f, -1.288f};
                    Vector const Half = {0.035f, 0.041f, 0.0f};
                    Vector const Zero = {0.0f, 0.0f, 0.0f};
                    CurrentShipMesh = CreateStaticControl("ShipTraderCurrentShipMesh",
                                                          ShipGood->ItemIcon.Value, &Position, nullptr,
                                                          &Half, 0, 0, 0, 1, 1, 1, 1, 0x50, 0, 0,
                                                          &Zero);
                    CurrentShipMesh->Flags = static_cast<unsigned char>(CurrentShipMesh->Flags & ~kWin3DPickable);
                }
            }

            {
                Vector const Position = {0.082f, -0.2f, 0.0f};
                Vector const Half = {0.035f, 0.0335f, 0.0f};
                CurrentShipButton = CreateWireButtonControl("ShipTraderCurrentShip",
                                                            "ui_item_select", &Position, &Half, 0, 0,
                                                            0, 0, 0);
            }
            {
                Vector const Position = {0.264f, -0.2f, 0.0f};
                Vector const Half = {0.138f, 0.034f, 0.0f};
                CurrentShipFrame = CreateWireButtonControl("ShipTraderCurrentShipFrame",
                                                           "ui_item_select", &Position, &Half, 0, 0,
                                                           0, 0, 0);
            }

            // The name (not kept).
            {
                Vector const Position = {0.135f, -0.167f, 0.0f};
                CreateTextControl("ShipTraderCurrentShipName", "ItemName", &Position, nullptr, 0.26f,
                                  0.03f, 1.6f, static_cast<unsigned>(Ship->IdsName), 0, 0, 1);
            }

            // The class (not kept).
            CurrentShipClass = Ship->ShipClass; // +0xf8
            if (CurrentShipClass < 0 || CurrentShipClass >= 4)
                CurrentShipClass = 0;
            {
                Vector const Position = {0.135f, -0.198f, 0.0f};
                CreateTextControl("ShipTraderCurrentShipClass", "ItemName", &Position, nullptr,
                                  0.146f, 0.03f, 1.6f,
                                  static_cast<unsigned>(G_ShipTraderClassIds[CurrentShipClass]), 0,
                                  0, 1);
            }

            // What the market pays for it (FUN_004c6e90(arch, 1)).
            int const ShipValue = NnShipResaleValue(PlayerShipArchId, true);
            Vector const Position = {0.258f, -0.198f, 0.0f};
            WinControl* const PriceControl = CreateTextControl(
                "ShipTraderCurrentShipPrice", "ItemName", &Position, nullptr, 0.14f, 0.03f, 1.6f, 1,
                2, 0, 1);
            wchar_t ValueText[0x100];
            FormatGroupedNumber(ValueText, ShipValue, -1);
            PriceControl->SetProperty(kTextPropSetText, PointerArg(ValueText), 0);
        }
    }

    // The view and the buy controls start hidden. Retail's FUN_0053e4a0 (a bare `RET 4`) on the
    // view is not ported.
    ShipView->SetProperty(kWinPropHide, 1, 0);
    BuyButton->SetProperty(kWinPropHide, 1, 0);
    BuyText->SetProperty(kWinPropHide, 1, 0);
    ViewName->SetProperty(kWinPropHide, 1, 0);
    ViewClass->SetProperty(kWinPropHide, 1, 0);

    {
        Vector const Position = {0.645f, -0.061f, 0.0f};
        WelcomeText = CreateTextControl("WelcomeText", "SubHeader", &Position, nullptr, 0.37f,
                                        0.06f, 1.6f, 0, 1, 0, 0);
        MakeMultiLine(WelcomeText);
    }

    {
        Vector const Position = {0.0f, 0.159f, -1.288f};
        Vector const Zero = {0.0f, 0.0f, 0.0f};
        WelcomeLine = CreateStaticControl("WelcomeLine", kWelcomeLineMesh, &Position, nullptr, &Zero,
                                          0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &Zero);
    }

    {
        Vector const Position = {0.657f, -0.217f, 0.0f};
        WelcomeHelp = CreateTextControl("WelcomeHelp", "Normal", &Position, nullptr, 0.35f, 0.06f,
                                        // 0x485: "Browse available ships on the right. Click continue when y..."
                                        1.4f, 0x485, 0, 0, 0);
        MakeMultiLine(WelcomeHelp);
    }

    // With a base name, the title is swprintf(ids 0x477, base name, ids 0x48d) upper-cased
    // (FUN_005b74d9, the delay-loaded CharUpperW).
    int const BaseNameIds = GetClientCurrentBaseStridName(); // FUN_0043bbe0
    if (BaseNameIds != 0)
    {
        wchar_t Dealer[0x40];     // [ESP+0x240]
        wchar_t BaseName[0x40];   // [ESP+0x1c0]
        wchar_t Format[0x40] = {}; // [ESP+0x2c0] -- retail does not test this load
        wchar_t Title[0x100];     // [ESP+0x340]
        if (GetIdsStringWWithRawFallback(0x48d, Dealer, 0x40) == 0) // "SHIP DEALER"
            Dealer[0] = 0;
        if (GetIdsStringWWithRawFallback(static_cast<unsigned>(BaseNameIds), BaseName, 0x40) == 0)
            BaseName[0] = 0;
        GetIdsStringWWithRawFallback(0x477, Format, 0x3f); // "WELCOME TO THE %s %s"
        swprintf(Title, 0x100, Format, BaseName, Dealer);
        CharUpperW(Title);
        WelcomeText->SetProperty(kTextPropSetText, PointerArg(Title), 0);
    }

    {
        Vector const Position = {0.657f, -0.438f, 0.0f};
        ErrorHelp = CreateTextControl("ErrorHelp", "Normal", &Position, nullptr, 0.37f, 0.06f, 1.4f,
                                      // 0x49a: "The trade in value of your ship plus your equipment, cargo an..."
                                      0x49a, 0, 0, 0);
        ErrorHelp->SetProperty(kWinPropHide, 1, 0);
        MakeMultiLine(ErrorHelp);
        unsigned char const White[4] = {0xff, 0xff, 0xff, 0xff};
        ErrorHelp->SetProperty(kWinPropColour, PointerArg(White), 1);
    }

    // What the player is worth: cash, loadout and ship at this market.
    PlayerWorth = static_cast<int>(GetPlayerCreditsRetail());
    PlayerWorth += NnLoadoutResaleValue(&GetPlayerEquipDescListRetail(), nullptr, nullptr); // FUN_004c6f70
    PlayerWorth += NnShipResaleValue(GetPlayerShipArchetypeIdRetail(), true);              // FUN_004c6e90

    DrawLayer = 100;
    SetOffset(-0.64f, 0.33f, -1.288f);
    SetPosition(&Position);

    BaseFeeling = NnDealer::GetBaseFactionFeeling(); // FUN_00483df0
    if (SinglePlayer())
        HudMessageQueueRequestRankRefresh(); // FUN_004c55f0
    RefreshRows();

    // The ship list goes either way.
    PushCancelHandler(0); // FUN_00576360
    return Win3D::Create(NewParent, Data);      // FUN_004b5060
}

void NnShipTrader::RefreshRows()
{
    // FUN_004b93f0.
    int const Level = GetPlayerRankLevelRetail(); // FUN_004c55d0
    RankLevel = Level;
    FClientMarket const* const Market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());

    for (int Row = 0; Row < RowCount; ++Row)
    {
        unsigned const GoodId = RowGoodIds[Row];
        RowIndices[Row] = Row;
        RowStatus[Row] = kShipRowBuyable;
        float const MinLevel = ClientMarketGetMinLevel(Market, GoodId); // FUN_00438160
        float const MinRep = ClientMarketGetMinRep(Market, GoodId);     // FUN_004381c0
        RowRequiredLevels[Row] = static_cast<int>(MinLevel);

        // A known level (0..0x3e6) below the requirement (unordered counts as below): in single
        // player the row is locked by rank and the reputation test is skipped.
        if (Level >= 0 && Level < 0x3e7 && static_cast<double>(Level) < static_cast<double>(MinLevel))
        {
            if (SinglePlayer())
                RowStatus[Row] = kShipRowRankTooLow;
            continue;
        }

        // A requirement above the base feeling locks the row by reputation.
        if (MinRep > BaseFeeling)
            RowStatus[Row] = kShipRowReputationTooLow;
    }

    // Bubble sort by status.
    bool bSorted = false;
    while (!bSorted)
    {
        bSorted = true;
        for (int Row = 0; Row < RowCount - 1; ++Row)
        {
            if (RowStatus[Row] <= RowStatus[Row + 1])
                continue;
            int const StatusTemp = RowStatus[Row];
            RowStatus[Row] = RowStatus[Row + 1];
            RowStatus[Row + 1] = StatusTemp;
            int const LevelTemp = RowRequiredLevels[Row];
            RowRequiredLevels[Row] = RowRequiredLevels[Row + 1];
            RowRequiredLevels[Row + 1] = LevelTemp;
            int const ClassTemp = RowShipClasses[Row];
            RowShipClasses[Row] = RowShipClasses[Row + 1];
            RowShipClasses[Row + 1] = ClassTemp;
            int const PriceTemp = RowPrices[Row];
            RowPrices[Row] = RowPrices[Row + 1];
            RowPrices[Row + 1] = PriceTemp;
            GoodInfo const* const PackageTemp = RowPackages[Row];
            RowPackages[Row] = RowPackages[Row + 1];
            RowPackages[Row + 1] = PackageTemp;
            unsigned const GoodTemp = RowGoodIds[Row];
            RowGoodIds[Row] = RowGoodIds[Row + 1];
            RowGoodIds[Row + 1] = GoodTemp;
            char const* const MeshTemp = RowMeshPaths[Row];
            RowMeshPaths[Row] = RowMeshPaths[Row + 1];
            RowMeshPaths[Row + 1] = MeshTemp;
            int const NameTemp = RowNameIds[Row];
            RowNameIds[Row] = RowNameIds[Row + 1];
            RowNameIds[Row + 1] = NameTemp;
            int const IndexTemp = RowIndices[Row];
            RowIndices[Row] = RowIndices[Row + 1];
            RowIndices[Row + 1] = IndexTemp;
            bSorted = false;
        }
    }

    // A locked row is drawn dimmed (property 0x33's B).
    wchar_t PriceText[0x100]; // [ESP+0x1c]
    for (int Row = 0; Row < RowCount; ++Row)
    {
        ShipMeshes[Row]->SetProperty(kWinPropMesh, PointerArg(RowMeshPaths[Row]), 0);
        ShipNames[Row]->SetProperty(kTextPropSetIds, static_cast<uintptr_t>(RowNameIds[Row]), 0);
        RowClassTexts[Row]->SetProperty(
            0x1e, static_cast<uintptr_t>(G_ShipTraderClassIds[RowShipClasses[Row]]), 0);
        FormatGroupedNumber(PriceText, RowPrices[Row], -1); // FUN_004779a0
        ShipPrices[Row]->SetProperty(kTextPropSetText, PointerArg(PriceText), 0);

        uintptr_t const bLocked = RowStatus[Row] != kShipRowBuyable ? 1 : 0;
        unsigned char const FrameColor[4] = {0x80, 0x80, 0x80, 0xff};
        NameFrames[Row]->SetProperty(kWinPropColour, PointerArg(FrameColor), bLocked);
        NameIconFrames[Row]->SetProperty(kWinPropColour, PointerArg(FrameColor), bLocked);
        unsigned char const TextColor[4] = {0xc0, 0xc0, 0xc0, 0xff};
        ShipNames[Row]->SetProperty(kWinPropColour, PointerArg(TextColor), bLocked);
        RowClassTexts[Row]->SetProperty(kWinPropColour, PointerArg(TextColor), bLocked);
        ShipPrices[Row]->SetProperty(kWinPropColour, PointerArg(TextColor), bLocked);
    }
}

void NnShipTrader::Update()
{
    // FUN_004b93d0: the children (FUN_005a17b0), then a refresh when the rank level moved.
    Win3D::Update();
    if (GetPlayerRankLevelRetail() != RankLevel) // FUN_004c55d0
        RefreshRows();
}

void NnShipTrader::Draw()
{
    // LAB_004b9260. Every child's layer: 1 for the hovered row's frames, 2 for the selected
    // row's (the second test wins), 0 otherwise.
    for (Win3D* Child = ChildHead; Child != nullptr; Child = Child->NextSibling)
    {
        Child->DrawLayer = 0;
        if (Hovered >= 0)
        {
            WinControl* const Control = Child->AsWinControl(); // slot 2
            if (Control == NameFrames[Hovered] || Control == NameIconFrames[Hovered])
                Child->DrawLayer = 1;
        }
        if (Selected >= 0)
        {
            WinControl* const Control = Child->AsWinControl();
            if (Control == NameFrames[Selected] || Control == NameIconFrames[Selected])
                Child->DrawLayer = 2;
        }
    }

    WireControlsJoinColumn(NameFrames, RowCount);     // FUN_005a4b50
    WireControlsJoinColumn(NameIconFrames, RowCount);
    WinControl::Draw(); // FUN_005a0760

    // Under the mouse, a held button (DAT_00616850 & 3) drags the ship round; otherwise the next
    // drag starts afresh.
    Vector Ray;
    if (!ShipView->HitTest(Win3DGetMouseRay(&Ray))) // FUN_0059da70, slot 4
        return;

    if ((GetClientMouseButtons() & 3) != 0)
    {
        ShipView->DragRotate(bDragStart != 0); // FUN_00584c80
        bDragStart = 0;
    }
    else
    {
        bDragStart = 1;
    }
}

bool NnShipTrader::KeyEvent(unsigned Key, unsigned char* Modifiers)
{
    // LAB_004b89a0 (RET 8): a key press (bit 1) of Escape closes the window. Retail tests `this`
    // first.
    if ((*Modifiers & kWin3DKeyPressed) != 0 && Key == VK_ESCAPE)
    {
        NavBarCloseService(false); // FUN_004424f0(0)
        NavBarShowDealerTab();     // FUN_00442850
        Win3DDeleteTree(this);
    }
    return false;
}

intptr_t NnShipTrader::SetProperty(int Msg, uintptr_t A, uintptr_t B)
{
    // LAB_004b85f0 (RET 0xc). B is not read; nothing goes to WinControl's SetProperty.
    (void)B;
    WinControl* const Sender = reinterpret_cast<WinControl*>(A);
    switch (Msg)
    {
    case kWinNotifyClick:
    {
        // caseD_26: a click.
        if (Sender == CancelButton)
        {
            NavBarCloseService(false);
            NavBarShowDealerTab();
            Win3DDeleteTree(this);
            return 1;
        }
        if (Sender == BuyButton)
        {
            // The window closes and the NavBar opens the dealer with the selected row's order.
            int const Index = RowIndices[Selected];
            Win3DDeleteTree(this);
            NavBarOpenDealer(Index); // FUN_004421a0
            return 1;
        }
        for (int Row = 0; Row < RowCount; ++Row)
        {
            if (NameFrames[Row] == Sender || NameIconFrames[Row] == Sender)
            {
                SelectRow(Row);
                return 1;
            }
        }
        if (Sender == CurrentShipButton || Sender == CurrentShipFrame)
        {
            SelectRow(-2);
            return 1;
        }
        return 0;
    }
    case kWinNotifyDoubleClick:
    {
        // caseD_27: a double click buys a row the player can afford and is not locked out of.
        int Row = 0;
        for (; Row < RowCount; ++Row)
        {
            if (NameFrames[Row] == Sender || NameIconFrames[Row] == Sender)
                break;
        }
        if (Row >= RowCount)
            return 0;
        if (RowPrices[Row] > PlayerWorth)
            return 0;
        if (RowStatus[Row] != kShipRowBuyable)
            return 0;
        int const Index = RowIndices[Row];
        NavBarCloseService(false);
        NavBarShowDealerTab();
        Win3DDeleteTree(this);
        NavBarOpenDealer(Index);
        return 1;
    }
    case kWinNotifyHighlight:
    case kWinNotifyUnhighlight:
    {
        // caseD_2c / caseD_2d: hover in / out. The row's other frame (or the current ship's
        // other frame) gets the same message; a row updates Hovered (row / -1).
        int const Property = Msg;
        if (Sender == CurrentShipButton)
        {
            CurrentShipFrame->SetProperty(Property, 0, 0);
            return 0;
        }
        if (Sender == CurrentShipFrame)
        {
            CurrentShipButton->SetProperty(Property, 0, 0);
            return 0;
        }
        for (int Row = 0; Row < RowCount; ++Row)
        {
            WinControl* const Frame = NameFrames[Row];
            if (Sender != Frame && Sender != NameIconFrames[Row])
                continue;
            if (Sender != Frame)
                Frame->SetProperty(Property, 0, 0);
            if (Sender != NameIconFrames[Row])
                NameIconFrames[Row]->SetProperty(Property, 0, 0);
            Hovered = Msg == kWinNotifyHighlight ? Row : -1;
        }
        return 0;
    }
    case kWinPropCloseFromOutside:
        // caseD_4e: close. Retail tests `this` first.
        NavBarCloseService(false);
        NavBarShowDealerTab();
        Win3DDeleteTree(this);
        return 0;
    default:
        return 0;
    }
}

bool NnShipTrader::OnEvent(unsigned MsgId)
{
    // LAB_004b9370 (RET 4), the Event::Handler face (this - 0x32c): USER_CANCEL closes the window.
    if (MsgId != USER_STACKABLE_CANCEL)
        return false;
    NavBarCloseService(false);
    NavBarShowDealerTab();
    Win3DDeleteTree(this);
    return true;
}

void NnShipTrader::SelectRow(int Row)
{
    // FUN_004b8a00 (RET 4).
    Selected = Row;

    // Only Row's frames are checked (property 0xc).
    for (int Index = 0; Index < RowCount; ++Index)
    {
        uintptr_t const bChecked = Index == Row ? 1 : 0;
        NameFrames[Index]->SetProperty(kWinPropLit, bChecked, 0);
        NameIconFrames[Index]->SetProperty(kWinPropLit, bChecked, 0);
    }

    // The current ship's frames (not tested for null on -2).
    if (Selected == -2)
    {
        CurrentShipButton->SetProperty(kWinPropLit, 1, 0);
        CurrentShipFrame->SetProperty(kWinPropLit, 1, 0);
    }
    else if (CurrentShipButton != nullptr)
    {
        CurrentShipButton->SetProperty(kWinPropLit, 0, 0);
        CurrentShipFrame->SetProperty(kWinPropLit, 0, 0);
    }

    ShipView->SetProperty(kWinPropHide, 0, 0);
    BuyButton->SetProperty(kWinPropHide, 0, 0);
    BuyText->SetProperty(kWinPropHide, 0, 0);
    ViewName->SetProperty(kWinPropHide, 0, 0);
    ViewClass->SetProperty(kWinPropHide, 0, 0);
    WelcomeText->SetProperty(kWinPropHide, 1, 0);
    WelcomeLine->SetProperty(kWinPropHide, 1, 0);
    WelcomeHelp->SetProperty(kWinPropHide, 1, 0);

    // The ship in the view and its three info ids.
    int FactsIds = 0;  // EBP
    int StatsIds = 0;  // [ESP+0x10]
    int ValuesIds = 0; // [ESP+0x14]
    if (Selected != -2)
    {
        GoodInfo const* const Package = RowPackages[Row];
        if (Package != nullptr)
        {
            GoodInfo const* const Hull = GoodList::find_by_id(Package->HullGoodId); // +0x90
            Archetype::Ship const* const Ship = Archetype::GetShip(Hull->ShipArchId);
            ShipView->LoadShip(&Ship->Nickname, true, false); // FUN_00585a90(ship + 8, 1, 0)
            // FUN_005850f0(package + 0x94): the port's GoodInfo keeps the addons in a vector
            // (common_goods.h), so they go through an EquipDescList; LoadEquipment copies it.
            EquipDescList Addons;
            Addons.Items.assign(Package->AddonLow.begin(), Package->AddonLow.end());
            ShipView->LoadEquipment(&Addons);
            ViewName->SetProperty(kTextPropSetIds, static_cast<uintptr_t>(Ship->IdsName), 0);
            ViewClass->SetProperty(
                0x1e, static_cast<uintptr_t>(G_ShipTraderClassIds[RowShipClasses[Row]]), 0);
            FactsIds = Ship->IdsInfo1;  // +0xec
            StatsIds = Ship->IdsInfo2;  // +0xf0
            ValuesIds = Ship->IdsInfo3; // +0xf4
        }
    }
    else
    {
        Archetype::Ship const* const Ship = Archetype::GetShip(GetPlayerShipArchetypeIdRetail());
        ShipView->LoadShip(&Ship->Nickname, true, false);
        ShipView->LoadEquipment(&GetPlayerEquipDescListRetail()); // FUN_004c4060
        ViewName->SetProperty(kTextPropSetIds, static_cast<uintptr_t>(Ship->IdsName), 0);
        ViewClass->SetProperty(kTextPropSetIds, static_cast<uintptr_t>(G_ShipTraderClassIds[CurrentShipClass]),
                               0);
        FactsIds = Ship->IdsInfo1;
        StatsIds = Ship->IdsInfo2;
        ValuesIds = Ship->IdsInfo3;
    }

    {
        RenderDisplayList Text;
        BuildInfoText(Text, FactsIds);
        InfoFacts->SetScrollOrigin(0, 0); // FUN_005798b0
        InfoFacts->ClearContent();        // FUN_0057b370
        InfoFacts->AppendContent(Text);   // FUN_0057b3e0
    }
    {
        RenderDisplayList Text;
        BuildInfoText(Text, StatsIds);
        InfoStats->SetScrollOrigin(0, 0);
        InfoStats->ClearContent();
        InfoStats->AppendContent(Text);
        InfoStats->SetAutoScrollbar(false); // FUN_005799f0(0)
    }
    {
        RenderDisplayList Text;
        BuildInfoText(Text, ValuesIds);
        InfoValues->SetScrollOrigin(0, 0);
        InfoValues->ClearContent();
        InfoValues->AppendContent(Text);
        InfoValues->SetAutoScrollbar(false);
    }

    {
        Vector const Ypr = {162.581f, -71.6442f, 0.0f};
        ShipView->SetObjectYpr(&Ypr); // FUN_00586900
        ShipView->SetDragYpr(&Ypr);   // FUN_00585070
    }

    // Why the row cannot be bought, or the buy controls. Retail indexes the row arrays with
    // Selected even when it is -2 (the dwords 8 bytes before each array); the -2 case hides
    // everything again below.
    int const Status = RowDword(offsetof(NnShipTrader, RowStatus), Selected);
    if (Status == kShipRowRankTooLow)
    {
        // Ids 0x61b with the required rank level.
        // 0x61b: "You must be level %d to purchase this."
        GetIdsStringWWithRawFallback(0x61b, G_NnTextScratchA, G_NnTextScratchCapacity); // FUN_004347e0
        swprintf(G_NnTextScratchB, 0x1000, G_NnTextScratchA,
                 RowDword(offsetof(NnShipTrader, RowRequiredLevels), Selected));
        ErrorHelp->SetProperty(kTextPropSetText, PointerArg(G_NnTextScratchB), 0);
        ErrorHelp->SetProperty(kWinPropHide, 0, 0);
        BuyButton->SetProperty(kWinPropHide, 1, 0);
        BuyText->SetProperty(kWinPropHide, 1, 0);
    }
    else if (Status == kShipRowReputationTooLow)
    {
        // Reputation (ids 0x61c).
        ErrorHelp->SetProperty(kTextPropSetIds, 0x61c, 0);
        ErrorHelp->SetProperty(kWinPropHide, 0, 0);
        BuyButton->SetProperty(kWinPropHide, 1, 0);
        BuyText->SetProperty(kWinPropHide, 1, 0);
    }
    else if (RowDword(offsetof(NnShipTrader, RowPrices), Selected) > PlayerWorth)
    {
        // Too expensive (ids 0x49a).
        ErrorHelp->SetProperty(kTextPropSetIds, 0x49a, 0);
        ErrorHelp->SetProperty(kWinPropHide, 0, 0);
        BuyButton->SetProperty(kWinPropHide, 1, 0);
        BuyText->SetProperty(kWinPropHide, 1, 0);
    }
    else
    {
        // Buyable.
        ErrorHelp->SetProperty(kWinPropHide, 1, 0);
        BuyButton->SetProperty(kWinPropHide, 0, 0);
        BuyText->SetProperty(kWinPropHide, 0, 0);
    }

    // The current ship cannot be bought.
    if (Selected == -2)
    {
        BuyButton->SetProperty(kWinPropHide, 1, 0);
        BuyText->SetProperty(kWinPropHide, 1, 0);
        ErrorHelp->SetProperty(kWinPropHide, 1, 0);
    }
}
