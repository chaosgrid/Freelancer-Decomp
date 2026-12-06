// The player-status panel (HUD_Status): weapon list, repair and battery counts, special-mode
// captions, the expand / collapse of the panel and its command handler.
//
// The class is declared in HUD_Status.h; the gauge window (HUD_Core) is in HUD_Core.cpp.
//
// Retail: freelancer.exe, Client\Space\HUD_Status.cpp.

#include "HUD_Status.h"
#include "Common/GoodList.h"

#include "Core/Player.h"
#include "Space/Objects/GameObj.h"
#include "Common/Loot.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "Common/Object.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Core/Widescreen.h"   // port-only (widescreen)
#include "Interface/EventHandler.h"
#include "HUDTargetableObjects.h"
#include "WeaponGroups.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"
#include "Interface/KeyMap.h"
#include "Interface/UISounds.h"
#include "Interface/Controls/NNButtonControl.h"
#include "NeuroNet/Economy/NNInventory.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "Common/Mouse.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"     // CNNTextControl::SetNumberText (FUN_0058a580)
#include "Interface/Controls/TextScratch.h"     // g_NNTextScratchA/B (DAT_0066dc60 / DAT_0066fc60), DAT_006119f8
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Render/IRenderPipeline.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SpaceApp.h"
#include "Space/Letterbox.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"

#include <math.h>
#include <cstdio>
#include <cstring>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>


// Variables local to this file.
namespace
{
    // DAT_00674a9c -- HUD_Status.cpp's 3DMathEngine (FUN_005b73e0 on first use).
    CI3DMathEngine* g_HUDStatusMath = nullptr;

    // DAT_00674aa0 -- the one HUD_Status, set by its ctor and cleared by its dtor; others read
    // it through GetHUDStatus.
    CHUD_Status* g_HUDStatus = nullptr;
} // namespace


CHUD_Status* GetHUDStatus()
{
    return g_HUDStatus;
}

bool HUDStatusIsTurretView()
{
    // No null test, as retail.
    return g_HUDStatus->m_TurretView != 0;
}

bool HUDStatusIsRearView()
{
    return g_HUDStatus->m_RearView != 0;
}

// ---------------------------------------------------------------------------------------------
// HUD_Status
// ---------------------------------------------------------------------------------------------

// Constants local to this file.
namespace
{
    // The 0x3b command ids the ctor registers on its handler, in order.
    unsigned const g_StatusCommandIDs[0x3b] = {
        USER_STATUS, USER_LAUNCH_MISSILES, USER_LAUNCH_TORPEDOS, USER_LAUNCH_CRUISE_DISRUPTORS,
        USER_LAUNCH_MINES, USER_LAUNCH_COUNTERMEASURES, USER_AFTERBURN, USER_AFTERBURN_ON,
        USER_AFTERBURN_OFF, USER_TOGGLE_AUTO_LEVEL, USER_TOGGLE_AUTO_AVOIDANCE,
        USER_SWITCH_TO_PLAYER_SHIP, USER_SWITCH_TO_WEAPON_LIST, USER_FIRE_WEAPON1,
        USER_FIRE_WEAPON2,
        USER_FIRE_WEAPON3, USER_FIRE_WEAPON4, USER_FIRE_WEAPON5, USER_FIRE_WEAPON6,
        USER_FIRE_WEAPON7, USER_FIRE_WEAPON8, USER_FIRE_WEAPON9, USER_FIRE_WEAPON10,
        USER_TOGGLE_WEAPON1, USER_TOGGLE_WEAPON2, USER_TOGGLE_WEAPON3, USER_TOGGLE_WEAPON4,
        USER_TOGGLE_WEAPON5, USER_TOGGLE_WEAPON6, USER_TOGGLE_WEAPON7,
        USER_TOGGLE_WEAPON8, USER_TOGGLE_WEAPON9, USER_TOGGLE_WEAPON10, USER_FIRE_WEAPON_GROUP1,
        USER_FIRE_WEAPON_GROUP2, USER_FIRE_WEAPON_GROUP3, USER_FIRE_WEAPON_GROUP4,
        USER_FIRE_WEAPON_GROUP5, USER_FIRE_WEAPON_GROUP6, USER_ASSIGN_WEAPON_GROUP1,
        USER_ASSIGN_WEAPON_GROUP2, USER_ASSIGN_WEAPON_GROUP3, USER_ASSIGN_WEAPON_GROUP4,
        USER_ASSIGN_WEAPON_GROUP5, USER_ASSIGN_WEAPON_GROUP6,
        USER_WEAPON_GROUP1, USER_WEAPON_GROUP2, USER_WEAPON_GROUP3, USER_WEAPON_GROUP4,
        USER_WEAPON_GROUP5, USER_WEAPON_GROUP6, USER_REPAIR_HEALTH, USER_REPAIR_SHIELD,
        USER_CANCEL, USER_REMAPPABLE_LEFT, USER_REMAPPABLE_RIGHT, USER_REMAPPABLE_UP,
        USER_REMAPPABLE_DOWN, USER_COLLECT_LOOT,
    };

    // .rdata 0x005d86b8: the wide placeholder both count texts start with (raw bytes
    // 31 00 32 00 33 00 00 00). Property 0x1d reads a
    // wchar_t*.
    wchar_t const g_StatusCountPlaceholder[] = L"123";
} // namespace

HUDStatusCaption::HUDStatusCaption()
{
    m_Text = nullptr;
    m_Capacity = 0;
}

HUDStatusCaption::~HUDStatusCaption()
{
    // Both words are zeroed only when there was text to free.
    if (m_Text != nullptr)
    {
        free(m_Text);
        m_Text = nullptr;
        m_Capacity = 0;
    }
}

CHUD_Status::CHUD_Status(INIReader& /*Reader*/)
    : m_PendingWeaponGroupInit(1)
    , m_ActiveWeaponGroup(0)
    , m_ThrustersOn(0)
    , m_HasThruster(0)
    , m_CruiseActive(0)
    , m_RefreshTimer(1.0f)
    , m_ShowWeaponList(1)
    , m_LastShowWeaponList(1)
    , m_UsingTradeLane(0)
    , m_TurretView(0)
    , m_RearView(0)
    , m_WeaponTopRow(0)
    , m_PendingExpandedSync(1)
    , m_DockingOrTradeLaneCaption(0)
{
    // FUN_004da170. m_HomePosition, m_ShowWeaponList / m_LastShowWeaponList and the HUDItem name are
    // written before the Create call; the rest after it (Create reads none of them).
    g_HUDStatus = this;

    m_HomePosition.x = 0.295f;   // +0x4d0 (retail +0x4d4)
    m_HomePosition.y = -0.367f;
    m_HomePosition.z = 0.0f;

    CHUDItem::m_Name = "Test_Status";
    CHUD_Status::Create(nullptr, nullptr);   // direct (non-virtual) call
    CWin3D::SetName("HUD_Status");
    m_ClassName = "HUD_Status";

    m_HitCenter.x = 0.418f;      // +0x4b0 (retail +0x4b4)
    m_HitCenter.y = -0.29f;
    m_HitCenter.z = -1.0f;
    m_HitHalfWidth = 0.11f;      // +0x4bc (retail +0x4c0)
    m_HitHalfHeight = 0.11f;     // +0x4c0 (retail +0x4c4)

    for (unsigned index = 0; index < 0x3b; ++index)
    {
        RegisterEvent(g_StatusCommandIDs[index]);
    }
}

CHUD_Status::~CHUD_Status()
{
    // FUN_004da740: then the member and base destructors, in retail's order.
    g_HUDStatus = nullptr;
}

void CHUD_Status::HideExpandedControls(bool hideFlag)
{
    // LAB_004db120.
    uintptr_t const hide = (uintptr_t)(hideFlag ? 1u : 0u);
    if (m_ShowWeaponList != 0)
    {
        for (int index = 0; index < 10; ++index)
        {
            m_WeaponText[index]->SetProperty(WIN_PROP_HIDE, hide, 0);
            m_WeaponNumberText[index]->SetProperty(WIN_PROP_HIDE, hide, 0);
            m_AmmoText[index]->SetProperty(WIN_PROP_HIDE, hide, 0);
        }
        m_WeaponListScroll->SetProperty(WIN_PROP_HIDE, hide, 0);
    }
    m_ViewPanel->SetProperty(WIN_PROP_HIDE, hide, 0);
    m_CloseButton->SetProperty(WIN_PROP_HIDE, hide, 0);
}

bool CHUD_Status::Create(CWin3D* newParent, void* data)
{
    // FUN_004da930 (this = the WinControl face). No result is tested for null.
    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector const backgroundPos = {0.3387f, -0.243f, -0.91f};
    m_ViewPanel = CreateStaticControl("StatusBackground", "Interface\\hud\\HUD_shipinfo.cmp",
                                    &backgroundPos, nullptr, &zero, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0,
                                    &zero);

    Vector const minimizedPos = {0.4101f, -0.37f, -1.0f};
    m_MinimizedFrame = CreateStaticControl("StatusMinimizedFrame",
                                         "Interface\\hud\\HUD_shipinfo_min.cmp", &minimizedPos,
                                         nullptr, &zero, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero);

    m_HalfExtents = {0.105f, 0.02f, 0.0f};
    m_HitOffset = {0.4f, -0.371f, 0.0f};

    // The open button sits at m_HomePosition.
    Vector const openHalf = {0.02f, 0.02f, 0.0f};
    m_ToggleButton = CreateButtonControl("HudStatusOpen", "interface\\hud\\hud_ShipInfo_button.3db",
                                       nullptr, "ui_window_open", nullptr, &m_HomePosition,
                                       nullptr, &openHalf, 0, 1, 0, 0, IDS_TIP_HUD_PLAYER_STATUS, 0, 0);
    m_ToggleButton->SetProperty(BUTTON_PROP_SPIN, 1, 0);

    // Ten rows. Step = float(Index * 0.018f) (DAT_005d3ee8). The number column is -0.199f
    // (DAT_005d8768) - Step; the name and ammo columns are -0.199 (the double DAT_005d8750)
    // - Step, rounded once to float and reused. The double subtraction rounds to the same float
    // as the x87 extended one for all ten rows.
    // 0.016999999f is 0x3c8b4395 (the name columns); the ammo column's 0.017f is 0x3c8b4396.
    char controlName[64];
    for (int index = 0; index < 10; ++index)
    {
        sprintf(controlName, "WeaponNumberText%d", index);
        float const step = (float)index * 0.018f;
        Vector const numberPos = {0.27f, -0.199f - step, 0.0f};
        m_WeaponNumberText[index] = CreateTextControl(controlName, "HudSmall", &numberPos, nullptr,
                                                    0.02f, 0.016999999f, 1.0f,
                                                    (unsigned)(0x515 + index), FONT_ALIGN_CENTER, 0, 1);
        m_WeaponNumberText[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        sprintf(controlName, "WeaponText%d", index);
        float const rowY = (float)(-0.199 - (double)step);
        Vector const textPos = {0.288f, rowY, 0.0f};
        m_WeaponText[index] = CreateTextControl(controlName, "HudSmall", &textPos, nullptr, 0.165f,
                                              0.016999999f, 1.0f, 0, FONT_ALIGN_START, 0, 1);
        m_WeaponText[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        sprintf(controlName, "AmmoText%d", index);
        Vector const ammoPos = {0.458f, rowY, 0.0f};
        m_AmmoText[index] = CreateTextControl(controlName, "HudSmall", &ammoPos, nullptr, 0.04f, 0.017f,
                                            1.0f, IDS_ZERO, FONT_ALIGN_START, 0, 1);
        m_AmmoText[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        m_WeaponNumberText[index]->Hide();
        m_WeaponText[index]->Hide();
        m_AmmoText[index]->Hide();
    }

    Vector const smallHalf = {0.014f, 0.014f, 0.0f};

    Vector const closePos = {0.383f, -0.307f, -0.5f};
    m_CloseButton = CreateButtonControl("StatusCloseButton", "interface\\NeuroNet\\Inventory\\x.3db",
                                      nullptr, "ui_select_item", nullptr, &closePos, nullptr,
                                      &smallHalf, 0, 1, 0, 0, IDS_TIP_CLOSE, 0, 0);

    Vector const repairPos = {0.341f, -0.371f, 0.0f};
    m_RepairButton = CreateButtonControl("HudRepairButton", "interface\\hud\\HUD_repairactivate.3db",
                                       nullptr, "ui_item_select", nullptr, &repairPos, nullptr,
                                       &smallHalf, 0, 1, 0, 0, IDS_TIP_START_NANOBOTS, 0, USER_REPAIR_HEALTH);
    Vector const repairCountPos = {0.347f, -0.359f, 0.0f};
    m_RepairCountText = CreateTextControl("RepairCountText", "HudSmall", &repairCountPos, nullptr,
                                        0.034f, 0.03f, 0.8f, 0, FONT_ALIGN_CENTER, IDS_TIP_NANOBOTS_AVAILABLE, 1);
    m_RepairCountText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_StatusCountPlaceholder),
                                 0x10);

    Vector const batteryPos = {0.397f, -0.371f, 0.0f};
    m_UseBatteryButton = CreateButtonControl("UseBatteryButton",
                                           "interface\\hud\\HUD_shieldgaugeicon.3db", nullptr,
                                           "ui_item_select", nullptr, &batteryPos, nullptr,
                                           &smallHalf, 0, 1, 0, 0, IDS_TIP_USE_SHIELD_BATTERY, 0, USER_REPAIR_SHIELD);
    Vector const batteryCountPos = {0.404f, -0.359f, 0.0f};
    m_BatteryCountText = CreateTextControl("BatteryCountText", "HudSmall", &batteryCountPos, nullptr,
                                         0.034f, 0.03f, 0.8f, 0, FONT_ALIGN_CENTER, IDS_TIP_SHIELD_BATTERIES_AVAILABLE, 1);
    m_BatteryCountText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_StatusCountPlaceholder),
                                  0x10);

    // The scroll bar, then HUDItem slot 13 (virtual) with 1.
    Vector const scrollPos = {0.49f, -0.234f, -1.0f};
    m_WeaponListScroll = CreateUIScroll("WeaponListScroll", &scrollPos, 0.016f, 0.118f, 0, 5, 10, 0);
    HideExpandedControls(true);

    // The special-mode captions, both hidden.
    Vector const specialPos = {-0.513f, -0.29f, 0.0f};
    m_SpecialModeText = CreateTextControl("SpecialModeText", "PageHeader", &specialPos, nullptr,
                                        1.022f, 0.03f, 1.5f, 0, FONT_ALIGN_CENTER, 0, 1);
    Vector const cancelPos = {-0.513f, -0.321f, 0.0f};
    m_SpecialModeTextCancel = CreateTextControl("SpecialModeTextCancel", "Normal", &cancelPos,
                                              nullptr, 1.028f, 0.03f, 1.3f, 0, FONT_ALIGN_CENTER, 0, 1);
    m_SpecialModeText->HideAndDeactivate();
    m_SpecialModeTextCancel->HideAndDeactivate();

    RebuildWeaponList();

    Vector const lootPos = {0.21f, -0.37f, 0.0f};
    m_LootButton = CreateButtonControl("LootButton", "interface\\HUD\\HUD_loot_bw.3db", nullptr,
                                     "ui_select_item", nullptr, &lootPos, nullptr, &smallHalf, 0, 1,
                                     0, 0, IDS_TIP_COLLECT_LOOT, 0, USER_COLLECT_LOOT);
    m_LootButton->HideAndDeactivate();

    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&m_Position);
    return CWin3D::Create(newParent, data);
}

int CHUD_Status::FindHardpointRow(char const* hardpoint)
{
    // FUN_004dd730. The cache first, matched case-sensitively. strlen runs on every entry, so a
    // null name with a non-empty cache faults here, as in retail.
    for (std::vector<HUDStatusHPRow>::const_iterator it = m_HPRowCache.begin();
         it != m_HPRowCache.end(); ++it)
    {
        if (it->hardpoint.compare(0, it->hardpoint.size(), hardpoint, std::strlen(hardpoint)) == 0)
        {
            return it->row;
        }
    }

    // No name, no selected ship archetype (FUN_004c3e10) or no Ship record -> 0, nothing
    // cached.
    if (hardpoint == nullptr)
    {
        return 0;
    }
    unsigned const shipID = GetPlayerShipArchetypeIDRetail();
    if (shipID == 0)
    {
        return 0;
    }
    Archetype::CShipArchetype const* const shipArch = Archetype::GetShip(shipID);
    if (shipArch == nullptr)
    {
        return 0;
    }

    // Every hp type whose hardpoint list names Hardpoint (DACOM stricmp), once per matching
    // name.
    std::vector<int> types;
    int const groupCount = (int)shipArch->m_LegalHps.size();
    for (int group = 0; group < groupCount; ++group)
    {
        Archetype::LegalHPTypes const& legal = shipArch->m_LegalHps[group];
        int const nameCount = (int)legal.hardpoints.size();
        for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
        {
            if (_stricmp(hardpoint, legal.hardpoints[nameIndex].m_Value) == 0)
            {
                types.push_back((int)legal.type);
            }
        }
    }
    if (types.empty())
    {
        return 0; // nothing cached either
    }

    // The row of the caption table (FUN_00584710 rows, FUN_00584720 type) holding the largest
    // matched type; signed compares, the first such row wins.
    int bestRow = 0;
    int bestType = 0;
    int const rowCount = ShipViewHPTypeTableCount();
    for (int row = 0; row < rowCount; ++row)
    {
        int const type = ShipViewHPTypeTableType(row);
        for (int index = 0; index < (int)types.size(); ++index)
        {
            if (type == types[index] && type > bestType)
            {
                bestType = type;
                bestRow = row;
            }
        }
    }

    // Cache {Hardpoint, BestRow} at the end (FUN_004df080).
    HUDStatusHPRow entry;
    entry.hardpoint.assign(hardpoint, std::strlen(hardpoint));
    entry.row = bestRow;
    m_HPRowCache.insert(m_HPRowCache.end(), 1, entry);
    return bestRow;
}

void CHUD_Status::RebuildWeaponList()
{
    // FUN_004dd9e0.
    m_Weapons.erase(m_Weapons.begin(), m_Weapons.end());

    // The player ship's launchers (traverser mask 0xe0), gathered in a local vector. The walk
    // stops at the first item CELauncher::cast rejects.
    std::vector<HUDStatusWeapon> found;
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        CObject* const object = const_cast<CObject*>(player->Cobject());
        if (object != nullptr &&
            IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        {
            CEqObj* const owner = static_cast<CEqObj*>(object);
            EquipTraverser walk(EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN);
            CELauncher* launcher = CELauncher::Cast(owner->GetMutableEquipManager().Traverse(walk));
            while (launcher != nullptr)
            {
                Archetype::CEquipmentArchetype* const arch = launcher->GetArch(); // +0x0c, read first
                EquipDesc desc;
                // The hardpoint when GetEquipDesc succeeds, else null.
                char const* hardpointName = nullptr;
                if (launcher->GetEquipDesc(desc))
                {
                    hardpointName = desc.m_Hardpoint;
                }
                HUDStatusWeapon row;
                row.sortKey = FindHardpointRow(hardpointName);
                row.subID = launcher->GetID();
                row.active = launcher->IsActive() ? 1 : 0;
                row.idsName = arch->m_IDsName;
                row.ammoCount = launcher->GetAmmoCount();
                // strlen on the name, no null test (as retail).
                row.hardpoint.assign(hardpointName, std::strlen(hardpointName));
                found.insert(found.end(), row); // FUN_004de8b0
                launcher = CELauncher::Cast(owner->GetMutableEquipManager().Traverse(walk));
            }
        }
    }

    // An index vector 0..Count-1.
    int const count = (int)found.size();
    std::vector<int> order;
    for (int index = 0; index < count; ++index)
    {
        order.insert(order.end(), index);
    }

    // Bubble sort of the indices, swapping a pair when the first has the smaller sortKey or, on
    // equal keys, the smaller name (DACOM stricmp < 0) -- so the indices end up in descending
    // order.
    int const last = count - 1;
    bool sorted = true;
    do
    {
        sorted = true;
        if (last <= 0)
        {
            break;
        }
        for (int index = 0; index < last; ++index)
        {
            HUDStatusWeapon const& first = found[order[index]];
            HUDStatusWeapon const& second = found[order[index + 1]];
            bool swapFlag = false;
            if (first.sortKey < second.sortKey)
            {
                swapFlag = true;
            }
            else if (first.sortKey == second.sortKey &&
                     _stricmp(first.hardpoint.c_str(), second.hardpoint.c_str()) < 0)
            {
                swapFlag = true;
            }
            if (!swapFlag)
                continue;

            int const swap = order[index];
            order[index] = order[index + 1];
            order[index + 1] = swap;
            sorted = false;
        }
    } while (!sorted);

    // Copied into Weapons from the last index down, each inserted at the end, the name re-read
    // through CStr().
    for (int index = last; index >= 0; --index)
    {
        HUDStatusWeapon const& source = found[order[index]];
        HUDStatusWeapon copy;
        copy.subID = source.subID;
        copy.ammoCount = source.ammoCount;
        copy.idsName = source.idsName;
        copy.active = source.active;
        copy.hardpoint = source.hardpoint.c_str();
        copy.sortKey = source.sortKey;
        m_Weapons.insert(m_Weapons.end(), 1, copy);
    }
}

void CHUD_Status::RefreshWeaponRows()
{
    // FUN_004de0a0.
    RebuildWeaponList();

    // The top row is clamped (unsigned compare) to Count - 10, or to 0 while the list fits.
    int const count = (int)m_Weapons.size();
    int maxTop = 0;
    if (count > 10)
    {
        maxTop = count - 10;
    }
    if ((unsigned)m_WeaponTopRow > (unsigned)maxTop)
    {
        m_WeaponTopRow = maxTop;
    }

    // The cursor ray -- the cursor pixel onto the near plane of the Win3D camera DAT_0067dbf8,
    // through a copy of its orientation DAT_0067dbfc, then normalised.
    CSpaceCamera* const cam = Win3DGetCamera();
    int cursorX = 0;
    int cursorY = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
    Vector local;
    local.x = (float)(((double)cursorX - cam->GetScreenCenterX()) /
                                 cam->GetXScale() * cam->GetStoredZNear());
    local.y = (float)(((double)cursorY - cam->GetScreenCenterY()) /
                                 cam->GetYScale() * cam->GetStoredZNear());
    local.z = -cam->GetStoredZNear();
    Matrix orientation;
    orientation = cam->GetWorld();
    if (g_HUDStatusMath == nullptr)
    {
        g_HUDStatusMath = Acquire3DMathEngine();
    }
    Vector world;
    g_HUDStatusMath->TransformMatrix(world, orientation, local);
    double const inv = 1.0 / sqrt((double)world.x * world.x +
                                  (double)world.y * world.y +
                                  (double)world.z * world.z);
    Vector ray;
    ray.x = (float)(world.x * inv);
    ray.y = (float)(world.y * inv);
    ray.z = (float)(world.z * inv);

    // Up to ten rows from m_WeaponTopRow (signed compares against Count). The active launcher's
    // row is DAT_00679bac, the rest DAT_00679bb0; a hovered row is pulsed unless the mouse pick
    // is blocked.
    int row = m_WeaponTopRow;
    if (row >= count)
    {
        return;
    }
    for (int slot = 0;;)
    {
        unsigned long color = g_NNPaletteCyan;
        if (m_Weapons[row].active != 0)
        {
            color = g_NNPaletteGreen;
        }
        if (m_WeaponNumberText[slot]->HitTest(&ray) || m_WeaponText[slot]->HitTest(&ray) ||
            m_AmmoText[slot]->HitTest(&ray))
        {
            if (!HUDIsMousePickBlocked())
            {
                unsigned long pulsed = 0;
                NNUIPulseBlendFromARGB(&pulsed, color);
                color = pulsed;
            }
        }
        m_WeaponNumberText[slot]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);
        m_WeaponText[slot]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);
        m_AmmoText[slot]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);

        ++slot;
        if (slot >= 10)
        {
            break;
        }
        ++row;
        if (row >= count)
        {
            break;
        }
    }
}

void CHUD_Status::Draw()
{
    // FUN_004db2c0 (this = the WinControl face).
    if (CSpaceApp::IsInitInProgress())
    {
        return;
    }
    if (IsLetterboxVisible())
    {
        return;
    }

    // While either animation runs, the loot button draws itself when it exists and its Flags
    // bit 1 is set -- the only null test here is retail's.
    if ((CButtonMover::IsActive() || CButtonScaler::IsActive()) && m_LootButton != nullptr &&
        m_LootButton->HasFlag(WIN3D_VISIBLE))
    {
        m_LootButton->Draw();
    }

    // While the scaler runs only the background draws.
    if (CButtonScaler::IsActive())
    {
        m_ViewPanel->Draw();
        return;
    }

    // HUD_Target_Base's Draw is FUN_004e7890.
    RefreshWeaponRows();
    CHUDTargetBase::Draw();
}

void CHUD_Status::SetTarget(IObjRW* newTarget)
{
    // LAB_004db0d0: HUDItem::SetTarget non-virtually, SetViewObject virtually, then the weapon
    // groups (DAT_00674c0c) get the view watcher's object.
    CHUDItem::SetTarget(newTarget);
    SetViewObject(newTarget);
    g_WeaponGroups.SetShip(WatchedObject(m_ViewObject));
}

void CHUD_Status::ToggleExpanded()
{
    // LAB_004dccf0 (this = the HUDItem face). Nothing while either animation runs.
    if (CButtonMover::IsActive())
    {
        return;
    }
    if (CButtonScaler::IsActive())
    {
        return;
    }

    if (m_Expanded == 0)
    {
        // Opening, stage 1 -- the minimized controls slide down to -0.4 over 0.3 s
        // (DAT_005d8488); OnMoveFinished continues.
        CButtonMover::Start(0.3f);
        Vector const toggleEnd = {0.371f, -0.27f, 0.0f};
        CButtonMover::AddButton(m_ToggleButton, &m_HomePosition, &toggleEnd);
        Vector const frameStart = {0.4101f, -0.37f, -1.0f};
        Vector const frameEnd = {0.4101f, -0.4f, -1.0f};
        CButtonMover::AddButton(m_MinimizedFrame, &frameStart, &frameEnd);
        Vector const repairStart = {0.341f, -0.371f, 0.0f};
        Vector const repairEnd = {0.341f, -0.4f, 0.0f};
        CButtonMover::AddButton(m_RepairButton, &repairStart, &repairEnd);
        Vector const repairCountStart = {0.347f, -0.359f, 0.0f};
        Vector const repairCountEnd = {0.347f, -0.4f, 0.0f};
        CButtonMover::AddButton(m_RepairCountText, &repairCountStart, &repairCountEnd);
        Vector const batteryStart = {0.397f, -0.371f, 0.0f};
        Vector const batteryEnd = {0.397f, -0.4f, 0.0f};
        CButtonMover::AddButton(m_UseBatteryButton, &batteryStart, &batteryEnd);
        Vector const batteryCountStart = {0.404f, -0.359f, 0.0f};
        Vector const batteryCountEnd = {0.404f, -0.4f, 0.0f};
        CButtonMover::AddButton(m_BatteryCountText, &batteryCountStart, &batteryCountEnd);
        m_RefreshTimer = 1.0f; // DAT_005d8484
        return;
    }

    // Closing, stage 1 -- the background shrinks 1.0 -> 0.1 over 0.3 s (OnScaleFinished
    // continues), and the weapon rows and the scroll bar are hidden.
    HideExpandedControls(true);
    CButtonScaler::Start(0.3f);
    CButtonScaler::AddButton(m_ViewPanel, 1.0f, 0.1f);
    for (int index = 0; index < 10; ++index)
    {
        m_WeaponNumberText[index]->Hide();
        m_WeaponText[index]->Hide();
        m_AmmoText[index]->Hide();
    }
    m_WeaponListScroll->Hide();
}

void CHUD_Status::OnMoveFinished()
{
    // LAB_004dcf80 (this = the ButtonMover face at +0x364).
    m_RefreshTimer = 1.0f;

    if (m_Expanded == 0)
    {
        // Opening, stage 2 -- the toggle button and the minimized frame are hidden, and the
        // background grows 0.1 -> 1.0 over 0.3 s.
        HideExpandedControls(true);
        m_ToggleButton->HideAndDeactivate();
        m_MinimizedFrame->HideAndDeactivate();
        CButtonScaler::Start(0.3f);
        CButtonScaler::AddButton(m_ViewPanel, 0.1f, 1.0f);
        CButtonScaler::Update();
        return;
    }

    // Closing, done -- collapsed, session flag 2 cleared, and the minimized hit box back.
    m_Expanded = 0;
    SetGameSessionFlags(SESSION_STATUS_PANEL_EXPANDED, false);
    m_HalfExtents = {0.105f, 0.02f, 0.0f};
    m_HitOffset = {0.4f, -0.371f, 0.0f};
}

void CHUD_Status::OnScaleFinished()
{
    // LAB_004dd080 (this = the ButtonScaler face at +0x4dc (retail +0x4e0)).
    if (m_Expanded == 0)
    {
        // Opening, done -- expanded, session flag 2 set, the repair / battery controls placed
        // on the panel, the weapon rows and the scroll bar shown when m_ShowWeaponList is set,
        // the minimized frame hidden, and the expanded hit box.
        m_Expanded = 1;
        SetGameSessionFlags(SESSION_STATUS_PANEL_EXPANDED, true);
        HideExpandedControls(false);
        Vector const repairPos = {0.3f, -0.171f, 0.0f};
        m_RepairButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&repairPos), 0);
        Vector const repairCountPos = {0.306f, -0.16f, 0.0f};
        m_RepairCountText->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&repairCountPos), 0);
        Vector const batteryPos = {0.357f, -0.171f, 0.0f};
        m_UseBatteryButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&batteryPos), 0);
        Vector const batteryCountPos = {0.365f, -0.16f, 0.0f};
        m_BatteryCountText->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&batteryCountPos), 0);
        if (m_ShowWeaponList != 0)
        {
            for (int index = 0; index < 10; ++index)
            {
                m_WeaponNumberText[index]->Show();
                m_WeaponText[index]->Show();
                m_AmmoText[index]->Show();
            }
            m_WeaponListScroll->Show();
        }
        m_MinimizedFrame->Hide();
        m_HalfExtents = {0.131f, 0.117f, 0.0f};
        m_HitOffset = {0.376f, -0.267f, 0.0f};
        return;
    }

    // Closing, stage 2 -- the minimized frame shown, the repair / battery controls put at -0.4
    // and, with the frame and the toggle button, slid back up over 0.3 s; OnMoveFinished
    // finishes.
    m_MinimizedFrame->Show();
    CButtonMover::Start(0.3f);
    Vector const toggleStart = {0.371f, -0.27f, 0.0f};
    CButtonMover::AddButton(m_ToggleButton, &toggleStart, &m_HomePosition);
    Vector const repairLow = {0.341f, -0.4f, 0.0f};
    m_RepairButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&repairLow), 0);
    Vector const repairCountLow = {0.347f, -0.4f, 0.0f};
    m_RepairCountText->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&repairCountLow), 0);
    Vector const batteryLow = {0.397f, -0.4f, 0.0f};
    m_UseBatteryButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&batteryLow), 0);
    Vector const batteryCountLow = {0.404f, -0.4f, 0.0f};
    m_BatteryCountText->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&batteryCountLow), 0);
    Vector const repairHome = {0.341f, -0.371f, 0.0f};
    CButtonMover::AddButton(m_RepairButton, &repairLow, &repairHome);
    Vector const repairCountHome = {0.347f, -0.359f, 0.0f};
    CButtonMover::AddButton(m_RepairCountText, &repairCountLow, &repairCountHome);
    Vector const batteryHome = {0.397f, -0.371f, 0.0f};
    CButtonMover::AddButton(m_UseBatteryButton, &batteryLow, &batteryHome);
    Vector const batteryCountHome = {0.404f, -0.359f, 0.0f};
    CButtonMover::AddButton(m_BatteryCountText, &batteryCountLow, &batteryCountHome);
    Vector const frameLow = {0.4101f, -0.4f, -1.0f};
    Vector const frameHome = {0.4101f, -0.37f, -1.0f};
    CButtonMover::AddButton(m_MinimizedFrame, &frameLow, &frameHome);
    m_RefreshTimer = 1.0f;
}

void CHUD_Status::ToggleLauncher(unsigned short subID)
{
    // FUN_004db930 (this = the HUDItem face). Only a launcher of the target.
    CEquip* const equip = FindTargetEquip(subID); // FUN_004e7e20
    if (equip == nullptr)
    {
        return;
    }
    if (CELauncher::Cast(equip) == nullptr)
    {
        return;
    }

    // UI sound slot 0x17, then the toggle record (id 0x19) through FUN_0054bcb0.
    PlayOrRewindUISoundSlot(UI_SOUND_HUD_WEAPON_SELECT);
    SpaceSendActivateItem(subID, ACTIVATE_SUB_OP_TOGGLE);

    // The ship of the HUDItem target, used without a null test.
    CShip* const ship = HUDShipOfObjRw(WatchedObject(m_Target));

    // The ship's target object when it is a CSimple.
    CSimple* targetObject = nullptr;
    if (ship->GetTarget() != nullptr)
    {
        CObject const* const object = ship->GetTarget()->Cobject();
        if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE))
        {
            targetObject = static_cast<CSimple*>(const_cast<CObject*>(object));
        }
    }

    // An active gun is aimed there.
    CEGun* const gun = CEGun::Cast(equip);
    if (equip->IsActive() && gun != nullptr)
    {
        gun->SetTarget(targetObject, ship->GetSubTarget());
    }

    g_WeaponGroups.StoreActive(g_WeaponGroups.GetCurrent());
}

bool CHUD_Status::MouseEvent(Win3DMouseEvent const* event)
{
    // LAB_004db8f0 (this = the WinControl face). Always consumed.
    if (event->button != WIN3D_MOUSE_LEFT)
        return true;

    NNToolTipHideGlobal();
    unsigned short const subID = m_SubTargetID;
    if (subID != SUBOBJ_ID_NONE && event->action == WIN3D_MOUSE_PRESS)
    {
        ToggleLauncher(subID);
    }
    return true;
}

intptr_t CHUD_Status::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // FUN_004db1c0 (this = the WinControl face).
    if (msg == WIN_NOTIFY_CLICK)
    {
        // The close button (not forwarded to the base).
        if (a == reinterpret_cast<uintptr_t>(m_CloseButton))
        {
            ToggleExpanded();
            return 1;
        }

        // A weapon row's text (name, number, ammo -- in that order) toggles the launcher at
        // m_WeaponTopRow + row and restarts RefreshTimer. Retail (0x004db26c) tests only the row
        // against the count, so a top row the scroll bar set since the last clamp can index past
        // the end; the port tests the index it reads.
        int row = 0;
        for (; row < 10; ++row)
        {
            if (a == reinterpret_cast<uintptr_t>(m_WeaponText[row]) ||
                a == reinterpret_cast<uintptr_t>(m_WeaponNumberText[row]) ||
                a == reinterpret_cast<uintptr_t>(m_AmmoText[row]))
            {
                break;
            }
        }
        if (row < 10 && (unsigned)(m_WeaponTopRow + row) < m_Weapons.size())
        {
            ToggleLauncher(m_Weapons[m_WeaponTopRow + row].subID);
            m_RefreshTimer = 1.0f;
        }
    }
    else if (msg == WIN_NOTIFY_SCROLL_VALUE)
    {
        if (!HUDIsMousePickBlocked() && a == reinterpret_cast<uintptr_t>(m_WeaponListScroll))
        {
            m_WeaponTopRow = (int)b;
            m_RefreshTimer = 1.0f;
        }
    }

    return CHUDTargetBase::SetProperty(msg, a, b); // FUN_004e7950
}

// Helpers local to this file.
namespace
{
    // DAT_00674aa5 / DAT_00674aa6 (.bss, 0 at load) -- the last IsMouseFlightUnlocked /
    // IsMouseFlightHoldThresholdReached Update saw. Only Update reads or writes them.
    unsigned char g_StatusLastMouseFlightUnlocked = 0;
    unsigned char g_StatusLastMouseFlightHoldReached = 0;

    // Retail's shared scratch buffers (TextScratch.h): the special-mode caption's format
    // is DAT_0066dc60, its line and the weapon rows' name scratch DAT_0066fc60. Each capacity
    // passed is DAT_006119f8.
    wchar_t* const g_StatusScratchFormat = g_NNTextScratchA; // DAT_0066dc60
    wchar_t* const g_StatusScratchLine = g_NNTextScratchB;   // DAT_0066fc60
} // namespace

void CHUD_Status::Update()
{
    // LAB_004db340 (this = the WinControl face).

    // Once the view object is live, sync the panel with session flag 2.
    if (m_PendingExpandedSync != 0 && WatchedObject(m_ViewObject) != nullptr)
    {
        m_PendingExpandedSync = 0;
        unsigned char const flag = TestGameSessionFlags(SESSION_STATUS_PANEL_EXPANDED) ? 1 : 0;
        if (flag != m_Expanded)
        {
            ToggleExpanded();
        }
    }

    // The captions follow the mouse-flight state.
    if ((IsMouseFlightUnlocked() ? 1 : 0) != g_StatusLastMouseFlightUnlocked) // FUN_004c7270
    {
        UpdateSpecialModeCaptions();
        g_StatusLastMouseFlightUnlocked = IsMouseFlightUnlocked() ? 1 : 0;
    }
    if ((IsMouseFlightHoldThresholdReached() ? 1 : 0) != g_StatusLastMouseFlightHoldReached) // FUN_004c7c60
    {
        UpdateSpecialModeCaptions();
        g_StatusLastMouseFlightHoldReached = IsMouseFlightHoldThresholdReached() ? 1 : 0;
    }

    // The player ship and its behaviour manager.
    CShip* const ship = HUDShipOfObjRw(GetPlayerObjRW());
    if (ship != nullptr)
    {
        IBehaviorManager* const behavior = ship->GetBehaviorInterface();
        if (behavior != nullptr)
        {
            if (behavior->GetAllowUserSteering() == 0 && !ship->IsUsingTradelane() &&
                behavior->GetDockingPortStatus() != 0)
            {
                // Ids 0x63b shown, the cancel caption hidden; with a target whose m_TypeBits has
                // bit 7, the cancel caption gets the target's caption.
                m_SpecialModeText->SetProperty(TEXT_PROP_SET_IDS, 0x63b, 0);
                m_SpecialModeText->ShowAndActivate();
                m_SpecialModeTextCancel->HideAndDeactivate();
                m_DockingOrTradeLaneCaption = 1;
                IObjRW* const shipTarget = ship->GetTarget();
                if (shipTarget != nullptr)
                {
                    CObject* object = const_cast<CObject*>(shipTarget->Cobject());
                    if (object != nullptr &&
                        !IsObjectClass(object, CObject::CLASS_SIMPLE))
                    {
                        object = nullptr;
                    }
                    // m_TypeBits is read with no null test (retail faults on a target without a
                    // CSimple).
                    CSimple* const simple = static_cast<CSimple*>(object);
                    if ((simple->GetType() & OBJ_TRADELANE_RING) != 0)
                    {
                        if (HUDBuildObjectCaption(simple, &m_Caption, CAPTION_LOCATION, false))
                        {
                            m_SpecialModeTextCancel->SetProperty(
                                TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_Caption.m_Text), 0);
                            m_SpecialModeTextCancel->ShowAndActivate();
                        }
                    }
                }
            }
            else if (m_DockingOrTradeLaneCaption != 0 || ship->IsUsingTradelane())
            {
                if (ship->IsUsingTradelane())
                {
                    m_SpecialModeTextCancel->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_Caption.m_Text), 0);
                    m_SpecialModeTextCancel->ShowAndActivate();
                    m_DockingOrTradeLaneCaption = 1;
                }
                else
                {
                    m_DockingOrTradeLaneCaption = 0;
                    m_SpecialModeText->HideAndDeactivate();
                    m_SpecialModeTextCancel->HideAndDeactivate();
                    UpdateSpecialModeCaptions();
                }
            }
        }
    }

    // Nothing more while either animation runs.
    CHUDTargetBase::Update();   // FUN_004e7980
    CButtonScaler::Update();
    if (!CButtonMover::IsActive() && !CButtonScaler::IsActive())
    {
        // m_ShowWeaponList changed -- the rows and the scroll bar follow it.
        if (m_ShowWeaponList != m_LastShowWeaponList)
        {
            m_LastShowWeaponList = m_ShowWeaponList;
            m_RefreshTimer = 1.0f;
            if (m_ShowWeaponList == 0)
            {
                for (int index = 0; index < 10; ++index)
                {
                    m_WeaponNumberText[index]->Hide();
                    m_WeaponText[index]->Hide();
                    m_AmmoText[index]->Hide();
                }
                m_WeaponListScroll->Hide();
                m_RefreshTimer = 1.0f;
            }
            else
            {
                for (int index = 0; index < 10; ++index)
                {
                    m_WeaponNumberText[index]->Show();
                    m_WeaponText[index]->Show();
                    m_AmmoText[index]->Show();
                }
                m_WeaponListScroll->Show();
            }
        }

        // The first update with a live view object selects weapon group 0 -- stored from the
        // active launchers when it does not exist yet.
        if (m_PendingWeaponGroupInit != 0 && WatchedObject(m_ViewObject) != nullptr)
        {
            m_PendingWeaponGroupInit = 0;
            if (g_WeaponGroups.FindGroupIndex(0) == -1)
            {
                g_WeaponGroups.StoreActive(0);
                g_WeaponGroups.SetCurrent(0);
            }
            else
            {
                g_WeaponGroups.Activate(0);
            }
        }

        // With a live HUDItem target, the rest runs once RefreshTimer plus the frame time (kept
        // on the FPU) passes 1.0; <= 1.0 and NaN skip. The sum is stored before the test and
        // 1.0 taken off after it.
        if (WatchedObject(m_Target) != nullptr)
        {
            double const sum = GetClientFrameTimeCapped() + (double)m_RefreshTimer;
            m_RefreshTimer = (float)sum;
            if (sum > 1.0)
            {
                m_RefreshTimer = (float)(sum - 1.0);
                if (!CButtonMover::IsActive() && !CButtonScaler::IsActive())
                {
                    m_ThrustersOn = 0;
                    m_HasThruster = 0;
                    m_UsingTradeLane = 0;
                    m_CruiseActive = 0;

                    IObjRW* const player = GetPlayerObjRW();
                    if (player != nullptr)
                    {
                        // The first mine dropper and the first countermeasure dropper are asked
                        // for their ammo count; both answers are dropped (as retail).
                        CObject* const object = const_cast<CObject*>(player->Cobject());
                        if (object != nullptr &&
                            IsObjectClass(object, CObject::CLASS_EQ_OBJ))
                        {
                            CEqObj* const owner = static_cast<CEqObj*>(object);
                            EquipTraverser mineWalk(EQUIP_TYPE_MINE_DROPPER);
                            CEquip* const mine = owner->GetMutableEquipManager().Traverse(mineWalk);
                            if (mine != nullptr)
                            {
                                CELauncher* const launcher = CELauncher::Cast(mine);
                                if (launcher != nullptr)
                                {
                                    launcher->GetAmmoCount();
                                }
                            }
                            EquipTraverser cmWalk(EQUIP_TYPE_CM_DROPPER);
                            CEquip* const cm = owner->GetMutableEquipManager().Traverse(cmWalk);
                            if (cm != nullptr)
                            {
                                CELauncher* const launcher = CELauncher::Cast(cm);
                                if (launcher != nullptr)
                                {
                                    launcher->GetAmmoCount();
                                }
                            }
                        }

                        // The ship-state bytes. When the chain gives no ship retail goes on with
                        // a null ship and faults; the port does the same.
                        CShip* const playerShip = HUDShipOfObjRw(GetPlayerObjRW());
                        if (playerShip != nullptr)
                        {
                            m_ThrustersOn = playerShip->AnyThrustersOn() ? 1 : 0;
                        }
                        if (playerShip->IsUsingTradelane())
                        {
                            m_UsingTradeLane = 1;
                        }
                        if (playerShip->IsCruiseActive())
                        {
                            m_CruiseActive = 1;
                        }
                        if (playerShip->GetEquipManager().FindFirst(EQUIP_TYPE_THRUSTER) != nullptr)
                        {
                            m_HasThruster = 1;
                        }
                    }

                    UpdateRepairBatteryCounts();
                    if (IsLootInReach())
                    {
                        m_LootButton->ShowAndActivate();
                    }
                    else
                    {
                        m_LootButton->HideAndDeactivate();
                    }
                    if (m_Expanded != 0)
                    {
                        ShowWeaponRows();
                    }
                }
            }
        }
    }

    // Also reached while an animation runs: the toggle button is hidden while the panel is open
    // and the mover is idle.
    uintptr_t const hideToggle = (m_Expanded != 0 && !CButtonMover::IsActive()) ? 1u : 0u;
    m_ToggleButton->SetProperty(WIN_PROP_HIDE, hideToggle, 0);
}

void CHUD_Status::UpdateSpecialModeCaptions()
{
    // FUN_004dca20 (this = the HUDItem face).
    // The player ship: in a tradelane, and whether the current behaviour is 10.
    bool tradelane = false;
    bool hideText = false;
    CShip* const ship = HUDShipOfObjRw(GetPlayerObjRW());
    if (ship != nullptr)
    {
        if (ship->IsUsingTradelane())
        {
            tradelane = true;
        }
        IBehaviorManager* const behavior = ship->GetBehaviorInterface();
        if (behavior != nullptr && behavior->GetCurrentBehaviorIndex() == BEHAVIOR_FORMATION)
        {
            hideText = true;
        }
    }

    // Outside the turret view, with mouse flight unlocked (or behaviour 10) and no tradelane,
    // the cancel caption is hidden; the text is hidden as well unless the rear view is up or
    // the mouse-flight hold has fired without behaviour 10. Otherwise both show.
    bool hideCancel = false;
    if (m_TurretView == 0 && (IsMouseFlightUnlocked() || hideText) && !tradelane)
    {
        hideCancel = true;
        if (m_RearView != 0)
        {
            hideText = false;
        }
        else if (IsMouseFlightHoldThresholdReached() && !hideText)
        {
            hideText = false;
        }
        else
        {
            hideText = true;
        }
    }
    else
    {
        hideCancel = false;
        hideText = false;
    }

    m_SpecialModeText->SetProperty(WIN_PROP_HIDE, hideText ? 1u : 0u, 0);
    m_SpecialModeTextCancel->SetProperty(WIN_PROP_HIDE, hideCancel ? 1u : 0u, 0);
    if (hideText)
    {
        return;
    }

    if (m_TurretView != 0)
    {
        m_SpecialModeText->SetProperty(TEXT_PROP_SET_IDS, IsMouseFlightUnlocked() ? 0x615u : 0x633u, 0);
        if (tradelane)
        {
            return;
        }
    }
    else if (m_RearView != 0)
    {
        m_SpecialModeText->SetProperty(TEXT_PROP_SET_IDS, 0x62b, 0);
        if (tradelane)
        {
            return;
        }
    }
    else if (tradelane)
    {
        m_SpecialModeText->HideAndDeactivate();
        return;
    }
    else
    {
        m_SpecialModeText->SetProperty(TEXT_PROP_SET_IDS, 0x62c, 0);
    }

    // The cancel caption -- ids 0x62d as a format around the name of the key bound to the
    // command that leaves the mode ("???" when none is bound): 0xbf in the turret view, 0xf with
    // mouse flight unlocked, 0xc8 otherwise.
    GetIDsStringWWithRawFallback(IDS_PRESS_KEY_FOR_FREE_FLIGHT, g_StatusScratchFormat,
                                 g_NNTextScratchCapacity);
    wchar_t keyName[0x100];
    wcscpy(keyName, L"???"); // DAT_005d0214
    unsigned command = USER_TURN_SHIP;
    if (m_TurretView != 0)
    {
        command = USER_AUTO_TURRET;
    }
    else if (IsMouseFlightUnlocked())
    {
        command = USER_CANCEL;
    }
    KeyBindingLookup binding;
    if (KeyMapFindActiveBinding(command, &binding)) // FUN_00577dd0
    {
        KeyMapFormatBindingName(&binding, keyName, 0x100); // FUN_00577f50
    }
    swprintf(g_StatusScratchLine, 0x1000, g_StatusScratchFormat, keyName);
    m_SpecialModeTextCancel->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_StatusScratchLine), 0);
}

void CHUD_Status::UpdateRepairBatteryCounts()
{
    // FUN_004de2f0: the count of the first non-mission entry (FUN_004c45d0), 0 without one,
    // capped at 999 (signed).
    wchar_t text[0x20];
    EquipDesc const* const repair = FindPlayerNonMissionEquipRetail(g_NanobotArchID);
    int repairCount = 0;
    if (repair != nullptr)
    {
        repairCount = repair->m_Count; // +0x14
        if (repairCount > 999)
        {
            repairCount = 999;
        }
    }
    swprintf(text, 0x20, L"%d", repairCount);
    m_RepairCountText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0x10);

    EquipDesc const* const battery = FindPlayerNonMissionEquipRetail(g_ShieldBatteryArchID);
    int batteryCount = 0;
    if (battery != nullptr)
    {
        batteryCount = battery->m_Count;
        if (batteryCount > 999)
        {
            batteryCount = 999;
        }
    }
    swprintf(text, 0x20, L"%d", batteryCount);
    m_BatteryCountText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0x10);
}

bool CHUD_Status::IsLootInReach()
{
    // FUN_004de3a0.
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return false;
    }
    if (GetPlayerEngineCruiseActive())
    {
        return false;
    }
    CShip* const ship = HUDShipOfObjRw(player);
    if (ship == nullptr)
    {
        return false;
    }
    IBehaviorManager* const behavior = ship->GetBehaviorInterface();
    if (behavior == nullptr)
    {
        return false;
    }
    if (behavior->GetAllowUserSteering() == 0)
    {
        return false;
    }
    if (ship->IsUsingTradelane())
    {
        return false;
    }

    // Bucket 7 (loot).
    int kind = (int)ClientGameobjKind::LOOT;
    CClientGameobj* loot = ClientObjDB_GetKindHead(&kind);
    while (loot != nullptr)
    {
        // The player's position first, then the loot's; the distance squared is summed x, z, y
        // on the FPU. >= 1e6 (DAT_005d848c) and NaN skip.
        Vector const& playerPos = player->GetPosition();
        Vector const& lootPos = static_cast<IObjRW*>(loot)->GetPosition();
        double const dx = (double)lootPos.x - (double)playerPos.x;
        double const dy = (double)lootPos.y - (double)playerPos.y;
        double const dz = (double)lootPos.z - (double)playerPos.z;
        double const distanceSquared = dx * dx + dz * dz + dy * dy;
        if (distanceSquared < 1000000.0)
        {
            // The CLoot behind it -- no null test before ContentsArch is read -- and the ship's
            // room for its contents.
            CBase* const base = static_cast<CBase*>(static_cast<IObjInspectImpl*>(loot));
            CObject* lootObject = nullptr;
            if (base != nullptr && base->Cobject() != nullptr &&
                IsObjectClass(base->Cobject(), CObject::CLASS_LOOT))
            {
                lootObject = base->Cobject();
            }
            CLoot* const container = static_cast<CLoot*>(lootObject);
            if (ship->GetSpaceForCargoType(container->ContentsArch()) > 0)
            {
                return true;
            }
        }
        loot = loot->GetListNext();
    }
    return false;
}

void CHUD_Status::ShowWeaponRows()
{
    // FUN_004ddeb0.
    RebuildWeaponList();

    // m_WeaponTopRow is clamped with an unsigned compare.
    int const count = (int)m_Weapons.size();
    int maxTop = 0;
    if (count > 10)
    {
        maxTop = count - 10;
    }
    if ((unsigned)m_WeaponTopRow > (unsigned)maxTop)
    {
        m_WeaponTopRow = maxTop;
    }

    // Fill rows 0.. from m_WeaponTopRow while both last.
    int row = 0;
    int index = m_WeaponTopRow;
    if (index < count)
    {
        for (;;)
        {
            HUDStatusWeapon const& weapon = m_Weapons[index];
            g_StatusScratchLine[0] = 0;
            GetIDsStringWWithRawFallback((unsigned)weapon.idsName, g_StatusScratchLine,
                                         g_NNTextScratchCapacity);
            m_WeaponText[row]->Show();
            m_WeaponNumberText[row]->Show();
            m_WeaponText[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_StatusScratchLine), 0);

            ++index;
            char numberText[0x20];
            sprintf(numberText, "%d", index);
            m_WeaponNumberText[row]->SetNumberText(numberText);

            if (weapon.ammoCount >= 0)
            {
                m_AmmoText[row]->Show();
                char ammoCountText[0x20];
                sprintf(ammoCountText, "%d", weapon.ammoCount);
                m_AmmoText[row]->SetNumberText(ammoCountText);
            }
            else
            {
                m_AmmoText[row]->Hide();
            }

            ++row;
            if (row >= 10)
            {
                break;
            }
            if (index >= count)
            {
                break;
            }
        }
    }

    m_WeaponListScroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(count - 1));

    // The rows left over are hidden.
    for (; row < 10; ++row)
    {
        m_WeaponNumberText[row]->Hide();
        m_AmmoText[row]->Hide();
        m_WeaponText[row]->Hide();
    }
}

// Helpers local to this file.
namespace
{
    // DAT_00612700 (.data, 1 at load) / DAT_00674aa4 (.bss, 0) -- the auto-level and
    // auto-avoidance toggles OnEvent 0x3e / 0x3d flip. Nothing else in the PE touches them.
    unsigned char g_StatusAutoLevel = 1;
    unsigned char g_StatusAutoAvoidance = 0;

    // FUN_00544d00 (thiscall on the player's IObjRW; retail Client\space\ship.cpp, only caller
    // FUN_004de4c0) -- the ship's first tractor pulls in every object of Targets (IObjAffect
    // slot 15). False without a tractor.
    bool ShipTractorInTargets(IObjRW* player, std::vector<IObjRW*> const& targets)
    {
        // A null ship is not tested -- FindFirst faults on it, in retail as here.
        CShip* const ship = HUDShipOfObjRw(player);
        CEquip* const tractor = ship->GetMutableEquipManager().FindFirst(EQUIP_TYPE_TRACTOR);
        if (tractor == nullptr)
        {
            return false;
        }
        unsigned short tractorID = tractor->GetID();
        static_cast<IObjAffect*>(player)->TractorAll(&tractorID, targets,
                                                  (int)GetPlayerConnectionID());
        return true;
    }
} // namespace

void CHUD_Status::FireSeekerGuns(int mode)
{
    // FUN_004dd4e0 (this = the HUDItem face). The player ship and its first gun; nothing
    // without them.
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    CObject* const object = const_cast<CObject*>(player->Cobject());
    if (object == nullptr)
    {
        return;
    }
    if (!IsObjectClass(object, CObject::CLASS_SHIP))
    {
        return;
    }
    CShip* const ship = static_cast<CShip*>(object);

    // The ids go to the frame at +0x44 (26 slots up to the frame's end); retail writes them with
    // no bound test; the port stops at 26.
    unsigned short ids[26];
    int count = 0;
    EquipTraverser walk(EQUIP_TYPE_GUN);
    CEGun* gun = CEGun::Cast(ship->GetMutableEquipManager().Traverse(walk));
    if (gun == nullptr)
    {
        return;
    }
    while (gun != nullptr)
    {
        // Only guns whose munition seeks count.
        if (gun->MunitionArch()->m_Seeker != 0)
        {
            bool torpedo = false;
            bool cruiseDisruptor = false;
            if (gun->MunitionArch()->m_CruiseDisruptor) // a second MunitionArch call, as retail
            {
                cruiseDisruptor = true;
            }
            else
            {
                // The gun's hardpoint against every name of the ship archetype's legal hp types
                // (DACOM stricmp); a match under type 0x0a (torpedo), 0x24 or 0x23 (torpedo
                // specials) marks it.
                CacheString const hpName = gun->GetParentHPName();
                Archetype::CShipArchetype const* const shipArch =
                    static_cast<Archetype::CShipArchetype const*>(ship->GetArchetype());
                int const typeCount = (int)shipArch->m_LegalHps.size();
                for (int typeIndex = 0; typeIndex < typeCount; ++typeIndex)
                {
                    Archetype::LegalHPTypes const& legal = shipArch->m_LegalHps[typeIndex];
                    int const nameCount = (int)legal.hardpoints.size();
                    for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
                    {
                        if (_stricmp(legal.hardpoints[nameIndex].m_Value, hpName.m_Value) != 0)
                            continue;

                        unsigned const type = (unsigned)legal.type;
                        if (type == HP_TYPE_TORPEDO || type == HP_TYPE_TORPEDO_SPECIAL1 || type == HP_TYPE_TORPEDO_SPECIAL2)
                        {
                            torpedo = true;
                        }
                    }
                }
            }

            bool take = false;
            if (mode == SEEKER_MISSILE)
            {
                take = !torpedo && !cruiseDisruptor;
            }
            else if (mode == SEEKER_TORPEDO)
            {
                take = torpedo;
            }
            else if (mode == SEEKER_CRUISE_DISRUPTOR)
            {
                take = cruiseDisruptor;
            }
            if (take)
            {
                // Retail (FUN_004dd4e0) stores with no bound into its 26-slot frame buffer; the
                // port stops collecting when it is full and fires those 26.
                if (count >= 26)
                    break;
                ids[count] = gun->GetID();
                ++count;
            }
        }
        gun = CEGun::Cast(ship->GetMutableEquipManager().Traverse(walk));
    }

    // One IObjAffect slot 13 call at the targetable-objects aim point (DAT_00674b70, no null
    // test).
    if (count == 0)
    {
        return;
    }
    Vector aim;
    g_HUDTargetableObjects->GetAimPoint(&aim); // FUN_004f1da0
    static_cast<IObjAffect*>(player)->FireWeapons(ids, (unsigned)count, &aim,
                                              (int)GetPlayerConnectionID());
}

void CHUD_Status::FireWeaponGroup(int group)
{
    // FUN_004dcc60 (this = the HUDItem face).
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    Vector aim;
    g_HUDTargetableObjects->GetAimPoint(&aim);
    if (group == m_ActiveWeaponGroup)
    {
        // The active group -- a null list fires every active launcher.
        static_cast<IObjAffect*>(player)->FireWeapons(nullptr, 0, &aim,
                                                  (int)GetPlayerConnectionID());
        return;
    }
    // The group's launchers, at most 0x10.
    unsigned short ids[0x10];
    int const count = g_WeaponGroups.GetGroupEquipIDs(group, ids, 0x10);
    if (count > 0)
    {
        static_cast<IObjAffect*>(player)->FireWeapons(ids, (unsigned)count, &aim,
                                                  (int)GetPlayerConnectionID());
    }
}

void CHUD_Status::TractorInAllLoot()
{
    // FUN_004de4c0.
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }

    // The loot (bucket 7) within 1000 m. The offset is rounded to three floats (FUN_00423b60,
    // player position asked first); the square is summed y, z, x on the FPU against 1e6
    // (DAT_005d848c), >= and NaN skipping.
    std::vector<IObjRW*> loot; // retail vector<IObjInspect*>
    int kind = (int)ClientGameobjKind::LOOT;
    CClientGameobj* item = ClientObjDB_GetKindHead(&kind);
    while (item != nullptr)
    {
        Vector const& playerPos = player->GetPosition();
        Vector const& itemPos = static_cast<IObjRW*>(item)->GetPosition();
        float const offsetZ = itemPos.z - playerPos.z;
        float const offsetY = itemPos.y - playerPos.y;
        float const offsetX = itemPos.x - playerPos.x;
        double distanceSquared = (double)offsetY * (double)offsetY +
                                 (double)offsetZ * (double)offsetZ;
        distanceSquared += (double)offsetX * (double)offsetX;
        if (distanceSquared < 1000000.0)
        {
            loot.insert(loot.end(), static_cast<IObjRW*>(item));
        }
        item = item->GetListNext();
    }

    // A value per loot -- 1e30 for contents of volume 0, 1e20 for nanobots and shield
    // batteries (both ids read once, before the loop), else the good's price, else 0.
    int const count = (int)loot.size();
    unsigned const nanobotArchID = g_NanobotArchID;
    unsigned const batteryArchID = g_ShieldBatteryArchID;
    std::vector<float> values;
    for (int index = 0; index < count; ++index)
    {
        float value = 0.0f;
        CObject const* const object = loot[index]->Cobject();
        if (object != nullptr && IsObjectClass(object, CObject::CLASS_LOOT))
        {
            Archetype::CEquipmentArchetype const* const contents =
                static_cast<CLoot const*>(object)->ContentsArch();
            unsigned const contentsID = contents->GetID();
            if (contents->m_Volume == 0.0f)                         // NaN is not equal
            {
                value = 1.0e30f;
            }
            else if (contentsID == nanobotArchID || contentsID == batteryArchID)
            {
                value = 1.0e20f;
            }
            else
            {
                CGoodInfo const* const good = GoodList::FindByID(Arch2Good(contentsID));
                if (good != nullptr)
                {
                    value = good->m_Price;
                }
            }
        }
        values.insert(values.end(), 1, value);
    }

    // Bubble sort, highest value first, the loot swapped alongside. A pair swaps only when the
    // first is strictly below the second.
    int const last = count - 1;
    bool sorted = true;
    do
    {
        sorted = true;
        if (last <= 0)
        {
            break;
        }
        for (int index = 0; index < last; ++index)
        {
            if (!(values[index] < values[index + 1]))
                continue;

            float const higher = values[index + 1];
            values[index + 1] = values[index];
            values[index] = higher;
            IObjRW* const swapped = loot[index];
            loot[index] = loot[index + 1];
            loot[index + 1] = swapped;
            sorted = false;
        }
    } while (!sorted);

    // The ship's tractor takes the list when the player is a ship gameobj.
    CClientGameobj* const playerObject =
        static_cast<CClientGameobj*>(static_cast<IObjInspectImpl*>(player));
    if (playerObject->GetManagerKind() == ClientGameobjKind::SHIP)
    {
        ShipTractorInTargets(player, loot);
    }
}

bool CHUD_Status::OnEvent(unsigned msgID)
{
    // LAB_004dba50 (this = the Event::Handler face at +0x384).

    // Nothing without a server; while the HUD may not pick only the afterburner key's release
    // is acted on.
    if (g_Server == nullptr) // DAT_0067ecd0
    {
        return false;
    }
    if (HUDIsMousePickBlocked())
    {
        if (msgID == USER_AFTERBURN && HUDCommandRecord()->keyDown == 0)
        {
            SetPlayerAfterburner(false);
        }
        return false;
    }

    // The player must be a ship gameobj whose object is a ship.
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return false;
    }
    CClientGameobj* const playerObject =
        static_cast<CClientGameobj*>(static_cast<IObjInspectImpl*>(player));
    if (playerObject->GetManagerKind() != ClientGameobjKind::SHIP)
    {
        return false;
    }
    CShip* const ship = HUDShipOfObjRw(player);
    if (ship == nullptr)
    {
        return false;
    }

    // Ids outside the switch answer false; every case answers true.
    switch (msgID)
    {
    case USER_AFTERBURN:
        // Afterburner key -- post AFTERBURN_ON while it is down, AFTERBURN_OFF once it is up.
        HUDPostCommand(HUDCommandRecord()->keyDown != 0 ? USER_AFTERBURN_ON : USER_AFTERBURN_OFF,
                       0);
        return true;

    case USER_AFTERBURN_OFF:
        SetPlayerAfterburner(false);
        return true;

    case USER_AFTERBURN_ON:
        SetPlayerAfterburner(true);
        return true;

    case USER_TOGGLE_AUTO_AVOIDANCE:
        g_StatusAutoAvoidance = (g_StatusAutoAvoidance == 0) ? 1 : 0;
        SetPlayerAutoAvoidance(g_StatusAutoAvoidance != 0);
        return true;

    case USER_TOGGLE_AUTO_LEVEL:
        g_StatusAutoLevel = (g_StatusAutoLevel == 0) ? 1 : 0;
        SetPlayerAutoLevel(g_StatusAutoLevel != 0);
        return true;

    case USER_SWITCH_TO_PLAYER_SHIP:
    case USER_SWITCH_TO_WEAPON_LIST:
        // Open the panel when it is closed, then hide (0x56) or show (0x57) the weapon list --
        // m_ShowWeaponList and session flag 4.
        if (m_Expanded == 0)
        {
            ToggleExpanded();
        }
        m_ShowWeaponList = (msgID == USER_SWITCH_TO_WEAPON_LIST) ? 1 : 0;
        SetGameSessionFlags(SESSION_WEAPON_LIST, msgID == USER_SWITCH_TO_WEAPON_LIST);
        return true;

    case USER_STATUS:
    case USER_MINIMIZE_HUD:
        ToggleExpanded();
        return true;

    case USER_COLLECT_LOOT:
        TractorInAllLoot();
        return true;

    case USER_REPAIR_HEALTH:
    {
        // Nanobots -- used (UI sound 0x28) unless there are none or the hull is exactly whole
        // (NaN uses them); else UI sound 0x2a.
        EquipDesc const* const repair = FindPlayerNonMissionEquipRetail(g_NanobotArchID);
        if (repair != nullptr && !(ship->GetRelativeHealth() == 1.0f))
        {
            static_cast<IObjAffect*>(player)->UseItem(repair->m_ID, (unsigned)repair->m_Count,
                                                      (int)GetPlayerConnectionID());
            PlayOrRewindUISoundSlot(UI_SOUND_USE_NANOBOTS_SUCCESS);
            return true;
        }
        PlayOrRewindUISoundSlot(UI_SOUND_USE_NANOBOTS_FAILURE);
        return true;
    }

    case USER_REPAIR_SHIELD:
    {
        // Shield batteries -- used (UI sound 0x29) on the first shield whose relative health is
        // below 1 and whose max hit points are above 0; else UI sound 0x2b.
        EquipDesc const* const battery = FindPlayerNonMissionEquipRetail(g_ShieldBatteryArchID);
        if (battery != nullptr)
        {
            EquipTraverser walk(EQUIP_TYPE_SHIELD);
            CEquip* shield = ship->GetMutableEquipManager().Traverse(walk);
            while (shield != nullptr)
            {
                if (shield->GetRelativeHealth() < 1.0f && shield->GetMaxHitPoints() > 0.0f)
                {
                    static_cast<IObjAffect*>(player)->UseItem(
                        battery->m_ID, (unsigned)battery->m_Count,
                        (int)GetPlayerConnectionID());
                    PlayOrRewindUISoundSlot(UI_SOUND_USE_SHIELD_BATTERY_SUCCESS);
                    return true;
                }
                shield = ship->GetMutableEquipManager().Traverse(walk);
            }
        }
        PlayOrRewindUISoundSlot(UI_SOUND_USE_SHIELD_BATTERY_FAILURE);
        return true;
    }

    case USER_WEAPON_GROUP1:
    case USER_WEAPON_GROUP2:
    case USER_WEAPON_GROUP3:
    case USER_WEAPON_GROUP4:
    case USER_WEAPON_GROUP5:
    case USER_WEAPON_GROUP6:
    {
        // Select weapon group 0..5 -- the current one is stored first.
        int const group = (int)(msgID - USER_WEAPON_GROUP1);
        g_WeaponGroups.StoreActive(g_WeaponGroups.GetCurrent());
        g_WeaponGroups.SetCurrent(group);
        g_WeaponGroups.Activate(group);
        m_ActiveWeaponGroup = group;
        m_RefreshTimer = 1.0f;
        return true;
    }

    case USER_TOGGLE_WEAPON1:
    case USER_TOGGLE_WEAPON2:
    case USER_TOGGLE_WEAPON3:
    case USER_TOGGLE_WEAPON4:
    case USER_TOGGLE_WEAPON5:
    case USER_TOGGLE_WEAPON6:
    case USER_TOGGLE_WEAPON7:
    case USER_TOGGLE_WEAPON8:
    case USER_TOGGLE_WEAPON9:
    case USER_TOGGLE_WEAPON10:
    {
        // Toggle launcher 0..9 of Weapons (no m_WeaponTopRow offset) and restart RefreshTimer.
        unsigned const row = msgID - USER_TOGGLE_WEAPON1;
        if (m_Weapons.size() > row)
        {
            ToggleLauncher(m_Weapons[row].subID);
            m_RefreshTimer = 1.0f;
        }
        return true;
    }

    case USER_FIRE_WEAPON1:
    case USER_FIRE_WEAPON2:
    case USER_FIRE_WEAPON3:
    case USER_FIRE_WEAPON4:
    case USER_FIRE_WEAPON5:
    case USER_FIRE_WEAPON6:
    case USER_FIRE_WEAPON7:
    case USER_FIRE_WEAPON8:
    case USER_FIRE_WEAPON9:
    case USER_FIRE_WEAPON10:
    {
        // Fire launcher 0..9 of Weapons alone at the aim point.
        unsigned const row = msgID - USER_FIRE_WEAPON1;
        if (m_Weapons.size() <= row)
            return true;

        IObjRW* const shooter = GetPlayerObjRW();
        if (shooter == nullptr)
        {
            return true;
        }
        unsigned short subID = m_Weapons[row].subID;
        Vector aim;
        g_HUDTargetableObjects->GetAimPoint(&aim);
        static_cast<IObjAffect*>(shooter)->FireWeapons(&subID, 1, &aim,
                                                   (int)GetPlayerConnectionID());
        return true;
    }

    case USER_FIRE_WEAPON_GROUP1:
    {
        // Fire weapon group 0 -- FireWeaponGroup(0) inlined.
        IObjRW* const shooter = GetPlayerObjRW();
        if (shooter == nullptr)
        {
            return true;
        }
        Vector aim;
        g_HUDTargetableObjects->GetAimPoint(&aim);
        if (m_ActiveWeaponGroup == 0)
        {
            static_cast<IObjAffect*>(shooter)->FireWeapons(nullptr, 0, &aim,
                                                       (int)GetPlayerConnectionID());
            return true;
        }
        unsigned short ids[0x10];
        int const count = g_WeaponGroups.GetGroupEquipIDs(0, ids, 0x10);
        if (count > 0)
        {
            static_cast<IObjAffect*>(shooter)->FireWeapons(ids, (unsigned)count, &aim,
                                                       (int)GetPlayerConnectionID());
        }
        return true;
    }

    case USER_FIRE_WEAPON_GROUP2:
    case USER_FIRE_WEAPON_GROUP3:
    case USER_FIRE_WEAPON_GROUP4:
    case USER_FIRE_WEAPON_GROUP5:
    case USER_FIRE_WEAPON_GROUP6:
        // Fire weapon group 1..5.
        FireWeaponGroup((int)(msgID - USER_FIRE_WEAPON_GROUP1));
        return true;

    case USER_ASSIGN_WEAPON_GROUP1:
    case USER_ASSIGN_WEAPON_GROUP2:
    case USER_ASSIGN_WEAPON_GROUP3:
    case USER_ASSIGN_WEAPON_GROUP4:
    case USER_ASSIGN_WEAPON_GROUP5:
    case USER_ASSIGN_WEAPON_GROUP6:
        // Store the active launchers as weapon group 0..5.
        g_WeaponGroups.StoreActive((int)(msgID - USER_ASSIGN_WEAPON_GROUP1));
        return true;

    case USER_REMAPPABLE_LEFT:
    case USER_REMAPPABLE_RIGHT:
    case USER_REMAPPABLE_UP:
    case USER_REMAPPABLE_DOWN:
    {
        // Nothing in the rear view; else post (skipping modifiers) the camera look command in
        // the turret view, or the ship rotation command.
        static unsigned const TURRET_COMMANDS[4] = {
            USER_LOOK_ROTATE_CAMERA_LEFT, USER_LOOK_ROTATE_CAMERA_RIGHT,
            USER_LOOK_ROTATE_CAMERA_UP, USER_LOOK_ROTATE_CAMERA_DOWN};
        static unsigned const SHIP_COMMANDS[4] = {USER_Y_ROTATE, USER_Y_UNROTATE, USER_X_ROTATE,
                                                  USER_X_UNROTATE};
        if (m_RearView != 0)
        {
            return true;
        }
        unsigned const slot = msgID - USER_REMAPPABLE_LEFT;
        HUDPostCommand(m_TurretView != 0 ? TURRET_COMMANDS[slot] : SHIP_COMMANDS[slot], 1);
        return true;
    }

    case USER_LAUNCH_MISSILES:
        FireSeekerGuns(SEEKER_MISSILE); // missiles
        return true;

    case USER_LAUNCH_TORPEDOS:
        FireSeekerGuns(SEEKER_TORPEDO); // torpedoes
        return true;

    case USER_LAUNCH_CRUISE_DISRUPTORS:
        FireSeekerGuns(SEEKER_CRUISE_DISRUPTOR); // cruise disruptors
        return true;

    case USER_LAUNCH_MINES:
    case USER_LAUNCH_COUNTERMEASURES:
    {
        // Drop from every mine dropper (0xbd) or every countermeasure dropper (0xbe) of the
        // player's CEqObj -- the ids into a 24-slot frame buffer (no bound test, as retail),
        // then IObjAffect slot 13 with no target position.
        IObjRW* const dropper = GetPlayerObjRW();
        if (dropper == nullptr)
        {
            return true;
        }
        CObject* const object = const_cast<CObject*>(dropper->Cobject());
        if (object == nullptr)
        {
            return true;
        }
        if (!IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        {
            return true;
        }
        CEqObj* const owner = static_cast<CEqObj*>(object);
        EquipTraverser walk(msgID == USER_LAUNCH_MINES ? EQUIP_TYPE_MINE_DROPPER : EQUIP_TYPE_CM_DROPPER);
        CEquip* equip = owner->GetMutableEquipManager().Traverse(walk);
        if (equip == nullptr)
        {
            return true;
        }
        unsigned short ids[24];
        int count = 0;
        // Retail (0x004dbcfe / 0x004dbda0) stores with no bound into its 24-slot frame buffer;
        // the port stops at 24.
        while (equip != nullptr && count < 24)
        {
            ids[count] = equip->GetID();
            ++count;
            equip = owner->GetMutableEquipManager().Traverse(walk);
        }
        if (count == 0)
        {
            return true;
        }
        static_cast<IObjAffect*>(dropper)->FireWeapons(ids, (unsigned)count, nullptr,
                                                   (int)GetPlayerConnectionID());
        return true;
    }

    default:
        return false;
    }
}

// ---------------------------------------------------------------------------------------------
// Factories
// ---------------------------------------------------------------------------------------------

// Variables local to this file.
namespace
{
    // Create FUN_004de840.
    CHudfactory<CHUD_Status> g_HUDStatusFactory("Status");
} // namespace
