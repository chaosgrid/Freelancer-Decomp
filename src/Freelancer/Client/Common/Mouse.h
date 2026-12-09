// The mouse: the directInput device, its event queue and the software cursor, with the named
// cursors read from mouse.ini [Cursor].
//
// The per-frame poll fills the queue and the message pump drains it. While the mouse object is
// active the cursor position follows directInput deltas, not GetCursorPos.
//
// Retail: freelancer.exe, Client\cmn\mouse.cpp.

#pragma once

// Three pieces of state:
//
//   * The mouse object, constructed once. It owns the directInput interface, the SysMouse
//     device, a flags byte, the buffered-data array and a std::list of input events that the
//     per-frame poll fills and the message pump drains. The device is created once.
//   * The software cursor position (x, y, wheel accumulator) and the button bits. While the
//     object is active (flags bit 0) the position is driven by directInput deltas scaled by the
//     surface width, not by GetCursorPos; GetCursorPos is only read when the object
//     (re)activates.
//   * The named cursors: up to 0x14 records from mouse.ini [Cursor], the one in use, the
//     "DEFAULT" alias and the cursor shapes in the ShapeDB g_MouseShapeDB. The cursor is drawn
//     at the very end of Win3DDrawAll by MouseFrameUpdate.
//
// Flags byte:
//   0x01 active (SetActive(true)) -- the device is polled and owns the cursor
//   0x02 absolute axis mode (base captured at acquire); never set, branches kept
//   0x04 acquired and the last read succeeded
//   0x08 cooperative level set to DISCL_EXCLUSIVE | DISCL_FOREGROUND
//   0x10 clamp the cursor to the surface instead of releasing the mouse when it leaves it
//   0x20 the device needs Poll
//   0x40 buffered mode (GetDeviceData into the buffer array)

#include "Interface/EventHandler.h"

#include <stddef.h>

// One queued input event. Record is exactly what KeyMapRouteMouseEvent copies into the key-map
// record.
struct MouseEvent
{
    // Key (-1 - button, -9 wheel), KeyDown, Repeat (always 0) and DoubleClick.
    HUDCmdRecord Record;
    unsigned char Move;        // a cursor-move event (QueueMoveEvent)
    unsigned ButtonIndex;       // 0..7 buttons, 8 wheel
};

// WM_MOUSEMOVE: with input focus, make sure the device exists and re-activate the object: the
// cursor jumps to the OS pointer.
void ClientInputOnMouseMove();
// WM_SETFOCUS: the same, unconditionally, then input focus is set.
void ClientInputOnFocusGained();
// WM_KILLFOCUS: deactivate and clear input focus.
void ClientInputOnFocusLost();

// Called when the device buffers are created and on WM_ACTIVATEAPP. enable needs fullscreen or
// the window to hold the focus; fullscreen becomes flags bit 0x10 (clamp instead of release).
// width and height are not read.
void MouseSetEnabled(bool enable, int width, int height, bool fullscreen);

// Drain the event queue: move events post USER_MOVE through HUDPostCommand, button / wheel
// events go through KeyMapRouteMouseEvent, and an unclaimed left press reaches
// NNMainButtonOnUnclaimedMouse(WM_LBUTTONDOWN, 0, 0). Called first in every message-pump loop.
void MouseDispatchEvents();

// The per-frame mouse update and cursor draw (nothing until the cursors are loaded): poll the
// device, move the cursor, queue move / button / wheel events, then draw the current cursor.
// The last call of Win3DDrawAll and of the NN_Error modal loop.
void MouseFrameUpdate();

// Load the mouse.ini shapes and cursors, mark the cursors loaded and select "DEFAULT".
void MouseInitCursors();
// Release the device and the directInput interface, free the cursors, clear the shape DB and
// the loaded mark.
void MouseShutdown();

// Select the cursor called name ("DEFAULT" is the name stored by the last setDefault call).
// With setDefault the name (or its absence) is stored first.
void MouseSetCursor(char const* name, bool setDefault);
// Whether the cursor in use is "Arrow".
bool MouseIsArrowCursor();

// The software cursor x, y and wheel accumulator; a null out pointer is skipped.
void GetClientSoftwareCursor(int* outX, int* outY, int* outZ);
// The wheel delta of the last MouseFrameUpdate.
int GetClientMouseWheel();
// Button bits (bit n = button n held), kept by the buffered and immediate reads.
unsigned GetClientMouseButtons();
// Perf option "mouse_speed": the axis multiplier = clamp(value, 0, 1) * 1.75 + 0.25.
void ApplyMouseSpeedOption(float value);

// The software-cursor draw latch.
unsigned char GetClientMouseCursorDrawFlag();
void SetClientMouseCursorDrawFlag(unsigned char value);
