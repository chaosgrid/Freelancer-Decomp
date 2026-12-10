// The in-flight camera base class (CSpaceCamera), the camera mode dispatcher and the camera
// install.
//
// What is here: the base camera, all twenty interface methods, the mode dispatch and the camera
// install. The eight derived cameras the in-flight controller embeds live in their own files
// (FirstPersonCamera, ThirdPersonCamera, TurretCamera, RearViewCamera, DeathCamera, ScriptCamera,
// StaticCamera, DockingCamera) and are members of the controller CSpaceApp (SpaceApp.h).
//
// Retail: freelancer.exe, the camera base class and Client\space\space.cpp (the mode dispatch,
// the install and the camera accessors).

#include "SpaceCamera.h"
#include "ThirdPersonCamera.h"
#include "FirstPersonCamera.h"
#include "TurretCamera.h"
#include "RearViewCamera.h"
#include "ScriptCamera.h"
#include "StaticCamera.h"
#include "DockingCamera.h"
#include "DeathCamera.h"
#include "Space/SpaceApp.h"
#include "Space/PlayerSpawn.h"
#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Network/ServerConnect.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Common/Mouse.h"
#include "Core/Globals.h"
#include "Core/RenderMgr.h"
#include "Space/PlayerBehavior.h"
#include "Space/Environment/StarSys.h"
#include "Core/Widescreen.h"      // Hor+, not in the original

#include "DACOM/DACOM.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Server/IServerTypes.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// Set to 1 by every SwitchCameraMode() call, including the ones that select nothing. It starts
// at 1; nothing reads it.
unsigned char g_SpaceCameraSwitched = 1;

// Helpers local to this file.
namespace
{
    // The base ctor's literals.
    const double HALF_FOV_X_RADIANS = 0.6108652334660292;
    const float  INVERSE_ASPECT = 0.75f;
    const double RADIANS_TO_DEGREES = 57.29577791868205;
    const float  HALF_FOV_X_DEGREES = 35.0f;
    const float  DEFAULT_ASPECT = 1.3333334f;
    const float  DEFAULT_Z_NEAR = 3.0f;
    const float  DEFAULT_Z_FAR = 250000.0f;
    const float  DEFAULT_HALF_WIDTH = 320.0f;
    const float  DEFAULT_HALF_HEIGHT = 240.0f;

    // SetProperty()'s "fovx" branch: 0.5 (the INI carries the FULL angle) and degrees to
    // radians.
    const double FULL_FOV_TO_HALF = 0.5;
    const float  DEGREES_TO_RADIANS = 0.01745329238474369f;

    // A frustum plane normalised as every projection rebuild does it, at full precision with the
    // same association. No zero guard: one component is always exactly 1.0f.
    void NormalizePlane(Vector* v)
    {
        const double len = sqrt((double)v->x * v->x + (double)v->y * v->y +
                                (double)v->z * v->z);
        const double inv = 1.0 / len;
        v->x = (float)(inv * v->x);
        v->y = (float)(inv * v->y);
        v->z = (float)(inv * v->z);
    }

    // atan times 180 / pi.
    float TangentToDegrees(double tangent)
    {
        return (float)(atan2(tangent, 1.0) * RADIANS_TO_DEGREES);
    }

    // The camera code's lazily acquired 3DMathEngine (Acquire3DMathEngine() on first use).
    CI3DMathEngine* g_CameraMathEngine = nullptr;

    // ---------------------------------------------------------------- mode dispatch state
    // The rest of it lives on the in-flight controller g_SpaceApp (SpaceApp.h), built at static
    // init as the original's is.
    bool         g_LastModeWasScript = false;  // set by SwitchCameraMode()
} // namespace

// The camera for one of SwitchCameraMode()'s names.
CGameCamera* CSpaceApp::CameraForSlot(int slot)
{
    switch (slot)
    {
    case SPACE_CAMERA_FIRST_PERSON: return &g_SpaceApp.m_FirstPerson;
    case SPACE_CAMERA_THIRD_PERSON: return &g_SpaceApp.m_ThirdPerson;
    case SPACE_CAMERA_TURRET:      return &g_SpaceApp.m_Turret;
    case SPACE_CAMERA_REARVIEW:    return &g_SpaceApp.m_RearView;
    case SPACE_CAMERA_SCRIPT:      return &g_SpaceApp.m_Script;
    case SPACE_CAMERA_STATIC:      return &g_SpaceApp.m_Static;
    case SPACE_CAMERA_DOCKING:     return &g_SpaceApp.m_Docking;
    case SPACE_CAMERA_DEATH:       return &g_SpaceApp.m_Death;
    default:                      return nullptr;
    }
}

// The X frustum plane and XScale, as all six rebuilds inline them. XScale is skipped unless
// tanX > 0.0f (less, equal and unordered skip). tanX is the unrounded tangent in five of them
// and the float the "fovy" property stored in the sixth.
void CSpaceCamera::RebuildPlaneX(double tanX)
{
    PlaneX.x = 1.0f;
    PlaneX.y = 0.0f;
    PlaneX.z = (float)tanX;
    NormalizePlane(&PlaneX);
    if (tanX > 0.0)
        XScale = (float)((double)HalfWidth / tanX);
}

// The Y plane and YScale, the same guard. SetFovY() divides by the unrounded tangent; every
// other rebuild by the float it stored.
void CSpaceCamera::RebuildPlaneY(double tanY)
{
    PlaneY.x = 0.0f;
    PlaneY.y = 1.0f;
    PlaneY.z = (float)tanY;
    NormalizePlane(&PlaneY);
    if (tanY > 0.0)
        YScale = (float)(-((double)HalfHeight / tanY));
}

double SpaceCameraHorPlusScale(const CSpaceCamera* cam)
{
    // Inclusive edges, as SetViewport() counts them.
    return WidescreenHorPlusScale((long long)cam->Viewport[2] - cam->Viewport[0] + 1);
}

// Retail: 0x0040f8c0
void CSpaceCamera::SetHalfFovX(float halfFovXDeg)
{
    // A NON-virtual method that owns the whole projection derivation; the ctor and the "fovx"
    // property branch are inlined copies of it, and the CGameCamera ctor calls it directly with
    // 35.0f. X plane / XScale with the unrounded tangent, Y plane / YScale with the stored
    // float.
    this->HalfFovXDeg = halfFovXDeg;

    double tanX = tan((double)halfFovXDeg * (double)DEGREES_TO_RADIANS);
    // Hor+, not in the original: HalfFovXDeg keeps the 4:3 angle, the frustum takes the widened
    // one.
    tanX *= SpaceCameraHorPlusScale(this);
    const double tanY = tanX / (double)Aspect;
    const float tanYStored = (float)tanY;
    FovYDeg = TangentToDegrees(tanY);

    RebuildPlaneX(tanX);
    RebuildPlaneY(tanYStored);
}

// Retail: 0x0040fa10
void CSpaceCamera::SetFovY(float fovYDeg)
{
    // Both plane rebuilds use the UNROUNDED tangents.
    this->FovYDeg = fovYDeg;
    const double tanY = tan((double)fovYDeg * (double)DEGREES_TO_RADIANS);
    const double tanX = tanY * (double)Aspect;
    // Hor+, not in the original: HalfFovXDeg is the 4:3 angle the widened tangent came from
    // (the original stores the angle of that tangent itself).
    HalfFovXDeg = TangentToDegrees(tanX / SpaceCameraHorPlusScale(this));
    RebuildPlaneX(tanX);
    RebuildPlaneY(tanY);
}

// Retail: 0x0040fb60
void CSpaceCamera::SetNearFar(float zNear, float zFar)
{
    // Write ZNear and ZFar. No test of `this`.
    ZNear = zNear;
    ZFar = zFar;
}

// Retail: 0x0040fd60
bool CSpaceCamera::SetViewport(const int* viewRect4)
{
    Viewport[0] = viewRect4[0];
    Viewport[1] = viewRect4[1];
    Viewport[2] = viewRect4[2];
    Viewport[3] = viewRect4[3];

    // Both extents are the difference PLUS ONE (inclusive edges).
    const int width = Viewport[2] - Viewport[0] + 1;
    const int height = Viewport[3] - Viewport[1] + 1;

    // The centre x adds the float half-width, the centre y the unrounded half-height (0.5 is
    // a double).
    const float aspectStored = (float)((double)width / (double)height);
    Aspect = aspectStored;
    const float halfWidthStored = (float)((double)width * 0.5);
    HalfWidth = halfWidthStored;
    const double halfHeight = (double)height * 0.5;
    this->HalfHeight = (float)halfHeight;
    ScreenCenterX = (float)((double)Viewport[0] + halfWidthStored);
    ScreenCenterY = (float)((double)Viewport[1] + halfHeight);

    // Divided by the stored float aspect. X plane / XScale with the unrounded tangent, Y plane /
    // YScale with the stored float.
    double tanX = tan((double)HalfFovXDeg * (double)DEGREES_TO_RADIANS);
    // Hor+, not in the original: the 4:3 angle in HalfFovXDeg widened for the viewport just
    // stored.
    tanX *= SpaceCameraHorPlusScale(this);
    const double tanY = tanX / (double)aspectStored;
    const float tanYStored = (float)tanY;
    FovYDeg = TangentToDegrees(tanY);

    RebuildPlaneX(tanX);
    RebuildPlaneY(tanYStored);
    return true;
}

// Retail: 0x0040fb80
void CSpaceCamera::SetViewportEx(const int* viewRect4, int unusedFlag)
{
    // See the header: the flag really is dead.
    (void)unusedFlag;
    SetViewport(viewRect4);
}

// Retail: 0x0040f150
void CSpaceCamera::Construct()
{
    // No memset: as in the original, exactly the fields below are written, and ScreenCenterX/Y,
    // the viewport and the pad bytes are left as the storage held them -- SetViewport() fills
    // those in.
    for (int index = 0; index < 9; ++index)
    {
        (&WorldXform.rotation.e[0][0])[index] = 0.0f;
        (&ViewXform.rotation.e[0][0])[index] = 0.0f;
    }
    WorldXform.rotation.e[0][0] = 1.0f;
    WorldXform.rotation.e[1][1] = 1.0f;
    WorldXform.rotation.e[2][2] = 1.0f;
    ViewXform.rotation.e[0][0] = 1.0f;
    ViewXform.rotation.e[1][1] = 1.0f;
    ViewXform.rotation.e[2][2] = 1.0f;
    WorldXform.translation = {0.0f, 0.0f, 0.0f};
    ViewXform.translation = {0.0f, 0.0f, 0.0f};

    ViewDirty = 1;
    Cut = 0;

    Aspect = DEFAULT_ASPECT;
    HalfWidth = DEFAULT_HALF_WIDTH;
    ZNear = DEFAULT_Z_NEAR;
    HalfHeight = DEFAULT_HALF_HEIGHT;
    ZFar = DEFAULT_Z_FAR;
    HalfFovXDeg = HALF_FOV_X_DEGREES;

    // X plane and XScale against the unrounded tangent; the Y plane and YScale against the
    // skew rounded to a float.
    const double tanX = tan(HALF_FOV_X_RADIANS);
    const double skew = (double)INVERSE_ASPECT * tanX;
    const float skewStored = (float)skew;
    FovYDeg = TangentToDegrees(skew);
    RebuildPlaneX(tanX);
    RebuildPlaneY(skewStored);
}

const float SPACE_CAMERA_CUT_COSINE = 0.95f;

bool SpaceCameraIsHardCut(const float* oldOrientation, const float* newOrientation,
                          bool hadNoPreviousCamera)
{
    // The dot of the two column-2 axes, with the original's association.
    const double dot =
        ((double)newOrientation[8] * oldOrientation[8] +
         (double)newOrientation[5] * oldOrientation[5]) +
        (double)newOrientation[2] * oldOrientation[2];

    // A strict, ORDERED "less than": equal does not cut, and neither does an unordered compare
    // (a NaN in either matrix).
    if (dot < (double)SPACE_CAMERA_CUT_COSINE)
        return true;

    // No camera at all before this one always counts as a cut, whatever the dot said.
    return hadNoPreviousCamera;
}

// Retail: 0x00549bc0
void CSpaceApp::InstallCamera(CGameCamera* newCam, bool force)
{
    if (g_SpaceApp.m_ActiveCamera == newCam && !force)
        return;

    // The outgoing camera's transform, read BEFORE anything is torn down; without one an
    // identity. Only the 3x3 part is read again, by the cut test.
    Transform saved;
    if (g_SpaceApp.m_ActiveCamera != nullptr)
        saved = AsCamera(g_SpaceApp.m_ActiveCamera)->GetTransform();
    else
        TransformSetIdentity(saved);

    // Deactivate(); SetClientSoundListenerObject(nullptr) drops the sound listener.
    bool wasNone = false;
    if (g_SpaceApp.m_ActiveCamera != nullptr)
    {
        g_SpaceApp.m_ActiveCamera->Deactivate();
        g_SpaceApp.m_ActiveCamera = nullptr;
        SetClientSoundListenerObject(nullptr);
    }
    else
    {
        wasNone = true;
    }

    if (newCam != nullptr)
    {
        // The game window's client rect as an inclusive view rect.
        RECT client;
        GetClientRect(g_ClientGlobals.Window, &client);
        int view[4];
        view[0] = 0;
        view[1] = 0;
        view[2] = client.right - 1;
        view[3] = client.bottom - 1;

        // Attach(); the result is not read.
        newCam->Attach(GetPlayerObjRW());

        // Activate() with that rect when both extents are positive (signed), else with the
        // surface's. The result is not read.
        if (view[2] <= 0 || view[3] <= 0)
        {
            view[2] = (int)g_RenderSurfaceWidth - 1;
            view[3] = (int)g_RenderSurfaceHeight - 1;
        }
        newCam->Activate(view);

        // The fog colour at the camera's position becomes the clear colour (colour and depth
        // clear), then Clear() clears now. Every camera the controller installs is a
        // CGameCamera.
        unsigned char fog[4];
        StarSysGetFogColor(AsCamera(newCam)->GetPosition(), fog);
        CGameCamera* const game = newCam;
        game->SetClearColor(fog);
        game->SetFlags(GAME_CAMERA_CLEAR_COLOUR | GAME_CAMERA_CLEAR_DEPTH);
        game->Clear();
    }

    g_SpaceApp.m_ActiveCamera = newCam;
    SetClientSoundListenerObject(newCam);

    Transform current;
    if (newCam != nullptr)
        current = AsCamera(newCam)->GetTransform();
    else
        TransformSetIdentity(current);

    // A cut raises Cut on the active camera, re-read from the controller -- null after a
    // switch to nothing, so no flag then.
    if (SpaceCameraIsHardCut(&saved.rotation.e[0][0], &current.rotation.e[0][0], wasNone) &&
        g_SpaceApp.m_ActiveCamera != nullptr)
        g_SpaceApp.m_ActiveCamera->RaiseCut();
}

bool CSpaceApp::LoadCockpitCameras(const char* cockpitINIPath)
{
    // The in-flight init hands the SAME path to all four cockpit cameras, in this order. The
    // original ignores every return value; here they are folded into one result, which its one
    // caller ignores (CockpitLoad.cpp).
    bool ok = true;
    g_SpaceApp.m_FirstPerson.Load(cockpitINIPath);
    ok = g_SpaceApp.m_ThirdPerson.Load(cockpitINIPath) && ok;
    ok = g_SpaceApp.m_Turret.Load(cockpitINIPath) && ok;
    ok = g_SpaceApp.m_RearView.Load(cockpitINIPath) && ok;
    return ok;
}

// Retail: 0x00549e70
CGameCamera* CSpaceApp::SwitchCameraMode(const char* modeName, IObjRW* attachTarget)
{
    // The name is copied into a 0x20-byte buffer first, so a name longer than 31 characters is
    // silently truncated before the comparisons, as in the original; the truncation decides
    // which mode a long string lands in.
    char name[0x20];
    name[0] = 0;
    if (modeName != nullptr)
    {
        unsigned i = 0;
        while (i + 1 < sizeof(name) && modeName[i] != 0)
        {
            name[i] = modeName[i];
            ++i;
        }
        name[i] = 0;
    }

    // Set unconditionally, before any name test.
    g_SpaceCameraSwitched = 1;

    g_LastModeWasScript = false;

    int selected = -1;
    bool crosshair = false;

    if (strcmp(name, "player") == 0)
    {
        // The rear and turret views are closed (here and in the next two branches).
        CloseRearAndTurretViewsForDocking();
        if (g_SpaceApp.m_PlayerPreference == 0)
            selected = SPACE_CAMERA_FIRST_PERSON;
        else if (g_SpaceApp.m_PlayerPreference == 1)
            selected = SPACE_CAMERA_THIRD_PERSON;
        // Any other stored value selects nothing at all, but still reaches the crosshair branch.
        crosshair = true;
    }
    else if (strcmp(name, "first_person") == 0)
    {
        CloseRearAndTurretViewsForDocking();
        g_SpaceApp.m_PlayerPreference = 0;
        selected = SPACE_CAMERA_FIRST_PERSON;
        crosshair = true;
    }
    else if (strcmp(name, "third_person") == 0)
    {
        CloseRearAndTurretViewsForDocking();
        g_SpaceApp.m_PlayerPreference = 1;
        selected = SPACE_CAMERA_THIRD_PERSON;
        crosshair = true;
    }
    else if (strcmp(name, "turret") == 0)
    {
        selected = SPACE_CAMERA_TURRET;
        crosshair = true;
    }
    else if (strcmp(name, "rearview") == 0)
    {
        selected = SPACE_CAMERA_REARVIEW;
        crosshair = true;
    }
    else if (strcmp(name, "death") == 0)
    {
        selected = SPACE_CAMERA_DEATH;
    }
    else if (strcmp(name, "script") == 0)
    {
        g_LastModeWasScript = true;
        selected = SPACE_CAMERA_SCRIPT;
    }
    else if (strcmp(name, "static") == 0)
    {
        selected = SPACE_CAMERA_STATIC;
    }
    else if (strcmp(name, "docking") == 0)
    {
        selected = SPACE_CAMERA_DOCKING;
    }
    else
    {
        // Unknown name: returns immediately without even touching the cursor.
        return nullptr;
    }

    if (crosshair)
    {
        // The five piloting modes select the "Cross" cursor and turn the software-cursor draw
        // latch on. Reached even when "player" selected nothing.
        MouseSetCursor("Cross", true);
        SetClientMouseCursorDrawFlag(1);
    }
    else
    {
        // The four cinematic modes only turn the latch off.
        SetClientMouseCursorDrawFlag(0);
    }

    // "player" with a stored preference other than 0/1 installs nothing and returns null.
    if (selected < 0)
        return nullptr;

    CGameCamera* cam = CameraForSlot(selected);

    // The "script" flag is the force argument.
    InstallCamera(cam, g_LastModeWasScript);

    if (attachTarget != nullptr)
    {
        // The SELECTED camera's Attach(). Every camera CSpaceApp::CameraForSlot hands out is a
        // CGameCamera. The result is discarded.
        cam->Attach(attachTarget);
    }

    return cam;
}

void CSpaceApp::ReleaseCameraParts()
{
    // Only the first-person camera has a mesh to release.
    g_SpaceApp.m_FirstPerson.ReleaseMesh();
    // The original's calls on the third-person, turret and rear-view cameras reach an empty
    // function.
}

CGameCamera* CSpaceApp::GetActiveCamera()
{
    return g_SpaceApp.m_ActiveCamera;
}

// Retail: 0x0054bd50
void CSpaceApp::RaiseActiveCameraCut()
{
    if (g_SpaceApp.m_ActiveCamera != nullptr)
        g_SpaceApp.m_ActiveCamera->RaiseCut();
}

bool CSpaceApp::IsCameraControllerReady()
{
    // m_CameraReady is written only by the space init and teardown, both in SpaceApp.cpp.
    return g_SpaceApp.m_CameraReady != 0;
}

// Retail: 0x0054bcb0
bool SpaceSendCommand(SpaceCommand* command)
{
    // m_CameraReady is the "controller exists" byte.
    if (!CSpaceApp::IsCameraControllerReady())
        return false;

    // The active camera is read again before every use, as in the original.
    CGameCamera* camera = CSpaceApp::GetActiveCamera();
    if (camera != nullptr)
    {
        // HandleCommand70(); the result is ignored, but a record whose id it cleared to 0 is
        // consumed.
        camera->HandleCommand70(command);
        if (command->ID == 0)
            return true;

        // HandleCommand74(); non-zero consumes the record.
        camera = CSpaceApp::GetActiveCamera();
        if (camera->HandleCommand74(command) != 0)
            return true;

        camera = CSpaceApp::GetActiveCamera();
    }

    // Ids up to USER_EVENTS stop here, unconsumed.
    if (command->ID <= (int)USER_EVENTS)
        return false;

    if (camera == nullptr)
        return true;

    // The camera's watched object, when it is a ship, gets the record through HandleEquipMsg(),
    // result ignored.
    CClientGameobj* const object = static_cast<CClientGameobj*>(WatchedObject(camera->GetWatched()));
    // ClientGameobjKind::SHIP is the ship bucket: the object is a CClientShipGameobj, whose
    // HandleEquipMsg() overrides CClientEquippedObj's.
    if (object != nullptr && object->GetManagerKind() == ClientGameobjKind::SHIP)
        static_cast<CClientShipGameobj*>(object)->HandleEquipMsg(command);

    // Every path past the id test answers true.
    return true;
}

bool SpaceSendSetTarget(unsigned objectID, unsigned subObjectID)
{
    SpaceCommand command = {};
    command.ID = USER_SET_TARGET;
    command.ObjectID = objectID;
    command.SubObjectID = subObjectID;
    command.PostedFlag = 1;
    return SpaceSendCommand(&command);
}

bool SpaceSendActivateItem(unsigned short equipID, ActivateSubOp subOp)
{
    SpaceCommand command = {};
    command.ID = USER_ACTIVATE_ITEM;
    command.EquipID = equipID;
    command.ActivateSubOp = subOp;
    command.PostedFlag = 1;
    return SpaceSendCommand(&command);
}

// Retail: 0x0054bd40
bool CSpaceApp::IsInitInProgress()
{
    // m_InitInProgress is written only by the space init.
    return g_SpaceApp.m_InitInProgress != 0;
}

// Retail: 0x0054bc30
CGameCamera* GetFirstPersonSpaceCamera()
{
    return CSpaceApp::CameraForSlot(SPACE_CAMERA_FIRST_PERSON);
}

// Retail: 0x0054bc40
CGameCamera* GetThirdPersonSpaceCamera()
{
    return CSpaceApp::CameraForSlot(SPACE_CAMERA_THIRD_PERSON);
}

// Retail: 0x0054bc50
CGameCamera* GetTurretSpaceCamera()
{
    return CSpaceApp::CameraForSlot(SPACE_CAMERA_TURRET);
}

// Retail: 0x0054bc80
bool IsFirstPersonCameraCurrent()
{
    // Whether the sound listener is the first-person camera. No null test, as in the original.
    return GetClientSoundListenerObject() ==
           static_cast<ICamera*>(CSpaceApp::CameraForSlot(SPACE_CAMERA_FIRST_PERSON));
}

// Retail: 0x0054bca0
bool CSpaceApp::IsDockingCameraCurrent()
{
    // The same against the docking camera. No null test, as in the original.
    return GetClientSoundListenerObject() == static_cast<ICamera*>(&g_SpaceApp.m_Docking);
}

void NotifyCinematicView(bool active)
{
    IObjRW* const ship = GetPlayerObjRW();
    if (ship == nullptr)
        return;

    // The local server interface is used with no null test.
    const unsigned connection = GetPlayerConnectionID();
    const unsigned shipID = ship->GetID();
    GetLocalServerInterface()
        ->SPRequestInvincibility(shipID, active, INVINCIBILITY_CAMERA, connection);
}

// Retail: 0x0054bb90
void CSpaceApp::SetDockingCameraTransform(const Transform* csys)
{
    // The docking camera's transform and view-dirty byte are written BEFORE the guard, so they
    // land even when no controller exists.
    CSpaceCamera* const docking = &g_SpaceApp.m_Docking;
    docking->WorldXform.rotation = csys->rotation;
    docking->WorldXform.translation = csys->translation;
    docking->MarkViewDirty();

    // m_CameraReady, the "controller exists" byte.
    if (g_SpaceApp.m_CameraReady)
        SwitchCameraMode("docking", nullptr);
}

// Retail: 0x0054bbd0
void CSpaceApp::BeginDockingCameraSequence(float seconds)
{
    // The active camera must be the docking camera, or an error is logged -- and it is armed
    // anyway.
    if (g_SpaceApp.m_ActiveCamera != &g_SpaceApp.m_Docking)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Client\\space\\space.cpp", 0x8ad,
              "static docking camera must be the active camera before setting the fade out "
              "timer");
    }
    g_SpaceApp.m_Docking.BeginSequence(seconds);
}

// Retail: 0x0054bb10
void CSpaceApp::SetupScriptCamera(IObjRW* object, const Transform* transform, const char* scriptName)
{
    // CScriptCamera::Setup() with the arguments reordered, before the guard like
    // SetDockingCameraTransform().
    g_SpaceApp.m_Script.Setup(scriptName, object, transform);

    if (g_SpaceApp.m_CameraReady)
        SwitchCameraMode("script", nullptr);

    // Raised on both paths. The frame and the teardown drop it.
    g_SpaceApp.m_ScriptCameraLatch = 1;
}

// Retail: 0x0054bc90
bool CSpaceApp::GetScriptCameraLatch()
{
    return g_SpaceApp.m_ScriptCameraLatch != 0;
}

// Retail: 0x0054bc10
void CSpaceApp::RequestCameraMode(const char* modeName)
{
    if (!g_SpaceApp.m_CameraReady)
        return;
    SwitchCameraMode(modeName, nullptr);
}

// Retail: 0x0040f350
Genresult DACOM_API CSpaceCamera::QueryInterface(char const* iid, void** out)
{
    // No null test.
    *out = nullptr;
    return -1;
}

// Retail: 0x0040f360
unsigned long DACOM_API CSpaceCamera::AddRef()
{
    // The same function as Release() in the original.
    return 1;
}

unsigned long DACOM_API CSpaceCamera::Release()
{
    return 1;
}

// Retail: 0x0040f370
const Vector* DACOM_API CSpaceCamera::GetPosition()
{
    return &this->WorldXform.translation;
}

// Retail: 0x0040f380
const Matrix* DACOM_API CSpaceCamera::GetOrientation()
{
    return &this->WorldXform.rotation;
}

// Retail: 0x0040f470
int const* DACOM_API CSpaceCamera::GetViewport()
{
    return Viewport;
}

// Retail: 0x0040f480
float DACOM_API CSpaceCamera::GetHalfFovXDeg()
{ return HalfFovXDeg; }

// Retail: 0x0040f490
float DACOM_API CSpaceCamera::GetFovYDeg()
{ return FovYDeg; }

// Retail: 0x0040f4a0
float DACOM_API CSpaceCamera::GetZNear()
{ return ZNear; }

// Retail: 0x0040f4b0
float DACOM_API CSpaceCamera::GetZFar()
{ return ZFar; }

// Retail: 0x0040f4c0
float DACOM_API CSpaceCamera::GetAspect()
{ return Aspect; }

// Retail: 0x0040f4d0
double DACOM_API CSpaceCamera::GetXScaleOverNear()
{
    return (double)XScale / ZNear;
}

// Retail: 0x0040f4e0
double DACOM_API CSpaceCamera::GetYScaleOverNear()
{
    return (double)YScale / ZNear;
}

// Retail: 0x0040ff50
int DACOM_API CSpaceCamera::Project(float* outX, float* outY, float* outZ, const Vector* world)
{
    if (g_CameraMathEngine == nullptr)
        g_CameraMathEngine = Acquire3DMathEngine();
    Vector local;
    g_CameraMathEngine->InverseTransform(local, WorldXform,
                                         *world);

    // Only -ZNear >= z (ordered) projects; a point exactly on the near plane does.
    if (!(-ZNear >= local.z))
        return 0;

    // invZ stays unrounded; each coordinate is rounded once.
    const double invZ = -1.0 / (double)local.z;
    *outX = (float)((double)local.x * XScale * invZ +
                               ScreenCenterX);
    *outY = (float)((double)local.y * YScale * invZ +
                               ScreenCenterY);
    *outZ = -local.z;
    return 1;
}

// Retail: 0x0040f520
void DACOM_API CSpaceCamera::Unproject(Vector* outDir, float screenX, float screenY)
{
    // Screen point -> a direction in world space.
    Vector local;
    local.x = (screenX - ScreenCenterX) * (ZNear / XScale);
    local.y = (screenY - ScreenCenterY) * (ZNear / YScale);
    local.z = -ZNear;
    Matrix rotation;
    rotation = this->WorldXform.rotation;
    if (g_CameraMathEngine == nullptr)
        g_CameraMathEngine = Acquire3DMathEngine();
    Vector dir;
    g_CameraMathEngine->TransformMatrix(dir, rotation, local);
    outDir->x = dir.x;
    outDir->y = dir.y;
    outDir->z = dir.z;
}

// Retail: 0x0040ffe0
int DACOM_API CSpaceCamera::ClassifySphere(const Vector* center, float radius)
{
    // Classifies a sphere against the frustum and returns a CODE, not a boolean: 1 = outside,
    // 3 = straddling a plane, 4 = fully inside. The result starts at 4 and is knocked down to 3
    // by any plane the sphere crosses; any plane it is fully outside of returns 1 immediately.
    //
    // The camera looks down -Z, so the distance along the view axis is -z, and the sphere
    // spans [-z - radius, -z + radius].
    const float nearEdge = -center->z - radius;
    const float farEdge = radius - center->z;

    int result = SPHERE_INSIDE;

    if (farEdge < ZNear)
        return SPHERE_OUTSIDE;
    if (nearEdge < ZNear)
        result = SPHERE_STRADDLING;

    // The left/right pair, folded into one test by taking |x|. The distance is never rounded
    // to float.
    const double distX = (double)fabsf(center->x) * PlaneX.x +
                         (double)PlaneX.z * center->z;
    if (distX > radius)
        return SPHERE_OUTSIDE;
    if (distX > -radius)
        result = SPHERE_STRADDLING;

    // The top/bottom pair, same shape.
    const double distY = (double)fabsf(center->y) * PlaneY.y +
                         (double)PlaneY.z * center->z;
    if (distY > radius)
        return SPHERE_OUTSIDE;
    if (distY > -radius)
        result = SPHERE_STRADDLING;

    if (nearEdge > ZFar)
        return SPHERE_OUTSIDE;
    if (farEdge > ZFar)
        result = SPHERE_STRADDLING;

    return result;
}

// Retail: 0x0040f390
const Transform* DACOM_API CSpaceCamera::GetViewTransform()
{
    // Lazily rebuilds the cached view transform {transpose(World), -R^T * p}.
    if (ViewDirty == 0)
        return &ViewXform;

    if (g_CameraMathEngine == nullptr)
        g_CameraMathEngine = Acquire3DMathEngine();
    Vector out;
    g_CameraMathEngine->TransposeTransform(out, this->WorldXform.rotation,
                                           this->WorldXform.translation);

    const float* r = &this->WorldXform.rotation.e[0][0];
    float* v = &this->ViewXform.rotation.e[0][0];
    v[0] = r[0]; v[1] = r[3]; v[2] = r[6];
    v[3] = r[1]; v[4] = r[4]; v[5] = r[7];
    v[6] = r[2]; v[7] = r[5]; v[8] = r[8];
    this->ViewXform.translation.x = -out.x;
    this->ViewXform.translation.y = -out.y;
    this->ViewXform.translation.z = -out.z;

    ViewDirty = 0;
    return &ViewXform;
}

// Retail: 0x0040f4f0
int DACOM_API CSpaceCamera::ProjectVec(Vector* outXYZ, const Vector* world)
{
    // Project() through the virtual call.
    return Project(&outXYZ->x, &outXYZ->y, &outXYZ->z, world);
}

// Retail: 0x0040f5d0
void CSpaceCamera::GetVelocity(Vector* out)
{
    out->x = 0.0f;
    out->y = 0.0f;
    out->z = 0.0f;
}

// The base SetProperty ("fovx" / "fovy" / "znear" / "zfar"; nonzero when the key was one of
// them). CGameCamera::SetProperty calls this body directly, not through the virtual call.
// Retail: 0x0040f5f0
int CSpaceCamera::SetProperty(char const* key, char const* value)
{
    // No null checks: the key goes straight to stricmp.
    if (_stricmp(key, "fovx") == 0)
    {
        // The INI carries the FULL angle. The tangent is taken of the unrounded half-angle;
        // the X plane and XScale use the unrounded tangent, the Y plane and YScale the
        // stored float.
        const double halfFovX = atof(value) * FULL_FOV_TO_HALF;
        HalfFovXDeg = (float)halfFovX;
        double tanX = tan(halfFovX * (double)DEGREES_TO_RADIANS);
        // Hor+, not in the original: HalfFovXDeg keeps the 4:3 angle, the frustum takes the
        // widened one.
        tanX *= SpaceCameraHorPlusScale(this);
        const double tanY = tanX / (double)Aspect;
        const float tanYStored = (float)tanY;
        FovYDeg = TangentToDegrees(tanY);
        RebuildPlaneX(tanX);
        RebuildPlaneY(tanYStored);
        // ViewDirty is NOT raised here: changing the projection does not invalidate the cached
        // VIEW matrix.
        return 1;
    }

    if (_stricmp(key, "fovy") == 0)
    {
        // The mirror image of "fovx". This branch alone compares and divides with the
        // STORED floats for both XScale and YScale.
        const double fovY = atof(value) * FULL_FOV_TO_HALF;
        FovYDeg = (float)fovY;
        const double tanY = tan(fovY * (double)DEGREES_TO_RADIANS);
        const float tanYStored = (float)tanY;
        const double tanX = tanY * (double)Aspect;
        const float tanXStored = (float)tanX;
        // Hor+, not in the original: HalfFovXDeg is the 4:3 angle the widened tangent came
        // from (the original stores the angle of that tangent itself).
        HalfFovXDeg = TangentToDegrees(tanX / SpaceCameraHorPlusScale(this));
        RebuildPlaneX(tanXStored);
        RebuildPlaneY(tanYStored);
        return 1;
    }

    // No rebuild: neither near nor far takes part in the plane maths.
    if (_stricmp(key, "znear") == 0)
    {
        ZNear = (float)atof(value);
        return 1;
    }
    if (_stricmp(key, "zfar") == 0)
    {
        ZFar = (float)atof(value);
        return 1;
    }

    return 0;
}

// Retail: 0x004bdd40
void CSpaceCamera::ScreenToNearPlane(Vector& out, float screenX, float screenY) const
{
    // Each product is rounded to float.
    double const nearValue = (double)ZNear;
    out.x = (float)(((double)screenX - ScreenCenterX) * (nearValue / XScale));
    out.y = (float)(((double)screenY - ScreenCenterY) * (nearValue / YScale));
    out.z = (float)(-nearValue);
}

void CSpaceCamera::ShearView(double shear)
{
    // Not in the original (the widescreen HUD shift).
    for (int column = 0; column < 3; ++column)
    {
        ViewXform.rotation.e[0][column] = (float)((double)ViewXform.rotation.e[0][column] -
                                                    shear * (double)ViewXform.rotation.e[2][column]);
    }
    ViewXform.translation.x = (float)((double)ViewXform.translation.x -
                                        shear * (double)ViewXform.translation.z);
}
