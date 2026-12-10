// The death camera: the shot that takes over when the player's ship is destroyed. It shakes,
// then drifts away from the wreck while the shake decays.
//
// No constructor of its own: the in-flight controller runs the CGameCamera constructor and
// writes four floats.
//
// Retail: freelancer.exe, the death camera built by the in-flight controller.

#pragma once

// Three methods are its own; the rest are CGameCamera's:
//
//   Attach()      take the object's position and velocity as the drift seed
//   IsFinished()  the shake timer has reached exactly zero
//   Update()      shake, then drift
//
// The shake is two independent random rotations per frame, one about Y and one about Z, applied
// to a stored orientation rather than to the camera's own -- which is why the class carries a
// matrix of its own, ShakeOrientation. The amplitude falls off as the SQUARE of the time left
// in a two-second window, so the shake dies away quickly and smoothly.

#include "GameCam.h"

#include <stddef.h>

struct CDeathCamera : CGameCamera
{
    void Attach(IObjRW* object) override;
    bool IsFinished() override;
    void Update(float deltaSeconds) override;

    // The controller's step for this camera: the CGameCamera constructor, then the four floats.
    // ShakeOrientation, DriftPosition and ShakeTimer are not initialised, and Attach() does not
    // write them either. As in the original, they are left to whoever sets up the death
    // sequence; nothing extra is zeroed here.
    void Construct();

    // The shake timer starts over at the full shake duration.
    void RestartShake() { ShakeTimer = ShakeDuration; }

    // The watched object's world position at the moment of attach. Attach() writes it; nothing
    // reads it.
    Vector BasePosition;

    // The direction the camera drifts in: the watched object's velocity, clamped to
    // MaxDriftSpeed. With no object at all this becomes (-1, 0, 0).
    Vector DriftDirection;

    Matrix ShakeOrientation;         // the matrix the shake rotates and the update copies
    Vector DriftPosition;          // the drift accumulator, copied into the world pos
    float DriftSpeed;                // controller writes 1.0f
    float ShakeTimer;                // counts down; zero means finished
    float ShakeDuration;             // controller writes 1.5f
    float DriftDamping;              // controller writes 0.85f
    float MaxDriftSpeed;             // controller writes 100.0f
};


inline CSpaceCamera* SpaceCameraOf(CDeathCamera* cam) { return cam; }
