# freelancer.exe: the client

`src/freelancer/` builds into `freelancer.exe`. It contains the entry point, the window and message loop, the client state machine, the menu game flow (Gf\Script, Thorn scenes), the interface widgets (NeuroNet `NN_*`, `WinControl`), the HUD, space (cameras, rendering, client objects), sound, effects, and the connection to the server.

This page describes the architecture and how the subsystems work together. It is meant for anyone who edits the client. Facts about single functions, and their addresses in the original (image base `0x00400000`), are in the comments at the functions in `src/freelancer/Client/`. Defects of the original that the port corrects are in [retail_bugs_fixed.md](../retail_bugs_fixed.md), and those it keeps in [retail_bugs_kept.md](../retail_bugs_kept.md).

Rendering, materials, scenes and physics are in other modules (RP8, RendComp, Shading, Thorn, EngBase, alchemy, Common). The client gives them data and calls their interfaces.

File names below are given without their directory. The sources are in these subdirectories of `src/freelancer/Client/`: `Common` (`Audio`, `Fonts`, `Graphics`), `Core`, `GameFlow` (`Thorn`), `Interface` (`Pages`, `UIPage`), `Network`, `NeuroNet` (`Chat`, `Controls`, `Dialogs`, `Economy`, `Missions`, `NavMap`) and `Space` (`Cameras`, `Effects`, `Environment`, `HUD`).

Related pages: [freelancer_cliobj.md](freelancer_cliobj.md) (client companions of archetypes), [equip_fx_factory.md](equip_fx_factory.md) (equipment FX), [options_screen.md](options_screen.md), [dealer_equip_stats.md](dealer_equip_stats.md), [winmain.md](winmain.md), [deviations.md](../deviations.md).

## Startup and the main loop

- `WinMain` (`main.cpp`) does these steps in order: instance mutex, DATA check, `LoadStartupConfig` (`startup_config.cpp`), window creation, `InitializeEngine` (`engine_init.cpp`), and the loop (`message_pump.cpp`).
- `InitializeEngine` brings up `DALib`, the render pipeline and the buffers. It calls `DataConfig::startup` with an `ICliObjFactory` and a `ProgressCB` (`dataconfig_progress.cpp`). The client handles the `[Data]` keys that Common does not know as they are read: fonts, sounds, voices, effects, HUD and `intro`. Then it shows the splash screen and plays the `[Startup]` movies through the statically imported `movie.dll` (`MediaPlayer::*`).
- **Client states** are objects `IEnvironment : IInputEvent` (15 slots, `client_environment.h`): `GF` (the base game flow, `gameflow.cpp`), `SpaceApp` (`space_app.h`), `IntroFocus` (`client_state.cpp`) and `MissionBriefing` (`mission_briefing.cpp`).
- `EnterClientState(id, prev)` (`client_state.cpp`) takes these ids: 1 exit, 2 space, 3 base (GF), 4 and 5 slot 10 of GF and SpaceApp (empty), 6 menu, 7 game load, 8 mission briefing. Other ids return the previous state. The next transition is set by `G_PendingClientStateId`.
- **Frame.** `TickClientFrame` updates the timer (`client_timing.cpp`), the current state, lighting, the HUD and rendering. In the menu the state presents the frame itself (3D, then clear Z, then UI).
- **Order of static initializers.** KeyMap event handlers of one id are called in reverse order of registration. The first one that returns `true` consumes the event. Some handlers are registered by static initializers, so the order of the `_initterm` table decides who sees the mouse first. In the original, the NeuroNet window takes a click before the room hotspot does. In the port the order of the `.CRT$XCU` segment is set by the linker, so `gameflow.cpp` is pinned with `#pragma init_seg(lib)`. A new static handler that shares an id with an existing one must be checked against the table `0x0060f000..0x006101bc`.

## Menu and base game flow

- Base scenes are Thorn scripts (`.thn`) run by `Thorn.dll`. For their entities the client creates `FThornComponent` objects (`Thorn_Component` in the original, created by `FGfScript`; `gf_script*.cpp`, `gf_thorn_*.cpp`). The types are 1 to 9 and 13: compound, deformable, camera, light, scene, psys, marker, sound, hardpoint wrapper.
- `RoomControl` (`room_control*.cpp`) draws the room: layers, object traversal, the Alchemy pass (`DAT_00679a10` is the `FRoomObject` registry), room cameras (`room_camera.cpp`, `find_camera` after `RoomData::load`) and hotspots.
- The camera, `SetView` and `GeoSetPos/Orient` come from Thorn and EngBase. If the frame is empty after slot 22 `SET_CAMERA`, look there first.
- The location and state of the base are in `location_controller.cpp` (`LocationController`: entry and exit, room music and ambience from `RoomData`).
- The character, server and account selection screens are `page_*.cpp`. The connection is in `connect_*.cpp`, `server_connect.cpp`, `login_mgr.cpp` and `intro_connect.cpp`.

## Interface layer

- **Win3D / WinControl.** `win3d*.cpp` is the viewport host (perspective, matrices). `wincontrol_base` and `wincontrol_children` are the base of GUI trees (child list, create/render/destroy cascade). The original has 93 classes derived from `Win3D` with their own function table, 69 of them from `WinControl`; the port has the same 93 classes.
- **NeuroNet (`NN_*`).** The window factories are `NN_MainButton`, `NN_Inventory`, `NN_Dealer`, `NN_Trade`, `NN_Repair`, `NN_NavMap`, `NN_Pause`, `NN_LoadSave`, `NN_Preferences`, `NN_Scanner`, `NN_News`, `NN_Exit`, `NN_Help` and others (`nn_*.cpp`). The controls are `nn_text_control`, `nn_static_control`, `nn_button_control` and `nn_group_control`. Button captions are drawn by `font_atlas` and `font_imp`. `FontStringChild::Rasterize` uses `ETO_OPAQUE`. Without it the letters of previous buttons stay in the shared bitmap.
- **Nav map zone outlines.** `NeuroNetNavMap::DrawZoneOutlines` (`FUN_0049aa30`, `nn_navmap_draw.cpp`) draws every zone of the current system as a closed loop of thin red bands on the system view:
  - A sphere or ellipsoid is drawn as 16-point rings, a box as its four top corners, a cylinder as the rectangle of its side. Rings and meshes get no outline.
  - It runs only while `bDrawZoneOutlines` (`+0x898`) is set. The only store to that byte in the original is the zero in the constructor (`0048e337`), so the stock game never draws the outlines. The port's constructor stores the `freelancer.ini` key `[Developer] nav_map_zone_outlines` there (see [developer_switches.md](../developer_switches.md)).
  - A second flag, also only zeroed (`+0xb48`, `bOutlineObjectOrNebulaZonesOnly`), limits the outlines to object and nebula zones (property mask `0xffc0`).
- **KeyMap.** The files are `interface/KeyMap.ini` and the user's `UserKeyMap.ini` (`keymap.cpp`). The controls settings page is part of `NN_Preferences` (`nn_preferences.*`, see [options_screen.md](options_screen.md)). `perf_options.cpp` is the registry of the performance options (`PerfOptions.ini` in the user directory; sections `[PerfVersion]`, `[PerfCount]`, `[PerfOptions]`, `[Display]`).
- **Text.** `ids_*` and `infocard_map` handle the IDS strings of the resource DLLs. `rich_text_win` and `ui_rich_text_win` handle RDL text. `font_string` handles drawing: `FontString::Paint` takes the clip from the surface size and shifts the shadow by 1 or 2 pixels depending on the screen width. The `TextControl 0x23` property sets horizontal cropping (left and right, in pixels). The news ticker uses it.
- **Transition scene setting.** The PerfOptions registry and the `FGfScriptSequence` player share one state, `skip_transition_scripts`. A value below 0.5 skips landing and take-off scenes automatically. The value 1.0 shows the scenes.
- **Sound.** `sound_arch.cpp` is the client mixer: sources (`Sound::Source`, streaming, spatial), ducking and background music. `sound_config.cpp` reads `audio\SoundCFG.ini` (`[CFG]`) and holds the Gf fader. `voice_profiles.cpp` is the voice registry (`[Data] voices=`, `[Voice]`, `[VoiceSound]`).

## HUD

`HUD=` in `[Data]` gives the path to `interface\hud.ini`. When the cockpit is initialised, `LoadHudElementsFromIni` (`hud_element_list.cpp`) reads it and creates elements from the section headers through a chain of factories. Active elements receive the Notify, Event, Render and Shutdown broadcasts. The frame is drawn by `HudElementListRender`.

The sections and their classes:

- `[Steer]`: the mouse-flight arrow.
- `[Core]` and `[Status]`: ship gauges (`hud_core.cpp`, `hud_status.cpp`) and weapon groups (`hud_weapon_groups.cpp`).
- `[Target]`: `hud_target*.cpp`.
- `[Targetable_Objects]`: brackets and lead markers (`hud_targetable_objects.cpp`).
- `[DamageIndicator]`.
- `[Receiver]`: `HUD_Comm`, radio queue and portrait (`hud_comm.cpp`).
- `[ContactList]`, `[Maneuvers]`, `[Waypoint]`, `[CruiseProgress]`.

The `HUD=` path is stored separately from the registry load. In widescreen mode the corner HUD windows are moved apart towards the edges (`hud_widescreen.*`).

## Space

- **Entering a system.** `star_sys.cpp` reads the system INI (`[Object]`, `[Archetype]`, `[Nebula]`, stars) and builds the furniture scene. The head of the space connect, in `space_app.cpp`, loads the jump-effect INI and the star archetypes first.
- In single player, Server's `StarSystem::add_player` sends `CREATESHIP` and `CREATELOOT` itself (`IClient` slots 47 and 48). `CREATESOLAR` is sent only in multiplayer.
- Poses of foreign objects from the `UPDATEOBJECT` packet arrive only in multiplayer. In single player `Observer::send_object_update` returns at once, because the objects share a process with the server.
- Client game objects: `client_gameobj.*` (`FClientGameobj`, 0xac bytes), `client_equipped_obj.cpp` (the solar object derived from it, 0x208), `client_ship_gameobj.cpp` and `client_munition.cpp` (projectiles, loot). The `IObjDB` registry is `client_objdb.cpp`. Player spawn is `player_spawn.cpp`.
- **Cameras.** The base class and the derived ones (`space_camera_*`) are first, third, rear, turret, script, static, docking and death. Their parameters come from `shiparch.ini` and the `CliShip` companion (`camera_offset`, angles, `camera_turn_look_ahead_slerp_amount`). The cockpit ini loaders are in `cockpit_load.cpp`.
- **Draw pass** (`space_scene_obj_draw.cpp`). The object queue is sorted by descending squared distance, far objects first. The sort is the MSVC6 `_Sort`: insertion sort for fewer than 17 elements, otherwise median-of-three, Hoare partitioning (strict comparisons, unstable) and a final insertion pass. Do not replace it with another sort. Every queue flush begins by setting the camera perspective again (`Win3DSetPerspective`). The flush order is meshes, asteroids (`cli_asteroid*.cpp`: field cubes, fading, immersion in the exclusion zone), nebulae, effects. `FUN_0051f950` is the mesh flush and the walk of the asteroid registry.
- **Nebulae** (`nebula.cpp`, `JumpEffect.cpp` in the original). The `[Nebula]` section of the system INI creates a 0x2d0 object. The object loads the nebula file (`vtable[0](file, zone)`) and holds two trees: `+0x04` with nodes of 0x5c bytes, and `+0x38` with nodes of 0x18 bytes that hold meshes. It also holds the zone shell (`Exclusion::NebulaExclusionZone`) and lightning (billboard segments). Jump gates are in `gate_tunnel.cpp`. Planet rings (`texture_panels.cpp`) and the star glow (`star_sphere.cpp`) are separate classes and not part of a nebula.
- **Lights and fog.** Equipment lights go through a shared batch queue of screen quads (vertices `XYZRHW | DIFFUSE | SPECULAR | TEX1`). The fog for additive effects is black. The choice between vertex fog and table fog (`FogApplyColorAndRange`) depends on `QueryDeviceAbility(13)` (the W-fog of the device), not on `GetPipelineState(13)`. With vertex fog the alpha is taken from `SPECULAR`, which the batch zeroes. With the wrong mode, glints are hidden even on nearby objects.
- **Effects** (`effect_type_*.cpp`, `effect_base`, `particle_effect.cpp`, `beam_effect.cpp`, `effect_vertex_batch.cpp`). Effects are kept in buckets by type (`G_EffectTypeBuckets`; type `0x2c` is a beam). `SpaceEffectsDrawFrame` walks the buckets at three points of the frame. A beam (`FBeamEffect`) is drawn as a cross of two perpendicular billboards (texture `code_beam`, FVF `0x142`, additive blending). The billboards go into a shared growing CPU vertex and index buffer that is flushed once per frame (`DrawIndexedPrimitiveUP`). The firing chain is `CliShipFireWeapons`, the `FCliLauncherFx` and `FCliGunFx` sockets, `FCliLauncherFx::FireProjectiles`, `FClientBeamGameobj`, `FClientBeamGameobj::ActivateEffects`, `FBeamEffect::Start`, and the flush of bucket `0x2c` (see [equip_fx_factory.md](equip_fx_factory.md)).
- **Alchemy FX and particles** (`vis_effect_arch.cpp`, `.ale` files).
  - `AleLibLoad` opens an `.ale` as a UTF `IFileSystem`. It holds two directory nodes, `ALEffectLib\ALEffectLib` and `AlchemyNodeLibrary\AlchemyNodeLibrary`. The data is read inside the directory (`OpenNode`, then `OpenByDesc` of the same name), and `..` is called only at the end.
  - `LoadNodeLibrary` and `LoadAle` merge new libraries into the accumulated ones. Duplicates are dropped, and loading an already cached path is skipped.
  - An effect is created by `CreateEffect(lib, FxNode, crc)`. `crc` is the INI value `effect_crc`: the hash of the effect name from the alchemy CRC table (case-sensitive; it is neither `DACOM_CRC::GetCRC32` nor IEEE). The `FxNode` attaches to the Alchemy root and stays there when stopped.
  - Every frame, ScriptPsys calls `Slot3` (Thorn transforms to nodes), `Slot7` and `Slot8` (`SubmitNode` for a flagged node). In the menu nothing calls `Slot5` (emission).

## Single player and the server

The single-player server runs in the client process (`Server.dll` and `rpclocal`). The client side of the protocol is `client_iclient*.cpp` (`IClient`, about 90 slots; packets `CREATE*`, `UPDATEOBJECT`, `DESTROY*`, `LAND`/`LAUNCH`, `SYSTEM_SWITCH_*`, `SETREPUTATION` and others).

The server answers `RequestCreateShip` by a direct call of `REQUESTCREATESHIPRESP` (slot 61), not by a controller message.

`connect_flow.cpp` builds the connection. `player_state.cpp` builds the equipment from `Loadout` and `EquipDescList`. `player_spawn.cpp` handles the first space.

## Widescreen mode

The cameras work as "Hor+". The stored half horizontal angle is the angle on a 4:3 surface of the same height. With a full-width viewport and a surface wider than 4:3, the frustum is widened by the factor `WidescreenHorPlusScale`. The vertical angle and the whole Win3D interface stay as on 4:3, and the extra width is added at the sides (`widescreen.h`, `hud_widescreen.*`).

Deviations from retail are in [deviations.md](../deviations.md). See also [../hd_edition.md](../hd_edition.md).

## Original code ranges without a function entry

The comments in the port refer to some ranges of `.text` of the original that are not entered as functions in its address table. The ranges and what is in them:

| Range | What it is |
|---|---|
| `0x00412e41..0x0041353f` | `FontString` vt+0x24 `Paint` (clip by surface size, 1–2 pixel shadow, left/right string cropping) |
| `0x00504e5e..0x00504faf` | head of the nebula load (`Nebula` vt[0] `Load`) up to the section loop |
| `0x00534e5c..0x00534f43` | `IObjAffect` slot 16 — tractor onto a single target |
| `0x00573eae..0x00573f75` | the `IntroFocus` driver: state exit/enter loop and polling |
| `0x00574380..0x0057490c` | menu `EnterState`: prologue, case table, case 1 (TypeSelect column, entering SP) |
| `0x00574fbe..0x00575293` | case 18: `PageCharacterSelectSingle` |
| `0x005753ac..0x0057542f` | `TextMsgButton::SetFlagsE4E5`, `Init` |
| `0x0059a69e..0x0059a75f` | `UIListBox` debug frame of slot 13 (reads an unchanging `.bss` byte, equivalent to absent) |
| `0x005a1cb8..0x005a1d3f` | `TextWin::SetFont` |
| `0x005b089a..0x005b09af` | `DALib::FatalErrorFn` handler |
| `0x005b8220..0x005b82cf` | not code: 11 `DIOBJECTDATAFORMAT` records from `dinput8.lib` |

## Where problems on the frame come from

| Symptom on the frame | Where the cause is |
|---|---|
| No live `Csys` after slot 22 (`SET_CAMERA`, spatial) | Thorn.dll (IGeo 3/4) |
| Fix/Cons joints, star sphere not at the origin | EngBase (IEngine 47/48) |
| No PSYS flashes, `CreateEffect hr=-8` | alchemy / effect library |
| Black nebula, SphereMesh seam | Shading / RendComp |
| `front_button.cmp` VMesh handle=0 | ReadFile/RendComp (`OpenNode`) |

## Per-function notes

- The per-function notes of the client are in the comments at the functions in `src/freelancer/Client/`. They cover `SpaceApp::Update`, camera placement, `JumpEffect` and tradelane FX. Where they disagree with this page, the comments are correct.
