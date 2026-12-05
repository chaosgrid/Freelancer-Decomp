# Freelancer Decomp: documentation

This project is the source code of the **Freelancer** game client and server (Digital Anvil /
Microsoft, 2003), rebuilt in C++ from the original game. The aim is a game that behaves like the
original, with code that can be read, understood and changed. See [MISSION.md](MISSION.md).

The repository contains no game data. To build and run it you need your own copy of Freelancer
(see the [README](../README.md) in the repository root).

## Where to start

| You want to | Read |
|---|---|
| Build and run the game | [../README.md](../README.md) |
| Know which settings exist and where each ini file is read | [ini/README.md](ini/README.md): every ini file, section and key the code reads |
| See how the modules fit together | [dll_inventory.md](dll_inventory.md): every DLL, what it does and where its source is |
| Call from one module into another | [cross_dll_protocol.md](cross_dll_protocol.md) |
| Know which libraries of other parties the game contains and how the copies here differ from the original's | [third_party.md](third_party.md) |
| Know where the game behaves differently from the original on purpose | [deviations.md](deviations.md) |
| Switch on features the original contains but never switches on | [developer_switches.md](developer_switches.md): the `[Developer]` section of `freelancer.ini` |
| Know which bugs of the original are fixed | [retail_bugs_fixed.md](retail_bugs_fixed.md): one row per fix, and a second table of optional fixes that are off by default |
| Know which bugs and oddities of the original the code keeps on purpose | [retail_bugs_kept.md](retail_bugs_kept.md): each with the reason it is kept |
| Know which checks the code makes on network input that the original does not make | [network_hardening.md](network_hardening.md) |
| Work on one part of the game | the module pages below |
| Change code | [refactoring.md](refactoring.md): the code rules |

## Module pages (`re/`)

| Area | Pages |
|---|---|
| Engine core | [dacom](re/dacom.md) (object manager, ini parser) · [dalib](re/dalib.md) · [readfile](re/readfile.md) (file system) · [x86math](re/x86math.md) · [system](re/system.md) · [engbase](re/engbase.md) · [zlib](re/zlib.md) · [winmain](re/winmain.md) · [resources](re/resources.md) · [movie](re/movie.md) |
| Rendering | [render](re/render.md) (pipeline, meshes, images) · [shading](re/shading.md) (textures, materials) · [alchemy](re/alchemy.md) (particle effects) · [deformable2](re/deformable2.md) (characters) · [rp9](re/rp9.md) (the Direct3D 9 renderer) |
| Audio | [audio](re/audio.md) |
| Scripting | [thorn](re/thorn.md) (cutscene scripts) · [thorn_thn_format](re/thorn_thn_format.md) (the `.thn` file format) |
| Game data and logic | [common](re/common.md) · [common_archetype](re/common_archetype.md) · [common_physys](re/common_physys.md) · [content](re/content.md) · [mission script format](re/content_mission_script.md) · [mission conditions](ini/missions-conditions.md) · [mission actions](ini/missions-actions.md) |
| Client | [freelancer](re/freelancer.md) · [freelancer_cliobj](re/freelancer_cliobj.md) · [equip_fx_factory](re/equip_fx_factory.md) · [dealer_equip_stats](re/dealer_equip_stats.md) · [options_screen](re/options_screen.md) · [hd_edition](hd_edition.md) (widescreen) |
| Server and network | [server](re/server.md) · [rpclocal](re/rpclocal.md) (packets between client and server) · [packet_format_quirks](re/packet_format_quirks.md) (oddities of the original packet format that must be kept) · [gundll](re/gundll.md) (the list server library) · [list_server_protocol](re/list_server_protocol.md) (the protocol between the game and a list server) · [listserver](listserver.md) (the project's list server program) |
| Build | [crt_compat](crt_compat.md) (where the modern C runtime differs from the 2003 one) |

## Terms used in these pages

- **Retail** or **the original**: the game as it was shipped, version 1.1.
- **The port**: this project's code.
- **`FUN_0049aa30`, `.text:065c3730`**: the address of a function or an instruction in the
  original game's program files. A comment with such an address says which original code a
  function was rebuilt from.
- **Substitution**: new code written in place of the original's mechanism. See
  [substitutions.md](substitutions.md).

## Folders

```
src\        the Visual Studio solution (Freelancer.sln) and all source code
bin\        the Release build, and the ini files the game starts with
bin_debug\  the Debug build
binasan\    the DebugASan build
EXE\        gundll.dll, the multiplayer server list library: a copy the Release build writes here
DATA\       the game data from your own copy of Freelancer (not in the repository)
docs\       this documentation
```

The list server library `gundll.dll` is rebuilt in `src\Network\GunDll`; every configuration builds it into its own output folder, and the
Release build also copies it to `EXE\`, the folder the path `..\exe\gundll.dll` names for a game
started from one of the output folders. `EBUEula.dll`
(the licence dialog) is taken unchanged from the original game because it is a third-party part
that was not rebuilt. Everything else the game loads is built from `src\`.

## Building

You need Visual Studio 2026 with the C++ desktop workload and a Windows 10 or 11 SDK. No old
DirectX SDK is needed. Everything builds as 32-bit.

```
MSBuild.exe src\Freelancer.sln -t:Build -p:Configuration=Release -p:Platform=Win32
```

| Configuration | Output folder |
|---|---|
| Release | `bin\` |
| Debug | `bin_debug\` |
| DebugASan | `binasan\` (with AddressSanitizer) |

Start `freelancer.exe` from inside the folder of the configuration you built.

The ini files in `bin\` are the ones to edit. The Debug and DebugASan builds copy them from
there, with the paths adjusted.
