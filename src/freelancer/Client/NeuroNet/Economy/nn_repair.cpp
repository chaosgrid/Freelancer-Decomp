// The repair window: building the repair list, Create, update, drawing and the OK handling. See
// nn_repair.h.
//
// Retail: freelancer.exe, Client\nn\NN_Repair.cpp, class NN_Repair.

#include "NeuroNet/Economy/nn_repair.h"

#include "Interface/cargo_bar_control.h"
#include "Core/player_state.h" // GetPlayerCreditsRetail, GetPlayerHealthScaleRetail, the
                                    // revisions, the collision-group and equipment lists,
                                    // GetPlayerShipArchetypeIDRetail
#include "NeuroNet/Economy/client_base_market.h"     // ClientMarketGetPrice (FUN_00438060),
#include "NeuroNet/Controls/nn_button_control.h"
                                    // GetClientLocationBaseMarket (FUN_0043a510),
                                    // GetClientCurrentLocationBaseData (FUN_0043b630)
#include "Common/client_cliobj.h"          // Archetype::CliObjMaterialPaths (companion +0x20)
#include "Interface/event_handler.h"   // CEventHandler::PushCancelHandler (FUN_00576360)
#include "Space/HUD/hud_target.h"             // HUDIsMousePickBlocked (FUN_0045a740),
                                    // HUDCollisionGroupTypeIDs (FUN_0045a7c0)
#include "Interface/ui_sounds.h"           // PlayOrRewindUISoundSlot (FUN_005645c0)
#include "GameFlow/location_controller.h"     // GetClientLocationCurrentBase (DAT_0066873c)
#include "Common/misc_util.h"              // FormatGroupedNumber (FUN_004779a0)
#include "GameFlow/nav_bar.h"                // NavBarCloseService (FUN_004424f0)
#include "NeuroNet/Economy/nn_inventory.h"           // ReqPlayerSpendCashRetail, ReqPlayerHullStatusRetail,
                                    // ReqPlayerCollisionGroupsRetail, ReqPlayerEquipmentRetail
#include "NeuroNet/nn_messaging.h"           // NNVoiceEnqueue (FUN_00489e80)
#include "NeuroNet/Controls/nn_static_control.h"
#include "NeuroNet/Controls/nn_text_control.h"
#include "NeuroNet/Controls/nn_ui_pulse.h"            // g_NNPaletteGreen
#include "Interface/ship_view_control.h"      // ShipViewEquipmentHPClass (FUN_005835f0)
#include "Interface/UIPage/ui_scroll.h"
#include "Interface/win3d.h"                  // Win3DReparent, Win3DFindByName, Win3DDeleteTree
#include "Interface/win_factory.h"
#include "Interface/wire_controls.h"          // WireControlsJoinColumn (FUN_005a4b50)

#include "common_archetype.h"
#include "common_goods.h"           // EquipDesc, EquipDescList, GoodInfo, BaseData, Arch2Good
#include "common_id.h"              // CreateID
#include "string_ids.h"
#include "bit_cast.h"

#include <list>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

// Retail DAT_00672210 -- WINFACTORY<NN_Repair> static (LAB_004b2ba0 -> FUN_004b4830; Create
// FUN_004b48a0; atexit LAB_004b2bc0 -> FUN_00579380).
CWinfactory<CNNRepair> g_NNRepairFactory("NN_Repair");

namespace
{
    char const g_BackgroundMesh[] = "Interface\\NeuroNet\\Inventory\\repair_bakgrnd.cmp";
    char const g_CloseMesh[] = "Interface\\NeuroNet\\Inventory\\X.3db";
    char const g_CheckMesh[] = "Interface\\NeuroNet\\Inventory\\check.3db";
    char const g_BlackBoxMesh[] = "Interface\\NeuroNet\\Inventory\\repairblackbox.3db";
    char const g_CheckToggleMesh[] = "Interface\\NeuroNet\\Inventory\\checktoggle.3db";
    char const g_SelectSound[] = "ui_select_item";
    // PTR_DAT_005d0ec4 -- L"%d".
    wchar_t const g_CountFormat[] = L"%d";

    // LAB_004b2bd0 -- DAT_0067220c = CreateID("repair_complete"); read once, by the OK button
    // (0x004b37b5).
    unsigned const NN_VOICE_REPAIR_COMPLETE_ID = CreateID("repair_complete");

    // DAT_00672244 / DAT_00672240 / DAT_0067223c (-0.6f / -0.6f / 0.6f, static inits
    // LAB_004b2b70 / LAB_004b2b80 / LAB_004b2b90) are this TU's copies of a header float
    // constant that nothing reads; the port has no counterpart.

    uintptr_t PointerArg(void const* pointer)
    {
        return reinterpret_cast<uintptr_t>(pointer);
    }

    // The first material path of an equipment archetype's companion, 0 when it has none
    // (inlined at 0x004b3c77 / 0x004b3c9f).
    char const* FirstMaterialPath(Archetype::CEquipmentArchetype const* equipment)
    {
        Archetype::ICliObj* const companion = equipment->m_Companion;
        if (companion == nullptr)
            return nullptr;
        Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> const* const paths =
            Archetype::CliObjMaterialPaths(companion);
        if (paths->begin == nullptr || paths->end - paths->begin == 0)
            return nullptr;
        return paths->begin->path;
    }
}

CNNRepair::CNNRepair()
    : m_ScrollOffset(0)
    , m_OkButton(nullptr)
    , m_CancelButton(nullptr)
    , m_Hovered(-1)
    , m_EquipRevision(0xffffffff)
    , m_CollisionRevision(0xffffffff)
    , m_HealthScale(-1.0f)
{
    // Inlined into FUN_004b48a0 (0x004b48e3). The control arrays are not written.
}

CNNRepair::~CNNRepair()
{
    // FUN_004b2c10.
}

int CNNRepair::SelectedTotal() const
{
    int total = 0;
    for (size_t index = 0; index < m_Items.size(); ++index)
    {
        if (m_Items[index].selected != 0)
            total += m_Items[index].cost;
    }
    return total;
}

void CNNRepair::ShowTotalCost()
{
    wchar_t buffer[0x100];
    swprintf(buffer, 0x100, g_CountFormat, SelectedTotal());
    m_TotalCost->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(buffer), 0);
}

void CNNRepair::ShowPlayerCash()
{
    wchar_t buffer[0x100];
    FormatGroupedNumber(buffer, (int)GetPlayerCreditsRetail(), IDS_CREDITS_DOLLAR);
    m_PlayerCash->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(buffer), 0);
}

bool CNNRepair::Create(CWin3D* newParent, void* data)
{
    // FUN_004b2c90 (RET 8).
    SetMesh(g_BackgroundMesh, 0);
    WinControlHalfExtentsFromMesh(&m_HalfExtents, &m_MeshHolder); // FUN_005a1340

    {
        Vector const position = {0.0f, -0.204f, 0.0f};
        Vector const half = {0.133f, 0.026f, 0.0f};
        m_OkButton = CreateWireButtonControl("RepairOkButton", "ui_execute_transaction", &position,
                                           &half, 0, 0, IDS_TIP_REPAIR_THE_SELECTED_ITEMS, 0, 0);
        m_OkButton->Hide();
    }
    {
        Vector const position = {0.0f, -0.216f, 0.0f};
        m_RepairText = CreateTextControl("RepairText", "ButtonText", &position, nullptr, 0.265f, 0.06f,
                                       1.5f, IDS_REPAIR, 1, 0, 0);
        m_RepairText->Hide();
    }
    {
        Vector const position = {0.22f, 0.231f, 0.0f};
        Vector const half = {0.02f, 0.02f, 0.0f};
        m_CancelButton = CreateButtonControl("RepairCancelButton", g_CloseMesh, nullptr, g_SelectSound,
                                           nullptr, &position, nullptr, &half, 0, 0, 0, 0, IDS_DIALOG_CANCEL, 0,
                                           0);
    }

    // Nine rows, 0.0282 apart, all in float (the item-name row's qword 0x005d5370 is 0.141f
    // widened, so it is the same value).
    char name[0x100];
    for (int index = 0; index < 9; ++index)
    {
        float const step = (float)index * 0.0282f;
        float const checkY = 0.14f - step;
        float const rowY = 0.141f - step;
        float const damageY = 0.13f - step;
        Vector const smallObject = {0.014f, 0.014f, 0.0f};

        sprintf(name, "RepairCheckBox%d", index);
        {
            Vector const position = {-0.215f, checkY, 0.0f};
            m_CheckBoxes[index] = CreateToggleButtonControl(name, g_CheckMesh, g_BlackBoxMesh,
                                                          g_SelectSound, nullptr, &position, nullptr,
                                                          &smallObject, 0, 0, 1, 0, IDS_TIP_SELECT_UNSELECT_FOR_REPAIR, 0);
        }
        sprintf(name, "RepairCheckBoxFrame%d", index);
        {
            Vector const position = {-0.215f, checkY, 0.0f};
            m_CheckBoxFrames[index] = CreateWireButtonControl(name, g_SelectSound, &position, &smallObject, 0, 0,
                                                            0, 0, 0);
        }
        sprintf(name, "RepairIconFrames%d", index);
        {
            Vector const position = {-0.176f, rowY, 0.0f};
            m_IconFrames[index] = CreateWireButtonControl(name, g_SelectSound, &position, &smallObject, 0, 0, 0,
                                                        0, 0);
        }
        sprintf(name, "RepairSmallIcons%d", index);
        {
            Vector const position = {-0.176f, rowY, -1.1f};
            Vector const zero = {0.0f, 0.0f, 0.0f};
            m_SmallIcons[index] = CreateStaticControl(name, g_BlackBoxMesh, &position, nullptr, &smallObject, 0,
                                                    0, 0, 1, 0, 1, 1, 0x6e, 0, 0, &zero);
            // Not pickable.
            m_SmallIcons[index]->m_Flags = (unsigned char)(m_SmallIcons[index]->m_Flags & ~WIN3D_PICKABLE);
        }
        sprintf(name, "RepairTextArea%d", index);
        {
            Vector const position = {0.02f, rowY, 0.0f};
            Vector const half = {0.171f, 0.014f, 0.0f};
            m_TextAreas[index] = CreateWireButtonControl(name, g_SelectSound, &position, &half, 0, 0, 0, 0,
                                                       0);
        }
        sprintf(name, "RepairItemName%d", index);
        {
            Vector const position = {-0.01f, rowY, 0.0f};
            m_ItemNames[index] = CreateTextControl(name, "ItemName", &position, nullptr, 0.27f, 0.03f,
                                                 1.2f, IDS_NEURAL_NET, 0, 0, 0);
        }
        sprintf(name, "RepairItemPrice%d", index);
        {
            Vector const position = {0.136f, rowY, 0.0f};
            m_ItemPrices[index] = CreateTextControl(name, "ItemName", &position, nullptr, 0.105f, 0.03f,
                                                  1.2f, IDS_CHANGE_VIEW, 2, 0, 0);
        }
        sprintf(name, "RepairItemDamage%d", index);
        {
            Vector const position = {-0.176f, damageY, 0.001f};
            Vector const half = {0.014f, 0.002f, 0.0f};
            m_ItemDamages[index] = CreateCargoBarControl(name, "", &position, nullptr, &half, 1, IDS_TIP_ITEM_HEALTH,
                                                       g_NNPaletteGreen,
                                                       g_NNPaletteGreen);
            m_ItemDamages[index]->SetProperty(WIN_PROP_RENDER_FLAGS, RENDER_ARG_NO_WIRE_RENDER, 0);
        }
    }

    {
        Vector const position = {0.19f, 0.14f, -1.0f};
        m_Scroll = CreateUIScroll("RepairScroll", &position, 0.018f, 0.23f, 0, 5, 9, 0);
    }
    {
        Vector const position = {0.01f, 0.233f, 0.0f};
        CreateTextControl("RepairList", "PageHeader", &position, nullptr, 0.483f, 0.03f, 1.7f, IDS_DAMAGED_ITEMS,
                          1, 0, 0);
    }
    {
        Vector const position = {-0.215f, -0.13f, 0.0f};
        Vector const half = {0.02f, 0.02f, 0.0f};
        m_ToggleChecks = CreateButtonControl("RepairToggleChecks", g_CheckToggleMesh, nullptr,
                                           g_SelectSound, nullptr, &position, nullptr, &half, 0, 0, 0,
                                           0, IDS_TIP_TOGGLE_ALL_REPAIR_SELECTIONS, 0, 0);
    }
    {
        Vector const position = {0.005f, 0.192f, 0.0f};
        m_PlayerCash = CreateTextControl("RepairPlayerCash", "Normal", &position, nullptr, 0.488f, 0.03f,
                                       1.4f, 0, 1, 0, 0);
    }
    {
        Vector const position = {-0.067f, -0.13f, 0.0f};
        CreateTextControl("RepairTotalCostText", "Normal", &position, nullptr, 0.15f, 0.03f, 1.2f,
                          IDS_TOTAL_COST, 0, 0, 0);
    }
    {
        Vector const position = {0.12f, -0.13f, 0.0f};
        m_TotalCost = CreateTextControl("RepairTotalCost", "Normal", &position, nullptr, 0.15f, 0.03f,
                                      1.2f, 0, 2, 0, 0);
    }
    {
        Vector const position = {0.005f, -0.195f, 0.0f};
        m_NotEnoughCash = CreateTextControl("RepairNotEnoughCash", "Normal", &position, nullptr, 0.488f,
                                          0.03f, 1.2f, IDS_ERR_NO_CREDITS_TO_REPAIR, 1, 0, 0);
        m_NotEnoughCash->Hide();
    }

    ShowPlayerCash();
    PushCancelHandler(0); // FUN_00576360
    return CWin3D::Create(newParent, data);      // FUN_004b5060
}

intptr_t CNNRepair::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_004b3530 (RET 0xc): byte table 0x004b397c over Msg - 0x26. Every path returns 0.
    switch (msg)
    {
    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
    {
        int row = 0;
        for (; row < 9; ++row)
        {
            if (a == PointerArg(m_CheckBoxFrames[row]) || a == PointerArg(m_IconFrames[row]) ||
                a == PointerArg(m_TextAreas[row]) || a == PointerArg(m_CheckBoxes[row]))
                break;
        }
        if (row == 9)
            return 0;
        if (msg == WIN_NOTIFY_HIGHLIGHT)
            m_Hovered = row;
        else if (m_Hovered == row)
            m_Hovered = -1;
        // The row's other controls get the same message.
        if (a != PointerArg(m_CheckBoxFrames[row]))
            m_CheckBoxFrames[row]->SetProperty(msg, 0, 0);
        if (a != PointerArg(m_CheckBoxes[row]))
            m_CheckBoxes[row]->SetProperty(msg, 0, 0);
        if (a != PointerArg(m_IconFrames[row]))
            m_IconFrames[row]->SetProperty(msg, 0, 0);
        if (a != PointerArg(m_TextAreas[row]))
            m_TextAreas[row]->SetProperty(msg, 0, 0);
        return 0;
    }
    case WIN_PROP_CLOSE_FROM_OUTSIDE:
    {
        // Closed from outside: no NavBar.
        m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        Win3DReparent(this, nullptr); // FUN_0059dd00
        Win3DDeleteTree(this);
        return 0;
    }
    case WIN_NOTIFY_TOGGLED:
    {
        // A check box changed; B == 0 checks its item. Every row is tested (no break); an item
        // index past the list is ignored (unsigned compare).
        for (int row = 0; row < 9; ++row)
        {
            if (a != PointerArg(m_CheckBoxes[row]))
                continue;
            unsigned const index = (unsigned)(m_ScrollOffset + row);
            if (index < m_Items.size())
                m_Items[index].selected = (b == 0) ? 1 : 0;
        }
        ShowTotalCost();
        return 0;
    }
    case WIN_NOTIFY_SCROLL_VALUE:
    {
        if (a != PointerArg(m_Scroll))
            return 0;
        m_ScrollOffset = (int)b;
        RefreshRows();
        return 0;
    }
    case WIN_PROP_PLACE_AT_OFFSET:
    {
        float const* const target = reinterpret_cast<float const*>(a);
        SetOffset(target[0], target[1], target[2]);
        SetPosition(&m_Position);
        PlayOrRewindUISoundSlot(UI_SOUND_WINDOW_OPEN); // FUN_005645c0
        return 0;
    }
    case WIN_NOTIFY_CLICK:
    {
        // An icon frame or a text area toggles its row's check box: property 0x30 flips on its
        // argument, so writing the state read back is the toggle.
        for (int row = 0; row < 9; ++row)
        {
            if (a != PointerArg(m_IconFrames[row]) && a != PointerArg(m_TextAreas[row]))
                continue;
            int state = 0;
            m_CheckBoxes[row]->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, PointerArg(&state), 0);
            m_CheckBoxes[row]->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, (uintptr_t)state, 0);
            SetProperty(WIN_NOTIFY_TOGGLED, PointerArg(m_CheckBoxes[row]), (state != 0) ? 0u : 1u);
            return 0;
        }
        if (a == PointerArg(m_OkButton))
        {
            DoRepair(); // FUN_004b40d0
            NNVoiceEnqueue(NN_VOICE_REPAIR_COMPLETE_ID, 0); // FUN_00489e80
            return 0;
        }
        if (a == PointerArg(m_CancelButton))
        {
            m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
            Win3DReparent(this, nullptr); // FUN_0059dd00
            NavBarCloseService(false);    // FUN_004424f0(0)
            Win3DDeleteTree(this);
            return 0;
        }
        if (a != PointerArg(m_ToggleChecks))
            return 0;

        for (size_t index = 0; index < m_Items.size(); ++index)
            m_Items[index].selected = (m_Items[index].selected == 0) ? 1 : 0;
        RefreshRows();
        ShowTotalCost();
        return 0;
    }
    default:
        return 0;
    }
}

void CNNRepair::PopulateList()
{
    // FUN_004b39b0.
    m_Items.clear();

    // The base's repair scale (BaseData +0x0c). The FPU keeps the product at extended
    // precision; the port's double product truncates the same way for every realistic
    // hit-point and scale value.
    float const repairScale = GetClientCurrentLocationBaseData()->m_ShipRepairCost;
    float const health = GetPlayerHealthScaleRetail();
    Archetype::CShipArchetype const* ship = nullptr;
    int hullCost = 0;
    unsigned const shipArchID = GetPlayerShipArchetypeIDRetail();
    if (shipArchID != 0)
    {
        ship = Archetype::GetShip(shipArchID);
        if (ship != nullptr)
            hullCost = (int)((1.0 - (double)health) *
                                        (double)ship->m_HitPts *
                                        (double)repairScale);
    }

    // A damaged hull is listed with at least 1 (a negative cost is dropped); an undamaged one
    // only for a positive cost.
    bool addHull = false;
    if (health != 1.0f)
    {
        if (hullCost == 0)
        {
            hullCost = 1;
            addHull = true;
        }
        else
        {
            addHull = hullCost > 0;
        }
    }
    else
    {
        addHull = hullCost > 0;
    }
    if (addHull)
    {
        RepairItem item;
        memset(&item, 0, sizeof(item));
        item.kind = REPAIR_ITEM_HULL;
        item.id = 0;
        item.nameIDs = 0x428;
        item.cost = hullCost;
        item.healthPercent = (int)((double)health * 100.0);
        item.iconMesh = nullptr;
        item.iconMaterial = nullptr;
        item.selected = 1;
        m_Items.push_back(item); // FUN_004b49a0(end, &Item)
    }

    // Every collision group whose health is not exactly 1.0, cost at least 1. A group the ship
    // archetype does not have is left out (retail reads it through null).
    std::list<CollisionGroupDesc> const& groups = GetPlayerCollisionGroupListRetail();
    for (std::list<CollisionGroupDesc>::const_iterator it = groups.begin(); it != groups.end(); ++it)
    {
        CollisionGroupDesc const& desc = *it;
        // The bits of the health are compared with those of 1.0f (0x004b3ab8), not the value.
        if (BitCast<uint32_t>(desc.health) == 0x3f800000)
            continue;
        int nameIDs = 0x429;
        int cost = 0;
        if (ship != nullptr)
        {
            Archetype::CollisionGroup const* const group = ship->GetGroupByID(desc.id);
            // Retail (004b3ad9 `call [005c6220h]`, then `mov eax,[edi+0Ch]`) reads the group
            // through null when the ship archetype has no group with this id; the port leaves the
            // entry out of the list, as GFShipApplyCollisionDamage leaves such a group out.
            if (group == nullptr)
                continue;
            nameIDs = (int)HUDCollisionGroupTypeIDs(group->type); // FUN_0045a7c0
            cost = (int)((1.0 - (double)desc.health) *
                                    (double)group->hitPts *
                                    (double)repairScale);
        }
        if (cost == 0)
            cost = 1;

        RepairItem item;
        memset(&item, 0, sizeof(item));
        item.kind = REPAIR_ITEM_COLLISION_GROUP;
        item.id = desc.id;
        item.nameIDs = nameIDs;
        item.cost = cost;
        item.healthPercent = (int)((double)desc.health * 100.0);
        item.iconMesh = nullptr;
        item.iconMaterial = nullptr;
        item.selected = 1;
        m_Items.push_back(item); // FUN_004b49a0(end, &Item)
    }

    // A copy of the player's equipment, priced at the market of the base the player is in.
    EquipDescList const equipment(GetPlayerEquipDescListRetail());
    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    for (std::list<EquipDesc>::const_iterator it = equipment.m_Items.begin(); it != equipment.m_Items.end();
         ++it)
    {
        EquipDesc const& desc = *it;

        // Items of hp class 1 are never repaired.
        Archetype::CEquipmentArchetype const* weapon = nullptr;
        Archetype::CEquipmentArchetype const* shield = nullptr;
        if (ShipViewEquipmentHPClass(desc.m_ArchID, &weapon, &shield) == 1) // FUN_005835f0
            continue;

        // 30% (DAT_005d51b4) of the market price, scaled by the damage and the count. Both
        // prices go back to the FPU as unsigned qwords; the cost is stored as float.
        unsigned const goodID = Arch2Good(desc.m_ArchID);
        int const price1 = (int)ClientMarketGetPrice(market, goodID); // FUN_00438060
        int const price2 = (int)(
            (double)(uint32_t)price1 * (double)0.3f);
        float const costF = (float)(
            (double)(uint32_t)price2 *
            (1.0 - (double)desc.m_Health) * (double)desc.m_Count);

        // An unknown archetype, one without a name or an undamaged item is skipped.
        Archetype::CEquipmentArchetype const* const arch = Archetype::GetEquipment(desc.m_ArchID);
        if (arch == nullptr)
            continue;
        int const idsName = arch->m_IDsName;
        if (idsName == 0)
            continue;
        if (desc.m_Health == 1.0f)
            continue;

        // The icon: the good's item icon; else its shop model with the companion's first
        // material; without a good the archetype's model with that material.
        char const* mesh = nullptr;
        char const* material = nullptr;
        CGoodInfo const* const good = GoodList::FindByID(goodID);
        if (good != nullptr)
        {
            mesh = good->m_ItemIcon.m_Value; // +0x78
            if (mesh == nullptr)
            {
                mesh = good->m_ShopArchetype.m_Value; // +0x74
                material = FirstMaterialPath(arch);
            }
        }
        else
        {
            mesh = arch->m_DAArchetype.m_Value; // +0x0c
            material = FirstMaterialPath(arch);
        }

        int cost = (int)costF;
        if (cost == 0)
            cost = 1;
        RepairItem item;
        memset(&item, 0, sizeof(item));
        item.kind = REPAIR_ITEM_EQUIPMENT;
        item.id = desc.m_ID;
        item.nameIDs = idsName;
        item.cost = cost;
        item.healthPercent = (int)((double)desc.m_Health * 100.0);
        item.iconMesh = mesh;
        item.iconMaterial = material;
        item.selected = 1;
        m_Items.insert(m_Items.end(), 1, item); // FUN_004b4ba0(end, 1, &Item)
    }

    // -1 for an empty list, as in retail.
    m_Scroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)((int)m_Items.size() - 1));
}

void CNNRepair::RefreshRows()
{
    // FUN_004b3dd0.
    wchar_t buffer[0x100];
    int row = 0;
    for (int index = m_ScrollOffset; (unsigned)index < m_Items.size(); ++index)
    {
        RepairItem const& item = m_Items[(unsigned)index];

        m_ItemNames[row]->Enable();
        m_ItemPrices[row]->Enable();
        m_CheckBoxes[row]->Enable();
        m_CheckBoxFrames[row]->Enable();
        m_IconFrames[row]->Enable();
        m_SmallIcons[row]->Show();
        m_TextAreas[row]->Enable();
        m_ItemDamages[row]->Show();

        m_ItemNames[row]->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)item.nameIDs, 0);
        swprintf(buffer, 0x100, g_CountFormat, item.cost);
        m_ItemPrices[row]->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(buffer), 0);
        m_CheckBoxes[row]->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, item.selected, 0);

        if (item.iconMesh == nullptr)
            m_SmallIcons[row]->SetProperty(WIN_PROP_MESH, PointerArg(g_BlackBoxMesh), 0);
        else
            m_SmallIcons[row]->SetProperty(WIN_PROP_MESH, PointerArg(item.iconMesh), PointerArg(item.iconMaterial));

        int const percent = item.healthPercent;
        m_ItemDamages[row]->SetProperty(BAR_PROP_FILL, 100, (uintptr_t)percent);
        unsigned colour = 0;
        if (percent >= 0x46)
            colour = 0xff30c24b; // bytes 4b c2 30 ff
        else if (percent >= 0x1e)
            colour = 0xff26eaf5; // bytes f5 ea 26 ff
        else
            colour = 0xff2626ff; // bytes ff 26 26 ff
        m_ItemDamages[row]->SetProperty(BAR_PROP_COLOUR, colour, 0);

        ++row;
        if (row >= 9)
            return;
    }

    // The rows past the list.
    for (; row < 9; ++row)
    {
        m_ItemNames[row]->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
        m_ItemNames[row]->Disable();
        m_ItemPrices[row]->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
        m_ItemPrices[row]->Disable();
        m_CheckBoxes[row]->Disable();
        m_CheckBoxFrames[row]->Disable();
        m_IconFrames[row]->Disable();
        m_TextAreas[row]->Disable();
        m_ItemDamages[row]->Hide();
        m_CheckBoxes[row]->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, 0, 0);
        m_SmallIcons[row]->Hide();
    }
}

void CNNRepair::DoRepair()
{
    // FUN_004b40d0. Signed compare.
    int const total = SelectedTotal();
    if ((int)GetPlayerCreditsRetail() < total)
        return;

    ReqPlayerSpendCashRetail(total); // FUN_004c4d50
    std::list<CollisionGroupDesc> groups(GetPlayerCollisionGroupListRetail());
    EquipDescList equipment(GetPlayerEquipDescListRetail());

    // The hull goes through the server at once; every group / item of the item's id is set to
    // 1.0 in the copies (no break).
    bool groupsChanged = false;
    bool equipmentChanged = false;
    for (size_t index = 0; index < m_Items.size(); ++index)
    {
        RepairItem const& item = m_Items[index];
        if (item.selected == 0)
            continue;
        switch (item.kind)
        {
        case REPAIR_ITEM_HULL:
            ReqPlayerHullStatusRetail(1.0f); // FUN_004c4f50
            break;
        case REPAIR_ITEM_COLLISION_GROUP:
            for (std::list<CollisionGroupDesc>::iterator it = groups.begin(); it != groups.end(); ++it)
            {
                if (it->id == item.id)
                {
                    it->health = 1.0f;
                    groupsChanged = true;
                }
            }
            break;
        case REPAIR_ITEM_EQUIPMENT:
            for (std::list<EquipDesc>::iterator it = equipment.m_Items.begin();
                 it != equipment.m_Items.end(); ++it)
            {
                if (it->m_ID == item.id)
                {
                    it->SetStatus(1.0f);
                    equipmentChanged = true;
                }
            }
            break;
        default:
            break;
        }
    }

    if (groupsChanged)
        ReqPlayerCollisionGroupsRetail(&groups); // FUN_004c3f10
    if (equipmentChanged)
        ReqPlayerEquipmentRetail(&equipment);    // FUN_004c4040
    ShowPlayerCash();
}

void CNNRepair::Draw()
{
    // FUN_004b43b0.
    if (HUDIsMousePickBlocked()) // FUN_0045a740
        return;

    // With something checked, "not enough cash" shows exactly when the total is over the
    // credits (signed), and the OK button and caption when it is not.
    int const total = SelectedTotal();
    if (total == 0)
    {
        m_NotEnoughCash->Hide();
        m_OkButton->Hide();
        m_RepairText->Hide();
    }
    else
    {
        bool const over = total > (int)GetPlayerCreditsRetail();
        m_NotEnoughCash->SetProperty(WIN_PROP_HIDE, over ? 0u : 1u, 0);
        m_OkButton->SetProperty(WIN_PROP_HIDE, over ? 1u : 0u, 0);
        m_RepairText->SetProperty(WIN_PROP_HIDE, over ? 1u : 0u, 0);
    }

    // The hovered row's frames draw at 0x65.
    for (CWin3D* child = childHead; child != nullptr; child = child->nextSibling)
    {
        child->m_DrawLayer = 0x64;
        if (m_Hovered < 0)
            continue;
        CWinControl* const control = child->AsWinControl(); // slot 2
        if (control == m_CheckBoxFrames[m_Hovered] || control == m_IconFrames[m_Hovered] ||
            control == m_TextAreas[m_Hovered])
            child->m_DrawLayer = 0x65;
    }

    WireControlsJoinColumn(m_IconFrames, 9);     // FUN_005a4b50
    WireControlsJoinColumn(m_TextAreas, 9);
    WireControlsJoinColumn(m_CheckBoxFrames, 9);
    CWinControl::Draw(); // FUN_005a0760 (tail jump)
}

bool CNNRepair::PlayerNeedsRepair()
{
    // FUN_004b4510.
    if (GetPlayerHealthScaleRetail() != 1.0f)
        return true;

    std::list<CollisionGroupDesc> const& groups = GetPlayerCollisionGroupListRetail();
    for (std::list<CollisionGroupDesc>::const_iterator it = groups.begin(); it != groups.end(); ++it)
    {
        // The bits of the health are compared with those of 1.0f (0x004b4564), not the value.
        if (BitCast<uint32_t>(it->health) != 0x3f800000)
            return true;
    }

    // In a copy of the equipment, a damaged item of any hp class but 1.
    EquipDescList const equipment(GetPlayerEquipDescListRetail());
    for (std::list<EquipDesc>::const_iterator it = equipment.m_Items.begin(); it != equipment.m_Items.end();
         ++it)
    {
        if (it->m_Health == 1.0f)
            continue;
        Archetype::CEquipmentArchetype const* weapon = nullptr;
        Archetype::CEquipmentArchetype const* shield = nullptr;
        if (ShipViewEquipmentHPClass(it->m_ArchID, &weapon, &shield) != 1) // FUN_005835f0
            return true;
    }
    return false;
}

void CNNRepair::Update()
{
    // LAB_004b4670. Out of the base the window takes itself apart (no NavBar; retail tests
    // `this` first).
    if (GetClientLocationCurrentBase() == 0)
    {
        Win3DDeleteTree(this);
        return;
    }

    // Rebuild only when the equipment / collision revisions or the hull health changed.
    CWin3D::Update(); // FUN_005a17b0
    if (m_EquipRevision == GetPlayerEquipRevisionRetail() &&
        m_CollisionRevision == GetPlayerCollisionRevisionRetail() &&
        GetPlayerHealthScaleRetail() == m_HealthScale)
        return;

    m_EquipRevision = GetPlayerEquipRevisionRetail();
    m_CollisionRevision = GetPlayerCollisionRevisionRetail();
    m_HealthScale = GetPlayerHealthScaleRetail();
    PopulateList();
    RefreshRows();
    ShowTotalCost();
    ShowPlayerCash();
}

bool CNNRepair::OnEvent(unsigned msgID)
{
    // LAB_004b47c0 (RET 4), on the +0x32c face: USER_STACKABLE_CANCEL (0x10) closes the window like the
    // cancel button. (Retail tests the adjusted `this` for null.)
    if (msgID != USER_STACKABLE_CANCEL)
        return false;
    m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    Win3DReparent(this, nullptr); // FUN_0059dd00
    NavBarCloseService(false);    // FUN_004424f0(0)
    Win3DDeleteTree(this);
    return true;
}
