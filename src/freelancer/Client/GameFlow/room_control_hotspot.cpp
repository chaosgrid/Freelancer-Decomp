// The room buttons: RoomButton and the exit, launch, news-vendor and mission-vendor buttons
// built from a room's hotspots. The classes are declared in room_control_hotspot.h.
//
// Retail: freelancer.exe, Client\Gf\RoomControlHotspot.cpp.

#include "GameFlow/room_control_hotspot.h"

#include "Common/Graphics/fade_to_black.h"      // SetFadeTarget / SetFadeImmediate / GetFadeDuration
#include "GameFlow/gf_object_ship.h"     // GFObjectShip (FUN_00446be0), PlayLaunchScript (FUN_00447cd0)
#include "Common/mouse.h"      // SetClientMouseCursorDrawFlag (FUN_0041dda0)
#include "GameFlow/location_controller.h" // ApplyClientLocationAudio / QueueClientLocationChange
#include "GameFlow/nav_bar.h"            // NavBarCloseService (FUN_004424f0)
#include "NeuroNet/Missions/nn_mission_vendor.h"  // CNNMissionVendor::CloseWindow (FUN_0048c720)
#include "Interface/win3d.h"              // Win3DFindByName (FUN_0059da10), CWin3D::DeleteTree (FUN_0043d2a0)
#include "Interface/win_factory.h"        // WinFactoryCreate (FUN_0059db20)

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

CExitDoorButton::CExitDoorButton()
    : m_State(0)
    , m_Mode(0)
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
    if (m_State != 0)
        return;
    m_State = 1;
    m_Elapsed = 0.0f;
    // The fade duration is DAT_0061650c; the 1.0 is the double at 0x005c89b8.
    SetFadeTarget(1.0f, (float)(1.0 / (double)GetFadeDuration()));
    SetClientMouseCursorDrawFlag(0);
    ApplyClientLocationAudio(m_Location);
}

void CExitDoorButton::Update(float delta)
{
    // FUN_0044d380.
    if (m_State == 0)
        return;
    if (m_State == 1)
    {
        // The compare is on the unrounded sum, not on the float just stored; below the
        // duration or NaN keeps fading.
        double const sum = (double)delta + (double)m_Elapsed;
        m_Elapsed = (float)sum;
        if (!(sum >= (double)GetFadeDuration()))
            return;
        m_State = 2;
        SetClientMouseCursorDrawFlag(1);
        SetFadeImmediate(1.0f);
        return;
    }
    if (m_State != 2)
        return;
    if (m_Mode == 0)
    {
        QueueClientLocationChange(m_Location, 0.0f, false);
        m_State = 0;
        return;
    }
    if (m_Mode == 1)
    {
        // Not null-tested, as retail.
        GFObjectShip()->PlayLaunchScript();
    }
    m_State = 0;
}

CLaunchButton::CLaunchButton()
{
    // Inlined in FUN_0044ced0.
    m_Mode = 1;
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
        NavBarCloseService(false);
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
        NavBarCloseService(false);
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
