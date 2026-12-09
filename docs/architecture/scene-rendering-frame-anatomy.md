---
title: Scene rendering, one space frame from start to present
summary: How one New York (Li01) space frame reaches the screen in eight stages, from CSpaceApp::Update through the draw buckets, RendComp, Shading, FLMaterials and Alchemy down to RP9.
audience:
  - contributors
  - modders
symbols:
  - CGameCamera::DrawScene
  - CHUDCamera::DrawSceneAndHUD
  - CRenderManager
  - EngBase::CEngineObject
  - CFVMeshPart
  - CMaterialBatcher
  - CBackdropMaterial
  - CEnvMapMaterial
  - AlchemyImpl::CAlchemy
depends_on:
  - d3d8-to-d3d9-pipeline-rp9
pipeline_test: false
---

## Purpose

This guide follows one in-flight frame of the New York system (Li01), recorded draw by draw at 1600x900: 248 draw calls in eight stages. For each stage it names the code that submits the draws, the render state that gives them their look, and the reason for their place in the order.

Five parts take part in a 3D draw. `freelancer.exe` decides what is visible and in which order ([[CGameCamera]], the draw buckets in [[src/Freelancer/Client/Space/SceneObjDraw.cpp]], [[CClientGameobj]], effects, HUD and interface). `EngBase.dll` holds the instance tree ([[EngBase::CEngineObject]]). `RendComp.dll` culls instances, picks a level of detail and hands mesh parts to their materials ([[CRenderManager]]). `Shading.dll` and `flmaterials.dll` set render state and issue the draw ([[CMaterial]], [[CMaterialBatcher]], [[CEnvMapMaterial]]). `alchemy.dll` builds particle geometry ([[AlchemyImpl::CAlchemy]]). All of them draw through [[IRenderPipeline]] and [[IRPDraw]], which `RP9.dll` implements on Direct3D 9; the [RP9 guide](#/guide/d3d8-to-d3d9-pipeline-rp9) describes that layer, and this guide stops at its entry points.

:::frame media/scene-rendering-frame-anatomy/li01-space/frame.json
caption: One 1600x900 New York (Li01) space frame dissected into 8 stages and 248 draw calls
recipe: tools/harnesses/fl_probe/scenarios/space_frame_dissect.ini
:::

## Frame outline

`WinMain` calls [[TickClientFrame]] once per frame. It runs the timers and the local server and calls the active client state's `Update`, which begins, draws and presents its own frame. In space that is [[CSpaceApp::Update]]. After the simulation half it opens the render bracket: [[BeginClientRenderFrame]] begins the scene, [[CGameCamera::BeginFrame]] clears and applies the viewport, and the camera's virtual `DrawScene` draws the world and the 3D HUD. For the in-flight camera that is [[CHUDCamera::DrawSceneAndHUD]]. The interface follows, [[EndClientRenderScene]] ends the scene, and [[PresentClientRenderFrame]] presents it after the remaining object bookkeeping.

:::excerpt CSpaceApp::Update
from: const bool sceneBegun = BeginClientRenderFrame
to: EndClientRenderScene\(\)
caption: The render bracket of the in-space frame in CSpaceApp::Update
:::

The frame has two clears:

1. Before draw 1, [[CGameCamera::Clear]] clears colour and depth through [[ClearWin3DBuffers]]. The colour is `m_ClearColor`, which the previous frame's [[CGameCamera::DrawScene]] set from the system's `space_color` or from the fog colour of the nebula the camera sits in; in Li01 it is black.
2. After draw 183, [[CHUDCamera::DrawSceneAndHUD]] clears depth only when the HUD option is on. HUD and interface meshes that turn the depth test on ([[CClientMeshHolder::SubmitWin3DEngineInstance]] takes a `depthTested` argument) then test against each other and not against the scene.

`bin/DACOM.INI` `[RenderPipeline]` sets the initial states `ALPHATESTENABLE = true`, `ALPHAREF = 0`, `ALPHAFUNC = 5` (`D3DCMP_GREATER`) and `zfunc = 4` (`D3DCMP_LESSEQUAL`). 247 of the 248 draws run with alpha test on, so texels with zero alpha are discarded unless a material raises the reference value.

| Stage | Draws | What is drawn | Submitted from |
|---|---|---|---|
| `s01` | 1–13 | Star sphere layers | [[StarSphereDraw]], [[CBackdropMaterial::DrawBackdrop]] |
| `s02` | 14–24 | Far asteroid band pieces, nebula fog shells | [[DrainBucket2Special]], [[AsteroidBand::DrawPiece]], [[CNebulaEffect::DrawFogShell]] |
| `s03` | 25–32 | Planet surface | [[DrainMeshAndAsteroids]], [[CSphereAnim::Draw]], [[CMasked2DetailMapMaterial::Submit]] |
| `s04` | 33–36 | Planet atmosphere | [[CAtmosphereMaterial::SubmitAtmosphereLock]] |
| `s05` | 37–162 | Solars and ships of the near buckets | [[CClientGameobj::SubmitDraw]], [[CFVMeshPart::Draw]], [[SubmitEnvMapGeometry]] |
| `s06` | 163–183 | Engine plumes, weapon effects, beams | [[SpaceEffectsDrawFrame]], [[AlchemyImpl::AlDrawContext::Draw]] |
| `s07` | 184–236 | 3D HUD and interface controls | [[CHUDCamera::DrawScene]], [[Win3DDrawAll]] |
| `s08` | 237–248 | Text and mouse cursor | [[UIOverlayPrepPipeline]], [[MouseFrameUpdate]] |

```mermaid
flowchart TD
  Update["CSpaceApp::Update"] --> Begin["BeginClientRenderFrame"]
  Begin --> Clear1["CGameCamera::Clear: target and depth"]
  Clear1 --> Scene["CGameCamera::DrawScene"]
  Scene --> Stars["StarSphereDraw: s01"]
  Stars --> Far["DrainBucket2Special: s02"]
  Far --> Near["DrainMeshAndAsteroids: s03 to s05"]
  Near --> Fx["SpaceEffectsDrawFrame: s06"]
  Fx --> Clear2["ClearWin3DBuffers: depth"]
  Clear2 --> HudCam["CHUDCamera::DrawScene: s07"]
  HudCam --> Ui["Win3DDrawAll: s07 and s08"]
  Ui --> Present["PresentClientRenderFrame"]
  %% anchor Update -> CSpaceApp::Update
  %% anchor Begin -> BeginClientRenderFrame
  %% anchor Clear1 -> CGameCamera::Clear
  %% anchor Scene -> CGameCamera::DrawScene
  %% anchor Stars -> StarSphereDraw
  %% anchor Far -> DrainBucket2Special
  %% anchor Near -> DrainMeshAndAsteroids
  %% anchor Fx -> SpaceEffectsDrawFrame
  %% anchor Clear2 -> ClearWin3DBuffers
  %% anchor HudCam -> CHUDCamera::DrawScene
  %% anchor Ui -> Win3DDrawAll
  %% anchor Present -> PresentClientRenderFrame
```

### Draw buckets

[[CGameCamera::DrawScene]] fills five draw buckets and drains them in a fixed order. [[CGameCamera::SelectFieldControllers]] picks the nebula that controls fog and queues the other nebulae in bucket 2. [[CGameCamera::EnqueueAsteroidFarHelpers]] and [[CGameCamera::EnqueueTexturePanelPieces]] queue far asteroid-field pieces and texture-panel pieces into bucket 0 or 2 by distance. [[EnqueueObject]] queues nearby game objects, large solars, and the ship, projectile, loot and debris lists. It calls [[CClientGameobj::PickLOD]] first and drops objects outside the view or beyond the archetype's LOD pick distance. Objects beyond `g_SpaceDrawRange` are kept only when they are solars (bucket 2), objects inside the controlling nebula go to bucket 1, and `Nomad` archetypes move three buckets up. [[SortBuckets]] sorts each bucket by squared distance, farthest first.

:::excerpt CGameCamera::DrawScene
from: SortBuckets\(\);
to: DrainMeshAndAsteroids\(cam\);
caption: Bucket sort, star sphere and the two bucket drains in CGameCamera::DrawScene
:::

[[DrainBucket]] draws each node of a bucket and flushes the material batcher after every node:

:::excerpt DrainBucket
caption: DrainBucket draws one sorted bucket; the far bucket turns the depth test off before each node
:::

## Stage by stage

### s01: star sphere (draws 1–13)

[[StarSphereDraw]] runs before any bucket unless the camera is fully inside a nebula or the background is switched off. [[StarSphereBackground::Render]] draws the star layers before the nebula layer, each through [[CFLAppearanceBase::DrawStarsphere]]. That function builds a view transform from the camera orientation with zero translation, so the sphere stays centred on the camera, and renders the layer through [[CRenderManager::RenderInstance]] with `DRAW_KEEP_CURRENT` and a [[CBackdropMaterial]] override. For every face group the override turns the depth test and depth writes off, sets `ZFUNC` to `D3DCMP_ALWAYS`, and submits the face group's own material:

:::excerpt CBackdropMaterial::DrawBackdrop
from: FlmRenderStateRestore depth\(
to: depthFunction.Active = true;
caption: The star sphere override forces depth off around the wrapped material
:::

Draws 1–8 come from the first layer: opaque, lighting on, a 64x64 `R5G6B5` texture, through [[CSinglePassMaterial::Submit]]. Draws 9–13 come from the second: additive `SRCALPHA`/`ONE` blending except draw 12 (`SRCALPHA`/`INVSRCALPHA`). With depth off the sphere only paints the background, and everything after it draws over it.

### s02: far bucket (draws 14–24)

[[DrainBucket2Special]] sets the far plane to 250000 and drains bucket 2 with the depth test and depth writes off before each node. Nine draws are far asteroid band pieces ([[CFZItemAsteroidField::Draw]], [[CliAsteroid::DrawFarPiece]], [[AsteroidBand::DrawPiece]]); two are nebula fog shells ([[CFZItemNebula::Draw]], [[CNebulaEffect::DrawFogShell]], [[CNebulaEffect::DrawFillSheets]]) that change no pixels in this frame. Both go through the immediate-mode emulator in [[src/Freelancer/Client/Common/Graphics/OpenGL.cpp]], whose [[Win3DEnd]] issues `DrawPrimitive` and `DrawIndexedPrimitiveUp`. All eleven draws blend with `SRCALPHA`/`INVSRCALPHA`, cull nothing and have lighting off. The far bucket writes no depth, so near geometry drawn afterwards covers it.

### s03: planet surface (draws 25–32)

[[DrainMeshAndAsteroids]] restores the far plane and turns the depth test and depth writes on with `ZFUNC` `D3DCMP_LESSEQUAL`. With no enclosing nebula it draws the controlling nebula and bucket 1 when there is one, then bucket 0, the texture panels and asteroid fields, then bucket 3. The planet comes first: [[CFZItemGameObject::Draw]] calls [[CClientSolarGameobj::SubmitDraw]], which reaches [[CRenderManager::RenderInstance]] and the sphere plugin ([[CSphereMeshPlugin]]).

[[CSphereAnim::Draw]] draws the planet as six cube faces projected onto a sphere. It draws the face pointing most directly at the camera and the faces that share one of its visible corners; here four faces with 1024 triangles each, through `DrawIndexedPrimitiveVB`. [[CMasked2DetailMapMaterial::Submit]] draws every face twice: first with `ALPHAFUNC` `D3DCMP_LESS` against `0xFE` and blending off, then with `D3DCMP_GREATER` against `1` and blending on. Stage 0 holds a 256x256 `DXT5` texture and stage 1 a 256x256 `R5G6B5` texture, combined with `MODULATE2X`.

### s04: planet atmosphere (draws 33–36)

After the surface, [[CSphereAnim::Draw]] repeats the face test against the atmosphere radius and submits the four faces with [[CAtmosphereMaterial]]. [[CAtmosphereMaterial::SubmitAtmosphereLock]] writes per-vertex texture coordinates from the angle between each normal and the camera direction and from the camera's distance to the shell, scales the world transform by the atmosphere scale, and draws with depth writes off and `SRCALPHA`/`INVSRCALPHA` blending. The shell blends over the surface drawn just before it and hides nothing drawn later.

### s05: solars and ships (draws 37–162)

The remaining near nodes are the solars and ships in view. 124 of the 126 draws run through the environment-map override ([[SubmitEnvMapGeometry]]); 2 come from [[CClientShipGameobj::SubmitDraw]] without it. The state is opaque: depth test and writes on, blending off, cull `CW`. [[CSinglePassMaterial::Submit]] sets `ALPHAREF` `0x80` around alpha-tested materials (114 draws). 116 draws carry the environment map that [[CEnvMapMaterial::Bind]] places on stage 1: a 64x64 `A8R8G8B8` texture with `MODULATE2X` and `D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR` coordinates.

Two other material paths appear. [[CSinglePassTwoMaterial::SubmitSecondPass]] draws two-sided materials a second time with negated normals and cull `CCW` (draws 123, 126, 138, 140). Draws 131 and 132 are the two [[FlmMeshDrawPass]] calls of a glass material: back faces with cull `CCW`, then front faces with `SRCALPHA`/`INVSRCALPHA` blending. 51 of the 126 draws change no pixels in the final image.

### s06: effects (draws 163–183)

With `SCENE_LAYER_EFFECTS` set, [[CGameCamera::DrawScene]] turns lighting off, sets fog and calls [[SpaceEffectsDrawFrame]] for every effect type. That function sets `ZFUNC` `D3DCMP_LESSEQUAL`, stops queueing in batcher bin 1 and opens an Alchemy draw. [[AlchemyImpl::CAlchemy::BeginDraw]] saves the states it changes and turns lighting and depth writes off, blending on, culling off, and stage 0 to texture times diffuse. [[EffectTypeBucketWalk]] walks the live effects of each type: [[CParticleEffect::BuildGeometry]] runs [[AlchemyImpl::CFXEffectObject::Draw]], the node tree goes through [[AlchemyImpl::CAlchemy::DrawNodes]], and [[AlchemyImpl::AlDrawContext::Draw]] issues `DrawIndexedPrimitive` from the Alchemy dynamic vertex buffer (19 draws). [[AlchemyImpl::CFXBasicAppearance::EndBatchedDraw]] takes the blend factors from the appearance's `BlendInfo`, which the descriptor builders set to `SRCALPHA`/`ONE`; 17 draws use that additive pair.

The code-driven projectile types follow: [[EffectVertexBatch::Flush]] draws the beam geometry in one `DrawIndexedPrimitiveUp` (draw 182, `ONE`/`ONE`), and [[ScreenQuadFlush]] draws the `effects` screen-quad list (draw 183). Effects come after all opaque geometry: the depth test stays on, so hulls and the planet hide them, and depth writes are off, so effects do not hide each other.

### s07: 3D HUD and interface (draws 184–236)

The depth clear starts the HUD. [[CHUDCamera::DrawScene]] calls [[HUDElementListRender]]; here [[CHUD_Steer::Render]] submits draws 184–187. [[Win3DImmedBatchFlushAll]] draws the queued immediate-mode batch (draw 188). [[Win3DDrawAll]] then draws the interface roots by `DrawLayer` and `DrawSubLayer`, after [[Win3DBeginDraw]] has turned lighting, texturing, culling, the depth test and fog off and set batcher bin 1 to draw at once. Control meshes ([[CNNStaticControl::Draw]], [[CWinControl::DrawStaticMesh]]) go through [[CClientMeshHolder::SubmitWin3DEngineInstance]] to [[CRenderManager::RenderInstance]], the same mesh path as the scene.

Of the 53 draws, 24 come from batched materials ([[CBatchedMaterial::Submit]], [[CMaterialBatcher::Submit]]), 12 from [[CHUDAnimMaterial::Submit]], 6 from unbatched meshes, and 10 are screen quads from [[NNMontageFlushButtons]], [[CHUD_Core::DrawBars]] and [[ScreenQuadFlush]]. All have `ZENABLE` 0, 48 use `ZFUNC` `D3DCMP_ALWAYS`, and 44 blend with `SRCALPHA`/`INVSRCALPHA`.

### s08: text and cursor (draws 237–248)

At the end of [[Win3DDrawAll]], [[UIOverlayPrepPipeline]] pushes an orthographic projection ([[Win3DSetOrtho2D]]), forces point filtering while `g_UIOverlayForceTss` is set (the default), sets `ZFUNC` `D3DCMP_ALWAYS` with depth writes off, and flushes the font screen-quad list: draws 237–247 from `A1R5G5B5` glyph atlases. [[MouseFrameUpdate]] draws the cursor last (draw 248) through [[Win3DEnd]].

## From engine object to DrawIndexedPrimitive

Most `s05` draws follow this path; child parts of compound objects add nested `RenderInstance` calls.

```mermaid
flowchart TD
  Node["CFZItemGameObject::Draw"] --> Submit["CClientGameobj::SubmitDraw"]
  Submit --> Render["CRenderManager::RenderInstance"]
  Render --> Plugin["CFVMeshPlugin::RenderInstance"]
  Plugin --> Part["CFVMeshPart::Draw"]
  Part --> Env["CEnvMapMaterial::Submit"]
  Env --> Geo["SubmitEnvMapGeometry"]
  Geo --> Single["CSinglePassMaterial::Submit"]
  Single --> Kernel["CMaterial::SubmitKernel"]
  Kernel --> Rp9["CDirectX9::DrawIndexedPrimitive"]
  %% anchor Node -> CFZItemGameObject::Draw
  %% anchor Submit -> CClientGameobj::SubmitDraw
  %% anchor Render -> CRenderManager::RenderInstance
  %% anchor Plugin -> CFVMeshPlugin::RenderInstance
  %% anchor Part -> CFVMeshPart::Draw
  %% anchor Env -> CEnvMapMaterial::Submit
  %% anchor Geo -> SubmitEnvMapGeometry
  %% anchor Single -> CSinglePassMaterial::Submit
  %% anchor Kernel -> CMaterial::SubmitKernel
  %% anchor Rp9 -> CDirectX9::DrawIndexedPrimitive
```

### Instance and LOD selection in RendComp

[[CClientGameobj::PickLOD]] classifies the bounding sphere against the view. The low word of the result is the sphere class (below `SPHERE_STRADDLING` means not visible); the high word is 0 inside `distance_render`, 1 beyond it and 2 beyond the archetype's LOD pick distance. [[CClientGameobj::SubmitDraw]] skips the object when it is not visible or the high word is 2. When the environment-map option is on, the high word is 0 and the archetype names an `envmap_material`, it attaches the environment-map override and passes it to [[CRenderManager::RenderInstance]] as the `extra` material.

[[CRenderManager::RenderInstance]] reads the transform and extent from [[EngBase::CEngineObject]], culls the sphere against the camera unless `DRAW_NO_CULL` is set, and picks one entry of the archetype's LOD set. With `DRAW_PICK_SWITCH` it converts the view depth into a distance and lets the set pick the entry whose range contains it; the ranges come from `LODranges` through [[CRenderManager::SetArchetypeLODRange]]. It then binds the mesh to its render plugin, renders it, and recurses into the child instances.

:::excerpt CRenderManager::RenderInstance
from: if \(\(flags & DRAW_KEEP_CURRENT\) != 0\)
to: entry->Plugin->RenderInstance
caption: Level-of-detail selection and plugin dispatch in CRenderManager::RenderInstance
:::

[[CFVMeshPlugin::RenderInstance]] calls [[CFVMeshPart::Draw]], which sets the transforms and walks the face groups, one material each. With an override, the face group's material moves into `context.ReplacedMaterial` and the override binds, submits and tears down:

:::excerpt CFVMeshPart::Draw
from: for \(unsigned int index = 0; index < facegroupCount
to: material->Teardown
caption: One material bind, submit and teardown per face group in CFVMeshPart::Draw
:::

### Materials in Shading and FLMaterials

`Shading.dll` creates materials by type name. [[CMaterialLibrary::ParseMaterialMap]] reads `[MaterialMap]`, which renames types and assigns classes by material name. [[CMaterialBatcher::ParseBatchedMaterials]] reads `[BatchedMaterials]`; matching materials are wrapped in a [[CBatchedMaterial]]. Every Shading material ends in [[CMaterial::SubmitKernel]]:

:::excerpt CMaterial::SubmitKernel
caption: The common draw routine of Shading materials
:::

The batcher has two bins. [[CBatchedMaterial::ApplyVerify]] puts a material in bin 1 when its render flags report alpha blending, otherwise in bin 0. [[CMaterialBatcher::Submit]] draws at once when the bin's order key is negative and otherwise queues the draw; [[CMaterialBatcher::FlushAll]] later binds each material once and draws its records. Bin 0 has order key -1. Bin 1 queues during the scene and [[DrainBucket]] flushes it after every node; [[SpaceEffectsDrawFrame]] and [[Win3DBeginDraw]] set its key to -1. No draw in this capture comes from a queued flush.

`flmaterials.dll` adds appearance override materials that the caller installs per draw: [[CBackdropMaterial]] for the star sphere and [[CEnvMapMaterial]] for environment-mapped objects. [[SubmitEnvMapGeometry]] forwards to the wrapped material, or draws two [[FlmMeshDrawPass]] passes when the wrapped material's class is `GlassMaterial`:

:::excerpt SubmitEnvMapGeometry
from: if \(envMapFlag == 0\)
to: pipeline->SetRenderState\(D3DRS_CULLMODE, D3DCULL_CW\);
caption: Forwarding and the glass back-face pass in SubmitEnvMapGeometry
:::

### Alchemy and the pipeline

Alchemy draws outside RendComp. [[AlchemyImpl::CAlchemy::BeginDraw]] and [[AlchemyImpl::CAlchemy::EndDraw]] bracket every effect walk. [[SpaceEffectsDrawFrame]] sets Alchemy's batching flag from the batch-particles option each frame; with the flag set, appearances queue into batch lists that `EndDraw` flushes.

Every path ends in one of four entry points: [[CDirectX9::DrawIndexedPrimitive]] for retained buffers through [[IRPDraw]] (219 draws), [[CDirectX9::DrawIndexedPrimitiveVB]] for the dynamic vertex buffer (16), and [[CDirectX9::DrawPrimitive]] (9) and [[CDirectX9::DrawIndexedPrimitiveUp]] (4) for user-memory vertices. Each calls [[CDirectX9::FlushDrawState]] before the Direct3D 9 call; the [RP9 guide](#/guide/d3d8-to-d3d9-pipeline-rp9) covers the rest.

## Data files and modding hooks

- System INI `[Background]`: `basic_stars`, `complex_stars` and `nebulae` name the star sphere layer models ([[src/Freelancer/Client/Space/Environment/StarSys.cpp]]); the detail setting chooses which load ([[StarSphereApplyDetail]]).
- Archetype keys read by [[Archetype::CCliObjArchetype::Read]]: `LODranges` (RendComp LOD ranges), `distance_render` (high word 1 in [[CClientGameobj::PickLOD]]), `envmap_material` (texture looked up by [[CEnvMapMaterial::Bind]]).
- `bin/DACOM.INI` `[MaterialMap]`: `name = <regex> = <type>` assigns a class by material name, for example `^anim_hud.*$ = HUDAnimMaterial`; `<type> = <type>` renames a type.
- `bin/DACOM.INI` `[BatchedMaterials]`: `Type = .*OcOt` wraps every material whose type ends in `OcOt` in [[CBatchedMaterial]].
- `bin/DACOM.INI` `[RenderPipeline]`: the initial alpha-test and depth-function states.
- `bin/DACOM.INI` `[Alchemy]`: appearance pool sizes. `Alchemy.useMaterialBatcher` is read and its value discarded.

## How the capture was made

The `fl_probe` harness (`tools/harnesses/README.md`) ran the scenario `space_frame_dissect.ini`. It loads `pilot_space_li01.fl`, waits for at least 12 scene frames plus 2.5 seconds, enters mouse flight, holds `W` and `TAB`, turns so the planet and the docking ring are in view, fires with the right mouse button, and after 0.35 seconds runs the `frame_dissect` step on the next 3D frame.

`fl_probe.dll` hooks the draw slots of [[IRenderPipeline]], [[IRPDraw]] and `IRPVertexBuffer`. For each draw it records the entry point, counts, FVF, render states and their change, textures, transforms, viewport, changed pixels (thumbnail and mask), and a call stack of up to eight frames outside `RP9.dll` and `fl_probe.dll`, resolved with DbgHelp. Clears are recorded as events. A stage ends at a clear or where the render target, projection, depth state or calling subsystem changes; labels and the three `dominantCallers` per stage are derived from the stacks, and the explorer links both to symbol pages.

To repeat it, build the client and the probe and run the scenario:

```powershell
python -m tools.harnesses.fl_probe build
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/space_frame_dissect.ini
```

The bundle goes to `docs/architecture/media/scene-rendering-frame-anatomy/li01-space/`: `frame.json`, `final.png`, `stages/`, `thumbs/`, `masks/` and `assembly.mp4`, which replays the frame draw by draw. Effects and ship position depend on timing, so a new capture differs in draw count and stage boundaries.
