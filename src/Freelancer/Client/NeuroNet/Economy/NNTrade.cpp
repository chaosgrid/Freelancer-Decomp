// The trade window: Create, the item lists and quantity panel, drawing, key input and the trade
// messages from the server. Includes the static initializers LAB_004be670 / LAB_004be690 /
// LAB_004be6a0. See NNTrade.h.
//
// Retail: freelancer.exe, Client\NeuroNet\NN_Trade.cpp, class NN_Trade (004bfb60..004c3908).

#include "NNTrade.h"

#include "Interface/Controls/CargoBarControl.h"      // CTradeEquipListLine::m_HealthBar
#include "NeuroNet/Chat/ChatInit.h"              // ChatPlaceMsgWinForTrade (FUN_0046b450)
#include "Core/Player.h" // GetPlayerEquipDescListRetail (FUN_004c4060),
                                    // FindPlayerNonMissionEquipRetail (FUN_004c45d0),
                                    // GetPlayerCharacterNameRetail (DAT_006732f0)
#include "Space/Objects/GameObj.h"         // CClientGameobj -> IObjRW
#include "Common/Graphics/MeshHolder.h"       // CMeshHolder::HasInstance (FUN_00420d60)
#include "Space/Objects/ClientObjDB.h"           // ClientObjDB_FindObject (FUN_005416c0)
#include "Core/FrameTimer.h"             // GetClientFrameTimeCapped (FUN_0042d680)
#include "Space/HUD/HUD_Status.h"        // GetHUDStatus (DAT_00674aa0)
#include "Space/HUD/HUD_Core.h"          // g_HUDTargetPanel (DAT_00674b04)
#include "Space/HUD/HUDTarget.h"             // HUDShipOfObjRw (FUN_00543320), CHUDTargetBase
#include "Common/Fonts/IDsRdl.h"                // LoadIDsIntoRdl (FUN_0057da40), RdlAppendNode
#include "Network/LoginMgr.h"              // g_Server (DAT_0067ecd0)
#include "Interface/Controls/NNButtonControl.h"
#include "NNInventory.h"           // g_NanobotArchID (DAT_00674a8c), g_ShieldBatteryArchID (DAT_00674a88)
#include "NeuroNet/NNMessaging.h"           // NNVoiceEnqueue (FUN_00489e80)
#include "Interface/Controls/NNStaticControl.h"      // StaticControl +0x348 / +0x410 / +0x414
#include "Interface/Controls/NNTextControl.h"
#include "Space/PlayerBehavior.h"        // GetPlayerObjRW (FUN_0054baf0)
#include "Space/PlayerSpawn.h"           // GetPlayerConnectionID (DAT_00673344),
                                    // GetPlayerShipHoldSizeRetail (FUN_004c4610)
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ScrollControl.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"        // Win3DBegin / Win3DVertex3f / Win3DEnd / ... (OpenGL.cpp)
#include "Interface/Win3DRenderables.h"      // Win3DFlushBeforeOverlayDraw (FUN_0045a9f0)
#include "Interface/WinFactory.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"
#include "RendComp/RendComp.h"

#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/GoodList.h"
#include "Common/FLIDMaker.h"              // CreateID
#include "Server/Pub.h"
#include "Server/IServer.h"      // IServer
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include <string>

CNNTrade* g_NNTrade = nullptr; // DAT_006724b4

// Retail DAT_0067245c -- WINFACTORY<NN_Trade> static (LAB_004be670 -> FUN_004c37a0; Create
// FUN_004c3810; atexit LAB_004be690 -> FUN_00579380).
CWinfactory<CNNTrade> g_NNTradeFactory("NN_Trade");

// Helpers local to this file.
namespace
{
    // DAT_00672458 (static init LAB_004be6a0), read by SetMode.
    unsigned const INSUFFICIENT_CARGO_SPACE_VOICE_ID = CreateID("insufficient_cargo_space");

    // DAT_006728bc (.bss float, 0.0) -- the x of the window's offset; only Create reads it.
    float g_NNTradeOffsetX = 0.0f;
    // DAT_00612188 (.data float) -- the y of the window's offset.
    float g_NNTradeOffsetY = -0.257f;
    // DAT_006728c0 (.bss float) -- the quantity caret's blink timer.
    float g_NNTradeCaretTimer = 0.0f;
    // DAT_0061218c (.data byte, 1) -- the caret is shown.
    unsigned char g_NNTradeCaretShown = 1;

    // The window's meshes.
    char const g_BackgroundMesh[] = "interface\\multiplayer\\trade\\TRADE_background.cmp";
    char const g_TitleBoxMesh[] = "Interface\\multiplayer\\trade\\TRADE_tradetitlebox.3db";
    char const g_TitleArrowMesh[] = "Interface\\multiplayer\\trade\\TRADE_transactiondirection.3db";
    char const g_CargoFullMesh[] = "Interface\\multiplayer\\trade\\TRADE_cargofull.3db";
    char const g_CargoEmptyMesh[] = "Interface\\multiplayer\\trade\\TRADE_cargoempty.3db";
    char const g_QuantityBoxMesh[] = "Interface\\multiplayer\\trade\\TRADE_quantitybox.3db";
    char const g_ExecuteMesh[] = "interface\\multiplayer\\trade\\TRADE_executetransaction.3db";
    char const g_CloseMesh[] = "interface\\multiplayer\\trade\\TRADE_closeinterfacex.3db";
    char const g_QuantityBarMesh[] = "interface\\multiplayer\\trade\\TRADE_quantityscrollbar.3db";
    char const g_RightArrowMesh[] = "interface\\multiplayer\\trade\\TRADE_rightarrow.3db";
    char const g_LeftArrowMesh[] = "interface\\multiplayer\\trade\\TRADE_leftarrow.3db";
    char const g_QuantityHandleMesh[] = "interface\\multiplayer\\trade\\TRADE_quantityscrollhandle.3db";
    char const g_AcceptTradeMesh[] = "interface\\multiplayer\\trade\\TRADE_accepttradebox.3db";
    char const g_InfoFrameMesh[] = "Interface\\multiplayer\\trade\\TRADE_infoframe.3db";

    // PTR_DAT_005d0ec4 -- L"%d"; DAT_005d6b44 -- L"Target Name".
    wchar_t const g_QuantityFormat[] = L"%d";
    wchar_t const g_TargetNamePlaceholder[] = L"Target Name";

    // What an unlimited (-1) nanobot / battery limit becomes.
    int const UNLIMITED_AMMO = 50000000;

    uintptr_t PointerArg(void const* pointer)
    {
        return reinterpret_cast<uintptr_t>(pointer);
    }

    // FUN_004a1ad0 (thiscall, RET 0x10) -- four bytes in argument order; the trade window stores
    // the result as the TextControl's +0x348 dword.
    unsigned long TradeColour(unsigned char b0, unsigned char b1, unsigned char b2,
                              unsigned char b3)
    {
        return (unsigned long)b0 | ((unsigned long)b1 << 8) |
               ((unsigned long)b2 << 16) | ((unsigned long)b3 << 24);
    }

    // Port-only helper for the colours Create stores twice (0x004c0a15, 0x004c0ba7).
    void SetCargoBarColours(CNNStaticControl* bar)
    {
        bar->m_MeshColour[0] = 0xff;
        bar->m_MeshColour[1] = 0;
        bar->m_MeshColour[2] = 0;
        bar->m_MeshColour[3] = 0xc0;
        bar->m_WireColour[0] = 0xff;
        bar->m_WireColour[1] = 0;
        bar->m_WireColour[2] = 0;
        bar->m_WireColour[3] = 0xc0;
    }

    // Byte +0 of a list entry is the trade selection mark (retail writes it as a byte; the port's
    // EquipDesc keeps the word +0 as Cached).
    void SetTradeMark(EquipDesc* item, unsigned char marked)
    {
        item->m_Cached = (unsigned short)((item->m_Cached & 0xff00) | marked);
    }

    // Port-only helper for the scroll range and Refresh(-1) FUN_004c2220 / FUN_004c2380 /
    // FUN_004c2d50 inline (e.g. 0x004c22a4).
    void RefreshTradeListRange(CTradeEquipList* list)
    {
        int range = (int)list->GetItems().Count() - list->GetVisibleRows();
        if (range < 0)
            range = 0;
        list->GetScrollBar()->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)range);
        list->Refresh(-1);
    }

    // FUN_004bff30 (cdecl) -- blink a '|' caret at the end of Text every half second.
    void BlinkQuantityCaret(CNNTextControl* text)
    {
        // The sum is compared before it is rounded to the float.
        double const timer = GetClientFrameTimeCapped() + (double)g_NNTradeCaretTimer;
        g_NNTradeCaretTimer = (float)timer;
        if (timer > 0.5) // DAT_005c75e8
        {
            g_NNTradeCaretShown = (g_NNTradeCaretShown == 0) ? 1 : 0;
            g_NNTradeCaretTimer = 0.0f;
        }

        // Nothing to do when the text is empty or already agrees.
        wchar_t const* const current = text->GetFontString()->GetText(); // FUN_0058a520
        int const last = (int)wcslen(current) - 1;
        if (last < 0)
            return;
        unsigned char const hasCaret = (current[last] == L'|') ? 1 : 0;
        if (hasCaret == g_NNTradeCaretShown)
            return;

        // A copy with the '|' appended or its last character cut, through FUN_0058a530.
        std::wstring copy(current);
        if (g_NNTradeCaretShown != 0)
            copy.append(L"|");
        else
            copy.resize(copy.size() - 1);
        text->SetText(copy.c_str());
    }

    // Port-only helper for Draw's two bars (0x004c01a9, 0x004c0362): the dark quad over the part
    // of a cargo bar right of X in the bar's frame, then the bar's own mesh.
    void DrawCargoFill(CWinControl* bar, float x)
    {
        IRenderPipeline* const pipe = DALib::g_Pipeline;
        pipe->SetRenderState(D3DRS_ZENABLE, 1);
        pipe->SetRenderState(D3DRS_ZFUNC, 8);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
        Transform transform;
        transform = *DALib::g_Engine->GetInstanceTransform(bar->m_MeshHolder.GetEngineInstance()); // IEngine +0xa0
        Win3DBindModelview(nullptr, &transform); // FUN_00422690(0, &Transform)
        Win3DDisable(WIN3D_TEXTURE2D);          // FUN_00421ed0(0xde1)
        Win3DEnable(WIN3D_BLEND);               // FUN_00421dd0(0xbe2)
        Win3DSetBlendFunc(2, 4);                // FUN_004220c0
        Win3DColor4Ub(0, 0, 0, 0x0a);           // FUN_00421b70
        Win3DBegin(WIN3D_QUADS);                // FUN_00421670(8)
        float const halfX = bar->m_HalfExtents.x;
        float const halfY = bar->m_HalfExtents.y;
        Win3DVertex3f(halfX, halfY, 0.0f);      // FUN_00421cc0
        Win3DVertex3f(halfX, -halfY, 0.0f);
        Win3DVertex3f(x, -halfY, 0.0f);
        Win3DVertex3f(x, halfY, 0.0f);
        Win3DEnd();                             // FUN_00421690
        pipe->SetRenderState(D3DRS_ZFUNC, 4);
        DALib::g_Renderer->RenderInstance(Win3DGetCamera(), bar->m_MeshHolder.GetEngineInstance(), 1.0f, 0, nullptr,
                               nullptr); // IRenderer2 +0x1c, &DAT_0067dbf8
        Win3DDisable(WIN3D_BLEND);               // FUN_00421ed0(0xbe2)
    }

    // Kept at full precision and rounded to a float at the vertex.
    float CargoFillX(CWinControl const* bar, double ratio)
    {
        double x = (double)bar->m_HalfExtents.x * ratio;
        x = x + x;
        x = x - (double)bar->m_HalfExtents.x;
        return (float)x;
    }

    // The CShip of the other player's object, or of none (FUN_005416c0(Id, 1) + FUN_00543320).
    CClientGameobj* FindTradeObject(unsigned objectID)
    {
        return ClientObjDB_FindObject(objectID, 1);
    }
} // namespace

bool NNTradeIsOpen()
{
    return g_NNTrade != nullptr;
}

// ---------------------------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------------------------

CNNTrade::CNNTrade()
    : m_TargetList(nullptr)
    , m_CenterList(nullptr)
    , m_PlayerList(nullptr)
    , m_QuantityLine(nullptr)
    , m_TradeClose(nullptr)
    , m_Field344(0)
    , m_QuantityTitle(nullptr)
    , m_QuantityBar(nullptr)
    , m_QuantityFrame(nullptr)
    , m_QuantityAccept(nullptr)
    , m_QuantityReject(nullptr)
    , m_QuantityText(nullptr)
    , m_QuantityTyped(0)
    , m_Quantity(0)
    , m_PlayerCardFrame(nullptr)
    , m_PlayerCardClose(nullptr)
    , m_PlayerCardModel(nullptr)
    , m_PlayerCardTitle(nullptr)
    , m_PlayerCardInfo(nullptr)
    , m_TargetCardFrame(nullptr)
    , m_TargetCardClose(nullptr)
    , m_TargetCardModel(nullptr)
    , m_TargetCardTitle(nullptr)
    , m_TargetCardInfo(nullptr)
    , m_Mode(0)
    , m_PlayerName(nullptr)
    , m_TargetName(nullptr)
    , m_TitleFrame(nullptr)
    , m_TitleArrow(nullptr)
    , m_TitleText(nullptr)
    , m_Field3ac(0)
    , m_Field3b0(0)
    , m_PlayerCargoText(nullptr)
    , m_PlayerCargoFull(nullptr)
    , m_PlayerCargoEmpty(nullptr)
    , m_PlayerCargoUsed(0.0)
    , m_PlayerNanobots(0)
    , m_PlayerNanobotLimit(0)
    , m_PlayerBatteries(0)
    , m_PlayerBatteryLimit(0)
    , m_TargetCargoText(nullptr)
    , m_TargetCargoFull(nullptr)
    , m_TargetCargoEmpty(nullptr)
    , m_TargetCargoUsed(0.0)
    , m_TargetHoldSize(0.0)
    , m_TargetNanobots(0)
    , m_TargetNanobotLimit(0)
    , m_TargetBatteries(0)
    , m_TargetBatteryLimit(0)
    , m_NanobotsOffered(0)
    , m_BatteriesOffered(0)
    , m_PlayerAcceptedText(nullptr)
    , m_TargetAcceptedText(nullptr)
    , m_Byte418(0)
    , m_Byte419(0)
    , m_AcceptTradeFrame(nullptr)
    , m_AcceptTradeText(nullptr)
    , m_SelectedLine(nullptr)
    , m_SelectedItem(nullptr)
    , m_TargetObjectID(0xffffffff)
    , m_TargetOwnerPlayer(0)
    , m_HUDTargetWasExpanded(0)
    , m_HUDStatusWasExpanded(0)
    , m_PlayerShip(nullptr)
    , m_TargetShip(nullptr)
{
    // FUN_004bfb60. +0x394 and +0x3e4 are left as allocated; retail leaves the two ship
    // pointers (+0x438, +0x43c) as allocated as well, the port sets them to null.
    g_NNTrade = this;
}

CNNTrade::~CNNTrade()
{
    // FUN_004bfd40 (scalar deleting FUN_004bfd20).
    if (m_TargetList != nullptr)
    {
        delete m_TargetList;
        m_TargetList = nullptr;
    }
    if (m_CenterList != nullptr)
    {
        delete m_CenterList;
        m_CenterList = nullptr;
    }
    if (m_PlayerList != nullptr)
    {
        delete m_PlayerList;
        m_PlayerList = nullptr;
    }
    g_NNTrade = nullptr;
}

bool CNNTrade::OnEvent(unsigned msgID)
{
    // LAB_0043d8e0.
    (void)msgID;
    return true;
}

bool CNNTrade::GetHardpointTransform(char const* name, Transform* outXform)
{
    // LAB_004bfe00 (RET 8).
    if (m_MeshHolder.HasInstance()) // FUN_00420d60
    {
        const ArchetypeIndex archetype = DALib::g_Engine->GetInstanceArchetype(m_MeshHolder.GetEngineInstance());
        DALib::g_Engine->ReleaseHandle(archetype);
        NameKey key;
        key.name = name;
        key.crc = DACOM_CRC::GetCRC32(name);
        HardpointInfo hardpoint;
        if ((unsigned char)DALib::g_Hardpoint->GetHardpoint(archetype, &key, &hardpoint) != 0)
        {
            // This window's +0xa8 is added, then the z translation is overwritten with 0.
            Transform local;
            local.rotation = hardpoint.orient;
            local.translation = hardpoint.position;
            *outXform = local;
            outXform->translation.x = m_Offset.x + outXform->translation.x;
            outXform->translation.y = m_Offset.y + outXform->translation.y;
            outXform->translation.z = 0.0f;
            return true;
        }
    }

    // Identity, no translation, no offset.
    TransformSetIdentity(*outXform);
    return false;
}

bool CNNTrade::Create(CWin3D* newParent, void* data)
{
    // LAB_004c04f0 (RET 8).
    if (!CWin3D::Create(newParent, data)) // FUN_004b5060
        return false;

    // What the player carries of nanobots and shield batteries.
    EquipDesc* const nanobots = FindPlayerNonMissionEquipRetail(g_NanobotArchID);    // FUN_004c45d0
    EquipDesc* const batteries = FindPlayerNonMissionEquipRetail(g_ShieldBatteryArchID);
    if (nanobots != nullptr)
        m_PlayerNanobots = nanobots->m_Count;
    if (batteries != nullptr)
        m_PlayerBatteries = batteries->m_Count;

    // The player's ship (FUN_00543320 inlined) and its limits.
    CShip* const ship = HUDShipOfObjRw(GetPlayerObjRW()); // FUN_0054baf0
    if (ship != nullptr)
    {
        Archetype::CShipArchetype const* const shipArch = ship->Shiparch(); // CObject +0x88
        m_PlayerNanobotLimit = shipArch->m_NanobotLimit;
        m_PlayerBatteryLimit = shipArch->m_ShieldBatteryLimit;
        if (m_PlayerBatteryLimit == -1)
            m_PlayerBatteryLimit = UNLIMITED_AMMO;
        if (m_PlayerNanobotLimit == -1)
            m_PlayerNanobotLimit = UNLIMITED_AMMO;
    }
    m_PlayerShip = ship;
    m_PlayerCargoUsed = GetPlayerEquipDescListRetail().GetCargoSpaceOccupied(); // FUN_004c4640

    m_Offset = {g_NNTradeOffsetX, g_NNTradeOffsetY, 0.0f};
    Vector const zero = {0.0f, 0.0f, 0.0f};
    SetMesh(g_BackgroundMesh, 0); // slot 38
    WinControlHalfExtentsFromMesh(&m_HalfExtents, &m_MeshHolder);

    FormatTradeWidgetName("TitleFrame");
    m_TitleFrame = CreateStaticControl(g_TradeWidgetName, g_TitleBoxMesh, &zero, "hp_title_frame", &zero,
                                     1, 1, 1, 0, 0, 0, 1, 0, 0, 0, &zero);
    m_TitleFrame->Hide();

    FormatTradeWidgetName("TitleArrow");
    m_TitleArrow = CreateStaticControl(g_TradeWidgetName, g_TitleArrowMesh, &zero, "hp_title_arrow",
                                     &zero, 1, 1, 0, 1, 0, 0, 1, 0, 0, 0, &zero);

    FormatTradeWidgetName("TitleText");
    m_TitleText = CreateTextControl(g_TradeWidgetName, "PageHeader", &zero, "hp_title_text", 0.172f,
                                  0.051f, 2.0f, IDS_TRADE, FONT_ALIGN_CENTER, 0, 0);

    FormatTradeWidgetName("PlayerName");
    m_PlayerName = CreateTextControl(g_TradeWidgetName, "TradePlayerName", &zero, "hp_player_name",
                                   0.415f, 0.039f, 2.0f, 0, FONT_ALIGN_CENTER, 0, 0);
    FormatTradeWidgetName("TargetName");
    m_TargetName = CreateTextControl(g_TradeWidgetName, "TradePlayerName", &zero, "hp_target_name",
                                   0.415f, 0.039f, 2.0f, 0, FONT_ALIGN_CENTER, 0, 0);
    m_PlayerName->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(GetPlayerCharacterNameRetail()), 0); // DAT_006732f0
    m_TargetName->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(g_TargetNamePlaceholder), 0);

    // The two "accepted" texts start as red "not accepted" (ids 0x75a).
    FormatTradeWidgetName("PlayerAcceptedText");
    m_PlayerAcceptedText = CreateTextControl(g_TradeWidgetName, "SubHeader", &zero,
                                           "hp_player_accepted", 0.415f, 0.029f, 1.5f, 0,
                                           FONT_ALIGN_CENTER, 0, 0);
    FormatTradeWidgetName("TargetAcceptedText");
    m_TargetAcceptedText = CreateTextControl(g_TradeWidgetName, "SubHeader", &zero,
                                           "hp_target_accepted", 0.415f, 0.029f, 1.5f, 0,
                                           FONT_ALIGN_CENTER, 0, 0);
    m_PlayerAcceptedText->SetProperty(TEXT_PROP_SET_IDS, 0x75a, 0);
    m_PlayerAcceptedText->m_TextColour = TradeColour(0xff, 0, 0, 0xc0);
    m_TargetAcceptedText->SetProperty(TEXT_PROP_SET_IDS, 0x75a, 0);
    m_TargetAcceptedText->m_TextColour = TradeColour(0xff, 0, 0, 0xc0);

    // The player's full cargo bar, its half extents from the mesh.
    FormatTradeWidgetName("PlayerCargoBarFull");
    m_PlayerCargoFull = CreateStaticControl(g_TradeWidgetName, g_CargoFullMesh, &zero,
                                          "hp_player_cargo_capacity", &zero, 1, 1, 0, 1, 0, 0, 1,
                                          0, 0, 0, &zero);
    WinControlHalfExtentsFromMesh(&m_PlayerCargoFull->m_HalfExtents, &m_PlayerCargoFull->m_MeshHolder);
    SetCargoBarColours(m_PlayerCargoFull);

    // Its caption, as wide as the bar.
    FormatTradeWidgetName("PlayerCargoText");
    m_PlayerCargoText = CreateTextControl(g_TradeWidgetName, "SubHeader", &zero, "hp_player_cargo_text",
                                        m_PlayerCargoFull->m_HalfExtents.x + m_PlayerCargoFull->m_HalfExtents.x,
                                        0.051f, 1.25f, 0x755, FONT_ALIGN_CENTER, 0, 0); // "CARGO"

    // The empty bar under the same name and hardpoint; the full one is hidden.
    FormatTradeWidgetName("PlayerCargoBarFull");
    m_PlayerCargoEmpty = CreateStaticControl(g_TradeWidgetName, g_CargoEmptyMesh, &zero,
                                           "hp_player_cargo_capacity", &zero, 1, 1, 0, 1, 0, 0, 1,
                                           0, 0, 0, &zero);
    m_PlayerCargoFull->Hide();

    // The other player's full bar with the same colours, hidden.
    FormatTradeWidgetName("TargetCargoBarFull");
    m_TargetCargoFull = CreateStaticControl(g_TradeWidgetName, g_CargoFullMesh, &zero,
                                          "hp_target_cargo_capacity", &zero, 1, 1, 0, 1, 0, 0, 1,
                                          0, 0, 0, &zero);
    WinControlHalfExtentsFromMesh(&m_TargetCargoFull->m_HalfExtents, &m_TargetCargoFull->m_MeshHolder);
    SetCargoBarColours(m_TargetCargoFull);
    m_TargetCargoFull->Hide();

    // Its caption (retail's hardpoint name is spelt "traget").
    FormatTradeWidgetName("TargetCargoText");
    m_TargetCargoText = CreateTextControl(g_TradeWidgetName, "SubHeader", &zero, "hp_traget_cargo_text",
                                        m_TargetCargoFull->m_HalfExtents.x + m_TargetCargoFull->m_HalfExtents.x,
                                        0.051f, 1.25f, 0x755, FONT_ALIGN_CENTER, 0, 0); // "CARGO"

    FormatTradeWidgetName("TargetCargoBarFull");
    m_TargetCargoEmpty = CreateStaticControl(g_TradeWidgetName, g_CargoEmptyMesh, &zero,
                                           "hp_target_cargo_capacity", &zero, 1, 1, 0, 1, 0, 0, 1,
                                           0, 0, 0, &zero);

    // The quantity panel's item row, 0.015 right and 0.032 down (DAT_005d1f04, DAT_005d69c0) of
    // the centre list's hardpoint.
    Transform centre;
    TransformSetIdentity(centre);
    GetHardpointTransform("hp_center_inventory_list", &centre);
    Vector rowAt;
    rowAt.x = centre.translation.x + 0.015f;
    rowAt.y = centre.translation.y - 0.032f;
    rowAt.z = centre.translation.z;
    m_QuantityLine = new CTradeEquipListLine(nullptr); // operator_new(0x2c), ctor inlined
    m_QuantityLine->Init(this, &rowAt);

    FormatTradeWidgetName("QuantTitTxt");
    m_QuantityTitle = CreateTextControl(g_TradeWidgetName, "ItemName", &zero, "hp_quantity_title",
                                      0.415f, 0.051f, 1.5f, 0, FONT_ALIGN_CENTER, 0, 0);

    FormatTradeWidgetName("QuantFrame");
    m_QuantityFrame = CreateStaticControl(g_TradeWidgetName, g_QuantityBoxMesh, &zero,
                                        "hp_quantity_number_frame", &zero, 1, 1, 1, 0, 0, 0, 1, 0,
                                        0, 0, &zero);
    WinControlHalfExtentsFromMesh(&m_QuantityFrame->m_HalfExtents, &m_QuantityFrame->m_MeshHolder);

    // The number, 0.01 up (DAT_005c99c8), as wide as the box and as high as its half height.
    Vector const numberAt = {zero.x, zero.y + 0.01f, zero.z};
    FormatTradeWidgetName("QuantText");
    m_QuantityText = CreateTextControl(
        g_TradeWidgetName, "ItemName", &numberAt, "hp_quantity_number_frame",
        m_QuantityFrame->m_HalfExtents.x + m_QuantityFrame->m_HalfExtents.x, m_QuantityFrame->m_HalfExtents.y,
        1.5f, 0, FONT_ALIGN_CENTER, 0, 0);
    SetQuantity(0);

    FormatTradeWidgetName("QuantAccept");
    m_QuantityAccept = CreateButtonControl(g_TradeWidgetName, g_ExecuteMesh, g_ExecuteMesh, nullptr,
                                         nullptr, &zero, "hp_center_add_accept", &zero, 0, 0, 0, 1,
                                         0, 0, 0);
    WinControlHalfExtentsFromMesh(&m_QuantityAccept->m_HalfExtents, &m_QuantityAccept->m_MeshHolder);
    FormatTradeWidgetName("QuantReject");
    m_QuantityReject = CreateButtonControl(g_TradeWidgetName, g_CloseMesh, g_CloseMesh, nullptr, nullptr,
                                         &zero, "hp_center_add_cancel", &zero, 0, 0, 0, 1, 0, 0, 0);
    WinControlHalfExtentsFromMesh(&m_QuantityReject->m_HalfExtents, &m_QuantityReject->m_MeshHolder);

    // The quantity bar [0, 100], page 1.
    FormatTradeWidgetName("QuantScrollBar");
    m_QuantityBar = CreateScrollControl(
        g_TradeWidgetName, g_QuantityBarMesh, &zero, "hp_center_quantity_bar", &zero, true,
        g_RightArrowMesh, &zero, "hp_center_quantity_right", &zero, false, g_LeftArrowMesh, &zero,
        "hp_center_quantity_left", &zero, false, g_QuantityHandleMesh, &zero, &zero,
        "hp_center_quantity_thumb_left", "hp_center_quantity_thumb_right", &zero, false, 0, 100, 1,
        false, false);
    WinControlHalfExtentsFromMesh(&m_QuantityBar->m_Back.mouseSize, &m_QuantityBar->m_Back.holder);
    WinControlHalfExtentsFromMesh(&m_QuantityBar->m_Next.mouseSize, &m_QuantityBar->m_Next.holder);
    WinControlHalfExtentsFromMesh(&m_QuantityBar->m_Prev.mouseSize, &m_QuantityBar->m_Prev.holder);
    WinControlHalfExtentsFromMesh(&m_QuantityBar->m_ThumbMouse, &m_QuantityBar->m_ThumbHolder);

    // The "accept trade" box (+0x331 bit 0 set) and its caption filling it.
    FormatTradeWidgetName("AcceptTradeFrame");
    m_AcceptTradeFrame = CreateButtonControl(g_TradeWidgetName, g_AcceptTradeMesh, g_AcceptTradeMesh,
                                           nullptr, nullptr, &zero, "hp_center_trade_accept", &zero,
                                           1, 0, 0, 1, 0, 0, 0);
    WinControlHalfExtentsFromMesh(&m_AcceptTradeFrame->m_HalfExtents, &m_AcceptTradeFrame->m_MeshHolder);
    FormatTradeWidgetName("AcceptTradeText");
    m_AcceptTradeText = CreateTextControl(
        g_TradeWidgetName, "ButtonText", &zero, "hp_center_trade_accept",
        m_AcceptTradeFrame->m_HalfExtents.x + m_AcceptTradeFrame->m_HalfExtents.x,
        m_AcceptTradeFrame->m_HalfExtents.y + m_AcceptTradeFrame->m_HalfExtents.y, 2.0f, 0x756, FONT_ALIGN_CENTER, 0, 0); // "ACCEPT TRADE"

    // The player's info card, hidden: frame, close button, a turning ship view (+0x518 bit 7
    // cleared), the item's name and a RichTextWin for the info text.
    Vector const cardFrameAt = {0.002f, -0.007f, 0.0f};
    FormatTradeWidgetName("PICFrame");
    m_PlayerCardFrame = CreateStaticControl(g_TradeWidgetName, g_InfoFrameMesh, &cardFrameAt,
                                          "hp_player_infocard_center", &zero, 0, 1, 1, 0, 0, 0, 1,
                                          0, 0, 0, &zero);
    m_PlayerCardFrame->Hide();

    FormatTradeWidgetName("PICClose");
    m_PlayerCardClose = CreateButtonControl(g_TradeWidgetName, g_CloseMesh, g_CloseMesh, nullptr,
                                          nullptr, &zero, "hp_player_infocard_close", &zero, 0, 0, 0,
                                          1, 0, 0, 0);
    WinControlHalfExtentsFromMesh(&m_PlayerCardClose->m_HalfExtents, &m_PlayerCardClose->m_MeshHolder);
    m_PlayerCardClose->Hide();

    unsigned const noColour = 0;
    Vector const modelViewSize = {0.13f, -0.047f, 0.0f};
    Vector const modelYpr = {0.0f, 270.0f, 0.0f};
    Vector const modelRotSpeed = {0.0f, 0.0f, 30.0f};
    FormatTradeWidgetName("PICModel");
    m_PlayerCardModel = CreateShipViewControl(
        g_TradeWidgetName, &modelRotSpeed, &zero, &modelYpr, &modelViewSize, "hp_player_infocard_model",
        false, false, &noColour, &noColour);
    m_PlayerCardModel->Hide();
    m_PlayerCardModel->m_ViewFlags &= 0x7f;

    Vector const playerTitleAt = {0.095f, 0.0125f, 0.0f};
    FormatTradeWidgetName("PICTitle");
    m_PlayerCardTitle = CreateTextControl(g_TradeWidgetName, "SubHeader", &playerTitleAt,
                                        "hp_player_infocard_itemname", 0.255f, 0.01f, 1.5f, 0, FONT_ALIGN_START,
                                        0, 0);
    m_PlayerCardTitle->Hide();
    m_PlayerCardTitle->SetProperty(TEXT_PROP_UNKNOWN_22, 0, 1);

    FormatTradeWidgetName("PICInfo");
    m_PlayerCardInfo = static_cast<CRichTextWin*>(
        WinFactoryCreate(g_TradeWidgetName, "RichTextWin", m_PlayerCardFrame, nullptr));
    m_PlayerCardInfo->SetNormSize(0.23f, 0.205f);             // FUN_00579cc0
    Vector const playerInfoAt = {-0.124f, 0.0325f, 0.0f};
    m_PlayerCardInfo->SetAttachOffset(&playerInfoAt);          // FUN_00579c40
    m_PlayerCardInfo->HideAndDeactivate();

    // The other player's info card, the same, a little further right.
    Vector const targetFrameAt = {0.01f, -0.007f, 0.0f};
    FormatTradeWidgetName("TICFrame");
    m_TargetCardFrame = CreateStaticControl(g_TradeWidgetName, g_InfoFrameMesh, &targetFrameAt,
                                          "hp_target_infocard_center", &zero, 0, 1, 1, 0, 0, 0, 1,
                                          0, 0, 0, &zero);
    m_TargetCardFrame->Hide();

    Vector const targetCloseAt = {0.01f, 0.0f, 0.0f};
    FormatTradeWidgetName("TICClose");
    m_TargetCardClose = CreateButtonControl(g_TradeWidgetName, g_CloseMesh, g_CloseMesh, nullptr,
                                          nullptr, &targetCloseAt, "hp_target_infocard_close", &zero,
                                          0, 0, 0, 1, 0, 0, 0);
    WinControlHalfExtentsFromMesh(&m_TargetCardClose->m_HalfExtents, &m_TargetCardClose->m_MeshHolder);
    m_TargetCardClose->Hide();

    Vector const targetModelAt = {0.01f, 0.0f, 0.0f};
    FormatTradeWidgetName("TICModel");
    m_TargetCardModel = CreateShipViewControl(
        g_TradeWidgetName, &modelRotSpeed, &targetModelAt, &modelYpr, &modelViewSize,
        "hp_target_infocard_model", false, false, &noColour, &noColour);
    m_TargetCardModel->Hide();
    m_TargetCardModel->m_ViewFlags &= 0x7f;

    Vector const targetTitleAt = {0.105f, 0.0125f, 0.0f};
    FormatTradeWidgetName("TICTitle");
    m_TargetCardTitle = CreateTextControl(g_TradeWidgetName, "SubHeader", &targetTitleAt,
                                        "hp_target_infocard_itemname", 0.255f, 0.01f, 1.5f, 0, FONT_ALIGN_START,
                                        0, 0);
    m_TargetCardTitle->Hide();
    m_TargetCardTitle->SetProperty(TEXT_PROP_UNKNOWN_22, 0, 1);

    FormatTradeWidgetName("TICInfo");
    m_TargetCardInfo = static_cast<CRichTextWin*>(
        WinFactoryCreate(g_TradeWidgetName, "RichTextWin", m_TargetCardFrame, nullptr));
    m_TargetCardInfo->SetNormSize(0.23f, 0.205f);
    Vector const targetInfoAt = {-0.117f, 0.0325f, 0.0f};
    m_TargetCardInfo->SetAttachOffset(&targetInfoAt);
    m_TargetCardInfo->HideAndDeactivate();

    FormatTradeWidgetName("TradeClose");
    m_TradeClose = CreateButtonControl(g_TradeWidgetName, g_CloseMesh, g_CloseMesh, nullptr, nullptr,
                                     &zero, "hp_tradecancel", &zero, 0, 0, 0, 1, 0, 0, 0);
    WinControlHalfExtentsFromMesh(&m_TradeClose->m_HalfExtents, &m_TradeClose->m_MeshHolder);

    // The three lists; the player's is filled at once.
    m_TargetList = new CTradeEquipList(this, "hp_target_inventory_list", "hp_target_scroll_bar",
                                     "hp_target_scroll_up", "hp_target_scroll_down",
                                     "hp_target_thumb_top", "hp_target_thumb_bottom", 5, 1, 0);
    m_PlayerList = new CTradeEquipList(this, "hp_player_inventory_list", "hp_player_scroll_bar",
                                     "hp_player_scroll_up", "hp_player_scroll_down",
                                     "hp_player_scroll_thumb_top", "hp_player_scroll_thumb_bottom",
                                     5, 1, 1);
    m_PlayerList->Rebuild(); // FUN_004bf720
    m_CenterList = new CTradeEquipList(this, "hp_center_inventory_list", "hp_center_scroll_bar",
                                     "hp_center_scroll_up", "hp_center_scroll_down",
                                     "hp_center_thumb_top", "hp_center_thumb_down", 5, 0, 1);

    // Closed, then browsing; drawn above the other windows.
    SetMode(TRADE_PANEL_LISTS_ONLY);
    SetMode(TRADE_PANEL_OFFERS);
    m_DrawLayer = 1;

    // The status and target panels are collapsed while trading; what they were is kept for the
    // close (0xef02).
    CHUD_Status* const status = GetHUDStatus(); // DAT_00674aa0
    if (status != nullptr)
    {
        m_HUDStatusWasExpanded = status->m_Expanded;
        if (m_HUDStatusWasExpanded != 0)
            status->ToggleExpanded(); // HUDItem vt+0x30
    }
    CHUDTargetBase* const target = g_HUDTargetPanel; // DAT_00674b04
    if (target != nullptr)
    {
        m_HUDTargetWasExpanded = target->m_Expanded;
        if (m_HUDTargetWasExpanded != 0)
            target->ToggleExpanded();
    }

    ChatPlaceMsgWinForTrade(1); // FUN_0046b450(1)
    return true;
}

// ---------------------------------------------------------------------------------------------
// Per frame
// ---------------------------------------------------------------------------------------------

void CNNTrade::Draw()
{
    // LAB_004c0120.
    Win3DFlushBeforeOverlayDraw(); // FUN_0045a9f0
    BlinkQuantityCaret(m_QuantityText); // FUN_004bff30
    CWinControl::Draw();               // FUN_005a0760

    // The player's bar, shaded right of the used share of the hold.
    if (m_PlayerCargoFull != nullptr)
    {
        double const hold = GetPlayerShipHoldSizeRetail(); // FUN_004c4610
        double ratio;
        if (m_PlayerCargoUsed > 1e-5) // DAT_005cbfb0
        {
            ratio = m_PlayerCargoUsed / hold;
            if (ratio > 1.0)                // DAT_005c89b8
                ratio = 1.0;
        }
        else
        {
            ratio = 0.0; // DAT_005c8ba8
        }
        m_PlayerCargoFull->m_UseColours = 1;
        // The quad and the mesh are both the (hidden) full bar's.
        DrawCargoFill(m_PlayerCargoFull, CargoFillX(m_PlayerCargoFull, ratio));
    }

    // The other player's bar.
    if (m_TargetCargoFull == nullptr)
        return;

    double ratio;
    if (m_TargetCargoUsed > 1e-5)
    {
        ratio = m_TargetCargoUsed / m_TargetHoldSize;
        if (ratio > 1.0)
            ratio = 1.0;
    }
    else
    {
        ratio = 0.0;
    }
    m_TargetCargoFull->m_UseColours = 1;
    DrawCargoFill(m_TargetCargoFull, CargoFillX(m_TargetCargoFull, ratio));
}

bool CNNTrade::KeyEvent(unsigned key, unsigned char* modifiers)
{
    // FUN_004c2c70 (RET 8). Only the quantity panel takes keys, and only with modifier bit 0
    // (WIN3D_KEY_RELEASED, a key-up event) or bit 1 (WIN3D_KEY_PRESSED). The value changes on
    // the release event only.
    bool handled = false;
    if (m_Mode != TRADE_PANEL_QUANTITY)
        return false;
    unsigned char const mods = *modifiers;
    unsigned char const released = (unsigned char)(mods & WIN3D_KEY_RELEASED);
    if (released == 0 && (mods & WIN3D_KEY_PRESSED) == 0)
        return false;

    int const code = (int)key;
    if (code == VK_BACK)
    {
        // Backspace drops the last digit.
        if (released != 0)
            m_Quantity = m_Quantity / 10;
        handled = true;
    }
    else if (code >= '0' && code <= '9')
    {
        // The first digit typed replaces the value; a value outside the bar's range is ignored.
        handled = true;
        if (released != 0)
        {
            if (m_QuantityTyped == 0)
                m_Quantity = 0;
            int const typed = code + m_Quantity * 10 - '0';
            if (typed >= m_QuantityBar->m_MinRange && typed <= m_QuantityBar->m_MaxRange)
                m_Quantity = typed;
        }
    }

    m_QuantityTyped = 1;
    if (handled)
    {
        m_QuantityBar->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)m_Quantity, 0);
        SetQuantity(m_Quantity);
    }
    return handled;
}

// ---------------------------------------------------------------------------------------------
// Quantity panel and modes
// ---------------------------------------------------------------------------------------------

void CNNTrade::SetQuantity(int newQuantity)
{
    // FUN_004c1a10 (RET 4).
    if (m_QuantityBar != nullptr)
    {
        if (newQuantity > m_QuantityBar->m_MaxRange)
            newQuantity = m_QuantityBar->m_MaxRange;
        else if (newQuantity < m_QuantityBar->m_MinRange)
            newQuantity = m_QuantityBar->m_MinRange;
    }

    // "%d" into the first 32 characters of the buffer, then copied backwards into the second
    // half with a ',' after every third digit from the right.
    wchar_t buffer[64];
    swprintf(buffer, 32, g_QuantityFormat, newQuantity);
    int remaining = (int)wcslen(buffer);
    wchar_t* out = &buffer[32 + remaining + remaining / 3];
    *out = L'\0';
    wchar_t const* in = &buffer[remaining - 1];
    int group = 0;
    while (remaining != 0)
    {
        wchar_t const digit = *in;
        --out;
        --remaining;
        ++group;
        --in;
        *out = digit;
        if (group != 3)
            continue;

        if (remaining == 0)
            break;
        --out;
        *out = L',';
        group = 0;
    }

    m_QuantityText->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(out), 0);
    m_Quantity = newQuantity;
}

void CNNTrade::SetMode(int newMode)
{
    // FUN_004c1ae0 (RET 4).
    int previous = m_Mode;
    if (newMode == TRADE_PANEL_QUANTITY_RECHECK)
    {
        previous = TRADE_PANEL_QUANTITY_RECHECK;
        newMode = TRADE_PANEL_QUANTITY;
    }
    m_Mode = newMode;

    if (newMode == TRADE_PANEL_LISTS_ONLY)
    {
        // Everything but the lists hidden.
        m_TitleFrame->Hide();
        m_TitleArrow->Hide();
        m_TitleText->Hide();
        m_QuantityLine->Hide(); // FUN_004bed40 inlined
        m_QuantityTitle->Hide();
        m_QuantityFrame->Hide();
        m_QuantityAccept->Hide();
        m_QuantityReject->Hide();
        m_QuantityText->Hide();
        m_QuantityBar->Hide();
        for (size_t index = 0; index < m_CenterList->GetLines().size(); ++index)
            m_CenterList->GetLines()[index]->Hide();
        m_CenterList->GetScrollBar()->Hide();
        m_AcceptTradeFrame->Hide();
        m_AcceptTradeText->Hide();
        return;
    }

    if (newMode == TRADE_PANEL_OFFERS)
    {
        // The arrow, the title, the offer list and "accept trade".
        m_TitleFrame->Hide();
        m_TitleArrow->Show();
        m_TitleText->Show();
        m_QuantityLine->Hide(); // FUN_004bed40 inlined
        m_QuantityTitle->Hide();
        m_QuantityFrame->Hide();
        m_QuantityAccept->Hide();
        m_QuantityReject->Hide();
        m_QuantityText->Hide();
        m_QuantityBar->Hide();
        for (size_t index = 0; index < m_CenterList->GetLines().size(); ++index)
            m_CenterList->GetLines()[index]->Show(); // FUN_004bedc0
        m_CenterList->GetScrollBar()->Show();
        m_CenterList->Refresh(-1);
        m_AcceptTradeFrame->Show();
        m_AcceptTradeText->Show();
        return;
    }

    if (newMode != TRADE_PANEL_QUANTITY)
        return;

    // The quantity panel replaces the offer list.
    for (size_t index = 0; index < m_CenterList->GetLines().size(); ++index)
        m_CenterList->GetLines()[index]->Hide();
    m_CenterList->GetScrollBar()->Hide();
    m_AcceptTradeFrame->Hide();
    m_AcceptTradeText->Hide();
    m_TitleFrame->Hide();
    m_TitleArrow->Show();
    m_TitleText->Show();
    m_QuantityLine->SetItem(m_SelectedItem); // FUN_004bef00
    m_QuantityLine->Show();                // FUN_004bedc0
    m_QuantityTitle->Show();
    m_QuantityFrame->Show();
    m_QuantityAccept->Show();
    m_QuantityReject->Show();
    m_QuantityText->Show();
    m_QuantityBar->Show();

    // The other hold's free space is 1000 when the other ship's hold size is unknown.
    EquipDesc unit = *m_SelectedItem;
    unit.SetCount(1);
    bool const fromPlayer = m_SelectedLine->GetOwner() == m_PlayerList;
    double const unitVolume = unit.GetCargoSpaceOccupied();
    double free;
    if (m_TargetHoldSize != 0.0)
        free = m_TargetHoldSize - m_TargetCargoUsed;
    else
        free = 1000.0;

    // The most the other side can take. Held is 0 again by the clamp, so the clamp and the
    // bar's minimum are 0.
    // Retail asks the ship Create stored and the ship SetTarget stored (0x004c1d2f, 0x004c1d6d)
    // without a test: the player's ship is null while docked, the other ship is left as
    // allocated when SetTarget found none, and either is freed when its object is deleted
    // while the window is open. The port looks both ships up here and takes 0 as the most
    // when one of them is missing.
    int held = 0;
    int most;
    if (unit.m_ArchID == g_ShieldBatteryArchID) // DAT_00674a88
    {
        most = m_TargetBatteryLimit - m_TargetBatteries - (fromPlayer ? m_BatteriesOffered : 0);
    }
    else if (unit.m_ArchID == g_NanobotArchID) // DAT_00674a8c
    {
        most = m_TargetNanobotLimit - m_TargetNanobots - (fromPlayer ? m_NanobotsOffered : 0);
    }
    else
    {
        m_PlayerShip = HUDShipOfObjRw(GetPlayerObjRW()); // FUN_0054baf0, FUN_00543320
        if (m_PlayerShip == nullptr)
        {
            most = 0;
        }
        else if (m_PlayerShip->GetAmmoCapacityRemaining(unit.m_ArchID) > -1)
        {
            // Ammo: the other ship's room less what is already offered.
            if (fromPlayer)
            {
                EquipDesc const* const offered = m_CenterList->GetItems().FindMatchingCargo(unit.m_ArchID, 1, 1.0f);
                if (offered != nullptr)
                    held = offered->m_Count;
            }
            m_TargetShip = HUDShipOfObjRw(FindTradeObject(m_TargetObjectID));
            if (m_TargetShip != nullptr)
                most = m_TargetShip->GetAmmoCapacityRemaining(unit.m_ArchID) - held;
            else
                most = 0;
            held = 0;
        }
        else if (unitVolume != 0.0)
        {
            most = (int)(free / unitVolume); // ftol
        }
        else
        {
            most = m_SelectedItem->m_Count;
        }
    }
    if (most < held)
        most = 0;
    if (!fromPlayer)
        most = m_SelectedItem->m_Count;

    // A single unit of the player's has no bar.
    m_QuantityBar->m_MinRange = held;
    m_QuantityBar->m_MaxRange = (m_SelectedItem->m_Count < most) ? m_SelectedItem->m_Count : most;
    if (fromPlayer && m_SelectedItem->m_Count == 1)
        m_QuantityBar->Hide();

    // Re-entered (4) with a value that no longer fits: the voice line; a fresh panel forgets
    // the typed digits.
    if (previous == TRADE_PANEL_QUANTITY_RECHECK)
    {
        if (m_QuantityBar->m_Value > most)
            NNVoiceEnqueue(INSUFFICIENT_CARGO_SPACE_VOICE_ID, 0); // FUN_00489e80(DAT_00672458, 0)
    }
    else
    {
        m_QuantityTyped = 0;
    }

    // Start at the most; the title says which way it goes.
    m_QuantityBar->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)most, 0);
    SetQuantity(most);
    m_QuantityTitle->SetProperty(TEXT_PROP_SET_IDS, (m_SelectedLine->GetOwner() == m_PlayerList) ? 0x757 : 0x758, 0);

    // Nothing fits: the voice line and back to browsing.
    if (most >= 1)
        return;
    NNVoiceEnqueue(INSUFFICIENT_CARGO_SPACE_VOICE_ID, 0);
    CTradeEquipList* const owner = m_SelectedLine->GetOwner();
    SetTradeMark(m_SelectedItem, 0);
    m_SelectedLine = nullptr;
    m_SelectedItem = nullptr;
    owner->Refresh(-1);
    SetMode(TRADE_PANEL_OFFERS);
}

// ---------------------------------------------------------------------------------------------
// The other player's side (IClient slots)
// ---------------------------------------------------------------------------------------------

void CNNTrade::AddTargetItem(EquipDesc const* item)
{
    // FUN_004c2220 (RET 4).
    // Retail adds any item and then sums the list's cargo volume, which reads the item's
    // equipment archetype without a test (Common 0630a91a): an archetype the client lacks
    // faults. The port leaves such an item out of the window and ends the trade as the close
    // button does (0x004c2e4a..0x004c2e70), so that the trade cannot be accepted with an item
    // the window does not show.
    if (item->m_ArchID != 0 && Archetype::GetEquipment(item->m_ArchID) == nullptr)
    {
        g_Server->TerminateTrade(GetPlayerConnectionID(), 0);
        m_TradeClose->Disable();
        return;
    }

    if (m_TargetList != nullptr)
    {
        // A copy without the selection mark, merged when combinable.
        EquipDesc copy = *item;
        SetTradeMark(&copy, 0);
        m_TargetList->GetMutableItems().AddEquipmentItem(copy, ArchIsCombinable(copy.m_ArchID));
        m_TargetList->SetCargoVolume(m_TargetList->GetItems().GetCargoSpaceOccupied());
        RefreshTradeListRange(m_TargetList);

        // The other hold as it will be after the trade.
        CClientGameobj* const object = FindTradeObject(m_TargetObjectID);
        if (object != nullptr)
        {
            CShip* const ship = HUDShipOfObjRw(object); // FUN_00543320, not null-tested after
            double const targetOffer = m_TargetList->GetCargoVolume();
            double const playerOffer = m_CenterList->GetCargoVolume();
            m_TargetCargoUsed = (m_TargetHoldSize - ship->GetCargoHoldRemaining()) - targetOffer +
                              playerOffer;
        }

        double const playerOffer = m_CenterList->GetCargoVolume();
        double const targetOffer = m_TargetList->GetCargoVolume();
        m_PlayerCargoUsed = GetPlayerEquipDescListRetail().GetCargoSpaceOccupied() - playerOffer +
                          targetOffer; // FUN_004c4640
    }

    // An open quantity panel re-checks its limits.
    if (m_Mode == TRADE_PANEL_QUANTITY)
        SetMode(TRADE_PANEL_QUANTITY_RECHECK);
}

void CNNTrade::RemoveTargetItem(EquipDesc const* item)
{
    // FUN_004c2380 (RET 4).
    if (m_TargetList != nullptr)
    {
        EquipDescList& items = m_TargetList->GetMutableItems();
        EquipDesc* const before = items.FindEquipmentItem(item->m_ID);
        items.RemoveEquipmentItem(item->m_ID, item->m_Count);
        m_TargetList->SetCargoVolume(items.GetCargoSpaceOccupied());
        EquipDesc* const after = items.FindEquipmentItem(item->m_ID);
        RefreshTradeListRange(m_TargetList);
        EquipDesc* const kept = (after != nullptr) ? before : nullptr;

        // The two holds (see AddTargetItem).
        CClientGameobj* const object = FindTradeObject(m_TargetObjectID);
        if (object != nullptr)
        {
            CShip* const ship = HUDShipOfObjRw(object);
            double const targetOffer = m_TargetList->GetCargoVolume();
            double const playerOffer = m_CenterList->GetCargoVolume();
            m_TargetCargoUsed = (m_TargetHoldSize - ship->GetCargoHoldRemaining()) - targetOffer +
                              playerOffer;
        }
        double const playerOffer = m_CenterList->GetCargoVolume();
        double const targetOffer = m_TargetList->GetCargoVolume();
        m_PlayerCargoUsed = GetPlayerEquipDescListRetail().GetCargoSpaceOccupied() - playerOffer +
                          targetOffer;

        // The entry shown on the other player's card changed: close the card and drop the
        // selection. (A removed entry leaves Kept null, which matches a list with nothing
        // selected.) Retail compares only Kept (0x004c24b6): when the entry on the card is
        // erased, the card stays open on the freed node, and closing it or opening another
        // entry's card clears the mark byte in freed memory (0x004c2eed, 0x004c354a); when a
        // second entry has the same id, the mark of the erased one is cleared here
        // (0x004c24d4). The port also closes the card when its entry was erased (Before is the
        // selected entry, After is not), and clears the mark only on an entry that is still in
        // the list. In the stock game the card is never open: the rows' "?" buttons are created
        // hidden and never shown (0x004be8f5, 0x004bee53), so the selection stays null.
        EquipDesc* const selected = m_TargetList->GetSelectedItem();
        if (kept == selected || before == selected)
        {
            ShowInfoCard(m_TargetList, 0);
            if (m_TargetList->GetSelectedItem() != nullptr)
            {
                if (after == before)
                    SetTradeMark(m_TargetList->GetSelectedItem(), 0);
                m_TargetList->SetSelectedItem(nullptr);
            }
            m_TargetList->Refresh(-1);
        }
    }

    if (m_Mode == TRADE_PANEL_QUANTITY)
        SetMode(TRADE_PANEL_QUANTITY_RECHECK);
}

void CNNTrade::SetTarget(unsigned objectID)
{
    // FUN_004c2510 (RET 4).
    CClientGameobj* const object = FindTradeObject(objectID);
    m_TargetObjectID = objectID;
    if (object == nullptr)
        return;

    CShip* const ship = HUDShipOfObjRw(object); // FUN_00543320, not null-tested after
    m_TargetShip = ship;
    Archetype::CShipArchetype const* const shipArch = ship->Shiparch(); // CObject +0x88
    m_TargetHoldSize = shipArch->m_HoldSize;
    m_TargetCargoUsed = m_TargetHoldSize - ship->GetCargoHoldRemaining();
    m_TargetName->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(ship->GetPilotName()), 0);
    m_TargetOwnerPlayer = ship->GetOwnerPlayer(); // CSimple +0xb4
    m_TargetNanobotLimit = shipArch->m_NanobotLimit;
    if (m_TargetNanobotLimit == -1)
        m_TargetNanobotLimit = UNLIMITED_AMMO;
    m_TargetNanobots = shipArch->m_NanobotLimit - ship->GetRepairKitCapacityRemaining();
    m_TargetBatteryLimit = shipArch->m_ShieldBatteryLimit;
    if (m_TargetBatteryLimit == -1)
        m_TargetBatteryLimit = UNLIMITED_AMMO;
    m_TargetBatteries = shipArch->m_ShieldBatteryLimit - ship->GetShieldBatteryCapacityRemaining();
}

void CNNTrade::SetTargetAccepted(unsigned char accepted)
{
    // FUN_004c2620 (RET 4): ids 0x759 on green, else 0x75a on red; alpha 0xc0.
    if (accepted == 1)
    {
        m_TargetAcceptedText->SetProperty(TEXT_PROP_SET_IDS, 0x759, 0);
        m_TargetAcceptedText->m_TextColour = TradeColour(0, 0xff, 0, 0xc0);
    }
    else
    {
        m_TargetAcceptedText->SetProperty(TEXT_PROP_SET_IDS, 0x75a, 0);
        m_TargetAcceptedText->m_TextColour = TradeColour(0xff, 0, 0, 0xc0);
    }
}

void CNNTrade::SetPlayerAccepted(unsigned char accepted)
{
    // FUN_004c2690 (RET 4) -- FUN_004c2620 on +0x410.
    if (accepted == 1)
    {
        m_PlayerAcceptedText->SetProperty(TEXT_PROP_SET_IDS, 0x759, 0);
        m_PlayerAcceptedText->m_TextColour = TradeColour(0, 0xff, 0, 0xc0);
    }
    else
    {
        m_PlayerAcceptedText->SetProperty(TEXT_PROP_SET_IDS, 0x75a, 0);
        m_PlayerAcceptedText->m_TextColour = TradeColour(0xff, 0, 0, 0xc0);
    }
}

void CNNTrade::SetTargetMoney(int money)
{
    // FUN_004c2700 (RET 4) -- the body of FUN_004bf620 on +0x330, inlined in retail.
    m_TargetList->SetMoney(money);
}

void CNNTrade::ShowInfoCard(CTradeEquipList* list, unsigned char show)
{
    // FUN_004c2800 (RET 8).
    CacheString mesh;
    CacheString material;
    mesh.Clear();
    material.Clear();
    // Retail lends the bShow argument slot to FUN_004be6c0 as the name id and a stack local as
    // the info id; FUN_004be6c0 leaves both untouched only for an entry with no archetype at all.
    int idsName = (int)show;
    int idsInfo = 0;
    if (show != 0)
        GetTradeItemVisuals(list->GetSelectedItem(), &mesh, &material, &idsName, &idsInfo, true);

    if (list == m_PlayerList)
    {
        list->SetSelectMode(show);
        list->Refresh(-1);
        uintptr_t const hide = (show == 0) ? 1 : 0;
        m_PlayerCardFrame->SetProperty(WIN_PROP_HIDE, hide, 0);
        m_PlayerCardClose->SetProperty(WIN_PROP_HIDE, hide, 0);
        m_PlayerCardModel->SetProperty(WIN_PROP_HIDE, hide, 0);
        m_PlayerCardTitle->SetProperty(WIN_PROP_HIDE, hide, 0);
        if (show != 0)
        {
            // Retail's FUN_0053e4a0(1) on the ship view is a bare RET 4 and is not ported.
            if (mesh.m_Value != nullptr)
                m_PlayerCardModel->LoadMesh(mesh.m_Value, material.m_Value, false,
                                          false); // FUN_00585890
            m_PlayerCardTitle->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)idsName, 0);
            RenderDisplayList card;
            {
                CStyleNode style(TEXT_STYLE_CHAT_SYSTEM);
                RdlAppendNode(card, style.Clone());
            }
            LoadIDsIntoRdl((unsigned)idsInfo, card); // FUN_0057da40
            m_PlayerCardInfo->ClearContent();                      // FUN_0057b370
            m_PlayerCardInfo->AppendContent(card);                 // FUN_0057b3e0
            m_PlayerCardInfo->ShowAndActivate();
            m_PlayerCardInfo->ShowScrollBarV(true);                // FUN_00579bd0
        }
        else
        {
            m_PlayerCardInfo->HideAndDeactivate();
            m_PlayerCardInfo->ShowScrollBarV(false);
        }
    }
    else if (list == m_TargetList)
    {
        // The same for the other player's card, except that the ship view is loaded without
        // testing the mesh (0x004c2aad).
        list->SetSelectMode(show);
        list->Refresh(-1);
        uintptr_t const hide = (show == 0) ? 1 : 0;
        m_TargetCardFrame->SetProperty(WIN_PROP_HIDE, hide, 0);
        m_TargetCardClose->SetProperty(WIN_PROP_HIDE, hide, 0);
        m_TargetCardModel->SetProperty(WIN_PROP_HIDE, hide, 0);
        m_TargetCardTitle->SetProperty(WIN_PROP_HIDE, hide, 0);
        if (show != 0)
        {
            m_TargetCardModel->LoadMesh(mesh.m_Value, material.m_Value, false, false);
            m_TargetCardTitle->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)idsName, 0);
            RenderDisplayList card;
            {
                CStyleNode style(TEXT_STYLE_CHAT_SYSTEM);
                RdlAppendNode(card, style.Clone());
            }
            LoadIDsIntoRdl((unsigned)idsInfo, card);
            m_TargetCardInfo->ClearContent();
            m_TargetCardInfo->AppendContent(card);
            m_TargetCardInfo->ShowAndActivate();
            m_TargetCardInfo->ShowScrollBarV(true);
        }
        else
        {
            m_TargetCardInfo->HideAndDeactivate();
            m_TargetCardInfo->ShowScrollBarV(false);
        }
    }

    // The quantity panel's item follows the card of its list.
    if (m_SelectedLine != nullptr && m_SelectedLine->GetOwner() == list)
        SetTradeMark(m_SelectedItem, show);
}

// ---------------------------------------------------------------------------------------------
// Messages
// ---------------------------------------------------------------------------------------------

intptr_t CNNTrade::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // FUN_004c2d50 (RET 0xc).
    CWinControl* const control = reinterpret_cast<CWinControl*>(a);

    if (msg == WIN_NOTIFY_HIGHLIGHT || msg == WIN_NOTIFY_UNHIGHLIGHT)
    {
        // Mouse over (0x2c) / out (0x2d): a row's frames follow the hovered button's bit 2, get
        // bit 0 (pressed-look) set or cleared and the row is lifted: layer 2 when selected
        // (bit 6), else 1 while hovered. Only ButtonControls send these (0x0055b8cb,
        // 0x0055bbf9); the rows' buttons carry the row in +0x2f0.
        CTradeEquipListLine* const line = static_cast<CTradeEquipListLine*>(control->m_OwnerData);
        if (line == nullptr)
            return 0;
        if (control == line->GetInfoCard())
            return 0;
        unsigned char const bit2 =
            (unsigned char)(static_cast<CNNButtonControl*>(control)->GetButtonBits() & BUTTON_LIT_WHILE_PRESSED);
        unsigned char flags = line->GetIconFrame()->GetButtonBits();
        line->GetIconFrame()->SetButtonBits((unsigned char)(((flags ^ bit2) & 0x04) ^ flags));
        flags = line->GetInfoFrame()->GetButtonBits();
        line->GetInfoFrame()->SetButtonBits((unsigned char)(((flags ^ bit2) & 0x04) ^ flags));
        unsigned layer;
        if (msg == WIN_NOTIFY_HIGHLIGHT)
        {
            line->GetIconFrame()->SetButtonBits((unsigned char)(line->GetIconFrame()->GetButtonBits() | 1));
            line->GetInfoFrame()->SetButtonBits((unsigned char)(line->GetInfoFrame()->GetButtonBits() | 1));
            layer = 1;
        }
        else
        {
            line->GetIconFrame()->SetButtonBits((unsigned char)(line->GetIconFrame()->GetButtonBits() & ~BUTTON_HOVERED));
            line->GetInfoFrame()->SetButtonBits((unsigned char)(line->GetInfoFrame()->GetButtonBits() & ~BUTTON_HOVERED));
            layer = 0;
        }
        if ((line->GetIconFrame()->GetButtonBits() & BUTTON_SELECTED) != 0)
            layer = 2;
        line->GetIconFrame()->SetDrawLayer(layer);
        line->GetIconMesh()->SetDrawLayer(layer);
        line->GetInfoFrame()->SetDrawLayer(layer);
        line->GetHealthBar()->SetDrawLayer(layer);
        line->GetItemCount()->SetDrawLayer(layer);
        if (line->GetInfoCard() != nullptr)
            line->GetInfoCard()->SetDrawLayer(layer);
        return 0;
    }

    if (msg == WIN_NOTIFY_SCROLL_VALUE)
    {
        // The quantity bar moved, or a list's bar (its +0x2f0 is the list) scrolled.
        if (control == m_QuantityBar)
        {
            if (m_Quantity != (int)b)
                SetQuantity((int)b);
            return 0;
        }
        CTradeEquipList* const list = static_cast<CTradeEquipList*>(control->m_OwnerData);
        if (list != nullptr && list->GetTopIndex() != (int)b)
        {
            list->SetTopIndex((int)b);
            list->Refresh(-1);
        }
        return 0;
    }

    if (msg == WIN_MSG_HIDE)
    {
        // Close: the HUD panels the window collapsed come back, then the window takes itself
        // apart.
        if (m_HUDStatusWasExpanded != 0)
        {
            CHUD_Status* const status = GetHUDStatus();
            if (status != nullptr && status->m_Expanded == 0)
                status->ToggleExpanded();
        }
        if (m_HUDTargetWasExpanded != 0)
        {
            CHUDTargetBase* const target = g_HUDTargetPanel;
            if (target != nullptr && target->m_Expanded == 0)
                target->ToggleExpanded();
        }
        ChatPlaceMsgWinForTrade(0); // FUN_0046b450(0)
        CWin3D::Reparent(this, nullptr); // FUN_0059dd00
        CWin3D::DeleteTree(this); // FUN_0043d2a0, inlined in retail
        return 0;
    }

    if (msg != WIN_NOTIFY_CLICK)
        return 0;

    // --- 0x26: a click ---
    if (control == m_TradeClose)
    {
        // IServer +0x140, then the button is disabled.
        g_Server->TerminateTrade(GetPlayerConnectionID(), 0);
        m_TradeClose->Disable();
        return 0;
    }

    if (control == m_PlayerCardClose || control == m_TargetCardClose)
    {
        CTradeEquipList* const list = (control == m_PlayerCardClose) ? m_PlayerList : m_TargetList;
        ShowInfoCard(list, 0);
        if (list->GetSelectedItem() != nullptr)
        {
            SetTradeMark(list->GetSelectedItem(), 0);
            list->SetSelectedItem(nullptr);
        }
        list->Refresh(-1);
        return 0;
    }

    if (control == m_QuantityAccept)
    {
        // Move the chosen quantity. From the offer (+0x334) the value is what stays offered;
        // from the player's cargo (+0x338) it is what is added to the offer.
        EquipDesc* unmark = m_SelectedItem; // cleared when its entry is gone
        EquipDesc* const item = m_SelectedItem;
        unsigned const session = GetPlayerConnectionID(); // DAT_00673344

        if (item->m_ArchID == 0)
        {
            // Credits.
            if (m_SelectedLine->GetOwner() == m_CenterList)
            {
                int const value = m_QuantityBar->m_Value;
                if (value < item->m_Count)
                {
                    int const back = item->m_Count - value;
                    if (m_CenterList->SetMoney(m_CenterList->GetCreditsTemplate().m_Count - back) == 0)
                        unmark = nullptr;
                    m_PlayerList->SetMoney(m_PlayerList->GetCreditsTemplate().m_Count + back);
                    g_Server->SetTradeMoney(
                        session, (unsigned long)m_CenterList->GetCreditsTemplate().m_Count);
                }
            }
            else if (m_QuantityBar->m_Value != 0)
            {
                g_Server->SetTradeMoney(session, (unsigned long)(
                                                     m_CenterList->GetCreditsTemplate().m_Count +
                                                     m_QuantityBar->m_Value));
                m_CenterList->SetMoney(m_CenterList->GetCreditsTemplate().m_Count + m_QuantityBar->m_Value);
                if (m_PlayerList->SetMoney(m_PlayerList->GetCreditsTemplate().m_Count - m_QuantityBar->m_Value) == 0)
                    unmark = nullptr;
            }
        }
        else if (m_SelectedLine->GetOwner() == m_CenterList)
        {
            // Back from the offer to the player.
            int const value = m_QuantityBar->m_Value;
            if (value < item->m_Count)
            {
                EquipDesc moved = *item;
                int const back = moved.m_Count - value;
                if (moved.m_ArchID == g_ShieldBatteryArchID)
                    m_BatteriesOffered = value;
                else if (moved.m_ArchID == g_NanobotArchID)
                    m_NanobotsOffered = value;
                if (back > 0)
                {
                    moved.SetCount(back);
                    g_Server->DelTradeEquip(session, moved); // IServer +0x150

                    EquipDescList& offer = m_CenterList->GetMutableItems();
                    EquipDesc* const before = offer.FindEquipmentItem(moved.m_ID);
                    offer.RemoveEquipmentItem(moved.m_ID, moved.m_Count);
                    m_CenterList->SetCargoVolume(offer.GetCargoSpaceOccupied());
                    EquipDesc* const after = offer.FindEquipmentItem(moved.m_ID);
                    RefreshTradeListRange(m_CenterList);
                    unmark = (after != nullptr) ? before : nullptr;

                    EquipDesc copy(moved);
                    SetTradeMark(&copy, 0);
                    m_PlayerList->GetMutableItems().AddEquipmentItem(copy, ArchIsCombinable(copy.m_ArchID));
                    m_PlayerList->SetCargoVolume(m_PlayerList->GetItems().GetCargoSpaceOccupied());
                    RefreshTradeListRange(m_PlayerList);

                    CClientGameobj* const object = FindTradeObject(m_TargetObjectID);
                    if (object != nullptr)
                    {
                        CShip* const ship = HUDShipOfObjRw(object);
                        double const targetOffer = m_TargetList->GetCargoVolume();
                        double const playerOffer = m_CenterList->GetCargoVolume();
                        m_TargetCargoUsed = (m_TargetHoldSize - ship->GetCargoHoldRemaining()) -
                                          targetOffer + playerOffer;
                    }
                    double const playerOffer = m_CenterList->GetCargoVolume();
                    double const targetOffer = m_TargetList->GetCargoVolume();
                    m_PlayerCargoUsed = GetPlayerEquipDescListRetail().GetCargoSpaceOccupied() -
                                      playerOffer + targetOffer;
                }
            }
        }
        else
        {
            // From the player's cargo into the offer.
            if (m_QuantityBar->m_Value != 0)
            {
                EquipDesc moved = *item;
                moved.SetCount(m_QuantityBar->m_Value);
                g_Server->AddTradeEquip(session, moved); // IServer +0x14c
                if (moved.m_ArchID == g_ShieldBatteryArchID)
                    m_BatteriesOffered += m_QuantityBar->m_Value;
                else if (moved.m_ArchID == g_NanobotArchID)
                    m_NanobotsOffered += m_QuantityBar->m_Value;

                EquipDesc copy(moved);
                SetTradeMark(&copy, 0);
                m_CenterList->GetMutableItems().AddEquipmentItem(copy, ArchIsCombinable(copy.m_ArchID));
                m_CenterList->SetCargoVolume(m_CenterList->GetItems().GetCargoSpaceOccupied());
                RefreshTradeListRange(m_CenterList);

                EquipDescList& cargo = m_PlayerList->GetMutableItems();
                EquipDesc* const before = cargo.FindEquipmentItem(moved.m_ID);
                cargo.RemoveEquipmentItem(moved.m_ID, moved.m_Count);
                m_PlayerList->SetCargoVolume(cargo.GetCargoSpaceOccupied());
                EquipDesc* const after = cargo.FindEquipmentItem(moved.m_ID);
                RefreshTradeListRange(m_PlayerList);
                unmark = (after != nullptr) ? before : nullptr;

                CClientGameobj* const object = FindTradeObject(m_TargetObjectID);
                if (object != nullptr)
                {
                    CShip* const ship = HUDShipOfObjRw(object);
                    double const targetOffer = m_TargetList->GetCargoVolume();
                    double const playerOffer = m_CenterList->GetCargoVolume();
                    m_TargetCargoUsed = (m_TargetHoldSize - ship->GetCargoHoldRemaining()) -
                                      targetOffer + playerOffer;
                }
                double const playerOffer = m_CenterList->GetCargoVolume();
                double const targetOffer = m_TargetList->GetCargoVolume();
                m_PlayerCargoUsed = GetPlayerEquipDescListRetail().GetCargoSpaceOccupied() -
                                  playerOffer + targetOffer;
            }
        }

        // The panel closes.
        CTradeEquipList* const owner = m_SelectedLine->GetOwner();
        if (unmark != nullptr)
            SetTradeMark(unmark, 0);
        m_SelectedLine = nullptr;
        m_SelectedItem = nullptr;
        owner->Refresh(-1);
        SetMode(TRADE_PANEL_OFFERS);
        return 0;
    }

    if (control == m_QuantityReject)
    {
        CTradeEquipList* const owner = m_SelectedLine->GetOwner();
        SetTradeMark(m_SelectedItem, 0);
        m_SelectedLine = nullptr;
        m_SelectedItem = nullptr;
        owner->Refresh(-1);
        SetMode(TRADE_PANEL_OFFERS);
        return 0;
    }

    if (control == m_AcceptTradeFrame)
    {
        // The player accepts: green text, IServer +0x144.
        m_PlayerAcceptedText->SetProperty(TEXT_PROP_SET_IDS, 0x759, 0);
        m_PlayerAcceptedText->m_TextColour = TradeColour(0, 0xff, 0, 0xc0);
        g_Server->AcceptTrade(GetPlayerConnectionID(), true);
        return 0;
    }

    // A row's button.
    CTradeEquipListLine* const line = static_cast<CTradeEquipListLine*>(control->m_OwnerData);
    if (line == nullptr || line->IsInUse() == 0)
        return 0;
    CTradeEquipList* const list = line->GetOwner();
    if (control != line->GetInfoCard())
    {
        if (list == nullptr)
            return 0;
        if (list->GetSelectMode() == 0)
        {
            if (list == m_TargetList)
                return 0;

            // Open the quantity panel on the row's item.
            if (line->GetItem() == m_SelectedItem)
                return 0;
            if (m_SelectedItem != nullptr)
                SetTradeMark(m_SelectedItem, 0);
            m_SelectedLine = line;
            m_SelectedItem = line->GetItem();
            SetTradeMark(m_SelectedItem, 1);
            list->Refresh(-1);
            SetMode(TRADE_PANEL_QUANTITY);
            return 0;
        }
    }

    // The "?" button, or any button of a list in select mode: the row's item goes onto the
    // list's info card. Retail: List is not tested on the "?" path (0x004c3519 jumps straight
    // to 0x004c3540).
    if (list->GetSelectedItem() != nullptr)
    {
        SetTradeMark(list->GetSelectedItem(), 0);
        list->SetSelectedItem(nullptr);
    }
    EquipDesc* const item = line->GetItem();
    if (item != nullptr)
    {
        list->SetSelectedItem(item);
        SetTradeMark(item, 1);
    }
    ShowInfoCard(list, IDS_BLANK);
    list->Refresh(-1);
    return 0;
}
