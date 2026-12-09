// NavBar: the base-side hotspot bar. The room-switch buttons along the bottom, the service tabs
// above them (news, missions, repair, dealers, launch), the maneuver frame and tab meshes.
// RTTI .?AUNavBar@@ : WinControl, ButtonMover, ButtonScaler.
//
// Retail: freelancer.exe, Client\GF\NavBar.cpp.

#pragma once

// Factory WINFACTORY<NavBar> DAT_006687b4 "NavBar" (static init LAB_0043d6b0 -> FUN_004429a0,
// atexit LAB_0043d6d0 -> FUN_00579380). operator new 0x3f8, ctor FUN_0043d6e0, dtor
// FUN_0043da70, scalar deleting dtor FUN_0043d960.
//
// vftable 0x005cb584 (47 slots) -- WinControl's 0x005e5e44 with: 0 FUN_0043d960, 9 Create
// LAB_0043dc40, 11 Update LAB_0043e700, 13 Draw FUN_0043e6c0, 29 LAB_0043efd0 (FILE* save),
// 42 SetProperty LAB_0043ee80, and two new slots: 45 LAB_0043dfe0 (OnLocationEntered) and
// 46 FUN_0053e4a0 (RET 4). IDataViewOwner +0x7c keeps WinControl's 0x005cb574 face.
// ButtonMover +0x32c (0x005cb55c: 0 LAB_004408b0, 1 LAB_0043d8a0) and ButtonScaler +0x34c
// (0x005cb568: 0 LAB_00440560, 1 LAB_0043d8a0).
//
// Retail layout (the ButtonMover / ButtonScaler bases hold std::vectors in the port, so the
// member offsets below are retail's, not this class's):
//   +0x36c std::string m_VirtualRoom        +0x3c8 m_VirtualRoomLocation
//   +0x37c std::list<NavBarButton>       +0x3cc m_ScriptRunning
//   +0x388 std::map<std::string, char*>   +0x3d0 m_LayoutDelay
//   +0x39c m_DefaultMesh                    +0x3d4 m_RepairRedirect   +0x3d5 m_ReturnToDesk
//   +0x3a0 / +0x3ac std::list<std::string> +0x3d8 m_ManeuverFrame   +0x3dc m_ManeuverTab
//   +0x3b8 Current                        +0x3e0 m_PendingCharacter  +0x3e4 m_CharacterPending
//   +0x3bc m_FadingOut  +0x3c0 m_FadeTimer   +0x3e8 m_ScaledBackground  +0x3ec m_ClosingButton
//   +0x3c4 m_FadingIn   +0x3c5 m_VirtualRoomPending  +0x3f0 m_QueuedClose  +0x3f4 m_QueuedOpen

#include "Interface/Controls/ButtonMover.h"
#include "Interface/WinControl.h"

#include <list>
#include <map>
#include <stdio.h>
#include <string>

struct RoomButtonInfo;
struct CCharacterObject;

// Retail 0x34-byte list element (ctor FUN_0043fd00).
struct NavBarButton
{
    // Everything 0 except bRoomSwitch = 1; Position is left unwritten.
    NavBarButton();

    unsigned char Disabled;         // +0x00 ctor 0
    unsigned char RoomSwitch;       // +0x01 ctor 1: a room button ("ButtonControlN"), else a
                                     // service tab ("RoomControlN")
    std::string Name;                // +0x04 hotspot name, the m_INIValues key
    char const* IDsName;             // +0x14 the IDS_HOTSPOT_* name looked up in DAT_00610c80
    CWinControl* Control;             // +0x18 the RoomControlN / ButtonControlN child
    RoomButtonInfo const* Hotspot;   // +0x1c the RoomData hotspot, null for the launch tab
    unsigned char Open;             // +0x20 its service window is open (slid out)
    Vector Position;               // +0x24 the laid-out offset (FUN_0043e210)
    unsigned Type;                   // +0x30 a location id (room buttons) or hotspot behaviour
};

class CNavBar : public CWinControl, public CButtonMover, public CButtonScaler  // retail: NavBar
{
public:
    // FUN_0043d6e0
    CNavBar();
    ~CNavBar() override;

    // --- Win3D / WinControl overrides ---
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 LAB_0043e700
    void Update() override;
    // slot 13 FUN_0043e6c0
    void Draw() override;
    // The [NavBar] section of m_INIValues written to File.
    void SaveINI(FILE* file) override;
    // Only Msg 0x26 (a button clicked, A = the control).
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // --- new slots ---
    // slot 45 (+0xb4) LAB_0043dfe0 -- rebuild the buttons for the room just entered.
    virtual void OnLocationEntered();
    // slot 46 (+0xb8) FUN_0053e4a0 -- empty.
    virtual void Slot46(unsigned a);

    // --- ButtonMover / ButtonScaler ---
    // LAB_004408b0 (this = the +0x32c face)
    void OnMoveFinished() override;
    // LAB_00440560 (this = the +0x34c face)
    void OnScaleFinished() override;

    // FUN_0043e050 -- per button enabled state and room highlight, then FUN_0043e4c0 and
    // FUN_0043e210(1).
    void Refresh();
    // Lay the service tabs out above the selected room button.
    void LayoutTabs(bool animate);
    // Lay the room buttons out and pick the maneuver frame mesh.
    void LayoutRoomButtons();
    // FUN_0043e570 (RET 4) -- the repair tab enabled only while the ship needs repair
    // (FUN_004b4510) and bForce (force disabled) is clear.
    void RefreshRepairTab(bool force);
    // SetProperty(0x4e) on NN_Repair, NN_ShipTrader, NN_News, NN_MissionVendor.
    static void NotifyServiceWindows();
    // FUN_0043f060 (RET 8) -- m_INIValues[Name] (a new 0x80-byte buffer on first use) = Value.
    bool SetINIValue(char const* name, char const* value);
    // Rebuild the button list from the current room's hotspots.
    void Rebuild();
    // Push a button onto the list, bound to the next free
    // RoomControl / ButtonControl child; null when no such child exists.
    NavBarButton* AddButton(unsigned type, int unused, unsigned char roomSwitch,
                             char const* name, char const* idsName);
    // Fade out to Button's room, or (second call) enter it.
    void SelectRoomButton(NavBarButton* button);
    // The desk camera of Current's room, then fade back in.
    void CameraToDesk();
    // Slide a service tab out (queued while animating).
    void OpenService(NavBarButton* button);
    // Shrink the service background (queued while animating).
    void CloseService(NavBarButton* button);
    // FUN_00440410 (thiscall, RET 4; this not read) -- the background scale of a service type.
    static float ServiceScale(unsigned type);
    // FUN_00440460 (RET 8) -- the service type's background at Scale (FUN_00441ea0).
    void MakeServiceBackground(unsigned type, float scale);
    // A button's action.
    void OnButtonClicked(NavBarButton* button);
    // The state transition script From -> To, or To's camera move.
    void ActivateButton(NavBarButton* from, NavBarButton* to);
    // Swap which of the desk (type 6) / dealer (5, 7, 8) tabs is shown.
    void ToggleDealerTabs(bool showDesk);
    // Play Name as a Gf script sequence (ScriptDone at its stop).
    void StartScript(char const* name, unsigned char fade, unsigned char letterbox);
    // The stop callback of StartScript and of the camera tracks.
    static void __cdecl ScriptDone(void* bar, void* unused, unsigned char arg);
    // A room character was clicked; true when the bar took the click.
    bool CharacterClicked(CCharacterObject* character, int role);
    // Replace the "m_ScaledBackground" child and scale its instance.
    void MakeScaledBackground(float scale, char const* mesh, Vector const* position);

    // --- cdecl entry points that find the "NavBar" window ---
    // FUN_00442060 -- the "NavBar" window, created when missing, told the room was entered (slot
    // 45). Caller: the room load FUN_00439d80.
    static void Ensure();
    // Every "RoomControl1..9" / "ButtonControl1..9" window deleted (no Destroy).
    static void DeleteRoomControls();
    // The "NavBar" window's background, the room controls and the bar itself
    // destroyed. Callers: the LocationController and IntroFocus::Init.
    static void DestroyBar();
    // FUN_004421a0 -- the bar hands over to the dealer (FUN_00477bf0(Index, 0, 0)).
    static void OpenDealer(int index);
    // The first button of Type activated (unless a repair redirect runs).
    static void OpenButton(unsigned type);
    // FUN_004424f0 -- the open service tab closed (FUN_0043e600 first when bNotify).
    static void CloseBarService(bool notify);
    // A NavBar and one of the four service windows exist.
    static bool HasServiceWindow();
    // The NavBar's mover or scaler runs (no slot 2 test).
    static bool IsBarAnimating();
    // FUN_004427e0 -- FUN_0043e570(bForce) on the bar.
    static void RefreshBarRepairTab(bool force);
    // FUN_00442810 -- FUN_00441c70 on the bar; false without one.
    static bool BarCharacterClicked(CCharacterObject* character, int role);
    // FUN_00442850 -- FUN_00441a40(0) on the bar.
    static void ShowDealerTab();

    bool IsAnimating() const { return CButtonMover::IsActive() || CButtonScaler::IsActive(); }

    unsigned char GetRepairRedirect() const { return m_RepairRedirect; }
    void SetReturnToDesk(unsigned char value) { m_ReturnToDesk = value; }
    CWinControl* GetScaledBackground() const { return m_ScaledBackground; }
    void SetScaledBackground(CWinControl* value) { m_ScaledBackground = value; }

private:
    std::string m_VirtualRoom;
public:
    std::list<NavBarButton> Buttons;
private:
    std::map<std::string, char*> m_INIValues; // +0x388 values: operator new(0x80)
    char const* m_DefaultMesh;                // +0x39c set by Create, not by the ctor
    std::list<std::string> m_RoomControlNames;
    std::list<std::string> m_ButtonControlNames;
public:
    NavBarButton* Current;
private:
    unsigned char m_FadingOut;
    float m_FadeTimer;
    unsigned char m_FadingIn;
    unsigned char m_VirtualRoomPending;
    unsigned m_VirtualRoomLocation;
    unsigned char m_ScriptRunning;
    float m_LayoutDelay;
    unsigned char m_RepairRedirect;
    unsigned char m_ReturnToDesk;
    CWinControl* m_ManeuverFrame;
    CWinControl* m_ManeuverTab;
    CCharacterObject* m_PendingCharacter;
    unsigned char m_CharacterPending;
    CWinControl* m_ScaledBackground;
    NavBarButton* m_ClosingButton;
    NavBarButton* m_QueuedClose;
    NavBarButton* m_QueuedOpen;

    CNavBar(CNavBar const&) = delete;
    CNavBar& operator=(CNavBar const&) = delete;
};
