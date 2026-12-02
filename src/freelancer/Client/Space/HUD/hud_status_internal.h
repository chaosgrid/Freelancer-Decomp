// Private to hud_core.cpp and hud_status.cpp: the one HUD_Status that HUD_Core::OnEvent reads.
//
// Retail: freelancer.exe, Client\Space\HUD_Core.cpp and HUD_Status.cpp.

#pragma once

#include "Space/HUD/hud_status.h"

// DAT_00674aa0 -- the one HUD_Status, set by its ctor and cleared by its dtor; defined in
// hud_status.cpp.
extern CHUD_Status* g_HUDStatus;
