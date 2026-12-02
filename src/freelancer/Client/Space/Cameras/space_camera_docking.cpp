// The docking camera: attach, activate, deactivate and the per-frame update with its fade-out
// countdown.
//
// The class is declared in space_camera_docking.h.
//
// Retail: freelancer.exe, the docking camera (ctor 0x0051ea20).

#include "Space/Cameras/space_camera_docking.h"

#include "Common/Graphics/fade_to_black.h"
#include "Space/player_behavior.h"
#include "Space/player_spawn.h"
#include "Space/Cameras/space_camera.h"
#include "Space/space_letterbox.h"

#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"   // IObjInspect -- the ship's thiscall getters

#include <string.h>

// Slots FUN_0051eaa0 (0x58), LAB_0051ea50 (0x64), FUN_0051ea80 (0x68), LAB_0051eae0 (0x6c), and
// the non-virtual arm FUN_0051ebd0.

namespace
{
    // The same third of a second every cinematic camera uses.
    const float LETTERBOX_SPEED = 3.0f;

    // The elapsed counter is seeded with a tenth of a second, not with zero.
    const float DOCKING_ELAPSED_SEED = 0.1f;

    // The watcher holds the Watchable, eight bytes into the IObjRW.
    const int WATCHABLE_OFFSET = 8;

    // FUN_0054baf0: the player's ship as an IObjRW, or null -- the Watched pointer of the
    // BaseWatcher at .data 0x00679744, minus eight.
    IObjRW* GetPlayerShipObjRW()
    {
        CWatchable* const watched = GetPlayerShipWatcher();
        if (watched == nullptr)
            return nullptr;
        return reinterpret_cast<IObjRW*>(reinterpret_cast<unsigned char*>(watched) - WATCHABLE_OFFSET);
    }

    // Vtable PTR_LAB_005dc2d4: the GameCamera table with slot 0x60 = FUN_0044fd00 (the shared
    // "never finished" `XOR AL,AL / RET`). Slot 0x54 stays GameCamera's (LAB_0051b3b0).
}

void CDockingCamera::Construct()
{
    // No null test on `this`.
    CGameCamera::Construct();

    m_FadePending = 0;          // a BYTE
    m_TotalSeconds = 0.0f;       // written as a zero dword
    m_ElapsedSeconds = 0.0f;

    // Retail then sets the vptr to PTR_LAB_005dc2d4.
}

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

bool CDockingCamera::Activate(int const* viewRect4)
{
    const bool baseResult = CGameCamera::Activate(viewRect4);

    SetLetterboxTarget(1.0f, LETTERBOX_SPEED);

    // Clears the FLAG only: the two floats keep whatever the last sequence left, and the arm
    // rewrites both.
    m_FadePending = 0;

    // Unlike the script and static cameras, this one does NOT notify the ship (the calls are
    // absent from 0x0051ea50).

    return baseResult;
}

void CDockingCamera::Deactivate()
{
    // The base deactivate is the empty IDPMsgHandler::OnDisconnect.
    SetLetterboxTarget(0.0f, LETTERBOX_SPEED);

    m_FadePending = 0;
}

void CDockingCamera::Update(float deltaSeconds)
{
    // The aim half runs only while there is a ship; the countdown half runs either way.
    IObjRW* const ship = GetPlayerShipObjRW();
    if (ship != nullptr)
    {
        const Vector& shipPosition = ship->GetPosition();

        const Vector ship3 = {shipPosition.x, shipPosition.y, shipPosition.z};

        // The camera's position comes through its slot 0x0c, not off the field.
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

        base->m_World = look;
        base->m_WorldPos = *holdPosition;
        base->m_ViewDirty = 1;
    }

    // The docking fade, once armed.
    if (!m_FadePending)
        return;

    // The subtraction below uses the unrounded sum (FST leaves it on the FPU).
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

void CDockingCamera::BeginSequence(float seconds)
{
    // FUN_0051ebd0.
    m_FadePending = 1;
    m_TotalSeconds = seconds;
    m_ElapsedSeconds = DOCKING_ELAPSED_SEED;
}

bool CDockingCamera::IsFinished()
{
    return false;   // FUN_0044fd00
}
