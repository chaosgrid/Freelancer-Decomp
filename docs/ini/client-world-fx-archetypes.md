# Client companion keys of archetype records (`ICliObj::ReadUnknown`, `[LOD]`)

Archetype files (ships, solars, asteroids, equipment, explosions) are read by Common's archetype loader ([archetypes-and-equipment.md](archetypes-and-equipment.md)). In the client every record also carries a **companion** object (`Archetype::ICliObj`, created by the client's factory) that holds the data only the client needs: effect and sound references, cockpit and camera parameters, LOD ranges, light parameters. This page lists the keys the companions understand and the `[LOD]` section. The system-file readers are in [client-world-fx.md](client-world-fx.md), the effects these keys refer to are in [client-world-fx-effects.md](client-world-fx-effects.md).

**File location / how it is found.** The same files and `[Data]` keys as the archetype records (`equipment`, `solar`, `ships`, `asteroids`, `explosions`; see [freelancer-ini.md](freelancer-ini.md)), read through `INI_Reader` ([parsers.md](parsers.md)). Nothing is read by the client from a separate file. Notation (`str`, `id`, `float`, ...) is explained in [client-world-fx.md](client-world-fx.md#notation); `id` values here are nicknames of effects (`[Effect]`), sounds or meshes, hashed with `CreateID`, and **their existence is not checked when the key is read**.

## How the companion is reached

* While a record's section is being read, Common offers every key to the record class first (`Root::read` and the leaf classes, [Archetype.cpp:441](../../src/Game/Common/Archetypes/Archetype.cpp#L441)). Only a key that the record class does **not** consume falls through to `Companion->ReadUnknown(reader)` ([Archetype.cpp:515](../../src/Game/Common/Archetypes/Archetype.cpp#L515)). A key that Common already handles (for example `ids_info`) therefore never reaches the companion even if the companion code also tests it.
* Each companion class first calls its base class, so the generic keys of section 2 are accepted by every record kind. A key nobody consumes is ignored without a message by the client (what the loader does with the `false` result is described in [archetypes-and-equipment.md](archetypes-and-equipment.md)).
* A `[LOD]` section is not read by Common: the loader hands it to the companion of the last record that was inserted successfully ([ArchetypeLoader.cpp:428](../../src/Game/Common/Archetypes/ArchetypeLoader.cpp#L428)), so it must follow the record it belongs to.
* Records marked "inherit" copy the donor's companion fields too, so a key given in the donor is inherited ([archetypes-and-equipment.md](archetypes-and-equipment.md)).

The companion class is chosen by the section kind ([FCliObjFactory::Create, CliArch.cpp:3636](../../src/Freelancer/Client/Common/CliArch.cpp#L3636)):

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

[ApplyLodSection, ArchLod.cpp:177](../../src/Freelancer/Client/Common/Graphics/ArchLod.cpp#L177). Each `[LOD]` block describes the LOD ranges of one sub-object of the model.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `obj` | str (whole value) | - | Starts a new LOD node for the sub-object with this name (its CRC-32 is stored). **Only the last `obj` of a block is kept**; earlier nodes of the same block are dropped. `LODranges` before the first `obj` apply to an anonymous node (CRC 0). | [L185](../../src/Freelancer/Client/Common/Graphics/ArchLod.cpp#L185) |
| `LODranges` | up to 8 floats | - | Camera distances at which each successive LOD level of the model is used; the list is closed with -1 internally. At the end of a `[LOD]` block a node whose first range is negative is discarded. Fewer than three values set `MinSpecLOD` to 0. | [L146](../../src/Freelancer/Client/Common/Graphics/ArchLod.cpp#L146) |
| `MinSpecLOD` | int | 1 | LOD level capped on minimum-spec machines; applies to the current node, so it must follow `obj`/`LODranges`. Ignored when there is no node yet. | [L166](../../src/Freelancer/Client/Common/Graphics/ArchLod.cpp#L166) |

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

[CliArch.cpp:1351](../../src/Freelancer/Client/Common/CliArch.cpp#L1351).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `material_library` | str (whole value), optional int `[2]` | none | Adds a material library (path) to load for the model; repeatable. If a third parameter is present it is read as the library id (otherwise -1), but the **whole value text, commas included,** is still used as the path. | [L1354](../../src/Freelancer/Client/Common/CliArch.cpp#L1354) |
| `LODranges`, `MinSpecLOD` | see section 1 | - | Same as in a `[LOD]` block. | [L1364](../../src/Freelancer/Client/Common/CliArch.cpp#L1364) |
| `distance_render` | float | -1 | Stored (and copied by `inherit`), but no code in `src/` reads it back. Not validated. | [L1367](../../src/Freelancer/Client/Common/CliArch.cpp#L1367) |
| `envmap_material` | str (whole value) | empty | Name of the environment-map material; a non-empty value enables environment mapping for the model ([ObjectShip.cpp:395](../../src/Freelancer/Client/GameFlow/ObjectShip.cpp#L395)). | [L1373](../../src/Freelancer/Client/Common/CliArch.cpp#L1373) |
| `surface_hit_effects` | float, then ids (`str[1..]`) | - | `surface_hit_effects = <threshold>, <effect>, <effect>, ...`: one record per key (repeatable). The effects are `[Effect]` nicknames. The record is chosen by comparing a damage value (the damage of a collision, or the `hull_damage` of a munition that hits the object) with the thresholds: the records are scanned in file order and the last one whose threshold is not above the value is used, so list them in ascending order; a value below the first threshold plays nothing; one effect of the chosen record is picked at random ([CliArch.cpp:1695](../../src/Freelancer/Client/Common/CliArch.cpp#L1695), [GameObj.cpp:555](../../src/Freelancer/Client/Space/Objects/GameObj.cpp#L555)). | [L1379](../../src/Freelancer/Client/Common/CliArch.cpp#L1379) |

## 3. `[Ship]`

[FCliShip::ReadUnknown, L1808](../../src/Freelancer/Client/Common/CliArch.cpp#L1808). The three turn angles are given in degrees, clamped to `0..90` and stored in radians ([CliArch.cpp:47](../../src/Freelancer/Client/Common/CliArch.cpp#L47)); a NaN is kept.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `bay_doors_open_snd` | id (`str`) | empty | Sound played when the bay doors open. | [L1813](../../src/Freelancer/Client/Common/CliArch.cpp#L1813) |
| `bay_doors_close_snd` | id (`str`) | empty | Sound when they close. | [L1819](../../src/Freelancer/Client/Common/CliArch.cpp#L1819) |
| `cockpit` | cstr (whole value) | empty | Cockpit INI used in first-person view (data-path relative, for example under `cockpits\<nation>\`); read by the camera loaders listed in [client-ui-config.md](client-ui-config.md). | [L1825](../../src/Freelancer/Client/Common/CliArch.cpp#L1825) |
| `pilot_mesh` | id (`str`) | empty | Mesh of the pilot model. | [L1831](../../src/Freelancer/Client/Common/CliArch.cpp#L1831) |
| `camera_offset` | float x2 | `0, 0` | Camera offset (two values). | [L1837](../../src/Freelancer/Client/Common/CliArch.cpp#L1837) |
| `camera_angular_slerp_multiplier` | float | 0.04 | Camera rotation smoothing. | [L1844](../../src/Freelancer/Client/Common/CliArch.cpp#L1844) |
| `camera_angular_acceleration` | float | 0.07 | Camera angular acceleration. | [L1850](../../src/Freelancer/Client/Common/CliArch.cpp#L1850) |
| `camera_horizontal_turn_angle` | float (degrees) | 0.2 rad | Horizontal look-ahead angle; clamped `0..90`, stored in radians. | [L1856](../../src/Freelancer/Client/Common/CliArch.cpp#L1856) |
| `camera_vertical_turn_up_angle` | float (degrees) | 0.2 rad | Upward angle; same treatment. | [L1862](../../src/Freelancer/Client/Common/CliArch.cpp#L1862) |
| `camera_vertical_turn_down_angle` | float (degrees) | 0.2 rad | Downward angle; same treatment. | [L1868](../../src/Freelancer/Client/Common/CliArch.cpp#L1868) |
| `camera_turn_look_ahead_slerp_amount` | float | 0.5 | Smoothing of the look-ahead; stored unchanged. | [L1874](../../src/Freelancer/Client/Common/CliArch.cpp#L1874) |

## 4. `[Solar]`

[FCliSolar::ReadUnknown, L1970](../../src/Freelancer/Client/Common/CliArch.cpp#L1970).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shape_name` | str (whole value), max 31 chars | `DEFAULT_TEXTURE` | Name of the nav-map shape used for this solar. | [L1975](../../src/Freelancer/Client/Common/CliArch.cpp#L1975) |
| `infocard_ids` | int | 0 | Infocard string id (the same field is also written by `ids_info`, but `ids_info` is consumed by Common first and does not reach this code). | [L1994](../../src/Freelancer/Client/Common/CliArch.cpp#L1994) |
| `open_sound` | id (`str`) | empty | Sound when the object (a door/gate) opens. | [L2000](../../src/Freelancer/Client/Common/CliArch.cpp#L2000) |
| `close_sound` | id (`str`) | empty | Sound when it closes. | [L2006](../../src/Freelancer/Client/Common/CliArch.cpp#L2006) |
| `animated_textures` | bool | false | The solar's material uses animated textures. | [L2012](../../src/Freelancer/Client/Common/CliArch.cpp#L2012) |

## 5. `[DynamicAsteroid]`

[FCliDynamicAsteroid::ReadUnknown, L2228](../../src/Freelancer/Client/Common/CliArch.cpp#L2228).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particle_effect` | id (`str`) | none | `[Effect]` nickname of the particle effect attached to the asteroid. Giving the key also sets the "has effect" flag. | [L2233](../../src/Freelancer/Client/Common/CliArch.cpp#L2233) |

## 6. `[Engine]`

[FCliEngine::ReadUnknown, L3231](../../src/Freelancer/Client/Common/CliArch.cpp#L3231). All `*_sound` values are sound nicknames and all `*_effect` values are `[Effect]` nicknames. The three `*_range` keys take two integers `low, high`; if `low` is greater than `high` the reader logs "<key> out of order!" and sets `high` to `low`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `flame_effect` | id (`str[0]`) | empty | Engine flame effect. | [L3236](../../src/Freelancer/Client/Common/CliArch.cpp#L3236) |
| `trail_effect` | id (`str[0]`) | empty | Engine trail for non-player ships. | [L3242](../../src/Freelancer/Client/Common/CliArch.cpp#L3242) |
| `trail_effect_player` | id (`str[0]`) | empty | Trail for the player's ship. | [L3248](../../src/Freelancer/Client/Common/CliArch.cpp#L3248) |
| `cruise_disrupt_effect` | id (`str[0]`) | empty | Effect when cruise is disrupted. | [L3254](../../src/Freelancer/Client/Common/CliArch.cpp#L3254) |
| `inside_sound_cone` | int | 0 | Inner cone angle of the engine sound (degrees). | [L3260](../../src/Freelancer/Client/Common/CliArch.cpp#L3260) |
| `outside_sound_cone` | int | 360 | Outer cone angle. | [L3266](../../src/Freelancer/Client/Common/CliArch.cpp#L3266) |
| `outside_cone_attenuation` | float | 0 | Attenuation outside the outer cone. | [L3272](../../src/Freelancer/Client/Common/CliArch.cpp#L3272) |
| `rumble_sound` | id (`str`) | empty | Rumble loop. | [L3278](../../src/Freelancer/Client/Common/CliArch.cpp#L3278) |
| `rumble_pitch_range` | int x2 | `0, 0` | Pitch range of the rumble. | [L3284](../../src/Freelancer/Client/Common/CliArch.cpp#L3284) |
| `rumble_atten_range` | int x2 | `0, 0` | Attenuation range of the rumble. | [L3290](../../src/Freelancer/Client/Common/CliArch.cpp#L3290) |
| `character_start_sound` | id (`str`) | empty | Engine start sound. | [L3296](../../src/Freelancer/Client/Common/CliArch.cpp#L3296) |
| `character_loop_sound` | id (`str`) | empty | Engine running loop. | [L3302](../../src/Freelancer/Client/Common/CliArch.cpp#L3302) |
| `character_pitch_range` | int x2 | `0, 0` | Pitch range of the loop. | [L3308](../../src/Freelancer/Client/Common/CliArch.cpp#L3308) |
| `cruise_start_sound` | id (`str`) | empty | Cruise engine start. | [L3315](../../src/Freelancer/Client/Common/CliArch.cpp#L3315) |
| `cruise_loop_sound` | id (`str`) | empty | Cruise loop. | [L3321](../../src/Freelancer/Client/Common/CliArch.cpp#L3321) |
| `cruise_stop_sound` | id (`str`) | empty | Cruise stop. | [L3327](../../src/Freelancer/Client/Common/CliArch.cpp#L3327) |
| `cruise_disrupt_sound` | id (`str`) | empty | Cruise disruption. | [L3333](../../src/Freelancer/Client/Common/CliArch.cpp#L3333) |
| `cruise_backfire_sound` | id (`str`) | empty | Engine backfire. | [L3339](../../src/Freelancer/Client/Common/CliArch.cpp#L3339) |
| `engine_kill_sound` | id (`str`) | empty | Engine shut-off. | [L3345](../../src/Freelancer/Client/Common/CliArch.cpp#L3345) |

## 7. `[ShieldGenerator]`

[FCliShieldGenerator::ReadUnknown, L2944](../../src/Freelancer/Client/Common/CliArch.cpp#L2944).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shield_collapse_particle` | id (`str`) | empty | `[Effect]` nickname played when the shield collapses. | [L2949](../../src/Freelancer/Client/Common/CliArch.cpp#L2949) |
| `shield_collapse_sound` | id (`str`) | empty | Sound on collapse. | [L2955](../../src/Freelancer/Client/Common/CliArch.cpp#L2955) |
| `shield_rebuilt_sound` | id (`str`) | empty | Sound when the shield is rebuilt. | [L2961](../../src/Freelancer/Client/Common/CliArch.cpp#L2961) |
| `shield_hit_effects` | float, then ids (`str[1..]`) | - | Same shape and selection rule as `surface_hit_effects` (section 2): `<threshold>, <effect>, ...`, one record per key, repeatable; played when the shield is hit (the compared value is supplied by the shield-hit code). | [L2967](../../src/Freelancer/Client/Common/CliArch.cpp#L2967) |

## 8. `[Thruster]`

[FCliEQThruster::ReadUnknown, L2332](../../src/Freelancer/Client/Common/CliArch.cpp#L2332).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the thruster flame. | [L2337](../../src/Freelancer/Client/Common/CliArch.cpp#L2337) |
| `hp_particles` | cstr | empty | Hardpoint name on which the particles are placed. | [L2343](../../src/Freelancer/Client/Common/CliArch.cpp#L2343) |

## 9. `[Gun]`, `[MineDropper]`, `[CounterMeasureDropper]` (launchers)

[FCliLauncher::ReadUnknown, L3064](../../src/Freelancer/Client/Common/CliArch.cpp#L3064); `[Gun]` adds `turret_sound` ([FCliGun::ReadUnknown, L3158](../../src/Freelancer/Client/Common/CliArch.cpp#L3158)). Loading a launcher also loads the companion of the equipment named by its `projectile_archetype`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `flash_radius` | float | 4.0 | Radius of the muzzle-flash light. | [L3069](../../src/Freelancer/Client/Common/CliArch.cpp#L3069) |
| `light_anim` | str (whole value), max 31 chars | empty | Name of a light animation from `fx\lightanim.ini` ([client-world-fx-effects.md](client-world-fx-effects.md#2-light-animations-fxlightanimini)). | [L3075](../../src/Freelancer/Client/Common/CliArch.cpp#L3075) |
| `flash_particle_name` | id (`str`) | empty | `[Effect]` nickname of the muzzle flash. | [L3081](../../src/Freelancer/Client/Common/CliArch.cpp#L3081) |
| `dry_fire_sound` | id (`str`) | empty | Sound when firing with no energy/ammunition. | [L3087](../../src/Freelancer/Client/Common/CliArch.cpp#L3087) |
| `turret_sound` (`[Gun]` only) | id (`str`) | empty | Turret rotation sound. | [L3163](../../src/Freelancer/Client/Common/CliArch.cpp#L3163) |

## 10. `[Light]`

[FCliEQLight::ReadUnknown, L2414](../../src/Freelancer/Client/Common/CliArch.cpp#L2414). Colours are 0..255 floats divided by 255.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | float x3 | `0, 0, 0` | Bulb colour. While `glow_color` is still all zero, `color` also sets it. | [L2422](../../src/Freelancer/Client/Common/CliArch.cpp#L2422) |
| `glow_color` | float x3 | `0, 0, 0` | Glow colour. | [L2441](../../src/Freelancer/Client/Common/CliArch.cpp#L2441) |
| `min_color` | float x3 | `0, 0, 0` | Colour at the dimmest point of a blink. | [L2452](../../src/Freelancer/Client/Common/CliArch.cpp#L2452) |
| `avg_delay` | float | 0 | Average delay between blinks. | [L2463](../../src/Freelancer/Client/Common/CliArch.cpp#L2463) |
| `intensity` | float | 0 | Light intensity. | [L2469](../../src/Freelancer/Client/Common/CliArch.cpp#L2469) |
| `bulb_size` | float | 1.0 | Size of the bulb sprite. | [L2475](../../src/Freelancer/Client/Common/CliArch.cpp#L2475) |
| `glow_size` | float | 1.0 | Size of the glow sprite. | [L2481](../../src/Freelancer/Client/Common/CliArch.cpp#L2481) |
| `blink_duration` | float | 0.3 | Duration of a blink. | [L2487](../../src/Freelancer/Client/Common/CliArch.cpp#L2487) |
| `flare_cone` | float x2 (degrees) | cosines `-1, -1` | Two cone angles; the cosine of value 1 and of value 0 are stored. | [L2493](../../src/Freelancer/Client/Common/CliArch.cpp#L2493) |
| `lightsource_cone` | float | 180 | Cone angle of the light source (degrees, stored unchanged). | [L2506](../../src/Freelancer/Client/Common/CliArch.cpp#L2506) |

## 11. `[Tractor]`

[FCliTractor::ReadUnknown, L2266](../../src/Freelancer/Client/Common/CliArch.cpp#L2266).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | byte x3 | `255, 255, 255` | Beam colour (low 8 bits of each truncated value). | [L2272](../../src/Freelancer/Client/Common/CliArch.cpp#L2272) |
| `operating_effect` | id (`str`) | empty | `[Effect]` nickname of the beam effect. | [L2280](../../src/Freelancer/Client/Common/CliArch.cpp#L2280) |
| `tractor_complete_snd` | id (`str`) | empty | Sound when a pull completes. | [L2286](../../src/Freelancer/Client/Common/CliArch.cpp#L2286) |

## 12. `[AttachedFX]`

[FCliEQAttachedFX::ReadUnknown, L2162](../../src/Freelancer/Client/Common/CliArch.cpp#L2162).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the attached effect. | [L2167](../../src/Freelancer/Client/Common/CliArch.cpp#L2167) |
| `use_throttle` | bool | false | The effect follows the throttle. | [L2173](../../src/Freelancer/Client/Common/CliArch.cpp#L2173) |

## 13. `[InternalFX]`

[FCliInternalFx::ReadUnknown, L2600](../../src/Freelancer/Client/Common/CliArch.cpp#L2600). Unlike `[Engine]`, the cone values are floats.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `use_sound` | id (`str`) | empty | Sound played when the equipment is used. | [L2605](../../src/Freelancer/Client/Common/CliArch.cpp#L2605) |
| `inside_sound_cone` | float | 360 | Inner cone angle. | [L2611](../../src/Freelancer/Client/Common/CliArch.cpp#L2611) |
| `outside_sound_cone` | float | 360 | Outer cone angle. | [L2617](../../src/Freelancer/Client/Common/CliArch.cpp#L2617) |
| `outside_cone_attenuation` | float | 0 | Attenuation outside the outer cone. | [L2623](../../src/Freelancer/Client/Common/CliArch.cpp#L2623) |

## 14. `[RepairDroid]`

[FCliRepairDroid::ReadUnknown, L2877](../../src/Freelancer/Client/Common/CliArch.cpp#L2877).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `active_effect` | id (`str`) | empty | `[Effect]` nickname played while repairing. | [L2882](../../src/Freelancer/Client/Common/CliArch.cpp#L2882) |

## 15. `[TradeLane]`

[FCliTradeLane::ReadUnknown, L3450](../../src/Freelancer/Client/Common/CliArch.cpp#L3450): sixteen id keys (table at L3460) and seven float keys (table at L3494). All `tl_*` values are stored as hashed nicknames (effects or sounds) and looked up when a lane is used.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `tl_player_enter`, `tl_player_travel`, `tl_player_splash`, `tl_player_exit`, `tl_player_disrupt` | id (`str`) | empty | Effects (or sounds) for the player in a lane: enter, travel, splash, exit, disrupt. | [L3461](../../src/Freelancer/Client/Common/CliArch.cpp#L3461) |
| `tl_ship_enter`, `tl_ship_travel`, `tl_ship_splash`, `tl_ship_exit`, `tl_ship_disrupt` | id (`str`) | empty | The same for other ships. | [L3466](../../src/Freelancer/Client/Common/CliArch.cpp#L3466) |
| `tl_ring_active`, `tl_ring_shield`, `tl_ring_tube` | id (`str`) | empty | Effects of the lane ring (active, shield, tube). | [L3471](../../src/Freelancer/Client/Common/CliArch.cpp#L3471) |
| `tl_ring_active_start`, `tl_ring_active_loop`, `tl_ring_active_end` | id (`str`) | empty | Ring activation start, loop and end (effect or sound nicknames; the loader does not distinguish them). | [L3474](../../src/Freelancer/Client/Common/CliArch.cpp#L3474) |
| `secs_before_enter` | float | 1.0 | Delay before the enter effect. | [L3495](../../src/Freelancer/Client/Common/CliArch.cpp#L3495) |
| `secs_before_exit` | float | 1.0 | Delay before the exit effect. | [L3496](../../src/Freelancer/Client/Common/CliArch.cpp#L3496) |
| `secs_before_splash` | float | 1.0 | Delay before the splash effect. | [L3497](../../src/Freelancer/Client/Common/CliArch.cpp#L3497) |
| `activation_start` | float | 600 | Activation parameter (start). | [L3498](../../src/Freelancer/Client/Common/CliArch.cpp#L3498) |
| `activation_end` | float | 300 | Activation parameter (end). | [L3499](../../src/Freelancer/Client/Common/CliArch.cpp#L3499) |
| `spin_max` | float | 50 | Maximum spin of the ring. | [L3500](../../src/Freelancer/Client/Common/CliArch.cpp#L3500) |
| `spin_accel` | float | 25 | Spin acceleration of the ring. | [L3501](../../src/Freelancer/Client/Common/CliArch.cpp#L3501) |

## 16. `[Munition]`, `[Mine]`, `[CounterMeasure]`

`[Mine]` and `[CounterMeasure]` use `FCliProj` ([L2092](../../src/Freelancer/Client/Common/CliArch.cpp#L2092)) and accept the first three keys; `[Munition]` (`FCliMunition`, [L2665](../../src/Freelancer/Client/Common/CliArch.cpp#L2665)) accepts all five.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `const_effect_delay` | float | 0 | Delay before the constant (trail) effect starts. | [L2105](../../src/Freelancer/Client/Common/CliArch.cpp#L2105) |
| `const_effect` | id (`str`) | empty | `[Effect]` nickname of the effect that accompanies the projectile. | [L2111](../../src/Freelancer/Client/Common/CliArch.cpp#L2111) |
| `one_shot_sound` | id (`str`) | empty | Sound played once when the projectile is launched. | [L2117](../../src/Freelancer/Client/Common/CliArch.cpp#L2117) |
| `munition_hit_effect` (munition only) | id (`str`) | - | `[Effect]` nickname played on impact; repeatable, all are kept and one is chosen at random. | [L2688](../../src/Freelancer/Client/Common/CliArch.cpp#L2688) |
| `HP_trail_parent` (munition only) | cstr | empty | Hardpoint of the launcher that the trail follows. | [L2694](../../src/Freelancer/Client/Common/CliArch.cpp#L2694) |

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
