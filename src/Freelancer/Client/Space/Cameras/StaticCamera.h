// The static in-flight camera: the one a cutscene parks somewhere and leaves.
//
// Retail: freelancer.exe, the static camera.

#pragma once

// No fields of its own: the controller constructor runs the CGameCamera constructor and nothing
// more. Three overridden methods:
//
//   Activate()         base activate, bars in, tell the ship the view is cinematic
//   Deactivate()       the mirror image, bars out
//   HandleCommand74()  USER_CANCEL hands the view back to the player
//
// Everything else, including the per-frame update, is CGameCamera's.

#include "GameCam.h"

struct CStaticCamera : CGameCamera
{
    bool Activate(int const* viewRect4) override;
    void Deactivate() override;
    int HandleCommand74(SpaceCommand* command) override;

};

// The controller constructor's step for this camera: the CGameCamera constructor, nothing more.
void StaticCameraConstruct(CStaticCamera* cam);
