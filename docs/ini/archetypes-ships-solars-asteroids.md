# Ship, solar and asteroid archetypes, collision groups, asteroid fields

This page documents `[Ship]`, `[Solar]`, `[Asteroid]`, `[AsteroidMine]`, `[DynamicAsteroid]` and `[CollisionGroup]` sections of the archetype files, the system-file `[Object]` section read through the solar archetypes (`CSolar::ReadObj`), the object-reputation pass over the same sections, and the asteroid-field files read by Common.dll and the server. Keys of every record (`nickname`, `type`, `hit_pts`, ...) and the value notation are in [archetypes-and-equipment.md](archetypes-and-equipment.md); hardpoint-type names are in [archetypes-weapons.md](archetypes-weapons.md#hardpoint-type-names).

**File location / how it is found.** `freelancer.ini` `[Data]` keys ([freelancer-ini.md](freelancer-ini.md)): `ships` (`bin\freelancer.ini`: `ships\shiparch.ini` and `ships\rtc_shiparch.ini`) -> `Archetype::LoadShips`; `solar` (`solar\solararch.ini`) -> `LoadSolar`; `asteroids` (`solar\asteroidarch.ini`) -> `LoadAsteroids`. Asteroid-field files are named by the `[Asteroids] file =` key of each system file ([systems-and-bases.md](systems-and-bases.md)). The system `[Object]` sections are part of the per-system files listed in `universe.ini`.

Because `inherit` and `CollisionGroup` act on records that were just read, section order inside the file matters: a donor must be defined before the record that inherits it, and a `[CollisionGroup]` belongs to the nearest preceding `[Ship]` / `[Solar]`.

## Keys shared by `Ship` and `Solar` (`EqObj::read`)

Applied after the `Root` keys ([ArchetypeShips.cpp:643](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L643)).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `docking_camera` | bool | true | Camera behaviour while docking. | [L648](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L648) |
| `docking_sphere` | `[0]` type name, `[1]` hardpoint, `[2]` float radius, optional `[3]` animation | none | One docking sphere per line; repeated keys **append**. `[0]`: `berth` (1), `moor_small` (3), `moor_medium` (4), `moor_large` (5), `ring` (6), `pad` (6), `jump` (7), `airlock` (8), case-insensitive; any other name gives type 0 (no message). `[1]` is lower-cased on read. `[3]` is the dock animation script name (stored only if present). | [L654](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L654) |
| `fuse` | `[0]` fuse nickname (id), `[1]` float, `[2]` float | none | Damage fuse for the whole object; repeated keys **append**. In `Server.dll` the fuse is lit (with `[1]` as its start time argument) when the object's hit points are at or below `[2]`, and when damage makes the hit points cross `[2]` ([SrvEqObj.cpp:810](../../src/Game/Server/Space/SrvEqObj.cpp#L810), [:1236](../../src/Game/Server/Space/SrvEqObjDamage.cpp#L1236)); so `[2]` is the hit-point threshold and `[1]` the start time. The client reader names the two floats the other way round ([ClientEquipFX.cpp:2999](../../src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp#L2999)); the two port modules disagree and this was not settled against the retail binary here. Fuse files: see [server.md](server.md#fuse-files). | [L677](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L677) |
| `shield_link` | `[0]` shield archetype (id), `[1]` shield hardpoint, `[2..n]` generator hardpoints | none | Links a shield to the hardpoints of its generators; repeated keys **append**. Each line receives the next link id, counting up from 0xfff0. Parameters from `[2]` on are collected until the first empty one. | [L688](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L688) |
| `nomad` | bool | false | Ship is a Nomad (used by AI/visual code). | [L711](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L711) |

Example (synthetic):

```ini
[Ship]
nickname = demo_fighter
ids_name = 1100
ship_class = 0
mass = 40
hold_size = 50
steering_torque = 7000, 7000, 8000
angular_drag = 2, 2, 2
hp_type = hp_gun, HpWeapon01, HpWeapon02
hp_type = hp_fighter_shield_generator, HpShield01
shield_link = demo_shield_01, HpShield01, HpShield01
docking_sphere = berth, HpDockMountA, 2, Sc_open dock A
```

## `[Ship]`  ([ArchetypeShips.cpp:905](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L905))

`Root` + `EqObj` keys plus the following. A ship also carries a *CommReferrable* part.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `inherit` | nickname | - | Handled by the loader before `read()`; copies the donor ship, see below. | [loader L285](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L285) |
| `bay_door_anim` | cstr (whole value) | empty | Animation script for the bay door. | [L912](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L912) |
| `HP_bay_surface` | cstr (whole value) | empty | Hardpoint on the bay surface. | [L918](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L918) |
| `HP_bay_external` | cstr (whole value) | empty | External bay hardpoint. | [L924](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L924) |
| `HP_tractor_source` | cstr (whole value) | `HpHeadlight` | Tractor beam origin hardpoint. | [L930](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L930) |
| `num_exhaust_nozzles` | int | 9 | Number of engine exhaust nozzles; the maximum (`Ship::MAX_EXHAUST_NOZZLES` = 9) is not enforced here. | [L936](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L936) |
| `hold_size` | float | 0.0 | Cargo capacity. | [L942](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L942) |
| `linear_drag` | float | 100.0 | Linear drag. | [L948](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L948) |
| `angular_drag` | float x3 (`[0]`,`[1]`,`[2]`) | 0.75, 0.75, 0.75 | Angular drag X, Y, Z. | [L954](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L954) |
| `steering_torque` | float x3 | 2000, 2000, 2000 | Steering torque X, Y, Z. | [L962](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L962) |
| `nudge_force` | float | 0.0 | Side-thrust ("nudge") force. | [L970](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L970) |
| `strafe_force` | float | 0.0 | Strafe force. | [L976](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L976) |
| `strafe_power_usage` | float | 0.0 | Power draw of strafing. | [L982](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L982) |
| `ids_info1`, `ids_info2`, `ids_info3` | int | 0 | Extra infocard string ids. | [L994](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L994), [L994](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L994), [L1000](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L1000) |
| `ship_class` | int | 0 | Ship class number; not validated. | [L1006](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L1006) |
| `nanobot_limit` | int | -1 | Maximum number of nanobots; -1 = not set. | [L1012](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L1012) |
| `shield_battery_limit` | int | -1 | Maximum number of shield batteries; -1 = not set. | [L1018](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L1018) |
| `max_bank_angle` | float, degrees | 0.0 | Values above 180 are clamped to 180, then converted to radians. Negative values are not clamped. | [L1024](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L1024) |
| `msg_id_prefix` | str (whole value, stored in a 64-char string) | empty | Prefix of the comm message ids of this ship (`CommReferrable`). | [Watchable.cpp:82](../../src/Game/Common/Core/Watchable.cpp#L82) |
| `hp_type` | `[0]` hardpoint-type name, `[1..n]` hardpoint names | none | Declares which hardpoints of the model accept equipment of that type (the "legal hardpoints"). One entry per line; repeated keys append new entries. `[0]` must be in the hardpoint-type table; an unknown name (or one with value 0) swallows the line silently. Names from `[1]` on are read until the first empty parameter. | [L1039](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L1039) |

### Ship `inherit`

`inherit = <ship nickname>` ([ArchetypeLoader.cpp:285](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L285)): the donor is looked up (hash of the value) among the ships already loaded; a miss logs `ArchDB::Get(...) failed` and the warning "'inherit' failed. couldn't find %s" and the line is ignored. A hit overwrites the record being read with: all `Root` fields, the docking spheres, a clone of the donor's collision groups, `msg_id_prefix`, `bay_door_anim`, `HP_bay_surface`, `HP_bay_external`, `HP_tractor_source`, `ids_info1..3`, `ship_class`, `num_exhaust_nozzles`, `hold_size`, `linear_drag`, `angular_drag`, `steering_torque`, `nudge_force`, `strafe_force`, `strafe_power_usage`, `max_bank_angle`, the `hp_type` list, `nanobot_limit`, `shield_battery_limit`. The record's own nickname is kept. **Not copied:** `fuse`, `shield_link`, `nomad`, `docking_camera`. Everything read before the `inherit` line is lost; keys after it override.

## `[Solar]`  ([ArchetypeShips.cpp:801](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L801))

`Root` + `EqObj` keys plus:

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `inherit` | nickname | - | Loader-level, as for ships but among the solars; a missing donor is silently ignored. Copies `Root` fields, docking spheres, collision groups, `destructible`, `solar_radius`, `toughness`, `open_anim`, `jump_out_hp`, `loadout`. | [loader L350](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L350) |
| `toughness` | int | 0 | Toughness rank (also used as the reputation rank of solar objects). | [L808](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L808) |
| `destructible` | bool | false | Solar can be destroyed. | [L814](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L814) |
| `open_anim` | cstr (whole value) | empty | Animation script that opens the solar. | [L820](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L820) |
| `loadout` | id (whole value) | 0 | Default `[Loadout]` nickname for instances of this solar (see [goods-loadouts-constants.md](goods-loadouts-constants.md)). | [L826](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L826) |
| `jump_out_hp` | cstr (whole value) | empty | Hardpoint ships jump out of. | [L832](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L832) |
| `solar_radius` | float | 500.0 | Radius used for placement/atmosphere checks. | [L838](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L838) |

## `[Asteroid]`, `[AsteroidMine]`, `[DynamicAsteroid]`  ([ArchetypeMisc.cpp:41](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L41))

`[Asteroid]` and `[AsteroidMine]` are the same record type (object type preset to `ASTEROID`); `[DynamicAsteroid]` accepts only the `Root` keys. All three are loaded by `LoadAsteroids` from `solar\asteroidarch.ini`.

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `inherit` | nickname | - | Loader-level; copies `Root` fields plus `detect_radius`, `explosion_offset`, `recharge_time`; a missing donor logs the 'inherit' warning. Not available in `[DynamicAsteroid]`. | [loader L392](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L392) |
| `detect_radius` | float | 25.0 | Radius at which a mine detects ships. | [L47](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L47) |
| `explosion_offset` | float | 0.0 | Offset of the explosion centre. | [L53](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L53) |
| `recharge_time` | float | 1000.0 | Time before a mine can fire again. | [L59](../../src/Game/Common/Archetypes/ArchetypeMisc.cpp#L59) |

## `[CollisionGroup]` (after `[Ship]` or `[Solar]`)

Describes one destructible/detachable part of the nearest preceding record ([ArchetypeShips.cpp:449](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L449)). Groups get consecutive 16-bit ids per record. A `[CollisionGroup]` with no preceding record is skipped silently in `ships`; in `solar` it logs "Attempt to load a solar group into a solar that wasn't loaded." In `ships` the 16-bit id counter running out logs "Exceeds maximum collision group". Unknown keys inside the section are ignored.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `obj` | cstr (whole value) | empty | Name of the model part (CMP object name). | [L456](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L456) |
| `type` | group-type name (whole value) | 1 | Case-insensitive; names and values: `Fin` 0x2, `Top_Fin` 0x4, `Port_Fin` 0x8, `Starboard_Fin` 0x10, `Port_Wing` 0x20, `Starboard_Wing` 0x40, `Middle_Wing` 0x80, `Engine` 0x100, `Port_Engine` 0x200, `Middle_Engine` 0x400, `Starboard_Engine` 0x800, `Top_Engine` 0x1000, `Bottom_Engine` 0x2000, `Spoiler` 0x4000, `Tail` 0x8000, `Port_Side_Panel` 0x10000, `Starboard_Side_Panel` 0x20000, `Port_Arm` 0x40000, `Starboard_Arm` 0x80000. Any other value gives 1 without a message. | [L460](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L460) |
| `hit_pts` | int | 0 | Hit points of the part. | [L466](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L466) |
| `separable` | none | false | Presence alone makes the part separable; any value is ignored. | [L470](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L470) |
| `destroy_parent` | bool, optional | false | `destroy_parent` with no value means true; with a value it is parsed as a bool. | [L474](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L474) |
| `root_health_proxy` | bool | false | Damage to the part is applied to the root. | [L481](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L481) |
| `parent_impulse` | float | 0.0 | Impulse on the parent when the part breaks off. | [L485](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L485) |
| `child_impulse` | float | 0.0 | Impulse on the detached part. | [L489](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L489) |
| `mass` | float | 1.0 | Mass of the part. | [L493](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L493) |
| `rotation_inertia` | float x3 | none | Inertia X, Y, Z. | [L497](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L497) |
| `separation_explosion` | id (whole value) | 0 | Explosion when the part separates. | [L504](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L504) |
| `debris_type` | id (whole value) | 0 | Debris archetype of the part. | [L508](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L508) |
| `dmg_hp` | cstr (whole value) | - | Hardpoint damaged together with this part. **Pairs with `dmg_obj`** (see below). | [L186](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L186) |
| `dmg_obj` | id (whole value) | - | Object (equipment archetype) damaged together with this part. | [L192](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L192) |
| `group_dmg_hp` | cstr (whole value) | - | As `dmg_hp`, applied to the whole group. | [L198](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L198) |
| `group_dmg_obj` | id (whole value) | - | As `dmg_obj`, for the group list. | [L204](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L204) |
| `explosion_resistance` | float | 1.0 | Scale of explosion damage. | [L515](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L515) |
| `fuse` | `[0]` fuse id, `[1]` float, `[2]` float | none | Group damage fuse, repeated keys append; same parameter semantics as the object-level `fuse` above. | [L519](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L519) |
| `linked_equip` | `[0]` equipment-kind name, `[1]` float | kind 0, health 0.0 | Ties the part's health to an equipment class. `[0]` (case-insensitive): `scanner` 0x80000, `engine` 0x20000, `weapon` 0x80, `shield` 0x100, `thruster` 0x400, `power` 0x40000, `light` 0x1, `tractor` 0x100000, `attached_fx` 0x2, `internal_fx` 0x400000, `tradelane` 0x800000, `repairdroid` 0x200000, `cloaking_device` 0x1000, `armor` 0x1000000; any other value gives 0. | [L528](../../src/Game/Common/Archetypes/ArchetypeShips.cpp#L528) |

**`dmg_hp` / `dmg_obj` pairing.** The two key pairs fill a list of (hardpoint, object) entries in order: a `dmg_hp` fills the hardpoint of the last entry if that entry has none yet, otherwise it starts a new entry; `dmg_obj` fills the object of the last entry if it has none, otherwise starts a new one. At the end of the section every entry that lacks the hardpoint or the object is "unmatched": a warning "Unmatched dmg_obj or dmg_hp values for Group[%s]. No damage objects will be attached." (resp. `group_dmg_*`) is logged and the **whole list is discarded**. The same applies independently to the `group_dmg_*` list.

## System-file `[Object]` sections through the solar archetypes (`CSolar::ReadObj`)

Every `[Object]` section of a system file (e.g. `universe\systems\<sys>\<sys>.ini`) is read by `CSolar::ReadObj` ([Solar.cpp:609](../../src/Game/Common/Objects/Solar.cpp#L609)) when the solar is created, on the server in multiplayer ([StarSystemObjects.cpp:516](../../src/Game/Server/Space/StarSystemObjects.cpp#L516)) and by the client. The system file contains many more sections and keys that belong to other readers ([systems-and-bases.md](systems-and-bases.md), [world-data.md](world-data.md)); only the keys below are consumed here, other keys of the section are skipped.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `archetype` | solar nickname | none (object not created) | `[Solar]` archetype. Unknown name logs "Archetype \"%s\" not found while reading Solar object" and **stops reading the section**; the solar is not created. | [L624](../../src/Game/Common/Objects/Solar.cpp#L624) |
| `nickname` | id (whole value) | none | Object nickname and object id. Missing nickname: error "Solar with Archetype(%s) missing nickname" and the object is not created. | [L644](../../src/Game/Common/Objects/Solar.cpp#L644) |
| `pos` | float x3 | 0, 0, 0 | World position. | [L650](../../src/Game/Common/Objects/Solar.cpp#L650) |
| `rotate` | float x3, degrees | identity | Euler angles (`EulerMatrix`, degrees). | [L656](../../src/Game/Common/Objects/Solar.cpp#L656) |
| `spin` | float x3 | 0, 0, 0 | Angular velocity. | [L664](../../src/Game/Common/Objects/Solar.cpp#L664) |
| `visit` | int (cast to 8 bits) | 0 | Visit flags of the object. | [L670](../../src/Game/Common/Objects/Solar.cpp#L670) |
| `parent` | id (whole value) | 0 | Nickname of the parent object. | [L674](../../src/Game/Common/Objects/Solar.cpp#L674) |
| `goto` | `[0]` system nickname, `[1]` gate nickname | none | Jump gate/hole destination: system id and the nickname of the target gate. A system that does not resolve logs "Jumpgate has invalid destination". Further parameters (tunnel effect) are not read here. | [L681](../../src/Game/Common/Objects/Solar.cpp#L681) |
| `base` | base nickname (whole value) | none | Base this object leads to; unknown base logs "Could not find base %s for solar object." | [L689](../../src/Game/Common/Objects/Solar.cpp#L689) |
| `dock_with` | base nickname (whole value) | none | Base the object docks with; unknown base logs an error. | [L700](../../src/Game/Common/Objects/Solar.cpp#L700) |
| `loadout` | id (whole value) | the archetype's `loadout` | `[Loadout]` of the instance. A non-empty loadout that does not exist logs "Unable to find [Loadout] %s" (not fatal). | [L711](../../src/Game/Common/Objects/Solar.cpp#L711) |
| `atmosphere_range` | float | 0.0 | Atmosphere radius; if smaller than the archetype's `solar_radius` an error is logged. | [L715](../../src/Game/Common/Objects/Solar.cpp#L715) |
| `anim` | cstr (whole value) | none | Continuously played animation; repeated keys append. | [L721](../../src/Game/Common/Objects/Solar.cpp#L721) |
| `prev_ring`, `next_ring` | id (whole value) | 0 | Neighbouring trade-lane rings. | [L727](../../src/Game/Common/Objects/Solar.cpp#L727), [L731](../../src/Game/Common/Objects/Solar.cpp#L731) |
| `tradelane_space_name` | int | 0 | String id of the trade-lane's name. | [L735](../../src/Game/Common/Objects/Solar.cpp#L735) |
| `destructible` | bool | the archetype's | Overrides the archetype flag. | [L739](../../src/Game/Common/Objects/Solar.cpp#L739) |
| `space_costume` | `[0]` head, `[1]` body, `[2..n]` accessories | none | Names of body parts from `bodyparts.ini`/`costumes.ini`. Unknown head/body logs "space costume head/body %s does not exist"; a missing body logs "space costume malformed". An unknown accessory name is not checked (retail dereferences null there). | [L744](../../src/Game/Common/Objects/Solar.cpp#L744) |
| `voice` | id (whole value) | 0 | Voice id. | [L799](../../src/Game/Common/Objects/Solar.cpp#L799) |
| `comm_appr` | costume nickname (whole value) | none | Whole costume looked up by name. | [L804](../../src/Game/Common/Objects/Solar.cpp#L804) |

After the loop the object is rejected (error logged) when the archetype is missing, the nickname is empty, or the reputation entry for the nickname does not exist (see next section).

### Object reputation pass (`LoadObjectVibesFromSystemIni`)

Before objects are created, Common walks the `[Object]` sections of the system file once to create a reputation entry for each ([SolarReps.cpp:127](../../src/Game/Common/Reputation/SolarReps.cpp#L127), called from [Universe.cpp:776](../../src/Game/Common/Universe/Universe.cpp#L776)). A section stops being read as soon as name, nickname and group are all known.

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `nickname` | id (whole value) | none (section ignored) | Object nickname = reputation handle. | [L74](../../src/Game/Common/Reputation/SolarReps.cpp#L74) |
| `ids_name` | int | 0 | Display-name string id. | [L78](../../src/Game/Common/Reputation/SolarReps.cpp#L78) |
| `infocard_ids` or `ids_info` | int | 0 | Infocard string id (both spellings are accepted). | [L82](../../src/Game/Common/Reputation/SolarReps.cpp#L82) |
| `group` | str (whole value, truncated to 15 chars) | empty | Reputation (faction) group of the object, e.g. a group nickname defined in `initialworld.ini` ([saves-and-initial-world.md](saves-and-initial-world.md)). | [L86](../../src/Game/Common/Reputation/SolarReps.cpp#L86) |
| `archetype` | solar nickname | none | Looks up the solar archetype to take the rank (`toughness`) from. | [L104](../../src/Game/Common/Reputation/SolarReps.cpp#L104) |

## Asteroid field files (`CAsteroidField::load`)

A field file is named by the `file` key of an `[Asteroids]` section in the system file, together with a `zone` key naming the zone it fills. The Common loader `CAsteroidField::load` ([AsteroidField.cpp:73](../../src/Game/Common/Objects/AsteroidField.cpp#L73)) is run by the server on the whole file ([server.md](server.md#asteroid-fields-on-the-server)) and by the client; the other sections of the file (`[Band]`, `[AsteroidBillboards]`, `[DynamicAsteroids]`, `[TexturePanels]`, `[properties]`) are client/visual and are documented in [world-data.md](world-data.md). Unrecognised sections are skipped.

### `[Cube]`

The solid asteroids that fill every grid cube of the field. Constructor presets for the snap rotations are `0, 90, 180, 270` degrees on each axis.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `xaxis_rotation`, `yaxis_rotation`, `zaxis_rotation` | four floats, degrees (`[0]..[3]`) | 0, 90, 180, 270 | The four rotation angles a cube may be snapped to about that axis. All four are read (missing ones read as 0). | [L93](../../src/Game/Common/Objects/AsteroidField.cpp#L93), [L98](../../src/Game/Common/Objects/AsteroidField.cpp#L98), [L103](../../src/Game/Common/Objects/AsteroidField.cpp#L103) |
| `asteroid` | `[0]` asteroid nickname, `[1]` x, `[2]` y, `[3]` z, `[4]` angle X, `[5]` angle Y, `[6]` angle Z, optional `[7]` flag | none | One rock placed in every cube; repeated keys add rocks. `[0]` must be a loaded `[Asteroid]` archetype (a miss is logged by the database and then dereferenced, as in retail). `[1]`-`[3]` are fractions of half the cube size and are clamped to [-1, 1]. `[4]`-`[6]` are rotation angles in degrees; if any of the three is missing the error "invalid rotation specified for an asteroid" is logged and all three are 0. `[7]` is compared exactly (case-sensitive): `mine` makes the rock a mine, `instant_kill` makes it kill on contact; any other text means neither. | [L108](../../src/Game/Common/Objects/AsteroidField.cpp#L108) |

### `[Exclusion Zones]`

Keys apply to the **most recent** `exclusion` line of the section; `exclude_billboards`, `billboard_count`, `exclude_dynamic_asteroids` and `empty_cube_frequency` before any `exclusion` have no zone to act on (retail does not check this).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `exclusion` | zone nickname (`str[0]`) | none | A zone of the same system that carves a hole in the field. A missing zone logs "AsteroidField linked to missing Exclusion Zone (%s)". | [L235](../../src/Game/Common/Objects/AsteroidField.cpp#L235) |
| `exclude_billboards` | int (truncated float) | not set | A value greater than 0 excludes billboards in the zone. | [L253](../../src/Game/Common/Objects/AsteroidField.cpp#L253) |
| `billboard_count` | int (truncated float) | not set | If greater than 0, billboard count inside the zone. | [L260](../../src/Game/Common/Objects/AsteroidField.cpp#L260) |
| `exclude_dynamic_asteroids` | int (truncated float) | not set | If greater than 0 **and** the zone is a sphere or ellipsoid, dynamic asteroids are excluded in the zone. | [L267](../../src/Game/Common/Objects/AsteroidField.cpp#L267) |
| `empty_cube_frequency` | float | not set | Share of empty cubes inside the zone; negative values are ignored. | [L279](../../src/Game/Common/Objects/AsteroidField.cpp#L279) |

### `[LootableZone]`

Dynamic-loot description attached to a zone. Defaults of a fresh entry: loot counts 1..1, asteroid difficulty 100, dynamic difficulty 1, ids 0. The entry is used only if `dynamic_loot_container` or `dynamic_loot_commodity` was given; it is attached to the zone named by `zone` (and remembered in the field's loot-zone list), else to the field's own zone, else the error "loot zone information attached to asteroid field (%s) that has no zone" is logged. The keys `asteroid_loot_container`, `asteroid_loot_commodity`, `asteroid_loot_count` and `asteroid_loot_difficulty` are tested by the retail code but have no effect.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `dynamic_loot_container` | id (`str[0]`) | 0 | Loot crate archetype. | [L318](../../src/Game/Common/Objects/AsteroidField.cpp#L318) |
| `dynamic_loot_commodity` | id (`str[0]`) | 0 | Commodity archetype. | [L323](../../src/Game/Common/Objects/AsteroidField.cpp#L323) |
| `zone` | zone nickname (`str[0]`) | field's own zone | Zone the entry belongs to; a later `zone` line replaces an earlier one (an unknown name gives none). | [L328](../../src/Game/Common/Objects/AsteroidField.cpp#L328) |
| `dynamic_loot_count` | int `[0]` min, int `[1]` max | 1, 1 | Both raised to at least 1; if max < min then min is set to max. | [L333](../../src/Game/Common/Objects/AsteroidField.cpp#L333) |
| `dynamic_loot_difficulty` | int | 1 | Clamped to 1..100. | [L347](../../src/Game/Common/Objects/AsteroidField.cpp#L347) |
