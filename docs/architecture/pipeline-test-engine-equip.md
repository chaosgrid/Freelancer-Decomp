---
title: Engine equipment and physics controller wiring (pipeline test)
summary: Pipeline test fixture exercising symbol links, excerpts, and anchored Mermaid diagrams on CEEngine in Common.dll.
audience:
  - contributors
  - modders
symbols:
  - CEEngine
  - CPhysControllerEquip
  - CInternalEquip
  - Archetype::CEngineArchetype
depends_on: []
pipeline_test: true
---

> **Pipeline test notice.** This short article is a Phase 1 fixture used to verify anchor validation, code excerpts, and diagram links. It will be replaced when Phase 2 stories are written.

## Purpose

[[CEEngine]] implements ship engine equipment inside `Common.dll` and runs in both the client and server processes. It combines two roles through multiple inheritance: as a [[CInternalEquip]] it participates in the ship's equipment manager, activation state, and update loop; as a [[CPhysControllerEquip]] it registers as a [[PhySys::CController]] that applies forward thrust during each physics simulation step.

## How it works

When a ship mounts an engine, [[CEEngine::CEEngine]] collects the ship's `HpEngine0<N>` hardpoints into `m_Nozzles` and activates the equipment. Activation calls [[CEquip::Activate]]; if activation succeeds, [[CEEngine::EnableController]] registers the engine with the ship's physics object through [[CPhysControllerEquip::ControlObject]]. On each game tick, [[CEEngine::Update]] advances the cruise charge timer and wakes the physics controller when throttle changes. During physics simulation, [[CEEngine::do_simulation_controller]] consumes power and applies thrust along the ship's `-Z` axis.

```mermaid
flowchart LR
  Ctor["CEEngine::CEEngine"] --> Act["CEEngine::Activate"]
  Act --> BaseAct["CEquip::Activate"]
  BaseAct --> En["CEEngine::EnableController"]
  En --> Ctrl["CPhysControllerEquip::ControlObject"]
  Upd["CEEngine::Update"] --> Cruise["CEEngine::EngageCruise"]
  Ctrl --> Sim["CEEngine::do_simulation_controller"]
  %% anchor Ctor -> CEEngine::CEEngine
  %% anchor Act -> CEEngine::Activate
  %% anchor BaseAct -> CEquip::Activate
  %% anchor En -> CEEngine::EnableController
  %% anchor Ctrl -> CPhysControllerEquip::ControlObject
  %% anchor Upd -> CEEngine::Update
  %% anchor Cruise -> CEEngine::EngageCruise
  %% anchor Sim -> CEEngine::do_simulation_controller
```

## Where it lives

The class declarations live in [[src/include/Common/EngineEquip.h]] and the implementation lives in [[src/Game/Common/Equipment/EEngine.cpp]].

:::excerpt CEEngine::CEEngine
from: BuildNozzleHPName
to: DisableController\(\);
caption: Hardpoint nozzle enumeration and controller activation in CEEngine::CEEngine
:::

Deactivating the engine disengages cruise first so the physics controller stops applying cruise thrust before unregistering:

:::excerpt CEEngine::Activate
caption: Full definition of CEEngine::Activate
:::

## Data files and modding hooks

Engine parameters come from `[Engine]` entries loaded into [[Archetype::CEngineArchetype]] (thrust force, linear drag, reverse fraction, cruise charge time, and power draw). Exhaust nozzles require matching `HpEngine01`, `HpEngine02`, ... hardpoints on the ship model up to `NumExhaustNozzles`. When a sub-object holding a nozzle is destroyed, [[CEEngine::NotifyArchGroupDestroyed]] removes the corresponding nozzle entry; once no nozzles remain on a destructible engine, [[CEEngine::IsFunctioning]] returns `false`.

## Differences from the original

[[CEEngine]] omits an unused 4-byte field at offset `+0x48` that the original constructor left uninitialized and nothing reads (noted in [[src/include/Common/EngineEquip.h]]). Thrust calculations, cruise charge timing, and controller registration follow the original behaviour.
