// The [Developer] section of freelancer.ini as the client reads it: switches for features the
// original contains complete and never switches on (nav map teleport and zone outlines, a game
// that keeps running in an inactive window, layout frames on the PAGE_* screens, the values of
// the developer option table). Without the section every value is the original's. Drawing
// while the window is inactive is the port's addition to run_when_inactive (window.cpp).
// allow_multiple_instances of the same section is read by ClientAllowsMultipleInstances
// (main.cpp), missions_cannot_fail by Content.dll.
//
// Port-only: no retail counterpart.

#pragma once

// nav_map_teleport -- what NeuroNetNavMap's show handler stores to bDebugTeleportMode (+0x818),
// where retail stores 0 (0x00494627).
extern unsigned char G_bDevNavMapTeleport;

// nav_map_zone_outlines -- what the NeuroNetNavMap constructor stores to bDrawZoneOutlines
// (+0x898), where retail stores 0 (0x0048e337).
extern unsigned char G_bDevNavMapZoneOutlines;

// Reads [Developer] of IniPath: nav_map_teleport and nav_map_zone_outlines into the two bytes
// above, run_when_inactive into g_display.present_when_inactive, menu_layout_frames into
// G_bUiPageLayoutFrames (DAT_0067dbc4), and every `option = <name>, <value>` into the value of
// the option table rows of that name (g_display.options). WinMain calls it once, after
// LoadStartupConfig has scattered the option defaults and the spew log is open, before anything
// reads an option and before the window exists.
void LoadDeveloperSwitches(const char* IniPath);
