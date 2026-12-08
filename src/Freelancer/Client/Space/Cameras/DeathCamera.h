// The death camera: the shot that takes over when the player's ship is destroyed. It shakes,
// then drifts away from the wreck while the shake decays.
//
// No constructor of its own: the in-flight controller (retail + 0x60c) calls the CGameCamera ctor,
// writes four floats and swaps the vptr (vtable .rdata 0x005e061c, code at 0x00549371).
//
// Retail: freelancer.exe, the death camera built by the in-flight controller.

#pragma once

// Three slots are its own; the other twelve are CGameCamera's:
//
//   0x58  LAB_00549470  attach: take the object's position and velocity as the drift seed
//   0x60  LAB_00549450  finished: the shake timer has reached exactly zero
//   0x6c  LAB_00549620  update: shake, then drift
//
// The shake is two independent random rotations per frame, one about Y and one about Z, applied
// to a stored orientation rather than to the camera's own -- which is why the class carries a
// nine-float matrix of its own at +0x10c (retail +0x110). The amplitude falls off as the SQUARE of the time
// left in a two-second window, so the shake dies away quickly and smoothly.

#include "GameCam.h"

#include <stddef.h>

// Retail size 0x154 (port 0x150).
struct CDeathCamera : CGameCamera
{
    void Attach(IObjRW* object) override;
    bool IsFinished() override;
    void Update(float deltaSeconds) override;

    // The controller's step for this slot: FUN_0051b2f0, then the four literals, then the vptr.
    // NOT initialised: the shake matrix, the drift accumulator and the shake timer (retail +0x110,
    // +0x134, +0x144); the attach slot does not write them either. Retail relies on whoever set up
    // the death sequence; the port zeroes nothing extra.
    void Construct();

    // The shake timer starts over at the full shake duration.
    void RestartShake() { ShakeTimer = ShakeDuration; }

    // +0x0f4 (retail +0x0f8)  the watched object's world position at the moment of attach. Written by the attach
    // slot and never read again in the exe.
    Vector BasePosition;

    // +0x100 (retail +0x104)  the direction the camera drifts in: the watched object's velocity, clamped to
    // MaxDriftSpeed. With no object at all this becomes (-1, 0, 0).
    Vector DriftDirection;

    Matrix ShakeOrientation;         // +0x10c (retail +0x110)  the matrix the shake rotates and the update copies
    Vector DriftPosition;          // +0x130 (retail +0x134)  the drift accumulator, copied into the world pos
    float DriftSpeed;                // +0x13c (retail +0x140)  controller writes 1.0f
    float ShakeTimer;                // +0x140 (retail +0x144)  counts down; zero means finished
    float ShakeDuration;             // +0x144 (retail +0x148)  controller writes 1.5f
    float DriftDamping;              // +0x148 (retail +0x14c)  controller writes 0.85f
    float MaxDriftSpeed;             // +0x14c (retail +0x150)  controller writes 100.0f
};


inline CSpaceCamera* SpaceCameraOf(CDeathCamera* cam) { return cam; }
