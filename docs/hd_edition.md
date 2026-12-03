# Widescreen and Freelancer: HD Edition

This page describes the widescreen support of the port and what the community modification "Freelancer: HD Edition" (HD) changes in the game. The port implements widescreen. The other HD changes are not implemented.

## Widescreen in the port

The "Hor+" mode is always on:

- Cameras widen the frustum horizontally. The vertical angle stays as on 4:3.
- The Win3D interface stays 4:3 in the centre of the screen.
- The corner HUD windows are moved towards the screen edges by a camera shift.
- The resolution list of the settings page starts with the device's resolutions of the desktop's aspect ratio, up to and above the desktop resolution, followed by the original's 4:3 resolutions. A fullscreen start without a saved size uses the desktop resolution when the desktop is at least 800×600 and at least as wide as 4:3 and the device has more than 16 MB of video memory.

The code is in `Core/Widescreen.h` and `Space/HUD/WidescreenHUDShiftScope.*`. The port has its own mechanism for this. It replaces the widescreen recalculation of `jflp.dll` and the HUD shift of `HudShift.dll`, and does not repeat their byte patches.

The mechanism is described in [re/freelancer.md](re/freelancer.md) and in the first entry of [deviations.md](deviations.md).

`jflp.dll` and `HudShift.dll` are not added to `bin/DACOM.INI`. They patch fixed addresses and crash the client.

## What HD changes

The HD v0.7.1 installation consists of the layers below. It was compared with the sources of the plugins (FLHDE/flplusplus, FLSharp, adoxa, jflp v1.27). The installed plugins are older than the public sources: FLSharp is 0.8.0 (the sources are 0.9.2), and flplusplus lacks touchpad, confine_cursor, vsync, max_fps and direct_ips.

| Layer | What | Impact on the port |
|---|---|---|
| DATA | hundreds of INI files converted from BINI to text; new models, ALE, THN, fonts | data only; the reader accepts text. New plugin ini files: `HudShift.ini`, `ranks.ini`, `Territory.ini`, `storyfactions.ini`, `MultiIntro.ini` |
| Resource DLLs | changed texts; new `Controls.dll` (`.rsrc` only) in `[Resources]`, IDS `0x7xxxx` | data |
| Static byte patches | patched exe/DLLs (Freelancer.exe, Common, Server, rendcomp, rp8, DALib, ebueula) | would be written as C++ in the corresponding functions |
| Plugin DLLs | `jflp.dll` and 17 plugins in `dacom.ini [Libraries]`, `callsign.dll` in `[Initial SP DLLs]` | would be written as C++ |
| External wrappers | `d3d8.dll`, `dinput8.dll`, ReShade | no code needed |
| Server side | `FLHook.dll` and plugins | multiplayer |

## Changes by plugin

**jflp (widescreen, statistics, small changes).**

- Recalculation of FOV, proportions and UI width on every mode change.
- A mode list without the 4:3 filter, and a default mode equal to the desktop.
- THN cameras.
- Power, Engine, Scanner, Tractor and Armor statistics in the dealer infocards.
- "C4" sectors instead of "4C".
- Alt+Enter.
- Roll in mouse flight.
- 8-way strafe.
- The first weapon group is active on start.
- A number of FDUMP suppressions.

**Byte patches.**

- Gamma `slider + 0.75`.
- Texture group limit.
- Chat pool and length.
- IDS replacements on `Controls.dll`.
- HUD thresholds (ContactList "Far", cruise speed) and the group update period on NavMap.
- FPS limit from RTC.
- Removed EULA, ESRB and mutex.
- VRAM check.
- In the DLLs: IVP damping, a docking cancel distance of 50 km, explosions without distance falloff, saves without encryption, and AA/AF as configuration values instead of constants.

**flplusplus.**

- `lod_scale`, `pbubble_scale`, `character_detail_scale` and `asteroid_dist_scale`.
- Save and screenshot folders (PNG via WIC).
- Private fonts from `fonts.ini [FontFiles]` (the HD data requires them).
- `Restart.fl` regeneration.

**FLSharp 0.8.0.**

- Better object synchronisation (`CheckForSync` intervals and thresholds).
- Waypoint fixes.
- Sound and weapon animation fixes, and flashes on every barrel.
- Copy and paste in `RichTextEditWin`.
- A resolution list of up to 127 modes.
- Test sounds in the settings.
- Display of the required reputation.
- Crash fixes.

**Other plugins.** DelayDisplay (delay and ammo in the weapon list), HudShift (a shift of about 385 HUD coordinates for widescreen, keyed by addresses in the original), numeric, ranks, storyfactions, Territory, TurretZoom, MultiIntro, WheelScroll, Zone, rus_chat/cyrillic_chat, HUDless, Hail, callsign, MPRep, gls_workaround.

## Not implemented

The following does not exist in the port: `hd_edition.h`, the `FL_HD_*` switches, the `FreelancerEdition` property, the `binhd\` directory, `FHdConfig`, and the recognition of HD plugin entries in dacom.

Intended approach for HD changes:

- Each HD change is plain C++ in the module that holds the original function, behind one compile-time switch (`#if`) and marked with a `// HD:` comment. Without the switch the build contains no HD code.
- Numeric parameters (lod_scale, TurretZoom arguments, HudShift positions) are read at start-up from the same HD files the plugins use.
- In HD, a plugin entry in `dacom.ini` switches the plugin on. The port would recognise such an entry together with the arguments of its line. An unknown name must still fail with an error.
- The original reads some constants from the shared `.rdata`. The port has a separate literal for each reader, so an HD value must be applied to each reader. HudShift needs named constants instead of literals.
- Behaviour is carried over, not bytes: the enemy-targeting hint (J1) keeps working and only its FDUMP is removed. The 0.85 factor applies only to `HUD_Core::DrawBars`, not to the Sun corona or the engine sound. The frame limiter stays `Sleep(1)`, or waits on a high-resolution timer if needed. Cyrillic input is for real cp1251 only, and Latin-1 keeps working. `%Z` in `FmtStr::Sprintf` changes globally only if the Zone texts require it. Patches that only produce log strings are not carried over.
- FLSharp 0.8.0 is the reference. Multiplayer items (synchronisation, chat, server list, MPRep, FLHook) come after the singleplayer items.

Not in the installed HD version and not implemented: FLSharp 0.9.2 (fixes for the dealer crash and the server filter, waypoint names, group relations, cursor, camera, light limit) and the new flplusplus keys (`touchpad_support`, `confine_cursor`, `vsync`, `max_fps`, `direct_ips`). The installer options that the installation does not apply (LevelRequirements, AdvWideHUD, SkippableCutscenes, TopDownTargetView, Windowed/Borderless, DoNotPauseOnAltTab) could become runtime settings.
