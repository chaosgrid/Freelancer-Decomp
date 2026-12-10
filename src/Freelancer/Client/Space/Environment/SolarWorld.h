// Declarations of the world solar spawn from a system ini [Object] section and the planet
// sphere detail setting.

#pragma once

#include "Common/INIReader.h"

// A system INI [Object] section becomes a CSolar in the client IObjDB.
// Runs during the connect, before any BeginScene.

// Returns true when a CClientSolarGameobj was created, inited, and linked.
bool SpawnWorldSolarFromObjectSection(INIReader& reader);

// Pushes a planet-sphere detail level into every solar's ISphereMesh:
// t = clamp(2 * detail - 1, 0, 1); SetMaxTessellationLevel(int(3t + 7)) and
// SetLODDistanceScale(float(int(3.5 - 2t))).
// Caller: the level_of_detail option apply (PerfOptions.cpp).
void SolarSpheresApplyDetail(float detail);
