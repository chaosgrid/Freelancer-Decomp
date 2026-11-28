// The static in-flight camera: the one a cutscene parks somewhere and leaves.
//
// Vtable .rdata 0x005e0594, in-flight controller + 0x9a4.
//
// Retail: freelancer.exe, the static camera.

#pragma once

// No fields of its own: the controller ctor calls the FGameCamera ctor (FUN_0051b2f0) and then
// overwrites the vptr (0x005493c6), and the docking camera at controller + 0xa9c is exactly 0xf8
// past it. Three overridden slots:
//
//   0x64  LAB_0051e920  activate:   base activate, bars in, tell the ship the view is cinematic
//   0x68  LAB_0051e980  deactivate: the mirror image, bars out
//   0x74  LAB_0051e9d0  event:      event 15 hands the view back to the player
//
// Everything else, including the per-frame update, is FGameCamera's.

#include "Space/Cameras/space_camera_game.h"

struct FStaticCamera : FGameCamera
{
    bool Activate(int const* ViewRect4) override;
    void Deactivate() override;
    int HandleCommand74(FSpaceCommand* Command) override;

};

static_assert(sizeof(FStaticCamera) == 0x0f8, "FStaticCamera adds nothing to FGameCamera");

// The controller ctor's step for this slot: FUN_0051b2f0 then the vptr, nothing more.
void StaticCameraConstruct(FStaticCamera* Cam);

inline FSpaceCamera* SpaceCameraOf(FStaticCamera* Cam) { return Cam; }
