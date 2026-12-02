// The docking camera: the fixed exterior shot that watches the player's ship fly into a dock
// ring or a base mooring point.
//
// Vtable .rdata 0x005dc2d4, ctor 0x0051ea20, retail in-flight controller + 0xa9c.
//
// Retail: freelancer.exe, the docking camera.

#pragma once

// It never moves yet updates every frame: it holds its position and re-aims at the player's
// ship. Four slots are its own:
//
//   0x58  FUN_0051eaa0  attach:     stops the player ship's steering, then the watcher swap
//   0x64  LAB_0051ea50  activate:   base activate, bars in, clear the fade countdown
//   0x68  FUN_0051ea80  deactivate: bars out, clear the countdown
//   0x6c  LAB_0051eae0  update:     re-aim at the ship, and run the fade countdown
//
// Its own fields, all zeroed by the ctor:
//
//   +0xf4 (retail +0xf8)   m_FadePending   whether the docking fade-out has been armed
//   +0xf8 (retail +0xfc)   m_TotalSeconds   how long the docking sequence lasts
//   +0xfc (retail +0x100)  m_ElapsedSeconds how much of it has gone by
//
// The countdown is what makes the screen fade to black just as the ship reaches the airlock: the
// update fades out once the REMAINING time drops below the fade's own duration, so the fade
// finishes exactly as the sequence does.

#include "Space/Cameras/space_camera_game.h"

struct CDockingCamera : CGameCamera
{
    void Attach(IObjRW* object) override;
    bool IsFinished() override;
    bool Activate(int const* viewRect4) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;

    unsigned char m_FadePending;      // +0x0f4 (retail +0x0f8)  ctor writes 0
    float         m_TotalSeconds;      // +0x0f8 (retail +0x0fc)  ctor writes 0
    float         m_ElapsedSeconds;    // +0xfc (retail +0x100)  ctor writes 0

    // FUN_0051ea20.
    void Construct();

    // FUN_0051ebd0 -- a non-virtual method, called from FUN_0054bc0a. Arms the countdown: the
    // sequence is Seconds long, and the elapsed counter starts at 0.1 (0x3dcccccd) rather than zero.
    void BeginSequence(float seconds);
};

static_assert(sizeof(CDockingCamera) == 0x100, "CDockingCamera is 0x100 (retail 0x104)");
static_assert(offsetof(CDockingCamera, m_FadePending) == 0x0f4, "DC +0x0f4");
static_assert(offsetof(CDockingCamera, m_TotalSeconds) == 0x0f8, "DC +0x0f8");
static_assert(offsetof(CDockingCamera, m_ElapsedSeconds) == 0xfc, "DC +0xfc");
