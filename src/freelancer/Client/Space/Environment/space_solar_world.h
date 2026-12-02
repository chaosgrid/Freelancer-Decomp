// Declarations of the world solar spawn from a system ini [Object] section and the planet
// sphere detail setting.
//
// Retail: freelancer.exe, the solar spawn FUN_00548a20 and FUN_005488a0.

#pragma once

#include "Common/INIReader.h"

// FUN_00548a20 -- a system INI [Object] section becomes a CSolar in the client IObjDB.
// Runs during the connect, before any BeginScene.

// Returns true when a CClientSolarGameobj was created, inited, and linked.
bool SpawnWorldSolarFromObjectSection(INIReader& reader);

// FUN_005488a0 (cdecl) -- push a planet-sphere detail level into every solar's ISphereMesh:
// T = clamp(2 * Detail - 1, 0, 1); Slot07(ftol(3T + 7)) and Slot03(float(ftol(3.5 - 2T))).
// Caller: the level_of_detail option apply LAB_005b4560 (perf_options.cpp).
void SolarSpheresApplyDetail(float detail);
