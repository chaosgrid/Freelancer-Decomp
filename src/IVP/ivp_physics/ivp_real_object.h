// Forwarding header to the IVP object hierarchy declaration in
// src/include/common_ivp_real_object.h.
//
// The hierarchy is public Common.dll ABI (Server.dll and the client read IVP_Real_Object
// fields), so it is declared once in src/include.
//
// Port-only: keeps the src/IVP and src/Common includers resolving.

#pragma once

#include "../../include/common_ivp_real_object.h"

