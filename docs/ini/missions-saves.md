# Save-game sections written and read by Content.dll (story, missions, player state)

When the player saves in single player, the `Story` controller, the active story mission, the mission object, the random-mission controller and the Content player state each append their own sections to the `.fl` save file; on load the same classes re-read them. This document lists the sections, keys and their exact formats as the code writes and reads them. The surrounding save-file container and the sections written by the server/common layer (`[Player]`, `[Group]`, `[Time]`, ...) are described in [saves-and-initial-world.md](saves-and-initial-world.md).

## File location / how it is found

The `.fl` save game is INI text in the user's save directory (see [saves-and-initial-world.md](saves-and-initial-world.md)); it is passed to the controllers as a `FILE*` on save (message `PlayerSave`, only when `pub::SinglePlayer()` is true) and as an open, rewindable `INI_Reader*` on load (message `PlayerLoad`). Each loader first remembers the reader state (`get_state`), rewinds (`reset`), scans the whole file, and restores the state afterwards, so section order in the file does not matter to them. Parsing is by `INI_Reader` (see [parsers.md](parsers.md)).


## `[StoryInfo]`

Written and read by the `Story` controller ([Story.cpp:330](../../src/Content/Missions/Story.cpp#L330), [Story.cpp:345](../../src/Content/Missions/Story.cpp#L345)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `ship_bought` | 0 | bool (`true`/`false`) | false | The player has bought a new ship (reputation hack flag). | [L398](../../src/Content/Missions/Story.cpp#L398) |
| `Mission` | 0: controller name<br>1: path (only `GenericMission`) | str | `No_Mission` | Name of the story mission controller to create on load: `Mission_01a`, `Mission_01b`, `Mission_02` .. `Mission_13`, `GenericMission`, or `No_Mission` (no mission). For `GenericMission` value 1 is the mission script path (see [missions.md](missions.md#file-location--how-it-is-found)). **The writer emits only value 0**, so a saved `GenericMission` loses its path. The name is not validated; an unknown name creates no controller. | [L362](../../src/Content/Missions/Story.cpp#L362) |
| `MissionNum` | 0: story stage number | int | 0 | Current story stage (0..42; see [stage names](missions-support.md#story-stage-names)). Triggers sending the `PlayerLoad` and `MissionStart` messages to the story mission. Written only if a mission is active or the stage is not 0. | [L376](../../src/Content/Missions/Story.cpp#L376) |
| `delta_worth` | 0 | float | -1.0 | Cash+asset worth needed before the next story mission starts (`-1` = none). | [L393](../../src/Content/Missions/Story.cpp#L393) |
| `debug` | 0 | bool | false | Story debug flag. | [L402](../../src/Content/Missions/Story.cpp#L402) |

Written format: `[StoryInfo]`, `ship_bought = true|false`, optional `Mission = <name>`, `MissionNum = <n>`, `delta_worth = <float>`, then `debug = 0|1`.

## `[Mission01aSave]`, `[Mission01bSave]`

Only these two story missions write a section of their own ([StoryMissions.cpp:139](../../src/Content/Missions/StoryMissions.cpp#L139), [StoryMissions.cpp:247](../../src/Content/Missions/StoryMissions.cpp#L247)); the other missions rely on `[MissionState]`.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `MissionStateNum` | 0 | int | - | The mission's state (`FAIL`/`SUCCEED`/`NO_STATE` codes). In `Mission_01a` it is written only after the player entered the first base and, on load, sets the current and previous state and re-sends objectives unless it is 3. In `Mission_01b` it is read after the script re-creates the post-acceptance state. | [Mission01a L159](../../src/Content/Missions/StoryMissions.cpp#L159), [Mission01b L287](../../src/Content/Missions/StoryMissions.cpp#L287) |

## `[mPlayer]`

Content player state ([PlayerState.cpp:260](../../src/Content/Core/PlayerState.cpp#L260) writes, [PlayerStateLoad.cpp:290](../../src/Content/Core/PlayerStateLoad.cpp#L290) reads).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `locked_gate` | 0: gate id | uint | none | Registers a gate lock for this player (repeatable). | [PlayerStateLoad.cpp:294](../../src/Content/Core/PlayerStateLoad.cpp#L294) |
| `vnpc` | 0..3 | uint | none | A virtual NPC record `base id, npc id, ?, ?` (read as four unsigned numbers; the writer appends `; <base nickname>, <npc name>` as a comment after the numbers). | [PlayerStateLoad.cpp:299](../../src/Content/Core/PlayerStateLoad.cpp#L299) |
| `rumor` | 0, 1 | uint | none | A rumor the player has heard: two unsigned numbers (roles not named in the source). | [PlayerStateLoad.cpp:328](../../src/Content/Core/PlayerStateLoad.cpp#L328) |
| `can_dock` | 0 | bool | per-state default | Player docking allowed (`Act_PlayerCanDock`). | [PlayerStateLoad.cpp:308](../../src/Content/Core/PlayerStateLoad.cpp#L308) |
| `dock_exception` | 0: object id | uint | none | Exception to `can_dock` (repeatable). | [PlayerStateLoad.cpp:312](../../src/Content/Core/PlayerStateLoad.cpp#L312) |
| `can_tl` | 0 | bool | per-state default | Trade lanes allowed (`Act_PlayerCanTradelane`). | [PlayerStateLoad.cpp:317](../../src/Content/Core/PlayerStateLoad.cpp#L317) |
| `tlr_exception` | 0, 1: ring ids | uint | none | Exception pair (repeatable). | [PlayerStateLoad.cpp:321](../../src/Content/Core/PlayerStateLoad.cpp#L321) |
| `ship_type_killed` | 0: ship type id, 1: count | uint, int | none | Kill statistic per ship archetype (repeatable). | [PlayerStateLoad.cpp:72](../../src/Content/Core/PlayerStateLoad.cpp#L72) |
| `rm_completed` / `rm_aborted` / `rm_failed` | 0: random-mission type (0..255), 1: count | uchar, int | none | Random-mission statistics per mission type (repeatable). | [PlayerStateLoad.cpp:79](../../src/Content/Core/PlayerStateLoad.cpp#L79) |
| `total_cash_earned` | 0 | float | 0 | Statistic. | [PlayerStateLoad.cpp:100](../../src/Content/Core/PlayerStateLoad.cpp#L100) |
| `total_time_played` | 0 | float | 0 | Statistic (seconds). | [PlayerStateLoad.cpp:105](../../src/Content/Core/PlayerStateLoad.cpp#L105) |
| `sys_visited` / `base_visited` / `holes_visited` | 0: id | uint | none | Visited system / base / jump hole ids; duplicates are ignored (repeatable). | [PlayerStateLoad.cpp:110](../../src/Content/Core/PlayerStateLoad.cpp#L110) |

Unknown keys of `[mPlayer]` are handed to the statistics reader and ignored. After loading, the player rank and "money needed for next rank" are recalculated from the toughness table ([missions-support.md](missions-support.md#ptoughini)).

## `[locked_gates]`

Written by `SaveContentGateLocks` and read by `LoadContentGateLocks` ([SpaceSupport.cpp:1277](../../src/Content/SpaceSupport/SpaceSupport.cpp#L1277), [SpaceSupport.cpp:1254](../../src/Content/SpaceSupport/SpaceSupport.cpp#L1254)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `locked_gate` | 0: gate id | uint | none | Gate locked for everybody (registered for player 0). | [L1262](../../src/Content/SpaceSupport/SpaceSupport.cpp#L1262) |
| `npc_locked_gate` | 0: gate id | uint | none | Gate locked for NPCs. | [L1267](../../src/Content/SpaceSupport/SpaceSupport.cpp#L1267) |

The section is only written when at least one lock exists.

## `[MissionState]` and the script's state

Written by `FMissionScript::SaveMissionState` ([MissionScript.cpp:1555](../../src/Content/Missions/MissionScript.cpp#L1555)) between `[MissionState]` and `[BStoryMissionDone]` ([MissionScript.cpp:969](../../src/Content/Missions/MissionScript.cpp#L969)); read by `LoadMissionState` ([MissionScript.cpp:1606](../../src/Content/Missions/MissionScript.cpp#L1606)). The loader stops at the `[BStoryMissionDone]` header. All keys are in the one `[MissionState]` section.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `mission_accepted` | 0 | bool/int (`1`/`0` written) | - | Whether the player has this mission as his live mission; `true` on load re-joins the mission as a group and notifies the story. | [L1658](../../src/Content/Missions/MissionScript.cpp#L1658) |
| `att_clamp` | 0 | bool (`true`/`false`) | - | Random-population attack clamp. | [L1672](../../src/Content/Missions/MissionScript.cpp#L1672) |
| `tradelane_attacks` | 0 | bool | - | Trade-lane attacks enabled. | [L1678](../../src/Content/Missions/MissionScript.cpp#L1678) |
| `scan_clamp` | 0 | bool | - | Scan clamp. | [L1683](../../src/Content/Missions/MissionScript.cpp#L1683) |
| `gcs_clamp` | 0 | bool | - | GCS clamp. | [L1688](../../src/Content/Missions/MissionScript.cpp#L1688) |
| `random_pop` | 0 | bool | - | Random population enabled. | [L1693](../../src/Content/Missions/MissionScript.cpp#L1693) |
| `hostile_clamp` | 0 | bool | - | Hostile clamp (written with a trailing space: `hostile_clamp = false `). | [L1698](../../src/Content/Missions/MissionScript.cpp#L1698) |
| `msn_offer` | 0: string id | int | - | Mission offer text id; applied only when non-zero. | [L1705](../../src/Content/Missions/MissionScript.cpp#L1705) |
| `msn_title` | 0: string id | int | - | Mission title text id; applied only when non-zero. | [L1710](../../src/Content/Missions/MissionScript.cpp#L1710) |
| `nnpath` | 0: travel string id, 1: target string id, 2,3,4: x,y,z, 5: label, 6: system id | int, int, float, str, uint | - | The active NN path (`Act_NNPath`); written only while active. Hides all objectives when read. Value 5 is applied when non-empty. | [L1715](../../src/Content/Missions/MissionScript.cpp#L1715) |
| `rtc` | 0: script path, 1: repeatable | str (127), bool | - | An RTC script that was running; on load the first `rtc` line releases the scripts started by the mission constructor, then each line is queued as a not-yet-started script with its repeatable flag. One line is written per unfinished script. | [L1620](../../src/Content/Missions/MissionScript.cpp#L1620) |
| `ambi_scene` | 0: path, 1: room id, 2: base id | str, uint, uint | - | An ambient scene started by `Act_AddAmbient`. | [L1635](../../src/Content/Missions/MissionScript.cpp#L1635) |
| `friendly_fire_excused` | 0: label | str (47) | - | A label from `Act_DisableFriendlyFire` (repeatable). | [L1651](../../src/Content/Missions/MissionScript.cpp#L1651) |
| `story_cue` | - | int | - | **Written but never read**: the loader has no handler for it. | [L1592](../../src/Content/Missions/MissionScript.cpp#L1592) |

The `[MissionState]` loader also collects the `[NNObjective]` sections that follow it (only after a `[MissionState]` header was seen), clearing the objective list first; their grammar is the same as in mission scripts ([missions.md](missions.md#nnobjective)) with numeric `nickname`/`state`.

### `[TriggerSave]`

One section per active trigger, or a single section when `Act_Save` is pending. Written at [MissionScript.cpp:1574](../../src/Content/Missions/MissionScript.cpp#L1574) and [L1597](../../src/Content/Missions/MissionScript.cpp#L1597); read at [L1734](../../src/Content/Missions/MissionScript.cpp#L1734).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `trigger` | 0: trigger id (numeric `CreateID`) | uint | - | The trigger that was active. The first `trigger` line of the file discards the script's initial active-trigger set; each one is then activated after the load. Following lines (in the same section) are handed to that trigger's condition `Load` function. | [L1738](../../src/Content/Missions/MissionScript.cpp#L1738) |
| *condition state* | see [missions-conditions.md](missions-conditions.md) | | | One line written by the active condition: `Cnd_Timer = <elapsed>`, `Cnd_Destroyed = <count>`, `Cnd_DistShip = <timer>, <distance>`, `Cnd_DistVec = ...`, `Cnd_DistVecLbl = <timer>`, `Cnd_LootAcquired = <count>`, `Cnd_ProjHit = <count>`, `Cnd_ProjHitShipToLbl = <count>`, `Cnd_TetherBroke = <a>, <b>`, `Cnd_NPCSystemEnter = <label>,<id>, ...`, `Cnd_NPCSystemExit = ...`. Conditions not listed write nothing. | |

The `trigger` value is read three times with `get_value_int(0)` (each read parses the same string); a numeric id above `INT_MAX` is therefore read through the MSVCRT-compatible `atoi`.

## Mission object sections (ships, solars, vibes)

`FMissionObject::SaveMission` ([MissionSave.cpp:678](../../src/Content/Missions/MissionSave.cpp#L678)) writes a snapshot of the live mission; `LoadMissionSave` ([MissionSave.cpp:853](../../src/Content/Missions/MissionSave.cpp#L853)) recreates the respawn tables from it. For every ship the writer emits first an optional `[MetaBehavior]` (the guide's source line, written verbatim as a format string) or `[MObjective]` (the directives' source lines, see [missions-objlist.md](missions-objlist.md)), then `[MsnShipSave]`; per group `[MsnWingSave]`; per random-encounter group `[MsnRandEncSave]`.

| Section | Key / entry | Values | Type | Meaning | Source |
|---|---|---|---|---|---|
| `[MsnShipSave]` | `nickname` | 0 | str (47) | Ship name. | [L884](../../src/Content/Missions/MissionSave.cpp#L884) |
| | `npc` | 0: `[NPC]` id | uint | Character record id (numeric hash). | [L886](../../src/Content/Missions/MissionSave.cpp#L886) |
| | `random_name`, `jumper`, `original_jump_flag` | 0 | bool (`0`/`1`) | Flags. | [L888](../../src/Content/Missions/MissionSave.cpp#L888) |
| | `label` | 0: label id | int | One label hash per line (repeatable). | [L894](../../src/Content/Missions/MissionSave.cpp#L894) |
| | `ol_priority` | 0 | int | Directive priority. | [L896](../../src/Content/Missions/MissionSave.cpp#L896) |
| | `hit_pts` | 0 | int | Current hit points. | [L898](../../src/Content/Missions/MissionSave.cpp#L898) |
| | `radius` | 0 | float | Ship radius. | [L900](../../src/Content/Missions/MissionSave.cpp#L900) |
| `[MsnWingSave]` | `nickname` | 0 | str | Group name; takes the `[MsnShipSave]` sections that precede it. | [L987](../../src/Content/Missions/MissionSave.cpp#L987) |
| | `position` | 0,1,2 | float | Position (written when no arrival object). | [L991](../../src/Content/Missions/MissionSave.cpp#L991) |
| | `orientation` | 0..8 | float | 3x3 rotation matrix, row-major. | [L997](../../src/Content/Missions/MissionSave.cpp#L997) |
| | `arrival_obj` | 0 | uint | Arrival object id (written instead of position for jumpers still outside). | [L1001](../../src/Content/Missions/MissionSave.cpp#L1001) |
| | `formation` | 0 | uint | Formation id hash. | [L1005](../../src/Content/Missions/MissionSave.cpp#L1005) |
| | `ship` | 0 | str | Written (one per ship) but **not read** by the loader. | [L725](../../src/Content/Missions/MissionSave.cpp#L725) |
| `[MsnRandEncSave]` | `rand_enc_owner` | 0 | uint | Owning `[MsnRandEnc]` id. | [L923](../../src/Content/Missions/MissionSave.cpp#L923) |
| | `position`, `orientation`, `ol_priority`, `hit_pts` | as above | | Leader placement. | [L927](../../src/Content/Missions/MissionSave.cpp#L927) |
| | `num_ships` | 0 | int | Ship count in the group. | [L945](../../src/Content/Missions/MissionSave.cpp#L945) |
| | `ship_type` | 0...: class ids, then `END` | uint | Up to 32 ship class ids per line; reading stops at the first value that is exactly `END`. One line per choice. | [L949](../../src/Content/Missions/MissionSave.cpp#L949) |
| | `names` | 0...: names, then `END` | str (47) | Up to 32 ship names, terminated by `END`. | [L964](../../src/Content/Missions/MissionSave.cpp#L964) |
| `[MsnSolarSave]` | `solar_name` | 0 | str (47) | A spawned `[MsnSolar]` to respawn (repeatable). | [L1018](../../src/Content/Missions/MissionSave.cpp#L1018) |
| `[MarkObj]` | `name` | 0 | str (47) | An object marked by `Act_MarkObj` (repeatable). | [L1029](../../src/Content/Missions/MissionSave.cpp#L1029) |
| `[Invulnerables]` | `invulnerable` | 0: name, 1: duration, 2: flag | str, float, bool | Written `name, %f, 0|1`. | [L1041](../../src/Content/Missions/MissionSave.cpp#L1041) |
| `[Decloaked]` | `decloaked` | 0 | str (47) | A decloaked object name (written as `decloaked= name`). | [L1056](../../src/Content/Missions/MissionSave.cpp#L1056) |
| `[MsnVibeInfo]` | `vibe` | 0: name A or `empty`, 1: name B or `empty`, 2: rep A, 3: rep B, 4: attitude | str, str, int, int, float | One attitude relation between two parties; `empty` means the party is a reputation group (rep A / rep B) instead of an object. | [L1150](../../src/Content/Missions/MissionSave.cpp#L1150) |
| `[RandomEncounter]` | `nickname`, `enabled`, `encounter_type` and the encounter parameter keys | | | Written by `SaveRandEncs` as `nickname = <name>`, `enabled = <0|1>, <count>`, then the encounter parameter dump; read by `LoadRandEncsSave`: `enabled` updates every `[MsnRandEnc]` of that name (not the name `RandomMission`); `encounter_type` (`TL_Attack` / `SP_Attack`, case-sensitive here) creates a new encounter only for the nickname `RandomMission`. Parameter keys: see [ai-and-encounters.md](ai-and-encounters.md). | [L1074](../../src/Content/Missions/MissionSave.cpp#L1074) |
| `[NNObjective]` | as in mission scripts | | | Objectives, written by `SaveNNObjectives` at the end of `SaveMission` ([MissionObjective.cpp:630](../../src/Content/Missions/MissionObjective.cpp#L630)): `nickname = <numeric id>`, `type = <n>, <values>`, `state = <n>`, `hidden = 0|1`. | [MissionObjective.cpp:554](../../src/Content/Missions/MissionObjective.cpp#L554) |

## `[RandomMission]`

Written by the random-mission controller (`DestroyMission`) and read by the Content player state; see [random-missions.md](random-missions.md#randommission-save-section).
