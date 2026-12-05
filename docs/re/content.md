# Content.dll: campaign and world game logic

`Content.dll` contains the game logic on top of `Server.dll`: story missions and scripts, random missions, space and base population, NPC radio chatter (GCS), pilot behaviour, base data (`mbases.ini`) and player state. It is not a DACOM component. It is a set of Server "controllers".

This page is meant for anyone who edits `src/Game/Content`. Facts about single functions, and their addresses in the original, are in the comments at the functions in `src/Game/Content` (module `Content.dll`, image base `0x06ea0000`).

Mission script formats: [content_mission_script.md](content_mission_script.md) (state machine, `[Trigger]`) and [missions-conditions.md](../ini/missions-conditions.md) / [missions-actions.md](../ini/missions-actions.md) (arguments of `Cnd_*` and `Act_*`).

## How the module is loaded

- The module has no `RegisterComponent`, no `"1.11_…"` IID strings and no `FDUMP`. It imports only `stricmp` and `DACOM_Acquire` (creation of `"3DMathEngine"`) from DACOM. Its exports are the same as in the original: `CreateInstance`, `DestroyInstance`, and the class `IDLL` (constructors, destructor, `operator=`, vftable).
- **Server.dll** loads it. `IServerImpl::Startup` reads `[Initial SP DLLs]` and `[Initial MP DLLs]` of `freelancer.ini` (lines `DLL = <file>, <name>, <priority>`). For each line it calls `pub::Controller::Create(file, name, nullptr, priority)`, which calls `LoadLibrary`, then `GetProcAddress("CreateInstance")`, then `CreateInstance(ControllerId, name, parms)`. Content itself calls `Create("Content.dll", …)` for `Story` and the missions. The module path comes from `GetModuleFileNameA`.
- `CreateInstance` is a `stricmp` chain over 23 names. An unknown name returns `0`, and Server calls `DestroyInstance(0)` and `FreeLibrary`. The names `AISandbox` and `TestAutomation` in the `freelancer.ini` of the original behave this way. No module of the original has these names, so there is nothing to implement.
- A controller object inherits `IDLL`. Slot 0 is `HandleMessage(msg, payload)` (pure virtual in the base). Slot 1 is the destructor (`DestroyInstance` calls it with `1`). `ControllerId` is a 30-bit counter.
- The priority sets the order in the controller queue: `HIGHEST=0 … LOWEST=4`.
- `pub::Controller::SetHeartbeatInterval` (in seconds) sets the tick rate. The tick message is `0x20`. An interval below 0 (default `-1`) disables the tick. An interval above 0 accumulates `dt` and sends `0x20` with `float* dt` in the payload.

## Controllers

| Name | SP/MP | Priority (ini) | Heartbeat | Role |
|---|---|---|---|---|
| `GameSupport` | both | HIGHEST | 1.0 s | Loads all data tables (see below), player state, statistics, save/load of `[mPlayer]`, system changes, best paths |
| `SpaceSupport` | both | NORMAL | 1.0 s | Gates, docks, docking queues, ship creation/outfitting, tradelane, combat reputation |
| `BaseSupport` | both | NORMAL | none | Bases: GCS scripts of bartenders/traders (`scripts\gcs\genericScripts.ini`), news, GF object selection |
| `SpacePop` | both | LOWEST | 3.0 s | Space populator (encounters) |
| `BasePop` | both | LOWEST | none | Base populator (room NPCs) |
| `StoryLauncher` | SP only | BELOW_NORMAL | none | Reads `missions\specific_npc.ini`; on message `7` creates `Story` |
| `Story` | SP | (created by code, NORMAL) | 5.0 s | Campaign: `[StoryInfo]`, chapter number, launches `Mission_*` |
| `Mission_01a`, `Mission_01b`, `Mission_02` … `Mission_13` | SP | — | set by the constructor (0.033 s for `01a`) | Story missions: in the original each has its own class, constructor and object size (0x440 for 01a, 0x330 for 01b, 0x32C for the rest); in the port `Mission_02` … `Mission_12` are one class, `CChapterMission`, built from a row of `STORY_CHAPTER_ROWS` ([StoryMissions.cpp](../../src/Game/Content/Missions/StoryMissions.cpp)) |
| `GenericMission` | SP | — | — | Story mission from an arbitrary INI (path is `CreateParms+0xC`) |
| `DestroyMission` | both | — | 1.0 s | Random "destroy" mission (offer at a base; 0x29C bytes) |

The `[Initial SP DLLs]` and `[Initial MP DLLs]` of the original also contain the unused names `AISandbox` and `TestAutomation` (see above). `Story`, `Mission_*`, `GenericMission` and `DestroyMission` are not in those lists. They are created only on demand. The literal `"Mission_01a"` occurs once in Content, in `CreateInstance`. The first `Mission = Mission_01a` comes from the `NewPlayer.fl` template (see below).

Content also hands Server and Common descendants of their classes, so virtual calls go from Common and Server into Content. These classes are `StateMachine`, `MessageHandler` and `SMEventData` (random missions, GCS), `CommReferrable`, `pub::AI::BaseOp` and `BaseHint` (directives and guides), `pub::AI::Personality`, `pub::Reputation::Enumerator` and `pub::System::ZoneEnumerator`. A function with no callers inside Content can therefore still be called from outside.

## Server to Content messages

A broadcast has `controllerId & 0x3FFFFFFF == 0` and goes to all loaded controllers. The message numbers come from Server (`IServerImpl::*`). Only the numbers whose source is known are listed. The payload records are in `src/include/Server/ControllerMessages.h` (the object events 0x0D, 0x13, 0x18, 0x38 and 0x39 in `src/include/Server/GameObjectEvents.h`).

| msg | Event | Handled by |
|---:|---|---|
| 0 | player equipment | GameSupport |
| 1 / 2 | `BaseEnter` / `BaseExit` (payload `BaseMessage`) | GameSupport, BaseSupport |
| 4 / 5 | save `[mPlayer]` to `FILE*` / load from `INI_Reader*` (payload `PlayerSaveMessage` / `PlayerLoadMessage`) | GameSupport, Story, missions |
| 6 | `PlayerLaunch` (payload `PlayerLaunchMessage`) | missions |
| 7 | player login (`Login`, character change, MP logout) | StoryLauncher |
| 8 | MP logout | GameSupport |
| 0xB | `CommComplete` (payload `CommCompleteMessage`) | SpaceSupport |
| 0x16 / 0x17 | trade lane entry / exit (payload `TradelaneMessage`) | GameSupport, SpacePop (0x16) |
| 0x1B | `GFObjSelect` (payload `BarCharacterSelectMessage`) | BaseSupport |
| 0x20 | heartbeat (`float dt`) | all with an interval `> 0` |
| 0x25 | a ship left its system through a gate or its dock (payload `ShipLeftSystemMessage`) | GameSupport, SpaceSupport |
| 0x29 / 0x2A | `LocationEnter` / `LocationExit` (payload `LocationMessage` `{locationID, playerID}`) | GameSupport, BaseSupport, BasePop |
| 0x31 | `RequestBestPath` (payload `BestPathRequestMessage`) | GameSupport |
| 0x32 / 0x36 | free terminal request (`FreeTerminalRequestMessage`); tail of `PlayerLaunch` (`SpaceEnterMessage`) | SpaceSupport, SpacePop (0x36) |
| 0x33 | `RequestPlayerStats` | GameSupport |
| 0x37 | a player's ship left space (`SpaceExitMessage`) | GameSupport |
| 0x39 | an object was destroyed (`ObjectDestroyedMessage`, `GameObjectEvents.h`) | GameSupport, SpaceSupport |
| 0x3A / 0x3B | system change (`SystemExitMessage` / `SystemEnterMessage`) | GameSupport; 0x3B — SpacePop |
| 0x40 / 0x41 | save load/store after `Reputation` | GameSupport |

Messages `0x1000` and above come from Content.dll. Controller 0 reaches every controller. To the story mission (`g_StoryMissionController`, from `Story`): `0x1000`, which activates the initial triggers of a mission. To SpaceSupport: `0x1002`, `0x1003`, `0x1004`, `0x100E`. To the NPC ship's own controller (`m_ControllerID`, set by whoever spawned the ship: a mission, the controller of an encounter, the space population): `0x1006`, `0x1008`, `0x100A`, `0x1011`. To the sending mission's own controller: `0x100C` (`CMissionObject`, `m_ControllerID`). To controller 0: `0x1001`, `0x1005`, `0x1007`, `0x1009`, `0x100B`, `0x100D`, `0x1010`. `0x100F` is never sent: the mission script makes it for its own trigger conditions. The payload records are in `src/include/Server/ControllerMessages.h`: `CombatStateMessage` (`0x1001`, the combat state with its `CSNType`), `NpcShipSystemMessage` (`0x1002`, `0x100A`), `ObjectPairMessage` (`0x1003`, `0x100E` "ship in sights"), `FleeRequestMessage` (`0x1004`), `DamageReputationMessage` (`0x1005`), `GuideNotFollowedMessage` (`0x1006`, the NPC ship played its fifth call-back comm line: the mission fails), `LeadObjectMessage` (`0x1008`), `FormationLeaderChangedMessage` (`0x1009`), `PlayerMissionChangedMessage` (`0x100B`), `RumorHeardMessage` (`0x100D`), `NpcSystemEnterMessage` (`0x100F`) and `TetherObjectMessage` (`0x1011`). `0x1007` carries a dock target id, `0x100C` a list of encounter ids and `0x1010` the address of the new NPC ship. No controller handles `0x1008`.

## Story and campaign

- `StoryLauncher` reads `[NPC]` from `missions\specific_npc.ini` (named story NPCs). On message `7` it calls `pub::Controller::Create(<Content.dll path>, "Story", {playerId}, NORMAL)`. There is no `StoryLauncher` in multiplayer.
- `Story` stores the mission name (default `"No_Mission"`), the chapter number `MissionNum` (0…42), `delta_worth` (the wealth required for the next chapter) and `ship_bought`. The save format is:

  ```
  [StoryInfo]
  Mission = <Mission_NN | GenericMission [path]>
  MissionNum = <n>
  delta_worth = <number>
  ship_bought = <0|1>
  ```

  On load (message 5) it creates a controller from the `Mission` field and sends it the messages `5` and `0x1000`.
- The first mission of a new single-player save comes from the template `NewPlayer.fl` in `bin\` (encrypted `FLS1`). It contains `[StoryInfo] Mission = Mission_01a, MissionNum = 1, delta_worth = -1`. `Server.dll` (`PlayerDB::create_restart_file`) copies it into the new save. `InitialWorld.ini` has no part in the story.
- The `Story` heartbeat launches the next chapter automatically when `delta_worth ≤ wealth` and no mission is alive. The numbers 5, 9, 12, 15, 18, 21, 24, 27, 30, 33, 36 and 39 launch `Mission_02` … `Mission_13` in this order.
- The `Story` message handler makes the other transitions from the mission completion code. `01a` to `01b` is immediate. `M06` to `M07` and `M09` to `M13` are partly immediate, and the rest wait for money. `MissionNum = 42` means the campaign is over.

Details of the mission state machine: [content_mission_script.md](content_mission_script.md).

## Random missions and populators

- The base controller creates `DestroyMission` when an offer is accepted (the controller name is taken from the offer object), or from the `[RandomMission]` section of a save. The type name comes from `mbases.ini` (`mission_type = DestroyMission`). It does not inherit the story trigger machine. The only common ancestor is the base mission controller (slot 0: destroy the controller by flag). After that come `StateMachineGroup`, the generator (a `DecisionNode`/`DataNode` tree, "vignettes"), the runtime automata and the encounter parameters (`SPParams`/`TLParams`).
- **SpacePop** handles only `0x16` (tradelane), `0x20` (heartbeat), `0x36` (player launch) and `0x3B` (system change). The tick walks the live systems and zones. For each zone that has loaded `EncounterParameters` and is not yet saturated, it builds a formation: zone selection over three rings (10 m, 2000 m, 4000 m) and three spawn passes. The "population enabled" flag defaults to `true`.
- Encounter data is in `universe\systems\<sys>\<sys>.ini`, section `[EncounterParameters]` (`nickname`, `filename = missions\encounters\*.ini`). The file contains `[EncounterFormation]` (`ship_by_class`, `pilot_job`, `formation_by_class`, `behavior`, `arrival`, `permutation`) and `[Creation]`. The names of ship, pilot and formation classes are resolved in the tables that GameSupport loads.
- **BasePop** chooses the NPCs of a room on message `0x29`. It uses the GF placement names such as `zg\npc\m\a\…` and the faction pool in `mbases.ini` to assemble characters (roles `trader`, `shipdealer`, `equipment`, `bartender`). On `0x2A` it destroys them.

## GameSupport data

On creation, GameSupport reads these files (paths relative to `pub::GetDataPath()`):

- `audio\voices_space_*.ini`, `audio\voices_recognizable.ini`
- `missions\empathy.ini`
- `voice_properties.ini`
- `formations.ini` (`[Formation]`)
- `pilots_population.ini`, `pilots_story.ini`
- `npcships.ini`, `npcships_test.ini` (always)
- `faction_prop.ini`
- `equipment\commodities_per_faction.ini`
- `shipclasses.ini`, `ships\shiparch.ini`
- `lootprops.ini`
- `scripts\GCS\GCSExcl.ini`
- `PTough.ini`, `RankDiff.ini`, `news.ini`

`mbases.ini` (`[MBase]`, `[BaseFaction]`, bar NPCs, offers) is read in a separate pass.

Player save (`[mPlayer]`): `locked_gate`, `vnpc`, `rumor`, `can_dock`, `dock_exception`, `can_tl`, `tlr_exception` and statistics. `[RandomMission]` recreates the controller. SpaceSupport writes `[locked_gates]` (`locked_gate`, `npc_locked_gate`). `DynBaseInfo` and `DynSysInfo` are read on load (`0x40`).

## AI interface: `pub::AI::ContentCallback`

Content does not import `IBehaviorManager::set_content_callback`. Server calls it from `pub::AI::SubmitState` (type 0: state graph, `DirectiveCallback`, `ContentCallback`, `Personality`).

Two Content AI classes inherit `ContentCallback`. It has ten slots: `follow_event`, `tether_object_event`, `lead_object_event`, `ship_in_sights_event`, `request_flee_destination`, `information_request`, `scan_state_change`, `combat_state_notification`, `combat_drift_event` and `get_creation_type`.

- The system `[Object]` object overrides only `combat_state_notification`, which sends message `0x1001` (`CombatStateMessage`).
- The encounter ship overrides nine slots. `get_creation_type` reads an object field.
- The other slots are Common no-ops (`get_creation_type` returns 3).

A factory builds directives by type: `Idle`, `Delay`, `Goto`, `Trail`, `Follow`, `Guide`, `Face`, `Dock`, `InstantTradelane`, `Launch`, `WaitForPlayerManeuver`, `TractorBeam`, `Cancel`. Pilot personalities are read from `pilots_*.ini` (`Personality` and the nested `*UseStruct`, `*ReactionStruct` and `JobStruct`).

## Translation unit map

In the original, Content is built from 65 `.obj` files. Their boundaries follow the shared header of static IDs (`CreateID("any")`, `"house_fighters"`, and so on). They became the "TU" numbers in the source comments. The tail `06fa9000`–`06fb2221` is CRT code, `__ehhandler`s and EH funclets. Each of those belongs to its parent function.

The port's files are in the subdirectories `Core`, `Missions`, `RandomMissions`, `Encounters`, `NPCs`, `Bases`, `SpaceSupport`, `Comms`, `Guides` and `Universe` of `src/Game/Content/`. The table names files without the subdirectory.

| TU | Addresses | Subsystem | `src/Game/Content/` |
|---|---|---|---|
| 0–14 | `06ea1000`–`06ea5c10` | `GenericMission`, `Mission_01a` … `Mission_13` | `StoryMissions.cpp`, `StaticIDs.h` |
| 15, 16 | `06ea5c10`–`06ea7750` | `Story`, `StoryLauncher` | `Story.cpp`, `StoryLauncher.cpp` |
| 17, 22 | `06ea7750`–`06eb2670`, `06ed3d90`–`06ed4220` | `mbases.ini` base, GF_NPC records, ranks | `BaseDB.*`, `BarCharacters.*`, `BaseNpcRecords.cpp` |
| 18, 52 | `06eb2670`–`06eb3ec0`, `06f5a2e0`–`06f5c760` | `BasePop`, `SpacePop` | `BasePop.*`, `SpacePop.*` |
| 19 | `06eb3ec0`–`06eb6c00` | `BaseSupport`, news | `BaseSupport.*` |
| 20 | `06eb6c00`–`06eb7360` | space object base | `ContentSpaceObj.*` |
| 21 | `06eb7360`–`06ed3d90` | mission trigger engine (`[Trigger]`, `Cnd_*`/`Act_*`) | `MissionScript.*`, `MissionCnd.*`, `MissionAct.*`, `MissionNag.*` |
| 23 | `06ed4220`–`06ed5390` | `[CharacterEncounter]`, RTC scenes | `RTCScripts.*` |
| 24 | `06ed5390`–`06ed5a70` | solar NPCs (`[Object]`) | `SolarNpc.*` |
| 25 | `06ed5a70`–`06eeea30` | GCS (radio chatter) | `Gcs.*`, `GcsLines.cpp`, `GcsConversations.cpp`, `GcsInternal.h` |
| 26 | `06eeea30`–`06eef190` | `CreateInstance`/`DestroyInstance` | `Content.cpp` |
| 27 | `06eef190`–`06ef2070` | `DestroyMission` | `DestroyMission.cpp`, `RandomMission.cpp` |
| 28 | `06ef2070`–`06ef3630` | mission dialogs | `MissionDialogs.*` |
| 29, 30, 32 | `06ef3630`–`06efb350`, `06efe100`–`06efe8e0` | encounter parameters, zone population, `formations.ini` | `EncounterParameters.*`, `ZonePopulation.*`, `Formations.*` |
| 31, 59, 60, 62 | `06efb350`–`06efe100`, `06f802b0`–`06f84060`, `06f94d10`–`06f97360` | `SPParams`/`TLParams`, `SP_Attack`/`TL_Attack`, `KillableSolar` | `RandomEncounters.*`, `RandomMissionLoot.*` |
| 33 | `06efe8e0`–`06f00670` | `GameSupport`, the loader of the static game tables | `GameSupport.cpp`, `GameTables.*` |
| 34 | `06f00670`–`06f03fa0` | GenericScripts, `GCS_Exclusions` | `GenericScripts.*` |
| 35 | `06f03fa0`–`06f056d0` | loot properties | `LootProps.*`, `MissionVendorOffers.*` |
| 36 | `06f056d0`–`06f05d00` | `StateMachine` message router | `ContentMessageRouter.*` |
| 37 | `06f05d00`–`06f0e000` | guides (`MB_DOCKGUIDE`, `goto`, `patrol_path`, …) | `Guides.*`, `GotoGuides.cpp`, `PatrolGuides.cpp` |
| 38 | `06f0e000`–`06f24080` | mission object: `HandleMessage`, `FMissionObject::LoadMission`, saving | `MissionObject.*`, `MissionObjectLoad.cpp`, `MissionObjectSpawn.cpp`, `MissionPlayer.cpp`, `MissionNNPath.*`, `MissionObjective.*`, `MissionObjectSave.cpp` |
| 39 | `06f24080`–`06f24670` | data path (`pub::GetDataPath`) | `DataPath.cpp` |
| 40 | `06f24670`–`06f28f60` | `[ObjList]` directives | `MissionObjList.*`, `ObjListDirective.h` |
| 41 | `06f28f60`–`06f31190` | system graph, jump paths | `SystemConnections.*` |
| 42, 43 | `06f31190`–`06f34ef0` | `npcships.ini`, NPC names, NPC ship | `NpcArchetypes.*`, `NpcNames.*`, `ContentNpcShip.*` |
| 44 | `06f34ef0`–`06f36f10` | cargo, faction goods | `Cargo.*` |
| 45 | `06f36f10`–`06f46940` | pilot personalities, patrol paths | `PilotPersonalities.*`, `PatrolPath.*` |
| 46 | `06f46940`–`06f4a780` | player state | `ContentPlayerState.cpp`, `ContentPlayerState.h` |
| 47, 49, 51, 63 | `06f4a780`–`06f4ed80`, `06f55e20`–`06f56f50`, `06f57cb0`–`06f5a2e0`, `06f97360`–`06fa75c0` | RankDiff, bonus loot, ship classes, random mission generator | `RandomMission.*`, `RandomMissionDB.*`, `RandomMissionObject.*`, `RandomMissionLoot.*`, `RandomMissionGen.*`, `Voices.cpp` |
| 48 | `06f4ed80`–`06f55e20` | faction properties | `FactionProps.*` |
| 50 | `06f56f50`–`06f57cb0` | NPC ship base (directives, damage) | `ContentShipBase.*` |
| 54 | `06f6b840`–`06f6fa90` | access/docking control (`dock_disallowed`) | `DockQueues.*` |
| 53 | `06f5c760`–`06f6b840` | `SpaceSupport`, docking queues, spawn, voices | `SpaceSupport.*`, `DockQueues.*`, `DockLaunchQueue.*`, `ShipFormations.*`, `GateLocks.*`, `NpcShipEventList.*`, `SpawnPlacement.*`, `SpacePaths.*`, `Voices.*` |
| 55 | `06f6fa90`–`06f6fd90` | tradelane requests | `TradelaneRequests.*` |
| 56 | `06f6fd90`–`06f70dd0` | combat reputation | `CombatReputation.*` |
| 57, 61 | `06f70dd0`–`06f71fc0`, `06f84060`–`06f94d10` | random mission automata and runtime | `RandomMissionRuntime.*`, `RandomMissionMachine.*`, `RandomMissionTriggers.cpp`, `RandomMissionVignette.cpp`, `RandomMissionOffer.h` |
| 58, 64 | `06f71fc0`–`06f802b0`, `06fa75c0`–`06fa9000` | `SystemInfo`, zones, shared STL helpers | `SystemInfo.*`, `SystemInfoTradeLanes.cpp`, `TradeLane.h`, `SystemZoneEnumerator.*` |

Shared STL instantiations (TU64, TU17 map nodes) are ordinary containers at the point of use in the port. They are not separate functions.

## Rules for working on the port

- One class of the original is one class in the port. There are no shared base classes that the original lacks, and the VC6 STL layouts are not reproduced. Headers of the base classes `StateMachine`, `BaseOp` and `Personality` come only from `src/include/Common/*.h` and `src/include/Server/*.h`. The public interface of the module is `src/include/Content/Content.h`.
- Data parsing goes through `INI_Reader` and `pub::GetDataPath`, as in the original. The module contains no private `fopen` parsers and no port-only logs.
- The deliberate differences in behaviour from the original are in [deviations.md](../deviations.md).
