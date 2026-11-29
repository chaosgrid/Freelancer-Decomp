# Dealer equipment info card

When the player selects an item in the buy or sell window (equipment, ship), the window updates the description panel: name, IDS text and a block of statistics.

`NnInventory::ShowInfoCard(ArchId, Ids)` handles the selection (`src/freelancer/Client/NeuroNet/Economy/nn_inventory.cpp`, `FUN_0047ba90` in the original; the trade window is `NN_Inventory` or `NN_Dealer`). `BuildDealerEquipmentStatText` builds the statistics text (`src/freelancer/Client/NeuroNet/Economy/dealer_equip_stats.{h,cpp}`, `FUN_00484090` in the original). Notes on single functions are in the comments at those functions. Defects of the original that the port corrects are in [retail_bugs_fixed.md](../retail_bugs_fixed.md), and those it keeps in [retail_bugs_kept.md](../retail_bugs_kept.md).

## Panel layout

The panels are `RichTextWin` objects. `+0x398`, `+0x39c` and `+0x3a0` are `InfoCard_Facts`, `InfoCard_Stats` and `InfoCard_Values`. `+0x4bc` is `InfoCard_Info`.

The statistics generator is called for the same `ArchId` in three modes. The flags `(bEmitLabels, bEmitValues)` select the mode:

| Mode | Flags | Purpose |
|---|---|---|
| label column | `(1, 0)` | left column of the two-column layout |
| value column | `(0, 1)` | right column |
| full block | `(1, 1)` | single panel |

The two-column path is used for the classes `ShieldGenerator`, `Thruster`, `Gun`, `MineDropper`, `CounterMeasureDropper`, `RepairKit`, `ShieldBattery`, `Munition`, `Mine` and `CounterMeasure`. These are the classes that the generator can format. The column panels must exist.

For ships (`+0x4e0 != 0`), the description comes from `IdsInfo1/2/3` of the ship, and no statistics block is built.

`AppendCommodityTradeReport` builds the block that compares the prices of a commodity at all bases (`Economy/commodity_by_base.cpp`, `FUN_004704d0` in the original).

## Statistics generator

The class is `Equipment::get_class_type()`. Values outside the listed classes give a single empty line. All labels are IDS strings. The module is found by the high word (like `FUN_004347e0`). Numbers are printed truncated toward zero (`_ftol`) in the formats `%d`, `%0.2f` and `%d%%`. Energy damage is always recomputed through `ShieldEquipConsts::HULL_DAMAGE_FACTOR`.

| Class | Lines |
|---|---|
| ShieldGenerator | class and level by hardpoint type, capacity, regeneration, rebuild power |
| Thruster | energy usage, speed estimate `(MaxThrust + 48000) / 600` |
| Gun | class and level (by the maximum of the hardpoint type), hull damage, energy damage, two ranges, refire rate `1/RefireDelay`, energy usage or homing turn rate |
| MineDropper | hull and energy damage, maximum mine speed; the lines end there |
| CounterMeasureDropper, CounterMeasure | range, diversion percentage |
| RepairKit, ShieldBattery | `Root::HitPts` |
| Munition, Mine (as a commodity) | hull and energy damage, explosion radius |

The hardpoint type gives the class and level of a weapon or shield. The ranges GunSpecial1–10, TurretSpecial1–10, FighterShieldSpecial1–10, EliteShieldSpecial1–10 and FreighterShieldSpecial1–10 give the class (IDS `0x395`…`0x399`) and the level `type − range start + 1`. Other types skip both lines.

The port reproduces a quirk of the original. For a guided munition (`Munition.Motor` lifetime greater than zero), the first range shows `SeekerRange`. This value is the leftover on the FPU stack after the `FSTP` of the full formula, and not the computed value.

The IDS labels (`0x6cf`…`0x6e0`, `0x3b1`, `0x3c6`, `0x3d1`) are laid out in a table in `dealer_equip_stats.cpp`, which is the only source. The field offsets of `Launcher`, `Munition`, `Mine`, `CounterMeasure`, `ShieldGenerator`, `Thruster`, `Explosion` and `MotorData` are in `src/include/common_archetype.h`.
