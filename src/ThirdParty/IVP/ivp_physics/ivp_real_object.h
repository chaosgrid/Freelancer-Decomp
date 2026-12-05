// Forwarding header to the IVP object hierarchy declaration in
// src/include/IVP/ivp_real_object.h.
//
// The hierarchy is public Common.dll ABI (Server.dll and the client read IVP_Real_Object
// fields), so it is declared once in src/include.
//
// Port-only: keeps the src/ThirdParty/IVP and src/Game/Common includers resolving.

#pragma once

#include "IVP/ivp_real_object.h"

