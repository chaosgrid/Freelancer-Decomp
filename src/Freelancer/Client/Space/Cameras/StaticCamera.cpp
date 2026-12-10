// The static in-flight camera: activate, deactivate and the event slot that hands the view back.
//
// The class is declared in StaticCamera.h.
//
// Retail: freelancer.exe, the static camera built by the in-flight controller.

#include "StaticCamera.h"

#include "SpaceCamera.h"
#include "Space/SpaceApp.h"
#include "Space/Letterbox.h"
#include "Interface/EventHandler.h"

// Constants local to this file.
namespace
{
    // The same third of a second the script camera uses.
    const float LETTERBOX_SPEED = 3.0f;
} // namespace

void StaticCameraConstruct(CStaticCamera* cam)
{
    // The controller runs the CGameCamera constructor directly; there is no constructor of its
    // own, so the class has no fields. No null test.
    cam->Construct();
}

// Retail: 0x0051e920
bool CStaticCamera::Activate(int const* viewRect4)
{
    const bool baseResult = CGameCamera::Activate(viewRect4);

    SetLetterboxTarget(1.0f, LETTERBOX_SPEED);

    NotifyCinematicView(true);

    return baseResult;
}

// Retail: 0x0051e980
void CStaticCamera::Deactivate()
{
    // The base Deactivate() does nothing and is not called.

    // The reverse of activate's order: notify BEFORE the bars here, AFTER them there.
    NotifyCinematicView(false);

    SetLetterboxTarget(0.0f, LETTERBOX_SPEED);
}

// Retail: 0x0051e9d0
int CStaticCamera::HandleCommand74(SpaceCommand* command)
{
    // No null test on `command`.
    if (command->ID == USER_CANCEL)
        CSpaceApp::RequestCameraMode("player");

    // Always zero, whether or not the event matched.
    return 0;
}
