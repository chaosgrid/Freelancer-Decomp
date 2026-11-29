# Developer switches: the `[Developer]` section of freelancer.ini

The original game contains features that are complete in its code and that it never switches on. The section `[Developer]` of `freelancer.ini` switches a set of them on. The section exists only in the port; the original has no such section and does not read it.

- Every key is absent by default. An absent key, or a key set to `false`, gives the behaviour of the original.
- Key names are lower case with underscores. Section and key names are compared without regard to case, as everywhere in the file (see [ini/parsers.md](ini/parsers.md)).
- The section is read once at start-up. A change takes effect at the next start.
- `bin\freelancer.ini` carries the section commented out, one line of explanation per key.
- Each switch that is on writes one notice line to `FLSpew.txt` (in `%LOCALAPPDATA%\Freelancer`), for example `Developer: nav_map_teleport is on`. Each accepted `option` line writes `Developer: option <name> is <value>`; an `option` line that is not accepted writes one warning line.

```ini
[Developer]
allow_multiple_instances = true
nav_map_teleport = true
nav_map_zone_outlines = true
run_when_inactive = true
missions_cannot_fail = true
menu_layout_frames = true
option = INVERSE MOUSE, 1
option = HUD, 0
```

## Multiplayer

The switches also work in multiplayer. Each one acts in the process that reads it: the client keys change what this client does and computes, `missions_cannot_fail` changes what the server process does. Using a switch that gives an advantage (`nav_map_teleport`, `missions_cannot_fail`, `option = DISABLE_COLLIDE`, the display switches that show or hide objects) on someone else's server is cheating.

## Keys

| Key | What it does | Original address | Single player / multiplayer | What can go wrong |
|---|---|---|---|---|
| `allow_multiple_instances` | Several clients run on one machine. Without the key a second client exits with code 1. | single-instance mutex `FreelancerClient`, `0x005b2f87..0x005b2fac` | Client. See [deviations.md](deviations.md). | The clients share the user folder (saves, `PerfOptions.ini`, `FLSpew.txt`). |
| `nav_map_teleport` | Each time the nav map opens, it shows "TELEPORT TO?". The first click on the system map (a click, not a drag; in space, not docked) moves the player's ship to that point of the map plane, with its orientation and velocity kept, and the mode ends until the map opens again. While the mode is on, that click does not open the object tools. | nav map flag `+0x818`, stored at `0x00494627`; click handler `0x00497fa7` | Client. In multiplayer the client moves its own ship and sends the new position; the stock server accepts it. | The ship can land inside a planet, station, sun or field. A map that shows another system gives a point that is used in the current system. Trade lane travel and autopilot continue from the new point. Mission triggers on the way are skipped. |
| `nav_map_zone_outlines` | Every zone of the current system is drawn on the system map as thin red outlines: spheres and ellipsoids as rings, boxes as their top rectangle, cylinders as their side rectangle. | nav map flag `+0x898`, stored at `0x0048e337`; drawing `0x0049aa30` | Client, display only. | Many lines in systems with many zones. Zone extents that the stock map does not show become visible. |
| `run_when_inactive` | A windowed single-player game keeps its simulation running while its window is not active. The picture is not updated until the window is active again. Without the key the simulation stops as well. | `DAT_0067a438`, read at `0x005b2667` | Client. Single player in a window only; full screen and multiplayer are not affected (a multiplayer game never stops). | The game goes on while the player is away, including combat. |
| `missions_cannot_fail` | Every request of a story mission to set the mission to "failed" is dropped (the action `Act_ChangeState` with `FAIL`, the countdown warnings, friendly fire). Requests to succeed pass. Random missions are not affected. | mission script flag `+0x2b0`, stored at `0x06eb7793`, tested at `0x06eb9730` (content.dll) | Read by Content.dll from the `freelancer.ini` next to the program that runs it, at the first mission. Single player: the same file as the client. Multiplayer: the server's file counts; a client's key has no effect on a server. The stock `[Initial MP DLLs]` starts no story missions, so the key has an effect on a server only if its operator adds them. | A mission that can only go on through its failure stays where it is. A save made in that state keeps it. |
| `menu_layout_frames` | A red frame round each element (text, text button, list, mesh, character preview) of the `PAGE_*` menu screens: server list, character selection and creation, account selection, credits. | `DAT_0067dbc4`, read at `0x00599ce0`, `0x0059a310`, `0x0059a6a0`, `0x0059ab6c`, `0x0059bda0` | Client, display only. | Nothing beyond the frames. |
| `option` | `option = <name>, <value>`: sets the value of the entry of the developer option table with that name. One line per entry; several lines for one name: the last one counts. See below. | descriptor table `0x006143b8`, values `0x00679be8`, accessor `0x005792b0` | Client. | Depends on the entry. |

## The developer option table

The original keeps a table of 71 rows (70 entries; one entry has two rows) of developer options: name, value, and whether the row is a group header. The menu that edited it is not in the game, so every entry keeps the value from the table. About 200 places in the game test these values.

- `option = <name>, <value>` sets the value of every row with that name before any of these places reads it.
- The name is the table's own spelling, compared without regard to case: blanks inside the name count (`INVERSE MOUSE`), the brackets of the group headers are part of the name (`[INTERFACE]`).
- The value is an integer (32 bits). It is stored as given; what the reading code does with it is listed below.
- A line with an unknown name, or without a value, is ignored and writes one warning line to `FLSpew.txt`.

### Entries with a reader

Index, name and default as in the table. A group header (`[...]`) is tested together with the entries under it; setting a header to 0 switches the whole group off. "Off" means: the thing is not drawn or not done.

| Index | Name | Default | What a value does |
|---|---|---|---|
| 0x06 | `[INTERFACE]` | 1 | 0: no interface controls, no HUD, no mouse cursor, no text windows. |
| 0x08 | `TEXT` | 1 | 0: font strings off. |
| 0x09 | `NEURONET` | 2 | 0: NeuroNet controls off. Only 0 is tested. |
| 0x0a | `HUD` | 1 | 0: the flight HUD off (for screenshots). |
| 0x0b | `SHIP WIRES` | 1 | 0: ship wireframes off, the target view as well. |
| 0x0c | `TARGET WINDOW LOCK` | 0 | 1: the target view looks at the target in the target's own frame instead of along the player's line of sight. |
| 0x0e | `DRAW MOUSE` | 1 | 0: mouse cursor off. |
| 0x13 | `DRAW TEXT CONTROLS` | 1 | 0: NeuroNet text controls and tooltips off. |
| 0x14 | `DRAW BUTTON CONTROLS` | 1 | 0: NeuroNet buttons off. |
| 0x15 | `DRAW STATIC CONTROLS` | 1 | 0: static controls off. |
| 0x16 | `DRAW SCROLL BAR CONTROLS` | 1 | 0: scroll bars off. |
| 0x17 | `INVERSE MOUSE` | 0 | 1: mouse flight with the vertical axis inverted. |
| 0x18 | `LIGHTING` | 2 | 0: flat lighting. Only 0 is tested. |
| 0x19 | `[BACKGROUND]` | 1 | 0: stars, background and space dust off. |
| 0x1a | `STARS` | 1 | 0: star sphere off. |
| 0x1b | `[OBJECTS]` | 1 | 0: ships, characters, solars and other objects off. |
| 0x1c | `CHARACTERS` | 1 | 0: characters in rooms off. |
| 0x1d | `SHIPS` | 1 | 0: ships off. |
| 0x1e | `PROJECTILES` | 1 | 0: projectiles not drawn. |
| 0x1f | `DEBRIS` | 1 | 0: debris not drawn. |
| 0x20 | `SOLAR` | 1 | 0: solars not drawn. |
| 0x21 | `ASTEROIDS` | 1 | 0: asteroids off. |
| 0x22 | `DYN_ASTEROIDS` | 1 | 0: dynamic asteroids off. |
| 0x23 | `PLANETS` | 1 | 0: planets off. |
| 0x24 | `SUN` | 1 | 0: suns off. |
| 0x25 | `[EFFECTS]` | 1 | 0: effects off. |
| 0x26 | `PARTICLES` | 1 | 0: particles off. |
| 0x27 | `NEBULA` | 1 | 0: nebulae off. |
| 0x28 | `SUN_EFFECTS` | 1 | 0: sun glow and lens flare off. |
| 0x29 | `FLASHLIGHTS` | 1 | 0: lights off; 1: lights with flares; another value: lights without flares. |
| 0x2a | `TRADE_LANES` | 1 | 0: trade lane effect off. |
| 0x2b | `SHADOWS` | 1 | 0: room shadows off. |
| 0x2c | `ASTEROID_EXT` | 2 | 0 or less, 3 or more: asteroid field extras off; 1: without billboards; 2: all. |
| 0x2d | `[AUDIO]` | 1 | 0: pitch bend off, and the number of sounds at once is 128 instead of `max_submitted_sounds`. |
| 0x34 | `PITCH_BEND_SOUNDS` | 1 | 0: engine pitch bend off. |
| 0x35 | `[PLAYER]` | 0 | Tested together with `AUTO_AIM`. |
| 0x36 | `AUTO_AIM` | 0 | 5, with `[PLAYER]` above 0: the aim point no longer snaps onto a lead marker under the cursor. |
| 0x37 | `DISABLE_COLLIDE` | 0 | Not 0: collisions of the player's own ship off, see below. |
| 0x38 | `SURFACE_HIT_EFFECTS` | 1 | 0: surface hit effects off. |
| 0x39 | `SPLASH_HIT_EFFECTS` | 0 | 1: splash hit effects also on the player's own ship. |
| 0x3b | `AMBIENT` | 0 | n: n added to each channel of the system's ambient light; a sum above 255 is cut to 255, a negative sum wraps round. |
| 0x3e | `LIKE_PETAL` | 0 | 1: base rooms without characters and ships. |
| 0x40 | `ALCHEMY_LOD` | 1 | 0: particle level of detail off. |
| 0x43 | `BATCH_PARTICLES` | 0 | 1: particles drawn through the material batcher (another drawing order). |
| 0x44 | `USE_DYN_VB` | 1 | A value other than 1: dynamic vertex buffers off. |
| 0x45 | `COPY_TO_DYN_VB` | 1 | A value other than 1: copying into dynamic vertex buffers off. |

`DISABLE_COLLIDE`: while the value is not 0, the collisions of the player's current ship are switched off whenever they are on, so the setting holds for every ship of the session and comes back after anything that switches the collisions on again (the end of a launch from a base, a new ship after death or after buying one). The ship flies through other ships, stations and planets without colliding. Shots are found by rays through the physics collision tree, which a ship without collisions is not in, so shots do not hit it where this is computed. Whether explosion damage (missiles, mines) still reaches the ship is not established. In single player the game is computed in the client's process, so the switch applies to the whole game. In multiplayer it applies only to what this client computes: the server still collides the ship, registers hits on it and corrects its position. The original's own reader takes the value the first time it runs and acts only on a later change, so in the original a changed default alone has no effect.

### Entries without a reader

Nothing reads these entries; a value set for them has no effect: `[OUTLINES]`, `PHYS WIRES`, `PHYS SPHERES`, `SHIELDS`, `PHANTOMS`, `HOTSPOTS`, `BUTTONS`, `AUTO OPEN TARGET WINDOW`, `DISPLAY SHIP IDS`, `DISPLAY INTERFACE TIMING`, `DISPLAY PLAYER STATS`, `SWITCHING TARGETS CLEARS MANEUVER`, `VOL_MUSIC`, `VOL_VOICE`, `VOL_SFX`, `VOL_INTERFACE`, `VOL_AMBIENCE`, `VOICE PROFILE OFFSET`, `[MISC]`, `DETAIL_LEVELS`, `CHAR_PLACES`, `LIGHTS_DEBUG`, `COMM_LOG`, `[ALCHEMY_DEBUG]`.

## Source

| Part | File |
|---|---|
| Client reader (all client keys but `allow_multiple_instances`) | [developer_switches.cpp](../src/freelancer/Client/Core/developer_switches.cpp) |
| `allow_multiple_instances` | [main.cpp](../src/freelancer/Client/Core/main.cpp), `ClientAllowsMultipleInstances` |
| `missions_cannot_fail` | [ContentDeveloper.cpp](../src/Content/Core/ContentDeveloper.cpp) |
| The option table | [game_options.cpp](../src/freelancer/Client/Core/game_options.cpp) |
| `DISABLE_COLLIDE` | [client_ship_gameobj.cpp](../src/freelancer/Client/Space/client_ship_gameobj.cpp), `FClientShipGameobj::update` |
| Layout frames | [ui_page.cpp](../src/freelancer/Client/Interface/UIPage/ui_page.cpp), `UiPageDrawLayoutFrame`, and the `Draw` functions of the `ui_*.cpp` files beside it |
