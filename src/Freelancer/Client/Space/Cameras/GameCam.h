// The two intermediate camera classes every concrete in-flight camera derives from.
//
// Retail: freelancer.exe, Client\space\Gamecam.cpp.

#pragma once

// All seven named camera classes share the base's first eighteen slots verbatim and override
// exactly slots 0x48 and 0x4c with the same pair of functions, so those overrides live in a
// common intermediate, "GameCamera" (vtable .rdata 0x005dbf5c, ctor 0x0051b2f0). A second
// intermediate, "HUDCamera" (vtable 0x005dc08c, ctor 0x0051ca80), adds a secondary base and is
// what the four cockpit cameras derive from:
//
//   CSpaceCamera        0x000..0x0c0   vtable 0x005c8944, ctor 0x0040f150
//     CGameCamera       0x0c0..0x0f4   vtable 0x005dbf5c, ctor 0x0051b2f0 (retail ..0x0f8)
//       CHUDCamera      0x0f4..0x0fc   vtable 0x005dc08c, ctor 0x0051ca80 (retail 0x0f8..0x100)
//         m_FirstPerson   0x005db944  ctor 0x00517180
//         m_ThirdPerson   0x005dbb14  ctor 0x00518600
//         Turret        0x005dbcc4
//         m_RearView      0x005dbe24  ctor 0x0051ad30
//       ScriptCamera    0x005dc164  (derives from CGameCamera, not CHUDCamera)
//
// Calling conventions: the camera vtable MIXES two. Slots 0x00..0x44 take `this` as an explicit
// stack argument (0x0051b431 calls slot 0x18 as `push edi; call [ecx+0x18]`); 0x48 and 0x4c are
// __thiscall (0x0051b3fe). The port reproduces the mix (SpaceCamera.h: DACOM_API/stdcall for
// 0x00..0x44, plain virtual for GetVelocity and SetProperty; docs/deviations.md "Cameras: mixed calling
// convention").

#include "SpaceCamera.h"
#include "Interface/EventHandler.h"

#include "Common/Watchable.h"    // BaseWatcher — retail type at CGameCamera+0xc0

#include <stddef.h>

struct SpaceCommand; // Interface/EventHandler.h

// Extra vtable slots the GameCamera layer adds past the base's twenty, with the retail
// addresses of the implementations each concrete class installs.
//
//   +0x50  0x0051c8b0 (m_FirstPerson uses 0x00401e90 instead)
//   +0x54  the class name literal
//   +0x58  attach: GameCamera 0x0051b3c0, others their own
//   +0x5c  0x0051cb90 / GameCamera 0x0051b490
//   +0x60  0x005172f0 "no object watched"
//   +0x64  per class
//   +0x68  0x0051b0b0 / GameCamera 0x0051b480 (tail-jumps to 0x00401e90)
//   +0x6c  per class
//   +0x70  0x0051ad20 (tail-jumps to 0x0051da40) / GameCamera 0x0053e180
//   +0x74  0x0051da70
//   +0x78  0x0051b250 / GameCamera 0x0051c200
//   +0x7c  the sound environment the frame hands FUN_00428030 (0x0054b0b9): LAB_00517320
//          (`MOV EAX,2`) in HUDCamera and all four cockpit cameras, LAB_0051ca40 (`MOV EAX,1`)
//          in GameCamera and the cameras built on it (.rdata 0x005dbfd8, 0x005dc1e0, 0x005dc350)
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
    GAME_CAM_SLOT_COUNT        = 32          // the vtable is 32 slots, 0x80 bytes (HUDCamera's
                                           // 0x005dc08c..0x005dc108, the name string at 0x005dc10c)
};

// CGameCamera::Flags (+0xe4, retail +0xe8), read by FUN_0051b500 (CGameCamera::Clear).
enum GameCameraFlag
{
    GAME_CAMERA_CLEAR_COLOUR = 0x1, // clear the colour buffer to m_ClearColor
    GAME_CAMERA_CLEAR_DEPTH = 0x2   // clear the depth buffer
};

// Retail layout, every offset traced to the store in FUN_0051b2f0.
struct CGameCamera : CSpaceCamera
{
    ~CGameCamera() = default;
    void GetVelocity(Vector* out3) override;
    int SetProperty(char const* key, char const* value) override;
    virtual void ScaleEnvironmentEffects();               // formerly slot +0x50
    virtual char const* GetName();                        // formerly slot +0x54
    virtual void Attach(IObjRW* object);                   // formerly slot +0x58
    virtual void ApplyViewport(int const* viewRect4);     // formerly slot +0x5c
    virtual bool IsFinished();                           // formerly slot +0x60
    virtual bool Activate(int const* viewRect4);          // formerly slot +0x64
    virtual void Deactivate();                           // formerly slot +0x68
    virtual void Update(float deltaSeconds);              // formerly slot +0x6c
    virtual int HandleCommand70(SpaceCommand* command);           // formerly slot +0x70
    virtual int HandleCommand74(SpaceCommand* command);           // formerly slot +0x74
    virtual void DrawScene(unsigned layerFlags, unsigned param2); // formerly slot +0x78
    virtual int GetSoundMode();                          // formerly slot +0x7c


    BaseWatcher    m_Watched;          // +0x0c0  Common.dll BaseWatcher (sizeof 8)
    float          m_BaseHalfFovXDeg;  // +0x0c8  35.0f; re-cached whenever fovx/fovy is set
    // Retail has a dword at +0x0cc that nothing reads or writes; the port leaves it out, so every
    // member below (and every member of the derived cameras) sits 4 lower than in retail.
    float          m_LastPosition[3];  // +0x0cc (retail +0x0d0)  zeroed; the position as of the last update
    float          m_Velocity[3];      // +0x0d8 (retail +0x0dc)  zeroed; slot 0x48 hands this out
    unsigned char  m_Flags;            // +0x0e4 (retail +0x0e8)  the ctor clears its low two bits; bit 0 = clear the
                                     //         colour buffer, bit 1 = clear depth (FUN_0051b500)
    unsigned char  m_ClearColor[3];    // +0x0e5 (retail +0x0e9)  R, G, B bytes (written at 0x0051c303, 0x0051c881,
                                     //         0x00549cfe; read by FUN_0051b500)
    // +0xe8..+0xf2 (retail +0xec..+0xf6): zeroed by the ctor; no access in the camera code
    // (0x00516f00..0x0051e200) but the ctor's stores.
    unsigned       m_FieldEC;          // +0x0e8 (retail +0x0ec)  ctor 0, never read
    unsigned       m_FieldF0;          // +0x0ec (retail +0x0f0)  ctor 0, never read
    unsigned char  m_FlagF4;          // +0x0f0 (retail +0x0f4)
    unsigned char  m_FlagF5;          // +0x0f1 (retail +0x0f5)
    unsigned char  m_FlagF6;          // +0x0f2 (retail +0x0f6)

    // Field initialisation only; C++ construction owns the vptrs.
    void Construct();

    // FUN_0051b4b0 (non-virtual, thiscall): the space frame's per-camera preamble, called from
    // FUN_0054b000 at 0x0054b0fd right before the camera's slot 0x78. Advances the letterbox with
    // the capped frame time (FUN_0041a420), runs FUN_0051b500 when m_Flags has either clear bit, then
    // sets this camera's viewport (FUN_00422610, "Gamecam.cpp" line 0x85) and applies it to Win3D
    // (FUN_00422950).
    void BeginFrame();

    // FUN_0051b500: m_Flags bit 0 clears the colour buffer with m_ClearColor/255 (black first over the
    // whole surface when the letterbox shows and the colour is not black, then the colour inside
    // the camera's viewport), bit 1 adds the depth buffer; the first clear is always full-surface.
    void Clear();

private:
    // FUN_0051b730: pick the field controller among the StarSys nebulae; every other nebula is
    // queued as a ZItemNebula in bucket 2. Caller: DrawScene.
    void SelectFieldControllers();
    // FUN_0051ba20: every CliAsteroid field becomes far draw nodes. Caller: DrawScene.
    void EnqueueAsteroidFarHelpers();
    // FUN_0051be10: every TexturePanels instance becomes draw nodes. Caller: DrawScene.
    void EnqueueTexturePanelPieces();
};

// The HUDCamera ctor's first own write is the vptr at retail +0xf8, so retail's CGameCamera is
// exactly 0xf8 (the port's 0xf4).
static_assert(sizeof(CGameCamera) == 0x0f4, "CGameCamera must be 0xf4 (retail 0xf8)");
static_assert(offsetof(CGameCamera, m_Watched) == 0x0c0, "GC +0x0c0");
static_assert(offsetof(CGameCamera, m_BaseHalfFovXDeg) == 0x0c8, "GC +0x0c8");
static_assert(offsetof(CGameCamera, m_LastPosition) == 0x0cc, "GC +0x0cc");
static_assert(offsetof(CGameCamera, m_Velocity) == 0x0d8, "GC +0x0d8");
static_assert(offsetof(CGameCamera, m_Flags) == 0x0e4, "GC +0x0e4");
static_assert(offsetof(CGameCamera, m_FieldEC) == 0x0e8, "GC +0x0e8");
static_assert(offsetof(CGameCamera, m_FieldF0) == 0x0ec, "GC +0x0ec");
static_assert(offsetof(CGameCamera, m_FlagF4) == 0x0f0, "GC +0x0f0");
static_assert(offsetof(CGameCamera, m_FlagF6) == 0x0f2, "GC +0x0f2");

// FUN_0051ca80. Adds a SECOND base (CEventHandler) whose vptr lives at +0xf4 (retail +0xf8), with one virtual
// (abstract table .rdata 0x005cbed8; implementations 0x0051d7f0 for HUDCamera and m_RearView,
// 0x0051a190 for m_ThirdPerson). An input sink: the camera gets first refusal on a command.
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
    // Slots 0x70 (FUN_0051da40 / LAB_0051ad20) and 0x74 (LAB_0051da70): offer a command to the
    // HUD elements unless a NeuroNet window is up. GameCamera's own 0x70/0x74 (LAB_0053e180)
    // return 0.
    int HandleCommand70(SpaceCommand* command) override;
    int HandleCommand74(SpaceCommand* command) override;
    void DrawScene(unsigned layerFlags, unsigned param2) override;
    int GetSoundMode() override;
    bool OnEvent(unsigned msgID) override;

    unsigned char m_FlagFC;          // +0x0f8 (retail +0x0fc)  ctor sets 0
    unsigned char m_FlagFD;          // +0x0f9 (retail +0x0fd)  only the m_FirstPerson ctor clears it
    unsigned char m_FlagFE;          // +0x0fa (retail +0x0fe)  ctor sets 1

    void Construct();

    // FUN_0051b0b0 -- slot 0x68 of all four HUDCamera subclasses (m_FirstPerson .rdata 0x005db9ac,
    // m_ThirdPerson 0x005dbb7c, Turret 0x005dbd2c, m_RearView 0x005dbe8c): unregister the Event::Handler
    // face (retail +0xf8) from every command (FUN_00576190), then HUDCamera's own slot 0x68 (FUN_0051cb70).
    // Each cockpit camera overrides Deactivate with this shared body.
    void DerivedDeactivate();

    // FUN_0051db00: decay the cockpit shake amplitude DAT_00675294 by DAT_0061373c (zero under
    // 1e-4), then raise it from the watched client ship's hit flags (Gameobj +0x18c) and jump effect
    // (+0x158/+0x188).
    void UpdateShake();

    // FUN_0051dbd0: CHUDCamera::UpdateShake, then with a positive amplitude two random rotations of the
    // 3x3 orientation (rows 0/2, then rows 0/1) by angles in [-amp, amp). Called by the m_FirstPerson
    // and m_RearView updates.
    void ApplyShake(Matrix* orientation);
};

// The m_RearView ctor's first own write is retail +0x100, so retail's CHUDCamera is exactly 0x100
// (the port's 0xfc).
static_assert(sizeof(CHUDCamera) == 0xfc, "CHUDCamera must be 0xfc (retail 0x100)");
static_assert(offsetof(CHUDCamera, m_FlagFC) == 0x0f8, "HC +0x0f8");
static_assert(offsetof(CHUDCamera, m_FlagFE) == 0x0fa, "HC +0x0fa");

// The CSpaceCamera subobject is always at offset zero.
inline CSpaceCamera* SpaceCameraOf(CGameCamera* cam) { return cam; }
inline CSpaceCamera* SpaceCameraOf(CHUDCamera* cam)  { return cam; }

// The half-FOV both intermediate ctors start from: 0x420c0000.
extern const float GAME_CAMERA_DEFAULT_HALF_FOV_X_DEG;

// Slot 0x54: the two intermediate classes' own name literals (0x0051b3b0 and 0x0051cac0).
const char* GameCameraGetName();
const char* HUDCameraGetName();


// The space init's store DAT_00675294 = 0 (0x0054ad78).
void ResetCameraShakeAmount();

// FUN_00516fe0 (called by the third-person solver FUN_00518f20 and the turret FUN_0051a7d0).
// Keeps M's forward column (column 2) and rebuilds the other two around Up:
// right = normalise(Up x F) unless |F . Up| >= 0.999, when M's column 0 is kept; then
// C = F x right. Out is row-major {right, C, F} by column. Out must not alias M.
void CameraOrientFromForwardAndUp(Matrix* out, Matrix const* m, const Vector* up);

// The IObjRW the watcher currently holds, or null. Retail spells this `watched - 8` inline at
// every use site.
IObjRW* GameCameraGetTarget(const CGameCamera* cam);

struct CEqObj;
struct IObjRW;

// The object's CEqObj when its class has ship mask 0x503, else null. Retail inlines the chain
// at every use: the CBase sub-object (IObjRW + 0x0c, null-tested), then CBase::Object (+0x10).
CEqObj* GameCameraShipOf(IObjRW* object);
// GameCameraShipOf on the watched object.
CEqObj* GameCameraWatchedShip(const CGameCamera* cam);
