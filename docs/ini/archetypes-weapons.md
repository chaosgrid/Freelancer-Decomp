# Weapon equipment sections and hardpoint-type names

This page documents the equipment sections that describe weapons and projectiles (`Gun`, `MineDropper`, `CounterMeasureDropper`, `Munition`, `Mine`, `CounterMeasure`) and the table of hardpoint-type names that guns, shield generators, munitions and ships accept. The keys shared by all records are in [archetypes-and-equipment.md](archetypes-and-equipment.md); ships are in [archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md).

**File location / how it is found.** These sections live in the equipment files listed by the repeated `equipment` key of `freelancer.ini` `[Data]` (in `bin\freelancer.ini`: `equipment\weapon_equip.ini` and `equipment\prop_equip.ini` among others); the loader is `Archetype::LoadEquipment` and accepts any equipment section in any of those files ([freelancer-ini.md](freelancer-ini.md)). Sections and keys are case-insensitive. Value notation (`int`, `float`, `bool`, `id`, `cstr`) is explained in [archetypes-and-equipment.md](archetypes-and-equipment.md#value-notation-used-on-these-pages).

Weapon dependency order matters: a `Gun`'s `projectile_archetype` and a `Munition`'s `motor` are plain ids that are resolved when the weapon range is computed or the weapon is used, not while the file is read, but `inherit` and `loot_appearance` are resolved while reading (the target must already be loaded).

## Launcher keys (`Gun`, `MineDropper`, `CounterMeasureDropper`)

All three sections are `Launcher` records: `Root` + `Equipment` + `AttachedEquipment` keys (see the equipment page) plus the keys below ([common_archetype_weapons.cpp:61](../../src/Common/Archetypes/common_archetype_weapons.cpp#L61)).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `damage_per_fire` | float | 0.0 | Damage value of one shot (informational for AI/UI). | [L66](../../src/Common/Archetypes/common_archetype_weapons.cpp#L66) |
| `power_usage` | float | 0.0 | Energy per shot. | [L72](../../src/Common/Archetypes/common_archetype_weapons.cpp#L72) |
| `refire_delay` | float | 0.0 | Seconds between shots. | [L78](../../src/Common/Archetypes/common_archetype_weapons.cpp#L78) |
| `muzzle_velocity` | float | 0.0 | Projectile launch speed. | [L84](../../src/Common/Archetypes/common_archetype_weapons.cpp#L84) |
| `projectile_archetype` | id (whole value) | 0 | Nickname of the `Munition` / `Mine` / `CounterMeasure` fired. | [L90](../../src/Common/Archetypes/common_archetype_weapons.cpp#L90) |
| `use_animation` | cstr (whole value) | empty | Animation script played when the launcher fires. | [L96](../../src/Common/Archetypes/common_archetype_weapons.cpp#L96) |

`MineDropper` has no other keys.

## `[Gun]`  ([common_archetype_weapons.cpp:263](../../src/Common/Archetypes/common_archetype_weapons.cpp#L263))

Launcher keys plus:

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `dispersion_angle` | float, degrees | 0.0 | Converted to radians (multiplied by 0.017453292) on read. | [L268](../../src/Common/Archetypes/common_archetype_weapons.cpp#L268) |
| `auto_turret` | bool | false | Gun is a turret (its hardpoint type becomes `hp_turret`). | [L275](../../src/Common/Archetypes/common_archetype_weapons.cpp#L275) |
| `turn_rate` | float, degrees/s | 15 deg (0.2617994 rad) | Converted to radians on read. | [L281](../../src/Common/Archetypes/common_archetype_weapons.cpp#L281) |
| `gun_azimuth` | float `[0]` min, float `[1]` max, degrees | 0, 0 (limits not valid) | Stored as given (no radian conversion). The limits become "valid" only if `max - min` is between 1 and 360 inclusive; otherwise the values are kept but the validity flag stays off. | [L288](../../src/Common/Archetypes/common_archetype_weapons.cpp#L288) |
| `gun_elevation` | float `[0]` min, float `[1]` max, degrees | 0, 0 (limits not valid) | Same rule as `gun_azimuth`. | [L301](../../src/Common/Archetypes/common_archetype_weapons.cpp#L301) |
| `hp_gun_type` | list of hardpoint-type names (`str[0..n]`) | empty list | Hardpoint types the gun fits, one per parameter up to the first empty one. A name that is not in the table is skipped silently. Repeated keys **append**. An empty list means the built-in list of 23 types (`hp_gun`, `hp_gun_special_1..10`, `hp_turret_special_1..10`, `hp_torpedo_special_1..2`). | [L313](../../src/Common/Archetypes/common_archetype_weapons.cpp#L313) |

The *effective* hardpoint type reported for a gun is `hp_turret` when `auto_turret` is true, otherwise "none" when `projectile_archetype` is empty, else the `HpType` of its `Munition` (looked up through `projectile_archetype`, with no check for a missing record).

## `[CounterMeasureDropper]`  ([L410](../../src/Common/Archetypes/common_archetype_weapons.cpp#L410))

Launcher keys plus:

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `ai_range` | float | 0.0 | AI trigger range; **stored squared** (`ai_range * ai_range`). | [L415](../../src/Common/Archetypes/common_archetype_weapons.cpp#L415) |

## Projectile keys (`Munition`, `Mine`, `CounterMeasure`)

`Projectile` is a `Root` + `Equipment` record (not attached equipment) ([L456](../../src/Common/Archetypes/common_archetype_weapons.cpp#L456)).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `lifetime` | float | 0.0 | Seconds the projectile lives. | [L461](../../src/Common/Archetypes/common_archetype_weapons.cpp#L461) |
| `owner_safe_time` | float | -1.0 | Seconds during which the projectile cannot hit its owner. | [L467](../../src/Common/Archetypes/common_archetype_weapons.cpp#L467) |
| `requires_ammo` | bool | false (`Mine` and `CounterMeasure`: true) | Firing consumes ammunition. | [L473](../../src/Common/Archetypes/common_archetype_weapons.cpp#L473) |
| `force_gun_ori` | bool | false | Projectile takes the gun's orientation. | [L479](../../src/Common/Archetypes/common_archetype_weapons.cpp#L479) |
| `loot_appearance` | equipment nickname | none (the projectile itself) | Equipment whose model is shown as loot (resolved at read time). | [helper L151](../../src/Common/Archetypes/common_archetype.cpp#L151), [call L485](../../src/Common/Archetypes/common_archetype_weapons.cpp#L485) |

## `[Munition]`  ([L541](../../src/Common/Archetypes/common_archetype_weapons.cpp#L541))

Projectile keys plus the following. Object type is preset to `BULLET`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `damage` or `hull_damage` | float | 0.0 | Hull damage. Both spellings set the same field. | [L546](../../src/Common/Archetypes/common_archetype_weapons.cpp#L546) |
| `energy_damage` | float | 0.0 | Damage to shields/energy. | [L552](../../src/Common/Archetypes/common_archetype_weapons.cpp#L552) |
| `weapon_type` | id (whole value) | 0 | Weapon-type record (damage multiplier table). | [L558](../../src/Common/Archetypes/common_archetype_weapons.cpp#L558) |
| `motor` | id (whole value) | 0 | `[Motor]` nickname; empty means no motor (range = `lifetime * muzzle_velocity`). | [L564](../../src/Common/Archetypes/common_archetype_weapons.cpp#L564) |
| `seeker` | `dumb` \| `lock` | none (0) | `dumb` = 1, `lock` = 2 (case-insensitive), any other value = 0 (not seeking). A non-zero seeker changes the object type to `GUIDED`, otherwise `BULLET`. | [L570](../../src/Common/Archetypes/common_archetype_weapons.cpp#L570) |
| `time_to_lock` | float | 0.0 | Seconds needed to lock. | [L588](../../src/Common/Archetypes/common_archetype_weapons.cpp#L588) |
| `seeker_range` | float | 0.0 | Lock range. | [L594](../../src/Common/Archetypes/common_archetype_weapons.cpp#L594) |
| `seeker_fov_deg` | float, degrees | cos 0 = 1.0 | **Stored as the cosine** of the angle in radians. | [L600](../../src/Common/Archetypes/common_archetype_weapons.cpp#L600) |
| `max_angular_velocity` | float | 100.0 | Turn rate limit of a guided projectile. | [L608](../../src/Common/Archetypes/common_archetype_weapons.cpp#L608) |
| `detonation_dist` | float | 0.0 | Proximity fuse distance; **stored squared**. | [L614](../../src/Common/Archetypes/common_archetype_weapons.cpp#L614) |
| `hp_type` | hardpoint-type name (`str[0]`) | `hp_gun` (4) | Hardpoint type the munition belongs to. A name that is not in the table also gives 4. | [L622](../../src/Common/Archetypes/common_archetype_weapons.cpp#L622) |
| `cruise_disruptor` | bool | false | Munition disrupts cruise. | [L628](../../src/Common/Archetypes/common_archetype_weapons.cpp#L628) |

Example (synthetic):

```ini
[Munition]
nickname = demo_missile
hull_damage = 300
seeker = lock
seeker_range = 1500
seeker_fov_deg = 30
time_to_lock = 2
motor = demo_motor
lifetime = 6
hp_type = hp_torpedo
```

## `[Mine]`  ([L759](../../src/Common/Archetypes/common_archetype_weapons.cpp#L759))

Projectile keys plus (object type preset to `MINE`):

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `linear_drag` | float | 0.0 | Drag. | [L764](../../src/Common/Archetypes/common_archetype_weapons.cpp#L764) |
| `detonation_dist` | float | 0.0 | Detonation distance (stored as read, not squared). | [L770](../../src/Common/Archetypes/common_archetype_weapons.cpp#L770) |
| `seek_dist` | float | 0.0 | Distance at which the mine starts to home in. | [L776](../../src/Common/Archetypes/common_archetype_weapons.cpp#L776) |
| `acceleration` | float | -1.0 | Acceleration. | [L782](../../src/Common/Archetypes/common_archetype_weapons.cpp#L782) |
| `top_speed` | float | 40.0 | Maximum speed. | [L788](../../src/Common/Archetypes/common_archetype_weapons.cpp#L788) |

## `[CounterMeasure]`  ([L844](../../src/Common/Archetypes/common_archetype_weapons.cpp#L844))

Projectile keys plus:

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `linear_drag` | float | 0.0 | Drag. | [L849](../../src/Common/Archetypes/common_archetype_weapons.cpp#L849) |
| `range` | float | 0.0 | Effect radius. | [L855](../../src/Common/Archetypes/common_archetype_weapons.cpp#L855) |
| `diversion_pctg` | int (float truncated) | 0 | Chance (percent) that a missile is diverted. | [L861](../../src/Common/Archetypes/common_archetype_weapons.cpp#L861) |

## Hardpoint-type names

Table `HpTypeTable` ([common_archetype.cpp:47](../../src/Common/Archetypes/common_archetype.cpp#L47)); 63 entries, matched case-insensitively with the first match winning. Used by `Gun hp_gun_type`, `Munition hp_type`, `ShieldGenerator hp_type` / `hp_shield_type` and `Ship hp_type` (the ship's first parameter). The numeric value is stored in the record.

| Name | Value | Name | Value |
|---|---|---|---|
| `hp_gun` | 4 | `hp_shield_generator` | 5 |
| `hp_fighter_shield_generator` | 6 | `hp_elite_shield_generator` | 7 |
| `hp_freighter_shield_generator` | 8 | `hp_thruster` | 9 |
| `hp_torpedo` | 0xa | `hp_mine_dropper` | 0xb |
| `hp_countermeasure_dropper` | 0xc | `hp_turret` | 0xd |
| `hp_cargo_pod` | 0xe | `hp_gun_special_1` ... `hp_gun_special_10` | 0xf ... 0x18 |
| `hp_turret_special_1` ... `hp_turret_special_10` | 0x19 ... 0x22 | `hp_torpedo_special_2` | 0x23 |
| `hp_torpedo_special_1` | 0x24 | `hp_fighter_shield_special_1` ... `_10` | 0x25 ... 0x2e |
| `hp_elite_shield_special_1` ... `_10` | 0x2f ... 0x38 | `hp_freighter_shield_special_1` ... `_10` | 0x39 ... 0x42 |

The two torpedo specials are in swapped order (`_1` = 0x24, `_2` = 0x23). the value 0 is not in the table (a `Ship hp_type` whose name is missing is skipped).
