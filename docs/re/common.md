﻿# Common.dll: shared game data and object library

`Common.dll` is the shared runtime of the client and the server. It contains identifiers, INI reading, loading of all game tables (archetypes, goods, universe, reputation, costumes, rooms), the object model of ships and equipment, a wrapper over the physics, and the AI interface shared with Server and Content.

This page describes the architecture and the data formats. It is meant for anyone who edits the module. Facts about single functions, and the address of every function in the original, are in the comments at the functions in `src/Common`. Defects of the original that the port corrects are in [retail_bugs_fixed.md](../retail_bugs_fixed.md), and those it keeps in [retail_bugs_kept.md](../retail_bugs_kept.md).

Related pages: [common_archetype.md](common_archetype.md) (archetypes and client companions), [common_physys.md](common_physys.md) (physics), [cross_dll_protocol.md](../cross_dll_protocol.md). The `IBehaviorManager` and `IObjInspect` interfaces are declared in `src/include/common_behaviormanager.h` and `common_objinspect.h` (both reached through `common_iface.h`).

## Linking and conventions

- Common is not a DACOM component. It does not call `RegisterComponent`, and it is not in `[Libraries]` of `bin/DACOM.INI`. `freelancer.exe`, `Server.dll`, `Content.dll`, `rpclocal.dll`, `RemoteClient.dll` and `FLServer.exe` link `Common.lib` through an ordinary import. The original exports about 3860 names, and the exe uses about 830 of them.
- Free functions are `__cdecl` and class methods are `__thiscall`. DACOM `__stdcall` is not used here.
- The public interface is in flat headers `src/include/common_<subsystem>.h` (`COMMON_API`). Declarations that are shared only between several translation units of one subsystem are in `common_<subsystem>_internal.h`, next to those files in the subdirectory of `src/Common/`.
- The port does not reproduce the VC6 STL layouts or the heap of the original. Containers are modern. Field offsets are kept wherever other modules read them, and `static_assert` checks them. Offsets that lie after a container are correct only with the `std::` size in Debug and with `_ITERATOR_DEBUG_LEVEL=1` in Release (see `src/Directory.Build.targets`).
- `DllMain` initialises nothing (`DisableThreadLibraryCalls`). The real startup is the calls `Async::Startup`, `Timing::init`, `DataConfig::startup` and `PhySys::Startup` from the exe or Server.

## Source layout

There is one translation unit per class of the original, or a small group that the original keeps in one `.cpp`. The files are grouped in subdirectories of `src/Common/`: `Core`, `Ini`, `Text`, `Archetypes`, `Bases`, `Universe`, `Reputation`, `Objects`, `Equipment`, `Physics` and `AI` (with `AI/Behaviors` and `AI/Ideas`). The table below names files without the subdirectory.

| Subsystem | `src/Common/` files |
|---|---|
| Time, async, heap, errors | `common_timing`, `common_async`, `common_heap`, `common_errorhandler`, `common_constants` (`ReadConstants`), `common_misc` (paths, `SinglePlayer`, math, `DllMain`), `common_dacom_stricmp`, `msvcrt_atof` |
| IDs and INI | `common_id`, `common_ini`, `common_file`, `common_textfile` (`FileMap`, `LineParser32`, `TextFile32`), `common_stringcache`, `common_fmtstr` |
| Data loading | `common_dataconfig`, `common_archetypeloader`, `common_goodinfo`, `common_loadout`, `common_equipdesc`, `common_basedata`, `common_baseproperties`, `common_roomdata`, `common_roominfo`, `common_thornscript` (the Thorn glue of rooms), `common_scriptbehavior` (a base character behaviour record), `common_flashlightsetinfo` (all in `Bases`), `common_universe*`, `common_zone`, `common_zone_cull`, `common_reputation`, `common_vibe`, `common_solarreps`, `common_costume` (the last four in `Reputation`), `common_fuses`, `common_petaldb`, `common_weaponmoddb`, `common_newchar`, `common_rtcslider`, `common_pubstategraph` |
| Archetypes | `common_archetype`, `common_archetype_ships/_equipment/_weapons/_misc`, `common_phyarch` |
| Objects | `common_cobject`, `common_engineobject`, `common_csimple`, `common_ceqobj`, `common_cship`, `common_csolar`, `common_cloot`, `common_cmine`, `common_cprojectile`, `common_cattachment`, `common_carchgroup`, `common_casteroid*`, `common_hierarchy` (instance hierarchy and `HardpointSummary`) |
| Equipment | `common_cequip` (`CEquip`, manager, traversal) and one file per class: `common_ce*.cpp`, `common_cattachedequip`, `common_tractorarm`, `common_csteering`, `common_laneaction`, `common_launchaction`, `common_damagelist`, `common_subobjectid` |
| Physics | `common_physys*`, `common_physicalsystem`, `common_phycontroller`, `common_phycollisionstate`, `common_animdb`, `common_csys`, `common_spatial`, `common_crspline`, `common_controllergolem`, `common_phantom`, `common_sphereintruder`; IVP is in `src/IVP/` |
| AI and the `pub::` interface | `common_behavior*`, `common_*behavior.cpp`, `common_*idea.cpp`, `common_ai*`, `common_aitargetlist` (also the `FAiTarget` record), `common_sysmgr_formationleader`, `common_obstacleavoidance`, `common_thrustmanager`, `common_systemmanager*`, `common_sysmgr_*`, `common_targetmanager`, `common_repairmanager`, `common_pathfind`, `common_aisteer`, `common_personality` and `common_directiveops` (the `pub::AI` structures and operations), `common_iobjinspectimpl`, `common_actiondb` |
| Text and RDL | `common_rect`, `common_textrender`, `common_rdlnodes`, `common_renderdisplaylist`, `common_rdlio` |
| Network-related | `common_marshalbuffer`, `common_statemachine`, `common_watchable` (`Watchable`, `BaseWatcher`, `CommReferrable`), `common_mpcritsec`, `common_playeraccount`, `common_exclusionzone`, `common_deadreckonedvector`, `common_remotephysics`, `common_tradeoffer` |

## Data loading: `DataConfig`

`DataConfig::startup(iniPath, ICliObjFactory*, ProgressCB*)` opens `freelancer.ini` and its `[Data]` section, and calls a loader for every key.

- **The load order is the order of the lines in the INI.** The dispatcher is a chain of `is_value` tests, which are case-insensitive. The original puts `solar` before `universe` because `Universe` looks at the `OBJECT_TYPE` of solars.
- A return value of `0` is success. `1` means that `ProgressCB` asked to abort the loading.
- A repeated `startup` only increments the reference count.
- `ProgressCB` is called for every `[Data]` value before the dispatcher. The client uses it to load `HUD=`, fonts and sounds, which Common does not know. The client passes an `ICliObjFactory`. Server passes `nullptr`.
- After a successful `open`, `AI\state_graph.db` is always loaded.

| `[Data]` key | Loader | Note |
|---|---|---|
| `universe` | `Universe::Startup` | relative path, `GetFileSysPath` inside |
| `constants` | `ReadConstants` | same |
| `equipment`, `solar`, `ships`, `asteroids`, `explosions` | `Archetype::LoadEquipment/LoadSolar/LoadShips/LoadAsteroids/LoadSimples` | several files per key; zero new records is a warning and does not abort |
| `loadouts` | `Loadout::Load` | |
| `bodyparts`, `costumes` | `LoadBodypartDescriptions`, `LoadCostumeDescriptions` | |
| `bases` | `BaseDataList_load` | key without a file: walks the `Universe` bases |
| `goods`, `markets` | `GoodList_load`, `BaseDataList_load_market_data` | |
| `PetalDB` | `PetalDB_load` | |
| `Groups` | `Reputation::Startup` | |
| `fuses` | `FuseDB::AddFuseINIFile` | only remembers the path |
| `WeaponModDB` | loading of `[WeaponType]` | |
| `NewCharDB`, `RtcSlider` | `NewChar::TheDB->Load`, `RtcSlider::load` | |

DataConfig ignores the other keys (`fonts`, `sounds`, `voices`, `effects`, `HUD`, and so on). `shutdown` runs in the reverse order: state graph, loadouts, archetypes, explosions, costumes, goods, Petal, bases, universe, reputation, fuse, WeaponMod, NewChar.

## Identifiers

- **`CreateID(nickname)`** is the main nickname hash. `CFLIDMaker` (a singleton, `m_pTheMaker`) builds a table of 256 words when first used. It computes a CRC-16-IBM extended to 30 bits (32-bit register, width 30, polynomial `0x8005`, reflect-in). The result is then byte-swapped, shifted and given the high bit: `id | 0x80000000`. The nickname is lower-cased (ASCII only in the port). Examples: `li_elite` gives `0xB746B147`, `Li01` gives `0x83A78E4F`, `ge_fighter` gives `0x80410B80`, `player` gives `0x8ABCE14E`, the empty string gives `0x80000000`, and `nullptr` gives `0`. Dynamic object IDs (`AllocateObjectID`) use 30 bits (`& 0x3FFFFFFF`).
- `DACOM_CRC::GetCRC32` (dacom.dll) is a different hash. It is used only for archetypes and hardpoints.
- **`MakeId(name)`** is the 16-bit faction hash: CRC-16-CCITT (`0x1021`, initial value `0xFFFF`) over the lower-cased string, up to 127 bytes. `Reputation` uses it. `MakeLocationID(base, name)` is `CreateID("%X_%s")`.
- `ID_String` is a single `unsigned` (0 means empty). `get_string` does not reverse the hash. It returns `0x<hex>` from a rotating buffer of 4 strings.

## INI: `INI_Reader`, `FileMap`, BINI

`INI_Reader` reads text INI and binary INI (`'BINI'`, 12-byte header). A BINI parameter is a type plus 4 bytes: 0 byte, 1 int32, 2 float, 3 offset in the string table. `open` detects the format by itself. `open_memory` always treats the buffer as text.

- Section and key names are compared case-insensitively.
- The parameters of a value are a comma-separated list (`get_value_string(i)`). `is_value_empty(i)` checks for an empty parameter.
- The pointer from `get_value_string` is valid only until the next `read_value()`. Loaders must copy strings at once. Costumes and rooms failed because of this.
- The original writes into several 0x100-byte buffers without bounds. The port keeps whole strings and truncates only beyond large limits (see the comments on the buffers in `src/Common/Ini/common_ini.cpp`).
- The field layout of `INI_Reader` is that of the original: the text half at `+0`, the BINI half at `+0x1428`, the format flag at `+0x1564`. The sizes differ.

## File system and paths

`GetFileSysPath(dest, relOrAbs, IFileSystem*)` works like this:

- `nullptr` gives an empty string.
- A path that starts with `\` or with `X:` is copied as it is. `/` does not make a path absolute.
- Otherwise the file system root is taken through slot `+0x84` (`GetFileSysPath(char*, unsigned)`) and joined with `_makepath`. The root is `DALib::g_Data`, unless another one is passed.

Related functions:

- `GetFullFilename`.
- `GetUserDataPath` (`Documents\My Games\Freelancer`).
- `GetUserLocalDataPath` (`%LOCALAPPDATA%\Freelancer`).
- `GetScreenShotPath` (`Pictures\FreelancerShots`).
- `DAEngine_create_filesystem`, `release_filesystem` and `open_filesystem` (a child `IFileSystem` of `Data`; for `.utf` and `.ale` the DOS implementation hands the file over to the UTF implementation).

## Archetypes

See [common_archetype.md](common_archetype.md) for details. In short:

- `Archetype::Load*` parse the INI into `ArchDB` databases keyed by `CreateID(nickname)`.
- Every object gets a client companion (`ICliObj`) from `ICliObjFactory`.
- The mesh is loaded later through `Root::load`.
- The `.sur` file next to the mesh holds the physical parts (`PhyArch`): `"vers"`/float 2.0, then for each part an id and the chunks `surf` (IVP shell), `exts` (min/max), `!fxd` and `hpid` (hardpoint list).

## Goods, loadouts, bases, markets, constants

- **Goods** (`[Good]`): `GoodInfo` is keyed by `CreateID(nickname)` and `ArchId`. The categories are `Commodity`, `Equipment`, `ShipHull` and `Ship`. The keys are the prices (`price`, `good_*`/`bad_*`), `hull`, `addon` (`low|mid|high`), `combinable`, `free_ammo` and `ids_name`/`ids_info`. A duplicate nickname aborts the block.
- **Loadouts** (`[Loadout]`): `nickname`, `equip` (equipment on a hardpoint) and `cargo` (arch, count, hardpoint). The `EquipDesc` instance identifiers (0x20 bytes) are issued starting from `0x21`. Combinable cargo is summed.
- **Bases and markets**: `BaseDataList` is built by walking the `Universe` bases. The sections `[Base]`/`[BaseInfo]` hold `start_room`, `price_variance` and `ship_repair_cost` (default 0.33). `[Room]` holds `nickname` and `file`; the room ID is `CreateID("%X_%s")` of the base ID. The market is `[BaseGood]` (`base`, parameters 0–6). A record with default values is skipped.
- **Constants** (`ReadConstants`): the sections `Constants`, `EngineEquipConsts`, `ShieldEquipConsts`, `ThrusterEquipConsts`, `PhySysConsts`, `CommConsts` and `CollisionConsts` (`damage`, `max_impact_speed`). An unknown key gives the warning "Unknown Constant definition".

## Universe

`Universe::Startup(universe.ini)` creates a child file system on the directory of `universe.ini` (via `DALib::g_Dacom`). It reads these sections:

- `[Time]`: `seconds_per_day` sets `DaysPerSecond`.
- `[Base]`: `nickname`, `file`, `system`, `strid_name`, `BGCS_base_run_by`, `ship_*`, `terrain_*`, `autosave_forbidden`.
- `[System]`: `nickname`, `file`, `pos`/`real_pos`, `NavMapScale`, `visit`, `msg_id_prefix`, `strid_name`, `ids_info`.

For every system, its `file=` is opened (relative to the universe directory). It holds these sections:

- `[Zone]`: `nickname`, `pos`, `rotate`, `shape` (sphere, ellipsoid, box, cylinder, ring or mesh), `size`, `edge_fraction`, `property_flags`, `drag_modifier`, `damage`, `interference`, `music`, `spacedust`, `path_label`, `visit`, `ids_name`/`ids_info`.
- `[Object]`: `nickname`, `archetype`, `pos`, `base`, `dock_with`, `goto`, `reputation`, `next_ring`/`prev_ring`, `star`, `visit`.

`goto` puts the object into the gate map (`get_gate_system`). The gate type is taken from the `OBJECT_TYPE` of the solar archetype. The zones of a system are gathered into a BSP partition (`ISpatialPartition`, `common_spatial.cpp`, built in `SYSTEM::BuildZoneTree`).

Queries: `get_system`, `get_base`, `get_zone` (+`_id`), `GetFirst/NextSystem/Base`, `first_zone/next_zone`.

## Reputation, costumes

- **Reputation** (`Groups = InitialWorld.ini`): the file has `[Group]` sections. The group key is `MakeId(nickname)` (`TString<16>`), followed by `ids_name`, `ids_info` and `ids_short_name`. The relations `rep = float, nickname` are not read by `Startup`. `Reputation::LoadFeelings` reads them, and Server calls it when it loads a world or save. The relation of a group to itself is always 1.0. `IsStoryFaction` is a fixed list `fc_ln_grp … fc_uk_grp`. `CleanUpDatabases` frees the dynamic `Reputation::Vibe` records (stride 0x90).
- **Costumes**: `bodyparts.ini` has the types `Body/Head/LeftHand/RightHand`, `[Skeleton] sex` and `[Accessory]`. `costumes.ini` has `[Costume]` with `nickname`, parts and `accessory`. The shared `Costume` stores IDs in the order head, body, lefthand, righthand. The internal maps and `costume::Parts` use body, head, lefthand, righthand. At the boundary the first two are swapped. Server, Content and the client follow the same rule.

## Rooms and bases

`RoomData` reads the room INI when first used (`load()` runs once). The sections are `[Room]`/`[Room_Info]`, `[Camera]`, `[Sound]`, `[CharacterPlacement]`, `[PlayerShipPlacement]`, `[ForSaleShipPlacement]`, `[Hotspot]` and `[FlashlightSet]`.

The set of room objects comes from the Thorn scene (`set_script`). The entity types are COMPOUND=1, DEFORMABLE=2, CAMERA=3, LIGHT=5 and SETPOINT=7. A setpoint name has the form `zs|zg _ pc|npc|rpc|none _ segment _ zone [_ suffix]`, for example `zs_pc_MainHall_00_Desk`.

Old sections and keys (`mesh`, `background_script*`, `[Light]`, `[Fog]`, and others) are accepted with a warning.

`ThornScriptLoad` obtains an `IScriptEngine` by `"1.11_IScriptEngine"`. This is the only IID that Common requests itself. `HardpointSummary` uses `DALib::g_Engine` slots to list the hardpoints of a compound mesh.

## Fuse, Petal, WeaponMod

- **FuseDB**: Common holds only the base classes `Fuse` and `FuseAction` and a list of paths (`m_FuseINIFiles`). The fuse files themselves are read by the client (`client_fuse.*`) and by Server.
- **PetalDB** (`[ObjectTable]`): the value name decides the category (`room`=0, `cart`=5, `prop`=6). Parameter 0 is the nickname, parameter 1 the mesh, and up to 16 more follow. `PetalInterfaceDatabase::get_category` accepts the case-sensitive names `Room/Spaceship/Solar/Asteroid/Equipment/Equipment Cart/Prop`.
- **WeaponModDB** (`[WeaponType]`): `nickname`, then `shield_mod = shield_nick, float`. A lookup that finds nothing returns 1.0.

## NewChar, RtcSlider, StateGraph

- **NewCharDB** (`NewChar::TheDB`): the sections are `[Faction]` (`nickname`, `rep_group`, `base`, `package`, `pilot`), `[Package]` (`nickname`, `strid_name/desc`, `ship`, `loadout`, `money`) and `[Pilot]` (`nickname`, `body`, `comm`, `*.anim`, `voice`, `thumb`). There are four maps keyed by `CreateID`. On a duplicate the first entry is kept. `Server.dll` uses it to create a character from the `NewCharacter.fl` template, and the client uses it on the selection screen.
- **RtcSlider** (`[RtcSlider]`): `set = name, threshold` and `set_less`. `is_enabled(name)` compares the threshold with the slider. `get_fps_cap` returns 20, 30 or 200, depending on `fps_20_cap` and `fps_30_cap`.
- **`pub::StateGraph`** (`AI\state_graph.db`, text): the number of graphs, then the number of behaviours (must be 21), then per record a name, a type (`LEADER` or `ESCORT`) and a 21×21 matrix.

## Text and RDL

`FmtStr` is a linked list of values with type tags. A `flatten/unflatten` format carries it over the network. The tags are:

| Tag | Content |
|---|---|
| 0x21 | nested `FmtStr` |
| 0x4E | block of 5 dwords |
| 0x42 | base |
| 0x46 | group |
| 0x47 | good |
| 0x49 | installation |
| 0x4C | loot |
| 0x4F | object |
| 0x52 | reputation instance |
| 0x53 | system |
| 0x5A | zone |
| 0x64 | int |
| 0x73 | string |

`RenderDisplayList` is a list of `RDLNode` nodes (`TextNode`, `TRANode`, `PositionNode`, `JustifyNode`, `ImageNode`, `StyleNode`, `ClipNode`, `RDLRefNode`, and others). They are executed on `TextRenderContext` and `DeviceTRC` (GDI). The styles are the `StyleCollection` registry. `BinaryRDLReader/Writer` and `XMLReader/Writer` are abstract interfaces.

## Parsing and matrix helpers

- **`ParseGUID`** (`0631b9c3..0631bb64`, `src/Common/Core/common_misc.cpp`) parses the text form of a GUID. It returns NULL when the result equals the null GUID. At `0631b9c3` and `0631bb4d` the original compares the result with 16 zero bytes (`DAT_06401750`, `CMPSD.REPE`, then `SETZ`/`DEC`/`AND`), and the port does the same (`kNullGuidText`). Data1 is kept at `[S+0x18]`, Data2 at `[S+0x14]`, Data4 at `[S+0xc..0x13]` and the pair buffer at `[S+8]`. The `strcpy` of the rest of the string into the stack buffer at `[S+0x1c]` (`0631b9e7`) is not ported. See the safety fix in [deviations.md](../deviations.md).
- **`ValueNum`** (`0631bee0`) converts with `MsvcrtAtof` (`src/Common/Core/msvcrt_atof.cpp`), a decimal emulation of MSVCRT `atof`. `"0x10"` gives 0, as in the original.
- **`RotateMatrix`** (`src/Common/Physics/common_csys.cpp`, `06303fe0`) goes through the math engine.

## Objects and equipment

The class hierarchy:

- `CObject` (a pool per class, `Alloc/Find`) → `CSimple` → `CEqObj` → `CShip` and `CSolar`.
- `CProjectile` → `CMunition`, `CGuided`, `CBeam`, `CMine`, `CCounterMeasure`.
- `CLoot` and `CAsteroid`.

`EngineObject` ties an object to an engine instance (EngBase).

Equipment: `CEquip` → `CInternalEquip` (power, engine, scanner, armour, tradelane) and `CExternalEquip` → `CAttachedEquip` (`CELauncher` → `CEGun`, `CEShieldGenerator`, `CEThruster`, `CECargoPod`, and others).

- `CAttachedEquip::Connect` chooses `CNonPhysAttachment` (the hardpoint is in the parent's list) or `CPhysAttachment` (a physical body on IVP).
- `CEquipManager::Traverse` walks equipment by a type mask: external first, then internal.
- `Reputation::Vibe` defines the directed relation between objects. The relation of A to B and of B to A may differ. The HUD and `USER_CLOSEST_ENEMY` use the relation of the contact to the player.
- Scanner: `CSimple::ZoneImmersion` stores the immersion in a zone. `get_scanner_interference()` returns the resulting interference, with the zone coefficient and an upper limit. The scanner range, the radar and the HUD use it.

## AI and the `pub::` interface

`IBehaviorManager` (behaviours, ideas, `SystemManager`) and `pub::AI::*` (the `Personality` structures, the `Directive*Op` operations, `ContentCallback` and `DirectiveCallback`) are shared by Common, Server and Content. They are declared in `src/include/common_pubai.h` (the umbrella of `common_pubtypes.h`, `common_personality.h` and `common_directiveops.h`) and in `common_behaviormanager.h`.

Content supplies its own `ContentCallback` (see [content.md](content.md)). Server calls `set_content_callback` from `pub::AI::SubmitState`.

## Network-related code and miscellaneous

Common has no transport. The transport is in `rpclocal`, `RemoteClient` and `Server`. Common contains:

- `MarshalBuffer`: a serialisation buffer of 0x18 bytes with put and get for primitives, strings, `FmtStr` and costumes.
- `StateMachine*` and `MessageHandler`: a two-state machine and a message router on `IMessageRouter`.
- `Watchable` and `BaseWatcher`.
- `MPCritSec`.
- `CPlayerAccount`: an MD5 account key in the registry.
- `Exclusion::*ZoneMgr`: the exclusion zones of asteroids and nebulae.
- `CDeadReckonedVector` and `CRemotePhysicsSimulation`.

`SinglePlayer()` is a flag whose initial value is "single player". `SetMultiPlayer(bool)` clears it.

`Timing::*` is a QPC clock (`read`, `seconds`, global time). `Timing::Delta` is the frame delta (0x28 bytes, no vtable). When QPC and `GetTickCount` differ by more than 50 ms, `GetTickCount` is used.

## Known gaps

- Physics: IVP is ported in `src/IVP`. No part of it is marked as unported in the sources (see [common_physys.md](common_physys.md)).
- The deliberate differences in behaviour from the original are in [deviations.md](../deviations.md). Defects of the original that the port corrects are in [retail_bugs_fixed.md](../retail_bugs_fixed.md), and those it keeps in [retail_bugs_kept.md](../retail_bugs_kept.md).
