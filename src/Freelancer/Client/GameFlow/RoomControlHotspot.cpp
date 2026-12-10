// The room buttons: CRoomButton and the exit, launch, news-vendor and mission-vendor buttons
// built from a room's hotspots, and CRoomRuntime::BuildButtons, which builds them. The classes
// are declared in RoomControlHotspot.h, BuildButtons in RoomControl.h.
//
// Retail: freelancer.exe, Client\Gf\RoomControlHotspot.cpp.

#include "RoomControlHotspot.h"

#include "Common/Graphics/FadeToBlack.h"
#include "ObjectShip.h"
#include "Common/Mouse.h"
#include "LocationController.h"
#include "NavBar.h"
#include "NeuroNet/Missions/NNMissionVendor.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "RoomControl.h"

#include "Common/FLIDMaker.h"
#include "DACOM/DACOM.h"

// Retail: 0x0044d2c0
CRoomButton::CRoomButton()
    : m_Location(0)
    , m_Behavior(0)
{
}

// Retail: 0x0044d300
CRoomButton::~CRoomButton()
{
}

// Retail: 0x00401e90
void CRoomButton::Activate()
{
}

// Retail: 0x0053e4a0
void CRoomButton::Update(float /*Delta*/)
{
}

// Retail: 0x0044d310
void CRoomButton::Set(unsigned inLocation, int inBehavior)
{
    m_Location = inLocation;
    m_Behavior = inBehavior;
}

// Constants local to this file.
namespace
{
    // The source path RoomControlHotspot.cpp hands FDUMP.
    char const g_RoomControlHotspotCpp[] =
        "E:\\FL\\Scratch\\Source\\Client\\Gf\\RoomControlHotspot.cpp";
} // namespace

// One room button per RoomData hotspot (the hotspot count re-read every pass) by the hotspot's
// behavior, appended to m_Controllers with its location (MakeLocationID(m_BaseID,
// room_switch), 0 without a room_switch) and behavior (CRoomButton::Set). No bound on the 0x80
// slots, as in the original. Caller: the room load (CRoomRuntime::Create).
// Retail: 0x0044ced0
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
            button = new CExitDoorButton();
            break;
        case HOTSPOT_NEWS_VENDOR:
            button = new CNewsVendorButton();
            break;
        case HOTSPOT_MISSION_VENDOR:
            button = new CMissionVendorButton();
            break;
        case HOTSPOT_LAUNCH:
            button = new CLaunchButton();
            break;
        case HOTSPOT_START_DEALER:
        case HOTSPOT_FRONT_DESK:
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
    // m_Elapsed is left alone (Activate zeroes it before Update reads it).
}

// Retail: 0x0044d1a0
CExitDoorButton::~CExitDoorButton()
{
    // Nothing of its own.
}

// Retail: 0x0044d330
void CExitDoorButton::Activate()
{
    if (m_State != EXIT_DOOR_STATE_IDLE)
        return;
    m_State = EXIT_DOOR_STATE_FADING;
    m_Elapsed = 0.0f;
    // The fade runs at the speed of its current duration; 1.0 is a double.
    SetFadeTarget(1.0f, (float)(1.0 / (double)GetFadeDuration()));
    SetClientMouseCursorDrawFlag(0);
    ApplyClientLocationAudio(GetLocation());
}

// Retail: 0x0044d380
void CExitDoorButton::Update(float delta)
{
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
        // Not null-tested, as in the original.
        GFObjectShip()->PlayLaunchScript();
    }
    m_State = EXIT_DOOR_STATE_IDLE;
}

CLaunchButton::CLaunchButton()
{
    m_Mode = EXIT_DOOR_MODE_LAUNCH;
}

// Retail: 0x0044d410
CNewsVendorButton::CNewsVendorButton()
{
}

// Retail: 0x0044d450
CNewsVendorButton::~CNewsVendorButton()
{
    CWin3D* const window = Win3DFindByName("NN_News");
    if (window != nullptr)
    {
        CNavBar::CloseBarService(false);
        CWin3D::DeleteTree(window);
    }
}

// Retail: 0x0044d4e0
void CNewsVendorButton::Activate()
{
    // The destructor's close.
    CWin3D* const window = Win3DFindByName("NN_News");
    if (window != nullptr)
    {
        CNavBar::CloseBarService(false);
        CWin3D::DeleteTree(window);
    }
    // The result is dropped.
    WinFactoryCreate("NN_News", "NN_News", nullptr, nullptr);
}

// Retail: 0x0044d540
CMissionVendorButton::CMissionVendorButton()
{
}

// Retail: 0x0044d580
CMissionVendorButton::~CMissionVendorButton()
{
    CWin3D* const window = Win3DFindByName("NN_MissionVendor");
    if (window != nullptr)
        static_cast<CNNMissionVendor*>(window)->CloseWindow();
}

// Retail: 0x0044d5e0
void CMissionVendorButton::Activate()
{
    // The result is dropped.
    WinFactoryCreate("NN_MissionVendor", "NN_MissionVendor", nullptr, nullptr);
    SetClientMouseCursorDrawFlag(1);
}
