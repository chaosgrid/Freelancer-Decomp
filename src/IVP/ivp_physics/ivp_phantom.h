// Forwarding header to the IVP phantom declarations in src/include/IVP/ivp_phantom.h.
//
// The phantom listener is a base of an exported Common.dll class
// (PhySys::PhyCollisionStateManager), so it is declared once in src/include.
//
// Port-only: keeps the src/IVP includers resolving.

#pragma once

#include "IVP/ivp_phantom.h"
