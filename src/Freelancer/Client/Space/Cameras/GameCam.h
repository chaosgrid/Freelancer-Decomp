// The two intermediate camera classes every concrete in-flight camera derives from.
//
// Retail: freelancer.exe, Client\space\Gamecam.cpp.

#pragma once

// All seven named camera classes share the base's first eighteen methods verbatim and override
// GetVelocity() and SetProperty() with the same pair of functions, so those overrides live in a
// common intermediate, CGameCamera. A second intermediate, CHUDCamera, adds a secondary base and
// is what the four cockpit cameras derive from:
//
//   CSpaceCamera
//     CGameCamera
//       CHUDCamera
//         CFirstPersonCamera
//         CThirdPersonCamera
//         CTurretCamera
//         CRearViewCamera
//       CScriptCamera  (derives from CGameCamera, not CHUDCamera)
//
// The camera interface mixes two calling conventions, and the code keeps the mix (SpaceCamera.h:
// DACOM_API for the first eighteen methods, plain virtual for GetVelocity and SetProperty;
// docs/deviations.md "Cameras: mixed calling convention").

#include "SpaceCamera.h"
#include "Interface/EventHandler.h"

#include "Common/Watchable.h"

#include <stddef.h>

struct SpaceCommand; // SpaceCamera.h

// The methods the CGameCamera layer adds past the base's twenty, by their original slot
// offsets. GetSoundMode() reports the sound environment the frame uses: 2 in CHUDCamera and the
// four cockpit cameras, 1 in CGameCamera and the cameras built on it.
enum GameCameraSlot
{
    GAME_CAM_SLOT_SCALE_ENV_FX   = 0x50,
    GAME_CAM_SLOT_GET_NAME      = 0x54,
    GAME_CAM_SLOT_ATTACH       = 0x58,
    GAME_CAM_SLOT_APPLY_VIEWPORT = 0x5c,
    GAME_CAM_SLOT_HAS_NO_TARGET  = 0x60,
    GAME_CAM_SLOT_ACTIVATE     = 0x64,
    GAME_CAM_SLOT_DEACTIVATE   = 0x68,
    GAME_CAM_SLOT_UPDATE       = 0x6c,
    GAME_CAM_SLOT_COMMAND70    = 0x70,
    GAME_CAM_SLOT_COMMAND74    = 0x74,
    GAME_CAM_SLOT_DRAW_SCENE    = 0x78,
    GAME_CAM_SLOT_SOUND_MODE    = 0x7c,
    GAME_CAM_SLOT_COUNT        = 32          // the table has 32 slots
};

// CGameCamera::m_Flags, read by CGameCamera::Clear().
enum GameCameraFlag
{
    GAME_CAMERA_CLEAR_COLOUR = 0x1, // clear the colour buffer to m_ClearColor
    GAME_CAMERA_CLEAR_DEPTH = 0x2   // clear the depth buffer
};

// The intermediate every named in-flight camera derives from: the watched object, the measured
// velocity, the clear flags and colour, and the scene draw.
struct CGameCamera : CSpaceCamera
{
    ~CGameCamera() = default;
    void GetVelocity(Vector* out3) override;
    int SetProperty(char const* key, char const* value) override;
    virtual void ScaleEnvironmentEffects();
    virtual char const* GetName();
    virtual void Attach(IObjRW* object);
    virtual void ApplyViewport(int const* viewRect4);
    virtual bool IsFinished();
    virtual bool Activate(int const* viewRect4);
    virtual void Deactivate();
    virtual void Update(float deltaSeconds);
    virtual int HandleCommand70(SpaceCommand* command);
    virtual int HandleCommand74(SpaceCommand* command);
    virtual void DrawScene(unsigned layerFlags, unsigned param2);
    virtual int GetSoundMode();

    const BaseWatcher& GetWatched() const { return m_Watched; }
    void ClearWatched() { m_Watched.Set(nullptr); }
    void SetFlags(unsigned char flags) { m_Flags = (unsigned char)(m_Flags | flags); }
    // The three bytes R, G, B at `rgb` become the clear colour.
    void SetClearColor(const unsigned char* rgb);

protected:
    BaseWatcher    m_Watched;          // the watched object
    float          m_BaseHalfFovXDeg;  // 35.0f; re-cached whenever fovx/fovy is set
    // The original has a 4-byte field here that nothing writes or reads.
    float          m_LastPosition[3];  // zeroed; the position as of the last update
    float          m_Velocity[3];      // zeroed; GetVelocity() hands this out

    // The constructor clears its low two bits; bit 0 = clear the colour buffer, bit 1 = clear
    // depth (see Clear()).
    unsigned char  m_Flags;
    unsigned char  m_ClearColor[3];    // R, G, B bytes, read by Clear()
    // The original has two 4-byte fields here that the constructor zeroes; nothing reads them.
    // The original has three bytes here that the constructor zeroes; nothing reads them.

public:
    // Field initialisation only; C++ construction owns the vptrs.
    void Construct();

    // The space frame's per-camera preamble, called right before the camera's DrawScene().
    // Advances the letterbox with the capped frame time, runs Clear() when m_Flags has either
    // clear bit, then sets this camera's viewport ("Gamecam.cpp" line 0x85) and applies it to
    // Win3D.
    void BeginFrame();

    // m_Flags bit 0 clears the colour buffer with m_ClearColor/255 (black first over the
    // whole surface when the letterbox shows and the colour is not black, then the colour inside
    // the camera's viewport), bit 1 adds the depth buffer; the first clear is always full-surface.
    void Clear();

private:
    // Pick the field controller among the StarSys nebulae; every other nebula is queued as a
    // ZItemNebula in bucket 2. Caller: DrawScene.
    void SelectFieldControllers();
    // Every CliAsteroid field becomes far draw nodes. Caller: DrawScene.
    void EnqueueAsteroidFarHelpers();
    // Every TexturePanels instance becomes draw nodes. Caller: DrawScene.
    void EnqueueTexturePanelPieces();
};

// Adds a SECOND base (CEventHandler) with one virtual, OnEvent() (CHUDCamera's own is shared by
// the rear-view camera; the first-person, third-person and turret cameras have their own). An
// input sink: the camera gets first refusal on a command.
struct CHUDCamera : CGameCamera, CEventHandler
{
    ~CHUDCamera() = default;
    char const* GetName() override;
    void Attach(IObjRW* object) override;
    void ApplyViewport(int const* viewRect4) override;
    bool IsFinished() override;
    bool Activate(int const* viewRect4) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;
    // Offer a command to the HUD elements unless a NeuroNet window is up. CGameCamera's own
    // HandleCommand70() and HandleCommand74() return 0.
    int HandleCommand70(SpaceCommand* command) override;
    int HandleCommand74(SpaceCommand* command) override;
    void DrawScene(unsigned layerFlags, unsigned param2) override;
    int GetSoundMode() override;
    bool OnEvent(unsigned msgID) override;

    // The original has three bytes here that the constructor sets to 0, 0 and 1 (the
    // first-person and third-person constructors zero the first two again); nothing reads them.

public:
    void Construct();

    // The Deactivate() of all four cockpit cameras: unregister the event handler from every
    // command, then CHUDCamera's own Deactivate(). Each cockpit camera overrides Deactivate with
    // this shared body.
    void DerivedDeactivate();

    // Decay the cockpit shake amplitude (zero under 1e-4), then raise it from the watched client
    // ship's hit flags and jump effect.
    void UpdateShake();

    // CHUDCamera::UpdateShake, then with a positive amplitude two random rotations of the
    // 3x3 orientation (rows 0/2, then rows 0/1) by angles in [-amp, amp). Called by the cockpit
    // camera updates.
    void ApplyShake(Matrix* orientation);

protected:
    // Defined in SceneObjDraw.cpp. With a watched object, the scene through
    // CGameCamera::DrawScene, a depth clear when the HUD option is on, then the HUD through CHUDCamera::DrawScene. The
    // in-space frame passes layerFlags=0xffff, param2=0. It is the DrawScene() of the
    // rear-view, third-person and turret cameras.
    void DrawSceneAndHUD(unsigned layerFlags, unsigned param2);
};

// The CSpaceCamera subobject is always at offset zero.
inline CSpaceCamera* SpaceCameraOf(CGameCamera* cam) { return cam; }
inline CSpaceCamera* SpaceCameraOf(CHUDCamera* cam)  { return cam; }

// The half-FOV both intermediate constructors start from: 35 degrees.
extern const float GAME_CAMERA_DEFAULT_HALF_FOV_X_DEG;

// The two intermediate classes' own name literals.
const char* GameCameraGetName();
const char* HUDCameraGetName();


// Sets the cockpit shake amplitude to zero; the space init calls it.
void ResetCameraShakeAmount();

// Called by the third-person solver and the turret view. Keeps `m`'s forward column (column 2)
// and rebuilds the other two around `up`: right = normalise(up x F) unless |F . up| >= 0.999,
// when `m`'s column 0 is kept; then C = F x right. `out` is row-major {right, C, F} by column.
// `out` must not alias `m`.
void CameraOrientFromForwardAndUp(Matrix* out, Matrix const* m, const Vector* up);

// The IObjRW the watcher currently holds, or null. The original inlines this at every use
// site.
IObjRW* GameCameraGetTarget(const CGameCamera* cam);

struct CEqObj;
struct IObjRW;

// The object's CEqObj when its class has the ship mask CObject::CLASS_SHIP, else null. The
// original inlines the chain at every use: the CBase sub-object (null-tested), then its CObject.
CEqObj* GameCameraShipOf(IObjRW* object);
// GameCameraShipOf on the watched object.
CEqObj* GameCameraWatchedShip(const CGameCamera* cam);
