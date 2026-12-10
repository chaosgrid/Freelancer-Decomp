// The base in-flight camera: CSpaceCamera implements the common 20-method ICamera prefix, and
// CGameCamera and the concrete camera modes derive from it.
//
// Retail: freelancer.exe, the camera base class.

#pragma once

#include "Common/CmnMisc.h"
#include "Math/Math3D.h"

#include <cstddef>

struct CSpaceCamera;
struct CGameCamera;
struct IObjRW;

// Slot ids, in bytes, as the original indexes them. GetVelocity and SetProperty are plain
// virtuals; the rest are DACOM_API.
enum SpaceCameraSlot
{
    CAM_SLOT_QUERY0            = 0x00,  // *out = 0; return -1
    CAM_SLOT_IS_A               = 0x04,  // return 1
    CAM_SLOT_IS_A2              = 0x08,  // the same function, second slot
    CAM_SLOT_GET_POSITION       = 0x0c,  // &WorldXform.translation
    CAM_SLOT_GET_ORIENTATION    = 0x10,  // &WorldXform.rotation
    CAM_SLOT_GET_VIEWPORT       = 0x14,  // Viewport
    CAM_SLOT_GET_HALF_FOV_X_DEG    = 0x18,  // HalfFovXDeg
    CAM_SLOT_GET_FOV_Y_DEG        = 0x1c,  // FovYDeg
    CAM_SLOT_GET_Z_NEAR          = 0x20,  // ZNear
    CAM_SLOT_GET_Z_FAR           = 0x24,  // ZFar
    CAM_SLOT_GET_ASPECT         = 0x28,  // Aspect
    CAM_SLOT_GET_X_SCALE_OVER_NEAR = 0x2c,  // XScale / ZNear
    CAM_SLOT_GET_Y_SCALE_OVER_NEAR = 0x30,  // YScale / ZNear
    CAM_SLOT_PROJECT           = 0x34,  // (this, &x, &y, &z, worldPoint)
    CAM_SLOT_UNPROJECT         = 0x38,
    CAM_SLOT_CLASSIFY_SPHERE    = 0x3c,  // 1 = out, 3 = straddling, 4 = in
    CAM_SLOT_GET_VIEW_TRANSFORM  = 0x40,  // lazily rebuilds ViewXform
    CAM_SLOT_PROJECT_VEC        = 0x44,  // (this, outVec, worldPoint)
    CAM_SLOT_GET_VELOCITY       = 0x48,  // writes a zero vector
    CAM_SLOT_SET_PROPERTY       = 0x4c   // "fovx" / "fovy" / "znear" / "zfar"
};

// The base in-flight camera, laid out as in the original. The world and view blocks are each
// one Transform: an orientation followed by a position.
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

    void MarkViewDirty() { ViewDirty = 1; }
    // Row 0 of the cached view minus Shear times row 2, and the view position's x likewise:
    // x' = x - Shear * z.
    void ShearView(double shear);
    void RaiseCut() { Cut = 1; }
    void ClearCut() { Cut = 0; }

    // +0x004  orientation (row-major; ctor writes identity), then position
    Transform WorldXform;
    unsigned char ViewDirty;   // +0x034  ctor sets 1; GetViewTransform() clears it after rebuilding
    // +0x038  cached transpose(World), then cached -(World * WorldPos)
    Transform ViewXform;
    float  ScreenCenterX;       // +0x068  NOT initialised by the base ctor
    float  ScreenCenterY;       // +0x06c  NOT initialised by the base ctor
    float  HalfWidth;           // +0x070  320.0f
    float  HalfHeight;          // +0x074  240.0f
    float  XScale;              // +0x078  HalfWidth / tan(HalfFovX)
    float  YScale;              // +0x07c  -(HalfHeight / (0.75 * tan(HalfFovX)))
    Vector  PlaneX;           // +0x080  normalise(1, 0, tan(HalfFovX))
    Vector  PlaneY;           // +0x08c  normalise(0, 1, 0.75 * tan(HalfFovX))
    float  HalfFovXDeg;         // +0x098  35.0f
    float  FovYDeg;             // +0x09c  atan(0.75 * tan(HalfFovX)) in degrees
    float  Aspect;              // +0x0a0  1.3333334f
    float  ZNear;               // +0x0a4  3.0f
    float  ZFar;                // +0x0a8  250000.0f
    // +0x0ac  the viewport, as Common's ViewRect: left, top, right, bottom in pixels, four INTS.
    // GetViewport() hands the whole thing out and the base ctor leaves it alone -- it is
    // SetViewport() (and its two-argument twin SetViewportEx()) that fills it in, deriving the
    // aspect, the half-extents, the screen centre and both frustum planes from it.
    int    Viewport[4];
    unsigned char Cut;         // +0x0bc  the view jumped this frame: set on a hard cut, cleared after the scene draw

    // Explicit field initialization; the C++ object already owns its vptr.
    void Construct();

    // A NON-virtual method. Takes the HALF horizontal angle in degrees, stores it in
    // HalfFovXDeg, derives the vertical half-angle in FovYDeg through the live aspect and
    // rebuilds both frustum planes and both screen scales. The ctor and the "fovx" branch of
    // SetProperty() are inlined copies of exactly this; the CGameCamera ctor calls it.
    void SetHalfFovX(float halfFovXDeg);

    // The vertical twin of the one above: stores FovYDeg, derives the horizontal half-angle in
    // HalfFovXDeg through the live aspect, then rebuilds both frustum planes and both screen
    // scales. The "fovy" branch of SetProperty() is an inlined copy; ShipViewControl's draw
    // calls it.
    void SetFovY(float fovYDeg);

    // The other non-virtual rebuild, and the mirror image of the one above: the
    // HALF-FOV is held fixed and the VIEWPORT changes, so the aspect comes out of the rectangle
    // rather than out of the ini. Stores the four edges in Viewport, derives the aspect, both
    // half-extents, the screen centre and the vertical half-angle, then rebuilds the two frustum
    // planes and both screen scales.
    //
    // ViewRect4 is Common's ViewRect: left, top, right, bottom, INCLUSIVE (extents are
    // `right - left + 1` and `bottom - top + 1`).
    //
    // Always returns true; its callers (CGameCamera::Activate) still branch on it.
    bool SetViewport(const int* viewRect4);

    // The same body as SetViewport() with two differences: it takes a second argument and it
    // returns nothing. The second argument is never read. The original has both overloads, so
    // both are here.
    void SetViewportEx(const int* viewRect4, int unusedFlag);

    // ZNear and ZFar written.
    void SetNearFar(float zNear, float zFar);

    // With options 0x25, 0x24 and 0x28 all on, walk the environment-effect list around the
    // first-person cockpit draw: before, each entry's begin method with (camera, 1.0f), or its
    // scale set to 1.0f when fully inside a field; after, each entry's end method with
    // (camera, 1.0f). The first-person DrawScene() calls both.
    void EnvFXBeginCockpitPass();
    void EnvFXEndCockpitPass();

    // The camera-space point on the near plane under a screen pixel:
    // ((x - cx) * (znear / xscale), (y - cy) * (znear / yscale), -znear).
    void ScreenToNearPlane(Vector& out, float screenX, float screenY) const;

private:
    // The X frustum plane and XScale, and the Y plane and YScale, as every projection
    // rebuild inlines them.
    void RebuildPlaneX(double tanX);
    void RebuildPlaneY(double tanY);
};

// The base subobject is exactly 0xc0 bytes: the base ctor's highest write is the byte at
// +0xbc, and the third-person camera derived from it puts its own first field at +0xc0.
static_assert(sizeof(CSpaceCamera) == 0xc0, "CSpaceCamera must be 0xc0");

inline ICamera* AsCamera(CSpaceCamera* cam) { return cam; }

// Not in the original (Widescreen.h): the Hor+ factor for this camera's stored viewport.
// HalfFovXDeg is the horizontal half-angle on a 4:3 surface; the planes, XScale and FovYDeg use
// tan(HalfFovXDeg) times this factor.
double SpaceCameraHorPlusScale(const CSpaceCamera* cam);

// The eight cameras CSpaceApp::SwitchCameraMode selects between, all members of the in-flight
// controller.
enum SpaceCameraMode
{
    SPACE_CAMERA_FIRST_PERSON = 0,
    SPACE_CAMERA_THIRD_PERSON = 1,
    SPACE_CAMERA_TURRET      = 2,
    SPACE_CAMERA_REARVIEW    = 3,
    SPACE_CAMERA_DEATH       = 4,
    SPACE_CAMERA_SCRIPT      = 5,
    SPACE_CAMERA_STATIC      = 6,
    SPACE_CAMERA_DOCKING     = 7,
    SPACE_CAMERA_COUNT       = 8
};

// The in-flight camera controller's functions (the camera switch, the active camera, the
// docking and script cameras) are static members of CSpaceApp (SpaceApp.h).

// The first-person, third-person and turret cameras inside the in-flight controller. Caller:
// the tunnel particle's visibility test.
CGameCamera* GetFirstPersonSpaceCamera();
CGameCamera* GetThirdPersonSpaceCamera();
CGameCamera* GetTurretSpaceCamera();

// SpaceCommand::ActivateSubOp of the activate-item command.
enum ActivateSubOp
{
    ACTIVATE_SUB_OP_DEACTIVATE = 0, // the equipment off
    ACTIVATE_SUB_OP_ACTIVATE = 1,   // on
    ACTIVATE_SUB_OP_TOGGLE = 2,
    ACTIVATE_SUB_OP_EXCLUSIVE = 3,  // on, and every other of the same type off (next / previous item)
    ACTIVATE_SUB_OP_SYNC_TYPE = 4   // every equipment of the type takes this one's active state
};

// The command record SpaceSendCommand() routes and the watched ship reads. HUD_Button's click
// zeroes it, sets PostedFlag = 1 and the id; the other posters fill the target or equipment
// fields as well. The original's record is 0x28 bytes (zeroed and copied whole). Apart from the
// zeroing, its +0x04..+0x0f and +0x24/+0x25 are written only by raw-input posters this tree does
// not have, and read only by a test that is always false; both blocks are left out here (0x1c
// bytes). The original's offsets are given in brackets.
struct SpaceCommand
{
    int ID;                        // +0x00 the USER_* id; 0 ends routing after the camera's first look
    union
    {
        unsigned ObjectID;         // +0x04 (retail +0x10) USER_SET_TARGET: the target's object id
        struct
        {
            // +0x04 (retail +0x10) USER_USE_ITEM / USER_ACTIVATE_ITEM: the equipment id; 0 with
            // EquipIDHigh 0: none
            unsigned short EquipID;
            // +0x06 (retail +0x12) the high half: tested with EquipID, zeroed when it is set
            unsigned short EquipIDHigh;
        };
    };
    union
    {
        unsigned SubObjectID;      // +0x08 (retail +0x14) USER_SET_TARGET: the target's sub-object id
        // +0x08 (retail +0x14) USER_ACTIVATE_ITEM: an ActivateSubOp; the ship's handler rewrites
        // it to ACTIVATE_SUB_OP_EXCLUSIVE
        int ActivateSubOp;
    };
    Vector TargetPos;              // +0x0c (retail +0x18) USER_USE_ITEM's fire target
    unsigned char PostedFlag;      // +0x18 (retail +0x26) 1 at every poster; never read
};
static_assert(offsetof(SpaceCommand, EquipID) == 0x04, "command equipID @ +0x04");
static_assert(offsetof(SpaceCommand, ObjectID) == 0x04, "command objectID @ +0x04");
static_assert(offsetof(SpaceCommand, ActivateSubOp) == 0x08, "command activateSubOp @ +0x08");
static_assert(offsetof(SpaceCommand, TargetPos) == 0x0c, "command targetPos @ +0x0c");
static_assert(sizeof(SpaceCommand) == 0x1c, "command record is 0x1c bytes (retail 0x28)");

// Route a command through the in-flight camera controller. False when no controller exists;
// otherwise the active camera sees it through HandleCommand70(), a record whose id is then 0 is
// consumed, HandleCommand74() may consume it, and ids above 0xe go on to the watched client
// ship's command handler. True whenever the controller exists and the id is above 0xe or a
// camera consumed it.
bool SpaceSendCommand(SpaceCommand* command);

// USER_SET_TARGET through SpaceSendCommand: a zeroed record with the target's object and
// sub-object ids and PostedFlag 1. The original writes it out inline at each poster.
bool SpaceSendSetTarget(unsigned objectID, unsigned subObjectID);

// USER_ACTIVATE_ITEM through SpaceSendCommand: a zeroed record with the equipment id, the
// sub-operation and PostedFlag 1 (written out inline at two posters in the original).
bool SpaceSendActivateItem(unsigned short equipID, ActivateSubOp subOp);

// Is the camera GetClientSoundListenerObject() hands out the first-person camera?
bool IsFirstPersonCameraCurrent();

// The tail the script and static cameras run when they take the view and when they give it
// back: IServer::SPRequestInvincibility for the player's ship, so it is invincible while the
// view is cinematic. Does nothing without a player object, which is the only guard (the server
// pointer is not tested, as in the original).
void NotifyCinematicView(bool active);

// 0.95f. It is a cosine: the view direction may rotate by up to ~18.2 degrees across a camera
// switch before the switch counts as a cut.
extern const float SPACE_CAMERA_CUT_COSINE;

// CSpaceApp::InstallCamera's closing test. Both orientations are nine floats, row-major; the
// axis compared is COLUMN 2 -- elements 2, 5 and 8. Only a strict, ordered "less than" cuts: a
// NaN anywhere does NOT count as a cut on its own. Having had no previous camera does count,
// unconditionally.
bool SpaceCameraIsHardCut(const float* oldOrientation, const float* newOrientation,
                          bool hadNoPreviousCamera);

// Raised by every CSpaceApp::SwitchCameraMode call, even the ones that select nothing.
extern unsigned char g_SpaceCameraSwitched;
