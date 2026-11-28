# Freelancer Decomp — documentation

Freelancer Decomp is a from-source reimplementation of the **Freelancer** game client
(Digital Anvil / Microsoft, 2003). Every module of the original client is rebuilt as C++ source
that is checked against the retail disassembly. The goal is a working client whose behaviour
matches the original, with documented internals that can be modified. See [MISSION.md](MISSION.md).

The project contains **no game assets and no retail binaries**. To build and run it you need
your own installation of Freelancer (see [Local layout](#local-layout)).

## Where to start

| You want to… | Read |
|--------------|------|
| Know what is configurable, and where each INI file is read | [ini/README.md](ini/README.md) — reference of every INI file, section and key the code reads |
| Understand how the modules fit together | [dll_inventory.md](dll_inventory.md) — one table of every DLL, its role and its source directory |
| Call into another module / find out what an interface slot is | [cross_dll_protocol.md](cross_dll_protocol.md) — the method |
| See what the port does differently from retail | [deviations.md](deviations.md) — the ledger of known divergences; [substitutions.md](substitutions.md) explains the concept of "substitution" |
| See the retail bugs, quirks and open questions found in the code | [sweep_issues.md](sweep_issues.md) — one entry per finding: what happens, when it matters, a possible fix, and the owner's decision |
| Work on one subsystem | the module documents below |
| Find the retail function behind a piece of code | the comment at the function: it names the retail address (`FUN_xxxxxxxx`, `.text:xxxxxxxx`), which you look up in the Ghidra listing (see [Local layout](#local-layout)); [re/ghidra_listing_gaps.md](re/ghidra_listing_gaps.md) lists code the listing has no function for |
| Follow the code rules when changing something | [refactoring.md](refactoring.md) — names, types, casts, what a behaviour-preserving change must prove |

## Module documents (`re/`)

| Area | Documents |
|------|-----------|
| Engine core | [dacom](re/dacom.md) (object manager, built-in INI parser) · [dalib](re/dalib.md) · [readfile](re/readfile.md) (file system) · [x86math](re/x86math.md) · [system](re/system.md) · [engbase](re/engbase.md) · [zlib](re/zlib.md) · [winmain](re/winmain.md) · [resources](re/resources.md) · [movie](re/movie.md) · [imeui](re/imeui.md) · [luaprofile](re/luaprofile.md) |
| Rendering | [render](re/render.md) (pipeline, RendComp, ximage) · [shading](re/shading.md) (textures, materials, FLAppearance) · [alchemy](re/alchemy.md) (particles / FX) · [deformable2](re/deformable2.md) · [rp9](re/rp9.md) (the Direct3D 9 translation of retail's Direct3D 8 renderer) |
| Audio | [audio](re/audio.md) |
| Scripting | [thorn](re/thorn.md) (scene scripts, Lua 3.2) · [thorn_thn_format](re/thorn_thn_format.md) (`.thn` file format) |
| Game data and logic | [common](re/common.md) · [common_archetype](re/common_archetype.md) · [common_physys](re/common_physys.md) · [content](re/content.md) · [mission script format](re/content_mission_script.md) · [mission conditions](ini/missions-conditions.md) · [mission actions](ini/missions-actions.md) |
| Client executable | [freelancer](re/freelancer.md) · [freelancer_cliobj](re/freelancer_cliobj.md) · [equip_fx_factory](re/equip_fx_factory.md) · [dealer_equip_stats](re/dealer_equip_stats.md) · [options_screen](re/options_screen.md) · [hd_edition](hd_edition.md) (widescreen) |
| Server / network | [server](re/server.md) (Server.dll, FLServer, SP connection, remote DLLs) · [rpclocal](re/rpclocal.md) (local RPC packet protocol) |
| Build and CRT | [crt_compat](crt_compat.md) (modern CRT/STL vs. the retail VC6 runtime) · [refactoring](refactoring.md) (code rules) |

## Local layout

```
Freelancer\
  src\        Visual Studio solution (Freelancer.sln) — all project source code
  bin\        Release output + the dev *.ini files (source of truth for the INI files)
  bin_debug\  Debug output       binasan\  DebugASan output
  EXE\        gundll.dll, the retail GUN client (multiplayer server list), loaded as ..\exe\gundll.dll
  DATA\       retail game data (not in git)
  references\ a retail installation and the Ghidra listings of its binaries
              (not in git; reference only, never loaded)
  docs\       this documentation
```

`DATA\` comes from your own Freelancer 1.1 installation. The only retail binaries loaded at
runtime are `EXE\gundll.dll` and `EBUEula.dll` (the EULA dialog), which are in the repository;
every other module is built from `src\`, and `bin\DACOM.INI` points every `[Libraries]` entry
into `bin\`.

`references\` is what the reverse-engineering work reads: `references\Freelancer_original\`
is an untouched retail 1.1 installation, and `references\ghidra_export\<module>.asm` / `.c`
are the Ghidra listings the retail addresses in the source comments and in these documents
refer to (`FUN_xxxxxxxx` is Ghidra's name for the function at that address).

## Building

Requires Visual Studio 2026 (MSVC v145, Win32 target) and the Windows 10/11 SDK (no legacy DirectX SDK required).

```
MSBuild.exe src\Freelancer.sln -t:Build -p:Configuration=Debug -v:minimal
```

| Configuration | Output directory |
|---------------|------------------|
| Debug | `bin_debug\` |
| Release | `bin\` |
| DebugASan | `binasan\` (AddressSanitizer; copies the `clang_rt.asan_*` runtime next to the exe) |

Run `freelancer.exe` from the directory of the configuration you built. Debug and ASan builds
copy the dev `*.ini` from `bin\` with paths rewritten (`src/copy_dev_ini.py`) — edit the files in
`bin\`, not the copies. The two retail DLLs (`EXE\gundll.dll`, `EBUEula.dll`) are not
ASan-instrumented.

Hunting memory leaks: [memory_diagnostics.md](memory_diagnostics.md).
