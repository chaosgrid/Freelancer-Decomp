// The room buttons CRoomRuntime builds from its RoomData hotspots: CRoomButton and its derived
// exit door, launch, news vendor and mission vendor buttons. CNavBar tells them a tab was
// pressed; the room update steps them every frame.
//
// Retail: freelancer.exe, Client\Gf\RoomControlHotspot.cpp.

#pragma once

// CRoomRuntime::BuildButtons builds the buttons from the RoomData hotspots and keeps them in
// m_Controllers. CNavBar tells them a tab was pressed (CRoomRuntime::NotifyControllers:
// Activate on every button whose location or behavior equals the tab's type); the room update
// steps them every frame (CRoomRuntime::UpdateButtons); the CRoomRuntime destructor deletes
// them (CRoomRuntime::DeleteButtons). CLaunchButton shares CExitDoorButton's functions; only
// its constructor differs.
//
// The RoomButtonInfo "behavior=" value (Common.dll RoomData::ReadHotspotBlock option table)
// picks the class in BuildButtons: HOTSPOT_EXIT_DOOR -> CExitDoorButton, HOTSPOT_NEWS_VENDOR
// -> CNewsVendorButton, HOTSPOT_MISSION_VENDOR -> CMissionVendorButton, HOTSPOT_LAUNCH ->
// CLaunchButton, HOTSPOT_START_DEALER / HOTSPOT_FRONT_DESK -> a plain CRoomButton, the six
// behaviors after them -> no button, anything else -> FDUMP "Unknown button behavior type".

class CRoomButton  // retail: RoomButton
{
public:
    // Location and behavior 0.
    CRoomButton();
    virtual ~CRoomButton();
    // Nothing.
    virtual void Activate();
    // Nothing.
    virtual void Update(float delta);

    // m_Location = inLocation, m_Behavior = inBehavior.
    void Set(unsigned inLocation, int inBehavior);

    unsigned GetLocation() const { return m_Location; }
    int GetBehavior() const { return m_Behavior; }

private:
    // MakeLocationID(the room's base, hotspot room_switch), 0 when the hotspot has no
    // room_switch.
    unsigned m_Location;
    // The hotspot's behavior value.
    int m_Behavior;

    CRoomButton(CRoomButton const&) = delete;
    CRoomButton& operator=(CRoomButton const&) = delete;
};

// CExitDoorButton::m_State: the fade to black.
enum ExitDoorState : int
{
    EXIT_DOOR_STATE_IDLE = 0,
    EXIT_DOOR_STATE_FADING = 1,
    EXIT_DOOR_STATE_FADED = 2,
};

// CExitDoorButton::m_Mode: what the door does once faded.
enum ExitDoorMode : int
{
    EXIT_DOOR_MODE_LOCATION = 0, // an exit door: the location changes
    EXIT_DOOR_MODE_LAUNCH = 1,   // CLaunchButton: the player ship's launch script
};

// An exit door: Activate fades to black and starts the location's audio; once the fade has run
// its duration Update snaps to black and changes location (EXIT_DOOR_MODE_LOCATION) or plays
// the player ship's launch script (EXIT_DOOR_MODE_LAUNCH, CLaunchButton).
class CExitDoorButton : public CRoomButton  // retail: ExitDoorButton
{
public:
    // m_State EXIT_DOOR_STATE_IDLE, m_Mode EXIT_DOOR_MODE_LOCATION.
    CExitDoorButton();
    ~CExitDoorButton() override;
    void Activate() override;
    void Update(float delta) override;

private:
    ExitDoorState m_State;

protected:
    ExitDoorMode m_Mode;

private:
    float m_Elapsed; // the fade time run so far (not written by the constructor)
};

class CLaunchButton : public CExitDoorButton  // retail: LaunchButton
{
public:
    // m_Mode EXIT_DOOR_MODE_LAUNCH.
    CLaunchButton();
};

// Opens NN_News (a fresh one each time); the destructor closes it.
class CNewsVendorButton : public CRoomButton  // retail: NewsVendorButton
{
public:
    CNewsVendorButton();
    ~CNewsVendorButton() override;
    void Activate() override;
};

// Opens NN_MissionVendor; the destructor closes it.
class CMissionVendorButton : public CRoomButton  // retail: MissionVendorButton
{
public:
    CMissionVendorButton();
    ~CMissionVendorButton() override;
    void Activate() override;
};
