// Space dust: three ParticleEffects follow the camera, the system's own dust ([Dust] spacedust=
// of the system ini) and, while the camera sits in a PROP_DUST_ZONE zone, that zone's dust, with
// the previous zone's dust fading out. All state is file-level.
//
// Retail: freelancer.exe, Client\Space\SpaceDust.cpp.

#pragma once

#include "Common/Archetype.h"
#include "Common/Universe.h"

struct ICamera;

// StarSysLoadINI's [Dust] section: remembers the system dust name (pointer copy) and resets the
// zone-dust bookkeeping. No effect is created here; the first SpaceDustUpdate does that.
void SpaceDustSetSystemDust(CacheString const* dust);

// Called by StarSysLeave: releases all three effects and clears both names.
void SpaceDustShutdown();

// Called by StarSysUpdate with the current system and the active camera.
void SpaceDustUpdate(Universe::ISystem const* system, ICamera* camera);
