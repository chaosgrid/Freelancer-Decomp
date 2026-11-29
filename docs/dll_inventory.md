# Freelancer DLL inventory

This page lists the modules of the client and server: what each original DLL does, where its port lives, and whether it is ported at all. Use it to find the `src/` directory for a module and to see which original DLLs have no port.

Details of a module are in `docs/re/<module>.md`, where such a page exists. Facts about single functions are in the comments at the functions in `src/<module>/`. Progress figures are not kept here. Calls through the vtable of another module are described in [cross_dll_protocol.md](cross_dll_protocol.md).

Status: **port** means `src/<module>/` exists and builds into `bin\`. **none** means there is no port. How complete a port is, is not recorded here. See the source comments and [deviations.md](deviations.md).

The original DLLs are never loaded. `bin/DACOM.INI` sets `DllPath = .\`, and every `[Libraries]` entry points into `bin\`. The original game lists its libraries in `[Libraries]` of its own `DACOM.INI`. The file `FL_DevOnlyLibs.ini` of the original is not in the repository.

## Engine (the DACOM chain, order as in `[Libraries]`)

| DLL | Role | Sources | Status |
|-----|------|-----------|--------|
| `dacom.dll` | core: `COManager`, the built-in INI parser (`IProfileParser`), CRC registry, `FDUMP`, `LogStream` | `src/dacom` | port |
| `DALib.dll` | `DALib::Startup/Shutdown`, brings up the rest of the engine; in retail pulls in zlib by ordinal | `src/DALib` | port |
| `ReadFile.dll` | `FileSystem` (DOS/UTF/MEM), `SearchPath` | `src/ReadFile` | port |
| `x86math.dll` | `3DMathEngine` | `src/x86math` | port |
| `EngBase.dll` | `Animation`, `Hardpoint`, `Engine`, `ChannelArchetype` | `src/EngBase` | port |
| `system.dll` | `SystemContainer`, loading of `[System]` components | `src/system` | port |
| `rp8.dll` (port: `RP9.dll`) | render pipeline; the port is a Direct3D 9 pipeline (`DirectX9`), see [rp9.md](re/rp9.md) | `src/RP9` | port |
| `SoundManager.dll` / `SoundStreamer.dll` | SFX (DirectSound/EAX) and streaming audio (ACM); create DirectSound via `CoCreateInstance` | `src/SoundManager`, `src/SoundStreamer` | port |
| `Deformable2.dll` | deformable meshes, skinning, IK | `src/Deformable2` | port |
| `Thorn.dll` | THORN: `.thn` scene scripts, embedded Lua 3.2, curves | `src/Thorn` | port |
| `Shading.dll` | textures, materials, batcher | `src/Shading` | port |
| `RendComp.dll` | `VMesh`, `TriMesh`, `SphereMesh`, `RenderManager` | `src/RendComp` | port |
| `alchemy.dll` | particles / FX | `src/alchemy` | port |
| `ximage.dll` | `BigImage` (large intro/RichDisplay rasters) | `src/ximage` | port |
| `flmaterials.dll` | FL game materials, `FLAppearance` | `src/flmaterials` | port |
| `zlib.dll` | C API (not DACOM, not in `[Libraries]`); retail `DALib` imports it by ordinal | `src/zlib` | port |
| `Common.dll` | shared runtime: `Csys`, INI, networking, hardpoint, physical objects. About 3.9k exports, C++ classes, not factories. `freelancer.exe` links against the port's `Common.lib` | `src/Common` (+ `src/IVP`, `src/qhull`) | port |
| `luaprofile.dll` | Lua 3.2 VM, the DACOM component `"ILua"`; not loaded in retail, not in `[Libraries]`. `IProfileParser` is answered by the built-in dacom parser | `src/luaprofile` | port |
| `movie.dll` | intro video (`MediaPlayer::*`, WM ASF Reader graph) | `src/movie` | port |
| `imeui.dll` | IME UI (CJK) | `src/imeui` | port |

`IVP` (physics) and `qhull` are part of the `Common` build. The interfaces shared between modules are in `src/include/`.

## Client, game world, server

| DLL | Role | Sources | Status |
|-----|------|-----------|--------|
| `freelancer.exe` | entry point, menu, space, UI | `src/freelancer` | port |
| `Content.dll` | missions, AI, populators; loaded from `[Initial SP DLLs]` after engine initialisation; lives in `DLLS/BIN/` in the original game's installation; in this project it is built into `bin\` and loaded from there (the `path` key of `[Initial SP DLLs]` and `[Initial MP DLLs]` in `bin\freelancer.ini` is `.`) | `src/Content` | port |
| `rpclocal.dll` | local SP server, a thin wrapper over `Server.dll` (`IServer`) | `src/rpclocal` | port |
| `Server.dll` | server side of the world (SP and dedicated) | `src/Server` | port |
| `FLServer.exe` | dedicated server | `src/FLServer` | port |
| `remoteserver.dll` / `RemoteClient.dll` | MP transport (client and server sides of one `Network\` code base) | `src/RemoteServer`, `src/RemoteClient`, `src/RemoteCommon` | port |

## Resource DLLs

`resources`, `InfoCards`, `MiscText`, `MiscTextInfo2`, `NameResources`, `EquipResources`, `OfferBribeResources`, `serverresources` are purely resource DLLs (`/NOENTRY`: STRINGTABLE, RT_HTML, menus), rebuilt by `rc.exe` from `src/Resources/` into `bin\`; status **port**. More in [resources.md](re/resources.md).

## Without a port

| DLL | Role | Comment |
|-----|------|-------------|
| `jflp.dll`, `HudShift.dll` | mods: patch code at fixed addresses | must **not** be added to `bin/DACOM.INI`: the game crashes; status: none |
| `gundll.dll` | GUN list server (COM) | none |
| `ebueula.dll` | EULA dialog | none; a third-party retail binary, called from `freelancer.exe` as is |
| `unicows.dll` | Layer for Unicode (Win9x) | none, not needed on Win10+ |
| `debuglib.dll` | developer library: a TCP channel for debug messages (`DebugServer`, `DebugClient`) and a small HTTP server (`HTTPServer`); named in the server's `dacomsrv.ini`, its components are created by no module of the original | none |

## Client startup order

The client starts in this order:

1. `freelancer.exe` `WinMain` calls `DALib::Startup`, which reads `DACOM.INI` and loads `[Libraries]`.
2. It opens the `FileSystem` and checks that the components are present (`IHardpoint`, `IRenderer`, `ITextureLibrary`, `IMaterialLibrary`, `IAlchemy`, `IMaterialBatcher`).
3. The render pipeline (RP9) is initialised.
4. The resource DLLs named in `freelancer.ini` are loaded.
5. The Content modules are loaded.
6. The client connects through `rpclocal`.

See [substitutions.md](substitutions.md) for what counts as `freelancer.exe` doing a module's work itself.

## Address ranges of the retail modules

These are the load ranges of the original program files, taken from their PE headers. When you meet an address in the comments, find the row whose range contains it to see which module it belongs to.

| Module | ImageBase | End | Size |
|--------|-----------|-----|------|
| `FLServer.exe` | `0x00400000` | `0x00432000` | 200 KiB |
| `Freelancer_Original.EXE` | `0x00400000` | `0x0068d000` | 2612 KiB |
| `freelancer.exe` | `0x00400000` | `0x00686000` | 2584 KiB |
| `implib.exe` | `0x00400000` | `0x00445000` | 276 KiB |
| `alchemy.dll` | `0x06200000` | `0x06260000` | 384 KiB |
| `Common.dll` | `0x06260000` | `0x065a4000` | 3344 KiB |
| `dacom.dll` | `0x065b0000` | `0x065bb000` | 44 KiB |
| `DALib.dll` | `0x065c0000` | `0x065cd000` | 52 KiB |
| `debuglib.dll` | `0x065d0000` | `0x065eb000` | 108 KiB |
| `deformable2.dll` | `0x065f0000` | `0x06606000` | 88 KiB |
| `engbase.dll` | `0x06610000` | `0x0662e000` | 120 KiB |
| `equipresources.dll` | `0x06630000` | `0x066f0000` | 768 KiB |
| `flmaterials.dll` | `0x066f0000` | `0x0670a000` | 104 KiB |
| `imeui.dll` | `0x06710000` | `0x06720000` | 64 KiB |
| `infocards.dll` | `0x06720000` | `0x067ff000` | 892 KiB |
| `luaprofile.dll` | `0x06800000` | `0x06811000` | 68 KiB |
| `misctext.dll` | `0x06820000` | `0x06a57000` | 2268 KiB |
| `misctextinfo2.dll` | `0x06a60000` | `0x06ab7000` | 348 KiB |
| `movie.dll` | `0x06ac0000` | `0x06ae7000` | 156 KiB |
| `nameresources.dll` | `0x06af0000` | `0x06b3b000` | 300 KiB |
| `RemoteClient.dll` | `0x06b30000` | `0x06b79000` | 292 KiB |
| `offerbriberesources.dll` | `0x06b40000` | `0x06b62000` | 136 KiB |
| `readfile.dll` | `0x06b70000` | `0x06b7d000` | 52 KiB |
| `remoteserver.dll` | `0x06bd0000` | `0x06c19000` | 292 KiB |
| `rendcomp.dll` | `0x06c20000` | `0x06c3b000` | 108 KiB |
| `resources.dll` | `0x06c40000` | `0x06cf7000` | 732 KiB |
| `Server.dll` | `0x06ce0000` | `0x06da0000` | 768 KiB |
| `rp8.dll` | `0x06d00000` | `0x06d7b000` | 492 KiB |
| `rpclocal.dll` | `0x06d80000` | `0x06dc1000` | 260 KiB |
| `serverresources.dll` | `0x06e90000` | `0x06eaa000` | 104 KiB |
| `shading.dll` | `0x06eb0000` | `0x06edb000` | 172 KiB |
| `soundmanager.dll` | `0x06ee0000` | `0x06eef000` | 60 KiB |
| `soundstreamer.dll` | `0x06ef0000` | `0x06f05000` | 84 KiB |
| `system.dll` | `0x06f10000` | `0x06f16000` | 24 KiB |
| `thorn.dll` | `0x06f20000` | `0x06f66000` | 280 KiB |
| `x86math.dll` | `0x06f70000` | `0x06f77000` | 28 KiB |
| `ximage.dll` | `0x06f80000` | `0x06f87000` | 28 KiB |
| `ebueula.dll` | `0x10000000` | `0x10013000` | 76 KiB |
| `gundll.dll` | `0x10000000` | `0x1007e000` | 504 KiB |
| `zlib.dll` | `0x10000000` | `0x10011000` | 68 KiB |
| `dw15.exe` | `0x30000000` | `0x3002d000` | 180 KiB |
| `unicows.dll` | `0x7f2d0000` | `0x7f30c000` | 240 KiB |
