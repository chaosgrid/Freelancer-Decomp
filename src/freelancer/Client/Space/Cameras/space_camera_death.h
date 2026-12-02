// The death camera: the shot that takes over when the player's ship is destroyed. It shakes,
// then drifts away from the wreck while the shake decays.
//
// No constructor of its own: the in-flight controller (+ 0x60c) calls the CGameCamera ctor,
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
// nine-float matrix of its own at +0x110. The amplitude falls off as the SQUARE of the time
// left in a two-second window, so the shake dies away quickly and smoothly.

#include "Space/Cameras/space_camera_game.h"

#include <stddef.h>

struct CDeathCamera : CGameCamera
{
    void Attach(IObjRW* object) override;
    bool IsFinished() override;
    void Update(float deltaSeconds) override;


    // +0x0f8  the watched object's world position at the moment of attach. Written by the attach
    // slot and never read again in the exe.
    Vector m_BasePosition;

    // +0x104  the direction the camera drifts in: the watched object's velocity, clamped to
    // m_MaxDriftSpeed. With no object at all this becomes (-1, 0, 0).
    Vector m_DriftDirection;

    Matrix m_ShakeOrientation;         // +0x110  the matrix the shake rotates and the update copies
    Vector m_DriftPosition;          // +0x134  the drift accumulator, copied into the world pos
    float m_DriftSpeed;                // +0x140  controller writes 1.0f
    float m_ShakeTimer;                // +0x144  counts down; zero means finished
    float m_ShakeDuration;             // +0x148  controller writes 1.5f
    float m_DriftDamping;              // +0x14c  controller writes 0.85f
    float m_MaxDriftSpeed;             // +0x150  controller writes 100.0f
};

static_assert(sizeof(CDeathCamera) == 0x154, "CDeathCamera is 0x154");
static_assert(offsetof(CDeathCamera, m_BasePosition) == 0x0f8, "DthC +0x0f8");
static_assert(offsetof(CDeathCamera, m_DriftDirection) == 0x104, "DthC +0x104");
static_assert(offsetof(CDeathCamera, m_ShakeOrientation) == 0x110, "DthC +0x110");
static_assert(offsetof(CDeathCamera, m_DriftPosition) == 0x134, "DthC +0x134");
static_assert(offsetof(CDeathCamera, m_DriftSpeed) == 0x140, "DthC +0x140");
static_assert(offsetof(CDeathCamera, m_ShakeTimer) == 0x144, "DthC +0x144");
static_assert(offsetof(CDeathCamera, m_ShakeDuration) == 0x148, "DthC +0x148");
static_assert(offsetof(CDeathCamera, m_DriftDamping) == 0x14c, "DthC +0x14c");
static_assert(offsetof(CDeathCamera, m_MaxDriftSpeed) == 0x150, "DthC +0x150");

// The controller's step for this slot: FUN_0051b2f0, then the four literals, then the vptr.
// NOT initialised: the shake matrix (+0x110), the drift accumulator (+0x134) and the shake timer
// (+0x144); the attach slot does not write them either. Retail relies on whoever set up the death
// sequence; the port zeroes nothing extra.
void DeathCameraConstruct(CDeathCamera* cam);


inline CSpaceCamera* SpaceCameraOf(CDeathCamera* cam) { return cam; }
