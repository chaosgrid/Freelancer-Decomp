# Options screen: files and storage

The options window of the original is `NN_Preferences : WinControl` (one vtable `0x005d4a5c`). The port is `src/freelancer/Client/NeuroNet/nn_preferences.{h,cpp}`. This page describes only the data that the window reads and writes, and where it ends and neighbouring tables begin. The structure of the window, its slots and notes on its functions are in the comments of `nn_preferences.h` and `nn_preferences.cpp`.

## Files

| File | Contents | Port code |
|---|---|---|
| `<user>\PerfOptions.ini` | floating-point performance/sound parameters, optional `[Display]` section | `LoadPerfOptions` / `SavePerfOptions` (`perf_options.cpp`); the window saves through `SavePerfOptions("PerfOptions.ini")` |
| `DATA\INTERFACE\optlist.ini` | list of rows for the three options pages (by IDS); its defaults drive the first-run seeding (below) | `NnPreferences` (`kOptListPath`), seeding — `NnPreferences::SeedGraphicsDefaults` |
| `DATA\INTERFACE\keylist.ini` | groups and key list of the Controls page (`USER_*`) | `NnPreferences` (`kKeyListPath`) |
| `DATA\INTERFACE\KeyMap.ini` | base `KeyCmd` entries and groups | `LoadKeyMapIni` (`keymap.cpp`) |
| `<user>\UserKeyMap.ini` | user overrides | `LoadUserKeyMapIni`, `SaveUserKeyMapIni`, path — `EnsureUserKeyMapPath` |

`UpdateKeyCmdBinding` edits a binding on the Controls page live. It works on the `KeyCmd` table that `keymap.cpp` owns.

## Related data outside the options screen

- The graphics preset (`default_graphics`) is chosen on the first run by the hardware probe `ProbeMachineGraphicsLevel` (`perf_options.cpp`). The estimate is the minimum of CPU and GPU, taken through `QueryDeviceAbility` and `Timing::GetMachineSpeed`. The registry of options is described in `src/freelancer/Client/Core/perf_options.h`.
- First-run seeding (`NnPreferences::SeedGraphicsDefaults`, `FUN_004a9380` in the original) does three things in one call:
  1. `PrefOption::ParseLine` (`FUN_004afd80`) gives each option that has an `optlist.ini` row the value `Default * 0.01`, whatever the kind of the row. The options are applied.
  2. The probe sets `default_graphics` and `general_graphics`.
  3. The row cascade `ApplyPercent` (`FUN_004b0370`) sets every row that has a default, through the setters of the Options screen. A slider gets `Default * 0.01`. A toggle is on when `Default > 0.999`. The difficulty row `0x57f` gets `Default * 0.5`. Then it applies the graphics preset.

  Step 3 overwrites step 1 before any frame runs or the file is written. Only the rows `0x534` and `0x657` keep the value of step 1, on a device that lacks the matching ability. A player on the first run gets the cockpit on, the transition scripts enabled and difficulty `1.0`. The stock screen never shows the difficulty row (index 18 of `[Video]`), because a page shows the rows 0..13 of its section. The values and the meaning of the keys are in [client-ui-config.md](../ini/client-ui-config.md#33-first-run-seeding).
- `game_options` (`GetGameOption`, `DAT_00679be8` in the original) is a separate table of debug switches. The menu that edited it is cut from the shipped build, so the original does not write to it after initialization, and the options window does not touch it. Details are in `game_options.h` and [freelancer.md](freelancer.md).
