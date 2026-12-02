// NavBar: the base-side hotspot bar (room-switch buttons, service tabs, maneuver frame) and the
// slide / scale animation that opens the news, mission, repair and ship-trader windows. The
// class is declared in nav_bar.h.
//
// Retail: freelancer.exe, Client\GF\NavBar.cpp.

#include "GameFlow/nav_bar.h"

#include "Core/player_state.h" // GetPlayerShipArchetypeIDRetail (FUN_004c3e10), visit flags
#include "NeuroNet/Economy/client_base_market.h"     // GetClientCurrentLocationBaseData (FUN_0043b630)
#include "Common/Graphics/fade_to_black.h"          // SetFadeTarget (FUN_00412050), GetFadeDuration (DAT_0061650c)
#include "GameFlow/gameflow.h"               // RequestGameflowMissionBriefing (FUN_00558a30)
#include "GameFlow/gf_character_object.h"    // CCharacterObject, PlacePlayerAtSetpoint (FUN_00435cf0)
#include "GameFlow/gf_object_ship.h"         // GFObjectShip (FUN_00446be0), PlayLaunchScript (FUN_00447cd0)
#include "GameFlow/Thorn/gf_script.h"       // g_GFScriptManager (DAT_0066d2d0), GFScriptSequence
#include "Core/globals.h"                // GetClientFrameTimeCapped (FUN_0042d680)
#include "Interface/event_handler.h"   // HUDPostCommand (FUN_005763b0)
#include "Space/HUD/hud_maneuvers.h"          // HUDNamedValue, HUDNamedValue::Lookup (FUN_004d9ca0)
#include "Space/HUD/hud_target.h"             // HUDIsMousePickBlocked (FUN_0045a740)
#include "Common/mouse.h"          // Get/SetClientMouseCursorDrawFlag (FUN_0041dd90 / FUN_0041dda0)
#include "Interface/ui_sounds.h"           // PlayOrRewindUISoundSlot (FUN_005645c0)
#include "NeuroNet/Controls/nn_rollover.h"            // NNRolloverShowIDsGlobal (FUN_004b62f0)
#include "GameFlow/location_controller.h"     // GetClientCurrentLocationRuntime (FUN_0043a460 / FUN_00438c00)
#include "GameFlow/mirror_property_bucket.h"
#include "NeuroNet/Controls/nn_button_control.h"      // CNNButtonControl (+0x330 bits)
#include "NeuroNet/Economy/nn_inventory.h"           // NNInventoryOpenDealer (FUN_00477ab0) / OpenShipDealer (FUN_00477bf0)
#include "NeuroNet/nn_messaging.h"           // NNVoiceEnqueue (FUN_00489e80)
#include "NeuroNet/nn_modal.h"               // NNMainButtonOnModalOpen (FUN_0045a460), g_NNScreenUp, NNFloatBits
#include "NeuroNet/Economy/nn_repair.h"              // CNNRepair::PlayerNeedsRepair (FUN_004b4510)
#include "NeuroNet/Controls/nn_static_control.h"
#include "NeuroNet/Controls/nn_tooltip.h"             // NNToolTipHideGlobal (FUN_004be390)
#include "GameFlow/room_control.h"
#include "GameFlow/room_control_hotspot.h"  // HotspotBehavior
#include "Interface/win3d.h"                  // Win3DFindByName (FUN_0059da10), CWin3D::DeleteTree (FUN_0043d2a0)
#include "Interface/win_factory.h"            // WINFACTORY, WinFactoryCreate (FUN_0059db20)

#include "DALib/DALib.h"
#include "Common/Archetype.h"       // Archetype::GetEquipment
#include "Common/Csys.h"            // Csys, Acquire3DMathEngine (FUN_005b73e0)
#include "Common/Goods.h"           // RoomData, RoomButtonInfo, BaseData, EquipDesc
#include "Common/FLIDMaker.h"              // CreateID, MakeLocationID
#include "Common/INIReader.h"             // INI_Reader
#include "Common/CmnMisc.h"            // GetFileSysPath
#include "DACOM/DACOM.h"                  // FDUMP
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <string.h>

// WINFACTORY<NavBar> DAT_006687b4 (LAB_0043d6b0: FUN_004429a0(&DAT_006687b4, "NavBar"), atexit
// LAB_0043d6d0 -> FUN_00579380).
CWinfactory<CNavBar> g_NavBarFactory("NavBar");

namespace
{
    char const g_NavBarCpp[] = "E:\\FL\\Scratch\\Source\\Client\\GF\\NavBar.cpp"; // 0x005cb860

    // DAT_00668828 -- FUN_00441ea0's lazily acquired 3DMathEngine (FUN_005b73e0).
    CI3DMathEngine* g_NavBarMath = nullptr;

    // DAT_005cb4d0 (0x3e99999a) -- every slide and scale; DAT_005cb4d4 -- the layout delay.
    float const ANIM_SECONDS = NNFloatBits(0x3e99999a);
    float const LAYOUT_DELAY = NNFloatBits(0x3e800000);

    // LAB_0043d5a0 / LAB_0043d5b0 / LAB_0043d5c0 -- three float statics of this translation unit
    // (DAT_00668824 = DAT_00668820 = [0x005cb4c4] -0.6, DAT_0066881c = [0x005cb4c8] 0.6). Each
    // has one XREF, its initializer's write; nothing reads them (the same trio as NN_Repair's and
    // NN_MissionVendor's).
    float g_NavBarStatic668824 = NNFloatBits(0xbf19999a);
    float g_NavBarStatic668820 = NNFloatBits(0xbf19999a);
    float g_NavBarStatic66881C = NNFloatBits(0x3f19999a);

    // The launch checks' voice messages, CreateID'd at load (LAB_0043d5d0 / LAB_0043d5f0 /
    // LAB_0043d610).
    unsigned const NAV_BAR_VOICE_NO_ENGINE = CreateID("must_have_mounted_engine_to_launch"); // DAT_00668818
    unsigned const NAV_BAR_VOICE_NO_POWER =
        CreateID("must_have_mounted_power_plant_to_launch");                                // DAT_00668814
    unsigned const NAV_BAR_VOICE_NO_SCANNER = CreateID("must_have_mounted_scanner_to_launch"); // DAT_00668810

    // Where an opened service tab slides to (LAB_0043d630 / LAB_0043d650 / LAB_0043d670 /
    // LAB_0043d690).
    Vector const NAV_BAR_REPAIR_TARGET = {0.0f, NNFloatBits(0xbeb33333), 0.0f};  // DAT_00668804 (0xc)
    Vector const NAV_BAR_SHIP_TARGET = {0.0f, NNFloatBits(0xbeb33333), 0.0f};    // DAT_006687f8 (7)
    Vector const NAV_BAR_NEWS_TARGET = {0.0f, NNFloatBits(0xbecccccd), 0.0f};    // DAT_006687ec (2)
    Vector const NAV_BAR_MISSION_TARGET = {0.0f, NNFloatBits(0xbecccccd), 0.0f}; // DAT_006687e0 (3)

    // DAT_00610bf0 -- the maneuver tab mesh for 1..3 service tabs.
    char const* const g_TabMeshes[3] = {"Interface\\Baseside\\CITY_maneuvertab1.cmp",
                                       "Interface\\Baseside\\CITY_maneuvertab2.cmp",
                                       "Interface\\Baseside\\CITY_maneuvertab3.cmp"};

    // DAT_00610c10 -- the tabs' x offsets for 1..3 tabs: DAT_0066882c (.bss, never written),
    // DAT_00610bfc, DAT_00610c04.
    float g_NavBarTabOffset1[1] = {0.0f};
    float const g_TabOffset2[2] = {NNFloatBits(0xbc9374bc), NNFloatBits(0x3c9374bc)};
    float const g_TabOffset3[3] = {NNFloatBits(0xbd178d50), 0.0f, NNFloatBits(0x3d178d50)};
    float const* const g_TabOffsets[3] = {g_NavBarTabOffset1, g_TabOffset2, g_TabOffset3};

    // DAT_00610c1c -- the room buttons' x offsets for 2, 3, 4 and 5 buttons, one
    // contiguous run as in retail (row 2 at [0], row 3 at [2], row 4 at [5], row 5 at [9]).
    // FUN_0043e4c0 caps its count at 5 but walks every room button, so a sixth..ninth button
    // reads on past row 5 into the pointer table DAT_00610c50 (+4..+0x10): those four dwords
    // are kept here with retail's bits (a ninth button reads index 17, 0x00610c60).
    float const g_RowOffsetData[18] = {
        NNFloatBits(0x3d051eb8), NNFloatBits(0xbd051eb8),                          // 2
        NNFloatBits(0x3d851eb8), 0.0f, NNFloatBits(0xbd851eb8),                    // 3
        NNFloatBits(0x3dc7ae14), NNFloatBits(0x3d051eb8), NNFloatBits(0xbd051eb8),
        NNFloatBits(0xbdc7ae14),                                                   // 4
        NNFloatBits(0x3e051eb8), NNFloatBits(0x3d851eb8), 0.0f, NNFloatBits(0xbd851eb8),
        NNFloatBits(0xbe051eb8),                                                   // 5
        NNFloatBits(0x00668830), NNFloatBits(0x00610c1c), NNFloatBits(0x00610c24),
        NNFloatBits(0x00610c30)};                                                  // past row 5
    // DAT_00668830 -- row 1 (.bss, never written).
    float g_NavBarRowOffset1[1] = {0.0f};
    // DAT_00610c50 -- [count] for 1..5; [0] is the dword 0xbe051eb8 (row 5's last float, never
    // dereferenced: a zero count walks no button).
    float const* const g_RowOffsets[6] = {nullptr, g_NavBarRowOffset1, &g_RowOffsetData[0],
                                         &g_RowOffsetData[2], &g_RowOffsetData[5],
                                         &g_RowOffsetData[9]};

    // DAT_00610c68 -- the maneuver frame mesh for 1..5 room buttons.
    char const* const g_BoxMeshes[5] = {"Interface\\HUD\\HUD_maneuverbox2.cmp",
                                       "Interface\\HUD\\HUD_maneuverbox3.cmp",
                                       "Interface\\HUD\\HUD_maneuverbox4.cmp",
                                       "Interface\\HUD\\HUD_maneuverbox5.cmp",
                                       "Interface\\HUD\\HUD_maneuverbox6.cmp"};

    // DAT_00610c80 -- 0x13 {IDS name, tooltip ids} pairs (FUN_004d9ca0 is a stricmp walk).
    HUDNamedValue const g_HotspotIDs[0x13] = {
        {"IDS_HOTSPOT_EXIT", 0x1965},
        {"IDS_HOTSPOT_BAR", 0x196a},
        {"IDS_HOTSPOT_COMMODITYTRADER", 0x1969},
        {"IDS_HOTSPOT_EQUIPMENTDEALER", 0x1968},
        {"IDS_HOTSPOT_SHIPDEALER", 0x196b},
        {"IDS_HOTSPOT_PLANETSCAPE", 0x1976},
        {"IDS_HOTSPOT_DECK", 0x1977},
        {"IDS_HOTSPOT_LAUNCH", 0x196c},
        {"IDS_NN_REPAIR_YOUR_SHIP", 0x475},
        {"IDS_HOTSPOT_NEWSVENDOR", 0x1966},
        {"IDS_HOTSPOT_MISSIONVENDOR", 0x1967},
        {"IDS_COMMODITYTRADER_NAME", 0x48b},
        {"IDS_DEALER_FRONT_DESK", 0x196e},
        {"IDS_EQUIPMENTDEALER_NAME", 0x48c},
        {"IDS_SHIPDEALER_NAME", 0x48d},
        {"IDS_EQUIPMENT_ROOM_RIGHT", 0x40e},
        {"IDS_HOTSPOT_COMMODITYTRADER_ROOM", 0x527},
        {"IDS_HOTSPOT_EQUIPMENTDEALER_ROOM", 0x528},
        {"IDS_HOTSPOT_SHIPDEALER_ROOM", 0x529}};

    // FUN_0043a460 / FUN_00438c00 (identical bodies) -- the current room's runtime.
    CRoomRuntime* CurrentRoomRuntime()
    {
        return GetClientCurrentLocationRuntime();
    }

    // FUN_0043b630 then its first dword -- the id of the base the player is at.
    unsigned CurrentBaseID()
    {
        return GetClientCurrentLocationBaseData()->GetBaseID();
    }

    // The inline FUN_0059da10(Name) -> slot 2 -> SetProperty(0x4e, 0, 0) of FUN_0043e600 and
    // OnButtonClicked.
    void NotifyServiceWindow(char const* name)
    {
        CWin3D* const found = Win3DFindByName(name);
        if (found == nullptr)
            return;
        CWinControl* const control = found->AsWinControl();
        if (control == nullptr)
            return;
        control->SetProperty(WIN_PROP_CLOSE_FROM_OUTSIDE, 0, 0);
    }

    // A Win3D shown and parented: [+0x6c] & 2 and [+0x04]. False for null.
    bool IsShownAndParented(CWin3D const* window)
    {
        return window != nullptr && window->HasFlag(WIN3D_VISIBLE) && window->GetParent() != nullptr;
    }

    // FUN_0059da10("NavBar") -> slot 2 (the wrappers' shared head).
    CNavBar* FindNavBar()
    {
        CWin3D* const found = Win3DFindByName("NavBar");
        if (found == nullptr)
            return nullptr;
        CWinControl* const control = found->AsWinControl();
        if (control == nullptr)
            return nullptr;
        return static_cast<CNavBar*>(control);
    }

    // FUN_004422b0 (cdecl) -- the player's ship may launch: a copy of the equipment list
    // (FUN_004c4060) walked for an equipped (+0x0c) engine (class 0xc), power plant (0xb) and
    // scanner (0x14); the first one missing is voiced (FUN_00489e80) and its rollover shown
    // for 8 seconds (FUN_004b62f0), false. Caller: the launch tab.
    bool CheckLaunchEquipment()
    {
        bool engine = false;
        bool power = false;
        bool scanner = false;
        std::list<EquipDesc> const items = GetPlayerEquipDescListRetail().m_Items;
        std::list<EquipDesc>::const_iterator it;
        for (it = items.begin(); it != items.end(); ++it)
        {
            if (!it->IsEquipped())
                continue;
            Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(it->GetArchID());
            if (arch == nullptr)
                continue;
            Archetype::AClassType const aClassType = arch->GetClassType();
            if (aClassType == Archetype::A_CLASS_POWER)
                power = true;
            else if (aClassType == Archetype::A_CLASS_ENGINE)
                engine = true;
            else if (aClassType == Archetype::A_CLASS_SCANNER)
                scanner = true;
        }
        if (!engine)
        {
            NNVoiceEnqueue(NAV_BAR_VOICE_NO_ENGINE, 0);
            NNRolloverShowIDsGlobal(IDS_ERR_LAUNCH_NEEDS_ENGINE, NNFloatBits(0x41000000));
            return false;
        }
        if (!power)
        {
            NNVoiceEnqueue(NAV_BAR_VOICE_NO_POWER, 0);
            NNRolloverShowIDsGlobal(IDS_ERR_LAUNCH_NEEDS_POWER_PLANT, NNFloatBits(0x41000000));
            return false;
        }
        if (!scanner)
        {
            NNVoiceEnqueue(NAV_BAR_VOICE_NO_SCANNER, 0);
            NNRolloverShowIDsGlobal(IDS_ERR_LAUNCH_NEEDS_SCANNER, NNFloatBits(0x41000000));
            return false;
        }
        return true;
    }

    // The service types FUN_004424f0 / OnButtonClicked close (their jump tables send 2, 3, 7
    // and 0xc to the close, everything else past it).
    bool IsServiceType(unsigned type)
    {
        return type == HOTSPOT_NEWS_VENDOR || type == HOTSPOT_MISSION_VENDOR ||
               type == HOTSPOT_START_SHIP_DEALER || type == HOTSPOT_REPAIR;
    }
}

NavBarButton::NavBarButton()
    : disabled(0)
    , roomSwitch(1)
    , name()
    , idsName(nullptr)
    , control(nullptr)
    , hotspot(nullptr)
    , open(0)
    , type(0)
{
    // FUN_0043fd00: +0x24 Position is not written.
}

CNavBar::CNavBar()
    : CWinControl()
    , CButtonMover()
    , CButtonScaler()
    , m_VirtualRoom()
    , m_Buttons()
    , m_INIValues()
    , m_RoomControlNames()
    , m_ButtonControlNames()
    , m_Current(nullptr)
    , m_FadingOut(0)
    , m_FadeTimer(0.0f)
    , m_FadingIn(0)
    , m_VirtualRoomPending(0)
    , m_VirtualRoomLocation(0)
    , m_ScriptRunning(0)
    , m_LayoutDelay(0.0f)
    , m_RepairRedirect(0)
    , m_ReturnToDesk(0)
    , m_ManeuverFrame(nullptr)
    , m_ManeuverTab(nullptr)
    , m_PendingCharacter(nullptr)
    , m_CharacterPending(0)
    , m_ScaledBackground(nullptr)
    , m_ClosingButton(nullptr)
    , m_QueuedClose(nullptr)
    , m_QueuedOpen(nullptr)
{
    // FUN_0043d6e0. +0x39c m_DefaultMesh is left unwritten (Create sets it).
}

CNavBar::~CNavBar()
{
    // FUN_0043da70. The background subtree first.
    if (m_ScaledBackground != nullptr)
    {
        CWin3D::DeleteTree(m_ScaledBackground);
        m_ScaledBackground = nullptr;
    }
    // Every m_INIValues buffer freed, then the map emptied. The lists,
    // the string and the mover / scaler vectors follow in reverse declaration order, then
    // WinControl's dtor (FUN_0059fa50).
    std::map<std::string, char*>::iterator it;
    for (it = m_INIValues.begin(); it != m_INIValues.end(); ++it)
        delete[] it->second;
    m_INIValues.clear();
}

bool CNavBar::Create(CWin3D* newParent, void* data)
{
    // LAB_0043dc40. "m_ManeuverFrame" at (0, 0.176, -0.5).
    Vector const halfExtents = {0.0f, 0.0f, 0.0f};
    Vector const zero338 = {0.0f, 0.0f, 0.0f};
    Vector const framePosition = {0.0f, NNFloatBits(0x3e343958), NNFloatBits(0xbf000000)};
    m_ManeuverFrame = CreateStaticControl("ManeuverFrame", "Interface\\HUD\\HUD_maneuverbox6.cmp",
                                        &framePosition, nullptr, &halfExtents, 0, 0, 0, 1, 0, 0, 1,
                                        0, 0, 0, &zero338);
    // "m_ManeuverTab" at (0, 0.283, -1.0), hidden (property 1).
    Vector const tabPosition = {0.0f, NNFloatBits(0x3e90624e), NNFloatBits(0xbf800000)};
    m_ManeuverTab = CreateStaticControl("ManeuverTab", "Interface\\Baseside\\CITY_maneuvertab3.cmp",
                                      &tabPosition, nullptr, &halfExtents, 0, 0, 0, 1, 0, 0, 1, 0,
                                      0, 0, &zero338);
    m_ManeuverTab->Hide();

    // Win3D::Create (FUN_004b5060); on failure both children deleted
    // (their pointers are not cleared) and false.
    if (!CWin3D::Create(newParent, data))
    {
        if (m_ManeuverFrame != nullptr)
            CWin3D::DeleteTree(m_ManeuverFrame);
        if (m_ManeuverTab != nullptr)
            CWin3D::DeleteTree(m_ManeuverTab);
        return false;
    }

    // The layout ini through slot 28.
    char path[0x100];
    GetFileSysPath(path, "interface\\baseside\\navbar.ini", nullptr);
    LoadINI(path);

    // The same file's [NavBar] values into m_INIValues (FUN_0043f060).
    INIReader ini;
    if (ini.Open(path, false) && ini.FindHeader("NavBar") && ini.ReadValue())
    {
        do
        {
            char const* const name = ini.GetNamePtr();
            SetINIValue(name, ini.GetValueString());
        } while (ini.ReadValue());
    }

    // The mesh an unconfigured button shows.
    m_DefaultMesh = "interface\\baseside\\unknown.3db";
    return true;
}

void CNavBar::OnLocationEntered()
{
    // LAB_0043dfe0.
    m_ReturnToDesk = 0;
    if (CurrentRoomRuntime() == nullptr)
        return;
    if (GetClientCurrentLocationBaseData() == nullptr)
        return;
    Rebuild();
    // FUN_0043a460 again, its result unused.
    CurrentRoomRuntime();
    // Current = the first button whose hotspot reads state 1.
    NavBarButton* found = nullptr;
    std::list<NavBarButton>::iterator it;
    for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
    {
        if (it->hotspot != nullptr && it->hotspot->m_StateRead == 1)
        {
            found = &*it;
            break;
        }
    }
    m_Current = found;
    Refresh();
}

void CNavBar::Slot46(unsigned /*A*/)
{
    // FUN_0053e4a0 (empty).
}

void CNavBar::Refresh()
{
    // FUN_0043e050.
    std::list<NavBarButton>::iterator it;
    if (m_VirtualRoom.size() == 0)
    {
        // A room button is highlighted (0xc) when it is the current
        // location (DAT_00668740).
        unsigned const location = GetClientLocationCurrentRoom();
        for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
        {
            NavBarButton& button = *it;
            if (button.roomSwitch != 0)
            {
                button.control->SetProperty(WIN_PROP_LIT, button.type == location ? 1 : 0, 0);
            }
            else if (button.type == HOTSPOT_FRONT_DESK)
            {
                button.disabled = 1;
                button.control->Disable();
            }
            else if (button.type == HOTSPOT_REPAIR)
            {
                bool const needsRepair = CNNRepair::PlayerNeedsRepair();
                button.control->SetProperty(WIN_PROP_DISABLE, needsRepair ? 0 : 1, 0);
                button.disabled = needsRepair ? 0 : 1;
            }
            else
            {
                button.control->Enable();
            }
        }
    }
    else
    {
        // Inside a virtual room the room button whose hotspot's
        // room_switch strcmp-equals it is highlighted (the hotspot is not null-tested).
        for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
        {
            NavBarButton& button = *it;
            if (button.roomSwitch != 0)
            {
                char const* const switchObject = button.hotspot->m_RoomSwitch;
                bool const here = switchObject != nullptr && strcmp(m_VirtualRoom.c_str(), switchObject) == 0;
                button.control->SetProperty(WIN_PROP_LIT, here ? 1 : 0, 0);
            }
            else if (button.type == HOTSPOT_FRONT_DESK)
            {
                button.disabled = 1;
                button.control->Disable();
            }
            else if (button.type == HOTSPOT_REPAIR)
            {
                bool const needsRepair = CNNRepair::PlayerNeedsRepair();
                button.control->SetProperty(WIN_PROP_DISABLE, needsRepair ? 0 : 1, 0);
                button.disabled = needsRepair ? 0 : 1;
            }
            else
            {
                button.control->Enable();
            }
        }
    }
    LayoutRoomButtons();
    LayoutTabs(true);
}

void CNavBar::LayoutTabs(bool animate)
{
    // FUN_0043e210. The selected room button (+0x330 bit
    // 0x40). The first room button selected -> step -0.01 and stop; the selected one being the
    // last room button -> +0.01; otherwise 0 (reset at every room button). No selection ->
    // return.
    NavBarButton* selected = nullptr;
    NavBarButton* last = nullptr;
    float step = 0.0f;
    bool first = true;
    bool firstSelected = false;
    std::list<NavBarButton>::iterator it;
    for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
    {
        NavBarButton& button = *it;
        if (button.roomSwitch == 0)
            continue;
        step = 0.0f;
        if ((static_cast<CNNButtonControl*>(button.control)->GetButtonBits() & BUTTON_SELECTED) != 0)
        {
            selected = &button;
            if (first)
            {
                step = NNFloatBits(0xbc23d70a);
                firstSelected = true;
                break;
            }
        }
        last = &button;
        first = false;
    }
    if (!firstSelected && last == selected)
        step = NNFloatBits(0x3c23d70a);
    if (selected == nullptr)
        return;

    // Its offset (property 7).
    Vector base = {0.0f, 0.0f, 0.0f};
    selected->control->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&base), 0);

    // The enabled service tabs; 1..3 of them, else return.
    int count = 0;
    for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
    {
        if (it->roomSwitch == 0 && it->disabled == 0)
            ++count;
    }
    if (count <= 0 || count >= 4)
        return;
    int const tabIndex = count - 1;
    if (tabIndex > 0)
        base.x = base.x + step;

    // The tab mesh and its offset (x, 0.295, -1.0).
    m_ManeuverTab->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(g_TabMeshes[tabIndex]), 0);
    Vector const tabPosition = {base.x, NNFloatBits(0x3e970a3d), NNFloatBits(0xbf800000)};
    m_ManeuverTab->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&tabPosition), 0);

    float const* offset = g_TabOffsets[tabIndex];
    CButtonMover::Start(ANIM_SECONDS);
    m_LayoutDelay = LAYOUT_DELAY;

    // Every enabled tab laid out 0.065 below the selected button at
    // its x offset (slid there when bAnimate, placed otherwise); the desk (type 6) and dealer
    // (5 / 7 / 8) tabs remembered, enabled or not.
    NavBarButton* deskTab = nullptr;
    NavBarButton* dealerTab = nullptr;
    for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
    {
        NavBarButton& button = *it;
        if (button.roomSwitch != 0)
            continue;
        if (button.disabled == 0)
        {
            Vector end;
            if (animate)
            {
                button.control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&base), 0);
                end.x = *offset + base.x;
                end.y = base.y - NNFloatBits(0x3d851eb8);
                end.z = base.z;
                ++offset;
                CButtonMover::AddButton(button.control, &base, &end);
            }
            else
            {
                end.x = *offset + base.x;
                end.y = base.y - NNFloatBits(0x3d851eb8);
                end.z = base.z;
                ++offset;
                button.control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&end), 0);
            }
            button.position = end;
        }
        if (button.type == HOTSPOT_FRONT_DESK)
            deskTab = &button;
        if (button.type == HOTSPOT_START_DEALER || button.type == HOTSPOT_START_SHIP_DEALER ||
            button.type == HOTSPOT_START_EQUIP_DEALER)
            dealerTab = &button;
    }

    // While sliding, the desk tab starts where the dealer tab sits.
    if (animate && deskTab != nullptr && dealerTab != nullptr)
        deskTab->control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&dealerTab->position), 0);
}

void CNavBar::LayoutRoomButtons()
{
    // FUN_0043e4c0. The room buttons, counted up to 5.
    int count = 0;
    std::list<NavBarButton>::iterator it;
    for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
    {
        if (it->roomSwitch != 0)
            ++count;
    }
    if (count > 5)
        count = 5;

    // Each at (offset, 0.007, 0), walking every room button.
    float const* offset = g_RowOffsets[count];
    for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
    {
        if (it->roomSwitch == 0)
            continue;
        Vector const position = {*offset, NNFloatBits(0x3be56042), 0.0f};
        it->control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&position), 0);
        ++offset;
    }

    // The frame mesh DAT_00610c68[count - 1]. With no room button
    // retail reads index -1, the dword 0x00610c40 -- row 5's offsets taken as a mesh name
    // (a retail defect, reproduced).
    char const* const mesh =
        count > 0 ? g_BoxMeshes[count - 1] : reinterpret_cast<char const*>(&g_RowOffsetData[9]);
    m_ManeuverFrame->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(mesh), 0);
}

void CNavBar::RefreshRepairTab(bool force)
{
    // FUN_0043e570: the first repair tab (type 0xc) disabled unless the ship is
    // damaged and bForce is clear; a changed state re-lays the tabs without sliding.
    std::list<NavBarButton>::iterator it;
    for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
    {
        NavBarButton& button = *it;
        if (button.roomSwitch != 0 || button.type != HOTSPOT_REPAIR)
            continue;
        bool const needsRepair = CNNRepair::PlayerNeedsRepair();
        unsigned char const disable = (needsRepair && !force) ? 0 : 1;
        button.control->SetProperty(WIN_PROP_DISABLE, disable, 0);
        unsigned char const old = button.disabled;
        button.disabled = disable;
        if (old != disable)
            LayoutTabs(false);
        return;
    }
}

void CNavBar::NotifyServiceWindows()
{
    // FUN_0043e600.
    NotifyServiceWindow("NN_Repair");
    NotifyServiceWindow("NN_ShipTrader");
    NotifyServiceWindow("NN_News");
    NotifyServiceWindow("NN_MissionVendor");
}

void CNavBar::Draw()
{
    // FUN_0043e6c0: WinControl::Draw (FUN_005a0760) only while the cursor shows, no fade runs
    // and the HUD does not block picking.
    if (GetClientMouseCursorDrawFlag() == 0)
        return;
    if (m_FadingOut != 0 || m_FadingIn != 0)
        return;
    if (HUDIsMousePickBlocked())
        return;
    CWinControl::Draw();
}

void CNavBar::Update()
{
    // LAB_0043e700. The children first (FUN_005a17b0 inlined).
    CWin3D::Update();

    // Everything hidden unless the cursor shows, no fade runs and no
    // NeuroNet screen is up; the tab mesh also needs an enabled tab; disabled buttons re-greyed.
    bool const show = GetClientMouseCursorDrawFlag() != 0 && m_FadingOut == 0 &&
                       m_FadingIn == 0 && !g_NNScreenUp;
    uintptr_t const hide = show ? 0 : 1;
    m_ManeuverFrame->SetProperty(WIN_PROP_HIDE, hide, 0);
    int enabledTabs = 0;
    std::list<NavBarButton>::iterator it;
    for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
    {
        if (it->roomSwitch == 0 && it->disabled == 0)
            ++enabledTabs;
    }
    m_ManeuverTab->SetProperty(WIN_PROP_HIDE, (show && enabledTabs != 0) ? 0 : 1, 0);
    for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
    {
        it->control->SetProperty(WIN_PROP_HIDE, hide, 0);
        if (it->disabled != 0)
            it->control->Disable();
    }

    // With the bar up, the return to the desk tab and the animations.
    if (GetClientMouseCursorDrawFlag() != 0 && m_FadingOut == 0 && m_FadingIn == 0 &&
        !g_NNScreenUp)
    {
        if (m_ReturnToDesk != 0)
        {
            // An open repair tab, or no animation running.
            bool repairOpen = false;
            for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
            {
                if (it->roomSwitch == 0 && it->open != 0 && it->type == HOTSPOT_REPAIR)
                    repairOpen = true;
            }
            if (repairOpen || !IsAnimating())
            {
                // No dealer window -> the desk tab (type 6) activated.
                if (Win3DFindByName("NN_Dealer") == nullptr &&
                    Win3DFindByName("NN_ShipTrader") == nullptr)
                {
                    m_ReturnToDesk = 0;
                    for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
                    {
                        if (it->roomSwitch == 0 && it->type == HOTSPOT_FRONT_DESK)
                        {
                            ActivateButton(m_Current, &*it);
                            break;
                        }
                    }
                }
            }
        }
        // The layout delay counts down, then the animations run.
        if (m_LayoutDelay > 0.0f)
            m_LayoutDelay = (float)((double)m_LayoutDelay -
                                             GetClientFrameTimeCapped());
        else
        {
            CButtonMover::Update();
            CButtonScaler::Update();
        }
    }

    // A running fade; once m_FadeTimer (kept at extended precision for
    // the compare) reaches the fade duration, the fade-out moves the camera to the desk and
    // the fade-in shows the cursor and enters Current's room.
    if (m_FadingOut != 0 || m_FadingIn != 0)
    {
        double const elapsed = GetClientFrameTimeCapped() + (double)m_FadeTimer;
        m_FadeTimer = (float)elapsed;
        if (elapsed >= (double)GetFadeDuration())
        {
            if (m_FadingOut != 0)
            {
                m_FadingOut = 0;
                CameraToDesk();
            }
            else if (m_FadingIn != 0)
            {
                m_FadingIn = 0;
                SetClientMouseCursorDrawFlag(1);
                SelectRoomButton(m_Current);
            }
        }
    }

    // A virtual room entered by a room button, once the location
    // changed -- its desk camera and the player at its desk (three independent tests).
    if (m_VirtualRoomPending != 0 && m_VirtualRoomLocation != GetClientLocationCurrentRoom())
    {
        m_VirtualRoomPending = 0;
        if (m_VirtualRoom.size() != 0)
        {
            CRoomRuntime* const room = CurrentRoomRuntime();
            if (_stricmp(m_VirtualRoom.c_str(), "Trader") == 0) // DACOM stricmp
            {
                room->SnapCamera("Camera_Trader_Desk");
                PlacePlayerAtSetpoint("Player_Trader");
            }
            if (_stricmp(m_VirtualRoom.c_str(), "Equipment") == 0)
            {
                room->SnapCamera("Camera_Equip_Desk");
                PlacePlayerAtSetpoint("Player_Equip");
            }
            if (_stricmp(m_VirtualRoom.c_str(), "ShipDealer") == 0)
            {
                room->SnapCamera("Camera_Ship_Desk");
                PlacePlayerAtSetpoint("Player_Ship");
            }
        }
    }

    // A repair redirect waiting for the equipment room opens the
    // repair tab once the bar is idle there.
    if (m_RepairRedirect != 0 && m_FadingOut == 0 && m_FadingIn == 0 && m_LayoutDelay <= 0.0f &&
        !IsAnimating() && GetClientMouseCursorDrawFlag() != 0 && m_FadingOut == 0 &&
        m_FadingIn == 0 && !g_NNScreenUp)
    {
        bool inEquipment = false;
        if (m_VirtualRoom.size() != 0)
            inEquipment = _stricmp(m_VirtualRoom.c_str(), "Equipment") == 0;
        else
        {
            unsigned const location = GetClientLocationCurrentRoom();
            inEquipment = location == MakeLocationID(CurrentBaseID(), "Equipment");
        }
        if (inEquipment)
        {
            m_RepairRedirect = 0;
            for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
            {
                if (it->roomSwitch == 0 && it->type == HOTSPOT_REPAIR)
                {
                    OpenService(&*it);
                    break;
                }
            }
        }
    }

    // A clicked character's walk finished -- the slide completed and
    // the character clicked (slot 12 with a zeroed point, FUN_00415850). Without a character
    // the pending flag stays set.
    if (m_CharacterPending != 0 && m_FadingOut == 0 && m_FadingIn == 0 &&
        GetClientMouseCursorDrawFlag() != 0 && m_FadingOut == 0 && m_FadingIn == 0 &&
        !g_NNScreenUp)
    {
        CButtonMover::Finish();
        if (m_PendingCharacter != nullptr)
        {
            int const point[2] = {0, 0};
            m_PendingCharacter->OnHotspotClick(0, point);
            m_PendingCharacter = nullptr;
            m_CharacterPending = 0;
        }
    }

    // A queued close runs once idle (FUN_00440260's body inlined:
    // the background at full size, shrunk to the type's scale); a close that finds the bar
    // animating again after the notify is dropped.
    if (!IsAnimating() && m_QueuedClose != nullptr)
    {
        NotifyServiceWindows();
        NavBarButton* const button = m_QueuedClose;
        if (IsAnimating())
        {
            m_QueuedClose = nullptr;
            return;
        }
        m_ClosingButton = button;
        PlayOrRewindUISoundSlot(UI_SOUND_MOTION_SWISH);
        MakeServiceBackground(button->type, 1.0f);
        float const scale = ServiceScale(button->type);
        CButtonScaler::Start(ANIM_SECONDS);
        CButtonScaler::AddButton(m_ScaledBackground, 1.0f, scale);
        m_QueuedClose = nullptr;
        return;
    }
    // Else a queued open.
    if (!IsAnimating() && m_QueuedOpen != nullptr)
    {
        OpenService(m_QueuedOpen);
        m_QueuedOpen = nullptr;
    }
}

intptr_t CNavBar::SetProperty(int msg, uintptr_t a, uintptr_t /*B*/)
{
    // LAB_0043ee80. Retail answers every other Msg with 0 and does not forward to
    // WinControl::SetProperty.
    if (msg != WIN_NOTIFY_CLICK)
        return 0;
    if (g_NNScreenUp)
        return 0;
    // Swallowed while animating or while the room camera moves.
    if (IsAnimating())
        return 1;
    CRoomRuntime* const room = CurrentRoomRuntime();
    if (room != nullptr && room->IsCameraMoving() != 0)
        return 1;

    // The button whose control was clicked; none -> 0.
    NavBarButton* button = nullptr;
    std::list<NavBarButton>::iterator it;
    for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
    {
        if (reinterpret_cast<uintptr_t>(it->control) == a)
        {
            button = &*it;
            break;
        }
    }
    if (button == nullptr)
        return 0;

    // A dealer tab clicks its dealer character when the room has one.
    if (button->roomSwitch == 0)
    {
        int role = CHARACTER_ROLE_NONE;
        if (button->type == HOTSPOT_START_DEALER)
            role = CHARACTER_ROLE_TRADER;
        else if (button->type == HOTSPOT_START_SHIP_DEALER)
            role = CHARACTER_ROLE_SHIP_DEALER;
        else if (button->type == HOTSPOT_START_EQUIP_DEALER)
            role = CHARACTER_ROLE_EQUIPMENT_DEALER;
        if (role != CHARACTER_ROLE_NONE)
        {
            CCharacterObject* const character =
                CurrentRoomRuntime()->FindCharacterByRole(role);
            if (character != nullptr)
            {
                int const point[2] = {0, 0}; // FUN_00415850
                character->OnHotspotClick(0, point);
                return 1;
            }
        }
    }

    // A stateful hotspot runs its transition, anything else its action.
    if (button->hotspot != nullptr && button->hotspot->m_StateRead != 0)
    {
        if (m_Current == nullptr)
            m_Current = button;
        ActivateButton(m_Current, button);
        return 1;
    }
    OnButtonClicked(button);
    return 1;
}

void CNavBar::SaveINI(FILE* file)
{
    // LAB_0043efd0.
    fprintf(file, "[NavBar]\n");
    std::map<std::string, char*>::iterator it;
    for (it = m_INIValues.begin(); it != m_INIValues.end(); ++it)
        fprintf(file, "%s = %s\n", it->first.c_str(), it->second);
    fprintf(file, "\n");
}

bool CNavBar::SetINIValue(char const* name, char const* value)
{
    // FUN_0043f060: a missing key gets a new 0x80-byte buffer (FUN_00442b10 insert),
    // then the key is looked up again (FUN_00594de0) and Value copied in unbounded.
    std::string const key(name);
    if (m_INIValues.find(key) == m_INIValues.end())
        m_INIValues.insert(std::map<std::string, char*>::value_type(key, new char[0x80]));
    strcpy(m_INIValues.find(key)->second, value);
    return true;
}

void CNavBar::Rebuild()
{
    // FUN_0043f2e0. The list emptied and the nine RoomControl /
    // ButtonControl child names queued.
    m_Buttons.clear();
    char controlName[0x100];
    int index = 0;
    for (index = 1; index < 10; ++index)
    {
        sprintf(controlName, "RoomControl%d", index);
        m_RoomControlNames.push_back(std::string(controlName));
        sprintf(controlName, "ButtonControl%d", index);
        m_ButtonControlNames.push_back(std::string(controlName));
    }

    // One button per hotspot of the current room (runtime +0x40).
    RoomData* const data = GetRoomRuntimeRoomData(CurrentRoomRuntime());
    size_t hotspotIndex = 0;
    for (hotspotIndex = 0; hotspotIndex < data->m_Hotspots.size(); ++hotspotIndex)
    {
        RoomButtonInfo const* const hotspot = data->m_Hotspots[hotspotIndex];

        // A hotspot of another virtual room is skipped, except the
        // Deck / Planetscape ones outside any virtual room.
        if (hotspot->m_VirtualRoom != nullptr && m_VirtualRoom.compare(hotspot->m_VirtualRoom) != 0)
        {
            if (_stricmp(hotspot->m_VirtualRoom, "Deck") != 0 &&
                _stricmp(hotspot->m_VirtualRoom, "Planetscape") != 0)
                continue;
            if (m_VirtualRoom.size() != 0)
                continue;
        }

        // A news hotspot (behaviour 2) only with news at this base.
        if (hotspot->m_Behavior == HOTSPOT_NEWS_VENDOR)
        {
            MirrorPropertyBucket<NewsBroadcastProperties>* const news =
                GetClientLocationBaseNews(GetRoomRuntimeBaseID(CurrentRoomRuntime()));
            int newsCount = 0;
            MetaNode<NewsBroadcastProperties>* node = nullptr;
            while (news->m_List.Traverse(node, true))
                ++newsCount;
            if (newsCount == 0)
                continue;
        }

        // A room button for a set_virtual_room or room_switch hotspot
        // (the latter selected when it names this room), else a tab of the hotspot's behaviour.
        NavBarButton* button = nullptr;
        if (hotspot->m_SetVirtualRoom != nullptr && hotspot->m_RoomSwitch != nullptr)
        {
            unsigned const location = MakeLocationID(CurrentBaseID(), hotspot->m_RoomSwitch);
            button = AddButton(location, 0, 1, hotspot->m_SetVirtualRoom, hotspot->m_Name);
        }
        else if (hotspot->m_RoomSwitch != nullptr)
        {
            int const thisRoom = strcmp(hotspot->m_RoomSwitch, data->m_Nickname) == 0 ? 1 : 0;
            unsigned const location = MakeLocationID(CurrentBaseID(), hotspot->m_RoomSwitch);
            button = AddButton(location, thisRoom, 1, hotspot->m_RoomSwitch, hotspot->m_Name);
        }
        else
        {
            button = AddButton((unsigned)hotspot->m_Behavior, 0, 0, hotspot->m_Name,
                               hotspot->m_Name);
        }
        if (button == nullptr)
            continue;

        button->hotspot = hotspot;
        if (hotspot->m_RoomSwitch != nullptr && m_VirtualRoom.compare(hotspot->m_RoomSwitch) == 0)
            m_Current = button;
    }

    // The launch tab in the Cityscape / Deck / Planetscape rooms outside
    // any other virtual room, with a ship to launch.
    char const* const nickname = data->m_Nickname;
    if (strcmp(nickname, "Cityscape") == 0 || strcmp(nickname, "Deck") == 0 ||
        strcmp(nickname, "Planetscape") == 0)
    {
        if (m_VirtualRoom.size() == 0 || strcmp(m_VirtualRoom.c_str(), "Deck") == 0 ||
            strcmp(m_VirtualRoom.c_str(), "Planetscape") == 0)
        {
            if (GetPlayerShipArchetypeIDRetail() != 0)
                AddButton(4, 0, 0, "IDS_HOTSPOT_LAUNCH", "IDS_HOTSPOT_LAUNCH");
        }
    }

    // Every unused child reset to the default mesh, no tooltip,
    // hidden and disabled; both name queues emptied (ButtonControl first).
    std::list<std::string>::iterator name;
    for (name = m_ButtonControlNames.begin(); name != m_ButtonControlNames.end(); ++name)
    {
        CWinControl* const control = FindChild(name->c_str());
        if (control == nullptr)
            continue;
        control->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(m_DefaultMesh), 0);
        control->SetProperty(WIN_PROP_TOOL_TIP, 0, 0);
        control->Hide();
        control->Disable();
    }
    m_ButtonControlNames.clear();
    for (name = m_RoomControlNames.begin(); name != m_RoomControlNames.end(); ++name)
    {
        CWinControl* const control = FindChild(name->c_str());
        if (control == nullptr)
            continue;
        control->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(m_DefaultMesh), 0);
        control->SetProperty(WIN_PROP_TOOL_TIP, 0, 0);
        control->Hide();
        control->Disable();
    }
    m_RoomControlNames.clear();
}

NavBarButton* CNavBar::AddButton(unsigned type, int /*Unused*/, unsigned char roomSwitch,
                                 char const* name, char const* idsName)
{
    // FUN_0043f8e0. These names are always room buttons.
    if (strcmp(name, "Cityscape") == 0 || strcmp(name, "Deck") == 0 ||
        strcmp(name, "Planetscape") == 0 || strcmp(name, "IDS_HOTSPOT_DECK") == 0 ||
        strcmp(name, "IDS_HOTSPOT_PLANETSCAPE") == 0)
        roomSwitch = 1;

    // Room buttons take the next "ButtonControlN", tabs the next
    // "RoomControlN" (the queue's front, popped). Retail assumes the queue is not empty.
    std::string controlName;
    if (roomSwitch != 0)
    {
        controlName = m_ButtonControlNames.front();
        m_ButtonControlNames.pop_front();
    }
    else
    {
        controlName = m_RoomControlNames.front();
        m_RoomControlNames.pop_front();
    }

    // A type of -1 becomes the location Name of this base.
    if (type == 0xffffffff)
        type = MakeLocationID(CurrentBaseID(), name);

    // The child; none -> null.
    CWinControl* const control = FindChild(controlName.c_str());
    if (control == nullptr)
        return nullptr;

    // Pushed to the front (FUN_0043fd00, FUN_00442ab0 at begin()).
    m_Buttons.push_front(NavBarButton());
    NavBarButton* const button = &m_Buttons.front();
    button->idsName = idsName;
    button->name = name;
    button->roomSwitch = roomSwitch;
    button->type = type;
    button->control = control;

    // Its tooltip ids (DAT_00610c80), FDUMP when unknown.
    int ids = 0;
    if (!g_HotspotIDs->Lookup(button->idsName, &ids, 0x13))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown HotspotName = '%s'\n", g_NavBarCpp,
              0x530, button->idsName);
    }

    // Shown, the tooltip (a ship dealer's tab of type 8 says
    // "equipment dealer"), the ids kept in +0x2ec, tabs flagged 0x36.
    button->control->Show();
    button->control->SetProperty(WIN_PROP_TOOL_TIP, (uintptr_t)ids, 0);
    if (ids == 0x196b && type == HOTSPOT_START_EQUIP_DEALER)
        button->control->SetProperty(WIN_PROP_TOOL_TIP, 0x1968, 0);
    button->control->m_UserData = ids;
    if (roomSwitch == 0)
        button->control->SetProperty(BUTTON_PROP_SPIN, 1, 0);

    // Its mesh from m_INIValues; without an entry the default mesh, and
    // the path the control reports (property 0xb) recorded under the hotspot name.
    std::map<std::string, char*>::iterator found = m_INIValues.find(button->name);
    if (found != m_INIValues.end())
    {
        button->control->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(found->second), 0);
    }
    else
    {
        button->control->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(m_DefaultMesh), 0);
        char meshPath[0x100];
        button->control->SetProperty(WIN_PROP_GET_MESH_PATH, reinterpret_cast<uintptr_t>(meshPath), 0x100);
        SetINIValue(button->name.c_str(), meshPath);
    }
    return button;
}

void CNavBar::SelectRoomButton(NavBarButton* button)
{
    // FUN_0043fd30. The room already entered -> nothing (the
    // hotspot is not null-tested here).
    char const* const switchObject = button->hotspot->m_RoomSwitch;
    if (switchObject != nullptr && strcmp(m_VirtualRoom.c_str(), switchObject) == 0)
        return;

    // The first call latches bit 0x10000 of the control's +0x2ec and
    // fades out (FUN_00412050(1.0, 1 / duration)); the room camera released, the cursor hidden
    // and the service windows told.
    CWinControl* const control = button->control;
    if ((control->m_UserData & 0x10000) == 0)
    {
        control->m_UserData |= 0x10000;
        m_Current = button;
        SetFadeTarget(1.0f, (float)(1.0 / (double)GetFadeDuration()));
        m_FadingOut = 1;
        m_FadeTimer = 0.0f;
        CurrentRoomRuntime()->ClearCameraMoving();
        SetClientMouseCursorDrawFlag(0);
        NotifyServiceWindows();
        return;
    }

    // The second (after the fade) clears the latch word, enters the
    // virtual room (or none) and rebuilds.
    control->m_UserData &= 0xffff;
    RoomButtonInfo const* const hotspot = button->hotspot;
    if (hotspot != nullptr && hotspot->m_RoomSwitch != nullptr)
        m_VirtualRoom.assign(hotspot->m_RoomSwitch);
    else
        m_VirtualRoom.erase();
    m_Current = nullptr;
    Rebuild();
    Refresh();
}

void CNavBar::CameraToDesk()
{
    // FUN_0043ffa0. Current is not null-tested.
    NavBarButton* const button = m_Current;
    CRoomRuntime* const room = CurrentRoomRuntime();
    RoomButtonInfo const* const hotspot = button->hotspot;
    bool defaultCamera = true;
    if (hotspot != nullptr && hotspot->m_RoomSwitch != nullptr)
    {
        char const* const switchObject = hotspot->m_RoomSwitch;
        if (_stricmp(switchObject, "Trader") == 0)
        {
            room->SnapCamera("Camera_Trader_Desk");
            PlacePlayerAtSetpoint("Player_Trader");
            defaultCamera = false;
        }
        else if (_stricmp(switchObject, "Equipment") == 0)
        {
            room->SnapCamera("Camera_Equip_Desk");
            PlacePlayerAtSetpoint("Player_Equip");
            defaultCamera = false;
        }
        else if (_stricmp(switchObject, "ShipDealer") == 0)
        {
            room->SnapCamera("Camera_Ship_Desk");
            PlacePlayerAtSetpoint("Player_Ship");
            defaultCamera = false;
        }
        else if (_stricmp(switchObject, "Planetscape") != 0 && _stricmp(switchObject, "Deck") != 0)
        {
            // Another room keeps its camera.
            defaultCamera = false;
        }
    }
    if (defaultCamera)
        room->SnapCamera("Camera_0");

    // Fade back in.
    SetFadeTarget(0.0f, (float)(1.0 / (double)GetFadeDuration()));
    m_FadingIn = 1;
    m_FadeTimer = 0.0f;
}

void CNavBar::OpenService(NavBarButton* button)
{
    // FUN_004400d0. While animating it is queued.
    if (IsAnimating())
    {
        m_QueuedOpen = button;
        return;
    }
    NNMainButtonOnModalOpen();
    PlayOrRewindUISoundSlot(UI_SOUND_MOTION_SWISH);

    // A service tab slides from where it is to its type's target
    // (the repair tab also asks for the desk afterwards).
    Vector const* target = nullptr;
    switch (button->type)
    {
    case HOTSPOT_REPAIR:
        target = &NAV_BAR_REPAIR_TARGET;
        break;
    case HOTSPOT_START_SHIP_DEALER:
        target = &NAV_BAR_SHIP_TARGET;
        break;
    case HOTSPOT_MISSION_VENDOR:
        target = &NAV_BAR_MISSION_TARGET;
        break;
    case HOTSPOT_NEWS_VENDOR:
        target = &NAV_BAR_NEWS_TARGET;
        break;
    default:
        return;
    }
    button->open = 1;
    button->control->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&button->position), 0);
    if (button->type == HOTSPOT_REPAIR)
        m_ReturnToDesk = 1;
    CButtonMover::Start(ANIM_SECONDS);
    CButtonMover::AddButton(button->control, &button->position, target);
}

void CNavBar::CloseService(NavBarButton* button)
{
    // FUN_00440260. While animating it is queued.
    if (IsAnimating())
    {
        m_QueuedClose = button;
        return;
    }
    // The background at full size shrinks to the type's scale.
    m_ClosingButton = button;
    PlayOrRewindUISoundSlot(UI_SOUND_MOTION_SWISH);
    MakeServiceBackground(button->type, 1.0f);
    float const scale = ServiceScale(button->type);
    CButtonScaler::Start(ANIM_SECONDS);
    CButtonScaler::AddButton(m_ScaledBackground, 1.0f, scale);
}

float CNavBar::ServiceScale(unsigned type)
{
    // FUN_00440410: 2 / 3 / 0xc -> 0.08 (DAT_005cb890), 7 -> 0.05 (DAT_005cb88c),
    // anything else 1.0 (DAT_005c75dc).
    switch (type)
    {
    case HOTSPOT_NEWS_VENDOR:
    case HOTSPOT_MISSION_VENDOR:
    case HOTSPOT_REPAIR:
        return NNFloatBits(0x3da3d70a);
    case HOTSPOT_START_SHIP_DEALER:
        return NNFloatBits(0x3d4ccccd);
    default:
        return 1.0f;
    }
}

void CNavBar::MakeServiceBackground(unsigned type, float scale)
{
    // FUN_00440460: the type's background mesh and position; other types none.
    switch (type)
    {
    case HOTSPOT_REPAIR:
    {
        Vector const position = {0.0f, 0.0f, NNFloatBits(0xbf8ccccd)};
        MakeScaledBackground(scale, "Interface\\NeuroNet\\Inventory\\repair_bakgrnd.cmp",
                             &position);
        return;
    }
    case HOTSPOT_START_SHIP_DEALER:
    {
        Vector const position = {0.0f, NNFloatBits(0xbdb020c5), NNFloatBits(0xbfa4dd2f)};
        MakeScaledBackground(scale, "Interface\\NeuroNet\\Inventory\\INV_biginforcard_center.cmp",
                             &position);
        return;
    }
    case HOTSPOT_NEWS_VENDOR:
    case HOTSPOT_MISSION_VENDOR:
    {
        Vector const position = {0.0f, NNFloatBits(0xbdcccccd), NNFloatBits(0xbfbfbe77)};
        MakeScaledBackground(scale, "Interface\\NeuroNet\\NewsVendor\\NEWS_background.cmp",
                             &position);
        return;
    }
    default:
        return;
    }
}

void CNavBar::OnScaleFinished()
{
    // LAB_00440560 (this = the +0x34c face).
    if (m_ClosingButton != nullptr)
    {
        // The shrunk background deleted.
        if (m_ScaledBackground != nullptr)
        {
            CWin3D::DeleteTree(m_ScaledBackground);
            m_ScaledBackground = nullptr;
        }
        // The closing tab slides home from its target and is enabled
        // again; other types do nothing.
        switch (m_ClosingButton->type)
        {
        case HOTSPOT_REPAIR:
            CButtonMover::Start(ANIM_SECONDS);
            CButtonMover::AddButton(m_ClosingButton->control, &NAV_BAR_REPAIR_TARGET,
                                   &m_ClosingButton->position);
            m_ClosingButton->disabled = 0;
            m_ClosingButton->control->Enable();
            m_ClosingButton->open = 0;
            return;
        case HOTSPOT_START_SHIP_DEALER:
        case HOTSPOT_NEWS_VENDOR:
        case HOTSPOT_MISSION_VENDOR:
        {
            Vector const* const target = m_ClosingButton->type == HOTSPOT_START_SHIP_DEALER
                                            ? &NAV_BAR_SHIP_TARGET
                                            : (m_ClosingButton->type == HOTSPOT_NEWS_VENDOR ? &NAV_BAR_NEWS_TARGET
                                                                        : &NAV_BAR_MISSION_TARGET);
            CButtonMover::Start(ANIM_SECONDS);
            m_ClosingButton->open = 0;
            CButtonMover::AddButton(m_ClosingButton->control, target, &m_ClosingButton->position);
            m_ClosingButton->disabled = 0;
            m_ClosingButton->control->Enable();
            return;
        }
        default:
            return;
        }
    }

    // The grown background deleted.
    if (m_ScaledBackground != nullptr)
    {
        CWin3D::DeleteTree(m_ScaledBackground);
        m_ScaledBackground = nullptr;
    }

    // The open tab's window comes up.
    std::list<NavBarButton>::iterator it;
    for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
    {
        NavBarButton& button = *it;
        if (button.roomSwitch != 0 || button.open == 0)
            continue;
        switch (button.type)
        {
        case HOTSPOT_NEWS_VENDOR:
        case HOTSPOT_MISSION_VENDOR:
        {
            // The room's controllers for the news / mission vendor.
            NNMainButtonOnModalOpen();
            CRoomRuntime* const room = CurrentRoomRuntime();
            if (room != nullptr)
                room->NotifyControllers(-1, 3, (int)button.type);
            return;
        }
        case HOTSPOT_REPAIR:
        {
            // NN_Repair, placed (property 0x42) at (0, 0, -1.1).
            CWin3D* const repair = WinFactoryCreate("NN_Repair", "NN_Repair", nullptr, nullptr);
            if (repair == nullptr)
                return;
            float const position[3] = {0.0f, 0.0f, NNFloatBits(0xbf8ccccd)};
            static_cast<CWinControl*>(repair)->SetProperty(
                0x42, reinterpret_cast<uintptr_t>(position), 0);
            return;
        }
        case HOTSPOT_START_SHIP_DEALER:
        {
            // The base's solar marked visited for the ship dealer
            // (flag 0x10, the server told), NN_ShipTrader, the desk tab back.
            unsigned const solar = GetClientLocationBaseSolarID();
            if (solar != 0)
            {
                unsigned char flags = 0;
                GetPlayerVisitFlagsRetail(solar, &flags, 0, 0);
                flags |= 0x10;
                SetPlayerVisitFlagsRetail(solar, flags, true);
            }
            WinFactoryCreate("NN_ShipTrader", "NN_ShipTrader", nullptr, nullptr);
            ToggleDealerTabs(true);
            return;
        }
        default:
            return;
        }
    }
}

void CNavBar::OnMoveFinished()
{
    // LAB_004408b0 (this = the +0x32c face). A closed tab is home --
    // the dealer tab swapped back for the ship dealer, the repair tab refreshed.
    if (m_ClosingButton != nullptr)
    {
        if (m_ClosingButton->type == HOTSPOT_START_SHIP_DEALER)
            ToggleDealerTabs(false);
        m_ClosingButton = nullptr;
        RefreshRepairTab(false);
        return;
    }

    if (m_ScaledBackground != nullptr)
    {
        CWin3D::DeleteTree(m_ScaledBackground);
        m_ScaledBackground = nullptr;
    }

    // An opened tab arrived -- its background grows from the type's
    // scale to full size and the tab is disabled.
    std::list<NavBarButton>::iterator it;
    for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
    {
        NavBarButton& button = *it;
        if (button.roomSwitch != 0 || button.open == 0)
            continue;
        float const scale = ServiceScale(button.type);
        MakeServiceBackground(button.type, scale);
        CButtonScaler::Start(ANIM_SECONDS);
        CButtonScaler::AddButton(m_ScaledBackground, scale, 1.0f);
        button.disabled = 1;
        button.control->Disable();
        return;
    }
}

void CNavBar::OnButtonClicked(NavBarButton* button)
{
    // FUN_00440ac0.
    m_RepairRedirect = 0;
    CRoomRuntime* const room = CurrentRoomRuntime(); // FUN_00438c00
    RoomButtonInfo const* const hotspot = button->hotspot;

    // Behaviour 0xb hotspots switch rooms.
    if (hotspot != nullptr && hotspot->m_Behavior == HOTSPOT_VIRTUAL_ROOM)
    {
        SelectRoomButton(button);
        return;
    }

    // The current location's own button leaves a virtual room.
    unsigned const type = button->type;
    if (type != 0 && type == GetClientLocationCurrentRoom())
    {
        if (m_VirtualRoom.size() == 0)
            return;
        m_VirtualRoom.erase();
        SelectRoomButton(button);
        return;
    }

    // Another room button -- its virtual room (entered once the
    // location changes), the room's controllers told, the service windows told.
    if (button->roomSwitch != 0 && type != 0 && hotspot != nullptr)
    {
        m_VirtualRoom.erase();
        if (hotspot->m_SetVirtualRoom != nullptr)
        {
            m_VirtualRoom.assign(hotspot->m_SetVirtualRoom);
            m_VirtualRoomPending = 1;
            m_VirtualRoomLocation = GetClientLocationCurrentRoom();
        }
        room->NotifyControllers(-1, 3, (int)button->type);
        NotifyServiceWindows();
        return;
    }

    // Outside 2..0xc retail takes the 0xb case.
    switch (type)
    {
    case HOTSPOT_NEWS_VENDOR:
    case HOTSPOT_MISSION_VENDOR:
    {
        // News / missions: open -- the other open service closed
        // first; open already -- its window told and closed.
        if (button->open == 0)
        {
            NotifyServiceWindows();
            std::list<NavBarButton>::iterator it;
            for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
            {
                if (it->roomSwitch == 0 && it->open != 0)
                {
                    if (IsServiceType(it->type))
                        CloseService(&*it);
                    break;
                }
            }
            OpenService(button);
            return;
        }
        NotifyServiceWindow(type == HOTSPOT_NEWS_VENDOR ? "NN_News" : "NN_MissionVendor");
        CloseService(button);
        return;
    }
    case HOTSPOT_LAUNCH:
    {
        // Launch -- the equipment checked, the ship's launch script
        // (or straight to the mission briefing), then the bar and its controls destroyed.
        if (!CheckLaunchEquipment())
            return;
        if (GetPlayerShipArchetypeIDRetail() == 0)
            return;
        CObjectShip* const ship = GFObjectShip();
        if (ship != nullptr)
            ship->PlayLaunchScript();
        else
            RequestGameflowMissionBriefing();
        CWin3D* const found = Win3DFindByName("NavBar");
        if (found == nullptr)
            return;
        CNavBar* const bar = static_cast<CNavBar*>(found);
        if (bar->m_ScaledBackground != nullptr)
        {
            CWin3D::DeleteTree(bar->m_ScaledBackground);
            bar->m_ScaledBackground = nullptr;
        }
        NavBarDeleteRoomControls();
        bar->Destroy();
        delete bar; // usually this -- nothing after it touches a member
        return;
    }
    case HOTSPOT_START_DEALER:
    case HOTSPOT_START_EQUIP_DEALER:
    {
        // Commodity dealer (visit flag 4) / equipment dealer (8):
        // the base's solar marked, the dealer screen opened.
        unsigned const solar = GetClientLocationBaseSolarID();
        if (solar != 0)
        {
            unsigned char flags = 0;
            GetPlayerVisitFlagsRetail(solar, &flags, 0, 0);
            flags |= type == HOTSPOT_START_DEALER ? 4 : 8;
            SetPlayerVisitFlagsRetail(solar, flags, true);
        }
        // FUN_00477ab0(1 or 3, 0, 0, 0).
        NNInventoryOpenDealer(type == HOTSPOT_START_DEALER ? TRADE_MODE_COMMODITY : TRADE_MODE_EQUIPMENT,
                              nullptr, nullptr, 0);
        return;
    }
    case HOTSPOT_FRONT_DESK:
    case HOTSPOT_MOVE_RIGHT:
    case HOTSPOT_MOVE_LEFT:
        return;
    case HOTSPOT_START_SHIP_DEALER:
    {
        // The ship dealer tab.
        if (button->open == 0)
        {
            OpenService(button);
            return;
        }
        NotifyServiceWindow("NN_ShipTrader");
        CloseService(button);
        return;
    }
    case HOTSPOT_REPAIR:
    {
        // The repair tab. Open -- NN_Repair told and closed.
        if (button->open != 0)
        {
            NotifyServiceWindow("NN_Repair");
            CloseService(button);
            return;
        }
        // Repairs happen in the equipment room.
        NNMainButtonOnModalOpen();
        unsigned const equipmentLocation = MakeLocationID(CurrentBaseID(), "Equipment");
        std::list<NavBarButton>::iterator it;
        if (m_VirtualRoom.size() == 0 && equipmentLocation != 0)
        {
            // There already -> open; else its room button clicked
            // and the redirect armed.
            if (GetClientLocationCurrentRoom() == equipmentLocation)
            {
                OpenService(button);
                return;
            }
            for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
            {
                if (it->roomSwitch != 0 && it->type == equipmentLocation)
                {
                    OnButtonClicked(&*it);
                    m_RepairRedirect = 1;
                    break;
                }
            }
        }
        else
        {
            // In the "Equipment" virtual room -> open; else the room
            // button switching to it selected and the redirect armed.
            if (_stricmp(m_VirtualRoom.c_str(), "Equipment") == 0)
            {
                OpenService(button);
                return;
            }
            for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
            {
                if (it->roomSwitch == 0)
                    continue;
                char const* const switchObject = it->hotspot->m_RoomSwitch;
                if (switchObject != nullptr && strcmp(switchObject, "Equipment") == 0)
                {
                    SelectRoomButton(&*it);
                    m_RepairRedirect = 1;
                    break;
                }
            }
        }
        if (m_RepairRedirect != 0)
            return;
        // Else the room button that sets the "Equipment" virtual room,
        // after the layout delay.
        for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
        {
            if (it->roomSwitch == 0)
                continue;
            char const* const setRoom = it->hotspot->m_SetVirtualRoom;
            if (setRoom == nullptr || strcmp(setRoom, "Equipment") != 0)
                continue;

            m_LayoutDelay = LAYOUT_DELAY;
            OnButtonClicked(&*it);
            m_RepairRedirect = 1;
            return;
        }
        return;
    }
    default:
    {
        // 0xb and every type outside 2..0xc: a shown NN_Inventory is
        // closed (command 0x6b), then the room's controllers told.
        if (IsShownAndParented(Win3DFindByName("NN_Inventory")))
            HUDPostCommand(USER_INVENTORY_CLOSE, 0);
        room->NotifyControllers(-1, 3, (int)button->type);
        return;
    }
    }
}

void CNavBar::ActivateButton(NavBarButton* from, NavBarButton* to)
{
    // FUN_00441700.
    NNToolTipHideGlobal();
    m_Current = to;
    if (to->hotspot == nullptr)
    {
        OnButtonClicked(m_Current);
        return;
    }

    // From's state_transition naming To's state ("%d,") runs the
    // script named after that prefix (the prefix is assumed to lead the entry).
    char stateKey[8];
    sprintf(stateKey, "%d,", (int)to->hotspot->m_StateRead);
    int index = 0;
    for (index = 0; index < 4; ++index)
    {
        char const* const transition = from->hotspot->m_StateTransition[index];
        if (transition != nullptr && strstr(transition, stateKey) != nullptr)
        {
            StartScript(transition + strlen(stateKey), 0, 0);
            return;
        }
    }

    // Else To's behaviour moves the camera (jump table 0x00441a1c on
    // behaviour - 5); a track that does not start falls back to the button's action.
    CRoomRuntime* const room = CurrentRoomRuntime();
    int const behavior = to->hotspot->m_Behavior;
    switch (behavior)
    {
    case HOTSPOT_START_EQUIP_DEALER:
    {
        // The bar camera.
        NNMainButtonOnModalOpen();
        NotifyServiceWindows();
        RoomControlSetCameraMoveSkippable(room, 1);
        if (room->TrackCamera("Camera_Track_1", &CNavBar::ScriptDone, this, nullptr))
        {
            SetClientMouseCursorDrawFlag(0);
            ToggleDealerTabs(true);
            m_ReturnToDesk = 1;
            return;
        }
        ToggleDealerTabs(true);
        m_ReturnToDesk = 1;
        OnButtonClicked(m_Current);
        return;
    }
    case HOTSPOT_START_DEALER:
    case HOTSPOT_START_SHIP_DEALER:
    {
        // The wide camera (the trader's inside a virtual room, for behaviour 5).
        if (behavior != HOTSPOT_START_SHIP_DEALER)
            NNMainButtonOnModalOpen();
        char const* camera = "Camera_Wide";
        if (m_VirtualRoom.size() != 0 && to->hotspot->m_Behavior == HOTSPOT_START_DEALER)
            camera = "Camera_Trader_Wide";
        RoomControlSetCameraMoveSkippable(room, 1);
        if (!room->TrackCamera(camera, &CNavBar::ScriptDone, this, nullptr))
        {
            OnButtonClicked(m_Current);
            return;
        }
        SetClientMouseCursorDrawFlag(0);
        m_ReturnToDesk = 1;
        if (to->hotspot->m_Behavior != HOTSPOT_START_SHIP_DEALER)
            ToggleDealerTabs(true);
        return;
    }
    case HOTSPOT_FRONT_DESK:
    {
        // The desk camera of the virtual room; a shown dealer with a shown
        // inventory closes it (command 0x6b); NN_ShipTrader told; the room camera released.
        char const* camera = "Camera_0";
        if (m_VirtualRoom.size() != 0)
        {
            if (_stricmp(m_VirtualRoom.c_str(), "Trader") == 0)
                camera = "Camera_Trader_Desk";
            else if (_stricmp(m_VirtualRoom.c_str(), "Equipment") == 0)
                camera = "Camera_Equip_Desk";
            else if (_stricmp(m_VirtualRoom.c_str(), "ShipDealer") == 0)
                camera = "Camera_Ship_Desk";
        }
        if (IsShownAndParented(Win3DFindByName("NN_Dealer")) &&
            IsShownAndParented(Win3DFindByName("NN_Inventory")))
            HUDPostCommand(USER_INVENTORY_CLOSE, 0);
        NotifyServiceWindow("NN_ShipTrader");
        RoomControlSetCameraMoveSkippable(room, 1);
        room->ClearCameraMoving();
        if (!room->TrackCamera(camera, &CNavBar::ScriptDone, this, nullptr))
        {
            OnButtonClicked(m_Current);
            return;
        }
        SetClientMouseCursorDrawFlag(0);
        ToggleDealerTabs(false);
        m_ReturnToDesk = 0;
        return;
    }
    case HOTSPOT_MOVE_RIGHT:
    case HOTSPOT_MOVE_LEFT:
    {
        // The scripted camera track.
        RoomControlSetCameraMoveSkippable(room, 0);
        if (room->TrackScriptCamera(0, &CNavBar::ScriptDone, this, nullptr, 1))
            return;
        OnButtonClicked(m_Current);
        return;
    }
    default:
        OnButtonClicked(m_Current);
        return;
    }
}

void CNavBar::ToggleDealerTabs(bool showDesk)
{
    // FUN_00441a40. The last desk tab (type 6) and the last
    // dealer tab (5 / 7 / 8); both needed.
    NavBarButton* deskTab = nullptr;
    NavBarButton* dealerTab = nullptr;
    std::list<NavBarButton>::iterator it;
    for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
    {
        if (it->roomSwitch != 0)
            continue;
        if (it->type == HOTSPOT_FRONT_DESK)
            deskTab = &*it;
        else if (it->type == HOTSPOT_START_DEALER || it->type == HOTSPOT_START_SHIP_DEALER ||
                 it->type == HOTSPOT_START_EQUIP_DEALER)
            dealerTab = &*it;
    }
    if (deskTab == nullptr || dealerTab == nullptr)
        return;

    Vector offset = {0.0f, 0.0f, 0.0f};
    if (showDesk)
    {
        // An open dealer tab put back; the desk tab enabled and moved
        // to the dealer tab's place; the dealer tab disabled.
        if (dealerTab->open != 0)
        {
            dealerTab->open = 0;
            dealerTab->control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&dealerTab->position), 0);
        }
        deskTab->disabled = 0;
        deskTab->control->Enable();
        dealerTab->control->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);
        deskTab->control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);
        dealerTab->disabled = 1;
        dealerTab->control->Disable();
        return;
    }
    // The mirror image.
    dealerTab->disabled = 0;
    dealerTab->control->Enable();
    deskTab->control->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);
    dealerTab->control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);
    deskTab->disabled = 1;
    deskTab->control->Disable();
}

void CNavBar::StartScript(char const* name, unsigned char fade, unsigned char letterbox)
{
    // FUN_00441b90: one script at a time.
    if (m_ScriptRunning != 0)
        return;
    m_ScriptRunning = 1;
    GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(CurrentRoomRuntime(), 0);
    Csys frame;
    frame.SetIdentity();
    sequence->AddScript(name, 0, &frame, nullptr);
    sequence->m_BindMode = 0;
    sequence->m_Letterbox = letterbox != 0 ? 1 : 0;
    sequence->m_Fade = fade;
    sequence->m_ApplySpatial = 1;
    sequence->m_RestoreCamera = 0;
    sequence->m_Priority = 1;
    sequence->m_Callback = &CNavBar::ScriptDone;
    sequence->m_CallbackA = this;
    sequence->m_CallbackB = nullptr;
    sequence->Play();
    SetClientMouseCursorDrawFlag(0);
}

void __cdecl CNavBar::ScriptDone(void* bar, void* /*Unused*/, unsigned char /*bArg*/)
{
    // FUN_00441c40 (cdecl; only the first argument is read).
    CNavBar* const self = static_cast<CNavBar*>(bar);
    self->m_ScriptRunning = 0;
    SetClientMouseCursorDrawFlag(1);
    if (self->m_Current != nullptr)
        self->OnButtonClicked(self->m_Current);
}

bool CNavBar::CharacterClicked(CCharacterObject* character, int role)
{
    // FUN_00441c70. Not while a click is pending; a shown
    // NN_Dealer takes it.
    if (m_CharacterPending != 0)
        return false;
    if (IsShownAndParented(Win3DFindByName("NN_Dealer")))
        return true;

    // The dealer's room -- not when already in it; its room button.
    char const* roomName = nullptr;
    if (role == CHARACTER_ROLE_EQUIPMENT_DEALER)
        roomName = "Equipment";
    else if (role == CHARACTER_ROLE_TRADER)
        roomName = "Trader";
    else if (role == CHARACTER_ROLE_SHIP_DEALER)
        roomName = "ShipDealer";
    else
        return false;
    if (_stricmp(m_VirtualRoom.c_str(), roomName) == 0)
        return false;
    NavBarButton* found = nullptr;
    std::list<NavBarButton>::iterator it;
    for (it = m_Buttons.begin(); it != m_Buttons.end(); ++it)
    {
        if (it->roomSwitch == 0 || it->hotspot == nullptr)
            continue;
        char const* const switchObject = it->hotspot->m_RoomSwitch;
        if (switchObject != nullptr && strcmp(switchObject, roomName) == 0)
        {
            found = &*it;
            break;
        }
    }
    if (found == nullptr)
        return false;

    // The click held until the walk ends (Update), the room entered.
    m_CharacterPending = 1;
    m_PendingCharacter = character;
    if (found->hotspot != nullptr && found->hotspot->m_StateRead != 0)
    {
        if (m_Current == nullptr)
            m_Current = found;
        ActivateButton(m_Current, found);
        return true;
    }
    OnButtonClicked(found);
    return true;
}

void CNavBar::MakeScaledBackground(float scale, char const* mesh, Vector const* position)
{
    // FUN_00441ea0. The old background deleted first.
    if (m_ScaledBackground != nullptr)
    {
        CWin3D::DeleteTree(m_ScaledBackground);
        m_ScaledBackground = nullptr;
    }

    // "m_ScaledBackground" (arguments 0, {0,0,0}, 0,0,0,1,0,0,1,0,0,0,
    // {0,0,0}).
    Vector const halfExtents = {0.0f, 0.0f, 0.0f};
    Vector const zero338 = {0.0f, 0.0f, 0.0f};
    m_ScaledBackground = CreateStaticControl("ScaledBackground", mesh, position, nullptr,
                                           &halfExtents, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero338);

    // The instance's rotation reset to identity scaled by Scale (its
    // translation kept), SetInstanceMatrix, UpdateInstance. No null or -1 test.
    const InstanceIndex instance = m_ScaledBackground->m_MeshHolder.m_EngineInstance;
    Transform xform;
    MatrixSetIdentity(xform.rotation);
    const Transform* const currentTransform = DALib::g_Engine->GetInstanceTransform(instance);
    xform.translation = currentTransform->translation;
    if (g_NavBarMath == nullptr)
        g_NavBarMath = Acquire3DMathEngine();
    g_NavBarMath->Scale(xform.rotation, xform.rotation, scale);
    DALib::g_Engine->SetInstanceMatrix(instance, &xform);
    DALib::g_Engine->UpdateInstance(instance, 0, nullptr);
}

void NavBarEnsure()
{
    // FUN_00442060: found or created (FUN_0059db20("NavBar", "NavBar", 0, 0)), then slot 2 and
    // slot 45 (+0xb4, tail jump).
    CWin3D* found = Win3DFindByName("NavBar");
    if (found == nullptr)
    {
        found = WinFactoryCreate("NavBar", "NavBar", nullptr, nullptr);
        if (found == nullptr)
            return;
    }
    CWinControl* const control = found->AsWinControl();
    if (control == nullptr)
        return;
    static_cast<CNavBar*>(control)->OnLocationEntered();
}

void NavBarDeleteRoomControls()
{
    // FUN_004420a0: for 1..9 each "RoomControl%d", then "ButtonControl%d", window answering
    // slot 2 goes through its scalar deleting dtor (no slot 10 Destroy).
    char name[0x100];
    int index = 0;
    for (index = 1; index < 10; ++index)
    {
        sprintf(name, "RoomControl%d", index);
        CWin3D* found = Win3DFindByName(name);
        if (found != nullptr)
        {
            CWinControl* const control = found->AsWinControl();
            if (control != nullptr)
                delete control;
        }
        sprintf(name, "ButtonControl%d", index);
        found = Win3DFindByName(name);
        if (found != nullptr)
        {
            CWinControl* const control = found->AsWinControl();
            if (control != nullptr)
                delete control;
        }
    }
}

void NavBarDestroy()
{
    // FUN_00442130: the "NavBar" window (no slot 2 test) -- its background subtree, the room
    // controls (FUN_004420a0), slot 10 and the scalar deleting dtor.
    CWin3D* const found = Win3DFindByName("NavBar");
    if (found == nullptr)
        return;
    CNavBar* const bar = static_cast<CNavBar*>(found);
    if (bar->m_ScaledBackground != nullptr)
    {
        CWin3D::DeleteTree(bar->m_ScaledBackground);
        bar->m_ScaledBackground = nullptr;
    }
    NavBarDeleteRoomControls();
    bar->Destroy();
    delete bar;
}

void NavBarOpenDealer(int index)
{
    // FUN_004421a0.
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return;
    // FUN_0059da10("NN_Dealer"), the result unused.
    Win3DFindByName("NN_Dealer");
    bar->CButtonMover::Finish();
    bar->ToggleDealerTabs(true);
    bar->m_ReturnToDesk = 1;
    NNInventoryOpenShipDealer(index, nullptr, nullptr); // FUN_00477bf0
}

void NavBarOpenButton(unsigned type)
{
    // FUN_00442200: not during a repair redirect; a running slide finished first; the first
    // button (of either kind) of Type activated.
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return;
    if (bar->m_RepairRedirect != 0)
        return;
    if (bar->CButtonMover::IsActive())
        bar->CButtonMover::Finish();
    std::list<NavBarButton>::iterator it;
    for (it = bar->m_Buttons.begin(); it != bar->m_Buttons.end(); ++it)
    {
        if (it->type != type)
            continue;
        NavBarButton* const button = &*it;
        if (button->hotspot != nullptr && button->hotspot->m_StateRead != 0)
        {
            if (bar->m_Current == nullptr)
                bar->m_Current = button;
            bar->ActivateButton(bar->m_Current, button);
            return;
        }
        bar->OnButtonClicked(button);
        return;
    }
}

void NavBarCloseService(bool notify)
{
    // FUN_004424f0: the first open tab closed when it is a service (2 / 3 / 7 / 0xc; the
    // FUN_00440260 body inlined).
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return;
    if (notify)
        CNavBar::NotifyServiceWindows();
    std::list<NavBarButton>::iterator it;
    for (it = bar->m_Buttons.begin(); it != bar->m_Buttons.end(); ++it)
    {
        if (it->roomSwitch != 0 || it->open == 0)
            continue;
        if (IsServiceType(it->type))
            bar->CloseService(&*it);
        return;
    }
}

bool NavBarHasServiceWindow()
{
    // FUN_00442720.
    if (FindNavBar() == nullptr)
        return false;
    if (Win3DFindByName("NN_Repair") != nullptr)
        return true;
    if (Win3DFindByName("NN_ShipTrader") != nullptr)
        return true;
    if (Win3DFindByName("NN_News") != nullptr)
        return true;
    return Win3DFindByName("NN_MissionVendor") != nullptr;
}

bool NavBarIsAnimating()
{
    // FUN_00442790: the "NavBar" window's +0x32c / +0x34c active flags, no slot 2 test.
    CWin3D* const found = Win3DFindByName("NavBar");
    if (found == nullptr)
        return false;
    return static_cast<CNavBar*>(found)->IsAnimating();
}

void NavBarRefreshRepairTab(bool force)
{
    // FUN_004427e0.
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return;
    bar->RefreshRepairTab(force);
}

bool NavBarCharacterClicked(CCharacterObject* character, int role)
{
    // FUN_00442810.
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return false;
    return bar->CharacterClicked(character, role);
}

void NavBarShowDealerTab()
{
    // FUN_00442850.
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return;
    bar->ToggleDealerTabs(false);
}
