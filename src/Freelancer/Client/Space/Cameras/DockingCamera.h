// The docking camera: the fixed exterior shot that watches the player's ship fly into a dock
// ring or a base mooring point.
//
// Retail: freelancer.exe, the docking camera.

#pragma once

// It never moves yet updates every frame: it holds its position and re-aims at the player's
// ship. Four methods are its own:
//
//   Attach()      stops the player ship's steering, then swaps the watched object
//   Activate()    base activate, bars in, clear the fade countdown
//   Deactivate()  bars out, clear the countdown
//   Update()      re-aim at the ship, and run the fade countdown
//
// Its own fields, all zeroed by the constructor:
//
//   m_FadePending    whether the docking fade-out has been armed
//   m_TotalSeconds   how long the docking sequence lasts
//   m_ElapsedSeconds how much of it has gone by
//
// The countdown is what makes the screen fade to black just as the ship reaches the airlock: the
// update fades out once the REMAINING time drops below the fade's own duration, so the fade
// finishes exactly as the sequence does.

#include "GameCam.h"

struct CDockingCamera : CGameCamera
{
    void Attach(IObjRW* object) override;
    bool IsFinished() override;
    bool Activate(int const* viewRect4) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;

private:
    unsigned char m_FadePending;      // ctor writes 0
    float         m_TotalSeconds;      // ctor writes 0
    float         m_ElapsedSeconds;    // ctor writes 0

public:
    void Construct();

    // A non-virtual method. Arms the countdown: the sequence is `seconds` long, and the elapsed
    // counter starts at 0.1 rather than zero.
    void BeginSequence(float seconds);
};
