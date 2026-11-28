# Client companion keys of archetype records (`ICliObj::ReadUnknown`, `[LOD]`)

Archetype files (ships, solars, asteroids, equipment, explosions) are read by Common's archetype loader ([archetypes-and-equipment.md](archetypes-and-equipment.md)). In the client every record also carries a **companion** object (`Archetype::ICliObj`, created by the client's factory) that holds the data only the client needs: effect and sound references, cockpit and camera parameters, LOD ranges, light parameters. This page lists the keys the companions understand and the `[LOD]` section. The system-file readers are in [client-world-fx.md](client-world-fx.md), the effects these keys refer to are in [client-world-fx-effects.md](client-world-fx-effects.md).

**File location / how it is found.** The same files and `[Data]` keys as the archetype records (`equipment`, `solar`, `ships`, `asteroids`, `explosions`; see [freelancer-ini.md](freelancer-ini.md)), read through `INI_Reader` ([parsers.md](parsers.md)). Nothing is read by the client from a separate file. Notation (`str`, `id`, `float`, ...) is explained in [client-world-fx.md](client-world-fx.md#notation); `id` values here are nicknames of effects (`[Effect]`), sounds or meshes, hashed with `CreateID`, and **their existence is not checked when the key is read**.

## How the companion is reached

* While a record's section is being read, Common offers every key to the record class first (`Root::read` and the leaf classes, [common_archetype.cpp:457](../../src/Common/Archetypes/common_archetype.cpp#L457)). Only a key that the record class does **not** consume falls through to `Companion->ReadUnknown(reader)` ([common_archetype.cpp:531](../../src/Common/Archetypes/common_archetype.cpp#L531)). A key that Common already handles (for example `ids_info`) therefore never reaches the companion even if the companion code also tests it.
* Each companion class first calls its base class, so the generic keys of section 2 are accepted by every record kind. A key nobody consumes is ignored without a message by the client (what the loader does with the `false` result is described in [archetypes-and-equipment.md](archetypes-and-equipment.md)).
* A `[LOD]` section is not read by Common: the loader hands it to the companion of the last record that was inserted successfully ([common_archetypeloader.cpp:428](../../src/Common/Archetypes/common_archetypeloader.cpp#L428)), so it must follow the record it belongs to.
* Records marked "inherit" copy the donor's companion fields too, so a key given in the donor is inherited ([archetypes-and-equipment.md](archetypes-and-equipment.md)).

The companion class is chosen by the section kind ([FCliObjFactory::Create, client_cliobj.cpp:3641](../../src/freelancer/Client/Common/client_cliobj.cpp#L3641)):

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

[ApplyLodSection, client_cliobj.cpp:138](../../src/freelancer/Client/Common/client_cliobj.cpp#L138). Each `[LOD]` block describes the LOD ranges of one sub-object of the model.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `obj` | str (whole value) | - | Starts a new LOD node for the sub-object with this name (its CRC-32 is stored). **Only the last `obj` of a block is kept**; earlier nodes of the same block are dropped. `LODranges` before the first `obj` apply to an anonymous node (CRC 0). | [L146](../../src/freelancer/Client/Common/client_cliobj.cpp#L146) |
| `LODranges` | up to 8 floats | - | Camera distances at which each successive LOD level of the model is used; the list is closed with -1 internally. At the end of a `[LOD]` block a node whose first range is negative is discarded. Fewer than three values set `MinSpecLOD` to 0. | [L107](../../src/freelancer/Client/Common/client_cliobj.cpp#L107) |
| `MinSpecLOD` | int | 1 | LOD level capped on minimum-spec machines; applies to the current node, so it must follow `obj`/`LODranges`. Ignored when there is no node yet. | [L127](../../src/freelancer/Client/Common/client_cliobj.cpp#L127) |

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

[client_cliobj.cpp:1338](../../src/freelancer/Client/Common/client_cliobj.cpp#L1338).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `material_library` | str (whole value), optional int `[2]` | none | Adds a material library (path) to load for the model; repeatable. If a third parameter is present it is read as the library id (otherwise -1), but the **whole value text, commas included,** is still used as the path. | [L1341](../../src/freelancer/Client/Common/client_cliobj.cpp#L1341) |
| `LODranges`, `MinSpecLOD` | see section 1 | - | Same as in a `[LOD]` block. | [L1351](../../src/freelancer/Client/Common/client_cliobj.cpp#L1351) |
| `distance_render` | float | -1 | Stored (and copied by `inherit`), but no code in `src/` reads it back. Not validated. | [L1354](../../src/freelancer/Client/Common/client_cliobj.cpp#L1354) |
| `envmap_material` | str (whole value) | empty | Name of the environment-map material; a non-empty value enables environment mapping for the model ([gf_object_ship.cpp:397](../../src/freelancer/Client/GameFlow/gf_object_ship.cpp#L397)). | [L1360](../../src/freelancer/Client/Common/client_cliobj.cpp#L1360) |
| `surface_hit_effects` | float, then ids (`str[1..]`) | - | `surface_hit_effects = <threshold>, <effect>, <effect>, ...`: one record per key (repeatable). The effects are `[Effect]` nicknames. The record is chosen by comparing a damage value (the damage of a collision, or the `hull_damage` of a munition that hits the object) with the thresholds: the records are scanned in file order and the last one whose threshold is not above the value is used, so list them in ascending order; a value below the first threshold plays nothing; one effect of the chosen record is picked at random ([client_cliobj.cpp:1683](../../src/freelancer/Client/Common/client_cliobj.cpp#L1683), [client_gameobj.cpp:472](../../src/freelancer/Client/Space/client_gameobj.cpp#L472)). | [L1366](../../src/freelancer/Client/Common/client_cliobj.cpp#L1366) |

## 3. `[Ship]`

[FCliShip::ReadUnknown, L1802](../../src/freelancer/Client/Common/client_cliobj.cpp#L1802). The three turn angles are given in degrees, clamped to `0..90` and stored in radians ([ship_camera_params.cpp:19](../../src/freelancer/Client/Space/Cameras/ship_camera_params.cpp#L19)); a NaN is kept.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `bay_doors_open_snd` | id (`str`) | empty | Sound played when the bay doors open. | [L1807](../../src/freelancer/Client/Common/client_cliobj.cpp#L1807) |
| `bay_doors_close_snd` | id (`str`) | empty | Sound when they close. | [L1813](../../src/freelancer/Client/Common/client_cliobj.cpp#L1813) |
| `cockpit` | cstr (whole value) | empty | Cockpit INI used in first-person view (data-path relative, for example under `cockpits\<nation>\`); read by the camera loaders listed in [client-ui-config.md](client-ui-config.md). | [L1819](../../src/freelancer/Client/Common/client_cliobj.cpp#L1819) |
| `pilot_mesh` | id (`str`) | empty | Mesh of the pilot model. | [L1825](../../src/freelancer/Client/Common/client_cliobj.cpp#L1825) |
| `camera_offset` | float x2 | `0, 0` | Camera offset (two values). | [L1831](../../src/freelancer/Client/Common/client_cliobj.cpp#L1831) |
| `camera_angular_slerp_multiplier` | float | 0.04 | Camera rotation smoothing. | [L1838](../../src/freelancer/Client/Common/client_cliobj.cpp#L1838) |
| `camera_angular_acceleration` | float | 0.07 | Camera angular acceleration. | [L1844](../../src/freelancer/Client/Common/client_cliobj.cpp#L1844) |
| `camera_horizontal_turn_angle` | float (degrees) | 0.2 rad | Horizontal look-ahead angle; clamped `0..90`, stored in radians. | [L1850](../../src/freelancer/Client/Common/client_cliobj.cpp#L1850) |
| `camera_vertical_turn_up_angle` | float (degrees) | 0.2 rad | Upward angle; same treatment. | [L1856](../../src/freelancer/Client/Common/client_cliobj.cpp#L1856) |
| `camera_vertical_turn_down_angle` | float (degrees) | 0.2 rad | Downward angle; same treatment. | [L1862](../../src/freelancer/Client/Common/client_cliobj.cpp#L1862) |
| `camera_turn_look_ahead_slerp_amount` | float | 0.5 | Smoothing of the look-ahead; stored unchanged. | [L1868](../../src/freelancer/Client/Common/client_cliobj.cpp#L1868) |

## 4. `[Solar]`

[FCliSolar::ReadUnknown, L1965](../../src/freelancer/Client/Common/client_cliobj.cpp#L1965).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shape_name` | str (whole value), max 31 chars | `DEFAULT_TEXTURE` | Name of the nav-map shape used for this solar. | [L1970](../../src/freelancer/Client/Common/client_cliobj.cpp#L1970) |
| `infocard_ids` | int | 0 | Infocard string id (the same field is also written by `ids_info`, but `ids_info` is consumed by Common first and does not reach this code). | [L1989](../../src/freelancer/Client/Common/client_cliobj.cpp#L1989) |
| `open_sound` | id (`str`) | empty | Sound when the object (a door/gate) opens. | [L1995](../../src/freelancer/Client/Common/client_cliobj.cpp#L1995) |
| `close_sound` | id (`str`) | empty | Sound when it closes. | [L2001](../../src/freelancer/Client/Common/client_cliobj.cpp#L2001) |
| `animated_textures` | bool | false | The solar's material uses animated textures. | [L2007](../../src/freelancer/Client/Common/client_cliobj.cpp#L2007) |

## 5. `[DynamicAsteroid]`

[FCliDynamicAsteroid::ReadUnknown, L2225](../../src/freelancer/Client/Common/client_cliobj.cpp#L2225).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particle_effect` | id (`str`) | none | `[Effect]` nickname of the particle effect attached to the asteroid. Giving the key also sets the "has effect" flag. | [L2230](../../src/freelancer/Client/Common/client_cliobj.cpp#L2230) |

## 6. `[Engine]`

[FCliEngine::ReadUnknown, L3236](../../src/freelancer/Client/Common/client_cliobj.cpp#L3236). All `*_sound` values are sound nicknames and all `*_effect` values are `[Effect]` nicknames. The three `*_range` keys take two integers `low, high`; if `low` is greater than `high` the reader logs "<key> out of order!" and sets `high` to `low`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `flame_effect` | id (`str[0]`) | empty | Engine flame effect. | [L3241](../../src/freelancer/Client/Common/client_cliobj.cpp#L3241) |
| `trail_effect` | id (`str[0]`) | empty | Engine trail for non-player ships. | [L3247](../../src/freelancer/Client/Common/client_cliobj.cpp#L3247) |
| `trail_effect_player` | id (`str[0]`) | empty | Trail for the player's ship. | [L3253](../../src/freelancer/Client/Common/client_cliobj.cpp#L3253) |
| `cruise_disrupt_effect` | id (`str[0]`) | empty | Effect when cruise is disrupted. | [L3259](../../src/freelancer/Client/Common/client_cliobj.cpp#L3259) |
| `inside_sound_cone` | int | 0 | Inner cone angle of the engine sound (degrees). | [L3265](../../src/freelancer/Client/Common/client_cliobj.cpp#L3265) |
| `outside_sound_cone` | int | 360 | Outer cone angle. | [L3271](../../src/freelancer/Client/Common/client_cliobj.cpp#L3271) |
| `outside_cone_attenuation` | float | 0 | Attenuation outside the outer cone. | [L3277](../../src/freelancer/Client/Common/client_cliobj.cpp#L3277) |
| `rumble_sound` | id (`str`) | empty | Rumble loop. | [L3283](../../src/freelancer/Client/Common/client_cliobj.cpp#L3283) |
| `rumble_pitch_range` | int x2 | `0, 0` | Pitch range of the rumble. | [L3289](../../src/freelancer/Client/Common/client_cliobj.cpp#L3289) |
| `rumble_atten_range` | int x2 | `0, 0` | Attenuation range of the rumble. | [L3295](../../src/freelancer/Client/Common/client_cliobj.cpp#L3295) |
| `character_start_sound` | id (`str`) | empty | Engine start sound. | [L3301](../../src/freelancer/Client/Common/client_cliobj.cpp#L3301) |
| `character_loop_sound` | id (`str`) | empty | Engine running loop. | [L3307](../../src/freelancer/Client/Common/client_cliobj.cpp#L3307) |
| `character_pitch_range` | int x2 | `0, 0` | Pitch range of the loop. | [L3313](../../src/freelancer/Client/Common/client_cliobj.cpp#L3313) |
| `cruise_start_sound` | id (`str`) | empty | Cruise engine start. | [L3320](../../src/freelancer/Client/Common/client_cliobj.cpp#L3320) |
| `cruise_loop_sound` | id (`str`) | empty | Cruise loop. | [L3326](../../src/freelancer/Client/Common/client_cliobj.cpp#L3326) |
| `cruise_stop_sound` | id (`str`) | empty | Cruise stop. | [L3332](../../src/freelancer/Client/Common/client_cliobj.cpp#L3332) |
| `cruise_disrupt_sound` | id (`str`) | empty | Cruise disruption. | [L3338](../../src/freelancer/Client/Common/client_cliobj.cpp#L3338) |
| `cruise_backfire_sound` | id (`str`) | empty | Engine backfire. | [L3344](../../src/freelancer/Client/Common/client_cliobj.cpp#L3344) |
| `engine_kill_sound` | id (`str`) | empty | Engine shut-off. | [L3350](../../src/freelancer/Client/Common/client_cliobj.cpp#L3350) |

## 7. `[ShieldGenerator]`

[FCliShieldGenerator::ReadUnknown, L2951](../../src/freelancer/Client/Common/client_cliobj.cpp#L2951).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shield_collapse_particle` | id (`str`) | empty | `[Effect]` nickname played when the shield collapses. | [L2956](../../src/freelancer/Client/Common/client_cliobj.cpp#L2956) |
| `shield_collapse_sound` | id (`str`) | empty | Sound on collapse. | [L2962](../../src/freelancer/Client/Common/client_cliobj.cpp#L2962) |
| `shield_rebuilt_sound` | id (`str`) | empty | Sound when the shield is rebuilt. | [L2968](../../src/freelancer/Client/Common/client_cliobj.cpp#L2968) |
| `shield_hit_effects` | float, then ids (`str[1..]`) | - | Same shape and selection rule as `surface_hit_effects` (section 2): `<threshold>, <effect>, ...`, one record per key, repeatable; played when the shield is hit (the compared value is supplied by the shield-hit code). | [L2975](../../src/freelancer/Client/Common/client_cliobj.cpp#L2975) |

## 8. `[Thruster]`

[FCliEQThruster::ReadUnknown, L2329](../../src/freelancer/Client/Common/client_cliobj.cpp#L2329).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the thruster flame. | [L2334](../../src/freelancer/Client/Common/client_cliobj.cpp#L2334) |
| `hp_particles` | cstr | empty | Hardpoint name on which the particles are placed. | [L2340](../../src/freelancer/Client/Common/client_cliobj.cpp#L2340) |

## 9. `[Gun]`, `[MineDropper]`, `[CounterMeasureDropper]` (launchers)

[FCliLauncher::ReadUnknown, L3069](../../src/freelancer/Client/Common/client_cliobj.cpp#L3069); `[Gun]` adds `turret_sound` ([FCliGun::ReadUnknown, L3163](../../src/freelancer/Client/Common/client_cliobj.cpp#L3163)). Loading a launcher also loads the companion of the equipment named by its `projectile_archetype`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `flash_radius` | float | 4.0 | Radius of the muzzle-flash light. | [L3074](../../src/freelancer/Client/Common/client_cliobj.cpp#L3074) |
| `light_anim` | str (whole value), max 31 chars | empty | Name of a light animation from `fx\lightanim.ini` ([client-world-fx-effects.md](client-world-fx-effects.md#2-light-animations-fxlightanimini)). | [L3080](../../src/freelancer/Client/Common/client_cliobj.cpp#L3080) |
| `flash_particle_name` | id (`str`) | empty | `[Effect]` nickname of the muzzle flash. | [L3086](../../src/freelancer/Client/Common/client_cliobj.cpp#L3086) |
| `dry_fire_sound` | id (`str`) | empty | Sound when firing with no energy/ammunition. | [L3092](../../src/freelancer/Client/Common/client_cliobj.cpp#L3092) |
| `turret_sound` (`[Gun]` only) | id (`str`) | empty | Turret rotation sound. | [L3168](../../src/freelancer/Client/Common/client_cliobj.cpp#L3168) |

## 10. `[Light]`

[FCliEQLight::ReadUnknown, L2425](../../src/freelancer/Client/Common/client_cliobj.cpp#L2425). Colours are 0..255 floats divided by 255.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | float x3 | `0, 0, 0` | Bulb colour. While `glow_color` is still all zero, `color` also sets it. | [L2433](../../src/freelancer/Client/Common/client_cliobj.cpp#L2433) |
| `glow_color` | float x3 | `0, 0, 0` | Glow colour. | [L2452](../../src/freelancer/Client/Common/client_cliobj.cpp#L2452) |
| `min_color` | float x3 | `0, 0, 0` | Colour at the dimmest point of a blink. | [L2463](../../src/freelancer/Client/Common/client_cliobj.cpp#L2463) |
| `avg_delay` | float | 0 | Average delay between blinks. | [L2474](../../src/freelancer/Client/Common/client_cliobj.cpp#L2474) |
| `intensity` | float | 0 | Light intensity. | [L2480](../../src/freelancer/Client/Common/client_cliobj.cpp#L2480) |
| `bulb_size` | float | 1.0 | Size of the bulb sprite. | [L2486](../../src/freelancer/Client/Common/client_cliobj.cpp#L2486) |
| `glow_size` | float | 1.0 | Size of the glow sprite. | [L2492](../../src/freelancer/Client/Common/client_cliobj.cpp#L2492) |
| `blink_duration` | float | 0.3 | Duration of a blink. | [L2498](../../src/freelancer/Client/Common/client_cliobj.cpp#L2498) |
| `flare_cone` | float x2 (degrees) | cosines `-1, -1` | Two cone angles; the cosine of value 1 and of value 0 are stored. | [L2504](../../src/freelancer/Client/Common/client_cliobj.cpp#L2504) |
| `lightsource_cone` | float | 180 | Cone angle of the light source (degrees, stored unchanged). | [L2517](../../src/freelancer/Client/Common/client_cliobj.cpp#L2517) |

## 11. `[Tractor]`

[FCliTractor::ReadUnknown, L2263](../../src/freelancer/Client/Common/client_cliobj.cpp#L2263).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | byte x3 | `255, 255, 255` | Beam colour (low 8 bits of each truncated value). | [L2269](../../src/freelancer/Client/Common/client_cliobj.cpp#L2269) |
| `operating_effect` | id (`str`) | empty | `[Effect]` nickname of the beam effect. | [L2277](../../src/freelancer/Client/Common/client_cliobj.cpp#L2277) |
| `tractor_complete_snd` | id (`str`) | empty | Sound when a pull completes. | [L2283](../../src/freelancer/Client/Common/client_cliobj.cpp#L2283) |

## 12. `[AttachedFX]`

[FCliEQAttachedFX::ReadUnknown, L2158](../../src/freelancer/Client/Common/client_cliobj.cpp#L2158).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the attached effect. | [L2163](../../src/freelancer/Client/Common/client_cliobj.cpp#L2163) |
| `use_throttle` | bool | false | The effect follows the throttle. | [L2169](../../src/freelancer/Client/Common/client_cliobj.cpp#L2169) |

## 13. `[InternalFX]`

[FCliInternalFx::ReadUnknown, L2611](../../src/freelancer/Client/Common/client_cliobj.cpp#L2611). Unlike `[Engine]`, the cone values are floats.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `use_sound` | id (`str`) | empty | Sound played when the equipment is used. | [L2616](../../src/freelancer/Client/Common/client_cliobj.cpp#L2616) |
| `inside_sound_cone` | float | 360 | Inner cone angle. | [L2622](../../src/freelancer/Client/Common/client_cliobj.cpp#L2622) |
| `outside_sound_cone` | float | 360 | Outer cone angle. | [L2628](../../src/freelancer/Client/Common/client_cliobj.cpp#L2628) |
| `outside_cone_attenuation` | float | 0 | Attenuation outside the outer cone. | [L2634](../../src/freelancer/Client/Common/client_cliobj.cpp#L2634) |

## 14. `[RepairDroid]`

[FCliRepairDroid::ReadUnknown, L2888](../../src/freelancer/Client/Common/client_cliobj.cpp#L2888).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `active_effect` | id (`str`) | empty | `[Effect]` nickname played while repairing. | [L2893](../../src/freelancer/Client/Common/client_cliobj.cpp#L2893) |

## 15. `[TradeLane]`

[FCliTradeLane::ReadUnknown, L3455](../../src/freelancer/Client/Common/client_cliobj.cpp#L3455): sixteen id keys (table at L3463) and seven float keys (table at L3497). All `tl_*` values are stored as hashed nicknames (effects or sounds) and looked up when a lane is used.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `tl_player_enter`, `tl_player_travel`, `tl_player_splash`, `tl_player_exit`, `tl_player_disrupt` | id (`str`) | empty | Effects (or sounds) for the player in a lane: enter, travel, splash, exit, disrupt. | [L3466](../../src/freelancer/Client/Common/client_cliobj.cpp#L3466) |
| `tl_ship_enter`, `tl_ship_travel`, `tl_ship_splash`, `tl_ship_exit`, `tl_ship_disrupt` | id (`str`) | empty | The same for other ships. | [L3471](../../src/freelancer/Client/Common/client_cliobj.cpp#L3471) |
| `tl_ring_active`, `tl_ring_shield`, `tl_ring_tube` | id (`str`) | empty | Effects of the lane ring (active, shield, tube). | [L3476](../../src/freelancer/Client/Common/client_cliobj.cpp#L3476) |
| `tl_ring_active_start`, `tl_ring_active_loop`, `tl_ring_active_end` | id (`str`) | empty | Ring activation start, loop and end (effect or sound nicknames; the loader does not distinguish them). | [L3479](../../src/freelancer/Client/Common/client_cliobj.cpp#L3479) |
| `secs_before_enter` | float | 1.0 | Delay before the enter effect. | [L3500](../../src/freelancer/Client/Common/client_cliobj.cpp#L3500) |
| `secs_before_exit` | float | 1.0 | Delay before the exit effect. | [L3501](../../src/freelancer/Client/Common/client_cliobj.cpp#L3501) |
| `secs_before_splash` | float | 1.0 | Delay before the splash effect. | [L3502](../../src/freelancer/Client/Common/client_cliobj.cpp#L3502) |
| `activation_start` | float | 600 | Activation parameter (start). | [L3503](../../src/freelancer/Client/Common/client_cliobj.cpp#L3503) |
| `activation_end` | float | 300 | Activation parameter (end). | [L3504](../../src/freelancer/Client/Common/client_cliobj.cpp#L3504) |
| `spin_max` | float | 50 | Maximum spin of the ring. | [L3505](../../src/freelancer/Client/Common/client_cliobj.cpp#L3505) |
| `spin_accel` | float | 25 | Spin acceleration of the ring. | [L3506](../../src/freelancer/Client/Common/client_cliobj.cpp#L3506) |

## 16. `[Munition]`, `[Mine]`, `[CounterMeasure]`

`[Mine]` and `[CounterMeasure]` use `FCliProj` ([L2087](../../src/freelancer/Client/Common/client_cliobj.cpp#L2087)) and accept the first three keys; `[Munition]` (`FCliMunition`, [L2676](../../src/freelancer/Client/Common/client_cliobj.cpp#L2676)) accepts all five.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `const_effect_delay` | float | 0 | Delay before the constant (trail) effect starts. | [L2100](../../src/freelancer/Client/Common/client_cliobj.cpp#L2100) |
| `const_effect` | id (`str`) | empty | `[Effect]` nickname of the effect that accompanies the projectile. | [L2106](../../src/freelancer/Client/Common/client_cliobj.cpp#L2106) |
| `one_shot_sound` | id (`str`) | empty | Sound played once when the projectile is launched. | [L2112](../../src/freelancer/Client/Common/client_cliobj.cpp#L2112) |
| `munition_hit_effect` (munition only) | id (`str`) | - | `[Effect]` nickname played on impact; repeatable, all are kept and one is chosen at random. | [L2699](../../src/freelancer/Client/Common/client_cliobj.cpp#L2699) |
| `HP_trail_parent` (munition only) | cstr | empty | Hardpoint of the launcher that the trail follows. | [L2705](../../src/freelancer/Client/Common/client_cliobj.cpp#L2705) |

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
