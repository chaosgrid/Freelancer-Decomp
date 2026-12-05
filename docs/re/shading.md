# Shading: textures, materials, FLAppearance

This page covers the two DLLs that together provide materials to the client: `Shading.dll` (texture and material libraries, the batcher, material animation, base material types) and `flmaterials.dll` (the Freelancer game materials and the `FLAppearance` component). It explains where a material comes from, what the `IMaterial` interface looks like, and where the data is. For the layout of the whole stack and the pipeline, see [render.md](render.md).

Facts about single functions, slots and addresses in the original are in the comments at the functions in `src/Engine/Shading` and `src/Engine/FLMaterials`. The deliberate differences in behaviour from the original are in [deviations.md](../deviations.md), the defects of the original that the port corrects are in [retail_bugs_fixed.md](../retail_bugs_fixed.md), and those it keeps are in [retail_bugs_kept.md](../retail_bugs_kept.md).

Sources: `src/Engine/Shading/` and `src/Engine/FLMaterials/`. The public interfaces are `src/include/Render/IMaterial.h`, `IBatchedMaterial.h`, `IFLAppearance.h`, `Shading.h` and `FactoryNames.h`. `Deformable2.dll` implements its own `EyeMaterial` of the same interface (`src/Engine/Deformable2/EyeMaterial.*`).

## Model: fixed-function pipeline

`shading.dll` and `flmaterials.dll` contain no HLSL and no vertex or pixel shaders. When a material is bound, it sets Direct3D states through the pipeline (`SetMaterial`, `SetRenderState`, `SetTextureStageState`, `SetTextureStageTexture`, `SetTextureStageTransform`). On submit it calls draw.

The material type takes the place of a "technique". It is the name of a registered DACOM factory (`DcDt`, `Nebula`, `NomadMaterial`, and others).

The original never expands the abbreviations in the names (`Dc`, `Dt`, `Ec`, `Et`, `Oc`, `Ot`, `Bt`). From the property names, `Dc` and `Dt` are diffuse color and texture, `Ec` and `Et` are emissive, `Bt` is detail texture, and `Oc` and `Ot` are probably opacity. The suffix `Two` is a separate registered type, probably a two-sided variant.

## Where a material comes from

1. A mesh or room refers to a material by name. The CRC of the name is the key in `IMaterialLibrary`.
2. `IMaterialLibrary` loads the UTF node `Material library` (`Material count`, then child directory nodes; each has a `Type` field) through `IFileSystem`. It creates the object through `CreateInstance` with the type name.
3. The `[MaterialMap]` section in `DACOM.INI` can override the type. The line `Type = Type` renames a type. The line `name = <regex> = Type` substitutes a type by material name. For example, `^nomad.*$` gives `NomadMaterialNoBendy`, `^ui_.*` gives `HUDIconMaterial` and `^sea_anim.*$` gives `PlanetWaterMaterial`. The factories of Shading and flmaterials register in one shared DACOM registry, so the map does not tell which DLL a type belongs to.
4. `[BatchedMaterials]` (`Type = .*OcOt`, `Name = ...`) holds the rules of `MaterialBatcher`. Matching materials go to the batcher and are not drawn immediately.
5. `FLAppearance.Initialize` creates the override materials through the library and registers them by name CRC. They are `ColorizeMaterial`, `WireMaterial`, `WireMaterial2`, `CloakMaterial`, `EnvMapMaterial`, `BackdropMaterial`, `StarsphereMaterial`, `ShadowMaterial` and `VisibleCounterMaterial`. The engine accesses them by index (`IFLAppearance::GetOverrideMaterial`).

## Factories

**Shading** (`RegisterComponent`, priority `0x80000000`):

- Services: `TextureLibrary`, `MaterialLibrary`, `MaterialBatcher`, `MaterialAnimation`, `BatchedMaterial`.
- Materials: `DcDt`, `DcDtEc`, `DcDtOcOt`, `DcDtEcOcOt`, their `…Two` variants, `DcDtEt`, `EcEt`, `EcEtTwo`, `AtmosphereMaterial`, `Nebula`, `NebulaTwo`, `NullMaterial`, `LightMap`, `DetailMapMaterial`, `DetailMap2Dm1Msk2PassMaterial`, `IllumDetailMapMaterial`, `Masked2DetailMapMaterial`, `BtDetailMapMaterial`, `BtDetailMapTwoMaterial`.

The names `DcDtEtTwo`, `EcEtOcOt` and `DcDtEcEt` have no factories. They only appear as source names in `[MaterialMap]`.

**flmaterials** has 19 material types: `NomadMaterial`, `NomadMaterialNoBendy`, `HUDIconMaterial`, `HUDAnimMaterial`, `ColorizeMaterial`, `CloakMaterial`, `WireMaterial`, `WireMaterial2`, `ExclusionZoneMaterial`, `GlassMaterial`, `HighGlassMaterial`, `GFGlassMaterial`, `EnvMapMaterial`, `BackdropMaterial`, `StarsphereMaterial`, `ShadowMaterial`, `EngineGlowMaterial`, `VisibleCounterMaterial` and `PlanetWaterMaterial`. It also has the `FLAppearance` component (an engine aggregate, `[Engine]`).

Several names map to one class: Backdrop and Starsphere, Glass, HighGlass and GFGlass, and Nomad and NomadNoBendy. The last two differ only in a flag that the initialization slot sets from the name in the descriptor.

All material factories require an `AGGDESC` of size `0x14` with the type name at `+4`. `FLAppearance` requires `0x18`.

## The `IMaterial` interface

The interface is declared once (`Render/IMaterial.h`) and has 32 slots. Shading, flmaterials and Deformable2 implement it. RendComp, Alchemy and the client call it. The slot order follows the vtables of the original. The slot names describe what the slots do, because the original does not publish names. The names and signatures are in `src/include/Render/IMaterial.h`.

Main lifecycle:

1. `Initialize(outer)` (slot 3) queries `TextureLibraryA`, `IRenderPipeline`, `IRPDraw` and `IVertexBufferManager` on the outer object.
2. `LoadFromFileSystem` (slot 4) reads the properties from UTF.
3. Per frame: `Bind` (8), `Submit` (10), `Teardown` (9).

`ApplyVerify` (6) wraps bind and the pipeline state check (`VerifyState`).

`Submit` takes a context, the primitive type, the vertex start and count, the index start and length, and flags (7 arguments). The flag `0x100` sends drawing to `IRPDraw`. Without it, drawing goes to the pipeline slot `DrawIndexedPrimitiveVb`. The context is `FMaterialSubmitContext` (0x24 bytes), declared in `IMaterial.h`.

**Calling conventions differ within one table.**

- Slots 3..19 (including bind, submit and teardown, 8, 9 and 10) are `__stdcall` with an explicit `this` (DACOM style, `DACOM_API`).
- Slots 20..28 are `__thiscall` in the original (`this` in ECX), and the header declares them that way. They are: class name, destructor, `InitializeFromDescriptor`, `ApplyInitialRenderStates`, `Setup`, property range check, value write, parameter table, property address.
- Slots 29..31 are the internal QI, AddRef and Release of the aggregate.

The conventions were determined from the calling side, because `RET n` alone does not distinguish them. Do not assume the convention of a slot that no call confirms. `ResolveTextures(float Delta)` takes `float` by value.

**Parameter system.** Most materials describe their properties with a table of records of `0x4C` bytes (`FShadingPropertyRecord`: four service dwords and three typed values of `0x14` bytes each, for current, default and saved).

- The type tag of a value: 1, 8, 9 and 10 are a 32-bit word. 2 is a float. 3 and 4 are a vector of three or four floats. 5 and 7 are an owned string (process heap). 6 is `IDAComponent*` with `AddRef` and `Release`.
- Slots 16, 17, 18 and 19 are the parameter count, the descriptor, and reading and writing a value by index. Slot 27 returns the table and the record count, 25 is the range check, 26 writes a value into a table record, and 28 returns a field address.
- The parameter loader reads typed UTF leaves (`Dc`, `Ac`, `Dt_name`, `Dt_flags`, `Opacity`, `Texture Name`, `NomadTexture Name`, and others) through `IFileSystem::OpenByDesc`, `Read` and `CloseFile`. `SaveProperties` writes them back.

**The common bind prefix** in the DcDt, LightMap, Nebula and Atmosphere family is: `SetMaterial(this+0x20)`, `COLORVERTEX` when vertex colors are present, binding of the stage-0 texture, `TEXCOORDINDEX`, and U/V addressing from the texture block. After that, each family sets its own RS/TSS (blend mode, `LIGHTING`, a second stage for detail maps). The tables of concrete values are in the `Bind` bodies of the material classes (`src/Engine/Shading/Material.cpp`, `src/Engine/FLMaterials/FLMaterialClasses.cpp`, `src/Engine/FLMaterials/Wire2Material.cpp`).

## TextureLibrary

`TextureLibrary` (`TextureLibraryA` and `ITextureLibrary2`) stores named textures and groups.

It loads from the UTF node `Texture library` (`.txm`). For each child entry it reads one of these:

- `MIPS`: DDS, DXT1–5 and uncompressed 16, 24 and 32 bit.
- `MIP0..MIP9`: TGA types 2, 3, 10 and 11, 8 to 32 bit.
- `CUBE`: a cubemap, through the D3DX loader of `IRPTexture`.

TGA levels are uploaded in the original pixel format (with a palette for 8-bit) through `CreateTexture` and `SetTextureLevelData`.

The entries of one load form a group with an increasing number. An entry can be animated (several frames, FPS, frame rectangles: "Texture count", "Frame count", "Frame rects"). The library then keeps the playback state separate from the canonical entry.

A table chooses the pixel format. It is filled with 8 default rows and the `TextureFormatMaps` section from the INI (FourCC and mask pairs give an internal format id; `DXT1–5`, `DAOP`, `DAOT`, `DAAA`, `DAAL`, `DAA1`, `DAA4`, `DAA8`). The keys `[TextureLibrary] TEXTURE_LOD_LOAD` and `TEXTURE_LOD_LOAD_MIN` limit the loaded levels.

Lookup is by name CRC. `FindTextureByCrc` returns an entry with a reference. `GetTextureFrame` returns the GPU handle and the frame UVs.

## MaterialBatcher and MaterialAnimation

`MaterialBatcher` (`IMaterialBatcher2`) reads `BufferSize`, `Bin1SortOrder` and the `[BatchedMaterials]` rules (regex on `Type` or `name`). It collects matching materials in two bins and sorts them on flush (`IMB_SO_PRIM_BACK_TO_FRONT` and others). An `IMaterialLibrary` lives inside it. `BatchedMaterial` (`BatchedMaterial.cpp`) is a wrapper that redirects the `IMaterial` slots to an inner material.

`MaterialAnimation` (`IMatAnimLibrary`) loads UV animation data from `MaterialAnim` nodes (`MACount`, `MAFlags`, `MADeltas`, `MAKeys`) and creates instances that the tick updates. A material with an active animation enables the texture coordinate transform (`TEXTURETRANSFORMFLAGS`).

## FLAppearance (`IFLAppearance`)

`FLAppearance` is an engine aggregate. It holds:

- an id-to-value map (EnvMap stores a pointer, Nomad a float),
- the directional light of the scene,
- an array of override materials,
- the draw methods for service objects: backdrop (`DrawBackdrop`), sky (`DrawStarsphere`), shadows (`DrawFadingShadows`, `DrawFixedShadows`) and the visible geometry counter (`CountVisibleGeometry`).

The shadow texture is `efxshadow` from `DATA/FX/efx.txm`.

## Known limits

- Every material family has its parameter table (`GetParameterTable`, slots 16-19 and 25-28) in `src/Engine/Shading/Material.cpp` and `src/Engine/FLMaterials/FLMaterialsInternal.h`. The RS/TSS values of each family have not been compared with a real render.
- The component-factory base that this module shares with other modules is `FDacomComponentFactory` in `src/include/DACOM/DacomComponentFactory.h`.
