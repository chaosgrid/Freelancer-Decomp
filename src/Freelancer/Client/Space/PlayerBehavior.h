// The player's behaviour command layer: ResetPlayerBehaviorDirection and the family of one-line
// forwarders that sit beside it, plus the throttle setter SetPlayerThrottle, and the player ship
// lookup.
//
// Every one of them has the same body: fetch the player's IObjRW (GetPlayerObjRW), ask
// COMMON.DLL's GetBehaviorManager for its IBehaviorManager, and, only when that comes back
// non-null, forward one argument to a single method on it. The flight input handlers are the
// callers, and the docking camera's attach slot uses two of them.
//
// Retail: freelancer.exe, the player behaviour command family.

#pragma once

#include "Common/StrafeDir.h"

// The player's IObjRW from the player ship watcher, or null.
struct IObjRW;

IObjRW* GetPlayerObjRW();

// IBehaviorManager::ResetCurrentBehaviorDirection.
void ResetPlayerBehaviorDirection();

// IBehaviorManager::UpdateCurrentBehaviorSlideStrafeBurst.
void SetPlayerStrafeBurst(StrafeDir dir);

// IBehaviorManager::UpdateCurrentBehaviorAfterburner.
void SetPlayerAfterburner(bool on);

// IBehaviorManager::UpdateCurrentBehaviorAutoLevel.
void SetPlayerAutoLevel(bool on);

// IBehaviorManager::UpdateCurrentBehaviorAutoAvoidance.
void SetPlayerAutoAvoidance(bool on);

// IBehaviorManager::UpdateCurrentBehaviorBrakeReverse.
void SetPlayerBrakeReverse(bool on);

// IBehaviorManager::UpdateCurrentBehaviorCruise.
void SetPlayerCruise(bool on);

// IBehaviorManager::UpdateCurrentBehaviorEngageEngine.
void SetPlayerEngageEngine(bool on);

// Clamps to [-1, 1], stores the result in g_PlayerThrottle, forwards it as the throttle, and
// then -- only when the clamped value is exactly zero -- drops cruise.
void SetPlayerThrottle(float throttle);

// The stored throttle, refreshed from the player ship's GetThrottle; 0 without a ship.
float GetLastPlayerThrottle();

// IBehaviorManager::UpdateCurrentBehaviorDirection, gated as in the original: only forwarded
// when x and y are both zero, or when the HUD status turret view and rear view flags
// (HUDStatusIsTurretView / HUDStatusIsRearView, HUD_Status.h) are both clear (read only when
// the direction is not zero, with no null test).
// All three call sites pass a genuine third float. Two are CHUD_Maneuvers::OnEvent 0x81 /
// 0x82 (HUD_Maneuvers.cpp): (0, 0, trail distance), so for them the gate always forwards.
void SetPlayerBehaviorDirectionGated(float x, float y, float z);

// IBehaviorManager is bypassed and CEEngine::IsCruiseEngaged() is read straight off the
// player's engine equipment. False with no ship or no engine.
bool GetPlayerEngineCruiseActive();

// CEEngine::IsActive() on the player's engine equipment.
// False with no ship or no engine.
bool GetPlayerEngineIsActive();

// -------------------------------------------------------------------------------------------
// Mouse-flight lock toggle: g_MouseFlightLocked, and the pair of getters that read it.
//
// IsMouseFlightUnlocked and IsMouseFlightLocked both open with NNMainButtonHasActivePanel
// (NNModal.h), a query on the NeuroNet main button singleton; with a panel open both answer as
// if unlocked.
//
// The flag itself is also read by UpdateMouseFlightDirection alongside bit 0 of
// GetClientMouseButtons (the left mouse button), which is the basis for calling this a lock
// toggle rather than a plain hold.

// True unless mouse-flight is locked on.
bool IsMouseFlightUnlocked();

// The toggle's raw state.
bool IsMouseFlightLocked();

// Flip the toggle and play UI_SOUND_TOGGLE_MOUSE_FLIGHT (UISounds.cpp).
void ToggleMouseFlightLock();

// The raw mouse-message hook NNMainButtonOnUnclaimedMouse forwards an unclaimed press to while
// the player is in space. Only WM_LBUTTONDOWN counts: it arms the one-shot trigger
// UpdateMouseFlightDirection consumes to start a hold-to-engage cycle.
void OnMouseFlightRawMessage(unsigned msg);

// The mouse-flight hold-to-engage state machine. Every frame: while the lock
// toggle is off and neither the left mouse button nor
// OnMouseFlightRawMessage's one-shot trigger is set, the timer stays
// at zero and any previously-engaged direction is reset to (0,0,0). Once triggered (or with the
// lock toggle on), the cursor position at the moment the timer was zero is latched as the origin;
// each frame accumulates GetClientFrameTimeCapped() into the timer, and once it reaches 0.25s
// the normalized cursor offset from screen centre is forwarded once via
// SetPlayerBehaviorDirectionGated and the state latches "engaged". Before the timer reaches the
// threshold, moving the cursor more than a (800/width)*50 px radius from the latched origin forces
// the timer to the threshold outright, so the very next frame engages immediately instead of
// waiting out the rest of the hold.
//
// Win3DGetHover (the Win3D object under the mouse) gates the frames before the first engage:
// non-null zeroes the timer and returns.
// The surface size is the created one, not the options mode.
// The original also makes a call on the CHUD_Maneuvers singleton when the reset branch fires
// AND the ship's current behavior index is 0x12. Its target is an empty function, so the call
// does nothing and nothing is missing.
// Caller: the space frame update (SpaceApp.cpp).
void UpdateMouseFlightDirection();

// True once UpdateMouseFlightDirection's hold timer has reached the 0.25s threshold.
bool IsMouseFlightHoldThresholdReached();

// The tail of the HUD loader (HUD.cpp): the original zeroes the mouse-flight globals inline;
// here they live in this translation unit, so the loader calls this.
void ResetMouseFlightState();

// Two raw setters fed the CFGINTERFACENOTIFICATION "target_window" / "status_window" values
// (IClientImpl). Nothing ever reads either global.
void SetTargetWindowNotification(float value);
void SetStatusWindowNotification(float value);
