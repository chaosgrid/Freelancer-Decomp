// NavBar: the base-side hotspot bar (room-switch buttons, service tabs, maneuver frame) and the
// slide / scale animation that opens the news, mission, repair and ship-trader windows. The
// class is declared in NavBar.h.
//
// Retail: freelancer.exe, Client\GF\NavBar.cpp.

#include "NavBar.h"

#include "Core/Player.h"
#include "NeuroNet/Economy/BaseMarket.h"
#include "Common/Graphics/FadeToBlack.h"
#include "GF.h"
#include "CharacterObject.h"
#include "ObjectShip.h"
#include "GameFlow/Thorn/Script.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/HUD_Maneuvers.h"
#include "Common/Hierarchy.h"
#include "Space/HUD/HUDTarget.h"
#include "Common/Mouse.h"
#include "Interface/UISounds.h"
#include "Interface/Controls/NNRolloverControl.h"
#include "LocationController.h"
#include "MirrorPropertyBucket.h"
#include "Interface/Controls/NNButtonControl.h"
#include "NeuroNet/Economy/NNInventory.h"
#include "NeuroNet/NNMessaging.h"
#include "NeuroNet/NNModal.h"
#include "NeuroNet/Economy/NNRepair.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "RoomControl.h"
#include "RoomControlHotspot.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"

#include "DALib/DALib.h"
#include "Common/Archetype.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <string.h>

CWinfactory<CNavBar> g_NavBarFactory("NavBar");

// Helpers local to this file.
namespace
{
    char const g_NavBarCpp[] = "E:\\FL\\Scratch\\Source\\Client\\GF\\NavBar.cpp";

    // MakeScaledBackground's lazily acquired 3DMathEngine.
    CI3DMathEngine* g_NavBarMath = nullptr;

    // The duration of every slide and scale, and the layout delay.
    float const ANIM_SECONDS = 0.3f;
    float const LAYOUT_DELAY = 0.25f;

    // Three float statics of this translation unit that nothing reads (the same trio as in the
    // repair and mission vendor windows).
    float g_NavBarStatic668824 = -0.6f;
    float g_NavBarStatic668820 = -0.6f;
    float g_NavBarStatic66881C = 0.6f;

    // The launch checks' voice messages, CreateID'd at load.
    unsigned const NAV_BAR_VOICE_NO_ENGINE = CreateID("must_have_mounted_engine_to_launch");
    unsigned const NAV_BAR_VOICE_NO_POWER =
        CreateID("must_have_mounted_power_plant_to_launch");
    unsigned const NAV_BAR_VOICE_NO_SCANNER = CreateID("must_have_mounted_scanner_to_launch");

    // Where an opened service tab slides to.
    Vector const NAV_BAR_REPAIR_TARGET = {0.0f, -0.35f, 0.0f};
    Vector const NAV_BAR_SHIP_TARGET = {0.0f, -0.35f, 0.0f};
    Vector const NAV_BAR_NEWS_TARGET = {0.0f, -0.4f, 0.0f};
    Vector const NAV_BAR_MISSION_TARGET = {0.0f, -0.4f, 0.0f};

    // The maneuver tab mesh for 1..3 service tabs.
    char const* const g_TabMeshes[3] = {"Interface\\Baseside\\CITY_maneuvertab1.cmp",
                                       "Interface\\Baseside\\CITY_maneuvertab2.cmp",
                                       "Interface\\Baseside\\CITY_maneuvertab3.cmp"};

    // The tabs' x offsets for 1..3 tabs; the single tab's offset is a zero nothing writes.
    float g_NavBarTabOffset1[1] = {0.0f};
    float const g_TabOffset2[2] = {-0.018f, 0.018f};
    float const g_TabOffset3[3] = {-0.037f, 0.0f, 0.037f};
    float const* const g_TabOffsets[3] = {g_NavBarTabOffset1, g_TabOffset2, g_TabOffset3};

    // The room buttons' x offsets for 2, 3, 4 and 5 buttons, one contiguous run as in the
    // original (row 2 at [0], row 3 at [2], row 4 at [5], row 5 at [9]). LayoutRoomButtons caps
    // its count at 5 but walks every room button, so a sixth..ninth button reads on past row 5;
    // in the original that is the row pointer table, whose four words are kept here as floats
    // with the same bits (a ninth button reads index 17).
    float const g_RowOffsetData[18] = {
        0.0325f, -0.0325f,                          // 2
        0.065f, 0.0f, -0.065f,                    // 3
        0.0975f, 0.0325f, -0.0325f,
        -0.0975f,                                                   // 4
        0.13f, 0.065f, 0.0f, -0.065f,
        -0.13f,                                                   // 5
        NNFloatBits(0x00668830), NNFloatBits(0x00610c1c), NNFloatBits(0x00610c24),
        NNFloatBits(0x00610c30)};                                                  // past row 5
    // Row 1: a zero nothing writes.
    float g_NavBarRowOffset1[1] = {0.0f};
    // Indexed by the room button count 1..5; [0] is never read, since a zero count walks no
    // button.
    float const* const g_RowOffsets[6] = {nullptr, g_NavBarRowOffset1, &g_RowOffsetData[0],
                                         &g_RowOffsetData[2], &g_RowOffsetData[5],
                                         &g_RowOffsetData[9]};

    // The maneuver frame mesh for 1..5 room buttons.
    char const* const g_BoxMeshes[5] = {"Interface\\HUD\\HUD_maneuverbox2.cmp",
                                       "Interface\\HUD\\HUD_maneuverbox3.cmp",
                                       "Interface\\HUD\\HUD_maneuverbox4.cmp",
                                       "Interface\\HUD\\HUD_maneuverbox5.cmp",
                                       "Interface\\HUD\\HUD_maneuverbox6.cmp"};

    // 0x13 {IDS name, tooltip ids} pairs, looked up by case-insensitive name.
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

    // The current room's runtime.
    CRoomRuntime* CurrentRoomRuntime()
    {
        return GetClientCurrentLocationRuntime();
    }

    // The id of the base the player is at.
    unsigned CurrentBaseID()
    {
        return GetClientCurrentLocationBaseData()->GetBaseID();
    }

    // Tells the named window it is closed from outside; NotifyServiceWindows and
    // OnButtonClicked use it.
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

    // A CWin3D shown and parented. False for null.
    bool IsShownAndParented(CWin3D const* window)
    {
        return window != nullptr && window->HasFlag(WIN3D_VISIBLE) && window->GetParent() != nullptr;
    }

    // The "NavBar" window as a CNavBar (the static wrappers' shared head).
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

    // The player's ship may launch: a copy of the equipment list walked for an equipped engine,
    // power plant and scanner; the first one missing is voiced and its rollover shown for 8
    // seconds, false. Caller: the launch tab.
    // Retail: 0x004422b0
    bool CheckLaunchEquipment()
    {
        bool engine = false;
        bool power = false;
        bool scanner = false;
        std::list<EquipDesc> const items = GetPlayerEquipDescList().GetItems();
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
            NNRolloverShowIDsGlobal(IDS_ERR_LAUNCH_NEEDS_ENGINE, 8.0f);
            return false;
        }
        if (!power)
        {
            NNVoiceEnqueue(NAV_BAR_VOICE_NO_POWER, 0);
            NNRolloverShowIDsGlobal(IDS_ERR_LAUNCH_NEEDS_POWER_PLANT, 8.0f);
            return false;
        }
        if (!scanner)
        {
            NNVoiceEnqueue(NAV_BAR_VOICE_NO_SCANNER, 0);
            NNRolloverShowIDsGlobal(IDS_ERR_LAUNCH_NEEDS_SCANNER, 8.0f);
            return false;
        }
        return true;
    }

    // The service types CloseBarService and OnButtonClicked close.
    bool IsServiceType(unsigned type)
    {
        return type == HOTSPOT_NEWS_VENDOR || type == HOTSPOT_MISSION_VENDOR ||
               type == HOTSPOT_START_SHIP_DEALER || type == HOTSPOT_REPAIR;
    }
} // namespace

// Retail: 0x0043fd00
NavBarButton::NavBarButton()
    : Disabled(0)
    , RoomSwitch(1)
    , Name()
    , IDsName(nullptr)
    , Control(nullptr)
    , Hotspot(nullptr)
    , Open(0)
    , Type(0)
{
    // Position is not written.
}

// Retail: 0x0043d6e0
CNavBar::CNavBar()
    : CWinControl()
    , CButtonMover()
    , CButtonScaler()
    , m_VirtualRoom()
    , Buttons()
    , m_INIValues()
    , m_RoomControlNames()
    , m_ButtonControlNames()
    , Current(nullptr)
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
    // m_DefaultMesh is left unwritten (Create sets it).
}

// Retail: 0x0043da70
CNavBar::~CNavBar()
{
    // The background subtree first.
    if (m_ScaledBackground != nullptr)
    {
        CWin3D::DeleteTree(m_ScaledBackground);
        m_ScaledBackground = nullptr;
    }
    // Every m_INIValues buffer freed, then the map emptied. The lists,
    // the string and the mover / scaler vectors follow in reverse declaration order, then
    // CWinControl's dtor.
    std::map<std::string, char*>::iterator it;
    for (it = m_INIValues.begin(); it != m_INIValues.end(); ++it)
        delete[] it->second;
    m_INIValues.clear();
}

// Retail: 0x0043dc40
bool CNavBar::Create(CWin3D* newParent, void* data)
{
    // "ManeuverFrame" at (0, 0.176, -0.5).
    Vector const halfExtents = {0.0f, 0.0f, 0.0f};
    Vector const zero338 = {0.0f, 0.0f, 0.0f};
    Vector const framePosition = {0.0f, 0.176f, -0.5f};
    m_ManeuverFrame = CreateStaticControl("ManeuverFrame", "Interface\\HUD\\HUD_maneuverbox6.cmp",
                                        &framePosition, nullptr, &halfExtents, 0, 0, 0, 1, 0, 0, 1,
                                        0, 0, 0, &zero338);
    // "ManeuverTab" at (0, 0.282, -1.0), hidden.
    Vector const tabPosition = {0.0f, 0.282f, -1.0f};
    m_ManeuverTab = CreateStaticControl("ManeuverTab", "Interface\\Baseside\\CITY_maneuvertab3.cmp",
                                      &tabPosition, nullptr, &halfExtents, 0, 0, 0, 1, 0, 0, 1, 0,
                                      0, 0, &zero338);
    m_ManeuverTab->Hide();

    // CWin3D::Create; on failure both children deleted
    // (their pointers are not cleared) and false.
    if (!CWin3D::Create(newParent, data))
    {
        if (m_ManeuverFrame != nullptr)
            CWin3D::DeleteTree(m_ManeuverFrame);
        if (m_ManeuverTab != nullptr)
            CWin3D::DeleteTree(m_ManeuverTab);
        return false;
    }

    // The layout ini through LoadINI.
    char path[0x100];
    GetFileSysPath(path, "interface\\baseside\\navbar.ini", nullptr);
    LoadINI(path);

    // The same file's [NavBar] values into m_INIValues.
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

// Retail: 0x0043dfe0
void CNavBar::OnLocationEntered()
{
    m_ReturnToDesk = 0;
    if (CurrentRoomRuntime() == nullptr)
        return;
    if (GetClientCurrentLocationBaseData() == nullptr)
        return;
    Rebuild();
    // CurrentRoomRuntime again, its result unused.
    CurrentRoomRuntime();
    // Current = the first button whose hotspot reads state 1.
    NavBarButton* found = nullptr;
    std::list<NavBarButton>::iterator it;
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        if (it->Hotspot != nullptr && it->Hotspot->StateRead == 1)
        {
            found = &*it;
            break;
        }
    }
    Current = found;
    Refresh();
}

// Retail: 0x0053e4a0
void CNavBar::Slot46(unsigned /*A*/)
{
}

// Retail: 0x0043e050
void CNavBar::Refresh()
{
    std::list<NavBarButton>::iterator it;
    if (m_VirtualRoom.size() == 0)
    {
        // A room button is lit when it is the current location.
        unsigned const location = GetClientLocationCurrentRoom();
        for (it = Buttons.begin(); it != Buttons.end(); ++it)
        {
            NavBarButton& button = *it;
            if (button.RoomSwitch != 0)
            {
                button.Control->SetProperty(WIN_PROP_LIT, button.Type == location ? 1 : 0, 0);
            }
            else if (button.Type == HOTSPOT_FRONT_DESK)
            {
                button.Disabled = 1;
                button.Control->Disable();
            }
            else if (button.Type == HOTSPOT_REPAIR)
            {
                bool const needsRepair = CNNRepair::PlayerNeedsRepair();
                button.Control->SetProperty(WIN_PROP_DISABLE, needsRepair ? 0 : 1, 0);
                button.Disabled = needsRepair ? 0 : 1;
            }
            else
            {
                button.Control->Enable();
            }
        }
    }
    else
    {
        // Inside a virtual room the room button whose hotspot's
        // room_switch strcmp-equals it is highlighted (the hotspot is not null-tested).
        for (it = Buttons.begin(); it != Buttons.end(); ++it)
        {
            NavBarButton& button = *it;
            if (button.RoomSwitch != 0)
            {
                char const* const switchObject = button.Hotspot->RoomSwitch;
                bool const here = switchObject != nullptr && strcmp(m_VirtualRoom.c_str(), switchObject) == 0;
                button.Control->SetProperty(WIN_PROP_LIT, here ? 1 : 0, 0);
            }
            else if (button.Type == HOTSPOT_FRONT_DESK)
            {
                button.Disabled = 1;
                button.Control->Disable();
            }
            else if (button.Type == HOTSPOT_REPAIR)
            {
                bool const needsRepair = CNNRepair::PlayerNeedsRepair();
                button.Control->SetProperty(WIN_PROP_DISABLE, needsRepair ? 0 : 1, 0);
                button.Disabled = needsRepair ? 0 : 1;
            }
            else
            {
                button.Control->Enable();
            }
        }
    }
    LayoutRoomButtons();
    LayoutTabs(true);
}

// Retail: 0x0043e210
void CNavBar::LayoutTabs(bool animate)
{
    // The selected room button (BUTTON_SELECTED). The first room button selected -> step -0.01 and stop; the selected one being the
    // last room button -> +0.01; otherwise 0 (reset at every room button). No selection ->
    // return.
    NavBarButton* selected = nullptr;
    NavBarButton* last = nullptr;
    float step = 0.0f;
    bool first = true;
    bool firstSelected = false;
    std::list<NavBarButton>::iterator it;
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        NavBarButton& button = *it;
        if (button.RoomSwitch == 0)
            continue;
        step = 0.0f;
        if ((static_cast<CNNButtonControl*>(button.Control)->GetButtonBits() & BUTTON_SELECTED) != 0)
        {
            selected = &button;
            if (first)
            {
                step = -0.01f;
                firstSelected = true;
                break;
            }
        }
        last = &button;
        first = false;
    }
    if (!firstSelected && last == selected)
        step = 0.01f;
    if (selected == nullptr)
        return;

    // Its offset.
    Vector base = {0.0f, 0.0f, 0.0f};
    selected->Control->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&base), 0);

    // The enabled service tabs; 1..3 of them, else return.
    int count = 0;
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        if (it->RoomSwitch == 0 && it->Disabled == 0)
            ++count;
    }
    if (count <= 0 || count >= 4)
        return;
    int const tabIndex = count - 1;
    if (tabIndex > 0)
        base.x = base.x + step;

    // The tab mesh and its offset (x, 0.295, -1.0).
    m_ManeuverTab->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(g_TabMeshes[tabIndex]), 0);
    Vector const tabPosition = {base.x, 0.295f, -1.0f};
    m_ManeuverTab->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&tabPosition), 0);

    float const* offset = g_TabOffsets[tabIndex];
    CButtonMover::Start(ANIM_SECONDS);
    m_LayoutDelay = LAYOUT_DELAY;

    // Every enabled tab laid out 0.065 below the selected button at
    // its x offset (slid there when animate, placed otherwise); the desk and dealer tabs
    // remembered, enabled or not.
    NavBarButton* deskTab = nullptr;
    NavBarButton* dealerTab = nullptr;
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        NavBarButton& button = *it;
        if (button.RoomSwitch != 0)
            continue;
        if (button.Disabled == 0)
        {
            Vector end;
            if (animate)
            {
                button.Control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&base), 0);
                end.x = *offset + base.x;
                end.y = base.y - 0.065f;
                end.z = base.z;
                ++offset;
                CButtonMover::AddButton(button.Control, &base, &end);
            }
            else
            {
                end.x = *offset + base.x;
                end.y = base.y - 0.065f;
                end.z = base.z;
                ++offset;
                button.Control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&end), 0);
            }
            button.Position = end;
        }
        if (button.Type == HOTSPOT_FRONT_DESK)
            deskTab = &button;
        if (button.Type == HOTSPOT_START_DEALER || button.Type == HOTSPOT_START_SHIP_DEALER ||
            button.Type == HOTSPOT_START_EQUIP_DEALER)
            dealerTab = &button;
    }

    // While sliding, the desk tab starts where the dealer tab sits.
    if (animate && deskTab != nullptr && dealerTab != nullptr)
        deskTab->Control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&dealerTab->Position), 0);
}

// Retail: 0x0043e4c0
void CNavBar::LayoutRoomButtons()
{
    // The room buttons, counted up to 5.
    int count = 0;
    std::list<NavBarButton>::iterator it;
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        if (it->RoomSwitch != 0)
            ++count;
    }
    if (count > 5)
        count = 5;

    // Each at (offset, 0.007, 0), walking every room button.
    float const* offset = g_RowOffsets[count];
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        if (it->RoomSwitch == 0)
            continue;
        Vector const position = {*offset, 0.007f, 0.0f};
        it->Control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&position), 0);
        ++offset;
    }

    // The frame mesh g_BoxMeshes[count - 1]. With no room button the original reads index -1,
    // row 5's offsets taken as a mesh name; kept as in the original.
    char const* const mesh =
        count > 0 ? g_BoxMeshes[count - 1] : reinterpret_cast<char const*>(&g_RowOffsetData[9]);
    m_ManeuverFrame->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(mesh), 0);
}

// Retail: 0x0043e570
void CNavBar::RefreshRepairTab(bool force)
{
    // The first repair tab disabled unless the ship is damaged and force is clear; a changed
    // state re-lays the tabs without sliding.
    std::list<NavBarButton>::iterator it;
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        NavBarButton& button = *it;
        if (button.RoomSwitch != 0 || button.Type != HOTSPOT_REPAIR)
            continue;
        bool const needsRepair = CNNRepair::PlayerNeedsRepair();
        unsigned char const disable = (needsRepair && !force) ? 0 : 1;
        button.Control->SetProperty(WIN_PROP_DISABLE, disable, 0);
        unsigned char const old = button.Disabled;
        button.Disabled = disable;
        if (old != disable)
            LayoutTabs(false);
        return;
    }
}

// Retail: 0x0043e600
void CNavBar::NotifyServiceWindows()
{
    NotifyServiceWindow("NN_Repair");
    NotifyServiceWindow("NN_ShipTrader");
    NotifyServiceWindow("NN_News");
    NotifyServiceWindow("NN_MissionVendor");
}

// Retail: 0x0043e6c0
void CNavBar::Draw()
{
    // CWinControl::Draw only while the cursor shows, no fade runs and the HUD does not block
    // picking.
    if (GetClientMouseCursorDrawFlag() == 0)
        return;
    if (m_FadingOut != 0 || m_FadingIn != 0)
        return;
    if (HUDIsMousePickBlocked())
        return;
    CWinControl::Draw();
}

// Retail: 0x0043e700
void CNavBar::Update()
{
    // The children first.
    CWin3D::Update();

    // Everything hidden unless the cursor shows, no fade runs and no
    // NeuroNet screen is up; the tab mesh also needs an enabled tab; disabled buttons re-greyed.
    bool const show = GetClientMouseCursorDrawFlag() != 0 && m_FadingOut == 0 &&
                       m_FadingIn == 0 && !g_NNScreenUp;
    uintptr_t const hide = show ? 0 : 1;
    m_ManeuverFrame->SetProperty(WIN_PROP_HIDE, hide, 0);
    int enabledTabs = 0;
    std::list<NavBarButton>::iterator it;
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        if (it->RoomSwitch == 0 && it->Disabled == 0)
            ++enabledTabs;
    }
    m_ManeuverTab->SetProperty(WIN_PROP_HIDE, (show && enabledTabs != 0) ? 0 : 1, 0);
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        it->Control->SetProperty(WIN_PROP_HIDE, hide, 0);
        if (it->Disabled != 0)
            it->Control->Disable();
    }

    // With the bar up, the return to the desk tab and the animations.
    if (GetClientMouseCursorDrawFlag() != 0 && m_FadingOut == 0 && m_FadingIn == 0 &&
        !g_NNScreenUp)
    {
        if (m_ReturnToDesk != 0)
        {
            // An open repair tab, or no animation running.
            bool repairOpen = false;
            for (it = Buttons.begin(); it != Buttons.end(); ++it)
            {
                if (it->RoomSwitch == 0 && it->Open != 0 && it->Type == HOTSPOT_REPAIR)
                    repairOpen = true;
            }
            if (repairOpen || !IsAnimating())
            {
                // No dealer window -> the desk tab (type 6) activated.
                if (Win3DFindByName("NN_Dealer") == nullptr &&
                    Win3DFindByName("NN_ShipTrader") == nullptr)
                {
                    m_ReturnToDesk = 0;
                    for (it = Buttons.begin(); it != Buttons.end(); ++it)
                    {
                        if (it->RoomSwitch == 0 && it->Type == HOTSPOT_FRONT_DESK)
                        {
                            ActivateButton(Current, &*it);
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
                SelectRoomButton(Current);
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
            for (it = Buttons.begin(); it != Buttons.end(); ++it)
            {
                if (it->RoomSwitch == 0 && it->Type == HOTSPOT_REPAIR)
                {
                    OpenService(&*it);
                    break;
                }
            }
        }
    }

    // A clicked character's walk finished -- the slide completed and
    // the character clicked (OnHotspotClick with a zeroed point). Without a character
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

    // A queued close runs once idle (CloseService's body inlined:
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
        MakeServiceBackground(button->Type, 1.0f);
        float const scale = ServiceScale(button->Type);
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

// Retail: 0x0043ee80
intptr_t CNavBar::SetProperty(int msg, uintptr_t a, uintptr_t /*B*/)
{
    // Every other msg is answered with 0 and not forwarded to CWinControl::SetProperty.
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
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        if (reinterpret_cast<uintptr_t>(it->Control) == a)
        {
            button = &*it;
            break;
        }
    }
    if (button == nullptr)
        return 0;

    // A dealer tab clicks its dealer character when the room has one.
    if (button->RoomSwitch == 0)
    {
        int role = CHARACTER_ROLE_NONE;
        if (button->Type == HOTSPOT_START_DEALER)
            role = CHARACTER_ROLE_TRADER;
        else if (button->Type == HOTSPOT_START_SHIP_DEALER)
            role = CHARACTER_ROLE_SHIP_DEALER;
        else if (button->Type == HOTSPOT_START_EQUIP_DEALER)
            role = CHARACTER_ROLE_EQUIPMENT_DEALER;
        if (role != CHARACTER_ROLE_NONE)
        {
            CCharacterObject* const character =
                CurrentRoomRuntime()->FindCharacterByRole(role);
            if (character != nullptr)
            {
                int const point[2] = {0, 0};
                character->OnHotspotClick(0, point);
                return 1;
            }
        }
    }

    // A stateful hotspot runs its transition, anything else its action.
    if (button->Hotspot != nullptr && button->Hotspot->StateRead != 0)
    {
        if (Current == nullptr)
            Current = button;
        ActivateButton(Current, button);
        return 1;
    }
    OnButtonClicked(button);
    return 1;
}

// Retail: 0x0043efd0
void CNavBar::SaveINI(FILE* file)
{
    fprintf(file, "[NavBar]\n");
    std::map<std::string, char*>::iterator it;
    for (it = m_INIValues.begin(); it != m_INIValues.end(); ++it)
        fprintf(file, "%s = %s\n", it->first.c_str(), it->second);
    fprintf(file, "\n");
}

// Retail: 0x0043f060
bool CNavBar::SetINIValue(char const* name, char const* value)
{
    // A missing key gets a new 0x80-byte buffer, then the key is looked up again and value
    // copied in unbounded.
    std::string const key(name);
    if (m_INIValues.find(key) == m_INIValues.end())
        m_INIValues.insert(std::map<std::string, char*>::value_type(key, new char[0x80]));
    strcpy(m_INIValues.find(key)->second, value);
    return true;
}

// Retail: 0x0043f2e0
void CNavBar::Rebuild()
{
    // The list emptied and the nine RoomControl /
    // ButtonControl child names queued.
    Buttons.clear();
    char controlName[0x100];
    int index = 0;
    for (index = 1; index < 10; ++index)
    {
        sprintf(controlName, "RoomControl%d", index);
        m_RoomControlNames.push_back(std::string(controlName));
        sprintf(controlName, "ButtonControl%d", index);
        m_ButtonControlNames.push_back(std::string(controlName));
    }

    // One button per hotspot of the current room.
    RoomData* const data = CurrentRoomRuntime()->GetRoom();
    size_t hotspotIndex = 0;
    for (hotspotIndex = 0; hotspotIndex < data->Hotspots.size(); ++hotspotIndex)
    {
        RoomButtonInfo const* const hotspot = data->Hotspots[hotspotIndex];

        // A hotspot of another virtual room is skipped, except the
        // Deck / Planetscape ones outside any virtual room.
        if (hotspot->VirtualRoom != nullptr && m_VirtualRoom.compare(hotspot->VirtualRoom) != 0)
        {
            if (_stricmp(hotspot->VirtualRoom, "Deck") != 0 &&
                _stricmp(hotspot->VirtualRoom, "Planetscape") != 0)
                continue;
            if (m_VirtualRoom.size() != 0)
                continue;
        }

        // A news hotspot only with news at this base.
        if (hotspot->Behavior == HOTSPOT_NEWS_VENDOR)
        {
            MirrorPropertyBucket<NewsBroadcastProperties>* const news =
                GetClientLocationBaseNews(CurrentRoomRuntime()->GetBaseID());
            int newsCount = 0;
            MetaNode<NewsBroadcastProperties>* node = nullptr;
            while (news->List.Traverse(node, true))
                ++newsCount;
            if (newsCount == 0)
                continue;
        }

        // A room button for a set_virtual_room or room_switch hotspot
        // (the latter selected when it names this room), else a tab of the hotspot's behaviour.
        NavBarButton* button = nullptr;
        if (hotspot->SetVirtualRoom != nullptr && hotspot->RoomSwitch != nullptr)
        {
            unsigned const location = MakeLocationID(CurrentBaseID(), hotspot->RoomSwitch);
            button = AddButton(location, 0, 1, hotspot->SetVirtualRoom, hotspot->Name);
        }
        else if (hotspot->RoomSwitch != nullptr)
        {
            int const thisRoom = strcmp(hotspot->RoomSwitch, data->Nickname) == 0 ? 1 : 0;
            unsigned const location = MakeLocationID(CurrentBaseID(), hotspot->RoomSwitch);
            button = AddButton(location, thisRoom, 1, hotspot->RoomSwitch, hotspot->Name);
        }
        else
        {
            button = AddButton((unsigned)hotspot->Behavior, 0, 0, hotspot->Name,
                               hotspot->Name);
        }
        if (button == nullptr)
            continue;

        button->Hotspot = hotspot;
        if (hotspot->RoomSwitch != nullptr && m_VirtualRoom.compare(hotspot->RoomSwitch) == 0)
            Current = button;
    }

    // The launch tab in the Cityscape / Deck / Planetscape rooms outside
    // any other virtual room, with a ship to launch.
    char const* const nickname = data->Nickname;
    if (strcmp(nickname, "Cityscape") == 0 || strcmp(nickname, "Deck") == 0 ||
        strcmp(nickname, "Planetscape") == 0)
    {
        if (m_VirtualRoom.size() == 0 || strcmp(m_VirtualRoom.c_str(), "Deck") == 0 ||
            strcmp(m_VirtualRoom.c_str(), "Planetscape") == 0)
        {
            if (GetPlayerShipArchetypeID() != 0)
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

// Retail: 0x0043f8e0
NavBarButton* CNavBar::AddButton(unsigned type, int /*Unused*/, unsigned char roomSwitch,
                                 char const* name, char const* idsName)
{
    // These names are always room buttons.
    if (strcmp(name, "Cityscape") == 0 || strcmp(name, "Deck") == 0 ||
        strcmp(name, "Planetscape") == 0 || strcmp(name, "IDS_HOTSPOT_DECK") == 0 ||
        strcmp(name, "IDS_HOTSPOT_PLANETSCAPE") == 0)
        roomSwitch = 1;

    // Room buttons take the next "ButtonControlN", tabs the next
    // "RoomControlN" (the queue's front, popped). The queue is assumed not empty, as in the
    // original.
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

    // A type of -1 becomes the location name of this base.
    if (type == 0xffffffff)
        type = MakeLocationID(CurrentBaseID(), name);

    // The child; none -> null.
    CWinControl* const control = FindChild(controlName.c_str());
    if (control == nullptr)
        return nullptr;

    // Pushed to the front.
    Buttons.push_front(NavBarButton());
    NavBarButton* const button = &Buttons.front();
    button->IDsName = idsName;
    button->Name = name;
    button->RoomSwitch = roomSwitch;
    button->Type = type;
    button->Control = control;

    // Its tooltip ids from g_HotspotIDs, FDUMP when unknown.
    int ids = 0;
    if (!g_HotspotIDs->Lookup(button->IDsName, &ids, 0x13))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown HotspotName = '%s'\n", g_NavBarCpp,
              0x530, button->IDsName);
    }

    // Shown, the tooltip (a ship dealer hotspot on an equipment dealer tab says
    // "equipment dealer"), the ids kept as the control's user data, tabs set spinning.
    button->Control->Show();
    button->Control->SetProperty(WIN_PROP_TOOL_TIP, (uintptr_t)ids, 0);
    if (ids == 0x196b && type == HOTSPOT_START_EQUIP_DEALER)
        button->Control->SetProperty(WIN_PROP_TOOL_TIP, 0x1968, 0);
    button->Control->SetUserData(ids);
    if (roomSwitch == 0)
        button->Control->SetProperty(BUTTON_PROP_SPIN, 1, 0);

    // Its mesh from m_INIValues; without an entry the default mesh, and
    // the path the control reports recorded under the hotspot name.
    std::map<std::string, char*>::iterator found = m_INIValues.find(button->Name);
    if (found != m_INIValues.end())
    {
        button->Control->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(found->second), 0);
    }
    else
    {
        button->Control->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(m_DefaultMesh), 0);
        char meshPath[0x100];
        button->Control->SetProperty(WIN_PROP_GET_MESH_PATH, reinterpret_cast<uintptr_t>(meshPath), 0x100);
        SetINIValue(button->Name.c_str(), meshPath);
    }
    return button;
}

// Retail: 0x0043fd30
void CNavBar::SelectRoomButton(NavBarButton* button)
{
    // The room already entered -> nothing (the
    // hotspot is not null-tested here).
    char const* const switchObject = button->Hotspot->RoomSwitch;
    if (switchObject != nullptr && strcmp(m_VirtualRoom.c_str(), switchObject) == 0)
        return;

    // The first call latches bit 0x10000 of the control's user data and fades out; the room
    // camera released, the cursor hidden and the service windows told.
    CWinControl* const control = button->Control;
    if ((control->GetUserData() & 0x10000) == 0)
    {
        control->SetUserData(control->GetUserData() | 0x10000);
        Current = button;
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
    control->SetUserData(control->GetUserData() & 0xffff);
    RoomButtonInfo const* const hotspot = button->Hotspot;
    if (hotspot != nullptr && hotspot->RoomSwitch != nullptr)
        m_VirtualRoom.assign(hotspot->RoomSwitch);
    else
        m_VirtualRoom.erase();
    Current = nullptr;
    Rebuild();
    Refresh();
}

// Retail: 0x0043ffa0
void CNavBar::CameraToDesk()
{
    // Current is not null-tested.
    NavBarButton* const button = Current;
    CRoomRuntime* const room = CurrentRoomRuntime();
    RoomButtonInfo const* const hotspot = button->Hotspot;
    bool defaultCamera = true;
    if (hotspot != nullptr && hotspot->RoomSwitch != nullptr)
    {
        char const* const switchObject = hotspot->RoomSwitch;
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

// Retail: 0x004400d0
void CNavBar::OpenService(NavBarButton* button)
{
    // While animating it is queued.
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
    switch (button->Type)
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
    button->Open = 1;
    button->Control->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&button->Position), 0);
    if (button->Type == HOTSPOT_REPAIR)
        m_ReturnToDesk = 1;
    CButtonMover::Start(ANIM_SECONDS);
    CButtonMover::AddButton(button->Control, &button->Position, target);
}

// Retail: 0x00440260
void CNavBar::CloseService(NavBarButton* button)
{
    // While animating it is queued.
    if (IsAnimating())
    {
        m_QueuedClose = button;
        return;
    }
    // The background at full size shrinks to the type's scale.
    m_ClosingButton = button;
    PlayOrRewindUISoundSlot(UI_SOUND_MOTION_SWISH);
    MakeServiceBackground(button->Type, 1.0f);
    float const scale = ServiceScale(button->Type);
    CButtonScaler::Start(ANIM_SECONDS);
    CButtonScaler::AddButton(m_ScaledBackground, 1.0f, scale);
}

// Retail: 0x00440410
float CNavBar::ServiceScale(unsigned type)
{
    switch (type)
    {
    case HOTSPOT_NEWS_VENDOR:
    case HOTSPOT_MISSION_VENDOR:
    case HOTSPOT_REPAIR:
        return 0.08f;
    case HOTSPOT_START_SHIP_DEALER:
        return 0.05f;
    default:
        return 1.0f;
    }
}

// Retail: 0x00440460
void CNavBar::MakeServiceBackground(unsigned type, float scale)
{
    // The type's background mesh and position; other types none.
    switch (type)
    {
    case HOTSPOT_REPAIR:
    {
        Vector const position = {0.0f, 0.0f, -1.1f};
        MakeScaledBackground(scale, "Interface\\NeuroNet\\Inventory\\repair_bakgrnd.cmp",
                             &position);
        return;
    }
    case HOTSPOT_START_SHIP_DEALER:
    {
        Vector const position = {0.0f, -0.086f, -1.288f};
        MakeScaledBackground(scale, "Interface\\NeuroNet\\Inventory\\INV_biginforcard_center.cmp",
                             &position);
        return;
    }
    case HOTSPOT_NEWS_VENDOR:
    case HOTSPOT_MISSION_VENDOR:
    {
        Vector const position = {0.0f, -0.1f, -1.498f};
        MakeScaledBackground(scale, "Interface\\NeuroNet\\NewsVendor\\NEWS_background.cmp",
                             &position);
        return;
    }
    default:
        return;
    }
}

// Retail: 0x00440560
void CNavBar::OnScaleFinished()
{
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
        switch (m_ClosingButton->Type)
        {
        case HOTSPOT_REPAIR:
            CButtonMover::Start(ANIM_SECONDS);
            CButtonMover::AddButton(m_ClosingButton->Control, &NAV_BAR_REPAIR_TARGET,
                                   &m_ClosingButton->Position);
            m_ClosingButton->Disabled = 0;
            m_ClosingButton->Control->Enable();
            m_ClosingButton->Open = 0;
            return;
        case HOTSPOT_START_SHIP_DEALER:
        case HOTSPOT_NEWS_VENDOR:
        case HOTSPOT_MISSION_VENDOR:
        {
            Vector const* const target = m_ClosingButton->Type == HOTSPOT_START_SHIP_DEALER
                                            ? &NAV_BAR_SHIP_TARGET
                                            : (m_ClosingButton->Type == HOTSPOT_NEWS_VENDOR ? &NAV_BAR_NEWS_TARGET
                                                                        : &NAV_BAR_MISSION_TARGET);
            CButtonMover::Start(ANIM_SECONDS);
            m_ClosingButton->Open = 0;
            CButtonMover::AddButton(m_ClosingButton->Control, target, &m_ClosingButton->Position);
            m_ClosingButton->Disabled = 0;
            m_ClosingButton->Control->Enable();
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
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        NavBarButton& button = *it;
        if (button.RoomSwitch != 0 || button.Open == 0)
            continue;
        switch (button.Type)
        {
        case HOTSPOT_NEWS_VENDOR:
        case HOTSPOT_MISSION_VENDOR:
        {
            // The room's controllers for the news / mission vendor.
            NNMainButtonOnModalOpen();
            CRoomRuntime* const room = CurrentRoomRuntime();
            if (room != nullptr)
                room->NotifyControllers(-1, 3, (int)button.Type);
            return;
        }
        case HOTSPOT_REPAIR:
        {
            // NN_Repair, placed at (0, 0, -1.1).
            CWin3D* const repair = WinFactoryCreate("NN_Repair", "NN_Repair", nullptr, nullptr);
            if (repair == nullptr)
                return;
            float const position[3] = {0.0f, 0.0f, -1.1f};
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
                GetPlayerVisitFlags(solar, &flags, 0, 0);
                flags |= 0x10;
                SetPlayerVisitFlags(solar, flags, true);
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

// Retail: 0x004408b0
void CNavBar::OnMoveFinished()
{
    // A closed tab is home --
    // the dealer tab swapped back for the ship dealer, the repair tab refreshed.
    if (m_ClosingButton != nullptr)
    {
        if (m_ClosingButton->Type == HOTSPOT_START_SHIP_DEALER)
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
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        NavBarButton& button = *it;
        if (button.RoomSwitch != 0 || button.Open == 0)
            continue;
        float const scale = ServiceScale(button.Type);
        MakeServiceBackground(button.Type, scale);
        CButtonScaler::Start(ANIM_SECONDS);
        CButtonScaler::AddButton(m_ScaledBackground, scale, 1.0f);
        button.Disabled = 1;
        button.Control->Disable();
        return;
    }
}

// Retail: 0x00440ac0
void CNavBar::OnButtonClicked(NavBarButton* button)
{
    m_RepairRedirect = 0;
    CRoomRuntime* const room = CurrentRoomRuntime();
    RoomButtonInfo const* const hotspot = button->Hotspot;

    // HOTSPOT_VIRTUAL_ROOM hotspots switch rooms.
    if (hotspot != nullptr && hotspot->Behavior == HOTSPOT_VIRTUAL_ROOM)
    {
        SelectRoomButton(button);
        return;
    }

    // The current location's own button leaves a virtual room.
    unsigned const type = button->Type;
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
    if (button->RoomSwitch != 0 && type != 0 && hotspot != nullptr)
    {
        m_VirtualRoom.erase();
        if (hotspot->SetVirtualRoom != nullptr)
        {
            m_VirtualRoom.assign(hotspot->SetVirtualRoom);
            m_VirtualRoomPending = 1;
            m_VirtualRoomLocation = GetClientLocationCurrentRoom();
        }
        room->NotifyControllers(-1, 3, (int)button->Type);
        NotifyServiceWindows();
        return;
    }

    switch (type)
    {
    case HOTSPOT_NEWS_VENDOR:
    case HOTSPOT_MISSION_VENDOR:
    {
        // News / missions: open -- the other open service closed
        // first; open already -- its window told and closed.
        if (button->Open == 0)
        {
            NotifyServiceWindows();
            std::list<NavBarButton>::iterator it;
            for (it = Buttons.begin(); it != Buttons.end(); ++it)
            {
                if (it->RoomSwitch == 0 && it->Open != 0)
                {
                    if (IsServiceType(it->Type))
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
        if (GetPlayerShipArchetypeID() == 0)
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
        DeleteRoomControls();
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
            GetPlayerVisitFlags(solar, &flags, 0, 0);
            flags |= type == HOTSPOT_START_DEALER ? 4 : 8;
            SetPlayerVisitFlags(solar, flags, true);
        }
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
        if (button->Open == 0)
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
        if (button->Open != 0)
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
            for (it = Buttons.begin(); it != Buttons.end(); ++it)
            {
                if (it->RoomSwitch != 0 && it->Type == equipmentLocation)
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
            for (it = Buttons.begin(); it != Buttons.end(); ++it)
            {
                if (it->RoomSwitch == 0)
                    continue;
                char const* const switchObject = it->Hotspot->RoomSwitch;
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
        for (it = Buttons.begin(); it != Buttons.end(); ++it)
        {
            if (it->RoomSwitch == 0)
                continue;
            char const* const setRoom = it->Hotspot->SetVirtualRoom;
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
        // HOTSPOT_VIRTUAL_ROOM and every other type: a shown NN_Inventory is closed, then the
        // room's controllers told.
        if (IsShownAndParented(Win3DFindByName("NN_Inventory")))
            HUDPostCommand(USER_INVENTORY_CLOSE, 0);
        room->NotifyControllers(-1, 3, (int)button->Type);
        return;
    }
    }
}

// Retail: 0x00441700
void CNavBar::ActivateButton(NavBarButton* from, NavBarButton* to)
{
    NNToolTipHideGlobal();
    Current = to;
    if (to->Hotspot == nullptr)
    {
        OnButtonClicked(Current);
        return;
    }

    // from's state_transition naming to's state ("%d,") runs the
    // script named after that prefix (the prefix is assumed to lead the entry).
    char stateKey[8];
    sprintf(stateKey, "%d,", (int)to->Hotspot->StateRead);
    int index = 0;
    for (index = 0; index < 4; ++index)
    {
        char const* const transition = from->Hotspot->StateTransition[index];
        if (transition != nullptr && strstr(transition, stateKey) != nullptr)
        {
            StartScript(transition + strlen(stateKey), 0, 0);
            return;
        }
    }

    // Else to's behaviour moves the camera; a track that does not start falls back to the
    // button's action.
    CRoomRuntime* const room = CurrentRoomRuntime();
    int const behavior = to->Hotspot->Behavior;
    switch (behavior)
    {
    case HOTSPOT_START_EQUIP_DEALER:
    {
        // The bar camera.
        NNMainButtonOnModalOpen();
        NotifyServiceWindows();
        room->SetCameraMoveSkippable(1);
        if (room->TrackCamera("Camera_Track_1", &CNavBar::ScriptDone, this, nullptr))
        {
            SetClientMouseCursorDrawFlag(0);
            ToggleDealerTabs(true);
            m_ReturnToDesk = 1;
            return;
        }
        ToggleDealerTabs(true);
        m_ReturnToDesk = 1;
        OnButtonClicked(Current);
        return;
    }
    case HOTSPOT_START_DEALER:
    case HOTSPOT_START_SHIP_DEALER:
    {
        // The wide camera (the trader's inside a virtual room, for HOTSPOT_START_DEALER).
        if (behavior != HOTSPOT_START_SHIP_DEALER)
            NNMainButtonOnModalOpen();
        char const* camera = "Camera_Wide";
        if (m_VirtualRoom.size() != 0 && to->Hotspot->Behavior == HOTSPOT_START_DEALER)
            camera = "Camera_Trader_Wide";
        room->SetCameraMoveSkippable(1);
        if (!room->TrackCamera(camera, &CNavBar::ScriptDone, this, nullptr))
        {
            OnButtonClicked(Current);
            return;
        }
        SetClientMouseCursorDrawFlag(0);
        m_ReturnToDesk = 1;
        if (to->Hotspot->Behavior != HOTSPOT_START_SHIP_DEALER)
            ToggleDealerTabs(true);
        return;
    }
    case HOTSPOT_FRONT_DESK:
    {
        // The desk camera of the virtual room; a shown dealer with a shown
        // inventory closes it; NN_ShipTrader told; the room camera released.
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
        room->SetCameraMoveSkippable(1);
        room->ClearCameraMoving();
        if (!room->TrackCamera(camera, &CNavBar::ScriptDone, this, nullptr))
        {
            OnButtonClicked(Current);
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
        room->SetCameraMoveSkippable(0);
        if (room->TrackScriptCamera(0, &CNavBar::ScriptDone, this, nullptr, 1))
            return;
        OnButtonClicked(Current);
        return;
    }
    default:
        OnButtonClicked(Current);
        return;
    }
}

// Retail: 0x00441a40
void CNavBar::ToggleDealerTabs(bool showDesk)
{
    // The last desk tab and the last dealer tab; both needed.
    NavBarButton* deskTab = nullptr;
    NavBarButton* dealerTab = nullptr;
    std::list<NavBarButton>::iterator it;
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        if (it->RoomSwitch != 0)
            continue;
        if (it->Type == HOTSPOT_FRONT_DESK)
            deskTab = &*it;
        else if (it->Type == HOTSPOT_START_DEALER || it->Type == HOTSPOT_START_SHIP_DEALER ||
                 it->Type == HOTSPOT_START_EQUIP_DEALER)
            dealerTab = &*it;
    }
    if (deskTab == nullptr || dealerTab == nullptr)
        return;

    Vector offset = {0.0f, 0.0f, 0.0f};
    if (showDesk)
    {
        // An open dealer tab put back; the desk tab enabled and moved
        // to the dealer tab's place; the dealer tab disabled.
        if (dealerTab->Open != 0)
        {
            dealerTab->Open = 0;
            dealerTab->Control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&dealerTab->Position), 0);
        }
        deskTab->Disabled = 0;
        deskTab->Control->Enable();
        dealerTab->Control->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);
        deskTab->Control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);
        dealerTab->Disabled = 1;
        dealerTab->Control->Disable();
        return;
    }
    // The mirror image.
    dealerTab->Disabled = 0;
    dealerTab->Control->Enable();
    deskTab->Control->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);
    dealerTab->Control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);
    deskTab->Disabled = 1;
    deskTab->Control->Disable();
}

// Retail: 0x00441b90
void CNavBar::StartScript(char const* name, unsigned char fade, unsigned char letterbox)
{
    // One script at a time.
    if (m_ScriptRunning != 0)
        return;
    m_ScriptRunning = 1;
    GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(CurrentRoomRuntime(), 0);
    Csys frame;
    frame.SetIdentity();
    sequence->AddScript(name, SCRIPT_ENTRY_PLAIN, &frame, nullptr);
    sequence->SetBindMode(0);
    sequence->SetLetterbox(letterbox != 0 ? 1 : 0);
    sequence->SetFade(fade);
    sequence->SetApplySpatial(1);
    sequence->SetRestoreCamera(0);
    sequence->SetPriority(1);
    sequence->SetCallback(&CNavBar::ScriptDone);
    sequence->SetCallbackContext(this);
    sequence->SetCallbackB(nullptr);
    sequence->Play();
    SetClientMouseCursorDrawFlag(0);
}

// Retail: 0x00441c40
void __cdecl CNavBar::ScriptDone(void* bar, void* /*Unused*/, unsigned char /*bArg*/)
{
    // Only the first argument is read.
    CNavBar* const self = static_cast<CNavBar*>(bar);
    self->m_ScriptRunning = 0;
    SetClientMouseCursorDrawFlag(1);
    if (self->Current != nullptr)
        self->OnButtonClicked(self->Current);
}

// Retail: 0x00441c70
bool CNavBar::CharacterClicked(CCharacterObject* character, int role)
{
    // Not while a click is pending; a shown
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
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        if (it->RoomSwitch == 0 || it->Hotspot == nullptr)
            continue;
        char const* const switchObject = it->Hotspot->RoomSwitch;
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
    if (found->Hotspot != nullptr && found->Hotspot->StateRead != 0)
    {
        if (Current == nullptr)
            Current = found;
        ActivateButton(Current, found);
        return true;
    }
    OnButtonClicked(found);
    return true;
}

// Retail: 0x00441ea0
void CNavBar::MakeScaledBackground(float scale, char const* mesh, Vector const* position)
{
    // The old background deleted first.
    if (m_ScaledBackground != nullptr)
    {
        CWin3D::DeleteTree(m_ScaledBackground);
        m_ScaledBackground = nullptr;
    }

    // The "ScaledBackground" control.
    Vector const halfExtents = {0.0f, 0.0f, 0.0f};
    Vector const zero338 = {0.0f, 0.0f, 0.0f};
    m_ScaledBackground = CreateStaticControl("ScaledBackground", mesh, position, nullptr,
                                           &halfExtents, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero338);

    // The instance's rotation reset to identity scaled by scale (its
    // translation kept), SetInstanceMatrix, UpdateInstance. No null or -1 test.
    const InstanceIndex instance = m_ScaledBackground->GetMeshHolder().EngineInstance;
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

// Retail: 0x00442060
void CNavBar::Ensure()
{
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

// Retail: 0x004420a0
void CNavBar::DeleteRoomControls()
{
    // For 1..9 each "RoomControl%d", then "ButtonControl%d", window that is a CWinControl is
    // deleted (no Destroy).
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

// Retail: 0x00442130
void CNavBar::DestroyBar()
{
    // The "NavBar" window (no AsWinControl test) -- its background subtree, the room
    // controls, Destroy and delete.
    CWin3D* const found = Win3DFindByName("NavBar");
    if (found == nullptr)
        return;
    CNavBar* const bar = static_cast<CNavBar*>(found);
    if (bar->GetScaledBackground() != nullptr)
    {
        CWin3D::DeleteTree(bar->GetScaledBackground());
        bar->SetScaledBackground(nullptr);
    }
    DeleteRoomControls();
    bar->Destroy();
    delete bar;
}

// Retail: 0x004421a0
void CNavBar::OpenDealer(int index)
{
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return;
    // The "NN_Dealer" lookup, its result unused.
    Win3DFindByName("NN_Dealer");
    bar->Finish();
    bar->ToggleDealerTabs(true);
    bar->SetReturnToDesk(1);
    NNInventoryOpenShipDealer(index, nullptr, nullptr);
}

// Retail: 0x00442200
void CNavBar::OpenButton(unsigned type)
{
    // Not during a repair redirect; a running slide finished first; the first button (of
    // either kind) of type activated.
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return;
    if (bar->GetRepairRedirect() != 0)
        return;
    if (bar->CButtonMover::IsActive())
        bar->Finish();
    std::list<NavBarButton>::iterator it;
    for (it = bar->Buttons.begin(); it != bar->Buttons.end(); ++it)
    {
        if (it->Type != type)
            continue;
        NavBarButton* const button = &*it;
        if (button->Hotspot != nullptr && button->Hotspot->StateRead != 0)
        {
            if (bar->Current == nullptr)
                bar->Current = button;
            bar->ActivateButton(bar->Current, button);
            return;
        }
        bar->OnButtonClicked(button);
        return;
    }
}

// Retail: 0x004424f0
void CNavBar::CloseBarService(bool notify)
{
    // The first open tab closed when it is a service tab.
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return;
    if (notify)
        NotifyServiceWindows();
    std::list<NavBarButton>::iterator it;
    for (it = bar->Buttons.begin(); it != bar->Buttons.end(); ++it)
    {
        if (it->RoomSwitch != 0 || it->Open == 0)
            continue;
        if (IsServiceType(it->Type))
            bar->CloseService(&*it);
        return;
    }
}

// Retail: 0x00442720
bool CNavBar::HasServiceWindow()
{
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

// Retail: 0x00442790
bool CNavBar::IsBarAnimating()
{
    // The "NavBar" window's mover and scaler active flags, no AsWinControl test.
    CWin3D* const found = Win3DFindByName("NavBar");
    if (found == nullptr)
        return false;
    return static_cast<CNavBar*>(found)->IsAnimating();
}

// Retail: 0x004427e0
void CNavBar::RefreshBarRepairTab(bool force)
{
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return;
    bar->RefreshRepairTab(force);
}

// Retail: 0x00442810
bool CNavBar::BarCharacterClicked(CCharacterObject* character, int role)
{
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return false;
    return bar->CharacterClicked(character, role);
}

// Retail: 0x00442850
void CNavBar::ShowDealerTab()
{
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return;
    bar->ToggleDealerTabs(false);
}
