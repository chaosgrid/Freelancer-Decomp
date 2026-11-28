// Forwarding header to the IVP_Controller family declaration in
// src/include/common_ivp_controller.h.
//
// The family is public Common.dll ABI (Common exports classes built on it and Server.dll
// dynamic_casts IVP_Controller*), so it is declared once in src/include.
//
// Port-only: keeps the src/IVP and src/Common includers resolving.

#pragma once

#include "../../include/common_ivp_controller.h"
