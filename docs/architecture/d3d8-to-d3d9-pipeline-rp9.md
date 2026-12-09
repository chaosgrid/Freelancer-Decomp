---
title: The Direct3D 8 to Direct3D 9 translation layer (RP9.dll)
summary: How RP9.dll implements Freelancer's Direct3D 8-shaped IRenderPipeline contract on top of Direct3D 9 and Windows Imaging Component without the DirectX 8 SDK.
audience:
  - contributors
  - modders
symbols:
  - CDirectX9
  - IRenderPipeline
  - IRPTexture
  - IRPIndexBuffer
  - IRPVertexBuffer
  - IVertexBufferManager
  - Rp9RenderStateCache
  - MgsdbDatabase
depends_on: []
pipeline_test: false
---

## Purpose

`RP9.dll` implements the render pipeline behind `IRenderPipeline` and its sibling interfaces on top of Direct3D 9 and Windows Imaging Component (`WIC`), built exclusively against the Windows SDK with `RP_DIRECT3D9` defined (`d3d9.lib`, `windowscodecs.lib`, `ddraw.lib`, `ole32.lib`, `version.lib`). At DLL load, `DllMain` registers [[CRp9Factory]] under the component name `"DirectX9"` at DACOM priority `0x40000000`.

[[CDirectX9]] exposes eight DACOM interfaces through [[CDirectX9::QueryLocal]]:

- [[IRenderPipeline]] (`1.11_IRenderPipeline8B`): adapter enumeration, device lifecycle, transforms, lighting, render states, texture stages, and draw calls.
- [[IVertexBufferManager]]: pooled dynamic vertex buffer allocation and FVF stream conversion.
- [[IRPDraw]]: indexed primitive submission against the active stream cache.
- [[IRPIndexBuffer]] and [[IRPVertexBuffer]]: retained GPU vertex and index buffer slots plus shared pool/scratch handles.
- [[IGammaControl]]: hardware gamma ramp enablement and channel curve computation.
- [[IRPTexture]]: texture and cubemap loading from `IFileSystem`, subsurface uploads, image header inspection, and front-buffer screenshots.
- `IAggregateComponent`: initialization hook invoked by DACOM's system container.

Both `bin/DACOM.INI` (loaded by `freelancer.exe`) and `bin/dacomsrv.ini` (loaded by `FLServer.exe`) list `RP9.dll` in `[Libraries]` and `DirectX9` in `[System]`. During [[DALib::Startup]], `SystemContainer` instantiates [[CDirectX9]], invokes [[CDirectX9::Initialize]], and stores interface pointers in [[DALib::g_Pipeline]], `DALib::g_RPDraw`, `DALib::g_RPIndexBuffer`, `DALib::g_RPVertexBuffer`, and `DALib::g_VertexBuffer`. In `freelancer.exe`, [[StartupRenderPipeline]] calls [[CDirectX9::Startup]] and [[RenderMgrCreateBuffers]] calls [[CDirectX9::CreateBuffers]] to create the `IDirect3DDevice9` and present frames. In `FLServer.exe`, `RP9.dll` satisfies `1.11_IRenderPipeline8B` queries from `Shading.dll` and `RendComp.dll` during `DALib::Startup`; `FLServer.exe` never calls `Startup` or `CreateBuffers` and creates no Direct3D device.

Every caller (`freelancer.exe`, `Shading.dll`, `flmaterials.dll`, `alchemy.dll`, `Deformable2.dll`, `RendComp.dll`, `ximage.dll`) compiles against [[src/include/SDK/D3D8Min.h]] and [[src/include/Render/IRenderPipeline.h]] using Direct3D 8 render-state numbers, texture-stage constants, [[D3DLIGHT8]], [[D3DMATERIAL8]], [[_D3DXIMAGE_INFO]], and [[RenderMode]]. `RP9.dll` keeps its state caches and exported adapter/capability records in Direct3D 8 shape (`Rp9Identifier8`, `Rp9Caps8`) and translates states, samplers, streams, surfaces, and image codecs to Direct3D 9 inside the module.

:::media media/d3d8-to-d3d9-pipeline-rp9/space-ship-solid.png
caption: In-flight New York (Li01) scene rendered by freelancer.exe through CDirectX9 and captured via IRenderPipeline::LockBuffer. World geometry (Starflier fighter, trade-lane rings, Planet Manhattan, starfield) and HUD panels both submit draws through IRenderPipeline.
alt: Solid-shaded Freelancer space scene above Planet Manhattan showing a Starflier ship, twin trade-lane rings, nebula background, and translucent HUD panels
symbols: [CDirectX9, IRenderPipeline, CDirectX9::LockBuffer, CDirectX9::SwapBuffers]
recipe: tools/harnesses/fl_probe/scenarios/space_save_pilot.ini
:::

## How it works

### Startup, adapter probing, and buffer creation

[[CDirectX9::Initialize]] acquires `IProfileParser` and populates four property maps with default values (`m_PropertyMap`, `m_AbilityMap`, `m_RenderStateMap`, and eight `m_StageStateMaps`). When `CDirectX9::Startup` runs, it initializes `IDirect3D9` via `Direct3DCreate9(D3D_SDK_VERSION)`, reads `[RenderPipeline]` keys from `DACOM.INI` (including `DeviceId`, `DeviceType`, `MGSDB`, `D3DCREATE_*` vertex-processing/FPU flags, `SWAP_FLAG_*`, pipeline-state overrides, ability keys, and initial render states), enumerates display adapters and modes into `m_Adapters` (`EnumAdapters`), queries local video memory via DirectDraw 7 ([[CDirectX9::QueryVidMem]]), and runs [[CDirectX9::ApplyDeviceCaps]] against the adapter's translated [[Rp9Caps8]].

When [[CDirectX9::CreateBuffers]] runs, it tears down existing `D3DPOOL_DEFAULT` resources via [[CDirectX9::DestroyGPUResources]], selects the back-buffer format and depth/stencil format (`PickDepthFormat`), translates the requested [[RenderMode]] swap effect and presentation interval to Direct3D 9 `D3DPRESENT_PARAMETERS`, and creates or resets `IDirect3DDevice9`. If `CreateDevice` fails with hardware or mixed vertex processing enabled, `CreateBuffers` retries with `D3DCREATE_SOFTWARE_VERTEXPROCESSING`. After device creation, `CreateBuffers` refreshes [[CDirectX9::ApplyDeviceCaps]], allocates the `0x4000`-index `D3DPOOL_DEFAULT` scratch index buffer (`m_ScratchIB`), stores the depth buffer's bit width inside [[Rp9RenderStateCache]] (`SetDepthBiasZBits`), and calls [[CDirectX9::ApplyPostDeviceHelpers]]. `ApplyPostDeviceHelpers` applies default render states ([[CDirectX9::ApplyDefaultRenderStates]]), applies stage defaults ([[CDirectX9::ApplyDefaultTextureStages]]), resets identity transforms with handedness flips, builds the pixel-format fallback catalog ([[CDirectX9::PopulateFormatCatalog]]), sets the initial viewport, and resets [[Rp9LightManager]] and [[Rp9StreamCache]].

### Deferred state batching, transforms, and draw flushing

During a frame bracketed by [[CDirectX9::BeginScene]] and [[CDirectX9::EndScene]], state mutations remain buffered in `CDirectX9` caches until draw submission:

1. **Render states**: [[CDirectX9::SetRenderState]] calls [[Rp9RenderStateCache::MarkDirty]], queueing changed D3D8-numbered state IDs into `m_DirtyStates` for the current generation while recording the requested value in `Pending`. [[CDirectX9::GetRenderState]] returns `Pending` immediately without querying the device.
2. **Texture stages and samplers**: [[CDirectX9::SetTextureStageState]] and [[CDirectX9::SetTextureStageTexture]] check [[Rp9DeviceStateCaches]] to skip redundant device writes. When a D3D8 `D3DTSS_*` constant represents a sampler property (`13`–`21`, `25`), [[Rp9SamplerStateFromTss]] maps it to `D3DSAMPLERSTATETYPE` and [[Rp9SetStageState]] dispatches to `SetSamplerState`.
3. **Transforms**: [[CDirectX9::SetWorld]], [[CDirectX9::SetView]], [[CDirectX9::SetModelview]], [[CDirectX9::SetLookat]], [[CDirectX9::SetProjection]], [[CDirectX9::SetOrtho]], and [[CDirectX9::SetPerspective]] store matrices into [[Rp9TransformCache]] and clear `m_Committed`. View and modelview setters apply a `-Z` handedness reflection (`MulZFlip12`) controlled by `PIPELINE_STATE_VIEWSPACE_LIGHTS`.
4. **Lights**: [[CDirectX9::AddLight]], [[CDirectX9::SetLightEnable]], and [[CDirectX9::UpdateLight]] record light handles and dirty state in [[Rp9LightManager]], which assigns pooled D3D light indices on demand.
5. **Streams and buffers**: [[CDirectX9::SelectVB]] and [[CDirectX9::SelectIB]] mark [[Rp9StreamCache]] dirty without calling the device. Static and dynamic buffers are allocated via [[CDirectX9::CreateVB]] / [[CDirectX9::CreateIB]], locked via [[CDirectX9::LockVB]] / [[CDirectX9::LockIB]], or populated via [[CDirectX9::CopyVertices]] / [[CDirectX9::CopyIndices]]. Passing `SHARED_VB` (`-1`) targets the FVF-keyed dynamic ring pool `m_VBPool` (also exposed through [[CDirectX9::LockVertexMemory]]), and passing `SCRATCH_IB` (`-1`) targets `m_ScratchIB`.

Every draw entry point ([[CDirectX9::DrawPrimitive]], [[CDirectX9::DrawIndexedPrimitiveUp]], [[CDirectX9::DrawPrimitiveVB]], [[CDirectX9::DrawIndexedPrimitiveVB]], and [[CDirectX9::DrawIndexedPrimitive]]) calls [[CDirectX9::FlushDrawState]] before submitting geometry to `IDirect3DDevice9`. `FlushDrawState` runs [[Rp9RenderStateCache::Flush]] (translating D3D8 state IDs via [[Rp9SendRenderState]]), commits dirty index and vertex streams (recording `m_DeviceBaseVertex` for `DrawIndexedPrimitive`), commits pending `Projection`, `View`, and `World` transforms via [[Rp9TransformCache::Commit]], and flushes [[Rp9LightManager::Flush]].

:::media media/d3d8-to-d3d9-pipeline-rp9/space-ship-wireframe.png
caption: Same New York scene after calling IRenderPipeline::SetRenderState with D3DRS_FILLMODE set to D3DFILL_WIREFRAME. Rp9RenderStateCache queues the state until FlushDrawState before draw calls, exposing triangle meshes for the skybox, Planet Manhattan, trade-lane rings, Starflier, HUD panels, and character portrait.
alt: Wireframe capture of the Freelancer space scene showing triangulated meshes for the skybox, planet, ship, trade-lane rings, and HUD borders
symbols: [CDirectX9::SetRenderState, Rp9RenderStateCache::MarkDirty, CDirectX9::FlushDrawState, CDirectX9::LockBuffer]
recipe: tools/harnesses/fl_probe/scenarios/space_save_pilot.ini
:::

### Presentation and backbuffer readback

[[CDirectX9::SwapBuffers]] calls `IDirect3DDevice9::Present` (using `m_WindowOverride` rectangles when [[CDirectX9::SetWindow]] set a target override). When `Present` returns `D3DERR_DEVICELOST` and `SWAP_FLAG_HANDLE_SWAP_LOSS` is set, `SwapBuffers` calls `TestCooperativeLevel`; when `TestCooperativeLevel` also returns `D3DERR_DEVICELOST`, it invokes [[CDirectX9::CreateBuffers]] with the cached `m_Mode`.

For CPU backbuffer inspection, [[CDirectX9::LockBuffer]] requires `SWAP_FLAG_LOCKABLE_BACKBUFFER` (`LOCKABLE_BACKBUFFER = true`). When unset, `LockBuffer` logs a warning and returns `GR_GENERIC`. When set, it creates a `D3DPOOL_SYSTEMMEM` offscreen plain surface, copies swap chain `0`'s back buffer via `GetRenderTargetData` (full frame) or [[Rp9LoadSurfaceFromSurface]] (window-override sub-rectangle), and locks the system-memory surface with `D3DLOCK_READONLY` until [[CDirectX9::UnlockBuffer]] releases it.

:::media media/d3d8-to-d3d9-pipeline-rp9/space-flight-wireframe.mp4
caption: Live 960x540 30 fps capture during a banked maneuver and plasma fire in New York space. Calling IRenderPipeline::SetRenderState toggles D3DRS_FILLMODE between D3DFILL_SOLID and D3DFILL_WIREFRAME across active frames while CDirectX9::LockBuffer reads back each pre-present backbuffer frame ahead of CDirectX9::SwapBuffers.
alt: Video recording of a Starflier banking above Planet Manhattan while firing twin plasma bolts as fill mode toggles from solid shading to wireframe and back to solid shading
symbols: [CDirectX9::SetRenderState, Rp9RenderStateCache, CDirectX9::LockBuffer, CDirectX9::SwapBuffers]
recipe: tools/harnesses/fl_probe/scenarios/space_flight_video.ini
:::

```mermaid
flowchart TD
  Startup["CDirectX9::Startup"] --> Caps["CDirectX9::ApplyDeviceCaps"]
  Caps --> Mgsdb["MgsdbDatabase::Load"]
  Startup --> CreateBuf["CDirectX9::CreateBuffers"]
  CreateBuf --> Begin["CDirectX9::BeginScene"]
  Begin --> SetRS["CDirectX9::SetRenderState"]
  SetRS --> Mark["Rp9RenderStateCache::MarkDirty"]
  Begin --> SetTSS["CDirectX9::SetTextureStageState"]
  SetTSS --> StageTx["Rp9SetStageState"]
  Begin --> SelIB["CDirectX9::SelectIB"]
  Begin --> Draw["CDirectX9::DrawIndexedPrimitive"]
  Draw --> Flush["CDirectX9::FlushDrawState"]
  Flush --> CacheFlush["Rp9RenderStateCache::Flush"]
  CacheFlush --> SendRS["Rp9SendRenderState"]
  Flush --> Lights["Rp9LightManager::Flush"]
  Draw --> EndSc["CDirectX9::EndScene"]
  EndSc --> LockBuf["CDirectX9::LockBuffer"]
  EndSc --> Swap["CDirectX9::SwapBuffers"]
  %% anchor Startup -> CDirectX9::Startup
  %% anchor Caps -> CDirectX9::ApplyDeviceCaps
  %% anchor Mgsdb -> MgsdbDatabase::Load
  %% anchor CreateBuf -> CDirectX9::CreateBuffers
  %% anchor Begin -> CDirectX9::BeginScene
  %% anchor SetRS -> CDirectX9::SetRenderState
  %% anchor Mark -> Rp9RenderStateCache::MarkDirty
  %% anchor SetTSS -> CDirectX9::SetTextureStageState
  %% anchor StageTx -> Rp9SetStageState
  %% anchor SelIB -> CDirectX9::SelectIB
  %% anchor Draw -> CDirectX9::DrawIndexedPrimitive
  %% anchor Flush -> CDirectX9::FlushDrawState
  %% anchor CacheFlush -> Rp9RenderStateCache::Flush
  %% anchor SendRS -> Rp9SendRenderState
  %% anchor Lights -> Rp9LightManager::Flush
  %% anchor EndSc -> CDirectX9::EndScene
  %% anchor LockBuf -> CDirectX9::LockBuffer
  %% anchor Swap -> CDirectX9::SwapBuffers
```

## Where it lives

- [[src/include/Render/IRenderPipeline.h]] and [[src/include/SDK/D3D8Min.h]]: public Direct3D 8-shaped interfaces ([[IRenderPipeline]], [[IVertexBufferManager]], [[IRPDraw]], [[IRPIndexBuffer]], [[IRPVertexBuffer]], [[IGammaControl]], [[IRPTexture]]), `D3D8` render-state/texture-stage constants (`D3DRS_ZBIAS`, `D3DTSS_*`), and identical-layout structures ([[D3DLIGHT8]], [[D3DMATERIAL8]], [[_D3DXIMAGE_INFO]]).
- [[src/include/Render/RenderMode.h]] and [[src/include/Render/Slots.h]]: [[RenderMode]] mode-negotiation record plus [[Render::PipelineState]] and [[Render::DeviceAbility]] enums.
- [[src/Engine/RP9/RP9Internal.h]] and [[src/Engine/RP9/Rp9D3d8Types.h]]: [[CDirectX9]], [[CRp9Factory]], [[Rp9RenderStateCache]], [[Rp9DeviceStateCaches]], [[Rp9StreamCache]], [[Rp9LightManager]], [[Rp9TransformCache]], and layout-pinned D3D8 adapter/capability records ([[Rp9Identifier8]], [[Rp9Caps8]]).
- [[src/Engine/RP9/RP9.cpp]]: component factory registration, adapter enumeration, device creation/reset, `ApplyDeviceCaps`, `ApplyMgsdbFlags`, `PopulateFormatCatalog`, transforms, lights, draw submission (`FlushDrawState`), `LockBuffer`, and gamma ramps (`SetGammaFunction`).
- [[src/Engine/RP9/StateCache.cpp]]: [[Rp9RenderStateCache]], [[Rp9SendRenderState]], [[Rp9LightManager]], [[Rp9TransformCache]], [[Rp9StreamCache]], and [[Rp9DeviceStateCaches::ReadTextureStageState]].
- [[src/Engine/RP9/Texture.cpp]]: texture/cubemap slot handles, `SetTextureStageState`, `SetTextureStageTexture`, `PrintScreen`, and `IFileSystem` mapping wrappers for `LoadTexture`, `LoadSurfaceData`, and `LoadCubemap`.
- [[src/Engine/RP9/Buffers.cpp]] and [[src/Engine/RP9/VertexConvert.cpp]]: vertex/index buffer allocation and ring locking (`Rp9VB`, `Rp9IB`, `m_VBPool`, `m_ScratchIB`), plus [[CDirectX9::CopyVertexData]] FVF conversion tables and generic fallbacks (`ConvIndexedGeneric`, `ConvSeqGeneric`).
- [[src/Engine/RP9/Image.cpp]] and [[src/Engine/RP9/Image.h]]: standalone DDS, TGA, and BMP decoders/encoders, `WIC` decoding/encoding (`PNG`, `JPG`, `BMP`, `GIF`, `TIFF`), software surface resampling, and `Rp9HrToString`.
- [[src/Engine/RP9/Mgsdb.cpp]] and [[src/Engine/RP9/Mgsdb.h]]: [[MgsdbDatabase]] lexical scanner and conditional rule evaluator for `flconfigdatabase.txt`.

[[Rp9SendRenderState]] translates the six Direct3D 8 render states removed or renamed in Direct3D 9 and passes all other `D3DRS_*` values straight to `IDirect3DDevice9::SetRenderState`:

:::excerpt Rp9SendRenderState
from: switch \(d3D8State\)
to: \(D3DRENDERSTATETYPE\)\(d3D8State\)
caption: Direct3D 8 render-state translation and D3DRS_ZBIAS depth-bias scaling in Rp9SendRenderState
:::

Before every primitive draw call, [[CDirectX9::FlushDrawState]] flushes dirty render states, binds the cached index buffer while saving `m_DeviceBaseVertex` for Direct3D 9 `DrawIndexedPrimitive`, sets the FVF and stream source, and commits pending transforms:

:::excerpt CDirectX9::FlushDrawState
from: m_RenderStates\.Flush
to: m_Transforms\.World\.Commit
caption: Deferred render-state, index/vertex stream, and transform commit sequence in CDirectX9::FlushDrawState
:::

To implement Direct3D 8's lockable back buffer without `CopyRects`, [[CDirectX9::LockBuffer]] stages the back buffer into a `D3DPOOL_SYSTEMMEM` offscreen surface:

:::excerpt CDirectX9::LockBuffer
from: hr = m_Device->CreateOffscreenPlainSurface
to: outDwords\[1\]
caption: System-memory offscreen staging and read-only lock in CDirectX9::LockBuffer
:::

## Data files and modding hooks

`bin/DACOM.INI` configures `RP9.dll` for `freelancer.exe`, and `bin/dacomsrv.ini` registers it for `FLServer.exe`. Both files list `RP9.dll` under `[Libraries]` and `DirectX9` under `[System]`. When `CDirectX9::Startup` runs with a null section name, it reads the section passed via the component descriptor or defaults to `[RenderPipeline]`.

Key `[RenderPipeline]` settings read by [[CDirectX9::Startup]]:

- `MGSDB`: path to the hardware-quirk database (`FLConfigDatabase.txt` in `bin/DACOM.INI`). When non-empty, [[CDirectX9::ApplyDeviceCaps]] invokes [[MgsdbDatabase::Load]] on that path.
- `FPU_PRESERVE`, `MULTITHREADED`, `PUREDEVICE`, `SOFTWARE_VERTEXPROCESSING`, `MIXED_VERTEXPROCESSING`, `HARDWARE_VERTEXPROCESSING`: map to `D3DCREATE_*` flags on `CreateDevice`. When neither software nor mixed vertex processing is nonzero, `CreateDevice` uses `D3DCREATE_HARDWARE_VERTEXPROCESSING`. When `FPU_PRESERVE` is `0` or omitted, Direct3D 9 lowers the calling thread's x87 precision to 24 bits during `CreateDevice`.
- `LOCKABLE_BACKBUFFER` (default `0`): sets `D3DPRESENTFLAG_LOCKABLE_BACKBUFFER` in [[CDirectX9::CreateBuffers]]. When `0`, [[CDirectX9::LockBuffer]] returns `GR_GENERIC` without locking the render target.
- `USE_SYSLOCK` (default `0`): when `0`, buffer, texture, and backbuffer locks include `D3DLOCK_NOSYSLOCK`.
- `HANDLE_SWAPLOSS` (default `1`): when `1` and `IDirect3DDevice9::Present` returns `D3DERR_DEVICELOST`, [[CDirectX9::SwapBuffers]] tests cooperative level and re-runs `CreateBuffers`.
- Pipeline-state toggles (`TEXTURE`, `LIGHTING`, `VIEWSPACE_LIGHTS`, `STATE_CACHE`, `CLEAR_COLOR`, `CLEAR_ZDEPTH`, `CLEAR_STENCIL`, `TEXTURE_LOD`, `TEXTURE_ALLOW_8BIT`, `TEXTURE_ALLOW_32BIT`, `TEXTURE_ALLOW_DXT`, `BROKEN_MULTITEXTURE`, `BROKEN_MOD2X`, `BROKEN_FLIP`): initialize [[Render::PipelineState]] slots `0`–`13`. For example, `TEXTURE_ALLOW_8BIT` defaults to `0`, blocking paletted `D3DFMT_P8` textures unless enabled.
- Ability override keys (`DEVICE_GEOMETRY`, `TEXTURE_SQUARE_ONLY`, `TEXTURE_MAX_WIDTH`, `TEXTURE_MAX_HEIGHT`, `TEXTURE_CUBEMAPS`, `DEPTH_BIAS`, `FOG_VERTEX`, `FOG_PIXEL`, `FOG_RANGE`, `FOG_W`, `RASTER_ANTIALIASEDGES`, `DEVICE_SUPPORT_LEVEL`, `TEXTURE_TRILINEAR`, `DEVICE_BAD_MODE`, `DEVICE_BAD_4444`): any key present in `[RenderPipeline]` overwrites the matching [[Render::DeviceAbility]] slot in [[CDirectX9::ApplyAbilityOverrides]] after `MGSDB` flags run.
- Initial render-state keys (`ALPHATESTENABLE`, `ALPHAREF`, `ALPHAFUNC`, `LOCALVIEWER`, `ZFUNC`, and all entries in `g_RenderStateProperties`): configure initial values applied during [[CDirectX9::ApplyDefaultRenderStates]].
- `[TextureFormatClasses]`: read by [[CDirectX9::PopulateFormatCatalog]] to override fallback pixel format lists for `DAOP`, `DAOT`, `DAA1`, `DAA4`, `DAA8`, and `DXT1`–`DXT5`, or reset all format classes via `clear`.

`bin/flconfigdatabase.txt` is parsed by [[MgsdbDatabase::Load]] in four ordered passes: [[MgsdbDatabase::ReadPropertySets]] (`propertyset` macros), [[MgsdbDatabase::ReadLeadingApplyToAll]] (leading `applytoall` blocks), [[MgsdbDatabase::ReadVendorDevice]] (first matching `vendor = <id>` / device `<id>` or `unknown` block), and [[MgsdbDatabase::ReadTrailingApplyToAll]] (trailing `applytoall` blocks). Conditional `if` expressions compare `cpuspeed`, `ram`, `videoram`, `subsysid`, `revision`, `guid`, `driver`, `os`, and `Rp9Caps8` fields. [[CDirectX9::ApplyMgsdbFlags]] translates matched flags into renderer restrictions:

- `NoAlphaTest`: forces `ALPHATESTENABLE`, `ALPHAREF`, and `ALPHAFUNC` (`D3DCMP_ALWAYS`) and disables further state writes on those three entries.
- `NoTriLinear`, `FL_BAD_ENVMAP`, `FL_BAD_WFOG`, `Bad4444`, `ForceSquareTextures`: clear or set the corresponding [[Render::DeviceAbility]] flags (`DEVICE_ABILITY_TEXTURE_TRILINEAR`, `DEVICE_ABILITY_TEXTURE_CUBEMAPS`, `DEVICE_ABILITY_FOG_W`, `DEVICE_ABILITY_BAD4444`, `DEVICE_ABILITY_TEXTURE_SQUARE_ONLY`).
- `LimitTextureSize`: clamps `DEVICE_ABILITY_TEXTURE_MAX_WIDTH` and `DEVICE_ABILITY_TEXTURE_MAX_HEIGHT` to `256`.
- `Disable1600x1200`: sets `DEVICE_ABILITY_BAD_MODE` to `1600` (`0x640`), causing [[CDirectX9::GetDisplayModeEnum]] to return `0xFFFFFFF8` and [[CDirectX9::SelectMode]] to skip modes at or above `1600` pixels wide.
- `Bad8888`, `FL_BAD_DXTN`, `FL_BAD_MOD2X`, `DefaultBltNotFlip`: force `PIPELINE_STATE_TEXTURE_ALLOW32_BIT` (`0`), `PIPELINE_STATE_TEXTURE_ALLOW_DXT` (`0`), `PIPELINE_STATE_BROKEN_MOD2X` (`1`), or `PIPELINE_STATE_BROKEN_FLIP` (`1`) and clear their `HasDefault` lock so runtime calls cannot re-enable them.
- `UnknownHardware`, `UnsupportedDriver`, `UnsupportedHardware`: set `DEVICE_ABILITY_SUPPORT_LEVEL` (`1`, `2`, `3`), which `BuildLowMachineWarning` (called by `InitializeEngine`) reads to display startup hardware warning dialogs.

For display mode enumeration and widescreen selection, [[CDirectX9::GetDisplayModeCount]] and [[CDirectX9::GetDisplayModeEnum]] concatenate `D3DFMT_R5G6B5` (16-bit) modes followed by `D3DFMT_X8R8G8B8` (32-bit) modes into one zero-based index space. In `freelancer.exe`, [[BuildWidescreenModeTable]] and [[CNNPreferences::FindVideoMode]] enumerate these modes without the original game's `4:3` filter, listing resolutions within 1% of the desktop aspect ratio alongside classic `4:3` modes. When starting fullscreen with no saved `[Display]` resolution on an adapter reporting more than `16` MB of video memory (`QueryDeviceAbility(3, ...)` >= `17` MB) and `DEVICE_GEOMETRY` (`ability 4`), [[SelectInitialRenderMode]] picks the desktop resolution when it is at least `800x600` and at least `4:3`.

## Differences from the original

`RP9.dll` replaces the original game's Direct3D 8 `rp8.dll` and statically linked D3DX 8.1 runtime. It differs from `rp8.dll` in the following areas:

- **Direct3D 9 API and WIC image pipeline**: `RP9.dll` creates `IDirect3D9` (`Direct3DCreate9(D3D_SDK_VERSION)`) and replaces D3DX 8.1 texture/surface helpers with [[src/Engine/RP9/Image.cpp]] (`Rp9LoadSurfaceFromMemory`, `Rp9LoadSurfaceFromSurface`, `Rp9LoadSurfaceFromFileInMemory`, `Rp9CreateTextureFromFileInMemory`, `Rp9CreateCubeTextureFromFileInMemory`, `Rp9SaveSurfaceToFileA`, `Rp9GetImageInfoFromMemory`). `Image.cpp` governs format fallback and mip-chain construction in place of D3DX 8.1, and [[Rp9HrToString]] formats unknown `HRESULT` codes as `HRESULT(0x...)`.
- **Texture-stage to sampler-state split**: Direct3D 8 `D3DTSS_ADDRESSU/V/W`, `BORDERCOLOR`, `MAG/MIN/MIPFILTER`, `MIPMAPLODBIAS`, `MAXMIPLEVEL`, and `MAXANISOTROPY` (`13`–`21`, `25`) route to Direct3D 9 `SetSamplerState` / `GetSamplerState` via [[Rp9SamplerStateFromTss]]. Filter values `D3DTEXF_FLATCUBIC` (`4`) and `D3DTEXF_GAUSSIANCUBIC` (`5`), absent in Direct3D 9, pass through numerically unchanged.
- **Removed or renamed render states**: [[Rp9SendRenderState]] maps `D3DRS_EDGEANTIALIAS` to `D3DRS_ANTIALIASEDLINEENABLE`, `D3DRS_PATCHSEGMENTS` to `SetNPatchMode`, and `D3DRS_SOFTWAREVERTEXPROCESSING` to `SetSoftwareVertexProcessing` (on non-mixed devices Direct3D 9 may return a different `HRESULT` than Direct3D 8's `SetRenderState`, leaving `Cached` unchanged on failure). `D3D8_RS_LINE_PATTERN` (`10`) and `D3D8_RS_Z_VISIBLE` (`30`) remain cache-only and return `D3D_OK` without device calls.
- **`D3DRS_ZBIAS` to `D3DRS_DEPTHBIAS` approximation**: Direct3D 8 `ZBIAS` is an integer `0`–`16` with driver-defined bias units; Direct3D 9 `DEPTHBIAS` is a normalized float in `[0, 1]`. [[Rp9SendRenderState]] scales `-value` by `2^-ZBits` using the depth format width recorded in [[CDirectX9::CreateBuffers]].
- **Swap effect and presentation interval**: Direct3D 9 omits `D3DSWAPEFFECT_COPY_VSYNC` and changes windowed `D3DSWAPEFFECT_COPY` vsync defaults. [[CDirectX9::CreateBuffers]] maps `D3D8_SWAP_EFFECT_COPY_VSYNC` to `D3DSWAPEFFECT_COPY` paired with `D3DPRESENT_INTERVAL_ONE` (windowed) or the requested fullscreen interval, sets `D3DPRESENT_INTERVAL_IMMEDIATE` for non-vsync windowed `COPY`, and sets `MultiSampleQuality = 0`.
- **Index base vertex offset and surface copies**: Direct3D 9 moves `BaseVertexIndex` from `SetIndices` to `DrawIndexedPrimitive`; [[CDirectX9::FlushDrawState]] stores `m_DeviceBaseVertex` on `SetIndices` and supplies it to every `DrawIndexedPrimitive` call. [[CDirectX9::LockBuffer]] replaces `CreateImageSurface` and `CopyRects` with `CreateOffscreenPlainSurface(..., D3DPOOL_SYSTEMMEM, ...)` plus `GetRenderTargetData` or [[Rp9LoadSurfaceFromSurface]], and [[CDirectX9::PrintScreen]] uses `GetFrontBufferData(0, ...)`.
- **Adapter capability mapping and mode order**: [[CDirectX9::ReadAdapterIdentifier8]] calls `GetAdapterIdentifier` with flag `0` (omitting `D3DENUM_WHQL_LEVEL`) and omits Direct3D 9's `DeviceName`. [[Rp9Caps8FromCaps9]] derives `D3D8_RASTER_CAPS_Z_BIAS` from `D3DPRASTERCAPS_DEPTHBIAS`, `D3D8_RASTER_CAPS_ANTIALIAS_EDGES` from `D3DLINECAPS_ANTIALIAS`, forces `D3D8_CAPS2_CAN_RENDER_WINDOWED`, and masks D3D9-only bits from `RasterCaps` and `Caps2` while copying remaining cap dwords directly. [[CDirectX9::AdapterModeCount]] and [[CDirectX9::EnumAdapterMode]] concatenate `D3DFMT_R5G6B5` modes before `D3DFMT_X8R8G8B8` modes and exclude `R8G8B8` and `A2R10G10B10`, yielding `RP9.dll`-specific mode indices.
- **Bounds and safety fixes (`docs/deviations.md`)**: [[CDirectX9::SetPipelineState]] ignores slot IDs outside `0..0xE` so out-of-range IDs write nothing (`rp8.dll` indexes unchecked past `m_PipelineStates`); [[CDirectX9::QueryVidMem]] clamps totals above `0xFC000000` to `0xFC000000` (`rp8.dll` wraps them to `0`); [[CDirectX9::GetTextureDim]] and [[CDirectX9::GetTextureFormat]] zero-initialize `D3DSURFACE_DESC`; `ConvIndexedGeneric` and `ConvSeqGeneric` in [[src/Engine/RP9/VertexConvert.cpp]] size texture-coordinate arrays to eight sets and clamp the loop at eight sets (`rp8.dll` writes past two-element stack arrays); and `freelancer.exe` display mode discovery accepts non-`4:3` resolutions returned by `RP9.dll` (the original client rejects modes where `Width * 3 != Height * 4`).
