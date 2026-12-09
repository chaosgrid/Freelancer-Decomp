// The room buttons: RoomButton and the exit, launch, news-vendor and mission-vendor buttons
// built from a room's hotspots, and CRoomRuntime::BuildButtons, which builds them. The classes
// are declared in RoomControlHotspot.h, BuildButtons in RoomControl.h.
//
// Retail: freelancer.exe, Client\Gf\RoomControlHotspot.cpp.

#include "RoomControlHotspot.h"

#include "Common/Graphics/FadeToBlack.h"      // SetFadeTarget / SetFadeImmediate / GetFadeDuration
#include "ObjectShip.h"     // GFObjectShip (FUN_00446be0), PlayLaunchScript (FUN_00447cd0)
#include "Common/Mouse.h"      // SetClientMouseCursorDrawFlag (FUN_0041dda0)
#include "LocationController.h" // ApplyClientLocationAudio / QueueClientLocationChange
#include "NavBar.h"            // CNavBar::CloseBarService (FUN_004424f0)
#include "NeuroNet/Missions/NNMissionVendor.h"  // CNNMissionVendor::CloseWindow (FUN_0048c720)
#include "Interface/Win3D.h"              // Win3DFindByName (FUN_0059da10), CWin3D::DeleteTree (FUN_0043d2a0)
#include "Interface/WinFactory.h"        // WinFactoryCreate (FUN_0059db20)
#include "RoomControl.h"        // CRoomRuntime::BuildButtons (FUN_0044ced0)

#include "Common/FLIDMaker.h"             // MakeLocationID
#include "DACOM/DACOM.h"                  // FDUMP

CRoomButton::CRoomButton()
    : m_Location(0)
    , m_Behavior(0)
{
    // FUN_0044d2c0.
}

CRoomButton::~CRoomButton()
{
    // FUN_0044d300.
}

void CRoomButton::Activate()
{
    // 0x00401e90.
}

void CRoomButton::Update(float /*Delta*/)
{
    // 0x0053e4a0.
}

void CRoomButton::Set(unsigned inLocation, int inBehavior)
{
    // FUN_0044d310.
    m_Location = inLocation;
    m_Behavior = inBehavior;
}

// Constants local to this file.
namespace
{
    // .rdata 0x005cc01c -- the source path RoomControlHotspot.cpp hands FDUMP.
    char const g_RoomControlHotspotCpp[] =
        "E:\\FL\\Scratch\\Source\\Client\\Gf\\RoomControlHotspot.cpp";
} // namespace

// FUN_0044ced0 (thiscall) -- one room button per RoomData hotspot (+0x40's vector at +0x194,
// its size re-read every pass) by the hotspot's behavior, appended at +0x1134 with its location
// (FUN_0043a4f0 = MakeLocationID(+0x34, room_switch), 0 without a room_switch) and behavior
// (FUN_0044d310). No bound on the 0x80 slots, as in retail. Caller: FUN_004496b0.
void CRoomRuntime::BuildButtons()
{
    Field_0x13a8 = 0;
    m_ControllerCount = 0;

    RoomData* const room = this->m_Room;
    size_t index = 0;
    for (index = 0; index < room->Hotspots.size(); ++index)
    {
        RoomButtonInfo const* const info = room->Hotspots[index];
        int const behavior = info->Behavior;
        // The next slot is cleared before the type test.
        m_Controllers[m_ControllerCount] = nullptr;

        CRoomButton* button = nullptr;
        switch (behavior)
        {
        case HOTSPOT_EXIT_DOOR:
            // operator_new(0x18), vftable 0x005cc068.
            button = new CExitDoorButton();
            break;
        case HOTSPOT_NEWS_VENDOR:
            // operator_new(0xc), FUN_0044d410.
            button = new CNewsVendorButton();
            break;
        case HOTSPOT_MISSION_VENDOR:
            // operator_new(0xc), FUN_0044d540.
            button = new CMissionVendorButton();
            break;
        case HOTSPOT_LAUNCH:
            // operator_new(0x18), vftable 0x005cc058.
            button = new CLaunchButton();
            break;
        case HOTSPOT_START_DEALER:
        case HOTSPOT_FRONT_DESK:
            // operator_new(0xc), FUN_0044d2c0.
            button = new CRoomButton();
            break;
        case HOTSPOT_START_SHIP_DEALER:
        case HOTSPOT_START_EQUIP_DEALER:
        case HOTSPOT_MOVE_RIGHT:
        case HOTSPOT_MOVE_LEFT:
        case HOTSPOT_VIRTUAL_ROOM:
        case HOTSPOT_REPAIR:
            // No button, the count unchanged.
            continue;
        default:
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Unknown button behavior type [%d]",
                  g_RoomControlHotspotCpp, 0x5b, behavior);
            continue;
        }
        m_Controllers[m_ControllerCount] = button;

        unsigned location = 0;
        if (info->RoomSwitch != nullptr)
            location = MakeLocationID(m_BaseID, info->RoomSwitch);
        m_Controllers[m_ControllerCount]->Set(location, behavior);
        ++m_ControllerCount;
    }
}

CExitDoorButton::CExitDoorButton()
    : m_State(EXIT_DOOR_STATE_IDLE)
    , m_Mode(EXIT_DOOR_MODE_LOCATION)
{
    // Inlined in FUN_0044ced0. +0x14 is left alone (Activate zeroes it before Update reads it).
}

CExitDoorButton::~CExitDoorButton()
{
    // FUN_0044d1a0 -- nothing of its own.
}

void CExitDoorButton::Activate()
{
    // FUN_0044d330.
    if (m_State != EXIT_DOOR_STATE_IDLE)
        return;
    m_State = EXIT_DOOR_STATE_FADING;
    m_Elapsed = 0.0f;
    // The fade duration is DAT_0061650c; the 1.0 is the double at 0x005c89b8.
    SetFadeTarget(1.0f, (float)(1.0 / (double)GetFadeDuration()));
    SetClientMouseCursorDrawFlag(0);
    ApplyClientLocationAudio(GetLocation());
}

void CExitDoorButton::Update(float delta)
{
    // FUN_0044d380.
    if (m_State == EXIT_DOOR_STATE_IDLE)
        return;
    if (m_State == EXIT_DOOR_STATE_FADING)
    {
        // The compare is on the unrounded sum, not on the float just stored; below the
        // duration or NaN keeps fading.
        double const sum = (double)delta + (double)m_Elapsed;
        m_Elapsed = (float)sum;
        if (!(sum >= (double)GetFadeDuration()))
            return;
        m_State = EXIT_DOOR_STATE_FADED;
        SetClientMouseCursorDrawFlag(1);
        SetFadeImmediate(1.0f);
        return;
    }
    if (m_State != EXIT_DOOR_STATE_FADED)
        return;
    if (m_Mode == EXIT_DOOR_MODE_LOCATION)
    {
        QueueClientLocationChange(GetLocation(), 0.0f, false);
        m_State = EXIT_DOOR_STATE_IDLE;
        return;
    }
    if (m_Mode == EXIT_DOOR_MODE_LAUNCH)
    {
        // Not null-tested, as retail.
        GFObjectShip()->PlayLaunchScript();
    }
    m_State = EXIT_DOOR_STATE_IDLE;
}

CLaunchButton::CLaunchButton()
{
    // Inlined in FUN_0044ced0.
    m_Mode = EXIT_DOOR_MODE_LAUNCH;
}

CNewsVendorButton::CNewsVendorButton()
{
    // FUN_0044d410.
}

CNewsVendorButton::~CNewsVendorButton()
{
    // FUN_0044d450.
    CWin3D* const window = Win3DFindByName("NN_News");
    if (window != nullptr)
    {
        CNavBar::CloseBarService(false);
        // FUN_0043d2a0's body inlined.
        CWin3D::DeleteTree(window);
    }
}

void CNewsVendorButton::Activate()
{
    // LAB_0044d4e0. The destructor's close, inlined.
    CWin3D* const window = Win3DFindByName("NN_News");
    if (window != nullptr)
    {
        CNavBar::CloseBarService(false);
        CWin3D::DeleteTree(window);
    }
    // The result is dropped.
    WinFactoryCreate("NN_News", "NN_News", nullptr, nullptr);
}

CMissionVendorButton::CMissionVendorButton()
{
    // FUN_0044d540.
}

CMissionVendorButton::~CMissionVendorButton()
{
    // FUN_0044d580.
    CWin3D* const window = Win3DFindByName("NN_MissionVendor");
    if (window != nullptr)
        static_cast<CNNMissionVendor*>(window)->CloseWindow();
}

void CMissionVendorButton::Activate()
{
    // LAB_0044d5e0. The result is dropped.
    WinFactoryCreate("NN_MissionVendor", "NN_MissionVendor", nullptr, nullptr);
    SetClientMouseCursorDrawFlag(1);
}
