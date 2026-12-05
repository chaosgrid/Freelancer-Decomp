# WinMain: client start-up order

This page describes how `freelancer.exe` reaches the game loop, and in which order it uses the other modules. The original is `WinMain` (`FUN_005b2f50`, source file `E:\FL\Scratch\Source\Client\main.cpp`). The port is in `src/Freelancer/Client/Core/Main.cpp`, `src/Freelancer/Client/Core/EngineInit.cpp` and, for the game window (step 6, `CreateGameWindow`), `src/Freelancer/Client/Core/RenderMgr.cpp`. Facts about single functions are in the comments at the functions in those files. Ranges of the exe without a function entry are in [freelancer.md](freelancer.md).

## Order

1. Mutex `FreelancerClient`. The original exits with 1 at once when the mutex exists. The port notes it and decides right after the change of directory to the program's folder, before step 2, from the port-only key `[Developer] allow_multiple_instances` (see [deviations.md](../deviations.md) and [developer_switches.md](../developer_switches.md)). Then `SetCurrentDirectory` to the exe directory. The working directory set in Visual Studio has no effect after this.
2. Check for `..\DATA\CHARACTERS\ANIMATIONS\FACIALMALE.ANM`. If it is missing, the original starts `FLServer.exe` and exits.
3. EULA (`FUN_005b2d60`, `RunEulaGate`): the third-party `EBUEula.dll` is loaded from `bin\` as it is, and its `EBUEula` export is called. If the user refuses, the return code is 1.
4. `CoInitialize`, `LoadLibrary(resources.dll)`, `DACOM_GetDllVersion`, spew log.
5. `ApplyClientCommandLineFlags`, then `DisplaySettings::LoadStartupConfig` (`FUN_005621a0`): `freelancer.ini` and the data path. Both happen before the window is created, as in the original.
6. `RegisterClass("Freelancer")`, `CreateGameWindow` (`FUN_004246e0`).
7. `InitializeEngine` (`FUN_005b1300`):
   - `DALib::Startup` and `OpenData(data_path)` (loading `[Libraries]` from `DACOM.INI`).
   - A check that the required components are present (`FDUMP` on failure).
   - `Async::Startup`, `Timing::init`, `Pipeline::Init`, `PerfOptions.ini`.
   - The display parameters of the command line (`DisplaySettings::ApplyCmdlineOverrides`, applied to the mode that `PerfOptions.ini` filled).
   - Render device check, `DataConfig::startup`.
8. Game loop: `UpdateClientTiming` (`FUN_005b2360`) and `PumpMessages` (`FUN_005b0b60`).

## Command line

`FUN_005b2cb0` (`ApplyClientCommandLineFlags`) parses `+G`/`-G`, `+P<port>` and `+S<host:port>`. The sign and the case are ignored. A token without a sign has no meaning.

`DisplaySettings::ApplyCmdlineOverrides` (`FUN_004242e0`) parses the display parameters (windowed or full-screen mode). `InitializeEngine` calls it.

`WinMain` of the original has no other checks of the command line. The quick start in single player goes through the `[Login]` auto-login in `freelancer.ini` (`FUN_005b20a0`).

The build output directory is `bin\`, next to `DATA` through `..\DATA`.
