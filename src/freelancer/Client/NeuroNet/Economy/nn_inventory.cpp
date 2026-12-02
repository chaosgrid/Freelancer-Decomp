// The inventory window: Create, update, the item rows and filters, the info card text, equipping
// and jettisoning. See nn_inventory.h, which holds the class, its vftable and layout.
//
// Retail: freelancer.exe, class NN_Inventory.

#include "NeuroNet/Economy/nn_inventory.h"

#include "Interface/cargo_bar_control.h"      // ToolTipHoverInit / SetCaption
#include "NeuroNet/Economy/client_base_market.h"     // GetClientLocationBaseMarket (FUN_0043a510), ClientMarketGetPrice
#include "NeuroNet/Economy/commodity_by_base.h"      // AppendCommodityTradeReport (FUN_004704d0)
#include "Core/player_state.h" // GetPlayerShipArchetypeIDRetail (FUN_004c3e10),
                                    // GetPlayerEquipDescListRetail (FUN_004c4060),
                                    // GetPlayerBaseIDRetail (DAT_00673358)
#include "NeuroNet/Economy/dealer_equip_stats.h"     // BuildDealerEquipmentStatText (FUN_00484090)
#include "Core/game_options.h"           // GetGameOption (FUN_005792b0)
#include "GameFlow/gf_object_ship.h"         // GFObjectShip (FUN_00446be0), SetEquipment / RebuildModel
#include "Core/globals.h"                // GetClientFrameTimeCapped (FUN_0042d680)
#include "Interface/event_handler.h"   // HUDPostCommand (FUN_005763b0)
#include "Space/HUD/hud_weapon_groups.h"      // g_WeaponGroups (DAT_00674c0c)
#include "Common/Fonts/ids_rdl.h"                // LoadIDsIntoRdl (FUN_0057da40), AppendTextMaybeXMLRdl
                                    // (FUN_0057e2c0), RdlAppendNode
#include "Common/Fonts/ids_strings.h"            // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Network/login_mgr.h"              // g_Server (DAT_0067ecd0)
#include "Interface/ui_sounds.h"           // PlayOrRewindUISoundSlot (FUN_005645c0)
#include "GameFlow/location_controller.h"     // GetClientLocationCurrentBase (DAT_0066873c)
#include "Common/misc_util.h"              // FormatGroupedNumber (FUN_004779a0)
#include "GameFlow/nav_bar.h"                // NavBarRefreshRepairTab (FUN_004427e0), NavBarShowDealerTab (FUN_00442850)
#include "NeuroNet/Economy/nn_dealer.h"
#include "NeuroNet/nn_main_button.h"         // NN_MainButton::FreeScaledBackground (FUN_0045dc60)
#include "NeuroNet/nn_messaging.h"           // NNVoiceEnqueue (FUN_00489e80)
#include "NeuroNet/nn_modal.h"              // NNMainButtonSetPanelOrigin (FUN_0045a780),
                                    // NNMainButtonOnModalOpen (FUN_0045a460)
#include "NeuroNet/Controls/nn_text_scratch.h"        // DAT_0066dc60 / DAT_0066fc60 / DAT_006119f8
#include "NeuroNet/Controls/nn_ui_pulse.h"            // g_HUDChromeColorRGBA (DAT_00679bb4), DAT_00679bac
#include "Space/player_behavior.h"        // GetPlayerObjRW (FUN_0054baf0)
#include "Space/player_spawn.h"           // GetPlayerConnectionID (DAT_00673344)
#include "Interface/tooltip_hover.h"          // ToolTipHoverInfo, NNToolTipFeedHover (FUN_004be370)
#include "Interface/rich_text_win.h"
#include "Interface/ship_view_control.h"
#include "Space/Environment/star_sphere.h"            // Win3DBindModelview (FUN_00422690)
#include "Interface/UIPage/ui_scroll.h"
#include "Interface/win3d.h"
#include "Interface/win3d_immediate.h"        // Win3DBegin / Win3DVertex3f / Win3DEnd / ... (OpenGL.cpp)
#include "Interface/win_factory.h"
#include "Interface/wire_controls.h"          // WireControlsJoinColumn (FUN_005a4b50)
#include "NeuroNet/Chat/chat_init.h"        // ChatTextStyle
#include "NeuroNet/Controls/nn_button_control.h"
#include "NeuroNet/Controls/nn_static_control.h"
#include "NeuroNet/Controls/nn_text_control.h"

#include "DALib.h"
#include "render/IRenderPipeline.h"
#include "render/rendcomp.h"

#include "common_archetype.h"
#include "common_goods.h"
#include "common_id.h"              // CreateID
#include "common_iface.h"           // IObjRW / IObjAffect
#include "server_pub.h"          // IServer
#include "common_text.h"            // RenderDisplayList, StyleNode
#include "common_ini.h"             // StringAlloc
#include "common_misc.h"            // SUBOBJ_ID_NONE
#include "string_ids.h"

#include <windows.h>

#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include <vector>

// Retail WINFACTORY<NN_Inventory> "NN_Inventory" (static init FUN_00485670, vftable 0x005d1d20,
// Create FUN_004856e0).
CWinfactory<CNNInventory> g_NNInventoryFactory("NN_Inventory");

// DAT_00671ce4 -- the filter mode the player's own inventory last showed. SetMode (FUN_0047f240)
// writes it when the window is neither a dealer nor docked next to one; BindControls
// (0x0047b9f6) reopens the list in it.
int g_NNInventoryLastMode = 0;

// ---------------------------------------------------------------------------------------------
// InventoryShipModel (+0x330)
// ---------------------------------------------------------------------------------------------

InventoryShipModel::InventoryShipModel()
    : m_ShipView(nullptr)
    , m_NameText(nullptr)
    , m_DamageBar(nullptr)
    , m_Frame(nullptr)
    , m_Toggle(nullptr)
    , m_ShipArchID(0)
    , m_Loadout()
    , m_DPConnect(0)
{
    // FUN_004c6140. Retail leaves +0x10 and +0x14 unwritten; the port zeroes them with the rest.
    m_InfoText = nullptr;

    // FUN_004c6250 inlined; the list is still empty and the view null.
    Clear();
}

InventoryShipModel::~InventoryShipModel()
{
    // FUN_004c6200; the EquipDescList member's own destructor frees the list.
}

void InventoryShipModel::Clear()
{
    // FUN_004c6250.
    m_Loadout.m_Items.clear();
    m_DPConnect = 0;
    if (m_ShipView != nullptr)
    {
        m_ShipView->SelectGood(0, false);
        m_ShipView->SelectInstance(-1, false, 0);
    }
}

void InventoryShipModel::LoadShip(EquipDescList const* source, unsigned char newDPConnect)
{
    // FUN_004c62b0 (RET 8).
    if (m_ShipView != nullptr)
        m_ShipView->Reset(); // FUN_00583b90
    if (m_ShipArchID == 0)
        return;
    Archetype::CShipArchetype* const shipArch = Archetype::GetShip(m_ShipArchID);
    if (shipArch == nullptr)
        return;

    // FUN_004c6250's body, inlined in retail.
    Clear();

    m_DPConnect = newDPConnect;
    if (m_ShipView != nullptr)
    {
        m_ShipView->LoadShip(&shipArch->m_Nickname, true, newDPConnect != 0); // FUN_00585a90
        m_ShipView->LoadEquipment(source);                          // FUN_005850f0
    }

    SortFrom(source);

    for (std::list<EquipDesc>::iterator it = m_Loadout.m_Items.begin(); it != m_Loadout.m_Items.end(); ++it)
    {
        EquipDesc& item = *it;
        if (GoodList::FindByArchetype(item.m_ArchID) != nullptr)
            item.SetOwner((int)reinterpret_cast<intptr_t>(this));
    }

    if (m_NameText != nullptr)
        m_NameText->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)shipArch->m_IDsName, 0);

    // The x87 product of two floats is exact in double, as it is in extended precision.
    if (m_DamageBar == nullptr)
        return;

    int const health = (int)((double)GetPlayerHealthScaleRetail() *
                                        100.0); // FUN_004c4f70, DAT_005ca230
    m_DamageBar->SetProperty(BAR_PROP_FILL, 100, (uintptr_t)health);
    m_DamageBar->SetProperty(WIN_PROP_TOOL_TIP, 0x408, 0);
}

void InventoryShipModel::GetCargoCapacityAndUsed(float* outCapacity, float* outUsed) const
{
    // FUN_004c63e0 (RET 8). The ship lookup is not null-tested.
    *outCapacity = 0.0f;
    *outUsed = 0.0f;
    if (m_ShipArchID == 0)
        return;
    *outCapacity = Archetype::GetShip(m_ShipArchID)->m_HoldSize;
    *outUsed = m_Loadout.GetCargoSpaceOccupied();
}

bool InventoryShipModel::RemoveItem(EquipDesc const* desc, int count)
{
    // FUN_004c6430 (RET 8). Count 0 takes Desc's own count (read before the search).
    unsigned take = (unsigned)count;
    if (take == 0)
        take = (unsigned)desc->m_Count;

    std::list<EquipDesc>::iterator found = m_Loadout.m_Items.begin();
    for (; found != m_Loadout.m_Items.end(); ++found)
    {
        if (&*found == desc)
            break;
    }
    if (found == m_Loadout.m_Items.end())
        return false;

    // Unsigned compare.
    EquipDesc& item = *found;
    unsigned const have = (unsigned)item.m_Count;
    if (take >= have)
        m_Loadout.m_Items.erase(found);
    else
        item.SetCount((int)(have - take));

    if (m_ShipView != nullptr)
        m_ShipView->LoadEquipment(&m_Loadout);
    return true;
}

bool InventoryShipModel::AddItem(EquipDesc* desc, int count, bool playSound)
{
    // FUN_004c64b0 (RET 0xc). Desc's count is swapped for Count while the copy is added.
    if (desc == nullptr)
        return false;
    int add = count;
    if (add == 0)
        add = desc->m_Count;
    int const saved = desc->m_Count;
    desc->SetCount(add);
    desc->SetEquipped(false);
    m_Loadout.AddEquipmentItem(*desc, ArchIsCombinable(desc->m_ArchID));
    if (playSound)
        PlayOrRewindUISoundSlot(UI_SOUND_LOAD_CARGO); // FUN_005645c0
    desc->SetCount(saved);
    return true;
}

bool InventoryShipModel::MountItem(EquipDesc* desc, CacheString const* hardpoint, int count,
                                    bool playSound)
{
    // FUN_004c6530 (RET 0x10).
    if (desc == nullptr || m_ShipView == nullptr)
        return false;

    // Hold check: the volume is taken for at least one unit; both sides are truncated and
    // compared unsigned.
    bool noRoom = false;
    int mount = count;
    if (mount == 0)
        mount = desc->m_Count;
    float volume = 0.0f;
    if (desc->m_ArchID != 0)
    {
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc->m_ArchID);
        if (arch != nullptr)
            volume = arch->m_Volume;
    }
    int const units = mount < 1 ? 1 : mount;
    unsigned const need =
        (unsigned)(int)((double)units * volume);
    float capacity = 0.0f;
    double used = 0.0;
    if (m_ShipArchID != 0)
    {
        capacity = Archetype::GetShip(m_ShipArchID)->m_HoldSize; // not null-tested
        used = m_Loadout.GetCargoSpaceOccupied();
    }
    unsigned const free = (unsigned)(int)(capacity - used);
    if (need > free)
        noRoom = true;

    int const saved = desc->m_Count;
    desc->SetCount(mount);

    if (desc->IsInternal() && hardpoint->m_Value == EquipDesc::CARGO_BAY_HP_NAME.m_Value)
    {
        // Cargo into the cargo bay.
        if (noRoom)
        {
            desc->SetCount(saved);
            if (playSound)
            {
                // "insufficient_cargo_space" voice line (DAT_0067339c).
                NNVoiceEnqueue(g_NNInsufficientCargoSpaceID, 0);
            }
            return false;
        }
        desc->SetEquipped(false);
        m_Loadout.AddEquipmentItem(*desc, ArchIsCombinable(desc->m_ArchID));
        if (playSound)
            PlayOrRewindUISoundSlot(UI_SOUND_LOAD_CARGO);
    }
    else
    {
        CHardpointSummary summary;
        summary.AnalyzeInstance(m_ShipView->m_Instance);

        if (hardpoint->m_Value == EquipDesc::CARGO_BAY_HP_NAME.m_Value)
        {
            // Equipment into the cargo bay.
            if (noRoom)
            {
                desc->SetCount(saved);
                if (playSound)
                {
                    NNVoiceEnqueue(g_NNInsufficientCargoSpaceID, 0);
                }
                return false;
            }
            desc->MakeInternal();
            desc->SetEquipped(false);
        }
        else
        {
            // Onto a hardpoint; a missing hardpoint also plays the cargo-space line.
            if (summary.FindName(hardpoint->m_Value) == -1)
            {
                desc->SetCount(saved);
                if (playSound)
                {
                    NNVoiceEnqueue(g_NNInsufficientCargoSpaceID, 0);
                }
                return false;
            }
            desc->SetHardpoint(*hardpoint);
            if (hardpoint->m_Value != EquipDesc::CARGO_BAY_HP_NAME.m_Value)
                desc->SetEquipped(true);
        }

        m_Loadout.AddEquipmentItem(*desc, ArchIsCombinable(desc->m_ArchID));
        if (playSound)
        {
            if (desc->IsInternal())
                PlayOrRewindUISoundSlot(UI_SOUND_LOAD_CARGO);
            else
                PlayMountSound(desc->m_ArchID); // the same switch, inlined in retail
        }
    }

    m_ShipView->LoadEquipment(&m_Loadout);
    desc->SetCount(saved);
    return true;
}

void InventoryShipModel::PlayMountSound(unsigned archID)
{
    // FUN_004c6860; retail switches through the byte table 0x004c68e8.
    Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(archID);
    if (arch == nullptr)
        return;
    switch (arch->GetClassType())
    {
    case Archetype::A_CLASS_EQUIPMENT:       // 6
    case Archetype::A_CLASS_COMMODITY:       // 0xa
    case Archetype::A_CLASS_SCANNER:         // 0x14
    case Archetype::A_CLASS_LIGHT:           // 0x15
    case Archetype::A_CLASS_TRACTOR:         // 0x16
    case Archetype::A_CLASS_REPAIR_DROID:     // 0x19
    case Archetype::A_CLASS_CLOAKING_DEVICE:  // 0x1c
        PlayOrRewindUISoundSlot(UI_SOUND_EQUIP_MOUNT05);
        break;
    case Archetype::A_CLASS_POWER:           // 0xb
    case Archetype::A_CLASS_SHIELD:          // 0xd
    case Archetype::A_CLASS_SHIELD_GENERATOR: // 0xe
        PlayOrRewindUISoundSlot(UI_SOUND_EQUIP_MOUNT04);
        break;
    case Archetype::A_CLASS_ENGINE:          // 0xc
    case Archetype::A_CLASS_THRUSTER:        // 0xf
        PlayOrRewindUISoundSlot(UI_SOUND_EQUIP_MOUNT02);
        break;
    case Archetype::A_CLASS_GUN:                   // 0x11
    case Archetype::A_CLASS_COUNTER_MEASURE_DROPPER: // 0x13
    case Archetype::A_CLASS_COUNTER_MEASURE:        // 0x21
        PlayOrRewindUISoundSlot(UI_SOUND_EQUIP_MOUNT01);
        break;
    case Archetype::A_CLASS_MINE_DROPPER:     // 0x12
    case Archetype::A_CLASS_PROJECTILE:      // 0x1e
    case Archetype::A_CLASS_MUNITION:        // 0x1f
    case Archetype::A_CLASS_MINE:            // 0x20
        PlayOrRewindUISoundSlot(UI_SOUND_EQUIP_MOUNT03);
        break;
    default:
        break;
    }
}

void InventoryShipModel::SetItemHardpoint(EquipDesc* desc, char const* hardpoint)
{
    // FUN_004c6910 (RET 8).
    if (desc == nullptr || m_ShipView == nullptr)
        return;
    if (_stricmp(desc->m_Hardpoint, hardpoint) == 0) // DACOM stricmp
        return;
    CacheString newHardpoint;
    newHardpoint.m_Value = StringAlloc(hardpoint, false);
    desc->SetHardpoint(newHardpoint);
    // Retail compares the caller's pointer, not the allocated one.
    if (hardpoint != EquipDesc::CARGO_BAY_HP_NAME.m_Value)
        desc->SetEquipped(true);
    m_ShipView->LoadEquipment(&m_Loadout);
    if (desc->IsInternal())
    {
        PlayOrRewindUISoundSlot(UI_SOUND_LOAD_CARGO);
        return;
    }
    PlayMountSound(desc->m_ArchID); // the same switch, inlined in retail
}

bool InventoryShipModel::ShowItem(EquipDesc const* item, bool flag, int mode)
{
    // FUN_004c6a50 (RET 0xc).
    if (m_ShipView == nullptr)
        return false;
    if (item == nullptr)
    {
        m_ShipView->SelectGood(0, false);
        m_ShipView->SelectInstance(-1, false, 0);
        return true;
    }

    // Retail has two identical branches here.
    if ((item->IsInternal() && mode == NN_FILTER_WEAPONS) || (item->IsInternal() && mode == NN_FILTER_EQUIPMENT))
    {
        Archetype::CEquipmentArchetype const* weapon = nullptr;
        Archetype::CEquipmentArchetype const* shield = nullptr;
        int const hpClass = ShipViewEquipDescHPClass(item, &weapon, &shield); // FUN_00583690
        m_ShipView->SelectHPClass(hpClass, weapon, shield, flag);             // FUN_00585cd0
        m_ShipView->SelectInstance(-1, false, 0);
        return true;
    }

    if (item->IsInternal())
    {
        m_ShipView->SelectGood(0, flag);
        m_ShipView->SelectInstance(-1, false, 0);
        return true;
    }

    m_ShipView->SelectEquipDesc(item, flag);
    m_ShipView->SelectInstance(m_ShipView->GetInstanceOnHardpoint(item->m_Hardpoint), true, 0);
    return true;
}

namespace
{
    // FUN_004c6b80's 0x90-byte sort record.
    struct InventorySortRecord
    {
        EquipDesc const* desc;             // +0x00
        CGoodInfo const* good;              // +0x04
        Archetype::CEquipmentArchetype* arch;        // +0x08
        unsigned char usable;             // +0x0c
        unsigned char hasName;            // +0x0d
        wchar_t name[0x40];                // +0x0e
    };
    static_assert(sizeof(InventorySortRecord) == 0x90, "FUN_004c6b80 record stride 0x90");
}

void InventoryShipModel::SortFrom(EquipDescList const* source)
{
    // FUN_004c6b80 (RET 4).
    m_Loadout.m_Items.clear();

    int const count = (int)source->m_Items.size();
    std::vector<InventorySortRecord> records((size_t)(count < 0 ? 0 : count));
    std::list<EquipDesc>::const_iterator sourceIt = source->m_Items.begin();
    for (int index = 0; index < count; ++index, ++sourceIt)
    {
        EquipDesc const& item = *sourceIt;
        InventorySortRecord& record = records[(size_t)index];
        CGoodInfo const* const good = GoodList::FindByArchetype(item.m_ArchID);
        record.desc = &item;
        record.good = good;
        record.arch = Archetype::GetEquipment(item.m_ArchID);
        record.usable = 1;
        record.hasName = 0;
        int const filter = NNItemFilterMode(item.m_ArchID); // FUN_0047e460

        // Usable: weapons / equipment need a free-able hardpoint, ammo a launcher in Source.
        if (good != nullptr && m_ShipView != nullptr)
        {
            if (filter == NN_FILTER_WEAPONS || filter == NN_FILTER_EQUIPMENT)
            {
                if (m_ShipView->FindHardpointForGood(good->m_ID, true) == nullptr) // FUN_00585f20
                    record.usable = 0;
            }
            else if (filter == NN_FILTER_AMMO)
            {
                record.usable = NNListHasLauncherFor(source, item.m_ArchID) ? 1 : 0;
            }
        }

        // Commodities sort by their name.
        if (m_ShipView != nullptr && filter == NN_FILTER_COMMODITY && record.arch != nullptr && !item.m_Mission)
        {
            record.hasName = 1;
            GetIDsStringWWithRawFallback((unsigned)record.arch->m_IDsName, record.name,
                                         0x40); // FUN_004347e0(DAT_0067eca8, ...)
        }
    }

    // Bubble sort, swapping the whole record.
    bool sorted = true;
    do
    {
        sorted = true;
        if (count - 1 <= 0)
            break;
        for (int index = 0; index < count - 1; ++index)
        {
            InventorySortRecord& a = records[(size_t)index];
            InventorySortRecord& b = records[(size_t)index + 1];
            bool swap = false;
            if (a.hasName != 0)
            {
                if (b.hasName == 0)
                    swap = true;
                else if (_wcsicmp(a.name, b.name) > 0)
                    swap = true;
            }
            else if (b.hasName == 0)
            {
                // Unusable ones last, then mission ones, then by class, then by archetype id
                // (unsigned).
                if (a.usable == 0 && b.usable != 0)
                    swap = true;
                else if (a.usable == b.usable)
                {
                    unsigned char const missionA = a.desc->m_Mission ? 1 : 0;
                    unsigned char const missionB = b.desc->m_Mission ? 1 : 0;
                    if (missionA == 0 && missionB != 0)
                        swap = true;
                    else if (missionA == missionB)
                    {
                        int classA = 0;
                        int classB = 0;
                        if (a.arch != nullptr)
                            classA = (int)a.arch->GetClassType();
                        if (b.arch != nullptr)
                            classB = (int)b.arch->GetClassType();
                        if (classA > classB)
                            swap = true;
                        else if (classA == classB && a.desc->m_ArchID > b.desc->m_ArchID)
                            swap = true;
                    }
                }
            }
            if (!swap)
                continue;

            InventorySortRecord const swapped = a;
            a = b;
            b = swapped;
            sorted = false;
        }
    } while (!sorted);

    for (int index = 0; index < count; ++index)
        m_Loadout.m_Items.push_back(*records[(size_t)index].desc);
}

void InventoryShipModel::RefreshView()
{
    // FUN_004c6e70
    if (m_ShipView != nullptr)
        m_ShipView->LoadEquipment(&m_Loadout);
}

// ---------------------------------------------------------------------------------------------
// Inventory helpers
// ---------------------------------------------------------------------------------------------

// Static initializer LAB_004c6120.
unsigned g_NNInsufficientCargoSpaceID = CreateID("insufficient_cargo_space");

// Static initializers LAB_004da100 / LAB_004da120.
unsigned g_NanobotArchID = CreateID("ge_s_repair_01");
unsigned g_ShieldBatteryArchID = CreateID("ge_s_battery_01");

// Static initializers LAB_004778c0 / 004778e0 / 00477900 / 00477920 / 00477940 / 00477960 /
// 00477980: CreateID of each voice line name.
unsigned g_NNVoiceInsufficientCargoSpaceID = CreateID("insufficient_cargo_space");
unsigned g_NNVoiceNotEnoughMoneyID = CreateID("not_enough_money");
unsigned g_NNVoiceMountedID = CreateID("mounted");
unsigned g_NNVoiceLoadedIntoCargoHoldID = CreateID("loaded_into_cargo_hold");
unsigned g_NNVoiceNoPlaceToMountID = CreateID("no_place_to_mount");
unsigned g_NNVoiceCargoJettisonedID = CreateID("cargo_jettisoned");
unsigned g_NNVoiceShipPurchaseCompleteID = CreateID("ship_purchase_complete");

// ---------------------------------------------------------------------------------------------
// The player's loadout requests (0x004c4xxx; FUN_004c43d0 / FUN_004c4f90 are in
// player_state.cpp with the list and its counter)
// ---------------------------------------------------------------------------------------------

bool IsPlayerDockedRetail()
{
    // FUN_004c4810.
    return (GetPlayerBaseIDRetail() & 0x3fffffff) != 0;
}

void ReqPlayerEquipmentRetail(EquipDescList const* list)
{
    // FUN_004c4040 (cdecl): g_Server slot 28 (+0x70); g_Server is not null-tested.
    g_Server->ReqEquipment(*list, GetPlayerConnectionID());
}

bool ReqModifyPlayerEquipRetail(unsigned short id, CacheString const* hardpoint, int count,
                                float health, unsigned char equipped)
{
    // FUN_004c4540 (cdecl): g_Server slot 32 (+0x80), then the local copy.
    g_Server->ReqModifyItem(id, hardpoint->m_Value, count, health, equipped,
                            GetPlayerConnectionID());
    return ModifyPlayerEquipRetail(id, hardpoint, count, health, equipped);
}

void ReqPlayerShipArchRetail(unsigned archID)
{
    // FUN_004c3df0 (cdecl): g_Server slot 25 (+0x64); g_Server is not null-tested.
    g_Server->ReqShipArch(archID, GetPlayerConnectionID());
}

void ReqPlayerHullStatusRetail(float health)
{
    // FUN_004c4f50 (cdecl): g_Server slot 26 (+0x68); the float goes through as a dword.
    g_Server->ReqHullStatus(health, GetPlayerConnectionID());
}

void ReqPlayerCollisionGroupsRetail(std::list<CollisionGroupDesc> const* groups)
{
    // FUN_004c3f10 (cdecl): g_Server slot 27 (+0x6c) with the list by reference.
    g_Server->ReqCollisionGroups(*groups, GetPlayerConnectionID());
}

void ReqPlayerCashRetail(int cash)
{
    // FUN_004c4cc0 (cdecl): g_Server slot 33 (+0x84).
    g_Server->ReqSetCash(cash, GetPlayerConnectionID());
}

void ReqPlayerSpendCashRetail(int amount)
{
    // FUN_004c4d50 (cdecl): g_Server slot 34 (+0x88) with the amount negated.
    g_Server->ReqChangeCash(-amount, GetPlayerConnectionID());
}

void ReqPlayerGainCashRetail(int amount)
{
    // FUN_004c4d30 (cdecl): g_Server slot 34 (+0x88) with the amount as given.
    g_Server->ReqChangeCash(amount, GetPlayerConnectionID());
}

void ReqAddPlayerItemOnHardpointRetail(unsigned archID, CacheString const* hardpoint, float health)
{
    // FUN_004c41d0 (cdecl): g_Server slot 30 (+0x78) -- (ArchId, *Hardpoint, 1, Health, 1,
    // DAT_00673344).
    g_Server->ReqAddItem(archID, hardpoint->m_Value, 1, health, true, GetPlayerConnectionID());
}

void ReqAddPlayerMountedCargoRetail(unsigned archID, float health)
{
    // FUN_004c4200 (cdecl): slot 30 -- (ArchId, CARGO_BAY_HP_NAME, 1, Health, 1, DAT_00673344).
    g_Server->ReqAddItem(archID, EquipDesc::CARGO_BAY_HP_NAME.m_Value, 1, health, true,
                         GetPlayerConnectionID());
}

void ReqAddPlayerCargoRetail(unsigned archID, int count, float health)
{
    // FUN_004c4230 (cdecl): slot 30 -- (ArchId, CARGO_BAY_HP_NAME, Count, Health, 0,
    // DAT_00673344).
    g_Server->ReqAddItem(archID, EquipDesc::CARGO_BAY_HP_NAME.m_Value, count, health, false,
                         GetPlayerConnectionID());
}

bool ReqRemovePlayerEquipRetail(unsigned short id, int count)
{
    // FUN_004c4260 (cdecl): g_Server slot 31 (+0x7c).
    g_Server->ReqRemoveItem(id, count, GetPlayerConnectionID());
    // FUN_004c4320's body, inlined in retail.
    return RemovePlayerEquipRetail(0, id, count);
}

int NNLoadoutResaleValue(EquipDescList const* list, InventoryShipModel const* owner,
                         EquipDescList* saved)
{
    // FUN_004c6f70 (cdecl).
    unsigned const baseID = GetClientLocationCurrentBase();
    if (baseID == 0)
        return 0;

    // The null test never fails (the market is runtime + 0x30).
    ClientMarket const* const market = GetClientLocationBaseMarket(baseID);
    if (market == nullptr)
        return 0;

    int total = 0;
    unsigned const ownerTag = (unsigned)reinterpret_cast<uintptr_t>(owner);
    for (std::list<EquipDesc>::const_iterator it = list->m_Items.begin(); it != list->m_Items.end();
         ++it)
    {
        EquipDesc const& item = *it;
        CGoodInfo const* const good = GoodList::FindByArchetype(item.m_ArchID); // node +0xc
        if (good == nullptr)
            continue;
        if (owner != nullptr && item.m_Owner != ownerTag)
            continue;

        bool held = true;
        if (saved != nullptr && saved->FindEquipmentItem(item.m_ID) == nullptr)
            held = false;

        if (NNItemFilterMode(item.m_ArchID) != NN_FILTER_COMMODITY && !good->m_Combinable && held) // +0x70
        {
            // Used goods (DAT_005d6d3c / DAT_005d1914).
            int const unit = (int)(
                (double)ClientMarketGetPrice(market, good->m_ID) * 0.30000001192092896 +
                0.4999989867210388);
            total += (int)((double)item.m_Count *
                                      (double)item.m_Health * (double)unit);
        }
        else
        {
            total += (int)ClientMarketGetPrice(market, good->m_ID) * item.m_Count;
        }
    }
    return total;
}

int NNShipResaleValue(unsigned shipArchID, bool applyCondition)
{
    // FUN_004c6e90 (cdecl).
    if (shipArchID == 0)
        return 0;
    unsigned const baseID = GetClientLocationCurrentBase(); // DAT_0066873c
    if (baseID == 0)
        return 0;
    ClientMarket const* const market = GetClientLocationBaseMarket(baseID);
    if (market == nullptr)
        return 0;

    CGoodInfo const* const good = GoodListGet()->FindByShipArch(shipArchID);
    if (good == nullptr)
        return 0;
    int const price = (int)ClientMarketGetPrice(market, good->m_ID); // +0x48
    if (!applyCondition)
        return price;

    // Hull scale (FUN_004c4f70) and the mean collision-group health (FUN_004c3f00), 1.0
    // without any.
    double const hullScale = (double)GetPlayerHealthScaleRetail();
    std::list<CollisionGroupDesc> const& groups = GetPlayerCollisionGroupListRetail();
    double mean = 0.0;
    int count = 0;
    for (std::list<CollisionGroupDesc>::const_iterator it = groups.begin(); it != groups.end();
         ++it)
    {
        mean += (double)it->health;
        ++count;
    }
    if (count > 0)
        mean /= (double)count;
    else
        mean = 1.0;

    // Two truncations; 0.8 is DAT_005d6d38.
    int const conditioned = (int)((double)price * mean * hullScale);
    return (int)((double)conditioned * 0.800000011920929);
}

int NNItemFilterMode(unsigned archID)
{
    // FUN_0047e460 (cdecl).
    Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(archID);
    if (arch == nullptr || arch->m_IDsName == 0)
        return NN_FILTER_NONE;

    // Docked: a market price of exactly 0.0 returns 5 (an unordered compare goes on).
    unsigned const baseID = GetClientLocationCurrentBase();
    if (baseID != 0)
    {
        ClientMarket* const market = GetClientLocationBaseMarket(baseID);
        if (market != nullptr &&
            (double)ClientMarketGetPrice(market, Arch2Good(archID)) == 0.0)
            return NN_FILTER_NONE;
    }

    if (GoodList::FindByID(Arch2Good(archID)) == nullptr)
        return NN_FILTER_NONE;

    // Retail switches through the byte table 0x0047e540.
    int const hpType = (int)arch->GetHPType();
    if (hpType == HP_TYPE_INTERNAL)
        return NN_FILTER_CARGO_BAY;
    if (hpType == HP_TYPE_MUNITION)
        return NN_FILTER_AMMO;
    if (hpType >= HP_TYPE_SHIELD_GENERATOR && hpType <= HP_TYPE_THRUSTER)
        return NN_FILTER_EQUIPMENT;
    if (hpType == HP_TYPE_CARGO_POD)
        return NN_FILTER_COMMODITY;
    if (hpType >= HP_TYPE_FIGHTER_SHIELD_SPECIAL1 && hpType <= HP_TYPE_FREIGHTER_SHIELD_SPECIAL10)
        return NN_FILTER_EQUIPMENT;
    if (hpType == HP_TYPE_GUN || (hpType >= HP_TYPE_TORPEDO && hpType <= HP_TYPE_TURRET) ||
        (hpType >= HP_TYPE_GUN_SPECIAL1 && hpType <= HP_TYPE_TORPEDO_SPECIAL1))
        return NN_FILTER_WEAPONS;
    // Below HP_TYPE_INTERNAL or above 0x42: the default case, 0x0047e516.
    return NN_FILTER_COMMODITY;
}

int CNNInventory::GetItemFilterMode(EquipDesc const* desc)
{
    // FUN_0047e440 (RET 4; ECX is not read).
    if (desc == nullptr)
        return NN_FILTER_NONE;
    return NNItemFilterMode(desc->m_ArchID); // FUN_0047e460
}

bool NNListHasLauncherFor(EquipDescList const* list, unsigned ammoArchID)
{
    // FUN_00482d80 (cdecl).
    for (std::list<EquipDesc>::const_iterator it = list->m_Items.begin(); it != list->m_Items.end(); ++it)
    {
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(it->m_ArchID);
        if (arch == nullptr)
            continue;
        Archetype::AClassType const aClassType = arch->GetClassType();
        if (aClassType != Archetype::A_CLASS_GUN && aClassType != Archetype::A_CLASS_MINE_DROPPER &&
            aClassType != Archetype::A_CLASS_COUNTER_MEASURE_DROPPER)
            continue;
        Archetype::CLauncherArchetype const* const launcher = static_cast<Archetype::CLauncherArchetype const*>(arch);
        if (launcher->m_ProjectileArchetype.IsEmpty())
            continue;
        Archetype::CEquipmentArchetype* const ammo = Archetype::GetEquipmentByName(launcher->m_ProjectileArchetype);
        if (ammo != nullptr && ammo->m_Nickname.m_ID == ammoArchID)
            return true;
    }
    return false;
}

// ---------------------------------------------------------------------------------------------
// CNNInventory
// ---------------------------------------------------------------------------------------------

CNNInventory::CNNInventory()
    : m_Mode(NN_FILTER_WEAPONS)
{
    // FUN_00477cf0. Retail leaves +0x32c (Mode) to SetMode; the port starts it at 0.
    m_PendingMountHardpoint.Clear();
    ResetFields();
}

void CNNInventory::ResetFields()
{
    // FUN_00477ee0, in the order the stores are made.
    m_FirstRow = 0;              // +0x3c4
    m_LastRowCount = -1;             // +0x3c8
    m_SelectedIndex = -1;        // +0x3a4
    m_HoverIndex = -1;           // +0x3cc
    m_SelectedItem = nullptr;    // +0x4f4
    m_InventoryScroll = nullptr; // +0x3d0
    m_PlayerCash = nullptr;      // +0x3b4
    m_FilterWeapons = nullptr;   // +0x3d4
    m_FilterCargoBay = nullptr;  // +0x3d8
    m_FilterEquipment = nullptr; // +0x3dc
    m_FilterCommodity = nullptr; // +0x3e0
    m_FilterAmmo = nullptr;      // +0x3e4
    m_JettisonButton = nullptr;     // +0x4b0
    m_InfoCardBackground = nullptr; // +0x4b4
    m_InfoCardName = nullptr;       // +0x4b8
    m_InfoCardInfo = nullptr;       // +0x4bc
    m_InfoCardClose = nullptr;      // +0x4c0
    m_InfoCardView = nullptr;       // +0x4c4
    m_InfoCardScroll = nullptr;     // +0x4c8
    m_EmptyCargoBar = nullptr;           // +0x4cc
    m_SelectedCargoBar = nullptr;           // +0x4d4
    m_FullCargoBar = nullptr;           // +0x4d0
    m_CloseButton = nullptr;        // +0x4d8

    for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
    {
        m_ItemName[row] = nullptr;         // +0x3e8
        m_ItemView[row] = nullptr;         // +0x3fc
        m_ItemPrice[row] = nullptr;        // +0x410
        m_ItemQuantity[row] = nullptr;     // +0x424
        m_ItemButton[row] = nullptr;       // +0x438
        m_ItemMesh[row] = nullptr;         // +0x44c
        m_ItemGoodDeal[row] = nullptr;     // +0x460
        m_CargoMissionText[row] = nullptr; // +0x49c
        m_ItemDamage[row] = nullptr;       // +0x474
        m_EquipToggle[row] = nullptr;      // +0x488
    }

    m_LastEquipRevision = -1;
    m_LastCollisionRevision = -1;
    m_Field4e1 = 0;
    m_Field4e2 = 0;
    m_JettisonLocked = 0;
    m_Field4e4 = 0;
    m_NoTransaction = 0;
    m_ShowShipInfoCard = 0;
    m_SelectedSellable = 0;
    m_NeedBind = 0;
    m_DealerMode = 0;
    m_Field4f0 = 0;
    m_Dealer = nullptr;
    m_Field904 = 0;
    m_ResultFn = nullptr;
    m_TransferItemButton = nullptr;
    m_TransferItemView = nullptr;
    m_TransferItemMesh = nullptr;
    m_TransferItemName = nullptr;
    m_TransferItemDamage = nullptr;
    m_TransferItemPrice = nullptr;
    m_TransferItemGoodDeal = nullptr;
    m_TransferItemUnitPrice = 0;
    m_TransferItemMaxCount = 0;
    m_HoveredCargoVolume = 0;
    m_TransferItemArchID = 0;
    m_CargoLabel = nullptr;
    m_JettisonCooldown = 0.0f;
    m_Field918 = 0;
    m_InfoCardFacts = nullptr;
    m_InfoCardStats = nullptr;
    m_InfoCardValues = nullptr;
    for (int index = 0; index < 8; ++index)
        m_QuantityControl[index] = nullptr; // +0x91c..+0x938
    m_JettisonQuantity = 1;
    m_JettisonMaxQuantity = 1;
    m_InfoCardTitle = nullptr;
    m_FocusEquipID = SUBOBJ_ID_NONE;
    m_CheckHardpointAfterBuy = 0;
    m_TradePending = 0;
    m_CheckStockAfterBuy = 0;
    m_DeselectBoughtGoodIfEmpty = 0;
    m_ShownInfoArchID = 0;
    m_ShownInfoIDs = 0;
    m_TradeRouteButton = nullptr;
    m_TradeRouteText = nullptr;
}

CNNInventory::~CNNInventory()
{
    // FUN_00477da0. An attached dealer window is torn down and the NavBar's dealer tab put back.
    if (m_Dealer != nullptr)
    {
        Win3DReparent(m_Dealer, nullptr);
        CNNDealer* const attached = m_Dealer;
        if (attached != nullptr)
        {
            CWin3D* child = attached->childHead;
            while (child != nullptr)
            {
                CWin3D* const next = child->nextSibling;
                Win3DDeleteTree(child);
                child = next;
            }
            attached->Destroy();
            delete attached;
        }
        m_Dealer = nullptr;
        NavBarShowDealerTab(); // FUN_00442850
    }

    Vector const panelOrigin = {0.0f, NNFloatBits(0x3d9ba5e3), NNFloatBits(0xbfa4dd2f)};
    NNMainButtonSetPanelOrigin(USER_INVENTORY, &panelOrigin);
}

void CNNInventory::SetPosition(Vector const* newPosition)
{
    // FUN_0047fbb0.
    CWinControl::SetPosition(newPosition);
    if (m_Dealer != nullptr)
        m_Dealer->SetPosition(newPosition);
}

bool CNNInventory::Create(CWin3D* newParent, void* data)
{
    // FUN_0047b3e0. Data is not read.
    (void)data;
    Win3DReparent(this, newParent);
    Win3DRegister(this);
    m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE | WIN3D_UNREGISTERED));
    m_NeedBind = 1;
    return true;
}

void CNNInventory::Update()
{
    // FUN_0047b310. The next sibling is read before the call.
    CWin3D* child = childHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->nextSibling;
        if ((child->m_Flags & WIN3D_ACTIVE) != 0)
            child->Update();
        else
            child->UpdateInactive();
        child = next;
    }

    if (m_NeedBind != 0)
    {
        BindControls();
        // DAT_0066d3f0; no null test on the singleton.
        g_NNMainButton->FreeScaledBackground();
    }

    RefreshItemList(&m_Ship.m_Loadout, 0, 1);

    if (GetPlayerShipArchetypeIDRetail() == 0 && m_InventoryScroll != nullptr)
        m_InventoryScroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, 0);

    if (!(m_JettisonCooldown > 0.0f))
        return;

    double const remaining = (double)m_JettisonCooldown - GetClientFrameTimeCapped();
    m_JettisonCooldown = (float)remaining;
    if (remaining < 0.0)
        m_JettisonCooldown = 0.0f;
}

void CNNInventory::Close()
{
    // FUN_0047ad20.
    if (m_Dealer != nullptr && (m_Dealer->m_Flags & WIN3D_VISIBLE) != 0)
    {
        m_Dealer->m_Flags = (unsigned char)(m_Dealer->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        if (m_Dealer->m_TradeMode != TRADE_MODE_NONE)
            m_Dealer->m_TradeMode = TRADE_MODE_NONE;
    }

    m_Ship.LoadShip(&GetPlayerEquipDescListRetail(), 1);

    m_JettisonLocked = 0;
    if (m_ResultFn != nullptr)
    {
        m_ResultFn(m_NoTransaction, m_ResultArg);
        m_ResultFn = nullptr;
    }

    Win3DReparent(this, nullptr);
    Win3DDeleteTree(this); // FUN_0043d2a0, inlined in retail
}

bool CNNInventory::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // FUN_0047ade0 (RET 0xc).
    if (msg == WIN_MSG_HIDE)
    {
        // Retail inlines FUN_0047ad20's body.
        Close();
        return true;
    }

    if (msg == WIN_MSG_SHOW)
    {
        CWinControl::ProcessMessage(WIN_MSG_SHOW, a, b);
        if (m_Dealer != nullptr)
            m_Dealer->m_Flags = (unsigned char)(m_Dealer->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        Update();
        if (m_Dealer == nullptr)
            return true;

        m_Dealer->Update();
        if (m_Dealer->m_TradeMode == TRADE_MODE_SHIP)
        {
            m_Dealer->RestorePlayerShipView();
            Update();
            m_Dealer->Update();
        }
        return true;
    }

    return CWinControl::ProcessMessage(msg, a, b);
}

void CNNInventory::ShowQuantityControls(bool show)
{
    // FUN_004795f0 (RET 4). No test on the eight pointers themselves -- only +0x91c is checked.
    if (m_QuantityControl[0] == nullptr)
        return;
    if (show)
    {
        for (int index = 0; index < 8; ++index)
            m_QuantityControl[index]->m_Flags = (unsigned char)(m_QuantityControl[index]->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        if (m_InfoCardInfo == nullptr || m_InfoCardTitle == nullptr)
            return;
        m_InfoCardInfo->m_Flags = (unsigned char)(m_InfoCardInfo->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_InfoCardTitle->m_Flags = (unsigned char)(m_InfoCardTitle->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        return;
    }
    for (int index = 0; index < 8; ++index)
        m_QuantityControl[index]->m_Flags = (unsigned char)(m_QuantityControl[index]->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    if (m_InfoCardInfo == nullptr || m_InfoCardTitle == nullptr)
        return;
    m_InfoCardInfo->m_Flags = (unsigned char)(m_InfoCardInfo->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    m_InfoCardTitle->m_Flags = (unsigned char)(m_InfoCardTitle->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
}

bool CNNInventory::IsScanner()
{
    // FUN_0044fd00.
    return false;
}

void CNNInventory::ClearSelection()
{
    // Port-only helper: the sequence retail inlines after most list changes (e.g. 0x0047f2a3,
    // 0x0047d432, 0x0047a33f).
    m_SelectedIndex = -1;
    m_SelectedItem = nullptr;
    m_Ship.ShowItem(nullptr, 0, 5);
    ShowQuantityControls(false);
    if (m_Dealer != nullptr)
    {
        m_Dealer->m_ShownInfoArchID = 0;
        m_Dealer->m_ShownInfoIDs = 0;
    }
}

void CNNInventory::UpdateFilterButtons()
{
    // FUN_0047e590.
    if (m_FilterCargoBay != nullptr)
        m_FilterCargoBay->SetProperty(WIN_PROP_LIT, m_Mode == NN_FILTER_CARGO_BAY ? 1 : 0, 0);
    if (m_FilterWeapons != nullptr)
        m_FilterWeapons->SetProperty(WIN_PROP_LIT, m_Mode == NN_FILTER_WEAPONS ? 1 : 0, 0);
    if (m_FilterEquipment != nullptr)
        m_FilterEquipment->SetProperty(WIN_PROP_LIT, m_Mode == NN_FILTER_EQUIPMENT ? 1 : 0, 0);
    if (m_FilterCommodity != nullptr)
        m_FilterCommodity->SetProperty(WIN_PROP_LIT, m_Mode == NN_FILTER_COMMODITY ? 1 : 0, 0);
    if (m_FilterAmmo != nullptr)
        m_FilterAmmo->SetProperty(WIN_PROP_LIT, m_Mode == NN_FILTER_AMMO ? 1 : 0, 0);
}

void CNNInventory::SetMode(int newMode, bool propagate)
{
    // FUN_0047f240 (RET 8).
    m_Mode = newMode;
    if (m_Dealer == nullptr && m_DealerMode == 0)
        g_NNInventoryLastMode = newMode;

    m_FirstRow = 0;
    m_SelectedIndex = -1;
    UpdateFilterButtons();
    ShowQuantityControls(false);
    if (m_InventoryScroll != nullptr)
        m_InventoryScroll->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)m_FirstRow, 0);

    ClearSelection();

    if (m_InventoryScroll != nullptr)
        m_InventoryScroll->SetProperty(SCROLL_PROP_SET_VALUE, 0, 0);

    if (m_Dealer != nullptr && propagate && m_Dealer->m_TradeMode != TRADE_MODE_COMMODITY)
    {
        m_Dealer->SetMode(m_Mode, true);
        m_Dealer->ClearSelection();
    }

    // Retail switches on the argument, not +0x32c.
    if (m_Ship.m_ShipView == nullptr)
        return;
    switch (newMode)
    {
    case NN_FILTER_WEAPONS:
        m_Ship.m_ShipView->SetProperty(SHIP_VIEW_PROP_MODE, 0, 0);
        break;
    case NN_FILTER_EQUIPMENT:
        m_Ship.m_ShipView->SetProperty(SHIP_VIEW_PROP_MODE, 1, 0);
        break;
    case NN_FILTER_AMMO:
    case NN_FILTER_CARGO_BAY:
    case NN_FILTER_COMMODITY:
    case NN_FILTER_NONE:
        m_Ship.m_ShipView->SetProperty(SHIP_VIEW_PROP_MODE, 2, 0);
        break;
    default:
        break;
    }
}

namespace
{
    // FUN_0047af30's 8-byte record: the item's EquipDesc id and its sort price.
    struct TransferRecord
    {
        unsigned short id; // +0
        float price;       // +4
    };
}

void CNNInventory::TransferEquipmentFromDealer()
{
    // FUN_0047af30.
    if (m_Dealer == nullptr)
        return;
    Archetype::CShipArchetype* const shipArch = Archetype::GetShip(m_Ship.m_ShipArchID);
    if (shipArch == nullptr)
        return;

    m_Dealer->m_Ship.LoadShip(&GetPlayerEquipDescListRetail(), 0);

    EquipDescList& source = m_Dealer->m_Ship.m_Loadout;
    int const count = (int)source.m_Items.size();
    std::vector<TransferRecord> records((size_t)(count < 0 ? 0 : count));
    ClientMarket* market = nullptr;
    unsigned const baseID = GetClientLocationCurrentBase();
    if (baseID != 0)
        market = GetClientLocationBaseMarket(baseID);

    // Engines, scanners, tractors and power plants are skipped (GetEquipment is not
    // null-tested). A price of exactly 0.0 becomes 1e8; any other, unordered included, is kept.
    std::list<EquipDesc>::const_iterator sourceIt = source.m_Items.begin();
    for (int index = 0; index < count; ++index, ++sourceIt)
    {
        TransferRecord& record = records[(size_t)index];
        record.id = sourceIt->m_ID;
        if (market == nullptr)
        {
            record.price = 100000000.0f; // DAT_005d15b8
            continue;
        }
        unsigned const goodID = Arch2Good(sourceIt->m_ArchID);
        int const classValue =
            (int)Archetype::GetEquipment(sourceIt->m_ArchID)->GetClassType(); // vt+0x10
        if (goodID == 0 || classValue == Archetype::A_CLASS_ENGINE || classValue == Archetype::A_CLASS_SCANNER ||
            classValue == Archetype::A_CLASS_TRACTOR || classValue == Archetype::A_CLASS_POWER)
        {
            record.id = 0;
            record.price = 0.0f;
            continue;
        }
        float const price = ClientMarketGetPrice(market, goodID);
        record.price = (double)price == 0.0 ? 100000000.0f : price;
    }

    // Bubble sort, most expensive first; >= and unordered do not swap.
    int const last = count - 1;
    bool sorted = true;
    do
    {
        sorted = true;
        if (last <= 0)
            break;
        for (int index = 0; index < last; ++index)
        {
            TransferRecord& a = records[(size_t)index];
            TransferRecord& b = records[(size_t)index + 1];
            if (!(a.price < b.price))
                continue;

            TransferRecord const swapped = a;
            a = b;
            b = swapped;
            sorted = false;
        }
    } while (!sorted);

    for (int index = 0; index < count; ++index)
    {
        unsigned short const id = records[(size_t)index].id;
        if (id == 0)
            continue;
        EquipDesc* const desc = source.FindEquipmentItem(id);
        if (desc == nullptr)
            continue;

        CacheString hardpoint;
        hardpoint.m_Value = StringAlloc(m_Ship.m_ShipView->FindHardpointForEquipDesc(desc, false), false);
        if (hardpoint.m_Value[0] == '\0')
            hardpoint.m_Value = EquipDesc::CARGO_BAY_HP_NAME.m_Value;

        // Nanobots and shield batteries are capped at the hull's limit (a negative limit caps
        // nothing).
        int mount = desc->m_Count;
        int limit = 0;
        bool limited = false;
        if (desc->m_ArchID == g_NanobotArchID)
        {
            limit = shipArch->m_NanobotLimit; // +0x140
            limited = true;
        }
        else if (desc->m_ArchID == g_ShieldBatteryArchID)
        {
            limit = shipArch->m_ShieldBatteryLimit; // +0x144
            limited = true;
        }
        if (limited && mount > limit && limit >= 0)
            mount = limit;

        if (m_Ship.MountItem(desc, &hardpoint, mount, false))
        {
            m_Dealer->m_Ship.RemoveItem(desc, mount);
            continue;
        }

        // A stack that did not fit moves as many units as the hold takes.
        if (desc->m_Count <= 1)
            continue;
        float capacity = 0.0f;
        float used = 0.0f;
        m_Ship.GetCargoCapacityAndUsed(&capacity, &used);
        float const free = capacity - used;
        if (desc->m_ArchID == 0)
            continue;
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc->m_ArchID);
        if (arch == nullptr)
            continue;
        if (!(arch->m_Volume > 0.0f))
            continue;
        int fit = (int)((double)free / arch->m_Volume);
        if (fit > mount)
            fit = mount;
        if (fit <= 0)
            continue;
        if (m_Ship.MountItem(desc, &hardpoint, fit, false))
            m_Dealer->m_Ship.RemoveItem(desc, fit);
    }

    CNNDealer* const partner = m_Dealer;
    partner->m_SelectedItem = nullptr;
    ClearSelection();
    partner->ClearSelection();
}

void CNNInventory::TakeDealerSelection()
{
    // FUN_0047e920. Caller: NN_Dealer's SetProperty 0x00482755.
    if (m_Dealer == nullptr)
        return;
    EquipDesc* const item = m_Dealer->GetSelectedItem(); // FUN_0047e790 on the dealer
    if (item == nullptr)
        return;
    int const count = m_Dealer->m_Quantity;
    if (count == 0)
        return;

    // The local CacheString is not released afterwards (retail has no clear on it either).
    item->MakeInternal();
    item->SetEquipped(false);
    char const* hardpoint = m_Ship.m_ShipView->FindHardpointForEquipDesc(item, false);
    if (hardpoint == nullptr)
        hardpoint = EquipDesc::CARGO_BAY_HP_NAME.m_Value;
    CacheString hardpointName;
    hardpointName.m_Value = StringAlloc(hardpoint, false);

    if (m_Ship.MountItem(item, &hardpointName, count, true))
        m_Dealer->m_Ship.RemoveItem(item, count);

    m_SelectedItem = nullptr;         // +0x4f4
    m_Dealer->m_SelectedItem = nullptr; // dealer +0x4f4
}

void CNNInventory::BuyFromDealer(int count)
{
    // FUN_0047eab0 (RET 4). Caller: NN_Dealer's SetProperty 0x00482833.
    if (count == 0)
        return;
    if (m_Dealer == nullptr)
        return;
    unsigned const goodID = m_Dealer->GetSelectedMarketGood(); // FUN_00483580
    CGoodInfo const* const good = GoodList::FindByID(goodID);
    if (good == nullptr)
        return;

    // The market is not null-tested.
    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    ClientMarketGood* const entry = ClientMarketFindEntry(market, goodID);
    if (entry != nullptr && entry->stock > 0)
    {
        // Unsigned min.
        if ((unsigned)entry->stock < (unsigned)count)
            count = entry->stock;
        entry->stock -= count;
        ClientMarketRequestBuy(market, GetClientLocationCurrentBase(), goodID, count);

        if (entry->stock == 0 && m_InfoCardFacts != nullptr) // +0x398
            ClearInfoCard(); // FUN_0047e9e0

        bool inHold = true;
        if (m_Dealer->m_TradeMode == TRADE_MODE_EQUIPMENT)
        {
            if (m_PendingMountHardpoint.m_Value[0] != '\0')
            {
                // Onto the pending hardpoint, one, at full health. A gun whose projectile does not
                // require ammo joins weapon group 0 (FUN_004f6200).
                ReqAddPlayerItemOnHardpointRetail(good->m_ArchID, &m_PendingMountHardpoint, 1.0f); // FUN_004c41d0
                char const* const hardpoint = m_PendingMountHardpoint.m_Value;
                inHold = false;
                Archetype::CEquipmentArchetype const* const equip = Archetype::GetEquipment(good->m_ArchID);
                if (equip != nullptr && equip->GetClassType() == Archetype::A_CLASS_GUN)
                {
                    IDString const& projectileName =
                        static_cast<Archetype::CLauncherArchetype const*>(equip)->m_ProjectileArchetype;
                    if (!projectileName.IsEmpty())
                    {
                        Archetype::CEquipmentArchetype const* const projectile =
                            Archetype::GetEquipmentByName(projectileName);
                        if (projectile != nullptr &&
                            !static_cast<Archetype::CProjectileArchetype const*>(projectile)->m_RequiresAmmo)
                            g_WeaponGroups.AddHardpoint(0, hardpoint); // FUN_004f6200
                    }
                }
                NNVoiceEnqueue(g_NNVoiceMountedID, 0); // FUN_00489e80(DAT_00671c70, 0)
                InventoryShipModel::PlayMountSound(good->m_ArchID);
            }
            else if (NNItemFilterMode(good->m_ArchID) == NN_FILTER_CARGO_BAY && count == 1 &&
                     good->m_ArchID != g_NanobotArchID && good->m_ArchID != g_ShieldBatteryArchID &&
                     !HasEquippedOfClass(good->m_ArchID))
            {
                // A single cargo-bay item with nothing of its class equipped goes in mounted.
                ReqAddPlayerMountedCargoRetail(good->m_ArchID, 1.0f); // FUN_004c4200
                NNVoiceEnqueue(g_NNVoiceMountedID, 0);
            }
            else
            {
                ReqAddPlayerCargoRetail(good->m_ArchID, count, 1.0f); // FUN_004c4230
                NNVoiceEnqueue(g_NNVoiceLoadedIntoCargoHoldID, 0); // DAT_00671c6c
            }
        }
        else
        {
            // The other dealers: into the hold, no voice.
            ReqAddPlayerCargoRetail(good->m_ArchID, count, 1.0f);
        }

        ReqPlayerSpendCashRetail(GetMarketPackagePrice(entry->info.goodID) * count);
        m_NoTransaction = 0;
        m_TradePending = 1;

        // A good with an ammo package (GoodInfo +0xb8 / +0xbc).
        if (good->m_FreeAmmoArchID != 0 && good->m_FreeAmmoCount > 0)
        {
            // The gun's volume counts only when it went into the hold.
            float gunVolume = 0.0f;
            Archetype::CEquipmentArchetype const* const gun = Archetype::GetEquipment(good->m_ArchID);
            if (gun != nullptr)
                gunVolume = gun->m_Volume;
            if (!inHold)
                gunVolume = 0.0f;

            // Without an ammo archetype the package count stands and the market is not asked.
            float ammoVolume = 0.0f;
            int ammoCount = good->m_FreeAmmoCount;
            Archetype::CEquipmentArchetype const* const ammo = Archetype::GetEquipment(good->m_FreeAmmoArchID);
            if (ammo != nullptr)
            {
                ammoVolume = ammo->m_Volume;
                unsigned const ammoGood = Arch2Good(good->m_FreeAmmoArchID);
                ClientMarketGood* const ammoEntry = ClientMarketFindEntry(market, ammoGood);
                if (ammoEntry != nullptr && ammoEntry->stock > 0)
                {
                    if (ammoEntry->stock < ammoCount)
                        ammoCount = ammoEntry->stock;
                    ammoEntry->stock -= ammoCount;
                    ClientMarketRequestBuy(market, GetClientLocationCurrentBase(), ammoGood,
                                           ammoCount);
                }
                else
                    ammoCount = 0;
            }

            // Count is widened as unsigned; the result is not clamped at 0. An ammo volume of
            // exactly 0.0 leaves the ammo bought.
            float const holdSize = GetPlayerShipHoldSizeRetail();                               // FUN_004c4610
            float const used = GetPlayerEquipDescListRetail().GetCargoSpaceOccupied();       // FUN_004c4640
            double const free = (double)holdSize - (double)used -
                                (double)(unsigned)count *
                                    (double)gunVolume;
            int take = ammoCount;
            if ((double)ammoVolume != 0.0)
            {
                take = (int)(free / (double)ammoVolume); // ftol
                if (take > ammoCount)
                    take = ammoCount;
            }

            int room = g_MaxPlayerAmmo;
            EquipDesc const* const carried =
                m_Ship.m_Loadout.FindMatchingCargo(good->m_FreeAmmoArchID, 0, 1.0f);
            if (carried != nullptr)
                room -= carried->m_Count;
            if (take > room)
                take = room;
            if (take > 0)
                ReqAddPlayerCargoRetail(good->m_FreeAmmoArchID, take, 1.0f);
        }
    }

    // Remember the good for the next list refresh (not for ships).
    if (m_Dealer->m_TradeMode == TRADE_MODE_SHIP)
        return;
    m_PendingBuyGoodID = goodID; // +0x3bc
    if (m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT)
        m_CheckHardpointAfterBuy = 1;  // +0x3b9
    else
        m_CheckStockAfterBuy = 1;  // +0x3c0
}

void CNNInventory::SellSelected(int count)
{
    // FUN_0047eea0 (RET 4). Caller: NN_Dealer's SetProperty 0x00482859.
    if (count == 0)
        return;
    EquipDesc* const item = GetSelectedItem(); // FUN_0047e790
    if (item == nullptr)
        return;
    if (m_Mode == NN_FILTER_WEAPONS) // +0x32c, weapons
        g_WeaponGroups.RemoveHardpoint(item->m_Hardpoint); // FUN_004f6380

    // The market is not null-tested.
    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    unsigned const goodID = Arch2Good(item->m_ArchID);
    ClientMarketGood* const entry = ClientMarketFindEntry(market, goodID);
    if (entry != nullptr)
    {
        // Unsigned min.
        int const itemCount = item->m_Count;
        if ((unsigned)itemCount < (unsigned)count)
            count = itemCount;
        entry->stock += count;

        // A used item (not a commodity, not combinable, in the saved loadout +0x3a8) sells at
        // the used price (DAT_005d0e2c / DAT_005d1914), all on the x87 stack.
        int cash = 0;
        if (NNItemFilterMode(item->m_ArchID) != NN_FILTER_COMMODITY && !ArchIsCombinable(item->m_ArchID) &&
            m_SavedLoadout.FindEquipmentItem(item->m_ID) != nullptr)
        {
            double const unit =
                (double)ClientMarketGetPrice(market, entry->info.goodID) *
                    0.30000001192092896 +
                0.4999989867210388;
            cash = (int)((double)item->m_Health *
                                    (double)count * unit);
        }
        else
        {
            cash = (int)(
                (double)ClientMarketGetPrice(market, entry->info.goodID) *
                (double)count);
        }
        ReqPlayerGainCashRetail(cash); // FUN_004c4d30

        unsigned short const itemID = item->m_ID;
        m_TradePending = 1;
        ClientMarketRequestSell(market, GetClientLocationCurrentBase(), goodID, count);
        ReqRemovePlayerEquipRetail(itemID, count);
        m_Ship.LoadShip(&GetPlayerEquipDescListRetail(), 1);
        m_NoTransaction = 0;

        if (count == itemCount && m_InfoCardFacts != nullptr) // +0x398
            ClearInfoCard(); // FUN_0047e9e0
    }

    NavBarRefreshRepairTab(false);
}

int CNNInventory::GetMarketPackagePrice(unsigned goodID)
{
    // FUN_0047f040 (RET 4). The good's price plus its ammo package (GoodInfo +0xb8 / +0xbc),
    // capped by market stock, free hold space and MAX_PLAYER_AMMO.
    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    if (market == nullptr)
        return 0;

    int price = (int)ClientMarketGetPrice(market, goodID); // ftol
    CGoodInfo const* const good = GoodList::FindByID(goodID);
    if (good == nullptr || good->m_FreeAmmoArchID == 0 || good->m_FreeAmmoCount <= 0)
        return price;

    unsigned const ammoGood = Arch2Good(good->m_FreeAmmoArchID);
    int const ammoPrice = (int)ClientMarketGetPrice(market, ammoGood); // ftol
    int count = good->m_FreeAmmoCount;
    ClientMarketGood const* const entry = ClientMarketFindEntry(market, ammoGood); // FUN_00437d90
    if (entry == nullptr || entry->stock <= 0)
        count = 0;
    else if (entry->stock < count)
        count = entry->stock;

    float gunVolume = 0.0f;
    unsigned const gunArch = Good2Arch(goodID);
    if (gunArch != 0)
    {
        Archetype::CEquipmentArchetype const* const gun = Archetype::GetEquipment(gunArch);
        if (gun != nullptr)
            gunVolume = gun->m_Volume;
    }
    float ammoVolume = 0.0f;
    unsigned const ammoArch = Good2Arch(ammoGood);
    if (ammoArch != 0)
    {
        Archetype::CEquipmentArchetype const* const ammo = Archetype::GetEquipment(ammoArch);
        if (ammo != nullptr)
            ammoVolume = ammo->m_Volume;
    }

    // The ship whose hold and loadout count: the partner's on a dealer (+0x35c), else this one's.
    CNNInventory* const owner = m_DealerMode != 0 ? static_cast<CNNDealer*>(this)->m_Inventory : this;

    // <= and unordered skip the hold cap.
    if ((double)gunVolume > 0.0 && (double)ammoVolume > 0.0)
    {
        float capacity = 0.0f;
        float used = 0.0f;
        owner->m_Ship.GetCargoCapacityAndUsed(&capacity, &used); // FUN_004c63e0
        int fit = (int)(((double)capacity - (double)used -
                                    (double)gunVolume) /
                                   (double)ammoVolume); // ftol
        if (fit < 0)
            fit = 0;
        if (count > fit)
            count = fit;
    }

    int room = g_MaxPlayerAmmo;
    EquipDesc const* const carried =
        owner->m_Ship.m_Loadout.FindMatchingCargo(good->m_FreeAmmoArchID, 0, 1.0f);
    if (carried != nullptr)
        room -= carried->m_Count;
    if (count > room)
        count = room;
    price += count * ammoPrice;
    return price;
}

void CNNInventory::CreateControls()
{
    // FUN_00478100. Positions are float[3] in window space built with retail's arithmetic
    // (FUN_00422b80 / FUN_00423b30); where x87 keeps an intermediate at extended precision
    // across two operations, the port carries it in double.
    unsigned char showFilters = 1;
    unsigned char showCommodity = 1;
    float base[3] = {0.0f, 0.0f, 0.0f};         // the item list's origin
    float filterBase[3] = {0.0f, 0.0f, 0.0f};   // the filter row's origin
    unsigned char ownWindow = 0;      // the player's own inventory
    float priceColumn = 0.025f;        // 0x3ccccccd

    if (m_Dealer != nullptr)
    {
        // The half next to a dealer.
        SetMesh("Interface\\NeuroNet\\Inventory\\INV_biginforcard.cmp", 0); // slot 38
        m_HalfExtents.x = 0.66f;  // +0xb4
        m_HalfExtents.y = 0.397f;
        m_HalfExtents.z = 0.0f;
        m_HitOffset.x = 0.64f;    // +0xc0
        m_HitOffset.y = -0.398f;
        m_HitOffset.z = 0.0f;
        if (m_Dealer->m_TradeMode == TRADE_MODE_COMMODITY) // +0x978
        {
            showFilters = 0;
            showCommodity = 0;
            priceColumn = 0.0f;
        }
        else if (m_Dealer->m_TradeMode == TRADE_MODE_EQUIPMENT)
        {
            showCommodity = 0;
        }
    }
    else if (m_DealerMode == 0)
    {
        // The player's own inventory window.
        SetMesh("Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp", 0); // slot 38
        Vector const closePosition = {0.401f, 0.237f, 0.0f};
        Vector const closeHalfExtents = {0.02f, 0.02f, 0.0f};
        m_CloseButton = CreateButtonControl("Inventory_Close", // FUN_005a0c90
                                          "Interface\\NeuroNet\\Inventory\\x.3db", nullptr,
                                          "ui_select_item", nullptr, &closePosition, nullptr,
                                          &closeHalfExtents, 0, 1, 0, 0, IDS_TIP_CLOSE, 0, 0);
        WinControlHalfExtentsFromMesh(&m_HalfExtents, &m_MeshHolder); // FUN_005a1340
        base[0] = -0.43f;
        base[1] = 0.258f;
        base[2] = 0.0f;
        filterBase[0] = -0.43f;
        filterBase[1] = 0.244f;
        filterBase[2] = 0.0f;
        ownWindow = 1;
    }

    if (GetPlayerShipArchetypeIDRetail() == 0 && m_Dealer == nullptr) // FUN_004c3e10
    {
        showFilters = 0;
        showCommodity = 0;
    }

    // FUN_005a0e30; the result is not kept here.
    if (ownWindow != 0)
    {
        Vector const titlePosition = {-0.42f, 0.261f, 0.0f};
        CreateTextControl("PlayerTitle", "PageHeader", &titlePosition, nullptr, 0.839f, 0.03f,
                          1.65f, IDS_INVENTORY, 1, 0, 1);
    }
    else
    {
        float const delta[3] = {0.219f, -0.039f, 0.0f};
        Vector const titlePosition = {base[0] + delta[0], base[1] + delta[1],
                                      base[2] + delta[2]}; // FUN_00423b30
        CreateTextControl("PlayerTitle", "PageHeader", &titlePosition, nullptr, 0.394f, 0.03f,
                          1.65f, IDS_INVENTORY, 1, 0, 0);
    }

    {
        float const delta[3] = {0.219f, -0.072f, 0.0f};
        Vector const cashPosition = {base[0] + delta[0], base[1] + delta[1],
                                     base[2] + delta[2]}; // FUN_00423b30
        CreateTextControl("PlayerCash", "SubHeader", &cashPosition, nullptr, 0.394f, 0.03f, 1.4f,
                          0, 1, 0, 0);
    }

    float const priceX = priceColumn + 0.293f; // DAT_005d1554

    // The five item rows. Names count from 1, the row offset from 0.
    char name[0x100];
    for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
    {
        int const number = row + 1;

        // The product is exact in double; x87 subtracts the double 0.131 (DAT_005d1538) from it
        // before the float stores.
        sprintf(name, "ItemButton%d", number);
        double const rowOffset = (double)row * (double)(-0.068f); // DAT_005d1540
        float const rowY = (float)rowOffset;
        float const buttonY = (float)(rowOffset - 0.131);
        {
            Vector const buttonPosition = {base[0] + 0.067f, base[1] + buttonY,
                                           base[2] + 0.0f}; // FUN_00423b30
            Vector const buttonHalfExtents = {0.035f, 0.0335f, 0.0f};
            CreateWireButtonControl(name, "ui_item_select", &buttonPosition, &buttonHalfExtents,
                                    0, 0, 0, 0, 0); // FUN_005a0d00
        }

        sprintf(name, "ItemView0%d", number);
        {
            Vector const viewPosition = {base[0] + 0.248f, base[1] + buttonY,
                                         base[2] + 0.0f}; // FUN_00423b30
            Vector const viewHalfExtents = {0.138f, 0.034f, 0.0f};
            CreateWireButtonControl(name, "ui_item_select", &viewPosition, &viewHalfExtents, 0, 0,
                                    0, 0, 0); // FUN_005a0d00
        }

        // A static mesh placeholder.
        sprintf(name, "ItemMesh%d", number);
        double const meshOffset = (double)rowY - (double)0.131f; // DAT_005d150c
        float const meshRowY = (float)meshOffset;
        {
            Vector const meshPosition = {base[0] + 0.066999994f,                
                                         (float)((double)base[1] +
                                                              meshOffset),
                                         base[2]};
            Vector const meshHalfExtents = {0.036f, 0.041f, 0.0f};
            Vector const meshVector338 = {0.0f, 0.0f, 0.0f};
            CreateStaticControl(name, "equipment\\models\\weapons\\li_rad_launcher.cmp",
                                &meshPosition, nullptr, &meshHalfExtents, 0, 0, 0, 1, 1, 1, 1, 0x50,
                                0, 0, &meshVector338); // FUN_005a0db0
        }

        sprintf(name, "ItemName0%d", number);
        {
            Vector const namePosition = {
                base[0] + 0.256f,                
                (float)((double)rowY - (double)0.118f +
                                   (double)base[1]),                
                base[2]};
            CreateTextControl(name, "ItemName", &namePosition, nullptr, 0.27f, 0.04f, 1.5f, 0, 0,
                              0, 0); // FUN_005a0e30
        }

        // The row y computed here is reused for the "good deal" marker.
        sprintf(name, "ItemQuantity0%d", number);
        double const quantityOffset = (double)rowY - (double)0.148f; // DAT_005d14b0
        float const quantityRowY = (float)quantityOffset;
        {
            Vector const quantityPosition = {
                base[0] + 0.171f,                
                (float)(quantityOffset + (double)base[1]), base[2]};
            CreateTextControl(name, "ItemName", &quantityPosition, nullptr, 0.1f, 0.04f, 1.5f, 0,
                              0, IDS_TIP_QUANTITY, 0); // FUN_005a0e30
        }

        // Mount / unmount toggle (FUN_005a0fb0).
        sprintf(name, "EquipToggle%d", number);
        {
            Vector const togglePosition = {
                base[0] + 0.047000002f,                
                (float)((double)rowY - (double)0.11f +
                                   (double)base[1]),                
                base[2] + 0.001f};                               // DAT_005d1494
            Vector const toggleHalfExtents = {0.012f, 0.012f, 0.0f};
            CreateToggleButtonControl(name, "Interface\\neuronet\\inventory\\unmount.3db",
                                      "Interface\\neuronet\\inventory\\mount.3db", nullptr,
                                      nullptr, &togglePosition, nullptr, &toggleHalfExtents, 0, 0,
                                      0, 0, IDS_TIP_ITEM_IS_UNMOUNTED, IDS_TIP_ITEM_IS_MOUNTED);
        }

        // A horizontal cargo bar (FUN_005a1080) with the empty mesh path DAT_005c865c and the
        // colour DAT_00679bac for both states.
        sprintf(name, "ItemDamage%d", number);
        {
            Vector const damagePosition = {
                base[0] + 0.066999994f,                
                (float)((double)rowY - (double)0.158f +
                                   (double)base[1]),                
                base[2] + 0.001f};                               // DAT_005d1494
            Vector const damageHalfExtents = {0.03f, 0.003f, 0.0f};
            CreateCargoBarControl(name, "", &damagePosition, nullptr, &damageHalfExtents, 1, IDS_TIP_ITEM_HEALTH,
                                  g_NNPaletteGreen, g_NNPaletteGreen);
        }

        sprintf(name, "ItemPrice0%d", number);
        {
            Vector const pricePosition = {
                priceX + base[0],
                (float)((double)rowY - (double)0.152f +
                                   (double)base[1]),                
                base[2]};
            CreateTextControl(name, "ItemName", &pricePosition, nullptr, 0.12f, 0.04f, 1.5f, IDS_UNIT_SELL_PRICE,
                              2, IDS_UNIT_SELL_PRICE, 0); // FUN_005a0e30
        }

        if (m_Dealer != nullptr && m_Dealer->m_TradeMode == TRADE_MODE_COMMODITY)
        {
            sprintf(name, "ItemGoodDeal0%d", number);
            Vector const dealPosition = {base[0] + 0.365f, quantityRowY + base[1],                
                                         base[2] + 0.001f};                        // DAT_005d1494
            Vector const dealHalfExtents = {0.012f, 0.012f, 0.0f};
            Vector const dealVector338 = {0.0f, 0.0f, 0.0f};
            CreateStaticControl(name, "Interface\\NeuroNet\\Inventory\\INV_green_square.3db",
                                &dealPosition, nullptr, &dealHalfExtents, 0, 0, 0, 1, 0, 0, 1, 0, 0,
                                0, &dealVector338); // FUN_005a0db0
        }

        sprintf(name, "CargoMissionText%d", number);
        {
            Vector const missionPosition = {base[0] + 0.183f,                
                                            meshRowY + base[1], base[2]};
            m_CargoMissionText[row] = CreateTextControl(name, "ItemName", &missionPosition, nullptr,
                                                      0.17f, 0.04f, 1.5f, 0, 2, 0, 1);
        }
    }

    // FUN_005a10e0.
    if (ownWindow != 0)
    {
        Vector const infoOffset = {0.027f, 0.151f, 0.0f};
        CreateRichTextWin("InfoCard_Info", 0.36f, 0.31f, &infoOffset, true);
    }

    // FUN_005a17e0.
    {
        Vector const scrollPosition = {base[0] + 0.3989f, base[1] - 0.099f,                       
                                       base[2]};
        CreateUIScroll("Inventory_Scroll", &scrollPosition, 0.019f, 0.335f, 0, 5, 5, 0);
    }

    // FUN_005a0c90.
    Vector const filterHalfExtents = {0.017f, 0.017f, 0.0f};
    if (showFilters != 0)
    {
        float const filterY = filterBase[1] - 0.463f; // DAT_005d13b8
        Vector const weaponsPosition = {filterBase[0] + 0.226f, filterY, filterBase[2]};
        CreateButtonControl("Filter_Weapons", "Interface\\NeuroNet\\Inventory\\weaponsicon.3db",
                            nullptr, "ui_filter_select", nullptr, &weaponsPosition, nullptr,
                            &filterHalfExtents, 0, 1, 0, 0, IDS_TIP_WEAPONS, 0, 0);
        Vector const ammoPosition = {filterBase[0] + 0.26f, filterY, filterBase[2]};
        CreateButtonControl("Filter_Ammo", "Interface\\NeuroNet\\Inventory\\ammo.3db", nullptr,
                            "ui_filter_select", nullptr, &ammoPosition, nullptr, &filterHalfExtents,
                            0, 1, 0, 0, IDS_TIP_AMMUNITION, 0, 0);
        Vector const equipmentPosition = {filterBase[0] + 0.294f, filterY, filterBase[2]};
        CreateButtonControl("Filter_Equipment",
                            "Interface\\NeuroNet\\Inventory\\equipmenticon.3db", nullptr,
                            "ui_filter_select", nullptr, &equipmentPosition, nullptr,
                            &filterHalfExtents, 0, 1, 0, 0, IDS_TIP_EXTERNAL_EQUIPMENT, 0, 0);
        Vector const cargoBayPosition = {filterBase[0] + 0.33f, filterY, filterBase[2]};
        CreateButtonControl("Filter_CargoBay", "Interface\\NeuroNet\\Inventory\\cargobay.3db",
                            nullptr, "ui_filter_select", nullptr, &cargoBayPosition, nullptr,
                            &filterHalfExtents, 0, 1, 0, 0, IDS_TIP_INTERNAL_EQUIPMENT, 0, 0);
    }

    if (showCommodity != 0)
    {
        Vector const commodityPosition = {filterBase[0] + 0.364f, filterBase[1] - 0.463f,
                                          filterBase[2]};
        CreateButtonControl("Filter_Commodity", "Interface\\NeuroNet\\Inventory\\commodities.3db",
                            nullptr, "ui_filter_select", nullptr, &commodityPosition, nullptr,
                            &filterHalfExtents, 0, 1, 0, 0, IDS_TIP_COMMODITIES, 0, 0);
    }

    if (ownWindow != 0)
    {
        Vector const routePosition = {base[0] + 0.641f, base[1] - 0.455f, base[2]};
        Vector const routeHalfExtents = {0.146f, 0.026f, 0.0f};
        m_TradeRouteButton = CreateWireButtonControl("TradeRouteButton", "ui_item_select",
                                                   &routePosition, &routeHalfExtents, 0, 0, IDS_TIP_DISPLAY_KNOWN_TRADE_ROUTES,
                                                   0, 0); // +0x970
        Vector const routeTextPosition = {base[0] + 0.54f, base[1] - 0.433f, base[2]};
        m_TradeRouteText = CreateTextControl("TradeRouteText", "ButtonText", &routeTextPosition,
                                           nullptr, 0.201f, 0.06f, 1.6f, IDS_TRADE_ROUTES, 1, 0,
                                           1); // +0x96c
    }

    if (GetPlayerShipArchetypeIDRetail() != 0) // FUN_004c3e10
    {
        Vector const barPosition = {filterBase[0] + 0.0984f, filterBase[1] - 0.453f,
                                    filterBase[2]};
        Vector const fullHalfExtents = {0.06f, 0.014f, 0.0f};
        Vector const zeroVector = {0.0f, 0.0f, 0.0f};
        m_FullCargoBar = CreateStaticControl("Full_Cargobar",
                                           "Interface\\NeuroNet\\Inventory\\cargofull.3db",
                                           &barPosition, nullptr, &fullHalfExtents, 0, 0, 0, 1, 0, 0, 1,
                                           0, 0, 0, &zeroVector); // +0x4d0
        m_FullCargoBar->m_ToolTipIDs = 0x43b;                        // +0xcc, no null test
        m_EmptyCargoBar = CreateStaticControl("Empty_Cargobar",
                                            "Interface\\NeuroNet\\Inventory\\cargoempty.3db",
                                            &barPosition, nullptr, &zeroVector, 0, 0, 0, 1, 0, 0, 1, 0, 0,
                                            0, &zeroVector); // +0x4cc
        m_EmptyCargoBar->Hide();
        m_SelectedCargoBar = CreateStaticControl("SelectedCargobar",
                                               "Interface\\NeuroNet\\Inventory\\cargoselected.3db",
                                               &barPosition, nullptr, &zeroVector, 0, 0, 0, 1, 0, 0, 1, 0, 0,
                                               0, &zeroVector); // +0x4d4
        m_SelectedCargoBar->Hide();
        Vector const labelPosition = {filterBase[0] + 0.166f, filterBase[1] - 0.489f,
                                      filterBase[2]};
        m_CargoLabel = CreateTextControl("CargoLabel", "Normal", &labelPosition, nullptr, 0.26f,
                                       0.06f, 1.5f, IDS_CARGO_SPACE, 0, 0, 0); // +0x4dc
    }

    // FUN_005a1020, created hidden.
    {
        Vector const viewPosition = {base[0] + 0.25f, base[1] - 0.245f, base[2]}; // DAT_005c94f8
        Vector const rotSpeed = {0.0f, 0.0f, 0.0f};
        Vector const ypr = {0.0f, 0.0f, 0.0f};
        Vector const viewSize = {0.13f, -0.147f, 0.0f};
        unsigned const wireColor = 0xffffffff;
        CWinControl* const view = CreateShipViewControl(
            "ShipView_Control", &rotSpeed, &viewPosition, &ypr, &viewSize, nullptr, false, false,
            reinterpret_cast<unsigned const*>(g_HUDChromeColorRGBA), &wireColor);
        view->m_Flags = (unsigned char)(view->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    }

    if (GetPlayerShipArchetypeIDRetail() != 0) // FUN_004c3e10
    {
        if (ownWindow != 0)
        {
            Vector const titlePosition = {0.027f, 0.202f, 0.0f};
            m_InfoCardTitle = CreateTextControl("Infocard_Title", "SubHeader", &titlePosition, nullptr,
                                              0.364f, 0.016f, 1.4f, IDS_SHIP_INFOCARD, 1, 0, 1); // +0x944
        }
        else if (m_Dealer != nullptr && m_Dealer->m_TradeMode != TRADE_MODE_COMMODITY)
        {
            Vector const infoPosition = {0.478f, -0.424f, 0.388f};
            Vector const infoHalfExtents = {0.012f, 0.012f, 0.0f};
            CreateButtonControl("ShipView_Info", "Interface\\NeuroNet\\Inventory\\question.3db",
                                nullptr, "ui_open_infocard", nullptr, &infoPosition, nullptr,
                                &infoHalfExtents, 0, 1, 0, 0, IDS_TIP_VIEW_SHIP_INFOCARD, 0, 0);
        }
    }

    // No jettison controls while docked.
    if (GetClientLocationCurrentBase() != 0)
        return;

    // The result is not kept here.
    {
        Vector const jettisonPosition = {base[0] + 0.42f, base[1] - 0.076f, base[2]};
        Vector const jettisonHalfExtents = {0.014f, 0.014f, 0.0f};
        CreateButtonControl("JettisonButton", "Interface\\NeuroNet\\Inventory\\INV_dump.3db",
                            nullptr, "ui_item_select", nullptr, &jettisonPosition, nullptr,
                            &jettisonHalfExtents, 0, 1, 0, 0, IDS_TIP_JETTISON_CARGO, 0, 0);
    }

    // The jettison quantity panel, +0x91c..+0x938.
    {
        Vector const titlePosition = {base[0] + 0.62f, base[1] - 0.121f, base[2]};
        m_QuantityControl[0] = CreateTextControl("Inv_Jettison_Title", "SubHeader", &titlePosition,
                                               nullptr, 0.26f, 0.016f, 1.4f, IDS_JETTISON_HOW_MANY, 1, 0,
                                               0); // +0x91c
    }
    {
        Vector const sliderPosition = {base[0] + 0.494f, base[1] - 0.182f, base[2]};
        CUIScroll* const slider = CreateUIScroll("JettisonQuantitySlider", &sliderPosition, 0.253f,
                                                0.019f, 0, 5, 1, 1);
        m_QuantityControl[1] = slider; // +0x920
        slider->SetStepMode(true);   // +0x3b4 = 1, no null test
        slider->SetPageField(1.0f);  // +0x3cc = 1.0f
    }
    {
        Vector const textPosition = {base[0] + 0.706f, base[1] - 0.258f, base[2]};
        m_QuantityControl[2] = CreateTextControl("JettisonQuantityText", "Normal", &textPosition,
                                               nullptr, 0.384f, 0.06f, 1.6f, IDS_QUANTITY, 0, 0,
                                               0); // +0x924
    }
    {
        Vector const editPosition = {base[0] + 0.864f, base[1] - 0.258f, base[2]};
        m_QuantityControl[3] = CreateEditControl("JettisonQuantityEdit", "Normal", &editPosition,
                                               nullptr, 0.384f, 0.06f, 1.6f, 0, 0,
                                               0); // FUN_005a0e90, +0x928
        m_QuantityControl[3]->SetProperty(EDIT_PROP_EDITABLE, 1, 8);
        m_QuantityControl[3]->SetProperty(EDIT_PROP_DIGITS_ONLY, 1, 0);
    }
    Vector const jettisonButtonHalfExtents = {0.104f, 0.026f, 0.0f};
    {
        Vector const cancelPosition = {base[0] + 0.621f, base[1] - 0.319f, base[2]};
        m_QuantityControl[4] = CreateWireButtonControl("JettisonCancelButton", "ui_item_select",
                                                     &cancelPosition, &jettisonButtonHalfExtents, 0,
                                                     0, IDS_TIP_DONT_JETTISON_THIS_ITEM, 0, 0); // +0x92c
        Vector const cancelTextPosition = {base[0] + 0.52f, base[1] - 0.297f, base[2]};
        m_QuantityControl[5] = CreateTextControl("JettisonCancelText", "ButtonText",
                                               &cancelTextPosition, nullptr, 0.201f, 0.06f, 1.6f,
                                               IDS_DIALOG_CANCEL, 1, 0, 1); // +0x930
    }
    {
        Vector const acceptPosition = {base[0] + 0.621f, base[1] - 0.391f, base[2]};
        m_QuantityControl[6] = CreateWireButtonControl("JettisonAcceptButton", "ui_item_select",
                                                     &acceptPosition, &jettisonButtonHalfExtents, 0,
                                                     0, IDS_TIP_JETTISON_THIS_ITEM, 0, 0); // +0x934
        Vector const acceptTextPosition = {base[0] + 0.52f, base[1] - 0.369f, base[2]};
        m_QuantityControl[7] = CreateTextControl("JettisonAcceptText", "ButtonText",
                                               &acceptTextPosition, nullptr, 0.201f, 0.06f, 1.6f,
                                               IDS_JETTISON, 1, 0, 1); // +0x938
    }
    m_JettisonQuantity = 1;
    m_JettisonMaxQuantity = 100;
    ShowQuantityControls(false); // FUN_004795f0(0)
}

// The quad block NN_Inventory's Draw inlines twice (0x00479a64 and 0x00479bd5): a shaded quad
// in Bar's frame (Win3D +0x3c orientation, +0x60 + +0xa8 position) from x = X to x = -HalfX.
static void NNInventoryDrawBarQuad(CWinControl const* bar, float x, float halfX, float halfY)
{
    float frame[12];
    float const* const barOrientation = &bar->m_Orientation.e[0][0];
    for (int index = 0; index < 9; ++index)
        frame[index] = barOrientation[index];
    frame[9] = bar->m_Offset.x + bar->m_Position.x;
    frame[10] = bar->m_Offset.y + bar->m_Position.y;
    frame[11] = bar->m_Offset.z + bar->m_Position.z;
    Win3DBindModelview(nullptr, reinterpret_cast<Transform const*>(frame)); // FUN_00422690(0, &Transform)
    Win3DDisable(WIN3D_TEXTURE2D);          // FUN_00421ed0(0xde1)
    Win3DEnable(WIN3D_BLEND);               // FUN_00421dd0(0xbe2)
    Win3DSetBlendFunc(2, 4);                // FUN_004220c0
    Win3DColor4Ub(0, 0, 0, 0x0a);           // FUN_00421b70
    Win3DBegin(WIN3D_QUADS);                // FUN_00421670(8)
    Win3DVertex3f(x, halfY, 0.001f);        // FUN_00421cc0
    Win3DVertex3f(x, -halfY, 0.001f);
    Win3DVertex3f(-halfX, -halfY, 0.001f);
    Win3DVertex3f(-halfX, halfY, 0.001f);
    Win3DEnd();                             // FUN_00421690
}

void CNNInventory::Draw()
{
    // FUN_00479700 (slot 13).
    if (GetGameOption(GAME_OPT_HUD) == 0) // FUN_005792b0(10)
        return;
    if (m_NeedBind != 0)
        return;

    int hoverRow = -1;
    if (m_HoverIndex >= 0)
    {
        hoverRow = m_HoverIndex - m_FirstRow;
        if (hoverRow < 0 || hoverRow >= NN_INVENTORY_ROWS)
            hoverRow = -1;
    }
    int selectedRow = -1;
    if (m_SelectedIndex >= 0)
    {
        selectedRow = m_SelectedIndex - m_FirstRow;
        if (selectedRow < 0 || selectedRow >= NN_INVENTORY_ROWS)
            selectedRow = -1;
    }

    // Draw layer (+0x70): 1 for the hovered row's controls, 2 for the selected row's.
    for (CWin3D* child = childHead; child != nullptr; child = child->nextSibling)
    {
        child->m_DrawLayer = 0;
        if (hoverRow >= 0)
        {
            CWinControl* const asControl = child->AsWinControl(); // slot 2
            if (asControl == m_ItemButton[hoverRow] || asControl == m_ItemView[hoverRow]
                || asControl == m_ItemDamage[hoverRow] || asControl == m_EquipToggle[hoverRow]
                || asControl == m_ItemMesh[hoverRow])
            {
                child->m_DrawLayer = 1;
            }
        }
        if (selectedRow < 0)
            continue;

        CWinControl* const asControl = child->AsWinControl(); // slot 2
        if (asControl == m_ItemButton[selectedRow] || asControl == m_ItemView[selectedRow]
            || asControl == m_ItemDamage[selectedRow] || asControl == m_EquipToggle[selectedRow]
            || asControl == m_ItemMesh[selectedRow])
        {
            child->m_DrawLayer = 2;
        }
    }

    WireControlsJoinColumn(m_ItemButton, NN_INVENTORY_ROWS); // FUN_005a4b50
    WireControlsJoinColumn(m_ItemView, NN_INVENTORY_ROWS);
    CWinControl::Draw(); // FUN_005a0760

    if (m_EmptyCargoBar == nullptr || m_FullCargoBar == nullptr || m_SelectedCargoBar == nullptr)
        return;

    // The volume the dealer's offer (dealer +0x390 times +0x988) frees (+0x910) or, with
    // nothing selected, would take.
    int offerVolume = 0;
    if (m_HoveredCargoVolume == 0 && m_Dealer != nullptr && m_Dealer->m_TransferItemArchID != 0)
    {
        Archetype::CEquipmentArchetype* const offer = Archetype::GetEquipment(m_Dealer->m_TransferItemArchID);
        if (offer != nullptr)
        {
            if (m_SelectedIndex != -1)
            {
                // ftol of the extended product; the port forms it in double.
                m_HoveredCargoVolume = (int)((double)m_Dealer->m_Quantity *
                                            (double)offer->m_Volume);
                if (m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT)
                {
                    EquipDesc* const item = GetSelectedItem(); // FUN_0047e790
                    if (m_DealerMode != 0 || (item != nullptr && item->m_Equipped))
                        m_HoveredCargoVolume = 0;
                }
            }
            else
            {
                m_HoveredCargoVolume = 0;
                if (m_PendingMountHardpoint.m_Value[0] == '\0')
                {
                    offerVolume = (int)((double)m_Dealer->m_Quantity *
                                                   (double)offer->m_Volume);
                }
                if (m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT)
                    offerVolume = 0;
            }
        }
    }

    // The free fraction stays on the x87 stack for the next block, hence double.
    float capacity = 0.0f;
    float used = 0.0f;
    m_Ship.GetCargoCapacityAndUsed(&capacity, &used);
    float fill = 0.0f;
    float offered = 0.0f;
    double free = 0.0;
    if (capacity > 0.0f) // skipped at <= 0 or unordered
    {
        float const inverse = 1.0f / capacity;
        free = ((double)capacity - (double)used) *
               (double)inverse;
        fill = (float)((double)m_HoveredCargoVolume * (double)inverse);
        offered = (float)((double)offerVolume *
                                     (double)inverse);
    }

    CWinControl* bar = m_FullCargoBar;
    float const halfX = bar->m_HalfExtents.x;
    float const halfY = bar->m_HalfExtents.y;
    float const width = halfX + halfX;
    float right = (float)((double)halfX -
                                     (double)width * free);
    float split = 0.0f;

    bool drawFirst = true;
    if (m_HoveredCargoVolume > 0)
    {
        if (fill < 0.025f) // DAT_005d15b4; unordered keeps Fill
            fill = 0.025f;
        split = (float)((double)right -
                                   (double)width * (double)fill);
    }
    else if (offerVolume <= 0)
    {
        drawFirst = false;
    }
    else
    {
        split = right;
        right = (float)((double)width * (double)offered +
                                   (double)right);
    }

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    if (drawFirst)
    {
        pipe->SetRenderState(D3DRS_ZENABLE, 1);
        pipe->SetRenderState(D3DRS_ZFUNC, 8);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
        NNInventoryDrawBarQuad(bar, split, halfX, halfY);
        pipe->SetRenderState(D3DRS_ZFUNC, 4);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);
        bar = m_SelectedCargoBar;
        DALib::g_Renderer->RenderInstance(Win3DGetCamera(), bar->m_MeshHolder.m_EngineInstance, 1.0f, 0, nullptr,
                               nullptr); // IRenderer2 +0x1c, &DAT_0067dbf8
    }

    // The second quad uses the selected bar's frame when the first was drawn, else the full one's.
    pipe->SetRenderState(D3DRS_ZENABLE, 1);
    pipe->SetRenderState(D3DRS_ZFUNC, 8);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
    NNInventoryDrawBarQuad(bar, right, halfX, halfY);
    pipe->SetRenderState(D3DRS_ZFUNC, 4);
    DALib::g_Renderer->RenderInstance(Win3DGetCamera(), m_EmptyCargoBar->m_MeshHolder.m_EngineInstance, 1.0f, 0,
                           nullptr, nullptr);
}

// The byte several NN_Inventory methods compute before FUN_004c6a50 (e.g. 0x0047e112,
// 0x0047f945): true unless the window sits next to a dealer in trade mode 1.
static bool NNInventoryShowFlag(CNNDealer const* dealer)
{
    return dealer == nullptr || dealer->m_TradeMode == TRADE_MODE_SHIP || dealer->m_TradeMode == TRADE_MODE_EQUIPMENT;
}

intptr_t CNNInventory::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // FUN_00479d10 (RET 0xc). A switch over 0x13..0x4f (byte table 0x0047acdc); WinControl's
    // slot 42 is never called. Every case that does not return by itself falls into the
    // dealer block after the switch (caseD_14, 0x0047abce), which returns 0.
    switch (msg)
    {
    case WIN_NOTIFY_TOOL_TIP:
    {
        // A child asks for its tooltip.
        CWinControl* const control = reinterpret_cast<CWinControl*>(a);
        if (control == m_FullCargoBar)
        {
            float capacity = 0.0f;
            float used = 0.0f;
            m_Ship.GetCargoCapacityAndUsed(&capacity, &used); // FUN_004c63e0
            GetIDsStringWWithRawFallback(IDS_CARGO_SPACE_AVAILABLE_FORMAT, m_ToolTipFormat, 0xff);
            int const free = (int)((double)capacity - used); // ftol
            int const total = (int)capacity;                             // ftol
            swprintf(m_ToolTipText, 0xff, m_ToolTipFormat, free, total);

            ToolTipHoverInfo info;
            ToolTipHoverInit(&info);
            ToolTipHoverSetCaption(&info, m_ToolTipText);
            info.m_IDsAlt = 0x43b;
            info.m_IDs = 0x43b;
            // IEngine slot 40 (+0xa0): 3x4 transform, floats 9..11 the position.
            const Transform* const transform =
                DALib::g_Engine->GetInstanceTransform(m_FullCargoBar->m_MeshHolder.m_EngineInstance);
            info.m_WorldPos[0] = transform->translation.x;
            info.m_WorldPos[1] = transform->translation.y;
            info.m_WorldPos[2] = transform->translation.z;
            info.m_HalfExtents[0] = m_FullCargoBar->m_HalfExtents.x;
            info.m_HalfExtents[1] = m_FullCargoBar->m_HalfExtents.y;
            info.m_HalfExtents[2] = m_FullCargoBar->m_HalfExtents.z;
            info.m_Live = 1;
            NNToolTipFeedHover(&info); // FUN_004be370
            return 1; // ~ToolTipHoverInfo
        }

        // An item button; anything else returns 0 without the dealer block.
        int row = 0;
        for (; row < NN_INVENTORY_ROWS; ++row)
        {
            if (control == m_ItemButton[row])
                break;
        }
        if (row == NN_INVENTORY_ROWS)
            return 0;
        CWinControl* const toggle = m_EquipToggle[row];
        if (toggle == nullptr || (toggle->m_Flags & WIN3D_VISIBLE) == 0)
            return 0;
        if (control->m_ToolTipIDs == 0)
            return 0;

        // Retail does not initialise State before the toggle's slot 42 0x2f writes it.
        int state = 0;
        toggle->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
        GetIDsStringWWithRawFallback((unsigned)control->m_ToolTipIDs, g_NNTextScratchB,
                                     g_NNTextScratchCapacity);
        GetIDsStringWWithRawFallback(state != 0 ? 0x52a : 0x52b, g_NNTextScratchA,
                                     g_NNTextScratchCapacity);
        wcscat(g_NNTextScratchB, g_NNTextScratchA);

        // Keyed by the button, at its wire centre (+0x350).
        ToolTipHoverInfo info;
        ToolTipHoverInit(&info);
        ToolTipHoverSetCaption(&info, g_NNTextScratchB);
        info.m_IDsAlt = (int)reinterpret_cast<intptr_t>(control);
        info.m_IDs = 0;
        CWireStaticControl const* const wire = static_cast<CWireStaticControl const*>(m_ItemButton[row]);
        info.m_WorldPos[0] = wire->m_WireCenter.x;
        info.m_WorldPos[1] = wire->m_WireCenter.y;
        info.m_WorldPos[2] = wire->m_WireCenter.z;
        info.m_HalfExtents[0] = m_ItemButton[row]->m_HalfExtents.x;
        info.m_HalfExtents[1] = m_ItemButton[row]->m_HalfExtents.y;
        info.m_HalfExtents[2] = m_ItemButton[row]->m_HalfExtents.z;
        info.m_Live = 1;
        NNToolTipFeedHover(&info); // FUN_004be370
        return 1; // ~ToolTipHoverInfo
    }

    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
    {
        // The mouse enters (0x2c) or leaves (0x2d) a control of a row; the row's button and view
        // (other than the sender) get the same message.
        CWinControl* const control = reinterpret_cast<CWinControl*>(a);
        int row = 0;
        for (; row < NN_INVENTORY_ROWS; ++row)
        {
            if (control == m_ItemButton[row] || control == m_ItemView[row] ||
                control == m_ItemGoodDeal[row] || control == m_ItemDamage[row] ||
                control == m_EquipToggle[row])
                break;
        }
        if (row == NN_INVENTORY_ROWS)
            break;
        if (msg == WIN_NOTIFY_UNHIGHLIGHT)
        {
            if (m_HoverIndex == m_FirstRow + row)
                m_HoverIndex = -1;
        }
        else
        {
            m_HoverIndex = m_FirstRow + row;
        }
        if (control != m_ItemButton[row])
            m_ItemButton[row]->SetProperty(msg, 0, 0);
        if (control != m_ItemView[row])
            m_ItemView[row]->SetProperty(msg, 0, 0);
        break;
    }

    case WIN_NOTIFY_SHIP_VIEW_PICK:
        // The ship view picked an instance.
        SelectHardpoint(m_Ship.m_ShipView->GetHardpointOfInstance((long)a)); // FUN_00585e20
        if (m_Dealer != nullptr)
            m_Dealer->ClearSelection();
        break;

    case WIN_NOTIFY_SHIP_VIEW_DROP:
    {
        // An item dropped on hardpoint A (docked only).
        if (!IsPlayerDockedRetail()) // FUN_004c4810
            break;
        CacheString hardpoint;
        hardpoint.m_Value = StringAlloc(reinterpret_cast<char const*>(a), false);
        if (m_Dealer != nullptr && m_Dealer->GetSelectedItem() != nullptr)
        {
            // The dealer's selected item, mounted straight from the dealer.
            EquipDesc* const item = m_Dealer->GetSelectedItem();
            if (item == nullptr)
                break;
            m_Ship.m_ShipView->CollectHPTypes(hardpoint.m_Value); // FUN_00586560
            int const filter = NNItemFilterMode(item->m_ArchID);
            int group = 0;
            if (filter == NN_FILTER_WEAPONS)
                group = 0;
            else if (filter == NN_FILTER_EQUIPMENT)
                group = 1;
            else
                break;
            if (!m_Ship.m_ShipView->HasHPTypeGroup(group)) // FUN_00586800
                break;
            if (m_Ship.MountItem(item, &hardpoint, 0, true)) // FUN_004c6530
                m_Dealer->m_Ship.RemoveItem(item, 0);          // FUN_004c6430
            ClearSelection();
            m_Dealer->ClearSelection();
            break;
        }

        // This window's selected item moves to the hardpoint.
        if (GetSelectedItem() == nullptr)
            break;
        EquipDesc* const item = GetSelectedItem();
        if (item == nullptr)
            break;
        m_Ship.m_ShipView->CollectHPTypes(hardpoint.m_Value); // FUN_00586560
        int const filter = NNItemFilterMode(item->m_ArchID);
        int group = 0;
        if (filter == NN_FILTER_WEAPONS)
            group = 0;
        else if (filter == NN_FILTER_EQUIPMENT)
            group = 1;
        else
            break;
        if (!m_Ship.m_ShipView->HasHPTypeGroup(group)) // FUN_00586800
            break;
        m_Ship.SetItemHardpoint(item, hardpoint.m_Value); // FUN_004c6910
        if ((m_Dealer == nullptr || m_Dealer->m_TradeMode != TRADE_MODE_SHIP) && IsPlayerDockedRetail())
        {
            ReqPlayerEquipmentRetail(&m_Ship.m_Loadout); // FUN_004c4040
            CObjectShip* const gfShip = GFObjectShip();
            if (gfShip != nullptr)
            {
                gfShip->SetEquipment(&m_Ship.m_Loadout);
                gfShip->RebuildModel();
            }
        }
        ClearSelection();
        break;
    }

    case INV_PROP_SHOW_SHIP_PACKAGE:
        if (m_Dealer != nullptr)
            m_Dealer->ShowShipPackage((unsigned)a); // FUN_00483d40
        break;

    case INV_PROP_SET_TRADE_MODE:
        if (m_Dealer != nullptr)
        {
            m_Dealer->m_TradeMode = (int)a;
            m_Dealer->m_Field980 = 1;
        }
        break;

    case INV_PROP_OPEN:
    {
        // Open the window: A / B are the result callback's argument and function.
        int const tradeMode = (m_Dealer != nullptr) ? m_Dealer->m_TradeMode : TRADE_MODE_NONE;
        if (m_Dealer != nullptr)
        {
            m_Field4e4 = 1;
            m_Dealer->m_TradeMode = tradeMode;
            m_Dealer->ProcessMessage(WIN_MSG_SHOW, 0, 0);
        }
        m_NoTransaction = 1;
        m_ResultArg = reinterpret_cast<void*>(a);
        m_ResultFn = reinterpret_cast<NNInventoryResultFn>(b);
        if (tradeMode == TRADE_MODE_COMMODITY)
            SetMode(NN_FILTER_COMMODITY, true);
        else if (tradeMode == TRADE_MODE_SHIP || tradeMode == TRADE_MODE_EQUIPMENT)
            SetMode(NN_FILTER_WEAPONS, true);

        m_SavedLoadout.m_Items.clear();
        EquipDescList& playerList = GetPlayerEquipDescListRetail(); // FUN_004c4060
        if (&m_SavedLoadout != &playerList)
            m_SavedLoadout = playerList;

        m_Ship.m_ShipArchID = GetPlayerShipArchetypeIDRetail(); // FUN_004c3e10
        m_Ship.LoadShip(&GetPlayerEquipDescListRetail(), 1);   // FUN_004c62b0
        // Retail then calls FUN_0053e4a0(+0x4e2) on +0x330, an empty `RET 4`.

        // The dealer's +0x364..+0x37c.
        if (m_Dealer != nullptr)
        {
            m_TransferItemButton = m_Dealer->m_TransferItemButton;
            m_TransferItemView = m_Dealer->m_TransferItemView;
            m_TransferItemMesh = m_Dealer->m_TransferItemMesh;
            m_TransferItemName = m_Dealer->m_TransferItemName;
            m_TransferItemDamage = m_Dealer->m_TransferItemDamage;
            m_TransferItemPrice = m_Dealer->m_TransferItemPrice;
            m_TransferItemGoodDeal = m_Dealer->m_TransferItemGoodDeal;
        }
        RefreshItemList(&m_Ship.m_Loadout, 0, 1); // FUN_0047d2f0
        if (GetParent() != nullptr)
            HUDPostCommand(USER_INVENTORY, 0); // FUN_005763b0
        break;
    }

    case WIN_NOTIFY_EDIT_CHANGED:
    {
        // The quantity edit's text changed.
        wchar_t const* const text = reinterpret_cast<wchar_t const*>(a);
        if (text == nullptr)
        {
            m_QuantityControl[1]->SetProperty(SCROLL_PROP_SET_VALUE, 1, 0);
            break;
        }
        int value = 0;
        swscanf(text, L"%d", &value);
        if (value < 1)
            m_JettisonQuantity = 1;
        else if (value > m_JettisonMaxQuantity)
            m_JettisonQuantity = m_JettisonMaxQuantity;
        else
            m_JettisonQuantity = value;
        swprintf(m_ToolTipText, 0xff, L"%d", m_JettisonQuantity); // PTR_DAT_005d0ec4
        if (_wcsicmp(text, m_ToolTipText) != 0)
            m_QuantityControl[3]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
        m_QuantityControl[1]->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)m_JettisonQuantity, 0);
        break;
    }

    case WIN_NOTIFY_SCROLL_VALUE:
    {
        // A slider moved: the list scroll or the quantity slider.
        CWinControl* const slider = reinterpret_cast<CWinControl*>(a);
        if (slider == m_InventoryScroll)
        {
            m_FirstRow = (int)b;
            break;
        }
        if (slider != m_QuantityControl[1])
            break;

        m_JettisonQuantity = (int)b;
        if (m_JettisonQuantity < 0)
            m_JettisonQuantity = 0;
        swprintf(m_ToolTipText, 0xff, L"%d", m_JettisonQuantity);
        m_QuantityControl[3]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
        break;
    }

    case 0x1a:
    case WIN_NOTIFY_CLICK:
    {
        // A click.
        CWinControl* const control = reinterpret_cast<CWinControl*>(a);
        if (control == m_CloseButton)
        {
            NNMainButtonOnModalOpen(); // FUN_0045a460
            return 1;
        }
        if (control == m_TradeRouteButton)
        {
            if (m_Mode != NN_FILTER_COMMODITY || m_SelectedIndex == -1)
                return 1;

            EquipDesc* const item = GetSelectedItem();
            if (item == nullptr)
                return 1;

            unsigned const archID = item->m_ArchID;
            NNMainButtonOnModalOpen(); // FUN_0045a460
            WinFactoryCreate("NN_CommodityByBase", "NN_CommodityByBase", nullptr,
                             reinterpret_cast<void*>((uintptr_t)archID));
            return 1;
        }
        if (control == m_QuantityControl[4])
        {
            ShowQuantityControls(false);
            return 1;
        }
        if (control == m_QuantityControl[6])
        {
            // Jettison the chosen quantity. The item is not null-tested.
            ShowQuantityControls(false);
            if (m_SelectedIndex == -1 || m_JettisonLocked != 0)
                return 1;

            EquipDesc* const item = GetSelectedItem();
            if (item->m_Equipped)
                return 1;

            IObjRW* const player = GetPlayerObjRW(); // FUN_0054baf0
            if (player != nullptr)
            {
                static_cast<IObjAffect*>(player)->JettisonCargo(item->m_ID, m_JettisonQuantity,
                                                          (int)GetPlayerConnectionID());
                m_JettisonCooldown = 1.0f;
                NNVoiceEnqueue(g_NNVoiceCargoJettisonedID, 0);
            }
            return 1;
        }

        for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
        {
            if (control == m_ItemButton[row] || control == m_ItemView[row] ||
                control == m_ItemGoodDeal[row])
            {
                SelectRow(row, 1);
                m_ShowShipInfoCard = 0;
                if (m_Dealer != nullptr)
                    m_Dealer->ClearSelection();
                break;
            }
            if (control != m_EquipToggle[row])
                continue;

            SelectRow(row, 1);
            int state = 0; // retail: uninitialised until slot 42 0x2f writes it
            m_EquipToggle[row]->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
            EquipDesc* const item = GetSelectedItem();
            if (item != nullptr)
                ToggleEquip(item, state); // FUN_0047f720
            break;
        }

        if (control == m_FilterCargoBay)
            SetMode(NN_FILTER_CARGO_BAY, true);
        else if (control == m_FilterWeapons)
            SetMode(NN_FILTER_WEAPONS, true);
        else if (control == m_FilterEquipment)
            SetMode(NN_FILTER_EQUIPMENT, true);
        else if (control == m_FilterCommodity)
            SetMode(NN_FILTER_COMMODITY, true);
        else if (control == m_FilterAmmo)
            SetMode(NN_FILTER_AMMO, true);
        else if (control == m_JettisonButton)
            JettisonSelected(); // FUN_0047e650
        else if (control == m_Ship.m_InfoText)
        {
            SelectRow(-1, 1);
            m_ShowShipInfoCard = 1;
        }
        break;
    }

    default:
        break;
    }

    // The shared tail (0x0047abce): a ship dealer (trade mode 2) with a ship view shows this
    // window's selected item on its own ship too.
    if (m_Dealer == nullptr || m_Dealer->m_TradeMode != TRADE_MODE_SHIP || m_Dealer->m_Ship.m_ShipView == nullptr ||
        GetSelectedItem() == nullptr)
        return 0;

    EquipDesc* const item = GetSelectedItem();
    m_Dealer->ClearSelection();
    m_Dealer->m_Ship.m_ShipView->SelectEquipDesc(item, true); // FUN_00585d20
    m_Dealer->m_Ship.m_ShipView->SelectInstance(m_Ship.m_ShipView->m_SelInstance, false,
                                          (int)item->m_ArchID); // FUN_00585bd0
    return 0;
}

void CNNInventory::SelectRow(int row, int unused)
{
    // FUN_0047e0e0 (RET 8).
    (void)unused;
    ShowQuantityControls(false);
    if (row == -1)
    {
        m_FirstRow = 0;
        if (m_InventoryScroll != nullptr)
            m_InventoryScroll->SetProperty(SCROLL_PROP_SET_VALUE, 0, 0);
    }
    bool const flag = NNInventoryShowFlag(m_Dealer);
    m_SelectedItem = nullptr;
    m_SelectedIndex = m_FirstRow + row;

    if (m_Dealer != nullptr)
    {
        int count = 1;
        EquipDesc* const selected = GetSelectedItem();
        if (selected != nullptr)
            count = selected->m_Count;
        CNNDealer* const partner = m_Dealer;
        if (count > 1)
            partner->m_QuantitySlider->SetProperty(SCROLL_PROP_SET_RANGE, 1, (uintptr_t)count);
        partner->m_Quantity = count;
        partner->m_QuantitySlider->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)count, 0);
        swprintf(partner->m_ToolTipText, 0xff, L"%d", partner->m_Quantity); // PTR_DAT_005d0ec4
        partner->m_QuantityEdit->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(partner->m_ToolTipText), 0);
    }

    EquipDesc* const item = GetSelectedItem();
    m_Ship.ShowItem(item, flag, item != nullptr ? NNItemFilterMode(item->m_ArchID) : NN_FILTER_NONE);

    // Retail clears +0x4e8 / +0x4ec a second time after ClearSelection.
    if (m_Dealer != nullptr)
    {
        m_Dealer->ClearSelection();
        m_Dealer->m_ShownInfoArchID = 0;
        m_Dealer->m_ShownInfoIDs = 0;
    }
}

void CNNInventory::SelectHardpoint(char const* name)
{
    // FUN_0047e270 (RET 4).
    if (name == nullptr)
        return;
    if (m_Dealer != nullptr && m_Dealer->m_TradeMode == TRADE_MODE_COMMODITY)
        return;

    m_SelectedIndex = 0;
    m_SelectedItem = nullptr;
    ShowQuantityControls(false);
    EquipDesc* const first = GetSelectedItem();
    if (first != nullptr && _stricmp(first->m_Hardpoint, name) == 0) // DACOM stricmp
    {
        m_Ship.ShowItem(first, NNInventoryShowFlag(m_Dealer), NNItemFilterMode(first->m_ArchID));
        return;
    }

    int const savedFirstRow = m_FirstRow;
    int const savedIndex = m_SelectedIndex;
    EquipDesc* const savedItem = first;
    int const savedMode = m_Mode;
    m_Ship.m_ShipView->CollectHPTypes(name); // FUN_00586560
    if (m_Ship.m_ShipView->HasHPTypeGroup(0)) // FUN_00586800
        SetMode(NN_FILTER_WEAPONS, true);
    else if (m_Ship.m_ShipView->HasHPTypeGroup(1))
        SetMode(NN_FILTER_EQUIPMENT, true);
    else if (m_Ship.m_ShipView->HasHPType(1)) // FUN_00586510
        SetMode(NN_FILTER_CARGO_BAY, true);

    // Walk the list page by page; stop after a page whose last row is empty.
    SelectRow(-1, 1);
    m_FirstRow = 0;
    EquipDesc* found = nullptr;
    do
    {
        for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
        {
            SelectRow(row, 1);
            found = GetSelectedItem();
            if (found != nullptr && _stricmp(found->m_Hardpoint, name) == 0)
            {
                if (m_InventoryScroll != nullptr)
                    m_InventoryScroll->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)m_FirstRow, 0);
                return;
            }
        }
        ++m_FirstRow;
    } while (found != nullptr);

    m_FirstRow = savedFirstRow;
    m_SelectedIndex = savedIndex;
    m_SelectedItem = savedItem;
    m_Mode = savedMode;
}

void CNNInventory::JettisonSelected()
{
    // FUN_0047e650. The selected item is not null-tested.
    if (m_SelectedIndex == -1)
        return;
    if (m_JettisonLocked != 0)
        return;
    EquipDesc* item = GetSelectedItem();
    if (item->m_Equipped)
        return;
    m_JettisonQuantity = 1;
    m_JettisonMaxQuantity = item->m_Count;
    if (m_JettisonMaxQuantity != 1)
    {
        ShowQuantityControls(true);
        m_QuantityControl[1]->SetProperty(SCROLL_PROP_SET_RANGE, 1, (uintptr_t)m_JettisonMaxQuantity);
        m_QuantityControl[1]->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)m_JettisonQuantity, 0);
        swprintf(m_ToolTipText, 0xff, L"%d", m_JettisonQuantity); // PTR_DAT_005d0ec4
        m_QuantityControl[3]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
        return;
    }

    // A single item goes at once (the conditions are tested again).
    ShowQuantityControls(false);
    if (m_SelectedIndex == -1)
        return;
    if (m_JettisonLocked != 0)
        return;
    item = GetSelectedItem();
    if (item->m_Equipped)
        return;
    IObjRW* const player = GetPlayerObjRW(); // FUN_0054baf0
    if (player == nullptr)
        return;
    static_cast<IObjAffect*>(player)->JettisonCargo(item->m_ID, m_JettisonQuantity,
                                              (int)GetPlayerConnectionID());
    m_JettisonCooldown = 1.0f;
    NNVoiceEnqueue(g_NNVoiceCargoJettisonedID, 0);
}

void CNNInventory::ToggleEquip(EquipDesc* item, int state)
{
    // FUN_0047f720 (RET 8).
    int filter = NN_FILTER_WEAPONS; // only read on the hardpoint path
    bool hardpointItem = false;
    if (item != nullptr)
    {
        filter = NNItemFilterMode(item->m_ArchID);
        hardpointItem = (filter == NN_FILTER_WEAPONS || filter == NN_FILTER_EQUIPMENT);
    }

    if (!hardpointItem)
    {
        // An item without a hardpoint (Item is not null-tested here). In a dealer's trade mode 3
        // every change goes through the server (FUN_004c4540).
        bool const throughServer = m_Dealer != nullptr && m_Dealer->m_TradeMode == TRADE_MODE_EQUIPMENT;
        if (state != 0)
        {
            if (throughServer)
            {
                ReqModifyPlayerEquipRetail(item->m_ID, &item->GetHardpoint(), item->m_Count,
                                           item->m_Health, false);
                return;
            }
            item->SetEquipped(false);
            return;
        }

        // Equip Item alone: every other item of its class comes off.
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(item->m_ArchID);
        if (arch != nullptr)
        {
            Archetype::AClassType const aClassType = arch->GetClassType();
            for (std::list<EquipDesc>::iterator it = m_Ship.m_Loadout.m_Items.begin();
                 it != m_Ship.m_Loadout.m_Items.end(); ++it)
            {
                EquipDesc* const other = &*it;
                if (other == item)
                    continue;
                Archetype::CEquipmentArchetype* const otherArch = Archetype::GetEquipment(other->m_ArchID);
                if (otherArch == nullptr)
                    continue;
                if (otherArch->GetClassType() != aClassType)
                    continue;
                if (m_Dealer != nullptr && m_Dealer->m_TradeMode == TRADE_MODE_EQUIPMENT)
                    ReqModifyPlayerEquipRetail(other->m_ID, &other->GetHardpoint(), other->m_Count,
                                               other->m_Health, false);
                else
                    other->SetEquipped(false);
            }
        }
        if (m_Dealer != nullptr && m_Dealer->m_TradeMode == TRADE_MODE_EQUIPMENT)
        {
            ReqModifyPlayerEquipRetail(item->m_ID, &item->GetHardpoint(), item->m_Count, item->m_Health,
                                       true);
            return;
        }
        item->SetEquipped(true);
        return;
    }

    // Weapons and equipment.
    m_FocusEquipID = item->m_ID;
    if (state != 0)
    {
        // Into the cargo bay, when the hold has room for it.
        float volume = 0.0f;
        if (item->m_ArchID != 0)
        {
            Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(item->m_ArchID);
            if (arch != nullptr)
                volume = arch->m_Volume; // +0x5c
        }
        int count = item->m_Count;
        if (count < 1)
            count = 1;
        float capacity = 0.0f;
        float used = 0.0f;
        m_Ship.GetCargoCapacityAndUsed(&capacity, &used); // FUN_004c63e0
        // 64-bit ftol on both sides, compared unsigned.
        unsigned const need =
            (unsigned)(long long)((double)count * volume);
        unsigned const free = (unsigned)(
            (long long)((double)capacity - used));
        if (need > free)
        {
            NNVoiceEnqueue(g_NNVoiceInsufficientCargoSpaceID, 0);
            return;
        }

        PlayOrRewindUISoundSlot(UI_SOUND_EQUIP_DETACH); // FUN_005645c0
        if (filter == NN_FILTER_WEAPONS)
            g_WeaponGroups.RemoveHardpoint(item->m_Hardpoint); // FUN_004f6380
        item->MakeInternal();
        item->SetEquipped(false);
        m_Ship.ShowItem(item, NNInventoryShowFlag(m_Dealer), NNItemFilterMode(item->m_ArchID));

        // No dealer: a dealer window itself refreshes in trade mode 2, the player's own window
        // syncs the server.
        if (m_Dealer == nullptr)
        {
            if (m_DealerMode != 0)
            {
                if (static_cast<CNNDealer*>(this)->m_TradeMode != TRADE_MODE_SHIP)
                    return;
                m_Ship.RefreshView(); // FUN_004c6e70
                return;
            }
        }
        else if (m_Dealer->m_TradeMode != TRADE_MODE_EQUIPMENT)
        {
            m_Ship.RefreshView(); // FUN_004c6e70
            return;
        }
    }
    else
    {
        // Onto the first free hardpoint that takes it.
        char const* const hardpoint = m_Ship.m_ShipView->FindHardpointForEquipDesc(item, false); // FUN_00585ef0
        if (hardpoint == nullptr)
        {
            NNVoiceEnqueue(g_NNVoiceNoPlaceToMountID, 0);
            return;
        }
        CacheString newHardpoint;
        newHardpoint.m_Value = StringAlloc(hardpoint, false);
        item->SetHardpoint(newHardpoint);
        item->SetEquipped(true);
        NNVoiceEnqueue(g_NNVoiceMountedID, 0);

        // Retail quirk: FUN_004c6860 is handed the GOOD id, not the archetype id.
        InventoryShipModel::PlayMountSound(Arch2Good(item->m_ArchID));

        // A gun whose projectile needs no ammo joins weapon group 0.
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(item->m_ArchID);
        if (arch != nullptr && arch->GetClassType() == Archetype::A_CLASS_GUN)
        {
            IDString const& projectileName = static_cast<Archetype::CLauncherArchetype*>(arch)->m_ProjectileArchetype;
            if (!projectileName.IsEmpty())
            {
                Archetype::CEquipmentArchetype* const ammoArch = Archetype::GetEquipmentByName(projectileName);
                if (ammoArch != nullptr &&
                    !static_cast<Archetype::CProjectileArchetype*>(ammoArch)->m_RequiresAmmo) // +0x78
                    g_WeaponGroups.AddHardpoint(0, hardpoint); // FUN_004f6200
            }
        }

        m_Ship.ShowItem(item, NNInventoryShowFlag(m_Dealer), NNItemFilterMode(item->m_ArchID));
        if (m_Dealer != nullptr && m_Dealer->m_TradeMode != TRADE_MODE_EQUIPMENT)
        {
            m_Ship.RefreshView(); // FUN_004c6e70
            return;
        }
    }

    if (!IsPlayerDockedRetail()) // FUN_004c4810
        return;

    ReqPlayerEquipmentRetail(&m_Ship.m_Loadout); // FUN_004c4040
    CObjectShip* const gfShip = GFObjectShip();
    if (gfShip != nullptr)
    {
        gfShip->SetEquipment(&m_Ship.m_Loadout);
        gfShip->RebuildModel();
    }
}

// PTR_s_Interface_NeuroNet_Inventory_INV_green_circle_00611a4c: the good-deal icons FUN_0047c740
// indexes with the market verdict (0..2 selling to the dealer, 3..5 buying from it).
static char const* const g_NNGoodDealIcons[6] = {
    "Interface\\NeuroNet\\Inventory\\INV_green_circle.3db",   // 005d0c7c
    "Interface\\NeuroNet\\Inventory\\INV_red_circle.3db",     // 005d0c4c
    "Interface\\NeuroNet\\Inventory\\INV_yellow_circle.3db",  // 005d0c18
    "Interface\\NeuroNet\\Inventory\\INV_green_square.3db",   // 005d0be4
    "Interface\\NeuroNet\\Inventory\\INV_red_square.3db",     // 005d0bb4
    "Interface\\NeuroNet\\Inventory\\INV_yellow_square.3db",  // 005d0b80
};

// Inlined in FUN_0047c740 (0x0047c939, byte table 0x0047d2bc): the class number (1..10) a
// hardpoint type carries in the item name -- hp_gun_special_1..10 (0xf..0x18),
// hp_turret_special_1..10 (0x19..0x22) and the three shield-special runs (0x25..0x42); 0 for
// every other type.
static int NNHPTypeClassNumber(int hpType)
{
    unsigned const index = (unsigned)(hpType - HP_TYPE_GUN_SPECIAL1);
    if (index > 0x33) // through HP_TYPE_FREIGHTER_SHIELD_SPECIAL10
        return 0;
    if (hpType == HP_TYPE_TORPEDO_SPECIAL2 || hpType == HP_TYPE_TORPEDO_SPECIAL1)
        return 0;
    if (hpType <= HP_TYPE_TURRET_SPECIAL10)
        return (hpType - HP_TYPE_GUN_SPECIAL1) % 10 + 1;
    return (hpType - HP_TYPE_FIGHTER_SHIELD_SPECIAL1) % 10 + 1;
}

bool CNNInventory::FillItemRow(int* counter, unsigned archID, int filterMode, int count, int price,
                              int health, unsigned char showToggle, unsigned char equipped,
                              unsigned char mission, unsigned char usable, int emptyIDs,
                              int hpClass, unsigned char alwaysShowCount)
{
    // FUN_0047c740 (RET 0x34).
    (void)hpClass; // the twelfth argument is never read
    if (archID == 0 && emptyIDs == 0)
        return false;

    // The dealer's transfer panel mirrors the selected entry when all of it exists.
    unsigned char transfer = 0;
    if ((m_DealerMode != 0 || m_Dealer != nullptr) && m_TransferItemMesh != nullptr &&
        m_TransferItemName != nullptr && m_TransferItemDamage != nullptr &&
        m_TransferItemPrice != nullptr && m_TransferItemGoodDeal != nullptr)
        transfer = 1;

    if (filterMode != m_Mode && filterMode != -1)
        return false;

    // The selected entry records itself on the dealer (or on this window).
    unsigned char const selected = (*counter == m_SelectedIndex) ? 1 : 0;
    if (selected == 0)
        transfer = 0;
    if (archID == 0)
    {
        transfer = 0;
        if (selected != 0)
        {
            if (m_Dealer == nullptr)
                m_TransferItemArchID = 0;
            else
                m_Dealer->m_TransferItemArchID = 0;
        }
    }
    else if (transfer != 0)
    {
        if (m_Dealer == nullptr)
        {
            m_TransferItemMaxCount = count;
            m_TransferItemArchID = archID;
            m_TransferItemUnitPrice = price;
        }
        else
        {
            m_Dealer->m_TransferItemArchID = archID;
            m_Dealer->m_TransferItemMaxCount = count;
            m_Dealer->m_TransferItemUnitPrice = price;
        }
    }

    CGoodInfo const* good = nullptr;
    if (archID != 0)
        good = GoodList::FindByArchetype(archID);
    if (good == nullptr && emptyIDs == 0)
        return false;

    // Entries off the page are only counted.
    unsigned const row = (unsigned)(*counter - m_FirstRow);
    if (row < NN_INVENTORY_ROWS)
    {
        // In modes 0 / 2 a special hardpoint type adds its class number to the name
        // ("<name> <IDS 0x3df><n><IDS 0x3e0>").
        CWinControl* const nameText = m_ItemName[row];
        if (nameText != nullptr)
        {
            if (archID == 0)
            {
                if (emptyIDs != 0)
                    nameText->SetProperty(TEXT_PROP_SET_IDS, 0x38a, 0);
            }
            else
            {
                Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(archID);
                if (arch == nullptr)
                {
                    nameText->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
                }
                else
                {
                    int classNumber = 0;
                    if (m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT)
                    {
                        int hpType = (int)arch->GetHPType(); // vt+0x18
                        if (arch->GetClassType() == Archetype::A_CLASS_GUN)
                        {
                            Archetype::CGunArchetype const* const gun = static_cast<Archetype::CGunArchetype const*>(arch);
                            int const typeCount = gun->GetNumberOfHPTypes();
                            for (int index = 0; index < typeCount; ++index)
                            {
                                if ((int)gun->GetHPTypeByIndex(index) > hpType)
                                    hpType = (int)gun->GetHPTypeByIndex(index);
                            }
                        }
                        classNumber = NNHPTypeClassNumber(hpType);
                    }
                    if (classNumber != 0)
                    {
                        GetIDsStringWWithRawFallback((unsigned)arch->m_IDsName, g_NNTextScratchB,
                                                     g_NNTextScratchCapacity);
                        GetIDsStringWWithRawFallback(IDS_CLASS_OPEN, g_NNTextScratchA, g_NNTextScratchCapacity);
                        wcscat(g_NNTextScratchB, g_NNTextScratchA);
                        swprintf(g_NNTextScratchA, g_NNTextScratchCapacity, L"%d", classNumber); // PTR_DAT_005d0ec4
                        wcscat(g_NNTextScratchB, g_NNTextScratchA);
                        GetIDsStringWWithRawFallback(IDS_CLASS_CLOSE, g_NNTextScratchA, g_NNTextScratchCapacity);
                        wcscat(g_NNTextScratchB, g_NNTextScratchA);
                        nameText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
                        if (transfer != 0)
                            m_TransferItemName->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
                    }
                    else
                    {
                        nameText->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)arch->m_IDsName, 0);
                        if (transfer != 0)
                            m_TransferItemName->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)arch->m_IDsName, 0);
                    }
                }
            }
            nameText->SetProperty(WIN_PROP_LIT, selected, 0);
        }

        // A dealer outside trade mode 2, or a ship dealer's non-combinable good, shows no count
        // unless bAlwaysShowCount.
        CWinControl* const quantityText = m_ItemQuantity[row];
        if (quantityText != nullptr)
        {
            int shown = count;
            bool forceZero = false;
            if (m_DealerMode != 0)
            {
                if (static_cast<CNNDealer*>(this)->m_TradeMode != TRADE_MODE_SHIP)
                    forceZero = true;
                else if (good != nullptr && !good->m_Combinable) // +0x70
                    forceZero = true;
            }
            bool showCount = false;
            if (forceZero)
            {
                shown = 0;
                showCount = alwaysShowCount != 0;
            }
            else
            {
                showCount = shown > 0 || alwaysShowCount != 0;
            }
            if (showCount)
            {
                swprintf(m_ToolTipText, 0xff, L"%d", shown); // PTR_DAT_005d0ec4
                quantityText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
                quantityText->SetProperty(WIN_PROP_LIT, selected, 0);
                quantityText->Show();
            }
            else
            {
                quantityText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(L""), 0); // DAT_005c8ce0
            }
            if (m_Mode == NN_FILTER_CARGO_BAY)
            {
                unsigned char on = 1;
                if (archID == g_NanobotArchID || archID == g_ShieldBatteryArchID || m_DealerMode != 0)
                    on = 0;
                quantityText->SetProperty(WIN_PROP_HIDE, on, 0);
            }
            if (emptyIDs != 0)
            {
                quantityText->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)emptyIDs, 0);
                quantityText->Show();
                quantityText->SetProperty(WIN_PROP_LIT, selected, 0);
            }
            else if (m_DealerMode == 0 && (m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT))
            {
                quantityText->Hide();
            }
        }

        CWinControl* const priceText = m_ItemPrice[row];
        if (priceText != nullptr)
        {
            if (price > 0 && mission == 0)
            {
                FormatGroupedNumber(m_ToolTipText, price, -1); // FUN_004779a0
                priceText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
                priceText->SetProperty(WIN_PROP_LIT, selected, 0);
                if (transfer != 0)
                {
                    m_TransferItemPrice->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
                    m_TransferItemGoodDeal->m_Flags = (unsigned char)(m_TransferItemGoodDeal->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
                    bool showDeal = true;
                    if (m_DealerMode != 0)
                        showDeal = static_cast<CNNDealer*>(this)->m_TradeMode == TRADE_MODE_COMMODITY;
                    else if (m_Dealer != nullptr)
                        showDeal = m_Dealer->m_TradeMode == TRADE_MODE_COMMODITY;
                    if (showDeal)
                        m_TransferItemGoodDeal->m_Flags = (unsigned char)(m_TransferItemGoodDeal->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
                    else
                        m_TransferItemGoodDeal->m_Flags = (unsigned char)(m_TransferItemGoodDeal->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
                }
                if (m_ItemGoodDeal[row] != nullptr)
                    m_ItemGoodDeal[row]->Enable();
            }
            else
            {
                priceText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(L""), 0); // DAT_005c8ce0
                if (m_ItemGoodDeal[row] != nullptr)
                    m_ItemGoodDeal[row]->Disable();
                if (transfer != 0)
                {
                    m_TransferItemPrice->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(L""), 0);
                    m_TransferItemGoodDeal->Disable();
                }
            }
        }

        if (m_CargoMissionText[row] != nullptr)
        {
            if (mission != 0)
                m_CargoMissionText[row]->SetProperty(TEXT_PROP_SET_IDS, 0x576, 0);
            else
                m_CargoMissionText[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(L""), 0);
        }

        if (m_ItemDamage[row] != nullptr)
        {
            m_ItemDamage[row]->SetProperty(BAR_PROP_FILL, 100, (uintptr_t)health);
            unsigned colour = 0xff2626ff; // bytes ff 26 26 ff
            if (health >= 70)
                colour = 0xff30c24b;      // bytes 4b c2 30 ff
            else if (health >= 30)
                colour = 0xff26eaf5;      // bytes f5 ea 26 ff
            m_ItemDamage[row]->SetProperty(BAR_PROP_COLOUR, colour, 0);
            if (transfer != 0)
            {
                m_TransferItemDamage->SetProperty(BAR_PROP_FILL, 100, (uintptr_t)health);
                m_TransferItemDamage->SetProperty(BAR_PROP_COLOUR, colour, 0);
            }
        }

        // In modes 0 / 2 an unequipped good needs a hardpoint of the ship that takes it.
        if (m_EquipToggle[row] != nullptr)
        {
            unsigned char toggle = showToggle;
            if (archID == g_NanobotArchID || archID == g_ShieldBatteryArchID)
            {
                toggle = 0;
            }
            else if (equipped == 0 && (m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT))
            {
                if (good == nullptr)
                    toggle = 0;
                else if (m_Ship.m_ShipView->FindHardpointForGood(good->m_ID, false) == nullptr) // FUN_00585f20
                    toggle = 0;
            }
            m_EquipToggle[row]->SetProperty(WIN_PROP_HIDE, toggle == 0 ? 1 : 0, 0);
            if (toggle != 0)
                m_EquipToggle[row]->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, equipped != 0 ? 0 : 1, 0);
        }

        // The good-deal marker; the market is not null-tested.
        if (m_ItemGoodDeal[row] != nullptr && good != nullptr)
        {
            int iconIndex = 0;
            unsigned ids = 0;
            unsigned const baseID = GetClientLocationCurrentBase();
            if (baseID != 0)
            {
                ClientMarket* const market = GetClientLocationBaseMarket(baseID);
                if (m_Dealer != nullptr)
                {
                    // Against good_sell_price (+0x64) and bad_sell_price (+0x68); unordered falls
                    // to icon 1.
                    double const marketPrice =
                        (double)ClientMarketGetPrice(market, good->m_ID);
                    if (marketPrice >= (double)good->m_GoodSellPrice) // unordered: false
                    {
                        iconIndex = 0;
                        ids = 0x41a;
                    }
                    else if (marketPrice > (double)good->m_BadSellPrice)
                    {
                        iconIndex = 2;
                        ids = 0x41c;
                    }
                    else
                    {
                        iconIndex = 1;
                        ids = 0x41b;
                    }
                }
                else
                {
                    // Against good_buy_price (+0x5c) and bad_buy_price (+0x60); unordered falls
                    // to icon 4.
                    double const marketPrice =
                        (double)ClientMarketGetPrice(market, Arch2Good(archID));
                    if (marketPrice <= (double)good->m_GoodBuyPrice)
                    {
                        iconIndex = 3;
                        ids = 0x417;
                    }
                    else if (marketPrice < (double)good->m_BadBuyPrice)
                    {
                        iconIndex = 5;
                        ids = 0x419;
                    }
                    else
                    {
                        iconIndex = 4;
                        ids = 0x418;
                    }
                }
            }
            m_ItemGoodDeal[row]->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(g_NNGoodDealIcons[iconIndex]), 0);
            m_ItemGoodDeal[row]->SetProperty(WIN_PROP_TOOL_TIP, ids, 0);
            if (transfer != 0)
            {
                m_TransferItemGoodDeal->SetProperty(WIN_PROP_TOOL_TIP, ids, 0);
                m_TransferItemGoodDeal->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(g_NNGoodDealIcons[iconIndex]), 0);
            }
        }

        if (m_ItemView[row] != nullptr)
            m_ItemView[row]->SetProperty(WIN_PROP_LIT, selected, 0);

        CWinControl* const mesh = m_ItemMesh[row];
        if (mesh != nullptr && m_ItemButton[row] != nullptr)
        {
            int nameIDs = 0;
            if (good != nullptr)
            {
                mesh->m_UserData = (int)row;
                char const* const icon = good->m_ItemIcon.m_Value; // +0x78
                if (icon != nullptr)
                {
                    mesh->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(icon), 0);
                    if (transfer != 0)
                        m_TransferItemMesh->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(icon), 0);
                }
                nameIDs = good->m_IDsName; // +0x88
            }
            else
            {
                // Retail's two EmptyIds branches issue the same call.
                mesh->SetProperty(STATIC_PROP_SET_INSTANCE, (uintptr_t)(-1), 0);
            }
            mesh->SetProperty(WIN_PROP_RENDER_FLAGS, RENDER_ARG_NO_WIRE_RENDER, RENDER_ARG_NO_COLORING);
            if (m_InfoCardView != nullptr)
                m_InfoCardView->SetProperty(WIN_PROP_RENDER_FLAGS, 0, 0);
            mesh->SetProperty(WIN_PROP_LIT, selected, 0);
            m_ItemButton[row]->SetProperty(WIN_PROP_LIT, selected, 0);
            m_ItemButton[row]->SetProperty(WIN_PROP_TOOL_TIP, (uintptr_t)nameIDs, 0);
        }

        // Grey an unusable, unselected row.
        if (m_ItemButton[row] != nullptr && m_ItemView[row] != nullptr && m_ItemName[row] != nullptr &&
            m_ItemPrice[row] != nullptr && m_ItemQuantity[row] != nullptr)
        {
            unsigned char grey = (usable == 0 && selected == 0) ? 1 : 0;
            unsigned char dark[4] = {0x80, 0x80, 0x80, 0xff};
            m_ItemButton[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(dark), grey);
            m_ItemView[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(dark), grey);
            unsigned char light[4] = {0xc0, 0xc0, 0xc0, 0xff};
            m_ItemPrice[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(light), grey);
            if (archID == 0)
                grey = 1;
            m_ItemName[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(light), grey);
            if (emptyIDs != 0)
                grey = 1;
            m_ItemQuantity[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(light), grey);
        }
    }

    ++*counter;
    return selected != 0;
}

void CNNInventory::BindControls()
{
    // FUN_0047b410 -- every lookup below is slot 37 (+0x94, FindChild) on this window.
    m_NeedBind = 0;
    CreateControls(); // +0xb4

    m_InventoryScroll = FindChild("Inventory_Scroll");
    m_PlayerCash = FindChild("PlayerCash");
    m_ItemName[0] = FindChild("ItemName01");
    m_ItemName[1] = FindChild("ItemName02");
    m_ItemName[2] = FindChild("ItemName03");
    m_ItemName[3] = FindChild("ItemName04");
    m_ItemName[4] = FindChild("ItemName05");
    m_ItemView[0] = FindChild("ItemView01");
    m_ItemView[1] = FindChild("ItemView02");
    m_ItemView[2] = FindChild("ItemView03");
    m_ItemView[3] = FindChild("ItemView04");
    m_ItemView[4] = FindChild("ItemView05");
    m_ItemPrice[0] = FindChild("ItemPrice01");
    m_ItemPrice[1] = FindChild("ItemPrice02");
    m_ItemPrice[2] = FindChild("ItemPrice03");
    m_ItemPrice[3] = FindChild("ItemPrice04");
    m_ItemPrice[4] = FindChild("ItemPrice05");
    m_ItemQuantity[0] = FindChild("ItemQuantity01");
    m_ItemQuantity[1] = FindChild("ItemQuantity02");
    m_ItemQuantity[2] = FindChild("ItemQuantity03");
    m_ItemQuantity[3] = FindChild("ItemQuantity04");
    m_ItemQuantity[4] = FindChild("ItemQuantity05");
    m_ItemButton[0] = FindChild("ItemButton1");
    m_ItemButton[1] = FindChild("ItemButton2");
    m_ItemButton[2] = FindChild("ItemButton3");
    m_ItemButton[3] = FindChild("ItemButton4");
    m_ItemButton[4] = FindChild("ItemButton5");
    m_ItemMesh[0] = FindChild("ItemMesh1");
    m_ItemMesh[1] = FindChild("ItemMesh2");
    m_ItemMesh[2] = FindChild("ItemMesh3");
    m_ItemMesh[3] = FindChild("ItemMesh4");
    m_ItemMesh[4] = FindChild("ItemMesh5");
    m_ItemGoodDeal[0] = FindChild("ItemGoodDeal01");
    m_ItemGoodDeal[1] = FindChild("ItemGoodDeal02");
    m_ItemGoodDeal[2] = FindChild("ItemGoodDeal03");
    m_ItemGoodDeal[3] = FindChild("ItemGoodDeal04");
    m_ItemGoodDeal[4] = FindChild("ItemGoodDeal05");
    m_ItemDamage[0] = FindChild("ItemDamage1");
    m_ItemDamage[1] = FindChild("ItemDamage2");
    m_ItemDamage[2] = FindChild("ItemDamage3");
    m_ItemDamage[3] = FindChild("ItemDamage4");
    m_ItemDamage[4] = FindChild("ItemDamage5");
    m_EquipToggle[0] = FindChild("EquipToggle1");
    m_EquipToggle[1] = FindChild("EquipToggle2");
    m_EquipToggle[2] = FindChild("EquipToggle3");
    m_EquipToggle[3] = FindChild("EquipToggle4");
    m_EquipToggle[4] = FindChild("EquipToggle5");

    // m_HitPriority is set through slot 45 in retail.
    for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
    {
        if (m_ItemGoodDeal[row] != nullptr)
            m_ItemGoodDeal[row]->m_HitPriority = 100;
        if (m_CargoMissionText[row] != nullptr)
            m_CargoMissionText[row]->m_HitPriority = 100;
        if (m_ItemDamage[row] != nullptr)
            m_ItemDamage[row]->SetProperty(WIN_PROP_RENDER_FLAGS, RENDER_ARG_NO_WIRE_RENDER, 0);
        if (m_EquipToggle[row] != nullptr)
        {
            m_EquipToggle[row]->m_HitPriority = 100;
            m_EquipToggle[row]->SetProperty(WIN_PROP_DRAW_INACTIVE, 1, 0);
        }
        if (m_ItemButton[row] != nullptr)
            m_ItemButton[row]->SetProperty(BUTTON_PROP_GLOW, 1, 0);
    }

    m_InfoCardBackground = FindChild("InfoCard_Background");
    m_InfoCardName = FindChild("InfoCard_Name");
    m_InfoCardInfo = static_cast<CRichTextWin*>(FindChild("InfoCard_Info"));
    m_InfoCardClose = FindChild("InfoCard_Close");
    m_InfoCardView = FindChild("InfoCard_View");
    m_InfoCardScroll = FindChild("InfoCard_Scroll");
    if (m_InfoCardClose != nullptr)
        m_InfoCardClose->m_HitPriority = 100;
    if (m_InfoCardView != nullptr)
    {
        // +0x518; the view is a ShipViewControl.
        CShipViewControl* const view = static_cast<CShipViewControl*>(m_InfoCardView);
        view->m_ViewFlags = (unsigned char)(view->m_ViewFlags & 0x7f);
    }

    m_FilterWeapons = FindChild("Filter_Weapons");
    m_FilterCargoBay = FindChild("Filter_CargoBay");
    m_FilterEquipment = FindChild("Filter_Equipment");
    m_FilterCommodity = FindChild("Filter_Commodity");
    m_FilterAmmo = FindChild("Filter_Ammo");

    m_Ship.m_InfoText = FindChild("ShipView_Info");
    m_Ship.m_Toggle = FindChild("ShipView_Toggle");
    m_Ship.m_DamageBar = FindChild("ShipView_DamageBar");
    m_Ship.m_NameText = FindChild("ShipView_Name");
    m_Ship.m_Frame = FindChild("Shipview_Frame");
    m_Ship.m_ShipView = static_cast<CShipViewControl*>(FindChild("ShipView_Control"));

    SetMode(g_NNInventoryLastMode, true);

    m_JettisonButton = FindChild("JettisonButton");
    m_Ship.m_ShipArchID = GetPlayerShipArchetypeIDRetail(); // FUN_004c3e10
    m_Ship.LoadShip(&GetPlayerEquipDescListRetail(), 1);  // FUN_004c4060
    if (m_DealerMode == 0)
        m_Ship.m_ShipView->BuildHardpointList(); // FUN_00586b70
    RefreshItemList(&m_Ship.m_Loadout, 0, 1);

    m_PlayerTitle = FindChild("PlayerTitle");
    if (m_DealerMode == 0 && m_Dealer == nullptr)
        m_ShowShipInfoCard = 1;
}

void CNNInventory::ClearInfoCard()
{
    // FUN_0047e9e0. This window's own card is cleared only on a dealer.
    if (m_InfoCardInfo != nullptr && m_DealerMode != 0)
    {
        m_InfoCardInfo->SetScrollOrigin(0, 0); // FUN_005798b0
        m_InfoCardInfo->ClearContent();        // FUN_0057b370
    }

    if (m_Dealer != nullptr && m_Dealer->m_InfoCardInfo != nullptr)
    {
        m_Dealer->m_InfoCardInfo->SetScrollOrigin(0, 0);
        m_Dealer->m_InfoCardInfo->ClearContent();
    }

    // Only the first of the three dealer panes is null-tested.
    if (m_InfoCardFacts != nullptr)
    {
        m_InfoCardFacts->SetScrollOrigin(0, 0);
        m_InfoCardFacts->ClearContent();
        m_InfoCardStats->SetScrollOrigin(0, 0);
        m_InfoCardStats->ClearContent();
        m_InfoCardValues->SetScrollOrigin(0, 0);
        m_InfoCardValues->ClearContent();
    }

    // Retail stores the partner dealer's +0x4e8 twice, reloading +0x360 in between.
    m_ShownInfoArchID = 0;
    if (m_Dealer != nullptr)
    {
        m_Dealer->m_ShownInfoArchID = 0;
        m_Dealer->m_ShownInfoArchID = 0;
    }
}

void CNNInventory::ShowInfoCard(unsigned archID, unsigned ids)
{
    // FUN_0047ba90 (RET 8).
    if (m_QuantityControl[0] != nullptr && (m_QuantityControl[0]->m_Flags & WIN3D_VISIBLE) != 0)
        return;

    // Borrow the partner dealer's card when this window has none.
    if (m_InfoCardInfo == nullptr && m_Dealer != nullptr)
        m_InfoCardInfo = m_Dealer->m_InfoCardInfo;

    if (archID == 0)
    {
        m_ShownInfoArchID = 0;
        m_Field4e1 = 0;
        if (ids == 0)
        {
            m_ShownInfoIDs = 0;
            if (m_Dealer != nullptr)
            {
                m_Dealer->m_ShownInfoArchID = 0;
                m_Dealer->m_ShownInfoIDs = 0;
            }
            if (m_DealerMode != 0)
            {
                CNNInventory* const partner = static_cast<CNNDealer*>(this)->m_Inventory;
                partner->m_ShownInfoArchID = 0;
                partner->m_ShownInfoIDs = 0;
            }
            return;
        }

        if (m_Dealer != nullptr)
        {
            m_Dealer->m_ShownInfoArchID = 0;
            m_Dealer->m_ShownInfoIDs = 0;
        }
        if (m_DealerMode != 0)
        {
            CNNInventory* const partner = static_cast<CNNDealer*>(this)->m_Inventory;
            partner->m_ShownInfoArchID = 0;
            partner->m_ShownInfoIDs = 0;
        }

        if (m_ShownInfoIDs == ids)
            return;
        m_ShownInfoIDs = ids;

        // FUN_0057da40's result is not read.
        RenderDisplayList text;
        {
            CStyleNode style(TEXT_STYLE_BODY);
            RdlAppendNode(text, style.Clone());
        }
        LoadIDsIntoRdl(m_ShownInfoIDs, text);

        // The dealer panes give way to the single card; a window without them relabels its
        // title (+0x944).
        if (m_InfoCardFacts != nullptr)
        {
            m_InfoCardFacts->m_Flags = (unsigned char)(m_InfoCardFacts->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
            m_InfoCardStats->m_Flags = (unsigned char)(m_InfoCardStats->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
            m_InfoCardValues->m_Flags = (unsigned char)(m_InfoCardValues->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
            m_InfoCardInfo->m_Flags = (unsigned char)(m_InfoCardInfo->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        }
        else if (m_InfoCardTitle != nullptr)
        {
            m_InfoCardTitle->SetProperty(TEXT_PROP_SET_IDS, 0x388, 0);
        }

        // The card is not null-tested here.
        m_InfoCardInfo->SetScrollOrigin(0, 0); // FUN_005798b0
        m_InfoCardInfo->ClearContent();        // FUN_0057b370
        m_InfoCardInfo->AppendContent(text);   // FUN_0057b3e0
        return;                              // FUN_0046ba90: the list goes with Text
    }

    if (m_ShownInfoArchID == archID)
        return;
    m_ShownInfoArchID = archID;
    m_ShownInfoIDs = 0;
    if (m_Dealer != nullptr)
    {
        m_Dealer->m_ShownInfoArchID = 0;
        m_Dealer->m_ShownInfoIDs = 0;
    }
    if (m_DealerMode != 0)
    {
        CNNInventory* const partner = static_cast<CNNDealer*>(this)->m_Inventory;
        partner->m_ShownInfoArchID = 0;
        partner->m_ShownInfoIDs = 0;
    }

    int idsName = 0;
    int idsFirst = 0;
    int idsSecond = 0;
    bool tradeText = false; // retail reuses the second argument's byte

    if (m_ShowShipInfoCard != 0)
    {
        Archetype::CShipArchetype const* const shipArch = Archetype::GetShip(archID);
        if (shipArch != nullptr)
        {
            idsFirst = shipArch->m_IDsInfo1;
            idsName = shipArch->m_IDsName;
            idsSecond = shipArch->m_IDsInfo;

            if ((m_DealerMode != 0 || m_Dealer != nullptr) && m_InfoCardFacts != nullptr)
            {
                // Panes 1..3: m_IDsInfo1..3 (+0xec / +0xf0 / +0xf4).
                RenderDisplayList facts;
                {
                    CStyleNode style(TEXT_STYLE_BODY);
                    RdlAppendNode(facts, style.Clone());
                }
                LoadIDsIntoRdl((unsigned)shipArch->m_IDsInfo1, facts);

                // The single card is not null-tested.
                m_InfoCardFacts->m_Flags = (unsigned char)(m_InfoCardFacts->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
                m_InfoCardStats->m_Flags = (unsigned char)(m_InfoCardStats->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
                m_InfoCardValues->m_Flags = (unsigned char)(m_InfoCardValues->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
                m_InfoCardInfo->m_Flags = (unsigned char)(m_InfoCardInfo->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));

                m_InfoCardFacts->SetScrollOrigin(0, 0);
                m_InfoCardFacts->ClearContent();
                m_InfoCardFacts->AppendContent(facts);

                RenderDisplayList stats;
                {
                    CStyleNode style(TEXT_STYLE_BODY);
                    RdlAppendNode(stats, style.Clone());
                }
                LoadIDsIntoRdl((unsigned)shipArch->m_IDsInfo2, stats);
                m_InfoCardStats->SetScrollOrigin(0, 0);
                m_InfoCardStats->ClearContent();
                m_InfoCardStats->AppendContent(stats);

                RenderDisplayList values;
                {
                    CStyleNode style(TEXT_STYLE_BODY);
                    RdlAppendNode(values, style.Clone());
                }
                LoadIDsIntoRdl((unsigned)shipArch->m_IDsInfo3, values);
                m_InfoCardValues->SetScrollOrigin(0, 0);
                m_InfoCardValues->ClearContent();
                m_InfoCardValues->AppendContent(values);

                // The name label is not set on this path.
                return;
            }
        }
    }
    else
    {
        // Item mode: the good's texts, else the archetype's.
        Archetype::CEquipmentArchetype const* const equip = Archetype::GetEquipment(archID);
        CGoodInfo const* const good = GoodList::FindByArchetype(archID);
        if (good != nullptr)
        {
            // FUN_005835f0 == 1 (no hp type) asks for the trade text; retail's two out-values
            // land in stack slots overwritten next.
            Archetype::CEquipmentArchetype const* outWeapon = nullptr;
            Archetype::CEquipmentArchetype const* outShield = nullptr;
            tradeText = ShipViewEquipmentHPClass(archID, &outWeapon, &outShield) == 1;
            idsName = good->m_IDsName;
            idsFirst = good->m_IDsInfo;
        }
        else if (equip != nullptr)
        {
            idsName = equip->m_IDsName;
            idsFirst = equip->m_IDsInfo;
        }
    }

    if (m_InfoCardName != nullptr)
        m_InfoCardName->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)idsName, 0);

    if (m_InfoCardInfo == nullptr)
        return;

    RenderDisplayList card;
    {
        CStyleNode style(TEXT_STYLE_BODY);
        RdlAppendNode(card, style.Clone());
    }
    if (idsFirst != 0)
        LoadIDsIntoRdl((unsigned)idsFirst, card);
    if (idsSecond != 0)
        LoadIDsIntoRdl((unsigned)idsSecond, card);

    // Items with a stat table get the three panes (switch table 0x0047c72c).
    if (m_ShowShipInfoCard == 0 && m_InfoCardFacts != nullptr)
    {
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(archID);
        if (equip != nullptr)
        {
            int const classValue = (int)equip->GetClassType(); // vt+0x10
            bool twoColumn = false;
            switch (classValue)
            {
            case Archetype::A_CLASS_SHIELD_GENERATOR:
            case Archetype::A_CLASS_THRUSTER:
            case Archetype::A_CLASS_GUN:
            case Archetype::A_CLASS_MINE_DROPPER:
            case Archetype::A_CLASS_COUNTER_MEASURE_DROPPER:
            case Archetype::A_CLASS_REPAIR_KIT:
            case Archetype::A_CLASS_SHIELD_BATTERY:
            case Archetype::A_CLASS_MUNITION:
            case Archetype::A_CLASS_MINE:
            case Archetype::A_CLASS_COUNTER_MEASURE:
                twoColumn = true;
                break;
            default:
                break;
            }

            if (twoColumn)
            {
                // The info text goes to pane 1.
                m_InfoCardFacts->m_Flags = (unsigned char)(m_InfoCardFacts->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
                m_InfoCardStats->m_Flags = (unsigned char)(m_InfoCardStats->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
                m_InfoCardValues->m_Flags = (unsigned char)(m_InfoCardValues->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
                m_InfoCardInfo->m_Flags = (unsigned char)(m_InfoCardInfo->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
                m_InfoCardFacts->SetScrollOrigin(0, 0);
                m_InfoCardFacts->ClearContent();
                m_InfoCardFacts->AppendContent(card);

                // Pane 2: the stat labels (L"\n" is DAT_005d0254).
                RenderDisplayList labels;
                {
                    CStyleNode style(TEXT_STYLE_CARD_TITLE);
                    RdlAppendNode(labels, style.Clone());
                }
                LoadIDsIntoRdl(IDS_INVENTORY_STATS, labels);
                AppendTextMaybeXMLRdl(L"\n", (unsigned)wcslen(L"\n"), labels, false);
                {
                    CStyleNode style(TEXT_STYLE_BODY);
                    RdlAppendNode(labels, style.Clone());
                }
                BuildDealerEquipmentStatText(labels, archID, true, false); // FUN_00484090(,,1,0)
                m_InfoCardStats->SetScrollOrigin(0, 0);
                m_InfoCardStats->ClearContent();
                m_InfoCardStats->AppendContent(labels);

                // Pane 3: the stat values.
                RenderDisplayList values;
                {
                    CStyleNode style(TEXT_STYLE_BODY);
                    RdlAppendNode(values, style.Clone());
                }
                AppendTextMaybeXMLRdl(L"\n", (unsigned)wcslen(L"\n"), values, false);
                BuildDealerEquipmentStatText(values, archID, false, true); // FUN_00484090(,,0,1)
                m_InfoCardValues->SetScrollOrigin(0, 0);
                m_InfoCardValues->ClearContent();
                m_InfoCardValues->AppendContent(values);

                return;
            }
        }
    }

    // The single card; a window without panes relabels its title (+0x944, not null-tested).
    if (m_InfoCardFacts != nullptr)
    {
        m_InfoCardFacts->m_Flags = (unsigned char)(m_InfoCardFacts->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_InfoCardStats->m_Flags = (unsigned char)(m_InfoCardStats->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_InfoCardValues->m_Flags = (unsigned char)(m_InfoCardValues->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_InfoCardInfo->m_Flags = (unsigned char)(m_InfoCardInfo->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    }
    else if (m_ShowShipInfoCard != 0)
    {
        m_InfoCardTitle->SetProperty(TEXT_PROP_SET_IDS, 0x387, 0);
    }
    else
    {
        m_InfoCardTitle->SetProperty(TEXT_PROP_SET_IDS, 0x388, 0);
    }

    if (tradeText && (m_DealerMode != 0 || m_Dealer != nullptr))
    {
        // The commodity's price at every known base.
        AppendCommodityTradeReport(&card, archID);
    }
    else if (m_ShowShipInfoCard == 0)
    {
        BuildDealerEquipmentStatText(card, archID, true, true); // FUN_00484090(,,1,1)
    }

    m_InfoCardInfo->SetScrollOrigin(0, 0);
    m_InfoCardInfo->ClearContent();
    m_InfoCardInfo->AppendContent(card);
}

void CNNInventory::UpdateRowVisibility(int count)
{
    // FUN_0047f3e0 (RET 4).
    bool hideAll = false;
    if (m_DealerMode != 0 && static_cast<CNNDealer*>(this)->m_PreviewingShip != 0) // +0x98c
        hideAll = true;

    for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
    {
        // Unsigned compare.
        bool const hide =
            (unsigned)(m_FirstRow + row) >= (unsigned)count || hideAll;

        // The price columns also hide while the partner dealer is hidden.
        bool hidePrice = hide;
        if (m_Dealer != nullptr && (m_Dealer->m_Flags & WIN3D_VISIBLE) == 0)
            hidePrice = true;

        // ...and when no price applies: an own inventory next to no dealer, a commodity trader
        // (1) outside the commodity filter, an equipment dealer (3) on the commodity filter.
        bool noPrice = true;
        if (m_Dealer != nullptr)
        {
            int const tradeMode = m_Dealer->m_TradeMode;
            if (tradeMode == TRADE_MODE_EQUIPMENT)
            {
                if (m_Mode != NN_FILTER_COMMODITY)
                    noPrice = false;
            }
            else if (tradeMode == TRADE_MODE_COMMODITY)
            {
                if (m_Mode == NN_FILTER_COMMODITY)
                    noPrice = false;
            }
            if (tradeMode == TRADE_MODE_SHIP)
                noPrice = false;
        }
        if (m_DealerMode != 0)
            noPrice = false;

        uintptr_t const hidePriceValue = (hidePrice || noPrice) ? 1 : 0;

        if (m_ItemName[row] != nullptr)
            m_ItemName[row]->SetProperty(WIN_PROP_HIDE, hide ? 1 : 0, 0);
        if (m_ItemPrice[row] != nullptr)
            m_ItemPrice[row]->SetProperty(WIN_PROP_HIDE, hidePriceValue, 0);
        if (m_ItemQuantity[row] != nullptr && hide)
            m_ItemQuantity[row]->Hide();
        if (m_ItemGoodDeal[row] != nullptr)
            m_ItemGoodDeal[row]->SetProperty(WIN_PROP_HIDE, hidePriceValue, 0);
        if (m_ItemDamage[row] != nullptr)
            m_ItemDamage[row]->SetProperty(WIN_PROP_HIDE, hide ? 1 : 0, 0);
        if (m_CargoMissionText[row] != nullptr)
            m_CargoMissionText[row]->SetProperty(WIN_PROP_HIDE, hide ? 1 : 0, 0);

        if (m_EquipToggle[row] != nullptr)
        {
            if (hide || m_Mode == NN_FILTER_COMMODITY || m_Mode == NN_FILTER_AMMO)
                m_EquipToggle[row]->Hide();
            if (m_DealerMode != 0)
            {
                if (static_cast<CNNDealer*>(this)->m_TradeMode != TRADE_MODE_SHIP)
                    m_EquipToggle[row]->Disable();
            }
            else if (!IsPlayerDockedRetail()) // FUN_004c4810
            {
                m_EquipToggle[row]->Disable();
            }
        }

        if (m_ItemView[row] == nullptr || m_ItemButton[row] == nullptr || m_ItemMesh[row] == nullptr)
            continue;

        uintptr_t const hideValue = hide ? 1 : 0;
        m_ItemButton[row]->Show();
        m_ItemMesh[row]->SetProperty(WIN_PROP_HIDE, hideValue, 0);
        m_ItemView[row]->Show();
        m_ItemView[row]->SetProperty(WIN_PROP_DISABLE, hideValue, 0);
        m_ItemButton[row]->SetProperty(WIN_PROP_DISABLE, hideValue, 0);
        if (hide)
        {
            m_ItemView[row]->SetProperty(WIN_PROP_TOOL_TIP, 0, 0);
            m_ItemButton[row]->SetProperty(WIN_PROP_TOOL_TIP, 0, 0);
        }
    }

    if (m_TradeRouteButton == nullptr || m_TradeRouteText == nullptr)
        return;

    bool mission = false;
    EquipDesc const* const selected = GetSelectedItem(); // FUN_0047e790
    if (selected != nullptr && selected->m_Mission)
        mission = true;

    // IsScanner is slot 46 (true for NN_Scanner).
    if (m_Mode == NN_FILTER_COMMODITY && m_SelectedIndex != -1 && !mission && !IsScanner() &&
        (m_QuantityControl[0] == nullptr || (m_QuantityControl[0]->m_Flags & WIN3D_VISIBLE) == 0))
    {
        m_TradeRouteButton->m_Flags = (unsigned char)(m_TradeRouteButton->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        m_TradeRouteText->m_Flags = (unsigned char)(m_TradeRouteText->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        return;
    }

    m_TradeRouteButton->m_Flags = (unsigned char)(m_TradeRouteButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    m_TradeRouteText->m_Flags = (unsigned char)(m_TradeRouteText->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
}

// DAT_00611a24 -- the info-card text of an empty hardpoint row, by ShipViewHPEntry::Class
// (read only at 0x0047e03e).
static unsigned const g_NNHPClassInfoIDs[10] = {
    0x38b, 0x38c, 0x394, 0x38f, 0x38d, 0x38e, 0x390, 0x391, 0x392, 0x393,
};

// The credits one unit of a used, non-combinable item changes hands for: SellSelected's formula
// at an equipment dealer (the used unit price, P * 0.3 + 0.499999, kept unrounded and scaled by
// health, truncated after the scaling: 0047ef6a..0047ef96) and NNLoadoutResaleValue's on a ship
// dealer (the used unit price truncated first, then scaled by health: 004c701a..004c703e).
// Retail's list (FUN_0047d2f0, 0x0047d70e) instead applies the rate and DAT_005d1910's
// 0.49998999 to the health-scaled, truncated price, so it can show one credit more or less than
// is paid; the port lists the price that is paid.
static int UsedItemPrice(float marketPrice, float health, bool shipTrade)
{
    if (shipTrade)
    {
        int const unit = (int)((double)marketPrice * 0.30000001192092896 +
                                          0.4999989867210388);
        return (int)((double)health * (double)unit);
    }
    double const unit =
        (double)marketPrice * 0.30000001192092896 + 0.4999989867210388;
    return (int)((double)health * unit);
}

void CNNInventory::RefreshItemList(EquipDescList const* list, int arg2, unsigned char resync)
{
    // FUN_0047d2f0 (RET 0xc). Arg2 is only handed on to the recursive call.
    int const dealerTradeMode = (m_Dealer != nullptr) ? m_Dealer->m_TradeMode : TRADE_MODE_NONE;

    // Resync with the player's loadout.
    if (resync != 0 && GetPlayerShipArchetypeIDRetail() != 0) // FUN_004c3e10
    {
        if (m_LastEquipRevision != (int)GetPlayerEquipRevisionRetail()) // FUN_004c4f90
        {
            m_TradePending = 0;
            m_LastEquipRevision = (int)GetPlayerEquipRevisionRetail();
            if (m_Ship.m_ShipView != nullptr)
                m_Ship.m_ShipView->LoadEquipment(&GetPlayerEquipDescListRetail()); // FUN_005850f0
            m_Ship.SortFrom(&GetPlayerEquipDescListRetail()); // FUN_004c6b80
            m_SelectedItem = nullptr;                          // +0x4f4

            // Next to an equipment dealer, the partner's +0x394 names the hardpoint the dealer's
            // selected good would go on (weapons / equipment filters).
            CNNDealer* const partner = m_Dealer;
            if (partner != nullptr && partner->m_TradeMode == TRADE_MODE_EQUIPMENT && partner->m_Inventory != nullptr)
            {
                partner->m_Inventory->m_PendingMountHardpoint.Clear();
                unsigned const goodID = partner->GetSelectedMarketGood(); // FUN_00483580
                if (goodID != 0 && (partner->m_Mode == NN_FILTER_WEAPONS || partner->m_Mode == NN_FILTER_EQUIPMENT))
                {
                    char const* const hardpoint =
                        partner->m_Inventory->m_Ship.m_ShipView->FindHardpointForGood(goodID, false); // FUN_00585f20
                    if (hardpoint != nullptr)
                        partner->m_Inventory->m_PendingMountHardpoint.m_Value = StringAlloc(hardpoint, false);
                }
            }

            // A pending good (+0x3bc) that no longer fits drops the partner dealer's selection.
            // The ship view is not null-tested here.
            if (m_CheckHardpointAfterBuy != 0)
            {
                unsigned const pendingGood = m_PendingBuyGoodID;
                m_CheckHardpointAfterBuy = 0;
                if (m_Ship.m_ShipView->FindHardpointForGood(pendingGood, false) == nullptr &&
                    m_Dealer != nullptr)
                    m_Dealer->ClearSelection();
            }

            if (m_CheckStockAfterBuy != 0)
            {
                m_CheckStockAfterBuy = 0;
                m_DeselectBoughtGoodIfEmpty = 1;
            }
        }

        // The collision groups changed: reload the hull.
        if (m_LastCollisionRevision != (int)GetPlayerCollisionRevisionRetail()) // FUN_004c4fa0
        {
            m_LastCollisionRevision = (int)GetPlayerCollisionRevisionRetail();
            Archetype::CShipArchetype* const shipArch = Archetype::GetShip(m_Ship.m_ShipArchID); // +0x348
            if (shipArch != nullptr && m_Ship.m_ShipView != nullptr)
            {
                m_Ship.m_ShipView->LoadEquipment(nullptr);                 // FUN_005850f0(0)
                m_Ship.m_ShipView->SetInstance(-1, true);                  // FUN_00585380(-1, 1)
                m_Ship.m_ShipView->LoadShip(&shipArch->m_Nickname, true, true); // FUN_00585a90(+8, 1, 1)
            }

            if (m_Ship.m_ShipView != nullptr)
                m_Ship.m_ShipView->LoadEquipment(&GetPlayerEquipDescListRetail());
            m_Ship.SortFrom(&GetPlayerEquipDescListRetail());

            if (dealerTradeMode == TRADE_MODE_EQUIPMENT)
            {
                CObjectShip* const gfShip = GFObjectShip();
                if (gfShip != nullptr)
                {
                    gfShip->SetEquipment(&m_Ship.m_Loadout);
                    gfShip->RebuildModel();
                }
            }
        }
    }

    if (m_PlayerCash != nullptr)
    {
        FormatGroupedNumber(m_ToolTipText, (int)GetPlayerCreditsRetail(), IDS_CREDITS_DOLLAR); // FUN_004779a0(,FUN_004c4ce0(),)
        m_PlayerCash->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_ToolTipText), 0);
    }

    // Every use of the market below tests it for null.
    ClientMarket* market = nullptr;
    {
        unsigned const baseID = GetClientLocationCurrentBase();
        if (baseID != 0)
            market = GetClientLocationBaseMarket(baseID);
    }
    int counter = 0;
    EquipDesc const* firstSelected = nullptr;
    CGoodInfo const* firstGood = nullptr;
    EquipDesc const* hovered = nullptr;

    // A ship dealer lists every filter at once.
    bool allModes = false;
    if (m_DealerMode != 0 && static_cast<CNNDealer*>(this)->m_TradeMode == TRADE_MODE_SHIP)
        allModes = true;

    // On a ship dealer, or the inventory beside one, used items are priced by the trade-in value
    // (NNLoadoutResaleValue); everywhere else by the sale (SellSelected).
    bool const shipTrade = allModes || dealerTradeMode == TRADE_MODE_SHIP;
    int focusCounter = -1;
    int selectedHPClass = -1;

    // An own inventory lists the ship's hardpoints first (empty ones too).
    if (m_DealerMode == 0)
    {
        int const hardpointCount = m_Ship.m_ShipView->GetHardpointListCount(); // FUN_00587050
        for (int index = 0; index < hardpointCount; ++index)
        {
            ShipViewHPEntry const* const entry = m_Ship.m_ShipView->GetHardpointListEntry(index); // FUN_00587070
            if (entry == nullptr)
                continue;

            unsigned archID = 0;
            int price = 0;
            int health = 0;
            unsigned char showToggle = 0;
            unsigned char equipped = 0;
            unsigned char mission = 0;
            int const rowMode = (entry->group == 1) ? 2 : 0;

            CacheString hardpoint;
            hardpoint.m_Value = StringAlloc(entry->name.c_str(), false);
            EquipDesc const* const item = list->FindEquipmentItem(hardpoint);
            CGoodInfo const* good = nullptr;
            if (item != nullptr)
            {
                mission = item->m_Mission ? 1 : 0;
                archID = item->m_ArchID;
                showToggle = 1;
                equipped = 1;
                health = (int)((double)item->m_Health * 100.0); // DAT_005ca230
                good = GoodList::FindByArchetype(archID);

                if ((rowMode == m_Mode || allModes) && counter == m_HoverIndex && hovered == nullptr)
                    hovered = item;

                // Transaction type (FUN_00438100) 0 or 1 prices the item; at type 0 a used,
                // non-combinable item takes the used rate (DAT_005d0e2c / DAT_005d1910).
                price = 0;
                if (good != nullptr && market != nullptr)
                {
                    int const type = ClientMarketGetTransactionType(market, good->m_ID);
                    if (type == TRANSACTION_BUY_AND_SELL || type == TRANSACTION_DEMAND_ONLY)
                    {
                        float const marketPrice = ClientMarketGetPrice(market, good->m_ID);
                        price = (int)((double)marketPrice *
                                                 (double)item->m_Health);
                        if (type == TRANSACTION_BUY_AND_SELL && !good->m_Combinable &&
                            m_SavedLoadout.FindEquipmentItem(item->m_ID) != nullptr)
                            price = UsedItemPrice(marketPrice, item->m_Health, shipTrade);
                    }
                }

                if (m_FocusEquipID != SUBOBJ_ID_NONE && item->m_ID == m_FocusEquipID)
                    focusCounter = counter;
            }

            bool const selected = FillItemRow(&counter, archID, rowMode, 1, price, health,
                                               showToggle, equipped, mission, 1, entry->ids,
                                               entry->classValue, 0);

            // An empty hardpoint keeps its class for the info card.
            if (firstSelected != nullptr || !selected)
                continue;

            firstSelected = item;
            firstGood = good;
            if (archID == 0)
                selectedHPClass = entry->classValue;
        }
    }

    for (std::list<EquipDesc>::const_iterator it = list->m_Items.begin(); it != list->m_Items.end(); ++it)
    {
        EquipDesc const* const item = &*it;
        CGoodInfo const* const good = GoodList::FindByArchetype(item->m_ArchID);
        int filter = NNItemFilterMode(item->m_ArchID); // FUN_0047e460

        // Commodities are not scaled by health. The used rate applies to a non-combinable item
        // in this window's saved loadout +0x3a8 (type 0 only), or -- any type -- on a ship
        // dealer to one in its partner's +0x3a8. The used price shown is the one paid
        // (UsedItemPrice).
        int price = 0;
        if (good != nullptr && market != nullptr)
        {
            int const type = ClientMarketGetTransactionType(market, good->m_ID);
            if (type == TRANSACTION_BUY_AND_SELL || type == TRANSACTION_DEMAND_ONLY)
            {
                float const marketPrice = ClientMarketGetPrice(market, good->m_ID);
                if (filter == NN_FILTER_COMMODITY)
                    price = (int)marketPrice;
                else
                    price = (int)((double)marketPrice *
                                             (double)item->m_Health);

                bool used = false;
                if (type == 0 && filter != NN_FILTER_COMMODITY && !good->m_Combinable &&
                    m_SavedLoadout.FindEquipmentItem(item->m_ID) != nullptr)
                    used = true;
                else if (m_DealerMode != 0 && static_cast<CNNDealer*>(this)->m_TradeMode == TRADE_MODE_SHIP &&
                         filter != NN_FILTER_COMMODITY && !good->m_Combinable)
                {
                    CNNInventory* const partner = static_cast<CNNDealer*>(this)->m_Inventory;
                    if (partner != nullptr &&
                        partner->m_SavedLoadout.FindEquipmentItem(item->m_ID) != nullptr)
                        used = true;
                }
                if (used)
                    price = UsedItemPrice(marketPrice, item->m_Health, shipTrade);
            }
        }

        int const health = (int)((double)item->m_Health * 100.0);
        unsigned char showToggle = 0;
        unsigned char equipped = 0;
        if (good != nullptr && filter != NN_FILTER_AMMO && filter != NN_FILTER_COMMODITY)
        {
            equipped = item->m_Equipped ? 1 : 0;
            showToggle = 1;
        }

        if (allModes)
            filter = -1;

        // Mounted weapons and equipment are already on the hardpoint rows.
        bool selected = false;
        if ((filter != NN_FILTER_WEAPONS && filter != NN_FILTER_EQUIPMENT) || equipped == 0)
        {
            if (m_FocusEquipID != SUBOBJ_ID_NONE && item->m_ID == m_FocusEquipID)
                focusCounter = counter;

            // Usable: a free hardpoint for an unmounted weapon / equipment of an own inventory,
            // a launcher for ammo.
            bool unusable = false;
            if (equipped == 0 && m_DealerMode == 0 && good != nullptr && (m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT))
            {
                if (m_Ship.m_ShipView->FindHardpointForGood(good->m_ID, true) == nullptr) // FUN_00585f20
                    unusable = true;
            }
            else if (m_Mode == NN_FILTER_AMMO)
            {
                unusable = !NNListHasLauncherFor(list, item->m_ArchID); // FUN_00482d80
            }

            if ((filter == m_Mode || allModes) && counter == m_HoverIndex && hovered == nullptr)
                hovered = item;

            selected = FillItemRow(&counter, item->m_ArchID, filter, item->m_Count, price, health,
                                    showToggle, equipped, item->m_Mission ? 1 : 0,
                                    unusable ? 0 : 1, 0, 0, 0);
        }

        if (firstSelected == nullptr && selected)
        {
            firstSelected = item;
            firstGood = good;
        }
    }

    // Empty rows for ammo the list lacks for its launchers, once per ammo type.
    std::vector<unsigned> listedAmmo;
    for (std::list<EquipDesc>::const_iterator it = list->m_Items.begin(); it != list->m_Items.end(); ++it)
    {
        EquipDesc const* const item = &*it;

        unsigned ammoID = 0;
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(item->m_ArchID);
        if (arch != nullptr)
        {
            int const classValue = (int)arch->GetClassType(); // vt+0x10
            if (classValue == Archetype::A_CLASS_GUN || classValue == Archetype::A_CLASS_MINE_DROPPER ||
                classValue == Archetype::A_CLASS_COUNTER_MEASURE_DROPPER)
            {
                IDString const& projectile = static_cast<Archetype::CLauncherArchetype*>(arch)->m_ProjectileArchetype; // +0x98
                if (!projectile.IsEmpty())
                    ammoID = projectile.m_ID;
            }
        }
        if (ammoID == 0)
            continue;

        if (list->FindMatchingCargo(ammoID, 0, 1.0f) != nullptr)
            continue;

        bool listed = false;
        for (size_t seen = 0; seen < listedAmmo.size(); ++seen)
        {
            if (listedAmmo[seen] == ammoID)
            {
                listed = true;
                break;
            }
        }
        if (listed)
            continue;

        // The hovered row is the launcher's.
        if ((m_Mode == NN_FILTER_AMMO || allModes) && counter == m_HoverIndex && hovered == nullptr)
            hovered = item;

        bool const selected = FillItemRow(&counter, ammoID, 1, 0, 0, 100, 0, 0, 0, 0, 0, 0, 1);

        listedAmmo.push_back(ammoID);

        // Selecting it selects a stand-in item of that ammo (+0x94c).
        if (firstSelected == nullptr && selected)
        {
            m_EmptyAmmoStandIn.SetArchID(ammoID);
            firstSelected = &m_EmptyAmmoStandIn;
            firstGood = GoodList::FindByArchetype(ammoID);
        }
    }

    // FirstGood is not null-tested.
    m_SelectedSellable = 0;
    if (firstSelected != nullptr && !firstSelected->m_Equipped && market != nullptr)
    {
        int const type = ClientMarketGetTransactionType(market, firstGood->m_ID);
        if (type == TRANSACTION_BUY_AND_SELL || type == TRANSACTION_DEMAND_ONLY)
            m_SelectedSellable = 1;
    }

    m_HoveredCargoVolume = 0;
    if (hovered != nullptr)
    {
        m_HoveredCargoVolume = (int)hovered->GetCargoSpaceOccupied();
        if ((m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT) && (m_DealerMode != 0 || hovered->m_Equipped))
            m_HoveredCargoVolume = 0;
    }

    UpdateRowVisibility(counter); // FUN_0047f3e0

    // Retail then calls LAB_0053e4a0 (an empty `RET 4`) on &+0x330.

    if (m_JettisonButton != nullptr)
    {
        unsigned char mission = 0;
        unsigned char lootable = 0;
        unsigned char equipped = 0;
        if (firstSelected != nullptr)
        {
            mission = firstSelected->m_Mission ? 1 : 0;
            equipped = firstSelected->m_Equipped ? 1 : 0;
            Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(firstSelected->m_ArchID);
            if (arch != nullptr)
                lootable = arch->m_Lootable ? 1 : 0; // +0x6c
        }
        // Disabled while the jettison cooldown (+0x914) runs.
        bool disabled = true;
        if (m_SelectedIndex != -1 && equipped == 0 && !(m_JettisonCooldown > 0.0f) && mission == 0 &&
            lootable != 0 && firstSelected != &m_EmptyAmmoStandIn)
            disabled = false;
        m_JettisonButton->SetProperty(WIN_PROP_DISABLE, disabled ? 1 : 0, 0);
    }

    if (m_Ship.m_DamageBar != nullptr)
    {
        int const shipHealth = (int)((double)GetPlayerHealthScaleRetail() *
                                                100.0); // FUN_004c4f70, DAT_005ca230
        m_Ship.m_DamageBar->SetProperty(BAR_PROP_FILL, 100, (uintptr_t)shipHealth);
    }

    // The row count changed: select the focused item, rescale the scroll bar, keep the focus
    // on the page, then build the list again.
    if (counter != m_LastRowCount)
    {
        m_SelectedIndex = -1;
        if (focusCounter != -1)
            m_SelectedIndex = focusCounter;
        if (m_InventoryScroll != nullptr)
            m_InventoryScroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(counter - 1));

        // Unsigned compares.
        if (focusCounter != -1)
        {
            if ((unsigned)focusCounter > (unsigned)(m_FirstRow + 4))
                m_FirstRow = focusCounter - 4;
            if ((unsigned)m_FirstRow > (unsigned)focusCounter)
                m_FirstRow = focusCounter;
            if (m_InventoryScroll != nullptr)
                m_InventoryScroll->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)m_FirstRow, 0);
        }

        // No gap below the last row.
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
        RefreshItemList(list, arg2, resync);
    }

    // +0x4e0 (the card shows the ship) holds on an own inventory with no dealer and no
    // selection; any selection here or on the partner dealer clears it on all three windows.
    if (m_SelectedIndex != -1 || (m_Dealer != nullptr && m_Dealer->m_SelectedIndex != -1))
    {
        m_ShowShipInfoCard = 0;
        if (m_Dealer != nullptr)
            m_Dealer->m_ShowShipInfoCard = 0;
        if (m_DealerMode != 0)
            static_cast<CNNDealer*>(this)->m_Inventory->m_ShowShipInfoCard = 0;
    }
    if (m_DealerMode == 0 && m_Dealer == nullptr && m_SelectedIndex == -1)
        m_ShowShipInfoCard = 1;

    if (m_ShowShipInfoCard != 0)
    {
        ShowInfoCard(m_Ship.m_ShipArchID, 0);
    }
    else if (!allModes && m_SelectedIndex != -1)
    {
        if (selectedHPClass != -1)
            ShowInfoCard(0, g_NNHPClassInfoIDs[selectedHPClass]); // DAT_00611a24
        else if (firstSelected != nullptr)
            ShowInfoCard(firstSelected->m_ArchID, 0);
        else
            ShowInfoCard(0, 0);
    }
    else if (m_SelectedIndex == -1 && m_Dealer != nullptr && m_Dealer->m_SelectedIndex == -1)
    {
        if (m_Dealer->m_TradeMode == TRADE_MODE_SHIP)
            ShowInfoCard(0, IDS_SHIP_DEALER_TRANSFER_HELP);
        else
            ClearInfoCard(); // FUN_0047e9e0
    }

    m_FocusEquipID = SUBOBJ_ID_NONE;
}

bool CNNInventory::HasEquippedOfClass(unsigned archID) const
{
    // FUN_0047fb40 (RET 4).
    Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(archID);
    if (arch == nullptr)
        return false;
    Archetype::AClassType const aClassType = arch->GetClassType();
    for (std::list<EquipDesc>::const_iterator it = m_Ship.m_Loadout.m_Items.begin();
         it != m_Ship.m_Loadout.m_Items.end(); ++it)
    {
        EquipDesc const& item = *it;
        Archetype::CEquipmentArchetype* const itemArch = Archetype::GetEquipment(item.m_ArchID);
        if (itemArch == nullptr)
            continue;
        if (itemArch->GetClassType() == aClassType && item.m_Equipped)
            return true;
    }
    return false;
}

EquipDesc* CNNInventory::GetSelectedItem()
{
    // FUN_0047e790.
    if (m_SelectedIndex == -1)
    {
        m_SelectedItem = nullptr;
        return nullptr;
    }
    if (m_SelectedItem != nullptr)
        return m_SelectedItem;

    // A dealer (+0x35c) in trade mode 2 (+0x978) lists every mode.
    unsigned char allModes = 0;
    if (m_DealerMode != 0 && static_cast<CNNDealer*>(this)->m_TradeMode == TRADE_MODE_SHIP)
        allModes = 1;

    int counter = 0;
    if (m_DealerMode == 0)
    {
        // The ship view's hardpoint rows first: group 1 (+0x18) belongs to mode 2, every other
        // group to mode 0.
        int const count = m_Ship.m_ShipView->GetHardpointListCount(); // FUN_00587050
        for (int index = 0; index < count; ++index)
        {
            ShipViewHPEntry const* const entry = m_Ship.m_ShipView->GetHardpointListEntry(index); // FUN_00587070
            if (entry == nullptr)
                continue;
            int const rowMode = (entry->group == 1) ? 2 : 0;
            if (allModes == 0 && rowMode != m_Mode)
                continue;
            CacheString hardpoint;
            hardpoint.m_Value = StringAlloc(entry->name.c_str(), false);
            EquipDesc* const found = m_Ship.m_Loadout.FindEquipmentItem(hardpoint);
            if (allModes != 0 || rowMode == m_Mode)
            {
                if (counter == m_SelectedIndex)
                {
                    m_SelectedItem = found;
                    return found;
                }
            }
            ++counter;
        }
    }

    // Then the loadout's items of the mode; a mounted item counts only outside modes 0 and 2,
    // whose mounted rows came from the hardpoint list above.
    for (std::list<EquipDesc>::iterator it = m_Ship.m_Loadout.m_Items.begin();
         it != m_Ship.m_Loadout.m_Items.end(); ++it)
    {
        EquipDesc* const item = &*it;
        int const filter = NNItemFilterMode(item->m_ArchID); // FUN_0047e460
        if (filter == NN_FILTER_NONE)
            continue;
        if (allModes == 0 && filter != m_Mode)
            continue;
        if (item->m_Equipped && (m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT))
            continue;
        if (counter == m_SelectedIndex)
        {
            m_SelectedItem = item;
            return item;
        }
        ++counter;
    }
    return m_SelectedItem;
}

void NNInventoryOpenDealer(int tradeMode, NNInventoryResultFn resultFn, void* resultArg,
                           unsigned shipPackage)
{
    // FUN_00477ab0 (cdecl).
    if (Win3DFindByName("NN_Dealer") != nullptr)
        return;

    // Made anew when there is none or it carries flag 4.
    CWin3D* window = Win3DFindByName("NN_Inventory");
    bool created = false;
    if (window == nullptr || (window->m_Flags & WIN3D_UNREGISTERED) != 0)
    {
        window = WinFactoryCreate("NN_Inventory", "NN_Inventory", NNMainButtonGetPanelButton(USER_INVENTORY),
                                  nullptr);
        if (window == nullptr)
            return;
        window->m_Flags = (unsigned char)(window->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        created = true;
    }

    // {-0.64, 0.33, -1.288}.
    Vector const panelOrigin = {NNFloatBits(0xbf23d70a), NNFloatBits(0x3ea8f5c3),
                                NNFloatBits(0xbfa4dd2f)};
    NNMainButtonSetPanelOrigin(USER_INVENTORY, &panelOrigin);
    // FUN_0045dcb0 on DAT_0066d3f0 (not null-tested).
    g_NNMainButton->SetInfoCardLayout();

    CNNInventory* const inventory = static_cast<CNNInventory*>(window->AsWinControl());

    CWin3D* const dealerWindow =
        WinFactoryCreate("NN_Dealer", "NN_Dealer", inventory->parent, nullptr);
    if (dealerWindow != nullptr)
    {
        dealerWindow->m_Flags = (unsigned char)(dealerWindow->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        inventory->m_Dealer = static_cast<CNNDealer*>(dealerWindow->AsWinControl());
        inventory->SetProperty(INV_PROP_SET_TRADE_MODE, (uintptr_t)tradeMode, 0);
        // The dealer is not null-tested here.
        inventory->m_Dealer->BindControls();
        if (created)
            inventory->BindControls();
        if (inventory->m_Dealer != nullptr)
        {
            inventory->m_Dealer->m_Inventory = inventory; // +0x974
            inventory->m_Dealer->m_Flags = (unsigned char)(inventory->m_Dealer->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        }
    }

    inventory->SetProperty(INV_PROP_OPEN, reinterpret_cast<uintptr_t>(resultArg),
                           reinterpret_cast<uintptr_t>(resultFn));
    inventory->SetProperty(INV_PROP_SHOW_SHIP_PACKAGE, (uintptr_t)shipPackage, 0);
}

void NNInventoryOpenShipDealer(int index, NNInventoryResultFn resultFn, void* resultArg)
{
    // FUN_00477bf0 (cdecl). Opens the ship dealer on the Index-th ship (category 3) of the
    // current base's market, else the first.
    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    std::list<ClientMarketGood const*> goods;
    ClientMarketCollectCategory(market, &goods, 3); // FUN_00437f70

    if (goods.empty())
        return;
    ClientMarketGood const* good = goods.front();
    int position = 0;
    for (std::list<ClientMarketGood const*>::const_iterator it = goods.begin();
         it != goods.end(); ++it)
    {
        if (position == index)
        {
            good = *it;
            break;
        }
        ++position;
    }

    NNInventoryOpenDealer(TRADE_MODE_SHIP, resultFn, resultArg, good->info.goodID);
}
