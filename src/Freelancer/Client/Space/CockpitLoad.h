// The cockpit half of the in-flight init: loading the player ship's cockpit ini and the HUD
// elements, and the "IDR_COCKPIT" resource-string loading flag.
//
// Retail: freelancer.exe, Client\space\space.cpp (the in-flight init and the ship LoadSystem
// stub).

#pragma once

#include "Common/Graphics/MeshHolder.h"

#include <cstddef>

// The cockpit mesh is not loaded here: the first-person camera's ini loader
// (FirstPersonCamera.cpp) loads it into the camera's own mesh holder.

// The cockpit mesh holder uses the same class as every other cockpit mesh owner.
using CCockpitMeshHolder = CMeshHolder;

// Part of the in-flight init: resolve the player ship's cockpit ini (or the
// "cockpits\cockpit.ini" fallback with a warning), run the four cockpit camera loaders over it
// and load the HUD elements. The rest of the init is CSpaceApp::Init.
bool InitPlayerCockpitSlice();

// Read by CHUD_Button::Update (the button is visible only while it is set). Set around the
// "IDR_COCKPIT" resource-string-table load/unload (GameCam.cpp).
void SetCockpitResourceStringLoading(bool loading);
bool IsCockpitResourceStringLoading();
