// The third-person (chase) camera: the object at retail in-flight-controller + 0x1b0, vtable
// .rdata 0x005dbb14, retail size 0x218 (the gap to the turret camera at retail + 0x3c8); the
// port's is 0x214.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the third-person camera).

#pragma once

// The first twenty slots are the shared base camera interface (SpaceCamera.h); past them the
// vtable is HUDCamera's (.rdata 0x005dc08c) with four of its own:
//
//   +0x48  0x0051b700   shared with HUDCamera
//   +0x4c  0x0051b3f0   shared with HUDCamera
//   +0x50  0x0051c8b0   shared with HUDCamera
//   +0x54  0x005187c0   returns the literal "m_ThirdPerson"                  <- own
//   +0x58  0x00518af0   attach                                              <- own
//   +0x5c  0x0051cb90   shared with HUDCamera
//   +0x60  0x005172f0   shared with HUDCamera
//   +0x64  0x00518ad0   register event 0x3f, then HUDCamera's activate      <- own
//   +0x68  0x0051b0b0   the derived cameras' shared deactivate
//   +0x6c  0x00518e40   update                                              <- own
//   +0x70  0x0051ad20   JMP 0x0051da40 (HUDCamera's own 0x70)
//   +0x74  0x0051da70   shared with HUDCamera
//   +0x78  0x0051b250   the derived cameras' shared scene draw
//   +0x7c  0x00517320   shared with HUDCamera

#include "GameCam.h"

#include <stddef.h>

class IBehaviorManager; // Common/IBehaviorManager.h

enum ThirdPersonCameraSlot
{
    TP_CAM_SLOT_GET_NAME = 0x54,
    TP_CAM_SLOT_ATTACH  = 0x58,
    TP_CAM_SLOT_UPDATE  = 0x6c
};

// Field names below are the port's; the OFFSETS are retail's, each traced to the ctor
// (0x00518600), the attach (0x00518af0) or the solver (FUN_00518f20).
struct CThirdPersonCamera : CHUDCamera
{
    char const* GetName() override;
    void Attach(IObjRW* object) override;
    bool Activate(int const* viewRect4) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;
    void DrawScene(unsigned layerFlags, unsigned param2) override;
    bool OnEvent(unsigned msgID) override;

    // Written from the "HpCockpit" hardpoint, or the fallback (0, 0, -4.0f) and identity. The
    // solver adds the position to the look offset; the orientation is never read back.
    Vector m_HardpointPos;              // +0xfc (retail +0x100)
    Matrix m_HardpointOrient;             // +0x108 (retail +0x10c)

    Vector m_TranslationCache;          // +0x12c (retail +0x130)  the placement FUN_00518f20 produced; it is
                                        //         also what the output transform's translation
                                        //         is copied from
    unsigned char m_CameraLevelEnabled;  // +0x138 (retail +0x13c)  gates the auto-level branch; ctor sets 1

    // The look offset vector {+0x13c, +0x140, +0x144} (retail {+0x140, +0x144, +0x148}):
    // {0, camera_offset[0], camera_offset[1]}
    // from the ship companion (ctor default {0, 7, 60}).
    float m_LookOffsetX;                  // +0x13c (retail +0x140)  always 0
    float m_LookOffsetY;                  // +0x140 (retail +0x144)  ICliObj camera_offset[0]
    float m_LookOffsetZ;                  // +0x144 (retail +0x148)  ICliObj camera_offset[1]
    // A second offset vector added to it; zeroed by the ctor and on every attach, never
    // written otherwise.
    float m_ExtraOffsetX;                 // +0x148 (retail +0x14c)
    float m_ExtraOffsetY;                 // +0x14c (retail +0x150)
    float m_ExtraOffsetZ;                 // +0x150 (retail +0x154)
    Matrix m_ResetOrient;                 // +0x154 (retail +0x158)  the camera orientation as of the last solve;
                                        //         seeded from the target on a reset

    Matrix m_TargetOrientB;               // +0x178 (retail +0x17c)  second copy of the target's orientation
    Vector m_LevelAxis;                 // +0x19c (retail +0x1a0)  reset to (0, 0, -1)
    float m_PrevAngularRate;              // +0x1a8 (retail +0x1ac)  the last frame's turn rate (rad/s)
    Matrix m_TargetOrientA;               // +0x1ac (retail +0x1b0)  first copy of the target's orientation

    float m_AngularAcceleration;          // +0x1d0 (retail +0x1d4)  ICliObj retail +0x70
    float m_AngularSlerpMultiplier;       // +0x1d4 (retail +0x1d8)  ICliObj retail +0x74
    float m_HorizontalTurnAngle;          // +0x1d8 (retail +0x1dc)  ICliObj retail +0x78 (radians)
    float m_VerticalTurnUpAngle;          // +0x1dc (retail +0x1e0)  ICliObj retail +0x7c (radians)
    float m_VerticalTurnDownAngle;        // +0x1e0 (retail +0x1e4)  ICliObj retail +0x80 (radians)
    float m_TurnLookAheadSlerpAmount;     // +0x1e4 (retail +0x1e8)  ICliObj retail +0x84

    // The speed tracker FUN_00518f20 runs every frame. None of these come from the ini.
    float m_PrevSpeed;                    // +0x1e8 (retail +0x1ec)  last frame's speed, for the acceleration
    float m_LookAheadMultiplier;          // +0x1ec (retail +0x1f0)  ctor 0.05f
    float m_AccelerationLimit;            // +0x1f0 (retail +0x1f4)  ctor 40.0f; scaled by the slack
    float m_SmoothedSpeed;                // +0x1f4 (retail +0x1f8)  what the camera actually follows
    float m_SpeedSlack;                   // +0x1f8 (retail +0x1fc)  integrated (speed - smoothed), never negative
    float m_TurnRateScale;                // +0x1fc (retail +0x200)  ctor 2.0f

    Vector m_UpAxis;                    // +0x200 (retail +0x204)  the up the camera levels towards
    float m_Unused210;                    // +0x20c (retail +0x210)  zeroed by the ctor, never read
    unsigned char m_Initialised;         // +0x210 (retail +0x214)  set on every exit from the attach; the next
                                        //         update skips its own solve and clears it

    // FUN_005187d0. Opens the cockpit ini and validates it; returns false when the file is missing
    // or the aspect ratio is off, which is exactly when retail emits its two FDUMP warnings.
    bool Load(const char* cockpitINIPath);

    // FUN_00518600: HUDCamera's ctor, the two vptrs, then this class's defaults (see the .cpp).
    void Construct();

    // FUN_00518f20: the chase-camera solver. Out12 = {3x3, position}; false (Out12
    // untouched) when the watcher does not hold a client ship. bReset seeds the speed tracker, the
    // level axis and the orientation history from the ship.
    bool Solve(Transform* out12, float deltaSeconds, bool reset);

private:
    // Solve's phases (FUN_00518f20 runs them inline).
    void ResetTracking(float speed, IBehaviorManager* manager);
    float TrackSpeed(float speed, float deltaSeconds);
    void AutoLevel(Matrix& m, Matrix const* shipRot, IBehaviorManager* manager, float deltaSeconds,
                   Quaternion& qSlerp, Quaternion& qSlerpCopy);
    void TurnAndPlace(Matrix& m, Matrix const* shipRot, Vector const& offsetPlusLookAhead,
                      Vector const& cameraOffset, float deltaSeconds, Vector& pos, Quaternion& qSlerp,
                      Quaternion& qSlerpCopy);
};

// The turret camera sits at retail controller + 0x3c8 and this one at + 0x1b0, so the retail
// class is exactly 0x218 bytes.
static_assert(sizeof(CThirdPersonCamera) == 0x214, "CThirdPersonCamera must be 0x214 (retail 0x218)");
static_assert(offsetof(CThirdPersonCamera, m_HardpointPos) == 0xfc, "TP +0xfc");
static_assert(offsetof(CThirdPersonCamera, m_HardpointOrient) == 0x108, "TP +0x108");
static_assert(offsetof(CThirdPersonCamera, m_TranslationCache) == 0x12c, "TP +0x12c");
static_assert(offsetof(CThirdPersonCamera, m_LookOffsetX) == 0x13c, "TP +0x13c");
static_assert(offsetof(CThirdPersonCamera, m_LookOffsetY) == 0x140, "TP +0x140");
static_assert(offsetof(CThirdPersonCamera, m_LookOffsetZ) == 0x144, "TP +0x144");
static_assert(offsetof(CThirdPersonCamera, m_ExtraOffsetX) == 0x148, "TP +0x148");
static_assert(offsetof(CThirdPersonCamera, m_ExtraOffsetZ) == 0x150, "TP +0x150");
static_assert(offsetof(CThirdPersonCamera, m_TargetOrientB) == 0x178, "TP +0x178");
static_assert(offsetof(CThirdPersonCamera, m_PrevAngularRate) == 0x1a8, "TP +0x1a8");
static_assert(offsetof(CThirdPersonCamera, m_TargetOrientA) == 0x1ac, "TP +0x1ac");
static_assert(offsetof(CThirdPersonCamera, m_AngularAcceleration) == 0x1d0, "TP +0x1d0");
static_assert(offsetof(CThirdPersonCamera, m_TurnLookAheadSlerpAmount) == 0x1e4, "TP +0x1e4");
static_assert(offsetof(CThirdPersonCamera, m_UpAxis) == 0x200, "TP +0x200");
static_assert(offsetof(CThirdPersonCamera, m_Unused210) == 0x20c, "TP +0x20c");
static_assert(offsetof(CThirdPersonCamera, m_Initialised) == 0x210, "TP +0x210");

static_assert(offsetof(CThirdPersonCamera, m_CameraLevelEnabled) == 0x138, "TP +0x138");
static_assert(offsetof(CThirdPersonCamera, m_ResetOrient) == 0x154, "TP +0x154");
static_assert(offsetof(CThirdPersonCamera, m_LevelAxis) == 0x19c, "TP +0x19c");
static_assert(offsetof(CThirdPersonCamera, m_PrevSpeed) == 0x1e8, "TP +0x1e8");
static_assert(offsetof(CThirdPersonCamera, m_LookAheadMultiplier) == 0x1ec, "TP +0x1ec");
static_assert(offsetof(CThirdPersonCamera, m_AccelerationLimit) == 0x1f0, "TP +0x1f0");
static_assert(offsetof(CThirdPersonCamera, m_SmoothedSpeed) == 0x1f4, "TP +0x1f4");
static_assert(offsetof(CThirdPersonCamera, m_SpeedSlack) == 0x1f8, "TP +0x1f8");
static_assert(offsetof(CThirdPersonCamera, m_TurnRateScale) == 0x1fc, "TP +0x1fc");


// Slot 0x54 (0x005187c0): the class name, a plain .rdata literal.
const char* ThirdPersonCameraGetName();


// FUN_0051a140: Out9 = A9 * B9 through DAT_00675220's CI3DMathEngine::MulMatrix into a local,
// copied out; returns Out9. Called by the solver below and from 0x0055c5c9.
Matrix* CockpitMulMatrix(Matrix* out9, const Matrix* a9, const Matrix* b9);
