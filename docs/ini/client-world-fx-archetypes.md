# Client companion keys of archetype records (`ICliObj::ReadUnknown`, `[LOD]`)

Archetype files (ships, solars, asteroids, equipment, explosions) are read by Common's archetype loader ([archetypes-and-equipment.md](archetypes-and-equipment.md)). In the client every record also carries a **companion** object (`Archetype::ICliObj`, created by the client's factory) that holds the data only the client needs: effect and sound references, cockpit and camera parameters, LOD ranges, light parameters. This page lists the keys the companions understand and the `[LOD]` section. The system-file readers are in [client-world-fx.md](client-world-fx.md), the effects these keys refer to are in [client-world-fx-effects.md](client-world-fx-effects.md).

**File location / how it is found.** The same files and `[Data]` keys as the archetype records (`equipment`, `solar`, `ships`, `asteroids`, `explosions`; see [freelancer-ini.md](freelancer-ini.md)), read through `INI_Reader` ([parsers.md](parsers.md)). Nothing is read by the client from a separate file. Notation (`str`, `id`, `float`, ...) is explained in [client-world-fx.md](client-world-fx.md#notation); `id` values here are nicknames of effects (`[Effect]`), sounds or meshes, hashed with `CreateID`, and **their existence is not checked when the key is read**.

## How the companion is reached

* While a record's section is being read, Common offers every key to the record class first (`Root::read` and the leaf classes, [common_archetype.cpp:457](../../src/Common/Archetypes/common_archetype.cpp#L457)). Only a key that the record class does **not** consume falls through to `Companion->ReadUnknown(reader)` ([common_archetype.cpp:531](../../src/Common/Archetypes/common_archetype.cpp#L531)). A key that Common already handles (for example `ids_info`) therefore never reaches the companion even if the companion code also tests it.
* Each companion class first calls its base class, so the generic keys of section 2 are accepted by every record kind. A key nobody consumes is ignored without a message by the client (what the loader does with the `false` result is described in [archetypes-and-equipment.md](archetypes-and-equipment.md)).
* A `[LOD]` section is not read by Common: the loader hands it to the companion of the last record that was inserted successfully ([common_archetypeloader.cpp:428](../../src/Common/Archetypes/common_archetypeloader.cpp#L428)), so it must follow the record it belongs to.
* Records marked "inherit" copy the donor's companion fields too, so a key given in the donor is inherited ([archetypes-and-equipment.md](archetypes-and-equipment.md)).

The companion class is chosen by the section kind ([FCliObjFactory::Create, client_cliobj.cpp:3654](../../src/freelancer/Client/Common/client_cliobj.cpp#L3654)):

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
| `envmap_material` | str (whole value) | empty | Name of the environment-map material; a non-empty value enables environment mapping for the model ([gf_object_ship.cpp:400](../../src/freelancer/Client/GameFlow/gf_object_ship.cpp#L400)). | [L1373](../../src/freelancer/Client/Common/client_cliobj.cpp#L1373) |
| `surface_hit_effects` | float, then ids (`str[1..]`) | - | `surface_hit_effects = <threshold>, <effect>, <effect>, ...`: one record per key (repeatable). The effects are `[Effect]` nicknames. The record is chosen by comparing a damage value (the damage of a collision, or the `hull_damage` of a munition that hits the object) with the thresholds: the records are scanned in file order and the last one whose threshold is not above the value is used, so list them in ascending order; a value below the first threshold plays nothing; one effect of the chosen record is picked at random ([client_cliobj.cpp:1696](../../src/freelancer/Client/Common/client_cliobj.cpp#L1696), [client_gameobj.cpp:442](../../src/freelancer/Client/Space/client_gameobj.cpp#L442)). | [L1379](../../src/freelancer/Client/Common/client_cliobj.cpp#L1379) |

## 3. `[Ship]`

[FCliShip::ReadUnknown, L1815](../../src/freelancer/Client/Common/client_cliobj.cpp#L1815). The three turn angles are given in degrees, clamped to `0..90` and stored in radians ([client_cliobj.cpp:39](../../src/freelancer/Client/Common/client_cliobj.cpp#L39)); a NaN is kept.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `bay_doors_open_snd` | id (`str`) | empty | Sound played when the bay doors open. | [L1820](../../src/freelancer/Client/Common/client_cliobj.cpp#L1820) |
| `bay_doors_close_snd` | id (`str`) | empty | Sound when they close. | [L1826](../../src/freelancer/Client/Common/client_cliobj.cpp#L1826) |
| `cockpit` | cstr (whole value) | empty | Cockpit INI used in first-person view (data-path relative, for example under `cockpits\<nation>\`); read by the camera loaders listed in [client-ui-config.md](client-ui-config.md). | [L1832](../../src/freelancer/Client/Common/client_cliobj.cpp#L1832) |
| `pilot_mesh` | id (`str`) | empty | Mesh of the pilot model. | [L1838](../../src/freelancer/Client/Common/client_cliobj.cpp#L1838) |
| `camera_offset` | float x2 | `0, 0` | Camera offset (two values). | [L1844](../../src/freelancer/Client/Common/client_cliobj.cpp#L1844) |
| `camera_angular_slerp_multiplier` | float | 0.04 | Camera rotation smoothing. | [L1851](../../src/freelancer/Client/Common/client_cliobj.cpp#L1851) |
| `camera_angular_acceleration` | float | 0.07 | Camera angular acceleration. | [L1857](../../src/freelancer/Client/Common/client_cliobj.cpp#L1857) |
| `camera_horizontal_turn_angle` | float (degrees) | 0.2 rad | Horizontal look-ahead angle; clamped `0..90`, stored in radians. | [L1863](../../src/freelancer/Client/Common/client_cliobj.cpp#L1863) |
| `camera_vertical_turn_up_angle` | float (degrees) | 0.2 rad | Upward angle; same treatment. | [L1869](../../src/freelancer/Client/Common/client_cliobj.cpp#L1869) |
| `camera_vertical_turn_down_angle` | float (degrees) | 0.2 rad | Downward angle; same treatment. | [L1875](../../src/freelancer/Client/Common/client_cliobj.cpp#L1875) |
| `camera_turn_look_ahead_slerp_amount` | float | 0.5 | Smoothing of the look-ahead; stored unchanged. | [L1881](../../src/freelancer/Client/Common/client_cliobj.cpp#L1881) |

## 4. `[Solar]`

[FCliSolar::ReadUnknown, L1978](../../src/freelancer/Client/Common/client_cliobj.cpp#L1978).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shape_name` | str (whole value), max 31 chars | `DEFAULT_TEXTURE` | Name of the nav-map shape used for this solar. | [L1983](../../src/freelancer/Client/Common/client_cliobj.cpp#L1983) |
| `infocard_ids` | int | 0 | Infocard string id (the same field is also written by `ids_info`, but `ids_info` is consumed by Common first and does not reach this code). | [L2002](../../src/freelancer/Client/Common/client_cliobj.cpp#L2002) |
| `open_sound` | id (`str`) | empty | Sound when the object (a door/gate) opens. | [L2008](../../src/freelancer/Client/Common/client_cliobj.cpp#L2008) |
| `close_sound` | id (`str`) | empty | Sound when it closes. | [L2014](../../src/freelancer/Client/Common/client_cliobj.cpp#L2014) |
| `animated_textures` | bool | false | The solar's material uses animated textures. | [L2020](../../src/freelancer/Client/Common/client_cliobj.cpp#L2020) |

## 5. `[DynamicAsteroid]`

[FCliDynamicAsteroid::ReadUnknown, L2238](../../src/freelancer/Client/Common/client_cliobj.cpp#L2238).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particle_effect` | id (`str`) | none | `[Effect]` nickname of the particle effect attached to the asteroid. Giving the key also sets the "has effect" flag. | [L2243](../../src/freelancer/Client/Common/client_cliobj.cpp#L2243) |

## 6. `[Engine]`

[FCliEngine::ReadUnknown, L3249](../../src/freelancer/Client/Common/client_cliobj.cpp#L3249). All `*_sound` values are sound nicknames and all `*_effect` values are `[Effect]` nicknames. The three `*_range` keys take two integers `low, high`; if `low` is greater than `high` the reader logs "<key> out of order!" and sets `high` to `low`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `flame_effect` | id (`str[0]`) | empty | Engine flame effect. | [L3254](../../src/freelancer/Client/Common/client_cliobj.cpp#L3254) |
| `trail_effect` | id (`str[0]`) | empty | Engine trail for non-player ships. | [L3260](../../src/freelancer/Client/Common/client_cliobj.cpp#L3260) |
| `trail_effect_player` | id (`str[0]`) | empty | Trail for the player's ship. | [L3266](../../src/freelancer/Client/Common/client_cliobj.cpp#L3266) |
| `cruise_disrupt_effect` | id (`str[0]`) | empty | Effect when cruise is disrupted. | [L3272](../../src/freelancer/Client/Common/client_cliobj.cpp#L3272) |
| `inside_sound_cone` | int | 0 | Inner cone angle of the engine sound (degrees). | [L3278](../../src/freelancer/Client/Common/client_cliobj.cpp#L3278) |
| `outside_sound_cone` | int | 360 | Outer cone angle. | [L3284](../../src/freelancer/Client/Common/client_cliobj.cpp#L3284) |
| `outside_cone_attenuation` | float | 0 | Attenuation outside the outer cone. | [L3290](../../src/freelancer/Client/Common/client_cliobj.cpp#L3290) |
| `rumble_sound` | id (`str`) | empty | Rumble loop. | [L3296](../../src/freelancer/Client/Common/client_cliobj.cpp#L3296) |
| `rumble_pitch_range` | int x2 | `0, 0` | Pitch range of the rumble. | [L3302](../../src/freelancer/Client/Common/client_cliobj.cpp#L3302) |
| `rumble_atten_range` | int x2 | `0, 0` | Attenuation range of the rumble. | [L3308](../../src/freelancer/Client/Common/client_cliobj.cpp#L3308) |
| `character_start_sound` | id (`str`) | empty | Engine start sound. | [L3314](../../src/freelancer/Client/Common/client_cliobj.cpp#L3314) |
| `character_loop_sound` | id (`str`) | empty | Engine running loop. | [L3320](../../src/freelancer/Client/Common/client_cliobj.cpp#L3320) |
| `character_pitch_range` | int x2 | `0, 0` | Pitch range of the loop. | [L3326](../../src/freelancer/Client/Common/client_cliobj.cpp#L3326) |
| `cruise_start_sound` | id (`str`) | empty | Cruise engine start. | [L3333](../../src/freelancer/Client/Common/client_cliobj.cpp#L3333) |
| `cruise_loop_sound` | id (`str`) | empty | Cruise loop. | [L3339](../../src/freelancer/Client/Common/client_cliobj.cpp#L3339) |
| `cruise_stop_sound` | id (`str`) | empty | Cruise stop. | [L3345](../../src/freelancer/Client/Common/client_cliobj.cpp#L3345) |
| `cruise_disrupt_sound` | id (`str`) | empty | Cruise disruption. | [L3351](../../src/freelancer/Client/Common/client_cliobj.cpp#L3351) |
| `cruise_backfire_sound` | id (`str`) | empty | Engine backfire. | [L3357](../../src/freelancer/Client/Common/client_cliobj.cpp#L3357) |
| `engine_kill_sound` | id (`str`) | empty | Engine shut-off. | [L3363](../../src/freelancer/Client/Common/client_cliobj.cpp#L3363) |

## 7. `[ShieldGenerator]`

[FCliShieldGenerator::ReadUnknown, L2964](../../src/freelancer/Client/Common/client_cliobj.cpp#L2964).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shield_collapse_particle` | id (`str`) | empty | `[Effect]` nickname played when the shield collapses. | [L2969](../../src/freelancer/Client/Common/client_cliobj.cpp#L2969) |
| `shield_collapse_sound` | id (`str`) | empty | Sound on collapse. | [L2975](../../src/freelancer/Client/Common/client_cliobj.cpp#L2975) |
| `shield_rebuilt_sound` | id (`str`) | empty | Sound when the shield is rebuilt. | [L2981](../../src/freelancer/Client/Common/client_cliobj.cpp#L2981) |
| `shield_hit_effects` | float, then ids (`str[1..]`) | - | Same shape and selection rule as `surface_hit_effects` (section 2): `<threshold>, <effect>, ...`, one record per key, repeatable; played when the shield is hit (the compared value is supplied by the shield-hit code). | [L2988](../../src/freelancer/Client/Common/client_cliobj.cpp#L2988) |

## 8. `[Thruster]`

[FCliEQThruster::ReadUnknown, L2342](../../src/freelancer/Client/Common/client_cliobj.cpp#L2342).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the thruster flame. | [L2347](../../src/freelancer/Client/Common/client_cliobj.cpp#L2347) |
| `hp_particles` | cstr | empty | Hardpoint name on which the particles are placed. | [L2353](../../src/freelancer/Client/Common/client_cliobj.cpp#L2353) |

## 9. `[Gun]`, `[MineDropper]`, `[CounterMeasureDropper]` (launchers)

[FCliLauncher::ReadUnknown, L3082](../../src/freelancer/Client/Common/client_cliobj.cpp#L3082); `[Gun]` adds `turret_sound` ([FCliGun::ReadUnknown, L3176](../../src/freelancer/Client/Common/client_cliobj.cpp#L3176)). Loading a launcher also loads the companion of the equipment named by its `projectile_archetype`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `flash_radius` | float | 4.0 | Radius of the muzzle-flash light. | [L3087](../../src/freelancer/Client/Common/client_cliobj.cpp#L3087) |
| `light_anim` | str (whole value), max 31 chars | empty | Name of a light animation from `fx\lightanim.ini` ([client-world-fx-effects.md](client-world-fx-effects.md#2-light-animations-fxlightanimini)). | [L3093](../../src/freelancer/Client/Common/client_cliobj.cpp#L3093) |
| `flash_particle_name` | id (`str`) | empty | `[Effect]` nickname of the muzzle flash. | [L3099](../../src/freelancer/Client/Common/client_cliobj.cpp#L3099) |
| `dry_fire_sound` | id (`str`) | empty | Sound when firing with no energy/ammunition. | [L3105](../../src/freelancer/Client/Common/client_cliobj.cpp#L3105) |
| `turret_sound` (`[Gun]` only) | id (`str`) | empty | Turret rotation sound. | [L3181](../../src/freelancer/Client/Common/client_cliobj.cpp#L3181) |

## 10. `[Light]`

[FCliEQLight::ReadUnknown, L2438](../../src/freelancer/Client/Common/client_cliobj.cpp#L2438). Colours are 0..255 floats divided by 255.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | float x3 | `0, 0, 0` | Bulb colour. While `glow_color` is still all zero, `color` also sets it. | [L2446](../../src/freelancer/Client/Common/client_cliobj.cpp#L2446) |
| `glow_color` | float x3 | `0, 0, 0` | Glow colour. | [L2465](../../src/freelancer/Client/Common/client_cliobj.cpp#L2465) |
| `min_color` | float x3 | `0, 0, 0` | Colour at the dimmest point of a blink. | [L2476](../../src/freelancer/Client/Common/client_cliobj.cpp#L2476) |
| `avg_delay` | float | 0 | Average delay between blinks. | [L2487](../../src/freelancer/Client/Common/client_cliobj.cpp#L2487) |
| `intensity` | float | 0 | Light intensity. | [L2493](../../src/freelancer/Client/Common/client_cliobj.cpp#L2493) |
| `bulb_size` | float | 1.0 | Size of the bulb sprite. | [L2499](../../src/freelancer/Client/Common/client_cliobj.cpp#L2499) |
| `glow_size` | float | 1.0 | Size of the glow sprite. | [L2505](../../src/freelancer/Client/Common/client_cliobj.cpp#L2505) |
| `blink_duration` | float | 0.3 | Duration of a blink. | [L2511](../../src/freelancer/Client/Common/client_cliobj.cpp#L2511) |
| `flare_cone` | float x2 (degrees) | cosines `-1, -1` | Two cone angles; the cosine of value 1 and of value 0 are stored. | [L2517](../../src/freelancer/Client/Common/client_cliobj.cpp#L2517) |
| `lightsource_cone` | float | 180 | Cone angle of the light source (degrees, stored unchanged). | [L2530](../../src/freelancer/Client/Common/client_cliobj.cpp#L2530) |

## 11. `[Tractor]`

[FCliTractor::ReadUnknown, L2276](../../src/freelancer/Client/Common/client_cliobj.cpp#L2276).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | byte x3 | `255, 255, 255` | Beam colour (low 8 bits of each truncated value). | [L2282](../../src/freelancer/Client/Common/client_cliobj.cpp#L2282) |
| `operating_effect` | id (`str`) | empty | `[Effect]` nickname of the beam effect. | [L2290](../../src/freelancer/Client/Common/client_cliobj.cpp#L2290) |
| `tractor_complete_snd` | id (`str`) | empty | Sound when a pull completes. | [L2296](../../src/freelancer/Client/Common/client_cliobj.cpp#L2296) |

## 12. `[AttachedFX]`

[FCliEQAttachedFX::ReadUnknown, L2171](../../src/freelancer/Client/Common/client_cliobj.cpp#L2171).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `particles` | id (`str`) | empty | `[Effect]` nickname of the attached effect. | [L2176](../../src/freelancer/Client/Common/client_cliobj.cpp#L2176) |
| `use_throttle` | bool | false | The effect follows the throttle. | [L2182](../../src/freelancer/Client/Common/client_cliobj.cpp#L2182) |

## 13. `[InternalFX]`

[FCliInternalFx::ReadUnknown, L2624](../../src/freelancer/Client/Common/client_cliobj.cpp#L2624). Unlike `[Engine]`, the cone values are floats.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `use_sound` | id (`str`) | empty | Sound played when the equipment is used. | [L2629](../../src/freelancer/Client/Common/client_cliobj.cpp#L2629) |
| `inside_sound_cone` | float | 360 | Inner cone angle. | [L2635](../../src/freelancer/Client/Common/client_cliobj.cpp#L2635) |
| `outside_sound_cone` | float | 360 | Outer cone angle. | [L2641](../../src/freelancer/Client/Common/client_cliobj.cpp#L2641) |
| `outside_cone_attenuation` | float | 0 | Attenuation outside the outer cone. | [L2647](../../src/freelancer/Client/Common/client_cliobj.cpp#L2647) |

## 14. `[RepairDroid]`

[FCliRepairDroid::ReadUnknown, L2901](../../src/freelancer/Client/Common/client_cliobj.cpp#L2901).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `active_effect` | id (`str`) | empty | `[Effect]` nickname played while repairing. | [L2906](../../src/freelancer/Client/Common/client_cliobj.cpp#L2906) |

## 15. `[TradeLane]`

[FCliTradeLane::ReadUnknown, L3468](../../src/freelancer/Client/Common/client_cliobj.cpp#L3468): sixteen id keys (table at L3463) and seven float keys (table at L3497). All `tl_*` values are stored as hashed nicknames (effects or sounds) and looked up when a lane is used.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `tl_player_enter`, `tl_player_travel`, `tl_player_splash`, `tl_player_exit`, `tl_player_disrupt` | id (`str`) | empty | Effects (or sounds) for the player in a lane: enter, travel, splash, exit, disrupt. | [L3479](../../src/freelancer/Client/Common/client_cliobj.cpp#L3479) |
| `tl_ship_enter`, `tl_ship_travel`, `tl_ship_splash`, `tl_ship_exit`, `tl_ship_disrupt` | id (`str`) | empty | The same for other ships. | [L3484](../../src/freelancer/Client/Common/client_cliobj.cpp#L3484) |
| `tl_ring_active`, `tl_ring_shield`, `tl_ring_tube` | id (`str`) | empty | Effects of the lane ring (active, shield, tube). | [L3489](../../src/freelancer/Client/Common/client_cliobj.cpp#L3489) |
| `tl_ring_active_start`, `tl_ring_active_loop`, `tl_ring_active_end` | id (`str`) | empty | Ring activation start, loop and end (effect or sound nicknames; the loader does not distinguish them). | [L3492](../../src/freelancer/Client/Common/client_cliobj.cpp#L3492) |
| `secs_before_enter` | float | 1.0 | Delay before the enter effect. | [L3513](../../src/freelancer/Client/Common/client_cliobj.cpp#L3513) |
| `secs_before_exit` | float | 1.0 | Delay before the exit effect. | [L3514](../../src/freelancer/Client/Common/client_cliobj.cpp#L3514) |
| `secs_before_splash` | float | 1.0 | Delay before the splash effect. | [L3515](../../src/freelancer/Client/Common/client_cliobj.cpp#L3515) |
| `activation_start` | float | 600 | Activation parameter (start). | [L3516](../../src/freelancer/Client/Common/client_cliobj.cpp#L3516) |
| `activation_end` | float | 300 | Activation parameter (end). | [L3517](../../src/freelancer/Client/Common/client_cliobj.cpp#L3517) |
| `spin_max` | float | 50 | Maximum spin of the ring. | [L3518](../../src/freelancer/Client/Common/client_cliobj.cpp#L3518) |
| `spin_accel` | float | 25 | Spin acceleration of the ring. | [L3519](../../src/freelancer/Client/Common/client_cliobj.cpp#L3519) |

## 16. `[Munition]`, `[Mine]`, `[CounterMeasure]`

`[Mine]` and `[CounterMeasure]` use `FCliProj` ([L2100](../../src/freelancer/Client/Common/client_cliobj.cpp#L2100)) and accept the first three keys; `[Munition]` (`FCliMunition`, [L2689](../../src/freelancer/Client/Common/client_cliobj.cpp#L2689)) accepts all five.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `const_effect_delay` | float | 0 | Delay before the constant (trail) effect starts. | [L2113](../../src/freelancer/Client/Common/client_cliobj.cpp#L2113) |
| `const_effect` | id (`str`) | empty | `[Effect]` nickname of the effect that accompanies the projectile. | [L2119](../../src/freelancer/Client/Common/client_cliobj.cpp#L2119) |
| `one_shot_sound` | id (`str`) | empty | Sound played once when the projectile is launched. | [L2125](../../src/freelancer/Client/Common/client_cliobj.cpp#L2125) |
| `munition_hit_effect` (munition only) | id (`str`) | - | `[Effect]` nickname played on impact; repeatable, all are kept and one is chosen at random. | [L2712](../../src/freelancer/Client/Common/client_cliobj.cpp#L2712) |
| `HP_trail_parent` (munition only) | cstr | empty | Hardpoint of the launcher that the trail follows. | [L2718](../../src/freelancer/Client/Common/client_cliobj.cpp#L2718) |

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
