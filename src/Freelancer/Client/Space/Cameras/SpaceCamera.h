// The base in-flight camera: CSpaceCamera implements the common 20-method ICamera prefix, and
// CGameCamera and the concrete camera modes derive from it.
//
// Retail: freelancer.exe, the camera base class.

#pragma once

#include "Common/CmnMisc.h"
#include "Math/Math3D.h" // Vector (SpaceCommand::targetPos)

#include <cstddef>

struct CSpaceCamera;
struct CGameCamera;
struct IObjRW;

// Slot ids, in bytes, exactly as retail indexes them.
// Most leaves are __stdcall (this on stack). Exceptions matching ICamera / listing:
//   +0x48 GetVelocity — __thiscall, one stack arg (LAB_0040f5d0 RET 0x4)
//   +0x4C SetProperty — __thiscall, two stack args (FUN_0040f5f0 RET 0x8)
enum SpaceCameraSlot
{
    CAM_SLOT_QUERY0            = 0x00,  // LAB_0040f350  (*out = 0; return -1)
    CAM_SLOT_IS_A               = 0x04,  // LAB_0040f360  (return 1)
    CAM_SLOT_IS_A2              = 0x08,  // LAB_0040f360  (same function, second slot)
    CAM_SLOT_GET_POSITION       = 0x0c,  // LAB_0040f370  (this + 0x28)
    CAM_SLOT_GET_ORIENTATION    = 0x10,  // LAB_0040f380  (this + 0x04)
    CAM_SLOT_GET_VIEWPORT       = 0x14,  // LAB_0040f470  (this + 0xac -- the ViewRect)
    CAM_SLOT_GET_HALF_FOV_X_DEG    = 0x18,  // LAB_0040f480  (float this + 0x98)
    CAM_SLOT_GET_FOV_Y_DEG        = 0x1c,  // LAB_0040f490  (float this + 0x9c)
    CAM_SLOT_GET_Z_NEAR          = 0x20,  // LAB_0040f4a0  (float this + 0xa4)
    CAM_SLOT_GET_Z_FAR           = 0x24,  // LAB_0040f4b0  (float this + 0xa8)
    CAM_SLOT_GET_ASPECT         = 0x28,  // LAB_0040f4c0  (float this + 0xa0)
    CAM_SLOT_GET_X_SCALE_OVER_NEAR = 0x2c,  // LAB_0040f4d0  (this+0x78 / this+0xa4)
    CAM_SLOT_GET_Y_SCALE_OVER_NEAR = 0x30,  // LAB_0040f4e0  (this+0x7c / this+0xa4)
    CAM_SLOT_PROJECT           = 0x34,  // FUN_0040ff50  (this, &x, &y, &z, worldPoint)
    CAM_SLOT_UNPROJECT         = 0x38,  // LAB_0040f520
    CAM_SLOT_CLASSIFY_SPHERE    = 0x3c,  // FUN_0040ffe0  1 = out, 3 = straddling, 4 = in
    CAM_SLOT_GET_VIEW_TRANSFORM  = 0x40,  // LAB_0040f390  (lazily rebuilds this + 0x38)
    CAM_SLOT_PROJECT_VEC        = 0x44,  // LAB_0040f4f0  (this, outVec, worldPoint)
    CAM_SLOT_GET_VELOCITY       = 0x48,  // LAB_0040f5d0  (writes a zero vector)
    CAM_SLOT_SET_PROPERTY       = 0x4c   // FUN_0040f5f0  "fovx" / "fovy" / "znear" / "zfar"
};

// Retail object layout, byte for byte with FUN_0040f150. The world and view blocks are an
// orientation followed by a position, so each is also reachable as one Transform.
struct CSpaceCamera : ICamera
{
    Genresult DACOM_API QueryInterface(char const* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    const Vector* DACOM_API GetPosition() override;
    const Matrix* DACOM_API GetOrientation() override;
    int const* DACOM_API GetViewport() override;
    float DACOM_API GetHalfFovXDeg() override;
    float DACOM_API GetFovYDeg() override;
    float DACOM_API GetZNear() override;
    float DACOM_API GetZFar() override;
    float DACOM_API GetAspect() override;
    double DACOM_API GetXScaleOverNear() override;
    double DACOM_API GetYScaleOverNear() override;
    int DACOM_API Project(float* outX, float* outY, float* outZ, const Vector* worldPoint) override;
    void DACOM_API Unproject(Vector* outWorld3, float screenX, float screenY) override;
    int DACOM_API ClassifySphere(const Vector* center, float radius) override;
    const Transform* DACOM_API GetViewTransform() override;
    int DACOM_API ProjectVec(Vector* out3, const Vector* worldPoint) override;
    void GetVelocity(Vector* out3) override;
    int SetProperty(char const* key, char const* value) override;

    // The virtual slots above of the same names hand these members out; the getters named
    // GetStored... read them without a virtual call.
    const Matrix& GetWorld() const { return m_World; }
    void SetWorld(const Matrix& value) { m_World = value; }
    void SetWorldPos(const Vector& value) { m_WorldPos = value; }
    // The third-person camera and the death camera's hand-over copy floats into the world
    // block with memcpy and per component.
    Matrix& GetMutableWorld() { return m_World; }
    Vector& GetMutableWorldPos() { return m_WorldPos; }
    const Transform& GetWorldXform() const { return m_WorldXform; }
    void MarkViewDirty() { m_ViewDirty = 1; }
    const Matrix& GetView() const { return m_View; }
    void SetView(const Matrix& value) { m_View = value; }
    const Vector& GetViewPos() const { return m_ViewPos; }
    void SetViewPos(const Vector& value) { m_ViewPos = value; }
    // Row 0 of the cached view minus Shear times row 2, and the view position's x likewise:
    // x' = x - Shear * z.
    void ShearView(double shear);
    float GetScreenCenterX() const { return m_ScreenCenterX; }
    void SetScreenCenterX(float value) { m_ScreenCenterX = value; }
    float GetScreenCenterY() const { return m_ScreenCenterY; }
    float GetXScale() const { return m_XScale; }
    float GetYScale() const { return m_YScale; }
    const Vector& GetPlaneX() const { return m_PlaneX; }
    const Vector& GetPlaneY() const { return m_PlaneY; }
    float GetStoredHalfFovXDeg() const { return m_HalfFovXDeg; }
    float GetStoredFovYDeg() const { return m_FovYDeg; }
    float GetStoredAspect() const { return m_Aspect; }
    float GetStoredZNear() const { return m_ZNear; }
    void SetZNear(float value) { m_ZNear = value; }
    float GetStoredZFar() const { return m_ZFar; }
    void SetZFar(float value) { m_ZFar = value; }
    const int* GetStoredViewport() const { return m_Viewport; }
    unsigned char GetCut() const { return m_Cut; }
    void RaiseCut() { m_Cut = 1; }
    void ClearCut() { m_Cut = 0; }

protected:
    union
    {
        struct
        {
            Matrix m_World;       // +0x004  orientation, row-major; ctor writes identity
            Vector m_WorldPos;    // +0x028
        };
        Transform m_WorldXform;   // +0x004
    };
    unsigned char m_ViewDirty;   // +0x034  ctor sets 1; slot 0x40 clears it after rebuilding
    union
    {
        struct
        {
            Matrix m_View;        // +0x038  cached transpose(World)
            Vector m_ViewPos;     // +0x05c  cached -(World * WorldPos)
        };
        Transform m_ViewXform;    // +0x038
    };
    float  m_ScreenCenterX;       // +0x068  NOT initialised by the base ctor
    float  m_ScreenCenterY;       // +0x06c  NOT initialised by the base ctor
    float  m_HalfWidth;           // +0x070  320.0f
    float  m_HalfHeight;          // +0x074  240.0f
    float  m_XScale;              // +0x078  m_HalfWidth / tan(HalfFovX)
    float  m_YScale;              // +0x07c  -(m_HalfHeight / (0.75 * tan(HalfFovX)))
    Vector  m_PlaneX;           // +0x080  normalise(1, 0, tan(HalfFovX))
    Vector  m_PlaneY;           // +0x08c  normalise(0, 1, 0.75 * tan(HalfFovX))
    float  m_HalfFovXDeg;         // +0x098  35.0f
    float  m_FovYDeg;             // +0x09c  atan(0.75 * tan(HalfFovX)) in degrees
    float  m_Aspect;              // +0x0a0  1.3333334f
    float  m_ZNear;               // +0x0a4  3.0f      (DAT_00610530)
    float  m_ZFar;                // +0x0a8  250000.0f (DAT_00610534)
    // +0x0ac  the viewport, as Common's ViewRect: left, top, right, bottom in pixels. Slot 0x14
    // hands the whole thing out and the base ctor leaves it alone -- it is FUN_0040fd60 (and its
    // two-argument twin FUN_0040fb80) that fills it in, deriving the aspect, the half-extents,
    // the screen centre and both frustum planes from it. Retail stores four INTS here.
    int    m_Viewport[4];
    unsigned char m_Cut;         // +0x0bc  the view jumped this frame: set on a hard cut, cleared after the scene draw

public:
    // FUN_0040f150: explicit field initialization; the C++ object already owns its vptr.
    void Construct();

    // FUN_0040f8c0 -- a NON-virtual method, not a vtable slot. Takes the HALF horizontal angle in
    // degrees, stores it at +0x98, derives the vertical half-angle at +0x9c through the live aspect
    // and rebuilds both frustum planes and both screen scales. The ctor and the "fovx" branch of
    // FUN_0040f5f0 are inlined copies of exactly this; the GameCamera ctor (0x0051b2f0) calls it.
    void SetHalfFovX(float halfFovXDeg);

    // FUN_0040fa10 -- the vertical twin of the one above (thiscall, RET 4): stores
    // FovYDeg at +0x9c, derives the horizontal half-angle at +0x98 through the live aspect, then
    // rebuilds both frustum planes and both screen scales. The "fovy" branch of FUN_0040f5f0 is an
    // inlined copy; ShipViewControl's draw (0x00584509) calls it.
    void SetFovY(float fovYDeg);

    // FUN_0040fd60 -- the other non-virtual rebuild, and the mirror image of the one above: the
    // HALF-FOV is held fixed and the VIEWPORT changes, so the aspect comes out of the rectangle
    // rather than out of the ini. Stores the four edges at +0xac, derives the aspect, both
    // half-extents, the screen centre and the vertical half-angle, then rebuilds the two frustum
    // planes and both screen scales.
    //
    // ViewRect4 is Common's ViewRect: left, top, right, bottom, INCLUSIVE (extents are
    // `right - left + 1` and `bottom - top + 1`).
    //
    // Always returns true; retail's callers (CGameCamera's activate slot) still branch on it.
    bool SetViewport(const int* viewRect4);

    // FUN_0040fb80 -- byte for byte the same body as FUN_0040fd60 with two differences: it takes a
    // second argument and it returns nothing. The second argument is never read. Both overloads
    // survived into the shipped build, so both are here.
    void SetViewportEx(const int* viewRect4, int unusedFlag);

    // FUN_0040fb60 -- ZNear (+0xa4) and ZFar (+0xa8) written.
    void SetNearFar(float zNear, float zFar);

    // FUN_0051c970 / FUN_0051c9e0 -- with options 0x25, 0x24 and 0x28 all
    // on, walk FUN_0050c620()'s environment-effect list around the first-person cockpit draw:
    // before, slot 0x10 (camera, 1.0f) on each entry, or +0x34 = 1.0f when fully inside a field;
    // after, slot 0x14 (camera, 1.0f). The first-person scene slot FUN_00518420 calls both.
    void EnvFXBeginCockpitPass();
    void EnvFXEndCockpitPass();

    // FUN_004bdd40 (thiscall on the camera) -- the camera-space point on the near plane under a
    // screen pixel: ((x - cx) * (znear / xscale), (y - cy) * (znear / yscale), -znear).
    void ScreenToNearPlane(Vector& out, float screenX, float screenY) const;

private:
    // The X frustum plane and m_XScale, and the Y plane and m_YScale, as every projection
    // rebuild inlines them.
    void RebuildPlaneX(double tanX);
    void RebuildPlaneY(double tanY);
};

// The base ctor's highest write is the byte at +0xbc, and the third-person camera derived from
// it puts its own first field at +0xc0 (FUN_00518af0 reads the watched object from there), so
// the base subobject is exactly 0xc0 bytes.
static_assert(sizeof(CSpaceCamera) == 0xc0, "CSpaceCamera must be 0xc0");

inline ICamera* AsCamera(CSpaceCamera* cam) { return cam; }

// Port-only (Widescreen.h): the Hor+ factor for this camera's stored viewport.
// +0x98 is the horizontal half-angle on a 4:3 surface; the planes, m_XScale and +0x9c use
// tan(+0x98) times this factor.
double SpaceCameraHorPlusScale(const CSpaceCamera* cam);

// The eight camera slots FUN_00549e70 selects between, at their retail offsets inside the
// in-flight controller (the `this` of FUN_00549e70).
enum SpaceCameraMode
{
    SPACE_CAMERA_FIRST_PERSON = 0,   // controller + 0x00c
    SPACE_CAMERA_THIRD_PERSON = 1,   // retail controller + 0x1b0
    SPACE_CAMERA_TURRET      = 2,   // retail controller + 0x3c8
    SPACE_CAMERA_REARVIEW    = 3,   // retail controller + 0x500
    SPACE_CAMERA_DEATH       = 4,   // retail controller + 0x60c
    SPACE_CAMERA_SCRIPT      = 5,   // retail controller + 0x760
    SPACE_CAMERA_STATIC      = 6,   // retail controller + 0x9a4
    SPACE_CAMERA_DOCKING     = 7,   // retail controller + 0xa9c
    SPACE_CAMERA_COUNT       = 8
};

// 0x0054ad25: the in-flight init opens the cockpit ini once and runs all four cockpit camera
// loaders over it, in the order m_FirstPerson, m_ThirdPerson, Turret, m_RearView. Returns false when
// any of them complained (a missing file, or an aspect that is not 4:3).
bool SpaceCameraLoadCockpit(const char* cockpitINIPath);

// FUN_00549e70. ModeName is one of "player", "first_person", "third_person", "turret",
// "rearview", "death", "script", "static", "docking"; anything else selects nothing and
// returns null, exactly as retail does. Returns the selected camera.
CGameCamera* SwitchSpaceCameraMode(const char* modeName, IObjRW* attachTarget);

// The camera FUN_00549e70 last selected, or null before the first successful switch.
CGameCamera* GetActiveSpaceCamera();

// FUN_0054bc30 / FUN_0054bc40 / FUN_0054bc50 (cdecl) -- the addresses of
// the first-person (0x00678ba4), third-person (0x00678d48) and turret (0x00678f60) cameras
// inside the in-flight controller. Caller: the tunnel particle's visibility slot 0x005134c0.
CGameCamera* GetFirstPersonSpaceCamera();
CGameCamera* GetThirdPersonSpaceCamera();
CGameCamera* GetTurretSpaceCamera();

// FUN_0054bd50 (cdecl, no arguments) -- `if (DAT_00679738) DAT_00679738->+0xbc = 1`: the active
// camera's m_Cut raised, the same flag a hard cut raises (FUN_00549bc0). Callers: the jump-in
// FUN_00543630 (0x0054368f), the asteroid and nebula detail options (0x005267fb, 0x00509b83).
void RaiseActiveSpaceCameraCut();

// DAT_00678ba0 (SpaceApp + 0x08), the "controller exists" byte FUN_0054bcb0 (SpaceSendCommand)
// tests first. Writes: 1 by the space init (0x0054ab8e), 0 by the space teardown (0x0054af8d).
bool IsSpaceCameraControllerReady();

// SpaceCommand::activateSubOp of the activate-item command (FUN_00534460).
enum ActivateSubOp
{
    ACTIVATE_SUB_OP_DEACTIVATE = 0, // the equipment off
    ACTIVATE_SUB_OP_ACTIVATE = 1,   // on
    ACTIVATE_SUB_OP_TOGGLE = 2,
    ACTIVATE_SUB_OP_EXCLUSIVE = 3,  // on, and every other of the same type off (next / previous item)
    ACTIVATE_SUB_OP_SYNC_TYPE = 4   // every equipment of the type takes this one's active state
};

// The command record FUN_0054bcb0 routes and the watched ship reads (FUN_00534460 /
// FUN_00544d70 / FUN_00544e70). HUD_Button's click (LAB_004c9430) zeroes it, sets postedFlag = 1
// and the id; the other posters fill the target or equipment fields as well. Retail's record is
// 0x28 bytes (ten dwords, zeroed and copied whole). Apart from the zeroing, its +0x04..+0x0f and
// +0x24/+0x25 are written only by the raw-input posters (LAB_0054a0e0, 0054a210, 0054a2e0,
// 0054a450), which this tree does not have, and read only by the test at 00544eb4, which is
// always false. The port leaves both blocks out (0x1c bytes). Retail offsets are given in
// brackets.
struct SpaceCommand
{
    int id;                        // +0x00 the USER_* id; 0 ends routing after the camera's first look
    union
    {
        unsigned objectID;         // +0x04 (retail +0x10) USER_SET_TARGET: the target's object id
        struct
        {
            unsigned short equipID;     // +0x04 (retail +0x10) USER_USE_ITEM / USER_ACTIVATE_ITEM:
                                        //       the equipment id; 0 with equipIDHigh 0: none
            unsigned short equipIDHigh; // +0x06 (retail +0x12) the dword's high word: tested with
                                        //       equipID, zeroed when it is set
        };
    };
    union
    {
        unsigned subObjectID;      // +0x08 (retail +0x14) USER_SET_TARGET: the target's sub-object id
        int activateSubOp;         // +0x08 (retail +0x14) USER_ACTIVATE_ITEM: an ActivateSubOp;
                                   //       FUN_00544e70 rewrites it to 3
    };
    Vector targetPos;              // +0x0c (retail +0x18) USER_USE_ITEM's fire target
    unsigned char postedFlag;      // +0x18 (retail +0x26) 1 at every poster; never read
};
static_assert(offsetof(SpaceCommand, equipID) == 0x04, "command equipID @ +0x04");
static_assert(offsetof(SpaceCommand, objectID) == 0x04, "command objectID @ +0x04");
static_assert(offsetof(SpaceCommand, activateSubOp) == 0x08, "command activateSubOp @ +0x08");
static_assert(offsetof(SpaceCommand, targetPos) == 0x0c, "command targetPos @ +0x0c");
static_assert(sizeof(SpaceCommand) == 0x1c, "command record is 0x1c bytes (retail 0x28)");

// FUN_0054bcb0 -- route a command through the in-flight camera
// controller. False when no controller exists (DAT_00678ba0); otherwise the active camera
// (DAT_00679738) sees it through its slot 0x70, a record whose id is then 0 is consumed, slot
// 0x74 may consume it, and ids above 0xe go on to the watched client ship's slot 0x1cc. True
// whenever the controller exists and the id is above 0xe or a camera consumed it.
bool SpaceSendCommand(SpaceCommand* command);

// USER_SET_TARGET through SpaceSendCommand: a zeroed record with the target's object and
// sub-object ids and postedFlag 1. Retail writes it out at each poster (FUN_004ceeb0,
// FUN_004e4ba0, FUN_004f42e0, the nav map's select).
bool SpaceSendSetTarget(unsigned objectID, unsigned subObjectID);

// USER_ACTIVATE_ITEM through SpaceSendCommand: a zeroed record with the equipment id, the
// sub-operation and postedFlag 1 (written out in retail's FUN_004db930 and FUN_004f5920).
bool SpaceSendActivateItem(unsigned short equipID, ActivateSubOp subOp);

// FUN_0054bd40 -- DAT_00678ba3, in-flight controller 0x00678b98 + 0x0b, raised at the
// head of the space init (0x0054ab68) and dropped on each of its exits (0x0054abf2, 0x0054ac09,
// 0x0054ae8b). The HUD draws test it first (HUD_Core 0x004d56d9, 0x004d8698, HUD_Status
// 0x004db2c3, 0x004e1bb3) and skip the frame while the space init is running.
bool IsSpaceInitInProgress();

// FUN_0054bc80: is the camera FUN_0040f130 hands out (the port's GetClientSoundListenerObject)
// the first-person camera, i.e. .data 0x00678ba4 = in-flight controller 0x00678b98 + 0x0c?
bool IsFirstPersonCameraCurrent();

// FUN_0054bca0: the same test against the docking camera (.data 0x00679634). Caller: the Ship's
// land request (0x00543c11).
bool IsDockingCameraCurrent();

// The tail the script and static cameras run when they take the view and when they give it back
// (0x0051e615 / 0x0051e6f1 and 0x0051e93f / 0x0051e985): IServer slot 57 SPRequestInvincibility
// for the player's ship, so it is invincible while the view is cinematic. Does nothing without
// a player object, which is retail's only guard (the server pointer is not tested).
void NotifyCinematicView(bool active);

// FUN_0054bc10 -- the guarded front door to the switch above, and what the cameras themselves
// call when they want to hand the view back. Retail's guard is the byte at .data 0x00678ba0,
// which is SpaceApp + 0x08 (raised by the space init, dropped by the teardown).
void RequestSpaceCameraMode(const char* modeName);

// FUN_0054bb90 -- the ship's docking code hands the docking camera its fixed Csys
// (orientation then position), raises its view-dirty byte and, when the controller exists,
// switches to "docking". Callers are in Ship (0x00543cbf / 0x00543ec9).
void SetDockingCameraTransform(const Transform* csys);

// FUN_0054bbd0 -- arm the docking fade countdown (FUN_0051ebd0) on the docking camera;
// FDUMPs an ERROR (space.cpp:0x8ad) when that camera is not the active one, then arms it
// regardless. Caller: 0x00543cce.
void BeginDockingCameraSequence(float seconds);

// FUN_0054bb10 -- point the script camera (FUN_0051e3b0) at Object under ScriptName from
// Transform (null keeps the stored one), switch to "script" when the controller exists, and
// raise the latch below. Caller: the IClient REQUESTSPACESCRIPT handler LAB_0053d9d0
// (0x0053d9ff / 0x0053da7f).
void SetupSpaceScriptCamera(IObjRW* object, const Transform* transform, const char* scriptName);

// FUN_0054bc90 -- DAT_00679740 = SpaceApp + 0xba8: set to 1 by FUN_0054bb10, cleared by the
// space frame (0x0054b1fa), the teardown (0x0054af2e) and the ctor. Reader: CommChannel::
// TickVoice (0x004cbc8b).
bool GetSpaceScriptCameraLatch();

// .data 0x0061402c = 0.95f, read at exactly one instruction in the whole PE (0x00549deb).
// It is a cosine: the view direction may rotate by up to ~18.2 degrees across a camera switch
// before the switch counts as a cut.
extern const float SPACE_CAMERA_CUT_COSINE;

// FUN_00549bc0's closing test (0x00549da8). Both orientations are nine floats, row-major; the
// axis compared is COLUMN 2 -- elements 2, 5 and 8. Only a strict, ordered "less than" cuts: a
// NaN anywhere does NOT count as a cut on its own. Having had no previous camera does count,
// unconditionally.
bool SpaceCameraIsHardCut(const float* oldOrientation, const float* newOrientation,
                          bool hadNoPreviousCamera);

// FUN_00549bc0 (RET 8, returns nothing): deactivate the outgoing camera (slot 0x68) and drop the
// sound listener; for a new camera, attach it to the player (slot 0x58), activate it with the
// window's client rect or the surface size (slot 0x64), take the fog colour at its position as
// its clear colour and clear (FUN_0051b500); make it active and the sound listener
// (FUN_0040f140); raise its +0xbc when the view jumps. Passing null deactivates. bForce
// reinstalls even when the camera is already the active one.
void InstallSpaceCamera(CGameCamera* newCam, bool force);

// The camera block of the space teardown FUN_0054aec0 (0x0054aef4): FUN_00518410 on the
// first-person camera releases its cockpit mesh; the calls on the other three cockpit cameras
// are the ICF-folded bare RET 0x00401e90.
void ReleaseSpaceCameraControllerParts();

// DAT_00614028 -- raised by every SwitchSpaceCameraMode call, even the ones that select nothing.
extern unsigned char g_SpaceCameraSwitched;
