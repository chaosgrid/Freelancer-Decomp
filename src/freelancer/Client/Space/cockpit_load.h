// The cockpit half of the in-flight init: loading the player ship's cockpit ini and the HUD
// elements, and the "IDR_COCKPIT" resource-string loading flag.
//
// Retail: freelancer.exe, Client\space\space.cpp (in-flight init FUN_0054ab40 and the ship
// LoadSystem stub of FUN_0054b900).

#pragma once

#include "Common/Graphics/client_mesh_load.h"

#include <cstddef>

// The cockpit MESH is not loaded here: retail loads it inside the first-person camera's ini
// loader FUN_005173c0 (space_camera_first.cpp), on the FUN_00420d40 holder at camera retail +0x190.

// The cockpit mesh holder uses the same ObjectHandle class as every other cockpit mesh owner.
using CCockpitMeshHolder = CMeshHolder;

// Part of FUN_0054ab40: resolve the player ship's cockpit ini (or the "cockpits\cockpit.ini"
// fallback with a warning), run the four cockpit camera loaders over it and load the HUD
// elements (FUN_004c73d0). The rest of the init is SpaceApp::Init.
bool InitPlayerCockpitSlice();

// FUN_004c7290 -- .data:00673560. Read by HUD_Button::Update (LAB_004c93d0: the button is
// visible only while it is set). Set around the "IDR_COCKPIT" resource-string-table
// load/unload (space_camera_game.cpp).
void SetCockpitResourceStringLoading(bool loading);
bool IsCockpitResourceStringLoading();
