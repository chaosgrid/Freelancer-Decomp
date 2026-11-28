# RP9.dll — Direct3D 9 render pipeline (a port of rp8.dll)

## Purpose

`RP9.dll` is a port-only module (retail has none): the Direct3D 9 port of retail's `rp8.dll` and the
only render pipeline in `src/`. It answers the same IIDs as `rp8.dll` (`RenderPipeline8B`,
`VertexBufferManager`, `RPDraw`, `RPIndexBuffer`, `RPVertexBuffer`, `GammaControl`, `RPTexture`,
`AggregateComponent`), reads the same `[RenderPipeline]` section with the same keys and registers as
the `DirectX9` component (`kRp9ComponentName`, priority `0x40000000`). The consumers (exe, Shading,
flmaterials, alchemy, Deformable2, RendComp, ximage) look interfaces up by IID and do not know which
Direct3D version is behind them.

Build: `RP9.vcxproj` is part of the solution and builds `RP9.dll` into `bin\` / `bin_debug\` /
`binasan\`. RP9 offers nothing beyond what `rp8.dll` offers: the client has no Direct3D 9
specific code and draws exactly what it draws through the retail pipeline.

Runtime selection: `bin/DACOM.INI` lists `RP9.dll` in `[Libraries]` and `DirectX9` in `[System]`.
The name `DirectX8` is still declared in `src/include/render/factory_names.h` for the retail
component, but no module in the tree registers it.

## Relation to rp8.dll

- **`rp8.dll` is the reference.** RP9 behaviour = `rp8.dll` behaviour. The functions in
  `src/RP9/RP9.cpp` follow the order of the retail module, each with a `// RP8: <class>::<name>`
  line that names the retail function it mirrors; `Mgsdb.*` is the port of its hardware-quirk
  database code.
- In this page "RP8" means retail's `rp8.dll`.
- Comments with `rp8.dll` addresses are evidence for the retail D3D8 module, not a claim that the
  D3D9 calls are retail.
- Places where D3D9 cannot reproduce `rp8.dll` exactly are marked `// RP9-GAP:` (list below).
- The module has no retail listing of its own; [deviations.md](../deviations.md) does not cover it.

## Build and dependencies

- RP9 is built with the Windows SDK only; no DirectX SDK is needed. `RP9.vcxproj` links
  `d3d9.lib`, `windowscodecs.lib`, `ddraw.lib`, `ole32.lib` and `version.lib`.
- `RP_DIRECT3D9` (defined in `RP9.vcxproj`) selects the D3D9 branch of `render/d3d8_min.h`:
  `<d3d9.h>` instead of `d3d8.h`, `D3DLIGHT8 = D3DLIGHT9`, `D3DMATERIAL8 = D3DMATERIAL9` (identical
  layouts, static_assert). `d3d8types.h` and `d3d9types.h` cannot share one translation unit.
- The D3DX functions that `rp8.dll` links statically are replaced by `src/RP9/Rp9Image.*`:
  `Rp9LoadSurfaceFromMemory`, `Rp9LoadSurfaceFromSurface`, `Rp9GetImageInfoFromMemory`,
  `Rp9LoadSurfaceFromFileInMemory`, `Rp9CreateTextureFromFileInMemory`,
  `Rp9CreateCubeTextureFromFileInMemory`, `Rp9SaveSurfaceToFileA`. They decode DDS, TGA and BMP
  themselves and use Windows Imaging Component for the other formats, so no D3DX runtime DLL is
  needed next to the exe.
- The error text for an HRESULT comes from `Rp9HrToString` (`Rp9Image.cpp`).

## The object and the data it hands out

- The object layout is not retail: there are no `0x230C` static_asserts, RP8's raw offsets became
  named fields (`ScratchIb_` = node +0x14C, `PipelineStates_[14]` = slots +0x354,
  `VbList_`/`IbList_` = +0x22E4/+0x22F0). RP8's "accidental" aliases are kept:
  `GetPipelineState(0xE)` reads `Ability_[0]`, `QueryDeviceAbility(0x14)` the `Cached`
  render state 0.
- Everything goes out in D3D8 form: the 0x520-byte `GetDeviceInfo` record
  (`FRp9Identifier8` + `D3DDISPLAYMODE` + `FRp9Caps8` + 4 dwords, `Rp9D3d8Types.h`), the 10-dword
  mode block, `D3DLIGHT8`/`D3DMATERIAL8`, `_D3DXIMAGE_INFO` (7 dwords, the layout of D3DX8 and D3DX9).
- The render-state (256) and texture-stage (8×29) caches use **D3D8 numbering**; `Get*` answer
  exactly as RP8, the translation happens only when sending to the device.

## D3D8 → D3D9 translation table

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
| D3DX 8.1 `CreateTexture/CubeTexture FromFileInMemory`, `LoadSurfaceFromMemory/FromSurface/FromFileInMemory`, `GetImageInfoFromFileInMemory`, `SaveSurfaceToFileA` | `Rp9CreateTextureFromFileInMemory`, `Rp9CreateCubeTextureFromFileInMemory`, `Rp9LoadSurfaceFromMemory`, `Rp9LoadSurfaceFromSurface`, `Rp9LoadSurfaceFromFileInMemory`, `Rp9GetImageInfoFromMemory`, `Rp9SaveSurfaceToFileA` (`Rp9Image.cpp`), with the same arguments and filters |
| `D3DXGetErrorStringA` | `Rp9HrToString` |
| DirectDraw7 for the video-memory size | unchanged |

## ZBIAS → DEPTHBIAS

D3D8 `ZBIAS` is an integer 0..16 in driver units; D3D9 `DEPTHBIAS` is a float added to the [0,1]
depth. One ZBIAS step is taken as one Z-buffer step:

`DEPTHBIAS = -ZBIAS · 2^-ZBits`, where `ZBits` is the depth of the auto buffer (`DepthFormatZBits`,
dword 5 of the mode block; D16 → 1/65536, D24* → 1/16777216, D32 → 2^-32).

The minus sign: a larger ZBIAS pulls geometry closer, a positive DEPTHBIAS pushes it away. `ZBits`
is set by `create_buffers` before the default states are applied. This is the module's only
numerical approximation.

## Display mode order

D3D8 returns every mode in one list in runtime order; D3D9 enumerates per format. RP9 joins them:
first all `D3DFMT_R5G6B5` modes (D3D9 treats 565 and 555 as one and returns the driver's real
format), then `D3DFMT_X8R8G8B8`. `R8G8B8` is never a display format in D3D9 and `A2R10G10B10` did
not exist in D3D8 — neither is enumerated. Mode indices are RP9's own (`GetDisplayModeEnum` /
`SelectMode` / `create_buffers` agree with each other); they need not match RP8's indices.

## Known differences from RP8 (`RP9-GAP`)

- `ZBIAS → DEPTHBIAS` — an approximation (above).
- `LINEPATTERN`, `ZVISIBLE` — never reach the device.
- The `D3DTEXF_FLATCUBIC` (4) / `GAUSSIANCUBIC` (5) filters are passed as they are; D3D9 has none.
- `SetSoftwareVertexProcessing` on a non-mixed device may return a different HRESULT than D3D8's
  `SetRenderState` (on failure the cache behaves as in RP8).
- Display mode order/indices (above).
- The other `D3DCAPS9` dwords (apart from `RasterCaps`/`Caps2`) go into the D3D8 form with D3D9
  bits; RP8 does not read them, and `flconfigdatabase.txt` has no caps conditions.
- `WHQLLevel` is whatever D3D9 returns without `D3DENUM_WHQL_LEVEL`.
- HRESULT text in the logs comes from `Rp9HrToString` (`Unknown` for unknown codes) instead of D3DX 8.1.
- Texture/cube-map loading: `Rp9Image.cpp` picks the format and mip chain, not D3DX 8.1.
- `SetPipelineState` with an id outside 0..0xE writes nothing (RP8 writes into arbitrary object
  memory).
