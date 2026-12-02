// SpaceApp, the in-flight client state: init, per-frame update, camera ini load, death and
// static camera arming, and the pending land / jump requests.
//
// The class is declared in space_app.h, together with the free functions.
//
// Retail: freelancer.exe, Client\space\space.cpp (class SpaceApp).

#include "Space/space_app.h"

#include "GameFlow/character_info.h"         // ResetCharacterScripts (FUN_00435630)
#include "NeuroNet/Chat/chat_init.h"              // ChatShowMsgWin (FUN_0046a4a0)
#include "Network/login_mgr.h"              // WaitForServerResponse (FUN_005a89b0), DAT_0067ecbe
#include "Core/main_command_handler.h"   // SetClientQuitRequested (DAT_0067ecbd)
#include "NeuroNet/nn_arrival_text.h"        // NNArrivalTextShowSystemNow (FUN_0045b490)
#include "Space/HUD/hud_target.h"             // HUDIsMousePickBlocked (FUN_0045a740)
#include "common_misc.h"            // Geometry::Sphere, SinglePlayer, GetFileSysPath, GetFullFilename
#include "common_universe.h"        // ISpatialPartition, SpatialFill
#include "dacom.h"                  // FDUMP
#include "Core/player_state.h" // FUN_004c4a30 / FUN_004c4a60
#include "Space/Effects/client_equip_fx.h"
#include "Core/client_frame_tick.h"      // FUN_00424f30 / FUN_00425080 / FUN_00425140, FUN_0041b2e0
#include "Core/client_state.h"
#include "Space/Effects/client_fuse.h"
#include "Space/client_gameobj.h"         // CClientGameobj (the player's object, FUN_0054a940)
#include "Space/client_objdb.h"
#include "Space/cockpit_load.h"
#include "Space/Effects/effect_type_list.h"
#include "Common/Graphics/engine_light.h"
#include "Common/Graphics/fade_to_black.h"
#include "Core/game_options.h"
#include "Interface/event_handler.h"   // HUDPostCommand (FUN_005763b0)
#include "Space/HUD/hud_element_list.h"
#include "Space/HUD/hud_status_core.h"        // GetHUDStatus (DAT_00674aa0) +0x5b9 / +0x5ba
#include "Space/HUD/hud_targetable_objects.h" // FUN_004ec400
#include "Common/mouse.h"
#include "GameFlow/gameflow.h"               // ResetEngineInstanceCache (FUN_004348b0 on DAT_00667e50)
#include "Space/Effects/gate_tunnel.h"            // FUN_004fe180
#include "Space/Effects/jump_effect.h"            // FUN_00502aa0
#include "Interface/loading_screen.h"         // LoadingScreenReset (FUN_00579190)
#include "Interface/keymap.h"
#include "Common/Audio/sound_arch.h"
#include "NeuroNet/Dialogs/nn_exit.h"                // NNExitPostShipLostMessage (FUN_00471e80)
#include "NeuroNet/nn_modal.h"
#include "Space/player_behavior.h"
#include "Space/player_spawn.h"
#include "Common/Audio/sound_config.h"
#include "Space/Cameras/space_camera.h"
#include "Space/Cameras/space_camera_game.h"
#include "Space/space_letterbox.h"        // IsLetterboxVisible / SetLetterboxTarget (FUN_0041a3e0 / 0041a0f0)
#include "Space/space_scene_obj_draw.h"   // LightGridRebuild (FUN_00537c30), SpaceDrawQueueRelease (FUN_0051fbc0)
#include "Space/Environment/star_sphere.h"
#include "Space/Environment/star_sys.h"
#include "Space/Effects/tradelane_fx.h"
#include "Interface/win3d.h"                  // Win3DDrawAll (FUN_0059e300)
#include "Interface/win3d_renderables.h"
#include "common_animdb.h"
#include "common_archetype.h"  // Archetype::GetShip (SpaceApp::Init)
#include "common_iface.h"
#include "common_physys.h"
#include "DALib.h"
#include "Core/globals.h"
#include "render/IRenderPipeline.h"
#include "Interface/win3d_render.h"
#include "common_cobject.h"
#include "common_ini.h"     // RefreshLoadingProgress
#include "server_pub.h"  // IServer (DAT_0067ecd0)
#include "Network/server_connect.h" // GetLocalServerInterface

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

namespace
{
    // DAT_00679778: the value the space frame returns -- the next client state, 0 to stay.
    // The frame zeroes it and raises 6 from +0x0a; the space init zeroes it and FUN_0054bc60
    // stores 4.
    int g_SpaceNextState = 0;

    // DAT_00679784: the base a landing ship asked for (FUN_00548ef0). ProcessPendingSystemSwitch
    // reads it (FUN_004c4910 with it, FUN_004c4a10(0), next state 3, then zeroes it).
    unsigned g_PendingLandBase = 0;

    // DAT_0067977c / DAT_00679780: the system a jumping ship asked for and a byte beside it
    // (FUN_00548ed0). ProcessPendingSystemSwitch consumes the system and zeroes both; nothing
    // in retail reads DAT_00679780 (two writers only).
    unsigned g_PendingJumpSystem = 0;
    unsigned g_PendingJumpFlag = 0;

    // The player's object as a CEqObj through the watcher DAT_00679744: minus eight, the +0xc'd
    // pointer's +0x4, then the class mask (0x503 ship, 0x103 any CEqObj) -- the chain retail
    // inlines (FUN_0054b230 twice, the death camera, SpaceApp::Destroy). Null when any link is
    // missing.
    CEqObj* PlayerEqObj(unsigned classMask)
    {
        IObjRW* const objRW = GetPlayerObjRW();
        if (objRW == nullptr || objRW == reinterpret_cast<IObjRW*>(-0xc))
            return nullptr;
        CEqObj* const eqObj =
            static_cast<CEqObj*>(static_cast<IObjInspectImpl*>(objRW)->m_Object);
        if (eqObj == nullptr ||
            ((unsigned)eqObj->m_ObjectClass & classMask) != classMask)
            return nullptr;
        return eqObj;
    }

    // FUN_00543f00 (one caller): the docking port's camera hardpoint "HPDockCam" + ('A' +
    // PortIndex), read through the port's IObjInspect slot 48 get_hardpoint; true when that
    // answers 0.
    bool GetDockCameraCsys(IObjRW const* port, int portIndex, Transform* csys)
    {
        char name[0x40];
        sprintf_s(name, "%s%c", "HPDockCam", portIndex + 'A');
        return port->GetHardpoint(name, &csys->translation, &csys->rotation) == 0;
    }

    // FUN_0054b230
    void UpdateSpaceDocking(CSpaceApp* state)
    {
        if (state->m_SpaceReady != 0)
        {
            // Once the ship is no longer excluded from control bit 4
            // the launch is over -- +0xba9 drops and, unless +0xba8 holds it, the camera goes
            // back to "player" (attach target 0).
            CEqObj* const eqObj = PlayerEqObj(CObject::CLASS_SHIP);
            if (eqObj != nullptr && !eqObj->IsControlExcluded(4))
            {
                state->m_SpaceReady = 0;
                if (state->m_ScriptCameraLatch == 0)
                    SwitchSpaceCameraMode("player", nullptr);
            }
        }
        else if (state->m_DockingPending == 0)
        {
            // The object the active camera (not tested again after the frame's own test)
            // watches through its +0xc0 BaseWatcher, minus eight; null when nothing is watched.
            CGameCamera* const cam = GetActiveSpaceCamera();
            CWatchable const* const watched = cam->m_Watched.Target();
            void const* const watchedObjRW =
                watched != nullptr ? reinterpret_cast<unsigned char const*>(watched) - 8
                                   : nullptr;
            // The camera must be watching exactly the player's ship.
            CEqObj* const eqObj = PlayerEqObj(CObject::CLASS_SHIP);
            if (eqObj != nullptr && watchedObjRW == GetPlayerObjRW())
            {
                IObjRW const* port = nullptr;
                int portIndex = 0;
                state->m_DockingPending = (char)(
                    eqObj->GetBehaviorInterface()->GetDockingPort(port, portIndex) ? 1 : 0);
                if (state->m_DockingPending != 0)
                {
                    // IServer slot 57, no test on the server.
                    GetLocalServerInterface()
                        ->SPRequestInvincibility(static_cast<CSimple*>(eqObj)->m_ID, true,
                                                 INVINCIBILITY_DOCKING,
                                                 GetPlayerConnectionID());
                    // The port's type (skipped without a port) tested for 0x120.
                    unsigned portType = 0;
                    if (port != nullptr)
                        port->GetType(portType);
                    if ((portType & (OBJ_DOCKING_RING | OBJ_STATION)) != 0)
                    {
                        float csys[12] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f,
                                          0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f};
                        Transform* const dockCsys = reinterpret_cast<Transform*>(csys);
                        if (GetDockCameraCsys(port, portIndex, dockCsys))
                        {
                            // The body of FUN_0054bb90, inlined in retail.
                            SetDockingCameraTransform(dockCsys);
                        }
                    }
                    // HUD_Status is not null-tested.
                    if (GetHUDStatus()->m_RearView == 1)
                        HUDPostCommand(USER_REARVIEW_CAMERA_MODE_OFF, 0);
                    if (GetHUDStatus()->m_TurretView == 1)
                        HUDPostCommand(USER_AUTO_TURRET, 0);
                    if (!IsLetterboxVisible())
                    {
                        SetLetterboxTarget(1.0f, 3.0f);
                        SetClientMouseCursorDrawFlag(0);
                    }
                    eqObj->SetControlExclusion(4);
                }
            }
        }

        // While docking with a player object, the ship Gameobj's +0x158 state (FUN_005437d0)
        // steers +0xbab: raised once the state leaves 0, and when it is back at 0 with +0xbab
        // raised both bytes drop.
        IObjRW* const playerObjRW = GetPlayerObjRW();
        if (state->m_DockingPending == 0 || playerObjRW == nullptr)
            return;

        CClientShipGameobj const* const ship = static_cast<CClientShipGameobj const*>(playerObjRW);
        int const dockState = ship->m_JumpState;
        if (state->m_DockingActive != 0)
        {
            if (dockState == 0)
            {
                state->m_DockingActive = 0;
                state->m_DockingPending = 0;
            }
        }
        else if (dockState != 0)
        {
            state->m_DockingActive = 1;
        }
    }
}

// DAT_00678b98. Its static initializer LAB_00548f00 runs FUN_00549300 and registers
// LAB_00548f20 (-> FUN_00548f30) with atexit -- a C++ global with a ctor and a dtor.
CSpaceApp g_SpaceApp;

CSpaceApp::CSpaceApp()
{
    // FUN_00549300. The Events member is constructed before this body.

    // The eight cameras, in this order.
    m_FirstPerson.Construct();                  // FUN_00517180 on +0x00c
    m_ThirdPerson.Construct();                  // FUN_00518600 on +0x1b0
    m_Turret.Construct();                       // FUN_0051a210 on +0x3c8
    m_RearView.Construct();                     // FUN_0051ad30 on +0x500
    DeathCameraConstruct(&m_Death);             // FUN_0051b2f0, 4 floats, vt 0x005e061c (+0x60c)
    m_Script.Construct();                       // FUN_0051e100 on +0x760
    StaticCameraConstruct(&m_Static);           // FUN_0051b2f0, vt 0x005e0594 (+0x9a4)
    m_Docking.Construct();                      // FUN_0051ea20 on +0xa9c

    m_CameraReady = 0;
    m_ActiveCamera = nullptr;
    m_PlayerLostHandled = 0;
    m_LeaveRequested = 0;

    // DAT_00679744 unhooked when it holds something.
    ClearPlayerShipWatcher();

    m_DockingPending = 0;
    m_DockingActive = 0;
    m_SpaceReady = 0;
    m_ScriptCameraLatch = 0;
    m_InitInProgress = 0;
    m_PlayerPreference = 1;
}

CSpaceApp::~CSpaceApp()
{
    // Member destruction runs Docking, Static, Script, Death, m_RearView, Turret, m_ThirdPerson,
    // m_FirstPerson, then Events, matching FUN_00548f30. Each HUD camera destroys its
    // CEventHandler base before CGameCamera's watcher.
}

IEnvironment* GetSpaceState()
{
    // FUN_0054bd30
    return &g_SpaceApp;
}

// Slots 0, 2, 3 and 4 (LAB_0054a0e0, LAB_0054a210, LAB_0054a2e0, LAB_0054a450): vestigial
// pre-DirectInput window-message handlers that build a 0x28-byte input event and offer it to
// the active camera (+0xba0) slots 0x70 / 0x74 and the watched gameobj's slot 0x1cc. No retail
// code calls IInputEvent slots 0..6 on any IEnvironment state (only slots 7..14); the port's
// overrides fill the vtable slots and return false, and the retail bodies are not ported
// (unreached).
bool CSpaceApp::OnKeyMessage(unsigned a, unsigned message, unsigned b, unsigned c)
{
    (void)a;
    (void)message;
    (void)b;
    (void)c;
    return false;
}

// Slot 1 (0x004b50e0): returns false.
bool CSpaceApp::Slot01(unsigned a, unsigned b, unsigned c)
{
    (void)a;
    (void)b;
    (void)c;
    return false;
}

bool CSpaceApp::OnMouseMove(unsigned a, unsigned b, unsigned long packed)
{
    (void)a;
    (void)b;
    (void)packed;
    return false;
}

bool CSpaceApp::OnMouseButton(unsigned a, unsigned message, unsigned b, unsigned long packed)
{
    (void)a;
    (void)message;
    (void)b;
    (void)packed;
    return false;
}

bool CSpaceApp::Slot04(unsigned a, unsigned b, unsigned c)
{
    (void)a;
    (void)b;
    (void)c;
    return false;
}

// Slot 5 (0x00401e90): empty.
void CSpaceApp::Slot05()
{
}

// Slot 6 (0x0053e4a0): empty.
void CSpaceApp::Slot06(unsigned a)
{
    (void)a;
}

// Slot 7 (0x004b5010): environment type 0.
int CSpaceApp::GetEnvironmentType()
{
    return ENVIRONMENT_SPACE;
}

// Slot 8 (0x00401e90): empty (InitializeEngine calls it).
void CSpaceApp::PreInit()
{
}

// Slot 10 (0x00401e90): empty (FUN_005b2a30 case 5 calls it).
void CSpaceApp::Slot10()
{
}

// LAB_0054a540 -- slot 11. Its caller is the render surface reset. With an active camera: a
// local rectangle {0, 0, Width - 1, Height - 1} handed to the camera's slot 0x5c (the viewport
// apply). No active camera: nothing.
void CSpaceApp::Resize(int width, int height)
{
    CGameCamera* const active = m_ActiveCamera;
    if (active == nullptr)
        return;
    int viewRect[4];
    viewRect[0] = 0;
    viewRect[1] = 0;
    viewRect[2] = width - 1;
    viewRect[3] = height - 1;
    active->ApplyViewport(viewRect);
}

namespace
{
    // The two-way tail LAB_0054a6b3 / LAB_0054a77b of the face's handler: back to "turret" when
    // the turret view is still up (HUD_Status +0x5b9), else to "player" -- each only when the
    // controller byte +0x08 is up -- then HUD_Status FUN_004dca20.
    void SpaceAppRestoreViewAfterRear(CSpaceApp* app)
    {
        CHUD_Status* const status = GetHUDStatus();
        if (status->m_TurretView != 0)
        {
            if (app->m_CameraReady != 0)
                SwitchSpaceCameraMode("turret", nullptr);
        }
        else if (app->m_CameraReady != 0)
        {
            SwitchSpaceCameraMode("player", nullptr);
        }
        GetHUDStatus()->UpdateSpecialModeCaptions();
    }
}

bool CSpaceAppEventFace::OnEvent(unsigned msgID)
{
    // LAB_0054a580 -- thiscall on the face (+4); retail reads every controller field through
    // face-relative offsets. Handled ids: 0x0f, 0x31, 0x38, 0x39, 0xbf; every other id answers
    // false.
    CSpaceApp* const app = reinterpret_cast<CSpaceApp*>(reinterpret_cast<unsigned char*>(this) -
                                                      offsetof(CSpaceApp, m_Events));
    CHUD_Status* status = nullptr;

    switch (msgID)
    {
    case USER_COCKPIT_CAMERA_MODE:
        // The first/third-person toggle, refused while the mouse pick is blocked
        // (FUN_0045a740).
        if (HUDIsMousePickBlocked())
            return false;
        if (app->m_PlayerPreference == 0)
        {
            app->m_PlayerPreference = 1;
            if (app->m_CameraReady != 0)
                SwitchSpaceCameraMode("third_person", nullptr);
            SetGameSessionFlags(SESSION_FIRST_PERSON, false); // FUN_004c8120(8, 0)
            return true;
        }
        if (app->m_PlayerPreference == 1)
        {
            app->m_PlayerPreference = 0;
            if (app->m_CameraReady != 0)
                SwitchSpaceCameraMode("first_person", nullptr);
            SetGameSessionFlags(SESSION_FIRST_PERSON, true); // FUN_004c8120(8, 1)
            return true;
        }
        // Any other preference -- consumed, nothing done.
        return true;

    case USER_AUTO_TURRET:
        // The turret view toggle (HUD_Status +0x5b9), refused while the mouse pick is blocked.
        if (HUDIsMousePickBlocked())
            return false;
        status = GetHUDStatus();
        status->m_TurretView = status->m_TurretView == 0 ? 1 : 0;
        if (GetHUDStatus()->m_TurretView != 0)
        {
            // The player's behaviour manager drops its steering direction.
            IBehaviorManager* const manager =
                GetBehaviorManager(GetPlayerObjRW());
            if (manager != nullptr)
                manager->ResetCurrentBehaviorDirection();
            if (app->m_CameraReady != 0)
                SwitchSpaceCameraMode("turret", nullptr);
        }
        else
        {
            // FUN_005763b0(0x36, 0), then "player".
            HUDPostCommand(USER_LOOK_ROTATE_CAMERA_RESET, 0);
            if (app->m_CameraReady != 0)
                SwitchSpaceCameraMode("player", nullptr);
        }
        GetHUDStatus()->UpdateSpecialModeCaptions(); // FUN_004dca20
        return true;

    case USER_REARVIEW_CAMERA_MODE:
        // The rear view follows the key (the command record's key-down
        // byte, FUN_00576240 +0x18). With the mouse pick blocked only a rear view already up
        // gets through (to be released).
        if (HUDIsMousePickBlocked() && GetHUDStatus()->m_RearView == 0)
            return false;
        GetHUDStatus()->m_RearView = HUDCommandRecord()->keyDown != 0 ? 1 : 0;
        if (GetHUDStatus()->m_RearView != 0)
        {
            if (app->m_CameraReady != 0)
                SwitchSpaceCameraMode("rearview", nullptr);
            GetHUDStatus()->UpdateSpecialModeCaptions();
            return true;
        }
        // Released -- only when the rear-view camera is the active one
        // does the view go back.
        if (app->m_ActiveCamera != &app->m_RearView)
        {
            GetHUDStatus()->UpdateSpecialModeCaptions();
            return true;
        }
        SpaceAppRestoreViewAfterRear(app);
        return true;

    case USER_REARVIEW_CAMERA_MODE_OFF:
        // Rear view off; the same tail as 0x38's release.
        GetHUDStatus()->m_RearView = 0;
        if (app->m_ActiveCamera != &app->m_RearView)
        {
            GetHUDStatus()->UpdateSpecialModeCaptions();
            return true;
        }
        SpaceAppRestoreViewAfterRear(app);
        return true;

    case USER_CANCEL:
    {
        // Single player only, while docking: the player ship's docking port (the answer of
        // get_docking_port unread), that port's dock target, and when it names one IServer
        // slot 91 Dock (no test on the server).
        if (!SinglePlayer())
            return false;
        if (app->m_DockingPending == 0)
            return false;
        CEqObj* const eqObj = PlayerEqObj(CObject::CLASS_SHIP);
        if (eqObj == nullptr)
            return false;
        IBehaviorManager* const manager = eqObj->GetBehaviorInterface();
        if (manager == nullptr)
            return false;
        IObjRW const* port = nullptr;
        int portIndex = -1;
        manager->GetDockingPort(port, portIndex);
        if (port == nullptr)
            return false;
        unsigned dockTarget = 0;
        port->GetDockTarget(dockTarget);
        if (dockTarget == 0)
            return false;
        const unsigned connection = GetPlayerConnectionID();
        GetLocalServerInterface()->Dock(dockTarget, connection);
        return true;
    }

    default:
        return false;
    }
}

void SpaceAppLoadCamerasINI(CSpaceApp* app)
{
    // FUN_00549830
    INIReader reader;
    if (!reader.Open(GetFullFilename("cameras.ini"), false))
        return;

    while (reader.ReadHeader())
    {
        // [WinCamera] is the Win3D camera DAT_0067dbf8; the rest are the controller's own.
        CSpaceCamera* camera = nullptr;
        if (reader.IsHeader("WinCamera"))
            camera = Win3DGetCamera();
        else if (reader.IsHeader("CockpitCamera"))
            camera = &app->m_FirstPerson;
        else if (reader.IsHeader("ThirdPersonCamera"))
            camera = &app->m_ThirdPerson;
        else if (reader.IsHeader("TurretCamera"))
            camera = SpaceCameraOf(&app->m_Turret);
        else if (reader.IsHeader("RearViewCamera"))
            camera = SpaceCameraOf(&app->m_RearView);
        else if (reader.IsHeader("DeathCamera"))
            camera = SpaceCameraOf(&app->m_Death);
        else
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Unknown camera type? (%s)",
                  "E:\\FL\\Scratch\\Source\\Client\\space\\space.cpp", 0x17e,
                  reader.GetHeaderPtr());
            continue;
        }

        // Every entry to the camera's slot 0x4c (SetProperty). (The [WinCamera] path skips
        // the null test the others make -- they are never null.)
        while (reader.ReadValue())
        {
            const char* const name = reader.GetNamePtr();
            const char* const value = reader.GetValueString();
            if ((unsigned char)AsCamera(camera)->SetProperty(name, value) == 0)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: [%s] unknown property '%s = %s'",
                      "E:\\FL\\Scratch\\Source\\Client\\space\\space.cpp", 0x18a,
                      reader.GetHeaderPtr(), name, value);
            }
        }
    }
}

void SpaceAppArmDeathCamera()
{
    // FUN_0054b900. The death camera is SpaceApp + 0x60c = 0x006791a4, so retail addresses its
    // fields as DAT_006791a8 (World), DAT_006791d8, DAT_006792b4 and so on.
    CDeathCamera* const death = &g_SpaceApp.m_Death;

    // The client ObjDB's spatial bucket (slot 0xc, mask 0xfdff).
    ISpatialPartition* const bucket =
        GetClientObjDB()->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
    bool crowded = false;
    if (bucket != nullptr)
    {
        // Everything within 50 (DAT_00614030) of the active camera's position (the camera is
        // not tested), capacity 0x800.
        Geometry::Sphere query;
        const Vector* const cameraPos = AsCamera(g_SpaceApp.m_ActiveCamera)->GetPosition();
        query.center = *cameraPos;
        query.radius = 50.0f;
        SpatialQueryResult result;
        result.capacity = 0x800;
        result.count = 0;
        if (SpatialFill(bucket, &query, &result) != 0)
        {
            // Something close -- the rear view and the turret view closed when up, and the
            // drift limited to 100.
            if (GetHUDStatus()->m_RearView == 1)
                HUDPostCommand(USER_REARVIEW_CAMERA_MODE_OFF, 0);
            if (GetHUDStatus()->m_TurretView == 1)
                HUDPostCommand(USER_AUTO_TURRET, 0);
            death->m_MaxDriftSpeed = 100.0f;
            crowded = true;
        }
        else
        {
            // Nothing close -- only the rear view is closed.
            if (GetHUDStatus()->m_RearView == 1)
                HUDPostCommand(USER_REARVIEW_CAMERA_MODE_OFF, 0);
        }
    }
    if (!crowded)
        death->m_MaxDriftSpeed = 200.0f;

    // A first-person view goes to "third_person" on the player's object first.
    death->m_DriftDamping = 0.5f;
    if (g_SpaceApp.m_ActiveCamera == &g_SpaceApp.m_FirstPerson)
        SwitchSpaceCameraMode("third_person", GetPlayerObjRW());

    // The listener camera's (FUN_0040f130) transform into the death camera's World, its 3x3
    // into the shake matrix, its position into the drift accumulator.
    CSpaceCamera* const listener = static_cast<CSpaceCamera*>(GetClientSoundListenerObject());
    const float* const src = (const float*)AsCamera(listener)->GetOrientation();
    CSpaceCamera* const deathBase = death;
    deathBase->m_ViewDirty = 1;
    memcpy(&deathBase->world, src, 9 * sizeof(float));
    memcpy(&deathBase->worldPos, src + 9, 3 * sizeof(float));
    death->m_ShakeOrientation = *reinterpret_cast<const Matrix*>(src);
    death->m_DriftPosition = {src[9], src[10], src[11]};
    death->m_ShakeTimer = death->m_ShakeDuration;
    death->m_DriftSpeed = 1.0f;

    // The player's object narrowed with mask 0x103 (a CEqObj); control exclusion 3 set unless
    // it already is.
    CEqObj* const eqObj = PlayerEqObj(CObject::CLASS_EQ_OBJ);
    if (eqObj != nullptr && !eqObj->IsControlExcluded(3))
        eqObj->SetControlExclusion(3);

    // The player's object is re-read.
    SwitchSpaceCameraMode("death", GetPlayerObjRW());
}

void SetStaticCameraTransform(const float* csys12)
{
    // FUN_0054bb50. The Csys and the view-dirty byte are written before the guard.
    CSpaceCamera* const staticObject = &g_SpaceApp.m_Static;
    staticObject->m_ViewDirty = 1;
    memcpy(&staticObject->world, csys12, 9 * sizeof(float));
    memcpy(&staticObject->worldPos, csys12 + 9, 3 * sizeof(float));

    if (g_SpaceApp.m_CameraReady != 0)
        SwitchSpaceCameraMode("static", nullptr);
}

void SetPendingLandBase(unsigned const* baseID)
{
    // FUN_00548ef0: no null test.
    g_PendingLandBase = *baseID;
}

void EnterBaseFromDock(unsigned const* baseID)
{
    // FUN_0054bc60
    SetPlayerBaseIDRetail(*baseID);
    SetPlayerLocationIDRetail(0);
    g_SpaceNextState = 4;
}

void SetPendingJumpSystem(unsigned const* systemID, bool flag)
{
    // FUN_00548ed0: no null test.
    g_PendingJumpSystem = *systemID;
    g_PendingJumpFlag = flag ? 1u : 0u;
}

namespace
{
    // FUN_0054a940 (thiscall on the space state; `this` is never read). Called once per space
    // frame.
    void ProcessPendingSystemSwitch()
    {
        if (g_PendingJumpSystem != 0)
        {
            // The player's object when its class has bit 0 set, else null -- used below with no
            // test.
            IObjRW* const playerRW = GetPlayerObjRW();
            CObject* object = nullptr;
            if (playerRW != nullptr)
            {
                CObject* const candidate = static_cast<CClientGameobj*>(playerRW)->GetObject();
                if (candidate != nullptr &&
                    IsObjectClass(candidate, CObject::CLASS_OBJECT))
                {
                    object = candidate;
                }
            }

            RefreshLoadingProgress();

            // The re-make parameters -- mass 1.0f, the default
            // dampings, system 0, type 2, flag 0, collisions on, empty name, no inertia.
            PhySys::CreateParms parms;
            parms.mass = 1.0f;
            parms.linearDamping = PhySys::g_DefaultLinearDamping;
            parms.angularDamping.x = PhySys::g_DefaultAngularDamping.x;
            parms.angularDamping.y = PhySys::g_DefaultAngularDamping.y;
            parms.angularDamping.z = PhySys::g_DefaultAngularDamping.z;
            parms.systemID = 0;
            parms.type = 2;
            parms.physicalUnmoveable = 0;
            parms.enableCollisions = 1;
            parms.name[0] = '\0';
            parms.hasInertia = 0;
            parms.inertia = {0.0f, 0.0f, 0.0f};

            parms.mass = object->GetMass();
            parms.hasInertia = 1;

            // The moment of inertia when the object has a body (+0x54), else zero.
            Vector inertia;
            if (object->m_BodyPtr != nullptr)
            {
                inertia = PhySys::GetMomentOfInertia(object);
            }
            else
            {
                inertia = {0.0f, 0.0f, 0.0f};
            }
            parms.inertia = inertia;

            // The collision state, the dampings and the collision group name (strcpy, unbounded,
            // as retail) off the object as it is now.
            parms.enableCollisions = PhySys::GetCollisionState(object) ? 1 : 0;
            Vector angularDamping;
            angularDamping = parms.angularDamping;
            PhySys::GetDamping(object, parms.linearDamping, angularDamping);
            parms.angularDamping = angularDamping;
            strcpy(parms.name, PhySys::GetCollisionGroup(object));

            // Out of the physics, out of the old system with the player gameobj, the new system
            // recorded (FUN_004c4840) and entered.
            object->UnmakePhysical();
            StarSysLeave(playerRW);
            SetPlayerStarSystemIDRetail(g_PendingJumpSystem);
            StarSysEnter(g_PendingJumpSystem);

            // Back into the physics in the new system, radius 0.
            parms.systemID = g_PendingJumpSystem;
            object->RemakePhysical(parms, 0.0f);

            // IServer slot 47.
            GetLocalServerInterface()
                ->SystemSwitchOutComplete(GetPlayerShipID(), GetPlayerConnectionID());

            g_PendingJumpFlag = 0;
            g_PendingJumpSystem = 0;
            return;
        }

        // A landing ship's base: next state 3 (enter the base), and the request consumed.
        if (g_PendingLandBase == 0)
            return;

        SetPlayerBaseIDRetail(g_PendingLandBase);
        SetPlayerLocationIDRetail(0);
        g_SpaceNextState = CLIENT_STATE_BASE;
        g_PendingLandBase = 0;
    }
}

// The head of the space connect (FUN_0054ab40): loads the jump effect ini and the solar star
// archetypes before the system enter. The system INI load itself is StarSys.cpp's
// (FUN_005545a0 / FUN_00553740, star_sys.cpp).
static bool LoadSpaceSceneSlice()
{
    // FUN_005020a0 -- the jump-gate FX INI (m_JumpGateEffect / JumpShipEffect sections).
    JumpEffectINILoad();
    LoadSolarStarArchINI(); // FUN_00510f90
    RefreshLoadingProgress();
    return true;
}

namespace
{
    // A local of FUN_0054ab40: a pointer to a byte that is raised on construction and dropped
    // on scope exit. FUN_0054aeb0 is its destructor, reached only through the unwind funclet;
    // both normal exits inline it.
    struct ScopedFlagByte
    {
        explicit ScopedFlagByte(unsigned char* inFlag)
            : flag(inFlag)
        {
            *flag = 1;
        }

        ~ScopedFlagByte()
        {
            // FUN_0054aeb0
            *flag = 0;
        }

        ScopedFlagByte(ScopedFlagByte const&) = delete;
        ScopedFlagByte& operator=(ScopedFlagByte const&) = delete;

        unsigned char* flag;
    };
}

// Slot 12: FUN_0054ab40.
bool CSpaceApp::Init(int param)
{
    // FUN_0054ab40 -- slot 12; the argument is never read.
    (void)param;

    // +0x0b raised for the whole init (FUN_0054bd40 reads it) and dropped by the guard's
    // destructor on every exit, the exception path included.
    ScopedFlagByte initInProgress(&m_InitInProgress);

    // The loading screen (FUN_00579290), the NN system (FUN_0045a100(1)).
    LoadingScreenStart();
    NNSystemInit(true);
    RefreshLoadingProgress();

    m_CameraReady = 1;
    RegisterAcceleratorGroup("IDR_SPACE");

    // IServer slot 64, no test on the server.
    GetLocalServerInterface()->RequestCreateShip(GetPlayerConnectionID());

    ClearPlayerCreateShipResponse();
    WaitForServerResponse(GetPlayerCreateShipAnsweredByte(), 5.0f, 60.0f);

    // No answer -- single player raises DAT_0067ecbd (leave the frame loop), multiplayer
    // DAT_0067ecbe (disconnected); next state 0, return 1.
    if (*GetPlayerCreateShipAnsweredByte() == 0)
    {
        if (SinglePlayer())
            SetClientQuitRequested(true);
        else
            g_ServerDisconnected = true;
        g_SpaceNextState = 0;
        return true;
    }

    // Retail goes on to SpawnPlayerShip (FUN_0054b520), which loads the player's ship archetype
    // with no test; without a ship the client can resolve (none, or one the server made up) it
    // faults there. The port leaves space as for a server that did not answer.
    if (Archetype::GetShip(GetPlayerShipArchetypeIDRetail()) == nullptr)
    {
        if (SinglePlayer())
            SetClientQuitRequested(true);
        else
            g_ServerDisconnected = true;
        g_SpaceNextState = 0;
        return true;
    }

    // LoadSpaceSceneSlice is FUN_005020a0, FUN_00510f90, RefreshLoadingProgress.
    RefreshLoadingProgress();
    LoadSpaceSceneSlice();

    // Not reproduced: DAT_00679788 is a pending background loader -- waited for, deleted and
    // cleared when set. Nothing in the exe ever stores one, so the other branch is the only one
    // retail takes.
    // Then lightanim.ini (FUN_00538b20), the fuse DB (FUN_0052a7a0), the gate tunnels from
    // [Data] m_GateTunnels (DAT_0067a22c, FUN_004fe1c0), FUN_0042acb0(1).
    {
        char lightAnimPath[MAX_PATH];
        GetFileSysPath(lightAnimPath, "fx\\lightanim.ini", nullptr);
        LightAnimationLoad(lightAnimPath);
    }
    ClientFuseDB::LoadAll();
    {
        char gateTunnelPath[MAX_PATH];
        GetFileSysPath(gateTunnelPath, g_Display.m_GateTunnels.m_Text, nullptr);
        GateTunnelINILoad(gateTunnelPath);
    }
    PreloadClientSoundArchesByCategory(1);

    RefreshLoadingProgress();
    StarSysEnter(GetPlayerStarSystemIDRetail());
    RefreshLoadingProgress();

    // FUN_0054b520, the result dropped.
    SpawnPlayerShip();

    // IServer slot 11.
    RefreshLoadingProgress();
    GetLocalServerInterface()->Update();
    RefreshLoadingProgress();

    // The cockpit ini, the four cockpit camera loaders, FUN_004c73d0.
    InitPlayerCockpitSlice();

    // FUN_00549bc0(this, 0, 0), then the cockpit shake amplitude DAT_00675294 = 0.
    m_DockingPending = 0;
    RefreshLoadingProgress();
    InstallSpaceCamera(nullptr, false);
    ResetCameraShakeAmount();
    RefreshLoadingProgress();

    SpaceAppLoadCamerasINI(this);
    RefreshLoadingProgress();

    // FUN_004120d0(1) -- fade in from a covered screen.
    FadeIn(true);

    m_PlayerLostHandled = 0;
    m_LeaveRequested = 0;

    // Registered on the Event::Handler face (FUN_005760d0), in this order.
    {
        const unsigned eventIDs[7] = {USER_NEXT_OBJECT, USER_PREV_OBJECT, USER_CANCEL,
                                      USER_COCKPIT_CAMERA_MODE, USER_REARVIEW_CAMERA_MODE_OFF,
                                      USER_REARVIEW_CAMERA_MODE, USER_AUTO_TURRET};
        for (int index = 0; index < 7; ++index)
            m_Events.RegisterEvent(eventIDs[index]);
    }

    // FUN_0045b490 (the system-arrival caption).
    RefreshLoadingProgress();
    NNArrivalTextShowSystemNow();

    // Session flag 8 (FUN_004c8110) -> first person; otherwise the preference stays (the
    // ctor's 1, or the last choice).
    m_SpaceReady = 1;
    if (TestGameSessionFlags(SESSION_FIRST_PERSON))
        m_PlayerPreference = 0;

    if (m_ActiveCamera == nullptr)
        SwitchSpaceCameraMode("player", nullptr);

    // No launch answer -> DAT_0067ecbd (single player) or DAT_0067ecbe.
    WaitForServerResponse(GetPlayerLaunchAcknowledgedByte(), 5.0f, 60.0f);
    if (*GetPlayerLaunchAcknowledgedByte() == 0)
    {
        if (SinglePlayer())
            SetClientQuitRequested(true);
        else
            g_ServerDisconnected = true;
    }

    // Outside single player (the next state being 0, which it now always is) FUN_0046a4a0(1)
    // shows the chat window.
    g_SpaceNextState = 0;
    if (!SinglePlayer() && g_SpaceNextState == 0)
        ChatShowMsgWin(true);

    RefreshLoadingProgress();
    return g_SpaceNextState == 0;
}

// Slot 14: LAB_0054b000.
int CSpaceApp::Update(float deltaSeconds)
{
    // LAB_0054b000 -- slot 14. The whole in-space frame: simulation, camera, sound, then the
    // render bracket FUN_00424f30 .. FUN_00425080 / FUN_00425140 with the scene drawn through
    // the active camera's slot 0x78. Returns DAT_00679778, the next client state (0 = stay).

    // No active camera -> 6, leave space.
    if (GetActiveSpaceCamera() == nullptr)
        return CLIENT_STATE_MENU;

    // The simulation half, skipped while FUN_0042d740 holds the local server.
    if (!ShouldSkipLocalServerTick())
    {
        g_SpaceNextState = 0;

        // Retail calls the shared empty function 0x00401e90 (Dt) here. Nothing to do.

        // FUN_00541380 -- the per-bucket Gameobj update. Each ship's slot 93
        // (CClientShipGameobj::update) runs its CShip's CObject::update for the local player's
        // objects, so the player CShip is ticked there, not here.
        ClientObjDB_UpdateAll(deltaSeconds);

        AnimDB::Update(deltaSeconds);
        PhySys::Update(StarSysGetActiveSystemID(), deltaSeconds);

        // FUN_00540bd0 -- CBeam::move on every bucket-3 Gameobj's beam.
        ClientObjDB_MoveBeams(deltaSeconds);
        // FUN_0052fc20 -- PhySys::GenerateCollisions, then the collision list resolved into
        // Gameobj hit pairs (FUN_0052fe60, slot 0x194).
        ClientObjDB_ProcessCollisions();

        // FUN_005135b0(Dt, camera); the callee reads only Dt.
        TradeLaneDetachTick(deltaSeconds);

        // FUN_00538390, FUN_00537c30.
        if (GetGameOption(GAME_OPT_LIGHTING) != 0)
        {
            GameLightTickAll(deltaSeconds);
            LightGridRebuild();
        }

        UpdateSpaceDocking(this);

        // The active camera's slot 0x6c, re-read and tested.
        CGameCamera* const cam = GetActiveSpaceCamera();
        if (cam != nullptr)
            cam->Update(deltaSeconds);

        StarSysUpdate(deltaSeconds);
        TickMaterialAnimationPlayback(deltaSeconds); // FUN_0041b2e0
    }

    // The sound environment from the camera's slot 0x7c into FUN_00428030, then the mixer
    // FUN_00428040. No null test: the camera was checked on entry.
    {
        CGameCamera* const cam = GetActiveSpaceCamera();
        SetClientAudioMode(
            cam->GetSoundMode());
        TickClientSoundMixer(GetActiveSpaceCamera(), deltaSeconds);
    }

    // FUN_00424f30, kept for the present below.
    const bool sceneBegun = BeginClientRenderFrame();
    if (sceneBegun)
    {
        Win3DImmedBatchReset();       // FUN_005a29b0
        ButtonMontageEnsure();        // FUN_00559c10
        UpdateMouseFlightDirection(); // FUN_004c7cb0
        // FUN_004ec400 -- with the Targetable HUD and the letterbox up, clear the low two bits
        // of +0x6c on its four alert children.
        HUDTargetableObjectsHideAlertsInLetterbox();

        // FUN_0051b4b0 (letterbox, clear, viewport, Win3D camera) and the camera's slot 0x78.
        CGameCamera* const cam = GetActiveSpaceCamera();
        if (cam != nullptr)
        {
            cam->BeginFrame();
            CGameCamera* const drawCam = GetActiveSpaceCamera();
            drawCam->DrawScene(0xffff, 0);
        }

        Win3DImmedBatchFlushAll();    // FUN_005a2a20
        ButtonMontageFlushBatch();    // FUN_00559c20
        UIOverlayPrepPipeline();      // FUN_00417f10
        Win3DDrawAll();               // FUN_0059e300 (NN_Pause is one of its roots)

        // With Dt > 0 and the server tick not paused (FUN_0042d730), the fade.
        if (deltaSeconds > 0.0f && !IsClientServerTickPaused())
        {
            CSpaceCamera* const fadeCam = GetActiveSpaceCamera();
            UpdateFade(deltaSeconds);
            DrawFade(AsCamera(fadeCam));
        }

        EndClientRenderScene(); // FUN_00425080
    }

    // FUN_00541510 -- every Gameobj whose slot 0x158 reports it done is unregistered and
    // deleted.
    ClientObjDB_Reap();
    // FUN_00541580 -- multiplayer only (returns at once under SinglePlayer).
    if (!ShouldSkipLocalServerTick())
        ClientObjDB_UpdateRemotePhysics(deltaSeconds);
    // A pending system switch or landing.
    ProcessPendingSystemSwitch();

    // The player's last position and orientation (FUN_004c4a30 / FUN_004c4a60).
    {
        IObjRW* const player = GetPlayerObjRW();
        if (player != nullptr)
        {
            SetPlayerLastPositionRetail(&player->GetPosition().x);
            IObjRW* const again = GetPlayerObjRW();
            SetPlayerLastOrientationRetail(&again->GetTransform().rotation.e[0][0]);
        }
    }

    // When the active camera reports it is finished (slot 0x60), either
    // the player ship is gone -- FUN_00471e80 once, latched in +0x09 -- or the camera returns to
    // "player", attached to the player object, and +0xba8 drops.
    {
        CGameCamera* const cam = GetActiveSpaceCamera();
        if (cam != nullptr &&
            cam->IsFinished())
        {
            IObjRW* const player = GetPlayerObjRW();
            if (player == nullptr)
            {
                if (m_PlayerLostHandled == 0)
                {
                    NNExitPostShipLostMessage(); // FUN_00471e80
                    m_PlayerLostHandled = 1;
                }
            }
            else
            {
                SwitchSpaceCameraMode("player", player);
                m_ScriptCameraLatch = 0;
            }
        }
    }

    if (m_LeaveRequested != 0)
        g_SpaceNextState = CLIENT_STATE_MENU;

    // FUN_00425140, only when FUN_00424f30 began the scene.
    if (sceneBegun)
        PresentClientRenderFrame();

    // FUN_00579190 -- the loading screen's timer reset.
    LoadingScreenReset();

    return g_SpaceNextState;
}

// Slot 13: FUN_0054aec0.
void CSpaceApp::Destroy()
{
    // FUN_0054aec0 -- slot 13. No null test on `this`: the client state driver only calls slot
    // 13 on a live state.

    // FUN_00577590 -- drop the space accelerator group the init registered.
    UnregisterAcceleratorGroup("IDR_SPACE");

    // FUN_00576190 on the Event::Handler face -- drop every registration of this handler.
    m_Events.UnregisterAllEvents();

    // FUN_004348b0 on DAT_00667e50 (the engine-instance table).
    ResetEngineInstanceCache();

    // FUN_00435630 -- every character script's reference count back to 0 and a fresh
    // IAnimation2 script for the gf\CharacterInfo.cpp database.
    ResetCharacterScripts();

    // FUN_00549bc0(this, 0, 0) -- deactivate the active camera.
    InstallSpaceCamera(nullptr, false);

    // FUN_00518410 on the first-person camera, the empty OnDisconnect on three others.
    ReleaseSpaceCameraControllerParts();

    HUDElementListShutdown(); // FUN_004c77a0

    // +0xbaa is tested and only then cleared (the compare is on the value before the other two
    // stores).
    m_SpaceReady = 0;        // +0xba9
    m_ScriptCameraLatch = 0; // +0xba8
    if (m_DockingPending != 0)
        m_DockingPending = 0; // +0xbaa
    g_NNScreenUp = false;      // DAT_0067dcc8
    m_DockingActive = 0;  // +0xbab

    // The player's ship CEqObj; when control exclusion 7 is set it is cleared (0).
    CEqObj* const eqObj = PlayerEqObj(CObject::CLASS_SHIP);
    if (eqObj != nullptr && eqObj->IsControlExcluded(7))
        eqObj->SetControlExclusion(0);

    m_CameraReady = 0;

    StarSysLeave(nullptr);

    MouseSetCursor("Arrow", true); // FUN_0041dde0

    CObject::ReleaseAll();

    // FUN_0051fbc0 -- the ZItem heaps and draw queues released.
    SpaceDrawQueueRelease();

    ClientFuseDB::Clear(); // FUN_0052a690

    // FUN_00502aa0 -- the jump-effect descriptors freed.
    JumpEffectDescsClear();

    ClearSolarStarArchShapes(); // FUN_00511010

    // FUN_004fe180 -- virtual-delete every gate tunnel.
    GateTunnelsClear();

    EffectTypeListKillAll(); // FUN_004f73c0

    LightGridReset(); // FUN_005382f0
    // FUN_00538520 -- drop one reference on every GameLight, virtual-delete at zero.
    GameLightReleaseAll();

    GameLightHeapShrink();   // FUN_00537ab0
    LightAnimationFreeAll(); // FUN_00538ab0

    // FUN_004284f0 -- every sound stopped, the live-source leak warning.
    StopAllClientSounds();
    // FUN_0042ad30(1) -- unload the sound arches by category mask.
    UnloadClientSoundArchesByCategory(1);

    AnimDB::Shutdown();

    // FUN_0045a140 (tail jump) -- the NN system teardown.
    NNSystemShutdown();
}

// Slot 9: FUN_0054ab20.
void CSpaceApp::Shutdown()
{
    // FUN_0054ab20 (slot 9).
    StarSysLeaveWithoutPlayer();
    // Slot 13 (FUN_0054aec0). Retail calls it even when the atexit teardown already ran slot 13
    // on the current state.
    Destroy();
    CObject::ReleaseAll();
    // FUN_0051fbc0 (tail jump).
    SpaceDrawQueueRelease();
}
