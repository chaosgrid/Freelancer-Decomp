// The player behaviour command forwarders and the player ship lookup.
//
// The declarations are in player_behavior.h.
//
// Retail: freelancer.exe, the player behaviour command family (FUN_004c7950 ..) and
// GetPlayerObjRW (FUN_0054baf0).

#include "Space/player_behavior.h"

#include "Space/player_spawn.h"

#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Core/game_options.h"
#include "Core/globals.h"
#include "Space/HUD/hud_status_core.h" // HUDStatusIsTurretView / HUDStatusIsRearView (retail +0x5b9 / +0x5ba)
#include "Common/mouse.h"
#include "Interface/ui_sounds.h"
#include "NeuroNet/nn_modal.h" // NNMainButtonHasActivePanel (FUN_0045a470)
#include "Space/space_letterbox.h"
#include "Interface/win3d.h" // Win3DGetHover (FUN_0059daa0)

namespace
{
    // A BaseWatcher stores a Watchable*, which is the IObjRW plus eight.
    const int WATCHABLE_OFFSET = 8;

    // .data:00673564. Retail keeps the clamped throttle here rather than on any object, and
    // FUN_004c7a00 both refreshes and returns it.
    float g_PlayerThrottle = 0.0f;

    // .data:0067354c. See the mouse-flight lock toggle section in the header.
    bool g_MouseFlightLocked = false;

    // UpdateMouseFlightDirection's own state, .data:00673550/554/555/558/55c.
    float g_MouseFlightHoldTimer = 0.0f;    // _DAT_00673550 -- seconds accumulated this hold
    bool g_MouseFlightEngaged = false;      // DAT_00673554 -- latched true once forwarded
    bool g_MouseFlightButtonTrigger = false;// DAT_00673555 -- OnMouseFlightRawMessage's one-shot
    float g_MouseFlightOriginX = 0.0f;      // _DAT_00673558 -- cursor X latched at timer==0
    float g_MouseFlightOriginY = 0.0f;      // _DAT_0067355c -- cursor Y latched at timer==0 (same
                                             // invert-aware reading as every other cursor Y below)

    // DAT_00612270: the hold threshold.
    constexpr float MOUSE_FLIGHT_HOLD_THRESHOLD = 0.25f;

    // The invert-aware cursor Y block repeated at all four sites in FUN_004c7cb0. Reading
    // g_MouseFlightHoldTimer live reproduces each call site's own point-in-time value.
    int MouseFlightAdjustedCursorY(int rawCursorY)
    {
        bool const lockOrHoldReady =
            (!NNMainButtonHasActivePanel() && g_MouseFlightLocked) ||
            (g_MouseFlightHoldTimer >= MOUSE_FLIGHT_HOLD_THRESHOLD);
        // The created surface height (DAT_00610854).
        if (lockOrHoldReady && GetGameOption(GAME_OPT_INVERSE_MOUSE) != 0)
            return (int)g_RenderSurfaceHeight - rawCursorY;
        return rawCursorY;
    }

    // The lines every function in this family opens with; retail spells them out at each site.
    IBehaviorManager* PlayerBehaviorManager()
    {
        // The result goes straight into GetBehaviorManager, null included -- Common's own entry
        // test is what turns a missing ship into a null manager.
        return GetBehaviorManager(GetPlayerObjRW());
    }

    // Shared preamble of FUN_004c7b90 / FUN_004c7be0: the player's CEqObj read directly (not
    // through GetBehaviorManager), class-tested as a ship. Retail's null test after `+0xc` (the
    // CBase this-adjustment) only fails for the pointer -0xc, kept as a sentinel.
    CEqObj* GetPlayerShipEqObj()
    {
        IObjRW* const objRW = GetPlayerObjRW();
        if (objRW == nullptr || objRW == reinterpret_cast<IObjRW*>(-0xc))
            return nullptr;

        CEqObj* const eqObj =
            static_cast<CEqObj*>(static_cast<IObjInspectImpl*>(objRW)->m_Object);
        if (eqObj == nullptr)
            return nullptr;

        if (!IsObjectClass(eqObj, CObject::CLASS_SHIP))
            return nullptr;

        return eqObj;
    }

    // Shared tail of FUN_004c7b90 / FUN_004c7be0: the player's engine equipment, or null.
    CEEngine* GetPlayerEngineEquip()
    {
        CEqObj* const ship = GetPlayerShipEqObj();
        if (ship == nullptr)
            return nullptr;

        CEquip* const eq = const_cast<CEquip*>(ship->m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE));
        return CEEngine::Cast(eq);
    }
}

IObjRW* GetPlayerObjRW()
{
    // FUN_0054baf0. A null watchable yields a null object rather than the address -8.
    void* const watched = GetPlayerShipWatcher();
    if (watched == nullptr)
        return nullptr;

    return reinterpret_cast<IObjRW*>(static_cast<unsigned char*>(watched) - WATCHABLE_OFFSET);
}

void ResetPlayerBehaviorDirection()
{
    // FUN_004c7950
    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->ResetCurrentBehaviorDirection();
}

void SetPlayerStrafeBurst(StrafeDir dir)
{
    // FUN_004c7a30
    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorSlideStrafeBurst(dir);
}

void SetPlayerAfterburner(bool on)
{
    // FUN_004c7970
    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorAfterburner(on);
}

void SetPlayerAutoLevel(bool on)
{
    // FUN_004c79a0
    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorAutoLevel(on);
}

void SetPlayerAutoAvoidance(bool on)
{
    // FUN_004c79d0
    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorAutoAvoidance(on);
}

void SetPlayerBrakeReverse(bool on)
{
    // FUN_004c7a60
    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorBrakeReverse(on);
}

void SetPlayerCruise(bool on)
{
    // FUN_004c7a90
    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorCruise(on);
}

void SetPlayerEngageEngine(bool on)
{
    // FUN_004c7ac0
    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorEngageEngine(on);
}

void SetPlayerThrottle(float throttle)
{
    // FUN_004c7af0. The argument is stored first, unclamped, as retail orders it.
    g_PlayerThrottle = throttle;

    // The low bound is a double -1.0 (.rdata:005d5060), the high a float 1.0 (.rdata:005c75dc).
    if ((double)throttle < -1.0)
        g_PlayerThrottle = -1.0f;
    else if (throttle > 1.0f)
        g_PlayerThrottle = 1.0f;

    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorThrottle(g_PlayerThrottle);

    // A zero throttle (ordered equal only) cancels cruise.
    if (g_PlayerThrottle != 0.0f)
        return;

    // Retail re-fetches the manager rather than reusing the one above.
    IBehaviorManager* const again = PlayerBehaviorManager();
    if (again != nullptr)
        again->UpdateCurrentBehaviorCruise(false);
}

float GetLastPlayerThrottle()
{
    // FUN_004c7a00. get_throttle's result is discarded.
    if (GetPlayerObjRW() == nullptr)
        return 0.0f;

    IObjRW* const player = GetPlayerObjRW();
    player->GetThrottle(g_PlayerThrottle);
    return g_PlayerThrottle;
}

void SetPlayerBehaviorDirectionGated(float x, float y, float z)
{
    // FUN_004c78d0. NaN is not zero; HUD_Status is read without a null test.
    bool const dirIsZero = (x == 0.0f) && (y == 0.0f);
    if (!dirIsZero && (HUDStatusIsTurretView() || HUDStatusIsRearView()))
        return;

    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager == nullptr)
        return;

    Vector dir;
    dir = {x, y, z};
    manager->UpdateCurrentBehaviorDirection(dir);
}

bool GetPlayerEngineCruiseActive()
{
    CEEngine* const engine = GetPlayerEngineEquip();
    if (engine == nullptr)
        return false;
    return engine->IsCruiseEngaged();
}

bool GetPlayerEngineIsActive()
{
    CEEngine* const engine = GetPlayerEngineEquip();
    if (engine == nullptr)
        return false;
    return engine->IsActive();
}

bool IsMouseFlightUnlocked()
{
    // FUN_004c7270
    if (NNMainButtonHasActivePanel())
        return true;
    return !g_MouseFlightLocked;
}

bool IsMouseFlightLocked()
{
    // FUN_004c7c80
    if (NNMainButtonHasActivePanel())
        return false;
    return g_MouseFlightLocked;
}

void ToggleMouseFlightLock()
{
    // FUN_004c7c40
    g_MouseFlightLocked = !g_MouseFlightLocked;
    PlayOrRewindUISoundSlot(UI_SOUND_TOGGLE_MOUSE_FLIGHT); // FUN_005645c0
}

void OnMouseFlightRawMessage(unsigned msg)
{
    // FUN_004c80f0: WM_LBUTTONDOWN only.
    if (msg == WM_LBUTTONDOWN)
        g_MouseFlightButtonTrigger = true;
}

void UpdateMouseFlightDirection()
{
    // FUN_004c7cb0
    CEqObj* const shipEqObj = GetPlayerShipEqObj();
    IBehaviorManager* const shipBehavior =
        (shipEqObj != nullptr) ? shipEqObj->GetBehaviorInterface() : nullptr;

    // The behavior manager's +0x168 byte.
    bool suppressMouseFlight = false;
    if (shipBehavior != nullptr)
    {
        suppressMouseFlight = (shipBehavior->m_AllowUserSteering == 0);
    }

    // The cinematic letterbox, or riding a tradelane, forces the reset path below regardless of
    // the byte above.
    if (IsLetterboxVisible() ||
        (shipEqObj != nullptr && static_cast<CShip*>(shipEqObj)->IsUsingTradelane()))
    {
        suppressMouseFlight = true;
    }

    // DAT_00616850 bit 0 is the left button (mouse.cpp).
    bool const mouseButtonHeld = (GetClientMouseButtons() & 1) == 1;

    if ((!mouseButtonHeld && !g_MouseFlightLocked) || suppressMouseFlight)
    {
        // Reset. Retail's no-op tail call is described in the header.
        g_MouseFlightHoldTimer = 0.0f;
        if (!g_MouseFlightEngaged)
            return;

        g_MouseFlightEngaged = false;
        g_MouseFlightButtonTrigger = false;

        IBehaviorManager* const manager = PlayerBehaviorManager();
        if (manager == nullptr)
            return;

        Vector zero;
        zero = {0.0f, 0.0f, 0.0f};
        manager->UpdateCurrentBehaviorDirection(zero);
        return;
    }

    if (!(g_MouseFlightButtonTrigger || g_MouseFlightLocked))
        return;

    // Not engaged yet and something under the mouse: the timer goes back to zero.
    if (!g_MouseFlightEngaged && Win3DGetHover() != nullptr)
    {
        g_MouseFlightHoldTimer = 0.0f;
        return;
    }

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);

    // Only an ordered-equal zero timer latches the origin.
    if (g_MouseFlightHoldTimer == 0.0f)
    {
        g_MouseFlightOriginX = (float)cursorX;
        g_MouseFlightOriginY = (float)MouseFlightAdjustedCursorY(cursorY);
    }

    // The sum is stored as float; the unrounded sum is compared (less or unordered goes to the
    // cancel-radius test).
    double const holdSum =
        GetClientFrameTimeCapped() + (double)g_MouseFlightHoldTimer;
    g_MouseFlightHoldTimer = (float)holdSum;

    if (holdSum >= (double)MOUSE_FLIGHT_HOLD_THRESHOLD)
    {
        // The half width stays on the FPU.
        double const halfW = (double)(int)g_RenderSurfaceWidth * 0.5;
        float const normX =
            (float)(((double)cursorX - halfW) / halfW);
        // The half height is stored as a float first.
        float const halfH =
            (float)((double)(int)g_RenderSurfaceHeight * 0.5);
        int const adjustedY = MouseFlightAdjustedCursorY(cursorY);
        float const normY = (float)(
            ((double)adjustedY - (double)halfH) /
            (double)halfH);

        // FUN_004c78d0's body, inlined in retail.
        SetPlayerBehaviorDirectionGated(normX, normY, 0.0f);

        g_MouseFlightEngaged = true;
        return;
    }

    // Below the threshold. dx is stored as a float, dy stays on the FPU; the constants are
    // DAT_005d6e20 / DAT_005d440c. Only an ordered r*r < sum forces the timer to the threshold.
    float const deltaX =
        (float)((double)cursorX - (double)g_MouseFlightOriginX);
    int const adjustedY2 = MouseFlightAdjustedCursorY(cursorY);
    double const deltaY =
        (double)adjustedY2 - (double)g_MouseFlightOriginY;
    double const cancelRadius =
        800.0 / (double)(int)g_RenderSurfaceWidth * 50.0;
    double const distSq =
        (double)deltaX * (double)deltaX + deltaY * deltaY;
    if (cancelRadius * cancelRadius < distSq)
        g_MouseFlightHoldTimer = MOUSE_FLIGHT_HOLD_THRESHOLD;
}

void ResetMouseFlightState()
{
    // Inside FUN_004c73d0, in retail's store order.
    g_MouseFlightLocked = false;
    g_MouseFlightHoldTimer = 0.0f;
    g_MouseFlightEngaged = false;
    g_MouseFlightButtonTrigger = false;
    g_MouseFlightOriginX = 0.0f;
    g_MouseFlightOriginY = 0.0f;
}

bool IsMouseFlightHoldThresholdReached()
{
    // FUN_004c7c60
    return g_MouseFlightHoldTimer >= MOUSE_FLIGHT_HOLD_THRESHOLD;
}

namespace
{
    float g_TargetWindowNotification = 0.0f; // .data:00673568
    float g_StatusWindowNotification = 0.0f; // .data:0067356c
}

void SetTargetWindowNotification(float value)
{
    // FUN_004c83a0
    g_TargetWindowNotification = value;
}

void SetStatusWindowNotification(float value)
{
    // FUN_004c83b0
    g_StatusWindowNotification = value;
}
