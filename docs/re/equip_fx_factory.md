# EquippedObj: client equipment FX

For every piece of equipment, the client game object of a ship or solar creates a small notifier wrapper (`ClientEquip`) and puts it into the list of the object (`+0xb8`, count at `+0xbc`). The game object is `FClientGameobj` (`src/Freelancer/Client/Space/Objects/GameObj.h`, `src/Freelancer/Client/Space/Objects/GameObj.cpp`; `Client\Space\EquippedObj.cpp` in the original). The wrappers react to equipment events (firing, a hit, switching on), are updated every frame, and play sounds, lights and particles.

This page describes the structure. Facts about single functions are in the comments at the functions.

Port files, under `src/Freelancer/Client/Space/`:

- `Effects/ClientEquipFX.{h,cpp}`: factory, cleanup, rebuild.
- `Objects/GameObj.h`, `Objects/GameObj.cpp`: list initialisation.
- `Objects/EquippedObj.cpp`: equipment messages.
- `Effects/CliLauncher.*`: firing, activation, explosion.
- `Effects/CliTractorBeam.cpp`.

## Structure

- The object stores a `CEqObj*` (`+0x10`) and accepts equipment only if `(ObjectClass & 0x103) == 0x103`. A list node is `{Next, Prev, Wrapper*}`.
- A wrapper is a descendant of `ClientEquip`. Slot 0 is the notification (`INotify`), slot 1 is the deleting destructor, and slot 2 is `bool Update(float)`. The update of the object calls slot 2 of every wrapper. On a `false` answer it calls the destructor and unlinks the node. In the port the base is `FClientEquip : INotify`, the node is `FEquipFxListNode`, and the per-type tables are ordinary virtual overrides.
- **Rebuild** (`FClientGameobj::RebuildEquipFx`) does these steps:
  1. Clear the list.
  2. Walk all equipment of the ship and call `FClientGameobj::CreateEquipFx(id)` for each piece.
  3. Scan the fuse ignitions (`Fuse::Load` of prototypes through `ClientFuseDB`).
  4. Resolve the explosion archetype (`EquippedObjResolveExplosion`, vtable offset `+0x170` of the object).

  The ship and solar `IObjRW` loaders call it, and so does `SpawnPlayerShip` (slot 92 of the game object) before the player observer is installed.

## Equipment type and wrapper

The factory chooses the class by the `CEquip` type mask (`EEquipType`):

| Type | Value | Port class | Size |
|---|---:|---|---:|
| Light | `0x1` | `FCliLightEquipFx` | `0x20` |
| AttachedFX | `0x2` | `FCliAttachedFxEquipFx` | `0x20` |
| MineDropper | `0x20` | `FCliMineDropperFx` | `0x40` |
| CmDropper | `0x40` | `FCliCmDropperFx` | `0x40` |
| Gun | `0x80` | `FCliGunFx` | `0x44` |
| Shield | `0x100` | `FCliShieldEquipFx` | `0x18` |
| ShieldGenerator | `0x200` | `FCliShieldGenEquipFx` | `0x10` |
| Thruster | `0x400` | `FCliThrusterEquipFx` | `0x20` |
| CloakingDevice | `0x1000` | `FCliCloakEquipFx` | `0x10` |
| Engine | `0x20000` | `FCliEngineEquipFx` | `0x60` |
| Tractor | `0x100000` | `FCliTractorEquipFx` | `0x38` |
| RepairDroid | `0x200000` | `FCliRepairDroidEquipFx` | `0x20` |
| InternalFX | `0x400000` | `FCliInternalFxEquipFx` | `0x14` |
| TradeLane | `0x800000` | `FCliTradeLaneEquipFx` | `0x34` |

The weapon family (`FCliLauncherFx`, 0x40, the common base of mines, countermeasures and guns) has its own slots 3–5: `TryFire`, `FireBarrelAim` and `FireDirect`. Their only external caller is the firing dispatcher `FClientEquippedObj::FireWeapons`, which then plays the common "single" sounds once. The gun is `0x44`. At `+0x40` it holds the turret voice, which no destructor frees.

Besides weapons, the shield wrapper (`FCliShieldEquipFx`, `0x18`) is the only one with slots of its own: recharge, removal on collapse (the `collapse` and `rebuilt` sounds of the generator), collision, and munition hit. The hit slots of the object send a hit on the shield subobject (`SubObjectID::IsShieldEquipID`, type `0x100`) to it.

The tradelane wrapper holds two `AnimDB::VChannel`s. They are registered every frame and rotate the `TLR_Left` and `TLR_Right` joints by the rotation angle.

## Lights

Equipment lights enter the common effects hierarchy (`FEffectBase`), go through the shared batch of screen quads, and are drawn by their own class `FCliEquipLight` (effect bucket `0x2e`). The port has no separate light driver. The `Light` wrapper reacts to the events `0xa`, `0xb` and `0xc`, and a separate call activates it.

## Firing chain

1. `FClientEquippedObj::FireWeapons` (the dispatcher; it walks the same `+0xb8` list).
2. `TryFire` or `FireDirect` of the socket.
3. `FCliLauncherFx::FireProjectiles`.
4. The client projectile game object (`FClientMunitionGameobj`, `FClientBeamGameobj` or `FClientProjectileGameobj`).
5. Effect activation (`FClientBeamGameobj::ActivateEffects`).
6. `FBeamEffect::Start`.

The client entry of firing is `FClientEquippedObj::HandleEquipMsg` (operations `0x18` for fire and `0x19` for equipment activation). `FClientEquippedObj::ShipPreprocessEquipUpdate` calls it, and `FClientEquippedObj::ShipHandleEquipUpdate` calls that. The server side is `IServerImpl::FireWeapon`.

## Known gaps

- The ammo of the launchers of the player is taken out of the inventory item after each shot (`FCliLauncherFx::TryFire`, through `RemovePlayerEquipRetail` in `Core/Player.cpp`).
- Where the port still differs from the original in this area, the comments at the functions in `ClientEquipFX.cpp`, `CliLauncher.cpp`, `GameObj.cpp` and `EquippedObj.cpp` say so. Defects of the original that the port corrects are in [retail_bugs_fixed.md](../retail_bugs_fixed.md), and those it keeps in [retail_bugs_kept.md](../retail_bugs_kept.md).
