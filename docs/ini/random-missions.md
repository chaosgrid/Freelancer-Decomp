# Random missions: tables and vignette generator (Content.dll)

Random ("computer generated") missions are built from a set of INI tables: difficulty and money curves, bonus loot, killable solars, solar formations, the weighted decision tree of mission "vignettes" with their texts and comm sequences, plus ship-class and rank tables. This document describes every key these files accept and the one save-game section the random-mission controller writes.

## File location / how it is found

* All paths are relative to the game Data directory (`[Freelancer] data path` from `freelancer.ini`, see [freelancer-ini.md](freelancer-ini.md)) and are opened with `OpenContentDataIni` ([DataPath.cpp:16](../../src/Game/Content/Core/DataPath.cpp#L16)).
* The seven files under `RandomMissions\` are read by the constructor of the global random-mission generator `FRandomMissionGenerator` ([RandomMissionGen.cpp:302](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L302)), which is a static object of `Content.dll` (built when the DLL loads). Each file is opened only if it exists; a missing file just leaves its table empty.
* `missions\shipclasses.ini`, the second pass over `ships\shiparch.ini` and `missions\RankDiff.ini` are read by `LoadContentGameTables` ([GameTables.cpp:36](../../src/Game/Content/Core/GameTables.cpp#L36)). The open result is not tested there either.
* Parsing is by `INI_Reader` (see [parsers.md](parsers.md)): case-insensitive keys and headers, repeated keys delivered in file order, positional comma-separated values. Types are as in [missions.md](missions.md#conventions-used-in-the-tables). Faction values are faction (reputation group) nicknames resolved with `pub::Reputation::GetReputationGroup`; archetypes with `pub::GetEquipmentID` / `pub::GetNicknameId`. An unknown name resolves to 0/-1 silently (not validated) unless a row below says otherwise.

| File | Header(s) | Reader |
|---|---|---|
| `RandomMissions\NpcRankToDiff.ini` | `[RankAndFormationSizeToDifficulty]` | [`LoadNpcRankToDifficulty`](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L166) |
| `RandomMissions\Diff2Money.ini` | `[Diff2Money]` | [generator ctor](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L320) |
| `RandomMissions\RMLootInfo.ini` | `[Global]`, `[RMBonusLoot]` | [`LoadRmLootInfo`](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L150) |
| `RandomMissions\SolarFormations.ini` | `[SolarFormation]` | [`LoadSolarFormations`](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L433) |
| `RandomMissions\KillableSolars.ini` | `[KillableSolar]` | [`LoadKillableSolars`](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L233) |
| `RandomMissions\VignetteCriticalLoot.ini` | `[critical_loot]` | [`LoadVignetteCriticalLoot`](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L428) |
| `RandomMissions\VignetteParams.ini` | `[DecisionNode]`, `[DocumentationNode]`, `[DataNode]` | [`FRandomMissionGenerator::Load`](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L389) |
| `missions\shipclasses.ini` | `[ShipClass]` | [`LoadShipClasses`](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L288) |
| `ships\shiparch.ini` (second pass) | `[Ship]` | [`LoadShipMissionProperties`](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L368) |
| `missions\RankDiff.ini` | `[RankDiffDB]` | [`LoadRankDifficulties`](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L49) |

## `NpcRankToDiff.ini`

Maps an NPC rank to a list of difficulty values (one per formation size).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `NPCRank` (in `[RankAndFormationSizeToDifficulty]`) | 0: NPC rank<br>1...: difficulty per formation size | int<br>float | - | Appends the values to the list of that rank (a rank that already has a list keeps it and the new values are **appended** after the old ones). Values are read until the first empty one. | [RandomMissionGen.cpp:174](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L174) |

## `Diff2Money.ini`

Maps a mission difficulty to a base reward.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `Diff2Money` (in `[Diff2Money]`) | 0: difficulty<br>1: money | float<br>int | - | One curve point. A duplicate difficulty keeps the first point. The reward for a difficulty is the linear interpolation between the neighbouring points, truncated, then rounded to "round" money: amounts over 100 keep their two leading digits and, when the leading digit is below 5, the third digit as 5 if it was 5 or more and as 0 otherwise (everything after it becomes 0). A difficulty above the last point, or below the first one, is not defined by the code (returns 0 above, interpolates from (0, 0) below). | [RandomMissionGen.cpp:320](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L320) |

## `RMLootInfo.ini`

Bonus loot dropped by random-mission NPCs.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `[Global]` `BonusLootDropChance` | 0 | float | 0 (also when the file is missing) | Chance that an NPC drops bonus loot; clamped to 0..1 (a value <= 0 or NaN gives 0, >= 1 gives 1). | [RandomMissionLoot.cpp:158](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L158) |
| `[RMBonusLoot]` `archetype` | 0: equipment nickname | str | 0 | Item dropped. | [L97](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L97) |
| `num_to_drop` | 0: min<br>1: max (optional) | int | 0, 0 | Quantity range; max defaults to min. | [L101](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L101) |
| `faction` | 0...: faction nicknames, or `all` | str | none | `all` (case-insensitive, checked on value 0 only) registers the record for every faction; otherwise each listed faction gets its own copy. **A section without `faction` is discarded**, because records are stored per faction. | [L109](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L109) |
| `difficulty_range` | 0: min<br>1: max | float | 0, 0 | The record is a candidate for mission difficulties inside the closed range. | [L127](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L127) |
| `weight` | 0 | int (read as `get_value_int`, stored as float) | 0 | Relative drop weight. The drop picks among the candidates (records of faction `all` plus the faction's own) proportionally to weight; if the weights sum to 0 nothing is picked. | [L132](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L132) |

## `SolarFormations.ini`

Named groups of solar objects (stations, defensive turrets, ...) placed around a battle.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `nickname` | 0 | id | 0 | Formation id; a duplicate keeps the first formation. | [RandomMissionDB.cpp:457](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L457) |
| `type` | 0 | str | -1 | One of `big_solar_formation` (0), `battle_background_formation` (1), `defensive_outpost_formation` (2), `loot_group_formation` (3); other words keep -1. | [L461](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L461) |
| `pos` | 0: `mandatory` or `optional`<br>1: solar type<br>2,3,4: x,y,z<br>5..8: quaternion W,X,Y,Z (optional) | str<br>str<br>float | - | One solar slot (repeatable, in order). Solar type is one of `big_solar` (0), `defensive_solar` (1), `killable_neutral` (2), `background_solar` (3). **An unknown word in value 0 or 1 silently reuses the value of the previous `pos` line** (the first line in the file starts with 0 / 0). The quaternion is normalised; without it the slot has identity orientation. | [L467](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L467) |

## `KillableSolars.ini`

Killable solar objects the generator may place, selected by faction, solar type, difficulty and the zone they are in.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `nickname` (in `[KillableSolar]`) | 0 | id | empty | Entry id. **Required**: an entry with no nickname is dropped. | [RandomMissionLoot.cpp:261](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L261) |
| `solar_type` | 0 | str | -1 | `big_solar`, `defensive_solar`, `killable_neutral`, `background_solar` (0-3). **Required** (an unset type drops the entry). | [L265](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L265) |
| `string_id` | 0 | int | 0 | Display name string id. | [L280](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L280) |
| `faction` | 0...: faction nicknames or `all` | str | none | Factions that may use this solar; `all` (case-insensitive, value 0) = any. **Required** (an empty list without `all` drops the entry). | [L284](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L284) |
| `archetype` | 0 | nick | 0 | Solar archetype. **Required** (0 drops the entry). | [L301](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L301) |
| `loadout` | 0 | str | 0 | Loadout. **Required**. | [L305](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L305) |
| `hitpoints` | 0: min<br>1: max (optional) | int | 0 | Hit-point range; max defaults to min. Must satisfy `0 < min <= max` or the entry is dropped; values above the archetype's maximum are replaced by that maximum. | [L309](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L309) |
| `difficulty` | 0: min<br>1: max | float | 0, 0 | Mission difficulty range; must satisfy `0 <= min <= max <= 100` or the entry is dropped. | [L318](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L318) |
| `only_allowed_in_zone_type` | 0...: `rock`, `debris`, `ice`, `lava`, `crystal` | str | 0 (any zone) | Restricts the entry to zones of these kinds (flags 0x40, 0x80, 0x100, 0x200, 0x800). A trailing `all` is compared but has no effect; unknown words are ignored. | [L323](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L323) |
| `pilot_choices` | 0 | int | 1 | Number of pilot variants. | [L342](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L342) |

A duplicate `nickname` keeps the first entry that passed validation.

## `VignetteCriticalLoot.ini`

Loot items that the player is asked to destroy, tractor or return.

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `faction` (in `[critical_loot]`) | 0...: faction nicknames, or `all` | str | none | Offering factions. | [RandomMissionLoot.cpp:451](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L451) |
| `archetype` | 0 | str | 0 | Loot item (`pub::GetEquipmentID`). | [L301](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L301) |
| `name` | 0: string id | int | 0 | Display name. | [L472](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L472) |
| `why_desired` | 0, 1: string ids | int | 0, 0 | Two texts explaining why the loot is wanted. | [L476](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L476) |
| `type` | 0...: `destroy`, `tractor`, `return` | str | none | Mission kinds the item may be used for (1, 2, 3); other words are ignored. | [L481](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L481) |

No validation is performed; incomplete records are kept as they are.

## `VignetteParams.ini` (the mission decision tree)

The generator builds a binary decision tree of "vignette" nodes. Each path from a leaf to the root decides the mission type, the texts, the comm sequences and the difficulty window. `FRandomMissionGenerator::Load` loads it ([RandomMissionGen.cpp:389](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L389)).

Every header creates one node. `[DecisionNode]`, `[DocumentationNode]` and `[DataNode]` read the keys below. Any other header still inserts an empty default node keyed by `node_id` -1. Nodes are stored by `node_id`, and a repeated id keeps the first node.

After loading, the tree is linked:

- Each `child_node` gets the parent id appended to its parent list. A child id with no node of its own creates an empty default node.
- The root is the smallest node id, followed up its first parent.
- The children of every node with `implemented = false` are disabled, with their subtrees.
- Nodes that are implemented and have no children are the leaves.

### Node keys

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `node_id` | 0 | int | -1 | Id of the node (key of the table). | [RandomMissionGen.cpp:1006](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L1006) |
| `child_node` | 0 | int | none | Id of a child node. Repeatable; a decision node has two children (the first is followed for a `T` decision in a tree path, the second for `F`). The probability of the first child is `1 / child count` (the "first child chance" is not readable from the INI). | [L1011](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L1011) |
| `implemented` | 0 | bool | true | `false` disables the node and its subtree. | [L1017](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L1017) |
| `nickname`, `documentation` | 0 | id | empty | Node name (both keys set the same field). The generator recognises the names `random_mission`, `destroy_solars_mission`, `assassinate_mission`, `destroy_ships_mission` and `loot_item_mission` (compared by `CreateID`) as the mission-type markers when it walks a path; other names are only documentation. | [L1022](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L1022) |
| `weight` | 0 | float | 1.0 | Relative weight of the node when a path through it is picked; an exact 0 (also the default) becomes 1.0. | [L918](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L918) |
| `difficulty` | 0: min<br>1: max | float | 0, 0 | Mission difficulty window the node applies to. | [L945](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L945) |
| `offer_group` | 0...: faction nicknames, or `all` | str | none | Factions that may offer missions through this node. `all` (value 0, case-insensitive) = every reputation group. Duplicates removed. | [L950](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L950) |
| `hostile_group` | 0...: faction nicknames, or `all` | str | none | Factions the NPCs of the mission may belong to. | [L955](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L955) |
| `allowable_zone_types` | 0...: `open`, `field`, `exclusion` | str | all three (7) | Zone kinds usable for the battle (flags 1, 2, 4). If the key is present the set is rebuilt from the listed words only (unknown words ignored; a key with no valid word leaves 0). | [L966](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L966) |
| `offer_text` | see below | | | Offer description fragments (repeatable). | [L923](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L923) |
| `objective_text` | see below | | | Per-objective texts (repeatable). | [L930](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L930) |
| `failure_text` | 0: string id<br>1...: parameter names | int<br>str | 0 | Text shown when the mission fails. | [L935](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L935) |
| `reward_text` | 0: string id<br>1...: parameter names | int<br>str | 0 | Text for the reward. | [L940](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L940) |
| `comm_sequence` | see below | | | Scripted radio chatter (repeatable). | [L960](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L960) |

Any other key in a node section is ignored.

### Text parameters

Words usable after a string id in `offer_text`, `objective_text`, `failure_text` and `reward_text` (`GRmTextParamNames`, case-insensitive; [RandomMissionRuntime.cpp:82](../../src/Game/Content/RandomMissions/RandomMissionRuntime.cpp#L82)). Each is substituted into the string (`%s`/`%d` slots, in order) when the text is built: `FSTRING_PARAM_NONE` (0), `OFFER_GROUP` (1), `HOSTILE_GROUP` (2), `BIG_SOLAR` (3), `OTHER_SOLAR` (4), `CRITICAL_LOOT` (5), `TARGET_FULL_NAME` (6), `REWARD_MONEY` (7), `FACTION_REWARD` (8), `FACTION_HIT` (9), `TIME_TO_RETURN_TO_BATTLE` (10), `MISSION_DIFFICULTY` (11), `OFFER_BASE` (12), `TARGET_ZONE` (13), `TARGET_SYSTEM` (14). In `failure_text`/`reward_text`/`objective_text` a word that is not in the table silently repeats the previous parameter (0 for the first); in `offer_text` the first unknown word ends the entry. Which parameters a mission type supports is fixed in code (e.g. a destroy-solars path supports 1-3 and 9-13).

### `offer_text`

`offer_text = <mode>, [singular|plural,] <string id>, PARAM, PARAM, ..., [singular|plural,] <string id>, ...` ([RandomMissionGen.cpp:633](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L633)).

* Value 0: `append` or `replace` (case-insensitive); anything else keeps `replace`. The flag is stored with the text; its use (append to / replace the text inherited from the parent node) is in the generator's text builder.
* The rest is a list of entries of the form `[singular|plural,] <string id>, PARAM, PARAM, ...`. A token that parses to a **non-zero number** is the entry's string id; the words after it are parameter names (table below) and the first token that is not a parameter name ends the entry and is read again as the start of the next entry (so the next string id, or a `singular`/`plural` word, follows directly). `singular` / `plural` set the entry's form; any other non-numeric word before a string id is skipped.
* When the text is built, an entry is emitted if: form default (neither word) - always; `singular` - its parameters contain `OFFER_GROUP` and the offering faction has a singular nickname (`faction_prop.ini`), or else they contain `HOSTILE_GROUP` and the hostile faction is singular; `plural` - the same tests with "not singular". A `singular`/`plural` entry without a group parameter is never emitted.

### `objective_text`

`objective_text = <objective>, <string id>, PARAM, ...` ([RandomMissionGen.cpp:741](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L741)). Objective names (case-insensitive) and the numeric objective they select: `guide_to_pre_battle` 1, `guide_to_main_battle` 2, `guide_to_main_from_pre` 3, `kill_big_solar` 4, `kill_other_solars` 5, `return_to_battle` 9, `destroy_loot` 10, `tractor_loot` 11, `return_loot` 12, `jettison_loot` 13, `pb_kill_ships` 19, `pb_kill_big_ships` 20, `pb_dont_kill_ships` 21, `mb_kill_ships` 22, `mb_kill_big_ships` 23, `mb_dont_kill_ships` 24. An unknown objective name is stored under an unusable key (never looked up). A repeated objective re-parses the existing text, i.e. the later line wins.

### `comm_sequence`

`comm_sequence = <trigger>, <target>, <float>, <min delay>, <max delay>, [<speaker>, <text>]...` ([RandomMissionGen.cpp:807](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L807)).

| Index | Type | Default | Meaning |
|---|---|---|---|
| 0 | str | `NONE` (0) | Trigger (case-insensitive): `NONE` 0, `IN_SPACE_IN_SYSTEM` 1, `IN_SPACE_NOT_IN_SYSTEM` 2, `PLAYER_IN_PRE_BATTLE_SPAWN_RANGE` 3, `SUCCESS_KILLED_ALL_GOING_TO_MAIN` 4, `SUCCESS_NOT_KILLED_ALL_GOING_TO_MAIN` 5, `PLAYER_IN_MAIN_BATTLE_SOLAR_SPAWN_RANGE` 6, `PLAYER_IN_MAIN_BATTLE_SHIP_SPAWN_RANGE` 7, `FIRST_FRIENDLY_SPAWN` 8, `FIRST_DEFENSIVE_SHIP_SPAWN` 9, `FIRST_BIG_SHIP_SPAWN` 10, `LEFT_COMBAT_AREA` 11, `REENTERED_COMBAT_AREA` 12, `GLOBAL_SUCCESS` 13, `GLOBAL_FAIL_COMBAT_RANGE` 14, `GLOBAL_FAIL_DESTROYED_CRITICAL_LOOT` 15, `GLOBAL_FAIL_OTHER` 16. An unknown word keeps the default. |
| 1 | str | `BASE` (1) | Receiver: `NONE` 0, `BASE` 1, `BIG_SOLAR` 2, `BIG_SHIP` 3, `DEFENSIVE_SHIP` 4, `FRIENDLY_SHIP` 5, `PLAYER` 6, `ALL_PLAYERS` 7, `PLAYERS_IN_RANGE` 8, `PLAYERS_OUT_OF_RANGE` 9, `PLAYERS_IN_SYSTEM` 10, `PLAYERS_OUT_OF_SYSTEM` 11. |
| 2 | float | 0 | Stored; its role is not named in the source. |
| 3, 4 | float | 0, 0 | Minimum and maximum delay in seconds. For the four `GLOBAL_*` triggers a maximum above 5.0 is cut to 5.0 and then the minimum is also set to 5.0 if it is not below 5.0. |
| 5... | str, str | - | Pairs `speaker, text`: speaker is a receiver word from the table above (unknown = `BASE`); text is a string kept up to 63 characters (a literal comm line name). Pairs are read until the first empty value. |

## `shipclasses.ini`

Named groups of ship archetypes used by the encounter generator. Read by `LoadShipClasses` ([RandomMissionDB.cpp:288](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L288)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `nickname` (in `[ShipClass]`) | 0 | id | 0 | Class id; a duplicate class keeps its first definition. | [L457](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L457) |
| `member` | 0: ship nickname or earlier class nickname | id | none | Adds a member. If the name is the nickname of an **earlier** class that class's members are added instead (flattened). Each member is stored once. Repeatable. | [L305](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L305) |

## `ships\shiparch.ini` (second pass: mission properties)

The archetype file is read a second time only for its `[Ship]` sections' mission properties (the rest of the file is documented in [archetypes-and-equipment.md](archetypes-and-equipment.md)). Read once ([RandomMissionDB.cpp:368](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L368)).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `nickname` | 0 | str | 0 | Ship archetype (`pub::GetShipID`). | [L457](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L457) |
| `mission_property` | 0 | str | none | `can_use_berths`, `can_use_med_moors` (stored as the medium-moors property) or `can_use_large_moors` (case-insensitive); other words are ignored. Repeatable; each property is stored once. Tells the generator at which docks the ship can be spawned. | [L387](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L387) |

## `RankDiff.ini`

Maps story progress to the base difficulty of random missions (single player).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `rank_diff` (in `[RankDiffDB]`) | 0: story stage name<br>1: difficulty | str<br>float | stage of the previous line | Stage names are the ones in [missions-support.md](missions-support.md#story-stage-names) (case-insensitive). **A name that is not in the table reuses the stage of the previous line** (the first line of the file gets an undefined value). The difficulty is clamped to 0..100. The records are sorted by stage after loading. In single player the stage of the player selects the record (or the nearest lower one), and the mission difficulty is then drawn from a window of 1.3689^3 around it. | [RandomMissionDB.cpp:63](../../src/Game/Content/RandomMissions/RandomMissionDB.cpp#L63) |

## `[RandomMission]` save section

The random-mission controller (`DestroyMission`) saves itself with `[RandomMission]`, `type = DestroyMission` followed by the keys below ([RandomMission.cpp:133](../../src/Game/Content/RandomMissions/RandomMission.cpp#L133), [RandomMission.cpp:655](../../src/Game/Content/RandomMissions/RandomMission.cpp#L655)); loading is in `FContentPlayerState::Load` ([ContentPlayerStateLoad.cpp:254](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L254)) and `FRandomMissionLoader::Load` ([RandomMission.cpp:215](../../src/Game/Content/RandomMissions/RandomMission.cpp#L215)). On load the mission is rebuilt from these values and `random_seed` (the tree path itself is not saved: the generator is re-seeded with `random_seed` so that the same tree path and texts result).

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `type` | 0: controller name | str (up to 60 chars) | - | Written `DestroyMission`. The section is only processed through its `type` line; the value is used as the controller name for `pub::Controller::Create` (matched with `stricmp` against the Content controller table; `DestroyMission` is the only random-mission controller), while the data is always loaded as destroy-mission data. | [ContentPlayerStateLoad.cpp:321](../../src/Game/Content/Core/ContentPlayerStateLoad.cpp#L321) |
| `offer_group` | 0 | int | -1 | Offering faction (reputation group id). | [RandomMission.cpp:670](../../src/Game/Content/RandomMissions/RandomMission.cpp#L670) |
| `offer_base` | 0 | uint | 0 | Base that offered the mission. | [L675](../../src/Game/Content/RandomMissions/RandomMission.cpp#L675) |
| `offer_ids` | 0 | int | 0 | Offer string id. | [L680](../../src/Game/Content/RandomMissions/RandomMission.cpp#L680) |
| `reward` | 0 | int | 0 | Cash reward. | [L685](../../src/Game/Content/RandomMissions/RandomMission.cpp#L685) |
| `rep_reward` | 0 | float | 0 | Reputation gained. | [L690](../../src/Game/Content/RandomMissions/RandomMission.cpp#L690) |
| `rep_hit` | 0 | float | 0 | Reputation lost with the hostile group. | [L695](../../src/Game/Content/RandomMissions/RandomMission.cpp#L695) |
| `difficulty` | 0 | float | 0 | Mission difficulty. | [L700](../../src/Game/Content/RandomMissions/RandomMission.cpp#L700) |
| `jump_pref` | 0 | int | 0 | Route preference passed to the jump-route search (gate/hole preference). | [L705](../../src/Game/Content/RandomMissions/RandomMission.cpp#L705) |
| `enemy_group` | 0 | uint | `0xFFFFFFFF` | Hostile faction. | [RandomMission.cpp:150](../../src/Game/Content/RandomMissions/RandomMission.cpp#L150) |
| `dest_sys` | 0 | uint | 0 | Destination system id. | [L155](../../src/Game/Content/RandomMissions/RandomMission.cpp#L155) |
| `objective_pos` | 0,1,2 | **int** | 0,0,0 | Objective position; written as `%g,%g,%g` but read back with `get_value_int`, so fractions are truncated. | [L160](../../src/Game/Content/RandomMissions/RandomMission.cpp#L160) |
| `objective_zone` | 0 | uint | 0 | Zone id; added to the global list of used objective zones. | [L167](../../src/Game/Content/RandomMissions/RandomMission.cpp#L167) |
| `random_seed` | 0 | uint | 0 | Seed used to re-create the same vignette. | [L173](../../src/Game/Content/RandomMissions/RandomMission.cpp#L173) |

The first matching key per line wins; unknown keys are ignored. The generator also has a `tree_path = T/F string` reader and writer (`FRmTreePath::Load`/`Save`, [RandomMissionGen.cpp:1067](../../src/Game/Content/RandomMissions/RandomMissionGen.cpp#L1067)), but nothing in the port calls them, so `tree_path` does not occur in saves. A section is saved only in single player and only if the mission's first state machine agrees that saving is possible.
