// The room buttons RoomControl builds from its RoomData hotspots: RoomButton and its derived
// exit door, launch, news vendor and mission vendor buttons. NavBar tells them a tab was
// pressed; the room update steps them every frame.
//
// Retail: freelancer.exe, Client\Gf\RoomControlHotspot.cpp.

#pragma once

// The FDUMP path is at .rdata 0x005cc01c. RoomControl builds the buttons from its RoomData
// hotspots (FUN_0044ced0, BuildButtons) and keeps them at +0x1134 (count +0x1334). NavBar
// tells them a tab was pressed (FUN_0044d240: slot 1 on every button whose +0x04 or +0x08 equals
// the tab's type); the room update steps them every frame (FUN_0044d200: slot 2 with the frame
// delta); the RoomControl destructor deletes them (FUN_0044d1c0).
//
// RTTI (COL at vftable[-1]), every vftable three slots
//   0 scalar deleting dtor, 1 Activate (no arguments), 2 Update (float):
//   RoomButton          vftable 0x005cc084 (COL 0x005e8df8): LAB_0044d2e0, 0x00401e90, 0x0053e4a0
//   ExitDoorButton      vftable 0x005cc068 (COL 0x005e8d50) : RoomButton
//                       FUN_0044d1a0, FUN_0044d330, FUN_0044d380
//   LaunchButton        vftable 0x005cc058 (COL 0x005e8dcc) : ExitDoorButton -- the same three
//                       functions; only its constructor differs (+0x10 = 1)
//   NewsVendorButton    vftable 0x005cc094 (COL 0x005e8e40) : RoomButton
//                       FUN_0044d430, LAB_0044d4e0, 0x0053e4a0
//   MissionVendorButton vftable 0x005cc0a4 (COL 0x005e8e88) : RoomButton
//                       FUN_0044d560, LAB_0044d5e0, 0x0053e4a0
// 0x00401e90 and 0x0053e4a0 are ICF-folded empty bodies shared with IDPMsgHandler; here they
// are RoomButton's own empty Activate / Update.
//
// The RoomButtonInfo "behavior=" value (Common.dll RoomData::read_Hotspot_block option table)
// picks the class in FUN_0044ced0: 1 ExitDoor -> ExitDoorButton, 2 NewsVendor ->
// NewsVendorButton, 3 MissionVendor -> MissionVendorButton, 4 Launch -> LaunchButton,
// 5 StartDealer / 6 FrontDesk -> a plain RoomButton, 7..12 -> no button, anything else ->
// FDUMP "Unknown button behavior type".

class CRoomButton  // retail: RoomButton
{
public:
    // FUN_0044d2c0 -- vftable 0x005cc084, +0x04 = +0x08 = 0.
    CRoomButton();
    // FUN_0044d300 (the vftable put back; thunk 0x0044d190), scalar deleting LAB_0044d2e0.
    virtual ~CRoomButton();
    // Slot 1 -- 0x00401e90: nothing.
    virtual void Activate();
    // Slot 2 -- 0x0053e4a0: nothing.
    virtual void Update(float delta);

    // FUN_0044d310 -- +0x04 = InLocation, +0x08 = InBehavior.
    void Set(unsigned inLocation, int inBehavior);

    unsigned GetLocation() const { return m_Location; }
    int GetBehavior() const { return m_Behavior; }

private:
    // +0x04 -- MakeLocationID(RoomControl +0x34 base, hotspot room_switch) through FUN_0043a4f0,
    // 0 when the hotspot has no room_switch.
    unsigned m_Location;
    // +0x08 -- the hotspot's behavior value.
    int m_Behavior;

    CRoomButton(CRoomButton const&) = delete;
    CRoomButton& operator=(CRoomButton const&) = delete;
};

// operator_new(0x18). An exit door: Activate fades to black and starts the location's audio;
// once the fade has run its duration Update snaps to black and changes location (Mode 0) or
// plays the player ship's launch script (Mode 1, LaunchButton).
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

class CExitDoorButton : public CRoomButton  // retail: ExitDoorButton
{
public:
    // Inlined in FUN_0044ced0: FUN_0044d2c0, vftable 0x005cc068, +0x10 = +0x0c = 0.
    CExitDoorButton();
    // FUN_0044d1a0 -- ~RoomButton, then the conditional delete.
    ~CExitDoorButton() override;
    // FUN_0044d330.
    void Activate() override;
    // FUN_0044d380.
    void Update(float delta) override;

private:
    ExitDoorState m_State; // +0x0c

protected:
    ExitDoorMode m_Mode;   // +0x10

private:
    float m_Elapsed; // +0x14 the fade time run so far (not written by the ctor)
};

class CLaunchButton : public CExitDoorButton  // retail: LaunchButton
{
public:
    // Inlined in FUN_0044ced0: FUN_0044d2c0, +0x0c = 0, vftable 0x005cc058, +0x10 = 1.
    CLaunchButton();
};

// operator_new(0xc). Opens NN_News (a fresh one each time); the destructor closes it.
class CNewsVendorButton : public CRoomButton  // retail: NewsVendorButton
{
public:
    // FUN_0044d410 -- +0x04 = +0x08 = 0, vftable 0x005cc094.
    CNewsVendorButton();
    // FUN_0044d450 (scalar deleting FUN_0044d430).
    ~CNewsVendorButton() override;
    // LAB_0044d4e0.
    void Activate() override;
};

// operator_new(0xc). Opens NN_MissionVendor; the destructor closes it.
class CMissionVendorButton : public CRoomButton  // retail: MissionVendorButton
{
public:
    // FUN_0044d540 -- +0x04 = +0x08 = 0, vftable 0x005cc0a4.
    CMissionVendorButton();
    // FUN_0044d580 (scalar deleting FUN_0044d560).
    ~CMissionVendorButton() override;
    // LAB_0044d5e0.
    void Activate() override;
};
