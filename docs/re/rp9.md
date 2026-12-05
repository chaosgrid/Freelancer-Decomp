# RP9.dll: Direct3D 9 render pipeline (a port of rp8.dll)

## Purpose

`RP9.dll` exists only in the port. It is the Direct3D 9 port of `rp8.dll` of the original, and it is the only render pipeline in `src/`. It answers the same IIDs as `rp8.dll` (`RenderPipeline8B`, `VertexBufferManager`, `RPDraw`, `RPIndexBuffer`, `RPVertexBuffer`, `GammaControl`, `RPTexture`, `AggregateComponent`). It reads the same `[RenderPipeline]` section with the same keys. It registers as the `DirectX9` component (`kRp9ComponentName`, priority `0x40000000`). The users (exe, Shading, flmaterials, alchemy, Deformable2, RendComp, ximage) look up interfaces by IID and do not know which Direct3D version is behind them.

Build: `RP9.vcxproj` is part of the solution and builds `RP9.dll` into `bin\`, `bin_debug\` and `binasan\`. RP9 offers nothing that `rp8.dll` does not offer. The client has no code specific to Direct3D 9 and draws what it draws through the pipeline of the original.

Runtime selection: `bin/DACOM.INI` lists `RP9.dll` in `[Libraries]` and `DirectX9` in `[System]`. The name `DirectX8` is still declared in `src/include/Render/FactoryNames.h` for the component of the original, but no module in the tree registers it.

## Relation to rp8.dll

- `rp8.dll` is the reference. RP9 behaves like `rp8.dll`. The functions in `src/Engine/RP9/RP9.cpp` and in the files beside it (`StateCache.cpp`: the state caches and the light manager; `Texture.cpp`: the texture slots, texture stages and texture loading; `VertexConvert.cpp`: the vertex conversions; `Buffers.cpp`: the vertex and index buffers) follow the order of the module of the original within each file. Each has a `// RP8: <class>::<name>` line that names the function of the original that it mirrors. `Mgsdb.*` is the port of its database of hardware quirks.
- On this page "RP8" means `rp8.dll` of the original.
- Comments with `rp8.dll` addresses refer to the D3D8 module of the original. They do not claim that the D3D9 calls are the same as in the original.
- Places where D3D9 cannot reproduce `rp8.dll` exactly are marked `// RP9-GAP:` (list below).
- [deviations.md](../deviations.md) lists the safety fixes in this module (`Mgsdb.cpp`, the generic vertex conversions in `VertexConvert.cpp`). Differences that come from D3D9 are the `RP9-GAP` places below.

## Build and dependencies

- RP9 is built with the Windows SDK only. No DirectX SDK is needed. `RP9.vcxproj` links `d3d9.lib`, `windowscodecs.lib`, `ddraw.lib`, `ole32.lib` and `version.lib`.
- `RP_DIRECT3D9` (defined in `RP9.vcxproj`) selects the D3D9 branch of `SDK/D3D8Min.h`: `<d3d9.h>` instead of `d3d8.h`, `D3DLIGHT8 = D3DLIGHT9`, `D3DMATERIAL8 = D3DMATERIAL9` (identical layouts, checked by static_assert). `d3d8types.h` and `d3d9types.h` cannot be in one translation unit.
- `src/Engine/RP9/Image.*` replaces the D3DX functions that `rp8.dll` links statically: `Rp9LoadSurfaceFromMemory`, `Rp9LoadSurfaceFromSurface`, `Rp9GetImageInfoFromMemory`, `Rp9LoadSurfaceFromFileInMemory`, `Rp9CreateTextureFromFileInMemory`, `Rp9CreateCubeTextureFromFileInMemory` and `Rp9SaveSurfaceToFileA`. They decode DDS, TGA and BMP themselves and use Windows Imaging Component for the other formats. No D3DX runtime DLL is needed next to the exe.
- The error text for an HRESULT comes from `Rp9HrToString` (`Image.cpp`).

## The object and the data it hands out

- The object layout differs from the original. There are no `0x230C` static_asserts. The raw offsets of RP8 became named fields (`ScratchIb_` is node +0x14C, `PipelineStates_[14]` is slots +0x354, `VbList_` and `IbList_` are +0x22E4 and +0x22F0). Some aliases of RP8 that look like mistakes are kept: `GetPipelineState(0xE)` reads `Ability_[0]`, and `QueryDeviceAbility(0x14)` reads the `Cached` render state 0.
- Everything goes out in the D3D8 form: the 0x520-byte `GetDeviceInfo` record (`FRp9Identifier8`, `D3DDISPLAYMODE`, `FRp9Caps8` and 4 dwords, `Rp9D3d8Types.h`), the 10-dword mode block, `D3DLIGHT8` and `D3DMATERIAL8`, and `_D3DXIMAGE_INFO` (7 dwords, the layout of D3DX8 and D3DX9).
- The caches of the render states (256) and the texture stages (8×29) use D3D8 numbering. `Get*` answers exactly as RP8. The translation happens only when sending to the device.

## D3D8 to D3D9 translation table

| RP8 (D3D8) | RP9 (D3D9) |
|---|---|
| `Direct3DCreate8(0x78)` | `Direct3DCreate9(D3D_SDK_VERSION)` |
| `GetAdapterIdentifier(i, 2 = NO_WHQL)` | `GetAdapterIdentifier(i, 0)` → `FRp9Identifier8` (without `DeviceName`) |
| `GetDeviceCaps` (D3DCAPS8) | `D3DCAPS9` → `FRp9Caps8`: the prefix is copied, `RasterCaps`: `ZBIAS` ← `DEPTHBIAS`, `ANTIALIASEDGES` ← `D3DLINECAPS_ANTIALIAS`, D3D9 bits cleared; `Caps2`: `CANRENDERWINDOWED` set, D3D9 bits cleared |
| `GetAdapterModeCount/EnumAdapterModes(i, n)` | walks formats `R5G6B5`, then `X8R8G8B8` as one index list |
| `D3DSWAPEFFECT_COPY_VSYNC` (4) | `COPY` + `PresentationInterval`: `ONE` windowed, RP8's interval full-screen |
| windowed, `COPY` | `COPY` + `INTERVAL_IMMEDIATE` (windowed D3D8 does not wait for VBlank) |
| `FullScreen_PresentationInterval` | `PresentationInterval` (same bits); `MultiSampleQuality = 0` |
| `CreateDevice` flags | the same `D3DCREATE_*` bits; without `FPU_PRESERVE` D3D9 also drops x87 to 24 bits |
| `SetVertexShader(FVF)` | `SetFVF(FVF)` (shaders are never set) |
| `SetStreamSource(0, vb, stride)` | `SetStreamSource(0, vb, 0, stride)` |
| `SetIndices(ib, Base)` | `SetIndices(ib)`; `Base` is remembered (`DeviceBaseVertex_`, 0 after create/reset) and goes into every `DrawIndexedPrimitive` |
| `Lock(..., BYTE**, ...)` | `Lock(..., void**, ...)` |
| `Create{Vertex,Index}Buffer`, `CreateTexture` | + `HANDLE* = nullptr` |
| `D3DTSS_ADDRESSU/V/W, BORDERCOLOR, MAG/MIN/MIPFILTER, MIPMAPLODBIAS, MAXMIPLEVEL, MAXANISOTROPY` (13–21, 25) | `Set/GetSamplerState(stage, D3DSAMP_*)`, same values |
| `D3DRS_SOFTWAREVERTEXPROCESSING` (153) | `SetSoftwareVertexProcessing(v != 0)` |
| `D3DRS_ZBIAS` (47) | `D3DRS_DEPTHBIAS` (float), formula below |
| `D3DRS_EDGEANTIALIAS` (40) | `D3DRS_ANTIALIASEDLINEENABLE` |
| `D3DRS_PATCHSEGMENTS` (164) | `SetNPatchMode(float)` |
| `D3DRS_LINEPATTERN` (10), `D3DRS_ZVISIBLE` (30) | cache only, never sent to the device (treated as set) |
| other `D3DRS_*` | same numbers and values (`D3DORDER_*` = `D3DDEGREE_*`) |
| `GetBackBuffer(0, type, &s)` | `GetBackBuffer(0, 0, type, &s)` |
| `CreateImageSurface` | `CreateOffscreenPlainSurface(..., D3DPOOL_SYSTEMMEM, ...)` |
| `CopyRects(back → copy)` | no rect: `GetRenderTargetData`; with a window rect: `Rp9LoadSurfaceFromSurface(..., FILTER_NONE)` (the back buffer is lockable — lock_buffer requires it) |
| `GetFrontBuffer(s)` | `GetFrontBufferData(0, s)` |
| `Set/GetGammaRamp(...)` | `(0, ...)` — swap chain 0 |
| D3DX 8.1 `CreateTexture/CubeTexture FromFileInMemory`, `LoadSurfaceFromMemory/FromSurface/FromFileInMemory`, `GetImageInfoFromFileInMemory`, `SaveSurfaceToFileA` | `Rp9CreateTextureFromFileInMemory`, `Rp9CreateCubeTextureFromFileInMemory`, `Rp9LoadSurfaceFromMemory`, `Rp9LoadSurfaceFromSurface`, `Rp9LoadSurfaceFromFileInMemory`, `Rp9GetImageInfoFromMemory`, `Rp9SaveSurfaceToFileA` (`Image.cpp`), with the same arguments and filters |
| `D3DXGetErrorStringA` | `Rp9HrToString` |
| DirectDraw7 for the video-memory size | unchanged |

## ZBIAS to DEPTHBIAS

D3D8 `ZBIAS` is an integer from 0 to 16 in driver units. D3D9 `DEPTHBIAS` is a float that is added to the depth in [0,1]. One ZBIAS step is taken as one step of the Z-buffer:

`DEPTHBIAS = -ZBIAS · 2^-ZBits`

`ZBits` is the depth of the automatic buffer (`DepthFormatZBits`, dword 5 of the mode block): D16 gives 1/65536, D24* gives 1/16777216, and D32 gives 2^-32.

The minus sign is there because a larger ZBIAS pulls geometry closer, while a positive DEPTHBIAS pushes it away. `create_buffers` sets `ZBits` before the default states are applied. This is the only numerical approximation in the module.

## Display mode order

D3D8 returns every mode in one list, in runtime order. D3D9 enumerates per format. RP9 joins them: first all `D3DFMT_R5G6B5` modes (D3D9 treats 565 and 555 as one and returns the real format of the driver), then `D3DFMT_X8R8G8B8`. `R8G8B8` is never a display format in D3D9, and `A2R10G10B10` did not exist in D3D8. Neither is enumerated. The mode indices belong to RP9 (`GetDisplayModeEnum`, `SelectMode` and `create_buffers` agree with each other). They do not have to match the indices of RP8.

## Differences from RP8 (`RP9-GAP`)

- `ZBIAS` to `DEPTHBIAS` is an approximation (see above).
- `LINEPATTERN` and `ZVISIBLE` never reach the device.
- The filters `D3DTEXF_FLATCUBIC` (4) and `GAUSSIANCUBIC` (5) are passed as they are. D3D9 has no such filters.
- `SetSoftwareVertexProcessing` on a device that is not mixed may return a different HRESULT than the `SetRenderState` of D3D8. On failure the cache behaves as in RP8.
- Display mode order and indices (see above).
- The other `D3DCAPS9` dwords (apart from `RasterCaps` and `Caps2`) go into the D3D8 form with their D3D9 bits. RP8 does not read them, and `flconfigdatabase.txt` has no conditions on caps.
- `WHQLLevel` is whatever D3D9 returns without `D3DENUM_WHQL_LEVEL`.
- The HRESULT text in the logs comes from `Rp9HrToString` (`Unknown` for unknown codes) instead of D3DX 8.1.
- Texture and cube-map loading: `Image.cpp` picks the format and the mip chain, and D3DX 8.1 does not.
- `SetPipelineState` with an id outside 0..0xE writes nothing. RP8 writes into arbitrary object memory.
