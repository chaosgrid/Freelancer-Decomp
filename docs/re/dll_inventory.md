# Freelancer DLL inventory

A map of the client's modules: what each retail DLL does, where its port lives and whether it is ported at all. It exists to quickly tell which `src/` directory to go to and which `EXE\` files are only a reference. Module details are in `docs/re/<module>.md` (if present); per-function facts are in the comments at the functions in `src/<module>/`, and progress figures are deliberately absent here. Calls through a foreign vtable: [cross_dll_protocol.md](cross_dll_protocol.md).

Status: **port** — `src/<module>/` exists and builds into `bin\`; **none** — there is no port. How complete a port is, is in the source comments, in [sweep_issues.md](../sweep_issues.md) and in [deviations.md](deviations.md), not here.

Retail DLLs are never loaded: `bin/DACOM.INI` sets `DllPath = .\` and every `[Libraries]` entry points into `bin\`. The retail `[Libraries]` list is `EXE/DACOM.INI`; `FL_DevOnlyLibs.ini` from there is absent from the repository.

## Engine (the DACOM chain, order as in `[Libraries]`)

| DLL | Role | Sources | Status |
|-----|------|-----------|--------|
| `dacom.dll` | core: `COManager`, the built-in INI parser (`IProfileParser`), CRC registry, `FDUMP`, `LogStream` | `src/dacom` | port |
| `DALib.dll` | `DALib::Startup/Shutdown`, brings up the rest of the engine; in retail pulls in zlib by ordinal | `src/DALib` | port |
| `ReadFile.dll` | `FileSystem` (DOS/UTF/MEM), `SearchPath` | `src/ReadFile` | port |
| `x86math.dll` | `3DMathEngine` | `src/x86math` | port |
| `EngBase.dll` | `Animation`, `Hardpoint`, `Engine`, `ChannelArchetype` | `src/EngBase` | port |
| `system.dll` | `SystemContainer`, loading of `[System]` components | `src/system` | port |
| `rp8.dll` (port: `RP9.dll`) | render pipeline; the port is a Direct3D 9 pipeline (`DirectX9`), see [rp9.md](rp9.md) | `src/RP9` | port |
| `SoundManager.dll` / `SoundStreamer.dll` | SFX (DirectSound/EAX) and streaming audio (ACM); create DirectSound via `CoCreateInstance` | `src/SoundManager`, `src/SoundStreamer` | port |
| `Deformable2.dll` | deformable meshes, skinning, IK | `src/Deformable2` | port |
| `Thorn.dll` | THORN: `.thn` scene scripts, embedded Lua 3.2, curves | `src/Thorn` | port |
| `Shading.dll` | textures, materials, batcher | `src/Shading` | port |
| `RendComp.dll` | `VMesh`, `TriMesh`, `SphereMesh`, `RenderManager` | `src/RendComp` | port |
| `alchemy.dll` | particles / FX | `src/alchemy` | port |
| `ximage.dll` | `BigImage` (large intro/RichDisplay rasters) | `src/ximage` | port |
| `flmaterials.dll` | FL game materials, `FLAppearance` | `src/flmaterials` | port |
| `zlib.dll` | C API (not DACOM, not in `[Libraries]`); retail `DALib` imports it by ordinal | `src/zlib` | port |
| `Common.dll` | shared runtime: `Csys`, INI, networking, hardpoint, physical objects; ~3.9k exports, C++ classes, not factories. `freelancer.exe` links against our `Common.lib` | `src/Common` (+ `src/IVP`, `src/qhull`) | port |
| `luaprofile.dll` | Lua 3.2 VM, the DACOM component `"ILua"`; not loaded in retail, not in `[Libraries]`. `IProfileParser` is answered by the built-in dacom parser | `src/luaprofile` | port |
| `movie.dll` | intro video (`MediaPlayer::*`, WM ASF Reader graph) | `src/movie` | port |
| `imeui.dll` | IME UI (CJK) | `src/imeui` | port |

`IVP` (physics) and `qhull` are part of the `Common` build; the shared cross-module ABI is published in `src/include/`.

## Client, game world, server

| DLL | Role | Sources | Status |
|-----|------|-----------|--------|
| `freelancer.exe` | entry point, menu, space, UI | `src/freelancer` | port |
| `Content.dll` | missions, AI, populators; loaded from `[Initial SP DLLs]` after engine initialisation; lives in `DLLS/BIN/` | `src/Content` | port |
| `rpclocal.dll` | local SP server, a thin wrapper over `Server.dll` (`IServer`) | `src/rpclocal` | port |
| `Server.dll` | server side of the world (SP and dedicated) | `src/Server` | port |
| `FLServer.exe` | dedicated server | `src/FLServer` | port |
| `remoteserver.dll` / `RemoteClient.dll` | MP transport (client and server sides of one `Network\` code base) | `src/RemoteServer`, `src/RemoteClient`, `src/RemoteCommon` | port |
| `MemoryDiagnostics.exe` | port-only tool, no retail counterpart: drives UMDH to find leaks in the game's heap, see [memory_diagnostics.md](../memory_diagnostics.md) | `src/MemoryDiagnostics` | port |

## Resource DLLs

`resources`, `InfoCards`, `MiscText`, `MiscTextInfo2`, `NameResources`, `EquipResources`, `OfferBribeResources`, `serverresources` are purely resource DLLs (`/NOENTRY`: STRINGTABLE, RT_HTML, menus), rebuilt by `rc.exe` from `src/Resources/` into `bin\`; status **port**. More in [resources.md](resources.md).

## Without a port

| DLL | Role | Comment |
|-----|------|-------------|
| `jflp.dll`, `HudShift.dll` | mods: patch code at hardcoded VAs | must **not** be added to `bin/DACOM.INI` — crash; status: none |
| `gundll.dll` | GUN list server (COM) | none |
| `ebueula.dll` | EULA dialog | none; a third-party retail binary, called from `freelancer.exe` as is |
| `unicows.dll` | Layer for Unicode (Win9x) | none, not needed on Win10+ |
| `debuglib.dll` | dev debug overlay | none |

## Client startup order

`freelancer.exe` `WinMain` → `DALib::Startup` (reads `DACOM.INI`, loads `[Libraries]`) → opening `FileSystem` and checking that the components are present (`IHardpoint`, `IRenderer`, `ITextureLibrary`, `IMaterialLibrary`, `IAlchemy`, `IMaterialBatcher`) → render pipeline (RP9) initialisation → resource DLLs from `freelancer.ini` → Content modules → connection through `rpclocal`. The places where `freelancer.exe` does the work itself instead of calling the module's port are in [substitutions.md](substitutions.md).

## Address ranges of the retail modules

From the PE headers of the retail binaries (`references/Freelancer_original`). When an address turns up
in another module's listing, the row whose range contains it names the module it belongs to. The last
column is the module's Ghidra listing where the export under `references/ghidra_export` has one.

| Module | ImageBase | End | Size | Listing |
|--------|-----------|-----|------|---------|
| `FLServer.exe` | `0x00400000` | `0x00432000` | 200 KiB | `references/ghidra_export/flserver.exe.asm` |
| `Freelancer_Original.EXE` | `0x00400000` | `0x0068d000` | 2612 KiB | — |
| `freelancer.exe` | `0x00400000` | `0x00686000` | 2584 KiB | `references/ghidra_export/freelancer.exe.asm` |
| `implib.exe` | `0x00400000` | `0x00445000` | 276 KiB | — |
| `alchemy.dll` | `0x06200000` | `0x06260000` | 384 KiB | `references/ghidra_export/alchemy.dll.asm` |
| `Common.dll` | `0x06260000` | `0x065a4000` | 3344 KiB | `references/ghidra_export/common.dll.asm` |
| `dacom.dll` | `0x065b0000` | `0x065bb000` | 44 KiB | `references/ghidra_export/dacom.dll.asm` |
| `DALib.dll` | `0x065c0000` | `0x065cd000` | 52 KiB | `references/ghidra_export/dalib.dll.asm` |
| `debuglib.dll` | `0x065d0000` | `0x065eb000` | 108 KiB | — |
| `deformable2.dll` | `0x065f0000` | `0x06606000` | 88 KiB | `references/ghidra_export/deformable2.dll.asm` |
| `engbase.dll` | `0x06610000` | `0x0662e000` | 120 KiB | `references/ghidra_export/engbase.dll.asm` |
| `equipresources.dll` | `0x06630000` | `0x066f0000` | 768 KiB | — |
| `flmaterials.dll` | `0x066f0000` | `0x0670a000` | 104 KiB | `references/ghidra_export/flmaterials.dll.asm` |
| `imeui.dll` | `0x06710000` | `0x06720000` | 64 KiB | `references/ghidra_export/imeui.dll.asm` |
| `infocards.dll` | `0x06720000` | `0x067ff000` | 892 KiB | — |
| `luaprofile.dll` | `0x06800000` | `0x06811000` | 68 KiB | `references/ghidra_export/luaprofile.dll.asm` |
| `misctext.dll` | `0x06820000` | `0x06a57000` | 2268 KiB | — |
| `misctextinfo2.dll` | `0x06a60000` | `0x06ab7000` | 348 KiB | — |
| `movie.dll` | `0x06ac0000` | `0x06ae7000` | 156 KiB | `references/ghidra_export/movie.dll.asm` |
| `nameresources.dll` | `0x06af0000` | `0x06b3b000` | 300 KiB | — |
| `RemoteClient.dll` | `0x06b30000` | `0x06b79000` | 292 KiB | `references/ghidra_export/remoteclient.dll.asm` |
| `offerbriberesources.dll` | `0x06b40000` | `0x06b62000` | 136 KiB | — |
| `readfile.dll` | `0x06b70000` | `0x06b7d000` | 52 KiB | `references/ghidra_export/readfile.dll.asm` |
| `remoteserver.dll` | `0x06bd0000` | `0x06c19000` | 292 KiB | `references/ghidra_export/remoteserver.dll.asm` |
| `rendcomp.dll` | `0x06c20000` | `0x06c3b000` | 108 KiB | `references/ghidra_export/rendcomp.dll.asm` |
| `resources.dll` | `0x06c40000` | `0x06cf7000` | 732 KiB | — |
| `Server.dll` | `0x06ce0000` | `0x06da0000` | 768 KiB | `references/ghidra_export/server.dll.asm` |
| `rp8.dll` | `0x06d00000` | `0x06d7b000` | 492 KiB | `references/ghidra_export/rp8.dll.asm` |
| `rpclocal.dll` | `0x06d80000` | `0x06dc1000` | 260 KiB | `references/ghidra_export/rpclocal.dll.asm` |
| `serverresources.dll` | `0x06e90000` | `0x06eaa000` | 104 KiB | — |
| `shading.dll` | `0x06eb0000` | `0x06edb000` | 172 KiB | `references/ghidra_export/shading.dll.asm` |
| `soundmanager.dll` | `0x06ee0000` | `0x06eef000` | 60 KiB | `references/ghidra_export/soundmanager.dll.asm` |
| `soundstreamer.dll` | `0x06ef0000` | `0x06f05000` | 84 KiB | `references/ghidra_export/soundstreamer.dll.asm` |
| `system.dll` | `0x06f10000` | `0x06f16000` | 24 KiB | `references/ghidra_export/system.dll.asm` |
| `thorn.dll` | `0x06f20000` | `0x06f66000` | 280 KiB | `references/ghidra_export/thorn.dll.asm` |
| `x86math.dll` | `0x06f70000` | `0x06f77000` | 28 KiB | `references/ghidra_export/x86math.dll.asm` |
| `ximage.dll` | `0x06f80000` | `0x06f87000` | 28 KiB | `references/ghidra_export/ximage.dll.asm` |
| `ebueula.dll` | `0x10000000` | `0x10013000` | 76 KiB | — |
| `gundll.dll` | `0x10000000` | `0x1007e000` | 504 KiB | — |
| `zlib.dll` | `0x10000000` | `0x10011000` | 68 KiB | `references/ghidra_export/zlib.dll.asm` |
| `dw15.exe` | `0x30000000` | `0x3002d000` | 180 KiB | — |
| `unicows.dll` | `0x7f2d0000` | `0x7f30c000` | 240 KiB | — |
