// The third-person (chase) camera, one of the cockpit cameras the in-flight controller owns.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the third-person camera).

#pragma once

// Past the shared base camera interface (SpaceCamera.h) it is a CHUDCamera with four methods of
// its own: GetName() (the literal "ThirdPerson"), Attach(), Activate() (registers
// USER_TOGGLE_LEVEL_CAMERA, then CHUDCamera's activate) and Update(). Deactivate() and
// DrawScene() are the derived cameras' shared ones; the rest is CHUDCamera's.

#include "GameCam.h"

#include <stddef.h>

class IBehaviorManager; // Common/IBehaviorManager.h


struct CThirdPersonCamera : CHUDCamera
{
    char const* GetName() override;
    void Attach(IObjRW* object) override;
    bool Activate(int const* viewRect4) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;
    void DrawScene(unsigned layerFlags, unsigned param2) override;
    bool OnEvent(unsigned msgID) override;

private:
    // Written from the "HpCockpit" hardpoint, or the fallback (0, 0, -4.0f) and identity. The
    // solver adds the position to the look offset; the orientation is never read back.
    Vector m_HardpointPos;
    Matrix m_HardpointOrient;

    // The placement Solve() produced; the output transform's translation is also copied from
    // it.
    Vector m_TranslationCache;
    unsigned char m_CameraLevelEnabled;  // gates the auto-level branch; ctor sets 1

    // The look offset vector {0, camera_offset[0], camera_offset[1]} from the ship companion
    // (ctor default {0, 7, 60}).
    float m_LookOffsetX;                  // always 0
    float m_LookOffsetY;                  // ICliObj camera_offset[0]
    float m_LookOffsetZ;                  // ICliObj camera_offset[1]
    // A second offset vector added to it; zeroed by the ctor and on every attach, never
    // written otherwise.
    float m_ExtraOffsetX;
    float m_ExtraOffsetY;
    float m_ExtraOffsetZ;

    // The camera orientation as of the last solve; seeded from the target on a reset.
    Matrix m_ResetOrient;

    Matrix m_TargetOrientB;               // second copy of the target's orientation
    Vector m_LevelAxis;                 // reset to (0, 0, -1)
    float m_PrevAngularRate;              // the last frame's turn rate (rad/s)
    Matrix m_TargetOrientA;               // first copy of the target's orientation

    float m_AngularAcceleration;          // companion CamAngularAccel
    float m_AngularSlerpMultiplier;       // companion CamAngularSlerp
    float m_HorizontalTurnAngle;          // companion CamHorizontalTurnAngle (radians)
    float m_VerticalTurnUpAngle;          // companion CamVerticalTurnUpAngle (radians)
    float m_VerticalTurnDownAngle;        // companion CamVerticalTurnDownAngle (radians)
    float m_TurnLookAheadSlerpAmount;     // companion CamTurnLookAhead

    // The speed tracker Solve() runs every frame. None of these come from the ini.
    float m_PrevSpeed;                    // last frame's speed, for the acceleration
    float m_LookAheadMultiplier;          // ctor 0.05f
    float m_AccelerationLimit;            // ctor 40.0f; scaled by the slack
    float m_SmoothedSpeed;                // what the camera actually follows
    float m_SpeedSlack;                   // integrated (speed - smoothed), never negative
    float m_TurnRateScale;                // ctor 2.0f

    Vector m_UpAxis;                    // the up the camera levels towards
    // The original has a float here that the constructor zeroes; nothing reads it.

    // Set on every exit from the attach; the next update skips its own solve and clears it.
    unsigned char m_Initialised;

public:

    // Opens the cockpit ini and validates it; returns false when the file is missing
    // or the aspect ratio is off, which is exactly when the original emits its two FDUMP
    // warnings.
    bool Load(const char* cockpitINIPath);

    // CHUDCamera's constructor, then this class's defaults (see the .cpp).
    void Construct();

    // The chase-camera solver into `out12`; false (`out12` untouched) when the watcher does not
    // hold a client ship. `reset` seeds the speed tracker, the level axis and the orientation
    // history from the ship.
    bool Solve(Transform* out12, float deltaSeconds, bool reset);

private:
    // Solve()'s phases.
    void ResetTracking(float speed, IBehaviorManager* manager);
    float TrackSpeed(float speed, float deltaSeconds);
    void AutoLevel(Matrix& m, Matrix const* shipRot, IBehaviorManager* manager, float deltaSeconds,
                   Quaternion& qSlerp, Quaternion& qSlerpCopy);
    void TurnAndPlace(Matrix& m, Matrix const* shipRot, Vector const& offsetPlusLookAhead,
                      Vector const& cameraOffset, float deltaSeconds, Vector& pos, Quaternion& qSlerp,
                      Quaternion& qSlerpCopy);
};


// The class name, a plain string literal.
const char* ThirdPersonCameraGetName();


// out9 = a9 * b9 through the cockpit cameras' shared CI3DMathEngine into a local, copied out;
// returns out9. Called by the solver below and from one other place.
Matrix* CockpitMulMatrix(Matrix* out9, const Matrix* a9, const Matrix* b9);
