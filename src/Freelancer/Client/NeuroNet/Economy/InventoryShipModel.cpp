// The inventory window's ship model (InventoryShipModel, NN_Inventory +0x330) and the base
// market's resale values of a loadout and of a hull. See InventoryShipModel.h.
//
// Retail: freelancer.exe, FUN_004c6140..FUN_004c6f70 (the source file name is not known).

#include "InventoryShipModel.h"

#include "NNInventory.h"        // NNItemFilterMode (FUN_0047e460), NN_FILTER_*,
                                                  // NNListHasLauncherFor (FUN_00482d80)
#include "BaseMarket.h"  // GetClientLocationBaseMarket (FUN_0043a510)
#include "Core/Player.h"                    // GetPlayerHealthScaleRetail (FUN_004c4f70),
                                                  // GetPlayerCollisionGroupListRetail (FUN_004c3f00)
#include "Common/Fonts/IDsStrings.h"             // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "GameFlow/LocationController.h"         // GetClientLocationCurrentBase (DAT_0066873c)
#include "Interface/Controls/ShipViewControl.h"          // CShipViewControl, ShipViewEquipDescHPClass
#include "Interface/UISounds.h"                  // PlayOrRewindUISoundSlot (FUN_005645c0)
#include "NeuroNet/NNMessaging.h"                // NNVoiceEnqueue (FUN_00489e80)

#include "Common/Archetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/GoodList.h"
#include "Common/INIReader.h"             // StringAlloc

#include <string.h>
#include <wchar.h>

#include <vector>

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
