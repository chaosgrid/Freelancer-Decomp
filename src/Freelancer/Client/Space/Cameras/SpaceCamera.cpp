// The in-flight camera base class (CSpaceCamera), the camera mode dispatcher and the camera
// install.
//
// What is here: the object layout, all twenty interface slots, the mode dispatch and the camera
// install. The eight derived cameras retail embeds in the in-flight controller at
// +0x00c / +0x1b0 / +0x3c8 / +0x500 / +0x60c / +0x760 / +0x9a4 / +0xa9c live in their own files
// (FirstPersonCamera, ThirdPersonCamera, TurretCamera, RearViewCamera, DeathCamera, ScriptCamera,
// StaticCamera, DockingCamera) and are members of the controller CSpaceApp (SpaceApp.h).
//
// Retail: freelancer.exe, the camera base class (ctor 0x0040f150, vtable 0x005c8944) and
// Client\space\space.cpp (the mode dispatch, the install and the camera accessors).

#include "SpaceCamera.h"
#include "ThirdPersonCamera.h"
#include "FirstPersonCamera.h"
#include "TurretCamera.h"
#include "RearViewCamera.h"
#include "ScriptCamera.h"
#include "StaticCamera.h"
#include "DockingCamera.h"
#include "DeathCamera.h"
#include "Space/SpaceApp.h"       // g_SpaceApp (DAT_00678b98)
#include "Space/PlayerSpawn.h"
#include "Space/Objects/GameObj.h" // CloseRearAndTurretViewsForDocking (FUN_00549e30)
#include "Space/Objects/ClientShipGameobj.h" // CClientShipGameobj::HandleEquipMsg (SpaceSendCommand)
#include "Network/ServerConnect.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Common/Mouse.h"
#include "Core/Globals.h"         // g_Client.window (DAT_0067eca0)
#include "Core/RenderMgr.h"       // g_RenderSurfaceWidth/Height
#include "Space/PlayerBehavior.h" // GetPlayerObjRW (the DAT_00679744 - 8 read, FUN_0054baf0)
#include "Space/Environment/StarSys.h"        // StarSysGetFogColor (FUN_005552e0)
#include "Core/Widescreen.h"      // port-only (Hor+)

#include "DACOM/DACOM.h"
#include "Common/Csys.h"     // Acquire3DMathEngine (FUN_005b73e0)
#include "Common/IObjInspectImpl.h"    // IObjRW (NotifyCinematicView)
#include "Server/Pub.h"
#include "Server/IServer.h" // IServer::SPRequestInvincibility (DAT_0067ecd0 slot 57)
#include "Server/IServerTypes.h"
#include "X86Math/X86Math.h"         // CI3DMathEngine::InverseTransform (slot 0x3c)

#include <math.h>
#include <stdlib.h>
#include <string.h>

// The in-flight controller SpaceApp is built by its ctor FUN_00549300.

// DAT_00614028 -- set to 1 by every FUN_00549e70 call, including the ones that select nothing.
// .data ships 1; nothing in the PE reads it.
unsigned char g_SpaceCameraSwitched = 1;

// Helpers local to this file.
namespace
{
    // The base ctor's literals.
    const double HALF_FOV_X_RADIANS = 0.6108652334660292; // DAT_005c8938
    const float  INVERSE_ASPECT = 0.75f;                // DAT_005c8930
    const double RADIANS_TO_DEGREES = 57.29577791868205; // DAT_005c8928
    const float  HALF_FOV_X_DEGREES = 35.0f;
    const float  DEFAULT_ASPECT = 1.3333334f;
    const float  DEFAULT_Z_NEAR = 3.0f;                  // DAT_00610530
    const float  DEFAULT_Z_FAR = 250000.0f;              // DAT_00610534
    const float  DEFAULT_HALF_WIDTH = 320.0f;
    const float  DEFAULT_HALF_HEIGHT = 240.0f;

    // FUN_0040f5f0's "fovx" branch: DAT_005c75e8 = 0.5 (the INI carries the FULL angle) and
    // DAT_005c77f4 = 0.01745329238474369f (degrees to radians).
    const double FULL_FOV_TO_HALF = 0.5;
    const float  DEGREES_TO_RADIANS = 0.01745329238474369f;

    // A frustum plane normalised as every projection rebuild does it (FUN_00410190, or its body
    // inlined), at full precision with the same association. No zero guard: one component is
    // always exactly 1.0f.
    void NormalizePlane(Vector* v)
    {
        const double len = sqrt((double)v->x * v->x + (double)v->y * v->y +
                                (double)v->z * v->z);
        const double inv = 1.0 / len;
        v->x = (float)(inv * v->x);
        v->y = (float)(inv * v->y);
        v->z = (float)(inv * v->z);
    }

    // atan times DAT_005c8928 (180 / PI).
    float TangentToDegrees(double tangent)
    {
        return (float)(atan2(tangent, 1.0) * RADIANS_TO_DEGREES);
    }

    // DAT_006164d8 -- the camera code's lazily acquired 3DMathEngine (FUN_005b73e0 on first use).
    CI3DMathEngine* g_CameraMathEngine = nullptr;

    // ---------------------------------------------------------------- mode dispatch state
    // Retail carries all of it on the in-flight controller SpaceApp (DAT_00678b98, the `this`
    // of FUN_00549e70 / FUN_00549bc0): the eight cameras at +0x00c .. retail +0xa9c, the active camera
    // at retail +0xba0, the preference at retail +0xba4, the bytes at +0x08 / +0x0b / retail +0xba8. The port's
    // object is g_SpaceApp (SpaceApp.h), built at static init as retail's is.
    bool         g_LastModeWasScript = false;  // FUN_00549e70's local_28
} // namespace

// The camera for one of FUN_00549e70's names.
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

// The X frustum plane and m_XScale, as all six rebuilds inline them. m_XScale is skipped unless
// TanX > 0.0f (DAT_005c7474; less, equal and unordered skip). TanX is the unrounded tangent
// in five of them and the float the "fovy" property stored in the sixth.
void CSpaceCamera::RebuildPlaneX(double tanX)
{
    m_PlaneX.x = 1.0f;
    m_PlaneX.y = 0.0f;
    m_PlaneX.z = (float)tanX;
    NormalizePlane(&m_PlaneX);
    if (tanX > 0.0)
        m_XScale = (float)((double)m_HalfWidth / tanX);
}

// The Y plane and YScale, the same guard. FUN_0040fa10 divides by the unrounded tangent;
// every other rebuild by the float it stored.
void CSpaceCamera::RebuildPlaneY(double tanY)
{
    m_PlaneY.x = 0.0f;
    m_PlaneY.y = 1.0f;
    m_PlaneY.z = (float)tanY;
    NormalizePlane(&m_PlaneY);
    if (tanY > 0.0)
        m_YScale = (float)(-((double)m_HalfHeight / tanY));
}

double SpaceCameraHorPlusScale(const CSpaceCamera* cam)
{
    // Inclusive edges, as FUN_0040fd60 counts them.
    return WidescreenHorPlusScale((long long)cam->GetStoredViewport()[2] - cam->GetStoredViewport()[0] + 1);
}

void CSpaceCamera::SetHalfFovX(float halfFovXDeg)
{
    // FUN_0040f8c0. A NON-virtual method (RET 4) that owns the whole projection derivation;
    // the ctor and the "fovx" property branch are inlined copies of it, and the GameCamera ctor
    // calls it directly with 35.0f. X plane / m_XScale with the unrounded tangent, Y plane /
    // YScale with the stored float.
    this->m_HalfFovXDeg = halfFovXDeg;

    double tanX = tan((double)halfFovXDeg * (double)DEGREES_TO_RADIANS);
    // Port-only Hor+: +0x98 keeps the 4:3 angle, the frustum takes the widened one.
    tanX *= SpaceCameraHorPlusScale(this);
    const double tanY = tanX / (double)m_Aspect;
    const float tanYStored = (float)tanY;
    m_FovYDeg = TangentToDegrees(tanY);

    RebuildPlaneX(tanX);
    RebuildPlaneY(tanYStored);
}

void CSpaceCamera::SetFovY(float fovYDeg)
{
    // FUN_0040fa10. Both plane rebuilds use the UNROUNDED tangents.
    this->m_FovYDeg = fovYDeg;
    const double tanY = tan((double)fovYDeg * (double)DEGREES_TO_RADIANS);
    const double tanX = tanY * (double)m_Aspect;
    // Port-only Hor+: +0x98 is the 4:3 angle the widened tangent came from (retail: the angle
    // of that tangent itself).
    m_HalfFovXDeg = TangentToDegrees(tanX / SpaceCameraHorPlusScale(this));
    RebuildPlaneX(tanX);
    RebuildPlaneY(tanY);
}

void CSpaceCamera::SetNearFar(float zNear, float zFar)
{
    // FUN_0040fb60 -- write ZNear (+0xa4) and ZFar (+0xa8). No test of `this`.
    m_ZNear = zNear;
    m_ZFar = zFar;
}

bool CSpaceCamera::SetViewport(const int* viewRect4)
{
    // FUN_0040fd60 (thiscall, RET 4).
    m_Viewport[0] = viewRect4[0];
    m_Viewport[1] = viewRect4[1];
    m_Viewport[2] = viewRect4[2];
    m_Viewport[3] = viewRect4[3];

    // Both extents are the difference PLUS ONE (inclusive edges).
    const int width = m_Viewport[2] - m_Viewport[0] + 1;
    const int height = m_Viewport[3] - m_Viewport[1] + 1;

    // The centre x adds the float half-width, the centre y the unrounded half-height (0.5 is
    // the double DAT_005c75e8).
    const float aspectStored = (float)((double)width / (double)height);
    m_Aspect = aspectStored;
    const float halfWidthStored = (float)((double)width * 0.5);
    m_HalfWidth = halfWidthStored;
    const double halfHeight = (double)height * 0.5;
    this->m_HalfHeight = (float)halfHeight;
    m_ScreenCenterX = (float)((double)m_Viewport[0] + halfWidthStored);
    m_ScreenCenterY = (float)((double)m_Viewport[1] + halfHeight);

    // Divided by the stored float aspect. X plane / m_XScale with the unrounded tangent, Y plane /
    // YScale with the stored float.
    double tanX = tan((double)m_HalfFovXDeg * (double)DEGREES_TO_RADIANS);
    // Port-only Hor+: the 4:3 angle at +0x98 widened for the viewport just stored.
    tanX *= SpaceCameraHorPlusScale(this);
    const double tanY = tanX / (double)aspectStored;
    const float tanYStored = (float)tanY;
    m_FovYDeg = TangentToDegrees(tanY);

    RebuildPlaneX(tanX);
    RebuildPlaneY(tanYStored);
    return true;
}

void CSpaceCamera::SetViewportEx(const int* viewRect4, int unusedFlag)
{
    // FUN_0040fb80. See the header: the flag really is dead in the shipped build.
    (void)unusedFlag;
    SetViewport(viewRect4);
}

void CSpaceCamera::Construct()
{
    // FUN_0040f150. No memset: retail writes exactly the fields below and leaves m_ScreenCenterX/Y
    // (+0x68/+0x6c), the viewport (+0xac..+0xbb) and the pad bytes (+0x35..+0x37,
    // +0xbd..+0xbf) as the storage held them -- SetViewport (FUN_0040fd60) fills those in.
    for (int index = 0; index < 9; ++index)
    {
        (&m_World.e[0][0])[index] = 0.0f;
        (&m_View.e[0][0])[index] = 0.0f;
    }
    m_World.e[0][0] = 1.0f;
    m_World.e[1][1] = 1.0f;
    m_World.e[2][2] = 1.0f;
    m_View.e[0][0] = 1.0f;
    m_View.e[1][1] = 1.0f;
    m_View.e[2][2] = 1.0f;
    m_WorldPos = {0.0f, 0.0f, 0.0f};
    m_ViewPos = {0.0f, 0.0f, 0.0f};

    m_ViewDirty = 1;
    m_Cut = 0;

    m_Aspect = DEFAULT_ASPECT;
    m_HalfWidth = DEFAULT_HALF_WIDTH;
    m_ZNear = DEFAULT_Z_NEAR;           // DAT_00610530
    m_HalfHeight = DEFAULT_HALF_HEIGHT;
    m_ZFar = DEFAULT_Z_FAR;             // DAT_00610534
    m_HalfFovXDeg = HALF_FOV_X_DEGREES;

    // X plane and m_XScale against the unrounded tangent; the Y plane and YScale against the
    // skew rounded to a float.
    const double tanX = tan(HALF_FOV_X_RADIANS);
    const double skew = (double)INVERSE_ASPECT * tanX;
    const float skewStored = (float)skew;
    m_FovYDeg = TangentToDegrees(skew);
    RebuildPlaneX(tanX);
    RebuildPlaneY(skewStored);
}

const float SPACE_CAMERA_CUT_COSINE = 0.95f;      // .data 0x0061402c

bool SpaceCameraIsHardCut(const float* oldOrientation, const float* newOrientation,
                          bool hadNoPreviousCamera)
{
    // 0x00549da8: the dot of the two column-2 axes, with retail's association.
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

void CSpaceApp::InstallCamera(CGameCamera* newCam, bool force)
{
    // FUN_00549bc0 (thiscall on the in-flight controller g_SpaceApp, RET 8).
    if (g_SpaceApp.m_ActiveCamera == newCam && !force)
        return;

    // The outgoing camera's transform, read through slot 0x10 BEFORE anything is torn down;
    // without one an identity (FUN_004215b0). Only the 3x3 part is read again, by the cut test.
    float saved[12];
    if (g_SpaceApp.m_ActiveCamera != nullptr)
    {
        const float* const src = (const float*)AsCamera(g_SpaceApp.m_ActiveCamera)->GetOrientation();
        for (int i = 0; i < 12; ++i)
            saved[i] = src[i];
    }
    else
    {
        for (int i = 0; i < 12; ++i)
            saved[i] = 0.0f;
        saved[0] = 1.0f;
        saved[4] = 1.0f;
        saved[8] = 1.0f;
    }

    // Slot 0x68 deactivates; FUN_0040f140(0) drops the sound listener.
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
        // The game window's client rect (DAT_0067eca0) as an inclusive view rect.
        RECT client;
        GetClientRect(g_Client.window, &client);
        int view[4];
        view[0] = 0;
        view[1] = 0;
        view[2] = client.right - 1;
        view[3] = client.bottom - 1;

        // Slot 0x58; the result is not read.
        newCam->Attach(GetPlayerObjRW());

        // Slot 0x64 with that rect when both extents are positive (signed), else with the
        // surface's (DAT_00610850 / DAT_00610854). The result is not read.
        if (view[2] <= 0 || view[3] <= 0)
        {
            view[2] = (int)g_RenderSurfaceWidth - 1;
            view[3] = (int)g_RenderSurfaceHeight - 1;
        }
        newCam->Activate(view);

        // The fog colour at the camera's position (FUN_005552e0) becomes the clear colour
        // (colour and depth clear), then FUN_0051b500 clears now. Every camera the controller
        // installs is a GameCamera.
        unsigned char fog[4];
        StarSysGetFogColor(AsCamera(newCam)->GetPosition(), fog);
        CGameCamera* const game = newCam;
        game->SetClearColor(fog);
        game->SetFlags(GAME_CAMERA_CLEAR_COLOUR | GAME_CAMERA_CLEAR_DEPTH);
        game->Clear();
    }

    g_SpaceApp.m_ActiveCamera = newCam;
    SetClientSoundListenerObject(newCam); // FUN_0040f140

    float current[12];
    if (newCam != nullptr)
    {
        const float* const src = (const float*)AsCamera(newCam)->GetOrientation();
        for (int i = 0; i < 12; ++i)
            current[i] = src[i];
    }
    else
    {
        for (int i = 0; i < 12; ++i)
            current[i] = 0.0f;
        current[0] = 1.0f;
        current[4] = 1.0f;
        current[8] = 1.0f;
    }

    // A cut raises +0xbc on the active camera, re-read from the controller -- null after a
    // switch to nothing, so no flag then.
    if (SpaceCameraIsHardCut(saved, current, wasNone) && g_SpaceApp.m_ActiveCamera != nullptr)
        g_SpaceApp.m_ActiveCamera->RaiseCut();
}

bool CSpaceApp::LoadCockpitCameras(const char* cockpitINIPath)
{
    // 0x0054ad25: the in-flight init hands the SAME path to all four cockpit cameras, in this
    // order. Retail ignores every return value; the port folds them into its own result,
    // which its one caller ignores (CockpitLoad.cpp).
    bool ok = true;
    g_SpaceApp.m_FirstPerson.Load(cockpitINIPath);
    ok = g_SpaceApp.m_ThirdPerson.Load(cockpitINIPath) && ok;
    ok = g_SpaceApp.m_Turret.Load(cockpitINIPath) && ok;
    ok = g_SpaceApp.m_RearView.Load(cockpitINIPath) && ok;
    return ok;
}

CGameCamera* CSpaceApp::SwitchCameraMode(const char* modeName, IObjRW* attachTarget)
{
    // FUN_00549e70. Retail copies the name into a 0x20-byte stack buffer via FUN_00417c50
    // first, so a name longer than 31 characters is silently truncated before the comparisons;
    // that truncation is reproduced because it decides which mode a long string lands in.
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

    // DAT_00614028 = 1 unconditionally, before any name test.
    g_SpaceCameraSwitched = 1;

    g_LastModeWasScript = false;

    int selected = -1;
    bool crosshair = false;

    if (strcmp(name, "player") == 0)
    {
        // The rear and turret views of DAT_00674aa0 are closed (FUN_00549e30's body, inlined
        // here and in the next two branches).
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
        // Unknown name: retail returns immediately without even touching the cursor.
        return nullptr;
    }

    if (crosshair)
    {
        // The five piloting modes select the "Cross" cursor (FUN_0041dde0) and turn the
        // software-cursor draw latch on (FUN_0041dda0). Reached even when "player" selected
        // nothing.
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

    CGameCamera* cam = CSpaceApp::CameraForSlot(selected);

    // The "script" flag is the force argument.
    CSpaceApp::InstallCamera(cam, g_LastModeWasScript);

    if (attachTarget != nullptr)
    {
        // The SELECTED camera's slot 0x58 (attach). Every camera CSpaceApp::CameraForSlot hands out is a
        // GameCamera. Retail discards the result.
        cam->Attach(attachTarget);
    }

    return cam;
}

void CSpaceApp::ReleaseCameraParts()
{
    // 0x0054aef4: FUN_00518410 on controller + 0x00c.
    g_SpaceApp.m_FirstPerson.ReleaseMesh();
    // Retail's calls on + 0x1b0, + 0x3c8 and + 0x500 are the ICF-folded bare RET 0x00401e90.
}

CGameCamera* CSpaceApp::GetActiveCamera()
{
    return g_SpaceApp.m_ActiveCamera;
}

void CSpaceApp::RaiseActiveCameraCut()
{
    // FUN_0054bd50.
    if (g_SpaceApp.m_ActiveCamera != nullptr)
        g_SpaceApp.m_ActiveCamera->RaiseCut();
}

bool CSpaceApp::IsCameraControllerReady()
{
    // DAT_00678ba0 = SpaceApp + 0x08 (read at 0x0054bcb0); written only by the space init
    // (0x0054ab8e) and teardown (0x0054af8d), both in SpaceApp.cpp.
    return g_SpaceApp.m_CameraReady != 0;
}

bool SpaceSendCommand(SpaceCommand* command)
{
    // FUN_0054bcb0. DAT_00678ba0 is the "controller exists" byte.
    if (!CSpaceApp::IsCameraControllerReady())
        return false;

    // DAT_00679738 is re-read before every use, as retail does.
    CGameCamera* camera = CSpaceApp::GetActiveCamera();
    if (camera != nullptr)
    {
        // Slot 0x70; the result is ignored, but a record whose id it cleared to 0 is consumed.
        camera->HandleCommand70(command);
        if (command->id == 0)
            return true;

        // Slot 0x74; non-zero consumes the record.
        camera = CSpaceApp::GetActiveCamera();
        if (camera->HandleCommand74(command) != 0)
            return true;

        camera = CSpaceApp::GetActiveCamera();
    }

    // Ids up to 0xe stop here, unconsumed.
    if (command->id <= (int)USER_EVENTS)
        return false;

    if (camera == nullptr)
        return true;

    // The camera's watched object, when it is a ship (m_ManagerKind 1), gets the record through
    // its slot 115 (+0x1cc; the ship's FUN_00544d70 over EquippedObj's FUN_00534460), result
    // ignored.
    CClientGameobj* const object = static_cast<CClientGameobj*>(WatchedObject(camera->GetWatched()));
    // m_ManagerKind 1 is the ship bucket: the object is an CClientShipGameobj, whose
    // slot 115 is CClientEquippedObj::HandleEquipMsg (overridden by the ship).
    if (object != nullptr && object->GetManagerKind() == ClientGameobjKind::SHIP)
        static_cast<CClientShipGameobj*>(object)->HandleEquipMsg(command);

    // Every path past the id test answers true.
    return true;
}

bool SpaceSendSetTarget(unsigned objectID, unsigned subObjectID)
{
    SpaceCommand command = {};
    command.id = USER_SET_TARGET;
    command.objectID = objectID;
    command.subObjectID = subObjectID;
    command.postedFlag = 1;
    return SpaceSendCommand(&command);
}

bool SpaceSendActivateItem(unsigned short equipID, ActivateSubOp subOp)
{
    SpaceCommand command = {};
    command.id = USER_ACTIVATE_ITEM;
    command.equipID = equipID;
    command.activateSubOp = subOp;
    command.postedFlag = 1;
    return SpaceSendCommand(&command);
}

bool CSpaceApp::IsInitInProgress()
{
    // FUN_0054bd40: DAT_00678ba3 (SpaceApp + 0x0b), written only by the space init.
    return g_SpaceApp.m_InitInProgress != 0;
}

CGameCamera* GetFirstPersonSpaceCamera()
{
    // FUN_0054bc30: 0x00678ba4.
    return CSpaceApp::CameraForSlot(SPACE_CAMERA_FIRST_PERSON);
}

CGameCamera* GetThirdPersonSpaceCamera()
{
    // FUN_0054bc40: 0x00678d48.
    return CSpaceApp::CameraForSlot(SPACE_CAMERA_THIRD_PERSON);
}

CGameCamera* GetTurretSpaceCamera()
{
    // FUN_0054bc50: 0x00678f60.
    return CSpaceApp::CameraForSlot(SPACE_CAMERA_TURRET);
}

bool IsFirstPersonCameraCurrent()
{
    // FUN_0054bc80: whether the sound listener (FUN_0040f130, DAT_006164dc) is the
    // first-person camera (0x00678ba4). No null test, as in retail.
    return GetClientSoundListenerObject() ==
           static_cast<ICamera*>(CSpaceApp::CameraForSlot(SPACE_CAMERA_FIRST_PERSON));
}

bool CSpaceApp::IsDockingCameraCurrent()
{
    // FUN_0054bca0: the same against the docking camera (0x00679634). No null test, as in
    // retail.
    return GetClientSoundListenerObject() == static_cast<ICamera*>(&g_SpaceApp.m_Docking);
}

void NotifyCinematicView(bool active)
{
    // Port-only helper for 0x0051e615 / 0x0051e6f1 (script camera) and 0x0051e93f / 0x0051e985
    // (static camera).
    IObjRW* const ship = GetPlayerObjRW(); // FUN_0054baf0
    if (ship == nullptr)
        return;

    // IServer slot 57; DAT_0067ecd0 is used with no null test.
    const unsigned connection = GetPlayerConnectionID();
    const unsigned shipID = ship->GetID();
    GetLocalServerInterface()
        ->SPRequestInvincibility(shipID, active, INVINCIBILITY_CAMERA, connection);
}

void CSpaceApp::SetDockingCameraTransform(const Transform* csys)
{
    // FUN_0054bb90 (cdecl). The docking camera's Csys and view-dirty byte are written BEFORE
    // the guard, so they land even when no controller exists.
    CSpaceCamera* const docking = &g_SpaceApp.m_Docking;
    docking->SetWorld(csys->rotation);
    docking->SetWorldPos(csys->translation);
    docking->MarkViewDirty();

    // DAT_00678ba0, the "controller exists" byte.
    if (g_SpaceApp.m_CameraReady)
        CSpaceApp::SwitchCameraMode("docking", nullptr);
}

void CSpaceApp::BeginDockingCameraSequence(float seconds)
{
    // FUN_0054bbd0 (cdecl). The active camera must be the docking camera, or retail complains
    // -- and arms it anyway.
    if (g_SpaceApp.m_ActiveCamera != &g_SpaceApp.m_Docking)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Client\\space\\space.cpp", 0x8ad,
              "static docking camera must be the active camera before setting the fade out "
              "timer");
    }
    g_SpaceApp.m_Docking.BeginSequence(seconds);
}

void CSpaceApp::SetupScriptCamera(IObjRW* object, const Transform* transform, const char* scriptName)
{
    // FUN_0054bb10 (cdecl). FUN_0051e3b0 with the arguments reordered, before the guard like
    // FUN_0054bb90.
    g_SpaceApp.m_Script.Setup(scriptName, object, transform);

    if (g_SpaceApp.m_CameraReady)
        CSpaceApp::SwitchCameraMode("script", nullptr);

    // Raised on both paths. DAT_00679740 (retail SpaceApp + 0xba8) is dropped by the frame at
    // 0x0054b1fa and the teardown at 0x0054af2e.
    g_SpaceApp.m_ScriptCameraLatch = 1;
}

bool CSpaceApp::GetScriptCameraLatch()
{
    // FUN_0054bc90.
    return g_SpaceApp.m_ScriptCameraLatch != 0;
}

void CSpaceApp::RequestCameraMode(const char* modeName)
{
    // FUN_0054bc10.
    if (!g_SpaceApp.m_CameraReady)
        return;
    CSpaceApp::SwitchCameraMode(modeName, nullptr);
}

Genresult DACOM_API CSpaceCamera::QueryInterface(char const* iid, void** out)
{
    // LAB_0040f350 (no null test).
    *out = nullptr;
    return -1;
}

unsigned long DACOM_API CSpaceCamera::AddRef()
{
    // LAB_0040f360, both slot 0x04 and slot 0x08.
    return 1;
}

unsigned long DACOM_API CSpaceCamera::Release()
{
    return 1;
}

const Vector* DACOM_API CSpaceCamera::GetPosition()
{
    return &this->m_WorldPos;                    // LAB_0040f370: this + 0x28
}

const Matrix* DACOM_API CSpaceCamera::GetOrientation()
{
    return &this->m_World;                 // LAB_0040f380: this + 0x04
}

int const* DACOM_API CSpaceCamera::GetViewport()
{
    return m_Viewport;                       // LAB_0040f470: this + 0xac
}

float DACOM_API CSpaceCamera::GetHalfFovXDeg()
{ return m_HalfFovXDeg; }

float DACOM_API CSpaceCamera::GetFovYDeg()
{ return m_FovYDeg; }

float DACOM_API CSpaceCamera::GetZNear()
{ return m_ZNear; }

float DACOM_API CSpaceCamera::GetZFar()
{ return m_ZFar; }

float DACOM_API CSpaceCamera::GetAspect()
{ return m_Aspect; }

double DACOM_API CSpaceCamera::GetXScaleOverNear()
{
    return (double)m_XScale / m_ZNear; // LAB_0040f4d0
}

double DACOM_API CSpaceCamera::GetYScaleOverNear()
{
    return (double)m_YScale / m_ZNear; // LAB_0040f4e0
}

int DACOM_API CSpaceCamera::Project(float* outX, float* outY, float* outZ, const Vector* world)
{
    // FUN_0040ff50 (explicit this, RET 0x14).
    if (g_CameraMathEngine == nullptr)
        g_CameraMathEngine = Acquire3DMathEngine();
    Vector local;
    g_CameraMathEngine->InverseTransform(local, m_WorldXform,
                                         *world);

    // Only -ZNear >= z (ordered) projects; a point exactly on the near plane does.
    if (!(-m_ZNear >= local.z))
        return 0;

    // InvZ (-1.0f is .rdata 0x005c7500) stays unrounded; each coordinate is rounded once.
    const double invZ = -1.0 / (double)local.z;
    *outX = (float)((double)local.x * m_XScale * invZ +
                               m_ScreenCenterX);
    *outY = (float)((double)local.y * m_YScale * invZ +
                               m_ScreenCenterY);
    *outZ = -local.z;
    return 1;
}

void DACOM_API CSpaceCamera::Unproject(Vector* outDir, float screenX, float screenY)
{
    // LAB_0040f520. Screen point -> a direction in world space (math engine slot 0x2c).
    Vector local;
    local.x = (screenX - m_ScreenCenterX) * (m_ZNear / m_XScale);
    local.y = (screenY - m_ScreenCenterY) * (m_ZNear / m_YScale);
    local.z = -m_ZNear;
    Matrix rotation;
    rotation = this->m_World;
    if (g_CameraMathEngine == nullptr)
        g_CameraMathEngine = Acquire3DMathEngine();
    Vector dir;
    g_CameraMathEngine->TransformMatrix(dir, rotation, local);
    outDir->x = dir.x;
    outDir->y = dir.y;
    outDir->z = dir.z;
}

int DACOM_API CSpaceCamera::ClassifySphere(const Vector* center, float radius)
{
    // FUN_0040ffe0. Classifies a sphere against the frustum and returns a CODE, not a
    // boolean: 1 = outside, 3 = straddling a plane, 4 = fully inside. The result starts at
    // 4 and is knocked down to 3 by any plane the sphere crosses; any plane it is fully
    // outside of returns 1 immediately.
    //
    // The camera looks down -Z, so the distance along the view axis is -z, and the sphere
    // spans [-z - Radius, -z + Radius].
    const float nearEdge = -center->z - radius;
    const float farEdge = radius - center->z;

    int result = SPHERE_INSIDE;

    if (farEdge < m_ZNear)
        return SPHERE_OUTSIDE;
    if (nearEdge < m_ZNear)
        result = SPHERE_STRADDLING;

    // The left/right pair, folded into one test by taking |x|. The distance is never rounded
    // to float.
    const double distX = (double)fabsf(center->x) * m_PlaneX.x +
                         (double)m_PlaneX.z * center->z;
    if (distX > radius)
        return SPHERE_OUTSIDE;
    if (distX > -radius)
        result = SPHERE_STRADDLING;

    // The top/bottom pair, same shape.
    const double distY = (double)fabsf(center->y) * m_PlaneY.y +
                         (double)m_PlaneY.z * center->z;
    if (distY > radius)
        return SPHERE_OUTSIDE;
    if (distY > -radius)
        result = SPHERE_STRADDLING;

    if (nearEdge > m_ZFar)
        return SPHERE_OUTSIDE;
    if (farEdge > m_ZFar)
        result = SPHERE_STRADDLING;

    return result;
}

const Transform* DACOM_API CSpaceCamera::GetViewTransform()
{
    // LAB_0040f390. Lazily rebuilds the cached view transform {transpose(World), -R^T * p}.
    if (m_ViewDirty == 0)
        return &m_ViewXform;

    if (g_CameraMathEngine == nullptr)
        g_CameraMathEngine = Acquire3DMathEngine();
    Vector out;
    g_CameraMathEngine->TransposeTransform(out, this->m_World, this->m_WorldPos);

    const float* r = &this->m_World.e[0][0];
    float* v = &this->m_View.e[0][0];
    v[0] = r[0]; v[1] = r[3]; v[2] = r[6];
    v[3] = r[1]; v[4] = r[4]; v[5] = r[7];
    v[6] = r[2]; v[7] = r[5]; v[8] = r[8];
    this->m_ViewPos.x = -out.x;
    this->m_ViewPos.y = -out.y;
    this->m_ViewPos.z = -out.z;

    m_ViewDirty = 0;
    return &m_ViewXform;
}

int DACOM_API CSpaceCamera::ProjectVec(Vector* outXYZ, const Vector* world)
{
    // LAB_0040f4f0: slot 0x34 through the vtable.
    return Project(&outXYZ->x, &outXYZ->y, &outXYZ->z, world);
}

void CSpaceCamera::GetVelocity(Vector* out)
{
    // LAB_0040f5d0.
    out->x = 0.0f;
    out->y = 0.0f;
    out->z = 0.0f;
}

// FUN_0040f5f0 -- the base SetProperty ("fovx" / "fovy" / "znear" / "zfar"; nonzero when the key
// was one of them), called DIRECTLY, not through slot 0x4c: the GameCamera override
// (0x0051b3fe) calls the base body this way. Through the vtable it is ICamera::SetProperty.
int CSpaceCamera::SetProperty(char const* key, char const* value)
{
    // No null checks: the key goes straight to stricmp.
    if (_stricmp(key, "fovx") == 0)
    {
        // The INI carries the FULL angle. The tangent is taken of the unrounded half-angle;
        // the X plane and m_XScale use the unrounded tangent, the Y plane and YScale the
        // stored float.
        const double halfFovX = atof(value) * FULL_FOV_TO_HALF;
        m_HalfFovXDeg = (float)halfFovX;
        double tanX = tan(halfFovX * (double)DEGREES_TO_RADIANS);
        // Port-only Hor+: +0x98 keeps the 4:3 angle, the frustum takes the widened one.
        tanX *= SpaceCameraHorPlusScale(this);
        const double tanY = tanX / (double)m_Aspect;
        const float tanYStored = (float)tanY;
        m_FovYDeg = TangentToDegrees(tanY);
        RebuildPlaneX(tanX);
        RebuildPlaneY(tanYStored);
        // Retail does NOT raise +0x34 here: changing the projection does not invalidate
        // the cached VIEW matrix.
        return 1;
    }

    if (_stricmp(key, "fovy") == 0)
    {
        // The mirror image of "fovx". This branch alone compares and divides with the
        // STORED floats for both m_XScale and YScale. The planes go through FUN_00410190.
        const double fovY = atof(value) * FULL_FOV_TO_HALF;
        m_FovYDeg = (float)fovY;
        const double tanY = tan(fovY * (double)DEGREES_TO_RADIANS);
        const float tanYStored = (float)tanY;
        const double tanX = tanY * (double)m_Aspect;
        const float tanXStored = (float)tanX;
        // Port-only Hor+: +0x98 is the 4:3 angle the widened tangent came from (retail: the
        // angle of that tangent itself).
        m_HalfFovXDeg = TangentToDegrees(tanX / SpaceCameraHorPlusScale(this));
        RebuildPlaneX(tanXStored);
        RebuildPlaneY(tanYStored);
        return 1;
    }

    // No rebuild: neither near nor far takes part in the plane maths.
    if (_stricmp(key, "znear") == 0)
    {
        m_ZNear = (float)atof(value);
        return 1;
    }
    if (_stricmp(key, "zfar") == 0)
    {
        m_ZFar = (float)atof(value);
        return 1;
    }

    return 0;
}

void CSpaceCamera::ScreenToNearPlane(Vector& out, float screenX, float screenY) const
{
    // FUN_004bdd40 (thiscall on the camera). Each product is rounded to float.
    double const nearValue = (double)m_ZNear;
    out.x = (float)(((double)screenX - m_ScreenCenterX) * (nearValue / m_XScale));
    out.y = (float)(((double)screenY - m_ScreenCenterY) * (nearValue / m_YScale));
    out.z = (float)(-nearValue);
}

void CSpaceCamera::ShearView(double shear)
{
    // Port-only (the widescreen HUD shift).
    for (int column = 0; column < 3; ++column)
    {
        m_View.e[0][column] = (float)((double)m_View.e[0][column] -
                                      shear * (double)m_View.e[2][column]);
    }
    m_ViewPos.x = (float)((double)m_ViewPos.x - shear * (double)m_ViewPos.z);
}
