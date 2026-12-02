// The static in-flight camera: the one a cutscene parks somewhere and leaves.
//
// Vtable .rdata 0x005e0594, retail in-flight controller + 0x9a4.
//
// Retail: freelancer.exe, the static camera.

#pragma once

// No fields of its own: the controller ctor calls the CGameCamera ctor (FUN_0051b2f0) and then
// overwrites the vptr (0x005493c6), and the docking camera at retail controller + 0xa9c is exactly 0xf8
// (the retail CGameCamera size) past it. Three overridden slots:
//
//   0x64  LAB_0051e920  activate:   base activate, bars in, tell the ship the view is cinematic
//   0x68  LAB_0051e980  deactivate: the mirror image, bars out
//   0x74  LAB_0051e9d0  event:      event 15 hands the view back to the player
//
// Everything else, including the per-frame update, is CGameCamera's.

#include "Space/Cameras/space_camera_game.h"

struct CStaticCamera : CGameCamera
{
    bool Activate(int const* viewRect4) override;
    void Deactivate() override;
    int HandleCommand74(SpaceCommand* command) override;

};

static_assert(sizeof(CStaticCamera) == 0x0f4, "CStaticCamera adds nothing to CGameCamera");

// The controller ctor's step for this slot: FUN_0051b2f0 then the vptr, nothing more.
void StaticCameraConstruct(CStaticCamera* cam);
