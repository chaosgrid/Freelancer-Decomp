# Render stack: RP9, RendComp, ximage

This page describes how the graphics stack of the Freelancer client is organised in the port: the Direct3D 9 pipeline (`RP9.dll`), the mesh and renderer layer (`RendComp.dll`), the large-image tiler (`ximage.dll`), and how they connect to materials. It is meant for anyone who changes rendering, or who needs to find which DLL is responsible for a stage of the frame.

Materials, textures and their factories are described in [shading.md](shading.md). Effects and particles are in [alchemy.md](alchemy.md).

Facts about single functions, and their addresses in the original, are in the comments at each function in `src/Engine/RP9`, `src/Engine/RendComp`, `src/Engine/Shading`, `src/Engine/FLMaterials` and `src/Engine/XImage`. The slot headers are in `src/include/Render/`. The deliberate differences in behaviour from the original are in [deviations.md](../deviations.md), the defects of the original that the port corrects are in [retail_bugs_fixed.md](../retail_bugs_fixed.md), and those it keeps are in [retail_bugs_kept.md](../retail_bugs_kept.md).

The pipeline built from `src/` is the Direct3D 9 port of the `rp8.dll` of the original (`RP9.dll`, described in [rp9.md](rp9.md)). The tree has no Direct3D 8 project.

## Composition

| DLL | Sources | What it does |
|-----|---------|--------------|
| `RP9.dll` | `src/Engine/RP9/` | Direct3D 9 wrapper (retail's `rp8.dll` is the Direct3D 8 original): device, textures, VB/IB, states, lights, draw. The `DirectX9` factory |
| `Shading.dll` | `src/Engine/Shading/` | Texture and material libraries, batcher, material animation — see [shading.md](shading.md) |
| `RendComp.dll` | `src/Engine/RendComp/` | `RenderManager` (the `IRenderer` interface), mesh plugins `VMesh` / `TriMesh` / `SphereMesh`, `VMeshLibrary`, `VMeshWire` |
| `ximage.dll` | `src/Engine/XImage/` | `BigImage`: cuts a raster into texture tiles and hands them to the client callback |
| `flmaterials.dll` | `src/Engine/FLMaterials/` | Freelancer game materials and `FLAppearance` — see [shading.md](shading.md) |

All five are DACOM plugins without named exports. `DllMain` only registers factories (`RegisterComponent`), and objects are created later through `CreateInstance` by name. The DLLs do not link against each other. They connect through DACOM `QueryInterface` with string IIDs (`Iids::*` from `src/include/DACOM/IIDs.h`). The public interfaces are declared once, in `src/include/Render/` (`IRenderPipeline.h`, `IMaterial.h`, `IFLAppearance.h`, `IMesh.h`), `src/include/Shading/Shading.h`, `src/include/RendComp/RendComp.h` and `src/include/XImage/XImage.h`.

## How the stack is assembled at startup

`bin/DACOM.INI` loads `[Libraries]` in this order: `ReadFile`, `x86math`, `EngBase`, `system`, `RP9`, `SoundStreamer`, `SoundManager`, `Deformable2`, `Thorn`, `Shading`, `RendComp`, `alchemy`, `ximage`, `flmaterials` (all from `bin\`). Then `DALib::Startup` creates two aggregates, which read their INI sections:

```
SystemContainer  ([System])
  VMeshLibrary                      RendComp   IVMeshLibrary
  DirectX9                          RP9        IRenderPipeline (IID 1.11_IRenderPipeline), IVertexBufferManager, ...
  TextureLibrary                    Shading    ITextureLibrary2
  MaterialAnimation                 Shading    IMatAnimLibrary
  MaterialBatcher                   Shading    IMaterialBatcher2 + nested IMaterialLibrary
  Alchemy, FxRuntime                alchemy

Engine           ([Engine])
  RenderManager   ([RenderManager] -> VMesh, TriMesh, SphereMesh)      RendComp   IRenderer2
  FLAppearance                                                         flmaterials
  VMeshWire                                                            RendComp
  Animation, Hardpoint, Deformable                                     EngBase / Deformable2

On demand (not in [System]/[Engine]):
  BigImage         ximage       created by the client's Intro / RichDisplay
  <material type>  Shading / flmaterials   creates a MaterialLibrary per [MaterialMap]
```

On the client, `[System]` has no separate `MaterialLibrary` entry. The material library lives inside `MaterialBatcher` (QI `IMaterialLibrary` returns the nested object). The server INI lists `MaterialLibrary` separately.

The next table shows which component requests which interfaces in `Initialize`. The interface names are the `Iids::` names of `src/include/DACOM/IIDs.h`. The IID string of the pipeline is `1.11_IRenderPipeline8B`.

| Component | Takes |
|-----------|-------|
| `DALib` | `IRenderPipeline` (then, from the pipeline, `IRPDraw`, `IRPIndexBuffer`, `IRPVertexBuffer`) and `IVertexBufferManager` from the container |
| `RenderManager` | from the parent `IRenderPipeline`, `IVertexBufferManager`, `IMaterialLibrary`; from the pipeline `IRPVertexBuffer`, `IRPIndexBuffer`, `IRPDraw`; from itself `IEngine`. A miss on `IVertexBufferManager`, VB/IB/Draw or `IEngine` makes `Initialize` return `-1`; without `IMaterialLibrary` it only writes `FDUMP` |
| Materials (`IMaterial::Initialize`) | `TextureLibraryA`, `IRenderPipeline`, `IRPDraw`, `IVertexBufferManager` |
| `FLAppearance` | `IMaterialLibrary`, `IRenderPipeline`, `IVertexBufferManager`, `TextureLibraryA`, `IRenderer` |
| `BigImage` | from the pipeline in the descriptor: `QueryDeviceAbility`, `TextureLibraryA` (the request goes to SystemContainer and lands in Shading) |

## RP9: the Direct3D 9 pipeline

A single `DirectX9` object (`CDirectX9`, `src/Engine/RP9/RP9Internal.h`) provides eight interfaces at once. Each is its own sub-object with its own vtable: `IRenderPipeline`, `IVertexBufferManager`, `IRPDraw`, `IRPIndexBuffer`, `IRPVertexBuffer`, `IGammaControl`, `IRPTexture` and `IAggregateComponent`.

The main interface has 77 slots. Slot names, signatures and addresses in the original are in `src/include/Render/IRenderPipeline.h` and `Slots.h`, and in the `// RP8: <class>::<name>` comments on the members in `src/Engine/RP9/RP9.cpp`, `StateCache.cpp`, `Texture.cpp`, `VertexConvert.cpp` and `Buffers.cpp`. The name of a method in the original is known only where the body of the original function contains an `FDUMP` string with it. For the differences between Direct3D 9 and what `rp8.dll` does with Direct3D 8, see [rp9.md](rp9.md).

Device lifecycle:

- `Startup` (slot 3) creates `IDirect3D9`, enumerates the adapters, and reads the `[RenderPipeline]` section and MGSDB. It does not create the device.
- `CreateBuffers` (slot 12) is the only place where `IDirect3DDevice9` is created or reset. The mode-selection code of the client calls it (`RenderMgrCreateBuffers`, `FUN_004249c0` in the original). DALib does not call it.
- Device readiness is a bit in the pipeline state. Methods that need the device check it under three different conditions, each with its own `FDUMP` text: outside of startup, outside of create_buffers, and outside of the device lifetime.
- Frame: the client calls `BeginScene` (57) and `EndScene` (58). `SwapBuffers` does `Present`.
- Slot 4 shuts the pipeline down (DALib `Shutdown`). Slot 14 releases GPU resources without touching the device.

The `[RenderPipeline]` keys configure the device: `DeviceId`, `DeviceType`, the vertex processing flags, `FPU_PRESERVE`, `MULTITHREADED` and the default state keys. The MGSDB file (`FLConfigDatabase.txt`) is a list of "bad" drivers and cards. The pipeline uses it to set workaround flags (`FL_BAD_*`, `NoAlphaTest`, `DefaultBltNotFlip`, and others) and the array of device capabilities.

`QueryDeviceAbility(index)` reads the capabilities. ximage uses the indices 5, 6 and 7 (`TEXTURE_SQUARE_ONLY`, `TEXTURE_MAX_WIDTH`, `TEXTURE_MAX_HEIGHT`). Cubemap loading checks `TEXTURE_CUBEMAPS`.

Things to know before editing RP9 code:

- **Textures.** A texture handle is an 8-byte wrapper `{IDirect3DTexture9* | cube, kind}` (`FRp9TextureHandle`). File loading (`IRPTexture`) goes through `src/Engine/RP9/Image.*`. It replaces the D3DX 8.1 that the original links statically (the original has no `d3dx8.dll` import). The port needs no D3DX library or DLL. The file bytes are read through the supplied `IFileSystem` (map and view) and are not copied.
- **States.** Requests for render and texture-stage states are deferred and merged in `FlushDrawState` before every draw, as in the original. `GetPipelineState` reads a separate mirror and does not read the queue. The light manager (`StateCache`) works as in the original: light entries, a pool of 64 indices and a deferred `LightEnable`.
- **Vertex buffers.** `CreateVb` with the pool flag returns buffers by FVF from the shared pool of `IVertexBufferManager` (a `DISCARD` / `NOOVERWRITE` ring). The index buffer for `DrawIndexedPrimitiveVb` is an internal scratch IB. It is not the one `CreateIb` creates.
- **Draw.** Slots 69–72 (`DrawPrimitive`, `DrawIndexedPrimitiveUp`, `DrawPrimitiveVb`, `DrawIndexedPrimitiveVb`) and `IRPDraw` slot 3 flush the deferred state before every draw (`FlushDrawState`: streams, matrices, lights). The matrices (`SetWorld`, `SetView`, `SetModelview`, `SetProjection`) accept 12 or 16 floats. `SetView` and `SetModelview` apply ZFlip.

## RendComp: renderer and meshes

`RenderManager` implements `IRenderer` and `IRenderer2` (23 slots, one vtable at object offset `+4`). It owns the list of `IRenderComponent` plugins read from `[RenderManager]` in INI order: VMesh, TriMesh, SphereMesh.

For a new archetype the engine asks the plugins in turn (slot 3 of each is a "claim"). The first plugin that does not return `-1` gets the archetype and creates the instances. The LOD tables `Switch2`, `MultiLevel` and `Level<N>` in the UTF are supported as well.

Mesh drawing is a single chain: `IRenderer` slot 7, then `IRenderComponent` slot 17 (bind) and 16 (submit), then `IMaterial` slots 8 (bind), 10 (submit primitives) and 9 (teardown).

Before submit, the plugin sets the matrices. If pipeline state 7 (`VIEWSPACE_LIGHTS`) is zero, it calls `SetWorld(world)`. Otherwise it computes `view × world` through `3DMathEngine` (`x86math.dll`) and calls `SetModelview`.

The material is found by the CRC of its name in `IMaterialLibrary` (`FindMaterialByCrc`, which does not create one). When the plugin claims an archetype, it loads `Texture library` and `Material library` from the same UTF.

Who draws GPU primitives:

- `VMesh` and `SphereMesh` do not draw primitives themselves. The submit slot (10) of the material goes to pipeline slot 72 (`DrawIndexedPrimitiveVb`). If the submit has the flag `0x100` set (`VMesh` adds `0x10C`), it goes to `IRPDraw` slot 3.
- Only `VMeshWire` (wireframe and collision, primitive `2`) and the client callback of `BigImage` (screen tiles) call `IRPDraw` directly.
- The submit context is the structure `FMaterialSubmitContext` (0x24 bytes). Its fields are indices, the VB listing, an 8-byte scratch with the index base, and the replaced material. They are declared in `src/include/Render/IMaterial.h` and filled by the plugins in the layout of the original.

### Mesh formats read by RendComp

All are UTF nodes (`.cmp`, `.3db`, `.vms`), read through `IFileSystem` (ReadFile.dll).

**VMesh.** The `VMeshPart` node points to a `VMeshRef` record (0x3C bytes: start vertex and index, vertex count, facegroup range, bounding data). The vertices and indices are in `VMeshData` from `VMeshLibrary` (a cache keyed by the CRC32 of the name). The `VMeshData` header:

- `+0x00`: flags. Bit 0 means "new format". Without it, FDUMP reports "mesh in old format".
- `+0x08`: facegroup count.
- `+0x0A`: index count.
- `+0x0C`: FVF bit mask.
- `+0x0E`: vertex count.

After the header come the facegroups of 0xC bytes (material CRC, vertex range, index length), the `uint16` indices, and the vertices. The layout of the FVF mask and the offset tables are in `src/include/RendComp/RendComp.h` and `src/Engine/RendComp/FVMeshLibrary.cpp`.

**TriMesh.** The `Mesh` node is required. Inside `Geometry` are the pools `Points` (3 floats), `Vertex_normals`, `UV0` and `UV1` (2 floats), `Color0` (ARGB), and the paired `*_indices`. The `*_indices` are `uint32` arrays of "corners" with a common count (a corner is an index into each pool). In `Face_groups`, `Count` is followed by `Group<N>`. Each group has `Material_name` (the CRC of the lower-cased name), `Tristrip_indices` (checked first) or `Face_indices` (`uint16`, corner numbers), and optionally `Edge_indices` and `Edge_angles`. UV animation uses `UV0_anim_lookup`, `UV0_frame_count`, `UV0_anim`, `UV0_fps` and `UV0_interpolate`. `[TriMesh] tristrips = 0` converts strips into triangle lists. The shipped `DATA/` has no `Mesh` or `Geometry` nodes, so this branch has not been tested with real content. Vertices are drawn from the locked memory of `IVertexBufferManager` (`CopyVertexData` every frame). TriMesh has no VB or IB of its own.

**SphereMesh.** The `Sphere` node has `Radius`, `Sides` (the number of `M<N>` materials) and optionally `M0..`. The mesh is built at run time (cube to sphere, six faces, limited level of detail). If `Sides > 6`, the second loop draws the atmosphere with the `AtmosphereMaterial` material.

## ximage: BigImage

The module does not decode files. Shading reads TGA and DDS, and the decoded raster arrives ready.

`BigImage` accepts a raster (a raw buffer or an `IBigImageSource`) and cuts it into tiles by the device limits (`QueryDeviceAbility` 6 and 7). Without `TEXTURE_SQUARE_ONLY`, the trailing tiles are rounded up to a power of two. It creates one texture per tile through the pipeline (`CreateTexture`, `SetTextureLevelData`) and stores UV quads (8 floats per tile).

`Draw` computes UVs for a pair of rectangles. For each tile it calls the cdecl callback of the client (`FBigImageDrawTile`: handle, packed ARGB, 4 screen coordinates with a shift of `-0.5`, 8 UVs). The 2D batcher of the client does the drawing.

The creation descriptor is `FBigImageDesc` (0x2C bytes). It is not the common 0x14-byte `AGGDESC`. See `src/include/XImage/XImage.h`. `IBigImage2` has 12 slots, and `IBigImage` is the same object. In the client, `Intro` (logo) and `RichDisplay` use it.

## Known limits

- The deliberate differences in behaviour from the original are in [deviations.md](../deviations.md). Defects of the original that the port corrects are in [retail_bugs_fixed.md](../retail_bugs_fixed.md), and those it keeps in [retail_bugs_kept.md](../retail_bugs_kept.md).
- The repository has no pixel comparison with the original.
- `jflp.dll` and `HudShift.dll` must not be added to `bin/DACOM.INI`. They patch fixed addresses (including inside RendComp) and crash an exe that is not the original.
