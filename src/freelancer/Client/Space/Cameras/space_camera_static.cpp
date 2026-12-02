// The static in-flight camera: activate, deactivate and the event slot that hands the view back.
//
// The class is declared in space_camera_static.h.
//
// Retail: freelancer.exe, the static camera built by the in-flight controller.

#include "Space/Cameras/space_camera_static.h"

#include "Space/Cameras/space_camera.h"
#include "Space/space_letterbox.h"
#include "Interface/event_handler.h" // EUserCmd

// Built inline by the controller (0x005493c1), slots LAB_0051e920 (0x64), LAB_0051e980 (0x68)
// and LAB_0051e9d0 (0x74).

namespace
{
    // The same third of a second the script camera uses.
    const float LETTERBOX_SPEED = 3.0f;

    // Vtable .rdata 0x005e0594 (.?AVStaticCamera@@): GameCamera's 0x005dbf5c except slots 0x64,
    // 0x68 and 0x74 (GameCamera 0x0051b450, 0x0051b480, 0x0053e180).
}

void StaticCameraConstruct(CStaticCamera* cam)
{
    // The controller calls the CGameCamera ctor directly and swaps the vptr; no ctor of its own,
    // so the class has no fields. No null test (the caller passes retail SpaceApp + 0x9a4).
    cam->CGameCamera::Construct();
}

bool CStaticCamera::Activate(int const* viewRect4)
{
    const bool baseResult = CGameCamera::Activate(viewRect4);

    SetLetterboxTarget(1.0f, LETTERBOX_SPEED);

    NotifyCinematicView(true);

    return baseResult;
}

void CStaticCamera::Deactivate()
{
    // The base deactivate is the empty IDPMsgHandler::OnDisconnect.

    // The reverse of activate's order: notify BEFORE the bars here, AFTER them there.
    NotifyCinematicView(false);

    SetLetterboxTarget(0.0f, LETTERBOX_SPEED);
}

int CStaticCamera::HandleCommand74(SpaceCommand* command)
{
    // No null test on Command.
    if (command->id == USER_CANCEL)
        RequestSpaceCameraMode("player");

    // Always zero, whether or not the event matched.
    return 0;
}
