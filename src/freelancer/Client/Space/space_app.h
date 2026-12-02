// SpaceApp: the in-flight client state, one static object at .data 0x00678b98 (handed out by
// FUN_0054bd30), built by the static initializer LAB_00548f00 (FUN_00549300 on DAT_00678b98,
// then atexit(LAB_00548f20) -> FUN_00548f30). Also declares the accessor of the state and the
// pending land / jump / dock-entry requests the space frame consumes.
//
// RTTI .?AVSpaceApp@@ (COL .rdata 0x005e0550), bases IEnvironment and IInputEvent (primary vptr
// .rdata 0x005e0554, 15 slots) and Event::Handler at +4 (vptr .rdata 0x005e0548, one slot:
// LAB_0054a580). Retail size 0xbac: the docking camera at +0xa9c is 0x104 bytes and the
// controller's own words sit at +0xba0..+0xbab (the port's object is 0xb8c, see below).
//
// Retail: freelancer.exe, class SpaceApp.

#pragma once

// The eight cameras are the retail classes in retail order; FUN_00549e70 picks among them,
// FUN_00549bc0 installs one into m_ActiveCamera (retail +0xba0).

#include "Core/client_environment.h"
#include "Interface/event_handler.h"
#include "Space/Cameras/space_camera_first.h"
#include "Space/Cameras/space_camera_third.h"
#include "Space/Cameras/space_camera_turret.h"
#include "Space/Cameras/space_camera_rear.h"
#include "Space/Cameras/space_camera_death.h"
#include "Space/Cameras/space_camera_script.h"
#include "Space/Cameras/space_camera_static.h"
#include "Space/Cameras/space_camera_docking.h"

#include <stddef.h>

// The Event::Handler face at +4. Its one slot is LAB_0054a580 with `this` = the face, so retail
// reads every controller field at face-relative offsets (+0xba0 there is the controller's
// +0xba4, and so on).
class CSpaceAppEventFace : public CEventHandler
{
public:
    CSpaceAppEventFace()
    {
    }

    // FUN_00576010 on +4 -- the last step of FUN_00548f30.
    ~CSpaceAppEventFace()
    {
    }

    // LAB_0054a580.
    bool OnEvent(unsigned msgID) override;
};

// The primary vftable .rdata 0x005e0554 (COL 0x005ef678), fifteen slots:
//   0 LAB_0054a0e0  1 0x004b50e0 (returns false)  2 LAB_0054a210  3 LAB_0054a2e0
//   4 LAB_0054a450  5 0x00401e90 (empty)  6 0x0053e4a0 (empty)  7 0x004b5010 (returns 0)
//   8 0x00401e90  9 FUN_0054ab20  10 0x00401e90  11 LAB_0054a540  12 FUN_0054ab40
//   13 FUN_0054aec0  14 LAB_0054b000.
struct CSpaceApp : public IEnvironment  // retail: SpaceApp
{
    // FUN_00549300 / FUN_00548f30.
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
    void Shutdown() override;          // FUN_0054ab20 -- SpaceApp::Shutdown (space_app.cpp)
    void Slot10() override;
    void Resize(int width, int height) override; // LAB_0054a540
    bool Init(int param) override;     // FUN_0054ab40 -- SpaceApp::Init
    void Destroy() override;           // FUN_0054aec0 -- SpaceApp::Destroy
    int Update(float deltaSeconds) override;     // LAB_0054b000 -- SpaceApp::Update

    // Each camera is 4 bytes smaller than in retail (CGameCamera leaves out retail's unused
    // +0x0cc), so from m_ThirdPerson on the members sit lower than retail's; retail offsets in
    // brackets.
    //                                      +0x000  vptr .rdata 0x005e0554 (IEnvironment)
    CSpaceAppEventFace m_Events;              // +0x004  .rdata 0x005e0548
    unsigned char      m_CameraReady;        // +0x008  DAT_00678ba0 -- set by Init, cleared by Destroy
    unsigned char      m_PlayerLostHandled;  // +0x009  FUN_00471e80 already run for a lost ship
    unsigned char      m_LeaveRequested;     // +0x00a  the frame returns 6 while set
    unsigned char      m_InitInProgress;     // +0x00b  DAT_00678ba3 (FUN_0054bd40)
    CFirstPersonCamera m_FirstPerson;         // +0x00c  ctor FUN_00517180
    CThirdPersonCamera m_ThirdPerson;         // +0x1ac (retail +0x1b0)  ctor FUN_00518600
    CTurretCamera      m_Turret;              // +0x3c0 (retail +0x3c8)  ctor FUN_0051a210
    CRearViewCamera    m_RearView;            // +0x4f4 (retail +0x500)  ctor FUN_0051ad30
    CDeathCamera       m_Death;               // +0x5fc (retail +0x60c)  GameCamera ctor + four floats, vt 0x005e061c
    CScriptCamera      m_Script;              // +0x74c (retail +0x760)  ctor FUN_0051e100
    CStaticCamera      m_Static;              // +0x98c (retail +0x9a4)  GameCamera ctor, vt 0x005e0594
    CDockingCamera     m_Docking;             // +0xa80 (retail +0xa9c)  ctor FUN_0051ea20
    CGameCamera*       m_ActiveCamera;        // +0xb80 (retail +0xba0)  DAT_00679738
    int                m_PlayerPreference;    // +0xb84 (retail +0xba4)  0 first person, 1 third (ctor 1)
    // Retail +0xba8 = DAT_00679740: raised by FUN_0054bb10 (a script camera was set up) and read
    // by FUN_0054bc90; the frame drops it when the view returns to "player", and FUN_0054b230
    // keeps the camera where it is while it is up.
    unsigned char      m_ScriptCameraLatch;  // +0xb88 (retail +0xba8)
    unsigned char      m_SpaceReady;         // +0xb89 (retail +0xba9)  set by Init, dropped once the launch ends
    unsigned char      m_DockingPending;     // +0xb8a (retail +0xbaa)
    unsigned char      m_DockingActive;      // +0xb8b (retail +0xbab)

private:
    // FUN_00549830: read cameras.ini and hand every entry of [WinCamera] (the Win3D camera
    // DAT_0067dbf8), [CockpitCamera], [ThirdPersonCamera], [TurretCamera], [RearViewCamera] and
    // [DeathCamera] to that camera's slot 0x4c. Caller: Init.
    void LoadCamerasINI();
    // FUN_0054b230: the launch / docking camera state (m_ScriptCameraLatch..m_DockingActive).
    // Caller: Update.
    void UpdateSpaceDocking();

    CSpaceApp(CSpaceApp const&) = delete;
    CSpaceApp& operator=(CSpaceApp const&) = delete;
};

static_assert(sizeof(void*) != 4 || sizeof(CSpaceApp) == 0xb8c, "CSpaceApp is 0xb8c (retail 0xbac)");
static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_Events) == 0x004, "CSpaceApp +0x004");
static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_CameraReady) == 0x008, "CSpaceApp +0x008");
static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_InitInProgress) == 0x00b, "CSpaceApp +0x00b");
static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_FirstPerson) == 0x00c, "CSpaceApp +0x00c");
static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_ThirdPerson) == 0x1ac, "CSpaceApp +0x1ac");
static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_Turret) == 0x3c0, "CSpaceApp +0x3c0");
static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_RearView) == 0x4f4, "CSpaceApp +0x4f4");
static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_Death) == 0x5fc, "CSpaceApp +0x5fc");
static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_Script) == 0x74c, "CSpaceApp +0x74c");
static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_Static) == 0x98c, "CSpaceApp +0x98c");
static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_Docking) == 0xa80, "CSpaceApp +0xa80");
static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_ActiveCamera) == 0xb80, "CSpaceApp +0xb80");
static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_PlayerPreference) == 0xb84, "CSpaceApp +0xb84");
static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_ScriptCameraLatch) == 0xb88, "CSpaceApp +0xb88");
static_assert(sizeof(void*) != 4 || offsetof(CSpaceApp, m_DockingActive) == 0xb8b, "CSpaceApp +0xb8b");

// DAT_00678b98 (space_app.cpp).
extern CSpaceApp g_SpaceApp;

// FUN_0054b900: the player's ship was destroyed -- arm the death camera (retail +0x60c) from the
// listener camera's transform and switch to it. Caller: the IClient DESTROYOBJECT handler.
void SpaceAppArmDeathCamera();

// FUN_0054bb50: the static camera's Csys (retail +0x9a4 +0x04, twelve floats) and view-dirty byte,
// then "static" when the controller is up. Caller: IClient SET_CAMERA.
void SetStaticCameraTransform(const float* csys12);

// Retail in-space client state singleton FUN_0054bd30 / DAT_00678b98 -- SpaceApp (space_app.h),
// an IEnvironment. Its callers (the state machine FUN_005b2a30, InitializeEngine, the
// teardown) only send it IEnvironment slots.
struct CSpaceApp;

IEnvironment* GetSpaceState();

// FUN_00548ef0 -- store the base a landing ship asked for (DAT_00679784). Callers: the Ship's
// land request and the Land action's update.
void SetPendingLandBase(unsigned const* baseID);

// FUN_00548ed0 -- store the system a jumping ship asked for (DAT_0067977c) and the byte argument
// (DAT_00679780). Callers: the Ship's jump state 3 and the IClient system-switch-out handler's
// helper FUN_00543750; both pass false. The space frame consumes it (FUN_0054a940).
void SetPendingJumpSystem(unsigned const* systemID, bool flag);

// FUN_0054bc60 -- the player's ship landed on a dock the ObjDB knows: the base recorded
// (FUN_004c4910), FUN_004c4a10(0), and the space frame's next state set to 4. Caller: the
// IClient land handler with &dock CEqObj::m_DockingPointBaseID (+0x164).
void EnterBaseFromDock(unsigned const* baseID);
