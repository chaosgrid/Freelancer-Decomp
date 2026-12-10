// The [Developer] section of freelancer.ini as the client reads it: switches for features the
// original contains complete and never switches on (nav map teleport and zone outlines, a game
// that keeps running in an inactive window, layout frames on the PAGE_* screens, the values of
// the developer option table). Without the section every value is the original's. Drawing
// while the window is inactive is the port's addition to run_when_inactive (Window.cpp).
// allow_multiple_instances of the same section is read by ClientAllowsMultipleInstances
// (Main.cpp), missions_cannot_fail by Content.dll.
//
// Port-only: no retail counterpart.

#pragma once

// nav_map_teleport -- what CNNNavMap's show handler stores to m_DebugTeleportMode, where the
// original stores 0.
extern unsigned char g_DevNavMapTeleport;

// nav_map_zone_outlines -- what the CNNNavMap constructor stores to m_DrawZoneOutlines, where
// the original stores 0.
extern unsigned char g_DevNavMapZoneOutlines;

// Reads [Developer] of iniPath: nav_map_teleport and nav_map_zone_outlines into the two bytes
// above, run_when_inactive into g_Display.PresentWhenInactive, menu_layout_frames into
// g_UIPageLayoutFrames, and every `option = <name>, <value>` into the value of the option table
// rows of that name (g_Display.Options). WinMain calls it once, after
// LoadStartupConfig has scattered the option defaults and the spew log is open, before anything
// reads an option and before the window exists.
void LoadDeveloperSwitches(const char* iniPath);
