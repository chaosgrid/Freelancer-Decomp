// The docking camera: attach, activate, deactivate and the per-frame update with its fade-out
// countdown.
//
// The class is declared in DockingCamera.h.
//
// Retail: freelancer.exe, the docking camera.

#include "DockingCamera.h"

#include "Common/Graphics/FadeToBlack.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "SpaceCamera.h"
#include "Space/Letterbox.h"

#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"

#include <string.h>

// Helpers local to this file.
namespace
{
    // The same third of a second every cinematic camera uses.
    const float LETTERBOX_SPEED = 3.0f;

    // The elapsed counter is seeded with a tenth of a second, not with zero.
    const float DOCKING_ELAPSED_SEED = 0.1f;

    // The player's ship as an IObjRW, or null.
    IObjRW* GetPlayerShipObjRW()
    {
        return ObjRwFromWatchable(GetPlayerShipWatcher());
    }
} // namespace

// Retail: 0x0051ea20
void CDockingCamera::Construct()
{
    // No null test on `this`.
    CGameCamera::Construct();

    m_FadePending = 0;          // a BYTE
    m_TotalSeconds = 0.0f;
    m_ElapsedSeconds = 0.0f;
}

// Retail: 0x0051eaa0
void CDockingCamera::Attach(IObjRW* object)
{
    // Before the watcher is touched, the player ship stops steering: behaviour direction reset
    // and strafe burst cancelled, both through IBehaviorManager on the player IObjRW.
    ResetPlayerBehaviorDirection();
    SetPlayerStrafeBurst(STRAFE_NONE);

    CWatchable const* const target =
        (object != nullptr) ? static_cast<CWatchable const*>(object) : nullptr;

    if (target != m_Watched.Target())
        m_Watched.Set(target);
}

// Retail: 0x0051ea50
bool CDockingCamera::Activate(int const* viewRect4)
{
    const bool baseResult = CGameCamera::Activate(viewRect4);

    SetLetterboxTarget(1.0f, LETTERBOX_SPEED);

    // Clears the FLAG only: the two floats keep whatever the last sequence left, and the arm
    // rewrites both.
    m_FadePending = 0;

    // Unlike the script and static cameras, this one does NOT notify the ship.

    return baseResult;
}

// Retail: 0x0051ea80
void CDockingCamera::Deactivate()
{
    // The base Deactivate() does nothing and is not called.
    SetLetterboxTarget(0.0f, LETTERBOX_SPEED);

    m_FadePending = 0;
}

// Retail: 0x0051eae0
void CDockingCamera::Update(float deltaSeconds)
{
    // The aim half runs only while there is a ship; the countdown half runs either way.
    IObjRW* const ship = GetPlayerShipObjRW();
    if (ship != nullptr)
    {
        const Vector& shipPosition = ship->GetPosition();

        const Vector ship3 = {shipPosition.x, shipPosition.y, shipPosition.z};

        // The camera's position comes through the virtual GetPosition(), not off the field.
        CSpaceCamera* const base = this;
        const Vector* const cameraPosition = AsCamera(base)->GetPosition();

        Vector direction;
        direction.x = ship3.x - cameraPosition->x;
        direction.y = ship3.y - cameraPosition->y;
        direction.z = ship3.z - cameraPosition->z;

        const Matrix look = LookMatrixYup(direction);

        // Re-read after the call; it is the camera's OWN position -- the docking camera only
        // turns, never moves.
        const Vector* const holdPosition = AsCamera(base)->GetPosition();

        base->WorldXform.rotation = look;
        base->WorldXform.translation = *holdPosition;
        base->MarkViewDirty();
    }

    // The docking fade, once armed.
    if (!m_FadePending)
        return;

    // The subtraction below uses the unrounded sum.
    const double elapsedSum =
        (double)deltaSeconds + (double)m_ElapsedSeconds;
    m_ElapsedSeconds = (float)elapsedSum;

    // Once the REMAINING time drops below the fade's own duration the fade starts, so it ends
    // with the docking sequence. Ordered "less" only.
    const double remaining = (double)m_TotalSeconds - elapsedSum;
    if (!(remaining < (double)GetFadeDuration()))
        return;

    // Disarmed first, so the fade is started exactly once.
    m_FadePending = 0;
    FadeOut();
}

// Retail: 0x0051ebd0
void CDockingCamera::BeginSequence(float seconds)
{
    m_FadePending = 1;
    m_TotalSeconds = seconds;
    m_ElapsedSeconds = DOCKING_ELAPSED_SEED;
}

bool CDockingCamera::IsFinished()
{
    return false;
}
