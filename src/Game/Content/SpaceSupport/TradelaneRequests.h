// The trade lane request handlers of the space support controller.
//
// Retail emits them as __thiscall methods on the support object (SpaceSupport messages 0x14 /
// 0x15), but neither body reads this, so the port keeps them as free functions taking only the
// message parameters.
//
// Retail: Content.dll.

#pragma once

#include "Server/Controller.h"

// FUN_06f6fcb0: SpaceSupport message 0x14.
void HandleTradelaneRequest(pub::Controller::TradelaneRequestMessage const* request);

// SpaceSupport message 0x15.
void HandleTradelaneRelease(pub::Controller::ShipRequestMessage const* release);
