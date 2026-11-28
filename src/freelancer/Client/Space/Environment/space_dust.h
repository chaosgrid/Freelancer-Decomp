// Space dust: three ParticleEffects follow the camera, the system's own dust ([Dust] spacedust=
// of the system ini) and, while the camera sits in a PROP_DUST_ZONE zone, that zone's dust, with
// the previous zone's dust fading out. All state is file-level (.bss 0x00679790..0x006797c0).
//
// Retail: freelancer.exe, Client\Space\SpaceDust.cpp (0x0054bda0..0x0054c361).

#pragma once

#include "common_archetype.h" // CacheString
#include "common_universe.h"

struct ICamera;

// FUN_0054bde0 -- StarSysLoadIni's [Dust] section: remember the system dust name (pointer copy
// into DAT_00679794) and reset the zone-dust bookkeeping. No effect is created here; the first
// SpaceDustUpdate does that.
void SpaceDustSetSystemDust(CacheString const* Dust);

// FUN_0054be20 -- StarSysLeave: release all three effects, clear both names.
void SpaceDustShutdown();

// FUN_0054beb0 -- StarSysUpdate with DAT_00679954 and the active camera.
void SpaceDustUpdate(Universe::ISystem const* System, ICamera* Camera);
