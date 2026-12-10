// CSpaceApp: the in-flight client state, one global object (handed out by GetSpaceState) with
// a constructor and a destructor. Also declares the accessor of the state and the pending land
// / jump / dock-entry requests the space frame consumes.
//
// Retail: freelancer.exe, Client\space\space.cpp, class SpaceApp.

#pragma once

// The eight cameras; SwitchCameraMode picks among them, InstallCamera installs one into
// m_ActiveCamera.

#include "Core/IEnvironment.h"
#include "Interface/EventHandler.h"
#include "Space/Cameras/FirstPersonCamera.h"
#include "Space/Cameras/ThirdPersonCamera.h"
#include "Space/Cameras/TurretCamera.h"
#include "Space/Cameras/RearViewCamera.h"
#include "Space/Cameras/DeathCamera.h"
#include "Space/Cameras/ScriptCamera.h"
#include "Space/Cameras/StaticCamera.h"
#include "Space/Cameras/DockingCamera.h"

#include <stddef.h>

struct CSpaceApp : public IEnvironment, public CEventHandler  // retail: SpaceApp
{
    CSpaceApp();
    ~CSpaceApp();

    bool OnKeyMessage(unsigned a, unsigned message, unsigned b, unsigned c) override;
    bool Slot01(unsigned a, unsigned b, unsigned c) override;
    bool OnMouseMove(unsigned a, unsigned b, unsigned long packed) override;
    bool OnMouseButton(unsigned a, unsigned message, unsigned b, unsigned long packed) override;
    bool Slot04(unsigned a, unsigned b, unsigned c) override;
    void Slot05() override;
    void Slot06(unsigned a) override;
    int GetEnvironmentType() override;
    void PreInit() override;
    void Shutdown() override;
    void Slot10() override;
    void Resize(int width, int height) override;
    bool Init(int param) override;
    void Destroy() override;
    int Update(float deltaSeconds) override;

    // CEventHandler: the command ids Init registers.
    bool OnEvent(unsigned msgID) override;

    // The in-flight camera controller. These work on the static instance g_SpaceApp.

    // The in-flight init opens the cockpit ini once and runs all four cockpit camera
    // loaders over it, in the order m_FirstPerson, m_ThirdPerson, m_Turret, m_RearView. Returns
    // false when any of them complained (a missing file, or an aspect that is not 4:3).
    static bool LoadCockpitCameras(const char* cockpitINIPath);

    // modeName is one of "player", "first_person", "third_person", "turret", "rearview",
    // "death", "script", "static", "docking"; anything else selects nothing and returns null,
    // as in the original. Returns the selected camera.
    static CGameCamera* SwitchCameraMode(const char* modeName, IObjRW* attachTarget);

    // The camera SwitchCameraMode last selected, or null before the first successful switch.
    static CGameCamera* GetActiveCamera();

    // The camera for one of SwitchCameraMode's names (a SpaceCameraMode), null for any other
    // value.
    static CGameCamera* CameraForSlot(int slot);

    // Raises the active camera's cut, when there is an active camera -- the same flag a hard cut
    // raises (InstallCamera). Callers: the jump-in, the asteroid and nebula detail options.
    static void RaiseActiveCameraCut();

    // m_CameraReady, the "controller exists" byte SpaceSendCommand tests first. Set by the space
    // init, cleared by the space teardown.
    static bool IsCameraControllerReady();

    // m_InitInProgress, raised at the head of the space init and dropped on each of its exits.
    // The HUD draws test it first and skip the frame while the space init is running.
    static bool IsInitInProgress();

    // Whether the sound listener is the docking camera. Caller: the Ship's land request.
    static bool IsDockingCameraCurrent();

    // The guarded front door to SwitchCameraMode, and what the cameras themselves call when they
    // want to hand the view back. The guard is m_CameraReady (raised by the space init, dropped
    // by the teardown).
    static void RequestCameraMode(const char* modeName);

    // The ship's docking code hands the docking camera its fixed transform (orientation then
    // position), raises its view-dirty byte and, when the controller exists, switches to
    // "docking". Callers are in the Ship.
    static void SetDockingCameraTransform(const Transform* csys);

    // Arms the docking fade countdown on the docking camera; FDUMPs an ERROR when that camera is
    // not the active one, then arms it regardless. Caller: the Ship's docking code.
    static void BeginDockingCameraSequence(float seconds);

    // Points the script camera at object under scriptName from transform (null keeps the stored
    // one), switches to "script" when the controller exists, and raises the latch below. Caller:
    // the IClient REQUESTSPACESCRIPT handler.
    static void SetupScriptCamera(IObjRW* object, const Transform* transform, const char* scriptName);

    // m_ScriptCameraLatch: set to 1 by SetupScriptCamera, cleared by the space frame, the
    // teardown and the ctor. Reader: CommChannel::TickVoice.
    static bool GetScriptCameraLatch();

    // Deactivates the outgoing camera and drops the sound listener; for a new camera, attaches it
    // to the player, activates it with the window's client rect or the surface size, takes the
    // fog colour at its position as its clear colour and clears; makes it active and the sound
    // listener; raises its cut when the view jumps. Passing null deactivates. force reinstalls
    // even when the camera is already the active one.
    static void InstallCamera(CGameCamera* newCam, bool force);

    // The camera block of the space teardown: the first-person camera releases its cockpit
    // mesh; the calls on the other three cockpit cameras do nothing.
    static void ReleaseCameraParts();

    // The player's ship was destroyed -- arm the death camera from the listener camera's
    // transform and switch to it. Caller: the IClient DESTROYOBJECT handler.
    static void ArmDeathCamera();

    // The static camera's Csys and view-dirty byte, then "static" when the
    // controller is up. Caller: IClient SET_CAMERA.
    static void SetStaticCameraTransform(const Transform* csys);

private:
    struct LayoutCheck;

    // The two-way tail of OnEvent after the rear view closes.
    void RestoreViewAfterRear();

    // Member offsets in the comments are the original's. The cameras leave out the original's
    // unused members (GameCam.h), so from m_ThirdPerson on the members sit lower than these.
    unsigned char      m_CameraReady;        // +0x008  set by Init, cleared by Destroy
    unsigned char      m_PlayerLostHandled;  // +0x009  the ship-lost message already posted
    unsigned char      m_LeaveRequested;     // +0x00a  the frame returns CLIENT_STATE_MENU
    unsigned char      m_InitInProgress;     // +0x00b  read by IsInitInProgress
    CFirstPersonCamera m_FirstPerson;         // +0x00c
    CThirdPersonCamera m_ThirdPerson;         // +0x1b0
    CTurretCamera      m_Turret;              // +0x3c8
    CRearViewCamera    m_RearView;            // +0x500
    CDeathCamera       m_Death;               // +0x60c
    CScriptCamera      m_Script;              // +0x760
    CStaticCamera      m_Static;              // +0x9a4
    CDockingCamera     m_Docking;             // +0xa9c
    CGameCamera*       m_ActiveCamera;        // +0xba0
    int                m_PlayerPreference;    // +0xba4  0 first person, 1 third (ctor 1)
    // Raised by SetupScriptCamera (a script camera was set up) and read by
    // GetScriptCameraLatch; the frame drops it when the view returns to "player", and
    // UpdateSpaceDocking keeps the camera where it is while it is up.
    unsigned char      m_ScriptCameraLatch;  // +0xba8
    unsigned char      m_SpaceReady;         // +0xba9  set by Init, dropped once the launch ends
    unsigned char      m_DockingPending;     // +0xbaa
    unsigned char      m_DockingActive;      // +0xbab

private:
    // Reads cameras.ini and hands every entry of [WinCamera] (the Win3D camera),
    // [CockpitCamera], [ThirdPersonCamera], [TurretCamera], [RearViewCamera], [DeathCamera] to
    // that camera's SetProperty. Caller: Init.
    void LoadCamerasINI();
    // The launch / docking camera state (m_ScriptCameraLatch..m_DockingActive).
    // Caller: Update.
    void UpdateSpaceDocking();

    CSpaceApp(CSpaceApp const&) = delete;
    CSpaceApp& operator=(CSpaceApp const&) = delete;
};

struct CSpaceApp::LayoutCheck
{
    static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_CameraReady) == 0x008, "CSpaceApp +0x008");
    static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_InitInProgress) == 0x00b, "CSpaceApp +0x00b");
    static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_FirstPerson) == 0x00c, "CSpaceApp +0x00c");
};

// The in-flight client state (SpaceApp.cpp).
extern CSpaceApp g_SpaceApp;

// The in-space client state, an IEnvironment. Its callers (the client state machine,
// InitializeEngine, the teardown) only call it through IEnvironment.
struct CSpaceApp;

IEnvironment* GetSpaceState();

// Stores the base a landing ship asked for. Callers: the Ship's land request and the Land
// action's update.
void SetPendingLandBase(unsigned const* baseID);

// Stores the system a jumping ship asked for and the flag argument. Callers: the Ship's jump
// state 3 and a helper of the IClient system-switch-out handler; both pass false. The space
// frame consumes it.
void SetPendingJumpSystem(unsigned const* systemID, bool flag);

// The player's ship landed on a dock the ObjDB knows: the base recorded, the location cleared,
// and the space frame's next state set to CLIENT_STATE_DOCKED. Caller: the IClient land
// handler with the dock's CEqObj::m_DockingPointBaseID.
void EnterBaseFromDock(unsigned const* baseID);
