// The trade lane request handlers of the space support controller.
//
// The original has them as methods of the support object (SpaceSupport messages 0x14 / 0x15),
// but neither body uses the object, so here they are free functions taking only the message
// parameters.
//
// Retail: Content.dll.

#pragma once

#include "Server/Controller.h"

// SpaceSupport message 0x14.
void HandleTradelaneRequest(pub::Controller::TradelaneRequestMessage const* request);

// SpaceSupport message 0x15.
void HandleTradelaneRelease(pub::Controller::ShipRequestMessage const* release);
