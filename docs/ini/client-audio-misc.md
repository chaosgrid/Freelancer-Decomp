# Client configuration: sound, voices, effect types, shape databases and other tables

This page documents the INI files the client reads for sound and voice archetypes, global audio settings, visual-effect type tables, texture shape databases, debris, dynamic asteroids, graphs and mission-created solar objects. Keyboard, options, display, fonts, cursors, cameras and start-up are in [client-ui-config.md](client-ui-config.md); window definitions and the HUD in [client-ui-config-windows.md](client-ui-config-windows.md); the rest of the effect and world files in [client-world-fx.md](client-world-fx.md).

## File location / how it is found

All files are read through `INI_Reader` ([parsers.md](parsers.md)); section and key names are case-insensitive; repeated keys are delivered in file order (what happens with them is stated per key). The files are named by `[Data]` keys in `Freelancer.ini` (see [client-ui-config.md](client-ui-config.md#43-data-file-loads) and [freelancer-ini.md](freelancer-ini.md)) and resolved against the Data path (`[Freelancer] data path`, default `..\Data`), except where a row says otherwise. Shipped files are binary `BINI`; text files with the same sections and keys behave identically.

Conventions: *Type* names the getter — *string* (`get_value_string`), *int* (`get_value_int`), *number* (`get_value_float`, accepts decimals and `0x..`), *bool* (`get_value_bool`: `true`/`1`/`false`/`0`, anything else logs an error and reads as false); *nickname* means the string is hashed with `CreateID` (case-insensitive hash of the text). "Default" is the value the destination holds before the file is read; the reader has no default mechanism of its own. "Not validated" means the code does not range-check the value.

| File | Located by | Read by | Section |
|---|---|---|---|
| sound archetypes | `[Data] sounds` | `LoadClientSoundArchIni` | 1 |
| voice profiles | `[Data] voices` | `LoadClientVoicesIni` | 2 |
| `audio\SoundCFG.ini` | fixed name | `LoadClientSoundCfgIni` | 3 |
| effect type and LOD tables | inside the `[Data] effects` file | `LoadEffectTypeSection`, `LoadEffectLodSection` | 4 |
| shape databases | various | `FShapeDB::Load` | 5 |
| debris | `[Data] debris` | `LoadDebrisArchFile` | 6 |
| dynamic asteroids | `[DynamicAsteroids]` sections of asteroid-field files | `FCliDynamicAsteroid::ParseIni` | 7 |
| graphs | `[Data] igraph` | `GraphLibraryLoad` | 8 |
| `Universe\MissionCreatedSolars.ini` | fixed name | `LoadMissionCreatedSolars` | 9 |
| planet-ring file | solar `ring` key | `FTexturePanels::Load` | 10 |

---

## 1. Sound archetypes (`[Sound]`)

`[Data] sounds = <file>`; loaded by `LoadClientSoundArchIni` ([ClientSoundArch.cpp:2547](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2547)), keys parsed by `FClientSoundArch::ParseValue` ([ClientSoundArch.cpp:2115](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2115)). Only `[Sound]` sections are read; each defines one sound archetype. The `[Data] sounds` key may be repeated to load several files.

A section without `nickname` (or whose nickname is empty) is skipped with `Sound has no nickname`. If the same nickname is defined again, the earlier archetype is **redefined** from the new section (warning `Redefining sound`); two different spellings with the same hash are a collision error and the second is dropped.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | nickname | none | Name of the sound archetype; the hash is the lookup key (also kept as text). | [ClientSoundArch.cpp:2567](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2567) |
| `file` | string | none | Audio file passed to the sound manager. A later `file` in the same section replaces the earlier one. Not validated here (a missing file is only reported when the sound is loaded). | [ClientSoundArch.cpp:2117](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2117) |
| `attenuation` | number → int | `0` | Attenuation level, stored as a signed byte. The loader checks it afterwards: values above `0` are clamped to `0`, values below `-96` to `-96`, with a warning `attenuation out of valid range (0, -96)`. `0` is full volume. | [ClientSoundArch.cpp:2125](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2125), [ClientSoundArch.cpp:2596](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2596) |
| `range` | number [, number] | `-1, -1` (unset) | Audible distance: `range = <min>[, <max>]`. If `max` is omitted it is `min * 30`. A negative `min` resets both to `-1` (unset). A warning `invalid range` is logged when `min >= max`. | [ClientSoundArch.cpp:2131](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2131), [ClientSoundArch.cpp:2616](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2616) |
| `persistent` | string | not persistent | `space` or `gameflow` (case-insensitive): keep the loaded sound across the space / game-flow phase. Any other value logs `unknown 'persistent' value` and is ignored. | [ClientSoundArch.cpp:2141](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2141) |
| `type` | string | `normal` | Volume category: `normal`, `interface`, `voice`, `music`, `ambience` (case-insensitive; the spelling is `ambience`). The category selects which user volume (`audio_sfx`, `audio_interface`, `audio_voice`, `audio_music`, `audio_ambient` in `PerfOptions.ini`) applies. Other values log `unknown 'type' value`. | [ClientSoundArch.cpp:2154](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2154), [ClientSoundArch.cpp:2101](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2101) |
| `streamer` | bool | `false` | Stream the file instead of loading it. | [ClientSoundArch.cpp:2165](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2165) |
| `is_2d` | bool | `false` | Play as a non-positional (2D) sound. | [ClientSoundArch.cpp:2171](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2171) |
| `pitch_bendable` | bool | `false` | Allow Doppler/engine pitch bending of the sound. | [ClientSoundArch.cpp:2177](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2177) |
| `crv_pitch` | number → int | off | Enables random pitch variation: each play picks an integer offset in `-N ... +N` (`N` = the value, stored as a signed byte, so only `1 ... 127` have an effect; `0` or negative = no variation). | [ClientSoundArch.cpp:2183](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2183), [ClientSoundArch.cpp:531](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L531) |
| `lod1` | nickname | none | Nickname of another sound archetype used as the lower-detail variant; sets **both** LOD slots. Not validated (an unknown name is resolved at play time). | [ClientSoundArch.cpp:2195](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2195) |
| `lod2` | nickname | none | Second LOD slot only. | [ClientSoundArch.cpp:2197](../../src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp#L2197) |

Any other key logs `unknown [Sound] parameter` and is ignored.

---

## 2. Voice profiles (`[Voice]`, `[Sound]`)

`[Data] voices = <file>`; `LoadClientVoicesIni` ([Voice.cpp:175](../../src/Freelancer/Client/Common/Audio/Voice.cpp#L175)). A `[Voice]` section opens a profile; the `[Sound]` (alias `[VoiceSound]`) sections that follow it describe that profile's messages.

### 2.1 `[Voice]`

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | nickname | none | Profile name (hash is the key; the text is kept). | [Voice.cpp:198](../../src/Freelancer/Client/Common/Audio/Voice.cpp#L198) |
| `extend` | string (≤127 chars) | none | Name of an existing profile. When present, **this `[Voice]` section does not create a profile**: the following `[Sound]` sections are added to the named profile instead (an unknown name means the following sections are rejected with `[Sound] listed outside [Voice] block`). | [Voice.cpp:204](../../src/Freelancer/Client/Common/Audio/Voice.cpp#L204) |
| `script` | string, **repeated** | none | A script name appended to the profile's script list. | [Voice.cpp:217](../../src/Freelancer/Client/Common/Audio/Voice.cpp#L217) |

Other keys log `Voice (...) has invalid parameter`. A profile whose nickname is already registered is dropped (the first definition wins). For a new profile the loader looks for `<Data>\audio\<nickname>.utf`; when that file exists, **it supplies all audio files** by message id and the per-message `file` keys below are ignored.

### 2.2 `[Sound]` / `[VoiceSound]` (inside a profile)

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `msg` | nickname | none (required) | Message id of the line (the nickname that scripts and missions use to request this voice line). A section without `msg` is dropped with `missing [Sound] msg parameter`. A message id already defined in the profile keeps its **first** definition. | [Voice.cpp:292](../../src/Freelancer/Client/Common/Audio/Voice.cpp#L292) |
| `file` | string | none | Audio file for the message. **Order matters:** the file is attached to the message id known at the time the `file` line is read, so `msg` must come **before** `file`; a `file` before `msg` is stored under message id 0. | [Voice.cpp:274](../../src/Freelancer/Client/Common/Audio/Voice.cpp#L274) |
| `priority` | int | `0` | Playback priority, stored as a signed byte. Not validated. | [Voice.cpp:278](../../src/Freelancer/Client/Common/Audio/Voice.cpp#L278) |
| `attenuation` | int | `0` | Volume attenuation, stored as a signed byte. Not validated. | [Voice.cpp:283](../../src/Freelancer/Client/Common/Audio/Voice.cpp#L283) |
| `duration` | – | – | Accepted and ignored. | [Voice.cpp:288](../../src/Freelancer/Client/Common/Audio/Voice.cpp#L288) |

Other keys log `invalid [Sound] parameter`.

---

## 3. `SoundCFG.ini`

Fixed name `audio\SoundCFG.ini`, loaded at the end of `LoadClientIniData` ([DataConfigProgress.cpp:172](../../src/Freelancer/Client/Core/DataConfigProgress.cpp#L172)) by `LoadClientSoundCfgIni` ([SoundConfig.cpp:55](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L55)). Only the `[CFG]` section is read; other sections of the file (for example reverb definitions) are ignored here. The "ducking" settings lower the music/ambience while a comm, a real-time cutscene (RTC) or spaceflight dialogue is playing. Levels are in decibels (`0` = unchanged, negative = quieter), times in seconds. Every value is a number; none is validated.

| Key | Default | Meaning | Source |
|---|---|---|---|
| `COCKPIT_ATTENUATION` | `0` | Extra attenuation applied to sounds in the cockpit mix. | [SoundConfig.cpp:73](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L73) |
| `ducking_rtc_down_by` | `-10` | Ducking level during real-time cutscenes. | [SoundConfig.cpp:75](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L75) |
| `ducking_rtc_down_time` | `0.25` | Time to reach the ducked level in a cutscene. | [SoundConfig.cpp:77](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L77) |
| `ducking_rtc_up_time` | `1` | Time to return to normal after a cutscene. | [SoundConfig.cpp:79](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L79) |
| `ducking_spaceflight_down_by` | `-6` | Ducking level for spaceflight dialogue. | [SoundConfig.cpp:81](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L81) |
| `ducking_spaceflight_down_time` | `0.2` | Time to duck. | [SoundConfig.cpp:83](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L83) |
| `ducking_spaceflight_up_time` | `0.75` | Time to recover. | [SoundConfig.cpp:85](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L85) |
| `ducking_comm_down_by` | `-6` | Ducking level while a comm message plays. | [SoundConfig.cpp:87](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L87) |
| `ducking_comm_down_time` | `0.25` | Time to duck. | [SoundConfig.cpp:89](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L89) |
| `ducking_comm_up_time` | `0.25` | Time to recover. | [SoundConfig.cpp:91](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L91) |
| `music_fade_time` | `3` | Default music fade time in seconds. | [SoundConfig.cpp:93](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L93) |
| `cross_fade_silence` | `-96` | Level treated as silence when music is cross-faded. | [SoundConfig.cpp:95](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L95) |
| `spaceflight_dialogue_pan_range` | `90` | Angular range used to pan spaceflight comm dialogue towards the speaker's direction. | [SoundConfig.cpp:97](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L97) |
| `spaceflight_dialogue_pan_factor` | `20` | Strength of that panning. | [SoundConfig.cpp:99](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L99) |
| `ear_doppler_factor` | none | Doppler factor passed to the sound manager (`SetDopplerFactor`) when the key is present and the sound manager exists. | [SoundConfig.cpp:101](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L101) |
| `ear_rolloff_factor` | none | Distance rolloff factor (`SetRolloffFactor`), same conditions. | [SoundConfig.cpp:107](../../src/Freelancer/Client/Common/Audio/SoundConfig.cpp#L107) |

---

## 4. Effect types and LOD (`[EffectType]`, `[EffectLOD]`)

These two sections live inside the visual-effects file named by `[Data] effects`; the other sections of that file (`[Effect]`, `[VisEffect]`, `[BeamSpear]`, `[BeamBolt]`) are described in [client-world-fx.md](client-world-fx.md). The dispatcher is `EffectArchLoadIni` ([VisEffectArch.cpp:322](../../src/Freelancer/Client/Common/Graphics/VisEffectArch.cpp#L322)); the parsers are in [EffectTypes.cpp](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp).

### 4.1 `[EffectType]`

Overrides the built-in parameters of one effect type ([EffectTypes.cpp:129](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L129)). The built-in values (table 4.3) apply to every type not mentioned.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | string | none | One of the 47 `EFT_*` names of table 4.3 (case-sensitive). All following keys of the section change that type. An unknown name logs `EffectTypes: unknown type` and the section's keys then modify the **previously selected** type (or nothing if there was none). Keys before the first valid `nickname` are ignored. | [EffectTypes.cpp:139](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L139) |
| `priority` | number | per type | Compared by `EffectTypeWithinPerf` with the effect-detail level (`1 - generic_effect_perf`, see [client-ui-config.md](client-ui-config.md#32-performance-option-keys)): the effect is allowed when the level is not above its priority (currently used for splash-hit effects). | [EffectTypes.cpp:157](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L157), [EffectTypes.cpp:120](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L120) |
| `generic_priority` | number | per type | Priority used for generic (non-specific) effects of the type. | [EffectTypes.cpp:159](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L159) |
| `lod_type` | string | per type | `EFT_LOD_TRAIL`, `EFT_LOD_WEAPON`, `EFT_LOD_SMALL`, `EFT_LOD_MEDIUM`, `EFT_LOD_LARGE`, `EFT_LOD_SMALL_DISTANT` (case-insensitive). Any other value (including `EFT_LOD_NONE`) leaves the type unchanged. Selects the row of `[EffectLOD]` used for distance fading. | [EffectTypes.cpp:161](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L161) |
| `radius` | number | per type | Bounding radius for visibility/LOD. A negative value logs an error and is replaced by `1.0`. | [EffectTypes.cpp:174](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L174) |
| `visibility` | string | per type | `EXIST_OFFSCREEN` keeps the effect alive off screen; any other word sets the flag off. | [EffectTypes.cpp:187](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L187) |
| `update` | string | per type | `UPDATE_OFFSCREEN` keeps updating off screen; any other word sets the flag off. | [EffectTypes.cpp:193](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L193) |
| `run_time` | number | per type | Run time in seconds; table entries use `-1` for continuous effects (a negative value sets a flag on the effect archetype, see [EffectTypes.h](../../src/Freelancer/Client/Space/Effects/EffectTypes.h)). | [EffectTypes.cpp:199](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L199) |
| `fps` | number | per type (`5`) | Update rate of the effect. | [EffectTypes.cpp:201](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L201) |
| `pbubble` | number, number | per type | Near and far distance of the effect's "pbubble" range. A warning `pbubble ranges backwards` is logged when far < near (the values are still stored). | [EffectTypes.cpp:203](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L203) |

Any other key logs `EffectType (...) has unknown parameter`.

### 4.2 `[EffectLOD]`

[EffectTypes.cpp:226](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L226). The **first key must be `type`**; if it is not, the section is ignored.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `type` | string | none | Row to define: `lod_type_trail`, `lod_type_weapon`, `lod_type_small`, `lod_type_medium`, `lod_type_large`, `lod_type_small_distant` (case-insensitive). `none` is not accepted. An unknown name logs `invalid LOD type` and ends the section. | [EffectTypes.cpp:230](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L230) |
| `max_lod_screen_size` | number | `-1` | Screen size (radius / distance, scaled by the camera) at and above which the effect is at full intensity. | [EffectTypes.cpp:254](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L254) |
| `min_lod_screen_size` | number | `-1` | Screen size at which the fade-in starts (blend = `(size - min_lod) / (max_lod - min_lod)`, clamped to `0 ... 1`). | [EffectTypes.cpp:256](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L256) |
| `min_screen_size` | number | `-1` | Effects smaller than this on screen are not drawn at all. | [EffectTypes.cpp:258](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L258) |

### 4.3 Built-in effect types

The initial table (`G_EffectTypeTable`, [EffectTypes.cpp:46](../../src/Freelancer/Client/Space/Effects/EffectTypes.cpp#L46)); values in `[EffectType]` sections overwrite these. Columns: priority, generic priority, LOD type, radius, visibility flag, update flag, run time, fps, pbubble near and far.

| Type | priority | generic | LOD type | radius | visibility | update | run_time | fps | pbubble |
|---|---|---|---|---|---|---|---|---|---|
| `EFT_NONE` | 0 | 0 | EFT_LOD_NONE | 10 | - | - | 15 | 5 | 100, 500 |
| `EFT_EXPLOSION_SMALL` | 1 | 0.5 | EFT_LOD_SMALL | 10 | - | - | 15 | 5 | 100, 500 |
| `EFT_EXPLOSION_MEDIUM` | 1 | 0.5 | EFT_LOD_MEDIUM | 50 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | 15 | 5 | 100, 500 |
| `EFT_EXPLOSION_LARGE` | 1 | 0.5 | EFT_LOD_LARGE | 100 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | 15 | 5 | 100, 500 |
| `EFT_EXPLOSION_DEBRIS` | 0 | 0 | EFT_LOD_SMALL | 10 | - | - | 15 | 5 | 100, 500 |
| `EFT_EXPLOSION_SHIP` | 1 | 0.5 | EFT_LOD_MEDIUM | 50 | - | - | 15 | 5 | 100, 500 |
| `EFT_EXPLOSION_MISSILE` | 0 | 0 | EFT_LOD_SMALL_DISTANT | 7.5 | - | - | 15 | 5 | 100, 500 |
| `EFT_EXPLOSION_MINE` | 0 | 0 | EFT_LOD_SMALL_DISTANT | 7.5 | - | - | 15 | 5 | 100, 500 |
| `EFT_MUZZLE_FLASH` | 0 | 0 | EFT_LOD_SMALL_DISTANT | 5 | - | - | 15 | 5 | 100, 500 |
| `EFT_MUZZLE_LARGE_FLASH` | 1 | 0.5 | EFT_LOD_SMALL_DISTANT | 7.5 | - | - | 15 | 5 | 100, 500 |
| `EFT_MISSILE_DRIVE` | 0.5 | 0.5 | EFT_LOD_WEAPON | 100 | EXIST_OFFSCREEN | - | -1 | 5 | 100, 500 |
| `EFT_WEAPON_PROJ` | 1 | 0.5 | EFT_LOD_WEAPON | 15 | EXIST_OFFSCREEN | - | -1 | 5 | 100, 500 |
| `EFT_WEAPON_LARGE_PROJ` | 1 | 0.5 | EFT_LOD_LARGE | 50 | EXIST_OFFSCREEN | - | -1 | 5 | 100, 500 |
| `EFT_WEAPON_IMPACT` | 0.5 | 0.5 | EFT_LOD_SMALL_DISTANT | 7.5 | - | - | 15 | 5 | 100, 500 |
| `EFT_WEAPON_LARGE_IMPACT` | 1 | 0.5 | EFT_LOD_MEDIUM | 20 | - | - | 15 | 5 | 100, 500 |
| `EFT_WEAPON_COUNTER_MEASURE` | 1 | 0.5 | EFT_LOD_SMALL_DISTANT | 7.5 | - | - | 15 | 5 | 100, 500 |
| `EFT_WEAPON_MINE` | 1 | 0.5 | EFT_LOD_MEDIUM | 20 | - | - | 15 | 5 | 100, 500 |
| `EFT_DAMAGE_HULL` | 0.5 | 0.5 | EFT_LOD_SMALL_DISTANT | 7.5 | - | - | 15 | 5 | 100, 500 |
| `EFT_DAMAGE_LARGE_SHIELD` | 1 | 0.5 | EFT_LOD_LARGE | 100 | - | - | 15 | 5 | 100, 500 |
| `EFT_DAMAGE_SHIELD` | 0.5 | 0.5 | EFT_LOD_SMALL | 5 | - | - | 15 | 5 | 100, 500 |
| `EFT_DAMAGE_CRUISE` | 0.5 | 0.5 | EFT_LOD_SMALL_DISTANT | 7.5 | - | - | 15 | 5 | 100, 500 |
| `EFT_DAMAGE_SMOKE` | 0.5 | 0.5 | EFT_LOD_MEDIUM | 20 | EXIST_OFFSCREEN | - | -1 | 5 | 100, 500 |
| `EFT_DAMAGE_LARGE_SMOKE` | 0.5 | 0.5 | EFT_LOD_LARGE | 20 | EXIST_OFFSCREEN | - | -1 | 5 | 100, 500 |
| `EFT_DEBRIS_TRAIL` | 0.5 | 0.5 | EFT_LOD_SMALL | 5 | EXIST_OFFSCREEN | - | -1 | 5 | 100, 500 |
| `EFT_ENGINE_CONTRAIL` | 0 | 0 | EFT_LOD_SMALL | 5 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | -1 | 5 | 100, 500 |
| `EFT_ENGINE_TRAIL` | 1 | 0.5 | EFT_LOD_TRAIL | 100 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | -1 | 5 | 100, 500 |
| `EFT_ENGINE_LARGE_TRAIL` | 1 | 0.5 | EFT_LOD_TRAIL | 100 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | -1 | 5 | 500, 2000 |
| `EFT_ENGINE_FIRE` | 0.5 | 0.5 | EFT_LOD_SMALL_DISTANT | 7.5 | EXIST_OFFSCREEN | - | -1 | 5 | 100, 500 |
| `EFT_ENGINE_LARGE_FIRE` | 0.5 | 0.5 | EFT_LOD_SMALL_DISTANT | 25 | EXIST_OFFSCREEN | - | -1 | 5 | 250, 1000 |
| `EFT_ENGINE_THRUSTER` | 0 | 0 | EFT_LOD_SMALL_DISTANT | 7.5 | EXIST_OFFSCREEN | - | -1 | 5 | 100, 500 |
| `EFT_EQUIP_CLOAK` | 1 | 0.5 | EFT_LOD_SMALL | 5 | - | - | -1 | 5 | 100, 500 |
| `EFT_EQUIP_LARGE_CLOAK` | 1 | 0.5 | EFT_LOD_MEDIUM | 100 | - | - | -1 | 5 | 500, 1500 |
| `EFT_EQUIP_ATTACHED` | 1 | 0.5 | EFT_LOD_LARGE | 100 | EXIST_OFFSCREEN | - | -1 | 5 | 100, 500 |
| `EFT_EQUIP_ATTACHED_LARGE` | 1 | 0.5 | EFT_LOD_LARGE | 500 | EXIST_OFFSCREEN | - | -1 | 5 | 1000, 5000 |
| `EFT_EQUIP_ATTACHED_INSANELY_LARGE` | 1 | 0.5 | EFT_LOD_LARGE | 500 | EXIST_OFFSCREEN | - | -1 | 5 | 1000, 5000 |
| `EFT_MISC_DUST` | 0.5 | 0.5 | EFT_LOD_NONE | 500 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | -1 | 5 | 100, 500 |
| `EFT_MOTION_DUST` | 1 | 1 | EFT_LOD_NONE | 500 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | -1 | 5 | 100, 500 |
| `EFT_JUMP_EFFECTS` | 1 | 0.5 | EFT_LOD_NONE | 0 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | -1 | 5 | 100, 500 |
| `EFT_JUMP_GATE_EFFECTS` | 1 | 0.5 | EFT_LOD_NONE | 0 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | -1 | 5 | 1000, 2500 |
| `EFT_LANE_ACTIVE` | 0.5 | 0.5 | EFT_LOD_NONE | 50 | EXIST_OFFSCREEN | - | -1 | 5 | 100, 500 |
| `EFT_LANE_TUBE` | 1 | 0.5 | EFT_LOD_NONE | 50 | EXIST_OFFSCREEN | - | -1 | 5 | 100, 500 |
| `EFT_LANE_SHIP` | 0.5 | 0.5 | EFT_LOD_MEDIUM | 50 | - | - | 15 | 5 | 100, 500 |
| `EFT_LANE_SHIP_TRAVEL` | 0.5 | 0.5 | EFT_LOD_MEDIUM | 50 | EXIST_OFFSCREEN | - | -1 | 5 | 100, 500 |
| `EFT_CUSTOM_EFFECTS` | 0 | 0 | EFT_LOD_LARGE | -1 | - | - | 15 | 5 | 100, 500 |
| `EFT_CODE_PROJ_EFFECT` | 1 | 0.5 | EFT_LOD_WEAPON | 15 | EXIST_OFFSCREEN | - | -1 | 5 | 100, 500 |
| `EFT_TRACTORBEAM` | 1 | 1 | EFT_LOD_NONE | -1 | EXIST_OFFSCREEN | UPDATE_OFFSCREEN | -1 | 5 | 100, 500 |
| `EFT_FLASHLIGHT` | 1 | 1 | EFT_LOD_NONE | -1 | EXIST_OFFSCREEN | - | -1 | 5 | 100, 500 |

---

## 5. Shape databases (`[Texture]` and `[Shape]`)

A *shape database* maps a shape name to a rectangle of a texture; the UI, HUD, cursors, star glows and many effects draw from them. One parser, `FShapeDB::Load(path, baseDir)` ([ShapeDB.cpp:301](../../src/Freelancer/Client/Common/Graphics/ShapeDB.cpp#L301)), reads all of them. When the base directory is given, the path is joined to it; otherwise it is used as is. A file that cannot be opened logs `unable to load ShapeDB file` and loads nothing. Shape names are compared case-insensitively and are limited to 23 characters; a name defined twice logs `shape name already found` and the **first** definition is kept. A shape lookup that finds nothing logs a `missing shape` warning at the point of use.

Files that are loaded as shape databases:

| File | Named by | Source |
|---|---|---|
| `mouse.ini` (also holds `[Cursor]`, see [client-ui-config.md](client-ui-config.md#6-mouse-cursors-mouseini)) | fixed name | [Mouse.cpp:1109](../../src/Freelancer/Client/Common/Mouse.cpp#L1109) |
| `Interface\ButtonTextures.ini` | fixed name | [ButtonMontage.cpp:44](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp#L44) |
| `Interface\NeuroNet\NavMap\NewNavMap\NavMapTextures.ini` | fixed name | [NNNavMap.cpp:1023](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMap.cpp#L1023) |
| `Interface\UI\UITextures.ini` | fixed name | [UIScroll.cpp:154](../../src/Freelancer/Client/Interface/UIPage/UIScroll.cpp#L154) |
| `solar\StarArch.ini` | fixed name (the same file also carries star/lens-glow sections, see [client-world-fx.md](client-world-fx.md)) | [StarSphere.cpp:2521](../../src/Freelancer/Client/Space/Environment/StarSphere.cpp#L2521) |
| the `shapes` file of `[HUD]` in `hud.ini` | [client-ui-config-windows.md](client-ui-config-windows.md#41-hud) | [HUD.cpp:451](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L451) |
| every `[Data] effect_shapes` file | `Freelancer.ini` | [DataConfigProgress.cpp:135](../../src/Freelancer/Client/Core/DataConfigProgress.cpp#L135), [ShapeDB.cpp:721](../../src/Freelancer/Client/Common/Graphics/ShapeDB.cpp#L721) |
| every `file =` of a `[TexturePanels]` section in system, nebula and asteroid-field files | [systems-and-bases.md](systems-and-bases.md), [client-world-fx.md](client-world-fx.md) | [StarSys.cpp:421](../../src/Freelancer/Client/Space/Environment/StarSys.cpp#L421), [TexturePanels.cpp:961](../../src/Freelancer/Client/Space/Environment/TexturePanels.cpp#L961) |

### 5.1 `[Texture]` section (repeated)

The keys form a small state machine and are processed in order. Typical use:

```ini
[Texture]
file         = textures\example_atlas.txm       ; texture archive to load
texture_name = example_atlas_tex                ; texture inside the archive
shape_name   = button_normal                    ; start a shape on that texture ...
dim          = 0, 0, 64, 64                     ; ... and give it a rectangle
shape_name   = button_pressed
dim          = 64, 0, 64, 64
tex_shape    = example_full_tex                 ; one more texture, whole-texture shape of the same name
```

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `file` | string | none | Texture archive (`.txm`) to load; the path goes to the data file system. An empty value, or the same name as the previous `file` (case-insensitive), is ignored. If the archive cannot be opened the game logs `file not found`. All archives loaded by one call are released again at the end of the load, so the textures stay only as long as shapes reference them. Resets the current texture. | [ShapeDB.cpp:351](../../src/Freelancer/Client/Common/Graphics/ShapeDB.cpp#L351) |
| `name` or `texture_name` (synonyms) | string | none | Selects the texture by name inside the loaded archives (CRC-32 of the name). A texture that is not found logs `missing texture`; the current texture is then empty. Logs `shape definition never followed texture` if the previous texture selection was not followed by a shape. | [ShapeDB.cpp:399](../../src/Freelancer/Client/Common/Graphics/ShapeDB.cpp#L399) |
| `shape_name` | string (≤23 chars) | none | Starts a new shape on the current texture (it covers the whole texture until a `dim` follows). Error `'shape_name' field must be preceeded by valid 'texture_name' field` without a current texture. | [ShapeDB.cpp:435](../../src/Freelancer/Client/Common/Graphics/ShapeDB.cpp#L435) |
| `tex_shape` | string | none | Shortcut: selects the texture of that name **and** creates a shape of the same name covering the whole texture. A missing texture is skipped. | [ShapeDB.cpp:472](../../src/Freelancer/Client/Common/Graphics/ShapeDB.cpp#L472) |
| `dim` | 4 to 8 numbers | none | `dim = x, y, w, h [, ul_u, ul_v, lr_u, lr_v]` — sets the rectangle of the shape just started by `shape_name` (see 5.3). The first four values are required; the last four read as `0` when omitted. A `dim` without a preceding `shape_name` logs an error and is ignored; it ends the shape (a second `dim` needs a new `shape_name`). | [ShapeDB.cpp:518](../../src/Freelancer/Client/Common/Graphics/ShapeDB.cpp#L518) |

Any other key logs `unknown [Shape] parameter` (the message says `[Shape]` even inside `[Texture]`) and is ignored.

### 5.2 `[Shape]` section (repeated)

Defines one shape on the texture selected by the most recent `[Texture]` section (the selection survives from section to section). An error `bad texture id` is logged when there is none.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `name` or `shape_name` | string (≤23 chars) | none (required) | Shape name. A section without a name logs `no shape name was specified`. | [ShapeDB.cpp:579](../../src/Freelancer/Client/Common/Graphics/ShapeDB.cpp#L579) |
| `x`, `y` | number | `0` | Top-left corner of the rectangle. | [ShapeDB.cpp:592](../../src/Freelancer/Client/Common/Graphics/ShapeDB.cpp#L592) |
| `w`, `h` | number | `0` | Size of the rectangle. | [ShapeDB.cpp:600](../../src/Freelancer/Client/Common/Graphics/ShapeDB.cpp#L600) |
| `upper_left` | number, number | `-1, -1` | Corner of the inner (content) area, same units as `x`/`y`; a negative component means "use the rectangle's edge". | [ShapeDB.cpp:608](../../src/Freelancer/Client/Common/Graphics/ShapeDB.cpp#L608) |
| `lower_right` | number, number | `-1, -1` | Opposite corner of the inner area; `1` is added to each component (the values are inclusive pixel coordinates). | [ShapeDB.cpp:613](../../src/Freelancer/Client/Common/Graphics/ShapeDB.cpp#L613) |
| `dim` | 8 numbers | – | Sets `x, y, w, h, upper_left (2), lower_right (2)` at once; **no** `+1` is applied to the `lower_right` pair, and omitted values read as `0`. | [ShapeDB.cpp:619](../../src/Freelancer/Client/Common/Graphics/ShapeDB.cpp#L619) |

Any other key logs `unknown shape parameter`.

### 5.3 Rectangle rules

Applied by `FTexShape::SetRect` ([ShapeDB.cpp:143](../../src/Freelancer/Client/Common/Graphics/ShapeDB.cpp#L143)) to every shape:

* `x`, `y`: if both are `<= 1` they are taken as fractions of the texture size and multiplied by the texture width/height; otherwise they are texel positions.
* `w`, `h`: if either is `0`, **both** become the full texture size. If both are `<= 1` (and non-zero) they are fractions of the texture size; otherwise texels.
* The texture coordinates are inset by `0.01` texel on every edge so that neighbouring shapes in an atlas do not bleed.
* `upper_left` / `lower_right`: a negative component is replaced by the corresponding edge of the rectangle; they define the inner area from which the shape's scale and centre offset are computed.

---

## 6. Debris (`[Debris]`)

`[Data] debris = <file>`; loaded by `LoadDebrisArchFile` ([Debris.cpp:151](../../src/Freelancer/Client/Space/Objects/Debris.cpp#L151)); only `[Debris]` sections are read, each parsed by `ReadDebrisArch` ([Debris.cpp:74](../../src/Freelancer/Client/Space/Objects/Debris.cpp#L74)). A file that cannot be opened logs `Failed to open debris file`. A section without `nickname` is dropped. When a nickname already exists, the **first** definition is kept and the later one is discarded (the log text `First overwritten with second` is misleading).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | nickname | none (required) | Name by which other files (for example explosion definitions) refer to this debris type. | [Debris.cpp:83](../../src/Freelancer/Client/Space/Objects/Debris.cpp#L83) |
| `trail` | nickname | none | Effect archetype attached as a trail to each piece. | [Debris.cpp:87](../../src/Freelancer/Client/Space/Objects/Debris.cpp#L87) |
| `lifetime` | number [, number] | min `0`, max `3.4e38` | `lifetime = <min>[, <max>]` in seconds. One value sets min and max to it; if the second value is below the first, max becomes min. | [Debris.cpp:91](../../src/Freelancer/Client/Space/Objects/Debris.cpp#L91) |
| `explosion` | nickname | none | Explosion archetype created when a piece dies by exploding. | [Debris.cpp:102](../../src/Freelancer/Client/Space/Objects/Debris.cpp#L102) |
| `death_method` | string | `vanishing` | `exploding` or `vanishing` (case-insensitive). Any other value leaves the previous setting (the default, `vanishing`). A vanishing piece may be removed as soon as it has lived longer than the minimum lifetime. | [Debris.cpp:106](../../src/Freelancer/Client/Space/Objects/Debris.cpp#L106) |
| `linear_drag` | number | `0` | Linear drag. Not validated. | [Debris.cpp:120](../../src/Freelancer/Client/Space/Objects/Debris.cpp#L120) |
| `angular_drag` | number ×3 | `0, 0, 0` | Angular drag per axis. Not validated. | [Debris.cpp:124](../../src/Freelancer/Client/Space/Objects/Debris.cpp#L124) |

---

## 7. Dynamic asteroids (`[DynamicAsteroids]`)

A `[DynamicAsteroids]` section sits inside an asteroid-field file (the rest of the field file, `[Field]`, `[Band]`, billboards and so on, is in [client-world-fx.md](client-world-fx.md)); it is dispatched from `ParseFieldSection` ([CliAsteroid.cpp:744](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L744)) and parsed by `FCliDynamicAsteroid::ParseIni` ([CliDynamicAsteroidGameobj.cpp:378](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp#L378)). It configures a pool of asteroids that are spawned around the camera and recycled. A field can contain several such sections; each creates its own pool.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `asteroid` | string | none | Nickname of a *dynamic asteroid archetype* (hashed). Not found: warning `dynamic asteroid archetype ... not found` and the pool stays empty. | [CliDynamicAsteroidGameobj.cpp:384](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp#L384) |
| `count` | number → int | `10` | Pool size before detail scaling; the real pool is `int(count * detail_scale + 0.5)`, where the detail scale is `(1 - d) * 0.5 + d` for the global asteroid detail `d` (the `Asteroids` performance option, `1` by default, i.e. a scale between 0.5 and 1). Not validated (a negative value gives an invalid allocation). | [CliDynamicAsteroidGameobj.cpp:403](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp#L403), [CliAsteroid.cpp:946](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L946) |
| `placement_radius` | number | `150` | Radius around the camera in which asteroids are placed; the inner radius is set to `0.7 *` this value (default inner `75`). | [CliDynamicAsteroidGameobj.cpp:407](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp#L407) |
| `max_velocity` | number | `50` | Upper bound of the random initial speed. | [CliDynamicAsteroidGameobj.cpp:414](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp#L414) |
| `max_angular_velocity` | number | `5` | Upper bound of the random spin. | [CliDynamicAsteroidGameobj.cpp:418](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp#L418) |
| `color_shift` | number ×3 | `1, 1, 1` | Per-channel colour multiplier applied to the asteroids. | [CliDynamicAsteroidGameobj.cpp:422](../../src/Freelancer/Client/Space/Environment/CliDynamicAsteroidGameobj.cpp#L422) |
| `zone` | string | the field's zone | Zone nickname (in the active system) in which the pool spawns. Read in a second pass by the parent ([CliAsteroid.cpp:958](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L958)); an unknown zone logs `linked to missing Zone`; with no valid `zone` the field's own zone is used. | [CliAsteroid.cpp:958](../../src/Freelancer/Client/Space/Environment/CliAsteroid.cpp#L958) |

Dynamic asteroids are only simulated while the game option `DYN_ASTEROIDS` is on.

---

## 8. Graph library (`[IGraph]`)

`[Data] igraph = <file>`; `GraphLibraryLoad` ([GraphLibrary.cpp:338](../../src/Freelancer/Client/Common/Graphics/GraphLibrary.cpp#L338)). Defines named piecewise curves (`IGraph`) that other systems sample (colour-over-time and similar). **Errors in this file raise a Windows message box** (`unable to open IGraph file`, `invalid IGraph::ElemType`, `unknown IGraph parameter`, `unable to create IGraph object (duplicate?)`), so a typo is immediately visible.

Each `[IGraph]` section has the shape `nickname`, `type`, then a list of `point` lines. The `type` line starts the point list: **every key after `type` must be `point`**, so `nickname` has to come first.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | string (≤127 chars) | none | Curve name (case-insensitive; a duplicate name is an error and the curve is not created). | [GraphLibrary.cpp:370](../../src/Freelancer/Client/Common/Graphics/GraphLibrary.cpp#L370) |
| `type` | string | none | Element type: `FLOAT`, `COLOR` or `INTEGER` (case-insensitive). Anything else shows an error box and the section is skipped. | [GraphLibrary.cpp:385](../../src/Freelancer/Client/Common/Graphics/GraphLibrary.cpp#L385) |
| `point` | **repeated**; `x, value` | none | One key of the curve. `x` is a number (the position along the curve, normally increasing; not validated). `value` is a number for `FLOAT`; for `INTEGER` and `COLOR` it is truncated to a 32-bit integer. At most 1024 points per curve are held; more overflow the loader's buffer (not checked). | [GraphLibrary.cpp:416](../../src/Freelancer/Client/Common/Graphics/GraphLibrary.cpp#L416) |

---

## 9. Mission-created solars: `Universe\MissionCreatedSolars.ini`

Fixed name, relative to the Data path; loaded once, on first use ([MissionCreatedSolars.cpp:16](../../src/Freelancer/Client/Space/Environment/MissionCreatedSolars.cpp#L16)). It gives position and info-card text for bases that missions create at run time and which therefore have no `[Object]` in a system file; the navigation map uses it ([NNNavMapUpdate.cpp:227](../../src/Freelancer/Client/NeuroNet/NavMap/NNNavMapUpdate.cpp#L227)). A missing file means no entries.

`[MissionCreatedSolar]` (repeated section):

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `base` | nickname | none | Base nickname (hashed). | [MissionCreatedSolars.cpp:44](../../src/Freelancer/Client/Space/Environment/MissionCreatedSolars.cpp#L44) |
| `ids_info` | number → int | none | String-resource id of the info card. | [MissionCreatedSolars.cpp:49](../../src/Freelancer/Client/Space/Environment/MissionCreatedSolars.cpp#L49) |
| `pos` | number ×3 | none | System position `x, y, z`. | [MissionCreatedSolars.cpp:54](../../src/Freelancer/Client/Space/Environment/MissionCreatedSolars.cpp#L54) |

A record is added **as soon as all three keys have been seen in the section** (in any order), and the "seen" flags are then reset, so one section can produce several records if the keys repeat. The last values of each key carry over between sections (they are not cleared), so a section that repeats only `base` reuses the previous `ids_info` and `pos` only if all three were seen again in it. Lookups return the first record with a given base.

---

## 10. Planet-ring file (`FTexturePanels::Load`)

A solar object in a system file can name a ring with `ring = <zone nickname>, <file>` ([ClientSolarGameobj.cpp:1108](../../src/Freelancer/Client/Space/Objects/ClientSolarGameobj.cpp#L1108), see [systems-and-bases.md](systems-and-bases.md)). The `<file>` is read by `FTexturePanels::Load` ([TexturePanels.cpp:932](../../src/Freelancer/Client/Space/Environment/TexturePanels.cpp#L932)); the zone must exist in the active system (without it the log reads `planet ring must have zone` and no ring is built). The ring is a flat band between the zone's two sizes, drawn as a mesh.

### 10.1 `[TexturePanels]`

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `file` | string, **repeated** | none | Shape database ([section 5](#5-shape-databases-texture-and-shape)) holding the ring textures, resolved against the Data path. | [TexturePanels.cpp:965](../../src/Freelancer/Client/Space/Environment/TexturePanels.cpp#L965) |

### 10.2 `[Exterior]`

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `color` | number ×3 | previous value | R, G, B of the ring, each `0 ... 255` (divided by 255). | [TexturePanels.cpp:977](../../src/Freelancer/Client/Space/Environment/TexturePanels.cpp#L977) |
| `shape` | string | none | Shape (from the `[TexturePanels]` databases) used for the ring. An unknown name logs `shape ... not found for rings`. | [TexturePanels.cpp:983](../../src/Freelancer/Client/Space/Environment/TexturePanels.cpp#L983) |
| `detail_shape` | string | none | Optional second shape drawn as detail over the first. | [TexturePanels.cpp:991](../../src/Freelancer/Client/Space/Environment/TexturePanels.cpp#L991) |
| `detail_tile` | number, number | previous value | Tiling of the detail shape; the second value is truncated to an integer. | [TexturePanels.cpp:1001](../../src/Freelancer/Client/Space/Environment/TexturePanels.cpp#L1001) |
| `opacity` | number | `1.0` | Ring opacity. | [TexturePanels.cpp:1006](../../src/Freelancer/Client/Space/Environment/TexturePanels.cpp#L1006) |
| `thickness_edge` | number | `0.1` | Edge fade thickness parameter. | [TexturePanels.cpp:1008](../../src/Freelancer/Client/Space/Environment/TexturePanels.cpp#L1008) |
| `inner_edge` | number | `0.1` | Inner edge fade parameter. | [TexturePanels.cpp:1010](../../src/Freelancer/Client/Space/Environment/TexturePanels.cpp#L1010) |
| `outer_edge` | number | `0.1` | Outer edge fade parameter. | [TexturePanels.cpp:1012](../../src/Freelancer/Client/Space/Environment/TexturePanels.cpp#L1012) |
| `num_segments` | number → int | `32` | Number of segments around the ring (the mesh has `2 * num_segments` vertices). Not validated (`0` divides by zero when the angle step is computed). | [TexturePanels.cpp:1014](../../src/Freelancer/Client/Space/Environment/TexturePanels.cpp#L1014) |
| `transition_dist` | number | `150` | Distance of the transition between the ring and its far representation. | [TexturePanels.cpp:1016](../../src/Freelancer/Client/Space/Environment/TexturePanels.cpp#L1016) |

### 10.3 `[Clouds]` (repeated)

Adds a layer of cloud panels to the ring. The keys are those of a nebula `[Clouds]` section, parsed by the nebula code ([NebulaClouds.cpp:815](../../src/Freelancer/Client/Space/Environment/NebulaClouds.cpp#L815)); see [client-world-fx.md](client-world-fx.md). Each section creates one cloud layer.
