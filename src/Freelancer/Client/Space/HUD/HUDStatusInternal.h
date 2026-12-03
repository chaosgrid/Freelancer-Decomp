// Private to HUD_Core.cpp and HUD_Status.cpp: the one HUD_Status that HUD_Core::OnEvent reads.
//
// Retail: freelancer.exe, Client\Space\HUD_Core.cpp and HUD_Status.cpp.

#pragma once

#include "HUD_Status.h"

// DAT_00674aa0 -- the one HUD_Status, set by its ctor and cleared by its dtor; defined in
// HUD_Status.cpp.
extern CHUD_Status* g_HUDStatus;
