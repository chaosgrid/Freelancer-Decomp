# Client companion keys of archetype records (`ICliObj::ReadUnknown`, `[LOD]`)

Archetype files (ships, solars, asteroids, equipment, explosions) are read by Common's archetype loader ([archetypes-and-equipment.md](archetypes-and-equipment.md)). In the client every record also carries a **companion** object (`Archetype::ICliObj`, created by the client's factory) that holds the data only the client needs: effect and sound references, cockpit and camera parameters, LOD ranges, light parameters. This page lists the keys the companions understand and the `[LOD]` section. The system-file readers are in [client-world-fx.md](client-world-fx.md), the effects these keys refer to are in [client-world-fx-effects.md](client-world-fx-effects.md).

**File location / how it is found.** The same files and `[Data]` keys as the archetype records (`equipment`, `solar`, `ships`, `asteroids`, `explosions`; see [freelancer-ini.md](freelancer-ini.md)), read through `INI_Reader` ([parsers.md](parsers.md)). Nothing is read by the client from a separate file. Notation (`str`, `id`, `float`, ...) is explained in [client-world-fx.md](client-world-fx.md#notation); `id` values here are nicknames of effects (`[Effect]`), sounds or meshes, hashed with `CreateID`, and **their existence is not checked when the key is read**.

## How the companion is reached

* While a record's section is being read, Common offers every key to the record class first (`Root::read` and the leaf classes, [common_archetype.cpp:441](../../src/Common/Archetypes/common_archetype.cpp#L441)). Only a key that the record class does **not** consume falls through to `Companion->ReadUnknown(reader)` ([common_archetype.cpp:515](../../src/Common/Archetypes/common_archetype.cpp#L515)). A key that Common already handles (for example `ids_info`) therefore never reaches the companion even if the companion code also tests it.
* Each companion class first calls its base class, so the generic keys of section 2 are accepted by every record kind. A key nobody consumes is ignored without a message by the client (what the loader does with the `false` result is described in [archetypes-and-equipment.md](archetypes-and-equipment.md)).
* A `[LOD]` section is not read by Common: the loader hands it to the companion of the last record that was inserted successfully ([common_archetypeloader.cpp:428](../../src/Common/Archetypes/common_archetypeloader.cpp#L428)), so it must follow the record it belongs to.
* Records marked "inherit" copy the donor's companion fields too, so a key given in the donor is inherited ([archetypes-and-equipment.md](archetypes-and-equipment.md)).

The companion class is chosen by the section kind ([FCliObjFactory::Create, client_cliobj.cpp:3645](../../src/freelancer/Client/Common/client_cliobj.cpp#L3645)):

| Section | Companion | Extra keys |
|---|---|---|
| `[Ship]` | `FCliShip` | section 3 |
| `[Solar]` | `FCliSolar` | section 4 |
| `[Asteroid]`, `[AsteroidMine]` | `FCliAsteroid` | none (generic keys only) |
| `[DynamicAsteroid]` | `FCliDynamicAsteroid` | section 5 |
| `[Engine]` | `FCliEngine` | section 6 |
| `[Shield]` | `FCliEQShield` | none |
| `[ShieldGenerator]` | `FCliShieldGenerator` | section 7 |
| `[Thruster]` | `FCliEQThruster` | section 8 |
| `[Gun]` | `FCliGun` (a launcher) | section 9 |
| `[MineDropper]`, `[CounterMeasureDropper]` | `FCliLauncher` | section 9 |
| `[Light]` | `FCliEQLight` | section 10 |
| `[Tractor]` | `FCliTractor` | section 11 |
| `[AttachedFX]` | `FCliEQAttachedFX` | section 12 |
| `[InternalFX]` | `FCliInternalFx` | section 13 |
| `[RepairDroid]` | `FCliRepairDroid` | section 14 |
| `[TradeLane]` | `FCliTradeLane` | section 15 |
| `[Munition]` | `FCliMunition` | section 16 |
| `[Mine]`, `[CounterMeasure]` | `FCliProj` | section 16 (first three keys) |
| `[Simple]`, `[LootCrate]`, `[CargoPod]`, `[Commodity]`, `[Power]`, `[Scanner]`, `[RepairKit]`, `[ShieldBattery]`, `[CloakingDevice]`, `[Armor]` | `FCliObj` | none (generic keys only) |

## 1. `[LOD]` section

[ApplyLodSection, client_cliobj.cpp:163](../../src/freelancer/Client/Common/client_cliobj.cpp#L163). Each `[LOD]` block describes the LOD ranges of one sub-object of the model.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `obj` | str (whole value) | - | Starts a new LOD node for the sub-object with this name (its CRC-32 is stored). **Only the last `obj` of a block is kept**; earlier nodes of the same block are dropped. `LODranges` before the first `obj` apply to an anonymous node (CRC 0). | [L171](../../src/freelancer/Client/Common/client_cliobj.cpp#L171) |
| `LODranges` | up to 8 floats | - | Camera distances at which each successive LOD level of the model is used; the list is closed with -1 internally. At the end of a `[LOD]` block a node whose first range is negative is discarded. Fewer than three values set `MinSpecLOD` to 0. | [L132](../../src/freelancer/Client/Common/client_cliobj.cpp#L132) |
| `MinSpecLOD` | int | 1 | LOD level capped on minimum-spec machines; applies to the current node, so it must follow `obj`/`LODranges`. Ignored when there is no node yet. | [L152](../../src/freelancer/Client/Common/client_cliobj.cpp#L152) |

`LODranges` and `MinSpecLOD` are also accepted directly inside a record (section 2) and then apply to the record's default node.

Example (synthetic):

```ini
[Ship]
nickname = demo_fighter
LODranges = 0, 40, 120, 400

[LOD]
obj = demo_turret
LODranges = 0, 60, 200
MinSpecLOD = 1
```

## 2. Keys accepted by every record (`FCliObj::ReadUnknown`)

[client_cliobj.cpp:1351](../../src/freelancer/Client/Common/client_cliobj.cpp#L1351).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `material_library` | str (whole value), optional int `[2]` | none | Adds a material library (path) to load for the model; repeatable. If a third parameter is present it is read as the library id (otherwise -1), but the **whole value text, commas included,** is still used as the path. | [L1354](../../src/freelancer/Client/Common/client_cliobj.cpp#L1354) |
| `LODranges`, `MinSpecLOD` | see section 1 | - | Same as in a `[LOD]` block. | [L1364](../../src/freelancer/Client/Common/client_cliobj.cpp#L1364) |
| `distance_render` | float | -1 | Stored (and copied by `inherit`), but no code in `src/` reads it back. Not validated. | [L1367](../../src/freelancer/Client/Common/client_cliobj.cpp#L1367) |
| `envmap_material` | str (whole value) | empty | Name of the environment-map material; a non-empty value enables environment mapping for the model ([gf_object_ship.cpp:399](../../src/freelancer/Client/GameFlow/gf_object_ship.cpp#L399)). | [L1373](../../src/freelancer/Client/Common/client_cliobj.cpp#L1373) |
| `surface_hit_effects` | float, then ids (`str[1..]`) | - | `surface_hit_effects = <threshold>, <effect>, <effect>, ...`: one record per key (repeatable). The effects are `[Effect]` nicknames. The record is chosen by comparing a damage value (the damage of a collision, or the `hull_damage` of a munition that hits the object) with the thresholds: the records are scanned in file order and the last one whose threshold is not above the value is used, so list them in ascending order; a value below the first threshold plays nothing; one effect of the chosen record is picked at random ([client_cliobj.cpp:1695](../../src/freelancer/Client/Common/client_cliobj.cpp#L1695), [client_gameobj.cpp:442](../../src/freelancer/Client/Space/client_gameobj.cpp#L442)). | [L1379](../../src/freelancer/Client/Common/client_cliobj.cpp#L1379) |

## 3. `[Ship]`

[FCliShip::ReadUnknown, L1815](../../src/freelancer/Client/Common/client_cliobj.cpp#L1814). The three turn angles are given in degrees, clamped to `0..90` and stored in radians ([client_cliobj.cpp:39](../../src/freelancer/Client/Common/client_cliobj.cpp#L39)); a NaN is kept.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `bay_doors_open_snd` | id (`str`) | empty | Sound played when the bay doors open. | [L1819](../../src/freelancer/Client/Common/client_cliobj.cpp#L1819) |
| `bay_doors_close_snd` | id (`str`) | empty | Sound when they close. | [L1825](../../src/freelancer/Client/Common/client_cliobj.cpp#L1825) |
| `cockpit` | cstr (whole value) | empty | Cockpit INI used in first-person view (data-path relative, for example under `cockpits\<nation>\`); read by the camera loaders listed in [client-ui-config.md](client-ui-config.md). | [L1831](../../src/freelancer/Client/Common/client_cliobj.cpp#L1831) |
| `pilot_mesh` | id (`str`) | empty | Mesh of the pilot model. | [L1837](../../src/freelancer/Client/Common/client_cliobj.cpp#L1837) |
| `camera_offset` | float x2 | `0, 0` | Camera offset (two values). | [L1843](../../src/freelancer/Client/Common/client_cliobj.cpp#L1843) |
| `camera_angular_slerp_multiplier` | float | 0.04 | Camera rotation smoothing. | [L1850](../../src/freelancer/Client/Common/client_cliobj.cpp#L1850) |
| `camera_angular_acceleration` | float | 0.07 | Camera angular acceleration. | [L1856](../../src/freelancer/Client/Common/client_cliobj.cpp#L1856) |
| `camera_horizontal_turn_angle` | float (degrees) | 0.2 rad | Horizontal look-ahead angle; clamped `0..90`, stored in radians. | [L1862](../../src/freelancer/Client/Common/client_cliobj.cpp#L1862) |
| `camera_vertical_turn_up_angle` | float (degrees) | 0.2 rad | Upward angle; same treatment. | [L1868](../../src/freelancer/Client/Common/client_cliobj.cpp#L1868) |
| `camera_vertical_turn_down_angle` | float (degrees) | 0.2 rad | Downward angle; same treatment. | [L1874](../../src/freelancer/Client/Common/client_cliobj.cpp#L1874) |
| `camera_turn_look_ahead_slerp_amount` | float | 0.5 | Smoothing of the look-ahead; stored unchanged. | [L1880](../../src/freelancer/Client/Common/client_cliobj.cpp#L1880) |

## 4. `[Solar]`

[FCliSolar::ReadUnknown, L1978](../../src/freelancer/Client/Common/client_cliobj.cpp#L1977).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shape_name` | str (whole value), max 31 chars | `DEFAULT_TEXTURE` | Name of the nav-map shape used for this solar. | [L1982](../../src/freelancer/Client/Common/client_cliobj.cpp#L1982) |
| `infocard_ids` | int | 0 | Infocard string id (the same field is also written by `ids_info`, but `ids_info` is consumed by Common first and does not reach this code). | [L2001](../../src/freelancer/Client/Common/client_cliobj.cpp#L2001) |
| `open_sound` | id (`str`) | empty | Sound when the object (a door/gate) opens. | [L2007](../../src/freelancer/Client/Common/client_cliobj.cpp#L2007) |
| `close_sound` | id (`str`) | empty | Sound when it closes. | [L2013](../../src/freelancer/Client/Common/client_cliobj.cpp#L2013) |
| `animated_textures` | bool | false | The solar's material uses animated textures. | [L2019](../../src/freelancer/Client/Common/client_cliobj.cpp#L2019) |

## 5. `[DynamicAsteroid]`

[FCliDynamicAsteroid::ReadUnknown, L2238](../../src/freelancer/Client/Common/client_cliobj.cpp#L2237).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particle_effect` | id (`str`) | none | `[Effect]` nickname of the particle effect attached to the asteroid. Giving the key also sets the "has effect" flag. | [L2242](../../src/freelancer/Client/Common/client_cliobj.cpp#L2242) |

## 6. `[Engine]`

[FCliEngine::ReadUnknown, L3242](../../src/freelancer/Client/Common/client_cliobj.cpp#L3240). All `*_sound` values are sound nicknames and all `*_effect` values are `[Effect]` nicknames. The three `*_range` keys take two integers `low, high`; if `low` is greater than `high` the reader logs "<key> out of order!" and sets `high` to `low`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `flame_effect` | id (`str[0]`) | empty | Engine flame effect. | [L3245](../../src/freelancer/Client/Common/client_cliobj.cpp#L3245) |
| `trail_effect` | id (`str[0]`) | empty | Engine trail for non-player ships. | [L3251](../../src/freelancer/Client/Common/client_cliobj.cpp#L3251) |
| `trail_effect_player` | id (`str[0]`) | empty | Trail for the player's ship. | [L3257](../../src/freelancer/Client/Common/client_cliobj.cpp#L3257) |
| `cruise_disrupt_effect` | id (`str[0]`) | empty | Effect when cruise is disrupted. | [L3263](../../src/freelancer/Client/Common/client_cliobj.cpp#L3263) |
| `inside_sound_cone` | int | 0 | Inner cone angle of the engine sound (degrees). | [L3269](../../src/freelancer/Client/Common/client_cliobj.cpp#L3269) |
| `outside_sound_cone` | int | 360 | Outer cone angle. | [L3275](../../src/freelancer/Client/Common/client_cliobj.cpp#L3275) |
| `outside_cone_attenuation` | float | 0 | Attenuation outside the outer cone. | [L3281](../../src/freelancer/Client/Common/client_cliobj.cpp#L3281) |
| `rumble_sound` | id (`str`) | empty | Rumble loop. | [L3287](../../src/freelancer/Client/Common/client_cliobj.cpp#L3287) |
| `rumble_pitch_range` | int x2 | `0, 0` | Pitch range of the rumble. | [L3293](../../src/freelancer/Client/Common/client_cliobj.cpp#L3293) |
| `rumble_atten_range` | int x2 | `0, 0` | Attenuation range of the rumble. | [L3299](../../src/freelancer/Client/Common/client_cliobj.cpp#L3299) |
| `character_start_sound` | id (`str`) | empty | Engine start sound. | [L3305](../../src/freelancer/Client/Common/client_cliobj.cpp#L3305) |
| `character_loop_sound` | id (`str`) | empty | Engine running loop. | [L3311](../../src/freelancer/Client/Common/client_cliobj.cpp#L3311) |
| `character_pitch_range` | int x2 | `0, 0` | Pitch range of the loop. | [L3317](../../src/freelancer/Client/Common/client_cliobj.cpp#L3317) |
| `cruise_start_sound` | id (`str`) | empty | Cruise engine start. | [L3324](../../src/freelancer/Client/Common/client_cliobj.cpp#L3324) |
| `cruise_loop_sound` | id (`str`) | empty | Cruise loop. | [L3330](../../src/freelancer/Client/Common/client_cliobj.cpp#L3330) |
| `cruise_stop_sound` | id (`str`) | empty | Cruise stop. | [L3336](../../src/freelancer/Client/Common/client_cliobj.cpp#L3336) |
| `cruise_disrupt_sound` | id (`str`) | empty | Cruise disruption. | [L3342](../../src/freelancer/Client/Common/client_cliobj.cpp#L3342) |
| `cruise_backfire_sound` | id (`str`) | empty | Engine backfire. | [L3348](../../src/freelancer/Client/Common/client_cliobj.cpp#L3348) |
| `engine_kill_sound` | id (`str`) | empty | Engine shut-off. | [L3354](../../src/freelancer/Client/Common/client_cliobj.cpp#L3354) |

## 7. `[ShieldGenerator]`

[FCliShieldGenerator::ReadUnknown, L2954](../../src/freelancer/Client/Common/client_cliobj.cpp#L2953).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shield_collapse_particle` | id (`str`) | empty | `[Effect]` nickname played when the shield collapses. | [L2958](../../src/freelancer/Client/Common/client_cliobj.cpp#L2958) |
| `shield_collapse_sound` | id (`str`) | empty | Sound on collapse. | [L2964](../../src/freelancer/Client/Common/client_cliobj.cpp#L2964) |
| `shield_rebuilt_sound` | id (`str`) | empty | Sound when the shield is rebuilt. | [L2970](../../src/freelancer/Client/Common/client_cliobj.cpp#L2970) |
| `shield_hit_effects` | float, then ids (`str[1..]`) | - | Same shape and selection rule as `surface_hit_effects` (section 2): `<threshold>, <effect>, ...`, one record per key, repeatable; played when the shield is hit (the compared value is supplied by the shield-hit code). | [L2976](../../src/freelancer/Client/Common/client_cliobj.cpp#L2976) |

## 8. `[Thruster]`

[FCliEQThruster::ReadUnknown, L2342](../../src/freelancer/Client/Common/client_cliobj.cpp#L2341).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the thruster flame. | [L2346](../../src/freelancer/Client/Common/client_cliobj.cpp#L2346) |
| `hp_particles` | cstr | empty | Hardpoint name on which the particles are placed. | [L2352](../../src/freelancer/Client/Common/client_cliobj.cpp#L2352) |

## 9. `[Gun]`, `[MineDropper]`, `[CounterMeasureDropper]` (launchers)

[FCliLauncher::ReadUnknown, L3075](../../src/freelancer/Client/Common/client_cliobj.cpp#L3073); `[Gun]` adds `turret_sound` ([FCliGun::ReadUnknown, L3169](../../src/freelancer/Client/Common/client_cliobj.cpp#L3167)). Loading a launcher also loads the companion of the equipment named by its `projectile_archetype`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `flash_radius` | float | 4.0 | Radius of the muzzle-flash light. | [L3078](../../src/freelancer/Client/Common/client_cliobj.cpp#L3078) |
| `light_anim` | str (whole value), max 31 chars | empty | Name of a light animation from `fx\lightanim.ini` ([client-world-fx-effects.md](client-world-fx-effects.md#2-light-animations-fxlightanimini)). | [L3084](../../src/freelancer/Client/Common/client_cliobj.cpp#L3084) |
| `flash_particle_name` | id (`str`) | empty | `[Effect]` nickname of the muzzle flash. | [L3090](../../src/freelancer/Client/Common/client_cliobj.cpp#L3090) |
| `dry_fire_sound` | id (`str`) | empty | Sound when firing with no energy/ammunition. | [L3096](../../src/freelancer/Client/Common/client_cliobj.cpp#L3096) |
| `turret_sound` (`[Gun]` only) | id (`str`) | empty | Turret rotation sound. | [L3172](../../src/freelancer/Client/Common/client_cliobj.cpp#L3172) |

## 10. `[Light]`

[FCliEQLight::ReadUnknown, L2424](../../src/freelancer/Client/Common/client_cliobj.cpp#L2423). Colours are 0..255 floats divided by 255.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | float x3 | `0, 0, 0` | Bulb colour. While `glow_color` is still all zero, `color` also sets it. | [L2431](../../src/freelancer/Client/Common/client_cliobj.cpp#L2431) |
| `glow_color` | float x3 | `0, 0, 0` | Glow colour. | [L2450](../../src/freelancer/Client/Common/client_cliobj.cpp#L2450) |
| `min_color` | float x3 | `0, 0, 0` | Colour at the dimmest point of a blink. | [L2461](../../src/freelancer/Client/Common/client_cliobj.cpp#L2461) |
| `avg_delay` | float | 0 | Average delay between blinks. | [L2472](../../src/freelancer/Client/Common/client_cliobj.cpp#L2472) |
| `intensity` | float | 0 | Light intensity. | [L2478](../../src/freelancer/Client/Common/client_cliobj.cpp#L2478) |
| `bulb_size` | float | 1.0 | Size of the bulb sprite. | [L2484](../../src/freelancer/Client/Common/client_cliobj.cpp#L2484) |
| `glow_size` | float | 1.0 | Size of the glow sprite. | [L2490](../../src/freelancer/Client/Common/client_cliobj.cpp#L2490) |
| `blink_duration` | float | 0.3 | Duration of a blink. | [L2496](../../src/freelancer/Client/Common/client_cliobj.cpp#L2496) |
| `flare_cone` | float x2 (degrees) | cosines `-1, -1` | Two cone angles; the cosine of value 1 and of value 0 are stored. | [L2502](../../src/freelancer/Client/Common/client_cliobj.cpp#L2502) |
| `lightsource_cone` | float | 180 | Cone angle of the light source (degrees, stored unchanged). | [L2515](../../src/freelancer/Client/Common/client_cliobj.cpp#L2515) |

## 11. `[Tractor]`

[FCliTractor::ReadUnknown, L2276](../../src/freelancer/Client/Common/client_cliobj.cpp#L2275).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | byte x3 | `255, 255, 255` | Beam colour (low 8 bits of each truncated value). | [L2281](../../src/freelancer/Client/Common/client_cliobj.cpp#L2281) |
| `operating_effect` | id (`str`) | empty | `[Effect]` nickname of the beam effect. | [L2289](../../src/freelancer/Client/Common/client_cliobj.cpp#L2289) |
| `tractor_complete_snd` | id (`str`) | empty | Sound when a pull completes. | [L2295](../../src/freelancer/Client/Common/client_cliobj.cpp#L2295) |

## 12. `[AttachedFX]`

[FCliEQAttachedFX::ReadUnknown, L2171](../../src/freelancer/Client/Common/client_cliobj.cpp#L2170).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the attached effect. | [L2175](../../src/freelancer/Client/Common/client_cliobj.cpp#L2175) |
| `use_throttle` | bool | false | The effect follows the throttle. | [L2181](../../src/freelancer/Client/Common/client_cliobj.cpp#L2181) |

## 13. `[InternalFX]`

[FCliInternalFx::ReadUnknown, L2610](../../src/freelancer/Client/Common/client_cliobj.cpp#L2609). Unlike `[Engine]`, the cone values are floats.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `use_sound` | id (`str`) | empty | Sound played when the equipment is used. | [L2614](../../src/freelancer/Client/Common/client_cliobj.cpp#L2614) |
| `inside_sound_cone` | float | 360 | Inner cone angle. | [L2620](../../src/freelancer/Client/Common/client_cliobj.cpp#L2620) |
| `outside_sound_cone` | float | 360 | Outer cone angle. | [L2626](../../src/freelancer/Client/Common/client_cliobj.cpp#L2626) |
| `outside_cone_attenuation` | float | 0 | Attenuation outside the outer cone. | [L2632](../../src/freelancer/Client/Common/client_cliobj.cpp#L2632) |

## 14. `[RepairDroid]`

[FCliRepairDroid::ReadUnknown, L2887](../../src/freelancer/Client/Common/client_cliobj.cpp#L2886).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `active_effect` | id (`str`) | empty | `[Effect]` nickname played while repairing. | [L2891](../../src/freelancer/Client/Common/client_cliobj.cpp#L2891) |

## 15. `[TradeLane]`

[FCliTradeLane::ReadUnknown, L3461](../../src/freelancer/Client/Common/client_cliobj.cpp#L3459): sixteen id keys (table at L3463) and seven float keys (table at L3497). All `tl_*` values are stored as hashed nicknames (effects or sounds) and looked up when a lane is used.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `tl_player_enter`, `tl_player_travel`, `tl_player_splash`, `tl_player_exit`, `tl_player_disrupt` | id (`str`) | empty | Effects (or sounds) for the player in a lane: enter, travel, splash, exit, disrupt. | [L3470](../../src/freelancer/Client/Common/client_cliobj.cpp#L3470) |
| `tl_ship_enter`, `tl_ship_travel`, `tl_ship_splash`, `tl_ship_exit`, `tl_ship_disrupt` | id (`str`) | empty | The same for other ships. | [L3475](../../src/freelancer/Client/Common/client_cliobj.cpp#L3475) |
| `tl_ring_active`, `tl_ring_shield`, `tl_ring_tube` | id (`str`) | empty | Effects of the lane ring (active, shield, tube). | [L3480](../../src/freelancer/Client/Common/client_cliobj.cpp#L3480) |
| `tl_ring_active_start`, `tl_ring_active_loop`, `tl_ring_active_end` | id (`str`) | empty | Ring activation start, loop and end (effect or sound nicknames; the loader does not distinguish them). | [L3483](../../src/freelancer/Client/Common/client_cliobj.cpp#L3483) |
| `secs_before_enter` | float | 1.0 | Delay before the enter effect. | [L3504](../../src/freelancer/Client/Common/client_cliobj.cpp#L3504) |
| `secs_before_exit` | float | 1.0 | Delay before the exit effect. | [L3505](../../src/freelancer/Client/Common/client_cliobj.cpp#L3505) |
| `secs_before_splash` | float | 1.0 | Delay before the splash effect. | [L3506](../../src/freelancer/Client/Common/client_cliobj.cpp#L3506) |
| `activation_start` | float | 600 | Activation parameter (start). | [L3507](../../src/freelancer/Client/Common/client_cliobj.cpp#L3507) |
| `activation_end` | float | 300 | Activation parameter (end). | [L3508](../../src/freelancer/Client/Common/client_cliobj.cpp#L3508) |
| `spin_max` | float | 50 | Maximum spin of the ring. | [L3509](../../src/freelancer/Client/Common/client_cliobj.cpp#L3509) |
| `spin_accel` | float | 25 | Spin acceleration of the ring. | [L3510](../../src/freelancer/Client/Common/client_cliobj.cpp#L3510) |

## 16. `[Munition]`, `[Mine]`, `[CounterMeasure]`

`[Mine]` and `[CounterMeasure]` use `FCliProj` ([L2099](../../src/freelancer/Client/Common/client_cliobj.cpp#L2099)) and accept the first three keys; `[Munition]` (`FCliMunition`, [L2674](../../src/freelancer/Client/Common/client_cliobj.cpp#L2674)) accepts all five.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `const_effect_delay` | float | 0 | Delay before the constant (trail) effect starts. | [L2112](../../src/freelancer/Client/Common/client_cliobj.cpp#L2112) |
| `const_effect` | id (`str`) | empty | `[Effect]` nickname of the effect that accompanies the projectile. | [L2118](../../src/freelancer/Client/Common/client_cliobj.cpp#L2118) |
| `one_shot_sound` | id (`str`) | empty | Sound played once when the projectile is launched. | [L2124](../../src/freelancer/Client/Common/client_cliobj.cpp#L2124) |
| `munition_hit_effect` (munition only) | id (`str`) | - | `[Effect]` nickname played on impact; repeatable, all are kept and one is chosen at random. | [L2697](../../src/freelancer/Client/Common/client_cliobj.cpp#L2697) |
| `HP_trail_parent` (munition only) | cstr | empty | Hardpoint of the launcher that the trail follows. | [L2703](../../src/freelancer/Client/Common/client_cliobj.cpp#L2703) |

Example (synthetic):

```ini
[Gun]
nickname = demo_gun
flash_particle_name = demo_muzzle
light_anim = demo_flash_light
dry_fire_sound = demo_dryfire

[Munition]
nickname = demo_shot
const_effect = demo_shot_trail
munition_hit_effect = demo_hit_a
munition_hit_effect = demo_hit_b
```
